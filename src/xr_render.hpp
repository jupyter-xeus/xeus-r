#ifndef XEUS_R_RENDER_HPP
#define XEUS_R_RENDER_HPP

#include <cpp11/R.hpp>

#include "xr_rendered_value.hpp"

namespace xeus_r::r
{
    enum class result_delivery
    {
        invisible,
        native_print,
        display_data,
        execute_result
    };

    // How the kernel shows the value of a top-level expression. `final` is
    // true for the cell's last expression. May call R: throws if it fails.
    result_delivery select_delivery(
        SEXP value,
        bool visible,
        bool final,
        bool silent
    );

    // Publishes a rendered value as a display_data message.
    void publish_display(const rendered_value& value);
}

#endif
