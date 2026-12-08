#include "xr_repl.hpp"
#include "xr_internals.hpp"

namespace xeus_r::r
{
    SEXP repl::evaluate_expression(void* data)
    {
        auto* context =
            static_cast<evaluation_context*>(data);

        auto* self = context->self;
        self->m_evaluating = true;

        self->m_evaluating = true;
        ++self->m_index;

        R_Srcref = context->srcref;

        SEXP value = Rf_eval(
            context->expression,
            R_GlobalEnv
        );

        self->m_result_visible = R_Visible == TRUE;

        SET_VECTOR_ELT(
            self->m_result_slot->data(),
            0,
            value
        );

        self->m_has_result = true;

        return value;
    }

    void repl::evaluation_cleanup(
        void* data,
        Rboolean jump
    )
    {
        auto* context =
            static_cast<evaluation_context*>(data);

        context->self->m_evaluating = false;

        R_Srcref = context->previous_srcref;

        if (jump == TRUE)
        {
            context->self->m_aborted = true;
            context->self->m_has_result = false;
        }
    }

    repl::evaluation_result repl::evaluate_next()
    {
        SEXP expr = expression();
        SEXP ref = srcref();

        SEXP previous_srcref = PROTECT(R_Srcref);

        evaluation_context context{
            this,
            expr,
            ref,
            previous_srcref
        };

        m_has_result = false;
        m_result_visible = false;

        SET_VECTOR_ELT(
            m_result_slot->data(),
            0,
            R_NilValue
        );

        R_UnwindProtect(
            evaluate_expression,
            &context,
            evaluation_cleanup,
            &context,
            nullptr
        );

        UNPROTECT(1);

        return result();
    }
}
