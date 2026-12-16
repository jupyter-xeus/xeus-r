# Fresh announcements and handlers, restored after the test.
local_frontends <- function(env = parent.frame()) {
  old <- list(
    frontends = the$frontends,
    handlers = the$frontend_handlers,
    count = the$frontend_handler_count
  )
  the$frontends <- new.env(parent = emptyenv())
  the$frontend_handlers <- new.env(parent = emptyenv())
  the$frontend_handler_count <- 0L
  withr::defer(
    {
      the$frontends <- old$frontends
      the$frontend_handlers <- old$handlers
      the$frontend_handler_count <- old$count
    },
    envir = env
  )
}

# {} from JSON: an empty named list.
empty_object <- function() structure(list(), names = character())

# A comm as frontend_comm_open() uses it: its id, its handlers, and how it
# was closed.
fake_frontend_comm <- function(id) {
  comm <- new.env()
  comm$id <- id
  comm$closed <- NULL
  comm$on_message <- function(handler) comm$message_handler <- handler
  comm$on_close <- function(handler) comm$close_handler <- handler
  comm$close <- function(data = NULL) comm$closed <- data
  comm
}

# The frontend opens a comm, or sends on it, with data parsed from JSON as
# the kernel's messages are.
frontend_open <- function(id, json) {
  comm <- fake_frontend_comm(id)
  frontend_comm_open(
    comm,
    list(content = list(data = jsonlite::fromJSON(json)))
  )
  comm
}

frontend_send <- function(comm, json) {
  comm$message_handler(list(content = list(data = jsonlite::fromJSON(json))))
}

test_that("a connection's announcement is kept until its comm closes", {
  local_frontends()

  comm <- frontend_open(
    "c1",
    '{"version": 1, "capabilities": {"r-jupyter.statusbar": {"protocols": [1]}}}'
  )

  expect_null(comm$closed)
  expect_identical(
    frontend_capabilities(),
    list(c1 = list(`r-jupyter.statusbar` = list(protocols = 1L)))
  )

  comm$close_handler(NULL)
  expect_identical(
    frontend_capabilities(),
    structure(list(), names = character())
  )
})

test_that("connections are kept apart, and can announce nothing", {
  local_frontends()

  frontend_open("c1", '{"version": 1, "capabilities": {"a": {}}}')
  frontend_open("c2", '{"version": 1, "capabilities": {}}')

  expect_named(frontend_capabilities(), c("c1", "c2"))
  expect_identical(frontend_capabilities()$c2, empty_object())
})

test_that("an update replaces what the connection announced", {
  local_frontends()

  comm <- frontend_open("c1", '{"version": 1, "capabilities": {"a": {}}}')
  frontend_send(comm, '{"method": "update", "capabilities": {"b": {}}}')
  expect_named(frontend_capabilities()$c1, "b")

  # Unknown methods and invalid updates are ignored.
  frontend_send(comm, '{"method": "ping"}')
  frontend_send(comm, '{"method": "update", "capabilities": [1, 2]}')
  expect_named(frontend_capabilities()$c1, "b")

  # Nor does an update after the close bring the connection back.
  comm$close_handler(NULL)
  frontend_send(comm, '{"method": "update", "capabilities": {"c": {}}}')
  expect_length(frontend_capabilities(), 0L)
})

test_that("unknown versions and invalid announcements close the comm", {
  local_frontends()

  comm <- frontend_open("c1", '{"version": 2, "capabilities": {}}')
  expect_identical(
    as.character(to_json(comm$closed)),
    '{"reason":"unsupported-version","versions":[1]}'
  )

  comm <- frontend_open("c2", '{"capabilities": {}}')
  expect_identical(comm$closed$reason, "unsupported-version")

  comm <- frontend_open("c3", '{"version": 1, "capabilities": ["a"]}')
  expect_identical(comm$closed, list(reason = "invalid"))

  expect_length(frontend_capabilities(), 0L)
})

test_that("handlers are called on each announcement, until stopped", {
  local_frontends()
  calls <- list()
  stop_handler <- frontend_on_announce(function(capabilities, connection) {
    calls[[length(calls) + 1L]] <<- list(connection, names(capabilities))
  })

  comm <- frontend_open("c1", '{"version": 1, "capabilities": {"a": {}}}')
  frontend_send(comm, '{"method": "update", "capabilities": {"b": {}}}')
  expect_identical(calls, list(list("c1", "a"), list("c1", "b")))

  stop_handler()
  stop_handler()
  frontend_open("c2", '{"version": 1, "capabilities": {"a": {}}}')
  expect_length(calls, 2L)
})

test_that("a failing handler doesn't stop the others", {
  local_frontends()
  local_runtime_bindings(log_error = function(...) invisible(NULL))
  called <- FALSE
  frontend_on_announce(function(capabilities, connection) stop("boom"))
  frontend_on_announce(function(capabilities, connection) called <<- TRUE)

  expect_no_error(frontend_open("c1", '{"version": 1, "capabilities": {}}'))
  expect_true(called)
  expect_named(frontend_capabilities(), "c1")
})

test_that("the API gives the announcements and the handlers", {
  local_frontends()
  connections <- character()
  stop_handler <- .xr.api.frontend_on_announce(function(
    capabilities,
    connection
  ) {
    connections <<- c(connections, connection)
  })

  frontend_open("c1", '{"version": 1, "capabilities": {"a": {}}}')

  expect_identical(
    .xr.api.frontend_capabilities(),
    list(c1 = list(a = empty_object()))
  )
  expect_identical(connections, "c1")
  stop_handler()
})
