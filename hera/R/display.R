#' Display an R object
#'
#' Publish a Jupyter display message with representations of an R object.
#'
#' @param obj An R object to display.
#' @param ... Named metadata entries for the display message.
#' @param mimetypes Character vector of MIME types to request from repr.
#'   Defaults to the `jupyter.display_mimetypes` option.
#' @param error_handler Function called when a representation fails. By
#'   default the error stops the display. If the handler returns, the
#'   failed representation is omitted.
#'
#' @return The result of the display callback, invisibly.
#' @export
display <- function(
  obj,
  ...,
  mimetypes = getOption("jupyter.display_mimetypes"),
  error_handler = stop
) {
  metadata <- list(...)
  if (!length(metadata)) {
    metadata <- NULL
  }

  bundle <- prepare_mime_bundle(obj, mimetypes, metadata, error_handler)
  publish <- getOption("jupyter.base_display_func")
  invisible(publish(bundle$data, bundle$metadata))
}
