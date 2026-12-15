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

text_plain.default <- function(x) {
  old <- options(pager = capture_pager)
  on.exit(options(old))

  paste(utils::capture.output(print(x)), collapse = "\n")
}

# htmlwidgets are represented by the jupyter.htmlwidgets package, which
# registers a mime_bundle() method for them with hera. Without it, the text
# says what is missing: printing a widget would open a viewer, and its
# internals mean nothing to the user. hera's display() gets this text through
# the text_plain capability, so the rule is only here.
text_plain.htmlwidget <- function(x) {
  "HTML widget requires the jupyter.htmlwidgets package."
}

# Printing a help object opens a pager, or a browser for HTML help, so its
# text is rendered from the Rd file directly. Rd2txt emits nroff overstrike
# ("_\bX" underline, "X\bX" bold), which Jupyter does not interpret: it is
# removed.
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
