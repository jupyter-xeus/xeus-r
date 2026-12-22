# R's history of commands. R leaves it to its console, and the kernel has
# none: savehistory() and history() were errors, and timestamp() recorded
# nothing. The kernel replaces these functions in utils, with the cells that
# xeus stores for Jupyter's history requests: silent cells and those run with
# store_history = false aren't among them, nor is the cell that is running.
#
# Lines that R code adds, with timestamp() and loadhistory(), are kept here,
# and are not in Jupyter's history, which only has cells.

history_install <- function() {
  the$history_added <- list()

  utils_replace("savehistory", xeus_savehistory)
  utils_replace("loadhistory", xeus_loadhistory)
  utils_replace("timestamp", xeus_timestamp)
}

# The arguments are those of utils::savehistory(). utils::history() calls it.
xeus_savehistory <- function(file = ".Rhistory") {
  con <- file(file, "wb")
  on.exit(close(con))
  writeLines(enc2utf8(history_lines()), con, useBytes = TRUE)
  invisible(NULL)
}

xeus_loadhistory <- function(file = ".Rhistory") {
  history_add(readLines(file, warn = FALSE, encoding = "UTF-8"))
}

xeus_timestamp <- function(
  stamp = date(),
  prefix = "##------ ",
  suffix = " ------##",
  quiet = FALSE
) {
  stamp <- paste0(prefix, stamp, suffix)
  history_add(stamp)
  if (!quiet) {
    cat(stamp, sep = "\n")
  }
  invisible(stamp)
}

# Adds lines after the cells stored so far.
history_add <- function(lines) {
  the$history_added[[length(the$history_added) + 1L]] <- list(
    after = length(history_cells()),
    lines = lines
  )
  invisible(NULL)
}

# The cells and the lines added between them, one string per line.
history_lines <- function() {
  cells <- strsplit(history_cells(), "\n", fixed = TRUE)
  added <- the$history_added

  position <- c(
    seq_along(cells),
    vapply(added, function(x) x$after + 0.5, numeric(1))
  )
  lines <- c(cells, lapply(added, function(x) x$lines))

  as.character(unlist(lines[order(position)]))
}

# The code of the cells in Jupyter's history, oldest first.
history_cells <- function() {
  as.character(fromJSON(kernel_call("xeusr_history")))
}
