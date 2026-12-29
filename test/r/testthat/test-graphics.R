record_plot <- function(expr) {
  grDevices::pdf(file = NULL)
  device <- grDevices::dev.cur()
  withr::defer(grDevices::dev.off(device))
  grDevices::dev.control(displaylist = "enable")

  expr
  grDevices::recordPlot()
}

png_size <- function(bytes) {
  as_int <- function(b) sum(as.integer(b) * 256^(3:0))
  c(width = as_int(bytes[17:20]), height = as_int(bytes[21:24]))
}

plot_opts <- function(...) {
  utils::modifyList(plot_options(), list(...))
}

test_that("PNG plots follow the size and resolution options", {
  plot <- record_plot(plot(1:3))
  bytes <- plot_render(
    plot,
    "image/png",
    plot_opts(width = 4, height = 3, res = 50)
  )

  expect_type(bytes, "raw")
  expect_identical(bytes[2:4], charToRaw("PNG"))
  expect_equal(png_size(bytes), c(width = 200, height = 150))
})

test_that("plots render as JPEG, SVG and PDF", {
  plot <- record_plot(plot(1:3))

  jpeg <- plot_render(plot, "image/jpeg")
  skip_if(is.null(jpeg), "No JPEG device")
  expect_identical(jpeg[1:2], as.raw(c(0xff, 0xd8)))

  svg <- plot_render(plot, "image/svg+xml")
  skip_if(is.null(svg), "No SVG device")
  expect_type(svg, "character")
  expect_match(svg, "<svg", fixed = TRUE)

  pdf <- plot_render(plot, "application/pdf")
  expect_identical(rawToChar(pdf[1:5]), "%PDF-")
})

test_that("text/plain describes the plot by its title", {
  expect_identical(
    plot_render(record_plot(plot(1:3)), "text/plain"),
    "plot without title"
  )
  expect_identical(
    plot_render(record_plot(plot(1:3, main = "Hi")), "text/plain"),
    sprintf("Plot with title %s", dQuote("Hi"))
  )
})

test_that("text/plain is a string for every kind of title (#403)", {
  title <- function(main) {
    plot_render(record_plot(plot(1:3, main = main)), "text/plain")
  }
  with_title <- function(text) sprintf("Plot with title %s", dQuote(text))

  expect_identical(title(c("Line 1", "Line 2")), with_title("Line 1 Line 2"))
  expect_identical(
    title(list("Title", cex = 1.5, col = "red")),
    with_title("Title")
  )
  expect_identical(title(expression(alpha + beta)), with_title("alpha + beta"))
  expect_identical(title(quote(x^2)), with_title("x^2"))
  expect_identical(
    title(list(expression(alpha, "text"), cex = 2)),
    with_title("alpha text")
  )
  expect_identical(title(3), with_title("3"))

  for (empty in list(character(), "", NA, list())) {
    expect_identical(title(empty), "plot without title")
  }
})

test_that("a title() without a main title keeps the plot's", {
  plot <- record_plot({
    plot(1:3, main = "Main")
    title(sub = "Sub")
    title(main = "")
  })
  expect_identical(
    plot_render(plot, "text/plain"),
    sprintf("Plot with title %s", dQuote("Main"))
  )
})

test_that("any kind of title is one the PDF devices take (#403)", {
  titles <- list(
    c("Line 1", "Line 2"),
    list("Title", cex = 1.5),
    expression(alpha + beta),
    character()
  )
  for (main in titles) {
    plot <- record_plot(plot(1:3, main = main))
    pdf <- plot_render(plot, "application/pdf")
    expect_identical(rawToChar(pdf[1:5]), "%PDF-")

    # plot_render() uses the first PDF device available. pdf() and quartz()
    # warn about a title that isn't a string, and ignore it; cairo_pdf()
    # takes none.
    pdf <- expect_no_warning(
      plot_replay(plot, ".pdf", binary = TRUE, function(file) {
        grDevices::pdf(file, title = plot_title(plot) %||% "Untitled plot")
      })
    )
    expect_identical(rawToChar(pdf[1:5]), "%PDF-")
  }
})

test_that("rendering a plot keeps the current device", {
  plot <- record_plot(plot(1:3))

  # Closing a device makes the next one current: with two devices open and
  # the second one current, that would be the first one.
  grDevices::pdf(file = NULL)
  first <- grDevices::dev.cur()
  withr::defer(grDevices::dev.off(first))
  grDevices::pdf(file = NULL)
  device <- grDevices::dev.cur()
  withr::defer(grDevices::dev.off(device))

  plot_render(plot, "image/png")

  expect_identical(grDevices::dev.cur(), device)
})

test_that("a device that does not open leaves the format out", {
  plot <- record_plot(plot(1:3))

  grDevices::pdf(file = NULL)
  device <- grDevices::dev.cur()
  withr::defer(grDevices::dev.off(device))

  result <- expect_no_warning(
    plot_replay(plot, ".svg", FALSE, function(file) {
      warning("failed to load cairo DLL")
    })
  )

  expect_null(result)
  expect_identical(grDevices::dev.cur(), device)
})

test_that("unknown plot MIME types are an error", {
  expect_error(
    plot_render(record_plot(plot(1:3)), "image/gif"),
    "Unsupported plot MIME type"
  )
})

test_that("plots keep the options in effect when they were captured", {
  withr::local_options(jupyter.plot_width = 3)
  plot <- graphics_annotate(record_plot(plot(1:3)))
  withr::local_options(jupyter.plot_width = 9)

  expect_identical(attr(plot, "xeusr_plot_options")$width, 3)
})

test_that("repr.plot.* options are used, with a deprecation warning", {
  withr::local_options(
    jupyter.plot_width = NULL,
    repr.plot.width = 3,
    lifecycle_verbosity = "warning"
  )

  expect_snapshot(width <- plot_options()$width)
  expect_identical(width, 3)
})

test_that("the repr.plot.* options in use are named in one warning", {
  withr::local_options(
    jupyter.plot_width = NULL,
    jupyter.plot_height = NULL,
    jupyter.plot_res = NULL,
    repr.plot.width = 3,
    repr.plot.height = 4,
    repr.plot.res = 50,
    lifecycle_verbosity = "warning"
  )

  expect_snapshot(opts <- plot_options())
  expect_identical(
    opts[c("width", "height", "res")],
    list(
      width = 3,
      height = 4,
      res = 50
    )
  )
})

test_that("repr.plot.* options apply only to jupyter.plot_* defaults", {
  withr::local_options(
    jupyter.plot_width = 7,
    jupyter.plot_height = 4,
    repr.plot.width = 3,
    repr.plot.height = 9,
    lifecycle_verbosity = "quiet"
  )

  opts <- plot_options()

  expect_identical(opts$width, 3)
  expect_identical(opts$height, 4)
})

test_that("plots ignore repr.plot.* options that are unset", {
  withr::local_options(
    jupyter.plot_width = NULL,
    repr.plot.width = NULL,
    lifecycle_verbosity = "warning"
  )

  expect_no_warning(width <- plot_options()$width)
  expect_identical(width, 7)
})

test_that("plots ignore repr.plot.* options that have repr's defaults", {
  # repr sets all of them when it is loaded: nobody chose these values.
  repr_defaults <- plot_option_defaults
  names(repr_defaults) <- plot_option_repr_name(names(repr_defaults))
  withr::local_options(plot_option_defaults)
  withr::local_options(repr_defaults)
  withr::local_options(lifecycle_verbosity = "warning")

  expect_no_warning(opts <- plot_options())
  expect_identical(opts$width, 7)

  # Only the options that were set to something else are used, and named.
  withr::local_options(repr.plot.width = 3)
  cnd <- expect_warning(
    opts <- plot_options(),
    class = "lifecycle_warning_deprecated"
  )
  expect_match(conditionMessage(cnd), "`repr.plot.width` option was")
  expect_identical(opts$width, 3)
  expect_identical(opts$height, 7)
})

test_that("jupyter.plot_repr_options = TRUE uses repr.plot.* without a warning", {
  withr::local_options(
    jupyter.plot_width = NULL,
    jupyter.plot_height = 4,
    jupyter.plot_repr_options = TRUE,
    repr.plot.width = 3,
    repr.plot.height = 9,
    lifecycle_verbosity = "warning"
  )

  expect_no_warning(opts <- plot_options())
  expect_identical(opts$width, 3)
  # The kernel's own options still come first.
  expect_identical(opts$height, 4)
})

test_that("jupyter.plot_repr_options = FALSE ignores repr.plot.* options", {
  withr::local_options(
    jupyter.plot_width = NULL,
    jupyter.plot_repr_options = FALSE,
    repr.plot.width = 3,
    lifecycle_verbosity = "warning"
  )

  expect_no_warning(width <- plot_options()$width)
  expect_identical(width, 7)
  expect_identical(graphics_device_size()$width, 7)
})

test_that("a plot that cannot be rendered is an error naming the plot size", {
  withr::local_options(
    jupyter.plot_width = 2,
    jupyter.plot_height = 1,
    jupyter.plot_res = 100
  )

  grDevices::pdf(NULL)
  grDevices::dev.control(displaylist = "enable")
  plot(1:3, main = "small")
  plot <- grDevices::recordPlot()
  grDevices::dev.off()

  cnd <- expect_error(
    plot_bundle(plot),
    class = "xeusr_plot_render_error"
  )

  expect_match(conditionMessage(cnd), "Unable to render the plot as image/png")
  expect_match(conditionMessage(cnd), "2 x 1 in at 100 ppi", fixed = TRUE)
  expect_s3_class(cnd$parent, "error")
})

test_that("the recording device has the size of the options", {
  withr::local_options(
    jupyter.plot_width = 14,
    jupyter.plot_height = 4,
    jupyter.plot_pointsize = 10
  )
  expect_identical(
    graphics_device_size(),
    list(width = 14, height = 4, pointsize = 10)
  )

  # Not a size: the default.
  withr::local_options(jupyter.plot_width = "wide", jupyter.plot_height = NA)
  expect_identical(
    graphics_device_size(),
    list(width = 7, height = 7, pointsize = 10)
  )

  # Too small for R's margins.
  withr::local_options(
    jupyter.plot_width = 2,
    jupyter.plot_height = 1,
    jupyter.plot_pointsize = 12
  )
  expect_identical(
    graphics_device_size(),
    list(width = 7, height = 7, pointsize = 12)
  )
})

test_that("the recording device uses repr.plot.* options without a warning", {
  withr::local_options(
    jupyter.plot_width = NULL,
    repr.plot.width = 5,
    lifecycle_verbosity = "warning"
  )

  expect_no_warning(size <- graphics_device_size())
  expect_identical(size$width, 5)
})

test_that("only the kernel's own devices are taken for null devices", {
  graphics_null_device(list(width = 7, height = 7, pointsize = 12))
  device <- grDevices::dev.cur()
  withr::defer(grDevices::dev.off(device))
  expect_true(graphics_is_null_device(device))
  expect_false(graphics_is_user_device())

  file <- withr::local_tempfile(fileext = ".pdf")
  grDevices::pdf(file)
  file_device <- grDevices::dev.cur()
  withr::defer(grDevices::dev.off(file_device))
  expect_false(graphics_is_null_device(file_device))
  expect_true(graphics_is_user_device())
})

test_that("a device that does not tell its file is the code's", {
  skip_if_not_installed("ragg")

  ragg::agg_png(withr::local_tempfile(fileext = ".png"))
  device <- grDevices::dev.cur()
  withr::defer(grDevices::dev.off(device))

  expect_false(graphics_is_null_device(device))
  expect_true(graphics_is_user_device())
})
