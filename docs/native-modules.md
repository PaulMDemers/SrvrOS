# Native modules for static SrvrOS applications

A statically linked x86-64 application can load **trusted shared objects**
with `dlopen`. Modules can call functions and share data across libraries.
Each module runs with the same authority as its host. Trust the entire
directory containing a module and its dependencies. The kernel still launches static
`ET_EXEC` programs. Loading a module does not require a new syscall, kernel
ELF interpreter, shared libc or library search path.

## First module

Use a writable project directory and a matched archive SDK with the native
`cc -shared` driver. For example, copy
[the module](../tools/test_dlfcn_module.c) and
[the test application](../tools/test_dlfcn_guest.c) to `/out/dltest` and run

```sh
cd /out/dltest
/fat/bin/cc -shared -o add.so test_dlfcn_module.c
/fat/bin/cc -o check test_dlfcn_guest.c
./check /out/dltest/add.so
```

Expect `DLFCN_SMOKE_OK`. The module exports `int srvr_add(int, int)`.
The host calls it with positive and negative arguments, checks error
consumption and repeated opens, then closes and reloads the module.
Keep the handle open for the full lifetime of each function pointer.

```c
#include <dlfcn.h>
#include <stdio.h>

int try_add(void) {
    void *h = dlopen("/out/dltest/add.so", RTLD_NOW | RTLD_LOCAL);
    if (!h) {
        perror("dlopen");
        return 1;
    }
    int (*add)(int, int) = (int (*)(int, int))dlsym(h, "srvr_add");
    int failed = !add || add(19, 23) != 42;
    if (dlclose(h)) return 1;
    return failed;
}
```

To test GNU Binutils, copy [the assembly module](../tools/test_dlfcn_module.s)
into the same directory. Build the optional devkit `binutils` profile and run

```sh
/devkit/sdk/bin/gas --64 -o add.o test_dlfcn_module.s
/devkit/sdk/bin/gld -shared --hash-style=sysv -z max-page-size=4096 -o asm.so add.o
./check /out/dltest/asm.so
```

This version reads a pointer initialized through an `R_X86_64_RELATIVE`
relocation and checks the zero-filled tail of a data segment.

## Link two libraries

Add [the client](../tools/test_dlfcn_client.c) to the directory. Build
one client with a dependency and another that expects an explicit
provider at runtime. Use the matched compiler and libc for these commands.

```sh
cd /out/dltest
/fat/bin/cc -shared -o add.so test_dlfcn_module.c
/fat/bin/cc -shared -o client.so test_dlfcn_client.c add.so
/fat/bin/cc -shared -o plugin.so test_dlfcn_client.c
/fat/bin/cc -o check test_dlfcn_guest.c
./check /out/dltest/add.so /out/dltest/client.so /out/dltest/plugin.so
```

Expect `DLFCN_IMPORTS_OK` and `DLFCN_SMOKE_OK`. The explicit `add.so` input
records a `DT_NEEDED` entry. Opening `client.so` also loads `add.so` from
the same directory. The application changes `srvr_bias` through a pointer
obtained from `dlsym` and observes the new result from `srvr_adjust`.
The check closes the direct handle to the provider while the client
continues using both imports.

The unlinked `plugin.so` has the same imports and no recorded provider.
It fails to load until the application opens `add.so` with
`RTLD_NOW | RTLD_GLOBAL`. A global open also promotes a local handle to
global visibility until its last direct close. Existing bindings retain
the provider. `dlsym(RTLD_DEFAULT, name)` searches the global handles
in promotion order and their declared dependencies. Keep an owning
handle open while using a pointer from this lookup.

### GNU compiler and linker

With the live GCC and Binutils packages, try the same sources in
`/out/dltest`. The GNU driver selects position-independent code for
source files in a shared link. Request `-fPIC` separately when creating
an object for later use in a shared link.

```sh
cd /out/dltest
export PATH=/out/local/bin:/fat/bin:/
gcc -fuse-ld=bfd -shared -o add.so test_dlfcn_module.c
gcc -fuse-ld=bfd -fPIC -c -o client.o test_dlfcn_client.c
gcc -fuse-ld=bfd -shared -o client.so client.o add.so
gcc -fuse-ld=bfd -shared -o plugin.so client.o
/fat/bin/cc -o check test_dlfcn_guest.c
./check /out/dltest/add.so /out/dltest/client.so /out/dltest/plugin.so
```

The expected markers match the TinyCC example. The two-boot
[guest probe](testing.md) accepts `PORTKIT_GNU_DISK` to copy a
guest-built GCC 4.2.4 C front end and GNU Binutils 2.24 from a
developer disk. It builds the driver, shared libraries and test
program inside SrvrOS and checks them again after reboot. This
uses the developer layout. The commands above use the live
package installation layout.

## Contract and limits

* Supply an absolute filename for a regular file and `RTLD_NOW`.
  `RTLD_LOCAL` is the default. Add `RTLD_GLOBAL` to make symbols
  available to later loads. `dlopen(NULL, ...)`, relative paths,
  lazy binding and other flags report `ENOSYS`.
* Dependencies use sibling basenames containing ASCII letters, digits,
  plus signs, dots, underscores and hyphens. A leading dot, a path
  separator, an RPATH or a RUNPATH is invalid. No environment or
  system directory search takes place. Missing siblings fail with
  `ENOENT` and cycles with `ELOOP`.
* A mutex protects the process table. Reopening the same path string adds
  a reference. Other spellings can create separate instances. A handle
  expires on its last direct close. Mappings remain while other modules
  need them. Hold a reference whenever another thread
  could close a handle while a call is in progress. The API is not
  async-signal-safe. `dlerror` consumes the calling thread's pending error
  and returns NULL when there is none. Diagnostics use one pthread key.
* The loader admits at most 16 simultaneous modules. Each file and its
  virtual extent measured from offset zero are limited to 4 MiB. Limits
  include 32 program headers, 256 dynamic entries, 16 `DT_NEEDED` entries,
  4096 dynamic symbols and 4096 explicit-addend relocations per file.
  The file is read into temporary
  memory. Available heap, frame and mapping budgets may be lower.
* Use little-endian ELF64 `ET_DYN` for x86-64 with nonoverlapping load
  pages, at most 4096-byte alignment, `PT_DYNAMIC` and a SysV hash table.
  Dynamic metadata uses program headers. The symbol count comes from
  `DT_HASH`. A GNU hash by itself is insufficient. A handle searches
  its own module first, then declared dependencies breadth-first in
  declaration order. The first default-visible global or weak definition
  wins. Functions must be in file-backed executable segments and data
  symbols must fit in loaded memory. Imports fall back to global lookup.
  All imports, including weak imports, must resolve at load time.
* The supported x86-64 relocations are `RELATIVE`, `GLOB_DAT`,
  `JUMP_SLOT` and `64` with explicit addends. Each destination must be
  an aligned writable slot outside the dynamic table. PLT calls bind
  eagerly. Absolute relocations can add an offset inside a data object.
  Function pointers, GOT and PLT slots require zero addends.
* There is no host executable lookup, dynamic TLS, constructor or
  destructor execution, symbol versioning, text relocation or executable
  stack. The `dladdr` and `dl_iterate_phdr` placeholders do not enumerate
  modules. Use PIC code that needs no implicit runtime helpers. A
  successful shared link alone cannot establish compatibility.
* The loader reserves a private anonymous span with `PROT_NONE`, enables
  writable non-executable pages only for load segments, copies the segments
  and applies relocations. It sets final read-only, RX or non-executable RW
  permissions and seals page-aligned GNU RELRO ranges before publishing the
  handle. Holes stay inaccessible. W^X applies to this loader's mappings
  during loading. This is separate from the kernel's general mapping policy.
  ELF notes, GNU properties and unwind metadata do not enable runtime
  services or additional CPU features.

## Host checks

On x86-64 Linux with a C compiler, GNU as, GNU ld and Python 3 run

```sh
python3 tools/test_dlfcn.py
python3 tools/test_dlfcn.py --cc build/ports/tinycc/host-cc
```

The second invocation needs a matched host cross-compiler and SDK with
`-shared` enabled. Optional `--gas` and `--gld` arguments accept absolute
paths to Linux-hosted GNU Binutils builds. The test links the SrvrOS
loader under separate names so Linux's own dynamic linker remains intact.
It runs the same smoke against assembly and C modules, checks transitive
imports, rejects malformed inputs and dependency cycles, injects permission
and unmap failures, checks W^X transitions and exercises concurrent use.
Look for `DLFCN_SMOKE_OK`, `DLFCN_IMPORTS_OK`, `DLFCN_HOST_OK` and,
with the optional compiler, `DLFCN_CROSS_OK`. Linux runs only the
host test application and the trusted, freestanding module functions.
Use the guest checks above for the SrvrOS runtime.
