#ifndef XEUS_R_RTOOLS_HPP
#define XEUS_R_RTOOLS_HPP

#include <cpp11/sexp.hpp>
#include <cpp11/function.hpp>
#include <stdexcept>
#include <utility>

#include <Rinternals.h>

namespace xeus_r {
namespace r {

// hera is the kernel's own R package: the kernel cannot run once its
// namespace is unloaded, and must not load a fresh copy, whose state
// (comms, the current cell) would not match the kernel's.
class hera_unloaded_error : public std::runtime_error {
public:
    hera_unloaded_error()
        : std::runtime_error(
            "The hera package was unloaded, and the kernel cannot run "
            "without it. Restart the kernel."
        )
    {
    }
};

// Whether hera's namespace is loaded. Never loads it, unlike
// R_FindNamespace() or cpp11::package().
inline bool hera_loaded()
{
    return R_existsVarInFrame(R_NamespaceRegistry, Rf_install("hera"));
}

// Throws hera_unloaded_error if hera's namespace is not loaded. Call it
// on the R thread before safe_execute(), which reports any C++ exception
// on R's console as well.
inline void require_hera()
{
    if (!hera_loaded())
    {
        throw hera_unloaded_error();
    }
}

template <class... Args>
cpp11::sexp invoke_hera_fn(
    const char* name,
    Args&&... args
)
{
    require_hera();

    auto hera_call = cpp11::package("hera")["hera_call"];

    return hera_call(
        name,
        std::forward<Args>(args)...
    );
}

template <class... Args>
cpp11::sexp new_hera_r6(
    const char* klass,
    SEXP xp,
    Args&&... args
)
{
    auto hera_new = cpp11::package("hera")["hera_new"];

    return hera_new(
        klass,
        xp,
        std::forward<Args>(args)...
    );
}

}
}

#endif
