#include <cpp11.hpp>
#include "xr_conditions.hpp"
#include "rtools.hpp"
#include "xr_safe.hpp"
#include "xr_repl.hpp"

namespace xeus_r::r
{
    // Must run in the native REPL context.
    // May perform an R non-local exit.
    void conditions_initialize()
    {
        SEXP runtime = runtime_env();

        // The native REPL host presents uncaught errors as Jupyter
        // error messages.
        SEXP call = PROTECT(
            Rf_lang2(
                Rf_install("conditions_initialize"),
                Rf_ScalarLogical(TRUE)
            )
        );

        Rf_eval(call, runtime);

        UNPROTECT(1);
    }

    void conditions_input_unavailable()
    {
        SEXP runtime = runtime_env();

        SEXP call = PROTECT(
            Rf_lang1(Rf_install("conditions_input_unavailable"))
        );

        Rf_eval(call, runtime);

        UNPROTECT(1);
    }

    bool conditions_presentation_end()
    {
        return safe_execute([]() {
            auto restored = invoke_runtime_fn(
                "conditions_presentation_end"
            );

            return cpp11::as_cpp<bool>(restored.data());
        });
    }

    void conditions_reset()
    {
        safe_execute([]() {
            invoke_runtime_fn("conditions_reset");
        });
    }

    std::optional<execution_error> conditions_parse_diagnostics(
        const std::string& code,
        int execution_count
    )
    {
        auto diagnostics = safe_execute([&]() {
            return invoke_runtime_fn(
                "conditions_parse_diagnostics",
                cpp11::as_sexp(code),
                cpp11::as_sexp(cell_filename(execution_count))
            );
        });

        if (diagnostics.data() == R_NilValue)
        {
            return std::nullopt;
        }

        auto fields = safe_execute([&]() {
            return cpp11::as_cpp<std::vector<std::string>>(
                diagnostics.data()
            );
        });

        if (fields.size() != 2)
        {
            return std::nullopt;
        }

        return execution_error{
            std::move(fields[0]),
            std::move(fields[1]),
            {}
        };
    }

    std::optional<cpp11::sexp> conditions_parse_error_cell(
        const std::string& code,
        int execution_count,
        bool incomplete
    )
    {
        auto expressions = safe_execute([&]() {
            return invoke_runtime_fn(
                "conditions_parse_error_cell",
                cpp11::as_sexp(code),
                cpp11::as_sexp(cell_filename(execution_count)),
                cpp11::as_sexp(incomplete)
            );
        });

        if (TYPEOF(expressions.data()) != EXPRSXP ||
            Rf_xlength(expressions.data()) == 0)
        {
            return std::nullopt;
        }

        return expressions;
    }

    std::optional<execution_error> conditions_diagnostics(
        const char* fallback_message
    )
    {
        auto snapshot = safe_execute([]() {
            return invoke_runtime_fn("conditions_snapshot");
        });

        if (snapshot.data() == R_NilValue)
        {
            return std::nullopt;
        }

        SEXP condition = VECTOR_ELT(snapshot.data(), 0);
        SEXP previous = VECTOR_ELT(snapshot.data(), 1);
        SEXP current = VECTOR_ELT(snapshot.data(), 2);

        const bool has_condition =
            condition != R_NilValue;

        const bool has_traceback =
            current != R_NilValue &&
            current != previous;

        if (!has_condition && !has_traceback)
        {
            return std::nullopt;
        }

        execution_error error{
            "REvaluationError",
            fallback_message,
            {}
        };

        if (has_condition)
        {
            try
            {
                error.name = safe_execute([&]() {
                    auto name = invoke_runtime_fn(
                        "conditions_format_name",
                        condition
                    );

                    return cpp11::as_cpp<std::string>(
                        name.data()
                    );
                });
            }
            catch (...)
            {
                // Preserve the fallback condition name.
            }

            error.message = "Unable to format R error condition";

            try
            {
                error.message = safe_execute([&]() {
                    auto message = invoke_runtime_fn(
                        "conditions_format_message",
                        condition
                    );

                    return cpp11::as_cpp<std::string>(
                        message.data()
                    );
                });
            }
            catch (...)
            {
                // Preserve the fallback condition message.
            }
        }

        if (has_condition)
        {
            // The error as R's console prints it (conditions.R).
            try
            {
                error.traceback = safe_execute([&]() {
                    auto formatted = invoke_runtime_fn(
                        "conditions_format_error",
                        condition
                    );

                    return cpp11::as_cpp<std::vector<std::string>>(
                        formatted.data()
                    );
                });
            }
            catch (...)
            {
                // Preserve the error's name and message.
            }

            // Its structure, when a frontend extension wants it.
            try
            {
                safe_execute([&]() {
                    auto bundle = invoke_runtime_fn(
                        "error_data_bundle",
                        condition
                    );

                    if (bundle.data() != R_NilValue)
                    {
                        cpp11::list fields(bundle.data());
                        error.data = rendered_value{
                            cpp11::as_cpp<std::string>(fields["data"]),
                            cpp11::as_cpp<std::string>(fields["metadata"])
                        };
                    }
                });
            }
            catch (...)
            {
                // The error shows as text.
            }
        }
        else if (has_traceback)
        {
            try
            {
                error.traceback = safe_execute([&]() {
                    auto formatted = invoke_runtime_fn(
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
                // Preserve the available condition diagnostics.
            }
        }

        return error;
    }
}
