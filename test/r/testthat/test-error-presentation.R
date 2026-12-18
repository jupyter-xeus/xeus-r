local_presentation_state <- function(
  present_errors = TRUE,
  cell = new.env(parent = emptyenv()),
  show_error_messages = TRUE,
  .local_envir = parent.frame()
) {
  old <- list(
    present_errors = the$present_errors,
    cell = the$cell,
    error_presentation = the$error_presentation
  )

  withr::local_options(
    show.error.messages = show_error_messages,
    .local_envir = .local_envir
  )

  withr::defer(
    {
      the$present_errors <- old$present_errors
      the$cell <- old$cell
      the$error_presentation <- old$error_presentation
    },
    envir = .local_envir
  )

  the$present_errors <- present_errors
  the$cell <- cell
  the$error_presentation <- NULL

  invisible(NULL)
}

test_that("kernel handlers are appended after existing handlers", {
  user_error <- function(cnd) NULL
  user_warning <- function(cnd) NULL

  handlers <- conditions_handlers_append(
    list(error = user_error, warning = user_warning)
  )

  expect_identical(names(handlers), c("error", "warning", "error", "interrupt"))
  expect_identical(handlers[[1L]], user_error)
  expect_identical(handlers[[2L]], user_warning)
  expect_identical(handlers[[3L]], conditions_handle_error)
})

test_that("re-initialization does not duplicate kernel handlers", {
  user_error <- function(cnd) NULL

  once <- conditions_handlers_append(list(error = user_error))
  twice <- conditions_handlers_append(once)

  expect_identical(twice, once)
})

test_that("presentation is suppressed and restored", {
  local_presentation_state()

  expect_true(conditions_presentation_begin())
  expect_false(getOption("show.error.messages"))

  expect_true(conditions_presentation_end())
  expect_true(getOption("show.error.messages"))

  # Idempotent.
  expect_false(conditions_presentation_end())
  expect_true(getOption("show.error.messages"))
})

test_that("suppression is not nested", {
  local_presentation_state()

  expect_true(conditions_presentation_begin())
  expect_false(conditions_presentation_begin())

  conditions_presentation_end()
  expect_true(getOption("show.error.messages"))
})

test_that("restoration keeps a setting re-enabled by the user", {
  local_presentation_state()

  conditions_presentation_begin()
  options(show.error.messages = TRUE)

  expect_true(conditions_presentation_end())
  expect_true(getOption("show.error.messages"))
  expect_null(the$error_presentation)
})

test_that("the user's disabled setting is preserved", {
  local_presentation_state(show_error_messages = FALSE)

  expect_false(conditions_presentation_begin())
  expect_false(conditions_presentation_end())
  expect_false(getOption("show.error.messages"))
})

test_that("presentation applies only when the host presents errors", {
  local_presentation_state(present_errors = FALSE)

  expect_false(conditions_presentation_begin())
  expect_true(getOption("show.error.messages"))
})

test_that("presentation applies only within a notebook cell", {
  local_presentation_state(cell = NULL)

  expect_false(conditions_presentation_begin())
  expect_true(getOption("show.error.messages"))
})

test_that("errors returning to a browser or try restart keep console presentation", {
  local_presentation_state()

  for (restart in c("browser", "tryRestart")) {
    args <- list(quote(conditions_presentation_begin()), function() NULL)
    names(args) <- c("expr", restart)

    expect_false(do.call(withRestarts, args))
    expect_true(getOption("show.error.messages"))
  }
})

test_that("the error handler observes the condition", {
  local_presentation_state()

  cnd <- simpleError("observed")
  conditions_handle_error(cnd)

  expect_identical(the$cell$condition, cnd)
  expect_false(getOption("show.error.messages"))

  conditions_presentation_end()
})

test_that("an abort restart with an exit point keeps console presentation", {
  local_presentation_state()

  expect_false(
    withRestarts(
      conditions_presentation_begin(),
      abort = function() NULL
    )
  )
  expect_true(getOption("show.error.messages"))
})

test_that("errors from signalCondition() are observed but not suppressed", {
  local_presentation_state()

  cnd <- simpleError("signalled")

  # signalCondition() returns, but testthat's own handlers further up
  # the stack would treat the signalled error as a test failure.
  tryCatch(
    withCallingHandlers(
      signalCondition(cnd),
      error = conditions_handle_error
    ),
    error = function(e) NULL
  )

  expect_identical(the$cell$condition, cnd)
  expect_true(getOption("show.error.messages"))
  expect_null(the$error_presentation)
})

test_that("errors from rlang::abort() are suppressed before rlang prints them", {
  local_presentation_state()

  # rlang prints the error after signalCondition() returns, unless
  # show.error.messages is FALSE: the next handler sees what rlang
  # will see, then leaves before rlang prints.
  seen <- NULL

  withRestarts(
    withCallingHandlers(
      withCallingHandlers(
        rlang::abort("aborted"),
        error = conditions_handle_error
      ),
      error = function(cnd) {
        seen <<- getOption("show.error.messages")
        invokeRestart("xeusr_leave")
      }
    ),
    xeusr_leave = function() NULL
  )

  expect_false(seen)
  expect_s3_class(the$cell$condition, "rlang_error")

  conditions_presentation_end()
  expect_true(getOption("show.error.messages"))
})

test_that("parse diagnostics report R's message and location", {
  expect_null(conditions_parse_diagnostics("1 + 2", "cell-1.R"))

  diagnostics <- conditions_parse_diagnostics(
    "x <- 1\ny <- )",
    "cell-7.R"
  )

  expect_identical(diagnostics[[1L]], "simpleError")
  expect_match(diagnostics[[2L]], "^cell-7.R:2:6: unexpected '\\)'")
  expect_match(diagnostics[[2L]], "2: y <- )", fixed = TRUE)

  incomplete <- conditions_parse_diagnostics("f <- function(", "cell-1.R")
  expect_match(incomplete[[2L]], "unexpected end of input", fixed = TRUE)
})

test_that("errors from stop() are suppressed", {
  local_presentation_state()

  cnd <- simpleError("stopped")

  try(
    withCallingHandlers(stop(cnd), error = conditions_handle_error),
    silent = TRUE
  )

  expect_identical(the$cell$condition, cnd)
  expect_false(getOption("show.error.messages"))

  conditions_presentation_end()
  expect_true(getOption("show.error.messages"))
})

test_that("a secondary error releases suppression and keeps the first condition", {
  local_presentation_state()

  first <- simpleError("first")
  second <- simpleError("second")

  conditions_handle_error(first)
  expect_false(getOption("show.error.messages"))

  conditions_handle_error(second)
  expect_identical(the$cell$condition, first)
  expect_true(getOption("show.error.messages"))

  # Later errors in the same unwind are not suppressed again.
  conditions_handle_error(simpleError("third"))
  expect_true(getOption("show.error.messages"))
  expect_identical(the$cell$condition, first)

  expect_true(conditions_presentation_end())
  expect_null(the$error_presentation)
  expect_true(getOption("show.error.messages"))
})

# Fresh handlers of uncaught errors, restored after the test.
local_uncaught_handlers <- function(env = parent.frame()) {
  old <- the$uncaught_handlers
  conditions_init()
  withr::defer(the$uncaught_handlers <- old, envir = env)
}

test_that("handlers of uncaught errors get the condition, in order", {
  local_presentation_state()
  local_uncaught_handlers()
  seen <- list()
  on_uncaught_error(function(cnd) {
    seen <<- c(seen, list(list("a", cnd, getOption("show.error.messages"))))
  })
  on_uncaught_error(function(cnd) seen <<- c(seen, list(list("b", cnd))))

  cnd <- simpleError("uncaught")
  conditions_handle_error(cnd)

  expect_identical(seen[[1L]], list("a", cnd, TRUE))
  expect_identical(seen[[2L]], list("b", cnd))
  conditions_presentation_end()
})

test_that("a handler of uncaught errors sees the stack of the error", {
  local_presentation_state()
  local_uncaught_handlers()
  functions <- NULL
  on_uncaught_error(function(cnd) {
    functions <<- lapply(seq_len(sys.nframe()), sys.function)
  })
  failing <- function() conditions_handle_error(simpleError("deep"))

  failing()

  expect_true(any(vapply(functions, identical, logical(1L), failing)))
  conditions_presentation_end()
})

test_that("handlers of uncaught errors can be removed", {
  local_presentation_state()
  local_uncaught_handlers()
  called <- 0L
  stop_handler <- on_uncaught_error(function(cnd) called <<- called + 1L)

  conditions_handle_error(simpleError("one"))
  conditions_presentation_end()
  stop_handler()
  stop_handler()
  conditions_handle_error(simpleError("two"))
  conditions_presentation_end()

  expect_identical(called, 1L)
})

test_that("a failing handler of uncaught errors is logged, and the others run", {
  local_presentation_state()
  local_uncaught_handlers()
  called <- FALSE
  on_uncaught_error(function(cnd) stop("boom"))
  on_uncaught_error(function(cnd) called <<- TRUE)

  expect_no_error(conditions_handle_error(simpleError("uncaught")))

  expect_true(called)
  expect_false(getOption("show.error.messages"))
  conditions_presentation_end()
})

test_that("errors that don't terminate a cell are not uncaught", {
  local_uncaught_handlers()
  called <- 0L
  on_uncaught_error(function(cnd) called <<- called + 1L)

  # Outside a cell.
  local({
    local_presentation_state(cell = NULL)
    conditions_handle_error(simpleError("outside"))
  })

  local_presentation_state()

  # signalCondition() returns.
  tryCatch(
    withCallingHandlers(
      signalCondition(simpleError("signalled")),
      error = conditions_handle_error
    ),
    error = function(e) NULL
  )

  # R's default handler goes to a restart, not to top level.
  withRestarts(
    conditions_handle_error(simpleError("to browser")),
    browser = function() NULL
  )

  # Signalled while an earlier error unwinds.
  conditions_presentation_begin()
  conditions_handle_error(simpleError("secondary"))
  conditions_presentation_end()

  expect_identical(called, 0L)
})

test_that("errors from rlang::abort() are uncaught", {
  local_presentation_state()
  local_uncaught_handlers()
  seen <- NULL
  on_uncaught_error(function(cnd) seen <<- cnd)

  withRestarts(
    withCallingHandlers(
      withCallingHandlers(
        rlang::abort("aborted"),
        error = conditions_handle_error
      ),
      error = function(cnd) invokeRestart("xeusr_leave")
    ),
    xeusr_leave = function() NULL
  )

  expect_s3_class(seen, "rlang_error")
  conditions_presentation_end()
})

test_that("the API registers handlers of uncaught errors", {
  local_presentation_state()
  local_uncaught_handlers()
  seen <- NULL
  stop_handler <- .xr.api.on_uncaught_error(function(cnd) seen <<- cnd)

  cnd <- simpleError("through the API")
  conditions_handle_error(cnd)

  expect_identical(seen, cnd)
  stop_handler()
  conditions_presentation_end()
})

test_that("outside a kernel, an observer is called directly", {
  logged <- character()
  local_runtime_bindings(log_error = function(text) {
    logged <<- c(logged, text)
  })
  seen <- NULL

  conditions_call_observer(function(x, y) seen <<- x + y, list(1, 2), "A")
  conditions_call_observer(function() stop("boom"), list(), "A")

  expect_identical(seen, 3)
  expect_identical(logged, "{what} handler failed: {failure}")
})

test_that("a parse error keeps what happened", {
  cnd <- conditions_parse_error("x <- 1\ny <- 1 +* 2", "cell-1.R")

  expect_s3_class(cnd, c("xeusr_parse_error", "error", "condition"))
  expect_null(conditionCall(cnd))
  expect_identical(
    conditionMessage(cnd),
    "cell-1.R:2:9: unexpected '*'\n1: x <- 1\n2: y <- 1 +*\n           ^"
  )
  expect_identical(cnd$code, "x <- 1\ny <- 1 +* 2")
  expect_identical(cnd$filename, "cell-1.R")
  expect_identical(cnd$line, 2L)
  expect_identical(cnd$column, 9L)
  expect_identical(cnd$reason, "unexpected '*'")
  expect_false(cnd$incomplete)
})

test_that("incomplete code is a parse error", {
  cnd <- conditions_parse_error("f(", "cell-2.R", incomplete = TRUE)

  expect_s3_class(cnd, "xeusr_parse_error")
  expect_identical(cnd$line, 2L)
  expect_identical(cnd$column, 0L)
  expect_identical(cnd$reason, "unexpected end of input")
  expect_true(cnd$incomplete)
})

test_that("an unterminated string is located where it starts", {
  cnd <- conditions_parse_error(
    "1\nx <- \"abc\ny",
    "cell-3.R",
    incomplete = TRUE
  )

  expect_identical(cnd$line, 2L)
  expect_identical(cnd$column, 6L)
  expect_identical(cnd$reason, "unexpected INCOMPLETE_STRING")
  expect_true(cnd$incomplete)
})

test_that("errors of R's lexer keep their location", {
  cnd <- conditions_parse_error("y <- 1\nx |> f(_)", "cell-4.R")

  expect_identical(
    conditionMessage(cnd),
    "pipe placeholder can only be used as a named argument (cell-4.R:2:6)"
  )
  expect_identical(cnd$line, 2L)
  expect_identical(cnd$column, 6L)
  expect_identical(
    cnd$reason,
    "pipe placeholder can only be used as a named argument"
  )

  cnd <- conditions_parse_error("x <- 'a\\qb'", "cell-5.R")
  expect_identical(cnd$line, 1L)
  expect_identical(cnd$column, 9L)
  expect_identical(
    cnd$reason,
    "'\\q' is an unrecognized escape in character string"
  )
})

test_that("code R parses is no parse error", {
  expect_null(conditions_parse_error("1 + 2", "cell-1.R"))
  expect_null(conditions_parse_error_cell("1 + 2", "cell-1.R"))
})

test_that("a parse error without a location keeps the parser's message", {
  location <- conditions_parse_location("unexpected '*'", "cell-1.R")

  expect_identical(location$line, NA_integer_)
  expect_identical(location$column, NA_integer_)
  expect_identical(location$reason, "unexpected '*'")
})

test_that("the cell of a parse error signals it to calling handlers", {
  exprs <- conditions_parse_error_cell("1 +* 2", "cell-1.R")
  expect_length(exprs, 1L)

  seen <- NULL
  caught <- tryCatch(
    withCallingHandlers(
      eval(exprs[[1L]], globalenv()),
      error = function(cnd) seen <<- cnd
    ),
    error = identity
  )

  expect_s3_class(seen, "xeusr_parse_error")
  expect_identical(caught, seen)
  expect_identical(seen$code, "1 +* 2")
})
