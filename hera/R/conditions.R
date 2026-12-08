conditions_initialize <- function() {
  globalCallingHandlers(
    error = conditions_observe,
    interrupt = conditions_observe
  )

  invisible(NULL)
}

conditions_observe <- function(cnd) {
  cell <- the$cell

  if (!is.null(cell)) {
    cell$condition <- cnd
  }

  invisible(NULL)
}

conditions_reset <- function() {
  cell <- the$cell

  if (!is.null(cell)) {
    cell$condition <- NULL
    cell$previous_traceback <- conditions_traceback()
  }

  invisible(NULL)
}

conditions_traceback <- function() {
  get0(".Traceback", envir = baseenv(), inherits = FALSE)
}

conditions_snapshot <- function() {
  cell <- the$cell

  if (is.null(cell)) {
    return(NULL)
  }

  list(
    condition = cell$condition,
    previous = cell$previous_traceback,
    current = conditions_traceback()
  )
}

conditions_format_name <- function(cnd) {
  class(cnd)[[1L]]
}

conditions_format_message <- function(cnd) {
  message <- conditionMessage(cnd)

  if (is.null(message) && inherits(cnd, "interrupt")) {
    return("Interrupted")
  }

  paste(message, collapse = "\n")
}

conditions_format_traceback <- function(trace) {
  if (length(trace) == 0L) {
    return(character())
  }

  utils::capture.output(base::traceback(x = trace))
}
