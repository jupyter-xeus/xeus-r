# The kernel's log: lines with a level, written to the kernel's stderr,
# which the Jupyter server shows, and to the file XEUS_R_LOG_FILE names
# (src/xr_log.cpp). It is not the notebook's output.
#
# The level is options(xeusr.log_level =), or else the environment
# variable XEUS_R_LOG_LEVEL, which a kernelspec can set, or else
# "warning": one of "off", "error", "warning", "info" or "debug", in any
# case. A message is written when its level is at most that one.

log_levels <- c(off = 0L, error = 1L, warning = 2L, info = 3L, debug = 4L)

# The current log level, as an integer. An unknown level is "warning".
log_threshold <- function() {
  level <- getOption("xeusr.log_level")

  if (is.null(level)) {
    level <- Sys.getenv("XEUS_R_LOG_LEVEL", "warning")
  }

  level <- if (is.character(level) && length(level) == 1L) {
    tolower(level)
  } else {
    NA_character_
  }

  if (is.na(level) || !level %in% names(log_levels)) {
    return(log_levels[["warning"]])
  }

  log_levels[[level]]
}

log_check_level <- function(level) {
  messaging <- setdiff(names(log_levels), "off")

  if (
    !is.character(level) ||
      length(level) != 1L ||
      is.na(level) ||
      !level %in% messaging
  ) {
    cli::cli_abort(
      "{.arg level} must be one of {.or {.val {messaging}}}.",
      call = NULL
    )
  }

  level
}

# Whether the log level lets a message at `level` through now.
log_enabled <- function(level) {
  log_levels[[log_check_level(level)]] <= log_threshold()
}

# Writes `message`, lines of text, at `level` if the log level lets it
# through. Returns, invisibly, whether it was written, to stderr or to the
# file. Logging never fails its caller, and does nothing outside a kernel,
# as in the runtime's tests.
log_write <- function(level, message) {
  if (!log_enabled(level) || !is_xeusr()) {
    return(invisible(FALSE))
  }

  message <- paste(as.character(message), collapse = "\n")
  written <- tryCatch(
    isTRUE(kernel_call("xeusr_log", toupper(level), message)),
    error = function(cnd) FALSE
  )

  invisible(written)
}

# The kernel's own loggers. The message is interpolated in the caller's
# frame, as cli::format_inline() does, only if it is written.
logger <- function(level) {
  force(level)

  function(..., .envir = parent.frame()) {
    if (log_enabled(level)) {
      log_write(level, cli::format_inline(..., .envir = .envir))
    }

    invisible(NULL)
  }
}

log_debug <- logger("debug")
log_info <- logger("info")
log_warning <- logger("warning")
log_error <- logger("error")
