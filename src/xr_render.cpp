#include "xr_render.hpp"
#include "rtools.hpp"
#include "xr_safe.hpp"

#include <stdexcept>

namespace xeus_r::r
{
    result_delivery select_delivery(
        SEXP value,
        bool visible,
        bool final,
        bool silent
    )
    {
        return safe_execute([&]() {
            auto result = invoke_hera_fn(
                "result_delivery",
                value,
                visible,
                final,
                silent
            );

            auto policy =
                cpp11::as_cpp<std::string>(result.data());

            if (policy == "invisible")
            {
                return result_delivery::invisible;
            }

            if (policy == "native_print")
            {
                return result_delivery::native_print;
            }

            if (policy == "mime_bundle")
            {
                return result_delivery::mime_bundle;
            }

            throw std::runtime_error(
                "Unknown result delivery policy: " + policy
            );
        });
    }

    rendered_value render_value(SEXP value)
    {
        return safe_execute([&]() {
            cpp11::list result(
                invoke_hera_fn("render_value", value)
            );

            return rendered_value{
                cpp11::as_cpp<std::string>(result[0]),
                cpp11::as_cpp<std::string>(result[1])
            };
        });
    }
}
