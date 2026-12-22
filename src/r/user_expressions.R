# The user_expressions of an execute_request: code that a frontend asks the
# kernel to evaluate after the cell, such as MyST's inline {eval}
# expressions, to get each result in the execute_reply rather than in the
# notebook (https://jupyter-client.readthedocs.io/en/stable/messaging.html).
#
# Each expression is evaluated in the global environment and represented as
# the value of a cell is (render.R), visible or not. Nothing it prints or
# writes to stderr, displays or plots is published, its warnings and
# messages are muffled, and an error in one expression, wherever it
# happens, only makes that one's result an error. The kernel detaches its
# console meanwhile (detached_console_scope): input is unavailable, and
# output is dropped even if an expression removes the sinks set here.
#
# Returns the results as JSON documents, one for each of `codes`, in order:
# the kernel gives each its expression's name, which can be any string, even
# one that R names would not keep.
user_expressions <- function(codes) {
  vapply(
    codes,
    function(code) user_expression_json(user_expression(code)),
    character(1L),
    USE.NAMES = FALSE
  )
}

# The data and metadata of a result are already JSON (render.R). R's strings
# can have bytes that are not UTF-8, as an error's message can, which JSON
# does not accept: each is replaced with U+FFFD.
user_expression_json <- function(result) {
  json <- as.character(tryCatch(
    to_json(result, json_verbatim = TRUE),
    error = function(cnd) to_json(user_expression_failure())
  ))

  if (!validUTF8(json)) {
    json <- iconv(json, "UTF-8", "UTF-8", sub = "\ufffd")
  }

  json
}

# Warnings and messages are muffled around everything, setup and cleanup
# included: R would show a deferred warning in the next cell.
user_expression <- function(code) {
  the$user_expression <- TRUE
  on.exit(the$user_expression <- NULL, add = TRUE)

  tryCatch(
    suppressWarnings(suppressMessages(
      user_expression_quietly(user_expression_result(code))
    )),
    error = function(cnd) user_expression_failure()
  )
}

# Errors are described with the graphics devices still isolated, that of
# opening the expression's own device included: formatting an error can run
# its class's methods, which can open devices too.
user_expression_result <- function(code) {
  user_expression_graphics(
    tryCatch(
      {
        user_expression_device()
        user_expression_value(code)
      },
      error = user_expression_error
    )
  )
}

user_expression_value <- function(code) {
  result <- render_value(user_expression_eval(code))

  list(
    status = "ok",
    data = result$data,
    metadata = result$metadata
  )
}

# Evaluates expr, then closes every graphics device opened meanwhile,
# including those that it left open, as when it fails: R has a limited
# number of them. The device that was current is current again.
user_expression_graphics <- function(expr) {
  previous <- grDevices::dev.cur()
  devices <- grDevices::dev.list()

  on.exit(
    {
      for (device in setdiff(grDevices::dev.list(), devices)) {
        try(grDevices::dev.off(device), silent = TRUE)
      }
      if (previous %in% grDevices::dev.list()) {
        grDevices::dev.set(previous)
      }
    },
    add = TRUE
  )

  expr
}

# A device for the expression's plots, rather than the device of a cell or
# a default device that would open a window or a file.
user_expression_device <- function() {
  grDevices::pdf(file = NULL)
}

user_expression_error <- function(cnd) {
  tryCatch(
    {
      # An error signalled by the expression itself, as stop("..."), has
      # no call, as in a cell, rather than the call that evaluates it.
      if (identical(conditionCall(cnd), user_expression_call)) {
        cnd$call <- NULL
      }

      list(
        status = "error",
        ename = conditions_format_name(cnd),
        evalue = conditions_format_message(cnd),
        traceback = as.list(conditions_format_error(cnd))
      )
    },
    error = function(e) user_expression_failure()
  )
}

# The result of an expression whose error could not be described.
user_expression_failure <- function() {
  message <- "The expression failed, and its error could not be formatted."

  list(
    status = "error",
    ename = "REvaluationError",
    evalue = message,
    traceback = list(message)
  )
}

# Evaluates expr with both of R's output streams going nowhere: what is
# printed and what is written to stderr, including by cat(file = stderr()).
# The sinks that expr adds are removed afterwards. Those it removes itself,
# beyond the one set here, are not restored: like a cell, it can end the
# session's sinks, and R gives no way to put them back.
user_expression_quietly <- function(expr) {
  con <- file(nullfile(), open = "w")
  outputs <- sink.number()
  messages <- sink.number(type = "message")

  on.exit(
    {
      while (sink.number() > outputs) {
        sink()
      }
      if (messages == 2L) {
        sink(type = "message")
      } else {
        try(sink(getConnection(messages), type = "message"), silent = TRUE)
      }
      # closeAllConnections() may have closed it.
      try(close(con), silent = TRUE)
    },
    add = TRUE
  )

  sink(con)
  sink(con, type = "message")

  expr
}

user_expression_call <- quote(eval(expr, globalenv()))

# The value of the last expression in code, as in a cell. Code with no
# expression has the value NULL.
user_expression_eval <- function(code) {
  exprs <- parse(text = code, keep.source = FALSE)

  value <- NULL
  for (expr in exprs) {
    value <- eval(expr, globalenv())
  }

  value
}

user_expression_active <- function() {
  isTRUE(the$user_expression)
}
