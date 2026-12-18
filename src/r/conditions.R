# Condition observation and uncaught error presentation.
#
# R owns execution semantics; the host owns presentation.
#
# The kernel observes error and interrupt conditions through global calling
# handlers registered after any existing global handlers, so that other
# handlers (including those able to invoke restarts) run first.
#
# When the host presents uncaught errors itself (for example as a
# Jupyter error message), the kernel suppresses only R's console rendering of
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

# Removes previously registered kernel handlers, then appends the kernel's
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

# The handlers packages register for uncaught errors, with
# on_uncaught_error().
conditions_init <- function() {
  the$uncaught_handlers <- handlers_new()

  invisible(NULL)
}

# A registry of handlers, which are called in the order they were
# registered. `.count` numbers them: ls() does not list it.
handlers_new <- function() {
  registry <- new.env(parent = emptyenv())
  registry$.count <- 0L
  registry
}

# Adds `handler` to `registry`. Returns, invisibly, a function without
# arguments that removes it.
handlers_add <- function(registry, handler) {
  stopifnot(is.function(handler))

  registry$.count <- registry$.count + 1L
  key <- sprintf("%08d", registry$.count)
  registry[[key]] <- handler

  invisible(function() {
    if (exists(key, envir = registry, inherits = FALSE)) {
      rm(list = key, envir = registry)
    }
    invisible(NULL)
  })
}

# The handlers of `registry`, in the order they were registered.
handlers_list <- function(registry) {
  if (is.null(registry)) {
    return(list())
  }
  mget(sort(ls(registry)), envir = registry)
}

# Registers `handler`, a function of the condition, to be called for each
# uncaught error: an error about to terminate the current cell. It is
# called from the kernel's global error handler, with the stack of the
# error still in place, before the error is reported: what it displays
# shows before the error. It only observes: it is called with
# conditions_call_observer(), so that R's error handling goes on after it,
# whatever it does. An error in it is logged.
#
# Code R cannot parse is an uncaught error too, of class xeusr_parse_error
# (conditions_parse_error()).
#
# Returns, invisibly, a function without arguments that removes it.
on_uncaught_error <- function(handler) {
  handlers_add(the$uncaught_handlers, handler)
}

# Calls the handlers of uncaught errors, for an error that terminates the
# cell, from the kernel's error handler running in frame `frame`. Not
# outside a cell, and not for an error that R's default handler sends to a
# restart rather than to top level. While they run, the error and its frame
# are kept, so that error_data() can capture its trace for them.
conditions_uncaught <- function(cnd, frame) {
  handlers <- handlers_list(the$uncaught_handlers)
  if (
    length(handlers) == 0L ||
      is.null(the$cell) ||
      conditions_restart_resumes()
  ) {
    return(invisible(NULL))
  }

  the$uncaught_error <- list(cnd = cnd, frame = frame)
  on.exit(the$uncaught_error <- NULL, add = TRUE)
  for (handler in handlers) {
    conditions_call_observer(handler, list(cnd), "An uncaught error")
  }

  invisible(NULL)
}

# Calls `handler` with `args`, so that it can only observe: in a kernel,
# through the xeusr_call_observer() routine, under R_ToplevelExec(). The
# restarts and calling handlers established outside are not available to
# it, so it cannot recover from the error, and an error or a jump in it
# stops there, without leaving the caller. The stack is still in place.
# What failed is logged, as `what` handler. Outside a kernel, as in the
# runtime's tests, it is called directly.
conditions_call_observer <- function(handler, args, what) {
  failure <- NULL
  observe <- function() {
    tryCatch(
      do.call(handler, args),
      error = function(e) failure <<- conditionMessage(e)
    )
    invisible(NULL)
  }

  returned <- if (is_xeusr()) {
    kernel_call("xeusr_call_observer", observe)
  } else {
    observe()
    TRUE
  }

  if (!is.null(failure)) {
    log_error("{what} handler failed: {failure}")
  } else if (!isTRUE(returned)) {
    log_error("{what} handler did not return")
  }

  invisible(NULL)
}

conditions_handle_error <- function(cnd) {
  frame <- sys.nframe()

  # An error signalled while suppression is active comes from code run
  # during the unwind of the terminating error (on.exit expressions,
  # finally clauses, options(error)). Keep the terminating condition for
  # the error reply, and let R present the secondary error on the
  # console, as it would without suppression.
  if (!is.null(the$error_presentation)) {
    conditions_presentation_release()
    return(invisible(NULL))
  }

  conditions_observe(cnd)

  # The calls that led to the error, while a frontend extension wants
  # them (error_data.R).
  if (error_data_enabled()) {
    error_data_capture(cnd, frame)
  }

  # signalCondition() runs calling handlers and returns: R's default
  # error handling does not follow, so there is nothing to suppress.
  # rlang's abort() is the exception: after signalling, it prints the
  # error itself unless show.error.messages is FALSE, then terminates
  # with a condition that does not reach this handler.
  if (conditions_signalled_without_default(frame)) {
    if (conditions_signalled_by_rlang_abort(frame)) {
      conditions_uncaught(cnd, frame)
      conditions_presentation_begin()
    }

    return(invisible(NULL))
  }

  conditions_uncaught(cnd, frame)
  conditions_presentation_begin()

  invisible(NULL)
}

# TRUE if the handler running in frame `frame` was invoked directly by
# signalCondition().
conditions_signalled_without_default <- function(frame) {
  frame > 1L &&
    identical(sys.function(frame - 1L), base::signalCondition)
}

# TRUE if the handler running in frame `frame` was invoked by the
# signalCondition() call of rlang's abort(), whose signal_abort() then
# prints the error unless show.error.messages is FALSE, and calls
# stop() with a fallback condition that is not an error.
conditions_signalled_by_rlang_abort <- function(frame) {
  signal_abort <- get0(
    "signal_abort",
    envir = asNamespace("rlang"),
    mode = "function",
    inherits = FALSE
  )

  frame > 2L &&
    !is.null(signal_abort) &&
    identical(sys.function(frame - 2L), signal_abort)
}

# Called from the last global error handler, immediately before R's
# default error handling. Returns TRUE if console presentation was
# suppressed.
conditions_presentation_begin <- function() {
  if (!conditions_presentation_applies()) {
    return(invisible(FALSE))
  }

  the$error_presentation <- list(
    show_error_messages = getOption("show.error.messages"),
    released = FALSE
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

  # R's default handler jumps to a restart rather than top level: the
  # error does not terminate the cell, so the console remains the only
  # place where it is presented.
  if (conditions_restart_resumes()) {
    return(FALSE)
  }

  TRUE
}

# Mirrors try_jump_to_restart() in R's errors.c: R's default error
# handler jumps to the first restart named "browser", "tryRestart" or
# "abort" (for example source(catch.aborts = TRUE)). computeRestarts()
# also reports a synthetic "abort" restart for top level, which has no
# exit point and is ignored.
conditions_restart_resumes <- function() {
  for (restart in computeRestarts()) {
    name <- restart[[1L]]

    if (name %in% c("browser", "tryRestart")) {
      return(TRUE)
    }

    if (identical(name, "abort") && !is.null(restart[[2L]])) {
      return(TRUE)
    }
  }

  FALSE
}

# Restores console presentation while keeping the suppression state, so
# that later errors in the same unwind are not suppressed again.
conditions_presentation_release <- function() {
  state <- the$error_presentation

  if (is.null(state) || isTRUE(state$released)) {
    return(invisible(FALSE))
  }

  if (identical(getOption("show.error.messages"), FALSE)) {
    options(show.error.messages = state$show_error_messages)
  }

  state$released <- TRUE
  the$error_presentation <- state

  invisible(TRUE)
}

# Called by the host whenever it regains control at a console prompt,
# before reading further user input. Idempotent.
#
# Suppression only ever turns a TRUE setting into FALSE, so restoration
# sets the option back to TRUE if it is still FALSE. A user who
# explicitly sets it to FALSE while suppression is active (for example
# in an options(error) handler) cannot be distinguished from the
# suppression itself, and is overridden.
conditions_presentation_end <- function() {
  state <- the$error_presentation

  if (is.null(state)) {
    return(invisible(FALSE))
  }

  conditions_presentation_release()
  the$error_presentation <- NULL

  invisible(TRUE)
}

conditions_reset <- function() {
  cell <- the$cell

  if (!is.null(cell)) {
    cell$condition <- NULL
    cell$error_trace <- NULL
    cell$error_trace_top <- 0L
    cell$error_cnd <- NULL
    cell$error_text <- NULL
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

# R's error for code that R's parser rejected, as c(name, message), or
# NULL if parse() accepts it. The message names the cell's source file,
# with the line and column of the error. The kernel reports it only when
# it could not signal the error from the cell (conditions_parse_error_cell()).
conditions_parse_diagnostics <- function(code, filename) {
  tryCatch(
    {
      parse(text = code, srcfile = srcfilecopy(filename, code))
      NULL
    },
    error = function(cnd) {
      c(conditions_format_name(cnd), conditions_format_message(cnd))
    }
  )
}

# The code the kernel runs in place of a cell whose code R cannot parse, as
# an expression vector, or NULL if parse() accepts it. It signals the
# error as R's console does for a line it cannot parse: calling handlers,
# global ones included, see it, then R's default error handling ends the
# cell. Its two internal calls run at top level, without a frame: the
# code never ran, so the error has no traceback. Code that is incomplete,
# which a console would wait to complete, is an error in a cell.
conditions_parse_error_cell <- function(code, filename, incomplete = FALSE) {
  cnd <- conditions_parse_error(code, filename, incomplete)
  if (is.null(cnd)) {
    return(NULL)
  }

  message <- conditionMessage(cnd)
  internal <- function(call) {
    as.call(list(base::.Internal, call))
  }
  signal <- as.call(list(quote(.signalCondition), cnd, message, NULL))
  stop <- as.call(list(quote(.dfltStop), message, NULL))

  as.expression(list(
    as.call(list(base::`{`, internal(signal), internal(stop)))
  ))
}

# The error for code that R cannot parse, of class xeusr_parse_error, or
# NULL if parse() accepts it. Its message is R's error from parse(), which
# names the cell's source file, with the line and column of the error, and
# shows the lines that lead to it. It keeps what happened:
#
# - code: the cell's code.
# - filename: the cell's source file.
# - line, column: where R's parser reports the error, or NA when its message
#   doesn't say. For "unexpected end of input", the line after the last one
#   and column 0; for an unterminated string, where the string starts.
# - reason: what R's parser found there, as "unexpected '*'",
#   "unexpected INCOMPLETE_STRING" or "pipe placeholder can only be used as
#   a named argument". It is R's text, in the session's language.
# - incomplete: TRUE if the code is only incomplete, as `f(` or an
#   unterminated string.
conditions_parse_error <- function(code, filename, incomplete = FALSE) {
  parse_error <- tryCatch(
    {
      parse(text = code, srcfile = srcfilecopy(filename, code))
      NULL
    },
    error = identity
  )
  if (is.null(parse_error)) {
    return(NULL)
  }

  message <- conditionMessage(parse_error)
  location <- conditions_parse_location(message, filename)

  errorCondition(
    message,
    class = "xeusr_parse_error",
    call = NULL,
    code = code,
    filename = filename,
    line = location$line,
    column = location$column,
    reason = location$reason,
    incomplete = isTRUE(incomplete)
  )
}

# The line, the column and the reason of R's error from parse(). R gives
# them in two forms: errors of its grammar read
# "<filename>:<line>:<column>: <reason>", followed by the lines that lead
# to the error, and errors of its lexer or of the code it builds, such as
# an unknown escape in a string or a misused pipe placeholder, read
# "<reason> (<filename>:<line>:<column>)". Without either, the line and
# the column are NA, and the reason is the message's first line.
conditions_parse_location <- function(message, filename) {
  first <- strsplit(message, "\n", fixed = TRUE)[[1L]][[1L]]
  location <- list(line = NA_integer_, column = NA_integer_, reason = first)

  prefix <- paste0(filename, ":")
  if (startsWith(first, prefix)) {
    rest <- substring(first, nchar(prefix) + 1L)
    parts <- regmatches(rest, regexec("^([0-9]+):([0-9]+): (.*)$", rest))[[1L]]
    if (length(parts) == 4L) {
      return(list(
        line = as.integer(parts[[2L]]),
        column = as.integer(parts[[3L]]),
        reason = parts[[4L]]
      ))
    }
  }

  parts <- regmatches(
    first,
    regexec("^(.*) \\((.*):([0-9]+):([0-9]+)\\)$", first)
  )[[1L]]
  if (length(parts) == 5L && identical(parts[[3L]], filename)) {
    return(list(
      line = as.integer(parts[[4L]]),
      column = as.integer(parts[[5L]]),
      reason = parts[[2L]]
    ))
  }

  location
}

# The lines of an uncaught error's output, as R's console prints the error.
# Frontends show these lines instead of the error's name and message, so
# they carry the message. The kernel shows no more than a console: a richer
# display of errors is left to a frontend extension (#335).
#
# rlang prints its errors itself, with what the rlang_backtrace_on_error
# option asks for after the message: by default, interactively, a reminder
# to run rlang::last_trace(). It does so with functions it does not export,
# used here when they exist.
conditions_format_error <- function(cnd) {
  message <- if (inherits(cnd, "rlang_error")) {
    conditions_format_rlang_error(cnd)
  } else if (inherits(cnd, "error")) {
    call <- conditionCall(cnd)

    prefix <- if (is.null(call)) {
      "Error: "
    } else {
      paste0("Error in ", deparse(call, nlines = 1L)[[1L]], " : ")
    }

    paste0(prefix, conditions_message(cnd))
  } else {
    conditions_message(cnd)
  }

  strsplit(message, "\n", fixed = TRUE)[[1L]]
}

conditions_format_rlang_error <- function(cnd) {
  rlang_ns <- asNamespace("rlang")
  set_backtrace <- get0(
    "cnd_set_backtrace_on_error",
    rlang_ns,
    mode = "function",
    inherits = FALSE
  )
  peek_backtrace <- get0(
    "peek_backtrace_on_error",
    rlang_ns,
    mode = "function",
    inherits = FALSE
  )

  if (!is.null(set_backtrace) && !is.null(peek_backtrace)) {
    cnd <- tryCatch(set_backtrace(cnd, peek_backtrace()), error = function(e) {
      cnd
    })
    rlang::cnd_message(cnd, inherit = TRUE, prefix = TRUE)
  } else {
    rlang::cnd_message(cnd, prefix = TRUE)
  }
}

conditions_format_name <- function(cnd) {
  class(cnd)[[1L]]
}

# The error's message as plain text, without cli's styles, for the error
# reply's evalue.
conditions_format_message <- function(cnd) {
  cli::ansi_strip(conditions_message(cnd))
}

conditions_message <- function(cnd) {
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

# Called by the host when R asks for console input (readline(), menu(),
# scan(), browser(), ...) and the frontend does not answer input requests,
# as when Jupyter's allow_stdin is false. Signals an error, except at a
# browser() prompt: see below.
conditions_input_unavailable <- function() {
  # As in non-interactive R, browser() does not stop: the host answers
  # its prompt with c, which continues evaluation.
  if (conditions_in_browser()) {
    return(invisible(NULL))
  }

  cnd <- errorCondition(
    paste(
      "Console input is not available:",
      "the frontend does not answer input requests (allow_stdin is false)."
    ),
    class = "xeusr_input_unavailable",
    call = NULL
  )

  stop(cnd)
}

conditions_in_browser <- function() {
  !is.null(findRestart("browser"))
}
