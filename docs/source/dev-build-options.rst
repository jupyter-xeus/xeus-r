..  Copyright (c) 2023,    

   Distributed under the terms of the GNU General Public License v3.  

   The full license is in the file LICENSE, distributed with this software.

Build and configuration
=======================

Pass a CMake option to the native Pixi build as, for example,
``pixi run build -DXEUS_R_BUILD_STATIC=OFF``. The defaults below are
the CMake defaults before platform-specific overrides.

Building the libraries
----------------------

- ``XEUS_R_BUILD_SHARED`` (ON): Build the shared ``xeus-r`` library.
- ``XEUS_R_BUILD_STATIC`` (ON): Build the static ``xeus-r-static`` target.
- ``XEUS_R_USE_SHARED_XEUS`` (ON): Link the xeus-r libraries against
  shared ``xeus``. Set it to OFF to use ``xeus-static`` instead.

Building the native kernel
--------------------------

- ``XEUS_R_BUILD_EXECUTABLE`` (ON): Build the native ``xr`` executable.
- ``XEUS_R_USE_SHARED_XEUS_R`` (ON): Link ``xr`` against shared ``xeus-r``.
  Set it to OFF to use ``xeus-r-static``. Keep the matching library
  build option enabled when building the executable.

For a static-only native build, also disable C++ tests because several
native tests link to the shared ``xeus-r`` target:

.. code-block:: bash

   pixi run build -DXEUS_R_BUILD_SHARED=OFF -DXEUS_R_USE_SHARED_XEUS_R=OFF -DBUILD_TESTING=OFF

Building the WebAssembly kernel
-------------------------------

``pixi run build-wasm`` configures CMake with the Emscripten toolchain.
The Emscripten build turns off the native executable and the shared
xeus-r library, builds the static library, and links the WebAssembly
kernel against it.

- ``XEUS_R_EMSCRIPTEN_WASM_BUILD`` (OFF): Mark the generated CMake
  package configuration as WebAssembly so it does not look for
  ``xeus-zmq``. The Pixi WebAssembly build sets this to ON; the option
  does not select the Emscripten toolchain on its own.
- ``XEUS_R_LINK_LIBPYTHON`` (OFF): In an Emscripten build, also link
  Python and its supporting libraries. This requires Python 3.13 built
  with Emscripten, with its static archives installed under the target
  prefix. The Pixi ``wasm-host`` environment does not provide them.
  This does not build a Python extension module.

Building the tests
------------------

- ``BUILD_TESTING`` (ON): Build and register the C++ tests for the
  native or WebAssembly target.

For native C++ tests, leave ``XEUS_R_BUILD_SHARED`` enabled even when
``xr`` links against the static library. Run ``pixi run build`` with that
configuration before ``pixi run test-cpp``.

Run the WebAssembly C++ tests under Node.js with ``pixi run test-wasm``.
That task builds the WebAssembly kernel before running the tests.
