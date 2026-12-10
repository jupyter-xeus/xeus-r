#ifndef XEUS_R_CELL_HPP
#define XEUS_R_CELL_HPP

#include <optional>

#include "xr_execution_error.hpp"

namespace xeus_r::r
{
    void cell_begin(int execution_count, bool silent);
    void cell_capture();
    // Ends a cell whose code completed. Returns the error that
    // prevented the cell's last plot from being published, if any.
    std::optional<execution_error> cell_end();
    void cell_abort();
}

#endif
