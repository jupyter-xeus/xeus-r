"""The WebAssembly kernel in JupyterLite, in a headless browser.

See conftest.py. Each test checks what the frontend receives, and that the
kernel's worker returns to idle and runs the next request.
"""

import base64
import json
import math
from pathlib import Path

from conftest import site_directory

DEMO_NOTEBOOK = Path(__file__).parents[2] / "notebooks" / "xeus-r.ipynb"


def of_type(messages, msg_type):
    return [msg["content"] for msg in messages if msg["msg_type"] == msg_type]


def stream_text(messages, name):
    return "".join(
        content["text"]
        for content in of_type(messages, "stream")
        if content["name"] == name
    )


def assert_idle(kernel, messages):
    # The request ends with the kernel idle, and the next one runs.
    states = [content["execution_state"] for content in of_type(messages, "status")]
    assert states and states[-1] == "idle", states

    reply, messages = kernel.execute("6L * 7L")
    assert reply["status"] == "ok", reply
    assert of_type(messages, "execute_result")[0]["data"]["text/plain"] == "[1] 42"


def test_timezone(kernel):
    # R knows the browser's time zone, and doesn't warn about it (#410).
    # First: R would only warn once, the first time that it formats a time.
    reply, messages = kernel.execute("""
        writeLines(c(format(as.POSIXct(0), "%H:%M %Z"), Sys.timezone()))
    """)

    assert reply["status"] == "ok", reply
    assert stream_text(messages, "stdout") == "09:00 JST\nAsia/Tokyo\n"
    assert stream_text(messages, "stderr") == ""
    assert_idle(kernel, messages)


def test_result(kernel):
    reply, messages = kernel.execute("1 + 1")

    assert reply["status"] == "ok", reply
    results = of_type(messages, "execute_result")
    assert [result["data"]["text/plain"] for result in results] == ["[1] 2"]
    assert_idle(kernel, messages)


def test_streams(kernel):
    reply, messages = kernel.execute('cat("out\\n"); message("err")')

    assert reply["status"] == "ok", reply
    assert stream_text(messages, "stdout") == "out\n"
    assert stream_text(messages, "stderr") == "err\n"
    assert_idle(kernel, messages)


def test_plot(kernel):
    reply, messages = kernel.execute('plot(1:3, main = "browser plot")')

    assert reply["status"] == "ok", reply
    displays = of_type(messages, "display_data")
    assert len(displays) == 1, messages

    data = displays[0]["data"]
    assert "browser plot" in data["text/plain"]
    assert base64.b64decode(data["image/png"])[1:4] == b"PNG"
    assert_idle(kernel, messages)


def test_plot_after_closing_the_device(kernel):
    # R opens a device for the second plot.
    reply, messages = kernel.execute("""
        plot(1:3)
        invisible(dev.off())
        plot(1:3)
    """)

    assert reply["status"] == "ok", reply
    displays = of_type(messages, "display_data")
    assert len(displays) == 2, messages
    assert_idle(kernel, messages)


def test_error(kernel):
    reply, messages = kernel.execute("""
        xeusr_failing <- function() stop("boom")
        xeusr_failing()
    """)

    assert reply["status"] == "error", reply
    assert (reply["ename"], reply["evalue"]) == ("simpleError", "boom")

    errors = of_type(messages, "error")
    assert len(errors) == 1, messages
    assert errors[0]["traceback"][0] == "Error in xeusr_failing() : boom"
    assert_idle(kernel, messages)


def test_missing_package(kernel):
    # What to do about it shows above R's error, which doesn't change (#301).
    for code in ["library(xeusrNoSuchPackage)", "xeusrNoSuchPackage::f()"]:
        reply, messages = kernel.execute(code)

        assert reply["status"] == "error", reply
        assert reply["ename"] == "packageNotFoundError"
        shown = [
            msg for msg in messages if msg["msg_type"] in ("display_data", "error")
        ]
        assert [msg["msg_type"] for msg in shown] == ["display_data", "error"]
        hint = shown[0]["content"]["data"]["text/plain"]
        assert "%mamba install r-xeusrnosuchpackage" in hint
        assert_idle(kernel, messages)


def test_requested_packages():
    # %mamba install removes the packages that the site doesn't say it needs.
    # Installing one here would depend on the network.
    [meta] = site_directory().glob("xeus/*/empack_env_meta.json")
    specs = json.loads(meta.read_text(encoding="utf-8"))["specs"]

    assert {"r-dplyr", "r-ggplot2", "r-htmltools"} <= set(specs), specs


def test_handled_missing_package(kernel):
    # Code that deals with a missing package shows no hint.
    reply, messages = kernel.execute("""
        requireNamespace("xeusrNoSuchPackage", quietly = TRUE)
        suppressWarnings(require(xeusrNoSuchPackage, quietly = TRUE))
        tryCatch(library(xeusrNoSuchPackage), error = function(e) "handled")
    """)

    assert reply["status"] == "ok", reply
    shown = [
        content["data"]["text/plain"]
        for msg_type in ("display_data", "execute_result")
        for content in of_type(messages, msg_type)
    ]
    assert not any("mamba" in text for text in shown), shown
    assert shown[-1] == '[1] "handled"'
    assert_idle(kernel, messages)


def test_readline(kernel):
    reply, messages = kernel.execute(
        'readline("Name? ")', allow_stdin=True, answers=["lite"]
    )

    assert reply["status"] == "ok", reply
    prompts = [content["prompt"] for content in of_type(messages, "input_request")]
    assert prompts == ["Name? "]
    results = of_type(messages, "execute_result")
    assert results[0]["data"]["text/plain"] == '[1] "lite"'
    assert_idle(kernel, messages)


def test_browser(kernel):
    # A nested console: step once, then continue.
    reply, messages = kernel.execute(
        """
        xeusr_browsed <- function() {
            browser()
            x <- "stepped"
            paste(x, "and continued")
        }
        xeusr_browsed()
        """,
        allow_stdin=True,
        answers=["n", "c"],
    )

    assert reply["status"] == "ok", reply
    prompts = [content["prompt"] for content in of_type(messages, "input_request")]
    assert prompts == ["Browse[1]> ", "Browse[1]> "]
    results = of_type(messages, "execute_result")
    assert results[0]["data"]["text/plain"] == '[1] "stepped and continued"'
    assert_idle(kernel, messages)


def test_browser_prompt_handlers(kernel):
    # What they publish comes before the input request.
    reply, messages = kernel.execute(
        """
        xeusr_stop <- .xr.api.on_browser_prompt(function(frames) {
            text <- if (is.null(frames)) "goes on" else ls(frames[[1]]$env)
            .xr.api.display_data(list("text/plain" = text))
        })
        xeusr_browsed <- function() {
            x <- 1
            browser()
            x
        }
        xeusr_browsed()
        xeusr_stop()
        """,
        allow_stdin=True,
        answers=["c"],
    )

    assert reply["status"] == "ok", reply
    seen = [
        message["content"].get("prompt")
        or message["content"]["data"]["text/plain"]
        for message in messages
        if message["msg_type"] in ("input_request", "display_data")
    ]
    assert seen[:3] == ["x", "Browse[1]> ", "goes on"], messages
    assert_idle(kernel, messages)


def test_input_without_stdin(kernel):
    # As when nbclient runs the notebook: input fails at once (#41).
    reply, messages = kernel.execute('readline("Name? ")', allow_stdin=False)

    assert reply["status"] == "error", reply
    assert reply["ename"] == "xeusr_input_unavailable"
    assert of_type(messages, "input_request") == []
    assert_idle(kernel, messages)


def test_comm(kernel):
    reply, messages = kernel.execute("""
        xeusr_comm <- .xr.api.comm_manager()$new_comm("xeusr_browser_test")
        xeusr_comm$open(data = list(x = pi))
        xeusr_comm$close()
        rm(xeusr_comm)
    """)

    assert reply["status"] == "ok", reply
    opened = of_type(messages, "comm_open")
    assert len(opened) == 1, messages
    assert opened[0]["target_name"] == "xeusr_browser_test"
    assert math.isclose(opened[0]["data"]["x"], math.pi, rel_tol=1e-12)
    assert len(of_type(messages, "comm_close")) == 1, messages
    assert_idle(kernel, messages)


def test_history(kernel):
    kernel.execute("1 + 1 # browser history")
    _, messages = kernel.execute('history(pattern = "browser history")')

    assert stream_text(messages, "stdout") == "1 + 1 # browser history\n"


def test_demo_classes(kernel):
    # The demo notebook's own cells: hera, which the site has, gives their
    # classes rich representations.
    notebook = json.loads(DEMO_NOTEBOOK.read_text(encoding="utf-8"))
    sources = ["".join(cell["source"]) for cell in notebook["cells"]]

    for name, mime_type in [("MyObj", "text/html"), ("MyShape", "image/svg+xml")]:
        [source] = [source for source in sources if f"mime_bundle.{name} <-" in source]
        reply, messages = kernel.execute(source)

        assert reply["status"] == "ok", reply
        results = of_type(messages, "execute_result")
        assert len(results) == 1, messages
        assert set(results[0]["data"]) == {"text/plain", mime_type}
        assert_idle(kernel, messages)


def test_earlier_values(kernel):
    # A value that is not the cell's last one is rich too, where it is.
    reply, messages = kernel.execute(
        'mime_bundle.Earlier <- function(x, ...) list(\n'
        '  data = list("text/plain" = "earlier", "text/html" = "<b>earlier</b>"),\n'
        '  metadata = list()\n'
        ')\n'
        'structure(1, class = "Earlier")\n'
        '42L'
    )

    assert reply["status"] == "ok", reply
    [display] = of_type(messages, "display_data")
    assert set(display["data"]) == {"text/plain", "text/html"}
    [result] = of_type(messages, "execute_result")
    assert result["data"]["text/plain"] == "[1] 42"
    assert_idle(kernel, messages)


def test_quit(own_kernel):
    # Nothing restarts the kernel here: the cell completes, and the next ones
    # say what to do (#412).
    reply, messages = own_kernel.execute('cat("before\\n"); q(); cat("after\\n")')

    assert reply["status"] == "ok", reply
    assert stream_text(messages, "stdout") == "before\n"
    assert "The R session has ended" in stream_text(messages, "stderr")

    for _ in range(2):
        reply, messages = own_kernel.execute("1")

        assert reply["ename"] == "xeusr_session_ended", reply
        assert "Restart the kernel" in reply["evalue"]
        assert of_type(messages, "status")[-1]["execution_state"] == "idle"
