/***************************************************************************
* Copyright (c) 2023, QuantStack
*
* Distributed under the terms of the GNU General Public License v3.
*
* The full license is in the file LICENSE, distributed with this software.
****************************************************************************/

// R's headers declare the Windows-specific members of Rstart (console
// callbacks, R_HOME, character mode) only when Win32 is defined, as it
// is when R itself is built. Define it before any R header is included.
#if defined(_WIN32) && !defined(Win32)
#define Win32
#endif

#include <string>
#include <vector>
#include <iostream>

#include "nlohmann/json.hpp"

#include "xeus/xinput.hpp"
#include "xeus/xinterpreter.hpp"
#include "xeus/xhelper.hpp"

#include "xeus-r/xinterpreter.hpp"

#define R_NO_REMAP
#define STRICT_R_HEADERS
#define R_INTERFACE_PTRS

#include <cpp11.hpp>
#include <cpp11/function.hpp>

#include "R.h"
#include "Rinternals.h"
#include "Rembedded.h"
#include "R_ext/Parse.h"
#include "R_ext/Rdynload.h"
#include "Rversion.h"

#ifndef _WIN32
#include "Rinterface.h"
#endif
#ifndef __EMSCRIPTEN__
#include "R_ext/RStartup.h"
#endif

#include "rtools.hpp"
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <stdexcept>
#include <utility>

#include "xr_safe.hpp"
#include "xr_mainloop.hpp"
#include "xr_console.hpp"
#include "xr_windows.hpp"
#include "xr_task_callbacks.hpp"
#include "xr_process_output.hpp"
#ifdef __EMSCRIPTEN__
#include "xr_timezone_wasm.hpp"
#endif

namespace xeus_r {

template <class F>
auto interpreter::invoke_r(F&& f) -> std::invoke_result_t<F>
{
    return m_session.invoke(
        [&f]() {
            return r::safe_execute(std::forward<F>(f));
        }
    );
}

namespace {

struct silent_execution_scope
{
    bool& silent;
    bool previous;

    ~silent_execution_scope()
    {
        silent = previous;
    }
};

// The message of the exception being handled, for an error reply.
std::string current_exception_message()
{
    try {
        throw;
    } catch (const std::exception& e) {
        return e.what();
    } catch (...) {
        return "Unknown C++ exception";
    }
}

void report_console_error(
    const char* callback,
    const char* message
    ) noexcept
{
    std::fprintf(
        stderr,
        "xeus-r: %s: %s\n",
        callback,
        message
    );

}
}

static interpreter* p_interpreter = nullptr;

interpreter* get_interpreter() {
    return p_interpreter;
}

void WriteConsoleEx(
    const char* buf,
    int buflen,
    int otype
) noexcept
{
    if (buf == nullptr || buflen <= 0 || r::console_detached()) {
        return;
    }

    try {
        if (p_interpreter != nullptr) {
            p_interpreter->write_console(
                std::string(buf, buflen),
                otype
            );

            return;
        }

    } catch (const std::exception& e) {
        report_console_error(
            "WriteConsoleEx",
            e.what()
        );

    } catch (...) {
        report_console_error(
            "WriteConsoleEx",
            "Unknown C++ exception"
        );
    }

    std::fwrite(
        buf,
        1,
        static_cast<std::size_t>(buflen),
        stderr
    );

    std::fflush(stderr);
}

void capture_WriteConsoleEx(
    const char* buf,
    int buflen,
    int otype
) noexcept
{
    if (
        otype == 1 ||
        buf == nullptr ||
        buflen <= 0 ||
        p_interpreter == nullptr
    ) {
        return;
    }

    try {
        p_interpreter->capture_stream.write(
            buf,
            static_cast<std::streamsize>(buflen)
        );

    } catch (const std::exception& e) {
        report_console_error(
            "capture_WriteConsoleEx",
            e.what()
        );

    } catch (...) {
        report_console_error(
            "capture_WriteConsoleEx",
            "Unknown C++ exception"
        );
    }
}

int ReadConsole(
    const char* prompt,
    unsigned char* buffer,
    int length,
    int /*addtohistory*/
) noexcept
{
    if (buffer == nullptr || length <= 0) {
        return 0;
    }

    buffer[0] = '\0';

    if (length < 2 || p_interpreter == nullptr) {
        return 0;
    }

    try {
        std::string response =
            p_interpreter->read_console(
                prompt == nullptr ? "" : prompt
            );

        std::size_t size = std::min(
            response.size(),
            static_cast<std::size_t>(length - 2)
        );

        std::copy_n(
            response.data(),
            size,
            buffer
        );

        buffer[size] = '\n';
        buffer[size + 1] = '\0';

        return 1;

    } catch (const std::exception& e) {
        report_console_error(
            "ReadConsole",
            e.what()
        );

    } catch (...) {
        report_console_error(
            "ReadConsole",
            "Unknown C++ exception"
        );
    }

    buffer[0] = '\0';

    return 0;
}

#ifdef _WIN32
namespace {

void show_message(const char* message) noexcept
{
    if (message == nullptr) {
        return;
    }

    std::string text(message);
    text += "\n";

    WriteConsoleEx(text.data(), static_cast<int>(text.size()), 1);
}

int yes_no_cancel(const char* /*question*/) noexcept
{
    // A kernel cannot answer an interactive question. R asks one
    // mainly at exit when the save action is "ask": answer no.
    return -1;
}

void busy(int /*which*/) noexcept
{
}

void process_events() noexcept
{
}

void request_user_break() noexcept
{
    // R_ProcessEvents() dispatches the window message on R's thread
    // before checking UserBreak.
    UserBreak = 1;
}

// Starts R as Rf_initEmbeddedR() does on Windows
// (src/gnuwin32/embeddedR.c), with xeus-r's console callbacks.
//
// On Windows, R takes its console callbacks through the Rstart
// structure at startup only, and keeps them private: unlike on Unix,
// they cannot be replaced after Rf_initEmbeddedR().
void init_embedded_r(int argc, char* argv[])
{
    structRstart parameters;
    Rstart rp = &parameters;

    R_setStartTime();
    R_DefParamsEx(rp, RSTART_VERSION);

    char* r_home = get_R_HOME();
    if (r_home == nullptr) {
        throw std::runtime_error(
            "R_HOME must be set in the environment or Registry"
        );
    }
    char* r_user = getRUser();

    rp->rhome = r_home;
    rp->home = r_user;
    rp->CharacterMode = LinkDLL;
    rp->EmitEmbeddedUTF8 = FALSE;

    rp->ReadConsole = r::console::read;
    rp->WriteConsole = nullptr;
    rp->WriteConsoleEx = WriteConsoleEx;
    rp->CallBack = process_events;
    rp->ShowMessage = show_message;
    rp->YesNoCancel = yes_no_cancel;
    rp->Busy = busy;

    rp->R_Quiet = TRUE;
    rp->R_Interactive = TRUE;
    rp->RestoreAction = SA_RESTORE;
    rp->SaveAction = SA_NOSAVE;

    R_SetParams(rp);
    freeRUser(r_user);
    free_R_HOME(r_home);

    R_set_command_line_arguments(argc, argv);

    // Unlike Rf_initEmbeddedR(), this cannot disable loading the
    // Rconsole file: R_LoadRconsole is not exported by R.dll. Its
    // settings only affect the R GUI console.
    windows::init_graphapp();
    readconsolecfg();

    setup_Rmainloop();
}

}
#endif

interpreter::interpreter(int argc, char* argv[], session& session)
    : m_session(session)
{
    // cli shows the terminal cursor after every top-level expression when
    // stdout is a terminal, as it is under Emscripten: R's REPL runs that
    // task callback after each expression, and the escape sequence would
    // end every cell's output. A notebook has no cursor. cli reads this
    // variable when it is loaded: set it before R starts, unless the user
    // did.
    if (std::getenv("R_CLI_HIDE_CURSOR") == nullptr)
    {
#ifdef _WIN32
        _putenv_s("R_CLI_HIDE_CURSOR", "false");
#else
        setenv("R_CLI_HIDE_CURSOR", "false", 0);
#endif
    }

    // Before the user's profile, which may register task callbacks.
    r::task_callbacks::attach();

    // When building with Emscripten, pass --no-readline to disable
    // readline support, as r-base is not compiled with readline
    // and will not read input from the command line.
    // The remaining flags are --vanilla without --no-site-file and
    // --no-init-file, so that Rprofile.site and .Rprofile are still read.
#ifdef __EMSCRIPTEN__
    set_browser_timezone();

    const char* argvNew[] = {"--no-readline", "--no-save", "--no-restore", "--no-environ"};
    Rf_initEmbeddedR(sizeof(argvNew) / sizeof(argvNew[0]), const_cast<char**>(argvNew));
#elif defined(_WIN32)
    init_embedded_r(argc, argv);
    windows::start_interrupt_watcher(request_user_break);
#else
    // xr's -f selects a Jupyter connection file, not an R script.
    char program[] = "xr";
    char quiet[] = "--quiet";
    char no_save[] = "--no-save";
    char no_restore[] = "--no-restore";
    char no_readline[] = "--no-readline";
    char interactive[] = "--interactive";
    char* r_argv[] = {
        program, quiet, no_save, no_restore, no_readline, interactive, nullptr
    };
    Rf_initEmbeddedR(sizeof(r_argv) / sizeof(r_argv[0]) - 1, r_argv);
    R_set_command_line_arguments(argc, argv);
#endif

    register_r_routines();

#ifndef _WIN32
    R_Outputfile = NULL;
    R_Consolefile = NULL;

    ptr_R_WriteConsole = nullptr;
    ptr_R_WriteConsoleEx = WriteConsoleEx;
    ptr_R_ReadConsole = r::console::read;
#endif

    r::console::set_reader(ReadConsole);

    // WebAssembly shares the kernel thread and drives the REPL in steps.
    // The native executable starts R's REPL on this thread separately.
    if (session.is_kernel_thread())
    {
        r::start_stepping_repl(session);
    }

    xeus::register_interpreter(this);
    p_interpreter = this;
}

interpreter::~interpreter()
{
    if (p_interpreter == this) {
        p_interpreter = nullptr;
    }
}

namespace {

// Console output queued for one stream message. Written on the R
// thread until the kernel thread takes it.
struct stream_batch
{
    int otype;
    std::uint64_t posted = 0;
    std::chrono::steady_clock::time_point created;

    std::mutex mutex;
    std::string text;
    bool taken = false;
};

// A batch collects writes for at most this long before it is published.
constexpr auto stream_batch_window = std::chrono::milliseconds(10);

// Larger output starts a new message.
constexpr std::size_t stream_batch_limit = 64 * 1024;

// The last batch posted. R thread only.
std::shared_ptr<stream_batch> last_stream_batch;

}

// Each console write would otherwise become its own stream message:
// print(1) writes "[1]", " 1" and "\n" separately, and printing in a
// tight loop floods the frontend (#133).
//
// A write is appended to the last batch posted if it is for the same
// stream, nothing else was queued for the kernel thread since (so
// output order is preserved), the request it was posted for is still
// running, and the kernel thread has not taken it yet. The kernel
// thread publishes a batch once it is about stream_batch_window old,
// or as soon as another task is queued behind it, the request ends, or
// R starts a new batch because this one reached stream_batch_limit.
// It waits on the session's condition variable, so a task queued
// behind the batch, such as a synchronous call back into the kernel,
// is not delayed. When R and the kernel share a thread (WebAssembly),
// each write is published at once.
void interpreter::write_console(
    std::string output,
    int otype
)
{
    // Also when this only adds to a batch.
    process_output::flush();

    if (auto batch = last_stream_batch;
        batch &&
        batch->otype == otype &&
        m_session.kernel_task_is_last(batch->posted))
    {
        std::lock_guard<std::mutex> lock(batch->mutex);

        if (!batch->taken &&
            batch->text.size() + output.size() <= stream_batch_limit)
        {
            batch->text += output;
            return;
        }
    }

    auto batch = std::make_shared<stream_batch>();
    batch->otype = otype;
    batch->created = std::chrono::steady_clock::now();
    batch->text = std::move(output);

    const bool shared_thread = m_session.is_kernel_thread();

    // Set before posting: the kernel thread compares it with the
    // session's count to know whether a task is queued behind it.
    batch->posted = m_session.kernel_tasks_posted() + 1;

    m_session.post_kernel([this, batch, shared_thread]() {
        // Output of silent requests is not published: no need to wait.
        if (!shared_thread && !is_silent_execution())
        {
            m_session.wait_while_kernel_task_is_last(
                batch->posted,
                batch->created + stream_batch_window
            );
        }

        std::string text;

        {
            std::lock_guard<std::mutex> lock(batch->mutex);
            batch->taken = true;
            text = std::move(batch->text);
        }

        if (is_silent_execution()) {
            return;
        }

        publish_stream(
            batch->otype == 1 ? "stderr" : "stdout",
            text
        );
    });

    if (shared_thread)
    {
        // Published at once: never append to it.
        batch->taken = true;
    }

    last_stream_batch = std::move(batch);
}

void interpreter::capture_process_output()
{
    m_session.set_output_flush(process_output::flush);

    // Until the process ends, which is after the interpreter does. The tasks
    // only run while the kernel handles a request.
    process_output::capture([this, &session = m_session](
        const std::string& text,
        int otype
    ) {
        try {
            // Any byte can come here, and a message can only have UTF-8.
            auto valid = nl::json::parse(nl::json(text).dump(
                -1, ' ', false, nl::json::error_handler_t::replace
            )).get<std::string>();

            return session.try_post_kernel(
                [this, otype, valid = std::move(valid)]() {
                    if (!is_silent_execution()) {
                        publish_stream(
                            otype == 1 ? "stderr" : "stdout",
                            valid
                        );
                    }
                }
            );
        } catch (...) {
            return false;
        }
    });
}

std::string interpreter::read_console(
    const std::string& prompt
)
{
    return m_session.invoke_kernel([prompt]() {
        return xeus::blocking_input_request(
            prompt,
            false
        );
    });
}

void interpreter::shutdown_r()
{
    m_session.invoke([this]() {
        if (m_r_shutdown) {
            return;
        }

        m_r_shutdown = true;

#ifdef _WIN32
        windows::stop_interrupt_watcher();
#endif

        Rf_endEmbeddedR(0);
    });
}
void interpreter::execute_request_impl(
    send_reply_callback cb,
    int execution_count,
    const std::string& code,
    xeus::execute_request_config config,
    nl::json user_expressions
)
{
    const silent_execution_scope silent_scope{
        m_silent_execution,
        std::exchange(m_silent_execution, config.silent)
    };

    // xeus publishes the idle status when the reply is sent, and only
    // logs an exception that escapes this function: the request would
    // then get no reply and the kernel would stay busy. Every request
    // therefore gets exactly one reply, an error reply if anything
    // fails before the reply is sent.
    bool replied = false;

    auto reply = [&](nl::json content) {
        replied = true;
        cb(std::move(content));
    };

    auto execute = [&]() {
        auto outcome = r::execute_native(
            m_session,
            code,
            execution_count,
            config.silent,
            config.allow_stdin
        );

        if (outcome.error)
        {
            const auto& error = *outcome.error;

            if (!config.silent) {
                // The error's structure, for frontend extensions, before
                // the error (src/r/error_data.R).
                if (error.data) {
                    display_data(
                        nl::json::parse(error.data->data),
                        nl::json::parse(error.data->metadata),
                        nl::json::object()
                    );
                }

                publish_execution_error(
                    error.name,
                    error.message,
                    error.traceback
                );
            }

            reply(xeus::create_error_reply(
                error.name,
                error.message,
                error.traceback
            ));

            return;
        }

        if (outcome.result && !config.silent)
        {
            publish_execution_result(
                execution_count,
                nl::json::parse(outcome.result->data),
                nl::json::parse(outcome.result->metadata)
            );
        }

        if (outcome.quit)
        {
            m_session.request_end();

            // Frontends that know this payload, such as jupyter_console,
            // end too, instead of restarting the kernel.
            reply(xeus::create_successful_reply(
                nl::json::array({
                    {{"source", "ask_exit"}, {"keepkernel", false}}
                }),
                nl::json::object()
            ));

            return;
        }

        reply(xeus::create_successful_reply(
            nl::json::array(),
            evaluate_user_expressions(user_expressions)
        ));
    };

    try {
        execute();
    } catch (...) {
        if (replied) {
            throw;
        }

        const std::string message = current_exception_message();

        if (!config.silent) {
            try {
                publish_execution_error(
                    "REvaluationError",
                    message,
                    nl::json::array()
                );
            } catch (...) {
                // Still reply: the reply ends the request.
            }
        }

        reply(xeus::create_error_reply(
            "REvaluationError",
            message,
            nl::json::array()
        ));
    }
}

// The results of the user_expressions of a request whose code ran without
// error, by name (src/r/user_expressions.R). R returns them in order, and
// the names stay here: any string is a name in JSON. The console is
// detached meanwhile: no input, and no output. An expression that is not a
// string, that no R string can hold, or that R could not evaluate at all,
// gets an error result.
nl::json interpreter::evaluate_user_expressions(const nl::json& expressions)
{
    nl::json results = nl::json::object();

    if (!expressions.is_object() || expressions.empty()) {
        return results;
    }

    // A message can have bytes that are not UTF-8, which would keep the
    // whole reply from being sent: they are replaced.
    auto error_result = [](const std::string& text) {
        const auto message = nl::json::parse(nl::json(text).dump(
            -1, ' ', false, nl::json::error_handler_t::replace
        ));

        return nl::json{
            {"status", "error"},
            {"ename", "REvaluationError"},
            {"evalue", message},
            {"traceback", nl::json::array({message})}
        };
    };

    std::vector<std::string> names;
    std::vector<std::string> codes;

    for (const auto& item : expressions.items()) {
        if (!item.value().is_string()) {
            results[item.key()] = error_result(
                "A user expression must be a string."
            );
            continue;
        }

        auto code = item.value().get<std::string>();

        // R's strings cannot hold one: building the vector of codes would
        // fail, and every expression with it.
        if (code.find('\0') != std::string::npos) {
            results[item.key()] = error_result(
                "A user expression can't contain a NUL character."
            );
            continue;
        }

        names.push_back(item.key());
        codes.push_back(std::move(code));
    }

    if (names.empty()) {
        return results;
    }

    try {
        const auto evaluated = invoke_r([&]() {
            const r::detached_console_scope detached;
            const process_output::detached_scope output_detached;

            cpp11::writable::strings codes_(codes.size());

            for (std::size_t i = 0; i < codes.size(); ++i) {
                codes_[i] = codes[i];
            }

            return cpp11::as_cpp<std::vector<std::string>>(
                r::invoke_runtime_fn("user_expressions", codes_)
            );
        });

        if (evaluated.size() != names.size()) {
            throw std::runtime_error(
                "The user expressions gave an unexpected number of results."
            );
        }

        for (std::size_t i = 0; i < names.size(); ++i) {
            auto result = nl::json::parse(evaluated[i], nullptr, false);

            results[names[i]] = result.is_discarded()
                ? error_result("The expression's result is not valid JSON.")
                : std::move(result);
        }
    } catch (...) {
        const std::string message = current_exception_message();

        for (const auto& name : names) {
            results[name] = error_result(message);
        }
    }

    return results;
}

void interpreter::configure_impl()
{
    invoke_r([]() {
        r::runtime_load();

        // hera, the package of the kernel's extension points, is optional:
        // it is attached if installed (src/r/hera.R).
        r::invoke_runtime_fn("hera_attach");
    });
}

nl::json interpreter::is_complete_request_impl(
    const std::string& code_
)
{
    try {
        return invoke_r([&]() {
            cpp11::strings code(cpp11::as_sexp(code_));

            ParseStatus status;

            cpp11::safe[R_ParseVector](
                code,
                -1,
                &status,
                R_NilValue
            );

            switch (status) {
                case PARSE_INCOMPLETE:
                    return xeus::create_is_complete_reply(
                        "incomplete", ""
                    );

                case PARSE_ERROR:
                    return xeus::create_is_complete_reply(
                        "invalid", ""
                    );

                default:
                    return xeus::create_is_complete_reply(
                        "complete", ""
                    );
            }
        });

    } catch (const r::evaluation_error&) {
        return xeus::create_is_complete_reply(
            "invalid", ""
        );
    }
}

nl::json interpreter::complete_request_impl(
    const std::string& code,
    int cursor_pos
)
{
    try {
        return invoke_r([&]() {
            cpp11::strings code_(cpp11::as_sexp(code));
            cpp11::integers cursor_pos_(cpp11::as_sexp(cursor_pos));

            cpp11::list result(
                r::invoke_runtime_fn(
                    "code_request_complete",
                    code_,
                    cursor_pos_
                )
            );

            cpp11::strings matches(result.at(0));
            cpp11::integers cursor(result.at(1));

            return xeus::create_complete_reply(
                nl::json(matches),
                cursor.at(0),
                cursor.at(1),
                nl::json::parse(cpp11::as_cpp<std::string>(result.at(2)))
            );
        });

    } catch (const std::exception& e) {
        // An R error or a C++ one: the request still gets a reply.
        return xeus::create_error_reply(
            "REvaluationError",
            e.what(),
            {}
        );
    }
}

nl::json interpreter::inspect_request_impl(
    const std::string& code,
    int cursor_pos,
    int detail_level
)
{
    try {
        return invoke_r([&]() {
            cpp11::strings code_(cpp11::as_sexp(code));
            cpp11::integers cursor_pos_(cpp11::as_sexp(cursor_pos));
            cpp11::integers detail_level_(cpp11::as_sexp(detail_level));

            cpp11::list result(
                r::invoke_runtime_fn(
                    "code_request_inspect",
                    code_,
                    cursor_pos_,
                    detail_level_
                )
            );

            bool found = cpp11::as_cpp<bool>(result.at(0));

            if (!found) {
                return xeus::create_inspect_reply(false);
            }

            auto data = nl::json::parse(
                cpp11::as_cpp<std::string>(result.at(1))
            );
            auto metadata = nl::json::parse(
                cpp11::as_cpp<std::string>(result.at(2))
            );

            return xeus::create_inspect_reply(found, data, metadata);
        });

    } catch (const std::exception& e) {
        // An R error or a C++ one: the request still gets a reply.
        return xeus::create_error_reply(
            "REvaluationError",
            e.what(),
            {}
        );
    }
}

nl::json interpreter::shutdown_request_impl(
    bool /*restart*/
)
{
    return xeus::create_shutdown_reply(false);
}
nl::json interpreter::interrupt_request_impl()
{
    return xeus::create_interrupt_reply();
}

nl::json interpreter::kernel_info_request_impl()
{
    const std::string  implementation = "xr";
    const std::string  implementation_version = XEUS_R_VERSION;
    const std::string  language_name = "R";
    const std::string  language_version = std::string(R_MAJOR) + "." + std::string(R_MINOR);
    const std::string  language_mimetype = "text/x-R";
    const std::string  language_file_extension = ".R";
    const std::string  language_pygments_lexer = "r";
    const std::string  language_codemirror_mode = "";
    const std::string  language_nbconvert_exporter = "";
    const std::string  banner = "xr";
    const nl::json     help_links = nl::json::array();

    return xeus::create_info_reply(
        implementation,
        implementation_version,
        language_name,
        language_version,
        language_mimetype,
        language_file_extension,
        language_pygments_lexer,
        language_codemirror_mode,
        language_nbconvert_exporter,
        banner,
        help_links
    );
}

}
