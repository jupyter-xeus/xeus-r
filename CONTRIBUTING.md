# Contributing to xeus-r

Xeus and xeus-r are subprojects of Project Jupyter and subject to the
[Jupyter governance](https://github.com/jupyter/governance) and
[Code of conduct](https://github.com/jupyter/governance/blob/main/docs/conduct/code_of_conduct.md).

## General Guidelines

For general documentation about contributing to Jupyter projects, see the
[Project Jupyter Contributor Documentation](https://docs.jupyter.org/en/latest/contributing/content-contributor.html).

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
pixi run build
pixi run lab
```

`pixi run lab` saves the notebooks of `notebooks/` without their outputs,
execution counts and kernel version, so that running them leaves the Git
working tree clean and only your edits show up. Outputs stay on screen until
you close or reload the notebook. If you edit these notebooks with another
tool, clear their outputs before committing.

To try the same notebook in JupyterLite, run:

```bash
pixi run open-jupyterlite-test-notebook
```

The launcher builds the local WebAssembly kernel and opens the notebook
in your browser. Press Ctrl+C in the terminal to stop the server. Pass
`--no-browser` to print the notebook URL without opening it. Run cells
individually and skip the intentional infinite loop, which tests
interrupts on the native kernel.
