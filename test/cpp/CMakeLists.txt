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
