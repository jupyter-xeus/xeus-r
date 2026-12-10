import os
import subprocess

from jupyter_client.manager import KernelManager, start_new_kernel


def test_missing_connection_file(tmp_path):
    missing = tmp_path / "missing.json"
    manager = KernelManager(kernel_name="xr", connection_file=str(missing))
    result = subprocess.run(
        manager.format_kernel_cmd(),
        env={**os.environ, **manager.kernel_spec.env},
        capture_output=True,
        text=True,
        timeout=15,
    )

    assert result.returncode == 1
    assert f"xr: Could not load Jupyter connection file '{missing}'" in result.stderr


def test_xr_arguments_are_visible_but_not_parsed_by_r():
    manager, client = start_new_kernel(kernel_name="xr", extra_arguments=["--slave"])
    try:
        reply = client.execute_interactive(
            """
            stopifnot(interactive(), all(c("-f", "--slave") %in% commandArgs()))
            """,
            timeout=30,
        )
        assert reply["content"]["status"] == "ok", reply["content"]
    finally:
        client.stop_channels()
        manager.shutdown_kernel(now=True)
