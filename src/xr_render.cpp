#include "xr_render.hpp"
#include "xr_safe.hpp"

namespace xeus_r::r
{
    result_delivery select_delivery(
        SEXP value,
        bool visible,
        bool final,
        bool silent
    )
    {
        if (silent || !visible)
        {
            return result_delivery::invisible;
        }

        if (!final)
        {
            return result_delivery::native_print;
        }

        return safe_execute([&]() {
            SEXP rich_display = cpp11::safe[Rf_GetOption1](
                cpp11::safe[Rf_install]("jupyter.rich_display")
            );

            const bool rich =
                TYPEOF(rich_display) == LGLSXP &&
                Rf_xlength(rich_display) == 1 &&
                LOGICAL_ELT(rich_display, 0) == TRUE;

            if (!rich || Rf_inherits(value, "ggplot"))
            {
                return result_delivery::native_print;
            }

            return result_delivery::mime_bundle;
        });
    }
}
