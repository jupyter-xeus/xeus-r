test_that("empty tracebacks produce no output", {
  expect_identical(
    conditions_format_traceback(NULL),
    character()
  )

  expect_identical(
    conditions_format_traceback(list()),
    character()
  )
})

test_that("small tracebacks retain native formatting", {
  trace <- list(
    quote(stop("Error")),
    quote(g()),
    quote(f())
  )

  expect_identical(
    conditions_format_traceback(trace),
    capture.output(base::traceback(x = trace))
  )
})

test_that("large tracebacks preserve both ends and numbering", {
  trace <- lapply(seq_len(120L), function(i) {
    call("f", i)
  })

  expect_identical(
    conditions_format_traceback(trace, max_frames = 6L),
    c(
      "120: f(1L)",
      "119: f(2L)",
      "118: f(3L)",
      "... 114 traceback frames omitted ...",
      "3: f(118L)",
      "2: f(119L)",
      "1: f(120L)"
    )
  )
})

test_that("traceback frame budget is respected", {
  trace <- rep(list(quote(f())), 101L)

  expect_identical(
    conditions_format_traceback(trace[1:100]),
    capture.output(base::traceback(x = trace[1:100]))
  )

  formatted <- conditions_format_traceback(trace)

  expect_length(formatted, 101L)
  expect_identical(
    formatted[[51L]],
    "... 1 traceback frame omitted ..."
  )
})

test_that("odd frame budgets preserve both ends", {
  trace <- rep(list(quote(f())), 10L)

  expect_identical(
    conditions_format_traceback(trace, max_frames = 5L),
    c(
      "10: f()",
      "9: f()",
      "... 5 traceback frames omitted ...",
      "3: f()",
      "2: f()",
      "1: f()"
    )
  )
})

test_that("multiline frames retain native indentation", {
  trace <- rep(
    list(
      quote(
        some_function(
          first_argument = "A reasonably long string",
          second_argument = "Another reasonably long string",
          third_argument = "Yet another reasonably long string"
        )
      )
    ),
    120L
  )

  full <- capture.output(base::traceback(x = trace))

  frames <- grep("^[0-9]+: ", full)

  expected <- c(
    full[seq_len(frames[[26L]] - 1L)],
    "... 70 traceback frames omitted ...",
    full[seq.int(frames[[96L]], length(full))]
  )

  expect_identical(
    conditions_format_traceback(trace, max_frames = 50L),
    expected
  )
})

test_that("native per-frame truncation is preserved", {
  old <- options(traceback.max.lines = 1L)
  on.exit(options(old))

  trace <- rep(
    list(
      quote(
        some_function(
          first_argument = "A reasonably long string",
          second_argument = "Another reasonably long string",
          third_argument = "Yet another reasonably long string"
        )
      )
    ),
    120L
  )

  full <- capture.output(base::traceback(x = trace))
  frames <- grep("^[0-9]+: ", full)

  expected <- c(
    full[seq_len(frames[[4L]] - 1L)],
    "... 114 traceback frames omitted ...",
    full[seq.int(frames[[118L]], length(full))]
  )

  expect_identical(
    conditions_format_traceback(trace, max_frames = 6L),
    expected
  )
})

test_that("invalid frame budgets are rejected", {
  trace <- list(quote(f()))

  for (budget in list(0L, 1L, -1L, NA, Inf, 2.5, "10")) {
    expect_error(
      conditions_format_traceback(trace, max_frames = budget)
    )
  }
})

test_that("errors are shown as R's console prints them", {
  f <- function() stop("ouch")
  cnd <- tryCatch(f(), error = identity)
  expect_identical(conditions_format_error(cnd), "Error in f() : ouch")

  cnd <- simpleError("no call")
  expect_identical(conditions_format_error(cnd), "Error: no call")

  cnd <- simpleError("two\nlines")
  expect_identical(conditions_format_error(cnd), c("Error: two", "lines"))
})

test_that("rlang errors are shown as rlang prints them", {
  withr::local_options(cli.num_colors = 1L, rlang_backtrace_on_error = "none")
  inner <- function() rlang::abort(c("Can't do it.", i = "Some info."))
  outer <- function() {
    withCallingHandlers(
      inner(),
      error = function(e) rlang::abort("Outer failed.", parent = e)
    )
  }
  cnd <- tryCatch(outer(), error = identity)

  lines <- cli::ansi_strip(conditions_format_error(cnd))

  expect_identical(
    lines[1:4],
    c(
      "Error in `outer()`:",
      "! Outer failed.",
      "Caused by error in `inner()`:",
      "! Can't do it."
    )
  )
  # The bullet is a symbol, or a letter without UTF-8.
  expect_match(lines[[5L]], "^. Some info\\.$")
  expect_length(lines, 5L)
})

test_that("rlang errors end with what rlang_backtrace_on_error asks for", {
  withr::local_options(cli.num_colors = 1L)
  f <- function() rlang::abort("Can't.")
  cnd <- tryCatch(f(), error = identity)

  # rlang reminds of rlang::last_trace() in interactive sessions, as the
  # kernel is.
  withr::local_options(
    rlang_backtrace_on_error = "reminder",
    rlang_interactive = TRUE
  )
  lines <- cli::ansi_strip(conditions_format_error(cnd))
  expect_identical(lines[1:2], c("Error in `f()`:", "! Can't."))
  expect_identical(
    lines[[length(lines)]],
    "Run `rlang::last_trace()` to see where the error occurred."
  )

  withr::local_options(rlang_backtrace_on_error = "none")
  expect_identical(
    cli::ansi_strip(conditions_format_error(cnd)),
    c("Error in `f()`:", "! Can't.")
  )
})

test_that("other conditions are shown as their message", {
  cnd <- structure(class = c("interrupt", "condition"), list())
  expect_identical(conditions_format_error(cnd), "Interrupted")
})

test_that("error messages are plain text", {
  withr::local_options(cli.num_colors = 256L)
  cnd <- tryCatch(cli::cli_abort("Can't do {.emph that}."), error = identity)

  expect_match(conditionMessage(cnd), "\033[", fixed = TRUE)
  expect_identical(conditions_format_message(cnd), "Can't do that.")
})
