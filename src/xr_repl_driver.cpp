#include "xr_repl_driver.hpp"
#include "xr_safe.hpp"
#include "xr_internals.hpp"
#include "rtools.hpp"

#include <stdexcept>

#include <Rversion.h>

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

            // The runtime keeps the state, out of the user's
            // workspace, and registers the completion callback
            // (src/r/repl.R).
            invoke_runtime_fn("repl_attach", m_state->data());
        });
    }

    void repl_driver::shutdown()
    {
        if (!m_state)
        {
            return;
        }

        safe_execute([&]() {
            invoke_runtime_fn("repl_detach");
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

        // The delivery ends here, before the flag is read: if reading it
        // fails, nothing of it is left, neither the state nor the value
        // (#356).
        m_delivery_state = delivery_state::idle;

        Rf_defineVar(
            m_value_symbol,
            R_NilValue,
            m_state->data()
        );

#if R_VERSION >= R_Version(4, 6, 0)
        // The completion callback binds a value. Anything else, such as a
        // promise or an active binding, which reading would run, is code
        // that replaced the flag: the delivery failed.
        if (R_GetBindingType(m_completed_symbol, m_state->data()) !=
            R_BindingTypeValue)
        {
            return iteration_status::failed;
        }
#endif

        // Not Rf_findVarInFrame(), which R 4.6 no longer declares. Unbound,
        // it is NULL. Before R 4.6, it forces a promise, which can fail.
        SEXP completed = R_getVarEx(
            m_completed_symbol,
            m_state->data(),
            FALSE,
            R_NilValue
        );

        const bool success =
            TYPEOF(completed) == LGLSXP &&
            Rf_xlength(completed) == 1 &&
            LOGICAL_ELT(completed, 0) == TRUE;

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

    void repl_driver::reset_outer_context() noexcept
    {
        m_outer_context = nullptr;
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

        // User code may have removed the completion callback.
        invoke_runtime_fn("repl_ensure_completion");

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
            ? "base::as.environment(\"tools:xeus-r\")$.xr.runtime$the$repl$value\n"
            : "base::invisible(base::as.environment(\"tools:xeus-r\")$.xr.runtime$the$repl$value)\n";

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

        invoke_runtime_fn("repl_ensure_completion");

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
