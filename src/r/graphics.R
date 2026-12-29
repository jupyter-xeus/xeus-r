# Graphics capture and publication, first inherited from IRkernel.

# Plots are sized and styled by the jupyter.plot_* options, next to
# jupyter.plot_mimetypes and jupyter.plot_scale. Width and height are in
# inches, res in pixels per inch, quality applies to JPEG. The kernel sets these
# defaults at startup when they are unset.
plot_option_defaults <- list(
  jupyter.plot_width = 7,
  jupyter.plot_height = 7,
  jupyter.plot_pointsize = 12,
  jupyter.plot_bg = "white",
  jupyter.plot_antialias = "gray",
  jupyter.plot_res = 120,
  jupyter.plot_quality = 90,
  jupyter.plot_family = "sans"
)

# The plot options in effect now, without their jupyter.plot_ prefix.
#
# Warns about the repr.plot.* options that are used (plot_option()), all in
# one warning, unless jupyter.plot_repr_options is TRUE.
plot_options <- function() {
  names <- names(plot_option_defaults)
  deprecated <- Filter(plot_option_is_repr, names)

  if (length(deprecated) && !isTRUE(getOption("jupyter.plot_repr_options"))) {
    # Plots are often rendered as the cell ends, after R has printed its
    # deferred warnings: print this one at once, in the cell's output.
    rlang::local_options(warn = 1)
    deprecate_options(plot_option_repr_name(deprecated), deprecated)
  }

  opts <- lapply(names, plot_option)
  names(opts) <- sub("^jupyter[.]plot_", "", names)
  opts
}

# The value of plot option `name`, for example jupyter.plot_width.
#
# Notebooks written for IRkernel, and for earlier versions of xeus-r, set
# repr's repr.plot.* options instead. Their value is used as long as the
# jupyter.plot_* option keeps its default value.
#
# The jupyter.plot_repr_options option says what to do with them: TRUE uses them
# without a warning, FALSE ignores them. Unset, they are used with a warning.
plot_option <- function(name) {
  if (plot_option_is_repr(name)) {
    getOption(plot_option_repr_name(name))
  } else {
    getOption(name, plot_option_defaults[[name]])
  }
}

# TRUE if plot option `name` takes its value from repr's option.
#
# repr sets its options to its defaults when it is loaded, by skimr for example:
# they are the kernel's too, so an option that has its default is ignored.
plot_option_is_repr <- function(name) {
  if (isFALSE(getOption("jupyter.plot_repr_options"))) {
    return(FALSE)
  }

  default <- plot_option_defaults[[name]]
  repr <- getOption(plot_option_repr_name(name), default)

  !identical(repr, default) && identical(getOption(name, default), default)
}

# Warns that the options `old` are deprecated in favour of `new`, as
# lifecycle::deprecate_warn() does, following the lifecycle_verbosity
# option: lifecycle attributes deprecations to an R package, and the
# runtime is none.
deprecate_options <- function(old, new) {
  enumerate <- function(x) {
    x <- sprintf("`%s`", x)
    last <- length(x)
    if (last == 1L) {
      return(x)
    }
    paste(paste(x[-last], collapse = ", "), "and", x[[last]])
  }

  message <- c(
    sprintf(
      "The %s %s deprecated in xeus-r 1.0.0.",
      enumerate(old),
      if (length(old) == 1L) "option was" else "options were"
    ),
    i = sprintf("Please use %s instead.", enumerate(new)),
    i = sprintf(
      "Set %s with `options()` or `hera::cell_options()`.",
      if (length(old) == 1L) "it" else "them"
    )
  )
  class <- c("lifecycle_warning_deprecated", "deprecatedWarning")

  switch(
    getOption("lifecycle_verbosity", "default"),
    quiet = NULL,
    warning = rlang::warn(message, class = class),
    error = rlang::abort(message, class = "defunctError"),
    rlang::warn(
      message,
      class = class,
      .frequency = "regularly",
      .frequency_id = paste(c("xeusr", old), collapse = "_")
    )
  )

  invisible(NULL)
}

# repr's name for plot option `name`: repr.plot.width for jupyter.plot_width.
plot_option_repr_name <- function(name) {
  sub("^jupyter[.]plot_", "repr.plot.", name)
}

# Records the plot options in effect when a plot is captured, so that it is
# rendered as they were when it was drawn.
graphics_annotate <- function(plot) {
  attr(plot, "xeusr_plot_options") <- plot_options()
  plot
}

# The data and metadata that display_data() takes to show `plot`.
plot_bundle <- function(plot) {
  opts <- attr(plot, "xeusr_plot_options")
  if (is.null(opts)) {
    opts <- plot_options()
  }
  ppi <- opts$res / getOption("jupyter.plot_scale", 2)

  data <- namedlist()
  metadata <- namedlist()

  for (mime in getOption("jupyter.plot_mimetypes")) {
    rendered <- tryCatch(
      plot_render(plot, mime, opts),
      error = function(cnd) plot_render_error(cnd, mime, opts)
    )

    # A format this R cannot produce, for lack of a graphics device, is
    # left out.
    if (is.null(rendered)) {
      next
    }

    data[[mime]] <- rendered

    if (!identical(mime, "text/plain")) {
      metadata[[mime]] <- list(
        width = opts$width * ppi,
        height = opts$height * ppi
      )
    }

    # Isolating SVGs (putting them in an iframe) avoids strange
    # interactions with CSS on the page.
    if (identical(mime, "image/svg+xml")) {
      metadata[[mime]]$isolated <- TRUE
    }
  }
  list(data = data, metadata = metadata)
}

# Renders a recorded plot as `mime`: a string for text formats, a raw vector
# for binary ones, which display_data() encodes in base64. NULL when no
# graphics device of this R can produce the format.
plot_render <- function(plot, mime, opts = plot_options()) {
  switch(
    mime,
    "text/plain" = plot_text(plot),
    "image/png" = if (plot_device_available("png")) {
      plot_replay(plot, ".png", binary = TRUE, function(file) {
        grDevices::png(
          file,
          width = opts$width,
          height = opts$height,
          units = "in",
          pointsize = opts$pointsize,
          bg = opts$bg,
          res = opts$res,
          antialias = opts$antialias
        )
      })
    },
    "image/jpeg" = if (plot_device_available("jpeg")) {
      plot_replay(plot, ".jpg", binary = TRUE, function(file) {
        grDevices::jpeg(
          file,
          width = opts$width,
          height = opts$height,
          units = "in",
          pointsize = opts$pointsize,
          quality = opts$quality,
          bg = opts$bg,
          res = opts$res,
          antialias = opts$antialias
        )
      })
    },
    "image/svg+xml" = if (capabilities("cairo")) {
      plot_replay(plot, ".svg", binary = FALSE, function(file) {
        grDevices::svg(
          file,
          width = opts$width,
          height = opts$height,
          pointsize = opts$pointsize,
          family = opts$family,
          bg = opts$bg,
          antialias = opts$antialias
        )
      })
    },
    "application/pdf" = plot_replay(
      plot,
      ".pdf",
      binary = TRUE,
      function(file) plot_pdf_device(file, opts, plot_title(plot))
    ),
    cli::cli_abort("Unsupported plot MIME type: {.val {mime}}.")
  )
}

# Signals that the plot could not be rendered as `mime`, with R's error
# and the plot options in effect. Too small a plot for its margins is the
# usual cause: R then reports "figure margins too large" or "invalid
# graphics state".
plot_render_error <- function(cnd, mime, opts) {
  message <- paste0(
    "Unable to render the plot as ",
    mime,
    ": ",
    conditionMessage(cnd),
    "\n",
    "The plot is ",
    opts$width,
    " x ",
    opts$height,
    " in at ",
    opts$res,
    " ppi, with font size ",
    opts$pointsize,
    ". A plot too small for its margins cannot be drawn: ",
    "see the jupyter.plot_width, jupyter.plot_height, jupyter.plot_res ",
    "and jupyter.plot_pointsize options."
  )

  stop(errorCondition(
    message,
    class = "xeusr_plot_render_error",
    call = NULL,
    parent = cnd
  ))
}

plot_pdf_device <- function(file, opts, title) {
  if (is.null(title)) {
    title <- "Untitled plot"
  }

  if (capabilities("aqua")) {
    grDevices::quartz(
      title = title,
      width = opts$width,
      height = opts$height,
      pointsize = opts$pointsize,
      family = opts$family,
      # quartz() takes TRUE or FALSE, the other devices a method name.
      antialias = !identical(opts$antialias, "none"),
      type = "pdf",
      file = file,
      bg = opts$bg
    )
  } else if (capabilities("cairo")) {
    grDevices::cairo_pdf(
      file,
      width = opts$width,
      height = opts$height,
      pointsize = opts$pointsize,
      family = opts$family,
      bg = opts$bg,
      antialias = opts$antialias
    )
  } else {
    grDevices::pdf(
      file,
      width = opts$width,
      height = opts$height,
      family = opts$family,
      title = title,
      bg = opts$bg,
      pointsize = opts$pointsize
    )
  }
}

# capabilities() reports a bitmap device as available when any backend
# provides it. Asking about X11 itself warns on macOS without XQuartz.
plot_device_available <- function(device) {
  isTRUE(capabilities(device))
}

# Replays `plot` on the device that `open_device` opens on a temporary file,
# and returns the file's content, or NULL when the device does not open. The
# device that was current before is current again afterwards, so that
# rendering does not move graphics capture off the cell's device.
plot_replay <- function(plot, ext, binary, open_device) {
  file <- tempfile(fileext = ext)
  on.exit(unlink(file), add = TRUE)

  previous <- grDevices::dev.cur()
  devices <- grDevices::dev.list()

  # A device can fail to open with only a warning, for example svg() when
  # R reports cairo but cannot load it: the format is then unavailable.
  # Warnings from a device that opens are kept.
  warnings <- list()
  withCallingHandlers(
    open_device(file),
    warning = function(w) {
      warnings[[length(warnings) + 1L]] <<- w
      invokeRestart("muffleWarning")
    }
  )
  device <- grDevices::dev.cur()

  if (device == 1L || device %in% devices) {
    return(NULL)
  }

  for (w in warnings) {
    warning(w)
  }
  on.exit(
    {
      if (device %in% grDevices::dev.list()) {
        grDevices::dev.off(device)
      }
      if (previous %in% grDevices::dev.list()) {
        grDevices::dev.set(previous)
      }
    },
    add = TRUE,
    after = FALSE
  )

  grDevices::replayPlot(plot)
  grDevices::dev.off(device)

  size <- file.info(file)$size
  if (binary) {
    readBin(file, raw(), size)
  } else {
    readChar(file, size, useBytes = TRUE)
  }
}

plot_text <- function(plot) {
  title <- plot_title(plot)

  if (is.null(title)) {
    "plot without title"
  } else {
    sprintf("Plot with title %s", dQuote(title))
  }
}

# The main title of a base graphics plot, from the last title() call in its
# display list that has one, as a string, or NULL.
plot_title <- function(plot) {
  for (entry in rev(plot[[1L]])) {
    args <- entry[[2L]]

    if (isTRUE(args[[1L]]$name == "C_title")) {
      title <- plot_title_text(args[[2L]])
      if (!is.null(title)) {
        return(title)
      }
    }
  }

  NULL
}

# The text of a title as title() takes it: a vector with an element for each
# line, a call or an expression for mathematical notation, shown as its code,
# or a list with one of these first, then graphical parameters. NULL when
# there is nothing to show.
plot_title_text <- function(title) {
  if (is.list(title)) {
    title <- if (length(title)) title[[1L]]
  }
  lines <- if (is.expression(title)) {
    as.list(title)
  } else if (is.language(title)) {
    list(title)
  } else {
    as.list(as.character(title))
  }
  lines <- vapply(
    lines,
    function(line) {
      if (is.language(line)) deparse1(line) else as.character(line)
    },
    character(1)
  )
  lines <- lines[!is.na(lines) & nzchar(lines)]

  if (length(lines)) {
    paste(lines, collapse = " ")
  }
}

# The devices whose plots the cell shows are in cell$graphics_devices, by
# device number: the one the cell starts with, and those R opens when it
# needs a device, as dev.new() does, or plot() after dev.off(). Each has an
# id, as R gives the number of a closed device to the next one, and a
# snapshot, the display list of its last capture.
#
# The kernel closes these devices with the cell. Those that the code opens
# itself, as pdf("plots.pdf"), are the code's to close: when a cell ends on
# one, the next cell continues on it, and has a device of its own once the
# code closes it and draws.
graphics_begin <- function() {
  the$cell$graphics_devices <- list()
  the$cell$graphics_pending <- NULL
  the$cell$graphics_finished <- list()

  if (!isTRUE(the$graphics_continue) || !graphics_is_user_device()) {
    graphics_open()
  }

  graphics_register_hooks()
  invisible(NULL)
}

# TRUE while a cell that shows its plots is running.
graphics_active <- function() {
  !is.null(the$cell$graphics_devices)
}

# Opens a device whose plots the cell shows, closed with the cell.
graphics_open <- function() {
  # The plot on the current device comes before those of the new one.
  graphics_capture()
  graphics_open_device()
}

graphics_open_device <- function() {
  size <- graphics_device_size()
  graphics_null_device(size)
  device <- grDevices::dev.cur()
  grDevices::dev.control(displaylist = "enable")

  cell <- the$cell
  cell$graphics_devices[[as.character(device)]] <- list(
    id = new.env(parent = emptyenv()),
    size = size,
    snapshot = NULL
  )

  cell_defer(function() {
    if (graphics_is_null_device(device)) {
      grDevices::dev.off(device)
    }
  })

  invisible(device)
}

# The size of the device that plots are recorded on, as R measures text and
# lays out legends when it draws, not when the plot is rendered: the
# jupyter.plot_* options in effect. An option that is not a size takes its
# default, so that a cell can still run, and set it right.
graphics_device_size <- function() {
  size <- lapply(
    c(width = "width", height = "height", pointsize = "pointsize"),
    function(name) {
      name <- paste0("jupyter.plot_", name)
      value <- plot_option(name)
      valid <- is.numeric(value) &&
        length(value) == 1L &&
        is.finite(value) &&
        value > 0
      if (valid) value else plot_option_defaults[[name]]
    }
  )

  # Drawing on a device too small for R's margins is an error. A plot can be
  # drawn on a larger one, and rendering it says which options to change
  # (plot_render_error()).
  line <- 0.2 * size$pointsize / 12
  if (size$width <= 6.2 * line || size$height <= 9.2 * line) {
    size <- list(width = 7, height = 7, pointsize = 12)
  }

  size
}

graphics_null_device <- function(size) {
  grDevices::pdf(
    file = NULL,
    width = size$width,
    height = size$height,
    pointsize = size$pointsize
  )
}

# Replaces the cell's device `number`, on which nothing was drawn, if the
# options now ask for another size, as when a cell sets them and then draws.
graphics_resize <- function(cell, number) {
  size <- cell$graphics_devices[[number]]$size

  if (!identical(size, graphics_device_size())) {
    cell$graphics_devices[[number]] <- NULL
    grDevices::dev.off(as.integer(number))
    graphics_open_device()
  }

  invisible(NULL)
}

# TRUE if `device` is open and is one that graphics_null_device() opens. The
# code may have closed the cell's device, and opened one of its own that has
# the same number and that must outlive the cell, as png("plot.png"). Not all
# devices tell which file they write: ragg's and svglite's do not.
graphics_is_null_device <- function(device) {
  device %in%
    grDevices::dev.list() &&
    identical(as.character(.Devices[[device]]), "pdf") &&
    is.null(attr(.Devices[[device]], "filepath"))
}

# TRUE if the current device is one that the code opened.
graphics_is_user_device <- function() {
  device <- grDevices::dev.cur()
  device != 1L && !graphics_is_null_device(device)
}

graphics_capture <- function() {
  cell <- the$cell

  number <- as.character(grDevices::dev.cur())
  device <- cell$graphics_devices[[number]]

  if (is.null(device) || !graphics_is_null_device(as.integer(number))) {
    return(invisible(NULL))
  }

  plot <- grDevices::recordPlot()
  snapshot <- plot[[1L]]

  if (is.null(device$snapshot) && length(snapshot) == 0L) {
    graphics_resize(cell, number)
    return(invisible(NULL))
  }

  if (!graphics_snapshot_changed(device$snapshot, snapshot)) {
    return(invisible(NULL))
  }

  cell$graphics_devices[[number]]$snapshot <- snapshot
  graphics_hold(cell, graphics_annotate(plot), device$id)

  invisible(NULL)
}

# Holds the cell's latest plot until it is complete: a later capture
# that extends it (more drawing on the same page of the same device, which
# `id` identifies) replaces it, any other capture finishes it first.
graphics_hold <- function(cell, plot, id = NULL) {
  pending <- cell$graphics_pending

  if (
    !is.null(pending) &&
      !(identical(cell$graphics_pending_id, id) &&
        graphics_snapshot_extends(pending[[1L]], plot[[1L]]))
  ) {
    graphics_finish(cell, pending)
  }

  cell$graphics_pending <- plot
  cell$graphics_pending_id <- id

  invisible(NULL)
}

# A cell shows its plots together when it ends, after what it writes: text
# written after a plot can't be placed after it, as the plot may still
# change (#390). A finished plot is rendered at once, with the options in
# effect and its errors where they happen, and kept until then.
graphics_finish <- function(cell, plot) {
  cell$graphics_finished[[length(cell$graphics_finished) + 1L]] <-
    plot_bundle(plot)

  invisible(NULL)
}

# Before the cell's output is cleared: what was drawn so far goes with it.
# With `wait`, it is cleared when the next output comes, and is shown until
# then, as the last frame of an animation.
graphics_clear <- function(wait = FALSE) {
  if (!graphics_active()) {
    return(invisible(NULL))
  }

  if (wait) {
    return(graphics_flush())
  }

  graphics_capture()
  the$cell$graphics_pending <- NULL
  the$cell$graphics_finished <- list()

  invisible(NULL)
}

graphics_end <- function() {
  # Before the cell's devices are closed, which makes another one current.
  the$graphics_continue <- graphics_is_user_device()

  graphics_flush()
}

# Shows the plots drawn so far.
graphics_flush <- function() {
  cell <- the$cell

  # Finished plots are shown even when the last one can't be rendered.
  on.exit({
    for (plot in cell$graphics_finished) {
      display_data(plot$data, plot$metadata)
    }
    cell$graphics_finished <- list()
  })

  graphics_capture()

  pending <- cell$graphics_pending

  if (!is.null(pending)) {
    cell$graphics_pending <- NULL
    graphics_finish(cell, pending)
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
