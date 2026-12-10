#ifndef XEUS_R_REPL_DRIVER_HPP
#define XEUS_R_REPL_DRIVER_HPP

#include <optional>

#include <cpp11.hpp>

#include "xr_repl.hpp"

namespace xeus_r::r
{
    class repl_driver
    {
    public:
        enum class iteration_status
        {
            idle,
            completed,
            failed
        };

        repl_driver() = default;
        ~repl_driver() = default;

        repl_driver(const repl_driver&) = delete;
        repl_driver& operator=(const repl_driver&) = delete;

        repl_driver(repl_driver&&) = delete;
        repl_driver& operator=(repl_driver&&) = delete;

        void initialize();
        void shutdown();

        const char* deliver(repl::evaluation_result result);

        iteration_status check_completion();

        bool awaiting_completion() const noexcept;

        void capture_outer_context() noexcept;
        void reset_outer_context() noexcept;
        bool is_outer_context() const noexcept;

        void begin_evaluation() noexcept;

        void note_nested_console(bool evaluating) noexcept;

        bool has_deferred_delivery() const noexcept;

        const char* resume_delivery();

        void abort_delivery() noexcept;
        bool consume_nested_console() noexcept;

    private:
        std::optional<cpp11::sexp> m_state;

        SEXP m_value_symbol = R_NilValue;
        SEXP m_completed_symbol = R_NilValue;

        std::optional<cpp11::sexp> m_false;
        std::optional<cpp11::sexp> m_true;

        enum class delivery_state
        {
            idle,
            deferred,
            awaiting_completion
        };

        delivery_state m_delivery_state = delivery_state::idle;

        const char* m_deferred_code = nullptr;

        bool m_nested_console_returned = false;
        const void* m_outer_context = nullptr;
    };
}

#endif
