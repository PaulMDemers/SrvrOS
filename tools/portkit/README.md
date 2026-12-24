# Build ports in a running SrvrOS session

Start with a self-hosted USB image and the
[GitHub source checkouts](../../docs/git-https.md#building-srvros-from-github).
The checkout must match the boot image's SDK. Run in the live shell.
Use a fresh session with space in volatile `/build` and writable `/out`.
The current directory does not matter. No separate developer disk is needed.

```sh
sh /out/os/tools/portkit/build.sh single
export PATH=/build:/out/local/bin:/fat/bin:/
srvrports list
srvrports verify minigzip
srvrports build samurai
srvrports install minigzip
srvrports install nano
srvrports install sed
srvrports install dash
srvrports install lua
srvrports install sqlite
sqlite3 -batch -noheader /build/example.db 'select 6*7;'
srvrports install pkgconf
srvrports install samurai
srvrports install flex
export M4=/out/local/bin/m4
srvrports check flex
```

For the two-volume checkout, start with
`sh /devkit/os/tools/portkit/build.sh` instead. All other commands are the same.

The bootstrap compiles a private TinyCC driver from the image's own SDK
in `/build/portkit-bin`. The package manager puts this directory first
on the recipe PATH. The driver links applications above the ordinary
stack so the kernel selects the higher stack and leaves more heap
space for large programs. The system compiler stays at `/fat/bin/cc`.
These recipes use sources from the Git checkouts, including the Lua
and zlib submodules and One True Awk. Use the full `/out/local/bin/` path for a program
that also has a shell built-in or system version.
The bootstrap compiles [unpack](unpack/README.md) and the package driver
from C sources. `list` shows the supported recipes and prerequisites.
`verify` checks the upstream inputs. `build` creates a fresh directory
under `/build`, builds prerequisite packages first and runs the port
tests. Build trees remain until the live session ends. `install` runs
the same build and copies the declared outputs, licenses and SHA-256
receipts to `/out/local`. It checks existing installations before reuse.
Use `check` after reboot to verify file contents, including dependencies,
against the receipt and catalog version. Rebuild the driver in each session, or save it after a successful
installation with `cp /build/srvrports /out/local/bin/srvrports` followed
by `chmod 755 /out/local/bin/srvrports`. The saved driver can verify the
matching receipts without rebuilding. Building packages from archives
also requires the unpacker in `/build`.

Only run trusted recipes in a private checkout. Do not edit sources
concurrently. Digest verification detects changed files relative to the
compiled catalog or local receipt. It does not authenticate the checkout,
scripts or saved receipts. The installer refuses to overwrite existing
files. If an ordinary copy fails it attempts to remove that package's
new files. Completed dependencies remain installed. Power loss can leave
partial files without a receipt. Inspect the prefix and use a fresh
workspace or restore a known-good copy in that case. Upgrades and package
removal are outside this initial profile. Check `fsck /out` and `sync`
from the monitor before shutdown.

## Fetching optional releases

The [package catalog](../../ports/srvros/portkit/PORT.md) also lists
releases hosted outside the repositories. Use the live image with
`/fat/bin/curl`, a working clock, virtio entropy and networking. After
the bootstrap above, run the following from the shell.

```sh
dhcp
srvrports fetch bsdtar
srvrports fetch bash
srvrports fetch mpc
srvrports fetch binutils
srvrports fetch muon
srvrports install bsdtar
srvrports install bash
srvrports install mpc
srvrports install binutils
srvrports install muon
```

Each fetch follows prerequisites first. Only `fetch` accesses the network.
Downloads use HTTPS and the system CA bundle, and must match their
pinned SHA-256 before publication in `/out/distfiles`. A partial transfer,
timeout or receive error gets up to two fresh attempts. A certificate rejection
or digest mismatch stops the command. A pre-existing
cache entry with the wrong digest stops the command. Keep enough space
for all cached archives. For offline installation, place the original
release files there under the exact names from the catalog, then run
`srvrports verify PACKAGE`. Extraction uses per-port `live.files` lists.

The [Muon port](../../ports/srvros/muon/PORT.md) builds small C projects
from Meson files using Samurai. The [Binutils port](../../ports/srvros/binutils/PORT.md)
provides the assembler, static linker and two debugging utilities.
The math libraries install under `/out/local`. Build a client with
`cc -I/out/local/include -L/out/local/lib -o client client.c -lmpc -lmpfr -lgmp`.
The new image runs the CLI with the active system trust bundle. If a
release host is unavailable, already cached releases and the bundled
recipes remain usable.

## Development tools

The matching [catalog](../../ports/srvros/portkit/PORT.md) contains 33
packages. Pick a group for the current session. Each command builds
prerequisites first and validates the declared products. When several
roots need the same prerequisite, put them on one command line to build
it once. For example, this installs the parser and filter tools.

```sh
srvrports install awk jq bison
srvrports check awk jq bison
awk 'BEGIN {print 6*7}'
jq -M -n '6*7'
```

| Command | What it builds |
| --- | --- |
| `srvrports install meson` | Python with SQLite and zlib, Samurai and Meson |
| `srvrports install automake` | Dash, sed, Perl, M4, Byacc, Awk, Autoconf and Automake |
| `srvrports install git` | An independent build of Git with HTTPS |
| `srvrports install gdb` | GDB for ELF, symbol and disassembly inspection |
| `srvrports install gcc` | Python, Awk, native GCC generators and both C and C++ compilers |
| `srvrports install ninja cmake` | The GCC prerequisites, uClibc++, Ninja and CMake |

The live `/build` filesystem holds 512 MiB including the onboard SDK.
Use a fresh boot for each large group. Keep the same persistent volume
at `/out`, then rerun the bootstrap and export PATH. Existing installations
are checked against receipts. A recipe can still need a prerequisite
in its private build directory, so installing more packages may rebuild
those inputs. Each completed package has its own receipt and rollback
scope. A later error leaves completed prerequisites installed.

For interactive C debugging, see the [source checkpoint debugger](../srvrdbg/README.md).
Use `python3 -B -S -m pdb script.py` for Python source debugging.

## Tests from the SrvrOS checkout

Use the pinned XZ Embedded and bzip2 trees from the native source build
for host tests. The host harness compiles the actual driver with temporary
paths, remaps the shell and compiler for Linux, and checks digest refusal,
dependency order, repeated installs, conflicting paths and edited output.
It expects GNU make-compatible build tools and a POSIX host C compiler.

```sh
python3 -B tools/portkit/unpack/test_unpack.py --deps build/native-prep
python3 -B tools/portkit/test_ports.py --deps build/native-prep
```

To run the offline guest test, use the image and unmodified single-volume
source disk from a fresh `smoke-git-selfhost-single` run. Choose a new
output directory and allow 1.5 GiB for a private copy. The second boot
uses the saved driver, verifies receipts and exercises installed tools.
Omit `--kvm` when acceleration is unavailable.

```sh
tools/host-env.sh python3 tools/portkit_packages_smoke.py \
  build/review/git-selfhost/srvros.img build/review/git-selfhost/work.exfat \
  build/review/portkit-packages --kvm
```

Use `--fetch` to test HTTPS installation of the additional packages,
or `--cached` with a prepopulated source disk. Both variants reboot
without networking before exercising the installed tools. The default
test needs only the checkouts and runs offline throughout.

For a second check of an installed volume use its `work.exfat` as the
second argument and select `--installed`. Add `--cached` when the volume
also has the seven external recipes installed. This mode skips package
installation and tests the installed tools on a private copy. Compiler
checks require a second boot. Use `--github` for an additional online
check after the offline tests.

For the additional offline groups, use `--suite parsers`, `--suite python`,
`--suite debug`, `--suite network`, `--suite autotools`, `--suite compiler`
or `--suite cpp`. Each run uses its own new evidence directory.
The network group compiles Git and checks a local repository offline.
Add `--github` to run one more boot with networking. The installed
client clones a historical cJSON revision, sets its tracking reference,
fetches the current public master branch and fast-forwards. The test
compares the two pack sizes. It does not push or use credentials.
The Python and compiler groups include a scripted Python debugging
session after reboot. The C++ group includes the compiler checks.

Use the standalone `bootstrap` suite to rebuild GCC with itself. Start
with a fresh source volume containing the pinned Binutils 2.24 archive
in `/out/distfiles`. The following run works offline.

```sh
tools/host-env.sh python3 -B tools/portkit_packages_smoke.py \
  --kvm --suite bootstrap --cached build/review/git-selfhost/srvros.img \
  build/review/git-selfhost/work.exfat build/review/gnu-bootstrap
```

Use `--fetch` in place of `--cached` to download Binutils in the guest.
The suite requires fresh Binutils and GCC builds. It checks native table generation,
both front ends and the [second pass](../../ports/srvros/gcc/PORT.md#rebuild-gcc-with-gcc)
in the same boot. The second compiler stays in RAM. The next boots
verify the installed first compiler, build applications and run them
again from the persistent volume.

Repeat `--suite` to retain the same private source volume between
builds. Each group gets a fresh boot. A final offline session checks
all selected packages together. This example tests the parsers and Python.

```sh
tools/host-env.sh make smoke-portkit-packages SELFHOST_KVM=1 \
  SELFHOST_USB_IMG=build/review/git-selfhost/srvros.img \
  PORTKIT_SOURCES=build/review/git-selfhost/work.exfat \
  PORTKIT_PACKAGES_EVIDENCE=build/review/portkit-combined \
  PORTKIT_SUITES="parsers python"
```

For all catalog entries, give the Python harness `--suite base --suite parsers
--suite python --suite autotools --suite debug --suite network --suite cpp`
and either `--fetch` or `--cached`. Only the base install uses networking
with `--fetch`. The other groups use the source checkout. You can continue
from a completed run by supplying its `work.exfat` as the new source
volume. Use `make test-portkit` for the host checks.

The compiler check creates a dedicated directory under `/out` on the
private test copy. GCC and G++ create their temporary files there and
link a C probe and a C++ vector example. A further offline boot must
run both executables from that directory. The C++ suite also builds
and runs the Ninja and CMake examples in new project directories.

When the debugger, GCC and Binutils are installed together the reboot
test uses the GNU assembler and linker, writes dependency and debug
information, executes the result and asks addr2line for the source
line. GDB must identify and disassemble the same function. Alone, the
debugger suite reads a TinyCC object. These checks cover offline ELF
inspection. For a live source session use the C checkpoint debugger
or Python's pdb.
