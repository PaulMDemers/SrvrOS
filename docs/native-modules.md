# Native modules for static SrvrOS applications

A statically linked x86-64 application can load a **trusted, self-contained**
shared object with `dlopen`. A module runs with the same authority as its host.
Only use modules from sources you trust. The kernel still launches static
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

## Contract and limits

* Supply an absolute filename for a regular file and exactly
  `RTLD_NOW | RTLD_LOCAL`. The local flag is zero. Null handles for
  default lookup, `dlopen(NULL, ...)`, relative paths, lazy binding and
  global visibility remain unsupported. These requests report `ENOSYS`.
* A mutex protects the process table. Reopening the same path string adds
  a reference. Other spellings can create separate instances. The final
  `dlclose` releases the mapping. Hold a reference whenever another thread
  could close a handle while a call is in progress. The API is not
  async-signal-safe. `dlerror` consumes the calling thread's pending error
  and returns NULL when there is none. Diagnostics use one pthread key.
* The loader admits at most 16 simultaneous modules. Each file and its
  virtual extent measured from offset zero are limited to 4 MiB. Limits
  include 32 program headers, 256 dynamic entries, 4096 dynamic symbols
  and 4096 explicit-addend relocations. The file is read into temporary
  memory. Available heap, frame and mapping budgets may be lower.
* Use little-endian ELF64 `ET_DYN` for x86-64 with nonoverlapping load
  pages, at most 4096-byte alignment, `PT_DYNAMIC` and a SysV hash table.
  Dynamic metadata uses program headers. The symbol count comes from
  `DT_HASH`. A GNU hash by itself is insufficient. Only defined,
  default-visible global or weak function symbols in file-backed executable
  segments are available through `dlsym`. Lookup is linear. The existing
  `dladdr` and `dl_iterate_phdr` placeholders do not enumerate modules.
* There is no dependency resolution, host symbol lookup, dynamic TLS,
  constructor or destructor execution, PLT binding, symbol versioning,
  text relocation or executable stack. The only supported relocation
  writes a module-local address to an aligned writable slot, with a zero
  symbol index. Use simple PIC code that needs no runtime helpers. A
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
It runs the same smoke against assembly and C modules, rejects malformed
ELF inputs, injects permission and unmap failures, checks W^X transitions
and exercises concurrent use. Look for `DLFCN_SMOKE_OK`, `DLFCN_HOST_OK`
and, with the optional compiler, `DLFCN_CROSS_OK`. Linux runs only the
host test application and the trusted, freestanding module functions.
Use the guest checks above for the SrvrOS runtime.
