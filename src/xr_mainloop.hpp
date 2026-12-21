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
#endif

        // Starts R's REPL on the kernel thread, which started R
        // (WebAssembly). execute_native() then drives it one console
        // line at a time until each request completes.
        void start_stepping_repl(session& session);

        // While one is alive, console input is unavailable, as in a
        // request whose allow_stdin is false: R code that asks for input,
        // with readline() for example, gets an error instead of sending an
        // input request. The kernel evaluates user expressions in one. On
        // the R thread.
        class input_unavailable_scope
        {
        public:

            input_unavailable_scope();
            ~input_unavailable_scope();

            input_unavailable_scope(const input_unavailable_scope&) = delete;
            input_unavailable_scope& operator=(const input_unavailable_scope&) = delete;
        };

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
