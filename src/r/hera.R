# hera, the R package of the kernel's extension points, is optional: the
# kernel works without it. When it is installed, the kernel attaches it at
# startup, so that notebooks can call its functions, such as display(), and
# packages that list it in Suggests register their mime_bundle() methods.

# The oldest hera the kernel uses: hera 1.0.0, released with xeus-r
# 1.0.0, which calls the kernel only through its API (.xr.api.*). Older
# packages named hera work only with the kernels they came with: the one
# bundled in xeus-r 0.11 (0.6.0.9010), and the companion package on CRAN
# (0.1.1). Development builds before 1.0.0 (0.7.0.9000) may lack
# mime_bundle(), and an older hera registers comm callbacks where the
# kernel can't find them, so the kernel ignores them.
hera_min_version <- "1.0.0"

# The version of the installed hera, or NULL when it is not installed.
hera_installed_version <- function() {
  if (!nzchar(system.file(package = "hera"))) {
    return(NULL)
  }
  utils::packageVersion("hera")
}

hera_is_outdated <- function(version) {
  !is.null(version) && version < hera_min_version
}

hera_outdated_message <- function(version) {
  version <- as.character(version)
  c(
    "!" = "{.pkg hera} {version} is too old for this kernel, which ignores it.",
    "i" = "Values are shown as text. Update hera to {hera_min_version} or later: {.code pak::pak(\"r-jupyter/hera\")}."
  )
}

# Attaches hera if it is installed and recent enough. A hera that is too
# old, or fails to load, leaves the kernel usable: it says so in a
# warning, and the first time a cell shows a value that hera would show
# richer (hera_hint()).
hera_attach <- function() {
  version <- hera_installed_version()
  if (is.null(version)) {
    return(invisible(FALSE))
  }

  if (hera_is_outdated(version)) {
    # The warning is shown with the first cell, and stands for the hint.
    the$hera_hinted <- TRUE
    cli::cli_warn(hera_outdated_message(version))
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

# hera's namespace, if it is loaded and recent enough. It can be loaded or
# unloaded at any time, so this is checked for each value. A hera too old
# for the kernel is ignored, even when loaded with library().
hera_namespace <- function() {
  if (!isNamespaceLoaded("hera")) {
    return(NULL)
  }
  ns <- asNamespace("hera")
  if (hera_is_outdated(package_version(getNamespaceVersion(ns)))) {
    return(NULL)
  }
  ns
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

# Classes that a package built on hera shows richer than text. Not htmltools
# tags: hera represents no class itself, and they are text until a package
# represents them (r-jupyter/hera#37).
hera_rich_classes <- "htmlwidget"

# Without hera, values of these classes are shown as text. The first time
# in a session, a message says that hera shows them richer, or that the
# installed hera is too old (cli writes it to stdout in an interactive
# session). It is not shown when a recent enough hera is installed but not
# loaded, which is the user's choice.
hera_hint <- function(x) {
  if (isTRUE(the$hera_hinted) || !inherits(x, hera_rich_classes)) {
    return(invisible(FALSE))
  }

  version <- hera_installed_version()
  if (!is.null(version) && !hera_is_outdated(version)) {
    return(invisible(FALSE))
  }

  the$hera_hinted <- TRUE
  if (is.null(version)) {
    cli::cli_inform(c(
      "\U0001f4a1 Install {.pkg hera} to show HTML: {.url https://github.com/r-jupyter/hera}."
    ))
  } else {
    cli::cli_inform(hera_outdated_message(version))
  }
  invisible(TRUE)
}
