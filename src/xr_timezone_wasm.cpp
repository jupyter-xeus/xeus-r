#include "xr_timezone_wasm.hpp"

#include <cstdlib>
#include <string>

#include <unistd.h>

#include <emscripten/val.h>

namespace xeus_r
{
    void set_browser_timezone()
    {
        const char* r_home = std::getenv("R_HOME");

        if (std::getenv("TZ") != nullptr || r_home == nullptr)
        {
            return;
        }

        const auto timezone = emscripten::val::global("Intl")
            .call<emscripten::val>("DateTimeFormat")
            .call<emscripten::val>("resolvedOptions")["timeZone"];

        // Undefined in browsers that don't know it.
        if (!timezone.isString())
        {
            return;
        }

        const auto name = timezone.as<std::string>();

        // R would warn about a name that its database doesn't have, such as
        // Etc/Unknown.
        const auto file =
            std::string(r_home) + "/share/zoneinfo/" + name;

        if (!name.empty() && access(file.c_str(), R_OK) == 0)
        {
            setenv("TZ", name.c_str(), 0);
        }
    }
}
