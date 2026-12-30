.. Copyright (c) 2023, QuantStack

   Distributed under the terms of the GNU General Public License v3.

   The full license is in the file LICENSE, distributed with this software.

Usage
=====

Start JupyterLab with ``jupyter lab``, or Jupyter Notebook with ``jupyter
notebook``, and create a notebook with the **xr** kernel, which is listed with
your R version, for example **R 4.6 (xr)**.

Values
------

A cell shows the value of each of its expressions, as R's console does, unless
it is invisible. A package can give a class a rich representation, such as a
table in HTML, with a method for ``mime_bundle()`` of the `hera
<https://github.com/r-jupyter/hera>`_ package: `jupyter.display
<https://github.com/r-jupyter/jupyter.display>`_ does, for data frames and other
everyday values. Values of these classes are shown richly wherever they are in
the cell, and the others as ``print()`` shows them. ``print(x)`` always writes
text.

Quitting R
----------

``q()`` ends the R session as it does in R: it runs ``.Last()``, the cell
completes, and the cells that follow don't run. Jupyter then starts a new,
empty session, and JupyterLab says that the kernel appears to have died. In
JupyterLite, where nothing starts a new session, restart the kernel from the
Kernel menu.

Plots
-----

A cell shows its plots together when it ends, after its text and its other
values, and before its last value. To animate a plot, call
``hera::clear_output(wait = TRUE)`` before drawing each frame: it shows the
previous one until the next is ready.

These options set the size and look of plots, with ``options()``, or with
``hera::cell_options()`` for one cell:

- ``jupyter.plot_width`` and ``jupyter.plot_height``, in inches: 7 by default;
- ``jupyter.plot_res``, in pixels per inch: 120;
- ``jupyter.plot_pointsize``, the size of text: 12;
- ``jupyter.plot_bg``, the background: ``"white"``;
- ``jupyter.plot_mimetypes``, the formats: ``c("text/plain", "image/png")``.
  ``"image/svg+xml"``, ``"image/jpeg"`` and ``"application/pdf"`` are the
  others.

For example, ``options(jupyter.plot_width = 10, jupyter.plot_height = 4)``. The
``repr.plot.*`` options of IRkernel and earlier versions of xeus-r, such as
``repr.plot.width``, are deprecated: they still work, with a warning.

A plot ends with its cell: ``lines()`` or ``abline()`` in another cell have no
plot to add to, and ``par()`` settings are back to their defaults. To continue
a plot in another cell, record it at the end of the first one:

.. code-block:: r

   plot(1:3)
   p <- recordPlot()

and replay it in the other, which shows the whole plot:

.. code-block:: r

   replayPlot(p)
   lines(3:1)

A file opened with ``pdf()`` or ``png()`` is different: it stays open, and gets
the plots of the next cells instead of the notebook, until ``dev.off()``.

ggplot2 plots are objects, and need none of this: ``p + geom_smooth()`` works in
any cell.

Web pages
---------

R code that opens a web page, such as ``browseURL()`` or ``help.start()``, shows
a link in the cell's output: the kernel may run on another machine than your
browser. Files aren't opened, and the output says where they are. The same goes
for objects that print in the viewer of an IDE, such as gt tables, which the
`jupyter.display <https://github.com/r-jupyter/jupyter.display>`_ package shows
in the notebook. Images that they give to the viewer, as magick does, are shown.

The ``browser`` and ``viewer`` options do this, and functions that you set in
your ``.Rprofile`` are kept. If the kernel runs on your computer, on macOS or
Linux, this code in a cell opens pages in your browser again:

.. code-block:: r

   options(browser = Sys.getenv("R_BROWSER"))

Commands
--------

On Linux and macOS, what a command writes shows in the cell that runs it, while
it runs, with ``system()`` or ``system2()`` for example. So does what compiled
code writes to the standard output and error of the process, with ``printf()``
for example.

A command left running, as with ``system("command &")``, writes to the cell
that is running at that time, or to the terminal of the Jupyter server when
there is none. When the kernel ends, such a command can end too, the next time
that it writes.

On Windows, the output of commands doesn't show in the notebook. Get it as a
value instead, with ``system(command, intern = TRUE)``.

History
-------

``history()`` shows the code of the cells run so far, and ``savehistory()``
writes it to a file. The history starts empty with each kernel, and isn't saved
when the kernel stops.

Error handling
--------------

An uncaught error is shown as R's console prints it, or as rlang does for
rlang and cli errors, with what the ``rlang_backtrace_on_error`` option asks
for: by default, a reminder to run ``rlang::last_trace()``.
``traceback()`` lists the calls of the last error.

A frontend extension, such as `jupyterlab-r-errors
<https://github.com/r-jupyter/jupyterlab-r-errors>`_, can show errors better
from their structure: their message and bullets as their author wrote them,
and the calls that led to them. The kernel publishes it, as an output of type
``application/vnd.r-jupyter.error+json`` before the error, while an extension
asks for it. ``options(xeusr.error_data = TRUE)`` publishes it always, for
notebooks run without a frontend, and ``FALSE`` never. R packages get the
same structure through the kernel's API: with the calls that led to the error
from a handler of uncaught errors, or from a calling handler, such as those of
``withCallingHandlers()`` and ``rlang::try_fetch()``. A handler of
``tryCatch()`` runs too late for them.

Logging
-------

The kernel keeps a log of its own events, separate from the notebook: its
standard error, which the terminal of the Jupyter server shows, and the file
the ``XEUS_R_LOG_FILE`` environment variable names, if any. In JupyterLite, it
is the browser's console. The log of Jupyter messages is another one, in the
file ``JUPYTER_LOGFILE`` names. Each line of the kernel's log has a level:
``error``, ``warning``, ``info`` or ``debug``. For example, an error in a
handler that a package registered is logged as an error.

Messages are logged up to the level ``options(xeusr.log_level = )`` gives,
or else the ``XEUS_R_LOG_LEVEL`` environment variable, which a kernelspec
can set, or else ``"warning"``. ``"off"`` logs nothing.

Packages write to the kernel's log with hera's ``xeusr_log()``.

Inline expressions
------------------

A frontend can ask the kernel to evaluate expressions after a cell, with the
``user_expressions`` of an execute request, and get each value in the reply
rather than in the notebook. `MyST's inline expressions
<https://mystmd.org/guide/quickstart-jupyter-lab-myst#inline-expressions>`_ use
them, as in ``The mean is {eval}`mean(x)`.`` in a Markdown cell. Each
expression is evaluated in the global environment, after the cell and only
if it succeeded, and its value is represented as that of a cell, including
with hera's methods. What it prints, displays or plots is not published, and
an error is reported in its own result only.
