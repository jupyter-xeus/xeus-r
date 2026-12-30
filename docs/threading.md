# Threading architecture

## Overview

xeus-r separates the R runtime from the xeus kernel event loop.

In native builds, the R runtime executes on the main thread, while the xeus kernel runs on a dedicated worker thread. This preserves R's thread-affinity requirements while allowing the kernel to manage Jupyter communication independently.

In WebAssembly builds, R and xeus execute on the same thread, using the same session abstraction.

## Thread ownership

The R thread owns:

- R runtime initialization and shutdown.
- R evaluation and R API calls.
- R objects and garbage collection.
- Execution of R callbacks.

The kernel thread owns:

- The xeus kernel and its event loop.
- Jupyter protocol communication.
- Native comm operations and object destruction.

Operations requiring access to resources owned by another thread must be dispatched through the session.

## Bidirectional dispatch

The `session` class coordinates communication between the two threads.

- `invoke()` dispatches work to the R thread and waits for its result.
- `invoke_kernel()` dispatches work to the kernel thread and waits for its result.
- `post()` supports asynchronous dispatch to the R thread.
- `post_kernel()` supports asynchronous reverse dispatch to the kernel thread.
- `defer_kernel()` schedules work for a deferred cleanup boundary on the kernel thread.
- `drain_kernel()` executes pending deferred kernel tasks.

Synchronous dispatch supports reverse calls from R to the kernel during an active kernel-to-R invocation.

While waiting for R evaluation to complete, the kernel thread processes queued reverse tasks. This allows R evaluation to call back into the kernel without deadlocking the original kernel request.

Nested kernel-to-R invocations during reverse dispatch are not supported and are explicitly rejected.

Tasks execute outside the session mutex.

## R and C++ exception boundaries

R errors use non-local jumps rather than C++ exceptions. These two error-handling mechanisms require explicit boundaries.

`safe_execute()` provides a boundary for C++ code invoking the R API. It contains R non-local jumps using `R_ToplevelExec()` and propagates C++ exceptions back to the caller.

When a C++ exception interrupts an R API operation, the boundary also ensures restoration of the R protection stack before propagating the original exception.

`safe_call()` and `safe_native_call` provide the reverse boundary, converting C++ exceptions into R errors without allowing C++ exceptions to escape through R native routines.

Registered native R routines use these exception trampolines.

These boundaries do not provide general RAII guarantees for C++ objects whose lifetimes are interrupted by R non-local jumps.

## Execute request boundaries

xeus publishes the `busy` status of a request when it starts handling it, and its `idle` status when the interpreter sends the reply. A request therefore ends with its reply.

Every execute request gets exactly one `execute_reply`, and so exactly one `busy`/`idle` pair, in both execution paths:

- Unless the request is silent, xeus publishes `execute_input` first. Output produced by R while the request runs, such as streams and display data, follows, then the execution result or the error of the request, then the reply.
- `execute_request_impl()` sends the reply after publishing the result or error. If anything throws before the reply is sent, for example an R evaluation aborted outside a handled condition, invalid JSON in a rendered MIME bundle, or another internal error, it publishes an `REvaluationError`, unless the request is silent, and sends it as the error reply.
- An exception must not escape `execute_request_impl()`: xeus only logs it, so the request would get no reply and the kernel would stay busy.
- Interrupted requests, and errors raised while rendering a result or in an error handler, end with an error reply in the same way.

## Stream output

R's console writes arrive on the R thread in small pieces: `print(1)` writes `[1]`, ` 1` and a newline separately. `interpreter::write_console()` merges consecutive writes to one stream into a single `stream` message:

- A write is appended to the last batch posted to the kernel thread if it is for the same stream, no other task has been queued with `post_kernel()` since, the request it was posted for is still running (`session::kernel_task_is_last()`), and the kernel thread has not taken the batch yet. Otherwise it starts a new batch. Output therefore stays in order with display data, comm messages and input requests.
- The kernel thread publishes a batch once it is about 10 ms old, or as soon as another task is queued behind it, the request ends, or R starts a new batch because this one reached 64 KiB. It waits on the session's condition variable (`session::wait_while_kernel_task_is_last()`), so a synchronous call back into the kernel queued behind a batch is not delayed. Output is delayed by about 10 ms at most, and an endless printing loop produces about a hundred messages a second rather than one per write (#133).
- Batches of silent requests are discarded without waiting.
- When R and the kernel share a thread (WebAssembly), each write is published at once.

## The output of the process

On native builds, the process's stdout and stderr are pipes, which the kernel reads to show what commands and compiled code write (`src/xr_process_output.cpp`). A third thread reads them while R is busy. The R thread reads them too, before it queues a task for the kernel thread and before a kernel invocation ends, so that what was written before is published before. A mutex lets one of them read and publish at a time.

This thread never calls R, nor the kernel: it queues the output with `session::try_post_kernel()`, which refuses it when no kernel invocation is active. The output then goes to the terminal.

The kernel's threads must not write to the file descriptors 1 and 2, whose text would show in the notebook. `std::cout`, `std::cerr` and `std::clog` go to the terminal from every thread but R's.

## Comm lifecycle

R comm objects may be garbage-collected on the R thread, whereas their underlying xeus resources belong to the kernel thread.

Native comm destruction is therefore deferred to the kernel thread.

Deferred tasks are drained after message dispatch, when xeus is no longer processing the corresponding request or callback, and during normal kernel shutdown.

This separation ensures that garbage collection does not directly destroy kernel-owned resources from the R thread. It also prevents premature destruction of native comms during active callbacks.

Native comm and message external pointers are registered for finalization both during garbage collection and at R shutdown.

### Comm target lifetime

xeus comms retain references to their associated targets. Removing a target while comms referencing it remain alive can invalidate those references.

As a temporary workaround, xeus-r implements logical target unregistration while retaining the underlying native target.

Unregistered targets reject incoming comm openings. Re-registering a target restores its availability.

Native target dispatchers remain stable across registrations. The current R callback is resolved dynamically through the R callback registry.

This allows callbacks to be replaced, including from within an active callback, without destroying the currently executing native dispatcher.

This workaround should remain until the underlying target lifetime issue is addressed in xeus.

### Native comm initialization

xeus-r also works around an uninitialized member in the xeus `xcomm` constructor by explicitly using its move constructor when creating outgoing comms or rejecting incoming comms.

This workaround can be removed once the corresponding upstream fix is available in the supported xeus dependency.

See [xeus PR #469](https://github.com/jupyter-xeus/xeus/pull/469).

## Shutdown

On Linux, macOS and Windows, R's own
mainloop owns the R thread until R exits:

1. Stop the kernel event loop.
2. Drain deferred kernel tasks.
3. Destroy the xeus kernel.
4. Stop the R session event loop.
5. On the R thread, the native console reader sees that the session
   has stopped, releases the native REPL state, joins the kernel
   worker thread and returns end of input to R's mainloop.
6. R then exits through its usual cleanup, after the kernel has been
   destroyed.

## WebAssembly

WebAssembly builds use the same session abstraction without creating a dedicated kernel thread.

The R and kernel thread identities coincide, so dispatch operations execute directly rather than through cross-thread queues.

Deferred destruction remains necessary even in this single-threaded configuration, because native comms must not be destroyed while xeus is still using them.

The Emscripten server binding therefore introduces a post-dispatch cleanup boundary around `js_notify_listener()`.

R shutdown is performed during the shutdown request, with deferred kernel tasks drained at the subsequent post-dispatch boundary.

## Testing

The threading architecture is covered at three levels:

- C++ session tests exercise dispatch, synchronization, reverse dispatch, thread ownership, deferred tasks and exception propagation.
- Embedded R tests exercise R evaluation, exception boundaries, protection-stack restoration and exit finalization.
- Python integration tests check that every execute request gets exactly one reply and one `busy`/`idle` pair, and that nothing for it arrives after its reply (`assert_request_completed()`).
- Python integration tests exercise the Jupyter protocol and comm lifecycle, including garbage collection, repeated comm creation and destruction, frontend- and R-initiated closure, callback replacement, target unregistration and re-registration, native exception recovery and shutdown with live comms.

## Scope and limitations

This architecture does not introduce a new interrupt-handling mechanism.

The xeus comm lifetime and initialization workarounds are intentionally local to xeus-r.

Exceptional startup, dispatch and shutdown paths do not necessarily provide the same cleanup guarantees as normal execution.

In particular, exceptions escaping request implementations may not result in a complete Jupyter protocol reply. Request-level exception recovery and asynchronous task failure handling require further work.

Comprehensive WebAssembly runtime validation remains future work.

### Interoperability with cpp11

The execution boundaries support `cpp11::unwind_exception`.

- `safe_execute()` resumes the pending R unwind within
  the `R_ToplevelExec()` boundary, converting an aborted
  evaluation into `evaluation_error`.
- `safe_call()` and `safe_native_call` resume the original
  R unwind, preserving the original R condition.
- Continuation tokens are consumed on the R session thread
  rather than propagated across the session dispatch boundary.

Unwind continuation takes place outside C++ catch blocks.

`safe_execute()` provides a recovery boundary, not a
substitute for unwind protection around individual R API
calls. Unprotected R API calls may still bypass C++
destructors through non-local jumps.
