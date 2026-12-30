# In WebAssembly, R can't install packages: they come from the environment
# that the JupyterLite site was built with, or from the site's conda channels
# with %mamba, which jupyterlite-xeus handles before the kernel gets the code.
# R's errors say nothing about it, so the kernel does, above the error (#301).
#
# This is a handler of uncaught errors, registered in WebAssembly only
# (runtime_init()): the condition doesn't change, and code that handles the
# error, such as requireNamespace(), shows no hint.
missing_package_handler <- function(cnd) {
  if (!inherits(cnd, "packageNotFoundError")) {
    return(invisible(NULL))
  }

  hint <- missing_package_hint(cnd$package)
  if (!is.null(hint)) {
    display_data(list("text/plain" = paste(hint, collapse = "\n")))
  }
  invisible(NULL)
}

# The lines of the hint, or NULL when it would not help: `package` can't be the
# name of a package, or it is installed, and library(lib.loc = ) looked for it
# elsewhere.
missing_package_hint <- function(package) {
  if (
    !is.character(package) ||
      length(package) != 1L ||
      !grepl("^[[:alpha:]][[:alnum:].]*$", package) ||
      nzchar(system.file(package = package))
  ) {
    return(NULL)
  }

  # The name that conda channels give to most R packages.
  conda <- paste0("r-", tolower(package))
  c(
    sprintf(
      "The R package %s is not in this JupyterLite environment.",
      package
    ),
    "If emscripten-forge or conda-forge has it, install it for this session with:",
    "",
    paste("    %mamba install", conda),
    "",
    sprintf(
      "To always have it, add %s to the site's environment.yml, and rebuild the site.",
      conda
    )
  )
}
