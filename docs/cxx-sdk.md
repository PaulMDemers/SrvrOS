# C++20 SDK for x86-64 SrvrOS

From the matched SrvrOS root on Linux, run the following after the
[normal setup](development.md). Zig 0.15.2 provides the compiler and the
LLVM sources. Two jobs fit the development MacBook Air. The test also needs
QEMU and the dependencies of the standard ISO.

```sh
make -j2 srvros-cxx-sdk
make -j2 test-cxx-sdk
make -j2 test-cxx-dynamic DL_FLAGS=--kvm
make -j2 test-node-cli
```

## Compile an application

`make srvros-cxx-sdk` extends the base sysroot with `lib/libc++.a`,
`lib/libc++abi.a`, `lib/libunwind.a`, the executable's ABI exports and
four compiler and linker response files. All response files use
paths relative to the SrvrOS root. They reference the matched toolchain and
port headers. Keep those directories with the SDK.

```sh
sdk=build/sysroot/srvros
zig=build/tooling/zig/zig
"$zig" c++ @"$sdk/cxx.rsp" -O2 -c app.cc -o build/app.o
"$zig" ld.lld build/app.o @"$sdk/cxx-link.rsp" -o build/app.elf
```

Use ordinary `int main()` or `int main(int, char**)`. Hosted C++ language
semantics give main the required linkage. The freestanding target, explicit
include paths, static linker script, startup object and archives select
SrvrOS. Pass application objects before the link response file. This selects
libc++ allocation functions with new-handler support. The separate
`cxx_alloc.cc` member supplies a fallback for freestanding programs that
only link libsrvros.

The [recipe](../ports/srvros/libcxx/sdk.mk) lists the exact translation
units. The profile uses libc++ ABI version 1, namespace `std::__1`, pthreads,
RTTI and C++ exceptions. LLVM libc++abi provides the Itanium exception
ABI and LLVM libunwind walks x86-64 DWARF frames. The application and
its libraries share a single runtime. Node and V8 still compile their
own objects with exceptions disabled. Catch exceptions inside addons. Do not
mix objects built with the old Node shims or the private browser experiments
with SDK objects. Regenerate the SDK after changing the toolchain. The base
sysroot rebuild replaces its directory, so build the C++ target last or as
a dependency of your program.

## Shared C++ libraries

Build the [example](../tools/dl/build.mk) with `make cxx-dynamic-probes`.
The equivalent compile and link commands below assume the SDK and shell
variables above. Put the executable and library in the same guest directory.

```sh
"$zig" c++ @"$sdk/cxx.rsp" -fPIC -O1 -c tools/dl/quote.cc -o build/quote.o
"$zig" ld.lld @"$sdk/cxx-shared.rsp" -soname libquote.so build/quote.o -o build/libquote.so
"$zig" c++ @"$sdk/cxx.rsp" -fPIC -O1 -c tools/dl/cxx_start.cc -o build/client.o
"$zig" ld.lld build/client.o @"$sdk/cxx-dynamic-link.rsp" \
  --export-dynamic-symbol=quote_event --export-dynamic-symbol=quote_sequence \
  -rpath '$ORIGIN' build/libquote.so -o build/client
```

Use `cxx-link.rsp` for static executables that load plugins at runtime.
Use `cxx-dynamic-link.rsp` when the executable has link-time dependencies.
Both expose the [SDK C++ symbols](../ports/srvros/libcxx/exports.c).
Compile shared objects with `-fPIC` after `cxx.rsp` and link with
`cxx-shared.rsp`. Leave the runtime imports for the host to resolve.
Check additional imports against the host's exports. The SDK exports a
subset of libc++ and libc++abi. Keep `--eh-frame-hdr` and unwind tables
on each image involved in a throw. See [loader lifetime](dynamic-linking.md#lookup-and-lifetime)
for thread-local storage and unload rules.

## Audit and changes

| Area | Initial state | Shared SDK |
| --- | --- | --- |
| Threading | The browser port had working pthread-backed libc++. Node used empty locks and condition waits. | Node and SDK clients use the real libc++ pthread backend. |
| C++ ABI | The OS already implemented static initialization guards and ELF TLS. RTTI was a separate experiment and demangling always failed. | Keep OS guards, startup and teardown. Link upstream libc++abi casts, type information, termination handlers and demangler. |
| Lifetime | A pthread key drained C++ TLS in key order, so thread-exit notifications could fire early. C++ global registrations stopped at 128. | Drain TLS before key destructors and normal exit handlers. Remove each heap-backed finalizer before calling it outside the lock. |
| Allocation | A 32-slot side table tracked aligned allocations. Size queries and resizing could miss a displaced pointer. | Track the displacement in each block and use the remaining payload size for queries and copies. |
| Library | Node compiled three private support objects. Filesystem and threading used separate configurations. | One configuration for containers, synchronization, clocks, futures, streams, regex, numeric conversions and filesystem code. |

## Guest checks and limits

[The harness](../tools/cxx_sdk_smoke.py) runs the probes on a disposable
Q35 disk overlay. Each command must emit its own ordered markers and a
matching monitor PID and exit status. The two intentional failures exercise
a bad reference cast and worker exhaustion. They must report an uncaught
`std::bad_cast` and `std::system_error` respectively and terminate with
status 134. A final successful threaded run checks recovery.

The libc probe keeps 9,000 small allocations live at once. It frees
alternating blocks, checks the survivors, then frees them in reverse
order and verifies that a large allocation reuses the heap. This covers
the OpenSSL startup regression caused by a fixed 8,192-block traversal
limit. The allocator checks that links advance within the heap and
merges adjacent free blocks without scanning the entire list again.

The [SDK probe](../ports/srvros/libcxx/sdk_guest.cc) checks 300 finalizers,
96 simultaneous aligned objects, aligned resizing, allocation failure,
demangling, atomic wait/notify, condition-variable notification and future
readiness at thread exit, shared and recursive locks, clocks, floating-point
conversion and a string stream. Existing fixtures cover contention, once,
guard retry, destructor order, RTTI, algorithms, basic C and C++ startup,
and copy, rename, iteration and removal on writable exFAT.

`test-cxx-dynamic` checks nested rethrows, `exception_ptr`, RAII,
`vector::at`, caught worker exhaustion and successful thread creation
after recovery. It exercises [runtime loading](../tools/dl/exceptions.cc)
and [startup linking](../tools/dl/cxx_start.cc), including cross-library
catches, thread-local state, deferred unload, reload and destruction order.
The status 134 tests above intentionally leave exceptions uncaught.

The kernel allows sixteen additional user threads per process.
`PTHREAD_THREADS_MAX` and `sysconf(_SC_THREAD_THREADS_MAX)` include the
initial thread and report 17.
[Heap and pthread stack pages](posix-supported-profile.md#private-memory)
are committed on demand. SDK-owned pthread stacks have an additional
inaccessible lower page by default. Heap capacity, worker count and
the static TLS template remain bounded.
C++ finalizers run on normal exit. Forced termination and `_exit` skip
cleanup. These tests do not qualify all locales or
filesystem operations, full libc++ conformance, SMP, native hardware or V8.

## V8 integration additions

The [V8 build](node-port.md#linux-v8-cross-build-m2) uses libc++ regex,
`sysconf(_SC_PHYS_PAGES)` and `sem_timedwait`. The latter uses absolute
realtime deadlines and the existing interruptible yield loop. The SDK
now uses LP64 format macros for 64-bit and maximum-width integers.
The SDK guest tests cover the page count, immediate acquisition, expired
and invalid deadlines, a worker posting a semaphore and regex matching.

## M1 verification record

On the Linux checkout with local changes based on SrvrOS
`833cdd65224c33bfea90968fca85448f8ed33cca` and SrvrPorts
`d1868d11259b5c72c0c93de617ab3ff37a00906a`, Zig 0.15.2 and QEMU 10.2.1
passed all 12 SDK guest cases, including both intentional aborts and the
final recovery run. The host synchronization contracts also passed.

The separate `make libc-audit` check still fails. Rebuilding the original
runtime objects from the OS base revision and repeating the audit produced
the same 37 entries. The separate desktop runtime objects export 29 of them.
The other eight are header macros and language constructs such as
`_Static_assert`, `if` and `va_start` misidentified by the declaration scanner.
