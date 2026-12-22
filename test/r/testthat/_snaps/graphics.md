# repr.plot.* options are used, with a deprecation warning

    Code
      width <- plot_options()$width
    Condition
      Warning:
      The `repr.plot.width` option was deprecated in xeus-r 1.0.0.
      i Please use `jupyter.plot_width` instead.
      i Set it with `options()` or `hera::cell_options()`.

# the repr.plot.* options in use are named in one warning

    Code
      opts <- plot_options()
    Condition
      Warning:
      The `repr.plot.width`, `repr.plot.height` and `repr.plot.res` options were deprecated in xeus-r 1.0.0.
      i Please use `jupyter.plot_width`, `jupyter.plot_height` and `jupyter.plot_res` instead.
      i Set them with `options()` or `hera::cell_options()`.

