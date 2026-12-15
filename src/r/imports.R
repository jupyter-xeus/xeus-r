# The runtime environment's parent is the base namespace, so functions of
# other packages are bound here, as a package imports them: definitions in
# the user's workspace or attached packages cannot mask them.
`%||%` <- rlang::`%||%`
capture.output <- utils::capture.output
caller_env <- rlang::caller_env
fromJSON <- jsonlite::fromJSON
head <- utils::head
pdf <- grDevices::pdf
png <- grDevices::png
tail <- utils::tail
toJSON <- jsonlite::toJSON
unbox <- jsonlite::unbox
