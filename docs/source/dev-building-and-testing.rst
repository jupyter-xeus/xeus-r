Building and testing
====================

Run the development commands below from the repository root. Install
`Pixi <https://pixi.sh/>`_ first. The dependency definitions are in
``pixi.toml`` and the exact versions are in ``pixi.lock``.

Choose an environment
---------------------

- ``default`` builds the native kernel. ``oldest-r`` uses the oldest supported
  R version and a separate build directory.
- ``wasm-build`` provides the WebAssembly build tools on Linux x86-64 and
  Apple Silicon macOS. Its tasks install ``wasm-host``, which supplies the
  libraries for ``emscripten-wasm32``.

The repository's ``environment.yml`` is for Binder, and
``docs/environment.yml`` is for the documentation build. Neither replaces the
Pixi development environments. See :doc:`dev-build-options` for CMake options.

Native build and tests
----------------------

.. code-block:: bash

   pixi run --locked build
   pixi run --locked test

The build installs the kernel used by the tests. For focused changes, use
``test-cpp`` for CTest targets in ``test/cpp/``, ``test-kernel`` for Python
integration tests in ``test/``, or ``test-r`` for the R runtime tests in
``test/r/``. For example, ``pixi run test-cpp -R session`` filters CTest and
``pixi run test-kernel -k comm`` filters pytest. Use
``pixi run -e oldest-r test-r`` to run the R tests with the older environment;
build that environment first if it has not been installed.

Use ``pixi run validate --native`` to build and test in one command. Add
``--fresh`` if you changed the toolchain or CMake configuration.
``dev/build.sh`` and ``dev/test.sh`` implement the targeted tasks;
``dev/validate.sh`` orchestrates the build and test sequence. For a patch series,
``dev/validate-commits.sh <base>..HEAD -- --native`` checks every commit in
the current worktree. Avoid editing that worktree while it runs.

WebAssembly
-----------

.. code-block:: bash

   pixi run build-wasm
   pixi run test-wasm
   pixi run test-browser
   pixi run open-jupyterlite-test-notebook

The test task builds the WebAssembly kernel and runs its C++ tests under
Node.js. The browser tests, in ``test/jupyterlite/``, run cells in JupyterLite in
headless Chromium. The notebook command opens a local JupyterLite session for
manual checks. The native Python kernel and R runtime test layers do not
currently run on the WebAssembly target.

Formatting and CI
-----------------

``pixi run format --check`` checks R formatting with the pinned Air version.
Build tasks format R sources, so check the Git diff after building and include
any required formatting changes. CI checks that a build does not modify
tracked files.

The native CI workflow builds and tests on Linux, macOS and Windows, with an
additional oldest-R Linux job. The notebook site workflow builds and tests the
WebAssembly target. Use ``[ci windows]`` or ``[ci unix]`` in the commit message
only when intentionally limiting a platform-specific validation run. For
documentation-only commits, the repository uses ``[skip ci]``.

Hera and releases
-----------------

Kernel runtime tests here are separate from tests in the
`Hera R package <https://github.com/r-jupyter/hera>`_. Send changes to Hera's
public R help and roxygen2 sources to that repository. Use Air for R
formatting; avoid copying generated help files between the projects.

Check the up-to-date
`contributor guide <https://github.com/jupyter-xeus/xeus-r/blob/main/CONTRIBUTING.md>`_
for submission and manual testing. Releases are handled separately from
contributor build and test runs; see the
`published release notes <https://github.com/jupyter-xeus/xeus-r/releases>`_.
