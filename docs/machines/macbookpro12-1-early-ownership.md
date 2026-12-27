# MacBookPro12,1 early graphics ownership without switching VT-d

Reviewed December 24, 2026 against `7859fbb0a`, main `cc7b0298d`,
Pro12,1 [private scanout model](https://github.com/PaulMDemers/SrvrOS/pull/672)
and Pro11,2 [PR #681](https://github.com/PaulMDemers/SrvrOS/pull/681)
at `bca7ce4c2`. **Software reservations are feasible. Neither inherited
queue state is eligible for native takeover.** No display or PCI writes,
reset, engine retirement or remapper operations were tested on the Mac.

## What the other Pro actually does

There are two separate bodies of work.

* The existing Haswell [display rehearsal](../../kernel/diagnostics/pro112_rehearse.inc)
  checks a read-only graphics remapper sample, a sole CPU root, table
  contents, aliases and cache state. Its [engine path](../../kernel/diagnostics/pro112_park.inc)
  clears the valid bit of a specific enabled-empty blitter once.
  It does not run the [Air reset sequence](macbookpro12-1-air-ownership.md).
  Its invalidation posting read is explicitly insufficient for reuse.
  [Backing stays reserved until reset](../../kernel/diagnostics/pro112_reserve.inc).
  This is a useful containment pattern. It cannot establish a Broadwell
  submission hold. Haswell has four surveyed engines, 32-bit entries and
  a different ring address. Broadwell has five engines and 64-bit entries.
  Even the enabled-empty Pro12,1 state has a different ring base
  (`0x03eef000` versus `0x03ef0000`). Do not port the disable store.
* The newer Pro11,2 changes are for WLAN and device ownership.
  The [PCI claim](https://github.com/PaulMDemers/SrvrOS/blob/bca7ce4c2a3a48ed3721f4eba93e970953826163/kernel/include/srvros/pci_claim.h)
  blocks public configuration writers and rescans. The
  [DMA broker](https://github.com/PaulMDemers/SrvrOS/blob/bca7ce4c2a3a48ed3721f4eba93e970953826163/kernel/include/srvros/dma.h)
  pins memory and retains failed domains. **The caller must already
  supply the hardware guard.** Neither API stops inherited DMA, intercepts
  firmware or owns graphics MMIO. Its optional PCI master transition
  requires command 0x402 or 0x406. The inherited Pro12,1 GPU profile
  requires 7. Do not use that transition for graphics.

The Pro11,2 peer diagnostic pins a specific inventory, requires blocked
Intel graphics at its USB checkpoint and keeps claims until reboot.
Its EFI agent survey identifies pre-loader relationships without
disconnecting drivers. Its Q35 retirement tests control the previous
owner and enable translation and interrupt remapping. Its queue API
requires an already active owned remapper. None describes this Pro's
running AHCI controller with translation off. The newer USB and HID
changes have no role in a display-only takeover.

## Evidence from the combined host fixture

The fixture used the unmodified PR #681 PCI, PMM and DMA sources,
the [26-function Pro12,1 inventory](../../tools/fixtures/bcm43602-pro121-pci.tsv),
synthetic PCI transports and RAM, and the existing [Broadwell pipeline
model](../../kernel/diagnostics/pro121_pipeline.h). It did not attach
an actual device. The two observed blitter layouts are modeled separately.

| Test | Result and limit |
| --- | --- |
| PCI reservation | One 26-member request refused as expected. A GPU and display-audio pair plus three groups of eight succeed. All 26 reject competing claims and public legacy writes. The mock ECAM covers buses 0–4. Reacquisition changes generation. Four separate acquisitions need one enclosing startup guard. |
| Pipeline with only software reservations | Disabled and enabled-empty both refuse before any modeled block or invalidation. No provider assurance causes domain quarantine before any mapping. The test withholds unsupported proofs deliberately. It cannot measure hardware behavior. |
| Pair under synthetic provider | The broker refuses requests over 4,096 pages. Three allocations of 1,400, 1,400 and 1,360 pages per slot worked above 4 GiB with synthetic high-only free RAM. Clean drain returned 8,320 pages. A broker I/O address does not install a GGTT entry. Normal allocation does not guarantee high RAM. |
| Guard withdrawn at each of six CPU returns | Six refusals. All 8,320 pages stayed pinned in every case. CPU pointer checks protect the broker API. Existing kernel aliases still need VMM protection. |
| Failure at each of six independent unmaps after simulated drain | Already released pages ranged from 0 to 6,960. Failure on the fourth unmap left exactly one 4,160-page slot pinned. This is per-buffer cleanup by design. Validate the entire pair before **any** unmap. The first hardware trial should retain both slots until reset. |

The unchanged claim, DMA, MSI, I/O APIC, DMAR, queued invalidation and
legacy remapping host tests passed. The Pro12,1 private memory, mapping
and 173-case pipeline tests passed. These results do not grant rights
to the native driver.

### A concrete DMAR compatibility issue

The archived 136-byte table from this Pro has flags `0x03`. The PR's
[parser](https://github.com/PaulMDemers/SrvrOS/blob/bca7ce4c2a3a48ed3721f4eba93e970953826163/kernel/src/arch/x86_64/vtd_dmar.c)
rejects values above one. Bit 1 is the [x2APIC opt-out flag](https://github.com/torvalds/linux/blob/v6.12/include/acpi/actbl1.h#L743-L745).
A disposable inventory-only variant records it separately while leaving
the original admission API strict. It accepted the **unmodified** capture,
checked all 256 flag values, rejected 136 one-byte corruptions and
136 truncations, and passed the original profile tests. No parser
change was made in the repository or on the other Pro branch.

* Graphics 00:02.0 routes to `0xfed90000`. Its reserved physical interval
  is [0x8b800000, 0x90000000). This differs from the Haswell reservation.
* The other 25 PCI functions including SSD 04:00.0 route to
  `0xfed91000`, as do the recorded I/O APIC and HPET sources.
  This reports routing only. It neither reads active remapper registers
  nor constrains incoming writes. A graphics-only translation change
  cannot confine the other 25 functions.

## Candidate early sequence and stop point

1. Start before normal device drivers, userspace and secondary CPU
   scheduling. Preserve the original display, 34 MiB fence, 64 KiB ring
   and SSD boot reservations. Establish and verify the existing Wi-Fi
   fence **before** claims could suppress its configuration writes.
   Reserve the display token, console path, graphics submission port
   and sole CPU root. Do not disrupt AHCI or reconfigure USB.
2. Compare exact topology, firmware and interrupt routing. Acquire all
   software groups in a serialized interval with actual generations.
   Check every claim again before making one common baseline. Refuse
   partial acquisition. Quarantine all affected groups together on loss
   after publication. The broker quarantines its own group only.
3. **Stop here today.** Prior to a first hardware mapping, require a
   provider covering firmware and proxy submissions, outstanding work
   across all five engines and physical peer access to the proposed
   buffers, table and control pages. The [running SSD review](macbookpro12-1-vtd.md#can-firmware-submissions-be-excluded-with-the-ssd-running)
   found no such authority. Its protected command list and receive
   pages establish allocation safety only. A read-only pre-loader survey
   could identify a conflicting EFI agent. Absence of an agent cannot
   certify a continuing handoff. Repeating idle snapshots cannot fix this.
4. Only under an authorized owner could a fresh complete mapping
   baseline, protected bind, verified invalidation, first device fetch,
   latch, original return and pair-wide restoration be qualified.
   Keeping backing pinned until reset addresses late reuse alone.
   It cannot make the initial mapping safe. Keep standard Home as the
   clean pre-write fallback. An uncertain mutation must retain resources
   and stop instead of transferring ownership to ordinary drivers.

## Integrated host simulation on December 24

Run `make test-pro121-early-owner` in the Pro12,1 checkout. See the
[December 25 update](#post-efi-admission-on-december-25) for the current broker pin. The
[runner](../../tools/pro121_early/run.sh) extracts two immutable Git trees
into temporary space. The December 24 version used the PCI registry, PMM and DMA implementation
from #681 at `bca7ce4c2` and the private Broadwell desktop from #672 at
`38aeff887`. Both commit objects must be present. The target is optional
while those dependencies are outside main. Rebuild with
`SANITIZE=1 make test-pro121-early-owner` for address and undefined behavior
checks. Each terminal test runs in its own process to prevent an in-place
reset from hiding leaked ownership.

The [replay](../../tools/pro121_early/replay.py) reads the archived engine
and requester fixtures. It checks the recorded topology, commands, USB
and audio run bits, shared remapper status and running AHCI command and
receive engines. The two SSD addresses are synthetic reserved pages from
the SSD fixture. There are no reads of their contents. The early Wi-Fi
command must already be 2. A later change at 00:1b.0 from 6 to 0x406 in
the archive is replayed as a conflict if it occurs during this interval.
This rules out quietly carrying all four groups into normal driver startup.
It says nothing about which physical agent made that change.

The [owner](../../tools/pro121_early/owner.h) serializes the boot path,
seals the participating blitter port and holds the display token across
all four claims. A partial acquisition unwinds in reverse order while
the caller still owns its claims. The display epoch, four claim
generations, five-engine queue, protected 16-page ring, both slot grants
and independent external holds must agree. A reported lapse is sticky
even if every sampled value returns. Observations alone refuse before
a simulated traffic block, DMA attach or graphics store.

Only the synthetic positive provider supplies continuous exclusion.
The existing pipeline model must also see new, complete pipeline and
memory progress for every engine and reopen traffic under that exclusion.
The DMA broker then supplies six pinned spans of 1,400, 1,400 and
1,360 pages per image above 4 GiB. The [display adapter](../../tools/pro121_early/display.c)
borrows those exact CPU addresses and physical runs. The mock IOVAs are
separate from the graphics virtual addresses. No GPU bus-master transition,
VT-d switch or hardware cache operation occurs.

For each queue state the positive test compares all visible pixels after
each of six alternating window positions, returns to the inherited plane
and checks the full table, blitter, original framebuffer, padding, reader
pins and both invalidations. Only after a verified drain can the desktop
close its views and return the display token. The four PCI claims and
8,320 physical pages stay reserved through simulated reset. This is a
terminal diagnostic, with no normal driver handoff.

The [fault suite](../../tools/pro121_early/test.c) includes collisions at
all 26 identities, missing evidence for either slot, changed generations,
lost claims, reentry, a changed ring, interrupted binding, copying,
restoration and release. Per queue it checks 13 pipeline failures and 26
DMA or display failures after the first possible mutation. Each retains
all acquired groups and every allocated page. The model never frees the
first part of a pair on the strength of an individual buffer teardown.

**December 24 decision** closed admission at step 3. PCI reservations cannot
produce the assumed firmware, proxy, submission, peer and cache guarantees.
The next hardware question was whether any pre-loader EFI agent still
owns graphics or display audio. A read-only agent census could disprove
a clean handoff. Even a clean census would still require a continuous
provider before a first native bind. No reboot is needed to run these tests.

## Post-EFI admission on December 25

**Decline before blocking GPU traffic.** The last native return
`978769398aff11f4` had matching graphics and wake endpoints. Every
sample is compatible with a quiet interval, a repeated write of the PCI
Command bits, a wake pulse, or a repeated write and two pulses. The
[offline check](../../tools/pro121_early/inspect_return.py) constructs
these four example histories. It cannot determine which occurred. The
observer's exit timestamp records a notification, which can precede the
return of ExitBootServices. No EFI snapshot or event slot is a lease.

The [host contract](../../tools/pro121_early/post_exit.h) separates the
independent kernel entry record after successful exit from the synthetic
provider. Both must identify the same boot and entry. Bind every result
to the display epoch and all four PCI claim generations. First exclude
foreign writers, then take a fresh two-pass kernel baseline of Command,
wake, original display, table and ring. The model represents the latter
three by synthetic identities. The pinned desktop fixture separately
checks concrete contents. Sample again after traffic reopens, before
attaching private memory. A sample from outside that interval cannot
substitute. Sequence numbers order provider operations within one test.
They are unrelated to the EFI TSC readings.

| Required evidence | What remains open on this Mac |
| --- | --- |
| Runtime firmware and SMM | The kernel can avoid calling runtime services and dispatching AML during an early trial. It cannot establish a continuous SMM exclusion from the count of SMIs. |
| Platform wake, panel and audio paths | Treat the known exit callbacks as potential writers through successful exit. Resolve any residual work and exclude subsequent equivalent writes through GPU controls, AUX, SMBus and display audio. The model does not assume those callbacks remain registered after exit. |
| Sideband, CPU aliases, submissions and route configuration | Exclude indirect access, foreign mappings, changes to forwarding and new work, including the enabled-empty 64 KiB blitter. Pin its backing in either state. |
| Foreign DMA | Protect the actual destinations while the SSD keeps running. A software claim prevents cooperating writers. The shared unit still has translation disabled. Routing the GPU independently cannot establish this protection for all incoming paths. |
| GPU completion | Require evidence of old readers, cache writeback and translation completion distinct from idle queues, self-clearing requests and posting reads. No native provider has supplied it. |

### What the positive simulation assumes

Each writer has a continuous generation that must change on **every**
lapse. A detected loss stays latched even if the provider restores the
old fields. Without a reliable exclusion mechanism or loss notification,
a transient change remains undetectable. Only the host fixture supplies
these generations.

The DMA coverage matrix uses the 26 functions in pinned enumeration
order, an unresolved EFI-only 00:16.1 and a catch-all for paths outside
enumeration. These are 28 coverage obligations, not 28 detected devices.
Include disabled requesters that could be enabled later. Require coverage
for controls, translations, original scanout, blitter ring, each private
arena and memory holding owner state. Only authorized accesses by the
owner are permitted. The two synthetic 24 MiB physical ranges cover the
allocator holes as well as the six actual runs. No part of this model
blocks the SSD's access to its own command or receive buffers.

1. Under continuous protection, block simulated traffic once. Require
   a fresh, ticket-specific drain across the same matrix before crediting
   any GPU progress. Reject missing routes independently on each side
   of the block.
2. Require the ordered L3 response, fresh pipeline and memory progress
   on all five engines, eight bank checks and selector restoration.
   Require all five invalidations and a separate completion receipt after
   the global posting read, before reopening. Keep outer protection held.
3. Verify bind and restoration separately, including the system agent
   transaction and every run's five-engine translation mask. For each
   presentation reserve the three incoming spans using the
   [updated #681 broker](https://github.com/PaulMDemers/SrvrOS/blob/3acbd2133cc6bc5371a99a0adcc339c4141f23ef/kernel/include/srvros/dma.h).
   Keep the previous three spans outstanding until the independent display
   model accepts the matching slot, sequence, pixel visibility, flush and
   reader retirement. These tickets conservatively cover the entire
   frame operation. They only account for work admitted by this fixture.
4. Complete the last three tickets after verified return to the inherited
   surface. Seal admission, require zero pending requests and independently
   drain the domain. Retain all 8,320 pages and all four claims. Any
   uncertainty from the first possible block quarantines the owner.
   This path has no native recovery, handoff to ordinary drivers or page
   reuse after shutdown.

The physical replay and the simulation have separate inputs. Run
`python3 -IB tools/pro121_early/inspect_return.py RUN_DIRECTORY` with
the archived v8 directory to check its launch, checkpoint, file hashes,
three cumulative snapshots, PCI identity and safety observations.
That boot did not measure blitter state. The host tests use the earlier
engine inventory and both synthetic queue variants. The later HDA
configuration change in that inventory is a fault input only.

### Next decision

The [earlier protected-range analysis](macbookpro12-1-vtd.md#destination-protection-and-cooperative-exit)
covers the inherited spare. Its stolen-memory rounding calculations
do not apply to the two new high arenas. The selectivity problem still
applies. A common deny range covering an arena would need proof that
the display can still fetch the authorized image and tail. Even that
would leave the other destinations in the matrix to protect. A
graphics-only remapper would leave the separate shared path open.
The updated DMA broker can seal its software queue and account for
requests. Its emergency hardware cutoff requires an independently owned
remapper or configuration authority. Neither is part of this test.

Before another boot, identify a specific mechanism that can exclude
external writes to one of these destinations while leaving AHCI running.
For any candidate record the initiators, address aliases, lock lifetime,
pending-write completion and path for reporting loss. Test those limits
against the matrix. A missing path is decisive even if all other routes
are covered. A useful read-only boot would check the actual configuration
of that mechanism against a prediction. Another pair of identical EFI
and kernel wake readings would leave every missing guarantee open.

## Destination filtering on December 25

**No complete hardware filter was established under the unchanged-controller
constraint.** The private slots can avoid one inbound path through the
graphics aperture. Direct DMA to their physical pages is a separate
path. The [comparison](../../tools/pro121_early/protection.py) replays
two MacBookPro12,1 archives independently and evaluates hypothetical
protected ranges in the host allocator. There are no hardware callbacks.

### Which accesses remain possible

| Candidate | What it can establish | Unresolved requirement |
| --- | --- | --- |
| Off-aperture GPU slots | Under fixed, legal BAR decoding and a known GGTT vector, a linear GMADR write cannot select either private image | Prevent other aliases, direct system RAM writes, later PTE changes and BAR reconfiguration |
| RAM above 4 GiB | Excludes a source confined to direct 32-bit addressing with no aliases | The running AHCI controller advertises 64-bit addressing |
| Graphics-only translation | Could constrain requests traversing the graphics unit | The other 25 enumerated functions route separately, including AHCI. No change to either unit was attempted |
| DRAM protected range | A processor-only range below TSEG could protect suitable CPU data | Cannot cover the high pair, stolen originals or graphics controls |
| Protected high memory region | An effective region could block direct DMA to the high pair with translation off | Both units require matching protection. No selective allowance for the display is established |
| Software PCI claims, CPU mappings, PMM pins and broker tickets | Constrain cooperating software, CPU aliases and admitted work | Do not intercept independent device traffic, firmware stores or indirect GPU programming |

[Intel volume 1, page 37](https://cdrdv2-public.intel.com/330834/5th-gen-core-family-datasheet-vol-1.pdf#page=37)
separates the graphics and default DMA engines. The
[recorded DMAR routes](#a-concrete-dmar-compatibility-issue) put
04:00.0 on the default unit. In both `a5fd425aab55b9ec` and
`978769398aff11f4` the two AHCI samples had running command and
receive engines and no reported active commands. The shared unit's
translation bit was clear. The
[engine sampler](../../kernel/src/drivers/bcm43602_engines.inc) derives
`wide=1` from CAP bit 31. [AHCI 1.3.1, page 23](https://www.intel.com/content/dam/www/public/us/en/documents/technical-specifications/serial-ata-ahci-spec-rev1-3-1.pdf#page=23)
defines that capability. The locations of the two pinned AHCI structures
do not limit the addresses that the controller can represent. This
observation is no indication that the SSD accessed graphics memory.

### What placing the slots outside the aperture buys

The pair trial recorded raw GMADR `0xb000000c` twice and four complete
walks with zero hits on the private backing. Its RAM rehearsal used
GPU pages [65536,69696) and [69760,73920) with a 64-page gap.
The #672 desktop simulation instead uses [131072,135232) and
[139264,143424). The first slot there begins at 512 MiB. Both layouts
remain within the 4 GiB GGTT and clear of the last guard.

[Intel volume 2, section 3.2.24](https://cdrdv2-public.intel.com/330835/5th-gen-core-family-datasheet-vol-2.pdf#page=83)
defines aperture sizing. Only legal 128 and 256 MiB sizes satisfy
alignment at this base. An Ubuntu resource read independently reported
a 256 MiB BAR. Neither archive supplied a same-boot MSAC reading.
Reject illegal encodings. Require ongoing ownership of the decode
and table before relying on this geometric bound. In particular
[sections 2.9 and 2.14](https://cdrdv2-public.intel.com/330835/5th-gen-core-family-datasheet-vol-2.pdf#page=30)
distinguish the aperture from GTTMMADR and the I/O index/data path.
Do not extrapolate DMI behavior to a complete OPI exclusion.

The [host check](../../tools/pro121_early/exposure.h) calls the shared
aperture decoder and checks all 1,048,576 synthetic PTEs before binding,
after binding and after return. In the bound state require one exact
physical page per designated slot entry and no other entry pointing
into the six runs. Include both 128-page fetch tails, both 32-page
padding areas and the final GGTT guard. In the unbound states reject
every reference to the runs. The strict flag-one encoding is specific
to these host fixtures. No native PTE validation or authority is inferred.
The [negative tests](../../tools/pro121_early/test_exposure.c) exercise
every MSAC byte and inject an aperture alias for every page in both
layouts. They also check band edges, mistaken high bits, the ring,
the gap, the last aperture entry and the final guard.

### Why the high region cannot qualify the pair

[Intel volume 2, pages 24–25](https://cdrdv2-public.intel.com/330835/5th-gen-core-family-datasheet-vol-2.pdf#page=25)
allows protected regions independently of translation and requires
matching regions enabled across the remapping units. The
[graphics](https://cdrdv2-public.intel.com/330835/5th-gen-core-family-datasheet-vol-2.pdf#page=167)
and [default](https://cdrdv2-public.intel.com/330835/5th-gen-core-family-datasheet-vol-2.pdf#page=199)
PMEN descriptions specify blocking for covered DMA with translation off.
A blocked request need not produce a remapping fault. Waiting for a
fault is therefore unsuitable for proving a clean interval. Intel also
recommends avoiding overlaps with firmware RMRRs. The other protection
range immediately below TSEG does not reach these destinations.

Assume optimistically that every direct external DMA path is filtered
and the matching high region was already enabled. The 39-bit registers
use bits 38 through 20, with an inclusive upper limit. In the synthetic
pair, six runs at 8 MiB spacing start at 4 GiB. They use 32.5 MiB.
Of the 1,176 distinct nonempty MiB-aligned intervals within the two
24 MiB arenas, only the first 46, 47 or 48 MiB cover every run.
The 46 MiB envelope includes 3,456 extra pages. Protecting the entire
48 MiB reservation as required by the existing host contract includes
3,968 extra pages. Those numbers apply only to this allocator model.
Native physical band addresses were deliberately omitted from the
cache log. Even packing the pair contiguously on a MiB boundary would
take a 33 MiB region.

If display fetches are subject to the same block, all three covering
intervals deny required reads. If fetch treatment is unknown, no
interval qualifies. An explicitly hypothetical display exemption
passes the geometry test only. It does not supply continuous enforcement,
other destination coverage, reader retirement or prior write completion.
Neither physical session established PMEN state. No protection registers
were changed or tested for writable bits.

### Decision for the next boot

An MSAC sample can narrow the aperture size but cannot close the direct
DMA path. PMEN readback alone could only establish configuration. No
available read-only outcome would supply the missing selective fetch
contract. Keep the original display and scanline presentation. Before
a native trial, require a documented inbound filter that preserves
authorized display fetches and AHCI operation, plus a way to establish
its lifetime and drain. The firmware, submission and GPU completion
conditions above remain independent.

Reproduce the host checks with `make test-pro121-early-owner` and the
archive comparison with
`python3 -IB tools/pro121_early/protection.py CACHE_DIRECTORY PLATFORM_DIRECTORY`.
The archive arguments refer to the original pair and v8 trial directories.

## Running SSD during the first flip

The [single-image model](macbookpro12-1-air-ownership.md#single-image-handback-in-ram)
now checks a candidate restriction on **what 04:00.0 can issue**. This
would let AHCI continue receiving traffic while the graphics owner
checks out one image. It requires a cooperative controller, control
over every source of submissions and independent completion of old
work. No such continuous provider has been established on the Mac.

### What the machine actually recorded

The [archive replay](../../tools/pro121_early/protection.py) verifies
the three successive logs per release against the saved digests. It
keeps the sessions separate. Neither logged a physical private image
address or a continuing AHCI lease.

| Release | Command list | Receive area | Pin evidence |
| --- | --- | --- | --- |
| `a5fd425aab55b9ec` | `0x74d03000`, 1,024 bytes | `0x74d04000`, 256 bytes | Installed and checked again after USB and audio allocation |
| `978769398aff11f4` | `0x74d03000`, 1,024 bytes | `0x74d04000`, 256 bytes | Installed, no later pin report in this trial |

The [sampler](../../kernel/src/drivers/bcm43602_engines.inc) reads the
port registers, including both halves of each 64-bit base. It does
not inspect the buffers. The reported extents total 1,280 bytes.
The allocator reserves two complete pages (8,192 bytes). The late
`match=0` values mean neither page appeared in the audited USB or
audio lists. The addresses repeat across boots even though the lower
bound of the enclosing memory map entry changed. Future trials must
obtain their own addresses and reservations.

### What a source restriction would have to guarantee

* Admit only the single-port, fixed-base profile. The strict model
  permits command-list reads and receive writes within their exact
  byte intervals. Exclude command submission, descriptor writers,
  changes of base or receive mode, and independent firmware issuers.
  Preserve routing, exclusive backing, the AHCI running state and
  the bound PCI and display generations. Account for all other traffic
  or refuse. [AHCI 1.3.1](https://www.intel.com/content/dam/www/public/us/en/documents/technical-specifications/serial-ata-ahci-spec-rev1-3-1.pdf#page=36)
  describes FIS receive operation. A new command can introduce command
  header updates and data destinations outside those two intervals.
* Account separately for interrupt writes. The fixture assumes message
  delivery is disabled for this source. A future implementation could
  instead supply an independently maintained safe route for all messages.
  The two archives have no such receipt. See [AHCI interrupt modes](https://www.intel.com/content/dam/www/public/us/en/documents/technical-specifications/serial-ata-ahci-spec-rev1-3-1.pdf#page=118)
  and [PCI message writes](https://docs.kernel.org/PCI/msi-howto.html).
* After excluding new work require a fresh, ticket-bound completion for
  earlier activity, including pending writes. An [ordered device read](https://docs.kernel.org/driver-api/device-io.html)
  may help order prior bus writes. It cannot stop future issues or
  establish completion of work still inside a controller. The current
  port samples have no enclosing exclusion interval. The [32-slot
  replay](macbookpro12-1-vtd.md#offline-evidence-and-next-decision)
  explains why the two clear masks alone cannot serve as a drain.

The [host adapter](../../tools/pro121_early/ssd_source.h) uses the
fixture's two synthetic reserved pages. It checks one source in the
28-route matrix. The other 27 remain independent assumptions. All
4,160 allocated pages and the holes in the first 24 MiB arena are
outside the admitted extents. Other protected objects must stay off
the two reserved pages under stable address decoding. The early owner
cannot rely on confinement unless every path obeys these bounds
continuously. Detecting a conflict after a write would be too late.

The [tests](../../tools/pro121_early/ssd_test.h) keep legal simulated
traffic flowing before bind, after bind, after each latch, after
restoration and before revocation. A reported lapse is permanent for
that lease. A missing hold declines before starting. A bad completion
or a later conflict retains resources and blocks desktop handback.
The simulated messages and commands are event descriptions only.
No registers, physical buffers or storage devices are accessed.

### EFI client and independent Home control

[Storage history](../../tools/pro121_early/storage_history.py) checks
three growing, hash-matched logs for each of eight EFI PCI surveys.
All eight record Samsung `144d:a801` at `04:00.0` before and after EFI
exit, with **one EFI driver open record** on PCI I/O before exit. The
[collector](../../boot/pro121-handoff/agents.zig) counts entries opened
by driver or by driver exclusively. The count supplies no image identity.
The graphics-oriented route reports have no driver link for this
controller. They cannot tell whether its driver registered an exit
callback, submitted work or continued operating after EFI exit.

All eight show the same two SSD pages as the private-pair observation.
A separately selected Home session `0006636c60f0c703-00` instead used
`0x74d06000` and `0x74d07000`. Both pages moved by 12 KiB. Its verified
desktop release was `67797f99737744c2`. It supplies no EFI evidence for
the incomplete `7446912d410589f9` trial. Do not hard-code either pair
into a future driver.

For local reproduction, pass the private archive directories. The
eight EFI directories may be supplied in any order.

```sh
python3 -IB tools/pro121_early/storage_history.py "$HOME_CONTROL" \
    "$PCI" "$BORROW" "$PATH_SURVEY" "$MARKERS" "$PANEL" "$CONNECTOR" "$EXIT_SURVEY" "$PLATFORM"
```

### Native SSD manager association

The separate [version 9 trial](macbookpro12-1.md#native-storage-identity-return)
identified one PCI I/O manager for 04:00.0. Both EFI checks attributed
it to the PCI AHCI file `95af7e4d-c45d-47ff-aeb2-d9bc13466b3f`,
version `0xfffffff0`. The three binding methods matched the offsets
in the local firmware capture. The image was separate from the
graphics providers. The eight historical surveys above remain a
control without an image link.

The kernel saw both engines running twice with no issued or active
commands. Its initial reservation covered the pages at `0x74d03000`
and `0x74d04000` for this boot. All three log snapshots contain the
same two samples. They cannot exclude a transient stop and restart,
late receive traffic, outstanding writes or subsequent submissions.

**Next evidence.** Check whether any other firmware component can
submit work or change the buffer bases across exit. Identify how to
verify prior work completion and bound interrupt destinations while
both engines continue running. No driver disconnect, storage command,
MSI change or live graphics action follows from this identity match.
Continuous SMM exclusion remains unproved.

### Indirect submissions and the limits of passive completion checks

The captured 186.0.0.0.0 AHCI file above installs Block I/O, Disk
Info and two additional interfaces at RVA 0x295e. It then requests
recursive driver connection at 0x29b4. Higher layers can therefore
reach the SSD without a second PCI I/O driver open. A child path can
exist even without a matching PCI I/O child open. The analysis below
is static. The observer never calls these methods.

| Path in this file | Evidence and limit |
| --- | --- |
| Standard Block I/O | The table built at 0x19e2 points to read, write and flush methods at 0x1c35, 0x1c70 and 0x1c8f. The disk paths can converge on the command routine at 0x3fb4. Even the cache flush can issue a command. |
| Separate submission and status | The interface installed under `5b27263b-9083-415e-889e-6432caa9b813` has methods at 0x1ec3 and 0x1f6f. The first passes a flag of one at 0x1f48, where the ordinary read sets zero at 0x1c5d. The flag travels through 0x2bda and 0x3fb4 to 0x41e5. After writing PxCI at 0x42e2, the branch at 0x42ed can return without the wait at 0x42f9. |
| Status and recovery | The second method checks interrupt status and can read PxCI through 0x3f84. On an error path it calls the engine stop helper at 0x2001. Treating that method as a passive poll would violate SSD continuity. |
| Other callers | The first method can locate another protocol and call it before submission. A conditional timer can also reach port service code. A GUID reference, open record or method address alone never proves a call occurred. |

The [EFI observer](../../boot/pro121-handoff/storage_clients.zig)
enumerates Block I/O handles and selects strict, whole-node descendants
of the known AHCI controller path. It requires one top-level disk with
unique paths beneath it. It compares the ordered handles and paths,
protocol identifiers and individual open records twice before starting
Limine. The two surveys use bounded buffers in the EFI image. No storage
interface pointer, method invocation, firmware path, serial number or
client address crosses the handoff. Version 10 uses 36 previously
reserved bytes. Earlier profiles require those bytes to be zero.

`media` includes the disk and nested Block I/O handles. `paired` counts
handles advertising both additional interface IDs. `opens` counts
records by protocol and by open mode, with driver-exclusive counted
once as a driver. `agents` counts distinct non-null agent handles.
`split` reports the specific interface above. Its records are a subset
of `other` and must not be added again. The counts include metadata
clients. They are neither operations nor a census of all possible
callers. [UEFI boot services](https://uefi.org/specs/UEFI/2.10/07_Services_Boot_Services.html)
report tracked clients and deactivate timers during exit. The survey
cannot see previously cached references, later loader reads, untracked
firmware activity or SMM. Booting from the SSD can itself require
later transfers.

**Completion decision.** A useful drain must follow the last possible
unrestricted submission. Preserve the running engines and both pinned
pages. Require continuous control of submission, addressing and
interrupt routing before crediting any completion observation.

1. [AHCI 1.3.1](https://www.intel.com/content/dam/www/public/us/en/documents/technical-specifications/serial-ata-ahci-spec-rev1-3-1.pdf)
   describes PxCI, PxSACT and PxCMD.FRE. Two clear command masks give
   two observations. An entire transfer can fit between them, and the
   enabled receive engine can still update its FIS area.
2. [Block I/O FlushBlocks](https://uefi.org/specs/UEFI/2.10/13_Protocols_Media_Access.html)
   concerns persistence on the medium. It cannot certify host DMA
   completion. [PCI I/O Flush](https://uefi.org/specs/UEFI/2.10/14_Protocols_PCI_Bus_Support.html)
   covers posted writes at the host bridge. The device and intervening
   bridges require their own ordering step. Neither EFI operation is
   invoked. A pre-loader flush would also precede possible later I/O.
3. No verified post-exit controller and fabric completion guarantee or
   continuous writer exclusion is available. The observation cannot
   satisfy the simulated drain ticket. Even a report with no clients
   leaves the first graphics checkout blocked.

There is a narrower conditional path. The [Linux device I/O
guide](https://docs.kernel.org/driver-api/device-io.html) describes
the ordering of PCI read responses behind outstanding DMA writes.
The Pro's early sampler already performs aligned volatile device reads
after checking the command masks. With verified ordering on this path,
such a response could cover earlier writes. It cannot prevent a new
submission, certify a command that has yet to post its data, or bind
future interrupt destinations. The earlier PCI status reading
`pending=0` supplies no such ownership either.

A local single-slot model interleaved issue, posted data and slot
clear with the two samples, an ideal ordered read and a later graphics
reader. Even granting this ordering, an issue after the second mask
sample can remain active at the graphics reader. Holding submissions
before the first sample and ordering the old writes together removed
that counterexample in the model. The control deliberately omits
queued commands, recovery, interrupt writes and new FIS receptions.
It grants no hardware permission. See `order.py` and `order.json`
in the unit's `efi-submit-9d8eff5ee` archive.

### Native split I/O observation

The [separate observer trial](macbookpro12-1.md#2026-12-25--native-efi-observer-and-ssd-client-survey-completed)
matched three of six Block I/O handles to the SSD, one disk and two
descendants. Two ordered passes agreed on 68 protocol open records
from 16 distinct agents. The totals count records once per inventory,
irrespective of each record's OpenCount.

| Grouping | Records |
| --- | --- |
| Protocol | 29 Block I/O, 4 Disk I/O, 1 filesystem, 34 other |
| Mode | 6 driver, 2 child controller, 60 shared, 0 exclusive-only |
| Private split I/O subset | 1 interface present, 0 tracked records |

The observer uses a different image handle from the GRUB-facing
launcher. This distinguishes an observer self-open from an inherited
launcher record without calling any storage method.

The order in [observer.launch](../../boot/pro121-handoff/observer.zig)
matters. Both client passes finish before childImage loads Limine from
the boot volume. The trial configuration then names the kernel on
that same internal EFI partition. The survey does not cover those
loads or subsequent operations through cached interfaces. The three
USB logs preserve the same two kernel engine samples. They do not
extend the observation interval.

A replay using the new session still found 12 conflicting sequences
among 24 admissible single-slot histories even with ideal read ordering
and both masks clear at the samples. This is a counterexample count,
not a measured rate. Moving the pre-loader inventory later by one
image load would still leave the kernel load outside its scope. A
useful completion test needs a boundary after the last possible
submission and a way to exclude later work throughout graphics use.
Do not call the private status method or stop the running port.

### Post-loader completion candidate

**Decision.** Keep the SSD running. The earliest useful candidate in
the existing two-pass audit is the final receive-base read after the
second pair of empty command masks, conditional on the guarantees below.
Only consider that sample after validating the entire audit and page
reservation. It supplies no completion ticket today.

#### What the archived release establishes

1. The staged Limine binary matches the pinned v11.4.1 release. The
   [Limine path](https://github.com/Limine-Bootloader/Limine/blob/v11.4.1/common/protos/limine.c#L475)
   reads the configured kernel before
   [EFI exit](https://github.com/Limine-Bootloader/Limine/blob/v11.4.1/common/protos/limine.c#L1643).
   [Exit retries](https://github.com/Limine-Bootloader/Limine/blob/v11.4.1/common/lib/misc.c#L250)
   matter. An EFI notification can precede a successful return.
   [UEFI boot services](https://uefi.org/specs/UEFI/2.10/07_Services_Boot_Services.html)
   end on success. This closes the ordinary loader path, without
   certifying device completion or excluding runtime firmware and SMM.
2. The Pro trial ELF contains no [Keep IOMMU request](https://github.com/Limine-Bootloader/Limine/blob/v11.4.1/common/protos/limine.c#L954).
   After EFI exit the [default loader path](https://github.com/Limine-Bootloader/Limine/blob/v11.4.1/common/protos/limine.c#L1887)
   can [disable active translation, interrupt remapping and queued
   invalidation](https://github.com/Limine-Bootloader/Limine/blob/v11.4.1/common/sys/iommu.c#L31).
   Both kernel observations found shared translation off. Its earlier
   state and any transition remain unknown. A request to preserve
   unknown firmware mappings would also lack an authenticated owner.
   Neither policy proves that an old device address still refers to
   the same memory. No loader policy change follows from this replay.
3. On the successful [kernel diagnostic path](../../kernel/diagnostics/pro121_efi_native.c),
   the [importer](../../kernel/diagnostics/pro121_efi_import.c) checked
   the post-exit system table including its CRC, null boot services and
   console fields, and correlated the receipt before the engine audit.
   The receipt was printed later. The PMM initially releases only usable
   RAM. Both SSD pages were in bootloader-reclaimable memory and their
   reservation was checked after sampling. A reservation controls CPU
   allocation. It does not constrain the SSD's address translation.
4. The [AHCI audit](../../kernel/src/drivers/bcm43602_engines.inc) reads
   PxCMD, PxCI and PxSACT in that order on port zero, then the command
   list and FIS receive bases. For this 64-bit controller each base is
   read high, low, high. The final 32-bit read is PxFBU at BAR5 + 0x10c.
   The code requests a 1 ms delay between passes. Both samples found
   running engines, clear masks and matching bases. The earlier PCI
   pending status precedes both passes. Waiting longer or repeating
   these samples cannot by itself establish a last submission.

#### Test the conditional boundary

The [host-only model](../../tools/pro121_early/loader_boundary.py)
separates the producer handing off work, its arrival at the HBA,
posting the last data write, and command completion. In the queued
case the active tag is set before issue and can outlive acceptance.
See [AHCI 1.3.1 sections 3.3.13 and 3.3.14](https://www.intel.com/content/dam/www/public/us/en/documents/technical-specifications/serial-ata-ahci-spec-rev1-3-1.pdf#page=40).
The model discards histories inconsistent with either observed mask.
It tests the following assumptions independently.

| Assumption under test | Counterexample when omitted |
| --- | --- |
| No new producer after kernel entry, maintained through use | Work can start after both passes, even after the final read. |
| All earlier issues have reached the HBA before the second PxCI read | An old ordinary issue can arrive between the last PxCI and PxSACT reads. It does not set an NCQ tag. |
| The final device read orders earlier DMA writes to memory | The command can complete with its last write still posted. |

The [Linux device I/O guide](https://docs.kernel.org/driver-api/device-io.html)
describes the PCI ordering property behind the last assumption. The
model grants ideal ordering as a control. A volatile load alone cannot
verify the mapping attributes, path, ordering domain and applicable
PCIe attributes or guarantee that a write has already been issued.

All three assumptions together eliminated the modeled counterexamples
in 32 ordinary and 86 queued histories consistent with the samples.
These are counts of interleavings, not probabilities. The model uses
one successful command, stable addressing, no hidden work after
completion, and no reset, recovery or abort. It assumes the worst case
for a posted write with no ordering witness. A clear result is limited
to that command at first use. It does not cover further submissions,
a new generation of the same address, independent FIS writes or MSI.

The separate [SSD source tests](../../tools/pro121_early/ssd_test.h)
exercise continued bounded receive writes, stale completion tickets,
address and generation loss, extra commands and interrupt messages.
Those protections are simulated inputs. The physical receipt supplies
none of the missing enforcement. Preserve both reserved pages and
reject any attempt to use a status method that can stop the port.

Run `make test-pro121-early-owner` for the synthetic tests. To replay
the matching local archive, run the following from the checkout.

```sh
python3 -IB tools/pro121_early/loader_boundary.py ../hardware-macbookpro12-1/efi-origin-b3f802e8b
```

The replay verifies the staged files, saved session and storage
observations separately from the hypothetical histories. It always
reports zero grants. The next missing evidence is continuity of DMA
addressing across the loader and a continuous bound on later issuers.
A second pre-loader client count or a delay after entry cannot supply
either guarantee.

### Translation continuity across Limine

**The two kernel samples cannot identify the loader history.** This
unit's captured DMAR places 00:02.0 under the graphics DRHD at
`0xfed90000`. The segment-zero include-all unit at `0xfed91000` covers
the Samsung SSD at 04:00.0, also used by the BCM43602. The
[shared-unit observer](../../kernel/src/drivers/bcm43602_isolation.inc)
matches the Pro DMAR and device capabilities, compares the two root
register values and status words and requires translation off for the
engine audit. Both reads happen after entry. The persistent log carries
root presence, not a root address or table contents.

The [Q35 test](../../tools/pro121_early/loader_continuity.py) uses the
same hash-verified Limine binary as the native trial with the existing
Air test kernels, an emulated IOMMU and the QEMU EDU endpoint. It
recreates the Pro's status bits for the latched root and interrupt
table. Each experiment checks a reserved target and a separate allowed
control using guest RAM. The disabled case starts with a populated
root. The three experiments have equal root addresses and table
digests. This is a test of the loader policy, not the Pro SSD.

| Initial GSTS | Kernel request | Kernel GSTS | Test write before → after |
| --- | --- | --- | --- |
| `0x41000000` | Default | `0x41000000` | Reached → reached |
| `0xc1000000` | Default | `0x41000000` | Blocked → reached |
| `0xc1000000` | Keep IOMMU | `0xc1000000` | Blocked → blocked |

The trace recorded one root installation in each case. Only the
second case showed a subsequent disable command. The control target
remained accessible. Thus even comparing a stable table digest across
the loader would miss the difference between installed and active
mappings. These cases keep interrupt remapping and queued invalidation
off. Neither their physical history nor that of the graphics unit is
inferred. This experiment leaves all real controller settings alone.

[Intel VT-d §11.4](https://cdrdv2-public.intel.com/774206/vt-directed-io-spec%20.pdf#page=231)
describes transaction boundaries for a translation change. Even if
applicable hardware drains DMA already queued in the root complex,
a subsequent device request can use the new address interpretation.
There is no evidence that every outstanding command, descriptor and
receive buffer would resolve to the same destination across a change.
Keeping an unidentified root also leaves its page lifetime and
mappings unverified. Do not opt this machine into Keep IOMMU on that
basis.

#### SSD submissions after successful EFI exit

* **Diagnostic kernel.** Re-linking the exact wake image with a map and
  section discard report reproduced the stripped trial ELF byte for
  byte. All 60 text sections from `drivers/ahci.c.o` were discarded,
  including initialization, both command-issue functions, read and
  write. Only debug sections from that object remained in the unstripped
  link map. The independent observer samples registers without using
  that driver. The saved workspace was on usb0p1. The normal Home image
  and other kernel configurations are outside this finding.
* **Boot firmware.** The matching captured Apple AHCI PE32+ image has
  subsystem 11, an EFI boot service driver. Live association checked
  the firmware file ID, binding version and three method offsets.
  It did not hash the running image. Under the [UEFI driver
  lifecycle](https://uefi.org/specs/UEFI/2.10/02_Overview.html)
  and [exit events](https://uefi.org/specs/UEFI/2.10/07_Services_Boot_Services.html),
  ordinary boot service calls and the conditional timer are no longer
  scheduling paths after successful exit. This says nothing about a
  command issued earlier, including work from an exit callback. It
  does not imply that Driver Binding Stop ran.
* **Other software.** A direct branch and call review from
  `pro121_efi_native_start` reached the ACPI table parser and USB
  workspace path. It found no direct path to AML evaluation or a
  runtime storage method. Indirect dispatch, other CPUs, management
  firmware and SMM are not excluded by that review. The same-boot
  binding observed CPU 0 with SMI count 12 across the graphics checks.
  It is a sampled interval on one CPU, ending before the USB save.
* **Device traffic.** Running FIS reception, interrupt messages and
  pending transfers need separate bounds even without another command.
  A previously issued request may outlive the submitting driver.
  Nothing in this run authorizes command-list inspection or a port stop.

#### Next useful observation

Compare the shared unit **before** the loader policy branch and at the
existing early kernel check. First establish safe access under the
firmware memory map, a matching DMAR and a read-only register allowlist.
Keep raw pointer values private and report equality and change flags.
Pin the handoff to the same release and exit record. Compare translation,
interrupt remapping, queued invalidation, root and interrupt-table
identity separately. Missing observations, an active unknown mapping
or any change should terminate the experiment without attempting repair.
Identical endpoints still cannot rule out an intervening change. A
change would require investigation of the handoff itself. No sampling
result alone satisfies the live writer or completion requirement.

Run the disposable tests from the repository root with a new output
directory. QEMU uses emulation and disposable files only.

```sh
make build/tests/air-loader-iommu/preloader.efi build/tests/air-loader-iommu/keep.elf \
    build/tests/air-loader-iommu/default.elf build/intel-air-peer-preflight/AIRPEER.EFI \
    build/limine-binary/BOOTX64.EFI
python3 -IB tools/pro121_early/loader_continuity.py build/pro121-continuity-results
```

The [private archive check](../../tools/pro121_early/post_exit_paths.py)
takes the completed trial directory, captured DMAR, captured AHCI driver
and matching link evidence directory. The last directory contains
`trial.elf` stripped of debug information, `wake.map` from the same
link with `-Map`, and the `--print-gc-sections` output in `sections`.
These records remain local to the machine.

### Pre-Limine VT-d observation qualification (2026-12-26)

Scope on device/macbookpro12-1/home-acceptance at 87cd2e835, against
main df3c86d9c. Qualify a Pro-only EFI reader of the shared remapper
using the exact DMAR topology, EFI memory map and root bridge protocol.
Test refusal and the EFI-to-kernel comparison in host fixtures and
disposable Q35 guests. Recheck the archived native receipt separately.
No change to installed boot files, loader policy, DMA configuration,
graphics, storage, USB, Wi-Fi or production scheduling. No authority
to start a loader, change mappings or grant ownership from these samples.

The first OVMF experiment stopped with BridgeRead. PCI root bridge
windows need not cover the remapper. The separate terminal diagnostic
uses the segment-zero root bridge for PCI identity only, and a unique
[PI CPU I/O 2 protocol](https://uefi.org/specs/PI/1.8/V5_CPU_I_O_Protocol.html)
for CPU-addressed reads. No direct MMIO fallback. The selected Pro
image completes the usual observer checks and loads its sibling image
without starting it. It checks the same firmware DMAR fingerprint,
the host and graphics PCI identities, and EFI memory coverage. Only a
single readable non-runtime UC-capable MMIO or reserved descriptor,
or the exact gap bounded by the two previously observed ranges, qualifies.
The firmware map may differ from the archived Limine map. A refusal
there is useful evidence. No address obtained from a register is read.

Two adjacent passes each make 15 aligned dword reads under
[Intel VT-d §11.2](https://cdrdv2-public.intel.com/831418/vt-directed-io-spec.pdf).
Each brackets VER, CAP, ECAP, RTADDR and IRTA with GSTS. A split field
is read high, low, high. The Pro checks the established identity and
IR capability before reading the two pointer registers. Any read
failure, all ones, torn pair, sample disagreement, changed binding or
SMI count change invalidates the result. The counter covers the boot
CPU only. Every outcome returns to the GRUB photo stop or halts.
There is no ExitBootServices, kernel start or USB log in this profile.
The historical match label covers GSTS and root presence only.

Host injection rejected each of 30 failures, all-ones returns and
single-read changes, plus invalid memory maps. Three disposable Q35
boots verified the EFI CPU I/O reads against QTest, including both
table values, and the 30-read trace. The active default case changed
from c1000000 to 41000000. The inactive control stayed at 41000000
and the active Keep IOMMU control stayed at c1000000. The fixture
uses its own emulated DRHD address, host identity and tables. These
controls exercise the transport and loader policy only. Both default
outcomes agree with the two archived kernel samples in f6651b9b0e8fac62.
That receipt contains no pre-loader observation, root address or IRTA.
The separate terminal profile still needs physical evidence. Even a
matching photo would be a comparison across boots, with no permission
to change translation or release the SSD or graphics reservations.

~~~sh
make pro121-prelimine-fixture build/pro121-agents/prelimine.efi
build/tooling/zig/zig test -O ReleaseSafe boot/pro121-handoff/prelimine.zig
python3 -IB tools/pro121_early/loader_continuity.py --probe build/pro121-efi-reads
python3 -IB tools/pro121_early/prelimine.py "$ARCHIVED_TRIAL" "$PRO_DMAR" build/pro121-efi-reads
~~~

### Same-boot Q35 comparison with interrupt remapping (2026-12-26)

The later attended **legacy** CPU I/O observer in release
`790c63d70af66efd` returned two stable pre-Limine samples of
`0xc3000000`. The [same-boot fixture](../../tools/pro121_early/same_boot/run.py)
reproduces the enabled bits, observed root and IRTA **presence** and
disabled queued invalidation. OVMF supplies CPU I/O 2. Q35 supplies
the remapper at its own address, a synthetic translation tree and an
empty interrupt table. The emulator tests the enable bit only for
interrupt remapping. No delivery through a populated IRTE is claimed.

1. QTest latches the test tables, sets the requested state, tests
   a DMA target and an allowed control, and supplies a fresh boot token.
   Just before StartImage the EFI reader measures the actual guest
   registers twice. It writes an 88-byte observation into the reserved
   tail of the fixture's NVS page. The Air receipt's synthetic previous
   status is excluded from this comparison.
2. The [fixture kernel](../../tools/pro121_early/same_boot/kernel.c)
   validates the NVS reservation and checks token, layout, checksum,
   unit and table pointers. It maps only the emulated register page
   read-only and uncached in an unused guest address range. It repeats
   the same two bracketed 15-word passes, drops that mapping, checks
   the receipt again and reports both statuses. Normal cases run
   without waiting for the host at kernel entry. Refusal tests pause
   for a bounded injection window. The token and checksum detect
   accidental mixing and corruption. They confer no ownership.
3. QTest independently checks both endpoints, table contents and DMA.
   [Trace replay](../../tools/pro121_early/same_boot/replay.py) checks
   every logged VT-d access, width and command against the expected
   sequence. It pairs the guest results with their boot tokens.

| Q35 case | EFI GSTS | Status during disable | Kernel GSTS | Reserved target write |
| --- | --- | --- | --- | --- |
| Pro bits, default | `c3000000` | `43000000` | `41000000` | Blocked → reached |
| Pro bits, Keep IOMMU | `c3000000` | No command | `c3000000` | Blocked → blocked |
| Translation only, default | `c1000000` | Single command | `41000000` | Blocked → reached |
| Inactive, default | `41000000` | No command | `41000000` | Reached → reached |

In the first case Limine wrote GCMD `0x02000000` and then zero.
The second command's incoming GSTS confirms that translation was
already off while interrupt remapping remained on. The allowed
control remained accessible. Table pointers and endpoint digests
matched throughout the four comparisons. Missing, damaged and
stale records (including a stale token with a recomputed checksum)
were refused before any kernel VT-d reads.

This explains how both physical statuses can arise in a single
emulated boot. The two physical measurements still come from
different boots. The Pro's table contents, SSD domain and in-flight
DMA remain unknown. Keeping an inherited translation policy would
also affect the other requesters on the shared unit. Keep IOMMU
remains a disposable guest control only. No native change follows.

Run sequentially from the repository root with a fresh output path.

~~~sh
sb=tools/pro121_early/same_boot
make -f Makefile -f "$sb/fixture.mk" test-pro121-same-boot
python3 -IB "$sb/run.py" build/pro121-same-boot-results
python3 -IB "$sb/replay.py" build/pro121-same-boot-results
~~~

### Pro adapter for paired observations (2026-12-26)

The separate `vtd.efi` observer uses the guarded Apple legacy reader.
It still requires the four RAM checks, repeated provider census, PCI
and DMAR identity, EFI map checks, two 15-word samples, private page
release and boot CPU SMI checks. It requires the previously observed
`0xc3000000` with both table bases present before starting the sibling
loader. The photo-only observer remains a separate terminal profile.

The [128-byte receipt](../../boot/pro121-handoff/vtd_pair.zig) occupies
bytes 264–391 of the first reserved observation page. Both existing
pages remain covered by the graphics alias checks. The EFI exit callback
copies the prepared receipt before publishing the original marker. It
performs no VT-d reads. The companion boot page still records the exit
callback timestamp. The receipt contains its own pre-loader timestamp,
the release, nonce, page, source, remapper address, status and a digest
of release, nonce, RTADDR and IRTA. The marker, checksum, duplicate
reads and final reimport check consistency. They cannot exclude another
writer or identify changes to the contents of either pointed-to table.

The diagnostic kernel requires `srvros.pro121-vtd=compare` immediately
after `srvros.pro121-efi=observe`. It has no Keep IOMMU request. Only a
valid, native EFI record admits the platform survey. In this build the
existing early BCM43602 inventory maps the shared unit once using the
verified UC PAT slot. The original two 12-word observations and 20 ms
interval remain intact. The adapter adds two 15-word passes through
that same read-only, supervisor, non-executable window. It checks the
live unit identity, GSTS, root and full pointer digest, validates the
mapping and requires successful unmap. All other inventory, display,
SMI, storage and USB checks still apply. The paired test does not
submit any I/O to the SSD, write remapper registers, activate the GPU
or enable Wi-Fi DMA.

Only a verified kernel status of `0x41000000`, equal pointer values,
successful reimport and the existing complete provider and USB return
checks qualify for automatic return. An unexpected result stops. The
failure path uses the inherited console only when it can validate the
panel mapping. An early refusal can leave the preceding screen visible.
Photograph a stopped screen before restarting manually. The EFI exit
stamp precedes completion of ExitBootServices and the kernel sample
follows early inventory. Even a successful native pair cannot identify
the writer, exclude an intervening change or prove SSD DMA completion.

Run from the repository root, one target at a time.

~~~sh
pair=tools/pro121_early/same_boot/pro.mk
make -f Makefile -f "$pair" test-pro121-pair
make -f Makefile -f "$pair" vm-pro121-pair
make test-pro121-efi-import
~~~

The VM selects a separate firmware image and kernel with synthetic
inputs, the Pro EFI configuration tables, real Limine and a disposable
USB volume. Raw guest addresses never enter the paired report. Verify
a future native session with `python3 tools/pro121_efi_report.py --vtd
SESSION_DIRECTORY RELEASE` alongside the existing provider and return
checks. A VM pass confers no physical authority.

### Paired native observation (2026-12-26)

Release `54ffefa42a092837` supplied both physical endpoints in a single
boot with the default loader. This resolves the earlier cross-boot
ambiguity for the shared remapper at `0xfed91000`.

| Observation | GSTS | DMA translation | Interrupt remapping | Queued invalidation |
| --- | --- | --- | --- | --- |
| Legacy CPU I/O before starting Limine | `0xc3000000` | On | On | Off |
| Early kernel inventory and paired reads | `0x41000000` | Off | Off | Off |

The digest covering both full RTADDR and IRTA values, release and boot
nonce matched. The diagnostic did not walk the tables. The pointer
comparison only covers the endpoints. Translation protection did not
persist through handoff. The observed status change agrees with the
default Q35 trace of the same loader. Only the VM traced the commands.
The native exit callback published the earlier sample and timestamp,
so the physical sequence, writer and timing relative to EFI exit remain
unobserved. Neither idle AHCI samples nor matching pointers establish
an SSD completion boundary. Keep the current loader policy while
investigating how to validate the inherited mappings and table memory
lifetime without disturbing the shared unit.

### SSD context and table lifetime in host memory (2026-12-26)

**The two buffer pins do not retain the remapping tables.** The
[paired native entry](../../kernel/diagnostics/pro121_efi_native.c)
calls `pmm_init` before it imports the observation. The
[physical memory manager](../../kernel/src/memory/pmm.c) writes its
bitmap and frame tags into the first suitable usable range and marks
the metadata reserved. A table that was accidentally included in this
range can already have been overwritten by the time a tag is checked.

The [host PMM test](../../tools/pro121_early/ssd_context_pmm.c) runs
the kernel allocator against ordinary arrays in a separate process
per case. Each of three constructed layouts exercised four maps.

| Synthetic type of table memory | Initial allocator behavior |
| --- | --- |
| ACPI NVS | Preserved |
| Bootloader reclaimable | Preserved at initialization. Future reclaim still requires protection. |
| Usable, first fitting range | Metadata overwrote the root and interrupt table |
| NVS except the final interrupt page at the start of usable memory | Root survived, interrupt table overwritten |

All twelve simulations still reported reserved tags and held SSD
buffer pins. The fixtures deliberately align the first usable range
with the tested pages. No physical overlap has been observed.

#### Which pages need protection?

The [host decoder](../../tools/pro121_early/ssd_context.py) takes
unpublished bytes from the [existing Intel peer builder](../../kernel/diagnostics/intel_peer_dma_tables.c).
The paired return provides the two SSD addresses and the PCI inventory
only. The root, domains, context pages, interrupt table, allocations,
other mappings and all lifetime witnesses are synthetic.

The supported subset follows the [Intel VT-d legacy context format](https://cdrdv2-public.intel.com/831418/vt-directed-io-spec.pdf#page=187)
and [second-stage permissions](https://cdrdv2-public.intel.com/831418/vt-directed-io-spec.pdf#page=45).
The model accepts four levels, 39-bit addresses, 4 KiB, 2 MiB and
1 GiB leaves, and ordinary TT=00 contexts. It rejects unfamiliar
encodings, including pass-through, without inferring a blocked device.
The 256-page arena and walk budget are fixture bounds. Every table
reference must resolve to supplied reserved RAM. The interrupt table
size determines how many pages to retain. Its entries remain opaque.

The decoder intersects permissions across all levels, requires the
1,024-byte command list and 256-byte receive area to resolve to the
same physical pages as the untranslated addresses, and checks aliases
by physical destination. Require read and write for the list to cover
possible [command header byte count updates](https://www.intel.com/content/dam/www/public/us/en/documents/technical-specifications/serial-ata-ahci-spec-rev095.pdf#page=37)
and write for the receive area. Permission checks operate at page
granularity. They cannot confine the controller to those exact bytes.

| Constructed policy | Pages including one interrupt page | Inventory candidates with contexts | Other candidates able to access SSD pages |
| --- | ---: | ---: | ---: |
| SSD only | 7 | 1 | 0 |
| SSD and independent xHCI test page | 12 | 2 | 0 |
| Broad identity | 10 | 25 | 24 |

Candidate counts use the 26 recorded kernel functions excluding the
separately routed GPU. They describe potential requester IDs, not active
DMA. The narrow cases omit other requesters. The broad case keeps the
SSD addresses usable but exposes both pages to peers. None qualifies
the shared unit. Firmware could use a different policy entirely.

The [fault suite](../../tools/pro121_early/test_ssd_context.py) drops,
unreserves, truncates and replaces each of twelve frames at five
handoff stages. It also checks aliasing, drift, permission loss,
unavailable cache evidence, stale buffer pins and interrupted holds.
Generation counters, continuous exclusion and current remapper caches
are external assumptions. Snapshots cannot establish them. No case
grants ownership or permits release of a page.

Run the synthetic tests with `make test-pro121-early-owner`. For
optional replay of release `54ffefa42a092837` use the sealed return
directory from the local machine.

~~~sh
SANITIZE=1 bash tools/pro121_early/ssd_context.sh "$PAIRED_ARCHIVE"
~~~

Next model an EFI reservation list checked against both memory maps
before the loader or kernel can allocate from it. Include partial
coverage, loader allocations, map changes and conflicting owners.
The current receipt has no table extents. Retaining translation on
hardware would also require verifying effective mappings for all
requesters, delivery of interrupts, in-flight work, later submissions
and exclusion of competing writers. No native Keep IOMMU request.

### Protecting table pages before allocation (2026-12-26, simulation only)

A reservation made by the simulated EFI owner **before loading Limine**
survived the pinned loader and the kernel allocator. Merely discovering
a table address in the kernel would be too late. Release
`54ffefa42a092837` never established ownership of those physical pages.

#### Host model

The [reservation checks](../../tools/pro121_early/reserve/hold.py)
require a cooperating producer to identify all table pages and their
reservation generations independently of the table contents. The model
checks the proposed read set against the memory map before walking the
synthetic tree. A pointer cannot authorize another page. The set must
equal the reachable root, context, translation and interrupt pages,
including tables used only by a peer. Shared pages are counted once.

| Boundary | Required evidence in the model |
| --- | --- |
| Before loading Limine and before starting it | Complete EFI NVS coverage under the same owner |
| EFI exit | Matching map key. One stale-key retry with a fresh check is allowed by the fixture. |
| Loader after exit | Allocation frozen until the loader carries every exclusion into its own map |
| Kernel before PMM initialization and at simulated reclaim | Complete NVS coverage in the delivered map, matching content, role, generation, boot and hold |

An unrelated allocation or descriptor split can change the map without
changing the reservation. Every protected page must remain wholly
covered. The model rejects a temporary loss even if a later map
restores coverage. Its allocator admits ordinary holes between spans.
After a failure the simulated hold remains in place and further use is
refused. These are modeled obligations. The actual Limine binary was
not modified to implement this protocol.

[Tests](../../tools/pro121_early/reserve/test_hold.py) inject eight
coverage or owner failures on each of twelve pages at all six boundaries
(576 cases). Additional controls cover duplicate claims, unaligned or
overlapping descriptors, stale keys, disjoint allocations and changes
in generation or boot. Reservation checks are separate from DMA policy.
The broad identity layout can retain its tables and still expose both
SSD buffers to peers.

#### Disposable Q35 test

The [EFI fixture](../../tools/pro121_early/reserve/preloader.zig)
creates the eleven translation pages of the SSD plus peer example
and a separate interrupt page above 4 GiB. It owns these synthetic
pages from creation. It checks the EFI memory types and bytes before
loading the same Limine binary as the Pro trial. After loading, it
attempts three competing exact-address allocations and verifies
the pages again before starting the loader.

The [test kernel](../../tools/pro121_early/reserve/guest.c) has its own
fixed copy of the expected layout and bytes. It checks the delivered
map before reading the backing and compares all 49,152 bytes before
calling the actual SrvrOS PMM. This fixed test list substitutes for
a future authenticated owner handoff. No active remapper is attached.

| Case | KVM and TCG result |
| --- | --- |
| All twelve pages NVS | All three EFI conflicts refused. The PMM used the 244 pages in the hole, skipped the interrupt page and returned another page beyond it. All table bytes and reserved tags survived. |
| Interrupt page deliberately allocated as EFI loader data | Kernel refused the map before PMM initialization. |
| Peer leaf deliberately changed after the final EFI check | Kernel refused the bytes before PMM initialization. |

The two negative controls deliberately reach the kernel to exercise
its independent checks. This fixture verifies endpoints. It cannot
observe transient writes within the loader, bind a physical firmware
owner or prove table cache coherence. It never allocates over a live
table. A real owner must already exclude reuse. An EFI descriptor by
itself cannot establish this.

Run the [guest harness](../../tools/pro121_early/reserve/run.py)
sequentially from the repository root, using fresh output directories.
The host checks run with `make test-pro121-early-owner`.

~~~sh
rs=tools/pro121_early/reserve
make -f Makefile -f "$rs/fixture.mk" pro121-reserve-guest
python3 -IB "$rs/run.py" build/pro121-reserve-tcg
python3 -IB "$rs/run.py" build/pro121-reserve-kvm --accel kvm
~~~

The next question is whether the Pro's EFI map already excludes the
root and the entire interrupt table from allocation. First simulate
a check using only the existing read-only register values and map
descriptors, without following the pointers. Even favorable types for
those two extents would leave the subordinate pages and their owner
unknown. The existing loader policy and device fences remain in place.

### EFI descriptor classification without table access (2026-12-26)

The [simulation](../../tools/pro121_early/vtd_map.zig) takes two
synthetic register samples and two independent EFI map views. It
accepts only the Pro's observed pre-loader VER, CAP, ECAP and GSTS.
No real table address or size was recovered from the paired digest.
The classifier has no table reader and never converts a target number
to a pointer.

**What gets compared**

- Check one 4 KiB legacy root page. Decode the low four IRTA bits as
  S and count 16 bytes per entry for 2^(S+1) entries. This covers 32
  bytes through 1 MiB. Compare every containing page, including the
  rest of a partially used page. Record EIME separately from the base
  and size, following [Intel's IRTA definition](https://kib.kiev.ua/x86docs/Intel/VT-d/D51397-005.pdf#page=147).
  This does not extend the SSD context model's supported modes.
- Reject zero bases, unsupported low bits, extents outside the Pro's
  39-bit range and overlaps between the two tables.
- Use the returned [EFI descriptor stride](https://uefi.org/specs/UEFI/2.10/07_Services_Boot_Services.html#efi-boot-services-getmemorymap).
  Bound version 1 maps to 4,096 records with 40 to 256 bytes per
  record in multiples of eight. Validate aligned starts, nonempty
  lengths, arithmetic and nonoverlap across the complete map.
- Sort copies in caller-supplied scratch storage. Compare the register
  fields and the complete physical bounds, type and attributes of
  every intersecting descriptor. Ignore padding, virtual addresses,
  map order and unrelated valid changes. A split or merge affecting
  either target changes the observation even when all pages retain
  the same type.

**How to interpret the result**

The report omits addresses. Each extent has a page count, covered
pages, intersecting descriptor count, common type if uniform, and
attribute bits present on any and all covered pages. Check coverage
before interpreting type. A hole with NVS on either side can still
report NVS for the covered pages. Mixed types have no common type.
Attribute differences do not establish the effective cache policy.
Neither coverage nor a favorable type confers permission to access,
retain or free a page.

Run the [host tests](../../tools/pro121_early/vtd_map_test.zig) and
[disposable guest](../../tools/pro121_early/vtd_map_sim.zig) from
the repository root, one accelerator at a time.

~~~sh
ACCEL=kvm bash tools/pro121_early/legacy_sim.sh descriptors
ACCEL=tcg bash tools/pro121_early/legacy_sim.sh descriptors
~~~

The host exercises all 16 sizes with both EIME values. For each
position in a 256-page interrupt table it independently substitutes
a hole, a conventional page and a page with runtime and read-protect
flags. The report retains the set of standard types in a mixed span
and flags any other type. Other cases include unaligned and wrapping
ranges, overlapping descriptors, address width, overlapping tables,
changed register values and a moved split with identical coverage.

**Limit of the two-address check.** Replaying only the previous
reservation fixture's layout distinguishes NVS from loader data on
the interrupt page. In a separate stable pair, ten subordinate pages
can be conventional while the root and interrupt page remain NVS.
The two reports are identical. A real reservation still needs an
independent source for the complete page set and its lifetime.

The guest uses two actual OVMF maps. It chooses test numbers from
an NVS descriptor and a 256-page span of conventional memory using
the typed EFI iterator. The classifier independently decodes the
wire records. A second fixture above guest RAM contains a one-page
hole and then changes a boundary. The guest has no VT-d device,
performs no target allocation and never starts Limine. These cases
exercise descriptor interpretation only. The Mac's actual types
remain unknown.

### Bracketing the legacy observer with EFI maps (2026-12-26)

The separate [terminal observer](../../boot/pro121-handoff/agent_descriptors.zig)
uses the existing post-load, pre-StartImage hook. It loads the child,
runs the existing platform surveys and enters the guarded legacy
reader. It never starts Limine or publishes a kernel handoff. The
original attended and paired observers still use their own profiles.

The [map adapter](../../boot/pro121-handoff/legacy_descriptors.zig)
supplies fixed image storage for the three platform admissions. Each
checks the host, panel, DMAR topology and mapping of the remapper.
The first map qualifies the four RAM controls. The second replaces
it just before the fixed register reads. The third follows the two
15-word samples. Check byte count, version, stride and capacity before
typed iteration. Reject any failed call without resizing or retrying.

The sampler already requires both register blocks to match. Its one
common value supplies the two classifier inputs. There are no extra
CPU I/O calls. Release the control pages before generating any report.
The classifier only reads descriptor copies. Discard the maps and
scratch space on return, including on failure. Unload the child
before delivering the result. The existing hold path handles a failed
release or unload.

#### Reading a terminal result

The release, interrupt table size in bytes and extended interrupt
mode flag appear above two rows. R denotes the root, I the interrupt
table. All counts are decimal and masks are hexadecimal.

| Field | Meaning |
| --- | --- |
| covered/required | Count of whole EFI pages represented in the map |
| n | Intersecting descriptors |
| T | Bit set for each EFI type 0 through 15 present, plus sign if other types occur |
| A | Attributes common to every covered page |
| D | Attribute bits that differ between covered pages |

For example, T=0400 denotes NVS and T=0480 indicates both NVS and
conventional memory. Check the page counts first. A stable gap or
mixed span is a reportable observation. An ambiguous or changing map
produces a refusal. Both outcomes stop for inspection. No raw address
or table contents are included. The maps cannot show a transient
change between calls or establish protection after EFI exit.

#### Disposable VM recipe

With the pinned loader in `build/limine-binary`, run the
[observer harness](../../tools/pro121_early/descriptor_vm.py) from
the repository root. The default accelerator is TCG.

~~~sh
python3 -IB tools/pro121_early/descriptor_vm.py --accel kvm tcg
~~~

The harness checks the loader digest from `54ffefa42a092837` and
builds the hardware profile for compilation coverage only. It places
only synthetic Pro observers on temporary boot media. GRUB invokes
the entry probe and survey through the normal separate-image relay.
The two graphics walks use the existing GPU model. A synthetic SATA
disk exercises the media-client survey.

The VM first feeds real OVMF maps to the adapter. It selects numeric
test locations using an independent typed iterator, checks one NVS
page and 256 conventional pages, then clears the adapter. A separate
modeled Pro transaction supplies the legacy CPU I/O callbacks and
three admission maps. The fixture checks the precise read sequence,
control page guards, map order and release. It refuses an extra read
or a map call at the wrong point.

The normal case reports a one-page root and a 256-page interrupt
table split across two NVS descriptors. The negative case changes
only the read-protect flag on the second descriptor in the last map.
The expected response is `DescriptorDrift`. Each VM must reach the
photo stop with exactly one expected message and remain there for
12 seconds until the harness terminates it. No firmware callbacks
are replaced on the guest system table. The synthetic reader uses
its own service object.

#### Terminal image storage

The EFI partition on this unit had 32.4 MiB free with a 32 MiB
reserve. The first descriptor image included over 2 MiB of unused
space as file data. The terminal observer now places its two
full-size maps, scratch and bookkeeping in a dedicated uninitialized
PE section. The virtual size follows the Zig type. The section
requires no file bytes or extra EFI allocator calls while sampling.

The harness checks the section layout in both the hardware and
synthetic images before embedding each observer. It requires
2,236,520 bytes of nonoverlapping virtual space with read and write
permissions, no execute permission and no raw data. The synthetic
observer fills, checks, clears and rechecks every byte of that
storage before calling the guest map service. This extra test runs
only in the VM. The native diagnostic retains all three platform
admissions and its original register read budget.

### Replaying EFI reserved memory and losing individual child tables (2026-12-26)

The photograph for `68b5ec7cc315e53b` establishes the EFI descriptor
type of two pages. The [map tests](../../tools/pro121_early/vtd_map_test.zig)
recreate the report with synthetic addresses. Both rows have one
segment, full coverage, type mask 1 (EFI type 0) and attributes 0xf.
The interrupt table spans 4096 bytes with EIME clear. Changing either
intersecting row between samples raises a drift error. Changing any
one of ten separate child descriptors to loader data produces the
same report even when the change occurs between the two samples.

#### Pinned Limine and the SrvrOS allocator

Use the six cases in the [reservation harness](../../tools/pro121_early/reserve/run.py)
with the build and run commands under **Disposable Q35 test** above.
KVM and TCG used the same binaries and produced identical debug
reports. The guest checks loaded base revision 6. There is no active
remapper, Keep IOMMU request or host disk attached to the guest.

| Additional fixture | Delivered memory map and result |
| --- | --- |
| All twelve pages EFI reserved, attributes 0xf | Limine delivered twelve reserved pages. All remained reserved and byte-identical at all three memory checks. |
| Only the SSD context page allocated as loader data | Both endpoints reserved, context bootloader-reclaimable. The fixture stopped before PMM startup. |
| Only the peer's lowest-level table allocated as loader data | Both endpoints reserved, peer table bootloader-reclaimable. The fixture stopped before PMM startup. |

The EFI producer owns its synthetic allocations before loading Limine.
It checks page types and contents before loading and before starting
the loader. The positive case uses a nonzero pattern across the entire
opaque interrupt page. A separate NVS mailbox pauses the guest before
PMM initialization, just after initialization and after allocation and
reuse. QTest compares all 49,152 bytes at each stop without assuming
that reserved memory is directly mapped. Only the mailbox receives
acknowledgements. The guest verifies that 244 single pages fill the gap
and the next allocation skips the interrupt table. After freeing those
allocations, a 245-page run must skip the gap and a 244-page run must
fit exactly. The fixture also checks the final map and all frame tags.

#### What the child tests establish

The synthetic two-requester tree contains two context pages and two
four-level translation paths. The [host tests](../../tools/pro121_early/reserve/test_hold.py)
relocate all ten child pages to disjoint positions and rewrite the
synthetic parent links. A separate list of owned frames must still
match the reachable set. At each of six handoff stages, the checks
reject four wrong memory classifications and a missing hold with
missing backing for each child. The original NVS profile stays strict.

The [PMM replay](../../tools/pro121_early/ssd_context_pmm.c) uses
fresh processes for ten pairs of maps. Each pair changes only one
child. The current PMM exposes only usable frames, so a reclaimable
child remained reserved on startup. With that child marked usable
in a separate hypothetical post-reclaim map, the first allocation
at or above the synthetic root returned the child. A test write
changed only that page. The two endpoint tags and bytes stayed intact
in every pair. No production reclaim path was added.

The Mac's actual child count, locations, contents and ownership
remain unknown. Its archived DMAR assigns its sole reserved-memory
region to graphics. The earlier paired boot establishes pointer
continuity with a change of remapping state. Neither record lists
the shared unit's child frames. Before considering any table reads,
look for an independent firmware allocation record that identifies
the complete set, owner and lifetime. Treat unknown or partial
coverage as a refusal. The simulation cannot exclude transient
changes inside Limine or establish native DMA completion.

### Apple firmware allocation and exit paths (2026-12-26)

**Evidence boundary.** The offline review recovered an allocation
recipe for the shared VT-d unit. The archived material contains no
complete, generation-bound list of the allocations from a running
boot. The images below are from the local Apple 186.0.0.0.0 captures.
File IDs and RVAs identify the reviewed paths. No firmware code was
executed by this review.

#### PCI driver and page types

The PCI bus driver candidate is firmware file
`7f480a20-7a19-4764-a5ca-4e9b8aecaf1e`, SHA-256
`6c8f97d4586a4309f5f7a3dab14139d8aa0c23f3f32ad4610216a0ea6d71f3c5`.
Its DMAR parser at `0x1e8c` selects the include-all unit at `0x1f64`.
The archived DMAR puts that unit at `0xfed91000`. Initialization calls
the root builder, DMAR parser and interrupt table builder in sequence.
The two allocation helpers use AllocateMaxAddress below 4 GiB and
zero successful allocations. The distinction is the memory type.

| Backing | Allocation call sites | EFI type |
| --- | --- | --- |
| Root | `0x15b3`, one page via `0x17cf` | Reserved (0) |
| Context array | `0x15d7`, one contiguous 256-page allocation via `0x1774` | Boot services data (4) |
| Translation paths | `0x197e` and `0x1b1b/0x1b7e/0x1bee`, one page at a time as needed via `0x1774` | Boot services data (4) |
| Interrupt table | `0x1d4c`, one page via `0x17cf` | Reserved (0) |

The root builder assigns one context page per bus with presence
initially clear. The translated path can share a top page across the
eight functions of a slot. Lower levels depend on the ranges mapped.
Counting just present root entries can miss allocated context storage.
The code uses separate root and interrupt pointers at image offsets
`0x10c30` and `0x10c38`. The setup path writes the root and the
interrupt base with size field 7, matching the two reserved pages
and 4096-byte interrupt extent in the later photograph. This match
does not establish that this image owned either observed pointer.

[UEFI memory type usage after ExitBootServices, table 7.6](https://uefi.org/specs/UEFI/2.10/07_Services_Boot_Services.html#memory-allocation-services)
permits reuse of boot services data. The child allocations therefore
lack a firmware reservation extending their lifetime across exit.
An intact root and interrupt table can outlive their children.

#### Exit behavior and the storage client

The PCI driver requests an [exit event](https://uefi.org/specs/UEFI/2.10/07_Services_Boot_Services.html#efi-boot-services-createevent)
at `0xd5a4` with type `0x201` and callback `0xd649`. The active branch
looks up `c5c5da95-7d5c-45e6-b2f1-3fd52bb10077`. A matching provider
in `2eced69b-2793-4388-ba3c-823040ebccd2` installs a version 3 interface.
It initializes a flags word to zero and exposes a setter and getter.
The final value on the Pro is unknown.

* If lookup fails, the revision is too old or bit zero is clear,
  the path through `0x1007` and `0x14fa` requests translation and
  interrupt remapping off. No replacement root or interrupt pointer
  is needed. This is consistent with the paired boot's transition
  from GSTS `0xc3000000` to `0x41000000`.
* With bit zero set, the path through `0x10f7` and `0x1695` clears
  all 256 root present bits and conditionally requests interrupt
  remapping off. This can change effective access without changing
  either pointer.

The paired archive identifies the AHCI candidate for 04:00.0 as
`95af7e4d-c45d-47ff-aeb2-d9bc13466b3f`. Its conditional call at
`0x1f34` uses the first method of protocol
`f91645a8-2796-11e6-a7dc-b8e8562cbafa`. The PCI driver's matching
interface at `0x10860` routes that method via `0xd448` to `0x170c`
when active. The slot loop sets presence and translation type 2
for eight functions, the legacy [pass-through encoding](https://github.com/torvalds/linux/blob/master/drivers/iommu/intel/iommu.h).
The synthetic restricted SSD mapping cannot be assumed for this path.
The archive alone leaves the live provider identity, actual AHCI
request, exit branch, effective access and DMA completion unknown.
Limine can also change remapping state. The paired GSTS samples
alone cannot attribute the transition to a writer.

#### Mixed allocation replay

The [EFI producer](../../tools/pro121_early/reserve/firmware.zig)
uses tagged guest RAM, no active IOMMU and no firmware images from
the Mac. It requests memory below 4 GiB in the observed classes.
The synthetic example uses 256 context pages, 39 translation pages
for a four-level 4 KiB mapping of the aligned 72 MiB graphics RMRR
(36 leaf tables and three upper levels), and four more for an
independent example mapping. The 43 translation pages are an
illustration. The actual count and all native addresses are unknown.

~~~sh
rs=tools/pro121_early/reserve
make -f Makefile -f "$rs/fixture.mk" pro121-firmware-guest
python3 -IB "$rs/run.py" build/pro121-fw-kvm --firmware --accel kvm
python3 -IB "$rs/run.py" build/pro121-fw-tcg --firmware --accel tcg
~~~

Both Q35 runs used base revision 6 and the pinned default loader.
The [guest](../../tools/pro121_early/reserve/firmware.c) required two
reserved and 299 bootloader-reclaimable pages. The real PMM skipped
them on 301 allocation attempts using each original address as the
lower bound. QTest independently verified all bytes before and after
PMM initialization and after the allocations. The current PMM leaves
reclaimable pages alone. This checks the tested startup interval.
It cannot establish continuous protection, future reclamation safety
or the behavior of Apple's callback on hardware.

#### Pre-Limine PCI policy observation

Run `tools/pro121_early/policy_build.sh` from the repository root for
host checks and separate EFI images. Only `native.efi` includes the
Pro observation. The `clean` and `drift` controls exercise an OVMF
provider and synthetic selector in disposable guests only.

The [observer](../../boot/pro121-handoff/pci_policy.zig) takes the SSD
controller handle from the existing verified storage survey. For each
provider it requires a single stable interface, one containing image,
the expected firmware file, memory type, code digest, table revision
and method offsets. The SSD's PCI I/O Map and Unmap must both belong
to that same PCI bus image. Only then does it sample the active byte
and the OS Info value returned by the archived getter. Two passes
must agree on the complete value and both identities. No provider
methods are invoked. Neither VT-d registers nor translation tables
are needed for this check.

| Low two bits at sampling | Expected request if still active at exit |
| --- | --- |
| 0 or 2 | Disable translation and interrupt remapping |
| 1 | Clear root present bits and disable interrupt remapping |
| 3 | Clear root present bits |

The observer always stops before the loader runs. A match identifies
the current dispatch and predicts the branch only if the callback
runs with the same inputs. It cannot prove callback registration,
future policy, table lifetime, DMA completion or exclusive ownership.

#### Native PCI policy result (2026-12-26)

Attended release `be25b1f1502e46d2` stopped at the intended point.
Two observations matched the PCI bus and OS Info v3 images on this
Pro. The active byte was 1. The installed SSD PCI I/O Map and Unmap
slots resolved to the same PCI image at offsets `0xb133` and `0xb27b`.
The two full policy samples agreed. Only the low two bits were
reported, both zero.

If the driver remains active and the selector stays unchanged, the
archived exit path requests that DMA translation and interrupt
remapping be disabled. That fits the earlier paired boot
`54ffefa42a092837`, where both went from on to off with matching
table pointers. These were separate boots. The policy trial stopped
before Limine and did not observe the callback or sample the remapper.
The earlier boot did not identify the writer. Neither confirms that
AHCI requested pass-through or that the SSD completed DMA.

The next useful comparison is the shared remapper status immediately
after successful EFI exit and before the loader's first remapping
operation. First establish in a VM whether a read-only sample can
distinguish firmware and loader changes without altering loader policy.
Do not infer which firmware callback ran from timing alone.

### Q35 observation at successful EFI return (2026-12-26)

**Only the middle sample distinguishes the three persistent changes.**
In the first three cases below, EFI and kernel agree across cases,
even the two command values and their order agree. At the middle
sample the first case still has both features enabled, the second
has neither, and the third has interrupt remapping alone.

| Disposable VM history | Before Limine | Successful EFI return | Kernel |
| --- | --- | --- | --- |
| Default loader alone | `c3000000` | `c3000000` | `41000000` |
| Both disabled during simulated firmware exit | `c3000000` | `41000000` | `41000000` |
| Firmware disables translation, loader disables interrupt remapping | `c3000000` | `43000000` | `41000000` |
| Rejected key, retry, default loader | `c3000000` | `c3000000` | `41000000` |
| Both disabled then restored during exit | `c3000000` | `c3000000` | `41000000` |
| Initially disabled | `41000000` | `41000000` | `41000000` |
| Keep IOMMU control | `c3000000` | `c3000000` | `c3000000` |

The [Q35 preloader](../../tools/pro121_early/same_boot/exit.zig)
registers a marker that only increments a counter in reserved guest
memory. The [VM debugger](../../tools/pro121_early/same_boot/exit_guest.py)
checks the loaded image's exit call against OVMF's function pointer
and verifies the instructions for both return paths. Virtual CPU
breakpoints stop at the call, the notification and the shared
success path at RVA `0xecf8` in the hash-pinned v11.4.1 image. The
retry control changes the first map key argument in a virtual CPU
register. It requires `EFI_INVALID_PARAMETER` and another call through
the same service. No sample is taken on the rejected attempt.

QTest models the specified firmware changes on the emulated unit
while the virtual CPU is paused at the notification. The separate
[observer](../../tools/pro121_early/same_boot/exit_probe.py) samples
after the success branch with RAX zero and exactly one notification,
before the first instruction at the merge point. It issues two
matching passes of 15 fixed 32-bit reads while the CPU is stopped.
It checks status, version, capabilities, root and interrupt pointers
against the same boot and never follows the pointers. The existing
fixture checks synthetic tables and DMA behavior separately at the
endpoints. The [replay](../../tools/pro121_early/same_boot/exit_replay.py)
checks the complete emulated VT-d access order, including the position
of both passes relative to every command. The transient case reproduces
all three default snapshots while the trace records a disable and
restore. Equal snapshots cannot prove continuous protection.

Run sequentially with QEMU TCG, OVMF, Python-enabled GDB and a fresh
output directory. The debugger connects only to a per-guest Unix
socket. No changes to the pinned loader, kernel or physical firmware
are required.

~~~sh
sb=tools/pro121_early/same_boot
make -f Makefile -f "$sb/fixture.mk" pro121-exit
python3 -IB "$sb/exit_probe.py" build/pro121-exit-results
python3 -IB "$sb/test_exit.py" build/pro121-exit-results
~~~

**Native limit.** The existing EFI notification runs inside the
service. The kernel arrives after Limine's remapping policy. The
VM debugger supplies the intervening stop, and QTest reads emulated
registers without exercising a native CPU mapping. Neither facility
exists on the Pro. A physical comparison needs a separately reviewed
loader observation point, a verified read-only register mapping at
that point, a reserved same-boot record and a failure path that leaves
the original loader policy intact. The current unmodified hardware
trial cannot supply this measurement. A successful observation would
bound when a persistent change occurred, without identifying an
individual firmware callback or proving completion of SSD DMA.

### Loader-side return observation in Q35 · 2026-12-26

The [private builder](../../tools/pro121_early/exit_loader/build.py)
checks the v11.4.1 release archive digest and adds a call to
[the sampler](../../tools/pro121_early/exit_loader/probe.h) in a fresh
source tree. The pinned production image stays separate. A clean
second build with GCC 15 reproduced the diagnostic image SHA-256
`827709763f86e59e3c1407cd2378a72dc3b4a4833b45c2c49e5a71e54203974c`.
The digest identifies this build only.

In this image the successful return reaches CLI at RVA `0x106fb`.
The next two instructions prepare the attempt count and call the
sampler. That precedes memory map processing and Limine's existing
remapping policy. The test checks the loaded bytes and the actual
EFI service pointer. A forced rejection of the first memory map key
produced a single record with two attempts. The rejected call made
no measurement.

The single-vCPU TCG fixture reserves four zeroed ACPI NVS pages and
arms a separate slot in the existing handoff page. The sampler checks
the final EFI descriptors, notification count, boot token and prior
record. It uses a temporary copy of the OVMF top-level page table,
with a single supervisor read-only UC mapping at 1 TiB to Q35's
`0xfed90000`. The first design refused the occupied slot at 512 GiB
before reading any registers. The revised slot must be empty too.
This assumes identity access to the VM's page tables. It does not
establish the safety of other aliases on physical hardware.

Two matching 15-dword passes check status, version, capabilities
and both table register values without following either pointer.
The sampler restores CR3, invalidates the temporary address, checks
the original root and clears its scratch pages before publishing the
96-byte [record](../../tools/pro121_early/exit_loader/record.h) with
the tag last. The kernel validates the record before and after its
own observation. The checksum detects accidental corruption. It
provides no protection against an active writer.

**Results.** All seven histories in the preceding table matched the
independent paused-CPU reading. The default path also worked without
debugger stops. The EFI, loader and kernel readings distinguish
changes persisting across the return from those appearing later.
The disable-and-restore case again required the full trace to detect.

* An absent arm, occupied result or nonzero scratch page prevented
  diagnostic MMIO reads and left the unexpected contents intact.
* A mismatched capability with a recomputed EFI checksum exercised
  restoration after actual guest reads and suppressed publication.
* A damaged result and a stale token with a recomputed checksum both
  failed kernel validation. All six refusals skipped kernel sampling.
* Replay checked ordered register accesses, expected guest commands,
  table comparisons and emulated DMA controls. The diagnostic added
  no remapper writes. QTest setup, modeled firmware changes and
  Limine's normal policy still issue commands inside the VM.

Run sequentially on an x86-64 host with GCC, NASM, QEMU TCG, OVMF
and Python-enabled GDB. Use fresh build and results directories.
The layout check rejects unsupported compiler output.

~~~sh
d=tools/pro121_early/exit_loader
sb=tools/pro121_early/same_boot
mkdir -p build
gh release download v11.4.1 --repo Limine-Bootloader/Limine -p limine-11.4.1.tar.xz -D build
python3 -IB "$d/build.py" build/limine-11.4.1.tar.xz build/pro121-loader
make -f Makefile -f "$sb/fixture.mk" pro121-source-loader test-pro121-source-loader
python3 -IB "$d/trial.py" build/pro121-loader build/pro121-loader-results
python3 -IB "$d/verify.py" build/pro121-loader build/pro121-loader-results
python3 -IB "$d/test_replay.py" build/pro121-loader-results
~~~

**Before any physical trial.** Do not stage this Q35 loader. The
[Pro EFI observer](../../boot/pro121-handoff/prelimine.zig) checks
the shared unit at `0xfed91000` through a firmware service that is
unavailable after exit. First inventory the inherited CPU mappings,
cache types and available reserved memory without accessing VT-d.
Qualify continued access across the return, including address aliases
and the lifetime of every scratch and record page. Bind any new
observation to the Pro's release, nonce, page, timing and pointer
digest in the [paired kernel observer](../../kernel/diagnostics/pro121_efi_pair.c).
Preserve the normal loader policy, known-good recovery and an attended
failure display. These results identify no physical writer, prove no
SSD completion boundary and grant no authority to change hardware.

### Inherited CPU mappings · 2026-12-26

The [attended observer](../../boot/pro121-handoff/agent_mapping.zig)
reports the CPU view of physical page `0xfed91000` before invoking
Limine. It unloads the child without starting it. The
[walker](../../boot/pro121-handoff/cpu_mapping.c) treats addresses from
CR3 and present non-leaf entries only as candidates. Each page must
be at least 1 MiB, uniquely covered by an EFI loader or boot services
data descriptor with WB capability, readable, non-runtime and WB
under the paging-structure cache policy. Paths into the target page
are never followed. This relies on the running firmware's identity
access to its own readable RAM under the
[UEFI x64 execution environment](https://uefi.org/specs/UEFI/2.10/02_Overview.html).
No read through a CPU leaf, remapper register read or DMA table walk
is requested.

Two walks of the four-level CPU hierarchy are bounded to 2,048
table visits each. They compare summaries and a fingerprint of
present entries ignoring hardware access and dirty bits. Three
samples of the CPU controls bracket the walks. The existing
[x86 cache model](../../kernel/src/x86_cache.c) combines variable
MTRRs and PAT following the
[Intel SDM volume 3A, table 13-7](https://cdrdv2-public.intel.com/835754/253668-sdm-vol-3a.pdf#page=459).
The PAT bit is 7 on a 4 KiB leaf and 12 on 2 MiB and 1 GiB leaves.

Read the complete `PRO STOP CPU` block. A refusal gives a numeric
reason from `enum refusal`, failing level and descriptor type when
known. Partial counts carry no qualification. On a stable pair,
`aliases` counts every mapping including the identity mapping,
`nonUC` counts non-UC effective types and `UC` is the hexadecimal
mask of UC PAT slots effective as UC at the target. Only with
`id=1` do the level, writable/user/executable flags, PAT index and
MTRR/PAT/effective triplet describe an identity mapping. `WP` is
CR0.WP. Even a unique UC mapping may be writable or executable.
No result authorizes access or proves that cached translations
match the page tables.

Run `bash tools/pro121_early/test_cpu_mapping.sh` on the Ubuntu
KVM host with the repository Zig toolchain and OVMF. The independent
KVM-only EFI application compares the actual guest tables across a
successful ExitBootServices and repeats the survey after exit. It
never starts Limine. Its emulated firmware has a mapping at the Pro
address, without requiring a remapper there. The test reports full
continuity refusal separately from a stable target summary. The
physical observer contains no such exit test. It requires a photo and
manual restart on either result.

### Distinguishing both CPU mappings · 2026-12-26

The first Pro photo established two effective UC mappings and reported
permissions only for the identity path. The next observer records the
virtual address of the target 4 KiB page within each leaf. It adds
the in-leaf offset to the virtual leaf base and sign extends bit 47
for the four-level walk. The address is output data only. No mapped
register or leaf backing is read. Each record includes the intersection
of writable and user permissions along the path, the accumulated
execute restriction and the actual leaf cache selector. Both records
are compared in full across the two walks. A missing identity or extra
alternate path stops the report. A single identity with no alternate
gets a one-line mapping inventory.

For `PRO STOP ALIAS`, transcribe the block through the CRC line.
`I` is the identity address and `A` is the alternate. `T` counts table
visits and `N` counts mappings. `L` values 1, 2 and 3 mean 4 KiB,
2 MiB and 1 GiB respectively. `WUX` gives page-table write, user and
execute permissions in that order. `WP` separately reports CR0.WP.
`i` is the PAT selector and `MPE` lists the MTRR, PAT and effective
memory types. The [decoder](../../tools/pro121_early/cpu_alias_report.py)
checks the release, canonical addresses, offsets, cache consistency
and CRC32 of all preceding lines including their CRLF endings. This
detects transcription errors. It confers no access rights.

Run `bash tools/pro121_early/test_cpu_mapping.sh` and
`python3 -IB tools/pro121_early/cpu_alias_report.py --test`.
The VM-only synthetic pair profile additionally links
`cpu_alias_model.c` and uses the `MODEL` label after the OVMF census.
The live VM control uses `OVMF`. Neither is accepted as a physical
report. The native build continues to stop before Limine. Nothing in
these results establishes safe access across EFI exit.

### Both active CPU mappings at successful EFI return · 2026-12-27

The [standalone KVM guest](../../boot/pro121-handoff/cpu_pair_exit_vm.zig)
starts with OVMF's single mapping at `0xfed91000`. Its
[private CPU tables](../../boot/pro121-handoff/cpu_pair_exit_vm.c)
supply the second address `0xffff8000fed91000`. The two 2 MiB leaves
match the Pro's measured supervisor W/X permissions, index 0 and
MTRR/PAT/effective types 0/6/0. The VM's full UC selector mask
is `0x88` versus `0x08` on this Pro. No assumptions about the other
PAT entries transfer between machines.

The guest verifies six allocated loader-data pages and empty upper
slots, copies the relevant paging structures and switches its virtual
CPU to that root. Trials cover both shared and separate lower tables.
The guest never dereferences the target, attaches a physical device
or writes the remapper. It injects changes only in private guest RAM.
No changes to PAT or MTRR registers are needed.

Two complete CPU walks precede ExitBootServices. The success branch
disables interrupts and calls the observer before any logging. Two
fresh walks check the new state, bracketed by CPU and cache snapshots.
The observer checks the decoded mappings and the original six paging
slots, masking hardware accessed and dirty bits. Replacement of a
table with identical leaf contents is therefore still detectable.
A third alias terminates that walk with a refusal. An independent
whole-tree comparison retains its separate verdict. Neither verdict
grants hardware access. The guest restores its original CR3, invalidates
the test addresses and checks that all six private pages are clear.

The [runner](../../tools/pro121_early/cpu_pair_exit.py) uses the
single-vCPU Q35 fixture on the Ubuntu KVM host. It checks the EFI
success instruction sequence, case identity, expected raw and decoded
entries, agreement between passes, log checksum and cleanup. Run
sequentially in a fresh directory and replay without launching guests.

~~~sh
python3 -IB tools/pro121_early/cpu_pair_exit.py build/pro121-pair-exit
python3 -IB tools/pro121_early/cpu_pair_exit.py --replay build/pro121-pair-exit
~~~

One negative control removes and restores the upper mapping inside
the notification. A separate flag reports the readback of the absent
entry. The endpoint samples still agree. They cannot demonstrate
uninterrupted coverage, TLB contents or DMA safety. This fixture
runs without Limine. It does not identify the Pro's physical exit
behavior or authorize a post-exit device read.

### Paired mappings inside Limine · guest only · 2026-12-27

The [private builder](../../tools/pro121_early/exit_loader/pair.py)
verifies the upstream v11.4.1 release digest. It compiles the same
paired observer directly into a disposable Limine image. It takes
a guest kernel ELF as a load target, with no handoff to kernel code.
The [guest hook](../../tools/pro121_early/exit_loader/pair_vm.h)
allocates the six private guest pages before the final memory map.
The two pre-exit walks now use that final map. The success branch
executes CLI and calls the observer before memory reclamation or
remapping policy. An EFI rejection ends the test without retrying
or reporting a successful observation. The guest restores CR3 and
terminates through the QEMU test port.

Use GCC 15, NASM, mtools, OVMF and single-vCPU Q35/KVM with an
existing `build/kernel/srvros.elf`. Run from the repository root
using a fresh output directory. Do not install this guest loader.

~~~sh
p=tools/pro121_early/exit_loader/pair.py
python3 -IB "$p" build/pair-limine --archive build/limine-11.4.1.tar.xz
python3 -IB "$p" build/pair-limine --replay
~~~

The replay compares the virtual disk's three files against the
build outputs and checks the exit call, service table, arguments,
branches and hook against the linked symbols. It exercises 65
single-byte instruction changes in host RAM. The same record
checks apply to both guest suites. Neither VM profile reads a
remapper register. The private table installation, event injection
and QEMU exit port have no place in a physical observer.

### Terminal EFI exit observer · physical trial preparation · 2026-12-27

The [attended profile](../../boot/pro121-handoff/agent_exit.zig) keeps
the prior Pro preflight, including loading the sibling EFI image. It
does **not** start Limine or the kernel. The
[terminal code](../../boot/pro121-handoff/cpu_terminal.c) makes the
same ExitBootServices call used in Limine v11.4.1, directly from the
observer. This isolates firmware return from normal loader setup,
disk enumeration, display mode selection and remapping policy. A
measurement here cannot establish the state after a normal Limine
boot. Firmware's own actions during exit remain outside the observer.

The profile checks the two GOP outputs against the inherited
2560 × 1600 surface at 0xb0000000 twice. It cancels the EFI watchdog
for the attended hold. The first walk records an allowlist of CPU
table addresses using the final EFI descriptors. The other walks
refuse new tables. The observer checks identity access to those pages
before exit. It assumes firmware keeps the observer, its stack, map
and existing table RAM readable on return. No CPU table is edited.
The two target addresses are data only. The observer never reads
either VT-d register alias or follows any DMA table pointer.

A pre-exit panel remains visible if the output mapping cannot safely
be reused. The successful call disables interrupts and samples the
CPU before further rendering. The result uses only a bounded part of
the existing writable framebuffer. There are no subsequent firmware
calls, logging writes or scheduled resets. An EFI error stops without
retrying. A pre-exit refusal can still use the GRUB photo hold.

* A WAIT panel, GRUB refusal, EXIT FAILED or missing photo supplies
  no successful post-exit pair.
* EXIT MATCH requires stable duplicate walks on each side, matching
  CPU controls, both decoded mappings and the six paging entries
  with hardware accessed and dirty flags ignored. WHOLE compares
  the wider walk separately. Counts on the panel are hexadecimal.
* Transcribe the first eight rows through CRC into a text file. Use
  the [decoder](../../tools/pro121_early/exit_loader/terminal_report.py)
  with the expected release and that file. A matching CRC checks for
  transcription errors. Neither a match nor unchanged SMI counts
  establish continuous protection, DMA completion or device ownership.

From the repo root, build into a fresh private directory with
`bash tools/pro121_early/exit_loader/terminal.sh DIRECTORY`.
Only the native profile is a candidate. The clean and failed guest
profiles use OVMF's single real alias. The failure case supplies a
bad memory map key. The [RAM test](../../boot/pro121-handoff/test_cpu_terminal.c)
uses the Pro pair and injects changes without live CPU operations.
