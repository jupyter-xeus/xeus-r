#ifndef XEUS_R_REPL_HPP
#define XEUS_R_REPL_HPP

#include <optional>
#include <string>

#include <cpp11.hpp>
#include <R_ext/Parse.h>

namespace xeus_r::r
{
    // The name of the source file of a cell, in srcrefs, tracebacks
    // and parse error messages.
    std::string cell_filename(int execution_count);

    class repl
    {
    public:
        repl() = default;
        ~repl() = default;

        repl(const repl&) = delete;
        repl& operator=(const repl&) = delete;

        repl(repl&&) = delete;
        repl& operator=(repl&&) = delete;

        ParseStatus parse(
            const std::string& code,
            int execution_count
        );

        // Takes `expressions`, an expression vector, as the cell's code,
        // as parse() does for code that R parses.
        void load(
            cpp11::sexp expressions,
            int execution_count
        );

        bool has_cell() const noexcept;
        bool has_next() const noexcept;

        void clear();

        R_xlen_t size() const noexcept;
        R_xlen_t position() const noexcept;

        SEXP expression() const;
        SEXP srcref() const;

        void advance();

        struct evaluation_result
        {
            SEXP value;
            bool visible;
            // The cell's expression, protected until clear().
            SEXP expression;
        };

        evaluation_result evaluate_next();

        bool aborted() const noexcept;

        bool has_result() const noexcept;
        evaluation_result result() const;
        bool evaluating() const noexcept;

    private:
        std::optional<cpp11::sexp> m_expressions;

        R_xlen_t m_index = 0;
        int m_execution_count = 0;

        struct evaluation_context
        {
            repl* self;
            SEXP expression;
            SEXP srcref;
            SEXP previous_srcref;
            bool visible = false;
        };

        static SEXP evaluate_expression(void* data);

        static void evaluation_cleanup(
            void* data,
            Rboolean jump
        );

        bool m_aborted = false;
        std::optional<cpp11::sexp> m_result_slot;

        bool m_has_result = false;
        bool m_result_visible = false;
        bool m_evaluating = false;
    };
}

#endif
