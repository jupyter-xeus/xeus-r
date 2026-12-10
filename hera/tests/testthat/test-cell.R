the <- hera:::the

test_that("cell_options() requires a notebook cell", {
  old <- the$cell
  the$cell <- NULL
  withr::defer(the$cell <- old)

  expect_error(hera::cell_options(xeusr.cell.test = 1), "notebook cell")
})

test_that("cell_options() are restored when the cell ends", {
  withr::local_options(xeusr.cell.test = "original")

  old <- the$cell
  the$cell <- NULL
  withr::defer(the$cell <- old)

  hera:::cell_begin(1L)
  hera::cell_options(xeusr.cell.test = "temporary")
  expect_identical(getOption("xeusr.cell.test"), "temporary")

  hera:::cell_end()
  expect_identical(getOption("xeusr.cell.test"), "original")
})

test_that("display lists extend when they start with the previous one", {
  extends <- hera:::graphics_snapshot_extends

  expect_true(extends(list(), list("a")))
  expect_true(extends(list("a"), list("a", "b")))
  expect_true(extends(list("a"), list("a")))
  expect_false(extends(list("a", "b"), list("a")))
  expect_false(extends(list("a"), list("b", "a")))
})

test_that("a pending plot is replaced by its extensions and published otherwise", {
  sent <- list()
  local_mocked_bindings(
    send_plot = function(plot) sent[[length(sent) + 1L]] <<- plot,
    .package = "hera"
  )

  cell <- new.env(parent = emptyenv())
  first <- list(list("a"))
  extended <- list(list("a", "b"))
  other <- list(list("c"))

  hera:::graphics_hold(cell, first)
  hera:::graphics_hold(cell, extended)
  expect_length(sent, 0L)
  expect_identical(cell$graphics_pending, extended)

  hera:::graphics_hold(cell, other)
  expect_identical(sent, list(extended))
  expect_identical(cell$graphics_pending, other)
})

test_that("aborting a cell publishes its graphics, then ends it", {
  old <- the$cell
  the$cell <- NULL
  withr::defer(the$cell <- old)

  published <- FALSE
  local_mocked_bindings(
    graphics_end = function() published <<- TRUE,
    .package = "hera"
  )

  hera:::cell_begin(1L)
  the$cell$graphics_device <- 2L

  hera:::cell_abort_execution()

  expect_true(published)
  expect_null(the$cell)
})

test_that("a failure to publish graphics does not stop the cell from ending", {
  old <- the$cell
  the$cell <- NULL
  withr::defer(the$cell <- old)

  local_mocked_bindings(
    graphics_end = function() stop("cannot publish"),
    .package = "hera"
  )

  hera:::cell_begin(1L)
  the$cell$graphics_device <- 2L

  expect_no_error(hera:::cell_abort_execution())
  expect_null(the$cell)
})
