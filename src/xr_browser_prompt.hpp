#ifndef XEUS_R_BROWSER_PROMPT_HPP
#define XEUS_R_BROWSER_PROMPT_HPP

namespace xeus_r::r
{
    // Whether R asks for a line of a browser: "Browse[1]> ". The prompts of
    // the lines that complete it, and of recover()'s menu, are others.
    bool is_browser_prompt(const char* prompt) noexcept;

    // Whether an answer to a browser prompt always ends the browser: c, cont
    // or Q. The others may too, such as n after the last expression of a
    // function.
    bool leaves_browser(const unsigned char* answer) noexcept;

    // Call the handlers that packages registered for browser prompts
    // (src/r/browser_prompt.R), on the R thread, during a cell. Failures are
    // reported on stderr.
    void browser_prompt_stopped() noexcept;
    void browser_prompt_continued() noexcept;
}

#endif
