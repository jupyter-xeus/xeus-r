local_mocked_comm <- function(env = parent.frame()) {
  local_runtime_bindings(
    kernel_call = function(fn, ...) {
      switch(fn, Comm__id = "abc", Comm__target_name = "jupyter.widget")
    },
    .env = env
  )
}

test_that("a comm prints its id and target name", {
  local_mocked_comm()

  expect_output(
    print(Comm$new(NULL)),
    "<Comm id=abc target_name='jupyter.widget'>",
    fixed = TRUE
  )
})

test_that("a comm prints its description", {
  local_mocked_comm()

  expect_output(
    print(Comm$new(NULL, description = "a {widget}")),
    "<Comm id=abc target_name='jupyter.widget' description='a {widget}'>",
    fixed = TRUE
  )
})

test_that("open, send and close publish JSON and buffers", {
  calls <- list()
  local_runtime_bindings(
    kernel_call = function(fn, ...) {
      calls[[length(calls) + 1L]] <<- list(fn, ...)
      TRUE
    }
  )
  comm <- Comm$new("xp")

  comm$open(data = list(a = 1))
  comm$send(data = list(b = "x"), metadata = list(m = TRUE))
  comm$close(buffers = list(as.raw(1:3)))

  expect_identical(
    lapply(calls, `[[`, 1L),
    list("Comm__open", "Comm__send", "Comm__close")
  )
  expect_identical(
    lapply(calls, function(call) as.character(call[[3L]])),
    list("{}", '{"m":true}', "{}")
  )
  expect_identical(
    lapply(calls, function(call) as.character(call[[4L]])),
    list('{"a":1}', '{"b":"x"}', "{}")
  )
  expect_identical(calls[[3L]][[5L]], list(as.raw(1:3)))

  # NULL inside the data is still null.
  comm$send(data = list(a = NULL))
  expect_identical(as.character(calls[[4L]][[4L]]), '{"a":null}')
  expect_error(comm$send(buffers = list("not raw")))
})

test_that("a closed comm can't be opened or sent to, and closes once", {
  local_runtime_bindings(
    kernel_call = function(fn, ...) {
      switch(fn, Comm__id = "abc", FALSE)
    }
  )
  comm <- Comm$new("xp")

  expect_error(comm$send(list(a = 1)), class = "xeusr_comm_closed")
  expect_error(comm$open(), class = "xeusr_comm_closed")
  expect_no_error(comm$close())
  expect_snapshot(error = TRUE, comm$send())
})

test_that("unregistering an unknown comm target does nothing", {
  local_runtime_bindings(kernel_call = function(fn, ...) NULL)
  manager <- CommManagerClass$new()

  expect_no_warning(manager$unregister_comm_target("unknown"))

  manager$register_comm_target("known", function(comm, message) NULL)
  manager$unregister_comm_target("known")
  expect_null(manager$target_callback("known"))
})
