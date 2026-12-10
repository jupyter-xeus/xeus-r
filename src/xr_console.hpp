#ifndef XEUS_R_CONSOLE_HPP
#define XEUS_R_CONSOLE_HPP

namespace xeus_r::r::console
{
    // Signature of R's ReadConsole callback.
    using read_function = int (*)(
        const char* prompt,
        unsigned char* buffer,
        int length,
        int add_to_history
    );

    // The ReadConsole callback that R calls.
    //
    // R takes its console callbacks once: through ptr_R_ReadConsole on
    // Unix, and through the Rstart structure at startup on Windows. R
    // always calls this function, which forwards to the current reader,
    // so that the reader can change after startup on every platform.
    //
    // Accessed from the R thread only.
    int read(
        const char* prompt,
        unsigned char* buffer,
        int length,
        int add_to_history
    ) noexcept;

    // Makes `reader` the current reader and returns the previous one.
    read_function set_reader(read_function reader) noexcept;
}

#endif
