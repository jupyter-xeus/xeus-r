#include "xr_repl_driver.hpp"
#include "xr_safe.hpp"
#include "xr_internals.hpp"
#include "rtools.hpp"
#include "xr_task_callbacks.hpp"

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
            m_state.emplace(
                cpp11::safe[R_NewEnv](
                    R_EmptyEnv,
                    TRUE,
                    29
                )
            );

            m_value_symbol = Rf_install("value");

            cpp11::safe[Rf_defineVar](
                m_value_symbol,
                R_NilValue,
                m_state->data()
            );

            // The runtime keeps the state, out of the user's
            // workspace (src/r/repl.R).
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
        task_callbacks::detach();
        m_outer_context = nullptr;

        m_state.reset();
    }


    repl_driver::iteration_status
    repl_driver::check_completion()
    {
        if (!awaiting_completion())
        {
            return iteration_status::idle;
        }

        m_delivery_state = delivery_state::idle;

        Rf_defineVar(
            m_value_symbol,
            R_NilValue,
            m_state->data()
        );

        return task_callbacks::end()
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
        const repl::evaluation_result& result,
        bool print,
        bool shown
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

        m_code = print
            ? "base::as.environment(\"tools:xeus-r\")$.xr.runtime$the$repl$value\n"
            : "base::invisible(base::as.environment(\"tools:xeus-r\")$.xr.runtime$the$repl$value)\n";
        m_expression = result.expression;
        m_shown = shown;

        if (consume_nested_console())
        {
            m_delivery_state = delivery_state::deferred;

            return " \n";
        }

        return start_delivery();
    }

    const char* repl_driver::resume_delivery()
    {
        if (!has_deferred_delivery())
        {
            throw std::logic_error(
                "No deferred result"
            );
        }

        return start_delivery();
    }

    const char* repl_driver::start_delivery()
    {
        // User code may have detached tools:xeus-r, which the expression
        // reads, or removed the completion callback.
        invoke_runtime_fn("repl_ensure_api");
        task_callbacks::attach();

        task_callbacks::begin(m_expression, m_shown, m_outer_context);

        m_delivery_state =
            delivery_state::awaiting_completion;

        return m_code;
    }

    void repl_driver::abort_delivery() noexcept
    {
        task_callbacks::end();

        m_delivery_state = delivery_state::idle;
        m_code = nullptr;
        m_expression = nullptr;
        m_shown = false;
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
