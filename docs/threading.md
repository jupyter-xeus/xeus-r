# Threading architecture

## Overview

xeus-r separates the R runtime from the xeus kernel event loop.

The R runtime executes on the main thread, while the xeus kernel runs on a dedicated worker thread. This preserves R's thread-affinity requirements while allowing the kernel to manage Jupyter communication independently.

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
- `defer_kernel()` schedules deferred work on the kernel thread.

Synchronous dispatch supports reentrancy. While waiting for a result, a thread can process incoming tasks. This allows R evaluation to call back into the kernel without deadlocking the original kernel request.

Tasks execute outside the session mutex.

## R and C++ exception boundaries

R errors use non-local jumps rather than C++ exceptions. These two error-handling mechanisms require explicit boundaries.

`safe_execute()` provides a boundary for C++ code invoking the R API. It contains R non-local jumps using `R_ToplevelExec()` and propagates C++ exceptions back to the caller.

When a C++ exception interrupts an R API operation, the boundary also ensures restoration of the R protection stack before propagating the original exception.

`safe_call()` and `safe_native_call` provide the reverse boundary, converting C++ exceptions into R errors without allowing C++ exceptions to escape through R native routines.

These boundaries do not provide general RAII guarantees for C++ objects whose lifetimes are interrupted by R non-local jumps.

## Comm lifecycle

R comm objects may be garbage-collected on the R thread, whereas their underlying xeus resources belong to the kernel thread.

Native comm destruction is therefore deferred to the kernel thread. Deferred tasks are drained at appropriate session and kernel event-loop boundaries.

This separation ensures that garbage collection does not directly destroy kernel-owned resources from the R thread.

### Comm target unregistration

xeus comms retain references to their associated targets. Removing a target while comms referencing it remain alive can invalidate those references.

As a temporary workaround, xeus-r implements logical target unregistration while retaining the underlying native target.

Unregistered targets reject incoming comm openings. Re-registering a target restores its availability.

This workaround should remain until the underlying target lifetime issue is addressed in xeus.

## Shutdown

The normal shutdown sequence preserves resource ownership:

1. Stop the kernel event loop.
2. Shut down the R runtime on the R thread.
3. Drain deferred kernel tasks.
4. Destroy the xeus kernel.
5. Stop the R session event loop.
6. Join the kernel worker thread.

In particular, the kernel must remain alive while R shutdown can still trigger comm finalization.

## Testing

The threading architecture is covered at three levels:

- C++ session tests exercise dispatch, synchronization, reentrancy and exception propagation.
- Embedded R tests exercise R evaluation, exception boundaries and protection-stack restoration.
- Python integration tests exercise the Jupyter protocol and comm lifecycle, including garbage collection, frontend- and R-initiated closure, and target unregistration and re-registration.

## Scope and limitations

This architecture does not introduce a new interrupt-handling mechanism.

The xeus comm target lifetime workaround is intentionally local to xeus-r.

Exceptional startup and shutdown paths do not necessarily provide the same cleanup guarantees as normal shutdown.
