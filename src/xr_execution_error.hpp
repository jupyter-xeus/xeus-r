#ifndef XEUS_R_EXECUTION_ERROR_HPP
#define XEUS_R_EXECUTION_ERROR_HPP

#include <string>
#include <vector>

namespace xeus_r::r
{
    struct execution_error
    {
        std::string name;
        std::string message;
        std::vector<std::string> traceback;
    };
}

#endif
