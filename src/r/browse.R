# R code opens pages with two options, which can be functions: browser, which
# browseURL() uses, and viewer, which IDEs set and packages such as htmltools
# and gt call. Without them, a web browser opens on the machine that runs the
# kernel, which may not be the user's (#413, #415).
#
# The kernel's functions show web addresses as links, which open in the user's
# browser, and say where files are. Packages can set functions that do more.

# Functions set before the kernel starts, by a startup profile for example, are
# kept. Otherwise browser is a command, which R sets itself.
init_browse <- function() {
  if (is.null(getOption("viewer"))) {
    options(viewer = browse_viewer)
  }
  if (!is.function(getOption("browser"))) {
    options(browser = browse_browser)
  }
}

browse_browser <- function(url) {
  if (browse_is_web(url)) {
    return(browse_link(url))
  }

  writeLines(c(
    "This file is on the machine that runs the kernel, and wasn't opened:",
    url
  ))
  invisible()
}

# RStudio's viewer has a height argument, which htmlwidgets gives.
#
# This often runs while a value is printed: what it writes is then the value's
# text.
browse_viewer <- function(url, height = NULL, ...) {
  if (browse_is_web(url)) {
    return(browse_link(url))
  }

  type <- browse_image_type(url)
  if (!is.null(type)) {
    return(browse_image(url, type))
  }

  writeLines(c(
    "This object shows as a web page, in a viewer that notebooks don't have.",
    "With the jupyter.display package, gt tables and HTML show as cell values.",
    paste("The page is on the machine that runs the kernel:", url)
  ))
  invisible()
}

# The MIME type of an image file that frontends can show, or NULL. magick gives
# its images to the viewer as files.
browse_image_type <- function(path) {
  type <- switch(
    tolower(tools::file_ext(path)),
    png = "image/png",
    jpg = ,
    jpeg = "image/jpeg",
    gif = "image/gif",
    webp = "image/webp",
    bmp = "image/bmp",
    svg = "image/svg+xml"
  )
  if (file.exists(path)) type
}

browse_image <- function(path, type) {
  image <- readBin(path, "raw", file.size(path))
  metadata <- NULL

  # Text, isolated as the SVGs of plots are (plot_bundle()).
  if (type == "image/svg+xml") {
    image <- rawToChar(image)
    Encoding(image) <- "UTF-8"
    metadata <- list("image/svg+xml" = list(isolated = TRUE))
  }

  data <- list(basename(path), image)
  names(data) <- c("text/plain", type)
  display_data(data = data, metadata = metadata)
  invisible()
}

browse_is_web <- function(url) {
  grepl("^https?://", url, ignore.case = TRUE)
}

# R's help server and Shiny apps listen on the kernel's machine only.
browse_is_local <- function(url) {
  grepl(
    "^https?://(localhost|127[.][0-9.]+|\\[::1\\])([:/?#]|$)",
    url,
    ignore.case = TRUE
  )
}

browse_link <- function(url) {
  text <- url
  href <- browse_escape(url)
  html <- sprintf(
    '<a href="%s" target="_blank" rel="noopener noreferrer">%s</a>',
    href,
    href
  )

  if (browse_is_local(url)) {
    note <- "This address only works on the machine that runs the kernel."
    text <- paste0(text, "\n", note)
    html <- paste0(html, "<br>", note)
  }

  display_data(data = list("text/plain" = text, "text/html" = html))
  invisible()
}

browse_escape <- function(x) {
  x <- gsub("&", "&amp;", x, fixed = TRUE)
  x <- gsub("<", "&lt;", x, fixed = TRUE)
  x <- gsub(">", "&gt;", x, fixed = TRUE)
  gsub('"', "&quot;", x, fixed = TRUE)
}
