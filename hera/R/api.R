# hera calls the xeus-r kernel through the R functions the kernel attaches
# to the search path as tools:xeus-r, named .xr.api.<name>(). The kernel's
# native routines are private to it.

xr_api_env_name <- "tools:xeus-r"

xr_api_fn <- function(name) {
  if (!xr_api_env_name %in% search()) {
    return(NULL)
  }

  fn <- get0(
    paste0(".xr.api.", name),
    envir = as.environment(xr_api_env_name),
    inherits = FALSE
  )

  if (is.function(fn)) fn else NULL
}

# The kernel API function `name`, or an error naming the caller when hera
# does not run in a xeus-r kernel.
xr_api <- function(name, call = caller_env()) {
  fn <- xr_api_fn(name)

  if (is.null(fn)) {
    cli::cli_abort(
      "Must be called in a xeus-r kernel.",
      class = "hera_kernel_unavailable",
      call = call
    )
  }

  fn
}

# The text a value is shown as: as the kernel shows it, or what print()
# writes outside a kernel.
xr_text_plain <- function(x) {
  text_plain <- xr_api_fn("text_plain")

  if (is.null(text_plain)) {
    return(paste(utils::capture.output(print(x)), collapse = "\n"))
  }

  text_plain(x)
}

namedlist <- function() {
  `names<-`(list(), character())
}
