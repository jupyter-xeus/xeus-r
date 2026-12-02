#include "xeus-r/xsession.hpp"

#include <iostream>
#include <stdexcept>
#include <thread>
#include <vector>

namespace
{
    void check(bool condition, const char* message)
    {
        if (!condition)
        {
            throw std::runtime_error(message);
        }
    }

    void test_dispatch()
    {
        xeus_r::session session;

        const auto main_thread = std::this_thread::get_id();

        std::vector<int> values;

        check(session.is_session_thread(), "Invalid session thread");

        std::thread worker([&]() {
            check(!session.is_session_thread(), "Invalid worker thread");

            // Thread affinity
            auto thread_id = session.invoke([]() {
                return std::this_thread::get_id();
            });

            check(thread_id == main_thread, "Thread affinity failed");

            // Return value
            auto result = session.invoke([]() {
                return 42;
            });

            check(result == 42, "Invalid return value");

            // Void return
            session.invoke([&]() {
                values.push_back(1);
            });

            // Exception propagation
            bool caught = false;

            try
            {
                session.invoke([]() {
                    throw std::runtime_error("test error");
                });
            }
            catch (const std::runtime_error&)
            {
                caught = true;
            }

            check(caught, "Exception was not propagated");

            // Nested invocation
            auto nested = session.invoke([&]() {
                return session.invoke([]() {
                    return 43;
                });
            });

            check(nested == 43, "Nested invocation failed");

            // Asynchronous tasks and FIFO ordering
            session.post([&]() {
                values.push_back(2);
            });

            session.post([&]() {
                values.push_back(3);
            });

            session.post([&]() {
                values.push_back(4);
            });

            session.stop();
        });

        session.run();
        worker.join();

        check(
            values == std::vector<int>{1, 2, 3, 4},
            "FIFO ordering or queue draining failed"
        );
    }

    void test_concurrent_producers()
    {
        xeus_r::session session;

        constexpr int n_workers = 4;
        constexpr int n_tasks = 1000;

        const auto main_thread = std::this_thread::get_id();

        int count = 0;

        std::thread coordinator([&]() {
            std::vector<std::thread> workers;

            for (int i = 0; i < n_workers; ++i)
            {
                workers.emplace_back([&]() {
                    for (int j = 0; j < n_tasks; ++j)
                    {
                        session.post([&]() {
                            check(
                                std::this_thread::get_id() == main_thread,
                                "Thread affinity failed"
                            );

                            ++count;
                        });

                        auto result = session.invoke([]() {
                            return 42;
                        });

                        check(result == 42, "Invalid return value");
                    }
                });
            }

            for (auto& worker : workers)
            {
                worker.join();
            }

            session.stop();
        });

        session.run();
        coordinator.join();

        check(
            count == n_workers * n_tasks,
            "Incorrect number of executed tasks"
        );
    }

    void test_shutdown()
    {
        xeus_r::session session;

        session.stop();

        std::thread worker([&]() {
            bool post_rejected = false;

            try
            {
                session.post([]() {});
            }
            catch (const std::runtime_error&)
            {
                post_rejected = true;
            }

            check(post_rejected, "post() accepted after stop()");

            bool invoke_rejected = false;

            try
            {
                session.invoke([]() {
                    return 42;
                });
            }
            catch (const std::runtime_error&)
            {
                invoke_rejected = true;
            }

            check(invoke_rejected, "invoke() accepted after stop()");
        });

        session.run();
        worker.join();

        bool invoke_rejected = false;

        try
        {
            session.invoke([]() {});
        }
        catch (const std::runtime_error&)
        {
            invoke_rejected = true;
        }

        check(
            invoke_rejected,
            "Owner thread invoke() accepted after stop()"
        );
    }
}

int main()
{
    test_dispatch();
    std::cout << "test_dispatch: passed" << std::endl;

    test_concurrent_producers();
    std::cout << "test_concurrent_producers: passed" << std::endl;

    test_shutdown();
    std::cout << "test_shutdown: passed" << std::endl;

    return 0;
}
