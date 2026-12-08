conditions_initialize <- function() {
  globalCallingHandlers(error = conditions_observe_error)
  invisible(NULL)
}

conditions_observe_error <- function(cnd) {
  cell <- the$cell

  if (!is.null(cell)) {
    cell$error_condition <- cnd
  }

  invisible(NULL)
}

conditions_reset <- function() {
  cell <- the$cell

  if (!is.null(cell)) {
    cell$error_condition <- NULL
  }

  invisible(NULL)
}

conditions_error <- function() {
  cell <- the$cell

  if (is.null(cell)) {
    return(NULL)
  }

  cell$error_condition
}

conditions_diagnostics <- function() {
  cnd <- conditions_error()

  if (is.null(cnd)) {
    return(NULL)
  }

  list(
    name = class(cnd)[[1L]],
    message = paste(conditionMessage(cnd), collapse = "\n")
  )
}
