# The value of a top-level expression, as the data and metadata of its
# message: execute_result for the last value of a cell, display_data for
# earlier ones (select_delivery() in src/xr_render.cpp).
#
# Packages give their classes rich representations with methods for hera's
# mime_bundle() generic. A value of such a class is represented by hera when
# it is loaded. Other values are shown as text, what print() writes, with or
# without hera: a missing or outdated hera does not change how ordinary
# values are shown.
render_value <- function(obj) {
  # Values are rendered between R's prompts: R would show a deferred warning
  # later, after other output or in the next cell. Print it at once.
  if (identical(as.integer(getOption("warn")), 0L)) {
    rlang::local_options(warn = 1L)
  }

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

# Publishes what render_value() returned, as a display_data message.
display_rendered <- function(data, metadata) {
  invisible(kernel_call("xeusr_display_data", data, metadata, "{}"))
}

text_bundle <- function(obj) {
  list(data = list("text/plain" = text_plain(obj)), metadata = NULL)
}
