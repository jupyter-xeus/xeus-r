#' Display data
#'
#' @param data data to display
#' @param metadata potential metadata
#'
#' @examples
#' \dontrun{
#'   display_data(list("text/plain" = "hello"))
#' }
#'
#' @export
display_data <- function(data = NULL, metadata = NULL) {
  invisible(xr_api("display_data")(data, metadata))
}

#' Clear output
#'
#' @param wait Should this wait
#'
#' @examples
#' \dontrun{
#'   clear_output()
#' }
#'
#' @return NULL invisibly
#' @export
clear_output <- function(wait = FALSE) {
  invisible(xr_api("clear_output")(isTRUE(wait)))
}

#' Set options for the current notebook cell
#'
#' The options are restored when the cell ends.
#'
#' @param ... options to set locally to the notebook cell, as for
#'   [options()].
#'
#' @return The previous values of the options, invisibly.
#'
#' @examples
#' \dontrun{
#'   cell_options(jupyter.plot_bg = "gray")
#' }
#'
#' @export
cell_options <- function(...) {
  invisible(xr_api("cell_options")(...))
}
