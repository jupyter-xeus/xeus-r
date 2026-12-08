#ifndef XEUS_R_INTERNALS_HPP
#define XEUS_R_INTERNALS_HPP

#include <cpp11/R.hpp>

extern "C"
{
    extern Rboolean R_Visible;
    extern SEXP R_Srcref;

    void run_Rmainloop(void);
    extern void* R_GlobalContext;
}

#endif
