#define R_NO_REMAP
#define STRICT_R_HEADERS

#include <limits>
#include <cpp11.hpp>

#include "R.h"
#include "Rinternals.h"
#include "R_ext/Rdynload.h"

#include "rtools.hpp"
#include "xeus-r/xinterpreter.hpp"
#include "nlohmann/json.hpp"
#include "xeus/xmessage.hpp"
#include "xeus/xcomm.hpp"
#include "xeus/xlogger.hpp"
#include "xr_safe.hpp"
#include "xr_log.hpp"

#ifdef __EMSCRIPTEN__
#include "xeus-r/xinterpreter_wasm.hpp"
#include <emscripten/val.h>
#include <fstream>
#include <vector>
#include <tuple>
#include <optional>
#endif

#include <string>
#include <utility>
#include <memory>
#include <vector>
#include <stdexcept>
#include <unordered_set>

namespace xeus_r {
namespace routines {
#ifdef __EMSCRIPTEN__

using emval = emscripten::val;

// some adh-hoc error handling helpers
template<class T>
using wrapped_return = std::tuple<
    std::optional<T>, // result
    std::optional<std::string> // error message
>;

// Convert a named character vector to std::map<std::string, std::string>
// when x is NULL we return an empty map
wrapped_return<std::map<std::string, std::string>> namedCharToMap(SEXP x) {
    std::map<std::string, std::string> out;

    if (x == R_NilValue) {
         return {out, std::nullopt};
    }

    if (TYPEOF(x) != STRSXP) {
        return {std::nullopt, "Expected a named character vector but got a " + std::string(Rf_type2char(TYPEOF(x)))};
    }

    cpp11::strings values(x);
    cpp11::sexp nms = values.attr(R_NamesSymbol);
    if (TYPEOF(nms) != STRSXP) {
        return {std::nullopt, "Expected a named character vector but got a vector without names"};
    }

    cpp11::strings keys(nms);

    if (keys.size() != values.size()) {
        return {std::nullopt, "Names and values have different lengths"};
    }

    for (R_xlen_t i = 0; i < values.size(); ++i) {
        auto key = keys[i];
        auto value = values[i];

        if (static_cast<SEXP>(key) == NA_STRING) {
            continue;
        }

        out[static_cast<std::string>(key)] =
            static_cast<SEXP>(value) == NA_STRING
                ? std::string()
                : static_cast<std::string>(value);
    }
    return {out, std::nullopt};
}

// Convert a character string (scalar or vector) to std::string
// if its null return empty string
wrapped_return<std::string> sexpToString(SEXP s) {
    if (s == R_NilValue) return {std::string(), std::nullopt};

    if (TYPEOF(s) != STRSXP) {
        return {std::nullopt, "Expected a character vector but got a " + std::string(Rf_type2char(TYPEOF(s)))};
    }
    cpp11::strings values(s);

    if (values.size() == 0) return {
        std::string(), std::nullopt
    }; // return empty string for empty character vector

    auto str_elt = values[0];

    if (static_cast<SEXP>(str_elt) == NA_STRING) return {std::string(), std::nullopt};

    // Use UTF-8 for consistency
    return {static_cast<std::string>(str_elt), std::nullopt};
}

SEXP xeus_download_file(
    SEXP url,
    SEXP destfile, 
    SEXP method,
    SEXP quiet,
    SEXP mode,
    SEXP cacheOK,
    SEXP extra,
    SEXP headers 
) {
    // Validate logical args
    if (TYPEOF(quiet) != LGLSXP || Rf_length(quiet) < 1)
        return cpp11::as_sexp("'quiet' must be a logical(1)");
    if (TYPEOF(cacheOK) != LGLSXP || Rf_length(cacheOK) < 1)
        return cpp11::as_sexp("'cacheOK' must be a logical(1)");

    // URL
    auto [opt_url_str, opt_url_err] = sexpToString(url);
    if (opt_url_err) {
        return cpp11::as_sexp(opt_url_err->c_str());
    }
    std::string url_str = *opt_url_str;

    // destfile
    auto [opt_destfile_str, opt_destfile_err] = sexpToString(destfile);
    if (opt_destfile_err) {
        return cpp11::as_sexp(opt_destfile_err->c_str());
    }
    std::string destfile_str = *opt_destfile_str;

    // method
    auto [opt_method_str, opt_method_err] = sexpToString(method);
    if (opt_method_err) {
        return cpp11::as_sexp(opt_method_err->c_str());
    }
    std::string method_str = *opt_method_str;

    // quiet
    cpp11::logicals quiet_values(quiet);
    bool quiet_mode = static_cast<bool>(quiet_values[0]);

    // mode
    auto [opt_mode_str, opt_mode_err] = sexpToString(mode);
    if (opt_mode_err) {
        return cpp11::as_sexp(opt_mode_err->c_str());
    }
    std::string mode_str = *opt_mode_str;

    // extra options
    auto [opt_extra_str, opt_extra_err] = sexpToString(extra);
    if (opt_extra_err) {
        return cpp11::as_sexp(opt_extra_err->c_str());
    }
    std::string extra_str = *opt_extra_str;

    // cacheOK?
    cpp11::logicals cache_values(cacheOK);
    bool cache_ok = static_cast<bool>(cache_values[0]);

    // headers as c++map
    auto [opt_headers_map, opt_headers_err] = namedCharToMap(headers);
    if (opt_headers_err) {
        return cpp11::as_sexp(opt_headers_err->c_str());
    }
    std::map<std::string, std::string> headers_map = *opt_headers_map;

    // convert to a javascript object
    emval js_headers = emval::object();
    for (const auto& kv : headers_map) js_headers.set(kv.first, kv.second);

    // get the interpreter signleton as this is holding the js-function
    // we need to call
    auto& wasm_interpreter = static_cast<xeus_r::wasm_interpreter&>(xeus::get_interpreter());

    // call the download file function
    emval result = wasm_interpreter.m_download_file_function(
        url_str, quiet_mode, cache_ok, js_headers
    );
    // check for errors
    if (result["has_error"].as<bool>()) {
        std::string error_msg = result["error_msg"].as<std::string>();
        // instead of throwing an error, we return the error message itself.
        // when there is no error we return null
        return cpp11::as_sexp(error_msg.c_str());
    }
    // no error:
    // convert the ArrayBuffer to a std::vector<uint8_t>
    emval arrayBuffer = result["data"];
    emval js_uint8array = emval::global("Uint8Array").new_(arrayBuffer);
    const size_t length = js_uint8array["length"].as<size_t>();
    std::vector<uint8_t> vec_data(length);

    // Create a JS view *into* C++ memory
    emval cpp_view = emval(emscripten::typed_memory_view(
        length,
        vec_data.data()
    ));
    cpp_view.call<void>("set", js_uint8array);

    // write the data to the file
    bool appending = mode_str.size()>= 1 && mode_str[0] == 'a';
    std::ofstream ofs(destfile_str, std::ios::binary | (appending ? std::ios::app : std::ios::trunc));
    if (!ofs) {
        return cpp11::as_sexp("Failed to open destination file: ");
    }
    ofs.write(reinterpret_cast<const char*>(vec_data.data()), vec_data.size());
    if (!ofs) {
        return cpp11::as_sexp("Failed to write to destination file: ");
    }

    ofs.close();
    if (!ofs) {
        return cpp11::as_sexp("Failed to close destination file: ");
    }

    return R_NilValue; // Return NULL to indicate success
}
#endif

SEXP to_r_json(const nl::json& js)
{
    cpp11::sexp out(cpp11::as_sexp(js.dump(4)));
    out.attr("class") = "json";
    return out;
}

SEXP xeusr_kernel_info_request()
{
    auto* interpreter = get_interpreter();

    auto info = interpreter->get_session().invoke_kernel(
        [interpreter]() {
            return interpreter->kernel_info_request();
        }
    );

    return to_r_json(info);
}

// The code of the cells in the history that xeus keeps, oldest first.
SEXP xeusr_history()
{
    auto* interpreter = get_interpreter();

    auto cells = interpreter->get_session().invoke_kernel(
        [interpreter]() {
            auto history = interpreter->get_history_manager().get_tail(
                std::numeric_limits<int>::max(), true, false
            );

            auto code = nl::json::array();
            for (const auto& entry : history.at("history")) {
                code.push_back(entry.at(2));
            }
            return code;
        }
    );

    return to_r_json(cells);
}

// The header of the request being handled: that of the cell, or of the comm
// message in a comm's handler. It is the parent of what is published.
SEXP xeusr_parent_header()
{
    auto* interpreter = get_interpreter();

    auto header = interpreter->get_session().invoke_kernel(
        [interpreter]() {
            return interpreter->parent_header();
        }
    );

    return to_r_json(header);
}

// Makes a header that of the request being handled, and returns the previous
// one. Queued as what is published is, so that what R published before keeps
// its parent.
SEXP xeusr_exchange_parent_header(SEXP js_header)
{
    auto header = nl::json::parse(cpp11::as_cpp<std::string>(js_header));
    auto* interpreter = get_interpreter();

    auto previous = interpreter->get_session().invoke_kernel(
        [interpreter, header = std::move(header)]() mutable {
            return interpreter->exchange_parent_header(std::move(header));
        }
    );

    return to_r_json(previous);
}

SEXP xeusr_display_data(SEXP js_data, SEXP js_metadata, SEXP js_transient)
{
    auto data = nl::json::parse(cpp11::as_cpp<std::string>(js_data));
    auto metadata = nl::json::parse(cpp11::as_cpp<std::string>(js_metadata));
    auto transient = nl::json::parse(cpp11::as_cpp<std::string>(js_transient));

    auto* interpreter = get_interpreter();

    interpreter->get_session().post_kernel(
        [
            interpreter,
            data = std::move(data),
            metadata = std::move(metadata),
            transient = std::move(transient)
        ]() mutable {
            if (interpreter->is_silent_execution()) {
                return;
            }

            interpreter->display_data(
                std::move(data),
                std::move(metadata),
                std::move(transient)
            );
        }
    );

    return R_NilValue;
}

SEXP xeusr_update_display_data(SEXP js_data, SEXP js_metadata, SEXP js_transient)
{
    auto data = nl::json::parse(cpp11::as_cpp<std::string>(js_data));
    auto metadata = nl::json::parse(cpp11::as_cpp<std::string>(js_metadata));
    auto transient = nl::json::parse(cpp11::as_cpp<std::string>(js_transient));

    auto* interpreter = get_interpreter();

    interpreter->get_session().post_kernel(
        [
            interpreter,
            data = std::move(data),
            metadata = std::move(metadata),
            transient = std::move(transient)
        ]() mutable {
            if (interpreter->is_silent_execution()) {
                return;
            }

            interpreter->update_display_data(
                std::move(data),
                std::move(metadata),
                std::move(transient)
            );
        }
    );

    return R_NilValue;
}

SEXP xeusr_clear_output(SEXP wait_)
{
    bool wait = cpp11::as_cpp<bool>(wait_);

    auto* interpreter = get_interpreter();

    interpreter->get_session().post_kernel(
        [interpreter, wait]() {
            if (!interpreter->is_silent_execution()) {
                interpreter->clear_output(wait);
            }
        }
    );

    return R_NilValue;
}

SEXP xeusr_is_complete_request(SEXP code_)
{
    auto code = cpp11::as_cpp<std::string>(code_);

    return to_r_json(
        xeus_r::get_interpreter()->is_complete_request(code)
    );
}

// Writes a line to the kernel's log (src/xr_log.hpp). The level is
// checked in R (src/r/log.R). Returns whether it was written.
SEXP xeusr_log(SEXP level_, SEXP msg_) {
    std::string level = cpp11::as_cpp<std::string>(level_);
    std::string msg = cpp11::as_cpp<std::string>(msg_);

    const bool written = xeus_r::log::write(level, msg);

    return Rf_ScalarLogical(written ? TRUE : FALSE);
}

// Calls `fn`, an R function without arguments, so that it can only return:
// under R_ToplevelExec, the restarts and calling handlers established
// outside are not available to it, and an error or a jump in it stops
// here instead of leaving the caller. The stack is still in place, for
// sys.calls() and the like. Returns TRUE if `fn` returned, FALSE otherwise.
//
// The kernel calls packages' handlers of errors with it: they observe the
// error, and must not leave R's error handling.
SEXP xeusr_call_observer(SEXP fn) {
    if (!Rf_isFunction(fn)) {
        throw std::invalid_argument("`fn` must be a function");
    }

    const r::suspended_stepping suspended;

    Rboolean returned = R_ToplevelExec(
        [](void* data) {
            // Only R's API here: a jump out of Rf_eval() unwinds no C++
            // frame, and R_ToplevelExec() restores the protection stack.
            SEXP call = PROTECT(Rf_lang1(static_cast<SEXP>(data)));
            Rf_eval(call, R_GlobalEnv);
            UNPROTECT(1);
        },
        fn
    );

    return Rf_ScalarLogical(returned ? TRUE : FALSE);
}

namespace {
enum comm_handler_index {
    MESSAGE_HANDLER = 0,
    CLOSE_HANDLER = 1,
    HANDLER_COUNT = 2
};

// Workaround for xeus target lifetime management:
// xcomm holds a non-owning pointer to its xtarget.
//
// Keep unregistered targets alive until kernel teardown,
// but prevent the creation of new comms against them.
//
// Accessed exclusively from the kernel thread.
std::unordered_set<std::string> unregistered_targets;

class comm_callback_state {
public:
    void set_handlers(SEXP handlers) noexcept {
        m_handlers = handlers;
    }

    SEXP get_handler(comm_handler_index index) const {
        if (m_handlers == nullptr) {
            return R_NilValue;
        }

        return VECTOR_ELT(m_handlers, index);
    }

    void invalidate() noexcept {
        m_handlers = nullptr;
    }

    // Whether either side closed the comm. Accessed only on the kernel
    // thread.
    bool closed() const noexcept {
        return m_closed;
    }

    void mark_closed() noexcept {
        m_closed = true;
    }

private:
    SEXP m_handlers = nullptr;
    bool m_closed = false;
};

class comm_handle {
public:
    comm_handle(
        xeus_r::session& session,
        std::unique_ptr<xeus::xcomm> comm,
        std::shared_ptr<comm_callback_state> callbacks,
        SEXP handlers
    )
        : m_session(session),
          m_comm(std::move(comm)),
          m_callbacks(std::move(callbacks))
    {
        m_callbacks->set_handlers(handlers);
    }

    comm_handle(const comm_handle&) = delete;
    comm_handle& operator=(const comm_handle&) = delete;

    xeus::xcomm& get() noexcept {
        return *m_comm;
    }

    std::shared_ptr<comm_callback_state> callbacks() const {
        return m_callbacks;
    }

    void dispose() {
        m_callbacks->invalidate();

        if (!m_comm) {
            return;
        }

        auto* comm = m_comm.get();

        m_session.defer_kernel([comm]() {
            delete comm;
        });

        m_comm.release();
    }

private:
    xeus_r::session& m_session;
    std::unique_ptr<xeus::xcomm> m_comm;
    std::shared_ptr<comm_callback_state> m_callbacks;
};

void comm_finalizer(SEXP xp) {
    auto* handle = static_cast<comm_handle*>(
        R_ExternalPtrAddr(xp)
    );

    if (handle == nullptr) {
        return;
    }

    try {
        handle->dispose();
    } catch (...) {
        // Retain ownership if scheduling failed.
        return;
    }

    R_ClearExternalPtr(xp);

    delete handle;
}

cpp11::sexp
make_message_external_ptr(xeus::xmessage&& message) {
    auto ptr = std::make_unique<xeus::xmessage>(
        std::move(message)
    );

    cpp11::external_pointer<xeus::xmessage> xp(ptr.get());
    ptr.release();

    return cpp11::sexp(static_cast<SEXP>(xp));
}

class Comm_Message_handler {
public:
    Comm_Message_handler(
        std::shared_ptr<comm_callback_state> callbacks,
        comm_handler_index index
    )
        : m_callbacks(std::move(callbacks)),
          m_index(index)
    {
    }

    // Called on the kernel thread.
    void operator()(xeus::xmessage message)
    {
        if (m_index == CLOSE_HANDLER) {
            // The comm manager unregisters the comm after this handler.
            m_callbacks->mark_closed();
        }

        auto* interpreter = get_interpreter();
        interpreter::request_scope scope(*interpreter, message);

        interpreter->get_session().invoke(
            [
                callbacks = m_callbacks,
                index = m_index,
                message = std::move(message)
            ]() mutable {
                r::safe_execute([&]() {
                    SEXP handler = callbacks->get_handler(index);

                    if (handler == R_NilValue) {
                        return;
                    }

                    cpp11::function callback(handler);

                    auto xptr_message = make_message_external_ptr(
                        std::move(message)
                    );

                    auto msg = r::new_runtime_r6(
                        "Message", xptr_message
                    );

                    callback(msg);
                });
            }
        );
    }

private:
    std::shared_ptr<comm_callback_state> m_callbacks;
    comm_handler_index m_index;
};

// The state of a new comm, created on the kernel thread with it, so that a
// comm_close from the frontend marks it closed, whether R handles it or not.
std::shared_ptr<comm_callback_state> track_comm(xeus::xcomm& comm) {
    auto callbacks = std::make_shared<comm_callback_state>();
    comm.on_close(Comm_Message_handler(callbacks, CLOSE_HANDLER));
    return callbacks;
}

cpp11::sexp make_comm_external_ptr(
    std::unique_ptr<xeus::xcomm> comm,
    std::shared_ptr<comm_callback_state> callbacks
) {
    cpp11::writable::list handlers(HANDLER_COUNT);

    cpp11::sexp xp(
        cpp11::safe[R_MakeExternalPtr](
            nullptr,
            R_NilValue,
            handlers
        )
    );

    cpp11::safe[R_RegisterCFinalizerEx](
        xp,
        comm_finalizer,
        TRUE
    );

    R_SetExternalPtrAddr(
        xp,
        new comm_handle(
            get_interpreter()->get_session(),
            std::move(comm),
            std::move(callbacks),
            handlers
        )
    );

    return xp;
}

comm_handle& get_comm_handle(SEXP xp) {
    cpp11::external_pointer<comm_handle> handle(xp);

    if (handle.get() == nullptr) {
        cpp11::stop("Invalid comm external pointer");
    }

    return *handle;
}

xeus::xcomm& get_comm(SEXP xp) {
    return get_comm_handle(xp).get();
}
}

SEXP CommManager__register_target(SEXP name_) {
    std::string name = cpp11::as_cpp<std::string>(name_);

    auto* interpreter = get_interpreter();

    auto callback = [interpreter, name](
        xeus::xcomm&& comm,
        xeus::xmessage request
    ) {
        if (unregistered_targets.count(name)) {
            // Work around the uninitialized m_moved_from member in xeus 6.2.0.
            // until https://github.com/jupyter-xeus/xeus/pull/469
            xeus::xcomm rejected_comm(std::move(comm));

            rejected_comm.close(
                nl::json::object(),
                nl::json::object(),
                {}
            );
            return;
        }
        auto owned_comm = std::make_unique<xeus::xcomm>(std::move(comm));
        auto callbacks = track_comm(*owned_comm);
        interpreter::request_scope scope(*interpreter, request);

        interpreter->get_session().invoke(
            [
                comm = std::move(owned_comm),
                callbacks = std::move(callbacks),
                request = std::move(request)
            ]() mutable {
                r::safe_execute([&]() {
                    auto xp_comm = make_comm_external_ptr(
                        std::move(comm),
                        std::move(callbacks)
                    );
                    auto r6_comm = r::new_runtime_r6("Comm", xp_comm);

                    // request
                    auto xptr_request = make_message_external_ptr(
                        std::move(request)
                    );

                    auto r6_request = r::new_runtime_r6(
                        "Message", xptr_request
                    );

                    // callback
                    r::invoke_runtime_fn(
                        ".CommManager__register_target_callback",
                        r6_comm,
                        r6_request
                    );
                });
            }
        );
    };

    interpreter->get_session().invoke_kernel(
        [
            interpreter,
            name = std::move(name),
            callback = std::move(callback)
        ]() {

            auto& manager = interpreter->comm_manager();

            // Keep the native target and its dispatcher stable.
            // R resolves the current callback at invocation time.
            if (!manager.target(name)) {
                manager.register_comm_target(name, callback);
            }

            unregistered_targets.erase(name);
        }
    );

    return R_NilValue;
}

SEXP CommManager__unregister_target(SEXP name_) {
    std::string name = cpp11::as_cpp<std::string>(name_);

    auto* interpreter = get_interpreter();

    interpreter->get_session().invoke_kernel(
        [interpreter, name = std::move(name)]() {
            // Do not destroy the native xtarget: surviving
            // xcomm instances may still reference it.
            if (interpreter->comm_manager().target(name)) {
                unregistered_targets.insert(name);
            }
        }
    );

    return R_NilValue;
}

SEXP CommManager__new_comm(
    SEXP target_name_,
    SEXP s_description
) {
    std::string target_name = cpp11::as_cpp<std::string>(target_name_);

    auto* interpreter = get_interpreter();

    using new_comm_t = std::pair<
        std::unique_ptr<xeus::xcomm>,
        std::shared_ptr<comm_callback_state>
    >;

    auto comm = interpreter->get_session().invoke_kernel(
        [
            interpreter,
            target_name = std::move(target_name)
        ]() -> new_comm_t {
            // Reject logically unregistered targets.
            if (unregistered_targets.count(target_name)) {
                return {};
            }

            auto target = interpreter->comm_manager().target(
                target_name
            );

            if (target == nullptr) {
                return {};
            }

            // Work around the uninitialized m_moved_from member in xeus 6.2.0.
            // The move constructor explicitly initializes it.
            auto comm = std::make_unique<xeus::xcomm>(
                xeus::xcomm(target, xeus::new_xguid())
            );
            auto callbacks = track_comm(*comm);

            return {std::move(comm), std::move(callbacks)};
        }
    );

    if (!comm.first) {
        return R_NilValue;
    }

    cpp11::sexp xp_comm(
        make_comm_external_ptr(
            std::move(comm.first),
            std::move(comm.second)
        )
    );

    return r::new_runtime_r6("Comm", xp_comm, s_description);
}

SEXP CommManager__get_comm_info(SEXP target_name_) {
    bool keep_all = target_name_ == R_NilValue;

    std::string target_name(
        keep_all ? "" : cpp11::as_cpp<std::string>(target_name_)
    );

    auto* interpreter = get_interpreter();

    auto comms = interpreter->get_session().invoke_kernel(
        [
            interpreter,
            keep_all,
            target_name = std::move(target_name)
        ]() {
            std::vector<
                std::pair<std::string, std::string>
            > result;

            const auto& comms =
                interpreter->comm_manager().comms();

            result.reserve(comms.size());

            for (const auto& entry : comms) {
                const auto& name =
                    entry.second->target().name();

                if (keep_all || target_name == name) {
                    result.emplace_back(entry.first, name);
                }
            }

            return result;
        }
    );

    R_xlen_t size = static_cast<R_xlen_t>(comms.size());

    cpp11::writable::list info(size);
    cpp11::writable::strings info_names(size);

    for (R_xlen_t i = 0; i < size; ++i) {
        const auto& entry = comms[i];

        cpp11::writable::strings x({entry.second});
        x.names() = {"target_name"};

        info[i] = x;
        info_names[i] = entry.first;
    }

    info.names() = info_names;

    return info;
}

SEXP Comm__id(SEXP xp_comm) {
    auto* comm = &get_comm(xp_comm);

    auto id = get_interpreter()->get_session().invoke_kernel(
        [comm]() {
            return std::string(comm->id().c_str());
        }
    );

    return cpp11::as_sexp(id);
}

SEXP Comm__target_name(SEXP xp_comm) {
    auto* comm = &get_comm(xp_comm);

    auto name = get_interpreter()->get_session().invoke_kernel(
        [comm]() {
            return std::string(comm->target().name());
        }
    );

    return cpp11::as_sexp(name);
}
namespace {
xeus::buffer_sequence to_buffer_sequence(SEXP r_buffers) {
    xeus::buffer_sequence out;

    if (r_buffers == R_NilValue) {
        return out;
    }

    cpp11::list buffers(r_buffers);
    out.reserve(buffers.size());

    for (SEXP buffer : buffers) {
        cpp11::raws raw(buffer);

        if (raw.size() == 0) {
            out.emplace_back();
        } else {
            const auto* data = RAW_RO(raw);
            out.emplace_back(data, data + raw.size());
        }
    }
    return out;
}
}

namespace {
enum class comm_message_type { open, message, close };

// Publishes a comm message on the kernel thread, unless either side has
// closed the comm. Returns whether it was published.
SEXP comm_publish(
    comm_message_type type,
    SEXP xp_comm,
    SEXP js_metadata,
    SEXP js_data,
    SEXP r_buffers
) {
    auto metadata = nl::json::parse(
        cpp11::as_cpp<std::string>(js_metadata)
    );

    auto data = nl::json::parse(
        cpp11::as_cpp<std::string>(js_data)
    );

    auto buffers = to_buffer_sequence(r_buffers);
    auto& handle = get_comm_handle(xp_comm);
    auto* comm = &handle.get();

    bool published = get_interpreter()->get_session().invoke_kernel(
        [
            type,
            comm,
            callbacks = handle.callbacks(),
            metadata = std::move(metadata),
            data = std::move(data),
            buffers = std::move(buffers)
        ]() mutable {
            if (callbacks->closed()) {
                return false;
            }

            switch (type) {
            case comm_message_type::open:
                comm->open(metadata, data, std::move(buffers));
                break;
            case comm_message_type::message:
                comm->send(metadata, data, std::move(buffers));
                break;
            case comm_message_type::close:
                comm->close(metadata, data, std::move(buffers));
                callbacks->mark_closed();

                // xcomm::close() only publishes comm_close. Unregister the
                // comm, as the comm manager does when the frontend closes
                // it, so that comm_info no longer lists it. The xcomm lives
                // on until R releases it.
                comm->target().unregister_comm(comm->id());
                break;
            }

            return true;
        }
    );

    return cpp11::as_sexp(published);
}
}

SEXP Comm__open(
    SEXP xp_comm,
    SEXP js_metadata,
    SEXP js_data,
    SEXP r_buffers
) {
    return comm_publish(
        comm_message_type::open, xp_comm, js_metadata, js_data, r_buffers
    );
}

SEXP Comm__close(
    SEXP xp_comm,
    SEXP js_metadata,
    SEXP js_data,
    SEXP r_buffers
) {
    return comm_publish(
        comm_message_type::close, xp_comm, js_metadata, js_data, r_buffers
    );
}

SEXP Comm__send(
    SEXP xp_comm,
    SEXP js_metadata,
    SEXP js_data,
    SEXP r_buffers
) {
    return comm_publish(
        comm_message_type::message, xp_comm, js_metadata, js_data, r_buffers
    );
}

SEXP Comm__on_message(SEXP xp_comm, SEXP handler) {
    auto& handle = get_comm_handle(xp_comm);
    auto* comm = &handle.get();

    get_interpreter()->get_session().invoke_kernel(
        [
            comm,
            callback = Comm_Message_handler(
                handle.callbacks(),
                MESSAGE_HANDLER
            )
        ]() {
            comm->on_message(callback);
        }
    );

    SET_VECTOR_ELT(
        R_ExternalPtrProtected(xp_comm),
        MESSAGE_HANDLER,
        handler
    );

    return R_NilValue;
}

SEXP Comm__on_close(SEXP xp_comm, SEXP handler) {
    // Validates the comm. Its native close handler, installed when it was
    // created (track_comm()), calls this one.
    get_comm_handle(xp_comm);

    SET_VECTOR_ELT(
        R_ExternalPtrProtected(xp_comm),
        CLOSE_HANDLER,
        handler
    );

    return R_NilValue;
}

SEXP Message__get_content(SEXP xptr_msg) {
    cpp11::external_pointer<xeus::xmessage> msg(xptr_msg);
    return to_r_json(msg->content());
}

SEXP Message__get_header(SEXP xptr_msg) {
    cpp11::external_pointer<xeus::xmessage> msg(xptr_msg);
    return to_r_json(msg->header());
}

SEXP Message__get_parent_header(SEXP xptr_msg) {
    cpp11::external_pointer<xeus::xmessage> msg(xptr_msg);
    return to_r_json(msg->parent_header());
}

SEXP Message__get_metadata(SEXP xptr_msg) {
    cpp11::external_pointer<xeus::xmessage> msg(xptr_msg);
    return to_r_json(msg->metadata());
}

SEXP Message__get_buffers(SEXP xptr_msg) {
    cpp11::external_pointer<xeus::xmessage> msg(xptr_msg);

    const auto& bufs = msg->buffers();
    cpp11::writable::list out(bufs.size());

    for (size_t i = 0; i < bufs.size(); ++i) {
        cpp11::writable::raws raw(bufs[i].size());

        if (!bufs[i].empty()) {
            std::memcpy(
                RAW(raw),
                bufs[i].data(),
                bufs[i].size()
            );
        }

        out[i] = raw;
    }

    return out;
}
}

#if defined(__clang__)
    #pragma clang diagnostic push
    #pragma clang diagnostic ignored "-Wcast-function-type-mismatch"
#elif defined(__GNUC__)
    #pragma GCC diagnostic push
    #pragma GCC diagnostic ignored "-Wcast-function-type"
#endif
namespace {

template <auto Function>
R_CallMethodDef call_method(const char* name)
{
    return {
        name,
        reinterpret_cast<DL_FUNC>(r::safe_native_call<Function>),
        r::native_call_arity<Function>
    };
}

}

#define XEUSR_CALL_METHOD(fn) \
    call_method<routines::fn>(#fn)


void register_r_routines()
{
    DllInfo *info = R_getEmbeddingDllInfo();

    static const R_CallMethodDef callMethods[]  = {
        XEUSR_CALL_METHOD(xeusr_kernel_info_request),
        XEUSR_CALL_METHOD(xeusr_history),
        XEUSR_CALL_METHOD(xeusr_parent_header),
        XEUSR_CALL_METHOD(xeusr_exchange_parent_header),
        XEUSR_CALL_METHOD(xeusr_display_data),
        XEUSR_CALL_METHOD(xeusr_update_display_data),
        XEUSR_CALL_METHOD(xeusr_clear_output),
        XEUSR_CALL_METHOD(xeusr_is_complete_request),
        XEUSR_CALL_METHOD(xeusr_log),
        XEUSR_CALL_METHOD(xeusr_call_observer),
        
        // CommManager
        XEUSR_CALL_METHOD(CommManager__register_target),
        XEUSR_CALL_METHOD(CommManager__unregister_target),
        XEUSR_CALL_METHOD(CommManager__new_comm),
        XEUSR_CALL_METHOD(CommManager__get_comm_info),
        
        // Comm
        XEUSR_CALL_METHOD(Comm__id),
        XEUSR_CALL_METHOD(Comm__target_name),
        XEUSR_CALL_METHOD(Comm__open),
        XEUSR_CALL_METHOD(Comm__close),
        XEUSR_CALL_METHOD(Comm__send),
        XEUSR_CALL_METHOD(Comm__on_close),
        XEUSR_CALL_METHOD(Comm__on_message),

        // Message aka xeus::xmessage
        XEUSR_CALL_METHOD(Message__get_content),
        XEUSR_CALL_METHOD(Message__get_header),
        XEUSR_CALL_METHOD(Message__get_parent_header),
        XEUSR_CALL_METHOD(Message__get_metadata),
        XEUSR_CALL_METHOD(Message__get_buffers),

        // lite methods / polyfills
        #ifdef __EMSCRIPTEN__
        XEUSR_CALL_METHOD(xeus_download_file),
        #endif

        {nullptr, nullptr, 0}
    };

    R_registerRoutines(
        info, nullptr, callMethods, nullptr, nullptr
    );
}

#undef XEUSR_CALL_METHOD
#if defined(__clang__)
    #pragma clang diagnostic pop
#elif defined(__GNUC__)
    #pragma GCC diagnostic pop
#endif
}
