# utils::View() opens R's graphical data viewer in a window on the machine
# that runs the kernel, which may not be the one that runs the notebook,
# and which often cannot open it: on macOS without XQuartz, in a headless
# session, in JupyterLite. The kernel replaces View() in utils with a
# function that never opens the viewer, and says what to do instead.

view_install <- function() {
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

# The arguments are those of utils::View().
xeus_view <- function(x, title) {
  # Errors in x itself are the caller's, not the viewer's.
  force(x)

  cnd <- view_unavailable()
  stop(cnd)
}

view_unavailable <- function() {
  errorCondition(
    paste0(
      "View() is not available in a notebook: R's data viewer opens a ",
      "window on the machine that runs the kernel.\n",
      "Use print() or head() to show the data in the cell's output."
    ),
    class = "xeusr_view_unavailable",
    call = NULL
  )
}
