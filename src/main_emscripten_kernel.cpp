/***************************************************************************
 * Copyright (c) 2023, QuantStack
 *
 * Distributed under the terms of the GNU General Public License v3.
 *
 * The full license is in the file LICENSE, distributed with this software.
 ****************************************************************************/

#include <utility>

#include <emscripten/bind.h>

#include <xeus/xembind.hpp>

#include "xeus-r/xinterpreter_wasm.hpp"

namespace
{
    void notify_listener(
        xeus::xserver_emscripten& server,
        emscripten::val message
    )
    {
        server.js_notify_listener(std::move(message));

        auto* interpreter = xeus_r::get_interpreter();

        if (interpreter != nullptr)
        {
            interpreter->get_session().drain_kernel();
        }
    }
}

EMSCRIPTEN_BINDINGS(my_module)
{
    namespace ems = emscripten;

    // Register the server with a post-dispatch cleanup boundary.
    ems::class_<xeus::xserver>("xserver");

    ems::class_<
        xeus::xserver_emscripten,
        ems::base<xeus::xserver>
    >("xserver_emscripten")
        .function("notify_listener", &notify_listener);

    using interpreter_type = xeus_r::wasm_interpreter;

    xeus::export_kernel<interpreter_type>("xkernel");
}