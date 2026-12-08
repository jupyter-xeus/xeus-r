#include <iostream>
#include <stdexcept>
#include <utility>

#define R_NO_REMAP
#define STRICT_R_HEADERS

#include <Rembedded.h>
#include <cpp11.hpp>
#include <cpp11/function.hpp>

#include "xr_safe.hpp"

namespace r = xeus_r::r;

using namespace cpp11::literals;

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

void test_function()
{
    auto plus = cpp11::package("base")["+"];

    cpp11::sexp result = plus(20, 22);

    check(
        cpp11::as_cpp<int>(result) == 42,
        "Unexpected evaluation result"
    );
}

void test_named_arguments()
{
    auto seq = cpp11::package("base")["seq.int"];

    cpp11::integers result(
        seq(
            "from"_nm = 20,
            "to"_nm = 22,
            "by"_nm = 2
        )
    );

    check(result.size() == 2, "Unexpected sequence length");
    check(result[0] == 20, "Unexpected first element");
    check(result[1] == 22, "Unexpected second element");
}

cpp11::function make_function()
{
    auto parse = cpp11::package("base")["parse"];

    cpp11::sexp expression = parse(
        "text"_nm = "local({ x <- 20L; function(y) x + y })"
    );

    cpp11::sexp closure = cpp11::safe[Rf_eval](
        VECTOR_ELT(expression, 0),
        R_GlobalEnv
    );

    return cpp11::function(closure);
}

void test_function_lifetime()
{
    auto callback = make_function();

    for (int i = 0; i < 10; ++i) {
        cpp11::safe[R_gc]();

        cpp11::sexp result = callback(22);

        check(
            cpp11::as_cpp<int>(result) == 42,
            "Returned function did not survive GC"
        );
    }
}

void test_preservation_balance()
{
    auto before = cpp11::detail::store::count();

    for (int i = 0; i < 100; ++i) {
        test_function();
        test_named_arguments();

        auto callback = make_function();
        cpp11::sexp result = callback(22);

        check(
            cpp11::as_cpp<int>(result) == 42,
            "Unexpected callback result"
        );
    }

    cpp11::safe[R_gc]();

    check(
        cpp11::detail::store::count() == before,
        "Function invocation leaked preserved objects"
    );
}

void test_evaluation_error()
{
    auto before = cpp11::detail::store::count();

    for (int i = 0; i < 100; ++i) {
        bool caught = false;

        try {
            r::safe_execute([]() {
                auto stop = cpp11::package("base")["stop"];

                stop("Expected R error");
            });
        } catch (const r::evaluation_error&) {
            caught = true;
        }

        check(caught, "R error did not propagate");

        check(
            cpp11::detail::store::count() == before,
            "Failed invocation leaked preserved objects"
        );
    }

    r::safe_execute([]() {
        test_function();
    });
}

void set_gctorture(bool enabled)
{
    auto gctorture = cpp11::package("base")["gctorture"];

    gctorture(enabled);
}

void test_gctorture()
{
    r::safe_execute([]() {
        set_gctorture(true);
    });

    try {
        r::safe_execute([]() {
            test_function();
            test_named_arguments();
            test_function_lifetime();
        });
    } catch (...) {
        r::safe_execute([]() {
            set_gctorture(false);
        });

        throw;
    }

    r::safe_execute([]() {
        set_gctorture(false);
    });
}

void disable_error_messages()
{
    auto options = cpp11::package("base")["options"];

    options("show.error.messages"_nm = false);
}

}

int main()
{
    char arg0[] = "test_r_function";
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
            disable_error_messages();

            run_test("test_function", test_function);
            run_test("test_named_arguments", test_named_arguments);

            run_test(
                "test_function_lifetime",
                test_function_lifetime
            );

            run_test(
                "test_preservation_balance",
                test_preservation_balance
            );
        });

        run_test(
            "test_evaluation_error",
            test_evaluation_error
        );

        run_test("test_gctorture", test_gctorture);

    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        status = 1;
    }

    Rf_endEmbeddedR(0);

    return status;
}
