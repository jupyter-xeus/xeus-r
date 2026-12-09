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
#include <memory>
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
        constexpr char interrupt_window_class[] = "xeus-r interrupt";
        constexpr UINT interrupt_message = WM_APP;
        std::unique_ptr<interrupt_watcher> watcher;
        SRWLOCK console_interrupt_lock = SRWLOCK_INIT;
        HWND console_interrupt_window = nullptr;

        BOOL WINAPI console_control_handler(DWORD event) noexcept
        {
            if (event != CTRL_BREAK_EVENT)
            {
                return FALSE;
            }

            AcquireSRWLockShared(&console_interrupt_lock);
            const BOOL posted = console_interrupt_window != nullptr &&
                PostMessageA(console_interrupt_window, interrupt_message, 0, 0);
            ReleaseSRWLockShared(&console_interrupt_lock);
            return posted;
        }

        void set_console_interrupt_window(HWND window) noexcept
        {
            AcquireSRWLockExclusive(&console_interrupt_lock);
            console_interrupt_window = window;
            ReleaseSRWLockExclusive(&console_interrupt_lock);
        }

        void remove_console_control_handler() noexcept
        {
            // Wait for any in-flight PostMessage before destroying the window.
            set_console_interrupt_window(nullptr);
            SetConsoleCtrlHandler(console_control_handler, FALSE);
        }

        LRESULT CALLBACK interrupt_window_proc(
            HWND window, UINT message, WPARAM wparam, LPARAM lparam
        ) noexcept
        {
            if (message == WM_NCCREATE)
            {
                auto* creation = reinterpret_cast<const CREATESTRUCTA*>(lparam);
                SetWindowLongPtrA(
                    window, GWLP_USERDATA,
                    reinterpret_cast<LONG_PTR>(creation->lpCreateParams)
                );
                return TRUE;
            }

            if (message == interrupt_message)
            {
                auto* on_interrupt = reinterpret_cast<interrupt_watcher::callback*>(
                    GetWindowLongPtrA(window, GWLP_USERDATA)
                );
                (*on_interrupt)();
                return 0;
            }

            return DefWindowProcA(window, message, wparam, lparam);
        }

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
        , m_interrupt_event(interrupt_event_from_environment())
    {
        const bool has_console = GetConsoleCP() != 0;
        if (m_interrupt_event == nullptr && !has_console)
        {
            return;
        }

        HINSTANCE instance = GetModuleHandleA(nullptr);
        WNDCLASSA window_class{};
        window_class.lpfnWndProc = interrupt_window_proc;
        window_class.hInstance = instance;
        window_class.lpszClassName = interrupt_window_class;

        if (!RegisterClassA(&window_class))
        {
            throw std::runtime_error("Could not register the interrupt window class");
        }

        m_window = CreateWindowExA(
            0, interrupt_window_class, nullptr, 0,
            0, 0, 0, 0, HWND_MESSAGE, nullptr, instance, &m_on_interrupt
        );

        try
        {
            if (m_window == nullptr)
            {
                throw std::runtime_error("Could not create the interrupt window");
            }

            if (has_console)
            {
                set_console_interrupt_window(static_cast<HWND>(m_window));
                if (!SetConsoleCtrlHandler(console_control_handler, TRUE))
                {
                    set_console_interrupt_window(nullptr);
                    throw std::runtime_error("Could not install the Ctrl+Break handler");
                }
                m_console_handler_installed = true;
            }

            if (m_interrupt_event != nullptr)
            {
                m_stop_event = CreateEventA(nullptr, TRUE, FALSE, nullptr);
                if (m_stop_event == nullptr)
                {
                    throw std::runtime_error(
                        "Could not create the interrupt watcher stop event"
                    );
                }

                m_thread = std::thread([this]() { watch(); });
            }
        }
        catch (...)
        {
            if (m_console_handler_installed)
            {
                remove_console_control_handler();
            }
            if (m_window != nullptr)
            {
                DestroyWindow(static_cast<HWND>(m_window));
            }
            UnregisterClassA(interrupt_window_class, instance);
            if (m_stop_event != nullptr)
            {
                CloseHandle(m_stop_event);
            }
            throw;
        }
    }

    interrupt_watcher::~interrupt_watcher()
    {
        if (m_console_handler_installed)
        {
            remove_console_control_handler();
        }

        if (m_thread.joinable())
        {
            SetEvent(m_stop_event);
            m_thread.join();
        }

        if (m_window != nullptr)
        {
            DestroyWindow(static_cast<HWND>(m_window));
            UnregisterClassA(interrupt_window_class, GetModuleHandleA(nullptr));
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
            PostMessageA(static_cast<HWND>(m_window), interrupt_message, 0, 0);
        }
    }

    void start_interrupt_watcher(interrupt_watcher::callback on_interrupt)
    {
        watcher = std::make_unique<interrupt_watcher>(on_interrupt);
    }

    void stop_interrupt_watcher() noexcept
    {
        watcher.reset();
    }
}

#endif
