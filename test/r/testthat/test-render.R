# A stand-in for hera's namespace: the mime_bundle() generic, a default
# method, and a table where methods are registered. R looks methods up in
# the table of the namespace that defines the generic, so the environment
# is marked as a namespace.
fake_hera <- function() {
  ns <- new.env(parent = globalenv())
  ns$.__NAMESPACE__. <- new.env(parent = baseenv())
  ns$.__NAMESPACE__.$spec <- c(name = "hera", version = "0.0.0")
  ns$.__S3MethodsTable__. <- new.env(parent = baseenv())

  ns$mime_bundle <- function(x, mimetypes = "text/plain", ...) {
    UseMethod("mime_bundle")
  }
  environment(ns$mime_bundle) <- ns

  ns$mime_bundle.default <- function(x, mimetypes = "text/plain", ...) {
    list(data = list("text/plain" = "hera's default"), metadata = list())
  }

  ns
}

register_fake_method <- function(ns, class) {
  assign(
    paste0("mime_bundle.", class),
    function(x, mimetypes = "text/plain", ...) {
      list(
        data = list("text/plain" = "shown", "text/html" = "<b>shown</b>"),
        metadata = list("text/html" = list(isolated = TRUE))
      )
    },
    envir = ns$.__S3MethodsTable__.
  )
}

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

test_that("a hint suggests hera once, for values it shows richer", {
  local_runtime_bindings(hera_namespace = function() NULL)
  withr::defer(the$hera_hinted <- FALSE)
  the$hera_hinted <- FALSE
  skip_if(nzchar(system.file(package = "hera")), "hera is installed")

  expect_no_message(render_value(letters))
  # hera shows htmltools tags as text too.
  expect_no_message(render_value(structure(
    list(name = "h1"),
    class = "shiny.tag"
  )))

  widget <- structure(list(), class = c("leaflet", "htmlwidget"))
  expect_message(render_value(widget), "hera")
  expect_no_message(render_value(widget))
})
