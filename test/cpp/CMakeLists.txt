function(add_r_test name)
    set(target_name test_${name})

    add_executable(${target_name} ${target_name}.cpp)

    target_include_directories(${target_name} PRIVATE
        ${R_INCLUDE_DIR}
        ${PROJECT_SOURCE_DIR}/src
    )

    target_include_directories(${target_name} SYSTEM PRIVATE
        ${cpp11_INCLUDE_DIR}
    )
    target_link_libraries(${target_name} PRIVATE
        ${R_LINK_LIBRARY}
    )

    target_compile_features(${target_name} PRIVATE cxx_std_17)

    if(MSVC)
        target_compile_definitions(${target_name} PRIVATE
            R_LEGACY_RCOMPLEX
        )
    endif()

    if(EMSCRIPTEN)
        target_link_libraries(${target_name} PRIVATE
            ${R_LIBRARY_BLAS}
            ${R_LIBRARY_LAPACK}
        )

        xeus_wasm_compile_options(${target_name})
        xeus_wasm_link_options(${target_name} "node")

        target_compile_options(${target_name} PRIVATE
            -sSUPPORT_LONGJMP=wasm
        )

        target_link_options(${target_name} PRIVATE
            -sSUPPORT_LONGJMP=wasm
            -lnodefs.js
            -sERROR_ON_UNDEFINED_SYMBOLS=1
        )

        add_test(NAME ${name}
            COMMAND "${NODE_EXECUTABLE}"
                "${CMAKE_CURRENT_SOURCE_DIR}/run_r_test.js"
                "$<TARGET_FILE:${target_name}>"
                "${R_HOME}"
        )

        set_tests_properties(${name} PROPERTIES
            TIMEOUT 60
        )
    else()
        add_test(NAME ${name} COMMAND ${target_name})

        # Tests compare R's messages with English text: R translates
        # them following the locale, so ask for English messages, as
        # test/conftest.py does for the kernel tests. LANGUAGE leaves
        # the locale's character encoding unchanged.
        set_tests_properties(${name} PROPERTIES
            TIMEOUT 30
            ENVIRONMENT "R_HOME=${R_HOME};LANGUAGE=en"
        )

        # Embedded R must load the runtime DLLs of R_HOME, not those of
        # another R installation found earlier on PATH (for example the
        # R preinstalled on CI runners). Package DLLs built for one R
        # version fail to load against another version's R.dll.
        if(WIN32)
            file(TO_NATIVE_PATH "${R_HOME}/bin/x64" _r_bin)

            set_property(TEST ${name} APPEND PROPERTY
                ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:${_r_bin}"
            )
        endif()
    endif()
endfunction()

if(EMSCRIPTEN)
    find_program(NODE_EXECUTABLE
        NAMES node
        NO_CMAKE_FIND_ROOT_PATH
        REQUIRED
    )
endif()

add_r_test(cpp11)
add_r_test(r_safe)
add_r_test(r_function)
add_r_test(r_repl)
add_r_test(r_repl_step)

target_sources(test_r_repl_step PRIVATE
    ${PROJECT_SOURCE_DIR}/src/xr_repl_step.cpp
)

target_sources(test_r_repl PRIVATE
    ${PROJECT_SOURCE_DIR}/src/xr_repl.cpp
)

# The kernel with R on the kernel thread, as on WebAssembly.
add_r_test(kernel_shared_thread)

if(EMSCRIPTEN)
    target_link_libraries(test_kernel_shared_thread PRIVATE xeus-r-static)
else()
    target_link_libraries(test_kernel_shared_thread PRIVATE xeus-r)
endif()

if(NOT EMSCRIPTEN)
    find_package(Threads REQUIRED)

    add_executable(test_session test_session.cpp)

    target_link_libraries(test_session PRIVATE
        xeus-r
        Threads::Threads
    )

    target_compile_features(test_session PRIVATE cxx_std_17)

    add_test(NAME session COMMAND test_session)
    set_tests_properties(session PROPERTIES TIMEOUT 10)

    # The kernel's log, which does not use R.
    add_executable(test_log
        test_log.cpp
        ${PROJECT_SOURCE_DIR}/src/xr_log.cpp
        ${PROJECT_SOURCE_DIR}/src/xr_process_output.cpp
    )
    target_include_directories(test_log PRIVATE ${PROJECT_SOURCE_DIR}/src)
    target_link_libraries(test_log PRIVATE Threads::Threads)
    target_compile_features(test_log PRIVATE cxx_std_17)

    add_test(NAME log COMMAND test_log)
    set_tests_properties(log PROPERTIES TIMEOUT 10)

    add_r_test(r_session)

    target_link_libraries(test_r_session PRIVATE
        xeus-r
        Threads::Threads
    )

    add_r_test(r_repl_native)

    target_sources(test_r_repl_native PRIVATE
        ${PROJECT_SOURCE_DIR}/src/xr_repl.cpp
        ${PROJECT_SOURCE_DIR}/src/xr_repl_native.cpp
        ${PROJECT_SOURCE_DIR}/src/xr_native_eval.cpp
    )

    add_r_test(r_native_renderer)

    target_sources(test_r_native_renderer PRIVATE
        ${PROJECT_SOURCE_DIR}/src/xr_native_renderer.cpp
        ${PROJECT_SOURCE_DIR}/src/xr_native_eval.cpp
        ${PROJECT_SOURCE_DIR}/src/xr_runtime.cpp
        ${XEUS_R_R_SOURCES_CPP}
    )

    add_dependencies(test_r_native_renderer xeus-r-r-sources)

endif()
