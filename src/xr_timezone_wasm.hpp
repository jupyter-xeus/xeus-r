#ifndef XEUS_R_TIMEZONE_WASM_HPP
#define XEUS_R_TIMEZONE_WASM_HPP

namespace xeus_r
{
    // Sets TZ to the browser's time zone, unless it is set: nothing else
    // tells R where the user is, and R warns when it doesn't know (#410).
    // Call it before R starts.
    void set_browser_timezone();
}

#endif
