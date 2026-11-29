# MacBookAir6,1 tear-free display bring-up

## Hardware baseline

Ubuntu i915 reports Haswell ULT GT3 (Intel HD Graphics 5000) at `00:02.0`, PCI ID
`8086:0a26` revision 09 and Apple subsystem `106b:011a`. The only connected
output is internal eDP. Its preferred EDID timing is 1366×768 at 60 Hz.
Ubuntu exposes a 4 MiB MMIO BAR and a 256 MiB CPU graphics aperture.
The SrvrOS backing capture observed Pipe A scanning an X-tiled surface from
GGTT address zero, at pitch 5,632 bytes. Its 1,056 image pages sit inside a
16 MiB inherited fence. The entire fence stays protected.
[Air6,1 native backing evidence](macbookair6-1-tiled-backing-audit.md#explicit-linux-model-32-fence-observation-version-3-2026-11-04)
· [Intel i5-4260U specifications](https://www.intel.com/content/www/us/en/products/sku/75030/intel-core-i54260u-processor-3m-cache-up-to-2-70-ghz/specifications.html)

| | Air6,1 Haswell | Air7,2 Broadwell |
| --- | --- | --- |
| Internal panel | 1366×768 eDP | 1440×900 eDP |
| GGTT entry | 32-bit | 64-bit |
| GGTT offset in MMIO BAR | 2 MiB | 8 MiB |
| Inherited fence observed | 16 MiB | 34 MiB |

Haswell stores upper address bits in the low part of the entry, alongside
cache policy. Bit 11 selects cache policy. Graphics address-space and lifetime
contracts can be shared once available on main. The actual bind, translation
invalidation, cache visibility and reader retirement need a Haswell provider.
[Intel Haswell Memory Views, pp. 35–36 and 46](https://kiwitree.net/~lina/intel-gfx-docs/prm/hsw/intel-gfx-prm-osrc-hsw-memory-views.pdf)
· [Linux i915 Haswell encoder and Gen6/7 GGTT path](https://code.googlesource.com/linux/torvalds/linux/%2B/3ca112b71f35dd5d99fc4571a56b5fc6f0c15814/drivers/gpu/drm/i915/gt/intel_ggtt.c)

## Current driver checkpoint

Air7,2 PR301 at `fd722b07` selected boot-scoped takeover that keeps the
inherited primary running. Its one-page bind and rollback run against
modeled hardware. Its native diagnostics separately collect EFI handoff,
reset, queue and mapping-lifetime evidence. Native GGTT writes and tear-free
presentation are still pending. This Air6,1 work uses the same ordering of
milestones and leaves the shared lifetime provider to that PR.
[Air7,2 driver branch](https://github.com/PaulMDemers/SrvrOS/pull/301)
· [Air7,2 roadmap at the reviewed revision](https://github.com/PaulMDemers/SrvrOS/blob/fd722b07/docs/intel-tearfree-roadmap.md)

The first Haswell driver component plans one 4 KiB bind from the existing
two-pass backing capture. It checks the exact inherited primary and both
fence sets, protects the full 16 MiB fence and retains the candidate's raw
DWORD for rollback. It computes the DWORD location and the Gen7 no-cache
encoding for a low-32-bit DMA address. It refuses the observed stolen
and GGTT backing ranges. The test address class is a restriction of this
first experiment. A planned entry carries no reservation or hardware
authority, and the planner performs no I/O. The existing backing capture
shares its Haswell address decoder.
[Planner](../kernel/diagnostics/intel_hsw_ggtt.c)
· [Host capture and planner fixture](../tools/test_hsw_backing.c)

## Candidate observation boot

The opt-in candidate profile runs the original two Haswell backing passes,
then samples slot 4096 at BAR0+`0x204000` twice through one temporary
read-only alias. The first slot outside the 16 MiB fence is useful as an
observation point. A zero entry grants no reservation. The samples are at
least 20 ms apart within a 100 ms window. The Pipe A frame counter must
advance, its programmed and live surface must remain the inherited surface,
and the candidate DWORD and observed display controls must agree. The
candidate alias must retire before a successful report.
[Linux i915 frame counter](https://gbmc.googlesource.com/linux/%2B/5e0c67998152bdb91b056160449ee542b86271a5/drivers/gpu/drm/i915/display/intel_vblank.c)

The report stores conventional PCI Command and PMCSR for IGD and display
HDA, plus PCIe Device Status when the function exposes a PCIe capability.
Without the capability, Transactions Pending is unknown. It also stores the
primary, sprite and cursor controls across the three pipes, and Haswell eDP
PSR control. Firmware/SMM access, VT-d translation state, FBC and engine or
display DMA retirement remain unresolved.
[PCIe Device Status](https://github.com/torvalds/linux/blob/master/include/uapi/linux/pci_regs.h)
· [Haswell PSR register definition](https://code.googlesource.com/linux/torvalds/linux/%2B/4a22709e21c2b1bedf90f68c823daf65d8e6b491/drivers/gpu/drm/i915/i915_reg.h)

Stage the isolated AP probe kernel with `--laptop-probe-volume UUID
--haswell-backing-capture --haswell-tilectl --haswell-linux-fences
--haswell-candidate`. It saves the receipt in the evidence USB's
`srvros-work/Logs` and returns to Ubuntu without a desktop session.
Decode the matching `exit.log` with `tools/hardware_haswell_candidate.py`.

### Native candidate result

Release `b35c7a643be7458e`, source `06d711a2`, saved session
`session-0006614726062673-00`. Both reads returned `0x8ea00001`, a
present mapping to `0x8ea00000` in firmware-reserved stolen memory. That
page differs from all 1,056 sampled primary-image pages. The meaning of
its existing mapping and any other users remain unknown. Keep the slot
protected pending that audit.

Pipe A advanced from frame 934 to 936 in a 21.059 ms observation window.
Programmed and live primary surfaces stayed at GGTT address zero. The
sampled B/C primaries, sprites, cursors and PSR showed disabled controls.
IGD and display HDA both had bus mastering enabled. IGD had no PCIe
capability in its list, so its Transactions Pending state is unknown.
Display HDA reported the bit clear in both samples.

The temporary candidate alias retired with zero GPU writes. Ubuntu returned
with the one-shot consumed, the installed recovery matched its archive,
and the unmounted USB passed the filesystem check. The native result
accepts the read-only observation. It supplies no exclusive binding or
requester retirement proof.

### Slot 4096 access audit

The prior target at `0x8ea00000` is inside the firmware-declared IGD RMRR
`[0x8d800000,0x8fa00000)`. This identifies an explicit firmware DMA
requirement for `00:02.0`. It does not establish the current VT-d mapping or
say which GPU engine is using the address. The active primary image pages
observed so far do not include that address. An address beyond the image can
still be used for display prefetch, compression, or GT work, and a second
GGTT entry can point to the same page. The audio PCI observations also leave
DMA retirement unproved. [Air6,1 DMAR inventory](macbookair6-1-dma-inventory.md#firmware-declaration)
· [Intel VT-d specification, RMRR](https://cdrdv2-public.intel.com/774206/vt-directed-io-spec%20.pdf)

The new `--haswell-access` option extends the candidate recipe. It captures
the pinned DMAR and boot memory catalog in the same boot, samples GGTT entries
4096–4111 twice, and checks Haswell framebuffer compression control, base and
status before and after the candidate bracket. Only one temporary read-only
alias is live at a time. It checks the inherited Pipe A route before and
after the compression samples, requires frame progress and preserves the
original 100 ms candidate limit. The probe does not dereference any target
page or change graphics, PCI or VT-d state.
[i915 compression base programming](https://cos.googlesource.com/third_party/kernel/%2B/3934bbc0446e4cae977a6efe82ce993d37434e53/drivers/gpu/drm/i915/intel_fbc.c)
· [i915 compression register definitions](https://code.googlesource.com/linux/torvalds/linux/%2B/111d0bda8eeb4b54e0c63897b071effbf9fd9251/drivers/gpu/drm/i915/i915_reg.h)

The decoder compares the physical destination to the sampled primary image
pages, nearby GGTT entries, the decoded compression-buffer start and the
DMAR device scopes. A raw FBC base cannot determine the entire buffer
extent. The same target in a nearby entry is positive alias evidence.
Absence of a match in these sixteen entries leaves the rest of the table
unresolved. Live VT-d, command-engine translations, firmware/SMM and
display-reader retirement still require independent, maintained evidence.
Keep slot 4096 protected.

Run the same stage command shown above with `--haswell-access` appended.
Decode the matching `exit.log` with `tools/hardware_haswell_access.py`.

#### Native slot-access result

Release `d0929a7adbcedf69`, source `b1f49e6a`, saved session
`session-00066147aa2af540-00`. Slot 4096 again pointed to `0x8ea00000`.
Entries 4096–4111 mapped 16 consecutive physical pages through
`0x8ea0f000` in both samples. The target did not repeat in that window or
in the 1,056 sampled primary image pages. The same boot's pinned DMAR
records the GPU `00:02.0` as the explicit requester for the reserved DMA
range covering the whole window.

Both framebuffer-compression control, base and status samples were zero.
Both the GPU and display HDA remained bus-master enabled. Pipe A
advanced from frame 935 to 936 in 20.126 ms with its inherited surface
unchanged. The candidate alias and both compression aliases retired with
zero GPU writes. The complete receipt, installed recovery, unmounted USB
filesystem check and consumed GRUB one-shot verified.

The run establishes a stable, populated interval and its declared firmware
DMA scope. Slot 4096 stays protected. The sampled compression state and
local alias check leave live VT-d translations, GT requests, firmware/SMM
access and display-reader retirement unresolved.

### Same-boot VT-d and GPU requester audit

The isolated v9 firmware profile reuses the two-pass Air6,1 graphics
DRHD0 sampler. It checks ECAM, the pinned firmware data, the managed root
and the cache/alias gates exactly as the v8 sampler does. It reads only the
original register list and verifies retirement before later graphics MMIO.
The graphics-specific unit's Global Status reports whether translation is
enabled at each sample. The raw root-address register is retained without
dereferencing it. [Air6,1 VT-d register and caller audit](macbookair6-1-vtd-read-caller-audit.md)
· [Intel VT-d specification, register descriptions](https://cdrdv2-public.intel.com/774206/vt-directed-io-spec%20.pdf)

The boot records IGD PCI Command, PMCSR and optional PCIe Device Status on
both sides of the sampler. After the sampler's files are saved, it requires
the slot 4096 display and alias audit, adds the established read-only GT
core status and RC6 counter samples, and checks the PCI Command, power state
and capability position against the earlier bracket. The decoder binds
`ecam.log`, `window.log` and `exit.log` to the same release and session,
rechecks their order and reports the gap between the VT-d and slot samples.
A clear Translation Enable Status describes that sampled remapping unit.
It cannot prove that the GPU stopped issuing requests. GT power status and
RC6 residency supply no command-queue drain or firmware exclusion proof.
[Haswell status/RC6 history](machines/macbookair6-1.md#ubuntu-rc6-baseline-captured-2026-11-01)
· [Linux i915 GT status reporting](https://gbmc.googlesource.com/linux/%2B/5578b4347bb5d5dfc8eeb8ee2eb8248658707d9b/drivers/gpu/drm/i915/gt/intel_gt_pm_debugfs.c)

The profile uses `--haswell-live-vtd` with the full v8 sampler stage flags.
Decode the matching session directory with
`tools/hardware_haswell_live_vtd.py SESSION_DIR --release RELEASE`. It
preserves the original 100 ms bounds and keeps the inherited framebuffer
active. It issues no GPU or VT-d writes, forcewake, or root-table reads.

#### Native audit refused at the alias census

Source `94d2dd92`, release `c75c79ae778587e3`, and session
`session-000661490d4c5a7f-00` identify the first Air6,1 run. The early
checked ECAM window was adopted once. The pre-user RAM alias census found
42 page tables and reached 4,095 of 4,096 receipt bytes after 13,824 entry
reads in its first raw pass. The next encoded value exceeded the receipt
capacity. The census refused before the second pass and the managed-root
cross-check remained incomplete.

The run issued zero VT-d target reads and zero VT-d writes. It stopped
before the IGD requester bracket, GT sample, and slot 4096 probe. Slot
4096 remains protected on the basis of the earlier access audit. Ubuntu
returned with the one-shot consumed, and the saved snapshots, installed
recovery, and unmounted USB filesystem check verified.

#### Lossless alias receipt encoding

The retry preserves the full ordered page-table graph in each pass. Each
arithmetic run retains its count, initial 64-bit word, and 64-bit stride.
The compact encoding omits only leading zero bytes on the two operands
and uses a tag in the first table address's alignment bits. The decoder
also accepts archived receipts with fixed-width operands. It reconstructs
all entries, including nonpresent words, and rechecks exact pass equality,
graph reachability, RAM provenance and the cache-walk bindings. A receipt
that exceeds 4 KiB still refuses, with the original clock and entry limits.

#### Native retry halted at the sampler deadline

Source `8ff59622` and release `d8bd670a63111f65` reached the first VT-d
sampler pass. The boot requires the pre-user alias gate to pass before
entering the sampler. The photographed pass also reached private frame
allocation, which requires its own fresh alias census to pass. The halt
preceded USB logging, so the exact graph and encoded sizes could not be
verified from a saved receipt.

Pass zero hit the 100 ms `clock/deadline` limit before attempting a
parent link. The last reported firmware checkpoint was
`stable-MCFG-copy`. The screen gives the location of that checkpoint,
while the distribution of time across the pass remains unknown. Neither
pass attempted a VT-d register load. Pass one and the slot 4096 probe
were never reached, and Pipe A continuity has no new evidence.
Ubuntu returned after the halt. The one-shot was consumed, and the
installed recovery and offline USB filesystem check verified.

The next native run records each sampler step's start on the halt screen,
including the census, private frame preparation, and both fresh firmware
gates. It shows the first failing step, its last accepted clock, a rejected
clock sample when applicable, and any later cleanup attempt. Census entry
counts and compact byte counts appear on the same screen. These observations
reuse the guarded clock samples and leave the successful receipt format
and all time and access bounds in place. If the sampler halts, photograph
the complete screen and restart into Ubuntu.

#### Native timing retry halted before unlink

Source `cacc4ac7` and release `0c052b85b197232f` reached all 12 register
reads in the first VT-d pass. The photographed fresh census reported
42 tables and 21,504 entries in each raw pass, encoded in 3,072 bytes
per pass. Its elapsed 81.422 ms took most of the 100 ms lifetime.

Retirement began with 346 µs left in the pass. The clock expired during
the verification before unlink, with one parent-link attempt, zero
unlink attempts and zero freed frames. The sampler retained ownership
until restart. The second pass and slot 4096 audit never started. The
photo is the evidence for this partial run because the halt preceded
USB logging. The Mac returned to Ubuntu, and the one-shot, recovery
payload and offline USB check verified.

#### Census performance retry

The sampler resolves its active pass state once per pass and uses recent
row indices to accelerate searches of the validated RAM catalog. A row
lookup rechecks full-page coverage, type and excluded ranges on every
request. A miss runs the bounded search. The live HHDM walk, per-entry
clock reads, root checks, raw comparisons and retirement verification
remain in force. The same 100 ms pass deadline, inter-pass gap and 4 KiB
census receipt cap apply. Both passes must retire before slot 4096 is read.

#### Native read-only audit completed

Source `1b582efe`, release `2291c93c536fbe3d` and session
`session-0006614a1336e89e-00` passed the joined receipt decoder. Both VT-d
passes verified retirement and released their claims at 99.581 and
98.729 ms. They performed 24 register reads and zero writes. The fresh
42-table censuses took 74.887 and 74.595 ms and retained 3,088 bytes per
raw pass. The 97.429 ms gap between read batches met the existing bound.

Translation Enable Status was clear in both samples of graphics DRHD0.
IGD bus mastering remained enabled at both PCI endpoints. Slot 4096
returned `0x8ea00001` twice and still maps `0x8ea00000` in IGD's declared
RMRR. Pipe A advanced two frames in 20.128 ms on the inherited surface.
The candidate alias and both compression aliases retired with zero GPU
writes. The exit snapshot, recovery and offline USB filesystem check
verified after Ubuntu returned with the one-shot consumed.

Slot 4096 stays protected. Requester drain, firmware/SMM exclusion and a
maintained owner remain open. The smallest observed retirement margin was
419 µs.

### Requester drain and firmware exclusion

The next v9 release adds two read-only observations to the existing
slot 4096 bracket while Pipe A advances. The conventional PCI walk checks
Advanced Features capability `0x13` on IGD and display HDA. The receipt
contains the raw capability header and control/status for each endpoint.
Transactions Pending is unknown if the capability is absent or lacks TP
support. At the two ends of the slot bracket, the pinned Haswell BSP reads
its 32-bit SMI counter. The host decodes the modulo-32-bit delta. The unit
also exposes an SMI counter through Ubuntu's `msr` PMU. [PCI register definitions](https://raw.githubusercontent.com/torvalds/linux/v6.12/include/uapi/linux/pci_regs.h) · [Linux SMI counter sampling](https://raw.githubusercontent.com/torvalds/linux/v6.12/tools/power/x86/turbostat/turbostat.c)

A pending bit or advancing SMI counter supplies direct evidence of
activity within its scope. Clear endpoint samples and a zero CPU0 delta
leave intervening traffic and firmware access on other CPUs or agents
unresolved. EFI boot-services exit alone grants no continuing exclusion
of runtime firmware or SMM. A later firmware-exclusion claim needs an
explicit trusted platform handoff with a maintained hold, or hardware
enforcement for all relevant agents. [UEFI boot-services handoff](https://uefi.org/specs/UEFI/2.10/07_Services_Boot_Services.html)

Graphics DRHD0 advertises both read and write drain support. The captured
ECAP locates the Haswell IOTLB command register at `0x108` relative to
DRHD0. Broadwell PR301 exercises an ordered drain under its own held
requester lifetime. Haswell still needs separate admission, register
state/interlock qualification, command completion and retirement, under
a hold that prevents new submissions. The remapper's drain cannot alone
retire GT caches, the display reader or firmware. Engine queue state would
need an independently qualified awake access path. The ring registers
are in the i915 forcewake range, so this trial leaves them unread.
[Intel VT-d specification](https://cdrdv2-public.intel.com/774206/vt-directed-io-spec%20.pdf) · [Intel Haswell command registers](https://kiwitree.net/~lina/intel-gfx-docs/prm/hsw/intel-gfx-prm-osrc-hsw-commandreference-registers_0.pdf) · [i915 forcewake access](https://raw.githubusercontent.com/torvalds/linux/v6.12/drivers/gpu/drm/i915/intel_uncore.c)

The receipt grants no requester drain or firmware exclusion authority.
All VT-d, PCI and GPU controls and the slot 4096 entry remain unchanged.

#### Native requester observation completed

Source `d7ecead3` / release `1f1ba1d9afa3649c` passed the joined decoder on
session `session-0006614b141c63d8-00`. Both VT-d passes retired in 99.819
and 98.733 ms with 24 total reads and zero writes. The slot observation
started 3.601 seconds after that sampler retired.

IGD exposed Advanced Features capability `0xa4` with Transactions Pending
support. Its pending bit was clear at both slot endpoints, with bus mastering
enabled. Display HDA exposed no Advanced Features capability. CPU0's SMI
count was 13 at both ends of the 20.129 ms slot bracket. Pipe A advanced two
frames on the inherited surface. Slot 4096 still mapped `0x8ea00000`, and
all temporary aliases retired. These observations leave requester drain
and firmware exclusion open. Slot 4096 stays protected. Ubuntu returned
with the one-shot consumed, and the saved receipt, recovery and offline
USB check verified.

#### Separate drain-state boot test

The v10 `--haswell-drain-state` profile uses the same guarded lifetimes and
replaces the v9 register sequence for this boot. Each pass starts with GSTS,
VER and ECAP-low. It requires GSTS zero, legacy VER `0x10`, and the previously
observed ECAP-low `0x00f0101a` before proceeding to CCMD, FSTS and IOTLB.
Both 64-bit command registers are read high/low/high. FSTS and GSTS repeat
within the batch. The second pass must match the first and both mappings
must retire. The receipt uses the existing wire layout with a distinct boot
token and register allowlist. [Intel VT-d register descriptions](https://cdrdv2-public.intel.com/774206/vt-directed-io-spec%20.pdf)

Each pass reads twelve DWORDs. The first release bounded each lifetime to
100 ms. The retry allows 110 ms for v10 only, with the same 100 ms census
cap and 20–100 ms between read batches. The joined decoder
reports raw command and fault status and distinguishes a pending command
from a clear bit. It binds that sample to the later inherited-surface
observation. Slot 4096 stays protected. The profile issues no invalidation,
fault acknowledgement, requester inhibition or firmware control.

#### Native drain-state trial halted during retirement

Source `caedb228` / release `05fbf4639efa4821` completed the first pass's
12 register reads. The halt photograph shows `CCMD=0x0800000000000000`,
`FSTS=0x00000000` and `IOTLB=0x0200000000000000`. The context and IOTLB
pending bits were clear in that batch. The fresh 42-table census took
75.370 ms and fit in 3,072 bytes per raw pass.

Retirement began with 7.199 ms remaining. The 100 ms deadline expired
after the unlink attempt began and before either frame was freed. Unlink
completion and full retirement remain unverified. Pass two and the slot
4096 audit were skipped. The halt preceded USB logging, so
this is a photographed first-pass observation. Ubuntu returned with the
one-shot consumed, and recovery and the offline USB check verified.

The retry records the last retirement step and guarded timestamps for the
linked verification, parent unlink, readback, CPU invalidation, unlinked
verification, frame release and final guard. The first census already needs
most of the lifetime. The extra 10 ms keeps the full graph rechecks and
guarded retirement in place. Acceptance requires both retirements, the
existing identical-read and graph checks, and a subsequent read-only
slot 4096 observation with Pipe A active.

#### Native drain-state retry completed

Source `8c824c61` / release `ac08271ebcde3224` saved session
`session-0006614cd5690d31-00`. The two VT-d mappings retired and released
their claims in 99.209 ms and 98.302 ms under the 110 ms limit. Each census
covered 42 tables and used 3,084 bytes per raw pass. The read batches were
97.001 ms apart and returned identical values across 24 reads and zero
target writes. CCMD and IOTLB showed no pending command, and FSTS was zero
in both batches.

The joined receipt verified the subsequent read-only slot 4096 audit.
The slot still held `0x8ea00001` at both endpoints, and Pipe A advanced
from frame 1014 to 1015 on the inherited surface over 21.390 ms. The
temporary audit aliases retired. IGD pending status was clear at both
endpoints and the CPU0 SMI count stayed at 13. Requester drain and firmware
exclusion remain unproved. Ubuntu returned with the one-shot consumed, and
the archived exit snapshot, installed recovery and offline USB check verified.

### Read-only disjoint boot-slot observation

The separate v6 Haswell backing profile samples slot 16385 at GPU address
`0x04001000`, outside the inherited 16 MiB fence and distinct from slot
4096. The Air7,2 branch chose the same GPU address for its own reset-held
checkpoint. On Haswell, the 32-bit entry sits at BAR0+`0x210004`. The
temporary alias permits that DWORD only. Two reads must match at least
20 ms apart, with the inherited Pipe A surface unchanged, its frame
counter advancing, and the alias retired inside the existing 100 ms
limit. [i915 GGTT BAR layout](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/i915/gt/intel_ggtt.c#L1063-L1097)

The receipt records whether the entry is present. Even a stable zero
grants no range, backing memory or authority to bind. A later bind needs
a maintained requester and firmware exclusion contract. Both slot
4096 and the original framebuffer stay protected in this trial.

Stage with `--laptop-probe-volume UUID --haswell-backing-capture
--haswell-tilectl --haswell-linux-fences --haswell-candidate
--haswell-boot-slot`. Decode the matched `exit.log` with
`tools/hardware_haswell_candidate.py --boot-slot`.

#### Native slot 16385 observation

Source `2e02607c` / release `0b596a06d71138d6` saved session
`session-0006614d04e5536b-00`. The read-only alias retired in the
20.063 ms bracket with zero writes. Pipe A advanced from frame 1091
to 1093 while the programmed and live surface stayed at GPU address
zero.

Both slot 16385 reads returned `0x8da00001`. The decoded backing
address, `0x8da00000`, is the start of reserved stolen memory and
matches page zero of both inherited Pipe A backing vectors. Slot
16385 is populated with an alias of an active framebuffer page.
Keep it protected. Ubuntu returned with the one-shot consumed,
and the exit snapshot, installed recovery and offline USB check verified.

### Bounded GGTT candidate survey

The v7 Haswell backing profile surveys four fixed 1,024-entry ranges at
GGTT slots 8192–9215, 24576–25599, 40960–41983 and 57344–58367. These
cover four 4 MiB regions of GPU address space starting at 32, 96, 160 and
224 MiB. The inherited fence and slots 4096 and 16385 stay outside the
survey. The temporary CPU alias only maps the current GGTT table page
read-only and uncached. The survey never dereferences a PTE's backing
address. [i915 GGTT BAR layout](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/i915/gt/intel_ggtt.c#L1063-L1097)

Both passes read the same 4,096 DWORDs, separated by at least 20 ms and
bounded together by 100 ms. The adapter checks the inherited Pipe A
route, surface, display wells and other plane controls at each table
page. The frame counter must advance, all eight temporary mappings must
retire, and the second pass must match every raw word. Drift, unavailable
reads, timeout or uncertain retirement leave no candidate shortlist.
The receipt contains one verified vector and the accounting and hashes
from both passes. The host reports exact-zero slots, present entries and
aliases of the captured Pipe A image and reserved stolen memory. An
exact-zero slot is only a candidate for a separate ownership check.

Stage with `--laptop-probe-volume UUID --haswell-backing-capture
--haswell-tilectl --haswell-linux-fences --haswell-survey`. Decode the
matched `exit.log` with `tools/hardware_haswell_survey.py`.

#### Native GGTT survey result

Source `8e120584` / release `e8cd36755ebbe4cf` saved session
`session-0006614d796bfb16-00`. Both 4,096-entry passes agreed, with a
20.002 ms inter-pass gap. All eight temporary aliases retired within
the 22.119 ms survey. Pipe A advanced from frame 1002 to 1003 with
the inherited surface preserved. The verified receipt records zero writes.

Every sampled PTE was present. Slot 8192 and all 3,072 entries in the
other three ranges mapped the first inherited framebuffer page at
`0x8da00000`. The remaining 1,023 entries in the first range were
populated and outside the captured stolen-memory range. The exact-zero
shortlist was empty. Ubuntu returned with the one-shot consumed, and
the exit snapshot, installed recovery and offline USB check verified.

#### Survey of the remaining aperture

The v8 Haswell backing profile surveys the remaining 57,342 eligible
entries in fourteen four-page batches. The plan covers slots from 4096
through 65535, with the four v7 ranges and the two protected slots removed.
It never reads the inherited fence. For table pages that contain slots
4096 and 16385, the temporary mapping is read-only and the exact DWORDs
are masked in both the loop and the MMIO accessor. Their neighbors
remain in scope. The backing memory behind the observed entries is
never dereferenced.

Each batch compares two passes word for word and retains the 20 ms
inter-pass gap and 100 ms lifetime. Each batch checks the inherited
Pipe A route, frame progress and retirement of all eight temporary
mappings before the next batch starts. A failed batch stops the sweep.
The receipt fits in the exit log using per-batch scope, timing,
accounting, matching hashes, presence counts and a bounded exact-zero
shortlist. The kernel checks raw equality before producing those counts.
The host checks the complete batch schedule and recorded totals. An
exact-zero candidate still needs a separate ownership check.

Stage with `--laptop-probe-volume UUID --haswell-backing-capture
--haswell-tilectl --haswell-linux-fences --haswell-sweep`. Decode the
matched `exit.log` with `tools/hardware_haswell_sweep.py`.

##### Native remainder sweep result

Source `458ccd16` / release `9d79622438a1cd2b` saved session
`session-0006614ee4e3dac3-00`. All fourteen batches completed in
310.308 ms. Individual batches took 22.129–22.154 ms. Pipe A advanced
one or two frames in every batch while the inherited surface stayed
active. The two passes agreed in each batch, all 112 temporary mappings
retired, and the receipt records zero writes.

Every one of the remaining 57,342 entries was present. Of these,
53,245 matched the first inherited framebuffer page and 57,340
pointed into the captured stolen-memory range. Across this sweep and
the four earlier rows, all 61,438 eligible entries were present.
The exact-zero shortlist was empty. Ubuntu returned with the one-shot
consumed, and the exit snapshot, installed recovery and offline USB
check verified.

### Populated range takeover with Pipe A active

The Air6,1 surveys found all 61,438 eligible entries in the 256 MiB CPU
aperture present. An entry that points to the first framebuffer page
reveals its backing address and leaves its users unknown. The sweep
also reports entries outside the captured stolen-memory range, with
their ownership unresolved. The archived backing receipt reports a
2 MiB GGTT table. The CPU aperture survey covers its first 256 MiB of
GPU address space. A GPU-only address would require a separate
display-addressability and verification path. For this checkpoint,
keep the full 16 MiB fence, slots 4096 and 16385, and their backing
protected. [Intel Haswell memory views, pp. 34–35 and 46](https://cdrdv2-public.intel.com/690966/intel-gfx-prm-osrc-hsw-memory-views.pdf)

#### What Air7,2 establishes

PR301's live path keeps the inherited framebuffer pinned across a
GT-only reset, memory maintenance and requester checks. On the
native Air7,2, slot 16385 still pointed to the first framebuffer page
after reset and memory maintenance, before bus mastering reopened.
The modeled one-page writer holds one driver range loan through
scratch publication, bind and rollback. Its first-publication path
requires an exact-zero PTE inside a previously granted range.
The software registry accounts for competing leases once a hardware
owner supplies that grant. [Air7,2 live range qualification](https://github.com/PaulMDemers/SrvrOS/blob/0fc30fd5/docs/intel-tearfree-roadmap.md#driver-owned-range-qualification)
· [Range registry](https://github.com/PaulMDemers/SrvrOS/blob/0fc30fd5/kernel/include/srvros/scanout_space.h)

PR301 at `0fc30fd5` also exercises a separate panel-dark recovery
path with memory decoding on and bus mastering off. Native recovery
restored the framebuffer and both CRCs, but its latest census
refused the first alias check and read zero entries. That path
interrupts scanout and falls outside the live Pipe A contract.
[Air7,2 native status](https://github.com/PaulMDemers/SrvrOS/blob/0fc30fd5/docs/machines/macbookair7-2-current.md#current-air72-work-on-pr-301)

#### Haswell admission and rollback conditions

1. **Pin the inherited display under one boot owner.** Bind the owner
   to the exact device, boot epoch, BARs, original route, programmed and
   live surface addresses, fence, backing pages and fetch padding.
   Serialize SrvrOS graphics and CPU aperture clients before admission.
   Keep Pipe A fetching the original surface through the entire later
   transaction. Reserve a separate GPU address extent, including any
   required guard pages, and keep its old backing alive. The future
   destination must be independently pinned OS RAM. Linux i915 pins
   the initial plane during its own device takeover. [i915 initial-plane pinning](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/i915/display/intel_plane_initial.c#L212-L231)
2. **Obtain and maintain hardware exclusion for that exact range.**
   Establish who can submit or modify translations before acquiring the
   range and what prevents them from doing so through retirement.
   Account for each enabled engine and requester, posted transactions
   and prefetch, display readers outside the pinned surface, and
   firmware or SMM. Clear VT-d command bits, clear PCI Transactions
   Pending and an unchanged SMI count remain endpoint evidence. GOP
   describes the inherited framebuffer and `ExitBootServices` ends boot
   services. The range grant would need a separately established
   firmware handoff contract or enforcement that covers all relevant
   writers and readers. No such grant is available on this Air6,1.
   [UEFI boot services handoff](https://uefi.org/specs/UEFI/2.10/07_Services_Boot_Services.html#efi-boot-services-exitbootservices)
3. **Qualify the Haswell hardware boundaries separately.** Before a
   future write trial, establish an awake register-access contract and
   the exact engine inventory. Qualify any GT-only reset under a maintained
   owner with fresh scope, completion and live-display evidence.
   i915 selects its Gen6-style reset path for Haswell and Gen8 reset
   preparation for Broadwell. Forcewake acknowledgement permits
   register access and reset acknowledgement attests to the targeted
   reset. Outgoing DMA, cache, prefetch and reader retirement each need
   separate evidence. Air6,1 has no native evidence for live scanout
   under a function-wide bus-mastering hold. Keep IGD bus mastering,
   forcewake and reset controls untouched in the read-only checkpoint.
   [i915 reset dispatch](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/i915/gt/intel_reset.c#L630-L651)
   · [i915 Haswell forcewake setup](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/i915/intel_uncore.c#L2106-L2109)
4. **Use one future range loan for replacement and restoration.** Once
   a hardware grant exists, snapshot and recheck the original populated
   DWORD under the hold. The current Haswell planner can encode a
   proposed private page and retain the rollback word. A future writer
   needs an owned alias, an ordered Gen7 invalidate and a translation
   witness before any aperture access. A first bind should target one
   page and verify the private observation, then restore and verify the
   exact original word and reader retirement before returning the loan
   or releasing the private backing. i915's Gen6/7 invalidate uses a
   flush-control write and posting read under the uncore lock. This supplies an ordering
   reference. If the hold or rollback becomes uncertain, pin the loan
   and both backings for controlled recovery. [Haswell planner](../kernel/diagnostics/intel_hsw_ggtt.c)
   · [i915 Gen6/7 invalidation](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/i915/gt/intel_ggtt.c#L177-L184)

#### Read-only ownership refusal boot

The v9 Haswell backing profile verifies refusal for slots 24576–24591,
starting at GPU offset `0x06000000` and BAR0+`0x218000`. The preceding
survey observed this region populated with aliases of the inherited
framebuffer. The new boot compares two 16-entry samples, at least 20 ms
apart and within the existing 100 ms window. Pipe A must advance on the
same inherited surface and each temporary read-only alias must retire.
The MMIO reader is limited to those 16 entries. The inherited fence
and slots 4096 and 16385 stay protected. Backing addresses are compared
with the saved image vector and are never dereferenced by the probe.

A verified refusal requires all entries present and both raw samples
matching. It reports how many addresses alias the inherited image, then
records the unavailable range grant, requester hold and awake engine
state and the unverified DMA drain and firmware exclusion. A changed,
non-present or incomplete sample cannot produce a verified refusal.
The host checks the raw vector, hashes, image alias count, frame
progress and both retirements. The profile has no range grant or hardware
control path.

Stage with `--laptop-probe-volume UUID --haswell-backing-capture
--haswell-tilectl --haswell-linux-fences --haswell-ownership-refusal`.
Decode the matched `exit.log` with `tools/hardware_haswell_ownership.py`.

##### Native ownership refusal result

Source `4b8fcf94` / release `a725799216dbd870` saved session
`session-0006615005417a06-00`. Both passes read all sixteen entries
and returned the same raw word, `0x8da00001`, for every entry. All
sixteen decoded addresses matched the first inherited framebuffer page.
Pipe A advanced from frame 1074 to 1076 in 25.836 ms on the inherited
surface. Both temporary aliases retired, with zero hardware writes.

The receipt verified refusal. The range grant, requester hold and awake
engine state were unavailable, and DMA drain and firmware exclusion
remain unverified. Ubuntu returned with the one-shot consumed. The
exit snapshot, installed recovery and offline USB check verified.

#### Read-only engine and requester prerequisites

The Haswell i915 profile lists render, video decode, blitter and video
enhancement engines. Their ring registers require forcewake access.
The i915 Haswell wake path checks the acknowledgement and waits for
GT thread C0 to avoid spurious zero reads. A later SrvrOS engine sample
needs a continuously held awake reference for this exact device and
domain, with the required thread state and a checked release. The
comparison supplies register and access rules for the proposed provider.
[i915 Haswell engine inventory](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/i915/i915_pci.c#L364-L387)
· [i915 ring registers](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/i915/gt/intel_engine_regs.h#L9-L25)
· [i915 forcewake ranges and generation dispatch](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/i915/intel_uncore.c#L2321-L2331)
· [i915 GT thread wait](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/i915/intel_uncore.c#L349-L365)

The v10 Haswell backing profile records two bounded observations while
Pipe A scans the inherited surface. Each endpoint reads the Haswell
forcewake ACK at BAR0+`0x130044` through a temporary alias admitting
only that DWORD. It also reads GT thread and core status through the
existing graphics status page, IGD PCI Command, PMCSR and Advanced
Features status, and CPU0's SMI counter. The endpoints are at least
20 ms apart and both aliases must retire within the 100 ms observation.
The backing capture verifies the inherited fence and surface. The
check skips the protected slots and issues no ring reads, wake requests
or hardware control writes.
[i915 Haswell ACK and GT status definitions](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/i915/gt/intel_gt_regs.h#L1379-L1411)
· [i915 Haswell wake-domain setup](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/i915/intel_uncore.c#L2106-L2109)

A set ACK and sampled thread C0 describe those endpoints. A clear
Transactions Pending bit only covers the sampled PCI capability. A
verified hold needs one live owner and epoch tied to the exact GPU
range, with new submissions inhibited, earlier traffic and translations
retired, and every other requester, including firmware, excluded
through release. Broadwell PR301 is developing that contract for its
own occupied-slot loan while keeping Pipe A live. The Haswell receipt
records `awake_owner=unavailable` and `requester_hold=unverified`
for every combination of raw endpoint values.
[PCI Advanced Features definitions](https://github.com/torvalds/linux/blob/v6.12/include/uapi/linux/pci_regs.h#L331-L340)
· [Air7,2 occupied-slot scope](https://github.com/PaulMDemers/SrvrOS/blob/cb578981/docs/machines/macbookair7-2-current.md)

Stage with `--laptop-probe-volume UUID --haswell-backing-capture
--haswell-tilectl --haswell-linux-fences --haswell-engine-prereqs`.
Decode `exit.log` with `tools/hardware_haswell_engine_prereqs.py`.

#### Native engine and requester observation

The MacBookAir6,1 receipt on source `0220fb23` and release
`5cb53191c13342ba` verified both endpoints in 20.067 ms. Pipe A stayed
active on the inherited surface and advanced from frame 924 to 925.
Both temporary ACK aliases retired. The probe recorded zero hardware
writes, zero ring reads and zero reads of protected slots 4096 and 16385.

Both endpoints recorded ACK `0x00000000`, GT thread status
`0x00030303` and GT core status `0x11800303`. The thread sample did
not show C0. IGD was in D0 with bus mastering enabled and the PCI
Advanced Features Transactions Pending bit clear at both reads. CPU0's
SMI count stayed at 13. Awake ownership was unavailable, and requester
hold, DMA drain and firmware exclusion remain unverified.

Ubuntu returned with the one-shot consumed. The exit snapshot, installed
recovery and offline USB check verified.

#### Bounded forcewake acquire and release

The v11 isolated Air6,1 recipe exercises one kernel render forcewake
request. The exact device, inherited backing, fence and Pipe A route
must qualify before the request. The probe starts with an all-clear
ACK at BAR0+`0x130044`. Only the kernel request bit at BAR0+`0xa188`
is writable through a separate supervisor cache-disabled alias. The
probe writes `0x00010001` to acquire and `0x00010000` to release.
Other requests, engine registers, and GGTT slots 4096 and 16385 are
outside the probe. The ACK alias stays read-only.
[i915 Haswell wake domain](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/i915/intel_uncore.c#L2106-L2109)
· [i915 masked request and release](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/i915/intel_uncore.c#L117-L119)

The ACK polls each have a 10 ms budget. The test checks the GT thread
status bits for C0 within 5 ms of ACK, checks the original display
route under the request, and reads ACK again before clearing.
It requires at most 20 ms from request to the clear attempt. After any
issued request it attempts one clear even on acquisition, clock or
display failure. If release is uncertain, both aliases stay reserved
until reboot. Success requires clear ACK, verified retirement of both
aliases and Pipe A frame progress after a 20 ms post-release gap,
all inside the existing 100 ms window. This verifies the transient
kernel request. Requester hold, DMA drain and firmware exclusion
require separate evidence.

Stage with `--laptop-probe-volume UUID --haswell-backing-capture
--haswell-tilectl --haswell-linux-fences --haswell-forcewake`. The
unattended profile saves the result to the USB workspace and returns
to Ubuntu. Decode the exit snapshot with
`tools/hardware_haswell_forcewake.py`.

#### Native forcewake result

The MacBookAir6,1 receipt verified the kernel forcewake cycle on source
`d8f8ec68`, release `d0683f5c9453e017`. ACK read `0` before the
request, set to `1` in 55 µs and stayed set across the GT thread
read. The thread status was `0xc0000000`, with the low three C0
status bits clear 4 µs after ACK. ACK returned to `0` in 4 µs
after the clear attempt.

Pipe A stayed on the inherited framebuffer and advanced from frame 924
to 926. Both aliases retired and the full observation took 21.211 ms.
The receipt recorded two masked stores, zero engine-ring reads and zero
reads of protected slots 4096 and 16385. The exit snapshot, installed
recovery and offline USB check verified after Ubuntu returned with the
one-shot consumed. Requester hold, DMA drain and firmware exclusion
remain unverified.

#### Engine idle and requester status under forcewake

The v12 Air6,1 recipe reuses the native-tested forcewake cycle. Before
asserting the kernel bit it prepares four read-only aliases for render,
video decode, blitter and video enhancement. Two passes sample only
ring HEAD, TAIL, CTL, MI_MODE and ACTHD. Each pass checks ACK and GT
thread C0 before and after its reads. The first pass and the second
pass are separated by at least 250 µs, with both inside a 4 ms
sampling budget and the existing 20 ms request-to-clear limit.
[Haswell engine inventory](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/i915/i915_pci.c#L364-L386)
· [i915 ring-idle predicates](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/i915/gt/intel_engine_cs.c#L1736-L1757)

The decoder reports an engine idle at the samples when all five words
match across the passes, masked HEAD and TAIL agree, the ring is free
of wait flags and MI_MODE reports idle. It retains changed, running,
and unavailable samples for diagnosis. Both passes also record PCI
Command, PMCSR, PCIe Device Status and Advanced Features status where
present for IGD and display HDA, plus CPU0's SMI count. Pending,
clear, changed configuration and unavailable indications are reported
per requester. Clear status or idle rings provide evidence at the
sampled endpoints. A requester drain still needs proof of submission
exclusion, completion of earlier transactions and translations, and
firmware exclusion.

The only hardware stores are the masked forcewake acquire and clear.
On release failure all aliases remain reserved until reboot. A
qualified receipt verifies release, retirement of all six aliases and
Pipe A frame progress on the same inherited surface within 100 ms.
Slots 4096 and 16385 stay protected.

Stage with `--laptop-probe-volume UUID --haswell-backing-capture
--haswell-tilectl --haswell-linux-fences --haswell-engine-drain`.
The unattended profile saves the result to USB and returns to Ubuntu.
Decode the exit snapshot with `tools/hardware_haswell_forcewake.py`.

#### Native held-engine result

On source `b9121084` and release `f53f55d9ba361ef2`, the first pass
completed in 46 µs with ACK set and GT thread C0 at both ends. All
four rings reported MI_MODE idle and matching masked HEAD and TAIL.
Render, video decode and video enhancement had disabled rings. The
enabled blitter reported HEAD, TAIL and ACTHD at `0x970`. IGD
Advanced Features Transactions Pending and display HDA PCIe
Transactions Pending were clear in this pass, with PCI bus mastering
enabled for both devices. CPU0's SMI count was 13.

The next recorded clock was 10.688 ms after the first pass ended.
The 4 ms sampling budget expired before the second pass began.
The receipt has the initial Pipe A frame 927 and no closing frame
sample. Two-pass engine idle and requester status, Pipe A continuity
across the trial, requester drain and firmware exclusion remain
unverified. The cause of the clock gap is unconfirmed.

Forcewake ACK cleared 5 µs after the release attempt. All six aliases
retired, and the receipt recorded zero reads of protected slots 4096
and 16385. The exit snapshot, installed recovery and offline USB check
verified after Ubuntu returned with the one-shot consumed.

#### Held-engine timing retry

The first pass took 46 µs. The failure landed in the wait between
passes, where the loop only polls the ACPI PM clock. The 10.688 ms
gap is consistent with the native 100 Hz LAPIC tick dispatching
other work. The original receipt has no interrupt or SMI bracket
across the gap, so its cause remains unconfirmed.

The retry saves CPU0's interrupt flag and masks local maskable
interrupts for the two samples and inter-pass wait. It restores
the prior flag before forcewake release, alias retirement and log
writes, including after a sampling fault. The 250 µs minimum gap,
4 ms sampling budget, 20 ms hold bound and 100 ms full window still
use the ACPI PM clock. The timing receipt records timer ticks,
scheduler preemptions, CPU0 SMI counts, the longest clock gap and
the stage and reason the sampler stopped.

The host fixture delivers a pending timer interruption as soon as
the prior interrupt flag is restored. Both passes finish before
delivery. A separate injected 10.688 ms elapsed gap while interrupts
are masked still stops before pass two and runs verified release.

The native retry on `69837e0d` / `0e13ef71a2ab8dad` verified both
passes in 335 µs against the 4 ms budget. The passes took 46 and 37 µs,
with 251 µs between them. CPU0's timer ticks stayed at 67, preemptions
at 33 and SMI count at 13. The largest clock gap was 11 µs during
pass one. The earlier timing failure's cause remains unconfirmed.

ACK was set and GT thread C0 was observed at both ends of each pass.
All four engines reported idle at both samples. IGD Advanced Features
and display HDA PCIe Transactions Pending were clear at both samples,
with bus mastering enabled for both devices. Requester drain and
firmware exclusion remain unverified.

Pipe A advanced from frame 925 to 926 on the inherited framebuffer.
ACK cleared and all six aliases retired within the 20.472 ms overall
trial. The protected slots were untouched. The exit snapshot, installed
recovery and offline USB check verified after Ubuntu returned.

#### Requester drain and firmware handoff audit

The native held-engine result supplies idle ring snapshots and clear
pending bits. The next proof needs one owner for the exact device,
range and boot epoch. The owner must block new SrvrOS engine
submissions, account for display HDA and remaining readers, and
hold the inherited Pipe A surface, fence and fetch padding for the
whole interval. That hold must survive the completion checks and
retirement. Air7,2 PR301's separate ownership gate also reports an
explicit firmware transfer as its first unmet prerequisite.
[Air7,2 ownership gate status](https://github.com/PaulMDemers/SrvrOS/pull/301)

The previously observed graphics DRHD0 advertises read and write
drain support. On a platform where the owner controls the active
remapper, the local drain proof must identify the requester scope,
invalidate applicable translations, and verify completion of
the requested read/write drain. VT-d completion covers the
specified memory traffic. Endpoint-cached translations, GT
translation and prefetch state, peer traffic and display-reader
retirement require their own checks. The earlier Haswell DRHD0
observations showed translation disabled. This audit uses the
existing state and issues no remapper commands.
[Intel VT-d, section 6.5.4](https://cdrdv2-public.intel.com/831418/vt-directed-io-spec.pdf)

The v13 boot audit pairs both engine and PCI requester samples
with Lynx Point-LP SMI routing observations. It verifies the
LPC bridge identity, PCI PMBASE and ACPI decode against the
calibrated FADT timer at `0x1808`, then reads `GEN_PMCON_1` and the
PM I/O `SMI_EN` and `SMI_STS` words. The receipt records global
SMI enable and its lock at each valid endpoint, alongside the
existing CPU0 SMI count. An enabled route documents that source
of firmware entry even when the count is steady. A disabled
route describes the sampled PCH setting. A maintained firmware
transfer or hardware exclusion covering all relevant agents is
still required. UEFI boot-services exit leaves runtime firmware
interfaces available.
[Intel 8 Series PCH datasheet, sections 12.1 and 12.8](https://www.intel.com/content/dam/www/public/us/en/documents/datasheets/8-series-chipset-pch-datasheet.pdf)
· [UEFI runtime services](https://uefi.org/specs/UEFI/2.11/08_Services_Runtime_Services.html)

SMI enables, locks and status are read only. The only hardware
stores are the two previously qualified masked forcewake stores.
The existing 4 ms sample, 20 ms hold and 100 ms full limits
apply. Pipe A stays on the inherited surface and the probe skips
slots 4096 and 16385. The audit reports requester drain and
firmware exclusion as unverified.

Stage with `--laptop-probe-volume UUID --haswell-backing-capture
--haswell-tilectl --haswell-linux-fences --haswell-exclusion-audit`.
The trial saves its receipt to USB and returns to Ubuntu. Decode
the matched `exit.log` with `tools/hardware_haswell_forcewake.py`.

##### Native requester and SMI observations

The v13 audit on `6ed8f878` / `39155cff051f9264` completed both passes
in 354 µs. Both PCH samples read `GEN_PMCON_1=0x1ae4`,
`SMI_EN=0x33` and `SMI_STS=0x100`. Global SMI delivery was enabled
and its lock bit was clear at both samples. CPU0's SMI count stayed
at 13 across the sampling window.

All four engines reported idle. IGD Advanced Features and display
HDA PCIe Transactions Pending were clear at both samples. Both
devices had bus mastering enabled. Requester drain and firmware
exclusion remain unverified.

Pipe A advanced from frame 918 to 919 on the inherited framebuffer.
Forcewake released, all six aliases retired, and the protected slots
4096 and 16385 stayed untouched. The exit snapshot, installed recovery
and offline USB check verified after Ubuntu returned.

#### Maintained requester hold and firmware handoff

The next admission boundary needs a single owner for IGD, display HDA,
the exact proposed GGTT range and the boot epoch. The owner pins
Pipe A's inherited surface and any fetch padding, closes admission
to new command and copy work, and waits for work already admitted
to retire. It must also account for display HDA and any remaining
readers. Completion evidence must cover outstanding requests and
translations for the range, with admission kept closed until the
operation and rollback state are retired. The Air6,1 endpoint
receipts leave IGD and display HDA bus mastering enabled. A scoped
hold that keeps the inherited scanout live needs its own native
qualification before any range grant.
[Intel VT-d drain scope](https://cdrdv2-public.intel.com/831418/vt-directed-io-spec.pdf)

Firmware handoff needs an independently verified transfer for the
same device, range and epoch. A provider must cover firmware and
SMM readers and writers for the life of the requester hold and
provide a checked release. An instrumented firmware implementation
with a reviewed transfer contract is one way to establish that
evidence. Air7,2 PR301's range work also keeps its firmware-transfer
prerequisite separate. The original Apple firmware on this Air6,1
has no validated transfer provider in SrvrOS. Boot-services exit
ends boot services and leaves runtime firmware interfaces available.
[Air7,2 ownership work](https://github.com/PaulMDemers/SrvrOS/pull/301)
· [UEFI runtime services](https://uefi.org/specs/UEFI/2.11/08_Services_Runtime_Services.html)

The v14 boot audit records IGD's ASLS pointer and SWSCI
configuration in both held-engine passes, alongside the validated
SMI route and requester observations. It classifies the nominal
8 KiB OpRegion extent from the boot memory map and checks both
PCI values again in each pass. The receipt records whether the
pointer and SCI-select or trigger bits were stable and whether a
single memory descriptor covered the extent. The OpRegion supplies
a firmware-driver communication interface. A live pointer and stable
configuration describe its availability. The recipe maps and reads
no OpRegion payload, sends no firmware message, and grants no
requester hold or firmware handoff.
[i915 ASLS and SWSCI definitions](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/i915/intel_pci_config.h#L94-L99)
· [i915 OpRegion discovery](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/i915/display/intel_opregion.c#L808-L880)

Both protected GGTT slots and the inherited framebuffer stay outside
any change. The established forcewake acquire and clear are the only
hardware writes, with Pipe A continuity and the 4 ms, 20 ms and
100 ms limits verified as before. Stage with
`--laptop-probe-volume UUID --haswell-backing-capture --haswell-tilectl
--haswell-linux-fences --haswell-handoff-audit`. Collect the matched
`exit.log` and decode it with `tools/hardware_haswell_forcewake.py`.

#### Native OpRegion and requester observations

Air6,1 release `5e395aeb45b7ba0a` from source `35e76b8b` completed
both passes in 364 µs in session `session-00066153863f2898-00`.
Both samples recorded stable `ASLS=0x8cd18190`, with the nominal
8 KiB extent covered by one ACPI NVS descriptor. `SWSCI=0x8000`
selected SCI with the trigger clear. The audit accessed only the
PCI configuration and boot memory-map metadata for these observations.

All four engines reported idle. IGD Advanced Features and display
HDA PCIe Transactions Pending were clear at both samples with bus
mastering enabled. PCH global SMI remained enabled with the lock
clear. The sampled CPU0 SMI count stayed at 13. These observations
leave the maintained requester hold and firmware handoff unavailable.

Pipe A advanced from frame 918 to 920 on the inherited surface.
The probe left slots 4096 and 16385 untouched. Forcewake ACK cleared
in 4 µs after release and all six temporary aliases retired. The
installed release, final snapshot, archived replay, installed recovery
and offline USB check verified after the one-shot returned to Ubuntu.

#### Requester admission hold prototype

The isolated v15 boot binds one software owner to the exact IGD and display
HDA functions and populated GGTT slots 24576–24591. The owner exists before
the first admission check and stays active through both bounded read-only
passes and verified alias retirement. The probe checks admission again after
retirement, while the hold is still active. Both checks refuse authority
because the Air6,1 has no verified firmware handoff provider. Retirement
failure retains the guard until reset. Reentry and out-of-range mappings
remain blocked.

The inherited Pipe A route and surface stay live. Both passes must preserve
the populated words, verify a frame advance and finish under the existing
100 ms limit. The guard covers SrvrOS diagnostic admission. Hardware drain
and firmware exclusion still need independent evidence. The profile issues
zero GPU or PCI configuration stores and leaves slots 4096 and 16385
untouched. It saves a receipt and returns to Ubuntu automatically.

Stage using `--laptop-probe-volume UUID --haswell-backing-capture
--haswell-tilectl --haswell-linux-fences --haswell-requester-hold`. Collect
the matching `exit.log` and decode it with `tools/hardware_haswell_ownership.py`.
Require a verified refusal, two retirement proofs, positive Pipe A frame
advance, and two admission refusals bracketing the reads. The receipt must
show `firmware_handoff=unavailable`, `hardware_hold=unverified` and no authority.

#### Native requester admission hold result

Air6,1 release `43a82a6c8897b493` from source `b65bfd4c` completed in
session `session-000661587e4511c3-00`. The boot-local guard refused GGTT
ownership before the first pass and again after the second alias retired.
Both passes read the same 16 populated entries in slots 24576–24591.
All 16 aliased the first page of the inherited framebuffer. Each pass
retired its temporary mapping, and the guard retired after 21.782 ms.

Pipe A stayed on the inherited surface and advanced from frame 920 to
921. The probe left slots 4096 and 16385 untouched and issued zero GPU
or PCI configuration stores. Firmware handoff remained unavailable and
the hardware requester hold unverified. The installed release, final
snapshot, archived replay, recovery and offline USB check verified after
the one-shot returned to Ubuntu.

#### Reset-free requester drain audit

Haswell documents a per-engine parser-stop and synchronizing-flush sequence.
`MI_MODE` exposes the parser's Stop Ring and Ring Idle bits. `INSTPM`
exposes the synchronizing-flush request and engine-specific controls. The
render memory-sync control is bit 8, while the other three use bit 6.
The blitter's bit 9 is reserved, and its `MI_MODE` bypass bit can suppress
writes associated with a flush. Treat the Intel video-decode programming
note that names the blitter mode register as ambiguous; require a checked
video engine sequence before attempting that request. The command stream
reference also describes engine-local sync status and hardware status
page writes. A future trial needs fresh completion evidence with a known
status destination. An idle parser and a clear request bit can both exist
before a request has ever been issued.
[Haswell register reference, pp. 40–41, 49–51, 302–303, 309–310, 393–394, 399–400 and 425–433](https://cdrdv2-public.intel.com/690873/intel-gfx-prm-osrc-hsw-commandreference-registers_0.pdf)
· [Haswell command stream reference](https://cdrdv2-public.intel.com/690970/intel-gfx-prm-osrc-hsw-command-stream-programming_1.pdf)

The Air7,2 Broadwell verifier binds a maintained traffic block to fresh
engine and L3 acknowledgements. Haswell needs its own equivalent authority
and completion scope. The Haswell per-engine controls leave shared-cache
completion, translations, display fetches, display HDA and firmware outside
their proof. i915 also invalidates GGTT translations through a separate
register operation. Before any active experiment, bind command ownership,
firmware exclusion, the inherited Pipe A backing and the status destinations
for the whole hold. Then qualify an engine stop, fresh completion and release
without relying on old completion status or altering a live scanout entry.
[Air7,2 ownership work](https://github.com/PaulMDemers/SrvrOS/pull/301)
· [i915 GGTT invalidation](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/i915/gt/intel_ggtt.c#L2446-L2460)

The isolated v16 audit reads the four Haswell `INSTPM` DWORDs in each of
the two held-engine samples. The decoder binds them to `MI_MODE` and
reports Stop Ring, Ring Idle, Sync Flush Enable and the blitter bypass
bit. All-ones observations remain unavailable. The inherited PCI and
OpRegion evidence stays in the same bracket. Only the previously qualified
masked forcewake acquire and clear stores run. Pipe A continues scanning
and the test keeps slots 4096 and 16385 untouched. The 4 ms sample, 20 ms
hold and 100 ms full limits carry forward. The receipt grants no requester
drain or GGTT authority.

Stage using `--laptop-probe-volume UUID --haswell-backing-capture
--haswell-tilectl --haswell-linux-fences --haswell-reset-free-audit`.
The probe saves its receipt and returns to Ubuntu. Decode the matching
`exit.log` with `tools/hardware_haswell_forcewake.py`.

##### Native reset-free audit result

Air6,1 release `a71fe4aaa95f6592` from source `05931e32` completed both
held-engine samples in 374 µs in session `session-000661598206ec1a-00`.
`INSTPM` read `0x6080` on render and `0` on video decode, blitter and
video enhancement at both endpoints. All four `MI_MODE` values were
`0x200`. The rings reported idle, Stop Ring and Sync Flush Enable were
clear, and the blitter bypass bit was clear. Both requester pending
indications were clear at the samples. Requester drain remains unverified
and firmware handoff unavailable.

Pipe A advanced from frame 920 to 921 on the inherited framebuffer.
The probe left slots 4096 and 16385 untouched and issued no ring-stop,
flush, or GPU reset requests. Forcewake ACK cleared in 8 µs after release,
and all six aliases retired. The installed image, exit snapshot, archived
replay, recovery and offline USB check verified after Ubuntu returned.

#### Reset-free blitter hold prototype

The prototype exercises the blitter only. An eventual native provider must
hold a live ticket for the exact device and boot epoch, keep the original
Pipe A surface and status destination pinned, and exclude firmware and prior
or competing commands and their delayed completions. A ticket must remain
valid through the final reopen read. The verifier checks this contract at
the operation and sample boundaries.

The verifier requires an idle, open parser with fence-write bypass disabled
and both the flush request and sync completion clear. It stops the parser
and checks the clear baseline again with Stop Ring and Ring Idle asserted.
It then issues one modeled sync flush. The request must clear and the
blitter sync completion bit must become set under the same ticket. An
uncertain operation, lost ticket, stale completion or deadline after stop
retains ownership. A verified completion permits one reopen and a final
read confirming Stop Ring is clear. The whole verifier uses a 4 ms and
65,536-sample bound. It has no reset, GGTT store, or range-grant operation.
[Haswell command stream reference, blitter Sync Status](https://cdrdv2-public.intel.com/690970/intel-gfx-prm-osrc-hsw-command-stream-programming_1.pdf#page=25)

The isolated v17 native boot runs the validated v16 observations and checks
the same verifier's admission. The current Air6,1 firmware and completion
destination lack a verified native provider. The receipt requires refusal
with zero stop, flush and reopen attempts and no completion claimed. The
only hardware stores are the qualified masked forcewake acquire and clear.
Pipe A stays on the inherited surface and slots 4096 and 16385 stay outside
the probe. This stages native refusal while the host fixture exercises the
modeled hold, fresh completion, and verified reopen.

Stage using `--laptop-probe-volume UUID --haswell-backing-capture
--haswell-tilectl --haswell-linux-fences --haswell-engine-hold`. Decode the
matching `exit.log` with `tools/hardware_haswell_forcewake.py`.

##### Native blitter hold refusal

Air6,1 release `b1fc397952af8f7a` from source `3efdf3fd` completed in
session `session-0006615a20659429-00`. Both held-engine samples completed
in 375 µs with all eight `INSTPM` reads. Admission returned
`state=refused reason=no-provider` with zero polls and zero ring-stop,
flush or reopen attempts. Active completion and requester drain remain
unverified.

Pipe A advanced from frame 921 to 923 on the inherited framebuffer. The
probe left GGTT slots 4096 and 16385 untouched. Forcewake ACK cleared in
8 µs after release and all six aliases retired. The installed image, exit
snapshot, archived replay, recovery and offline USB check verified after
the one-shot returned to Ubuntu.

#### Native blitter completion provider audit

Haswell uses the Gen7 blitter status page address register at `0x4280`.
i915 programs it with a pinned GGTT status-page address. Intel documents
blitter Sync Status at bit 24 and requires the corresponding HWSTAM and
IMR bits to permit hardware status-page writes. This makes the inherited
address and masks useful evidence for selecting a completion source. The
address can name a protected or inherited slot, and a zero register is
ambiguous. A permissive mask still leaves the destination, DMA mapping and
prior completion state to be proven.
[i915 Gen7 register definitions](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/i915/gt/intel_gt_regs.h#L2711-L2738)
· [i915 status-page setup](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/i915/gt/intel_ring_submission.c#L2283-L2398)
· [Haswell blitter interrupt definition](https://cdrdv2-public.intel.com/690970/intel-gfx-prm-osrc-hsw-command-stream-programming_1.pdf#page=25)
· [Haswell register reference](https://cdrdv2-public.intel.com/690873/intel-gfx-prm-osrc-hsw-commandreference-registers_0.pdf#page=424)

A future provider needs enforceable exclusion of firmware and competing
blitter commands, ownership of the exact completion page and translation,
and a way to establish a fresh, unambiguous completion with the same ticket.
It must keep Pipe A's framebuffer pinned and independently verify restoration
of the owned completion route. The original Apple boot path has no verified
handoff for those rights. The independent Broadwell work cannot issue a
Haswell ticket. [Air7,2 ownership work](https://github.com/PaulMDemers/SrvrOS/pull/301)

The isolated v18 boot records the blitter PGA, HWSTAM and IMR in both held
passes and retires the extra read-only PGA register alias. The verifier
classifies the raw address against the inherited image, fence and protected
slots without reading its GGTT entry or mapping the status page. It preserves
the raw masks, including all-ones values. The same native engine hold refusal
remains required. The only stores are the established forcewake acquire and
clear. Pipe A stays active, slots 4096 and 16385 stay untouched, and the 4 ms,
20 ms and 100 ms bounds carry forward.

Stage using `--laptop-probe-volume UUID --haswell-backing-capture
--haswell-tilectl --haswell-linux-fences --haswell-blitter-provider`. Decode
the matching `exit.log` with `tools/hardware_haswell_forcewake.py`.

##### Native blitter completion route result

Air6,1 release `251b2757a56b7e32` from source `c92d62fb` completed in
session `session-0006615a8e4ed6d5-00`. Both samples in 383 µs read `PGA=0`
and `HWSTAM=IMR=0xffffffff`, with blitter Sync Status masked. The zero
register leaves the status page unqualified. The probe did six routing
register reads and left all status-page contents and settings untouched.
The engine hold refused admission with zero ring-stop, flush or reopen
attempts. Native completion-page ownership and firmware exclusion remain
unverified.

Pipe A advanced from frame 922 to 923 on the inherited framebuffer.
Slots 4096 and 16385 stayed untouched. Forcewake ACK cleared in 4 µs
after release and all seven aliases retired. The installed release, exit
snapshot, archived replay, recovery and offline USB check verified after
the one-shot returned to Ubuntu.

#### Owned blitter completion page prototype

The host fixture models a vacant single-slot lease with a pinned private
page. The firmware exclusion ticket must cover the exact device, boot
epoch, slot, DMA address and inherited Pipe A pin. It must exclude
competing firmware and blitter commands for the full transaction. The
verifier checks the ticket before any read or page initialization and
around each hardware-facing operation. A protected or inherited slot, an
occupied entry, a nonzero original PGA or either open mask refuses binding.

The fixture zeros and verifies the private page, publishes its GGTT
entry, verifies translation visibility and selects it with the blitter
PGA. HWSTAM and IMR stay fully masked. Cleanup restores the original
PGA first, requires reader retirement, then restores and verifies the
original GGTT word. Once publication may have started, an unverified
result retains the page, slot and provider ticket. The prototype uses a
4 ms bound and exercises neither engine commands nor active flush
completion. [i915 status-page setup](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/i915/gt/intel_ring_submission.c#L2283-L2398)

The isolated v19 native test repeats the v18 register survey and exercises
the same admission check. Apple firmware still supplies no verified
exclusion ticket. The expected receipt is `firmware-exclusion` refusal
with zero page initialization, PTE writes and PGA writes. Only the
qualified forcewake acquire and clear stores run. Pipe A stays active,
slots 4096 and 16385 stay untouched and the existing sampling bounds apply.

Stage with `--laptop-probe-volume UUID --haswell-backing-capture
--haswell-tilectl --haswell-linux-fences --haswell-completion-page`.
Decode the matching `exit.log` with `tools/hardware_haswell_forcewake.py`.

##### Native completion-page refusal

Air6,1 release `17050d730eeb277b` from source `412036c5` completed in
session `session-0006615abd378f43-00`. The firmware exclusion gate returned
`state=refused reason=firmware-exclusion` with zero page initialization,
PTE writes or PGA writes attempted. Engine-hold admission also refused
with zero ring commands. The two read-only samples completed in 382 µs
and again observed `PGA=0` and both masks all ones. Native page binding
and active flush completion remain unverified.

Pipe A advanced from frame 922 to 923 on the inherited framebuffer.
Slots 4096 and 16385 stayed untouched. Forcewake ACK cleared in 3 µs
after release and all seven aliases retired. The installed release, exit
snapshot, archived replay, recovery and offline USB check verified after
the one-shot returned to Ubuntu.

After the private bind, qualify complete pinned scanout buffers, confirm
synchronous primary-plane latch at vblank and independently retire readers
before reusing the old front buffer. CPU rendering can supply the first two
surfaces. Keep the inherited framebuffer as the fallback through physical
validation.

#### EFI firmware exclusion investigation

The Air7,2 probe in PR301 inventories the active GOP, PCI I/O driver bindings
and private EFI protocols. Its backlight, connector and panel AUX findings
describe boot firmware display services. They supply no agreement to stop
firmware submissions or hardware memory access after ExitBootServices.
EFI's protocol database describes Boot Services relationships. The UEFI PI
specification defines MM/SMM separately, including ExitBootServices
notification. A successful ExitBootServices, an empty agent list or the
presence of a private GUID therefore carries no exclusion authority.

The Air6,1 v20 release runs `HSWFW.EFI` in GRUB before the exact v19
completion-page kernel profile. It accepts PCI `0000:00:02.0` with
`8086:0a26` revision 09 and `106b:011a`. It records the controller's protocol
GUIDs, driver and child-controller opens, related firmware file GUIDs, and
inherited 1366×768 GOPs in the GPU aperture. Handle IDs are local to the
receipt. The probe gets standard EFI interfaces and inspects installed
protocols. The GPU participates through PCI configuration reads and reported
GOP state. There are no private method calls, mode switches, disconnects,
blits, MMIO accesses or GGTT accesses in the EFI application. The existing
post-ExitBootServices capture checks Pipe A and refuses completion-page
writes at the firmware exclusion gate.

The app requires a fresh, fixed 4 KiB `HSW-EFI.LOG` on its EFI partition.
The launch record binds the seed to a release and nonce. The app leaves a
checksummed inventory, an explicit unavailable result or a foreign-platform
result. A seed error stops the audit entry before Limine. Ubuntu and the
previous SrvrOS entry take their ordinary paths. The inventory can identify
a provider for further investigation. Completion-page ownership still
requires an explicit, maintained guarantee covering both boot firmware and
post-exit SMM access for the entire ownership interval.

[UEFI handle database and protocol services](https://github.com/tianocore-docs/edk2-UefiDriverWritersGuide/blob/main/5_uefi_services/51_services_that_uefi_drivers_commonly_use/513_handle_database_and_protocol_services.md) ·
[UEFI PI MM protocols](https://uefi.org/specs/PI/1.8/V4_MM_Protocols.html) ·
[Air7,2 PR301](https://github.com/PaulMDemers/SrvrOS/pull/301)

##### Native EFI inventory return

Release `56533ca280a0e284` from `c251321d` saved its 4 KiB EFI receipt.
The recorded release, nonce and CRC32 matched. The body was exactly
`unavailable ` followed by a newline. The strict decoder refused the empty
reason. The EFI executable reached its failure receipt writer, and the
failed inventory phase and firmware provider remain unknown. Before the
next probe, persist a stable phase and error code from the EFI producer
and exercise the unavailable path in the exact boot image.

SrvrOS completed session `session-0006615c8c67a7c1-00`. Pipe A advanced
from frame 924 to 925 with the inherited framebuffer. The kernel reported
zero protected-slot reads, zero engine-hold attempts and a firmware
exclusion refusal with zero CPU-page initialization, GGTT PTE or status-page
address writes. Forcewake ACK cleared in 4 µs and all seven aliases retired.
Ubuntu returned with its GRUB one-shot consumed. Recovery, offline exFAT
and replayed kernel snapshots verified. Firmware exclusion is still open.

##### EFI failure receipt retry

The v21 EFI helper writes a v2 receipt with `unavailable PP CC SSSSSSSSSSSSSSSS`
on failure. `PP` names the operation that failed, from PCI enumeration and
identity through GOP mode and protocol open records. `CC` enumerates service
failure, missing interface, limit, duplicate, invalid field and full receipt
as codes `01` through `06`. The final field contains the raw EFI status for
service failures and zero for local checks. Fields are fixed-width hexadecimal
and covered by the existing CRC32. The receipt retains its 4 KiB cap and
requires a seed bound to the release and nonce. V1 remains readable for
archived trials. OVMF uses a separate failure fixture to drive the production
writer through GRUB with `LocateHandleBuffer` returning `EFI_DEVICE_ERROR`.
The native release contains the original inventory with the new failure
reporting and the same completion-page kernel gate.

###### Native EFI failure receipt result

Release `39691bdf58e61531` from `99f70097` produced a valid v2 receipt
with the matching release, nonce and CRC32. The raw failure row was
`unavailable 0a 06 0000000000000000`. The writer classified the protocol
inventory failure as `receipt-full`. EFI returned the diagnostic to
GRUB and proceeded to SrvrOS. The producer discarded the partial rows, so
the protocol set, provider identity and required encoded size are unknown.
The 4 KiB limit and firmware exclusion gate still apply.

The matching kernel session `session-0006615d388b171d-00` completed and
replayed from archive. Pipe A advanced from frame 924 to 925, and GGTT
slots 4096 and 16385 stayed untouched. All seven forcewake, engine and
status-routing aliases retired. Forcewake ACK cleared in 4 µs. The kernel
recorded zero engine-hold attempts and zero CPU-page initialization,
PTE or PGA writes. Ubuntu returned with its one-shot consumed, and the
installed recovery and offline exFAT checks verified.

##### Compact EFI inventory receipt

The v22 boot profile uses a v3 receipt. A little-endian length precedes the
binary records, and CRC32 covers the length and records. A GUID dictionary
stores each 16-byte identifier once in EFI byte order. One-byte references
carry the GUIDs for each handle, driver relationship and firmware image.
The decoder restores those fields and applies the existing inventory checks.
It verifies the trial seed, length, checksum, zero padding, GUID references
and completion before using the records. Archived v1 and v2 receipts remain
readable.

The entire receipt still occupies one 4 KiB file. The OVMF dense fixture
checks 24 handles, 672 protocol entries, 64 opens, one GOP mode and two
driver image GUIDs after decoding the production encoder's output. Data that
exceeds capacity still produces a failure code and discards the partial rows.
Native capacity remains to be verified against the laptop's full inventory.
The v19 kernel gate still requires independent firmware exclusion before
completion-page writes.

###### Native compact EFI inventory result

Release `7e0ce52e93800cf5` from `f622e620` completed the native v3 receipt
in 634 of 4,096 bytes with the expected release, nonce and CRC32. It captured
11 handles, 32 protocol entries (18 distinct GUIDs), eight driver opens,
two GOP handles and two firmware image GUIDs. The two GOPs described the
same framebuffer at `0xa0000000` with a 1,408-pixel stride. Reconstructing
these specific rows in v2 text would take 2,200 bytes. The earlier v21
receipt discarded its rows, leaving its actual attempted size unknown.

CoreEG2's file GUID `4ddeafa4-f480-4b9d-889b-1e3ae6605bd6` had a BY_DRIVER
open on private protocol `53cfeb0d-9b9e-4d0a-90b6-024a79906a58`, matching
the relationship observed on Air7,2. The other firmware driver had a
BY_DRIVER open on PCI I/O and six BY_CHILD_CONTROLLER opens on the private
protocol. These pre-exit observations carry no SMM exclusion authority.
[Air7,2 PR301](https://github.com/PaulMDemers/SrvrOS/pull/301)

The paired kernel session `session-0006615d90481b3a-00` verified on replay.
Pipe A advanced from frame 806 to 808 and both protected slots stayed
untouched. All seven diagnostic aliases retired and forcewake ACK cleared
in 4 µs. Completion-page admission refused at the firmware exclusion gate
with zero page initialization, PTE or PGA writes. Ubuntu returned with its
one-shot consumed, and the installed recovery and offline exFAT checks passed.

##### CoreEG2 handoff investigation

The Air6,1 active private-protocol relationship matches the CoreEG2 file GUID
seen on Air7,2. PR301's Air7,2 image review found that the binding's Stop path
ignores its child list and tears down the controller, including GOP and gamma
interfaces. The shared file GUID identifies a role. The Air6,1 needs its own
image and live binding to establish whether the implementation is the same.
UEFI exclusive opens can invoke `DisconnectController`, and Boot Services
termination leaves MM/SMM as a separate firmware environment. The handoff
would require a maintained exclusion for that environment and the associated
requesters. [Air7,2 PR301](https://github.com/PaulMDemers/SrvrOS/pull/301) ·
[UEFI Boot Services](https://uefi.org/specs/UEFI/2.10_A/07_Services_Boot_Services.html) ·
[PI MM protocols](https://uefi.org/specs/PI/1.8/V4_MM_Protocols.html)

The v23 read-only trial binds the CoreEG2 firmware file GUID to the live
BY_DRIVER open on the private graphics protocol. The v4 receipt adds the
agent ordinal, binding version, loaded-image size, firmware memory types
and the image-relative Supported, Start and Stop addresses. The addresses
are recorded only when all three belong to the identified loaded image.
Missing or ambiguous metadata stays explicitly unavailable. The receipt
retains the 4 KiB bound and records observations without invoking the
callbacks, disconnecting the driver or accessing a protected GGTT slot.

Before installing the trial, the launcher saves this unit's exact 8 MiB
BIOS through Ubuntu's `/dev/mtd0ro`. It checks the model and MTD geometry
and binds a private local archive to the run by SHA-256. The kernel repeats
the inherited Pipe A and zero-write completion-page checks. The live
binding and local firmware image will support an offline comparison of
the Haswell Stop path. Firmware exclusion remains unverified.

###### Native CoreEG2 binding and Stop result

Release `22883ee45dc108f0` from `583008a0` completed its v4 receipt in 659
bytes. The live CoreEG2 BY_DRIVER agent was handle 11 with binding version
`0x10`, image size `0x92e0`, and Boot Services code/data types. The private
8 MiB BIOS snapshot from firmware `122.0.0.0.0` matched its launch hash.
UEFIExtract A76 located the CoreEG2 firmware file by GUID and extracted
its x64 EFI boot-service driver. The PE image size and the unique relocated
binding table matched the live Supported, Start and Stop offsets of
`0x43a4`, `0x43e0` and `0x4421`. [UEFIExtract A76](https://github.com/LongSoft/UEFITool/releases/tag/A76)

Offline inspection shows that Stop uses the controller handle and ignores
the child count and child buffer. It jumps to `0x1036`, whose teardown
closes the private graphics protocol and visits both child lists. The
framebuffer branch reaches the gamma and GOP uninstall calls. This Stop
path is unsuitable for retaining EFI graphics ownership while preserving
the inherited display. It supplies no maintained requester or SMM
exclusion. The trial left the binding attached and invoked none of its
callbacks. [UEFI Driver Binding ABI](https://raw.githubusercontent.com/tianocore/edk2/master/MdePkg/Include/Protocol/DriverBinding.h)

The kernel session `session-0006615dc66721c9-00` verified on replay. Pipe A
advanced from frame 926 to 927, slots 4096 and 16385 stayed untouched, and
all seven diagnostic aliases retired. The firmware-exclusion gate refused
with zero page initialization, PTE or PGA write attempts. Ubuntu returned
with the one-shot consumed. The installed recovery and offline exFAT
checks passed.

##### Haswell EG2 ExitBootServices audit

UEFIExtract selected the Air6,1 PCI-bound EG2 image by the live file GUID
`77402340-a443-4b7e-9456-9589ffd5d7ba` from firmware `122.0.0.0.0`. It is
an x64 EFI boot-service driver with image size `0x132c0`. The inspected
image contains neither UEFI exit-event group GUID. The disassembly review
located its Boot Services pointer and found no direct CreateEvent or
CreateEventEx slot call or legacy exit-event immediate in `.text`. This
leaves indirect registration and callbacks in other firmware images open.
The conditional eDP AUX callback found in the Air7,2 image remains unverified
on this Air6,1. [EFI event semantics](https://uefi.org/specs/UEFI/2.10_A/07_Services_Boot_Services.html#efi-boot-services-createevent) ·
[EDK II event GUIDs](https://raw.githubusercontent.com/tianocore/edk2/master/MdePkg/Include/Guid/EventGroup.h) ·
[Air7,2 PR301](https://github.com/PaulMDemers/SrvrOS/pull/301)

The v24 boot collects a v5 receipt. After the exact GPU, CoreEG2 binding,
GOP, BAR and PCI decode checks, the EFI helper reads six known eDP and
primary A words through PCI I/O. It takes two samples and records a refusal
or the qualified scanout. CoreEG2 stays attached. The helper registers no
callbacks, invokes no driver callbacks and performs no GPU writes or GGTT
slot reads. The unchanged kernel then checks Pipe A advances, the protected
slots stay untouched, and completion-page ownership is refused.

The host comparison uses the pre-exit scanout words, GOP descriptor and
the matching post-exit kernel snapshot. Equivalent endpoints and post-exit
frames establish inherited scanout at the sampling points. The comparison
confers no callback-execution, continuous-display, requester or SMM proof.

###### Native EG2 exit audit result

Release `4da4a0981cd91723` from `47df4a8d` completed its v5 receipt in
709 bytes. The firmware version and the complete flash outside the verified
NVRAM body matched the audited archive. A whole-flash digest difference
was confined to the NVRAM body. CoreEG2 remained attached, and both EFI
reads agreed on the active eDP and primary A state. The kernel snapshots
matched the five primary A words and the same 1366×768 framebuffer at
`0xa0000000` with a 5,632-byte pitch.

Kernel session `session-0006615e7c04b652-00` replayed successfully. Pipe A
advanced from frame 928 to 929, GGTT slots 4096 and 16385 stayed untouched,
and all seven diagnostic aliases retired. The completion-page gate refused
with zero page initialization, PTE or PGA write attempts. Ubuntu returned
with the one-shot consumed, and the installed recovery and offline exFAT
checks passed. The sampled endpoints qualify inherited scanout. Callback
execution and firmware exclusion remain unverified.

##### Indirect Haswell exit callbacks

The archived Air6,1 BIOS contains these legacy `CreateEvent` registrations
with event type `0x201` (`EVT_SIGNAL_EXIT_BOOT_SERVICES`). Addresses are
relative to the corresponding loaded image.

| Firmware image | Registration call | Notify entry | Observed callback path |
| --- | ---: | ---: | --- |
| SaInitDxe | `0x23f2` | `0x6834` | Conditional host-bridge PCI configuration writes, including offsets `0x50` and `0xb0`. |
| PchInitDxe | `0x43aa` | `0x5441` | Queries a platform protocol and walks eligible controllers. A helper at `0xa95d` conditionally updates PCI configuration at device 20, function 0. |
| SmmControl | `0x906` | `0x8a9` | Marks the boot-services exit and clears the image's boot-services pointer. |
| SmmBaseRuntime | `0x602`, `0x134c` | `0x479`, `0x12f4` | Each entry sets an image-local lifecycle flag. |

The DXE core also references the standard exit-event group. Its presence
identifies a dispatch route and leaves the event subscribers unknown. These
paths expose no panel-preserving ownership transfer or maintained GPU
requester exclusion. A usable firmware handoff needs an explicit guarantee
covering ongoing platform and SMM access to the target GGTT range and its
backing. The completion-page gate continues to refuse ownership.

The v25 test adds a six-byte record to the existing capped 4 KiB EFI receipt.
The helper enumerates up to 256 loaded-image handles and identifies the four
above by firmware-volume file GUID, audited image size and EFI memory types.
It records a single match, no matching handle, a metadata mismatch or duplicate
handles. If the enumeration or an image protocol lookup fails, the whole
four-image observation is unavailable. A match attests only to the observed
loaded-image metadata. Callback registration, invocation, and firmware
exclusion remain unverified.

The helper uses EFI `GET_PROTOCOL` and leaves the CoreEG2 binding intact.
It adds no callbacks, driver invocations, GPU access or firmware writes.
The existing panel samples and kernel verifier still check the inherited
scanout endpoints, frame advancement, slots 4096 and 16385, alias retirement
and zero completion-page writes.

###### Native indirect exit audit result

Release `5790d424ee32e11d` from `c5842c93` saved a 715-byte v6 receipt.
SaInitDxe, PchInitDxe, SmmControl and SmmBaseRuntime each matched a single
loaded image by firmware-volume file GUID, size and EFI memory types. The
preflight BIOS matched the audited archive outside the verified NVRAM body.

CoreEG2 was attached in the EFI receipt, and both EFI scanout samples matched
the kernel observations. Pipe A advanced from frame 903 to 904 after exit.
The probe left GGTT slots 4096 and 16385 untouched and retired all seven
diagnostic aliases. Completion-page admission still refused for
`firmware-exclusion` before any page initialization, PTE or PGA write.
The final snapshot replayed successfully, the one-shot was consumed, and
Ubuntu recovery and the offline exFAT check verified. The census confirms
loaded-image metadata. Callback execution, requester drain and firmware
exclusion remain unverified.

##### Offline graphics OpRegion and SMM audit

The archived Air6,1 BIOS `122.0.0.0.0` contains a checksummed 31,777-byte
Apple `MacBookA` DSDT. SaInitDxe copies the `IntelGraphicsMem` signature
into the OpRegion at image RVA `0x36b8` and programs ASLS and SWSCI
for SCI with the trigger clear at `0x385b`–`0x3875`. This agrees with
the earlier native `SWSCI=0x8000` observation.
The DSDT declares the 8 KiB `IGDM` region and conditionally routes
`_GPE._L66` to `IGPU.GSCI`. Its two dispatch branches, `GBDA` and
`SBCB`, service display and platform requests and complete the mailbox.
The completion tracks the mailbox request and supplies no GGTT range
or backing lifetime. [Intel OpRegion reference](https://www.intel.com/content/www/us/en/docs/graphics-for-linux/developer-reference/1-0/opregion-specification.html)

The separate PchSmiDispatcher image publishes legacy SMM child-dispatch
interfaces. AppleBrightnessControl registers a software-SMI handler and
has an Intel branch at image RVA `0x888` that reads the graphics BAR
and updates display MMIO at offset `0x61254`. That path shows a potential
firmware writer independent of the OpRegion SCI mailbox. Whether the
conditional handler is active on the booted unit remains unverified.
The selected AML and graphics-related DXE/SMM paths expose no explicit
transfer of one GGTT range and its backing. Static protocol and register
references cannot account for every dynamic SMM client. [UEFI MM child dispatch](https://uefi.org/specs/PI/1.8/V4_MM_Child_Dispatch_Protocols.html)

The host fixture applies the existing Haswell DWORD planner to one
synthetic populated page. It follows Air7,2's separation of an admitted
source, live publication and verified retirement. Publication rechecks the
exact original DWORD. Restoration waits for readers and rechecks the
published DWORD. It verifies the exact original value, including cache
bits, and the restored translation before releasing either backing.
Conflict, lost ownership, uncertain stores, mismatched readback and stale
translations retain both pins. The modeled translation and reader checks
exercise ordering and failure handling. Native firmware exclusion and
requester retirement still gate any hardware write.
[Air7,2 transfer contract](https://github.com/PaulMDemers/SrvrOS/blob/6f49f39848856efb457514e6bba990a91fe0a13c/docs/scanout-transfer.md)

##### Bounded Pipe A timing probe

The separate v26 profile reuses the v6 EFI inventory and panel samples.
It requires the exact Air6,1 identity and active inherited eDP/primary A
route. The kernel checks the eDP transcoder's vertical total and blank
registers, pairs Pipe A's scanline with its frame counter and timestamps
each edge on the ACPI PM clock. It refuses changed timing or scanout at the
pass boundaries. It discards a sample when the frame changes during the
read or the Haswell scanline counter returns a transient zero. Gaps over
250 µs cannot support a paired edge. Each pass requires three complete
frame and blank intervals, within 100 ms and 65,536 reads of the sample
triplet. The receipt carries interval bounds and the worst sample gap.
[Linux i915 Haswell scanline reference](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/i915/display/intel_vblank.c#L223-L283)

After an idle baseline the probe runs the existing desktop scroll smoke
and repeats the checks twice while the desktop process owns the
console framebuffer. The desktop uses its ordinary drawing path. The
probe itself issues no GPU writes, forcewake requests or GGTT reads.
It uses only existing read-only MMIO aliases. Eight scheduler waits per
phase report the delay from the delivered timer tick to the measurement
thread's resume. Missed target ticks remain visible as misses. The clock
starts at timer interrupt delivery, and the resulting wake numbers do
not measure vblank-interrupt latency or an end-to-end pixel copy.
The guest saves the result, unmounts the USB and returns to Ubuntu.

Stage with `--laptop-probe-volume UUID --haswell-vblank` after building the
AP probe kernel, EFI helper and the init, sh, deskd and deskclient ELFs.
The stage packs only those executables and a no-op init script. Native
acceptance requires the same run's EFI panel receipt and the matching
complete USB log. The test supplies timing evidence for a later bounded
copy experiment. Page flips and firmware exclusion remain separate.

###### Native Pipe A timing result

Release `8b7c4be914854e2c` from `57aaf201` saved native session
`session-00066160570215f1-00`. The 715-byte v6 EFI receipt observed
CoreEG2 attached and matched the inherited panel samples. The kernel
observed 800 scanlines with blanking from line 768 through 799. The
diagnostic issued zero display programming stores and zero GGTT reads.

| Phase | Frame period brackets (µs) | Blank duration brackets (µs) | Frame / blank intervals | Max sample gap (µs) | Timer-to-resume (µs) |
| --- | ---: | ---: | ---: | ---: | ---: |
| Idle | 16,662–16,671 | 663–671 | 3 / 4 | 506 | 29–30 |
| Desktop 1 | 16,663–16,669 | 662–671 | 2 / 6 | 3,162 | 40–68 |
| Desktop 2 | 16,663–16,669 | 662–671 | 2 / 6 | 3,136 | 66–68 |

Idle qualified in 74.530 ms. Each desktop pass reached the 100 ms
deadline with two of the three required frame intervals. The scroll
workload exited successfully after four frames and roughly 6.9 MB of
framebuffer updates. All 24 timer waits resumed on the requested tick.
The timer-to-resume measurements leave the delay from a vblank edge
unmeasured. The observed blank intervals are usable as timing evidence.
The larger sampling gaps and incomplete frame counts leave the desktop
write window unqualified. The final snapshot, consumed one-shot,
Ubuntu return, recovery payload and offline exFAT check verified.

###### Loaded timing retry

The retry keeps a previously qualified frame edge across a long
gap when both samples carry the same frame counter. When the counter
advances through a long gap or skips a frame, the sampler drops that
frame edge. Scanline-derived blank edges still reset across every
uncertain gap. Every counted frame or blank interval still has two
bracketed edges, each within the original 250 µs bound. Each pass still
requires three of each before 100 ms or 65,536 polls.

The v2 timing receipt records the largest gap per pass, its two frame
counters, the time between samples, the current read-triplet duration,
the maximum triplet duration and intervening discarded polls. Scheduler
snapshots around the gap report sampled ticks, context switches and
preemptions. Boot CPU SMI counts bracket the whole pass, so they
indicate SMI activity during the pass without assigning an SMI to a
particular gap. The receipt also counts the frame edges kept across an
unchanged frame counter and the uncertain frame edges dropped.

The host fixture injects 3.162 ms gaps within frames and across frame
edges. The first case retains enough independent intervals to complete.
The second still refuses ambiguous intervals. The retry uses the same
inherited Pipe A route, desktop scroll workload and EFI receipt. The
probe issues no GPU stores and reads no GGTT slots.

###### Native loaded timing retry result

Release `be75dfe3b23a7de8` from `939dbeee` saved native session
`session-00066160e2d73bec-00`. All three passes captured the required
three frame periods and three blank intervals within 100 ms.
The EFI receipt observed CoreEG2 attached before exit. The kernel
rechecked the inherited Pipe A mode at every pass boundary. The
probe issued zero display programming stores and zero GGTT reads.

| Phase | Elapsed (ms) | Frame period (µs) | Blank duration (µs) | Max sample gap (µs) | Timer-to-resume (µs) |
| --- | ---: | ---: | ---: | ---: | ---: |
| Idle | 57.159 | 16,664–16,670 | 664–671 | 525 | 29–31 |
| Desktop 1 | 58.147 | 16,663–16,671 | 663–671 | 3,151 | 66–434 |
| Desktop 2 | 51.877 | 16,663–16,671 | 664–671 | 984 | 66–345 |

The longest gap stayed within frame 939. It spent 3,148 µs between
read triplets, and the closing triplet took 2 µs. The surrounding
snapshots recorded one timer tick, one preemption and six context
switches. The SMI counter stayed flat throughout each pass. The
loaded passes preserved two and one frame edges across same-frame gaps,
respectively. Neither dropped a frame edge. The trace associates the
longest gap with scheduling activity, without assigning it to a specific
thread. The desktop exited cleanly after four frames, and all 24
timer waits resumed on the requested tick.

The final snapshot, consumed one-shot, Ubuntu return, recovery
payload and offline exFAT check verified. The bounded read-only timing
capture qualified under this workload. The time available for an
actual framebuffer copy remains unverified.

##### Bounded Pipe A framebuffer copy

The opt-in `--haswell-vblank-copy` profile reuses the v6 EFI inventory
and the exact inherited eDP/primary A mode. It requires the contiguous
firmware framebuffer at the start of BAR2 with the captured RGB32
geometry, 800 total lines and blanking on lines 768–799. It copies a
256 × 16 pixel strip on rows 752–767 using the existing CPU mapping.
The framebuffer fits wholly below aperture slot 4096. The profile
neither reads nor programs the GGTT and issues no display control writes.

Each of two loaded passes requires three 16 KiB copies in distinct
frames within 100 ms and 65,536 polls. The sampler brackets the
active-to-blank transition within 128 µs and admits the first row only
on corrected scanlines 770–772. Every subsequent row requires fresh
ownership, Pipe A and scanline checks. A row may start only before
500 µs minus a 100 µs reserve from the last active sample and before
line 792. A memory fence precedes each post-write sample. Local
interrupts are masked for one row at a time. The test stops on any
partial or late copy, and never counts completion outside the original
frame, past line 791 or beyond 500 µs from the last active sample.
[Intel instruction reference for memory fences](https://cdrdv2-public.intel.com/782151/253667-sdm-vol-2b.pdf)

The sealed desktop workload continuously alternates scrolling for its
two-second lifetime. The receipt requires successful desktop rendering
during both copy passes and normal desktop exit. Native acceptance also
requires the matching EFI panel receipt, final USB snapshot, workspace
unmount and Ubuntu return. This trial tests a small copy with explicit
timing margins. Full-frame updates and page flips remain separate.

Build the AP-probe kernel, EFI helper and the four userspace ELFs from
the read-only timing profile. Stage with
`--laptop-probe-volume UUID --haswell-vblank-copy`. Rehearse the exact
stage with and without the disposable workspace in Q35. A separate
workload rehearsal drives the sealed desktop archive. Q35 refuses the
native Haswell path by design. Copy timing remains pending on hardware.

###### Native bounded-copy result

Release `0c8b3817a87259b6` from `d9bbaaee` saved session
`session-0006616135fd7032-00`. Both copy passes completed within
100 ms, in 54.120 ms and 37.735 ms. All six 16 KiB bursts stayed within
their original frame and completed on corrected scanline 773. The
copy brackets took 69–70 µs, with completion 114–117 µs after the last
active sample, inside the 500 µs budget.

The desktop recorded 98 frames and exited normally. One desktop render
overlapped the first pass. The second pass had no render overlap. The
next render started 375 µs after that pass ended. The native receipt
therefore qualifies the six copy timings and leaves the two-pass
under-load requirement incomplete.

The matching v6 EFI receipt observed the inherited active panel and
CoreEG2 attachment. The kernel passed the Pipe A checks at both pass
endpoints and before every row. The trial issued zero display
programming writes and zero GGTT reads or writes. The pixel stores used
the inherited framebuffer below slots 4096 and 16385. The final USB
snapshot replay, offline exFAT check, Ubuntu return and installed
recovery verified.

###### Loaded-copy overlap retry

The v2 profile gives the existing scroll workload a scheduler wait after
the first burst of each pass. The AP diagnostic kernel observes a successful
scale-1 framebuffer upload from the current desktop owner, before the
graphics syscall reaches its next scheduler checkpoint. The wakeup is
armed only between bursts and uses a four-tick timeout within the original
100 ms pass. Without an upload, the pass records incomplete coverage.
The scanner starts with a fresh active-to-blank bracket after the wait.

The v2 receipt records the kernel's upload timestamp for each pass. The
decoder requires it between the first and second bursts and inside the
timestamp interval of a completed desktop render. The 500 µs copy bound,
three bursts per pass, 65,536-poll cap, Pipe A checks and protected-slot
checks carry forward. The stage command stays `--haswell-vblank-copy`.

###### Native loaded-copy qualification

Release `4da33b89d5429914` from `16eafbcb` saved session
`session-000661620986f1d8-00`. The loaded passes took 34.466 ms and
34.755 ms, each below 100 ms. Each pass recorded an upload from the
framebuffer owner between its first and second copies. Both upload
timestamps matched completed desktop renders of 907,136 bytes each.
The desktop logged 100 frames and exited normally.

All six 16 KiB copies stayed in their original frames and ended on
corrected scanline 773. The copy brackets took 69–71 µs, and completion
came 114–117 µs after the last active sample within the 500 µs limit.
Pipe A stayed active at every sampled checkpoint. The matched v6 EFI
receipt showed CoreEG2 attached and the same inherited panel state.
The trial issued zero display programming writes and zero GGTT reads
or writes. Slots 4096 and 16385 stayed untouched. The exact exit
snapshot, Ubuntu return, offline exFAT check and installed recovery
verified. This qualifies the bounded strip copy. Full-frame presentation
and page flips remain unqualified.

###### Bounded copy size series

The opt-in v3 `--haswell-vblank-copy-series` profile tries 16, 32, 48,
64, 80 and 96 KiB in ascending order. It keeps the 256-pixel width and
the bottom edge of the original strip, adding rows above it. Each size
requires two passes with three full copies in distinct frames per pass.
The scheduler gives the desktop an upload opportunity within each pass,
before the first copy, so even a pass that stops on its first burst carries
a matched desktop render. All passes share the original two-second scroll
workload.

The 100 ms pass, 65,536-poll, 500 µs copy and scanline limits carry
forward. One 1 KiB row can be in flight. If the next row fails the existing
400 µs start limit or line-792 guard while the frame and route still match,
the probe records the last completed row and the refusal timestamp. The
series stops before any larger size. A late completion, changed owner,
invalid scanline or missing upload cannot establish a size limit. The
decoder reports the largest size with two verified passes and the first
guarded stop, if one occurred. The profile uses the existing v6 EFI
panel receipt and issues zero GGTT accesses or display programming writes.

###### Native copy size series result

Release `3973e9900d8e224a` from `044b04d8` saved session
`session-0006616247b1e7b5-00`. Every executed pass matched a desktop
framebuffer upload to a completed render. Both passes for 16, 32, 48
and 64 KiB completed three copies in vblank. The first 80 KiB pass
also completed three copies.

| Copy size | Loaded passes completed | Full-copy completion after last active sample (µs) |
| ---: | ---: | ---: |
| 16 KiB | 2 of 2 | 115–118 |
| 32 KiB | 2 of 2 | 186–189 |
| 48 KiB | 2 of 2 | 255–261 |
| 64 KiB | 2 of 2 | 327–332 |
| 80 KiB | 1 of 2 | 397–402 |

The second 80 KiB pass stopped its first burst after 79 rows. Its last
completed row ended 399 µs after the last active sample. The following
check reached 401 µs in the same frame on corrected scanline 787, so
the 400 µs row-start guard refused row 80. The 96 KiB passes were
skipped. The largest size to pass both loaded repetitions was 64 KiB.

Pipe A stayed active at all checked endpoints and before each row.
The matching v6 EFI receipt confirmed the unchanged inherited panel and
CoreEG2 attachment. The trial issued zero display programming writes
and zero GGTT reads or writes. Slots 4096 and 16385 stayed untouched.
The desktop exited cleanly after 90 frames. The saved exit snapshot,
Ubuntu return, offline exFAT check and installed recovery verified.

###### Optimized 80 and 96 KiB retry

The opt-in v4 `--haswell-vblank-copy-retry` profile uses a 256-DWORD
`REP MOVSL` into the existing aperture for each 1 KiB row. This removes
the scalar copy loop while retaining the same access width, row footprint
and store fence before the post-write check. The row loop advances source
and destination addresses outside the IRQ-masked portion and evaluates
the unchanged row-start guard once per sample.
[Linux x86 I/O copy primitive](https://github.com/torvalds/linux/blob/v6.12/arch/x86/include/asm/io.h)

The focused retry schedules two loaded passes at 80 KiB followed by
two at 96 KiB at their original offsets in the scroll workload.
It keeps three distinct-frame copies and a matched
desktop upload per pass. The first guarded stop ends the series. The
100 ms pass, 65,536-poll, 400 µs row-start, 500 µs completion, scanline,
Pipe A, and protected GGTT checks carry forward. Native performance
remains pending.

###### Native optimized copy retry

Release `f9492149ae494d53` from `fbde4758` saved session
`session-000661629ca1ba23-00`. Both loaded 80 KiB passes qualified with
three complete copies each, taking 59.682 ms and 39.691 ms. The six
copies completed 392–398 µs after the last active sample. The earlier
scalar run recorded 397–402 µs for its three complete 80 KiB copies and
reached the row-start guard in the second pass. The copy brackets were
346–353 µs in the retry and 352–357 µs in the scalar run.

The first 96 KiB pass copied 80 rows. The last row completed at
401 µs after the last active sample. The check at 403 µs refused
row 81 in the same frame on corrected line 787, under the existing
400 µs row-start guard. The second 96 KiB pass was skipped.
All three executed passes matched a desktop upload and the desktop
exited cleanly after 99 frames.

Pipe A stayed active at every check. The EFI receipt matched the
inherited panel and observed CoreEG2 still attached. The run recorded
zero display programming writes and zero GGTT reads or writes.
Slots 4096 and 16385 stayed untouched. The exit snapshot replay, Ubuntu
return, offline USB check and installed recovery verified.

###### 96 KiB row-timing retry

The v5 `--haswell-vblank-row-timing` profile repeats the two 96 KiB
passes at their original offsets in the desktop scroll workload.
It retains the DWORD string copy, store fence and separate fresh
frame/scanline/frame register triplets before and after every row.

The row already holds CPU0 IRQ exclusion, so the retry samples the
same ACPI PM clock and epoch without saving and restoring IRQ state
inside each sample. The timestamp after the pre-write triplet and
before the store also serves as a conservative lower bound for the
post-fence triplet. A fresh PM read supplies the upper bound after that
triplet. This uses three PM reads instead of four per row. The existing
32 µs bracket check covers the copy and fence as well as the post-write
triplet. A slow row cannot qualify through a shorter inferred interval.

The 100 ms pass, 65,536-poll, 400 µs row-start, 500 µs completion,
scanline, active Pipe A, ownership and protected GGTT checks carry
forward. Each pass needs a matched desktop upload and three distinct-frame
copies. The first guarded stop ends the retry.

###### Native 96 KiB row-timing result

Release `4cb72f13abbe72e7` from `3ef364a8` saved session
`session-00066162c918d5ab-00`. The first 96 KiB attempt copied 93
of 96 rows in a 354 µs copy bracket. The previous attempt copied
80 rows in the same elapsed bracket. The last completed row ended
400 µs after the last active sample. The 400 µs row-start guard
refused row 94 at 402 µs on corrected scanline 787 in the same frame.
The series skipped the second pass, leaving 96 KiB unqualified.

The executed pass matched a desktop upload and the desktop exited
cleanly after 100 frames. Pipe A stayed active at every check and the
matching EFI receipt verified the inherited panel and CoreEG2
attachment. The run issued zero display programming writes and zero
GGTT reads or writes. Slots 4096 and 16385 stayed untouched. The
exit snapshot replay, Ubuntu return, offline USB check and installed
recovery verified.

###### Shared PM brackets at 96 KiB

The v6 `--haswell-vblank-shared-clock` profile keeps the two 96 KiB
passes at the same offsets in the desktop scroll workload. The first
row in each burst takes three PM timestamps. Each later row uses the
previous row's trailing PM timestamp as a conservative lower bound
for the next pre-write scanout triplet. Both the pre-write and
post-fence triplets still read frame, scanline and frame again and take
fresh PM upper timestamps. Each later row takes two PM reads.

The 32 µs pre-write bracket also covers the transition between rows,
including any time spent handling interrupts. A gap that exceeds it
fails before the next store. The 32 µs post-write bracket still covers
the copy and fence. The 100 ms pass, 65,536-poll, 400 µs row-start,
500 µs completion, scanline, Pipe A, ownership and GGTT guards all apply.

###### Native 96 KiB shared-clock result

Release `70d042b393d886c1` from `2ab96f2b` saved session
`session-000661631277be3e-00`. Both loaded 96 KiB passes qualified in
69.047 ms and 65.730 ms against the 100 ms limit. Each pass matched a
desktop upload and completed three full copies in distinct vblanks.
All six copies finished on corrected line 784 of the same frame,
339–349 µs after the last active sample.

The full 96 KiB copy brackets took 294–303 µs. In release
`4cb72f13abbe72e7`, the first attempt copied 93 KiB in 354 µs and
completed its last row 400 µs after the last active sample. The 400 µs
row-start guard refused row 94 at 402 µs and the series skipped the
second pass.

Pipe A stayed active at every check. The EFI receipt matched the
inherited panel and observed CoreEG2 still attached. The run logged zero
display programming writes and zero GGTT reads or writes, leaving
slots 4096 and 16385 untouched. The desktop exited cleanly after 99
frames. The exit snapshot replay, Ubuntu return, offline USB check and
installed recovery verified.

###### 112 and 128 KiB under desktop load

The v7 `--haswell-vblank-copy-large` profile runs two 112 KiB passes
followed by two 128 KiB passes at the four late-session scroll offsets
used by the earlier size retry. Each pass requires a matched completed
desktop upload and three full copies in distinct vblanks. The first
guarded stop ends the series and the receipt preserves any completed
size pair.

The probe reuses the v6 row transfer and PM-clock checks with the same
100 ms pass, 65,536-poll, 400 µs row-start, 500 µs completion and 32 µs
bracket limits. It uses the inherited framebuffer mapping below slot
4096. Active Pipe A, scanline and framebuffer ownership checks apply
throughout. The probe issues zero display programming writes and zero
GGTT reads or writes, keeping slots 4096 and 16385 untouched.

###### Native 112 and 128 KiB result

Release `41992ea890a42909` from `3e38dbb0` saved session
`session-0006616375b5bd8c-00`. Both loaded 112 KiB passes qualified
in 51.990 ms and 48.666 ms. All six full copies finished in their
respective vblanks, 391–399 µs after the last active sample. The copy
brackets took 345–352 µs, versus 294–303 µs for the previous run's
96 KiB copies.

The first 128 KiB pass copied 113 of 128 rows in a 356 µs bracket.
The last row finished at 401 µs after the last active sample. The
400 µs row-start guard refused row 114 at 403 µs on corrected line 787
in the same frame. The second 128 KiB pass was skipped.

Every executed pass matched a desktop upload. Pipe A stayed active at
every check, the EFI receipt matched the inherited panel and CoreEG2
attachment, and the diagnostic logged zero display programming writes
and zero GGTT reads or writes. Slots 4096 and 16385 stayed untouched.
The desktop exited cleanly after 99 frames. The saved exit snapshot,
offline USB check, Ubuntu return and installed recovery verified.

###### Opt-in presentation of desktop damage

The `--haswell-vblank-present` profile runs the desktop study client
with its normal compositor and input paths. It composes damage in RAM
and queues the intersecting scanline spans for upload. Each new refresh
can commit up to 96 spans of at most 1 KiB each. The right edge clips to
the visible width. Uncommitted spans stay dirty and selection resumes
after the last committed span. New damage uses pixels from the latest
composed frame and can mark a previously committed span dirty again.

The compositor submits one private staged batch at a time. Kernel
admission requires the sealed trial, the display server, framebuffer
ownership and the inherited Pipe A route. The 100 ms, 65,536-poll,
32 µs bracket, 400 µs row-start and 500 µs completion guards remain.
Once a batch writes a span, another batch must use a later refresh.
Late post-store evidence fails the trial. The provider uses zero GGTT
reads or writes and zero display programming writes.

The guest scripts a small update, a scroll, a window move and a full
redraw, gives about 30 seconds for pointer and scroll interaction, then
drains the queue and returns to Ubuntu. The receipt records deadlines,
deferred work and the longest time to drain pending damage. A full
redraw spans several refreshes at this budget. Visual observation is
separate from the timing receipt.

###### Native guarded desktop result

Release `841583c747e4fe91` from `a2140ed8` saved session
`session-0006616481838660-00`. The desktop completed all four scripted
updates. The kernel and compositor agreed on 10,808,320 bytes across
122 refreshes. The peak was 96 KiB per refresh and the latest
completion was 349 µs after the last active sample. No batch missed
its window or had a late store. One group of queued updates drained in
one refresh and four groups took multiple refreshes. The longest
queue drain took 1.112 seconds. The queue was empty at exit.

Pipe A stayed active at every check. The EFI receipt matched the
inherited panel and CoreEG2 attachment. The probe recorded zero
display programming writes and zero GGTT reads or writes, leaving
slots 4096 and 16385 untouched. The saved exit log, offline USB
check, desktop retirement, Ubuntu return and installed recovery
verified. The recipe parser verified the client's scroll receipt
directly from the saved log.

The operator saw text-mode screens and did not see a desktop. The
receipt establishes timed framebuffer stores and clean exit, while
panel visibility and tearing remain unverified. The next attended
check needs a clearly identified image and an explicit acknowledgement
while that image is still on screen.

###### Attended visibility retry

The `--haswell-vblank-present-attended` profile holds a prominent
visibility card over the study desktop. It accepts **V** only after
the initial desktop and card have drained to the framebuffer. Earlier
key events and repeats do not start the workload. The card, scroll,
window move and full redraw all use the same guarded upload path.
The trial suppresses pointer input until acknowledgement.

The visibility window lasts up to 90 seconds. Escape cancels. A
timeout saves the run without starting the scripted workload. After
acknowledgement, the card clears and the scroll and drag checks run for
about 30 seconds before the automatic return. The receipt records
card readiness, the key timestamp and workload start. The existing
scanout, copy timing and ownership guards carry forward.

###### Native attended visibility result

Release `77777edb11a6f80c` from `6bed46b7` saved session
`session-00066164b68ff200-00`. The operator saw the card and pressed
V. The first scripted update followed about one second later.
All 130 upload batches met the timing checks, with 96 KiB peak and
344 µs maximum from the last active sample. The longest queue drain
took 1.104 seconds. Pipe A stayed active at every check and the trial
issued zero display programming writes and zero GGTT reads or writes.
Exit and Ubuntu recovery verified.

The operator reported visible tearing during the scripted window
move and unusable pointer input. Vblank timing applies to each
batch. One large window move can still present a mix of old and new
pixels across refreshes. The native result does not qualify tear-free
window movement.

The boot configuration omitted the trackpad gesture opt-in. The v2
attended profile enables the existing gesture path for pointer motion,
scrolling and click-drag. V1 remains available for replaying sealed
evidence. The timing and ownership gates carry forward. Native pointer
validation is pending.

###### Scripted move and trackpad retry

The Type study opens with a 600×320 client raster. Its outer window
and shadow damage measures 608×373. Moving the frame right by 96
pixels and down by 40 merges the old and new bounds into a 704×413
damage rectangle. At the default window position, the queue covers
three 256-pixel spans per row. The 1,239 spans need at least 13
refreshes at the 96-span cap. A scanout can show the new position in
the updated rows and the old position in rows still queued. This
explains how the observed split can occur without a late write.

The attended retry records the actual queued spans and refresh count
for the scripted move. After the scripted redraw drains, the desktop
prompts for pointer motion, scrolling inside Type study, and a
title-bar drag. The receipt tracks physical driver events separately
from compositor events so scripted scrolling or movement cannot
count as a trackpad pass. All existing display guards apply.

###### Native move timing and trackpad result

Release `3be9dbfaf76aa431` saved session
`session-00066164f5cd905e-00`. The scripted move queued 1,239 spans
and drained in 228.615 ms across 13 refreshes. The operator estimated
200–300 ms for interactive dragging. The measurement is for the
scripted move. The longest continuously pending queue took 2.375 s
to drain during the full trial.

The operator confirmed pointer motion and scrolling. The compositor
recorded 412 pointer moves, 490 wheel events and 180 manual drag
updates that moved the window. The trackpad reported 714 motion
events and 864 scroll events with zero errors or queue overflows.
The staged kernel used the older two-finger-drag receipt, so driver
button edges were unavailable. The decoder retains that receipt
without treating it as button evidence. Exact-stage rehearsal now
checks that the staged kernel contains the button-edge producer.

All 1,238 refreshes stayed within the 96 KiB cap, with a 350 µs
maximum and zero late writes. Pipe A passed its active checks and
slots 4096 and 16385 stayed untouched. The desktop retired cleanly
and returned to Ubuntu. Interactive drag latency remains open.

###### Drag preview and release trial

During the attended manual check, the Type study window stays
stationary while four compact corner marks follow the drag target.
The compositor prioritizes the old and new corner and cursor spans
without merging their damage into a window-sized rectangle. Input
processed in one compositor loop produces only the latest target.
An isolated update can dirty at most 180 such spans including the
cursor. Repeated input and partial kernel acceptance can carry work
over, so the trial records the longest priority drain.

On release, the compositor clears the markers and applies the
window move once. It records the release-to-drain time separately
from preview updates. Escape cancels an active drag without moving
the window. The scripted full move remains as the baseline before
the manual check. The final release repaint can still span multiple
refreshes. The same Pipe A timing, ownership, protected GGTT slots
and 96 KiB per-refresh cap apply.

###### Native drag preview and release result

Release `4343c1c7fccd5834` from `8c6f4511` saved session
`session-00066165823b5e16-00`. The compositor recorded 187 preview
updates and 170 completed priority drains. The worst cases took
75.335 ms and three refreshes, missing the two-refresh target.
Seven window releases completed. Their maximum pending-queue drain
time was 777.002 ms, and the maximum refresh count was 31. The
release timer includes other desktop damage that shares the queue.
The isolated scripted move took 266.384 ms across 14 refreshes,
compared with 228.615 ms across 13 in the prior run.

Trackpad and compositor coverage passed, including 16 driver
button edges, 104 compositor wheel events and 196 drag target
updates. The receipt recorded zero cancellations. All 1,025
refreshes met their guards, with 96 KiB peak, 376 µs maximum from
the last active sample and zero late writes. Pipe A passed every
active check, slots 4096 and 16385 stayed untouched, and the desktop
returned to Ubuntu cleanly.

The operator confirmed that the corner marks felt faster during the
drag and that the final drawing still felt very slow. Release tearing
was unconfirmed in this run. The operator did not recall attempting
Escape cancellation.
