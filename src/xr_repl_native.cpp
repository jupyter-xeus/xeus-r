#include "xr_repl.hpp"
#include "xr_internals.hpp"

namespace xeus_r::r
{
    SEXP repl::evaluate_expression(void* data)
    {
        auto* context =
            static_cast<evaluation_context*>(data);

        SEXP value = Rf_eval(
            context->expression,
            R_GlobalEnv
        );

        context->visible = R_Visible == TRUE;

        return value;
    }

    void repl::evaluation_cleanup(
        void* data,
        Rboolean jump
    )
    {
        auto* context =
            static_cast<evaluation_context*>(data);

        R_Srcref = context->previous_srcref;

        if (jump == TRUE)
        {
            context->self->m_aborted = true;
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
            previous_srcref,
            false
        };

        advance();

        R_Srcref = ref;

        SEXP value = R_UnwindProtect(
            evaluate_expression,
            &context,
            evaluation_cleanup,
            &context,
            nullptr
        );

        UNPROTECT(1);

        return {
            value,
            context.visible
        };
    }
}
