#include "xr_runtime.hpp"
#include "xr_r_sources.hpp"

#include <cpp11/function.hpp>
#include <cpp11/protect.hpp>
#include <cpp11/sexp.hpp>
#include <cpp11/strings.hpp>

#include <R_ext/Parse.h>

#include <stdexcept>
#include <string>

namespace xeus_r::r
{
    namespace
    {
        // Preserved for the kernel's lifetime once loaded. Not R_NilValue,
        // which R sets only when it starts, after static initialization.
        SEXP runtime = nullptr;

        // Sources the files into a new environment, whose parent is the
        // base namespace: like a package namespace, the runtime does not
        // see the user's workspace, and binds the functions it uses from
        // other packages itself (src/r/imports.R). test/r/run.R sources
        // them the same way.
        const char* bootstrap_code = R"(function(sources) {
            runtime <- new.env(parent = .BaseNamespaceEnv)
            for (source in sources) {
                for (expr in parse(text = source, keep.source = FALSE)) {
                    eval(expr, runtime)
                }
            }
            runtime
        })";

        cpp11::function bootstrap()
        {
            cpp11::sexp code = cpp11::as_sexp(bootstrap_code);

            ParseStatus status;
            cpp11::sexp parsed = cpp11::safe[R_ParseVector](
                code, 1, &status, R_NilValue
            );

            if (status != PARSE_OK)
            {
                throw std::logic_error(
                    "Unable to parse the R runtime's bootstrap code"
                );
            }

            return cpp11::function(
                cpp11::safe[Rf_eval](VECTOR_ELT(parsed, 0), R_BaseEnv)
            );
        }
    }

    void runtime_load()
    {
        if (runtime != nullptr)
        {
            throw std::logic_error("The R runtime is already loaded");
        }

        cpp11::writable::strings sources(
            static_cast<R_xlen_t>(r_sources_count)
        );

        for (std::size_t i = 0; i < r_sources_count; ++i)
        {
            sources[static_cast<R_xlen_t>(i)] = std::string(
                r_sources[i].code,
                r_sources[i].size
            );
        }

        cpp11::sexp env = bootstrap()(sources);

        R_PreserveObject(env);
        runtime = env;

        cpp11::function init(runtime_fn("runtime_init"));
        init();
    }

    SEXP runtime_env() noexcept
    {
        return runtime != nullptr ? runtime : R_NilValue;
    }

    SEXP runtime_fn(const char* name)
    {
        if (runtime == nullptr)
        {
            throw std::logic_error("The R runtime is not loaded");
        }

        // Not Rf_findVarInFrame(), which R 4.6 no longer declares.
        SEXP fn = cpp11::safe[R_getVarEx](
            cpp11::safe[Rf_install](name),
            runtime,
            FALSE,
            R_NilValue
        );

        if (TYPEOF(fn) != CLOSXP)
        {
            throw std::logic_error(
                std::string("The R runtime has no function ") + name
            );
        }

        return fn;
    }
}
