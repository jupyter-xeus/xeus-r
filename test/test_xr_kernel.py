#############################################################################
# Copyright (c) 2023, QuantStack
#
# Distributed under the terms of the GNU General Public License v3.
#
# The full license is in the file LICENSE, distributed with this software.
#############################################################################

import base64
import json
import math
import os
import re
import shutil
import signal
import subprocess
import sys
import tempfile
import time
import unittest
import jupyter_kernel_test
from jupyter_kernel_test.msgspec_v5 import validate_message
from queue import Empty
from jupyter_client.manager import KernelManager, start_new_kernel
from string import Template
from time import monotonic


class BarrierFlushMixin:
    """Flush channels with a request barrier instead of a quiet period.

    jupyter_kernel_test's flush_channels() reads each channel until no
    message arrives for 100 ms. That costs at least 0.2 s per call, most
    of the kernel test time, and only guarantees that nothing arrived
    within the timeout.

    xeus-r handles shell requests one at a time, and R can only publish
    IOPub messages while a request is being handled. Sending a request
    with no side effects (kernel_info_request) and reading every message
    up to its reply and its idle status therefore consumes every message
    caused by earlier requests, however late it was sent. As before, each
    message read is validated against the message specification.

    The same barrier checks that a request is complete: nothing more
    for it arrives once its reply and idle status have been read
    (assert_request_completed).

    Like the original, this reads neither the stdin nor the control
    channel. Unlike it, it waits for a request that is still running,
    and fails if the kernel does not become idle within flush_timeout.
    """

    flush_timeout = 30

    def read_until_barrier(self):
        """Read every shell and IOPub message up to a barrier request.

        Returns the messages read that do not belong to the barrier.
        """
        deadline = monotonic() + self.flush_timeout
        msg_id = self.kc.kernel_info()
        messages = []

        def read(get_msg, waiting_for):
            timeout = deadline - monotonic()

            try:
                if timeout <= 0:
                    raise Empty

                msg = get_msg(timeout=timeout)
            except Empty:
                raise TimeoutError(
                    f"Timeout flushing channels: no {waiting_for} for "
                    f"kernel_info_request {msg_id} within "
                    f"{self.flush_timeout} s"
                ) from None

            validate_message(msg)

            return msg

        while True:
            reply = read(self.kc.get_shell_msg, "reply")

            if reply["parent_header"].get("msg_id") == msg_id:
                break

            messages.append(reply)

        while True:
            msg = read(self.kc.get_iopub_msg, "idle status")

            if msg["parent_header"].get("msg_id") != msg_id:
                messages.append(msg)
            elif (
                msg["msg_type"] == "status"
                and msg["content"]["execution_state"] == "idle"
            ):
                break

        return messages

    def flush_channels(self):
        self.read_until_barrier()

    def assert_request_completed(self, msg_id):
        """Check that nothing arrives for a request after it completed.

        Call once the request's reply and idle status have been read.
        A second reply, a second status or a late output message for
        the request would be read before the barrier completes.
        """
        late = [
            (msg["msg_type"], msg["content"])
            for msg in self.read_until_barrier()
            if msg["parent_header"].get("msg_id") == msg_id
        ]

        self.assertEqual(
            late,
            [],
            f"Messages for request {msg_id} after its reply and idle status",
        )


class KernelTests(BarrierFlushMixin, jupyter_kernel_test.KernelTests):

    def execute_helper(self, code, *args, **kwargs):
        reply, output_msgs = super().execute_helper(code, *args, **kwargs)

        self.assert_request_completed(reply["parent_header"]["msg_id"])

        return reply, output_msgs

    kernel_name = "xr"
    language_name = "R"

    code_hello_world = "cat('hello, world')"
    code_stderr = "message('error')"

    completion_samples = [
        {"text": "rnorm(", "matches": {"n=", "mean=", "sd="}},
        {"text": "zzzz_xeusr_nonexistent_symbol_", "matches": set()},
        {"text": "library(uti", "matches": {"utils"}},
        {"text": "require(uti", "matches": {"utils"}},
    ]
    code_execute_result = [
        {"code": "6*7", "result": "[1] 42"},
        {"code": '"comm" %in% .xr.api.info()$capabilities', "result": "[1] TRUE"},
        {"code": "identical(View, utils::View)", "result": "[1] TRUE"},
    ]

    supported_history_operations = ("tail", "range", "search")
    # Matches one cell only, run several times: a pattern matches anywhere in a
    # cell, and other tests run cells that contain 6 then 7.
    code_history_pattern = "identical(View, utils*"
    code_display_data = [
        {"code": "plot(0)", "mime": "image/png"}, 
        {"code": "ggplot2::ggplot(iris, ggplot2::aes(Sepal.Length, Sepal.Width)) + ggplot2::geom_point()", "mime": "image/png"}, 
        {"code": ".xr.api.display_data(list('text/plain' = 'hi'))", "mime": "text/plain"},
        {"code": ".xr.api.display_data(list('text/html' = '<h1>hi</h1>'))", "mime": "text/html"},
    ]
    
    # code_page_something = "?cat"
    code_clear_output = ".xr.api.clear_output()"
    code_generate_error = "stop('ouch')"
    # Without a package that answers, inspection finds nothing: see
    # test_inspect_finds_nothing and test_code_request_handlers.
    
    complete_code_samples = ["fun()", "1 + 2", "a %>% b", "a |> b()", "a |> b(c = 1)"]
    incomplete_code_samples = ["fun(", "1 + "]
    invalid_code_samples = ["fun())", "a |> b", "a |> b(_)", "a |> b(c(_))"]

    @staticmethod
    def message_contents(messages, msg_type):
        return [
            msg["content"]
            for msg in messages
            if msg["msg_type"] == msg_type
        ]

    def assert_execution_lifecycle(self, reply, messages):
        self.assertGreaterEqual(len(messages), 2)

        states = [
            content["execution_state"]
            for content in self.message_contents(messages, "status")
        ]

        self.assertEqual(states, ["busy", "idle"])
        self.assertEqual(messages[0]["msg_type"], "status")
        self.assertEqual(messages[-1]["msg_type"], "status")

        for msg in messages:
            self.assertEqual(
                msg["parent_header"],
                reply["parent_header"],
            )

        self.assertIsInstance(reply["content"]["execution_count"], int)

    def test_protocol_execute_error(self):
        reply, messages = self.execute_request_helper(
            'stop("Protocol error")'
        )

        self.assert_execution_lifecycle(reply, messages)

        content = reply["content"]

        self.assertEqual(content["status"], "error")

        errors = [
            msg["content"]
            for msg in messages
            if msg["msg_type"] == "error"
        ]

        self.assertEqual(len(errors), 1)

        for field in ("ename", "evalue", "traceback"):
            self.assertIn(field, content)
            self.assertEqual(
                errors[0][field],
                content[field],
            )

        self.assertIsInstance(content["ename"], str)
        self.assertIsInstance(content["evalue"], str)
        self.assertIsInstance(content["traceback"], list)

        for frame in content["traceback"]:
            self.assertIsInstance(frame, str)

        self.assertFalse(
            any(
                msg["msg_type"] == "execute_result"
                for msg in messages
            )
        )

        self.assert_text_result("6L * 7L", "[1] 42")

    def test_native_repl_does_not_load_evaluate(self):

        self.assert_text_result('isNamespaceLoaded("evaluate")', "[1] FALSE")

    def test_result_without_irdisplay_or_repr(self):
        # Data frames are shown as print() shows them.
        reply, messages = self.execute_helper(code="""
            stopifnot(!isNamespaceLoaded("IRdisplay"), !isNamespaceLoaded("repr"))
            head(iris)
        """)

        self.assertEqual(reply["content"]["status"], "ok", reply["content"])
        results = self.message_contents(messages, "execute_result")
        self.assertEqual(len(results), 1)
        self.assertEqual(set(results[0]["data"]), {"text/plain"})
        self.assertIn("Sepal.Length", results[0]["data"]["text/plain"])

    def test_api_info_names_the_kernel_version(self):
        self.flush_channels()
        msg_id = self.kc.kernel_info()
        reply = self.kc.get_shell_msg(timeout=30)
        self.assertEqual(reply["parent_header"]["msg_id"], msg_id)
        version = reply["content"]["implementation_version"]
        self.flush_channels()

        reply, messages = self.execute_helper(code=".xr.api.info()$xeusr")
        self.assertEqual(reply["content"]["status"], "ok", reply["content"])
        results = self.message_contents(messages, "execute_result")
        self.assertEqual(
            results[0]["data"]["text/plain"], f'[1] "{version}"'
        )

    def test_htmlwidget_without_jupyter_htmlwidgets(self):
        reply, messages = self.execute_helper(code="""
            structure(list(), class = c("leaflet", "htmlwidget"))
        """)

        self.assertEqual(reply["content"]["status"], "ok", reply["content"])
        results = self.message_contents(messages, "execute_result")
        self.assertEqual(len(results), 1)
        self.assertIn(
            "jupyter.htmlwidgets", results[0]["data"]["text/plain"]
        )

    def test_htmlwidget_text_plain_capability(self):
        # hera's display() gets a widget's text through the text_plain
        # capability: the same text as the widget's value.
        # test_history, which runs before, leaves its output unread.
        self.flush_channels()
        reply, messages = self.execute_helper(code="""
            .xr.api.text_plain(structure(list(), class = c("leaflet", "htmlwidget")))
        """)

        self.assertEqual(reply["content"]["status"], "ok", reply["content"])
        results = self.message_contents(messages, "execute_result")
        self.assertEqual(len(results), 1)
        self.assertIn(
            "jupyter.htmlwidgets", results[0]["data"]["text/plain"]
        )

    def test_inspect_finds_nothing(self):
        self.flush_channels()

        code = "print"
        msg_id = self.kc.inspect(code, cursor_pos=len(code))

        while True:
            reply = self.kc.get_shell_msg(timeout=30)

            if reply["parent_header"].get("msg_id") == msg_id:
                break

        validate_message(reply, "inspect_reply", msg_id)
        self.assertEqual(reply["content"]["status"], "ok")
        self.assertFalse(reply["content"]["found"])

        # The request's busy and idle status messages.
        self.flush_channels()

    # Stream output (#240): consecutive console writes to one stream are
    # merged into fewer messages, without reordering output.

    def stream_messages(self, messages):
        return [m for m in messages if m["msg_type"] == "stream"]

    def test_stream_output_order(self):
        self.flush_channels()

        reply, messages = self.execute_helper(code="""
            for (i in 1:20) {
                cat("out", i, "\\n")
                message("err ", i)
                .xr.api.display_data(list("text/html" = paste0("<b>", i, "</b>")))
            }
        """)

        self.assertEqual(reply["content"]["status"], "ok")

        events = [
            (m["content"]["name"], m["content"]["text"])
            if m["msg_type"] == "stream"
            else ("display", m["content"]["data"]["text/html"])
            for m in messages
            if m["msg_type"] in ("stream", "display_data")
        ]

        expected = []
        for i in range(1, 21):
            expected += [
                ("stdout", f"out {i} \n"),
                ("stderr", f"err {i}\n"),
                ("display", f"<b>{i}</b>"),
            ]

        # Writes to one stream may arrive split or merged, but never
        # across another message.
        merged = []
        for kind, text in events:
            if merged and merged[-1][0] == kind and kind != "display":
                merged[-1] = (kind, merged[-1][1] + text)
            else:
                merged.append((kind, text))

        self.assertEqual(merged, expected)

    def test_stream_output_merged(self):
        self.flush_channels()

        reply, messages = self.execute_helper(
            code="for (i in seq_len(3000L)) print(i)"
        )

        self.assertEqual(reply["content"]["status"], "ok")

        streams = self.stream_messages(messages)

        self.assertEqual(
            "".join(m["content"]["text"] for m in streams),
            "".join(f"[1] {i}\n" for i in range(1, 3001)),
        )

        # Each print() writes three times: one message per write would
        # be 9000 messages.
        self.assertLess(len(streams), 1000)

    # file.show() writes the files to the cell's output (#251).
    def test_file_show(self):
        self.flush_channels()

        reply, messages = self.execute_helper(code="""
            f <- tempfile()
            writeLines(c("hello", "world"), f)
            file.show(f, header = "A header", delete.file = TRUE)
            cat("exists:", file.exists(f), "\\n")
        """)

        self.assertEqual(reply["content"]["status"], "ok")
        self.assertEqual(
            self.stream_text(messages, "stdout"),
            "A header\nhello\nworld\nexists: FALSE \n",
        )

    def test_stream_output_interrupted_loop(self):
        # #133: an endless loop printing as fast as it can, interrupted.

        # 2000 lines before the interrupt: 6000 console writes.
        reply, messages = self.execute_interrupt_helper("""
            for (i in seq_len(2000L)) print(i)
            cat("XEUSR_INTERRUPT_READY\\n")
            repeat print(1)
        """)

        self.assertEqual(reply["content"]["status"], "error")
        self.assertEqual(reply["content"]["ename"], "interrupt")
        self.assertLess(len(self.stream_messages(messages)), 1000)

        self.assert_text_result("6L * 7L", "[1] 42")

    def test_print_method_result(self):
        # #75: the text/plain of a cell's result is what print(), or show()
        # for an S4 object, writes, as in R's console, in the
        # execute_result rather than on stdout. Data frames and matrices
        # are printed by print(), not formatted by repr, which aligns their
        # columns differently.
        cases = [
            (
                "data frame",
                'data.frame(x = c(1.5, 22), y = c("a", "bb"))',
                "     x  y\n1  1.5  a\n2 22.0 bb",
            ),
            (
                "matrix",
                "matrix(c(1.5, 22, 333, 4), 2)",
                "     [,1] [,2]\n[1,]  1.5  333\n[2,] 22.0    4",
            ),
            (
                "S3 print()",
                """
                print.xeusr_printed <- function(x, ...) {
                    cat("<xeusr_printed: ", unclass(x), ">\\n", sep = "")
                    invisible(x)
                }
                format.xeusr_printed <- function(x, ...) "format() was used"
                structure(42L, class = "xeusr_printed")
                """,
                "<xeusr_printed: 42>",
            ),
            (
                "S4 show()",
                """
                setClass("XeusrShown", representation(value = "numeric"))
                setMethod("show", "XeusrShown", function(object) {
                    cat("<XeusrShown: ", object@value, ">\\n", sep = "")
                })
                new("XeusrShown", value = 42)
                """,
                "<XeusrShown: 42>",
            ),
        ]

        for name, code, expected in cases:
            with self.subTest(name):
                self.flush_channels()

                reply, messages = self.execute_helper(code=code)

                self.assertEqual(
                    reply["content"]["status"], "ok", reply["content"]
                )
                results = [
                    msg["content"]["data"]
                    for msg in messages
                    if msg["msg_type"] == "execute_result"
                ]
                self.assertEqual(results, [{"text/plain": expected}])
                self.assertEqual(self.stream_messages(messages), [])

        self.assert_execute_ok("""
            rm(print.xeusr_printed, format.xeusr_printed)
            removeMethod("show", "XeusrShown")
            removeClass("XeusrShown")
        """)

    def test_text_plain_without_pager(self):
        # Printing some values hands their text to file.show() (the listing
        # of data()), or opens a pager or a browser (help pages). Their
        # text/plain is captured instead, without overstrike.
        cases = [
            ("data() listing", 'data(package = "datasets")', "AirPassengers"),
            ("help page", "?mean", "Arithmetic Mean"),
        ]

        for name, code, expected in cases:
            with self.subTest(name):
                self.flush_channels()

                reply, messages = self.execute_helper(code=code)

                self.assertEqual(
                    reply["content"]["status"], "ok", reply["content"]
                )
                results = [
                    msg["content"]["data"]["text/plain"]
                    for msg in messages
                    if msg["msg_type"] == "execute_result"
                ]
                self.assertEqual(len(results), 1, results)
                self.assertIn(expected, results[0])
                self.assertNotIn("\b", results[0])
                self.assertEqual(self.stream_messages(messages), [])

    def test_protocol_render_error_fields(self):
        # An error raised while printing the result of a cell reaches the
        # reply through a different path from errors in the cell itself.
        # The reply and the error message must report the
        # error name as ename and its description as evalue.
        self.flush_channels()

        try:
            reply, messages = self.execute_helper(code="""
                print.xeusr_render_failure <- function(x, ...) {
                    stop("XEUSR_RENDER_FAILED")
                }
                structure(1, class = "xeusr_render_failure")
            """)
        finally:
            self.execute_comm_helper(
                "suppressWarnings(rm(print.xeusr_render_failure))"
            )

        self.assert_error_reply(
            reply, messages, "simpleError", "XEUSR_RENDER_FAILED"
        )

    def test_protocol_reply_after_internal_failure(self):
        # A failure outside R evaluation, here the runtime's render_value()
        # returning invalid JSON, must still end the request with
        # exactly one error reply and its idle status, in both REPLs,
        # and leave the kernel usable.
        self.execute_comm_helper(code="""
            local({
                ns <- .xr.runtime
                original <- get("render_value", envir = ns)
                assign("xeusr_render_value", original, envir = globalenv())
                assign(
                    "render_value",
                    function(obj) {
                        structure(
                            list(data = "{", metadata = "{}"),
                            class = "execution_result"
                        )
                    },
                    envir = ns
                )
            })
            invisible(NULL)
        """)

        try:
            reply, messages = self.execute_request_helper("42L")
        finally:
            self.execute_comm_helper(code="""
                assign("render_value", xeusr_render_value, envir = .xr.runtime)
                rm(xeusr_render_value)
                invisible(NULL)
            """)

        self.assert_execution_lifecycle(reply, messages)

        content = reply["content"]

        self.assertEqual(content["status"], "error", content)
        self.assertEqual(content["ename"], "REvaluationError")
        self.assertTrue(content["evalue"])

        errors = self.message_contents(messages, "error")

        self.assertEqual(len(errors), 1, errors)

        for key in ("ename", "evalue", "traceback"):
            self.assertEqual(errors[0][key], content[key])

        self.assertEqual(
            self.message_contents(messages, "execute_result"),
            [],
        )

        self.assert_text_result("6L * 7L", "42")

    def test_protocol_execute_success(self):
        reply, messages = self.execute_request_helper(
            "6L * 7L"
        )

        self.assert_execution_lifecycle(reply, messages)

        content = reply["content"]

        self.assertEqual(content["status"], "ok")

        inputs = [
            msg["content"]
            for msg in messages
            if msg["msg_type"] == "execute_input"
        ]

        results = [
            msg["content"]
            for msg in messages
            if msg["msg_type"] == "execute_result"
        ]

        errors = [
            msg
            for msg in messages
            if msg["msg_type"] == "error"
        ]

        self.assertEqual(len(inputs), 1)
        self.assertEqual(len(results), 1)
        self.assertEqual(errors, [])

        count = content["execution_count"]

        self.assertEqual(inputs[0]["execution_count"], count)
        self.assertEqual(results[0]["execution_count"], count)

        self.assertEqual(inputs[0]["code"], "6L * 7L")
        self.assertEqual(
            results[0]["data"]["text/plain"],
            "[1] 42",
        )

        self.assertEqual(messages[1]["msg_type"], "execute_input")

    def test_protocol_execution_count(self):
        counts = []

        for code in ("1L", "2L", 'stop("Error")', "3L"):
            reply, messages = self.execute_request_helper(code)

            self.assert_execution_lifecycle(reply, messages)

            count = reply["content"]["execution_count"]
            counts.append(count)

            inputs = [
                msg["content"]
                for msg in messages
                if msg["msg_type"] == "execute_input"
            ]

            self.assertEqual(len(inputs), 1)
            self.assertEqual(inputs[0]["execution_count"], count)

        self.assertEqual(
            counts,
            list(range(counts[0], counts[0] + 4)),
        )

    def test_protocol_silent_execution(self):
        code = """
            silent_execution_runs <- get0("silent_execution_runs", ifnotfound = 0L) + 1L
            cat("silent stdout")
            message("silent stderr")
            .xr.runtime$kernel_call(
                "xeusr_display_data", '{"text/plain":"silent display"}', "{}", "{}"
            )
            .xr.runtime$kernel_call(
                "xeusr_update_display_data", '{"text/plain":"silent update"}', "{}", "{}"
            )
            .xr.runtime$kernel_call("xeusr_clear_output", FALSE)
            42L
        """

        visible, messages = self.execute_request_helper(code)
        self.assert_execution_lifecycle(visible, messages)
        self.assertEqual(visible["content"]["status"], "ok")
        for msg_type in (
            "execute_input", "stream", "display_data", "update_display_data",
            "clear_output", "execute_result",
        ):
            self.assertTrue(self.message_contents(messages, msg_type), msg_type)

        count = visible["content"]["execution_count"]
        for source, status in ((code, "ok"), ('stop("silent error")', "error")):
            with self.subTest(status=status):
                reply, messages = self.execute_request_helper(source, silent=True)
                self.assert_execution_lifecycle(reply, messages)
                self.assertEqual(reply["content"]["status"], status)
                self.assertEqual(reply["content"]["execution_count"], count)
                self.assertEqual(
                    [msg["msg_type"] for msg in messages], ["status", "status"]
                )

        reply, messages = self.execute_request_helper("silent_execution_runs")
        self.assert_execution_lifecycle(reply, messages)
        self.assertEqual(reply["content"]["execution_count"], count + 1)
        results = self.message_contents(messages, "execute_result")
        self.assertEqual(len(results), 1)
        self.assertEqual(results[0]["data"]["text/plain"], "[1] 2")

    def test_kernel_log(self):
        # The kernel reads XEUS_R_LOG_FILE at each line, so a cell can send
        # the log to a file of its own.
        code = """
            log_file <- tempfile(fileext = ".log")
            old <- Sys.getenv("XEUS_R_LOG_FILE", NA)
            Sys.setenv(XEUS_R_LOG_FILE = log_file)
            options(xeusr.log_level = "info")
            written <- c(
                .xr.api.log("warning", c("first line", "second line")),
                .xr.api.log("info", "some info"),
                .xr.api.log("debug", "not written")
            )
            options(xeusr.log_level = NULL)
            if (is.na(old)) Sys.unsetenv("XEUS_R_LOG_FILE") else Sys.setenv(XEUS_R_LOG_FILE = old)
            cat(c(written, readLines(log_file)), sep = "\n")
        """

        reply, messages = self.execute_request_helper(code)
        self.assertEqual(reply["content"]["status"], "ok", reply["content"])

        streams = self.message_contents(messages, "stream")
        self.assertEqual([s["name"] for s in streams], ["stdout"])

        lines = "".join(s["text"] for s in streams).splitlines()
        self.assertEqual(lines[:3], ["TRUE", "TRUE", "FALSE"])
        self.assertEqual(len(lines), 6, lines)
        self.assertRegex(
            lines[3],
            r"^\[xeus-r \d{4}-\d\d-\d\dT\d\d:\d\d:\d\dZ WARNING\] first line$",
        )
        self.assertEqual(lines[4], "  second line")
        self.assertRegex(lines[5], r"^\[xeus-r \S+ INFO\] some info$")

    def test_protocol_user_expressions(self):
        code = "user_expressions_x <- 6L"
        expressions = {
            "value": "user_expressions_x * 7L",
            "invisible": "invisible(user_expressions_x)",
            "several": "a <- 1L; a + 1L",
            "error": 'stop("expression failed")',
            "parse": "1 +",
            "quiet": """
                cat("out")
                cat("err", file = stderr())
                message("message")
                warning("warning")
                .xr.api.display_data(list("text/plain" = "display"))
                .xr.api.clear_output()
                plot(1)
                "quiet"
            """,
        }

        reply, messages = self.execute_request_helper(
            code, user_expressions=expressions
        )
        self.assert_execution_lifecycle(reply, messages)

        # Nothing the expressions print, display or plot is published.
        self.assertEqual(
            [msg["msg_type"] for msg in messages],
            ["status", "execute_input", "status"],
        )

        content = reply["content"]
        self.assertEqual(content["status"], "ok")

        results = content["user_expressions"]
        self.assertEqual(set(results), set(expressions))

        for name, text in (
            ("value", "[1] 42"),
            ("invisible", "[1] 6"),
            ("several", "[1] 2"),
            ("quiet", '[1] "quiet"'),
        ):
            with self.subTest(name=name):
                self.assertEqual(results[name]["status"], "ok")
                self.assertEqual(results[name]["data"]["text/plain"], text)
                self.assertIsInstance(results[name]["metadata"], dict)

        for name in ("error", "parse"):
            with self.subTest(name=name):
                result = results[name]
                self.assertEqual(result["status"], "error")
                self.assertIsInstance(result["ename"], str)
                self.assertIsInstance(result["evalue"], str)
                self.assertIsInstance(result["traceback"], list)
                for line in result["traceback"]:
                    self.assertIsInstance(line, str)

        self.assertEqual(results["error"]["ename"], "simpleError")
        self.assertEqual(results["error"]["evalue"], "expression failed")

        # The plot does not show up in the next cell either.
        reply, messages = self.execute_request_helper("invisible(NULL)")
        self.assertEqual(reply["content"]["status"], "ok")
        self.assertEqual(self.message_contents(messages, "display_data"), [])

    def test_protocol_user_expressions_keys(self):
        # Any string is a key: R's names would not keep these.
        expressions = {"": "1L", "1": "2L", "a b": "3L", "1.1": "4L"}

        reply, messages = self.execute_request_helper(
            "invisible(NULL)", user_expressions=expressions
        )
        self.assertEqual(reply["content"]["status"], "ok")

        results = reply["content"]["user_expressions"]
        self.assertEqual(
            {name: result["data"]["text/plain"] for name, result in results.items()},
            {"": "[1] 1", "1": "[1] 2", "a b": "[1] 3", "1.1": "[1] 4"},
        )

    def test_protocol_user_expressions_invalid_utf8(self):
        # The reply is sent, although an error's message is not UTF-8.
        reply, _ = self.execute_request_helper(
            "invisible(NULL)",
            user_expressions={
                "error": "stop(errorCondition(rawToChar(as.raw(255))))",
                "value": "42L",
            },
            timeout=15,
        )
        self.assertEqual(reply["content"]["status"], "ok")

        results = reply["content"]["user_expressions"]
        self.assertEqual(results["error"]["status"], "error")
        self.assertEqual(results["error"]["evalue"], "\ufffd")
        self.assertEqual(results["value"]["data"]["text/plain"], "[1] 42")

    def test_protocol_user_expressions_without_input(self):
        # Even when the request allows input, an expression can't ask for
        # it: it gets an error, and the others are evaluated.
        reply, messages = self.execute_request_helper(
            "invisible(NULL)",
            allow_stdin=True,
            user_expressions={"input": 'readline("? ")', "value": "1L"},
            timeout=15,
        )
        self.assertEqual(reply["content"]["status"], "ok")
        self.assertEqual(
            [msg["msg_type"] for msg in messages],
            ["status", "execute_input", "status"],
        )

        results = reply["content"]["user_expressions"]
        self.assertEqual(results["input"]["status"], "error")
        self.assertEqual(results["input"]["ename"], "xeusr_input_unavailable")
        self.assertEqual(results["value"]["data"]["text/plain"], "[1] 1")

    def test_protocol_user_expressions_after_error(self):
        reply, messages = self.execute_request_helper(
            'stop("cell failed")',
            user_expressions={"ran": "user_expressions_ran <- TRUE"},
        )
        self.assert_execution_lifecycle(reply, messages)
        self.assertEqual(reply["content"]["status"], "error")

        # The expressions of a cell that failed are not evaluated.
        self.assert_text_result(
            'exists("user_expressions_ran")', "[1] FALSE"
        )

    def test_protocol_user_expressions_silent(self):
        reply, messages = self.execute_request_helper(
            "",
            silent=True,
            user_expressions={"value": "6L * 7L"},
        )
        self.assert_execution_lifecycle(reply, messages)
        self.assertEqual(
            [msg["msg_type"] for msg in messages], ["status", "status"]
        )

        result = reply["content"]["user_expressions"]["value"]
        self.assertEqual(result["status"], "ok")
        self.assertEqual(result["data"]["text/plain"], "[1] 42")

    def test_completion_empty_matches(self):
        self.flush_channels()

        code = "zzzz_xeusr_nonexistent_symbol_"
        msg_id = self.kc.complete(code, cursor_pos=len(code))

        while True:
            reply = self.kc.get_shell_msg(timeout=30)

            if reply["parent_header"].get("msg_id") == msg_id:
                break

        content = reply["content"]

        self.assertEqual(content["status"], "ok")
        self.assertEqual(content["matches"], [])

    def code_request(self, send, code, **kwargs):
        """Sends a complete_request or an inspect_request: its content."""
        self.flush_channels()
        msg_id = send(code, cursor_pos=len(code), **kwargs)

        while True:
            reply = self.kc.get_shell_msg(timeout=30)

            if reply["parent_header"].get("msg_id") == msg_id:
                break

        # The request publishes nothing: only its two status messages.
        messages = [
            msg["msg_type"]
            for msg in self.read_until_barrier()
            if msg["parent_header"].get("msg_id") == msg_id
        ]
        self.assertEqual(messages, ["status", "status"])
        validate_message(reply)
        self.assertEqual(reply["content"]["status"], "ok")

        return reply["content"]

    def test_code_request_handlers(self):
        self.flush_channels()
        self.execute_helper(
            code="""
                xeusr_cr_stop <- list(
                  .xr.api.on_complete_request(function(code, cursor_pos) {
                    print("printed")
                    if (code == "jump") invokeRestart("abort")
                    if (code == "é😀x") list(
                      matches = c("été", "x"),
                      cursor_start = cursor_pos - 1L,
                      cursor_end = cursor_pos,
                      metadata = list("_jupyter_types_experimental" = list(
                        list(text = "x", type = "variable")
                      ))
                    )
                  }),
                  .xr.api.on_inspect_request(
                    function(code, cursor_pos, detail_level) {
                      message("message")
                      list(data = list("text/plain" = paste(code, detail_level)))
                    }
                  )
                )
            """
        )

        try:
            content = self.code_request(self.kc.complete, "é😀x")
            self.assertEqual(content["matches"], ["été", "x"])
            self.assertEqual(content["cursor_start"], 2)
            self.assertEqual(content["cursor_end"], 3)
            self.assertEqual(
                content["metadata"]["_jupyter_types_experimental"],
                [{"text": "x", "type": "variable"}],
            )

            # Left to R's own completions, and after a jump too.
            content = self.code_request(self.kc.complete, "rnor")
            self.assertIn("rnorm", content["matches"])
            self.code_request(self.kc.complete, "jump")

            content = self.code_request(self.kc.inspect, "x", detail_level=1)
            self.assertTrue(content["found"])
            self.assertEqual(content["data"], {"text/plain": "x 1"})
        finally:
            self.flush_channels()
            self.execute_helper(code="for (f in xeusr_cr_stop) f()")

        self.assertFalse(self.code_request(self.kc.inspect, "x")["found"])

    def test_execution_error_recovery(self):
        self.flush_channels()

        for i in range(10):
            with self.subTest(iteration=i):
                reply, _ = self.execute_helper(
                    code="stop('xeusr recovery test')"
                )

                self.assertEqual(
                    reply["content"]["status"],
                    "error",
                    reply["content"],
                )

                self.execute_comm_helper(code="""
                    stopifnot(1L + 1L == 2L)
                    invisible(gc())
                """)

    def test_html_tags_without_hera(self):
        # htmltools tags are shown as their HTML source, as hera shows them
        # too, and the kernel says nothing more.
        # test_history, which runs before, leaves its output unread.
        self.flush_channels()
        reply, messages = self.execute_helper(
            code='if (!nzchar(system.file(package = "hera"))) htmltools::h1("hello")'
        )
        self.assertEqual(reply["content"]["status"], "ok", reply["content"])

        results = self.message_contents(messages, "execute_result")
        if not results:
            self.skipTest("hera is installed")
        self.assertEqual(len(results), 1)
        self.assertEqual(results[0]["data"], {"text/plain": "<h1>hello</h1>"})
        self.assertEqual(self.message_contents(messages, "stream"), [])

    @unittest.skipUnless(
        os.name == "nt",
        "xr.exe selects the UTF-8 code page on Windows only"
    )
    def test_windows_utf8_locale(self):
        # xr.exe's manifest selects UTF-8 as the active code page, so
        # that R runs in a UTF-8 locale, as with Rterm.exe and Rgui.exe.
        self.flush_channels()

        reply, messages = self.execute_helper(
            code='cat(l10n_info()[["UTF-8"]], Sys.getlocale("LC_CTYPE"))'
        )

        self.assertEqual(
            reply["content"]["status"], "ok", reply["content"]
        )

        output = "".join(
            msg["content"]["text"]
            for msg in messages
            if msg["msg_type"] == "stream"
            and msg["content"]["name"] == "stdout"
        )

        self.assertTrue(output.startswith("TRUE "), output)

    def test_unicode_source(self):
        self.flush_channels()

        reply, messages = self.execute_helper(
            code='cat(l10n_info()[["UTF-8"]])'
        )

        self.assertEqual(
            reply["content"]["status"], "ok", reply["content"]
        )

        output = "".join(
            msg["content"]["text"]
            for msg in messages
            if msg["msg_type"] == "stream"
            and msg["content"]["name"] == "stdout"
        )

        if output.strip() == "FALSE":
            self.skipTest(
                "evaluate does not preserve UTF-8 source "
                "in non-UTF-8 locales"
            )

        reply, _ = self.execute_helper(code="""
            local({
                x <- 'été 日本語 🌍'

                expected <- c(
                    233L, 116L, 233L, 32L, 26085L,
                    26412L, 35486L, 32L, 127757L
                )

                stopifnot(
                    identical(
                        utf8ToInt(enc2utf8(x)),
                        expected
                    )
                )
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

                .xr.runtime$kernel_call(
                    "xeusr_display_data", data, "{}", "{}"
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

                .xr.runtime$kernel_call(
                    "xeusr_display_data", data, "{}", "{}"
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

    def history_request_helper(self, timeout=30, **kwargs):
        self.flush_channels()

        deadline = monotonic() + timeout
        msg_id = self.kc.history(**kwargs)

        while True:
            remaining = deadline - monotonic()

            if remaining <= 0:
                raise TimeoutError(
                    f"Timeout waiting for history_request {msg_id}"
                )

            reply = self.kc.get_shell_msg(timeout=remaining)

            if reply["parent_header"].get("msg_id") == msg_id:
                break

        self.assertEqual(reply["msg_type"], "history_reply")
        self.assertEqual(reply["content"]["status"], "ok")

        return reply["content"]["history"]

    def test_r_history(self):
        # R's history has the cells of Jupyter's, and what timestamp() adds.
        self.execute_helper(code="xeusr_h <- 1 # HISTORY_R\nxeusr_h # HISTORY_R")
        self.execute_helper(code="2 # HISTORY_R disabled", store_history=False)
        self.execute_helper(code='timestamp("HISTORY_R stamp", quiet = TRUE)')
        self.execute_helper(code="3 # HISTORY_R")
        self.flush_channels()

        _, messages = self.execute_helper(code='history(pattern = "HISTORY_R")')
        text = "".join(
            content["text"]
            for content in self.message_contents(messages, "stream")
        )
        self.assertEqual(
            text.strip().splitlines(),
            [
                "xeusr_h <- 1 # HISTORY_R",
                "xeusr_h # HISTORY_R",
                "##------ HISTORY_R stamp ------##",
                'timestamp("HISTORY_R stamp", quiet = TRUE)',
                "3 # HISTORY_R",
            ],
        )

        self.execute_comm_helper(code="rm(xeusr_h)")

    def test_protocol_history(self):
        cases = [
            ("42L # HISTORY_SUCCESS", False, True, "ok"),
            ('stop("HISTORY_ERROR")', False, True, "error"),
            ("42L # HISTORY_DISABLED", False, False, "ok"),
            ("42L # HISTORY_SILENT", True, True, "ok"),
        ]
        expected_history = []
        previous_count = None

        for code, silent, store_history, status in cases:
            with self.subTest(code=code):
                reply, messages = self.execute_request_helper(
                    code,
                    silent=silent,
                    store_history=store_history,
                )

                self.assert_execution_lifecycle(reply, messages)
                self.assertEqual(reply["content"]["status"], status)
                count = reply["content"]["execution_count"]
                inputs = self.message_contents(messages, "execute_input")

                if silent:
                    self.assertEqual(inputs, [])
                    self.assertEqual(count, previous_count)
                else:
                    self.assertEqual(len(inputs), 1)
                    self.assertEqual(inputs[0]["code"], code)
                    self.assertEqual(inputs[0]["execution_count"], count)
                    if store_history:
                        if previous_count is not None:
                            self.assertEqual(count, previous_count + 1)
                        expected_history.append((count, code))

                previous_count = count

        history = self.history_request_helper(
            hist_access_type="tail", n=len(cases), raw=True, output=False
        )
        test_codes = {code for code, *_ in cases}
        self.assertEqual(
            [(count, code) for _, count, code in history if code in test_codes],
            expected_history,
        )

    def execute_request_helper(self, code, timeout=30, **kwargs):
        self.flush_channels()

        deadline = monotonic() + timeout
        msg_id = self.kc.execute(code, **kwargs)
        messages = []

        def remaining():
            duration = deadline - monotonic()

            if duration <= 0:
                raise TimeoutError(
                    f"Timeout waiting for execute_request {msg_id}"
                )

            return duration

        try:
            while True:
                msg = self.kc.get_iopub_msg(timeout=remaining())

                if msg["parent_header"].get("msg_id") != msg_id:
                    continue

                messages.append(msg)

                if (
                    msg["msg_type"] == "status"
                    and msg["content"]["execution_state"] == "idle"
                ):
                    break

            while True:
                reply = self.kc.get_shell_msg(timeout=remaining())

                if reply["parent_header"].get("msg_id") == msg_id:
                    break

        except (Empty, TimeoutError):
            print(f"\nTimeout waiting for request {msg_id}")

            for msg in messages:
                print(msg["msg_type"], msg["content"])

            raise

        self.assertEqual(reply["msg_type"], "execute_reply")
        self.assert_single_busy_idle(messages)
        self.assert_request_completed(msg_id)

        return reply, messages

    def assert_single_busy_idle(self, messages):
        states = [
            content["execution_state"]
            for content in self.message_contents(messages, "status")
        ]

        self.assertEqual(states, ["busy", "idle"])

    def execute_comm_helper(self, code):
        self.flush_channels()

        msg_id = self.kc.execute(code)
        messages = []

        while True:
            try:
                msg = self.kc.get_iopub_msg(timeout=30)
            except Empty:
                print(f"\nTimeout waiting for request {msg_id}")

                for received in messages:
                    print(
                        received["msg_type"],
                        received["content"],
                    )

                raise
            if msg["parent_header"].get("msg_id") != msg_id:
                continue

            messages.append(msg)

            if (
                msg["msg_type"] == "status"
                and msg["content"]["execution_state"] == "idle"
            ):
                break

        while True:
            reply = self.kc.get_shell_msg(timeout=30)

            if reply["parent_header"].get("msg_id") == msg_id:
                break

        self.assertEqual(
            reply["content"]["status"],
            "ok",
            reply["content"],
        )

        self.assert_single_busy_idle(messages)
        self.assert_request_completed(msg_id)

        return reply, messages

    def execute_interrupt_helper(
        self,
        code,
        timeout=30,
        marker="XEUSR_INTERRUPT_READY",
    ):
        self.flush_channels()

        msg_id = self.kc.execute(code)
        messages = []
        stdout = ""
        states = []
        interrupted = False
        deadline = monotonic() + timeout

        def remaining():
            duration = deadline - monotonic()

            if duration <= 0:
                raise TimeoutError(
                    f"Timeout waiting for request {msg_id}"
                )

            return duration

        while True:
            msg = self.kc.get_iopub_msg(timeout=remaining())

            if msg["parent_header"].get("msg_id") != msg_id:
                continue

            msg_type = msg["msg_type"]
            content = msg["content"]

            if msg_type == "status":
                states.append(content["execution_state"])

                if content["execution_state"] == "idle":
                    break

                continue

            if msg_type == "execute_input":
                continue

            messages.append(msg)

            if (
                msg_type == "stream"
                and content["name"] == "stdout"
                and not interrupted
            ):
                stdout += content["text"]

                if marker + "\n" in stdout:
                    self.km.interrupt_kernel()
                    interrupted = True

            if msg_type == "display_data" and not interrupted:
                data = content["data"]

                if data.get("text/plain") == marker:
                    self.km.interrupt_kernel()
                    interrupted = True
        while True:
            reply = self.kc.get_shell_msg(timeout=remaining())

            if reply["parent_header"].get("msg_id") == msg_id:
                break

        self.assertTrue(
            interrupted,
            "Execution completed without reaching interrupt marker",
        )

        self.assertEqual(reply["msg_type"], "execute_reply")
        self.assertEqual(states, ["busy", "idle"])
        self.assert_request_completed(msg_id)

        return reply, messages

    def send_comm_message(self, msg_type, content):
        msg = self.kc.session.msg(
            msg_type,
            content=content,
        )

        self.kc.shell_channel.send(msg)

        return msg["header"]["msg_id"]

    def test_native_rendering_interrupt(self):

        self.execute_comm_helper(code="""
            print.xeusr_interrupt_render <- function(x, ...) {
                .xr.runtime$kernel_call(
                    "xeusr_display_data",
                    '{"text/plain":"XEUSR_INTERRUPT_READY"}',
                    "{}",
                    "{}"
                )

                Sys.sleep(10)
                invisible(x)
            }
        """)

        try:
            reply, messages = self.execute_interrupt_helper("""
                structure(
                    42L,
                    class = "xeusr_interrupt_render"
                )
            """)

            content = self.assert_error_reply(
                reply,
                messages,
                "interrupt",
                "Interrupted",
            )

            self.assertEqual(content["traceback"], ["Interrupted"])
            trace = self.r_traceback()

            self.assertIn("Sys.sleep(10)", trace)
            self.assertIn("print.xeusr_interrupt_render", trace)

            self.assert_text_result("6L * 7L", "42")

        finally:
            self.execute_comm_helper(code="""
                rm(print.xeusr_interrupt_render)
            """)

    def test_parent_header(self):
        from uuid import uuid4

        # In a cell, the request is the cell's.
        self.flush_channels()
        msg_id = self.kc.execute("cat(.xr.api.parent_header()$msg_id)")
        self.get_non_kernel_info_reply()
        text = "".join(
            msg["content"]["text"]
            for msg in self.iopub_messages_until_idle(msg_id)
            if msg["msg_type"] == "stream"
        )
        self.assertEqual(text, msg_id)

        # In a comm's handlers, it is the comm message, which is the parent
        # of what they publish.
        self.execute_comm_helper(code="""
            cm <- .xr.api.comm_manager()
            report <- function() {
                header <- .xr.api.parent_header()
                cat(header$msg_type, header$msg_id)
            }
            cm$register_comm_target(
                "xeusr_parent_header",
                function(comm, request) {
                    report()
                    comm$on_message(function(message) {
                        report()
                        .xr.api.display_data(list("text/plain" = "shown"))
                    })
                }
            )
            invisible()
        """)
        comm_id = uuid4().hex
        for msg_type, content in [
            ("comm_open", {
                "comm_id": comm_id,
                "target_name": "xeusr_parent_header",
                "data": {},
            }),
            ("comm_msg", {"comm_id": comm_id, "data": {}}),
        ]:
            msg = self.kc.session.msg(msg_type, content)
            msg_id = msg["header"]["msg_id"]
            self.kc.shell_channel.send(msg)
            messages = self.iopub_messages_until_idle(msg_id)
            text = "".join(
                m["content"]["text"]
                for m in messages if m["msg_type"] == "stream"
            )
            self.assertEqual(text, f"{msg_type} {msg_id}")
        self.assertIn("display_data", [m["msg_type"] for m in messages])

        # A handler can publish as the output of a cell that ran, and what it
        # publishes before and after stays its own, also after an error.
        self.flush_channels()
        cell_id = self.kc.execute("""
            cell <- .xr.api.parent_header()
            cm$register_comm_target("xeusr_with_parent", function(comm, request) {
                cat("before")
                try(.xr.api.with_parent_header(cell, {
                    cat("inside")
                    stop("boom")
                }), silent = TRUE)
                cat("after")
            })
            invisible()
        """)
        self.get_non_kernel_info_reply()
        self.iopub_messages_until_idle(cell_id)
        msg = self.kc.session.msg("comm_open", {
            "comm_id": uuid4().hex,
            "target_name": "xeusr_with_parent",
            "data": {},
        })
        open_id = msg["header"]["msg_id"]
        self.kc.shell_channel.send(msg)
        texts = {cell_id: "", open_id: ""}
        while True:
            m = self.kc.get_iopub_msg(timeout=30)
            parent = m["parent_header"].get("msg_id")
            if m["msg_type"] == "stream":
                texts[parent] += m["content"]["text"]
            if (
                parent == open_id
                and m["content"].get("execution_state") == "idle"
            ):
                break
        self.assertEqual(texts, {cell_id: "inside", open_id: "beforeafter"})

        # The next cell is its own request again.
        self.flush_channels()
        msg_id = self.kc.execute(
            "stopifnot(.xr.api.parent_header()$msg_type == 'execute_request')"
        )
        reply = self.get_non_kernel_info_reply()
        self.assertEqual(reply["content"]["status"], "ok")

    # The messages published for a request, up to its idle status. Only
    # those whose parent is the request count.
    def iopub_messages_until_idle(self, msg_id):
        messages = []
        while True:
            msg = self.kc.get_iopub_msg(timeout=30)
            if msg["parent_header"].get("msg_id") != msg_id:
                continue
            if msg["msg_type"] == "status":
                if msg["content"]["execution_state"] == "idle":
                    return messages
                continue
            messages.append(msg)

    def test_comm_gc(self):
        self.flush_channels()

        reply, _ = self.execute_comm_helper(code="""
            cm <- .xr.api.comm_manager()
            comm <- cm$new_comm("xeusr_gc_test")
            comm_id <- comm$id
            comm$open()

            stopifnot(
                comm_id %in% names(cm$get_comm_info())
            )

            rm(comm)
            invisible(gc())
            invisible(gc())
        """)

        self.assertEqual(reply["content"]["status"], "ok")

        # A separate request ensures that the server has
        # crossed the deferred destruction boundary.
        reply, _ = self.execute_comm_helper(code="""
            stopifnot(
                !comm_id %in% names(cm$get_comm_info())
            )
        """)

        self.assertEqual(reply["content"]["status"], "ok")

    def test_comm_gc_stress(self):
        self.flush_channels()

        reply, _ = self.execute_comm_helper(code="""
            cm <- .xr.api.comm_manager()

            comm_ids <- vapply(seq_len(100), function(i) {
                comm <- cm$new_comm("xeusr_gc_stress")
                comm$open()
                comm$id
            }, character(1))

            invisible(gc())
            invisible(gc())
        """)

        self.assertEqual(reply["content"]["status"], "ok")

        reply, _ = self.execute_comm_helper(code="""
            info <- cm$get_comm_info()

            stopifnot(
                !any(comm_ids %in% names(info))
            )
        """)

        self.assertEqual(reply["content"]["status"], "ok")

    def test_comm_gc_in_callback(self):
        from uuid import uuid4

        comm_id = uuid4().hex
        target_name = "xeusr_gc_callback_test"

        self.execute_comm_helper(code="""
            cm <- .xr.api.comm_manager()
            callback_called <- FALSE

            gc_message_handler <- function(msg) {
                callback_called <<- TRUE

                rm("active_comm", envir = .GlobalEnv)
                invisible(gc())
                invisible(gc())
            }

            cm$register_comm_target(
                "xeusr_gc_callback_test",
                function(comm, request) {
                    active_comm <<- comm
                    comm$on_message(gc_message_handler)
                }
            )
        """)

        self.send_comm_message("comm_open", {
            "comm_id": comm_id,
            "target_name": target_name,
            "data": {},
        })

        self.execute_comm_helper(code=f"""
            stopifnot(
                exists("active_comm", envir = .GlobalEnv),
                "{comm_id}" %in% names(cm$get_comm_info())
            )
        """)

        self.send_comm_message("comm_msg", {
            "comm_id": comm_id,
            "data": {},
        })

        self.execute_comm_helper(code=f"""
            stopifnot(callback_called)
            stopifnot(!exists("active_comm", envir = .GlobalEnv))

            stopifnot(
                !"{comm_id}" %in% names(cm$get_comm_info())
            )

            cm$unregister_comm_target("{target_name}")

            stopifnot(20 + 22 == 42)
        """)

    def test_comm_close_from_r(self):
        reply, messages = self.execute_comm_helper(code="""
            cm <- .xr.api.comm_manager()
            comm <- cm$new_comm("xeusr_close_test")
            comm_id <- comm$id

            comm$open()
            comm$send()
            comm$close()
        """)

        comm_messages = [
            msg for msg in messages
            if msg["msg_type"] in ("comm_open", "comm_msg", "comm_close")
        ]

        self.assertEqual(
            [msg["msg_type"] for msg in comm_messages],
            ["comm_open", "comm_msg", "comm_close"],
        )

        # Without data, each message has {}, as the messaging protocol
        # has it: clients such as nbclient read data as an object.
        for msg in comm_messages:
            self.assertEqual(msg["content"]["data"], {})

        self.assertEqual(
            comm_messages[0]["content"]["comm_id"],
            comm_messages[1]["content"]["comm_id"],
        )

        self.execute_comm_helper(code="""
            rm(comm)
            invisible(gc())
            invisible(gc())
        """)

        self.execute_comm_helper(code="""
            stopifnot(!comm_id %in% names(cm$get_comm_info()))
            stopifnot(20 + 22 == 42)
        """)

    def test_comm_message_numbers(self):
        reply, messages = self.execute_comm_helper(code="""
            comm <- .xr.api.comm_manager()$new_comm("xeusr_numbers_test")
            comm$open(data = list(x = pi, v = c(1, NA, NaN, Inf)))
            comm$close()
            rm(comm)
        """)

        self.assertEqual(reply["content"]["status"], "ok")

        opened = [
            msg for msg in messages if msg["msg_type"] == "comm_open"
        ]

        self.assertEqual(len(opened), 1)

        data = opened[0]["content"]["data"]

        self.assertAlmostEqual(data["x"], math.pi, places=13)
        self.assertEqual(data["v"], [1, None, None, None])

    def test_comm_close_from_frontend(self):
        from uuid import uuid4

        comm_id = uuid4().hex
        target_name = "xeusr_frontend_close_test"

        self.execute_comm_helper(code=f"""
            cm <- .xr.api.comm_manager()
            close_called <- FALSE

            close_handler <- function(msg) {{
                close_called <<- TRUE
            }}

            cm$register_comm_target(
                "{target_name}",
                function(comm, request) {{
                    active_comm <<- comm
                    comm$on_close(close_handler)
                }}
            )
        """)

        self.send_comm_message("comm_open", {
            "comm_id": comm_id,
            "target_name": target_name,
            "data": {},
        })

        self.execute_comm_helper(code=f"""
            stopifnot(
                "{comm_id}" %in% names(cm$get_comm_info())
            )
        """)

        self.send_comm_message("comm_close", {
            "comm_id": comm_id,
            "data": {},
        })

        self.execute_comm_helper(code=f"""
            stopifnot(close_called)

            stopifnot(
                !"{comm_id}" %in% names(cm$get_comm_info())
            )

            rm(active_comm)
            invisible(gc())
            invisible(gc())

            cm$unregister_comm_target("{target_name}")
        """)

    def test_frontend_capabilities(self):
        # A frontend announces what it supports over a comm to a target the
        # kernel registers at startup, before any package is loaded.
        from uuid import uuid4

        comm_id = uuid4().hex

        self.execute_comm_helper(code="""
            xeusr_announced <- character()
            xeusr_stop <- .xr.api.frontend_on_announce(
                function(capabilities, connection) {
                    xeusr_announced <<- c(xeusr_announced, names(capabilities))
                }
            )
        """)

        self.send_comm_message("comm_open", {
            "comm_id": comm_id,
            "target_name": "r-jupyter.frontend-capabilities",
            "data": {
                "version": 1,
                "capabilities": {"r-jupyter.statusbar": {"protocols": [1]}},
            },
        })

        self.execute_comm_helper(code=f"""
            stopifnot(
                identical(xeusr_announced, "r-jupyter.statusbar"),
                identical(
                    .xr.api.frontend_capabilities()[["{comm_id}"]],
                    list(`r-jupyter.statusbar` = list(protocols = 1L))
                )
            )
            # The kernel keeps the comm: no R code holds it.
            invisible(gc())
        """)

        self.send_comm_message("comm_msg", {
            "comm_id": comm_id,
            "data": {
                "method": "update",
                "capabilities": {"r-jupyter.notifications": {"protocols": [1, 2]}},
            },
        })

        self.execute_comm_helper(code=f"""
            stopifnot(
                identical(
                    xeusr_announced,
                    c("r-jupyter.statusbar", "r-jupyter.notifications")
                ),
                identical(
                    .xr.api.frontend_capabilities()[["{comm_id}"]],
                    list(`r-jupyter.notifications` = list(protocols = 1:2))
                )
            )
            invisible(gc())
        """)

        self.send_comm_message("comm_close", {
            "comm_id": comm_id,
            "data": {},
        })

        self.execute_comm_helper(code=f"""
            stopifnot(
                !"{comm_id}" %in% names(.xr.api.frontend_capabilities())
            )
            xeusr_stop()
            rm(xeusr_announced, xeusr_stop)
        """)

    def comm_messages(self, messages):
        return [
            msg for msg in messages
            if msg["msg_type"] in ("comm_open", "comm_msg", "comm_close")
        ]

    def kernel_comm_info(self, target_name):
        msg_id = self.kc.comm_info(target_name)

        while True:
            reply = self.kc.get_shell_msg(timeout=30)

            if reply["parent_header"].get("msg_id") == msg_id:
                return reply["content"]["comms"]

    def test_comm_closed_by_r_stays_closed(self):
        target_name = "xeusr_closed_by_r_test"

        reply, messages = self.execute_comm_helper(code=f"""
            cm <- .xr.api.comm_manager()
            comm <- cm$new_comm("{target_name}")

            comm$open()
            comm$close()

            stopifnot(!comm$id %in% names(cm$get_comm_info()))

            send_failed <- tryCatch(
                {{ comm$send(list(a = 1)); FALSE }},
                xeusr_comm_closed = function(e) TRUE
            )
            stopifnot(send_failed)

            comm$close()
        """)

        self.assertEqual(reply["content"]["status"], "ok")

        comm_messages = self.comm_messages(messages)

        self.assertEqual(
            [msg["msg_type"] for msg in comm_messages],
            ["comm_open", "comm_close"],
        )

        comm_id = comm_messages[0]["content"]["comm_id"]

        self.assertNotIn(comm_id, self.kernel_comm_info(target_name))

        self.execute_comm_helper(code="""
            rm(comm)
            invisible(gc())
        """)

    def test_comm_closed_by_frontend_stays_closed(self):
        target_name = "xeusr_closed_by_frontend_test"

        reply, messages = self.execute_comm_helper(code=f"""
            cm <- .xr.api.comm_manager()
            comm <- cm$new_comm("{target_name}")
            comm$open()
        """)

        self.assertEqual(reply["content"]["status"], "ok")

        comm_id = self.comm_messages(messages)[0]["content"]["comm_id"]

        self.assertIn(comm_id, self.kernel_comm_info(target_name))

        self.send_comm_message("comm_close", {
            "comm_id": comm_id,
            "data": {},
        })

        reply, messages = self.execute_comm_helper(code="""
            stopifnot(!comm$id %in% names(cm$get_comm_info()))

            send_failed <- tryCatch(
                { comm$send(list(a = 1)); FALSE },
                xeusr_comm_closed = function(e) TRUE
            )
            stopifnot(send_failed)

            comm$close()

            rm(comm)
            invisible(gc())
        """)

        self.assertEqual(reply["content"]["status"], "ok")
        self.assertEqual(self.comm_messages(messages), [])
        self.assertNotIn(comm_id, self.kernel_comm_info(target_name))

    def test_comm_handler_replacement(self):
        from uuid import uuid4

        comm_id = uuid4().hex
        target_name = "xeusr_handler_replacement_test"

        self.execute_comm_helper(code=f"""
            cm <- .xr.api.comm_manager()
            events <- character()

            cm$register_comm_target(
                "{target_name}",
                function(comm, request) {{
                    active_comm <<- comm

                    comm$on_message(function(msg) {{
                        events <<- c(events, "first")
                    }})
                }}
            )
        """)

        self.send_comm_message("comm_open", {
            "comm_id": comm_id,
            "target_name": target_name,
            "data": {},
        })

        self.execute_comm_helper(code="""
            stopifnot(exists("active_comm"))
        """)

        self.send_comm_message("comm_msg", {
            "comm_id": comm_id,
            "data": {},
        })

        self.execute_comm_helper(code="""
            stopifnot(identical(events, "first"))

            active_comm$on_message(function(msg) {
                events <<- c(events, "second")
            })

            invisible(gc())
            invisible(gc())
        """)

        self.send_comm_message("comm_msg", {
            "comm_id": comm_id,
            "data": {},
        })

        self.execute_comm_helper(code=f"""
            stopifnot(
                identical(events, c("first", "second"))
            )

            active_comm$close()
            rm(active_comm)
            invisible(gc())
            invisible(gc())
        """)

        self.execute_comm_helper(code=f"""
            stopifnot(
                !"{comm_id}" %in% names(cm$get_comm_info())
            )

            cm$unregister_comm_target("{target_name}")
        """)

    def test_comm_target_unregister(self):
        from uuid import uuid4

        target_name = "xeusr_target_unregister_test"
        comm_id = uuid4().hex

        self.execute_comm_helper(code=f"""
            cm <- .xr.api.comm_manager()

            cm$register_comm_target(
                "{target_name}",
                function(comm, request) {{
                    active_comm <<- comm
                }}
            )
        """)

        self.send_comm_message("comm_open", {
            "comm_id": comm_id,
            "target_name": target_name,
            "data": {},
        })

        self.execute_comm_helper(code=f"""
            stopifnot(
                "{comm_id}" %in% names(cm$get_comm_info())
            )

            cm$unregister_comm_target("{target_name}")

            stopifnot(
                "{comm_id}" %in% names(cm$get_comm_info())
            )

            active_comm$send()

            active_comm$close()
            rm(active_comm)
            invisible(gc())
            invisible(gc())
        """)

        self.execute_comm_helper(code=f"""
            stopifnot(
                !"{comm_id}" %in% names(cm$get_comm_info())
            )

            stopifnot(20 + 22 == 42)
        """)

    def test_comm_target_unregister_in_callback(self):
        from uuid import uuid4

        target_name = "xeusr_target_unregister_callback_test"
        comm_id = uuid4().hex
        rejected_id = uuid4().hex

        self.execute_comm_helper(code=f"""
            cm <- .xr.api.comm_manager()
            callback_count <- 0L

            cm$register_comm_target(
                "{target_name}",
                function(comm, request) {{
                    callback_count <<- callback_count + 1L
                    active_comm <<- comm

                    cm$unregister_comm_target("{target_name}")
                }}
            )
        """)

        # First comm: accepted, callback unregisters the target.
        self.send_comm_message("comm_open", {
            "comm_id": comm_id,
            "target_name": target_name,
            "data": {},
        })

        self.execute_comm_helper(code=f"""
            stopifnot(callback_count == 1L)

            stopifnot(
                "{comm_id}" %in% names(cm$get_comm_info())
            )
        """)

        self.send_comm_message("comm_open", {
            "comm_id": rejected_id,
            "target_name": target_name,
            "data": {},
        })

        while True:
            msg = self.kc.get_iopub_msg(timeout=30)

            if (
                msg["msg_type"] == "comm_close"
                and msg["content"]["comm_id"] == rejected_id
            ):
                break

        self.execute_comm_helper(code=f"""
            stopifnot(callback_count == 1L)

            stopifnot(
                !"{rejected_id}" %in% names(cm$get_comm_info())
            )

            active_comm$close()
            rm(active_comm)
            invisible(gc())
            invisible(gc())
        """)

        self.execute_comm_helper(code=f"""
            stopifnot(
                !"{comm_id}" %in% names(cm$get_comm_info())
            )
        """)

    def test_comm_target_reregister(self):
        from uuid import uuid4

        target_name = "xeusr_target_reregister_test"
        first_id = uuid4().hex
        second_id = uuid4().hex

        self.execute_comm_helper(code=f"""
            cm <- .xr.api.comm_manager()
            events <- character()

            cm$register_comm_target(
                "{target_name}",
                function(comm, request) {{
                    events <<- c(events, "first")
                    first_comm <<- comm
                }}
            )
        """)

        self.send_comm_message("comm_open", {
            "comm_id": first_id,
            "target_name": target_name,
            "data": {},
        })

        self.execute_comm_helper(code=f"""
            stopifnot(identical(events, "first"))

            cm$unregister_comm_target("{target_name}")

            cm$register_comm_target(
                "{target_name}",
                function(comm, request) {{
                    events <<- c(events, "second")
                    second_comm <<- comm
                }}
            )
        """)

        self.send_comm_message("comm_open", {
            "comm_id": second_id,
            "target_name": target_name,
            "data": {},
        })

        self.execute_comm_helper(code=f"""
            stopifnot(
                identical(events, c("first", "second"))
            )

            stopifnot(
                all(
                    c("{first_id}", "{second_id}") %in%
                        names(cm$get_comm_info())
                )
            )

            first_comm$close()
            second_comm$close()

            rm(first_comm, second_comm)
            invisible(gc())
            invisible(gc())

            cm$unregister_comm_target("{target_name}")
        """)

        self.execute_comm_helper(code=f"""
            stopifnot(
                !any(
                    c("{first_id}", "{second_id}") %in%
                        names(cm$get_comm_info())
                )
            )
        """)

    def test_comm_target_reregister_from_r(self):
        target_name = "xeusr_target_reregister_from_r_test"

        self.execute_comm_helper(code=f"""
            cm <- .xr.api.comm_manager()

            first_comm <- cm$new_comm("{target_name}")
            first_id <- first_comm$id
            first_comm$open()

            cm$unregister_comm_target("{target_name}")

            stopifnot(
                is.null(cm$target_callback("{target_name}"))
            )

            # Implicitly re-register the target.
            second_comm <- cm$new_comm("{target_name}")
            second_id <- second_comm$id
            second_comm$open()

            stopifnot(
                is.function(cm$target_callback("{target_name}")),
                first_id != second_id,
                all(
                    c(first_id, second_id) %in%
                        names(cm$get_comm_info())
                )
            )

            first_comm$close()
            second_comm$close()

            cm$unregister_comm_target("{target_name}")

            rm(first_comm, second_comm)
            invisible(gc())
            invisible(gc())
        """)

        self.execute_comm_helper(code="""
            stopifnot(
                !any(
                    c(first_id, second_id) %in%
                        names(cm$get_comm_info())
                )
            )
        """)

    def test_native_exception_boundary(self):
        self.execute_comm_helper(code="""
            err <- tryCatch(
                .xr.runtime$kernel_call(
                    "xeusr_display_data",
                    "invalid JSON",
                    "{}",
                    "{}"
                ),
                error = identity
            )

            stopifnot(inherits(err, "error"))
            stopifnot(grepl("parse error", conditionMessage(err)))
        """)

        # Verify that subsequent requests still work.
        self.execute_comm_helper(code="""
            stopifnot(1L + 1L == 2L)
        """)

    def test_comm_target_reregister_in_callback(self):
        from uuid import uuid4

        target_name = "xeusr_target_reregister_in_callback"
        first_id = uuid4().hex
        second_id = uuid4().hex

        self.execute_comm_helper(code=f"""
            cm <- .xr.api.comm_manager()
            events <- character()

            cm$register_comm_target(
                "{target_name}",
                function(comm, request) {{
                    events <<- c(events, "first")
                    first_comm <<- comm

                    cm$register_comm_target(
                        "{target_name}",
                        function(comm, request) {{
                            events <<- c(events, "second")
                            second_comm <<- comm
                        }}
                    )

                    events <<- c(events, "first_done")
                }}
            )
        """)

        self.send_comm_message("comm_open", {
            "comm_id": first_id,
            "target_name": target_name,
            "data": {},
        })

        self.execute_comm_helper(code="""
            stopifnot(
                identical(events, c("first", "first_done"))
            )
        """)

        self.send_comm_message("comm_open", {
            "comm_id": second_id,
            "target_name": target_name,
            "data": {},
        })

        self.execute_comm_helper(code=f"""
            stopifnot(
                identical(
                    events,
                    c("first", "first_done", "second")
                ),
                all(
                    c("{first_id}", "{second_id}") %in%
                        names(cm$get_comm_info())
                )
            )

            first_comm$close()
            second_comm$close()

            cm$unregister_comm_target("{target_name}")

            rm(first_comm, second_comm)
            invisible(gc())
            invisible(gc())
        """)

        self.execute_comm_helper(code=f"""
            stopifnot(
                !any(
                    c("{first_id}", "{second_id}") %in%
                        names(cm$get_comm_info())
                )
            )
        """)

    def assert_native_error(self, code, ename, evalue):
        self.flush_channels()

        reply, messages = self.execute_helper(code=code)

        return self.assert_error_reply(
            reply, messages, ename, evalue
        )

    def assert_error_reply(self, reply, messages, ename, evalue):
        content = reply["content"]

        self.assertEqual(content["status"], "error", content)
        self.assertEqual(content["ename"], ename)
        self.assertEqual(content["evalue"], evalue)

        errors = [
            msg["content"]
            for msg in messages
            if msg["msg_type"] == "error"
        ]

        self.assertEqual(len(errors), 1, errors)

        for key in ("ename", "evalue", "traceback"):
            self.assertEqual(errors[0][key], content[key])

        # The error is the cell's last output: no backtrace follows it.
        types = [msg["msg_type"] for msg in messages]
        self.assertNotIn("display_data", types[types.index("error") + 1:], types)

        return content

    def r_traceback(self):
        # What R's traceback() prints for the last error.
        _, messages = self.execute_comm_helper(code="traceback()")

        return "".join(
            msg["content"]["text"]
            for msg in messages
            if msg["msg_type"] == "stream"
            and msg["content"]["name"] == "stdout"
        )

    def assert_text_result(self, code, expected):
        self.flush_channels()

        reply, messages = self.execute_helper(code=code)

        self.assertEqual(
            reply["content"]["status"],
            "ok",
            reply["content"],
        )

        results = [
            msg["content"]["data"]["text/plain"]
            for msg in messages
            if msg["msg_type"] == "execute_result"
            and "text/plain" in msg["content"]["data"]
        ]

        self.assertEqual(len(results), 1, results)
        self.assertIn(expected, results[0])

        return results[0]

    def assert_execute_ok(self, code):
        self.flush_channels()

        reply, messages = self.execute_helper(code=code)

        self.assertEqual(
            reply["content"]["status"],
            "ok",
            reply["content"],
        )

        return messages

    def test_clear_workspace(self):
        # Clearing the global environment must not remove state the
        # kernel needs to run the next cells.
        self.assert_text_result("1 + 1", "2")

        self.assert_execute_ok("rm(list = ls(all.names = TRUE))")

        self.assert_text_result("1 + 2", "3")
        self.assert_text_result("2 + 2", "4")

    def test_remove_task_callbacks(self):
        # Removing the kernel's task callback must break neither the
        # cell that removes it nor the next ones.
        self.assert_text_result("1 + 1", "2")

        self.assert_execute_ok(
            "removeTaskCallback('xeus_r_repl_completion')"
        )

        self.assert_text_result("1 + 2", "3")

        self.assert_text_result(
            "invisible(removeTaskCallback('xeus_r_repl_completion'))\n"
            "2 + 2",
            "4",
        )

        self.assert_text_result("2 + 3", "5")

    def test_native_interrupt(self):

        reply, messages = self.execute_interrupt_helper("""
            local({
                xeusr_interrupt_wait <- function() {
                    cat("XEUSR_INTERRUPT_READY\\n")
                    Sys.sleep(10)
                }

                xeusr_interrupt_wait()
            })
        """)

        content = self.assert_error_reply(
            reply,
            messages,
            "interrupt",
            "Interrupted",
        )

        self.assertEqual(content["traceback"], ["Interrupted"])
        trace = self.r_traceback()

        self.assertIn("Sys.sleep(10)", trace)
        self.assertIn("xeusr_interrupt_wait()", trace)

        self.assert_text_result("6L * 7L", "42")

    def test_native_interrupt_recovery(self):

        reply, messages = self.execute_interrupt_helper("""
            tryCatch(
                {
                    cat("XEUSR_INTERRUPT_READY\\n")
                    Sys.sleep(10)
                    0L
                },
                interrupt = function(cnd) 42L
            )
        """)

        self.assertEqual(
            reply["content"]["status"],
            "ok",
            reply["content"],
        )

        errors = [
            msg for msg in messages
            if msg["msg_type"] == "error"
        ]

        self.assertEqual(errors, [])

        results = [
            msg["content"]["data"]["text/plain"]
            for msg in messages
            if msg["msg_type"] == "execute_result"
        ]

        self.assertEqual(results, ["[1] 42"])

        self.assert_text_result("6L * 7L", "42")

    def test_native_interrupt_resume(self):

        reply, messages = self.execute_interrupt_helper("""
            local({
                resumed <- FALSE

                withCallingHandlers(
                    {
                        cat("XEUSR_INTERRUPT_READY\\n")

                        # Poll until the interrupt handler has run and
                        # resumed, for at most 10 s.
                        deadline <- Sys.time() + 10
                        while (!resumed && Sys.time() < deadline) {
                            Sys.sleep(0.05)
                        }
                    },
                    interrupt = function(cnd) {
                        resumed <<- TRUE
                        invokeRestart("resume")
                    }
                )

                stopifnot(resumed)

                42L
            })
        """)

        self.assertEqual(
            reply["content"]["status"],
            "ok",
            reply["content"],
        )

        errors = [
            msg for msg in messages
            if msg["msg_type"] == "error"
        ]

        self.assertEqual(errors, [])

        results = [
            msg["content"]["data"]["text/plain"]
            for msg in messages
            if msg["msg_type"] == "execute_result"
        ]

        self.assertEqual(results, ["[1] 42"])

    def test_native_interrupt_nonfatal(self):

        self.assert_text_result("""
            {
                signalCondition(
                    structure(
                        list(),
                        class = c("interrupt", "condition")
                    )
                )

                42L
            }
        """, "42")

    def test_native_interrupt_stale_condition(self):

        self.assert_text_result("""
            {
                signalCondition(
                    structure(
                        list(),
                        class = c("interrupt", "condition")
                    )
                )

                42L
            }
        """, "42")

        content = self.assert_native_error(
            'invokeRestart("abort")',
            "REvaluationError",
            "R evaluation aborted",
        )

        self.assertEqual(content["traceback"], [])

        self.assert_native_error(
            'stop("Ordinary error")',
            "simpleError",
            "Ordinary error",
        )

        self.assert_text_result("6L * 7L", "42")

    def test_native_autoprint_interrupt(self):

        self.execute_comm_helper(code="""
            print.xeusr_interrupt_print <- function(x, ...) {
                cat("XEUSR_INTERRUPT_READY\\n")
                Sys.sleep(10)
                invisible(x)
            }
        """)

        try:
            reply, messages = self.execute_interrupt_helper("""
                # Not the cell's last value, so R prints it.
                structure(
                    42L,
                    class = "xeusr_interrupt_print"
                )
                invisible(NULL)
            """)

            content = self.assert_error_reply(
                reply,
                messages,
                "interrupt",
                "Interrupted",
            )

            self.assertEqual(content["traceback"], ["Interrupted"])
            trace = self.r_traceback()

            self.assertIn("Sys.sleep(10)", trace)
            self.assertIn("print.xeusr_interrupt_print", trace)

            self.assert_text_result("6L * 7L", "42")

        finally:
            self.execute_comm_helper(code="""
                rm(print.xeusr_interrupt_print)
            """)

    def test_last_value_is_the_execute_result(self):
        # jupyter.rich_display is gone before 1.0.0: setting it changes
        # nothing, and the last value is the execute_result.
        self.assert_text_result(
            ".xr.api.cell_options(jupyter.rich_display = FALSE)\n6L * 7L",
            "42",
        )

    def test_native_rendering_error(self):

        self.execute_comm_helper(code="""
            print.xeusr_render_error <- function(x, ...) {
                stop("Intentional rendering error")
            }

            xeusr_render_object <- structure(
                42L,
                class = "xeusr_render_error"
            )
        """)

        content = self.assert_native_error(
            """
            xeusr_render_object
            """,
            "simpleError",
            "Intentional rendering error",
        )

        self.assertEqual(
            content["traceback"],
            ["Error in print.xeusr_render_error(x) : Intentional rendering error"],
        )
        trace = self.r_traceback()

        self.assertIn("print.xeusr_render_error(x)", trace)
        self.assertIn('stop("Intentional rendering error")', trace)

        self.execute_comm_helper(code="""
            rm(print.xeusr_render_error, xeusr_render_object)
        """)

    def test_native_rendering_custom_condition(self):

        self.execute_comm_helper(code="""
            print.xeusr_custom_render <- function(x, ...) {
                stop(errorCondition(
                    "Custom rendering failure",
                    class = "xeusr_rendering_error"
                ))
            }

            xeusr_custom_object <- structure(
                42L,
                class = "xeusr_custom_render"
            )
        """)

        content = self.assert_native_error(
            """
            xeusr_custom_object
            """,
            "xeusr_rendering_error",
            "Custom rendering failure",
        )

        self.assertEqual(
            content["traceback"], ["Error: Custom rendering failure"]
        )

        _, messages = self.execute_comm_helper(code="""
            traceback()
        """)

        output = "".join(
            msg["content"]["text"]
            for msg in messages
            if msg["msg_type"] == "stream"
            and msg["content"]["name"] == "stdout"
        )

        # R's traceback() still lists every frame.
        self.assertIn("print.xeusr_custom_render", output)

        self.execute_comm_helper(code="""
            rm(print.xeusr_custom_render, xeusr_custom_object)
        """)

    def test_native_rendering_nonfatal_condition(self):

        self.execute_comm_helper(code="""
            print.xeusr_nonfatal_render <- function(x, ...) {
                signalCondition(simpleError(
                    "Nonfatal rendering condition"
                ))

                cat("Successfully rendered")
            }

            xeusr_nonfatal_object <- structure(
                42L,
                class = "xeusr_nonfatal_render"
            )
        """)

        self.assert_text_result(
            """
            xeusr_nonfatal_object
            """,
            "Successfully rendered",
        )

        self.execute_comm_helper(code="""
            stopifnot(
                identical(.Last.value, xeusr_nonfatal_object)
            )

            rm(print.xeusr_nonfatal_render, xeusr_nonfatal_object)
        """)

    def test_native_rendering_error_recovery(self):

        self.execute_comm_helper(code="""
            print.xeusr_recovery_render <- function(x, ...) {
                stop("Rendering recovery test")
            }

            xeusr_recovery_object <- structure(
                42L,
                class = "xeusr_recovery_render"
            )
        """)

        for i in range(10):
            with self.subTest(iteration=i):
                self.assert_native_error(
                    """
                    xeusr_recovery_object
                    """,
                    "simpleError",
                    "Rendering recovery test",
                )

                self.execute_comm_helper(code="""
                    invisible(gc())
                    stopifnot(6L * 7L == 42L)
                """)

                self.assert_text_result(
                    """
                    42L
                    """,
                    "[1] 42",
                )

        self.execute_comm_helper(code="""
            rm(print.xeusr_recovery_render, xeusr_recovery_object)
        """)

    def test_native_rendering_language_objects(self):

        cases = [
            (
                "quote(stop('must not execute'))",
                "must not execute",
            ),
            (
                "quote(.xeusr_unbound_rendering_symbol)",
                ".xeusr_unbound_rendering_symbol",
            ),
        ]

        for code, expected in cases:
            with self.subTest(code=code):
                self.assert_text_result(
                    f"""
                    {code}
                    """,
                    expected,
                )

    def test_native_rendering_stale_condition(self):

        self.execute_comm_helper(code="""
            print.xeusr_stale_render <- function(x, ...) {
                invokeRestart("abort")
            }

            xeusr_stale_object <- structure(
                42L,
                class = "xeusr_stale_render"
            )
        """)

        self.assert_native_error(
            'stop("Previous execution error")',
            "simpleError",
            "Previous execution error",
        )

        content = self.assert_native_error(
            """

            {
                signalCondition(simpleError(
                    "Nonfatal expression condition"
                ))

                xeusr_stale_object
            }
            """,
            "REvaluationError",
            "R rendering aborted",
        )

        self.assertEqual(content["traceback"], [])

        self.execute_comm_helper(code="""
            stopifnot(6L * 7L == 42L)

            rm(print.xeusr_stale_render, xeusr_stale_object)
        """)

    def assert_plot_count(self, code, expected):
        self.flush_channels()

        reply, messages = self.execute_helper(code=code)

        self.assertEqual(
            reply["content"]["status"],
            "ok",
            reply["content"],
        )

        plots = [
            msg for msg in messages
            if msg["msg_type"] == "display_data"
            and "image/png" in msg["content"]["data"]
        ]

        self.assertEqual(len(plots), expected)

    def test_graphics_plot_options(self):
        # A plot is rendered at the size and resolution of the jupyter.plot_*
        # options, and its metadata gives its size at jupyter.plot_scale.
        reply, messages = self.execute_helper(code="""
            .xr.api.cell_options(
                jupyter.plot_width = 4,
                jupyter.plot_height = 3,
                jupyter.plot_res = 50,
                jupyter.plot_mimetypes = c("text/plain", "image/png")
            )
            plot(1:3, main = "small")
        """)

        self.assertEqual(reply["content"]["status"], "ok", reply["content"])
        displays = self.message_contents(messages, "display_data")
        self.assertEqual(len(displays), 1)

        data = displays[0]["data"]
        self.assertEqual(set(data), {"text/plain", "image/png"})
        self.assertIn("small", data["text/plain"])

        png = base64.b64decode(data["image/png"])
        self.assertEqual(png[1:4], b"PNG")
        size = (
            int.from_bytes(png[16:20], "big"),
            int.from_bytes(png[20:24], "big"),
        )
        self.assertEqual(size, (200, 150))
        self.assertEqual(
            displays[0]["metadata"]["image/png"],
            {"width": 100, "height": 75},
        )

    def test_graphics_repr_plot_options(self):
        # repr's plot options, set by notebooks written for IRkernel, are
        # still used, with a deprecation warning.
        reply, messages = self.execute_helper(code="""
            .xr.api.cell_options(
                repr.plot.width = 4,
                repr.plot.height = 3,
                repr.plot.res = 50,
                jupyter.plot_mimetypes = c("text/plain", "image/png"),
                lifecycle_verbosity = "warning"
            )
            plot(1:3, main = "small")
        """)

        self.assertEqual(reply["content"]["status"], "ok", reply["content"])
        displays = self.message_contents(messages, "display_data")
        self.assertEqual(len(displays), 1)
        self.assertEqual(
            displays[0]["metadata"]["image/png"],
            {"width": 100, "height": 75},
        )

        stderr = "".join(
            content["text"]
            for content in self.message_contents(messages, "stream")
            if content["name"] == "stderr"
        )
        # One warning, for all the options in use.
        self.assertEqual(stderr.count("deprecated"), 1, stderr)
        for name in ("width", "height", "res"):
            self.assertIn(f"`repr.plot.{name}`", stderr)
            self.assertIn(f"`jupyter.plot_{name}`", stderr)

    def test_graphics_repr_plot_defaults(self):
        # Loading repr sets its plot options to their defaults: a plot
        # doesn't warn about options that the user didn't set (#414).
        reply, messages = self.execute_helper(code="""
            .xr.api.cell_options(
                repr.plot.width = 7,
                repr.plot.height = 7,
                repr.plot.pointsize = 12,
                repr.plot.bg = "white",
                repr.plot.antialias = "gray",
                repr.plot.res = 120,
                repr.plot.quality = 90,
                repr.plot.family = "sans",
                lifecycle_verbosity = "warning"
            )
            plot(1:3)
        """)

        self.assertEqual(reply["content"]["status"], "ok", reply["content"])
        self.assertEqual(len(self.message_contents(messages, "display_data")), 1)
        self.assertEqual(self.message_contents(messages, "stream"), [])

    def test_graphics_render_error(self):
        # A plot that cannot be rendered as the cell ends fails the cell
        # with R's error and the plot options, and the kernel stays usable.
        reply, messages = self.execute_helper(code="""
            .xr.api.cell_options(
                jupyter.plot_width = 2,
                jupyter.plot_height = 1,
                jupyter.plot_res = 100,
                jupyter.plot_mimetypes = c("text/plain", "image/png")
            )
            plot(1:3, main = "small")
        """)

        content = reply["content"]
        self.assertEqual(content["status"], "error", content)
        self.assertEqual(content["ename"], "xeusr_plot_render_error")
        self.assertIn("Unable to render the plot as image/png", content["evalue"])
        self.assertIn("2 x 1 in at 100 ppi", content["evalue"])
        self.assertIn("jupyter.plot_width", content["evalue"])

        errors = self.message_contents(messages, "error")
        self.assertEqual(len(errors), 1)
        self.assertEqual(errors[0]["evalue"], content["evalue"])

        reply, _ = self.execute_helper(code="1 + 1")
        self.assertEqual(reply["content"]["status"], "ok", reply["content"])

    def test_browse_url(self):
        # Web addresses are links in the cell's output: no browser opens on
        # the kernel's machine (#413).
        for code, address, local in (
            (
                "browseURL('https://www.r-project.org')",
                "https://www.r-project.org",
                False,
            ),
            ("help.start()", "http://127.0.0.1:", True),
        ):
            with self.subTest(code=code):
                reply, messages = self.execute_helper(code=code)
                self.assertEqual(
                    reply["content"]["status"], "ok", reply["content"]
                )
                displays = self.message_contents(messages, "display_data")
                self.assertEqual(len(displays), 1)
                data = displays[0]["data"]
                self.assertIn(f'<a href="{address}', data["text/html"])
                self.assertTrue(data["text/plain"].startswith(address))
                self.assertEqual(
                    "machine that runs the kernel" in data["text/plain"], local
                )

    def test_viewer(self):
        # A value that prints in a viewer says so, rather than leaving an
        # empty output (#415).
        reply, messages = self.execute_helper(
            code="htmltools::browsable(htmltools::tags$b('x'))"
        )
        self.assertEqual(reply["content"]["status"], "ok", reply["content"])
        results = self.message_contents(messages, "execute_result")
        self.assertEqual(len(results), 1)
        self.assertIn("in a viewer", results[0]["data"]["text/plain"])
        self.assertIn("jupyter.display", results[0]["data"]["text/plain"])

    def test_viewer_image(self):
        # An image file given to the viewer, as magick does, is shown.
        reply, messages = self.execute_helper(code="""
            file <- tempfile(fileext = ".png")
            png(file, width = 300, height = 300)
            plot.new()
            invisible(dev.off())
            getOption("viewer")(file)
        """)
        self.assertEqual(reply["content"]["status"], "ok", reply["content"])
        displays = self.message_contents(messages, "display_data")
        self.assertEqual(len(displays), 1)
        png = base64.b64decode(displays[0]["data"]["image/png"])
        self.assertEqual(png[1:4], b"PNG")
        self.assertEqual(self.message_contents(messages, "stream"), [])

    def test_view_unavailable(self):
        # utils::View() never opens R's data viewer, a window on the
        # kernel's machine: it says what to do instead (#283). The kernel
        # stays usable.
        for code in ("View(head(iris))", "utils::View(head(iris))"):
            with self.subTest(code=code):
                reply, _ = self.execute_helper(code=code)
                content = reply["content"]

                self.assertEqual(content["status"], "error", content)
                self.assertEqual(content["ename"], "xeusr_view_unavailable")
                self.assertIn("print() or head()", content["evalue"])

                reply, _ = self.execute_helper(code="1 + 1")
                self.assertEqual(
                    reply["content"]["status"], "ok", reply["content"]
                )

    def test_graphics_multiple_pages(self):
        self.assert_plot_count("""
            for (i in seq_len(3L)) {
                plot(seq_len(i + 2L))
                abline(h = 2)
            }
        """, 3)

    def test_graphics_incremental_drawing(self):
        self.assert_plot_count("""
            plot(1:10)
            abline(h = 5)
            points(5, 5, col = "red")
        """, 1)

    def test_graphics_configuration_only(self):
        self.assert_plot_count("""
            par(mar = c(4, 4, 2, 1))
            par(col = "red")
        """, 0)

    def test_graphics_multiple_expressions(self):
        self.assert_plot_count("""
            plot(1:10)
            plot(10:1)
            plot(1:5)
        """, 3)

    def test_graphics_multiple_panels(self):
        self.assert_plot_count("""
            par(mfrow = c(1, 2))
            plot(1:10)
            plot(10:1)
        """, 1)

    def test_graphics_overlay(self):
        # par(new = TRUE) starts a new plot on the same page: the page is
        # published once, with both plots.
        self.assert_plot_count("""
            plot(1:3)
            par(new = TRUE)
            plot(3:1)
        """, 1)

    def test_graphics_after_closing_the_device(self):
        # R opens a new device for the second plot, with the same number.
        # Both are shown, even when they are the same.
        self.assert_plot_count("""
            plot(1:3)
            invisible(dev.off())
            plot(1:3)
        """, 2)

    def test_graphics_new_devices(self):
        self.assert_plot_count("""
            plot(1:3)
            dev.new()
            plot(1:3)
            abline(h = 2)
            dev.new()
            plot(3:1)
        """, 3)

    def test_graphics_new_devices_in_one_expression(self):
        self.assert_plot_count("""
            for (i in 1:3) {
                dev.new()
                plot(1:3)
            }
        """, 3)

    def test_graphics_back_to_a_device(self):
        # The first device's plot is shown again, with what was added.
        self.assert_plot_count("""
            plot(1:3)
            first <- dev.cur()
            dev.new()
            plot(3:1)
            invisible(dev.set(first))
            abline(h = 2)
        """, 3)

    def test_graphics_new_devices_are_closed(self):
        self.execute_comm_helper(code="""
            xeusr_devices <- length(dev.list())
        """)
        self.assert_plot_count("dev.new(); plot(1:3); dev.new()", 1)
        self.execute_comm_helper(code="""
            stopifnot(identical(length(dev.list()), xeusr_devices))
            rm(xeusr_devices)
        """)

    def test_graphics_file_device_across_cells(self):
        # The file's device takes the number of the cell's, closed first, and
        # stays open after the cell. Its plots are the file's only.
        self.assert_plot_count("""
            invisible(dev.off())
            xeusr_file <- tempfile(fileext = ".pdf")
            pdf(xeusr_file)
            plot(1:3)
        """, 0)
        self.execute_comm_helper(code="""
            xeusr_device <- which(vapply(
                .Devices,
                function(d) identical(attr(d, "filepath"), xeusr_file),
                logical(1)
            ))
            stopifnot(length(xeusr_device) == 1L)
            invisible(dev.off(xeusr_device))
            stopifnot(file.size(xeusr_file) > 0)
            unlink(xeusr_file)
            rm(xeusr_file, xeusr_device)
        """)

    def test_graphics_file_over_several_cells(self):
        # The file stays the current device until the code closes it.
        self.assert_plot_count("""
            xeusr_file <- tempfile(fileext = ".pdf")
            pdf(xeusr_file, compress = FALSE)
            plot(1:3)
        """, 0)
        self.assert_plot_count("plot(3:1)", 0)
        self.assert_plot_count("""
            invisible(dev.off())
            plot(1:3)
        """, 1)
        self.assert_plot_count("plot(1:3)", 1)
        self.execute_comm_helper(code="""
            xeusr_lines <- readLines(xeusr_file, warn = FALSE)
            stopifnot(sum(grepl("^<< /Type /Page /", xeusr_lines, useBytes = TRUE)) == 2L)
            unlink(xeusr_file)
            rm(xeusr_file, xeusr_lines)
        """)

    def test_graphics_file_continues_after_an_error(self):
        self.execute_helper(code="""
            xeusr_file <- tempfile(fileext = ".pdf")
            pdf(xeusr_file)
            stop("xeusr")
        """)
        self.assert_plot_count("plot(1:3)", 0)
        self.assert_plot_count("""
            invisible(dev.off())
            stopifnot(file.size(xeusr_file) > 0)
            unlink(xeusr_file)
            rm(xeusr_file)
        """, 0)

    def test_graphics_back_to_the_notebook_from_a_file(self):
        # The cell ends on its own device, not on the file's.
        self.assert_plot_count("""
            xeusr_notebook <- dev.cur()
            xeusr_file <- tempfile(fileext = ".pdf")
            pdf(xeusr_file)
            xeusr_device <- dev.cur()
            plot(1:3)
            invisible(dev.set(xeusr_notebook))
        """, 0)
        self.assert_plot_count("plot(3:1)", 1)
        self.assert_plot_count("""
            invisible(dev.off(xeusr_device))
            unlink(xeusr_file)
            rm(xeusr_file, xeusr_device, xeusr_notebook)
        """, 0)

    def test_graphics_device_size(self):
        # The cell's device has the size of the plots, so that R measures
        # text and lays out legends right (#389). It follows options set in
        # a previous cell, or before drawing in the same one.
        self.addCleanup(self.execute_comm_helper, code="""
            options(jupyter.plot_width = 7, jupyter.plot_height = 7)
        """)
        self.execute_comm_helper(code="""
            options(jupyter.plot_width = 14, jupyter.plot_height = 4)
            stopifnot(all.equal(dev.size(), c(14, 4)))
        """)
        self.execute_comm_helper(code="""
            stopifnot(all.equal(dev.size(), c(14, 4)))
        """)
        self.execute_comm_helper(code="""
            local({
                options(jupyter.plot_width = 10, jupyter.plot_height = 5)
                plot(1:3)
                stopifnot(all.equal(dev.size(), c(10, 5)))
            })
        """)

    def test_graphics_device_size_keeps_par(self):
        # par() settings are lost with a device: the cell's is kept once
        # they are set.
        self.execute_comm_helper(code="""
            par(mar = c(1, 2, 3, 4))
            .xr.api.cell_options(jupyter.plot_width = 14)
            stopifnot(identical(par("mar"), c(1, 2, 3, 4)))
        """)

    def test_graphics_invalid_size(self):
        # An option that is not a size doesn't stop the next cells.
        self.addCleanup(self.execute_comm_helper, code="""
            options(jupyter.plot_width = 7)
        """)
        self.execute_comm_helper(code="""
            options(jupyter.plot_width = "wide")
        """)
        self.execute_comm_helper(code="""
            stopifnot(all.equal(dev.size(), c(7, 7)))
        """)

    def test_graphics_before_error(self):
        # Graphics produced before an error are published before the
        # error, as R's console shows them.
        self.flush_channels()

        reply, messages = self.execute_helper(code="""
            plot(1:3)
            plot(3:1)
            stop("after plots")
        """)

        self.assertEqual(reply["content"]["status"], "error")

        kinds = [
            "plot" if msg["msg_type"] == "display_data"
            and "image/png" in msg["content"]["data"]
            else msg["msg_type"]
            for msg in messages
            if msg["msg_type"] in ("display_data", "error")
        ]

        self.assertEqual(kinds, ["plot", "plot", "error"], messages)

    def output_kinds(self, code):
        self.flush_channels()
        _, messages = self.execute_helper(code=code)

        kinds = []
        for msg in messages:
            kind = msg["msg_type"]
            content = msg["content"]
            if kind == "stream":
                # Text may come in several messages.
                kind = "text"
                if kinds and kinds[-1] == "text":
                    continue
            elif kind == "display_data":
                # Titles are in curly or straight quotes, as the locale has it.
                kind = re.sub("[\u201c\u201d]", '"', content["data"]["text/plain"])
            elif kind not in ("clear_output", "execute_result", "error"):
                continue
            kinds.append(kind)
        return kinds

    def test_graphics_after_text(self):
        # The plots of a cell are shown together, after its text (#390).
        def title(text):
            return f'Plot with title "{text}"'

        self.assertEqual(
            self.output_kinds("""
                for (i in 1:3) {
                    plot(i, main = i)
                    cat("step", i, "\\n")
                }
                .xr.api.display_data(list("text/plain" = "display"))
                42
            """),
            ["text", "display", title(1), title(2), title(3), "execute_result"],
        )

    def test_graphics_after_text_before_error(self):
        # The plots before the one that can't be rendered are shown.
        kinds = self.output_kinds("""
            plot(1:3)
            cat("text\\n")
            .xr.api.cell_options(jupyter.plot_width = 2, jupyter.plot_height = 1)
            plot(3:1)
        """)
        self.assertEqual(kinds, ["text", "plot without title", "error"])

    def display_messages(self, code, **kwargs):
        self.flush_channels()
        reply, messages = self.execute_helper(code=code, **kwargs)
        self.assertEqual(reply["content"]["status"], "ok", reply["content"])
        return [
            (msg["msg_type"], msg["content"]["data"], msg["content"]["transient"])
            for msg in messages
            if msg["msg_type"] in ("display_data", "update_display_data")
        ]

    def test_display_id(self):
        # An output shown under an id is updated from any cell (#384).
        transient = {"display_id": "caf\u00e9"}

        self.assertEqual(
            self.display_messages("""
                .xr.api.display_data(list("text/plain" = "without"))
                .xr.api.display_data_with_id("caf\\u00e9", list("text/plain" = "one"))
                .xr.api.update_display_data("caf\\u00e9", list("text/plain" = "two"))
            """),
            [
                ("display_data", {"text/plain": "without"}, {}),
                ("display_data", {"text/plain": "one"}, transient),
                ("update_display_data", {"text/plain": "two"}, transient),
            ],
        )
        self.assertEqual(
            self.display_messages("""
                .xr.api.update_display_data("caf\\u00e9", list("text/plain" = "three"))
            """),
            [("update_display_data", {"text/plain": "three"}, transient)],
        )

    def test_graphics_animation(self):
        # Each frame is shown before the next one clears it, and the last
        # one stays.
        def title(text):
            return f'Plot with title "{text}"'

        self.assertEqual(
            self.output_kinds("""
                for (i in 1:3) {
                    .xr.api.clear_output(wait = TRUE)
                    plot(i, main = i)
                }
            """),
            [
                "clear_output", title(1),
                "clear_output", title(2),
                "clear_output", title(3),
            ],
        )

    def test_graphics_clear(self):
        # Clearing drops the plots drawn before, not those drawn after.
        self.assertEqual(
            self.output_kinds("""
                plot(1:3, main = "cleared")
                plot(3:1, main = "cleared too")
                .xr.api.clear_output()
                plot(1:3)
            """),
            ["clear_output", "plot without title"],
        )

    def test_cell_options_success(self):
        self.execute_comm_helper(code="""
            options(xeusr.cell.test = "original")
        """)

        self.execute_comm_helper(code="""
            .xr.api.cell_options(xeusr.cell.test = "temporary")

            stopifnot(
                identical(
                    getOption("xeusr.cell.test"),
                    "temporary"
                )
            )
        """)

        self.execute_comm_helper(code="""
            stopifnot(
                identical(
                    getOption("xeusr.cell.test"),
                    "original"
                )
            )

            options(xeusr.cell.test = NULL)
        """)

    def test_cell_options_error(self):
        self.execute_comm_helper(code="""
            options(xeusr.cell.test = "original")
        """)

        self.flush_channels()

        reply, _ = self.execute_helper(code="""
            .xr.api.cell_options(xeusr.cell.test = "temporary")
            stop("intentional cell error")
        """)

        self.assertEqual(reply["content"]["status"], "error")

        self.execute_comm_helper(code="""
            stopifnot(
                identical(
                    getOption("xeusr.cell.test"),
                    "original"
                )
            )

            options(xeusr.cell.test = NULL)
        """)

    def test_graphics_cleanup_after_error(self):
        self.execute_comm_helper(code="""
            xeusr_saved_devices <- grDevices::dev.list()

            xeusr_graphics_events <- c(
                "before.plot.new",
                "before.grid.newpage",
                "persp"
            )

            xeusr_user_hook <- function(...) NULL

            setHook(
                "before.plot.new",
                xeusr_user_hook,
                action = "append"
            )

            xeusr_saved_hook_counts <- lengths(
                lapply(xeusr_graphics_events, getHook)
            )
        """)

        self.flush_channels()

        reply, _ = self.execute_helper(code="""
            plot(1:10)
            stop("intentional graphics error")
        """)

        self.assertEqual(reply["content"]["status"], "error")

        self.execute_comm_helper(code="""
            stopifnot(
                identical(
                    grDevices::dev.list(),
                    xeusr_saved_devices
                ),
                identical(
                    lengths(
                        lapply(xeusr_graphics_events, getHook)
                    ),
                    xeusr_saved_hook_counts
                ),
                any(vapply(
                    getHook("before.plot.new"),
                    identical,
                    logical(1),
                    xeusr_user_hook
                ))
            )

            hooks <- getHook("before.plot.new")

            keep <- !vapply(
                hooks,
                identical,
                logical(1),
                xeusr_user_hook
            )

            setHook(
                "before.plot.new",
                hooks[keep],
                action = "replace"
            )

            rm(
                xeusr_saved_devices,
                xeusr_graphics_events,
                xeusr_saved_hook_counts,
                xeusr_user_hook,
                hooks,
                keep
            )
        """)

        self.assert_plot_count("plot(1:10)", 1)

    def test_native_condition_custom_message(self):

        self.execute_comm_helper(code="""
            conditionMessage.xeusr_custom_message <- function(c) {
                paste("Formatted:", c$message)
            }

            xeusr_custom_message_fail <- function() {
                stop(errorCondition(
                    "Original message",
                    class = "xeusr_custom_message"
                ))
            }
        """)

        content = self.assert_native_error(
            "xeusr_custom_message_fail()",
            "xeusr_custom_message",
            "Formatted: Original message",
        )

        self.assertEqual(content["traceback"], ["Error: Formatted: Original message"])
        self.assertIn("xeusr_custom_message_fail()", self.r_traceback())

        self.execute_comm_helper(code="""
            rm(
                conditionMessage.xeusr_custom_message,
                xeusr_custom_message_fail
            )
        """)

    def test_native_condition_traceback_snapshot(self):

        self.execute_comm_helper(code="""
            conditionMessage.xeusr_mutating_message <- function(c) {
                if (any(vapply(
                    sys.calls(),
                    function(call) {
                        grepl(
                            "conditions_format_message",
                            paste(deparse(call), collapse = " "),
                            fixed = TRUE
                        )
                    },
                    logical(1)
                ))) {
                    assign(
                        ".Traceback",
                        list(quote(xeusr_replaced_traceback())),
                        envir = baseenv()
                    )
                }

                c$message
            }

            xeusr_snapshot_fail <- function() {
                stop(errorCondition(
                    "Snapshot test",
                    class = "xeusr_mutating_message"
                ))
            }
        """)

        content = self.assert_native_error(
            "xeusr_snapshot_fail()",
            "xeusr_mutating_message",
            "Snapshot test",
        )

        # The error as the console prints it: R's .Traceback, which the
        # condition's message replaced, is not used.
        self.assertEqual(content["traceback"], ["Error: Snapshot test"])

        self.execute_comm_helper(code="""
            stopifnot(
                identical(
                    get(".Traceback", envir = baseenv()),
                    list(quote(xeusr_replaced_traceback()))
                )
            )

            rm(
                conditionMessage.xeusr_mutating_message,
                xeusr_snapshot_fail
            )
        """)

    def test_native_condition_formatting_failure(self):

        self.execute_comm_helper(code="""
            conditionMessage.xeusr_failing_message <- function(c) {
                if (any(vapply(
                    sys.calls(),
                    function(call) {
                        grepl(
                            "conditions_format_message",
                            paste(deparse(call), collapse = " "),
                            fixed = TRUE
                        )
                    },
                    logical(1)
                ))) {
                    stop("Secondary formatting failure")
                }

                c$message
            }

            xeusr_formatting_fail <- function() {
                stop(errorCondition(
                    "Original execution failure",
                    class = "xeusr_failing_message"
                ))
            }
        """)

        content = self.assert_native_error(
            "xeusr_formatting_fail()",
            "xeusr_failing_message",
            "Unable to format R error condition",
        )

        trace = "\n".join(content["traceback"])

        self.assertIn("Original execution failure", trace)
        self.assertNotIn("Secondary formatting failure", trace)

        self.execute_comm_helper(code="""
            stopifnot(6L * 7L == 42L)

            rm(
                conditionMessage.xeusr_failing_message,
                xeusr_formatting_fail
            )
        """)

    def test_native_autoprint_stale_condition(self):

        self.execute_comm_helper(code="""
            xeusr_previous_failure <- function() {
                stop("Previous execution failure")
            }

            print.xeusr_abort <- function(x, ...) {
                invokeRestart("abort")
            }
        """)

        previous = self.assert_native_error(
            "xeusr_previous_failure()",
            "simpleError",
            "Previous execution failure",
        )

        self.assertTrue(previous["traceback"])

        content = self.assert_native_error(
            """
            {
                signalCondition(simpleError("Nonfatal condition"))
                structure(42L, class = "xeusr_abort")
            }
            # Not the cell's last value, so R prints it.
            invisible(NULL)
            """,
            "REvaluationError",
            "Native REPL iteration failed",
        )

        self.assertEqual(content["traceback"], [])

        self.execute_comm_helper(code="""
            rm(
                xeusr_previous_failure,
                print.xeusr_abort
            )
        """)

        self.assert_text_result("6L * 7L", "42")

    def test_native_expression_stack_overflow(self):

        self.execute_comm_helper(code="""
            xeusr_recurse <- function() xeusr_recurse()
            xeusr_previous_options <- options(expressions = 100L)
        """)

        try:
            self.flush_channels()

            reply, output_msgs = self.execute_helper(
                "xeusr_recurse()"
            )

            content = reply["content"]

            self.assertEqual(content["status"], "error")
            self.assertEqual(
                content["ename"],
                "expressionStackOverflowError",
            )
            self.assertTrue(content["evalue"])
            self.assertTrue(content["traceback"])
            self.assertIn("xeusr_recurse()", self.r_traceback())

            errors = [
                msg["content"]
                for msg in output_msgs
                if msg["msg_type"] == "error"
            ]

            self.assertEqual(len(errors), 1)

            for field in ("ename", "evalue", "traceback"):
                self.assertEqual(errors[0][field], content[field])

            self.assert_text_result("6L * 7L", "42")

        finally:
            self.execute_comm_helper(code="""
                options(xeusr_previous_options)
                rm(xeusr_recurse, xeusr_previous_options)
            """)

    def test_native_traceback_without_condition(self):
        # The kernel restores its global calling handlers at each cell, so the
        # cell that fails removes them itself: the error then reaches R's
        # default handler unobserved.
        self.execute_comm_helper(code="""
            xeusr_unobserved_failure <- function() {
                stop("Unobserved execution failure")
            }
        """)

        try:
            content = self.assert_native_error(
                """
                invisible(globalCallingHandlers(NULL))
                xeusr_unobserved_failure()
                """,
                "REvaluationError",
                "R evaluation aborted",
            )

            trace = "\n".join(content["traceback"])

            self.assertIn("xeusr_unobserved_failure()", trace)
            self.assertIn("Unobserved execution failure", trace)

            self.assert_text_result("6L * 7L", "42")

            content = self.assert_native_error(
                """
                invisible(globalCallingHandlers(NULL))
                invokeRestart("abort")
                """,
                "REvaluationError",
                "R evaluation aborted",
            )

            self.assertEqual(content["traceback"], [])

        finally:
            self.execute_comm_helper(code="""
                rm(xeusr_unobserved_failure)
            """)

        self.assert_native_error(
            'stop("Observation restored")',
            "simpleError",
            "Observation restored",
        )

    def test_native_global_handlers_restored(self):
        # Removing every global calling handler in a cell does not
        # degrade the error replies of later cells (#272).
        self.execute_comm_helper(code="""
            invisible(globalCallingHandlers(NULL))
        """)

        self.assert_native_error('stop("e after")', "simpleError", "e after")

        reply, messages = self.execute_helper(code='rlang::abort("rl after")')
        self.assert_error_reply(reply, messages, "rlang_error", "rl after")
        self.assertNotIn("rl after", self.stream_text(messages, "stdout"))
        self.assertNotIn("rl after", self.stream_text(messages, "stderr"))

    def test_native_error_handler(self):

        self.execute_comm_helper(code="""
            xeusr_error_count <- 0L

            xeusr_error_f <- function() xeusr_error_g()
            xeusr_error_g <- function() stop("Original error")

            xeusr_previous_options <- options(
                error = function() {
                    xeusr_error_count <<- xeusr_error_count + 1L
                    cat("CUSTOM ERROR HANDLER\\n")
                }
            )
        """)

        try:
            self.flush_channels()

            reply, messages = self.execute_helper(
                "xeusr_error_f()"
            )

            content = self.assert_error_reply(
                reply, messages, "simpleError", "Original error"
            )

            self.assertEqual(
                content["traceback"],
                ["Error in xeusr_error_g() : Original error"],
            )
            trace = self.r_traceback()

            self.assertIn("xeusr_error_f()", trace)
            self.assertIn("xeusr_error_g()", trace)
            self.assertIn('stop("Original error")', trace)

            stdout = "".join(
                msg["content"]["text"]
                for msg in messages
                if msg["msg_type"] == "stream"
                and msg["content"]["name"] == "stdout"
            )

            self.assertEqual(
                stdout.count("CUSTOM ERROR HANDLER"), 1
            )

            self.execute_comm_helper(code="""
                stopifnot(xeusr_error_count == 1L)
            """)

            self.assert_text_result("""
                tryCatch(
                    xeusr_error_f(),
                    error = function(cnd) 42L
                )
            """, "[1] 42")

            self.execute_comm_helper(code="""
                stopifnot(xeusr_error_count == 1L)
            """)

            self.assert_text_result("6L * 7L", "[1] 42")

        finally:
            self.execute_comm_helper(code="""
                options(xeusr_previous_options)

                rm(
                    xeusr_previous_options,
                    xeusr_error_count,
                    xeusr_error_f,
                    xeusr_error_g
                )
            """)

    def test_native_error_restart(self):

        self.execute_comm_helper(code="""
            xeusr_error_count <- 0L

            xeusr_previous_options <- options(
                error = function() {
                    xeusr_error_count <<- xeusr_error_count + 1L
                }
            )
        """)

        try:
            self.assert_text_result("""
                withRestarts(
                    withCallingHandlers(
                        stop("Recoverable error"),
                        error = function(cnd) {
                            invokeRestart("recover_value", 42L)
                        }
                    ),
                    recover_value = function(value) value
                )
            """, "[1] 42")

            self.execute_comm_helper(code="""
                stopifnot(xeusr_error_count == 0L)
            """)

        finally:
            self.execute_comm_helper(code="""
                options(xeusr_previous_options)

                rm(
                    xeusr_previous_options,
                    xeusr_error_count
                )
            """)

    def test_native_observed_condition_restart(self):

        self.assert_text_result("""
            withRestarts(
                {
                    signalCondition(simpleError(
                        "Recoverable condition"
                    ))

                    invokeRestart("recover_value", 42L)
                },
                recover_value = function(value) value
            )
        """, "[1] 42")

        content = self.assert_native_error(
            'invokeRestart("abort")',
            "REvaluationError",
            "R evaluation aborted",
        )

        self.assertEqual(content["traceback"], [])

        self.assert_text_result("6L * 7L", "[1] 42")

    def test_native_error_handler_abort(self):

        self.execute_comm_helper(code="""
            xeusr_previous_options <- options(error = NULL)
            xeusr_error_count <- 0L
        """)

        try:
            previous = self.assert_native_error(
                'stop("Previous error")',
                "simpleError",
                "Previous error",
            )

            self.assertTrue(previous["traceback"])

            self.execute_comm_helper(code="""
                xeusr_previous_traceback <- .Traceback

                options(error = function() {
                    xeusr_error_count <<- xeusr_error_count + 1L
                    invokeRestart("abort")
                })
            """)

            content = self.assert_native_error(
                'stop("Original error")',
                "simpleError",
                "Original error",
            )

            self.assertEqual(content["traceback"], ["Error: Original error"])

            self.execute_comm_helper(code="""
                stopifnot(
                    xeusr_error_count == 1L,
                    identical(
                        .Traceback,
                        xeusr_previous_traceback
                    )
                )
            """)

            self.assert_text_result("6L * 7L", "[1] 42")

        finally:
            self.execute_comm_helper(code="""
                options(xeusr_previous_options)

                rm(list = intersect(
                    c(
                        "xeusr_previous_options",
                        "xeusr_previous_traceback",
                        "xeusr_error_count"
                    ),
                    ls(envir = .GlobalEnv)
                ), envir = .GlobalEnv)
            """)

    def test_native_error_handler_recursive(self):

        self.execute_comm_helper(code="""
            xeusr_previous_options <- options(error = NULL)
            xeusr_error_count <- 0L
        """)

        try:
            previous = self.assert_native_error(
                'stop("Previous error")',
                "simpleError",
                "Previous error",
            )

            self.assertTrue(previous["traceback"])

            self.execute_comm_helper(code="""
                xeusr_previous_traceback <- .Traceback

                options(error = function() {
                    xeusr_error_count <<- xeusr_error_count + 1L
                    cat("CUSTOM ERROR HANDLER\\n")
                    stop("Secondary error")
                })
            """)

            self.flush_channels()

            reply, messages = self.execute_helper(
                'stop("Original error")'
            )

            content = self.assert_error_reply(
                reply,
                messages,
                "simpleError",
                "Original error",
            )

            self.assertEqual(content["traceback"], ["Error: Original error"])

            stderr = "".join(
                msg["content"]["text"]
                for msg in messages
                if msg["msg_type"] == "stream"
                and msg["content"]["name"] == "stderr"
            )

            # The original error is presented by the Jupyter error
            # reply, not by R's console rendering. The secondary error
            # is reported by R's recursive error handling ("Error during
            # wrapup"), which is not subject to show.error.messages.
            self.assertNotIn("Original error", stderr)
            self.assertIn("Secondary error", stderr)
            # Exploratory: establish condition provenance.
            print("\nRecursive error reply:", content)

            self.assertEqual(content["status"], "error")
            self.assertEqual(content["traceback"], ["Error: Original error"])

            errors = [
                msg["content"]
                for msg in messages
                if msg["msg_type"] == "error"
            ]

            self.assertEqual(len(errors), 1)

            for key in ("ename", "evalue", "traceback"):
                self.assertEqual(errors[0][key], content[key])

            self.execute_comm_helper(code="""
                options(error = NULL)

                stopifnot(
                    xeusr_error_count == 1L,
                    identical(
                        .Traceback,
                        xeusr_previous_traceback
                    )
                )
            """)

            self.assert_text_result("6L * 7L", "[1] 42")

        finally:
            self.execute_comm_helper(code="""
                options(xeusr_previous_options)

                rm(list = intersect(
                    c(
                        "xeusr_previous_options",
                        "xeusr_previous_traceback",
                        "xeusr_error_count"
                    ),
                    ls(envir = .GlobalEnv)
                ), envir = .GlobalEnv)
            """)

    def test_native_deferred_warnings(self):

        self.execute_comm_helper(code="""
            xeusr_previous_options <- options(warn = 0)
        """)

        try:
            self.assert_text_result("""
                warning("Warning A")
                warning("Warning B")
                42L
            """, "[1] 42")

            self.execute_comm_helper(code="""
                stopifnot(
                    identical(
                        names(last.warning),
                        "Warning B"
                    )
                )
            """)

            self.assert_text_result("""
                {
                    warning("Warning A")
                    warning("Warning B")
                    42L
                }
            """, "[1] 42")

            self.execute_comm_helper(code="""
                stopifnot(
                    identical(
                        names(last.warning),
                        c("Warning A", "Warning B")
                    )
                )
            """)

        finally:
            self.execute_comm_helper(code="""
                options(xeusr_previous_options)
                rm(xeusr_previous_options)
            """)

    def test_native_warning_modes(self):

        self.execute_comm_helper(code="""
            xeusr_previous_options <- options(warn = 0)
        """)

        try:
            for mode in (-1, 0, 1):
                with self.subTest(warn=mode):
                    self.flush_channels()

                    reply, messages = self.execute_helper(
                        code=f"""
                            options(warn = {mode})

                            {{
                                warning("XEUSR_WARNING_MARKER")
                                42L
                            }}
                        """
                    )

                    self.assertEqual(
                        reply["content"]["status"], "ok"
                    )

                    stderr = "".join(
                        msg["content"]["text"]
                        for msg in messages
                        if msg["msg_type"] == "stream"
                        and msg["content"]["name"] == "stderr"
                    )

                    if mode == -1:
                        self.assertNotIn(
                            "XEUSR_WARNING_MARKER", stderr
                        )
                    else:
                        self.assertIn(
                            "XEUSR_WARNING_MARKER", stderr
                        )

                    results = [
                        msg["content"]["data"]["text/plain"]
                        for msg in messages
                        if msg["msg_type"] == "execute_result"
                    ]

                    self.assertEqual(results, ["[1] 42"])

        finally:
            self.execute_comm_helper(code="""
                options(xeusr_previous_options)
                rm(xeusr_previous_options)
            """)

    def test_native_warning_as_error(self):

        self.execute_comm_helper(code="""
            xeusr_previous_options <- options(warn = 2)

            xeusr_warning_fail <- function() {
                warning("First warning")
                warning("Second warning")
                42L
            }
        """)

        try:
            self.execute_comm_helper(code="""
                cnd <- tryCatch(
                    xeusr_warning_fail(),
                    error = identity
                )

                stopifnot(
                    inherits(cnd, "simpleError"),
                    identical(
                        conditionCall(cnd),
                        quote(xeusr_warning_fail())
                    )
                )
            """)

            expected = self.assert_text_result(
                "conditionMessage(cnd)",
                "First warning",
            )

            self.flush_channels()

            reply, messages = self.execute_helper(
                "xeusr_warning_fail()"
            )

            content = reply["content"]

            self.assertIn("First warning", content["evalue"])
            self.assertNotIn("Second warning", content["evalue"])
            self.assertIn(content["evalue"], expected)

            content = self.assert_error_reply(
                reply,
                messages,
                "simpleError",
                content["evalue"],
            )

            trace = self.r_traceback()

            self.assertIn("xeusr_warning_fail()", trace)
            self.assertIn('warning("First warning")', trace)

            self.assert_text_result("6L * 7L", "[1] 42")

        finally:
            self.execute_comm_helper(code="""
                options(xeusr_previous_options)

                rm(list = intersect(
                    c(
                        "xeusr_previous_options",
                        "xeusr_warning_fail",
                        "cnd"
                    ),
                    ls(envir = .GlobalEnv)
                ), envir = .GlobalEnv)
            """)

    def test_native_warning_muffle_restart(self):

        self.execute_comm_helper(code="""
            xeusr_previous_options <- options(warn = 2)
        """)

        try:
            self.assert_text_result("""
                local({
                    observed <- character()

                    result <- withCallingHandlers(
                        {
                            warning("First warning")
                            warning("Second warning")
                            42L
                        },
                        warning = function(cnd) {
                            observed <<- c(
                                observed,
                                conditionMessage(cnd)
                            )

                            invokeRestart("muffleWarning")
                        }
                    )

                    stopifnot(
                        identical(
                            observed,
                            c("First warning", "Second warning")
                        ),
                        identical(result, 42L)
                    )

                    result
                })
            """, "[1] 42")

        finally:
            self.execute_comm_helper(code="""
                options(xeusr_previous_options)
                rm(xeusr_previous_options)
            """)

    def test_native_traceback_starts_with_error(self):
        # Frontends show a non-empty traceback instead of ename and
        # evalue, so it starts with the error as R prints it.
        reply, messages = self.execute_helper(code="""
            xeusr_failing <- function() stop("ouch")
            xeusr_failing()
        """)

        content = self.assert_error_reply(
            reply, messages, "simpleError", "ouch"
        )

        self.assertEqual(content["traceback"], ["Error in xeusr_failing() : ouch"])

        # As in a console, the error alone: traceback() lists the frames.
        trace = self.r_traceback()
        self.assertIn('stop("ouch")', trace)
        self.assertIn("xeusr_failing()", trace)

        self.execute_helper(code="rm(xeusr_failing)")

    def test_native_large_traceback(self):

        self.execute_comm_helper(code="""
            xeusr_deep_error <- function(n) {
                if (n == 0L) {
                    stop("Deep error")
                }

                xeusr_deep_error(n - 1L)
            }
        """)

        try:
            self.flush_channels()

            reply, messages = self.execute_helper(
                "xeusr_deep_error(150L)"
            )

            content = self.assert_error_reply(
                reply,
                messages,
                "simpleError",
                "Deep error",
            )

            self.assertEqual(
                content["traceback"],
                ["Error in xeusr_deep_error(n - 1L) : Deep error"],
            )

            self.execute_comm_helper(code="""
                stopifnot(
                    length(.Traceback) == 152L
                )
            """)

            self.assert_text_result("6L * 7L", "[1] 42")

        finally:
            self.execute_comm_helper(code="""
                rm(xeusr_deep_error)
            """)

    # Uncaught error presentation (native REPL).
    #
    # Jupyter protocol requirements: an error execute_reply and exactly
    # one IOPub error message per failed request. R semantics that must
    # be preserved: geterrmessage(), options(error), deferred warnings,
    # .Traceback, restarts and the user's show.error.messages setting.

    def execute_stdin_helper(self, code, answers, timeout=30):
        self.flush_channels()

        msg_id = self.kc.execute(code, allow_stdin=True)

        try:
            return self._run_stdin_request(msg_id, list(answers), timeout)
        except BaseException:
            # Leave the shared kernel usable for later tests: it may be
            # waiting at a browser or menu prompt.
            self._recover_stdin_request(msg_id)
            raise

    def _run_stdin_request(self, msg_id, answers, timeout):
        prompts = []
        messages = []
        deadline = monotonic() + timeout

        while True:
            if monotonic() > deadline:
                raise TimeoutError(f"Timeout waiting for request {msg_id}")

            try:
                request = self.kc.get_stdin_msg(timeout=0.1)
            except Empty:
                pass
            else:
                prompts.append(request["content"]["prompt"])
                self.assertTrue(
                    answers,
                    f"Unexpected input request: {prompts}",
                )
                self.kc.input(answers.pop(0))

            try:
                msg = self.kc.get_iopub_msg(timeout=0.1)
            except Empty:
                continue

            if msg["parent_header"].get("msg_id") != msg_id:
                continue

            msg_type = msg["msg_type"]

            if msg_type == "status":
                if msg["content"]["execution_state"] == "idle":
                    break

                continue

            if msg_type != "execute_input":
                messages.append(msg)

        reply = self.kc.get_shell_msg(timeout=timeout)

        self.assertEqual(reply["parent_header"].get("msg_id"), msg_id)
        self.assertEqual(answers, [], f"Unused answers after {prompts}")

        return reply, messages, prompts

    def _recover_stdin_request(self, msg_id, timeout=15):
        deadline = monotonic() + timeout

        while monotonic() < deadline:
            try:
                request = self.kc.get_stdin_msg(timeout=0.1)
            except Empty:
                pass
            else:
                prompt = request["content"]["prompt"]
                # Leave recover() menus with 0, browser prompts with Q.
                self.kc.input("0" if prompt.startswith("Selection") else "Q")
                continue

            try:
                msg = self.kc.get_iopub_msg(timeout=0.1)
            except Empty:
                continue

            if (
                msg["parent_header"].get("msg_id") == msg_id
                and msg["msg_type"] == "status"
                and msg["content"]["execution_state"] == "idle"
            ):
                break

        self.flush_channels()

    def execute_without_stdin(self, code, timeout=15):
        # Sends `code` with allow_stdin = False, as nbclient does, and
        # fails if no reply arrives in time instead of hanging.
        self.flush_channels()

        msg_id = self.kc.execute(code, allow_stdin=False)
        messages = []
        deadline = monotonic() + timeout

        while True:
            remaining = deadline - monotonic()
            self.assertGreater(
                remaining, 0, f"No reply to {code!r} without stdin"
            )

            try:
                msg = self.kc.get_iopub_msg(timeout=remaining)
            except Empty:
                self.fail(f"No reply to {code!r} without stdin")

            if msg["parent_header"].get("msg_id") != msg_id:
                continue

            if (
                msg["msg_type"] == "status"
                and msg["content"]["execution_state"] == "idle"
            ):
                break

            messages.append(msg)

        reply = self.kc.get_shell_msg(timeout=timeout)
        self.assertEqual(reply["parent_header"].get("msg_id"), msg_id)

        return reply, messages

    def assert_input_unavailable(self, code):
        reply, messages = self.execute_without_stdin(code)

        content = reply["content"]
        self.assertEqual(content["status"], "error", content)
        self.assertEqual(content["ename"], "xeusr_input_unavailable")
        self.assertIn("allow_stdin is false", content["evalue"])
        self.assertEqual(
            len(self.message_contents(messages, "error")), 1
        )

        reply, _ = self.execute_helper(code="1 + 1")
        self.assertEqual(reply["content"]["status"], "ok", reply["content"])

    # Handlers of browser prompts, registered by packages.

    BROWSER_HANDLER = """
        xeusr_bp_seen <- character()
        xeusr_bp_stop <- .xr.api.on_browser_prompt(function(frames) {
            calls <- vapply(frames, function(x) deparse(x$call)[[1]], "")
            text <- if (is.null(frames)) {
                "goes on"
            } else {
                paste(c("stopped", calls), collapse = " < ")
            }
            xeusr_bp_seen <<- c(xeusr_bp_seen, text)
        })
    """

    def assert_browser_prompts(self, code, answers, expected):
        self.execute_comm_helper(code=self.BROWSER_HANDLER)

        try:
            reply, messages, _ = self.execute_stdin_helper(code, answers)
            self.flush_channels()
            _, seen = self.execute_helper(
                code='cat(xeusr_bp_seen, sep = "\\n")'
            )
            text = "".join(
                content["text"]
                for content in self.message_contents(seen, "stream")
            )
            self.assertEqual(text.splitlines(), expected)

            return reply, messages
        finally:
            self.execute_comm_helper(
                code="xeusr_bp_stop(); rm(xeusr_bp_seen, xeusr_bp_stop)"
            )

    def test_browser_prompt_steps(self):
        reply, _ = self.assert_browser_prompts(
            """
            local({
                g <- function(x, unused) {
                    browser()
                    x <- x + 1
                    x
                }
                assign("xeusr_bp_f", function(y) {
                    out <- g(y, stop("evaluated"))
                    out
                }, globalenv())
            })
            xeusr_bp_f(1)
            """,
            # An expression, then a step, then the rest.
            ["x", "n", "c"],
            [
                'stopped < g(y, stop("evaluated")) < xeusr_bp_f(1)',
                'stopped < g(y, stop("evaluated")) < xeusr_bp_f(1)',
                'stopped < g(y, stop("evaluated")) < xeusr_bp_f(1)',
                "goes on",
            ],
        )

        self.assertEqual(reply["content"]["status"], "ok", reply["content"])

    def test_browser_prompt_goes_on(self):
        # Q leaves at once. n after the last expression too, but the kernel
        # knows it only at the end of the top-level expression.
        for answers in (["Q"], ["n", "n"]):
            with self.subTest(answers=answers):
                self.assert_browser_prompts(
                    """
                    xeusr_bp_f <- function() {
                        browser()
                        1
                    }
                    xeusr_bp_f()
                    """,
                    answers,
                    ["stopped < xeusr_bp_f()"] * len(answers) + ["goes on"],
                )

    def test_browser_prompt_steps_into_functions(self):
        # s steps into the user's functions, not into the handlers.
        self.assert_browser_prompts(
            """
            xeusr_bp_g <- function(x) x
            xeusr_bp_f <- function() {
                browser()
                xeusr_bp_g(1)
            }
            xeusr_bp_f()
            """,
            ["s", "s", "c"],
            [
                "stopped < xeusr_bp_f()",
                "stopped < xeusr_bp_f()",
                "stopped < xeusr_bp_g(1) < xeusr_bp_f()",
                "goes on",
            ],
        )

    def test_browser_steps_only_into_user_functions(self):
        # After s at top level, R steps into the functions called from the
        # global environment, until c, even in the next cells: not into those
        # that the kernel calls, nor into active bindings that it reads.
        self.execute_comm_helper(code="""
            xeusr_step_f <- function(x) x + 1
            print.xeusr_step <- function(x, ...) cat("XEUSR_STEP\\n")
            xeusr_step_x <- structure(1, class = "xeusr_step")
            xeusr_step_cm <- .xr.api.comm_manager()
            xeusr_step_cm$register_comm_target(
                "xeusr_step",
                function(comm, request) {
                    xeusr_step_data <<- request$content$data$value
                }
            )
            xeusr_step_stop <- .xr.api.on_browser_prompt(
                function(frames) xeusr_step_cm$get_comm_info()
            )
        """)

        def steps(code, answers):
            reply, messages, prompts = self.execute_stdin_helper(code, answers)
            self.assertEqual(reply["content"]["status"], "ok", reply)
            self.assertEqual(len(prompts), len(answers), prompts)
            text = "".join(
                content["text"]
                for content in self.message_contents(messages, "stream")
            )
            return re.findall(r"debugging in: (.*)", text)

        try:
            # Showing a value.
            self.assertEqual(steps("browser()\nxeusr_step_x", ["s"]), [])

            # A comm message, then reading the code of the next cell.
            comm_id = "xeusr-step"
            self.send_comm_message("comm_open", {
                "comm_id": comm_id,
                "target_name": "xeusr_step",
                "data": {"value": "XEUSR_STEP_DATA"},
            })
            self.assertEqual(
                steps("xeusr_step_f(1)", ["c"]), ["xeusr_step_f(1)"]
            )
            self.assertEqual(
                steps("browser()\nxeusr_step_f(2)", ["s", "s"]),
                ["xeusr_step_f(2)"],
            )
            self.assertEqual(steps("browser()", ["c"]), [])
            self.execute_comm_helper(
                code='stopifnot(xeusr_step_data == "XEUSR_STEP_DATA")'
            )
        finally:
            # Still stepping if the test failed.
            self.execute_stdin_helper("browser()", ["c"])
            self.execute_comm_helper(code="""
                xeusr_step_stop()
                xeusr_step_cm$unregister_comm_target("xeusr_step")
                rm(list = ls(pattern = "xeusr_step"))
            """)

    def test_browser_prompt_top_level(self):
        self.assert_browser_prompts(
            "browser()", ["c"], ["stopped", "goes on"]
        )

    def test_browser_prompt_recover(self):
        # The frames start at the one that is selected.
        self.assert_browser_prompts(
            """
            options(error = recover)
            xeusr_bp_g <- function(x) stop("XEUSR_BP")
            xeusr_bp_f <- function() xeusr_bp_g(1)
            xeusr_bp_f()
            """,
            ["2", "x", "c", "1", "c", "0"],
            [
                "stopped < xeusr_bp_g(1) < xeusr_bp_f()",
                "stopped < xeusr_bp_g(1) < xeusr_bp_f()",
                "goes on",
                "stopped < xeusr_bp_f()",
                "goes on",
            ],
        )
        self.execute_comm_helper(code="options(error = NULL)")

    def test_browser_prompt_print_method(self):
        # Without the kernel's own frames, which show the value.
        self.assert_browser_prompts(
            """
            print.xeusr_bp <- function(x, ...) {
                browser()
                cat("printed")
            }
            structure(1, class = "xeusr_bp")
            """,
            ["c"],
            ["stopped < print.xeusr_bp(x)", "goes on"],
        )
        self.execute_comm_helper(code="rm(print.xeusr_bp)")

    def test_browser_prompt_reaches_the_frontend(self):
        # What a handler publishes arrives while R waits for the answer.
        self.execute_comm_helper(code="""
            xeusr_bp_stop <- .xr.api.on_browser_prompt(function(frames) {
                cat("XEUSR_BP_PRINTED\\n")
                .xr.api.display_data(
                    list("text/plain" = paste("frames:", length(frames)))
                )
            })
        """)
        self.flush_channels()
        msg_id = self.kc.execute(
            "(function() { browser(); 1 })()", allow_stdin=True
        )

        try:
            self.kc.get_stdin_msg(timeout=15)

            text = ""
            while True:
                msg = self.kc.get_iopub_msg(timeout=15)
                if msg["msg_type"] == "stream":
                    text += msg["content"]["text"]
                if msg["msg_type"] == "display_data":
                    break

            self.assertIn("XEUSR_BP_PRINTED", text)
            self.assertEqual(
                msg["content"]["data"]["text/plain"], "frames: 1"
            )
            self.assertEqual(msg["parent_header"]["msg_id"], msg_id)
            self.kc.input("c")
        finally:
            self._recover_stdin_request(msg_id)
            self.execute_comm_helper(
                code="xeusr_bp_stop(); rm(xeusr_bp_stop)"
            )

    def test_browser_prompt_handler_only_observes(self):
        # Whatever a handler does, R stops, and goes on, as usual.
        for body in (
            'stop("XEUSR_BP")',
            'readline("XEUSR_BP")',
            "browser()",
            'invokeRestart("abort")',
        ):
            with self.subTest(body=body):
                self.execute_comm_helper(code=f"""
                    xeusr_bp_stop <- .xr.api.on_browser_prompt(
                        function(frames) {body}
                    )
                """)

                try:
                    reply, messages, prompts = self.execute_stdin_helper(
                        "(function() { browser(); 42L })()", ["c"]
                    )
                finally:
                    self.execute_comm_helper(
                        code="xeusr_bp_stop(); rm(xeusr_bp_stop)"
                    )

                self.assertEqual(prompts, ["Browse[1]> "])
                self.assertEqual(reply["content"]["status"], "ok")
                results = self.message_contents(messages, "execute_result")
                self.assertEqual(results[0]["data"]["text/plain"], "[1] 42")

    def test_browser_prompt_without_stdin(self):
        # browser() doesn't stop.
        self.execute_comm_helper(code=self.BROWSER_HANDLER)

        try:
            self.execute_without_stdin("(function() { browser(); 1 })()")
            self.assert_text_result("length(xeusr_bp_seen)", "[1] 0")
        finally:
            self.execute_comm_helper(
                code="xeusr_bp_stop(); rm(xeusr_bp_seen, xeusr_bp_stop)"
            )

    def test_input_without_stdin_readline(self):
        self.assert_input_unavailable('readline("> ")')

    def test_input_without_stdin_menu(self):
        self.assert_input_unavailable('menu(c("a", "b"))')

    def test_input_without_stdin_browser(self):
        # As in non-interactive R, browser() does not stop.
        reply, messages = self.execute_without_stdin("""
            f <- function() {
                browser()
                "after browser"
            }
            f()
        """)

        self.assertEqual(reply["content"]["status"], "ok", reply["content"])
        results = self.message_contents(messages, "execute_result")
        self.assertEqual(len(results), 1)
        self.assertEqual(
            results[0]["data"]["text/plain"], '[1] "after browser"'
        )

    def test_input_without_stdin_is_catchable(self):
        reply, messages = self.execute_without_stdin("""
            tryCatch(
                readline("> "),
                xeusr_input_unavailable = function(e) "no input"
            )
        """)

        self.assertEqual(reply["content"]["status"], "ok", reply["content"])
        results = self.message_contents(messages, "execute_result")
        self.assertEqual(len(results), 1)
        self.assertEqual(
            results[0]["data"]["text/plain"], '[1] "no input"'
        )

    @staticmethod
    def stream_text(messages, name):
        return "".join(
            msg["content"]["text"]
            for msg in messages
            if msg["msg_type"] == "stream"
            and msg["content"]["name"] == name
        )

    def assert_show_error_messages(self, expected):
        self.assert_text_result(
            'getOption("show.error.messages")',
            f"[1] {expected}",
        )

    def test_cli_stream_output(self):
        cases = [
            (
                'cli::cli_text("A {.emph styled} line.")',
                "stdout",
                ("A styled line.",),
            ),
            (
                'cli::cli_inform(c("A notice.", "i" = "Some detail."))',
                "stdout",
                ("A notice.", "Some detail."),
            ),
            (
                'cli::cli_warn(c("A warning.", "!" = "Some detail."))',
                "stderr",
                ("A warning.", "Some detail."),
            ),
        ]

        for code, stream, expected in cases:
            with self.subTest(code=code):
                reply, messages = self.execute_helper(code=f"""
                    local({{
                        old <- options(cli.num_colors = 256L, warn = 0)
                        on.exit(options(old))
                        {code}
                    }})
                """)
                self.assertEqual(reply["content"]["status"], "ok", reply["content"])
                self.assertTrue(messages)
                self.assertTrue(all(
                    msg["msg_type"] == "stream" and msg["content"]["name"] == stream
                    for msg in messages
                ), messages)

                styled = self.stream_text(messages, stream)
                self.assertIn("\x1b[", styled)
                plain = re.sub(r"\x1b\[[0-9;]*m", "", styled)
                for line in expected:
                    self.assertEqual(plain.count(line), 1, plain)

    def test_cli_abort_message_precedes_traceback(self):
        reply, messages = self.execute_helper(code="""
            cli::cli_abort(c(
                "Can't do {.emph that}.",
                "i" = "Some information.",
                "x" = "Something went wrong."
            ))
        """)
        content = reply["content"]
        self.assert_error_reply(reply, messages, "rlang_error", content["evalue"])
        self.assertEqual([msg["msg_type"] for msg in messages], ["error"])

        lines = ["Can't do that.", "Some information.", "Something went wrong."]
        evalue = re.sub(r"\x1b\[[0-9;]*m", "", content["evalue"])
        # As rlang prints it in a console.
        header = re.sub(r"\x1b\[[0-9;]*m", "", "\n".join(content["traceback"]))
        self.assertEqual(header.split("\n")[0], "Error:")
        self.assertEqual(
            header.split("\n")[-1],
            "Run `rlang::last_trace()` to see where the error occurred.",
        )
        for line in lines:
            self.assertEqual(evalue.count(line), 1, evalue)
            self.assertEqual(header.count(line), 1, header)

        self.assert_text_result("1 + 1", "[1] 2")

    ERROR_DATA_MIME_TYPE = "application/vnd.r-jupyter.error+json"

    # Opens a comm to the r-jupyter.errors target, as a frontend extension
    # does, and returns its id and the kernel's reply.
    def open_error_data_comm(self):
        from uuid import uuid4

        comm_id = uuid4().hex

        self.flush_channels()
        self.send_comm_message("comm_open", {
            "comm_id": comm_id,
            "target_name": "r-jupyter.errors",
            "data": {"version": 1},
        })

        while True:
            msg = self.kc.get_iopub_msg(timeout=30)

            if (
                msg["msg_type"] in ("comm_msg", "comm_close")
                and msg["content"]["comm_id"] == comm_id
            ):
                return comm_id, msg

    def close_error_data_comm(self, comm_id):
        self.send_comm_message("comm_close", {
            "comm_id": comm_id,
            "data": {},
        })
        self.execute_comm_helper(code="invisible(NULL)")

    # The messages of an execution that ends with an error, from its first
    # output to the error.
    def error_outputs(self, code):
        self.flush_channels()
        reply, messages = self.execute_helper(code)
        self.assertEqual(reply["content"]["status"], "error")

        return [
            msg for msg in messages
            if msg["msg_type"] in ("display_data", "error")
        ]

    def test_error_data_after_an_extension_asks(self):
        self.execute_comm_helper(code="""
            xeusr_ed_h <- function(x) {
                cli::cli_abort(c(
                    "Can't use {.arg x}.",
                    i = "It is {.cls {class(x)}}."
                ))
            }
        """)

        try:
            # Without an extension, the error is alone.
            outputs = self.error_outputs("xeusr_ed_h(1)")
            self.assertEqual(
                [msg["msg_type"] for msg in outputs],
                ["error"],
            )

            comm_id, reply = self.open_error_data_comm()
            self.assertEqual(reply["msg_type"], "comm_msg")
            self.assertEqual(
                reply["content"]["data"],
                {"version": 1, "formats": [1]},
            )

            try:
                # The data comes before the error.
                outputs = self.error_outputs("xeusr_ed_h(1)")
                self.assertEqual(
                    [msg["msg_type"] for msg in outputs],
                    ["display_data", "error"],
                )

                bundle = outputs[0]["content"]["data"]
                self.assertEqual(
                    set(bundle),
                    {self.ERROR_DATA_MIME_TYPE, "text/plain"},
                )
                # Empty: the error has the text.
                self.assertEqual(bundle["text/plain"], "")

                data = bundle[self.ERROR_DATA_MIME_TYPE]
                error = outputs[1]["content"]
                self.assertEqual(data["version"], 1)
                self.assertEqual(data["ename"], error["ename"])
                self.assertEqual(data["evalue"], error["evalue"])

                condition = data["conditions"][0]
                self.assertEqual(condition["call"], "xeusr_ed_h(1)")
                self.assertEqual(
                    condition["message"],
                    [
                        {"text": "Can't use "},
                        {"text": "x", "classes": ["arg"]},
                        {"text": "."},
                    ],
                )
                self.assertEqual(
                    condition["bullets"],
                    [{
                        "type": "info",
                        "text": [
                            {"text": "It is "},
                            {"text": "numeric", "classes": ["cls"]},
                            {"text": "."},
                        ],
                    }],
                )
                frames = data["frames"]
                self.assertEqual(frames[-1]["call"], "xeusr_ed_h(1)")
                self.assertTrue(frames[-1]["error"])
                self.assertEqual(frames[-1]["location"]["line"], 1)
            finally:
                self.close_error_data_comm(comm_id)

            # Once the extension closed its comm, the error is alone again.
            outputs = self.error_outputs("xeusr_ed_h(1)")
            self.assertEqual(
                [msg["msg_type"] for msg in outputs],
                ["error"],
            )
        finally:
            self.execute_comm_helper(code="rm(xeusr_ed_h)")

    def test_uncaught_error_handlers(self):
        self.execute_comm_helper(code="""
            xeusr_ue_seen <- character()
            xeusr_ue_stop <- .xr.api.on_uncaught_error(function(cnd) {
                xeusr_ue_seen <<- c(xeusr_ue_seen, conditionMessage(cnd))
                .xr.api.display_data(
                    list("text/plain" = paste("Seen:", conditionMessage(cnd)))
                )
            })
        """)

        try:
            # What a handler displays shows before the error, for stop()
            # and for rlang's errors, such as cli's.
            for code, message in [
                ('stop("XEUSR_UE_STOP")', "XEUSR_UE_STOP"),
                ('cli::cli_abort("XEUSR_UE_CLI")', "XEUSR_UE_CLI"),
            ]:
                with self.subTest(code=code):
                    outputs = self.error_outputs(code)
                    self.assertEqual(
                        [msg["msg_type"] for msg in outputs],
                        ["display_data", "error"],
                    )
                    # cli's messages carry its styles.
                    seen = outputs[0]["content"]["data"]["text/plain"]
                    self.assertTrue(seen.startswith("Seen: "))
                    self.assertIn(message, seen)
                    self.assertIn(message, outputs[1]["content"]["evalue"])

            # Errors that are caught are not uncaught.
            self.flush_channels()
            reply, messages = self.execute_helper(code="""
                invisible(try(stop("XEUSR_UE_TRY"), silent = TRUE))
                tryCatch(stop("XEUSR_UE_CAUGHT"), error = function(e) NULL)
                xeusr_ue_seen
            """)
            self.assertEqual(reply["content"]["status"], "ok")
            self.assertEqual(
                [msg["msg_type"] for msg in messages
                 if msg["msg_type"] == "display_data"],
                [],
            )

            # Code R cannot parse ends the cell with an uncaught error.
            outputs = self.error_outputs("1 +* 2")
            self.assertEqual(
                [msg["msg_type"] for msg in outputs],
                ["display_data", "error"],
            )
            self.assertIn(
                "unexpected '*'",
                outputs[0]["content"]["data"]["text/plain"],
            )

            # Once stopped, the error is alone.
            self.execute_comm_helper(code="xeusr_ue_stop()")
            outputs = self.error_outputs('stop("XEUSR_UE_AFTER")')
            self.assertEqual(
                [msg["msg_type"] for msg in outputs],
                ["error"],
            )
        finally:
            self.execute_comm_helper(
                code="xeusr_ue_stop(); rm(xeusr_ue_seen, xeusr_ue_stop)"
            )

    def test_error_data_from_an_uncaught_error_handler(self):
        self.execute_comm_helper(code="""
            xeusr_eh_stop <- .xr.api.on_uncaught_error(function(cnd) {
                data <- .xr.api.error_data(cnd)
                calls <- vapply(data$frames, `[[`, character(1L), "call")
                lines <- vapply(
                    data$frames,
                    function(frame) frame$location$line %||% NA_integer_,
                    integer(1L)
                )
                .xr.api.display_data(list("text/plain" = paste(
                    paste0(calls, "@", lines),
                    collapse = " "
                )))
            })
        """)

        try:
            # Without an extension, the handler gets the calls that led
            # to the error, and where each is in the cell.
            outputs = self.error_outputs("""xeusr_eh_f <- function() {
                stop("XEUSR_EH")
            }
            xeusr_eh_f()""")
            self.assertEqual(
                [msg["msg_type"] for msg in outputs],
                ["display_data", "error"],
            )
            self.assertEqual(
                outputs[0]["content"]["data"]["text/plain"],
                'xeusr_eh_f()@4 stop("XEUSR_EH")@2',
            )
        finally:
            self.execute_comm_helper(
                code="xeusr_eh_stop(); rm(xeusr_eh_stop)"
            )

    def test_error_data_from_a_calling_handler(self):
        self.execute_comm_helper(code="""
            xeusr_ch_show <- function(cnd) {
                data <- .xr.api.error_data(cnd)
                calls <- vapply(data$frames, `[[`, character(1L), "call")
                lines <- vapply(
                    data$frames,
                    function(frame) frame$location$line %||% NA_integer_,
                    integer(1L)
                )
                classes <- unlist(lapply(
                    data$conditions[[1L]]$message, `[[`, "classes"
                ))
                .xr.api.display_data(list("text/plain" = paste(
                    c(paste0(calls, "@", lines), classes),
                    collapse = " "
                )))
            }
        """)

        try:
            # The handler gets the calls that led to the error, where each is
            # in the cell, and cli's markup, and not the code that catches.
            for error, expected in [
                ('stop("XEUSR_CH")', 'xeusr_ch_f()@5 stop("XEUSR_CH")@2'),
                ('cli::cli_abort("{.file a}")', "xeusr_ch_f()@5 file"),
            ]:
                with self.subTest(error=error):
                    self.flush_channels()
                    reply, messages = self.execute_helper(
                        code=f"""xeusr_ch_f <- function() {{
                            {error}
                        }}
                        rlang::try_fetch({{
                            xeusr_ch_f()
                        }}, error = xeusr_ch_show)
                        invisible()"""
                    )
                    self.assertEqual(reply["content"]["status"], "ok")
                    self.assertEqual(
                        [
                            msg["content"]["data"]["text/plain"]
                            for msg in messages
                            if msg["msg_type"] == "display_data"
                        ],
                        [expected],
                    )

            # A handler that returns leaves the error to end the cell. R
            # keeps no location for a call that is an argument, without
            # braces.
            outputs = self.error_outputs("""
                withCallingHandlers(xeusr_ch_f(), error = xeusr_ch_show)
            """)
            self.assertEqual(
                [msg["msg_type"] for msg in outputs],
                ["display_data", "error"],
            )
            self.assertEqual(
                outputs[0]["content"]["data"]["text/plain"],
                "xeusr_ch_f()@NA file",
            )

            # So does a global calling handler.
            self.execute_comm_helper(
                code="globalCallingHandlers(error = xeusr_ch_show)"
            )
            outputs = self.error_outputs("xeusr_ch_f()")
            self.assertEqual(
                [msg["msg_type"] for msg in outputs],
                ["display_data", "error"],
            )
            self.assertEqual(
                outputs[0]["content"]["data"]["text/plain"],
                "xeusr_ch_f()@1 file",
            )
        finally:
            # Removes the test's global handler, and keeps the kernel's.
            self.execute_comm_helper(code="""
                xeusr_ch_handlers <- globalCallingHandlers(NULL)
                globalCallingHandlers(Filter(
                    function(h) !identical(h, xeusr_ch_show),
                    xeusr_ch_handlers
                ))
                rm(xeusr_ch_show, xeusr_ch_f, xeusr_ch_handlers)
            """)

    def test_missing_package(self):
        # The advice for JupyterLite is only for WebAssembly (#301).
        self.flush_channels()
        reply, messages = self.execute_helper(code="library(xeusrNoSuchPackage)")
        self.assertEqual(reply["content"]["ename"], "packageNotFoundError")
        self.assertEqual(
            [m["msg_type"] for m in messages if m["msg_type"] == "display_data"], []
        )

    def test_uncaught_error_handlers_only_observe(self):
        self.execute_comm_helper(code="""
            xeusr_uo_stops <- list(
                .xr.api.on_uncaught_error(function(cnd) {
                    # The cell's restart is not available.
                    invokeRestart("xeusr_recover", 42L)
                }),
                .xr.api.on_uncaught_error(function(cnd) {
                    # A jump stops at the handler.
                    invokeRestart("abort")
                }),
                .xr.api.on_uncaught_error(function(cnd) {
                    calls <- vapply(sys.calls(), deparse1, character(1L))
                    .xr.api.display_data(list("text/plain" = paste(
                        "Seen:", conditionMessage(cnd),
                        "xeusr_uo_f()" %in% calls
                    )))
                })
            )
        """)

        try:
            # The error is reported, after the last handler, which sees
            # the stack of the error.
            outputs = self.error_outputs("""
                xeusr_uo_f <- function() stop("XEUSR_UO")
                withRestarts(
                    xeusr_uo_f(),
                    xeusr_recover = function(value) value
                )
            """)
            self.assertEqual(
                [msg["msg_type"] for msg in outputs],
                ["display_data", "error"],
            )
            self.assertEqual(
                outputs[0]["content"]["data"]["text/plain"],
                "Seen: XEUSR_UO TRUE",
            )
            self.assertIn("XEUSR_UO", outputs[1]["content"]["evalue"])
        finally:
            self.execute_comm_helper(code="""
                for (xeusr_uo_stop in xeusr_uo_stops) xeusr_uo_stop()
                rm(xeusr_uo_stop, xeusr_uo_stops, xeusr_uo_f)
            """)
    def test_parse_error_reaches_uncaught_error_handlers(self):
        # Handlers of uncaught errors get the error of code R cannot parse,
        # wrong or incomplete, with its fields, even after a handler that
        # jumps.
        self.execute_comm_helper(code="""
            xeusr_pu_stops <- list(
                .xr.api.on_uncaught_error(function(cnd) {
                    invokeRestart("abort")
                }),
                .xr.api.on_uncaught_error(function(cnd) {
                    .xr.api.display_data(list("text/plain" = paste(
                        class(cnd)[[1L]], deparse(cnd$code), cnd$filename,
                        cnd$line, cnd$column, cnd$reason, cnd$incomplete,
                        sep = " | "
                    )))
                })
            )
        """)

        try:
            cases = [
                ("1 +* 2", r"1 \| 4 \| unexpected '\*' \| FALSE"),
                ("f(", r"2 \| 0 \| unexpected end of input \| TRUE"),
                ('x <- "abc', r"1 \| 6 \| unexpected INCOMPLETE_STRING \| TRUE"),
                (
                    "x |> f(_)",
                    r"1 \| 6 \| pipe placeholder can only be used as a "
                    r"named argument \| FALSE",
                ),
            ]
            for code, fields in cases:
                with self.subTest(code=code):
                    outputs = self.error_outputs(code)
                    self.assertEqual(
                        [msg["msg_type"] for msg in outputs],
                        ["display_data", "error"],
                    )
                    seen = outputs[0]["content"]["data"]["text/plain"]
                    self.assertRegex(
                        seen,
                        r"^xeusr_parse_error \| "
                        + re.escape(json.dumps(code))
                        + r" \| cell-\d+\.R \| "
                        + fields
                        + "$",
                    )
                    self.assertEqual(
                        outputs[1]["content"]["ename"], "xeusr_parse_error"
                    )
        finally:
            self.execute_comm_helper(code="""
                for (xeusr_pu_stop in xeusr_pu_stops) xeusr_pu_stop()
                rm(xeusr_pu_stop, xeusr_pu_stops)
            """)

    def test_parse_error_reaches_global_calling_handlers(self):
        # As in R's console, global calling handlers see the error of code
        # R cannot parse, which keeps what happened.
        self.execute_comm_helper(code="""
            xeusr_pe_seen <- list()
            globalCallingHandlers(error = function(cnd) {
                xeusr_pe_seen[[length(xeusr_pe_seen) + 1L]] <<- cnd
            })
        """)

        try:
            for code in ["x <- 1\ny <- 1 +* 2", "f("]:
                with self.subTest(code=code):
                    outputs = self.error_outputs(code)
                    self.assertEqual(
                        [msg["msg_type"] for msg in outputs],
                        ["error"],
                    )

            self.assert_text_result(
                "vapply(xeusr_pe_seen, function(cnd) class(cnd)[[1L]], character(1L))",
                '[1] "xeusr_parse_error" "xeusr_parse_error"',
            )
            self.assert_text_result(
                "with(xeusr_pe_seen[[1L]], paste(line, column, reason, incomplete))",
                '[1] "2 9 unexpected \'*\' FALSE"',
            )
            self.assert_text_result(
                "with(xeusr_pe_seen[[2L]], paste(code, line, column, reason, incomplete))",
                '[1] "f( 2 0 unexpected end of input TRUE"',
            )
            self.assert_text_result(
                "identical(xeusr_pe_seen[[1L]]$code, 'x <- 1\\ny <- 1 +* 2')",
                "[1] TRUE",
            )
            self.assert_text_result(
                "is.null(conditionCall(xeusr_pe_seen[[1L]]))",
                "[1] TRUE",
            )
        finally:
            self.execute_comm_helper(code="""
                invisible(globalCallingHandlers(NULL))
                rm(xeusr_pe_seen)
            """)

    def test_parse_error_without_a_graphics_device(self):
        # Code R cannot parse never runs: the cell opens no graphics device,
        # and one that cannot open doesn't replace the parser's error. The
        # requests that set and restore pdf() are silent, so open none.
        def silent(code):
            reply, _ = self.execute_request_helper(code, silent=True)
            self.assertEqual(reply["content"]["status"], "ok", reply["content"])

        silent("""
            xeusr_pe_device <- NULL
            globalCallingHandlers(error = function(cnd) {
                xeusr_pe_device <<- class(cnd)[[1L]]
            })
            trace(
                "pdf",
                quote(stop("XEUSR_PE_NO_DEVICE")),
                where = asNamespace("grDevices"),
                print = FALSE
            )
        """)

        try:
            self.flush_channels()
            reply, messages = self.execute_helper(code="1 +* 2")
            self.assertEqual(reply["content"]["status"], "error")
            self.assertEqual(reply["content"]["ename"], "xeusr_parse_error")
            self.assertNotIn("XEUSR_PE_NO_DEVICE", reply["content"]["evalue"])

            # Code that runs needs the device: the test's pdf() fails.
            reply, _ = self.execute_helper(code="1 + 1")
            self.assertEqual(reply["content"]["status"], "error")
        finally:
            silent("""
                untrace("pdf", where = asNamespace("grDevices"))
                invisible(globalCallingHandlers(NULL))
            """)

        # The global handler saw the parse error.
        self.assert_text_result("xeusr_pe_device", '[1] "xeusr_parse_error"')
        self.execute_comm_helper(code="rm(xeusr_pe_device)")

    def test_parse_error_is_rlang_last_error(self):
        try:
            self.execute_comm_helper(code="rlang::global_entrace()")
            self.error_outputs('stop("XEUSR_PE_BEFORE")')
            self.error_outputs("1 +* 2")

            # The parse error, not the error before it.
            self.assert_text_result(
                "grepl(\"unexpected '*'\", conditionMessage(rlang::last_error()), fixed = TRUE)",
                "[1] TRUE",
            )
        finally:
            self.execute_comm_helper(code="invisible(globalCallingHandlers(NULL))")

    def test_error_data_option(self):
        try:
            # TRUE: always, without an extension.
            self.execute_comm_helper(
                code="options(xeusr.error_data = TRUE)"
            )
            outputs = self.error_outputs('stop("boom")')
            self.assertEqual(
                [msg["msg_type"] for msg in outputs],
                ["display_data", "error"],
            )
            data = outputs[0]["content"]["data"][self.ERROR_DATA_MIME_TYPE]
            self.assertEqual(data["conditions"][0]["message"], [{"text": "boom"}])

            # Code R cannot parse: where R's parser reports the error, in
            # the cell that has the code.
            reply, messages = self.execute_helper(code="x <- 1\ny <- 1 +* 2")
            count = reply["content"]["execution_count"]
            data = [
                msg["content"]["data"][self.ERROR_DATA_MIME_TYPE]
                for msg in messages if msg["msg_type"] == "display_data"
            ][0]
            self.assertEqual(data["ename"], "xeusr_parse_error")
            self.assertEqual(
                data["conditions"][0]["location"],
                {"cell": count, "line": 2, "column": 9},
            )
            self.assertEqual(data["frames"], [])

            # FALSE: never, even when an extension asks.
            self.execute_comm_helper(
                code="options(xeusr.error_data = FALSE)"
            )
            comm_id, _ = self.open_error_data_comm()
            try:
                outputs = self.error_outputs('stop("boom")')
                self.assertEqual(
                    [msg["msg_type"] for msg in outputs],
                    ["error"],
                )
            finally:
                self.close_error_data_comm(comm_id)
        finally:
            self.execute_comm_helper(
                code="options(xeusr.error_data = NULL)"
            )

    def test_errors_show_as_in_a_console(self):
        self.execute_comm_helper(code="""
            xeusr_bt_f <- function() xeusr_bt_g()
            xeusr_bt_g <- function() stop("boom")
        """)

        try:
            self.flush_channels()
            reply, messages = self.execute_helper("xeusr_bt_f()")
            content = self.assert_error_reply(reply, messages, "simpleError", "boom")

            self.assertEqual(content["traceback"], ["Error in xeusr_bt_g() : boom"])
            self.assertEqual([m["msg_type"] for m in messages], ["error"])

            trace = self.r_traceback()
            self.assertIn("xeusr_bt_f()", trace)
            self.assertIn("xeusr_bt_g()", trace)
        finally:
            self.execute_comm_helper(code="rm(xeusr_bt_f, xeusr_bt_g)")

    def test_cli_writes_no_hyperlinks(self):
        # cli writes hyperlinks when it detects a terminal that supports
        # them, as when Jupyter is started from one, or when asked to.
        self.execute_comm_helper(code="""
            xeusr_old_env <- Sys.getenv("R_CLI_HYPERLINKS", unset = NA)
            Sys.setenv(R_CLI_HYPERLINKS = "true")
            xeusr_bt_f <- function() rlang::abort("boom")
        """)

        try:
            self.assert_text_result("cli::ansi_has_hyperlink_support()", "[1] FALSE")

            self.flush_channels()
            reply, messages = self.execute_helper("xeusr_bt_f()")
            content = self.assert_error_reply(reply, messages, "rlang_error", "boom")

            # rlang's header names the cell, without an OSC 8 hyperlink.
            self.assertNotIn("\x1b]8;", "\n".join(content["traceback"]))
        finally:
            self.execute_comm_helper(code="""
                if (is.na(xeusr_old_env)) {
                    Sys.unsetenv("R_CLI_HYPERLINKS")
                } else {
                    Sys.setenv(R_CLI_HYPERLINKS = xeusr_old_env)
                }
                rm(xeusr_old_env, xeusr_bt_f)
            """)

    def test_rlang_error_report(self):
        self.execute_comm_helper(code="""
            xeusr_bt_inner <- function() {
                cli::cli_abort(c("Can't do {.emph it}.", i = "Some info."))
            }
            xeusr_bt_outer <- function() {
                withCallingHandlers(
                    xeusr_bt_inner(),
                    error = function(e) rlang::abort("Outer failed.", parent = e)
                )
            }
        """)

        try:
            self.flush_channels()
            reply, messages = self.execute_helper("xeusr_bt_outer()")
            content = reply["content"]
            content = self.assert_error_reply(
                reply, messages, "rlang_error", content["evalue"]
            )

            # evalue is plain text; the traceback keeps cli's styles.
            self.assertNotIn("\x1b", content["evalue"])
            self.assertIn("Caused by error in `xeusr_bt_inner()`:", content["evalue"])

            header = [re.sub(r"\x1b\[[0-9;]*m", "", line) for line in content["traceback"]]
            self.assertTrue(header[0].startswith("Error in `xeusr_bt_outer()`"), header)
            self.assertIn("! Outer failed.", header)
            self.assertIn("Caused by error in `xeusr_bt_inner()`:", header)
            self.assertIn("! Can't do it.", header)

            self.assertEqual(
                header[-1],
                "Run `rlang::last_trace()` to see where the error occurred.",
            )

            # rlang_backtrace_on_error asks for more, as in a console.
            self.execute_comm_helper(
                code='xeusr_old <- options(rlang_backtrace_on_error = "branch")'
            )
            self.flush_channels()
            reply, messages = self.execute_helper("xeusr_bt_outer()")
            self.execute_comm_helper(code="options(xeusr_old); rm(xeusr_old)")
            header = [
                re.sub(r"\x1b\[[0-9;]*m", "", line)
                for line in reply["content"]["traceback"]
            ]
            self.assertIn("Backtrace:", header)
            self.assertTrue(
                any("xeusr_bt_inner()" in line for line in header[header.index("Backtrace:"):]),
                header,
            )
        finally:
            self.execute_comm_helper(code="rm(xeusr_bt_inner, xeusr_bt_outer)")

    def test_native_error_presentation_single_error(self):

        cases = [
            ('stop("ouch")', "simpleError", "ouch"),
            (
                'sqrt("a")',
                "simpleError",
                "non-numeric argument to mathematical function",
            ),
            (
                'local({ old <- options(warn = 2); on.exit(options(old)); warning("ww") })',
                "simpleError",
                "(converted from warning) ww",
            ),
            # rlang prints uncaught errors itself unless
            # show.error.messages is FALSE.
            ('rlang::abort("rlang error")', "rlang_error", "rlang error"),
            (
                'f <- function() rlang::abort("classed", class = "xeusr_error"); f()',
                "xeusr_error",
                "classed",
            ),
        ]

        for code, ename, evalue in cases:
            with self.subTest(code=code):
                self.flush_channels()

                reply, messages = self.execute_helper(code=code)

                self.assert_error_reply(reply, messages, ename, evalue)

                self.assertEqual(
                    [m["msg_type"] for m in messages],
                    ["error"],
                    messages,
                )

        # cli's evalue keeps cli's formatting: only the messages are
        # checked here.
        self.flush_channels()

        reply, messages = self.execute_helper(code='cli::cli_abort("cli error")')

        self.assertEqual(reply["content"]["status"], "error")
        self.assertEqual(
            [m["msg_type"] for m in messages],
            ["error"],
            messages,
        )

        self.assert_show_error_messages("TRUE")

    def test_native_parse_error(self):

        # R's own parse message, with the cell's file, line and column.
        cases = [
            ("1 +* 2", r"cell-\d+\.R:1:4: unexpected '\*'\n1: 1 \+\*\n"),
            ("x <- 1\ny <- )", r"cell-\d+\.R:2:6: unexpected '\)'\n1: x <- 1\n2: y <- \)\n"),
            ("f <- function(", r"cell-\d+\.R:2:0: unexpected end of input\n"),
        ]

        for code, evalue in cases:
            with self.subTest(code=code):
                self.flush_channels()

                reply, messages = self.execute_helper(code=code)

                content = reply["content"]

                self.assertEqual(content["status"], "error")
                self.assertEqual(content["ename"], "xeusr_parse_error")
                self.assertRegex(content["evalue"], evalue)
                # As R's console prints it.
                self.assertRegex(
                    "\n".join(content["traceback"]),
                    "^Error: " + evalue,
                )
                self.assertEqual(
                    [m["msg_type"] for m in messages],
                    ["error"],
                    messages,
                )
                self.assertEqual(messages[0]["content"]["evalue"], content["evalue"])

    def test_native_error_presentation_preserves_r_state(self):

        self.assert_native_error('stop("ouch")', "simpleError", "ouch")

        self.assert_text_result("geterrmessage()", '[1] "Error: ouch\\n"')
        self.assert_text_result("length(.Traceback) > 0L", "[1] TRUE")
        self.assert_show_error_messages("TRUE")

        # try() relies on show.error.messages to print.
        self.flush_channels()

        reply, messages = self.execute_helper(code='invisible(try(stop("in try")))')

        self.assertEqual(reply["content"]["status"], "ok")
        self.assertIn(
            "Error in try(stop(\"in try\")) : in try",
            self.stream_text(messages, "stderr"),
        )

    def test_native_error_presentation_user_setting(self):

        try:
            self.execute_comm_helper(code="options(show.error.messages = FALSE)")

            # The protocol still requires an error reply.
            self.assert_native_error(
                'stop("user disabled")',
                "simpleError",
                "user disabled",
            )

            self.assert_show_error_messages("FALSE")

        finally:
            self.execute_comm_helper(code="options(show.error.messages = TRUE)")

    def test_native_error_presentation_deferred_warnings(self):

        self.flush_channels()

        reply, messages = self.execute_helper(code="""
            local({
                f <- function() {
                    warning("XEUSR_DEFERRED_WARNING")
                    stop("after warning")
                }
                f()
            })
        """)

        self.assert_error_reply(reply, messages, "simpleError", "after warning")

        stderr = self.stream_text(messages, "stderr")

        self.assertIn("XEUSR_DEFERRED_WARNING", stderr)
        self.assertNotIn("after warning", stderr)
        self.assert_show_error_messages("TRUE")

    def test_native_error_presentation_handled_errors(self):

        # Errors handled before reaching the top level are unaffected.
        for code, expected in [
            (
                'tryCatch(stop("caught"), error = function(e) "handled")',
                '[1] "handled"',
            ),
            (
                """
                withRestarts(
                    withCallingHandlers(
                        stop("restarted"),
                        error = function(e) invokeRestart("xeusr_restart")
                    ),
                    xeusr_restart = function() "recovered"
                )
                """,
                '[1] "recovered"',
            ),
        ]:
            with self.subTest(code=code):
                self.flush_channels()

                reply, messages = self.execute_helper(code=code)

                self.assertEqual(reply["content"]["status"], "ok")
                self.assertEqual(self.stream_text(messages, "stderr"), "")
                self.assertIn(
                    expected,
                    [
                        m["content"]["data"]["text/plain"]
                        for m in messages
                        if m["msg_type"] == "execute_result"
                    ],
                )

        # R's default handler jumps to a browser restart rather than
        # top level: the error does not terminate the cell, so R's
        # console presentation is kept.
        self.flush_channels()

        reply, messages = self.execute_helper(code="""
            withRestarts(
                stop("to browser restart"),
                browser = function() cat("XEUSR_RESTARTED\\n")
            )
        """)

        self.assertEqual(reply["content"]["status"], "ok")
        self.assertIn(
            "to browser restart",
            self.stream_text(messages, "stderr"),
        )
        self.assertIn("XEUSR_RESTARTED", self.stream_text(messages, "stdout"))
        self.assert_show_error_messages("TRUE")

    def test_native_error_presentation_signal_condition(self):

        # signalCondition() runs global calling handlers and returns:
        # nothing is suppressed, and later errors in the same expression
        # are still printed.
        self.flush_channels()

        reply, messages = self.execute_helper(code="""
            local({
                signalCondition(simpleError("XEUSR_SIGNALLED"))
                invisible(try(stop("XEUSR_AFTER_SIGNAL")))
                "completed"
            })
        """)

        self.assertEqual(reply["content"]["status"], "ok")
        self.assertIn("XEUSR_AFTER_SIGNAL", self.stream_text(messages, "stderr"))
        self.assert_show_error_messages("TRUE")

    def test_native_error_presentation_abort_restart(self):

        # source(catch.aborts = TRUE) establishes an abort restart: R's
        # default handler jumps there and the script continues, so the
        # error keeps its console presentation.
        self.flush_channels()

        reply, messages = self.execute_helper(code="""
            local({
                file <- tempfile(fileext = ".R")
                on.exit(unlink(file))
                writeLines(
                    c(
                        'stop("XEUSR_SOURCED_ERROR")',
                        'cat("XEUSR_CONTINUED\\n")',
                        'invisible(try(stop("XEUSR_LATER_TRY")))'
                    ),
                    file
                )
                source(file, catch.aborts = TRUE)
            })
        """)

        self.assertEqual(reply["content"]["status"], "ok", reply["content"])

        stderr = self.stream_text(messages, "stderr")

        self.assertIn("XEUSR_SOURCED_ERROR", stderr)
        self.assertIn("XEUSR_LATER_TRY", stderr)
        self.assertIn("XEUSR_CONTINUED", self.stream_text(messages, "stdout"))
        self.assert_show_error_messages("TRUE")

    def test_native_error_presentation_secondary_error(self):

        # An error raised while unwinding (on.exit) must not hide the
        # terminating error: the reply keeps the original condition, and
        # R presents the secondary error on the console.
        self.flush_channels()

        reply, messages = self.execute_helper(code="""
            local({
                f <- function() {
                    on.exit(stop("XEUSR_CLEANUP_FAILED"))
                    stop("XEUSR_ORIGINAL")
                }
                f()
            })
        """)

        self.assert_error_reply(reply, messages, "simpleError", "XEUSR_ORIGINAL")

        stderr = self.stream_text(messages, "stderr")

        self.assertIn("XEUSR_CLEANUP_FAILED", stderr)
        self.assertNotIn("XEUSR_ORIGINAL", stderr)
        self.assert_show_error_messages("TRUE")

    def test_native_error_presentation_option_error(self):

        try:
            self.execute_comm_helper(code="""
                options(error = function() {
                    cat("XEUSR_OPTION_ERROR", geterrmessage())
                })
            """)

            self.flush_channels()

            reply, messages = self.execute_helper(code='stop("with handler")')

            self.assert_error_reply(reply, messages, "simpleError", "with handler")

            self.assertIn(
                "XEUSR_OPTION_ERROR Error: with handler",
                self.stream_text(messages, "stdout"),
            )
            self.assertNotIn("with handler", self.stream_text(messages, "stderr"))

        finally:
            self.execute_comm_helper(code="options(error = NULL)")

        self.assert_show_error_messages("TRUE")

    def test_native_error_presentation_handler_order(self):

        # Ensure the kernel's handlers are registered.
        self.assert_text_result("1L", "[1] 1")

        try:
            self.execute_comm_helper(code="""
                globalCallingHandlers(
                    error = function(cnd) cat("XEUSR_USER_HANDLER\\n")
                )
            """)

            # The kernel's error handler remains the last error handler.
            self.assert_text_result(
                """
                local({
                    h <- globalCallingHandlers()
                    h <- h[names(h) == "error"]
                    identical(h[[length(h)]], .xr.runtime$conditions_handle_error)
                })
                """,
                "[1] TRUE",
            )

            self.flush_channels()

            reply, messages = self.execute_helper(code='stop("ordered")')

            self.assert_error_reply(reply, messages, "simpleError", "ordered")
            self.assertIn("XEUSR_USER_HANDLER", self.stream_text(messages, "stdout"))
            self.assertNotIn("ordered", self.stream_text(messages, "stderr"))

        finally:
            # Remove the user handler, the most recently registered.
            self.execute_comm_helper(code="""
                local({
                    h <- globalCallingHandlers(NULL)
                    do.call(globalCallingHandlers, h[-1L])
                })
            """)

        self.assert_show_error_messages("TRUE")

    def test_native_error_presentation_interrupt(self):

        try:
            # Interrupt while R's default handler runs options(error),
            # with console presentation suppressed.
            self.execute_comm_helper(code="""
                options(error = function() {
                    cat("XEUSR_INTERRUPT_READY\\n")
                    Sys.sleep(10)
                })
            """)

            reply, _ = self.execute_interrupt_helper('stop("before interrupt")')

            self.assertEqual(reply["content"]["status"], "error")

        finally:
            self.execute_comm_helper(code="options(error = NULL)")

        self.assert_show_error_messages("TRUE")
        self.assert_text_result("6L * 7L", "[1] 42")

    def test_native_error_presentation_browser(self):

        reply, messages, prompts = self.execute_stdin_helper(
            """
            local({
                f <- function() {
                    browser()
                    42L
                }
                f()
            })
            """,
            [
                'stop("XEUSR_BROWSER_ERROR")',
                'getOption("show.error.messages")',
                "c",
            ],
        )

        self.assertEqual(reply["content"]["status"], "ok", reply["content"])
        self.assertTrue(all(p.startswith("Browse[") for p in prompts), prompts)

        # Errors at the browser prompt return to the browser: R's console
        # presentation is the only one.
        self.assertIn("XEUSR_BROWSER_ERROR", self.stream_text(messages, "stderr"))
        self.assertEqual(
            [m for m in messages if m["msg_type"] == "error"],
            [],
        )
        self.assertIn("[1] TRUE", self.stream_text(messages, "stdout"))
        self.assert_show_error_messages("TRUE")

    def test_task_callbacks_browser(self):
        # A callback receives what is typed at a browser() prompt as it is,
        # including while R prints a value (#305).
        self.assert_execute_ok("""
            seen <- character()
            print.xeusr_browse <- function(x, ...) browser()
            invisible(addTaskCallback(function(expr, value, ok, visible) {
              seen <<- c(seen, paste(deparse(expr)[1], visible))
              TRUE
            }, name = "browse"))
            seen <- character()
        """)

        try:
            reply, _, _ = self.execute_stdin_helper(
                "structure(1, class = 'xeusr_browse')\n2",
                ["10 + 1", "c"],
            )
            self.assertEqual(reply["content"]["status"], "ok", reply["content"])

            messages = self.assert_execute_ok("writeLines(seen)")
            self.assertEqual(
                self.stream_text(messages, "stdout").splitlines(),
                [
                    "seen <- character() FALSE",
                    "10 + 1 TRUE",
                    'structure(1, class = "xeusr_browse") TRUE',
                    "2 TRUE",
                ],
            )
        finally:
            self.execute_helper(
                code="invisible(removeTaskCallback('browse'))\n"
                "rm(print.xeusr_browse, seen)"
            )

    def test_native_error_presentation_recover(self):

        try:
            self.execute_comm_helper(code="options(error = recover)")

            # Leave the recover() menu immediately.
            reply, messages, prompts = self.execute_stdin_helper(
                'local({ g <- function() stop("XEUSR_RECOVER"); g() })',
                ["0"],
            )

            self.assertEqual(prompts, ["Selection: "])
            self.assert_error_reply(
                reply, messages, "simpleError", "XEUSR_RECOVER"
            )
            self.assertNotIn("XEUSR_RECOVER", self.stream_text(messages, "stderr"))

            # Browse a frame: presentation is restored at the nested
            # prompt, so errors there are printed.
            reply, messages, prompts = self.execute_stdin_helper(
                'local({ g <- function() stop("XEUSR_RECOVER"); g() })',
                [
                    "1",
                    'getOption("show.error.messages")',
                    'stop("XEUSR_IN_FRAME")',
                    "c",
                    "0",
                ],
            )

            self.assert_error_reply(
                reply, messages, "simpleError", "XEUSR_RECOVER"
            )
            self.assertIn("[1] TRUE", self.stream_text(messages, "stdout"))
            self.assertIn("XEUSR_IN_FRAME", self.stream_text(messages, "stderr"))

        finally:
            self.execute_comm_helper(code="options(error = NULL)")

        self.assert_show_error_messages("TRUE")


@unittest.skipUnless(sys.platform == "win32", "Requires a Windows console")
class WindowsConsoleTests(unittest.TestCase):
    def test_ctrl_break_without_jupyter_interrupt_event(self):
        console_test = "XEUSR_TEST_CTRL_BREAK_CONSOLE"
        if console_test not in os.environ:
            # CI may run without a console. Give the test and its kernel
            # a private one so GenerateConsoleCtrlEvent can reach the kernel.
            result = subprocess.run(
                [sys.executable, __file__,
                 "WindowsConsoleTests.test_ctrl_break_without_jupyter_interrupt_event"],
                creationflags=subprocess.CREATE_NEW_CONSOLE,
                env={**os.environ, console_test: "1"},
                capture_output=True,
                text=True,
                timeout=150,
            )
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            return

        with tempfile.TemporaryDirectory() as connection_dir:
            km = KernelManager(
                kernel_name="xr",
                connection_file=os.path.join(connection_dir, "kernel.json"),
            )
            km.write_connection_file()
            env = os.environ.copy()
            env.update({
                key: Template(value).safe_substitute(env)
                for key, value in km.kernel_spec.env.items()
            })
            env.pop("JPY_INTERRUPT_EVENT", None)
            env.pop("IPY_INTERRUPT_EVENT", None)
            env.pop(console_test)

            with subprocess.Popen(
                km.format_kernel_cmd(),
                env=env,
                creationflags=subprocess.CREATE_NEW_PROCESS_GROUP,
            ) as process:
                kc = km.client()
                try:
                    kc.start_channels()
                    kc.wait_for_ready(timeout=60)
                    stdout = ""
                    sent_break = False

                    def output_hook(msg):
                        nonlocal stdout, sent_break
                        if msg["msg_type"] != "stream":
                            return
                        stdout += msg["content"]["text"]
                        if not sent_break and "CTRL_BREAK_READY" in stdout:
                            os.kill(process.pid, signal.CTRL_BREAK_EVENT)
                            sent_break = True

                    reply = kc.execute_interactive(
                        """
                        caught <- tryCatch({
                            cat("CTRL_BREAK_READY\\n")
                            Sys.sleep(10)
                            FALSE
                        }, interrupt = function(cnd) TRUE)
                        stopifnot(caught)
                        """,
                        timeout=30,
                        output_hook=output_hook,
                    )
                    self.assertTrue(sent_break, stdout)
                    self.assertEqual(reply["content"]["status"], "ok", reply["content"])

                    kc.shutdown(restart=False)
                    self.assertEqual(process.wait(timeout=30), 0)
                finally:
                    kc.stop_channels()
                    if process.poll() is None:
                        process.kill()


class KernelShutdownTests(unittest.TestCase):

    def test_shutdown_with_live_comms(self):
        km, kc = start_new_kernel(kernel_name="xr")

        try:
            process = km.provisioner.process

            reply = kc.execute_interactive(
                """
                cm <- .xr.api.comm_manager()

                live_comms <- lapply(seq_len(100), function(i) {
                    comm <- cm$new_comm("xeusr_shutdown_test")
                    comm$open()
                    comm
                })

                ids <- vapply(
                    live_comms,
                    function(comm) comm$id,
                    character(1)
                )

                stopifnot(
                    all(ids %in% names(cm$get_comm_info()))
                )
                """,
                timeout=30,
                output_hook=lambda msg: None,
            )

            self.assertEqual(
                reply["content"]["status"],
                "ok",
                reply["content"],
            )

            # Request shutdown without automatic escalation
            # to forced process termination.
            kc.shutdown(restart=False)

            reply = kc.get_control_msg(timeout=30)

            self.assertEqual(
                reply["msg_type"],
                "shutdown_reply",
            )

            self.assertEqual(
                process.wait(timeout=30),
                0,
            )

        finally:
            kc.stop_channels()
            km.shutdown_kernel(now=True)



def install_hera(directory, version, namespace, code):
    """Installs a package named hera, for a test, and returns its library, for
    R_LIBS."""
    source = os.path.join(directory, "hera")
    library = os.path.join(directory, "library")
    os.makedirs(os.path.join(source, "R"))
    os.makedirs(library)

    with open(os.path.join(source, "DESCRIPTION"), "w") as f:
        f.write(
            "Package: hera\n"
            f"Version: {version}\n"
            "Title: A hera for Tests\n"
            "Description: A hera, for a test.\n"
            "License: MIT\n"
            "Authors@R: person('A', 'B', role = c('aut', 'cre'),"
            " email = 'a@b.c')\n"
        )
    with open(os.path.join(source, "NAMESPACE"), "w") as f:
        f.write(namespace)
    with open(os.path.join(source, "R", "hera.R"), "w") as f:
        f.write(code)

    subprocess.run(
        [shutil.which("R"), "CMD", "INSTALL", "-l", library, source],
        check=True,
        capture_output=True,
    )

    return library


class VisibleValuesTests(unittest.TestCase):
    """The visible values of a cell (#239): those whose class has a
    mime_bundle() method are rich wherever they are in the cell, and the
    others are printed, except the last one."""

    @classmethod
    def setUpClass(cls):
        cls.directory = tempfile.TemporaryDirectory()
        cls.addClassCleanup(cls.directory.cleanup)

        library = install_hera(
            cls.directory.name,
            version="1.0.0",
            namespace=(
                "export(mime_bundle, rich)\n"
                "S3method(mime_bundle, default)\n"
                "S3method(mime_bundle, rich)\n"
            ),
            code="""
                mime_bundle <- function(x, ...) UseMethod("mime_bundle")
                mime_bundle.default <- function(x, ...) {
                  list(data = list("text/plain" = "default"), metadata = list())
                }
                rich <- function(name, run = NULL) {
                  structure(list(name = name, run = run), class = "rich")
                }
                mime_bundle.rich <- function(x, ...) {
                  if (is.function(x$run)) x$run()
                  list(
                    data = list("text/plain" = x$name, "text/html" = "<b>rich</b>"),
                    metadata = list("text/html" = list(isolated = TRUE))
                  )
                }
            """,
        )

        cls.km, cls.kc = start_new_kernel(
            kernel_name="xr", env=dict(os.environ, R_LIBS=library)
        )
        cls.addClassCleanup(cls.km.shutdown_kernel, now=True)
        cls.addClassCleanup(cls.kc.stop_channels)

    def outputs(self, code, status="ok", on_stream=None):
        """The outputs of a cell, in order: the text of each stream, merged,
        and the text/plain of each value."""
        outputs = []

        def hook(msg):
            kind = msg["msg_type"]
            content = msg["content"]
            if kind == "stream":
                if outputs and outputs[-1][0] == content["name"]:
                    text = outputs.pop()[1] + content["text"]
                else:
                    text = content["text"]
                outputs.append((content["name"], text))
                if on_stream is not None:
                    on_stream(content["text"])
            elif kind in ("display_data", "execute_result"):
                data = content["data"]
                if "text/html" in data:
                    self.assertEqual(
                        content["metadata"], {"text/html": {"isolated": True}}
                    )
                    kind = f"rich {kind}"
                if "image/png" in data:
                    kind = "plot"
                outputs.append((kind, data["text/plain"]))
            elif kind == "error":
                outputs.append((kind, content["evalue"]))

        reply = self.kc.execute_interactive(code, timeout=30, output_hook=hook)
        self.assertEqual(reply["content"]["status"], status, reply["content"])
        return outputs

    def test_values_in_order(self):
        self.assertEqual(
            self.outputs("""
                rich("first")
                42L
                cat("text\\n")
                rich("second")
                invisible(rich("invisible"))
                x <- rich("assigned")
                rich("last")
            """),
            [
                ("rich display_data", "first"),
                ("stdout", "[1] 42\ntext\n"),
                ("rich display_data", "second"),
                ("rich execute_result", "last"),
            ],
        )

    def test_value_before_invisible_or_printed(self):
        self.assertEqual(
            self.outputs('rich("first")\nx <- 1'),
            [("rich display_data", "first")],
        )
        self.assertEqual(
            self.outputs('rich("first")\n42L'),
            [("rich display_data", "first"), ("execute_result", "[1] 42")],
        )

    def test_language_values_are_not_evaluated(self):
        # Including the empty symbol, which no function can be given.
        self.assertEqual(
            self.outputs("""
                quote(stop("evaluated"))
                quote(undefined)
                quote(expr = )
                1L
            """),
            [
                ("stdout", 'stop("evaluated")\nundefined\n\n'),
                ("execute_result", "[1] 1"),
            ],
        )

    def test_print_is_text(self):
        [(kind, _)] = self.outputs('for (i in 1:2) print(unclass(rich("x"))$name)')
        self.assertEqual(kind, "stdout")

    def test_last_value(self):
        self.assertEqual(
            self.outputs('rich("first")\n.Last.value$name'),
            [("rich display_data", "first"), ("execute_result", '[1] "first"')],
        )

    def test_plots_are_after_earlier_values(self):
        self.assertEqual(
            self.outputs('plot(1:3)\nrich("first")\nrich("last")'),
            [
                ("rich display_data", "first"),
                ("plot", "plot without title"),
                ("rich execute_result", "last"),
            ],
        )

    def test_error_after_value(self):
        self.assertEqual(
            self.outputs('rich("first")\nstop("no")\nrich("last")', "error"),
            [("rich display_data", "first"), ("error", "no")],
        )

    def test_error_in_method(self):
        # The cell stops there, as when print() fails in R's console.
        self.assertEqual(
            self.outputs(
                'rich("x", function() stop("method"))\ncat("not run")', "error"
            ),
            [("error", "method")],
        )
        self.assertEqual(self.outputs("42L"), [("execute_result", "[1] 42")])

    def test_output_and_warnings_of_method(self):
        # A warning shows with its value, not after what follows.
        code = """
            rich("x", function() {
                cat("printed\\n")
                warning("careful")
            })
        """
        for last, kind in [
            ("", "rich execute_result"),
            ('cat("after\\n")', "rich display_data"),
        ]:
            with self.subTest(kind):
                outputs = self.outputs(code + last)
                self.assertEqual(outputs[0], ("stdout", "printed\n"))
                self.assertEqual(outputs[1][0], "stderr")
                self.assertIn("careful", outputs[1][1])
                self.assertEqual(outputs[2], (kind, "x"))
                self.assertEqual(
                    outputs[3:], [("stdout", "after\n")] if last else []
                )
                self.assertEqual(self.outputs("invisible()"), [])

    def test_warnings_as_errors_in_method(self):
        self.outputs("old <- options(warn = 2)")
        try:
            [(kind, message)] = self.outputs(
                'rich("x", function() warning("careful"))\n42L', "error"
            )
        finally:
            self.outputs("options(old)")

        self.assertEqual(kind, "error")
        self.assertIn("careful", message)

    def test_interrupt_in_method(self):
        def interrupt(text):
            if "ready" in text:
                self.km.interrupt_kernel()

        outputs = self.outputs(
            """
            rich("x", function() {
                cat("ready\\n")
                Sys.sleep(20)
            })
            cat("not run\\n")
            """,
            "error",
            on_stream=interrupt,
        )
        # R's interrupt handler also ends the line on stderr.
        outputs = [output for output in outputs if output != ("stderr", "\n")]
        self.assertEqual(outputs, [("stdout", "ready\n"), ("error", "Interrupted")])
        self.assertEqual(self.outputs("42L"), [("execute_result", "[1] 42")])

    def test_silent(self):
        self.kc.execute('rich("first")\nrich("last")', silent=True)
        self.assertEqual(self.outputs("42L"), [("execute_result", "[1] 42")])


class RuntimeTests(unittest.TestCase):
    """The kernel's R runtime belongs to the kernel: it works without
    hera, and detaching tools:xeus-r leaves the kernel usable. Each test runs its own
    kernel."""

    def execute(self, kc, code):
        outputs = []

        def hook(msg):
            if msg["msg_type"] == "execute_result":
                outputs.append(msg["content"]["data"]["text/plain"])

        reply = kc.execute_interactive(code, timeout=30, output_hook=hook)
        self.assertEqual(reply["content"]["status"], "ok", reply["content"])
        return outputs

    def test_without_hera(self):
        km, kc = start_new_kernel(kernel_name="xr")

        try:
            # hera is optional: the kernel attaches it if it is installed.
            self.execute(
                kc,
                'if (isNamespaceLoaded("hera")) unloadNamespace("hera")',
            )

            # Values are still rendered.
            for _ in range(2):
                self.assertEqual(self.execute(kc, "1 + 1"), ["[1] 2"])

            for request in (kc.complete, kc.inspect):
                msg_id = request("rno", cursor_pos=3)
                reply = kc.get_shell_msg(timeout=30)
                self.assertEqual(reply["parent_header"]["msg_id"], msg_id)
                self.assertEqual(reply["content"]["status"], "ok")

        finally:
            kc.stop_channels()
            km.shutdown_kernel(now=True)

    def test_outdated_hera(self):
        # A package named hera older than the kernel supports, such as the
        # one bundled with xeus-r 0.11, is ignored, with a warning.
        with tempfile.TemporaryDirectory() as tmp:
            library = install_hera(
                tmp,
                version="0.6.0.9010",
                namespace="export(mime_bundle)\nS3method(mime_bundle, default)\n",
                code="""
                    mime_bundle <- function(x, ...) UseMethod('mime_bundle')
                    mime_bundle.default <- function(x, ...) list(
                      data = list('text/plain' = 'old hera'),
                      metadata = list()
                    )
                """,
            )

            env = dict(os.environ, R_LIBS=library)
            km, kc = start_new_kernel(kernel_name="xr", env=env)

            try:
                streams = []

                def hook(msg):
                    if msg["msg_type"] == "stream":
                        streams.append(msg["content"]["text"])

                reply = kc.execute_interactive(
                    '"hera" %in% loadedNamespaces()',
                    timeout=30,
                    output_hook=hook,
                )
                self.assertEqual(reply["content"]["status"], "ok")
                self.assertIn("too old for this kernel", "".join(streams))

                self.assertEqual(
                    self.execute(kc, '"hera" %in% loadedNamespaces()'),
                    ["[1] FALSE"],
                )

                # Loaded anyway, it doesn't show values.
                self.assertEqual(
                    self.execute(kc, "library(hera)\n1 + 1"),
                    ["[1] 2"],
                )

            finally:
                kc.stop_channels()
                km.shutdown_kernel(now=True)

    def test_detach_api(self):
        km, kc = start_new_kernel(kernel_name="xr")

        try:
            # The value of the cell's last expression is delivered through
            # tools:xeus-r, which is attached again first.
            self.assertEqual(
                self.execute(
                    kc, 'detach("tools:xeus-r", character.only = TRUE)\n42L'
                ),
                ["[1] 42"],
            )
            self.assertEqual(
                self.execute(kc, '"tools:xeus-r" %in% search()'),
                ["[1] TRUE"],
            )

        finally:
            kc.stop_channels()
            km.shutdown_kernel(now=True)

    def test_detach_api_then_error(self):
        km, kc = start_new_kernel(kernel_name="xr")

        try:
            # One expression that detaches the API and fails delivers no
            # value, so the API must be attached again when the cell ends:
            # the next cell's first expression needs it.
            reply = kc.execute_interactive(
                '{ detach("tools:xeus-r", character.only = TRUE);'
                ' stop("failed") }',
                timeout=30,
                output_hook=lambda msg: None,
            )
            self.assertEqual(reply["content"]["status"], "error")

            self.assertEqual(
                self.execute(
                    kc,
                    "c(is.function(.xr.api.info), "
                    "is.null(.xr.api.comm_manager()))",
                ),
                ["[1]  TRUE FALSE"],
            )

        finally:
            kc.stop_channels()
            km.shutdown_kernel(now=True)


class TaskCallbackTests(unittest.TestCase):
    """Task callbacks receive the expressions of the cells, and whether
    their value is shown, as in R's console (#305)."""

    @classmethod
    def setUpClass(cls):
        cls.directory = tempfile.TemporaryDirectory()
        cls.addClassCleanup(cls.directory.cleanup)

        # `seen` has a line for each call of a callback made by record().
        profile = os.path.join(cls.directory.name, "profile.R")
        with open(profile, "w") as file:
            file.write("""
                seen <- character()
                record <- function(name) {
                  force(name)
                  function(expr, value, ok, visible) {
                    line <- paste0(
                      name, ": ", paste(deparse(expr), collapse = ""),
                      " = ", paste(format(value), collapse = " "),
                      " ", ok, " ", visible
                    )
                    seen <<- c(seen, line)
                    TRUE
                  }
                }
                addTaskCallback(record("profile"), name = "profile")
            """)

        library = install_hera(
            cls.directory.name,
            version="1.0.0",
            namespace=(
                "export(mime_bundle)\n"
                "S3method(mime_bundle, default)\n"
                "S3method(mime_bundle, rich)\n"
            ),
            code="""
                mime_bundle <- function(x, ...) UseMethod("mime_bundle")
                mime_bundle.default <- function(x, ...) NULL
                mime_bundle.rich <- function(x, ...) {
                  list(data = list("text/plain" = "rich"), metadata = list())
                }
            """,
        )

        cls.km, cls.kc = start_new_kernel(
            kernel_name="xr",
            env=dict(os.environ, R_LIBS=library, R_PROFILE_USER=profile),
        )
        cls.addClassCleanup(cls.km.shutdown_kernel, now=True)
        cls.addClassCleanup(cls.kc.stop_channels)

    def run_cell(self, code, status="ok", **kwargs):
        text = []

        def hook(msg):
            if msg["msg_type"] == "stream":
                text.append(msg["content"]["text"])

        reply = self.kc.execute_interactive(
            code, timeout=30, output_hook=hook, **kwargs
        )
        self.assertEqual(reply["content"]["status"], status, reply["content"])
        return "".join(text)

    def seen(self, code, **kwargs):
        """What the callbacks receive for the expressions of a cell."""
        self.run_cell("seen <- character()", silent=True)
        # Forget the callbacks of the line above.
        self.run_cell("seen <- character()\n" + code, **kwargs)
        lines = self.run_cell("writeLines(seen)").splitlines()

        self.assertEqual(lines[0], "profile: seen <- character() =  TRUE FALSE")
        return lines[1:]

    def test_arguments(self):
        # Also covers a callback registered before the kernel's first cell.
        self.assertEqual(
            self.seen("1 + 2\nx <- 3\nx\n'a'\ninvisible(4)\n{ 5; 6 }"),
            [
                "profile: 1 + 2 = 3 TRUE TRUE",
                "profile: x <- 3 = 3 TRUE FALSE",
                "profile: x = 3 TRUE TRUE",
                'profile: "a" = a TRUE TRUE',
                "profile: invisible(4) = 4 TRUE FALSE",
                "profile: {    5    6} = 6 TRUE TRUE",
            ],
        )

    def test_rich_values(self):
        value = 'structure("v", class = "rich")'
        line = f"profile: {value} = v TRUE TRUE"

        self.assertEqual(self.seen(f"{value}\n{value}"), [line, line])

    def test_silent(self):
        # The value is not shown.
        self.assertEqual(
            self.seen("1 + 2", silent=True), ["profile: 1 + 2 = 3 TRUE FALSE"]
        )

    def test_errors(self):
        # As in R, callbacks don't run for an expression that fails, or
        # whose value can't be printed.
        self.run_cell("print.unprintable <- function(x, ...) stop('no')")

        self.assertEqual(
            self.seen("1\nstop('no')\n2", status="error"),
            ["profile: 1 = 1 TRUE TRUE"],
        )
        self.assertEqual(
            self.seen("structure(1, class = 'unprintable')\n2", status="error"),
            [],
        )
        self.assertEqual(self.seen("3"), ["profile: 3 = 3 TRUE TRUE"])

    def test_register_and_remove(self):
        self.assertEqual(
            self.seen(
                "invisible(addTaskCallback(record('new'), name = 'new'))\n"
                "1\n"
                "invisible(removeTaskCallback('new'))\n"
                "2"
            )[1:],
            [
                "new: invisible(addTaskCallback(record(\"new\"), name = \"new\"))"
                " = 3 TRUE FALSE",
                "profile: 1 = 1 TRUE TRUE",
                "new: 1 = 1 TRUE TRUE",
                "profile: invisible(removeTaskCallback(\"new\")) = TRUE TRUE FALSE",
                "profile: 2 = 2 TRUE TRUE",
            ],
        )

    def test_callbacks_that_change_the_callbacks(self):
        # The first one registers another, which R runs at once, and
        # removes itself; the other ends by returning FALSE.
        lines = self.seen(
            """
            invisible(addTaskCallback(function(...) {
              addTaskCallback(function(...) {
                record("second")(...)
                FALSE
              })
              record("first")(...)
              removeTaskCallback("first")
              TRUE
            }, name = "first"))
            1
            """
        )

        self.assertEqual(
            [line.split(":")[0] for line in lines],
            ["profile", "first", "second", "profile"],
        )
        self.assertIn("addTaskCallback(function(...)", lines[2])
        self.assertEqual(lines[3], "profile: 1 = 1 TRUE TRUE")
        self.assertEqual(
            self.run_cell("writeLines(getTaskCallbackNames())"),
            "xeus_r_repl_completion\nprofile\n",
        )

    def test_failing_callback(self):
        # R removes a callback that fails.
        self.assertEqual(
            self.seen("invisible(addTaskCallback(function(...) stop('no')))\n1")[-1],
            "profile: 1 = 1 TRUE TRUE",
        )
        self.assertEqual(
            self.run_cell("cat(length(getTaskCallbackNames()))"), "2"
        )

    def test_task_callback_manager(self):
        self.assertEqual(
            self.seen(
                "manager <- taskCallbackManager()\n"
                "invisible(manager$add(record('managed')))\n"
                "1\n"
                "invisible(removeTaskCallback('R-taskCallbackManager'))"
            )[-2],
            "managed: 1 = 1 TRUE TRUE",
        )


UNIX_COMMANDS = unittest.skipIf(sys.platform == "win32", "Uses Unix commands")


class ProcessOutputTests(unittest.TestCase):
    """What commands write to the process's stdout and stderr shows in the
    cell (#411)."""

    @classmethod
    def setUpClass(cls):
        directory = tempfile.TemporaryDirectory(ignore_cleanup_errors=True)
        cls.addClassCleanup(directory.cleanup)

        # A command that runs on every platform: each argument is written, or
        # is a number of seconds to wait for, or a stream to write to.
        script = os.path.join(directory.name, "write.py")
        with open(script, "w") as file:
            file.write(
                "import sys, time\n"
                "stream = sys.stdout\n"
                "for arg in sys.argv[1:]:\n"
                "    if arg.startswith('wait='):\n"
                "        time.sleep(float(arg[5:]))\n"
                "    elif arg == 'stderr':\n"
                "        stream = sys.stderr\n"
                "    else:\n"
                "        text = arg.replace('/', chr(10)).encode('utf-8')\n"
                "        stream.buffer.write(text)\n"
                "        stream.flush()\n"
            )

        # The terminal that started Jupyter.
        cls.terminal = os.path.join(directory.name, "terminal.txt")
        terminal = open(cls.terminal, "wb")
        cls.addClassCleanup(terminal.close)

        cls.km, cls.kc = start_new_kernel(
            kernel_name="xr", stdout=terminal, stderr=terminal
        )
        cls.addClassCleanup(cls.km.shutdown_kernel, now=True)
        cls.addClassCleanup(cls.kc.stop_channels)

        cls.kc.execute_interactive(
            f"""
            write <- function(..., wait = TRUE) {{
              args <- c({json.dumps(script)}, ...)
              invisible(system2(
                {json.dumps(sys.executable)}, shQuote(args), wait = wait
              ))
            }}
            """,
            timeout=30,
        )

    def run_cell(self, code, status="ok", **kwargs):
        """The streams of a cell, as (name, text), with the consecutive
        messages of a stream together, and the time of each message."""
        streams = []
        times = []

        def on_message(msg):
            if msg["msg_type"] == "stream":
                name, text = msg["content"]["name"], msg["content"]["text"]
                times.append((text, time.monotonic()))
                if streams and streams[-1][0] == name:
                    text = streams.pop()[1] + text
                streams.append((name, text))

        # Only the messages whose parent is this cell.
        reply = self.kc.execute_interactive(
            code, timeout=30, output_hook=on_message, **kwargs
        )
        self.assertEqual(reply["content"]["status"], status, reply["content"])
        return streams, times

    def terminal_text(self):
        with open(self.terminal, encoding="utf-8", errors="replace") as file:
            return file.read()

    def test_order(self):
        streams, _ = self.run_cell("""
            for (i in 1:20) {
              cat("R", i, "")
              write(paste0("command ", i, "/"))
            }
        """)
        self.assertEqual(
            streams,
            [("stdout", "".join(f"R {i} command {i}\n" for i in range(1, 21)))],
        )

    def test_shell(self):
        command = "cmd /c echo hi" if sys.platform == "win32" else "echo hi"
        self.assertEqual(
            # On Windows, R shows the value of system().
            self.run_cell(
                f'cat("a\\n"); invisible(system("{command}")); cat("b\\n")'
            )[0],
            [("stdout", "a\nhi\nb\n")],
        )

    def test_end_of_cell(self):
        # A last line without its end belongs to its cell, not to the next one.
        self.assertEqual(
            self.run_cell('write("first/last")')[0],
            [("stdout", "first\nlast")],
        )
        self.assertEqual(self.run_cell('cat("next")')[0], [("stdout", "next")])

    def test_stderr(self):
        self.assertEqual(
            self.run_cell('write("yes/", "stderr", "no/", "wait=0.1")')[0],
            [("stdout", "yes\n"), ("stderr", "no\n")],
        )

    def test_before_an_error(self):
        streams, _ = self.run_cell(
            'write("why/"); stop("boom")', status="error"
        )
        self.assertEqual(streams, [("stdout", "why\n")])

    def test_intern(self):
        # R reads the output itself.
        self.assertEqual(
            self.run_cell("""
                command <- if (.Platform$OS.type == "windows") "cmd /c echo mine" else "echo mine"
                cat(toupper(system(command, intern = TRUE)))
            """)[0],
            [("stdout", "MINE")],
        )

    def test_shown_while_the_command_runs(self):
        _, times = self.run_cell('write("one/", "wait=1", "two/")')
        self.assertEqual([text for text, _ in times], ["one\n", "two\n"])
        self.assertGreater(times[1][1] - times[0][1], 0.5)

    @UNIX_COMMANDS
    def test_bytes_that_are_not_text(self):
        streams, _ = self.run_cell("system(\"printf 'a\\\\377b'\")")
        self.assertEqual(streams, [("stdout", "a\ufffdb")])

    @UNIX_COMMANDS
    def test_forked_processes(self):
        streams, _ = self.run_cell("""
            invisible(parallel::mclapply(1:4, function(i) {
              system(paste("echo child", i))
            }, mc.cores = 4))
        """)
        [(name, text)] = streams
        self.assertEqual(name, "stdout")
        self.assertEqual(
            sorted(text.splitlines()), [f"child {i}" for i in range(1, 5)]
        )

    def test_silent(self):
        self.assertEqual(self.run_cell('write("silent")', silent=True)[0], [])

    def test_user_expressions(self):
        # They don't write to the notebook.
        streams, _ = self.run_cell(
            "1", user_expressions={"x": 'write("expression-output/")'}
        )
        self.assertEqual(streams, [])
        self.assertIn("expression-output\n", self.terminal_text())

    def test_large_output(self):
        # More than a pipe holds, with characters split between reads.
        streams, times = self.run_cell(f"""
            invisible(system2({json.dumps(sys.executable)}, c("-c", shQuote(
              "import sys; sys.stdout.buffer.write(bytes([195, 169, 226, 130, 172, 10]) * 100000)"
            ))))
            cat("end")
        """)
        self.assertEqual(streams, [("stdout", "\u00e9\u20ac\n" * 100000 + "end")])
        self.assertLess(len(times), 1000)

    def test_after_the_cell(self):
        # No cell runs: the output of a command left running goes where it
        # always did, and not to the next cell.
        self.run_cell('write("wait=0.5", "late-output/", wait = FALSE)')

        deadline = time.monotonic() + 10
        while "late-output\n" not in self.terminal_text():
            self.assertLess(time.monotonic(), deadline, self.terminal_text())
            time.sleep(0.05)

        self.assertEqual(self.run_cell('cat("next")')[0], [("stdout", "next")])

    def test_kernel_messages(self):
        # The kernel's log isn't output of the cell.
        streams, _ = self.run_cell(
            '.xr.api.log("error", "for-the-terminal"); cat("shown")'
        )
        self.assertEqual(streams, [("stdout", "shown")])
        self.assertIn("for-the-terminal", self.terminal_text())


class QuitTests(unittest.TestCase):
    """q() completes its cell, then ends the kernel (#412)."""

    def quit(self, code, queued=()):
        """Runs `code` in a new kernel. Returns its reply, its messages, and
        the exit status of the kernel, None if it is still alive."""
        km, kc = start_new_kernel(kernel_name="xr")

        try:
            msg_id = kc.execute(code)
            queued_ids = [kc.execute(other) for other in queued]
            messages = []

            while True:
                msg = kc.get_iopub_msg(timeout=30)
                if msg["parent_header"].get("msg_id") != msg_id:
                    continue
                messages.append((msg["msg_type"], msg["content"]))
                if msg["content"].get("execution_state") == "idle":
                    break

            reply = kc.get_shell_msg(timeout=30)
            self.assertEqual(reply["parent_header"]["msg_id"], msg_id)

            if reply["content"]["status"] == "error":
                return reply["content"], messages, km.provisioner.process.poll()

            status = km.provisioner.process.wait(timeout=30)

            # The cells that follow don't run.
            while queued_ids:
                try:
                    msg = kc.get_iopub_msg(timeout=0.5)
                except Empty:
                    break
                self.assertNotIn(msg["parent_header"].get("msg_id"), queued_ids)

            return reply["content"], messages, status
        finally:
            kc.stop_channels()
            km.shutdown_kernel(now=True)

    def streams(self, messages, name):
        return "".join(
            content["text"]
            for kind, content in messages
            if kind == "stream" and content["name"] == name
        )

    def test_quit(self):
        # What R runs when it quits belongs to the cell, and so does its
        # last plot.
        reply, messages, status = self.quit(
            """
            .Last <- function() cat("last\\n")
            local(reg.finalizer(
              globalenv(), function(e) cat("finalizer\\n"), onexit = TRUE
            ))
            plot(1)
            q()
            cat("not run\\n")
            """,
            queued=["cat('not run either')"],
        )

        self.assertEqual(reply["status"], "ok", reply)
        self.assertEqual(
            reply["payload"], [{"source": "ask_exit", "keepkernel": False}]
        )
        self.assertEqual(status, 0)
        self.assertIn("last\nfinalizer\n", self.streams(messages, "stdout"))
        self.assertNotIn("not run", self.streams(messages, "stdout"))
        # Some versions of cairo make fontconfig write this for the first plot
        # of a process, and what libraries write shows in the cell.
        stderr = self.streams(messages, "stderr").replace(
            "Fontconfig warning: using without calling FcInit()\n", ""
        )
        self.assertEqual(stderr, "The R session has ended: its objects are gone.\n")
        self.assertEqual([kind for kind, _ in messages].count("display_data"), 1)

    def test_quit_status(self):
        reply, _, status = self.quit("local(quit(status = 3, runLast = FALSE))")

        self.assertEqual(reply["status"], "ok", reply)
        self.assertEqual(status, 3)

    def test_quit_cancelled(self):
        # As in R, an error in .Last() cancels q().
        reply, _, status = self.quit(".Last <- function() stop('stay')\nq()")

        self.assertEqual((reply["status"], reply["evalue"]), ("error", "stay"))
        self.assertIsNone(status)


class StartupProfileTests(BarrierFlushMixin, jupyter_kernel_test.KernelTests):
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
