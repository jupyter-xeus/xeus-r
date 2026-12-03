# Locate the cpp11 headers and package version.

include(FindPackageHandleStandardArgs)

set(_cpp11_HINTS "${R_LIBRARY_DIR}/cpp11/include")

if(NOT XEUS_R_CROSS_COMPILING AND R_SCRIPT_COMMAND)
    execute_process(
        COMMAND "${R_SCRIPT_COMMAND}" --vanilla -e
                "cat(system.file('include', package = 'cpp11'))"
        OUTPUT_VARIABLE _cpp11_NATIVE_INCLUDE
        OUTPUT_STRIP_TRAILING_WHITESPACE
        TIMEOUT 15
        COMMAND_ERROR_IS_FATAL ANY
    )

    if(_cpp11_NATIVE_INCLUDE)
        list(PREPEND _cpp11_HINTS "${_cpp11_NATIVE_INCLUDE}")
    endif()
endif()

find_path(cpp11_INCLUDE_DIR
    NAMES cpp11.hpp
    HINTS ${_cpp11_HINTS}
    NO_DEFAULT_PATH
    DOC "cpp11 headers"
)

unset(cpp11_VERSION)

if(cpp11_INCLUDE_DIR)
    get_filename_component(_cpp11_PACKAGE_DIR
        "${cpp11_INCLUDE_DIR}" DIRECTORY
    )

    if(EXISTS "${_cpp11_PACKAGE_DIR}/DESCRIPTION")
        file(STRINGS
            "${_cpp11_PACKAGE_DIR}/DESCRIPTION"
            cpp11_VERSION
            REGEX "^Version:"
            LIMIT_COUNT 1
        )

        string(REGEX REPLACE "^Version:[ \t]*" ""
            cpp11_VERSION "${cpp11_VERSION}"
        )
        string(STRIP "${cpp11_VERSION}" cpp11_VERSION)
    endif()
endif()

find_package_handle_standard_args(cpp11
    REQUIRED_VARS cpp11_INCLUDE_DIR
    VERSION_VAR cpp11_VERSION
)

mark_as_advanced(cpp11_INCLUDE_DIR)

unset(_cpp11_HINTS)
unset(_cpp11_NATIVE_INCLUDE)
unset(_cpp11_PACKAGE_DIR)