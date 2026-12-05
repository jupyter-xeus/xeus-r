#include <iostream>
#include <stdexcept>
#include <string>
#include <utility>
#include <thread>
#include <vector>

#define R_NO_REMAP
#define STRICT_R_HEADERS

#include <R.h>
#include <Rembedded.h>
#include <Rinternals.h>

#include "xr_safe.hpp"
#include "xeus-r/xsession.hpp"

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

void test_threaded_r_session()
{
    xeus_r::session session;

    std::exception_ptr kernel_error;

    std::thread kernel([&]() {
        try {
            session.bind_kernel_thread();

            int result = session.invoke([&]() {
                check(
                    session.is_session_thread(),
                    "R evaluation on the wrong thread"
                );

                check(
                    !session.is_kernel_thread(),
                    "R evaluation on the kernel thread"
                );

                return evaluate_sum();
            });

            check(result == 42, "Unexpected R result");

        } catch (...) {
            kernel_error = std::current_exception();
        }

        session.stop();
    });

    session.run();

    kernel.join();

    if (kernel_error) {
        std::rethrow_exception(kernel_error);
    }
}

void test_threaded_r_error()
{
    xeus_r::session session;

    std::exception_ptr kernel_error;

    std::thread kernel([&]() {
        try {
            session.bind_kernel_thread();

            for (int i = 0; i < 100; ++i) {
                bool caught = false;

                try {
                    session.invoke([]() {
                        r::safe_execute([]() {
                            Rf_error("Expected R error");
                        });
                    });
                } catch (const r::evaluation_error&) {
                    caught = true;
                }

                check(
                    caught,
                    "R error did not reach the kernel thread"
                );

                int result = session.invoke([]() {
                    return evaluate_sum();
                });

                check(
                    result == 42,
                    "R evaluation failed after an error"
                );
            }

        } catch (...) {
            kernel_error = std::current_exception();
        }

        session.stop();
    });

    session.run();

    kernel.join();

    if (kernel_error) {
        std::rethrow_exception(kernel_error);
    }
}

void test_threaded_r_bidirectional()
{
    xeus_r::session session;

    std::exception_ptr kernel_error;
    std::vector<int> published;

    std::thread kernel([&]() {
        try {
            session.bind_kernel_thread();

            int result = session.invoke([&]() {
                int value = evaluate_sum();

                session.post_kernel([&, value]() {
                    check(
                        session.is_kernel_thread(),
                        "Publication on the wrong thread"
                    );

                    published.push_back(value);
                });

                int response = session.invoke_kernel([&]() {
                    check(
                        session.is_kernel_thread(),
                        "Callback on the wrong thread"
                    );

                    published.push_back(43);

                    return 44;
                });

                return response;
            });

            check(result == 44, "Unexpected callback result");

            check(
                published == std::vector<int>{42, 43},
                "Unexpected publication order"
            );

        } catch (...) {
            kernel_error = std::current_exception();
        }

        session.stop();
    });

    session.run();

    kernel.join();

    if (kernel_error) {
        std::rethrow_exception(kernel_error);
    }
}

void test_cpp11_threaded_error()
{
    xeus_r::session session;
    std::exception_ptr kernel_error;

    std::thread kernel([&]() {
        try {
            session.bind_kernel_thread();

            for (int i = 0; i < 100; ++i) {
                bool caught = false;

                try {
                    session.invoke([&]() {
                        check(
                            session.is_session_thread(),
                            "R evaluation on the wrong thread"
                        );

                        r::safe_execute([]() {
                            cpp11::stop("Expected threaded error");
                        });
                    });
                } catch (const r::evaluation_error&) {
                    caught = true;
                }

                check(
                    caught,
                    "cpp11 error did not reach the kernel thread"
                );

                check(
                    session.invoke([]() {
                        return evaluate_sum();
                    }) == 42,
                    "R evaluation failed after cpp11 error"
                );
            }
        } catch (...) {
            kernel_error = std::current_exception();
        }

        session.stop();
    });

    session.run();
    kernel.join();

    if (kernel_error) {
        std::rethrow_exception(kernel_error);
    }
}

}

int main()
{
    char arg0[] = "test_r_session";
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
            "test_threaded_r_session",
            test_threaded_r_session
        );

        run_test(
            "test_threaded_r_error",
            test_threaded_r_error
        );

        run_test(
            "test_threaded_r_bidirectional",
            test_threaded_r_bidirectional
        );

        run_test(
            "test_cpp11_threaded_error",
            test_cpp11_threaded_error
        );

    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        status = 1;
    }

    Rf_endEmbeddedR(0);

    return status;
}
