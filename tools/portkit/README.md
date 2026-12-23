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
These recipes use sources from the Git checkouts, including the Lua
and zlib submodules. Use the full `/out/local/bin/` path for a program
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
also has the seven external recipes installed. This mode runs just the
offline reboot and receipt checks, again on a private copy.
