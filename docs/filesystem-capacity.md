# Filesystem capacity and allocation

The filesystem scale implementation replaces the old static 1,024-file / 256-directory
exFAT tables and 4,096-node VFS table. Native acceptance is tracked separately in
the [Air7,2 record](machines/macbookair7-2.md); an installed older release retains
its older limits.

| Resource | Budget | Allocation |
| --- | ---: | --- |
| exFAT files and directories, including mount roots | Shared VFS node pool | Stable blocks of 64 records of each type |
| Mounted or pending volumes | 10 shared across drivers | [Mount slots](filesystem-drivers.md) include the system and workspace, leaving up to eight removable volumes |
| VFS nodes across all filesystems | 32,768 | Bootstrap block of 256, then stable blocks of 256 |
| exFAT path | 1,023 bytes plus terminator | Unchanged |

Boot files, mount roots, directories and temporary metadata files all
consume VFS slots. Memory and disk space can limit admission earlier. `vfs_free_nodes()` reports unused budget;
`vfs_reserve_nodes()` attempts the corresponding memory allocation. Before disk
mutation, exFAT reserves file/directory blocks, VFS nodes, metadata replacement
nodes and serialization scratch. An allocation refusal at that stage performs
no disk writes. Later I/O/buffer failures retain the existing dirty/quarantine
and recovery policy; this is not a transactional filesystem.

Pointers to live VFS nodes, exFAT private file records and stored paths stay
stable across growth. Deleted file and directory slots can be reused, including
holes below the high-water mark. Unmount unregisters VFS nodes before freeing
exFAT blocks and scratch. VFS blocks remain allocated until VFS initialization,
because callers can inspect a retired node's `used` flag; repeated mount/unmount
reuses that bounded high-water allocation. Kernel heap initialization precedes
VFS imports so larger boot archives can allocate nodes safely.

The VFS keeps a sorted dense list of live slot IDs. Indexed enumeration is
constant-time and preserves slot order. Prefix removal compacts it once.
Path lookup selects a hash bucket with ASCII folding, then checks exact
spelling. exFAT checks the same bucket for case collisions. Batch inode
restoration validates the entire request before publishing metadata and
uses a bounded index to resolve displaced IDs. exFAT still rewrites the complete metadata sidecar
on each ordinary mutation. The scratch buffer grows on demand to a worst-case
bound derived from the node/path budgets, and cannot move while a nested sidecar
write references it. The sidecar and exFAT disk formats are unchanged.

Use [workspace admission and verified archival](ubuntu-device-agent-setup.md#workspace-log-capacity-and-verified-archival)
even with the larger budget. Retention never deletes unknown files automatically.
The Linux archival tool keeps the previous per-volume budgets to admit
media used with earlier installed kernels. Verify the matching payload
on the target before relying on additional capacity.

## Validation

Run these sequentially in one checkout:

```sh
tools/host-env.sh make test-core test-exfat-hardening test-exfat-scale
tools/host-env.sh python3 tools/hardware_test_smoke.py --release RELEASE --scale-files 5000
```

`RELEASE` is a staged v8/v9 automated-test payload. The VM command uses disposable
media, exercises save/remount/reopen and automatic return, checks preserved files,
and retains the consumed-request and read-only-failure negative cases. It does
not install or reboot the host.

The host scale fixture imports 12,000 files, grows/reuses 96 files and 320
directories, verifies retained references and identities, edits/renames/remounts,
and checks exact contents with an independent parser and `fsck.exfat`. Allocation
faults cover mount rollback/retry and mutation refusal before writes. The hardening
suite reaches VFS exhaustion with both files and directories, serializes a large metadata sidecar,
reuses directory holes at exhaustion, and injects write/flush/power-cut failures.

## Transaction-local read reuse

exFAT uses four fixed 128 KiB read-copy slots (512 KiB total) only while an outer
mutation owns storage. Exact or contained reads can reuse these copies; larger
requests, image mounts, ordinary reads and quarantined volumes bypass them.
Every overlapping write invalidates before media access. Complete successful
writes may patch and restore the owned copies only if no intervening cache or
transaction activity occurred. Failed/partial or reentrant writes leave affected
copies invalid. An exhausted generation disables caching instead of wrapping.
Outer completion discards the copies, including on failure.

This shortens transaction work without releasing ownership over intermediate
filesystem state. It introduces no delayed writes and changes no flush, dirty
marker, quarantine or teardown rules. It does not bound an individual device
command's latency or prove a native endurance improvement by itself.

`make test-exfat-read-cache` executes the production volume paths for contained
reads, overlap/partial failures, transaction boundaries, reentrancy and exhaustion.
`make test-exfat-read-reuse` compares cached and cache-disabled host drivers on a
1200-file,128 KiB-cluster fixture. It requires identical whole disk hashes and
write/flush counts, and fewer read bytes. The disabling define is host-test-only;
it is not a native runtime setting. Read counts include mounting. Existing
crash/growth/retirement sweeps still apply to the cached production path.


## Allocation-bitmap transfer spans

Allocation and freeing publish only the bitmap byte interval containing changed
bits. Contiguous allocation uses the allocated run; fragmented allocation uses
the ascending selected clusters; freeing computes the minimum and maximum bit
across the entire chain, including descending chains. Bytes between changed
bits retain their previously read values. The block layer preserves neighbouring
bytes with its existing partial-sector read/modify/write path. Full bitmap reads,
FAT-before-bitmap ordering, mutation ownership, dirty markers, flush boundaries,
failed-write quarantine and alias retirement stay unchanged.

`make test-exfat-bitmap-span` covers crossing bytes, the last valid bit,
fragmented/descending chains, untouched padding, invalid bounds and partial-write
quarantine. `make test-exfat-bitmap-io` compares the real driver with a host-only
full-cluster comparator. The1200-file128KiB-cluster fixture requires identical
complete disk hashes and write/flush call counts for create, overwrite, rename,
delete and replacement. Requested write bytes fall59.96–74.94%; these are block
API bytes, not physical transport-sector counts or a native latency guarantee.
Existing crash, growth and retirement sweeps also apply to narrow writes.

The logger saves the four longest completed mutations of at least100ms as
`exfat-cost` records, with start/end times, operation and success. Four
`exfat-cost-phase` rows per record attribute actual block API calls, requested
bytes and callback wall time to metadata, allocation, data and freeing (phases
0–3). Flush callback time is separate. Cache hits cause no block read and add no
read call; partial-sector work inside block callbacks is included in callback
wall time, not counted as another filesystem read. The remaining elapsed time
includes CPU, waits and nested work outside those callbacks. Records contain no
paths, allocate no memory and are printed after a CPU0 IRQ-protected snapshot,
outside mutation ownership. Match intervals against owner/gate records before
attributing a delay. This is observation, not a permission to release ownership
mid-publication or an SMP synchronization mechanism. `make test-exfat-cost`
checks accounting, failure retention and the four-record bound.

The automatic VM workload can add a preserved empty archive with
`tools/audio_io_stress_smoke.py --air72 --accel kvm --populated-home --metadata-files 1200 --write-iops 100`.
This enlarges the real serialized sidecar without allocating one128KiB data
cluster per fixture file. It preserves the original live PCM/disk workload,
limits and existing Home fixtures, checks every archive file after return, and
is forbidden with an exact staged native profile. Add `--read-iops 100` for
combined read/write throttling. This remains disposable VM evidence.


## Verified append writeback

Whole-buffer flushes can reuse the existing extent only for an actual append.
Under the existing owner, compare every committed prefix byte against media.
Changed prefixes, shared extents, incomplete ValidDataLength and old EOFs inside
a device sector retain whole-file copy-on-write. Prefix-read or resource failure
refuses instead of treating missing evidence as permission for replacement.
Global sync still visits every live dirty content object; fsync/close still wait
for durability. No caller dirty hint, new syscall or process admission is used.

Eligible appends write only the tail, starting at a device-sector boundary so
old payload sectors remain untouched on torn writes. New clusters and FAT links
are initialized under the dirty marker; a NoFatChain stream ignores its prepared
links until publication. Payload is flushed, the old tail link is flushed if
needed, then the checksummed new length/flags and metadata sidecar are durably
published. Later appends can traverse the resulting fragmented FAT chain. Old
prefix clusters are retained; uncertain failures keep quarantine and offline
recovery requirements. An `append` cost label identifies a verified prefix.
This does not make directory/checksum writes crash-atomic: a torn publication
can lose a name during repair, as it can with the existing replacement path.

`make test-exfat-append` compares actual drivers with append enabled/disabled,
checks exact contents/remount/fsck, changed/alignment/alias fallbacks, failed
prefix reads, original payload sectors and unrelated files across every write,
flush and half-write interruption. Torn-name loss must reproduce on COW too;
it is not accepted as an atomic rename guarantee. Test media is disposable.
The interruption model tests prefixes of requested writes, not physical-sector
atomicity or controller reordering. Native performance and full endurance
require their own matching trial.

Consecutive unpublished FAT links in append preparation use at most512-byte
boundary-contained writes with exact next-cluster values. This applies only to
new contiguous allocations and the ignored FAT of an existing NoFatChain
stream, after the unchanged full-prefix proof. Final old-tail attachment remains
separate, and all original payload/link/publication flushes remain in order.
Fragmented traversal, alias/alignment/COW fallbacks and quarantine are unchanged.
The block driver retains its existing sector handling and transfer limits.
`make test-exfat-link-batch` compares the actual writer with a host-only unbatched
baseline: identical complete media bytes and ordered logical writes/barriers,
fewer block calls, preserved neighbours, bounded ranges and partial-failure
quarantine. `make test-exfat-append` still cuts every reachable write/flush/tear
boundary and checks committed payload preservation and existing torn-publication
limitations. Fewer commands do not by themselves establish native latency gains.


## Persisted identity restoration

exFAT registers provisional VFS nodes before loading its path-keyed metadata
sidecar. Restoring records one at a time can turn a valid saved ID into a false
collision with a different provisional node in that same mount. The mount-only
`vfs_restore_metadata` batch validates registered targets,unique nonzero desired
IDs,types and links before changing anything. It swaps provisional IDs inside
that unpublished subtree,then installs exact saved fields without allocation or
callbacks during commit. IDs belonging to another live subtree refuse;they are
not remapped or aliased. Callers retain filesystem/namespace exclusion and an
immutable batch. Ordinary single-node import semantics remain unchanged.

An existing sidecar that fails parsing,allocation or identity restoration leaves
ordinary media read-only and preserves its bytes. Fresh media without a sidecar
and already quarantined dirty media retain their separate policies. Positive
desktop fixtures use valid distinct persisted IDs;duplicate or wrong-mount
sidecars are explicit refusal fixtures. Source/host tests alone do not establish
native metadata preservation;compare a sealed raw baseline after physical runs.

Generated identities for initramfs entries and the read-only embedded `/fat`
boot image come from the upper half of the 64-bit inode space. Ordinary new
nodes allocate in the lower half. A saved sidecar can still contain any
nonzero 64-bit inode number. Restoration keeps its exact number and checks for
collisions with every live node. Installed `/fat` and `/work` use ordinary
allocation. The dual-mount host fixture checks exact USB metadata restoration,
byte preservation and refusal of a saved ID already owned by a boot node.


Host inspection must use the same virtual mountpoint as persisted path-keyed
metadata. `check_exfat_allocation.py --mountpoint /work` selects this explicitly
for the RAM workspace; the generic fixture driver defaults to `/vol`. The option
is restricted to read-only allocation, writable-admission, headroom and extent
queries. Invalid/misplaced options and oversized derived paths refuse before
opening media. It does not remap metadata or change import/identity/quarantine
rules; all read checks assert zero writes and flushes. A writable-admission
refusal under a foreign prefix is expected, not permission to replace the sidecar.

An existing metadata sidecar can retain its extent only after full current
serialization exactly matches uncached media bytes. The bounded16KiB comparison
checks length, ValidDataLength, every byte and FAT termination for linked extents; it does
not use a persistent equality hint. Pending temp names and live sidecar clients
retain the original replacement path. Mismatch uses that path unchanged; a
failed read or unavailable proof refuses instead of permitting overwrite. A
verified match flushes owner writes before the unchanged outer clean marker and
unconditional global barriers. It removes only the unneeded new-temp/data/
replace transaction; changed metadata retains all original publication writes
and flushes, and allocation zero-padding is unchanged.

`make test-exfat-sidecar-equality` independently checks exact media bytes,
remounted attributes, unchanged changed-metadata write/barrier order, live-client
and pending-temp fallback, uncached read/allocation refusal and every equal-path
write/flush/cut/tear boundary. The explicit desktop sync diagnostic records
bounded `exfat-sidecar` counters; retained_bytes counts equal serialized bytes,
not physical bytes saved. Strict collection requires complete non-overflowing
counters, no refused proofs/flush errors, and positive equality exercise. The
Air6,1 trial additionally requires counter growth inside live PCM playback.
Legacy cost output and other profiles' retention models/limits stay unchanged.


Stream fault fixtures target the actual16KiB allocation after a verified media
write when testing dirty-state allocation failure. Exact sidecar equality can
skip COW allocations, so a fixed global allocation ordinal may never fire.
The fixture asserts one hit, its exact size and post-write position, retaining
all original retry/sync/close/read-only checks. Wrong size, future write threshold
and unarmed controls must refuse to pass. This corrects test admission without
changing kernel allocation failure, durability or quarantine policy.

## Retaining live sidecar-equality evidence

Ordinary workspace logs still use two alternating 64 KiB periodic files at the
original ten-second cadence. When sync diagnostics are enabled, the logger keeps
two fixed immutable sidecar observations: the first complete equality snapshot
during playing/draining PCM with a positive playback position, and the latest
complete snapshot for that same owner/handle with equality growth. Active,
refused, invalid, failed-flush, inconsistent, in-flight I/O or non-playing samples cannot replace
those endpoints. A new logger lifetime or observed PCM identity resets retention.

Final logging renders those copied counters and differences with their original
sample timestamps after verbose diagnostics. It never resamples current counters
under old clocks, grows the log buffer or skips media equality checks. The strict
`sidecar_equality_window` validator still requires two distinct completed samples
inside the actual workload's live PCM interval, positive equality growth and a
completed post-playback snapshot. PCM-state observations select candidates; only
the independent workload clocks establish temporal acceptance. Missing coverage
still fails. Final cumulative counters, old releases and post-playback samples
cannot supply a missing live endpoint.


Air6,1 source `07b4efa7` / release `772f95d189e4dcfc` physically accepts this
retention in the original native 30-minute stress workload: the final 64 KiB
log alone contains both completed live endpoints and equality growth of 3,165,
followed by completed post-playback evidence. Fresh full-file hashes, fsck and
allocation checks pass. The earlier incomplete run remains incomplete; its
missing sample is not supplied retroactively. No buffer, cadence, workload,
retirement or integrity limit changes. See the [native return](machines/macbookair6-1.md#native-network-status-and-sample-retention-return-2026-11-13).
