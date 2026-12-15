#ifndef XEUS_R_EXECUTION_ERROR_HPP
#define XEUS_R_EXECUTION_ERROR_HPP

#include <optional>
#include <string>
#include <vector>

#include "xr_rendered_value.hpp"

namespace xeus_r::r
{
    struct execution_error
    {
        std::string name;
        std::string message;
        std::vector<std::string> traceback;

        // The error's structure, for frontend extensions: an output
        // published before the error (src/r/error_data.R).
        std::optional<rendered_value> data = std::nullopt;
    };
}

#endif
