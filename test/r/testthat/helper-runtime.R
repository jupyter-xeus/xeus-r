# Replaces bindings of the runtime for the duration of a test. The runtime
# is not a package namespace, which testthat's local_mocked_bindings()
# requires.
local_runtime_bindings <- function(..., .env = parent.frame()) {
  rlang::local_bindings(..., .env = .xr.runtime, .frame = .env)
}
