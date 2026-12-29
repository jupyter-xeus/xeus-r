#include "xr_repl_step.hpp"

#include <csetjmp>
#include <cstdlib>
#include <stdexcept>

#include <cpp11.hpp>

#include "xr_safe.hpp"
#include "xr_internals.hpp"

#include <Rembedded.h>

namespace xeus_r::r
{
    namespace
    {
        // Continuation token of the step context, preserved for the
        // session: R_UnwindProtect() with a token protects nothing,
        // which matters because R_ReplDLLdo1() resets the protection
        // stack.
        SEXP step_continuation = nullptr;

        // Target of the jump out of the step's cleanup. Steps are not
        // nested, so a single buffer suffices.
        std::jmp_buf step_jump;

        SEXP do_step(void* data)
        {
            *static_cast<volatile int*>(data) = R_ReplDLLdo1();

            return R_NilValue;
        }

        SEXP do_end(void*)
        {
            // end_Rmainloop(), without its trailing newline.
            R_CleanUp(SA_DEFAULT, 0, 1);

            return R_NilValue;
        }

        void leave_step(void*, Rboolean jump)
        {
            if (jump)
            {
                // Stop the jump to R's top level here: its SETJMP frame
                // (R_ReplDLLinit()) has returned.
                std::longjmp(step_jump, 1);
            }
        }
    }

    void repl_step_initialize()
    {
        if (step_continuation != nullptr)
        {
            throw std::logic_error(
                "R REPL stepping already initialized"
            );
        }

        safe_execute([]() {
            SEXP continuation = R_MakeUnwindCont();
            R_PreserveObject(continuation);
            step_continuation = continuation;
        });

        R_ReplDLLinit();
    }

    repl_step_status repl_step()
    {
        if (step_continuation == nullptr)
        {
            throw std::logic_error(
                "R REPL stepping not initialized"
            );
        }

        // Written by the step, read only when it returns normally.
        volatile int status = 0;

        if (setjmp(step_jump))
        {
            // What run_Rmainloop() does after its own SETJMP: make R's
            // top level the current context again and discard the
            // console input of the expression that jumped. The contexts
            // above have been unwound, and the globals restored to their
            // state at the step's context, by R's jump to it.
            R_ReplDLLinit();

            return repl_step_status::toplevel_jump;
        }

        R_UnwindProtect(
            do_step,
            const_cast<int*>(&status),
            leave_step,
            nullptr,
            step_continuation
        );

        if (status < 0)
        {
            // EOF can leave the console parser partway through input.
            R_ReplDLLinit();
            return repl_step_status::end_of_input;
        }

        return repl_step_status::completed;
    }

    void repl_step_leave()
    {
        std::longjmp(step_jump, 1);
    }

    void repl_step_end()
    {
        if (step_continuation == nullptr)
        {
            throw std::logic_error(
                "R REPL stepping not initialized"
            );
        }

        if (setjmp(step_jump))
        {
            R_ReplDLLinit();
        }

        R_UnwindProtect(
            do_end,
            nullptr,
            leave_step,
            nullptr,
            step_continuation
        );

        // R_CleanUp() exits the process.
        std::abort();
    }
}
