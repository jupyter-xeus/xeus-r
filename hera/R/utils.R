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

set_last_value <- function(obj, visible) {
  the$last_visible <- visible

  get("unlockBinding", envir = baseenv())(".Last.value", .BaseNamespaceEnv)
  assign(".Last.value", obj, .BaseNamespaceEnv)
  get("lockBinding", envir = baseenv())(".Last.value", .BaseNamespaceEnv)
}
