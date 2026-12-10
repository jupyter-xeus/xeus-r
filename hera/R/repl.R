# Result delivery state of the native REPL.
#
# The kernel evaluates each top-level expression of a cell itself, then
# hands the value back to R's REPL as a short expression that reads it
# from this state (`hera:::the$repl$value`), so that R prints it, sets
# `.Last.value` and runs task callbacks as for any top-level expression.
# A task callback records whether that expression completed.
#
# The kernel owns the state environment and attaches it here, in hera's
# namespace rather than in the global environment, so that clearing the
# workspace does not break execution. The completion callback is
# registered again before each delivery if user code removed it.

repl_completion_callback <- "xeus_r_repl_completion"

repl_attach <- function(state) {
  stopifnot(is.environment(state))

  if (!is.null(the$repl)) {
    cli::cli_abort("The native REPL state is already attached.")
  }

  the$repl <- state

  repl_ensure_completion()
}

repl_ensure_completion <- function() {
  state <- the$repl

  if (is.null(state)) {
    cli::cli_abort("The native REPL state is not attached.")
  }

  if (!repl_completion_callback %in% getTaskCallbackNames()) {
    addTaskCallback(
      function(expr, value, ok, visible) {
        if (sys.nframe() == 1L) {
          state$completed <- ok
        }

        TRUE
      },
      name = repl_completion_callback
    )
  }

  invisible(NULL)
}

repl_detach <- function() {
  if (repl_completion_callback %in% getTaskCallbackNames()) {
    removeTaskCallback(repl_completion_callback)
  }

  the$repl <- NULL

  invisible(NULL)
}
