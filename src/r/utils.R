# borrowed from IRkernel
get_os <- function() {
  switch(
    .Platform$OS.type,
    windows = 'win',
    unix = if (identical(Sys.info()[['sysname']], 'Darwin')) {
      'osx'
    } else if (identical(Sys.info()[['sysname']], 'Emscripten')) {
      'wasm'
    } else {
      'unix'
    }
  )
}

namedlist <- function() {
  `names<-`(list(), character())
}

# Data sent to the front end as JSON. Numbers keep their full precision
# (jsonlite's default rounds them to 4 decimal places). NA, NaN and Inf,
# which JSON cannot represent, are sent as null.
to_json <- function(x, ...) {
  toJSON(x, auto_unbox = TRUE, digits = NA, na = "null", ...)
}

# A MIME bundle's data or metadata as a JSON object. An empty list, as
# mime_bundle() methods may return, is {} rather than [], which Jupyter
# messages do not accept.
json_object <- function(x) {
  if (!length(x)) {
    x <- namedlist()
  }
  to_json(x)
}

# Replaces function `name` of the utils package.
utils_replace <- function(name, fn) {
  envs <- list(asNamespace("utils"))
  if ("package:utils" %in% search()) {
    envs <- c(envs, list(as.environment("package:utils")))
  }

  for (env in envs) {
    get("unlockBinding", envir = baseenv())(name, env)
    assign(name, fn, envir = env)
    get("lockBinding", envir = baseenv())(name, env)
  }

  invisible(NULL)
}
