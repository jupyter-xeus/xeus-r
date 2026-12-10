local_mocked_comm <- function(env = parent.frame()) {
  local_mocked_bindings(
    hera_dot_call = function(fn, ...) {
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
