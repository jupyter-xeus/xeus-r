#include "xeus-r/xsession.hpp"

#include <cassert>
#include <iostream>
#include <stdexcept>
#include <thread>
#include <vector>

int main()
{
    xeus_r::session session;

    const auto main_thread = std::this_thread::get_id();

    std::vector<int> values;

    assert(session.is_session_thread());

    std::thread worker([&]() {
        assert(!session.is_session_thread());

        // Thread affinity
        auto thread_id = session.invoke([]() {
            return std::this_thread::get_id();
        });

        assert(thread_id == main_thread);

        // Return value
        auto result = session.invoke([]() {
            return 42;
        });

        assert(result == 42);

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
        catch (const std::runtime_error& e)
        {
            caught = true;
        }

        assert(caught);

        // Nested invocation
        auto nested = session.invoke([&]() {
            return session.invoke([]() {
                return 43;
            });
        });

        assert(nested == 43);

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

        // Stop should drain pending tasks
        session.stop();
    });

    session.run();

    worker.join();

    assert((values == std::vector<int>{1, 2, 3, 4}));

    std::cout << "All session tests passed\n";

    return 0;
}
