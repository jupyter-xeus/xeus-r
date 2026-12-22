# Displays of user expressions are not published (user_expressions.R).
display_data <- function(data = NULL, metadata = NULL) {
  if (user_expression_active()) {
    return(invisible(NULL))
  }

  invisible(kernel_call(
    "xeusr_display_data",
    json_object(data),
    json_object(metadata)
  ))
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
