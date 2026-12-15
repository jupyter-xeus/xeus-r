# The value of a top-level expression, as the data and metadata of its
# execute_result message.
#
# Packages give their classes rich representations with methods for hera's
# mime_bundle() generic. A value of such a class is represented by hera when
# it is loaded. Other values are shown as text, what print() writes, with or
# without hera: a missing or outdated hera does not change how ordinary
# values are shown.
render_value <- function(obj) {
  ns <- hera_namespace()

  bundle <- if (hera_has_mime_bundle(obj, ns)) {
    ns$mime_bundle(obj)
  } else {
    text_bundle(obj)
  }

  structure(
    list(
      data = json_object(bundle$data),
      metadata = json_object(bundle$metadata)
    ),
    class = "execution_result"
  )
}

text_bundle <- function(obj) {
  hera_hint(obj)

  # htmlwidgets are represented by the jupyter.htmlwidgets package, which
  # registers a mime_bundle() method for them. Without it, this explains
  # what is missing, rather than printing the widget's internals.
  text <- if (inherits(obj, "htmlwidget")) {
    "HTML widget requires the jupyter.htmlwidgets package."
  } else {
    text_plain(obj)
  }

  list(data = list("text/plain" = text), metadata = NULL)
}
