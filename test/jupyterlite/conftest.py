"""Fixtures for testing the WebAssembly kernel in a browser.

The tests load the JupyterLite site that dev/test-browser.sh names, in headless
Chromium, start the xr kernel through JupyterLab's own kernel API, and send
it requests from the page. Messages therefore go through the browser
transport (the kernel's web worker, xeus-lite), unlike the C++ tests, which
run the WebAssembly kernel under Node.js.
"""

import contextlib
import functools
import http.server
import io
import json
import os
import pathlib
import threading

import pytest
from playwright.sync_api import sync_playwright


def site_directory():
    site = pathlib.Path(os.environ["XEUS_R_LITE_SITE"]).resolve()
    assert (site / "jupyter-lite.json").exists(), f"No JupyterLite site in {site}"
    return site


class LiteHandler(http.server.SimpleHTTPRequestHandler):
    """Serves the site as it is, but for one setting.

    The tests reach JupyterLab's kernel API through window.jupyterapp, which
    JupyterLab defines only when its configuration asks for it.
    """

    def send_head(self):
        path = pathlib.Path(self.translate_path(self.path))

        if path.name != "jupyter-lite.json" or not path.exists():
            return super().send_head()

        config = json.loads(path.read_text(encoding="utf-8"))
        config.setdefault("jupyter-config-data", {})["exposeAppInBrowser"] = True
        body = json.dumps(config).encode()

        self.send_response(200)
        self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        return io.BytesIO(body)

    def log_message(self, *args):
        pass


@pytest.fixture(scope="session")
def lite_url():
    handler = functools.partial(LiteHandler, directory=str(site_directory()))
    server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), handler)
    thread = threading.Thread(target=server.serve_forever, daemon=True)
    thread.start()

    try:
        yield f"http://127.0.0.1:{server.server_port}/lab/index.html"
    finally:
        server.shutdown()
        server.server_close()


@pytest.fixture(scope="session")
def browser():
    with sync_playwright() as playwright:
        browser = playwright.chromium.launch()

        try:
            yield browser
        finally:
            browser.close()


START_KERNEL = """
async () => {
    const manager = window.jupyterapp.serviceManager;
    await manager.ready;

    // Kernel specs are loaded asynchronously.
    for (let i = 0; i < 300; i++) {
        const specs = manager.kernelspecs.specs;

        if (specs && specs.kernelspecs.xr) {
            break;
        }

        await manager.kernelspecs.refreshSpecs();
        await new Promise((resolve) => setTimeout(resolve, 200));
    }

    window.xeusrKernel = await manager.kernels.startNew({ name: "xr" });
    await window.xeusrKernel.info;
}
"""

# Seconds to wait for a reply: a kernel that never replies fails the test
# instead of hanging it.
TIMEOUT = 60

EXECUTE = """
async ([code, allowStdin, answers, timeout]) => {
    const kernel = window.xeusrKernel;
    const messages = [];
    const future = kernel.requestExecute({
        code,
        allow_stdin: allowStdin,
        stop_on_error: false,
    });

    future.onIOPub = (msg) => {
        messages.push({ msg_type: msg.header.msg_type, content: msg.content });
    };

    future.onStdin = (msg) => {
        messages.push({ msg_type: "input_request", content: msg.content });
        kernel.sendInputReply(
            { status: "ok", value: answers.length ? answers.shift() : "" },
            msg.header
        );
    };

    const reply = await Promise.race([
        future.done,
        new Promise((_, reject) => setTimeout(
            () => reject(new Error(`No reply within ${timeout} s: ${code}`)),
            timeout * 1000
        )),
    ]);

    return { reply: reply.content, messages, unused_answers: answers };
}
"""


class LiteKernel:
    """The xr kernel running in a JupyterLite page."""

    def __init__(self, page):
        self.page = page

    def execute(self, code, allow_stdin=False, answers=()):
        result = self.page.evaluate(
            EXECUTE, [code, allow_stdin, list(answers), TIMEOUT]
        )

        assert result["unused_answers"] == [], result
        return result["reply"], result["messages"]


# The time zone of the browser: with no daylight saving time, and neither UTC
# nor the time zone of a machine that is likely to run the tests.
TIMEZONE = "Asia/Tokyo"


@contextlib.contextmanager
def lite_kernel(browser, lite_url):
    page = browser.new_page(timezone_id=TIMEZONE)
    page.set_default_timeout(TIMEOUT * 1000)

    errors = []
    page.on("pageerror", lambda error: errors.append(error))

    page.goto(lite_url)
    page.wait_for_function("window.jupyterapp !== undefined")
    page.evaluate(START_KERNEL)

    yield LiteKernel(page)

    page.close()
    assert errors == [], errors


@pytest.fixture(scope="session")
def kernel(browser, lite_url):
    with lite_kernel(browser, lite_url) as kernel:
        yield kernel


@pytest.fixture
def own_kernel(browser, lite_url):
    """A kernel for one test, which ends its R session."""
    with lite_kernel(browser, lite_url) as kernel:
        yield kernel
