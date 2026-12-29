# Result delivery state of the native REPL.
#
# The kernel evaluates each top-level expression of a cell itself, then
# hands the value back to R's REPL as a short expression that reads it
# from this state, so that R prints it, sets `.Last.value` and runs task
# callbacks as for any top-level expression. The callbacks receive the
# expression of the cell instead of that one (src/xr_task_callbacks.cpp).
#
# The kernel owns the state environment and attaches it to the runtime,
# out of the user's workspace, so that clearing the workspace does not
# break execution. The expression reaches it through tools:xeus-r
# (api.R): `base::as.environment("tools:xeus-r")$.xr.runtime$the$repl$value`.
# Before each delivery, tools:xeus-r is attached again if user code
# detached it.

repl_attach <- function(state) {
  stopifnot(is.environment(state))

  if (!is.null(the$repl)) {
    cli::cli_abort("The native REPL state is already attached.")
  }

  the$repl <- state

  repl_ensure_api()
}

repl_ensure_api <- function() {
  if (is.null(the$repl)) {
    cli::cli_abort("The native REPL state is not attached.")
  }

  api_attach()

  invisible(NULL)
}

repl_detach <- function() {
  the$repl <- NULL

  invisible(NULL)
}
