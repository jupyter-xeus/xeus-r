#ifndef XEUS_R_CONDITIONS_HPP
#define XEUS_R_CONDITIONS_HPP

#include <optional>
#include <string>

#include <cpp11/sexp.hpp>

#include "xr_execution_error.hpp"

namespace xeus_r::r
{
    void conditions_initialize();

    // Signals the kernel's error for console input that the frontend does
    // not allow (allow_stdin is false). Must run in the native REPL
    // context, without C++ objects to destroy on the stack: it
    // performs an R non-local exit, except at a browser() prompt,
    // where it returns. The caller then continues evaluation, as
    // non-interactive R does.
    void conditions_input_unavailable();
    void conditions_reset();

    // Restores R's console presentation of errors, if it was
    // suppressed for an uncaught error. Called whenever the host
    // regains control at a console prompt. Returns true if a
    // suppression was pending.
    bool conditions_presentation_end();

    std::optional<execution_error> conditions_diagnostics(
        const char* fallback_message
    );

    // R's own error for a cell that R's parser rejected, or
    // std::nullopt if R's parse() accepts it.
    std::optional<execution_error> conditions_parse_diagnostics(
        const std::string& code,
        int execution_count
    );

    // The expressions to evaluate in place of a cell that R's parser
    // rejected: they signal its error, of class xeusr_parse_error, as R's
    // console does. std::nullopt if R's parse() accepts the code.
    std::optional<cpp11::sexp> conditions_parse_error_cell(
        const std::string& code,
        int execution_count,
        bool incomplete
    );
}

#endif
