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
    nl::json execute(const std::string& code, bool silent = false)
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
            nl::json::object()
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
// A task callback that replaces the completion flag of the kernel's REPL
// with a promise that fails (#356): the completion check fails, the
// request ends with an error, and no delivered value is left behind. With
// R 4.6, the kernel refuses the promise without forcing it; before, it
// forces it, and the promise leaves a mark.
void test_completion_flag_replaced(kernel& k)
{
    check_ok(k.execute("xeusr_forced <- FALSE"));

    const auto reply = k.execute(
        "addTaskCallback(function(...) {\n"
        "  delayedAssign(\n"
        "    \"completed\",\n"
        "    {\n"
        "      assign(\"xeusr_forced\", TRUE, envir = globalenv())\n"
        "      stop(\"XEUSR_FLAG\")\n"
        "    },\n"
        "    assign.env = .xr.runtime$the$repl\n"
        "  )\n"
        "  FALSE\n"
        "})"
    );
    check(reply["status"] == "error", "Expected an error reply");

    check_ok(k.execute(
        "stopifnot(\n"
        "  is.null(.xr.runtime$the$repl$value),\n"
        "  identical(xeusr_forced, getRversion() < \"4.6.0\")\n"
        ")"
    ));
    check_ok(k.execute("rm(xeusr_forced)"));
    check_ok(k.execute("x"));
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
        xeus_r::test::run_test("test_completion_flag_replaced", [&] { test_completion_flag_replaced(k); });
#ifdef __EMSCRIPTEN__
        xeus_r::test::run_test("test_download_routine", [&] { test_download_routine(k); });
#endif
#ifndef _WIN32
        xeus_r::test::run_test("test_unexpected_eof", [&] { test_unexpected_eof(k); });
#endif
    }
    catch (const std::exception& e)
    {
        std::cout << "failed: " << e.what() << std::endl;
        status = 1;
    }

    // R's session is not ended: the interpreter does not own it here.
    std::exit(status);
}
