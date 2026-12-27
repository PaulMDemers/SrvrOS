# Persistent developer disk

For the experimental single-drive setup with persistent tools and alternating
system slots, see the [developer USB guide](developer-usb.md).

Pair a UEFI [self-hosting image](selfhost.md) containing `/fat/bin/ar`
and `/fat/bin/gmake` with one writable exFAT volume. The OS image
is read-only. The additional drive holds editable sources, guest-built
programs and data across sessions. Always use trusted source material.
The local Git bootstrap targets small disposable projects. Keep it away
from untrusted repositories and configuration.

For HTTPS clone, fetch, pull and push, use `/fat/bin/git` on the
[self-hosted image](git-https.md#building-srvros-from-github) with networking
and entropy enabled. The [Git HTTPS developer disk](git-https.md)
also provides the network client and development libraries.
Its launcher enables networking and virtio entropy on a separate copy of
the full toolchain. The original disk and launch commands below stay offline.

For installing selected ports from the live system's Git checkouts,
see [Building native packages](../tools/portkit/README.md). That workflow
keeps the installed programs and their receipts under `/out/local`.

## Use the complete toolchain

The `all` profile fits the 24 packages on one 1 GiB disk. All programs
share `/devkit/sdk/bin` and the same SDK. The local working copy lives
in `.local/devkit` outside the build directory. Run the following
command from the host's SrvrOS checkout. Omit `SELFHOST_KVM=1` on hosts
without KVM.

```sh
tools/host-env.sh make run-devkit-all SELFHOST_KVM=1
```

At the SrvrOS monitor, mount the single virtio device. Confirm the
mount reports `mode=rw` before starting the desktop.

```text
mount exfat virtio0 /devkit
run /fat/bin/deskd
```

Open Terminal and source the environment in each new shell. This puts
developer commands first on PATH. It sets the C compiler to the developer
TinyCC, the C++ compiler to G++ and MAKE to GNU Make. Use `gcc` for
optimized C, `gmake` for GNU Make and `make` for the bootstrap make.

```sh
source /devkit/sdk/env.sh
mkdir -p /devkit/projects
cd /devkit/projects
git --version
python3 -V
gcc -O2 -o sample /devkit/sdk/gcc/probe.c
./sample
```

Expect `GCC_NATIVE_42`. Keep your own files under `/devkit/projects`.
The OS and its `/build` volume are volatile. Exit the desktop and run
`fsck /devkit` and `sync` at the monitor before shutdown. Subsequent
launches reuse the working copy. Keep a backup when the VM is stopped.
The launcher disables networking.

The December 22 build leaves about 461 MiB free. That kernel has
an 8,192-file limit per exFAT volume and the kit installs 7,093 files.
New kernels share a 32,768-node VFS pool across all mounted trees,
including files, directories, boot files and transient sidecar nodes.
Allow for source checkouts, Git objects, compiler output and space for
the next metadata update. Larger workspaces may exceed the mount
limits of older kernels. Back them up before changing boot images.

### Prepare a new working copy

The local test uses the [December 22 UEFI image](machines/macbookair6-1.md).
Verify the saved test inputs and installed image with
`(cd build/review && sha256sum -c devkit-all/SHA256SUMS)`. The working
copy will change as soon as you use it.
On a fresh checkout, first create an archive-capable USB image with
`make smoke-selfhost-usb` and use its `build/review/selfhost-usb/srvros.img`
in place of the local image below. Run the full smoke test to obtain
`build/review/devkit-all/work.exfat`. To prepare the launcher, copy the
files once. The new directory must be empty. Never overwrite a working
volume to update the OS.

```sh
mkdir -p .local
mkdir .local/devkit &&
  cp build/review/phase-stable/srvros.img .local/devkit/srvros.img &&
  cp build/review/devkit-all/work.exfat .local/devkit/work.exfat
```

### Starting from sources

To compile inside SrvrOS yourself, use a fresh volume. A source-only copy
is available at `build/review/devkit-sources/all.exfat`. To regenerate it
from the matched OS and Ports checkouts, run the following commands.

```sh
export SELFHOST_USB_IMG=build/review/phase-stable/srvros.img
tools/host-env.sh make devkit-sources DEVKIT_TOOLS=all
tools/host-env.sh make run-devkit SELFHOST_KVM=1
```

The generator creates a new volume and refuses to overwrite an existing one. Set
`DEVKIT_VOLUME` to select another file for either command. To limit the
stage, pass a space-separated list such as `DEVKIT_TOOLS="git nano"`.
Missing prerequisites are automatically included. The default file is `build/devkit.exfat`.
Move any work you want to preserve outside build before cleaning it.

At the SrvrOS monitor, on a new source disk, run the following commands.

```text
mount exfat virtio0 /devkit
run /fat/bin/sh /devkit/sdk/build.sh
fsck /devkit
sync
```

The first script builds a private compiler, updates selected members of
the SDK's libc with the native archiver and then runs each port's build
and installation script. To work on one tool at a time, first run
`run /fat/bin/sh /devkit/sdk/compiler.sh`, then a script such as
`run /fat/bin/sh /devkit/sdk/nano/test.sh`. Tests that create a project
or database expect a fresh directory. Installed programs live in
`/devkit/sdk/bin`. Use absolute paths at the monitor.

On another boot mount the same drive at `/devkit` and run
`run /fat/bin/sh /devkit/sdk/reopen.sh` to check the test repository
after a successful Git smoke run.

## Automated checks

Run the following command with a fresh evidence directory.

```sh
tools/host-env.sh make smoke-devkit SELFHOST_KVM=1 DEVKIT_TOOLS=all \
  SELFHOST_USB_IMG=build/review/phase-stable/srvros.img \
  DEVKIT_EVIDENCE=build/review/devkit-all
```

The full test prepares a fresh disposable volume, boots the selected USB image with networking disabled,
runs the tool checks, reboots and verifies the installed programs.
To test an existing source volume, pass its path as `--sources` to
`python3 tools/devkit_smoke.py IMAGE EVIDENCE`. To try a previous smoke run's installed tools on a new
OS image, use a fresh evidence directory and supply the old work disk.

```sh
python3 tools/devkit_smoke.py build/review/phase-stable/srvros.img \
  build/review/recheck-all --installed build/review/devkit-all/work.exfat \
  --tools all --kvm
```

Use the same tool selection used when staging. Both checks use a private
copy. The installed check reopens Git history when present, verifies static
archives and installed binaries, and runs a selection of the installed
programs. GCC and G++ compile and run new executables on that boot. Use
`DEVKIT_EVIDENCE` to choose a new evidence directory. The default is
`build/review/devkit`. Logs from the two boots are separate. See each
port's manifest for its supported options and omissions.

## Selecting programs

| Tools requested with DEVKIT_TOOLS | Expected work |
| --- | --- |
| `all` | Combine the default tools, GDB and the C++ suite on one 1 GiB volume. |
| `git nano` | Build the editor and local version control, edit a file through a PTY and merge local branches. |
| `python3` | Build CPython with static zlib and SQLite support, then check compression and database persistence. |
| `byacc awk lua jq sqlite` | Generate the awk parser with the rebuilt byacc, run script samples and reopen a database. |
| `dash m4 flex bison` | Exercise shell control flow, macros and generated scanner and parser code. |
| `dash m4 perl autoconf automake` | Build miniperl and static extensions from C, then exercise the Autotools scripts. |
| `pkgconf python3 samurai meson` | Query package metadata, run Ninja build files with samu and generate a Meson demo. |
| `gcc` | Compile and run optimized C and C++ examples, then rebuild the archiver and ELF tools. |
| `ninja` | Build upstream Ninja with GCC and uClibc++ and exercise cleaning and rebuilding a C program. |
| `cmake` | Build the CMake 2.8 bootstrap with GCC and use Unix Makefiles on a demo project. |
| `gdb` | Inspect a C object's symbols, disassemble a function and evaluate an expression. Live process debugging is unavailable. |

### Additional releases

The `all` selection uses bundled sources only. Use
`DEVKIT_TOOLS="all bash bsdtar binutils mpc"` to add six packages.
MPC brings in MPFR and GMP. Each optional port expects its original
release archive on the host when staging. Set the absolute paths in
`SRVROS_BASH_ARCHIVE`, `SRVROS_BSDTAR_ARCHIVE`, `SRVROS_BINUTILS_ARCHIVE`,
`SRVROS_GMP_ARCHIVE`, `SRVROS_MPFR_ARCHIVE` and `SRVROS_MPC_ARCHIVE`.
The [catalog](../ports/srvros/portkit/catalog.h) lists filenames and digests.
Use a new kernel with the larger VFS and shell argument limits.

Bash runs scripts, and bsdtar creates and reads compressed archives.
Selecting both GCC and Binutils enables `gcc -fuse-ld=bfd` and runs
a debug line check using `addr2line`. See the [native module guide](native-modules.md)
for the supported subset of shared linking.

### Disk sizing

GDB, GCC, Ninja and CMake are optional, large builds. For example, choose
`DEVKIT_TOOLS="ninja cmake"` on a fresh volume. This includes the GCC
and uClibc++ sources. A selection confined to the default suite, the
compiler suite or GDB uses 512 MiB. Mixing suites selects 1 GiB, doubles
the FAT and retains 16 KiB clusters.
The default suite installs 19 packages. Its Ninja-compatible executor is
`samu`. The C++ suite builds the separate `ninja` program.
Request `uclibcxx` to add the C++ library after GCC. Leave space for the
compiler's temporary and output files. GCC is an explicit choice because
of the space required for its intermediate objects. Its early C++ profile
is appropriate for small source probes. Check the port notes before using
it with applications that depend on the full standard library.

The system and developer compilers have different startup paths. The
live image uses `/fat/sdk`. The persistent compiler uses
`/devkit/sdk` for its copies of the libraries and current headers. It
also maps large compiler buffers separately and links developer programs
at 16 MiB so the existing ELF loader selects its higher stack location.

## Source inputs

The offline developer volume described here includes release sources,
target configuration and
some generated C files. These include the [GCC backend tables](../ports/srvros/gcc/PORT.md)
and four [Perl XS translation units](../ports/srvros/perl/PORT.md).
The [live portkit recipe](../tools/portkit/README.md) generates GCC's
tables in SrvrOS from the release archives instead.
The four XS files serve as test fixtures. Guest-built miniperl regenerates
all four files, compares them byte-for-byte with the fixtures and builds
the extensions from the regenerated sources.
The volume contains no prebuilt target objects or executables.
The SDK runtime archives and startup object come from the initial
guest-built live system.

## Remounting the workspace

Keep the mount point at `/devkit`. The initial `.srvros/meta` file
assigns inode numbers starting at 268435457 to the root and every
visible file and directory. The default VFS allocator advances past
these numbers on import. This prevents the first workspace inode from
overlapping a new boot log inode if startup crosses a clock tick.
Use one such disk per session. Each image reserves the same range and
stores absolute paths. Before shutdown, check `fsck /devkit` and `sync`.
Confirm the next mount reports `mode=rw` before doing more work.

## Optional GNU tools

The default developer disk and `all` still use the bundled releases.
Request [Bash](../ports/srvros/bash/PORT.md) and
[Binutils](../ports/srvros/binutils/PORT.md) explicitly. These require
additional sources. Use the pinned local archives for an offline run.

```sh
export SRVROS_BASH_ARCHIVE=/absolute/path/bash-5.3.tar.gz
export SRVROS_BINUTILS_ARCHIVE=/absolute/path/binutils-2.24.tar.bz2
tools/host-env.sh make smoke-devkit SELFHOST_KVM=1 DEVKIT_TOOLS='bash binutils meson' \
  SELFHOST_USB_IMG=path/to/current/srvros.img DEVKIT_EVIDENCE=build/review/gnu-tools
```

Use a new evidence directory. Keep the archive paths absolute.
The installed commands include `bash`, `gas`, `gld`, `c++filt` and
`addr2line`. The system shell and SDK drivers retain their ordinary names.
The Bash test requires the kernel character device described below.
The compiler supports [single-object dependency files](../ports/srvros/tinycc/PORT.md#header-dependencies).
Use `cc -MMD -MF foo.d -c -o foo.o foo.c` and `-include foo.d` in GNU Make.

The optional numeric libraries form a dependency chain. Selecting `mpc`
also selects `mpfr` and `gmp`. Supply the verified archives described in
the [GMP](../ports/srvros/gmp/PORT.md), [MPFR](../ports/srvros/mpfr/PORT.md)
and [MPC](../ports/srvros/mpc/PORT.md) manifests using `SRVROS_GMP_ARCHIVE`,
`SRVROS_MPFR_ARCHIVE` and `SRVROS_MPC_ARCHIVE`. Headers and static archives
install into the developer SDK. Link with `-lmpc -lmpfr -lgmp` in that order.

The new system shell accepts up to 127 arguments after an external
command, including when using `exec`. The 256-byte input line, expanded
line and command environment limits still apply. Shell functions have
a separate, smaller parameter limit.

## Developer library and compiler limits

The developer libc uses free lists grouped by size. The small system heap
has a fixed 8,192-block traversal limit. Miniperl's extension generator and
Byacc with the awk grammar exceed it. The host regression allocates 40,000
live blocks, releases them out of order and checks that their space can be
reused. Both allocators still depend on the process address space.

The kernel provides `/dev/null` as a character device with mode `0666`.
Reads return EOF and writes discard their bytes without using disk space
or consuming the regular-file size budget. Shell redirects and configure
scripts can use it before mounting a developer volume. Descriptors survive
`dup2` and inheritance, with the usual close-on-exec rules.

For older boot images missing the device, the opt-in developer libc still
handles the exact path `/dev/null` with an empty input pipe or an unlinked
output file on the developer volume. That fallback uses temporary disk space
and remains subject to file-size limits. Rebuild statically linked programs
against the updated libc to pick up native device handling.

Large buffered files grow in page-backed kernel windows. Each window
has a stride based on installed RAM. Available frames and filesystem
capacity limit actual growth. Prefer streaming I/O for large sequential
outputs. Processes have a 4 GiB mmap arena above the executable and
stack area, with a separate 64 MiB TLS range. Sparse mappings can span
the arena without committing all the pages. The development
compiler uses append streams for large ELF links. The linker produces a
private temporary file and only publishes it after a successful close.
