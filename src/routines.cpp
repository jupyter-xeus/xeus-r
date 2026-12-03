#define R_NO_REMAP

#include "R.h"
#include "Rinternals.h"
#include "R_ext/Rdynload.h"

#include "rtools.hpp"
#include "xeus-r/xinterpreter.hpp"
#include "nlohmann/json.hpp"
#include "xeus/xmessage.hpp"
#include "xeus/xcomm.hpp"
#include "xeus/xlogger.hpp"
#include "xeus-r/xr_safe.hpp"

#ifdef EMSCRIPTEN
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
#include <unordered_set>
#include <cstdio>

namespace xeus_r {
namespace routines {


#ifdef EMSCRIPTEN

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

    if (Rf_isNull(x)){
         return {out, std::nullopt};
    }

    if (TYPEOF(x) != STRSXP) {
        return {std::nullopt, "Expected a named character vector but got a " + std::string(Rf_type2char(TYPEOF(x)))};
    }

    SEXP nms = Rf_getAttrib(x, R_NamesSymbol);
    if (Rf_isNull(nms) || TYPEOF(nms) != STRSXP) {
        return {std::nullopt, "Expected a named character vector but got a vector without names"};
    }

    int n = Rf_length(x);
    if (Rf_length(nms) != n) {
        return {std::nullopt, "Names and values have different lengths"};
    }

    for (int i = 0; i < n; ++i) {
        SEXP k = STRING_ELT(nms, i);
        SEXP v = STRING_ELT(x, i);

        // skip NA names
        if (k == NA_STRING) continue;

        const char* key = Rf_translateCharUTF8(k);
        // treat NA values as empty string (or skip—your choice)
        const char* val = (v == NA_STRING) ? "" : Rf_translateCharUTF8(v);

        out[std::string(key)] = std::string(val);
    }
    return {out, std::nullopt};
}

// Convert a character string (scalar or vector) to std::string
// if its null return empty string
wrapped_return<std::string> sexpToString(SEXP s) {
    if (Rf_isNull(s)) return {std::string(), std::nullopt};

    if (TYPEOF(s) != STRSXP) {
        return {std::nullopt, "Expected a character vector but got a " + std::string(Rf_type2char(TYPEOF(s)))};
    }
    if (Rf_length(s) < 1) return {
        std::string(), std::nullopt
    }; // return empty string for empty character vector

    SEXP str_elt = STRING_ELT(s, 0);       // <- use s here

    if (str_elt == NA_STRING) return {std::string(), std::nullopt};

    // Use UTF-8 for consistency
    return {std::string(Rf_translateCharUTF8(str_elt)), std::nullopt};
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
        return Rf_mkString("'quiet' must be a logical(1)");
    if (TYPEOF(cacheOK) != LGLSXP || Rf_length(cacheOK) < 1)
        return Rf_mkString("'cacheOK' must be a logical(1)");

    // URL
    auto [opt_url_str, opt_url_err] = sexpToString(url);
    if (opt_url_err) {
        return Rf_mkString(opt_url_err->c_str());
    }
    std::string url_str = *opt_url_str;

    // destfile
    auto [opt_destfile_str, opt_destfile_err] = sexpToString(destfile);
    if (opt_destfile_err) {
        return Rf_mkString(opt_destfile_err->c_str());
    }
    std::string destfile_str = *opt_destfile_str;

    // method
    auto [opt_method_str, opt_method_err] = sexpToString(method);
    if (opt_method_err) {
        return Rf_mkString(opt_method_err->c_str());
    }
    std::string method_str = *opt_method_str;

    // quiet
    bool quiet_mode = LOGICAL_ELT(quiet, 0) == TRUE;

    // mode
    auto [opt_mode_str, opt_mode_err] = sexpToString(mode);
    if (opt_mode_err) {
        return Rf_mkString(opt_mode_err->c_str());
    }
    std::string mode_str = *opt_mode_str;

    // extra options
    auto [opt_extra_str, opt_extra_err] = sexpToString(extra);
    if (opt_extra_err) {
        return Rf_mkString(opt_extra_err->c_str());
    }
    std::string extra_str = *opt_extra_str;

    // cacheOK?
    bool cache_ok = LOGICAL_ELT(cacheOK, 0) == TRUE;

    // headers as c++map
    auto [opt_headers_map, opt_headers_err] = namedCharToMap(headers);
    if (opt_headers_err) {
        return Rf_mkString(opt_headers_err->c_str());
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
        return Rf_mkString(error_msg.c_str());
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
        return Rf_mkString("Failed to open destination file: ");
    }
    ofs.write(reinterpret_cast<const char*>(vec_data.data()), vec_data.size());
    if (!ofs) {
        return Rf_mkString("Failed to write to destination file: ");
    }

    ofs.close();
    if (!ofs) {
        return Rf_mkString("Failed to close destination file: ");
    }

    return R_NilValue; // Return NULL to indicate success
}
#endif

SEXP to_r_json(const nl::json& js) {
    SEXP out = PROTECT(Rf_mkString(js.dump(4).c_str()));
    
    Rf_classgets(out, Rf_mkString("json"));
    UNPROTECT(1);
    
    return out;
}

SEXP kernel_info_request()
{
    auto* interpreter = get_interpreter();

    auto info = interpreter->get_session().invoke_kernel(
        [interpreter]() {
            return interpreter->kernel_info_request();
        }
    );

    return to_r_json(info);
}

SEXP publish_stream(SEXP name_, SEXP text_)
{
    std::string name = CHAR(STRING_ELT(name_, 0));
    std::string text = CHAR(STRING_ELT(text_, 0));

    auto* interpreter = get_interpreter();

    interpreter->get_session().post_kernel(
        [
            interpreter,
            name = std::move(name),
            text = std::move(text)
        ]() {
            interpreter->publish_stream(name, text);
        }
    );

    return R_NilValue;
}

SEXP display_data(SEXP js_data, SEXP js_metadata)
{
    auto data = nl::json::parse(CHAR(STRING_ELT(js_data, 0)));
    auto metadata = nl::json::parse(CHAR(STRING_ELT(js_metadata, 0)));

    auto* interpreter = get_interpreter();

    interpreter->get_session().post_kernel(
        [
            interpreter,
            data = std::move(data),
            metadata = std::move(metadata)
        ]() mutable {
            interpreter->display_data(
                std::move(data),
                std::move(metadata),
                nl::json::object()
            );
        }
    );

    return R_NilValue;
}

SEXP update_display_data(SEXP js_data, SEXP js_metadata)
{
    auto data = nl::json::parse(CHAR(STRING_ELT(js_data, 0)));
    auto metadata = nl::json::parse(CHAR(STRING_ELT(js_metadata, 0)));

    auto* interpreter = get_interpreter();

    interpreter->get_session().post_kernel(
        [
            interpreter,
            data = std::move(data),
            metadata = std::move(metadata)
        ]() mutable {
            interpreter->update_display_data(
                std::move(data),
                std::move(metadata),
                nl::json::object()
            );
        }
    );

    return R_NilValue;
}

SEXP clear_output(SEXP wait_)
{
    bool wait = LOGICAL_ELT(wait_, 0) == TRUE;

    auto* interpreter = get_interpreter();

    interpreter->get_session().post_kernel(
        [interpreter, wait]() {
            interpreter->clear_output(wait);
        }
    );

    return R_NilValue;
}

SEXP is_complete_request(SEXP code_) {
    std::string code = CHAR(STRING_ELT(code_, 0));
    auto is_complete = xeus_r::get_interpreter()->is_complete_request(code);

    SEXP out = PROTECT(Rf_mkString(is_complete.dump(4).c_str()));
    Rf_classgets(out, Rf_mkString("json"));
    UNPROTECT(1);
    return out;
}

SEXP xeusr_log(SEXP level_, SEXP msg_) {
    std::string level = CHAR(STRING_ELT(level_, 0));
    std::string msg = CHAR(STRING_ELT(msg_, 0));

    // TODO: actually do some logging
    return R_NilValue;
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

private:
    SEXP m_handlers = nullptr;
};

class comm_handle {
public:
    comm_handle(
        xeus_r::session& session,
        std::unique_ptr<xeus::xcomm> comm,
        SEXP handlers
    )
        : m_session(session),
          m_comm(std::move(comm)),
          m_callbacks(std::make_shared<comm_callback_state>())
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
            std::fprintf(stderr, "[comm] deleting %p\n",
                        static_cast<void*>(comm));
            std::fflush(stderr);

            delete comm;

            std::fprintf(stderr, "[comm] deleted\n");
            std::fflush(stderr);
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

SEXP make_comm_external_ptr(
    std::unique_ptr<xeus::xcomm> comm
) {
    SEXP handlers = PROTECT(
        Rf_allocVector(VECSXP, HANDLER_COUNT)
    );

    SEXP xp = PROTECT(
        R_MakeExternalPtr(
            nullptr,
            R_NilValue,
            handlers
        )
    );

    R_RegisterCFinalizerEx(
        xp,
        comm_finalizer,
        FALSE
    );

    R_SetExternalPtrAddr(
        xp,
        new comm_handle(
            get_interpreter()->get_session(),
            std::move(comm),
            handlers
        )
    );

    UNPROTECT(2);

    return xp;
}

comm_handle& get_comm_handle(SEXP xp) {
    auto* handle = static_cast<comm_handle*>(
        R_ExternalPtrAddr(xp)
    );

    if (handle == nullptr) {
        Rf_error("Invalid comm external pointer");
    }

    return *handle;
}

xeus::xcomm& get_comm(SEXP xp) {
    return get_comm_handle(xp).get();
}

}

SEXP CommManager__register_target(SEXP name_) {
    std::string name = CHAR(STRING_ELT(name_, 0));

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
        interpreter->get_session().invoke(
            [
                comm = std::make_unique<xeus::xcomm>(
                    std::move(comm)
                ),
                request = std::move(request)
            ]() mutable {
                r::safe_execute([&]() {
                    // comm
                    SEXP xp_comm = PROTECT(
                        make_comm_external_ptr(std::move(comm))
                    );

                    SEXP r6_comm = PROTECT(
                        r::new_hera_r6("Comm", xp_comm)
                    );

                    // request
                    auto ptr_request = new xeus::xmessage(
                        std::move(request)
                    );

                    SEXP xptr_request = PROTECT(
                        R_MakeExternalPtr(
                            ptr_request,
                            R_NilValue,
                            R_NilValue
                        )
                    );

                    R_RegisterCFinalizerEx(
                        xptr_request,
                        [](SEXP xp) {
                            delete static_cast<xeus::xmessage*>(
                                R_ExternalPtrAddr(xp)
                            );

                            R_ClearExternalPtr(xp);
                        },
                        FALSE
                    );

                    SEXP r6_request = PROTECT(
                        r::new_hera_r6("Message", xptr_request)
                    );

                    // callback
                    r::invoke_hera_fn(
                        ".CommManager__register_target_callback",
                        r6_comm,
                        r6_request
                    );

                    UNPROTECT(4);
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
            interpreter->comm_manager().register_comm_target(
                name, callback
            );

            unregistered_targets.erase(name);
        }
    );

    return R_NilValue;
}

SEXP CommManager__unregister_target(SEXP name_) {
    std::string name = CHAR(STRING_ELT(name_, 0));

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
    std::string target_name = CHAR(
        STRING_ELT(target_name_, 0)
    );

    auto* interpreter = get_interpreter();

    auto comm = interpreter->get_session().invoke_kernel(
        [
            interpreter,
            target_name = std::move(target_name)
        ]() -> std::unique_ptr<xeus::xcomm> {
            // Reject logically unregistered targets.
            if (unregistered_targets.count(target_name)) {
                return nullptr;
            }

            auto target = interpreter->comm_manager().target(
                target_name
            );

            if (target == nullptr) {
                return nullptr;
            }

            // Work around the uninitialized m_moved_from member in xeus 6.2.0.
            // The move constructor explicitly initializes it.
            return std::make_unique<xeus::xcomm>(
                xeus::xcomm(target, xeus::new_xguid())
            );
        }
    );

    if (!comm) {
        return R_NilValue;
    }

    SEXP xp_comm = PROTECT(
        make_comm_external_ptr(std::move(comm))
    );

    SEXP r6_comm = PROTECT(
        r::new_hera_r6("Comm", xp_comm, s_description)
    );

    UNPROTECT(2);

    return r6_comm;
}

SEXP CommManager__get_comm_info(SEXP target_name_) {
    std::fprintf(stderr, "[comm_info] enter\n");
    std::fflush(stderr);

    bool keep_all = Rf_isNull(target_name_);

    std::string target_name(
        keep_all ? "" : CHAR(STRING_ELT(target_name_, 0))
    );

    auto* interpreter = get_interpreter();

    std::fprintf(stderr, "[comm_info] dispatch\n");
    std::fflush(stderr);

    auto comms = interpreter->get_session().invoke_kernel(
        [
            interpreter,
            keep_all,
            target_name = std::move(target_name)
        ]() {
            std::fprintf(stderr, "[comm_info] kernel enter\n");
            std::fflush(stderr);

            std::vector<
                std::pair<std::string, std::string>
            > result;

            const auto& comms =
                interpreter->comm_manager().comms();

            std::fprintf(
                stderr,
                "[comm_info] registry size: %zu\n",
                comms.size()
            );
            std::fflush(stderr);

            result.reserve(comms.size());

            for (const auto& entry : comms) {
                std::fprintf(
                    stderr,
                    "[comm_info] inspecting %p\n",
                    static_cast<void*>(entry.second)
                );
                std::fflush(stderr);

                const auto& name =
                    entry.second->target().name();

                if (keep_all || target_name == name) {
                    result.emplace_back(entry.first, name);
                }
            }

            std::fprintf(stderr, "[comm_info] kernel exit\n");
            std::fflush(stderr);

            return result;
        }
    );

    std::fprintf(stderr, "[comm_info] dispatch complete\n");
    std::fflush(stderr);

    R_xlen_t size = static_cast<R_xlen_t>(comms.size());

    SEXP info = PROTECT(
        Rf_allocVector(VECSXP, size)
    );

    SEXP info_names = PROTECT(
        Rf_allocVector(STRSXP, size)
    );

    SEXP str_target_name = PROTECT(
        Rf_mkString("target_name")
    );

    for (R_xlen_t i = 0; i < size; ++i) {
        const auto& entry = comms[i];

        SEXP x = PROTECT(
            Rf_allocVector(STRSXP, 1)
        );

        Rf_namesgets(x, str_target_name);

        SET_STRING_ELT(
            x, 0, Rf_mkChar(entry.second.c_str())
        );

        SET_VECTOR_ELT(info, i, x);

        UNPROTECT(1);

        SET_STRING_ELT(
            info_names, i, Rf_mkChar(entry.first.c_str())
        );
    }

    Rf_namesgets(info, info_names);

    UNPROTECT(3);

    std::fprintf(stderr, "[comm_info] exit\n");
    std::fflush(stderr);

    return info;
}

SEXP Comm__id(SEXP xp_comm) {
    auto* comm = &get_comm(xp_comm);

    auto id = get_interpreter()->get_session().invoke_kernel(
        [comm]() {
            return std::string(comm->id().c_str());
        }
    );

    return Rf_mkString(id.c_str());
}

SEXP Comm__target_name(SEXP xp_comm) {
    auto* comm = &get_comm(xp_comm);

    auto name = get_interpreter()->get_session().invoke_kernel(
        [comm]() {
            return std::string(comm->target().name());
        }
    );

    return Rf_mkString(name.c_str());
}
namespace {
xeus::buffer_sequence to_buffer_sequence(SEXP r_buffers) {
    xeus::buffer_sequence out;
    if (r_buffers == R_NilValue) {
        return out;
    }
    R_xlen_t n = Rf_xlength(r_buffers);
    out.reserve(n);
    for (R_xlen_t i = 0; i < n; ++i) {
        SEXP raw = VECTOR_ELT(r_buffers, i);
        R_xlen_t len = Rf_xlength(raw);
        out.emplace_back(RAW(raw), RAW(raw) + len);
    }
    return out;
}
}

SEXP Comm__open(
    SEXP xp_comm,
    SEXP js_metadata,
    SEXP js_data,
    SEXP r_buffers
) {
    auto metadata = nl::json::parse(
        CHAR(STRING_ELT(js_metadata, 0))
    );

    auto data = nl::json::parse(
        CHAR(STRING_ELT(js_data, 0))
    );

    auto buffers = to_buffer_sequence(r_buffers);
    auto* comm = &get_comm(xp_comm);

    get_interpreter()->get_session().invoke_kernel(
        [
            comm,
            metadata = std::move(metadata),
            data = std::move(data),
            buffers = std::move(buffers)
        ]() mutable {
            comm->open(metadata, data, std::move(buffers));
        }
    );

    return R_NilValue;
}

SEXP Comm__close(
    SEXP xp_comm,
    SEXP js_metadata,
    SEXP js_data,
    SEXP r_buffers
) {
    auto metadata = nl::json::parse(
        CHAR(STRING_ELT(js_metadata, 0))
    );

    auto data = nl::json::parse(
        CHAR(STRING_ELT(js_data, 0))
    );

    auto buffers = to_buffer_sequence(r_buffers);
    auto* comm = &get_comm(xp_comm);

    get_interpreter()->get_session().invoke_kernel(
        [
            comm,
            metadata = std::move(metadata),
            data = std::move(data),
            buffers = std::move(buffers)
        ]() mutable {
            comm->close(metadata, data, std::move(buffers));
        }
    );

    return R_NilValue;
}

SEXP Comm__send(
    SEXP xp_comm,
    SEXP js_metadata,
    SEXP js_data,
    SEXP r_buffers
) {
    auto metadata = nl::json::parse(
        CHAR(STRING_ELT(js_metadata, 0))
    );

    auto data = nl::json::parse(
        CHAR(STRING_ELT(js_data, 0))
    );

    auto buffers = to_buffer_sequence(r_buffers);
    auto* comm = &get_comm(xp_comm);

    get_interpreter()->get_session().invoke_kernel(
        [
            comm,
            metadata = std::move(metadata),
            data = std::move(data),
            buffers = std::move(buffers)
        ]() mutable {
            comm->send(metadata, data, std::move(buffers));
        }
    );

    return R_NilValue;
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

    void operator()(xeus::xmessage message)
    {
        auto* interpreter = get_interpreter();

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

                    PROTECT(handler);

                    auto ptr_message = new xeus::xmessage(
                        std::move(message)
                    );

                    SEXP xptr_message = PROTECT(
                        R_MakeExternalPtr(
                            ptr_message,
                            R_NilValue,
                            R_NilValue
                        )
                    );

                    R_RegisterCFinalizerEx(
                        xptr_message,
                        [](SEXP xp) {
                            delete static_cast<xeus::xmessage*>(
                                R_ExternalPtrAddr(xp)
                            );

                            R_ClearExternalPtr(xp);
                        },
                        FALSE
                    );

                    SEXP msg = PROTECT(
                        r::new_hera_r6("Message", xptr_message)
                    );

                    SEXP call = PROTECT(
                        r::r_call(handler, msg)
                    );

                    Rf_eval(call, R_GlobalEnv);

                    UNPROTECT(4);
                });
            }
        );
    }

private:
    std::shared_ptr<comm_callback_state> m_callbacks;
    comm_handler_index m_index;
};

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
    auto& handle = get_comm_handle(xp_comm);
    auto* comm = &handle.get();

    get_interpreter()->get_session().invoke_kernel(
        [
            comm,
            callback = Comm_Message_handler(
                handle.callbacks(),
                CLOSE_HANDLER
            )
        ]() {
            comm->on_close(callback);
        }
    );

    SET_VECTOR_ELT(
        R_ExternalPtrProtected(xp_comm),
        CLOSE_HANDLER,
        handler
    );

    return R_NilValue;
}

SEXP Message__get_content(SEXP xptr_msg) {
    auto ptr_msg = reinterpret_cast<xeus::xmessage*>(R_ExternalPtrAddr(xptr_msg));
    return to_r_json(ptr_msg->content());
}

SEXP Message__get_header(SEXP xptr_msg) {
    auto ptr_msg = reinterpret_cast<xeus::xmessage*>(R_ExternalPtrAddr(xptr_msg));
    return to_r_json(ptr_msg->header());
}

SEXP Message__get_parent_header(SEXP xptr_msg) {
    auto ptr_msg = reinterpret_cast<xeus::xmessage*>(R_ExternalPtrAddr(xptr_msg));
    return to_r_json(ptr_msg->parent_header());
}

SEXP Message__get_metadata(SEXP xptr_msg) {
    auto ptr_msg = reinterpret_cast<xeus::xmessage*>(R_ExternalPtrAddr(xptr_msg));
    return to_r_json(ptr_msg->metadata());
}

SEXP Message__get_buffers(SEXP xptr_msg) {
    auto* msg = reinterpret_cast<xeus::xmessage*>(R_ExternalPtrAddr(xptr_msg));
    const auto& bufs = msg->buffers();
    SEXP out = PROTECT(Rf_allocVector(VECSXP, bufs.size()));
    for (size_t i = 0; i < bufs.size(); ++i) {
        SEXP raw = PROTECT(Rf_allocVector(RAWSXP, bufs[i].size()));
        std::memcpy(RAW(raw), bufs[i].data(), bufs[i].size());
        SET_VECTOR_ELT(out, i, raw);
        UNPROTECT(1);
    }
    UNPROTECT(1);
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
void register_r_routines() {
    DllInfo *info = R_getEmbeddingDllInfo();

    static const R_CallMethodDef callMethods[]  = {
        {"xeusr_kernel_info_request"       , (DL_FUNC) &routines::kernel_info_request     , 0},
        {"xeusr_publish_stream"            , (DL_FUNC) &routines::publish_stream          , 2},
        {"xeusr_display_data"              , (DL_FUNC) &routines::display_data            , 2},
        {"xeusr_update_display_data"       , (DL_FUNC) &routines::update_display_data     , 2},
        {"xeusr_clear_output"              , (DL_FUNC) &routines::clear_output            , 1},
        {"xeusr_is_complete_request"       , (DL_FUNC) &routines::is_complete_request     , 1},
        {"xeusr_log"                       , (DL_FUNC) &routines::xeusr_log               , 2},
        
        // CommManager
        {"CommManager__register_target"    , (DL_FUNC) &routines::CommManager__register_target, 1},
        {"CommManager__unregister_target"  , (DL_FUNC) &routines::CommManager__unregister_target, 1},
        {"CommManager__new_comm"           , (DL_FUNC) &routines::CommManager__new_comm, 2},
        {"CommManager__get_comm_info"      , (DL_FUNC) &routines::CommManager__get_comm_info, 1},
        
        // Comm
        {"Comm__id"                        , (DL_FUNC) &routines::Comm__id, 1},
        {"Comm__target_name"               , (DL_FUNC) &routines::Comm__target_name, 1},
        {"Comm__open"                      , (DL_FUNC) &routines::Comm__open, 4},
        {"Comm__close"                     , (DL_FUNC) &routines::Comm__close, 4},
        {"Comm__send"                      , (DL_FUNC) &routines::Comm__send, 4},
        {"Comm__on_close"                  , (DL_FUNC) &routines::Comm__on_close, 2},
        {"Comm__on_message"                , (DL_FUNC) &routines::Comm__on_message, 2},

        // Message aka xeus::xmessage
        {"Message__get_content"            , (DL_FUNC) &routines::Message__get_content, 1},
        {"Message__get_header"             , (DL_FUNC) &routines::Message__get_header, 1},
        {"Message__get_parent_header"      , (DL_FUNC) &routines::Message__get_parent_header, 1},
        {"Message__get_metadata"           , (DL_FUNC) &routines::Message__get_metadata, 1},
        {"Message__get_buffers"            , (DL_FUNC) &routines::Message__get_buffers, 1},

        // lite methods / polyfills
        #ifdef EMSCRIPTEN
        {"xeus_download_file"                , (DL_FUNC) &routines::xeus_download_file, 8},
        #endif

        {NULL, NULL, 0}
    };

    R_registerRoutines(info, NULL, callMethods, NULL, NULL);
}
#if defined(__clang__)
    #pragma clang diagnostic pop
#elif defined(__GNUC__)
    #pragma GCC diagnostic pop
#endif

}
