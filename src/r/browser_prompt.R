# browser() prompts: what packages that show where R is stopped need.
#
# R stops at a browser prompt in browser(), in a function under debug(), at
# each step from there, and in recover(). The kernel sends each prompt to the
# frontend as an input request, and reads no other message until the reply.
# What R sends before the request does reach the frontend, so the kernel
# calls the handlers packages register just before it: the browser_prompt
# capability of the API (api.R).

# The handlers packages register, with on_browser_prompt().
browser_prompt_init <- function() {
  the$browser_handlers <- handlers_new()

  invisible(NULL)
}

# Registers `handler`, a function of the frames, to be called at each
# browser prompt, before the frontend is asked for input: a list of frames,
# as browser_prompt_frames() gives them. It is then called with NULL when R
# goes on: once for each time it stopped, or stepped, until then. As the
# handlers of uncaught errors, it only observes: see
# conditions_call_observer().
#
# Returns, invisibly, a function without arguments that removes it.
on_browser_prompt <- function(handler) {
  handlers_add(the$browser_handlers, handler)
}

# Called by the host at a browser prompt that the frontend will answer.
browser_prompt_stopped <- function() {
  if (length(handlers_list(the$browser_handlers))) {
    browser_prompt_notify(browser_prompt_frames(sys.nframe() - 1L))
  }

  invisible(NULL)
}

# Called by the host after browser_prompt_stopped(), when R doesn't stop
# anymore: when the user answers c, cont or Q, or else at the latest once the
# top-level expression has run, or failed.
browser_prompt_continued <- function() {
  browser_prompt_notify(NULL)
}

browser_prompt_notify <- function(frames) {
  # Here, where the stack is that of the prompt.
  force(frames)

  for (handler in handlers_list(the$browser_handlers)) {
    conditions_call_observer(handler, list(frames), "A browser prompt")
  }

  invisible(NULL)
}

# The calls that led to a browser prompt, given the number of frames on the
# stack there, innermost first: each a list with `call`, the call, and `env`,
# the environment where it evaluates. Without the kernel's own, when it shows
# a value, and those of recover(): the first is the frame the user selected.
# Empty at top level.
browser_prompt_frames <- function(n) {
  top <- error_data_top(n + 1L)
  selected <- browser_prompt_recovered(n)
  if (!is.null(selected)) {
    n <- selected
  }

  kept <- rev(seq_len(max(n - top, 0L)) + top)
  lapply(kept, function(i) list(call = sys.call(i), env = sys.frame(i)))
}

# The number of the frame selected in recover(), if it is what called
# browser(), or NULL. recover() evaluates browser() in the environment of that
# frame, with eval(), whose last frame has it as environment.
browser_prompt_recovered <- function(n) {
  if (n < 3L || !identical(sys.function(n - 2L), utils::recover)) {
    return(NULL)
  }

  env <- sys.frame(n)
  for (i in seq_len(n - 3L)) {
    if (identical(sys.frame(i), env)) {
      return(i)
    }
  }

  NULL
}
