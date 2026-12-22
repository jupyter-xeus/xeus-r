local_log_calls <- function(.env = parent.frame()) {
  calls <- new.env(parent = emptyenv())
  calls$sent <- list()
  local_runtime_bindings(
    is_xeusr = function() TRUE,
    kernel_call = function(fn, level, message) {
      calls$sent[[length(calls$sent) + 1L]] <- c(fn, level, message)
      TRUE
    },
    .env = .env
  )
  calls
}

test_that("log messages interpolate the caller's variables", {
  calls <- local_log_calls()
  withr::local_options(xeusr.log_level = "info")

  value <- 42
  log_info("value = {value}")

  expect_identical(calls$sent, list(c("xeusr_log", "INFO", "value = 42")))
})

test_that("messages above the log level are neither built nor sent", {
  calls <- local_log_calls()
  withr::local_options(xeusr.log_level = "error")

  built <- FALSE
  log_debug("{built <- TRUE}")
  log_warning("ignored")

  expect_false(built)
  expect_identical(calls$sent, list())
})

test_that("the level is the option, else the environment variable, else warning", {
  withr::local_options(xeusr.log_level = NULL)

  withr::local_envvar(XEUS_R_LOG_LEVEL = NA)
  expect_true(log_enabled("warning"))
  expect_false(log_enabled("info"))

  withr::local_envvar(XEUS_R_LOG_LEVEL = "DEBUG")
  expect_true(log_enabled("debug"))

  withr::local_options(xeusr.log_level = "off")
  expect_false(log_enabled("error"))

  withr::local_options(xeusr.log_level = "nonsense")
  expect_true(log_enabled("warning"))
  expect_false(log_enabled("info"))
})

test_that("the API writes lines at a level and says whether it did", {
  calls <- local_log_calls()
  withr::local_options(xeusr.log_level = "warning")

  expect_true(api$log("error", c("first", "second")))
  expect_false(api$log("info", "not written"))
  expect_true(api$log_enabled("warning"))
  expect_false(api$log_enabled("debug"))

  expect_identical(
    calls$sent,
    list(c("xeusr_log", "ERROR", "first\nsecond"))
  )
})

test_that("a message that the kernel could not write is not written", {
  withr::local_options(xeusr.log_level = "warning")
  local_runtime_bindings(
    is_xeusr = function() TRUE,
    kernel_call = function(...) FALSE
  )

  expect_false(api$log("error", "lost"))
  expect_true(api$log_enabled("error"))
})

test_that("logging does nothing outside a kernel, and never fails", {
  withr::local_options(xeusr.log_level = "debug")
  local_runtime_bindings(is_xeusr = function() FALSE)
  expect_false(log_write("error", "outside"))

  local_runtime_bindings(
    is_xeusr = function() TRUE,
    kernel_call = function(...) stop("no kernel")
  )
  expect_false(log_write("error", "failing"))
  expect_no_error(log_error("failing"))
})

test_that("the API refuses unknown levels", {
  expect_error(api$log("off", "message"), "must be one of")
  expect_error(api$log(c("info", "error"), "message"), "must be one of")
  expect_error(api$log_enabled("verbose"), "must be one of")
})
