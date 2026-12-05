#include <iostream>
#include <stdexcept>
#include <utility>

#define R_NO_REMAP
#define STRICT_R_HEADERS

#include <Rembedded.h>
#include <cpp11.hpp>

#include "rtools.hpp"
#include "xr_safe.hpp"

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

void test_pairlist()
{
    cpp11::sexp x = cpp11::as_sexp(20);
    cpp11::sexp y = cpp11::as_sexp(22);

    cpp11::sexp list = r::r_pairlist(x.data(), y.data());

    check(TYPEOF(list) == LISTSXP, "Expected pairlist");
    check(Rf_length(list) == 2, "Unexpected length");

    check(CAR(list) == x.data(), "Unexpected first element");
    check(CADR(list) == y.data(), "Unexpected second element");
    check(CDDR(list) == R_NilValue, "Unexpected tail");
}

void test_call()
{
    cpp11::sexp x = cpp11::as_sexp(20);
    cpp11::sexp y = cpp11::as_sexp(22);

    SEXP plus = cpp11::safe[Rf_install]("+");

    cpp11::sexp call = r::r_call(
        plus, x.data(), y.data()
    );

    check(TYPEOF(call) == LANGSXP, "Expected language object");
    check(CAR(call) == plus, "Unexpected call head");
    check(CADR(call) == x.data(), "Unexpected first argument");
    check(CADDR(call) == y.data(), "Unexpected second argument");

    cpp11::sexp result = cpp11::safe[Rf_eval](
        call.data(), R_BaseEnv
    );

    check(
        cpp11::as_cpp<int>(result) == 42,
        "Unexpected evaluation result"
    );
}

cpp11::sexp make_call()
{
    cpp11::sexp x = cpp11::as_sexp(20);
    cpp11::sexp y = cpp11::as_sexp(22);

    return r::r_call(
        cpp11::safe[Rf_install]("+"),
        x.data(),
        y.data()
    );
}

void test_return_lifetime()
{
    cpp11::sexp call = make_call();

    for (int i = 0; i < 10; ++i) {
        cpp11::safe[R_gc]();

        cpp11::sexp result = cpp11::safe[Rf_eval](
            call.data(), R_BaseEnv
        );

        check(
            cpp11::as_cpp<int>(result) == 42,
            "Returned call did not survive GC"
        );
    }
}

void test_preservation_balance()
{
    auto before = cpp11::detail::store::count();

    for (int i = 0; i < 100; ++i) {
        test_pairlist();
        test_call();
    }

    cpp11::safe[R_gc]();

    check(
        cpp11::detail::store::count() == before,
        "Call construction leaked preserved objects"
    );
}

void test_evaluation_error()
{
    auto before = cpp11::detail::store::count();

    for (int i = 0; i < 100; ++i) {
        bool caught = false;

        try {
            r::safe_execute([]() {
                cpp11::sexp message =
                    cpp11::as_sexp("Expected R error");

                cpp11::sexp call = r::r_call(
                    cpp11::safe[Rf_install]("stop"),
                    message.data()
                );

                cpp11::safe[Rf_eval](
                    call.data(), R_BaseEnv
                );
            });
        } catch (const r::evaluation_error&) {
            caught = true;
        }

        check(caught, "R error did not propagate");

        check(
            cpp11::detail::store::count() == before,
            "Failed evaluation leaked preserved objects"
        );
    }

    test_call();
}

void set_gctorture(bool enabled)
{
    cpp11::sexp value = cpp11::as_sexp(enabled);

    cpp11::sexp call = r::r_call(
        cpp11::safe[Rf_install]("gctorture"),
        value.data()
    );

    cpp11::safe[Rf_eval](call.data(), R_BaseEnv);
}

void test_gctorture()
{
    r::safe_execute([]() {
        set_gctorture(true);
    });

    try {
        r::safe_execute([]() {
            test_pairlist();
            test_call();
            test_return_lifetime();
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
    cpp11::sexp value = cpp11::as_sexp(false);

    cpp11::sexp call = r::r_call(
        cpp11::safe[Rf_install]("options"),
        value.data()
    );

    SET_TAG(
        CDR(call),
        cpp11::safe[Rf_install]("show.error.messages")
    );

    cpp11::safe[Rf_eval](call.data(), R_BaseEnv);
}

}

int main()
{
    char arg0[] = "test_rtools";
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

            run_test("test_pairlist", test_pairlist);
            run_test("test_call", test_call);
            run_test(
                "test_return_lifetime",
                test_return_lifetime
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
