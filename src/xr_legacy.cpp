#include "xr_legacy.hpp"

#include <vector>

#include <cpp11.hpp>

#include "rtools.hpp"

namespace xeus_r::r
{
    execution_outcome legacy_execute(
        const std::string& code,
        int execution_count,
        bool silent
    )
    {
        execution_outcome outcome{execution_status::completed};

        cpp11::sexp value = invoke_hera_fn(
            "legacy_execute",
            cpp11::as_sexp(code),
            cpp11::as_sexp(execution_count),
            cpp11::as_sexp(silent)
        );

        if (Rf_inherits(value, "error_reply"))
        {
            // hera's error_reply: list(ename, evalue[, traceback]).
            cpp11::list error(value.data());

            execution_error reply{
                cpp11::as_cpp<std::string>(error["ename"]),
                cpp11::as_cpp<std::string>(error["evalue"]),
                {}
            };

            if (error.size() > 2)
            {
                reply.traceback =
                    cpp11::as_cpp<std::vector<std::string>>(error.at(2));
            }

            outcome.status = execution_status::evaluation_error;
            outcome.error = std::move(reply);
        }
        else if (Rf_inherits(value, "execution_result"))
        {
            cpp11::list output(value.data());

            outcome.result = rendered_value{
                cpp11::as_cpp<std::string>(output.at(0)),
                cpp11::as_cpp<std::string>(output.at(1))
            };
        }

        return outcome;
    }
}
