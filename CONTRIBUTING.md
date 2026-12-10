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

Fork and clone the project, then follow the [Pixi build and test
instructions](README.md#build-and-test-from-source).

## Testing the kernel by hand

[The manual-testing notebook](notebooks/manual-testing.ipynb) walks through
the kernel's features one cell at a time and describes the expected output.
Build and install the kernel, then open the notebook in JupyterLab:

```bash
pixi run --locked build-native
pixi run --locked lab
```

Clear the notebook's outputs before committing changes to it.

To try the same notebook in JupyterLite, run:

```bash
pixi run --locked -e wasm-build open-jupyterlite-test-notebook
```

The launcher builds the local WebAssembly kernel and opens the notebook
in your browser. Press Ctrl+C in the terminal to stop the server. Pass
`--no-browser` to print the notebook URL without opening it. Run cells
individually and skip the intentional infinite loop, which tests
interrupts on the native kernel.
