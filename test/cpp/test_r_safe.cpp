#include <iostream>
#include <stdexcept>
#include <string>
#include <utility>

#define R_NO_REMAP

#include <Rembedded.h>
#include <Rinternals.h>

#include "xeus-r/xr_safe.hpp"

namespace r = xeus_r::r;

namespace {

void check(bool condition, const char* message)
{
    if (!condition) {
        throw std::runtime_error(message);
    }
}

template <class F>
void run_test(const char* name, F&& f)
{
    std::cout << name << " ... " << std::flush;
    std::forward<F>(f)();
    std::cout << "passed\n";
}

void test_safe_execute()
{
    bool executed = false;

    r::safe_execute([&]() {
        executed = true;
    });

    check(executed, "Function was not executed");
}

void test_r_error()
{
    bool caught = false;

    try {
        r::safe_execute([]() {
            Rf_error("Expected R error");
        });
    } catch (const r::evaluation_error&) {
        caught = true;
    }

    check(caught, "R error was not caught");
}

void test_cpp_exception()
{
    bool caught = false;

    try {
        r::safe_execute([]() {
            throw std::runtime_error("Expected C++ error");
        });
    } catch (const std::runtime_error& e) {
        caught = std::string(e.what()) == "Expected C++ error";
    }

    check(caught, "C++ exception was not propagated");
}

void test_r_evaluation()
{
    int result = 0;

    r::safe_execute([&]() {
        SEXP call = PROTECT(
            Rf_lang3(
                Rf_install("+"),
                R_NilValue,
                R_NilValue
            )
        );

        SETCADR(call, Rf_ScalarInteger(20));
        SETCADDR(call, Rf_ScalarInteger(22));

        SEXP value = PROTECT(
            Rf_eval(call, R_GlobalEnv)
        );

        result = Rf_asInteger(value);

        UNPROTECT(2);
    });

    check(result == 42, "Unexpected evaluation result");
}

void test_recovery_after_error()
{
    for (int i = 0; i < 100; ++i) {
        test_r_error();
        test_r_evaluation();
    }
}

void test_nested_safe_execute()
{
    bool caught = false;
    bool completed = false;

    r::safe_execute([&]() {
        try {
            r::safe_execute([]() {
                Rf_error("Expected nested R error");
            });
        } catch (const r::evaluation_error&) {
            caught = true;
        }

        completed = true;
    });

    check(caught, "Nested R error was not caught");
    check(completed, "Outer execution did not resume");
}

}

int main()
{
    char arg0[] = "test_r_safe";
    char arg1[] = "--vanilla";
    char arg2[] = "--silent";

    char* argv[] = {
        arg0,
        arg1,
        arg2,
        nullptr
    };

    Rf_initEmbeddedR(3, argv);

    int status = 0;

    try {
        r::safe_execute([]() {
            SEXP value = PROTECT(Rf_ScalarLogical(FALSE));

            SEXP call = PROTECT(
                Rf_lang2(Rf_install("options"), value)
            );

            SET_TAG(CDR(call), Rf_install("show.error.messages"));

            Rf_eval(call, R_BaseEnv);

            UNPROTECT(2);
        });

        run_test(
            "test_safe_execute",
            test_safe_execute
        );

        run_test(
            "test_r_error",
            test_r_error
        );

        run_test(
            "test_cpp_exception",
            test_cpp_exception
        );

        run_test(
            "test_r_evaluation",
            test_r_evaluation
        );

        run_test(
            "test_recovery_after_error",
            test_recovery_after_error
        );

        run_test(
            "test_nested_safe_execute",
            test_nested_safe_execute
        );
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        status = 1;
    }

    Rf_endEmbeddedR(0);

    return status;
}