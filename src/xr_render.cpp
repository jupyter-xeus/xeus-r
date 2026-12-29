#include "xr_render.hpp"

#include <cpp11.hpp>

#include "rtools.hpp"
#include "xr_safe.hpp"

namespace xeus_r::r
{
    namespace
    {
        // Whether hera has a mime_bundle() method for the value's class.
        bool has_mime_bundle(SEXP value)
        {
            // The missing argument, the value of quote(expr = ), can't be
            // an argument of an R function.
            if (value == R_MissingArg)
            {
                return false;
            }

            return safe_execute([&]() {
                // Quoted: the value may be a call or a symbol.
                cpp11::sexp quoted = cpp11::safe[Rf_lang2](
                    R_QuoteSymbol,
                    value
                );

                return cpp11::as_cpp<bool>(
                    invoke_runtime_fn("hera_has_mime_bundle", quoted)
                );
            });
        }
    }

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

        // ggplot objects are printed, so that the plot is captured from
        // the graphics device.
        if (Rf_inherits(value, "ggplot"))
        {
            return result_delivery::native_print;
        }

        // The last value is the cell's result: hera's mime_bundle()
        // represents it when hera has a method for its class, or else it
        // is the text print() writes.
        if (final)
        {
            return result_delivery::execute_result;
        }

        // Earlier values with a method are represented the same way, where
        // they are in the cell. R prints the others, as its console does.
        return has_mime_bundle(value)
            ? result_delivery::display_data
            : result_delivery::native_print;
    }

    void publish_display(const rendered_value& value)
    {
        safe_execute([&]() {
            invoke_runtime_fn(
                "display_rendered",
                value.data,
                value.metadata
            );
        });
    }
}
