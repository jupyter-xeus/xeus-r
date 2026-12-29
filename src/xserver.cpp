/***************************************************************************
* Copyright (c) 2016, Johan Mabille, Sylvain Corlay, Martin Renou            *
* Copyright (c) 2016, QuantStack                                            *
*                                                                          *
* Distributed under the terms of the BSD 3-Clause License.                  *
*                                                                          *
* The full license is in the file LICENSE, distributed with this software.  *
****************************************************************************/

#include <chrono>
#include <thread>
#include <utility>

#include "xeus-r/xserver.hpp"

namespace xeus_r
{
    server::server(
        xeus::xcontext& context,
        const xeus::xconfiguration& config,
        nl::json::error_handler_t eh,
        session& session
    )
        : xeus::xserver_zmq(context, config, eh)
        , m_session(session)
    {
    }

    void server::start_impl(xeus::xpub_message msg)
    {
        start_publisher_thread();
        start_heartbeat_thread();

        publish(std::move(msg), xeus::channel::SHELL);

        m_session.drain_kernel();

        while (!is_stopped())
        {
            auto msg = poll_channels(-1);

            if (msg)
            {
                if (msg.value().second == xeus::channel::SHELL)
                {
                    notify_shell_listener(
                        std::move(msg.value().first)
                    );
                }
                else
                {
                    notify_control_listener(
                        std::move(msg.value().first)
                    );
                }
            }

            // All request handlers have returned.
            // Native objects can now be safely destroyed.
            m_session.drain_kernel();

            // The requests that wait get no reply: R is gone.
            if (m_session.end_requested())
            {
                // xeus-zmq's publisher thread drops the messages it has not
                // sent when it stops, usually the idle status of the last
                // request, and doesn't say when it has sent them.
                std::this_thread::sleep_for(std::chrono::milliseconds(100));

                set_request_stop(true);
            }
        }

        stop_channels();
    }

    void server::stop_impl()
    {
        set_request_stop(true);
    }
}
