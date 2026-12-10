#!/usr/bin/env bash

# Open the manual testing notebook in JupyterLab with the installed xr kernel.
#
# Remaining arguments are passed to JupyterLab. Run ./dev/build.sh first so
# that the kernel being tested is built from this checkout.

set -euo pipefail

cd "$(dirname "${BASH_SOURCE[0]}")/.."

if ! command -v jupyter-lab >/dev/null 2>&1; then
    echo "JupyterLab is not available: activate the development environment (environment-dev.yml)." >&2
    exit 1
fi

if ! jupyter kernelspec list 2>/dev/null | grep -qE '^\s+xr\s'; then
    echo "The xr kernel is not installed: run ./dev/build.sh first." >&2
    exit 1
fi

exec jupyter lab notebooks/manual-testing.ipynb "$@"
