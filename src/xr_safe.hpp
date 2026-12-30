#ifndef XEUS_R_SAFE_HPP
#define XEUS_R_SAFE_HPP

#include <exception>
#include <functional>
#include <optional>
#include <stdexcept>
#include <type_traits>
#include <utility>

#include <cstdio>

#include <R.h>
#include <Rinternals.h>
#include <R_ext/Error.h>

#include <cpp11/protect.hpp>

#include "xr_stepping.hpp"

namespace xeus_r {
namespace r {

class evaluation_error : public std::runtime_error {
public:
    evaluation_error()
        : std::runtime_error("R evaluation aborted")
    {
    }
};

namespace detail {

template <class F>
void safe_execute_void(F&& f)
{
    using function_type = std::remove_reference_t<F>;

    struct context {
        function_type* function;
        std::exception_ptr exception;
    };

    context ctx{&f, nullptr};

    const suspended_stepping suspended;

    Rboolean success = R_ToplevelExec(
        [](void* data) {
            auto* ctx = static_cast<context*>(data);

            SEXP token = R_NilValue;

            try {
                std::invoke(*ctx->function);
            } catch (const cpp11::unwind_exception& e) {
                token = e.token;
            } catch (...) {
                ctx->exception = std::current_exception();
            }

            if (token != R_NilValue) {
                R_ContinueUnwind(token);
            }

            if (ctx->exception) {
                // Unwind the R context and restore the protection stack
                // before propagating the original C++ exception.
                Rf_error("C++ exception during R evaluation");
            }
        },
        &ctx
    );

    if (ctx.exception) {
        std::rethrow_exception(ctx.exception);
    }

    if (!success) {
        throw evaluation_error();
    }
}

}

template <class F>
auto safe_execute(F&& f) -> std::invoke_result_t<F>
{
    using result_type = std::invoke_result_t<F>;

    if constexpr (std::is_void_v<result_type>) {
        detail::safe_execute_void(std::forward<F>(f));
    } else {
        static_assert(
            !std::is_reference_v<result_type>,
            "safe_execute does not support reference results"
        );

        std::optional<result_type> result;

        detail::safe_execute_void([&]() {
            result.emplace(
                std::invoke(std::forward<F>(f))
            );
        });

        return std::move(result.value());
    }
}

template <class F>
SEXP safe_call(F&& f)
{
    SEXP token = R_NilValue;
    char message[4096] = {};

    try {
        return std::invoke(std::forward<F>(f));

    } catch (const cpp11::unwind_exception& e) {
        token = e.token;

    } catch (const std::exception& e) {
        std::snprintf(
            message,
            sizeof(message),
            "%s",
            e.what()
        );

    } catch (...) {
        std::snprintf(
            message,
            sizeof(message),
            "%s",
            "Unknown C++ exception"
        );
    }

    if (token != R_NilValue) {
        R_ContinueUnwind(token);
    }

    Rf_error("%s", message);

    return R_NilValue;
}

namespace detail {

template <auto Function>
struct call_trampoline;

template <class... Args, SEXP (*Function)(Args...)>
struct call_trampoline<Function> {
    static_assert(
        (std::is_same_v<Args, SEXP> && ...),
        "Native R routines must accept SEXP arguments"
    );

    static constexpr int arity = sizeof...(Args);

    static SEXP invoke(Args... args)
    {
        return safe_call([&]() -> SEXP {
            return Function(args...);
        });
    }
};

} // namespace detail

template <auto Function>
constexpr auto safe_native_call =
    &detail::call_trampoline<Function>::invoke;

template <auto Function>
constexpr int native_call_arity =
    detail::call_trampoline<Function>::arity;

}
}

#endif