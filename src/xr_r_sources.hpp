#ifndef XEUS_R_R_SOURCES_HPP
#define XEUS_R_R_SOURCES_HPP

#include <cstddef>

namespace xeus_r
{
    // An R source file of the kernel's runtime (src/r), embedded in the
    // kernel at build time by cmake/EmbedRSources.cmake.
    struct r_source
    {
        const char* name;
        const char* code;
        std::size_t size;
    };

    // The runtime's source files, sorted by name.
    extern const r_source r_sources[];
    extern const std::size_t r_sources_count;
}

#endif
