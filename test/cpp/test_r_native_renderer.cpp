#include "test_utils.hpp"
#include "xr_native_renderer.hpp"
#include "xr_internals.hpp"
#include "xr_safe.hpp"
#include "xr_runtime.hpp"

#include <Rembedded.h>
#include <cpp11.hpp>

#include <string>

namespace r = xeus_r::r;

namespace
{
    using xeus_r::test::check;

    cpp11::sexp eval(const char* code)
    {
        return r::safe_execute([&]() {
            auto expressions =
                cpp11::package("base")["parse"](
                    cpp11::named_arg("text") = code
                );

            return cpp11::sexp(
                cpp11::safe[Rf_eval](
                    VECTOR_ELT(expressions.data(), 0),
                    R_GlobalEnv
                )
            );
        });
    }

    void collect_garbage()
    {
        r::safe_execute([]() {
            cpp11::package("base")["gc"]();
        });
    }

    void evaluate_renderer(void* data)
    {
        static_cast<r::native_renderer*>(data)->evaluate();
    }

    void render(r::native_renderer& renderer)
    {
        check(
            R_ToplevelExec(
                evaluate_renderer,
                &renderer
            ) == TRUE,
            "Rendering failed"
        );

        check(renderer.has_result(), "Missing result");
        check(!renderer.evaluating(), "Renderer still active");
        check(!renderer.aborted(), "Renderer unexpectedly aborted");
    }

    void check_text(
        const r::native_renderer& renderer,
        const std::string& expected
    )
    {
        const auto result = renderer.result();

        check(
            result.data.find("text/plain") != std::string::npos,
            "Missing text/plain representation"
        );

        check(
            result.data.find(expected) != std::string::npos,
            "Incorrect representation"
        );
    }

    void test_scalar()
    {
        r::native_renderer renderer;

        auto value = eval("42L");

        renderer.prepare(value);
        render(renderer);

        check_text(renderer, "[1] 42");
    }

    void test_null()
    {
        r::native_renderer renderer;

        renderer.prepare(R_NilValue);
        render(renderer);

        check_text(renderer, "NULL");
    }

    void test_language_object()
    {
        r::native_renderer renderer;

        auto value = eval(
            "quote(stop('must not execute'))"
        );

        renderer.prepare(value);
        render(renderer);

        check_text(renderer, "must not execute");
    }

    void test_symbol()
    {
        r::native_renderer renderer;

        auto value = eval(
            "quote(.xeus_unbound_renderer_symbol)"
        );

        renderer.prepare(value);
        render(renderer);

        check_text(
            renderer,
            ".xeus_unbound_renderer_symbol"
        );
    }

    void test_call_survives_gc()
    {
        r::native_renderer renderer;

        {
            auto value = eval("paste0('renderer-', 42L)");
            renderer.prepare(value);
        }

        collect_garbage();

        render(renderer);

        check_text(renderer, "renderer-42");
    }

    void test_result_survives_gc()
    {
        r::native_renderer renderer;

        auto value = eval("42L");

        renderer.prepare(value);
        render(renderer);

        const auto before = renderer.result();

        collect_garbage();

        const auto after = renderer.result();

        check(before.data == after.data, "Result changed");
        check(
            before.metadata == after.metadata,
            "Metadata changed"
        );
    }

    void test_result_lifecycle()
    {
        r::native_renderer renderer;

        check(!renderer.has_result(), "Unexpected result");

        auto value = eval("42L");

        renderer.prepare(value);

        check(!renderer.has_result(), "Premature result");

        render(renderer);

        renderer.clear();

        check(!renderer.has_result(), "Result not cleared");
        check(!renderer.aborted(), "Unexpected aborted state");
        check(!renderer.evaluating(), "Renderer still active");

        auto next = eval("43L");

        renderer.prepare(next);
        render(renderer);

        check_text(renderer, "[1] 43");
    }

        void initialize_failing_method()
    {
        eval(
            "print.xeus_failing_render <- function(x, ...) "
            "stop('Rendering failed intentionally')"
        );
    }

    void test_native_error()
    {
        initialize_failing_method();

        r::native_renderer renderer;

        auto value = eval(
            "structure(42L, class = 'xeus_failing_render')"
        );

        renderer.prepare(value);

        check(
            R_ToplevelExec(
                evaluate_renderer,
                &renderer
            ) == FALSE,
            "Rendering error did not propagate"
        );

        check(renderer.aborted(), "Renderer not aborted");
        check(!renderer.evaluating(), "Renderer still active");
        check(!renderer.has_result(), "Unexpected result");
    }

    void test_error_recovery()
    {
        initialize_failing_method();

        r::native_renderer renderer;

        auto failing = eval(
            "structure(42L, class = 'xeus_failing_render')"
        );

        renderer.prepare(failing);

        check(
            R_ToplevelExec(
                evaluate_renderer,
                &renderer
            ) == FALSE,
            "Expected rendering error"
        );

        renderer.clear();

        check(!renderer.aborted(), "Aborted state not cleared");
        check(!renderer.has_result(), "Unexpected result");

        auto value = eval("42L");

        renderer.prepare(value);
        render(renderer);

        check_text(renderer, "[1] 42");
    }

    void test_failed_rendering_preservation_balance()
    {
        initialize_failing_method();

        r::native_renderer renderer;

        auto value = eval(
            "structure(42L, class = 'xeus_failing_render')"
        );

        renderer.prepare(value);

        check(
            R_ToplevelExec(
                evaluate_renderer,
                &renderer
            ) == FALSE,
            "Expected rendering error"
        );

        renderer.clear();

        const auto before = cpp11::detail::store::count();

        for (int i = 0; i < 100; ++i)
        {
            renderer.prepare(value);

            check(
                R_ToplevelExec(
                    evaluate_renderer,
                    &renderer
                ) == FALSE,
                "Expected rendering error"
            );

            check(renderer.aborted(), "Renderer not aborted");

            renderer.clear();

            check(
                cpp11::detail::store::count() == before,
                "Failed rendering leaked preserved objects"
            );
        }
    }

    struct visibility_test_context
    {
        r::native_renderer* renderer;
        Rboolean expected;
        bool restored;
    };

    void evaluate_with_visibility(void* data)
    {
        auto* context =
            static_cast<visibility_test_context*>(data);

        R_Visible = context->expected;

        context->renderer->evaluate();

        context->restored =
            R_Visible == context->expected;
    }

    void test_visibility_restoration()
    {
        r::native_renderer renderer;

        auto value = eval("42L");

        for (auto visible : {FALSE, TRUE})
        {
            renderer.prepare(value);

            visibility_test_context context{
                &renderer,
                visible,
                false
            };

            check(
                R_ToplevelExec(
                    evaluate_with_visibility,
                    &context
                ) == TRUE,
                "Rendering failed"
            );

            check(
                context.restored,
                "Visibility was not restored"
            );

            check(renderer.has_result(), "Missing result");

            renderer.clear();
        }
    }

    struct srcref_test_context
    {
        r::native_renderer* renderer;
        SEXP srcref;
        bool restored;
    };

    void evaluate_with_srcref(void* data)
    {
        auto* context =
            static_cast<srcref_test_context*>(data);

        SEXP previous = PROTECT(R_Srcref);

        R_Srcref = context->srcref;

        context->renderer->evaluate();

        context->restored =
            R_Srcref == context->srcref;

        R_Srcref = previous;

        UNPROTECT(1);
    }

    void test_srcref_restoration()
    {
        r::native_renderer renderer;

        auto value = eval("42L");

        auto srcref = eval(
            "attr(parse(text = '42L', "
            "keep.source = TRUE), 'srcref')[[1L]]"
        );

        check(
            srcref.data() != R_NilValue,
            "Missing test source reference"
        );

        renderer.prepare(value);

        srcref_test_context context{
            &renderer,
            srcref.data(),
            false
        };

        check(
            R_ToplevelExec(
                evaluate_with_srcref,
                &context
            ) == TRUE,
            "Rendering failed"
        );

        check(
            context.restored,
            "Source reference was not restored"
        );
    }

    void test_last_value_preservation()
    {
        r::native_renderer renderer;

        auto previous = eval("base::.Last.value");
        auto value = eval("42L");

        renderer.prepare(value);
        render(renderer);

        auto current = eval("base::.Last.value");

        check(
            current.data() == previous.data(),
            ".Last.value was replaced by rendering"
        );
    }

}

int main()
{
    char arg0[] = "test_r_native_renderer";
    char arg1[] = "--vanilla";
    char arg2[] = "--silent";

    char* argv[] = {
        arg0,
        arg1,
        arg2,
        nullptr
    };

    Rf_initEmbeddedR(3, argv);

    int rc = 0;

    try
    {
        r::safe_execute([]() { r::runtime_load(); });
        eval("options(show.error.messages = FALSE)");

        RUN_TEST(test_scalar);
        RUN_TEST(test_null);
        RUN_TEST(test_language_object);
        RUN_TEST(test_symbol);

        RUN_TEST(test_call_survives_gc);
        RUN_TEST(test_result_survives_gc);
        RUN_TEST(test_result_lifecycle);

        RUN_TEST(test_native_error);
        RUN_TEST(test_error_recovery);
        RUN_TEST(test_failed_rendering_preservation_balance);

        RUN_TEST(test_visibility_restoration);
        RUN_TEST(test_srcref_restoration);
        RUN_TEST(test_last_value_preservation);
    }
    catch (const std::exception& e)
    {
        std::cerr << e.what() << std::endl;
        rc = 1;
    }

    Rf_endEmbeddedR(0);

    return rc;
}
