#include "xr_conditions.hpp"
#include "rtools.hpp"
#include "xr_safe.hpp"

namespace xeus_r::r
{
    void conditions_initialize()
    {
        safe_execute([]() {
            invoke_hera_fn("conditions_initialize");
        });
    }

    void conditions_reset()
    {
        safe_execute([]() {
            invoke_hera_fn("conditions_reset");
        });
    }
}
