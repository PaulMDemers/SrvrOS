# Third-party materials

The root [MIT license](LICENSE) applies to original SrvrOS code. It does not
replace the notices carried by upstream components, fonts, bootloader or host
tools. Keep those notices with redistributions. This index points to the
licenses in the checked-out sources; initialize submodules before inspecting
submodule files.

| Component | Location / notice | Role |
| --- | --- | --- |
| Vue, Vite Vue plugin and VS Code HTML, CSS and JSON language services | [Locked npm graph](userspace/code/web/package-lock.json) and [staging](tools/node_code_web.py), dependency notices in `/vol/code/web-licenses.txt` | Srvr Code web language services and optional Vue workspace |
| ws 8.19.0 | [Pinned registry client](tools/node_code_debug.py), MIT license staged at `/vol/code/ws/LICENSE` | Optional WebSocket transport for Srvr Code browser debugging |
| Intel Broadwell context layout | [MIT notice and adaptation](kernel/diagnostics/intel_bdw_bcs_context.c) | Private CPU context register layout cross-checked against Intel Linux v6.12 `intel_lrc.c` |
| musl float math | [MIT and Sun notices, pinned-source adaptation](userspace/lib/src/posix_math_hyperbolic.c) | `tanhf` and `expm1f` SDK support for ICU; algorithms from Zig 0.15.2 musl |
| musl JSC math supplement | [musl copyright](ports/srvros/libm/COPYRIGHT.musl), [Sun/Arm notice and port](ports/srvros/libm/PORT.md) | Experimental prefixed math closure using Zig 0.15.2 musl sources |
| ICU4C | [pinned source/data and license contract](ports/srvros/icu/PORT.md) | Experimental static Unicode/i18n prerequisite; upstream Unicode license retained in the install |
| LLVM libc++ / libc++abi | [port and license notes](ports/srvros/libcxx/PORT.md) | Pinned Zig 0.15.2 threading and RTTI subsets; Apache-2.0 with LLVM exception |
| uACPI | [MIT notice](ports/upstream/uacpi/LICENSE), [port notes](ports/srvros/uacpi/PORT.md) | Restricted probe and separate VM runtime |
| zlib / minizip | [zlib notice](ports/upstream/zlib/LICENSE), [minizip notice](ports/upstream/zlib/contrib/minizip/LICENSE.Info-Zip) and source headers | Compression and archive tools |
| Lua | [notice in lua.h](ports/upstream/lua/lua.h) | Lua source port |
| cJSON | [MIT notice](ports/upstream/cjson/LICENSE) | JSON source port |
| inih | [BSD notice](ports/upstream/inih/LICENSE.txt) | Configuration parser |
| linenoise | [BSD notice](ports/upstream/linenoise/LICENSE) | Line-editing source/adapter |
| libuv | [license](ports/upstream/libuv/LICENSE), [additional notices](ports/upstream/libuv/LICENSE-extra) | Selected port and compatibility work |
| SQLite | [source notice](ports/upstream/sqlite/sqlite3.h), [provenance](ports/upstream/sqlite/README.srvros) | SQLite port; upstream copyright disclaimer in source |
| Limine 11.4.1 | [BSD notice](ports/upstream/limine/COPYING), [protocol header](ports/upstream/limine/limine.h), [source port](ports/srvros/limine/PORT.md) | Guest-built BIOS and x86-64 UEFI CD loaders, with limlz notices in the compressor and decompressor sources |
| PicoEFI | [Notices](ports/upstream/picoefi/COPYING), [source pin](ports/srvros/limine/PORT.md) | EFI headers for the guest-built Limine loader |
| NASM 2.10.09 | [BSD notice](ports/upstream/nasm/LICENSE), [port notes](ports/srvros/limine/PORT.md) | Guest assembler for both Limine builds |
| Git | [Notice](ports/upstream/git/COPYING), [port notes](ports/srvros/git/PORT.md) | Local history and an optional Smart HTTPS client |
| Mbed TLS 3.6.8 | [Source and license](ports/upstream/mbedtls/README.srvros), [port notes](ports/srvros/mbedtls/PORT.md) | Client TLS and certificate validation |
| libcurl 8.24.0 | [Notice](ports/upstream/curl/COPYING), [port notes](ports/srvros/curl/PORT.md) | HTTP/1.1 transport for the HTTPS developer disk |
| GNU nano | [Notice](ports/upstream/nano/COPYING), [port notes](ports/srvros/nano/PORT.md) | Terminal editor on the developer disk |
| CPython | [Notice](ports/upstream/python3/LICENSE), [port notes](ports/srvros/python3/PORT.md) | Python interpreter on the developer disk |
| Dash | [Notice](ports/upstream/dash/COPYING), [port notes](ports/srvros/dash/PORT.md) | Script interpreter on the developer disk |
| GNU M4 | [Notice](ports/upstream/m4/COPYING), [port notes](ports/srvros/m4/PORT.md) | Macro processor on the developer disk |
| Flex | [Notice](ports/upstream/flex/COPYING), [port notes](ports/srvros/flex/PORT.md) | Scanner generator on the developer disk |
| GNU Bison | [Notice](ports/upstream/bison/COPYING), [port notes](ports/srvros/bison/PORT.md) | Parser generator on the developer disk |
| Perl | [Notice](ports/upstream/perl/Artistic), [port notes](ports/srvros/perl/PORT.md) | Static Perl and miniperl on the developer disk |
| GNU sed 4.1.5 | [Notice](ports/upstream/sed/COPYING-4.1.5), [port notes](ports/srvros/sed/PORT.md) | Multiline scripts used by Autotools |
| GNU Autoconf | [Notice](ports/upstream/autoconf/COPYING), [port notes](ports/srvros/autoconf/PORT.md) | Configure script generation on the developer disk |
| GNU Automake | [Notice](ports/upstream/automake/COPYING), [port notes](ports/srvros/automake/PORT.md) | Makefile generation on the developer disk |
| pkgconf | [Notice](ports/upstream/pkgconf/COPYING), [port notes](ports/srvros/pkgconf/PORT.md) | Package metadata on the developer disk |
| Ninja 1.7.2 | [Release and notices](ports/upstream/ninja/), [port notes](ports/srvros/ninja/PORT.md) | Native C++ build executor |
| CMake 2.8.12.2 | [Notice](ports/upstream/cmake/Copyright.txt), [KWSys](ports/upstream/cmake/KWSys-Copyright.txt), [port notes](ports/srvros/cmake/PORT.md) | Bootstrap generator for Unix Makefiles |
| Samurai | [Notice](ports/upstream/samurai/LICENSE), [port notes](ports/srvros/samurai/PORT.md) | Ninja build files on the developer disk |
| Meson | [Notice](ports/upstream/meson/COPYING), [port notes](ports/srvros/meson/PORT.md) | Project configuration on the developer disk |
| GNU GDB | [Notices](ports/upstream/gdb/), [port notes](ports/srvros/gdb/PORT.md) | Offline inspection of local ELF files |
| uClibc++ | [Notices](ports/upstream/uclibcxx/), [port notes](ports/srvros/uclibcxx/PORT.md) | Static C++98 library profile |
| GCC 4.2.4 | [Source archives with license files](ports/upstream/gcc/), [port notes](ports/srvros/gcc/PORT.md) | Optional x86-64 C and C++ front ends |
| GNU Make 4.4.1 | [GPLv3](ports/upstream/gmake/COPYING), [port notes](ports/srvros/gmake/PORT.md) | Self-hosting build tool |
| TinyCC | [LGPL-2.1](ports/upstream/tinycc/COPYING), [source and port notes](ports/srvros/tinycc/PORT.md) | Optional native C compiler and SDK helpers |
| Berkeley Yacc | [upstream statement](ports/upstream/byacc/LICENSE) | Parser generator; upstream public-domain statement |
| stb_image | [provenance and local patch](ports/upstream/stb/README.srvros.md), [license in source](ports/upstream/stb/stb_image.h) | PNG/JPEG/BMP worker; MIT option |
| DejaVu fonts | [license](userspace/lib/assets/fonts/LICENSE-DejaVu.txt), [font provenance](userspace/lib/assets/fonts/README.md) | Native desktop and terminal fonts |
| Monocypher 4.0.3 | [BSD-2-Clause and CC0 notices](userspace/localauth/vendor/LICENCE.md), [pinned source](userspace/localauth/vendor/README.md) | Argon2id for local console sign-in and [Ed25519 for packages](userspace/srvpkg/vendor/README.md) |
| Node.js | [upstream license and bundled notices](ports/upstream/node/LICENSE), [recovery status](docs/development.md#node-port-recovery) | Optional incomplete runtime port, not part of the default build |

Submodule identities are pinned by Git; downloaded boot/build tool identities
are pinned in the Makefile. Limine binaries carry their own BSD-style notice in
the downloaded tree under `build/limine-binary/`. Zig, QEMU, OVMF, Python/Pillow
and other host tools retain their own distribution terms and are not relicensed
by SrvrOS. A source checkout and a redistributable binary bundle are different
artifacts: include the applicable original notices when preparing a binary release.

The [screenshot gallery](docs/screenshots.md) uses native guest captures,
synthetic documents and a generated color fixture. Decoder test images also have
[local provenance](tools/fixtures/images/README.md). Hardware inventories, personal
photographs, firmware dumps and credentials are not public documentation assets.
