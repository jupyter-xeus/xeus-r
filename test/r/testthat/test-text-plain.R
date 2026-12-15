test_that("text/plain is what print() writes", {
  values <- list(
    data.frame(x = c(1.5, 22), y = c("a", "bb")),
    matrix(c(1.5, 22, 333, 4), 2),
    ts(1:6, frequency = 4, start = 2020),
    letters
  )

  for (x in values) {
    expect_identical(
      text_plain(x),
      paste(capture.output(print(x)), collapse = "\n")
    )
  }
})

test_that("text/plain uses the value's own print() method", {
  registerS3method(
    "print",
    "xeusr_test_printed",
    function(x, ...) cat("<printed>\n")
  )
  x <- structure(1, class = "xeusr_test_printed")

  expect_identical(text_plain(x), "<printed>")
})

test_that("text/plain captures output sent to the pager", {
  text <- text_plain(data(package = "datasets"))

  expect_match(text, "Data sets in package", fixed = TRUE)
  expect_match(text, "AirPassengers", fixed = TRUE)
})

test_that("help pages are plain text without overstrike", {
  text <- text_plain(utils::help("mean", package = "base"))

  expect_match(text, "Arithmetic Mean", fixed = TRUE)
  expect_false(grepl("\b", text, fixed = TRUE))
})

test_that("empty data and metadata are JSON objects", {
  expect_equal(as.character(json_object(list())), "{}")
  expect_equal(as.character(json_object(NULL)), "{}")
  expect_equal(
    as.character(json_object(list("text/plain" = "a"))),
    '{"text/plain":"a"}'
  )
})

test_that("htmlwidgets say what is missing instead of printing", {
  widget <- structure(list(), class = c("leaflet", "htmlwidget"))

  expect_identical(
    text_plain(widget),
    "HTML widget requires the jupyter.htmlwidgets package."
  )
})
