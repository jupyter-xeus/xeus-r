#ifndef XEUS_R_RUNTIME_HPP
#define XEUS_R_RUNTIME_HPP

#include <cpp11/R.hpp>

namespace xeus_r::r
{
    // The kernel's R runtime: the R code of src/r, embedded in the kernel,
    // sourced into an environment that the kernel keeps for its lifetime.
    // R code reaches it as .xr.runtime in tools:xeus-r, where the runtime
    // attaches its API for R code, such as the hera package (src/r/api.R).

    // Sources the runtime, then initializes the session (runtime_init() in
    // src/r/init.R). Call it once, on the R thread, in an R execution
    // context such as safe_execute(). Throws if the runtime is already
    // loaded.
    void runtime_load();

    // The runtime environment, or R_NilValue before runtime_load().
    SEXP runtime_env() noexcept;

    // The runtime's function `name`. Throws if there is none.
    SEXP runtime_fn(const char* name);
}

#endif
