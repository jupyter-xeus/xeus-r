.. Copyright (c) 2023, QuantStack

   Distributed under the terms of the GNU General Public License v3.

   The full license is in the file LICENSE, distributed with this software.

Usage
=====

Launch the Jupyter notebook with `jupyter notebook` or Jupyter lab with `jupyter lab` and launch
a new R notebook by selecting the **xr** kernel.

Code execution and variable display
-----------------------------------

.. image:: code_exec.gif
   :alt: basic_code_execution

Output streams
--------------

.. image:: streams.gif
   :alt: streams

Input streams
-------------

.. image:: input.gif
   :alt: input

Error handling
--------------

.. image:: error.gif
   :alt: error_handling

An uncaught error is shown as R's console prints it, or as rlang does for
rlang and cli errors. When it was raised by calls of your code, a folded
**Backtrace** output follows it: open it to see the calls that led to the
error, each with its location in the notebook's cells. The calls that were
not on the way to the error, such as those of ``tryCatch()``, are folded
under the ones that made them.

The ``xeusr.backtrace`` option chooses how backtraces are shown:

- ``"tree"``, the default: the folded output after the error;
- ``"text"``: the calls, as text in the error output;
- ``"none"``: no backtrace.

For example, ``options(xeusr.backtrace = "text")``. ``traceback()`` and
``rlang::last_trace()`` still show the full backtrace of the last error.

Code completion
---------------

.. image:: code_completion.gif
   :alt: code_completion

Rich display
------------

.. image:: rich_disp.gif
   :alt: rich_display

And of course widgets
---------------------

.. image:: widgets.gif
   :alt: widgets

.. image:: binary.gif
   :alt: widgets_binary

