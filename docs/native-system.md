# Build a SrvrOS live CD in SrvrOS

This x86-64 Q35 BIOS profile builds the compiler, libraries, kernel,
userspace, 14 application bundles, system volume, initramfs and bootable ISO
in one SrvrOS session. The live CD runs with 1 GiB of memory and no hard
disk. It boots to the monitor. Enter `run /fat/bin/deskd --apps-trace` to
open the desktop or `run /fat/bin/sh` for a shell. Writes to the live
system disappear on shutdown.

To boot a CD and rebuild the next CD without a developer disk, use the
[self-hosting profile](selfhost.md). It carries a separate source workspace.

## Build and verify

Use the [matched workspace and host setup](development.md). From SrvrOS,
run these commands one at a time.

```sh
tools/host-env.sh make -j3 all
tools/host-env.sh make smoke-native-system
tools/host-env.sh make run-native-system
```

The smoke test uses a fresh 512 MiB developer disk on VirtIO block.
On Linux with at least 2 GiB of spare RAM and space in `/dev/shm`, use
`TMPDIR=/dev/shm tools/host-env.sh make smoke-native-system` to put the
write-intensive temporary copy in RAM. The test saves the working disk
in the review directory when the build VM stops. The normal OS and
its tools provide the starting environment. All builds run inside the
first VM. The test hides the seed runtime before the bootstrap and the
seed compiler afterward. The kernel and system projects invoke
`/fat/sdk/bootstrap/cc` explicitly. Follow progress in
`build/review/native-system/build/serial.log`. Allow several minutes.

The host reads the finished ISO from the stopped VM's disk. It compares
the ISO kernel with the linked guest ELF, checks the tar members and
compares every installed file with its source or guest build product.
A second VM boots those same CD bytes with no developer disk. The test
checks init, the startup script and service supervisor, compiles and
executes a C program on the live system, runs commands in Terminal and
opens Sketch. Both VMs must pass the guest filesystem check.

Keep a copy of outputs you want to retain before cleaning or rerunning.
All test outputs are in `build/review/native-system/`.

| Path | Contents |
| --- | --- |
| `srvros.iso` | Complete BIOS CD image copied from the first VM |
| `guest.exfat` | Working disk with sources, objects, tools and ISO |
| `srvros.elf`, `initramfs.tar` | Members extracted from the CD for comparison |
| `build/serial.log`, `boot/serial.log` | Compilation and diskless boot transcripts |
| `boot/terminal.png`, `boot/sketch.png` | Screenshots from the second VM |

## Build interactively

Run `tools/host-env.sh make system-dev-image` after the normal host
build. Use an unused working disk path. Check that the copy succeeds.

```sh
cp -n build/srvros-system.exfat "$HOME/srvros-system-work.exfat"
tools/host-env.sh python3 tools/qemu_run.py --display-device std -- \
  -M q35 -smp 1 -m 1024M -boot d -serial stdio -no-reboot \
  -drive "if=none,id=work,file=$HOME/srvros-system-work.exfat,format=raw" \
  -device ich9-ahci,id=ahci -device ide-hd,drive=work,bus=ahci.0 \
  -device qemu-xhci,id=xhci -device usb-kbd,bus=xhci.0
```

Enter `run /fat/bin/sh` at the monitor. In the shell, run each command
after the previous command succeeds.

```sh
cd /fat/sdk/bootstrap
make
cd /fat/sdk/kernel
make
cd /fat/sdk/system
make
```

The system Makefile also accepts `make userbuild` and `make image`.
The latter repackages the existing outputs. Wait for `ISO complete`.
The guest file is `/fat/sdk/system/srvros.iso`. The writer syncs and
closes a temporary file before renaming it. If interrupted, check for
`srvros.iso.tmp` before retrying. Exit the shell and close QEMU before
reading the working disk. Copy the image to an unused path on the host
and boot it with the same Q35 configuration.

```sh
PYTHONPATH=tools python3 - <<'PY'
from pathlib import Path
from exfat_test_image import ExfatFixture
disk = ExfatFixture((Path.home() / "srvros-system-work.exfat").read_bytes())
with (Path.home() / "srvros-live.iso").open("xb") as out:
    out.write(disk.read("sdk/system/srvros.iso"))
PY
tools/host-env.sh make run-native-system NATIVE_SYSTEM_ISO="$HOME/srvros-live.iso"
```

## Build inputs and scope

* The host prepares editable source trees, compatibility headers and two
  text lists, `commands` and `files`. The build uses trusted local input.
  The [staging script](../tools/native_system/stage.py) defines this
  profile's programs and data. The normal developer disk retains its own
  binaries for the seed OS.
* The guest [build driver](../tools/native_system/build.c) invokes the
  rebuilt TinyCC for each group of sources and each link. Commands use a
  smaller set of runtime objects where possible. The desktop uses the
  full rebuilt runtime. The [kernel profile](native-kernel.md) has the
  same Q35 scope and firmware sleep limitations as the kernel-only test.
* The guest [CD writer](../tools/native_system/mkiso.c) creates an ISO
  9660 disc with an El Torito boot catalog. It uses the existing pinned
  Limine BIOS CD boot image and system file. It writes the boot info
  table, kernel and a new ustar archive. The archive contains init, a
  rescue shell, README, motd and a freshly formatted 112 MiB
  [exFAT volume](../tools/native_system/volume.h). The writer streams the
  result through the SrvrOS file API.
* The installed profile includes core shell and POSIX commands, startup
  services, desktop and helpers, bundles, wallpapers, make, cc, headers
  and the application runtime. It excludes optional third-party tools,
  diagnostic programs, C++ tooling and the full OS source tree. Use the
  working disk for another system build. This is an experimental live
  CD for QEMU BIOS, without UEFI, physical disk installation or hardware
  qualification.
