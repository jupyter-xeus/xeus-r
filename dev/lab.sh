#!/usr/bin/env bash

# Open the manual testing notebook in JupyterLab with the installed xr kernel.
#
# Remaining arguments are passed to JupyterLab. Run pixi run build first so
# that the kernel being tested is built from this checkout.
#
# Notebooks of notebooks/ are saved without outputs: see
# dev/jupyter/jupyter_server_config.py.

source "$(dirname "${BASH_SOURCE[0]}")/common.sh"

cd "$(dirname "${BASH_SOURCE[0]}")/.."

if ! command -v jupyter-lab >/dev/null 2>&1; then
    echo "JupyterLab is not available: run it through Pixi: pixi run lab." >&2
    exit 1
fi

if ! jupyter kernelspec list 2>/dev/null | grep -qE '^\s+xr\s'; then
    echo "The xr kernel is not installed: run pixi run build first." >&2
    exit 1
fi

check_build

# exec doesn't run the trap that removes it.
rm -f "$log"

export JUPYTER_CONFIG_PATH="$PWD/dev/jupyter${JUPYTER_CONFIG_PATH:+:$JUPYTER_CONFIG_PATH}"

exec jupyter lab notebooks/manual-testing.ipynb "$@"
