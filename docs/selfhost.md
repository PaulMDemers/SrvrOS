# Rebuild SrvrOS from its own USB image or live CD

For a single drive with persistent checkouts and recoverable system updates,
see the [developer USB guide](developer-usb.md).

The x86-64 Q35 live system carries everything required to reproduce its
boot medium. The USB disk supports UEFI. The CD supports BIOS and UEFI.
A normal boot mounts the live system at `/fat` and a separate writable
source tree at `/build`. Both volumes live in RAM. The machine needs no
hard disk, network, source injection, host compiler or host image tools to
rebuild. Both media boot directly through a source build of Limine 11.4.1.
Both loaders use the first entry in `/boot/limine/limine.conf`. The serial
banner identifies the selected path as `Limine 11.4.1-srvr UEFI source build`
or `Limine 11.4.1-srvr BIOS source build`. Use trusted inputs.
This development VM supports the same hardware and applications as the
[live system](native-system.md).

## Rebuild a UEFI USB disk

For an existing `build/review/selfhost-usb/srvros.img`, start QEMU from
the checkout with the following command. It attaches the image as a
read-only, removable USB mass storage device on xHCI. The VM has a single
CPU, 1536 MiB of RAM, OVMF firmware, no CD, no hard disk and no network.
The offline launchers include a virtio-rng device because the build
checks the newly compiled curl client, which needs entropy at startup.
Use Secure Boot disabled. Add `SELFHOST_KVM=1` for KVM on Linux.
To select another raw image, set `SELFHOST_USB_IMG`.

```sh
tools/host-env.sh make run-selfhost-usb
```

At the **SrvrOS monitor**, run the onboard build.

```text
run /fat/bin/sh /build/sdk/rebuild.sh usb
```

Wait for `USB complete`, `SELFHOST_COMPLETE` and exit status zero.
The new **`/build/sdk/system/srvros.img`** is a 208 MiB whole-disk image
in RAM. The guest writes the protective MBR, both GPT copies and a
206 MiB FAT32 EFI system partition starting at 1 MiB. It installs its own
Limine build at `/EFI/BOOT/BOOTX64.EFI`, the configuration under
`/boot/limine`, and the kernel and initramfs under `/boot`. The initramfs
includes a fresh copy of the source workspace. Rebooting from the image
starts a clean session. Use a fresh session for each build.

**Save the result before shutdown** if you need it outside the session.
For example, add `SELFHOST_USB_EXPORT="$HOME/srvros-export.exfat"` to the
launch command to attach a separate writable raw exFAT volume as VirtIO.
Use an existing unmounted volume with room for the image and no file named
`srvros.img`. After the build, run these commands at the monitor.

```text
mount exfat virtio0 /out
run /build/sdk/system/mkiso export-usb
fsck /out
sync
```

This creates `/out/srvros.img` exclusively. A failed export can leave a
partial file. The boot drive stays read-only. The image uses 512-byte
sectors with its backup GPT at the end of the 208 MiB disk. For a larger
physical device, use the writer below to relocate the backup GPT.

## Write a second USB drive directly in SrvrOS

Use the image in `build/review/selfhost-usb-write/srvros.img` for this
procedure. Earlier images can build a file but lack the `usbwrite`
monitor command. Start a Q35 VM with two removable USB drives and no
network, hard disk, CD or shared filesystem.

```sh
tools/host-env.sh make run-selfhost-usb-write SELFHOST_KVM=1
```

Omit `SELFHOST_KVM=1` without KVM. This opens the source read-only and
creates a **new, empty** 256 MiB backing file at
`build/review/selfhost-usb-write/next.img`. The launcher refuses to
replace a file. Use `SELFHOST_USB_BLANK` to select a different unused
filename and `SELFHOST_USB_WRITE_IMG` to select the boot disk.

At the SrvrOS monitor, build the new image in RAM and inspect the drives.

```text
run /fat/bin/sh /build/sdk/rebuild.sh usb
block
```

Check for `SELFHOST_COMPLETE` and exit status zero. In this VM the
boot disk has a partition named `usb0p1`. The empty disk is `usb1` with
524288 blocks of 512 bytes. The block listing shows both disks as
read-only for normal access. **Confirm the destination and capacity**
before issuing the next command. The example applies only to that
second, empty disk. Never assume a particular USB enumeration order.

```text
usbwrite usb1 524288 ERASE
```

The command writes the whole-disk layout from
`/build/sdk/system/srvros.img` directly through the USB storage driver.
It requires an unmounted, unpartitioned USB disk reporting removable
media, 512-byte sectors and at least 425984 sectors. The named sector
count must exactly match the disk. It claims the device exclusively,
validates the source GPT and checks every byte it will overwrite for zero
before writing. A formatted or previously used disk may be refused.
There is no force option.

On larger drives SrvrOS keeps the FAT32 partition at its original size,
updates the protective MBR, relocates the backup GPT to the last sectors
and recalculates the header checksums. The intervening gap stays untouched.
After writing and flushing the payload and partition metadata, SrvrOS
reads back every written byte. Wait for `usbwrite: verified` before
disconnecting the drive or closing QEMU. On failure the destination may
be incomplete. Do not boot it. The monitor never enables general-purpose
writes to the device.

After closing the first VM, boot the new drive alone.

```sh
tools/host-env.sh make run-selfhost-usb SELFHOST_KVM=1 \
  SELFHOST_USB_IMG=build/review/selfhost-usb-write/next.img
```

The image includes the same tools, sources and monitor command. To repeat
the copy, boot it with `run-selfhost-usb-write` and select a fresh second
drive. The [Air6,1 trial](machines/macbookair6-1.md#attended-usb-boot-through-ubuntu-grub)
also tested a local build with SuperSpeed hub support on physical media.
The operator reported both sticks booted individually. Ubuntu verified
every written byte on each stick.

## Rehearse a USB drive's exact capacity

For a drive with 512-byte logical sectors, use its **whole-disk sector
count**. The following example creates a sparse virtual disk using the
capacity observed on the Air6,1. It requires the verified 208 MiB
`build/review/selfhost-usb-write/srvros.img` from the two-drive test.

```sh
tools/host-env.sh make smoke-selfhost-usb-size SELFHOST_KVM=1 \
  SELFHOST_USB_SECTORS=121145344
```

The guest builds and writes a fresh USB disk. The harness checks the
MBR, GPT headers, partition data and unused gap, then boots that exact
disk alone under OVMF to test the onboard compiler, Terminal and Sketch.
It saves `candidate.img` and evidence in
`build/review/selfhost-usb-size/<sector-count>/`. The image's logical
size matches the drive. Keep it on a filesystem that supports sparse
files. Copying it elsewhere can consume its full logical size.

This target accepts a capacity only and never opens a physical destination.
Provisioning a real boot disk is a separate destructive operation. Preserve
the existing workspace first, keep Ubuntu as the default and verify the
disk identity, capacity and written bytes. A VM boot does not establish
physical acceptance.

## Attended offline USB test on the prepared Air6,1

The [Ubuntu launcher](../tools/selfhost_pair_trial.py) runs beside a
private `pair.json`, [GRUB helper](../tools/selfhost_pair_grub.py) and
[Ubuntu default check](../tools/ubuntu_grub.py) on this machine. The
current hub trial uses `~/Desktop/test-srvros-hub`. The older
`test-srvros-usb` shortcut belongs to another pair. Neither internal
SrvrOS recovery entry starts this self-hosted USB image.

1. Use `~/Desktop/test-srvros-hub --identify` to see the original and
   second stick by hub port. If the ports are unmarked, safely eject one
   in Ubuntu, remove it and run the command again. Label the sticks.
   Keep the boot stick and blank target attached,
   disconnect unrelated storage, connect AC and save open work.
   Close USB file manager windows. Run the launcher as the ordinary
   desktop user in Ubuntu Terminal. It requests local authentication
   for the generated GRUB configuration and raw read-only USB checks.
   Use `--check` to run checks without installing an entry or rebooting,
   or `--card` for the instructions alone.
2. Run `~/Desktop/test-srvros-hub` and photograph the card. Enter
   cancels. Typing `REBOOT` adds **SrvrOS USB trial** through Ubuntu's
   existing `41_custom` include, arms and verifies a single `grub-reboot`
   selection, then requests a restart. It leaves the firmware order,
   Ubuntu default, generated configuration and internal recovery entries
   intact. Other pending selections, an unrelated `/boot/grub/custom.cfg`
   or an ambiguous FAT UUID block the launch.
3. Leave Option released. GRUB searches for the USB FAT UUID, sets
   the USB partition as its root and starts `/EFI/BOOT/BOOTX64.EFI`.
   If the USB is invisible, photograph the message and return to Ubuntu.
   After recording the failure, power off and try the boot stick directly
   on the Mac with the blank stick on the hub. The explicit `--option`
   alternative uses Apple's boot picker and skips GRUB setup.
4. At the SrvrOS monitor, follow the card and check the rebuilt checksum.
   Use `block` to identify the disk **without** a partition. Never infer
   the target from device order. Wait for `usbwrite: verified` and the
   prompt before shutdown. Do not retry a partial write.
5. After shutdown remove the seed. The second stick has the same FAT UUID.
   Select **SrvrOS USB trial** manually in GRUB within five seconds.
   Photograph `block`, `fsck /build` and `fsck /fat`, then type `reboot`.
   Ubuntu is the default. Back in Ubuntu the launcher accepts either the
   second stick alone or both known sticks for verification. It checks all
   written ranges by serial number, removes the trial entry and records
   the observed boot separately. With two matching volumes it never arms
   a new boot. Both copies carry the same label and filesystem ID.
6. After failure run `~/Desktop/test-srvros-hub --report` to save the last
   stage and remove the trial entry. Use `--cleanup` for cleanup alone.
   These commands only remove a matching managed include and selection.
   If the restart request fails, the launcher attempts the same cleanup.

## Rebuild the dual-boot live CD

For UEFI, boot `build/review/selfhost-uefi/srvros.iso` in a Q35 VM with a
single x86-64 CPU, at least 1536 MiB RAM and Secure Boot disabled. From a
checkout with the image, this target starts the CD with no disk or network.

```sh
tools/host-env.sh make run-selfhost-uefi
```

Use `SELFHOST_KVM=1` on Linux with KVM access. The default OVMF pair is
`/usr/share/OVMF/OVMF_CODE_4M.fd` and `/usr/share/OVMF/OVMF_VARS_4M.fd`.
Override `OVMF_CODE` and `OVMF_VARS` with a matching firmware pair if needed.
QEMU opens the code read-only and the variables in snapshot mode.
OVMF provides the VM's firmware. The guest builds the EFI application
and the complete CD, including the EFI system partition.

To boot the very same CD through BIOS, run
`tools/host-env.sh make run-selfhost SELFHOST_ISO=build/review/selfhost-uefi/srvros.iso`.
The BIOS test's own default image remains `build/review/selfhost/srvros.iso`.

At the **SrvrOS monitor**, type this single command.

```text
run /fat/bin/sh /build/sdk/rebuild.sh
```

Wait for `SELFHOST_COMPLETE` and exit status zero. The complete successor
CD is now **`/build/sdk/system/srvros.iso`**. It includes the source tree
and the same rebuild script. Booting it gives you another clean workspace.
A fresh build can take several minutes. To check the filesystem, use
`fsck /build`. To start the desktop, use `run /fat/bin/deskd --apps-trace`.

**Export before shutdown.** The ISO, source edits and other changes in
the VM are volatile. For persistence, supply a separate writable exFAT
VirtIO block volume when starting the VM. For example, use an existing
disposable raw exFAT image with sufficient free space and no file named
`srvros.iso`. Keep it unmounted on the host while the VM uses it.

```sh
tools/host-env.sh qemu-system-x86_64 -M q35 -smp 1 -m 1536M -boot d \
  -drive if=pflash,format=raw,readonly=on,file=/usr/share/OVMF/OVMF_CODE_4M.fd \
  -drive if=pflash,format=raw,snapshot=on,file=/usr/share/OVMF/OVMF_VARS_4M.fd \
  -cdrom build/review/selfhost-uefi/srvros.iso -serial stdio -no-reboot -nic none \
  -object rng-random,id=rng0,filename=/dev/urandom -device virtio-rng-pci,rng=rng0,disable-legacy=on \
  -device qemu-xhci,id=xhci -device usb-kbd,bus=xhci.0 \
  -drive "if=none,id=out,format=raw,file=$HOME/srvros-export.exfat" \
  -device virtio-blk-pci,drive=out,disable-legacy=on
```

After the build, use `block` at the monitor to identify your output volume.
In the single-disk example, the following commands save the completed
ISO. Check for `mode=rw` before exporting and `ISO exported` with the
expected length before removing the disk.

```text
mount exfat virtio0 /out
run /build/sdk/system/mkiso export
fsck /out
sync
unmount /out
```

The export command uses exclusive creation. A failed transfer may leave
a partial file. Use an unused destination for a retry.

## Developing with the self-hosted SDK

Run `run /fat/bin/sh /build/sdk/check.sh` at the monitor in a new
archive-capable image. It assembles a function, creates an unindexed
archive, builds the index and inspects the object. It then links a program
with explicit startup and libc, runs the stripped executable, and links
and runs it again with the compiler defaults. GNU Make also builds and
runs a small project. Expect two `SDK_LINK_OK` lines and `SDK_TOOLS_OK`.

The original `make` starts the bootstrap. The guest builds [ar and ranlib](../ports/srvros/ar/PORT.md)
and uses them to index libc and SrvrUI, then builds [GNU Make](../ports/srvros/gmake/PORT.md)
as `gmake` to drive the loader, kernel and userspace projects. The
[ELF utilities](../ports/srvros/elftools/PORT.md) include nm, size,
readelf, objdump, strip and objcopy. See the [TinyCC profile](../ports/srvros/tinycc/PORT.md)
for supported flags and the [developer disk](devkit.md) for additional
sources on a separate, persistent exFAT volume.

## What the live system contains

* The running shell, make, TinyCC and application runtime bootstrap the
  compiler and libraries from `/build/sdk/bootstrap`. A temporary
  `stage1/cc` then recompiles the bootstrap objects with the staged compiler
  and headers. The second pass keeps changes in the old CD's code generator
  out of the common userspace runtime and SDK. Look for
  `SELFHOST_REBOOTSTRAP` before `SELFHOST_ARCHIVES`. The freshly built
  `workcc` uses `/build/sdk` for headers and runtime. The running system
  continues to use its original compiler and runtime in `/fat`.
* The guest builds Git 2.56.1 with static libcurl, Mbed TLS and zlib.
  The private compiler and libc under `/build/sdk/net` handle larger
  links and Git pack operations. Only the resulting Git executable
  enters `/fat/bin`. The source SDK carries the build recipes, port
  sources and headers for the next rebuild. See
  [building SrvrOS from GitHub](git-https.md#building-srvros-from-github)
  for a fresh checkout using the live system's CA bundle.
* The [BIOS loader port](../ports/srvros/limine/PORT.md) rebuilds the
  i386 TinyCC backend, ELF32 linker, limlzpack compressor and NASM under
  `/build/sdk/i386` and `/build/sdk/nasm`. They compile, link, compress
  and assemble the Limine sources in `/build/sdk/bios`. The resulting
  `limine-bios.sys` and `limine-bios-cd.bin` go to `/build/sdk/system`.
  Look for `SELFHOST_LIMINE` when the BIOS build completes.
* The x86-64 compiler and NASM compile Limine's UEFI sources in
  `/build/sdk/uefi`. The guest PE linker produces
  `/build/sdk/system/BOOTX64.EFI`. Look for `SELFHOST_UEFI` before the
  kernel build. The ISO writer places this executable inside a FAT16
  image at `EFI/BOOT/BOOTX64.EFI` and creates the EFI boot catalog entry.
  The source manifest excludes both loaders and the FAT image.
  Both paths use serial diagnostics and omit the menu and editor.
  UEFI uses GOP graphics. BIOS uses VBE. Physical hardware is untested.
* The kernel sources, assembly and native linker are in `/build/sdk/kernel`.
  The [kernel profile](native-kernel.md) describes the supported CPU,
  firmware and linker features.
* The userspace projects, application manifests, system files, boot
  configuration and native image writer are in `/build/sdk/system`. The guest
  generates the complete kernel, userspace, bundles, filesystems, ustar
  initramfs, ISO directory records, boot catalog and boot information
  table. No bootloader binary is carried in the source tree.
* The writer reads `commands` for userspace compilation, `files` for the
  running system and `inputs` to carry the rebuild project forward.
  Changes to listed sources propagate into subsequent images. Add new
  source paths to the applicable lists, including `inputs`. Keep the
  compiler outputs and generated media out of that list.
* Only the allocated prefix of the 512 MiB work volume travels in the initramfs.
  The workspace uses 8 KiB clusters to fit the source tree within the
  image budget. The self-hosting kernel restores the unused tail with zeroes and mounts
  the result as a RAM block device. Object and binary directories start
  empty. This avoids embedding an earlier image in its successor.

## Crossing from the earlier live CD

The earlier [native system](native-system.md) has a guest compiler and
desktop but lacks the OS sources. The one-time transition uses that CD
and a source-only project prepared from the matched checkout. Build the
earlier CD first if `build/review/native-system/srvros.iso` is absent.
For the USB test, install mtools for independent FAT reads and run
the following command from the SrvrOS checkout on the host.

```sh
tools/host-env.sh make smoke-selfhost-usb
```

The first session builds `first.img`. The harness verifies both GPTs,
extracts all four FAT files and checks the guest outputs and onboard
sources. The second session boots that USB disk under OVMF, rebuilds
in RAM and exports `srvros.img` for byte comparison. The third boots
`srvros.img` as its only storage, builds again and checks the result's
length and POSIX checksum before exercising Terminal and Sketch.
Use `tools/host-env.sh make smoke-selfhost-usb-offline` for just this last
test. Results go to `build/review/selfhost-usb/`. The harness supplies
console input and checks results. All image creation runs inside SrvrOS.

For the two-drive test, run `tools/host-env.sh make smoke-selfhost-usb-write`.
After the one-time transition, each VM has only its boot USB drive and
an empty USB target. The 208 MiB seed writes a 256 MiB drive. That drive
boots and writes a 208 MiB drive. The harness compares all payload bytes,
verifies the relocated partition data, compares equal-size disks byte for
byte, and boots the last drive alone for the compiler and desktop tests.
Use `smoke-selfhost-usb-write-offline` to start with an existing
`build/review/selfhost-usb-write/first.img`. Preserve previous results
before rerunning either test.

For the CD test, run the following command.

```sh
tools/host-env.sh make smoke-selfhost-uefi
```

On Linux, setting `TMPDIR=/dev/shm` with at least 2 GiB of free space
speeds up the temporary disks. On a Linux host with access to KVM, append
`SELFHOST_KVM=1` to the make command for hardware acceleration.

The initial seed boots with its existing Limine binary. The successor
takes all boot files from the guest build. The test uses the seed editor once to
enable VirtIO, boots the original ISO, mounts an unchanged copy of its
own system filesystem and adds the source disk at `/build`. The first VM
writes `first.iso`. The verifier checks the BIOS boot files, EFI boot catalog
entry, FAT image and PE executable against the guest outputs. With
mtools installed, it reads the EFI application through the FAT directory.
The second VM boots that CD under OVMF, runs the onboard build
and mounts a separate output volume only after the ISO is complete. The test compares both images byte for byte. The third VM boots
the exported image with no other disk and no network, rebuilds again,
checks the new file's length and POSIX checksum, compiles a small C
program and opens Terminal and Sketch.

To repeat only the diskless test on an existing CD, run
`tools/host-env.sh make smoke-selfhost-uefi-offline`. Override `SELFHOST_UEFI_ISO`
for a different self-hosting CD. The host harness drives the serial
console and checks results. The build itself is the same guest command
as in the interactive procedure.

The test writes images, serial logs and screenshots to
`build/review/selfhost-uefi/`. The BIOS equivalents `smoke-selfhost` and
`smoke-selfhost-offline` use `build/review/selfhost/`. Preserve any
previous results before rerunning.
