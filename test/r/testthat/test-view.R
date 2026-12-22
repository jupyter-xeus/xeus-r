test_that("View() says what to do instead of opening a window", {
  df <- data.frame(x = 1)

  for (view in list(xeus_view, utils::View, View)) {
    cnd <- expect_error(view(df), class = "xeusr_view_unavailable")
    expect_match(conditionMessage(cnd), "print() or head()", fixed = TRUE)

    expect_error(view(df, "title"), class = "xeusr_view_unavailable")
  }
})

test_that("View() never calls R's data viewer", {
  # The kernel's View() is the only one left in utils: R's, which calls
  # the native routine that opens the window, is not kept anywhere.
  expect_identical(utils::View, xeus_view)
  expect_identical(get("View", as.environment("package:utils")), xeus_view)
  expect_false("C_dataviewer" %in% all.names(body(utils::View)))
})

test_that("errors in View()'s data are not about the viewer", {
  cnd <- expect_error(xeus_view(stop("boom")), "boom")
  expect_false(inherits(cnd, "xeusr_view_unavailable"))
})

test_that("printing a vignette dispatches to the kernel's method", {
  expect_identical(utils::getS3method("print", "vignette"), print_vignette)
})
