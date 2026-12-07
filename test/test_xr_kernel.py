#############################################################################
# Copyright (c) 2023, QuantStack
#
# Distributed under the terms of the GNU General Public License v3.
#
# The full license is in the file LICENSE, distributed with this software.
#############################################################################

import os
import shutil
import tempfile
import unittest
import jupyter_kernel_test

class KernelTests(jupyter_kernel_test.KernelTests):

    kernel_name = "xr"
    language_name = "R"

    code_hello_world = "cat('hello, world')"
    code_stderr = "message('error')"

    completion_samples = [
        {"text": "rnorm(",   "matches": {"n=", "mean=", "sd="}}
    ]
    code_execute_result = [
        {"code": "6*7"       , "result": "[1] 42"},
        {"code": "is_xeusr()", "result": "[1] TRUE"}
    ]
    code_display_data = [
        {"code": "plot(0)", "mime": "image/png"}, 
        {"code": "ggplot2::ggplot(iris, ggplot2::aes(Sepal.Length, Sepal.Width)) + ggplot2::geom_point()", "mime": "image/png"}, 
        {"code": "View(head(iris))", "mime": "text/html"}
    ]
    
    # code_page_something = "?cat"
    code_clear_output = "clear_output()"
    code_generate_error = "stop('ouch')"
    code_inspect_sample = "print"
    
    complete_code_samples = ["fun()", "1 + 2", "a %>% b", "a |> b()", "a |> b(c = 1)"]
    incomplete_code_samples = ["fun(", "1 + "]
    invalid_code_samples = ["fun())", "a |> b", "a |> b(_)", "a |> b(c(_))"]

    def test_htmlwidget(self):
        self.flush_channels()
        reply, output_msgs = self.execute_helper(code="library('htmltools'); h1('hello')")
        data = output_msgs[0]['content']['data']
        self.assertEqual(len(data), 2, data.keys())
        self.assertIn("<html>", data["text/html"])
        self.assertIn("<h1>hello</h1>", data["text/html"])

    def test_unicode_00_input(self):
        self.flush_channels()

        reply, messages = self.execute_helper(
            code="# XEUSR_UTF8_DIAGNOSTIC\nx <- 'été 日本語 🌍'"
        )

        self.assertEqual(
            reply["content"]["status"], "ok", reply["content"]
        )

        for msg in messages:
            if msg["msg_type"] == "execute_result":
                print(msg["content"]["data"]["text/plain"])
                
    def test_unicode_01_direct(self):
        self.flush_channels()

        reply, _ = self.execute_helper(code="""
            stopifnot(identical(
                utf8ToInt(enc2utf8('été 日本語 🌍')),
                c(233L, 116L, 233L, 32L, 26085L,
                26412L, 35486L, 32L, 127757L)
            ))
        """)

        self.assertEqual(
            reply["content"]["status"], "ok", reply["content"]
        )

    def test_unicode_02_parser(self):
        self.flush_channels()

        reply, _ = self.execute_helper(code="""
            local({
                expected <- c(
                    233L, 116L, 233L, 32L, 26085L,
                    26412L, 35486L, 32L, 127757L
                )

                text <- intToUtf8(expected)
                code <- paste0("'", text, "'")

                describe <- function(expr) {
                    x <- eval(expr)
                    paste(
                        Encoding(x),
                        paste(utf8ToInt(enc2utf8(x)), collapse = " ")
                    )
                }

                a <- parse(text = code)
                b <- parse(text = code, encoding = "UTF-8")

                c <- parse(
                    text = code,
                    srcfile = srcfilecopy("<test>", code)
                )

                d <- parse(
                    text = code,
                    srcfile = srcfilecopy("<test>", code),
                    encoding = "UTF-8"
                )

                e <- removeSource(d)

                stop(paste(
                    paste("Locale:", Sys.getlocale("LC_CTYPE")),
                    paste("Default:", describe(a)),
                    paste("UTF-8:", describe(b)),
                    paste("Srcfile:", describe(c)),
                    paste("Srcfile + UTF-8:", describe(d)),
                    paste("After removeSource:", describe(e)),
                    sep = "\\n"
                ))
            })
        """)

        self.fail(reply["content"])

    def test_unicode_source(self):
        self.flush_channels()

        reply, _ = self.execute_helper(code="""
            local({
                x <- 'été 日本語 🌍'

                expected <- c(
                    233L, 116L, 233L, 32L, 26085L,
                    26412L, 35486L, 32L, 127757L
                )

                actual <- utf8ToInt(enc2utf8(x))

                if (!identical(actual, expected)) {
                    stop(paste(
                        paste("Locale:", Sys.getlocale("LC_CTYPE")),
                        paste("Encoding:", Encoding(x)),
                        paste("Actual:", paste(actual, collapse = " ")),
                        paste("Expected:", paste(expected, collapse = " ")),
                        sep = "\\n"
                    ))
                }
            })
        """)

        self.assertEqual(
            reply["content"]["status"], "ok", reply["content"]
        )

    def test_unicode_display_data(self):
        self.flush_channels()

        reply, messages = self.execute_helper(code="""
            local({
                text <- intToUtf8(c(
                    233L, 116L, 233L, 32L, 26085L,
                    26412L, 35486L, 32L, 127757L
                ))

                data <- paste0('{"text/plain":"', text, '"}')

                hera:::hera_dot_call(
                    "xeusr_display_data", data, "{}"
                )
            })
        """)

        self.assertEqual(
            reply["content"]["status"], "ok", reply["content"]
        )

        displays = [
            msg["content"]["data"]
            for msg in messages
            if msg["msg_type"] == "display_data"
        ]

        self.assertIn({"text/plain": "été 日本語 🌍"}, displays)

    def test_latin1_display_data(self):
        self.flush_channels()

        reply, messages = self.execute_helper(code="""
            local({
                text <- intToUtf8(c(233L, 116L, 233L))
                data <- paste0('{"text/plain":"', text, '"}')

                data <- iconv(data, from = "UTF-8", to = "latin1")

                stopifnot(
                    Encoding(data) == "latin1",
                    any(charToRaw(data) == as.raw(233))
                )

                hera:::hera_dot_call(
                    "xeusr_display_data", data, "{}"
                )
            })
        """)

        self.assertEqual(
            reply["content"]["status"], "ok", reply["content"]
        )

        displays = [
            msg["content"]["data"]
            for msg in messages
            if msg["msg_type"] == "display_data"
        ]

        self.assertIn({"text/plain": "été"}, displays)


class StartupProfileTests(jupyter_kernel_test.KernelTests):
    """The kernel must source R's startup profiles in the documented order:
    the site profile (Rprofile.site) first, then the user profile (.Rprofile),
    so the user profile overrides the site profile."""

    kernel_name = "xr"
    language_name = "R"

    @classmethod
    def setUpClass(cls):
        cls._profile_dir = tempfile.mkdtemp()
        site = os.path.join(cls._profile_dir, "Rprofile.site")
        user = os.path.join(cls._profile_dir, ".Rprofile")
        # The site profile sets two options; the user profile overrides only
        # one of them. A correct load therefore leaves the untouched option at
        # its site value, which proves *both* files were sourced.
        with open(site, "w") as fh:
            fh.write('options(xeusr.startup.a = "site-a", xeusr.startup.b = "site-b")\n')
        with open(user, "w") as fh:
            fh.write('options(xeusr.startup.a = "user-a")\n')
        os.environ["R_PROFILE"] = site
        os.environ["R_PROFILE_USER"] = user
        super().setUpClass()

    @classmethod
    def tearDownClass(cls):
        super().tearDownClass()
        for var in ("R_PROFILE", "R_PROFILE_USER"):
            os.environ.pop(var, None)
        shutil.rmtree(cls._profile_dir, ignore_errors=True)

    def test_startup_profiles_loaded_in_order(self):
        self.flush_channels()
        reply, output_msgs = self.execute_helper(
            code='cat(getOption("xeusr.startup.a", "<unset>"),'
                 ' getOption("xeusr.startup.b", "<unset>"))')
        out = "".join(m["content"]["text"] for m in output_msgs
                      if m.get("msg_type") == "stream")
        # "site-b" proves Rprofile.site was sourced (only it sets b); "user-a"
        # proves .Rprofile was sourced and overrides the site value. Under
        # --vanilla both would be "<unset>".
        self.assertEqual(out, "user-a site-b")

#########################################################################################
#########################################################################################

if __name__ == "__main__":
    unittest.main()
