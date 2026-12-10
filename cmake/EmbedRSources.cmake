# Embeds the R sources of the kernel's runtime (src/r) in a C++ source
# file, as byte arrays: string literals have size limits on MSVC.
#
# cmake -DOUTPUT=<file.cpp> -DHEADER=<xr_r_sources.hpp> -DSOURCE_DIR=<src/r>
#       -P EmbedRSources.cmake

file(GLOB SOURCES "${SOURCE_DIR}/*.R")
list(SORT SOURCES)

set(arrays "")
set(entries "")
set(index 0)

foreach(source IN LISTS SOURCES)
    get_filename_component(name "${source}" NAME)

    file(READ "${source}" bytes HEX)
    string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," bytes "${bytes}")

    # R does not parse carriage returns in text: line endings are LF, also
    # when Git checks the files out with CRLF, as on Windows.
    string(REPLACE "0x0d,0x0a," "0x0a," bytes "${bytes}")

    string(LENGTH "${bytes}" length)
    math(EXPR size "${length} / 5")
    # 16 bytes a line. CMake regular expressions have no {n} quantifier.
    string(REPEAT "0x[0-9a-f][0-9a-f]," 16 row)
    string(REGEX REPLACE "(${row})" "\\1\n    " bytes "${bytes}")

    string(APPEND arrays
        "const unsigned char source_${index}[] = {\n    ${bytes}0x00\n};\n\n"
    )
    string(APPEND entries
        "    {\"${name}\", reinterpret_cast<const char*>(source_${index}), ${size}},\n"
    )

    math(EXPR index "${index} + 1")
endforeach()

file(WRITE "${OUTPUT}.tmp"
"// Generated from src/r by cmake/EmbedRSources.cmake: do not edit.

#include \"${HEADER}\"

namespace xeus_r
{
namespace
{

${arrays}}

const r_source r_sources[] = {
${entries}};

const std::size_t r_sources_count = ${index};

}
")

file(COPY_FILE "${OUTPUT}.tmp" "${OUTPUT}" ONLY_IF_DIFFERENT)
file(REMOVE "${OUTPUT}.tmp")
