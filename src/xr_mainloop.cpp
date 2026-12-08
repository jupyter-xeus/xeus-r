#include "xr_mainloop.hpp"

#ifdef XEUS_R_NATIVE_MAINLOOP_AVAILABLE

#include <cstdlib>
#include <iostream>

#include "xeus-r/xsession.hpp"

#ifndef R_INTERFACE_PTRS
#define R_INTERFACE_PTRS
#endif

#include "xr_internals.hpp"
#include <Rinterface.h>

namespace
{
    struct native_console_state
    {
        xeus_r::session& session;
        std::thread& kernel_thread;
        std::exception_ptr& kernel_error;

        decltype(ptr_R_ReadConsole) nested_read_console;

        const void* outer_context = nullptr;
    };

    native_console_state* native_console = nullptr;

    int native_read_console(
        const char* prompt,
        unsigned char* buffer,
        int length,
        int add_to_history
    ) noexcept
    {
        auto& state = *native_console;

        if (state.outer_context == nullptr)
        {
            state.outer_context = R_GlobalContext;
        }

        if (R_GlobalContext != state.outer_context)
        {
            return state.nested_read_console(
                prompt,
                buffer,
                length,
                add_to_history
            );
        }

        try
        {
            while (state.session.dispatch_one())
            {
                // Ordinary session tasks.
            }

            state.kernel_thread.join();

            if (state.kernel_error)
            {
                std::rethrow_exception(
                    state.kernel_error
                );
            }
        }
        catch (const std::exception& e)
        {
            std::cerr << "Native REPL: "
                      << e.what() << std::endl;

            std::exit(EXIT_FAILURE);
        }
        catch (...)
        {
            std::cerr << "Native REPL: unknown exception"
                      << std::endl;

            std::exit(EXIT_FAILURE);
        }

        if (buffer != nullptr && length > 0)
        {
            buffer[0] = '\0';
        }

        return 0;
    }
}

void xeus_r::r::run_native_mainloop(
    xeus_r::session& session,
    std::thread& kernel_thread,
    std::exception_ptr& kernel_error
)
{
    native_console_state state{
        session,
        kernel_thread,
        kernel_error,
        ptr_R_ReadConsole
    };

    native_console = &state;
    ptr_R_ReadConsole = native_read_console;

    run_Rmainloop();

    // Defensive: the native mainloop is not
    // expected to return.
    std::abort();
}

#endif
