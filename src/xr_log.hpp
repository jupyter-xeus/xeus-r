#ifndef XEUS_R_LOG_HPP
#define XEUS_R_LOG_HPP

#include <string>

namespace xeus_r::log
{
    // Writes a line to the kernel's log: its stderr, which the Jupyter
    // server shows, and the regular file XEUS_R_LOG_FILE names, if any. This is
    // the log of the kernel's own events, with a level, as opposed to
    // xeus's protocol log, which records Jupyter messages. Lines of
    // `message` after the first are indented.
    //
    // Safe to call from any thread: writes are serialised. It never
    // throws, and a broken stderr, as when the Jupyter server that started
    // the kernel is gone, neither raises SIGPIPE nor stops the file log.
    //
    // Returns whether the line was written to at least one of them.
    bool write(const std::string& level, const std::string& message) noexcept;
}

#endif
