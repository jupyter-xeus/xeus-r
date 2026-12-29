#ifndef XEUS_R_EXECUTION_REQUEST_HPP
#define XEUS_R_EXECUTION_REQUEST_HPP

#include <string>
#include <utility>
#include <optional>

#include "xeus-r/xsession.hpp"
#include "xr_rendered_value.hpp"
#include "xr_execution_error.hpp"

namespace xeus_r::r
{
    enum class execution_status
    {
        completed,
        parse_error,
        incomplete,
        evaluation_error
    };

    struct execution_outcome
    {
        execution_status status;

        std::optional<execution_error> error = std::nullopt;
        std::optional<rendered_value> result = std::nullopt;

        // The code quit R, with q(): the session ends after the reply.
        bool quit = false;
    };

    struct execution_request
    {
        std::string code;
        int execution_count;
        bool silent;
        // Whether the frontend answers input requests (Jupyter's
        // allow_stdin).
        bool allow_stdin;

        session::completion<execution_outcome> completion;

        execution_request(
            std::string code,
            int execution_count,
            bool silent,
            bool allow_stdin,
            session::completion<execution_outcome>&& completion
        )
            : code(std::move(code))
            , execution_count(execution_count)
            , silent(silent)
            , allow_stdin(allow_stdin)
            , completion(std::move(completion))
        {
        }
    };
}

#endif
