# MacBookPro12,1 display ownership compared with Air7,1 and Air7,2

Reviewed 2026-12-24. **Keep native binding and flipping closed.** Both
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

## Next decision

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
