#include "xr_mainloop.hpp"


#include <cstdlib>
#include <cstring>
#include <iostream>
#include <memory>
#include <optional>

#include <cpp11.hpp>

#include "xr_internals.hpp"

#include "xeus-r/xsession.hpp"

#include "xr_repl.hpp"
#include "xr_repl_driver.hpp"
#include "xr_repl_step.hpp"
#include "rtools.hpp"
#include "xr_safe.hpp"
#include "xr_render.hpp"
#include "xr_cell.hpp"
#include "xr_browser_prompt.hpp"
#include "xr_conditions.hpp"
#include "xr_native_renderer.hpp"
#include "xr_console.hpp"
#include "xr_windows.hpp"

namespace
{
    namespace r = xeus_r::r;

    struct native_console_state
    {
        xeus_r::session& session;
        // The kernel thread and its error, when R runs on its own thread.
        // Both are null when R shares the kernel thread (WebAssembly):
        // the kernel then drives R one step per console line, and the
        // console reports the end of input instead of waiting for the
        // next request.
        std::thread* kernel_thread;
        std::exception_ptr* kernel_error;

        r::console::read_function nested_read_console;

        std::optional<r::execution_request> pending;

        // The value to render once R's REPL has recorded it, and whether it
        // is then displayed, as a cell's earlier values are, rather than
        // kept as the cell's result.
        SEXP pending_render = nullptr;
        bool pending_display = false;

        r::repl repl;
        r::repl_driver driver;
        r::native_renderer renderer;


        bool driver_initialized = false;
        bool conditions_initialized = false;
        bool conditions_initializing = false;
        bool cell_started = false;
        bool evaluation_in_progress = false;
        bool terminated = false;
        // R quit, but the process goes on: see quit().
        bool ended = false;
        bool rendering_in_progress = false;
        bool restore_failure_reported = false;
        // Whether packages were told that R stopped at a browser prompt,
        // and not yet that it went on.
        bool browser_stopped = false;
        // While they are told: they can't ask for input.
        bool notifying_browser = false;

        native_console_state(
            xeus_r::session& session,
            std::thread* kernel_thread,
            std::exception_ptr* kernel_error,
            r::console::read_function nested_read_console
        )
            : session(session)
            , kernel_thread(kernel_thread)
            , kernel_error(kernel_error)
            , nested_read_console(nested_read_console)
        {
        }

        void reset_cell()
        {
            pending_render = nullptr;
            pending_display = false;

            renderer.clear();
            driver.abort_delivery();
            repl.clear();

            cell_started = false;
            evaluation_in_progress = false;
            rendering_in_progress = false;
        }

        void complete(
            r::execution_status status,
            const char* message = ""
        )
        {
            r::execution_outcome outcome{status};

            if (status != r::execution_status::completed)
            {
                outcome.error.emplace(
                    r::execution_error{
                        "REvaluationError",
                        message,
                        {}
                    }
                );

                if (status == r::execution_status::parse_error ||
                    status == r::execution_status::incomplete)
                {
                    try
                    {
                        auto diagnostics = r::conditions_parse_diagnostics(
                            pending->code,
                            pending->execution_count
                        );

                        if (diagnostics)
                        {
                            outcome.error = std::move(diagnostics);
                        }
                    }
                    catch (...)
                    {
                        // Preserve the fallback parse error.
                    }
                }

                if (status == r::execution_status::evaluation_error &&
                    cell_started)
                {
                    try
                    {
                        auto diagnostics = r::conditions_diagnostics(message);

                        if (diagnostics)
                        {
                            outcome.error = std::move(diagnostics);
                        }
                    }
                    catch (...)
                    {
                        // Preserve the fallback execution error if
                        // condition extraction fails.
                    }
                }
            }

            if (status == r::execution_status::completed &&
                renderer.has_result())
            {
                outcome.result.emplace(
                    renderer.result()
                );
            }

            if (cell_started)
            {
                if (status == r::execution_status::completed)
                {
                    auto error = r::cell_end();

                    // The cell's last plot could not be published.
                    if (error)
                    {
                        outcome.status =
                            r::execution_status::evaluation_error;
                        outcome.error = std::move(error);
                        outcome.result.reset();
                    }
                }
                else
                {
                    try
                    {
                        r::cell_abort();
                    }
                    catch (...)
                    {
                        // Preserve the original execution error.
                    }
                }
            }

            reset_cell();

            pending->completion.set_value(
                std::move(outcome)
            );

            pending.reset();
        }

        void fail(std::exception_ptr error)
        {
            if (cell_started)
            {
                try
                {
                    r::cell_abort();
                }
                catch (...)
                {
                    // Preserve the original exception.
                }
            }

            reset_cell();

            pending->completion.set_exception(
                std::move(error)
            );

            pending.reset();
        }

        void restore_error_presentation() noexcept
        {
            if (!conditions_initialized)
            {
                return;
            }

            try
            {
                r::conditions_presentation_end();
            }
            catch (...)
            {
                // Report once: this runs at every console prompt.
                if (!restore_failure_reported)
                {
                    restore_failure_reported = true;

                    std::cerr
                        << "Native REPL: unable to restore R error presentation"
                        << std::endl;
                }
            }
        }

        // Tells packages that R stops at a browser prompt.
        void stop_at_browser() noexcept
        {
            browser_stopped = true;
            notifying_browser = true;
            r::browser_prompt_stopped();
            notifying_browser = false;
        }

        // Tells packages that R goes on, if they know that it stopped.
        void leave_browser() noexcept
        {
            if (!browser_stopped)
            {
                return;
            }

            browser_stopped = false;
            notifying_browser = true;
            r::browser_prompt_continued();
            notifying_browser = false;
        }

        void start_cell()
        {
            if (!driver_initialized)
            {
                driver.initialize();
                driver_initialized = true;
            }

            // At every cell, not only the first: code can remove the kernel's
            // global calling handlers, for example with
            // globalCallingHandlers(NULL), and uncaught errors would then
            // be reported without their condition. Initialization is
            // idempotent, and puts the kernel's handlers after any others.
            conditions_initializing = true;

            r::conditions_initialize();

            conditions_initializing = false;
            conditions_initialized = true;

            const auto status = repl.parse(
                pending->code,
                pending->execution_count
            );

            switch (status)
            {
                case PARSE_OK:
                    begin_cell();
                    break;

                case PARSE_NULL:
                    complete(
                        r::execution_status::completed
                    );
                    break;

                case PARSE_INCOMPLETE:
                    if (load_parse_error(true))
                    {
                        begin_cell(false);
                        break;
                    }

                    complete(
                        r::execution_status::incomplete,
                        "Incomplete R expression"
                    );
                    break;

                default:
                    if (load_parse_error(false))
                    {
                        begin_cell(false);
                        break;
                    }

                    complete(
                        r::execution_status::parse_error,
                        "Unable to parse R source"
                    );
                    break;
            }
        }

        // Without graphics for code R cannot parse, which never runs.
        void begin_cell(bool graphics = true)
        {
            cell_started = true;

            r::cell_begin(
                pending->execution_count,
                pending->silent,
                graphics
            );
        }

        // For code that R cannot parse, the cell runs code that signals
        // its error, as R's console does (conditions.R): handlers see it,
        // and it is reported as any uncaught error. Returns false if that
        // code is unavailable: the error is then reported from parse().
        bool load_parse_error(bool incomplete)
        {
            try
            {
                auto expressions = r::conditions_parse_error_cell(
                    pending->code,
                    pending->execution_count,
                    incomplete
                );

                if (!expressions)
                {
                    return false;
                }

                repl.load(
                    std::move(*expressions),
                    pending->execution_count
                );

                return true;
            }
            catch (...)
            {
                repl.clear();

                return false;
            }
        }

        const char* next_input()
        {
            for (;;)
            {
                if (!pending)
                {
                    // Sharing the kernel thread: the request is done,
                    // and the kernel waits for no other input.
                    if (shares_kernel_thread())
                    {
                        return nullptr;
                    }

                    if (!session.dispatch_one())
                    {
                        return nullptr;
                    }

                    continue;
                }

                if (conditions_initializing)
                {
                    conditions_initializing = false;

                    complete(
                        r::execution_status::evaluation_error,
                        "Unable to initialize R condition observation"
                    );

                    continue;
                }

                // Reaching another outer prompt while evaluation
                // is in progress indicates a nonlocal exit.
                if (evaluation_in_progress || repl.aborted())
                {
                    complete(
                        r::execution_status::evaluation_error,
                        "R evaluation aborted"
                    );

                    continue;
                }

                if (rendering_in_progress || renderer.aborted())
                {
                    complete(
                        r::execution_status::evaluation_error,
                        "R rendering aborted"
                    );

                    continue;
                }

                if (!cell_started)
                {
                    start_cell();
                    continue;
                }

                if (driver.has_deferred_delivery())
                {
                    return r::safe_execute([this]() {
                        return driver.resume_delivery();
                    });
                }

                const auto iteration =
                    r::safe_execute([this]() {
                        return driver.check_completion();
                    });

                if (iteration ==
                    r::repl_driver::iteration_status::failed)
                {
                    complete(
                        r::execution_status::evaluation_error,
                        "Native REPL iteration failed"
                    );

                    continue;
                }

                r::cell_capture();

                if (pending_render != nullptr)
                {
                    r::conditions_reset();

                    renderer.prepare(pending_render);

                    driver.begin_evaluation();

                    rendering_in_progress = true;

                    // Native R rendering boundary.
                    //
                    // Representation methods may execute arbitrary R
                    // code and perform a non-local exit.
                    //
                    // No nontrivially destructible automatic objects
                    // may remain live across this call.
                    renderer.evaluate();

                    rendering_in_progress = false;

                    pending_render = nullptr;

                    if (pending_display)
                    {
                        pending_display = false;

                        r::publish_display(renderer.result());
                        renderer.clear();
                    }

                    if (driver.consume_nested_console())
                    {
                        // Allow the native console to reset its parser
                        // before the next expression, or the end of the
                        // cell.
                        return " \n";
                    }
                }

                if (!repl.has_next())
                {
                    complete(
                        r::execution_status::completed
                    );

                    continue;
                }

                r::conditions_reset();
                driver.begin_evaluation();

                evaluation_in_progress = true;
                r::cell_capture();

                // Native R evaluation boundary.
                //
                // No nontrivially destructible automatic objects
                // may remain live across this call.
                const auto result = repl.evaluate_next();

                evaluation_in_progress = false;

                const auto delivery = r::select_delivery(
                    result.value,
                    result.visible,
                    !repl.has_next(),
                    pending->silent
                );

                if (delivery == r::result_delivery::display_data ||
                    delivery == r::result_delivery::execute_result)
                {
                    pending_render = result.value;
                    pending_display =
                        delivery == r::result_delivery::display_data;
                }

                // Expression evaluation completed successfully.
                // Native result delivery starts a new diagnostic scope.
                r::conditions_reset();

                return r::safe_execute([this, result, delivery]() {
                    return driver.deliver(
                        result,
                        delivery == r::result_delivery::native_print,
                        delivery != r::result_delivery::invisible
                    );
                });
            }
        }

        bool shares_kernel_thread() const noexcept
        {
            return kernel_thread == nullptr;
        }

        // R is quitting, with q(): R has run .Last() and the exit finalizers,
        // and the process exits when this returns. Completes the request
        // that quits, and ends the kernel once it has sent the reply.
        //
        // When R shares the kernel thread (WebAssembly), nothing can exit
        // nor restart the kernel: it stays, and refuses to run more code.
        void quit()
        {
            // The kernel ends for another reason, or R quits outside of an
            // execution request.
            if (terminated || !pending)
            {
                return;
            }

            if (cell_started)
            {
                try
                {
                    // The cell's last plot.
                    r::cell_end();
                }
                catch (...)
                {
                    // R quits anyway.
                }
            }

            REprintf("The R session has ended: its objects are gone.\n");

            r::execution_outcome outcome{r::execution_status::completed};
            outcome.quit = true;

            pending->completion.set_value(std::move(outcome));
            pending.reset();

            if (shares_kernel_thread())
            {
                ended = true;
                return;
            }

#ifdef _WIN32
            xeus_r::windows::stop_interrupt_watcher();
#endif

            // Until the kernel thread has ended.
            while (session.dispatch_one())
            {
            }

            kernel_thread->join();
            terminated = true;
        }

        void shutdown()
        {
            if (terminated)
            {
                return;
            }

#ifdef _WIN32
            xeus_r::windows::stop_interrupt_watcher();
#endif

            if (driver_initialized)
            {
                driver.shutdown();
                driver_initialized = false;
            }

            repl.clear();
            renderer.clear();

            if (kernel_thread != nullptr)
            {
                kernel_thread->join();
            }

            terminated = true;

            if (kernel_error != nullptr && *kernel_error)
            {
                std::rethrow_exception(*kernel_error);
            }
        }
    };

    // Accessed exclusively from the R thread.
    native_console_state* native_console = nullptr;

    // Runs when R exits.
    void on_exit(SEXP)
    {
        try
        {
            native_console->quit();
        }
        catch (const std::exception& e)
        {
            std::cerr << "Native REPL: " << e.what() << std::endl;
        }

        if (native_console->ended)
        {
            xeus_r::r::repl_step_leave();
        }
    }

    // R runs exit finalizers from the last registered to the first: register
    // this one early, so that the output of the others belongs to the cell.
    void register_exit_finalizer()
    {
        r::safe_execute([]() {
            cpp11::sexp key = cpp11::safe[R_NewEnv](R_EmptyEnv, FALSE, 0);

            cpp11::safe[R_PreserveObject](key.data());
            cpp11::safe[R_RegisterCFinalizerEx](key.data(), on_exit, TRUE);
        });
    }

    int return_input(
        const char* code,
        unsigned char* buffer,
        int length
    )
    {
        if (code == nullptr)
        {
            return 0;
        }

        const auto size = std::strlen(code);

        if (buffer == nullptr ||
            length <= 0 ||
            size >= static_cast<std::size_t>(length))
        {
            throw std::runtime_error(
                "Native REPL input buffer is too small"
            );
        }

        std::memcpy(buffer, code, size + 1);

        return 1;
    }

    // The detached_console_scope objects alive, on the R thread.
    int detached_console_depth = 0;

    // Not noexcept: the cell's code is evaluated from here, and R's jumps
    // must pass through (xr_console.hpp). C++ exceptions are caught.
    int native_read_console(
        const char* prompt,
        unsigned char* buffer,
        int length,
        int add_to_history
    )
    {
        auto& state = *native_console;

        if (buffer != nullptr && length > 0)
        {
            buffer[0] = '\0';
        }

        if (state.terminated)
        {
            return 0;
        }

        // Whatever path led back to a console prompt (top-level
        // jump after an error, interrupt, browser or recover()),
        // restore R's error presentation before any further input.
        state.restore_error_presentation();

        state.driver.capture_outer_context();

        if (!state.driver.is_outer_context())
        {
            state.driver.note_nested_console(
                state.repl.evaluating() ||
                state.renderer.evaluating()
            );

            // The frontend does not answer input requests: fail at
            // once rather than wait for a reply that never comes. At a
            // browser() prompt, the kernel returns instead, and c continues
            // evaluation: browser() does not stop, as in non-interactive
            // R.
            if (
                (state.pending && !state.pending->allow_stdin) ||
                state.notifying_browser ||
                r::console_detached()
            )
            {
                r::conditions_input_unavailable();

                return return_input("c\n", buffer, length);
            }

            const bool browser = r::is_browser_prompt(prompt);

            if (browser)
            {
                state.stop_at_browser();
            }

            const int status = state.nested_read_console(
                prompt,
                buffer,
                length,
                add_to_history
            );

            if (browser && status != 0 && r::leaves_browser(buffer))
            {
                state.leave_browser();
            }

            return status;
        }

        // A step, an error or an interrupt also ends a browser.
        state.leave_browser();

        for (;;)
        {
            try
            {
                const char* code = state.next_input();

                if (code == nullptr && state.shares_kernel_thread())
                {
                    // End of input: R_ReplDLLdo1() returns, and so
                    // does the step.
                    return 0;
                }

                if (code == nullptr)
                {
                    state.shutdown();

                    return 0;
                }

                return return_input(
                    code,
                    buffer,
                    length
                );
            }
            catch (...)
            {
                if (state.pending)
                {
                    try
                    {
                        state.fail(
                            std::current_exception()
                        );

                        continue;
                    }
                    catch (...)
                    {
                        // Failure to complete a pending request
                        // is a fatal infrastructure error.
                    }
                }

                std::cerr
                    << "Native REPL: infrastructure failure"
                    << std::endl;

                std::exit(EXIT_FAILURE);
            }
        }
    }
}

#ifndef __EMSCRIPTEN__

void xeus_r::r::run_native_mainloop(
    xeus_r::session& session,
    std::thread& kernel_thread,
    std::exception_ptr& kernel_error
)
{
    native_console_state state{
        session,
        &kernel_thread,
        &kernel_error,
        nullptr
    };

    native_console = &state;
    state.nested_read_console =
        r::console::set_reader(native_read_console);

    register_exit_finalizer();

    run_Rmainloop();

    // The native R mainloop owns process termination.
    std::abort();
}

#endif

void xeus_r::r::start_stepping_repl(session& session)
{
    if (native_console != nullptr)
    {
        throw std::logic_error("Native REPL already started");
    }

    // Lives as long as the process, like R itself.
    static std::unique_ptr<native_console_state> state;

    state = std::make_unique<native_console_state>(
        session,
        nullptr,
        nullptr,
        nullptr
    );

    native_console = state.get();
    state->nested_read_console =
        r::console::set_reader(native_read_console);

    r::repl_step_initialize();
    register_exit_finalizer();

}

xeus_r::r::execution_outcome xeus_r::r::execute_native(
    session& session,
    const std::string& code,
    int execution_count,
    bool silent,
    bool allow_stdin
)
{
    auto schedule = [code, execution_count, silent, allow_stdin, &session](
            session::completion<execution_outcome>& completion
        ) {
            if (native_console == nullptr ||
                &native_console->session != &session)
            {
                throw std::logic_error(
                    "Native mainloop is not active"
                );
            }

            if (native_console->ended)
            {
                completion.set_value(execution_outcome{
                    execution_status::evaluation_error,
                    execution_error{
                        "xeusr_session_ended",
                        "The R session has ended. Restart the kernel to "
                        "start a new one.",
                        {}
                    }
                });

                return;
            }

            if (native_console->pending)
            {
                throw std::logic_error(
                    "An execution request is already pending"
                );
            }

            native_console->pending.emplace(
                code,
                execution_count,
                silent,
                allow_stdin,
                std::move(completion)
            );
        };

    if (session.is_session_thread())
    {
        return session.invoke_stepped<execution_outcome>(
            schedule,
            []() {
                // Each step runs in a new R context: the console
                // captures it at the step's outer prompt.
                native_console->driver.reset_outer_context();

                if (r::repl_step() == r::repl_step_status::end_of_input &&
                    native_console->pending)
                {
                    native_console->fail(std::make_exception_ptr(
                        std::runtime_error(
                            "Unexpected end of R console input"
                        )
                    ));
                }
            }
        );
    }

    return session.invoke_deferred<execution_outcome>(schedule);
}

xeus_r::r::detached_console_scope::detached_console_scope()
{
    ++detached_console_depth;
}

xeus_r::r::detached_console_scope::~detached_console_scope()
{
    --detached_console_depth;
}

bool xeus_r::r::console_detached() noexcept
{
    return detached_console_depth > 0;
}
