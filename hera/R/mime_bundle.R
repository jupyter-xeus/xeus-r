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

#' bundle an object
#'
#' Representations of an object as Jupyter MIME types. Methods for a class
#' return the representations they can produce among `mimetypes`, and leave
#' out the others. The default method produces `text/plain`, the text that
#' `print()` writes.
#'
#' @param x an object
#' @param mimetypes mime types
#' @param ... Additional arguments for methods.
#'
#' @return A list with `data`, the representations named by MIME type, and
#'   `metadata`.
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

  data <- namedlist()

  if ("text/plain" %in% mimetypes) {
    data[["text/plain"]] <- text_plain(x)
  }

  list(data = data, metadata = NULL)
}

#' @export
mime_bundle.shiny.tag <- function(x, mimetypes = mime_types(x), ...) {
  mime_bundle_html_tags(x, mimetypes)
}

#' @export
mime_bundle.shiny.tag.list <- function(x, mimetypes = mime_types(x), ...) {
  mime_bundle_html_tags(x, mimetypes)
}

# htmltools tags: text/plain is their HTML source, as print() shows it, and
# text/html a standalone page with their HTML dependencies inlined, shown
# isolated in an iframe.
mime_bundle_html_tags <- function(x, mimetypes) {
  data <- namedlist()
  metadata <- namedlist()

  if ("text/plain" %in% mimetypes) {
    data[["text/plain"]] <- text_plain(x)
  }

  if ("text/html" %in% mimetypes) {
    data[["text/html"]] <- html_page(x)
    metadata[["text/html"]] <- list(isolated = TRUE)
  }

  list(data = data, metadata = metadata)
}

html_page <- function(x) {
  rendered <- htmltools::renderTags(x)
  dependencies <- vapply(
    rendered$dependencies,
    html_dependency_tags,
    character(1)
  )

  paste(
    "<!doctype html>",
    "<html>",
    "<head>",
    '<meta charset="utf-8">',
    paste(dependencies, collapse = "\n"),
    as.character(rendered$head),
    "</head>",
    "<body>",
    as.character(rendered$html),
    "</body>",
    "</html>",
    sep = "\n"
  )
}

# Script and stylesheet tags for an HTML dependency. Files are inlined as
# data URIs, since the notebook cannot reach the R library; dependencies
# served from a URL keep it.
html_dependency_tags <- function(dependency) {
  source <- function(file) {
    if (!is.null(dependency$src$file)) {
      path <- file.path(dependency$src$file, file)
      list(path = path)
    } else if (!is.null(dependency$src$href)) {
      list(url = paste(dependency$src$href, file, sep = "/"))
    } else {
      NULL
    }
  }

  uri <- function(file, mime) {
    src <- source(file)
    if (is.null(src)) {
      return(NULL)
    }
    if (!is.null(src$url)) {
      return(src$url)
    }
    bytes <- readBin(src$path, raw(), file.info(src$path)$size)
    paste0("data:", mime, ";base64,", jsonlite::base64_enc(bytes))
  }

  # Script and stylesheet entries are file names, or lists with the file
  # name in `src` or `href` and other attributes, such as `type`.
  entry_file <- function(entry, field) {
    if (is.list(entry)) entry[[field]] else entry
  }

  entry_attributes <- function(entry, field) {
    if (!is.list(entry)) {
      return("")
    }
    attributes <- entry[setdiff(names(entry), field)]
    paste0(
      sprintf(' %s="%s"', names(attributes), unlist(attributes)),
      collapse = ""
    )
  }

  scripts <- vapply(
    as.list(dependency$script),
    function(entry) {
      src <- uri(entry_file(entry, "src"), "application/javascript")
      if (is.null(src)) {
        return("")
      }
      sprintf(
        '<script src="%s"%s></script>',
        src,
        entry_attributes(entry, "src")
      )
    },
    character(1)
  )

  stylesheets <- vapply(
    as.list(dependency$stylesheet),
    function(entry) {
      href <- uri(entry_file(entry, "href"), "text/css")
      if (is.null(href)) {
        return("")
      }
      sprintf(
        '<link href="%s" rel="stylesheet"%s />',
        href,
        entry_attributes(entry, "href")
      )
    },
    character(1)
  )

  paste(c(scripts, stylesheets), collapse = "\n")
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

    # Text help pages mark bold and underline with nroff overstrike ("X\bX",
    # "_\bX"), which terminal pagers display as formatting. Notebooks do not,
    # so it is removed.
    writeLines(gsub(".\b", "", readLines(files[[i]], warn = FALSE)))
  }

  if (isTRUE(delete.file)) {
    unlink(files)
  }

  invisible()
}
