# Persistent developer disk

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

The December 22 build leaves about 461 MiB free. The current exFAT
driver also limits the number of files to 8,192 per volume. With
7,093 files installed, allow for roughly 1,100 more files, including
compiler outputs, temporary files and Git objects.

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
| `python3` | Compile the static CPython interpreter and run a file and JSON test. |
| `byacc awk lua jq sqlite` | Generate the awk parser with the rebuilt byacc, run script samples and reopen a database. |
| `dash m4 flex bison` | Exercise shell control flow, macros and generated scanner and parser code. |
| `dash m4 perl autoconf automake` | Build miniperl and static extensions from C, then exercise the Autotools scripts. |
| `pkgconf python3 samurai meson` | Query package metadata, run Ninja build files with samu and generate a Meson demo. |
| `gcc` | Compile and run optimized C and C++ examples, then rebuild the archiver and ELF tools. |
| `ninja` | Build upstream Ninja with GCC and uClibc++ and exercise cleaning and rebuilding a C program. |
| `cmake` | Build the CMake 2.8 bootstrap with GCC and use Unix Makefiles on a demo project. |
| `gdb` | Inspect a C object's symbols, disassemble a function and evaluate an expression. Live process debugging is unavailable. |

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

The initial volume includes release sources, target configuration and
some generated C files. These include the [GCC backend tables](../ports/srvros/gcc/PORT.md)
and four [Perl XS translation units](../ports/srvros/perl/PORT.md).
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

## Developer library and compiler limits

The developer libc uses free lists grouped by size. The small system heap
has a fixed 8,192-block traversal limit. Miniperl's extension generator and
Byacc with the awk grammar exceed it. The host regression allocates 40,000
live blocks, releases them out of order and checks that their space can be
reused. Both allocators still depend on the process address space.

For configure scripts that open `/dev/null`, the developer library supplies
an empty input pipe or a new, unlinked output file on the developer volume.
This gives redirected commands real descriptors. Output uses temporary
disk space and is subject to file-size limits. The adapter only covers
the exact path and the developer runtime.

The kernel's regular write buffer is limited to 16 MiB. The development
compiler uses append streams for large ELF links. The linker produces a
private temporary file and only publishes it after a successful close.
