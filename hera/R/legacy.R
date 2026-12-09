# Transitional legacy execution backend.
#
# legacy_execute() evaluates a cell with evaluate and reports its
# output through evaluate's output handlers. The kernel uses it on
# WebAssembly, and on other platforms when XEUS_R_NATIVE_REPL=0 selects
# it; native execution (R's own REPL) never reaches this file, and does
# not load evaluate. Everything here, including the state it keeps in
# `the` (last_error, last_plot, last_visible), is removed with the
# legacy backend once WebAssembly runs the native REPL (#248).

handle_message <- function(msg) {
  publish_stream("stderr", conditionMessage(msg))
}

handle_warning <- function(w) {
  call <- conditionCall(w)
  call <- if (is.null(call)) '' else sprintf(' in %s', deparse(call)[[1]])
  msg <- sprintf('Warning message%s:\n%s\n', call, dQuote(conditionMessage(w)))

  publish_stream("stderr", msg)
}

handle_error <- function(e) {
  if (inherits(e, "rlang_error") && isNamespaceLoaded("rlang")) {
    assign("last_error", e, triple_colon("rlang", "the"))

    the$last_error <- structure(
      list(ename = "ERROR", evalue = "", format(e, backtrace = TRUE)),
      class = "error_reply"
    )
  } else {
    sys_calls <- sys.calls()
    sys_calls <- head(tail(sys_calls, -16), -3)
    stack <- capture.output(traceback(sys_calls, max.lines = 1L))

    evalue <- paste(conditionMessage(e), collapse = "\n")
    trace_back <- c(
      cli::col_red("--- Error"),
      evalue,
      "",
      cli::col_red("--- Traceback (most recent call last)"),
      stack
    )
    the$last_error <- structure(
      list(ename = "ERROR", evalue = evalue, trace_back),
      class = "error_reply"
    )
  }
}

# Legacy graphics output handler: accumulates plots the way evaluate's
# graphics output handler reports them. The native REPL holds its plots
# in the cell instead (graphics_capture()).
handle_graphics <- function(plot) {
  plot <- graphics_annotate(plot)

  if (!plot_builds_upon(the$last_plot, plot)) {
    send_plot(the$last_plot)
  }

  the$last_plot <- plot
}

plot_builds_upon <- function(prev, current) {
  if (is.null(prev)) {
    return(TRUE)
  }

  lprev <- length(prev[[1]])
  lcurrent <- length(current[[1]])

  lcurrent >= lprev && identical(current[[1]][1:lprev], prev[[1]][1:lprev])
}

# Legacy autoprint state. R's own REPL maintains .Last.value itself.
set_last_value <- function(obj, visible) {
  the$last_visible <- visible

  get("unlockBinding", envir = baseenv())(".Last.value", .BaseNamespaceEnv)
  assign(".Last.value", obj, .BaseNamespaceEnv)
  get("lockBinding", envir = baseenv())(".Last.value", .BaseNamespaceEnv)
}

handle_value <- function(obj, visible) {
  set_last_value(obj, visible)

  if (visible && inherits(obj, "ggplot")) {
    print(obj)
    the$last_visible <- FALSE
  }
}


# Not exported: only called by the kernel (src/xr_legacy.cpp).
legacy_execute <- function(
  code,
  execution_counter,
  silent = FALSE,
  eval_env = rlang::global_env()
) {
  the$last_error <- NULL

  parsed <- tryCatch(
    parse(text = code, encoding = "UTF-8"),
    error = function(e) {
      msg <- paste(conditionMessage(e), collapse = "\n")
      the$last_error <- structure(
        list(ename = "PARSE ERROR", evalue = msg),
        class = "error_reply"
      )
    }
  )
  if (!is.null(the$last_error)) {
    return(the$last_error)
  }

  output_handler <- if (silent) {
    evaluate::new_output_handler(error = handle_error)
  } else {
    evaluate::new_output_handler(
      text = function(txt) publish_stream("stdout", txt),
      graphics = handle_graphics,
      message = handle_message,
      warning = handle_warning,
      error = handle_error,
      value = handle_value
    )
  }

  the$last_plot <- NULL
  the$last_visible <- FALSE

  filename <- glue("[{execution_counter}]")

  # A notebook cell scopes cell_options() and other cell resources to
  # this execution, as for the native REPL.
  cell_begin(execution_counter, silent)
  on.exit(cell_end(), add = TRUE)

  evaluate::evaluate(
    code,
    envir = eval_env,
    output_handler = output_handler,
    stop_on_error = 1L,
    filename = filename
  )

  # Graphics produced before an error are published before it.
  if (!silent && !is.null(the$last_plot)) {
    error <- the$last_error
    tryCatch(send_plot(the$last_plot), error = handle_error)

    if (!is.null(error)) {
      return(error)
    }
  }
  if (!is.null(the$last_error)) {
    return(the$last_error)
  }

  if (isTRUE(the$last_visible)) {
    render_value(.Last.value)
  }
}
