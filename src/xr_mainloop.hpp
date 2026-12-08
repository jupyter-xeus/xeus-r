#ifndef XEUS_R_MAINLOOP_HPP
#define XEUS_R_MAINLOOP_HPP

#include <exception>
#include <thread>

#include "xeus-r/xeus_r_config.hpp"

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
    }
}

#endif

#endif
