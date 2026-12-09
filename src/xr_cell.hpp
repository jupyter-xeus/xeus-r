#ifndef XEUS_R_CELL_HPP
#define XEUS_R_CELL_HPP

namespace xeus_r::r
{
    void cell_begin(int execution_count, bool silent);
    void cell_capture();
    void cell_end();
    void cell_abort();
}

#endif
