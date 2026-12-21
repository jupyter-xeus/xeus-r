# A stand-in for hera's namespace: the mime_bundle() generic, a default
# method, and a table where methods are registered. R looks methods up in
# the table of the namespace that defines the generic, so the environment
# is marked as a namespace.
fake_hera <- function() {
  ns <- new.env(parent = globalenv())
  ns$.__NAMESPACE__. <- new.env(parent = baseenv())
  ns$.__NAMESPACE__.$spec <- c(name = "hera", version = "0.0.0")
  ns$.__S3MethodsTable__. <- new.env(parent = baseenv())

  ns$mime_bundle <- function(x, mimetypes = "text/plain", ...) {
    UseMethod("mime_bundle")
  }
  environment(ns$mime_bundle) <- ns

  ns$mime_bundle.default <- function(x, mimetypes = "text/plain", ...) {
    list(data = list("text/plain" = "hera's default"), metadata = list())
  }

  ns
}

register_fake_method <- function(ns, class) {
  assign(
    paste0("mime_bundle.", class),
    function(x, mimetypes = "text/plain", ...) {
      list(
        data = list("text/plain" = "shown", "text/html" = "<b>shown</b>"),
        metadata = list("text/html" = list(isolated = TRUE))
      )
    },
    envir = ns$.__S3MethodsTable__.
  )
}
