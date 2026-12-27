# Filesystem roadmap

See [filesystem drivers](filesystem-drivers.md) for supported layouts, mount
commands and failure handling. Data-volume support alone does not qualify a
driver for an installed system.

| Milestone | Implemented | Remaining work |
| --- | --- | --- |
| 1. ext4 extent trees | Replace fragmented files through fresh multilevel trees and retire old allocations | Extend linear directory growth beyond the direct allocation limits |
| 2. ext4 directories and links | Preserve HTrees through leaf splits, root promotion, interior splits and moves. Create, rename and unlink symbolic links | Index new directories and compact sparse trees |
| 3. ext4 recovery | Replay JBD2 logs with up to 16,384 targets, including checksummed async commits. Recover fast commits for file mappings, creation, links, deletion, directory growth, HTree splits, paired directory moves and symbolic links. Recover updates to files undergoing truncation alongside orphan cleanup. Stage full data writes | Extend recovery to directories created or grown and then removed in one fast log |
| 4. ext2 and ext3 parity | Maintain HTrees and links. Recover ext3 deletions and truncations. Support wide journal records, checksummed async commits and up to 16,384 targets | Index new directories and compact sparse trees |
| 5. Streams and metadata | Stream reads and create new files by appending chunks on FAT and ext volumes. Persist mode, owner, group and second-resolution timestamps on writable ext volumes | Expand large-file limits, reduce pointer rewrites and extend timestamp handling |
| 6. Interoperability | Host and QEMU USB tests, independent filesystem checks and [physical writes across four partitions](machines/macbookair7-2-current.md#december-24-physical-usb-regression-on-the-merged-installer-branch) on Air7,2 | Extend hardware coverage to more devices and interrupted writes |
| 7. More formats | Explicit read-only ISO 9660 primary volume mounts and range reads | Add read-only NTFS and UDF with malformed-image tests |
| 8. Installation and boot | [Journaled ext4 by default](disk-installation.md#fresh-ext4-installation), legacy exFAT boot and recovery, external ext4 persistence on Air7,2 | Offline ext4 profile provisioning and export, internal-disk qualification, upgrade and rollback |

## Removable storage checks on Linux

Use a dedicated mounted test drive with at least 512 MiB free. Check its
identity and mountpoint with `lsblk -o NAME,SERIAL,SIZE,FSTYPE,MOUNTPOINTS`.
Use a local temporary filesystem that supports hard links for fixture trees.
Install e2fsprogs, exfatprogs, dosfstools, mtools and xorriso.

```sh
tools/host-env.sh make build/tests/ext2-write-host build/tests/fat-write-host test-exfat-stream
```

Set `EXFAT_DRIVER` to the executable named `driver` in the evidence directory
printed by that run. Set `MEDIA` to the verified mountpoint.

```sh
python3 tools/test_storage_media.py "$MEDIA" --exfat-driver "$EXFAT_DRIVER"
```

The test creates disposable regular files under a fresh temporary directory.
It checks exFAT stream bytes, simulates ext2/3/4 interruptions at commit,
and verifies FAT12/16/32 mutations. It flushes each image and requests cache
eviction before readback. All formatters and checkers operate on image files.

For guest coverage, prepare the [ext4 guest test](filesystem-drivers.md)
and supply the same mountpoint for the image directory.

```sh
SRVROS_TEST_MEDIA_DIR="$MEDIA" tools/host-env.sh python3 tools/ext4_volume_smoke.py
```

The guest sees an emulated USB controller. These runs exercise host storage
and the guest filesystem stack. Native USB transport, physical power failure
and boot recovery need separate hardware trials.
