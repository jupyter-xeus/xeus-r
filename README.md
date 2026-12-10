# ![xeus-r](docs/source/xeus-logo.svg)

[![Build Status](https://github.com/jupyter-xeus/xeus-r/actions/workflows/main.yml/badge.svg)](https://github.com/jupyter-xeus/xeus-r/actions/workflows/main.yml)
[![Documentation Status](http://readthedocs.org/projects/xeus-r/badge/?version=latest)](https://xeus-r.readthedocs.io/en/latest/?badge=latest)
[![Binder](https://mybinder.org/badge_logo.svg)](https://mybinder.org/v2/gh/jupyter-xeus/xeus-r/main?urlpath=/lab/tree/notebooks/xeus-r.ipynb)
[![lite-badge](https://jupyterlite.rtfd.io/en/latest/_static/badge.svg)](https://jupyter-xeus.github.io/xeus-r/)
[![R-CMD-check](https://github.com/jupyter-xeus/xeus-r/actions/workflows/R-CMD-check.yaml/badge.svg)](https://github.com/jupyter-xeus/xeus-r/actions/workflows/R-CMD-check.yaml)
[![Zulip](https://img.shields.io/badge/social_chat-zulip-blue.svg)](https://jupyter.zulipchat.com/#narrow/channel/539737-Jupyter-Kernels)

`xeus-r` is a Jupyter kernel for the R programming language.

## Installation

xeus-r has been packaged for the mamba package manager on the Linux, Windows, and OS X platforms.

### Installation with mamba or conda

The safest usage is to create an environment named `xeus-r`

```bash
mamba create -n xeus-r
mamba activate xeus-r
```

Then you can install in this environment `xeus-r` and its dependencies

```
mamba install xeus-r -c conda-forge
```

### Installing from source

Xeus-r can be built from sources. We recommend using mamba to create a development environment with all the required dependencies:

```bash
mamba env create -f environment-dev.yml
mamba activate xeus-r
```

Then you can compile and install `xeus-r`

```bash
cmake -S . -B build \
    -DCMAKE_PREFIX_PATH="$CONDA_PREFIX" \
    -DCMAKE_INSTALL_PREFIX="$CONDA_PREFIX" \
    -DCMAKE_INSTALL_LIBDIR=lib

cmake --build build --parallel
cmake --install build
```

## Trying it online

To try out xeus-r interactively in your web browser, just click on the Binder link.

[![Binder](https://mybinder.org/badge_logo.svg)](https://mybinder.org/v2/gh/jupyter-xeus/xeus-r/main?urlpath=/lab/tree/notebooks/xeus-r.ipynb)

To use a WebAssembly build of xeus-r in JupyterLite, follow the link.

[![lite-badge](https://jupyterlite.rtfd.io/en/latest/_static/badge.svg)](https://jupyter-xeus.github.io/xeus-r/)

## Documentation

To get started with using `xeus-r`, check out the full documentation

http://xeus-r.readthedocs.io

## Contributing

See [CONTRIBUTING.md](./CONTRIBUTING.md) to know how to contribute and set up a
development environment.

### Development tools

The `dev/` directory provides scripts for building, installing and
testing xeus-r during development.

#### Local validation

With the native development environment activated, run:

```bash
./dev/validate.sh --native --fresh
```

Subsequent validations can reuse the existing CMake configuration:

```bash
./dev/validate.sh --native
```

To validate both native and WebAssembly builds, run:

```bash
./dev/validate.sh
```

The development environments are also available through Pixi. From the
repository root on Linux or macOS:

```bash
pixi run --locked validate-native
pixi run --locked -e wasm-build test-wasm
pixi run --locked -e wasm-build lite
```

The last command builds the WebAssembly kernel and opens the manual testing
notebook in JupyterLite. Pixi installs the WebAssembly target environment as
part of the build tasks. The Wasm toolchain is available in this workspace
on Linux x86-64 and Apple Silicon.

WebAssembly validation requires `micromamba` and the corresponding
build and host environments when using `dev/validate.sh` directly:

```bash
micromamba create -f environment-wasm-build.yml
micromamba create -f environment-wasm-host.yml
```

The validation script supports the following options:

| Option | Description |
| --- | --- |
| `--incremental` | Reuse the existing CMake configuration (default). |
| `--fresh` | Recreate the CMake configuration. |
| `--native` | Validate the native build only. |
| `--wasm` | Validate the WebAssembly build only. |
| `--all` | Validate both targets (default). |
| `--clipboard` | Copy the validation output to the clipboard (macOS). |
| `--help` | Display available options. |

Options can be combined:

```bash
./dev/validate.sh --fresh --clipboard
```

Validation stops on the first failure and reports elapsed times
for each successfully completed target.

#### Individual build and test scripts

For more targeted development workflows, the individual scripts
can also be invoked directly from the repository root.

| Script | Description |
| --- | --- |
| `dev/build.sh` | Configure, build and install native xeus-r. |
| `dev/test.sh` | Run native C++ and kernel tests. |
| `dev/build-wasm.sh` | Build and install hera and xeus-r for WebAssembly. |
| `dev/test-wasm.sh` | Run WebAssembly C++ tests. |

Native development:

```bash
./dev/build.sh
./dev/test.sh
```

WebAssembly development:

```bash
micromamba run -n xeus-r-wasm-build bash dev/build-wasm.sh
micromamba run -n xeus-r-wasm-build bash dev/test-wasm.sh
```

The build scripts accept additional CMake configuration arguments.
The native test script accepts additional pytest arguments, and
the WebAssembly test script accepts additional CTest arguments.

## License

This software is licensed under the `GNU General Public License v3`.

See the [LICENSE](LICENSE) file for details.
