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
# warning.
hera_attach <- function() {
  version <- hera_installed_version()
  if (is.null(version)) {
    return(invisible(FALSE))
  }

  if (hera_is_outdated(version)) {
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
