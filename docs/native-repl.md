# The road to a native R REPL

This is the story of [#201](https://github.com/jupyter-xeus/xeus-r/pull/201), which brought R's own REPL into xeus-r. It explains why the work was done, how it was organised, what it changed, and what surprised us along the way. For the reference description of the architecture, see [threading.md](threading.md). The detailed plan and its status are in [#229](https://github.com/jupyter-xeus/xeus-r/issues/229).

## Where we started

Before #201, xeus-r ran every cell through hera's `execute()`, built on the [evaluate](https://evaluate.r-lib.org) package. evaluate is excellent at what it was designed for, which is recording the output of code for documents like R Markdown. A kernel, though, is meant to be an interactive R session, and imitating R's REPL from the outside left visible differences:

- warnings were formatted by hera rather than by R, and `options(warn = 1)` was ignored;
- `last.warning`, `traceback()`, `geterrmessage()` and `options(error)` did not behave as in R;
- tracebacks showed evaluate's and hera's own frames;
- only the last visible value of a cell was shown;
- every new R behaviour had to be imitated again.

The goal of #201 was simple to state: **let R's own REPL execute the cells**, so that a notebook behaves like an R console, on every platform, without evaluate.

## How it was organised

#201 was opened on 3 December 2026 as a draft umbrella PR on an integration branch, `dev/native-repl`. Each step was a focused PR into that branch, reviewed and tested on its own: 35 of them in a week. Changes that landed on `main` in the meantime were merged into `dev/native-repl` so the two never drifted apart.

The plan lived in [#229](https://github.com/jupyter-xeus/xeus-r/issues/229). Its steps were numbered I1 to I10, from session dispatch to the removal of IRdisplay, and it recorded the decisions taken along the way. Before the merge, the whole change was reviewed critically twice, and the findings were fixed or turned into issues.

## The journey

### 1. Two threads

R's REPL, `run_Rmainloop()`, never returns: it reads input, evaluates it and prints the result, forever. It also insists on running on the thread that started R. The xeus kernel, meanwhile, needs its own event loop to talk to Jupyter.

The first step was therefore to separate them ([#197](https://github.com/jupyter-xeus/xeus-r/pull/197)). R keeps the main thread, and the kernel runs on its own thread. A `session` object dispatches work between the two in both directions, including reentrant calls: R code running a cell can call back into the kernel, for example to publish output. This step also brought explicit exception boundaries, coordinated shutdown, and a single-threaded version of the session for WebAssembly. [threading.md](threading.md) describes the result.

### 2. A safer bridge between C++ and R

An R error does not throw a C++ exception. It jumps straight back to R's top level and skips every C++ destructor on the way. In a kernel full of RAII objects, that is a recipe for leaks and corrupted state.

[cpp11](https://cpp11.r-lib.org) was introduced as a build-time dependency ([#202](https://github.com/jupyter-xeus/xeus-r/pull/202)) and then integrated step by step:

- [#204](https://github.com/jupyter-xeus/xeus-r/pull/204): cpp11's unwind protection works with the kernel's R execution boundaries, and R conditions survive native routine calls;
- [#205](https://github.com/jupyter-xeus/xeus-r/pull/205): RAII handles for building R calls, tested under forced garbage collection;
- [#206](https://github.com/jupyter-xeus/xeus-r/pull/206) and [#209](https://github.com/jupyter-xeus/xeus-r/pull/209): typed cpp11 objects in the interpreter and the native routines;
- [#207](https://github.com/jupyter-xeus/xeus-r/pull/207): UTF-8 strings are preserved across the boundary.

### 3. Tools to move fast without breaking things

A week of daily stacked PRs only works if checking a change is cheap and reliable:

- `dev/validate.sh` builds and tests both the native and the WebAssembly kernels with one command ([#211](https://github.com/jupyter-xeus/xeus-r/pull/211));
- `dev/validate-commits.sh` validates every commit of a series, for example each PR of a stack ([#226](https://github.com/jupyter-xeus/xeus-r/pull/226));
- hera's documentation is regenerated and its sources formatted with Air during development builds ([#214](https://github.com/jupyter-xeus/xeus-r/pull/214), [#215](https://github.com/jupyter-xeus/xeus-r/pull/215));
- the kernel tests became three to four times faster ([#227](https://github.com/jupyter-xeus/xeus-r/pull/227)). They used to wait for a fixed quiet period after each request. Now they send a message barrier and wait for it, and they still test exactly the same things;
- `AGENTS.md` documents the project's build, conventions and invariants for coding agents ([#212](https://github.com/jupyter-xeus/xeus-r/pull/212)).

### 4. R's REPL drives the cells

With the threads in place, R's REPL could become the driver ([#219](https://github.com/jupyter-xeus/xeus-r/pull/219), [#220](https://github.com/jupyter-xeus/xeus-r/pull/220)). R asks for input through `ReadConsole`, and xeus-r answers it. When R is waiting at its prompt, xeus-r takes the next execution request from the kernel thread and runs the cell. A cell runs like this:

1. The cell is parsed, with source references, so that errors point to `cell-N.R`.
2. The kernel evaluates each top-level expression itself, in the global environment.
3. Each value is handed back to R's REPL as a tiny expression that reads it, so that R prints it, sets `.Last.value` and runs task callbacks, exactly as for code typed at a console. The callbacks receive the expression of the cell, not the tiny one ([#305](https://github.com/jupyter-xeus/xeus-r/issues/305), since 1.1.0).
4. The last visible value is rendered as a rich MIME bundle (HTML, images, and so on) rather than printed ([#221](https://github.com/jupyter-xeus/xeus-r/pull/221)).

Errors were the hardest part ([#222](https://github.com/jupyter-xeus/xeus-r/pull/222), [#225](https://github.com/jupyter-xeus/xeus-r/pull/225), [#228](https://github.com/jupyter-xeus/xeus-r/pull/228)). The principle is that **R owns the semantics and the kernel owns the presentation**. R's default error handler still runs unchanged: it updates `geterrmessage()`, runs `options(error)`, prints deferred warnings and records `.Traceback`. hera only watches conditions through global calling handlers, and turns an uncaught error into a single Jupyter error reply, with the condition class as `ename`.

### 5. The default, everywhere it can be

The native REPL became the default on Linux and macOS ([#230](https://github.com/jupyter-xeus/xeus-r/pull/230)), then on Windows ([#231](https://github.com/jupyter-xeus/xeus-r/pull/231)). Windows has no Unix-style console hooks, so R's console callbacks are installed through its `Rstart` structure, and interrupts are delivered on R's main thread. R also now runs in a UTF-8 locale there ([#233](https://github.com/jupyter-xeus/xeus-r/pull/233)).

During the migration, the previous evaluate-based backend remained available behind an environment switch.

### 6. Holding the protocol to account

A kernel also has to honour the Jupyter protocol precisely, not just run code:

- silent execution requests produce no output, but still get a reply ([#234](https://github.com/jupyter-xeus/xeus-r/pull/234));
- replies, status messages, execution counts and history agree with each other and with their request ([#236](https://github.com/jupyter-xeus/xeus-r/pull/236), [#237](https://github.com/jupyter-xeus/xeus-r/pull/237));
- every execute request gets exactly one reply and one busy/idle pair, even after errors and interrupts, and the test helpers check it for every test ([#238](https://github.com/jupyter-xeus/xeus-r/pull/238)).

### 7. Comparing the two backends

Next, 91 cells were run on both backends and every difference was classified: intentional R semantics, a legacy artefact, a regression, or a follow-up ([audit](https://github.com/jupyter-xeus/xeus-r/issues/229#issuecomment-7561384324)). Most differences were the native REPL simply behaving like R. A few were regressions, and they were fixed:

- uncaught rlang and cli errors were shown twice ([#245](https://github.com/jupyter-xeus/xeus-r/pull/245));
- parse errors lost R's message and location ([#246](https://github.com/jupyter-xeus/xeus-r/pull/246));
- plots drawn before an error in the same cell were lost ([#255](https://github.com/jupyter-xeus/xeus-r/pull/255));
- printing a two-row data frame sent about thirty stream messages, one per console write ([#258](https://github.com/jupyter-xeus/xeus-r/pull/258)).

### 8. Fencing off the legacy backend

Native execution then stopped depending on anything shared with the old path ([#249](https://github.com/jupyter-xeus/xeus-r/pull/249)). The old path was isolated as a clearly transitional backend: hera's `legacy_execute()` in `hera/R/legacy.R` and `src/xr_legacy.cpp` ([#253](https://github.com/jupyter-xeus/xeus-r/pull/253)). The native REPL no longer loads evaluate, and a test checks that it does not.

WebAssembly now uses the native R REPL through a stepping driver. It executes one console line at a time on the kernel thread.

### 9. Final reviews

Two final reviews of the whole change tried to break it from the outside, much as a user would.

The first found that `rm(list = ls(all.names = TRUE))` broke every later cell, because the REPL kept its state in the global environment. It also found that removing the kernel's task callback did the same. Both were fixed in [#270](https://github.com/jupyter-xeus/xeus-r/pull/270): the state now lives in hera's namespace, and the callback is restored if it goes missing.

The second review found two less likely ways to break the kernel, both now tracked as issues: unloading hera itself ([#271](https://github.com/jupyter-xeus/xeus-r/issues/271)), and removing hera's global calling handlers ([#272](https://github.com/jupyter-xeus/xeus-r/issues/272)).

## Things that surprised us

- **R errors skip C++ destructors.** `R_ToplevelExec` gives a recovery point but does not unwind the C++ stack. Every boundary between the kernel and R needed an explicit decision about how errors cross it.
- **Two wrongs made a right.** The legacy error reply swapped `ename` and `evalue` twice, so the output looked correct until a new code path swapped them only once (#228).
- **Windows imports data differently.** Data exported by `R.dll`, such as `R_GlobalContext`, needs `__declspec(dllimport)`. Without it the code compiles and then fails to link.
- **The CI runner had its own R.** The Windows C++ tests were quietly loading the runner's preinstalled R instead of the one in the conda environment, and tests that only used base R passed by luck (#224).
- **xeus counts executions differently from IPython.** xeus increments the execution count for every non-silent request, including `store_history=False`. xeus-r follows xeus.
- **Users clear their workspace.** Anything a kernel keeps in the global environment will eventually be deleted by `rm(list = ls())`, so kernel state belongs in a namespace (#270).
- **Fast tests change how you work.** Making the kernel tests three to four times faster made validating every commit of a stack practical.

## What comes next

- **Browser validation of the WebAssembly REPL** in JupyterLite ([#248](https://github.com/jupyter-xeus/xeus-r/issues/248)).
- **Rich display of every visible value** in a cell, not only the last ([#239](https://github.com/jupyter-xeus/xeus-r/issues/239), since 1.1.0), and cleaner tracebacks ([#242](https://github.com/jupyter-xeus/xeus-r/issues/242)).
- **Protocol features** deferred until after the merge: `user_expressions` ([#40](https://github.com/jupyter-xeus/xeus-r/issues/40), supported since 1.0.0) and `allow_stdin` ([#41](https://github.com/jupyter-xeus/xeus-r/issues/41)), as well as interrupting while waiting for input ([#217](https://github.com/jupyter-xeus/xeus-r/issues/217)).
- **Longer-term design**: graphics capture ([#216](https://github.com/jupyter-xeus/xeus-r/issues/216)), and hera as a package that is useful on its own ([#218](https://github.com/jupyter-xeus/xeus-r/issues/218)).
- **Older issues**, many of which predate the native REPL, are to be reviewed again now that the kernel behaves differently.
