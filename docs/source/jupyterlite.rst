Run R in the browser with JupyterLite
=====================================

The xeus-r kernel in JupyterLite runs R as WebAssembly in your browser,
not in a local R process or on a remote Jupyter server.

Try the demo
------------

Open the `xeus-r demo <https://jupyter-xeus.github.io/xeus-r/>`_, open
``xeus-r.ipynb``, and select the R (xr) kernel if prompted. For a quick
check, run this code in an R cell:

.. code-block:: r

   1 + 1

The result is ``2``. To see which packages are installed in this
deployment, run:

.. code-block:: r

   installed.packages()[, "Package"]

The package list depends on the deployment. For example, the demo
includes ``dplyr`` and ``htmltools`` through its WebAssembly build
environment, but does not install ``plotly``.

Times are in the time zone of your browser. To use another one, set it with
``Sys.setenv(TZ = "UTC")``, for example.

Install a package for the session
---------------------------------

``install.packages()`` doesn't work in the browser. If a package is not in
the deployment, but `emscripten-forge
<https://prefix.dev/channels/emscripten-forge/6x>`_ has it, or conda-forge for
a package without compiled code, install it for the session from a cell, under
its conda name:

.. code-block:: text

   %mamba install r-readr

``library(readr)`` then works, until the kernel restarts. The kernel suggests
this command when a cell fails because a package is missing. To have the
package each time, add it to the site's environment, as below.

The packages of the site stay, if it records which ones were requested. Sites
built from an ``environment.yml`` do, and so does the demo. A site built with
``--XeusAddon.prefix`` from an environment that Pixi created doesn't, and
``%mamba install`` then removes the packages that the new one doesn't need. Name
those that you use as well, for example ``%mamba install r-readr r-dplyr``.

Build your own site
-------------------

Install JupyterLite and the Xeus add-on in your site build environment.
Follow the `jupyterlite-xeus installation guide
<https://jupyterlite-xeus.readthedocs.io/en/latest/#installation>`_ for
the additional resolver requirements. In the directory where you will
run the build, create an ``environment.yml``:

.. code-block:: yaml

   name: xeus-r-browser
   channels:
     - https://prefix.dev/emscripten-forge/6x
     - https://repo.prefix.dev/conda-forge
   dependencies:
     - xeus-r
     - r-dplyr

Then build the static site:

.. code-block:: bash

   jupyter lite build --output-dir dist

Serve or deploy the contents of ``dist`` as a static site. The add-on
solves the environment for the ``emscripten-wasm32`` platform and
includes the kernel in the build. Put your notebooks in a contents
directory and pass that directory using ``--contents`` if you want the
notebooks included.

Add packages under ``dependencies`` and rebuild. Use the package names
from the WebAssembly channel, which typically have an ``r-`` prefix
(e.g., add ``r-dplyr`` to the file and call ``library(dplyr)`` in R).
A package being available on CRAN or on a desktop conda-forge platform
does not mean a compatible WebAssembly build is available. See the
`jupyterlite-xeus environment guide
<https://jupyterlite-xeus.readthedocs.io/en/latest/environment.html>`_
for more options.

Browser limitations
-------------------

- The WebAssembly kernel runs R on a single thread. Do not rely on
  code that starts native worker threads or forks R processes.
- A running cell cannot be interrupted: the interrupt button only cancels
  the cells that are waiting to run. To stop a cell, restart the kernel,
  which loses the variables of the session. See `issue #281
  <https://github.com/jupyter-xeus/xeus-r/issues/281>`_.
- ``download.file()`` and ``url()`` use browser networking. A server
  must allow the request under the browser's cross-origin rules. A URL
  that works in desktop R may not work in JupyterLite.
- WebAssembly shared libraries must be compatible with the environment
  and with one another. If loading a package fails, rebuild with a
  consistent current set of packages before assuming a package cannot
  be used. See `issue #158
  <https://github.com/jupyter-xeus/xeus-r/issues/158>`_ for a historical
  loader conflict that was resolved with updated dependencies.

How the demo is built
---------------------

The `deployment workflow
<https://github.com/jupyter-xeus/xeus-r/blob/main/.github/workflows/deploy-github-page.yml>`_
builds and tests the WebAssembly kernel with Pixi, then passes the
resulting ``wasm-host`` environment to ``jupyter lite build`` using
``--XeusAddon.prefix``. It mounts the demo's R startup profiles and
adds the example notebook before deploying the static site to GitHub
Pages. Use the environment-file approach above if you want to use the
published kernel instead of building it from source.
