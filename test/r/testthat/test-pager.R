test_that("the pager writes headers and contents to the output", {
  f1 <- withr::local_tempfile(lines = c("hello", "world"))
  f2 <- withr::local_tempfile(lines = "again")

  out <- utils::capture.output(
    capture_pager(
      c(f1, f2),
      header = c("First", ""),
      title = "Title",
      delete.file = FALSE
    )
  )

  expect_identical(out, c("First", "hello", "world", "again"))
  expect_true(file.exists(f1))
})

test_that("the pager removes overstrike", {
  f <- withr::local_tempfile(lines = "_\bU_\bn_\bd_\be_\br B\bBo\bol\bld\bd")

  out <- utils::capture.output(
    capture_pager(f, header = "", title = "", delete.file = FALSE)
  )

  expect_identical(out, "Under Bold")
})

test_that("the pager honours delete.file", {
  f <- withr::local_tempfile(lines = "temporary")

  utils::capture.output(
    capture_pager(f, header = "", title = "", delete.file = TRUE)
  )

  expect_false(file.exists(f))
})

test_that("file.show() uses the pager set by the kernel", {
  withr::local_options(pager = file.path(R.home("bin"), "pager"))
  init_pager()

  f <- withr::local_tempfile(lines = c("hello", "world"))

  expect_identical(utils::capture.output(file.show(f)), c("hello", "world"))
})

test_that("a pager function set before the kernel starts is kept", {
  pager <- function(files, header, title, delete.file) invisible()
  withr::local_options(pager = pager)

  init_pager()

  expect_identical(getOption("pager"), pager)
})
