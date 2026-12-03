find_package(Threads REQUIRED)

execute_process(
    COMMAND R RHOME
    OUTPUT_VARIABLE R_TEST_HOME
    OUTPUT_STRIP_TRAILING_WHITESPACE
    COMMAND_ERROR_IS_FATAL ANY
)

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
if (MSVC)
    target_compile_definitions(test_r_safe PRIVATE R_LEGACY_RCOMPLEX)
endif ()

add_test(NAME r_safe COMMAND test_r_safe)

set_tests_properties(r_safe PROPERTIES
    TIMEOUT 30
    ENVIRONMENT "R_HOME=${R_TEST_HOME}"
)
