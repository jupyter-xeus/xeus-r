test_that("cell_options() requires a notebook cell", {
  old <- the$cell
  the$cell <- NULL
  withr::defer(the$cell <- old)

  expect_error(cell_options(xeusr.cell.test = 1), "notebook cell")
})

test_that("cell_options() are restored when the cell ends", {
  withr::local_options(xeusr.cell.test = "original")

  old <- the$cell
  the$cell <- NULL
  withr::defer(the$cell <- old)

  cell_begin(1L)
  cell_options(xeusr.cell.test = "temporary")
  expect_identical(getOption("xeusr.cell.test"), "temporary")

  cell_end()
  expect_identical(getOption("xeusr.cell.test"), "original")
})

test_that("display lists extend when they start with the previous one", {
  extends <- graphics_snapshot_extends

  expect_true(extends(list(), list("a")))
  expect_true(extends(list("a"), list("a", "b")))
  expect_true(extends(list("a"), list("a")))
  expect_false(extends(list("a", "b"), list("a")))
  expect_false(extends(list("a"), list("b", "a")))
})

test_that("a pending plot is replaced by its extensions and finished otherwise", {
  finished <- list()
  local_runtime_bindings(
    graphics_finish = function(cell, plot) {
      finished[[length(finished) + 1L]] <<- plot
    }
  )

  cell <- new.env(parent = emptyenv())
  first <- list(list("a"))
  extended <- list(list("a", "b"))
  other <- list(list("c"))

  graphics_hold(cell, first)
  graphics_hold(cell, extended)
  expect_length(finished, 0L)
  expect_identical(cell$graphics_pending, extended)

  graphics_hold(cell, other)
  expect_identical(finished, list(extended))
  expect_identical(cell$graphics_pending, other)
})

test_that("aborting a cell publishes its graphics, then ends it", {
  old <- the$cell
  the$cell <- NULL
  withr::defer(the$cell <- old)

  published <- FALSE
  local_runtime_bindings(
    graphics_end = function() published <<- TRUE
  )

  cell_begin(1L)
  the$cell$graphics_devices <- list()

  cell_abort_execution()

  expect_true(published)
  expect_null(the$cell)
})

test_that("a failure to publish graphics does not stop the cell from ending", {
  old <- the$cell
  the$cell <- NULL
  withr::defer(the$cell <- old)

  local_runtime_bindings(
    graphics_end = function() stop("cannot publish")
  )

  cell_begin(1L)
  the$cell$graphics_devices <- list()

  expect_no_error(cell_abort_execution())
  expect_null(the$cell)
})
