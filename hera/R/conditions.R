# Condition observation and uncaught error presentation.
#
# R owns execution semantics; the host owns presentation.
#
# hera observes error and interrupt conditions through global calling
# handlers registered after any existing global handlers, so that other
# handlers (including those able to invoke restarts) run first.
#
# When the host presents uncaught errors itself (for example as a
# Jupyter error message), hera suppresses only R's console rendering of
# an error that is about to terminate the current cell, by turning off
# `show.error.messages` until the host returns to its top-level prompt.
# R's default error handler still runs unchanged: it updates
# `geterrmessage()`, runs `getOption("error")`, prints deferred
# warnings, records `.Traceback` and jumps to a restart or top level.
#
# Must be called without condition handlers on the stack.
conditions_initialize <- function(present_errors = FALSE) {
  stopifnot(is.logical(present_errors), length(present_errors) == 1L)

  handlers <- globalCallingHandlers(NULL)
  do.call(globalCallingHandlers, conditions_handlers_append(handlers))

  the$present_errors <- isTRUE(present_errors)

  invisible(NULL)
}

# Removes previously registered hera handlers, then appends hera's
# handlers after all others, preserving their relative order.
conditions_handlers_append <- function(handlers) {
  ours <- conditions_handlers()

  keep <- !vapply(
    handlers,
    function(handler) {
      any(vapply(ours, identical, logical(1L), handler))
    },
    logical(1L)
  )

  c(handlers[keep], ours)
}

conditions_handlers <- function() {
  list(
    error = conditions_handle_error,
    interrupt = conditions_observe
  )
}

conditions_observe <- function(cnd) {
  cell <- the$cell

  if (!is.null(cell)) {
    cell$condition <- cnd
  }

  invisible(NULL)
}

conditions_handle_error <- function(cnd) {
  conditions_observe(cnd)
  conditions_presentation_begin()

  invisible(NULL)
}

# Called from the last global error handler, immediately before R's
# default error handling. Returns TRUE if console presentation was
# suppressed.
conditions_presentation_begin <- function() {
  if (!conditions_presentation_applies()) {
    return(invisible(FALSE))
  }

  the$error_presentation <- list(
    show_error_messages = getOption("show.error.messages")
  )

  options(show.error.messages = FALSE)

  invisible(TRUE)
}

conditions_presentation_applies <- function() {
  # The host does not present errors (e.g. an ordinary R session).
  if (!isTRUE(the$present_errors)) {
    return(FALSE)
  }

  # Errors outside a notebook cell keep console presentation.
  if (is.null(the$cell)) {
    return(FALSE)
  }

  # Already suppressed, awaiting restoration.
  if (!is.null(the$error_presentation)) {
    return(FALSE)
  }

  # The user disabled error messages: nothing to suppress.
  if (!isTRUE(getOption("show.error.messages"))) {
    return(FALSE)
  }

  # R's default handler jumps to these restarts instead of top level.
  # The error does not terminate the cell, so the console remains the
  # only place where it is presented.
  if (
    !is.null(findRestart("browser")) ||
      !is.null(findRestart("tryRestart"))
  ) {
    return(FALSE)
  }

  TRUE
}

# Called by the host whenever it regains control at a console prompt,
# before reading further user input. Idempotent.
#
# Restores the user's setting unless it was changed after suppression.
conditions_presentation_end <- function() {
  state <- the$error_presentation

  if (is.null(state)) {
    return(invisible(FALSE))
  }

  the$error_presentation <- NULL

  if (identical(getOption("show.error.messages"), FALSE)) {
    options(show.error.messages = state$show_error_messages)
  }

  invisible(TRUE)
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

conditions_format_traceback <- function(trace, max_frames = 100L) {
  stopifnot(
    is.numeric(max_frames),
    length(max_frames) == 1L,
    is.finite(max_frames),
    max_frames >= 2L,
    max_frames == floor(max_frames)
  )

  n <- length(trace)

  if (n == 0L) {
    return(character())
  }

  if (n <= max_frames) {
    return(conditions_format_frames(trace))
  }

  trace <- as.list(trace)

  n_inner <- max_frames %/% 2L
  n_outer <- max_frames - n_inner
  n_omitted <- n - max_frames

  c(
    conditions_format_frames(
      head(trace, n_inner),
      offset = n - n_inner
    ),
    sprintf(
      ngettext(
        n_omitted,
        "... %d traceback frame omitted ...",
        "... %d traceback frames omitted ..."
      ),
      n_omitted
    ),
    conditions_format_frames(
      tail(trace, n_outer)
    )
  )
}

conditions_format_frames <- function(trace, offset = 0L) {
  if (offset == 0L) {
    return(utils::capture.output(base::traceback(x = trace)))
  }

  n <- length(trace)

  unlist(
    lapply(seq_along(trace), function(i) {
      lines <- utils::capture.output(
        base::traceback(x = trace[i])
      )

      # A single-frame traceback starts with "1: ".
      # Replace its label and adjust continuation indentation
      # to preserve the original frame number.
      label <- paste0(n - i + 1L + offset, ": ")

      lines[[1L]] <- paste0(
        label,
        substring(lines[[1L]], 4L)
      )

      if (length(lines) > 1L) {
        lines[-1L] <- paste0(
          strrep(" ", nchar(label) - 3L),
          lines[-1L]
        )
      }

      lines
    }),
    use.names = FALSE
  )
}
