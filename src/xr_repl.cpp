#include "xr_repl.hpp"
#include "xr_safe.hpp"

#include <cpp11/function.hpp>

#include <stdexcept>

namespace xeus_r::r
{

std::string cell_filename(int execution_count)
{
    return "cell-" + std::to_string(execution_count) + ".R";
}

bool repl::has_cell() const noexcept
{
    return m_expressions.has_value();
}

void repl::clear()
{
    if (m_result_slot)
    {
        SET_VECTOR_ELT(
            m_result_slot->data(),
            0,
            R_NilValue
        );
    }

    m_has_result = false;
    m_result_visible = false;

    m_expressions.reset();
    m_index = 0;
    m_execution_count = 0;
    m_aborted = false;
}

R_xlen_t repl::size() const noexcept
{
    return has_cell()
        ? Rf_xlength(m_expressions->data())
        : 0;
}

bool repl::has_next() const noexcept
{
    return !m_aborted && m_index < size();
}

bool repl::aborted() const noexcept
{
    return m_aborted;
}

ParseStatus repl::parse(
    const std::string& code,
    int execution_count
)
{
    if (has_cell())
    {
        throw std::logic_error(
            "A cell is already pending"
        );
    }

    if (code.find('\0') != std::string::npos)
    {
        throw std::invalid_argument(
            "R source contains an embedded NUL"
        );
    }

    const auto filename = cell_filename(execution_count);

    ParseStatus status = PARSE_NULL;

    try
    {
        safe_execute([&]() {
            cpp11::sexp text = cpp11::as_sexp(code);

            auto srcfilecopy =
                cpp11::package("base")["srcfilecopy"];

            cpp11::sexp srcfile =
                srcfilecopy(filename, text);

            if (!m_result_slot)
            {
                m_result_slot.emplace(
                    cpp11::safe[Rf_allocVector](VECSXP, 1)
                );
            }

            cpp11::sexp expressions =
                cpp11::safe[R_ParseVector](
                    text,
                    -1,
                    &status,
                    srcfile
                );

            if (status == PARSE_OK)
            {
                m_expressions.emplace(std::move(expressions));
                m_index = 0;
                m_execution_count = execution_count;
            }
        });
    }
    catch (const evaluation_error&)
    {
        clear();
        return PARSE_ERROR;
    }

    return status;
}

void repl::load(
    cpp11::sexp expressions,
    int execution_count
)
{
    if (has_cell())
    {
        throw std::logic_error(
            "A cell is already pending"
        );
    }

    if (TYPEOF(expressions.data()) != EXPRSXP)
    {
        throw std::invalid_argument(
            "A cell's code must be an expression vector"
        );
    }

    safe_execute([&]() {
        if (!m_result_slot)
        {
            m_result_slot.emplace(
                cpp11::safe[Rf_allocVector](VECSXP, 1)
            );
        }
    });

    m_expressions.emplace(std::move(expressions));
    m_index = 0;
    m_execution_count = execution_count;
}

R_xlen_t repl::position() const noexcept
{
    return m_index;
}

SEXP repl::expression() const
{
    if (!has_next())
    {
        throw std::logic_error(
            "No pending expression"
        );
    }

    return VECTOR_ELT(m_expressions->data(), m_index);
}

SEXP repl::srcref() const
{
    if (!has_next())
    {
        throw std::logic_error(
            "No pending expression"
        );
    }

    SEXP refs = Rf_getAttrib(
        m_expressions->data(),
        Rf_install("srcref")
    );

    if (TYPEOF(refs) != VECSXP ||
        m_index >= Rf_xlength(refs))
    {
        return R_NilValue;
    }

    return VECTOR_ELT(refs, m_index);
}

void repl::advance()
{
    if (!has_next())
    {
        throw std::logic_error(
            "No pending expression"
        );
    }

    ++m_index;
}

bool repl::has_result() const noexcept
{
    return m_has_result;
}

repl::evaluation_result repl::result() const
{
    if (!has_result())
    {
        throw std::logic_error(
            "No evaluation result"
        );
    }

    return {
        VECTOR_ELT(m_result_slot->data(), 0),
        m_result_visible,
        VECTOR_ELT(m_expressions->data(), m_index - 1)
    };
}

bool repl::evaluating() const noexcept
{
    return m_evaluating;
}

}
