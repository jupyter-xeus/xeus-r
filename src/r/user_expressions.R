# The user_expressions of an execute_request: code that a frontend asks the
# kernel to evaluate after the cell, such as MyST's inline {eval}
# expressions, to get each result in the execute_reply rather than in the
# notebook (https://jupyter-client.readthedocs.io/en/stable/messaging.html).
#
# Each expression is evaluated in the global environment and represented as
# the value of a cell is (render.R), visible or not. Nothing it prints,
# displays or plots is published, its warnings and messages are muffled,
# and an error in one expression only makes that one's result an error.
#
# Returns the results as a JSON object, by name.
user_expressions <- function(names, codes) {
  results <- lapply(codes, user_expression)
  names(results) <- names

  if (!length(results)) {
    results <- namedlist()
  }

  # The data and metadata of each result are already JSON (render.R).
  to_json(results, json_verbatim = TRUE)
}

user_expression <- function(code) {
  the$user_expression <- TRUE
  on.exit(the$user_expression <- NULL, add = TRUE)

  # Plots go to a device of their own, closed afterwards, rather than to
  # the device of a cell or a default device that would open a window or
  # a file.
  previous <- grDevices::dev.cur()
  grDevices::pdf(file = NULL)
  device <- grDevices::dev.cur()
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

  tryCatch(
    {
      result <- NULL
      utils::capture.output(
        result <- suppressWarnings(suppressMessages(
          render_value(user_expression_eval(code))
        ))
      )
      list(
        status = "ok",
        data = result$data,
        metadata = result$metadata
      )
    },
    error = function(cnd) {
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
    }
  )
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
