parse_result <- function(result) {
  list(
    data = jsonlite::fromJSON(result$data, simplifyVector = FALSE),
    metadata = jsonlite::fromJSON(result$metadata, simplifyVector = FALSE)
  )
}

test_that("values are shown as text without hera", {
  local_runtime_bindings(hera_namespace = function() NULL)

  result <- parse_result(render_value(head(mtcars)))

  expect_identical(names(result$data), "text/plain")
  expect_identical(
    result$data[["text/plain"]],
    paste(capture.output(print(head(mtcars))), collapse = "\n")
  )
  expect_identical(result$metadata, setNames(list(), character()))
})

test_that("htmlwidgets explain what is missing without a method", {
  local_runtime_bindings(hera_namespace = function() NULL)

  widget <- structure(list(), class = c("leaflet", "htmlwidget"))
  result <- parse_result(suppressMessages(render_value(widget)))

  expect_match(result$data[["text/plain"]], "jupyter.htmlwidgets")
})

test_that("hera's mime_bundle() represents classes it has a method for", {
  ns <- fake_hera()
  register_fake_method(ns, "xeusr_shown")
  local_runtime_bindings(hera_namespace = function() ns)

  x <- structure(1, class = c("xeusr_sub", "xeusr_shown"))
  expect_true(hera_has_mime_bundle(x, ns))

  result <- parse_result(render_value(x))

  expect_identical(
    result$data,
    list("text/plain" = "shown", "text/html" = "<b>shown</b>")
  )
  expect_identical(result$metadata, list("text/html" = list(isolated = TRUE)))
})

test_that("methods for implicit classes are found", {
  ns <- fake_hera()
  register_fake_method(ns, "matrix")

  expect_true(hera_has_mime_bundle(matrix(1:4, 2), ns))
  expect_false(hera_has_mime_bundle(1:4, ns))
})

test_that("hera's default method is not used for other values", {
  ns <- fake_hera()
  local_runtime_bindings(hera_namespace = function() ns)

  expect_false(hera_has_mime_bundle(letters, ns))

  result <- parse_result(render_value(letters))
  expect_identical(
    result$data[["text/plain"]],
    paste(capture.output(print(letters)), collapse = "\n")
  )
})

test_that("warnings of a representation are not deferred", {
  ns <- fake_hera()
  assign(
    "mime_bundle.xeusr_warns",
    function(x, ...) {
      list(data = list("text/plain" = as.character(getOption("warn"))))
    },
    envir = ns$.__S3MethodsTable__.
  )
  local_runtime_bindings(hera_namespace = function() ns)

  warn_level <- function(warn) {
    withr::local_options(warn = warn)
    result <- parse_result(render_value(structure(1, class = "xeusr_warns")))
    expect_identical(getOption("warn"), warn)
    result$data[["text/plain"]]
  }

  expect_identical(warn_level(0L), "1")
  expect_identical(warn_level(2L), "2")
  expect_identical(warn_level(-1L), "-1")
})

test_that("a hera without mime_bundle() is not used", {
  ns <- new.env()

  expect_false(hera_has_mime_bundle(letters, ns))
  expect_false(hera_has_mime_bundle(letters, NULL))
})

test_that("hera is not attached when it is not installed", {
  skip_if(nzchar(system.file(package = "hera")), "hera is installed")

  expect_false(hera_attach())
  expect_false("package:hera" %in% search())
})
