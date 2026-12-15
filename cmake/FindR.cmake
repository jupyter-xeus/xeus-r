
# Locate R for native and cross-compiled builds.
#
# R_COMMAND and R_SCRIPT_COMMAND refer to build-machine executables.
# R_HOME, headers and libraries refer to the target installation.

include(FindPackageHandleStandardArgs)

# Build-machine executables
# =========================

set(_R_SAVED_FIND_APPBUNDLE "${CMAKE_FIND_APPBUNDLE}")
set(CMAKE_FIND_APPBUNDLE NEVER)

find_program(R_COMMAND
    NAMES R
    NO_CMAKE_FIND_ROOT_PATH
    DOC "R executable"
)

find_program(R_SCRIPT_COMMAND
    NAMES Rscript
    NO_CMAKE_FIND_ROOT_PATH
    DOC "Rscript executable"
)

set(CMAKE_FIND_APPBUNDLE "${_R_SAVED_FIND_APPBUNDLE}")
unset(_R_SAVED_FIND_APPBUNDLE)

message(VERBOSE "R executable: ${R_COMMAND}")
message(VERBOSE "Rscript executable: ${R_SCRIPT_COMMAND}")

# Target R installation
# =====================

if(XEUS_R_CROSS_COMPILING)
    if(NOT R_HOME)
        find_path(R_HOME
            NAMES include/Rversion.h
            PATHS ${CMAKE_PREFIX_PATH}
            PATH_SUFFIXES lib/R
            NO_DEFAULT_PATH
            DOC "Target R installation"
        )
    endif()
else()
    if(NOT R_HOME AND R_COMMAND)
        execute_process(
            COMMAND "${R_COMMAND}" RHOME
            OUTPUT_VARIABLE R_HOME
            OUTPUT_STRIP_TRAILING_WHITESPACE
            COMMAND_ERROR_IS_FATAL ANY
            TIMEOUT 15
        )
        file(TO_CMAKE_PATH "${R_HOME}" R_HOME)
    endif()
endif()

# Headers and package library
# ===========================

if(R_HOME)
    set(_R_INCLUDE_HINTS "${R_HOME}/include")

    if(NOT XEUS_R_CROSS_COMPILING AND R_SCRIPT_COMMAND)
        execute_process(
            COMMAND "${R_SCRIPT_COMMAND}" --vanilla -e
                "cat(R.home('include'))"
            OUTPUT_VARIABLE _R_NATIVE_INCLUDE
            OUTPUT_STRIP_TRAILING_WHITESPACE
            COMMAND_ERROR_IS_FATAL ANY
            TIMEOUT 15
        )

        list(PREPEND _R_INCLUDE_HINTS "${_R_NATIVE_INCLUDE}")
    endif()

    find_path(R_INCLUDE_DIR
        NAMES Rversion.h
        HINTS ${_R_INCLUDE_HINTS}
        NO_DEFAULT_PATH
        DOC "R headers"
    )

    set(R_LIBRARY_DIR "${R_HOME}/library")

    unset(_R_INCLUDE_HINTS)
    unset(_R_NATIVE_INCLUDE)
endif()

# Target R version
# ================

if(EXISTS "${R_INCLUDE_DIR}/Rversion.h")
    file(STRINGS "${R_INCLUDE_DIR}/Rversion.h"
        R_VERSION_DEFINES
        REGEX "^#define R_(MAJOR|MINOR)[ \t]+"
    )

    foreach(define IN LISTS R_VERSION_DEFINES)
        if(define MATCHES "^#define R_MAJOR[ \t]+\"([^\"]+)\"")
            set(R_VERSION_MAJOR "${CMAKE_MATCH_1}")
        elseif(define MATCHES "^#define R_MINOR[ \t]+\"([^\"]+)\"")
            set(R_VERSION_MINOR "${CMAKE_MATCH_1}")
        endif()
    endforeach()

    if(DEFINED R_VERSION_MAJOR AND DEFINED R_VERSION_MINOR)
      set(R_VERSION "${R_VERSION_MAJOR}.${R_VERSION_MINOR}")
    endif()

endif()

# Target libraries
# ================

if(NOT R_LIB_ARCH)
    if(CMAKE_SIZEOF_VOID_P EQUAL 8)
        set(R_LIB_ARCH x64)
    else()
        set(R_LIB_ARCH i386)
    endif()
endif()

set(_R_LIBRARY_HINTS
    "${R_HOME}/lib"
    "${R_HOME}/bin/${R_LIB_ARCH}"
)

# Windows R may provide DLLs directly.
set(_R_SAVED_LIBRARY_SUFFIXES "${CMAKE_FIND_LIBRARY_SUFFIXES}")

if(WIN32)
    list(APPEND CMAKE_FIND_LIBRARY_SUFFIXES ".dll")
endif()

find_library(R_LIBRARY_BASE
    NAMES R
    HINTS ${_R_LIBRARY_HINTS}
    NO_DEFAULT_PATH
    DOC "R library"
)

find_library(R_LIBRARY_BLAS
    NAMES Rblas blas
    HINTS ${_R_LIBRARY_HINTS}
    DOC "R BLAS library"
)

find_library(R_LIBRARY_LAPACK
    NAMES Rlapack lapack
    HINTS ${_R_LIBRARY_HINTS}
    DOC "R LAPACK library"
)

find_library(R_LIBRARY_READLINE
    NAMES readline
    DOC "Optional readline library"
)

set(CMAKE_FIND_LIBRARY_SUFFIXES "${_R_SAVED_LIBRARY_SUFFIXES}")

# Native linker flags
# ===================

if(NOT XEUS_R_CROSS_COMPILING AND R_COMMAND)
    execute_process(
        COMMAND "${R_COMMAND}" CMD config --ldflags
        OUTPUT_VARIABLE R_LDFLAGS
        OUTPUT_STRIP_TRAILING_WHITESPACE
        COMMAND_ERROR_IS_FATAL ANY
        TIMEOUT 15
    )
else()
    set(R_LDFLAGS "")
endif()

# Package validation
# ==================

set(_R_REQUIRED_VARS
    R_HOME
    R_INCLUDE_DIR
    R_LIBRARY_BASE
    R_VERSION
)

if(NOT XEUS_R_CROSS_COMPILING)
    list(APPEND _R_REQUIRED_VARS
        R_COMMAND
        R_SCRIPT_COMMAND
    )
endif()

if(EMSCRIPTEN)
    list(APPEND _R_REQUIRED_VARS
        R_LIBRARY_BLAS
        R_LIBRARY_LAPACK
    )
endif()

find_package_handle_standard_args(R
    REQUIRED_VARS ${_R_REQUIRED_VARS}
    VERSION_VAR R_VERSION
)

# libR as a shared library target, R::R, where R provides one. A shared
# library that links it privately, such as libxeus-r, then tells the linker
# where to find it when an executable links that library (-rpath-link on
# Linux). Without it, linking relies on flags that the compiler packages
# may or may not set. R_LINK_LIBRARY is what to link: R::R, or the library
# file otherwise, as on Windows and WebAssembly.
set(R_LINK_LIBRARY "${R_LIBRARY_BASE}")

if(R_FOUND AND UNIX AND NOT EMSCRIPTEN
        AND R_LIBRARY_BASE MATCHES "${CMAKE_SHARED_LIBRARY_SUFFIX}$")
    if(NOT TARGET R::R)
        add_library(R::R SHARED IMPORTED)
        set_target_properties(R::R PROPERTIES
            IMPORTED_LOCATION "${R_LIBRARY_BASE}"
        )
    endif()
    set(R_LINK_LIBRARY R::R)
endif()

message(VERBOSE "R headers: ${R_INCLUDE_DIR}")
message(VERBOSE "R library: ${R_LIBRARY_BASE}")
message(VERBOSE "R BLAS: ${R_LIBRARY_BLAS}")
message(VERBOSE "R LAPACK: ${R_LIBRARY_LAPACK}")
message(VERBOSE "R linker flags: ${R_LDFLAGS}")

# Compatibility with the previous FindR module
# ============================================

set(R_LIBRARIES ${R_LIBRARY_BASE})

foreach(_library R_LIBRARY_BLAS R_LIBRARY_LAPACK R_LIBRARY_READLINE)
    if(${_library})
        list(APPEND R_LIBRARIES "${${_library}}")
    endif()
endforeach()

mark_as_advanced(
    R_COMMAND
    R_SCRIPT_COMMAND
    R_INCLUDE_DIR
    R_LIBRARY_BASE
    R_LIBRARY_BLAS
    R_LIBRARY_LAPACK
    R_LIBRARY_READLINE
)

unset(_R_LIBRARY_HINTS)
unset(_R_SAVED_LIBRARY_SUFFIXES)
unset(_R_REQUIRED_VARS)
