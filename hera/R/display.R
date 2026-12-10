#' Display an R object
#'
#' Publish a Jupyter display message with the object's representations, as
#' [mime_bundle()] produces them.
#'
#' @param obj An R object to display.
#' @param ... Named metadata entries for the display message.
#' @param mimetypes Character vector of MIME types to request from
#'   [mime_bundle()]. Types the object cannot be represented as are left out.
#'
#' @return The result of the display callback, invisibly.
#' @export
display <- function(obj, ..., mimetypes = mime_types(obj)) {
  bundle <- mime_bundle(obj, mimetypes = mimetypes)

  metadata <- list(...)
  if (length(metadata)) {
    bundle$metadata <- utils::modifyList(as.list(bundle$metadata), metadata)
  }

  publish <- getOption("jupyter.base_display_func")
  invisible(publish(bundle$data, bundle$metadata))
}
