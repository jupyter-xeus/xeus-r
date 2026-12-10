#' Comm manager
#'
#' The kernel's comm manager, which opens comms and registers comm targets.
#' `NULL` outside a xeus-r kernel.
#'
#' The kernel creates the comm and message objects; hera documents their
#' interface.
#'
#' @section Comm manager:
#' - `$register_comm_target(target_name, callback)`: calls
#'   `callback(comm, message)` when the frontend opens a comm for
#'   `target_name`.
#' - `$unregister_comm_target(target_name)`.
#' - `$new_comm(target_name, description = "")`: a new comm, to open with
#'   `$open()`.
#' - `$get_comm_info(target_name = NULL)`: the open comms, for one target or
#'   all of them.
#'
#' @section Comms:
#' - `$id`, `$target_name`.
#' - `$open(data = NULL, metadata = NULL, buffers = list())`,
#'   `$send(data = NULL, metadata = NULL, buffers = list())`,
#'   `$close(data = NULL, metadata = NULL, buffers = list())`: `data` and
#'   `metadata` are sent as JSON, `buffers` is a list of raw vectors.
#' - `$on_message(handler)`, `$on_close(handler)`: `handler(message)` is
#'   called with each message received, and when the frontend closes the
#'   comm.
#'
#' @section Messages:
#' `$content`, `$header`, `$parent_header`, `$metadata`, `$buffers`.
#'
#' @usage CommManager
#' @name CommManager
#' @export CommManager
NULL

comm_manager_binding <- function() {
  comm_manager <- xr_api_fn("comm_manager")

  if (is.null(comm_manager)) {
    return(NULL)
  }

  comm_manager()
}
