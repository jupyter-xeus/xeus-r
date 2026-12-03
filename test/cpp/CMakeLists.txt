add_executable(test_cpp11 test_cpp11.cpp)

target_include_directories(test_cpp11 PRIVATE
    ${R_INCLUDE_DIR}
    ${cpp11_INCLUDE_DIR}
)

target_link_libraries(test_cpp11 PRIVATE
    ${R_LIBRARY_BASE}
)

if(MSVC)
    target_compile_definitions(test_cpp11 PRIVATE R_LEGACY_RCOMPLEX)
endif()

add_test(NAME cpp11 COMMAND test_cpp11)

set_tests_properties(cpp11 PROPERTIES
    TIMEOUT 30
    ENVIRONMENT "R_HOME=${R_HOME}"
)
