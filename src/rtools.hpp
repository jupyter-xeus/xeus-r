#ifndef XEUS_R_RTOOLS_HPP
#define XEUS_R_RTOOLS_HPP

#include <cpp11/sexp.hpp>
#include <cpp11/function.hpp>
#include <utility>

namespace xeus_r {
namespace r {

template <class... Args>
cpp11::sexp invoke_hera_fn(
    const char* name,
    Args&&... args
)
{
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
