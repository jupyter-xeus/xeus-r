# hera (development version)

* The kernel's runtime moved out of hera into the xeus-r kernel (#314):
  executing cells, conditions and tracebacks, graphics, completion, comm
  objects and the startup setup of the session. hera calls the kernel
  through the functions the kernel attaches as `tools:xeus-r`, and no longer
  changes the session when loaded.
* `CommManager` is the kernel's comm manager, and `NULL` outside a xeus-r
  kernel. `Comm` and `complete()` are no longer exported: the kernel creates
  comms, and completes code itself.
* `display_data()`, `clear_output()` and `cell_options()` signal an error of
  class `hera_kernel_unavailable` outside a xeus-r kernel.

* Hera no longer exports `View()`. An unqualified `View(df)` now uses R's
  graphical viewer, which requires a screen device: where there is none, it
  explains how to show the data in the cell's output instead.

# hera 0.1.1

* Initial CRAN submission.
