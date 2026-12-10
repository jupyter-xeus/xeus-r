#ifndef XEUS_R_INTERNALS_HPP
#define XEUS_R_INTERNALS_HPP

#ifndef R_NO_REMAP
#define R_NO_REMAP
#endif

#include <Rinternals.h>
#include <R_ext/RStartup.h>

// R runtime symbols used by the native REPL.
//
// R_Srcref is declared by Rinternals.h. R_Visible is exported by the R
// shared library but only declared in R's private headers.
// R_GlobalContext is also declared, without dllimport, by the
// Unix-only Rinterface.h.
//
// On Windows, data exported from R.dll must be declared dllimport:
// MSVC does not auto-import data symbols. This mirrors LibExtern in
// R_ext/libextern.h. A Windows translation unit must therefore not
// include Rinterface.h together with this header.
#ifdef _WIN32
#define XEUS_R_IMPORT_DATA __declspec(dllimport)
#else
#define XEUS_R_IMPORT_DATA
#endif

extern "C"
{
    extern XEUS_R_IMPORT_DATA Rboolean R_Visible;
    extern XEUS_R_IMPORT_DATA void* R_GlobalContext;

    void run_Rmainloop(void);

    // Exported by R but declared only in its private headers.
    // end_Rmainloop() is not exported: R_CleanUp(SA_DEFAULT, 0, 1) is
    // what it does, after printing a newline.
    void R_CleanUp(SA_TYPE saveact, int status, int run_last);
}

#endif
