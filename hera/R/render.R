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
