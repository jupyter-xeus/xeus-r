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
rlang and cli errors, with what the ``rlang_backtrace_on_error`` option asks
for: by default, a reminder to run ``rlang::last_trace()``.
``traceback()`` lists the calls of the last error.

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

