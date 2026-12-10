#include <string>
#include <utility>
#include <vector>

#include <cpp11.hpp>

#include "xr_cell.hpp"
#include "rtools.hpp"
#include "xr_safe.hpp"

namespace xeus_r::r
{
    void cell_begin(int execution_count, bool silent)
    {
        require_hera();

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
        require_hera();

        safe_execute([]() {
            invoke_hera_fn("graphics_capture");
        });
    }

    std::optional<execution_error> cell_end()
    {
        require_hera();

        auto error = safe_execute([]() {
            return invoke_hera_fn("cell_finish_execution");
        });

        if (error.data() == R_NilValue)
        {
            return std::nullopt;
        }

        auto fields = safe_execute([&]() {
            return cpp11::as_cpp<std::vector<std::string>>(
                error.data()
            );
        });

        if (fields.size() != 2)
        {
            return std::nullopt;
        }

        return execution_error{
            std::move(fields[0]),
            std::move(fields[1]),
            {}
        };
    }

    void cell_abort()
    {
        require_hera();

        safe_execute([]() {
            invoke_hera_fn("cell_abort_execution");
        });
    }
}
