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
        auto error = safe_execute([]()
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

        if (!error)
        {
            return std::nullopt;
        }

        try
        {
            error->traceback = safe_execute([]()
                -> std::vector<std::string>
            {
                cpp11::sexp diagnostics =
                    invoke_hera_fn("conditions_traceback_diagnostics");

                cpp11::list fields(diagnostics.data());

                SEXP previous = fields.at(0);
                SEXP current = fields.at(1);

                if (current == R_NilValue ||
                    current == previous)
                {
                    return {};
                }

                cpp11::sexp formatted = invoke_hera_fn(
                    "conditions_format_traceback",
                    current
                );

                return cpp11::as_cpp<std::vector<std::string>>(
                    formatted.data()
                );
            });
        }
        catch (...)
        {
            // Preserve the original condition diagnostics
            // even if traceback extraction fails.
        }

        return error;
    }
}
