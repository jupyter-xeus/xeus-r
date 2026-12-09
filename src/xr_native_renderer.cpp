#include "xr_native_renderer.hpp"
#include "xr_native_eval.hpp"
#include "xr_internals.hpp"
#include "xr_safe.hpp"

#include <cpp11.hpp>

#include <stdexcept>

namespace xeus_r::r
{
    void native_renderer::prepare(SEXP value)
    {
        if (m_call)
        {
            throw std::logic_error(
                "A rendering call is already pending"
            );
        }

        safe_execute([&]() {
            if (!m_result_slot)
            {
                m_result_slot.emplace(
                    cpp11::safe[Rf_allocVector](VECSXP, 1)
                );
            }

            cpp11::sexp package =
                cpp11::as_sexp("hera");

            cpp11::sexp ns =
                cpp11::safe[R_FindNamespace](package);

            cpp11::sexp render_fn =
                cpp11::safe[Rf_eval](
                    Rf_install("render_value"),
                    ns
                );

            cpp11::sexp quote_fn =
                cpp11::safe[Rf_findFun](
                    Rf_install("quote"),
                    R_BaseEnv
                );

            cpp11::sexp argument =
                cpp11::safe[Rf_lang2](
                    quote_fn.data(),
                    value
                );

            cpp11::sexp call =
                cpp11::safe[Rf_lang2](
                    render_fn.data(),
                    argument.data()
                );

            m_call.emplace(std::move(call));
        });

        m_aborted = false;
        m_has_result = false;
    }

        SEXP native_renderer::evaluate_call(void* data)
    {
        auto* context =
            static_cast<evaluation_context*>(data);

        auto* self = context->self;

        self->m_evaluating = true;

        R_Srcref = R_NilValue;

        const auto result = native_eval(
            self->m_call->data(),
            R_GlobalEnv,
            self->m_result_slot->data()
        );

        self->m_has_result = true;

        return result.value;
    }

    void native_renderer::evaluation_cleanup(
        void* data,
        Rboolean jump
    )
    {
        auto* context =
            static_cast<evaluation_context*>(data);

        auto* self = context->self;

        self->m_evaluating = false;

        R_Srcref = context->previous_srcref;
        R_Visible = context->previous_visible;

        if (jump)
        {
            self->m_aborted = true;
            self->m_has_result = false;
        }
    }

    void native_renderer::evaluate()
    {
        if (!m_call || m_evaluating ||
            m_aborted || m_has_result)
        {
            throw std::logic_error(
                "No pending rendering evaluation"
            );
        }

        evaluation_context context{
            this,
            PROTECT(R_Srcref),
            R_Visible
        };

        R_UnwindProtect(
            evaluate_call,
            &context,
            evaluation_cleanup,
            &context,
            nullptr
        );

        UNPROTECT(1);
    }

        rendered_value native_renderer::result() const
    {
        if (!m_has_result)
        {
            throw std::logic_error(
                "No rendering result"
            );
        }

        return safe_execute([&]() {
            cpp11::list fields(
                VECTOR_ELT(m_result_slot->data(), 0)
            );

            return rendered_value{
                cpp11::as_cpp<std::string>(fields.at(0)),
                cpp11::as_cpp<std::string>(fields.at(1))
            };
        });
    }

    void native_renderer::clear()
    {
        if (m_evaluating)
        {
            throw std::logic_error(
                "Cannot clear an active renderer"
            );
        }

        if (m_result_slot)
        {
            SET_VECTOR_ELT(
                m_result_slot->data(),
                0,
                R_NilValue
            );
        }

        m_call.reset();

        m_aborted = false;
        m_has_result = false;
    }

    bool native_renderer::evaluating() const noexcept
    {
        return m_evaluating;
    }

    bool native_renderer::aborted() const noexcept
    {
        return m_aborted;
    }

    bool native_renderer::has_result() const noexcept
    {
        return m_has_result;
    }
}