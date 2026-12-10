#ifndef XEUS_R_WINDOWS_HPP
#define XEUS_R_WINDOWS_HPP

#ifdef _WIN32

#include <thread>

namespace xeus_r::windows
{
    // Initializes R's graphapp toolkit, as R's front ends and
    // Rf_initEmbeddedR() do with GA_initapp().
    //
    // GA_initapp() is exported by Rgraphapp.dll, not R.dll. R.dll
    // depends on it, so it is already loaded: resolve the function at
    // run time instead of linking against an import library for it.
    void init_graphapp();

    // Forwards Jupyter interrupts and console Ctrl+Break to R.
    //
    // On Windows, Jupyter does not interrupt a kernel with a signal:
    // it signals the Win32 event whose handle the kernel inherits in
    // the JPY_INTERRUPT_EVENT environment variable. A watcher thread
    // waits on that event and posts to a message-only window on R's
    // thread. R dispatches the message before checking UserBreak.
    //
    // Construction and destruction must run on R's thread.
    // An attached console can send Ctrl+Break without JPY_INTERRUPT_EVENT.
    class interrupt_watcher
    {
    public:
        using callback = void (*)() noexcept;

        explicit interrupt_watcher(callback on_interrupt);
        ~interrupt_watcher();

        interrupt_watcher(const interrupt_watcher&) = delete;
        interrupt_watcher& operator=(const interrupt_watcher&) = delete;

    private:
        void watch() noexcept;

        callback m_on_interrupt;
        void* m_window = nullptr;
        void* m_interrupt_event = nullptr;
        void* m_stop_event = nullptr;
        bool m_console_handler_installed = false;
        std::thread m_thread;
    };

    void start_interrupt_watcher(interrupt_watcher::callback on_interrupt);
    void stop_interrupt_watcher() noexcept;
}

#endif

#endif
