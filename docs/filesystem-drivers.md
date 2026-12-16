# Filesystem drivers

The kernel routes storage operations through [filesystem.h](../kernel/include/srvros/filesystem.h).
The first registered disk format is exFAT. Lookup, directory enumeration and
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
