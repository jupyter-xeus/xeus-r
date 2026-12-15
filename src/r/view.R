# utils::View() opens R's graphical data viewer on the machine that runs
# the kernel, which may not be the one that runs the notebook, and which
# usually has none: on macOS without XQuartz, in a headless session, in
# JupyterLite. The kernel replaces View() in utils with a wrapper that explains
# what to do when the viewer cannot open, instead of R's own error, for
# example "X11 is not available".

view_install <- function() {
  view <- get("View", envir = asNamespace("utils"))

  if (!identical(view, xeus_view)) {
    the$utils_view <- view
  }

  envs <- list(asNamespace("utils"))
  if ("package:utils" %in% search()) {
    envs <- c(envs, list(as.environment("package:utils")))
  }

  for (env in envs) {
    get("unlockBinding", envir = baseenv())("View", env)
    assign("View", xeus_view, envir = env)
    get("lockBinding", envir = baseenv())("View", env)
  }

  invisible(NULL)
}

xeus_view <- function(x, title) {
  if (missing(title)) {
    title <- paste("Data:", deparse(substitute(x))[1])
  }

  # Errors in x itself are the caller's, not the viewer's.
  force(x)

  # The error is signalled outside tryCatch(), whose frames would only
  # clutter the traceback.
  failure <- NULL
  value <- tryCatch(
    the$utils_view(x, title),
    error = function(cnd) {
      failure <<- cnd
      NULL
    }
  )

  if (!is.null(failure)) {
    cnd <- view_unavailable(failure)
    stop(cnd)
  }

  value
}

view_unavailable <- function(cnd) {
  errorCondition(
    paste0(
      "View() cannot open R's data viewer here: ",
      conditionMessage(cnd),
      "\n",
      "In a notebook, use print() or head() to show the data ",
      "in the cell's output."
    ),
    class = "xeusr_view_unavailable",
    call = NULL,
    parent = cnd
  )
}
