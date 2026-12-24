# Dynamic linking on SrvrOS

The [SDK runtime](../userspace/lib/src/posix_dlfcn.c) loads trusted
x86-64 SrvrOS ELF shared objects. It serves two kinds of application.

* An ordinary static executable can load plugins with
  [dlfcn.h](../userspace/lib/include/dlfcn.h). Both the application and
  its libraries use the process's SDK runtime.
* An executable linked with `dynamic-link.rsp` also resolves link-time
  dependencies during startup. The kernel maps a fixed-address ET_EXEC
  image with its own loader, libc and static TLS. The optional
  [startup code](../userspace/lib/crt0.S) reads the mapped program headers,
  binds the executable and its libraries, then runs library constructors
  before the executable's init array and `main`. A missing dependency
  prints a diagnostic and exits 127.

The default static linker script and startup path remain available. This
profile does not use a separate PT_INTERP interpreter or support Linux
binaries, PIE executables or replacing libc with a shared runtime.

## Build and deploy

Use the pinned Zig toolchain from [development setup](development.md).
Run from the SrvrOS root. These commands build the same example used by
the [SDK checks](../tools/dl/build.mk).

```sh
make -j2 dynamic-probes
readelf -dW build/dynamic/startup
readelf -dW build/dynamic/libprices.so
```

Compile shared library sources and executable consumers with the SDK
include directory, `-target x86_64-freestanding-none` and `-fPIC`. Give
each library a SONAME so the executable records a guest library name.
For example, after compiling the objects above, the following commands
link the price library and the [application](../tools/dl/startup.c).

```sh
zig=build/tooling/zig/zig
out=build/dynamic
"$zig" ld.lld -m elf_x86_64 -shared -z now -z relro -z max-page-size=4096 \
  -soname libprices.so -rpath '$ORIGIN/lib' "$out/prices.o" "$out/libscale.so" \
  -o "$out/libprices.so"
"$zig" ld.lld @build/sysroot/srvros/dynamic-link.rsp \
  -rpath /fat/apps/invoice.app:/fat/apps/invoice.app/lib \
  --export-dynamic-symbol=record_event "$out/startup.o" \
  "$out/libprices.so" "$out/libscale.so" -o "$out/startup"
```

Install `startup` in `/fat/bin`, `libprices.so` in `/fat/apps/invoice.app`
and `libscale.so` in its `lib` subdirectory. Run `run /fat/bin/startup`.
The expected output is `startup: dependencies ready before main`.

## Lookup and lifetime

* Paths containing a slash use normal filesystem resolution. For a
  basename the loader reuses a matching loaded SONAME. A dependency
  then searches the requesting object's RUNPATH (RPATH if absent).
  Supported components are absolute directories and `$ORIGIN`, optionally
  followed by a subdirectory. Without either tag it tries the requesting
  object's directory. The final directories are `/fat/lib` and `/lib`.
  Use an explicit path for a plugin in the current directory.
* `RTLD_NOW` and `RTLD_LAZY` both bind eagerly. The default visibility is
  `RTLD_LOCAL`. Opening with `RTLD_GLOBAL` publishes the dependency group.
  `dlsym(handle, name)` searches that object and its dependencies breadth
  first. `RTLD_DEFAULT` and `dlopen(NULL, flags)` access the executable
  and global scope. Clear old errors with `dlerror()` before lookup and
  check it again afterward. Diagnostics are per-thread and consumed once.
* Static hosts may implement [srvros_dl_export](../userspace/lib/include/srvros/dl.h)
  to share selected functions or data. The SDK also provides the libc
  symbols listed in `main_symbol`, including thread creation and joining,
  directory streams, descriptor-relative filesystem calls, epoll, eventfd,
  `pipe2`, `posix_spawn`, `posix_spawnp`, spawn file actions (init, destroy,
  dup2 and close), `kill`, `waitpid`, `getuid`, `getpwuid_r`, `exit` and
  selected math functions. The [Oxlint bridge](../ports/srvros/oxlint/abi.c)
  uses the SDK's process and file action types across the Rust boundary. Libraries must use
  the SDK record layouts or translate them at the boundary. The [Rolldown adapter](../ports/srvros/rolldown/abi.c)
  demonstrates this for directory entries and file metadata. For startup-linked
  executables, use LLD's `--export-dynamic-symbol` for additional public
  definitions. `dladdr` reports the owning loaded image and, where
  available, a containing exported symbol. Ordinary static executables
  have no dynamic symbol table.
* Open handles keep the library, its dependencies and any providers
  reached through relocations alive. Close every successful open.
  Stop users of functions, callbacks and data before the final close.
  The loader drains each library's `__cxa_atexit` registrations before
  its ELF finalizers on unload. Normal exit also runs outstanding
  finalizers. A registered C++ thread destructor pins its library and
  providers through the end of the callback. A final `dlclose` can
  therefore return before the library is unmapped. Keep a handle alive
  for retained exception objects, pthread key callbacks and other
  references that the loader cannot track. Finish worker threads before
  process exit. Avoid constructing new thread-local objects with destructors
  from library finalizers during teardown.
  Pointers from `dlsym` and `dladdr` may become invalid after unload.
  Loader operations are serialized. Constructors and finalizers may
  look up symbols, but recursive open/close fails with `EBUSY`. Avoid
  waiting there for another thread that needs the loader.

## Supported ELF profile

Runtime metadata comes from PT_DYNAMIC, with SysV or GNU hash tables.
Section headers are optional. Supported x86-64 RELA relocations are
NONE, RELATIVE, 64, GLOB_DAT, JUMP_SLOT, DTPMOD64 and DTPOFF64. Undefined weak symbols can
resolve to zero. A failed group load discards the new mappings before
any constructors run. Shared object segments must be page-separated
with no writable executable segment. The loader applies final segment
permissions and whole-page GNU RELRO before calling local DT_INIT and
init arrays. It supports fini arrays and DT_FINI.

The process table holds 64 images including a startup-linked executable.
Each shared object may have 32 direct dependencies, 64 program headers,
262,144 dynamic symbols and up to 64 MiB each for file and mapped span.
Heap and mapping limits may be reached first. File snapshots and symbol
tables consume additional memory during loading.

The [C++ SDK](cxx-sdk.md#shared-c-libraries) emits PT_GNU_EH_FRAME.
`dl_iterate_phdr` exposes the main image and loaded libraries to
libunwind. PIC libraries can use general-dynamic and local-dynamic TLS.
`__tls_get_addr` and `dlsym` use the calling thread's copy of a symbol.
Each thread allocates aligned storage on first access to a library,
copies its relocated PT_TLS initializer and zeroes the remaining bytes.
The loader releases that storage after thread cleanup or on module
unload. Library references to TLS exported by a startup-linked executable
use the same kernel block as direct executable references. The kernel's
4 KiB static TLS template limit applies to the executable. Dynamic TLS uses heap memory. A failed allocation during
TLS access aborts the process.

Initial-exec and local-exec TLS in libraries, TLSDESC, symbol versioning,
IFUNC, text relocations, COPY and packed relocations remain outside this
profile. Use trusted
modules only. Loaded code runs with the application's privileges.

## Verification

Run the following tests separately. Omit the flags for software emulation.

```sh
make -j2 test-dynamic-link DL_FLAGS=--kvm
make -j2 test-node-dynamic NODE_APP_FLAGS=--kvm
make -j2 test-cxx-dynamic DL_FLAGS=--kvm
make -j2 test-node-exceptions NODE_APP_FLAGS=--kvm
```

The [C probe](../tools/dl/probe.c) checks malformed and unresolved
objects, missing dependencies, shared data, global promotion, symbol
provider lifetime, rollback, thread-local errors, unload and reopen.
A library without section headers exercises GNU hash. The startup
checks cover missing and successful dependencies. The Node test adds
the [invoice and database checks](node-port.md#sdk-dynamic-linking-m18).
