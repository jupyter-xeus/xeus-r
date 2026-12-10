#!/usr/bin/env bash

set -euo pipefail

cd "$(dirname "${BASH_SOURCE[0]}")/.."

case "${1:-}" in
    -h|--help)
        echo "Usage: $0 [--no-browser]"
        echo "Build xeus-r for WebAssembly and open the manual-testing notebook in JupyterLite."
        exit 0
        ;;
    ""|--no-browser) ;;
    *)
        echo "Usage: $0 [--no-browser]" >&2
        exit 2
        ;;
esac

if [[ -z "${XEUS_R_WASM_HOST_PREFIX:-}" && "${CONDA_DEFAULT_ENV:-}" != "xeus-r-wasm-build" ]]; then
    exec micromamba run -n xeus-r-wasm-build bash ./dev/open-jupyterlite-test-notebook.sh "$@"
fi

source ./dev/common.sh

./dev/build.sh --platform wasm

host_prefix="${XEUS_R_WASM_HOST_PREFIX:-${MAMBA_ROOT_PREFIX}/envs/xeus-r-wasm-host}"
repo_dir="$PWD"
lite_dir="$repo_dir/${XEUS_R_WASM_BUILD_DIR:-build-wasm}/jupyterlite"
mkdir -p "$lite_dir"
cd "$lite_dir"

step "Building JupyterLite" "Built JupyterLite" \
    jupyter lite build \
    --lite-dir "$lite_dir" \
    --output-dir "$lite_dir/dist" \
    --XeusAddon.prefix="$host_prefix" \
    --XeusAddon.mounts="$host_prefix/lib/R/library/hera:/lib/R/library/hera" \
    --XeusAddon.mounts="$repo_dir/wasm_patches/Rprofile.site:/lib/R/etc" \
    --XeusAddon.mounts="$repo_dir/wasm_patches/.Rprofile:/home/web_user" \
    --XeusAddon.default_channels=https://repo.prefix.dev/emscripten-forge-4x \
    --XeusAddon.default_channels=https://repo.prefix.dev/conda-forge \
    --contents "$repo_dir/notebooks/manual-testing.ipynb"

python - "$lite_dir/dist" "${1:-}" <<'PY'
import sys
import webbrowser
from functools import partial
from http.server import SimpleHTTPRequestHandler, ThreadingHTTPServer

handler = partial(SimpleHTTPRequestHandler, directory=sys.argv[1])
with ThreadingHTTPServer(("127.0.0.1", 0), handler) as server:
    url = f"http://127.0.0.1:{server.server_port}/lab/index.html?path=manual-testing.ipynb"
    print(f"JupyterLite notebook: {url}", flush=True)
    print("Press Ctrl+C to stop the server.", flush=True)
    if sys.argv[2] != "--no-browser":
        webbrowser.open(url)
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        pass
PY
