# The kernel's API for R code, used by the hera package.
#
# The functions are attached to the search path as tools:xeus-r, as
# RStudio's tools:rstudio, and named .xr.api.<name>(). They are the only
# contract between the kernel and hera: native routines and the rest of
# the runtime are private to the kernel, and can change freely.
#
# Capabilities are the contract, so that the kernel and hera are updated
# independently. A capability is one or more .xr.api.* functions with a
# fixed contract: their arguments and behaviour. hera checks the capability
# a function needs when it is called, and falls back or names the xeus-r
# release that provides it.
#
# A capability never changes once released. A new contract is a new
# capability, with new functions, and the old one stays for older versions
# of hera, until a release removes it and says so. Adding a capability is
# not a breaking change.

# .xr.api.info() describes the kernel: its xeus-r version, and the
# capabilities it provides. It is a named list whose elements are only ever
# added, never removed or changed, so that any version of hera can read it.

api_capabilities <- c(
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

api <- list(
  info = function() {
    list(xeusr = xeusr_version(), capabilities = api_capabilities)
  },

  display_data = function(data = NULL, metadata = NULL) {
    display_data(data, metadata)
  },

  # The display_id capability: display_data() under id, a string, and
  # update_display_data(), which replaces what was shown under id, in any
  # cell and as many times as it was. An id lasts as long as the notebook is
  # open. The frontend ignores an update with an id that it doesn't know, and
  # the kernel is not told.
  display_data_with_id = function(id, data = NULL, metadata = NULL) {
    display_data_with_id(id, data, metadata)
  },

  update_display_data = function(id, data = NULL, metadata = NULL) {
    update_display_data(id, data, metadata)
  },

  clear_output = function(wait = FALSE) {
    clear_output(wait)
  },

  # The text the kernel shows for a value: what print() writes.
  text_plain = function(x) {
    text_plain(x)
  },

  comm_manager = function() {
    the$comm_manager
  },

  cell_options = function(...) {
    cell_options(...)
  },

  # What the frontends connected to the kernel announced, by connection
  # (frontend.R): a named list of named lists. Empty when none did.
  frontend_capabilities = function() {
    frontend_capabilities()
  },

  # Calls handler(capabilities, connection) between cells, each time a
  # frontend connection announces its capabilities or changes them, with
  # what it announced and the connection's id. Returns, invisibly, a
  # function without arguments that stops it.
  frontend_on_announce = function(handler) {
    frontend_on_announce(handler)
  },

  # Calls handler(condition) for each error that terminates a cell, with
  # the stack of the error in place, before the error is reported: what it
  # displays shows before the error. It only observes: R's error handling
  # goes on after it, whatever it does. The restarts established outside it
  # are not available to it, and an error or a jump in it stops there. Code
  # R cannot parse ends its cell with an error of class xeusr_parse_error,
  # without a call, whose message is R's error from parse(), and whose
  # fields keep what happened: code, the cell's code; filename, its source
  # file; line and column, the integers R's parser reports, NA when its
  # message doesn't say: for "unexpected end of input", the line after the
  # last one and column 0; reason, what it found there, as "unexpected '*'"
  # or "pipe placeholder can only be used as a named argument", in the
  # session's language; and incomplete, TRUE when the code is only
  # incomplete, as `f(` or an unterminated string (conditions.R).
  # Returns, invisibly, a function without arguments that stops it.
  on_uncaught_error = function(handler) {
    on_uncaught_error(handler)
  },

  # The structure of a condition, as the kernel publishes that of uncaught
  # errors for frontend extensions (error_data.R): a named list, in version
  # 1 of the format. Its frames are those of the trace the condition
  # carries, such as rlang's. For an error being signalled, from a handler
  # of on_uncaught_error() or a calling handler, such as those of
  # withCallingHandlers() and rlang::try_fetch(), they are those of the
  # calls that led to the error, with where each is in the notebook, and the
  # text is its author's, with cli's markup. Those of the code that
  # established the calling handler are left out. A handler of tryCatch()
  # runs too late for it.
  error_data = function(cnd) {
    error_data_api(cnd)
  },

  # Writes message, a character vector of lines, to the kernel's log, at
  # level: one of "error", "warning", "info" or "debug". The kernel's log
  # is its stderr, which the Jupyter server shows, and the file the
  # XEUS_R_LOG_FILE environment variable names; never the notebook. The
  # message is written if the log level, options(xeusr.log_level =), or
  # else the XEUS_R_LOG_LEVEL environment variable, or else "warning",
  # lets it through. Returns, invisibly, whether it was written, to at least
  # one of the two: FALSE if the level stops it, or if neither can be
  # written to (log.R).
  log = function(level, message) {
    log_write(level, message)
  },

  # Whether the log level lets a message at level through now,
  # so that a caller can skip building a message that would not be.
  log_enabled = function(level) {
    log_enabled(level)
  },

  # The header of the request the kernel is handling, a named list with its
  # msg_id and msg_type: an execute_request in a cell, a comm_msg or a
  # comm_open in a comm's handler. What is published meanwhile has it as
  # parent, so that a frontend can route it, as output widgets do. An empty
  # list before the first request.
  parent_header = function() {
    parent_header()
  },

  # Evaluates code with header, one that parent_header() gave earlier, as
  # the parent of what is published, and returns its value. A comm's handler
  # shows its output in a cell this way: no cell sent the comm message.
  with_parent_header = function(header, code) {
    with_parent_header(header, code)
  },

  # Calls handler(frames) each time R stops at a browser prompt, in
  # browser(), under debug(), at each step from there, or in recover(),
  # before the frontend is asked for input: what the handler sends reaches
  # the frontend while R waits. frames is a list of the calls that led there,
  # innermost first, each a named list with `call` and `env`, the environment
  # where it evaluates: elements are only ever added to it. It is empty at top
  # level, and starts at the selected frame in recover(). When R goes on,
  # calls handler(NULL): as soon as the user answers c, cont or Q, otherwise
  # at the latest at the end of the top-level expression. Not called when the
  # frontend doesn't answer input requests: browser() doesn't stop. The
  # handler only observes: an error or a jump in it is logged, and stops
  # there, and it can't ask for input (browser_prompt.R). Returns, invisibly,
  # a function without arguments that stops it.
  on_browser_prompt = function(handler) {
    on_browser_prompt(handler)
  },

  # The complete_request capability. Calls handler(code, cursor_pos) when the
  # frontend asks how to complete code: a string, with the cursor after its
  # first cursor_pos characters. It returns a list with the content of
  # Jupyter's complete_reply: matches, a character vector; cursor_start and
  # cursor_end, the positions of the code that a match replaces; and
  # optionally metadata, a named list. Or NULL, to leave the request to the
  # handlers registered before it, the last one being asked first, and then to
  # the kernel, which gives R's own completions. What the handler prints is
  # dropped, and its warnings and messages are muffled. An error or a jump in
  # it, or a value that isn't one of these, is logged, and counts as NULL
  # (code_requests.R). Returns, invisibly, a function without arguments that
  # stops it.
  on_complete_request = function(handler) {
    on_complete_request(handler)
  },

  # The inspect_request capability. Calls handler(code, cursor_pos,
  # detail_level) when the frontend asks what is at the cursor, to show it to
  # the user: detail_level is 0, or 1 for more details. It returns a list with
  # data, a MIME bundle, and optionally its metadata, both named lists, or
  # NULL. Otherwise as on_complete_request(): in the end, the kernel finds
  # nothing.
  on_inspect_request = function(handler) {
    on_inspect_request(handler)
  }
)

# The kernel's xeus-r version, from its kernel info, or NA outside a
# kernel. It is read once: it does not change during a session.
xeusr_version <- function() {
  if (is.null(the$xeusr_version)) {
    the$xeusr_version <- if (is_xeusr()) {
      fromJSON(kernel_info_request())$implementation_version
    } else {
      NA_character_
    }
  }
  the$xeusr_version
}

api_env_name <- "tools:xeus-r"

# Attaches tools:xeus-r, unless it already is. It also holds the runtime
# environment as .xr.runtime, which the native REPL reads the values to
# print from (repl.R), and which tests and debugging can look into.
api_attach <- function() {
  if (api_env_name %in% search()) {
    return(invisible(FALSE))
  }

  runtime <- environment(api_attach)
  env <- attach(NULL, pos = length(search()), name = api_env_name)

  for (name in names(api)) {
    assign(paste0(".xr.api.", name), api[[name]], envir = env)
  }
  assign(".xr.runtime", runtime, envir = env)

  invisible(TRUE)
}
