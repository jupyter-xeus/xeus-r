test_that("numbers are sent with full precision", {
  json <- to_json(list(x = pi, y = 1 / 3, z = 123456789.123))

  expect_identical(
    as.character(json),
    '{"x":3.14159265358979,"y":0.333333333333333,"z":123456789.123}'
  )
})

test_that("NA, NaN and Inf are sent as null", {
  json <- to_json(list(
    dbl = c(1, NA, NaN, Inf, -Inf),
    int = c(1L, NA),
    chr = c("a", NA),
    lgl = c(TRUE, NA)
  ))

  expect_identical(
    as.character(json),
    paste0(
      '{"dbl":[1,null,null,null,null],"int":[1,null],',
      '"chr":["a",null],"lgl":[true,null]}'
    )
  )
})

test_that("MIME bundle data keeps full precision", {
  json <- json_object(list("application/json" = list(x = pi)))

  expect_identical(
    as.character(json),
    '{"application/json":{"x":3.14159265358979}}'
  )
})
