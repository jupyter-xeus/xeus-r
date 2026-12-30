# The kernel has nothing to show for an inspect_request: packages answer it,
# with on_inspect_request() (code_requests.R).
inspect <- function(code, cursor_pos) {
  list(found = FALSE, data = NULL, metadata = NULL)
}
