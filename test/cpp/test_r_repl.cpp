#include "test_utils.hpp"

#include "xr_repl.hpp"
#include "xr_safe.hpp"

#include <Rembedded.h>

#include <cpp11/function.hpp>

#include <string>

namespace r = xeus_r::r;

namespace {

using xeus_r::test::check;

void disable_error_messages()
{
    cpp11::package("base")["options"](
        cpp11::named_arg("show.error.messages") = false
    );
}

void test_parse_valid()
{
    r::repl repl;

    check(!repl.has_cell(), "Unexpected pending cell");
    check(!repl.has_next(), "Unexpected pending expression");

    check(
        repl.parse("6 * 7", 1) == PARSE_OK,
        "Parsing failed"
    );

    check(repl.has_cell(), "Missing cell");
    check(repl.has_next(), "Missing expression");
    check(repl.size() == 1, "Incorrect expression count");
    check(repl.position() == 0, "Incorrect position");

    check(
        TYPEOF(repl.expression()) == LANGSXP,
        "Expected a language object"
    );
}

void test_parse_multiple()
{
    r::repl repl;

    check(
        repl.parse("1L\n2L\n3L", 2) == PARSE_OK,
        "Parsing failed"
    );

    check(repl.size() == 3, "Incorrect expression count");

    for (int i = 0; i < 3; ++i)
    {
        check(repl.has_next(), "Missing expression");
        check(repl.position() == i, "Incorrect position");

        cpp11::integers value(repl.expression());

        check(
            value[0] == i + 1,
            "Incorrect expression"
        );

        repl.advance();
    }

    check(!repl.has_next(), "Unexpected expression");
    check(repl.has_cell(), "Cell released prematurely");

    repl.clear();

    check(!repl.has_cell(), "Cell not released");
    check(repl.size() == 0, "Incorrect size after clear");
    check(repl.position() == 0, "Position not reset");
}

void test_parse_empty()
{
    r::repl repl;

    const auto status = repl.parse("", 3);

    check(
        status == PARSE_OK || status == PARSE_NULL,
        "Unexpected empty source status"
    );

    check(!repl.has_next(), "Unexpected expression");
    check(repl.size() == 0, "Expected empty cell");

    repl.clear();
}

void test_parse_incomplete()
{
    r::repl repl;

    check(
        repl.parse("1 +", 4) == PARSE_INCOMPLETE,
        "Expected incomplete source"
    );

    check(!repl.has_cell(), "Unexpected pending cell");
}

void test_parse_error()
{
    r::repl repl;

    check(
        repl.parse("1 + )", 5) == PARSE_ERROR,
        "Expected syntax error"
    );

    check(!repl.has_cell(), "Unexpected pending cell");
}

void test_parse_nonlocal_exit()
{
    r::repl repl;

    check(
        repl.parse("1 |> 2", 6) == PARSE_ERROR,
        "Expected invalid pipe error"
    );

    check(!repl.has_cell(), "Unexpected pending cell");
}

void test_parse_utf8()
{
    r::repl repl;

    const std::string expected = u8"é漢🙂";
    const std::string code = "\"" + expected + "\"";

    check(
        repl.parse(code, 7) == PARSE_OK,
        "UTF-8 parsing failed"
    );

    cpp11::strings value(repl.expression());

    check(
        static_cast<std::string>(value[0]) == expected,
        "UTF-8 source was not preserved"
    );
}

void test_parse_srcref()
{
    r::repl repl;

    check(
        repl.parse("1L\n\n2L", 42) == PARSE_OK,
        "Parsing failed"
    );

    check(
        repl.srcref() != R_NilValue,
        "Missing source reference"
    );

    cpp11::integers first(repl.srcref());

    check(first[0] == 1, "Incorrect first source line");

    SEXP srcfile = Rf_getAttrib(
        first,
        Rf_install("srcfile")
    );

    check(srcfile != R_NilValue, "Missing source file");

    cpp11::strings filename(
        cpp11::package("base")["get"](
            "filename",
            cpp11::named_arg("envir") = srcfile,
            cpp11::named_arg("inherits") = false
        )
    );

    check(
        static_cast<std::string>(filename[0]) == "cell-42.R",
        "Incorrect source filename"
    );

    repl.advance();

    cpp11::integers second(repl.srcref());

    check(second[0] == 3, "Incorrect second source line");
}

void test_parse_pending_cell()
{
    r::repl repl;

    check(
        repl.parse("42L", 8) == PARSE_OK,
        "Initial parsing failed"
    );

    bool rejected = false;

    try
    {
        repl.parse("43L", 9);
    }
    catch (const std::logic_error&)
    {
        rejected = true;
    }

    check(rejected, "Pending cell was not protected");

    cpp11::integers value(repl.expression());

    check(value[0] == 42, "Pending cell was modified");
}

void test_parse_embedded_nul()
{
    r::repl repl;

    bool rejected = false;

    try
    {
        repl.parse(std::string("1\0+2", 4), 10);
    }
    catch (const std::invalid_argument&)
    {
        rejected = true;
    }

    check(rejected, "Embedded NUL was accepted");
    check(!repl.has_cell(), "Unexpected pending cell");
}

void test_parse_recovery()
{
    r::repl repl;

    for (int i = 0; i < 100; ++i)
    {
        check(
            repl.parse("1 + )", i) == PARSE_ERROR,
            "Expected syntax error"
        );

        check(
            repl.parse("1 |> 2", i) == PARSE_ERROR,
            "Expected invalid pipe error"
        );

        check(
            repl.parse("1 +", i) == PARSE_INCOMPLETE,
            "Expected incomplete source"
        );

        check(
            repl.parse("42L", i) == PARSE_OK,
            "Parsing recovery failed"
        );

        repl.clear();
    }
}

void test_parse_ownership()
{
    // Warm up cpp11 and the parsing infrastructure.
    {
        r::repl repl;

        check(
            repl.parse("42L", 0) == PARSE_OK,
            "Warm-up parsing failed"
        );
    }

    const auto before = cpp11::detail::store::count();

    for (int i = 0; i < 100; ++i)
    {
        r::repl repl;

        check(
            repl.parse("42L", i) == PARSE_OK,
            "Parsing failed"
        );

        if (i % 2 == 0)
        {
            repl.clear();
        }

        // Otherwise rely on destruction.
    }

    check(
        cpp11::detail::store::count() == before,
        "Parsed expression ownership leaked"
    );
}

void test_parse_gc()
{
    r::repl repl;

    check(
        repl.parse("42L\n43L", 11) == PARSE_OK,
        "Parsing failed"
    );

    cpp11::package("base")["gc"]();

    cpp11::integers first(repl.expression());

    check(first[0] == 42, "Expression lost during GC");

    repl.advance();

    cpp11::package("base")["gc"]();

    cpp11::integers second(repl.expression());

    check(second[0] == 43, "Expression lost during GC");

    check(
        repl.srcref() != R_NilValue,
        "Source reference lost during GC"
    );
}

}

int main()
{
    char arg0[] = "test_r_repl";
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

    try
    {
        r::safe_execute([]() {
            disable_error_messages();
        });

        RUN_TEST(test_parse_valid);
        RUN_TEST(test_parse_multiple);
        RUN_TEST(test_parse_empty);

        RUN_TEST(test_parse_incomplete);
        RUN_TEST(test_parse_error);
        RUN_TEST(test_parse_nonlocal_exit);

        RUN_TEST(test_parse_utf8);
        RUN_TEST(test_parse_srcref);

        RUN_TEST(test_parse_pending_cell);
        RUN_TEST(test_parse_embedded_nul);
        RUN_TEST(test_parse_recovery);

        RUN_TEST(test_parse_ownership);
        RUN_TEST(test_parse_gc);
    }
    catch (const std::exception& e)
    {
        std::cerr << e.what() << '\n';
        status = 1;
    }

    Rf_endEmbeddedR(0);

    return status;
}
