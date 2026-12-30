test_that("the runtime does not depend on the search path", {
  # The runtime's parent is the base namespace, whose parent is the global
  # environment: functions of other packages must be bound in the runtime
  # (imports.R) or called with `::`, or user code could mask them.
  runtime <- .xr.runtime
  names <- ls(runtime, all.names = TRUE)
  fns <- Filter(
    function(fn) is.function(fn) && identical(environment(fn), runtime),
    mget(names, envir = runtime)
  )

  unbound <- lapply(fns, function(fn) {
    globals <- codetools::findGlobals(fn)
    Filter(
      function(name) {
        !exists(name, envir = runtime, inherits = FALSE) &&
          !exists(name, envir = .BaseNamespaceEnv, inherits = FALSE)
      },
      globals
    )
  })
  unbound <- unbound[lengths(unbound) > 0L]

  expect_identical(unbound, setNames(list(), character()))
})

test_that("the runtime is attached as tools:xeus-r, with its API", {
  env <- as.environment("tools:xeus-r")

  expect_identical(get(".xr.runtime", envir = env), .xr.runtime)
  expect_true(is.function(.xr.api.info))
  expect_true(all(
    paste0(".xr.api.", names(.xr.runtime$api)) %in% ls(env, all.names = TRUE)
  ))
})

test_that("tools:xeus-r is attached again when it was detached", {
  detach("tools:xeus-r", character.only = TRUE)
  expect_false("tools:xeus-r" %in% search())

  expect_true(api_attach())
  expect_true("tools:xeus-r" %in% search())
  expect_false(api_attach())
})

test_that("the API lists only capabilities it provides", {
  info <- .xr.api.info()

  expect_setequal(
    info$capabilities,
    c(
      "display",
      "clear_output",
      "text_plain",
      "comm",
      "cell_options",
      "frontend_capabilities",
      "uncaught_error",
      "error_data",
      "log",
      "parent_header",
      "browser_prompt",
      "display_id",
      "complete_request",
      "inspect_request"
    )
  )
})

test_that("a display id is a single, non-empty string", {
  for (id in list(NULL, 1, "", NA_character_, c("a", "b"))) {
    expect_error(.xr.api.display_data_with_id(id), "single, non-empty string")
    expect_error(.xr.api.update_display_data(id), "single, non-empty string")
  }
})

test_that("the API describes the kernel as a named list", {
  info <- .xr.api.info()

  expect_named(info, c("xeusr", "capabilities"))
  # Outside a kernel, as these tests run, the xeus-r version is unknown.
  expect_identical(info$xeusr, NA_character_)
})
