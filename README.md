# ![xeus-r](docs/source/xeus-logo.svg)

[![Build Status](https://github.com/jupyter-xeus/xeus-r/actions/workflows/main.yml/badge.svg)](https://github.com/jupyter-xeus/xeus-r/actions/workflows/main.yml)
[![Documentation Status](http://readthedocs.org/projects/xeus-r/badge/?version=latest)](https://xeus-r.readthedocs.io/en/latest/?badge=latest)
[![Binder](https://mybinder.org/badge_logo.svg)](https://mybinder.org/v2/gh/jupyter-xeus/xeus-r/main?urlpath=/lab/tree/notebooks/xeus-r.ipynb)
[![lite-badge](https://jupyterlite.rtfd.io/en/latest/_static/badge.svg)](https://jupyter-xeus.github.io/xeus-r/)
[![R-CMD-check](https://github.com/jupyter-xeus/xeus-r/actions/workflows/R-CMD-check.yaml/badge.svg)](https://github.com/jupyter-xeus/xeus-r/actions/workflows/R-CMD-check.yaml)
[![Zulip](https://img.shields.io/badge/social_chat-zulip-blue.svg)](https://jupyter.zulipchat.com/#narrow/channel/539737-Jupyter-Kernels)

`xeus-r` is a Jupyter kernel for the R programming language.

## Install with Pixi

[Install Pixi](https://pixi.sh/latest/installation/), then run these commands
from the directory where you want to keep your notebooks:

```bash
pixi init --channel conda-forge xeus-r-notebooks
cd xeus-r-notebooks
pixi add xeus-r jupyterlab
pixi run jupyter lab
```

## Install with mamba

xeus-r is packaged on conda-forge for Linux, macOS and Windows. Create an
environment with xeus-r and JupyterLab, then start JupyterLab:

```bash
mamba create -n xeus-r -c conda-forge xeus-r jupyterlab
mamba activate xeus-r
jupyter lab
```

`conda` accepts the same commands.

## Use xeus-r

Create a notebook and select the xr kernel, which is listed with your R
version, for example **R 4.5 (xr)**. To try xeus-r without a
local install, open [JupyterLite](https://jupyter-xeus.github.io/xeus-r/)
or use the Binder badge above.

## Develop with Pixi

Run the development tasks from the root of your xeus-r checkout. Pixi
installs the required environments from `pixi.lock`.

### Native development

On Linux or macOS, start with a clean build and run the native tests:

```bash
./dev/validate.sh --native --fresh
```

Use these tasks during development:

| Command | What it does |
| --- | --- |
| `pixi run --locked build-native` | Configure, build, and install the kernel in the Pixi environment. Pass `--fresh`, as in `pixi run --locked build-native --fresh`, to discard the CMake configuration of `build/` and configure it again, and to regenerate hera's documentation, for example when it was configured outside Pixi or after changing dependencies. |
| `pixi run --locked test-native` | Run the C++ tests and native kernel tests. Pass a pytest filter such as `-k comm` to run a subset of kernel tests. |
| `pixi run --locked lab` | Open the [manual-testing notebook](notebooks/manual-testing.ipynb) with the kernel you built. |

### WebAssembly development

The local WebAssembly build tasks support Linux x86-64 and Apple Silicon macOS.
Pixi installs the Emscripten tools and the `emscripten-wasm32` target
environment separately.

| Command | What it does |
| --- | --- |
| `pixi run --locked -e wasm-build build-wasm` | Build and install the WebAssembly kernel. |
| `pixi run --locked -e wasm-build test-wasm` | Build the kernel and run its C++ tests under Node.js. |
| `pixi run --locked -e wasm-build open-jupyterlite-test-notebook` | Build the kernel and open the manual-testing notebook in local JupyterLite. |

In JupyterLite, run cells individually and skip the intentional infinite-loop
interrupt test, which is for the native kernel. Press Ctrl+C in the terminal to
stop the server. Add `--no-browser` to print the notebook URL without opening it.

### Validate every target

`./dev/validate.sh` runs the hera tests, then builds and tests the native
and WebAssembly kernels, each through its Pixi task. Pass `--native`,
`--wasm` or `--hera` to select one target, and `--fresh` to reconfigure.

### Call the development scripts directly

The Pixi tasks use the scripts in [`dev/`](dev/). Run them through
`pixi run --locked [-e wasm-build]` so that they use the locked
environment. `dev/build.sh` and `dev/test.sh` default to native. Pass
`--platform wasm` as the first option for WebAssembly. Extra build
arguments go to CMake. Extra test arguments go to pytest for native or
CTest for WebAssembly.

## Documentation and contributing

See the [user documentation](https://xeus-r.readthedocs.io/) and
[contribution guide](CONTRIBUTING.md).

## License

This software is licensed under the `GNU General Public License v3`.

See the [LICENSE](LICENSE) file for details.
