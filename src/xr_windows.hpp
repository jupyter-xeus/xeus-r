#ifndef XEUS_R_WINDOWS_HPP
#define XEUS_R_WINDOWS_HPP

#ifdef _WIN32

namespace xeus_r::windows
{
    // Initializes R's graphapp toolkit, as R's front ends and
    // Rf_initEmbeddedR() do with GA_initapp().
    //
    // GA_initapp() is exported by Rgraphapp.dll, not R.dll. R.dll
    // depends on it, so it is already loaded: resolve the function at
    // run time instead of linking against an import library for it.
    void init_graphapp();
}

#endif

#endif
