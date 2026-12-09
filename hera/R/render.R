result_delivery <- function(obj, visible, final, silent) {
  if (silent || !visible) {
    return("invisible")
  }

  if (!final || !isTRUE(getOption("jupyter.rich_display"))) {
    return("native_print")
  }

  if (inherits(obj, "ggplot")) {
    return("native_print")
  }

  "mime_bundle"
}

render_value <- function(obj) {
  bundle <- mime_bundle(obj)

  structure(
    list(
      data = toJSON(bundle$data, auto_unbox = TRUE),
      metadata = toJSON(bundle$metadata, auto_unbox = TRUE)
    ),
    class = "execution_result"
  )
}
