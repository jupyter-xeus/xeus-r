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
    cell$previous_traceback <- conditions_traceback()
  }

  invisible(NULL)
}

conditions_traceback <- function() {
  get0(".Traceback", envir = baseenv(), inherits = FALSE)
}

conditions_error <- function() {
  cell <- the$cell

  if (is.null(cell)) {
    return(NULL)
  }

  cell$error_condition
}

conditions_snapshot <- function() {
  cell <- the$cell

  if (is.null(cell) || is.null(cell$error_condition)) {
    return(NULL)
  }

  list(
    condition = cell$error_condition,
    previous = cell$previous_traceback,
    current = conditions_traceback()
  )
}

conditions_format_name <- function(cnd) {
  class(cnd)[[1L]]
}

conditions_format_message <- function(cnd) {
  paste(conditionMessage(cnd), collapse = "\n")
}

conditions_format_traceback <- function(trace) {
  if (length(trace) == 0L) {
    return(character())
  }

  utils::capture.output(base::traceback(x = trace))
}
