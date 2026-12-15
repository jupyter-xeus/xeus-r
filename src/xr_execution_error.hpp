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

        // An output published after the error, such as its backtrace.
        std::optional<rendered_value> display = std::nullopt;
    };
}

#endif
