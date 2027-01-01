# Portable C application profile

SrvrOS provides source compatibility for a selected POSIX-style C application
profile. It does not claim POSIX certification, Linux binary compatibility or
complete Unix semantics. Build programs against the matched SrvrOS libc and
kernel; installed headers and symbol availability alone are not a support test.
The [implementation audit](posix-compatibility.md) records fixes, evidence and
remaining work. The desktop overhaul is a separate milestone.

Status: the selected portable-application milestone is **implemented and
host/VM validated** at runtime source `7e2cf54` on 2026-10-24 (local date), in
[PR134](https://github.com/PaulMDemers/SrvrOS/pull/134), now merged. The later
bounded native regression is recorded below with its own source and payload;
VM evidence alone does not promote installed/recovery payloads.

## Intended applications

The current target is statically linked CLI tools and bounded event-driven C
applications using regular files, directories, pipes, PTYs, worker threads,
`poll`/`select`, native process creation and the supported IPv4/local-socket
adapters. Lua 5.4.8 is the pinned portable consumer: its unmodified upstream
strings, UTF-8, bitwise and files tests run with the documented portable/soft
switches. Additional subprocess tests check pipe EOF and exit status. The SrvrOS
libuv adapter exercises timers, workers, files, network connections and process
shutdown; it is not the full upstream libuv implementation or test suite.

## Contracts and bounds

| Area | Implemented profile | Boundary to account for |
| --- | --- | --- |
| Error state and workers | Thread-local errno/TLS, mutexes, realtime/monotonic condition variables, read/write locks, thread keys/destructors | Bounded worker/key slots; checked supplied-stack bounds and semaphore counts; remaining restrictions below; no real-time scheduling or pthread cancellation API |
| Regular files | Shared contents across opens, separate open-description offsets, dup-shared offsets/status, positioned and vectored I/O, append/exclusive create, truncate, open-unlinked lifetime, record locks | exFAT metadata is root-only; filesystem size/allocation limits still apply |
| Descriptor lifecycle | Unified standard/native FD table, atomic pipe2/dup3/F_DUPFD_CLOEXEC, ordered spawn open/close/dup/chdir actions | 256 native descriptors, [512 read and 512 write descriptions system-wide](node-terminal.md#allocation); socket/eventfd pseudo-descriptors have separate namespaces and restrictions |
| Streams | Buffered file/pipe I/O, fdopen, global flush and concurrent retirement, descriptor printf, C-locale binary64 formatting | No complete locale/wide-character/extended-precision formatting; NULL-pathname freopen mode changes are rejected with EINVAL and close the stream |
| Namespace | Kernel process CWD, openat/fchdir, directory streams, file replacement and timestamps | [Links on ext volumes](#filesystem-links) only, directory moves with open descendants remain restricted |
| Processes | POSIX spawn/exec with [interpreter lines](#script-execution) and argument/environment budgets, single-thread CLI fork, detached spawn, wait selectors and exit/signal/stop/continue status, popen/system | Fork refuses live or unreaped worker slots and unsupported pseudo-FD cases; [job control](node-terminal.md) has bounded process and descriptor tables |
| [Dynamic linking](dynamic-linking.md) | SDK startup dependencies, dlopen/dlsym/dlclose, dlerror, dladdr, dl_iterate_phdr, C++ unwinding, dynamic TLS and per-library cleanup | Trusted SrvrOS x86-64 objects, eager binding, general/local dynamic TLS for libraries, no external ELF interpreter |
| [Private memory](#private-memory) | Demand-zero anonymous mmap and sbrk, guarded pthread stacks, MADV_DONTNEED | 4 KiB pages, no swap or physical reservation guarantee |
| File mappings | Private snapshots and shared regular files with fork inheritance, protection changes, partial unmap and synchronous writeback | Shared views require readable files and an existing range. Eligible exFAT views fault on demand. Anonymous shared mappings remain unsupported |
| Signals and time | Thread/process pending masks, supported dispositions at libc checkpoints, interrupted sleeps, absolute deadlines, CPU accounting | No general asynchronous signal frames, altstack or siginfo; stop/continue and unsupported flags fail explicitly |
| [SrvrOS events](#persistent-events-and-file-completions) | Persistent level-triggered readiness, child exits, ordered async file completions | 256 native descriptors per process, 64 events per batch, 16 requests per file queue |
| Readiness | Native poll and select masks, invalid-FD/error handling, interruption and checked timeouts | At most 64 poll interests; select FD_SETSIZE=1024; separate native GUI wait accepts up to eight nonblocking pipe/PTY interests; GUI is not a POSIX descriptor |
| Sockets | Selected [two-link IPv4 and DNS](node-mroute.md), [IPv6](node-interfaces.md) and [UDP source filtering](node-multicast.md), and local stream/socketpair operations | One primary IPv6 address and default router per link. [Delegated LANs](node-subnets.md) support up to eight /64s. [DHCPv4](node-routing-control.md), [DHCPv6 and live routes](node-sparse-routing.md) support distinct subnets. [Delegation and PIM bootstrap](node-discovery.md) use two Ethernet links. Pseudo-socket inheritance and duplicate operations remain restricted |
| Limits | sysconf/pathconf report selected actual bounds; file-size limits are enforced | Unsupported finite resource/scheduler policies fail; not a multi-user permission model |

Public compile-time bounds include PATH_MAX=1024 (resolved absolute path,
including NUL), NAME_MAX=255, PIPE_BUF=4096, IOV_MAX=16 and an aggregate 32 KiB
exec string budget. Argument and environment vectors each have 128-entry caps.
Native socketpair flags are published atomically with both endpoints. Reopening
a stream preserves its descriptor number on success, flushes before truncation,
and closes the original on failure. It may need one spare descriptor during
replacement.

Large vectored transfers may return a 256 KiB prefix; callers must handle short
I/O. These are implementation limits, not claims that every optional POSIX
facility is supported.

The SDK copies the path for `posix_spawn_file_actions_addchdir()`.
The kernel changes the child's working directory at that point in the
action list, so later relative open actions use it. Executable lookup
still takes place in the parent context before these actions. This
extension applies to POSIX descriptor inheritance only.

### Directory streams

Directory positions are opaque cookies shared by duplicated descriptors.
Removing a file in another directory no longer shifts the next entry of
an open stream. New or removed entries in the directory being read can
still affect enumeration.

An open directory descriptor alone does not block removal of an empty
directory. A removed directory reports its original identity with zero
links to `fstat`. Its stream returns EOF. Relative lookup through the old
descriptor and `fchdir` fail with `ENOENT`, even if the path is reused.
Current working directories and active filesystem streams still prevent
removal. See [npm cleanup](node-port.md#npm-exec-npx-and-global-packages-m26).

### Script execution

The kernel accepts ELF images and executable scripts in monitor launches,
`execve`, POSIX spawn and the shell. An interpreter line starts with
`#!` at byte zero and names an absolute path. Spaces and tabs may follow
the marker. The remaining text after the interpreter becomes one optional
argument. The kernel passes the invoked script path (including a symlink
name), then the original arguments after `argv[0]`. Each step checks
execute permission. Expansion counts against both exec limits above.

The first line must fit in 255 bytes before LF. CRLF and short files
without a newline work. Embedded NUL, missing or relative interpreter
names and truncated lines return `ENOEXEC`. More than four script layers
return `ELOOP`. A failed exec replacement leaves the old process intact.

On the standard filesystem view, `/bin/sh` and `/usr/bin/env` are the
programs in `/fat/bin`. Include both executables on custom media.
`env` uses PATH and replaces itself with the selected program. A leading
`-S` splits a string using spaces, tabs, quotes and backslash escapes.
GNU env variable expansion and its full escape syntax are outside this
subset. See the [QEMU checks](node-port.md#shebangs-and-npm-lifecycle-scripts-m25).

### Filesystem links

Use a writable ext2, ext3 or ext4 volume and root credentials for link
creation. The SDK exposes `link`, `linkat`, `symlink`, `symlinkat`,
`readlink`, `readlinkat`, `lstat`, `fstatat` and `realpath`. Hard links
share inode identity, link count, open contents and locks within a mount.
Directories cannot be hard-linked. `linkat` accepts `AT_SYMLINK_FOLLOW`.
Otherwise the new entry names the symlink itself. Inode numbers are local
to a mount session. The separate streaming append interface still requires
one link. Initramfs skips archive links and exFAT has no link support.

Relative targets start at the containing directory. Absolute targets
restart within the volume. Both `/vol/file` and `/file` refer to the
volume's top-level file on a mount at `/vol`. Cross-volume symlinks are
outside this profile. Expansion stops at 40 links with `ELOOP`. The
kernel enforces `O_NOFOLLOW` before creation or truncation. Exclusive
creation returns `EEXIST` even for a dangling final link. See the
[workspace test](node-port.md#filesystem-links-and-npm-workspaces-m24).

On writable ext2, ext3 and ext4 volumes, `utimensat` with
`AT_SYMLINK_NOFOLLOW` updates the final link’s timestamps even when its
target is missing. `SRV_PATH_LUTIME` resolves parent directories and
preserves the final entry. It retains the root-only timestamp policy.
The ext driver stores whole seconds and rejects timestamps outside its
supported range. Link mode, ownership and target bytes are preserved.
The [Node platform audit](node-platform.md) covers the corresponding
`fs.lutimes` and `fs.lutimesSync` paths.

## Private memory

The [process VM](../kernel/src/process.c) tracks virtual reservations
separately from resident frames. `MAP_PRIVATE | MAP_ANONYMOUS` and upward
`sbrk` reserve addresses. A [first access](../kernel/src/process_demand.inc)
allocates a zeroed 4 KiB frame after checking the requested permissions.
System calls can use untouched ordinary anonymous buffers. Invalid addresses
and guard pages fail validation. File-cache buffers retain their separate
I/O and writeback rules. Single-threaded `fork` copies resident private
frames and inherits the permissions of cold ranges.

`mprotect` changes access to both present and future pages. `PROT_NONE`
preserves bytes. `MAP_FIXED` anonymous `PROT_NONE` replacement decommits
the range. `madvise(MADV_DONTNEED)` releases private anonymous or break
pages while retaining permissions. Its start must be page aligned and
the end rounds up. Unsupported ranges return `EINVAL`. Shrinking the
break releases complete trailing pages. The [SDK heap](../userspace/lib/src/posix_alloc.c)
discards whole interior pages of freed blocks of at least 256 KiB,
uses the same operation for sparse `calloc` and can resize in place
when a free neighbour fits. Free blocks stay available for reuse.

The mmap window spans `0x10000000` to `0x70000000` exclusive. The process
has 2,048 region slots. Frame tracking starts at 65,536 entries shared
with executable, stack, TLS and heap pages and grows in chunks of 1,024. The kernel charges RSS and high-water usage
when installing tracked frames. Reservation success does not guarantee
that every future access can be backed. A failed user fault results in
`SIGSEGV`. File-cache aliases and kernel bookkeeping are outside this RSS.

The [pthread implementation](../userspace/lib/src/posix_pthread.c) reserves
one additional inaccessible page below SDK-owned stacks by default.
`pthread_attr_setguardsize` accepts zero to opt out. Positive requests are
rounded up to pages when creating the worker. `pthread_getattr_np` reports
usable stack bounds and the effective guard separately. Caller-owned stacks
retain their exact range and have no automatic guard. The initial process
stack retains its kernel-provided 2 MiB mapping and lower guard page.

## Deliberate exclusions

`PTHREAD_THREADS_MAX` and `sysconf(_SC_THREAD_THREADS_MAX)` count the
initial thread and 32 auxiliary slots. Runtime-created workers and
unreaped threads consume those slots. Available stack memory and global
scheduler resources can limit creation earlier.

The [October 25 synchronization audit](synchronization-audit-2026-10-25.md)
found six defects now corrected on the PR175 branch. Caller-supplied pthread
stacks retain their declared region, require a 16-byte-aligned base and at least
`PTHREAD_STACK_MIN` bytes, and are checked for address overflow before any write.
Only library-owned allocations are rounded upward, with checked size arithmetic.
The caller remains responsible for writable storage and its lifetime through
thread completion. `pthread_getattr_np(self)` reads worker metadata installed
before the callback, preserving exact supplied bounds or the actual rounded
owned allocation and current detach state. Initial-process inspection recognizes
the kernel's two fixed 2 MiB stack layouts by frame containment; unregistered
stacks outside those layouts return `ESRCH`. This adds no public layout change.
Workers publish their tid into a reserved record before entering callbacks, so
early self-detach succeeds and survives parent completion. A creator reservation
prevents premature cleanup; exclusive join/reap claims and a short table lock
serialize record ownership. Self-join returns `EDEADLK`. Failed/interrupted reaps
retain ownership for retry. Detached cleanup remains lazy, triggered by later
create/join/detach calls; there is no background collector. Mixing raw kernel
thread joins/detaches with libc-owned pthreads is outside this lifecycle contract.

The nonportable name APIs retain process-local libc names for the initial thread
and libc-created workers, with independent default `srvros-thread` values. Names
may be empty or contain at most 15 bytes plus NUL. Oversized input and a getter
buffer smaller than the stored name plus NUL return `ERANGE`, leaving the name
or output unchanged; null pointers return `EINVAL`. Unknown/reaped workers
return `ESRCH`; exited but unreaped records remain nameable. Error codes are
returned directly without changing `errno`. Protected copies prevent torn reads
under concurrent renaming. These calls do not rename kernel scheduler tasks or
add names to desktop/process diagnostics; raw syscall workers are unsupported.

Initial-thread `pthread_exit` now retires that user thread while joinable and
detached workers continue, including workers created by survivors. The kernel
retains the initial teardown continuation and shared process resources until no
workers remain active; completed, unreaped records do not prolong the process.
Libc then runs `exit(0)`, including `atexit` handlers, regardless of thread return
values. Explicit `exit`, `_exit` and fatal process signals still terminate the
whole process with their original status. TLS destructors run on thread exit;
shared files and mappings remain usable by surviving workers. Targeted signals
to the retired initial thread are not delivered, and it does not participate in
process-signal eligibility. The initial thread is joinable by default. Workers
can join it before or after retirement and retrieve its pointer return value,
or pass a null output pointer. Initial-thread detach (including self-detach)
uses the same lazy libc reaper policy as workers. Exclusive claims prevent a
second join/detach from collecting a record while a join is in progress;
interrupted kernel waits are retried without exposing `EINTR` to the caller.

Joining or reaping the initial thread invalidates its public handle but retains
the kernel continuation, stack and TLS for final process cleanup. Its separate
static libc record consumes no worker slot and is never freed/unmapped as an
allocated worker stack. Names return `ESRCH` after collection, as do kernel
signal lookups. Self-inspection reports initial-thread detach state; inspecting
the initial stack from a different thread remains unsupported (`ESRCH`).

This changes the `SYS_THREAD_EXIT` contract: workers never return; the initial
thread waits for worker retirement and returns zero solely to libc's immediate
`exit(0)` cleanup path. Use a matched kernel and libc rebuild. There is no new
public pthread layout change, and `pthread_exit` never returns to application
code. Raw syscall callers must perform the process-cleanup handoff themselves.

Condition variables retain `CLOCK_REALTIME` (including static/default init) or
`CLOCK_MONOTONIC`. Timed waits recheck their absolute deadline after early tick
wakes and signal interruption, and reacquire the mutex before returning. The
condition structure changed from 4 to 8 bytes: rebuild all consumers and use
matched library/header/application images. No compatibility with old objects
embedding `pthread_cond_t` is claimed. Absolute seconds are signed: negative
values with valid nanoseconds are accepted and compared with the selected clock.
Expired values return `ETIMEDOUT` through the ordinary mutex release/reacquisition
path. Nanoseconds outside `[0, 1000000000)` still return `EINVAL` before unlocking.
This validation correction adds no layout or syscall change. Host tests include
negative future values with modeled clocks; guest tests cover expired negative
values with the actual realtime/monotonic clocks.

#### Process priorities and CPU accounting

`getpriority` and `setpriority` support `PRIO_PROCESS`. PID zero selects
the calling process. Missing or inaccessible PIDs return `ESRCH`. Unprivileged
callers can access themselves and same-UID peers in the same nonzero lifetime
scope. Only UID zero can decrease the nice value (`EACCES` otherwise).
The SDK clamps to −20 through +19. Clear errno before reading a priority
because −1 is a valid result. Group and user selectors return `EOPNOTSUPP`.
Children inherit the current value at creation and retain it across exec.
All threads share the process setting.

Round-robin dispatch preserves queue order. Over 20 full slices a runnable
thread gets 40 minus its nice value in 10 ms ticks. The scheduler carries
fractional ticks across slices, with each slice lasting one to three ticks.
Blocking, yielding and kernel preemption guards can change observed CPU shares.
This is a scheduling preference without real-time guarantees.

`srv_cpu_stats(0, &stats)` reports the one online scheduler CPU, its CPUID
brand, nominal MHz and cumulative microseconds. A missing frequency leaf
falls back to a GHz rating in the brand string, then zero when unknown.
User time at positive nice values goes into a separate counter. System and
idle time complete the four categories. Interrupt time remains attributed
to the interrupted context. `getloadavg` returns up to three averages of
non-idle running and ready threads. Every five seconds the kernel updates
fixed-point exponential averages with 1, 5 and 15 minute time constants.
Blocked tasks are excluded. See [guest measurements](node-scheduling.md).

`clock_getres` accepts an optional output pointer for realtime, monotonic and
process/thread CPU clocks. Null output still validates the clock and required
source: unknown clocks return `EINVAL`, unavailable realtime returns `EIO`, and
CPU usage errors propagate. Non-null output retains the existing 1 us reference
or 10 ms tick-fallback resolution. This correction changes no layout or syscall.

`times()` returns elapsed time in 100 Hz ticks using the reference clock when
available, otherwise the kernel tick counter directly. Its four CPU accounting
fields retain the same 100 Hz units. Errors from self/children usage queries
propagate before output is written; successful calls preserve errno. Null output
remains an SrvrOS extension. Host regressions cover both sources and large
counters; the guest group compares elapsed values against monotonic clock
brackets and checks CPU totals. The default VM exercises the reference path;
the missing-reference configuration is host-modeled, not VM/native accepted.
No layout or syscall change is introduced.

Relative `nanosleep`/`clock_nanosleep` capture the unslept interval before
post-wait handlers execute. A signal dispatched before any suspension preserves
the entire request. The captured value stays local until return, preserving
aliased request/output and nested-handler sleeps. Tick fallback splits elapsed
ticks into seconds and a bounded fraction before scaling, including extreme
representable intervals. `clock_nanosleep` keeps direct error returns and errno;
absolute calls leave remainder storage unchanged. Successful and non-interrupted
error paths retain their output behavior. These corrections add no layout or
syscall change. Reference/fallback and extreme boundaries are host-tested;
ordinary VM tests cover fast, long and nested-sleep handlers.

The Linux compatibility entry point for `SYS_futex` takes an absolute
deadline for `FUTEX_WAIT_BITSET`. The default clock is monotonic.
`FUTEX_CLOCK_REALTIME` selects wall time. A tick timeout rechecks the
selected clock before returning `ETIMEDOUT`. The guest `threadstress futex`
case covers both clock modes with an all-ones mask. The compatibility
layer has no selective bitset wake support.

Kernel futex entries now remain bound to their process/address while any wait
syscall owns them, including before parking and after wake. Worker-initiated
process exit preserves those bindings until sibling wait continuations retire.
Wake lookup/count is IRQ-serialized. Deterministic host and guest regressions
cover interruption, wake ownership and reuse; the global 64-entry bound remains,
and this is not general SMP acceptance. Public pthread layouts and syscall
signatures are unchanged by this correction. Raw futex waits reject timeout
addition overflow with `SRV_ERR_INVAL` and return `SRV_ERR_FAULT` when a live
wait's mapping is removed or user access revoked. Word validation/load is
IRQ-serialized; restoring/replacing that address does not revive an old wait.
Readable protection changes preserve the wait. Applications must still retain
storage for synchronization objects while other threads use them.
The global 64-entry futex table returns `SRV_ERR_AGAIN` for new keys at saturation;
existing keys remain usable and owned entries cannot be stolen. Wake selection
uses scheduler-slot order, not FIFO; mutex/rwlock admission has no starvation-free
or priority-inheritance guarantee. Saturated libc callers retry while preemptible.

Once initializers abandoned through `pthread_exit` reset and wake their waiters,
including nested initializers, before thread-specific destructors run. Completed
controls stay completed. No cancellation API, public cleanup-handler stack or
nonlocal-jump recovery is added. Recursive mutex depth is bounded by `UINT_MAX`;
lock/trylock at that limit return `EAGAIN` without changing state or errno.

`SEM_VALUE_MAX` is `INT_MAX`. `sem_init` rejects larger counts with `EINVAL`;
`sem_post` uses a checked atomic increment and returns `EOVERFLOW` without changing
a full count. This does not complete the POSIX semaphore contract: `pshared` is
still ignored, blocking waits yield rather than parking on a futex, and no timed-
wait API is declared. The libuv adapter's separate mutex/condition semaphore does
not establish libc `sem_*` support. Process sharing and full blocking semantics
remain outside the validated profile.

### Persistent events and file completions

The [native queue API](../userspace/lib/include/srvros/sys.h) uses
`srv_event_create`, `srv_event_set`, `srv_event_wait` and `srv_event_close`.
Queue IDs belong to a single process image and are separate from file
descriptors. The kernel has 64 queue slots. A forked child needs its own
queue. Exec and exit retire registrations. Errors are negative SRV_ERR
values. The ordinary syscall admission rules still apply.

Set a native fd with `SRV_POLLIN`, `SRV_POLLOUT` or both and a 64-bit
token. Setting it again replaces the interest and token. Use zero to
remove it. TCP, UDP, local listeners, pipes, PTYs and console descriptors
support readiness. A console input event means a keyboard or UART byte
is available. Another reader may consume it first. A nonblocking
noncanonical read then returns `EAGAIN`. Canonical reads can still wait
for the line terminator. With `ICRNL` clear, the TTY passes Return as CR
and preserves LF as a separate byte. Kernel monitor input continues to
treat Return as newline.

A wait returns up to 64 records and rotates continuously ready descriptors.
A negative timeout blocks indefinitely, zero probes once, and positive
values use a monotonic millisecond deadline. Hangup and error are implicit.
A closed or replaced fd reports `SRV_POLLNVAL` once with its old token
unless removed or registered again. Register fd -1 with `SRV_POLLIN`
before spawning to receive coalesced child exits. Drain the relevant
children with `waitpid` and `WNOHANG`. Delivery does not reap them.
POSIX status checks serialize with other I/O. Contention alone cannot
produce a zero result after the consumer drains an exit event.

The [SDK file queue](../userspace/lib/include/srvros/aio.h) owns a pthread
and a nonblocking pipe. Watch the borrowed `srv_aio_fd` for reads and
call `srv_aio_take` until it returns -1 with `errno == EAGAIN`.
Submissions duplicate the file descriptor and complete in order.
Keep the buffers alive and unmodified until completion. Each result
includes the supplied token, syscall result and error. Short transfers
are possible. At 16 unreaped requests submission fails with `EAGAIN`.
Reap all results before destruction or expect `EBUSY`. Queues use
ordinary SDK thread and descriptor limits. Cancellation, priority and
cross-process queue sharing are unsupported.

### Filesystem notifications

Call `srv_watch_add(queue, path, flags)` on an existing file or directory.
It resolves the caller's current directory and namespace once and returns
a positive watch ID. Use zero flags for the entry itself and immediate
children of a directory, or `SRV_WATCH_RECURSIVE` to include descendants.
The subscription covers new subdirectories without a scan. These calls
share the ordinary native event queue admission restrictions.

When `srv_event_wait` returns `SRV_WATCH_READY_FD` with `SRV_POLLIN`, call
`srv_watch_next(queue, &record)` until it returns zero. One means a record
was copied. Negative results are SRV_ERR values. A failed copy leaves
the head pending. The level stays asserted until drained. Records carry
the watch ID, kind and a NUL-terminated name relative to the watched
directory, or the basename for an event on the watched entry itself.

* `SRV_WATCH_CHANGE` covers content and metadata. Several records can
  describe one operation. Notification does not guarantee durable data.
* `SRV_WATCH_CREATE` and `SRV_WATCH_DELETE` describe namespace changes.
  A rename reports `SRV_WATCH_FROM` and `SRV_WATCH_TO` where visible.
  Watches follow moved sources. Deletion or replacement detaches a watch
  from that name. Remove the old watch to release its ID.
* Native watches and inotify share 4,096 watch slots, 32 streams and
  a pool of up to 4,096 pending records. Each stream holds up to 1,024
  records. Storage grows in 64-entry blocks at registration time and
  returns to the kernel heap on last stream close. If either limit on
  pending records is reached, delivery to that stream pauses until the
  preserved records and one `SRV_WATCH_OVERFLOW` with ID zero are read.
  Rescan affected state after overflow. Registration exhaustion returns
  `SRV_ERR_NOSPC`.

`srv_watch_remove(queue, id)` also discards unread records for that ID.
Closing a queue, dropping credentials, replacing the process image or
exiting releases its watches. See the [guest probe](../tools/watch.c)
and [Node tests](node-port.md#native-filesystem-notifications-m22).

### Linux inotify

The [SDK header](../userspace/lib/include/sys/inotify.h) exposes
`inotify_init`, `inotify_init1`, `inotify_add_watch`, `inotify_rm_watch`
and the Linux `struct inotify_event` layout. The returned descriptor
supports blocking reads, `IN_NONBLOCK`, `IN_CLOEXEC`, `readv`, `FIONREAD`,
`poll`, the epoll adapter and the native event queue. A duplicated
descriptor shares pending records, watches and nonblocking status.
Last close releases the stream. Normal syscall admission applies.

Register a directory to observe its direct children. Use one registration
per directory for a whole tree, or the recursive SDK API above. A repeated
registration of a resolved path replaces the mask and returns the existing
watch descriptor. `IN_MASK_ADD` merges masks and `IN_MASK_CREATE` rejects
duplicates. `IN_ONLYDIR`, `IN_DONT_FOLLOW` and `IN_ONESHOT` are supported.
A removal leaves queued records intact and appends `IN_IGNORED`.

Reads return at most 64 complete records at a time. Advance by
`sizeof(struct inotify_event) + event->len`. A child name includes NUL
padding to a 16-byte boundary. Self events have zero name length.
A short first buffer fails with `EINVAL`, and a nonblocking empty read
fails with `EAGAIN`. Match visible move pairs by nonzero cookie. Consecutive
identical unread records can coalesce. On `IN_Q_OVERFLOW` with `wd == -1`,
reconcile state and registrations from disk.

This is source compatibility for local filesystems. Identity follows
resolved SrvrOS paths across renames. Direct watches on hard-link aliases
share a watch descriptor within an instance. Removing one name keeps the
watch on a surviving alias. `IN_DONT_FOLLOW` selects the symlink itself.
Individual mapped stores, out-of-band media changes and exact Linux event
ordering are outside this profile. Last-name removal detaches watches
immediately even without `IN_EXCL_UNLINK`. Attribute and writeback operations can yield additional
events. See the [guest tests](node-port.md#linux-inotify-and-large-directory-trees-m23).

### Linux compatibility adapters

The Linux-oriented `epoll`, `eventfd` and other Node compatibility
symbols remain experimental adapters. The [event-adapter audit](event-adapter-audit-2026-10-26.md)
corrects libc-managed epoll lifetime through close, native dup/dup2/dup3/F_DUPFD*,
final-alias retirement and descriptor reuse. Host/guest regressions cover native
alias watches and eventfd close; snapshot validation rejects stale wait results.
Eventfd duplication and nested epoll are refused. Adapter handles cannot be
exported through SCM_RIGHTS. Exec/spawn refuses live non-CLOEXEC adapters; close
them or mark every handle (including epoll aliases) close-on-exec first. Spawn
file actions cannot duplicate adapter handles into the child. Fork
continues to refuse live adapter state. Pseudo-socket epoll registration is
refused; native socketpairs remain supported. Raw `srv_*` descriptor mutation,
SCM_RIGHTS transfer of watched native descriptions, concurrent process inheritance
and cross-process adapter sharing remain outside this process-local contract.

Epoll waits now preserve zero timeouts, return already-ready events without
blocking on idle native descriptors, and recheck eventfd/control changes against
one monotonic deadline. Empty/infinite waits continue until readiness, interruption
or instance retirement. Synthetic state is checked through native poll intervals
of at most 10 ms, plus kernel clock rounding and scheduling delays; this is not a
kernel notification queue or a hard latency guarantee. Idle waits incur periodic
wakeups. Nonblocking eventfd writes now reject the reserved `UINT64_MAX` value
with `EINVAL` and additions exceeding `UINT64_MAX-1` with `EAGAIN`, preserving
the counter. EPOLLOUT requires room for at least one and returns after draining.
Zero writes remain valid at full capacity. `EFD_SEMAPHORE` reads return one and
subtract one, preserving remaining readiness; ordinary reads drain the counter.
Creation accepts only `EFD_SEMAPHORE`, `EFD_NONBLOCK` and `EFD_CLOEXEC`, rejects
unknown bits with `EINVAL` before allocation, and resets mode on slot reuse.
Changes to descriptor/status flags do not toggle semaphore mode; F_GETFL reports
O_RDWR. Blocking reads wait for a token/count; writes wait for sufficient capacity,
using interruptible 10 ms kernel poll slices without holding the lifecycle mutex.
SA_RESTART handlers retry the I/O; other interruption returns EINTR without
changing the counter/output. Close/reuse cancels a parked operation with EBADF.
F_SETFL changes are rechecked. Public poll/ppoll now recognize eventfds, including
mixed native/synthetic sets, monotonic finite deadlines and POLLNVAL on close/reuse.
The fixed FD_SETSIZE=1024 cannot represent eventfds numbered 3000..3015: use poll
or epoll for them; select/pselect are not a supported eventfd interface.
Epoll rotates delivery across stable ready sets using a per-instance cursor shared
by aliases, chosen under the lifecycle mutex after polling. All armed watches are
snapshotted; native HUP/ERR can be returned even with an empty interest mask.
This does not promise thread-scheduling fairness under arbitrary mutation.
One-shot registrations disable only on delivery (including HUP/ERR); successful
MOD rearms with its current mask/data. Overlapping waits cannot deliver the same
armed revision twice. Undelivered entries remain armed, and changing to ordinary
level mode removes the one-shot restriction. EPOLLPRI/POLLPRI conversion is
covered with modeled native readiness; no driver urgent-data support is implied.
Normal-data aliases EPOLLRDNORM/EPOLLWRNORM preserve the requested result bits.
Edge, half-close, message and band modes (EPOLLET, EPOLLRDHUP, EPOLLMSG,
EPOLLRDBAND, EPOLLWRBAND) return EOPNOTSUPP on ADD/MOD; unknown bits return EINVAL.
Failed MOD preserves mask/data and disabled one-shot state; DEL ignores its event
argument. epoll_pwait temporarily installs a supplied mask and restores it on
success, timeout and error, including pending signals at immediate-ready waits.
This follows the existing cooperative signal ABI, not asynchronous signal frames.
General concurrent pseudo-socket transitions remain outside acceptance.
Use the tested native poll/pipe path for new portable consumers. A successful Node link probe
does not establish Node support.

exFAT replacement is serialized during normal execution but is **not
power-loss atomic**. A failed write can quarantine the filesystem; a flush does
not add a journal. Recovery can preserve the source while truncating a duplicate
replacement target. Do not treat this profile as a durable transactional store.

The native desktop API, surfaces and worker-I/O ownership rules remain separate.
POSIX compatibility does not turn blocking filesystem work into safe UI-loop
work. See the [desktop API evolution plan](desktop-api-evolution.md) for the
implemented combined-wait contract and dynamic window registry.

## Reproduce the selected gates

Run one build or VM harness at a time, from the checkout root. Harnesses use
throwaway VM disk copies. Save exact source/image hashes alongside results.

```sh
tools/host-env.sh make -j2 all build/srvros.exfat test-core
tools/host-env.sh python3 tools/thread_smoke.py --boot-wait 60 --run-wait 120
tools/host-env.sh python3 tools/libc_smoke.py --boot-wait 60
tools/host-env.sh python3 tools/ports_smoke.py --boot-wait 60
tools/host-env.sh python3 tools/process_smoke.py --boot-wait 60
tools/host-env.sh python3 tools/libuv_smoke.py --boot-wait 60
tools/host-env.sh python3 tools/lua_upstream_smoke.py --test files
tools/host-env.sh python3 tools/lua_upstream_smoke.py --test strings
tools/host-env.sh python3 tools/lua_upstream_smoke.py --test utf8
tools/host-env.sh python3 tools/lua_upstream_smoke.py --test bitwise
```

The libc networking harness selects the supported e1000 NIC explicitly. Terminal and Files regression
harnesses check that changes to native descriptor ownership preserve desktop
consumers. Passing these gates provides VM evidence for this selected profile;
it does not accept a new physical payload or every API combination.

## Milestone evidence

The final runtime source is `7e2cf5473e529559f48feb4ddf1750636057a8d6`.
The full core suite, forced partial-tick deadline fixture, focused readiness
fixture and complete thread suite pass. The final combined guest gate passes
libc, ports, process/shell, libuv, utilities, Lua files/strings/UTF-8/bitwise,
Terminal and Files. Lua is pinned at
`6e22fedb74cf0c9b6656e9fce8b7331db847c605`; its portable/soft tests are unmodified.
The libuv adapter uses the pinned 1.52.1 headers and its SrvrOS integration
consumer; this is not a claim to pass upstream libuv's entire test suite.

The C0–C4 plan now has a truthful supported profile, worker/file semantics,
checked readiness and monotonic timeouts, supported process contracts and real
consumer gates. Its broader Unix work remains separate. In particular, pthread
cancellation is not implemented. The separate native GUI/nonblocking-pipe wait
is now implemented; see [desktop connections](desktop-connections.md). It does
not make GUI objects POSIX descriptors or establish native input-latency bounds.

A 150 ms idle wait used 5,536–7,968 us of process CPU over 153,900–160,017 us
elapsed in the corrected focused/full runs. The fixture also verifies 128
request/response wakeups and EOF readiness. An earlier 146,427 us return exposed
a real partial-tick deadline bug; that failed receipt is retained, along with
failed descriptor mapping and filesystem fault experiments. Passing reruns do
not erase the original evidence.

The Air agent retains exact image hashes, commands, exit statuses and raw logs
under `build/posix-core-20261024`, with a backup outside the disposable build
tree. The [machine record](machines/macbookair7-2.md) identifies that checkpoint.
The subsequent bounded native trial is recorded below. Broader API conformance
and desktop-runtime acceptance retain their own gates; neither follows from the
original portable-C milestone.

## Unattended native regression

After preparing the host's own exFAT workspace, stage the explicit capture:

```sh
python3 tools/hardware_boot.py stage --laptop-probe-volume YOUR-EXFAT-UUID --posix-capture
tools/host-env.sh python3 tools/hardware_boot_smoke.py --probe-check --boot-wait 600
tools/host-env.sh python3 tools/hardware_boot_smoke.py --probe-check --probe-missing-workspace
```

Follow the [device guide](ubuntu-device-agent-setup.md) for preflight, recovery,
installation, run recording and one-shot boot. The separate `v1-posix` recipe
mounts a private, volatile view of the embedded boot filesystem, then runs
threadstress, posixdemo, TLS and SQLite against that volume, followed by the existing
60-second desktop/Text screenshot exercise. This diagnostic explicitly requests
writable scratch space independently of the live desktop's diskless fallback.
It does not enable battery/AML,
audio or network providers and needs no human input. Each test has a deadline;
its owned process tree is revoked and drained before proceeding. Nonzero exits,
timeouts or failed retirement fail the run. Handled failures save what they can
and return to Ubuntu; a missing completion record is never a pass.

The normal workspace logger saves a compact five-case receipt in `exit.log`.
`hardware_desktop.py` exposes `posix_capture` only when every case exited with
status zero, all process trees retired, and desktop screenshot/completion markers
are present. Verify the saved screenshot bytes, prior-file preservation and both
offline filesystem checks after return. This is a bounded runtime regression,
not physical input, battery, audio, networking or full POSIX acceptance.

The subsequent unattended regression uses runtime `1882029` and release
`284e53065081672f`. Its exact-stage VM passes all five suites, saved screenshot
readback, clean exFAT and reset. Preparation caught a completed-join signal race;
`dddb07f` fixes delivery after retiring the joined record, with a directed
before/after regression and libuv rerun. The same release passes the bounded native Air7,2 capture: all five zero exits
and retired trees, saved logs/screenshot, prior-file preservation and clean offline
filesystem/allocation checks. See the machine record for the exact session and
limits; the original eleven-consumer gate above identifies its own source.


The completed bounded synchronization audit also corrects `sem_trywait` under
contention: it retries compare-exchange conflicts while tokens remain and returns
`EAGAIN` only after observing zero. See the [closeout](synchronization-audit-2026-10-25.md#final-synchronization-pass--2026-10-26)
for scope, validation and remaining broader work.

## Imported exFAT files

Imported file contents preserve the distinction between logical and initialized
length: reads return zeros beyond `ValidDataLength`. Rename/replacement preserve
that boundary, while a successful full overwrite initializes its new contents.
Both memory and block mounts validate geometry and stream extents; unsupported
revision/multiple-FAT images are refused. Dirty/media-error single-FAT media stay
read-only. See the [filesystem audit](filesystem-audit-2026-10-26.md) for host/VM
coverage and the remaining parser, ownership and crash-recovery work.

File entry imports now require checked entry/name hashes, one stream followed by
its exact consecutive ASCII name records, valid allocation flags and empty-file
fields. Unsupported non-ASCII names and secondary extensions are refused rather
than renamed or dropped. Directory scans reject traversed FAT cycles, invalid
successors and premature termination. This remains a bounded import profile;
automatic boot/upcase repair, full Unicode, complete allocation-format conformance
and crash safety remain separate work. Rebuild older generated images whose entry checksums were unset.

Imported duplicate/case-colliding paths and overlapping mount subtrees are
refused. Exact allocation aliases used by generated images retain their storage
until the last published owner retires; overwrite still uses a new allocation.
Block mounts quarantine inconsistent allocation maps or failed ownership checks
as read-only before sidecar recovery/mutation. This is not a hard-link API,
a media-repair facility or certification of corrupt-file contents. Mounts now
claim declared physical block-view ranges; overlapping views and active raw
transport leases refuse competing mounts. Raw diagnostics delegate only their
explicit inner image view and retain exclusion after I/O failure until reboot.
Unmount now holds storage ownership while rechecking linked process references
and refuses active backend operations. Runtime USB command failure and AHCI
uncertain completion invalidate the device and declared aliases; cached block
reads cannot bypass that state. No online rebind or media-generation recovery
is supported. Hot removal/replacement and power-loss recovery remain open.


exFAT sidecars are validated completely from one read buffer before applying
permissions, identities or times. Records must belong to that mount, contain
printable paths and bounded decimal fields, and end in newlines. Malformed
sidecars do not partially apply. Unreadable/invalid temporary files are retained
on mount; a later explicit sync may replace them. On quarantined media, no
sidecar is replayed: imported default identities/permissions and unknown times
are used because path-keyed metadata cannot identify the survivor of an
interrupted replacement. Inspect/repair such media offline before normal use.

Sidecar promotion replaces the committed record before retiring the temporary
record; it does not delete the committed file first. `chmod` and explicit time
updates propagate sidecar persistence failure as I/O failure and restore live
metadata. A failed write may have changed media, so this is not a durable rollback.
Sidecar v1 has no transaction generation or document checksum, and rename and
replacement are not journaled or crash-atomic. Prefix-write/flush fault tests
establish bounded quarantine behavior, not physical-drive power-loss guarantees.


Both mount paths validate full boot-region checksums (all repeated words),
mandatory boot fields and extended-sector signatures. The checked header is the
same snapshot used for geometry. A uniquely valid backup can provide read-only
access when the primary is invalid/unreadable, including when its sector-size
byte is damaged. Ambiguous or wholly invalid candidates are refused. A valid
primary with a damaged or disagreeing backup also stays read-only. Backup flags
and usage estimates do not override the primary; no automatic repair occurs.

Exactly one root allocation bitmap and one root upcase table are required.
Wrong bitmap identity, missing/duplicate/misplaced system descriptors, unknown
active critical entries and invalid system FAT chains are refused. The upcase
stream must be even-sized and at most 128 KiB, with a valid checksum, complete
compressed/uncompressed mapping coverage and the mandatory ASCII mappings.
Supported filenames remain ASCII. Allocation checking, allocation, release
and stream preflight follow the bitmap FAT chain, including fragmented
extents. Writable admission bounds the required allocation bits to the
larger of one cluster and 1 MiB. Larger maps remain read-only. statfs
counts the complete bitmap under storage ownership. File streams accept
clusters through 128 KiB and transfer up to 64 KiB per request. Before a
stream write, the space check allows for a metadata replacement bounded by
the mount's reserved serialization buffer. Portable mounts omit this cost
because they never create the SrvrOS metadata sidecar. Rebuild old
repository-generated images with missing boot checksums or zero upcase tables.


Directory extension now selects space and initializes a new cluster before
retiring preceding end markers. Out-of-space or allocator refusal before that
point leaves directory bytes unchanged and the volume usable. When an end marker
is consumed, undefined trailing records are cleared, including unused later
clusters, so old names cannot reappear after remount. Payloads beyond the volume's
heap and entry sets too wide for one cluster are refused before dirty marking or
scratch allocation. On 512-byte clusters, a 211-character basename exceeds that
entry-set limit even though it is within the format's overall name-length limit.
Failures after allocation or metadata writes begin can still leave the volume
quarantined; compound file/sidecar operations do not reserve all future disk space
up front or offer a journaled rollback. Error reporting remains the existing
boolean/I/O-failure contract, not a new ENOSPC-specific syscall interface.


Truncation and replacement publish and flush the new stream before retiring the
old allocation, then persist sidecar metadata using the released space. Exact
allocation aliases still retain their clusters until the last owner retires.
Directory growth similarly defers sidecar persistence until its enclosing
operation finishes. Full-volume truncate-to-zero can therefore reclaim space;
nonzero replacement still needs free space for its new data first. A healthy
full-volume chmod/utime refusal before payload writes preserves live metadata
and disk bytes. If a later failure follows publication or retirement, the
existing dirty/quarantine contract applies. There is no compound reservation or
promise that every delete/truncate can finish on a full volume.


Process writeback keeps dirty shared content retryable after an exFAT failure
proven clean under filesystem exclusion: capacity/heap reservation failed before
dirty marking, or no allocation/data/directory write occurred and the clean
marker was successfully flushed. The failing flush still reports I/O failure;
a later explicit flush/sync or close may try again after space is reclaimed.
Read data, shared identity and descriptor offsets survive the refusal. Partial
mutation, failed marker cleanup, unsupported requests and ownership/device
admission failures retain the sticky error behavior. This is not a new errno ABI
or an automatic retry loop, and it does not guarantee that a later attempt fits.

File `fsync`/`fdatasync` acknowledges only its description's writeback. Current
exFAT success already includes backing-volume data/metadata/clean-marker barriers;
clean descriptions have no deferred writes. An unrelated offline disk therefore
does not veto a healthy file. Global `sync` and normal reboot still require the
system-wide flush and may fail while another disk remains offline. No automatic
retry, repair or lossless final-close recovery is implied.

Global sync visits each live content object once, including dirty content held
only by readers after a failed writer close. Unlinked content needs no pathname
writeback. Final close still retires the descriptor and reports a flush error;
without another reference the in-memory content is released. Check explicit
`fsync`/`fdatasync` for persistence errors: this libc's `fflush` drains its stream
buffer and treats its additional fsync call as best effort, while `sync()` has a
void interface. A successful stream-buffer flush alone is not a durability
receipt.


Inherited regular-file descriptors share their open description and offset;
independent opens share content but retain separate offsets. Close-on-exec flags
belong to descriptors. Closing a child alias or rolling back incomplete descriptor
inheritance releases its references without flushing a description still held by
the parent. A failed three-stream setup likewise releases its temporary references.

Process exit flushes redirected standard files even when another process retains
the description, then closes every descriptor. A failure changes an otherwise
zero exit status to one; an explicit nonzero status is preserved. Other inherited
regular files remain buffered until an explicit flush/sync or the last writer
close. A successful earlier process exit therefore does not certify persistence
of every inherited file. Clean writeback refusal remains retryable by the surviving
process, including through a reader-only reference or global sync. Hard failures
remain attached to shared content and are visible to surviving aliases; they are
not consumed by the first process to report them. Final reference release reports
failure and frees the buffered content. These are helper-level host regressions,
not exhaustive concurrent fork/exec or process-kill fault coverage.


The kernel supports 128 TCP listener records shared system-wide. A port
index handles incoming traffic and ephemeral port checks. Final close
releases the port. A full listener table reports `ENFILE` and a full process
descriptor table reports `EMFILE`. The SDK reserves 128 pseudo-socket
numbers within `fd_set`. Listening also consumes native descriptors, so
other open files reduce the number available to one application. The
pending request queue, established TCP slots and UDP slots have separate
limits.

The POSIX adapter delays TCP port allocation until `listen`. Independent
sockets cannot open the same listening port twice even in one process.
The kernel checks and allocates under the same interrupt guard through
`SRV_NET_TTL_LISTEN_NEW`. Repeating `listen` on a listening socket and
duplicating a descriptor still use the original listener. Legacy native
callers retain same-owner aliases. For unconnected IPv4 sockets,
`getsockname` combines the requested bind address with the assigned port,
including wildcard binds to `0.0.0.0`. This does not add interface filtering
or UDP loopback support.

IPv4 TCP listeners with port zero receive an available port in
49152–60999 from the same allocator as outbound TCP connections. Selection
takes place at `listen()`. Use `getsockname()` on the listening descriptor
to retrieve the assigned port. The allocator skips existing listeners
and active or closing connections.

On the ordinary network worker, IPv4 TCP supports local connections
to `127.0.0.1`. A listener bound to that address accepts local connections
only. A wildcard listener also accepts local clients. The kernel uses a
bounded queue of 32 segments feeding the TCP receive path and never sends
these segments through the Ethernet driver. It rejects loopback addresses
on incoming TCP frames. The listener and connection limits are shared
with external traffic. This requires the network stack and worker to be
running. Other 127/8 aliases, IPv6 and UDP loopback are outside this change.
The libc wrapper requests a loopback listener through the scoped listen
operation on the IPv4 TTL syscall. An older kernel rejects that operation.
Use a matching kernel and SDK. The resolver accepts `AI_NUMERICSERV`
and returns `EAI_NONAME` for a named service when this flag is set.

Native TCP descriptors retain their existing sharing restrictions. On final
close, remaining retransmission and FIN state survives creator exit under the
protocol's bounded timers. A surviving inherited listener retains its completed
and half-open backlog. Deferred FIN uses the normal close deadline and reports
send failure through the existing reset/readiness path when a descriptor remains.
A peer FIN alone does not acknowledge our FIN. Close success still does not
promise delivery to the peer application or provide linger semantics. See the
[TCP lifetime audit](tcp-lifetime-audit-2026-10-28.md).


TCP application operations require a live reference even while a final-close
slot remains for protocol retransmission. A retired handle cannot acquire a new
reference, consume buffered bytes, query endpoint/error state or request shutdown;
zero-length I/O also validates the handle. Poll reports invalid and blocked I/O
is woken by final close. Remaining descriptor aliases continue to work. Packet
ACK admission now rejects acknowledgment beyond transmitted data, and outbound
SYN-ACK must acknowledge the sent SYN; neither change expands the supported
socket namespaces or inheritance ABI.


Terminal TCP expiry preserves descriptor identity, the first error or orderly
EOF with unread bytes until final close. The diagnostic `srv_net_info` state is
`CLOSED` (9), with no protocol deadline; the structure layout is unchanged.
TIME-WAIT pressure cannot reclaim a slot still referenced by an application.
Reset/refusal and timeout errors remain queryable and readable data at orderly
EOF is preserved. This keeps slots within the existing table bound until close.
Receive admission now precedes ACK/window mutation; reset validation and repeated
SYN handling are covered. Receive allocation refusal keeps descriptors and unread
data available, consumes no new payload/FIN sequence and lets the peer retry;
no HTTP response is synthesized by the TCP layer. Partial ACKs reclaim transmit
byte capacity and retransmit only the unacknowledged suffix. Duplicate receive
prefixes are skipped, including across sequence wrap, while the new suffix must
fit the in-order receive window. Out-of-order reassembly and right-edge clipping
remain unsupported; see the TCP audit for exact limits.


TCP peer-window updates use the original wire sequence and ACK ordering; stale
updates cannot reopen/close the current window or reset persist responsiveness.
Passive-handshake validation precedes window publication. Zero-window probes
elicit a current ACK with either one retained byte or an old-sequence empty
segment when no data is queued. Responsive closed-window peers retain their
connection; repeated unanswered probes still report TIMEDOUT. Persist backoff is
bounded independently of responses, and ordinary data retries resume with a fresh
budget when the window opens. This preserves bounded shutdown/close deadlines
and the existing idle policy; it does not add a user-configurable persist API,
congestion control, window scaling or complete RFC conformance.


IPv4 fragments (MF or nonzero offset) and the reserved flag are refused before
transport dispatch; DF-only unfragmented packets remain supported. There is no
IP reassembly. TCP malformed option lengths are dropped before connection state
changes. Well-formed unsupported options are skipped. MSS is negotiated only at
active/passive open: absent offers default to 536 bytes, valid positive offers
are capped at the 1,400-byte transmit limit, and zero/duplicate SYN offers are
refused. Outgoing SYN/SYN-ACK advertise MSS 1,400, including retransmissions.
Payload sends and retries honor the retained limit. Window scaling, timestamps,
SACK and path-MTU discovery remain unsupported; this is not full TCP conformance.


Native UDP endpoints have eight slots, four queued datagrams per endpoint and a
1,472-byte payload cap (`SRV_NET_UDP_PAYLOAD_MAX`). Queue pressure drops the oldest
entry; an oversized arrival cannot evict data. Receive consumes exactly one
entry, including an empty datagram or a receive with zero capacity; a short
receive discards the remainder. `recvmsg` returns the copied byte count and sets
output `MSG_TRUNC` when capacity was insufficient. Empty datagrams return zero
without truncation. Short source-address buffers receive a bounded prefix and
report the full required `sockaddr_in` length. The bounded temporary allocation
for `recvmsg` may fail with `ENOMEM` before consuming anything. Input `MSG_TRUNC`
and UDP `MSG_PEEK` are not implemented.

UDP binding is immutable after explicit or automatic bind; failed bind preserves
the libc cached port. A send waiting for ARP revalidates its original endpoint
before emitting a packet, refusing final-close/reuse while allowing a surviving
native alias. Final close wakes blocked receivers; native held references retain
queued data through creator cleanup. Pseudo-socket duplication is described below.
ICMP echo requests and replies require a valid checksum
and code zero before responding or completing a pending ping. See the
[datagram audit](datagram-audit-2026-10-28.md) for evidence and remaining scope.


The SDK exports the DNS Internet class macro `C_IN` with value 1 through
`<arpa/nameser.h>`. `res_query()` in `<resolv.h>` sends a single Internet-class
question for an absolute name over IPv4 UDP. It validates the server endpoint,
transaction ID, question and record boundaries before returning a complete
wire reply of up to 1,472 bytes. If the caller buffer is too small, the return
value gives the required size and the buffer is untouched. The SDK recognizes
compression boundaries in question and owner names and in NS, CNAME, PTR,
DNAME, SOA, MX and SRV record data. Other record data is opaque, so a pointer
into an embedded name in that data can be rejected.

`h_errno` is thread-local. NXDOMAIN yields `HOST_NOT_FOUND`. A successful DNS
status with zero answers yields `NO_DATA`. SERVFAIL and transport failure
yield `TRY_AGAIN`. A matched truncated response yields `TRY_AGAIN` with
`EMSGSIZE`. Invalid arguments yield `NO_RECOVERY` with `EINVAL`. The query
supports UDP only and uses the existing three receive budgets of two seconds
each. See the [GIO resolver verification](browser-glib-prereq.md#gio-raw-resolver-query).

`<arpa/nameser.h>` also exposes the 12-byte wire header, the NS, SOA, MX, TXT
and SRV type constants, and `GETSHORT` / `GETLONG` for byte cursors. The header
exposes raw network-order flags and counts. Callers check that enough bytes
remain before advancing a cursor.

`dn_expand()` in `<resolv.h>` expands a name within caller-provided packet
bounds, preserves case and escapes label bytes for DNS presentation. It
returns the original encoded length, so a compression pointer counts as two
bytes. The root expands to an empty string. Malformed encodings and insufficient
output space return `-1` with the destination untouched. Encoded names are
limited to 255 bytes after expansion. Compression pointers must refer
backward to names beyond the DNS header. Full-packet validation in
`res_query()` checks the label boundaries separately.

ARP waits resolve their captured target from the bounded cache, so overlapping
lookups cannot consume each other's completion. Only ARP request/reply opcodes
update that cache. Native DNS permits one active query across ARP and all retries;
an overlapping raw call returns `SRV_ERR_AGAIN` without changing its output.
The active request accepts replies only from its configured server IP and the
existing DNS port/ID. All normal failure/success paths release ownership, and
process exit stops ARP/DNS waits. The subsequent shared parser validates question,
compression and relevant A/CNAME identity before publication; libc also filters
the configured source, rejects truncated replies and preserves retry queries.
Native busy fallback maps to EAI_AGAIN. This is not DNSSEC or a parallel resolver.

Connected UDP `recv`, `recvfrom` and `recvmsg` filter by the IP/port captured at
receive entry. Foreign datagrams are consumed until a match or ordinary
nonblocking/error result, including zero-capacity calls. Unconnected `recv` is
supported. A receive continuation validates pseudo-slot generation and native FD
after each syscall and restart handler; close/reuse returns `EBADF` before retry
or publishing into a replacement. Dup/new allocation gets a new slot generation,
and exhausted generations are not recycled. MSG_DONTWAIT now uses per-call native
I/O (SYS_SOCKET_TRY_IO, 155), without temporary shared flag changes, including
UDP sends and pipe-backed socketpairs. New libc needs a matched rebuilt kernel.
TCP connect/accept revalidate pseudo ownership after waits and restart handlers;
raw accept pins its listener with a CLOEXEC duplicate and snapshots options. This
needs one spare FD (EMFILE on exhaustion); closing the original raw FD does not
cancel the retained accept. The [DNS/socket audit](dns-socket-audit-2026-10-28.md)
records the original parser and per-call I/O evidence.

The IPv4 `getaddrinfo()` resolver answers `localhost` and `localhost.`
case-insensitively as 127.0.0.1 without network traffic. Numeric-only
requests still reject these names.

Each libc IPv4 DNS query gets up to three UDP sends. After each send, libc
gives replies two seconds on the monotonic clock. A malformed, truncated or
foreign datagram and a readiness race returning `EAGAIN` use the remaining
time in that attempt. A terminal poll or receive error ends the UDP stage.
The native resolver fallback runs separately, so these receive budgets do
not bound the total duration of `getaddrinfo()`.

Duplicating a libc socket shares its peer, binding, connection state, shutdown
state, status flags and socket options. Each pseudo descriptor keeps its own
`FD_CLOEXEC` bit. Closing one alias leaves the backing descriptor available to
surviving aliases. Raw stream descriptors duplicated through libc also share
their cached socket options. The existing limits on pseudo-descriptor
inheritance and explicit-target duplication still apply.

When a native scalar or vector I/O operation or a blocking file lock is
interrupted, libc checks descriptor identity across cooperative signal
dispatch before restarting. If a handler replaces the descriptor with a
different open file description, the restart fails with `EBADF`. Partial
I/O still reports its completed count. Stream send and receive sample a
native connection error before dispatch can replace its socket. These
guarantees cover lifecycle changes made through libc during that callback.
Direct native descriptor mutations and independent concurrent replacement
remain outside this profile.

### Unix-stream descriptor passing

On a matched kernel and libc, `sendmsg` attaches up to four native descriptors
to the first byte accepted on a local duplex stream. Socketpairs and connected
pathname Unix sockets use this path. A failed send leaves no rights for another
writer or surviving duplicate. A positive short send has already transferred
the rights. Send the remaining payload without repeating the control message.
The kernel accepts up to 4 KiB of payload per message call.

A `recvmsg` can return a short prefix before the first rights-bearing byte.
A positive receive starting at that byte delivers its rights with the data.
A zero-capacity receive preserves both. `MSG_PEEK` leaves the queue in place
and gives the caller its own descriptors to close. Short or absent control
space sets `MSG_CTRUNC` when rights are discarded. `MSG_CMSG_CLOEXEC` sets
the flag when installing the descriptors. `EMFILE` or a failed payload or
control output check leaves the record available for another receive.

Pseudo sockets can carry these messages as connected transports. Passing a
libc pseudo socket or event adapter as a payload descriptor returns
`EOPNOTSUPP`. Libc requires readable message, vector and input control metadata.
Callers must keep output memory valid until the call returns. The kernel
revalidates the receive destinations after any wait and before consuming the
record. Independently changing mappings during libc's final header publication
is outside this contract.

The public calls use `SYS_PIPE_MESSAGE` (162). The older raw rights-only
syscalls (98 and 99) remain available to existing binaries. An old sender that
explicitly queues descriptors before writing payload still has two separate
operations.

### Lifetime of queued descriptors and blocked pipe I/O

A rights record stays available while a process can reach its receiver. A
duplicate or inherited read descriptor keeps it live, as does a reachable
queued descriptor or a pending connection on a reachable Unix listener.
A write-only descriptor cannot redeem queued rights. When the last path to
a receiver disappears, the kernel releases its queued files even if the
queue holds its own receiver or another socket leads back to it. Closing
the final queued writer lets a separate reader observe EOF. The kernel
removes records from the queue before releasing file references that might
run writeback.

Ordinary pipe reads and writes check the descriptor generation, endpoint
role and pipe handle across waits. Retirement returns `EBADF` when no bytes
have transferred. A writer that has already made progress returns that byte
count. The same rule applies to `readv` and `writev` on pipes. The check covers
both replacement of the descriptor and reuse of the kernel pipe slot.

If a sibling unmaps a destination while a pipe read is blocked, the kernel
checks the destinations for the bytes ready to return before copying or
consuming them. An inaccessible destination returns `EFAULT` and leaves those
bytes and attached rights queued. A failing `readv` also leaves earlier
vectors untouched. The kernel snapshots the vector descriptors at entry.

A scalar pipe write checks its source again before each transfer. If a range
becomes inaccessible, the call returns the number of bytes already published,
or `EFAULT` if it has published none. Pipe `writev` gathers the bounded input
prefix before waiting. Access checks use the mapping present at the time of
the copy, including a valid replacement mapped at the same address.


## November 2 I/O and fault-boundary corrections

On the current CPU0-owned execution model, kernel user copies validate and
access each bounded chunk under the same IRQ exclusion. The checked pipe,
PTY and network transfer paths revalidate payload/output mappings and descriptor
identity after blocking, before consuming queued data. Refused reads retain
queued data (and pipe rights); writes retain their established partial-progress
semantics. Network sends use owned snapshots while waiting. Console input can
be consumed before a failed final output copy. This does not promise arbitrary
concurrent mutation of libc-owned objects or future SMP safety.

Selected synchronous faults from ring 3 terminate the affected process through
normal exit/retirement: invalid instructions report `SIGILL`, arithmetic faults
`SIGFPE`, and unresolvable page or protection faults `SIGSEGV`. A faulted worker also
terminates the process when its initial thread has already called
`pthread_exit`. These are fatal status reports, not synchronous signal-handler
frames; adding `SIGILL`/`SIGFPE` constants does not add their cooperative libc
handler support. Kernel-context faults and exceptional machine failures still
halt. The ELF loader and user-range walker reject noncanonical ranges before
entry or copying. See the [kernel audit](audit-kernel-2026-11-02.md) for the
specific regressions and verification limits.

The shell's signed 64-bit arithmetic expansion reports overflow as an expansion
error (command status 2), including out-of-range numeric variables and division
or remainder of the minimum value by minus one. Direct minimum-value literals
and formatting work. Logical `&&`/`||` parse skipped branches without evaluating
them, so skipped division errors do not fail; malformed syntax still does.
The shell remains a bounded parser rather than a complete POSIX shell.

## Shared regular-file mappings

Create or resize the file before mapping it. Use a page-aligned offset,
a nonzero length within the file and a readable descriptor. Writable
shared views require a read/write descriptor, including upgrades through
`mprotect`. The mapping retains the live file after close. Overlapping
views, inherited mappings and positional I/O access the same bytes.
`MAP_PRIVATE` views retain their own copies.

Use `ftruncate`, `pwrite` or `write` to extend a file while views are
live. Existing views keep their lengths and offsets. Map the new
range separately to access it. The kernel rejects shrinking and
truncating opens while mapped. Release all views before shrinking.

Regular descriptor writes have no fixed 16 MiB ceiling. Large eligible
[exFAT files](filesystem-drivers.md#cached-exfat-descriptors) use a
bounded cache and can exceed RAM. Signed file offsets, process limits
and filesystem capacity still apply. Gaps read as zeroes and consume
disk space on writeback.

Eligible exFAT shared views reserve virtual space and fault in cache
pages on access. The 1.5 GiB process mmap arena must contain a contiguous
free range. Up to 2,048 mapping regions can be live, including splits for
partial protection changes and unmaps. A fault that cannot load or map
the page terminates the process with `SIGSEGV`. Descriptor I/O can report
a short count or an error instead. Ordinary scalar file reads and writes
with demand-mapped buffers stage up to 64 KiB at a time. Other syscall
interfaces can still require already accessible user pages.

Use `msync` with `MS_SYNC` or `fsync` to check persistence. Sync drains
dirty cache runs for the entire shared file, including changes made by
other processes. Even `MS_ASYNC` can block. Shared views on other backends
retain resident file backing and whole-file writeback. Removing an open
file or replacing a mapped target can require RAM for the entire file.
The kernel releases the backing on the last file or mapping reference.
Applications must coordinate concurrent writes and sync themselves.
