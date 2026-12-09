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
#else
#include "R_ext/RStartup.h"
#endif

#include "rtools.hpp"
#include <algorithm>
#include <cstddef>
#include <cstdio>
#include <stdexcept>
#include <utility>

#include "xr_safe.hpp"
#include "xr_mainloop.hpp"
#include "xr_console.hpp"
#include "xr_windows.hpp"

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

struct execution_result
{
    bool error = false;
    bool has_result = false;

    std::string evalue;
    std::string ename;
    std::vector<std::string> traceback;

    nl::json data;
    nl::json metadata;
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
    if (buf == nullptr || buflen <= 0) {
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
    // When building with Emscripten, pass --no-readline to disable
    // readline support, as r-base is not compiled with readline
    // and will not read input from the command line.
    // The remaining flags are --vanilla without --no-site-file and
    // --no-init-file, so that Rprofile.site and .Rprofile are still read.
#ifdef __EMSCRIPTEN__
    const char* argvNew[] = {"--no-readline", "--no-save", "--no-restore", "--no-environ"};
    Rf_initEmbeddedR(sizeof(argvNew) / sizeof(argvNew[0]), const_cast<char**>(argvNew));
#elif defined(_WIN32)
    init_embedded_r(argc, argv);
    windows::start_interrupt_watcher(request_user_break);
#else
    Rf_initEmbeddedR(argc, argv);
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

    xeus::register_interpreter(this);
    p_interpreter = this;
}

interpreter::~interpreter()
{
    if (p_interpreter == this) {
        p_interpreter = nullptr;
    }
}

void interpreter::write_console(
    std::string output,
    int otype
)
{
    m_session.post_kernel(
        [this, output = std::move(output), otype]() {
            if (is_silent_execution()) {
                return;
            }

            publish_stream(
                otype == 1 ? "stderr" : "stdout",
                output
            );
        }
    );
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
    nl::json /*user_expressions*/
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
        #ifdef XEUS_R_NATIVE_MAINLOOP_AVAILABLE
            if (r::native_mainloop_active())
            {
                auto outcome = r::execute_native(
                    m_session,
                    code,
                    execution_count,
                    config.silent
                );

                if (outcome.status ==
                    r::execution_status::completed)
                {
                    if (outcome.result && !config.silent)
                    {
                        publish_execution_result(
                            execution_count,
                            nl::json::parse(outcome.result->data),
                            nl::json::parse(outcome.result->metadata)
                        );
                    }

                    reply(xeus::create_successful_reply());
                }
                else
                {
                    const auto& error = outcome.error.value();

                    if (!config.silent) {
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
                }

                return;
            }
        #endif

        execution_result result = invoke_r([&]() {
            execution_result result_reply;

            cpp11::strings code_(cpp11::as_sexp(code));
            cpp11::integers execution_counter_(
                cpp11::as_sexp(execution_count)
            );
            cpp11::logicals silent_(
                cpp11::as_sexp(config.silent)
            );

            cpp11::sexp value = r::invoke_hera_fn(
                "execute",
                code_,
                execution_counter_,
                silent_
            );

            if (Rf_inherits(value, "error_reply")) {
                cpp11::list error(value.data());

                result_reply.error = true;

                // hera's error_reply: list(ename, evalue, traceback).
                result_reply.ename =
                    cpp11::as_cpp<std::string>(error["ename"]);

                result_reply.evalue =
                    cpp11::as_cpp<std::string>(error["evalue"]);

                if (error.size() > 2) {
                    result_reply.traceback =
                        cpp11::as_cpp<std::vector<std::string>>(
                            error.at(2)
                        );
                }

            } else if (Rf_inherits(value, "execution_result")) {
                cpp11::list output(value.data());

                result_reply.has_result = true;

                result_reply.data = nl::json::parse(
                    cpp11::as_cpp<std::string>(output.at(0))
                );

                result_reply.metadata = nl::json::parse(
                    cpp11::as_cpp<std::string>(output.at(1))
                );
            }

            return result_reply;
        });

        if (result.error) {
            if (!config.silent) {
                publish_execution_error(
                    result.ename,
                    result.evalue,
                    result.traceback
                );
            }

            reply(xeus::create_error_reply(
                result.ename,
                result.evalue,
                std::move(result.traceback)
            ));

        } else {
            if (result.has_result && !config.silent) {
                publish_execution_result(
                    execution_count,
                    result.data,
                    result.metadata
                );
            }

            reply(xeus::create_successful_reply());
        }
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

void interpreter::configure_impl()
{
    using namespace cpp11::literals;

    invoke_r([]() {
        auto require = cpp11::package("base")["require"];

        cpp11::logicals out(
            require("hera", "quietly"_nm = true)
        );

        if (!cpp11::as_cpp<bool>(out)) {
            throw std::runtime_error(
                "Unable to load the hera package"
            );
        }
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
                r::invoke_hera_fn(
                    "complete",
                    code_,
                    cursor_pos_
                )
            );

            cpp11::strings matches(result.at(0));
            cpp11::integers cursor(result.at(1));

            return xeus::create_complete_reply(
                nl::json(matches),
                cursor.at(0),
                cursor.at(1)
            );
        });

    } catch (const r::evaluation_error& e) {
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
    int /*detail_level*/
)
{
    try {
        return invoke_r([&]() {
            cpp11::strings code_(cpp11::as_sexp(code));
            cpp11::integers cursor_pos_(cpp11::as_sexp(cursor_pos));

            cpp11::list result(
                r::invoke_hera_fn(
                    "inspect",
                    code_,
                    cursor_pos_
                )
            );

            bool found = cpp11::as_cpp<bool>(result.at(0));

            if (!found) {
                return xeus::create_inspect_reply(false);
            }

            auto data = nl::json::parse(
                cpp11::as_cpp<std::string>(result.at(1))
            );

            return xeus::create_inspect_reply(found, data);
        });

    } catch (const r::evaluation_error& e) {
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
