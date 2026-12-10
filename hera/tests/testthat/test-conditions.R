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

test_that("tracebacks start with the error as R's console prints it", {
  f <- function() stop("ouch")
  cnd <- tryCatch(f(), error = identity)

  expect_identical(
    hera:::conditions_format_traceback_header(cnd),
    c("Error in f() : ouch", "", "Traceback:")
  )

  cnd <- simpleError("no call")
  expect_identical(
    hera:::conditions_format_traceback_header(cnd),
    c("Error: no call", "", "Traceback:")
  )

  cnd <- simpleError("two\nlines")
  expect_identical(
    hera:::conditions_format_traceback_header(cnd),
    c("Error: two", "lines", "", "Traceback:")
  )
})

test_that("traceback headers of other conditions are their message", {
  cnd <- structure(class = c("interrupt", "condition"), list())

  expect_identical(
    hera:::conditions_format_traceback_header(cnd),
    c("Interrupted", "", "Traceback:")
  )
})
