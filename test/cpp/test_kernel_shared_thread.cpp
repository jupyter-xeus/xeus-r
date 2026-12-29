// The kernel with R on the kernel thread, as on WebAssembly: R's REPL
// steps one console line at a time until each request completes (#248).
//
// The interpreter is driven directly through xeus's request API, and the
// messages it publishes are recorded.

#include "test_utils.hpp"

#include "xeus/xcomm.hpp"
#include "xeus/xinterpreter.hpp"
#include "xeus/xrequest_context.hpp"

#include "xeus-r/xinterpreter.hpp"
#include "xeus-r/xsession.hpp"

#include <nlohmann/json.hpp>

#include <Rinternals.h>
#include <R_ext/Callbacks.h>

#ifndef _WIN32
#define R_INTERFACE_PTRS
#include <Rinterface.h>
#endif

#include <cstdlib>
#include <memory>
#include <string>
#include <vector>

namespace nl = nlohmann;

namespace {

using xeus_r::test::check;

struct message
{
    std::string type;
    nl::json content;
};

struct kernel
{
    xeus_r::session session;

    // A kernel gives the interpreter its comm manager before configuring
    // it: the runtime registers comm targets at startup.
    xeus::xcomm_manager comm_manager;

    std::unique_ptr<xeus_r::interpreter> interpreter;
    std::vector<message> published;

    kernel()
    {
        session.bind_kernel_thread();

        // Ignored on WebAssembly, where the interpreter sets R's flags.
        char arg0[] = "test_kernel_shared_thread";
        char arg1[] = "--no-save";
        char arg2[] = "--no-restore";
        char arg3[] = "--silent";
        char* argv[] = {arg0, arg1, arg2, arg3, nullptr};

        interpreter = std::make_unique<xeus_r::interpreter>(
            4, argv, session
        );

        interpreter->register_publisher(
            [this](
                xeus::xrequest_context,
                const std::string& type,
                nl::json,
                nl::json content,
                xeus::buffer_sequence
            ) {
                published.push_back({type, std::move(content)});
            }
        );

        interpreter->register_comm_manager(&comm_manager);
        interpreter->configure();
    }

    // Returns the reply. Messages published for the request are in
    // `published`, including deferred ones, such as streams.
    nl::json execute(
        const std::string& code,
        bool silent = false,
        nl::json user_expressions = nl::json::object()
    )
    {
        published.clear();

        nl::json reply;
        int replies = 0;

        xeus::execute_request_config config;
        config.silent = silent;
        config.store_history = !silent;
        config.allow_stdin = false;

        interpreter->execute_request(
            xeus::xrequest_context{},
            [&](nl::json content) {
                reply = std::move(content);
                ++replies;
            },
            code,
            config,
            std::move(user_expressions)
        );

        // What the WebAssembly kernel does after each message.
        session.drain_kernel();

        check(replies == 1, "Expected exactly one reply");

        return reply;
    }

    std::vector<const message*> of_type(const std::string& type) const
    {
        std::vector<const message*> out;

        for (const auto& m : published)
        {
            if (m.type == type)
            {
                out.push_back(&m);
            }
        }

        return out;
    }

    std::string stream(const std::string& name) const
    {
        std::string text;

        for (const auto* m : of_type("stream"))
        {
            if (m->content["name"] == name)
            {
                text += m->content["text"].get<std::string>();
            }
        }

        return text;
    }

    std::string result_text() const
    {
        const auto results = of_type("execute_result");

        check(results.size() == 1, "Expected one execute_result");

        return results.front()->content["data"]["text/plain"];
    }
};

bool contains(const std::string& text, const std::string& part)
{
    return text.find(part) != std::string::npos;
}

void check_equal(
    const std::string& actual,
    const std::string& expected,
    const char* what
)
{
    if (actual != expected)
    {
        throw std::runtime_error(
            std::string(what) + ": expected " +
            nl::json(expected).dump() + ", got " + nl::json(actual).dump()
        );
    }
}

void check_ok(const nl::json& reply)
{
    check(reply["status"] == "ok", "Expected an ok reply");
}

void check_error(const nl::json& reply, const std::string& evalue)
{
    check(reply["status"] == "error", "Expected an error reply");
    check(
        contains(reply["evalue"].get<std::string>(), evalue),
        "Unexpected error value"
    );
}

void test_result(kernel& k)
{
    check_ok(k.execute("x <- 6L * 7L\nx"));
    check(contains(k.result_text(), "[1] 42"), "Unexpected result");
}

void test_native_repl(kernel& k)
{
    // The native REPL attaches its delivery state to the runtime; the
    // legacy backend does not.
    check_ok(k.execute("is.environment(.xr.runtime$the$repl)"));
    check(contains(k.result_text(), "TRUE"), "Native REPL not in use");
}

void test_stdout(kernel& k)
{
    check_ok(k.execute("cat('hello\\n')"));
    check_equal(k.stream("stdout"), "hello\n", "stdout");
    check(k.of_type("execute_result").empty(), "Unexpected result");
}

void test_error_recovery(kernel& k)
{
    const auto reply = k.execute("y <- 1L\nstop('boom')\ny <- 2L");

    check_error(reply, "boom");
    check(k.of_type("error").size() == 1, "Expected one error message");

    // The rest of the cell is not evaluated, and the kernel recovers.
    check_ok(k.execute("y"));
    check(contains(k.result_text(), "[1] 1"), "Cell continued after error");
}

void test_repeated_errors(kernel& k)
{
    for (int i = 0; i < 10; ++i)
    {
        check_error(k.execute("stop('again')"), "again");
    }

    check_ok(k.execute("x"));
    check(contains(k.result_text(), "[1] 42"), "State lost after errors");
}

// Code R cannot parse, wrong or incomplete, silent or not, ends its cell
// with an error of class xeusr_parse_error, which global calling handlers
// see, as in R's console, and without a traceback: it never ran.
void test_parse_error(kernel& k)
{
    check_ok(k.execute(
        "xeusr_seen <- character()\n"
        "globalCallingHandlers(error = function(cnd) {\n"
        "  xeusr_seen <<- c(xeusr_seen, class(cnd)[[1L]])\n"
        "})"
    ));

    for (const char* code : {"1 +* 2", "1 +"})
    {
        const auto reply = k.execute(code);

        check_error(reply, "unexpected");
        check(
            reply["ename"] == "xeusr_parse_error",
            "Expected an error of class xeusr_parse_error"
        );
    }

    const auto silent = k.execute("f(", true);
    check(silent["status"] == "error", "Expected an error reply");

    check_ok(k.execute(
        "stopifnot(\n"
        "  identical(xeusr_seen, rep(\"xeusr_parse_error\", 3L)),\n"
        "  is.null(.Traceback)\n"
        ")"
    ));
    check_ok(k.execute(
        "invisible(globalCallingHandlers(NULL))\nrm(xeusr_seen)"
    ));

    check_ok(k.execute("x"));
}

void test_deferred_warning(kernel& k)
{
    check_ok(k.execute("f <- function() { warning('careful'); 1 }\nf()"));
    check(contains(k.stream("stderr"), "careful"), "Warning not shown");
}

void test_message(kernel& k)
{
    check_ok(k.execute("message('note')"));
    check_equal(k.stream("stderr"), "note\n", "stderr");
}

void test_several_values(kernel& k)
{
    check_ok(k.execute("1L\n2L"));

    // Earlier visible values are printed by R, the last one is the result.
    check(contains(k.stream("stdout"), "[1] 1"), "First value not printed");
    check(contains(k.result_text(), "[1] 2"), "Unexpected result");
}

void test_silent(kernel& k)
{
    check_ok(k.execute("z <- 3L\nz\ncat('quiet')", true));
    check(k.published.empty(), "Silent request published messages");

    check_ok(k.execute("z"));
    check(contains(k.result_text(), "[1] 3"), "Silent request not run");
}

#ifndef _WIN32
void test_unexpected_eof(kernel& k)
{
    // Let R evaluate the first console line, then return EOF while
    // the request still owns the cell.
    struct console_input
    {
        static int first_line(
            const char* prompt, unsigned char* buffer, int length, int history
        )
        {
            ptr_R_ReadConsole = eof;
            return original()(prompt, buffer, length, history);
        }

        static int eof(const char*, unsigned char*, int, int)
        {
            ptr_R_ReadConsole = original();
            return 0;
        }

        static decltype(ptr_R_ReadConsole)& original()
        {
            static decltype(ptr_R_ReadConsole) reader = ptr_R_ReadConsole;
            return reader;
        }
    };

    auto reader = console_input::original();
    ptr_R_ReadConsole = console_input::first_line;
    const auto reply = k.execute("eof_value <- 42L\nstop('should not run')");
    ptr_R_ReadConsole = reader;

    check_error(reply, "Unexpected end of R console input");
    check(k.of_type("error").size() == 1, "Expected one error message");
    check_ok(k.execute("eof_value"));
    check(contains(k.result_text(), "[1] 42"), "Could not execute after EOF");
}
#endif

void test_last_value(kernel& k)
{
    check_ok(k.execute("21L * 2L"));
    check_ok(k.execute("identical(.Last.value, 42L)"));
    check(contains(k.result_text(), "TRUE"), ".Last.value not set");
}

// What a package's C task callback received.
struct
{
    bool is_call = false;
    bool visible = false;
    int calls = 0;
} native_callback;

Rboolean record_native_callback(
    SEXP expression,
    SEXP,
    Rboolean,
    Rboolean visible,
    void* data
)
{
    native_callback.is_call = TYPEOF(expression) == LANGSXP &&
        CAR(expression) == Rf_install("+");
    native_callback.visible = visible == TRUE;
    ++native_callback.calls;

    // Its own data, and its removal by R.
    return data == &native_callback && native_callback.calls < 2
        ? TRUE
        : FALSE;
}

void finalize_native_callback(void* data)
{
    check(data == &native_callback, "Finalizer called with other data");
    native_callback.calls = -1;
}

// C callbacks receive the expression of the cell too (#305).
void test_native_task_callback(kernel& k)
{
    Rf_addTaskCallback(
        record_native_callback,
        &native_callback,
        finalize_native_callback,
        "native",
        nullptr
    );

    check_ok(k.execute("1L + 2L"));
    check(native_callback.calls == 1, "C callback not called once");
    check(native_callback.is_call, "Expected the expression of the cell");
    check(native_callback.visible, "Expected a visible value");

    check_ok(k.execute("invisible(3L)"));
    check(native_callback.calls == -1, "C callback not finalized");
}

// The delivery of a value whose print() method fails leaves no value
// behind (#356).
void test_failed_delivery(kernel& k)
{
    check_ok(k.execute(
        "print.xeusr_unprintable <- function(x, ...) stop('XEUSR_PRINT')"
    ));

    const auto reply = k.execute(
        "structure(1, class = 'xeusr_unprintable')\n"
        "2"
    );
    check(reply["status"] == "error", "Expected an error reply");

    check_ok(k.execute("stopifnot(is.null(.xr.runtime$the$repl$value))"));
    check_ok(k.execute("rm(print.xeusr_unprintable)"));
}

// When R shares the kernel's thread, q() can't end the process: it completes
// its cell, and the next ones say that the session has ended (#412).
void test_quit(kernel& k)
{
    check_ok(k.execute("q()\n1"));
    check(k.of_type("execute_result").empty(), "Code run after q()");

    for (int i = 0; i < 2; ++i)
    {
        const auto reply = k.execute("1");
        check(reply["status"] == "error", "Expected an error reply");
        check(
            reply["ename"] == "xeusr_session_ended",
            "Expected the session to have ended"
        );
    }
}

// Evaluates user expressions after a cell that publishes nothing, and
// returns their results: they publish nothing either.
nl::json user_expressions(kernel& k, nl::json expressions)
{
    const auto reply = k.execute(
        "invisible(NULL)", false, std::move(expressions)
    );
    check_ok(reply);

    for (const char* type : {"stream", "display_data", "error"})
    {
        check(
            k.of_type(type).empty(),
            "User expressions published messages"
        );
    }

    return reply["user_expressions"];
}

void check_value(const nl::json& result, const std::string& text)
{
    check(result["status"] == "ok", "Expected a value");
    check_equal(result["data"]["text/plain"], text, "text/plain");
}

// Output is not published even when an expression removes the sinks it
// runs with, and the console works again in the next cell.
void test_user_expressions_sinks(kernel& k)
{
    const auto results = user_expressions(k, {{
        "value",
        "sink()\n"
        "cat('XEUSR_OUT')\n"
        "sink(type = 'message')\n"
        "cat('XEUSR_ERR', file = stderr())\n"
        "42L"
    }});
    check_value(results["value"], "[1] 42");

    check_ok(k.execute("cat('out')\nmessage('err')"));
    check_equal(k.stream("stdout"), "out", "stdout");
    check_equal(k.stream("stderr"), "err\n", "stderr");
}

// A device warns when it opens after these options: the warning must not
// be deferred to the next cell.
void test_user_expressions_warnings(kernel& k)
{
    const auto results = user_expressions(k, {
        {"a", "pdf.options(version = '1.1'); 1L"},
        {"b", "pdf.options(version = '1.4'); 2L"}
    });
    check_value(results["a"], "[1] 1");
    check_value(results["b"], "[1] 2");

    check_ok(k.execute("invisible(NULL)"));
    check_equal(k.stream("stderr"), "", "stderr");
}

// R's strings can't hold a NUL: only that expression fails.
void test_user_expressions_nul(kernel& k)
{
    const auto results = user_expressions(k, {
        {"first", "1L"},
        {"nul", std::string("2L\0+ 3L", 7)},
        {"third", "3L"}
    });
    check_value(results["first"], "[1] 1");
    check_value(results["third"], "[1] 3");
    check(results["nul"]["status"] == "error", "Expected an error");
    check(
        contains(results["nul"]["evalue"].get<std::string>(), "NUL"),
        "Unexpected error value"
    );
}

// An error's message can have bytes that are not UTF-8: the reply can still
// be sent, which serializes it, and the other expressions have their value.
void test_user_expressions_invalid_utf8(kernel& k)
{
    const auto results = user_expressions(k, {
        {"error", "stop(errorCondition(rawToChar(as.raw(255))))"},
        {"value", "42L"}
    });
    results.dump();

    check(results["error"]["status"] == "error", "Expected an error");
    check_value(results["value"], "[1] 42");
}

#ifdef __EMSCRIPTEN__
// download.file(), url() and file() call this routine on WebAssembly
// (#147). It is registered only when the toolchain's macro is tested.
void test_download_routine(kernel& k)
{
    check_ok(k.execute(
        "is.loaded('xeus_download_file', PACKAGE = '(embedding)', type = 'Call')"
    ));
    check(
        contains(k.result_text(), "TRUE"),
        "xeus_download_file is not registered"
    );
}
#endif

}

int main()
{
    int status = 0;

    try
    {
        kernel k;

        xeus_r::test::run_test("test_result", [&] { test_result(k); });
        xeus_r::test::run_test("test_native_repl", [&] { test_native_repl(k); });
        xeus_r::test::run_test("test_stdout", [&] { test_stdout(k); });
        xeus_r::test::run_test("test_error_recovery", [&] { test_error_recovery(k); });
        xeus_r::test::run_test("test_repeated_errors", [&] { test_repeated_errors(k); });
        xeus_r::test::run_test("test_parse_error", [&] { test_parse_error(k); });
        xeus_r::test::run_test("test_deferred_warning", [&] { test_deferred_warning(k); });
        xeus_r::test::run_test("test_message", [&] { test_message(k); });
        xeus_r::test::run_test("test_several_values", [&] { test_several_values(k); });
        xeus_r::test::run_test("test_silent", [&] { test_silent(k); });
        xeus_r::test::run_test("test_last_value", [&] { test_last_value(k); });
        xeus_r::test::run_test("test_native_task_callback", [&] { test_native_task_callback(k); });
        xeus_r::test::run_test("test_failed_delivery", [&] { test_failed_delivery(k); });
        xeus_r::test::run_test("test_user_expressions_sinks", [&] { test_user_expressions_sinks(k); });
        xeus_r::test::run_test("test_user_expressions_warnings", [&] { test_user_expressions_warnings(k); });
        xeus_r::test::run_test("test_user_expressions_nul", [&] { test_user_expressions_nul(k); });
        xeus_r::test::run_test("test_user_expressions_invalid_utf8", [&] { test_user_expressions_invalid_utf8(k); });
#ifdef __EMSCRIPTEN__
        xeus_r::test::run_test("test_download_routine", [&] { test_download_routine(k); });
#endif
#ifndef _WIN32
        xeus_r::test::run_test("test_unexpected_eof", [&] { test_unexpected_eof(k); });
#endif
        // Last: nothing runs after it.
        xeus_r::test::run_test("test_quit", [&] { test_quit(k); });
    }
    catch (const std::exception& e)
    {
        std::cout << "failed: " << e.what() << std::endl;
        status = 1;
    }

    // R's session is not ended: the interpreter does not own it here.
    std::exit(status);
}
