
#ifndef XEUS_R_SESSION_HPP
#define XEUS_R_SESSION_HPP

#include <condition_variable>
#include <functional>
#include <future>
#include <memory>
#include <mutex>
#include <queue>
#include <stdexcept>
#include <thread>
#include <type_traits>
#include <utility>
#include <stdexcept>

#include "xeus_r_config.hpp"

namespace xeus_r
{
    class XEUS_R_API session
    {
    public:
        session();

        session(const session&) = delete;
        session& operator=(const session&) = delete;

        void run();
        void stop();

        bool is_session_thread() const noexcept;

        template <class F>
        void post(F&& f)
        {
            {
                std::lock_guard<std::mutex> lock(m_mutex);

                if (m_stopping)
                {
                    throw std::runtime_error("Session is stopping");
                }

                m_tasks.emplace(std::forward<F>(f));
            }

            m_cv.notify_one();
        }

        template <class F>
        auto invoke(F&& f) -> std::invoke_result_t<F>
        {
            using result_type = std::invoke_result_t<F>;

            if (is_session_thread())
            {
                {
                    std::lock_guard<std::mutex> lock(m_mutex);

                    if (m_stopping)
                    {
                        throw std::runtime_error("Session is stopping");
                    }
                }

                return std::forward<F>(f)();
            }

            auto task =
                std::make_shared<std::packaged_task<result_type()>>(
                    std::forward<F>(f)
                );

            auto future = task->get_future();

            post([task]() {
                (*task)();
            });

            return future.get();
}

    private:
        std::thread::id m_thread_id;

        std::mutex m_mutex;
        std::condition_variable m_cv;

        std::queue<std::function<void()>> m_tasks;

        bool m_stopping = false;
    };
}

#endif
