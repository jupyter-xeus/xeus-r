the <- hera:::the

local_presentation_state <- function(
  present_errors = TRUE,
  cell = new.env(parent = emptyenv()),
  show_error_messages = TRUE,
  .local_envir = parent.frame()
) {
  old <- list(
    present_errors = the$present_errors,
    cell = the$cell,
    error_presentation = the$error_presentation
  )

  withr::local_options(
    show.error.messages = show_error_messages,
    .local_envir = .local_envir
  )

  withr::defer(
    {
      the$present_errors <- old$present_errors
      the$cell <- old$cell
      the$error_presentation <- old$error_presentation
    },
    envir = .local_envir
  )

  the$present_errors <- present_errors
  the$cell <- cell
  the$error_presentation <- NULL

  invisible(NULL)
}

test_that("hera handlers are appended after existing handlers", {
  user_error <- function(cnd) NULL
  user_warning <- function(cnd) NULL

  handlers <- hera:::conditions_handlers_append(
    list(error = user_error, warning = user_warning)
  )

  expect_identical(names(handlers), c("error", "warning", "error", "interrupt"))
  expect_identical(handlers[[1L]], user_error)
  expect_identical(handlers[[2L]], user_warning)
  expect_identical(handlers[[3L]], hera:::conditions_handle_error)
})

test_that("re-initialization does not duplicate hera handlers", {
  user_error <- function(cnd) NULL

  once <- hera:::conditions_handlers_append(list(error = user_error))
  twice <- hera:::conditions_handlers_append(once)

  expect_identical(twice, once)
})

test_that("presentation is suppressed and restored", {
  local_presentation_state()

  expect_true(hera:::conditions_presentation_begin())
  expect_false(getOption("show.error.messages"))

  expect_true(hera:::conditions_presentation_end())
  expect_true(getOption("show.error.messages"))

  # Idempotent.
  expect_false(hera:::conditions_presentation_end())
  expect_true(getOption("show.error.messages"))
})

test_that("suppression is not nested", {
  local_presentation_state()

  expect_true(hera:::conditions_presentation_begin())
  expect_false(hera:::conditions_presentation_begin())

  hera:::conditions_presentation_end()
  expect_true(getOption("show.error.messages"))
})

test_that("restoration respects later user changes", {
  local_presentation_state()

  hera:::conditions_presentation_begin()
  options(show.error.messages = TRUE)

  expect_true(hera:::conditions_presentation_end())
  expect_true(getOption("show.error.messages"))
  expect_null(the$error_presentation)
})

test_that("the user's disabled setting is preserved", {
  local_presentation_state(show_error_messages = FALSE)

  expect_false(hera:::conditions_presentation_begin())
  expect_false(hera:::conditions_presentation_end())
  expect_false(getOption("show.error.messages"))
})

test_that("presentation applies only when the host presents errors", {
  local_presentation_state(present_errors = FALSE)

  expect_false(hera:::conditions_presentation_begin())
  expect_true(getOption("show.error.messages"))
})

test_that("presentation applies only within a notebook cell", {
  local_presentation_state(cell = NULL)

  expect_false(hera:::conditions_presentation_begin())
  expect_true(getOption("show.error.messages"))
})

test_that("errors returning to a browser or try restart keep console presentation", {
  local_presentation_state()

  for (restart in c("browser", "tryRestart")) {
    args <- list(quote(hera:::conditions_presentation_begin()), function() NULL)
    names(args) <- c("expr", restart)

    expect_false(do.call(withRestarts, args))
    expect_true(getOption("show.error.messages"))
  }
})

test_that("the error handler observes the condition", {
  local_presentation_state()

  cnd <- simpleError("observed")
  hera:::conditions_handle_error(cnd)

  expect_identical(the$cell$condition, cnd)
  expect_false(getOption("show.error.messages"))

  hera:::conditions_presentation_end()
})
