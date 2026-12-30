# Fresh handlers of the requests about code, restored after the test.
local_code_requests <- function(env = parent.frame()) {
  complete_handlers <- the$complete_handlers
  inspect_handlers <- the$inspect_handlers
  code_requests_init()
  withr::defer(
    {
      the$complete_handlers <- complete_handlers
      the$inspect_handlers <- inspect_handlers
    },
    envir = env
  )
}

test_that("without a handler, completions are R's and nothing is inspected", {
  local_code_requests()

  reply <- code_request_complete("rnorm(", 6L)
  expect_true("mean=" %in% reply[[1]])
  expect_identical(reply[[2]], c(6L, 6L))
  expect_identical(reply[[3]], "{}")

  expect_false(code_request_inspect("rnorm", 5L)[[1]])
})

test_that("a handler answers with the content of the reply", {
  local_code_requests()
  seen <- NULL
  stop_handler <- .xr.api.on_complete_request(function(code, cursor_pos) {
    seen <<- list(code, cursor_pos)
    list(
      matches = c("a", "b"),
      cursor_start = 0,
      cursor_end = 1,
      metadata = list(kinds = list("x", "y"))
    )
  })

  reply <- code_request_complete("a", 1L)
  expect_identical(seen, list("a", 1L))
  expect_identical(reply[[1]], c("a", "b"))
  expect_identical(reply[[2]], c(0L, 1L))
  expect_identical(reply[[3]], '{"kinds":["x","y"]}')

  stop_handler()
  expect_true("rnorm" %in% code_request_complete("rnor", 4L)[[1]])
})

test_that("an inspect handler answers with a MIME bundle", {
  local_code_requests()
  seen <- NULL
  .xr.api.on_inspect_request(function(code, cursor_pos, detail_level) {
    seen <<- detail_level
    list(data = list("text/plain" = "found"))
  })

  reply <- code_request_inspect("x", 1L, 1L)
  expect_identical(seen, 1L)
  expect_identical(reply, list(TRUE, '{"text/plain":"found"}', "{}"))
})

test_that("the last handler is asked first, and NULL leaves it to the others", {
  local_code_requests()
  asked <- character()
  answer <- function(x) list(matches = x, cursor_start = 0L, cursor_end = 0L)
  on_complete_request(function(code, cursor_pos) {
    asked <<- c(asked, "first")
    answer("first")
  })
  on_complete_request(function(code, cursor_pos) {
    asked <<- c(asked, "last")
    if (code == "last") answer("last")
  })

  expect_identical(code_request_complete("last", 0L)[[1]], "last")
  expect_identical(code_request_complete("first", 0L)[[1]], "first")
  expect_identical(asked, c("last", "last", "first"))
})

test_that("a handler that fails or answers something else is passed over", {
  local_code_requests()
  local_runtime_bindings(log_error = function(...) logged <<- logged + 1L)
  logged <- 0L

  on_complete_request(function(code, cursor_pos) stop("boom"))
  on_complete_request(function(code, cursor_pos) "rnorm")
  on_complete_request(function(code, cursor_pos) {
    list(matches = "x", cursor_start = 2L, cursor_end = 1L)
  })

  expect_true("rnorm" %in% code_request_complete("rnor", 4L)[[1]])
  expect_identical(logged, 3L)
})

test_that("a handler is quiet", {
  local_code_requests()
  on_inspect_request(function(code, cursor_pos, detail_level) {
    cat("printed")
    message("message")
    warning("warning")
    list(data = list("text/plain" = "found"))
  })

  expect_silent(reply <- code_request_inspect("x", 1L))
  expect_true(reply[[1]])
})
