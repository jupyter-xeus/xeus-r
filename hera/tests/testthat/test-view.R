local_utils_view <- function(view, env = parent.frame()) {
  old <- hera:::the$utils_view
  withr::defer(assign("utils_view", old, envir = hera:::the), envir = env)
  assign("utils_view", view, envir = hera:::the)
}

test_that("View() explains why the data viewer cannot open", {
  local_utils_view(function(x, title) stop("X11 is not available"))

  df <- data.frame(x = 1)
  cnd <- expect_error(
    hera:::xeus_view(df),
    class = "hera_view_unavailable"
  )

  expect_match(conditionMessage(cnd), "X11 is not available", fixed = TRUE)
  expect_match(conditionMessage(cnd), "print() or head()", fixed = TRUE)
})

test_that("View() passes the data and its title to R's viewer", {
  local_utils_view(function(x, title) list(x = x, title = title))

  df <- data.frame(x = 1)

  expect_identical(
    hera:::xeus_view(df),
    list(x = df, title = "Data: df")
  )
  expect_identical(hera:::xeus_view(df, "t")$title, "t")
})

test_that("errors in View()'s data are not about the viewer", {
  local_utils_view(function(x, title) stop("X11 is not available"))

  cnd <- expect_error(hera:::xeus_view(stop("boom")), "boom")
  expect_false(inherits(cnd, "hera_view_unavailable"))
})

test_that("printing a vignette dispatches to hera's method", {
  expect_identical(utils::getS3method("print", "vignette"), print_vignette)
})
