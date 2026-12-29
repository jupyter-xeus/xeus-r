#ifndef XEUS_R_REPL_STEP_HPP
#define XEUS_R_REPL_STEP_HPP

namespace xeus_r::r
{
    // Drives R's REPL one console line at a time, for hosts that cannot
    // give R a never-returning run_Rmainloop() (#248).
    //
    // R_ReplDLLdo1() alone is not enough: R_ReplDLLinit() takes the
    // SETJMP of R's top-level context in its own frame and returns, so a
    // jump to top level (an error, an interrupt, abort restarts) would
    // target a frame that no longer exists. Each step therefore runs
    // inside R_UnwindProtect(). Its context is the only one above R's top
    // level, so every jump to top level passes through it first, and its
    // cleanup leaves for the live frame of repl_step() instead of
    // continuing to R's top level. repl_step() then resets the console as
    // run_Rmainloop() does after its own SETJMP.
    //
    // R_ToplevelExec() is not used: it hides the global calling handlers
    // during the step, and R_ReplDLLdo1() resets the protection stack
    // that R_ToplevelExec() relies on.
    //
    // R thread only. Not reentrant: steps must not be nested.

    enum class repl_step_status
    {
        // R read, and evaluated or buffered, a line of input.
        completed,

        // R_ReadConsole() returned 0: no input is available.
        end_of_input,

        // Evaluation jumped to top level, and the console was reset.
        toplevel_jump
    };

    // Must be called once, from R's top level, before the first step.
    void repl_step_initialize();

    // R's top level only: no R context may be active.
    //
    // No nontrivially destructible automatic objects may remain live in
    // the caller across this call when it is reached through R code.
    repl_step_status repl_step();

    // Leaves the current step, which returns toplevel_jump, without
    // unwinding R's contexts: only for an R session that ends, and that
    // must not exit the process.
    [[noreturn]] void repl_step_leave();

    // Ends the R session as run_Rmainloop() does at the end of console
    // input (end_Rmainloop()): runs .Last, the exit finalizers, and
    // exits the process. R code run there can jump to top level: as with
    // run_Rmainloop(), the console is then reset and the session ends
    // again.
    [[noreturn]] void repl_step_end();
}

#endif
