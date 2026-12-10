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

# A MIME bundle's data or metadata as a JSON object. An empty list, as
# mime_bundle() methods may return, is {} rather than [], which Jupyter
# messages do not accept.
json_object <- function(x) {
  if (!length(x)) {
    x <- namedlist()
  }
  toJSON(x, auto_unbox = TRUE)
}
