# The value of a top-level expression, as the data and metadata of its
# execute_result message. Values are represented by hera's mime_bundle()
# generic, on which packages register methods for their classes.
render_value <- function(obj) {
  bundle <- hera::mime_bundle(obj)

  structure(
    list(
      data = json_object(bundle$data),
      metadata = json_object(bundle$metadata)
    ),
    class = "execution_result"
  )
}
