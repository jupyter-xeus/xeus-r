# Agent instructions for xeus-r

## Project overview

xeus-r is a Jupyter kernel for the R programming language, built on the xeus C++ framework.

The project supports two execution targets:

- Native kernels using xeus-zmq.
- WebAssembly kernels using xeus-lite and Emscripten.

The kernel's R code, its runtime, is in `src/r/`: it is embedded in the kernel at build time and sourced at startup into an environment that the kernel owns (`src/xr_runtime.cpp`). It attaches its API for R code to the search path as `tools:xeus-r`.

[hera](https://github.com/r-jupyter/hera), the R package of the kernel's extension points, such as `mime_bundle()` and `display()`, is developed in its own repository. It calls the kernel only through the `.xr.api.*` functions of `tools:xeus-r` (`src/r/api.R`). The kernel works without hera: it attaches hera at startup when it is installed, and represents a value with hera's `mime_bundle()` only when hera has a method for its class (`src/r/hera.R`, `src/r/render.R`).

Changes should preserve compatibility with both execution targets unless explicitly scoped otherwise.

## Repository layout

| Path | Responsibility |
| --- | --- |
| `src/` | C++ kernel implementation |
| `include/xeus-r/` | Public C++ headers |
| `src/xinterpreter.cpp` | R interpreter integration |
| `src/xinterpreter_wasm.cpp` | WebAssembly-specific interpreter functionality |
| `src/xsession.cpp` | Execution dispatch and session lifecycle |
| `src/routines.cpp` | Native routines exposed to R |
| `src/xr_safe.hpp` | R execution and exception boundaries |
| `src/rtools.hpp` | Internal R interoperability helpers |
| `src/xr_runtime.cpp` | Loading the kernel's R runtime |
| `src/r/` | The kernel's R runtime |
| `test/` | Python kernel integration tests |
| `test/jupyterlite/` | Browser tests of the WebAssembly kernel in JupyterLite |
| `test/cpp/` | C++ unit tests |
| `test/r/` | Tests of the kernel's R runtime |
| `dev/` | Local development and validation scripts |
| `cmake/` | CMake dependency discovery and build support |
| `wasm_patches/` | WebAssembly JavaScript integration |

Read the relevant implementation and tests before making architectural changes.

## Development environment

Development environments are defined with [Pixi](https://pixi.sh) in
`pixi.toml` and locked in `pixi.lock`:

- `default` for native development.
- `wasm-build` for the WebAssembly build tools (Linux x86-64 and Apple Silicon macOS).
- `wasm-host` for the `emscripten-wasm32` target libraries, installed by the `wasm-build` tasks.
- `oldest-r` for native development on the oldest R that xeus-r supports, 4.6.0, built in `build-oldest-r/`. CI tests it on Linux. Run its tasks with `-e oldest-r`, for example `pixi run -e oldest-r test-r`.

Run development commands as Pixi tasks with `pixi run <task>`. Pixi selects the environment each task needs. CI runs the same tasks with `--locked`.

`environment.yml` is the Binder environment and `docs/environment.yml` the Read the Docs environment. They are not development environments.

Do not introduce machine-specific paths, assume a particular operating system, or modify dependency versions merely to work around local configuration problems.

## Build and validation

Prefer the Pixi tasks over manually reproducing build commands. Run them from the repository root.

```bash
# Incremental native and WebAssembly validation
pixi run validate

# Fresh CMake configuration and validation
pixi run validate --fresh

# Native validation only
pixi run validate --native

# WebAssembly validation only
pixi run validate --wasm
```

For targeted development:

```bash
pixi run build
pixi run test         # all native tests: C++, kernel and R runtime
pixi run test-cpp     # native C++ tests
pixi run test-kernel  # Python kernel tests
pixi run test-r       # tests of the kernel's R runtime (test/r/)
pixi run build-wasm
pixi run test-wasm    # WebAssembly C++ tests under Node.js
pixi run test-browser # WebAssembly kernel in JupyterLite, in headless Chromium
```

Additional arguments to `build` and `build-wasm` are passed to CMake, to `test-cpp` and `test-wasm` to CTest, to `test-kernel` and `test-browser` to pytest, and to `test-r` as a filter on test file names. `test` takes no arguments. `test-wasm` and `test-browser` build the WebAssembly kernel first. WebAssembly has no R runtime tests yet.

For example:

```bash
pixi run test-kernel -k comm
pixi run test-cpp -R session
```

Desktop builds run the continuous R main loop. WebAssembly steps the R
REPL a line at a time (`src/xr_repl_step.hpp`) so it can yield to the
browser. The stepping driver has dedicated C++ tests.

`test-cpp`, `test-kernel` and `lab` stop when what they use wasn't built from the current sources (`check_build()` in `dev/common.sh`). `test-r` reads `src/r/` itself and needs no build.

Validation builds and installs the kernel before running tests. Do not assume that running pytest alone exercises the latest implementation.

CI fails when building changes the working tree, for example when Air reformats the R sources. Build before committing and include the resulting changes.

Use fresh configuration when changing CMake configuration, dependencies or toolchains.

To validate every commit of a series, for example each boundary of stacked pull requests, use `dev/validate-commits.sh`. It checks out each commit in turn in the current worktree, runs that commit's `dev/validate.sh` with the options given after `--`, and restores the original branch:

```bash
./dev/validate-commits.sh origin/dev/native-repl..HEAD -- --native
```

The options after `--` must be supported by every commit validated. Files that validation modifies or creates are reported, because they mean a commit is not up to date, and are discarded before the next commit. Do not edit the worktree while the script runs.

Report the validation actually performed, including failures, skipped tests and unavailable environments. Do not claim that a target has been validated when its tests have not been run.

### R package dependencies

- Prefer packages from the tidyverse and r-lib ecosystems.
- Packages may be used by the kernel's R runtime when they are available on conda-forge, and on emscripten-forge for the WebAssembly kernel.
- The runtime binds the functions it uses from other packages in `src/r/imports.R`, or calls them with `::`: its environment does not see the search path. A test in `test/r/` checks it.
- Keep `pixi.toml` in step with the packages the runtime uses:
  - packages the runtime uses in the `native` and `wasm-host` features;
  - test and development dependencies in the `native` feature.
- Run `pixi lock` after changing `pixi.toml` and commit `pixi.lock` with it. Update locked versions deliberately, not as a side effect of unrelated changes.

### R source formatting

R sources in `src/r/` and `test/r/` are formatted using Air, with the
repository-level configuration in `air.toml`.

The build tasks automatically format R sources.

To format R sources independently:

    pixi run format

To check formatting without modifying files:

    pixi run format --check

Use the Air version pinned in `pixi.toml`. Avoid manual formatting changes that conflict
with Air.

## C++ conventions

- Use C++17, the current project baseline.
- Follow the formatting and naming conventions of the surrounding code.
- Prefer RAII and explicit ownership over manual resource management.
- Prefer typed interfaces over untyped pointers and implicit conversions.
- Use cpp11 abstractions where they improve R interoperability, ownership or readability.
- Keep cpp11 an internal implementation dependency unless a public API change is explicitly intended.
- Avoid unnecessary dependencies and unrelated refactoring.

Do not introduce C++20 features without an explicit decision to change the project's language baseline.

## R runtime safety

R is not a generally thread-safe runtime.

All R API operations must execute on the thread that owns the R runtime, including evaluation, allocation, object preservation and release.

In particular:

- Do not access or manipulate R objects from arbitrary kernel or worker threads.
- Do not transfer R objects across execution boundaries without an explicitly safe ownership and lifetime model.
- Ensure that destructors releasing R resources execute on the appropriate thread.
- Distinguish borrowed R objects from independently preserved objects.
- Ensure that objects remain reachable by the R garbage collector for their entire required lifetime.

### Error and unwind handling

R errors can perform non-local jumps that bypass C++ destructors.

`R_ToplevelExec` provides an R execution recovery boundary. It does not, by itself, guarantee C++ stack unwinding.

Use the existing abstractions in `src/xr_safe.hpp` for embedded R execution and native routine entry points.

When introducing R API calls that can trigger non-local jumps, consider whether cpp11 unwind protection or another explicit protection mechanism is required.

Do not assume that every cpp11 operation is unwind-safe.

Preserve the distinction between:

- Embedded R execution initiated by the kernel.
- Native routines invoked from R.
- C++ exceptions.
- R conditions and unwind continuations.

Do not allow C++ exceptions to escape through R's C ABI. R unwind continuations must be handled within the appropriate R execution context.

## Session and concurrency

The session abstraction coordinates execution between the kernel and R runtime.

When modifying session dispatch, interpreter execution or callbacks, consider:

- Thread affinity.
- Synchronous and asynchronous dispatch.
- Reentrant calls.
- Exception propagation.
- Resource ownership.
- Shutdown ordering.
- Deadlock prevention.

Use the existing session abstraction rather than introducing independent dispatch mechanisms.

Preserve the single-threaded WebAssembly execution model. Native threading assumptions must not leak into shared code.

## R and C++ interoperability

The boundary between the C++ kernel and its R runtime should remain explicit, and hera should use only the runtime's `.xr.api.*` functions.

The `.xr.api.*` functions are a contract with hera, in terms of capabilities (`src/r/api.R`), so that the kernel and hera are updated independently. Never change a released capability's arguments or behaviour: add a new capability, and keep the old one until a release removes it and says so.

When modifying native routines:

- Keep R wrappers and native routine registration consistent.
- Preserve existing R-facing names and argument semantics unless intentionally changing the API.
- Validate R object types and lengths where required.
- Handle `NULL`, missing values and empty vectors deliberately.
- Preserve UTF-8 encoding across the R, C++ and Jupyter boundaries.
- Treat external pointer ownership and finalization explicitly.

An external pointer's R type does not establish the type or validity of the underlying native object.

Avoid creating ownership cycles between R objects, external pointers and native callback state.

## Jupyter protocol

Preserve the semantics of Jupyter messages and their associated lifecycle.

When modifying interpreter or communication functionality, consider:

- Execution requests and replies.
- Error reporting.
- Display data and MIME bundles.
- Stream output.
- Completion and inspection.
- Comm targets and comm lifecycle.
- Binary message buffers.

Prefer regression tests that exercise observable protocol behaviour rather than internal implementation details.

## Testing

Add regression tests for bug fixes and tests for new behaviour.

Choose the appropriate test layer:

- C++ tests for ownership, dispatch, exception handling and low-level R interoperability.
- Python kernel tests for Jupyter protocol behaviour and end-to-end native kernel functionality.
- Tests of the R runtime, in `test/r/`, for R-side functionality.

C++ tests are registered through CTest in `test/cpp/CMakeLists.txt`.

The `add_r_test()` helper supports native and WebAssembly execution. Prefer extending this mechanism for portable R interoperability tests.

Tests requiring native threading must be excluded from WebAssembly builds.

WebAssembly C++ tests run through Node.js. Passing these tests does not establish browser-level or JupyterLite integration correctness: `test/jupyterlite/` covers what the frontend receives there.

Do not weaken assertions, introduce arbitrary delays, or skip failing tests merely to obtain a successful validation.

## Build system and portability

The project uses CMake and supports native and Emscripten builds.

- Preserve static and shared library configurations.
- Preserve Windows/MSVC compatibility.
- Respect the distinction between build and target environments when cross-compiling.
- Keep dependency discovery compatible with environment-provided installation prefixes.
- Do not assume that native and WebAssembly environments provide identical dependency versions.
- Preserve WebAssembly exception and longjmp support.

Avoid suppressing compiler or linker warnings without understanding their cause.

## Contribution workflow

Follow `CONTRIBUTING.md` and the Project Jupyter contribution guidelines.

- Inspect the working tree before making changes.
- Preserve existing user changes.
- Keep changes focused on the requested objective.
- Separate unrelated fixes and refactoring.
- Include tests and documentation when appropriate.
- Explain architectural decisions and known limitations.
- Do not commit generated build artifacts or local environment configuration.
- Do not commit, push, merge or rewrite Git history unless requested.

When completing a task, summarize the changes, validation results and remaining concerns.

### CI targets

On pushes and pull requests, markers in the message of the latest commit restrict which CI jobs run:

| Marker | Effect |
| --- | --- |
| `[ci windows]` | Run only the Windows job of the CI workflow |
| `[ci unix]` | Run only the Linux and macOS jobs of the CI workflow |

Use them to iterate quickly on a platform-specific change, for example `[ci windows]` while developing for Windows.

Before a pull request that changes code, build or CI configuration is merged, CI must have run in full and passed on its latest commit. Either the latest commit carries no marker, or a full run of the workflows is started manually.

Pull requests that only change documentation, such as Markdown files, do not need CI: add GitHub's `[skip ci]` to their commit messages.
