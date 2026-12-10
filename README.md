# ![xeus-r](docs/source/xeus-logo.svg)

[![Build Status](https://github.com/jupyter-xeus/xeus-r/actions/workflows/main.yml/badge.svg)](https://github.com/jupyter-xeus/xeus-r/actions/workflows/main.yml)
[![Documentation Status](http://readthedocs.org/projects/xeus-r/badge/?version=latest)](https://xeus-r.readthedocs.io/en/latest/?badge=latest)
[![Binder](https://mybinder.org/badge_logo.svg)](https://mybinder.org/v2/gh/jupyter-xeus/xeus-r/main?urlpath=/lab/tree/notebooks/xeus-r.ipynb)
[![lite-badge](https://jupyterlite.rtfd.io/en/latest/_static/badge.svg)](https://jupyter-xeus.github.io/xeus-r/)
[![R-CMD-check](https://github.com/jupyter-xeus/xeus-r/actions/workflows/R-CMD-check.yaml/badge.svg)](https://github.com/jupyter-xeus/xeus-r/actions/workflows/R-CMD-check.yaml)
[![Zulip](https://img.shields.io/badge/social_chat-zulip-blue.svg)](https://jupyter.zulipchat.com/#narrow/channel/539737-Jupyter-Kernels)

`xeus-r` is a Jupyter kernel for the R programming language.

## Try xeus-r

Open the [example notebook in JupyterLite](https://jupyter-xeus.github.io/xeus-r/)
to run the WebAssembly kernel in your browser. The Binder badge above opens
the notebook with a native kernel.

To install the released kernel locally, use [Pixi](https://pixi.sh/) to create
a notebook workspace:

```bash
pixi init xeus-r-notebooks
cd xeus-r-notebooks
pixi add xeus-r jupyterlab
pixi run jupyter lab
```

The released package is also available on conda-forge for Conda and Mamba.

## Build and test from source

Install [Pixi](https://pixi.sh/latest/installation/) and run the commands below
from the repository root. Pixi uses the versions in `pixi.lock` and installs
the required environment when you first run a task.

### Native kernel

On Linux or macOS, build and test the kernel in both REPL modes:

```bash
pixi run --locked validate-native
```

For targeted work, run the build and test steps separately. Use
`--stepping-repl` to test the stepping driver or `--all-repls` for both.

```bash
pixi run --locked build-native
pixi run --locked test-native -k comm
pixi run --locked lab
```

The `lab` task opens [the manual-testing notebook](notebooks/manual-testing.ipynb)
using the installed native kernel. If you already built with another
environment, run `pixi run --locked build-native --fresh` first.

### WebAssembly and JupyterLite

On Linux x86-64 or Apple Silicon macOS, build the WebAssembly kernel and
run its C++ tests under Node.js:

```bash
pixi run --locked -e wasm-build test-wasm
```

To build the kernel and open the manual-testing notebook in local
JupyterLite, run:

```bash
pixi run --locked -e wasm-build open-jupyterlite-test-notebook
```

Press Ctrl+C in the terminal to stop the server. Pass `--no-browser` to
print the notebook URL without opening it. Run cells individually and
skip the intentional infinite-loop interrupt test, which is for the native
kernel.

### Use the development scripts directly

The Pixi tasks call the scripts in [`dev/`](dev/). With the corresponding
environment active, you can invoke them directly:

| Script | Purpose |
| --- | --- |
| `dev/build.sh` | Configure, build, and install xeus-r. Extra arguments go to CMake. |
| `dev/test.sh` | Run C++ and kernel tests. Extra arguments go to pytest. |
| `dev/validate.sh --native` | Build and test both native REPL modes. Add `--fresh` after switching environments. |
| `dev/lab.sh` | Open the manual-testing notebook with the installed native kernel. |
| `dev/open-jupyterlite-test-notebook.sh` | Build the WebAssembly kernel and open the manual-testing notebook in JupyterLite. |

Both `dev/build.sh` and `dev/test.sh` default to native. Pass `--platform wasm`
before other arguments to build or test WebAssembly. In that mode
`dev/test.sh` runs the C++ tests and passes extra arguments to CTest.
The existing Conda environment files are available for direct use with
Micromamba.

## Documentation and contributing

See the [user documentation](https://xeus-r.readthedocs.io/) and
[contribution guide](CONTRIBUTING.md).

## License

This software is licensed under the `GNU General Public License v3`.

See the [LICENSE](LICENSE) file for details.
