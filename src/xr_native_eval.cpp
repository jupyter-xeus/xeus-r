#include "xr_native_eval.hpp"
#include "xr_internals.hpp"

namespace xeus_r::r
{
    native_evaluation_result native_eval(
        SEXP expression,
        SEXP environment,
        SEXP result_slot
    )
    {
        SEXP value = Rf_eval(expression, environment);

        const bool visible = R_Visible == TRUE;

        SET_VECTOR_ELT(result_slot, 0, value);

        return {value, visible};
    }
}
