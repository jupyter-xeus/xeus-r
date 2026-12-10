#ifndef XEUS_R_MAINLOOP_HPP
#define XEUS_R_MAINLOOP_HPP

#include <exception>
#include <thread>

#include "xeus-r/xeus_r_config.hpp"
#include "xr_execution_request.hpp"

#ifndef __EMSCRIPTEN__
// R's REPL on its own thread, beside the kernel thread.
#define XEUS_R_NATIVE_MAINLOOP_AVAILABLE
#endif

namespace xeus_r
{
    class session;

    namespace r
    {
#ifdef XEUS_R_NATIVE_MAINLOOP_AVAILABLE
        // Runs R's REPL on the calling thread, which started R, while
        // the kernel runs on kernel_thread. Never returns: R's REPL
        // owns process termination.
        [[noreturn]] XEUS_R_API void run_native_mainloop(
            session& session,
            std::thread& kernel_thread,
            std::exception_ptr& kernel_error
        );
#endif

        // Starts R's REPL on the kernel thread, which started R
        // (WebAssembly). execute_native() then drives it one console
        // line at a time until each request completes.
        void start_stepping_repl(session& session);

        bool native_mainloop_active() noexcept;

        execution_outcome execute_native(
            session& session,
            const std::string& code,
            int execution_count,
            bool silent
        );
    }
}

#endif
