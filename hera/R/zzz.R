#' @importFrom rlang caller_env
NULL

.onLoad <- function(libname, pkgname) {
  makeActiveBinding("CommManager", comm_manager_binding, topenv())
}

#' Is this a running xeusr jupyter kernel
#'
#' @return TRUE if the current session is running in a xeusr kernel
#'
#' @examples
#' is_xeusr()
#'
#' @export
is_xeusr <- function() {
  !is.null(xr_api_fn("version"))
}
