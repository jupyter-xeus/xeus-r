# Result delivery state of the native REPL.
#
# The kernel evaluates each top-level expression of a cell itself, then
# hands the value back to R's REPL as a short expression that reads it
# from this state, so that R prints it, sets `.Last.value` and runs task
# callbacks as for any top-level expression. A task callback records
# whether that expression completed.
#
# The kernel owns the state environment and attaches it to the runtime,
# out of the user's workspace, so that clearing the workspace does not
# break execution. The expression reaches it through tools:xeus-r
# (api.R): `base::as.environment("tools:xeus-r")$.xr.runtime$the$repl$value`.
# Before each delivery, tools:xeus-r is attached and the completion
# callback registered again, if user code removed them.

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

  api_attach()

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
