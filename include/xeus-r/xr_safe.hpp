#ifndef XEUS_R_SAFE_HPP
#define XEUS_R_SAFE_HPP

#include <exception>
#include <functional>
#include <stdexcept>
#include <type_traits>
#include <utility>

#include <Rinternals.h>

namespace xeus_r {
namespace r {

class evaluation_error : public std::runtime_error {
public:
    evaluation_error()
        : std::runtime_error("R evaluation aborted")
    {
    }
};

template <class F>
void safe_execute(F&& f)
{
    using function_type = std::remove_reference_t<F>;

    struct context {
        function_type* function;
        std::exception_ptr exception;
    };

    context ctx{&f, nullptr};

    Rboolean success = R_ToplevelExec(
        [](void* data) {
            auto* ctx = static_cast<context*>(data);

            try {
                std::invoke(*ctx->function);
            } catch (...) {
                ctx->exception = std::current_exception();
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
}

#endif