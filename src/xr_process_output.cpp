#include "xr_process_output.hpp"

#if !defined(_WIN32) && !defined(__EMSCRIPTEN__)

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <mutex>
#include <streambuf>
#include <thread>
#include <utility>

#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <sys/ioctl.h>
#include <unistd.h>

namespace xeus_r::process_output
{
    namespace
    {
        // The thread waits this long once there is something to read, so that
        // a command that writes many short lines doesn't make as many messages.
        constexpr auto collect_window = std::chrono::milliseconds(5);

        void write_all(int fd, const char* data, std::size_t size) noexcept
        {
            while (size > 0)
            {
                const ssize_t written = ::write(fd, data, size);

                if (written < 0)
                {
                    if (errno == EINTR)
                    {
                        continue;
                    }
                    return;
                }

                data += written;
                size -= static_cast<std::size_t>(written);
            }
        }

        struct stream
        {
            int fd;
            int otype;

            int terminal = -1;
            int pipe = -1;

            // The start of a character whose other bytes are not read yet.
            std::string incomplete{};
        };

        struct capture_state
        {
            publisher publish;
            std::thread::id r_thread;

            stream streams[2] = {{STDOUT_FILENO, 0}, {STDERR_FILENO, 1}};

            // Held while reading and publishing.
            std::mutex mutex;
            bool detached = false;
        };

        // Never destroyed: the thread uses it until the process ends.
        capture_state* state = nullptr;

        // False in a forked process, such as those of parallel::mclapply():
        // the thread doesn't exist there, and the pipes are the parent's.
        std::atomic<bool> active{false};

        // The number of bytes at the end of `text` that start a UTF-8
        // character without ending it.
        std::size_t incomplete_size(const std::string& text) noexcept
        {
            const std::size_t longest = std::min<std::size_t>(3, text.size());

            for (std::size_t size = 1; size <= longest; ++size)
            {
                const auto byte =
                    static_cast<unsigned char>(text[text.size() - size]);

                if ((byte & 0xC0) == 0x80)
                {
                    continue;
                }

                const std::size_t expected =
                    byte >= 0xF0 ? 4 : byte >= 0xE0 ? 3 : byte >= 0xC0 ? 2 : 1;

                return expected > size ? size : 0;
            }

            return 0;
        }

        // Reads what the pipe has now, and no more: a command that never stops
        // writing must not keep the caller here. With the mutex.
        void read_available(stream& from)
        {
            int available = 0;

            if (::ioctl(from.pipe, FIONREAD, &available) != 0 || available <= 0)
            {
                return;
            }

            std::string text(static_cast<std::size_t>(available), '\0');
            const ssize_t size = ::read(from.pipe, text.data(), text.size());

            if (size <= 0)
            {
                return;
            }

            text.resize(static_cast<std::size_t>(size));
            text.insert(0, from.incomplete);

            const std::size_t rest = incomplete_size(text);
            from.incomplete = text.substr(text.size() - rest);
            text.resize(text.size() - rest);

            if (
                !text.empty() &&
                (state->detached || !state->publish(text, from.otype))
            )
            {
                write_all(from.terminal, text.data(), text.size());
            }
        }

        void read_pipes() noexcept
        {
            pollfd fds[2];

            for (int i = 0; i < 2; ++i)
            {
                fds[i] = {state->streams[i].pipe, POLLIN, 0};
            }

            for (;;)
            {
                if (::poll(fds, 2, -1) < 0)
                {
                    if (errno == EINTR)
                    {
                        continue;
                    }
                    return;
                }

                std::this_thread::sleep_for(collect_window);

                for (int i = 0; i < 2; ++i)
                {
                    if (fds[i].revents & POLLIN)
                    {
                        try
                        {
                            std::lock_guard<std::mutex> lock(state->mutex);
                            read_available(state->streams[i]);
                        }
                        catch (...)
                        {
                            // Out of memory: the output is lost.
                        }
                    }
                    else if (fds[i].revents != 0)
                    {
                        // The end: no process has the pipe any more.
                        fds[i].fd = -1;
                    }
                }

                if (fds[0].fd < 0 && fds[1].fd < 0)
                {
                    return;
                }
            }
        }

        // The buffer of std::cout, std::cerr and std::clog. They are the
        // kernel's, whose threads write to the terminal, but the compiled code
        // of R packages has the same ones: what the R thread writes is shown
        // in the cell. It keeps nothing, so that threads can share it.
        class stream_buffer : public std::streambuf
        {
        public:
            explicit stream_buffer(const stream& to) : m_to(to) {}

        protected:
            std::streamsize xsputn(const char* data, std::streamsize size) override
            {
                const bool from_r =
                    std::this_thread::get_id() == state->r_thread;

                if (from_r)
                {
                    // What printf() wrote before.
                    std::fflush(stdout);
                }

                write_all(
                    from_r ? m_to.fd : m_to.terminal,
                    data,
                    static_cast<std::size_t>(size)
                );
                return size;
            }

            int_type overflow(int_type c) override
            {
                if (!traits_type::eq_int_type(c, traits_type::eof()))
                {
                    const char byte = traits_type::to_char_type(c);
                    xsputn(&byte, 1);
                }
                return traits_type::not_eof(c);
            }

        private:
            const stream& m_to;
        };

        // Gives the terminal back, with what the pipes still have. Only
        // functions that a signal handler can call.
        void restore() noexcept
        {
            if (!active.exchange(false))
            {
                return;
            }

            for (stream& from : state->streams)
            {
                ::dup2(from.terminal, from.fd);

                int available = 0;
                char buffer[4096];

                while (
                    ::ioctl(from.pipe, FIONREAD, &available) == 0 &&
                    available > 0
                )
                {
                    const ssize_t size = ::read(
                        from.pipe,
                        buffer,
                        std::min<std::size_t>(sizeof buffer, available)
                    );

                    if (size <= 0)
                    {
                        break;
                    }

                    write_all(
                        from.terminal, buffer, static_cast<std::size_t>(size)
                    );
                }
            }
        }

        void at_exit()
        {
            std::fflush(stdout);
            restore();
        }

        // What a library says before it calls abort() is why the kernel died:
        // it must not be lost in the pipe.
        void on_abort(int sig)
        {
            restore();
            std::signal(sig, SIG_DFL);
            std::raise(sig);
        }

        void in_child()
        {
            active = false;
        }

        bool open_stream(stream& s)
        {
            int ends[2];

            s.terminal = ::fcntl(s.fd, F_DUPFD_CLOEXEC, 3);

            if (s.terminal < 0 || ::pipe(ends) != 0)
            {
                return false;
            }

            // Commands inherit 1 and 2 only. With the other descriptors, they
            // would keep the pipe open.
            for (int& end : ends)
            {
                const int fd = ::fcntl(end, F_DUPFD_CLOEXEC, 3);
                ::close(end);
                end = fd;
            }

            if (ends[0] < 0 || ends[1] < 0)
            {
                return false;
            }

            ::fcntl(ends[0], F_SETFL, ::fcntl(ends[0], F_GETFL) | O_NONBLOCK);

            s.pipe = ends[0];
            const bool redirected = ::dup2(ends[1], s.fd) >= 0;
            ::close(ends[1]);
            return redirected;
        }
    }

    void capture(publisher publish)
    {
        if (state != nullptr)
        {
            return;
        }

        // Without them, as in a server that closed them, there is no terminal
        // to keep, and R has always run so.
        if (
            ::fcntl(STDOUT_FILENO, F_GETFD) < 0 ||
            ::fcntl(STDERR_FILENO, F_GETFD) < 0
        )
        {
            return;
        }

        std::cout.flush();
        std::fflush(stdout);

        state = new capture_state;
        state->publish = std::move(publish);
        state->r_thread = std::this_thread::get_id();

        for (stream& s : state->streams)
        {
            if (!open_stream(s))
            {
                for (stream& opened : state->streams)
                {
                    if (opened.pipe >= 0)
                    {
                        ::dup2(opened.terminal, opened.fd);
                    }
                }
                return;
            }
        }

        static stream_buffer output(state->streams[0]);
        static stream_buffer errors(state->streams[1]);
        std::cout.rdbuf(&output);
        std::cerr.rdbuf(&errors);

        // clog may have been silenced (main.cpp): changing its buffer would
        // turn it on again.
        const auto clog_state = std::clog.rdstate();
        std::clog.rdbuf(&errors);
        std::clog.setstate(clog_state);

        active = true;
        std::atexit(at_exit);
        std::signal(SIGABRT, on_abort);
        ::pthread_atfork(nullptr, nullptr, in_child);

        // R handles signals on its own thread.
        sigset_t all;
        sigset_t previous;
        sigfillset(&all);
        ::pthread_sigmask(SIG_SETMASK, &all, &previous);
        std::thread(read_pipes).detach();
        ::pthread_sigmask(SIG_SETMASK, &previous, nullptr);
    }

    void flush() noexcept
    {
        if (!active || std::this_thread::get_id() != state->r_thread)
        {
            return;
        }

        // What compiled code printed can still be in C's buffer.
        std::fflush(stdout);

        try
        {
            std::lock_guard<std::mutex> lock(state->mutex);

            for (stream& s : state->streams)
            {
                read_available(s);
            }
        }
        catch (...)
        {
            // Out of memory: the output is lost.
        }
    }

    namespace
    {
        bool set_detached(bool detached) noexcept
        {
            flush();

            if (!active)
            {
                return false;
            }

            std::lock_guard<std::mutex> lock(state->mutex);
            return std::exchange(state->detached, detached);
        }
    }

    detached_scope::detached_scope() noexcept
        : m_previous(set_detached(true))
    {
    }

    detached_scope::~detached_scope()
    {
        set_detached(m_previous);
    }

    int terminal_stderr() noexcept
    {
        return active ? state->streams[1].terminal : STDERR_FILENO;
    }
}

#else

namespace xeus_r::process_output
{
    void capture(publisher)
    {
    }

    void flush() noexcept
    {
    }

    detached_scope::detached_scope() noexcept
        : m_previous(false)
    {
    }

    detached_scope::~detached_scope()
    {
        (void) m_previous;
    }

    int terminal_stderr() noexcept
    {
        return 2;
    }
}

#endif
