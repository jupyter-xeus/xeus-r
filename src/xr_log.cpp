#include "xr_log.hpp"

#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <mutex>
#include <string>

#if !defined(_WIN32) && !defined(__EMSCRIPTEN__)
#include <cerrno>
#include <csignal>
#include <fcntl.h>
#include <pthread.h>
#include <unistd.h>
#define XEUS_R_LOG_POSIX 1
#endif

namespace xeus_r::log
{
    namespace
    {
        std::mutex log_mutex;
        bool stderr_broken = false;

        // `[xeus-r 2026-12-21T10:15:02Z WARNING] message`, continuation
        // lines indented, ending with a newline.
        std::string format_line(
            const std::string& level,
            const std::string& message
        )
        {
            char timestamp[sizeof "2026-12-21T10:15:02Z"] = "";
            const std::time_t now = std::time(nullptr);

            // Under log_mutex: std::gmtime's buffer is not shared here.
            if (const std::tm* utc = std::gmtime(&now))
            {
                std::strftime(
                    timestamp,
                    sizeof timestamp,
                    "%Y-%m-%dT%H:%M:%SZ",
                    utc
                );
            }

            std::string line = "[xeus-r ";
            line += timestamp;
            line += ' ';
            line += level;
            line += "] ";

            for (char c : message)
            {
                line += c;

                if (c == '\n')
                {
                    line += "  ";
                }
            }

            line += '\n';
            return line;
        }

#ifdef XEUS_R_LOG_POSIX
        // Writes to stderr without raising SIGPIPE when its reader is gone:
        // R handles SIGPIPE by raising an R error from the signal handler,
        // which cannot be done safely here. On macOS, the file descriptor
        // says so (F_SETNOSIGPIPE). On Linux, the signal a write raises is
        // sent to the writing thread: it is blocked during the write, and
        // taken before the signal mask is restored. A closed stderr is not
        // written to again.
        void write_stderr(const std::string& line)
        {
#ifdef F_SETNOSIGPIPE
            static const bool no_sigpipe =
                fcntl(STDERR_FILENO, F_SETNOSIGPIPE, 1) == 0;

            if (!no_sigpipe)
            {
                return;
            }
#else
            sigset_t pipe_set;
            sigset_t previous;
            sigemptyset(&pipe_set);
            sigaddset(&pipe_set, SIGPIPE);

            if (pthread_sigmask(SIG_BLOCK, &pipe_set, &previous) != 0)
            {
                return;
            }
#endif

            const char* data = line.data();
            std::size_t remaining = line.size();

            while (remaining > 0)
            {
                const ssize_t written = ::write(STDERR_FILENO, data, remaining);

                if (written < 0)
                {
                    if (errno == EINTR)
                    {
                        continue;
                    }

                    if (errno == EPIPE)
                    {
                        stderr_broken = true;
                    }

                    break;
                }

                data += written;
                remaining -= static_cast<std::size_t>(written);
            }

#ifndef F_SETNOSIGPIPE
            if (stderr_broken && !sigismember(&previous, SIGPIPE))
            {
                const timespec no_wait{0, 0};
                while (sigtimedwait(&pipe_set, nullptr, &no_wait) == SIGPIPE)
                {
                }
            }

            pthread_sigmask(SIG_SETMASK, &previous, nullptr);
#endif
        }
#else
        void write_stderr(const std::string& line)
        {
            std::fwrite(line.data(), 1, line.size(), stderr);
            std::fflush(stderr);
        }
#endif

        // Appended in one write, so that lines are not split among the
        // protocol log's, which xeus writes to the same file.
        void write_file(const std::string& line)
        {
            const char* path = std::getenv("JUPYTER_LOGFILE");

            if (path == nullptr || *path == '\0')
            {
                return;
            }

            if (std::FILE* file = std::fopen(path, "a"))
            {
                std::fwrite(line.data(), 1, line.size(), file);
                std::fclose(file);
            }
        }
    }

    void write(const std::string& level, const std::string& message) noexcept
    {
        try
        {
            std::lock_guard<std::mutex> lock(log_mutex);

            const std::string line = format_line(level, message);

            if (!stderr_broken)
            {
                write_stderr(line);
            }

            write_file(line);
        }
        catch (...)
        {
            // Logging never fails its caller.
        }
    }
}
