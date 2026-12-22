#!/usr/bin/env bash

# Usage: dev/test-browser.sh [args]
#
# Test the WebAssembly kernel in JupyterLite, in headless Chromium. Arguments
# go to pytest. Run it with `pixi run test-browser`, which builds the kernel.
#
# It builds a JupyterLite site, unless XEUS_R_LITE_SITE names one: CI tests
# the site it deploys.

source "$(dirname "${BASH_SOURCE[0]}")/common.sh"

cd "$(dirname "${BASH_SOURCE[0]}")/.."

if [[ -z "${XEUS_R_LITE_SITE:-}" ]]; then
    repo_dir="$PWD"
    host_prefix="${XEUS_R_WASM_HOST_PREFIX:?run pixi run test-browser}"
    lite_dir="$repo_dir/${XEUS_R_WASM_BUILD_DIR:-build-wasm}/jupyterlite-test"
    export XEUS_R_LITE_SITE="$lite_dir/dist"
    mkdir -p "$lite_dir"

    # jupyter lite writes its build state in the current directory.
    pushd "$lite_dir" >/dev/null

    # The same options as the deployment (.github/workflows/deploy-github-page.yml).
    step "Building JupyterLite" "Built JupyterLite" \
        jupyter lite build \
        --lite-dir "$lite_dir" \
        --output-dir "$XEUS_R_LITE_SITE" \
        --XeusAddon.prefix="$host_prefix" \
        --XeusAddon.mounts="$repo_dir/wasm_patches/Rprofile.site:/lib/R/etc" \
        --XeusAddon.mounts="$repo_dir/wasm_patches/.Rprofile:/home/web_user" \
        --XeusAddon.default_channels=https://prefix.dev/emscripten-forge/6x \
        --XeusAddon.default_channels=https://repo.prefix.dev/conda-forge

    popd >/dev/null
fi

# Does nothing when this Playwright's Chromium is already installed.
step "Installing Chromium" "Chromium ready" \
    python -m playwright install --only-shell chromium

step_stream "Running browser tests" "Browser tests passed" \
    python -u -m pytest test/jupyterlite -q --tb=short "$@"
