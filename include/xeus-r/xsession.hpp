#ifndef XEUS_R_SESSION_HPP
#define XEUS_R_SESSION_HPP

#include <chrono>
#include <condition_variable>
#include <cstdint>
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
#include <optional>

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
        bool dispatch_one();
        void stop();

        // R quits: the kernel ends once it has replied to the request it
        // is handling. Kernel thread only.
        void request_end() noexcept;
        bool end_requested() const noexcept;

        void bind_kernel_thread();

        bool is_session_thread() const noexcept;
        bool is_kernel_thread() const;

        void defer_kernel(std::function<void()> task);

        // `flush`, which must not throw, is called on the R thread before a
        // task is queued for the kernel thread, and before a kernel
        // invocation ends: it publishes, with try_post_kernel(), output that
        // came before. Set before the kernel thread starts.
        void set_output_flush(std::function<void()> flush);

        // Queues a task for the kernel thread, from any thread. Returns false
        // if no kernel invocation is active.
        bool try_post_kernel(std::function<void()> task);
        void drain_kernel();

        template <class T>
        class completion
        {
        private:
            struct state
            {
                explicit state(session& owner)
                    : owner(owner)
                {
                }

                session& owner;
                std::optional<std::promise<T>> promise{std::in_place};

                bool active() const noexcept
                {
                    return promise.has_value();
                }

                void finish() noexcept
                {
                    owner.flush_output();
                    promise.reset();
                    owner.finish_deferred_invocation();
                }

                void fail(std::exception_ptr error)
                {
                    if (active())
                    {
                        promise->set_exception(std::move(error));
                        finish();
                    }
                }
            };

        public:
            completion(const completion&) = delete;
            completion& operator=(const completion&) = delete;

            completion(completion&&) noexcept = default;
            completion& operator=(completion&&) = delete;

            ~completion()
            {
                if (m_state && m_state->active())
                {
                    m_state->finish();
                }
            }

            template <class U>
            void set_value(U&& value)
            {
                check_active();

                m_state->promise->set_value(
                    std::forward<U>(value)
                );

                m_state->finish();
            }

            void set_value()
            {
                static_assert(
                    std::is_void_v<T>,
                    "A non-void completion requires a value"
                );

                check_active();

                m_state->promise->set_value();
                m_state->finish();
            }

            void set_exception(std::exception_ptr error)
            {
                check_active();

                if (!error)
                {
                    throw std::invalid_argument(
                        "Missing completion exception"
                    );
                }

                m_state->fail(std::move(error));
            }

        private:
            friend class session;

            explicit completion(std::shared_ptr<state> state)
                : m_state(std::move(state))
            {
            }

            void check_active() const
            {
                if (!m_state || !m_state->active())
                {
                    throw std::logic_error(
                        "Invocation already completed"
                    );
                }

                if (!m_state->owner.is_session_thread())
                {
                    throw std::logic_error(
                        "Completion called from the wrong thread"
                    );
                }
            }

            std::shared_ptr<state> m_state;
        };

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

        template <class T, class F>
        T invoke_deferred(F&& f)
        {
            if (!is_kernel_thread() || is_session_thread())
            {
                throw std::logic_error(
                    "Deferred invocation requires a separate kernel thread"
                );
            }

            auto state =
                std::make_shared<typename completion<T>::state>(
                    *this
                );

            auto future = state->promise->get_future();

            auto schedule = std::make_shared<std::decay_t<F>>(
                std::forward<F>(f)
            );

            {
                std::lock_guard<std::mutex> lock(m_mutex);

                if (m_stopping)
                {
                    throw std::runtime_error(
                        "Session is stopping"
                    );
                }

                if (m_kernel_waiting)
                {
                    throw std::runtime_error(
                        "Nested kernel invocation is not supported"
                    );
                }

                m_tasks.emplace([this, state, schedule]() {
                    {
                        std::lock_guard<std::mutex> lock(m_mutex);
                        m_kernel_invocation_active = true;
                    }

                    completion<T> result(state);

                    try
                    {
                        (*schedule)(result);
                    }
                    catch (...)
                    {
                        state->fail(std::current_exception());
                    }
                });

                m_kernel_waiting = true;
            }

            m_cv.notify_one();

            try
            {
                wait_for_result(future);
            }
            catch (...)
            {
                finish_kernel_wait();
                throw;
            }

            finish_kernel_wait();

            return future.get();
        }

        // Shared-thread counterpart of invoke_deferred(), for a session
        // whose R runtime runs on the kernel thread (WebAssembly).
        // schedule() receives the completion, as with invoke_deferred(),
        // then step() is called until the completion is fulfilled: R
        // cannot run beside the kernel, so the caller drives it.
        template <class T, class F, class S>
        T invoke_stepped(F&& schedule, S&& step)
        {
            if (!is_kernel_thread() || !is_session_thread())
            {
                throw std::logic_error(
                    "Stepped invocation requires a shared kernel thread"
                );
            }

            check_running();

            auto state =
                std::make_shared<typename completion<T>::state>(
                    *this
                );

            auto future = state->promise->get_future();

            {
                completion<T> result(state);

                try
                {
                    std::forward<F>(schedule)(result);
                }
                catch (...)
                {
                    state->fail(std::current_exception());
                }
            }

            while (future.wait_for(std::chrono::seconds(0)) !=
                   std::future_status::ready)
            {
                step();
            }

            return future.get();
        }

        template<class F>
        auto invoke(F&& f) -> std::invoke_result_t<F>
        {
            using result_type = std::invoke_result_t<F>;

            // Already on the R session thread.
            if (is_session_thread()) {
                check_running();
                return std::forward<F>(f)();
            }

            auto task = std::make_shared<
                std::packaged_task<result_type()>
            >(std::forward<F>(f));

            auto future = task->get_future();

            // Ordinary producer thread.
            if (!is_kernel_thread()) {
                post([task]() {
                    (*task)();
                });

                return future.get();
            }

            // Kernel thread: dispatch to R and allow reverse callbacks.
            {
                std::lock_guard<std::mutex> lock(m_mutex);

                if (m_stopping) {
                    throw std::runtime_error(
                        "Session is stopping"
                    );
                }

                if (m_kernel_waiting) {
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
                    flush_output();

                    {
                        std::lock_guard<std::mutex> lock(m_mutex);
                        m_kernel_invocation_active = false;
                    }

                    m_kernel_cv.notify_one();
                });

                m_kernel_waiting = true;
            }

            m_cv.notify_one();

            try {
                wait_for_result(future);
            } catch (...) {
                finish_kernel_wait();
                throw;
            }

            finish_kernel_wait();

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

            flush_output();

            {
                std::lock_guard<std::mutex> lock(m_mutex);

                if (!m_kernel_waiting || !m_kernel_invocation_active)
                {
                    throw std::logic_error(
                        "No active kernel invocation"
                    );
                }

                m_kernel_tasks.emplace(std::forward<F>(f));
                ++m_kernel_tasks_posted;
            }

            m_kernel_cv.notify_one();
        }

        // The number of tasks post_kernel() has queued for the kernel
        // thread. Task number `n` is still the last one queued while
        // this is `n`.
        std::uint64_t kernel_tasks_posted() const
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            return m_kernel_tasks_posted;
        }

        // R thread: true if task number `posted` is still the last one
        // queued, during the kernel invocation it was queued for.
        bool kernel_task_is_last(std::uint64_t posted) const
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            return m_kernel_invocation_active
                && m_kernel_tasks_posted == posted;
        }

        // Kernel thread, from a task: waits until task number `posted`
        // is no longer the last one queued, the kernel invocation ends,
        // the session stops, or `deadline`.
        void wait_while_kernel_task_is_last(
            std::uint64_t posted,
            std::chrono::steady_clock::time_point deadline
        )
        {
            // The kernel thread is then the only thread waiting on
            // m_kernel_cv, which post_kernel() notifies with
            // notify_one().
            if (!is_kernel_thread())
            {
                throw std::logic_error(
                    "session::wait_while_kernel_task_is_last() called "
                    "from the wrong thread"
                );
            }

            std::unique_lock<std::mutex> lock(m_mutex);

            m_kernel_cv.wait_until(lock, deadline, [&]() {
                return m_kernel_tasks_posted != posted
                    || !m_kernel_invocation_active
                    || m_stopping;
            });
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

        void flush_output() noexcept
        {
            if (m_output_flush)
            {
                m_output_flush();
            }
        }

        void check_running();
        void finish_kernel_wait();
        void finish_deferred_invocation() noexcept;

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

        // Kernel thread only.
        bool m_end_requested = false;

        bool m_kernel_waiting = false;

        bool m_kernel_invocation_active = false;

        std::uint64_t m_kernel_tasks_posted = 0;

        std::function<void()> m_output_flush;

        std::queue<std::function<void()>> m_deferred_kernel_tasks;
    };
}

#endif