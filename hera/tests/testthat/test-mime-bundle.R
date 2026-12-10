test_that("text/plain is what print() writes", {
  values <- list(
    data.frame(x = c(1.5, 22), y = c("a", "bb")),
    matrix(c(1.5, 22, 333, 4), 2),
    ts(1:6, frequency = 4, start = 2020),
    letters
  )

  for (x in values) {
    expect_identical(
      mime_bundle(x)$data[["text/plain"]],
      paste(capture.output(print(x)), collapse = "\n")
    )
  }
})

test_that("text/plain uses the value's own print() method", {
  registerS3method(
    "print",
    "hera_test_printed",
    function(x, ...) cat("<printed>\n")
  )
  x <- structure(1, class = "hera_test_printed")

  expect_identical(mime_bundle(x)$data[["text/plain"]], "<printed>")
})

test_that("text/plain captures output sent to the pager", {
  text <- mime_bundle(data(package = "datasets"))$data[["text/plain"]]

  expect_match(text, "Data sets in package", fixed = TRUE)
  expect_match(text, "AirPassengers", fixed = TRUE)
})

test_that("help pages are plain text without overstrike", {
  text <- mime_bundle(utils::help("mean", package = "base"))$data[["text/plain"]]

  expect_match(text, "Arithmetic Mean", fixed = TRUE)
  expect_false(grepl("\b", text, fixed = TRUE))
})

test_that("types a value cannot be represented as are left out", {
  bundle <- mime_bundle(letters, c("text/plain", "text/html", "image/png"))

  expect_named(bundle$data, "text/plain")
})

test_that("help pages are plain text only", {
  bundle <- mime_bundle(utils::help("mean", package = "base"))

  expect_named(bundle$data, "text/plain")
})

test_that("htmltools tags are a standalone, isolated HTML page", {
  skip_if_not_installed("htmltools")

  bundle <- mime_bundle(htmltools::tagList(htmltools::h1("hi")))

  expect_identical(bundle$data[["text/plain"]], "<h1>hi</h1>")
  expect_match(bundle$data[["text/html"]], "^<!doctype html>")
  expect_match(bundle$data[["text/html"]], "<h1>hi</h1>", fixed = TRUE)
  expect_identical(bundle$metadata[["text/html"]], list(isolated = TRUE))
})

test_that("HTML dependencies are inlined, or linked when served", {
  skip_if_not_installed("htmltools")

  dir <- withr::local_tempdir()
  # Exact bytes: writeLines() would write CRLF line endings on Windows.
  writeBin(charToRaw("var x = 1;\n"), file.path(dir, "x.js"))
  writeBin(charToRaw("h1 {}\n"), file.path(dir, "y.css"))
  local_dep <- htmltools::htmlDependency(
    "local",
    "1",
    src = c(file = dir),
    script = "x.js",
    stylesheet = "y.css"
  )
  served_dep <- htmltools::htmlDependency(
    "served",
    "1",
    src = c(href = "https://example.org/served"),
    script = list(list(src = "s.js", type = "module"))
  )
  tag <- htmltools::attachDependencies(
    htmltools::p("a"),
    list(local_dep, served_dep)
  )

  html <- mime_bundle(tag)$data[["text/html"]]

  js <- jsonlite::base64_enc(charToRaw("var x = 1;\n"))
  css <- jsonlite::base64_enc(charToRaw("h1 {}\n"))
  expect_match(html, paste0("data:application/javascript;base64,", js), fixed = TRUE)
  expect_match(html, paste0("data:text/css;base64,", css), fixed = TRUE)
  expect_match(html, '<script src="https://example.org/served/s.js" type="module">', fixed = TRUE)
})

test_that("empty data and metadata are JSON objects", {
  expect_equal(as.character(hera:::json_object(list())), "{}")
  expect_equal(as.character(hera:::json_object(NULL)), "{}")
  expect_equal(
    as.character(hera:::json_object(list("text/plain" = "a"))),
    '{"text/plain":"a"}'
  )
})
