/***************************************************************************
* Copyright (c) 2023, QuantStack
*                                                                          
* Distributed under the terms of the GNU General Public License v3.                 
*                                                                          
* The full license is in the file LICENSE, distributed with this software. 
****************************************************************************/


#ifndef XEUS_R_INTERPRETER_HPP
#define XEUS_R_INTERPRETER_HPP

#include <string>
#include <memory>
#include <sstream>
#include <type_traits>

#ifdef __GNUC__
    #pragma GCC diagnostic push
    #pragma GCC diagnostic ignored "-Wattributes"
#endif

#include "nlohmann/json.hpp"

#include "xeus_r_config.hpp"
#include "xeus/xinterpreter.hpp"
#include "xeus/xmessage.hpp"
#include "xeus/xrequest_context.hpp"

#include "xsession.hpp"

namespace nl = nlohmann;

namespace xeus_r
{
    class XEUS_R_API interpreter : public xeus::xinterpreter
    {
    public:
        interpreter() = delete;
        interpreter(int argc, char* argv[], session& session);
        ~interpreter() override;

        std::stringstream capture_stream;

        void write_console(std::string output, int otype);

        // Shows what is written to the process's stdout and stderr in the
        // cell that is running (src/xr_process_output.hpp).
        void capture_process_output();
        std::string read_console(const std::string& prompt);

        session& get_session() noexcept
        {
            return m_session;
        }

        void shutdown_r();

        // Read on the kernel thread when publishing request output.
        bool is_silent_execution() const noexcept
        {
            return m_silent_execution;
        }

        // Kernel thread: makes `message` the request being handled until the
        // scope ends, so that what is published meanwhile has it as parent.
        // xeus does so for execute requests only: without it, the output of
        // a comm's handler would belong to the last cell that ran.
        class request_scope
        {
        public:
            request_scope(interpreter& self, const xeus::xmessage& message)
                : m_self(self),
                  m_previous(self.m_request_context)
            {
                self.m_request_context = xeus::xrequest_context(
                    message.header(),
                    message.identities()
                );
            }

            ~request_scope()
            {
                m_self.m_request_context = std::move(m_previous);
            }

            request_scope(const request_scope&) = delete;
            request_scope& operator=(const request_scope&) = delete;

        private:
            interpreter& m_self;
            xeus::xrequest_context m_previous;
        };

        // Kernel thread: makes `header` that of the request being handled,
        // for what is published from then on, and returns the previous one.
        nl::json exchange_parent_header(nl::json header)
        {
            nl::json previous = m_request_context.header();
            m_request_context = xeus::xrequest_context(
                std::move(header),
                m_request_context.id()
            );
            return previous;
        }

    protected:

        void configure_impl() override;

        void execute_request_impl(
            send_reply_callback cb,
            int execution_counter,
            const std::string& code,
            xeus::execute_request_config config,
            nl::json user_expressions
        ) override;

        nl::json complete_request_impl(const std::string& code, int cursor_pos) override;

        nl::json inspect_request_impl(const std::string& code,
                                      int cursor_pos,
                                      int detail_level) override;

        nl::json is_complete_request_impl(const std::string& code) override;

        nl::json kernel_info_request_impl() override;

        nl::json shutdown_request_impl(bool restart) override;

        nl::json interrupt_request_impl() override;

    private:
        void set_request_context(xeus::xrequest_context context) override
        {
            m_request_context = std::move(context);
        }

        const xeus::xrequest_context& get_request_context() const noexcept override
        {
            return m_request_context;
        }

        session& m_session;
        xeus::xrequest_context m_request_context;

        template <class F>
        auto invoke_r(F&& f) -> std::invoke_result_t<F>;

        nl::json evaluate_user_expressions(const nl::json& expressions);

        bool m_r_shutdown = false;
        bool m_silent_execution = false;

    };

    interpreter* get_interpreter();
    void register_r_routines();
}

#ifdef __GNUC__
    #pragma GCC diagnostic pop
#endif

#endif
