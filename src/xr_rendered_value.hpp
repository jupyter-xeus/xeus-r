#ifndef XEUS_R_RENDERED_VALUE_HPP
#define XEUS_R_RENDERED_VALUE_HPP

#include <string>

namespace xeus_r::r
{
    struct rendered_value
    {
        std::string data;
        std::string metadata;
    };
}

#endif