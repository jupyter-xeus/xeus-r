#ifndef XEUS_R_RTOOLS_HPP
#define XEUS_R_RTOOLS_HPP

#include <cpp11/sexp.hpp>

namespace xeus_r {
namespace r {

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

template <class... Types>
cpp11::sexp invoke_hera_fn(const char* f, Types... args)
{
    SEXP sym_hera = cpp11::safe[Rf_install]("hera");
    SEXP sym_hera_call = cpp11::safe[Rf_install]("hera_call");
    SEXP sym_triple_colon = cpp11::safe[Rf_install](":::");

    cpp11::sexp fn = r_call(
        sym_triple_colon,
        sym_hera,
        sym_hera_call
    );

    cpp11::sexp name = cpp11::safe[Rf_mkString](f);

    cpp11::sexp call = r_call(
        fn.data(),
        name.data(),
        args...
    );

    return cpp11::safe[Rf_eval](call.data(), R_GlobalEnv);
}

template <class... Types>
cpp11::sexp new_hera_r6(
    const char* klass,
    SEXP xp,
    Types... args
)
{
    SEXP sym_hera = cpp11::safe[Rf_install]("hera");
    SEXP sym_hera_new = cpp11::safe[Rf_install]("hera_new");
    SEXP sym_triple_colon = cpp11::safe[Rf_install](":::");

    cpp11::sexp fn = r_call(
        sym_triple_colon,
        sym_hera,
        sym_hera_new
    );

    cpp11::sexp name = cpp11::safe[Rf_mkString](klass);

    cpp11::sexp call = r_call(
        fn.data(),
        name.data(),
        xp,
        args...
    );

    return cpp11::safe[Rf_eval](call.data(), R_GlobalEnv);
}

}
}

#endif
