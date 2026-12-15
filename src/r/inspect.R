# Inspection (inspect_request) finds nothing until it is redesigned:
# https://github.com/jupyter-xeus/xeus-r/issues/289
inspect <- function(code, cursor_pos) {
  list(found = FALSE, data = NULL, metadata = NULL)
}
