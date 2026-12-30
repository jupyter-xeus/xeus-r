# Displays of user expressions are not published (user_expressions.R).
display_data <- function(data = NULL, metadata = NULL) {
  publish_display("xeusr_display_data", data, metadata)
}

# The output is shown under `id`, for update_display_data().
display_data_with_id <- function(id, data = NULL, metadata = NULL) {
  publish_display("xeusr_display_data", data, metadata, display_id(id))
}

# Replaces the outputs shown under `id`, in any cell. Frontends ignore an id
# that they don't know.
update_display_data <- function(id, data = NULL, metadata = NULL) {
  publish_display("xeusr_update_display_data", data, metadata, display_id(id))
}

publish_display <- function(routine, data, metadata, transient = NULL) {
  if (user_expression_active()) {
    return(invisible(NULL))
  }

  invisible(kernel_call(
    routine,
    json_object(data),
    json_object(metadata),
    json_object(transient)
  ))
}

# The protocol's transient data, which notebooks don't save.
display_id <- function(id) {
  if (!is.character(id) || length(id) != 1L || is.na(id) || !nzchar(id)) {
    cli::cli_abort("{.arg id} must be a single, non-empty string.")
  }
  list(display_id = id)
}

parent_header <- function() {
  fromJSON(kernel_call("xeusr_parent_header"))
}

# The kernel's JSON of the previous header is given back as it is.
with_parent_header <- function(header, code) {
  previous <- kernel_call("xeusr_exchange_parent_header", json_object(header))
  on.exit(kernel_call("xeusr_exchange_parent_header", previous))
  force(code)
}

kernel_info_request <- function() {
  kernel_call("xeusr_kernel_info_request")
}


clear_output <- function(wait = FALSE) {
  if (user_expression_active()) {
    return(invisible(NULL))
  }

  graphics_clear(isTRUE(wait))
  invisible(kernel_call("xeusr_clear_output", isTRUE(wait)))
}

is_complete_request <- function(code) {
  kernel_call("xeusr_is_complete_request", code)
}
