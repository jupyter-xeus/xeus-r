# The structure of errors, for frontend extensions.
#
# The kernel shows an uncaught error as R's console prints it
# (conditions.R). A frontend extension, such as
# r-jupyter/jupyterlab-r-errors, can show it better from its structure: the
# kernel publishes it as a display_data output, with the MIME type
# application/vnd.r-jupyter.error+json, before the error output. It does so
# while an extension asks for it over a comm to the r-jupyter.errors target,
# or when the xeusr.error_data option is TRUE, and never when it is FALSE.
#
# The comm and the data format are specified in
# https://github.com/r-jupyter/jupyterlab-r-errors/blob/main/docs/design.md.
# Version 1 of the format can gain fields, never change those it has.

error_data_mime_type <- "application/vnd.r-jupyter.error+json"
error_data_target <- "r-jupyter.errors"
error_data_version <- 1L

# The most frames the data carries: those of a longer trace, as in deep
# recursion, are left out from its middle.
error_data_max_frames <- 200L

# Registers the comm target. Outside a kernel, as in tests, there is none.
error_data_init <- function() {
  the$error_data_comms <- new.env(parent = emptyenv())

  if (is_xeusr()) {
    the$comm_manager$register_comm_target(
      error_data_target,
      error_data_comm_open
    )
  }

  invisible(NULL)
}

# A frontend asks for the data: the kernel replies with the versions of the
# format it publishes. The comm is kept until the frontend closes it.
error_data_comm_open <- function(comm, request) {
  id <- comm$id
  comms <- the$error_data_comms
  comms[[id]] <- comm

  comm$on_close(function(message) {
    if (exists(id, envir = comms, inherits = FALSE)) {
      rm(list = id, envir = comms)
    }
  })

  comm$send(list(
    version = error_data_version,
    formats = I(error_data_version)
  ))
}

error_data_enabled <- function() {
  option <- getOption("xeusr.error_data")

  if (isTRUE(option)) {
    return(TRUE)
  }
  if (isFALSE(option)) {
    return(FALSE)
  }

  comms <- the$error_data_comms
  !is.null(comms) && length(ls(comms, all.names = TRUE)) > 0L
}

# Called from the kernel's error handler, running in frame `frame`, while
# the data is wanted. Records in the cell the trace of the calls that led
# to the error, and how many of its first frames are the kernel's own. rlang
# errors carry their own trace. Never signals an error itself.
error_data_capture <- function(cnd, frame, cell = the$cell) {
  if (is.null(cell)) {
    return(invisible(NULL))
  }

  cell$error_trace <- NULL
  cell$error_trace_top <- 0L
  cell$error_cnd <- NULL
  cell$error_text <- NULL

  if (!inherits(cnd, "error")) {
    return(invisible(NULL))
  }

  tryCatch(
    {
      cell$error_cnd <- cnd
      cell$error_text <- error_data_author_text(frame)
    },
    error = function(e) NULL
  )

  tryCatch(
    {
      top <- error_data_top(frame)
      cell$error_trace_top <- top

      if (is.null(error_data_condition_trace(cnd))) {
        bottom <- error_data_bottom(frame)

        if (bottom > top) {
          trace <- rlang::trace_back(bottom = sys.frame(bottom))
          trace$error_frame <- seq_len(nrow(trace)) == nrow(trace)
          cell$error_trace <- trace
        }
      }
    },
    error = function(e) NULL
  )

  invisible(NULL)
}

# The frame that raised the error handled in frame `frame`: the call to
# stop() or warning(), with its source location, or the frame of the R
# function in which an error of R's internals happened. For rlang's
# abort(), its caller.
error_data_bottom <- function(frame) {
  n <- frame - 1L

  if (n < 1L) {
    return(0L)
  }

  # rlang's abort() signals through signal_abort() and signalCondition().
  if (n >= 2L && error_data_is_signal_abort(sys.function(n - 1L))) {
    return(sys.parents()[[n - 1L]])
  }

  if (identical(sys.function(n), base::.handleSimpleError)) {
    n <- n - 1L
  }

  # A warning converted to an error (options(warn = 2)) is raised in R's
  # warning machinery, under the call to warning().
  for (i in rev(seq_len(n))) {
    if (identical(sys.function(i), base::.signalSimpleWarning)) {
      return(i - 1L)
    }
  }

  n
}

error_data_is_signal_abort <- function(fn) {
  signal_abort <- get0(
    "signal_abort",
    envir = asNamespace("rlang"),
    mode = "function",
    inherits = FALSE
  )

  !is.null(signal_abort) && identical(fn, signal_abort)
}

# The number of frames at the top of the stack that are the kernel's: 0,
# or, when the kernel shows a cell's value, its own frames, and hera's, and
# those of base R and utils with which they show it, such as
# capture.output() and print(), down to the code that shows the value, such
# as a print() method.
error_data_top <- function(frame) {
  kernel <- FALSE

  for (i in seq_len(frame - 1L)) {
    fn <- sys.function(i)

    if (error_data_is_kernel(fn)) {
      kernel <- TRUE
    } else if (!error_data_is_base(fn)) {
      return(if (kernel) i - 1L else 0L)
    }
  }

  0L
}

# TRUE for the kernel's functions, those of closures they made, and hera's.
error_data_is_kernel <- function(fn) {
  env <- environment(fn)

  while (!is.null(env) && !identical(env, emptyenv())) {
    if (identical(env, error_data_runtime_env())) {
      return(TRUE)
    }
    if (isNamespace(env) || identical(env, globalenv())) {
      return(identical(environmentName(env), "hera"))
    }
    env <- parent.env(env)
  }

  FALSE
}

error_data_is_base <- function(fn) {
  env <- environment(fn)
  is.null(env) ||
    environmentName(topenv(env)) %in% c("base", "utils", "methods")
}

error_data_runtime_env <- function() {
  environment(error_data_capture)
}

# The trace of the innermost error of a chain of rlang errors that has one,
# or NULL: that of the error that happened first.
error_data_condition_trace <- function(cnd) {
  trace <- NULL

  while (!is.null(cnd)) {
    if (inherits(cnd$trace, "rlang_trace")) {
      trace <- cnd$trace
    }
    cnd <- if (inherits(cnd, "rlang_error")) cnd$parent else NULL
  }

  trace
}

# The display_data bundle of an uncaught error, as JSON data and metadata,
# or NULL when the data is not wanted or cannot be made. Called by the host
# when the cell ends, before it publishes the error.
#
# Its text is empty: the error that follows has it. Without a text, VS Code
# and Quarto show a notice that they cannot display the data (#407).
error_data_bundle <- function(cnd, cell = the$cell) {
  if (!inherits(cnd, "error") || !error_data_enabled()) {
    return(NULL)
  }

  tryCatch(
    {
      data <- list(error_data(cnd, cell), "")
      names(data) <- c(error_data_mime_type, "text/plain")

      list(
        data = to_json(data, null = "null"),
        metadata = json_object(NULL)
      )
    },
    error = function(e) NULL
  )
}

# The data of a condition for the API. While the condition is signalled, its
# text and the trace of the calls that led to it are captured from the
# stack, which is still in place:
#
# - From a handler of uncaught errors, for its condition, in the cell, unless
#   they already were, for an extension.
# - From a calling handler, such as those of withCallingHandlers() and
#   rlang::try_fetch(), apart from the cell, whose record is that of the
#   error that ends it.
#
# Otherwise, as in a handler of tryCatch(), there is only what the condition
# holds.
error_data_api <- function(cnd) {
  if (!inherits(cnd, "condition")) {
    cli::cli_abort(
      "{.arg cnd} must be a condition, not {.obj_type_friendly {cnd}}."
    )
  }

  uncaught <- the$uncaught_error
  cell <- the$cell
  if (is.null(uncaught) || is.null(cell) || !identical(uncaught$cnd, cnd)) {
    return(error_data(cnd, cell = error_data_capture_signalled(cnd)))
  }

  if (!identical(cell$error_cnd, cnd)) {
    error_data_capture(cnd, uncaught$frame, cell)
  }
  error_data(cnd, cell)
}

# What error_data_capture() records for a condition that a calling handler
# is handling, in an environment of its own, with the frames of the code that
# established the handler. NULL when no calling handler is.
error_data_capture_signalled <- function(cnd) {
  tryCatch(
    {
      handler <- error_data_find_handler(cnd)

      if (!is.null(handler)) {
        capture <- new.env(parent = emptyenv())
        error_data_capture(cnd, handler$frame, capture)
        capture$error_catching <- error_data_catching(handler$established)
        capture
      }
    },
    error = function(e) NULL
  )
}

# The calling handler that R called for `cnd`, as a list: `frame`, that of
# the handler, just after the frame that signals `cnd`, and `established`,
# that of the call to withCallingHandlers() that established it, or 0 for a
# global one. NULL when there is none.
#
# A condition signalled again, from a handler, has several: the first one is
# next to the call that made the condition.
error_data_find_handler <- function(cnd) {
  found <- NULL

  for (i in rev(seq_len(sys.nframe() - 1L))) {
    # R makes the condition of stop("message"), and of most of its own
    # errors, when it calls the handler: it was not signalled before.
    new <- i > 1L && identical(sys.function(i - 1L), base::.handleSimpleError)

    signalled <- if (new) {
      signal <- sys.frame(i - 1L)
      identical(conditionMessage(cnd), signal$msg) &&
        identical(conditionCall(cnd), signal$call)
    } else {
      # Otherwise R calls the handler with the condition itself.
      call <- sys.call(i)
      length(call) == 2L &&
        is.function(call[[1L]]) &&
        identical(call[[2L]], cnd)
    }
    if (!signalled) {
      next
    }

    # do.call(handler, list(cnd)) makes the same call, without a signal.
    established <- error_data_established(sys.function(i), i)
    if (is.null(established)) {
      next
    }

    found <- list(frame = i, established = established)
    if (new) {
      break
    }
  }

  found
}

# The frame before `frame` of the call to withCallingHandlers() that
# established `handler`, 0 for a global calling handler, or NULL.
error_data_established <- function(handler, frame) {
  is_handler <- function(fn) identical(fn, handler)

  for (i in rev(seq_len(frame - 1L))) {
    if (
      identical(sys.function(i), base::withCallingHandlers) &&
        any(vapply(sys.frame(i)$handlers, is_handler, logical(1L)))
    ) {
      return(i)
    }
  }

  if (any(vapply(globalCallingHandlers(), is_handler, logical(1L)))) 0L
}

# The frames of the code that catches: the call to withCallingHandlers() in
# frame `frame`, and those directly around it, such as rlang::try_fetch() and
# tryCatch(), as a list of their calls named by their row in the traces that
# rlang captures now. None for a global handler, whose `frame` is 0.
error_data_catching <- function(frame) {
  if (frame == 0L) {
    return(list())
  }

  first <- frame
  while (first >= 1L && error_data_is_catching(first)) {
    first <- first - 1L
  }

  frames <- seq_len(frame - first) + first
  calls <- lapply(frames, sys.call)
  names(calls) <- frames - error_data_trace_offset(frame)
  calls
}

# The number of frames, before frame `frame`, that rlang leaves out at the
# top of its traces: those down to the environment that the
# rlang_trace_top_env option gives, which testthat sets for example.
error_data_trace_offset <- function(frame) {
  top <- getOption("rlang_trace_top_env")

  for (i in rev(seq_len(frame - 1L))) {
    if (identical(sys.frame(i), top)) {
      return(i)
    }
  }

  0L
}

error_data_is_catching <- function(i) {
  fn <- sys.function(i)

  if (
    identical(fn, base::withCallingHandlers) ||
      identical(fn, base::tryCatch) ||
      identical(fn, base::try) ||
      identical(fn, rlang::try_fetch)
  ) {
    return(TRUE)
  }

  # The functions that tryCatch() defines.
  name <- sys.call(i)[[1L]]
  is.symbol(name) &&
    as.character(name) %in% c("tryCatchList", "tryCatchOne", "doTryCatch") &&
    error_data_is_base(fn)
}

error_data <- function(cnd, cell = the$cell) {
  frames <- error_data_frames(cnd, cell)

  list(
    version = error_data_version,
    ename = conditions_format_name(cnd),
    evalue = conditions_format_message(cnd),
    conditions = error_data_conditions(cnd, cell),
    frames = frames$frames,
    frames_omitted = frames$omitted
  )
}

# The error and its chained parents, from the error raised last to the
# cause.
# The first one's text is its author's, when the error handler could
# recover it; the others' are what their conditions hold: they were
# signalled and caught before the error that ended the cell.
error_data_conditions <- function(cnd, cell = the$cell) {
  out <- list()
  text <- if (identical(cell$error_cnd, cnd)) cell$error_text else NULL

  while (inherits(cnd, "condition")) {
    out[[length(out) + 1L]] <- error_data_condition(cnd, text)
    text <- NULL
    cnd <- if (inherits(cnd, "rlang_error")) cnd$parent else NULL
  }

  out
}

error_data_condition <- function(cnd, text = NULL) {
  call <- conditionCall(cnd)
  text <- text %||% error_data_condition_text(cnd)

  list(
    class = I(class(cnd)),
    call = if (error_data_is_named_call(call)) error_data_deparse(call),
    location = error_data_location(attr(call, "srcref")) %||%
      error_data_parse_location(cnd),
    message = text$message,
    bullets = text$bullets,
    footer = text$footer
  )
}

# FALSE for the call of a function without a name, such as that of an active
# binding or of do.call(f): all it could show is the function's source. Like
# rlang, the data then has no call for the condition. The frames keep it.
error_data_is_named_call <- function(call) {
  if (!is.call(call)) {
    return(FALSE)
  }

  fn <- call[[1L]]
  while (is.call(fn) && identical(fn[[1L]], quote(`(`))) {
    fn <- fn[[2L]]
  }

  !is.function(fn) && !(is.call(fn) && identical(fn[[1L]], quote(`function`)))
}

# The text of a condition, from what the condition holds. rlang errors in
# cli's format keep their bullets' names, cli's markup already rendered as
# text. Other conditions keep their message as it is.
error_data_condition_text <- function(cnd) {
  if (inherits(cnd, "rlang_error") && isTRUE(cnd$use_cli_format)) {
    return(list(
      message = error_data_plain(rlang::cnd_header(cnd)),
      bullets = error_data_bullets(rlang::cnd_body(cnd)),
      footer = error_data_bullets(rlang::cnd_footer(cnd))
    ))
  }

  list(
    message = error_data_plain(conditions_message(cnd)),
    bullets = list(),
    footer = list()
  )
}

# The text of the error being signalled, as its author wrote it: the
# arguments of the call to cli::cli_abort() or rlang::abort() that signals
# it, called from the error handler running in frame `frame`, while that
# call is on the stack. cli's markup is kept as spans with their class.
# NULL when the error is not signalled by them, or when its arguments are
# not expressions that can be evaluated again without side effects.
error_data_author_text <- function(frame) {
  if (frame < 3L || !error_data_is_signal_abort(sys.function(frame - 2L))) {
    return(NULL)
  }

  parents <- sys.parents()
  abort <- parents[[frame - 2L]]
  if (abort < 1L || !identical(sys.function(abort), rlang::abort)) {
    return(NULL)
  }

  caller <- parents[[abort]]
  if (caller >= 1L && identical(sys.function(caller), cli::cli_abort)) {
    error_data_call_text(caller, cli::cli_abort, cli = TRUE)
  } else {
    error_data_call_text(abort, rlang::abort, cli = FALSE)
  }
}

error_data_call_text <- function(i, fn, cli) {
  parent <- sys.parents()[[i]]
  caller_env <- sys.frame(parent)
  call <- match.call(fn, sys.call(i), envir = caller_env)

  args <- list(message = call$message, body = call$body, footer = call$footer)
  if (
    is.null(args$message) || !all(vapply(args, error_data_is_pure, logical(1L)))
  ) {
    return(NULL)
  }

  values <- lapply(args, function(arg) {
    if (is.null(arg)) NULL else eval(arg, caller_env)
  })
  if (!is.character(values$message) || !length(values$message)) {
    return(NULL)
  }

  envir <- if (cli) get(".envir", envir = sys.frame(i)) else caller_env
  format <- if (cli) {
    function(x) error_data_cli_spans(x, envir)
  } else {
    function(x) lapply(x, error_data_plain)
  }

  message <- values$message
  names <- names(message)
  if (is.null(names)) {
    # rlang makes unnamed elements after the first bullets, cli text.
    names <- c("", rep_len(if (cli) "" else "*", length(message) - 1L))
  }

  spans <- format(unname(message))
  list(
    message = spans[[1L]],
    bullets = c(
      error_data_typed(spans[-1L], names[-1L]),
      error_data_typed_values(values$body, format)
    ),
    footer = error_data_typed_values(values$footer, format)
  )
}

error_data_typed_values <- function(x, format) {
  if (!is.character(x) || !length(x)) {
    return(list())
  }
  names <- names(x) %||% rep_len("", length(x))
  error_data_typed(format(unname(x)), names)
}

# Expressions evaluated again in the caller's environment: literals,
# variables, and calls of functions without side effects on them.
error_data_is_pure <- function(expr) {
  if (is.null(expr) || is.atomic(expr) || is.symbol(expr)) {
    return(TRUE)
  }

  if (!is.call(expr) || !is.symbol(expr[[1L]])) {
    return(FALSE)
  }

  as.character(expr[[1L]]) %in%
    c("c", "paste", "paste0", "sprintf") &&
    all(vapply(as.list(expr)[-1L], error_data_is_pure, logical(1L)))
}

# Text without markup, as one span, without the styles it may carry.
error_data_plain <- function(text) {
  list(list(text = cli::ansi_strip(paste(text, collapse = "\n"))))
}

# Bullets, each with its type from its name.
error_data_typed <- function(spans, names) {
  type <- unname(error_data_bullet_types[names])
  type[is.na(type)] <- "text"

  lapply(seq_along(spans), function(i) {
    list(type = type[[i]], text = spans[[i]])
  })
}

# rlang's and cli's bullet names, and the types the data names them by.
error_data_bullet_types <- c(
  i = "info",
  x = "cross",
  v = "tick",
  "*" = "bullet",
  "!" = "warning",
  ">" = "arrow",
  " " = "indent"
)

# Bullets as rlang::cnd_body() and cnd_footer() return them: their names
# are their types.
error_data_bullets <- function(x) {
  if (!length(x)) {
    return(list())
  }
  names <- names(x) %||% rep_len("", length(x))
  error_data_typed(
    lapply(unname(x), error_data_plain),
    names
  )
}

# cli's inline markup, interpolated in `envir` as cli::cli_abort() does,
# with each marked part as a span with its classes: "{.arg x}" is
# list(text = "x", classes = "arg"). cli formats in a temporary app whose
# theme marks the parts it styles, with private use characters, instead of
# styling them. Values that their author styled, with cli::col_blue() for
# example, lose their styles.
error_data_markers <- c(open = "", sep = "", close = "")

error_data_cli_spans <- function(x, envir) {
  cli::start_app(theme = error_data_cli_theme(), .auto_close = TRUE)
  old <- options(cli.num_colors = 1L)
  on.exit(options(old), add = TRUE)

  lapply(x, function(text) {
    text <- cli::format_inline(text, .envir = envir)
    error_data_parse_spans(cli::ansi_strip(text))
  })
}

error_data_cli_theme <- function() {
  builtin <- cli::builtin_theme()
  selectors <- grep("^span\\.[A-Za-z_]+$", names(builtin), value = TRUE)
  classes <- sub("^span\\.", "", selectors)

  marks <- lapply(classes, function(class) {
    list(
      before = paste0(
        error_data_markers[["open"]],
        class,
        error_data_markers[["sep"]]
      ),
      after = error_data_markers[["close"]],
      color = NULL,
      "background-color" = NULL,
      "font-weight" = NULL,
      "font-style" = NULL,
      "text-decoration" = NULL,
      transform = function(x) x,
      fmt = NULL
    )
  })
  names(marks) <- selectors

  c(builtin, marks)
}

error_data_parse_spans <- function(text) {
  m <- error_data_markers
  tokens <- strsplit(
    text,
    sprintf("(?=[%1$s])|(?<=[%1$s])", paste(m, collapse = "")),
    perl = TRUE
  )[[1L]]

  spans <- list()
  classes <- character()
  i <- 1L

  while (i <= length(tokens)) {
    token <- tokens[[i]]

    if (identical(token, m[["open"]])) {
      # The class, then the separator.
      classes <- c(classes, tokens[[i + 1L]])
      i <- i + 3L
      next
    }

    if (identical(token, m[["close"]])) {
      classes <- classes[-length(classes)]
    } else if (nzchar(token)) {
      spans <- c(spans, error_data_span(token, classes))
    }

    i <- i + 1L
  }

  if (!length(spans)) {
    spans <- list(list(text = ""))
  }

  spans
}

# The spans of a text with cli's classes: one, but for cli's links with a
# text, "[text](target)", shown as cli does without hyperlinks: the text, and
# the target after it. Code to run is its text alone, as in cli, and the span
# has the code to run as `code`, for frontends that can run it.
error_data_span <- function(text, classes = character()) {
  span <- function(text, classes) {
    if (length(classes)) {
      list(text = text, classes = I(classes))
    } else {
      list(text = text)
    }
  }

  class <- if (length(classes)) classes[[length(classes)]] else ""
  if (class %in% c("href", "run", "help", "topic", "vignette")) {
    link <- regmatches(text, regexec("^\\[(.*)\\]\\((.*)\\)$", text))[[1L]]

    if (length(link)) {
      if (identical(class, "run")) {
        return(list(c(span(link[[2L]], classes), code = link[[3L]])))
      }

      target <- switch(
        class,
        href = link[[3L]],
        vignette = sprintf("vignette(%s)", link[[3L]]),
        paste0("?", link[[3L]])
      )
      outer <- classes[-length(classes)]
      return(list(
        span(paste0(link[[2L]], " ("), outer),
        span(target, classes),
        span(")", outer)
      ))
    }
  }

  list(span(text, classes))
}

# The frames from the cell to the error, as a list for the data, and the
# number of frames left out.
error_data_frames <- function(cnd, cell = the$cell) {
  none <- list(frames = list(), omitted = 0L)

  trace <- error_data_condition_trace(cnd) %||% cell$error_trace
  if (is.null(trace) || !nrow(trace)) {
    return(none)
  }

  top <- cell$error_trace_top %||% 0L
  trace <- unclass(trace)

  # The whole trace, as rlang::last_trace(drop = FALSE) shows it, with
  # rlang's marks on the frames that raised errors: the extension shows the
  # branch to them, and all the frames on demand. The frames of rlang and
  # cli that end it, those that signal the error, are left out. An error
  # raised from the cell itself has none.
  n <- length(trace$parent)
  namespace <- trace$namespace %||% rep(NA_character_, n)
  while (n > top && namespace[[n]] %in% c("rlang", "cli")) {
    n <- n - 1L
  }

  if (top >= n) {
    return(none)
  }

  # rlang marks no frame in the trace of an error rethrown from a handler
  # with a parent: the last frame raised it.
  if (is.null(trace$error_frame) || !any(trace$error_frame[seq_len(n)])) {
    trace$error_frame <- seq_along(trace$parent) == n
  }

  rows <- seq.int(top + 1L, n)
  rows <- rows[!error_data_is_caught_by(trace$call[rows], rows, cell)]
  if (!length(rows)) {
    return(none)
  }

  frames <- list(
    call = trace$call[rows],
    parent = error_data_reparent(trace$parent, rows),
    visible = trace$visible[rows] %||% rep(TRUE, length(rows)),
    error = trace$error_frame[rows],
    namespace = trace$namespace[rows] %||% rep(NA_character_, length(rows)),
    scope = trace$scope[rows] %||% rep(NA_character_, length(rows))
  )

  kept <- error_data_keep(length(rows), error_data_max_frames)
  parent <- error_data_reparent(frames$parent, kept)
  frames <- lapply(frames, `[`, kept)
  frames$parent <- parent

  list(
    frames = lapply(seq_along(kept), function(i) {
      call <- frames$call[[i]]

      list(
        call = error_data_deparse(call),
        parent = frames$parent[[i]],
        namespace = frames$namespace[[i]],
        scope = frames$scope[[i]],
        visible = isTRUE(frames$visible[[i]]),
        error = isTRUE(frames$error[[i]]),
        location = error_data_location(attr(call, "srcref"))
      )
    }),
    omitted = length(rows) - length(kept)
  )
}

# TRUE for the calls, in rows `rows` of a trace, that are those of the code
# that catches the error. A condition can carry a trace of another stack,
# such as that of another process: its rows are then other calls.
error_data_is_caught_by <- function(calls, rows, cell) {
  catching <- cell$error_catching[as.character(rows)]

  vapply(
    seq_along(rows),
    function(i) {
      !is.null(catching[[i]]) &&
        identical(calls[[i]][[1L]], catching[[i]][[1L]])
    },
    logical(1L)
  )
}

# The rows kept of n frames: all, or the first and the last of them, most
# of them near the error.
error_data_keep <- function(n, max) {
  if (n <= max) {
    return(seq_len(n))
  }

  head <- max %/% 4L
  c(seq_len(head), seq.int(n - (max - head) + 1L, n))
}

# Parents for the kept rows: the nearest kept ancestor, as an index among
# the kept rows, or 0.
error_data_reparent <- function(parent, kept) {
  index <- match(seq_along(parent), kept, nomatch = 0L)

  vapply(
    kept,
    function(row) {
      p <- parent[[row]]
      while (p > 0L && index[[p]] == 0L) {
        p <- parent[[p]]
      }
      if (p > 0L) index[[p]] else 0L
    },
    integer(1L)
  )
}

# A call as R deparses it, whole, on several lines if R makes it so: the
# extension decides how much of it to show. Calls that carry large data,
# such as those of do.call(), are cut at `max` characters.
error_data_deparse <- function(call, max = 2000L) {
  text <- paste(deparse(call, width.cutoff = 80L), collapse = "\n")

  if (nchar(text) > max) {
    text <- paste0(substr(text, 1L, max - 4L), " ...")
    text <- error_data_close_parens(text)
  }

  text
}

# A truncated call keeps its outer parentheses: f(x, ...) rather than f(x, ...
error_data_close_parens <- function(text) {
  open <- lengths(regmatches(text, gregexpr("(", text, fixed = TRUE)))
  close <- lengths(regmatches(text, gregexpr(")", text, fixed = TRUE)))
  if (open > close) {
    text <- paste0(text, strrep(")", open - close))
  }
  text
}

# Where code is, from its srcref: a cell, by its execution count (the kernel
# parses a cell's code as cell-<execution count>.R), or a file, with its
# 1-based line and column. NULL when R does not know.
error_data_location <- function(srcref) {
  if (is.null(srcref)) {
    return(NULL)
  }

  error_data_location_at(
    attr(srcref, "srcfile")$filename,
    srcref[[1L]],
    srcref[[5L]]
  )
}

# Where R's parser reports the error of code it cannot parse, which has no
# call (conditions_parse_error()): the token it did not expect, or where an
# unterminated string starts. For an unexpected end of input, which R
# reports at column 0 of the line after the last one, just after the end
# of the code. NULL for other conditions, or when R's message gives no line
# or column.
error_data_parse_location <- function(cnd) {
  if (!inherits(cnd, "xeusr_parse_error")) {
    return(NULL)
  }

  line <- cnd$line
  column <- cnd$column
  if (!is.numeric(line) || !is.numeric(column) || anyNA(c(line, column))) {
    return(NULL)
  }

  if (column == 0L) {
    lines <- strsplit(cnd$code, "\n", fixed = TRUE)[[1L]]
    if (length(lines) == 0L) {
      return(NULL)
    }
    line <- length(lines)
    column <- nchar(lines[[line]]) + 1L
  }

  error_data_location_at(cnd$filename, as.integer(line), as.integer(column))
}

# A location in `file`, at `line` and `column`, both 1-based.
error_data_location_at <- function(file, line, column) {
  if (is.null(file) || !nzchar(file)) {
    return(NULL)
  }

  count <- regmatches(
    basename(file),
    regexec("^cell-([0-9]+)\\.R$", basename(file))
  )[[1L]]

  if (length(count)) {
    list(cell = as.integer(count[[2L]]), line = line, column = column)
  } else {
    list(file = file, line = line, column = column)
  }
}
