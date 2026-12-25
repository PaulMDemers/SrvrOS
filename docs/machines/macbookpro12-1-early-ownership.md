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

The next useful software milestone is a Pro-specific, read-only startup
reservation with one generation across all groups and both buffers.
Test loss between acquisitions and across release. Keep admission
separate from any simulated provider. No native trial is required to
evaluate that design.
