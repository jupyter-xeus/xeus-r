#include "xr_process_output.hpp"

#if !defined(__EMSCRIPTEN__)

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

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <fcntl.h>
#include <io.h>
#else
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <sys/ioctl.h>
#include <unistd.h>
#endif

namespace xeus_r::process_output
{
    namespace
    {
        // The thread waits this long once there is something to read, so that
        // a command that writes many short lines doesn't make as many messages.
        constexpr auto collect_window = std::chrono::milliseconds(5);

        constexpr int stdout_fd = 1;
        constexpr int stderr_fd = 2;

        struct stream
        {
            int fd;
            int otype;

            // A copy of what `fd` was. On Windows, -1 if there was nothing.
            int terminal = -1;

#ifdef _WIN32
            HANDLE pipe = INVALID_HANDLE_VALUE;
            HANDLE standard = nullptr;
            // Of the thread, and of the reads.
            OVERLAPPED waiting{};
            OVERLAPPED reading{};
#else
            int pipe = -1;
#endif

            // The start of a character whose other bytes are not read yet.
            std::string incomplete{};
        };

        // What the platforms do differently. Those that restore() uses can be
        // called from a signal handler on Unix.

        // Makes `s.fd` a pipe.
        bool open_stream(stream& s) noexcept;

        // Makes `s.fd` what it was.
        void close_stream(stream& s) noexcept;

        // The number of bytes that the pipe has now.
        std::size_t available(stream& s) noexcept;

        // Reads at most `size` bytes, which the pipe has.
        std::size_t read(stream& s, char* data, std::size_t size) noexcept;

        // Waits until a pipe has something to read: ready[i] is then true.
        // Returns false if there will be nothing more.
        bool wait(stream (&streams)[2], bool (&ready)[2]) noexcept;

#ifdef _WIN32
        // An anonymous pipe can't be waited on, so this is a named one. The
        // C runtime's file descriptors are for compiled code, and the standard
        // handles for commands: R asks for them each time that it starts one.
        bool open_stream(stream& s) noexcept
        {
            s.waiting.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
            s.reading.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);

            if (s.waiting.hEvent == nullptr || s.reading.hEvent == nullptr)
            {
                return false;
            }

            wchar_t name[96];
            swprintf(
                name,
                sizeof name / sizeof *name,
                L"\\\\.\\pipe\\xeus-r-output-%lu-%d",
                GetCurrentProcessId(),
                s.fd
            );

            s.pipe = CreateNamedPipeW(
                name,
                PIPE_ACCESS_INBOUND | FILE_FLAG_OVERLAPPED |
                    FILE_FLAG_FIRST_PIPE_INSTANCE,
                PIPE_TYPE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS,
                1,
                0,
                65536,
                0,
                nullptr
            );

            if (s.pipe == INVALID_HANDLE_VALUE)
            {
                return false;
            }

            // R duplicates the handle for the command: it needs no inheritance.
            const HANDLE end = CreateFileW(
                name, GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr
            );

            if (end == INVALID_HANDLE_VALUE)
            {
                return false;
            }

            const int fd = _open_osfhandle(
                reinterpret_cast<intptr_t>(end), _O_WRONLY | _O_BINARY
            );

            if (fd < 0)
            {
                CloseHandle(end);
                return false;
            }

            const DWORD id = s.fd == stdout_fd
                ? STD_OUTPUT_HANDLE
                : STD_ERROR_HANDLE;

            s.standard = GetStdHandle(id);

            // Without a console, as in JupyterLab Desktop, there is none.
            s.terminal = _get_osfhandle(s.fd) >= 0 ? _dup(s.fd) : -1;

            const bool redirected = _dup2(fd, s.fd) == 0;
            _close(fd);

            return redirected && SetStdHandle(
                id, reinterpret_cast<HANDLE>(_get_osfhandle(s.fd))
            );
        }

        void close_stream(stream& s) noexcept
        {
            SetStdHandle(
                s.fd == stdout_fd ? STD_OUTPUT_HANDLE : STD_ERROR_HANDLE,
                s.standard
            );

            if (s.terminal >= 0)
            {
                _dup2(s.terminal, s.fd);
            }
        }

        std::size_t available(stream& s) noexcept
        {
            DWORD size = 0;
            return PeekNamedPipe(s.pipe, nullptr, 0, nullptr, &size, nullptr)
                ? size
                : 0;
        }

        std::size_t read(stream& s, char* data, std::size_t size) noexcept
        {
            DWORD done = 0;

            if (
                !ReadFile(
                    s.pipe, data, static_cast<DWORD>(size), nullptr, &s.reading
                ) &&
                GetLastError() != ERROR_IO_PENDING
            )
            {
                return 0;
            }

            return GetOverlappedResult(s.pipe, &s.reading, &done, TRUE)
                ? done
                : 0;
        }

        bool wait(stream (&streams)[2], bool (&ready)[2]) noexcept
        {
            // Reading nothing completes when there is something to read.
            // Without a buffer, it takes nothing.
            static bool started[2] = {false, false};
            static char nothing;
            HANDLE events[2];

            for (int i = 0; i < 2; ++i)
            {
                stream& s = streams[i];
                events[i] = s.waiting.hEvent;

                if (!started[i])
                {
                    if (
                        !ReadFile(s.pipe, &nothing, 0, nullptr, &s.waiting) &&
                        GetLastError() != ERROR_IO_PENDING
                    )
                    {
                        return false;
                    }
                    started[i] = true;
                }
            }

            if (
                WaitForMultipleObjects(2, events, FALSE, INFINITE) == WAIT_FAILED
            )
            {
                return false;
            }

            for (int i = 0; i < 2; ++i)
            {
                ready[i] = WaitForSingleObject(events[i], 0) == WAIT_OBJECT_0;

                if (ready[i])
                {
                    started[i] = false;
                }
            }

            return true;
        }

        auto write_some(int fd, const char* data, std::size_t size) noexcept
        {
            return _write(
                fd,
                data,
                static_cast<unsigned>(std::min<std::size_t>(size, 1 << 20))
            );
        }
#else
        bool open_stream(stream& s) noexcept
        {
            int ends[2];

            s.terminal = ::fcntl(s.fd, F_DUPFD_CLOEXEC, 3);

            // Without it, as in a server that closed it, there is no terminal
            // to keep, and R has always run so.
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

        void close_stream(stream& s) noexcept
        {
            if (s.terminal >= 0)
            {
                ::dup2(s.terminal, s.fd);
            }
        }

        std::size_t available(stream& s) noexcept
        {
            int size = 0;
            return ::ioctl(s.pipe, FIONREAD, &size) == 0 && size > 0
                ? static_cast<std::size_t>(size)
                : 0;
        }

        std::size_t read(stream& s, char* data, std::size_t size) noexcept
        {
            const ssize_t done = ::read(s.pipe, data, size);
            return done > 0 ? static_cast<std::size_t>(done) : 0;
        }

        bool wait(stream (&streams)[2], bool (&ready)[2]) noexcept
        {
            pollfd fds[2];

            for (int i = 0; i < 2; ++i)
            {
                fds[i] = {streams[i].pipe, POLLIN, 0};
            }

            while (::poll(fds, 2, -1) < 0)
            {
                if (errno != EINTR)
                {
                    return false;
                }
            }

            for (int i = 0; i < 2; ++i)
            {
                ready[i] = (fds[i].revents & POLLIN) != 0;
            }

            // Otherwise, no process has the pipes any more: the kernel ends.
            return ready[0] || ready[1];
        }

        auto write_some(int fd, const char* data, std::size_t size) noexcept
        {
            return ::write(fd, data, size);
        }
#endif

        void write_all(int fd, const char* data, std::size_t size) noexcept
        {
            while (fd >= 0 && size > 0)
            {
                const auto written = write_some(fd, data, size);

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

        struct capture_state
        {
            publisher publish;
            std::thread::id r_thread;

            stream streams[2] = {{stdout_fd, 0}, {stderr_fd, 1}};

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
            std::string text(available(from), '\0');

            if (text.empty())
            {
                return;
            }

            text.resize(read(from, text.data(), text.size()));

#ifdef _WIN32
            // Commands end their lines so, and R's console shows them as \n.
            for (
                auto at = text.find("\r\n");
                at != std::string::npos;
                at = text.find("\r\n", at)
            )
            {
                text.erase(at, 1);
            }
#endif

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
            bool ready[2];

            while (wait(state->streams, ready))
            {
                std::this_thread::sleep_for(collect_window);

                for (int i = 0; i < 2; ++i)
                {
                    if (!ready[i])
                    {
                        continue;
                    }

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
                close_stream(from);

                char buffer[4096];

                while (const std::size_t size = available(from))
                {
                    const std::size_t done =
                        read(from, buffer, std::min(sizeof buffer, size));

                    if (done == 0)
                    {
                        break;
                    }

                    write_all(from.terminal, buffer, done);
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

#ifndef _WIN32
        void in_child()
        {
            active = false;
        }
#endif
    }

    void capture(publisher publish)
    {
        if (state != nullptr)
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
                if (&s != state->streams)
                {
                    close_stream(state->streams[0]);
                }
                close_stream(s);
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

#ifdef _WIN32
        std::thread(read_pipes).detach();
#else
        ::pthread_atfork(nullptr, nullptr, in_child);

        // R handles signals on its own thread.
        sigset_t all;
        sigset_t previous;
        sigfillset(&all);
        ::pthread_sigmask(SIG_SETMASK, &all, &previous);
        std::thread(read_pipes).detach();
        ::pthread_sigmask(SIG_SETMASK, &previous, nullptr);
#endif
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
        return active ? state->streams[1].terminal : stderr_fd;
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
