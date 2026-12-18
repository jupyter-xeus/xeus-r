#ifndef XEUS_R_MAINLOOP_HPP
#define XEUS_R_MAINLOOP_HPP

#include <exception>
#include <thread>

#include "xeus-r/xeus_r_config.hpp"
#include "xr_execution_request.hpp"

namespace xeus_r
{
    class session;

    namespace r
    {
#ifndef __EMSCRIPTEN__
        // Runs R's REPL on the calling thread, which started R, while
        // the kernel runs on kernel_thread. Never returns: R's REPL
        // owns process termination.
        [[noreturn]] XEUS_R_API void run_native_mainloop(
            session& session,
            std::thread& kernel_thread,
            std::exception_ptr& kernel_error
        );

        // Kernel thread, while no request comes: runs R's event handlers
        // that are ready, on R's thread, as R's own console does while it
        // waits for input: later's callbacks, httpuv's, and those of other
        // packages that register input handlers. They run as requests do,
        // so they can send messages to the frontend, as comms do.
        XEUS_R_API void run_event_handlers(session& session);
#endif

        // Starts R's REPL on the kernel thread, which started R
        // (WebAssembly). execute_native() then drives it one console
        // line at a time until each request completes.
        void start_stepping_repl(session& session);

        execution_outcome execute_native(
            session& session,
            const std::string& code,
            int execution_count,
            bool silent,
            bool allow_stdin
        );
    }
}

#endif
