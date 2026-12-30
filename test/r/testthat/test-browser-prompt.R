# Fresh handlers of browser prompts, restored after the test.
local_browser_handlers <- function(env = parent.frame()) {
  old <- the$browser_handlers
  browser_prompt_init()
  withr::defer(the$browser_handlers <- old, envir = env)
}

test_that("handlers get the calls that led to the prompt, innermost first", {
  local_browser_handlers()
  seen <- NULL
  on_browser_prompt(function(frames) seen <<- frames)

  inner <- function(x) {
    here <<- environment()
    browser_prompt_stopped()
  }
  outer <- function(y) inner(y + 1)
  here <- NULL
  before <- sys.nframe()
  outer(1)

  # The test's own frames follow, but not those of the kernel's functions.
  frames <- seen[1:2]
  expect_identical(frames[[1]]$call, quote(inner(y + 1)))
  expect_identical(frames[[1]]$env, here)
  expect_identical(frames[[2]]$call, quote(outer(1)))
  expect_identical(frames[[2]]$env$y, 1)
  expect_lte(length(seen), before + 2L)
})

test_that("looking at the frames evaluates no argument", {
  local_browser_handlers()
  seen <- NULL
  on_browser_prompt(function(frames) seen <<- frames)

  stopped <- function(x) browser_prompt_stopped()
  expect_no_error(stopped(stop("evaluated")))

  expect_identical(seen[[1]]$call, quote(stopped(stop("evaluated"))))
})

test_that("handlers get NULL when R goes on, until they are removed", {
  local_browser_handlers()
  seen <- list()
  stop_handler <- .xr.api.on_browser_prompt(function(frames) {
    seen <<- c(seen, list(frames))
  })

  browser_prompt_continued()
  stop_handler()
  stop_handler()
  browser_prompt_continued()

  expect_identical(seen, list(NULL))
})

test_that("a failing handler doesn't stop the others", {
  local_browser_handlers()
  called <- FALSE
  on_browser_prompt(function(frames) stop("boom"))
  on_browser_prompt(function(frames) called <<- TRUE)

  expect_no_error(browser_prompt_stopped())
  expect_true(called)
})

test_that("without frames, the list is empty", {
  expect_identical(browser_prompt_frames(0L), list())
})
