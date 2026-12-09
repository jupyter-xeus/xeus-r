#ifndef XEUS_R_MAINLOOP_HPP
#define XEUS_R_MAINLOOP_HPP

#include <exception>
#include <thread>

#include "xeus-r/xeus_r_config.hpp"
#include "xr_execution_request.hpp"

#if !defined(_WIN32) && !defined(__EMSCRIPTEN__)

#define XEUS_R_NATIVE_MAINLOOP_AVAILABLE

namespace xeus_r
{
    class session;

    namespace r
    {
        [[noreturn]] XEUS_R_API void run_native_mainloop(
            session& session,
            std::thread& kernel_thread,
            std::exception_ptr& kernel_error
        );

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

#endif
