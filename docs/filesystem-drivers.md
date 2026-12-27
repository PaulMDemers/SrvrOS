# Filesystem drivers

See the [filesystem roadmap](filesystem-roadmap.md) for current limits and media tests.

The kernel routes storage operations through [filesystem.h](../kernel/include/srvros/filesystem.h).
The registry includes exFAT, FAT12, FAT16, FAT32, ext2, ext3, ext4 and ISO 9660. Lookup, directory enumeration and
ordinary reads still use VFS nodes. The shared limit is ten mounted or
pending volumes. That leaves eight removable slots with both `/fat` and
`/work` active. The version 3 mount snapshot holds fifteen entries including
the base VFS and four installed projections. The syscall also accepts
version 1 (nine entries) and version 2 (eleven entries) buffers. It returns
the matching version when the visible list fits. Otherwise it returns
`SRV_ERR_OVERFLOW` and leaves the caller's buffer unchanged. Entry layout, syscall number and paths are unchanged.

## Automatic USB writes

At startup and on insertion, Files and the shell can write to clean FAT12,
FAT16, FAT32, portable exFAT, ext2, ext3 and ext4 volumes. The removable
media service checks the transport and asks the driver to validate the
volume. Readable volumes that fail the additional write checks stay
read-only. Use `df /usbN` to check the mode and eject before unplugging.
See [USB storage](usb-storage-2026-10-17.md) for device limits and the
specific FAT12 exception for a device without cache synchronization.

Discovery never performs journal recovery or orphan cleanup. A validated
pending FAT or ext2 transaction can expose its committed view read-only.
Ext3 and ext4 volumes that need recovery are refused. Explicit writable
mounts can perform recovery and may change the device during mount.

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
| `mount -w fat16 usb0 /vol` | Request a writable FAT mount. Requires an explicit FAT type and fails if writable admission is unavailable. |
| `df` or `df /sd/path` | Report total and available blocks, bytes per block and current mode for all volumes or the volume containing a storage path. Installed namespace aliases resolve to their backing volume. |
| `fsck` or `fsck /sd` | Run each ready volume's diagnostic or check one exact mountpoint. Unsupported checks are reported. No repair is requested. |
| `sync` | Write back process files and flush block devices. Either failure makes the command fail. |
| `unmount /sd` | Retire an exact mountpoint. Open references and stream leases can prevent retirement. |

The monitor uses the storage owner throughout each command. It rejects projected
mount targets and conflicting claims. Automatic selection stops on ambiguous
primary signatures or probe I/O errors. If all primary probes report no match,
a manual request can recognize a validated exFAT backup boot region. Recovery
from a damaged primary remains read-only. Automatic USB discovery requires
a primary signature and uses the removable-media policy.

`sync` does not eject media. For a managed USB volume, `unmount` queues an eject.
Use `usbmedia` to confirm the device is safe to remove. An active `/work` uses
the workspace owner's sync, unmount and write-disable sequence. Use
`workspace mount UUID` to activate a workspace.

## Cached exFAT descriptors

Ordinary descriptor I/O on block-backed exFAT files can exceed guest
memory. The [process cache](../kernel/src/process_cache.inc) is shared
across files and processes. Its 16 slots each cover a 1 MiB window with
16 independently populated 64 KiB pages. Slots are allocated lazily and
replaced in least-recently-used order. A separate 1 MiB zero buffer backs
gap writes. This budget excludes the block cache, filesystem metadata,
resident files, translation records, page tables and userspace buffers.

Opening a qualifying file larger than 8 MiB skips the VFS snapshot.
When an ordinary writer crosses the threshold, it commits the current
prefix before switching all live descriptions to the cache. The kernel
keeps offsets per open description and file size per live content object.
Page fills read only the requested pages. Full-page writes skip the read.
Partial writes preserve adjacent bytes. Dirty eviction, sync and last
close drain runs in increasing offset order. Check write, sync and close
results. A short transfer can precede an allocation or media error.

The [range backend](../kernel/src/fs/exfat_range.inc) walks contiguous
extents and fragmented FAT chains. For fragmented files the cursor stores
up to 256 cluster numbers (1 KiB) per live file. It doubles the spacing
between entries as the file grows and drops the index on shrink. Backward
seeks can restart at the nearest recorded cluster.

Extension uses the streaming allocator and orders data before length
publication. Shrink publishes the reduced
length before freeing the tail. Existing data pages are overwritten in
place. Applications needing whole-file replacement should sync a temporary
file and rename it. Cache eviction can persist part of a transaction before
an explicit sync. The filesystem provides no transaction rollback for those
writes. SQLite supplies its own journal and locking protocol.

The cache requires a single-link ordinary file with no extent alias,
fully initialized data and clusters up to 64 KiB. Internal metadata,
explicit RAM reservations and unlinked files can use the resident path.
Opening the first shared view on an eligible file also activates the
cache below 8 MiB. This covers growing SQLite WAL indexes.

### Demand-paged shared files

The [fault handler](../kernel/src/process_demand.inc) uses the same cache
as descriptors. Each slot has a supervisor window of dedicated physical
frames. The kernel reserves the requested user range and retains the file
without populating user page tables. It installs 4 KiB translations as
the process touches data. A first store requires write permission and
marks the corresponding 64 KiB cache page dirty.

Each slot tracks its user translations across address spaces. Writeback
revokes them before disk I/O so later stores fault again. Eviction removes
all remaining aliases before reusing the frames. The CPU0 implementation
invalidates active translations immediately. Switching address spaces
reloads CR3. Removing the final alias in an otherwise empty user page
table also retires that table from the address space. A sequential scan
can therefore cross the 256-table tracking limit without keeping a table
for every 2 MiB of file it visited. A child inherits the reservations and
builds its own translations on access. Partial unmap and protection changes preserve
file offsets. Closing a descriptor leaves its views valid.

Open-file unlink and replacement of a live target can still require
enough memory to pin the entire file. A private mapping copies only its
requested range. Other drivers and the separate streaming API retain
their existing behavior. See the [mapping limits](posix-supported-profile.md#shared-regular-file-mappings).

## Streaming files

FAT12/16/32, ext2/3/4 and ISO 9660 implement the read side of
`SYS_FILE_STREAM`. Open a reader, issue positional reads of up to 64 KiB,
and close the token. Reads stop at EOF. Sparse holes and unwritten blocks
return zeroes. The driver retains a lease on the file and prevents a
conflicting mutation or unmount while it is open.

On writable FAT12/16/32 and ext2/3/4 mounts, use
`SRV_FILE_STREAM_CREATE_APPEND` with a new pathname and creation mode,
then send `SRV_FILE_STREAM_APPEND` requests of up to 64 KiB. Check the
returned byte count, sync and close. Close also releases a failed handle.
Reopen a reader to verify the result. The call refuses existing names.
A successful create publishes an empty file and each successful append
commits another prefix. For atomic publication of an entire transfer, write
a temporary file and rename it after verification.

Each append preserves complete data blocks, writes a partial tail and new
data to fresh space, and journals the switch. FAT replaces the predecessor
link or first cluster. Ext rebuilds the block pointers or extent tree and
retires the superseded blocks. Allocation metadata grows with the file,
but the kernel buffers only a chunk and tail of payload. Keep free space
for these replacements and the filesystem's recovery log. After an uncertain
I/O failure, close the stream and remount for recovery before resuming work.

The 64 MiB limit still applies to whole-file operations. FAT streams use
the 32-bit directory size field. Ext streams accept up to 512 MiB within
the shared mapping budget. Ext2 and ext3 also require the block map to
fit the direct, single-indirect and double-indirect pointers. FAT retains
synthetic permissions and root-only access. Ext records 32-bit owner and
group IDs and ordinary permission bits on stream creation.

Run `tools/host-env.sh make test-volume-append` with e2fsprogs, dosfstools
and mtools. The fixtures cross 64 MiB, measure additional driver heap,
simulate interrupted appends and verify the files with independent readers.
The ext4 guest smoke also tests FAT16 and ext4 stream creation, append,
sync, close and readback after remount.

## ISO 9660 media

Use `mount iso9660 usb0 /vol` on a data image with 2,048-byte logical
blocks. Selection is explicit because a repartitioned drive may retain
a stale volume descriptor. The driver reads the primary tree, strips
the `;1` file version and a trailing dot, and preserves stored case.
It checks dual-endian fields, directory parents, bounds, duplicate names
and directory cycles. It accepts a single volume and contiguous records.
Joliet, Rock Ridge extensions, alternate versions, multi-extent files and
interleaving are outside this implementation. All mounts are read-only.
Run `tools/host-env.sh make test-iso9660` with xorriso installed.
See [ECMA-119](https://ecma-international.org/publications-and-standards/standards/ecma-119/).

## Ext2 media

Use automatic detection or name the driver explicitly. For example, on a
device containing an ext2 filesystem, run

```text
mount ext2 usb0 /vol
df /vol
ls /vol
cat /vol/README
unmount /vol
```

Manual mounts default to read-only. Removable ext2 mounts can be
writable after transport and ownership checks. The driver provides no
repair, boot-image or workspace hooks. The mount snapshot reports `SRV_MOUNT_EXT2` and sets
`SRV_MOUNT_READONLY` for read-only mounts. Free blocks come from the volume.
Available blocks are zero unless the mount accepts writes.

The driver accepts clean revision 0 and 1 filesystems with 1, 2 or 4 KiB
blocks. See the [ext2 layout reference](https://cdn.kernel.org/doc/html/latest/filesystems/ext2.html)
for the on-disk structures. It reads regular files, nested directories, hard-linked names
and sparse files using direct, single-indirect and double-indirect blocks.
Names are case-sensitive. Read-only mounts present synthetic permissions.
Hard links have separate VFS identities. The ext family also accepts
indexed directories and symbolic links as described below for ext4.

Admission checks group layout, allocation bitmaps for referenced objects,
block ownership, directory records, parent links and link counts before
publishing the tree. A failed read or inconsistent tree aborts the mount.
These checks cover reachable entries and do not replace an offline
`e2fsck`. The driver declines journaled filesystems, extents, unsupported
features, external attribute blocks, special files and names containing control bytes. Encountering any
of these in the reachable tree refuses the entire mount.

Each classic ext2 mount supports at most 1,024 block groups, 16,384 nodes, 16 MiB of
directory data and 1,048,576 mapped logical blocks including holes. The mountpoint must fit in 159 bytes and complete paths must fit
in 1,023 bytes. The ext3 and ext4 mount limit remains 4,096 nodes.
The four-volume budget is shared across all drivers.

### Ext2 writes and explicit recovery

Use a disposable volume on a device with writes enabled and reliable parent
flushes. A writable mount replays a pending SrvrOS transaction before use.

```text
mount -w ext2 usb0 /vol
write /vol/Note.txt hello
sync
unmount /vol
```

Writable admission additionally requires Linux-format inodes, a primary
superblock, a device block size of at least 512 bytes dividing the filesystem
block size, consistent group and superblock counts, and no unaccounted blocks
or inodes. The driver refuses mutations of immutable and append-only inodes.
Only root-owned creation requests are supported. Writable ext2/3/4 mounts
persist regular file and directory modes, Linux 32-bit owner and group IDs,
and second-resolution access, modification and change times through the
journal. Explicit time updates are limited to 1970 through the signed
32-bit cutoff in 2038. Ownership changes clear set-ID bits. Hard-linked
names are refreshed after commit. The local access guard continues to
deny unprivileged access to these removable volumes.

Root can create, overwrite, truncate and unlink regular files, create and
remove empty directories and rename files or entire directory trees within
one mount. Updating a hard-linked file updates all its names.
Linear directories reuse slack or grow up to 12 direct blocks. Existing
larger linear directories may use available slots. Indexed directories use
the HTree writer described below for ext4. A whole-file rewrite
requires free space for the entire replacement and its indirect blocks.
Writing a sparse file materializes its holes.

A regular file can replace a regular file. A directory can replace an empty
directory. Replacement reuses the destination record and drops only that
name of the displaced inode. Renaming two names of the same inode succeeds
without changing either name. The rename syscall supports replacement.
The desktop file-change operation continues to refuse occupied destinations.

Directory moves update `..` and both parent link counts as needed. VFS nodes
keep their identities and receive new paths together. A writable mount
reserves 1,024 bytes per node for these paths. Moves reject busy subtrees,
type mismatches, nonempty target directories, cycles and any move that would
make a descendant path too long.

### Ext2 recovery after interruption

**Reopen the disk in this version of SrvrOS before using another writer,
repair tool or discard operation.** A normal mount shows the committed
tree without modifying the disk. If the console reports
`journal=pending-read-only`, unmount it and run
`mount -w ext2 usb0 /vol` with the appropriate device and path.
`journal=replayed` means the committed metadata has been flushed and
the log cleared. Unmount before checking with `e2fsck -fn`.

Each mutation uses a temporary SrvrOS redo log on ordinary classic ext2.
No formatting or reserved partition is required. The log covers both
parents, the moved directory's `..`, displaced inode, link counts,
bitmaps and free counts in a single rename. New data, pointer blocks
and directory growth use fresh space. The driver flushes these blocks,
the index and both metadata images before publishing a duplicated commit
record. Before commit the old tree remains intact. Once a valid record
is present the new tree wins, even if the call never returned success.
The driver marks the primary superblock dirty, applies the metadata,
flushes it, flushes the clean superblock and finally clears the record.
Replay can itself be interrupted and repeated.

The driver checks CRCs, volume identity and current metadata against
the logged images. It validates ownership and traverses both trees before
replay. Log storage must be free in both views. Home blocks must be
metadata in both. Conflicting records, failed validation or a dirty
volume without a valid log prevent mounting. Preserve a copy for offline
diagnosis if recovery is refused. A failed transaction stops further
file I/O on that mount until unmounted.

A transaction can touch up to 80 existing metadata blocks. For N such
blocks it needs one free locator among 32 probe positions, plus 1 + 2N
free non-probe blocks for the index and images. New allocations skip the
probes. Free space reported by `df` includes this temporary space.
If the log cannot fit, the operation fails without publishing changes.
The protocol assumes exclusive access, reliable flush ordering and
atomic writes of the sectors containing the commit copies. CRCs detect
damage but provide no authentication. Other ext2 implementations may
reuse the free blocks and do not understand the log. The ext2 log is independent of the
internal journal on ext3 volumes.

Run `tools/host-env.sh make test-ext2 test-ext2-write` with e2fsprogs installed. The tests
build disposable filesystems, verify them with `e2fsck -fn`, then check
readback, error cleanup and unchanged read-only disk hashes. Writable tests
also use `debugfs`, check remounts and inject failures, torn writes and
power cuts during both mutation and replay.
With a staged ISO tree, run the following to exercise the rename syscall
and two write-enabled USB devices with an exFAT system in QEMU. The
smoke test adds its guest program to a temporary copy of the initramfs.
It moves a private file between ext2 volumes, checks source removal and
destination contents and mode `0600`, then checks both volumes offline.

```sh
tools/host-env.sh make build/userspace/test_ext2_rename_guest.elf build/tests/ext2-write-host
tools/host-env.sh python3 tools/ext2_volume_smoke.py
```

## Ext3 media

Use automatic detection with `mount usb0 /vol` or select ext3 explicitly.

```text
mount ext3 usb0 /vol
df /vol
cat /vol/README
unmount /vol
```

Manual mounts default to read-only. Removable ext3 mounts can be
writable with a clean internal journal. Neither discovery nor an ordinary
manual mount replays or clears an existing journal. The mount snapshot uses `SRV_MOUNT_EXT3` and
sets `SRV_MOUNT_READONLY` for read-only mounts.

### Ext3 writes and explicit recovery

On a write-enabled device use an explicit writable mount to allow
recovery and mutation. This may change the disk during the mount.

```text
mount -w ext3 usb0 /vol
write /vol/Note.txt hello
sync
unmount /vol
```

Ext3 shares the ext2 writable admission checks and supports whole-file
replacement, directory moves and replacement renames. The fixed 80-block
ext2 metadata index applies only to ext2.
SrvrOS uses the existing internal journal. Each successful mutation has
a durable commit even if its contents still reside in the journal.

### Ordered writes and full data journaling

By default SrvrOS writes new contents, indirect blocks and directory
growth to fresh blocks. It flushes those blocks and the journaled metadata
before publishing the commit.

SrvrOS honors the ext3 superblock default `journal_data` and the per-inode
`EXT3_JOURNAL_DATA_FL` flag. New files and directories inherit the flag
from their parent. These settings are independent of checksum selection.
For example, to enable full data journaling on a disposable, unmounted
ext3 image from Linux, use `tune2fs -o journal_data volume.img`. Mount it
with the same `mount -w ext3` command in SrvrOS.

Full data mode journals every new data and pointer block before writing
it to its final location. Writes of up to 64 filesystem blocks share
a transaction with their metadata. Larger writes can span multiple
transactions up to the 64 MiB whole-file limit, even when the file
is larger than the journal. The volume needs room for the complete new
block map alongside the old file.

For larger writes SrvrOS first checkpoints any outstanding transactions.
It reserves fresh blocks in memory and journals and checkpoints them in
batches of up to 60 blocks. One final transaction publishes the allocation
maps, inode and directory changes and retires the old blocks. Until that
commit, recovery preserves the previous file or leaves the new name
absent. After it, all hard links see the complete new contents.

Each intermediate descriptor carries a marker, block count and CRC32C
in unused space after the last tag. Other JBD readers can replay those
images to their still-free destinations. SrvrOS checks the marker and
validates the original filesystem without the staged images. It discards
the isolated batch only if every committed target is free. The final
metadata transaction follows normal replay rules and must fit in the
journal together with its descriptors and commit records.

When the journal advertises the JBD revoke feature, SrvrOS can keep up
to eight transactions outstanding. Reads see the latest committed data
and metadata, including through hard links. Retiring a logged block adds
a revoke record so replay cannot overwrite a file that reuses it.
SrvrOS checkpoints at eight commits, at 40 or more retained blocks after
a commit, before a multi-transaction write, or on clean
unmount. It flushes those writes before retiring the log and clearing
the recovery flag. Without the revoke feature, SrvrOS checkpoints each
mutation immediately.

`sync` flushes the device. Always unmount before moving the disk to another
system. A failed operation can be committed even if the caller did not
receive success. Unmount and recover before retrying.

### Multiple transactions and revokes

Recovery follows consecutive transaction sequences from the journal tail
across ring and sequence-number wraparound. It collects descriptor and
revoke records until each commit. A committed revoke cancels images for
that block from the same or earlier transactions. A later committed image
can replace it. Changes in a prepared transaction ending in a zero commit
slot are ignored, including revokes.

SrvrOS validates the surviving images, allocation counts, journal ownership
and resulting directory tree before replay writes begin. File payload
and pointer blocks must belong to an inode using full data journaling.
Recovery can be interrupted and repeated. The console reports
`journal=replayed` after successful recovery. If recovery is refused,
preserve a copy and use an ext3-aware offline recovery tool. SrvrOS does
not perform general filesystem repair.

### Optional journal checksums

SrvrOS preserves the journal checksum settings. It supports unchecked journals
and these mutually exclusive checksum formats.

| Journal feature | Protection |
| --- | --- |
| Compatible checksum v1 | CRC32 over each transaction's descriptors and logged images. Revoke records and the journal superblock are outside this checksum. |
| Incompatible checksum v2 | CRC32C for the journal superblock, descriptors, revokes and commits, with 16-bit truncated CRC32C image tags. |
| Incompatible checksum v3 | The same control block checks with full 32-bit CRC32C image tags. |

Ext3 and ext4 accept the [JBD2 async commit flag](https://docs.kernel.org/filesystems/ext4/journal.html)
with checksum v2 or v3. SrvrOS retains the flag and uses ordered, synchronous
commit barriers for its own writes. An async journal without these checksums
or with a damaged transaction requires external recovery.

The scanner checks logged images before applying revokes or accepting a
transaction. A checksum mismatch refuses recovery. Checksums do not
authenticate the disk or protect file contents after checkpoint.

### Supported ext3 layout

The driver accepts revision 1 filesystems using classic block maps
and 1, 2 or 4 KiB blocks. It shares the ext2 reader's file types, name
rules, size limits and four-volume budget. The hidden journal counts
toward the mapped block limit. Its data and indirect blocks are checked
for allocation and exclusive ownership before the visible tree is read.
The ext2 recovery log is never scanned or replayed on ext3.

The supported [journal format](https://docs.kernel.org/filesystems/ext4/journal.html)
is an internal JBD v2 superblock on inode 8, with a matching UUID and
block size, a single user and first log block 1. Revoke records and journal
checksums are optional. The journal must contain at least 1,024 blocks
without holes and fit through double indirection. Journal errors, external journals,
extents and unsupported features prevent admission.

The scanner supports multiple descriptors per transaction, narrow and
wide tags and revoke entries, and escaped magic values. Ext3 and ext4
reject addresses with nonzero high words. The scanner examines at most
one ring traversal and 65,536 log blocks, with at most 65,536 combined
tags and revoke entries and 16,384 distinct targets. The log indexes
targets by home block. Each commit processes only the targets touched
in that transaction. Image pairs are allocated on demand, up to 128 MiB
at the maximum target count with 4 KiB blocks. Available memory and
usable journal space can limit recovery earlier.

An atomic metadata update can span multiple descriptors under one commit.
Before emitting any part of the transaction the writer checks that the
remaining journal space can hold all dirty images, descriptors, any
revoke record, the commit and a zero end marker. If memory or journal
space runs out during a mutation the driver stops further writes on the
mount. Unmount and recover before retrying. Use trusted, exclusively owned media
with reliable flushes and atomic writes of the sectors containing the
journal header, descriptor header, commit header and recovery flag.

Run `tools/host-env.sh make test-ext3 test-ext3-write test-ext3-revokes test-ext3-data test-ext3-large test-ext3-metadata`
with e2fsprogs installed. These tests exercise interrupted writes and replay and exchange
journal records with `debugfs` and `e2fsck`. With a staged ISO tree and
the host test binary built, `tools/host-env.sh python3 tools/ext3_volume_smoke.py`
checks read-only disk hashes, recovery, writes and remounts in QEMU.

## Ext4 media

Manual ext4 mounts default to read-only. Select the driver with
`mount ext4 usb0 /vol` or use automatic detection with `mount usb0 /vol`.

```text
mount ext4 usb0 /vol
df /vol
ls /vol
cat /vol/README
unmount /vol
```

Automatic USB writes require a clean internal journal and successful
validation. Supported ext4 volumes without a journal stay read-only.
Read-only mounts report zero available blocks and refuse media requiring
recovery. The live boot image and the selected exFAT workspace use
separate admission paths.

### Installed ext4 system

For a [fresh installation](disk-installation.md#fresh-ext4-installation),
the boot selector passes the matching GPT partition to the ext4 driver
with `FS_CLEAN` or `FS_AUTHENTICATED`. Both require a writable, clean
journaled volume. Pending replay or orphan cleanup stops boot. The driver
allows native credentials on an ext4 volume only when it was admitted as
the installed system at `/fat`. Mounting a data volume does not grant that role.

### Writable ext4 and recovery

Use `mount -w ext4 usb0 /vol` on a backed-up data volume with an internal
journal and working device write and flush operations. This request can
change the disk during mount. SrvrOS scans the committed
[JBD2](https://docs.kernel.org/filesystems/ext4/journal.html) transactions
and revokes, verifies the resulting metadata and block ownership in memory,
then checkpoints the validated changes before exposing the volume.
Unsupported logs or layouts fail admission. Preserve the image and use
an offline ext4 recovery tool if replay fails.

The writer supports file creation, whole-file replacement, unlink, directory
creation and removal, moves and rename over existing destinations. It
writes fresh data before committing metadata, so replacements need room
for both versions. Each operation checkpoints before returning success.
On an uncertain write or flush failure, stop using the mount and remount
for recovery. The fault tests model interrupted calls and half writes.
They cannot guarantee recovery from arbitrary media corruption or a
device that acknowledges a flush before persisting the data.

- The writer first tries to fit regular files in four inline extents.
  When needed it builds a new checksummed extent tree and reclaims the
  old data, unwritten allocations and tree blocks at commit. Linear
  directory growth still requires a spare inline extent and at most 12 blocks.
- The default and per-inode full data journaling settings use the same
  staged write protocol as ext3. A mount without a journal is read-only.
- Both narrow and wide journal tags are accepted for 32-bit block addresses.
  The shared journal scan limits apply. External journals and general
  Linux filesystem repair are unsupported.

### Ext4 fast commits

Volumes created with `mke2fs -O fast_commit` reserve a suffix of the
internal journal for [fast commits](https://docs.kernel.org/filesystems/ext4/journal.html).
The driver excludes this space from full transactions and ring traversal
even when the journal flag is clear. The normal ring must still have at
least 1,024 blocks. SrvrOS writes full transactions and clears the active
journal flag when retiring the log. It preserves the filesystem feature
and the reserved blocks.

On an explicit writable mount, the driver checks the transaction ID,
record lengths and CRC32C tails before applying the fast log. It supports
metadata updates to regular files and symbolic links, along with the
following structural changes.

- Add or delete file ranges, resize a file with its inode snapshot, and
  rebuild checksummed extent trees while preserving holes and unwritten
  allocations.
- Create files, add and remove hard links, move files through ordered link
  and unlink records, and reclaim files after their last link disappears.
- Create directories with their own dot entries and remove empty directories.
  Grow linear directories, including the root and directories created in
  the same log. Rebuild fragmented extent trees once per grown directory.
- Compact or split HTree leaves, promote a full root and split interior
  nodes up to one interior level. Subsequent records use the updated
  index and block map.
- Pair directory LINK and UNLINK records in either order. A move between
  parents rewrites `..`, updates both parent link counts and seals the
  directory block or HTree root. Each pair for an inode must finish before
  the next starts. Unpaired links, cycles and unreachable subtrees fail
  validation before publication.
- Create, rename and unlink symbolic links. New targets of 1–59 bytes
  occupy the inode. Targets of 60–1,023 bytes require one initialized
  ADD_RANGE at logical block zero. Recovery checks the target and its
  terminator without following the link. Existing targets cannot be
  rewritten through a metadata update.

[Linux ext4](https://github.com/torvalds/linux/blob/master/fs/ext4/namei.c)
marks directory renames ineligible for fast commit. Linux directory
renames continue through full JBD2 replay. The paired directory records
above are tested with synthetic logs.

The driver stages new directory blocks, index nodes and extent metadata
in memory. A directory snapshot may report the initial or final size.
Only replayed entries determine how many blocks to allocate.

For structural changes the driver validates the original tree, assembles
the new block maps and names in memory, and validates ownership and link
counts again. It writes a replacement full JBD2 transaction into unused
contiguous ring space. After flushing the commit, it switches the journal
header to that transaction before checkpointing home blocks. Recovery
requires the sector containing the journal header fields to be atomic.
If the replacement does not fit, the original logs remain intact.

When the committed journal view contains an active orphan chain or
orphan file, the replacement transaction also reclaims unlinked files,
finishes interrupted truncations and clears both trackers. This applies
to metadata-only fast commits as well. Orphan allocations stay reserved
while the driver applies fast records. Cleanup drops earlier journal images
of extent nodes it frees. The final walk rechecks ownership and journal
targets. If the combined transaction cannot fit, the driver refuses the
mount before writing.

A linked regular file undergoing truncation can itself receive fast
metadata updates, link changes and range edits. Replay starts with the
portion of its map below the recorded EOF. A deletion can span extents
already discarded by the truncation. Replay reserves the original blocks
until all allocations are decided, then retires the old extent tree and
clears slack at the recovered EOF. A queued edit to a retired node is
discarded. Removing the last name reclaims the file and cancels new
reservations after verifying the final link count.

To extend a file across a partially filled data block, the log must
replace that block or make it a hole. This prevents exposing discarded
bytes. A retained mapping must keep its physical block, logical offset
and unwritten state. Use external recovery for conflicting allocations,
fast records targeting an already unlinked orphan, deletion of a directory
created or grown in the same log, deeper indexes, symlink target changes,
protected files or unsupported records. The recovery plan allows up to 4,096 changed
inodes, 16 MiB of record payload and 1,048,576 combined file-map slots
and range updates.

Run `tools/host-env.sh make test-ext4-fast` to test structural replay,
interrupted writes and flushes, and rejection of invalid mappings and
names. Growth fixtures interleave three directories on 1, 2 and 4 KiB
filesystems and force HTree root promotion and interior splits at 1 KiB.
The tests compare range updates and new files against e2fsck
directly. For the nested-directory fixture, e2fsck 1.47.2 reports no
directory space when replaying the original fast log. Direct replay of
the synthetic symlink records with that version also loses the inline
link and leaves unattached inodes. The tests verify
that e2fsck can replay the replacement JBD2 transaction and check the
result with `e2fsck -fn`.

The combined orphan tests cover both tracking formats separately and
together. One fixture places the active markers only in a preceding
committed superblock image. At 1 KiB the tests interrupt each write and
flush of that combined recovery. They also check hard links, zeroing past
EOF, malformed checksums, conflicting allocations and a full journal.
The same-inode cases replace a partial block, restore a sparse map with
an unwritten extent, rename a hard link, shrink again and truncate to zero.
They verify the contents through both names and check that discarded
blocks are free after independent replay.

Run `tools/host-env.sh make test-ext-recovery` for large transactions,
scan limits and fast-commit replay. The tests interrupt checkpoints and
check the recovered filesystems with `e2fsck -fn`. They compare SrvrOS and
e2fsck replay from the same image for standalone fast commits and for a
file move followed by a fast commit. For a replacement followed by a fast
commit, e2fsck 1.47.2 reports a superblock checksum error when replaying
both logs from the original synthetic image. The independent replacement
test starts after the first superblock write. SrvrOS recovery tests start
before that write.

### Orphan recovery on ext3 and ext4

An interrupted deletion can leave a file allocated after its last name
disappears. Only an explicit writable mount can recover active
[orphan lists or files](https://docs.kernel.org/filesystems/ext4/orphan.html).
Both drivers follow the classic inode chain. Ext4 also checks orphan file
blocks, including their magic and any enabled metadata checksums. Both
tracking methods may be active together.

Before writing, the driver checks the journal overlay, directory tree,
block ownership, allocation counts and up to 4,096 distinct orphan inodes.
The directory walk must account for every link to each tracked regular
file. Cycles, duplicates, protected files, inconsistent link counts and
unsupported inode layouts prevent mounting.

With an active fast log, ext4 stages cleanup during replay as described
above. Otherwise the driver checkpoints incoming transactions before
reclaiming unlinked files and finishing interrupted truncations. The recorded
inode size determines the surviving prefix for every hard link. Recovery
removes mappings beyond EOF, updates indirect blocks or extent nodes,
and zeroes the unused suffix of the last initialized block. Holes and
unwritten extents within the file still read as zero.

All edits and marker removal commit in one journal transaction before
publishing paths. The transaction must fit the journal and target budget.
Recovery allows up to 1,048,576 additional block slots across tracked
linked files. Larger jobs and unsupported layouts require Linux recovery tools.
Run `tools/host-env.sh make test-ext-orphans` to exercise recovery,
interrupted writes and flushes, malformed records and wide ext3 journals.

### Supported layouts

The reader accepts revision 1 extent-based filesystems with directory
file types, sparse superblocks and 1, 2 or 4 KiB blocks. It supports
32-byte and 64-byte group descriptors, flexible block groups, lazy bitmap
initialization, an optional internal journal and an optional orphan file.
Block counts and physical addresses must fit in 32 bits.

Regular files, directories, case-sensitive names and hard links
share the ext2 reader's VFS representation and size limits. Holes and
unwritten extents read as zeroes. The driver validates the extent tree,
allocation maps, block ownership, directory entries and link counts
before publishing any paths. When enabled, it verifies
[ext4 metadata checksums](https://docs.kernel.org/filesystems/ext4/checksums.html)
using the stored checksum seed or the filesystem UUID. These checks do
not cover ordinary file data.

Both linear and [HTree directories](https://docs.kernel.org/filesystems/ext4/directory.html)
are supported. At mount time the reader checks the index root, up to one
interior level, ordered hash boundaries, checksums when present and unique
coverage of every directory block. It enumerates all leaves into the VFS.
Lookups use the complete names, so hash collisions preserve distinct names.

Writable ext2, ext3 and ext4 mounts preserve existing HTrees. The writer
routes a new name using the directory's legacy, half-MD4 or TEA hash,
filesystem seed and signed or unsigned byte convention. It first reuses
space in the selected leaf. If necessary it packs live records together,
splits the leaf by occupied bytes and inserts a hash boundary. An odd
boundary marks a collision spanning two leaves. A full root can gain an
interior level, and a full interior node can split into two. Existing
leaves keep their physical addresses. Growth needs spare space for new
blocks and replacement pointers or extent nodes.

The transaction covers the directory map, separators, affected leaves,
parent updates and checksums. Fresh ext2 blocks are written before commit
so recovery only replays metadata shared by both directory versions.
Deletion frees space within a leaf. It does not collapse the tree. New
directories start linear. Automatic conversion to indexed form and trees
with more than one interior level remain unsupported.

The writable tests interrupt an insertion at every flush, verify the
index depth after recovery and use `e2fsck -fn` and `debugfs htree_dump`
to check the result. The 1 KiB fixtures also exercise root promotion,
interior splits, renames and moving an indexed directory to another parent.
Use `SRVROS_HTREE_WRITE_CUTS=1 tools/host-env.sh make test-ext4-write`
to interrupt every individual write in the 1 KiB split fixtures, including
half-block writes.

The reader follows [symbolic links](https://docs.kernel.org/filesystems/ext4/ifork.html)
stored in the inode or in extents. Relative targets start at the containing
directory. Absolute targets start at the root of the mounted ext4 volume.
For example, a link to `/notes` on `/vol` opens `/vol/notes`. An attempt to
step above the volume root fails. Links may point to directories and appear
in intermediate path components. Dangling links and loops remain visible
in directory listings but fail lookup. The monitor marks links with `@`
and libc reports `DT_LNK` in directory entries. Link targets must fit in
1,023 bytes. Lookup stops after 40 links or 1,024 component steps.

With a matched kernel and libc, `stat()` follows the final link and
`lstat()` reports the link itself. `readlink()` copies the stored target
without a terminating NUL and truncates it to the supplied capacity.
These queries use the `SRV_PATH_LSTAT` and `SRV_PATH_READLINK` operations
of `SYS_PATH_CONTEXT`. The `SRV_PATH_SYMLINK` operation lets root create
short and block-backed links through `symlink()` on writable ext mounts.
Unlink and rename operate on the final link itself.

The entire mount fails on unsupported layouts, including device nodes,
large_dir, legacy block maps in visible files, external extended attribute
blocks, inline data, preallocation beyond the end of a file, bigalloc,
encryption and case folding. Use a dedicated data volume containing
supported file types.

Run `tools/host-env.sh make test-ext4 test-ext4-links test-ext4-write` with e2fsprogs
installed. With a matched staged ISO tree, the following commands test
clean, recovery-required and indexed volumes in QEMU. The harness
compares whole-disk hashes for read-only boots and checks recovered
files and writes with `debugfs` and `e2fsck`.

```sh
tools/host-env.sh make build/tests/ext2-write-host build/userspace/test_ext4_links_guest.elf
tools/host-env.sh python3 tools/ext4_volume_smoke.py
```

## FAT media

Use `mount usb0 /vol` for automatic selection or specify `fat12`, `fat16` or
`fat32` between `mount` and the device. The explicit format must agree with
the data cluster count computed from the BIOS parameter block. See section 3.5
of the [Microsoft FAT specification](https://www.scs.stanford.edu/~zyedidia/docs/_other/fat.pdf)
for the FAT type calculation. A volume label is never used to choose a driver.

The driver accepts ordinary and removable block mounts. It
supports fixed FAT12/16 roots, FAT32 root chains, nested directories, empty and
fragmented files, ASCII 8.3 names, and checksum-matched VFAT long names decoded
to UTF-8. The VFS exposes the stored spelling of each name. On read-only
mounts a malformed or oversized long name falls back to the short name when
possible. Legacy OEM code pages remain unsupported.

Within a FAT mount, lookup, creation and rename comparisons use Unicode 17
default full case folding. For example, `Straße` and `STRASSE` refer to the
same entry. Mountpoint spelling is exact. Folding does not apply Unicode
normalization or locale-specific Turkic mappings. Mounts reject ambiguous
folded names. External FAT implementations may use different comparisons.

The generated table uses the common and full mappings from
[Unicode CaseFolding.txt](https://www.unicode.org/Public/17.0.0/ucd/CaseFolding.txt).
To reproduce it, run `python3 tools/generate_fat_fold.py CaseFolding.txt`
and redirect stdout to `kernel/src/fs/fat_fold_data.inc`. The generator checks
the source digest. Ordinary builds and tests work offline.

The driver validates volume bounds, table capacity, mirrored copies or the
selected FAT32 active table, and cluster ownership before publishing nodes.
It rejects cycles, shared clusters and file chains inconsistent with their
length. Validation covers reachable objects and does not repair lost chains.
Allocation counts come from the retained table. On read-only mounts `df`
reports zero available blocks. Driver-specific `fsck` is unavailable.

FAT mounts count against the shared six-volume budget. Each FAT volume supports up to
4,096 nodes including its root, 65,536 scanned directory slots, a 16 MiB
allocation table and 64 KiB clusters. Whole-file reads are limited to 64 MiB
and available heap. A mountpoint must fit 159 bytes, a component 255 bytes and
a full VFS path 1,023 bytes. The filesystem has no trusted local account
metadata, so the access guard denies non-root access. Boot, installed root and
managed workspace selection remain exFAT-specific.

### FAT writes

At startup and after insertion, USB discovery requests write access to
clean FAT12, FAT16 and FAT32 volumes. A readable volume that fails the
stricter write checks stays read-only. Manual FAT mounts default to
read-only. Check the resulting mode with `df /usbN`.

For an explicit writable mount on a device already enabled for writes,
use the matching type. A disposable FAT16 session might begin with

```text
mount -w fat16 usb0 /vol
write /vol/NOTE.TXT hello
sync
unmount /vol
```

The device must support writes and parent flushes. Its block size must be at
least 512 bytes and divide the FAT logical sector size evenly. For example,
a 4096-byte FAT sector can span eight 512-byte device blocks. Admission
requires one allocation table or two matching mirrored tables, no unclaimed
allocated clusters, valid long-name sequences and clean FAT16/32 status.
If a FAT12 boot sector reports both a 16-bit and a 32-bit sector count,
they must match. The filesystem ends at the declared sector count even
when the USB disk reports more space.
FAT32 requires matching full boot sectors at 0 and 6 with FSInfo at 1 and 7.
A single FAT32 table may explicitly select table zero. A two-table volume
with mirroring disabled remains read-only.
The switch leaves device policy and exFAT admission and recovery unchanged.

Root can create, overwrite, truncate and delete regular files, create and
remove empty directories, and rename files or whole directory trees within
one mount. A regular file can replace another regular file. A directory can
replace an empty directory. Replacement retains the destination spelling and
short alias and reuses its directory slots, including in a full fixed root.
The source inode follows the move. New destinations and case-only renames
need a separate run of slots. The desktop's guarded file-change operation
continues to refuse an occupied destination. Use the rename syscall for
replacement.
Moving into a descendant or moving or deleting a busy tree is refused.
The driver updates the parent link on a directory move. Subdirectories and
the FAT32 root grow on demand. The FAT12/16 root has a fixed slot count.

The driver stores simple names in 8.3 form where possible. For mixed case, spaces and longer names it writes
VFAT UTF-16 entries and a checksum-linked numbered short alias. Components
may contain up to 255 UTF-8 bytes. Trailing spaces, trailing periods, invalid
UTF-8 and FAT-reserved characters are rejected. Read-only attributes
are honored. POSIX metadata persistence remains unsupported.
Timestamps are not updated.

Whole-file writes need enough free space for a separate replacement chain
and are limited to 64 MiB. A failed mutation or barrier stops further file
I/O on the mount. Unmount and check the result before retrying.

### Recovery on existing FAT volumes

Use the usual explicit writable mount, for example `mount -w fat16 usb0 /vol`.
SrvrOS automatically journals FAT12, FAT16 and FAT32 changes on volumes
that pass writable admission and have at least 32 clusters. Logical sector
sizes of 512, 1024, 2048 and 4096 bytes work with one or two FATs.
No formatting, boot sector edits, permanent file or free root directory slot
is needed for the journal. USB discovery never replays a transaction.
It presents a validated pending journal as a read-only overlay. Only
an explicit writable mount may apply that journal.

**After an interruption, open the volume in SrvrOS first.** Until recovery
finishes, keep other writers and repair tools away. They may reuse free
clusters holding a pending transaction or interpret partially applied changes
as corruption. FAT16/32 clean bits do not indicate journal status. Keep a backup.

For each operation the driver chooses clusters free both before and after
the change. The first sector of one of 32 candidate clusters holds two
checksummed copies of the `SRVRC002` commit record. Eight candidates are at
the end of the data area and 24 are distributed across the rest. This lets
the driver locate a pending transaction even when the FAT copies disagree.
The index and paired sector images use up to 28 runs of free sectors, excluding
all candidate first sectors. Changing N metadata sectors needs 2 + 2N sectors
of journal space in addition to new payload and directory space. If no
candidate is free or the first-fit layout cannot fit, the driver refuses
the change before committing metadata. Remount before trying again.

All journal addresses count logical sectors. The boot checksum, index and
before/after images cover whole sectors, including bytes past the first 512.
Each half of the marker sector starts with a 256-byte record followed by zero
padding. Either copy can survive a half-sector write or clear. On single-FAT
media the journal protects the only table during a transaction. It cannot
reconstruct independent damage to that table after the journal is cleared.

### Optional fixed journal

For a dedicated image with reserved journal space, run

```sh
python3 tools/mk_journal_fat.py --fat 32 --kib 40960 work.img
```

The tool also accepts `--fat 12 --kib 1440` and `--fat 16 --kib 16384`. It
requires dosfstools and refuses to overwrite an existing path. The formatter
reserves at least 256 sectors of 512 bytes each. The `SRVRJ001` OEM identifier
and descriptor at sector 8 bind the format to the boot sector. Sector 9 holds
two copies of a checksummed commit record, sector 10 holds destination sector
numbers and sectors 11–250 hold before and after images.

### Recovery for both journal layouts

| Monitor result | Meaning |
| --- | --- |
| `journal=clean` | No committed operation needs recovery. |
| `journal=pending-read-only` | A normal or removable mount presents the committed view without writing to disk. |
| `journal=replayed` | An explicit writable mount applied and flushed the committed changes and cleared the marker. |

To persist pending recovery, unmount the read-only view, then request the
matching type on a write-enabled device, for example `mount -w fat32 usb0 /vol`.
After a failed operation, unmount and remount to check its result before retrying.
A commit can survive even if the caller received an I/O error.

The journal covers file creation, replacement, truncation and deletion,
directory growth, creation and removal, and renames including moves between
parents and replacement of existing destinations. New payloads and initialized
directory clusters occupy unreferenced space until commit. Each transaction
can change at most 120 distinct metadata sectors, including every FAT copy.
An oversized transaction fails before commit and quarantines the mount.
Old names and metadata can remain in journal storage after the marker clears.

The driver flushes payloads and journal contents, publishes
and flushes the marker, applies and flushes the metadata, then clears and
flushes the marker. Repeating the application yields the same result.

Before replay, SrvrOS checks the record, checksums, current sector contents,
all present allocation tables, allocation graph and directory tree using the proposed view.
Every destination must be consumed by the metadata walk. Unrecognized damage
or conflicting records cause mount refusal. Preserve a copy for offline
inspection in that case. Checksums detect corruption and provide no authentication.
The protocol assumes exclusive access and a device that honors flushes. Tests
cover complete writes and half-write interruptions. Arbitrary media corruption
and controllers that lose previously flushed data remain outside the guarantee.

## Mounting a volume

1. Select a driver. Identity-bound boot uses the driver selected by
   `installed_root_select`. Live image, workspace and diagnostic paths that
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
| `FS_REMOVABLE` | Validate portable ownership and write/flush capabilities. Refuse automatic writes on recovery flags or managed sidecars |
| `FS_REQUIRE_WRITE` | Rejected by exFAT. The FAT and ext families support this explicit policy. |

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
It includes `test-fat-fold`, which compares the folding iterator across all
Unicode scalar values against the digest of the Unicode 17 mapping list.
Run `tools/host-env.sh make test-fat-write` for mutation, external readback,
write and flush failure injection and interruption at whole callback boundaries.
Run `tools/host-env.sh make test-fat-recovery` for journal interruptions,
read-only views, repeated recovery and corruption refusal on both layouts.
Ordinary images exercise all four logical sector sizes with one and two
tables, plus full disks and fragmented free space on 512-byte mirrored media. With a built ISO
tree and the recovery host driver, run
`tools/host-env.sh python3 tools/fat_recovery_smoke.py --ordinary` for interrupted
replacement on stock FAT volumes over emulated USB. Add
`--sector 4096 --copies 1` to replay a single-table 4 KiB transaction on a
512-byte USB block device. Omit all three options to
exercise the fixed journal. With a built ISO tree, run `tools/host-env.sh python3 tools/fat_volume_smoke.py`
for QEMU USB read-only hash checks, explicit writes, sync, remount, exFAT
checks and host verification with `fsck.fat` and `mtype`.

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
