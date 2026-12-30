missing_package_error <- function(expr) {
  tryCatch(expr, packageNotFoundError = identity)
}

test_that("the hint names the conda package", {
  hint <- missing_package_hint("xeusrNoSuch.Package")

  expect_match(
    hint[[1]],
    "R package xeusrNoSuch.Package is not in",
    fixed = TRUE
  )
  expect_true("    %mamba install r-xeusrnosuch.package" %in% hint)
})

test_that("there is no hint when it would not help", {
  # Installed, but not where library(lib.loc = ) looked.
  expect_null(missing_package_hint("stats"))

  for (package in list(NULL, NA_character_, "", "a b", c("a", "b"), 1)) {
    expect_null(missing_package_hint(package))
  }
})

test_that("the handler shows the hint for the errors of missing packages", {
  shown <- list()
  local_runtime_bindings(
    display_data = function(data, ...) shown <<- c(shown, data)
  )

  missing_package_handler(simpleError("boom"))
  expect_length(shown, 0L)

  missing_package_handler(missing_package_error(library(xeusrNoSuchPackage)))
  missing_package_handler(missing_package_error(xeusrNoSuchPackage::f))
  missing_package_handler(
    missing_package_error(loadNamespace("xeusrNoSuchPackage"))
  )
  expect_length(shown, 3L)
  for (text in shown) {
    expect_match(text, "%mamba install r-xeusrnosuchpackage", fixed = TRUE)
  }
})
