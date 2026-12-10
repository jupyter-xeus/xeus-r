#include "test_utils.hpp"

#include "xr_repl_step.hpp"

#include <cpp11.hpp>

#include <Rembedded.h>
#include <R_ext/Parse.h>

#ifndef _WIN32
#define R_INTERFACE_PTRS
#include <Rinterface.h>
#endif

#include <cstring>
#include <deque>
#include <string>
#include <vector>

namespace r = xeus_r::r;

namespace {

using xeus_r::test::check;

std::deque<std::string> input;

int read_console(
    const char*,
    unsigned char* buffer,
    int length,
    int
)
{
    if (input.empty())
    {
        return 0;
    }

    const std::string line = input.front();
    input.pop_front();

    std::strncpy(reinterpret_cast<char*>(buffer), line.c_str(), length - 1);
    buffer[length - 1] = '\0';

    return 1;
}

// Steps until R runs out of input, and returns the status of each step.
std::vector<r::repl_step_status> run(std::deque<std::string> lines)
{
    input = std::move(lines);

    std::vector<r::repl_step_status> statuses;

    for (int i = 0; i < 100; ++i)
    {
        const auto status = r::repl_step();

        statuses.push_back(status);

        if (status == r::repl_step_status::end_of_input)
        {
            return statuses;
        }
    }

    throw std::runtime_error("R did not run out of input");
}

std::size_t count(
    const std::vector<r::repl_step_status>& statuses,
    r::repl_step_status status
)
{
    std::size_t n = 0;

    for (auto s : statuses)
    {
        n += s == status;
    }

    return n;
}

// Evaluates R code outside the steps.
bool r_true(const char* code)
{
    ParseStatus status;

    SEXP exprs = PROTECT(R_ParseVector(
        Rf_mkString(code), -1, &status, R_NilValue
    ));

    check(status == PARSE_OK, "Test expression does not parse");

    int error = 0;
    SEXP value = R_tryEval(VECTOR_ELT(exprs, 0), R_GlobalEnv, &error);

    const bool result = !error &&
        TYPEOF(value) == LGLSXP &&
        Rf_length(value) == 1 &&
        LOGICAL(value)[0] == TRUE;

    UNPROTECT(1);

    return result;
}

void test_evaluation()
{
    const auto statuses = run({
        "x <- 6L\n",
        "y <- x * 7L\n"
    });

    check(statuses.size() == 3, "Expected one step per line");
    check(
        count(statuses, r::repl_step_status::completed) == 2,
        "Expected two completed steps"
    );
    check(r_true("identical(y, 42L)"), "Lines were not evaluated");
    check(r_true("identical(.Last.value, 42L)"), ".Last.value not set");
}

void test_incomplete()
{
    run({
        "f <- function() {\n",
        "  42L\n",
        "}\n"
    });

    check(r_true("identical(f(), 42L)"), "Incomplete input not continued");
}

void test_error_recovery()
{
    const auto statuses = run({
        "n <- 0L\n",
        "stop('boom')\n",
        "n <- n + 1L\n"
    });

    check(
        count(statuses, r::repl_step_status::toplevel_jump) == 1,
        "Expected one jump to top level"
    );

    // The input of the expression that jumped is discarded, and later
    // input is evaluated exactly once.
    check(r_true("identical(n, 1L)"), "Evaluation did not resume correctly");
    check(
        r_true("identical(geterrmessage(), 'Error: boom\\n')"),
        "geterrmessage() not set by the error"
    );
}

void test_repeated_errors()
{
    std::deque<std::string> lines{"k <- 0L\n"};

    for (int i = 0; i < 20; ++i)
    {
        lines.push_back("k <- k + 1L\n");
        lines.push_back("stop('again')\n");
    }

    const auto statuses = run(std::move(lines));

    check(
        count(statuses, r::repl_step_status::toplevel_jump) == 20,
        "Expected a jump to top level per error"
    );
    check(r_true("identical(k, 20L)"), "Evaluation did not resume");
}

void test_toplevel_context()
{
    run({
        "stop('boom')\n",
        "frames <- sys.nframe()\n"
    });

    check(r_true("identical(frames, 0L)"), "Steps are not at top level");
}

void test_global_calling_handlers()
{
    // R_ToplevelExec() would hide global calling handlers during each
    // step: they must persist from one step to the next, including
    // across a jump to top level.
    run({
        "seen <- 0L\n",
        "globalCallingHandlers(message = function(m) seen <<- seen + 1L)\n",
        "message('one')\n",
        "stop('boom')\n",
        "message('two')\n",
        "invisible(globalCallingHandlers(NULL))\n",
        "message('three')\n"
    });

    check(r_true("identical(seen, 2L)"), "Global calling handler not run");
}

void test_deferred_warnings()
{
    run({
        "f <- function() { warning('deferred'); 1 }\n",
        "f()\n"
    });

    check(
        r_true("identical(names(baseenv()$last.warning), 'deferred')"),
        "Deferred warning not printed at top level"
    );
}

void test_task_callbacks()
{
    run({
        "calls <- 0L\n",
        "invisible(addTaskCallback(function(...) { calls <<- calls + 1L; TRUE }, name = 'step'))\n",
        "1\n",
        "stop('boom')\n",
        "2\n",
        "invisible(removeTaskCallback('step'))\n"
    });

    // As with run_Rmainloop(): callbacks run after each top-level
    // expression that completes while they are registered, not after the
    // error.
    check(r_true("identical(calls, 3L)"), "Task callbacks not run as by R");
}

void test_end_of_input()
{
    const auto statuses = run({});

    check(statuses.size() == 1, "Expected a single step");
    check(
        statuses.front() == r::repl_step_status::end_of_input,
        "Expected end of input"
    );
}

}

int main()
{
#ifdef _WIN32
    // R's console callbacks are installed through Rinterface.h, which
    // is Unix only.
    std::cout << "Skipping: R console callbacks unavailable" << std::endl;
    return 0;
#else
    char arg0[] = "test_r_repl_step";
    char arg1[] = "--vanilla";
    char arg2[] = "--silent";
    char arg3[] = "--no-readline";

    char* argv[] = {arg0, arg1, arg2, arg3, nullptr};

    Rf_initEmbeddedR(4, argv);

    R_Interactive = TRUE;
    ptr_R_ReadConsole = read_console;

    int status = 0;

    try
    {
        r::repl_step_initialize();

        RUN_TEST(test_evaluation);
        RUN_TEST(test_incomplete);
        RUN_TEST(test_error_recovery);
        RUN_TEST(test_repeated_errors);
        RUN_TEST(test_toplevel_context);
        RUN_TEST(test_global_calling_handlers);
        RUN_TEST(test_deferred_warnings);
        RUN_TEST(test_task_callbacks);
        RUN_TEST(test_end_of_input);
    }
    catch (const std::exception& e)
    {
        std::cout << "failed: " << e.what() << std::endl;
        status = 1;
    }

    Rf_endEmbeddedR(0);

    return status;
#endif
}
