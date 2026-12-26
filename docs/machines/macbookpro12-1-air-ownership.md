# MacBookPro12,1 display ownership compared with Air7,1 and Air7,2

Reviewed 2026-12-24. See the [December 25 DMA reassessment](#dma-reassessment-on-december-25). **Keep native binding and flipping closed.** Both
Airs establish a new graphics owner at boot before relying on a lighter
desktop protocol. Reuse the desktop design. Do not copy its starting
assumptions onto an inherited Pro GPU.

## What actually precedes the first Air frame

1. Both [build profiles](../../Makefile) include the early, seed DMA,
   scanout and presentation stages. The [entry path](../../kernel/src/main.c)
   calls [early takeover](../../kernel/src/drivers/intel_gt_early.inc)
   before desktop reservation and normal device startup. It checks the
   EFI64 seed, display token, serialized CPU, inventory, backing and cache.
   The contract assumes cooperative firmware exit and normal PCI behavior.
   The [firmware checks](../../kernel/src/drivers/intel_gt_retirement.inc)
   can reject changes but do not prove SMM exclusion.
2. The [bootstrap](../../kernel/src/drivers/intel_gt_bootstrap_trial.inc)
   parks engines and stops requests. The [peer owner](../../kernel/src/drivers/intel_gt_device.inc)
   drains DMA and [activates restricted peer translation](../../kernel/src/drivers/intel_gt_seed_dma.inc).
   The [downstream controller](../../kernel/src/drivers/intel_gt_downstream.inc)
   clears bus mastering on functions 16–25, including Wi-Fi and storage.
   The [reset controller](../../kernel/diagnostics/intel_bdw_gt_bootstrap.c)
   issues two full GT reset pulses and checks preservation. A
   [new engine epoch](../../kernel/include/srvros/intel_bdw_gt_bootstrap.h)
   must match a stable, disabled post-reset census. Memory checks,
   translation maintenance and display-reader checks follow.
3. With the peer restrictions still held, a [single private image](../../kernel/src/drivers/intel_gt_native_flip.inc)
   is bound, displayed and returned. The surface must latch in both
   directions. The display CRC must change and recover. Original graphics
   translation table (GGTT) entries and peer state must be restored.
   [Seed return](../../kernel/src/drivers/intel_display_probe.c) checks
   both latches, two invalidations, seven downstream sweeps, all 20
   PCI command changes and DMA restoration. A clean refusal can leave
   the ordinary framebuffer available. An uncertain handback must stop.
4. Only then does [desktop reservation](../../kernel/src/drivers/intel_gt_desktop.inc)
   require the measured result, retain the first allocation, allocate a
   second, validate CPU aliases and claim two driver-owned GPU ranges.
   Home pins the display and binds both vectors while the original
   remains live. The [shared presenter](../../kernel/src/drivers/intel_bdw_desktop.inc)
   tracks damage for both slots, flushes the inactive image, fences and
   switches Pipe A once per changed frame. It returns to the original
   before restoring translations. Normal Home keeps the detached resources
   reserved across logins. It does not repeat the boot reset per frame.

The [Air7,1 physical result](macbookair7-1.md) recorded 2,368 GGTT stores,
two latches and a restored CRC on session `000662b80f40667f-00`. The
[Air7,2 result](macbookair7-2-current.md#december-13-first-independent-hardware-flip-and-return)
confirmed surface, mapping, CRC and peer restoration on `f69b7e1b56d7ee8d`.
The [subsequent rotation trial](../intel-tearfree-roadmap.md#repeated-presentation-trial)
records the narrower single-display-CPU, cooperative-driver assumptions.

## Which restrictions carry over

| Question | Pro decision |
| --- | --- |
| Must the passive completion mask reach zero? | No. The [observer](../../kernel/include/srvros/intel_completion_audit.h) always leaves all eight obligations open. Even successful Air host runs report 255. Require independent evidence from the active owner. Never clear those bits by fiat or treat observation as a grant. |
| Is firmware exclusion physically enforced on the Air? | No. The Air assumes cooperative exit and checks for visible violations. A Pro wake-only agreement does not authorize mapping or presentation. Extending that trust boundary would require a separate, explicit decision. Keep the current gate closed. |
| Are GT reset and peer VT-d intrinsic to every flip? | Both are prerequisites of the **current Air takeover**. Neither is repeated for each desktop switch. A different takeover would have to prevent new submissions and conflicting peer access, account for outstanding work, and establish a fresh mapping baseline. No such Pro provider has been verified. |
| Can the Pro omit the SSD and still run the Air procedure? | No. Its Samsung controller at 04:00.0 is index 18, inside the mandatory stop set. Both observations showed the command-list and receive engines running. Idle command masks and pinned buffers cannot ensure [continuity across a remapper change](macbookpro12-1-vtd.md#running-ssd-continuity-model). The graphics-only unit cannot contain the other requesters. |
| Does the desktop need permanent peer VT-d, all-engine resets on reuse, a matching SMI count forever or a hardware lock against every DMA client? | The Air desktop requires none of these after verified handback. It relies on exclusive software ownership, allocator discipline, no outside submissions and fixed mode. This is weaker than hardware isolation. Retain the stronger Pro simulation as a fault test. A different runtime contract cannot repair a missing takeover. |
| Is the generic firmware range transfer mandatory? | The Air claims driver-owned GPU-only ranges after takeover. It does not import a spare framebuffer through the generic firmware transfer API. Use the driver-owned model for the Pro pair only after acquiring authority. Repeated entries, scratch values and unused-looking pages confer none. |
| Must PSR masks, flip interrupts or rendering engines be enabled? | No. Keep PSR unchanged and check VGA, FBC, panel and pipe state with the Pro profile. The Air polls a fresh flip event when available and otherwise uses a verified live surface, advancing frame counter and bounded two-refresh hold. Preserve pending events. No rendering jobs are required. This display hold cannot retire unrelated engine readers. |
| Must every frame be read back or fit a scanline tier? | No. Qualify display visibility with independent device evidence under ownership. The Air uses a CRC round trip on one image, then checked mappings, CPU writeback, fences and latch evidence. It does not check every pixel on every flip. A slow private update can keep the old frame visible. The 1,120-row limit belongs only to direct visible copies. |

## Concrete Pro differences

* The Pro GPU is 162b. The Air validator accepts 1626. Air7,1 uses
  1,184 pages per slot and Air7,2 uses 1,484. Their starts are 1,536
  pages apart. Two Pro slots at those starts would overlap by 2,624
  pages. Preserve the inherited 34 MiB fence, final guard and 64 KiB
  blitter ring in **both** queue states. A repeated mapping that
  aliases the first visible tile is no evidence of a free GPU address.
* At 2560 × 1600 and 10,240 bytes per row, each private slot needs
  4,160 pages including tail and alignment. The [Pro model](https://github.com/PaulMDemers/SrvrOS/blob/38aeff887f480e76757f465a9f322dea9545fb2a/docs/machines/macbookpro12-1-flip-evidence.md)
  uses three physical runs per slot, two separate GPU spans and nine
  table pages per slot. Preserve the 448 unrelated entries on each last
  page. Verify high physical addresses, cache types, backing and table
  aliases, the full original vectors and invalidation on bind and return.
  The modeled addresses and 39-bit encoder have no native grant.
* The Air eDP reader expects `0x82200000`. The Pro measured `0x82010006`.
  Keep separate validators. A matching reader snapshot and 112 read-only
  PSR observations cannot exclude a transient writer.
* The [PCI fixture](../../tools/fixtures/bcm43602-pro121-pci.tsv) matches
  neither [Air inventory](../../kernel/diagnostics/intel_peer_pci_hold.c).
  Comparing identity, requester and masked header at all 26 positions
  gives nine mismatches against Air7,2 and ten against Air7,1. Both
  differ at graphics, Wi-Fi and seven Thunderbolt functions. Air7,1 also
  differs at storage. Matching the Air7,2 storage ID gives no authority
  to pause the Pro SSD.

## Evidence and limits

Air host runs on `9079c2a22` covered both disabled and enabled-empty
blitter fixtures on each model. All four returned the original CRC and
surface after two full reset pulses, 20 verified PCI changes, 16 peer
controller writes and two translation invalidations. All four also
reported `firmware_excluded=0`, `bar_retired=0` and `l3_writeback=0`.
These fields limit what can be inferred from success. They do not
authorize discarding the reset or peer controls. In both Air models,
[forced failures](../../tools/intel_scanout_faults.py) at peer activation,
pending downstream traffic and lost PCI writes stopped at progress
57, 58 and 59 respectively, before a reset pulse or plane arm.
Both desktop suites exercised 22 modes, including fault retention.

Replaying all 15 Pro archives at `38aeff887` found zero grants. That
review deliberately cannot grant ownership. The evidence behind the
decision is specific.

* The held survey `93420046c87e5a28` verified six walks with all six
  allocations held. The disabled blitter was sealed by software.
  No private address was bound or fetched by the GPU. Both SSD samples
  showed active command-list and receive engines. The shared translation
  samples were off, with 23 other bus-master enables. This describes
  capability and does not establish interfering traffic.
* `e94df44528f72134` recorded an enabled-empty firmware queue. Its
  preserved ring and five observations supply no stop or retirement.
  Do not combine the two boots into a single ownership interval.
* A new display owner must also control console and service access.
  The Air's early CPU token, private writer views and pinned desktop
  lease are useful precedents. Synthetic VMM protection and cross-CPU
  invalidation tests do not confer ownership over external writers.

Reproduce the host checks from the Home acceptance branch.

```sh
make test-intel-gt-scanout test-intel-gt-air71-scanout test-intel-gt-desktop test-intel-gt-air71-desktop
make test-intel-peer-dma-control test-intel-peer-pci-hold test-pro121-private test-pro121-mapping test-pro121-pipeline
PYTHONPATH=tools python3 -B -m unittest test_pro121_exclusion test_pro121_ssd_firmware test_pro121_vtd test_bcm43602_inventory
```

Run `python3 -B tools/pro121_flip_evidence.py ../hardware-macbookpro12-1`
with the recorded Pro archives and the source of PR #672 at `38aeff887`.
The hardware observations above are historical. This review ran no
guest, installed no image and issued no native hardware operation.

## December 24 decision

Test an admission decision in RAM before adding a native writer. Keep
the source of each assurance explicit. Require a single live generation
covering firmware scope, submission exclusion, prior work, peer protection,
driver-owned ranges and CPU access before taking the binding baseline.
Separate authorization to bind from evidence collected after binding.
Require a protected round trip to qualify the first display fetch. A failed
invalidation, missing latch or uncertain return retains the affected
memory and prevents reuse. For a clean refusal before any write, leave
Home on the inherited display.

Under the present constraints neither Pro queue state can enter the
Air takeover. A new decision requires an independently enforceable early
ownership path that leaves the SSD running, Wi-Fi fenced and both
remappers unchanged. No number of additional quiet samples, geometry
tiers or simulated grants can supply that path.

## DMA reassessment on December 25

**Use the same runtime trust model as the Airs as the design target,
conditional on an equivalent takeover.** There is no evidence that the
162b display, panel size, six physical runs or high addresses require
stronger ongoing peer isolation for double buffering. The Pro's strict
[post-exit experiment](macbookpro12-1-early-ownership.md#post-efi-admission-on-december-25)
models a stronger guarantee through the last flip and teardown. Keep it
as a containment test. Its permanent external holds are not established
Air desktop requirements. This conclusion changes no native permission.

### Follow the lifetime of the first image

The relevant Air table builders, peer, reset, native flip and desktop
implementations agree between `ea2dfc1e4` and main `df3c86d9c`. The
recent DP work did not replace this Home takeover. Both models use
the following sequence.

| Phase | What the current Air driver relies on | Implication for this Pro |
| --- | --- | --- |
| Before reset | The [seed path](../../kernel/src/drivers/intel_gt_seed_dma.inc) switches the include-all unit from the disabled firmware configuration to temporary identity tables with denied regions. It drains memory, then the [device owner](../../kernel/src/drivers/intel_gt_device.inc) invokes the downstream stop. | A graphics-only remapper would leave the shared path untouched. Stopping just the downstream devices would also omit part of this sequence. |
| Reset and first display test | Ten downstream masters are held off. A new engine epoch, preserved original plane, guarded mappings, one private image, forward and return latches and CRC recovery are checked. | Neither a disabled nor an enabled-empty inherited ring is a post-reset epoch. Matching EFI endpoints cannot substitute. |
| Handback | The downstream functions return while the temporary tables are active. The driver restores the firmware remapper state. [Seed return](../../kernel/src/drivers/intel_display_probe.c) checks the receipts before Home reservation. | A trial that displays a private image but fails to restore the PCI and DMA state has not qualified the desktop. |
| Home | [Reservation](../../kernel/src/drivers/intel_gt_desktop.inc) retains the first image and allocates the second **after** seed return. [Binding and rotation](../../kernel/src/drivers/intel_bdw_desktop.inc) use driver-owned mappings and a pinned display lease. | A future Pro runtime could follow this arrangement under the same cooperative platform and driver assumptions. A verified starting state and a clean transfer to ordinary device drivers are still missing. |

The interval that needs special attention is **initial acquisition**.
Air Home still depends on allocator discipline, exclusive graphics
submission, verified CPU and GPU aliases, compatible caching, stable
readers and verified retirement before reusing an old front. It relies
on firmware and other drivers respecting their assigned memory. It
does not maintain a hardware barrier against arbitrary DMA or SMM.
The Air implementation itself reports `firmware_excluded=0`,
`bar_retired=0` and `l3_writeback=0` on its successful host path.
Neither observation-only monitoring nor a successful Air boot proves
those stronger guarantees.

### Check what the temporary tables actually cover

The [host walker](../../tools/pro121_early/air_roots.c) constructs the
unmodified Air7,1 and Air7,2 roots using the scanout adapter's RAM
layout. It runs the driver's complete table checker, then separately
walks the leaves for the 24 PCI IDs at indices 2 through 25. These
are table lookups, independent of whether a requester can currently
initiate DMA. Graphics has a separate unit.

* Both roots deny the table arena, first image (1,184 or 1,484 pages),
  graphics reserved range, aperture and register BARs. Both reject the
  4,160-page Pro geometry. The page just beyond the first allocation
  is identity mapped in these examples. No location for a future
  second allocation is inferred.
* All 8,320 high pages at the six **synthetic Pro addresses** have
  read/write identity leaves for all 24 IDs in both Air roots. No
  actual Air buffer was placed there. An unchanged Air root would
  omit the Pro's required early exclusion even if the host accepted
  its inventory. Any equivalent first-image barrier must cover its
  own backing, including fetch tail and padding.
* The [fault replay](../../tools/pro121_early/air_parity.py) ran both
  queue states on each Air model. All four positive controls restored
  peer state after 20 downstream and 16 remapper writes. Losing
  activation write 6 stopped at progress 57. Losing downstream write
  8 (SSD) or 9 (Wi-Fi) stopped at 59. All twelve failures preceded
  both reset pulses and any plane arm. These are dependencies of this
  implementation. They do not prove every possible takeover must use
  the same register operations.

On this Pro, Wi-Fi at 03:00.0 already has bus mastering off (Command 2).
The [Air transition](../../kernel/src/drivers/intel_gt_downstream.inc)
requires all ten initially enabled and restores the original commands.
Keep Wi-Fi fenced. AHCI at 04:00.0 has Command 6. Its engine samples
showed command and receive running. Clearing PCI bus mastering would
remove access while those engines are running. It is distinct from an
orderly AHCI stop. Matching the Air7,2 Samsung device ID does not prove
the same inherited state or uninterrupted operation across the switch.

### Decision for a Pro design

Separate the early proof from the desktop lease. First qualify **one**
private image and a reversible return under a bounded owner. A future
implementation would need equivalent control of submissions, outstanding
work, peer access to that image and the graphics path, and restoration.
Retain the original plane, ring, CPU and DMA reservations on uncertainty.
Only a clean, same-boot handback could admit ordinary driver ownership,
a second allocation and rotation without the early hardware barrier.
The Pro still needs its own 39-bit mapping, alias, cache and panel checks.

With no shared switch, SSD interruption or native reset allowed, the
current Air procedure is unavailable. The [host handback experiment](#single-image-handback-in-ram) tests
the phase boundary under explicit assumptions. A successful simulation
cannot authorize a physical write.

Reproduce after building both host adapters with the Air targets above.

```sh
python3 -IB tools/pro121_early/air_parity.py
SANITIZE=1 python3 -IB tools/pro121_early/air_parity.py
```

The sanitizer option instruments the new table walker and builders.
The two scanout adapters use their normal host builds.

### Single-image handback in RAM

The [host owner](../../tools/pro121_early/handback.h) exercises a second
policy alongside the original continuous two-image DMA test. It uses
the same pinned PCI and PMM code from #681 and Broadwell presenter from
#672. The two policies run in separate processes.

1. The simulated post-EFI provider must cover the first arena, graphics
   controls, mappings, original, ring and owner memory across all 28
   routes. The second arena must have zero bounds and no grant or drain
   receipt. The peer and five-engine completion checks still apply.
2. Assign three tagged runs above 4 GiB to A. The
   [checkout](../../tools/pro121_early/seed_image.h) claims one GPU-only
   range, checks cache types, maps 4,160 pages and compares device bytes
   with a known pattern. The shared Broadwell code arms and polls both
   the forward flip and rollback. Each latch needs two further frame
   checks, the expected simulated scanout and a separate reader receipt.
   Restore all entries and verify the translation copy before releasing
   the temporary range.
3. Revoke the external provider. On a serialized CPU, renew the display
   epoch and all four PCI claim generations. Recheck the same boot,
   engine census, complete GGTT, inherited image, 64 KiB ring, A's
   physical runs and pattern. Preserve the objects across the transition.
   Reinitializing the fixture here could hide corruption.
4. Only now allocate B. Both slots require the independent cooperative
   provider assumed by the hosted desktop. Check the two 4,160-page
   bindings, six moving-window updates, reader retirement before reuse
   and final restoration. Retain backing and claims on uncertainty.

The alternate path uses tagged PMM allocations directly. The pinned
DMA broker accepts new mappings only during setup. Its stronger
two-image test still checks broker pinning and completion. The alternate
test assumes serialized software allocation and independent cooperative
ownership of firmware, engines, DMA, readers and cache at runtime.
The temporary lease cannot supply these assurances after revocation.
Tagged pages cannot block arbitrary DMA. The modeled fetch comparison,
translation copies and reader receipts exercise ordering in RAM. Physical
pipe CRC, invalidation and reader completion still need native evidence.

Run both policies from the repository root.

```sh
make test-pro121-early-owner
SANITIZE=1 make test-pro121-early-owner
```
