#ifndef XEUS_R_EXECUTION_REQUEST_HPP
#define XEUS_R_EXECUTION_REQUEST_HPP

#include <string>
#include <utility>

#include "xeus-r/xsession.hpp"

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
        std::string message;
    };

    struct execution_request
    {
        std::string code;
        int execution_count;
        bool silent;

        session::completion<execution_outcome> completion;

        execution_request(
            std::string code,
            int execution_count,
            bool silent,
            session::completion<execution_outcome>&& completion
        )
            : code(std::move(code))
            , execution_count(execution_count)
            , silent(silent)
            , completion(std::move(completion))
        {
        }
    };
}

#endif
