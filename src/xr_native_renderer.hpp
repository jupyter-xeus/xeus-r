#ifndef XEUS_R_NATIVE_RENDERER_HPP
#define XEUS_R_NATIVE_RENDERER_HPP

#include <optional>

#include <cpp11/sexp.hpp>

#include "xr_rendered_value.hpp"
#include "xr_stepping.hpp"

namespace xeus_r::r
{
    class native_renderer
    {
    public:
        void prepare(SEXP value);
        void evaluate();
        rendered_value result() const;
        void clear();

        bool evaluating() const noexcept;
        bool aborted() const noexcept;
        bool has_result() const noexcept;

    private:
        struct evaluation_context
        {
            native_renderer* self;
            SEXP previous_srcref;
            Rboolean previous_visible;
        };

        static SEXP evaluate_call(void* data);
        static void evaluation_cleanup(
            void* data,
            Rboolean jump
        );

        std::optional<cpp11::sexp> m_call;
        std::optional<cpp11::sexp> m_result_slot;
        std::optional<suspended_stepping> m_suspended_stepping;

        bool m_evaluating = false;
        bool m_aborted = false;
        bool m_has_result = false;
    };
}

#endif
