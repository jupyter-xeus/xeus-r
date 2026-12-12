# A kernel API attached as tools:xeus-r, with the given functions.
local_kernel_api <- function(..., env = parent.frame()) {
  api <- attach(NULL, name = "tools:xeus-r", warn.conflicts = FALSE)
  withr::defer(detach("tools:xeus-r", character.only = TRUE), envir = env)

  fns <- list(version = function() list(version = 1L), ...)
  for (name in names(fns)) {
    assign(paste0(".xr.api.", name), fns[[name]], envir = api)
  }

  invisible(api)
}

test_that("hera detects the kernel by its API", {
  expect_false(is_xeusr())

  local_kernel_api()
  expect_true(is_xeusr())
})

test_that("functions forward to the kernel API", {
  calls <- list()
  record <- function(name) {
    force(name)
    function(...) {
      calls[[name]] <<- list(...)
      name
    }
  }
  local_kernel_api(
    display_data = record("display_data"),
    clear_output = record("clear_output"),
    cell_options = record("cell_options")
  )

  expect_invisible(display_data(list(a = 1), list(b = 2)))
  clear_output(wait = TRUE)
  cell_options(x = 1)

  expect_identical(calls$display_data, list(list(a = 1), list(b = 2)))
  expect_identical(calls$clear_output, list(TRUE))
  expect_identical(calls$cell_options, list(x = 1))
})

test_that("functions are an error outside a kernel", {
  expect_error(display_data(list()), class = "hera_kernel_unavailable")
  expect_error(clear_output(), class = "hera_kernel_unavailable")
  expect_error(cell_options(x = 1), class = "hera_kernel_unavailable")
})

test_that("CommManager is the kernel's comm manager, NULL outside a kernel", {
  expect_null(CommManager)

  manager <- structure(list(), class = "kernel_comm_manager")
  local_kernel_api(comm_manager = function() manager)

  expect_identical(CommManager, manager)
  expect_identical(hera::CommManager, manager)
})

test_that("text/plain is the kernel's, or what print() writes outside a kernel", {
  expect_identical(mime_bundle(1:3)$data[["text/plain"]], "[1] 1 2 3")

  local_kernel_api(text_plain = function(x) "from the kernel")
  expect_identical(mime_bundle(1:3)$data[["text/plain"]], "from the kernel")
})
