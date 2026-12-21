# The user_expressions of an execute_request: code that a frontend asks the
# kernel to evaluate after the cell, such as MyST's inline {eval}
# expressions, to get each result in the execute_reply rather than in the
# notebook (https://jupyter-client.readthedocs.io/en/stable/messaging.html).
#
# Each expression is evaluated in the global environment and represented as
# the value of a cell is (render.R), visible or not. Nothing it prints or
# writes to stderr, displays or plots is published, its warnings and
# messages are muffled, and an error in one expression, wherever it
# happens, only makes that one's result an error. The kernel makes console
# input unavailable meanwhile (input_unavailable_scope).
#
# Returns the results as a JSON array, in the order of `codes`: the kernel
# gives each its expression's name, which can be any string, even one that
# R names would not keep.
user_expressions <- function(codes) {
  results <- lapply(codes, user_expression)

  # The data and metadata of each result are already JSON (render.R).
  to_json(unname(results), json_verbatim = TRUE)
}

user_expression <- function(code) {
  the$user_expression <- TRUE
  on.exit(the$user_expression <- NULL, add = TRUE)

  tryCatch(
    user_expression_quietly(
      tryCatch(user_expression_value(code), error = user_expression_error)
    ),
    error = function(cnd) user_expression_failure()
  )
}

# The expression's value as a cell's, with its plots on a device of their
# own, closed afterwards, rather than the device of a cell or a default
# device that would open a window or a file.
user_expression_value <- function(code) {
  previous <- grDevices::dev.cur()
  device <- user_expression_device()
  on.exit(
    {
      if (device %in% grDevices::dev.list()) {
        grDevices::dev.off(device)
      }
      if (previous %in% grDevices::dev.list()) {
        grDevices::dev.set(previous)
      }
    },
    add = TRUE
  )

  result <- suppressWarnings(suppressMessages(
    render_value(user_expression_eval(code))
  ))

  list(
    status = "ok",
    data = result$data,
    metadata = result$metadata
  )
}

user_expression_device <- function() {
  grDevices::pdf(file = NULL)
  grDevices::dev.cur()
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
# The sinks of the session are restored afterwards, whatever expr did.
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
      close(con)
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
