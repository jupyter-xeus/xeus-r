#ifndef XEUS_R_INTERNALS_HPP
#define XEUS_R_INTERNALS_HPP

#ifndef R_NO_REMAP
#define R_NO_REMAP
#endif

#include <Rinternals.h>

extern "C"
{
    extern Rboolean R_Visible;
    extern SEXP R_Srcref;

    void run_Rmainloop(void);
    extern void* R_GlobalContext;
}

#endif
