#ifndef XEUS_R_RTOOLS_HPP
#define XEUS_R_RTOOLS_HPP

#include <cpp11/sexp.hpp>
#include <cpp11/function.hpp>
#include <utility>
#include <string>

namespace xeus_r {
namespace r {

// Convert a CHARSXP to an owning UTF-8 C++ string.
inline std::string as_utf8(SEXP value)
{
    void* vmax = vmaxget();
    std::string result(Rf_translateCharUTF8(value));
    vmaxset(vmax);
    return result;
}

// Create an unprotected scalar R character vector from UTF-8 bytes.
inline SEXP utf8_string(const std::string& value)
{
    return Rf_ScalarString(Rf_mkCharCE(value.c_str(), CE_UTF8));
}

// Arguments are borrowed SEXP handles and must remain rooted
// throughout the call.
//
// Returned cpp11::sexp handles preserve their underlying R
// objects independently of the lifetime of the arguments.
//
// These helpers must execute on the R-owning thread, within
// an appropriate R execution boundary.

inline cpp11::sexp r_pairlist(SEXP head)
{
    return cpp11::safe[Rf_cons](head, R_NilValue);
}

template <class... Types>
cpp11::sexp r_pairlist(SEXP head, Types... tail)
{
    cpp11::sexp rest = r_pairlist(tail...);

    return cpp11::safe[Rf_cons](head, rest.data());
}

inline cpp11::sexp r_call(SEXP head)
{
    return cpp11::safe[Rf_lcons](head, R_NilValue);
}

template <class... Types>
cpp11::sexp r_call(SEXP head, Types... tail)
{
    cpp11::sexp rest = r_pairlist(tail...);

    return cpp11::safe[Rf_lcons](head, rest.data());
}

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
