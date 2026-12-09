# Graphics capture and publication inherited from IRkernel.

# Records the repr plot options in effect when a plot is captured, for
# send_plot().
graphics_annotate <- function(plot) {
  attr(plot, ".irkernel_width") <- getOption(
    'repr.plot.width',
    repr::repr_option_defaults$repr.plot.width
  )
  attr(plot, ".irkernel_height") <- getOption(
    'repr.plot.height',
    repr::repr_option_defaults$repr.plot.height
  )
  attr(plot, ".irkernel_res") <- getOption(
    'repr.plot.res',
    repr::repr_option_defaults$repr.plot.res
  )
  attr(plot, ".irkernel_ppi") <- attr(plot, ".irkernel_res") /
    getOption('jupyter.plot_scale', 2)

  plot
}

send_plot <- function(plot) {
  w <- attr(plot, '.irkernel_width')
  h <- attr(plot, '.irkernel_height')
  res <- attr(plot, ".irkernel_res")
  ppi <- attr(plot, ".irkernel_ppi")

  data <- namedlist()
  metadata <- namedlist()

  for (mime in getOption('jupyter.plot_mimetypes')) {
    data[[mime]] <- repr::mime2repr[[mime]](
      plot,
      width = w,
      height = h,
      res = res
    )

    if (!identical(mime, 'text/plain')) {
      metadata[[mime]] <- list(
        width = w * ppi,
        height = h * ppi
      )
    }

    # Isolating SVGs (putting them in an iframe) avoids strange
    # interactions with CSS on the page.
    if (identical(mime, 'image/svg+xml')) {
      metadata[[mime]]$isolated <- TRUE
    }
  }
  display_data(data, metadata)
}

graphics_begin <- function() {
  grDevices::pdf(file = NULL)
  device <- grDevices::dev.cur()

  the$cell$graphics_device <- device
  the$cell$graphics_snapshot <- NULL
  the$cell$graphics_pending <- NULL

  cell_defer(function() {
    if (device %in% grDevices::dev.list()) {
      grDevices::dev.off(device)
    }
  })

  grDevices::dev.control(displaylist = "enable")

  graphics_register_hooks()
  invisible(device)
}

graphics_capture <- function() {
  cell <- the$cell

  if (is.null(cell) || is.null(cell$graphics_device)) {
    return(invisible(NULL))
  }

  if (grDevices::dev.cur() != cell$graphics_device) {
    return(invisible(NULL))
  }

  plot <- grDevices::recordPlot()
  snapshot <- plot[[1L]]

  if (!graphics_snapshot_changed(cell$graphics_snapshot, snapshot)) {
    return(invisible(NULL))
  }

  cell$graphics_snapshot <- snapshot
  graphics_hold(cell, graphics_annotate(plot))

  invisible(NULL)
}

# Holds the cell's latest plot until it is complete: a later capture
# that extends it (more drawing on the same page) replaces it, any
# other capture publishes it first.
graphics_hold <- function(cell, plot) {
  pending <- cell$graphics_pending

  if (
    !is.null(pending) &&
      !graphics_snapshot_extends(pending[[1L]], plot[[1L]])
  ) {
    send_plot(pending)
  }

  cell$graphics_pending <- plot

  invisible(NULL)
}

graphics_end <- function() {
  cell <- the$cell

  graphics_capture()

  pending <- cell$graphics_pending

  if (!is.null(pending)) {
    cell$graphics_pending <- NULL
    send_plot(pending)
  }

  invisible(NULL)
}

graphics_register_hooks <- function() {
  hook <- function(...) {
    graphics_capture()
  }

  for (event in c("before.plot.new", "before.grid.newpage", "persp")) {
    local({
      event <- event

      setHook(event, hook, action = "append")

      cell_defer(function() {
        hooks <- getHook(event)
        keep <- !vapply(hooks, identical, logical(1), hook)

        setHook(event, NULL, action = "replace")

        for (existing in hooks[keep]) {
          setHook(event, existing, action = "append")
        }
      })
    })
  }

  invisible(NULL)
}

# Graphics operations that do not themselves produce visible output.
graphics_non_visual_calls <- c(
  "C_clip",
  "C_layout",
  "C_par",
  "C_plot_window",
  "C_strHeight",
  "C_strWidth",
  "palette",
  "palette2"
)

graphics_has_visual_change <- function(snapshot) {
  any(vapply(
    snapshot,
    function(entry) {
      operation <- entry[[2L]][[1L]]

      if (!is.null(names(operation)) && "name" %in% names(operation)) {
        return(!operation$name %in% graphics_non_visual_calls)
      }

      is.call(operation) &&
        !identical(operation[[1L]], quote(requireNamespace))
    },
    logical(1)
  ))
}

graphics_snapshot_changed <- function(previous, current) {
  previous <- as.list(previous)
  current <- as.list(current)

  if (identical(previous, current)) {
    return(FALSE)
  }

  n <- length(previous)

  if (n > 0L && graphics_snapshot_extends(previous, current)) {
    current <- current[-seq_len(n)]
  }

  graphics_has_visual_change(current)
}

# TRUE if display list `current` starts with display list `previous`.
graphics_snapshot_extends <- function(previous, current) {
  previous <- as.list(previous)
  current <- as.list(current)
  n <- length(previous)

  length(current) >= n && identical(current[seq_len(n)], previous)
}
