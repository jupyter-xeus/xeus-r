# hera, the R package of the kernel's extension points, is optional: the
# kernel works without it. When it is installed, the kernel attaches it at
# startup, so that notebooks can call its functions, such as display(), and
# packages that list it in Suggests register their mime_bundle() methods.

# Attaches hera if it is installed. A hera that fails to load leaves the
# kernel usable: the error is reported as a warning.
hera_attach <- function() {
  if (!nzchar(system.file(package = "hera"))) {
    return(invisible(FALSE))
  }

  tryCatch(
    {
      suppressPackageStartupMessages(
        library("hera", character.only = TRUE, quietly = TRUE)
      )
      invisible(TRUE)
    },
    error = function(e) {
      warning(
        "The hera package is installed but could not be attached: ",
        conditionMessage(e),
        call. = FALSE
      )
      invisible(FALSE)
    }
  )
}

# hera's namespace, if it is loaded. It can be loaded or unloaded at any
# time, so this is checked for each value.
hera_namespace <- function() {
  if (isNamespaceLoaded("hera")) asNamespace("hera") else NULL
}

# Whether hera has a mime_bundle() method for one of the classes x is
# dispatched on, other than its default method. Methods are registered on
# hera's generic by packages, or defined where it dispatches.
hera_has_mime_bundle <- function(x, ns = hera_namespace()) {
  if (is.null(ns) || !exists("mime_bundle", envir = ns, inherits = FALSE)) {
    return(FALSE)
  }

  for (class in .class2(x)) {
    method <- utils::getS3method(
      "mime_bundle",
      class,
      optional = TRUE,
      envir = ns
    )
    if (!is.null(method)) {
      return(TRUE)
    }
  }

  FALSE
}

# Classes that hera, or a package built on it, shows richer than text.
hera_rich_classes <- c("shiny.tag", "shiny.tag.list", "htmlwidget")

# Without hera, values of these classes are shown as text. The first time
# in a session, a one-line message says that hera shows them richer (cli
# writes it to stdout in an interactive session). It is
# not shown when hera is installed but not loaded, which is the user's
# choice.
hera_hint <- function(x) {
  if (
    isTRUE(the$hera_hinted) ||
      !inherits(x, hera_rich_classes) ||
      nzchar(system.file(package = "hera"))
  ) {
    return(invisible(FALSE))
  }

  the$hera_hinted <- TRUE
  cli::cli_inform(c(
    "\U0001f4a1 Install {.pkg hera} to show HTML: {.url https://github.com/tadascience/hera}."
  ))
  invisible(TRUE)
}
