#ifndef XEUS_R_XSERVER_HPP
#define XEUS_R_XSERVER_HPP

#include "xeus-zmq/xserver_zmq.hpp"
#include "xeus-r/xsession.hpp"

namespace xeus_r
{
    class server final : public xeus::xserver_zmq
    {
    public:

        server(
            xeus::xcontext& context,
            const xeus::xconfiguration& config,
            nl::json::error_handler_t eh,
            session& session
        );

        ~server() override = default;

    private:

        void start_impl(xeus::xpub_message msg) override;
        void stop_impl() override;

        session& m_session;
    };
}

#endif