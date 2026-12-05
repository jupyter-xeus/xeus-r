/***************************************************************************
* Copyright (c) 2023, QuantStack
*
* Distributed under the terms of the GNU General Public License v3.
*
* The full license is in the file LICENSE, distributed with this software.
****************************************************************************/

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

#include "R.h"
#include "Rinternals.h"
#include "Rembedded.h"
#include "R_ext/Parse.h"
#include "R_ext/Rdynload.h"
#include "Rversion.h"

#ifndef _WIN32
#include "Rinterface.h"
#endif

#include "rtools.hpp"
#include <algorithm>
#include <cstddef>
#include <cstdio>

#include "xr_safe.hpp"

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
#else
    Rf_initEmbeddedR(argc, argv);
#endif

    register_r_routines();

#ifndef _WIN32
    R_Outputfile = NULL;
    R_Consolefile = NULL;

    ptr_R_WriteConsole = nullptr;
    ptr_R_WriteConsoleEx = WriteConsoleEx;
    ptr_R_ReadConsole = ReadConsole;
#endif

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
    if (config.store_history) {
        const_cast<xeus::xhistory_manager&>(
            get_history_manager()
        ).store_inputs(0, execution_count, code);
    }

    execution_result reply;

    try {
        reply = invoke_r([&]() {
            execution_result result_reply;

            SEXP code_ = PROTECT(
                Rf_mkString(code.c_str())
            );

            SEXP execution_counter_ = PROTECT(
                Rf_ScalarInteger(execution_count)
            );

            SEXP silent_ = PROTECT(
                Rf_ScalarLogical(config.silent)
            );

            SEXP result = PROTECT(
                r::invoke_hera_fn(
                    "execute",
                    code_,
                    execution_counter_,
                    silent_
                )
            );

            if (Rf_inherits(result, "error_reply")) {
                result_reply.error = true;

                result_reply.evalue = CHAR(
                    STRING_ELT(VECTOR_ELT(result, 0), 0)
                );

                result_reply.ename = CHAR(
                    STRING_ELT(VECTOR_ELT(result, 1), 0)
                );

                if (XLENGTH(result) > 2) {
                    SEXP traceback_ = VECTOR_ELT(result, 2);
                    auto n = XLENGTH(traceback_);

                    for (decltype(n) i = 0; i < n; ++i) {
                        result_reply.traceback.emplace_back(
                            CHAR(STRING_ELT(traceback_, i))
                        );
                    }
                }

            } else if (
                Rf_inherits(result, "execution_result")
            ) {
                result_reply.has_result = true;

                SEXP data_ = VECTOR_ELT(result, 0);
                SEXP metadata_ = VECTOR_ELT(result, 1);

                result_reply.data = nl::json::parse(
                    CHAR(STRING_ELT(data_, 0))
                );

                result_reply.metadata = nl::json::parse(
                    CHAR(STRING_ELT(metadata_, 0))
                );
            }

            UNPROTECT(4);

            return result_reply;
        });

    } catch (const r::evaluation_error& e) {
        reply.error = true;
        reply.ename = "REvaluationError";
        reply.evalue = e.what();
    }

    if (reply.error) {
        publish_execution_error(
            reply.evalue,
            reply.ename,
            reply.traceback
        );

        cb(xeus::create_error_reply(
            reply.evalue,
            reply.ename,
            std::move(reply.traceback)
        ));

    } else {
        if (reply.has_result) {
            publish_execution_result(
                execution_count,
                reply.data,
                reply.metadata
            );
        }

        cb(xeus::create_successful_reply());
    }
}

void interpreter::configure_impl()
{
    invoke_r([]() {
        SEXP sym_library = Rf_install("require");
        SEXP sym_quietly = Rf_install("quietly");

        SEXP str_hera = PROTECT(
            Rf_mkString("hera")
        );

        SEXP quietly = PROTECT(
            Rf_ScalarLogical(TRUE)
        );

        SEXP call_library_hera = PROTECT(
            r::r_call(
                sym_library,
                str_hera,
                quietly
            )
        );

        SET_TAG(CDDR(call_library_hera), sym_quietly);

        SEXP out = PROTECT(
            Rf_eval(call_library_hera, R_GlobalEnv)
        );

        bool loaded = LOGICAL_ELT(out, 0) == TRUE;

        UNPROTECT(4);

        if (!loaded) {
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
            SEXP code = PROTECT(
                Rf_mkString(code_.c_str())
            );

            ParseStatus status;

            R_ParseVector(
                code,
                -1,
                &status,
                R_NilValue
            );

            UNPROTECT(1);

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

nl::json json_from_character_vector(SEXP x) {
    auto n = XLENGTH(x);
    std::vector<std::string> vec(n);

    for (decltype(n) i = 0; i < n; i++) {
        vec[i] = std::string(CHAR(STRING_ELT(x, i)));
    }
    return nl::json(vec);
}

nl::json interpreter::complete_request_impl(
    const std::string& code,
    int cursor_pos
)
{
    try {
        return invoke_r([&]() {
            SEXP code_ = PROTECT(
                Rf_mkString(code.c_str())
            );

            SEXP cursor_pos_ = PROTECT(
                Rf_ScalarInteger(cursor_pos)
            );

            SEXP result = PROTECT(
                r::invoke_hera_fn(
                    "complete",
                    code_,
                    cursor_pos_
                )
            );

            auto matches = json_from_character_vector(
                VECTOR_ELT(result, 0)
            );

            int cursor_start = INTEGER_ELT(
                VECTOR_ELT(result, 1), 0
            );

            int cursor_end = INTEGER_ELT(
                VECTOR_ELT(result, 1), 1
            );

            auto reply = xeus::create_complete_reply(
                matches,
                cursor_start,
                cursor_end
            );

            UNPROTECT(3);

            return reply;
        });

    } catch (const r::evaluation_error& e) {
        return xeus::create_error_reply(
            e.what(),
            "REvaluationError",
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
            SEXP code_ = PROTECT(
                Rf_mkString(code.c_str())
            );

            SEXP cursor_pos_ = PROTECT(
                Rf_ScalarInteger(cursor_pos)
            );

            SEXP result = PROTECT(
                r::invoke_hera_fn(
                    "inspect",
                    code_,
                    cursor_pos_
                )
            );

            bool found = LOGICAL_ELT(
                VECTOR_ELT(result, 0), 0
            );

            if (!found) {
                UNPROTECT(3);

                return xeus::create_inspect_reply(false);
            }

            auto data = nl::json::parse(
                CHAR(STRING_ELT(VECTOR_ELT(result, 1), 0))
            );

            UNPROTECT(3);

            return xeus::create_inspect_reply(found, data);
        });

    } catch (const r::evaluation_error& e) {
        return xeus::create_error_reply(
            e.what(),
            "REvaluationError",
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
