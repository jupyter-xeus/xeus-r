.CommManager__register_target_callback <- function(comm, request) {
  callback <- the$comm_manager$target_callback(request$content$target_name)
  callback(comm, request)
}

CommManagerClass <- R6::R6Class(
  "CommManagerClass",
  public = list(
    initialize = function(..., error_call = caller_env()) {
      rlang::check_dots_empty(call = error_call)

      private$env_targets <- new.env(parent = emptyenv())
    },

    register_comm_target = function(
      target_name,
      callback = function(comm, message) {}
    ) {
      private$env_targets[[target_name]] <- callback
      invisible(kernel_call("CommManager__register_target", target_name))
    },

    # Unregistering a target that is not registered does nothing.
    unregister_comm_target = function(target_name) {
      if (exists(target_name, envir = private$env_targets, inherits = FALSE)) {
        rm(list = target_name, envir = private$env_targets)
      }
      invisible(kernel_call("CommManager__unregister_target", target_name))
    },

    new_comm = function(target_name, description = "") {
      if (is.null(private$env_targets[[target_name]])) {
        self$register_comm_target(target_name)
      }
      kernel_call("CommManager__new_comm", target_name, description)
    },

    target_callback = function(target_name) {
      private$env_targets[[target_name]]
    },

    get_comm_info = function(target_name = NULL) {
      kernel_call("CommManager__get_comm_info", target_name)
    }
  ),

  private = list(
    env_targets = NULL
  )
)

# The comm classes: the kernel creates Comm and Message objects for the
# comms and messages it receives, and hera documents their interface.
Comm <- R6::R6Class(
  "Comm",
  public = list(
    initialize = function(xp, description = "") {
      private$xp <- xp
      private$description <- description
    },

    open = function(data = NULL, metadata = NULL, buffers = list()) {
      if (!private$publish("Comm__open", data, metadata, buffers)) {
        private$abort_closed("open")
      }
      invisible()
    },

    # A comm closed by either side is closed for good: closing it again
    # does nothing.
    close = function(data = NULL, metadata = NULL, buffers = list()) {
      private$publish("Comm__close", data, metadata, buffers)
      invisible()
    },

    send = function(data = NULL, metadata = NULL, buffers = list()) {
      if (!private$publish("Comm__send", data, metadata, buffers)) {
        private$abort_closed("send a message on")
      }
      invisible()
    },

    on_close = function(handler) {
      private$close_handler <- handler
      invisible(kernel_call(
        "Comm__on_close",
        private$xp,
        private$close_handler
      ))
    },

    on_message = function(handler) {
      private$message_handler <- handler
      invisible(kernel_call(
        "Comm__on_message",
        private$xp,
        private$message_handler
      ))
    },

    print = function() {
      description <- if (identical(private$description, "")) {
        ""
      } else {
        cli::format_inline(" description='{private$description}'")
      }

      writeLines(cli::format_inline(
        "<Comm id={self$id} target_name='{self$target_name}'{description}>"
      ))
    }
  ),

  active = list(
    id = function() {
      kernel_call("Comm__id", private$xp)
    },

    target_name = function() {
      kernel_call("Comm__target_name", private$xp)
    }
  ),

  private = list(
    xp = NULL,
    description = "",
    close_handler = NULL,
    message_handler = NULL,

    # Sends a comm message: open, message or close. data and metadata are
    # sent as JSON, each as {} when NULL, as the messaging protocol has them
    # (clients such as nbclient read data as an object), and buffers as
    # binary buffers. Returns FALSE, sending nothing, when the comm is
    # closed.
    publish = function(routine, data, metadata, buffers) {
      stopifnot(is.list(buffers), all(vapply(buffers, is.raw, logical(1))))
      js_metadata <- to_json(
        metadata,
        null = if (is.null(metadata)) "list" else "null"
      )
      js_data <- to_json(data, null = if (is.null(data)) "list" else "null")

      kernel_call(routine, private$xp, js_metadata, js_data, buffers)
    },

    abort_closed = function(action, call = caller_env()) {
      cli::cli_abort(
        "Can't {action} comm {.val {self$id}}: it is closed.",
        class = "xeusr_comm_closed",
        call = call
      )
    },

    finalize = function() {
      private$xp <- NULL
      private$close_handler <- NULL
      private$message_handler <- NULL
    }
  )
)

Message <- R6::R6Class(
  "Message",
  public = list(
    initialize = function(xp) {
      private$xp <- xp
    },

    print = function() {
      print(cli::rule("$content"))
      utils::str(self$content)

      print(cli::rule("$header"))
      utils::str(self$header)

      print(cli::rule("$parent_header"))
      utils::str(self$parent_header)

      print(cli::rule("$metadata"))
      utils::str(self$metadata)
    }
  ),

  active = list(
    content = function() {
      jsonlite::fromJSON(kernel_call("Message__get_content", private$xp))
    },

    header = function() {
      jsonlite::fromJSON(kernel_call("Message__get_header", private$xp))
    },

    parent_header = function() {
      jsonlite::fromJSON(kernel_call(
        "Message__get_parent_header",
        private$xp
      ))
    },

    metadata = function() {
      jsonlite::fromJSON(kernel_call("Message__get_metadata", private$xp))
    },

    buffers = function() {
      kernel_call("Message__get_buffers", private$xp)
    }
  ),

  private = list(
    xp = NULL
  )
)

# A new object of the R6 class `class`, for the kernel's C++ code.
r6_new <- function(class, xp, ...) {
  get(class)$new(xp, ...)
}
