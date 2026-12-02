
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
    }
}
