#ifndef XEUS_R_LEGACY_HPP
#define XEUS_R_LEGACY_HPP

#include <string>

#include "xr_execution_request.hpp"

namespace xeus_r::r
{
    // Transitional legacy execution backend: hera's legacy_execute(),
    // built on evaluate. Used on WebAssembly and when
    // XEUS_R_NATIVE_REPL=0 selects it; native execution never reaches
    // it. Removed with the legacy backend once WebAssembly runs the
    // native REPL (#248).
    //
    // Must run on the R thread.
    execution_outcome legacy_execute(
        const std::string& code,
        int execution_count,
        bool silent
    );
}

#endif
