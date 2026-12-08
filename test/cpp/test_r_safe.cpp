#include <iostream>
#include <stdexcept>
#include <string>
#include <utility>

#define R_NO_REMAP
#define STRICT_R_HEADERS

#include <R.h>
#include <Rembedded.h>
#include <Rinternals.h>
#include <R_ext/Rdynload.h>
#include <R_ext/Parse.h>

#include <cpp11/protect.hpp>

#include "xr_safe.hpp"

#include <memory>
#include <type_traits>

namespace r = xeus_r::r;

namespace {

int evaluate_sum()
{
    return r::safe_execute([]() {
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
            Rf_eval(call, R_BaseEnv)
        );

        int result = Rf_asInteger(value);

        UNPROTECT(2);

        return result;
    });
}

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
    check(
        evaluate_sum() == 42,
        "Unexpected evaluation result"
    );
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

void test_safe_execute_result()
{
    auto result = r::safe_execute([]() {
        return 42;
    });

    static_assert(
        std::is_same_v<decltype(result), int>
    );

    check(result == 42, "Unexpected return value");
}

void test_safe_execute_move_only()
{
    auto result = r::safe_execute([]() {
        return std::make_unique<int>(42);
    });

    check(
        result && *result == 42,
        "Unexpected move-only return value"
    );
}

void test_safe_execute_result_error()
{
    bool caught = false;

    try {
        r::safe_execute([]() -> int {
            Rf_error("Expected R error");

            return 0;
        });
    } catch (const r::evaluation_error&) {
        caught = true;
    }

    check(caught, "R error was not propagated");

    check(
        evaluate_sum() == 42,
        "Evaluation failed after an error"
    );
}

void test_safe_execute_result_exception()
{
    bool caught = false;

    try {
        r::safe_execute([]() -> int {
            throw std::runtime_error("Expected C++ error");
        });
    } catch (const std::runtime_error& e) {
        caught = std::string(e.what()) == "Expected C++ error";
    }

    check(caught, "C++ exception was not propagated");
}

void test_safe_call()
{
    r::safe_execute([]() {
        SEXP result = PROTECT(
            r::safe_call([]() -> SEXP {
                return Rf_ScalarInteger(42);
            })
        );

        int value = Rf_asInteger(result);

        UNPROTECT(1);

        check(value == 42, "Unexpected safe_call result");
    });
}

void test_safe_call_exception()
{
    bool caught = false;

    try {
        r::safe_execute([]() {
            r::safe_call([]() -> SEXP {
                throw std::runtime_error(
                    "Expected C++ exception"
                );
            });
        });
    } catch (const r::evaluation_error&) {
        caught = true;
    }

    check(caught, "C++ exception was not converted to R error");
}

void test_safe_call_unknown_exception()
{
    bool caught = false;

    try {
        r::safe_execute([]() {
            r::safe_call([]() -> SEXP {
                throw 42;
            });
        });
    } catch (const r::evaluation_error&) {
        caught = true;
    }

    check(caught, "Unknown C++ exception was not converted");
}

void test_safe_call_unwinding()
{
    bool destroyed = false;
    bool caught = false;

    struct guard {
        bool& destroyed;

        ~guard() {
            destroyed = true;
        }
    };

    try {
        r::safe_execute([&]() {
            r::safe_call([&]() -> SEXP {
                guard g{destroyed};

                throw std::runtime_error(
                    "Expected C++ exception"
                );
            });
        });
    } catch (const r::evaluation_error&) {
        caught = true;
    }

    check(caught, "R error was not caught");

    check(
        destroyed,
        "C++ destructor was not executed"
    );
}

void test_safe_call_recovery()
{
    for (int i = 0; i < 100; ++i) {
        test_safe_call_exception();
        test_safe_call();
    }

    check(
        evaluate_sum() == 42,
        "R evaluation failed after safe_call errors"
    );
}

SEXP native_zero()
{
    return Rf_ScalarInteger(42);
}

SEXP native_identity(SEXP x)
{
    return x;
}

SEXP native_add(SEXP x, SEXP y)
{
    return Rf_ScalarInteger(
        Rf_asInteger(x) + Rf_asInteger(y)
    );
}

SEXP native_throw(SEXP /*x*/)
{
    throw std::runtime_error(
        "Expected native exception"
    );
}

static_assert(
    std::is_same_v<
        decltype(r::safe_native_call<&native_zero>),
        SEXP (*const)()
    >
);

static_assert(
    std::is_same_v<
        decltype(r::safe_native_call<&native_identity>),
        SEXP (*const)(SEXP)
    >
);

static_assert(
    std::is_same_v<
        decltype(r::safe_native_call<&native_add>),
        SEXP (*const)(SEXP, SEXP)
    >
);

static_assert(r::native_call_arity<&native_zero> == 0);
static_assert(r::native_call_arity<&native_identity> == 1);
static_assert(r::native_call_arity<&native_add> == 2);

void test_native_trampoline()
{
    r::safe_execute([]() {
        SEXP x = PROTECT(Rf_ScalarInteger(20));
        SEXP y = PROTECT(Rf_ScalarInteger(22));

        SEXP zero = PROTECT(
            r::safe_native_call<&native_zero>()
        );

        SEXP identity = PROTECT(
            r::safe_native_call<&native_identity>(x)
        );

        SEXP sum = PROTECT(
            r::safe_native_call<&native_add>(x, y)
        );

        bool valid =
            Rf_asInteger(zero) == 42 &&
            identity == x &&
            Rf_asInteger(sum) == 42;

        UNPROTECT(5);

        check(valid, "Unexpected native trampoline result");
    });
}

void test_native_trampoline_exception()
{
    bool caught = false;

    try {
        r::safe_execute([]() {
            r::safe_native_call<&native_throw>(
                R_NilValue
            );
        });
    } catch (const r::evaluation_error&) {
        caught = true;
    }

    check(
        caught,
        "Native exception was not converted to R error"
    );

    test_native_trampoline();
}

#if defined(__clang__)
    #pragma clang diagnostic push
    #pragma clang diagnostic ignored "-Wcast-function-type-mismatch"
#elif defined(__GNUC__)
    #pragma GCC diagnostic push
    #pragma GCC diagnostic ignored "-Wcast-function-type"
#endif

SEXP native_eval(SEXP expr)
{
    return cpp11::safe[Rf_eval](expr, R_GlobalEnv);
}

void test_registered_native_trampoline()
{
    static const R_CallMethodDef methods[] = {
        {
            "test_native_add",
            (DL_FUNC) r::safe_native_call<&native_add>,
            r::native_call_arity<&native_add>
        },
        {
            "test_native_throw",
            (DL_FUNC) r::safe_native_call<&native_throw>,
            r::native_call_arity<&native_throw>
        },
        {
            "test_native_eval",
            (DL_FUNC) r::safe_native_call<&native_eval>,
            r::native_call_arity<&native_eval>
        },
        {nullptr, nullptr, 0}
    };

    r::safe_execute([]() {
        R_registerRoutines(
            R_getEmbeddingDllInfo(),
            nullptr,
            methods,
            nullptr,
            nullptr
        );
    });

    int result = r::safe_execute([]() {
        ParseStatus status;

        SEXP code = PROTECT(Rf_mkString(
            ".Call('test_native_add', 20L, 22L)"
        ));

        SEXP expr = PROTECT(
            R_ParseVector(code, -1, &status, R_NilValue)
        );

        if (status != PARSE_OK) {
            UNPROTECT(2);
            throw std::runtime_error("Parsing failed");
        }

        SEXP value = PROTECT(
            Rf_eval(VECTOR_ELT(expr, 0), R_GlobalEnv)
        );

        int result = Rf_asInteger(value);

        UNPROTECT(3);

        return result;
    });

    check(result == 42, "Registered native call failed");

    bool caught = false;

    try {
        r::safe_execute([]() {
            ParseStatus status;

            SEXP code = PROTECT(Rf_mkString(
                ".Call('test_native_throw', NULL)"
            ));

            SEXP expr = PROTECT(
                R_ParseVector(code, -1, &status, R_NilValue)
            );

            if (status != PARSE_OK) {
                UNPROTECT(2);
                throw std::runtime_error("Parsing failed");
            }

            Rf_eval(VECTOR_ELT(expr, 0), R_GlobalEnv);

            UNPROTECT(2);
        });
    } catch (const r::evaluation_error&) {
        caught = true;
    }

    check(caught, "Registered native exception escaped");
}

#if defined(__clang__)
    #pragma clang diagnostic pop
#elif defined(__GNUC__)
    #pragma GCC diagnostic pop
#endif

void test_cpp11_safe_execute()
{
    bool destroyed = false;
    bool caught = false;

    struct guard {
        bool& destroyed;

        ~guard()
        {
            destroyed = true;
        }
    };

    try {
        r::safe_execute([&]() {
            guard g{destroyed};

            cpp11::stop("Expected cpp11 error");
        });
    } catch (const r::evaluation_error&) {
        caught = true;
    }

    check(destroyed, "C++ destructor was not executed");
    check(caught, "cpp11 error was not converted");

    check(
        evaluate_sum() == 42,
        "Evaluation failed after cpp11 error"
    );
}

void test_cpp11_safe_call()
{
    bool caught = false;

    try {
        r::safe_execute([]() {
            r::safe_call([]() -> SEXP {
                cpp11::stop("Expected cpp11 native error");
            });
        });
    } catch (const r::evaluation_error&) {
        caught = true;
    }

    check(caught, "cpp11 native error was not caught");

    check(
        std::string(R_curErrorBuf()).find(
            "Expected cpp11 native error"
        ) != std::string::npos,
        "Original R error message was lost"
    );

    check(
        evaluate_sum() == 42,
        "Evaluation failed after cpp11 native error"
    );
}

void test_cpp11_condition_preservation()
{
    bool valid = r::safe_execute([]() {
        ParseStatus status;

        SEXP code = PROTECT(Rf_mkString(R"R(
            local({
                condition <- structure(
                    list(
                        message = "Expected custom error",
                        call = quote(test_function()),
                        code = 42L
                    ),
                    class = c(
                        "xeusr_test_error",
                        "error",
                        "condition"
                    )
                )

                result <- tryCatch(
                    .Call(
                        "test_native_eval",
                        substitute(stop(x), list(x = condition))
                    ),
                    error = identity
                )

                identical(result, condition)
            })
        )R"));

        SEXP expr = PROTECT(
            R_ParseVector(code, -1, &status, R_NilValue)
        );

        if (status != PARSE_OK) {
            UNPROTECT(2);
            throw std::runtime_error("Parsing failed");
        }

        SEXP result = PROTECT(
            Rf_eval(VECTOR_ELT(expr, 0), R_GlobalEnv)
        );

        bool valid = Rf_asLogical(result) == TRUE;

        UNPROTECT(3);

        return valid;
    });

    check(valid, "Original R condition was not preserved");
}

void test_cpp11_repeated_recovery()
{
    PROTECT_INDEX before;
    PROTECT_INDEX after;

    r::safe_execute([&]() {
        PROTECT_WITH_INDEX(R_NilValue, &before);
        UNPROTECT(1);
    });

    for (int i = 0; i < 100; ++i) {
        test_cpp11_safe_execute();
        test_cpp11_safe_call();
    }

    r::safe_execute([&]() {
        cpp11::safe[R_gc]();

        PROTECT_WITH_INDEX(R_NilValue, &after);
        UNPROTECT(1);
    });

    check(
        before == after,
        "Protection stack was not restored"
    );

    check(evaluate_sum() == 42, "Recovery failed");
}

void test_cpp11_nested_safe_execute()
{
    bool caught = false;
    bool completed = false;

    r::safe_execute([&]() {
        try {
            r::safe_execute([]() {
                cpp11::stop("Expected nested cpp11 error");
            });
        } catch (const r::evaluation_error&) {
            caught = true;
        }

        completed = evaluate_sum() == 42;
    });

    check(caught, "Nested cpp11 error was not caught");
    check(completed, "Outer execution did not resume");
}

void test_cpp_exception_protection_stack()
{
    PROTECT_INDEX before;
    PROTECT_INDEX after;

    r::safe_execute([&]() {
        PROTECT_WITH_INDEX(R_NilValue, &before);
        UNPROTECT(1);
    });

    bool caught = false;

    try {
        r::safe_execute([]() {
            PROTECT(Rf_ScalarInteger(42));

            throw std::runtime_error("Expected C++ error");
        });
    } catch (const std::runtime_error& e) {
        caught = std::string(e.what()) == "Expected C++ error";
    }

    r::safe_execute([&]() {
        PROTECT_WITH_INDEX(R_NilValue, &after);
        UNPROTECT(1);
    });

    check(caught, "C++ exception was not propagated");

    check(
        before == after,
        "Protection stack was not restored after C++ exception"
    );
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

        run_test(
            "test_safe_execute_result",
            test_safe_execute_result
        );

        run_test(
            "test_safe_execute_move_only",
            test_safe_execute_move_only
        );

        run_test(
            "test_safe_execute_result_error",
            test_safe_execute_result_error
        );

        run_test(
            "test_safe_execute_result_exception",
            test_safe_execute_result_exception
        );

        run_test(
            "test_safe_call",
            test_safe_call
        );

        run_test(
            "test_safe_call_exception",
            test_safe_call_exception
        );

        run_test(
            "test_safe_call_unknown_exception",
            test_safe_call_unknown_exception
        );

        run_test(
            "test_safe_call_unwinding",
            test_safe_call_unwinding
        );

        run_test(
            "test_safe_call_recovery",
            test_safe_call_recovery
        );

        run_test(
            "test_native_trampoline",
            test_native_trampoline
        );

        run_test(
            "test_native_trampoline_exception",
            test_native_trampoline_exception
        );

        run_test(
            "test_registered_native_trampoline",
            test_registered_native_trampoline
        );

        run_test(
            "test_cpp11_safe_execute",
            test_cpp11_safe_execute
        );

        run_test(
            "test_cpp11_safe_call",
            test_cpp11_safe_call
        );

        run_test(
            "test_cpp11_condition_preservation",
            test_cpp11_condition_preservation
        );

        run_test(
            "test_cpp11_repeated_recovery",
            test_cpp11_repeated_recovery
        );

        run_test(
            "test_cpp11_nested_safe_execute",
            test_cpp11_nested_safe_execute
        );

        run_test(
            "test_cpp_exception_protection_stack",
            test_cpp_exception_protection_stack
        );

    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        status = 1;
    }

    static bool exit_finalizer_called = false;

    SEXP xp = PROTECT(
        R_MakeExternalPtr(nullptr, R_NilValue, R_NilValue)
    );

    R_RegisterCFinalizerEx(
        xp,
        [](SEXP) {
            exit_finalizer_called = true;
        },
        TRUE
    );

    // Keep the external pointer reachable until shutdown.
    Rf_defineVar(
        Rf_install("xeusr_exit_finalizer_test"),
        xp,
        R_GlobalEnv
    );

    UNPROTECT(1);

    Rf_endEmbeddedR(0);

    if (!exit_finalizer_called) {
        std::cerr << "R exit finalizer was not called\n";
        status = 1;
    } else {
        std::cout << "R exit finalizer was called\n";
    }

    return status;
}