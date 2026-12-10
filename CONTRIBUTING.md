# Contributing to xeus-r

Xeus and xeus-r are subprojects of Project Jupyter and subject to the
[Jupyter governance](https://github.com/jupyter/governance) and
[Code of conduct](https://github.com/jupyter/governance/blob/master/conduct/code_of_conduct.md).

## General Guidelines

For general documentation about contributing to Jupyter projects, see the
[Project Jupyter Contributor Documentation](https://jupyter.readthedocs.io/en/latest/contributor/content-contributor.html).

## Community

The Xeus team organizes public video meetings. The schedule for future meetings and
minutes of past meetings can be found on our
[team compass](https://jupyter-xeus.github.io/).

## Setting up a development environment

First, you need to fork the project. Then setup your environment:

```bash
# create a new conda environment
conda create -f environment-dev.yml
conda activate xeus-r

# download xeus-r from your GitHub fork
git clone https://github.com/<your-github-username>/xeus-r.git
```

You may also want to install a C++ compiler, and cmake from conda if they are not
available on your system.

## Building and installing xeus-r

```bash
# Create a directory for building
mkdir build && cd build
# Generate the makefile with cmake
cmake -D CMAKE_BUILD_TYPE=Release -D CMAKE_PREFIX_PATH=$CONDA_PREFIX -D CMAKE_INSTALL_PREFIX=$CONDA_PREFIX -D CMAKE_INSTALL_LIBDIR=lib ..
# Build and install
make install -j2
```

## Running the tests

To run Python tests, from the build directory, type

```bash
cd ../test
pytest . -vvv
```

## Testing the kernel by hand

`notebooks/manual-testing.ipynb` walks through the kernel's features, one cell
at a time, with what each cell should show. Build and install the kernel, then
open the notebook in JupyterLab from the repository root:

```bash
./dev/build.sh
./dev/lab.sh
```

Clear the notebook's outputs before committing changes to it.

To try the same notebook in JupyterLite, set up the WebAssembly build and
host environments described in [README.md](README.md), then run:

```bash
./dev/lite.sh
```

The launcher builds the local WebAssembly kernel and opens the notebook
in your browser. Press Ctrl+C in the terminal to stop the server. Pass
`--no-browser` to print the notebook URL without opening it. Run cells
individually and skip the intentional infinite loop, which tests
interrupts on the native kernel.
