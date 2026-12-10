logger <- function(level, name) {
  function(...) {
    if (isTRUE(getOption('jupyter.log_level') >= level)) {
      # Interpolated in the caller's frame, as cli::format_inline() does.
      msg <- cli::format_inline(..., .envir = parent.frame())
      hera_dot_call("xeusr_log", name, msg)
    }
    invisible(NULL)
  }
}

log_debug <- logger(3L, 'DEBUG')
log_info <- logger(2L, 'INFO')
log_error <- logger(1L, 'ERROR')
