#ifndef XEUS_R_CONDITIONS_HPP
#define XEUS_R_CONDITIONS_HPP

#include <optional>

#include "xr_execution_error.hpp"

namespace xeus_r::r
{
    void conditions_initialize();
    void conditions_reset();

    // Restores R's console presentation of errors, if it was
    // suppressed for an uncaught error. Called whenever the host
    // regains control at a console prompt. Returns true if a
    // suppression was pending.
    bool conditions_presentation_end();

    std::optional<execution_error> conditions_diagnostics(
        const char* fallback_message
    );
}

#endif
