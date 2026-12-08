#include "test_utils.hpp"
#include "xr_repl.hpp"
#include "xr_internals.hpp"
#include "xr_safe.hpp"

#include <Rembedded.h>
#include <cpp11/function.hpp>

namespace r = xeus_r::r;

namespace
{
using xeus_r::test::check;

void test_visible_result()
{
    r::repl repl;

    check(
        repl.parse("6L * 7L", 1) == PARSE_OK,
        "Parsing failed"
    );

    auto result = repl.evaluate_next();

    check(result.visible, "Result should be visible");
    check(TYPEOF(result.value) == INTSXP, "Expected integer");
    check(INTEGER(result.value)[0] == 42, "Incorrect result");

    check(repl.position() == 1, "Incorrect position");
    check(!repl.has_next(), "Unexpected pending expression");
    check(!repl.aborted(), "Cell unexpectedly aborted");
}

void test_invisible_result()
{
    r::repl repl;

    check(
        repl.parse("invisible(42L)", 1) == PARSE_OK,
        "Parsing failed"
    );

    auto result = repl.evaluate_next();

    check(!result.visible, "Result should be invisible");
    check(TYPEOF(result.value) == INTSXP, "Expected integer");
    check(INTEGER(result.value)[0] == 42, "Incorrect result");
}

void test_null_result()
{
    r::repl repl;

    check(
        repl.parse("NULL", 1) == PARSE_OK,
        "Parsing failed"
    );

    auto result = repl.evaluate_next();

    check(result.visible, "NULL should be visible");
    check(result.value == R_NilValue, "Expected NULL");
}

void test_multiple_expressions()
{
    r::repl repl;

    check(
        repl.parse("1L\ninvisible(2L)\n3L", 1) == PARSE_OK,
        "Parsing failed"
    );

    for (int i = 1; i <= 3; ++i)
    {
        check(repl.has_next(), "Missing expression");

        auto result = repl.evaluate_next();

        check(
            INTEGER(result.value)[0] == i,
            "Incorrect result"
        );

        check(
            result.visible == (i != 2),
            "Incorrect visibility"
        );

        check(
            repl.position() == i,
            "Incorrect position"
        );
    }

    check(!repl.has_next(), "Cell not exhausted");
    check(repl.has_cell(), "Cell released prematurely");
    check(!repl.aborted(), "Cell unexpectedly aborted");
}

void test_assignment()
{
    r::repl repl;

    check(
        repl.parse(
            ".xeus_repl_test_value <- 42L\n"
            ".xeus_repl_test_value",
            1
        ) == PARSE_OK,
        "Parsing failed"
    );

    auto assignment = repl.evaluate_next();

    check(!assignment.visible, "Assignment should be invisible");
    check(INTEGER(assignment.value)[0] == 42, "Incorrect assignment");

    auto result = repl.evaluate_next();

    check(result.visible, "Lookup should be visible");
    check(INTEGER(result.value)[0] == 42, "Incorrect lookup");
}

void test_srcref_restoration()
{
    r::repl repl;

    check(
        repl.parse("42L", 1) == PARSE_OK,
        "Parsing failed"
    );

    SEXP previous = R_Srcref;

    repl.evaluate_next();

    check(
        R_Srcref == previous,
        "Source reference was not restored"
    );
}

// The callback contains no destructor-dependent local objects.
// The repl itself lives outside the R recovery boundary.
void evaluate_one(void* data)
{
    auto* repl = static_cast<r::repl*>(data);
    repl->evaluate_next();
}

void test_native_error()
{
    r::repl repl;

    check(
        repl.parse(
            "stop('intentional error')\n42L",
            1
        ) == PARSE_OK,
        "Parsing failed"
    );

    SEXP previous = R_Srcref;

    Rboolean completed = R_ToplevelExec(
        evaluate_one,
        &repl
    );

    check(completed == FALSE, "R error did not propagate");
    check(repl.aborted(), "Cell was not marked aborted");
    check(!repl.has_next(), "Aborted cell can still execute");
    check(repl.has_cell(), "Cell was released during unwind");

    check(
        R_Srcref == previous,
        "Source reference was not restored after error"
    );

    repl.clear();

    check(!repl.has_cell(), "Cell was not cleared");
    check(!repl.aborted(), "Aborted state was not reset");
    check(repl.position() == 0, "Position was not reset");
}

void test_caught_error()
{
    r::repl repl;

    check(
        repl.parse(
            "tryCatch(stop('caught'), "
            "error = function(e) 42L)",
            1
        ) == PARSE_OK,
        "Parsing failed"
    );

    auto result = repl.evaluate_next();

    check(INTEGER(result.value)[0] == 42, "Incorrect result");
    check(!repl.aborted(), "Caught error aborted the cell");
}

void test_error_recovery()
{
    r::repl repl;

    check(
        repl.parse("stop('intentional error')", 1) == PARSE_OK,
        "Parsing failed"
    );

    check(
        R_ToplevelExec(evaluate_one, &repl) == FALSE,
        "Expected native error"
    );

    repl.clear();

    check(
        repl.parse("6L * 7L", 2) == PARSE_OK,
        "Parsing failed after recovery"
    );

    auto result = repl.evaluate_next();

    check(result.visible, "Result should be visible");
    check(INTEGER(result.value)[0] == 42, "Recovery failed");
    check(!repl.aborted(), "Recovered cell is aborted");
}

void test_failed_evaluation_preservation_balance()
{
    r::repl repl;

    // Warm up the parser and preservation machinery.
    check(
        repl.parse("42L", 1) == PARSE_OK,
        "Warmup failed"
    );

    repl.evaluate_next();
    repl.clear();

    const auto before = cpp11::detail::store::count();

    for (int i = 0; i < 100; ++i)
    {
        check(
            repl.parse(
                "stop('intentional error')",
                i + 2
            ) == PARSE_OK,
            "Parsing failed"
        );

        check(
            R_ToplevelExec(evaluate_one, &repl) == FALSE,
            "Expected native error"
        );

        check(repl.aborted(), "Cell was not aborted");

        repl.clear();

        check(
            cpp11::detail::store::count() == before,
            "Failed evaluation leaked preserved objects"
        );
    }
}

void test_result_survives_gc()
{
    r::repl repl;

    check(
        repl.parse("rep(42L, 1000L)", 1) == PARSE_OK,
        "Parsing failed"
    );

    auto result = repl.evaluate_next();

    check(repl.has_result(), "Missing result");

    r::safe_execute([]() {
        cpp11::package("base")["gc"]();
    });

    check(
        repl.result().value == result.value,
        "Result identity changed"
    );

    check(
        Rf_xlength(result.value) == 1000,
        "Incorrect result length"
    );

    check(
        INTEGER(result.value)[999] == 42,
        "Result did not survive GC"
    );
}

void test_result_lifecycle()
{
    r::repl repl;

    check(!repl.has_result(), "Unexpected initial result");

    check(
        repl.parse("42L\ninvisible(NULL)", 1) == PARSE_OK,
        "Parsing failed"
    );

    repl.evaluate_next();

    check(repl.has_result(), "Missing first result");
    check(repl.result().visible, "Expected visible result");

    repl.evaluate_next();

    check(repl.has_result(), "NULL is a valid result");
    check(repl.result().value == R_NilValue, "Expected NULL");
    check(!repl.result().visible, "Expected invisible result");

    repl.clear();

    check(!repl.has_result(), "Result was not cleared");
}

void test_error_invalidates_previous_result()
{
    r::repl repl;

    check(
        repl.parse(
            "42L\nstop('intentional error')",
            1
        ) == PARSE_OK,
        "Parsing failed"
    );

    repl.evaluate_next();

    check(repl.has_result(), "Missing first result");

    check(
        R_ToplevelExec(evaluate_one, &repl) == FALSE,
        "Expected native error"
    );

    check(repl.aborted(), "Expected aborted cell");
    check(!repl.has_result(), "Stale result after error");

    repl.clear();
}

}

int main()
{
    char arg0[] = "test_r_repl_native";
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
        r::safe_execute([]() {
            cpp11::package("base")["options"](
                cpp11::named_arg("show.error.messages") = false
            );
        });

        RUN_TEST(test_visible_result);
        RUN_TEST(test_invisible_result);
        RUN_TEST(test_null_result);
        RUN_TEST(test_multiple_expressions);
        RUN_TEST(test_assignment);
        RUN_TEST(test_srcref_restoration);
        RUN_TEST(test_native_error);
        RUN_TEST(test_caught_error);
        RUN_TEST(test_error_recovery);
        RUN_TEST(test_failed_evaluation_preservation_balance);

        RUN_TEST(test_result_survives_gc);
        RUN_TEST(test_result_lifecycle);
        RUN_TEST(test_error_invalidates_previous_result);
    }
    catch (const std::exception& e)
    {
        std::cerr << e.what() << std::endl;
        rc = 1;
    }

    Rf_endEmbeddedR(0);

    return rc;
}
