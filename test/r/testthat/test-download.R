# The WebAssembly replacements of download.file(), url() and file(). The
# download itself is mocked, so that they can be tested on any platform.

local_mocked_download <- function(lines = "hello", env = parent.frame()) {
  local_mocked_bindings(
    download.file = function(url, destfile, ...) {
      writeLines(lines, destfile)
      invisible(0L)
    },
    .package = "utils",
    .env = env
  )
}

test_that("download.file() returns 0 on success, invisibly", {
  local_runtime_bindings(kernel_call = function(...) NULL)

  expect_invisible(
    status <- xeus_download_file("https://example.com", tempfile())
  )
  expect_identical(status, 0L)
})

test_that("download.file() signals an error when the download fails", {
  local_runtime_bindings(kernel_call = function(...) "404")

  expect_error(
    xeus_download_file("https://example.com", tempfile()),
    "Download failed"
  )
})

test_that("file() keeps its download as long as the connection", {
  local_mocked_download()

  con <- xeus_file("https://example.com/data.txt")
  on.exit(close(con))
  gc()

  expect_identical(readLines(con), "hello")
})

test_that("url() keeps its download as long as the connection", {
  local_mocked_download()

  con <- xeus_url("https://example.com/data.txt")
  on.exit(close(con))
  gc()

  expect_identical(readLines(con), "hello")
})

test_that("file() opens local files as base::file() does", {
  path <- withr::local_tempfile(lines = "local")

  con <- xeus_file(path)
  on.exit(close(con))

  expect_identical(readLines(con), "local")
})
