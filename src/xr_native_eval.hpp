#ifndef XEUS_R_NATIVE_EVAL_HPP
#define XEUS_R_NATIVE_EVAL_HPP

#include <Rinternals.h>

namespace xeus_r::r
{
    struct native_evaluation_result
    {
        SEXP value;
        bool visible;
    };

    // Evaluate in the current R execution context.
    //
    // The result slot must be a rooted VECSXP of length >= 1.
    // The expression and environment must remain rooted.
    //
    // May perform an R non-local exit.
    // The entire caller chain must be unwind-safe.
    native_evaluation_result native_eval(
        SEXP expression,
        SEXP environment,
        SEXP result_slot
    );
}

#endif
