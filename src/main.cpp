/***************************************************************************
* Copyright (c) 2023, QuantStack
*                                                                          
* Distributed under the terms of the GNU General Public License v3.                 
*                                                                          
* The full license is in the file LICENSE, distributed with this software. 
****************************************************************************/


#include <exception>
#include <filesystem>
#include <memory>
#include <optional>
#include <thread>
#include <cstdlib>
#include <iostream>
#include <vector>
#include <string>
#include <stdexcept>
#include <utility>

#include <signal.h>

#ifdef __GNUC__
#ifndef XEUS_R_EMSCRIPTEN_WASM_BUILD
#include <execinfo.h>
#endif
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#endif

#include "xeus/xkernel.hpp"
#include "xeus/xkernel_configuration.hpp"
#include "xeus/xhelper.hpp"

#include "xeus-zmq/xzmq_context.hpp"
#include "xeus-zmq/xserver_zmq.hpp"

#include "xeus-r/xinterpreter.hpp"
#include "xeus-r/xeus_r_config.hpp"
#include "xeus-r/xsession.hpp"
#include "xeus-r/xserver.hpp"

#include "xr_mainloop.hpp"

#if defined(__GNUC__) && !defined(XEUS_R_EMSCRIPTEN_WASM_BUILD)
void handler(int sig)
{
    void* array[10];

    // get void*'s for all entries on the stack
    size_t size = backtrace(array, 10);

    // print out all the frames to stderr
    fprintf(stderr, "Error: signal %d:\n", sig);
    backtrace_symbols_fd(array, size, STDERR_FILENO);
    exit(1);
}
#endif

void stop_handler(int /*sig*/)
{
    exit(0);
}

std::unique_ptr<xeus::xlogger> make_file_logger(xeus::xlogger::level log_level) {
    auto logfile = std::getenv("JUPYTER_LOGFILE");
    if (logfile == nullptr) {
        return nullptr;
    }

    return xeus::make_file_logger(log_level, logfile);
}

void run_kernel(
    xeus_r::session& session,
    std::unique_ptr<xeus_r::interpreter> interpreter,
    const std::string& connection_filename,
    const std::optional<xeus::xconfiguration>& connection
)
{
    session.bind_kernel_thread();

    auto make_server = [&session](
        xeus::xcontext& context,
        const xeus::xconfiguration& config,
        nl::json::error_handler_t eh
    ) -> std::unique_ptr<xeus::xserver>
    {
        return std::make_unique<xeus_r::server>(
            context,
            config,
            eh,
            session
        );
    };

    auto context = xeus::make_zmq_context();

    auto start = [&](xeus::xkernel& kernel) {
        std::exception_ptr error;

        try {
            kernel.start();
        } catch (...) {
            error = std::current_exception();
        }

        try {
            session.drain_kernel();
        } catch (...) {
            if (!error) {
                error = std::current_exception();
            }
        }

        if (error) {
            std::rethrow_exception(error);
        }
    };

    if (connection)
    {
        auto hist =
            xeus::make_in_memory_history_manager();

        auto logger = xeus::make_console_logger(
            xeus::xlogger::full,
            make_file_logger(xeus::xlogger::full)
        );

        std::clog << "Instantiating kernel" << std::endl;

        xeus::xkernel kernel(
            *connection,
            xeus::get_user_name(),
            std::move(context),
            std::move(interpreter),
            make_server,
            std::move(hist),
            std::move(logger)
        );

        std::cout <<
            "Starting xr kernel...\n\n"
            "If you want to connect to this kernel "
            "from another client, you can use the "
            + connection_filename + " file."
            << std::endl;

        start(kernel);
    }
    else
    {
        xeus::xkernel kernel(
            xeus::get_user_name(),
            std::move(context),
            std::move(interpreter),
            make_server
        );

        const auto& config = kernel.get_config();

        std::cout
            << xeus::get_start_message(config)
            << std::endl;

        start(kernel);
    }
}

int main(int argc, char* argv[]) try
{
    if (xeus::should_print_version(argc, argv))
    {
        std::clog << "xr " << XEUS_R_VERSION  << std::endl;
        return 0;
    }

#ifndef _WIN32
    const char* r_home = std::getenv("R_HOME");
    if (r_home == nullptr || *r_home == '\0')
    {
        throw std::runtime_error(
            "R_HOME is unset or empty. Set it to the R installation directory "
            "(for example, export R_HOME=\"$(R RHOME)\")."
        );
    }

    std::error_code error;
    if (!std::filesystem::is_regular_file(
            std::filesystem::path(r_home) / "etc" / "Renviron", error))
    {
        throw std::runtime_error(
            "R_HOME='" + std::string(r_home)
            + "' does not contain etc/Renviron. Set R_HOME to the R installation "
              "directory (for example, export R_HOME=\"$(R RHOME)\")."
        );
    }
#endif

    // If we are called from the Jupyter launcher, silence all logging. This
    // is important for a JupyterHub configured with cleanup_servers = False:
    // Upon restart, spawned single-user servers keep running but without the
    // std* streams. When a user then tries to start a new kernel, xr
    // will get a SIGPIPE and exit.
    if (std::getenv("JPY_PARENT_PID") != NULL)
    {
        std::clog.setstate(std::ios_base::failbit);
    }

    // Registering SIGSEGV handler
#ifdef __GNUC__
    std::clog << "registering handler for SIGSEGV" << std::endl;
    signal(SIGSEGV, handler);

    // Registering SIGINT and SIGKILL handlers
    signal(SIGKILL, stop_handler);
#endif
    signal(SIGINT, stop_handler);

    // extract_filename edits its arguments in place. Keep the original
    // arguments available to R's commandArgs().
    std::vector<char*> kernel_argv(argv, argv + argc + 1);
    int kernel_argc = argc;
    const std::string connection_filename =
        xeus::extract_filename(kernel_argc, kernel_argv.data());
    std::optional<xeus::xconfiguration> connection;
    if (!connection_filename.empty())
    {
        try {
            connection = xeus::load_configuration(connection_filename);
        } catch (const std::exception& e) {
            throw std::runtime_error(
                "Could not load Jupyter connection file '" + connection_filename
                + "': " + e.what()
            );
        }
    }

    xeus_r::session session;

    auto interpreter = std::make_unique<xeus_r::interpreter>(
        argc, argv, session
    );

    interpreter->capture_process_output();

    std::exception_ptr kernel_error;

    std::thread kernel_thread([&]() {
        try {
            run_kernel(
                session,
                std::move(interpreter),
                connection_filename,
                connection
            );
        } catch (...) {
            kernel_error = std::current_exception();
        }

        session.stop();
    });

    xeus_r::r::run_native_mainloop(
        session,
        kernel_thread,
        kernel_error
    );
} catch (const std::exception& e) {
    std::cerr << "xr: " << e.what() << std::endl;
    return EXIT_FAILURE;
} catch (...) {
    std::cerr << "xr: unknown exception" << std::endl;
    return EXIT_FAILURE;
}
