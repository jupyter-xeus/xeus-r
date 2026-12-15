# Backtraces of uncaught errors.
#
# The kernel's error handler captures the calls that led to an error, as an
# rlang trace, when the error is signalled (backtrace_capture()). When the
# cell ends, the error is reported with rlang's message, and its backtrace is
# shown according to the xeusr.backtrace option:
#
# - "tree", the default: an output after the error, a folded HTML tree of
#   the calls, with the branch that led to the error shown as a list, and
#   the other calls under the ones that made them, folded. Its text version,
#   for frontends without HTML, is the branch.
# - "text": the branch, as text in the error output.
# - "none": no backtrace.
#
# rlang::last_trace() shows the full backtrace of rlang errors in any case.

backtrace_modes <- c("tree", "text", "none")

backtrace_mode <- function() {
  mode <- getOption("xeusr.backtrace", "tree")
  if (rlang::is_string(mode) && mode %in% backtrace_modes) mode else "tree"
}

# Most calls a backtrace shows: those of a longer branch are omitted from
# its middle.
backtrace_max_frames <- 100L

# Called from the kernel's error handler, running in frame `frame`. Records
# in the cell the trace of the calls that led to the error, and how many of
# its first frames are the kernel's own. rlang errors carry their own trace.
# Never signals an error itself.
backtrace_capture <- function(cnd, frame, cell = the$cell) {
  if (is.null(cell)) {
    return(invisible(NULL))
  }

  cell$trace <- NULL
  cell$trace_top <- 0L
  cell$trace_captured <- FALSE

  if (!inherits(cnd, "error")) {
    return(invisible(NULL))
  }

  tryCatch(
    {
      top <- backtrace_top(frame)
      cell$trace_top <- top

      # rlang errors carry a trace, ending at the function that called
      # abort(): it is used when the error is reported.
      if (is.null(backtrace_condition_trace(cnd))) {
        bottom <- backtrace_bottom(frame)

        if (bottom > top) {
          trace <- rlang::trace_back(bottom = sys.frame(bottom))
          trace$error_frame <- seq_len(nrow(trace)) == nrow(trace)
          cell$trace <- trace
        }
      }

      cell$trace_captured <- TRUE
    },
    error = function(e) NULL
  )

  invisible(NULL)
}

# The frame that raised the error handled in frame `frame`: the call to
# stop() or warning(), with its source location, or the frame of the R
# function in which an error of R's internals happened. For rlang's
# abort(), its caller.
backtrace_bottom <- function(frame) {
  n <- frame - 1L

  if (n < 1L) {
    return(0L)
  }

  # rlang's abort() signals through signal_abort() and signalCondition().
  if (n >= 2L && backtrace_is_signal_abort(sys.function(n - 1L))) {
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

backtrace_is_signal_abort <- function(fn) {
  signal_abort <- get0(
    "signal_abort",
    envir = asNamespace("rlang"),
    mode = "function",
    inherits = FALSE
  )

  !is.null(signal_abort) && identical(fn, signal_abort)
}

# The last of the kernel's frames above the code that raised the error, or
# 0. Only when the kernel shows a cell's value: its own frames, and hera's,
# come before the code that shows the value, such as a print() method.
# Frames of base R and utils between them are skipped.
backtrace_top <- function(frame) {
  if (frame < 2L || !identical(sys.function(1L), render_value)) {
    return(0L)
  }

  top <- 0L

  for (i in seq_len(frame - 1L)) {
    fn <- sys.function(i)

    if (backtrace_is_kernel(fn)) {
      top <- i
    } else if (!backtrace_is_base(fn)) {
      break
    }
  }

  top
}

# TRUE for the kernel's functions, those of closures they made, and hera's.
backtrace_is_kernel <- function(fn) {
  env <- environment(fn)

  while (!is.null(env) && !identical(env, emptyenv())) {
    if (identical(env, runtime_env())) {
      return(TRUE)
    }
    if (isNamespace(env) || identical(env, globalenv())) {
      return(identical(environmentName(env), "hera"))
    }
    env <- parent.env(env)
  }

  FALSE
}

backtrace_is_base <- function(fn) {
  env <- environment(fn)
  is.null(env) ||
    environmentName(topenv(env)) %in% c("base", "utils", "methods")
}

runtime_env <- function() {
  environment(backtrace_capture)
}

# The trace of the innermost error of a chain of rlang errors that has one,
# or NULL: that of the error that happened first.
backtrace_condition_trace <- function(cnd) {
  trace <- NULL

  while (!is.null(cnd)) {
    if (inherits(cnd$trace, "rlang_trace")) {
      trace <- cnd$trace
    }
    cnd <- if (inherits(cnd, "rlang_error")) cnd$parent else NULL
  }

  trace
}

# The calls of the backtrace, as a data frame: the call, its parent row (0
# for the top), its label and source location, and whether it raised the
# error. NULL when there are none.
backtrace_frames <- function(cnd, cell = the$cell) {
  trace <- backtrace_condition_trace(cnd) %||% cell$trace

  if (is.null(trace) || !nrow(trace)) {
    return(NULL)
  }

  top <- cell$trace_top %||% 0L
  trace <- unclass(trace)

  # The calls end at the frame that raised the error, as rlang shows them:
  # rlang's frames under it, such as cli::cli_abort() and rlang::abort(),
  # are left out. An error raised from the cell itself has none.
  error <- which(trace$error_frame %||% logical())
  if (!length(error)) {
    return(NULL)
  }
  n <- error[[length(error)]]

  if (top >= n) {
    return(NULL)
  }

  rows <- seq.int(top + 1L, n)
  parent <- trace$parent[rows] - top
  parent[parent < 0L] <- 0L

  frames <- data.frame(
    row = seq_along(rows),
    parent = parent,
    visible = trace$visible[rows] %||% rep(TRUE, length(rows)),
    error = trace$error_frame[rows] %||% rep(FALSE, length(rows)),
    stringsAsFactors = FALSE
  )
  frames$call <- trace$call[rows]
  frames$namespace <- trace$namespace[rows] %||% NA_character_
  frames$scope <- trace$scope[rows] %||% NA_character_

  # rlang marks the frames of each error of a chain: the last raised the
  # first error.
  frames$error <- seq_len(nrow(frames)) == nrow(frames)

  frames <- backtrace_drop_hidden(frames)
  if (!nrow(frames)) {
    return(NULL)
  }

  frames$label <- vapply(
    seq_len(nrow(frames)),
    function(i) {
      backtrace_label(
        frames$call[[i]],
        frames$namespace[[i]],
        frames$scope[[i]]
      )
    },
    character(1L)
  )
  frames$location <- vapply(frames$call, backtrace_location, character(1L))
  frames$user <- is.na(frames$namespace) | frames$scope %in% "global"

  # A function of a package called from the cell, such as stop(), raised
  # the error: the message says all that the backtrace would.
  branch <- backtrace_branch(frames)
  if (length(branch) == 1L && !frames$user[[branch]]) {
    return(NULL)
  }

  frames
}

# Removes the frames rlang hides, such as rlang::abort(), giving their
# children their parent. The error moves to the nearest visible ancestor.
backtrace_drop_hidden <- function(frames) {
  hidden <- !frames$visible
  if (!any(hidden)) {
    return(frames)
  }

  parent <- frames$parent
  for (i in seq_len(nrow(frames))) {
    p <- parent[[i]]
    while (p > 0L && hidden[[p]]) {
      p <- parent[[p]]
    }
    parent[[i]] <- p
  }

  error <- which(frames$error)
  for (e in error) {
    if (hidden[[e]]) {
      frames$error[[e]] <- FALSE
      if (parent[[e]] > 0L) frames$error[[parent[[e]]]] <- TRUE
    }
  }

  keep <- which(!hidden)
  frames$parent <- match(parent, keep, nomatch = 0L)
  frames <- frames[keep, , drop = FALSE]
  frames$row <- seq_len(nrow(frames))
  rownames(frames) <- NULL
  frames
}

# A call as rlang labels it in backtraces: "pkg::f()", "pkg (local) f()",
# or "f()" for the user's functions, on one line.
backtrace_label <- function(call, namespace, scope) {
  text <- backtrace_deparse(call)

  head <- if (is.call(call)) call[[1L]] else NULL
  namespaced <- is.call(head) &&
    (identical(head[[1L]], quote(`::`)) || identical(head[[1L]], quote(`:::`)))

  if (namespaced || is.na(namespace) || is.na(scope) || scope == "global") {
    return(text)
  }

  switch(
    scope,
    "::" = paste0(namespace, "::", text),
    ":::" = paste0(namespace, ":::", text),
    local = paste0(namespace, " (local) ", text),
    text
  )
}

backtrace_deparse <- function(call, width = 80L) {
  lines <- deparse(call, width.cutoff = 60L, nlines = 2L)
  text <- trimws(lines[[1L]])

  if (length(lines) > 1L || nchar(text) > width) {
    text <- paste0(substr(text, 1L, width - 4L), " ...")
    text <- backtrace_close_parens(text)
  }

  text
}

# A truncated call keeps its outer parentheses: f(x, ...) rather than f(x, ...
backtrace_close_parens <- function(text) {
  open <- lengths(regmatches(text, gregexpr("(", text, fixed = TRUE)))
  close <- lengths(regmatches(text, gregexpr(")", text, fixed = TRUE)))
  if (open > close) {
    text <- paste0(text, strrep(")", open - close))
  }
  text
}

# Where the call is in its source, or "". A cell's code is parsed as
# cell-<execution count>.R: it is located as the cell's prompt shows it,
# "In [2], line 8". Other files are "file.R:8".
backtrace_location <- function(call) {
  srcref <- attr(call, "srcref")
  if (is.null(srcref)) {
    return("")
  }

  file <- attr(srcref, "srcfile")$filename
  if (is.null(file) || !nzchar(file)) {
    return("")
  }

  file <- basename(file)
  line <- srcref[[1L]]
  count <- regmatches(file, regexec("^cell-([0-9]+)\\.R$", file))[[1L]]

  if (length(count)) {
    sprintf("In [%s], line %d", count[[2L]], line)
  } else {
    paste0(file, ":", line)
  }
}

# The rows of the frames that led to the error: its ancestors and itself.
backtrace_branch <- function(frames) {
  error <- which(frames$error)
  i <- error[[length(error)]]

  branch <- integer()
  while (i > 0L) {
    branch <- c(i, branch)
    i <- frames$parent[[i]]
  }
  branch
}

# The rows of the branch to show, with NA where frames are omitted.
backtrace_branch_shown <- function(branch, max_frames = backtrace_max_frames) {
  n <- length(branch)
  if (n <= max_frames) {
    return(branch)
  }

  n_head <- max_frames %/% 2L
  n_tail <- max_frames - n_head
  c(branch[seq_len(n_head)], NA_integer_, branch[seq.int(n - n_tail + 1L, n)])
}

backtrace_omitted <- function(n) {
  sprintf(
    ngettext(n, "... %d frame omitted ...", "... %d frames omitted ..."),
    n
  )
}

# The branch, as lines of text, numbered as the frames.
backtrace_text <- function(frames, max_frames = backtrace_max_frames) {
  branch <- backtrace_branch(frames)
  shown <- backtrace_branch_shown(branch, max_frames)
  width <- nchar(max(branch))

  vapply(
    shown,
    function(i) {
      if (is.na(i)) {
        return(backtrace_omitted(length(branch) - length(shown) + 1L))
      }
      location <- frames$location[[i]]
      paste0(
        formatC(i, width = width),
        ". ",
        frames$label[[i]],
        if (nzchar(location)) paste0(" \u00b7 ", location) else ""
      )
    },
    character(1L)
  )
}

# The backtrace as HTML: a folded <details> whose content is the branch,
# with, under each of its calls, the other calls it made, folded.
backtrace_html <- function(frames, max_frames = backtrace_max_frames) {
  branch <- backtrace_branch(frames)
  shown <- backtrace_branch_shown(branch, max_frames)
  children <- split(
    seq_len(nrow(frames)),
    factor(frames$parent, levels = 0:nrow(frames))
  )

  off_branch <- function(i) {
    setdiff(children[[as.character(i)]], branch)
  }

  subtree <- function(i) {
    kids <- children[[as.character(i)]]
    line <- backtrace_html_line(frames, i)
    if (!length(kids)) {
      return(paste0('<div style="padding-left: 1.1em;">', line, "</div>"))
    }
    paste0(
      "<details><summary>",
      line,
      '</summary><div style="padding-left: 1.5em;">',
      paste0(vapply(kids, subtree, character(1L)), collapse = ""),
      "</div></details>"
    )
  }

  items <- vapply(
    shown,
    function(i) {
      if (is.na(i)) {
        return(paste0(
          '<div style="padding-left: 1.1em; opacity: 0.7;">',
          backtrace_omitted(length(branch) - length(shown) + 1L),
          "</div>"
        ))
      }
      others <- off_branch(i)
      paste0(
        '<div style="padding-left: 1.1em;">',
        backtrace_html_line(frames, i),
        "</div>",
        if (length(others)) {
          paste0(
            '<div style="padding-left: 1.5em;">',
            paste0(vapply(others, subtree, character(1L)), collapse = ""),
            "</div>"
          )
        } else {
          ""
        }
      )
    },
    character(1L)
  )

  # Calls at the top that are not on the branch, such as tryCatch().
  top_others <- setdiff(children[["0"]], branch)
  before <- paste0(vapply(top_others, subtree, character(1L)), collapse = "")

  n <- length(branch)
  paste0(
    '<details class="xeusr-backtrace" style="font-family: var(--jp-code-font-family, monospace); ',
    'font-size: var(--jp-code-font-size, 13px);">',
    "<summary>Backtrace (",
    n,
    if (n == 1L) " call" else " calls",
    ")</summary>",
    '<div style="padding: 0.25em 0 0.25em 0.5em;">',
    before,
    paste0(items, collapse = ""),
    "</div></details>"
  )
}

backtrace_html_line <- function(frames, i) {
  label <- backtrace_html_escape(frames$label[[i]])
  location <- frames$location[[i]]

  style <- if (frames$error[[i]]) {
    "font-weight: bold; color: var(--jp-error-color1, #d32f2f);"
  } else if (!frames$user[[i]]) {
    "opacity: 0.7;"
  } else {
    ""
  }

  paste0(
    '<span style="opacity: 0.6;">',
    i,
    ".</span> ",
    if (nzchar(style)) {
      paste0('<span style="', style, '">', label, "</span>")
    } else {
      label
    },
    if (nzchar(location)) {
      paste0(
        ' <span style="opacity: 0.6;">\u00b7 ',
        backtrace_html_escape(location),
        "</span>"
      )
    } else {
      ""
    }
  )
}

backtrace_html_escape <- function(x) {
  x <- gsub("&", "&amp;", x, fixed = TRUE)
  x <- gsub("<", "&lt;", x, fixed = TRUE)
  x <- gsub(">", "&gt;", x, fixed = TRUE)
  gsub('"', "&quot;", x, fixed = TRUE)
}

# The output that shows the backtrace in "tree" mode, as an
# execution_result-like list of JSON data and metadata.
backtrace_display <- function(frames) {
  data <- list(
    "text/plain" = paste(
      c("Backtrace:", backtrace_text(frames)),
      collapse = "\n"
    ),
    "text/html" = backtrace_html(frames)
  )

  list(data = json_object(data), metadata = json_object(NULL))
}
