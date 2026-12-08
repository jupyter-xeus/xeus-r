#include <cpp11.hpp>
#include "xr_conditions.hpp"
#include "rtools.hpp"
#include "xr_safe.hpp"

namespace xeus_r::r
{
    // Must run in the native REPL context.
    // May perform an R non-local exit.
    void conditions_initialize()
    {
        SEXP package = PROTECT(
            Rf_mkString("hera")
        );

        SEXP ns = PROTECT(
            R_FindNamespace(package)
        );

        SEXP call = PROTECT(
            Rf_lang1(
                Rf_install("conditions_initialize")
            )
        );

        Rf_eval(call, ns);

        UNPROTECT(3);
    }

    void conditions_reset()
    {
        safe_execute([]() {
            invoke_hera_fn("conditions_reset");
        });
    }

    std::optional<execution_error> conditions_diagnostics()
    {
        return safe_execute([]()
            -> std::optional<execution_error>
        {
            cpp11::sexp diagnostics =
                invoke_hera_fn("conditions_diagnostics");

            if (diagnostics.data() == R_NilValue)
            {
                return std::nullopt;
            }

            cpp11::list fields(diagnostics.data());

            return execution_error{
                cpp11::as_cpp<std::string>(fields.at(0)),
                cpp11::as_cpp<std::string>(fields.at(1)),
                {}
            };
        });
    }

}
