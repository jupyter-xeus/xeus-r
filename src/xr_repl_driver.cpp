#include "xr_repl_driver.hpp"
#include "xr_safe.hpp"
#include "xr_internals.hpp"

#include <cpp11/function.hpp>

#include <stdexcept>

namespace xeus_r::r
{
    void repl_driver::initialize()
    {
        if (m_state)
        {
            throw std::logic_error(
                "REPL driver already initialized"
            );
        }

        safe_execute([&]() {
            SEXP symbol = Rf_install(".xeus_r_repl");

            if (Rf_findVarInFrame(R_GlobalEnv, symbol)
                != R_UnboundValue)
            {
                throw std::logic_error(
                    "REPL state binding already exists"
                );
            }

            m_state.emplace(
                cpp11::safe[R_NewEnv](
                    R_EmptyEnv,
                    TRUE,
                    29
                )
            );

            m_value_symbol = Rf_install("value");
            m_completed_symbol = Rf_install("completed");

            m_false.emplace(
                cpp11::safe[Rf_ScalarLogical](FALSE)
            );

            m_true.emplace(
                cpp11::safe[Rf_ScalarLogical](TRUE)
            );

            cpp11::safe[Rf_defineVar](
                m_value_symbol,
                R_NilValue,
                m_state->data()
            );

            cpp11::safe[Rf_defineVar](
                m_completed_symbol,
                m_false->data(),
                m_state->data()
            );

            cpp11::safe[Rf_defineVar](
                symbol,
                m_state->data(),
                R_GlobalEnv
            );

            const char* code = R"R(
                base::local({
                    state <- .xeus_r_repl

                    base::addTaskCallback(
                        function(expr, value, ok, visible) {
                            if (base::sys.nframe() == 1L) {
                                state$completed <- ok
                            }

                            TRUE
                        },
                        name = "xeus_r_repl_completion"
                    )
                })
            )R";

            cpp11::sexp text = cpp11::as_sexp(code);

            ParseStatus status = PARSE_NULL;

            cpp11::sexp expressions =
                cpp11::safe[R_ParseVector](
                    text,
                    -1,
                    &status,
                    R_NilValue
                );

            if (status != PARSE_OK ||
                Rf_xlength(expressions.data()) != 1)
            {
                throw std::runtime_error(
                    "Cannot parse REPL task callback"
                );
            }

            cpp11::safe[Rf_eval](
                VECTOR_ELT(expressions.data(), 0),
                R_GlobalEnv
            );
        });
    }

    void repl_driver::shutdown()
    {
        if (!m_state)
        {
            return;
        }

        safe_execute([&]() {
            cpp11::package("base")["removeTaskCallback"](
                "xeus_r_repl_completion"
            );

            cpp11::package("base")["rm"](
                ".xeus_r_repl",
                cpp11::named_arg("envir") = R_GlobalEnv
            );
        });

        abort_delivery();
        m_outer_context = nullptr;

        m_state.reset();
        m_false.reset();
        m_true.reset();
    }


    repl_driver::iteration_status
    repl_driver::check_completion()
    {
        if (!awaiting_completion())
        {
            return iteration_status::idle;
        }
        SEXP completed = Rf_findVarInFrame(
            m_state->data(),
            m_completed_symbol
        );

        const bool success =
            TYPEOF(completed) == LGLSXP &&
            Rf_xlength(completed) == 1 &&
            LOGICAL_ELT(completed, 0) == TRUE;

        m_delivery_state = delivery_state::idle;

        Rf_defineVar(
            m_value_symbol,
            R_NilValue,
            m_state->data()
        );

        return success
            ? iteration_status::completed
            : iteration_status::failed;
    }


    void repl_driver::capture_outer_context() noexcept
    {
        if (m_outer_context == nullptr)
        {
            m_outer_context = R_GlobalContext;
        }
    }

    bool repl_driver::is_outer_context() const noexcept
    {
        return m_outer_context != nullptr &&
            m_outer_context == R_GlobalContext;
    }

    void repl_driver::begin_evaluation() noexcept
    {
        m_nested_console_returned = false;
    }

    void repl_driver::note_nested_console(
        bool evaluating
    ) noexcept
    {
        if (evaluating)
        {
            m_nested_console_returned = true;
        }
    }

    const char* repl_driver::deliver(
        repl::evaluation_result result
    )
    {
        if (!m_state)
        {
            throw std::logic_error(
                "REPL driver not initialized"
            );
        }

        if (m_delivery_state != delivery_state::idle)
        {
            throw std::logic_error(
                "Previous result is still pending"
            );
        }

        Rf_defineVar(
            m_value_symbol,
            result.value,
            m_state->data()
        );

        Rf_defineVar(
            m_completed_symbol,
            m_false->data(),
            m_state->data()
        );

        const char* code = result.visible
            ? ".xeus_r_repl$value\n"
            : "base::invisible(.xeus_r_repl$value)\n";

        if (consume_nested_console())
        {
            m_nested_console_returned = false;
            m_deferred_code = code;
            m_delivery_state = delivery_state::deferred;

            return " \n";
        }

        m_delivery_state =
            delivery_state::awaiting_completion;

        return code;
    }

    const char* repl_driver::resume_delivery()
    {
        if (!has_deferred_delivery())
        {
            throw std::logic_error(
                "No deferred result"
            );
        }

        Rf_defineVar(
            m_completed_symbol,
            m_false->data(),
            m_state->data()
        );

        const char* code = m_deferred_code;

        m_deferred_code = nullptr;

        m_delivery_state =
            delivery_state::awaiting_completion;

        return code;
    }

    void repl_driver::abort_delivery() noexcept
    {
        m_delivery_state = delivery_state::idle;
        m_deferred_code = nullptr;
        m_nested_console_returned = false;
    }

    bool repl_driver::awaiting_completion() const noexcept
    {
        return m_delivery_state ==
            delivery_state::awaiting_completion;
    }

    bool repl_driver::has_deferred_delivery() const noexcept
    {
        return m_delivery_state == delivery_state::deferred;
    }

    bool repl_driver::consume_nested_console() noexcept
    {
        const bool returned = m_nested_console_returned;

        m_nested_console_returned = false;

        return returned;
    }
}
