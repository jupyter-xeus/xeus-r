args <- commandArgs(trailingOnly = TRUE)

fresh <- "--fresh" %in% args

package <- "hera"
cache <- "build/hera-documentation.rds"

if (!requireNamespace("roxygen2", quietly = TRUE)) {
  stop("Install roxygen2 in the development environment.")
}

fingerprint <- function() {
  files <- sort(c(
    file.path(package, "DESCRIPTION"),
    file.path(package, "NAMESPACE"),
    list.files(
      file.path(package, "R"),
      recursive = TRUE,
      full.names = TRUE
    ),
    list.files(
      file.path(package, "man"),
      recursive = TRUE,
      full.names = TRUE
    )
  ))

  list(
    roxygen2 = as.character(packageVersion("roxygen2")),
    files = tools::md5sum(files)
  )
}

previous <- if (file.exists(cache)) {
  tryCatch(
    readRDS(cache),
    error = function(e) NULL
  )
}

current <- fingerprint()

if (!fresh && identical(previous, current)) {
  message("hera documentation is up to date.")
} else {
  message("Regenerating hera documentation.")

  unlink(cache)

  roxygen2::roxygenise(package)

  dir.create(
    dirname(cache),
    recursive = TRUE,
    showWarnings = FALSE
  )

  saveRDS(fingerprint(), cache)
}
