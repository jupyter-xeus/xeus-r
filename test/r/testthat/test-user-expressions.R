# The results, named as the kernel names them.
parse_user_expressions <- function(json, names) {
  results <- lapply(json, jsonlite::fromJSON, simplifyVector = FALSE)
  expect_length(results, length(names))
  setNames(results, names)
}

test_that("each expression is evaluated in the global environment", {
  local_runtime_bindings(hera_namespace = function() NULL)
  assign("user_expressions_y", 21L, envir = globalenv())
  withr::defer(rm("user_expressions_y", envir = globalenv()))

  results <- parse_user_expressions(
    user_expressions(c("user_expressions_y * 2L", "a <- 1L; a + 1L")),
    c("double", "several")
  )

  expect_identical(names(results), c("double", "several"))
  expect_identical(results$double$status, "ok")
  expect_identical(results$double$data[["text/plain"]], "[1] 42")
  expect_identical(results$double$metadata, setNames(list(), character()))
  expect_identical(results$several$data[["text/plain"]], "[1] 2")
  expect_false(exists("a", envir = environment(), inherits = FALSE))
})

test_that("values are represented with hera's methods", {
  ns <- fake_hera()
  register_fake_method(ns, "xeusr_shown")
  local_runtime_bindings(hera_namespace = function() ns)

  results <- parse_user_expressions(
    user_expressions('structure(1, class = "xeusr_shown")'),
    "rich"
  )

  expect_identical(
    results$rich$data,
    list("text/plain" = "shown", "text/html" = "<b>shown</b>")
  )
  expect_identical(
    results$rich$metadata,
    list("text/html" = list(isolated = TRUE))
  )
})

test_that("an error only makes its own result an error", {
  local_runtime_bindings(hera_namespace = function() NULL)

  results <- parse_user_expressions(
    user_expressions(c('stop("failed")', "1 +", "1L")),
    c("error", "parse", "value")
  )

  expect_identical(results$error$status, "error")
  expect_identical(results$error$ename, "simpleError")
  expect_identical(results$error$evalue, "failed")
  expect_identical(unlist(results$error$traceback), "Error: failed")
  expect_identical(results$parse$status, "error")
  expect_identical(results$value$data[["text/plain"]], "[1] 1")
})

test_that("nothing is published, and graphics devices are restored", {
  calls <- character()
  local_runtime_bindings(
    hera_namespace = function() NULL,
    kernel_call = function(fn, ...) {
      calls <<- c(calls, fn)
      invisible(NULL)
    }
  )

  grDevices::pdf(file = NULL)
  device <- grDevices::dev.cur()
  withr::defer(grDevices::dev.off(device))
  devices <- grDevices::dev.list()

  messages <- sink.number(type = "message")
  outputs <- sink.number()

  results <- parse_user_expressions(
    user_expressions(paste(
      'cat("out")',
      'cat("err", file = stderr())',
      'message("message")',
      'warning("warning")',
      '.xr.runtime$display_data(list("text/plain" = "display"))',
      ".xr.runtime$clear_output()",
      "plot(1)",
      "sink(tempfile())",
      '"quiet"',
      sep = "\n"
    )),
    "quiet"
  )

  expect_identical(sink.number(), outputs)
  expect_identical(sink.number(type = "message"), messages)

  expect_identical(results$quiet$data[["text/plain"]], '[1] "quiet"')
  expect_identical(calls, character())
  expect_identical(grDevices::dev.cur(), device)
  expect_identical(grDevices::dev.list(), devices)
  expect_false(user_expression_active())
})

test_that("an empty request gives no results", {
  expect_identical(user_expressions(character()), character())
})

test_that("a failure around the evaluation only fails its expression", {
  local_runtime_bindings(
    hera_namespace = function() NULL,
    user_expression_device = function() stop("no device")
  )

  results <- parse_user_expressions(
    user_expressions(c("1L", "2L")),
    c("first", "second")
  )

  expect_identical(results$first$status, "error")
  expect_identical(results$first$evalue, "no device")
  expect_identical(results$second$status, "error")
})

test_that("an error that can't be formatted still gives an error result", {
  local_runtime_bindings(
    hera_namespace = function() NULL,
    conditions_format_error = function(cnd) stop("can't format")
  )

  results <- parse_user_expressions(
    user_expressions(c('stop("failed")', "1L")),
    c("error", "value")
  )

  expect_identical(results$error$status, "error")
  expect_identical(results$error$ename, "REvaluationError")
  expect_identical(results$value$data[["text/plain"]], "[1] 1")
})

test_that("devices that expressions leave open are closed", {
  local_runtime_bindings(hera_namespace = function() NULL)

  grDevices::pdf(file = NULL)
  device <- grDevices::dev.cur()
  withr::defer(grDevices::dev.off(device))
  devices <- grDevices::dev.list()

  # More than R's limit of 63 devices.
  results <- parse_user_expressions(
    user_expressions(c(
      rep('pdf(NULL); stop("failed before closing")', 70L),
      "pdf(NULL); pdf(NULL); 1L"
    )),
    c(sprintf("error%d", 1:70), "value")
  )

  evalues <- vapply(results[1:70], function(x) x$evalue, character(1L))
  expect_identical(unique(unname(evalues)), "failed before closing")
  expect_identical(results$value$data[["text/plain"]], "[1] 1")
  expect_identical(grDevices::dev.list(), devices)
  expect_identical(grDevices::dev.cur(), device)
})

test_that("devices opened while formatting an error are closed", {
  local_runtime_bindings(
    hera_namespace = function() NULL,
    conditions_format_error = function(cnd) {
      grDevices::pdf(file = NULL)
      "formatted"
    }
  )
  devices <- grDevices::dev.list()

  results <- parse_user_expressions(
    user_expressions('stop("failed")'),
    "error"
  )

  expect_identical(results$error$traceback, list("formatted"))
  expect_identical(grDevices::dev.list(), devices)
})

test_that("warnings and messages around the evaluation are muffled", {
  local_runtime_bindings(
    hera_namespace = function() NULL,
    user_expression_device = function() {
      warning("device warning")
      message("device message")
      grDevices::pdf(file = NULL)
    },
    conditions_format_error = function(cnd) {
      warning("format warning")
      "formatted"
    }
  )

  expect_silent(
    results <- parse_user_expressions(
      user_expressions(c("1L", 'stop("failed")')),
      c("value", "error")
    )
  )

  expect_identical(results$value$data[["text/plain"]], "[1] 1")
  expect_identical(results$error$traceback, list("formatted"))
})

test_that("an expression can remove the sinks it runs with", {
  local_runtime_bindings(hera_namespace = function() NULL)

  messages <- sink.number(type = "message")
  outputs <- sink.number()

  results <- parse_user_expressions(
    user_expressions(c('sink(); sink(type = "message"); 1L', "2L")),
    c("removed", "next")
  )

  expect_identical(results$removed$data[["text/plain"]], "[1] 1")
  expect_identical(results[["next"]]$data[["text/plain"]], "[1] 2")
  expect_identical(sink.number(), outputs)
  expect_identical(sink.number(type = "message"), messages)
})

test_that("devices opened while formatting a device error are closed", {
  local_runtime_bindings(
    hera_namespace = function() NULL,
    user_expression_device = function() stop("no device"),
    conditions_format_error = function(cnd) {
      grDevices::pdf(file = NULL)
      "formatted"
    }
  )
  devices <- grDevices::dev.list()

  results <- parse_user_expressions(user_expressions("1L"), "value")

  expect_identical(results$value$evalue, "no device")
  expect_identical(results$value$traceback, list("formatted"))
  expect_identical(grDevices::dev.list(), devices)
})

test_that("bytes that are not UTF-8 only change their own result", {
  local_runtime_bindings(hera_namespace = function() NULL)

  json <- user_expressions(c(
    "stop(errorCondition(rawToChar(as.raw(c(0x61, 0xff, 0x62)))))",
    '"\\u00e9"'
  ))
  expect_true(all(validUTF8(json)))

  results <- parse_user_expressions(json, c("error", "value"))
  expect_identical(results$error$status, "error")
  expect_identical(results$error$ename, "error")
  expect_identical(results$error$evalue, "a\ufffdb")
  expect_identical(results$value$data[["text/plain"]], '[1] "\u00e9"')
})
