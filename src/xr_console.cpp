#include "xr_console.hpp"

namespace xeus_r::r::console
{
    namespace
    {
        read_function current_reader = nullptr;
    }

    int read(
        const char* prompt,
        unsigned char* buffer,
        int length,
        int add_to_history
    ) noexcept
    {
        if (current_reader == nullptr)
        {
            if (buffer != nullptr && length > 0)
            {
                buffer[0] = '\0';
            }

            // End of input.
            return 0;
        }

        return current_reader(prompt, buffer, length, add_to_history);
    }

    read_function set_reader(read_function reader) noexcept
    {
        read_function previous = current_reader;
        current_reader = reader;
        return previous;
    }
}
