# MacBookAir7,1 / A1465

Updated 2026-12-22. Linux inventory complete. Console and diagnostic VM
rehearsals passed. **Native tear-free Home startup and reopening passed. Keyboard, trackpad activity and USB persistence observed. USB-guarded automatic return verified. The external USB Wi-Fi adapter is disconnected for now.**

## Desktop host test integration

2026-12-31. On `device/macbookair7-1/desktop-radio-fixture` at OS
`c785fa46e`, the combined runtime pressure and Pro11,2 idle changes
exposed missing link dependencies in the desktop host fixture. Exercise
ordinary desktop sessions with radio changes forbidden and the attended
radio state machine separately. No changes to device behavior or pins.

The desktop session, Pro11,2 radio, memory pressure, process fault,
service and mapping storage host tests passed together. Before the
Pro11,2 idle merge, runtime commit `43bf0894a` on `e50f4cf7f` also
passed the rebuilt ISO checks at 384 MiB for pressure and refusal
and both 416 MiB editor save orders. No physical boot.

## Runtime memory pressure

2026-12-31. OS `73d057eea`, ports `718555fd0ce`, Apps `cfd3576dd00`
and UI `85cc018b3` on `device/macbookair7-1/runtime-memory-pressure`.
Expose user-eligible memory to running programs without changing the
existing meminfo layout. Let the SDK allocator return smaller idle spans
and the desktop shed idle buffers under pressure. Preserve front buffers,
outstanding work and normal behavior on older kernels. Check the syscall,
heap and desktop with host fixtures and the rebuilt Q35 desktop.

The host pressure target, fault, service and mapping checks passed. The
desktop test covered retaining the current frame and a pending worker
allocation, delayed accounting and renewed cache reuse. Rebuilt the SDK
and ISO. Relinked the existing Qt editor and viewer objects with the
new SDK using the configured Ninja link commands. Repacked the bundles
and checked the syscall in all three staged toolkit clients.

On a disposable 384 MiB Q35 disk, the active probe freed 2,031,616
bytes of private mappings. The launcher responded while the probe held
memory. The desktop entered low mode once at 13,131,776 eligible bytes
and recovered once at 67,084,288. Fixed the serial test to collect the
complete recovery line before parsing. The separate 384 MiB refusal,
save and retry check also passed and returned to 1,065 user frames.
Both 416 MiB editor orders passed the save conflict smoke. The 512 MiB
Image Viewer smoke passed, including the stopped disk check of the PNG.
These checks used the base above, before the Air7,2 sleep merge. No
physical boot.

## System memory pressure

2026-12-31. OS `3410cd6ae`, ports `718555fd0ce`, Apps `cfd3576dd00`
and UI `85cc018b3` on `device/macbookair7-1/memory-pressure`.
Track eligible physical frames for kernel, table and user allocations,
reclaim unused heap and clean file cache pages, gate application startup
and report resource failures through the desktop. Exercise recovery
using concurrent GTK and Qt clients on disposable Q35 disks.

Built the toolkit ISO with the staged Qt binaries, refreshed bridges,
desktop and kernel. Host allocator, file page, cache, loader, private
spawn, failure, fault, service, mapping and desktop session checks passed.
At 384 MiB with Files and GTK open the Qt client had 1,739 eligible
frames after mapping. The loader required 4,096 and rolled back once.
The first rehearsal exposed a bridge cleanup error that masked the memory
refusal. After fixing it, the desktop showed the complete app name with
retry instructions. GTK saved its edit and closed, Qt started on retry
and both clients exited cleanly. The launch owner reaped all five children.
User frames returned to 1,065 and the final disk contained no stale
Wayland runtimes. No heap or cache frames were eligible for reclamation
in this guest. The host fixtures exercised both reclaim paths.

Both launch orders passed the concurrent Ctrl+S conflict and Save As
checks at 416 and 512 MiB. Each run used a separate disposable AHCI
disk and verified both documents after stopping the guest. The 512 MiB
diskless desktop also passed. Both copy and delete cycles returned
general frames from 3,772 to 308. Interleaved appends recovered 256
frames and preserved the adjacent file. No physical boot.

## Qt editor startup at 512 MiB

2026-12-31. OS `f39c1c29b`, ports `718555fd0ce`, Apps `cfd3576dd00`
and UI `85cc018b3` on `device/macbookair7-1/qt-startup-512`.
Reproduce the Qt startup fault with GTK and Files on the full desktop.
Check physical frame and heap use during launch. Verify any change on
disposable Q35 disks with 512 MiB and both editor launch orders.

With the original desktop archive the Qt client faulted at RIP
`0xc71740` writing `0x118c000`. The allocator refused one user frame at
the 64 MiB floor with 1,575 frames still free below it. The diagnostic
kernel used the same merged source with temporary serial instrumentation.
Kept the allocator limits unchanged.

Rebuilt the kernel and ISO using the previously staged Ctrl+S userspace
and disk. The toolkit ISO now stores 127,095,808 of the 268,435,456
disk bytes and maps the zero suffix read-only. Free frames on the
attached-disk boot rose from 34,482 to 68,851. Both `--save-conflict`
directions passed at 512 MiB. The diskless guest mounted the entire
live volume, reached 137,928 KiB used in both copy cycles and returned
from 3,772 general frames to 308 each time. The interleaved append
test recovered 256 frames and preserved its neighbour. Host archive,
mapping, fault, PMM, heap, RAM disk and guard checks passed after adding
the shared header path to four VMM test recipes. GNU tar reproduced the
full disk byte for byte. No physical boot.

## Ordinary GTK and Qt saves

2026-12-31. OS `6eab10a87fa`, ports `718555fd0ce`, Apps `cfd3576dd00`
and UI `85cc018b3` on `device/macbookair7-1/editor-save-identity`.
Keep the opened or committed snapshot through Ctrl+S. Check for
replacement, removal and changes to the original bytes under the
filesystem gate, including equal-size edits within a timestamp tick.

Rebuilt the kernel, SDK, GTK editor, Qt editor and viewer, desktop and
installer images. Reused the staged toolkit libraries and ran the
generated Qt client compile and link commands. Both directions of
`--save-conflict` passed on 768 MiB Q35 guests with the release kernel.
Checked the two saved files after shutdown, including CRLF, UTF-8,
two saves by the other editor, conflict recovery via Save As and another
Ctrl+S. On the 512 MiB full image with Files and GTK already running,
the Qt child exited with signal 11 before opening a window. The initial
free count fell from 67,443 frames in the earlier text-transfer image
to 34,482 here. Increasing guest memory allowed the test to run. The
cause of the 512 MiB failure remains unconfirmed.

At 512 MiB both `--documents` and `--live-documents` passed, as did
`--windows` with each standalone editor. Reused the original Files
selection after an ordinary save. Text startup traces split the
preference reset message in two different places. The test now checks
that the saved handler was removed from the stopped disk and that Text
read the expected length. Host checks passed for GTK document I/O, saved
state, guarded publish, file verification, syscall I/O, chooser, picker
and documentation. No physical boot.

## GTK and Qt dialog identity

2026-12-31. Starting from OS `59ba273609f`, Apps `cfd3576dd00`, UI
`85cc018b3` and ports `5e4a42051` on `device/macbookair7-1/dialog-identity`.
Preserve Open and Save As selections through the Wayland chooser,
GTK and Qt adapters and the bundled editors.

Applied both dialog patches with zero fuzz. Recompiled the changed GTK
and Qt Widgets objects with their generated build commands, updated the
native archives and relinked the clients. Rebuilt the kernel, SDK,
bridge and desktop bundles. Version 3 returns one checked snapshot per
path. Guarded publication checks absence or device, inode, size and
mtime and supports the editors' 1 MiB limit. Ordinary Save on a named
document continues to use the toolkit writer.

Host checks passed for dialog versions 1–3, GTK document I/O, file
changes, file verification, syscall I/O, chooser, picker, launch owner,
the Wayland harness and docs. Disposable QEMU runs passed for
`--gtk-editor --windows`, `--editor --windows` and `--viewer --clipboard`
with the rebuilt kernel. Qt lost filename preselection when switching
to a QFileDialog instance. Selecting the current path explicitly fixed
the failure and the unmodified clipboard assertion passed on rerun.
Host tests covered changes during overwrite confirmation. The guest
checks covered saving, cancellation, reopening and viewer pixels.
No physical boot. After fast-forwarding the bases to OS `baf934b6e`
and ports `ad86e0d`, reran the targeted host and documentation checks.
The pinned SrvrPorts merge `718555fd0ce` matches the tested tree from
`1346fc259ac`.

## Identity-preserving document handoffs

2026-12-31. Local OS and Apps changes over OS `5b2352d9b`, Apps
`a530811d6`, UI `85cc018b3` and ports `5e4a42051` on
`device/macbookair7-1/document-handoffs`. Desktop launches, running
services, Open With, default handlers and file drops carry the selected
device and inode. Receivers recheck the opened object. Independently
issued GTK and Qt file chooser replies still carry paths. Handlers
that ignore the startup tag get only the launcher's preflight check.

The desktop host suite, launcher and lifecycle tests, GTK document
checks and documentation checks passed. Rebuilt the live ISO and
installation image. Stopped a full Qt library rebuild after SDK staging.
Used Ninja's generated compile and link commands for the editor and
viewer with the existing native Qt libraries. Rebuilt the GTK editor
and the bridge. No physical boot.

QEMU on disposable images passed saved handler choices, GTK and Qt
drops, unsaved replacement cancellation, multiple marked files and PNG
viewer checks. GTK saves replace the original inode. The first Open With
run exposed a stale Files row. The updated check verifies its rejection,
refreshes and reselects before reopening. Find opened a content match
in Text and revealed its parent in Files. Guest fsck and offline
allocation checks passed on the search fixture. The profile-free
Open With test passed too. The lifecycle fixture routed documents to
running Text and Preview processes and retained unsaved sibling edits.
The Sketch test verified drawing pixels, saved BMPs and the handoff
from Preview to Sketch. SrvrApps merge `cfd3576dd00` has the same tree
as the tested application changes in `a40708b350d`.

## Desktop file identity

2026-12-30 to 2026-12-31. Guest checks used the file identity changes
over OS `1e15e25987f`, Apps `ad5f2b90788` and UI `7ddcbd3e60e`
with ports `5e4a4205183`. The desktop host suite and file-operation
checks passed again on OS baseline `6b06883623e` with the exact trees
merged in Apps `a530811d6ac` and UI `85cc018b36d`.
The desktop uses device and inode together in listings, chooser
snapshots, search results, properties, saved documents, preferences
and wallpaper jobs. Kernel changes guard file publication, mutation,
temporary cleanup and media verification. Runtime identities are never
persisted as mount identifiers.

The desktop host suite and 34 standalone SrvrUI core tests passed.
Host checks covered device-only changes with identical inode numbers,
alias selection, stale worker replies, byte-identical temporary name
replacement, guarded mutations, old directory record packing,
reserved append, file verification and the profile request adapter.

QEMU on disposable disks passed desktop application saves and
preferences, content search, and two-window Files transfers. The
transfer harness now waits for the original window to regain focus
after canceling a picker. Both search and transfer passed guest fsck
and offline allocation checks. The capture media test exposed a busy
temporary file with an open reader. With guarded unlink, all seven
media cases passed, including retained readers and corruption. Rebuilt
the live ISO and installation image and passed the QEMU screenshot
workflow, including exact pixel and stored BMP checks and Preview.
The installed ext4 system and exFAT workspace passed QEMU boots in
both disk orders, with offline checks of the document and preferences.
The wrong type, ID, format, dirty journal and bad checksum refusals
passed, along with console enrollment and sign-in. All disks were
disposable. No physical boot was attempted.

## Per-volume inode identity

2026-12-30. Based on OS `86d0f7ec2`, Apps `ad5f2b9`, UI
`7ddcbd3e6` and ports `5e4a420`. The VFS now allocates ordinary
inodes separately per mount. Runtime device numbers travel through
stat, descriptors and streams. Existing exFAT metadata stays unchanged.
The shell and copy utility compare both parts of the identity.

On disposable media, the original two-volume failure reproduced before
the fix. Independent writes and remounts in both orders passed afterward.
Host checks covered VFS, process, file streams, filesystem dispatch, FAT,
ext2, ISO 9660, exFAT sidecars, 54 replay interruptions and 158 undo
interruptions. All 17 guest profile stream tests and the focused offline
export regression passed. Rebuilt the x86_64 desktop ISO and the separate
ext4 installation image.

QEMU TCG passed with exFAT and ext4 system disks, each paired with an
exFAT workspace. Both disk orders passed the alias, legacy stat buffer,
persistence and open-unlink checks. The workspace mounted read-write
on all four desktop boots. Offline additions and interrupted-update
recovery passed on exFAT. The ext4 run also passed the five recovery
refusals and console enrollment and sign-in. No physical trial.

## Offline additions and workspace admission

2026-12-30. Based on OS `1422097e0`, Apps `ad5f2b9`, UI
`7ddcbd3e6` and ports `5e4a420`. On
`device/macbookair7-1/exfat-workspace-inodes`, the host driver
reproduced the previous read-only mount from the retained disk pair.
After adding two files offline, `/fat/.srvros` and `/fat/.srvros/meta`
took the saved inode numbers of `/work/bin` (527) and `/work` (526).
The metadata subtree has no saved inode records of its own. Boot-local
allocation for that subtree restored writable admission on the same
images. The two-volume regression failed on the merged kernel and passed
with the change. Real collisions still block writable admission.

[Installed QEMU tests](../disk-installation.md#testing-installed-disks)
passed clean offline additions (`proof-83jrv4db`) and offline additions
followed by an interrupted replacement (`proof-r0rm6cea`). Both reversed
disk order, mounted `/work` writable and preserved the checked workspace
identities, document and preferences. The second also verified rollback
and unchanged disks on wrong identity and log damage. Evidence is under
`build/review/installed-ext4`. The undo and replay sweeps passed 158 and
54 interruptions respectively. No physical disk or native boot was used.

## Identity-bound exFAT root recovery

2026-12-30. Based on OS `1e25acabb`, Apps `ad5f2b9`, UI
`7ddcbd3e6` and ports `5e4a420`. On
`device/macbookair7-1/exfat-root-replay`, the selected exFAT system
partition can [roll back an interrupted update](../disk-installation.md#automatic-recovery-at-boot)
before init. The host tests verified retry after a torn rollback with
both metadata policies. The sign-in policy refused a missing sidecar
without writes. Generic clean and authenticated mounts still refused
replay. Metadata restore, installed-root admission, exFAT undo and replay,
ext2, ext3 and ext4 host checks passed.

The QEMU TCG run `build/review/installed-ext4/proof-bcohohs5` passed
publication and both desktop boots. Wrong identity and corrupt log copies
halted before init with both disk hashes unchanged. After reversing disk
order, the guest restored the interrupted file before mounting `ahci1p2`.
The neighbour, saved document, preferences and writable workspace survived.
Both offline allocation checks passed. The default ext4 TCG run
`build/review/installed-ext4/proof-pp68x0v5` passed two desktop boots,
five refusal cases including a dirty journal, enrollment, sign-in and
reboot. All tests used disposable images.

An early KVM attempt stalled in firmware. In an earlier TCG fixture,
adding files offline to the root after assigning workspace identities
led to a read-only `/work` on reboot. A clean control reproduced this
without a journal rollback (`build/provision/control-qm1tcfoj`).
The passing fixture creates both files before the first boot and only
interrupts a replacement between boots. Investigate the independent
offline addition case before relying on that workflow.

## Persistent exFAT provisioning and journal I/O

2026-12-30. Based on OS `f036b600e`, Apps `ad5f2b9`, UI
`7ddcbd3e6` and ports `5e4a420`. On
`device/macbookair7-1/exfat-install-journal`, [exFAT installation](../disk-installation.md#fresh-exfat-installation)
now provisions a separate 264 MiB system image from the 256 MiB desktop
template. Ext4 remains the default. An identity-bound boot still requires
a clean root. All 111 installation tests passed with
`SRVROS_EXHAUSTIVE_IO_TEST=1`, including template and copy changes,
interrupted publication and inspection of a used installation. The host
I/O matrix passed 8 controls, 11 baselines and 442 fault cases. All 300
eligible stages reconciled and 142 refused without stage changes.
The selector and installed exFAT admission checks also passed.

For a 128 KiB file replaced with 320.5 KiB on 64 KiB clusters, the host
driver recorded 1,657,396 bytes written, down from 1,984,548. On a 4 KiB
block device this took 109 calls instead of 800. The final images matched
the previous writer on both device sizes. An interruption just after dirty
publication needed no home writes during recovery. The update sweep
passed 158 interruptions and replay passed 54, including repeated tears.
These counts reflect fewer write boundaries. The padded-FAT tests used
643 direct records and 3842 records through the block cache.

QEMU/KVM passed two desktop boots with the same system selected on
`ahci0p2` and then `ahci1p2`. The saved document and preferences survived.
Both extracted partitions retained the version 2 marker and passed the
allocation check. Evidence is in `build/review/installed-ext4/proof-llwz9kqn`.
The Q35 replay smoke test rolled back a dirty AHCI volume before mounting
`/fat`, launched both editors and the image viewer, and verified restored
and adjacent file contents and writable admission after shutdown.
All tests used disposable images. No physical installation or boot.

## Managed exFAT mount recovery

2026-12-30. Based on OS `668e7c539`, Apps `ad5f2b9`, UI
`7ddcbd3e6` and ports `20aa037`. On
`device/macbookair7-1/exfat-mount-replay`, a managed writable mount
checks a private view of the previous filesystem before rolling back.
The host tests passed 179 update interruptions and 57 interruptions
during recovery. Repeated tears recovered both automatically and
offline. Invalid records and a damaged allocation graph were refused
without writes. Clean, authenticated, portable and read-only admission
also refused replay.

The [larger log](../testing.md#testing-exfat-replacement-recovery)
handled 770 records directly and 3842 through the production block
cache with padded FATs and 512-byte and 4096-byte device blocks.
A 2 MiB payload plus metadata exceeded the 4096-record limit without
writing. The legacy 512-record limit remains in force on existing logs.

The rebuilt Q35 guest rolled back a dirty AHCI copy of the desktop
before mounting `/fat` writable. GTK Editor, Qt Editor and Image Viewer
exited cleanly. The guest reported no leaks or allocation errors.
The post-run check verified the original and neighbouring files,
exfatprogs and SrvrOS writable admission. Early fixtures used the
wrong metadata prefix and then a conflicting root inode. The final
fixture matches the guest's root and mountpoint. The launcher check
now waits for asynchronous bundle discovery. The standard diskless
desktop passed both live growth cycles, each returning to 306 general
frames, and reclaimed 256 frames in the interleaved deletion check.

Live growth, boot checks, inspection, the direct I/O fixtures and all
three populated save comparisons passed. In the unjournaled contiguous
append comparison, generic repair left allocation errors in 81 of 131
injected cuts. The comparison matched those gaps against the eager FAT
writer. This remains a limitation on ordinary media. No physical disk
or native power-cut test was used.

## exFAT replacement recovery

2026-12-29. Based on OS `32a1cae1d` with Apps `ad5f2b9`, UI
`7ddcbd3e6` and ports `20aa037`. On
`device/macbookair7-1/exfat-cow-recovery`, a torn directory write
published a new valid length with the old cluster pointer. The
[opt-in undo log](../testing.md#testing-exfat-replacement-recovery)
restored the complete pre-update image in this case. Of 179 host
interruptions, nine retained the old filesystem, 158 rolled back
and 12 had committed the new filesystem. Reordered sectors, a second
update and a replacement with permissions also recovered. A write
beyond the 512-sector staging limit produced no writes or flushes.

Ordinary exFAT images passed the live growth, entry, crash and append
tests. The rebuilt diskless desktop passed both large-file cycles
(306 to 3770 to 306 general frames) and the interleaved deletion
returned 256 frames with its neighbour intact. The AHCI viewer passed
on the second run. The first displayed the dropped image and retired
the window but timed out waiting for the child exit. The journal
tests used disposable host images. There was no native boot or physical
power-cut test.

## Combined writes and exFAT filename recovery

2026-12-29. Based on OS `493af53cb`, Apps `ad5f2b9`, UI
`7ddcbd3e6` and ports `20aa037`. On
`device/macbookair7-1/live-extend-repair`, exFAT admits a mixed
overwrite and extension in one operation. The integrated RAM fixture
verified no writes, length change or cursor movement at zero through
three available frames. At four frames the request succeeded with
heap allocation disabled. A second extension reused an existing page.
Remount verified both files and the allocation graph. The RAM and
combined fixtures passed under ASan and UBSan. Stream checks passed
through 67,174,424 bytes, including fragmented range and fault tests.

The 182 append fault cases reproduced four filename losses after
generic offline repair. The [copy-only recovery tool](../testing.md#recovering-a-torn-exfat-append)
restored all four from the untouched torn images. The complete file
and neighbouring bytes matched on contiguous and fragmented layouts
at both 4 KiB and 128 KiB cluster sizes. The tool refused torn
copy-on-write replacements, bad checksums, allocation leaks and digest
mismatches. It cannot reconstruct a name after generic repair removes
it.

The 512 MiB diskless Q35 desktop passed. Both large file cycles used
306, then 3770, then 306 general frames. The interleaved deletion
returned 256 frames with its neighbour intact. The AHCI viewer test
passed without a live RAM reservation. No physical media or native
boot was tested.

## Live write memory estimates

2026-12-29. Based on OS `9901e1e36`, Apps `ad5f2b9`, UI
`7ddcbd3e6` and ports `20aa037`. On
`device/macbookair7-1/live-growth-estimates`, range edits on the
writable RAM image count missing pages under filesystem ownership.
Stream writes and verified whole-buffer appends charge only the suffix.
A changed prefix retains the complete replacement budget. New file
initialization and combined overwrite/extend requests still use
conservative estimates.

The integrated test appended 512 bytes to a new 8 KiB cluster with
one free frame, then reused the same page without another frame. An
edit crossing a page boundary on a fresh boot snapshot needed two,
then one, then zero frames. A changed prefix was refused without writes
under the frame cap. Remount verified contents and permissions. The
sustained-growth fixture still completed 32 reclamation cycles. The
RAM and integrated fixtures passed under ASan and UBSan.

All 182 simulated append fault cases preserved committed payload sectors.
Four torn directory entry writes reproduced the existing filename loss
after offline repair on both the append and replacement paths. These
checks do not establish crash-atomic directory updates.

The 512 MiB diskless Q35 desktop passed both large-file cycles at 306,
then 3770, then 306 general frames. The interleaved deletion returned
256 frames and preserved its neighbour. The AHCI viewer smoke passed
without live RAM reservations. No physical media or native boot was
tested.

## Sustained live filesystem growth

2026-12-29. Based on OS `885ef1724`, Apps `ad5f2b9`, UI
`7ddcbd3e6` and ports `20aa037`. On
`device/macbookair7-1/live-growth-admission`, live exFAT holds payload
frames separately from metadata backing before marking the disk dirty.
A failed reservation leaves the writable mount clean. A genuine marker
failure still quarantines it. Whole-file admission budgets the entire
replacement, so a prefix-preserving append may be refused early.

With physical frame availability capped after setup, the host RAM overlay
created 13 directories before a clean refusal. After deletion it completed
32 more create/delete cycles with the heap disabled. It retried a file
creation, stream append and in-place edit, recovered from a refused table
expansion, and added 56 long names across directory and sidecar cluster
boundaries. Remount verified the contents, permissions and allocation
graph. RAM and combined address and undefined-behavior sanitizer checks
passed, along with stream allocation tests and 493 simulated exFAT
growth, retirement and recovery fault cases.

The 512 MiB diskless Q35 guest passed the desktop smoke. Both large-file
cycles used 306, then 3770, then 306 general frames. The interleaved delete
returned 256 frames with the neighbouring file intact. The AHCI viewer
test mounted the attached disk without RAM reservations and passed.
No physical media or native boot was tested.

## Live directory growth and metadata replacement

2026-12-29. Based on OS `546ec1346`, Apps `ad5f2b9`, UI `7ddcbd3e6`
and ports `20aa037`. On `device/macbookair7-1/live-mutation-pressure`,
the writable live mount prepares two 16 KiB work buffers and capacity
for up to 16 more nodes. The VFS capacity is shared. A separate 144 KiB
frame reserve covers directory growth and internal metadata replacement
when ordinary frame allocation fails. Reclamation refills it first.

With heap allocation disabled after mount, the file-backed driver grew
the root and a subdirectory in separate tests, created a directory and
replaced the sidecar repeatedly. Both remounts verified contents, mode,
an unrelated file and the allocation graph. The VFS fixture failed the
third block allocation and verified rollback of the first two. RAM
sanitizer checks covered reserve exhaustion, rollback and repeated
refill. All 493 simulated exFAT growth, retirement and recovery fault
cases passed.

The 512 MiB Q35 diskless guest prepared 249 metadata pages and 36 growth
frames. Both large-file cycles used 306, then 3770, then 306 general
frames. Deleting the interleaved file returned 256 frames and preserved
its neighbour. Both editors and Image Viewer passed. The AHCI guest
mounted the attached disk without the live reserve and passed the
viewer test. No physical media or native boot was tested.

## Live filesystem metadata under memory pressure

2026-12-29. Based on OS `1b33b8edd`, Apps `ad5f2b9`, UI `7ddcbd3e6`
and ports `20aa037`. On `device/macbookair7-1/live-metadata-pressure`,
writable RAM mount admission prepares private copies of the existing
volume flags, FAT, system streams and directories. File data remains lazy.
Directory growth, replacement sidecars and VFS buffers may still need
memory.

The host fixture rolled back every injected reservation failure. With
all test frames occupied and heap allocations disabled, it updated the
dirty flag, directory entry, FAT and allocation bitmap and cleared the
dirty flag. The mount driver verified refusal, retry and rejection of
invalid media without issuing writes. Boot geometry, block, cache,
POSIX capture and RAM sanitizer checks passed, along with 350 simulated
exFAT write and flush fault cases.

The 512 MiB diskless Q35 guest reserved 249 pages (996 KiB). General
frame counts went from 270 to 3734 and back to 270 on both large-file
cycles. The interleaved delete returned 256 frames with its neighbour
intact. Both editors and Image Viewer launched and exited. The AHCI
guest mounted the attached disk without preparing RAM metadata and
passed the viewer test. No physical media or native boot was tested.

## Fragmented file reclamation under memory pressure

2026-12-29. Started on OS `b60337487` and integrated `8a6b2be6c` with
Apps `ad5f2b9`, UI `7ddcbd3e6` and ports `20aa037`. On
`device/macbookair7-1/fragmented-ram-reclaim`, exFAT borrows one existing
cache slot for the allocation maps while releasing live RAM clusters.
With the FAT and bitmap already private, two host passes each returned
five data frames from a full eight-frame pool without requesting heap
or frame allocations. A neighbouring file survived. Failure on the
second bitmap write returned no frames. The cache, bitmap and POSIX
capture tests and 350 simulated exFAT fault cases passed.

The 512 MiB diskless Q35 test recovered 3464 frames on each large copy
and delete cycle. The interleaved append test returned 256 frames for
the 1 MiB file and compared the surviving file byte for byte. Both
editors and Image Viewer opened and exited. Physical hardware was
not tested.

## Live RAM reclamation

2026-12-29. Based on OS `39070680d` with Apps `ad5f2b9`, UI
`7ddcbd3e6` and ports `20aa037`. On `device/macbookair7-1/live-ram-reclaim`,
the RAM overlay returns private frames after exFAT releases clusters.
Host tests passed for cache invalidation, zero reads on reuse, allocation
failure, the last alias, fragmented chains and failed bitmap publication.
The block RAM tests also passed with ASan and UBSan. The exFAT crash
and retirement suites passed 350 simulated write and flush fault cases.

In a 512 MiB diskless Q35 guest, two copy, compare and delete cycles
restored 137984 KiB free on the live filesystem. General frame counts
were 26 → 3492 → 28 and 28 → 3492 → 28. Each deletion returned 3464
frames (13856 KiB). Both editors and Image Viewer then launched and
exited cleanly. A separate AHCI guest mounted the attached disk, accepted
an image drop and offered the viewer through Open With. Preview remained
the default. No physical boot or media test was performed.

## Live filesystem capacity

2026-12-29. Based on OS `11d7337cf`, Apps `ad5f2b9`, UI `7ddcbd3e6`
and ports `20aa037`. On `device/macbookair7-1/live-capacity`, doubling
the standard exFAT image to 256 MiB raised free space from 8.3 to 134.8 MiB
with both editors and Image Viewer. The ISO grew from 160 to 288 MiB.
The diskless guest allocates private pages on first write.

The 512 MiB Q35 guest reached 137872 KiB used, compared the temporary
copy byte for byte, recovered the initial free space after deletion and
launched all three apps. The AHCI guest mounted the attached disk and
passed the viewer test. The USB image's GPT data partition matched the
live volume byte for byte. No physical media or hardware was tested.

Host RAM tests passed under ASan and UBSan, including allocation failure.
The live, default, capture, probe and compact filesystems passed exFAT
checks. The 160 MiB ext4 image passed e2fsck and matched the live image's
toolkit binaries, manifests and shared fonts.

## Desktop Image Viewer

2026-12-29. Integrated on OS `47d672713` with SrvrApps `ad5f2b9`
(the tested `52bc938` tree), UI `7ddcbd3e6` and ports `20aa037`. The
Files, desktop session, Wayland harness and documentation checks passed.

2026-12-27. OS `96494a827`, ports `20aa037`, Apps `3077f72a7` and
UI `7ddcbd3e6` with local changes on `device/macbookair7-1/desktop-image-viewer`
and `codex/viewer-open-with` in SrvrApps. Files uses the full desktop chooser
when the compact dialog has no room for optional handlers. The standard
images include Image Viewer when the Qt media profile is staged.

Both the 512 MiB diskless Q35 guest and a disposable UEFI ext4 installation
launched the three toolkit apps from the palette, opened and dismissed
their dialogs and exited cleanly. The AHCI `--viewer` test rendered the
same sample PNG through a drop and Open With, kept Preview as default
and preserved the original bytes. Release bridge, client, manifest and
shared font bytes matched across images. Filesystem checks passed with
8.3 MiB free on the 128 MiB exFAT disk and 20.4 MiB free on ext4.
The host Files and desktop session tests and the AHCI `--live-documents`
regression passed. No physical boot.

## Native Qt media and desktop integration

2026-12-27. OS `57e76524a` and ports `20313d4` include the merged
toolkit interoperability work. The clean Qt 6.10.2 media build linked
all five executables with PNG, list, tree and table support enabled.
The follow-up branches are `device/macbookair7-1/qt-media` and
`codex/qt-media`. The OS pins ports `20aa037`, matching tested tree
`93427f1`, Apps `3077f72a7` and UI `7ddcbd3e6`. They add the static Compose plugin and a sixth
executable, the optional Image Viewer.

The 512 MiB Q35 guest passed `--clipboard --viewer`. Qt decoded GTK's
PNG and GTK checked a changed pixel in the new Qt encoding. The viewer
opened the sample through the native picker and rendered 2048, 512 and
2048 sample pixels at full size, after zooming out and after paste.
The separate `--viewer --calculator` and QtCore checks passed.

Both editors saved `é©` in the `--compose` guest. Use right Alt with
backslash on keyboards without Menu. The `--settings` image had only
shared fonts. A ten-character selection at 16, 20 and 16 pixels measured
101, 121 and 101 pixels in GTK and 97, 121 and 97 in Qt. Both desktop
bundles passed host inspection. The combined `--qt --editor --gtk-editor
--windows --gtk-deps` regression also passed. Physical acceptance remains
open.

## Toolkit interoperability

2026-12-27. OS base `e535e6341`, ports base `da2ed04`, Apps `3077f72a7`,
UI `7ddcbd3e6`. The private Wayland bridges and deskd transfer an atomic
selection with a plain-text prefix for older peers. Separate Linux GTK
and Qt clients typed é and exchanged UTF-8, HTML, URI and PNG in both
directions. The native `--clipboard` probes in one Q35 desktop returned
the same four types from Qt to GTK after starting with a GTK copy.
Qt relayed the PNG bytes and GTK checked the decoded pixel.

The combined 512 MiB Q35 run passed `--windows --gtk-deps --gtk-editor
--calculator --editor`. It verified the 101-key XKB map, window behavior,
GIF decoding, two PNG exports, both editor workflows and the Qt Base
Calculator example, including 9 + 7. Rebuilt the desktop worker, SDK and
bridge, linked the new Qt clients against the staged Widgets archives
and compiled the expanded Qt PNG, list, tree and table units separately.
The next checkpoint above covers full linking and live Settings changes.

## Content-based MIME detection

2026-12-27. OS base `e272ff217`, ports `da2ed04`, Apps `3077f72a7`, UI
`7ddcbd3e6`. The desktop worker now samples file prefixes on demand for
specific MIME filters. Rebuilt the SDK, worker, bridge and desktop bundles.
The worker, pool and document protocol fixtures passed with address and
undefined behavior sanitizers. Temporary GTK and Qt probes in a disposable
512 MiB Q35 guest selected an extensionless UTF-8 note and a longer text
file named `c.png`. They excluded PNG and PDF signatures named `a.txt`
and `d.txt`. Qt then returned only `a.txt` for `image/png`. Both standard
editors passed the focused Q35 Wayland smoke test, including Open, Save
As and cancellation. No physical staging.

## MIME and filename filters

2026-12-27. OS base `2fab7d4be`, ports `18b18e9`, Apps `3077f72a7`, UI
`7ddcbd3e6`. Both patch stacks applied without fuzz to verified sources.
Rebuilt the SDK, affected native libraries, static clients and editor
bundles. Temporary probes in a disposable Q35 guest returned `b.md` and
`c.TXT` from a folder also containing `a.png` and `d.bin`. GTK combined
`[a-c].md` with `text/plain`. The combined run was interrupted during Qt.
The standalone Qt retry passed `text/*`, then switched the same dialog
to `[a-c].md [!z].TXT` and verified that the MIME selection cleared.
Socket and matcher checks passed with address and undefined behavior
sanitizers. Both Linux bridge tests and the focused Q35 editor regressions
passed. No physical staging.

## Advanced file selection

2026-12-27. OS base `b73879500`, ports `f396cdf`, Apps `3077f72a7`, UI
`7ddcbd3e6`. Rebuilt the SDK, affected GTK and Qt units, static clients
and desktop bundles. Both patch sets applied without fuzz. Temporary GTK
and Qt probe clients in a disposable 512 MiB Q35 guest chose `/fat/choices`,
switched from All to Documents, marked `b.md` and `c.txt`, and verified
both paths and the filter through the toolkit APIs. The initial GTK
trial warned about missing icons and volume information. Keeping filters
on GtkFileChooserNative removed both warnings on retest. The standard
editors passed focused Open, Save As, clipboard and cancellation tests.
No physical staging.

## Toolkit file choosers

2026-12-27. OS base `7b5eb295d`, ports base `95b16b6`, Apps `3077f72a7`,
UI `7ddcbd3e6`. Both port patch sets applied without fuzz. Enabled
QFileDialog, rebuilt the affected native Qt Widgets and GTK units and
relinked the static clients. Linux GTK and Qt bridge tests passed.
The focused 512 MiB Q35 run with both editors passed Open, Save As,
basename selection, clipboard transfer, cancellation, persisted byte
checks and window retirement. A separate GtkFileChooserDialog trial
passed with a missing hicolor icon warning. GtkFileChooserNative avoids
constructing that fallback widget for simple requests. No physical staging.

## Shared document dialogs

2026-12-27. OS base `4e1651f5b`, ports `95b16b6`, Apps `3077f72a7`, UI
`7ddcbd3e6`. Both editors use the native desktop picker through a private
Wayland bridge channel. The Linux GTK and Qt bridge tests and SDK socket
fixture passed. Rebuilt the SDK, Qt editor, GTK editor and bridge. The
disposable 512 MiB Q35 run with `--windows --qt --editor --gtk-editor`
passed folder navigation, mouse selection, absolute paths, Save As
cancellation, clipboard transfer between dialogs, retry after a missing
Open target, byte checks and window retirement. Text teardown split the
demo's keyboard message in an earlier run. The completed run checked the
focus count on shortcuts before and after Text (2 then 3).
No physical staging.

## Wayland surface trees and pointer images

2026-12-27. OS base `214e6c7ac`, ports `af230d9`, Apps `3077f72a7`,
UI `7ddcbd3e6`. The Linux GTK and Qt bridges and the desktop host tests
passed, including packet ordering, bitmap replacement, retirement and
clipped redraw. A disposable 512 MiB Q35 run with `--windows --qt --editor
--gtk-editor` exercised the three-level subsurface example, a leaf entry
at local (3, 4), the custom hotspot, icon movement and removal on release.
GTK and Qt fullscreen repaints were visible at 1.03 s and 0.83 s.
The focused guest also checks that removing the final child restores
partial publication. A captured serial interruption between the compositor
name and its retirement record passed replay with exact PID matching.
No physical staging.

## Wayland resize and frame damage

2026-12-27. OS base `465612c3d`, ports `af230d9`, Apps `3077f72a7`,
UI `7ddcbd3e6`. The Qt port changes unlink the Wayland backing file
before resizing it. Recompiled the affected Qt Wayland unit, rebuilt the
static archive and relinked the greeting and editor clients. In an isolated
512 MiB Q35 run the Qt editor's first full-size buffer arrived 7.46 s after
F11 and the new canvas was visible at 15.56 s. With early unlink the
corresponding observations were 0.41 s and 0.89 s. These are host wall
times including input and screenshot polling, not hardware measurements.

The [combined guest run](../wayland.md#window-controls) with `--qt` added
passed after the damage changes. GTK took 1.10 s and Qt took 0.85 s to
show the full canvas. The test compared the entire 480×320 client before,
during and after a 12×8 update. The demo's initial resize screenshot can
still show the padded previous frame while the compositor catches up.
Host checks passed for 1× and 2× cache updates, invalid bounds, failed copy
isolation, desktop session, scene, overdraw, GUI, desk-app, Linux GTK and
Qt bridges and documentation. Verified both clients and bridges in the
desktop exFAT image. No physical staging.

## Wayland desktop integration

2026-12-27. OS base `d2db8a691`, ports `78ccd53`, Apps `3077f72a7`,
UI `7ddcbd3e6`. Scope covers xdg-shell window requests, dialog and popup
handling, cursor feedback, editor file selection and bridge repaint work.
Built the toolkit desktop ISO and checked both editor clients and bridges
against the staged bundles in the exFAT image. The host session, scene,
overdraw, GUI and desk-app tests and the Linux GTK and Qt bridge tests
passed. GTK to Qt and Qt to GTK copy and move passed on disposable Q35
disks before the final independent child-surface adjustment.

In Q35, a fullscreen configure alone left a stale 480×320 frame visible
while Qt prepared its new canvas. The [window test](../wayland.md#window-controls)
now waits for a 1280×800 buffer and samples the screen beyond the previous
bounds. The isolated Qt run took about eight seconds from the first
full-size buffer to visible repaint. The combined 512 MiB Q35 run passed
with `--windows --gtk-editor --editor` after waiting for editor focus on
dialog dismissal. It covered window state and interactive resize, child
stacking, cursor changes, both editors' fullscreen pixels, browsing and
saved file contents. Native idle waits appeared for all four clients.
No physical staging.

## Native Qt selection transfers

2026-12-27. OS base `51c7b2c33`, ports `78ccd53`. A clean Qt 6.10.2
Widgets build linked the editor with QDrag, the Wayland client and
xdg-shell plugins. Verified the packaged client against the runtime
segments of the new executable.

On the first Qt to GTK move, GTK saved the text but Qt retained the
selection. The bridge now leaves the pointer without an extra button
release during export. The 512 MiB Q35 [transfer tests](../wayland.md#selected-text)
passed in both directions on disposable AHCI disks. Both destinations
saved two copies of `café` and both sources lost exactly one selection
with CRLF intact. Local drags and marked files passed. See
`build/review/desktop-toolkits/{gtk-to-qt,qt-to-gtk}/text-transfer.log`.
No physical staging.

## Cross-application selections

2026-12-27. OS `cdd4ded7d`, Apps `3077f72a7`, UI `7ddcbd3e6`,
ports `78ccd53` with the companion OS changes. The GUI, Files,
lifecycle wait, desktop session and Linux Wayland socket tests passed.
The Linux GTK and Qt bridge checks passed. Linux Qt received UTF-8
through an offer and sent the same bytes back via QDrag.

The 512 MiB Q35 [selection transfer](../wayland.md#selected-text)
test passed on the toolkit ISO. Two independent GTK processes copied
then moved `café` using separate Wayland seats. The disposable AHCI
disk contained both inserts and one source deletion with CRLF intact.
GTK tracks the original range because its queued deletion can outlive
the drag selection. See `build/review/desktop-toolkits/text-transfer.log`
and `build/review/qt-widgets/transfer.log`.

The clean `--build drag-probe` compiled the native Qt drag, Widgets,
Wayland plugin and editor objects with QDrag enabled. The guest still
uses the earlier Qt archives. The new Qt port requires a full static
library build and mixed GTK/Qt guest validation.
No physical staging.

## General Wayland drag and drop

2026-12-26. OS base `7a0b472bf`, Apps `3077f72a7`, UI `7ddcbd3e6` and
ports `f50e279` with the companion OS changes. The toolkit ISO, Files,
desktop session and connection tests passed. Linux bridge tests covered
Wayland data devices at versions 1 and 3. Rebuilt the Qt editor against
the staged native archives.

The 512 MiB Q35 [drag test](../wayland.md#selected-text) copied `café`
in GTK and Qt, opened two marked files in separate Qt windows and
checked both saved files on a temporary AHCI disk, including CRLF.
Loading the second editor exposed a frame timeout. The connection now
checks for the matching release before failing an overdue frame.
Evidence is in `build/review/desktop-toolkits/drag-data.log` and the
selection and additional-document screenshots. No physical trial.

## Files to editor drag and drop

2026-12-26. Base OS `936265a67`, Apps `16bacfa48` with companion Files
changes, UI `7ddcbd3e6` and ports `f50e279`. The toolkit ISO, Files host
checks, lifecycle and desktop session tests, Linux GTK and Qt bridge
tests and Wayland smoke unit tests passed. Recompiled the Qt client with
the staged native Qt archives.

In the Q35 [drop test](../wayland.md#local-file-drops) Files opened
`Notes sample.TXT` in each running editor. Escape canceled a drag in
each case. The second completed drop while modified prompted for a choice.
Cancel kept each edit. Both clients exited cleanly and the temporary AHCI
disk retained the expected UTF-8 and CRLF bytes. Evidence is under
`build/review/desktop-toolkits/` in `drops.log` and the drop screenshots.
No physical boot or DisplayPort work.

## Toolkit document associations

2026-12-26. OS base `a61d27c99`, ports `f50e279`, SrvrApps `07efad7b9`
with the companion Files changes and SrvrUI `7ddcbd3e6`. The desktop,
Files, bundle, launch-owner, lifecycle and Wayland host checks passed.
Built the toolkit ISO and ext4 payload with the updated bridge and
editors. The Qt client was relinked against the staged native archives.

The Files regression and diskless editor launcher checks passed. Both
[document tests](../wayland.md#desktop-image) passed in Q35 with
disposable AHCI disks. A live session opened both editors through
**More apps…**. A persistent profile switched defaults, reopened through
Enter and restored Text. Neither chooser offered an editor for `.bin`.
Both disk checks preserved UTF-8 and CRLF while appending edits to
`Notes sample.TXT`. See `build/review/desktop-toolkits/` for screenshots
and mode logs. No physical boot or DisplayPort work.

## Toolkit editors on the standard desktop

2026-12-26. OS base `11206fad6`, ports `f50e279`, SrvrApps `4ffe2abfd`
and SrvrUI `7ddcbd3e6`. Added both editors to the [desktop image](../wayland.md#desktop-image)
and the launcher's background catalog. The first diskless Q35 run
found a read-only system volume. With the toolkit ISO's volatile
fallback, both editors opened from Super+Space, displayed Find and
closed cleanly on a 512 MiB diskless guest. The attached AHCI run
selected the disk. A disposable UEFI installation also passed with
the ext4 system partition on `ahci0p2`.

Verified the 14-app base and 16-app toolkit images, including all 94
staged editor files. Larger ext4 payloads use a 160 MiB volume to
retain free space after the journal and reserved blocks. The desktop
host suite, QEMU runner tests, installer unit tests and `e2fsck` passed.
The shared bundle builder also passed `wayland_smoke.py --gtk-editor --editor`
with the same kernel and exact saved-file checks for both clients.
Evidence is in `build/review/desktop-toolkits/`. No physical boot,
device-specific image or DisplayPort changes.

## GTK 3 text editor

2026-12-26. OS base `45b12d762`, ports `f50e279`, SrvrApps `4ffe2abfd`
and SrvrUI `7ddcbd3e6`. Added a native [GTK text editor](../wayland.md#gtk-text-editor)
and Wayland input regions for its menus. The Linux GTK bridge, SDK
header probe, region and document tests passed. Q35
`wayland_smoke.py --gtk --gtk-editor --gtk-deps --extend --kernel build/kernel/srvros.elf`
passed clipboard transfer through focus changes, File menu activation,
Save As, undo and redo, replacement, reopening, Find, Cut and cancel
with unsaved changes. Verified the 14-byte file on exFAT, retirement
of all six native windows, ATK, GdkPixbuf and VirtIO hotplug.
The final `--gtk-editor --qt --editor` run also passed file selection
by mouse, both editors' disk comparisons and the Qt Widgets checks.
The saved ISO and clean exFAT disk are in `build/gtk3/editors/`.
Launch with `run /fat/bin/deskd --bundle /fat/apps/GtkEditor.app`.
`make -j3 test-desktop` passed. No physical boot or DisplayPort changes.

## Native GTK 3 Wayland client

2026-12-26. OS base `7bc67a9c2`, ports `f50e279` (tested tree `52b00bd`), SrvrApps
`4ffe2abfd` and SrvrUI `7ddcbd3e6`. Cross-built GTK and GDK 3.24.52
with Wayland, Cairo and embedded Adwaita resources. The client uses
the bridge's US keymap before the first compositor keymap arrives.
A fixed-size fallback cursor pool avoids the unsupported pool remap.
Bundled GTK schemas eliminated the GIO warnings during key repeat.

Verified seven archives, four patches and 1,051 staged files. Checked
39 relocated pkg-config entries and linked the sample against the
relocated SDK. The Linux GTK bridge, SDK header probe and
`make -j3 test-desktop` passed.
Q35 `wayland_smoke.py --gtk --gtk-deps --extend --kernel build/kernel/srvros.elf`
passed typing, Enter, button activation, greeting and title changes,
window retirement, ATK focus, both PNG comparisons and VirtIO hotplug.
The disposable demo pair is under `build/gtk3/preview/`. Launch with
`run /fat/bin/deskd --bundle /fat/apps/HelloGtk.app`. No physical
boot or DisplayPort changes.

## Native ATK and GdkPixbuf for GTK

2026-12-26. OS base `a7c42cb01`, ports `880e2a8` (tested tree `0d0706c`), SrvrApps
`4ffe2abfd` and SrvrUI `7ddcbd3e6`. Built ATK 2.58.9, GdkPixbuf
2.44.8 and libpng 1.6.59 on the native Pango prefix. Verified 619
staged files and 27 relocated pkg-config entries. The larger client
initially failed text setup with ENOMEM. The ELF loader now selects
the existing high stack when the low stack would leave less than
8 MiB of brk space. The stack size and guard are unchanged.

Q35 `wayland_smoke.py --gtk-deps --extend --kernel build/kernel/srvros.elf`
passed ATK image, title, description and focus changes, hotplug and PNG
round trips at 480×320 and 1262×623. Both files matched the client area
pixel for pixel. The GTK bridge and unlinked SDK object passed in all
five header configurations. The libc and process smokes passed on a
disposable ISO with the same kernel. ATK is local to the client and
the only enabled image codec is PNG. Native GDK and GTK remain pending.
No physical boot or DisplayPort work.

## Native Pango for GTK

2026-12-26. OS base `5a55babc6`, ports `8dcb4ac` (tested tree `813890d`), SrvrApps
`4ffe2abfd` and SrvrUI `7ddcbd3e6`. Built Pango 1.56.4, PangoFT2,
PangoCairo, FriBidi 1.0.16 and HarfBuzz 10.2.0 with FreeType support.
Verified 560 staged files and 24 relocated pkg-config entries.
Q35 `wayland_smoke.py --pango --extend --kernel build/kernel/srvros.elf`
passed mixed English and Arabic layout, character positions, wrapping,
editing, resizing and VirtIO hotplug. All four GTK smoke modes passed.
The GTK SDK object remains unlinked. No physical boot or DisplayPort work.

## Pixman and Cairo for GTK

2026-12-26. OS base `4812caf8e`, ports `3b44205` (tested tree `2dc49d4`), SrvrApps
`4ffe2abfd` and SrvrUI `7ddcbd3e6`. Built static Pixman 0.46.4, Cairo
1.18.4 and Cairo-GObject. Verified all 444 staged files and relocated
pkg-config queries. Q35 exercised both the original Alpine Lake demo and
the [Cairo renderer](../wayland.md#native-pixman-and-cairo). With the
current `build/kernel/srvros.elf`, the extended guest passed pixel checks,
title editing, resize, movement across the output seam and VirtIO monitor
removal and reconnect. The older staged ISO kernel did not expose the
second display. The GTK 3 sample compiled to an SDK object with native Cairo and GLib headers and
passed the Linux bridge test. No physical boot or DisplayPort work.

## Native GLib for GTK

2026-12-26. OS base `360c561a4`, ports `a319b10`. Built the
[static GLib 2.90.1 prefix](../browser-glib-prereq.md#gtk-development-prefix)
from pinned sources. Verified all 313 staged files by hash. The platform,
child watch, GObject, GIO document and mount probes each passed twice
on Q35 with disposable exFAT. The diskless platform control passed twice
as well. The Linux GTK bridge passed with both the original SDK header
probe and the target GLib headers. The GTK sample remains unlinked on
SrvrOS. No physical boot or DisplayPort work.

## GTK 3 bring-up

2026-12-26. OS base `9dfd36033`, ports `a319b10`. Linux GTK 3.24.52
passed the Wayland bridge test with keyboard entry, UTF-8 clipboard
transfers, pointer activation, resize and close. All eight buffer transforms
passed at scales 1–3. The sample compiled to an unlinked SrvrOS object
against host toolkit headers. Native GTK libraries remain outstanding.
Linux Qt and Q35 `wayland_smoke.py --qt --editor --extend` passed
with the revised bridge. No physical boot or DisplayPort work.

## Wayland and Qt applications

2026-12-26. Rechecked the Wayland and Qt editor changes on OS base
`1be3c6092` with ports `33223e4` (identical tree at merge `a319b10`),
SrvrApps `4ffe2abfd` and SrvrUI `7ddcbd3e6`. Rebuilt the kernel and
C sysroot and reused the static Qt clients built on `df3c86d9c`. Linux Qt passed the clipboard socket and size tests,
wheel and popup pixel checks, modal dialogs, file editing and close
cancellation. Q35 passed `wayland_smoke.py --qt --editor --extend` with
the rebuilt kernel, including VirtIO hotplug, Weston and Hello Qt.
The native editor copied and pasted via deskd across a focus change,
opened Find, Save As and Open as modal windows, replaced and reopened
a file, and retired all four windows. The test verified the exact bytes
on the disposable disk. Preview under `build/wayland/editor-preview/`.
No physical boot or DisplayPort trial.

## Native display outputs

2026-12-25. OS baseline `df6c2c44d`, ports `d2be59c1`. Host and Q35
[external link trials](../display-presentation.md#broadwell-external-link-trial)
passed with simulated DDI B and C on a pre-staged pipe B. Both ordered
register I/O and synthetic pages exercised four lanes at 1.62 Gbit/s,
a drive adjustment, 1920×1080 scanout checks and dark-source retirement.
All 18 source write positions were tested for uncertain completion.
Host ASan, UBSan, freestanding compilation and VMM alias tests passed.
Both physical DP outputs remained disconnected. Next correlate a cable
cycle, qualify the owner, pinned mappings, PHY and inactive pipe image,
then rehearse recovery before any physical trial. No live register access,
native boot or media changes.

2026-12-25. OS baseline `dfe22e520`, ports `d2be59c1`. The
[external AUX provider](../display-presentation.md#broadwell-external-aux-provider)
completed simulated B/C discovery on the host and in Q35. Both ordered
register callbacks and aligned test pages returned the two-block EDID.
Host ASan, UBSan and a freestanding compile passed. Read faults and
uncertain writes were injected at every step of the successful transfer.
Lost ownership, unplug and clock stalls after launch kept exclusion pinned.
Ubuntu still reported both DP and HDMI pairs disconnected. Next correlate
one cable cycle with a specific HPD pin, then qualify the native grant,
raw clock, UC mappings and recovery. No live AUX, panel or source writes,
physical trial or boot media changes.

2026-12-25. OS baseline `6c34c8236`, ports `d2be59c1`. Ubuntu reported
DP-1 on AUX B and DP-2 on AUX C. Both external DP and both HDMI connectors
were disconnected. The [external DisplayPort model](../display-presentation.md#external-displayport-diagnostic-model)
decoded the internal panel's 128-byte EDID as 1366×768, 72 MHz with totals
1500×800. Host and Q35 fixtures passed simulated one-, two- and four-lane
training, scanout checks, unplug and rollback. Host ASan and UBSan passed.
Next correlate a physical cable cycle with the HPD signal and AUX channel
before qualifying an external hardware provider. No native display writes,
physical trial or boot media changes.

2026-12-25. OS baseline `556ac562c`, ports `d2be59c1`. Q35 ran the
Wayland demo across two virtual displays. It entered both during a drag,
left the first, then left the second before registry removal. The second
display returned as `SRV-2`. Native Qt Widgets input and close passed.
The [read-only hotplug diagnostic](../display-presentation.md#external-hotplug-signal-diagnostic)
is host tested only. Simulated B transitions survived noise on C, and
failed reads and uncertain cleanup emitted no levels. Next verify port
wiring and a cable cycle in an attended observation with recovery
confirmed. No physical trial, hardware writes or boot media changes.

2026-12-25. OS baseline `471eb6ec4`, ports `d2be59c1`. A disposable Q35
guest with the [extended layout](../display-presentation.md#multiple-virtio-outputs)
went from two displays to one, two, three and back to two without further
input. The third display produced an L-shaped layout with two 640×500 views
and one 640×300 view. The snapped client resized at every transition.
Idle mirror reconnect, single-display recovery and GPU reset passed.
The explicit boot layout supplies geometry when host positions overlap.
No physical trial or boot media changes. Physical Intel hotplug and
Wayland per-monitor membership remain open.

2026-12-24. OS `0cbd6cded`, ports `d2be59c1`. A disposable Q35 guest
added and reconnected a second mirror while the desktop was running.
The extended test snapped a window across two 640×800 outputs to
(964, 52) at 308×668. Primary-only recovery passed after teaching the
test to recognize the shell stop message interrupted by teardown logs.
Host fixtures checked read-only Broadwell routes, including eDP, DP and
HDMI. No physical connector test or boot media changes. See the
[display contract](../display-presentation.md#multiple-virtio-outputs).
Further work includes arbitrary layouts, idle hotplug and Intel cable
detection.

2026-12-24. OS `89ae74d46`, ports `d2be59c1`. The host VirtIO model
verified independent images and damage in slots 0 and 3, resource budgets,
reset and quarantine. The sanitizer run and display lease tests passed.
Q35 with two 1280×800 VirtIO outputs mirrored the desktop before and after
a window move and restored the console. The primary-only guest also passed
scrolling, compositor and supervisor termination and reacquisition with
the same kernel. See [multiple outputs](../display-presentation.md#multiple-virtio-outputs).
No physical trial or boot media changes. Next steps include live connector
refresh and extended desktop placement.

## Wayland desktop experiment

2026-12-24. Wayland output lifecycle and stale runtime cleanup from OS
`129adf847` with ports `d2be59c1`. Linux Qt checked a simulated second
display, repositioning, unplug, reconnect and surface membership. A paired
client and server checked a bind racing with unplug and a late release.
The disposable Q35 guest exercised one framebuffer, keyboard, C demo,
Weston, Qt and collection of a deliberately abandoned runtime. The disk
check found no leftovers. Hardware connector discovery and physical
hotplug remain untested. See the [bridge contract](../wayland.md#display-output).

2026-12-24. Wayland output and runtime directories from OS `6f738500b`
and ports `d2be59c1`. The disposable Q35 guest checked output versions
1 and 4 at 1280×800, owner-only runtime permissions, keyboard input
and clean client shutdown. The Linux Qt fixture observed a second mode
at 1440×900 logical pixels and checked failed launches and safe cleanup.
No physical display or storage testing. See the [bridge contract](../wayland.md#display-output).

2026-12-24. Qt XKB integration from OS `60f256b42` and ports `28482b66`,
with the tested ports tree merged in `d2be59c1` (SrvrPorts #42).
Qt consumed the Wayland seat's US map through static libxkbcommon in a
disposable Q35 guest. Shift, Caps Lock, Backspace, punctuation and Return
produced `Hello, Qt Widgets!`. Ctrl+A, Backspace and a button click restored
`Hello, SrvrOS`. The window retired and both client and bridge exited
cleanly. No physical trials or changes to the default image.

2026-12-24. Native Qt build from OS `a3f66ef40`, rebased on
`505f425fc` with merged ports `28482b66` (SrvrPorts #41).
The static QtCore executable passed the [event loop test](../wayland.md#native-qt-event-loop)
in a disposable Q35 guest with KVM. It received the worker's queued signal
and UTF-8 socket data, then exited with status 0. The host Qt Widgets
interaction test passed again. The [Widgets client](../wayland.md#native-qt-widgets-window)
linked with the static Wayland platform and xdg-shell plugins. QEMU
rendered the greeting, text field and button. Clicking changed the
native title. The client and bridge exited cleanly. The combined
C demo, Weston and Qt smoke passed. Qt keyboard mapping remains open.
No changes to the default ISO or physical hardware.

2026-12-24. Qt Widgets bring-up from OS `0dbe6a14d` and ports `c15818d`.
Widgets `7ddcbd3e6` and apps `4ffe2abfd` remain pinned. The Linux
Qt 6.10.2 client passed typing, clicking, resize and shutdown through the
bridge with a test desktop. The QEMU Wayland regression passed with the
C client and Weston. Early runs hit interleaved serial records. The
[Qt check](../wayland.md#qt-widgets-bring-up) compiles the sample and
QCoreApplication for SrvrOS. Linking and running guest Qt remain open.
No physical or default image changes.

2026-12-24. Local font experiment on OS `e26d9f797` and ports `5ac836255`
with widgets `7ddcbd3e6` and apps `4ffe2abfd`. The desktop host suite and
[Wayland guest](../wayland.md) passed. QEMU/KVM exercised Fontconfig
family selection, HarfBuzz ligatures and Arabic shaping, FreeType grayscale
rendering, editing and resize. An earlier run split a retirement message
across serial writers. The rerun captured all three retirements and clean
exits. No physical or system-wide font changes.

2026-12-24. Keyboard follow-up from OS `15cf1a7d0` and ports `7ce034550`.
The host and disposable guest checked the 85-key US map. QEMU/KVM passed
modifier combinations, title editing, native focus changes and Escape in
Weston simple-shm. The desktop ABI and standard image are unchanged.

2026-12-24. The opt-in [Wayland bridge](../wayland.md) passed the desktop
host suite and disposable QEMU/KVM test with the upstream simple-shm
client and native Text. Local work is based on OS `cc7b0298d`, ports
`c17707b05`, apps `4ffe2abfd` and widgets `7ddcbd3e6`. The port
adaptation and OS consumer were tested together. No physical staging
or shared scanout changes.

## Saved Home trackpad timing

Release `18fa2a5ff5669a6e` passed battery preflight and recorded 1,169
trackpad reports without errors or malformed packets. Contact dispatch
gaps averaged 11.607 ms and peaked at 38.681 ms. The oldest queued
input waited up to 50.561 ms. Cursor consumption to final blit averaged
16.346 ms with a 77.305 ms maximum. These software intervals overlap
and exclude physical arrival and panel scanout. There were no drag
frames in this baseline.

The saved Home build now uses the Air6,2 bounded FIFO service with
the Air7,1 product ID (05ac:0290, revision 0171, port 5). It checks
during mouse scans, uploads and up to 16 times per ordinary Broadwell
flip. It skips initial presentation and firmware handback. Pointer
gain, gestures and presentation policy are unchanged.

Native release `7d205a635fa64b5c` at `eca62d8ff` passed the operator's
responsiveness check. All 1,827 reports were free of errors and malformed
packets. The extra service rearmed all 1,310 reports it handled, including
965 during display waits. The mean contact dispatch gap fell to 8.558 ms.
The display released without fault, battery monitoring ran and the verified
exit replayed with all 432 prior workspace files unchanged.

This was a functional check. The two short drags produced 148 frames.
Seven of 142 measured intervals exceeded 25 ms. The longest took
280.203 ms, including 277.318 ms after submission. Cursor consumption
to final blit averaged 18.829 ms. The workloads differed and these
results do not establish a whole-session latency bound.

## Ordinary Home battery preflight

Release `8cbb61c8dc5fc04d` at `4ff0f466b` returned with zero battery
reads. Native preflight rejected SSDT fingerprint `27434baee218e6f7`
before taking ownership. The desktop lifetime drained and the exit
snapshot verified. All 426 prior workspace files were unchanged.
The subsequent Ubuntu DSDT and eight SSDTs match the working baseline
byte for byte. The failed boot has no table identity or checksum in its
log. The original admission rules remain in force.

**Instrumented Home passed.** Release `18fa2a5ff5669a6e` at `6a76c9771`
matched the baseline for all eight SSDTs at discovery, before battery
startup and after Home retired. All checksums were valid and both the
full table and AML fingerprints were stable. Home read the battery cache
67 times on AC, advancing from generation 3 to 27. The service recorded
26 attempts, no rejections, errors or denied operations, and a clean
detach. The operator reported normal operation. Live and archived exit
evidence agree. One profile save accounted for the only change among
429 existing workspace files. Ubuntu remains the default with no pending
request. The earlier refusal did not recur, so its cause remains open.
Retain the read-only checkpoints for any recurrence.

## Saved Wi-Fi in Home

[Saved Home](../testing.md#air71-saved-home) extends daily Home with
opt-in, shared WPA2 profiles and automatic reconnection. The separate savedcheck image runs five internet checks on
a saved channel 161 connection. The daily image remains session-only.

Release `471d4b94835e9255` at `eba4d6b95` saved one profile and completed
two channel 161 leases. The operator reported working ping. Both leases
retired cleanly with no recorded loss. The USB gained one 544-byte store
and one session with a verified exit. Prior files were unchanged and Ubuntu
is the default with no outstanding request.

**First attempt.** Net failed appeared before DNS. The HTTP client exited
with status 2 because its exact flags check excluded profile support.
The client now accepts profile mode only on a saved row and still rejects
storage errors and pending refresh. The run recorded zero rescans and
zero automatic joins.

**Cold autojoin passed.** Release `9ee8b84e641a7f03` at `22cd1ea8d`
joined the saved network on channel 161 once without a new save or
rescan. All five DNS lookups and HTTP requests to example.com succeeded
on the same connection in 125.731 seconds. No link or lease loss was
reported. Battery monitoring advanced through 53 generations. Home
exited connected, cleared its lease and keys, stopped the worker and
released all DMA mappings. The verified exit and replay agree. All 423
prior workspace files, including the profile store, were unchanged.

Use `air71-saved` for everyday Home with automatic reconnection and
manual exit. It omits the automatic internet checks.

**Ordinary Saved Home passed.** Release `7d205a635fa64b5c` automatically
joined a saved WPA2 network on channel 10 while battery monitoring and
tear-free presentation were active. DHCP configured the connection.
Home recorded one automatic join, no profile writes and no link losses.
Exit cleared the lease, disconnected and retired the radio. The
[trackpad trial](#saved-home-trackpad-timing) records the same session's
display handback and verified exit. Explicit rescan after Disconnect
and recovery from actual signal loss remain unverified on hardware.

## Normal Home with built-in Wi-Fi

[Daily Home](../testing.md#air71-daily-home) passed its first native run
on release `1b8202fb95336183` at `75278713c`. Battery reports spanned
557.545 seconds with 556 fresh reads through generation 209 on AC.
One manual WPA2 join on channel 10 obtained a DHCP lease and remained
connected at exit with zero reported losses. No automatic join, saved
profile, HTTP series or device-test receipt appeared. The logs establish
session duration without an exact connected-time measurement.

Home rendered 3,401 frames. Display handback completed without a fault.
The network worker stopped, keys and lease were cleared, and all 8,921
DMA mappings were released. Battery and audio services retired cleanly.
Archived replay matched one verified exit. Offline USB checks passed and
all 416 prior files were unchanged. Ubuntu Wi-Fi recovered, the used
request was cleared and Ubuntu remains the default.

Daily Home behavior follows the supervised session model.
It starts the ordinary desktop with battery monitoring, gestures, tear-free
display, HDA, panel and keyboard brightness, sensors, the USB workspace and
interactive BCM4360 Wi-Fi. The user chooses whether to join. Nothing opens
Wi-Fi Settings, tests the connection, moves a window, changes the lights
or ends Home on a timer. One manual exit retires the desktop and radio,
saves the log, unmounts the workspace and returns to Ubuntu.

The local one-shot service accepts 2–256 distinct sorted session names.
It checks the count and every prior directory before selecting the release.
The new baseline contains 147 sessions and 416 files. No history was removed.
With 256 directory names the local GRUB scratch test selected current once,
then Ubuntu on both sector sizes. Replay, same-count replacement, missing
USB, a write failure and cancellation all selected Ubuntu.

## Connected Home with battery monitoring

[Connected Home](../testing.md#air71-connected-home) passed the automated
native trial on release `9dbee12f59e5a85e` at `581450820`. One channel 161
join sustained five DNS lookups and HTTP 200 responses on the same lease
over 126.803 seconds. Each request returned TCP to idle. Home observed
148 fresh battery reads across generations 1 through 56 on AC, advancing
CPU and fan samples, and audio readiness. Settings completed 120 motion
steps during 244 frames. Both lights returned to baseline without errors.
The trial did not assess visual quality, speaker output, physical keys
or a charger transition.

The desktop lifetime drained, the battery service retired without errors,
and Wi-Fi disconnected, cleared its lease, removed keys and released all
30,491 DMA mappings. One session matched. Archived replay and offline USB
checks passed with all 413 prior files unchanged. Ubuntu Wi-Fi recovered
and the used boot request was cleared. That run brought the workspace to
147 sessions, exceeding the previous 146-session guard limit.

The Air7,1 private image combines the existing battery
supervisor with one interactive Wi-Fi Home visit, tear-free display,
gestures, panel and keyboard lighting, sensors, HDA and the USB workspace.
The radio waits for the supervised desktop's first frame. The monitor
retains the native mount hold and the session log stays in RAM between
the attach checkpoint and the final save. Exiting while connected tests
retirement and returns directly to Ubuntu. Wi-Fi credentials remain
session-only. The ordinary offline Home image is unchanged.

## Combined Home reconnect trial

The first [Home reconnect](../testing.md#air71-home-reconnect) run was
incomplete on release `788e9eebf2dd1896` at `f7064b4ed`. Channel 10
passed DNS and one HTTP 200 check in 1.268 seconds. TCP returned to idle
on the same lease. The operator exited while connected before clicking
Disconnect. No second join or sustained channel 161 series ran.

Home disconnected on exit, removed keys, cleared the lease and retired
all 8,119 DMA mappings. Audio and display closed cleanly. One session
matched and the archived replay agreed. All 407 prior files matched.
Offline checks passed and Ubuntu Wi-Fi recovered. The used request was
cleared and Ubuntu remains the default.

The unchanged repeat passed explicit Disconnect in Settings and a fresh
channel 161 join. Both connections used 161, so switching bands within
one Home visit remains untested. The first lookup and HTTP GET succeeded
in 1.682 seconds. Settings issued one successful Disconnect at generation
1 and Home verified idle network state before generation 2. Five more
DNS and HTTP 200 checks completed over 125.681 seconds on the second
lease. All six returned TCP to idle. The same worker served both joins.

Exiting connected released the second association. Both leases cleared,
keys were removed, the pool was scrubbed three times and the driver
retired 1,932 and 40,154 DMA mappings respectively. Audio and display
closed cleanly. One session matched and archived replay agreed. All 410
prior files matched. USB checks and Ubuntu Wi-Fi recovery passed. The
used request was cleared and recovery verified.

The separate profile keeps channel 161 selectable alongside
another channel with the same network name. Settings owns both joins and
the first disconnect. Home launches bounded background checks after each
join, reports progress in the top bar and uses the existing shutdown path
on exit. This profile keeps battery monitoring off for the single visit.

## Interactive Wi-Fi Home trial

[Session-only Wi-Fi Home](../testing.md#air71-wi-fi-home) passed manual join
and exit while connected on release `5453c32fa5731176` at `dfcb61a32`.
The scan took 2.414 s and published 13 rows. The selected network used
channel 10 at 20 MHz. WPA2, DHCP and 339 decrypted frames verified.
The worker processed 38 packets. No profile saves or autojoins occurred.
No application TCP transfer was recorded.

The operator left Wi-Fi connected on exit. Home issued the disconnect,
stopped the worker, cleared the lease, removed the keys and provider,
scrubbed the pool twice and retired all 1,984 DMA mappings. Audio was
quiet and display handback completed. One session matched, archived replay
agreed, all 404 prior files matched and offline checks passed. Ubuntu Wi-Fi
recovered. The used request was cleared and recovery verified. Explicit
Settings Disconnect, reselection and channel 161 remain unverified in Home.

The isolated Air7,1 profile uses the matched desktop and Settings with
the local BCM4360 driver. It keeps the Air7,1 panel, gestures, lighting,
audio and USB workspace. The radio supervisor owns a single Home visit
and returns directly to Ubuntu. The separate AML battery session stays
off. Only an explicit Settings join can supply credentials. Saved peers,
automatic input and automatic reconnect are disabled. Other Air images
retain their own admission rules.

## Built-in BCM4360 initialization, reception and shutdown

Native attach and detach passed on release `089a77fa27f4dc2e`
at `8f0978c4d`. The single matching session recorded BCM4360 rev 3,
D11 rev 42, PHY 11 rev 1 and board 0117 rev 2205 (hex).
Attach, revision query and detach took 29,666 µs. One timer was
reclaimed. No live allocations, timers, pending callbacks, refusals
or timeouts remained. Final PCI command 0x0402 left bus mastering off
and INTx masked. The watchdog passed. Ubuntu reclaimed the connected
adapter with `wl`. All 355 prior workspace files matched, both USB
allocation checks passed, and the used ticket was cleared.

Native radio preparation passed on release `35904a060a553479`
at `9c9508749`. One matching session saved the first clean detach
before the second PCI claim. Radio startup reported two bands and
38 channels with no power policy error. Seven rings passed inspection.
The driver held the receive producer unchanged, verified all 256 staged
buffers and released all 256 mappings. No transmit mappings, pending
work, live allocations, packets, timers or timeouts remained. Both
handbacks read 0x0402. Ubuntu reconnected with `wl`. All 357 prior
workspace files matched. Both offline allocation checks passed.
The ticket was cleared and Ubuntu remains the default.

Native single-batch reception passed on release `081f18acba950863`
at `b764d7cc7`. One session recorded eight completions on channel 161
in 268,206 µs (1,958 polls). All eight frames were beacons with valid
FCS. No scan, refill or transmit mapping occurred. RX stopped and
the MAC filter returned to 0x40020403. PCIe status remained 0x11.
Both PCI handbacks read 0x0402. All 256 RX mappings and seven rings
were released. No packets, timers, callbacks or allocations remained
in the driver. The exposed DMA pool stayed reserved until reboot.
Ubuntu reconnected with `wl`. All 360 prior workspace files matched,
both offline allocation checks passed and the used ticket was cleared.

Native sustained reception passed on release `cbbb3f36167b59fe`
at `5a06a55e3`. On channel 161, 130 rounds processed and replaced
1,040 frames in 32.884 seconds. The 1,024-slot ring wrapped with
16 further replacements and 1,032 buffer reuses. The first eight
frames included two beacons, both with valid FCS. All 32 timer
requests matched the existing producer. The filter was refreshed
32 times and restored to 0x40020403 on exit. All 1,296 RX mappings
and seven rings were released. There were no TX mappings, pending
callbacks or live driver allocations. RX stopped, both PCI handbacks
read 0x0402 and the exposed pool stayed reserved until reboot.
Ubuntu reconnected with `wl`. All 363 prior files matched and both
offline allocation checks passed. The expanded USB guard at
`0eccf231a` recorded one new session and the used ticket was cleared.

Native passive discovery passed on release `220060420ea72d31`
at `05671e5e9`. The 4.54 s scan visited all 38 allowed channels
(13 at 2.4 GHz and 25 at 5 GHz). It found 63 access points on 11
channels, 21 on the lower band and 42 on the higher band. The service
verified 37 visible and 26 hidden entries, all with signal readings
from −91 to −21 dBm. Of the 63 entries, 52 advertised RSN, five
advertised WPA and 15 matched the PSK/CCMP candidate checks. These
counts overlap. There were no stale, invalid or rejected records.
The service removed the catalog. All 354 RX mappings were released
after 98 refills, with zero TX mappings. The filter was restored,
RX stopped and both PCI handbacks read 0x0402. Ubuntu recovered
with `wl` and carrier up. All 366 prior files matched, both offline
checks passed and the used one-shot request was cleared.
Association and data transfer remain untested on this Air.

Native [held transmit](../testing.md#air-bcm4360-held-transmit-request)
passed on release `6e111ae2fb813de5` at `0bdaf4167`. The focused
passive survey visited 38 channels. The wildcard pass observed 36,
reported one partial event, confirmed three idle reads and decoded
64 records. Both passes agreed on the configured channel 161 peer.
The driver proposed one 269-byte directed probe with a 128-byte
header on queue 3. The adapter suppressed the 16-byte producer
advance. All queues stayed parked. Cancellation succeeded and the
driver restored the original channel (1), station policy and receive
filter. Both PCI handbacks read 0x0402. All 445 RX mappings and one
TX mapping were released with no outstanding callbacks or timers.
Ubuntu reconnected with `wl`. All 369 prior files matched, both
offline checks passed and the used ticket was cleared.

The held trial sent no frame. The following [single probe](../testing.md#air-bcm4360-single-directed-probe)
passed on release `55f6f21668ba450f` at `3e95c49f8`. The live and
scan channels both read 161 before publication. Queue 3 accepted one
269-byte directed probe with a 128-byte header. The producer advanced
from 0xa000 to 0xa010 and the idle reader reached 0x2000a010 without
a fault. Three new frames included one FCS-valid probe response
addressed to the station from the selected AP with matching SSID and
RSN. The result was `phase=probe-reply retired=1 ready=1`.

Cancellation succeeded. The controller returned to channel 1 and
restored its station policy and receive filter. RX stopped, both PCI
handbacks read 0x0402 and all 474 RX mappings and one TX mapping
were released. No live allocations, pending callbacks or timers remained.
Ubuntu reconnected with `wl`. All 372 prior files matched, both offline
checks passed and the used request was cleared.

Native [association and disconnect](../testing.md#air-bcm4360-association-and-disconnect)
passed on release `8b67a63f1c9ba3f6` at `28dc1ff66`. Open system
authentication and association each returned status zero. The station
reported the selected BSSID. The survey and transmit headers agreed
on primary 161 at 80 MHz with center 155 confirmed by the probe reply.
All three channel checks verified the parked startup setting 0x1001.
The AP sent one WPA2 message 1. No key response was sent or key installed.

The station sent a reason 8 disassociation and released it within two
drain polls. The driver confirmed disconnection and restored channel 1,
station policy and receive filter. All five transmissions completed
and were freed (two probes, authentication, association and departure).
All 441 RX and five TX mappings were released. Both PCI handbacks read
0x0402. Ubuntu reconnected with `wl`. All 375 prior files matched,
both offline checks passed and the used request was cleared.

Native [WPA2 peer verification](../testing.md#air-bcm4360-wpa2-peer-verification)
on release `cb68ef129435f110` at `a020504c7` completed the local four-way
handshake on channel 161. The driver verified message 3, installed the
keys, completed message 4 and activated CCMP. No repeat message 3 or
peer disconnect appeared. All 4,000 receive polls ran without a protected
data frame. Encrypted data delivery remains unverified. No IP traffic
was requested.

The station sent a reason 8 disassociation and confirmed disconnect.
Key removal, erasure and radio policy restoration passed. All nine
transmissions completed and all 677 RX and nine TX mappings were released.
Both PCI handbacks read 0x0402. Ubuntu reconnected with `wl`. All 378
prior files matched, both offline checks passed and the ticket was cleared.

Native [encrypted DHCP](../testing.md#air-bcm4360-encrypted-dhcp)
passed on release `4f7aac3c570b6805` at `f904155a5`. On channel 161 the
station completed WPA2 and sent one encrypted Discover and one Request.
Both transmissions completed. Four protected frames decrypted successfully.
The stack accepted one Offer and one ACK and configured an IPv4 address
without a retry. The trial did not run DNS, web requests or Home networking.

The stack cleared its address and retired the adapter callbacks. The station
completed a reason 8 disassociation, removed the keys and restored the
radio policy. All 11 transmissions completed and all 515 RX and 11 TX
mappings were released. Both PCI handbacks read 0x0402. Ubuntu reconnected
with `wl`. All 381 prior files matched, both offline checks passed and the
used boot request was cleared.

Native [HTTP connectivity](../testing.md#air-bcm4360-http) passed on
release `ce3ef43914b10dfb` at `a0c4a5d08`. After WPA2 and DHCP, one ARP
exchange resolved the gateway. One DNS query resolved `example.com`.
The station reused the gateway mapping for one GET and received HTTP 200.
The TCP exchange took 71,483 µs and included a completed final reset.
The network worker stayed off.

All nine protected transmissions completed. Of 19 protected receive
candidates, 18 decrypted and one remained queued at the end of the data
phase. Seven reached the stack. The station cleared the address, retired
the provider, completed reason 8 disassociation, removed the keys and
restored radio policy. All 19 transmissions completed and all 583 RX and
19 TX mappings were released. No live packets, allocations or timers
remained. Both PCI handbacks read 0x0402. Ubuntu reconnected with `wl`.
All 384 prior files matched, both offline checks passed and the used
boot request was cleared.

The [background worker trial](../testing.md#air71-worker-reconnect)
at `071091863`, release `637eeac7f9f77ed9`, stopped during the first
pause. One session matched, with boot and session A only. The operator
photo shows WPA2, DHCP, gateway resolution, DNS and one HTTP exchange
completed. The worker stopped after 54 turns. All nine data transmits
retired, but a receive block-ack negotiation reply showed one sent and
zero released. Two receive frames were pending. No disconnect or clean
retirement was confirmed. The second request and reconnect were never
reached. Do not count this as sustained connectivity.

All 387 prior files matched, both offline checks passed and Ubuntu's
connection recovered. The used ticket was cleared and recovery verified.

The follow-up keeps the same two associations and six requests.
In `lease_between` the Air7,1 worker now has up to 250 ms per busy
period to drain pending traffic within the original 14-second budget.
An idle queue remains mandatory before the next flow. The supervisor
does not pump the device. Worker faults still interrupt the wait and
all shutdown checks remain in force. The host fixture delays a release
past the minimum pause and separately withholds it until timeout.

Release `309bd345c8db634d` at `0fbfd6a65` passed on this unit.
One session completed both WPA2 associations with fresh keys, DHCP,
gateway resolution, DNS and three successful HTTP exchanges per link.
The same worker polled 252 times during the gaps on each connection.
The series took 3.535 and 3.554 seconds. Both ended with HTTP 200.
The second connection released its block-ack reply and all 20 data
transmits. Both generations stopped and scrubbed their DMA storage.
The final report verified disconnect, key removal, zero pending work
and zero live mappings. Neither connection recorded a busy tick, so
the delayed release remains covered only by simulation. This qualifies
a planned reconnect. Unexpected link loss and long runs remain open.

The exit snapshot verified and archived replay matched. All 389 prior
files matched and both offline checks passed. Ubuntu reconnected on
channel 161. Used request cleared, recovery verified, no boot armed.

Release `776858cd95245ea2` at `893aba016` passed the simulated
carrier-loss trial. The first three HTTP requests finished in 5.047 s.
The supervisor observed the local link-down event on its first wait
and used the lost-link shutdown path. The radio disconnected and
restored PCI state, with keys erased and the DMA pool scrubbed before
reuse. Fresh WPA2 authentication, DHCP, gateway resolution and DNS
succeeded. The next three requests finished in 5.085 s, followed by
normal shutdown. Both series ended at HTTP 200.

The worker polled 402 times in each series' two-second gaps. The
supervisor observed busy queues on one tick in the first series and
19 ticks in the second. Both drained within the limits. The replacement
connection retired all 19 data transmits and its block-ack reply with
zero pending RX. Radio time reached 14.540 s of the 15 s budget.
A physical signal outage, loss during an open request and prolonged
operation remain untested on this unit.

The single exit snapshot verified. After correcting the local verifier's
expected prompt to match this build, archived replay matched the live
results. All 392 prior files matched and both offline checks passed.
Ubuntu reconnected on channel 161. Recovery verified and request
cleared. No boot armed.

The [endurance trial](../testing.md#air71-bcm4360-endurance) at
`ae4c4fab6`, release `f0db1c30a7d9546a`, stopped on the second TCP
open in the first association. WPA2, DHCP, gateway resolution, DNS
and the first GET passed. Across the 30-second pause the worker polled
3,001 times with a maximum observed gap of 13,381 µs. Ten busy ticks
drained without timeout. The next SYN had no matching TCP receive
before the two-second limit (`end=3`). The second GET, loss injection
and reconnect were never reached. Radio time was 41.575 s. Endurance
remains unqualified.

All ten protected transmits retired with no driver fault. The worker
stopped, the address cleared, keys were removed and the radio
disconnected. All 7,873 DMA mappings were released. The exit snapshot
verified and the incomplete result replayed from archive. All 395 prior
files matched. Offline checks passed, Ubuntu Wi-Fi recovered, the used
ticket was cleared and no boot is armed.

Release `0680fc805edf2fad` at `c477063fa` reproduced the second
TCP open timeout. The first request succeeded with three admitted TCP
frames and one CCMP open failure in that window. During the 30 s pause
the pinned gateway sent three unicast ARP requests for the leased IP.
During the second open it sent two more by broadcast. The diagnostic
answered none. Both windows showed zero gateway MAC conflicts, zero
CCMP open failures and zero TCP frames at the filter. The worker polled
3,001 times during the pause with a maximum observed gap of 12,124 µs.
The second SYN was sealed and all ten data transmits retired locally.

Unanswered gateway ARP is the leading hypothesis. Test bounded replies
only to validated requests from the pinned router for the current lease.
Keep the idle periods, TCP checks and shutdown requirements unchanged.
The second GET and reconnect remain unqualified in the endurance image.

The worker stopped and cleared its lease, the radio disconnected, keys
were erased and all 8,049 mappings were released. The single exit
snapshot verified and archived replay matched. All 398 prior files
matched and both offline checks passed. Ubuntu Wi-Fi recovered. The
used request was cleared, recovery verified and no boot armed.

The [gateway trial](../testing.md#air71-gateway-replies) passed on
`755f5fe78`, release `a2d36bb65982f725`. The first series ran 60.971 s
and answered two unicast gateway requests. The second ran 61.113 s
and answered one broadcast gateway request. All three replies were
unicast. The worker rejected 17 other requests and rate-limited none.
All six TCP opens received a SYN-ACK, including all four after idle.
All six GETs succeeded and both series ended at HTTP 200. The longest
observed pause between worker polls was 15.628 ms. The filter recorded
one CCMP open failure in each HTTP window. These counts do not identify
the cause. No TCP filter rejections or queue drain timeouts occurred.

The simulated local link loss was observed on the first wait. Both
associations retired all 23 protected transmits and scrubbed their DMA
pools. The final disconnect, key removal and provider retirement verified.
One exit snapshot matched and archived replay agreed. All 401 prior files
matched, both offline checks passed and Ubuntu Wi-Fi recovered. Used
request cleared, recovery verified and no boot armed. This qualifies the
bounded private trial. Home, DHCP renewal and physical outage recovery
remain separate work.

The recurring xHCI failures enumerating two children on the
internal Bluetooth hub preceded Wi-Fi startup again. Track separately.

Ubuntu reports 03:00.0 as 14e4:43a0 revision 03, subsystem 106b:0117,
with BAR0 at 0xc1200000 and BAR2 at 0xc1000000 under `wl`.
Follow [Air BCM4360 attach](../testing.md#air-bcm4360-attach).
The private Air7,1 preparation image requires the same board gate,
adapter identity, watchdog and PCI fence on this unit. After a successful
attach it saves session-a.log, then rechecks ownership before starting
the radio. Require supported bands and channels, power confirmation,
verified receive buffers with the producer held, and a clean stop and
detach. Bus mastering stays disabled and interrupts remain masked.
No scans, network credentials or connection. Keep the local STA object
and linked images private.

The separate [single receive window](../testing.md#air-bcm4360-bounded-receive-service)
targets channel 161 (Ubuntu reported 5805 MHz). It temporarily grants
PCI bus mastering with INTx masked for one validated posting of 256
buffers. The exposed pool stays reserved until reboot. The separate sustained
receive profile reuses the fixed-channel service loop with the same
ownership checks. It must replenish buffers through a ring wrap and
at least 16 more replacements, stop and detach cleanly, and return
control to Ubuntu. Only the first eight frames are sampled for beacon
checks. Use the queue counters to assess sustained reception. Keep
scanning and association disabled during this test.

## Full keyboard brightness in Home, 2026-12-20

On `device/macbookair7-1/desktop`, keep the existing companion pins and
use the Settings → Devices keyboard slider already provided by desktools.
The `--air71-keylight-range` option replaces `--air71-keylight` in the
stage command below. It selects `srvros.smc=air71-range`. The limited
and read-only profiles keep their original permissions. The same hardware
and LKSB checks apply. The slider stays disabled until an explicit F5
off command completes on each visit. It shows the requested level because
the device is write-only. F5 and F6 repeat in steps of 16 with a final
step to 255. New requests can replace pending ones while one worker
serializes the controller writes. Exit cancels pending input and sends
off if needed before display handback.

Run `make test-smc test-keyboard test-settings test-slider test-air71-home`
and `build/tests/gui-host`, then use `--air71-range-model` and both
exact EFI paths. On AC with the workspace attached, start dark. In
Settings → Devices press F5, hold F6 to full, release and hold F5 to
dark. Verify repeat stops on release. Drag keyboard brightness low, high
and halfway. Leave it halfway. Exit with Control + Option + Escape,
check for dark keys and wait for the save. Run `desktop home` and repeat
if dark. Exit, wait for the save, then `reboot`. Compare the repeat and
slider receipts with both exits and the observed light levels.

### Full-range native return, 2026-12-20

Release `590c0948a7bd7267` from `0325c5bff` recorded two Home visits
in one boot. On the first visit the light reached 255. The controller
accepted slider values 152 and 44. The desktop logged 30 F5 and 15 F6
repeat events. On reopening, individual presses reached 208. The
slider and held repeats were exercised only on the first visit.
Both exits completed automatic shutoff with zero controller errors.
The operator confirmed slider response, repeat stopping on release,
dark keys at both exits, and automatic Ubuntu return.

The generic collector could identify only the first visit. Independent
replay of the overlapping snapshots verified both visits, both exits,
888 frames without display fault or fallback and 27 battery attempts
without rejection. All 348 prior files matched. The service verified
recovery and the filesystem, and the used request was cleared.

### Remaining desktop checks

This keyboard profile leaves the radio alone. The subsequent
[Saved Wi-Fi trials](#saved-wi-fi-in-home) verified the built-in
BCM4360 on this unit.

Other follow-up checks include idle dimming and activity restore on
battery, stereo WAV playback and headphone changes, and hot-plug media
while the workspace remains mounted. Lid sleep and resume require a
separate power trial. Finish with a combined Home session, reopen and
return to Ubuntu.

## Keyboard lighting trial, 2026-12-20

The operator confirmed the panel and audio hotkeys on release
`5db1e58a7d697a0b` (source `b248d95c0`). One Home session recorded
21 brightness changes, original duty restored, 448 display frames and
15 battery attempts without errors. All 338 prior files matched.
The generic collector interpreted the volume receipt as an audio power
diagnostic. Independent replay of the archived Home stream verified
the session and exit hashes. Reopening remains to be tested with these keys.

On `device/macbookair7-1/desktop`, add `--air71-keylight` to the v55
stage command below. This selects `srvros.smc=air71-keys` in place of
the read-only SMC token. Keep the app, widget and ports pins unchanged.
Run `make test-smc test-air71-home`, use the `--air71-keylight-model`
rehearsal and verify both exact EFI paths. The existing fan worker must
match the Air7,1 GPU, subsystem, PCH, firmware, one fan and exact LKSB
metadata (two bytes, type `{lkb`, flags 0x50). No fan control or slider.
The keyboard light is write-only. A successful transaction cannot prove
the illumination level.

Keep AC and USB connected. If the keyboard is already lit, exit without
testing. In a dim room press F5 to establish off, F6 twice, F5 twice
and F6 once, two seconds apart. Expect levels 0, 32, 64, 32, 0 and 32
out of 255. Exit with Control + Option + Escape and check for dark keys.
Wait for log save and repeat with `desktop home` if dark. Exit, wait for
save and type `reboot`. Compare `air71-keylight-input` requests and the
exit summary with visual results. F5/F6 counts are per visit, worker
totals are cumulative. Require clean handback on both visits.

Release `1e70be0baa884aa6` from `107966110` returned two Home visits
in one boot. The operator confirmed the new hotkeys worked. Both visits
matched LKSB flags 0x50 and reached 64. Of 41 presses, 24 requests
were accepted, 15 reached a limit and two F6 presses found the worker
busy. Both exits recorded level zero without errors. The first used
automatic off and the second was already at zero. Physical shutoff
was not separately confirmed. The general collector could identify
only the first visit. Replay of all six overlapping snapshots verified
both visits against the same release, both display handbacks and seven
battery samples without rejection. All 342 prior files matched. The
used request was cleared and Ubuntu remains the default.

## Home services trial, 2026-12-19

On the merged baseline `0cc06a506`, v54 release `ceb607aebcfe0e1b`
passed normal Home, console return and `desktop home` on one mount.
The long first session rotated its log. The shorter repeat provided
overlapping snapshots of both sessions, 1,721 display frames, no display
fault or fallback and 44 battery attempts with no rejections. The operator
confirmed acceptable motion, battery label changes and automatic Ubuntu
return. All 326 prior files matched. No whole-session pacing claim.

The v55 profile on `device/macbookair7-1/desktop` keeps the same app,
widget and ports pins. Scope
covers the Air7,1 Home build, display owner, Settings, codec admission,
boot profile, installer and tests. The v55 kernel alone adds manual
brightness under the active presenter. It checks GPU subsystem 106b:011a,
both mappings, route, period and readback. It restores the exact original
duty before releasing the plane. No automatic dimming. The onboard
controller must match 00:1b.0, 8086:9ca0 rev 03, subsystem 8086:7270.
The CS4208 must match 106b:7d00. Start muted at 10% volume. Temperature,
read-only SMC fan telemetry and USB ECM discovery persist across exits.
No radio, charger control or diagnostic power transitions.

Build `make air71-services build/air71-services/vm.elf build/srvros-x86_64.iso`.
Run `make test-air71-brightness test-hda test-air71-home`. Rehearse with
`tools/test_intel_gt_early_q35.py --air71-services-model`, then stage
`tools/hardware_boot.py stage --desktop-volume 6ADA-85BB --desktop-battery --desktop-services`
and exercise both EFI paths with `tools/test_intel_gt_early_q35.py --release RELEASE`.
Use the installed USB guard, preserve the recovery image and keep the
charger and workspace connected.

On each visit check the AC label, drag a window and change Settings brightness
up one step and back. Test speakers at 10%, then 25% only if clear. Stop on
distortion. Check left and right with `playwav /fat/share/examples/stereo.wav`.
Observe System → Sensors for 30 seconds and try Pause and Refresh.
Use Control + Option + Escape and wait for each log save. Run `desktop home`
after the first exit and `reboot` after the second. Check both log tails,
PWM restoration, PCM completion, fan and CPU samples, battery retirement,
display handback and Ubuntu return. No Ethernet adapter is attached.

### Services return and function keys

Release `0fd72abcc6f1ad72` from `5302b15f3` returned one session on
2026-12-19. All 334 previous files matched. Live and archived logs matched
the same exit snapshot. The general collector recognizes prefix markers,
so the longer receipt strings in this handoff did not all match. Replay
of the four overlapping snapshots verified the release, display and
battery service lifetimes. The display handed back after 935 frames
without fault or fallback. The battery worker retired after 27 attempts
without errors. Fan and CPU readings reached 80 samples each. The
speaker test completed at 10% and the operator reported hearing it.
Settings read 16% twice. No submitted PCM data, panel duty change or
second session was recorded. Those checks remain open.

The next v55 trial on the same branch adds an Air7,1 mode to the GUI
brightness interface and desktop keyboard dispatch. Keep the companion
pins and boot profile unchanged. F1 and F2 use the owned panel path.
Shift+F1 opens Help. F10 toggles mute and F11/F12 change volume in
five-point steps while idle. Volume Up stops at 25% and leaves higher
settings unchanged. No keyboard illumination, automatic dimming or
new SMC writes. The framebuffer fallback must refuse brightness.

Run `make test-keyboard test-volume-keys test-air71-brightness` and the
v55 model and exact-stage rehearsals above. On AC with the workspace
attached, try F2 then F1 in Settings → Devices. Try the slider and
return to the original setting. Pause between F12, F11, F10 and F10.
Check the level and try the tone at 10%. Exit and reopen with
`desktop home`, repeat, then exit and reboot. Compare the key requests
and resulting levels with the panel restoration and audio state in each
session. The USB guard tracks boot selection separately from Home re-entry.

## Identity and scope

The Ubuntu 26.04.1 UEFI inventory used kernel 7.0.0-30-generic on a Core i5-5250U
with 3.2 GiB usable RAM and Apple AP0128H NVMe storage. Local inventory
`build/hardware/20261214-194956` contains 17 ACPI tables and reports no
missing reads. The external GPT USB workspace is separate from Ubuntu.

The local device branch is `device/macbookair7-1/bringup` from `4af521f9f`.
The first trial covers RAM boot, input enumeration, a bounded laptop probe,
USB log persistence and recovery. The only shared code change at staging
restored release selection and validation in `tools/hardware_boot_smoke.py`.
That first stage left kernel, drivers and companion pins unchanged.

## Comparison with the reference Air

| Component | This Air7,1 | Reference Air7,2 |
| --- | --- | --- |
| Board | Mac-9F18E312C5C2BF0B | Mac-937CB26E2E02BB01 |
| Boot ROM | 489.0.0.0.0 | 489.0.0.0.0 |
| Intel HD 6000 | 8086:1626, eDP 1366×768 | 8086:1626, eDP 1440×900 |
| USB host | 8086:9cb1, topcase on port 5 | 8086:9cb1, topcase on port 5 |
| Apple topcase | 05ac:0290 revision 0171 | 05ac:0291 |
| HDA and CS4208 | 8086:9ca0, 1013:4208, subsystem 106b:7d00 | Same controller and codec, subsystem 106b:7e00 |

The 84-byte USB configuration matches both 0290 and 0291 configuration
fixtures in `tools/fixtures` byte for byte. The [reference layout](../hardware-development.md) applies.
Interrupt IN endpoints 81/82/83 use 64-byte packets at intervals 8/8/1.
Linux uses usbhid on interfaces 0 and 1 and bcm5974 on interface 2. The
revision and configuration length match the existing 0290 checks in xHCI.
The guided keyboard test passed. The desktop trial below covers physical button and scroll activity.
The audio subsystem differs from the [reference codec profile](../hardware-driver-inventory.md).
The separate route below is for attended tests only. Native audio remains unverified.

The captured 35,034-byte DSDT passes all three Air digest boundaries
(final FNV-1a `e0f810cb41f75c0b`). The kernel's laptop_resources_parse
also accepted the ECDT and FACP offline. The 8086:9cc3 PCH and GPU match.
The read-only probe can therefore print `firmware=MacBookAir7,2` on this
unit. That string names the matching firmware profile. Use DMI to identify
the actual model. Power management, brightness and SMC remain untested.

## First trial and recovery

Console release `74fb9f1f1dab7f3d` passed GRUB, RAM root and USB keyboard
checks in QEMU. The selected v19 diagnostic `e2b931b88a44c5ac` passed two
exact-stage VM runs. With disposable GPT storage it saved logs, unmounted
cleanly and reset. With storage absent it returned without starting the probe.
The installed EFI copy matches the tested manifest. Ubuntu remains the
default and no one-shot was armed at installation. The profile skips the
desktop, optional AML, battery service and audio tests.

### Native return on 2026-12-14

One GRUB one-shot request produced four boots of the same v19 release.
The operator selected Ubuntu manually to stop the cycle. The standard
collector correctly reported an ambiguous session match. No session was
discarded or treated as a unique return. The local archive outside the
checkout is `../air71-evidence/e2b931b88a44c5ac/`. It includes the original
handoff, collector result, verified payload, all eight log files and
`after.json` with individual timestamps and hashes.

All four boots reached init readiness on a RAM root with AHCI disabled,
reported a 1366×768 32-bit framebuffer and configured the 05ac:0290 keyboard
on port 5. No key reports were captured. Two child descriptors on ports
1 and 2 of the 0a5c:4500 hub failed on every boot. The keyboard and USB
storage were on separate root ports. The read-only probe reported the
Air7,2 firmware profile and consistent PWM mode 2, duty 436, period 2777.
No brightness change was attempted.

Each session mounted usb0p2 at /work, recorded `completed=yes` and passed
independent boot and exit snapshot length and release checks. All four
pre-existing workspace files retained their hashes. The last snapshot
precedes unmount, so the native unmount result remains unknown.

Ubuntu returned on Boot0000 with a changed boot ID and empty GRUB
`next_entry`. The generated GRUB file was verified at install and was
root-only at collection. No previous SrvrOS recovery release exists.
The cause of the repeated selection remains open. Do not rely on
`grub-reboot` for unattended trials here. Use manual GRUB selection
for the next attended keyboard check and confirm default Ubuntu return
before resuming automated trials.

### Boot selection investigation and attended input plan

The generated Ubuntu GRUB header loads the environment, selects a pending
entry and calls `save_env next_entry` after clearing it. The ordinary default
is entry 0 (Ubuntu). The SrvrOS fragment adds a five-second menu. In a
disposable VM, this unit's shim, GRUB EFI binary and generated selection
logic ran twice on each of two ext4 images on emulated NVMe (4096-byte and
512-byte logical sectors). In both cases GRUB selected `srvros-current`,
the on-disk variable became empty, and the second launch selected 0. The
fixture stopped after selection. It did not reproduce native reset behavior
or identify the cause of the four physical boots.

For this unit use a normal Ubuntu restart with no pending entry, manually
choose the current SrvrOS item once, then let Ubuntu start by default.
If SrvrOS remains highlighted on return, choose Ubuntu and record a failed
return. Do not repeat the one-shot command.

Guided v28 release `7d20b9d274edcdc3` passed the exact-stage GPT VM test.
All ten prompts passed with no dropped input. Saved log bytes, clean
exFAT unmount and guest reset passed. In the native trial use only the
built-in keyboard, follow the on-screen prompts and keep USB connected.
Each step has a 90-second deadline. Inspect the saved keyboard result,
drop count and exit snapshot after returning. Separately confirm whether
Ubuntu returned without intervention. The basic desktop and trackpad
trial follows this check.

The v53 basic desktop release `b01bbc5db9b59bd4` enables trackpad gestures
and the guest checklist without optional audio, brightness, battery or
AML profiles. The final exact-stage GPT VM run passed two sessions at
1280×800, including Text save/reopen, screenshot persistence, 60 USB
copy/sync/readback rounds, settings after restart and two clean unmounts.
The physical 1366×768 layout and actual trackpad remain untested.

Earlier VM failures exposed a Settings exit message split by compositor
output, a stale preferences expectation and false alerts on successful
scheduler records. The host checks now recognize the matching process
exit, verify every version 8 preference field and distinguish successful
phase accounting from failures. The archived log replay and fresh run
both passed. Local receipts are under `build/review/air71-input/`
(`keyboard`, `desktop-4`). No guest code changed.

The first keyboard attempt on 2026-12-14 produced no new USB session.
The Ubuntu boot ID changed, but only 18 seconds elapsed between the last
shutdown journal entry and the first new one. All 12 baseline files were
unchanged. Both installed payloads verified and the GRUB one-shot field was
empty. There is no evidence of keyboard-test startup, typing success or
automatic recovery. Keep the incomplete result in
`build/trials/air71-keyboard/after.json`. A separate unarmed retry record
is in `build/trials/air71-keyboard-02`.

### Guided keyboard passed on the second attempt

On 2026-12-14, release `7d20b9d274edcdc3` produced one new session,
`session-000662a23ea5c707-00`. The only enumerated keyboard was the
internal 05ac:0290 on port 5. Lowercase, Shift, Caps Lock on and off,
Delete, Return and all four arrows passed (10/10, zero retries and
zero dropped inputs). The operator confirmed normal typing. Capture
completed and the exit snapshot verified. All 12 prior files retained
their hashes. Ubuntu returned with an empty next entry. Whether the
return was automatic remains unconfirmed.

The local archive is `../air71-evidence/7d20b9d274edcdc3/retry-02/`.
Keep this keyboard release as the previous entry for the v53 desktop
trial. Continue manual GRUB selection and verify pointer alignment,
clicks, scrolling, dragging and Text save/reopen at 1366×768.

### First native desktop session, 2026-12-14

The operator reported that the desktop worked normally. Release
`b01bbc5db9b59bd4` matched one new session, `session-000662a2593b39fc-00`.
The framebuffer was 1366×768. The desktop reported 5,654 frames before
exit. The trackpad delivered 9,514 reports, including 9,272 with contacts
and 753 with a button, with zero malformed reports or errors. Scrolling
registered 1,099 events. Four tap candidates were rejected for physical
input. No accepted taps were logged, so tap-to-click remains unverified.

The three distinct 11-byte runtime24 documents from the guest checklist
and three decodable 1366×768 screenshots survived the reboot. Text reported
successful writes and 11-byte reads. All 15 prior workspace files retained
their hashes. The compositor logged a surface-copy closure for PID 14
after a close request. That child exited with status 0. The cause remains
open. The final snapshot precedes USB unmount.

The first collection flagged the 65,406-byte exit log as incomplete.
The kernel drops the partial first line of a wrapped 65,536-byte snapshot.
The preceding session-a snapshot proves the exact 130-byte trim and all
35,738 overlapping bytes match. The updated collector verified the same
unchanged files. Both collections and the artifacts are archived locally
under `../air71-evidence/b01bbc5db9b59bd4/`. Ubuntu is running with no
pending boot. Keep manual GRUB selection until automatic return is proven.

### Laptop controls and display investigation

On branch `device/macbookair7-1/bringup` at base `4af521f9f`, the current
scope is the Air7,1 CS4208 route in the kernel HDA driver and host model,
the existing v59 brightness/audio/telemetry trial, and read-only assessment
of the Broadwell display path. Keep v53 as the tested desktop fallback.
The Air6,1 Haswell work in PR 567 targets a different GPU. No changes to
companion pins, EC ownership, Air7,2 display admission or firmware are planned.

Release `543886b1afe6fcae` passed the exact-stage v59 GPT rehearsal. Both VM
boots unmounted cleanly. The captured WAV matched both channels, stereo and
quiet tail with zero sample error. The first two rehearsal attempts exposed
interleaved Settings output and a scheduler signal wakeup classified as an
error. After the harness fixes the full run passed with the original payload.
The installer verified current and previous, preserved Ubuntu as default and
left no next entry. There were 25 existing USB files across six sessions and
the workspace. The accepted v53 desktop `b01bbc5db9b59bd4` is previous.
Brightness, audio, fan speed and temperature still require physical evidence.

#### Air7,1 services checklist

For release `543886b1afe6fcae` keep the USB workspace connected. Use the
manual current entry only if that release is shown. Use Command-Space to
open apps. The initial Help page also contains tests for other trials.

1. Try a light one-finger tap without pressing the trackpad button. In
   Settings → Devices, note the starting brightness, move one step up and
   down away from the minimum and restore the original setting.
2. Check for silence at startup. In Sound select Speakers, set 10% and try
   Test sound. If clear, repeat at 25%. Stop on distortion or unexpected
   noise. If silent, record the status without increasing volume.
3. Open System → Sensors. Note CPU core and package temperatures, fan RPM
   and sample ages. Take a screenshot with Command-Shift-3. Watch for fresh
   samples for about two minutes while typing and moving windows.
4. If sound works, run `playwav /fat/share/examples/stereo.wav` in Terminal.
   Listen for left, right and stereo. Replay, try Stop, then Test again.
   Optionally test wired headphones at low volume, select the output manually,
   check that speakers mute, stop playback and restore Speakers.
5. Try Pause and Refresh in Sensors, reopen System and take another screenshot.
   Note any stale values, input stalls or audio drops.
6. Choose SrvrOS → Return to console (F10, End, Return). Wait for
   `USB unmounted=yes`, then type `reboot` at `srv>`. Let Ubuntu start.
   Photograph any errors. Report what worked and what was skipped.

#### Device and display boundaries

Linux shows CS4208 address 0, revision `100300`, speaker pin 12 on DAC 03
and headphones pin 10 on DAC 02 (hex). The new 106b:7d00 check verifies
the captured configuration pair, widget capabilities and GPIO layout
before codec writes. The v59 trial leaves the battery service off. The v19
records show SCI and the EC GPE disabled at entry. They establish no EC
ownership. The Air6,1 battery preflight is specific to Haswell.

The internal panel's checksummed EDID gives 72 MHz and totals 1500×800
(60 Hz). The native framebuffer spans 4,325,376 bytes at pitch 5632,
including 168 bytes of padding per row. The GPU subsystem is 106b:011a.
The plain v1 observation requires this layout, the captured Broadwell BARs,
firmware and chipset. It samples the inherited display twice and retires
temporary mappings. Compare the active pipe, source, stride, plane layout,
live surface and scanline progress before designing a backing check.
A framebuffer address in the aperture alone proves neither page ownership
nor safe reuse. Keep the 1440×900 Air7,2 presenter disabled on this machine.

Read-only display release `d51398acf3150f9a` is staged separately and
uninstalled. Use the exact v1 automatic-return profile. The host model
exercised its actual Limine command and the decoder cross-checks plane
relations against both samples. Q35 correctly refused the hardware with
zero mappings, saved the refusal and reset. Without the workspace it
halted without resetting. Logs are in `build/review/air71-display/final`.
Discard the earlier rehearsal `9d1d7353afbf4d57` whose Air7,1 gate omitted
the automatic-return suffix. Collect the services trial before another
install and preserve the known working desktop.

### Services return and GPU handoff

The v59 return on 2026-12-14 matched one new session for `543886b1afe6fcae`.
Live collection and archive replay verified the exit snapshot. All 25 prior
files retained their hashes. The operator reported good trackpad behavior.
The driver counted 4,381 reports with no errors or malformed reports, 824
scroll events, ten accepted secondary taps and no accepted primary taps.
Two tap-rejection summaries and a surface-copy closure were flagged. PID 8
exited with status 0. The surface-copy cause remains open.

Core/package sensors finished at 65/67 °C and the fan at 2,219 RPM after
155 samples with zero SMC failures. Backlight initialized at 16% and the
CS4208 reported ready with both output capabilities. The logs recorded no
audio tests or PCM submissions. Visible brightness changes, audible output
and primary taps remain unconfirmed. Battery ownership remains off.

The next trial is the standalone `d51398acf3150f9a` observer. Keep the
USB connected and select current manually. Expect no desktop. A saved
refusal can also reset, so check `tools/trial collect build/trials/air71-display --save`
for the matched boot and exit commands, completion marker, register samples
and decoded layout before proceeding. The collector preserves failed
receipts and reports incomplete observation on a refusal. Keep the basic
desktop as previous and the services payload in the external evidence archive.

### Native display observation and backing scope

Release `d51398acf3150f9a` returned one matched session on 2026-12-14.
Both 58-read samples agreed on Pipe A, source 055502ff, plane 98000400,
stride 1600 hex, zero surface/offset/live and framebuffer b0000000. Frames
advanced from 573 to 575, scanline 699 to 61. The eDP transcoder matched
the Linux EDID totals and DDI 82200000. Nine mappings retired, zero writes.
All 30 prior files were unchanged. The initial marker checker missed a
versioned prefix. The corrected live and archived checks verified the same
snapshot hashes. Evidence lives under `../air71-evidence/d51398acf3150f9a`.

Next scope is the v1 read-only backing observer, host model and decoder.
Check the exact Air7,1 tiled layout before reading the fences and 1,056
GGTT entries twice. No surface writes, forcewake, page flips or changes to
the Air7,2 presentation path. This panel's plane control differs from the
Air7,2 value d8000400 as well as its stride and geometry.

The next staged release is `c1aae395389b0cad`, v1 Intel backing with
automatic return, workspace 6ADA-85BB. The host model ran the staged
command with synthetic fence and PTE values and rejected eight mutations
before backing reads. The Q35 run refused the unsupported device with zero
mappings, persisted the refusal and reset. The missing-workspace rehearsal
halted without resetting. The preflight counted 32 files and eight prior
sessions. These are preparation results only.

After manual selection and return, run
`tools/trial collect build/trials/air71-backing --save`. Check the display
and backing reports separately, including mapping retirement, page count,
present and contiguous pages, reserved-memory bounds and matching fences.
A completed observation alone does not establish ownership or permit writes.

### Backing return and shadow trial scope

Native release `c1aae395389b0cad` returned one verified session. The live
and archived receipts match. All 32 prior files were unchanged. Pipe A
retained its observed layout. Both 3,380-read samples gave the same 1,056
present PTEs (hash `381c34449581eb07`), mapping pages 8c001000 through
8c420000 within the reserved 64 MiB graphics region. Fence 0 alone matched
(`021ff02b00000001`). The 34 MiB fence spans more than the 4,325,376-byte
surface. The remaining space cannot be assumed free. All 22 mappings
retired. No GPU writes or ownership changes occurred.

Next scope is the existing shadow buffer lifetime trial, gated on this
machine's read-only display, fence and PTE evidence. Copy only to private
RAM and use frame progress for pacing. Preserve the separate Air7,2
general profile. No hardware submission or physical flip acceptance.

Staged shadow release `a0b7a2c0af9f713a` uses the v1 lifetime auto-return
recipe. Host tests matched the captured fence and page vectors, exercised
the eight cases and rejected modified page, fence and reservation state.
The unsupported Q35 run saved a clean refusal with zero allocations.
Missing storage halted without resetting. The USB preflight recorded
34 files and nine sessions. These results do not measure physical flips.

Collect with `tools/trial collect build/trials/air71-shadow --save` after
the manual current-entry boot. Require a verified exit snapshot, matched
native lifetime receipt, ten frame-paced logical completions, three restores
and unchanged backing. Three injected faults intentionally leave six
private buffers held until restart. A normal reset alone is inconclusive.

### Native shadow lifetime and DMA observation scope

Release `a0b7a2c0af9f713a` returned one verified session. All eight shadow
cases passed in 191,377 µs. Twelve private copies led to ten frame-paced
logical completions and three restores. The maximum wait was 16,614 µs.
The three injected faults retained 6,336 frames until restart as designed.
No hardware writes or hardware completions occurred. The 1,056 PTEs and
all 32 fences matched the prior capture. Live and archive replay agreed,
the recovery payload verified and all 34 previous files were unchanged.

Next scope is the isolated read-only GPU DMA-remapping observation, gated
on that backing. Linux captured the same 136-byte DMAR with checksum zero
and FNV `722775ad66626863`. Ubuntu reports the GPU unit at fed90000 and
reserved ranges fed1c000–fed1ffff and ffd70000–ffd9ffff. Recheck all
resources at runtime. No DMA mapping, control writes or display ownership.

Staged release `4afdeb57a9f5b44f` uses the isolated v1 Intel DMA probe.
The host adapter with the local DMAR and simulated registers rejected
altered checksum and gap edges, then passed two samples and full backing
revalidation. Q35 correctly saved its refusal with zero mappings and reset.
The missing-workspace run halted without reboot. USB preflight found 36
files and ten sessions. All three earlier GPU receipts replayed unchanged.

After manual current-entry selection and return, collect with
`tools/trial collect build/trials/air71-dma --save`. Inspect the native
DMA status, table, resource evidence, both samples and final backing check.
Simulated register values establish no physical translation state. Neither
translation state grants ownership of DMA or presentation buffers.

### Native DMA observation and aperture scope

The live and archived receipts for `4afdeb57a9f5b44f` matched. Both
12-read samples of the GPU remapping unit, taken 20,072 µs apart from the
end of the first to the start of the second, showed translation disabled
and a zero root. Four guards passed. Source 2 matched the declared DMAR
unit and both reserved gap edges. The two mappings retired without writes.
All 1,056 inherited PTEs and 32 fences matched the backing trial. No prior
USB file changed. This observation does not establish DMA exclusion.

Next scope is the exact read-only window recipe. Bind the cache queries
and readout to the captured fence 021ff02b00000001, full backing vector,
Broadwell CPU signature 306d4 and 39 physical address bits. Read 16 GGTT
entries starting at index 8704 after the entire 34 MiB fence. No graphics
memory allocation, PTE writes, target reads or flips are authorized by it.

Staged release `b41fa19aea704b2e` uses the combined v1 cache and window
command. The host adapter rejected a changed pitch field, nonzero secondary
fence and changed final inherited PTE. The model completed five cache
rechecks, two matching synthetic vectors and full backing preservation.
The unsupported VM saved a refusal with no candidate mappings or PTE writes
and reset. The missing-workspace VM halted without reboot. The USB preflight
found 38 files and 11 sessions. The four previous GPU sessions replayed
successfully with the updated collector.

On return use `tools/trial collect build/trials/air71-window --save`. Check
the CPU cache result, native profile binding, aperture geometry, both raw
vectors, final mapping retirement and inherited backing preservation.
No value in a candidate entry establishes permission to replace it.

### EFI capacity during the window trial

The first installation attempt for `b41fa19aea704b2e` stopped at the space
check before changing the selected pair. The ESP held six releases, with
152.0 MiB free and 184.4 MiB required including the 32 MiB margin. Pinned
recovery installs had been retaining superseded current payloads. The
installer now verifies and retires the superseded current after successful
GRUB and state publication when recovery is pinned. A failed install keeps
both original entries. No unrelated directories are scanned for deletion.

The local retry helper checks the exact unused display probe
`d51398acf3150f9a` against its independent archive and boot references.
If space is still needed it moves that copy to
`/var/backups/srvros-d51398acf3150f9a` before retrying. Preserve the tested
desktop `b01bbc5db9b59bd4` and keep Ubuntu as default.

### Window return — b41fa19aea704b2e

After the space recovery and verified install, the operator selected this
release twice manually. The combined collection is ambiguous by design.
Both isolated archive replays verified their exit snapshots with zero
attention counts. The 38 earlier files were unchanged.

Both runs preserved all 1,056 inherited PTEs and all 32 fences. Five cache
rechecks per run found effective UC for the probe pages. MSAC 1 exposes a
256 MiB aperture at 0xb0000000, with 8 MiB of GGTT and a 34 MiB fence.
All four vectors at index 8704 matched the Air7,2 observations, 16 present
entries from 0x8e201001 to 0x8e210001 in steps of 4096. No entries were
written and no mappings remained. The entries are occupied. Keep the
hardware grant closed and check CPU exclusion and refusal next.

### CPU exclusion trial — 37ab9ee9566054bc

Staged from the local changes on 4af521f9f with the v1 handoff profile
and workspace 6ADA-85BB. The Air7,1 path rechecks the panel, backing,
fences, cache and both 16-entry vectors before accepting a snapshot.
The host model detected a changed candidate during revalidation.
Both exact-stage Q35 rehearsals passed. Unsupported graphics acquired
no lease, saved a refusal, unmounted cleanly and reset. With the USB
absent the guest halted without resetting.

Retain b01bbc5db9b59bd4 as recovery. Select current manually once.
After return run `tools/trial collect build/trials/air71-handoff --save`.
Require all seven operations blocked (127), preserved entries, missing
assurances 31, lease released, complete 1, and zero managed pages,
PTE writes, aperture mappings and hardware ownership. This unattended
check cannot establish physical tear-free presentation.

### CPU exclusion return — 37ab9ee9566054bc

Session `000662a3eb820a42-00` passed on this machine. Both archived
replays matched the live collection. The exit snapshot verified with zero
attention counts, all 42 earlier files unchanged and recovery intact.
The observer held the CPU lease and blocked all seven operations (127).
All 1,056 inherited entries and 32 fences matched the backing capture.
The 16 occupied entries matched both window boots. The lease released
cleanly after range refusal (31), with zero managed pages, PTE writes,
aperture mappings and hardware ownership. Ubuntu booted with no pending
GRUB selection. The installer verified the Ubuntu default before boot.
The unprivileged return collector could not reread grub.cfg.

Next scope is the exact read-only GT preflight only. Retain CPU exclusion,
the occupied window and all backing checks. No wake writes, engine reads,
firmware calls, resets or scanout changes are authorized by this result.

### Read-only GT preflight — 63645e49dabe6066

The version 1 preflight on the local changes to 4af521f9f requires the
exact combined command for this Air7,1. The host adapter passed two
request/acknowledgement samples with four temporary mappings retired.
The previous handoff command alone failed GT admission before any GT
register read. The Q35 rehearsal with GPT workspace verified unsupported
device refusal, persisted diagnostics, clean exFAT and automatic reset.

Keep the tested desktop b01bbc5db9b59bd4 as previous and Ubuntu as default.
Select current manually once with 6ADA-85BB attached. After return run
`tools/trial collect build/trials/air71-gt --save`. Require complete
handoff, stable request/acknowledgement and ASLS/SWSCI observations,
five backing guards, four cache checks, before/after preservation and
clean release. No register values confer ownership or permission to wake
the graphics processor.

The absent-workspace rehearsal halted without reboot as expected.
All 485 regression tests and seven archived native replays passed.
The pre-install baseline contains 44 files in 14 sessions.

### GT preflight return — 63645e49dabe6066

Session `000662a40fddf60c-00` passed with verified exit, zero attention
counts, all 44 prior files unchanged and recovery verified. Both independent
replays matched. The complete backing, fences and populated window matched
the handoff trial. Ubuntu returned with no pending GRUB selection. As before,
the unprivileged collector could not reread the generated GRUB menu.

Both passes (3,726 and 3,728 µs) matched Air7,2. Raw request 0x00010000
has zero active low bits. ACK was zero, ASLS 0x8ad03190 and SWSCI 0x8000.
All five guards and four cache checks passed. All four mappings retired,
exclusion released and no wake writes, engine reads, OpRegion mappings or
PTE writes occurred. Proceed only to the fixed-field firmware observation
with the same endpoint and fresh NVS, cache and preservation checks.

### Fixed-field firmware observation — 99596860d8abf418

Staged from local changes on 4af521f9f for 6ADA-85BB. The two handoff
and two GT cache samples all derive WB for 0x8ad03000. The actual guest
must repeat the checks before each mapping and verify a single ACPI NVS
entry covers the header page and the complete 8 KiB extent. The Air7,1
adapter also requires a fresh matching GT result before following ASLS.
The model tested a changed pointer, active request and acknowledgement,
and refused admission from the previous GT-only command. The staged
command requests no wake. The native kernel omits intel_gt_access_open
and intel_gt_access_close.

Keep Ubuntu as default and b01bbc5db9b59bd4 as recovery. Select current
manually once. On return run `tools/trial collect build/trials/air71-fw --save`.
Check the two fixed-field passes, five guards, two WB checks, mapping
retirement, preservation and lease release. Require grants, writes and
wake all zero. A complete observation cannot establish firmware retirement.

All 492 regression tests and eight earlier native replays passed. Q35
refused firmware access on unsupported hardware and verified saved bytes,
clean exFAT and automatic reset. The missing-workspace VM halted without
reset. Pre-install verification found 46 files across 15 sessions.

### Firmware return — 99596860d8abf418

The operator selected SrvrOS twice manually. Separate archived replays
of `000662a42eebd0c9-00` and `000662a436ab808f-00` both verified their exit
snapshots with zero attention counts. All 46 earlier files were unchanged.
Ubuntu returned with no pending GRUB entry and the recovery copy verified.
The unprivileged collector could not reread grub.cfg.

All four 13-word passes matched the Air7,2. The 8 KiB version 2.0 Intel
OpRegion at 0x8ad03190 lies in an ACPI NVS region starting at 0x8ad01000
of length 0x48000. The mailbox mask was 0x1f and all six status words were
zero. Both temporary mappings retired each boot, both leases released and
the inherited entries and fences remained intact. No firmware writes,
wake or hardware grants occurred. These values cannot establish SMM exclusion.

The next target is the dedicated cooperative EFI wake diagnostic only.
Assume participating firmware yields the requester during the bounded
lease. Require the exact resource and boot chain, full native read-only
prerequisites, durable checkpoint and fresh quiet fields before writes.
Keep engine control, GPU memory transfer and presentation disabled.

### Dedicated wake candidate — 5d99e11c21a9fddb

The exact staged ELF matches build/intel-wake/srvros.elf on the local
changes to 4af521f9f. The ordinary kernel lacks intel_gt_access_open,
intel_gt_access_close and the dedicated firmware request. The Air7,1
simulation completed three request-register writes, 46 guards, three
cache checks and full retirement. Missing CPU handoff or changed NVS
bounds prevented all attempts. Q35 saved the preflight checkpoint and
refused the lease with zero attempts. Saved bytes and clean exFAT verified.

This is the first write-capable GPU wake diagnostic for this unit. It
assumes firmware does not compete for the requester while the lease
is live. If the guest stalls, photograph the last screen and restart
manually into Ubuntu. Keep USB 6ADA-85BB attached. Select current once
manually and retain b01bbc5db9b59bd4 as recovery. On return run
`tools/trial collect build/trials/air71-wake --save`. Require a matching
session-a.log checkpoint, version 1 native wake completion, closed lease,
no retained mappings, preserved backing, released CPU exclusion, zero
engine reads and zero GGTT writes. A successful wake is only a prerequisite
for display ownership and does not establish a tear-free desktop.

The missing-USB VM refused wake and halted without reboot. All 503
regression tests and ten archived native replays passed. The verified
pre-install baseline contains 50 files in 17 sessions.

### Wake return without a matching session

Ubuntu boot `8753dfd1-9409-4ffe-8023-dc54c4c9bed2` returned with the
same 17 sessions and all 50 files unchanged on 6ADA-85BB. No new boot
record, session-a checkpoint or exit log was present. This provides no
evidence of wake execution or hardware acceptance. The installed current
and recovery payloads matched their archives. Ubuntu was current and
first in EFI with no GRUB next entry. The unprivileged collector could
not reread grub.cfg. The original run record and no-match report are
preserved outside the checkout under the release and Ubuntu boot ID.

The operator confirmed Ubuntu started before SrvrOS was selected. No
native trial occurred. The retry uses the same verified image and USB
baseline, with the new Ubuntu boot ID recorded and no one-shot armed.

### Wake return — 5d99e11c21a9fddb

The operator confirmed two manual selections. Independent archived replays
of `000662a478c58c14-00` and `000662a492d1ae77-00` verified both checkpoints
and exit snapshots with zero attention counts. The 50 previous files were
unchanged and installed recovery verified. Ubuntu returned first in EFI
with no pending GRUB selection. The collector could not reread grub.cfg.

Both cooperative leases completed (127,553 and 127,560 µs). Each performed
three confirmed writes, 46 guards and three fresh cache checks, retired all
three mappings and released CPU exclusion. The final request mask was
0xffff0000 with no active low bits and ACK zero. All backing entries and
fences matched the earlier GT trial. Neither run accessed engine registers
or wrote page tables. Firmware cooperation remains an assumption.

Next scope is two read-only samples of five graphics engines under a fresh
bounded wake lease. Retain the separate wake-only and ordinary kernels.
No engine control, reader retirement, GPU memory transfer or flip follows.

### Engine observation candidate — 5e22ea82e1f23a33

The staged ELF matches build/intel-engines/srvros.elf on the local changes
to 4af521f9f. Only the census image contains intel_engine_observe among the
ordinary, wake and census kernels checked. Four cache snapshots from the
wake sessions independently derived UC for all five engine pages. Fresh
checks are required during the trial. The Air7,1 simulation completed 60
reads, 89 guards, three wake writes and retirement of all eight aliases.
The GPT workspace VM refused the hardware path, saved the checkpoint and
diagnostics, verified the saved bytes and clean exFAT, and reset.

Keep Ubuntu as default and b01bbc5db9b59bd4 as recovery. Select current
manually once with USB 6ADA-85BB attached. Photograph any stall and
restart manually into Ubuntu. On return collect with
`tools/trial collect build/trials/air71-engines --save`. Require the
matched checkpoint, v2 wake and v1 engine receipts, clean release,
all 60 reads and no engine or page-table writes. Compare both raw
passes, enabled and pending masks to the Air7,2 case (stable, enabled
0x10, pending 0). These observations cannot prove engine retirement.

The absent-workspace VM halted without resetting. All 513 regression
tests and 12 archived native replays passed. The pre-install baseline
contains 56 files in 19 sessions.

### Engine return — 5e22ea82e1f23a33

Session `000662a4bb3b377d-00` passed. Both archived replays verified the
checkpoint and exit log with zero attention counts. All 56 prior files
were unchanged. Recovery verified and Ubuntu returned first in EFI with
no pending GRUB entry. The unprivileged collector could not reread grub.cfg.

Both 30-word passes matched. Only BCS was enabled (mask 0x10) with no
pending bits, start 0x03eef000, control 0xf001, head and tail zero, and
execlist low/high 1/0, matching Air7,2. The census took 35,113 µs and
the full wake interval took 202,734 µs. All 89 guards and eight cache
checks passed. All eight aliases retired and CPU exclusion released.
Backings, fences and window matched both previous wake boots. The three
wake writes did not modify any engine controls or GGTT entries.

Next scope is the dedicated idle BCS diagnostic. This adds the assumption
that firmware yields BCS submission throughout the trial. A fresh complete
idle check is mandatory before the single enable-bit clear. Preserve the
already-disabled observation branch. Keep the display and graphics memory
unchanged. This trial cannot establish reader retirement or display ownership.

### Idle blitter candidate — 69af65ad4bdbe1cf

The exact staged ELF matches build/intel-blitter/srvros.elf from the
local changes to 4af521f9f. The ordinary, wake and engine images omit
the BCS writer. Both native engine cache samples derived UC for all
three display reader pages. The host Air7,1 fixture verified one
enable-bit clear when eligible, zero attempts with changed ring
geometry or busy parser, and observation only for a disabled ring.
The unsupported GPT VM refused before any store, saved its checkpoint
and diagnostics, verified the media and reset.

This first engine-control trial assumes cooperative firmware. It can
leave the blitter disabled until reset. Keep 6ADA-85BB attached and
select current manually once, preserving Ubuntu and b01bbc5db9b59bd4.
Photograph any stall and restart manually into Ubuntu. On return run
`tools/trial collect build/trials/air71-blitter --save`. Require a matched
preflight checkpoint, v3 wake, v1 engine, v2 blitter and v1 reader
receipts. Check all four BCS snapshots, 54 display reads, audio config,
11 retired mappings, original backing and clean wake and CPU release.
An already-disabled ring must have no control attempts or writes.

The missing-USB VM refused wake and halted without resetting. All 525
regression tests and 13 archived native replays passed. The verified
pre-install baseline contains 59 files in 20 sessions.

### Blitter return — 69af65ad4bdbe1cf

The operator selected SrvrOS twice manually. Separate archived replays
verified both preflight checkpoints and exit
snapshots, with zero attention counts and all 59 prior files unchanged.
Recovery verified. Ubuntu returned first in EFI with no GRUB override.
The unprivileged collector could not reread the generated grub.cfg.

| Session | Entry state | Verified control samples | BCS writes | Lease |
| --- | --- | --- | --- | --- |
| 000662a4df1d1183-00 | Disabled | 0, 0, 0, 0 | 0 | 332,077 µs |
| 000662a4e02fccbf-00 | Idle, enabled | f001, f001, f000, f000 | 1 | 333,842 µs |

Both paths retired 11 mappings, released CPU exclusion, preserved all
inherited backing entries and fences, and completed 54 stable display
reads with only Pipe A primary enabled. No display or page-table writes
occurred. PCI 00:03.0 reported 8086:160c, command 6 and D0. PCI bus
mastering is enabled. This cannot establish whether DMA is active.

Next is the isolated display-HDA observer. Ubuntu confirms revision 09,
class 040300, Apple subsystem 011a:106b and the 16 KiB BAR at c1610000.
The reference subsystem is 011b:106b. Keep the HDA owner and all writers
closed on this profile.

### Display-HDA observation candidate — 840d22075d8b5518

The staged image matches build/intel-hda/srvros.elf from local changes
to 4af521f9f. It omits the GPU wake, BCS and HDA owner routines. Four
cache snapshots from the two blitter sessions independently derived UC
at 0xc1610000. The Air7,1 fixture sampled both quiet and active streams,
and refused reads for an Air7,2 subsystem, missing CPU handoff, invalid
BAR, D3 or missing cache proof. Q35 refused before HDA access, verified
the saved diagnostics and clean exFAT, and reset.

Retain Ubuntu as default and b01bbc5db9b59bd4 as recovery. Select current
once manually with 6ADA-85BB attached. Photograph any stall and restart
manually into Ubuntu. Collect after return with
`tools/trial collect build/trials/air71-hda --save`. Check the saved
session-a.log against the exit log, the endpoint, both stream and controller
samples, DMA and RUN masks, five cache checks, single alias retirement,
inherited backing preservation and CPU release. Require zero writes,
resets and wake. Even quiet samples cannot grant DMA retirement.

The missing-USB VM halted without resetting. All 544 regression tests
and 15 archived native replays passed. Preflight found 65 files in
22 sessions. Complete the physical USB offline integrity checks before
the next native boot.

Offline exFAT and both allocation checks passed on 6ADA-85BB with 168
files, 296 clusters, zero leaks, mismatches or errors and no inspection
writes. The installed HDA image and recovery matched the archives. The
65 baseline files in 22 sessions were unchanged after remount. Ubuntu
was verified as default with no pending one-shot.

### Display-HDA retry — 2026-12-15

Ubuntu boot `b9c496e7-c0e3-4499-8fce-9b53356518c2` started before the
operator could select SrvrOS. No trial ran. All 65 files and 22 sessions
were unchanged. Both installed images verified against the archives.
The no-match report and original record were archived under the Ubuntu
boot ID. The retry retains the same release and USB baseline, with no
pending GRUB or EFI selection.

### Display-HDA return — 840d22075d8b5518

Retry session `000662a66c056a85-00` passed. Both archived replays matched
the live collection and verified the prerequisite checkpoint and exit.
All 65 previous files were unchanged. Recovery verified and Ubuntu returned
first in EFI without a pending selection. The unprivileged collector could
not reread the generated GRUB menu.

The two samples matched across 58 reads. GCAP 0x3001 reported three output
streams. RUN, command/response and position-buffer DMA enables were clear.
Command 6 in D0 still enabled bus mastering. The 483 µs core observation
and 19,931 µs bracket passed with five cache checks, 64 guards, one retired
alias and CPU exclusion released. No controller writes, wake or resets.
All inherited backing entries, fences and window values matched both blitter
sessions. This establishes quiet observations only.

Next scope is the separate cooperative EFI display-HDA command16 trial.
Assume firmware yields this requester for the bounded test. Require live
idle samples before inhibiting bus mastering, while inhibited and after
restoration. No GPU wake, audio playback, DMA completion or memory grant.

### Display-HDA owner candidate — c5955ef8f6f30f65

The stage matches `build/intel-hda-owner/srvros.elf` from local changes
to 4af521f9f. The [cooperative EFI policy](../intel-display-hda-ownership.md)
assumes firmware yields the display-audio controller throughout the trial.
The isolated build includes the 16-bit PCI command operation and excludes
GPU wake and blitter access. The host model verified 174 reads, three
retired mappings and command 6 → 2 → 6. Active streams, the sibling
subsystem, missing handoff, D3, wrong BAR or missing cache proof each
prevented both stores. Q35 made zero attempts, saved diagnostics, unmounted
cleanly and reset. Without the workspace the image halted without reset.

Keep Ubuntu as default and b01bbc5db9b59bd4 as recovery. Select current
once manually with 6ADA-85BB attached. Photograph any stall and restart
manually into Ubuntu. Collect with
`tools/trial collect build/trials/air71-owner --save`. Verify the checkpoint,
all three idle phases on 011a:106b, inhibit and restore readbacks, cache
checks, mapping retirement, CPU release and unchanged backing. No firmware
exclusion proof, DMA retirement, scanout grant or tear-free display claim.

### Display-HDA owner return — c5955ef8f6f30f65

One new session, `000662a695448c37-00`, passed the saved prerequisite
checkpoint and exit verification. Both archived replays matched. All 68
prior files were unchanged. Ubuntu returned first in EFI with no pending
selection. Installed recovery verified. The collector lacked permission
to reread grub.cfg.

The three 58-read phases showed command 6 → 2 → 6 and zero RUN and DMA
masks. All three aliases retired. The controller completed the two
command writes with 202 guards and 20 cache checks in a 50,421 µs core
interval and 69,899 µs overall. CPU exclusion released with nothing
retained. No wake, reset, MMIO or status writes. The cooperative firmware
assumption remains. This proves a bounded inhibit and restore only.
All backing PTEs, 32 fence records and window values matched the census.

### Display-HDA lease candidate — 6e81ef6f37e8a013

The staged ELF matches `build/intel-hda-lease/srvros.elf`. This
[lease diagnostic](../intel-display-hda-lease.md) tests a dependent
operation while display-HDA bus mastering is inhibited. It assumes the
same cooperative EFI handoff. The host model observed 6 → 2 → 2 → 6
across 232 reads and two stores, with one blocked early close, one
dependent check and no remaining pins. No GPU wake or blitter routines.
Q35 refused the unsupported controller without attempting a store and
saved, unmounted and reset. With the workspace absent it halted.

Keep Ubuntu first and retain b01bbc5db9b59bd4 as recovery. Select current
once manually with 6ADA-85BB attached. Photograph a stall and restart
manually into Ubuntu. Collect with
`tools/trial collect build/trials/air71-lease --save`. Verify the saved
checkpoint, all four idle phases and alias retirements, blocked close,
dependent lifetime, restored command, unchanged backing and CPU release.
This trial cannot establish outstanding DMA completion or grant scanout.

### Display-HDA lease return — 6e81ef6f37e8a013

One session, `000662a6ce4f4055-00`, passed the prerequisite and exit
checks. Both archived replays matched the live collection. All 71 prior
files were unchanged. Recovery verified, EFI booted Ubuntu and no pending
selection remained. The collector could not reread grub.cfg.

The four phases observed 6 → 2 → 2 → 6 over 232 reads. All RUN and DMA
masks were clear and all four aliases retired. One early close was blocked,
one dependent check completed, and no pins remained. The 80,645 µs core
and 100,212 µs total included 270 guards, 28 cache checks, two command
stores and clean CPU release. No wake, reset, status or MMIO writes.
Backing PTEs, 32 fences and window values matched the owner trial. Both
cache snapshots independently decoded the three display pages at
0xc0070000 through 0xc0072fff as UC. No DMA retirement or scanout grant.

### Pinned display-reader candidate — 75157d795aa42727

The staged ELF matches `build/intel-readers/srvros.elf`. The separate
[reader audit](../intel-pinned-reader-audit.md) checks PCIe non-posted
status and programmed/live addresses on all three pipes while display-HDA
bus mastering is inhibited under the cooperative EFI policy. The host
model passed 90 reads, six alias retirements and 12 cache checks. Pending
requests and unstable plane values each retained inhibition after one
store. Q35 refused before a store, saved, unmounted and reset. Without
the workspace it halted.

Retain Ubuntu as default and b01bbc5db9b59bd4 as recovery. Choose current
once manually with 6ADA-85BB attached. Photograph a stall and restart
manually into Ubuntu. Collect with
`tools/trial collect build/trials/air71-readers --save`. Check both TXP
samples, all six plane records, inherited controls, enabled and mismatch
masks, the saved checkpoint, four HDA phases, blocked close, clean restore,
CPU release and preserved backing. Even clear TXP cannot establish posted
write completion, reader retirement or tear-free scanout.

### Pinned display-reader return — 75157d795aa42727

Session `000662a70665d1f2-00` passed checkpoint and exit verification.
Both archived replays matched and all 74 previous files were unchanged.
Ubuntu returned first in EFI without a pending selection. Recovery
verified. The unprivileged collector could not reread grub.cfg.

Both samples reported DEVC/DEVS 0x0800 with TXP clear. The two 39-word
plane passes matched, primary mask 1, cursor, sprite and mismatch masks
zero, as on Air7,2. All 90 reads took 11,773 µs, with 12 cache checks
and six retired aliases. The lease observed 6 → 2 → 2 → 6 across 232
reads, blocked one close and finished with no pins, 311 guards and 28
cache checks. Core 81,926 µs, overall 101,419 µs. All backing PTEs, 32
fences and window values matched the lease trial. No posted-write drain,
prefetch retirement, display writes or memory grant.

### Engine and translation observation candidate — 4f7a8d6ffe89b786

The stage matches `build/intel-completion/srvros.elf`. This
[completion prerequisite audit](../intel-completion-prerequisites.md)
uses the existing cooperative GT wake protocol with three masked stores.
The image excludes the blitter, reset and HDA command paths. Four cache
snapshots from the lease and reader sessions independently decoded UC on
the five engine pages and MMIO+0x4000. The Air7,1 model verified 92 reads
and nine retired aliases. Missing CPU handoff or wrong NVS prevented wake
stores. Q35 refused before wake, saved diagnostics, unmounted and reset.
Missing workspace halted without reset.

Keep Ubuntu first and b01bbc5db9b59bd4 as recovery. Select current once
manually with 6ADA-85BB attached. Photograph a stall and restart manually
into Ubuntu. Collect with
`tools/trial collect build/trials/air71-completion --save`. Check the
saved prerequisite checkpoint, wake v4, both five-engine passes and context
rows, queue, flip-wait, TLB and parser masks, deadlines, unchanged backing
and clean release. Compare with Air7,2 release 6c2fffbf241a110a. Require
all eight obligations open and zero reset, engine or translation writes.

### Engine and translation return — 4f7a8d6ffe89b786

One session, `000662ade7988fa9-00`, verified the preflight and exit.
Both archived replays matched. All 77 prior files were unchanged. The
collector verified recovery but lacked access to reread grub.cfg.
Ubuntu booted first in EFI and no pending selection remained.

Both passes matched. All five ring head/tail pairs were zero, execlists
1/0 and saved flip waits and translation requests clear. Parser-idle
mask 3 and context words 512/24704/10240/512/0/0 matched Air7,2 release
6c2fffbf241a110a. In contrast, BCS was enabled here (mask 16), start
0x03eef000 and control 0xf001, matching our earlier engine session.
The 92 reads took 57,869 µs inside a 210,610 µs wake lifetime. All
nine aliases retired, CPU exclusion released and the 93 guards and
nine cache checks passed. Backing entries, 32 fences and window values
matched the reader session. Three wake writes, zero engine, reset or
translation writes. All eight completion obligations remain open.

An enabled BCS is ineligible for the isolated reset-readiness handshake.
Earlier native sessions showed both enabled and zeroed branches. A new
boot must requalify its own state without clearing an enabled ring.

### Blitter reset readiness candidate — c0b8f868073714a4

The staged ELF matches `build/intel-reset-ready/srvros.elf`. This
[request and cancellation trial](../intel-reset-readiness.md) uses the
same cooperative GT wake policy and repeats the 92 reads. It only
requests readiness after a fresh eligible disabled-ring observation.
No engine reset, ring disable, memory transfer or flush. Host checks
with the staged command verified both entry states. Enabled BCS at
0x03eef000 with control 0xf001 produced reason 1 with no readiness
borrow, reads or writes, nine retired mappings and released exclusion.
Zeroed entry completed the two masked stores and verified cancellation.
Q35 refused before wake and saved, unmounted and reset. Missing workspace
halted without reboot.

Keep Ubuntu first and b01bbc5db9b59bd4 as recovery. Select current once
manually with 6ADA-85BB attached. Photograph a stall and restart manually
into Ubuntu. Collect with `tools/trial collect build/trials/air71-ready --save`.
Verify preflight against the exit snapshot, version 5 wake, both engine
passes, BCS entry values, timing, controls and CPU release. For enabled
entry expect an incomplete trial even on clean close. Confirm zero
readiness access and distinguish it from a retained state. Never classify
that refusal as a completed handshake. Successful control low halves
must be 0, 3, 0, 0 with two stores and the borrow returned.

### Reset readiness return — c0b8f868073714a4

Session `000662ae16073592-00` returned a handled refusal, collector
status 1. Both archived replays matched, the saved native prerequisite
checkpoint and exit verified, and all 80 prior files were unchanged.
The three attention lines are the rejected readiness, incomplete wake
summary and completed=NO. Recovery verified. Ubuntu was first in EFI,
with no pending selection. The collector could not reread grub.cfg.

Both 46-read passes matched the previous audit exactly, including enabled
BCS at 0x03eef000 with control 0xf001. No queue, flip-wait or TLB pending
bits. Reason 1 prevented the readiness borrow and all readiness reads and
stores. The three GT wake writes closed cleanly, all nine mappings retired
and CPU exclusion released. Nothing retained. Wake interval 223,577 µs,
census 57,641 µs. All backing PTEs, fences and window vectors matched.
No hardware readiness acknowledgment or cancellation was demonstrated.

### Cold-start comparison — same image

Test once from full power-off to check whether firmware supplies the
previously observed zeroed ring. This is a hypothesis. Keep the identical
admission checks, release and recovery. Run the offline checks and record
the 83-file, 28-session baseline using build/review/air71-ready/cold.py.
Select current once manually. Collect with
`tools/trial collect build/trials/air71-ready-cold --save` after return.
Preserve the original refusal separately. If enabled again, investigate
state-aware entry before any further native trial.

### Cold-start readiness return — c0b8f868073714a4

Session `000662ae2ad49296-00` passed. The saved checkpoint and exit
verified, both archived replays matched and all 83 prior files were
unchanged. Zero attention lines. Recovery verified. Ubuntu was first
in EFI with no pending selection. The collector could not reread grub.cfg.
The original refusal and its prior offline media check remain separate.

In both engine passes only BCS start and control changed from the earlier
boot, from 0x03eef000 and 0xf001 to zero. All contexts, backing entries,
32 fences and window vectors matched. This single comparison does not
guarantee the next startup state. The 92 reads took 57,658 µs. The
readiness handshake matched Air7,2 with 0 → 3 → 0 → 0, 20 reads, two
polls and two masked writes in 73,224 µs. Early close was blocked and
the borrow returned. The outer wake interval took 310,776 µs with 151
guards, nine retired aliases and clean CPU release. No engine reset,
flush, translation change or transfer of graphics memory.

### Guarded idle blitter shutdown candidate — 1793446a092cda3d

The staged image matches `build/intel-shutdown/srvros.elf`. The
[guarded shutdown protocol](../intel-shutdown.md) assumes cooperative
EFI yields the wake requester and blitter submissions. It repeats both
five-engine passes after the blitter check, with one GPU borrow spanning
the display and audio configuration observations. The exact staged
command passed host tests with a single 0xf001 → 0xf000 control write
on idle enabled entry and no blitter write on zeroed entry. Both branches
retired 11 aliases. Wrong start, busy and non-idle fixtures refused the
write. No reset or page-table writer. Q35 refused before wake, verified
the saved logs and reset. Missing workspace halted without reboot.

Retain Ubuntu default and b01bbc5db9b59bd4 recovery. Use a normal Ubuntu
restart to sample warm entry. Keep 6ADA-85BB attached and select current
once manually. Photograph any stall and restart manually into Ubuntu.
Collect with `tools/trial collect build/trials/air71-shutdown --save`.
Check the checkpoint, v8 wake, both 60-read engine censuses, four BCS
rows, 54 display reads, audio identity and fields, blocked close,
borrow return, clocks, alias retirement, backing and CPU release.
A disabled observation cannot validate the enabled writer. Neither
branch proves outstanding memory completion or permits page flips.

### Guarded shutdown return — 1793446a092cda3d

The operator manually selected both sessions. The live collector flagged
two matches. Each independent archived replay verified the preflight and
exit with zero attention lines. All 86 prior files were unchanged.
Recovery verified and Ubuntu was first in EFI without a pending selection.
The collector could not reread grub.cfg. Ubuntu remains the default.

| Session | Control samples | Shutdown duration | Outer duration |
| --- | --- | ---: | ---: |
| 000662ae868fe6c9-00 | f001, f001, f000, f000 | 122,018 µs | 305,663 µs |
| 000662ae87935cb7-00 | f001, f001, f000, f000 | 122,216 µs | 306,158 µs |

Both verified the idle enabled path, one disable write and no reset.
All five engines matched across the two 60-read censuses except the BCS
enable bit. The 32 blitter reads, 54 plane reads and audio configuration
checks passed. Both blocked early close, returned the borrow, retired 11
aliases, released CPU exclusion and preserved backing PTEs, 32 fences and
window vectors. All four cache samples decoded MMIO+0x9000 UC. Ring start
and length stayed programmed. This state is ineligible for zero-geometry
reset. Neither session grants memory reuse or scanout ownership.

### Disabled-entry blitter reset candidate — fae2aba0800de432

The staged ELF matches `build/intel-bcs-shutdown/srvros.elf`. This
[blitter-only reset protocol](../intel-bcs-reset.md) requires cooperative
EFI handoff and a fresh verified disabled zero-geometry ring before
requesting readiness. It can issue two domain-8 reset pulses, wait for
self-clear, settle and cancel readiness. It contains no enabled-ring
disable writer. A failed live check can retain the GPU until platform
reset. It does not grant DMA retirement or scanout ownership.

Initial host qualification stopped before wake because Air7,1 disallowed
batched GGTT reads. The exact reset recipe now allows the existing
IRQ-excluded, alias-checked raw reads in groups of up to 64 entries.
Changing the last of 1,056 PTEs stopped the fixture before wake. Enabled
entry refused reset. Zeroed entry verified both acknowledgments, 216
engine observations, plane/audio preservation and release. Thirteen
altered in-memory copies failed checks of compiled addresses, masks,
permissions or page table constants. The reset provider was absent from
the ordinary ELF and ten earlier diagnostics. Q35 refused before stores,
saved, unmounted and reset. Missing workspace halted without reset.

Keep Ubuntu default and b01bbc5db9b59bd4 recovery. From full power-off,
leave 6ADA-85BB attached and select current once. Photograph any stall
before restarting into Ubuntu. Collect with
`tools/trial collect build/trials/air71-bcs --save`. Check the preflight,
v12 wake, 13 retired aliases, disabled-only observation, two reset
acknowledgments, epoch advance, timing, cancellation, both borrow
returns, pre/post engine, plane and audio words and unchanged backing.
Only a fresh clean result qualifies this branch.

### Disabled-entry reset refusal — fae2aba0800de432

The preparing Ubuntu boot reached poweroff.target at 11:46:54 EST on
December 15. A separate Ubuntu boot (bdb3fb41) started at 11:47:29
before the SrvrOS RTC sample at 11:48:05 and session
`000662aeec303917-00`. Ubuntu returned at 11:48:21. This sequence
does not test direct entry from power-on or establish why BCS was enabled.

Both engine samples and contexts matched the warm readiness refusal.
BCS alone was enabled (start 0x03eef000, control 0xf001). Backing,
fences and window vectors matched. After 92 engine reads and one plane
sample, reason 1 stopped entry before any readiness or reset attempts.
No acknowledgment or post-reset preservation evidence exists. The three
wake stores completed, all 13 aliases retired and the outer lifetime
was 151230 us. No PTE writes, retained lease or managed pages.

The saved checkpoint and exit verified. Both archived replays matched
and the 92 prior files were unchanged. Preserve this refusal separately.
Record the 95-file, 32-session baseline with build/review/air71-bcs/cold.py
after offline media verification. Keep the same installed image and
recovery. Select current once directly from power-on. After return use
`tools/trial collect build/trials/air71-bcs-cold --save` and check the
boot chronology with build/review/air71-bcs/check-start.py against the
archived trial directory. If direct entry also refuses, investigate
state-aware entry before further reset trials.

### Direct cold-start refusal — fae2aba0800de432

Ubuntu reached poweroff at 11:58:27 EST on December 15. SrvrOS recorded
11:59:10 and Ubuntu returned at 11:59:29 without an intervening journaled
Ubuntu boot. Session `000662af13d35d6e-00` reproduced the enabled BCS
state from the prior refusal. Both full engine and context samples,
GGTT entries, fences and window vectors matched. Powering off does not
reliably produce the disabled state seen in the readiness test.

The v12 checkpoint and exit verified, both replays matched and the 95
prior files were unchanged. The lease closed and released in 151279 us
including the outer checks. All 13 aliases retired. One plane sample,
92 engine reads, three wake stores, reason 1 and zero readiness attempts,
reset attempts, acknowledgments or PTE writes. The five exit warnings
describe the incomplete trial. Reset and preservation remain unproven.

Do not retry for a favorable entry state. Collect read-only reset-control
evidence under the existing wake owner in either state. Preserve the
disabled-entry gate for the reset image. A future enabled path needs its
own validated transition, fresh census and ownership checks.

### All-engine reset-control observation — 7b5f56d258888e8a

The isolated [v13 preflight](../intel-takeover-preflight.md) requests
wake, samples the five engines and contexts, then reads five RESET_CTRL
registers and GDRST twice. Only the wake requester is writable. The
staged ELF matched the isolated build and contained no BCS reset,
readiness or engine preparation provider. The ordinary ELF had no
takeover observer. The host adapter accepted both zero geometry and
the observed enabled BCS, with quiescence false for enabled entry.
Q35 refused before any wake stores or control reads, saved, unmounted
and reset. Missing workspace halted without reset.

Keep Ubuntu default, b01bbc5db9b59bd4 recovery and 6ADA-85BB attached.
Select current manually once. No power-cycle condition. Photograph
a stall before returning to Ubuntu. After the automatic return use
`tools/trial collect build/trials/air71-takeover --save`. Check the
saved checkpoint, 92+12 reads, two stable control samples, entry
geometry, quiescence, borrow return, three wake stores, ten retired
aliases, timing, unchanged backing, zero reset/PTE writes and no
retained owner. This observation cannot qualify the reset or a
tear-free desktop.

### Optional Ubuntu trial service for this laptop

The local Air7,1 socket replaces the privileged USB checks and EFI install
for Intel laptop probes. The reviewed setup command is
`sudo /bin/bash tools/air71-service/setup.sh install` from the checkout.
It installs a root-owned snapshot under /usr/local/lib/srvros-air71 and
enables srvros-air71.socket. Only run it from trusted sources with a
trusted build/tests/exfat-driver. Future edits do not change the service.
Remove and reinstall to refresh the trusted code.

The socket checks peer UID 1000 (paul). Any process running as that user
can submit a bootable kernel and initramfs. The manifest detects changed
bytes but does not authenticate the author. Treat this as permission to
supply code with full machine access on the next manual SrvrOS boot.
The original service could only install and verify. The optional upgrade
below adds one-time selection. Neither version accepts a reboot command,
arbitrary program, repair operation or device argument. There is no sudoers or polkit change. The service starts on
request only. It does not watch the build directory.

Run `python3 tools/air71_client.py status` to verify installed releases,
GRUB, Ubuntu default and firmware selection. Use `check` with the USB
attached and file windows closed for offline media verification. The
desktop client unmounts and remounts through UDisks. The system service
checks the exact USB serial, partition and volume and runs fsck.exfat -n
and both allocation inspections in a transient unprivileged unit.
If UDisks refuses an operation, resolve the mount issue before proceeding.

Keep the exact-stage VM checks, local source and manifest seals, workspace
baseline and external backups in the unprivileged review script. For
7b5f56d258888e8a use build/review/air71-takeover/service-install.py
after the socket is ready. Future review scripts import air71_client
from tools and call `run('install', old=old, release=release, seal=seal)`.
The same call with `'verify'` checks the upload and USB without installing.
The service only handles existing managed pairs with b01bbc5db9b59bd4
as previous. It accepts six bounded files, verifies the release and
fixed loader, checks the old pair and validates the new GRUB menu
inside the installer rollback block. The client must still confirm the
installed bytes and remounted workspace, archive the pair and save the
trial record before manual selection. If a request loses its response,
check status and state.json before retrying.

To revoke access and remove the units and trusted snapshot, run
`sudo /bin/bash /usr/local/lib/srvros-air71/setup.sh remove`.
This leaves EFI releases and evidence in place. For failures inspect
`journalctl -b -u 'srvros-air71@*.service'`.

### Service installation verified — 7b5f56d258888e8a

The first live socket install on December 15 verified the prior pair,
unmounted 6ADA-85BB, passed fsck and both allocation checks with zero
inspection writes, then installed the staged image and remounted the
workspace. All 98 workspace files matched, with 33 prior sessions.
A separate service status request verified the new current entry,
b01bbc5db9b59bd4 recovery and Ubuntu default with no pending selection.
Trial record and baseline matched the external archive. Native GPU
observation remains pending.

### Native control observation accepted — 7b5f56d258888e8a

Session `000662af7851bbc0-00` verified on December 15. All 98 prior
workspace files were unchanged. Zero attention lines. Checkpoint, exit
and both archived replays verified. Both samples found all rings with
zero geometry and all six reset-control words clear. The 12 additional
reads took 20924 us. All 104 engine observations, borrow return, three
wake stores, ten alias retirements and release completed in 171240 us
including outer checks. Backing, fences and window vectors matched the
enabled cold refusal. Zero reset or PTE writes. Observed quiescence does
not qualify any reset, memory transfer or tear-free scanout.

### Guarded automatic selection — local service upgrade

The service installed before this return did not arm a boot. The original
four-session incident remains unexplained. Keep Ubuntu as entry 0 and
do not use grub-reboot here. To extend the trusted service with the
one-time API run `sudo /bin/bash tools/air71-service/setup.sh upgrade`.
This gives UID 1000 the ability to request boot of its installed trial
on the next restart, effectively trusting that account with boot code.
The upgrade itself makes no GRUB selection and never reboots.

Use the existing Ubuntu 41_custom hook only if /boot/grub/custom.cfg
and srvros-air71.env are free. The service verifies the current release,
manifest seal, menu, recovery and normal boot environment. Its custom.cfg
reads a separate 1024-byte environment block. Only after saving used
and loading the matching value back may GRUB select the exact current
release title. Do not change next_entry, GRUB_DEFAULT or firmware order.
A failed write leaves the request pending. After any unexpected Ubuntu
return check status, preserve evidence and cancel before restarting.

The scratch rehearsal in tools/air71-service/rehearse.py uses local
Ubuntu shim, GRUB and a captured header with stand-in menu actions.
Both 4096 and 512 byte NVMe logical sectors executed current then Ubuntu.
A forced write failure and a cancellation both executed Ubuntu. Native
consumption and return still need an attended check.

After upgrading, verify status and run build/review/air71-once/prepare.py
with --arm for a single repeat of the installed read-only control probe.
The script repeats offline inspection and records the new 101-file,
34-session baseline and release outside build before reboot. Let the
first menu expire. Confirm Ubuntu is selected on the return menu. If the
trial is still selected, choose Ubuntu manually. After return inspect
`python3 tools/air71_client.py status` and collect with
`tools/trial collect build/trials/air71-once --save`. Confirm exactly
one new session and used state. Clear the hook and ticket with
`python3 tools/air71_client.py cancel` before another install. The
service refuses replacement while the request is armed or used.

### Automatic return failed — 7b5f56d258888e8a

On December 15 Paul observed two consecutive automatic SrvrOS starts,
then selected Ubuntu manually. The aggregate collector found an ambiguous
pair with all 101 prior files unchanged. Both sessions replayed separately
with verified exits and complete control observations. Session
`000662afb9c3f035-00` saw zero enabled engines. Twenty seconds later
`000662afbaf4dc30-00` saw BCS enabled. Both sets of six reset-control
words were clear in both sessions and both wake owners released.

The service reported used in Ubuntu. That does not establish which boot
consumed the request or why the machine selected SrvrOS twice. The hook
and environment block were removed. Status confirmed none, Ubuntu first
and next_entry empty. Do not arm the original private ticket again.

### USB check on automatic return — pending physical validation

Upgrade the root-owned service with the same setup.sh upgrade command
above. The new arm-usb request carries the sorted session directories
from the verified workspace. GRUB still consumes the private request
before selecting a trial. It also requires the exFAT workspace 6ADA-85BB,
its marker, the same session count and every recorded session directory.
The boot log directory that SrvrOS creates during capture changes this
set. Even a stale armed request must now select Ubuntu after a new
session appears. No guest access to Ubuntu's GRUB files is needed.
This cannot detect a crash before session creation if the GRUB write
also fails to persist. The cause of the initial loop remains open.

The VM executed the current entry once and Ubuntu next on both NVMe
sector sizes. With a fresh armed ticket it executed Ubuntu for a new
session, a replacement session with unchanged count, and missing media.
The first read-only NVMe run stalled in firmware before GRUB. Repeating
the write failure in isolation executed Ubuntu. Cancellation also
executed Ubuntu. No native selection is authorized by these observations.

After upgrade confirm status reports USB return guard supported, then
use build/review/air71-return/prepare.py --arm for one attended repeat
of the same image. Baseline is 107 files and 36 sessions. Leave the USB
attached. Watch both menus and choose Ubuntu immediately if SrvrOS is
highlighted on return. If no session appears, inspect the menu message
and USB visibility. Check status, collect build/trials/air71-usb-return
with --save and clear the request before another install.

### USB-guarded automatic return confirmed — 7b5f56d258888e8a

On December 15 Paul confirmed both menus selected automatically, first
SrvrOS and then Ubuntu. Exactly one new session `000662affada9cd2-00`
matched. The service reported used, then none after cleanup. Both
selection files were removed, next_entry was empty and Ubuntu remained
first. The service verified the live menu and recovery. This confirms
one round trip without identifying the cause of the older loops.

All 107 prior files were unchanged. Checkpoint and exit verified with no
attention lines. Both archive replays matched. Both samples were quiet
with no enabled engines. The 104 reads, three wake stores and ten alias
retirements completed in 171226 us. PTEs, fences and window vectors
matched the prior quiet capture. No GPU ownership was granted.

Next isolate the existing five-engine readiness and cancellation trial
on Air7,1. Retain the fresh disabled-only gate. Check both startup states,
post-census, GAM observations, plane and audio preservation before any
physical run. No reset pulse, translation changes or desktop changes.

### Five-engine request and cancel candidate — 0179361dbacea98c

The dedicated [v14 diagnostic](../intel-engine-prepare.md) retains the
full wake and takeover prerequisites. It requests readiness on all five
engines, observes the held state twice and cancels in reverse order. Its
control writes do not pulse GDRST. The normal kernel has no preparation
provider. This release binds the commit ID as well as the payload
hashes. The checkout has local changes, so keep the local patch and
sealed payload alongside the run record.

The Air7,1 host adapter verified ten writes and ten acknowledgments with
ready and cancelled masks 31, eight GAM samples, preservation and release.
Simulated enabled BCS refused before any preparation writes. A changed
last PTE, invalid firmware region and absent handoff prevented wake.
Q35 refused before preparation, saved, unmounted and reset. Missing
workspace halted without a reboot. The service accepted the sealed
manifest locally and refused altered source, binding and profile.

Use the source-aware service update for this profile. Keep Ubuntu first,
b01bbc5db9b59bd4 recovery and workspace 6ADA-85BB. The local review
directory build/review/air71-prepare has install.py and arm.py. Keep
USB attached, watch both GRUB menus and manually choose Ubuntu if the
trial is highlighted again. Photograph any halt. Check the service state
on return, collect with `tools/trial collect build/trials/air71-prepare --save`,
then clear the request. Check both engine censuses, ready/cancel masks,
GAM brackets, timing, plane and audio equality, 13 alias retirements and
clean lease return. A refusal, incomplete cancellation or retention is
not a pass. No hardware reset, GPU memory transfer or tear-free scanout
is qualified by this trial.

### Five-engine readiness and cancellation accepted — 0179361dbacea98c

Session `000662b03295a7d1-00` matched once on December 15. All 110
prior files were unchanged. The checkpoint, exit and both replays
verified, with zero attention lines. GRUB request used, cleared to none.
The service verified Ubuntu default and recovery. Ubuntu sees the
13fe:6700 workspace on 6ADA-85BB, keyboard, Bluetooth and internal hub.
The returned SrvrOS log still lists the Netgear A6150 (0846:9055).
Paul has since reported it removed for now, confirmed by Ubuntu lsusb.
GPU trials do not require it. Keep the USB workspace attached.

The disabled-entry census passed. Both masks were 31, all ten stores
were acknowledged, and all eight GAM samples were 0xff. The held scope
took 83417 us of 100000. Plane, audio and engine state were preserved.
All 230 engine reads and 13 alias retirements completed in 256886 us
outer time. No uncertainty, reset pulses, PTE changes or ownership grant.
The prior backing, fences and window vectors matched.

Next observe PCI requester status without altering the PCI command or
issuing reset. Keep the Air7,2 prefix check separate. On Air7,1 check
106b:011a and the observed 0x90 capability pointer before examining the
capability chain. Stop at any unexpected word. No reset is qualified.

### PCI requester observation candidate — 715d5929e3df60a8

The [read-only PCI check](../intel-pci-requester.md) samples the capability
chain twice during the same wake lease after the completion and takeover
observations. It can observe either BCS entry state. It performs no PCI,
engine control, reset or page-table writes. Each next capability read
requires an exact prefix match. The Air7,1 adapter stopped at word four
when supplied with the sibling subsystem. Both enabled and disabled
fixtures observed all 122 words. A log reader variable collision initially
rejected older wake image versions. Separate variables fixed the issue.
The dedicated image matched the staged ELF. Q35 refused before target
writes, saved, unmounted and reset. Missing workspace halted without reboot.

Keep 6ADA-85BB attached. The external Wi-Fi adapter is not needed.
Watch both GRUB menus. Select Ubuntu if the trial is highlighted a second
time. Photograph a halt. Read the service selection status, then collect
with `tools/trial collect build/trials/air71-requester --save` and clear
the request. Check the exact PCI prefix, both nine-word samples and
derived bus-master and pending masks, the ten retired aliases, the wake
checkpoint, release and unchanged backing. Preserve a partial capture
if any capability differs. No DMA drain or display ownership follows.

### PCI requester observation accepted — 715d5929e3df60a8

Exactly one session `000662b06cfe1e57-00` matched. All 113 prior files
were unchanged. Both archive replays, checkpoint and exit verified with
no attention lines. The service verified recovery and Ubuntu default,
reported the request used and cleared it to none. Ubuntu still sees the
USB workspace without the external Wi-Fi adapter.

The two nine-word samples matched, with subsystem 106b:011a, command
and status 0x00900007, capability chain 0x90 → 0xd0 → 0xa4 and AF status
zero. Bus mastering was enabled in both samples. Neither sampled a
pending transaction. The PCI observation took 24428 us, with 122 total
reads and ten aliases retired in a 201018 us outer lifetime. Backing,
fences and window vectors matched. No DMA drain or ownership follows.

Next combine the existing preparation and read-only requester sampling.
Keep the shared 100 ms budget, exact Air7,1 subsystem, disabled-only
entry, full preservation and the existing uncertainty halt. No new
writer is needed.

### Combined requester trial — 7a4ec588c98d8678

The isolated v16 image takes two nine-word PCI samples while all five
disabled engines have acknowledged preparation. It shares the 100 ms
limit across preparation, observation, cancellation and preservation.
Require the 106b:011a layout, both provider boundaries, ten acknowledged
writes, ready and cancelled masks of 31, intact display and audio,
a full post-census, all 13 aliases retired and a clean wake release.
Expect zero PCI configuration, reset and page-table writes. Record
bus mastering and pending status separately. This trial grants no
DMA drain, ownership or physical tear-free result.

Leave the workspace attached and let both GRUB menus expire. Select
Ubuntu manually if the second menu selects SrvrOS. Photograph a halt,
especially a timing or uncertain-state report. Preserve partial logs.

### Combined requester refused at engine entry — 7a4ec588c98d8678

The only new session was `000662b0bc721e37-00`. The checkpoint and
exit verified. Both archived replays reproduced the incomplete result
and all six attention lines. All 116 prior files were unchanged. The
service reported the one-time request used, then cleared to none.
Offline filesystem and allocation checks passed with zero writes.
The service verified Ubuntu default, current image and recovery.

Both 46-read snapshots reproduced the earlier enabled blitter and
contexts from the cold reset refusal. Start was 0x03eef000 and control
0xf001. Both sets of six reset-control words were zero. Enabled mask
16 and zero-geometry mask 15 prevented admission. No preparation
writes, held PCI samples, reset or PTE writes occurred. The shared
100 ms interval never started. The outer wake scope closed in 155409 us
with 104 engine reads, all 13 mappings retired and nothing retained.
Backing PTEs, fences and window vectors matched the cold refusal.

Keep this refusal separate from the successful standalone PCI capture.
An idle but enabled ring needs its own transition and a fresh census.
Use the [state-aware ring entry trial](../intel-ring-entry.md) with
both entry paths and no reset. The prior standalone shutdown exercised
one disable in each of two sessions. Those sessions grant no authority
to this boot.

### State-aware ring entry candidate — dad6aea282c04c6b

The v25 image runs before user services. It pauses display-audio bus
mastering under the existing cooperative EFI contract. If only the
blitter is enabled and idle with the recorded geometry, it may issue
one fenced 0xf000 control write. A fully zeroed ring takes the
observation path with no blitter writer. Any other entry is ineligible.
The test never clears the start address, resets an engine or writes a
page table. It does not provide a tear-free desktop.

Both host routes and the fault suite passed. The compiled writer targets
the blitter control DWORD at the expected alias offset 0x3c. The HDA
command uses a 16-bit access. The projected logs including a 1536-byte
reserve fit the 65536-byte limit. The staged kernel matched the build.
Q35 refused before GPU access, saved the diagnostics, unmounted and
restarted. Missing workspace halted without reboot.

After boot, collect with `tools/trial collect build/trials/air71-entry --save`.
Verify the early checkpoint, route, write count, epoch, both 92-word
engine and context censuses, 32 blitter reads, 54 plane reads, all
four audio phases, 14 retired GPU aliases, HDA restoration and clean
release. An already-disabled result leaves the writer unexercised in
this image. Retain any uncertainty report. Let both menus expire with
the USB workspace connected. Choose Ubuntu if SrvrOS repeats.

### Already-disabled ring entry accepted — dad6aea282c04c6b

Session `000662b112377f1f-00` was the only new session. The early
checkpoint, exit and both archived replays verified. All 119 prior
files were unchanged and there were no attention lines. The service
verified Ubuntu default and recovery, reported the request used, and
cleared it. The offline filesystem and allocation checks passed.

The live census selected kind 2. The blitter start and control were
both zero, unlike the v16 refusal. All 92 engine and context words
matched the fresh post-census. Four blitter samples, both plane
snapshots and all four HDA phases (Command 6, 2, 2, 6) verified.
There were 216 engine reads, no blitter or reset writes and no epoch
change. The entry took 87142 us including the 32100 us blitter check.
The outer interval took 222150 us. All 14 GPU mappings and the HDA
mapping retired. The backing PTEs, fences and window vectors matched
the prior session. This accepts the disabled observation only. The
enabled path, held requester and tear-free display remain unproven.

### Independent held PCI comparison after kind 2

Use the original archived v16 release `7a4ec588c98d8678` once after
the intervening state-aware observation. Keep its first refusal under
`air71-held` intact. Collect this separate run with
`tools/trial collect build/trials/air71-held-after-entry --save`.
Use a fresh census and the unchanged shared 100 ms limit. The previous
session cannot authorize any operation. If enabled entry recurs, keep
the refusal and investigate the state-aware path without looping.
Archive this run under the release's `after-entry` directory.

### Held PCI observation accepted — 7a4ec588c98d8678

The independent return in `air71-held-after-entry` matched only
`000662b12deef2c4-00`. All 122 prior files were unchanged, with no
attention lines. The checkpoint, exit and both archived replays
verified. Offline filesystem and allocation checks passed. The
service verified the current and recovery images, Ubuntu default and
the used one-time request, then confirmed no remaining selection.

Unlike the first refusal, all ring geometry was zero. Both engine and
context samples matched the preceding kind 2 observation. PTEs, fences
and window vectors were unchanged. All five engines acknowledged both
request and cancellation. Ten stores and acknowledgments, 248 reads,
54 plane words, both audio samples and all 13 alias retirements passed.
The preparation took 86571 of 100000 us, including a 3222 us action
with 194 us of PCI sampling. Outer wake took 260070 us.

The two nine-word PCI samples were identical, bus mastering enabled,
transaction pending clear and no function reset. There were no PCI
configuration, GPU reset or PTE writes. This observation alone cannot
prove DMA drain, GPU memory ownership or tear-free presentation.
The first refusal remains independently archived.

### Held blitter reset candidate — 0c615ae78d2a8d41

The isolated [v17 trial](../intel-engine-held-reset.md) runs before user
services. It requires fresh zero ring geometry, five ready engines and
both PCI samples within the original preparation. It permits two
blitter-only reset pulses, with a single epoch advance. The shared
100 ms deadline and uncertainty halt remain unchanged. No PCI command,
PTE, managed-memory or desktop change is part of this test.

The host fixture verified both acknowledgments, 274 reads without extra
polls and 13 mapping retirements. An active engine prevented preparation.
A changed final PTE, invalid NVS and missing handoff blocked wake writes.
Writer isolation across 18 local images, the fenced DWORD access and
readback, and the projected 57987-byte saved log including 1536 bytes
reserve passed. The staged ELF matched the build. The exact Q35 VM
deferred user init and refused before target access, saved, unmounted
and restarted. Missing workspace halted without reboot.

Collect with `tools/trial collect build/trials/air71-held-reset --save`.
Check both preinit markers, the admission report, two PCI samples, both
pulse times and acknowledgments, settling, all five control snapshots,
reverse cancellation, original borrow return, engine, plane and audio
preservation, alias retirement and wake release. Retain any refusal or
uncertainty separately. A successful trial cannot establish DMA drain
or tear-free presentation.

### Held reset returned twice — 0c615ae78d2a8d41

The initial live report was ambiguous. All 125 prior USB files were
unchanged. The Ubuntu journal shows a separate intervening Ubuntu boot
(`40ee1cc331734511a39ac79c54fb9887`). Paul confirmed manually selecting
SrvrOS for the second trial. This was not an automatic repeat. Preserve
each session under `air71-held-reset/sessions` and independently under
the release archive. Both pairs of replays matched byte for byte, with
verified checkpoints and exits. The service verified Ubuntu default and
recovery, the used request was cleared to none, and the offline check
found a clean workspace with zero writes.

* `000662b15e64508c-00` observed enabled BCS, mask 16. It refused
  before preparation, PCI capture or reset. The seven attention lines
  describe the incomplete trial. All 13 aliases retired in 143293 us.
* `000662b1693d7402-00` observed zero geometry and completed with no
  attention lines. The original engine and context vectors matched the
  accepted v16 observation. Both PCI samples agreed. Each blitter pulse
  took 16 us and was acknowledged, with one epoch advance and 52 us
  settling. The reset scope took 2984 us. Preparation including ten
  request/cancel acknowledgments, all five control snapshots, full
  post-census, plane and audio preservation took 86445 of 100000 us.
  All 276 reads, 13 alias retirements and clean release completed in
  246568 us outer time. No retained state or PTE writes.

Both sessions preserved the previous backing PTEs, fences and candidate
window vectors. Only the second accepts one bounded reset on this unit.
It grants no ownership of a GPU address range or display memory.

### Post-reset mapping observation candidate — c0bb82afb4add16e

The isolated [v18 trial](../intel-held-interval.md) repeats the
guarded blitter reset before user services start. After both reset
acknowledgments and settling, it takes two high/low/high samples of
GGTT entry 8704 from a read-only mapping. All six reads must match the
original entry in this boot. The original preparation deadline remains
100 ms. The test has no mapping writer and grants no memory ownership.

The staged kernel matched the build. The host model counted 280 reads
without extra polls and retired 14 GPU aliases. The exact VM refused
before target access, saved and unmounted, then restarted. Missing
workspace halted without reboot. The new baseline covers 131 files
and 44 sessions, including both prior reset returns.

After return, collect with `tools/trial collect build/trials/air71-interval --save`.
Check the preinit checkpoint, both reset pulses and epoch, the raw
mapping samples, five control snapshots, cancellation, plane/audio
preservation, full post-census, alias retirement and release. Preserve
partial results and investigate any uncertainty before further trials.
One automatic launch only. Leave the workspace attached. Choose Ubuntu
manually if the second menu selects SrvrOS.

### Post-reset mapping observation accepted — c0bb82afb4add16e

Exactly one new session, `000662b19863366e-00`, matched the trial.
Both archived replays matched the live result. The checkpoint and exit
verified with no attention lines. All 131 prior files were unchanged.
The service reported the request used, then confirmed no selection,
Ubuntu default and recovery. Offline filesystem and allocation checks
passed without writes.

Both reset pulses acknowledged in 17 and 16 us. Both high/low/high
samples of entry 8704 matched the original 0x8e201001. The six loads
took 67 us in total. Preparation, including ten acknowledgments and
full engine, plane and audio preservation, took 86357 of 100000 us.
All 282 engine reads, 14 alias retirements and clean wake release
completed in 247666 us outer time. Prior engine and context vectors,
backing PTEs, fences and window entries matched the successful v17 run.

Reset cleared only the blitter readiness request. The observed five
controls were 3/3/3/3/0 after reset and all zero after cancellation.
The entry is populated. No GPU address range, PTE writes, DMA drain
or physical tear-free scanout follow from this result.

### Post-reset blitter readiness candidate — 588679ba68d9580a

The isolated [v19 image](../intel-engine-rehold.md) repeats the guarded
reset and reasserts readiness for the blitter alone before sampling
entry 8704. Only after the mapping check returns may it cancel the
additional request. The original 100 ms preparation limit includes
this work. No PTE or PCI command writes are added.

The Air7,1 model counted 401 reads without extra polls. All 1056 PTEs
decoded identically from the compact and earlier logs. Changed mapping
and control samples were rejected. The staged kernel matched the build.
The exact VM deferred user services and refused before hardware access,
saved, unmounted and restarted. Missing workspace halted without reboot.
The baseline covers 134 files and 45 sessions.

Collect with `tools/trial collect build/trials/air71-rehold --save`.
Verify the preinit checkpoint, admission, reset acknowledgments, epoch
and settling. Require the extra request and cancellation, one returned
child, five ready controls through both mapping samples and exact
restoration of 3/3/3/3/0. Check outer cancellation, full preservation,
14 alias retirements, wake release and unchanged USB files. A partial
or uncertain result remains unaccepted. One automatic selection only.

### Post-reset blitter readiness accepted — 588679ba68d9580a

One new session `000662b1e07327ce-00` returned with a verified checkpoint
and exit. The original 134 files were unchanged. Both archive replays
matched, the offline allocation check was clean and the one-time request
was consumed. Ubuntu remained the default.

The blitter readiness request and cancellation were acknowledged without
polling. Controls moved from 3/3/3/3/0 to all ready and back. The extra
scope lasted 438 µs with 19 live checks (95 reads) and one child returned.
Both high-low-high samples of GGTT entry 8704 yielded `0x8e201001`.
The outer preparation took 86.806 ms of 100 ms with all ten writes
acknowledged and all requests cancelled. Wake took 248.109 ms, counted
403 engine reads and retired 14 aliases. The backing, fences, window,
engine and context samples agreed with the prior interval trial.
This establishes temporary readiness for observation only. Page-table
writes, managed GPU memory and physical tear-free presentation remain
unqualified.

### Joint display audio and GPU candidate — bf393da670978f26

The [joint image](../intel-hda-gpu.md) adds the display audio inhibit
and restore sequence to the guarded GPU test. It uses the Air7,1
subsystem ID for both devices. With the original CPU exclusion held,
require display HDA command samples 6/2/2/6 and a single mapped and
retired HDA root. Require all engine readiness checks during both
six-read observations of the same GGTT entry. Neither observation
writes a mapping. The original preparation (100 ms), GT (300 ms),
HDA (400 ms) and outer (500 ms) deadlines still apply.

The Air7,1 host fixture counted 587 engine reads including 275 live
control reads, 232 HDA reads and two HDA command writes. Changed
control or mapping samples, missing closing rows, a missing joint
summary and a wrong boot command failed collection. The enabled
blitter fixture refused before reset. The staged kernel matched the
build. On Q35 it deferred user services and refused without hardware
access, saved, unmounted and restarted.

Collect with `tools/trial collect build/trials/air71-joint --save`.
Check the preinit snapshot, v20 wake receipt, joint and closing records,
blitter reset, re-arm, exact restoration and full cancellation.
Verify the 14 GPU alias retirements, HDA restoration, release of the
exclusion and unchanged prior files. Reject any partial or uncertain
run. One automatic selection only.

The missing-workspace VM refused wake and halted without restarting.
All 680 regression tests passed. The baseline covers 137 files and 46
sessions. Recovery remains `b01bbc5db9b59bd4`.

### Joint display audio and GPU observation accepted — bf393da670978f26

Session `000662b23a556ee1-00` was the only new session. The checkpoint
and exit verified, both archive replays matched, and the original 137
files remained intact. The USB allocation check passed for 243 files
without writes. The one-time request was consumed and cleared. Ubuntu
remained the default with the desktop recovery verified.

Display audio command samples were 6/2/2/6. Its root mapped and retired
once in an HDA lifetime of 188.270 ms. Both opening and both closing
high-low-high reads gave `0x8e201001`. The 275 live control reads passed.
Blitter reset and re-arm each had two acknowledgments. All five engine
requests were cancelled and the preparation lifetime was 81.829 ms.
Wake took 232.194 ms with 589 engine reads, 14 aliases retired and no
retained owner. This accepts one bounded observation on this machine.

### GPU requester hold scope

The next isolated [requester hold](../intel-gpu-requester-hold.md)
requires the Air7,1 subsystem 106b:011a at every sample in the v21
diagnostic. The PCI command halfword at offset 4 may transition from
7 to 3 and back to 7 within the original claim. Check the pending
transaction bit under the existing deadline and require an unchanged
profile after restoration. No page-table changes or scanout transfer.
An enabled inherited blitter must still refuse before preparation.

### GPU requester hold candidate — 0bee0d0aa74cc925

The Air7,1 host model observed 651 engine reads with 310 live control
reads. The 27 GPU profile reads and two immediate command checks
bracketed two halfword stores. Final command 7 and the original mapping
returned. The adapter suite passed 278 fault cases. The staged image
matched the compiled kernel. Q35 deferred startup and refused before
stores, then saved, unmounted and reset. Removing the VM workspace
halted the guest without reboot.

Collect with `tools/trial collect build/trials/air71-gpu-hold --save`.
Require v21 and the original checkpoint, all three nine-word PCI
samples, two admissions, command 7/3/7 and pending clear after restore.
Verify return inside the mapping claim, matching closing observations,
blitter and HDA restoration, all original deadlines, alias retirement
and USB integrity. Preserve a refusal separately from a complete run.

The regression run passed 682 tests. The preflight baseline covers
140 files across 47 sessions. Retain recovery `b01bbc5db9b59bd4`
and use a single USB-guarded selection with Ubuntu as default.

### GPU requester hold accepted — 0bee0d0aa74cc925

Exactly one session `000662b2881e2847-00` verified. GPU command went
7/3/7 with both admissions, 27 profile reads and no pending transactions
or polls. The 380 µs hold returned inside the original claim. All four
GGTT samples gave `0x8e201001`. Display audio went 6/2/2/6, the blitter
returned, all five holds cancelled and 14 GPU aliases retired. Preparation
took 82.251 ms and wake 232.549 ms. The original collector flagged the v1
hold summary because only v2 had a dedicated warning filter. The full
decoder verified completion. Preserve that original collection.

Both archive copies replayed identically, all 140 prior files were intact
and the offline check covered 246 files without writes. The USB one-shot
was consumed and cleared. Ubuntu default and recovery verified.

### Next scope — early EFI handoff observation

Follow the [display-only path](../intel-tearfree-roadmap.md#diagnosing-a-silent-early-stop-on-air72).
Qualify the same-boot EFI survey and early kernel import on the 1366 × 768
panel. The diagnostic stops before wake, reset or presentation. Preserve
the Air7,2 profile, ordinary startup, recovery and USB return guard.

### Early display handoff candidate — 6db096a7aa0479da

The observer uses the same revision 10 handoff structure as the reference
machine. Its separate `build/intel-gt-air71/AIRBOOT.EFI` accepts only
106b:011a with source `0x055502ff`, stride 5632 and control `0x98000400`.
Check 1056 tiled image pages and 128 additional contiguous entries.
The tail, seven imported slots and 26 seed entries are hypotheses to
check on this unit. A mismatch is a refusal. No memory is granted.
Only the early handoff observer admits this profile. The Air7,2 helper
still checks 106b:011b, stride 6144 and its original mode.

Build `build/intel-gt-air71/AIRBOOT.EFI`, `build/intel-gt-handoff/srvros.elf`
and `build/intel-gt-scanout/initramfs.tar`. Use `--intel-gt-handoff-air71`
with the local laptop probe volume. The exact staged release passed Q35
with the helper and with direct Limine fallback. The VM verified EFI exit
transfer, unsupported-device refusal, saved USB return and a separate
missing-workspace halt. Six EFI seed tests and 469 regression tests
passed. The prior GPU hold replay changed only the attention count to
zero. The staged helper digest is pinned by the service upgrade. The
preflight covered 143 files and 48 sessions. No native acceptance yet.

After the root-owned service upgrade, use the local reviewed scripts
in `build/review/air71-efi`. Retain the desktop recovery. Archive the
prepared nonce before arming. After return, copy `AIRBOOT.ENV` and
`AIRBOOT.LOG` from the ESP's `EFI/srvros` directory into the trial's
`return-evidence` before another installation, even without a USB session.
Collect with `tools/trial collect build/trials/air71-efi --save`.
Require GRUB loaded, the recorded nonce, successful revision 10 capture
and installation, the panel layout, seven slots, 51 verified pages and
a matching before-wake stop with zero wake, reset and flip. Check the
offline filesystem and the USB return guard independently.

### Early EFI import verified, cache revalidation refused — 6db096a7aa0479da

One session `000662b2c7a73bc8-00` matched the installed release and
the EFI receipt matched its preboot nonce. GRUB loaded AIRBOOT. The
ACPI protocol lookup returned EFI_NOT_FOUND, so the helper used the UEFI
configuration table. Both allocation and installation succeeded. The
kernel verified 51 pages, the active branch, plane layout, 1184 contiguous
scanout entries starting at `0x8c001001` and the seven imported slots
11744–11750. The inherited 1056 image pages and fence matched.

The CPU cache samples agreed and the three page queries completed.
The preservation check failed. The scalar read allowed AIR71_EFI but the
batched reread rejected that recipe before mapping. The observer stopped
at `cache` with window, wake, reset and flip all zero. No complete early
handoff is claimed. Both archive replays matched, the original 143 files
were intact and the offline check covered 248 files without writes.
The one-shot was consumed and cleared. Recovery and Ubuntu default verified.

### Early EFI cache revalidation retry — 5ca11ca8d43cc2ba

Allow the same observer through the batched backing check with the full
Air7,1 layout and endpoint checks intact. The host fixture reproduced the
refusal before this change. Both reads now agree over 1056 entries and
34 batches. Changed mappings, wrong pitch and an unrelated recipe refuse.
The collector binds EFI_NOT_FOUND to UEFI transport and ACPI success to
ACPI transport. It requires a preserved cache result for a before-wake pass.
The pinned EFI helper is unchanged. Both exact VM paths passed.
The baseline covers 145 files and 49 sessions.

Before another installation copy AIRBOOT.ENV and AIRBOOT.LOG from
`/boot/efi/EFI/srvros` into the trial and external record's
`return-evidence` directories. Run
`tools/trial collect build/trials/air71-efi-cache --save`. Verify
the EFI nonce, matching imported layout, cache preservation, window,
handoff and firmware reports, and the before-wake stop on both logs.
This trial adds no wake, reset or flip operation.

### Early EFI cache revalidation passed — 5ca11ca8d43cc2ba

Session `000662b309937b26-00` was the only new session. All 145 prior
files were unchanged. Both archives replayed identically. The service
reported the guarded request used, then cleared it. The GRUB trace
with nonce `c48dcd97b4995d05` and revision 10 helper reached step 6.
The UEFI path transferred 51 pages. The imported panel was 1366×768
with stride 5632, first PTE `0x8c001001`, 1184 entries including the
128-entry tail, and seven slots starting at 11744.

The three native cache pages matched and were preserved. Window,
handoff, GT and firmware checks completed and released their mappings.
Both reports stopped before wake. No wake, reset or flip occurred.

### Early EFI wake candidate — b0ad6db0c579b22a

Use `--intel-gt-wake-check-air71` with workspace 6ADA-85BB and the
same pinned EFI helper. Require a fresh import, matching display and
backing, cache preservation, quiet firmware and requester checks.
Temporarily exclude display audio DMA, request and release forcewake,
and collect two sets of 46 reads. Require three request writes, all
15 mappings retired, audio restored and identical stable samples in
both logs. No ring control, reset, GGTT writes or display flips.

The host wake model covers the shared adapter and refusal paths. The
Air7,1 capture, backing and joint tests exercise the machine-specific
checks separately. Q35 verified the staged helper and direct fallback
on a machine without the target GPU. Native wake is still unverified.
Archive both EFI files before reseeding and collect with
`tools/trial collect build/trials/air71-efi-wake --save`.

### Early EFI wake accepted — b0ad6db0c579b22a

Session `000662b3418b8eec-00` was the only new session. The loaded EFI
trace matched nonce `c183f1490bfb888e` and the exit snapshot verified.
All 147 prior files were unchanged. The guarded request was consumed
and cleared. The service verified Ubuntu as default and recovery
`b01bbc5db9b59bd4`.

Both logs stopped after wake. All 15 maps retired, three request writes
completed and audio was restored. The four attention lines per log
were two copies of the successful wake and census summaries. Across
92 reads only the empty blitter was enabled, with START `0x03eef000`
and CTL `0xf001`. No pending work, flip wait or pending TLB operation
was reported. No engine control, reset, translation write or display
flip occurred.

### Early EFI ring check candidate — 58172347c675a0c9

Use `--intel-gt-ring-check-air71` with workspace 6ADA-85BB and the
pinned EFI helper. The disabled-only entry test would have refused the
last observed state. Sample again under fresh audio and forcewake
ownership. Require zero geometry on disabled rings or the exact empty
blitter geometry above. The latter permits one disable store, changing
CTL to `0xf000` until reboot. Require a fresh 92-read census with only
the enable bit changed, or no change and no store on the disabled path.

Check subsystem `0x011a106b`, both display samples and both GGTT passes.
The inherited tail starts at slot 1056 and ends at 1183. Keep the full
1484-slot prospective private range as a read-only check. Require 18
retired maps, 9936 reads, 3312 checked entries, stage 4, returned
ownership, audio restored and a before-reset stop. No GPU command
submission, reset, GGTT store or flip. The shared host model covers
both ring states. Q35 only exercises transport and refusal without
the physical GPU. Archive both EFI traces and run
`tools/trial collect build/trials/air71-efi-ring --save`.

### Early ring and mapping checks passed — 58172347c675a0c9

One new session `000662b3bfd8f82c-00` matched the loaded EFI trace
with nonce `6ef15de076dbcd3f`. The verified exit and both archives
agree. All 149 prior files were unchanged. The one-shot request was
used, then cleared. Ubuntu remained the default.

The blitter started disabled, unlike the previous boot. Both 92-read
censuses were stable with zero active engines or pending work. Kind 2
left the epoch at zero and performed zero ring writes. This leaves
the early enabled-ring path untested on this machine. Stage 4 checked
both reader samples, PCI and both display samples, retired 18 mappings
and verified 3312 entries in 9936 reads over two passes. All owners
returned and audio was restored. Both logs stopped before reset. The
eight flagged lines per log were duplicate positive wake, entry and
engine summaries.

### Early panel indicator candidate — 169288e8bc009093

Repeat the same Air7,1 EFI ring check and exercise the shared progress
renderer on the existing 1366×768 CPU framebuffer. The top-left
960×32 area uses a 5632-byte stride. Validate 44 pages of the existing
writable kernel mapping, the active fence and the display exclusion.
Step 01 follows the initial handoff revalidation. Step 10 follows a
fresh ring transition, PCI and display checks, and a live plane and
alias check. Neither marker signals completion. Failure may halt or
return before both appear. No new mapping of the framebuffer, GPU
reset, GGTT write or surface flip is part of the test.

Watch the upper left for 01 and 10. Record any distortion or stall.
Require matching panel reports in the boot and exit logs, both ring
censuses and the same before-reset stop. Archive the EFI trace and
collect with `tools/trial collect build/trials/air71-efi-panel --save`.

### Panel updates recorded, visibility unconfirmed — 169288e8bc009093

One new session `000662b41d5e1083-00` matched the loaded EFI trace
with nonce `ef664579f8d43985`. Both archives replayed identically and
all 151 earlier files were unchanged. The exit verified, the one-shot
request was used and cleared, and the service verified Ubuntu as default.
The eight attention lines per log were duplicate success summaries.

Both logs recorded two panel updates through step 10 at stride 5632
over 44 pages. The operator missed the markers or they passed too
quickly to read. Physical visibility remains unconfirmed. The disabled
blitter required no control store. Both 92-read censuses and both GGTT
passes completed, with 18 mappings retired and 3312 entries verified.
Audio was restored and both reports stopped before reset.

### Panel pause and PCI inventory candidate — e1ebcb0f8adcc28a

Repeat the Air7,1 EFI ring recipe. After the ring, forcewake and audio
owners return, keep the existing step 10 image visible for three seconds
before console startup. No extra framebuffer writes or extended GPU
lease. Look for “SrvrOS 10 Checking GPU mappings” at the top left.
Step 01 can still be brief. Report any broken lines, distortion or
flicker. Missing visual confirmation is separate from the timer receipt.

The Ubuntu inventory has 26 functions. The storage controller at
04:00.0 is Apple 106b:2001, while the Air7,2 table expects Samsung
144d:a801. Compare both read-only snapshots across the pause. Require
all 52 observations, the exact Air7,1 identities and requester addresses,
stable headers and PCI command words, restored GPU and display audio,
and zero PCI stores by the inventory code. The Air7,2 write-capable
hold remains unchanged. Neither inventory grants peer DMA control.

Archive the EFI files, then run
`tools/trial collect build/trials/air71-efi-peers --save`. Require the
two panel updates, matching peer reports, at least 3000000 microseconds,
the complete ring and mapping checks and a before-reset stop.

### Visible progress and PCI inventory accepted — e1ebcb0f8adcc28a

The initial session `000662b44fcb1134-00` matched EFI nonce
`a696ca5cafdaa27b`. Only the idle blitter was enabled. Its START
remained `0x03eef000` while one write changed CTL from `0xf001` to
`0xf000` and advanced the epoch once. The pause took 3000156 µs.
This is the first physical success of the enabled path in the early
ring test on this machine.

The operator requested a repeat to watch the panel. Reinstalling
the same tested payload gave a fresh nonce `c60704fb5ee5455c`.
Session `000662b464a7b39b-00` took the already-disabled path with
zero ring writes. The operator confirmed the marker looked fine
during the 3000164 µs pause. This confirms the CPU-rendered diagnostic
on the inherited surface. A private surface flip remains untested.
The repeat record is in `build/trials/air71-efi-watch` and the
external archive's `watch` directory.

Each trial produced one session, a verified exit, both 92-read
censuses, 3312 verified entries and a before-reset stop. Both PCI
snapshots matched on each boot with 26 functions, Apple storage
`0x2001106b` and peer bus master mask `0x03ffbffc`. No peer
configuration writes were issued. Both one-shot requests were used
and cleared. All 153 and then 155 baseline files were unchanged.

### Private frame scope

Exercise the shared Broadwell private-frame renderer in kernel-owned
CPU memory with the Air7,1 dimensions. Keep the Air7,2 entry points
and digest fixed. Cross-check the saved primary plane and reader
samples against the original backing and the 128-entry translation
tail. A check using cached samples grants no authority over a later
display update. No new reset, DMA, translation write or surface flip.

### CPU private frame candidate — faa2bdc83be66527

Repeat the early ring check, render a diagnostic pattern in kernel
memory, and leave “Checking GPU mappings” on the original framebuffer
during the PCI pause. The pattern is intentionally off screen. The
Air7,1 X-tiled image has 11 tiles per row and 96 tile rows, followed by
128 zero pages. Require 1184 copied, flushed and verified pages, then
1184 verified again after the pause. Both digests must equal
`0x838140d40161c1a5`. Check `intel-panel-frame` in both logs. The
digest tests the CPU layout and padding only. The image has no GPU
mapping and no display flip is attempted.

Save both EFI receipts and run
`tools/trial collect build/trials/air71-efi-frame --save`.

### CPU private frame accepted — faa2bdc83be66527

Session `000662b48bc17c3b-00` was the only new session for nonce
`c84295fbb22f9b98`. The exit and both archives verified. All 157
baseline files were unchanged. The service verified Ubuntu as default,
the previous recovery image and a consumed request, then cleared it.

The captured primary and reader samples classified as 1366×768 with
a 5632-byte stride. The CPU copied, flushed and verified all 1184
pages. Verification after the 3000162 µs pause produced the same
`0x838140d40161c1a5` digest. Both PCI inventories matched. This time
the initially enabled idle blitter took one disable write. Both ring
censuses passed, all 3312 mapping comparisons matched, and the wake
and audio owners returned. The attention lines were repeated positive
reports. The test stopped before reset. The CPU image was never mapped
to the GPU or displayed.

### Panel timing and downstream PCIe scope

Measure five consecutive pipe A frame counter transitions during the
original read-only display capture, before the wake lease. Record the
time and scanline for each edge. Use four full intervals to estimate
refresh frequency. This does not measure presentation latency or prove
tear-free output. Reject a stalled counter, skipped frames, a scanline
outside the observed 800-line timing, or unstable capture identity.
After handback, check the ten downstream PCIe functions on both sides
of the existing pause. Require stable capabilities and controls and
no Transactions Pending indication. These observations do not establish
that earlier posted writes have drained. Issue no downstream writes.

### Panel timing candidate — d5ac8ef0ee080809

The same early ring profile now measures pipe A with the existing
read-only mapping. Require five matching `intel-panel-edge` records
per report with unit increments modulo 2³² and 12000–22000 µs between
observations. Require two completed downstream sweeps through index 25,
no peer writes, the original CPU image digest and the before-reset stop.
The original panel remains active. Watch for the same short progress
message. Archive both EFI files and run
`tools/trial collect build/trials/air71-efi-timing --save`.

### Panel timing accepted — d5ac8ef0ee080809

Session `000662b4b4a51204-00` matched nonce `37f8b57f37f23b8a`.
The single new session and exit verified with 159 baseline files
unchanged. Both archived replays agree. The service consumed the
request and confirmed Ubuntu default and recovery.

Pipe A advanced from 781 through 785 at line 767. Four intervals of
16667, 16667, 16666 and 16667 µs give 60.000 Hz. Both downstream
sweeps reached index 25. The Apple storage endpoint reported capability
0x27010 and control 0x04002810. The blitter was already disabled.
There were zero ring writes. Both 1184-page CPU image checks gave
0x838140d40161c1a5 across a 3000156 µs pause. All 3312 mapping
comparisons passed and both owners returned before reset.

### Timed progress sweep — c28023431dcdbdff

After the three-second marker and owner return, take a new display
token and revalidate the inherited mapping. Only run on the measured
Air7,1 timing. Save the original 960×32 pixels. Move an eight-pixel
gold cursor across the line for 120 consecutive frame edges, then
restore the final strip on edge 121. Check line and frame around each
write batch, including the fence and readback. Stop on a missed window
without attempting late restoration. Verify the entire saved area and
revalidate before handback. A failure may leave a stripe until redraw.

Require matching intel-panel-motion receipts in both logs with 121
checked batches, maximum line below 800, maximum duration at most
500 µs and full restoration. This measures CPU updates near the
refresh boundary on the inherited primary. It does not establish
scanout ownership, page flipping or a tear-free desktop. Archive both
EFI files and run `tools/trial collect build/trials/air71-efi-motion --save`.

### Timed sweep measurements — c28023431dcdbdff

Nonce `291f80d55f07fa2b` matched the single new session
`000662b4f6dda280-00`. Both archived replays agreed, exit verified,
and all 161 prior files were unchanged. The service reported a used
ticket, then no pending request, with Ubuntu default and recovery
verified. Attention lines were repeated successful summaries.

All 120 positions and the final restoration finished on line 767.
Maximum observed batch time was 5 µs. Readback of the original
960×32 region passed. Both PCIe sweeps and CPU frame checks passed.
The blitter was already disabled and the trial stopped before reset.
The operator missed the stripe or did not see it. Visibility and
smoothness remain unconfirmed. CPU readback cannot prove presentation.

### Full banner trial — 77bb272439fd96ce

Keep the same exclusion, alias, live plane and timing checks. For
401 consecutive frames repaint all 960×32 pixels (122880 bytes) with
a 160-pixel yellow block on blue, making two round trips in about
6.7 seconds. Use frame 402 to restore and verify the original line.
The deadline is seven seconds with at most 500 µs per batch. Never
retry a late write. Check the upper left after the three-second
message for visibility, uninterrupted travel and intact vertical edges.
Require matching intel-panel-banner receipts. No reset, GPU mapping
of the private image or flip. Save both EFI receipts and run
`tools/trial collect build/trials/air71-efi-banner --save`.

### Banner measurements — 77bb272439fd96ce

Session `000662b50e877e9b-00` matched nonce `ee78bc75b8edec19`.
All 163 previous files were unchanged. Exit and both archived replays
verified. The service reported a used ticket and then confirmed no
pending request, Ubuntu default and verified recovery.

Both logs recorded 401 banner positions and one restoration, all
402 checked, maximum ending line 768 and maximum batch time 26 µs.
Readback passed. The operator confirmed smooth bar motion.
This was a CPU update
to a 960×32 area of the inherited framebuffer. The trial stopped
before reset with no flip. The next milestone is to qualify private
scanout ownership and rollback on Air7,1 for a single hardware flip
and return before repeated presentation and ordinary Home integration.

### Reset and scanout ownership port

Exercise the Broadwell reset, peer inventory and flip/return model
with the Air7,1 display layout and Apple storage. Keep the Air7,2
write-capable PCI hold restricted to its original inventory. A model
run grants no physical ownership. The ring-check profile must continue
to stop before reset. No ordinary desktop or EFI service change here.

### Air7,1 single-flip profile

Use the explicit `--intel-gt-scanout-air71` staging option and
`build/intel-gt-air71-scanout/srvros.elf` with the pinned Air7,1
EFI helper. This is an attended diagnostic. It uses the common v3
presentation command. Only this kernel requires the Air7,1 subsystem,
firmware record, 1366×768 image, 5632-byte pitch, plane 0x98000400
and fence 0x021ff02b00000001 together. Do not substitute the Air7,2
kernel or the earlier ring-check recipe. Keep the older recovery image.

Each preflight compares 1356 entries, including the 1184-page
destination. The two passes are independent of the live checks at
publication. The peer remapping tables exclude 1184 pages after the
table arena. The Air7,1 inventory reader requires Apple storage at
04:00.0. The downstream controller checks capability 0x27010 and
control 0x04002810, pauses ten bus masters while translation is active
and verifies command restoration. The separate general PCI hold retains
its original Air7,2 restriction. As on Air7,2, observing Transactions
Pending clear cannot establish that prior posted writes have drained.

The same boot must establish GPU ownership, complete both reset pulses,
verify the inherited display, publish the private frame, latch the
alternate and original surfaces and verify the original display CRC.
The image digest is 0x838140d40161c1a5. Expect 2368 PTE stores, two
invalidations, return of the peer DMA root and 64 progress updates.
The collector rejects an incomplete, mismatched or unchanged CRC.
A single flip cannot establish continuous tear-free Home presentation.

The service upgrade adds only the v3 single-flip manifest with 64
updates for this workspace, with the existing loader and EFI helper
hashes. It does not add a generic installer, reboot permission or
desktop profile. Run `sudo bash tools/air71-service/setup.sh upgrade`
once from this checkout. The installer and one-shot request remain
separate steps after verification.

Record the upper-left phase, including any letter after 93 or 94 and
the displayed time. A phone video can capture a brief image or the
last phase before a black screen. If stalled for 60 seconds, photograph
the panel, restart into Ubuntu and select Ubuntu manually if necessary.
Keep the workspace attached. A halt can precede USB startup. Preserve
the EFI trace before attempting another test, even if there is no log.

### Staged ownership and flip trial — 5001a34d9a098a77

The host model completed both ring entry states with 2712 preflight
comparisons, two reset pulses, both plane latches, 2368 translation
stores and a restored original CRC. The model also stopped on
mapping drift, PCIe pending, DMA faults, lost display writes and
incorrect CRCs. Both exact-image Q35 paths stopped safely at the
unsupported EFI seed with no reset or flip. The helper path saved a
USB snapshot. The missing-helper test halted without the USB. Neither
VM establishes native display support.

A second session of 77bb272439fd96ce, `000662b5c340253a-00`, was
present before installation. The original records are unchanged.
This session completed 402 batches with maximum line 768 and 24 µs
maximum duration. Its boot and exit snapshots are archived separately
in the old release's extra directory. There was no new EFI nonce.
The new preflight accounts for both sessions and compares all 167
files across the 60-session workspace. Confirm selection history and
the recovery checklist before arming. On return, save both EFI files
and use `tools/trial collect build/trials/air71-reset --save`.

The operator confirmed manual selection of the second banner run.
The installed trial service and USB guard match the reviewed copies.
Ubuntu was the default with no pending request before installation.

### Installed, awaiting attended boot — 5001a34d9a098a77

The service installed the single-flip image and verified recovery
b01bbc5db9b59bd4. The offline workspace check reported no leaks,
bitmap mismatches or writes. Both copies of the 60-session baseline
and run record matched. Ubuntu remained first with no pending ticket.

The operator authorized proceeding. The one-time USB-guarded request
for 5001a34d9a098a77 was armed and read back. Both run records matched.
Physical reset, display restoration and return remain to be verified.

### Step 35 halt — 5001a34d9a098a77

The operator saw “35 Checking firmware routes” and returned to Ubuntu.
The helper recorded a successful UEFI handoff with nonce
`eba2d3f3a6a22f45`. There was no new USB session. All 167 prior
files were unchanged and both archived replays reported no match.
The service verified the used request, Ubuntu default and recovery,
then cleared the ticket. No reset or flip was demonstrated.

Step 35 precedes the GT reset. The Air7,1 path still compared the
host bridge with the Air7,2 memory segment and remap. A read-only
Ubuntu PCI capture showed the four 64-bit values at 70, 78, 90 and
98 hex are 0xff000000, 0x7fff000c00, 0x100000001 and 0x16ef00001.
The high RAM region in the firmware memory map is 0x100000000 through
0x16effffff. The observed PCI fields disagree with three of the four
Air7,2 constants. This suffices to reject the old profile, although
the panel alone cannot identify the exact first failing instruction.
Scope the replacement to the dedicated Air7,1 image, keep all repeated
reads and preserve the original Air7,2 checks.

### Air7,1 firmware route retry — e50de44176588473

Replaying the captured PCI values through seed_me_decode passed the
device ID and all twelve ordered reads on the Air7,1 path. The Air7,2
path rejected the first register pair. The Air7,1 model rejected
the Air7,2 map and each of twelve individual read faults. Both Air
scanout models and the ring checks passed, as did 481 regression tests.
Both exact-image Q35 boot paths refused at the EFI seed check before
any reset or flip. Only an attended hardware run can verify that the
firmware routes pass at boot and the original frame returns.

### Step 72 halt — e50de44176588473

The operator saw “72 Checking GPU memory”. The EFI helper recorded
nonce 9a7f12a7edb80987. The service verified the consumed request,
Ubuntu default and recovery. Both archives replayed with no new session
and all 167 prior files unchanged. The displayed step follows the
reset, post-reset observation and initial device drain. There is no
saved reset receipt or evidence of a flip. Step 72 alone cannot
distinguish a memory failure from a later guard refusing step 74.

The Air7,1 diagnostic annotates step 72 in order, retaining the
numbered progress count. A maps registers, B pins them, C drains VT-d,
D invalidates the GGTT, E checks completion, F releases pins, G unmaps,
H verifies records, I checks queues, J checks PCI inventory, K checks
peer DMA and L precedes the transition to 74. Each suffix marks entry.
A stop can also reflect refusal to draw the following suffix. There
are no failure-path paints or changes to clock limits.

### Memory checkpoint trial — 78074eabd2effa00

The host model completed all twelve annotations and cleared the suffix
on exit. Injected failures verified the A, B, C, D and G glyphs with
two reset pulses and no plane arm. Both Air scanout models, the ring
checks and 481 regression tests passed. Both exact-image Q35 paths
stopped at the EFI seed guard. Hardware diagnosis remains open.

### Step 72C halt — 78074eabd2effa00

The operator saw “72C Draining VT-d”. Mapping and pinning preceded this
marker. Neither the drain request nor its completion is proven. The
service verified the used request, recovery and Ubuntu default. EFI nonce
e10255a167442d02 matched, both archives replayed without a new session
and all 167 previous files matched. Earlier read-only samples agree with
the required version, CAP, ECAP and zero root. They do not establish the
post-reset register contents.

The archived ELF's VT-d and GGTT tick functions compared elapsed time
against 250/500/750/1000 ms. The parent and the host adapter used
3000/4000/5000/6000 ms. The Makefile inherited two standalone memory
objects through INTEL_GT_MEMORY_HEAD. A deadline mismatch can stop the
drain at entry. No elapsed-time receipt survived this halt.

### Clock alignment — 1ba4985012710f7f

Build the two translation objects with the dedicated Air7,1 scanout
flags. Keep the original clock origins, polling caps, register checks
and individual hardware deadlines. No change to sibling images. At
72C, P, G and O show elapsed preparation, GT and outer milliseconds
from the last sample before drawing the label. A later guard may still
refuse. Do not infer the register value or exact failure from the label.

After building the kernel, test the actual translation objects on the
x86-64 Ubuntu host. Both guards refuse before any register I/O.

```sh
cc -std=c11 -Wall -Wextra -Werror -no-pie -I kernel/include \
  -DSRVROS_INTEL_GT_BOOTSTRAP_NATIVE -DSRVROS_INTEL_GT_SECONDS \
  tools/test_air71_translation_clocks.c \
  build/intel-gt-air71-scanout/{vtd,ggtt}.o -o build/tests/air71-clocks
build/tests/air71-clocks
```

The old objects failed this test. The new objects passed at each of
four limits and refused one microsecond beyond each. Disassembly of
both staged functions confirmed the intended limits. The Air7,1 host
model and both exact-image Q35 refusal paths passed. Hardware outcome
remains open.

The VT-d and GGTT suites passed, including the native link plan,
sanitizers and fault controls. The isolation tests now name the exact
shared host adapter group and dedicated translation objects, and allow
the existing GGTT header include in the page window without allowing
a core call. Both ring states, sibling scanout and 481 regression
checks passed. The USB baseline still has 167 files in 60 sessions.

### Step 72C with aligned clocks — 1ba4985012710f7f

The panel showed P0242 G0372 O0426 ms. The sample precedes the VT-d
drain and is within the 3000/4000/6000 ms preparation, GT and outer
limits. This rules out expiry of those clocks at the sample. It does
not establish the cause of the later stop. The helper nonce was
a3053ab43e723dbc. Both archives replayed without a matching session,
and all 167 prior files remained unchanged. The service verified the
consumed request, Ubuntu default and recovery. No drain result or
display flip was recorded.

### Air7,1 VT-d register progress — e5be0535485969c8

The entry label still shows three elapsed times. Within 72C, R followed
by four decimal digits counts sampled 32-bit words, starting at one.
The next two fields are the hexadecimal register offset and value.
The last field shows preparation milliseconds sampled before painting.
The display marks a sample before the core evaluates it. W0025 marks
the proposed command after 25 reads. It does not prove a store.
Only the first polling pass updates the line. Verification resumes
updates. A stall can also occur before the next guarded paint.

For the modeled one-poll path, R0014 closes the CCMD pair, R0019
closes the initial IOTLB pair, R0030 samples the first poll result
and R0050 samples the final readback. Seven injected failures checked
the labels and refusal to arm a plane. No VT-d read, write or poll
was added. The guarded paints consume time inside the existing limits.
Both exact-image virtual boots refused at the seed guard and the two
native translation objects passed their clock tests. This diagnostic
does not establish that VT-d or the physical flip completed.

### VT-d first poll — e5be0535485969c8

The operator saw 72C R0027 02C 08000000 0268ms. This is the high
CCMD word in the first poll after the drain request was issued. It
matches the expected high word. R0028 would read the low half. The
last paint cannot establish whether the next read occurred or the
request completed. EFI nonce 152e72b0f5c5ab3d matched. Both archives
replayed without a new session and the 167 previous files matched.
The service verified the consumed ticket, Ubuntu default and recovery.

The old ELF used the standalone HDA owner with a 400 ms deadline
inside a 5000 ms joint policy. Each bootstrap guard calls joint_fast,
which validates the HDA owner before continuing. The observed 268 ms
is preparation time. A previous run had GT age 130 ms greater than
preparation age at 72C. Adding that difference suggests about 398 ms
of GT age here, but it is a cross-run estimate. The HDA origin precedes
GT and no exact HDA time was captured. The mismatch is a plausible
stop condition. It does not prove a hardware timeout.

### Aligned Air7,1 HDA owner — 0554f0f69717a98c

Use a dedicated HDA object with the scanout clock policy and Air7,1
endpoint checks. Keep the standalone and sibling targets unchanged.
The register line now ends in H followed by elapsed HDA milliseconds.
The guard, joint GPU deadline and bootstrap timer in the staged ELF
all enforce the same 5000 ms audio limit. The native object test
linked tools/test_intel_hda_owner.c against each owner, tested its
inclusive deadline and verified retained refusal at 400001 us and
5000001 us respectively. The native translation clock tests, modeled
scanout and both exact Q35 refusal paths passed. The physical drain
and panel round trip remain open.

### Bank release at 8.3 ms — 0554f0f69717a98c

The operator saw 94C GPU check - release 8.3ms. This reaches the
second coherent eight-bank sweep after both translation checks. The
timer is sampled before drawing 94C and truncated to tenths of a
millisecond. At most 1700 us remained for the paint, selector check,
unpin, mapping retirement, closing power sample with its two-pass
framebuffer audit, policy comparisons and remaining interval guards.
The marker does not establish expiry or identify a failed guard.

EFI nonce 195eaae3c606c9db matched. The service verified recovery,
the consumed request and Ubuntu default. The 167 previous files were
unchanged. Both archived replays found no new session. The display
writer and physical flip remain unverified.

### Timed progress painting — b8f1b14da1c8048e

Step 92 paints a full line. While the CPU retains the same display,
steps 93 and 94 compare old and new glyph masks against fixed cell
backgrounds. Only ink transitions need stores. The existing fence
and background readback remain, followed by a check of the last
changed pixel. The next numbered step repaints the entire line.

Both modeled ring states matched a complete redraw at every pixel of
all seven timed labels. The same sequence used 9152 pixel stores
compared with 36864 for changed cells. This count depends on the
displayed timestamps. It predicts no specific hardware duration.
All 12672 backing words, 768 fence words, eight power samples and
16 selector writes remain. Injected release refusal, late release,
closing PTE drift and fence drift all stopped at 94C before a flip.
The 10 ms interval and its original clock origin remain unchanged.
Both exact-image Q35 refusal paths passed.

### Repeat bank release stop — b8f1b14da1c8048e

The operator again saw 94C GPU check - release 8.3ms. The pixel
optimization did not move the visible entry time at 0.1 ms resolution.
The EFI nonce was f0b8c27d89a679dd. The service verified the consumed
request, Ubuntu default and recovery. Both archived returns found
no new session and all 167 workspace files matched.

The host adapter counted 707 aperture checks inside the window. A
host-only call trace identified 153 through the fake bank reader, 104
through the fake PCI reader and 96 through the fake render reader.
These fixture checks do not measure time spent in the native path.
No reservation guard was removed.

### Closing framebuffer audit — cea0feb927ed3a3f

Air7,1 compares the full reset binding in eight-byte units on each
guard. The compiler emits 64-bit compares in the staged ELF. All
bytes, including padding, are still compared. Other profiles retain
the original loop.

94C retains its existing meaning. The 94D annotation requires the
selector returned, both mappings retired and the seventh power sample
complete. It precedes the eighth power sample and closing checks.
The first number is microseconds spent in the opening powered check,
including its full framebuffer audit. The second is total bank time
in milliseconds, truncated to tenths just before drawing 94D. Adding
them estimates whether another similar audit will fit. The second
audit may differ in duration and the annotation consumes some of
the same 10 ms interval. There are no failure-path draws.

The model preserved 12672 framebuffer and 768 fence words, eight power
samples and 16 selector writes. Release refusal and late release left C,
while injected closing mapping and fence drift left D. Both exact-image
Q35 paths passed their refusal tests. No hardware flip is established.

### Closing check reached — cea0feb927ed3a3f

The operator reported 94D, first audit 1413 us, elapsed 9.5 ms.
The selector returned and the two temporary mappings retired. The
timestamp leaves at most 500 us inside the original 10000 us deadline.
A closing check as long as the first would overrun by at least 913 us,
before counting the paint and subsequent checks. This is a timing
estimate. No closing receipt proves which check first refused.

Nonce d4173ace12929235 matched. Both archives replayed without a
matching session. All 167 prior files matched. The service verified the
consumed selection, Ubuntu default and the previous recovery image.

### Single-register page table scan — 81ad9a97ba89a9e1

The Air7,1 scanout image uses a dedicated VMM object for a faster
single-register writer audit. At level four, present mappings and the
requested single page are both aligned and exactly 4096 bytes long.
After checking reserved bits and NX support, unequal physical page
numbers exclude overlap. Consume those leaves directly, in order.
Every possible match still goes through the original flag, address,
coverage and duplicate checks. The complete tree walk, terminal root
and mode checks, both pin boundaries and the shared 10 ms interval
remain in force. Multi-page queries and large leaves use the general
path. Other kernel profiles retain the original VMM build.

On this Ubuntu host 500 walks of a synthetic dense 256-table tree
averaged 1485.5 us per reference walk and 386.2 us per specialized
walk. The test checks 131072 entries, 129536 leaves and one matching
selector each time. The actual early boot page table population is
unknown. Both virtual boot paths stopped at the expected EFI guard.
Keep the full 94C or 94D line on refusal and verify both CRCs, mappings
and DMA restoration before accepting a physical flip.

### Display flip entry — 96c610b14aa55151

Release `81ad9a97ba89a9e1` entered the probe with EFI nonce
`5ee3726e703e97a6`. The operator saw 99 Testing display flip until
a manual restart. The 60 prior sessions were unchanged. This places
execution past the bank checks, writer acquisition, the 1184-entry
preflight and PCI reopen. No persisted result verifies either plane
switch, CRC comparison or DMA return.

On Air7,1 only, annotate update 64 before the first CRC capture.
99A enters private image verification. 99B enters the second mapping
check. 99C shows the pipe source size and plane offset before the
live plane checks. 99D shows whether CRC control is nonzero (C),
the mask and enable bits 29–28 (M and E), the full pending interrupt
word (I) and elapsed milliseconds since native presentation began.
For example, C0 M3 E0 I00000000 is the idle model. The capture
rechecks its own inputs and keeps the original deadlines. No further
progress writes occur during measurement, binding or either flip.
A stop on 99D alone cannot distinguish these later operations.

The host fixture rejects a changed stride at C and a pending FIFO
underrun at D with zero mapping stores and zero plane arms. Both
virtual entry paths refused at the EFI seed check. A physical round
trip still requires the saved scanout and return records.

### Verified rollback checkpoints — d795cab0ecfe945a

The operator saw a brief pattern and then the persistent line
`99D C0 M3 E0 I00000000 0006ms` on `96c610b14aa55151` before a
manual restart. The EFI probe entered with nonce `13819af8ec49cd1b`.
All 167 earlier workspace files were unchanged and no new session
was saved. A visible switch back is consistent with rollback. It
does not establish matching CRCs or release of the device leases.

In this Air7,1 trial update 64 stays frozen from the first measurement
through both flips, the final CRC and restoration of all 1184 entries.
Resume annotations only after the private image digest is rechecked,
the original CRC matches the return and differs from the alternate,
all taps have retired and both latches and invalidations are complete.
Recheck the inherited framebuffer, live pipe and ownership on each
paint. A CRC mismatch skips the annotations and continues the normal
cleanup path. There are no additional plane writes.

| Last visible step | Operation entered |
| --- | --- |
| 99D | Measurement, flip and rollback, or cleanup without a verified comparison |
| 99E | Close the panel writer |
| 99F | Check the queues after reopening PCI |
| 99G | Recheck boot mappings and readers |
| 99H | Verify device inventory and seed |
| 99I | Restore DMA and release the seed |
| 99J | Check command slots and finish releasing ownership |

The host model reached J, stayed at D for both CRC mismatch cases
and retained ownership on writer drift at E and queue drift at F.
Both Q35 entry paths stopped at the expected EFI seed check. Require
the complete saved return and a clean workspace before advancing
to repeated flips.

### DMA return timing — 1eecdb37021ff9ff

Release `d795cab0ecfe945a` entered with EFI nonce `78c16aa07cb68048`.
The operator saw 99I Restoring DMA. In this build that marker requires
both plane latches, distinct alternate and matching returned primary
CRCs, retired taps, restoration of the original 1184 GGTT entries,
the verified private image and closure of the display writer. The
device inventory and seed check passed before I. The 167 existing
workspace files were unchanged and no session was saved. Treat this
as evidence of one physical round trip. The DMA return, complete
receipt and sustained tear-free presentation remain unverified.

The 10 ms VT-d return budget includes three whole-root alias walks
for the 32-page reserved render image and the downstream PCI command
sequence. In the Air7,1 scanout build, use the existing aligned 4 KiB
leaf scan for this one contiguous span. Validate every potential
overlap with the ordinary walker. Preserve the original clock origin,
all frame and permission checks, large leaf handling and root checks.
On this host, 500 synthetic walks of a dense 256-table tree averaged
1437.6 us for the reference and 386.8 us for the Air7,1 build. The
actual boot population and the cause of the stop remain unknown.

99I now shows DMA and the last boundary reached. The time is sampled
before painting, in microseconds since the active translation check
began. The initial 0 precedes that clock. A precedes the render image
check and scrub. B precedes PCI command restoration. C precedes the
firmware translation restore. D requires the restored state and 16
writes and precedes final readback, unpin and release. No additional
annotations occur during PCI writes or a translation transition.
A simulated page mutation stopped at A, lost PCI command at B and
failed VT-d writes 10 and 16 at C. Each retained the writer and
allocation. Require the matching saved receipt before moving on.

### First complete physical round trip — 1eecdb37021ff9ff

On December 15, 2026 EFI nonce `07498b80734cb5b0` matched session
`session-000662b80f40667f-00`. Both snapshots record the disabled ring,
two reset pulses, 2712 verified entries and 64 progress updates.
The panel CRC went from `ffe9486b` to `7b60118b` and back to
`ffe9486b`. Both plane latches completed. The trial recorded 24 frames
in 405811 us, 2368 translation stores, two invalidations and a return
to surface zero. All 20 PCI command changes were verified, DMA was
restored and the SMI count stayed constant. The bank interval was 8674 us.

The operator confirmed automatic return to Ubuntu. The pattern was too
brief for a visual judgment. The two archive replays agree, all earlier
workspace files were unchanged and offline inspection reported a clean
filesystem, no leaks and no bitmap differences. This qualifies a single
round trip. The cause of the earlier DMA stop remains unconfirmed.

### Attended double-buffered desktop — 77997b7cae1f1414

Build `build/intel-gt-air71-desktop/srvros.elf` and `build/initramfs.tar`,
then stage with `--intel-gt-desktop-air71` and the local laptop probe
volume. Use the Air7,1 EFI helper and the v3 paced input desktop profile.
The dedicated build repeats the complete flip qualification before
reserving either desktop surface. Ordinary Home is unchanged.

The fixed panel has 11 by 96 tiles. Copy 86 visible pixels on each
last tile row and leave padding untouched. Each slot has 1056 image
pages and a 128-page fetch tail. Both slots together require 4736
translation stores across bind and release. The staging pitch is 5464
bytes and the tiled plane stride is 5632 bytes. The model checked both
panel layouts across 22 rotation and failure cases each. Both exact
Q35 entry paths refused the absent EFI seed before desktop launch.

Run `sudo bash tools/air71-service/setup.sh upgrade` once to accept this
additional attended profile. Keep AC and USB attached. Help opens the
Double-buffered display trial automatically. Drag the Help window for
about ten seconds and watch its vertical edges for splits or trails.
Scroll, resize and check the lower and right edges. Choose SrvrOS >
Return to console or use Control + Option + Escape. Wait for log save
and automatic return. Photograph any minute-long stall before recovery.

Require matching early and final evidence, at least three frames,
one extra retirement, both mask changes, hardware acknowledgements,
trackpad movement, window drags, clean process exit, release and USB
inspection. Confirm visual quality separately before claiming
tear-free operation. The exit log can lose its early EFI lines during
a long session. Check the original EFI details against the boot
snapshot and the repeated qualification against the exit snapshot.

### Desktop command admission — 67dc85ae5e6c35ea

Release `77997b7cae1f1414` returned session `session-000662b853addc01-00`
with EFI nonce `6cbd2d6964fcf034`. Import was ready with the correct
1366×768 source, 5632-byte stride and 1184 entries. Both snapshots
recorded identity refusal before the first progress update. Reset,
flip, desktop sessions and frames were all zero. The trackpad reported
ready. The workspace retained all 169 prior files and passed offline
inspection. This was a refused trial.

The desktop boot parser requested `gt-desktop-v3` with gestures, but
the linked display capture object only recognized the single-flip
command for this qualification. Use a dedicated capture object in
the Air7,1 desktop target. The exact desktop command selects the same
Air7,1 scanout prerequisites. All PCI, framebuffer and ownership checks
remain in place. The shared capture object retains the original command.

Run `make test-air71-desktop-admission` to exercise the boot parser
and modeled Air7,1 display identity with the generated command, including
profile isolation, older versions and malformed input options. The
staged test additionally checks both Limine configurations and the
linked command strings. Both virtual entry paths refused at the EFI
seed guard. Only the physical test can exercise the qualified desktop.

### Hardware-paced desktop presentation — 67dc85ae5e6c35ea

The attended Air7,1 trial passed. EFI nonce `8c981074dd8a6142`
matched session `session-000662c3d5297b1b-00`. The operator reported
no visible issues during window movement, scrolling and resizing,
and confirmed automatic return to Ubuntu. This is a visual observation
for this run. The collector records hardware evidence separately and
does not infer visual quality from the counters.

| Measurement | Result |
| --- | ---: |
| Desktop frames / unchanged requests | 1182 / 2 |
| Cursor frames / window drag frames | 1141 / 376 |
| Fast rotations / conservative first and return switches | 1181 / 2 |
| Completion acknowledgements / retirements | 1183 / 1183 |
| Mask changes / fallback sessions | 2 / 0 |
| Tiles copied / translation stores / invalidations | 224934 / 4736 / 2 |
| Trackpad motion count / errors / malformed reports | 1840 / 0 / 0 |

All 1064 rotations submitted within 8333 us of the preceding latch
landed on the next refresh. Their mean latch interval was 16.666 ms.
The longest consecutive run was 235 intervals in 3.917 s. Across
1151 measured gaps up to 100 ms, 1092 took one refresh and 39 took
two. The trial does not demonstrate uninterrupted 60 fps across all
workloads.

The original and returned CRCs were `ffe9486b` and the alternate
was `7b60118b`. The desktop process exited, the original surface was
restored, both private ranges were unbound and the display was
released with no fault. The early trial restored DMA. Two USB hub
children failed descriptor enumeration, also seen on the preceding
refusal. Keyboard, trackpad and logging remained available. All 171
prior files were unchanged. Offline inspection found 278 files,
447 clusters, no leaks or bitmap differences and a clean filesystem.

The collector initially rejected the line-trimmed 96 KiB exit tail.
The original bytes were preserved. Both periodic snapshots prove the
62-byte cut to the next complete line, with 75299 and 65291 identical
overlapping bytes respectively and matching durable-save records.
The collector now verifies this ring size against boot provenance,
requires the same overlap checks as for 64 KiB, and passes both archive
replays. The attended build remains separate from ordinary Home.

### Standard Home presentation

Release `5095f2de6a995d4f` uses the Air7,1 desktop target and the ordinary
v22 Home command for workspace `6ada85bb`. It carries the qualified panel
and DMA checks into startup and keeps the framebuffer fallback. There
is no guided capture or timed reboot. The prior motion result applies
to the attended build only.

Both direct and EFI handoff Q35 rehearsals opened and exited Home twice
on the fallback framebuffer and unmounted the workspace.

The December 16 physical trial passed. The operator reported no visible
issues. Both entries recorded `display=air71 early=restored`. Initial Home
presented 995 frames, including 632 consecutive refresh intervals over
10.53 seconds. Reopening with `desktop home` added 602 frames. Across
both sessions there were 1,599 acknowledgements including both returns
to the original front, 9,472 stores and four invalidations. Both exits
reported step 9, front 2, no bindings, no fault and a released display.
Neither session used polling or fallback. This qualifies the tested
internal panel and workload.

The generic single-session collector left the second boot snapshot
unidentified after the command line rolled off. The release-specific
`pair.py` in the external evidence archive verified the EFI nonce and
reconstructed one continuous log from eight snapshots using footer offsets,
exact overlapping bytes and durable-save receipts. Each exit contained the
staged Home options. Archive replay matched. All 175 earlier files were
unchanged. Offline inspection found 286 files, 457 clusters and no errors.
The one-time request was consumed and Ubuntu remained the default.
The two previously observed hub child enumeration failures persist.

### Passive battery and power investigation

Base `cd4a62e46` on `device/macbookair7-1/power`. The first checkpoint
is an automatic status capture on AC through the laptop probe, staging
tools, restricted installer and collector. The captured GPU subsystem
`011a:106b` distinguishes this unit from Air7,2 with the same 35,034-byte
DSDT digest. Require GPU 1626, LPC 9cc3 and the captured ECDT/FADT read
domains before reading PM1, EC status and GPE status/enable. No EC data
access, battery transaction, AML execution, event acknowledgement or
ACPI mode change is authorized by this check. Ordinary Home stays unchanged.

Host replay of the December 14 DSDT, ECDT and FACP passed. Substituting
a different PCI subsystem, CPU graphics device or LPC, or changing
checksummed firmware and power register fields refused admission. Stage
with `python3 tools/hardware_boot.py stage --laptop-probe-volume 6ADA-85BB --air71-battery-preflight`.
Expect 36 passive status reads, 16 ordered GPE rows, zero writes and
automatic return. A missing completion marker or a refusal on this unit
leaves physical qualification pending. The Linux baseline on AC reported
3,661 mAh remaining, 3,807 mAh full and 5,100 mAh design capacity.
The reported 72% is distinct from remaining divided by learned full capacity.

### First live battery capture

Passive release `208845b26f7dce78` passed on AC. The saved 16 rows showed
only enable byte 12 mask 40 and byte 14 mask 04 (hex). PM1 control and
enable and EC status were zero. The 36 reads made no writes. Both copies
replayed identically and offline inspection passed for all 288 files.

The next checkpoint on `device/macbookair7-1/power` at `ae4747c39` is
an isolated five-sample diagnostic. Scope includes the uACPI native
adapter in SrvrPorts, kernel build selection, capture staging, VM refusal,
the installer allowlist and evidence checks. Keep Home, sustained service,
charger transitions and CPU policy changes outside this trial.

The runtime uses SrvrPorts `33e9789a7a926f8a6c27d20ef908f2db7f156651`.
The Air7,1 DSDT matches the Air7,2 digest. Seven SSDT fingerprints
match. Cpu0Ist (SSDT7) has FNV-1a
`0fd16d4f28752315` on this unit. Its CPU performance packages introduce
no EC operation region. GNVS is `8ad28a90/282`, PNVS is `8ad2af90/53`
and the captured ASLS is `8ad03190` (hex). PCI identities 1626, 160c,
9cc3 and 9ca2 match. Linux exported an 8 KiB IntelGraphicsMem OpRegion
with version 2 and mailbox 1. Native admission must independently verify
the live NVS ranges and ASLB, FACS lock, interrupt route and event state.

The offline uACPI replay used this unit's AML, PCI configuration and
OpRegion snapshots with modeled NVS, GPIO, HPTC and EC data. Zeroed PNVS
left IO_D and IO_P empty, so the model supplied nonempty synthetic
descriptors without backing I/O permissions. EC byte 60 values 0–3 each
passed connection, initialization, and disconnect with and without the
seven allowed queries. All eight runs reported zero errors, denials or
outstanding allocations. The 14 initialization writes and six additional
query writes stayed within the modeled GNVS and CLID fields. GPIO writes
set the captured-profile bits only. These are model results.

Build `acpi-air71-battery-kernel` and stage with
`python3 tools/hardware_boot.py stage --laptop-probe-volume 6ADA-85BB --air71-battery-capture`.
This opt-in command parks the workspace before hardware ownership. The
trial requires AC throughout, five fresh samples, restoration of both
foreign event enables, balanced detach and saved exit evidence. A refused
or incomplete capture is not a pass. Compare charge, voltage, current and
temperature to the independent Ubuntu baseline. Relative state of charge
and the Linux capacity field can have different denominators.

### Live sampling attempt, December 16

Release `fcc81c50d7e6feea` from `9393344c9` returned automatically
to Ubuntu. The USB contains one new session, `session-000662c50c1f2ad4-00`.
The boot and session-a snapshots are intact. The final checkpoint at
1.948 seconds records preparation for pausing workspace logging. No
controller admission, sample, teardown or exit receipt survived. Treat
the trial as incomplete. Automatic return alone cannot identify a failure
stage or prove a clean controller shutdown. All 185 prior files remained
unchanged. Offline exFAT inspection passed for 290 files and 463 clusters.

Ubuntu measured 8.338 V before and 8.339 V after, with AC connected,
zero current and unchanged 3,661 mAh remaining. There is no SrvrOS
measurement to compare yet. The operator photo shows setup completed,
then one active SCI and a refused query (policy 2, decimal 16, class 5)
during sampling. The contained reset kept USB parked.

### Next objective, parked SMBus event capture

Exercise a short automatic host-event capture using the existing native
handler. Changes cover the uACPI adapter and VM, stage, installer allowlist
and trial proof. The local DSDT defines ACPI0001 with _EC 0x2010,
ACPI0002 with _SBS 1, protocol/status at 0x20/21 and alarm address/data
at 0x45–47. _Q10 checks alarm bit 0x40 and clears status with zero.
Keep AML _Q10 refused. Require exact platform checks, idle parked storage,
automatic return and the strict SMBus exit record. No Home, transition,
file or charge-control work is in scope.

Use `--air71-battery-smbus` with the unit's laptop-probe volume.
SrvrPorts `34d99a04173cf06ca98a7e6531f3af0be3a320cc` requires
the parked owner and limits the event window to 30 seconds and 128
events. Collect the copied fresh AC reading after service retirement.
Compare the voltage, temperature, current and capacities against Ubuntu.
An absent event, failed retirement or missing sample is incomplete.

Host checks and the captured ACPI resource replay passed. Disposable
Air7,1 tests covered completion, two alarm paths, unknown sender,
unmatched hardware, refusal outside the short capture and acknowledgement
timeout. The final alarm model recorded generation 3 with simulated AC
absent. Only the physical AC-connected run can establish native values.
Keep AC, lid and USB unchanged. No interactive steps. Photograph a fault
before its 30-second reset. If stalled for 90 seconds, restart into Ubuntu.

### Parked SMBus result, December 16

Release `ce0e0d99617b2646` from `f2c8f3148` passed the short AC-connected
trial in session `session-000662c547b9feca-00`. All three attempts succeeded.
The worker handled 45 serialized host events without AML _Q10, alarms or
acknowledgements. Generation 3 was fresh. Event enables were restored,
the worker retired with zero errors and the exit snapshot verified.
The archived replay matched. The previous 187 files were unchanged.
Offline exFAT checks passed for 293 files and 467 clusters. The used
request was cleared and the service confirmed Ubuntu as default.

SrvrOS and both Ubuntu readings agree on AC present, 8.338 V, 0 mA,
3,661 mAh remaining, 3,807 mAh full and 5,100 mAh design. SrvrOS
reported 31.35 °C between Ubuntu readings of 31.1 and 31.4 °C.
The gauge reported 97% relative charge. Remaining divided by learned
full is 96.16%, while remaining divided by design is 71.78%, consistent
with Ubuntu's 72%. Preserve both denominators for display decisions.

This establishes a short AC-connected sample only. Natural alarm handling,
discharge and AC reconnection still need hardware evidence before continuous
Home monitoring. The next bounded test should cover AC, battery, then AC.

### Attended AC transition objective

Extend only the parked battery service to the three-phase charger test.
Reuse the bounded transition consumer, with its own Air7,1 staging profile,
installer allowlist, disposable VM and saved evidence checks. Keep files,
mounted Home, charger control and additional AML permissions excluded.

The `--air71-battery-transitions` laptop probe uses SrvrPorts
`eab9bab3cf38e7aa7ca3bec617ccd27fb824b99f`. In the captured DSDT,
_Q21 reads EACP, updates PWRS, notifies ADP1 and calls PNOT. Offline
replay of initialization and the allowed queries with both lid and AC
bits varied returned _PSR 0, 0, 1, 1 without denials, leaks or errors.
The disposable Air7,1 VM showed all prompts in order, required replacement
of an incoherent reading and handled a simulated alarm.

Start on AC, keep USB attached and leave the lid open. At phase 2 unplug
the charger only. At phase 3 reconnect it and leave it connected. Allow
both boot menus to expire. Each phase needs three consecutive coherent
samples within 120 seconds. Require negative current during discharge
and nonnegative current on AC. Save the aggregate event and retirement
receipts. A timeout is incomplete. Photograph any fault immediately.
If stuck for three minutes in one phase, restore AC and restart into Ubuntu.

### Transition receipt review

The first Air7,1 transition receipt reached generation 12 with 11 cache
publication attempts. Review the collector against the runtime's
pre-publication alarm invalidation path. Keep the phase and retirement
requirements unchanged and preserve the original collection locally.

Release `d40a49c09d23c9db`, session `session-000662c57e3493f9-00`,
passed on replay of the same three snapshot hashes. The collector now
accepts one missing generation only with a recognized alarm, a matching
invalidation boundary, no rejected publications and complete fresh progress
for every other generation. Generation 8 was absent and invalid_through
was 8. The aggregate counters cannot identify individual alarm senders.

The accepted triplets were 1–3 (AC, 8.338 V, 0 A), 5–7 (battery,
7.977 V, −1.401 A) and 10–12 (AC, 8.316 V, 0 A). The service handled
181 events and acknowledged two alarms, with no unknown senders, denials
or errors. Both foreign enables were restored. All 190 prior files were
unchanged. Offline checks passed for 296 files and 471 clusters. The
used ticket was cleared and the service verified Ubuntu as default.

The gauge reported 97% throughout. Its remaining/full estimates changed
from 3661/3807 to 3767/3921 mAh, matching Ubuntu before and after.
This confirms discharge and AC detection. Positive charging current,
capacity accuracy and continuous monitoring in Home remain unverified.

### Continuous Home monitoring objective

Bind the existing Home battery monitor and indicator to this unit's
firmware gate for a timed three-minute Home/Text session with a held
workspace. Review the uACPI owner, disposable Home model, staging,
installer and return checks. Keep normal startup unchanged until the
mounted runtime and desktop have demonstrated clean retirement.

Use `--air71-battery-home-desktop` with the unit's laptop-probe volume.
Home opens Text and starts the monitor without input. Keep the lid open
and AC and the workspace USB attached throughout. Allow both menus to
expire. The desktop stays open for 180 seconds. It captures the panel,
retires clients, stops monitoring and releases the filesystem before
returning. A mounted fault must halt without attempting a reset or
unmount. Photograph a halt or a stall past five minutes, then restart
into Ubuntu without removing the USB.

The first VM run logged 104,744 bytes before the final snapshot footer.
The ordinary 64 KiB tail lost the startup and hold receipts. Timed idle
Home battery captures now request the existing non-rolling 256 KiB
snapshot capacity. Historical complete 64 KiB receipts remain readable.
Ordinary desktop logging, attended AC and work captures are unchanged.

For collection, use `tools/trial collect build/trials/air71-home-power --save`.
Require an exact matching session, boot, session-a, session-b and exit
snapshots, a complete monitor receipt, and the 1366×768 screenshot.
Inspect the battery label against the AC baseline. Preserve the saved
Screenshots directory alongside the session logs for archive replay.
Verify prior-file hashes, offline allocation, Ubuntu default and recovery.

SrvrPorts `dd7d3d1d583c20abb33500399b9876f2fda1e06c` passed the disposable
Air7,1 model. The repeated idle run reached generation 77 and 2,472 events.
The screenshot displayed AC · 86% for the model. The final log retained
the hold, monitor, client and logger lifecycle. Profile and query refusals
retired cleanly. An uncertain acknowledgement halted without releasing the
mounted volume. Native results remain pending.

### Continuous Home capture passed on AC, December 16

Release `35ca009417090890` from `8d0fb7376` recorded one session,
`session-000662c5b462ee4d-00`. Text stayed open through 180.057 seconds
of idle desktop monitoring. The battery service reached generation 68
with 68 attempts, zero rejected readings, 1,019 host events and no alarms.
All 69 active SCI deliveries were handled. The 1366×768 screenshot shows
`AC · 97%` in the menu bar. Ubuntu reported AC, zero current and
3,767 of 3,921 mAh learned full capacity before and after the trial.

The client lifetime drained, the worker retired with zero errors and
denials, and the logger stopped before the workspace hold was released.
All four snapshots and the screenshot replayed against the archived
hashes. The exit log retained 151,381 bytes. All 193 prior files were
unchanged. Offline checks passed for 301 files and 510 clusters. The
service verified Ubuntu as default, recovery intact and no request armed.

This accepts the timed idle session on AC. Next verify the Home indicator
during unplug, discharge and reconnect before enabling ordinary startup.

### Home charger transition objective

Extend the held desktop monitor to the guided AC, battery and AC
capture. Verify three fresh readings and a separate screenshot per
phase, enforce the existing current and label checks and preserve
the mount through retirement. Scope includes the uACPI owner, log
capacity, VM, staging, installer and trial collector. Ordinary startup,
interactive workloads and charge control remain outside this trial.

Use `--air71-battery-home-transitions` with the exact workspace UUID.
Start on AC with the lid open and USB attached. Watch the notice above
the Dock. At 2/3 disconnect only the charger. Wait for 3/3 to reconnect
it, then leave it attached. No keyboard or pointer input is needed.
Let GRUB select both boots. Photograph a halt or a stall lasting over
three minutes within one phase, restore AC and restart into Ubuntu.

Three fresh readings per phase must show AC with nonnegative current,
battery with negative current and AC with nonnegative current again.
Home saves one screenshot per phase. Review the labels against the
logged charge and power state. Preserve the four snapshots and the
Screenshots directory in the session archive. Require successful client,
monitor, logger and mount retirement, unchanged prior files and clean
offline allocation. A partial set of screenshots is incomplete.

The guided test uses the existing 512 KiB non-rolling log to cover
three possible two-minute phases. The complete VM run needed 67,310
bytes before the last footer, already beyond the previous 64 KiB budget.
Older complete guided logs remain readable. The monitor is limited to
4,096 events and retains the eight-minute watchdog. Uncertain mounted
failures must halt without releasing the workspace or resetting.

SrvrPorts `af0051b9c532ff75d6ae2c0bdd733537d4e90d54` passed the guided
Air7,1 disposable model. The screenshots showed AC · 86%, 86%, AC · 86%
with current 0, −250 and +250 mA. Profile and query refusals retired
cleanly. Uncertain acknowledgement halted with the mount held. The
no-disconnect VM case was interrupted on its first run. A complete rerun
timed out in phase two, saved one image and returned as incomplete.
These are synthetic results. Native Home indicator changes remain pending.

### Native Home charger transitions passed, December 16

Release `9c81bae0ab01ff2f` from `dc36ea573` produced a single session,
`session-000662c628244677-00`. Each 1366×768 screenshot matched its
accepted phase and the indicator changed with the power source.

| Phase | Generations | Menu bar | Voltage | Current |
| --- | --- | --- | --- | --- |
| Connected | 1–3 | AC · 97% | 8.336 V | 0 mA |
| Discharging | 6–8 | 97% | 8.072 V | −1,004 mA |
| Reconnected | 13–15 | AC · 97% | 8.313 V | 0 mA |

All 15 readings passed. The service handled 227 events including two
acknowledged alarms and two cache invalidations. All 20 active SCI
deliveries were handled. Clients, monitor and logger retired cleanly
before the workspace hold was released. Four snapshots and three images
matched on archive replay. All 198 prior files were unchanged. Offline
checks passed for 308 files and 614 clusters. The used request was
cleared and the service verified Ubuntu as default and recovery intact.

This accepts the guided indicator transitions. Reconnection at zero
current leaves active charging untested. The displayed percentage stayed
at 97% throughout. Ordinary Home startup remains unchanged.

### Normal Home with battery and tear-free presentation

Combine the qualified Air7,1 display provider with the unit's native
battery adapter in ordinary v54 Home. Cover startup and monitor reopen
on the same mount, retaining the fallback framebuffer and disabled
charger control. Scope includes Home session and log ownership, uACPI,
the Air7,1 build, EFI service allowlist and VM tests.

Stage with `tools/hardware_boot.py stage --desktop-volume 6ADA-85BB --desktop-battery`.
The unit service admits this v54 profile and v22 basic Home. The battery
option persists across `desktop home` entries. Each entry brackets the
battery lifetime with the normal display provider and saves the exit
snapshot after display handback. No timed capture, charger control or
extra network profile is selected.

SrvrPorts 7f70a16 supplies the owned entry and a VM-only fixture for EFI.
After building `air71-desktop build/air71-desktop/vm.elf`, run
`tools/test_intel_gt_early_q35.py --air71-battery-model` under OVMF.
Both VM epochs sampled six times with clean retirement and saved exits.
Use `--release RELEASE` separately for the native adapter's refusal on
Q35, including the missing-helper path. Hardware acceptance needs two
logged display sessions with independent battery epochs on the same boot.

#### Native combined startup, 2026-12-16

Release `ac1e8b1330f36b8d` (33ca27380) produced one recorded Home
session, `session-000662c6f4e0fa49-00`. The internal panel restored and
the Air7,1 battery profile matched. The screenshot showed **AC · 97%**.
Epoch 1 completed 25 samples with no rejections, drained 375 events and
handled all 25 active SCI deliveries. Retirement reported no heap use,
errors or denied accesses. The display presented 2,519 frames and logged
2,520 acknowledgements including handback, no polling, fallback or fault,
and a released display. The exit snapshot recorded a complete return.

The generic collector matched the session but did not recognize the
free-text receipt markers. The archived `single.py` checked those lines
against the reconstructed stream, including the two rotating snapshots
in timestamp order, and verified the EFI nonce. Archive replay matched.
The 205 earlier workspace files were unchanged. Offline USB inspection
found 313 files, 652 allocated clusters and no errors. The one-time
request was consumed and cleared. Ubuntu remains the default.
The operator confirmed the AC indicator looked correct and went straight
to `reboot` after exiting Home, explaining the single recorded session.
This first run did not exercise same-boot reopen.
The two existing USB hub enumeration failures on ports 1 and 2 persist.

#### Native same-boot reopen, 2026-12-16

The operator reran installed release `ac1e8b1330f36b8d` and confirmed
the desktop and AC indicator returned correctly after switching to the
console. Sessions `session-000662c7102d9077-00` and
`session-000662c7122edf17-00` form one continuous log with an explicit
`desktop home` command between them. The archived `reopen/reopen.py`
verified all eight overlapping snapshots, the staged options and EFI
handoff. The installed release reused its nonce. Archive replay matched.

The two battery epochs completed 10 and 7 samples with no rejections.
Each acknowledged two alarms, drained its event queue and retired with
no errors, denied operations or heap use. The panel presented 537 and
392 frames. Both exits released the display without faults, polling or
fallback. This verifies monitored Home startup and same-boot reopen on
this Air7,1. All 210 previous workspace files were unchanged. Offline
inspection found 321 files, 662 allocated clusters and no errors.
Ubuntu is the default and no one-shot request remains.

### CPU package power baseline

Starting from merged main `2fa55e9ba`, measure the i5-5250U under the
existing v35 console workload. Scope covers this unit's installer,
`tools/trial` and the CPU log parser and fixtures. Use the existing
read-only power, temperature and SMC services with the workspace USB
and AC attached. No changes to idle entry, CPU limits, fan settings,
charging or sleep. The next checkpoint is a verified 30-second idle,
30-second single-worker load and 30-second recovery capture, or a
saved refusal identifying the missing prerequisite. Require package
energy, active CPU0 frequency and all seven supported Broadwell idle
counters in each phase. These measure CPU behavior, not battery life.

#### First CPU capture with a charger change

Release `c0567a16c37f6f58` from `d076d911c` produced one session,
`session-000662c759508615-00`. The operator started on AC, unplugged
during the run and saw an automatic reboot before reconnecting. The
diagnostic uses elapsed time and does not wait for AC changes. The exit
log records 90.008 seconds across all three phases and a successful
worker return. No thermal or fan stop was reported. The v35 capture
does not timestamp charger changes, so treat this as mixed supply.

| Phase | Package mean | Active CPU0 | Observed package temperature |
| --- | ---: | ---: | ---: |
| Idle | 3.569 W | 1469 MHz | 58–63 °C |
| Load | 4.974 W | 1499 MHz | 58–61 °C |
| Recovery | 3.565 W | 1470 MHz | 57–60 °C |

Each 30-second phase had about 24 seconds of power coverage.
All seven supported idle counters stayed unchanged across 15 retained
readings. The measurements establish working telemetry. Repeat on
continuous AC before drawing workload comparisons or changing idle
policy. Archive replay matched. All 218 prior files were unchanged.
Offline USB checks found 325 files, 667 clusters and no errors.
The consumed selection was cleared and Ubuntu remained the default.

#### Repeat of the CPU baseline

The same installed release `c0567a16c37f6f58` completed all phases in
90.012 seconds in session `session-000662c7738a7297-00`. Ubuntu showed
AC online before and after the reboot. The v35 logs do not track the
charger continuously. The operator confirmed uninterrupted AC power.

| Phase | Package mean | Coverage | Active CPU0 | Package temperature |
| --- | ---: | ---: | ---: | ---: |
| Idle | 6.256 W | 21 s | 1420 MHz | 68 °C |
| Load | 7.483 W | 27 s | 1500 MHz | 68–72 °C |
| Recovery | 6.375 W | 26 s | 1428 MHz | 70–72 °C |

The load added 1.227 W over idle. Recovery averaged 0.119 W above idle.
The earlier mixed-supply capture started cooler with a faster fan.
These two runs do not isolate the effect of AC power. All seven idle
counters stayed unchanged across 16 retained readings. CPU0 recorded
2,064 matched HLT entries and returns in the idle window. That count
does not establish sleep duration. The other logical CPUs' states remain
unknown. Investigate wake sources and CPU activity before changing
idle policy. Archive replay matched. All 222 existing files were intact.
Offline USB inspection found 329 files and 672 clusters with no errors.
The request was consumed and cleared. Ubuntu remains the default.

### Wake-source and processor inventory objective

Continue PR #640 from `69b3ec397` with the same workspace, v35 workload
and power policy. Fetched main `5900c25cf` adds unrelated ext3 work.
Keep the tested baseline and its pins for this comparison. Ubuntu lists
four online logical CPUs on two cores. The saved APIC table has enabled
local APIC IDs 0, 2, 1, 3 and four disabled placeholders. The ordinary
kernel requests no Limine AP startup. Instrument the scheduler HLT return
site, x86 interrupt entry and retained CPU power checkpoints only in
the dedicated ELF. Check timer vs other vectors, firmware inventory and
the limits of CPU0-only observations in the trial collector. No AP launch,
MSR writes, idle hints or interrupt routing changes.

Build `build/air71-cpu-wake/srvros.elf` and `build/initramfs.tar`.
Stage with `tools/hardware_boot.py stage --laptop-probe-volume 6ADA-85BB --cpu-load-capture --air71-cpu-wake`.
The command line stays v35. Only the separate kernel records the legacy
IRQ slots and vector 255 at the exact HLT return address. Include
`cpu-wake:` and `cpu-inventory:` in the recorded expected receipts so
the collector requires wake evidence for each phase. A shared vector
does not identify an individual device. Do not infer the state of
unmanaged CPUs from enabled MADT entries. Keep AC connected throughout.

#### Native wake attribution

Release `3b75719021bcb0fd` (c78ebba88), session
`session-000662c7a96c8a2e-00`, completed all three 30-second phases.
The local APIC timer used vector 32 at a calibrated target of 100 Hz.
The firmware inventory matched enabled APIC IDs 0 through 3 and four
disabled placeholders. Only CPU0 was managed. No MP startup was requested
and the live states of the other logical processors remain unknown.

| Phase | Covered time | Timer wakes | Other recorded wakes | Package mean | Prior AC mean |
| --- | ---: | ---: | ---: | ---: | ---: |
| Idle | 24 s | 2361 | 0 | 6.413 W | 6.256 W |
| Load | 24 s | 0 | 0 | 7.609 W | 7.483 W |
| Recovery | 24 s | 2361 | 0 | 6.453 W | 6.375 W |

The idle and recovery windows each averaged 98.4 timer wakes per second.
Zero load wakes refers to HLT resumes only. All 5,826 wakes counted
through the last checkpoint were timer interrupts. The final scheduler
summary had 5,893 entries and returns, leaving 67 later entries outside
the vector trace. The seven deeper idle counters did not advance across
15 readings. Timer attribution alone cannot establish the reason for
zero residency. A useful next check is which deadlines require the
periodic tick and which interrupts actually make work runnable.

Archive replay matched. The 226 prior files were unchanged. Offline
checks found 333 files, 677 clusters and no allocation errors. The used
request was cleared and Ubuntu remained the default.

### Timer deadline investigation

Continue the isolated PR #640 diagnostic at `c1f864186` after inspecting
main `de38b2f4e` (unrelated ext3 work). The v35 worker itself calls
`srv_sleep_ticks(1)` between sensor checks outside load. Observe the
existing HLT timer path, timeout scan, sleep predicate and network tick
in the separate kernel. Compare actual deadline pressure with a model
that excludes only one-tick sleep calls. Keep the 100 Hz timer, time
accounting, preemption, workload and original USB image contents intact.
The checkpoint is an attributed per-phase measurement before considering
any one-shot timer or workload experiment.

Build and stage as for wake attribution. Add `cpu-tick:` to the expected
receipts as well as `cpu-wake:`. Every IRQ0 return from idle must fall
into exactly one of four buckets at each retained checkpoint.

- Veto covers ready threads, active I/O or network processing. The reason
  counts overlap. A ready thread may still be excluded by an I/O gate.
- Other due includes simultaneous waits and overdue one-tick sleeps.
- Sleep only means only on-time one-tick sleep calls expired.
- Clear means no observed deadline or veto required immediate service.

The long subsets of clear and sleep only indicate no other known wait
deadline within the next three ticks. A five-tick interval from the
preceding tick is a comparison horizon, not a scheduling guarantee.
Account for the 24-bit reference clock extension, latency sampling,
preemption quantum, driver polling and interrupt races before suppressing
any ticks. No timer programming changes are part of this trial.

#### Native deadline attribution

Release `ec3991355e0de450` (16dec4a10) completed all three phases in
session `session-000662c7feb7fd53-00`. The last retained checkpoint
classified all 5,878 IRQ0 HLT returns as other due. No clear, sleep-only
or veto cases appeared. This includes simultaneous or overdue waits.
These buckets do not identify individual owners.

| Phase | Coverage | Timer HLT returns | Other due | Package mean |
| --- | ---: | ---: | ---: | ---: |
| Idle | 24 s | 2,385 | 2,385 | 5.980 W |
| Load | 24 s | 0 | 0 | 7.173 W |
| Recovery | 24 s | 2,384 | 2,384 | 6.076 W |

All seven deeper idle counters again showed zero residency in the
covered intervals. No ticks were suppressed. The worker snapshots
bracketing idle (2.017–32.009 s) show xhci-hid timeouts rising from
65 to 3,065 and usb-hotplug from 0 to 596. During recovery (62.018–92.018 s)
xhci-hid rose from 4,568 to 7,565. The xHCI polling worker requests a
one-tick deadline and also drains transfer completions. Hotplug requests
five ticks. These counts strongly implicate input polling but do not
prove that every wake serviced USB or that a poll was empty. Next measure
deadline ownership, empty passes, events, transfers and key repeat before
considering longer waits. Retain input and storage completion coverage.

Archive replay matched. The 230 prior files were unchanged. Offline
inspection reported 337 files and 682 clusters with no errors. The used
request was cleared and Ubuntu remains the default.

#### USB polling attribution objective

On the same v35 wake image path, measure the xHCI worker deadline at
CPU0 timer returns and count worker passes with no events or observed
maintenance. Compare HID, trackpad, storage, hub and key repeat work
over idle, load and recovery. Limit scheduler and xHCI instrumentation
to the Air7,1 wake build. Preserve all timer, USB, power and input
policies and the matched userspace. Require a new cpu-usb receipt for
this trial only. No changes to the shared USB Wi-Fi paths or other units.

Use the previous wake build and staging commands. Add `cpu-usb:` to
the existing wake and tick receipts. The v1 row follows each retained
power sample index. Counters are cumulative, with phase deltas computed
between the same in-phase samples as the timer diagnostic.

- Due counts IRQ0 idle returns with the xHCI worker deadline expired.
  Alone excludes any other due wait and all vetoes. With sleep permits
  only simultaneous on-time one-tick sleep calls and no veto.
- Passes count completed worker turns independently of IRQ0. Quiet
  excludes ring events, new HID or pad submissions, hub status requests,
  armed repeats, observed disconnects and guarded service activity
  (network, synchronous users, storage owner, pending command or stop).
- HID, pad, tracked storage and hub are matched transfer paths, including
  failures. Repeat due counts advances of the repeat deadline. None of
  these guarantees visible input. Other consumers can also drain events.

Keep AC connected and leave input untouched for all three 30-second
phases. Compare quiet turns and isolated deadlines as separate bounds.
Neither proves a particular timer interrupt was dispensable. A device
can need prompt service even after many quiet turns.

Host coverage uses `test-xhci` plus the same host compile and link
command with `tools/test_air71_usb_poll.c` as the translation unit in
place of `tools/test_xhci.c`, a separate output binary and no arguments.
The diagnostic fixture includes the original MMIO model. Run the
scheduler fixture with `-DSRVROS_AIR71_CPU_WAKE` and the CPU load
parser tests as for the previous trial.

#### Native USB polling attribution

Release `a681ac7abcace667` (f67ee3f52) completed three 30-second phases
in `session-000662c848a0e77e-00`. Each row covers about 24 seconds
between the first and last retained samples in that phase.

| Phase | Passes | Hub requests | Hub transfers | Tracked storage | USB due at IRQ0 HLT return | With sleep only | Package mean |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Idle | 2400 | 2390 | 2386 | 2 | 2383 | 2262 | 5.969 W |
| Load | 1200 | 1162 | 1037 | 38 | 0 | 0 | 7.207 W |
| Recovery | 2400 | 2388 | 2384 | 2 | 2384 | 2261 | 6.088 W |

No quiet passes, HID or pad transfers, input submissions or armed
repeats appeared in these intervals. All seven deep residency counters
remained zero. Every observed IRQ0 idle return had a USB deadline due.
None had USB alone. In 4523 of 4767 cases only on-time one-tick sleeps
coincided with USB. Load kept CPU0 out of HLT while polling continued.

The driver rotates through ports and queues a status request on each
eligible worker turn. The receipts measure activity, not actual port
changes. Next distinguish unchanged replies from hotplug, errors and
pending requests. Test a bounded hub cadence independently of HID and
storage service. Reducing hub traffic alone leaves both the one-tick
worker deadline and the workload's short sleeps in place.

Both archives replayed identically. All 234 prior files were unchanged.
Offline checks passed for 341 files and 687 clusters. The used request
was cleared and the service verified recovery and Ubuntu as default.

#### Internal hub cadence objective

Continue #640 on the pinned Air7,1 branch. Main 6fd6a369d adds unrelated
ext3 work. Limit this experiment to the wake diagnostic, xHCI status
requests and CPU receipts. Linux reports 0a5c:4500 on root port 3 with
three ports. The prior native boot confirms the topology. Input is on
root port 5 and the workspace is directly connected on USB 3. Compare
the original idle and load cadence with a five-tick recovery interval.
Retain worker timing, timeouts, hotplug and completion handling. Keep
other machines, production builds and Wi-Fi support unchanged.

Use the same v35 staging command and add `cpu-hub:` to the USB trial
receipts. During the first 60 seconds of capture, observe the original
cadence. After observing all three ports, space new asynchronous worker
requests by at least five 100 Hz ticks until capture ends or 95 seconds
elapse. This normally scans three ports in about 150 ms. The first
reply per port seeds its history. Compare subsequent full 32-bit
status words against the last reply for that port. Count connection
bit transitions separately. Count replies carrying change flags even
when those flags stay set. A changed word, error or timeout disables
the slowdown for the rest of capture. Pending insertion bypasses it.

Each retained row includes cumulative requests, requests under the
slower policy, deferred opportunities, valid replies, changed words,
connection transitions, flagged replies, failed completions and timeouts.
The port mask and three latest words follow. Replies include other
event consumers, unlike worker-only USB receipts. Accept a comparison
only with stable status and a measured lower recovery request rate.
Idle and post-load recovery differ thermally. This comparison cannot
establish energy savings or justify skipping the worker deadline.

Leave the charger and workspace attached, lid open, with no input or
device changes during the 90-second unattended diagnostic. Use the
existing USB host fixture and the ordinary xHCI integration lifecycle
check for removal, transfer errors and timeout containment.

#### Native internal hub comparison

Release `8625360ae99ecddb` (548f8be60) completed the three 30-second
phases in `session-000662c89702443a-00`. The retained intervals each
cover about 24 seconds. All three ports ended at 0x0103. Across 5,026
retained replies there were no observed status changes, connection
transitions, change flags, failed completions or timeouts. The final
checkpoint had one more request than reply, consistent with an
asynchronous transaction still in flight.

| Phase | Requests | Requests/s | Quiet turns / passes | IRQ0 idle returns | Package mean |
| --- | ---: | ---: | ---: | ---: | ---: |
| Idle | 2390 | 99.6 | 0 / 2400 | 2383 | 5.984 W |
| Load | 1162 | 48.4 | 0 / 1200 | 0 | 7.213 W |
| Recovery | 480 | 20.0 | 1431 / 2400 | 2382 | 6.097 W |

All 480 recovery requests used the slower policy. The driver deferred
1,908 opportunities. Compared with the prior recovery window (2,388
requests, 2,384 idle timer returns and 6.088 W), hub traffic fell about
80% while timer returns barely moved. No deep residency or power saving
was demonstrated. No physical hotplug or input latency test was performed.

USB was due on every recovery timer return, never alone. On 2,270 returns
only short sleeps coincided with it. Next isolate the workload's one-tick
sleep and model longer worker deadlines with explicit bounds for input,
repeat and pending transfers before suppressing ticks.

Both archives replayed identically. All 238 prior files were unchanged.
Offline checks passed for 345 files and 692 clusters. The service cleared
the used request and verified recovery and Ubuntu as default.

#### Isolating idle waits

Continue #640 on the pinned Air7,1 branch. Main cf5e97b5e adds unrelated
ext3 metadata work. Compare original idle with longer recovery waits
in the diagnostic kernel and an explicit threadstress capture mode.
Measure requested sleeps, scheduler deadlines, USB intervals and the
existing hub counters. Keep the periodic timer, normal applications,
ordinary CPU workload, firmware and service permissions unchanged.

Build the wake ELF and matched threadstress in both initramfs and
its embedded exFAT volume. The wake kernel passes `--air71-idle-waits`
to threadstress. Ordinary `--cpu-load-capture` retains its original
one-tick sleeps. Use the existing v35 wake staging and collection flow
with `cpu-sleeps:` and `cpu-waits:` added to the hub run's receipts.

The diagnostic sleeps one tick during idle and five during recovery.
Load work, clock and sensor checks and the three 30-second phases stay
in place. The sleep receipt counts completed calls by phase. At each
power checkpoint the wait row counts system-wide one-tick sleep blocks,
those due on IRQ0 idle returns, two-tick USB waits requested, and their
on-time, late and early returns. A snapshot can straddle one worker wait.

After a quiet pass under the reduced internal hub cadence, the worker
can request two ticks if the next hub check allows it. Pending control
or bulk transfers, contacts, key repeat, network or synchronous work
keep the short interval. Storage callers retain their independent
one-tick recheck. Newly arriving input could wait one extra tick plus
scheduling latency. Do not infer desktop latency from an unattended run.

Use the same AC-only, no-input procedure as the hub trial. Compare
recovery against that trial as well as the current idle window. Report
worker passes, quiet turns, timer deadlines and power separately.
The two recovery changes can interact. No periodic interrupts are
suppressed. Clear classifications are candidates for further analysis.

#### Native idle wait comparison

Release `9a1e40decc0f2fb3` (5a67ae92a) completed all three 30-second
phases in `session-000662cafa22bf71-00`. The workload completed 3,000
one-tick sleeps in idle and 601 five-tick sleeps in recovery. The rows
below cover about 24 seconds per phase. Sleep blocks are system-wide.

| Phase | One-tick blocks | USB passes | IRQ0 idle returns | Clear | Package mean |
| --- | ---: | ---: | ---: | ---: | ---: |
| Idle | 2413 | 2400 | 2383 | 0 | 3.554 W |
| Load | 0 | 1200 | 0 | 0 | 4.854 W |
| Recovery | 0 | 1921 | 2383 | 278 | 3.557 W |

All 478 extended worker waits in recovery returned on the requested
tick. No hub change, timeout or transfer error appeared in the hub
receipts. The prior hub-only recovery had 2,400 passes, 2,382 returns
and zero clear. USB was still due on 1,907 returns, alone on 1,519.
Of 2,383 returns, 278 (11.7%) had no observed due deadline or veto.
None met the long-gap threshold. The timer remained periodic and all
seven deep residency counters stayed zero. This unattended run did
not measure physical input latency.

Power was lower than the previous run even during baseline idle
(3.554 versus 5.984 W). The last logged recovery package temperature
was 52 versus 63 degrees C. No causal power saving can be assigned to
the changed waits. Next measure the exact distance to the next deadline
and cross-check predicted wake times against actual interrupts before
changing timer programming.

Both archives replayed identically and all 242 prior files were
unchanged. Offline checks passed for 349 files and 697 clusters.
The service cleared the used request and verified Ubuntu and recovery.

#### Idle deadline forecast objective

Continue #640 on the same Air7,1 CPU wake branch and matched userspace.
Main b7d1f9cfd adds unrelated ext4 work. Use the existing scheduler scan
and PIT reference sample to measure the nearest future deadline at
clear idle returns. Validate predictions against actual timer returns,
wait expiry and elapsed reference time. Limit changes to the diagnostic
ELF, receipts, collector and tests. No interrupt suppression, timer
programming, USB policy or application changes.

Use the previous v35 idle wait procedure and add `cpu-forecast:` to the
required receipts. Leave the charger and workspace connected and avoid
input for all three 30-second phases. The wake kernel now also builds
the PIT translation unit to reuse the existing latency timestamp.

For every clear IRQ0 idle return, measure from that tick to the earliest
future blocked deadline. Distances are in scheduler ticks, one less
than the interval from the preceding tick. A gap of one means that the
next tick is needed. Count gaps 1 through 5 individually, larger gaps
together, missing deadlines separately and retain the exact maximum.
Keep one prediction across intermediate clear ticks. Resolve it when
the same thread identity reaches the scheduler timeout path on the
target tick. Count other interrupts or non-idle returns, service vetoes,
changed waits and late ticks separately. A checkpoint may straddle a
prediction. No thread pointers are retained.

The v1 row contains the seven gap counts and peak, issued, matched,
interrupted, busy, changed, late, timed matches, total absolute error
in microseconds, peak early and late error and errors over 1 ms.
The last threshold describes the error distribution. It is not an
acceptance limit. Peaks are cumulative. Compare elapsed PM reference
time with 10,000 us per tick only for matches. Reconcile gap counts
against the previous clear and long-clear classifications. A timed
comparison needs at least one timed match. Even exact matches with
periodic interrupts cannot establish safe suppression or wake latency
under one-shot hardware.

#### Native forecast validation

Release `6154c8485b8f9ac8` (c92594af6) completed the three 30-second
phases in `session-000662cb3899f450-00`. All 363 retained forecasts
matched the expected thread expiry on the next tick. None were
interrupted, busy, changed, late or pending. Reference intervals were
9,999 or 10,000 us, with 95 us total absolute error (0.26 us mean).
The peak was 1 us early. This measures periodic IRQ-to-IRQ spacing.

The first recovery checkpoint already included 97 forecasts. Between
the first and last recovery checkpoints (24 seconds), 266 of 2,362
IRQ0 idle returns were clear (11.3%, previously 278 of 2,383). All
266 matched. All 477 extended worker waits returned on time. The hub
reported no changes, errors or timeouts. Idle, load and recovery package
means were 6.035, 7.347 and 6.194 W. All seven deeper residency counters
remained zero. No ticks were suppressed.

A clear tick was already delivered when the prediction began. The next
test should predict before HLT whether a two-tick interval is possible,
then check the intermediate tick and actual expiry under periodic IRQ0.
This run alone does not validate skipping the intermediate interrupt.

Both archives replayed identically. All 246 prior files were unchanged.
Offline inspection passed for 353 files and 702 clusters. The service
cleared the used request and verified recovery and Ubuntu as default.

#### Pre-idle two-tick objective

Continue #640 with the same Air7,1 diagnostic workload and USB policy.
Main b43929236 adds unrelated ext4 work. Predict two-tick deadlines
before HLT in the diagnostic scheduler. Compare against the intervening
interrupt, scheduler activity and actual expiry. Measure tick spacing
and remaining time at idle entry separately. Keep IRQ0 periodic, preserve
the STI shadow and make no changes to production idle or timer setup.

Use the same v35 wake staging, matched idle-waits userspace and AC-only
90-second procedure. Add `cpu-preidle:` to the forecast receipts. The
unchanged 100 Hz interrupt lets us check each intermediate tick.

After readiness checks and before the original STI/HLT sequence, the
diagnostic scans for a nearest blocked deadline exactly two ticks away.
It rejects ready peers and active I/O, saves the waiter's lifetime ID
and reads the reference clock once per new candidate. The first IRQ0
must be a clear HLT return with that waiter still nearest. The scheduler
must re-enter idle without switching threads and independently confirm
the same deadline and identity. The second IRQ0 must return from HLT
and expire that wait. A competing interrupt, context switch, service
veto, change or unexpected tick ends the prediction.

The v1 counts are issued, clear intermediate ticks, confirmed re-entries,
matches, interrupt cancellations, switches, vetoes, changes, unexpected
ticks, timed matches, sum and peak absolute two-tick timing error,
sum, minimum and maximum remaining time and counts below 20 and 19 ms.
All times are in microseconds. Extrema cover the whole retained capture.
A snapshot can straddle one prediction. Compare the two-tick reference
span with 20,000 us separately from the shorter entry-to-expiry budget.
A timed comparison records evidence, not permission to sleep for a
fixed 20 ms from entry. No interrupt is skipped and the measured budget
includes intermediate interrupt handling and a second idle entry.

#### Native pre-idle validation

Release `bfb90f9c4afa7005` (8717a3132) completed all three phases in
`session-000662cb6bdc921c-00`. All 354 retained two-tick predictions
had a clear intermediate return, re-entered idle and matched the same
worker's expiry. None were cancelled or pending. The independent
post-interrupt forecast also matched 354 times. Absolute two-tick
spacing error totaled 136 us with a 1 us maximum.

From the entry sample to the target IRQ, the measured interval averaged
19,943.55 us (range 19,639–19,974 us). A fixed 20 ms delay beginning
at that sample would have overshot all 354 observed targets by 26–361 us.
Keep the original absolute tick deadline. Next validate the remaining
interval including timer programming overhead and a guard for short
budgets before considering suppression. These observations include
the intermediate IRQ and a second HLT, with no actual tick skipped.

Within the 24-second recovery window, 256 of 2,362 IRQ0 idle returns
were clear (10.8%). The worker requested 477 longer waits, with 476
on-time returns, none early or late and one outstanding at the last
checkpoint. All 4,984 retained hub replies were stable and error free.
Package means were 6.054, 7.375 and 6.215 W for idle, load and recovery.
All seven deeper residency counters remained zero.

Both archives replayed identically and all 250 prior files were
unchanged. Offline checks passed for 357 files and 707 clusters.
The service cleared the used ticket and verified recovery and Ubuntu
as default.

#### Deadline programming objective

Continue #640 with the same v35 Air7,1 wake diagnostic. Main f705df140
adds unrelated ext4 journal work. Exercise calibrated local APIC initial
counts only inside the existing masked startup calibration window. Check
absolute deadlines, programming cost and refusal paths, then verify
ordinary periodic service. During pre-idle validation project counts
without touching the running timer. No suppression or production policy
changes. Retain the previous workload, USB guards and reference clock.

Use the preceding AC-only v35 wake procedure with `cpu-program:` and
`cpu-plan:` added to expected receipts. The diagnostic includes its
own lapic.c. During existing vector 32 calibration, after measuring
counts per 10 ms and before starting periodic IRQs, it checks masked
one-shot mode and divide-by-16. Two ineligible requests (expired and
499 us left) must refuse. Eight 20 ms absolute targets have setup delays
of 25 to 3,200 us. Compute the remaining count with a 200 us lead and
round down. Cost brackets conversion, initial-count write, initial and
current readback with the PM reference. Poll for zero without halting.
The deadline and independent spin cap bound the loop. Abort on mismatch,
cost above 50 us or observed lead outside 50–250 us. Always proceed to
standard periodic initialization. Verify mode, count, divisor, progress
and later live timer readiness. These are trial bounds only.

The programming receipt gives calibrated period counts, refusal, write
and expiry totals, summed and maximum cost, min/max lead (all times in
us), fault, periodic setup and final readiness. Faults 1–9 denote
configuration, refusal test, delay/configuration, invalid budget,
count readback, reference regression, cost, deadline/timeout and lead.
Run tools/test_air71_timer.c with the LAPIC snapshot include paths,
function/data sections and linker garbage collection. Exercise clock,
register, timing and fallback failures before the exact EFI rehearsal.

At each live two-tick prediction, compute a count against the original
absolute target. Charge 50 us and round the projected duration up.
Compare that estimate with observed expiry only for timed matches.
The plan rows retain admitted, fallback, checked, unsafe and min/max
positive margins in us. Failed startup checks disable projections.
The live timer keeps running at 100 Hz. Masked countdown costs exclude
interrupt delivery, changing timer mode and subsequent periodic rearm.
No evidence from this test alone qualifies live tick suppression.

#### Native deadline programming validation

Release `c6277ca612c2b761` (191af207a) completed the three 30-second
phases in `session-000662cbb885deb5-00`. CPU0 calibrated at 62,499
counts per 10 ms. Both expired and short-budget requests refused before
writing. All eight masked countdowns expired 199–200 us ahead of their
absolute targets. Programming and readback totaled 5 us with a 1 us
peak at microsecond resolution. Periodic setup and final readiness
passed. The exact EFI rehearsal had instead recorded a 196 us first
attempt, cost fault 7 and successful periodic fallback.

All 571 retained pre-idle candidates passed both HLT checks and matched
the expected expiry. Entry-to-expiry budgets ranged from 19,750 to
19,973 us. After charging 50 us for programming, all 571 projections
had 149–150 us left before the observed target. No fallback or unsafe
projection occurred. IRQ0 remained periodic. Interrupt delivery latency,
mode switching and rearm overhead remain unmeasured. Next test a
bounded delivered one-shot with periodic restoration and an independent
timeout before considering skipped ticks.

The 24-second recovery window had 470 clear returns out of 2,362
(19.9%, previously 10.8%). All 476 extended USB waits returned on time.
The hub recorded 5,028 stable replies without errors. Package means
were 3.559, 4.899 and 3.560 W. The lower baseline and unchanged zero
deep residency preclude attributing a power saving to the projections.

Both archives replayed identically and all 254 prior files were
unchanged. Offline inspection passed for 361 files and 712 clusters.
The service cleared the used request and verified Ubuntu and recovery.

#### One-shot interrupt delivery objective

Continue #640 from ad1e79988 on the same v35 Air7,1 CPU wake kernel.
Main f705df140 remains the integration baseline. Replace one upcoming
periodic interrupt during startup after the five-tick check. Require
calibration, masked programming qualification and a quiet vector 32.
Validate delivery, restore periodic operation and check subsequent
interrupts before I/O service admission. Use independent reference and
iteration limits, retain the workload and avoid tick suppression.

The Air7,1 CPU wake capture alone tries one unmasked countdown with
5–10 ms left in the current tick. It subtracts 200 µs and verifies the
count, vector and pending state before enabling interrupts. The handler
checks vector 32 in service, a zero countdown and the next tick number,
then restores the calibrated periodic timer before EOI. Both programming
and restoration have a 50 µs limit. Delivery must precede the original
expiry by 50–250 µs. All three subsequent intervals must be 9–11 ms.

The bootstrap thread polls with interrupts enabled for at most 12 ms
for delivery and 45 ms for periodic progress, each capped at one million
iterations. Missing delivery triggers periodic restoration. Failure to
verify progress triggers another restore attempt and unattended reset.
A refused or failed probe cannot pass collection even if capture proceeds.

The required cpu-delivery v1 fields are count, remaining budget, arm cost,
delivery flag, elapsed time, restoration cost, periodic readback, subsequent
tick count, first and last periodic intervals, and fault. Times are µs.
Faults 1–9 denote qualification, remaining budget, programming, timeout,
interrupt identity, arrival time, restoration, periodic interval and lost
progress respectively. The fake-register test in tools/test_air71_delivery.c
covers these paths including loss of the reference clock.

Keep AC and the workspace USB connected and the lid open for the same
unattended 30 s idle, 30 s load and 30 s recovery capture. No tick is
skipped. This test cannot establish a tickless power saving.

#### One-shot interrupt delivery result

Release ac3b0a24cd77fbc9 (0e30c5d0a), session-000662cc10faa99e-00,
passed the single startup substitution and all three 30-second phases.
All eight masked probes expired. Programming the live count of 61,123
took 1 µs. Vector 32 arrived after 9,781 of the remaining 9,980 µs,
199 µs ahead of the original expiry. Periodic restoration took 1 µs.
All three subsequent intervals passed, with first and last intervals
of 10,001 and 10,000 µs. The periodic timer was still running at capture.

All 382 recovery predictions matched, with 149–152 µs of projected
margin. The window counted 478 extended USB waits started and 477
on-time returns, with no early or late returns recorded. Package means
were 3.557, 4.867 and 3.559 W. The startup poll did not exercise HLT
on a one-shot timer or suppress any ticks.

Both archives replayed identically. All 258 prior files were unchanged.
Offline inspection passed for 365 files and 717 clusters. The service
cleared the used request and verified Ubuntu default and recovery.

#### Guarded one-shot HLT objective

Continue #640 from 983d9151b with unchanged pins. Inspected main
3ecd8488b and active device scopes. Limit changes to the Air7,1 CPU
wake image, its x86 interrupt observations, host fixtures and collector.
Qualify an independent RTC update interrupt on IRQ8 before replacing
the startup spin with one HLT. Require the saved kernel return address
at the instruction after HLT, restore the RTC and masked route, and
preserve periodic recovery and the 90-second workload. No tick skipping.

The diagnostic checks for a valid RTC, no competing IRQ enable or SET
bits, a masked PIC line, an unused masked GSI 8 and quiet vector 40.
With the periodic LAPIC still running, it temporarily enables only RTC
update-ended interrupts. Require two IRQ8 deliveries with IRQF and UF
set, 990–1010 ms apart, within 2.2 s or 30 million polls. Enter the
test within 15 ms of the second edge after observing a fresh timer tick.
No clock, rate or alarm values are programmed.

The test executes STI, HLT, CLI once. The first saved kernel interrupt
frame must name vector 32 and the CLI address. Require the prior delivery
checks and return within 500 µs of the handler timestamp. A missing local
interrupt should wake on the next RTC update (about one second). Any
other wake fails the test and an outstanding countdown is replaced with
periodic mode. If both interrupts fail, HLT has no software timeout.
Restore register B, acknowledge RTC status, mask and restore the route,
and remove the handler. Unverified cleanup or loss of periodic progress
requires a reset. The temporary source is gone before the workload.

The cpu-halt v1 fields are RTC edges, edge interval and age in µs, entry,
first vector, exact resume flag, elapsed µs through return, invalid IRQ,
cleanup and fault. Faults 1–6 indicate masked calibration, guard setup,
qualification, wrong wake or return timing, cleanup and skipped entry.
The collector also requires cpu-delivery and cpu-program to pass.
The usual unattended AC and USB procedure applies. If startup stays
stuck for a minute, photograph the screen and restart into Ubuntu.

#### Guarded one-shot HLT result

Release 23e2b689ecb9dfd1 (7192d9b8a), session-000662cc3d5d7a49-00,
passed one guarded startup HLT. The two RTC updates were 1,000,095 µs
apart and the second was 8,093 µs old at qualification. Vector 32 woke
the kernel at the exact post-HLT address. The handler timestamp was
9,786 µs into a 9,983 µs budget and execution returned at 9,820 µs.
Programming took 1 µs and periodic restoration took 2 µs. All three
follow-up ticks and RTC cleanup passed. The RTC fallback did not fire
during HLT. Its missing-timer path remains simulated only.

All three 30-second phases completed. The full projection checked 344
deadlines with 149–151 µs margin. The recovery comparison matched 316
of 316 predictions. Of 519 extended waits started in that window, 518
returns were recorded on time and none early or late. Package means
were 6.657, 7.798 and 6.599 W over 20, 28 and 28 seconds. The first idle
sample was already 78 °C versus 54 °C on the previous run. Both the
starting temperature and sample windows differed. No power saving or
causal attribution follows from this single substitution.

Both archives replayed identically. All 262 prior files were unchanged.
Offline inspection passed for 369 files and 722 clusters. The service
cleared the used request and verified Ubuntu default and recovery.

#### Single skipped tick objective

Continue #640 from b0fd82cbd on main baseline 3ecd8488b with the same
pins. PR #652 also touches scheduler.c and tools/test_io_scheduler.c.
Keep the Air7,1 scheduler changes in an isolated diagnostic include and
a separate fixture. Qualify one bootstrap quantum with an explicit
two-tick xHCI wait, RTC backup and no intervening deadline. Replace the
pair with one interrupt. Verify elapsed time, logical ticks, quantum,
actual USB wake and periodic restoration. Limit this to v35 CPU wake.

The second valid RTC update requests a single two-tick timeout from
the startup USB polling worker. Do not change a wait already in progress.
The request expires after qualification. Require a fresh bootstrap
quantum, no runnable non-idle peer, no earlier deadline, the blocked USB
owner at start+2 and a 19–20 ms remaining budget. The wider 25 ms RTC
age limit accommodates one two-tick scheduling turn. Keep the previous
RTC identity, cadence, HLT resume, programming and cleanup checks.

Vector 32 must arrive 50–250 µs early. Wait for the second boundary
with interrupts masked for up to 50,000 polls and permit at most 50 µs
of overshoot. Only a verified wake credits the omitted quantum step and
one extra logical timer tick. Measure rearm from the aligned boundary.
The usual EOI, expiry scan, sample and preemption run once. Check the
USB thread identity and timeout counter on return. Require the third
subsequent periodic interrupt at start+5. A failed or skipped attempt
cannot pass collection even if the periodic workload completes.

The cpu-pair v1 fields are start tick, USB target, extra credit, aligned
elapsed µs, actual USB wake tick, scheduler sample and preemption deltas,
verified expiry and third follow-up tick. The collector selects paired
timing only for this receipt in the run record. Replay of the prior
single-tick capture retains its original limits. No recurring suppression
is enabled. The unattended AC, USB and 90-second procedure is unchanged.

#### Single skipped tick result

Release 5121820425b8cc4a (7dc937e48), session-000662cca31c02d0-00,
passed the guarded startup pair. From logical tick 170 the CPU woke on
vector 32 after 19,772 µs. The handler aligned to the 19,968 µs deadline
before crediting one omitted tick. The USB owner resumed by timeout at
tick 172 with one scheduler sample and one preemption. Programming and
periodic restoration each took 1 µs. The third periodic follow-up was
tick 175. Both RTC qualification and cleanup passed.

All three 30-second phases completed. Package temperatures ranged from
59 to 65 °C. Package means were 5.989, 7.191 and 6.093 W over 21, 27 and
26 seconds. All 498 extended recovery waits returned on time and all 496
recovery predictions matched. The full projection checked 562 deadlines
with 149–152 µs margin. Only the startup pair suppressed a physical tick.
The workload retained periodic timing and cannot establish power savings.

Both archives replayed identically. All 266 prior files were unchanged.
Offline inspection passed for 373 files and 727 clusters. The service
cleared the used request and verified Ubuntu default and recovery.

#### Repeated idle suppression objective

Continue #640 from 5a2991a9d, unchanged pins, inspected main bc3ecb7f0.
Keep #652 scheduler overlap confined to Air7,1 diagnostic hooks. Use
four recovery windows with periodic timing bracketing two guarded
suppression windows. Measure physical timer interrupts, HLT wakeups,
logical ticks and package energy. Require fresh RTC backup, verified
startup pair, no earlier deadlines, actual expiry and periodic readback.
Keep ordinary kernels and the workload unchanged.

The Air7,1 CPU wake diagnostic retains the startup pair. After 60 s
the power worker checks its result and reacquires the RTC update guard.
Sample five boundaries at or just after 63, 69, 75, 81 and 87 s from
capture start. Require all five to fall within recovery. The outer
intervals use periodic timing. Only the middle two permit suppression,
for at most 12 seconds or 512 attempts. All four share the same worker
cadence and RTC traffic. Capture stop restores the original RTC state.

Before HLT require a fresh idle quantum, no other runnable thread or I/O
owner, an identified nearest timeout exactly two ticks away, at least
8 ms left in the current tick, two recent RTC edges, a quiet vector
and a verified periodic timer. Keep at least 50 ms clear of the next
nominal RTC edge. On wake require the idle HLT return address, the
expired local timer, 50–250 µs lead, alignment to the second boundary
within 50 µs, and the original thread's actual timeout. Restore periodic
timing before EOI and verify a subsequent 9–11 ms tick before another
attempt. An unexpected wake or failed attempt disables further skips.
An unverified timer restore after retry or failed guard cleanup resets
the machine. Simultaneous loss of both wake sources can still hang HLT.

The cpu-repeat v1 fields are boundary count, attempts, skipped ticks,
verified expiries, RTC edges, maximum arm, rearm and alignment costs
in µs, cleanup and fault. Faults 1–9 cover startup, guard, programming,
wake identity or timing, alignment, restoration, next tick, expiry and
incomplete cleanup state. Each cpu-window record retains time in µs,
raw package energy, logical ticks, timer IRQs, total and timer HLT wakes,
skipped ticks, expiries and RTC edges. Compare duration-weighted IRQ
and wake rates and package mW using unsigned 32-bit energy deltas at
2^-14 J per unit. A timing pass requires skips in both middle windows
and none outside. Power savings require separate interpretation.

Keep AC and the workspace USB attached, lid open, no input during the
usual 90-second workload. Photograph a stuck screen and restart into
Ubuntu if startup stalls for a minute or the workload stops progressing.

#### Repeated idle suppression result

Release 5d43a5cb1ece6f14 (7b8492121), session-000662cd94e93589-00,
completed all three 30-second phases. All 119 repeated attempts skipped
one physical interrupt each and verified the original timeout owner.
Maximum programming and restoration costs were 2 and 1 µs. No alignment
overshoot was measured. Periodic recovery and RTC cleanup passed.

| Recovery window | Logical ticks | Timer IRQs | HLT wakes | Skips | Package mW |
|---|---:|---:|---:|---:|---:|
| Periodic 1 | 600 | 600 | 600 | 0 | 6015.6 |
| Paired 1 | 600 | 540 | 533 | 60 | 6022.7 |
| Paired 2 | 600 | 541 | 534 | 59 | 6020.0 |
| Periodic 2 | 600 | 600 | 600 | 0 | 6007.1 |

Each window covered about six seconds with six RTC edges. Timer IRQs
fell from 100.002 to 90.085/s and HLT wakes from 100.002 to 88.918/s.
Package means were 6.011 W periodic and 6.021 W paired. This short run
shows no measurable saving. Recovery temperatures were 61–62 °C and
all seven measured deeper residency ratios remained zero. Four of 312
separate periodic recovery predictions were interrupted. The other 308
matched. The last retained USB checkpoint had 593 extended waits and
593 on-time returns with no early or late returns.

Both archives replayed identically. All 270 prior files were unchanged.
Offline inspection passed for 377 files and 732 clusters. The service
cleared the used request and verified Ubuntu default and recovery.

#### CPU0 MONITOR/MWAIT and inactive processor investigation

Continue #640 from 18a241b07, inspected main 87056bfbc and #652. Keep
the same pins. Use the explicit C3 capture profile with the Air7,1 kernel
and this USB only. Touch the diagnostic timer, scheduler and power capture,
staging, service and evidence checks. Require shallow wake proof before
32 CPU0 C3 requests. Compare core and package counters with Ubuntu.
No MP request, AP startup, IPIs, policy writes or inferred remote state.

Ubuntu identifies a 0x306d4 i5-5250U. Linux CPU 0/2 share physical
core 0 (APIC 0/1), CPU 1/3 share core 1 (APIC 2/3). intel_idle exposes
MWAIT 0x00 for C1 and 0x10 for C3. A 15-second sysfs sample recorded
853, 3227, 1196 and 247 C3 uses respectively. These are driver statistics,
not hardware package residency. The previous native audit reported
CPUID.5 64/64/3/0x11142120, E2 0x408 and zero deeper residency.

Use --cpu-load-capture --air71-cpu-wake --mwait-deep-test with volume
6ADA-85BB. The service adds only ram-usb-v1-mwait-c3-laptop-probe-6ada85bb.
The explicit CPU0 trial retains the guarded startup pair. It disables
repeated suppression during measurement. Require exact Broadwell identity,
valid topology, masked interrupt break, ARAT, periodic timer progress,
the prior pair checks and independent RTC backup. The power worker checks
the RTC and firmware near 3, 5 and 7 seconds. First request 32 C1 waits,
then require 32 subsequent HLT entries, advancing ticks and no fault
before requesting 32 C3 waits. Require another 32 HLT entries. The 20 ms
wait limit is evaluated on return. Simultaneous loss of both wake sources
can still hang the test. No CPU power-policy writes are made.

cpu-air71-mwait v1 retains stage, fault, RTC count, epoch, C1 attempts,
returns, fallback HLT count, peak µs, first and last tick and C1 fault.
cpu-mwait v2 and cpu-mwait-deep retain C3 execution and per-wait TSC,
core and package counters. Zero residency is a valid measurement. Only
the bootstrap processor is managed. A missing MP request gives no evidence
of remote live state. In the Air6,1 comparison, coordinated waits enabled
core C3 while package C3 stayed zero. This motivates independent tests
of the sibling and package hypotheses here, without transferring that
unit's acceptance or its Haswell-specific AP ownership code.

Keep AC and workspace USB connected, lid open, no input during the same
90-second test. Photograph any halt and restart into Ubuntu if necessary.

#### CPU0 MONITOR/MWAIT result

Release 296b564a9afe70fc (301a57ce2), session-000662cdfa739e66-00,
completed the 90-second capture. All 32 C1 requests and 32 C3 requests
returned, with maximum masked waits of 9,952 and 9,949 µs respectively.
Both stages recorded 32 subsequent HLT entries, advancing ticks and
zero faults. Eight RTC edges were observed. Configuration was unchanged.

The C3 brackets covered 508,317,660 TSC ticks with exactly zero core
C3 ticks and zero package C3 ticks. This verifies bounded wakeup only.
The seven measured deeper residency ratios were zero in all three phases.
Package means were 6.142, 7.336 and 6.195 W over approximately 24 seconds
each. Recorded package temperatures spanned 64–67 °C.

The independent 15-second Ubuntu hardware sample showed 94.714% and
94.210% core C7 residency, 70.270% package C2 and 21.591% package C3.
The platform can reach package C3. The workloads and requests differ.
With one managed processor and no MP request, the state of the SMT
sibling and second physical core is unknown. Test secondary processor
ownership, rendezvous and retirement separately before comparing CPU0-only
and coordinated waits. Track shared core counters once per physical core.

Both archives replayed identically. All 274 prior files were unchanged.
Offline inspection passed for 381 files and 737 clusters. The service
cleared the used request and verified Ubuntu default and recovery.

### AP ownership trial scope

PR #640 continues from 28661f349 with origin/main at 81286f990 and unchanged
ports, apps and widgets pins. Reuse the Limine MP diagnostic in a separate
Air7,1 image for workspace 6ADA-85BB. Check the three AP identities, bounded
C1 mailbox exchanges and terminal retirement before reset. Scope includes
the diagnostic build, staging, local installer and receipt validation.
No AP scheduling, coordinated C3, policy changes or normal boot changes.

Build `make build/air71-ap/srvros.elf` for the exact auto-return
`--laptop-probe-volume 6ADA-85BB --ap-ownership-test` stage. Ubuntu CPUID
on CPUs 0–3 reported APIC IDs 0, 2, 1, 3, signature 0x306d4 and leaf B
levels 1/2/0x100 and 4/4/0x201. Require BSP 0, mask 15, matching MONITOR
geometry and three unique native receipts with 32 exchanges each. Each
startup, exchange and stop has a 20 ms limit. State 2 acknowledges the
terminal halt path with storage retained until reset. A VM pass exercises
the protocol only. Native acceptance and package residency remain open.

### Native secondary processor ownership — 2026-12-17

Release `1c979a4256c81138` from `a1306e140` produced one matching session
`session-000662ce3423815c-00`. BSP 0 and mask 15 matched. Each secondary
processor reported its expected APIC ID and signature 0x306d4, entered
33 monitored C1 waits, completed all 32 mailbox rounds and acknowledged
terminal state 2 without faults. Storage stayed pinned until reset.

| APIC ID | Ready (µs) | Slowest exchange (µs) | Retirement (µs) |
| --- | ---: | ---: | ---: |
| 1 | 4 | 2 | 1 |
| 2 | 5 | 2 | 2 |
| 3 | 4 | 2 | 1 |

Both archives replayed the same verified exit snapshot. All 278 prior
files were unchanged. Offline checks passed for 383 files and 740 clusters.
The used request was cleared and Ubuntu default and recovery verified.

This passes isolated startup, C1 communication and retirement. No C3
request or power policy write occurred. Next compare CPU0-only waits
with coordinated waits under matched conditions, counting each physical
core once and measuring package residency separately.

### Coordinated C3 trial scope

PR #640 continues from 499308b9d against origin/main e4b6889e5 with
unchanged pins. Isolate the existing coordinated AP and power capture
in a dedicated Air7,1 diagnostic ELF and USB profile. Validate all four
participants, report separate physical core and package C3 counters,
and exercise timeout and fault cleanup. Scope includes staging, local
installer and collection. No platform audit, policy writes, scheduler
changes or normal Home changes.

Build `make build/air71-c3/srvros.elf` and stage with
`--laptop-probe-volume 6ADA-85BB --cpu-load-capture --ap-coordinated-c3`.
The dedicated gate requires the previous topology, C3 capabilities, ARAT,
invariant TSC, timer wake readiness, enabled MONITOR and xAPIC, and E2
0x408. Keep AC connected for the standard 30/30/30 s workload. This
uses the standard CPU load worker and excludes the Air7,1 timer experiments.

Require 32 bounded rounds with three peers armed before the BSP wait,
no early returns, unchanged configuration, retirement and complete power
capture. For the coordinated intervals use APIC 0 and 2 with their own
TSC brackets for the two physical cores and the BSP bracket for package
C3. Do not add sibling counters. The CPU0 scheduler audit covers only the
boot processor. The AP records establish coordination separately. Zero
residency remains a valid measurement. VM simulation cannot establish
physical residency. Native results pending.

### Coordinated C3 first return — failed on the first wait

Release `ee5783cc4bae54f4` from `070461b00`, session
`session-000662ce6e132b4b-00`. All three peers completed 32 C1 exchanges,
armed and attempted the first C3 wait. APIC 2 returned while its command
still held the arm value (early=1). The finish check rejected the round
(coordination fault 7, scheduler fault 4). Zero of 32 rounds qualified.
All three peers retired in state 2 without processor faults. E2 stayed
0x408. All three 30-second workload phases finished, but the combined
capture correctly failed.

The one CPU0 wait lasted 2,957 µs. Its bracket recorded 4,698,864 core C3
ticks in 4,735,828 TSC ticks (99.22%) and zero package C3 ticks. The prior
CPU0-only run recorded zero core and package C3 ticks. The partial interval
shows core C3 activity only. The failed round has no saved peer deltas,
so the second core's residency and the reason for early return are unknown.
Next retain per-peer timing and deltas on the failed path, including BSP
release timing, without relaxing early-return rejection or the 20 ms bound.

Both archived copies reproduced the failure with matching verified snapshots.
All 280 prior files were unchanged. Offline checks passed for 387 files and
745 clusters. The used request was cleared, Ubuntu default and recovery verified.

### Early C3 return investigation scope

PR #640 continues from 58d7b5fe8 against origin/main 1e95d4b6d with
unchanged pins. Add last-attempt diagnostics to the Air7,1 coordinated
image, AP assembly and trial collector. Retain same-round core counters,
command observations and release timing even on rejection. Preserve
the 20 ms deadline, early-return rejection, retirement, existing installer
profile and ordinary boot. No automatic retries or policy changes.

The same coordinated profile now saves `air71-c3-last:` and three
`air71-c3-wake:` records after retirement. The BSP bracket spans dispatch
through release or cancellation, wider than the scheduler's MWAIT bracket.
Each retiring peer must publish done for the current attempt. Use APIC 2,
or 3 if 2 has no completed sample, for the second physical core. Missing
samples are unavailable, never zero residency. The first command read
after MWAIT precedes the original early-return check. Compare it with
the later check and the BSP release window. Cross-CPU TSC offsets and
counter read overhead limit timing inference. Neither timing nor the
command identifies the hardware wake source by itself. Keep rejected
attempts separate from the 32-round totals. No change to the installer.

### Coordinated C3 with wake tracing — native pass

Release `3ecb780344c14246` from `2f7d56e7c` produced one matching
session `session-000662cf2847a71d-00`. All 32 coordinated rounds passed
in 301,954 µs summed round time, maximum 9,998 µs. Every peer completed
32 waits with zero early returns and retired in state 2 without faults.
All three final wake samples saw resume. The earlier APIC 2 failure did
not recur. Its cause and native failed-round capture remain unverified.

| Counter | C3 ticks | Bracket TSC ticks | Residency |
| --- | ---: | ---: | ---: |
| Core represented by APIC 0 | 479,452,160 | 480,921,216 | 99.69% |
| Core represented by APIC 2 | 480,452,688 | 482,949,452 | 99.48% |
| Package via BSP | 0 | 480,921,216 | 0% |

Round 1 lasted 20 µs with no C3 ticks. Both cores recorded C3 in each
of rounds 2–32. These ratios cover only the coordinated brackets. The
later idle, load and recovery windows each covered about 24 seconds,
averaging 5.833, 7.072 and 5.987 W with zero measured deeper residency.
No sustained power savings established. Next repeat with read-only
package C2 deltas inside each coordinated round to distinguish package
C2 activity from no observed package entry.

Both archives replayed identically. All 284 prior files were unchanged.
Offline checks passed for 391 files and 750 clusters. The used request
was cleared and Ubuntu default and recovery verified.

### Coordinated package C2 investigation scope

PR #640 continues from f14026f52 with origin/main at 066b7539a and
unchanged pins. Reuse the read-only per-round C2 bracket, interrupt
response time limit and conventional PCI snapshots in a separate Air7,1
image. Compare with Ubuntu configuration and retain the existing C3
and last-attempt checks. Scope includes staging, installer and collection.
No Haswell platform backend activation, policy writes or Home changes.

Build `make build/air71-package/srvros.elf` and stage with
`--laptop-probe-volume 6ADA-85BB --cpu-load-capture --ap-coordinated-c3 --ap-package-audit`.
Keep the coordinated C3 profile separate. Require 32 paired C2 brackets
enclosing the BSP C3 brackets, matching epochs, stable package C3 interrupt
response time limit, matching device identities and clean AP retirement.
Compare conventional PCI power, bus mastering, link power management and
latency tolerance controls with Ubuntu. Configuration reads can wake
devices. These snapshots do not measure live latency requests, GPU RC6
or platform permission. A difference is a lead for a separate test.
Native results pending.

### Native package C2 and PCI observation — 2026-12-17

Release `412c28fc82861da2` from `3ff9993d8` produced one matching
session `session-000662db19487b2a-00`. All 32 coordinated rounds and
retirement passed. Summed round time was 311,125 µs with a 9,995 µs
maximum. Core C3 recorded 494,307,408 / 495,720,836 ticks on APIC 0
(99.71%) and 495,333,312 / 497,635,464 on APIC 2 (99.54%). Package C2
recorded 0 / 495,912,888 ticks across the wider brackets, and package C3
recorded 0 / 495,720,836. These ratios only cover the coordinated test.
The later idle, load and recovery windows averaged 6.104, 7.222 and
6.070 W respectively. All seven deeper counters were zero in those windows.

All 26 PCI identities matched Ubuntu. The C3 interrupt response time
limit matched at 0x8842 (67,584 ns). Decoded ASPM and LTR enable settings
matched where available. Seven functions showed D0 at both SrvrOS snapshots
and D3 in Ubuntu, with Linux runtime status suspended before and after reads.

- Broadwell display audio 00:03.0 and PCH audio 00:1b.0
- PCIe root port 00:1c.0
- Thunderbolt bridges 06:03.0 through 06:06.0

The snapshots cannot isolate a cause. Ubuntu's earlier idle run also
spent most core time in C7, unlike these explicit C3 requests. Next
measure GPU RC6 and live latency constraints with the same waits before
changing device policy. Preserve the different workload and core depth
as possible explanations.

Both archived copies replayed identically and all 288 prior files were
unchanged. Offline inspection passed for 395 files and 755 clusters.
The service cleared the used request and verified Ubuntu default and recovery.

### GPU RC6 and latency observation scope

PR #640 continues from f199afae5 with origin/main 066b7539a and unchanged
pins. Add an isolated Broadwell read-only backend for the platform profile,
the existing retained power checkpoints, staging, collection and local
installer. Limit GPU access to the status and RC6 counters. Use ECAM
for PCIe latency tolerance registers. Keep the Haswell backend separate.
No power policy, forcewake, device state or ordinary boot changes.

Build `make build/air71-platform/srvros.elf` and stage with
`--laptop-probe-volume 6ADA-85BB --cpu-load-capture --ap-coordinated-c3 --ap-package-audit --ap-platform-audit`.
Require 8086:1604, 8086:9cc3 and D0 8086:1626 with memory decode and
BAR0 0xc0000000. Use a single read-only uncached NX mapping for GT status
0x138060 and RC6 residency 0x138108. Retain two endpoints and the existing
five-second power checkpoints. Check 32-bit wrap and nominal 1,280 ns
ticks against elapsed bounds, retaining clock discrepancies without
clamping. The counter covers the full diagnostic, including the workload.
The Linux [i915 RC6 implementation](https://github.com/torvalds/linux/blob/master/drivers/gpu/drm/i915/gt/intel_rc6.c)
documents the counter units.

The Ubuntu baseline observed 43,590 ms of RC6 in about 90 seconds
with i915 enabled. All five PCIe LTR capabilities at 02:00.0, 03:00.0,
04:00.0, 05:00.0 and 07:00.0 held 0x10031003. Compare the sampled
snoop and no-snoop limits with those configured values. These reads
cannot identify transient LTR messages or platform sleep permission.
The measurements are observational and the two workloads differ.

### Native GPU RC6 and PCIe latency observations

Release `6c1bd445567499b3` from `7f1234cae` produced one matched session
`session-000662dba8b12b8c-00`. All 32 coordinated rounds passed in
305,417 µs summed round time with a maximum of 9,996 µs. Core C3 was
99.71% and 99.54% on APIC 0 and 2 during those brackets. Package C2
and C3 both recorded zero ticks. The later idle, load and recovery windows
averaged 5.808, 6.979 and 5.940 W package power.

All 17 samples over 90.055 seconds showed the same nonzero GPU RC6
counter, 0x1934fa, while GT status varied between 0x00800000 and
0x40800000. No RC6 time accrued during this diagnostic. Ubuntu i915
recorded 43.590 seconds in roughly 90 seconds (48.44%) in a separate
workload. This comparison does not establish causation or Home behavior.

All 26 PCI identities matched. The same five LTR registers were enabled
at both snapshots and held 0x10031003 throughout sampling, matching Ubuntu
(3,145,728 ns for both snoop and no-snoop limits). The C3 interrupt
response limit matched at 67,584 ns. Actual transient requests remain
unknown. The seven D0 versus D3 differences from the prior run persisted.
Next investigate inherited GPU idle controls and outstanding forcewake
requests before considering policy changes. Keep device power states
and the different CPU idle depths as alternative explanations.

Both archives replayed identically. All 292 prior files were unchanged.
Offline inspection passed for 399 files and 760 clusters. The used
request was cleared and Ubuntu default and recovery were verified.

### Scope for the inherited GPU idle configuration check

Extend the Air7,1 EFI wake census and its host checks and collection
to record inherited RC6 policy under existing GT ownership and compare
requesters before, during and after ownership. No new writes, idle policy
changes, Home changes or submodule updates. Compared with origin/main
63604478e, pins remain ports 538c1b9f3, apps 9515e4cdb and widgets 4c05fc09c.

The Air7,1 EFI wake check now includes an `air71-idle:` receipt.
Capture both preflight requester/ACK pairs. Only after the engine census
succeeds, bracket three reads on the existing requester page with live
ownership checks. Read RC_CTRL0 (0xa090), RC_CTRL1 (0xa094) and the RC6
threshold (0xa0b8). Replay the saved owner check and release handshake.
Bits 15:0 of the request register identify requests. The high write mask
in 0x00010000 does not request wake. Require low bits 0, 0, 1, 0 and
corresponding ACKs, three existing writes, audio restoration and identical
receipts in both logs. Treat disabled policy as a measurement. A refusal
or incomplete sample cannot establish idle policy.

Compare with the Air7,2 reference in the completion prerequisites
(0x90040000, 0x40000, 625 ticks). This early measurement cannot exclude
transient requests later in the 90-second coordinated idle diagnostic.

### Native inherited GPU idle configuration

Release `284335e019d4a8d4` (source `8b117390d`) returned one session
`session-000662dbd6867966-00`. EFI import and the after-wake stop
were verified. All 92 engine census reads completed with stable samples,
15 mappings retired and audio restored. No reset, GGTT write or flip.

| Phase | Request DWORD | Active low bits | ACK |
| --- | --- | --- | --- |
| Both preflight samples | 0x00010000 | 0 | 0 |
| SrvrOS owner | 0xffff0001 | 1 | 1 |
| Release | 0xffff0000 | 0 | 0 |

RC_CTRL0 was 0x90040000, RC_CTRL1 was 0x00040000 and the threshold
was 625 (800 µs). All match the Air7,2 reference. Neither disabled
RC6 nor a persistent foreign forcewake request was evident at handoff.
The readings do not prove actual RC6 entry. Next correlate unforced
residency with release timing and inspect context backing, engine idle
and outstanding graphics memory traffic under ownership before changing
policy. Keep the separate 90-second run distinct from this early sample.

Both archived reports replayed identically. Hub slot 1 ports 1 and 2
failed child enumeration. The workspace saved a verified exit snapshot
with all 296 previous files intact. Offline checks passed for 401 files
and 763 clusters. The service cleared the used ticket and verified
Ubuntu as default and the recovery image.

### Scope for GPU context and traffic observations

Extend only the Air7,1 EFI wake diagnostic, host fixture and trial
collector. Compare inherited context configuration and engine timers
with local memory arbiter status and media queue counts under the same
GT ownership. No policy writes, resets, submissions, additional wake
cycles or Home changes. Baseline origin/main 63604478e, unchanged pins
ports 538c1b9f3, apps 9515e4cdb and widgets 4c05fc09c.

The wake-only build uses its unused bootstrap slot for a read-only UC
mapping of 0x8000. The total stays at 15 mappings. Two guarded 18-word
samples bracket the existing 92 engine reads. Require both phases and
identical replays in boot and exit logs. Keep policy drift and busy queues
as observations. A failed read must still allow normal owner cleanup.

* Interpret BOOTMSG (0x8504) using the Broadwell boot vector layout.
  Retain the raw message, slice mode, selection and restore bit. This
  describes firmware configuration and cannot validate the saved image.
  Do not apply the Broxton DRAM pointer test or dereference the vector.
* Compare four GT timers and MAX_IDLE for RCS, VCS0, VECS, VCS1 and BCS
  with the Air7,2 pre-reset comparison (release 611f57c3cf89ae16).
  Use the existing engine census for parser, pending and TLB masks.
* Report clear GAM and GAMT done bits, arbiter permissions and idle,
  and outstanding reference and prefetch reads on both video engines.
  GAMT can legitimately return all ones. Sequential samples under
  forcewake cannot prove a global drain or directly measure RC6 entry.

See [Broadwell PRM 2c](https://cdrdv2-public.intel.com/690789/intel-gfx-prm-osrc-bdw-vol-02c-commandreference-registers.pdf)
pp. 202, 403–405, 528, 532, 587–588, 994 and 1034, and the
[earlier traffic observations](../intel-completion-prerequisites.md#graphics-memory-arbitration-observations).

The traffic regression run also exposed a stale one-argument call in
the shared bootstrap receipt parser. Include a host-only correction and
a mismatched-subsystem regression. Use the same independent display
layout selection as the projected v25 ring entry. No driver change.

### Native GPU context and traffic observations

Release `a2fa0d62276a942f` (source `663a4e25e`) saved one session
`session-000662dc6f87c8f5-00`. Both 18-word samples agreed across the
92-read engine census. BOOTMSG was 0x0fc004c1 (dual slice, selections
0 and 1, restore bit set). The saved context contents remain unverified.
The four timers read 0x280000, 125000, 25 and 0. Hardware RC6 and the
800 µs threshold persisted. The request and ACK cleared on release.

All five ring enable and pending masks were clear, both checked parsers
reported idle and there were no sampled flip waits or pending TLB
invalidations. GAM reported idle with admission 0x7f. All four video
reference and prefetch counts were zero. DONE_REG 0x07ffffff leaves
bits 31–27 clear, while GAMT_DONE was 0xffffffff. This pair matches
seven of eight Air7,2 i915 samples under forcewake and both brackets
of release `bbf8071e043619b2`. It does not prove a global drain.

MAX_IDLE was 10 for RCS, VCS0, VECS and BCS, but 64 for VCS1.
This matches Air7,2 before reset. Its park trial `ca0caeabad167f12`
observed 1,676 RC6 ticks with VCS1 temporarily at 10. Next compare
matched wake-released intervals at the inherited setting and with only
VCS1 changed, verifying restoration and unchanged scanout. This run
sampled under forcewake and cannot establish that VCS1 blocked RC6.

Both archives replayed identically. The two hub child descriptor failures
recurred on ports 1 and 2. The workspace exit snapshot verified, all
298 previous files matched and offline checks passed for 403 files and
766 clusters. The service cleared the used request and verified Ubuntu
default and recovery.

### Scope for the reversible VCS1 MAX_IDLE experiment

Add a separate Air7,1-only early EFI recipe, build, service allowlist,
collector and tests for matched wake-released RC6 intervals at inherited
64, temporary 10 and restored 64. Keep audio and display exclusion
through restoration. No GT reset, submissions, other engine changes,
RC policy programming or Home changes. Baseline origin/main 63604478e.
Pins unchanged at ports 538c1b9f3, apps 9515e4cdb and widgets 4c05fc09c.

Stage with `--intel-gt-vcs1-air71` after building
`build/intel-gt-wake-check-vcs1/srvros.elf` and running
`test-air71-vcs1` and `test-intel-gt-wake-check`. The new kernel accepts
the VCS1 command only. The service binds census version 4 to the Air7,1
EFI helper and the unit workspace. The earlier wake-only image stays
read-only on the engine pages.

The two original pre-audio points stay outside the comparison. Under
one display and audio exclusion, require two complete traffic snapshots,
stable inactive rings, idle render and blitter parsers and matching
RC6 settings. Release forcewake and measure at 64. Reacquire, recheck
the five engine timers and write only VCS1 MAX_IDLE (0x1c054) from 64
to 10. Verify 10, release and measure. Reacquire, check persistence,
restore and verify 64 before the final released pair. Each pair checks
clear ACK and stable scanout around two reads separated by a 2 ms
delay. Record time bounds and modulo-32-bit residency deltas in ticks
(1,280 ns nominal). A flat counter is a valid observation. This short
comparison does not establish sustained power savings.

A missed sample or bad apply readback still takes the guarded rollback
path. If ownership or restoration cannot be verified, retain exclusion
and block normal startup. Do not overwrite an unexpected third value.
The host adapter exercises refusal, rollback, lost readback, clock and
counter validation, and handback failures. Require nine wake writes,
two timer stores, three completed leases, all mappings retired and
matching reports in both logs for a successful native comparison.

### VCS1 comparison refused before the first timer store

Release `0df82fc847c9b9f6` at `b33cf1e81` returned one session
`session-000662dce54f35ff-00`. Both traffic packets showed MAX_IDLE
10,10,10,64,10. Both engine samples showed only BCS enabled (mask 16,
start 0x03eef000, control 0xf001, head and tail zero). Pending, flip
and TLB masks were zero and both parsers reported idle. The two
preceding observations had zeroed BCS state. The timer profile requires
all engines disabled and refused this entry. No timer stores occurred.
The zero original/applied fields are unexecuted steps. The two RC6
points predate audio exclusion and supply no timer comparison.

The sole forcewake lease closed, all 15 mappings retired and audio
was restored. Both archives replayed the same refusal (collector exit 1)
and verified the exit snapshot. Hub child enumeration again failed on
ports 1 and 2. All 300 prior files matched. Offline checks passed for
405 files and 769 clusters. The service cleared the used request and
verified Ubuntu default and recovery.

Prefer one repeat of the unchanged image to isolate the timer variable.
If the enabled entry persists, evaluate the separately qualified
state-aware blitter path with a fresh post-disable census before
considering a timer store. Do not treat an idle parser as disabled.

### Native VCS1 repeat with verified RC6 entry and restoration

Release `1abe9325161c161e` at `af7ceab24` saved one session
`session-000662dd0219419f-00`. Kernel, initramfs and both EFI binaries
matched the refused trial byte for byte. Only the release ID changed in
the boot configuration. This time both engine samples showed all rings
disabled. The existing admission checks passed without a blitter write.

| VCS1 MAX_IDLE | RC6 counter pair | Delta (ticks) | Nominal residency |
| --- | --- | ---: | ---: |
| Inherited 64 | 1698099 → 1698099 | 0 | 0 ms |
| Temporary 10 | 1704671 → 1708442 | 3771 | 4.827 ms |
| Restored 64 | 1723801 → 1723801 | 0 | 0 ms |

Both samples at 10 reported core status 0x10800303. The 2 ms delay
excluded register access and guard time. The temporary pair bounds
elapsed time to 2.000–7.633 ms. Do not infer a percentage or attribute
between-pair ticks to a setting. The driver reread 10 before restoring
and verifying 64. Three wake leases closed, all 15 mappings retired,
audio returned and scanout stayed stable. No resets or flips occurred.

This supports VCS1 as a barrier to RC6 under the measured conditions.
Next compare longer matched windows with the same reversible change and
measure package C2/C3 alongside RC6 before considering a persistent
policy. No package residency or battery savings were measured here.

Both archives replayed identically. The two hub child enumeration
failures recurred. All 302 prior workspace files matched, the exit
snapshot verified and offline inspection passed for 407 files and
772 clusters. The service cleared the used request and verified
Ubuntu as default and the recovery image.

### Scope for joint RC6 and package C2/C3 comparison

On the Air7,1 device branch, add an isolated EFI profile for the same
64/10/64 VCS1 rollback with longer, matched wake-released windows.
Reuse the four-processor C3 protocol and measure package and core
residency alongside RC6. Keep the other processors confined to the
static AP mailboxes. Only a private local timer wake may be serviced
in a released interval. No scheduler, device drivers or shared IRQ
workers may run. Include dedicated boot, installer, host fixture and
collector checks. Keep the earlier timer experiment and Home unchanged.
Baseline origin/main 63604478e. Matched revisions remain ports 538c1b9f3,
apps 9515e4cdb and widgets 4c05fc09c.

### Air7,1 extended timer diagnostic

Use the isolated `--intel-gt-vcs1-c3-air71` image with AC connected,
lid open and workspace 6ADA-85BB attached. It returns automatically.
The firmware handoff and original disabled-engine gates still apply.
Before the first timer store, require the exact four-thread topology,
mailbox startup and exchanges, a calibrated private 10 ms LAPIC tick
with proven delivery, two practice waits and a complete baseline.
Only the private tick is serviced with the regular interrupt workers
excluded. Restore the masked LAPIC configuration and retire all three
peers before normal device startup. A masked periodic timer resumes
with its original period, without preserving its phase.

Each 64, 10 and restored 64 pair encloses ten coordinated C3 requests.
Package C2, package C3 and core 0 C3 use the full enclosed TSC interval.
Core 2 C3 uses the sum of the peer's ten TSC intervals. RC6 uses the
slightly wider GPU sample bounds. Zero is a valid residency result.
The CPU and GPU deltas show how much time accrued during the same
window. They cannot prove simultaneous entry or quantify watts saved.
Require 32 rounds, 33 timer deliveries including the proof, three
retirements, six stable cold reads, three matched CPU windows and
verified rollback. A refusal, early wake or missing log is inconclusive.
No automatic retry or Home policy change.

### Extended timer trial stopped with a black screen

Release `fd47cbf9b20ace2d` from `98a711585` produced no visible SrvrOS
text. The operator restarted manually into Ubuntu. The used ticket,
matching EFI nonce and loaded GRUB trace establish helper execution.
The helper reported capture and successful installation of its handoff.
All EFI trace fields except release and nonce matched the successful
short run. There is no proof of kernel entry, processor startup, timer
delivery, a VCS1 store or rollback. Neither GPU nor CPU residency can
be inferred. The early console defers framebuffer output until handback.

The collector found no matching session. All 304 files and 98 sessions
matched the baseline. Offline inspection passed for 407 files and 772
clusters. The service cleared the used request and verified Ubuntu as
default and recovery `b01bbc5db9b59bd4`. Preserve the incomplete return
under the release record. Do not repeat this image unchanged. First
isolate early processor startup, private timer delivery and retirement
with visible checkpoints, without deep waits or VCS1 writes. Prove a
bounded wake separately before combining the experiments again.

### Scope for the early AP and interrupt isolation trial

Use a dedicated processor-only Air7,1 image with the ordinary Limine
framebuffer console and workspace 6ADA-85BB. Check early AP startup,
mailbox exchange, private LAPIC timer delivery by bounded polling and
retirement before driver startup. Keep the controller in active polling,
peers in the ownership protocol and all deep waits and GPU experiments
disabled. Add visible checkpoints, a pinned installer profile and
separate native receipt checks. The direct boot path omits AIRBOOT and
cannot establish where the combined image stopped. Work stays on the
device branch with origin/main 63604478e and unchanged matched pins.

### Native early processor and private interrupt result

Release `ee3854c550ec0b16` from `0ad2d7cdb`, session
`session-000662dde2b18f14-00`, reached checkpoint 90 PASS.
All four logical processors were present. APIC IDs 2, 1 and 3
started in 3–4 µs, each completed 32 mailbox rounds with maximum
latency 2 µs, and retired in 1–2 µs without a fault. The BSP polled
while the peers used MONITOR/C1. The private LAPIC timer delivered
33 of 33 interrupts at count 62498. Restoration passed, followed by
normal 100 Hz calibration at 62499. No C3 request or GPU experiment
was part of this test.

The exit snapshot verified. Both archives replayed identically.
All 304 prior files were unchanged. Offline inspection passed for
409 files and 775 clusters. The used request was cleared, Ubuntu was
verified as default and the recovery release was verified.

The next isolation step is one independently bounded wake from MWAIT
on this console path. Keep graphics changes disabled and distinguish
a timer wake from an early return before retrying coordinated idle.

### Scope for a single bounded BSP MWAIT

Isolate one C3 hint on the bootstrap processor after the proven
Air7,1 polled LAPIC checks. Keep APIC 2 active as a timed store
backstop on the other physical core, with a separate dry run before
arming MWAIT. Record pending vector, elapsed time, guard evidence,
restoration and retirement. Keep IF clear during the wait. No GPU
experiment, coordinated deep idle, power policy or Home change.
Use a distinct returning image for workspace 6ADA-85BB, host checks
and VM polling rehearsal. Device branch, origin/main 63604478e and
matched pins unchanged.

### Single guarded BSP MWAIT passed on Air7,1

Release `9ac6d8aa14a64ecf` from `3d63dd798`, session
`session-000662de29ebe99c-00`, reached checkpoint 90 PASS.
After 33 polled deliveries, the BSP issued one MWAIT with hint 0x10
and interrupt break enabled. The measured interval was 10,001 µs.
Vector 240 was pending on return and was serviced successfully.
APIC 2's monitored store had not yet fired. Its dry run and live
backstop each took 16,002 µs. The private timer delivered 34 of 34
interrupts at count 62495 and restoration passed. All three peers
completed 32 mailbox exchanges and retired without fault.

The C3 hint applies only to the BSP. APIC 2 stayed active to supply
the backstop. This establishes a timely wake on the direct console
path. Actual C3 residency, package savings and the cause of the earlier
combined black screen remain unverified. Next isolate repeated bounded
waits with per-round timing and core residency before adding GPU work.

The exit snapshot verified and both archives replayed identically.
All 306 prior files were unchanged. Offline inspection passed for
411 files and 778 clusters. The service cleared the used request and
verified Ubuntu as default and the installed recovery image.

### Scope for repeated guarded core C3 measurements

On the Air7,1 device branch, measure core 0 C3 and TSC across 32
bounded BSP waits. Compare 16 with APIC 1 in the existing C1 mailbox
loop and 16 with that sibling requesting C3. Keep APIC 2 awake as the
timed store backstop, poll the private timer first and refuse after
a failed round. This is a core measurement only. Keep GPU experiments,
package policy and Home unchanged. Use a separate returning image for
6ADA-85BB with visible progress, recorded per-round counters, strict
collection and VM rehearsal. Base origin/main 63604478e, pins unchanged.

### Repeated guarded core C3 trial passed

Release `f82b48fcea3ad191` from `f2b5169ce`, session
`session-000662de91ee8155-00`, reached checkpoint 90 PASS. All 32
bounded waits had the private interrupt pending before the backup
store. The guard completed at 15,998–15,999 µs. All 65 interrupts
including the 33 preliminary checks were serviced, the timer was
restored and all three peers retired without faults.

| Core 0 sibling behavior | Rounds | Elapsed per wait | Core C3 ticks / TSC ticks | Residency |
| --- | ---: | ---: | ---: | ---: |
| APIC 1 in C1 mailbox loop | 1–16 | 10,001–10,002 µs | 0 / 255,987,016 | 0% |
| Both threads requesting C3 | 17–32 | 10,009–10,011 µs | 255,709,328 / 256,216,424 | 99.8021% |

Every paired round measured 99.79–99.81% core C3. The percentages
cover the sampled waits only. APIC 2 stayed active as a backstop,
so this run cannot establish package sleep or power savings. Before
combining with GPU changes, validate coordinated waits on both cores
on the same console path with a wake backstop independent of active
processor polling.

The exit snapshot verified and both evidence copies replayed identically.
All 308 prior workspace files were unchanged. Offline inspection passed
for 413 files and 781 clusters. The service cleared the used request
and verified Ubuntu as default and the recovery release.

### Scope for early four-thread idle with an independent RTC safeguard

On the Air7,1 branch, replace the active APIC 2 store guard in a
separate diagnostic with proven RTC update-ended interrupts. Use
the early console, private LAPIC timer, a dedicated RTC vector and
the existing coordinated mailboxes. Check both core C3 counters
and package C2/C3 for 32 waits, retain failed-round evidence and
verify timer, RTC and peer cleanup. No GPU or CPU policy changes.
Use an exact returning image on 6ADA-85BB with host and VM checks.
Base origin/main 63604478e and matched pins unchanged.

### Four-thread RTC-backed idle passed with zero package C2/C3

Release `bb0e4114abd27a5b` from `99059f500`, session
`session-000662deef830215-00`, reached checkpoint 90 PASS. All four
logical processors participated in 32 coordinated waits of 10,012–10,014
µs. All 65 local timer deliveries completed, including 33 preliminary
checks. The RTC interrupts were 999,918 and 999,944 µs apart. No round
needed a backup wake. RTC and local timer restoration passed and all
three secondary processors retired without faults.

| Counter | Residency ticks | Reference ticks | Residency |
| --- | ---: | ---: | ---: |
| Core C3, APIC 0 | 511407808 | 512580676 | 99.7712% |
| Core C3, APIC 2 | 512215216 | 514119688 | 99.6296% |
| Package C2 | 0 | 512580676 | 0% |
| Package C3 | 0 | 512580676 | 0% |

These are wait-window totals. Each physical core uses its own TSC
bracket. Both package counters stayed flat in all 32 rounds even with
the active backup processor removed. This run did not measure GPU RC6,
other package states or watts. Next check RC6 alongside these counters
on the firmware handoff path with visible progress and the RTC safeguard,
first with the inherited VCS1 timer before trying reversible changes.

The exit snapshot verified and both archives replayed identically.
All 310 prior files were unchanged. Offline inspection passed for 415
files and 784 clusters. The service cleared the used request and verified
Ubuntu as default and the recovery image.

### Planned paired RC6 baseline

From 86d8320ab on PR #640 (main reviewed through 5e6c62d06, ports
538c1b9f3, apps 9515e4cdb, widgets 4c05fc09c), scope the change to a
dedicated Air7,1 EFI capture, its build, service allowlist, collector
and tests. Require two inherited VCS1 MAX_IDLE readings of 64 and clean
graphics handback before the RTC-backed four-thread diagnostic. Bracket
each wait with read-only RC6 samples. No idle timer writes, reset,
submission, desktop changes or new dependency pins.

The v6 observer uses `--intel-gt-rc6-idle-air71`. After EFI import, it
requires the existing three forcewake control writes, two valid 18-word
snapshots with VCS1 at 64, and release of graphics and display audio.
A failed admission skips the waits. The timer-changing code is excluded.
The console starts after graphics handback, before AP startup.

Each pair of status and RC6 reads brackets a full round including AP
coordination. The four timestamps are microseconds relative to RTC edge
two. Compare the 32-bit tick deltas (nominal 1280 ns each) with summed
outer intervals, excluding gaps. Core and package TSC brackets are
narrower. A zero delta is valid. Do not infer exact simultaneity, watts
or causality. Require both logs, three RTC edges, all 65 local timer
interrupts, mapping removal, timer restoration and AP retirement.
Q35 exercises refusal only. Native measurements remain pending.

### Paired baseline result at VCS1 64

Release `275bc595ec405939` from `937211662` returned one matching session,
`session-000662df62300bad-00`. EFI import and graphics handback completed.
Both powered VCS1 samples read 64. The diagnostic made no timer stores.
All 64 cold RC6 samples read 1,463,208 across 32 brackets totaling
321,821 µs. The CPU waits lasted 10,012–10,014 µs.

| Counter | Residency ticks | Reference ticks | Residency |
|---|---:|---:|---:|
| Core C3, APIC 0 | 511379152 | 512577964 | 99.7661% |
| Core C3, APIC 2 | 512215968 | 514139432 | 99.6259% |
| Package C2 | 0 | 512577964 | 0% |
| Package C3 | 0 | 512577964 | 0% |

All 65 timer deliveries, three RTC edges, restoration and AP retirement
passed. Both archives replayed identically. All 312 previous files were
unchanged. The same USB hub ports 1 and 2 failed child enumeration as in
the CPU-only run. The workspace saved correctly and offline checks passed
for 417 files and 787 clusters. The service cleared the used request and
verified Ubuntu default and recovery.

These measurements alone cannot establish whether RC6 blocks package
sleep. Next compare the same RTC-protected sequence with a temporary
VCS1 value of 10, verifying restoration to 64 before USB startup.

### Planned RTC-protected VCS1 comparison

From 17d4dd040 on PR #640 with main 5e6c62d06 and unchanged ports
538c1b9f3, apps 9515e4cdb, widgets 4c05fc09c, limit scope to a new
EFI diagnostic, its installer profile, collector and tests. Keep the
same four-thread, 32-round RTC-backed brackets at temporary MAX_IDLE
10. Require inherited 64 and verify rollback before releasing graphics.
No change to ordinary Home or CPU policy.

The v7 observer (`--intel-gt-vcs1-rtc-air71`) runs mailbox checks, 33
private timer deliveries and two RTC edges before GPU observation. The
existing disabled-engine, display, audio, SMI and policy checks still
apply. An enabled blitter refuses the comparison. Only a verified RTC
context less than 400 ms past edge two admits the store and waits.

The original VCS1 transaction retains its display/audio exclusion and
loans its read-only RC6 page during the middle, forcewake-released pair.
No graphics mapping is added during the waits. Each of 32 rounds keeps
its own RC6 and CPU brackets. The outer pair also measures gaps. Compare
the per-round totals with the v6 baseline, remembering that v6 measured
after graphics handback. The short before and restored pairs do not
measure CPU residency. An interrupted wait still goes through guarded
rollback. Unsafe handback blocks device startup. Require original 64,
applied and persisted 10, restored 64, two stores, three closed leases,
the third RTC edge and full CPU retirement.

Early steps stay in RAM until graphics handback. Expect a brief dark
screen before the result and USB progress. A refusal or missing receipt
is not a successful comparison. Q35 checks the refusal and return paths.

### RTC VCS1 return and display-audio deadline mismatch

Release `4a713e56e16396eb` from `f64fc0fde` stayed black until a manual
restart. The request was consumed. The matched EFI trace differed from
the successful v6 trace only by release and nonce. All 314 USB files and
103 sessions were unchanged. There is no evidence of kernel progress,
VCS1 application or restoration, or CPU/GPU residency. The two archived
copies of the EFI receipts replayed identically. Offline checks passed
for 417 files and 787 clusters. Ubuntu default and recovery were verified
and the used request cleared. Do not repeat the installed release.

The v7 image linked the standalone Air display-audio owner. Its
`clock_ok` rejects elapsed times above 400,000 µs, whereas the host
adapter and the joint GPU/audio code use the seconds profile. The earlier
short timer run spent 121,056 µs from the first cold sample through the
last, including a 2,000 µs middle gap. Substituting the v6 wait brackets
alone (321,821 µs) estimates 440,877 µs within the lease. This can cause
an ownership fault before logging. It does not establish the halt site.

Build the v7 audio owner with the same flags as its observer and the Air
endpoint check. The aggregate audio deadline is now 5 seconds. Individual
hardware timeouts, CPU wake safeguards and rollback rules are unchanged.
Verify the linked deadline and test refusal and rollback before retrying.

### Corrected RTC VCS1 run stopped on the round 15 RC6 bound

Release `b282a80972544f35` from `ad78bbe13` produced one session,
`session-000662e0c2de7172-00`. Both logs show original 64, applied 10,
persisted 10 and restored 64 with two stores and three closed wake
leases. Audio returned, all 15 mappings retired, RTC and LAPIC were
restored and all three APs retired. The exit snapshot verified, but the
comparison was refused. Both archived copies replayed that refusal.

The first 14 matching brackets totaled 140,762 µs and 108,809 RC6 ticks
(98.9440% nominal). During those waits core C3 was 99.7337% and 99.6719%
and package C2/C3 was 99.5887% / 0%. In v6 at 64, RC6 and both package
counters were flat. The display-audio exclusion differed between runs.
These partial observations support a connection between GPU idle and
package C2. They do not establish causality, energy savings or a full pass.

All 15 CPU rows passed with 48 timer deliveries including 33 proofs.
The last GPU delta was 7,858 ticks, nominally 10,058.24 µs across
10,055 µs. This exceeds the one-tick allowance by 1.96 µs. The diagnostic
rolled back before the final RTC edge or restored RC6 pair. The cause
of the timing discrepancy is unverified. Next measure counter update
granularity and compare consecutive and cumulative bounds before changing
acceptance. Keep the refusal on record.

All 314 previous files matched. Hub ports 1 and 2 again failed child
enumeration. Offline checks passed for 419 files and 790 clusters. The
service cleared the used request and verified recovery and Ubuntu default.

### Scope for RC6 cadence measurement

From 7836d52ad on PR #640, main 5e6c62d06, ports 538c1b9f3, apps
9515e4cdb and widgets 4c05fc09c unchanged. Keep the v7 hardware
transaction, IRQ safeguards and rollback. Limit changes to measurement
and evidence validation. Record short-window discrepancies, measure
successive RC6 updates between waits, and check the complete elapsed
interval independently. Keep legacy receipts strict.

In the partial run, 116,667 ticks across the first to last samples
represent 149,333.76 µs in 150,823 µs. Only round 15 exceeded the local
bound. A short-window excess can coexist with a valid continuous delta.
Neither the PM timer's microsecond timestamps nor the nominal RC6 tick
conversion alone establishes when the device publishes a new count.

Keep the v7 EFI command and writes. The new `ap-rc6: v=3` record pairs
each wait with a bracket TSC delta, an explicit one-tick excess flag and
eight additional residency reads after releasing the peers. Each
`ap-cadence:` pair contains the PM timestamp offset in µs from the end
of that bracket and the raw 32-bit count. No extra wait or forcewake
is requested. Repeated counts and jumps are observations, not proof
of a specific hardware update period.

Preserve short excesses as anomalies instead of ending the capture at
the first one. Do not treat those rounds as individually accurate.
Check total modular movement from the first read through the final burst,
including gaps, against the continuous elapsed time plus one tick. Also
require containment within the separate forcewake-released GPU pair.
Keep invalid-read, time-order, RTC, processor, timer and rollback checks.
Use the continuous percentage for this diagnostic. Earlier v1 and v2
records retain their per-window checks.

`make test-air71-cadence` exercises the kernel sampler with synthetic
clocks, including the 7,858-tick round 15 case and failed full intervals.
The evidence collector also checks all 256 burst reads and their order.
The previously archived trial remains incomplete.

### Native RC6 cadence and coordinated idle pass

Release `32106fb9727f8b91` from `0086a140a` produced one session,
`session-000662e0e542b84c-00`. All 32 four-thread waits completed in
10,015–10,017 µs each. All 65 private timer interrupts and three RTC
edges arrived. Both timers returned to their original configurations
and the three secondary processors retired. VCS1 read 64, then 10 at
application and readback, then 64 after restoration. The two short
64 intervals showed no RC6 movement. Three wake leases closed.

| Counter | Baseline at 64 | Temporary 10 |
|---|---:|---:|
| GPU RC6, continuous at 10 | 0% | 99.0157% |
| Core C3, APIC 0 | 99.7661% | 99.7351% |
| Core C3, APIC 2 | 99.6259% | 99.6710% |
| Package C2 | 0% | 99.5901% |
| Package C3 | 0% | 0% |

The continuous delta was 249,077 ticks across 321,988 µs. Individual
brackets contributed 248,832 ticks across 321,761 µs (98.9881%).
None exceeded the local bound. Of 256 trailing reads, 250 repeated
the prior count. Rounds 1, 4, 8, 20, 23 and 29 showed steps of 41, 40,
41, 42, 40 and 41 ticks respectively within 2–6 µs of the bracket end.
These 245 ticks account for the entire difference. Steps representing
51.2–53.76 µs of nominal residency within such short bursts support
batched counter updates as an explanation for the earlier local excess.
The exact publication period and cause of that individual excess remain
unknown. The enclosing temporary pair advanced 251,307 ticks. The
baseline released audio before measurement, so avoid attributing all
package changes to the timer alone. Next isolate package C3 constraints
while keeping CPU policy unchanged. No change to Home.

Both archives replayed identically and the exit snapshot verified. All
316 prior files matched. USB hub child enumeration still failed on ports
1 and 2. Offline checks passed for 421 files and 793 clusters. The used
request was cleared and Ubuntu default and recovery were verified.

### Scope for package C3 isolation by core depth

From a60d19163 on PR #640, reviewed main 725cb8c14, ports 538c1b9f3,
apps 9515e4cdb and widgets 4c05fc09c unchanged. Isolate one variable on
the existing RTC-backed RC6 trial. Compare the four logical CPUs requesting
C3, then C6, then C3 again, with measured residency on both physical cores
and package counters. Add an isolated EFI recipe, its build and service
allowlist, CPU probe, collector and tests. No CPU policy register writes,
device power changes or Home changes.

The v8 observer uses `--intel-gt-vcs1-depth-air71`. Require the known
Broadwell identity, MONITOR capabilities on all four processors and
unchanged E2. Keep the same VCS1 64/10/64 transaction, RTC proof,
10 ms timer, guarded rollback and retirement. During the temporary
window all four logical processors request MWAIT 0x10 for rounds 1–8,
0x20 for 9–24 and 0x10 again for 25–32. Each AP reports its hint and
the BSP checks all three before accepting a round. No C-state control
register is programmed. The comparison is isolated from Home.

Collect per-phase core C3/C6 and package C2/C3/C6/C7 ticks against
the corresponding TSC brackets, plus the continuous GPU RC6 delta
within each phase. CPU hints do not guarantee residency. Check actual
core C6 and RC6 before interpreting flat package counters. If deeper
package residency appears only in the middle phase, core depth is
implicated under this device configuration. If both cores reach C6
without it, C6 alone was insufficient. This test cannot identify a
specific device veto. Guest paths check refusal only. Native results
remain pending.

### Native core depth comparison passed

Release `f2d72cb6a9dec48b` from `0e00033be` returned one matching session,
`session-000662e8ae524071-00`. Each of the four logical processors used
the scheduled hint. Both physical cores recorded C6 in all 16 middle
waits and none in either C3 phase. Package C2 advanced every round.
Package C3, C6 and C7 stayed at zero throughout.

| Requested core state | Waits | Core 0 in requested state | Core 2 in requested state | Package C2 | GPU RC6 |
|---|---:|---:|---:|---:|---:|
| C3 before | 8 | 99.7018% | 99.6780% | 99.5535% | 99.0060% |
| C6 | 16 | 99.4750% | 99.6629% | 99.3248% | 99.0710% |
| C3 after | 8 | 99.6973% | 99.6842% | 99.5545% | 98.9867% |

Waits measured 10,018–10,019 µs in C3 and 10,037–10,039 µs in C6.
RC6 had no local excesses. Core C6 alone was insufficient under this
configuration. The run does not identify a device veto. Ubuntu previously
recorded core C7 and package C3. Next isolate core C7s with the same
controls before changing any device power state.

All 65 private timer interrupts and three RTC edges arrived. Both
timers were restored and all three secondary processors retired.
VCS1 read 64, 10, 10 and 64. The exit snapshot verified and both
archives replayed identically. Hub ports 1 and 2 again failed child
enumeration. All 318 prior files matched. Offline checks passed for
423 files and 796 clusters. The used request was cleared and the
service verified Ubuntu default and recovery.

### Scope for coordinated C7s and package C3

From 9196401ff on PR #640, reviewed main 725cb8c14. Keep ports
538c1b9f3, apps 9515e4cdb and widgets 4c05fc09c pinned. Add an isolated
EFI profile, its build and service checks, AP and BSP measurements,
collector and tests. Compare 8 C3, 16 C7s and 8 C3 requests with the
same GPU transaction and RTC safeguards as v8. Check actual core C7
and C6 fallback against package residency. No Home or policy changes.

The v9 observer uses `--intel-gt-vcs1-c7s-air71`. Ubuntu lists C7s
as MWAIT 0x32 (166 µs exit latency) on all four logical processors.
The exact CPUID.5 gate includes four C7 substates. The BSP checks
each secondary processor's issued hint against the schedule. Rounds
1–8 and 25–32 retain 0x10. Rounds 9–24 use 0x32. The same 10 ms
private timer, RTC guard, 256 trailing RC6 reads and VCS1 64/10/64
transaction apply. Keep AC and USB connected, lid open. Expect a
brief dark screen before the result and automatic return to Ubuntu.

Require mode mwait-c7s and the C7 delta from MSR 0x3fe on each
physical core alongside C3 and C6. The counter measures the C7 family.
It does not distinguish C7s from other C7 substates. Check per-phase
package C2, C3, C6 and C7 independently. Preserve zero results, including
a shallower outcome despite a C7s request. Inspect actual core and GPU
residency before drawing conclusions about package constraints.
No CPU power policy writes. VM boot paths exercise refusal only.

### Native coordinated C7s comparison passed

Release `e8ec51483a721fcc` from 58e438231 produced one new session
`session-000662e9da220664-00`. All 32 rounds completed. Percentages
below use the measured intervals. Core columns report the requested
family on the physical cores represented by APIC IDs 0 and 2.

| Request | Rounds | Wait (µs) | Core 0 | Core 2 | Package C2 | Package C3 | GPU RC6 |
| --- | --- | --- | --- | --- | --- | --- | --- |
| C3 | 1–8 | 10019–10020 | 99.68% | 99.69% | 99.54% | 0% | 98.96% |
| C7s | 9–24 | 10038–10039 | 99.49% | 99.65% | 99.31% | 0% | 99.18% |
| C3 | 25–32 | 10018–10020 | 99.69% | 99.67% | 99.54% | 0% | 98.98% |

Both cores recorded C7 in all 16 middle rounds after all four threads
issued 0x32. Package C2 advanced every round. Package C3, C6 and C7
never advanced. As in the C6 comparison, deeper core idle alone did
not unlock package C3. Next compare audio and PCIe device power states
and latency requests read-only during the same waits. No device has
been established as the cause.

Continuous RC6 was 99.09%. VCS1 returned from 10 to 64. All 65 timer
interrupts and three RTC edges arrived, both timers were restored and
the secondary processors retired. Hub ports 1 and 2 again failed child
enumeration. Both archived evidence replays matched and the workspace
USB passed offline checks with 425 files and 799 clusters. The service
verified current and recovery images, Ubuntu default and no pending
request after clearing the used ticket.

### Scope for coordinated device and latency observations

From 31949cd46 on PR #640 against main 725cb8c14, retain ports 538c1b9f3,
apps 9515e4cdb and widgets 4c05fc09c. Extend the isolated C7s observer
and collector with read-only audio and PCIe snapshots at the boundaries
of the three phases. Preserve the existing timers, graphics transaction,
boot profile and recovery. No Home, service or device policy changes.

Use the same guarded C7s recipe and require `ap-latency:` in the new
run record. Match the 17 functions and capability offsets from this
Air's Ubuntu capture. Sample before round 1 and after the last RC6
read of rounds 8, 24 and 32. Bound each scan to 5 ms and check the
timestamps against the adjacent RC6 brackets. Configuration reads can
wake links. Compare with the prior run without these reads.

Observe both audio functions, five root ports and ten downstream PCIe
functions. Collect PMCSR state, PME status/enable, bus mastering,
Transactions Pending where supported, ASPM controls, LTR enable,
five snoop/no-snoop maximum pairs and the package C3 interrupt response
limit. These are boundary snapshots. Pending transactions do not
identify outstanding latency requests. The [Intel PCH datasheet,
section 5.2.3.5](https://www.intel.cn/content/dam/www/public/us/en/documents/datasheets/core-m-processor-platform-i-o-datasheet.pdf)
describes separate dynamic messages. No validated aggregate request
register was identified for this chipset. Report live LTR as unknown.

The saved Ubuntu configuration replay passed all four scans and rejected
altered identities and capability headers. The joined synthetic collector
rehearsal and 480 focused tests passed. Native result pending.

### Coordinated device check refused before first scan

Release `464fdf948b19d53a` from 18ab7d36e, matched session
`session-000662ea133bf783-00`, verified exit. Both snapshots of BCS
showed start 0x03eef000 and control 0xf001, the previously observed
enabled branch. Enabled mask 16 fails vcs1_profile even with no pending
work. The preceding C7s trial had mask zero. VCS1 read 64 in both
traffic samples and received no stores. No GPU reset or flip occurred.
Zero coordinated waits and zero latency snapshots ran. This gives no
evidence about the cause of package C3 exclusion.

The 33 preliminary timer interrupts and two RTC edges arrived. Both
timers were restored, all three APs retired and all 15 graphics mappings
were released. Hub ports 1 and 2 again failed enumeration. Both archives
replayed the refusal. All 322 prior files were unchanged and offline
checks passed with 427 files and 802 clusters. Cleared the used ticket
and verified Ubuntu default and recovery. Repeat unchanged with fresh
admission. Do not clear an enabled ring to force the measurement.

### Unchanged device repeat stopped in the second C3 round

Release `592e66d62dcafddf`, session `session-000662eb95d473c2-00`.
Kernel, ramdisk and EFI binaries matched 464fdf948b19d53a. Both engine
samples showed enabled mask zero. The initial 256 µs scan found all
17 devices in D0. Both audio functions, 00:1c.0 and 06:03.0–06:06.0
were D3 in the earlier Ubuntu capture. No sampled Transactions Pending
bit was set. Five enabled LTR pairs were 0x10031003 (3,145,728 ns each
way), with C3 interrupt response limit 67,584 ns. Live requests remain
unknown. Only the opening snapshot was captured.

Round 1 completed in 10,018 µs with core C3 99.68% and 99.67%, package
C2 99.53% and package C3 zero. In round 2 the BSP timer arrived at
10,013 µs but APIC 2 measured only 9,112 TSC ticks and zero C3.
Coordination fault 7 is consistent with an early return. Its trigger
is unknown. No C7s comparison qualified. Next retain per-peer early,
command and acknowledgement data on failure and bracket the failed
round with a device snapshot after releasing peers and restoring VCS1.
Keep the existing rejection criteria.

VCS1 read back 64 after temporary 10. Both timers were restored, all
three APs retired and all 15 mappings were released. The exit snapshot
verified and both archives reproduced the incomplete result. The two
hub enumeration errors persisted. All 324 prior files were unchanged.
Offline checks passed for 429 files and 805 clusters. Cleared the used
request and verified Ubuntu default and recovery.

### Scope for premature wake evidence

From 73b381965 on PR #640, reviewed main 725cb8c14. Retain ports
538c1b9f3, apps 9515e4cdb and widgets 4c05fc09c. Instrument the isolated
C7s AP mailbox and failure collector. Capture a follow-up device scan
only after verified graphics, timer and processor handback. Preserve
the existing boot recipe, rejection criteria and device policy.

The C7s build samples each AP's command as the first instruction after
MWAIT. The existing later comparison still decides early return. Save
the AP's TSC bracket, the BSP timestamp preceding release stores and
the last acknowledgement before STOP retirement. Compare the command
with 256+n (arm), 512+n (resume) and the stop sentinel. Do not infer
a hardware wake source from timing alone. Print counters only for a
matching done sequence. Preserve armed and done even on cancellation.

Require the new `ap-wake:` receipt for this run. For a failed RC6/CPU
round, keep three `ap-peer:` rows and, after verified timer restoration,
AP retirement, graphics handback and VCS1 rollback, an `ap-post:`
snapshot. Compare the 17 devices with the last phase boundary. The
post scan includes cleanup effects and cannot identify transient LTR
requests. Never count a refusal as a complete comparison.

485 focused tests passed. A host replay of the prior refusal with
synthetic peer data and saved Ubuntu PCI configuration exercised
post-scan decoding, withheld graphics return and missing rollback.
The existing VCS1 adapter passed interrupted waits and cleanup tests.
Native checks use the same AC, USB, open lid and automatic Ubuntu return.

### Wake trace trial refused before coordinated idle

Release `260f9f8a9912fdb8` from 4512e3bfd matched one session,
`session-000662ebea68b704-00`. Both engine samples showed BCS enabled
(mask 16, start 0x03eef000, control 0xf001), as on 464fdf948b19d53a.
Both traffic samples showed VCS1 at 64. Admission refused before any
VCS1 store, coordinated wait or device scan. The new wake header
reported failed=0 because no round started. The per-peer and post-scan
paths remain untested on hardware. Retry with fresh admission, keeping
the enabled-ring guard intact.

All 33 preliminary timer interrupts and two RTC edges arrived. Both
timers were restored, all three APs retired and all 15 mappings were
released. The same two hub enumeration failures persisted. The exit
snapshot verified and both archives reproduced the refusal. All 326
prior files were unchanged. Offline checks passed for 431 files and
808 clusters. Cleared the used request and verified Ubuntu default
and recovery.

### Unchanged wake trace repeat completed all phases

Release `0e89644351483cfa` from b6a9ca97a matched one session,
`session-000662ec6cb47a7d-00`. The binaries matched 260f9f8a9912fdb8.
All 32 rounds passed without a reported early wake. This leaves the
intermittent failure unexplained and the failure-only scan unexercised
on hardware.

| Request | Rounds | Core 0 | Core 2 | Package C2 | Package C3 | GPU RC6 |
| --- | --- | --- | --- | --- | --- | --- |
| C3 | 1–8 | 99.68% | 99.67% | 99.54% | 0% | 99.06% |
| C7s | 9–24 | 99.50% | 99.66% | 99.31% | 0% | 99.12% |
| C3 | 25–32 | 99.68% | 99.67% | 99.54% | 0% | 98.98% |

Core columns show C3 or C7-family residency. Package C6/C7 also
remained zero. The four scans took 256–257 µs each. All 17 devices
reported D0 with identical sampled fields at every boundary. No
Transactions Pending bit was set. Five enabled LTR pairs stayed at
0x10031003 and C3 IRTL at 67,584 ns. Live requests remain unknown.
The earlier Ubuntu comparison still differs for both audio functions,
00:1c.0 and 06:03.0–06:06.0. Investigate audio controller activity
and ownership before testing a D-state transition. The snapshots
alone cannot establish which device limits package residency.

All 65 timer interrupts and three RTC edges arrived. Both timers were
restored, APs retired, VCS1 returned to 64 and all mappings retired.
Both hub enumeration errors persisted. Exit verified, both archives
replayed and all 328 prior files were unchanged. Offline checks passed
for 433 files and 811 clusters. Cleared the used request and verified
Ubuntu default and recovery.

### Scope for audio activity and D3 eligibility

From d2fd5cdd8 on PR #640, reviewed main 1975dca58 and the Wi-Fi
and Broadwell branches. Retain ports 538c1b9f3, apps 9515e4cdb and
widgets 4c05fc09c. Reuse the C7s diagnostic's display-audio lease
evidence. Check PCH HDA activity after verified handback and before
ordinary drivers start. Include a software ownership check and collect
both endpoints even on a clean enabled-blitter refusal. No new device
writes, codec commands, D-state changes or Home policy changes.

Ubuntu showed both 00:03.0 and 00:1b.0 suspended in D3hot under
snd_hda_intel, with 16 KiB BARs at 0xc1610000 and 0xc1614000.
On the last successful native trial the display HDA phases showed
PCI commands 6, 2, 2, 6, a released temporary lease, three quiet
streams and no DMA enables. Neither this lease nor the absence of
an SrvrOS PCM client establishes permanent ownership.

Require `air71-audio:` for this C7s image. After AP retirement, timer
restoration and verified graphics return, validate the exact PCH
identity, BAR, D0 controls, software audio state, root and cache type.
Map one read-only NX page. Sample control fields twice at least 1 ms
apart before driver startup. Include WAKEEN, interrupt enables, stream
RUN/reset/interrupt masks, CORB/RIRB and position-buffer DMA enables.
With reset asserted, activity is unknown. Retire the alias and halt on
uncertain teardown. Require matching boot and exit records plus the
four display lease phases. Keep the audio result separate from the
idle result, including after a clean blitter refusal.

D3hot remains unapproved for both endpoints. The graphics trial needs
display HDA in D0 during exclusion. PCH bus mastering is enabled in the
prior snapshot. Before attempting a transition, establish exclusive
control, codec and wake handling, DMA quiescence and a tested restore
path for each controller. Quiet samples alone cannot supply those
guarantees. No codec commands or new controller writes in this trial.
See the [Linux Intel HDA suspend implementation](https://linux.googlesource.com/linux/kernel/git/bpf/bpf-next/+/refs/heads/master/sound/hda/controllers/intel.c)
for a comparison of driver-managed wake handling.

489 focused tests passed, including simulated ownership, DMA, reset,
mismatched BAR, cache, mapping and teardown cases. Replayed three
archived display handbacks with synthetic PCH samples. Keep AC and USB
connected with lid open. Automatic return, no audio interaction.

### Native audio activity and ownership observations passed

Release `d431ccb6fe1cfc6d` from dcd57f110 matched one session,
`session-000662eccd5309a8-00`. The four display HDA phases were
quiet with PCI command 6, 2, 2, 6 and verified lease release. At all
four idle boundaries both audio functions were D0. Display bus mastering
was inhibited and PCH bus mastering remained enabled. Neither had PME
enabled. Display Transactions Pending was clear. That field is
unavailable for PCH HDA.

After handback, PCH had no SrvrOS PCM owner. Two reads 1,125 µs apart
matched (GCAP 0x4401, GCTL 1). All eight streams were stopped, with
no stream resets or interrupt enables. WAKEEN, INTCTL, CORBCTL, RIRBCTL
and the position buffer low register were zero. The read-only mapping
retired. These samples cannot establish continuous inactivity during the
waits or exclusive control. Neither D3hot transition was attempted or
qualified. Next isolate PCH requester ownership, verify quiescence on
both sides of a reversible bus-master inhibit and test restoration in
D0 before considering codec and controller power transitions.

All 32 rounds passed. During C7s requests the cores recorded 99.50%
and 99.65% C7-family residency, GPU RC6 99.19% and package C2 99.30%.
Package C3/C6/C7 stayed zero throughout. No audio cause was established.
All 65 timer interrupts and three RTC edges arrived. APs retired, both
timers were restored and VCS1 returned to 64. Hub ports 1 and 2 again
failed enumeration. Exit verified, both archives replayed and all 330
prior files were unchanged. Offline checks passed for 435 files and
814 clusters. Cleared the used request and verified Ubuntu default
and recovery.

### Scope for PCH audio bus mastering

From 25e78ebb9 on PR #640 against main 1975dca58. Keep ports 538c1b9f3,
apps 9515e4cdb and widgets 4c05fc09c. Isolate the early Air7,1 PCH
command experiment in a new EFI image and service profile. Preserve
the existing C7s and Home paths. Compare four enabled, eight inhibited
and four restored C7s requests inside the same coordinated 32 rounds.
Require early CPU exclusion, no audio client, exact quiet HDA controls
and verified rollback. No D-state or codec changes. Keep the existing
display lease, VCS1 transaction, SMI checks and RTC backstop.

The v10 `--intel-gt-vcs1-pch-air71` diagnostic is limited to the
onboard HDA function 00:1b.0. Before driver startup the BSP owns the
sole kernel root with IRQs masked. The other processors only exchange
static mailbox commands. Require the active display exclusion, no PCM
owner, disabled SrvrOS audio, the exact PCI identity, subsystem,
BAR and PMCSR, a read-only uncached mapping and unchanged SMI count.
This assumes cooperative EFI. It cannot exclude arbitrary firmware.

Require GCAP 0x4401, GCTL 1, all eight streams stopped and no reset,
interrupt, wake or DMA enables. Check twice at entry and around each
wait. Use only 16-bit PCI Command stores, 6 to 2 before wait 13 and
2 to 6 after wait 20, with immediate readback. Keep the controller in
D0. Reconcile the command on an interrupted wait before GPU handback.
If ownership or quiescence is lost, never blindly re-enable DMA.
An uncertain command or mapping halts before ordinary device startup.

Require matching ap-pch records in both logs, bracket each RC6 and CPU
interval and check the four phase snapshots. Sum package C2/C3/C6/C7
deltas against TSC separately for rounds 9–12, 13–20 and 21–24. Do
not attribute a difference to D3. No D-state transition is tested.

493 focused tests passed. Host cases cover interruption in each of the
16 waits, busy streams, active DMA, lost writes, SMI changes and failed
teardown. The synthetic collector rejected the Ubuntu D3 snapshot and
accepted the previous native D0 fields. The VM checks exercise refusal
and return paths only. Keep AC and workspace USB connected, lid open.
Allow automatic return. Photograph a halt and restart into Ubuntu.

### Native PCH audio bus-master comparison passed

Release `014689d464c4baf0` from 97e3f4988 matched session
`session-000662ed1ca87a73-00`. All 32 waits passed. Two command
stores changed 00:1b.0 from 6 to 2 and back to 6. The inhibited interval
was 83,053 µs. All 16 C7s command brackets matched the planned sequence.

| Bus mastering | Rounds | Core 0 C7 | Core 2 C7 | Package C2 | Package C3 |
| --- | --- | --- | --- | --- | --- |
| Enabled | 9–12 | 99.494% | 99.655% | 99.306% | 0% |
| Disabled | 13–20 | 99.495% | 99.652% | 99.303% | 0% |
| Restored | 21–24 | 99.500% | 99.654% | 99.309% | 0% |

Package C6 and C7 also recorded zero in all three windows. Disabling
onboard audio bus mastering alone did not unlock package C3 in D0.
Continuous GPU RC6 was 99.10%. Both post-return PCH samples were
quiet, with eight stopped streams, DMA disabled and bus mastering
enabled. The display lease returned. This validates temporary command
control under the early-boot guards. D3hot and runtime ownership remain
untested. Review codec state, wake handling and restore requirements
before any power-state change.

All 65 local interrupts and three RTC edges arrived. Timers, VCS1 and
graphics mappings were restored or released and the APs retired.
The two hub enumeration errors persisted. Exit verified and both
archives replayed. All 332 prior files were unchanged. Offline checks
passed for 437 files and 817 clusters. Cleared the used ticket and
verified Ubuntu default and recovery.

### Air7,1 codec and wake preflight scope

Use the existing v10 PCH comparison on the 4 GB Air7,1 only. After
handback, extend the read-only D0 observer to sample wake and interrupt
latches, immediate-command readiness, ring configuration and stopped
stream programming twice. Cross-check against the local CS4208 Linux
runtime and codec evidence. Require matching records in both logs for
this trial. No new writes, codec commands, reset, wake acknowledgement,
D3 transition, display endpoint changes or Home changes. Preserve all
existing refusal paths. Record what a future resume would have to
restore and which codec questions remain open.

#### Preflight evidence and restoration gates

Ubuntu reported 00:1b.0 suspended in D3hot and hdaudioC0D0 suspended.
Reading card0/codec#0 woke the controller to D0. Five seconds later it
was suspended in D3hot again. Codec 0 is CS4208 1013:4208, subsystem
106b:7d00. AFG 01 advertises D0, D3, D3cold, S3D3cold, CLKSTOP and
EPSS. During the read the AFG and input 07 reported requested and
actual D0, and 22 widgets reported D3. Pins 10 and 18 (hex) had
unsolicited tags 1 and 2 enabled. The PCI wakeup policy said disabled
throughout. These observations describe Linux with its driver loaded.
The probe disturbed power and cannot establish the native AFG state.

The [HDA specification, sections 3 and 7](https://www.intel.com.br/content/dam/www/public/us/en/documents/product-specifications/high-definition-audio-specification.pdf#page=34)
distinguishes latched link events from codec power. STATESTS can reflect
reset enumeration or wake. Writing ones clears events. The
[Linux Intel driver](https://codebrowser.dev/linux/linux/sound/hda/controllers/intel.c.html#1109)
arms WAKEEN around runtime shutdown and resume. System wake policy alone
does not establish the link mask. SrvrOS hda_core_verb clears response
valid before issuing a command. Calling it now could discard a response.

Require two air71-link records after the existing bus-master rollback.
Base mask bits 0/1/2 denote CORB, RIRB and position programming.
Per-stream masks record nonzero tags, formats, buffer programming and
latched completion/errors. A stable nonzero event still needs handling.
The PMCSR guard continues to refuse anything except 0008. This capture
inventories state and cannot serve as a restore image.

Before D3hot, establish an idle command path and query identity, AFG
and widget requested/actual power under a separate bounded lease.
Resolve pending events and jack handling with the owner. Require a tested
stop and restart path with full owned PCI, link, stream, DMA, codec
route, pin and interrupt settings. On return verify D0 and BAR decode
before MMIO, re-establish link and codec identity, validate rings and
buffer ownership before enabling bus mastering, reconcile wake events
before unmasking interrupts, and verify the original command and wake
policy. Never replay status bits or stale DMA pointers. A timeout or
uncertain handback must prevent further use. No D3 authorization follows
from this preflight.

#### Passive link result and integration

Release `4f13eed430a5304a` at 52b4f9ea1 returned in
`session-000662ed7a5b4c9f-00`. Both logs match. All 32 rounds finished,
bus mastering returned, and package C3 stayed zero. The two D0 samples
1,221 µs apart match. PME from D3hot is advertised, PME disabled and
clear. WAKEEN and INTSTS were zero. STATESTS was 1, ICIS was 2 (valid
response), RIRBSTS was 1. Both ring bases were programmed with CORB
write/read and RIRB write pointers at 186. Neither ring was running.
Eight streams were stopped with zero masks. Do not issue a verb or
clear these retained events. Their owner and age remain unknown.

The two hub enumeration failures persisted. Exit verified. Both archive
replays matched. All 334 prior files survived. Offline checks passed
for 439 files and 820 clusters. The used ticket was cleared and Ubuntu
default and recovery verified.

Integrated origin/main 8e38c641f with ports a38f4d527, apps fd2ec0782
and widgets 4c05fc09c. Kept the other machines' stationary, idle and
wireless profiles alongside the Air7,1 diagnostics. All 497 focused
tests passed. Native observations above apply to the pre-merge build.

#### Retained HDA response scope

Start from merged main 2928137d3 with its matched pins. In the Air7,1
PCH v10 post-return D0 observer and collector only, sample the retained
immediate command and response under stable idle status and inspect
ring sizes and response threshold. Require two paired receipts. Keep the
existing bus-master comparison, timer guards and rollback unchanged.
No acknowledgement, command submission, ring memory access, controller
reset or D3 transition. No change to other machines or normal startup.

[9 Series PCH registers 17.1.2.30–33](https://www.intel.cn/content/dam/www/public/us/en/documents/datasheets/9-series-chipset-pch-datasheet.pdf#page=648)
define the command latch, read-only response and write-one-to-clear
valid bit. Only inspect the words at ICIS 2 with streams stopped, rings
off, position DMA disabled and GCTL 1. Check status around duplicate
reads. Sample the ring configuration without following either address.
Compare both pairs and both logs. Decode the stored command's codec,
node and raw 12/8-bit fields only. A matching pair cannot prove the
issuer, command-response association, age or live codec state. Preserve
an incomplete result if unavailable or changing. Never clear a pending
response to make this check pass.

#### Retained response captured, coordinated idle refused

Release `cae55211bf229659` from 981944a06 returned in
`session-000662ee03bee71c-00`. Two D0 observations 1,228 µs apart
matched across both logs. IC held 0x000f0002 (codec 0, root node 0,
Get Parameter, revision ID). IR held 0x00100300, matching Ubuntu's
CS4208 revision. This is consistent with earlier codec enumeration.
The issuer, age and actual codec power remain unknown. ICIS stayed 2,
STATESTS and RIRBSTS stayed 1, both ring sizes were 0x42, threshold
zero and all three pointers 186. All streams and rings were stopped.
No event was cleared. No D3hot transition was attempted.

Both GPU samples showed BCS enabled (mask 16). The VCS1 guard
refused before the coordinated interval. Zero idle rounds, zero VCS1
stores and zero PCH command stores. No residency comparison is valid.
The APs retired, timers were restored, graphics mappings retired and
the display audio lease closed. Keep this refusal in the record.
An unchanged repeat can check whether the retained response persists
after a full interval. Keep the existing admission guard.

Both archive replays reproduced the incomplete run and successful
audio capture. Exit verified and all 336 prior files survived. The two
hub enumeration failures persisted. Offline checks passed for 441 files
and 823 clusters. The service verified Ubuntu default and recovery
after clearing the used ticket. No request remains armed.

#### Unchanged response repeat

Release `4e92a6fd28df592a` at 6b76c41b1 matched only
`session-000662eee3712c08-00`. The kernel, ramdisk and EFI binaries
matched the prior trial byte for byte. Both D0 samples, 1,228 µs
apart, reproduced the same link status, pointers and retained revision
query and response. Live codec power remains unknown.

The blitter was again enabled in both GPU samples (mask 16, pending 0).
The VCS1 guard refused before round one. No VCS1 or PCH command
stores occurred. There is no coordinated residency measurement. APs
retired, timers were restored, all 15 mappings retired and display
audio returned. Compare inherited blitter state earlier in startup
against the successful D0 preflight before changing the idle test.
Keep the engine guard and leave D3 disabled.

Exit verified. Both archive replays preserved the refusal. The two hub
enumeration failures persisted. All 338 prior files were unchanged.
Offline checks passed for 443 files and 826 clusters. The service
cleared the used ticket and verified Ubuntu default and recovery.

#### Air7,1 startup blitter investigation scope

On the v10 PCH image only, bracket the existing engine census with
read-only BCS observations at the first checked forcewake lease before
traffic sampling and immediately before VCS1 admission. Reuse only the
existing guarded mappings and approved register group. Cross-check
both logs even on refusal. Require consistent observations in addition
to every existing guard. No new hardware writes, blitter disable,
firmware MMIO, reset, submission, ownership transfer or Home changes.
Compare archived firmware evidence across both entry states. Keep the
matched main 981944a06 pins. Scope is the Air7,1 adapter, host model,
collector, tests and unit record.

#### Startup comparison and next observation

Compared both logs from latency through response-repeat (nine boots).
The 20 intel-efi lines matched across all nine, as did the EFI trace
apart from the release and nonce. Four first census passes had BCS
start 0x03eef000 and control 0xf001. Five had both words zero.
Head and tail were zero in both groups. This predates the retained
response work and occurs with identical binaries. No recorded EFI route
or marker separates the groups. These records cannot identify the writer.

The first air71-bcs point follows checked GT acquisition before traffic
sampling. The second follows both census passes and idle reads before
the VCS1 decision. Each has eight BCS words and an SMI count delta
from the boot seed. The collector compares both logs, duplicate reports
and timestamps, including the clean enabled refusal. A missing point,
drift or SMI delta blocks admission. The original enabled-engine veto
still applies. Stable enable at all four observations would put the
enable at or before first checked access. It cannot distinguish firmware
from earlier startup or the effect of waking the GT. A changed count
cannot identify the SMI handler or establish causation.

The host adapter exercised enabled, disabled, changing and unreadable
registers. Simulated observations around archived enabled and disabled
censuses decoded, and conflicting reports failed. All 497 focused tests
passed. Native verification pending.

#### First guarded blitter history, disabled entry

Release `1a2d06393f33ca29` at 2c31d6c55 matched only
`session-000662ef0c087a50-00`. The first and last readings at
2,194,801 and 2,227,332 µs and both intervening census samples were
0,0,0,0,1,0,0,0. BCS was disabled at all four observations. Both
SMI deltas were zero. All 20 EFI report lines, the normalized EFI
trace and the retained codec revision result match both preceding
enabled refusals. This establishes the disabled comparison only.
Repeat the unchanged instrumented image to capture an enabled entry
with the same guard. The earlier refusals lacked the outer readings.

All 32 coordinated rounds completed with 65 timer interrupts, three
RTC edges and clean AP retirement. Continuous RC6 was 99.121% with
no excess rounds. VCS1 returned from 10 to 64. PCH bus mastering
was inhibited for 83,050 µs and restored. Package C2 across enabled,
inhibited and restored C7s windows was 99.3016%, 99.3035% and 99.3033%.
Package C3/C6/C7 stayed zero. Live codec power remains unknown.

The two hub enumeration failures persisted. Exit verified. Both
archives replayed successfully. All 340 prior files were unchanged.
Offline checks passed for 445 files and 829 clusters. The service
cleared the used ticket and verified Ubuntu default and recovery.

#### Same binaries, enabled at first guarded access

Release `9468498e9bef8595` at 15d0df1c6 matched only
`session-000662f049e79498-00`. The kernel, ramdisk and EFI binaries
matched the disabled entry above. At 2,293,194 and 2,325,727 µs and
both intermediate census passes, BCS showed start 0x03eef000 and
control 0xf001. The other six words matched the disabled run.
Both SMI deltas were zero, both parsers idle and pending mask zero.
All non-BCS engine rows, context rows, 20 EFI lines, normalized EFI
trace and retained codec response matched the disabled run.

The difference was present by first checked access before traffic
sampling. The 32,533 µs observation window showed no transition.
These samples cannot identify the writer or distinguish pre-existing
state from effects of first GT wake. Keep the enabled-engine veto.
Investigate earlier handoff evidence or a separately guarded idle
blitter handback before attempting this comparison on enabled entry.

The guard refused before any coordinated rounds, VCS1 stores or PCH
command stores. No residency comparison is available. Timers were
restored, APs retired and all 15 mappings released. The two hub
enumeration failures persisted. Exit verified, both archives replayed
the refusal and all 342 prior files matched. Offline checks passed for
447 files and 832 clusters. Cleared the used ticket and verified
Ubuntu default and recovery.

#### Guarded blitter handback before coordinated idle

Scope a distinct Air7,1 v11 EFI diagnostic and installer allowlist,
host adapter, tests and collector on the existing matched pins. Reuse
the validated state-aware ring transition under the original checked
GT/display/audio lease. Only the exact idle enabled entry may receive
one disable write. Zero geometry gets no write. Leave a disabled
blitter disabled until reset. Require fresh readers, a new complete
engine census and the unchanged disabled-engine guard before VCS1
and coordinated waits. Preserve refusal and containment. No submission,
ring programming, GPU reset, GGTT write, D3 transition, Home change
or change to the v10 hardware permissions.

Use `--intel-gt-vcs1-bcs-air71` with workspace 6ADA-85BB. This v11
image adds a writable BCS control page to the v10 diagnostic. The
original blitter observations, source census and live ownership
checks must agree. The ring entry core checks two reader snapshots,
four blitter samples, the source epoch and a fresh paired census.
Only the observed empty ring at 0x03eef000 with control 0xf001
may change to 0xf000. A zeroed ring stays zero. No attempt to
re-enable a firmware ring is permitted. No reset or new GPU work.

Require matching air71-transition and air71-post records in both logs.
The enabled case must return ownership with one write and epoch 0 to 1.
The zeroed case must return with zero writes and epoch 0 unchanged.
Compare all 92 post-census words with the source, allowing only the
enable bit to clear, and check the interval precedes the first VCS1
baseline sample. A clean refusal or uncertain return cannot admit idle.
Uncertain state retains the existing containment path. After an admitted
handback require all 32 RTC-backed waits, PCH command restoration,
VCS1 restoration and the existing paired audio and GPU receipts.
A zeroed native entry does not validate the physical disable path.

Both modeled startup states passed the paired collector rehearsal.
The model refused busy, drifting or unreadable entry, SMI at the
store, missing RTC, failed or uncertain writes, changed post-census
and reader mismatch. The 498 focused tests passed. Native evidence
remains pending.

### Air7,1 v11 first native return

Release `acf4bf8e052ac16e`, session `session-000662f317f638c9-00`,
stopped at `wake-refused`. The collector rejected the incomplete wake
report on both live and archived evidence. Separate comparison of the
duplicated boot and exit records verified a zeroed blitter, two readers,
four samples, zero attempted stores and epoch 0 returned. All 92 words
matched across the two stable censuses. The second ended at 2115816 us
before the first VCS1 baseline read at 2148289 us. Enabled-ring shutdown
still needs native evidence.

VCS1 went 64 to 10 and back to 64. Sample 4 succeeded, but checkpoint
62 never appeared. The final air_vcs1_ready check before allidle_waits
is the remaining gate. Its exact failing condition was not logged.
Record elapsed time since the second RTC edge and individual predicates
before and after the store without extending the 400 ms limit. No
coordinated rounds, latency snapshots or PCH stores occurred. No D3
authorization. RTC and local timer restored, three APs retired, all 15
mappings retired. Exit snapshot and archive replay matched. USB clean,
344 prior files intact, Ubuntu default and recovery verified, ticket cleared.

### Active scope — v11 RTC readiness

On the same matched pins, instrument only the BCS diagnostic's three
readiness calls (before handback, before VCS1, before waits). Preserve
ordered refusal, the strict 400000 us limit, rollback and all hardware
permissions. Buffer evidence until reporting. Test each refusal on the
host and rehearse both EFI paths. No normal startup or policy changes.

The v11 trace emits one `ap-ready:` row per reached gate after the
timing-sensitive work. Check the ordered prefix blitter, vcs1, wait in
both snapshots. Each row gives the first failed predicate and observed
value (masked for PIC, LINT0, IRR and ISR). Route reports the result
of the existing route check. No hardware predicate after a refusal
is sampled. When timed=0 the check stopped before reading the clock.
Otherwise age_us is unsigned time since RTC edge two, strictly below
400000 for admission. A passing prefix alone cannot prove waits ran.
The collector preserves this evidence independently of the full wake
verdict. Require the prior restoration and retirement checks on refusal.

Host coverage includes 17 individual failures, 399999 and 400000 us,
no extra hardware reads after refusal and both simulated BCS states.
Native gate timing remains pending.

### Air7,1 v11 RTC readiness return

Release `a2eedb616aa00431`, session `session-000662f352f86e8a-00`.
Both logs and archive replay show blitter admission at 236315 us
and VCS1 admission at 384780 us after RTC edge two. The final wait
check refused on age at 403109 us. The intervening 18329 us exceeded
the remaining 15220 us by 3109 us. Later predicates were skipped.
This identifies the cause on this boot only. Preserve the strict
400000 us limit and investigate reducing work after the RTC edge.

The blitter started disabled, ownership returned without a store and
all 92 census words matched. Enabled shutdown remains untested on v11.
No coordinated idle rounds, latency snapshots or PCH stores. VCS1
returned from 10 to 64, both timers restored, three APs retired and
15 mappings retired. No reset, GGTT writes or flip. The wake report
remains incomplete as expected. Exit verified, 346 prior files intact,
USB allocation clean, service verified Ubuntu default and recovery.
One-shot cleared.

### Active scope — v11 PCI preparation

Use the existing wait between RTC edges one and two for PCI enumeration
on the Air7,1 BCS profile. Bound and record the scan, keep every live
device check after edge two and preserve the 400000 us guard, the
independent interrupt, all rollback paths and the 32-round schedule.
Touch only diagnostic startup, its checks and this record on unchanged
pins. No normal Home, installer or device permission changes.

The BCS image schedules the existing PCI scan once at age 900000 to
919999 us after RTC edge one. Require timer and RTC routes quiet before
and after, end below 980000 us, then poll again for the independently
verified second edge. No synthetic timestamp or change to the original
990000 to 1010000 us gap check. Fallback cleanup enumerates only if
the scan never ran. The paired `ap-pci-prep:` duration measures work
moved out of the critical interval. Compare all three `ap-ready:`
ages with the prior return and check the 32 wait and rollback receipts.
Keep the strict 400000 us admission limit pending native timing evidence.

Host tests passed for timing boundaries, lost ownership, IRQ changes,
duplicate attempts, both simulated BCS paths and handoff cleanup.
500 focused regressions passed. Native timing and acceptance are pending.

### Air7,1 v11 PCI preparation return

Release `2ba82f989b3dafbe`, session `session-000662f371219c51-00`,
reached after-wake. PCI inventory ran from 900000 to 923007 us after
edge one. Readiness ages after edge two were 213377, 361980 and 380322 us.
Admission was 22787 us earlier than the previous boot, leaving 19678 us
of margin. Keep the 400000 us limit. All 32 coordinated rounds passed,
three RTC edges arrived and 65 local interrupts were delivered. Both
timers restored and all three APs retired. Blitter already disabled,
zero stores, fresh 92-word census passed. Enabled shutdown still untested
on v11. VCS1 restored from 10 to 64 and all 15 mappings retired.

During the 16 deeper waits core C7 was 99.50% and 99.65%, GPU RC6
99.18% and package C2 99.30%. Package C3/C6/C7 stayed zero throughout.
PCH command 6 to 2 to 6 restored after 83041 us of bus-master inhibition.
That change alone did not unlock package C3. Retained codec response
was stable but attribution and power state remain unknown. No D3 test.
Live and archived evidence matched, exit verified, 348 prior files intact,
USB clean, Ubuntu default and recovery verified, one-shot cleared.

### Active scope — v12 post-retirement codec power

Separate Air7,1 diagnostic, manifest, service allowlist and collector on
the same pins. Preserve v11 and its idle checks. After successful
processor, GPU and audio PCI handback, check the stopped controller
and capture the exact retained revision reply twice. Only under
exclusive cooperative post-EFI ownership may this new profile consume
that completed immediate result, issue bounded CS4208 GETs and end
with a fresh revision response. No codec SETs, ring or stream changes,
wake or RIRB acknowledgement, PCI power transition, reset or playback.
Refuse drift and contain uncertain completion. Measure live requested
and actual power, keeping D3hot blocked pending wake and restart proof.

### CS4208 live GET trial v12

The dedicated `--intel-gt-vcs1-codec-air71` recipe adds a new command
slot owner after all 32 waits, AP retirement, timer and PCI command
rollback, graphics handback and the two passive audio samples. It is
opt-in on workspace 6ADA-85BB. Normal startup and the v11 recipe
cannot start the query. Cooperative post-EFI ownership assumes no
remaining firmware client. A valid retained response alone proves
neither ownership nor power.

Require controller 00:1b.0 in D0, stopped rings and streams, the exact
captured CS4208 revision transaction, matching link state, IRQ exclusion,
no SMI and no audio driver or PCM owner. Map one uncached writable page
for the separate lease. Acknowledge only the verified immediate response,
write a fixed GET command and start it. Check the reply and owner before
advancing. Reject unrecognized topology or power capability. Require
90 GETs and 270 MMIO stores on success, ending with a newly queried
revision left valid. Never overwrite a busy slot. A lost reply, timeout
or uncertain release stops startup. No replay of saved controller state.

Decode F05h per [Intel HDA 1.0a, Power State](https://www.intel.la/content/dam/www/public/us/en/documents/product-specifications/high-definition-audio-specification.pdf#page=153).
Compare requested and actual power separately, including clock-stop
and settings-reset flags. Require two samples each from AFG 01 and
widgets 02 through 18 hex. The samples describe query time after idle.
They cannot reconstruct power during the earlier CPU waits. Do not
infer D3hot safety from an idle codec. STATESTS and RIRBSTS remain
latched, ring bases remain programmed and full wake reconciliation and
restart with verified DMA ownership remain untested. No D3 permission.

502 focused host tests passed. The model exercised late and missing
replies, changed link state, wrong identity, firmware response drift,
busy rings, unverified retirement, command count and log pairing.
Both modeled blitter paths passed and modeled codec receipts parsed
with the previous native idle envelope. Native codec power is pending.

### CS4208 live GET return

Release `a12af5ccf0b2f6d6`, session `session-000662f3c456e523-00`.
Both logs and offline replay agree. All 90 GETs completed, the fresh
revision reply was verified and the mapping retired. AFG 01 returned
0x400 then 0x000. Requested and actual power stayed D0. Only the
settings-reset flag changed. The [Intel HDA power state definition](https://www.intel.la/content/dam/www/public/us/en/documents/product-specifications/high-definition-audio-specification.pdf#page=157)
describes the flag as cleared by a GET. Preserve both raw readings.
Clock-stop permission was absent. Widget 03 reported requested and
actual D3 twice (0x33). All 22 other power-capable widgets reported
D0 twice. These post-wait results cannot establish package causation.

Do not enter controller D3hot yet. Inventory the live routes, pin
controls, unsolicited tags and wake policy before any codec power SET.
Prove event reconciliation and settings restoration under an owned
stop and restart, including ring and DMA ownership. No wake event
or RIRB acknowledgement was issued. No D3 transition was tested.

All 32 rounds passed at 379933 us admission. Deeper waits measured
99.50% and 99.65% core C7, 99.20% GPU RC6, 99.31% package C2 and
zero package C3/C6/C7. Blitter started disabled. PCH command, VCS1
and timers restored, APs retired. Exit verified, 350 prior files
intact, USB clean, Ubuntu default and recovery verified, ticket cleared.

### Active scope — Air7,1 v13 CS4208 route and restoration test

Use the current pins and a distinct hardware recipe, service profile,
collector and host tests. After the v12 power and handback checks,
capture links, selectors, converters, amps, pins, unsolicited controls
and wake policy. Exercise only a disabled tag on node 11 hex, subject
to live capability, identity, inactivity and ownership checks. Never
enable reporting, change output, acknowledge wake or RIRB status,
replay DMA addresses or change power. Require original readback and
a second inventory. Remain contained on uncertain writes. D3hot
stays unauthorized. No Home or other machine changes.

### Air7,1 route inventory and disabled tag test

Use `--intel-gt-vcs1-routes-air71` on 6ADA-85BB. The v13 image
retains all v12 prerequisites and its 90-command power phase. Each
route batch reacquires the controller, validates the CS4208 and board,
has its own 100 ms bound and ends with a fresh revision reply and
mapping retirement. Three batches cover each snapshot. Two matching
snapshots precede the optional tag operation and one follows it.

The wake row records PMCSR, GCTL, WAKEEN, STATESTS, INTCTL, INTSTS
and RIRBSTS plus AFG GPIO capability, data, enable, direction, wake,
unsolicited, sticky and function unsolicited control. Each node row
contains widget capabilities, connection count and packed short list,
selector, pin capabilities, default configuration, pin control and sense,
unsolicited control, converter stream and format, output and three
input amplifier pairs (left in low byte). Skip unsupported fields.
Distinguish event settings and retained status from new jack events.
Neither ring starts. No event generation, FIFO drain, PME, STATESTS
or RIRB status acknowledgement is part of the trial.

Only on pin 0x11 with the expected capabilities, fixed connection,
source 02, no presence indication and disabled zero tag is a temporary
tag 62 allowed. Both [HDA 708h payloads](https://www.intel.la/content/dam/www/public/us/en/documents/product-specifications/high-definition-audio-specification.pdf#page=165)
keep enable clear. Require immediate F08h reads before each SET and
after restoration. A no-op, skipped change or any inventory difference
does not prove restoration. If the command outcome is uncertain, stop
before device startup. Never guess a recovery write. Compare all ten
batch handbacks and both USB logs. D3hot, active unsolicited delivery,
DMA restart and full route restoration remain outside this evidence.

The model exercised successful readback, drift before and after,
presence, active tag refusal, an ignored SET, unexpected SET reply,
lost response and failed rollback. The collector rejected conflicting
logs and incorrect counts. 504 focused tests passed. Native test pending.

### Air7,1 route inventory return — native pin mismatch

Release `3d2e75db08b2fde6`, session `session-000662f3f4618c37-00`.
All 32 waits and 90 power GETs completed. All 35 widget records and
the controller and GPIO wake rows matched across three passes and
both logs. Ten route batches retired with 675 commands, zero SETs.
Collector and archive replay correctly left restoration unverified.

The v13 fixed-connection guard used the running Linux pin configuration.
At native handoff 0x11 instead reports 0x400000f0 (disconnected),
control 0, source 02, sense 0 and unsolicited control 0. The fixed
speaker output is 0x12 (0x90100110), control 0x40, source 03. Its
widget caps 0x400501 lack unsolicited support. Ubuntu hwC0D0
init_pin_configs independently matches both firmware defaults.
Do not redirect the tag test to the speaker. Model this exact inactive
0x11 configuration separately before considering a new native test.

All unsolicited controls, GPIO wake and unsolicited masks, WAKEEN,
PME enable and INTCTL were off. STATESTS and RIRBSTS remained 1.
No live event delivery, tag restoration or D3hot was established.
PCH command and VCS1 restored, timers and APs returned, package C3
remained zero. Exit verified, 352 prior files intact, USB clean,
Ubuntu default and recovery verified, one-shot cleared. All 504
focused tests passed including the native zero-SET regression.

### Active scope — v13 inactive pin guard

On the unchanged Air7,1 routes image profile and matched pins, replace
the Linux fixed-pin assumption with the exact native 0x11 disconnected
state and the observed DAC 02, headphone 10 and speaker 12 records.
Recheck them inside the tag batch. Preserve every existing ownership,
clock, rollback and wake guard. Limit writes to the same disabled-tag
pair. Version the diagnostic evidence, preserve old archive replay
and test drift and loss of handback. No D3hot or Home changes.

### Inactive tag trial — routes evidence v2

Keep the v13 hardware permissions and exact 708h payloads. Replace
the prior fixed-speaker guard with native 0x400000f0 on pin 0x11.
Require both full inventories to match, then re-read all fields for
DAC 02, headphone 10, speaker 12 and pin 11 in that order. Require
the observed muted source, inactive headphone and target controls,
absent sense and zero tag, and unchanged speaker route. All 29 reads
must finish within the original tag preparation deadline, with the
target F08h as the last reply. Do not write the speaker. Verify the
disabled tag 0 to 62 to 0 and compare a third inventory. Uncertain
completion still stops startup. No power transition or event enable.

The collector preserves v1 archive replay and checks v2 counts against
the actual widget capabilities. The prior native 35-node and GPIO
fixture produced 708 route commands including both simulated SETs,
2124 stores and a matched final inventory. The model refused the
former Linux pin layout, active pin, live route changes, slow checks,
busy commands and failed readback. 504 focused tests passed.
Native restoration is pending.

### Inactive tag native return — verified

Release `b9b89fce5328b067`, session `session-000662f41b1fc0a5-00`.
Both USB logs and archived replay confirm 29 live rechecks, two SETs
and disabled tag 0 to 62 to 0 on disconnected pin 0x11. All ten
batches retired with 708 route commands and 2124 stores. All three
35-widget snapshots and wake rows matched each other and the prior
native baseline. Reporting stayed disabled. STATESTS and RIRBSTS
remained 1. This verifies restoration of the inactive tag alone.
Wake reconciliation, audio restart and restoration across controller
power loss are still unproven. D3hot remains blocked.

All 32 waits passed, with admission at 380327 us and deeper-phase
package C2 at 99.30%, C3/C6/C7 zero. VCS1, PCH command and timers
restored, APs retired. Exit verified, 354 prior files intact, USB
clean, service verified Ubuntu default and recovery, ticket cleared.

### Air7,1 controlled controller pause and restart objective

On device/macbookair7-1/hda-verification at f41b8d511 (reviewed
origin/main 448791bf4), isolate a D0 PCI stop and restart for the
already stopped PCH audio engines. Preserve latched events, check
ownership and DMA state before resuming, carry the verified inactive
pin tag through the pause and restore it with full route comparisons.
No link reset, stream start, wake acknowledgement, D3 or Home changes.
Scope includes the dedicated image, installer, collector and fault tests.

### Air7,1 v14 D0 audio restart rehearsal

The isolated --intel-gt-vcs1-restart-air71 profile runs only after
processor, timer, graphics and prior PCH handback. With the inactive
pin reporting disabled and tag 62 confirmed, inhibit mastering, stop
memory decode for 1 ms and restore decode. Compare two quiet snapshots
before restoring mastering. Check command 6/2/0/2/6, four ring base
words, stopped engines, IRQ, wake and retained PIO state. Read tag 62
again before restoring zero. Require all three route images to agree.
Leave STATESTS and RIRBSTS latched. Repeated assertions on the same
sticky bit cannot be distinguished. Drift or an uncertain write during
the cycle leaves an outstanding tag and forces containment. No firmware
address replay, CRST, D3 or active stream support.

506 focused tests passed. The host model exercised all four dropped
config stores, altered flags, DMA base drift, stream activity, timeout
and tag loss. Both blitter startup replays, PCH and handoff tests passed.
Native confirmation remains pending.

### Air7,1 v14 native D0 controller restart

Release 4ff176c51f3cf324 at 4e7470ac7, session
session-000662f44fa2db88-00 on 6ADA-85BB. Boot and exit agree.
Command 6/2/0/2/6 completed in 2723 us with four writes and five
quiet checks. Disabled pin 0x11 retained tag 62 across the pause
and returned to zero. All three 35-widget inventories, GPIO and wake
rows matched. STATESTS and RIRBSTS stayed 1. The pre-cycle AFG
settings-reset flag cleared on read (1024 then 0), matching v13.
All 23 sampled widgets were stable. No event acknowledgement,
link reset, firmware DMA replay or power transition was attempted.
Restoration after state loss and wake reconciliation remain unproven.
D3hot remains blocked.

All 32 waits passed with zero package C3 ticks. Exit verified,
356 prior files intact, both archive replays matched, USB clean.
Service verified current and recovery images and Ubuntu default.
Used one-time request cleared.

### Air7,1 isolated link reset objective

From 6e89b880c on device/macbookair7-1/hda-verification, reviewed
main 448791bf4. Add a terminal CRST profile after v14 verification.
Inhibit bus mastering through reboot. Separate the captured SDIN0
status from post-reset presence, re-identify CS4208, inventory changes
and restore only verified safe codec settings. No firmware DMA replay,
stream start, output enable, D3 or Home changes. Include installer,
fault models and return checks.

### Air7,1 v15 CRST rehearsal

Dedicated --intel-gt-vcs1-crst-air71 image only. Repeat v14, require
the native power and muted speaker converter baseline and disabled
event reporting, then inhibit bus mastering until reboot. Verify
GCTL.CRST low before acknowledging only captured STATESTS bit 0.
Require clear readback, release reset and verify fresh SDIN0 presence
with interrupts and wake enables off. Leave that new latch pending.
Same-bit events coalesced before acknowledgement cannot be counted.
See Intel HD Audio 1.0a sections 3.3.7 through 3.3.9.

Recheck identity, 24 power rows and two GPIO/35-widget images.
Only allow SET_CONVERTER_FORMAT 0x4011 on disconnected stream 0
of muted DAC 03 after a sole format loss and fresh GETs. Any other
inventory change blocks acceptance. Preserve differences for review.
Do not restore old ring addresses, enable output or attempt D3.
Uncertain transactions halt. This is terminal recovery for a reboot,
not an active audio driver handoff.

508 focused host tests passed, including retained and lost format,
reset edge, stale status, conflicting presence, DMA activity, changed
routes, identity, timeout, failed restore and pre-reset refusal.
Both BCS startup replays, RTC/PCH and handoff checks passed. Native
reset and post-reset state remain unproven.

### Air7,1 v15 first native return incomplete

Release 50ca18a73bc349a7 at 0dd0452b8. Operator reported a black
screen and hard reboot. Matched EFI trace shows GRUB loaded the
helper, entered 10, allocation and install returned zero. No new
USB session or exit snapshot. Collector and both archive replays
returned 1. All 358 prior files intact. USB check clean, current and
recovery verified, Ubuntu default, used request cleared.

The VCS1 RTC path can halt inside air_timer_early before the console
is made visible or USB starts. No native proof of CRST entry, wake
acknowledgement, restoration or automatic return. Keep D3 blocked.
Next isolate the stop with visible checkpoints after verified graphics
release and before and after reset. Preserve containment on uncertain
ownership and retain the original EFI evidence.

### Air7,1 v15 visible reset checkpoints objective

On device/macbookair7-1/hda-verification at c79a16b67 (reviewed
main 448791bf4), expose the existing terminal CRST diagnostic on the
returned panel after verified graphics, timer and processor retirement.
Keep reset and wake timing unchanged, show the last reached phase on
containment, check progress evidence, and retain the black-screen
attempt separately. No additional controller permissions.

### Air7,1 v15 visible reset rehearsal

The CRST image now attaches a double-size console only after verified
graphics release, timer handback and AP retirement. Require painted
cells before entering reset. Bulk logs remain in RAM. Screen updates
are outside the reset pulse and wake acknowledgement interval.

Audio 80 marks handback, 81 the audit and codec checks, 82 the DMA
inhibit and reset attempt. On a contained halt, stage 1 covers inhibit
and reset assertion, 2 the low interval and old SDIN0 acknowledgement,
3 release readback completed and new presence being checked. Audio 83
marks fresh presence, 84 power and routes, 85 comparison and optional
format restore, 86 verification, 87 scan outcome and 89 return to
device startup. Hold for two seconds before normal console attachment.
An incomplete result can still return for USB logging. A blank panel
before 80 gives no evidence of link reset. Photograph a halt or note
the last line. Keep AC and USB connected and leave the jack empty.

508 focused host tests passed including refused attachment, failed
paint, no flush under reset, and conflicting or missing checkpoint
records. Both blitter rehearsals and PCH/RTC/handoff checks passed.
Native visibility and reset outcome remain pending.

### Air7,1 visible CRST return halted during reset

Release 5f343bb12a153997 at 394d631c7. Local photograph shows
Audio 80, 81, 82, then air71-crst HALTED stage=2 commands=0 low=0
settle=0 last=0 and ap-step 85. The display checkpoints worked.
The BSP verified command 2, stopped engines and GCTL zero on entry
to reset. No release or post-reset codec command was demonstrated.
The low field is assigned only after the delay, ownership and control
checks, SDIN0 acknowledgement, readback and second delay. Zero does
not measure the pulse or prove that the acknowledgement was issued.
Separate these checks and capture the existing reads on failure before
considering any policy change. Keep D3 blocked.

Matched EFI helper trace, no new USB session, no exit snapshot.
Both replays reproduced the incomplete collection. Photo and receipts
retained locally. All 358 prior files intact, USB clean, service verified
current and recovery images and Ubuntu default. Used ticket cleared.

### Air7,1 stage 2 instrumentation objective

From 8e5a3a427 on device/macbookair7-1/hda-verification, reviewed
main 6c8d5ff62. Identify each reset-low and release check in v15,
including the two STATESTS reads bracketing the single SDIN0
acknowledgement. Preserve the order, deadlines, ownership, event
and DMA guards. Defer rendering until outside the timed sequence.
Add fault tests and paired receipt checks. No new hardware permissions.

### Air7,1 stage 2 trace key

The v15 terminal profile saves the first failed comparison in RAM.
On containment photograph both air71-s2 and STATESTS. No additional
register reads, retries, display writes or log output occur inside
the reset pulse. An unread sample is distinct from zero. The ack
flag means the single write was issued. Check after for its effect.
Release is the last STATESTS read before attempting to raise CRST,
not the new codec presence event. The latter is checked in stage 3.

| Check | Meaning |
| --- | --- |
| 0 | Stage 2 completed. Later stages may still fail. |
| 201 | Initial 1000 us delay failed |
| 202 / 203 / 204 | Ownership, SMI count or total deadline before wake checks |
| 205 / 206 | GCTL or WAKEEN nonzero |
| 207 | STATESTS before acknowledgement differs from 1 |
| 208 | STATESTS after acknowledgement nonzero |
| 209 | Following 100 us delay failed |
| 210 / 211 | Measured low interval below 1100 us or at least 10000 us |
| 213 / 214 / 215 | Ownership, SMI count or total deadline before release |
| 216 / 217 / 218 | GCTL, WAKEEN or STATESTS nonzero before release |
| 219 / 220 / 221 | Unexpected GCTL, release timeout or polling limit |
| 222 / 223 / 224 | Ownership, SMI count or total deadline after release |

Observed is the failed value, count or elapsed microseconds, with zero
for a failed Boolean. Low duration stays zero until the second delay
finishes. Successful paired logs must agree on the duration and show
before=1 ack=1 after=0 release=0. Earlier archives use the original
collector path. The host model injected all 23 failures, checked
containment and acknowledgement counts, and passed 508 focused tests.
Native outcome pending. Keep DMA inhibited through reboot and D3 blocked.

### Air7,1 native halt at check 208

Release dc3affe507759433 at 5c8ec72f2. The local photo shows
Audio 80–82 followed by check=208 observed=1 low_us=0 and
STATESTS before=1 ack=1 after=1 release=unread. Stage 2 halted
with zero recovery commands. This matches host fault case 64.
After verified reset assertion, the initial delay, owner, GCTL and
WAKEEN checks passed. The single SDIN0 acknowledgement was issued.
The immediate read still reported 1. The 100 us delay, low duration
assignment and reset release were never reached. This observation
cannot distinguish delayed clearing, a retained bit or reassertion.
Next investigate with bounded read-only samples after that same write,
retaining containment for the unexpected readback. No retry write,
reset release on ambiguity or D3 transition.

EFI helper loaded. No new USB session or exit snapshot. Both archive
replays matched. Photo and receipts retained locally, 358 prior files
unchanged, USB clean. Service verified current and recovery images and
Ubuntu default. Used one-time request cleared.

### Air7,1 timed SDIN0 readback objective

On device/macbookair7-1/hda-verification from 41a6512c6, reviewed
main 6c8d5ff62. Sample only the observed check 208 readback of 1
while reset remains asserted. Retain the original failure, one
acknowledgement and all guards. No release based on a later sample.
Bound and timestamp the reads, report on the halted panel and test
delayed clear, reassertion, persistence and interrupted observation.

### Air7,1 v15 SDIN0 sampling rehearsal

Only check 208 with the exact immediate readback 1 enters the sampler.
The first readback remains adjacent to the one 16-bit acknowledgement.
The sampler targets 100, 250, 500, 1000, 2000 and 4000 us from just
after that readback. Each row on the halt screen shows the actual
before/after time bounds in microseconds and decimal STATESTS.
Photograph the whole screen, including the sample stop reason.
Complete describes sampling only. Check 208 still halts with DMA
inhibited and reset asserted, even if all later samples are zero.
No USB session is expected on containment. A zero followed by a one
would demonstrate reassertion. All ones cannot exclude transitions
between reads.

Ownership, timing, control or wake changes stop observation, as do
other status bits. No new writes, reset release or acknowledgement
retries. The 10 ms reset-low observation deadline remains in force.
The host model covered persistent, late clear, reassertion, other
bits, wake enable and reset drift, SMI, ownership loss, delay failure,
clock stall and deadline overrun. All 508 focused tests passed.
Native readings pending.

### Air7,1 native timed SDIN0 return

Release 85a895abfdea8ee5 at 91c4e933e. The local photograph shows
check 208, before=1 ack=1 after=1 release=unread. Sampling completed.
All six STATESTS reads returned 1 at 160–161, 310–311, 561–562,
1060–1061, 2061–2062 and 4062–4063 us after immediate readback.
No clear was observed. These discrete samples cannot distinguish
continuous assertion from clearing and reasserting between reads.
The single acknowledgement was not retried. Stage 2 halted as
required with DMA inhibited, reset asserted and zero recovery
commands. Link recovery and D3 remain blocked. Review the PCH
acknowledgement rules during reset before changing the sequence.

EFI helper loaded. No new USB session was expected on this halt.
Photo and EFI evidence archived locally. Both replays matched,
358 previous files unchanged, USB clean, current and recovery images
verified, Ubuntu default and used request cleared.

### Air7,1 pre-reset acknowledgement objective

On device/macbookair7-1/hda-verification from c9814dd75, reviewed
main 6c8d5ff62. Isolate a v16 terminal profile for one SDIN0
acknowledgement with CRST high after confirmed DMA inhibition.
Require clear readback before assertion, during reset and before
release. Preserve the wake, timing, ownership and recovery guards,
timed failure observations and prior evidence. Test and collect
the new ordering separately. No D3 or active audio changes.

### Air7,1 v16 pre-reset acknowledgement rehearsal

[Intel 9 Series PCH datasheet](https://www.intel.com.tw/content/dam/www/public/us/en/documents/datasheets/9-series-chipset-pch-datasheet.pdf#page=638)
17.1.2.6 note 3 restricts MMIO writes during reset to GCTL.
Section 17.1.2.8 defines the SDIN flags as write-one-to-clear.
The docking example in 5.24.1.2 describes clearing before release,
but the register restriction and native check 208 argue against an
in-reset write here. The device table lists 8CA0, while this Air
has Wildcat Point-LP 9CA0 rev 03. Direct confirmation is pending.
[Linux v6.12 HDA reset](https://github.com/torvalds/linux/blob/v6.12/sound/hda/hdac_controller.c#L499-L529)
checks CRST before clearing status and entering link reset.

The isolated --intel-gt-vcs1-preack-air71 image only acknowledges
captured SDIN0 with GCTL 1, WAKEEN 0, engines idle and command 2.
Require immediate zero, another zero after 100 us, full quiet DMA
and controller revalidation, and a final zero at assertion. Check
again while held and immediately before release. Preserve the fresh
presence event, leave mastering disabled and require v15 identity,
power and route checks. No D3, broad mask, retry or in-reset clear.
A mismatch at check 208 still halts after read-only samples.
On the new air71-preack line, high is the delayed pre-assertion
sample and held is the in-reset sample. Both must be zero.
Photograph all halt lines. Checks 101–106 cover ownership, GCTL,
WAKEEN, delay/ownership, reassertion and full quiet revalidation.
107 is the last status check before assertion. 207 in stage 2
now means an unexpected nonzero status while reset is asserted.

510 focused tests passed. The host model enforces the order and
single write, including delayed clear, reassertion, engine and DMA
address drift, SMI and lost presence. Compiled reset path reviewed.

### Air7,1 v16 native pre-reset acknowledgement and recovery

Release cd05575f8faf88c6 at f31b406ad, session
session-000662f571f8b345-00 on 6ADA-85BB. Both logs verify
check 0, one acknowledgement, before 1, after 0, high 0, held 0,
release 0. Reset low 1161 us, settle 2058 us, fresh SDIN0 1.
Audio 80–87 and 89 recorded. This order worked on 9CA0 rev 03.
Stage 8 completed with command 2, 484 commands, zero recovery SETs
and no GPIO or route differences in either inventory. Format replay
was unnecessary and remains untested on hardware.

Strict collection returned 1 because the first post-reset power
sample on nodes 02, 06 and 07 was 0x30 (requested D0, actual D3).
All three reached 0x00 by the second sample. All 24 final power
readings matched the pre-reset baseline including 03 at 0x33.
Both archive replays reproduced the strict rejection. Checked
preack_result, audio_progress and both power inventories separately.
Keep the rejection and D3 block. Next bound convergence with timed
GETs before inventory and require stable final confirmation.

Exit snapshot verified, prior 358 files intact, USB clean. Service
verified current and recovery images and Ubuntu default. Used ticket
cleared. No trial armed.

### Air7,1 timed codec recovery objective

On device/macbookair7-1/hda-verification from 7184f2e4b, reviewed
main 6c8d5ff62. Extend v16 with bounded GET-only timing for nodes
02, 06 and 07 following the same single reset and identity checks.
Require consecutive D0 observations and both complete inventories.
Keep prior evidence strict, no D3 or new device writes.

### Air7,1 v16 timed widget rehearsal

Same --intel-gt-vcs1-preack-air71 profile and one reset. Records
marked widget_timing require identical air71-settle rows in both
logs. The three triples are nodes 02, 06, 07 in order. Each gives
GET start and finish in microseconds from the first confirmed
CRST-high readback, then the raw decimal power response. Identity
and display checkpoints precede polling. A first sample in D0
provides an upper bound only. Otherwise retain the last observed
D3 and first D0 intervals. Do not infer an exact transition time.

Allow only 48 (requested D0, actual D3) followed by 0. Any regression
or unexpected response fails. Require three consecutive all-zero
sweeps separated by at least 1 ms, with at most 32 sweeps and a
100 ms deadline from release. Both later 24-node power inventories
and route comparisons remain mandatory. A transient disqualifies
format replay. No power SETs or D3hot. One run establishes repeated
observations within that reset only.

510 focused tests passed with simulated staggered recovery, timeout,
power regression, invalid response, late inventory drift, corrupted
timing and mismatched logs. Native timing pending.

### Air7,1 v16 timed widget native pass

Release 7fe0f925f92c395d at 9c98919c8, session
session-000662f5a74218e9-00 on 6ADA-85BB. Both logs and archive
replays agree. GET intervals in microseconds after reset release
bound the observations, not the exact transition times.

| Node | Last actual D3, requested D0 | First D0 |
| --- | --- | --- |
| 02 | 4807–5216 | 7051–7466 |
| 06 | 7467–7882 | 9716–10133 |
| 07 | 7883–8299 | 10134–10549 |

Five sweeps. All three reported D0 in the last three, ending at
10549, 12800 and 15049 us. Both subsequent 24-node power inventories
and both GPIO and route scans matched baseline. One acknowledgement,
clear before and during reset, fresh SDIN0 after release. Low 1161 us,
settle 2059 us, stage 8, command 2, 499 commands, zero recovery SETs.
This confirms stability within one reset. Repeat unchanged to check
independent recovery before considering D3hot. No D3hot attempted.

32/32 coordinated waits passed, package C3 zero throughout. Verified
exit snapshot, 360 previous files intact, USB clean. Service verified
current and recovery images, Ubuntu default and used ticket cleared.

### Air7,1 unchanged stabilization repeat stopped before reset

Release b49f4d1e2a807fba used identical executable payloads to
7fe0f925f92c395d with a distinct EFI trace. Operator reported a hard
reset. The local photo shows Audio 80–82 and stage 1, check 208,
before=1 ack=1 after=1, high/held/release unread, commands=0.
The single SDIN0 acknowledgement was issued before reset. Unlike
the previous successful immediate zero, the first read returned 1.
All six subsequent samples were zero from 160–161 through 4061–4062 us
after the immediate readback. This bounds the first observed clear
without establishing its exact time or cause. The failure remained
latched. No second acknowledgement or link reset was attempted.

No repeat widget timing exists. The first archive still verifies
15049 us for three confirmations. Independent replication remains
pending. Investigate the immediate-to-clear interval under the same
ownership and event checks before revising admission. No D3hot.

The EFI helper loaded. Both replays confirmed no new USB session
or exit snapshot. Photo, trace and comparison retained locally.
362 prior files unchanged, USB clean. Service verified current and
recovery images, Ubuntu default and used request cleared.

### Air7,1 bounded SDIN0 settling objective

On device/macbookair7-1/hda-verification from 1449a1419, reviewed
main 6c8d5ff62. Reuse the v16 single pre-reset acknowledgement and
guarded read-only samples. Test whether an initial 1 clears by the
first delayed sample and stays clear across all six observations.
Keep ownership, deadline, DMA, wake and full inventory checks, with
no retry writes or D3hot. Require paired timing evidence.

### Air7,1 v16 bounded SDIN0 acknowledgement rehearsal

The v16 pre-reset profile still writes only the captured SDIN0 bit
once with mastering inhibited. Immediate zero follows the original
path. Only an immediate 1 before reset can enter delayed admission.
Require the first delayed read to finish by 500 us and all six
reads to be zero. Targets are 100, 250, 500, 1000, 2000 and 4000 us
after immediate readback, with a 5000 us final limit. These bounds
are trial choices based on the previous photo. The samples cannot
rule out a transition between reads.

Require both guards around every sample and the final ownership
check. Preserve the 10 ms transaction guard, subsequent 100 us check,
quiet controller and firmware DMA address comparison, zero at reset
assertion and during reset, fresh presence after release, and all
widget timing and inventory checks. A nonzero delayed sample remains
terminal even if it clears later. No additional acknowledgement or
power writes. D3hot remains blocked.

Records marked ack_wait require paired immediate or delayed evidence
including every time bound and value. Earlier records remain strict.
510 focused tests passed. The model covered a first zero at 160 us,
late clearance, reassertion, other bits, SMI, lost ownership, timing
failures and DMA drift. Both modeled success paths replayed. The
compiled pre-reset path contains a single 16-bit status write.
Native outcome pending. Photograph any halt including all sample rows.

### Air7,1 bounded profile native pass on immediate clearance

Release 4dd597303e5bdb3f at d7dc69be6, session
session-000662f5df2ae3b2-00. Both logs show a single acknowledgement,
immediate zero, samples=0 settled=0, clear through reset and fresh
SDIN0 after release. The delayed admission branch was not exercised.
Low 1161 us, settle 2059 us. Stage 8, DMA inhibited, 499 commands,
zero recovery SETs. Both 24-node power and route inventories matched.

First D0 GET windows after release in microseconds were 7029–7446
for 02, 9697–10112 for 06 and 10113–10529 for 07. Three all-zero
sweeps ended at 10529, 12781 and 15029 us. Compared with independent
release 7fe0f925f92c395d, both took five sweeps and the third
confirmation ended 20 us earlier this time. The two completed
resets show consistent recovery on immediate clearance only.
Retain the intervening stage 1 halt as separate evidence. Repeat
unchanged for a naturally delayed readback. D3hot remains blocked.

All 32 waits passed with zero package C3 ticks. Verified exit,
both replays and distinct EFI nonce. All 362 prior files unchanged,
USB clean, current and recovery verified, Ubuntu default and ticket
cleared.

### Air7,1 unchanged bounded acknowledgement repeat

Release 449cc3a37067455c at 9f908d5e1, session
session-000662f6041004ea-00. Identical binaries and options, new
release ID only. Both logs again recorded immediate clearance after
one acknowledgement, zero wait samples, high=0 held=0 and fresh
SDIN0 on release. Stage 8 completed in 499 commands with zero SETs.
The third consecutive all-D0 confirmation ended at 15028 us after
release, 1 us earlier than the preceding run. All 32 idle rounds
passed with zero package C3 ticks. Verified exit and both archive
replays. All 364 prior files unchanged, USB clean, recovery verified,
Ubuntu default and one-time request cleared.

Two bounded trials have now taken the immediate path. Native delayed
clearance remains unverified. Keep D3hot blocked and preserve the
single acknowledgement and ownership gates.

### Air7,1 delayed acknowledgement confirmed on hardware

Release a20a448a15291ac8 at fef0344ac, session
session-000662f65f23b156-00. Same diagnostic binaries as
449cc3a37067455c. Both logs recorded STATESTS=1 immediately after
the single acknowledgement, then zero in six read-only windows
at 160–161, 310–311, 561–562, 1060–1062, 2060–2061 and
4060–4061 us. The exact clearance instant is unknown. Both logs
reported samples=6 settled=1, high=0 held=0 and fresh SDIN0 on
release. Keep the ownership gates and the full six-sample check.

CRST low 1161 us, settle 2059 us. Stage 8 completed with DMA
inhibited, 499 commands and no recovery SETs. Power and routes
matched. Third consecutive all-D0 confirmation at 15029 us,
1 us later than the preceding immediate-clearance run. This
validates the delayed path for link reset in D0 only. Controller
D3hot remains untested and requires separate qualification.

All 32 waits passed with zero package C3 ticks. Exit verified,
both archive replays passed. Before launch, 16 old sessions were
archived to keep the active baseline within the 128-session guard.
All 37 archived files match their local copies after return.
All 329 prior workspace files unchanged, USB clean, Ubuntu default
and recovery verified, one-time request cleared.

### Air7,1 isolated controller D3hot qualification scope

Base 1702be66f with main inspected at 95159fd9b. Separate v17
diagnostic only, no Home change. Test a single 00:1b.0 PMCSR
round trip with CRST asserted, DMA and decode inhibited, after the
existing 32 coordinated waits and AP retirement. Record matched
BSP-awake package counter windows around the transition. These
windows cannot establish idle savings. Require verified D0, BAR,
command, wake, link and codec recovery before declaring success.

#### v17 procedure and evidence

The isolated --intel-gt-vcs1-d3hot-air71 image requires the tested
v16 ownership, quiet inventory and SDIN0 sequence. Hold link reset,
verify PM capability C843 and PMCSR 0008, turn Command 2 to 0.
Require PMCSR 0008/000B/0008 with two halfword stores, PME disabled
and clear. Wait at least 12 ms after each PM store before examining
configuration. A changed owner, SMI, BAR drift, unexpected PME or
uncertain completion stops the transaction. No speculative retries.
With verified ownership, return to D0 even on a bad middle counter
sample. Require D0 and decode readback before accessing HDA MMIO.
Leave bus mastering inhibited until machine reset. Retain the v16
codec checks and the single constrained muted format repair.

The existing low_us reports the pre-cycle reset hold. The new held
field includes the three 10 ms active-BSP windows and both quiet
times before link release. Both logs must match. No coordinated
wait occurs in D3hot. Do not combine these readings with earlier
AP samples to claim savings. A halt requires a photo of the phase,
PMCSR and stage followed by a restart into Ubuntu.

512 focused tests passed including dropped decode and power writes,
deadline and counter failures, SMI, PME, identity, reset and wake
drift. Both SDIN0 cases and both blitter entry states replayed.
PCH, RTC and handoff checks passed. Native validation pending.

#### v17 native D3hot round trip

Release 596c2a540542b1aa at 15ddb55f2, session
session-000662f68a2c9a22-00 on 6ADA-85BB. Both logs show phase 6,
two PMCSR stores, readbacks 0008/000B/0008, 12001 us quiet time
each way, 56071 us total reset hold. SDIN0 cleared immediately and
returned after release. Command ended at 2 with DMA inhibited.
Stage 8 completed with 499 commands, zero recovery SETs, matching
power and route inventories and three all-D0 confirmations by
15029 us after release, identical to the prior D0 reset trial.

Package C2 and C3 each recorded zero ticks in the 10002/10004/10004 us
active-BSP windows. All 32 coordinated waits passed with zero package
C3 before the power cycle. This verifies one isolated round trip with
the boot processor awake. Measuring the effect on idle requires
separate coordinated D0/D3hot/D0 waits with independent wake protection
and guarded restoration. No runtime audio or DMA restart is qualified.

Exit verified and both archives replayed. All 331 prior workspace
files unchanged, USB clean, Ubuntu default and recovery verified,
one-time request cleared.

### Air7,1 coordinated D3hot comparison scope

Base 4fe688940, main inspected at 95159fd9b. Separate v18 diagnostic.
Retain the first 32 waits, graphics rollback and timer handback.
Keep the three peers in their dedicated command loops for three
additional C7s requests under a separately proved LAPIC and RTC lease.
Compare package C2/C3 within the D0, D3hot and restored D0 windows
of one v17 controller cycle. Require peer retirement and timer and
codec handback before starting devices. No Home changes.

#### v18 bounded measurement protocol

Use --intel-gt-vcs1-d3idle-air71 only on the Air7,1 trial USB.
The first 32 waits and both GPU rollback checks remain mandatory.
Before issuing more commands, verify all three peers acknowledge
sequence 32 with matching configuration and no early return.
After the route inventory and before the link reset, reprove the
private timer with 33 deliveries and check two independent RTC
edges. Require age below 400 ms and all three peers before a wait.

Commands 33, 34 and 35 request C7s on all four logical processors.
PMCSR must read 0008, 000B and 0008 respectively on both sides of
each wait. The link stays in reset with DMA and memory decode off.
The original two 12 ms transition quiet periods remain. No retry.
A failed middle wait skips the final wait and still attempts guarded
D0 recovery when ownership remains verified. Require the final RTC
edge, timer restoration, codec evidence and terminal retirement of
all three APs before acceptance.

Use the nested air71-coord-row package counters divided by that
row's TSC. The outer air71-d3-window counters include coordination
overhead. This is one sample per state with the audio link held in
reset. It cannot establish a normal Home power policy.

514 focused tests passed including a simulated second timer lease
with 12 failure cases, power transaction and mismatched log tests.
Both blitter states and immediate and delayed SDIN0 replays passed.
Physical validation pending.

#### v18 native coordinated D0 / D3hot / D0 result

Release bcf59c6c11f225a1 at a52e9bd50, session
session-000662f7fd18226c-00. Both logs agree. All 32 preceding
waits passed, followed by three 10038 us C7s waits with all peers,
local timer wake and no backup wake. Both physical cores recorded
over 99% core C7 residency in each interval.

| Sequence | Controller | Package C2 ticks / TSC | Package C2 | Package C3 |
| --- | --- | --- | --- | --- |
| 33 | D0 | 15944976 / 16058048 | 99.296% | 0 |
| 34 | D3hot | 15948176 / 16058308 | 99.314% | 0 |
| 35 | D0 restored | 15947648 / 16058864 | 99.307% | 0 |

Package C6 and C7 also stayed at zero. Changing 00:1b.0 alone
with the link already held in reset did not enable package C3
in this comparison. One interval per state cannot resolve a small
effect or exclude another simultaneous constraint.

Both PM waits took 12000 us, total reset hold 56392 us. D0 and
decode restored with DMA inhibited. SDIN0 cleared immediately.
All three widgets confirmed D0 by 15049 us, no recovery SETs,
power and routes matched. Second timer delivered 36 of 36, RTC
gaps 999970 and 999982 us, clean handback and all APs retired.
Verified exit and both archive replays. All 333 prior workspace
files unchanged, USB clean, Ubuntu default and recovery verified,
one-time request cleared.

### Air7,1 PCIe and panel constraints scope

Base a52e9bd50 with main inspected at 4eaaa7dbf. Instrument the
existing v11 BCS observer only. No new power, link, codec, display
or wake writes. Read PCIe capabilities, negotiated links and bridge
routing at the four existing scan boundaries. Pair with the active
plane and frame counter. Inspect inherited power well requests,
low-power watermarks and panel self refresh after graphics return.
Keep live LTR and link residency distinct from configuration.

The saved Ubuntu configuration suggests a Thunderbolt L1 constraint.
For 00:1c.4 to 05:00.0 the advertised exit bound plus one switch
hop is 17 us, above the 4 us tolerance of 07:00.0. Both Thunderbolt
links have L1 off. Camera, Wi-Fi and NVMe have L1 on. See the
[Linux latency calculation](https://github.com/torvalds/linux/blob/master/drivers/pci/pcie/aspm.c#L560-L620).
Verify against native observations before drawing conclusions.

Collect all 15 PCIe functions and pipe A at 0, 8, 24 and 32 waits.
Check frame deltas alongside package residency. Two post-handback
panel snapshots 20 ms apart describe the inherited configuration
and cannot establish panel activity during a wait. Neither ASPM
enablement nor a latency bound proves the cause of zero package C3.

### Air7,1 PCIe and panel constraints return

Release 215b8ce8974b449d at 93e8f8f67, session-000662fee440a64c-00.
All 32 waits passed without backup wake. Package C2 by TSC was
99.54%, 99.31%, 99.54% across the 8/16/8 blocks (99.42% overall).
Package C3/C6/C7 stayed zero. RC6 advanced in every wait. PCH command
6/2/6, VCS1 restored to 64, RTC and timer restored, all APs retired.

All 15 PCIe records matched across four boundaries. Both Thunderbolt
links had L1 disabled and the upstream bound and leaf tolerance
matched the predicted 17 and 4 us. Camera, Wi-Fi and NVMe had L1
enabled. Pipe A advanced 5/10/5 frames. Both samples after graphics
return showed the first well request asserted, all three low-power
watermarks zero and PSR control/status zero. Neither live LTR nor
actual link residency was measured. Check panel capabilities and
display power prerequisites before changing policy. Keep L1 unchanged.

Exit verified and replayed from both archives. All 335 prior files
unchanged, USB clean, used ticket cleared, recovery and Ubuntu default
verified. No further boot armed.

### Air7,1 inherited panel and watermark audit

Use the existing v11 constraints run, with no new mappings, AUX
transactions in SrvrOS or changes to display or PCIe policy. Decode
the four requestors in [i915 order](https://github.com/torvalds/linux/blob/master/drivers/gpu/drm/i915/display/intel_display_power_well.c)
as BIOS, driver, KVMR and debug. The previous snapshots had only the
BIOS request set. Preserve it. Require WM0 A/B/C, sprite LP1..3 and
WM_MISC to agree around PSR and between the two post-handback reads.
See [register fields](https://github.com/torvalds/linux/blob/master/drivers/gpu/drm/i915/display/i9xx_wm_regs.h).

The internal EDID describes 1366x768 at 72000 kHz with 1500x800
totals, matching the inherited geometry. For the unscaled 32-bit
primary plane, [i915 watermark arithmetic](https://github.com/torvalds/linux/blob/master/drivers/gpu/drm/i915/display/i9xx_wm.c)
uses 64-byte blocks plus two guard entries. WM0 uses pixel demand
over the latency interval. Low-power levels use the smaller of
that estimate and whole lines including one extra line. Require
valid platform latencies, active plane and FIFO limits, cursor and
sprite accounting and safe update sequencing before considering
writes. Zero LP registers do not provide latency values. Check
the panel's [DPCD PSR support](https://github.com/torvalds/linux/blob/master/include/drm/display/drm_dp.h)
separately from source enablement. Neither EDID nor PSR control
alone establishes sink support.

### Air7,1 inherited panel and watermark return

Release fbfc8dd97c8d43db at 8cffbed4d, session-000662ff9bd5de6b-00.
Internal AUX A DPCD 0x70..71 and 0x170 were zero. The global status
read returned ENODEV, but connector eDP-1 confirmed no PSR or panel
replay. Exclude PSR on this sink. Ubuntu reported zero display-well
users with pipe A active in the always-on domain. This count alone
does not establish the physical well state.

Both native post-handback samples showed the well on with only the
BIOS request set. Each pipe had WM0 primary/sprite/cursor 120/120/56.
All LP and sprite LP registers and WM_MISC were zero. Ubuntu reported
2/25/45/65/80 us at WM0..4 for all three plane classes. The primary
estimate above gives 11/115/205/295/344 blocks for the 72 MHz mode.
These are arithmetic estimates, not approved register settings.
Check well dependencies, alternate requestors and restoration before
testing firmware request release. Keep watermark changes separate.

All 32 waits passed, RC6 advanced throughout and package C2 was
99.42% with no C3/C6/C7. Frame deltas 5/10/4. Thunderbolt unchanged.
Timers and VCS1 restored, peers retired. Verified exit and both
archive replays, 337 prior files unchanged, USB clean, used request
cleared, recovery and Ubuntu default verified.

### Air7,1 display well release prerequisites

Keep the BIOS request asserted for the v11 comparison. No well,
watermark, Thunderbolt or interrupt register writes in the added
observer. Collect baseline package residency across 32 waits. After
handoff, bracket VGA, DDI A-E, display audio pin and B/C ISR, IMR,
IIR and IER observations with the existing well and watermark reads.
Require six retired read-only aliases per sample. Preserve changes
and pending interrupts in the evidence. No interrupt acknowledgement.

[The Broadwell domain map](https://github.com/torvalds/linux/blob/master/drivers/gpu/drm/i915/display/intel_display_power_map.c)
leaves pipe A and eDP outside the switchable well but includes
display audio and pipes B/C. Display audio was quiet in D0, with
bus mastering restored on handback. Its earlier lease does not
cover a power cycle. [Interrupt handling](https://github.com/torvalds/linux/blob/master/drivers/gpu/drm/i915/display/intel_display_irq.c)
also requires an account of B/C mask, enable and pending state.
Stable post-handback readings cannot guarantee exclusive ownership
during the waits.

Before testing physical gating, verify a reversible request transfer
while continuously powered. The [i915 transfer](https://github.com/torvalds/linux/blob/master/drivers/gpu/drm/i915/display/intel_display_power_well.c)
asserts the driver request before clearing BIOS. Separately prove
that firmware request reassertion works before dropping driver cover.
A future off interval needs exclusive display/audio access, suppression
of accesses to powered-down blocks, bounded transition checks, and
verification of interrupt, audio and display state after repower.
No live transfer, off interval or restoration is qualified by this run.

### Air7,1 display well dependency return

Release e0faa571e0610ab8 at 8adb18fee, session-000662ffba88350b-00.
Both post-handback snapshots (672 and 21353 us) agreed. Only DDI A
enabled, VGA disabled, audio output bits zero. B/C ISR, IIR and IER
zero, both IMRs all ones. Display audio quiet in D0, command 6/2/2/6
and lease returned. BIOS alone requested the well throughout the
snapshots. Six aliases retired per sample. Watermarks and all four
PCIe link comparisons matched fbfc8dd97c8d43db.

All 32 waits passed without backup. Package C2 99.42%, C3/C6/C7
zero, RC6 advanced in every wait, frame deltas 5/10/5. Guarded idle
blitter disable completed once. VCS1, timer and RTC restored and
peers retired. Both archives replayed, exit verified, all 339 prior
files unchanged, USB clean, ticket cleared, recovery and Ubuntu
default verified.

No request transfer or physical power cycle occurred. Next isolate
a continuously powered transfer with overlapping requests and
verified BIOS handback. Recheck dependencies under exclusive access
before any transfer. Keep physical gating separate.

### Air7,1 continuously powered request transfer

Use the isolated v19 transfer profile after the v11 well dependency
baseline e0faa571e0610ab8. The 32 idle waits finish before transfer.
No physical gating or change to watermark or Thunderbolt policy.
No transfer from Home, v11 or the PCH D3 profiles.

Require two matching baseline captures, acquire exclusive display
access and repeat the dependency checks. Use one temporary writable
UC/NX alias of the control page. Only the request bits at 0x45404
and 0x45400 may change. Follow the overlapping driver acquisition
in [i915](https://github.com/torvalds/linux/blob/master/drivers/gpu/drm/i915/display/intel_display_power_well.c)
and test the reverse handback separately on this machine. Require
four ON indications, no other requestors, and recheck the covering
request immediately before either clear. Check driver-only ownership
again after 100 us. Refuse to advance after 10 ms. On uncertain
restoration retain cover and halt. Photograph step 84 or 85 and
restart into Ubuntu if the trial stops.

Require matching boot and exit transfer receipts with states
1,3,2,3,1 (firmware, overlap, driver, overlap, firmware), four
writes, restored=1, verified=1 and pass=1. Retirement of the writable
alias and two more read-only checks separated by 20 ms precede
release of display ownership. These samples cannot exclude an
arbitrarily short hardware glitch. Check the panel visually as well.

### Air7,1 powered transfer return

Release 7ca10d43aff637e2 at 71a7ee15c, session-00066300a358e030-00.
Boot and exit agreed on 1,3,2,3,1, four writes, restored=1,
verified=1 and pass=1. Firmware handback and the two subsequent
dependency checks passed. No physical gating attempted. Ubuntu
returned automatically. The operator did not watch the panel,
so visual continuity remains unconfirmed.

All 32 pre-transfer waits passed without backup. Package C2 99.42%,
C3/C6/C7 zero, RC6 advanced in each wait. PCIe link comparisons
and watermarks matched the preceding well baseline. These waits
cannot measure savings from transfer or physical gating.

The original timer collector expected 80 then 90. Require the exact
intermediate step 84 only for the transfer profile. Unchanged boot
and exit digests verified, both archives and the prior v11 session
replayed. USB clean with 341 prior files unchanged, used request
cleared, Ubuntu default and recovery verified. Repeat attended to
check the screen before investigating physical gating.

### Air7,1 attended transfer repeat

Manual repeat of 7ca10d43aff637e2, session-00066300bbe78a7b-00.
The operator saw console text, a brief black screen, then console
text and reboot. Visual continuity remains unresolved. Both logs
showed 1,3,2,3,1 with four writes, restoration and verification.
Both dependency samples matched. No physical power-down requested.
The repeat reused the EFI nonce and trace. Identify it by its new
USB session against the reconstructed first-return baseline. Both
archives verified, 343 prior files unchanged, USB clean and no
one-shot selection pending.

The exact image calls air_timer_early (including step 84) before
console_init and intel_observation_report. Console initialization
clears the framebuffer. Step 84 in the logs cannot serve as a
visible timing marker. A clear is a plausible explanation only.
Before gating, isolate the transfer from console initialization
with a persistent visual reference, distinct visible checkpoints
and a matched no-transfer control.

### Air7,1 attended blackout comparison

Use the v19 transfer profile. After timer and graphics retirement
and two baseline samples, start the scaled console once. The guest
displays instructions for six seconds. Watch the two rows of # signs.
Keep AC and the workspace USB connected. Record the last visible
label if the bar disappears. A phone video can help locate a short
blank. If stalled for a minute, photograph the screen and restart
into Ubuntu.

* A shows Before and After around a zero-write control with the
  same display exclusion, mapping, 100 us hold and dependency checks.
* B shows Before and After around one guarded 1,3,2,3,1 transfer.
  All reading pauses are outside the transfer. Refuse B if the
  marker or control checks fail.
* C announces the normal console clear three seconds in advance.
  The bar should disappear here. The new console confirms the clear
  before USB save and automatic return.

Require seven ordered paint and timing records in both logs, the
five firmware-only control samples and the original transfer and
handback evidence. The marker is never deliberately cleared between
A and B. Console paint counts cannot establish physical continuity.
Report early blanking, A, B, C or uncertain separately. No physical
gating, watermark or Thunderbolt changes.

### Air7,1 marked comparison return

Release c51ca2f388889670 at f03bfd903, session-00066300df7d50aa-00.
Both logs recorded all seven timed checkpoints. A held BIOS only,
zero writes. B recorded 1,3,2,3,1 with four writes, restoration and
dependency verification. Gaps between the end of Before and the
start of After were 22.488 ms for A and 22.546 ms for B. The
interval between the end of the warning and the post-clear marker
was 9.395 ms. These are software timings, not blackout durations.

All 32 prior waits passed. Package C2 99.42%, C3/C6/C7 zero and
RC6 advanced in every round. Watermarks and PCIe link configurations
matched the prior run. No physical gating attempted. Exit and both
archive replays verified, all 345 prior files unchanged, USB clean,
used request cleared, Ubuntu default and recovery verified.

The operator confirmed that the marker stayed visible throughout A
and B and disappeared only at the planned console clear in C.
This confirms visual continuity during the powered transfer on this
run. The earlier brief blackout is consistent with console startup.
Physical power-down and recovery remain untested.

### Air7,1 physical well qualification, display audio

Keep the v19 well powered. The last four display audio snapshots
showed PCI command 6, 2, 2, 6 and GCTL 1. The final state allows
bus mastering and leaves the link out of reset. The onboard audio
recovery test at 00:1b.0 does not establish recovery for 00:03.0.
The [Broadwell domain map](https://github.com/torvalds/linux/blob/master/drivers/gpu/drm/i915/display/intel_display_power_map.c)
places display audio in this well. Review the [HDA shutdown sequence](https://github.com/torvalds/linux/blob/master/sound/hda/controllers/intel.c)
before testing link reset or removing the last request.

Measure package C2/C3 and deeper counters in the existing 32
coordinated waits. These provide a powered baseline only. Once the
processors and graphics lease have retired, repeat the marked A/B/C
test above. Under display exclusion, bracket A and B with separate
read-only UC mappings of the original display audio endpoint.
Require two complete idle samples per mapping and verify retirement.
Read WAKEEN, STATESTS, GSTS, INTSTS, SSYNC, CORBSTS, RIRBSTS, ICIS
and all three stream status bytes without acknowledging anything.
Require matched values across all four records in both logs.
Refuse on drift and retain exclusion on uncertain cleanup. Record
pending events for review even when stable. No new controller,
well, watermark or Thunderbolt writes.

Before physical gating, establish how to preserve pending events,
quiesce this link and restore it with the well still powered.
Separately verify recovery of affected display state. A quiet
status snapshot alone cannot qualify power removal. Keep watching
the marker through C and report any flicker or blanking.

### Air7,1 powered display audio qualification return

Release 4fc1467c9174892a at 0249497be. Sessions
session-000663012b7c6c0d-00 and session-0006630136dee5ba-00.
Ubuntu started between runs. The operator selected the repeat
manually and confirmed marker visibility until C. The two sessions
share the last available EFI trace. Each boot and exit log pair
independently verified the control, transfer, restoration and all
seven checkpoints. Both archived replays matched. All 349 previous
files were intact, USB check clean, used ticket cleared, Ubuntu
default and recovery verified.

Both runs completed 32 waits, package C2 99.4237% and 99.4238%,
package C3 zero. The well remained powered. Across 16 display audio
passes, command 6, PM 0, GCTL 1, STATESTS 1 and ICIS 2 held steady.
WAKEEN, GSTS, INTSTS, SSYNC, CORBSTS, RIRBSTS and all three stream
status bytes were zero. No events acknowledged. Next identify the
retained immediate command and response without clearing status,
then qualify event handling and link recovery with power held.
Physical shutdown, restoration after power loss and its effect on
package residency remain untested.

### Air7,1 retained display audio transaction and link recovery baseline

Use the powered v19 comparison on this unit only. The Ubuntu codec
listing identifies the HDMI endpoint at address 0 as 0x80862808,
revision 0x100000. These are independent comparison values. The
analog codec at 00:1b.0 has different IDs and a separate reset path.

At each of the four display audio snapshots, inspect IC and IR
twice per census pass after checking the three streams, disabled
rings, position DMA, interrupts, WAKEEN 0, STATESTS 1 and ICIS 2.
Revalidate the read-only mapping, idle status and immediate status
around the pair. Record ring size selections and interrupt count
for the restoration comparison. Require all 16 pairs to match in
both logs. Preserve unknown transactions verbatim. A matching root
GET_PARAMETER does not establish the identity of the caller.

Keep the well on. Use the existing in-guest A/B/C checklist and
32 coordinated waits. No display HDA acknowledgement, command,
reset, PCI write or power change in this new reader. Do not infer
link recovery from the powered request handback.

For a subsequent reset, first establish an exclusive display audio
lease with bus mastering inhibited and a reproducible response.
Verify codec settings and SDIN0 event handling under that lease.
Preserve pending events if ownership or provenance is uncertain.
Require an isolated reset profile, the same powered display checks,
bounded reset and discovery waits, restoration of codec settings,
reply, ring context and interrupt state, and a fresh idle census
before returning PCI command ownership. Retain exclusion on
uncertain recovery. Physical well removal remains out of scope.

### Air7,1 retained display audio transaction return

Release 5a101871697b1f59 at e5afd21ed, session-000663015b871cf6-00.
All 16 IC/IR pairs matched across control and transfer. Both logs
recorded 0x00878100 and response 0, ICIS 2, STATESTS 1, WAKEEN 0,
CORBSIZE and RIRBSIZE 0x42, RINTCNT 0. The Ubuntu Broadwell HDMI
codec lists node 8 as vendor defined. The [Intel HDMI codec driver](https://github.com/torvalds/linux/blob/077ab8985ee278c3d8618182d335b0f0cd919e16/sound/hda/codecs/hdmi/intelhdmi.c#L27-L64)
identifies verb 0x781 as a vendor SET with corresponding GET 0xf81.
The captured payload was zero. Bits 0 and 1 control additional
pins/converters and DP 1.2 features. Neither the latched payload
nor the zero response proves their current state or the caller.

Do not replay the SET to reconstruct a command latch. Before link
reset, qualify exclusive display audio ownership, pending event
preservation and handling of the retained valid reply. Then read
the live vendor parameter via codec 0, node 8, GET 0xf81 with
payload 0. Preserve unknown bits. No verbs issued, status cleared,
link reset or well power loss in this observation.

All 32 waits completed. Package C2 99.4232%, C3 zero. The firmware
request was restored with four stores. Both archive replays and
the exit snapshot verified. All 353 earlier files unchanged, USB
check clean, ticket cleared, Ubuntu default and recovery verified.

### Air7,1 exclusive display audio vendor GET

Isolated v20 Air7,1 EFI profile. Build the matched vendor image
with the same pins as the v19 return. Use the A/B/C guest checklist
with AC and the workspace USB attached. After B restores firmware
ownership and displays the HDMI notice, keep watching the marker
until C. Photograph a stall and restart into Ubuntu after a minute.

After all APs, timers and GT leases retire, require the powered
transfer, then take a fresh display exclusion token. Bind the same
00:03.0 endpoint, PCI command 6, D0, original BAR and subsystem,
unchanged SMI count, disabled rings, streams and interrupts.
Require the inherited 0x00878100/0 pair, sizes 66/66, threshold
zero, WAKEEN 0, STATESTS 1 and ICIS 2. Inhibit bus mastering with
a PCI command halfword write and repeat the census at command 2.
Under a single checked writable UC mapping, acknowledge only IRV,
issue codec 0 node 8 GET 0xf81 with payload zero once and wait
under 5 ms with a poll cap. Keep the new valid reply in place.
Never issue the prior SET, acknowledge STATESTS, reset the link
or remove the well request. Keep watermarks and Thunderbolt unchanged.

Retire the writer and verify the new pair, full idle state and
panel dependencies before restoring command 6. Recheck after
restoration. Halt with exclusion retained on uncertainty after
the first PCI write. Require both logs to agree on the original
16 pairs, the new raw value, PCI 6/2/6, five retired HDA mappings
and firmware handback. Decode bits 0 and 1 independently and keep
all other bits. The live vendor value and link recovery remain
unverified until their respective native trials.

### Air7,1 exclusive display audio vendor GET return

Release 515784dc54affe10 at b4256060c. Sessions
session-0006630197ab4ae0-00 and session-00066302e3d853bf-00,
with Ubuntu between them. Separate boot and exit pairs verified
against their own snapshots. Only the latest EFI trace remained
available for both replays.

In both runs, all 16 inherited pairs matched 0x00878100/0.
With bus mastering inhibited, GET 0x008f8100 returned 0 in 21 us.
The additional pin/converter and DP 1.2 feature bits were clear,
as were all other bits. Each run consumed one immediate reply,
left the GET response valid, preserved STATESTS 1 and WAKEEN 0,
retired five mappings and verified PCI command 6/2/6. No SET,
link reset or physical power removal. Both powered transfers
restored the firmware request. All seven software checkpoints
completed in each session.

Both runs completed 32 waits. Package C2 was 99.4217% and
99.4235%, package C3 zero. All 355 earlier files were intact.
Both external archive replays matched. USB check clean, used
request cleared, Ubuntu default and recovery verified.

Before a powered link reset, capture codec identity, active
widget and pin settings, power states and unsolicited event
configuration under the same exclusion. Establish how to handle
the pending SDIN0 event. Use the observed vendor value for the
post-reset comparison. Do not replay the inherited SET.

### Air7,1 powered HDMI codec state capture

Use the separate v21 widget profile on this unit. Keep the same
matched sources and v20 powered transfer, display exclusion and
PCI command 6/2/6 checks. Keep AC and workspace USB attached.
Watch the A/B/C marker, including the HDMI power, pins and events
notice after B. The planned clear is at C. Photograph a stall
after a minute and restart into Ubuntu.

Require the inherited transaction and opening vendor GET zero.
Read codec 0 identity and function group topology before walking
the advertised Broadwell output and pin nodes. The Ubuntu driver
exposes converters 2–4 and pins 5–7. Firmware may expose fewer.
Skip absent and vendor-defined slots. Do not enable hidden pins.
Record two passes of supported, requested and actual power states,
converter stream, format and digital control, pin capabilities,
defaults, controls, sense, output amp and connection selection
where supported, and unsolicited event enables and tags. Keep
raw responses, including any differences. The first connection
list word is a bounded sample. Do not trigger pin sensing.

Allow only the specified GETs. Consume only the verified previous
immediate response before each command. Preserve SDIN0 STATESTS
and leave a final valid vendor GET. Require completion within
5 ms per command and start no more widget reads at 75 ms, reserving
time for handback inside the 100 ms lease. At most 144 command
records. Stop on a disputed transfer without retries. Never
issue a SET, reset the link or switch off the well.

Require matching ordered transcripts in both logs, the closing
vendor response zero, balanced GET and acknowledgement counts,
verified PCI restoration and five retired display audio mappings.
Compare passes and review any drift or missing capabilities before
planning a separate link reset. Native evidence is pending.

### Air7,1 HDMI widget capture refusal

Release a9394f79cb3c243d at aa8b554c3, session-00066303198cce37-00.
The two logs agree. GET 0xf81 returned zero before and after
the survey. Codec ID 0x80862808, revision 0x100000, root range
0x10001 and AFG type 1 matched. AFG node 1 GET_PARAMETER 4
returned 0x00020002, advertising only nodes 2 and 3. The v21
minimum of four nodes stopped the first pass here. No widget
power states, pin settings or event configuration were obtained.
Do not infer the type of node 3 from Ubuntu's expanded layout.

Seven GETs and seven immediate acknowledgements, maximum 10 us.
PCI command 6/2/6, five mappings retired, valid closing reply,
STATESTS 1 and WAKEEN 0 preserved. Firmware request restored.
No SET, link reset or power removal. The refusal after marker 4
skipped the planned C sequence. All 32 raw idle rows passed,
package C2 99.4216%, C3 zero. The combined collector requires
step 90 PASS, so its CPU/GPU error reflects the later refusal.
Retain the incomplete result. Both archives replayed it. Exit
verified, 359 prior files intact, USB clean, ticket
cleared, Ubuntu default and recovery verified.

Next qualify the exact two-node range with capability reads
for nodes 2 and 3 before dispatching type-specific queries.
Keep the vendor value zero and leave hidden outputs disabled.

### Air7,1 two-node HDMI capture

The adapted v21 diagnostic requires the measured AFG range
0x00020002. At the start of each pass read both widget capability
words at nodes 2 and 3. Require one digital converter and one
digital pin in either order before issuing type-specific GETs.
Require identical capability words on the second pass. Preserve
both readings of dynamic settings for comparison. Skip unsupported
power, event, sense, amplifier and connection controls. No widget
queries to nodes 4–7. Node 8 remains limited to the vendor GET
bracketing the survey. Never enable additional outputs.

Use the same powered v21 exclusion, timeout and handback checks.
Keep AC and workspace USB attached and watch the marker through
the HDMI notice after B. Expect the planned clear at C and an
automatic return. Photograph a stall after a minute and restart
into Ubuntu. Verify both transcripts, including the discovered
roles, pin configuration and unsolicited events, power state,
zero vendor parameter and PCI restoration. An incomplete pass
does not qualify link reset.

Simulated checks covered both orders, missing optional controls,
invalid spans and roles, capability drift and changing power
readings. Native roles and settings remain to be measured.

### Air7,1 two-node HDMI capture return

Release 9b70ddb8eee5c51b at f7668770c, session-000663033b5c7dad-00.
One matching session, verified exit. Both passes matched, 56 GETs
and 56 immediate acknowledgements, maximum 11 us. Opening and
closing vendor parameters zero. Codec 0x80862808 revision 0x100000,
subsystem 0x80860101, AFG type 1, node range 0x00020002.

| Node | Role | Supported power | Power | Captured settings |
| --- | --- | --- | --- | --- |
| 1 | Function group | 0xc0000009 | 0x233 | Requested and actual D3, clock stop OK |
| 2 | Converter 0x6611 | 0x80000009 | 0x33 | Stream/channel 0, format 0x31, digital 0x800001 |
| 3 | Pin 0x40778d | 0x80000009 | 0x33 | Control 0x40, sense 0, unsolicited enable and tag zero |

Pin capabilities 0x09000094, default 0x18560010. Connection 0
selects the sole converter at node 2. Output amp left 0x00 and
right 0x80, reproducible in both passes. Preserve the asymmetry
and output enable when checking restoration. See the [HDA register definitions](https://github.com/torvalds/linux/blob/master/include/sound/hda_verbs.h).
The codec reported D3 while the PCI controller remained in D0.
STATESTS 1 persisted with WAKEEN 0. No wake acknowledgement,
SET, reset or well shutdown. PCI command 6/2/6, five display
audio mappings retired, firmware request restored. All seven
software checkpoints completed.

All 32 waits passed. Package C2 99.4212%, C3 zero. Both archive
replays verified. All 314 prior workspace files and both copies
of the 47 rotated files matched. USB clean, used request cleared,
Ubuntu default and recovery verified. Before resetting the link,
qualify SDIN0 event handling and ensure the captured settings can
be verified or restored while the display well remains powered.

### Powered HDMI wake and restoration qualification (v22)

Use the marked transfer with the display well continuously powered.
After firmware handback, require the same exclusive PCI 6/2/6 lease
and the exact 27 command/reply pairs from 9b70ddb8eee5c51b. Recheck
pin 3 reporting disabled and tag zero. Change only that disabled tag
to 62, read it back, restore zero and verify it. Repeat the full
snapshot including the unequal amp settings. Require a final zero
vendor response. An ignored tag write does not qualify. Stop on
uncertain ownership, transaction or restoration.

Only then acknowledge the inherited SDIN0 bit once, with the link
running and WAKEEN zero. This consumes an indication, which cannot
be restored like a setting. Sample immediately and poll read-only
at 25 us delays for at least 4 ms and under 10 ms. Reject any
observed return or persistent assertion without another write.
Verify both handback snapshots, all five mapping retirements and
both USB logs (59 GETs, two SETs and 61 immediate status clears).
The lease remains bounded at 100 ms, each command under 5 ms.

Watch the marker through A and B until the planned C clear. Capture
any halt. This checks one reversible codec setting and preservation
of the rest. It does not qualify recovery from reset, physical well
shutdown or package C3 entry. No hidden output, power, watermark
or Thunderbolt changes.

### v22 native return — powered HDMI qualification passed

Release `ecffe26975e87023`, source `6ebcbfac2`, single session
`session-00066303680cb71e-00`. Operator confirmed continuous marker
visibility until the planned C clear and automatic Ubuntu return.
Both logs and both archived replays agree. Firmware request restored,
PCI command 6/2/6, all five mappings retired. The disabled pin 3 tag
read back 0/62/0, both full snapshots matched the v21 baseline and
the final vendor GET returned zero. 59 GETs, two SETs, 61 immediate
status acknowledgements, longest command 17 us. The single SDIN0
acknowledgement cleared immediately with no reassertion observed in
4066 us. No wake enable or link reset.

All 32 timer wakes passed without backup. Package C2 99.4221%, C3
zero with the well powered. All 316 prior files unchanged, USB clean,
used request cleared, Ubuntu default and recovery verified. Next
qualify actual display audio link reset with the well held on.
Reconcile any new event separately and verify codec and controller
recovery against the captured configuration before considering
physical well shutdown.

### v23 powered display audio link reset trial

Scope this profile to the Air7,1 diagnostic on 6ADA-85BB. Keep the
firmware request asserted after the B transfer and keep display audio
in PCI D0. Repeat the v22 exclusive lease, disabled-tag round trip,
two exact codec snapshots and one SDIN0 acknowledgement. Require the
full clear observation, retire the audio mapping, repeat the well
dependency checks and remap with bus mastering still off. The 100 ms
lease includes these checks and recovery.

Write only GCTL.CRST once per edge. Check each transition within
5 ms, hold low for at least 1100 us and allow at least 2000 us after
release, each interval below 10 ms. See the
[Linux HDA reset sequence](https://github.com/torvalds/linux/blob/master/sound/hda/core/controller.c)
for the ordering. Require WAKEEN zero, no pending status while held,
only SDIN0 after release and an empty immediate reply slot. Leave
the new presence indication pending. Start with a vendor GET without
acknowledging an empty reply. Require two more exact codec snapshots
separated by a 1 ms delay and a final zero vendor reply. No codec
writes after reset. Do not guess at changed output, amp, stream,
power or hidden pin settings. Stop on drift or disputed ownership.

Require 115 GETs, two pre-reset SETs, 116 immediate status clears,
six retired audio mappings and agreement before and after restoring
PCI command 6. Both logs must agree. Watch A and B through the
planned C clear. Photograph HDMI HALTED lines and restart into Ubuntu
if halted. The idle measurements precede the reset. Physical well
shutdown, watermarks and Thunderbolt changes remain out of scope.

### v23 native return — stopped at B, reset unverified

Release `55f313728c406f8b`, source `1451f9927`. GRUB loaded the
matching EFI helper and the host boot changed. The operator's photo
shows the marker and B After with firmware restored and verified.
The display stayed there. No C, visible fault code or new USB session.
Both archived replays confirm no session. The photo and EFI records
are retained in the local release archive.

Marker 4 announces the test before the HDMI lease or reset. It mutes
the framebuffer again before returning. The fault path prints while
the display exclusion can still be held, so a guarded halt can leave
the same screen as a stall. Neither CRST edge, codec recovery nor DMA
handback is proved. Preserve the exclusion and capture the last phase
independently of normal console output before retrying. No well-off
trial until powered recovery is verified.

All 318 prior files unchanged. USB inspection clean, used selection
cleared, Ubuntu default and recovery verified. No next boot armed.

### v23 repeat with visible HDMI checkpoints

Repeat the powered reset with unchanged deadlines, event handling,
ownership and recovery gates. Only the exclusive HDMI owner can
paint the checkpoint strip at row 640 of the inherited 1366x768
image. Revalidate the token, PCI and panel guards, backing and the
writable supervisor alias. No new mapping, console unmute, display
unlock, reset-pulse paint or fault-handler paint. Require all 13
ordered updates in both saved logs for this repeat.

A visible H code identifies the last painted checkpoint. It does
not prove the next operation finished. The two words are hexadecimal.

| Code | Observation |
| --- | --- |
| H01–H02 | Before disabling bus mastering, then before the original codec checks |
| H03–H04 | Restored tag before acknowledgement, then immediate and final SDIN0 before the well recheck |
| H05 | About to issue reset. Both edges and the initial settle wait share this code |
| H06 | Link returned high. STATESTS and ICIS packed high/low, then RIRB and CORB size/status words |
| H07–H08 | Retained command and response, then the first vendor GET and response |
| H09–H10 | First and second snapshot. First differing transcript index and observed reply, or final pair if matched |
| H11 | Closing vendor GET and response |
| H12–H13 | Before PCI restoration, then final verified command and event state |

Keep AC and USB connected. Watch the original bar through B and
expect the planned C clear. If stuck for a minute, photograph the
full screen including the H line and restart into Ubuntu. Losing
ownership or mapping proof freezes the last safe output. A missing
checkpoint or USB session remains incomplete evidence.

### v23 checkpoint return — H04 before reset

Release `a8aaa5931c828714`, source `a63d6f8da`. Matching EFI helper
loaded, host boot changed. Photo archived as `return-evidence/H04.jpg`.
The bar remained visible in the photo after firmware handback. The
owner strip reads `H04 Well check 00000000 00000000`. These are the
immediate and final SDIN0 reads. Both were clear. H04 requires the
verified pre-reset snapshots, tag restoration and single acknowledgement
with no observed reassertion.

H05 must paint successfully before the first reset write. No H05
was visible and neither reset edge nor recovery is verified. H04
does not identify the well itself as the cause. Instrument the
quiet check, HDA unmap and absence proof, individual well dependency
comparisons, ownership, remap, second quiet check, elapsed lease
time at the 45000 us gate and H05 admission. Keep both deadlines,
display exclusion and the powered well unchanged.

No USB session. Both archive replays agree. All 318 prior files
were unchanged. USB inspection passed, used selection cleared,
Ubuntu default and recovery verified. No next boot armed.

### Powered HDMI repeat with H04 timing

Keep the v23 reset profile, the verified firmware well request,
the same six panel reads and the 45 ms preparation and 100 ms
lease limits. The display owner paints a suffix on H04 before
each operation. Each line shows decimal microseconds since the
start of the HDMI lease. The plus field shows time spent in prior
H04 markers, including their guards. A comparison mismatch replaces
it with the hexadecimal page offset and observed register value.

| Code | Check |
| --- | --- |
| H04A, B, C | Quiet controller, unmap HDA, verify the mapping is absent |
| H04D, E | First power page read and comparison |
| H04F, G | eDP read and comparison |
| H04H, I | VGA read and comparison |
| H04J, K | Display audio read and comparison |
| H04L, M | Interrupt read and comparison |
| H04N, O | Second power page read and comparison |
| H04P, Q | Clean page retirement and controller ownership |
| H04R, S | Remap HDA and verify quiet controller |
| H04T, U | Deadline sample, final quiet and elapsed checks before H05 |

The last painted code bounds the stop. The display itself requires
ownership, valid mappings and time remaining. A failed prerequisite
can leave the preceding code visible. H04U precedes the final clock
read. All marker overhead counts toward admission. Do not subtract
it or raise the limit. Require 21 ordered times, paint duration and
a final gate time below 45000 us in both logs for a pass. No new
display mapping or writes during the reset pulse. Keep the original
A/B bar in view until C. Photograph the full H line if stuck for
one minute, then restart into Ubuntu.

### H04 timing return — no USB session

Release `1a1ed96629c6d067`, source `0d2e49c14`. GRUB loaded the
matching EFI helper and the Ubuntu boot ID changed. The live scan
and both archive replays found no new session. All 318 prior files
matched. USB inspection passed. Used selection cleared and Ubuntu
default and recovery verified. No next boot armed.

The operator photo archived as `return-evidence/H04T.jpg` shows
`H04T Deadline 57352us +03813us`. The six dependency comparisons,
remap and post-remap quiet check completed. The 57352 us sample
exceeds the 45000 us admission limit by 12352 us. The first CRST
write was unreachable. The prior H04A–S markers accounted for
3813 us within that elapsed time. Even excluding that measured cost
leaves 53539 us. This arithmetic does not predict an uninstrumented
run or establish the cost of any individual check.

Profile the earlier codec, guard and mapping work before changing
the reset budget. Retain the recovery time reserved by the 75 ms
widget cutoff and 100 ms lease. Powered link recovery remains untested.

### Powered HDMI preparation and recovery budget

Repeat v23 with the same 100 ms lease, 45 ms admission limit,
75 ms widget cutoff and 5 ms command limit. Two adjacent GET reply
observations now share one read-only ownership bracket. Both full
controller scans and both command, status and reply samples remain.
Check IRQ exclusion, SMI generation, both tokens and the UC mapping
again between samples. Recheck ownership before any store. Never
carry a check across a poll, write or marker. The inherited SET and
tag writes keep their original checks. No new hardware operations.

Host comparison with 0d2e49c14 counted 1431 versus 1195 mock HDA
guard calls through reset entry, 61 codec commands and 61 immediate
acknowledgements in each. This includes mock HDA census work. Native
elapsed time remains to be measured. The new guard counter covers
vendor ownership checks only. Its duration overlaps the phase totals.

Keep AC and USB connected. Watch the bar through A and B. If stuck
for a minute, photograph the whole H line and restart into Ubuntu.
The strip shows five durations in microseconds, P for setup, A for
the first 28 reads, T for the disabled tag round trip, B for the
second 28 reads and W for the wake check including its marker.
The USB profile records cumulative boundaries from lease acquisition.
All 21 H04 checkpoints remain. At H04U, R shows the recovery estimate.

Charge twice the slower measured batch plus an 8 ms allowance for
the pulse, settle, inter-pass delay and checkpoints. This estimate
can only refuse admission. Check again immediately before the first
edge. Require projected and observed recovery below 75 ms to reserve
25 ms for handback. A projection refusal before H05 takes the verified
no-reset handback with DMA still inhibited until the readbacks match.
Never accept that as a successful reset. Disputed state still halts.
Require both logs to agree on timing, all four codec snapshots and
the original event, mapping, power and ownership checks.

### Powered HDMI profile return — H04T at 45498 us

Release `17bc08b98c71aa95`, source `374ec16f7`. GRUB loaded the
matching EFI helper. Ubuntu boot ID changed. The live collector and
both archive replays found no new USB session. The operator photo
archived as `return-evidence/H04T.jpg` shows the bar and firmware
handback, followed by this timing line.

`H04T Deadline 45498us +03835us P03309 A14692 T03271 B14583 W04624`

H04T arrived 11854 us earlier than on 1a1ed96629c6d067 (20.7%).
The 45000 us check still blocked the first reset write by 498 us.
The two 28-read batches consumed 29275 us in total (64.3% of H04T).
Setup, tag and wake phases took 3309, 3271 and 4624 us respectively.
The remaining 5019 us includes 3835 us of prior H04 markers.

The recovery check was never reached. Applying the estimate to
the photo gives 37384 us of reserve and a projected finish no
earlier than 82882 us. Even subtracting prior H04 painting alone
would give 79047 us, beyond the 75000 us cutoff. These estimates
are not measured recovery. Target the repeated codec read batches
next, preserving both snapshots and the 25 ms handback reserve.
All 318 prior files matched, USB inspection passed, used selection
cleared, Ubuntu default and recovery verified. No boot armed.

### Powered HDMI repeated reads — v23

On Air7,1 only, group the two pairs of observations of the same
completed GET between consecutive queries in a widget snapshot.
The full ownership audit opens before the first controller scan
and closes before acknowledgement. Keep four controller scans and
four live reply reads. Across the topology decision, check the
PCI command and both BAR halves directly, along with the root,
mapping, tokens, IRQ exclusion, SMI generation and lease. Close
the final reply separately, including on early topology refusal.
No grouping across a write, poll, delay, marker or snapshot boundary.
The disabled tag, vendor queries and SDIN0 write keep their own checks.

Compared with 374ec16f7 the host fixture counted 1091 versus 1195
full HDA guard calls through reset entry and 1630 versus 1838 overall.
The direct PCI checks cost time too. Measure native timing before
drawing conclusions. Require 226 reply pairs and 104 joined boundaries
(26 per snapshot) in both logs, with 115 GETs, two tag SETs and 116
immediate acknowledgements. Require both pre-reset snapshots and both
post-reset snapshots, including the original inter-pass delay.

Keep the well powered. Keep the 45 ms admission gate, projected and
observed recovery below 75 ms, 25 ms handback reserve and 100 ms
ownership limit. No change to the installer profile or ordinary Home.
Leave AC and USB attached. Watch the bar through A and B until C
clears it. If held for a minute, photograph the entire H line
including P, A, T, B and W and restart into Ubuntu.

### Powered HDMI reset return — 3949f4c160943fc9

Source `9e613da42`, session `session-00066304f2742cde-00`.
One matching session, verified exit snapshot, both archive replays
matched the live result. A and B took 11450 and 11333 us, down from
14692 and 14583 us. H04T reached 38992 us. Reset was admitted at
40052 us with 30900 us projected recovery. The link stayed low
1217 us and settled for 2117 us. Recovery completed at 68979 us
with 31021 us left. Handback finished at 72134 us.

All four snapshots matched, with 115 GETs, 226 pairs, 104 joined
boundaries and 116 immediate acknowledgements. The disabled tag
returned to zero. One SDIN0 acknowledgement cleared the inherited
event. The fresh presence indication survived reset and restoration.
PCI command returned to 6 and all six mappings retired. Both reset
edges and all 13 checkpoints completed with the well held on.
Firmware well ownership was restored. Physical shutdown remains
untested. All 318 prior files matched, offline USB checks passed,
the used selection was cleared and Ubuntu default and recovery
were verified. No boot armed.

### Air7,1 isolated physical well qualification — v24

The operator confirmed automatic Ubuntu return for 3949f4c160943fc9
but missed the marker. Visual continuity during the powered link reset
is still unconfirmed. The separate wpulse profile uses only the Air7,1
workspace and EFI helper. No ordinary boot or Home changes.

Keep AC and USB connected. Watch the bar through A and B including
the HDMI reset and well pulse, until C announces the planned clear.
Report flicker or blackout and whether Ubuntu returned automatically.
Photograph the full H line if held for a minute and restart into Ubuntu.

Keep the powered control and covered transfer as prerequisites.
Follow the [Broadwell power domains](https://github.com/torvalds/linux/blob/master/drivers/gpu/drm/i915/display/intel_display_power_map.c)
and [power well and IRQ sequencing](https://github.com/torvalds/linux/blob/master/drivers/gpu/drm/i915/display/intel_display_power_well.c).
Under the exclusive HDMI lease check the original eDP timing, route,
plane A, inactive A/B/C transcoders and inactive B/C planes against
the Air7,1 capture. Require the same route and advancing frames before
PCI handback. Keep the B/C interrupts disabled and masked, pending
bits clear, other ports quiet, VGA disabled and original watermarks.
No interrupt acknowledgements, display modeset or Thunderbolt changes.

Use the v23 codec and wake sequence. Reserve another 3000 us in
the admission estimate for the well and remapping work. Keep the
45/75/100 ms limits. With DMA inhibited and CRST asserted, remove
the HDA alias and check absence. Transfer BIOS to driver with
overlap. Drop only the last driver request. Require two complete
all-zero reads of all four controls on each side of a 500 us sample.
A failed read or transition cannot establish OFF. Reassert driver,
verify ON and return to BIOS with overlap. If a driver set is lost,
only a fresh confirmed OFF and owned alias permit one emergency BIOS
set. Emergency recovery cannot pass. On disputed restoration retain
exclusion and stop. Never access a switched block during the pulse.

After ON, check all dependencies before remapping HDA and releasing
reset. Require the new presence event, all four codec snapshots,
seven retired HDA mappings and normal PCI handback. The earlier
32 RTC-backed coordinated waits give the powered package C3 baseline.
Report separate TSC, package C2 and C3 deltas during OFF. The BSP
stays active after peer retirement, so a zero C3 delta in this short
window cannot establish whether the well blocks coordinated idle.

### Air7,1 physical display well pulse return — 26c3dec16d90b1d6

Source `2e5a80b7f`, session `session-0006630530ccdedb-00`.
One matching boot, verified exit snapshot and two matching archive
replays. The operator saw the marker without flicker until the planned
clear at C and confirmed automatic Ubuntu return.

The request sequence was 1,3,2,0,2,3,1. OFF verified in 7 us and
ON in 6 us. The sample between OFF checks lasted 503 us. Both route
checks passed and frames advanced from 1807 to 1809. All four codec
snapshots agreed, the new presence event survived, seven HDA mappings
retired and PCI command returned to 6. Reset admission at 40842 us
plus 33872 us estimated recovery left 286 us of admission margin.
Observed recovery finished at 71895 us and handback at 75838 us.

The 32 powered coordinated waits recorded 510371408 package C2 ticks
out of 513344240 TSC ticks (99.42%) and zero C3. With the well off
and BSP active, C2 and C3 both recorded zero over 804016 TSC ticks.
This qualifies one physical pulse and restoration on this unit.
Whether the well limits package C3 during coordinated idle remains open.
A matched powered and unpowered idle comparison needs an independent
wake safeguard and a budget that still guarantees the handback reserve.
Do not append an idle wait to this tightly timed reset path.

All 320 prior workspace files matched. Offline inspection found no
allocation errors. Used request cleared, recovery and Ubuntu default
verified. No boot armed.
