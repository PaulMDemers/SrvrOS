# MacBookPro12,1 VT-d initialization plan

**Keep translation unchanged and BCM43602 bus mastering off.** This is
a design and an offline test. No native root switch is authorized by an
inventory result. The first milestone is a fully translated desktop with
Wi-Fi still fenced. A live Wi-Fi command is a later, separate milestone.

## What has been observed

Release `039be5d1adf4f9dc` saw GSTS `0x41000000` twice, a nonzero
root register, translation off, and 23 other functions with the PCI
command bus-master bit set. This count excluded the card and graphics.
It does not identify traffic. A bridge can forward transactions from a
downstream requester, and an enabled function may be idle.

Ubuntu identified 26 functions in segment zero. Graphics has a separate
DRHD at `0xfed90000` and the graphics RMRR. The remaining 25 functions
share `0xfed91000` in 21 Linux groups. Of its 24 peers, 11 are PCI-to-PCI
bridges. Ubuntu had bus mastering set for all of those peers except
`00:1f.3`. The later native snapshots confirmed the matching set of peers.

The table gives Linux group numbers for this capture. Compare membership
on subsequent boots. Group numbers can change. See the [PCI identity
fixture](../../tools/fixtures/bcm43602-pro121-pci.tsv) for vendor, device,
class, revision, header type and bridge bus ranges. The [Linux group
model](https://docs.kernel.org/driver-api/vfio.html) is a starting point
for identifying aliases and paths that bypass a remapper.

| PCI function | Linux group | Function and proposed treatment |
|---|---|---|
| 00:00.0 | 0 | Host bridge. Resolve platform ownership. Do not clear bridge command bits generically. |
| 00:02.0 | separate | Iris graphics. Preserve its DRHD, reserved memory and scanout. |
| 00:03.0 | 1 | Display audio. Verify idle and ownership separately from speaker HDA. |
| 00:14.0 | 2 | xHCI. Dedicated domain for keyboard, trackpad, hub and workspace storage. |
| 00:15.0, 00:15.4 | 3 | Serial IO DMA and SPI. Treat as one isolation boundary. Check outstanding channels before handoff. |
| 00:16.0 | 4 | Management Engine interface. Establish firmware ownership and DMA use. |
| 00:1b.0 | 5 | Speaker HDA. Dedicated domain for descriptor and sample storage. |
| 00:1c.0, .1, .2, .4, .5 | 6–10 | Root ports to buses 01, 02, 03, 05–9b and 04 respectively. Preserve forwarding and check aliases. |
| 00:1f.0, .3, .6 | 11 | LPC, SMBus and thermal controller. Preserve platform services. Linux reports a direct-relaxable range below 16 MiB for the group. Resolve its use before assigning any domain. |
| 02:00.0 | 12 | FaceTime camera. No Linux driver bound in the snapshot. Require a verified idle state. |
| 03:00.0 | 13 | BCM43602. Keep requester 0300 blocked until independent admission. |
| 04:00.0 | 20 | Samsung AHCI SSD. RAM-only SrvrOS skips AHCI initialization. Verify firmware handoff and engine inactivity without touching disk contents. |
| 05:00.0 | 14 | Thunderbolt upstream bridge. Preserve bus hierarchy. |
| 06:00.0, 07:00.0 | 15 | Thunderbolt bridge and NHI share a group. Resolve management traffic and external routing together. |
| 06:03.0–06:06.0 | 16–19 | Thunderbolt ports. Empty ranges grant no access. A topology change invalidates the plan. |

## Capture and acceptance

Run `python3 tools/bcm43602_requesters.py` on Ubuntu to read the common
64-byte PCI headers and sysfs group membership. Save the JSON outside
the checkout. The attended `--pro121-wifi-requesters` profile contains no
station firmware. It checks the original isolation observation and
samples PCI configuration after the Wi-Fi fence and again after xHCI
and audio initialization. It issues no new configuration writes to
peers. Ordinary driver initialization still runs.

Replay both saved logs with `tools/bcm43602_inventory.py` using
`--require-requesters` and the release ID. Both logs carry the same
startup observation. Check every function against the fixture, reconcile
early counts, and review enabled and disabled lists. An absent function,
new bridge, changed route, read failure or missing fence invalidates the
capture. Preserve the raw records. The PCI cache is an enumeration
snapshot, so a fresh hardware rescan and hotplug exclusion are required
before any future live transition.

## Native requester return · 469934d802196454

The [native trace](../../tools/fixtures/bcm43602-pro121-requesters.txt)
matched all 26 Ubuntu PCI identities and bridge bus ranges. Both saved
logs replayed identically. The same 23 of 24 peers had bus mastering
enabled after the Wi-Fi fence and after driver startup. This includes
11 PCI-to-PCI bridges and 12 other functions, including the host and LPC
bridges. Only SMBus (00:1f.3) had that bit clear among the peers.
The BCM43602 stayed at command 0x0002 in both samples. Graphics remained
on its separate unit. Both VT-d status samples were 0x41000000.

The sole command difference was speaker HDA (00:1b.0), 0x0006 to 0x0406.
This matches the INTx disable in `kernel/src/drivers/audio.c`. The xHCI
command remained 0x0006. Both controllers already had bus mastering
enabled before SrvrOS driver initialization. The snapshots neither measure
transfers nor rule out intermediate command changes. In particular the
SSD and camera had the bit set even though the RAM-only trial skipped
AHCI initialization and did not exercise the camera.

Prioritize an audit of inherited engine state and the xHCI and HDA buffer
lifetimes before any switch. Verify that every allocation, including
temporary command and data buffers, has a device owner, a direction and
a completion or reset path. Treat the remaining peers as unresolved until
their owners can demonstrate bounded mappings or verified inactivity.

## Proposed initialization sequence

1. **Acquire ownership early.** Run after PCI discovery and before xHCI,
   audio, secondary CPUs or other clients can start DMA. Validate DMAR,
   the register resource, version, address widths, walk levels and
   capabilities. Resolve inherited root, interrupt remapping, protected
   regions, fault state and invalidation queue ownership. Do not infer
   ownership from translation being off. Stop before writes if firmware
   state or any active engine is unexplained.
2. **Account for every requester.** Verify source IDs, aliases, PCIe
   peer routing and ACS, interrupt delivery, ATS and device caches. Resolve
   firmware dependencies and shared groups. A bridge does not receive a
   broad RAM mapping on behalf of its children. Each endpoint must have
   an owner and a bounded mapping plan, or device-specific proof that it
   cannot initiate DMA. If one cannot be classified, retain the current
   boot path with Wi-Fi fenced. Do not globally clear bus mastering.
3. **Prepare ownership in software.** Add a per-device allocation and
   map/unmap ledger with page lifetime, direction and invalidation
   completion. PMM DMA tags alone cannot establish device ownership.
   For xHCI include DCBAA, scratchpads, contexts, rings, ERST, transfer
   descriptors and all USB data buffers including dynamically added
   devices. For HDA cover BDL and PCM plus any enabled position or
   command rings. Map before publishing addresses. Use driver-specific
   teardown before recycling pages. Verify the USB firmware handoff and
   HDA reset sequence can run without permitting premature DMA. Both
   current drivers enable bus mastering early and need this work first.
4. **Construct an unpublished deny-by-default root.** Reserve private
   table pages outside device mappings. Use confined 4 KiB leaves and
   unique domain IDs for independent owners. Validate every effective
   translation and exclude MMIO, reserved memory, scanout, page tables,
   and other owners' buffers. Avoid the Air-wide identity templates.
   Keep graphics on its original unit. Leave the Wi-Fi context absent
   through the first desktop regression test.
5. **Rehearse the switch.** Require simulated fault injection, independent
   diagnostics and a recoverable boot path. Quiesce and drain affected
   devices, freeze new submissions and topology changes, and recheck
   ownership. Follow the [Intel VT-d specification](https://cdrdv2-public.intel.com/671081/vt-directed-io-spec.pdf)
   for visibility, root selection, status completion, context-cache and
   IOTLB invalidations, required drains and translation enable. Preserve
   unrelated global state, especially interrupt remapping. Use bounded
   waits and fault checks at every transition. Resume each validated
   driver with its own mapping and verify keyboard, trackpad, workspace
   save/unmount, speaker audio, display and clean Ubuntu recovery.
6. **Admit Wi-Fi separately.** Only after desktop acceptance, prepare
   four separate pages for 0300. Device reads submission and input, and
   writes completion and reply. Confirm device and remapper support for
   those permissions. Four-byte message limits remain software checks
   within a mapped page. Require verified invalidation and an independent
   walk before enabling the requester. On teardown stop the device,
   clear bus mastering, drain, remove the context and invalidate caches
   before scrubbing or freeing. Preserve the other domains throughout.

Before publication, failures discard unpublished tables. After an
uncertain root change, retain all potentially reachable pages, keep
unverified endpoints quiesced and use the recovery boot path. Never
turn off translation as a shortcut while requesters are running.

## Offline evidence

`test_pro121_requesters` in [the host table tests](../../tools/test_intel_peer_dma_tables.c)
builds three separate unpublished images with representative USB and
HDA pages. It checks all 65,536 source IDs against the six synthetic
pages before Wi-Fi admission, during admission and after removal. It
also checks Wi-Fi denial at adjacent pages, the table arena, display
memory, register and interrupt ranges. This exercises the encoder and
a software walk only. It cannot establish a safe live transition,
complete driver buffer coverage, invalidation behavior or hardware
fault containment.

## Inherited engine and buffer ownership audit

Use the separate RAM desktop stage `--pro121-wifi-engines`. It excludes
the Wi-Fi image, takes the same fenced requester snapshots and adds two
observations. The first precedes SrvrOS controller initialization. The
second checks the driver records after xHCI and speaker audio startup.
Only the inventory code is observational. The normal desktop drivers
still perform their regular handoff, resets and initialization.

For the first observation, the probe verifies each enumerated identity,
subsystem and fixed BAR. It reads conventional PCI capabilities for the
power state and, where available, PCIe Transactions Pending. A value of
4 for power or 2 for pending means unavailable. It skips device MMIO if
memory decode is off, D0 cannot be established, or the target is the camera.
A skipped device has unknown activity. Each eligible controller gets one
temporary read-only, cache-disabled, NX register page and two samples
1 ms apart. There is no BAR sizing, power transition, acknowledgement,
engine stop, disk command or dereference of inherited DMA pointers.
The EFI loader or firmware could have used other buffers before this
observation. The samples cannot establish that such buffers may be reused.

| Function | Inherited status | Driver allocation and retirement review |
|---|---|---|
| xHCI 00:14.0 | Run, halted, reset, controller not ready and command ring running. | The driver enables memory and bus mastering before firmware handoff. It halts and resets before programming new rings. Reclaim checks stop, references, workers, storage retirement and bus-master readback. A future translated path needs completed invalidations before freeing pages, including replaced rings. |
| HDA 00:1b.0 | Link reset state, CORB/RIRB DMA enables, position buffer enable and a running stream mask. | The driver enables bus mastering before link reset, stops command rings and uses immediate codec commands. It retains the BDL and PCM storage for the worker. Playback stop alone does not retire those pages. |
| SSD 04:00.0 | AHCI enable, implemented ports, command start, FIS receive enable, command list and receive engine running bits, and issued or active slots. All port fields are masks. | RAM mode skips `ahci_init`. There are no new SrvrOS AHCI allocations on this path. In a storage boot, `allocate_port_memory` reserves four pages per port for the command list, received FIS, command table and I/O buffer. Firmware ownership is unresolved even if no command is issued. FIS reception alone can write memory. |
| FaceTime 02:00.0 | PCI command, power and pending indication only. No camera BAR is mapped. | No SrvrOS driver identified, no Ubuntu driver bound at capture. Both the engine state and any inherited buffers remain unknown. A clear pending bit cannot prove inactivity. Require a documented controller-specific handoff or an independently verified containment path before changing translation. |

The [xHCI](../../kernel/src/drivers/xhci.c) page census covers
the four controller pages, a scratchpad array and 16 scratchpad pages,
then retained per-device contexts, endpoint rings, descriptor buffers,
interrupt, trackpad and storage buffers, and retired rings. Optional
network and firmware paths are outside this profile. The audio census
checks one BDL page and 188 PCM pages for 768000 bytes and verifies
the two 384000-byte BDL entries. Device access would require read access
to the BDL and playback data. USB device contexts, scratchpads, event
and input buffers need direction-specific review before mapping.

The visitor bounds and aligns every nonempty host range, verifies PMM
DMA tags, and rejects duplicate pages within and between the two drivers.
It checks only driver-held ranges, never assumes a tag identifies an
owner, and never prints buffer addresses. An error makes the affected
count partial. Only compare totals if both visitors succeed and the
system DMA page count is stable. Residual tagged pages require independent
attribution. Matching totals cannot prove that all device-visible pointers
are accounted for, or that a transfer completed.

Replay both logs with `tools/bcm43602_inventory.py --require-engines` and
the release ID. Check the individual samples and the ownership results,
including skipped targets. A decoded report never grants live DMA.
The camera, undocumented firmware state, other PCI functions, and the
driver mapping and teardown work remain prerequisites for a root switch.

Register references include Linux [xHCI](https://github.com/torvalds/linux/blob/master/drivers/usb/host/xhci.h),
[HD Audio](https://github.com/torvalds/linux/blob/master/include/sound/hda_register.h)
and [AHCI](https://github.com/torvalds/linux/blob/master/drivers/ata/ahci.h).

### Native engine return · e590921306be5fd6

The [boot trace](../../tools/fixtures/bcm43602-pro121-engines.txt) shows
two matching observations per mapped device. All four devices were in
D0 with bus mastering enabled. The three temporary aliases were removed.

| Device | Before driver startup | After startup |
|---|---|---|
| xHCI | Halted, Run clear, command ring stopped, no reset or not-ready indication | 57 distinct tagged pages, including 21 controller and scratchpad pages |
| Speaker HDA | Link out of reset, CORB, RIRB and position DMA off, none of eight streams running | Valid BDL and 188 PCM pages, 189 distinct tagged pages total |
| Samsung AHCI | Port 0 ST, FRE, CR and FR all set. CI and SACT clear in both samples | RAM-only profile skipped AHCI. No later engine sample or firmware buffer attribution |
| FaceTime | PCIe pending clear. No device register access | Engine state and buffers unknown |

The two visitors accounted for all 246 PMM DMA-tagged pages at the census.
Inherited firmware memory is outside this accounting. All 23 other bus-master
bits remained set across the two PCI snapshots. Only HDA INTx disable changed.
Wi-Fi command remained 0x0002, translation remained off in both VT-d samples,
and no live request ran. The desktop session lasted about 369 seconds.
Its 64 KiB exit tail contained shutdown evidence and lacked the boot records.

**Keep the root switch blocked.** Prioritize a read-only check of the SSD's
inherited command-list and FIS receive buffer ranges against the boot memory
map, including overlap with allocator-managed memory. Do not follow device
pointers, issue storage commands, stop the port or reclaim its memory based
on empty command slots. The camera still needs independent ownership evidence.

### Read-only SSD range audit

This extends the RAM-only engine profile. The pre-driver probe uses the
existing read-only AHCI register page for Samsung 144d:a801 at 04:00.0.
It requires observed VT-d translation off, AHCI enabled, no global reset,
and only port zero implemented. Two samples must agree on address width,
bases and receive-buffer size. Upper dwords are bracketed around the lower
read when the HBA supports 64-bit addresses. Zero, torn, misaligned and
out-of-range values leave the audit incomplete.

The [AHCI 1.3.1 specification, sections 3.3 and 9.3.3](https://www.intel.la/content/dam/www/public/us/en/documents/technical-specifications/serial-ata-ahci-spec-rev1-3-1.pdf#page=31)
defines a 1024-byte command list and a 256-byte receive area, expanded to
4096 bytes for FIS-based switching. Natural alignment keeps each extent
inside a single page. The offline report distinguishes byte overlap from
two nonoverlapping buffers in the same 4096-byte frame.

After removing the register alias, the probe compares each containing
page with the Limine memory map and queries PMM metadata. It rechecks
the same frame numbers against allocator tags and the xHCI/HDA census
after driver startup. This second check does not resample the controller.
A usable or free page may be reused by the allocator. An allocated page
needs owner review. A reserved tag, a gap in the map or an unmatched
driver census cannot establish exclusive firmware ownership. Treat mixed
pages and unavailable tags as unresolved. No result authorizes reuse,
port shutdown, remapping or Wi-Fi DMA.

The routine never converts either device address to a CPU pointer,
inspects command headers or FIS payloads, writes the SSD controller,
changes its power state, issues storage commands or reserves pages.
Keep the register addresses and map boundaries in the local trial
archive. Decode the startup capture with `--require-ssd` and the exact
release. An exit snapshot may have rolled past the startup records.

### Native SSD range return · 7fefb109a746b0d8

Boot and exit logs preserved the same startup observations. The two
64-bit base samples agreed. The 1024-byte command list and 256-byte
receive area began at the starts of consecutive, separate 4 KiB frames
inside one Limine bootloader-reclaimable region. PMM marked both reserved
before and after driver initialization. Neither appeared among the 57 USB
or 189 HDA frames. The register alias was removed. Port zero's command
list and FIS receive engines were running with no issued or active slots
at both samples. Wi-Fi remained fenced and translation stayed off.

PMM initialization frees only usable memory. Preserve both frames if
bootloader memory reclamation is introduced. Discover them on each boot
and exclude them before any such reclamation. No command tables or data
pointers were inspected. The sample cannot establish exclusive ownership,
safe retirement or a complete list of SSD DMA targets.

### Boot-lifetime SSD reservations

The RAM-only engine trial can strengthen existing reservations. From
PMM initialization through PCI discovery, all bootloader-reclaimable
memory stays reserved. This also remains the fallback on ordinary boots
and on any failed or missing observation. No bootloader reclamation is
enabled. A future reclaimer must keep this hold until discovery and
verification succeed and all other bootloader dependencies are resolved.

After the two stable port samples, register unmap and PCI checks, derive
the enclosing pages anew. Require two distinct nonzero pages, each wholly
covered by exactly one bootloader-reclaimable entry. Natural alignment
keeps each supported extent inside its page. Under the PMM interrupt
guard both frames must already be busy and tagged reserved. Latch the
ordered pair together. An identical request is idempotent. Reject a
replacement without dropping either pin. No tag, free count or buffer
contents change. There is no release API. Bulk marking skips both pages
on release and a free spanning either halts before freeing or poisoning
any prefix. PMM reinitialization with live pins is forbidden.

After driver startup, check the pair, map, bitmap and tags again using
the saved snapshot. This does not resample live SSD registers. Decode
both private logs with the exact release and `--require-pins`. Require
ordered installation and retention receipts, reserved tags and no match
in either driver census. Older observations alone cannot pass. A later
failure leaves the pins in place and blocks acceptance of the evidence.

The pins exclude CPU allocation for this boot only. They confer no DMA
permissions and cannot establish what other addresses the controller
might reach. Keep the inherited SSD running, leave VT-d unchanged and
keep BCM43602 bus mastering disabled. Do not use this evidence alone to
activate translation or issue live messages.

### Native reservation result · 2026-12-15

Release `4aa8c5928ceaef19` passed the strict reservation decoder on
both the boot and exit logs of the second return. The first return had
no new session and contributes no evidence. Two distinct bootloader
pages were pinned and still reserved after driver startup. Neither
appeared among 57 xHCI and 189 HDA pages, accounting for all 246 tagged
DMA pages. AHCI command and receive engines were running in both early
samples, with no issued or active slots observed. No SSD buffers were read.

All 26 PCI identities and routes agreed with the Linux comparison.
No bus master changed between SrvrOS snapshots. The BCM43602 remained
fenced and translation remained off. This closes the two-page allocator
reservation task only. Camera DMA, other possible SSD targets and shared
unit ownership remain open. No VT-d initialization or live request follows.

## Complete-inventory simulation · 2026-12-17

**Keep the inherited root and translation state.** The verified return
`000662cf298639b0-00` on `872795e8fe96eea4` passed both PCI samples.
Replaying the capture stops before root selection. The earlier return
`000662cecdbb99c1-00` fails the independent thermal identity check and
cannot substitute for this inventory. Its enabled BCS observation remains
separate evidence about preservation of the graphics queue.

### Candidate and admission

The [host simulator](../../tools/pro121_vtd.py) requires the collected
session directory and its parent collection manifest. It checks the
original three cumulative snapshots, desktop cleanup, SSD reservations,
Wi-Fi fence, route and HDAU observations and both PCI passes. All 26
functions must match the topology fixture. Graphics stays on its own unit.
The 25 functions on the shared unit have 21 minimum group boundaries,
including Serial IO DMA with SPI, LPC with SMBus and thermal, and the
Thunderbolt NHI with its immediate bridge. Record all eleven bridges.
Require separate evidence for routing, source aliases, firmware access
and hotplug exclusion. No forwarding bridge inherits a child mapping.

Only xHCI and speaker HDA have contexts in the candidate. Separate domains
use 4 KiB leaves. Display HDA, camera, Thunderbolt, Wi-Fi, SSD, other
integrated functions and all unknown requesters have no context.
An absent SSD context **would endanger continued operation** if translation
were enabled while its engines could issue DMA. Reject the switch even if
every other prerequisite is satisfied. Its two boot-lifetime reservations
establish allocator protection only. Do not stop the SSD, map just those
two pages as a workaround or open a broad identity window.

A future SSD-compatible design needs independent proof of the complete
set of reachable data and descriptor pages, directions, address stability,
firmware submission ownership and a transition safe for an already
running controller. Otherwise retain the inherited boot path. The
hypothetical success case assumes lifetime exclusion of all requesters
without contexts. It cannot satisfy the running-SSD requirement today.

### What the rehearsal exercises

* The [host fixture](../../tools/pro121_vtd_fixture.c) calls the existing
  confined C encoder. It uses only the observed pool sizes, 57 USB and
  189 speaker HDA pages. Addresses, holes, access directions and domains
  are synthetic. The four-level encoding is a test assumption. No
  native capability or real per-page permission is inferred.
* An independent walk checks the full 12-page image, all present and
  absent root and context slots, distinct domains, exact leaves and
  permissions, and rejects shared, cyclic or unreachable table pages.
  The two contexts leave 65,534 source IDs absent. The run produced
  246 leaves and rejected 1,968 premature reuse attempts. Each modeled
  page requires ownership, visibility before submission, completion,
  removal, invalidation, drain and scrubbing in order. This models
  event ordering only. No actual queue or remapper is exercised.
* The model separately withholds each of 25 requester, 21 boundary
  and 10 platform proofs. All 56 omissions stop before publication.
  For each of 12 checkpoints it injects a missing response, fault,
  timeout, epoch change and stale acknowledgement. Fifteen failures
  discard unpublished tables. The other 45 retain both roots and
  reachable storage because selection may already have taken effect.
  The model never assumes a safe rollback or translation disable.
* No snapshot establishes a continuous hold. The replay issues no live
  tokens. The synthetic completion trace is an ordering test, never
  authorization for a native switch, GPU retirement or Wi-Fi DMA.

Run from SrvrOS with a host C compiler and Python. Replace COLLECTION
with the directory containing the archived collection manifest.

```sh
PYTHONPATH=tools python3 -m unittest test_pro121_vtd test_pro121_exclusion test_bcm43602_inventory
python3 tools/pro121_vtd.py --release 872795e8fe96eea4 \
  COLLECTION/session-000662cf298639b0-00
```

## Running SSD continuity model

The [host rehearsal](../../tools/pro121_ssd.py) reuses the complete PCI
audit and keeps the inherited state on the captured evidence. Session
`000662cf298639b0-00` has two pinned pages containing a 1024-byte
command list and a 256-byte received FIS area. Both engines were running
and neither sample showed an issued or active slot. The remaining 6912
bytes across the pages have no independent ownership proof. A reservation
prevents reuse by the allocator. It cannot prove that firmware never uses
the padding, submits commands or changes the addresses.

### Synthetic alternatives

The host C fixture produces two additional, unpublished images. Each
adds one context on bus 4 for 04:00.0 in domain 3. The independent
walker checks all root and context slots, every branch and every leaf.
It requires the exact USB and speaker audio mappings from the original
simulation. Graphics, Wi-Fi, peer functions and all other source IDs
have no context in these images. The simulator never uses observed
physical addresses as inputs to the encoder.

| Synthetic profile | SSD pages | Total leaves | Assumed device access |
|---|---:|---:|---|
| Frozen submissions | 2 | 248 | Command list read/write for headers and byte counts, received FIS write only |
| Two prepared commands | 7 | 253 | Same two pages plus two read-only command tables, two device-writable disk-read pages and one device-readable disk-write page |

The second profile derives the additional pages from two invented
command slots and their physical region descriptors. A 1024-byte transfer
begins 512 bytes before a page boundary. One missing page, an unexpected
leaf, changed permission, shared page, bad extent or wrong requester
invalidates the image. The two commands remain unissued. The five extra
pages illustrate one counterexample to a two-page guarantee. They are
neither a measured requirement nor an upper bound on inherited SSD DMA.

### Transition and failure handling

All non-SSD holds are hypothetical for these traces. At each of the
twelve model checkpoints require the same epoch, exact descriptors and
addresses, continuous whole-page ownership, stable routing, both engines
running, submission and firmware exclusion, no active commands, prior
command drain and uninterrupted address translation. No operation stops
or resets the SSD. A changed descriptor within the same page fails even
when the page set is identical.

For an asynchronous status write, model the inherited identity path
before root selection, either path from selection through translation
acknowledgement, and the candidate path afterward. This window is an
assumption for fault injection. It does not establish hardware ordering.
Each possible issue point is paired with every remaining completion
point, including the same checkpoint. All 117 pairs per profile retained
the same pinned destination. Later completion remains possible, so even
a successful synthetic trace grants no reclamation.

Seventeen injected faults at each checkpoint in each profile gave 102
refusals before selection and 306 cases retaining both roots from the
first potentially visible change onward. No SSD pages were released.
A real transition still lacks evidence for continuous firmware exclusion,
complete buffer ownership, prior command drain and gap-free FIS delivery.
Keep the inherited root, Wi-Fi fence and native retirement block.

Run from SrvrOS with the archived session folder. Only the host fixture
and archived logs are used.

```sh
PYTHONPATH=tools python3 -m unittest test_pro121_ssd test_pro121_vtd test_pro121_exclusion test_bcm43602_inventory
python3 tools/pro121_ssd.py --release 872795e8fe96eea4 \
  COLLECTION/session-000662cf298639b0-00
```

## Can firmware submissions be excluded with the SSD running?

**No continuous exclusion is established for this unit.** Keep the
inherited AHCI and translation state. A non-interrupting solution would
need independent evidence binding all possible firmware writers across
the entire interval. Idle samples, the allocator pins and a signed-off
OS driver path alone cannot supply that guarantee.

### Controller handoff

On Ubuntu 7.0.0-48-generic, host2 resolved below 00:1c.5 and Samsung
04:00.0 (144d:a801). The AHCI driver's cached `ahci_host_cap2` was zero.
The journal had 76 distinct boot IDs with matching AHCI 1.3, 32-slot
and flags records for that address. None advertised `boh`. These are
corroborating reports from the same Linux driver, not independent
measurements of the SrvrOS boot. In [Linux v7.0 libahci](https://github.com/torvalds/linux/blob/v7.0/drivers/ata/libahci.c#L250-L258)
the sysfs attribute returns the driver's saved capability value.
The [flags formatter](https://github.com/torvalds/linux/blob/v7.0/drivers/ata/libahci.c#L2495-L2500)
uses the corresponding capability bit.

[AHCI 1.3.1 §§3.1.10–11 and 10.6](https://www.intel.com/content/dam/www/public/us/en/documents/technical-specifications/serial-ata-ahci-spec-rev1-3-1.pdf#page=116)
defines the optional BIOS/OS ownership protocol for background firmware
access. With CAP2.BOH clear, BOHC is unimplemented. Do not probe it or
request ownership. Even on a supporting controller, the capability alone
cannot prove a completed handoff. The release sequence can involve
firmware transaction completion and port cleanup. The current SrvrOS
observer does not sample CAP2 or BOHC. No raw controller reads were
added. A future passive CAP2 confirmation could check whether the boot
environments agree but would not establish a writer hold.

### Submission paths reviewed

* The exact automatic Pro recipe in `pro121_wake_policy.h` selects RAM
  storage without a startup journal. In `kernel/src/main.c` that avoids
  both the diagnostic journal's AHCI initialization and ordinary AHCI
  startup. The storage log confirms this choice. The controller remains
  running. The normal command issue store in `kernel/src/drivers/ahci.c`
  is outside this recipe. This does not exclude other firmware writers.
* The saved Apple SataAhci SSDT (SHA-256
  `bba6377166b9bf87dbfce7314bda2205d4363e2bb1f4ead74bfbfbf0ed9e9376`)
  defines PRT0 under RP06.SSD0. Its _SDD prepares seven task-file
  bytes in GTF0 and _GTF returns them. The captured DSDT (SHA-256
  `b98865fbfe9b5212d039f43ec94878946b9bc62022a120faf84f71054c5d57ce`)
  places GTF0 in GNVS. These methods supply data to an OS consumer
  under [ACPI 6.4 §9.9](https://uefi.org/htmlspecs/ACPI_Spec_6_4_html/09_ACPI-Defined_Devices_and_Device-Specific_Objects/ACPIdefined_Devices_and_DeviceSpecificObjects.html).
  No direct AHCI issue store was identified in those methods. The RP06
  power methods can alter power and link state, and _L69 can notify
  the bridge. No method was executed as part of this investigation.
* The inspected AML cannot enumerate SMM handlers or option-ROM code.
  The cooperative EFI wake assumption, local interrupt masking and
  unchanged PCH SMI status do not prove exclusion. The samples of
  PCH routing occur after the two AHCI samples. Neither the CPU-side
  firmware store to a command register nor the origin of a descriptor
  change can be ruled out by a device DMA page allowlist. A firmware
  command using an unlisted target could fault the still-running SSD.

### Offline evidence and next decision

[The audit](../../tools/pro121_ssd_firmware.py) replays the complete
inventory and original automatic recipe. For each of 32 synthetic slots,
an issue, acceptance and completion between two samples produced the
same two clear port masks as a quiet trace. Each positive control left
a command active at the second sample and was detected. This is an
observability counterexample with no timing or real command assumptions.
It neither attributes work to firmware nor measures its probability.

For replay, supply an exported JSON object containing `boot` (32 hex
digits), `bdf`, `driver`, `pci_id` and numeric `cap2` from the matched
Ubuntu host. The JSON-lines journal input contains only kernel records
for that BDF beginning with the AHCI version or flags prefix and includes
`_BOOT_ID` and `MESSAGE`. Keep raw exports outside source control.

```sh
PYTHONPATH=tools python3 -m unittest test_pro121_ssd_firmware test_pro121_ssd test_pro121_vtd test_pro121_exclusion test_bcm43602_inventory
python3 tools/pro121_ssd_firmware.py --release 872795e8fe96eea4 \
  --cached CACHE.json --journal JOURNAL.jsonl COLLECTION/session-000662cf298639b0-00
```

Before reconsidering a live change, require a verifiable platform
contract excluding post-handoff autonomous submissions, or an independent
mechanism that enforces exclusion of command-register and descriptor
writers while preserving receive DMA. Neither is available in the
reviewed evidence. Additional quiet boots alone cannot close this gap.
Even a valid submission hold would still leave whole-page ownership,
prior command drain and uninterrupted receive delivery to prove.

## Can the graphics unit alone isolate the Pro?

Keep both remappers unchanged. The dedicated unit at `0xfed90000`
covers requests from 00:02.0. It cannot enforce a destination policy
on behalf of the other 25 functions assigned to `0xfed91000`. In the
complete capture, shared translation was off and 11 bridges and 12
other functions had bus mastering enabled. Bridge counts describe
routing state. They do not count independent writers.

The key distinction is between direct DRAM addresses and aliases through
the graphics aperture. [Intel's Broadwell mobile datasheet, volume 2,
§§2.11 and 2.14](https://www.mouser.com/pdfdocs/5th-gen-core-family-datasheet-vol-2.pdf#page=32)
describes incoming linear GMADR writes including DMI VC0. Restrictions
on direct stolen memory accesses do not establish exclusion through
GMADR. Unsupported X/Y writes give no documented guarantee of rejection.
Even assuming perfect rejection for tiled addresses, the live first
image page also has linear aliases. This is an analysis of possible
routes. It supplies no evidence that a peer actually issued a write.

Replay of release `872795e8fe96eea4`, session `000662cf298639b0-00`,
preserved the disabled queue. The sole X fence covers pages [0,8704).
All ranges below are half open, with 4096 bytes per page. The last
column gives bus addresses in BAR2, distinct from backing RAM.

| Object | GGTT pages | Linear GMADR range |
| --- | --- | --- |
| First possible spare | [8704,12864) | [0xb2200000,0xb3240000) |
| Reserved blitter buffer | [16111,16127) | [0xb3eef000,0xb3eff000) |
| 49,153 aliases of image page zero | [16383,65536) | [0xb3fff000,0xc0000000) |

The single-reference run ends at page 16127. Preserving the last 16
pages for the blitter leaves 7407 pages. Each surface needs 4000 image,
128 fetch-tail and 32 padding pages. All 51 possible 64-page-aligned
starts from 8704 through 11904 are linear. They overlap. Even before
adding a gap, two surfaces would need 913 more pages in this run.
No row grants ownership.

The private pair at GPU pages [65536,69696) and [69760,73920) would
avoid direct BAR2 addressing of the new surfaces. Their proposed slots
currently repeat the same live page as the final guard. Replacing them
requires exclusive table ownership and reader retirement. Furthermore,
OS allocation of ordinary backing RAM does not restrict other DMA
sources from addressing it directly. Neither moving the slots nor
changing only the graphics root protects the inherited blitter range.
A [drain](../intel-vtd-drain.md) alone cannot prevent new peer writes.

To reopen this route require independently verified, continuous
source or destination protection for the backing pages, aperture
aliases, control paths and tables, plus completion of earlier writes
and exclusion of firmware submissions. No such mechanism was identified
in this evidence. Keep native retirement, table changes, flips and
VT-d activation blocked.

```sh
PYTHONPATH=tools python3 -m unittest test_pro121_graphics_isolation test_pro121_exclusion test_bcm43602_inventory
python3 tools/pro121_graphics_isolation.py --release 872795e8fe96eea4 \
  COLLECTION/session-000662cf298639b0-00
```

Tests exercise both queue policies synthetically. The older enabled
capture from `e06dc09c36e78007` fails the PCI check for 00:1f.6.
Do not combine the two boots to claim a complete enabled observation.

### Presentation with the inherited mapping

A separate experiment could schedule CPU copies of small dirty regions
into the existing front buffer. This avoids new mappings and GPU
submission. It does not supply isolation or atomic presentation.
At the observed mode's nominal 268.50 MHz and 2720 pixels per line,
46 blank lines allow at most 466.0 microseconds. Moving 16,384,000
bytes in that time requires about 35.2 GB/s of payload alone. Do not
assume a full redraw fits.

First simulate whole damage batches with scanline wrap, tile-row
rounding, prefetch margins, delayed scheduling and posted-write
completion. Require a bounded copy time before scheduling behind the
scanout. Skip the optimization if bounds are missing, the batch spans
too many rows or timing is stale. Keep the existing presenter available
and avoid spinning or delaying USB service. No copy timings or tear-free
behavior have been demonstrated by this replay.

### Continuous exclusion for one display round trip

**No continuous provider identified.** Replayed three independent native
receipts with `python3 tools/pro121_exclusion.py --require-peers --release RELEASE SESSION`
and `python3 tools/pro121_graphics_isolation.py --release RELEASE SESSION`.
The table gives intervals in microseconds from the end of one sweep to
the start of the next. Counting each full sweep as observed is generous
because register reads are sequential.

| Release | Blitter | Route 0 to 1 | Route 1 to 2 | Route 2 to PCI 0 | PCI 0 to 1 |
| --- | --- | ---: | ---: | ---: | ---: |
| `b79a37ce661aa30c` | Disabled | 106146 | 2039 | 255 | 4140 |
| `6008690d3e1cfb1d` | Firmware | 106507 | 1999 | 256 | 4132 |
| `3efb02c544bd2fb6` | Disabled | 105817 | 2037 | 255 | 4118 |

The routing fields and peer configuration matched across samples within
each boot. Both dedicated PCI sweeps followed the last routing check.
The intervening display audio audit only covers that device. Eight of
the twelve other enabled functions lacked engine samples. Pending status
was unavailable for xHCI and PCH audio. These are observation gaps in
the wake diagnostic. They give no bound on a future flip and show no
actual interfering write.

**Firmware.** [UEFI boot services exit](https://uefi.org/specs/UEFI/2.10/02_Overview.html)
leaves runtime services available. The [graphics output protocol](https://uefi.org/specs/UEFI/2.10/12_Protocols_Console_Support.html)
describes the active framebuffer without granting the spare. Neither
establishes that hidden firmware cannot reenter. The [Air7,2 trial](../intel-tearfree-roadmap.md#post-efi-display-only-flip-on-air72)
assumes cooperative exit and also uses GT reset and peer isolation.
Even accepting that firmware assumption here leaves the DMA issue open.

**DMA.** [Broadwell volume 2, sections 2.11 and 2.14](https://cdrdv2-public.intel.com/330835/5th-gen-core-family-datasheet-vol-2.pdf#page=32)
describes unsnooped linear GMADR writes. Direct stolen-memory restrictions
alone cannot close this indirect path. Unsupported tiled accesses give
no guarantee of rejection. The inherited X fence ends exactly where
the 4,160-page spare starts. All 51 external choices lie outside it.
The seven aligned starts from page 4160 through 4544 that fit numerically
inside the fence remain part of the reserved original interval. None
has a spare ownership grant. Protecting only the chosen spare also leaves
49,153 linear aliases of primary page zero and the blitter ring exposed
as potential destinations. Addressability alone does not establish that
a particular requester can reach them or has issued a write.

**Required before exposure.** Establish a firmware handoff covering the
spare, original, translations and display controls through verified return
and cleanup. Independently exclude new competing writes on every path
and drain older traffic before backup. Maintain protection through final
release with a non-reusable generation and retain resources on uncertainty.
The shared remapper has translation off and the SSD engines remain running.
No SSD-safe transition has been established. More polling cannot supply
these guarantees. The paired silent and reported writes in
`make test-pro121-single-lease` demonstrate the distinction in RAM.

### Destination protection and cooperative exit

**Decision for the inherited spare.** No destination filter identified
here can give peers a different access policy from graphics while leaving
both remappers as found. The three sessions above carry no Pro PMEN or
protected-range readback. Air register samples cannot fill that gap.
The following bounds are a hypothetical fit check, with no register probe.

[By Intel's Broadwell rules (§2.7)](https://cdrdv2-public.intel.com/330835/5th-gen-core-family-datasheet-vol-2.pdf#page=25)
the protected memory regions must match and be enabled on every remapping
unit. They can operate with translation off. Programming only the
include-all unit would violate the platform rule. Applying the same
range to graphics gives no selective allowance for scanout. An exemption
for every required display fetch has not been established. The separate
DRAM protected range (DPR) sits immediately below TSEG. Graphics stolen
memory lies above TSEG in the [platform memory layout](https://cdrdv2-public.intel.com/330835/5th-gen-core-family-datasheet-vol-2.pdf#page=24).
DPR cannot be positioned over this inherited backing.

The [replay](../../tools/pro121_graphics_isolation.py) rounds the backing
outward at [1 MiB granularity (§4.5.15–16)](https://cdrdv2-public.intel.com/330835/5th-gen-core-family-datasheet-vol-2.pdf#page=200).
Page ranges below are half-open, relative to the aligned data stolen
base. The hardware limit is inclusive. No absolute register value is
derived. All three receipts gave the same results.

| GPU start pages | Effect of rounding the corresponding backing |
| --- | --- |
| 8704 | [8705,12865) becomes [8704,13056), adding one page below and 191 above |
| 8704 through 8896 in steps of 64 | All four include page 8704 outside the observed data run |
| 8960 through 11648 in steps of 64 | 43 fit geometrically without including the ring. None has the selected spare's CPU checks |
| 11712 through 11904 in steps of 64 | All four include firmware ring backing [16112,16128) |

Of the overlapping choices, 39 round to 17 MiB and 12 to 18 MiB.
There is no exact fit. The GPU and data page numbers differ by one.
Using the aperture address as the data address would miss that distinction.
A low-memory range over backing does not establish that the remapper
also filters a GMADR transaction before or after GGTT translation. Nor
does the above arithmetic prove protection for aliases, tables, the
handoff record, display controls or outstanding traffic. Keep the
shared-unit transition and the inherited SSD unchanged.

#### Pro handoff design for an observation-only experiment

The [Air loader](../../boot/air-handoff/main.zig) selects PCI device
1626. The observed Pro is 162b with subsystem 013f106b. Retain the Air
selector and record format unchanged. Reuse the following protocol
concepts with an independent Pro identity and version.

1. Bind one capture to a fresh boot identifier, the sibling loader's
   release and a reserved, checked memory extent. Bind both EFI samples
   to the Pro PCI identity, BARs, active pipe, live and programmed base,
   stride, fence, original and spare translations, ring and aliases.
   Preserve both inherited queue states. Record the boot CPU and SMI
   count. Fail closed on missing evidence or changes. No GPU reset,
   submission, spare access or PCI command changes.
2. Close EFI files before registering the exit notification. During the
   callback verify the reserved markers and CPU continuity, copy the
   record once and publish the base-bound marker last. Use no device
   protocols or boot services in the callback. Invalidate on repeated
   publication or child return.
3. Require independent evidence of successful exit. [UEFI §7.4.6](https://uefi.org/specs/UEFI/2.10_A/07_Services_Boot_Services.html#efi-boot-services-exitbootservices)
   specifies one notification even across repeated calls. A callback
   alone cannot distinguish a retry. At kernel entry use the
   [Air import checks](../../kernel/src/drivers/intel_air_boot.inc)
   for system table CRC and cleared service and console fields, reserved
   extent, marker and record agreement. Compare fresh live state before
   regular display clients. Reject stale, ambiguous or changed records.
4. Report only consistency across cooperative exit. A matching SMI
   count cannot promise future silence. A marker in ordinary RAM cannot
   attest its own DMA integrity. Even a successful import grants no
   spare writes, plane changes, engine retirement or VT-d activation.
   Keep firmware cooperation an explicit assumption separate from
   enforced peer exclusion, prior traffic drainage and reader retirement.

Host validation used the six existing Zig early seed tests, including
dirty memory, duplicate transfer, sibling release, CPU and SMI changes
and GGTT alias checks. These exercise the Air protocol only. No Pro
callback, firmware image or boot path has been installed.

### Control buffer confinement rehearsal · 2026-12-19

The host-only `wifi-control` fixture exercises the shared peer table
encoder with four invented, dedicated 4 KiB pages for requester 03:00.0.
Submission and input permit device reads only. Completion and reply
permit device writes only. The separate domain leaves the USB and
audio mappings unchanged. There is no SSD context in this experiment.
The normal decoder still rejects any Wi-Fi context. The candidate is
never installed or used by a device.

`PYTHONPATH=tools python3 -m unittest test_pro121_vtd` walks the whole
image. It rejects omitted, widened, reversed and redirected leaves,
mixed profiles and stale generations at every simulated lifetime step.
A mapping covers the entire page. The two writable pages hold a 64 × 24
byte completion queue and a four-byte reply. The remaining 6,652 bytes
must stay private and guarded through withdrawal, invalidation and drain.
A guard can detect corruption after the fact and cannot enforce byte
bounds. These permissions are a proposed minimum, not firmware acceptance.

Keep bus mastering disabled. This rehearsal cannot supply the missing
continuous SSD handoff, validated prior transfer drain or an independent
recovery path for the shared unit. The Air equivalent-root transition
starts with translation already active. The Pro starts with it off.

### Continuous protection of the inherited spare after the transfer expansion

**Decision on 2026-12-19.** Keep the spare inaccessible. The larger
software transfer holds all 4,160 entries. No documented hardware
mechanism examined here provides selective, continuous protection with
the inherited GPU state and shared remapper left in place.

The [offline replay](../../tools/pro121_efi_continuity.py) uses only
release `c52f5528e7050136`, session `000662f56b40d9bc-00` for this
assessment. Its [EFI guards](../../boot/pro121-handoff/observer.zig) and
[kernel collector](../../kernel/diagnostics/pro121_efi_snapshot.c)
match that release's source at `cdedc9aa7`. Both require graphics PCI
command 7 and fixed memory BARs. Neither captures the aperture size
register (MSAC), the I/O BAR base or a continuing lock. The comparisons
and fingerprints cover sampled state. The replay does not reconstruct
the raw page table. The reserved blitter interval is an exclusion in
the design, independent of whether the blitter ran during this boot.

#### Could a smaller graphics aperture protect the spare?

[Volume 2 of Intel's Broadwell mobile datasheet, MSAC](https://cdrdv2-public.intel.com/330835/5th-gen-core-family-datasheet-vol-2.pdf#page=83)
sets the smallest enabled aperture at 128 MiB, or 32,768 pages.
The last possible slot ends at page 16,064 exclusive. All 51 choices
overlap on [11904,12864). Every choice and the reserved blitter range
are inside even the minimum aperture. At that size 16,385 linear
entries from 16,383 onward still point to the first primary page.
These are lower bounds while decode is enabled. No BAR was resized.

[Intel §§2.11 and 2.14](https://cdrdv2-public.intel.com/330835/5th-gen-core-family-datasheet-vol-2.pdf#page=32)
describe linear aperture writes including DMI traffic. This is a
possible route. It does not establish that any particular peer can
use it or that an unobserved write occurred. A direct DRAM restriction
alone does not demonstrate control of this route.

#### Would protecting the spare's table pages suffice?

The 4,160 eight-byte entries cover nine 4 KiB pages at every aligned
start, including 448 adjacent entries. The selected block uses table
pages [17,26). A hypothetical page-granular filter for starts 11,776,
11,840 and 11,904 would also encompass the ring's 16 entries and the
first repeated primary alias. This concerns table pages, independently
of 1 MiB rounding of physical data pages. There is no claim that such
a filter exists.

The initial survey rules out additional references to the spare.
An unprotected entry elsewhere could acquire a new reference without
changing any of the nine pages. A solution based on translation
integrity would have to cover all 2,048 global table pages or provide
equivalent independent alias prevention, including cached translations.
It must also cover the display registers and paths that can change
the decode itself.

#### Can the CPU display lock and PCI command bits close the remaining paths?

* [Intel §3.2.3](https://cdrdv2-public.intel.com/330835/5th-gen-core-family-datasheet-vol-2.pdf#page=73)
  distinguishes graphics bus mastering from memory and I/O decode.
  None of those bits expresses a per-writer policy for this slot.
  Disabling memory decode would also remove the documented software
  access path used by the observer. No safe handback is proved.
* [Intel §2.9](https://cdrdv2-public.intel.com/330835/5th-gen-core-family-datasheet-vol-2.pdf#page=31)
  and [§§3.2.10–12](https://cdrdv2-public.intel.com/330835/5th-gen-core-family-datasheet-vol-2.pdf#page=76)
  describe the MMIO table alias and an indexed CPU I/O path to graphics
  registers and translations. The command guard requires I/O enable.
  Access also depends on device state. Treat this as a firmware/CPU
  obligation, without assuming DMI peers can issue upstream I/O cycles.
  Ordinary CPU page permissions alone do not govern port I/O.
* The same datasheet lists trusted graphics ranges as unsupported.
  The [protected audio/video register](https://cdrdv2-public.intel.com/330835/5th-gen-core-family-datasheet-vol-2.pdf#page=51)
  documents a configuration lock. It supplies no documented general
  desktop policy allowing this CPU writer and the display while
  excluding firmware, GPU work and peer traffic from this slot.
  The previously assessed DPR and matched remapper regions leave the
  same selectivity or placement gaps.

**Next admission criterion.** Require a platform provider with a
documented allowlist for the CPU and display, enforced against competing
agents for the full interval. It must protect configuration and both
control paths, prevent new writes, independently complete prior work,
then capture a fresh baseline under protection. Keep that protection
through reader retirement, restoration and verified release. No such
provider was identified. Additional register samples might reject
a configuration but cannot establish that lifetime. The shared unit
still sampled translation off, and the SSD list and receive engines
were running. No native transition or physical retry is indicated.

Reproduce from the SrvrOS checkout with the archived run directory.

```sh
python3 tools/pro121_efi_continuity.py ../hardware-macbookpro12-1/efi-c52f5528e7050136
PYTHONPATH=tools python3 -m unittest test_pro121_efi_continuity test_pro121_efi_report test_pro121_graphics_isolation test_pro121_exclusion
```
