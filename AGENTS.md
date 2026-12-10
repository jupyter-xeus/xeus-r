# Agent instructions for xeus-r

## Project overview

xeus-r is a Jupyter kernel for the R programming language, built on the xeus C++ framework.

The project supports two execution targets:

- Native kernels using xeus-zmq.
- WebAssembly kernels using xeus-lite and Emscripten.

The repository also contains `hera`, the companion R package implementing the R-side functionality of the kernel.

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
| `hera/` | Companion R package |
| `test/` | Python kernel integration tests |
| `test/cpp/` | C++ unit tests |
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

Run commands with `pixi run --locked`, adding `-e wasm-build` for WebAssembly, so that they use the locked environments. CI uses the same lock file.

`environment.yml` is the Binder environment and `docs/environment.yml` the Read the Docs environment. They are not development environments.

Do not introduce machine-specific paths, assume a particular operating system, or modify dependency versions merely to work around local configuration problems.

The native CMake configuration installs `hera` into the development environment. The WebAssembly build script prepares `hera` for the target environment.

## Build and validation

Prefer the Pixi tasks and the development scripts in `dev/` over manually reproducing build commands.

Run commands from the repository root. `dev/validate.sh` runs each target through its Pixi task and only needs `pixi` on the `PATH`.

```bash
# Incremental hera, native and WebAssembly validation
./dev/validate.sh

# Fresh CMake configuration and validation
./dev/validate.sh --fresh

# Native validation only
./dev/validate.sh --native

# WebAssembly validation only
./dev/validate.sh --wasm
```

For targeted development:

```bash
pixi run --locked build-native
pixi run --locked test-native
pixi run --locked -e wasm-build build-wasm
pixi run --locked -e wasm-build test-wasm
```

These tasks call `dev/build.sh` and `dev/test.sh`. Additional arguments to the build tasks are passed to CMake. Additional arguments to `test-native` are passed to pytest, and to `test-wasm` are passed to CTest. `test-wasm` builds the WebAssembly kernel first.

For example:

```bash
pixi run --locked test-native -k comm
```

Desktop builds run the continuous R main loop. WebAssembly steps the R
REPL a line at a time (`src/xr_repl_step.hpp`) so it can yield to the
browser. The stepping driver has dedicated C++ tests.

The validation script builds and installs the kernel before running tests. Do not assume that running pytest alone exercises the latest implementation.

CI fails when building changes the working tree, for example when Air reformats hera or roxygen2 regenerates its documentation. Build before committing and include the resulting changes.

Use fresh configuration when changing CMake configuration, dependencies or toolchains.

To validate every commit of a series, for example each boundary of stacked pull requests, use `dev/validate-commits.sh`. It checks out each commit in turn in the current worktree, runs that commit's `dev/validate.sh` with the options given after `--`, and restores the original branch:

```bash
./dev/validate-commits.sh origin/dev/native-repl..HEAD -- --native
```

The options after `--` must be supported by every commit validated. Files that validation modifies or creates are reported, because they mean a commit is not up to date, and are discarded before the next commit. Do not edit the worktree while the script runs.

Report the validation actually performed, including failures, skipped tests and unavailable environments. Do not claim that a target has been validated when its tests have not been run.

### Hera documentation

Hera uses roxygen2 to generate its NAMESPACE and manual pages.

The development build scripts automatically regenerate documentation
when package sources, documentation outputs or the roxygen2 version
change. Fresh builds force documentation regeneration.

To regenerate documentation independently:

    ./dev/document.sh --fresh

Do not edit generated NAMESPACE or Rd files manually. Update the
corresponding roxygen comments in the R sources instead.

Include generated documentation changes in the same contribution as
the corresponding R API changes.

Roxygen2 is a development dependency, not a runtime dependency.

### R package dependencies

- Prefer packages from the tidyverse and r-lib ecosystems.
- Packages may be added to hera's `Imports` or `Suggests` when they are available on conda-forge.
- Keep `pixi.toml` in step with `hera/DESCRIPTION`:
  - runtime dependencies (`Imports`) in the `native`, `wasm-build` and `wasm-host` features;
  - test and development dependencies (`Suggests`, tooling) in the `native` feature.
- Run `pixi lock` after changing `pixi.toml` and commit `pixi.lock` with it. Update locked versions deliberately, not as a side effect of unrelated changes.

### R source formatting

R sources in `hera/R/` are formatted using Air, with the
repository-level configuration in `air.toml`.

Development build scripts automatically format R sources
before regenerating documentation.

To format R sources independently:

    ./dev/format.sh

To check formatting without modifying files:

    ./dev/format.sh --check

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

The boundary between `hera` and the C++ kernel should remain explicit.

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
- R package tests for R-side functionality.

C++ tests are registered through CTest in `test/cpp/CMakeLists.txt`.

The `add_r_test()` helper supports native and WebAssembly execution. Prefer extending this mechanism for portable R interoperability tests.

Tests requiring native threading must be excluded from WebAssembly builds.

WebAssembly C++ tests run through Node.js. Passing these tests does not establish browser-level or JupyterLite integration correctness.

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
| `[ci skip-r]` | Skip the R package checks |

Use them to iterate quickly on a platform-specific change, for example `[ci windows] [ci skip-r]` while developing for Windows.

Before a pull request that changes code, build or CI configuration is merged, CI must have run in full and passed on its latest commit. Either the latest commit carries no marker, or a full run of the workflows is started manually.

Pull requests that only change documentation, such as Markdown files, do not need CI: add GitHub's `[skip ci]` to their commit messages.
