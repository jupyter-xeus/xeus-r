#ifndef XEUS_R_TEST_UTILS_HPP
#define XEUS_R_TEST_UTILS_HPP

#include <iostream>
#include <stdexcept>
#include <utility>

namespace xeus_r::test
{
    inline void check(bool condition, const char* message)
    {
        if (!condition)
        {
            throw std::runtime_error(message);
        }
    }

    template <class F>
    void run_test(const char* name, F&& f)
    {
        std::cout << name << " ... " << std::flush;
        std::forward<F>(f)();
        std::cout << "passed\n";
    }
}

#define RUN_TEST(fn) ::xeus_r::test::run_test(#fn, fn)

#endif
