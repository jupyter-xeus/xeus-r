# The cell's state for a test: a new cell, the kernel's current one.
local_backtrace_cell <- function(.local_envir = parent.frame()) {
  cell <- new.env(parent = emptyenv())
  old <- the$cell
  the$cell <- cell
  withr::defer(the$cell <- old, envir = .local_envir)
  cell
}

# The error that `expr` signals, captured as the kernel's handler does.
capture_error <- function(expr, cell) {
  tryCatch(
    withCallingHandlers(
      expr,
      error = function(cnd) backtrace_capture(cnd, sys.nframe(), cell)
    ),
    error = identity
  )
}

branch_labels <- function(frames) {
  frames$label[backtrace_branch(frames)]
}

test_that("base errors end at the call that raised them", {
  cell <- local_backtrace_cell()
  f <- function() g()
  g <- function() stop("boom")

  cnd <- capture_error(f(), cell)
  frames <- backtrace_frames(cnd, cell)

  expect_true(cell$trace_captured)
  expect_identical(
    tail(branch_labels(frames), 3L),
    c("f()", "g()", 'base::stop("boom")')
  )
  expect_identical(which(frames$error), nrow(frames))
})

test_that("errors of R's internals end at the function they happened in", {
  cell <- local_backtrace_cell()
  f <- function() sqrt("a")

  cnd <- capture_error(f(), cell)
  frames <- backtrace_frames(cnd, cell)

  expect_identical(tail(branch_labels(frames), 1L), "f()")
})

test_that("errors converted from warnings end at warning()", {
  cell <- local_backtrace_cell()
  withr::local_options(warn = 2)
  f <- function() warning("careful")

  cnd <- capture_error(f(), cell)
  frames <- backtrace_frames(cnd, cell)

  expect_identical(
    tail(branch_labels(frames), 2L),
    c("f()", 'base::warning("careful")')
  )
})

test_that("rlang errors end at the function that called abort()", {
  cell <- local_backtrace_cell()
  f <- function() g()
  g <- function() cli::cli_abort("Can't.")

  cnd <- capture_error(f(), cell)
  frames <- backtrace_frames(cnd, cell)

  expect_null(cell$trace)
  expect_identical(tail(branch_labels(frames), 2L), c("f()", "g()"))
  expect_false(any(grepl("abort", frames$label)))
})

test_that("chained rlang errors show the calls of the first error", {
  cell <- local_backtrace_cell()
  inner <- function() rlang::abort("Inner.")
  outer <- function() {
    withCallingHandlers(
      inner(),
      error = function(e) rlang::abort("Outer.", parent = e)
    )
  }

  cnd <- capture_error(outer(), cell)
  frames <- backtrace_frames(cnd, cell)

  expect_identical(tail(branch_labels(frames), 2L), c("outer()", "inner()"))
  expect_identical(sum(frames$error), 1L)
  expect_identical(frames$label[frames$error], "inner()")
})

test_that("the kernel's frames above the error are left out", {
  cell <- local_backtrace_cell()
  f <- function() g()
  g <- function() stop("boom")

  cnd <- capture_error(f(), cell)
  all <- backtrace_frames(cnd, cell)
  cell$trace_top <- match("f()", all$label)

  frames <- backtrace_frames(cnd, cell)
  expect_identical(frames$label, c("g()", 'base::stop("boom")'))
  expect_identical(frames$parent, c(0L, 1L))
})

test_that("a package's function called alone has no backtrace", {
  cell <- local_backtrace_cell()
  f <- function() stop("boom")
  cnd <- capture_error(f(), cell)
  all <- backtrace_frames(cnd, cell)
  # Only stop() is left, as when it is called from the cell.
  cell$trace_top <- match("f()", all$label)

  expect_null(backtrace_frames(cnd, cell))
})

test_that("an rlang error raised from the top has no backtrace", {
  cell <- local_backtrace_cell()
  f <- function() rlang::trace_back()
  trace <- f()
  trace$error_frame <- rep(FALSE, nrow(trace))
  cnd <- rlang::error_cnd(message = "top", trace = trace)

  expect_null(backtrace_frames(cnd, cell))
})

test_that("capturing never fails", {
  cell <- local_backtrace_cell()

  expect_null(backtrace_capture(simpleError("x"), 1e6L, cell))
  expect_false(cell$trace_captured)
  expect_null(backtrace_capture(simpleError("x"), 1L, NULL))
})

# Frames for the formatting tests: a branch of `n` calls of f(), the last
# raising the error.
fake_frames <- function(n, labels = sprintf("f(%d)", seq_len(n))) {
  data.frame(
    row = seq_len(n),
    parent = seq_len(n) - 1L,
    error = seq_len(n) == n,
    label = labels,
    location = c("In [1], line 2", rep("", n - 1L)),
    user = TRUE,
    stringsAsFactors = FALSE
  )
}

test_that("the text backtrace is the branch, numbered", {
  frames <- fake_frames(3L)

  expect_identical(
    backtrace_text(frames),
    c("1. f(1) \u00b7 In [1], line 2", "2. f(2)", "3. f(3)")
  )
})

test_that("the middle of long branches is omitted", {
  frames <- fake_frames(150L)
  text <- backtrace_text(frames, max_frames = 100L)

  expect_length(text, 101L)
  expect_identical(text[[51L]], "... 50 frames omitted ...")
  expect_match(text[[1L]], "^  1\\. f\\(1\\)")
  expect_match(text[[101L]], "^150\\. f\\(150\\)")
  expect_match(
    backtrace_html(frames),
    "... 50 frames omitted ...",
    fixed = TRUE
  )
})

test_that("the HTML backtrace is folded, with the other calls folded", {
  frames <- fake_frames(3L, c("f()", "base::tryCatch(<b>)", "g()"))
  # tryCatch() is not on the branch: f() calls g() through it.
  frames$parent <- c(0L, 1L, 1L)
  frames$user[[2L]] <- FALSE

  html <- backtrace_html(frames)

  expect_match(html, "^<details class=\"xeusr-backtrace\"")
  expect_match(html, "<summary>Backtrace (2 calls)</summary>", fixed = TRUE)
  expect_match(html, "base::tryCatch(&lt;b&gt;)", fixed = TRUE)
  expect_no_match(html, "<b>", fixed = TRUE)
  # The branch, then tryCatch() under f().
  expect_lt(regexpr("f()", html, fixed = TRUE), regexpr("tryCatch", html))
})

test_that("calls are labelled and located as rlang does", {
  expect_identical(backtrace_label(quote(f(x)), "pkg", "::"), "pkg::f(x)")
  expect_identical(
    backtrace_label(quote(f(x)), "pkg", "local"),
    "pkg (local) f(x)"
  )
  expect_identical(backtrace_label(quote(f(x)), "global", "global"), "f(x)")
  expect_identical(backtrace_label(quote(pkg::f(x)), "pkg", "::"), "pkg::f(x)")

  long <- backtrace_deparse(quote(f(
    aaaaaaaaaa,
    bbbbbbbbbb,
    cccccccccc,
    dddddddddd,
    eeeeeeeeee,
    ffffffffff,
    gggggggggg
  )))
  expect_lte(nchar(long), 81L)
  expect_match(long, " ...)$")

  call <- parse(text = "f(1)", srcfile = srcfilecopy("cell-7.R", "f(1)"))[[1L]]
  attr(call, "srcref") <- attr(
    parse(
      text = "\nf(1)",
      keep.source = TRUE,
      srcfile = srcfilecopy("cell-7.R", "\nf(1)")
    ),
    "srcref"
  )[[1L]]
  expect_identical(backtrace_location(call), "In [7], line 2")

  attr(call, "srcref") <- attr(
    parse(
      text = "\nf(1)",
      keep.source = TRUE,
      srcfile = srcfilecopy("/tmp/script.R", "\nf(1)")
    ),
    "srcref"
  )[[1L]]
  expect_identical(backtrace_location(call), "script.R:2")
  expect_identical(backtrace_location(quote(f())), "")
})

test_that("the backtrace option chooses how errors show their calls", {
  cell <- local_backtrace_cell()
  f <- function() stop("boom")
  cnd <- capture_error(f(), cell)

  withr::local_options(xeusr.backtrace = NULL)
  report <- conditions_report(cnd, cell = cell)
  expect_identical(report$traceback, "Error in f() : boom")
  data <- jsonlite::fromJSON(report$display$data)
  expect_match(data[["text/plain"]], "^Backtrace:\n")
  expect_match(data[["text/html"]], "<details", fixed = TRUE)

  withr::local_options(xeusr.backtrace = "text")
  report <- conditions_report(cnd, cell = cell)
  expect_null(report$display)
  expect_identical(
    report$traceback[1:3],
    c("Error in f() : boom", "", "Backtrace:")
  )

  withr::local_options(xeusr.backtrace = "none")
  report <- conditions_report(cnd, cell = cell)
  expect_null(report$display)
  expect_identical(report$traceback, "Error in f() : boom")

  withr::local_options(xeusr.backtrace = "unknown")
  expect_identical(backtrace_mode(), "tree")
})

test_that("R's traceback is used when the kernel saw no error", {
  cell <- local_backtrace_cell()
  cnd <- structure(class = c("interrupt", "condition"), list())

  report <- conditions_report(cnd, list(quote(f())), cell = cell)
  expect_identical(
    report$traceback,
    c("Interrupted", "", "Traceback:", "1: f()")
  )
})

test_that("the kernel's functions are told apart from others", {
  expect_true(backtrace_is_kernel(backtrace_capture))
  expect_true(backtrace_is_kernel(local(
    function() NULL,
    envir = new.env(parent = runtime_env())
  )))
  expect_false(backtrace_is_kernel(eval(quote(function() NULL), globalenv())))
  expect_false(backtrace_is_kernel(base::print))
  expect_false(backtrace_is_kernel(rlang::abort))
})
