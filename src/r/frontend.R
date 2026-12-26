# What the frontends connected to the kernel support, as they announce it.
#
# A frontend extension, such as those of r-jupyter for JupyterLab, opens a comm to the
# r-jupyter.frontend-capabilities target when it connects to the kernel,
# including after a restart, with the protocols the frontend implements:
#
#   {"version": 1, "capabilities": {"r-jupyter.statusbar": {"protocols": [1]}}}
#
# and sends {"method": "update", "capabilities": {...}} on the same comm
# when they change. Closing the comm withdraws what it announced. Each
# connection announces on its own comm: a notebook and a console on the same
# kernel are two, and so are two extensions of the same page.
#
# The kernel registers the target at startup, before any package is loaded,
# so that an announcement made as soon as a frontend connects is received.
# Packages read the announcements through hera, and can be called when a
# frontend announces, to send it the state it missed: the frontend_capabilities
# capability of the API (api.R).
#
# Frontend messages are handled between cells, as all comm messages.

frontend_target <- "r-jupyter.frontend-capabilities"
frontend_versions <- 1L

# Registers the comm target. Outside a kernel, as in tests, there is none.
frontend_init <- function() {
  the$frontends <- new.env(parent = emptyenv())
  # The comms of the connections, which the kernel drops with their last R
  # reference: without one, it would no longer hear of updates and closes.
  the$frontend_comms <- new.env(parent = emptyenv())
  the$frontend_handlers <- new.env(parent = emptyenv())
  the$frontend_handler_count <- 0L

  if (is_xeusr()) {
    the$comm_manager$register_comm_target(frontend_target, frontend_comm_open)
  }

  invisible(NULL)
}

# A frontend announces itself. An announcement the kernel can't read closes
# the comm with the reason, and the versions the kernel speaks.
frontend_comm_open <- function(comm, request) {
  data <- request$content$data

  if (!identical(frontend_version(data$version), frontend_versions)) {
    comm$close(list(
      reason = "unsupported-version",
      versions = I(frontend_versions)
    ))
    return(invisible(NULL))
  }
  if (!frontend_is_capabilities(data$capabilities)) {
    comm$close(list(reason = "invalid"))
    return(invisible(NULL))
  }

  id <- comm$id
  frontends <- the$frontends
  comms <- the$frontend_comms
  assign(id, comm, envir = comms)

  comm$on_message(function(message) {
    data <- message$content$data
    if (
      identical(data$method, "update") &&
        frontend_is_capabilities(data$capabilities) &&
        exists(id, envir = frontends, inherits = FALSE)
    ) {
      frontend_announce(id, data$capabilities)
    }
  })
  comm$on_close(function(message) {
    if (exists(id, envir = frontends, inherits = FALSE)) {
      rm(list = id, envir = frontends)
    }
    if (exists(id, envir = comms, inherits = FALSE)) {
      rm(list = id, envir = comms)
    }
  })

  frontend_announce(id, data$capabilities)
}

# Records what a connection announced, and calls the handlers packages
# registered. A handler that fails is logged, and doesn't stop the others.
frontend_announce <- function(id, capabilities) {
  capabilities <- as.list(capabilities)
  the$frontends[[id]] <- capabilities

  handlers <- mget(
    sort(ls(the$frontend_handlers)),
    envir = the$frontend_handlers
  )
  for (handler in handlers) {
    tryCatch(
      handler(capabilities, id),
      error = function(cnd) {
        log_error(
          "A frontend capabilities handler failed: {conditionMessage(cnd)}"
        )
      }
    )
  }

  invisible(NULL)
}

# The announcements, by connection: a named list of capabilities, each a
# named list of what an extension announced, such as list(protocols = 1L).
frontend_capabilities <- function() {
  frontends <- the$frontends
  if (is.null(frontends)) {
    return(structure(list(), names = character()))
  }
  ids <- sort(ls(frontends))
  structure(mget(ids, envir = frontends), names = ids)
}

# Calls handler(capabilities, connection) each time a connection announces
# its capabilities, or changes them. Returns a function that stops it.
frontend_on_announce <- function(handler) {
  stopifnot(is.function(handler))

  the$frontend_handler_count <- the$frontend_handler_count + 1L
  key <- sprintf("%08d", the$frontend_handler_count)
  handlers <- the$frontend_handlers
  handlers[[key]] <- handler

  invisible(function() {
    if (exists(key, envir = handlers, inherits = FALSE)) {
      rm(list = key, envir = handlers)
    }
    invisible(NULL)
  })
}

frontend_version <- function(version) {
  if (is.numeric(version) && length(version) == 1L && !is.na(version)) {
    as.integer(version)
  }
}

# An object of extensions, which JSON gives as a named list, or an empty
# one: {} is an empty list.
frontend_is_capabilities <- function(capabilities) {
  is.list(capabilities) &&
    (length(capabilities) == 0L ||
      (!is.null(names(capabilities)) && all(nzchar(names(capabilities)))))
}
