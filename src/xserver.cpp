/***************************************************************************
* Copyright (c) 2016, Johan Mabille, Sylvain Corlay, Martin Renou            *
* Copyright (c) 2016, QuantStack                                            *
*                                                                          *
* Distributed under the terms of the BSD 3-Clause License.                  *
*                                                                          *
* The full license is in the file LICENSE, distributed with this software.  *
****************************************************************************/

#include <utility>

#include "xeus-r/xserver.hpp"
#include "xr_mainloop.hpp"

namespace
{
    // While no request comes, the kernel wakes this often to run R's
    // event handlers.
    constexpr long idle_poll_ms = 20;
}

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
            auto msg = poll_channels(idle_poll_ms);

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

            if (!msg && !is_stopped())
            {
                r::run_event_handlers(m_session);
                m_session.drain_kernel();
            }
        }

        stop_channels();
    }

    void server::stop_impl()
    {
        set_request_stop(true);
    }
}
