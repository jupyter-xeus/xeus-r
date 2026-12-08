cell_begin <- function(execution_count, silent = FALSE) {
  if (!is.null(the$cell)) {
    cli::cli_abort("A notebook cell is already active.")
  }

  cell <- new.env(parent = emptyenv())

  cell$execution_count <- execution_count
  cell$silent <- silent
  cell$cleanup <- list()
  cell$error_condition <- NULL

  the$cell <- cell

  invisible(NULL)
}

cell_defer <- function(fn) {
  cell <- the$cell

  if (is.null(cell)) {
    cli::cli_abort("No notebook cell is active.")
  }

  stopifnot(is.function(fn))

  cell$cleanup[[length(cell$cleanup) + 1L]] <- fn

  invisible(NULL)
}

cell_end <- function() {
  cell <- the$cell

  if (is.null(cell)) {
    return(invisible(NULL))
  }

  the$cell <- NULL

  errors <- list()

  for (fn in rev(cell$cleanup)) {
    tryCatch(
      fn(),
      error = function(e) {
        errors[[length(errors) + 1L]] <<- e
      }
    )
  }

  if (length(errors)) {
    stop(errors[[1L]])
  }

  invisible(NULL)
}

#' Options for current jupyter cell
#'
#' @param ... options to set locally to the notebook cell. Forwarded to [rlang::local_options()].
#'
#' @examples
#' \dontrun{
#'   cell_options(repr.plot.bg = "gray")
#' }
#'
#' @export
cell_options <- function(...) {
  if (is.null(the$cell)) {
    return(
      rlang::local_options(
        ...,
        .frame = the$frame_cell_execute
      )
    )
  }

  old <- options(...)

  cell_defer(function() {
    options(old)
  })

  invisible(old)
}

cell_start_execution <- function(execution_count, silent) {
  cell_begin(execution_count, silent)

  if (!silent) {
    graphics_begin()
  }

  invisible(NULL)
}

cell_finish_execution <- function() {
  on.exit(cell_end())

  if (!is.null(the$cell$graphics_device)) {
    graphics_end()
  }

  invisible(NULL)
}
