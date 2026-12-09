#include "xr_cell.hpp"
#include "rtools.hpp"
#include "xr_safe.hpp"

namespace xeus_r::r
{
    void cell_begin(int execution_count, bool silent)
    {
        safe_execute([&]() {
            invoke_hera_fn(
                "cell_start_execution",
                execution_count,
                silent
            );
        });
    }

    void cell_capture()
    {
        safe_execute([]() {
            invoke_hera_fn("graphics_capture");
        });
    }

    void cell_end()
    {
        safe_execute([]() {
            invoke_hera_fn("cell_finish_execution");
        });
    }

    void cell_abort()
    {
        safe_execute([]() {
            invoke_hera_fn("cell_abort_execution");
        });
    }
}
