#ifndef XEUS_R_PROCESS_OUTPUT_HPP
#define XEUS_R_PROCESS_OUTPUT_HPP

#include <functional>
#include <string>

// What is written to the process's stdout and stderr, rather than through R's
// console: by the commands that system() runs, which inherit them, and by
// compiled code that calls printf(). It is shown in the cell that is running
// (#411).
//
// The file descriptors 1 and 2 become pipes. Two threads read them, one at a
// time: a thread of its own, so that output shows while a command runs, and a
// full pipe doesn't block it; and the R thread, with flush(), before it
// publishes anything else. What was written before is then published before.
//
// The kernel's own messages still go to the terminal: its log (xr_log.cpp),
// and what xeus writes to C++ streams, such as the log of each message. In a
// notebook, that log would grow with each message that shows it.
//
// On WebAssembly, these functions do nothing.
namespace xeus_r::process_output
{
    // Publishes text, for stdout (0) or stderr (1). Returns false if there is
    // no request to publish it for: it then goes to the terminal. Called from
    // both threads, never at the same time. Must not throw.
    using publisher = std::function<bool(const std::string& text, int otype)>;

    // On the R thread. On Unix, does nothing if the file descriptors are not
    // open.
    void capture(publisher publish);

    // Publishes what was written so far. On the R thread: does nothing on
    // others, nor in a forked process.
    void flush() noexcept;

    // On the R thread: until the scope ends, the output goes to the terminal.
    class detached_scope
    {
    public:
        detached_scope() noexcept;
        ~detached_scope();

        detached_scope(const detached_scope&) = delete;
        detached_scope& operator=(const detached_scope&) = delete;

    private:
        bool m_previous;
    };

    // The file descriptor of the terminal's stderr, captured or not. On
    // Windows, -1 if there is none.
    int terminal_stderr() noexcept;
}

#endif
