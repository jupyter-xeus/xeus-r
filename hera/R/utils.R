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
