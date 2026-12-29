#ifndef XEUS_R_TASK_CALLBACKS_HPP
#define XEUS_R_TASK_CALLBACKS_HPP

#include "xr_internals.hpp"

// R's task callbacks, addTaskCallback(), for the expressions of a cell.
//
// The kernel evaluates each expression itself, then hands its value to R's
// REPL with an expression of its own (xr_repl_driver.hpp). R would give that
// expression to the callbacks. The kernel puts itself in front of each
// callback of R's list instead, whether it is an R function or a package's
// C routine, so that it receives the expression of the cell, and whether its
// value is shown.
//
// R has a single list of callbacks, and so has the kernel. R thread only.
namespace xeus_r::r::task_callbacks
{
    // Registers the kernel's own callback, which records that a delivery
    // completed, unless it is registered, and finds new callbacks.
    //
    // R only gives access to the callbacks that follow a known one: attach
    // before R starts, so that the kernel's callback is the first, before
    // those of the user's profile.
    void attach();

    // Gives R's callbacks back as they were registered.
    void detach();

    // The next expression R's REPL evaluates in `context`, a value of
    // R_GlobalContext, stands for `expression`, which must stay protected
    // until end(). `shown` says whether its value is.
    void begin(SEXP expression, bool shown, const void* context) noexcept;

    // Whether that expression completed: false if it was not evaluated, or
    // if printing its value failed.
    bool end() noexcept;
}

#endif
