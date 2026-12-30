# A fresh set of open comms, restored after the test.
local_error_data_comms <- function(env = parent.frame()) {
  old <- the$error_data_comms
  the$error_data_comms <- new.env(parent = emptyenv())
  withr::defer(the$error_data_comms <- old, envir = env)
  the$error_data_comms
}

# A comm as error_data_comm_open() uses it: its id, its close handler, and
# what it sends.
fake_comm <- function(id) {
  comm <- new.env()
  comm$id <- id
  comm$sent <- list()
  comm$on_close <- function(handler) comm$close_handler <- handler
  comm$send <- function(data) comm$sent <- c(comm$sent, list(data))
  comm
}

# The data of the error `expr` raises, captured by the kernel's error
# handler as when the data is wanted.
error_data_of <- function(expr) {
  cell <- new.env()
  cnd <- tryCatch(
    withCallingHandlers(
      expr,
      error = function(cnd) error_data_capture(cnd, sys.nframe(), cell)
    ),
    error = identity
  )
  error_data(cnd, cell)
}

test_that("the data is published when an extension or the option asks", {
  comms <- local_error_data_comms()

  withr::local_options(xeusr.error_data = NULL)
  expect_false(error_data_enabled())

  comms[["abc"]] <- fake_comm("abc")
  expect_true(error_data_enabled())

  withr::local_options(xeusr.error_data = FALSE)
  expect_false(error_data_enabled())

  rm(list = "abc", envir = comms)
  withr::local_options(xeusr.error_data = TRUE)
  expect_true(error_data_enabled())
})

test_that("an extension's comm is answered and kept until it closes", {
  comms <- local_error_data_comms()
  withr::local_options(xeusr.error_data = NULL)

  comm <- fake_comm("abc")
  error_data_comm_open(comm, NULL)

  expect_identical(ls(comms), "abc")
  expect_true(error_data_enabled())

  comm$close_handler(NULL)
  expect_identical(ls(comms), character())
  expect_false(error_data_enabled())
})

test_that("the reply names the versions of the format as an array", {
  comms <- local_error_data_comms()
  comm <- fake_comm("abc")
  error_data_comm_open(comm, NULL)

  expect_identical(
    as.character(to_json(comm$sent[[1L]])),
    '{"version":1,"formats":[1]}'
  )
})

test_that("no bundle is made when the data is not wanted", {
  local_error_data_comms()
  withr::local_options(xeusr.error_data = NULL)

  expect_null(error_data_bundle(simpleError("boom"), cell = new.env()))
})

test_that("the bundle is the data under its MIME type", {
  withr::local_options(xeusr.error_data = TRUE)

  bundle <- error_data_bundle(simpleError("boom"), cell = new.env())
  data <- jsonlite::fromJSON(bundle$data, simplifyVector = FALSE)

  expect_named(data, c("application/vnd.r-jupyter.error+json", "text/plain"))
  # The error that follows has the text.
  expect_identical(data[["text/plain"]], "")
  data <- data[[1L]]
  expect_identical(data$version, 1L)
  expect_identical(data$ename, "simpleError")
  expect_identical(data$evalue, "boom")
  expect_identical(data$frames, list())
  expect_identical(data$frames_omitted, 0L)

  condition <- data$conditions[[1L]]
  expect_identical(condition$class, list("simpleError", "error", "condition"))
  expect_identical(condition$message, list(list(text = "boom")))
  expect_identical(condition$bullets, list())
  expect_identical(condition$footer, list())
  expect_null(condition$call)
  expect_null(condition$location)
  expect_identical(as.character(bundle$metadata), "{}")
})

test_that("base errors keep their message, with the frames to stop()", {
  f <- function(x) g(x)
  g <- function(x) stop("boom\nsecond line")

  data <- error_data_of(f(1))

  condition <- data$conditions[[1L]]
  expect_identical(condition$call, "g(x)")
  expect_identical(condition$message, list(list(text = "boom\nsecond line")))
  expect_identical(condition$bullets, list())

  frames <- data$frames
  n <- length(frames)
  calls <- vapply(frames, `[[`, character(1L), "call")
  expect_identical(
    calls[(n - 2L):n],
    c("f(1)", "g(x)", "stop(\"boom\\nsecond line\")")
  )
  expect_true(frames[[n]]$error)
  expect_false(frames[[n - 1L]]$error)
  expect_identical(frames[[n]]$parent, n - 1L)
  expect_identical(frames[[n - 1L]]$parent, n - 2L)
  expect_identical(frames[[n]]$namespace, "base")
})

test_that("cli_abort() errors keep their author's bullets and markup", {
  h <- function(x) {
    f <- "mean"
    cli::cli_abort(
      c(
        "Can't use {.arg x} with {.fn {f}}.",
        i = "{.var x} is {.cls {class(x)}}: {.val {x}}.",
        "!" = "Plain."
      ),
      footer = c(i = "A {.emph footer}.")
    )
  }

  condition <- error_data_of(h(c("a", "b")))$conditions[[1L]]

  expect_identical(condition$call, "h(c(\"a\", \"b\"))")
  expect_identical(
    condition$message,
    list(
      list(text = "Can't use "),
      list(text = "x", classes = I("arg")),
      list(text = " with "),
      list(text = "mean", classes = I("fn")),
      list(text = ".")
    )
  )
  expect_identical(
    condition$bullets,
    list(
      list(
        type = "info",
        text = list(
          list(text = "x", classes = I("var")),
          list(text = " is "),
          list(text = "character", classes = I("cls")),
          list(text = ": "),
          list(text = "a", classes = I("val")),
          list(text = " and "),
          list(text = "b", classes = I("val")),
          list(text = ".")
        )
      ),
      list(type = "warning", text = list(list(text = "Plain.")))
    )
  )
  expect_identical(
    condition$footer,
    list(list(
      type = "info",
      text = list(
        list(text = "A "),
        list(text = "footer", classes = I("emph")),
        list(text = ".")
      )
    ))
  )
})

test_that("abort() errors keep their author's bullets", {
  k <- function() rlang::abort(c("Header", i = "info", "unnamed"))
  condition <- error_data_of(k())$conditions[[1L]]

  expect_identical(condition$message, list(list(text = "Header")))
  expect_identical(
    condition$bullets,
    list(
      list(type = "info", text = list(list(text = "info"))),
      list(type = "text", text = list(list(text = "unnamed")))
    )
  )

  # rlang makes unnamed elements after the first bullets.
  k <- function() rlang::abort(c("Header", "one", "two"))
  bullets <- error_data_of(k())$conditions[[1L]]$bullets
  expect_identical(
    vapply(bullets, `[[`, character(1L), "type"),
    c("bullet", "bullet")
  )
})

test_that("styles in the text's values are left out", {
  withr::local_options(cli.num_colors = 256L)
  pkg <- paste0(cli::col_blue("dplyr"), "::filter")
  styled <- function(condition) {
    grepl("\033", jsonlite::toJSON(condition, auto_unbox = TRUE), fixed = TRUE)
  }
  expect_match(pkg, "\033", fixed = TRUE)

  # conflicted passes bullets it has styled to cli_abort().
  h <- function() cli::cli_abort(c("Pick {.code ::}:", "*" = pkg, i = "{pkg}"))
  condition <- error_data_of(h())$conditions[[1L]]
  plain <- list(list(text = "dplyr::filter"))
  expect_identical(condition$bullets[[1L]]$text, plain)
  expect_identical(condition$bullets[[2L]]$text, plain)

  k <- function() rlang::abort(c(pkg, "*" = pkg))
  condition <- error_data_of(k())$conditions[[1L]]
  expect_identical(condition$message, plain)
  expect_identical(condition$bullets[[1L]]$text, plain)
})

test_that("links are shown as cli does without hyperlinks", {
  spans <- function(x) error_data_cli_spans(x, environment())[[1L]]

  expect_identical(
    spans("{.run [prefer(a::f)](pkg::prefer(a::f))}"),
    list(list(
      text = "prefer(a::f)",
      classes = I("run"),
      code = "pkg::prefer(a::f)"
    ))
  )
  expect_identical(
    spans("{.run pkg::f()}"),
    list(list(text = "pkg::f()", classes = I("run")))
  )
  expect_identical(
    spans("{.href [the site](https://r-project.org)}"),
    list(
      list(text = "the site ("),
      list(text = "https://r-project.org", classes = I("href")),
      list(text = ")")
    )
  )
  expect_identical(
    spans("{.help [filters](stats::filter)}")[[2L]],
    list(text = "?stats::filter", classes = I("help"))
  )
  expect_identical(
    spans("{.vignette [intro](cli::pluralization)}")[[2L]],
    list(text = "vignette(cli::pluralization)", classes = I("vignette"))
  )
})

test_that("the code to run of a link is in the published data", {
  f <- function() {
    cli::cli_abort(c(
      "No project.",
      i = "{.run [Create one](pkg::create('a'))}."
    ))
  }
  data <- jsonlite::fromJSON(
    to_json(error_data_of(f()), null = "null"),
    simplifyVector = FALSE
  )
  spans <- data$conditions[[1L]]$bullets[[1L]]$text
  expect_identical(
    spans[[1L]],
    list(text = "Create one", classes = list("run"), code = "pkg::create('a')")
  )
  expect_identical(spans[[2L]], list(text = "."))
})

test_that("errors of functions without a name have no call", {
  expect_true(error_data_is_named_call(quote(f(x))))
  expect_true(error_data_is_named_call(quote(pkg::f(x))))
  expect_true(error_data_is_named_call(quote(x$f())))
  expect_false(error_data_is_named_call(quote((function(x) x)(1))))
  expect_false(error_data_is_named_call(as.call(list(function(x) x, 1))))
  expect_false(error_data_is_named_call(NULL))

  # The function of an active binding, as conflicted's are.
  env <- new.env()
  makeActiveBinding("filter", function() stop("ambiguous"), env)
  condition <- error_data_of(env$filter)$conditions[[1L]]
  expect_null(condition$call)
  expect_true("call" %in% names(condition))
})

test_that("messages built with side effects are not evaluated again", {
  count <- 0L
  next_message <- function() {
    count <<- count + 1L
    "built"
  }
  k <- function() rlang::abort(next_message())

  condition <- error_data_of(k())$conditions[[1L]]

  expect_identical(count, 1L)
  expect_identical(condition$message, list(list(text = "built")))
})

test_that("a chain keeps what its parents hold", {
  inner <- function() {
    cli::cli_abort(c("Can't do it.", i = "Some {.arg x} info."))
  }
  outer <- function() {
    rlang::try_fetch(inner(), error = function(e) {
      rlang::abort("Outer failed.", parent = e)
    })
  }

  data <- error_data_of(outer())

  expect_identical(data$ename, "rlang_error")
  expect_length(data$conditions, 2L)

  first <- data$conditions[[1L]]
  expect_identical(first$call, "outer()")
  expect_identical(first$message, list(list(text = "Outer failed.")))

  # The parent was signalled and caught before: its markup is text.
  cause <- data$conditions[[2L]]
  expect_identical(cause$call, "inner()")
  expect_identical(cause$message, list(list(text = "Can't do it.")))
  expect_identical(
    cause$bullets,
    list(list(type = "info", text = list(list(text = "Some `x` info."))))
  )

  calls <- vapply(data$frames, `[[`, character(1L), "call")
  expect_true("outer()" %in% calls)
  expect_identical(calls[[length(calls)]], "inner()")
  expect_true(data$frames[[length(calls)]]$error)
})

test_that("only expressions without side effects are evaluated again", {
  expect_true(error_data_is_pure(quote(c("a", i = "b"))))
  expect_true(error_data_is_pure(quote(paste0("a", x))))
  expect_true(error_data_is_pure(quote(msg)))
  expect_true(error_data_is_pure(NULL))
  expect_false(error_data_is_pure(quote(f())))
  expect_false(error_data_is_pure(quote(c("a", f()))))
  expect_false(error_data_is_pure(quote(pkg::f("a"))))
})

# cli styles the innermost part of nested markup.
test_that("nested markup gives a span its innermost class", {
  spans <- error_data_cli_spans("a {.emph {.code b}} c", environment())[[1L]]

  expect_identical(
    spans,
    list(
      list(text = "a "),
      list(text = "b", classes = I("code")),
      list(text = " c")
    )
  )
})

test_that("formatting markup leaves cli's own styles alone", {
  error_data_cli_spans("{.arg x}", environment())
  expect_identical(cli::format_inline("{.arg x}"), "`x`")
})

test_that("long traces keep their first frames and those near the error", {
  expect_identical(error_data_keep(5L, 10L), 1:5)
  expect_identical(error_data_keep(20L, 8L), c(1:2, 15:20))
})

test_that("frames left out give their children their nearest kept ancestor", {
  # A chain 1 <- 2 <- ... <- 6, and 7 called from 2.
  parent <- c(0L, 1L, 2L, 3L, 4L, 5L, 2L)
  kept <- c(1L, 2L, 6L, 7L)

  expect_identical(error_data_reparent(parent, kept), c(0L, 1L, 2L, 2L))
})

test_that("deep recursion is bounded", {
  f <- function(n) if (n == 0L) stop("deep") else f(n - 1L)

  data <- error_data_of(f(300L))

  expect_length(data$frames, error_data_max_frames)
  expect_gt(data$frames_omitted, 100L)
  expect_identical(data$frames[[length(data$frames)]]$call, "stop(\"deep\")")
  parents <- vapply(data$frames, `[[`, integer(1L), "parent")
  expect_true(all(parents < seq_along(parents)))
})

test_that("locations name a cell by its execution count, or a file", {
  cell <- srcfilecopy("cell-12.R", c("x <- 1", "  f(x)"))
  srcref <- srcref(cell, c(2L, 3L, 2L, 6L, 3L, 6L, 2L, 2L))
  expect_identical(
    error_data_location(srcref),
    list(cell = 12L, line = 2L, column = 3L)
  )

  file <- srcfilecopy("/tmp/script.R", "f(x)")
  srcref <- srcref(file, c(1L, 1L, 1L, 4L, 1L, 4L, 1L, 1L))
  expect_identical(
    error_data_location(srcref),
    list(file = "/tmp/script.R", line = 1L, column = 1L)
  )

  expect_null(error_data_location(NULL))
})

test_that("calls are whole, unless they are very long", {
  call <- quote(f(x, function(e) {
    g(e)
  }))
  expect_identical(
    error_data_deparse(call),
    paste(deparse(call, width.cutoff = 80L), collapse = "\n")
  )

  call <- as.call(c(quote(f), as.list(seq_len(1000L))))
  text <- error_data_deparse(call, max = 100L)
  expect_lte(nchar(text), 101L)
  expect_match(text, "...)", fixed = TRUE)
})

test_that("dplyr's chained errors have their causes and frames", {
  skip_if_not_installed("dplyr")

  data <- error_data_of(
    dplyr::mutate(data.frame(x = 1), y = stop("bad value"))
  )

  expect_gte(length(data$conditions), 2L)
  expect_match(data$conditions[[1L]]$call, "mutate", fixed = TRUE)
  cause <- data$conditions[[length(data$conditions)]]
  expect_identical(cause$message, list(list(text = "bad value")))

  calls <- vapply(data$frames, `[[`, character(1L), "call")
  expect_gt(length(calls), 0L)
  expect_true(any(grepl("mutate", calls, fixed = TRUE)))
  error <- vapply(data$frames, `[[`, logical(1L), "error")
  expect_match(calls[error], "mutate", fixed = TRUE, all = FALSE)
})

test_that("errors rethrown from a handler have frames", {
  skip_if_not_installed("ggplot2")

  p <- ggplot2::ggplot(mtcars, ggplot2::aes(mpg, wt)) +
    ggplot2::geom_point(ggplot2::aes(colour = not_a_column))

  data <- error_data_of(ggplot2::ggplot_build(p))

  expect_gte(length(data$conditions), 2L)
  expect_gt(length(data$frames), 0L)
  expect_true(any(vapply(data$frames, `[[`, logical(1L), "error")))
})

test_that("the API gives the structure of a condition", {
  data <- .xr.api.error_data(simpleError("boom"))

  expect_identical(data$version, 1L)
  expect_identical(data$evalue, "boom")
  expect_identical(data$frames, list())
  expect_identical(
    data$conditions[[1L]]$message,
    list(list(text = "boom"))
  )
})

test_that("the API gives the frames of a condition's own trace", {
  f <- function() rlang::abort("boom")
  cnd <- tryCatch(f(), error = identity)

  data <- .xr.api.error_data(cnd)

  calls <- vapply(data$frames, `[[`, character(1L), "call")
  expect_true("f()" %in% calls)
})

test_that("the API refuses what is not a condition", {
  expect_error(.xr.api.error_data("boom"), "must be a condition")
})

# A cell, and fresh handlers of uncaught errors, restored after the test.
local_uncaught_cell <- function(env = parent.frame()) {
  old <- list(
    cell = the$cell,
    handlers = the$uncaught_handlers,
    count = the$uncaught_handler_count
  )
  the$cell <- new.env()
  conditions_init()
  withr::defer(
    {
      the$cell <- old$cell
      the$uncaught_handlers <- old$handlers
      the$uncaught_handler_count <- old$count
    },
    envir = env
  )
  the$cell
}

# Raises the error of `expr` through a handler that calls those of
# uncaught errors, as the kernel's error handler does.
raise_uncaught <- function(expr) {
  tryCatch(
    withCallingHandlers(
      expr,
      error = function(cnd) conditions_uncaught(cnd, sys.nframe())
    ),
    error = identity
  )
}

test_that("a handler of uncaught errors gets the calls that led to its error", {
  withr::local_options(xeusr.error_data = FALSE)
  local_uncaught_cell()
  data <- NULL
  other <- NULL
  on_uncaught_error(function(cnd) {
    data <<- .xr.api.error_data(cnd)
    other <<- .xr.api.error_data(simpleError("other"))
  })
  f <- function() g()
  g <- function() stop("boom")

  raise_uncaught(f())

  calls <- vapply(data$frames, `[[`, character(1L), "call")
  expect_true(all(c("f()", "g()") %in% calls))
  expect_true(any(vapply(data$frames, `[[`, logical(1L), "error")))
  # Another condition has only its own trace.
  expect_identical(other$frames, list())
  # Once the handlers ran, the error's own trace only.
  expect_null(the$uncaught_error)
})

test_that("a handler gets what was captured for an extension", {
  withr::local_options(xeusr.error_data = TRUE)
  cell <- local_uncaught_cell()
  captured <- 0L
  local_runtime_bindings(
    error_data_capture = function(cnd, frame, cell = the$cell) {
      captured <<- captured + 1L
      cell$error_cnd <- cnd
      invisible(NULL)
    }
  )
  data <- NULL
  on_uncaught_error(function(cnd) data <<- .xr.api.error_data(cnd))

  raise_uncaught({
    cnd <- simpleError("boom")
    error_data_capture(cnd, sys.nframe(), cell)
    stop(cnd)
  })

  expect_identical(captured, 1L)
  expect_identical(data$evalue, "boom")
})

data_calls <- function(data) {
  vapply(data$frames, `[[`, character(1L), "call")
}

# The data that a calling handler gets for the error of `expr`, established
# by withCallingHandlers() or by rlang::try_fetch().
data_from_calling <- function(expr) {
  data <- NULL
  tryCatch(
    withCallingHandlers(
      expr,
      error = function(cnd) data <<- .xr.api.error_data(cnd)
    ),
    error = function(cnd) NULL
  )
  data
}
data_from_try_fetch <- function(expr) {
  rlang::try_fetch(expr, error = function(cnd) .xr.api.error_data(cnd))
}
calling <- list(
  withCallingHandlers = data_from_calling,
  try_fetch = data_from_try_fetch
)

test_that("a calling handler gets cli's markup", {
  f <- function(file) cli::cli_abort("Can't find {.file {file}}.")

  for (name in names(calling)) {
    data <- calling[[name]](f("a.csv"))
    expect_identical(
      data$conditions[[1L]]$message,
      list(
        list(text = "Can't find "),
        list(text = "a.csv", classes = I("file")),
        list(text = ".")
      ),
      info = name
    )
  }

  # The handler itself, without a function around it.
  data <- rlang::try_fetch(f("a.csv"), error = .xr.api.error_data)
  expect_length(data$conditions[[1L]]$message, 3L)

  # The stack is gone when a handler of tryCatch() runs.
  data <- tryCatch(f("a.csv"), error = .xr.api.error_data)
  expect_identical(
    data$conditions[[1L]]$message,
    list(list(text = "Can't find 'a.csv'."))
  )
})

test_that("a calling handler gets the calls that led to the error", {
  f <- function(x) g(x)
  g <- function(x) stop("boom")
  internal <- function(x) log(x)
  # R signals these with a class, and calls the handler another way.
  typed <- function(x) list(x)[[3L]]
  object <- function(x) stop(simpleError("boom"))

  for (name in names(calling)) {
    last <- function(expr, n) {
      data <- calling[[name]](expr)
      error <- vapply(data$frames, `[[`, logical(1L), "error")
      expect_identical(which(error), length(error), info = name)
      utils::tail(data_calls(data), n)
    }

    expect_identical(
      last(f(1), 3L),
      c("f(1)", "g(x)", "stop(\"boom\")"),
      info = name
    )
    expect_identical(last(internal("a"), 1L), "internal(\"a\")", info = name)
    expect_identical(last(typed(1), 1L), "typed(1)", info = name)
    expect_identical(
      last(object(1), 2L),
      c("object(1)", "stop(simpleError(\"boom\"))"),
      info = name
    )
  }
})

test_that("the frames of the code that catches are left out", {
  f <- function(fail) fail()
  outer <- function(catch, fail) catch(f(fail))
  fails <- list(
    stop = function() stop("boom"),
    cli = function() cli::cli_abort("boom")
  )

  for (name in names(calling)) {
    for (fail in fails) {
      data <- calling[[name]](f(fail))
      calls <- data_calls(data)
      expect_false(
        any(grepl(
          "^(rlang::)?(tryCatch|withCalling|doTry|try_fetch)",
          utils::tail(calls, 4L)
        )),
        info = name
      )

      # The calls around it stay, and are the parents of those in it.
      calls <- data_calls(calling[[name]](outer(identity, fail)))
      expect_true("outer(identity, fail)" %in% calls, info = name)

      parents <- vapply(data$frames, `[[`, integer(1L), "parent")
      expect_true(all(parents < seq_along(parents)), info = name)
    }
  }
})

test_that("code that catches further out stays", {
  f <- function() stop("boom")
  inner <- function() data_from_try_fetch(f())
  data <- withCallingHandlers(inner(), warning = function(cnd) NULL)
  calls <- data_calls(data)

  i <- match("inner()", calls)
  expect_match(calls[seq_len(i)], "^withCallingHandlers", all = FALSE)
  expect_identical(
    calls[seq.int(i, length(calls))],
    c("inner()", "data_from_try_fetch(f())", "f()", "stop(\"boom\")")
  )
})

test_that("a condition signalled again keeps its first signal", {
  f <- function(x) cli::cli_abort("Bad {.arg x}.")
  g <- function(x) stop("boom")

  for (again in list(rlang::cnd_signal, stop)) {
    resignal <- function(expr) {
      withCallingHandlers(expr, error = function(cnd) again(cnd))
    }
    data <- data_from_calling(resignal(f(1)))
    expect_length(data$conditions[[1L]]$message, 3L)
    expect_identical(utils::tail(data_calls(data), 1L), "f(1)")
  }

  data <- data_from_calling(
    withCallingHandlers(g(1), error = function(cnd) stop(cnd))
  )
  expect_identical(
    utils::tail(data_calls(data), 2L),
    c("g(1)", "stop(\"boom\")")
  )
})

test_that("each error of a chain has its own text", {
  inner <- function() cli::cli_abort("Inner {.arg x}.")
  parent <- NULL
  outer <- function() {
    rlang::try_fetch(inner(), error = function(e) {
      cli::cli_abort("Outer {.fn f}.", parent = e)
    })
  }
  data <- NULL
  tryCatch(
    withCallingHandlers(outer(), error = function(cnd) {
      if (is.null(cnd$parent)) {
        return()
      }
      data <<- .xr.api.error_data(cnd)
      # Its parent is still being signalled too.
      parent <<- .xr.api.error_data(cnd$parent)
    }),
    error = function(cnd) NULL
  )

  expect_length(data$conditions, 2L)
  expect_identical(
    data$conditions[[1L]]$message[[2L]],
    list(text = "f", classes = I("fn"))
  )
  expect_identical(
    data$conditions[[2L]]$message,
    list(list(text = "Inner `x`."))
  )
  expect_identical(
    parent$conditions[[1L]]$message[[2L]],
    list(text = "x", classes = I("arg"))
  )
})

test_that("a condition that is not being signalled has only what it holds", {
  f <- function() stop("boom")
  caught <- tryCatch(f(), error = identity)

  # As R calls a handler, but without a signal.
  data <- do.call(.xr.api.error_data, list(caught))
  expect_identical(data$frames, list())
  data <- rlang::exec(.xr.api.error_data, caught)
  expect_identical(data$frames, list())

  # In the handler of another error.
  other <- NULL
  tryCatch(
    withCallingHandlers(
      stop("other"),
      error = function(cnd) other <<- .xr.api.error_data(caught)
    ),
    error = function(cnd) NULL
  )
  expect_identical(other$frames, list())
})

test_that("a calling handler leaves the cell's record alone", {
  withr::local_options(xeusr.error_data = TRUE)
  cell <- local_uncaught_cell()

  data <- data_from_calling(stop("boom"))

  expect_gt(length(data$frames), 0L)
  expect_identical(ls(cell, all.names = TRUE), character())
})

test_that("parse errors are located where R's parser reports them", {
  location <- function(code, incomplete = FALSE) {
    cnd <- conditions_parse_error(code, "cell-7.R", incomplete)
    error_data_condition(cnd)$location
  }

  expect_identical(
    location("x <- 1\ny <- 1 +* 2"),
    list(cell = 7L, line = 2L, column = 9L)
  )
  expect_identical(
    location("x |> f(_)"),
    list(cell = 7L, line = 1L, column = 6L)
  )
  expect_identical(
    location("x <- \"abc", incomplete = TRUE),
    list(cell = 7L, line = 1L, column = 6L)
  )
  # The end of input: just after the end of the code.
  expect_identical(
    location("x <- 1\nf(a,", incomplete = TRUE),
    list(cell = 7L, line = 2L, column = 5L)
  )
})

test_that("parse errors without a line or column have no location", {
  cnd <- conditions_parse_error("1 +* 2", "cell-7.R")
  cnd$line <- NA_integer_
  expect_null(error_data_condition(cnd)$location)

  # Other conditions without a call have none either.
  expect_null(error_data_condition(simpleError("boom"))$location)
})
