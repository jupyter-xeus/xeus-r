add_executable(test_cpp11 test_cpp11.cpp)

target_include_directories(test_cpp11 PRIVATE
    ${R_INCLUDE_DIR}
    ${cpp11_INCLUDE_DIR}
)

target_link_libraries(test_cpp11 PRIVATE
    ${R_LIBRARY_BASE}
)

if(MSVC)
    target_compile_definitions(test_cpp11 PRIVATE
        R_LEGACY_RCOMPLEX
    )
endif()

if(EMSCRIPTEN)
    target_link_libraries(test_cpp11 PRIVATE
        ${R_LIBRARY_BLAS}
        ${R_LIBRARY_LAPACK}
    )

    xeus_wasm_compile_options(test_cpp11)
    xeus_wasm_link_options(test_cpp11 "node")

    target_compile_options(test_cpp11 PRIVATE
        -sSUPPORT_LONGJMP=wasm
    )

    target_link_options(test_cpp11 PRIVATE
        -sSUPPORT_LONGJMP=wasm
        -lnodefs.js
        -sERROR_ON_UNDEFINED_SYMBOLS=1
    )

    find_program(NODE_EXECUTABLE
        NAMES node
        NO_CMAKE_FIND_ROOT_PATH
        REQUIRED
    )

    add_test(NAME cpp11
        COMMAND "${NODE_EXECUTABLE}"
            "${CMAKE_CURRENT_SOURCE_DIR}/run_cpp11.js"
            "$<TARGET_FILE:test_cpp11>"
            "${R_HOME}"
    )

    set_tests_properties(cpp11 PROPERTIES
        TIMEOUT 60
    )

else()
    add_test(NAME cpp11 COMMAND test_cpp11)

    set_tests_properties(cpp11 PROPERTIES
        TIMEOUT 30
        ENVIRONMENT "R_HOME=${R_HOME}"
    )
endif()

if(NOT EMSCRIPTEN)
    find_package(Threads REQUIRED)

    add_executable(test_session
        test_session.cpp
    )

    target_link_libraries(test_session PRIVATE
        xeus-r
        Threads::Threads
    )

    target_compile_features(test_session PRIVATE cxx_std_17)

    add_test(NAME session COMMAND test_session)

    set_tests_properties(session PROPERTIES TIMEOUT 10)

    add_executable(test_r_safe test_r_safe.cpp)

    target_link_libraries(test_r_safe PRIVATE
        xeus-r
        ${R_LIBRARY_BASE}
        Threads::Threads
    )

    target_compile_features(test_r_safe PRIVATE cxx_std_17)

    # MSVC compilers don't support C99 _Complex type
    if(MSVC)
        target_compile_definitions(test_r_safe PRIVATE
            R_LEGACY_RCOMPLEX
        )
    endif()

    add_test(NAME r_safe COMMAND test_r_safe)

    set_tests_properties(r_safe PROPERTIES
        TIMEOUT 30
        ENVIRONMENT "R_HOME=${R_HOME}"
    )
endif()
