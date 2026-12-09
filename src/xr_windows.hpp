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

    // Forwards Jupyter interrupts to R.
    //
    // On Windows, Jupyter does not interrupt a kernel with a signal:
    // it signals the Win32 event whose handle the kernel inherits in
    // the JPY_INTERRUPT_EVENT environment variable. A watcher thread
    // waits on that event and calls on_interrupt, then wakes the
    // thread that constructed the watcher, which must be R's thread,
    // as Rterm's interrupt handler does.
    //
    // on_interrupt runs on the watcher thread: it must not use the R
    // API. Setting R's UserBreak flag, which R_ProcessEvents() checks
    // on R's thread, is what Rterm does.
    //
    // Without JPY_INTERRUPT_EVENT, the watcher does nothing. The
    // destructor stops and joins the watcher thread.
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
        unsigned long m_r_thread_id;
        void* m_interrupt_event = nullptr;
        void* m_stop_event = nullptr;
        std::thread m_thread;
    };
}

#endif

#endif
