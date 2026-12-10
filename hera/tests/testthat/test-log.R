test_that("log messages interpolate the caller's variables", {
  sent <- NULL
  local_mocked_bindings(
    hera_dot_call = function(fn, name, msg) sent <<- c(name, msg)
  )
  withr::local_options(jupyter.log_level = 2L)

  value <- 42
  log_info("value = {value}")

  expect_identical(sent, c("INFO", "value = 42"))
})

test_that("log messages above the log level are not sent", {
  local_mocked_bindings(
    hera_dot_call = function(...) stop("unexpected log message")
  )
  withr::local_options(jupyter.log_level = 1L)

  expect_silent(log_debug("ignored"))
})
