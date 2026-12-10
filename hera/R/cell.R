cell_begin <- function(execution_count, silent = FALSE) {
  if (!is.null(the$cell)) {
    cli::cli_abort("A notebook cell is already active.")
  }

  cell <- new.env(parent = emptyenv())

  cell$execution_count <- execution_count
  cell$silent <- silent
  cell$cleanup <- list()
  cell$condition <- NULL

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
#'   cell_options(jupyter.plot_bg = "gray")
#' }
#'
#' @export
cell_options <- function(...) {
  if (is.null(the$cell)) {
    cli::cli_abort("{.fn cell_options} must be called from a notebook cell.")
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

# Ends a cell that stopped with an error or an interrupt. Graphics
# produced before the error are still published, before the error
# itself, as R's console would have shown them.
cell_abort_execution <- function() {
  on.exit(cell_end())

  if (!is.null(the$cell$graphics_device)) {
    # The cell already failed: a failure to publish its graphics must
    # not replace that error.
    tryCatch(graphics_end(), error = function(e) NULL)
  }

  invisible(NULL)
}

# Ends a cell whose code completed. Returns NULL, or the error that
# prevented its last plot from being published, as c(name, message): the
# host reports it as the cell's error.
cell_finish_execution <- function() {
  on.exit(cell_end())

  if (is.null(the$cell$graphics_device)) {
    return(NULL)
  }

  tryCatch(
    {
      graphics_end()
      NULL
    },
    error = function(cnd) {
      c(conditions_format_name(cnd), conditions_format_message(cnd))
    }
  )
}
