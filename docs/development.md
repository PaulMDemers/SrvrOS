# Development setup

For a new Ubuntu machine, start with the [bringup standard](device-bringup.md)
and follow [Ubuntu device-agent setup](ubuntu-device-agent-setup.md) for the
development branch, exFAT drive and recovery workflow. The dated
[hardware development](hardware-development.md) page retains original Air evidence.

The base OS builds on x86_64 Linux, MSYS2 UCRT64 and ARM64 macOS. Apple Silicon
hosts use the [macOS guide](macos-development.md), with GNU Make/tar and TCG;
the full Linux test suite is not qualified on that host. Zig 0.15.2 is downloaded
into `build/tooling/zig`, verified against the release SHA-256, and used for
freestanding compilation. Limine binaries and protocol headers are pinned to
commits in the Makefile. The Linux build compiles Limine's host utility with
`HOST_CC` (default `cc`). No cross GCC installation is required.

## Ubuntu / Debian

For a fresh clone, initialize SrvrPorts first, fetch its large Node submodule
shallowly, then initialize the remaining pinned dependencies:

```sh
git clone --no-recurse-submodules https://github.com/PaulMDemers/SrvrOS.git
cd SrvrOS
git submodule update --init -- ports
git -C ports submodule update --init --depth 1 -- upstream/node
git submodule update --init --recursive
```

This makes the pinned Node source available to port tools without fetching its
full history; other submodules retain their full histories.

```sh
sudo apt-get update
sudo apt-get install -y --no-install-recommends build-essential bison git python3 python3-pil xorriso qemu-system-x86 qemu-system-gui ovmf acpica-tools
make check-host
make -j2 all usb-image
make smoke
```

For an existing checkout, run `git submodule update --init --recursive` from
the repository root before building.

For [installed disk images](disk-installation.md#fresh-ext4-installation),
also install `e2fsprogs` and `fakeroot`. Run `make -j2 install-image` to build
`build/srvros.ext4` and its boot components. The installer assembles these
into a GPT disk file. The live USB target remains separate.

`-j2` is suitable for this dual-core MacBook Air. `make run` opens QEMU;
`make run-ahci-net` attaches the generated exFAT disk and forwards host port
8080 to guest port 80. Interactive disk changes persist in that image. Smoke
harnesses use disposable copies. `make clean` removes generated OS images;
`make distclean` removes everything under `build`, including downloaded tools.

The standard live image `build/srvros.exfat` uses the `--live` profile
of `tools/mk_exfat_image.py`. Its 256 MiB volume uses 8 KiB clusters.
The ISO embeds that entire image. Budget for the larger initramfs when
sizing a VM. Before admitting the writable diskless volume, exFAT
identifies the pages covering the main volume flags, addressable FAT
entries, allocation bitmap, upcase table and existing directories. The
RAM disk reserves private copies in one operation. If any allocation
fails, it returns the pending frames and the boot path can use the
read-only image. Ordinary file data still uses copy-on-write. The serial
log reports the number of prepared 4 KiB pages. The desktop build with
both editors and Image Viewer used 249 pages (996 KiB) in Q35.

The writable live mount also reserves 36 frames (144 KiB) for directory
growth and replacement of the internal `.srvros/meta` file. This budgets
128 KiB for replacement data plus two directory clusters. The driver tries
the frame allocator first. Ordinary file payloads cannot draw from the
reserve. After the bitmap update succeeds, fully released private pages
refill the reserve before returning to the frame allocator.

Two reusable 16 KiB buffers cover common allocation and directory work.
The mount prepares file and directory tables, serialization buffers and
shared VFS capacity for up to 16 more nodes. Other mounts can use the
VFS slots. Later requests recheck and grow these tables before writing.

Before setting the dirty bit, the live filesystem estimates the frames
needed for the outer operation. It counts payload pages, a possible
directory extension, and the current serialized metadata plus space for
changed records. Growth also budgets another sidecar replacement
to leave room for deletion. The RAM disk temporarily allocates payload
frames and any shortfall in the metadata reserve. Nested sidecar work
shares the outer reservation. Unused temporary frames return to the
allocator at the end of the operation.

For edits inside an existing file, exFAT follows the actual extents and
charges only the touched pages that still need private backing. Both
immutable image bytes and reclaimed zero pages need a frame on first
write. Stream appends count the existing tail and the new suffix. For a
whole-buffer write with a block-aligned old length, exFAT can use that
same estimate after comparing the entire old prefix with the source
under filesystem ownership. A mismatch or an ineligible extent keeps
the full replacement budget. A failed comparison read stops the write.

If the reservation fails, no disk bytes change. The volume remains writable
and a caller can retry after reclaiming memory. An append stream keeps its
handle on this refusal. New files and replacements initialize whole
clusters. A range write that starts inside a file and extends it reserves
both parts together. The estimator counts the page containing the old
end of file once, including any new data written into that page. The
stream allocator checks space for the suffix before overwriting data.
These checks cover resource refusal. A write or flush failure after
admission can still leave a partial change and require recovery.

For a torn append on persistent exFAT media, preserve an untouched
image before attempting repair. See [recovering a torn append](testing.md#recovering-a-torn-exfat-append)
for the supported case and limitations.

For new disposable images, [experimental exFAT undo logging](testing.md#testing-exfat-replacement-recovery)
covers one outer mutation, including data, allocation metadata,
directory entries and nested sidecar writes. The original 1 MiB log
holds 512 distinct 512-byte records. The optional 8 MiB log holds
4096 records (2 MiB of changed data including metadata). Both use
the same OEM marker. The larger format adds version 2 in the next
four bytes and reserves the gap immediately after the boot regions.
Older journal-aware kernels refuse writes on the larger geometry.
[Fresh exFAT installations](disk-installation.md#fresh-exfat-installation)
use this larger format unless the input already has a journal or the
operator asks to preserve the layout. The default installation uses ext4.

The driver allocates memory in batches of 64 records (64.5 KiB per
batch) and keeps both the old and intended bytes. Reads see staged
changes. A staging failure leaves the disk unchanged. Remount after
an I/O or staging error to discard tentative VFS state.

The writer compares final staged sectors to their original bytes before
logging. Identical sectors still count toward the staging bound but need
no log, write or erasure. Contiguous 512-byte slices within one device
block share a write. Replay keeps the full log intact for validation and
skips writes to sectors that already contain their original bytes.

The primary dirty flag selects recovery. The writer flushes a complete
checksummed log, sets and flushes the flag, writes and flushes the home
sectors, then clears and flushes the flag. Only then can it clear the
log. A clean image ignores the gap even after an interrupted cleanup.
An error near the final flush or during cleanup can leave the new version
committed. Check the image before retrying. The guarantee applies to
one outer mutation, so a series of writes can have multiple commits.

During a normal writable mount, the exclusive owner validates a dirty
log, overlays the old bytes for the directory scan, checks allocations
and validates the metadata sidecar before writing. Restoring the old
sectors uses the same flush, clean and erase sequence as committing.
A crash before clean publication leaves the log available for another
attempt. Generic clean-only, authenticated, read-only and removable
mounts refuse dirty journaled volumes. No format conversion happens on
mount.

After a unique GPT system partition has been selected, the boot path
uses `FS_INSTALLED` or `FS_INSTALLED_AUTH` at `/fat`. Only a direct
partition view is eligible. Both [installed exFAT policies](disk-installation.md#automatic-recovery-at-boot)
validate the old metadata before rollback. The authenticated policy
requires a complete sidecar. Ext4 uses its existing clean admission for
both policies. A failed mount never falls back to normal admission.

Managed exFAT volumes omit their own `.srvros` metadata subtree from the
sidecar. Its directory, current file and temporary replacements use
boot-local inode numbers. The existing `SRVROSMETA1` format stores only
volume-local inodes. A restore can displace provisional IDs in the
unpublished subtree and ignores other devices. Duplicate saved IDs or
an outside owner on the same device still fail the entire restore.

Each registered filesystem driver owns a zeroed `vfs_inode_space` per
mount. Expose it from the reserved slot and bind the VFS before registering
the first node. Keep it alive until every node retires. Device 1 belongs
to the initial namespace. Mounted devices get fresh runtime numbers
that can change after unmount or reboot. Compare `(st_dev, st_ino)` or
`(device, inode)` for live file identity, including namespace projections.
The native stat and file-stream stat records append the device field.
The kernel also accepts the original 112-byte buffers. Rebuild programs
that compare files across mounts to use the pair.

The current directory metadata operation returns the device of each
selected node, including projected entries. Operation 3 still returns
the old packed records. Guarded changes and media verification require
both identity fields. Rebuild older callers before deployment. A
zero pair is valid for a create-only publication or an unbound read
or probe. It never authorizes replacing an existing file.

Build the desktop clients, widgets and workers together. The file,
image and search protocols changed. Keep the original pair through
selection, asynchronous work and overwrite confirmation. A list row
key is only for presentation. The file worker checks the saved CRC
before submitting a guarded publication. Under the namespace gate the
kernel rechecks device, inode, size and modification time, or requires
the destination to be absent. Guarded unlink uses regular unlink
semantics so a reader can finish after temporary-file cleanup.
The Files delete action retains its busy-file refusal.

Use `desk_app_launch_file`, `desk_app_open_selection` or
`desk_app_drop_selection` for a document selected from a listing.
Each LAUNCH or OPEN_DOCUMENT fragment repeats the device in generation
and the low and high 32 bits of the inode in x and y. Reject incomplete
or inconsistent pairs. A zero pair retains path-only behavior.
An existing service receives the snapshot in `desk_open_document`.
A new process receives the same path argument and, for a bound request,
`SRVROS_DOCUMENT_ID` (16 lowercase hex digits each for device and inode).
Use `desk_identity_parse` for that startup path only. Compare the pair
against the opened descriptor before reading. A successful launcher
check alone cannot detect replacement between launch and open.

Rebuild the launcher, clients and Wayland bridge together. The pair
identifies a live object and cannot detect edits in place. For GTK and Qt
[dialog selections](wayland.md#preserve-a-selection-through-file-io),
build the adapters and clients with the matching version 3 SDK. Path-only
callers and handlers that ignore the startup tag resolve paths independently.
Use `srv_document_state` for native editors. Keep the bytes as read and
advance the saved snapshot only on successful publication. A separate
stat after saving could bind the next Ctrl+S to a replacement.

The live driver uses one 128 KiB slot in the exFAT read cache to hold
the working bitmap and, for fragmented files, its original contents.
Comparing the two identifies the released clusters. This step needs no heap
allocation, even at the smallest supported cluster size on a 256 MiB disk.
Physical disks receive no reservation or discard requests.
See [desktop image checks](wayland.md#desktop-image) for the 512 MiB
Q35 guest. The generic image builder keeps its 128 MiB default and the
installer, compact device images and self-hosting disks use separate
profiles. Rebuilding a live image does not resize an existing disk.

When administrative installation is unavailable, use the optional local setup:

```sh
python3 tools/setup_local_host.py
tools/host-env.sh make check-host
tools/host-env.sh make -j2 all usb-image
tools/host-env.sh make smoke
tools/host-env.sh make run
```

This downloads packages using the host's configured APT repositories and
unpacks them in `build/host-tools/root`. It relies on the host's existing
Python, compiler, Git, Make, and installed library dependencies. It does not
run package installation scripts or modify system packages. The wrapper sets
local binary/library/firmware paths only for the invoked command. It is an
Ubuntu/Debian convenience, not a portable substitute for a package manager.

### Memory pressure during launch

Read the monitor's `memstat` before and after launching an application.
The PMM counts free 4 KiB frames at or above 1 MiB for general allocations,
32 MiB for page tables and 64 MiB for user pages. These counts overlap.
A contiguous request may fail even if enough frames are free in total.
The `heap_returned` and `cache_returned_frames` counters accumulate
reclaimed frames since boot. `user_page_retries` counts allocation retries
after trimming the heap. `launch_refused` counts denials by the launch
margin check.

While holding filesystem admission the loader can drop clean, unaliased
file cache runs and return idle heap pages above the user allocation floor.
It skips dirty, failed and writeback owners. An atomic private launch can
fall back to this path. An anonymous fault may retry after trimming the
heap without waiting on filesystem work.

After mapping the executable, TLS and stack and releasing the source
buffer, the loader checks available user frames again. It leaves 16 MiB
for a bundle's `Contents/bin/client` and 2 MiB for other executables under
`Contents/bin`. This measures actual sharing and is a startup check only.
Other processes can consume the same frames later. Commands outside
bundles have no launch margin so operators can still attempt recovery.

### Memory pressure in running applications

Call `srv_user_memory_available()` from `<srvros/sys.h>` to sample the
free bytes eligible for user pages. The no-argument syscall reads the
same 64 MiB floor count as `memstat`. It leaves the `srv_meminfo` ABI
unchanged. A negative result means that the query is unavailable.
A sample neither reserves memory nor guarantees a contiguous allocation.

For optional caches use `srv_memory_pressure_update(previous, available)`
from `<srvros/memory_pressure.h>`. Start with zero. The helper enters
low-memory mode below 16 MiB and leaves it at 32 MiB. An unavailable
query preserves normal caching behavior. Keep data that cannot be
recreated, including current frames and work in progress.

The desktop checks at most twice per second on its existing loop. It
releases retained window buffers, stops retaining buffers on close and
drops unused spares after half a second without client progress. Worker
mappings remain charged until unmap completes. At normal pressure new
buffers can be retained again.

In the standard SDK allocator, free and shrink operations can return
whole payload pages in spans of 8 KiB to under 256 KiB during pressure.
The allocator samples roughly every 256 KiB of those spans under its
existing lock. Larger spans already discard pages unconditionally.
Small frees and live allocations are left alone. Statically linked
applications need a relink for the allocator change.

## First-build troubleshooting

If a download is interrupted, inspect the named staging/output directory before
retrying. The Zig bootstrap verifies its archive hash and version and refuses an
already-existing incomplete output; move that incomplete directory aside rather
than disabling verification. Do not delete all of `build` if it contains needed
hardware evidence or recovery artifacts.

A clean parallel-build ordering bug in the ACPI object rule was corrected on
2026-10-19: those objects now wait for the compiler and protocol headers instead
of racing the toolchain download. `make test-make-bootstrap` reproduces that
ordering with a delayed disposable compiler across native and alternate ACPI
object rules. It does not remove or alter the installed host toolchain.

If QEMU reports no usable graphical display on a headless host, use the documented
hidden VM harnesses rather than `make run`, which opens a window. For UEFI tests,
install OVMF or set `OVMF_CODE` to the actual firmware path. Do not substitute a
physical disk for a test image to work around a VM setup error.

## MSYS2 UCRT64

Use the original UCRT64 development tools (`make`, Git, Python 3, `xorriso`,
QEMU and a host C compiler). Run the same Make targets. Windows uses the Zig
Windows archive and Limine's supplied `limine.exe`. Set `PYTHON=python` if the
installation does not expose `python3`.

## Developing applications in SrvrOS

With the native GTK 3 and Qt Widgets ports staged, the standard desktop
includes both editors. See [desktop image selection](wayland.md#desktop-image)
for build options and the diskless launcher test.

Use the [native C developer disk](native-cc.md) to compile and link a desktop
application, assemble its bundle and launch it from Terminal in QEMU.
The developer disk also includes sources to rebuild TinyCC and the C
libraries inside the guest. The [kernel developer disk](native-kernel.md)
adds a freestanding kernel build and a two-boot Q35 check.
The [system developer disk](native-system.md) extends that build to userspace,
all 14 desktop bundles, a fresh initramfs and a diskless live CD.
The [self-hosting live system](selfhost.md) reproduces either a UEFI USB
disk or a dual-boot CD from its onboard sources, including NASM and the BIOS
and x86-64 UEFI builds of Limine. The rebuild needs no hard disk or network.
A self-hosting guest can [write and verify a second USB drive](selfhost.md#write-a-second-usb-drive-directly-in-srvros)
using the monitor's `usbwrite` command.

For ongoing development, attach a [persistent developer volume](devkit.md)
to an archive-capable self-hosting USB image. The volume contains source
for local Git, Nano, CPython, build generators and compilers. Installed
programs and projects survive the next boot. Select `DEVKIT_TOOLS=all`
for a single 1 GiB disk including GCC, G++, GDB and the build tools.
The optional [HTTPS workspace](git-https.md) adds static Mbed TLS,
libcurl and Git 2.56.1 Smart HTTP with repository-specific credentials
for small trusted repositories.

## Verification

`make check-host` checks prerequisite programs, UEFI firmware, and submodule
checkout presence. A `CHECK` prefix on an initialized submodule means its HEAD
differs from the gitlink; inspect it before committing. It never resets files.

`make check-docs` checks repository Markdown file destinations and the current
screenshot manifest without accessing the network. It does not check remote
URLs or heading anchors. To regenerate actual native desktop images after a
build, run `python3 tools/desktop_gallery.py`; see [the gallery](screenshots.md)
for review and publication steps. Pillow is needed for that capture tool, not
for the ordinary kernel build.

`make smoke` builds both images, checks serial-harness synchronization with
unit tests, and runs these QEMU harnesses sequentially:

1. Syscall ABI validation.
2. Shell/CLI regression coverage.
3. Shell editing, including literal brackets and ANSI cursor/history keys.
4. UEFI GPT/FAT32 boot with an `echo usb-input-ok` command typed through
   the emulated xHCI keyboard.
5. The displayd desktop smoke.

The baseline allows up to 180 seconds for boot (`SMOKE_BOOT_WAIT` overrides
this). The original 45-second timeout predates the console/timing work. The
current kernel calibrates its LAPIC timer against the ACPI PM reference; a
reference/calibration failure on another machine still needs explicit diagnosis.

`make libc-audit` checks declared libc functions against exported symbols.
The checked-in GitHub Actions workflow describes the Linux baseline on Ubuntu
24.04, but Actions were disabled at the user's request; follow the
[CI policy](agent-coordination.md#ci-cadence) and do not enable or dispatch it.
Local passing tests do not imply that the remote
workflow has run, that all other harnesses pass, or that physical hardware works.

TCP listener semantics and the directed host/VM regressions are documented in
[TCP readiness](tcp-readiness.md). Run network fixtures separately from the
baseline smoke suite; a passing baseline does not cover them.

UEFI harnesses accept `OVMF_CODE=/path/to/firmware.fd` or `--ovmf`. Linux OVMF
locations and the existing MSYS2 locations are searched by default.

The optional custom A1466 QEMU build helper has Linux path support, but its
full source build was not run during this setup pass. It requires extra development dependencies
(e.g. `ninja-build`, `pkg-config`, `libglib2.0-dev`, `libpixman-1-dev`, Python
venv support and iASL). Its hardware identity assumptions need correction;
read the review below before using it as hardware evidence.

## C++20 applications

Run `make -j2 srvros-cxx-sdk` for threaded libc++, libc++abi and libunwind.
See the [SDK guide](cxx-sdk.md) for C++20 flags, shared libraries, exception
handling and QEMU checks.

## Node port recovery

The incoming repository at `7d13270` recorded Node gitlink
`ff6ef2a7da976fb0a06cf75da8ea0ca75a385163`. GitHub's configured upstream
`nodejs/node` rejects fetching that object (`not our ref`). Earlier project
commits also reference a sequence of apparently local Node commits.

This setup change restores the documented upstream Node v24.16.0 commit
`c7d10158bc31036de6783d66beaaaf551e3167aa` so a recursive clone is possible.
The tracked patch queue remains in `ports/srvros/node/patches`; its initial
patch passes `git apply --check` against that release, but it must not be
assumed to contain every change in the missing local commits. The upstream
checkout is left unpatched and clean.

The [Linux CLI bootstrap](node-port.md#linux-cli-bootstrap) starts from the
public pin and needs no recovered sources. Run `make -j2 test-node-cli` for
its QEMU checks. Follow the [V8 build instructions](node-port.md#linux-v8-cross-build-m2)
for the LLVM prerequisites and `make test-node-v8`. Use `make -j2 test-node-runtime` for
[Node with V8 and libuv](node-port.md#integrated-node-runtime-m4).
Run `make -j2 test-node-apps` for the [filesystem and network applications](node-port.md#node-applications-m5).
The default OS image ships only the separate compatibility probe.

See [the October 2026 review](project-review-2026-10-16.md) for the physical
hardware findings and validation results.

## Managing native-agent build storage

Old hardware stages and fault-injection binaries can accumulate far beyond the
current build size. Retire only generated duplicates whose complete files/hashes
match a retained copy outside `build`; keep source, scripts, logs, small receipt
files and current/recovery payloads. Save a per-file or per-payload restore ledger
with original path, retained path and hashes, and back that ledger up outside
`build`. Older reproduction scripts may require restoring intentionally pruned
binaries or stages before execution. Dated equality receipts describe their
original checkpoint, not the continued existence of pruned local duplicates.

On the reference Air, the November9 cleanup retains full current/recovery/GUI/
accepted payloads and all evidence while removing29 duplicate generated payloads
and547 old binary copies, reclaiming about26GiB. Its ignored cleanup checkpoint
and independent restore ledgers are recorded in the machine record. No flash-drive
content or retained independent raw-evidence directory is deleted by that cleanup.
