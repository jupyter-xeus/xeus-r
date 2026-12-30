#include "xr_log.hpp"

#include "xr_process_output.hpp"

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
#include <sys/stat.h>
#include <unistd.h>
#define XEUS_R_LOG_POSIX 1
#endif

#ifdef _WIN32
#include <io.h>
#endif

namespace xeus_r::log
{
    namespace
    {
        std::mutex log_mutex;
        bool stderr_broken = false;

        // The time in UTC, in storage of the caller's own: std::gmtime()
        // shares its own among threads, and xeus calls it from the kernel
        // thread.
        bool utc_time(std::time_t time, std::tm& utc)
        {
#ifdef _WIN32
            return gmtime_s(&utc, &time) == 0;
#else
            return gmtime_r(&time, &utc) != nullptr;
#endif
        }

        // `[xeus-r 2026-12-21T10:15:02Z WARNING] message`, continuation
        // lines indented, ending with a newline.
        std::string format_line(
            const std::string& level,
            const std::string& message
        )
        {
            char timestamp[sizeof "2026-12-21T10:15:02Z"] = "";
            std::tm utc{};

            if (utc_time(std::time(nullptr), utc))
            {
                std::strftime(
                    timestamp,
                    sizeof timestamp,
                    "%Y-%m-%dT%H:%M:%SZ",
                    &utc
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
        // Whether all of `line` was written. If not, errno says why.
        bool write_all(int fd, const std::string& line)
        {
            const char* data = line.data();
            std::size_t remaining = line.size();

            while (remaining > 0)
            {
                const ssize_t written = ::write(fd, data, remaining);

                if (written < 0)
                {
                    if (errno == EINTR)
                    {
                        continue;
                    }

                    return false;
                }

                data += written;
                remaining -= static_cast<std::size_t>(written);
            }

            return true;
        }

        // Writes to stderr without raising SIGPIPE when its reader is gone:
        // R handles SIGPIPE by raising an R error from the signal handler,
        // which cannot be done safely here. On macOS, the file descriptor
        // says so (F_SETNOSIGPIPE). On Linux, the signal a write raises is
        // sent to the writing thread: it is blocked during the write, and
        // taken before the signal mask is restored. A closed stderr is not
        // written to again.
        bool write_stderr(const std::string& line)
        {
            if (stderr_broken)
            {
                return false;
            }

            // Not the notebook, where the process's stderr is shown.
            const int fd = process_output::terminal_stderr();

#ifdef F_SETNOSIGPIPE
            // Each time: stderr can have been redirected since.
            if (fcntl(fd, F_SETNOSIGPIPE, 1) != 0)
            {
                return false;
            }
#else
            sigset_t pipe_set;
            sigset_t previous;
            sigemptyset(&pipe_set);
            sigaddset(&pipe_set, SIGPIPE);

            if (pthread_sigmask(SIG_BLOCK, &pipe_set, &previous) != 0)
            {
                return false;
            }
#endif

            const bool written = write_all(fd, line);

            if (!written && errno == EPIPE)
            {
                stderr_broken = true;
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

            return written;
        }

        // Only a regular file: a pipe could raise SIGPIPE, as stderr can,
        // or block until it has a reader. O_NONBLOCK is for opening one,
        // and does nothing for a regular file.
        bool append_file(const char* path, const std::string& line)
        {
            const int fd = ::open(
                path,
                O_WRONLY | O_APPEND | O_CREAT | O_NONBLOCK | O_CLOEXEC,
                0666
            );

            if (fd < 0)
            {
                return false;
            }

            struct stat info;
            const bool written =
                ::fstat(fd, &info) == 0 &&
                S_ISREG(info.st_mode) &&
                write_all(fd, line);

            return ::close(fd) == 0 && written;
        }
#else
#ifdef _WIN32
        bool write_stderr(const std::string& line)
        {
            // Not the notebook, where the process's stderr is shown.
            const int fd = process_output::terminal_stderr();
            const auto size = static_cast<unsigned>(line.size());

            return fd >= 0 && _write(fd, line.data(), size) ==
                static_cast<int>(size);
        }
#else
        bool write_stderr(const std::string& line)
        {
            return
                std::fwrite(line.data(), 1, line.size(), stderr) ==
                    line.size() &&
                std::fflush(stderr) == 0;
        }
#endif

        bool append_file(const char* path, const std::string& line)
        {
            std::FILE* file = std::fopen(path, "a");

            if (file == nullptr)
            {
                return false;
            }

            const bool written =
                std::fwrite(line.data(), 1, line.size(), file) == line.size();

            return std::fclose(file) == 0 && written;
        }
#endif

        // The file is the kernel log's own, not JUPYTER_LOGFILE, which xeus
        // writes its protocol log to, with a lock of its own: the lines of
        // one could end up in the middle of the other's.
        bool write_file(const std::string& line)
        {
            const char* path = std::getenv("XEUS_R_LOG_FILE");

            return
                path != nullptr &&
                *path != '\0' &&
                append_file(path, line);
        }
    }

    bool write(const std::string& level, const std::string& message) noexcept
    {
        try
        {
            std::lock_guard<std::mutex> lock(log_mutex);

            const std::string line = format_line(level, message);

            // Both, whether or not the first is written.
            const bool to_stderr = write_stderr(line);
            const bool to_file = write_file(line);

            return to_stderr || to_file;
        }
        catch (...)
        {
            // Logging never fails its caller.
            return false;
        }
    }
}
