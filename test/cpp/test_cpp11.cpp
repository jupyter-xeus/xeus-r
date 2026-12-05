#include <iostream>
#include <stdexcept>
#include <string>
#include <utility>

#define R_NO_REMAP

#include <Rembedded.h>
#include <cpp11.hpp>

#include <cpp11/declarations.hpp>

namespace {

void disable_error_messages()
{
    cpp11::sexp value = cpp11::as_sexp(false);

    cpp11::sexp call = cpp11::safe[Rf_lang2](
        cpp11::safe[Rf_install]("options"),
        value
    );

    SET_TAG(
        CDR(call),
        cpp11::safe[Rf_install]("show.error.messages")
    );

    cpp11::safe[Rf_eval](call, R_BaseEnv);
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

void test_vectors()
{
    cpp11::writable::integers x({20, 22});

    check(x.size() == 2, "Unexpected vector size");
    check(x[0] == 20, "Unexpected first element");
    check(x[1] == 22, "Unexpected second element");

    x[0] = 42;

    check(x[0] == 42, "Vector assignment failed");
}

void test_conversion()
{
    cpp11::sexp x = cpp11::as_sexp(42);

    check(
        cpp11::as_cpp<int>(x) == 42,
        "Integer conversion failed"
    );

    cpp11::sexp s = cpp11::as_sexp(
        std::string("xeus-r")
    );

    check(
        cpp11::as_cpp<std::string>(s) == "xeus-r",
        "String conversion failed"
    );
}

void test_gc_protection()
{
    cpp11::writable::integers x({20, 22});

    for (int i = 0; i < 10; ++i) {
        cpp11::safe[R_gc]();

        check(
            x.size() == 2 &&
            x[0] == 20 &&
            x[1] == 22,
            "Vector did not survive garbage collection"
        );
    }
}

void test_cpp_exception()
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

    auto before = cpp11::detail::store::count();
    try {
        guard g{destroyed};

        cpp11::writable::integers x({42});

        throw std::runtime_error("Expected C++ error");

    } catch (const std::runtime_error& e) {
        caught = std::string(e.what()) ==
            "Expected C++ error";
    }

    check(
        cpp11::detail::store::count() == before,
        "cpp11 preservation store was not restored"
    );

    check(caught, "C++ exception was not caught");
    check(destroyed, "C++ destructor was not executed");

    cpp11::safe[R_gc]();

    test_vectors();
}

struct unwind_state {
    bool destroyed = false;
    bool caught = false;
};

void trigger_r_error(unwind_state& state)
{
    struct guard {
        bool& destroyed;

        ~guard()
        {
            destroyed = true;
        }
    };

    guard g{state.destroyed};

    cpp11::writable::integers x({20, 22});

    cpp11::stop("Expected R error");
}

void r_error_callback(void* data)
{
    auto& state = *static_cast<unwind_state*>(data);

    SEXP token = R_NilValue;

    try {
        trigger_r_error(state);

    } catch (const cpp11::unwind_exception& e) {
        state.caught = true;
        token = e.token;
    }

    if (token != R_NilValue) {
        R_ContinueUnwind(token);
    }
}

void test_r_error()
{
    unwind_state state;

    auto before = cpp11::detail::store::count();

    Rboolean completed = R_ToplevelExec(
        r_error_callback,
        &state
    );

    check(
        completed == FALSE,
        "R error did not propagate"
    );

    check(
        state.caught,
        "cpp11 unwind exception was not caught"
    );

    check(
        state.destroyed,
        "C++ destructor was not executed"
    );

    check(
        cpp11::detail::store::count() == before,
        "cpp11 preservation store was not restored"
    );
}

void test_r_evaluation()
{
    cpp11::sexp x = cpp11::as_sexp(20);
    cpp11::sexp y = cpp11::as_sexp(22);

    cpp11::sexp call = cpp11::safe[Rf_lang3](
        Rf_install("+"),
        x,
        y
    );

    cpp11::sexp result = cpp11::safe[Rf_eval](
        call,
        R_BaseEnv
    );

    check(
        cpp11::as_cpp<int>(result) == 42,
        "Unexpected R evaluation result"
    );
}

void test_recovery_after_error()
{
    auto before = cpp11::detail::store::count();

    for (int i = 0; i < 100; ++i) {
        test_r_error();
        test_r_evaluation();
    }

    cpp11::safe[R_gc]();

    check(
        cpp11::detail::store::count() == before,
        "cpp11 preservation store leaked objects"
    );
}

bool nested_destroyed = false;

SEXP native_r_error()
{
    BEGIN_CPP11

    struct guard {
        ~guard()
        {
            nested_destroyed = true;
        }
    };

    guard g;

    cpp11::writable::integers x({42});

    cpp11::stop("Expected nested R error");

    END_CPP11
}

void nested_error_callback(void* data)
{
    auto& state = *static_cast<unwind_state*>(data);

    SEXP token = R_NilValue;

    try {
        struct guard {
            bool& destroyed;

            ~guard()
            {
                destroyed = true;
            }
        };

        guard g{state.destroyed};

        cpp11::sexp name =
            cpp11::as_sexp("test_cpp11_native_error");

        cpp11::sexp call = cpp11::safe[Rf_lang2](
            cpp11::safe[Rf_install](".Call"),
            name
        );

        cpp11::safe[Rf_eval](call, R_GlobalEnv);

    } catch (const cpp11::unwind_exception& e) {
        state.caught = true;
        token = e.token;
    }

    if (token != R_NilValue) {
        R_ContinueUnwind(token);
    }
}

void test_nested_r_error()
{
    static const R_CallMethodDef methods[] = {
        {
            "test_cpp11_native_error",
            reinterpret_cast<DL_FUNC>(&native_r_error),
            0
        },
        {nullptr, nullptr, 0}
    };

    cpp11::safe[R_registerRoutines](
        R_getEmbeddingDllInfo(),
        nullptr,
        methods,
        nullptr,
        nullptr
    );

    auto before = cpp11::detail::store::count();

    nested_destroyed = false;

    unwind_state state;

    Rboolean completed = R_ToplevelExec(
        nested_error_callback,
        &state
    );

    check(completed == FALSE, "R error did not propagate");

    check(state.caught, "Outer unwind was not caught");

    check(
        nested_destroyed,
        "Inner C++ destructor was not executed"
    );

    check(
        state.destroyed,
        "Outer C++ destructor was not executed"
    );

    check(
        cpp11::detail::store::count() == before,
        "Nested evaluation leaked preserved objects"
    );

    test_r_evaluation();
}

}

int main()
{
    char arg0[] = "test_cpp11";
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
        disable_error_messages();
        run_test("test_vectors", test_vectors);
        run_test("test_conversion", test_conversion);
        run_test("test_gc_protection", test_gc_protection);
        run_test("test_cpp_exception", test_cpp_exception);

        run_test("test_r_evaluation", test_r_evaluation);
        run_test("test_r_error", test_r_error);
        run_test(
            "test_recovery_after_error",
            test_recovery_after_error
        );
        run_test("test_nested_r_error", test_nested_r_error);

    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        status = 1;
    }

    Rf_endEmbeddedR(0);

    return status;
}