# Native thread context for JSC

SrvrOS uses a dedicated same-image thread suspension interface for the pinned
no-JIT JSC port. The existing public signal admission and the separately
qualified [experimental INFO path](signal-public-v1.md) retain their current
behavior.

## Controller and snapshot

The controller calls `srv_thread_suspend_enable()` before worker creation.
This opts the image into capture at native futex wait entry. The controller
requests another native thread ID and receives a positive ticket. One
authenticated native controller can hold multiple peers. An overlapping
controller is refused, preventing a reciprocal suspension.

The snapshot call returns `-EAGAIN` while pending and `-ESRCH` after confirmed
target retirement. A successful call returns a read-only by-value record with
the actual RIP, RSP, GPRs, flags, FS base and the x87/SSE FXSAVE area. The
record is 720 bytes and is never used to restore a thread. The runtime uses
the original suspended trap and the existing scheduler FPU restore path. The
collector must account for the SysV x86-64 red zone below the original RSP.
This interface does not report AVX or expose a POSIX signal mask.

A valid resume releases only a captured ticket. Cancel releases a captured
ticket or removes a pending request so it cannot park later. A failed copy
leaves an existing hold retryable. If the snapshot call itself acquired a new
passive hold before the failed copy, it releases that hold and retains the
pending ticket. Controller death with live tickets terminates the image.
Whole-process cancellation and image teardown release outstanding holds.

## Capture boundaries

Running targets stop at the ordinary kernel-to-userspace return boundary after
interrupt handling or syscall completion. An enrolled passive futex waiter
instead uses its authenticated entry snapshot. A held waiter remains a normal
member of its wait queue. A wake or deadline can mark the waiter ready without
letting the retained kernel continuation run until release. Capture excludes
active shared I/O ownership. Other blocked syscalls are outside this slice.

The controller owns the bounded acknowledgement deadline. It must treat an
unexpected result or a timed-out live peer as a fatal collection failure after
cancelling the ticket. Only independently confirmed thread retirement allows
the collector to omit a target. The restricted installed-account and signal
test profiles do not admit the new control operations.

Normal-runtime acceptance requires the pinned no-JIT `print(42)` to exit
successfully and a linked JSC test to retain roots in interrupted registers and
on the original stack. It also requires a futex-blocked target, preserved TLS
and supported FP state, resume ordering, and exit and ticket-lifetime controls.
