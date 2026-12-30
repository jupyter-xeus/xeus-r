# Kernel startup: the R side of what the kernel sets up in a session.
#
# The kernel sources src/r/*.R into its runtime environment, then calls
# runtime_init() once. Definitions in these files have no side effects;
# everything that changes the session is done here.

# Mutable state of the runtime: the current cell, error presentation and
# the native REPL's delivery state.
the <- new.env(parent = emptyenv())

print_vignette <- function(x, ...) {
  file <- x$PDF
  if (nzchar(file) == 0) {
    warning(
      gettextf("vignette %s has no PDF/HTML", sQuote(x$Topic)),
      call. = FALSE,
      domain = NA
    )
    return(invisible(x))
  }

  ext <- tolower(tools::file_ext(file))
  if (ext == "pdf") {
    warning("can't display pdf vignette yet")
    return(invisible(x))
  }

  if (ext == "html") {
    html <- readLines(file.path(x$Dir, "doc", file))

    display_data(
      data = list(
        "text/html" = paste(html, collapse = "\n")
      ),
      metadata = list(
        "text/html" = list(isolated = TRUE)
      )
    )
  }

  invisible(x)
}

runtime_init <- function() {
  the$cell <- NULL
  the$present_errors <- FALSE
  the$error_presentation <- NULL
  the$repl <- NULL

  ns_utils <- asNamespace("utils")
  get("unlockBinding", envir = baseenv())("print.vignette", ns_utils)

  assign("print.vignette", print_vignette, ns_utils)
  get("lockBinding", envir = baseenv())("print.vignette", ns_utils)

  the$comm_manager <- CommManagerClass$new()
  conditions_init()
  browser_prompt_init()
  code_requests_init()
  error_data_init()
  frontend_init()

  init_options()
  view_install()
  history_install()
  api_attach()

  if (R.version$platform == "wasm32-unknown-emscripten") {
    on_uncaught_error(missing_package_handler)

    ###################################################
    # download.file
    ###################################################
    utils_ns <- asNamespace("utils")
    utils_pkg <- as.environment("package:utils")
    for (env in list(utils_ns, utils_pkg)) {
      get("unlockBinding", envir = baseenv())("download.file", env)
      assign("download.file", xeus_download_file, envir = env)
      get("lockBinding", envir = baseenv())("download.file", env)
    }

    ###################################################
    # url
    ###################################################
    base_ns <- asNamespace("base")
    base_pkg <- as.environment("package:base")
    for (env in list(base_ns, base_pkg)) {
      get("unlockBinding", envir = baseenv())("url", env)
      assign("url", xeus_url, envir = env)
      get("lockBinding", envir = baseenv())("url", env)
    }

    ###################################################
    # file
    ###################################################
    base_ns <- asNamespace("base")
    base_pkg <- as.environment("package:base")
    for (env in list(base_ns, base_pkg)) {
      get("unlockBinding", envir = baseenv())("file", env)
      assign("file", xeus_file, envir = env)
      get("lockBinding", envir = baseenv())("file", env)
    }
  }
}

# file.show() calls the pager option when it is a function. R's pager writes
# outside the notebook, so the files are written to the cell's output
# instead (#251). A pager function set before the kernel starts, by a
# startup profile for example, is kept.
init_pager <- function() {
  if (!is.function(getOption("pager"))) {
    options(pager = capture_pager)
  }
}

init_options <- function() {
  options(
    device = get_null_device(),
    cli.num_colors = 256L,
    jupyter.plot_mimetypes = c('text/plain', 'image/png'),
    jupyter.plot_scale = 2,

    jupyter.base_display_func = display_data,
    jupyter.clear_output_func = clear_output
  )

  # Plot options keep the values set before the kernel starts, by a startup
  # profile for example.
  unset <- vapply(
    names(plot_option_defaults),
    function(name) is.null(getOption(name)),
    logical(1)
  )
  options(plot_option_defaults[unset])

  # cli writes hyperlinks when it detects a terminal that supports them,
  # from environment variables that the kernel inherits from the terminal
  # that started Jupyter. Notebooks show their escape sequences as text, in
  # rlang's error headers for example. A value set before the kernel starts
  # is kept.
  if (is.null(getOption("cli.hyperlink"))) {
    options(cli.hyperlink = FALSE)
  }

  init_pager()
  init_browse()

  repos <- getOption('repos')
  if (identical(repos, c(CRAN = '@CRAN@'))) {
    repos[['CRAN']] <- 'https://cran.r-project.org'
    options(repos = repos)
  }

  # Complete installed package names in library() and require().
  # Base R's completer supports it, but leaves it off by default.
  utils::rc.settings(ipck = TRUE)
}

is_xeusr <- function() {
  embedding <- getLoadedDLLs()[["(embedding)"]]
  !is.null(embedding) &&
    "xeusr_kernel_info_request" %in%
      names(getDLLRegisteredRoutines(embedding)$.Call)
}

kernel_call <- function(fn, ..., error_call = caller_env()) {
  call <- rlang::call2(".Call", fn, ..., PACKAGE = "(embedding)")

  if (!is_xeusr()) {
    cli::cli_abort(
      c(
        "The {.val {fn}} routine must be called inside a xeusr kernel.",
        i = "Full internal call to the xeusr routine:",
        " " = "{deparse(call)}"
      ),
      call = error_call
    )
  }
  eval.parent(call)
}

get_null_device <- function() {
  os <- get_os()

  ok_device <- switch(os, win = png, osx = pdf, unix = png, wasm = png)

  # R opens it when it needs a device: in a cell that shows its plots, one
  # whose plots the cell shows (graphics.R).
  null_device <- function(filename, ...) {
    if (!missing(filename)) {
      return(ok_device(filename, ...))
    }
    if (graphics_active()) {
      return(graphics_open())
    }
    graphics_null_device(graphics_device_size())
  }
  null_device
}
