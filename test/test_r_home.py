import os
import subprocess

import pytest
from jupyter_client.kernelspec import KernelSpecManager


@pytest.mark.skipif(os.name == "nt", reason="Windows can find R in the Registry")
@pytest.mark.parametrize("value", [None, "", "invalid"])
def test_invalid_r_home(tmp_path, value):
    executable = KernelSpecManager().get_kernel_spec("xr").argv[0]
    env = os.environ.copy()
    if value is None:
        env.pop("R_HOME", None)
    elif value == "":
        env["R_HOME"] = ""
    else:
        env["R_HOME"] = str(tmp_path)

    result = subprocess.run(
        [executable], env=env, capture_output=True, text=True, timeout=15
    )

    assert result.returncode == 1
    assert result.stdout == ""
    if value == "invalid":
        assert result.stderr.startswith(f"xr: R_HOME='{tmp_path}'")
        assert "etc/Renviron" in result.stderr
    else:
        assert result.stderr.startswith("xr: R_HOME is unset or empty.")
    assert 'export R_HOME="$(R RHOME)"' in result.stderr
