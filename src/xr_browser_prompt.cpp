#include <cstring>
#include <exception>
#include <iostream>

#include <cpp11.hpp>

#include "rtools.hpp"
#include "xr_browser_prompt.hpp"
#include "xr_safe.hpp"

namespace xeus_r::r
{
    namespace
    {
        void notify(const char* function) noexcept
        {
            try
            {
                safe_execute([&]() {
                    invoke_runtime_fn(function);
                });
            }
            catch (const std::exception& e)
            {
                std::cerr << function << ": " << e.what() << std::endl;
            }
            catch (...)
            {
                std::cerr << function << ": failed" << std::endl;
            }
        }
    }

    bool is_browser_prompt(const char* prompt) noexcept
    {
        constexpr char start[] = "Browse[";

        return prompt != nullptr &&
            std::strncmp(prompt, start, sizeof(start) - 1) == 0;
    }

    bool leaves_browser(const unsigned char* answer) noexcept
    {
        constexpr char space[] = " \t\r\n";

        const char* start = reinterpret_cast<const char*>(answer);
        start += std::strspn(start, space);
        const auto size = std::strcspn(start, space);

        if (start[size + std::strspn(start + size, space)] != '\0')
        {
            return false;
        }

        const auto is = [&](const char* command) {
            return size == std::strlen(command) &&
                std::strncmp(start, command, size) == 0;
        };

        return is("c") || is("cont") || is("Q");
    }

    void browser_prompt_stopped() noexcept
    {
        notify("browser_prompt_stopped");
    }

    void browser_prompt_continued() noexcept
    {
        notify("browser_prompt_continued");
    }
}
