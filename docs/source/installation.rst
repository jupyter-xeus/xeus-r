.. Copyright (c) 2026, QuantStack

   Distributed under the terms of the GNU General Public License v3.

   The full license is in the file LICENSE, distributed with this software.

Installation
============

xeus-r is packaged on conda-forge for Linux, macOS and Windows. The package
installs R too: the kernel runs the R of its own environment, not another one
installed on the computer.

With mamba or conda
-------------------

.. code-block:: bash

   mamba create -n xeus-r -c conda-forge xeus-r jupyterlab
   mamba activate xeus-r
   jupyter lab

``conda`` accepts the same commands.

With Pixi
---------

From the directory where you want to keep your notebooks:

.. code-block:: bash

   pixi init --channel conda-forge xeus-r-notebooks
   cd xeus-r-notebooks
   pixi add xeus-r jupyterlab
   pixi run jupyter lab

Then create a notebook with the **xr** kernel. If it is not listed,
``jupyter kernelspec list`` shows the kernels that Jupyter finds.

R packages
----------

The kernel sees the R packages of its environment. Most CRAN packages are on
conda-forge, with an ``r-`` prefix and in lower case:

.. code-block:: bash

   mamba install -c conda-forge r-dplyr r-ggplot2

or, with Pixi, ``pixi add r-dplyr r-ggplot2``. ``install.packages()`` works
too, but packages with compiled code may need compilers in the environment.

Without installing
------------------

`JupyterLite <https://jupyter-xeus.github.io/xeus-r/>`_ runs xeus-r in the
browser.

From source
-----------

See `Develop with Pixi
<https://github.com/jupyter-xeus/xeus-r#develop-with-pixi>`_ in the README.
