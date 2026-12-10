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

Run these commands from the root of your xeus-r checkout, on Linux or
macOS. Pixi installs the environments each command needs from
`pixi.lock` the first time.

| Command | What it does |
| --- | --- |
| `pixi run build` | Build the kernel and install it in the Pixi environment. |
| `pixi run test` | Run all the native tests: C++, kernel, R runtime and hera. |
| `pixi run lab` | Open the [manual-testing notebook](notebooks/manual-testing.ipynb) in JupyterLab with the kernel you built. |
| `pixi run validate` | Test hera, then build and test the native and WebAssembly kernels. Add `--native`, `--wasm` or `--hera` to check one of them. |
| `pixi run format` | Format the R code of the kernel and of hera with Air. |
| `pixi run document` | Regenerate hera's `NAMESPACE` and help pages. |

`pixi run build` formats the R code and regenerates hera's documentation before
building. Commit the files it changes: CI fails when they are out of date.

`pixi run build` reuses the existing CMake configuration in `build/`. Add
`--fresh`, as in `pixi run build --fresh`, to configure from scratch and
regenerate all of hera's documentation, for example after changing
dependencies or when `build/` was configured outside Pixi.
`pixi run validate --fresh` does the same for every kernel.

### Tests

There are four kinds of tests. Each has its own command, and
`pixi run test` runs all four on the native kernel:

| Tests | Native | WebAssembly |
| --- | --- | --- |
| C++ tests, in `test/cpp/` | `pixi run test-cpp` | `pixi run test-wasm` |
| Kernel tests, in Python, in `test/` | `pixi run test-kernel` | Not available yet ([#303](https://github.com/jupyter-xeus/xeus-r/issues/303)) |
| Tests of the kernel's R code, in `test/r/` | `pixi run test-r` | Not available yet |
| hera tests, in `hera/tests/` | `pixi run test-hera` | Not available yet |

The kernel tests start the installed kernel and talk to it as Jupyter
does, so run `pixi run build` first. To run some of the tests, add `-k`
and part of a test name to `test-kernel`, as in
`pixi run test-kernel -k comm`, or `-R` and part of a test name to
`test-cpp` and `test-wasm`, or part of a file name to `test-r`, as in
`pixi run test-r graphics`. On WebAssembly, the C++ tests run under
Node.js, and some of them run R code there.

### WebAssembly

The WebAssembly commands run on Linux x86-64 and Apple Silicon macOS.

| Command | What it does |
| --- | --- |
| `pixi run build-wasm` | Build the WebAssembly kernel. |
| `pixi run test-wasm` | Build the WebAssembly kernel and run its C++ tests. |
| `pixi run open-jupyterlite-test-notebook` | Build the WebAssembly kernel and open the manual-testing notebook in JupyterLite. Add `--no-browser` to print the notebook's address instead. Press Ctrl+C to stop the server. |

In JupyterLite, run the cells one at a time and skip the infinite loop,
which tests interrupting the native kernel.

## Documentation and contributing

See the [user documentation](https://xeus-r.readthedocs.io/) and
[contribution guide](CONTRIBUTING.md).

## License

This software is licensed under the `GNU General Public License v3`.

See the [LICENSE](LICENSE) file for details.
