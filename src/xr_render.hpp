#ifndef XEUS_R_RENDER_HPP
#define XEUS_R_RENDER_HPP

#include <cpp11/R.hpp>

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
}

#endif
