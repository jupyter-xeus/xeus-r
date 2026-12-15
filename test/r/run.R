# Runs the tests of the kernel's R runtime (src/r).
#
# Rscript test/r/run.R [filter]
#
# The runtime is sourced as the kernel sources it (src/xr_runtime.cpp),
# then initialized. Tests run in an environment whose parent is the
# runtime, so they see its functions without a prefix.

args <- commandArgs(trailingOnly = TRUE)
root <- normalizePath(file.path(
  dirname(sub(
    "^--file=",
    "",
    grep("^--file=", commandArgs(), value = TRUE)
  )),
  "..",
  ".."
))

sources <- sort(list.files(
  file.path(root, "src", "r"),
  "\\.R$",
  full.names = TRUE
))
sources <- vapply(
  sources,
  function(file) paste(readLines(file, encoding = "UTF-8"), collapse = "\n"),
  character(1)
)

runtime <- new.env(parent = .BaseNamespaceEnv)
for (source in sources) {
  for (expr in parse(text = source, keep.source = FALSE)) {
    eval(expr, runtime)
  }
}
runtime$runtime_init()

# testthat reads the edition from a package DESCRIPTION, or from here, and
# skips snapshot tests unless NOT_CRAN is set.
Sys.setenv(TESTTHAT_EDITION = "3", NOT_CRAN = "true")

testthat::test_dir(
  file.path(root, "test", "r", "testthat"),
  filter = if (length(args)) args[[1L]],
  env = new.env(parent = runtime),
  reporter = "summary",
  stop_on_failure = TRUE
)
