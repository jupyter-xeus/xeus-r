# The kernel's API for R code, used by the hera package.
#
# The functions are attached to the search path as tools:xeus-r, as
# RStudio's tools:rstudio, and named .xr.api.<name>(). They are the only
# contract between the kernel and hera: native routines and the rest of
# the runtime are private to the kernel, and can change freely.
#
# The API version is bumped only by breaking changes. Capabilities name
# what a kernel provides: hera checks the one a function needs before
# using it.
#
# Updating a display needs display ids, which neither display function
# takes yet: the API has no update_display capability until they do.

api_version <- 1L

api_capabilities <- c(
  "display",
  "clear_output",
  "text_plain",
  "comm",
  "cell_options"
)

api <- list(
  version = function() {
    list(version = api_version, capabilities = api_capabilities)
  },

  display_data = function(data = NULL, metadata = NULL) {
    display_data(data, metadata)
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
  }
)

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
