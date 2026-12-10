#include "xeus-r/xsession.hpp"
#include "test_utils.hpp"

#include <chrono>
#include <cstdint>
#include <iostream>
#include <stdexcept>
#include <thread>
#include <vector>

namespace {

using xeus_r::test::check;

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

void test_bidirectional_dispatch()
{
    xeus_r::session session;

    std::thread kernel([&]() {
        session.bind_kernel_thread();

        check(
            session.is_kernel_thread(),
            "Kernel thread binding failed"
        );

        auto result = session.invoke([&]() {
            check(
                session.is_session_thread(),
                "Expected session thread"
            );

            return session.invoke_kernel([&]() {
                check(
                    session.is_kernel_thread(),
                    "Expected kernel thread"
                );

                return 42;
            });
        });

        check(result == 42, "Reverse dispatch failed");

        session.stop();
    });

    session.run();
    kernel.join();
}

void test_kernel_callback_order()
{
    xeus_r::session session;
    std::vector<int> values;

    std::thread kernel([&]() {
        session.bind_kernel_thread();

        session.invoke([&]() {
            for (int i = 0; i < 1000; ++i)
            {
                session.post_kernel([&, i]() {
                    check(
                        session.is_kernel_thread(),
                        "Expected kernel thread"
                    );

                    values.push_back(i);
                });
            }
        });

        check(values.size() == 1000, "Missing callbacks");

        for (int i = 0; i < 1000; ++i)
        {
            check(values[i] == i, "Incorrect callback order");
        }

        session.stop();
    });

    session.run();
    kernel.join();
}

void test_kernel_tasks_posted()
{
    xeus_r::session session;
    std::uint64_t before = 0;
    std::uint64_t after = 0;

    std::thread kernel([&]() {
        session.bind_kernel_thread();

        session.invoke([&]() {
            before = session.kernel_tasks_posted();

            for (int i = 0; i < 3; ++i)
            {
                session.post_kernel([]() {});
            }

            after = session.kernel_tasks_posted();
        });

        check(after == before + 3, "Expected one count per queued task");

        session.stop();
    });

    session.run();
    kernel.join();
}

void test_kernel_task_is_last()
{
    xeus_r::session session;
    bool last_after_post = false;
    bool last_after_next = true;
    bool last_after_invocation = true;
    std::uint64_t first = 0;

    std::thread kernel([&]() {
        session.bind_kernel_thread();

        session.invoke([&]() {
            session.post_kernel([]() {});
            first = session.kernel_tasks_posted();
            last_after_post = session.kernel_task_is_last(first);

            session.post_kernel([]() {});
            last_after_next = session.kernel_task_is_last(first);
        });

        last_after_invocation = session.kernel_task_is_last(
            session.kernel_tasks_posted()
        );

        check(last_after_post, "Expected the task to be the last one");
        check(!last_after_next, "Expected a later task");
        check(
            !last_after_invocation,
            "Expected no last task outside an invocation"
        );

        session.stop();
    });

    session.run();
    kernel.join();
}

void test_kernel_task_wait_wakes_on_next_task()
{
    using clock = std::chrono::steady_clock;

    xeus_r::session session;
    clock::duration waited{};

    std::thread kernel([&]() {
        session.bind_kernel_thread();

        session.invoke([&]() {
            const auto posted = session.kernel_tasks_posted() + 1;

            session.post_kernel([&, posted]() {
                const auto start = clock::now();

                session.wait_while_kernel_task_is_last(
                    posted,
                    start + std::chrono::seconds(10)
                );

                waited = clock::now() - start;
            });

            std::this_thread::sleep_for(std::chrono::milliseconds(20));

            // Queued behind the waiting task, while the invocation stays
            // active: only the queued task can end the wait before its
            // deadline, and this call returns once it has.
            session.invoke_kernel([]() {});
        });

        check(
            waited < std::chrono::seconds(5),
            "Expected the wait to end when another task is queued"
        );

        session.stop();
    });

    session.run();
    kernel.join();
}

void test_kernel_exception()
{
    xeus_r::session session;

    std::thread kernel([&]() {
        session.bind_kernel_thread();

        auto result = session.invoke([&]() {
            try
            {
                session.invoke_kernel([]() {
                    throw std::runtime_error("Kernel error");
                });
            }
            catch (const std::runtime_error& e)
            {
                return std::string(e.what());
            }

            return std::string("No exception");
        });

        check(
            result == "Kernel error",
            "Kernel exception was not propagated"
        );

        session.stop();
    });

    session.run();
    kernel.join();
}

void test_kernel_async_exception()
{
    xeus_r::session session;

    std::thread kernel([&]() {
        session.bind_kernel_thread();

        bool caught = false;
        bool completed = false;

        try
        {
            session.invoke([&]() {
                session.post_kernel([]() {
                    throw std::runtime_error("Async kernel error");
                });

                // Must still be serviced despite the earlier exception.
                session.invoke_kernel([&]() {
                    completed = true;
                });
            });
        }
        catch (const std::runtime_error& e)
        {
            caught = std::string(e.what()) == "Async kernel error";
        }

        check(caught, "Async exception was not propagated");
        check(completed, "Reverse dispatch stopped prematurely");

        // Verify that the session remains usable.
        auto result = session.invoke([&]() {
            return session.invoke_kernel([]() {
                return 42;
            });
        });

        check(result == 42, "Session did not recover");

        session.stop();
    });

    session.run();
    kernel.join();
}

void test_kernel_invocation_ownership()
{
    xeus_r::session session;

    std::promise<void> rejected;
    auto rejection = rejected.get_future();

    session.post([&]() {
        try
        {
            session.post_kernel([]() {});
        }
        catch (const std::logic_error&)
        {
            rejected.set_value();
            return;
        }

        rejected.set_exception(
            std::make_exception_ptr(
                std::runtime_error(
                    "Unrelated task accepted for reverse dispatch"
                )
            )
        );
    });

    std::thread kernel([&]() {
        session.bind_kernel_thread();

        auto result = session.invoke([&]() {
            return session.invoke_kernel([]() {
                return 42;
            });
        });

        check(result == 42, "Kernel invocation failed");

        rejection.get();

        session.stop();
    });

    session.run();
    kernel.join();
}

void test_kernel_reentrancy()
{
    xeus_r::session session;

    std::thread kernel([&]() {
        session.bind_kernel_thread();

        bool rejected = session.invoke([&]() {
            return session.invoke_kernel([&]() {
                try
                {
                    session.invoke([]() {});
                }
                catch (const std::runtime_error&)
                {
                    return true;
                }

                return false;
            });
        });

        check(rejected, "Nested kernel invocation accepted");

        session.stop();
    });

    session.run();
    kernel.join();
}

void test_kernel_shutdown()
{
    xeus_r::session session;

    std::thread kernel([&]() {
        session.bind_kernel_thread();

        auto result = session.invoke([&]() {
            session.stop();

            return session.invoke_kernel([]() {
                return 42;
            });
        });

        check(result == 42, "Active invocation interrupted by shutdown");

        bool rejected = false;

        try
        {
            session.invoke([]() {});
        }
        catch (const std::runtime_error&)
        {
            rejected = true;
        }

        check(rejected, "Invocation accepted after shutdown");
    });

    session.run();
    kernel.join();
}

void test_single_threaded_dispatch()
{
    xeus_r::session session;

    session.bind_kernel_thread();

    check(session.is_session_thread(), "Expected session thread");
    check(session.is_kernel_thread(), "Expected kernel thread");

    int value = 0;

    session.invoke([&]() {
        session.post_kernel([&]() {
            value = 42;
        });
    });

    check(value == 42, "Single-threaded post_kernel failed");

    auto result = session.invoke([&]() {
        return session.invoke_kernel([]() {
            return 43;
        });
    });

    check(result == 43, "Single-threaded invoke_kernel failed");

    session.stop();
    session.run();
}

void test_deferred_kernel_dispatch()
{
    xeus_r::session session;

    std::promise<void> kernel_ready;
    std::promise<void> task_ready;

    auto kernel_ready_future = kernel_ready.get_future();
    auto task_ready_future = task_ready.get_future();

    bool executed = false;

    std::thread kernel([&]() {
        session.bind_kernel_thread();

        kernel_ready.set_value();

        task_ready_future.get();

        session.drain_kernel();

        check(executed, "Deferred task was not executed");
    });

    kernel_ready_future.get();

    session.defer_kernel([&]() {
        check(
            session.is_kernel_thread(),
            "Deferred task executed on the wrong thread"
        );

        executed = true;
    });

    check(!executed, "Deferred task executed prematurely");

    task_ready.set_value();

    kernel.join();
}

void test_deferred_kernel_single_threaded()
{
    xeus_r::session session;
    session.bind_kernel_thread();

    bool executed = false;

    session.defer_kernel([&]() {
        check(
            session.is_kernel_thread(),
            "Deferred task on the wrong thread"
        );

        executed = true;
    });

    check(
        !executed,
        "Deferred task was executed prematurely"
    );

    session.drain_kernel();

    check(
        executed,
        "Deferred task was not executed"
    );
}

void test_deferred_kernel_invocation()
{
    xeus_r::session session;

    std::vector<int> events;

    std::thread kernel([&]() {
        session.bind_kernel_thread();

        int result = session.invoke([&]() {
            session.defer_kernel([&]() {
                check(
                    session.is_kernel_thread(),
                    "Deferred task on the wrong thread"
                );

                events.push_back(2);
            });

            session.post_kernel([&]() {
                events.push_back(1);
            });

            return 42;
        });

        check(result == 42, "Unexpected result");

        check(
            events == std::vector<int>{1},
            "Deferred task executed prematurely"
        );

        session.drain_kernel();

        check(
            events == std::vector<int>{1, 2},
            "Unexpected deferred task ordering"
        );

        session.stop();
    });

    session.run();
    kernel.join();
}

void test_deferred_kernel_invocation_error()
{
    xeus_r::session session;

    bool executed = false;

    std::thread kernel([&]() {
        session.bind_kernel_thread();

        bool caught = false;

        try {
            session.invoke([&]() {
                session.defer_kernel([&]() {
                    check(
                        session.is_kernel_thread(),
                        "Deferred task on the wrong thread"
                    );

                    executed = true;
                });

                throw std::runtime_error(
                    "Expected session error"
                );
            });

        } catch (const std::runtime_error& e) {
            caught =
                std::string(e.what()) ==
                "Expected session error";
        }

        check(caught, "Session error was not propagated");

        check(
            !executed,
            "Deferred task executed prematurely"
        );

        session.drain_kernel();

        check(
            executed,
            "Deferred task was not executed after error"
        );

        check(
            session.invoke([]() { return 42; }) == 42,
            "Session failed to recover"
        );

        session.stop();
    });

    session.run();
    kernel.join();
}

void test_deferred_kernel_task_error()
{
    xeus_r::session session;

    bool executed = false;

    std::thread kernel([&]() {
        session.bind_kernel_thread();

        session.invoke([&]() {
            session.defer_kernel([]() {
                throw std::runtime_error(
                    "Expected deferred task error"
                );
            });

            session.defer_kernel([&]() {
                executed = true;
            });
        });

        check(
            !executed,
            "Deferred task executed prematurely"
        );

        bool caught = false;

        try {
            session.drain_kernel();

        } catch (const std::runtime_error& e) {
            caught =
                std::string(e.what()) ==
                "Expected deferred task error";
        }

        check(
            caught,
            "Deferred task error was not propagated"
        );

        check(
            executed,
            "Remaining deferred task was not executed"
        );

        check(
            session.invoke([]() { return 42; }) == 42,
            "Session failed to recover"
        );

        session.stop();
    });

    session.run();
    kernel.join();
}

void test_bidirectional_dispatch_stress()
{
    xeus_r::session session;

    constexpr int n_requests = 10;
    constexpr int n_callbacks = 1000;

    std::thread kernel([&]() {
        session.bind_kernel_thread();

        for (int request = 0; request < n_requests; ++request)
        {
            session.invoke([&]() {
                for (int i = 0; i < n_callbacks; ++i)
                {
                    auto result = session.invoke_kernel([&, i]() {
                        check(
                            session.is_kernel_thread(),
                            "Expected kernel thread"
                        );

                        return i;
                    });

                    check(result == i, "Invalid reverse dispatch result");
                }
            });
        }

        session.stop();
    });

    session.run();
    kernel.join();
}

void test_deferred_invocation()
{
    xeus_r::session session;

    std::optional<xeus_r::session::completion<int>> pending;
    std::vector<int> events;

    std::thread kernel([&]() {
        session.bind_kernel_thread();

        auto result = session.invoke_deferred<int>(
            [&](auto& completion) {
                pending.emplace(std::move(completion));
            }
        );

        check(result == 42, "Unexpected deferred result");

        check(
            events == std::vector<int>{1, 2},
            "Unexpected reverse callback ordering"
        );

        session.stop();
    });

    check(
        session.dispatch_one(),
        "Scheduling task was not dispatched"
    );

    check(
        pending.has_value(),
        "Missing deferred completion"
    );

    session.post_kernel([&]() {
        events.push_back(1);
    });

    int value = session.invoke_kernel([&]() {
        events.push_back(2);
        return 42;
    });

    pending->set_value(value);
    pending.reset();

    session.run();
    kernel.join();
}

void test_deferred_scheduling_error()
{
    xeus_r::session session;

    std::thread kernel([&]() {
        session.bind_kernel_thread();

        bool caught = false;

        try
        {
            session.invoke_deferred<int>([](auto&) {
                throw std::runtime_error(
                    "Expected scheduling error"
                );
            });
        }
        catch (const std::runtime_error& e)
        {
            caught =
                std::string(e.what()) ==
                "Expected scheduling error";
        }

        check(caught, "Scheduling error was not propagated");

        check(
            session.invoke([]() { return 42; }) == 42,
            "Session failed to recover"
        );

        session.stop();
    });

    session.run();
    kernel.join();
}

void test_deferred_invocation_error()
{
    xeus_r::session session;

    std::optional<xeus_r::session::completion<int>> pending;

    std::thread kernel([&]() {
        session.bind_kernel_thread();

        bool caught = false;

        try
        {
            session.invoke_deferred<int>(
                [&](auto& completion) {
                    pending.emplace(std::move(completion));
                }
            );
        }
        catch (const std::runtime_error& e)
        {
            caught =
                std::string(e.what()) ==
                "Expected deferred error";
        }

        check(caught, "Deferred error was not propagated");

        check(
            session.invoke([]() { return 42; }) == 42,
            "Session failed to recover"
        );

        session.stop();
    });

    session.dispatch_one();

    pending->set_exception(
        std::make_exception_ptr(
            std::runtime_error("Expected deferred error")
        )
    );

    pending.reset();

    session.run();
    kernel.join();
}

void test_deferred_invocation_abandoned()
{
    xeus_r::session session;

    std::optional<xeus_r::session::completion<int>> pending;

    std::thread kernel([&]() {
        session.bind_kernel_thread();

        bool caught = false;

        try
        {
            session.invoke_deferred<int>(
                [&](auto& completion) {
                    pending.emplace(std::move(completion));
                }
            );
        }
        catch (const std::future_error& e)
        {
            caught =
                e.code() == std::make_error_code(
                    std::future_errc::broken_promise
                );
        }

        check(caught, "Abandoned invocation was not reported");

        check(
            session.invoke([]() { return 42; }) == 42,
            "Session failed to recover"
        );

        session.stop();
    });

    session.dispatch_one();

    pending.reset();

    session.run();
    kernel.join();
}

void test_deferred_invocation_ownership()
{
    xeus_r::session session;

    std::optional<xeus_r::session::completion<void>> pending;

    bool unrelated_task_executed = false;

    std::thread kernel([&]() {
        session.bind_kernel_thread();

        session.invoke_deferred<void>(
            [&](auto& completion) {
                pending.emplace(std::move(completion));
            }
        );

        session.stop();
    });

    session.dispatch_one();

    session.post([&]() {
        unrelated_task_executed = true;
    });

    bool rejected = false;

    try
    {
        session.dispatch_one();
    }
    catch (const std::logic_error&)
    {
        rejected = true;
    }

    check(rejected, "Unrelated dispatch was accepted");

    check(
        !unrelated_task_executed,
        "Unrelated task executed prematurely"
    );

    pending->set_value();
    pending.reset();

    session.run();
    kernel.join();

    check(
        unrelated_task_executed,
        "Unrelated task was not eventually executed"
    );
}

void test_deferred_scheduling_error_after_transfer()
{
    xeus_r::session session;

    std::optional<xeus_r::session::completion<int>> pending;

    std::thread kernel([&]() {
        session.bind_kernel_thread();

        bool caught = false;

        try
        {
            session.invoke_deferred<int>(
                [&](auto& completion) {
                    pending.emplace(std::move(completion));

                    throw std::runtime_error(
                        "Error after transfer"
                    );
                }
            );
        }
        catch (const std::runtime_error& e)
        {
            caught =
                std::string(e.what()) ==
                "Error after transfer";
        }

        check(caught, "Scheduling exception was lost");

        check(
            session.invoke([]() { return 42; }) == 42,
            "Session failed to recover"
        );

        session.stop();
    });

    session.dispatch_one();

    bool rejected = false;

    try
    {
        pending->set_value(42);
    }
    catch (const std::logic_error&)
    {
        rejected = true;
    }

    check(rejected, "Invalidated completion was accepted");

    pending.reset();

    session.run();
    kernel.join();
}

void test_deferred_duplicate_completion()
{
    xeus_r::session session;

    std::optional<xeus_r::session::completion<int>> pending;

    std::thread kernel([&]() {
        session.bind_kernel_thread();

        int result = session.invoke_deferred<int>(
            [&](auto& completion) {
                pending.emplace(std::move(completion));
            }
        );

        check(result == 42, "Unexpected result");

        session.stop();
    });

    session.dispatch_one();

    pending->set_value(42);

    bool rejected = false;

    try
    {
        pending->set_value(43);
    }
    catch (const std::logic_error&)
    {
        rejected = true;
    }

    check(rejected, "Duplicate completion was accepted");

    pending.reset();

    session.run();
    kernel.join();
}

void test_deferred_invocation_shutdown()
{
    xeus_r::session session;

    std::optional<xeus_r::session::completion<int>> pending;

    std::thread kernel([&]() {
        session.bind_kernel_thread();

        int result = session.invoke_deferred<int>(
            [&](auto& completion) {
                pending.emplace(std::move(completion));
            }
        );

        check(
            result == 42,
            "Shutdown interrupted active invocation"
        );
    });

    session.dispatch_one();

    session.stop();

    int value = session.invoke_kernel([]() {
        return 42;
    });

    pending->set_value(value);
    pending.reset();

    check(
        !session.dispatch_one(),
        "Stopped session accepted further dispatch"
    );

    kernel.join();
}

}

int main()
{
    RUN_TEST(test_dispatch);
    RUN_TEST(test_concurrent_producers);
    RUN_TEST(test_shutdown);
    RUN_TEST(test_bidirectional_dispatch);
    RUN_TEST(test_bidirectional_dispatch_stress);

    RUN_TEST(test_kernel_callback_order);
    RUN_TEST(test_kernel_tasks_posted);
    RUN_TEST(test_kernel_task_is_last);
    RUN_TEST(test_kernel_task_wait_wakes_on_next_task);
    RUN_TEST(test_kernel_exception);
    RUN_TEST(test_kernel_async_exception);
    RUN_TEST(test_kernel_invocation_ownership);
    RUN_TEST(test_kernel_reentrancy);
    RUN_TEST(test_kernel_shutdown);
    RUN_TEST(test_single_threaded_dispatch);
    RUN_TEST(test_deferred_kernel_dispatch);

    RUN_TEST(test_deferred_kernel_single_threaded);

    RUN_TEST(test_deferred_kernel_invocation);

    RUN_TEST(test_deferred_kernel_invocation_error);

    RUN_TEST(test_deferred_kernel_task_error);

    RUN_TEST(test_deferred_invocation);
    RUN_TEST(test_deferred_scheduling_error);
    RUN_TEST(test_deferred_invocation_error);
    RUN_TEST(test_deferred_invocation_abandoned);
    RUN_TEST(test_deferred_invocation_ownership);
    RUN_TEST(test_deferred_scheduling_error_after_transfer);
    RUN_TEST(test_deferred_duplicate_completion);
    RUN_TEST(test_deferred_invocation_shutdown);

    return 0;
}
