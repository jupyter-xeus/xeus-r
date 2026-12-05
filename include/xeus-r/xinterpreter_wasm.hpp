/***************************************************************************
* Copyright (c) 2023, QuantStack
*                                                                          
* Distributed under the terms of the GNU General Public License v3.                 
*                                                                          
* The full license is in the file LICENSE, distributed with this software. 
****************************************************************************/

#ifndef XEUS_R_INTERPRETER_WASM_HPP
#define XEUS_R_INTERPRETER_WASM_HPP

#include "xinterpreter.hpp"
#include "xeus_r_config.hpp"

#include <emscripten/val.h>
using emval = emscripten::val;


namespace xeus_r {

class wasm_session_owner
{
protected:
    wasm_session_owner()
    {
        m_wasm_session.bind_kernel_thread();
    }

    session m_wasm_session;
};

class XEUS_R_API wasm_interpreter : private wasm_session_owner, public interpreter
{
public:

    wasm_interpreter();
    ~wasm_interpreter() override = default;

    emval m_download_file_function;

protected:
    nl::json shutdown_request_impl(bool restart) override;

};

}

#endif