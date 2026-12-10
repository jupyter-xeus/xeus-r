#' MIME types supported by an object
#'
#' @param x an object
#'
#' @examples
#' mime_types(letters)
#' mime_types(mtcars)
#'
#' @return a character vector of its supported mime types
#' @export
mime_types <- function(x) {
  UseMethod("mime_types")
}

#' @export
mime_types.default <- function(x) {
  "text/plain"
}

#' @export
mime_types.shiny.tag.list <- function(x) {
  c("text/plain", "text/html")
}

#' @export
mime_types.shiny.tag <- function(x) {
  c("text/plain", "text/html")
}

# R help objects. Without this, mime_types.default returns "text/plain", which
# repr::repr_text renders via tools::Rd2txt. Rd2txt emits nroff overstrike
# ("_\bX" underline, "X\bX" bold), and Jupyter's stdout stream does not
# interpret backspaces, so ?lm displays raw "_ l_ m" garbage. Advertising
# text/html lets the frontend pick the HTML rendering instead.
#' @export
mime_types.help_files_with_topic <- function(x) {
  c("text/plain", "text/html")
}

#' bundle an object
#'
#' @param x an object
#' @param mimetypes mime types
#' @param ... Additional arguments for MIME bundle preparation,
#'   such as `metadata` and `error_handler`.
#'
#' @examples
#' mime_bundle(letters)
#'
#' @export
mime_bundle <- function(x, mimetypes = mime_types(x), ...) {
  UseMethod("mime_bundle")
}

#' @export
mime_bundle.default <- function(x, mimetypes = mime_types(x), ...) {
  # done here instead of a method so that the
  # jupyter.htmlwidgets can register the method
  if (inherits(x, "htmlwidget")) {
    data <- list()
    metadata <- list()

    if ("text/plain" %in% mimetypes) {
      data[[
        "text/plain"
      ]] <- "HTML widget requires the jupyter.htmlwidgets package."
    }

    return(list(data = data, metadata = metadata))
  }

  prepare_mime_bundle(x, mimetypes = mimetypes, ...)
}

prepare_mime_bundle <- function(
  obj,
  mimetypes,
  metadata = NULL,
  error_handler = stop
) {
  if (!length(mimetypes)) {
    cli::cli_abort("No MIME types specified.")
  }

  represent <- function(mime) {
    repr_fn <- repr::mime2repr[[mime]]

    if (is.null(repr_fn)) {
      cli::cli_abort("Unsupported MIME type: {.val {mime}}.")
    }

    repr_fn(obj)
  }

  if (identical(error_handler, stop)) {
    data <- lapply(mimetypes, represent)
  } else {
    data <- lapply(mimetypes, function(mime) {
      tryCatch(
        withCallingHandlers(
          represent(mime),
          error = error_handler
        ),
        error = function(cnd) NULL
      )
    })
  }

  names(data) <- mimetypes
  data <- Filter(Negate(is.null), data)

  list(
    data = data,
    metadata = mime_bundle_metadata(data, metadata)
  )
}

mime_bundle_metadata <- function(data, metadata = NULL) {
  html <- data[["text/html"]]

  if (
    !is.null(html) &&
      isTRUE(grepl("<html.*>", html, ignore.case = TRUE))
  ) {
    metadata[["text/html"]]$isolated <- TRUE
  }

  metadata
}
