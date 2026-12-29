#ifndef XEUS_R_STEPPING_HPP
#define XEUS_R_STEPPING_HPP

#ifndef R_NO_REMAP
#define R_NO_REMAP
#endif

#include <Rinternals.h>

// Exported by R but declared only in its private headers.
extern "C"
{
    int RDEBUG(SEXP x);
    void SET_RDEBUG(SEXP x, int v);
}

namespace xeus_r::r
{
    // Suspends stepping while the kernel runs R code of its own.
    //
    // After `s` at the prompt of a browser() called at top level, R steps
    // into the functions called from the global environment, until the user
    // answers `c`, even in later cells. The user means the calls of the cell,
    // but the kernel also calls functions from there, and R evaluates the
    // functions of active bindings there, whoever reads them.
    class suspended_stepping
    {
    public:
        suspended_stepping() noexcept
            : m_stepping(RDEBUG(R_GlobalEnv))
        {
            if (m_stepping)
            {
                SET_RDEBUG(R_GlobalEnv, 0);
            }
        }

        ~suspended_stepping()
        {
            if (m_stepping)
            {
                SET_RDEBUG(R_GlobalEnv, m_stepping);
            }
        }

        suspended_stepping(const suspended_stepping&) = delete;
        suspended_stepping& operator=(const suspended_stepping&) = delete;

    private:
        int m_stepping;
    };
}

#endif
