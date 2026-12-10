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

test_that("empty data and metadata are JSON objects", {
  expect_equal(as.character(hera:::json_object(list())), "{}")
  expect_equal(as.character(hera:::json_object(NULL)), "{}")
  expect_equal(
    as.character(hera:::json_object(list("text/plain" = "a"))),
    '{"text/plain":"a"}'
  )
})
