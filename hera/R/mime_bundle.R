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

# R help objects. Their text/plain is plain text from tools::Rd2txt (see
# text_plain.help_files_with_topic()); advertising text/html as well lets the
# frontend pick the HTML rendering.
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

  prepare_mime_bundle(x, mimetypes = mimetypes, ..., console_text = TRUE)
}

prepare_mime_bundle <- function(
  obj,
  mimetypes = getOption("jupyter.display_mimetypes"),
  metadata = NULL,
  error_handler = stop,
  console_text = FALSE
) {
  if (!length(mimetypes)) {
    cli::cli_abort("No MIME types specified.")
  }

  represent <- function(mime) {
    if (console_text && identical(mime, "text/plain")) {
      return(text_plain(obj))
    }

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

# text/plain is what print() writes, as in R's console (#75), so that the
# notebook, Jupyter console and R agree: data frames, matrices and any class
# with a print() method are shown as print() shows them, not as repr formats
# them.
#
# Some print() methods hand their text to file.show(), for example the
# listings of data() and vignette(). file.show() calls the pager option when
# it is a function: the local pager writes the files out, so they are
# captured with the rest of the output.
text_plain <- function(x) {
  UseMethod("text_plain")
}

#' @export
text_plain.default <- function(x) {
  old <- options(pager = capture_pager)
  on.exit(options(old))

  paste(utils::capture.output(print(x)), collapse = "\n")
}

# Printing a help object opens a pager, or a browser for HTML help, so its
# text is rendered from the Rd file directly. Rd2txt emits nroff overstrike
# ("_\bX" underline, "X\bX" bold), which Jupyter does not interpret: it is
# removed.
#' @export
text_plain.help_files_with_topic <- function(x) {
  paths <- as.character(x)

  if (!length(paths)) {
    return(NextMethod())
  }

  get_help_file <- get(".getHelpFile", envir = asNamespace("utils"))
  rd <- get_help_file(paths[[1L]])
  text <- utils::capture.output(
    tools::Rd2txt(rd, out = "", options = list(underline_titles = FALSE))
  )

  paste(gsub(".\b", "", text), collapse = "\n")
}

capture_pager <- function(files, header, title, delete.file) {
  for (i in seq_along(files)) {
    if (length(header) >= i && nzchar(header[[i]])) {
      cat(header[[i]], "\n", sep = "")
    }

    writeLines(readLines(files[[i]], warn = FALSE))
  }

  if (isTRUE(delete.file)) {
    unlink(files)
  }

  invisible()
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
