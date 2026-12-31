# Single-drive developer workstation

This experimental Q35 profile combines a self-hosted SrvrOS release and
a copy of an installed [native package workspace](../tools/portkit/README.md).
The firmware sees one removable USB disk. The live system and build area
remain in RAM. Git checkouts, installed ports, Home and shell history survive
a reboot on the same disk.

## Initial assembly

Use trusted sources and a private directory. Start with a guest-built
208 MiB [UEFI image](selfhost.md) containing the developer kernel changes
and a clean, unmounted exFAT image from a single-disk package installation.
The disk must contain the Git checkout at `/out/os`, Ports at `/out/ports`
and the installed tools at `/out/local`. The saved POSIX metadata is rooted
at `/out`. A legacy `/devkit` volume is incompatible.

The host needs QEMU, OVMF, mtools, gdisk and exfatprogs. The assembly tool
builds the selector from the seed's Limine sources inside SrvrOS, using a
temporary exchange disk for the source and result. It then creates the GPT
and personalizes a private copy of the workspace on the host. Use a fresh
output filename. The tool does not flash devices.

```sh
mkdir -p .local/devkit/workstation
tools/host-env.sh python3 -B tools/developer_usb.py --kvm \
  --image path/to/srvros.img --workspace path/to/work.exfat \
  --output .local/devkit/workstation/developer.img
```

The selector is specific to this layout. The normal installer, two-stick
trial and ordinary self-hosted images keep their current behavior.
Do not pass this larger image to the single-partition USB writer.

## Start a session

```sh
tools/host-env.sh python3 -B tools/run_developer_usb.py --kvm --persistent \
  .local/devkit/workstation/developer.img
```

Omit `--persistent` to discard changes when QEMU exits. Omit `--kvm` to
use emulation. Networking is disabled by default. Add `--online` for
QEMU user networking and run `dhcp` in the workspace shell. Keep one
writer per disk. Do not mount the image on the host during a session.

At the monitor, check for `state=ready` before entering the saved shell.

```text
workspace status
workspace shell
```

The shell starts in `/out/srvros-work`. Its profile puts the installed
tools on PATH and provides the following commands.

| Command | Effect |
| --- | --- |
| `srvr build app Sketch` | Compile and inspect the bundle in the persistent SrvrApps checkout. |
| `srvr build app Sketch gcc` | Use GCC 14.4 with the persistent SDK to rebuild and inspect Sketch. |
| `srvr check gcc` | Build and run C17, C++17, hosted C++ and C++23 checks with the installed GCC. |
| `srvr prepare gcc` | In a fresh session, stage the current checkout for a GCC system build. |
| `srvr build gcc` | Compile the kernel, system, UEFI loader, applications and bundles with GCC and produce the USB image. |
| `srvr prepare` | In a fresh session, stage the current matched checkouts into the RAM SDK. |
| `srvr build` | Rebuild the complete self-hosting image from the staged SDK. |
| `srvr build kernel` | Compile changed SDK kernel units with the live compiler and relink. |
| `srvr build kernel clean` | Bypass both caches, compile every kernel unit and refresh the snapshot after linking. |
| `srvr package` | After a full build, replace the RAM image using the current kernel and existing userspace products. |

Without `srvr prepare`, builds use the SDK embedded in the running system.
Edit persistent sources first, then stage them. During a session, edit
`/build/sdk/kernel` for a fast kernel iteration. Save any edits you need
to keep under `/out` before restarting.

To finish without installing, leave the shell with `exit`, run
`workspace sync` and `workspace unmount`, and wait for
`USB writes disabled` before shutting down.

## Bootstrap GCC 14.4 from empty storage

The Clang-enabled live USB can build its own GCC workstation and a new
UEFI system. The only initial C++ compiler is the local SrvrOS Clang 14
seed. Its executable, Clang and libc++ headers and license notices travel
in `/clang.tar.xz` on the USB. Keep this image private. No GCC executable,
compiled GNU C++ runtime, configured GCC sources, package cache or
installed developer volume is needed. A regular live USB without the
archive still supports the [persistent profile](#persistent-gcc-144-profile).

### Prepare the first boot image

On x86-64 Linux, use a trusted self-hosted UEFI image with the live SDK,
TinyCC, Git HTTPS and curl. Follow the [Clang
prerequisites](../ports/srvros/clang/PORT.md#inputs-and-replay), including
the GCC 15 runtime notices. The following commands require mtools and
exfatprogs. Use new output paths.

```sh
tools/host-env.sh make -j2 build/clang/clang++
mkdir -p .local/bootstrap
tools/host-env.sh python3 -B tools/gcc_seed.py path/to/srvros.img .local/bootstrap/seed.img
tools/host-env.sh python3 -Bu tools/gcc_bootstrap_smoke.py --kvm .local/bootstrap/seed.img .local/bootstrap/run
```

The test uses a 4 GiB RAM Q35 guest with a read-only USB and one new
4 GiB exFAT volume with 32 KiB clusters. It clones the SrvrOS HEAD commit
by ID, so publish that commit and its pinned submodules to GitHub first.
The original volume starts empty. After the guest exports the new USB,
the test checks the source blobs, compilation manifests, bundles, CA
files and preserved Clang archive. It then boots the new USB without a
network adapter, remounts the work disk read/write and tests the compilers
and desktop. Keep `run/build/srvros.img` to start again on another blank
volume. The Clang seed is carried forward by the GCC image writer.

### In SrvrOS

Boot the seed with working networking, entropy and a clock, plus a fresh
exFAT disk as virtio0. The monitor commands are

```text
mount exfat virtio0 /out
run /fat/bin/sh
```

Confirm the mount reported `mode=rw`. In the guest shell, replace
`COMMIT` with the full ID of a tested SrvrOS revision.

```sh
export PATH=/fat/bin:/
dhcp
git clone --revision=COMMIT https://github.com/PaulMDemers/SrvrOS.git /out/os
sh /out/os/tools/selfhost/native/fetch.sh single
sh /out/os/tools/selfhost/native/gcc-bootstrap.sh
sh /out/os/tools/selfhost/native/prepare.sh single gcc
sh /build/sdk/gcc.sh
/build/sdk/system/mkiso export-usb
cp /build/sdk/system/selector.efi /out/sdk/selector.efi
exit
```

Run `fsck /out` and `sync` at the monitor. The exported image is
`/out/srvros.img`. To reuse the compiler after reboot, mount the same
disk at `/out` and run `sh /out/sdk/port/verify.sh`. The usual
`/out/sdk/stage2/gcc` and `g++` paths apply. Keep the full workspace.
Start a fresh bootstrap on another empty disk if interrupted.

GitHub supplies the OS, Apps, Widgets, Ports and their selected
dependencies. The guest fetches the pinned Binutils 2.24 and math
releases from GNU over HTTPS. It builds and checks those prerequisites,
Python, SQLite, zlib, Byacc and Awk with TinyCC. Python verifies the GCC
14.4.0 release from gcc.gnu.org against the SHA-512 in the Ports
profile before extraction. Clang builds the SDK runtime and the first
compiler. That GCC builds libgcc, hosted static libstdc++ and the second
GCC. The second compiler builds the new system, including the kernel,
userspace, libraries, applications, Git, curl and Limine UEFI. The
[port scope](../ports/srvros/gcc14/PORT.md#scope) still applies.

## Persistent GCC 14.4 profile

Use the output directory of a verified
[GCC rebuild](../ports/srvros/gcc14/PORT.md), including its receipt and
unmounted disk. Use a separate, trusted disk with installed port receipts
for the existing developer commands. The first command below uses the
[GNU Binutils release](../ports/srvros/binutils245/PORT.md) to build
the new assembler and linker. The second creates a fresh work volume
with the verified GCC front ends, static C++ runtime, development
headers and receipt-checked tools. Use fresh output directories.

```sh
tools/host-env.sh python3 -B tools/binutils245_smoke.py --kvm \
    live.img path/to/rebuild binutils-2.45.1.tar.xz .local/bfd245
tools/host-env.sh python3 -Bu tools/gcc_system_smoke.py --kvm \
    --tools path/to/ports/work.exfat live.img path/to/rebuild \
    .local/bfd245/work.exfat .local/gcc-system
```

Use a published SrvrOS checkout with its matched gitlinks. The guest
fetches that revision from GitHub. Each build starts by staging source
from the checkouts. The second boot uses the saved development disk
offline to rebuild the system. The third boot checks the resulting
kernel and desktop. The host supplies QEMU and copies the exported
images for the next boot. The toolchain remains on the development
disk. The generated UEFI live images do not embed GCC. Keep a hardware
or virtio entropy source available even offline. Curl initializes TLS
during its build check.

The check compares both image files and both selectors byte for byte.
With `--tools` the last boot also compiles `srvrports` from the checkout
and installs it under `/out/local/bin`. For manual staging with installed
packages, run the following after the fetch to add the manager.

```sh
cd /out/os
export inc=-I/out/ports/srvros/portkit
export manager=/out/local/bin/srvrports
/out/sdk/stage2/gcc $inc -Ikernel/include -o $manager tools/portkit/srvrports.c kernel/src/sha256.c
$manager list
```

For manual replay add `--stage-only` to the second command. Boot the
live image, mount the new disk at `/out`, run
`sh /out/sdk/port/gcc-install.sh`, then follow the
[single-disk fetch procedure](selfhost.md). After the dependency fetch
use the following commands in a fresh session with the disk mounted.

```sh
sh /out/os/tools/selfhost/native/prepare.sh single gcc
sh /build/sdk/gcc.sh
/build/sdk/system/mkiso export-usb
```

The export writes `/out/srvros.img`. Preserve earlier images elsewhere
before exporting again. The GCC build also produces a separate
`/build/sdk/system/selector.efi` from the same Limine objects. Save that
file before ending a manual session. The automated check saves both
outputs together in each build's log directory. To assemble and test
the second generation on a single removable disk image, use the matched
selector and the workspace created with `--tools`.

```sh
tools/host-env.sh python3 -B tools/developer_usb.py \
    --image .local/gcc-system/boot1/srvros.img \
    --selector .local/gcc-system/boot1/selector.efi \
    --workspace .local/gcc-system/work.exfat --output .local/gcc-system/developer.img
tools/host-env.sh python3 -B tools/developer_usb_smoke.py --kvm --gcc --catalog \
    .local/gcc-system/developer.img .local/gcc-system/cold-boots
```

The workstation shell selects
`/out/sdk/stage2/gcc` and `g++` via PATH, CC and CXX. The original
tool versions remain in `/out/local/bin`. The GCC system build uses the
freshly built libraries under `/build/sdk/lib`. The incremental TinyCC
kernel cache and BIOS CD recipes are separate from this UEFI profile.

## Reuse a kernel build after reboot

Run `srvr build kernel` and look for `kernel cache saved`. On the next
boot, use the same SDK and repeat the command. Expect `kernel cache
restored` followed by `compiled=0` if all inputs match. The driver
relinks every time. It checks the live compiler, build driver, source,
TinyCC dependency list, recorded headers and object contents with SHA-256.
An edit only in RAM disappears on reboot and invalidates the matching
cached objects. Use `srvr build kernel clean` after changing include
search paths or introducing headers that shadow earlier ones.

The snapshot at `/out/srvros-work/kernel.cache` is limited to 32 MiB.
An unchanged build skips writing it. Leave space for a temporary copy
during replacement. A damaged or incompatible snapshot causes a rebuild.
A compile or link failure leaves the previous snapshot in place. A cache
save failure leaves the linked kernel usable in RAM. Only use trusted
workspaces. Checksums detect accidental damage but cannot authenticate
code. Full `srvr build` runs its own bootstrap independently.

Older workspaces keep their original scripts across slot upgrades. To
enable caching there, first update the checkout and save any local script
edits. From `/out/srvros-work`, copy the matching set together.

```sh
cp /out/os/tools/developer/incremental.c incremental.c
cp /out/os/tools/developer/kernel.sh kernel.sh
cp /out/os/tools/developer/srvr.sh srvr.sh
```

## Install and confirm

After a successful full build or repack, exit the shell. At the monitor
run `workspace install`. It unmounts the workspace, takes an exclusive
claim on the same removable disk, checks both GPT copies and the boot
state, and writes only the inactive system slot. It flushes and compares
the slot before publishing the trial. Only reboot after `trial ready`.

The selector consumes the trial on disk before starting the new kernel.
Check the new system, including the saved checkout and tools. Exit the
shell and run `workspace commit` to keep the trial. This also unmounts
the workspace. Reboot to resume development. If the trial hangs, reset
the VM. On the next boot the selector returns to the last confirmed
system. There is no watchdog or automatic reset. A corrupt primary state
record falls back to the recovery loader without enabling workspace writes.

| GPT partition | Purpose |
| --- | --- |
| 1 | Original 206 MiB recovery system with the developer Limine variant |
| 2, 3 | Alternating 206 MiB FAT32 system slots A and B |
| 4 | 1 MiB reserved for a checksummed decision and trial receipt |
| 5 | exFAT workspace, selected by its serial number and matching marker |

Slot 0 denotes recovery. The selector stays on partition 1 across system
installs. Updates replace a system slot's kernel and initramfs, leaving
the running selector intact. CRCs detect damage and do not authenticate
software. Retain an independent backup. The workspace has no power-loss
guarantee.

## Repeat the persistence check

```sh
tools/host-env.sh python3 -B tools/developer_usb_smoke.py --kvm --kernel \
  .local/devkit/workstation/developer.img build/review/developer-cold-boots
```

Use a new log directory. The check works on a disposable copy, verifies
filesystem integrity offline and compares the boot partitions across two
cold starts. The optional kernel pass requires the updated workspace
scripts. It forces a clean build, checks reuse in RAM and after reboot,
compares the linked kernel byte for byte, then edits one source file.
Run `tools/host-env.sh make test-developer-cache` on the host for
invalidation, corruption and failed-build tests.
Add `--catalog` for a workspace containing the complete package catalog.
It checks installed receipts, compiles C++ and exercises CMake, Ninja,
Python, GNU Binutils and GDB.

For the install and rollback test, start with a fresh developer image
whose checkout contains the same developer USB changes as the seed.

```sh
tools/host-env.sh python3 -B tools/developer_usb_trial.py --kvm \
  .local/devkit/workstation/developer.img build/review/developer-upgrade
```

The trial edits a status message in a disposable guest checkout, rebuilds
and installs slot A. It damages the new ELF signature on a separate test
copy, requires a loader refusal, and starts that copy again to check
fallback. The original test candidate must boot, show the changed message,
commit and boot a second time. No physical media are passed through.
