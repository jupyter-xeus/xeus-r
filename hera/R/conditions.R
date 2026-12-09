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
