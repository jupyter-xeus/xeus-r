# Graphics capture and publication inherited from IRkernel.

handle_graphics <- function(plot) {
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

  if (!plot_builds_upon(the$last_plot, plot)) {
    send_plot(the$last_plot)
  }

  the$last_plot <- plot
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

plot_builds_upon <- function(prev, current) {
  if (is.null(prev)) {
    return(TRUE)
  }

  lprev <- length(prev[[1]])
  lcurrent <- length(current[[1]])

  lcurrent >= lprev && identical(current[[1]][1:lprev], prev[[1]][1:lprev])
}
