#ifndef XEUS_R_RENDER_HPP
#define XEUS_R_RENDER_HPP

#include <string>

#include <cpp11.hpp>
#include "xr_rendered_value.hpp"

namespace xeus_r::r
{
    enum class result_delivery
    {
        invisible,
        native_print,
        mime_bundle
    };

    result_delivery select_delivery(
        SEXP value,
        bool visible,
        bool final,
        bool silent
    );

    rendered_value render_value(SEXP value);
}

#endif
