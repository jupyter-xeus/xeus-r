local_hera_version <- function(version, env = parent.frame()) {
  version <- if (is.null(version)) NULL else package_version(version)
  local_runtime_bindings(
    hera_installed_version = function() version,
    .env = env
  )
}

local_unhinted <- function(env = parent.frame()) {
  the <- .xr.runtime$the
  hinted <- the$hera_hinted
  the$hera_hinted <- FALSE
  withr::defer(the$hera_hinted <- hinted, envir = env)
}

test_that("hera is too old before 1.0.0", {
  expect_true(hera_is_outdated(package_version("0.1.1")))
  expect_true(hera_is_outdated(package_version("0.6.0.9010")))
  expect_true(hera_is_outdated(package_version("0.7.0.9000")))
  expect_false(hera_is_outdated(package_version("1.0.0")))
  expect_false(hera_is_outdated(package_version("1.0.0.9000")))
  expect_false(hera_is_outdated(NULL))
})

test_that("a hera too old is not attached, with a warning", {
  local_unhinted()
  local_hera_version("0.6.0.9010")

  expect_snapshot(attached <- hera_attach())
  expect_false(attached)

  # The warning stands for the hint.
  expect_true(.xr.runtime$the$hera_hinted)
})

test_that("without hera, nothing is attached and nothing is said", {
  local_hera_version(NULL)

  expect_no_warning(attached <- hera_attach())
  expect_false(attached)
})

test_that("the hint says to install hera, or to update it", {
  widget <- structure(list(), class = c("leaflet", "htmlwidget"))

  local({
    local_unhinted()
    local_hera_version(NULL)
    expect_message(hera_hint(widget), "Install")
    expect_no_message(hera_hint(widget))
  })

  local({
    local_unhinted()
    local_hera_version("0.6.0.9010")
    expect_snapshot(hera_hint(widget))
  })

  local({
    local_unhinted()
    local_hera_version("1.0.0")
    expect_no_message(hera_hint(widget))
  })
})
