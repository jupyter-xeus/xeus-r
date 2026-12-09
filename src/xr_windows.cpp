#include "xr_windows.hpp"

#ifdef _WIN32

// Kept apart from R's headers: windows.h and R's headers define
// conflicting macros.
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <stdexcept>

namespace xeus_r::windows
{
    void init_graphapp()
    {
        HMODULE graphapp = GetModuleHandleA("Rgraphapp.dll");

        if (graphapp == nullptr)
        {
            graphapp = LoadLibraryA("Rgraphapp.dll");
        }

        if (graphapp == nullptr)
        {
            throw std::runtime_error("Could not load Rgraphapp.dll");
        }

        using init_function = int (*)(int, char**);

        auto init = reinterpret_cast<init_function>(
            GetProcAddress(graphapp, "GA_initapp")
        );

        if (init == nullptr)
        {
            throw std::runtime_error(
                "Rgraphapp.dll does not export GA_initapp"
            );
        }

        init(0, nullptr);
    }
}

#endif
