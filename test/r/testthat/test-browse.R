# What browse_link() displays.
local_displayed <- function(.env = parent.frame()) {
  displayed <- new.env()
  local_runtime_bindings(
    display_data = function(data, ...) displayed$data <- data,
    .env = .env
  )
  displayed
}

test_that("web addresses are shown as links", {
  displayed <- local_displayed()

  expect_silent(browse_browser("https://www.r-project.org/?a=1&b=2"))
  expect_identical(
    displayed$data,
    list(
      "text/plain" = "https://www.r-project.org/?a=1&b=2",
      "text/html" = paste0(
        '<a href="https://www.r-project.org/?a=1&amp;b=2" target="_blank" ',
        'rel="noopener noreferrer">https://www.r-project.org/?a=1&amp;b=2</a>'
      )
    )
  )

  browse_browser('http://a.b/"><script>')
  expect_no_match(displayed$data[["text/html"]], "<script>", fixed = TRUE)

  browse_viewer("https://example.com", height = 400)
  expect_identical(displayed$data[["text/plain"]], "https://example.com")
})

test_that("addresses of the kernel's machine say so", {
  displayed <- local_displayed()

  for (url in c(
    "http://127.0.0.1:1234/doc/html/index.html",
    "http://localhost:80",
    "http://[::1]:80/"
  )) {
    browse_browser(url)
    for (type in c("text/plain", "text/html")) {
      expect_match(displayed$data[[type]], "machine that runs the kernel")
    }
  }

  browse_browser("https://localhost.example.com")
  expect_no_match(displayed$data[["text/plain"]], "machine")
})

test_that("files are not opened: the text says where they are", {
  displayed <- local_displayed()

  expect_output(browse_browser("/tmp/report.html"), "/tmp/report.html")
  expect_output(
    browse_viewer("/tmp/index.html", height = NULL),
    "jupyter.display.*/tmp/index.html"
  )
  # Only web addresses are links.
  expect_output(browse_browser("javascript:alert(1)"), "wasn't opened")
  expect_null(displayed$data)
})

test_that("the viewer shows image files", {
  displayed <- local_displayed()

  png <- withr::local_tempfile(fileext = ".PNG")
  writeBin(as.raw(1:10), png)
  expect_silent(browse_viewer(png))
  expect_identical(
    displayed$data,
    list(
      "text/plain" = basename(png),
      "image/png" = as.raw(1:10)
    )
  )

  svg <- withr::local_tempfile(fileext = ".svg", lines = "<svg></svg>")
  browse_viewer(svg)
  expect_match(displayed$data[["image/svg+xml"]], "<svg></svg>", fixed = TRUE)

  # A file that isn't there is not shown.
  displayed$data <- NULL
  expect_output(browse_viewer("/no/such/file.png"), "/no/such/file.png")
  expect_null(displayed$data)
})

test_that("a value that prints in the viewer has a text", {
  withr::local_options(viewer = browse_viewer)

  expect_match(
    text_plain(htmltools::browsable(htmltools::tags$b("x"))),
    "in a viewer that notebooks don't have"
  )
})

test_that("init_browse() keeps the functions of a startup profile", {
  withr::local_options(viewer = NULL, browser = "/usr/bin/firefox")
  init_browse()
  expect_identical(getOption("viewer"), browse_viewer)
  expect_identical(getOption("browser"), browse_browser)

  mine <- function(url, ...) "mine"
  withr::local_options(viewer = mine, browser = mine)
  init_browse()
  expect_identical(getOption("viewer"), mine)
  expect_identical(getOption("browser"), mine)
})
