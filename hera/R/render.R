render_value <- function(obj) {
  bundle <- mime_bundle(obj)

  structure(
    list(
      data = json_object(bundle$data),
      metadata = json_object(bundle$metadata)
    ),
    class = "execution_result"
  )
}
