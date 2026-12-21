Troubleshooting the native R kernel
===================================

The R kernel is missing or does not start
-----------------------------------------

Run the following commands from the environment where you start JupyterLab:

.. code-block:: bash

   jupyter kernelspec list
   xr --version

If the R kernel is missing from the list, check that JupyterLab and xeus-r
are installed in that same environment. If it is listed but does not start,
open the ``kernel.json`` in the reported kernelspec directory. Check that the
first entry in ``argv`` points to, or resolves to, the intended ``xr``
executable.

On Linux and macOS, ``xr`` validates that ``R_HOME`` points to an R
installation containing ``etc/Renviron``. If it reports that ``R_HOME`` is
missing or invalid, activate the environment that provides R before
starting JupyterLab. In a Bash shell, check ``R RHOME``, and if it returns
the intended installation, run:

.. code-block:: bash

   export R_HOME="$(R RHOME)"
   jupyter lab

The kernel stops or restarts during execution
--------------------------------------------

Try the same cell with a smaller input and watch the kernel process's
memory use. If the operating system terminated it for running out of
memory, the kernel may stop without showing an R error in the notebook.
Also check the terminal where JupyterLab is running.

To capture a native kernel log, set ``JUPYTER_LOGFILE`` to a writable path
in the environment that launches the kernel and start it again. For
example, in Bash:

.. code-block:: bash

   JUPYTER_LOGFILE="$PWD/xeus-r.log" jupyter lab

Packages do not load
--------------------

Check ``R.version.string`` and ``.libPaths()`` in the notebook. If a
package was built for a different R installation, reinstall it in the
environment used by the kernel. If a Conda environment mixes packages
from different channels, retry the problem in a fresh conda-forge
environment rather than switching individual libraries in place.

Reporting a problem
-------------------

Include your operating system, the output of ``xr --version``, your R and
JupyterLab versions, how you installed xeus-r, and a minimal notebook
or cell that reproduces the problem. Include the relevant terminal
output or kernel log after removing credentials and other private data.
