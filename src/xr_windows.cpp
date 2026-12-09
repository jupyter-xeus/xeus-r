#include "xr_windows.hpp"

#ifdef _WIN32

// Kept apart from R's headers: windows.h and R's headers define
// conflicting macros.
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <cerrno>
#include <cstdint>
#include <cstdlib>
#include <stdexcept>

namespace xeus_r::windows
{
    void init_graphapp()
    {
        HMODULE graphapp = GetModuleHandleA("Rgraphapp.dll");

        if (graphapp == nullptr)
        {
            graphapp = LoadLibraryA("Rgraphapp.dll");
        }

        if (graphapp == nullptr)
        {
            throw std::runtime_error("Could not load Rgraphapp.dll");
        }

        using init_function = int (*)(int, char**);

        auto init = reinterpret_cast<init_function>(
            GetProcAddress(graphapp, "GA_initapp")
        );

        if (init == nullptr)
        {
            throw std::runtime_error(
                "Rgraphapp.dll does not export GA_initapp"
            );
        }

        init(0, nullptr);
    }

    namespace
    {
        // Parses the event handle Jupyter passes in
        // JPY_INTERRUPT_EVENT, as a decimal integer.
        HANDLE interrupt_event_from_environment() noexcept
        {
            const char* value = std::getenv("JPY_INTERRUPT_EVENT");

            if (value == nullptr || *value == '\0')
            {
                return nullptr;
            }

            char* end = nullptr;
            errno = 0;
            unsigned long long handle = std::strtoull(value, &end, 10);

            if (errno != 0 || *end != '\0' || handle == 0)
            {
                return nullptr;
            }

            return reinterpret_cast<HANDLE>(
                static_cast<std::uintptr_t>(handle)
            );
        }
    }

    interrupt_watcher::interrupt_watcher(callback on_interrupt)
        : m_on_interrupt(on_interrupt)
        , m_r_thread_id(GetCurrentThreadId())
        , m_interrupt_event(interrupt_event_from_environment())
    {
        if (m_interrupt_event == nullptr)
        {
            return;
        }

        m_stop_event = CreateEventA(nullptr, TRUE, FALSE, nullptr);

        if (m_stop_event == nullptr)
        {
            throw std::runtime_error(
                "Could not create the interrupt watcher stop event"
            );
        }

        try
        {
            m_thread = std::thread([this]() { watch(); });
        }
        catch (...)
        {
            CloseHandle(m_stop_event);
            throw;
        }
    }

    interrupt_watcher::~interrupt_watcher()
    {
        if (m_thread.joinable())
        {
            SetEvent(m_stop_event);
            m_thread.join();
        }

        if (m_stop_event != nullptr)
        {
            CloseHandle(m_stop_event);
        }
    }

    void interrupt_watcher::watch() noexcept
    {
        HANDLE events[] = { m_stop_event, m_interrupt_event };

        for (;;)
        {
            DWORD result = WaitForMultipleObjects(
                2, events, FALSE, INFINITE
            );

            if (result != WAIT_OBJECT_0 + 1)
            {
                // Stopped, or the wait failed, for instance because
                // the interrupt event handle is invalid.
                return;
            }

            // Jupyter creates an auto-reset event: the wait has
            // already reset it.
            m_on_interrupt();
            PostThreadMessageA(m_r_thread_id, WM_NULL, 0, 0);
        }
    }
}

#endif
