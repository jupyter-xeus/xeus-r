#include "xr_render.hpp"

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

        // A cell's earlier values are printed, as R's console prints
        // them (#239). ggplot objects are printed too, so that the plot is
        // captured from the graphics device. The last value is represented
        // by hera's mime_bundle() when hera has a method for its class, or
        // as the text print() writes.
        if (!final || Rf_inherits(value, "ggplot"))
        {
            return result_delivery::native_print;
        }

        return result_delivery::mime_bundle;
    }
}
