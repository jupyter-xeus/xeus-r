parse_user_expressions <- function(json) {
  jsonlite::fromJSON(json, simplifyVector = FALSE)
}

test_that("each expression is evaluated in the global environment", {
  local_runtime_bindings(hera_namespace = function() NULL)
  assign("user_expressions_y", 21L, envir = globalenv())
  withr::defer(rm("user_expressions_y", envir = globalenv()))

  results <- parse_user_expressions(user_expressions(
    c("double", "several"),
    c("user_expressions_y * 2L", "a <- 1L; a + 1L")
  ))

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

  results <- parse_user_expressions(user_expressions(
    "rich",
    'structure(1, class = "xeusr_shown")'
  ))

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

  results <- parse_user_expressions(user_expressions(
    c("error", "parse", "value"),
    c('stop("failed")', "1 +", "1L")
  ))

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

  results <- parse_user_expressions(user_expressions(
    "quiet",
    paste(
      'cat("out")',
      'message("message")',
      'warning("warning")',
      '.xr.runtime$display_data(list("text/plain" = "display"))',
      ".xr.runtime$clear_output()",
      "plot(1)",
      '"quiet"',
      sep = "\n"
    )
  ))

  expect_identical(results$quiet$data[["text/plain"]], '[1] "quiet"')
  expect_identical(calls, character())
  expect_identical(grDevices::dev.cur(), device)
  expect_identical(grDevices::dev.list(), devices)
  expect_false(user_expression_active())
})
