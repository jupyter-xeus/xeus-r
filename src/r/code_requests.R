# Requests about the code being written, complete_request and
# inspect_request: handlers that packages register answer them, the
# complete_request and inspect_request capabilities of the API (api.R). When
# none does, the kernel answers itself: with R's own completions
# (completion.R), and without anything to show (inspect.R).

code_requests_init <- function() {
  the$complete_handlers <- handlers_new()
  the$inspect_handlers <- handlers_new()

  invisible(NULL)
}

# Registers `handler`, a function of the code and of the position of the
# cursor in it, that answers a request, or returns NULL to leave it to the
# others. Returns, invisibly, a function without arguments that removes it.
on_complete_request <- function(handler) {
  handlers_add(the$complete_handlers, handler)
}

on_inspect_request <- function(handler) {
  handlers_add(the$inspect_handlers, handler)
}

# The answer to a complete_request, from the host: the matches, the start and
# the end of the code they replace, and the metadata as JSON.
code_request_complete <- function(code, cursor_pos) {
  reply <- code_request_ask(
    the$complete_handlers,
    list(code, cursor_pos),
    complete_reply,
    "A complete_request"
  )
  if (!is.null(reply)) {
    return(reply)
  }

  result <- complete(code, cursor_pos)
  list(result[[1L]], as.integer(result[[2L]]), "{}")
}

# The answer to an inspect_request, from the host: whether something was
# found, then the data and the metadata as JSON.
code_request_inspect <- function(code, cursor_pos, detail_level = 0L) {
  reply <- code_request_ask(
    the$inspect_handlers,
    list(code, cursor_pos, detail_level),
    inspect_reply,
    "An inspect_request"
  )
  reply %||% inspect(code, cursor_pos)
}

# Asks the handlers, the last registered first, until one answers. `reply`
# checks an answer, and converts it for the host. The user is writing code,
# not running it: what a handler prints is dropped, its warnings and messages
# are muffled, and an error or a jump in it is logged, and leaves the request
# to the next one.
code_request_ask <- function(registry, args, reply, what) {
  for (handler in rev(handlers_list(registry))) {
    answer <- NULL
    conditions_call_observer(
      function() {
        value <- suppressWarnings(suppressMessages(
          user_expression_quietly(do.call(handler, args))
        ))
        if (!is.null(value)) {
          answer <<- reply(value)
        }
      },
      list(),
      what
    )
    if (!is.null(answer)) {
      return(answer)
    }
  }

  NULL
}

complete_reply <- function(x) {
  start <- x$cursor_start
  end <- x$cursor_end
  if (
    !is.list(x) ||
      !is.character(x$matches) ||
      anyNA(x$matches) ||
      !rlang::is_integerish(c(start, end), n = 2L, finite = TRUE) ||
      start < 0 ||
      end < start
  ) {
    stop("not the content of a complete_reply")
  }

  list(
    enc2utf8(as.character(x$matches)),
    as.integer(c(start, end)),
    as.character(json_object(x$metadata))
  )
}

inspect_reply <- function(x) {
  if (!is.list(x) || !is.list(x$data) || !rlang::is_named(x$data)) {
    stop("not the content of an inspect_reply")
  }

  list(
    TRUE,
    as.character(json_object(x$data)),
    as.character(json_object(x$metadata))
  )
}
