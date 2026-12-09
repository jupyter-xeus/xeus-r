#ifndef XEUS_R_CONDITIONS_HPP
#define XEUS_R_CONDITIONS_HPP

#include <optional>

#include "xr_execution_error.hpp"

namespace xeus_r::r
{
    void conditions_initialize();
    void conditions_reset();

    std::optional<execution_error> conditions_diagnostics(
        const char* fallback_message
    );
}

#endif
