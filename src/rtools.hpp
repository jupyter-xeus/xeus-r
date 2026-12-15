#ifndef XEUS_R_RTOOLS_HPP
#define XEUS_R_RTOOLS_HPP

#include <cpp11/sexp.hpp>
#include <cpp11/as.hpp>
#include <cpp11/protect.hpp>
#include <utility>

#include "xr_runtime.hpp"

#include <Rinternals.h>

namespace xeus_r {
namespace r {

// Calls the R runtime's function `name` (src/r). The call names the
// function and is evaluated in the runtime, so that R's call stack and
// tracebacks show the name rather than the function's body.
template <class... Args>
cpp11::sexp invoke_runtime_fn(
    const char* name,
    Args&&... args
)
{
    // Throws if the runtime is not loaded, or has no such function.
    runtime_fn(name);

    cpp11::sexp call = cpp11::safe[Rf_allocVector](
        LANGSXP,
        sizeof...(Args) + 1
    );

    SEXP node = call;
    SETCAR(node, cpp11::safe[Rf_install](name));

    // Each argument is stored in the call as soon as it is created, so
    // the call protects it.
    ((node = CDR(node),
      SETCAR(node, cpp11::as_sexp(std::forward<Args>(args)))), ...);

    return cpp11::safe[Rf_eval](call, runtime_env());
}

// A new object of the runtime's R6 class `klass` (src/r/comm.R).
template <class... Args>
cpp11::sexp new_runtime_r6(
    const char* klass,
    SEXP xp,
    Args&&... args
)
{
    return invoke_runtime_fn(
        "r6_new",
        klass,
        xp,
        std::forward<Args>(args)...
    );
}

}
}

#endif
