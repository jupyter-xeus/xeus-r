#include "xeus-r/xsession.hpp"

namespace xeus_r
{
    session::session()
        : m_thread_id(std::this_thread::get_id())
    {
    }

    bool session::is_session_thread() const noexcept
    {
        return std::this_thread::get_id() == m_thread_id;
    }

    bool session::is_kernel_thread() const
    {
        std::lock_guard<std::mutex> lock(m_mutex);

        return std::this_thread::get_id() == m_kernel_thread_id;
    }

    void session::bind_kernel_thread()
    {
        std::lock_guard<std::mutex> lock(m_mutex);

        if (m_stopping)
        {
            throw std::runtime_error("Session is stopping");
        }

        auto thread_id = std::this_thread::get_id();

        if (m_kernel_thread_id != std::thread::id{}
            && m_kernel_thread_id != thread_id)
        {
            throw std::logic_error(
                "Kernel thread is already bound"
            );
        }

        m_kernel_thread_id = thread_id;
    }

    void session::check_running()
    {
        std::lock_guard<std::mutex> lock(m_mutex);

        if (m_stopping)
        {
            throw std::runtime_error("Session is stopping");
        }
    }

    void session::finish_kernel_wait()
    {
        std::lock_guard<std::mutex> lock(m_mutex);

        m_kernel_waiting = false;
    }

    void session::run()
    {
        if (!is_session_thread())
        {
            throw std::logic_error(
                "session::run() called from the wrong thread"
            );
        }

        while (true)
        {
            std::function<void()> task;

            {
                std::unique_lock<std::mutex> lock(m_mutex);

                m_cv.wait(lock, [this]() {
                    return m_stopping || !m_tasks.empty();
                });

                if (m_stopping && m_tasks.empty())
                {
                    return;
                }

                task = std::move(m_tasks.front());
                m_tasks.pop();
            }

            task();
        }
    }

    void session::stop()
    {
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_stopping = true;
        }

        m_cv.notify_all();
        m_kernel_cv.notify_all();
    }

    void session::defer_kernel(std::function<void()> task)
    {
        if (is_kernel_thread()) {
            task();
            return;
        }

        {
            std::lock_guard<std::mutex> lock(m_mutex);

            m_deferred_kernel_tasks.emplace(std::move(task));
        }
    }

    void session::drain_kernel()
    {
        if (!is_kernel_thread()) {
            throw std::logic_error(
                "session::drain_kernel() called from the wrong thread"
            );
        }

        std::exception_ptr error;

        for (;;) {
            std::function<void()> task;

            {
                std::lock_guard<std::mutex> lock(m_mutex);

                if (m_deferred_kernel_tasks.empty()) {
                    break;
                }

                task = std::move(
                    m_deferred_kernel_tasks.front()
                );

                m_deferred_kernel_tasks.pop();
            }

            try {
                task();
            } catch (...) {
                if (!error) {
                    error = std::current_exception();
                }
            }
        }

        if (error) {
            std::rethrow_exception(error);
        }
    }
}