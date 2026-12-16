# Filesystem drivers

The kernel routes storage operations through [filesystem.h](../kernel/include/srvros/filesystem.h).
The registry includes exFAT and read-only FAT12, FAT16 and FAT32. Lookup, directory enumeration and
ordinary reads still use VFS nodes. User programs keep their syscall numbers,
stream tokens, mount snapshot layout and paths.

## Storage commands at the `srv>` monitor

Run `block` to find a device and `filesystems` to see registered driver names,
probe support and consistency checks. For a disposable card named `sd0`, a
typical session is

```text
mount sd0 /sd
mount
df /sd
fsck /sd
sync
unmount /sd
```

| Command | Behavior |
| --- | --- |
| `mount` | List ready volumes with source, write status and any retained file count and allocation unit. Listing does no disk I/O. |
| `mount sd0 /sd` or `mount auto sd0 /sd` | Request automatic identification and normal driver admission. |
| `mount exfat sd0 /sd` | Select exFAT explicitly. An unknown name fails without trying another driver. |
| `df` or `df /sd/path` | Report total and available blocks, bytes per block and current mode for all volumes or the volume containing a storage path. Installed namespace aliases resolve to their backing volume. |
| `fsck` or `fsck /sd` | Run each ready volume's diagnostic or check one exact mountpoint. Unsupported checks are reported. No repair is requested. |
| `sync` | Write back process files and flush block devices. Either failure makes the command fail. |
| `unmount /sd` | Retire an exact mountpoint. Open references and stream leases can prevent retirement. |

The monitor uses the storage owner throughout each command. It rejects projected
mount targets and conflicting claims. Automatic selection stops on ambiguous
primary signatures or probe I/O errors. If all primary probes report no match,
a manual request can recognize a validated exFAT backup boot region. Recovery
from a damaged primary remains read-only. Automatic USB insertion keeps its
original signature and removable-media policy.

`sync` does not eject media. For a managed USB volume, `unmount` queues an eject.
Use `usbmedia` to confirm the device is safe to remove. An active `/work` uses
the workspace owner's sync, unmount and write-disable sequence. Use
`workspace mount UUID` to activate a workspace.

## Read-only FAT media

Use `mount usb0 /vol` for automatic selection or specify `fat12`, `fat16` or
`fat32` between `mount` and the device. The explicit format must agree with
the data cluster count computed from the BIOS parameter block. See section 3.5
of the [Microsoft FAT specification](https://www.scs.stanford.edu/~zyedidia/docs/_other/fat.pdf)
for the FAT type calculation. A volume label is never used to choose a driver.

This first implementation accepts ordinary and removable block mounts. It
supports fixed FAT12/16 roots, FAT32 root chains, nested directories, empty and
fragmented files, ASCII 8.3 names, and checksum-matched VFAT long names decoded
to UTF-8. Use the displayed spelling for lookups. The VFS exposes one name per
entry. A malformed or oversized long name falls back to the short name when
possible. Legacy OEM code pages and case-insensitive lookup are outside this
version.

The driver validates volume bounds, table capacity, mirrored copies or the
selected FAT32 active table, and cluster ownership before publishing nodes.
It rejects cycles, shared clusters and file chains inconsistent with their
length. Validation covers reachable objects and does not repair lost chains.
Allocation counts come from the retained table. `df` reports zero available
blocks because files cannot be written. Driver-specific `fsck` and stream
handles are unavailable. Use VFS whole-file reads such as `cat`.

The shared four-volume budget includes exFAT. Each FAT volume supports up to
4,096 nodes including its root, 65,536 scanned directory slots, a 16 MiB
allocation table and 64 KiB clusters. Whole-file reads are limited to 64 MiB
and available heap. A mountpoint must fit 159 bytes, a component 255 bytes and
a full VFS path 1,023 bytes. The filesystem has no trusted local account
metadata, so the access guard denies non-root access. Boot, installed root and
managed workspace selection remain exFAT-specific.

The USB manager enables write callbacks only for a driver that opts in.
FAT drivers never request them, even on a write-capable device. The existing
exFAT driver retains its own write admission, quarantine and recovery rules.

## Mounting a volume

1. Select a driver. Boot, installation, workspace and diagnostic paths that
   require exFAT use `fs_driver_named("exfat")`. USB discovery uses `fs_probe`.
   Probes only read. An I/O error, no match or multiple matches stops discovery.
   A signature match does not validate the filesystem or authorize writes.
2. Pass the selected driver, absolute mountpoint, block view and admission mode
   to `fs_mount_block`. Use `fs_mount_image` for an immutable byte array.
   The dispatcher rejects duplicate or nested mountpoints, including reserved
   slots. Names such as `/usb1` and `/usb10` are independent.
3. The driver claims the device, validates the format and publishes VFS nodes
   under the existing storage owner. It calls `fs_bind_vfs` before marking the
   slot ready. The shared callbacks route local access checks and metadata
   persistence to the matching driver. A failed mount must retire partial nodes,
   release the claim and discard the slot.
4. Unmount by exact mountpoint. Keep the slot until leases, open files,
   directories, working directories and in-flight operations permit teardown.
   The device owner retains responsibility for sync, eject and write enablement.

| Admission | exFAT behavior |
| --- | --- |
| `FS_NORMAL` | Existing ordinary mount and recovery rules |
| `FS_BOOT_IMAGE` | Read-only block image with boot-local identities |
| `FS_CLEAN` | Refuse recovery requirements and avoid writes during admission |
| `FS_AUTHENTICATED` | Also require complete validated metadata for the installed root |
| `FS_REMOVABLE` | Existing portable media rules and removable write restrictions |

An unsupported or failed admission must fail without retrying a weaker policy.
The exFAT driver retains boot-region selection, allocation, sidecars, dirty
state, media error handling, recovery, diagnostics and flush ordering.

## Implementing a driver

The monitor and userspace snapshot share `fs_mount_at` enumeration. It omits
reserved slots and returns borrowed metadata. Do not retain the strings beyond
the storage window. Keep detailed filesystem diagnostics in the driver's
optional `check_print` callback.

Define an immutable [driver descriptor](../kernel/include/srvros/fs_driver.h)
and register it in [registry.c](../kernel/src/fs/registry.c). Choose a unique
name and a stable mount snapshot ID. Update consumers of that ID before
enabling discovery. A driver owns its slots and exposes them through a bounded,
allocation-free, I/O-free enumeration callback. Report reserved slots even while
unready. Borrowed paths and sources are valid only within the storage window.
The dispatcher keeps no second copy of the mount table.

- Resolve namespace aliases and apply VFS permissions before passing a storage
  path to the dispatcher. Check access and metadata persistence per volume.
  The VFS root and synthetic nodes retain their own rules.
- Supply only supported operations. Missing mutation hooks fail. Recheck media
  state inside the driver before writing. Mark a failure retryable only when
  replay is safe. Report replacement publication even when a later flush fails.
- Rename and replacement require the same driver **and** slot. A driver must
  also enforce its own filename, alias and subtree rules.
- Bind each open stream to its original operations table and backend handle.
  Hold the lease through a busy close. Check subtree conflicts across drivers.
  Direct memory views are optional and valid only with interrupts disabled and
  without a callback or yield.
- Keep format-specific checks outside the common interface. New format support
  requires its own image fixtures, corruption cases and admission tests.

## Verification

For FAT fixtures install dosfstools, mtools and exfatprogs. Run
`tools/host-env.sh make test-fat` for generated images and malformed variants.
With a built ISO tree, run `tools/host-env.sh python3 tools/fat_volume_smoke.py`
for USB mount, read, write-refusal, exFAT check, sync and remount in QEMU.

Run `tools/host-env.sh make -j2 test-filesystem test-exfat-metadata-restore
test-file-stream test-process-writeback test-usb-retire-block`. The dispatcher
fixture uses two synthetic drivers. The metadata fixture uses real exFAT and
VFS code on disposable media, including failed probes, read-only images,
credential filtering and projected roots. The stream fixture checks that
existing tokens remain usable when path lookup changes.

For additional coverage run `make test-exfat-import test-exfat-hardening
test-exfat-boot test-exfat-growth test-exfat-retirement test-exfat-crash
test-exfat-stream`. Use disposable VM media for boot and workspace testing.
See the [testing guide](testing.md) for the broader suite.

After building the normal ISO, run `python3 tools/sdhci_volume_smoke.py` to
exercise monitor commands against disposable QEMU media. The test hashes the
card before and after read-only access and a simulated controller failure.
