#############################################################################
#Copyright (c) 2023,                                          
#                                                                         
#Distributed under the terms of the GNU General Public License v3.                 
#                                                                         
#The full license is in the file LICENSE, distributed with this software. 
#############################################################################

cmake_minimum_required(VERSION 3.24)

set(_saved_message_log_level "${CMAKE_MESSAGE_LOG_LEVEL}")
set(CMAKE_MESSAGE_LOG_LEVEL NOTICE)

project(xeus-r LANGUAGES C CXX)

set(CMAKE_MESSAGE_LOG_LEVEL "${_saved_message_log_level}")
unset(_saved_message_log_level)

set(CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake;${CMAKE_MODULE_PATH}")
set(XEUS_R_INCLUDE_DIR ${CMAKE_CURRENT_SOURCE_DIR}/include)

if(NOT "${CMAKE_SYSTEM_NAME}" STREQUAL "${CMAKE_HOST_SYSTEM_NAME}" OR CMAKE_CROSSCOMPILING)
    set(XEUS_R_CROSS_COMPILING ON)
else()
    set(XEUS_R_CROSS_COMPILING OFF)
endif()
message(STATUS "Cross-compiling: ${XEUS_R_CROSS_COMPILING}")

message(STATUS "C compiler: ${CMAKE_C_COMPILER_ID} ${CMAKE_C_COMPILER_VERSION}")
message(STATUS "C++ compiler: ${CMAKE_CXX_COMPILER_ID} ${CMAKE_CXX_COMPILER_VERSION}")

if(NOT EMSCRIPTEN)
    find_package(Threads REQUIRED QUIET)
endif()

# Versioning
# ===========

file(STRINGS "${XEUS_R_INCLUDE_DIR}/xeus-r/xeus_r_config.hpp" version_defines
     REGEX "#define XEUS_R_VERSION_(MAJOR|MINOR|PATCH)")
foreach (ver ${version_defines})
    if (ver MATCHES "#define XEUS_R_VERSION_(MAJOR|MINOR|PATCH) +([^ ]+)$")
        set(XEUS_R_VERSION_${CMAKE_MATCH_1} "${CMAKE_MATCH_2}" CACHE INTERNAL "")
    endif ()
endforeach ()
set(${PROJECT_NAME}_VERSION
    ${XEUS_R_VERSION_MAJOR}.${XEUS_R_VERSION_MINOR}.${XEUS_R_VERSION_PATCH})
message(STATUS "Building xeus-r v${${PROJECT_NAME}_VERSION}")

# Build options
# =============

if(XEUS_R_CROSS_COMPILING)
    # Location of the target environment
    set(CMAKE_FIND_ROOT_PATH  ${CMAKE_PREFIX_PATH})

    # Adjust the default behavior of the FIND_XXX() commands:
    # Search executable programs in the host environment
    set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)

    # Search headers and libraries in the target environment
    set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
    set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
endif()

option(XEUS_R_BUILD_STATIC "Build xeus-r static library" ON)
option(XEUS_R_BUILD_SHARED "Split xr build into executable and library" ON)
option(XEUS_R_BUILD_EXECUTABLE "Build the xr executable" ON)

option(XEUS_R_USE_SHARED_XEUS "Link xr  with the xeus shared library (instead of the static library)" ON)
option(XEUS_R_USE_SHARED_XEUS_R "Link xr  with the xeus-r shared library (instead of the static library)" ON)
option(XEUS_R_EMSCRIPTEN_WASM_BUILD "Build for wasm with emscripten" OFF)
option(XEUS_R_LINK_LIBPYTHON "Link xr with libpython (only when building for emscripten)" OFF)
if(EMSCRIPTEN)
    set_property(GLOBAL PROPERTY TARGET_SUPPORTS_SHARED_LIBS TRUE)
    add_compile_definitions(XEUS_R_EMSCRIPTEN_WASM_BUILD)
    message("Build with emscripten")
    set(XEUS_R_BUILD_STATIC ON)
    set(XEUS_R_BUILD_SHARED OFF)
    set(XEUS_R_BUILD_EXECUTABLE OFF)
    set(XEUS_R_USE_SHARED_XEUS_R OFF)
    # ENV (https://github.com/emscripten-core/emscripten/commit/6d9681ad04f60b41ef6345ab06c29bbc9eeb84e0)
    set(EMSCRIPTEN_FEATURES "${EMSCRIPTEN_FEATURES} -s \"EXTRA_EXPORTED_RUNTIME_METHODS=[ENV']\"")

    # these make problems on the mac
    string(REPLACE "-headerpad_max_install_names" "" CMAKE_SHARED_LINKER_FLAGS "${CMAKE_SHARED_LINKER_FLAGS}")
    string(REPLACE "-headerpad_max_install_names" "" CMAKE_EXE_LINKER_FLAGS "${CMAKE_EXE_LINKER_FLAGS}")
    string(REPLACE "-dead_strip_dylibs" "" CMAKE_SHARED_LINKER_FLAGS "${CMAKE_SHARED_LINKER_FLAGS}")
    string(REPLACE "-dead_strip_dylibs" "" CMAKE_EXE_LINKER_FLAGS "${CMAKE_EXE_LINKER_FLAGS}")
endif()

# Dependencies
# ============

# emscripten-forge currently provides xeus 6.0.6.
if(EMSCRIPTEN)
    set(xeus_REQUIRED_VERSION 6.0.6)
else()
    set(xeus_REQUIRED_VERSION 6.2.0)
endif()
set(xeus_zmq_REQUIRED_VERSION 4.1.2)

if(NOT TARGET xeus AND NOT TARGET xeus-static)
    find_package(xeus ${xeus_REQUIRED_VERSION} REQUIRED QUIET)
    message(STATUS "Found xeus: ${xeus_VERSION}")
endif()

find_package(R REQUIRED QUIET)
message(STATUS "Found R: ${R_VERSION}")

find_package(cpp11 REQUIRED QUIET)
message(STATUS "Found cpp11: ${cpp11_VERSION}")
message(VERBOSE "cpp11 headers: ${cpp11_INCLUDE_DIR}")

# Install R package hera
# ======================

# When cross-compiling, hera should be installed before building the project
if(XEUS_R_CROSS_COMPILING)
    if(NOT EXISTS "${R_HOME}/library/hera")
        message(FATAL_ERROR "R 📦 hera is not installed")
    endif()
else()

    execute_process(
        COMMAND "${R_COMMAND}" CMD INSTALL
            --preclean
            --no-staged-install
            --build
            "--library=${R_LIBRARY_DIR}"
            "${CMAKE_CURRENT_SOURCE_DIR}/hera"
        RESULT_VARIABLE hera_result
        OUTPUT_VARIABLE hera_output
        ERROR_VARIABLE hera_output
    )
    if(NOT hera_result STREQUAL "0")
        message(FATAL_ERROR "Hera installation failed with return code ${hera_result}:\n${hera_output}")
    endif()

    message(VERBOSE "${hera_output}")

    file(STRINGS
        "${R_LIBRARY_DIR}/hera/DESCRIPTION"
        hera_version
        REGEX "^Version:"
    )

    string(REGEX REPLACE "^Version:[ \t]*" "" hera_version "${hera_version}")
    string(STRIP "${hera_version}" hera_version)

    message(STATUS "Installed 📦 hera version ${hera_version}")
endif()

# Configuration
# =============

include(GNUInstallDirs)

if (NOT DEFINED XR_KERNELSPEC_PATH)
    set(XR_KERNELSPEC_PATH "${CMAKE_INSTALL_FULL_BINDIR}/")
endif ()

get_filename_component(XEUS_R_LD_LIBRARY_PATH "${R_LIBRARY_BASE}" DIRECTORY)

if (MSVC)
configure_file (
    "${CMAKE_CURRENT_SOURCE_DIR}/share/jupyter/kernels/xr/kernel-win.json.in"
    "${CMAKE_CURRENT_SOURCE_DIR}/share/jupyter/kernels/xr/kernel.json"
)
else ()
configure_file (
    "${CMAKE_CURRENT_SOURCE_DIR}/share/jupyter/kernels/xr/kernel.json.in"
    "${CMAKE_CURRENT_SOURCE_DIR}/share/jupyter/kernels/xr/kernel.json"
)
endif ()

# Source files
# ============

set(XEUS_R_HEADERS
    include/xeus-r/xeus_r_config.hpp
    include/xeus-r/xinterpreter.hpp
    include/xeus-r/xsession.hpp
)

set(XEUS_R_SRC
    src/xinterpreter.cpp
    src/xr_console.cpp
    src/routines.cpp
    src/xsession.cpp
    src/xr_repl.cpp
    src/xr_repl_step.cpp
    src/xr_render.cpp
    src/xr_cell.cpp
    src/xr_conditions.cpp
    src/xr_repl_native.cpp
    src/xr_native_eval.cpp
    src/xr_native_renderer.cpp
    src/xr_repl_driver.cpp
    src/xr_mainloop.cpp
)

if(EMSCRIPTEN)
    list(APPEND XEUS_R_SRC src/xinterpreter_wasm.cpp)
endif()

# The kernel's R runtime: src/r/*.R, embedded in the kernel, which sources
# them at startup (src/xr_runtime.cpp).
file(GLOB XEUS_R_R_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/src/r/*.R"
)
set(XEUS_R_R_SOURCES_CPP "${CMAKE_CURRENT_BINARY_DIR}/xr_r_sources.cpp")

add_custom_command(
    OUTPUT "${XEUS_R_R_SOURCES_CPP}"
    COMMAND "${CMAKE_COMMAND}"
        "-DOUTPUT=${XEUS_R_R_SOURCES_CPP}"
        "-DHEADER=${CMAKE_CURRENT_SOURCE_DIR}/src/xr_r_sources.hpp"
        "-DSOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}/src/r"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/EmbedRSources.cmake"
    DEPENDS
        ${XEUS_R_R_SOURCES}
        "${CMAKE_CURRENT_SOURCE_DIR}/cmake/EmbedRSources.cmake"
    COMMENT "Embedding the kernel's R runtime"
    VERBATIM
)

# The shared and static libraries both compile the generated file: they
# depend on one target that generates it, so that it is not generated
# twice in parallel.
add_custom_target(xeus-r-r-sources DEPENDS "${XEUS_R_R_SOURCES_CPP}")

list(APPEND XEUS_R_SRC
    src/xr_runtime.cpp
    "${XEUS_R_R_SOURCES_CPP}"
)

if(WIN32)
    list(APPEND XEUS_R_SRC src/xr_windows.cpp)
endif()

set(XEUS_R_MAIN_SRC
    src/main.cpp
    src/xserver.cpp
)

# Targets and link - Macros
# =========================

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

string(TOUPPER "${CMAKE_BUILD_TYPE}" U_CMAKE_BUILD_TYPE)

set(CMAKE_INSTALL_RPATH "${CMAKE_INSTALL_FULL_LIBDIR}")

# INSTALL_RPATH_USE_LINK_PATH leaves out link directories inside the
# project, such as the R libraries of a Pixi environment under .pixi/.
# Add the R library directory only in that case.
cmake_path(IS_PREFIX CMAKE_SOURCE_DIR "${XEUS_R_LD_LIBRARY_PATH}" NORMALIZE
    XEUS_R_LIBRARY_IN_SOURCE_TREE)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND XEUS_R_LIBRARY_IN_SOURCE_TREE)
    list(APPEND CMAKE_INSTALL_RPATH "${XEUS_R_LD_LIBRARY_PATH}")
endif()

# Conda toolchains may inject the installation RPATH through LDFLAGS.
# Let CMake manage this RPATH to avoid duplicate entries on macOS.
if(APPLE AND NOT XEUS_R_CROSS_COMPILING AND NOT CMAKE_SKIP_RPATH
         AND NOT CMAKE_SKIP_INSTALL_RPATH)
    foreach(_kind EXE SHARED)
        set(_flags_var CMAKE_${_kind}_LINKER_FLAGS)
        string(REPLACE
            "-Wl,-rpath,${CMAKE_INSTALL_FULL_LIBDIR} " ""
            ${_flags_var} "${${_flags_var}} "
        )
        string(STRIP "${${_flags_var}}" ${_flags_var})
    endforeach()
    unset(_kind)
    unset(_flags_var)
endif()

macro(xeus_r_set_common_options target_name)
    if(MSVC)
        target_compile_options(${target_name} PUBLIC
            /wd4251 /wd4141 /wd4018 /wd4267
            /wd4715 /wd4146 /wd4129
        )
    endif()

    if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU|Intel")
        if(EMSCRIPTEN)
            target_compile_options(${target_name} PRIVATE
                -fPIC -fwasm-exceptions
            )
            target_link_options(${target_name} PRIVATE
                -fwasm-exceptions
            )
        else()
            target_compile_options(${target_name} PUBLIC
                -Wunused-parameter -Wextra -Wreorder
            )
        endif()
    endif()

    if(APPLE)
        set_target_properties(${target_name} PROPERTIES
            MACOSX_RPATH ON
        )
    endif()

    set_target_properties(${target_name} PROPERTIES
        BUILD_WITH_INSTALL_RPATH TRUE
        SKIP_BUILD_RPATH FALSE
        INSTALL_RPATH_USE_LINK_PATH TRUE
    )
endmacro()

# Common macro kernels (xr)
macro(xeus_r_set_kernel_options target_name)
    if (XEUS_R_USE_SHARED_XEUS_R)
        target_link_libraries(${target_name} PRIVATE xeus-r)
        if(CMAKE_DL_LIBS)
            target_link_libraries(${target_name} PRIVATE ${CMAKE_DL_LIBS} util)
        endif()
    else ()
        target_link_libraries(${target_name} PRIVATE xeus-r-static)
    endif()

    if(NOT EMSCRIPTEN)
        target_link_libraries(${target_name} PRIVATE ${CMAKE_THREAD_LIBS_INIT})
    endif()

endmacro()

# Common macro for shared and static library
macro(xeus_r_create_target target_name linkage output_name)
    string(TOUPPER "${linkage}" linkage_upper)

    if (NOT ${linkage_upper} MATCHES "^(SHARED|STATIC)$")
        message(FATAL_ERROR "Invalid library linkage: ${linkage}")
    endif ()

    add_library(${target_name} ${linkage_upper} ${XEUS_R_SRC} ${XEUS_R_HEADERS})
    add_dependencies(${target_name} xeus-r-r-sources)
    xeus_r_set_common_options(${target_name})

    set_target_properties(${target_name} PROPERTIES
                          PUBLIC_HEADER "${XEUS_R_HEADERS}"
                          PREFIX ""
                          VERSION ${${PROJECT_NAME}_VERSION}
                          SOVERSION ${XEUS_R_VERSION_MAJOR}
                          OUTPUT_NAME "lib${output_name}")

    target_compile_definitions(${target_name} PUBLIC "XEUS_R_EXPORTS")

    target_include_directories(${target_name}
        PUBLIC
        $<BUILD_INTERFACE:${XEUS_R_INCLUDE_DIR}>
        $<INSTALL_INTERFACE:include>
        PRIVATE
        ${R_INCLUDE_DIR})

    target_include_directories(${target_name} SYSTEM PRIVATE
        ${cpp11_INCLUDE_DIR})

    if (XEUS_R_USE_SHARED_XEUS)
        set(XEUS_R_XEUS_TARGET xeus)
    else ()
        set(XEUS_R_XEUS_TARGET xeus-static)
    endif ()

    if (EMSCRIPTEN)
        link_directories(${R_HOME}/lib)
        if(XEUS_R_LINK_LIBPYTHON)
            SET(EXTRA_LIBS 
                ${CMAKE_INSTALL_PREFIX}/lib/libbz2.a
                ${CMAKE_INSTALL_PREFIX}/lib/libz.a
                ${CMAKE_INSTALL_PREFIX}/lib/libsqlite3.a
                ${CMAKE_INSTALL_PREFIX}/lib/libffi.a
                ${CMAKE_INSTALL_PREFIX}/lib/libzstd.a
                ${CMAKE_INSTALL_PREFIX}/lib/libssl.a
                ${CMAKE_INSTALL_PREFIX}/lib/libcrypto.a
                ${CMAKE_INSTALL_PREFIX}/lib/liblzma.a
                ${CMAKE_INSTALL_PREFIX}/lib/libpython3.13.a
            )
        else()
            SET(EXTRA_LIBS "")
        endif()

        target_link_libraries(${target_name} PUBLIC ${XEUS_R_XEUS_TARGET} 
            PRIVATE ${R_LIBRARY_BASE} ${R_LIBRARY_BLAS} ${R_LIBRARY_LAPACK} 
            ${EXTRA_LIBS})

    else ()
        target_link_libraries(${target_name} PUBLIC ${XEUS_R_XEUS_TARGET} PRIVATE ${R_LIBRARY_BASE})
    endif ()

    if (WIN32 OR CYGWIN)
        #
    elseif (APPLE)
        target_link_libraries(${target_name} PRIVATE "-undefined dynamic_lookup")
    endif ()

    if(NOT EMSCRIPTEN)
        target_link_libraries(${target_name} PRIVATE ${CMAKE_THREAD_LIBS_INIT})
    endif()

    # MSVC compilers don't support C99 _Complex type
    # https://learn.microsoft.com/en-us/cpp/c-runtime-library/complex-math-support?view=msvc-170
    if (MSVC)
        target_compile_definitions(${target_name} PRIVATE "R_LEGACY_RCOMPLEX")
    endif ()
endmacro()

# xeus-r
# ===========

set(XEUS_R_TARGETS "")

if (XEUS_R_BUILD_SHARED)
    # Build libraries
    xeus_r_create_target(xeus-r SHARED xeus-r)
    list(APPEND XEUS_R_TARGETS xeus-r)
endif ()

if (XEUS_R_BUILD_STATIC)
    # On Windows, a static library should use a different output name
    # to avoid the conflict with the import library of a shared one.
    if (CMAKE_HOST_WIN32)
        xeus_r_create_target(xeus-r-static STATIC xeus-r-static)
    else ()
        xeus_r_create_target(xeus-r-static STATIC xeus-r)
    endif ()
    list(APPEND XEUS_R_TARGETS xeus-r-static)
endif ()

# xr
# =======
if (XEUS_R_BUILD_EXECUTABLE)
    find_package(xeus-zmq ${xeus_zmq_REQUIRED_VERSION} REQUIRED QUIET)
    message(STATUS "Found xeus-zmq: ${xeus-zmq_VERSION}")
    add_executable(xr ${XEUS_R_MAIN_SRC})
    xeus_r_set_common_options(xr)
    xeus_r_set_kernel_options(xr)
    target_link_libraries(xr PRIVATE xeus xeus-zmq)

    # R runs in the locale of the process's active code page on
    # Windows: select UTF-8, as R's own front ends do. The MSVC
    # toolchain embeds .manifest sources in the executable.
    if(WIN32)
        target_sources(xr PRIVATE src/xr.manifest)
    endif()
endif()

if(EMSCRIPTEN)
    include(WasmBuildOptions)
    find_package(xeus-lite REQUIRED QUIET)
    message(STATUS "Found xeus-lite: ${xeus-lite_VERSION}")
    add_executable(xr src/main_emscripten_kernel.cpp)
    target_link_libraries(xr PRIVATE xeus-lite)

    xeus_r_set_kernel_options(xr)
    xeus_wasm_compile_options(xr)
    xeus_wasm_link_options(xr "web,worker")
    target_link_options(xr
        PUBLIC "SHELL: --pre-js ${CMAKE_CURRENT_SOURCE_DIR}/wasm_patches/env_vars.js"
        PUBLIC "SHELL: --post-js ${CMAKE_CURRENT_SOURCE_DIR}/wasm_patches/post.js"
        PUBLIC "SHELL: -s ERROR_ON_UNDEFINED_SYMBOLS=1"
    )
endif()


# Installation
# ============
include(CMakePackageConfigHelpers)

set(CMAKE_INSTALL_MESSAGE LAZY)
set(XEUS_R_CMAKECONFIG_INSTALL_DIR "${CMAKE_INSTALL_LIBDIR}/cmake/${PROJECT_NAME}" CACHE STRING "install path for xeus-rConfig.cmake")

# Install xeus-r and xeus-r-static
if (XEUS_R_BUILD_SHARED)
    install(TARGETS ${XEUS_R_TARGETS}
            EXPORT ${PROJECT_NAME}-targets
            ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
            LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
            RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
            PUBLIC_HEADER DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/xeus-r)

    # Makes the project importable from the build directory
    export(EXPORT ${PROJECT_NAME}-targets
           FILE "${CMAKE_CURRENT_BINARY_DIR}/${PROJECT_NAME}Targets.cmake")
endif ()

# Install xr
if (XEUS_R_BUILD_EXECUTABLE)
    install(TARGETS xr
            RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
endif()

if (XEUS_R_BUILD_EXECUTABLE OR EMSCRIPTEN)
    # Configuration and data directories for jupyter and xeus-r
    set(XJUPYTER_DATA_DIR "share/jupyter"    CACHE STRING "Jupyter data directory")

    # Install xr Jupyter kernelspec
    set(KERNELSPEC_DIR ${CMAKE_CURRENT_SOURCE_DIR}/share/jupyter/kernels)
    install(DIRECTORY ${KERNELSPEC_DIR}
            DESTINATION ${XJUPYTER_DATA_DIR}
            PATTERN "*.in" EXCLUDE)


    # Extra path for installing Jupyter kernelspec
    if (XEXTRA_JUPYTER_DATA_DIR)
        install(DIRECTORY ${KERNELSPEC_DIR}
                DESTINATION ${XEXTRA_JUPYTER_DATA_DIR}
                PATTERN "*.in" EXCLUDE)
    endif ()
endif ()

# Configure 'xeus-rConfig.cmake' for a build tree
set(XEUS_R_CONFIG_CODE "####### Expanded from \@XEUS_R_CONFIG_CODE\@ #######\n")
set(XEUS_R_CONFIG_CODE "${XEUS_R_CONFIG_CODE}set(CMAKE_MODULE_PATH \"${CMAKE_CURRENT_SOURCE_DIR}/cmake;\${CMAKE_MODULE_PATH}\")\n")
set(XEUS_R_CONFIG_CODE "${XEUS_R_CONFIG_CODE}##################################################")
configure_package_config_file(${PROJECT_NAME}Config.cmake.in
                              "${CMAKE_CURRENT_BINARY_DIR}/${PROJECT_NAME}Config.cmake"
                              INSTALL_DESTINATION ${PROJECT_BINARY_DIR})

# Configure 'xeus-rConfig.cmake.in for an install tree
set(XEUS_R_CONFIG_CODE "")
configure_package_config_file(${PROJECT_NAME}Config.cmake.in
                              "${CMAKE_CURRENT_BINARY_DIR}/CMakeFiles/${PROJECT_NAME}Config.cmake"
                              INSTALL_DESTINATION ${XEUS_R_CMAKECONFIG_INSTALL_DIR})

write_basic_package_version_file(${CMAKE_CURRENT_BINARY_DIR}/${PROJECT_NAME}ConfigVersion.cmake
                                 VERSION ${${PROJECT_NAME}_VERSION}
                                 COMPATIBILITY AnyNewerVersion)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/CMakeFiles/${PROJECT_NAME}Config.cmake
              ${CMAKE_CURRENT_BINARY_DIR}/${PROJECT_NAME}ConfigVersion.cmake
              DESTINATION ${XEUS_R_CMAKECONFIG_INSTALL_DIR})

if (XEUS_R_BUILD_SHARED)
    install(EXPORT ${PROJECT_NAME}-targets
            FILE ${PROJECT_NAME}Targets.cmake
            DESTINATION ${XEUS_R_CMAKECONFIG_INSTALL_DIR})
endif ()

if(EMSCRIPTEN)
    install(FILES
            "$<TARGET_FILE_DIR:xr>/xr.js"
            "$<TARGET_FILE_DIR:xr>/xr.wasm"
            DESTINATION ${CMAKE_INSTALL_BINDIR})
endif ()

include(CTest)

if(BUILD_TESTING)
    add_subdirectory(test/cpp)
endif()
