local_history <- function(cells, .env = parent.frame()) {
  old <- the$history_added
  withr::defer(the$history_added <- old, envir = .env)
  the$history_added <- list()

  state <- new.env()
  state$cells <- cells
  local_runtime_bindings(history_cells = function() state$cells, .env = .env)
  state
}

saved_history <- function() {
  file <- withr::local_tempfile()
  utils::savehistory(file)
  readLines(file, encoding = "UTF-8")
}

test_that("the history functions of utils are replaced", {
  for (name in c("savehistory", "loadhistory", "timestamp")) {
    fn <- get(paste0("xeus_", name))
    original <- getExportedValue("utils", name)
    expect_identical(original, fn)
    expect_identical(get(name, as.environment("package:utils")), fn)
  }
})

test_that("savehistory() writes the lines of the cells", {
  local_history(character())
  expect_identical(saved_history(), character())

  local_history(c("x <- 1", "y <- '\u00e9'\n\nz <- 3"))
  expect_identical(saved_history(), c("x <- 1", "y <- '\u00e9'", "", "z <- 3"))
})

test_that("added lines are after the cells stored before them", {
  state <- local_history("a")

  file <- withr::local_tempfile(lines = c("old 1", "old 2"))
  utils::loadhistory(file)
  expect_output(stamp <- utils::timestamp("now"), "##------ now ------##")
  expect_identical(stamp, "##------ now ------##")
  state$cells <- c("a", "b")
  expect_silent(utils::timestamp("later", quiet = TRUE))

  expect_identical(
    saved_history(),
    c("a", "old 1", "old 2", stamp, "b", "##------ later ------##")
  )
})

test_that("loading a file that does not exist is an error", {
  local_history(character())
  expect_error(suppressWarnings(utils::loadhistory(tempfile())))
  expect_identical(the$history_added, list())
})
