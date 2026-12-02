#ifndef XEUS_R_SESSION_HPP
#define XEUS_R_SESSION_HPP

#include <chrono>
#include <condition_variable>
#include <functional>
#include <exception>
#include <future>
#include <memory>
#include <mutex>
#include <queue>
#include <stdexcept>
#include <thread>
#include <type_traits>
#include <utility>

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

        void bind_kernel_thread();

        bool is_session_thread() const noexcept;
        bool is_kernel_thread() const;

        void defer_kernel(std::function<void()> task);
        void drain_kernel();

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
                check_running();
                return std::forward<F>(f)();
            }

            auto task =
                std::make_shared<std::packaged_task<result_type()>>(
                    std::forward<F>(f)
                );

            auto future = task->get_future();

            if (!is_kernel_thread())
            {
                post([task]() {
                    (*task)();
                });

                return future.get();
            }

            {
                std::lock_guard<std::mutex> lock(m_mutex);

                if (m_stopping)
                {
                    throw std::runtime_error("Session is stopping");
                }

                if (m_kernel_waiting)
                {
                    throw std::runtime_error(
                        "Nested kernel invocation is not supported"
                    );
                }

                m_tasks.emplace([this, task]() {
                    {
                        std::lock_guard<std::mutex> lock(m_mutex);
                        m_kernel_invocation_active = true;
                    }

                    (*task)();

                    {
                        std::lock_guard<std::mutex> lock(m_mutex);
                        m_kernel_invocation_active = false;
                    }

                    m_kernel_cv.notify_one();
                });
                m_kernel_waiting = true;
            }

            m_cv.notify_one();

            std::exception_ptr error;

            try {
                wait_for_result(future);
            } catch (...) {
                error = std::current_exception();
            }

            finish_kernel_wait();

            try {
                drain_kernel();
            } catch (...) {
                if (!error) {
                    error = std::current_exception();
                }
            }

            if (error) {
                std::rethrow_exception(error);
            }

            return future.get();
        }

        template <class F>
        void post_kernel(F&& f)
        {
            if (is_session_thread() && is_kernel_thread())
            {
                check_running();
                std::forward<F>(f)();
                return;
            }

            if (!is_session_thread())
            {
                throw std::logic_error(
                    "session::post_kernel() called from the wrong thread"
                );
            }

            {
                std::lock_guard<std::mutex> lock(m_mutex);

                if (!m_kernel_waiting || !m_kernel_invocation_active)
                {
                    throw std::logic_error(
                        "No active kernel invocation"
                    );
                }

                m_kernel_tasks.emplace(std::forward<F>(f));
            }

            m_kernel_cv.notify_one();
        }

        template <class F>
        auto invoke_kernel(F&& f) -> std::invoke_result_t<F>
        {
            using result_type = std::invoke_result_t<F>;

            if (is_kernel_thread())
            {
                check_running();
                return std::forward<F>(f)();
            }

            auto task =
                std::make_shared<std::packaged_task<result_type()>>(
                    std::forward<F>(f)
                );

            auto future = task->get_future();

            post_kernel([task]() {
                (*task)();
            });

            return future.get();
        }

    private:

        void check_running();
        void finish_kernel_wait();

        template <class T>
        void wait_for_result(std::future<T>& future)
        {
            std::exception_ptr error;

            for (;;)
            {
                std::function<void()> task;

                {
                    std::unique_lock<std::mutex> lock(m_mutex);

                    m_kernel_cv.wait(lock, [&]() {
                        return !m_kernel_tasks.empty()
                            || (
                                !m_kernel_invocation_active
                                && future.wait_for(std::chrono::seconds(0))
                                    == std::future_status::ready
                            );
                    });

                    if (m_kernel_tasks.empty())
                    {
                        m_kernel_waiting = false;
                        break;
                    }

                    task = std::move(m_kernel_tasks.front());
                    m_kernel_tasks.pop();
                }

                try
                {
                    task();
                }
                catch (...)
                {
                    if (!error)
                    {
                        error = std::current_exception();
                    }
                }
            }

            if (error)
            {
                std::rethrow_exception(error);
            }
        }

        std::thread::id m_thread_id;
        std::thread::id m_kernel_thread_id;

        mutable std::mutex m_mutex;

        std::condition_variable m_cv;
        std::condition_variable m_kernel_cv;

        std::queue<std::function<void()>> m_tasks;
        std::queue<std::function<void()>> m_kernel_tasks;

        bool m_stopping = false;
        bool m_kernel_waiting = false;

        bool m_kernel_invocation_active = false;

        std::queue<std::function<void()>> m_deferred_kernel_tasks;
    };
}

#endif