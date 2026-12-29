#include "xr_task_callbacks.hpp"

#include <algorithm>
#include <memory>
#include <vector>

#include <R_ext/Callbacks.h>

namespace xeus_r::r::task_callbacks
{
    namespace
    {
        constexpr const char* callback_name = "xeus_r_repl_completion";

        // A callback as it was registered.
        struct registration
        {
            R_ToplevelCallback cb;
            void* data;
            void (*finalizer)(void*);
        };

        // The elements of R's list that the kernel knows, in the order of
        // the list. R appends new ones: they follow the last one known.
        std::vector<R_ToplevelCallbackEl*> known;

        // The kernel's own element, or null when it is not registered.
        R_ToplevelCallbackEl* own = nullptr;

        struct
        {
            SEXP expression = nullptr;
            bool shown = false;
            const void* context = nullptr;
            bool completed = false;
        } task;

        // False for expressions evaluated elsewhere, such as at a browser()
        // prompt while the value is printed.
        bool in_task() noexcept
        {
            return task.expression != nullptr &&
                task.context == R_GlobalContext;
        }

        void forget(const R_ToplevelCallbackEl* element) noexcept
        {
            known.erase(
                std::remove(known.begin(), known.end(), element),
                known.end()
            );
        }

        Rboolean complete(SEXP, SEXP, Rboolean succeeded, Rboolean, void*)
        {
            if (in_task())
            {
                task.completed = succeeded == TRUE;
            }

            return TRUE;
        }

        void release_own(void*)
        {
            forget(own);
            own = nullptr;
        }

        void find_new() noexcept;

        // No nontrivially destructible automatic objects may be live here:
        // a callback may jump.
        Rboolean call(
            SEXP expression,
            SEXP value,
            Rboolean succeeded,
            Rboolean visible,
            void* data
        )
        {
            const auto* original = static_cast<registration*>(data);

            if (in_task())
            {
                expression = task.expression;
                visible = task.shown ? TRUE : FALSE;
            }

            // R keeps the element, hence `data`, until this returns, even
            // when the callback removes itself.
            const Rboolean again = original->cb(
                expression,
                value,
                succeeded,
                visible,
                original->data
            );

            // R calls a callback registered by this one next.
            find_new();

            return again;
        }

        // R frees the element after this.
        void release(void* data)
        {
            std::unique_ptr<registration> original(
                static_cast<registration*>(data)
            );

            known.erase(
                std::remove_if(
                    known.begin(),
                    known.end(),
                    [data](const R_ToplevelCallbackEl* element) {
                        return element->data == data;
                    }
                ),
                known.end()
            );

            if (original->finalizer != nullptr)
            {
                original->finalizer(original->data);
            }
        }

        void find_new() noexcept
        {
            if (known.empty())
            {
                return;
            }

            for (auto* element = known.back()->next;
                 element != nullptr;
                 element = element->next)
            {
                known.push_back(element);

                element->data = new registration{
                    element->cb,
                    element->data,
                    element->finalizer
                };
                element->cb = call;
                element->finalizer = release;
            }
        }
    }

    void attach()
    {
        find_new();

        if (own == nullptr)
        {
            known.reserve(known.size() + 1);

            own = Rf_addTaskCallback(
                complete,
                nullptr,
                release_own,
                callback_name,
                nullptr
            );

            known.push_back(own);
        }
    }

    void detach()
    {
        end();

        for (auto* element : known)
        {
            if (element == own)
            {
                continue;
            }

            std::unique_ptr<registration> original(
                static_cast<registration*>(element->data)
            );

            element->cb = original->cb;
            element->data = original->data;
            element->finalizer = original->finalizer;
        }

        known.clear();

        if (own != nullptr)
        {
            Rf_removeTaskCallbackByName(callback_name);
        }
    }

    void begin(
        SEXP expression,
        bool shown,
        const void* context
    ) noexcept
    {
        task = {expression, shown, context, false};
    }

    bool end() noexcept
    {
        const bool completed = task.completed;

        task = {};

        return completed;
    }
}
