# MacBookPro12,1 Broadwell reset admission

20 December 2026 · SrvrOS `d94a1bcaf` · Air integration `86f982578`

**Keep the inherited panel running. No reset is admissible on the Pro
with the evidence available.** The smallest useful next step is to
model admission through the first possible write. A plane flip and a
GT reset serve different purposes. A flip between already owned,
displayable images need not reset the engines. Our two simulated
4,160-page images still require new global translations and exclusive
ownership of their users. Reset alone cannot supply either.

## What Ubuntu actually attempts

The [Ubuntu memory audit](macbookpro12-1-i915.md) identifies the source
and machine. Rechecked the archived source manifest for Ubuntu
7.0.0-48.48-generic (7.0.14). The local `gt/intel_reset.c` SHA256 is
`91e3eaccd289c3c23710b8d1455d960bd10b0bf4d62f48669d95cdd960a66c99`.
Line numbers below refer to the Ubuntu tree. Links point to upstream
v7.0 for comparison.

1. The [PCI tables](https://github.com/torvalds/linux/blob/v7.0/drivers/gpu/drm/i915/i915_pci.c)
   select Broadwell GT3 for 8086:162b. Linux exposes rcs0, vcs0,
   vcs1, vecs0 and bcs0 on this Pro. Count both video engines.
   [GT MMIO initialization](https://github.com/torvalds/linux/blob/v7.0/drivers/gpu/drm/i915/gt/intel_gt.c)
   sets up clock, microcontroller MMIO, topology, register steering
   and engine descriptors before sanitization.
2. [Driver probe](https://github.com/torvalds/linux/blob/v7.0/drivers/gpu/drm/i915/i915_driver.c)
   (206–214, 343–352, 503–533, 863–867) calls sanitize_gpu on the
   display-preserving path before GGTT probe, GGTT hardware init and
   the later pci_set_master call. That ordering says nothing about
   the inherited bus-master bit. The caller discards the reset return.
   A working Ubuntu desktop cannot certify successful reset at probe.
3. [Uncore](https://github.com/torvalds/linux/blob/v7.0/drivers/gpu/drm/i915/intel_uncore.c)
   (2226) uses the Broadwell multithread forcewake request, Haswell
   acknowledgement and thread-status check. The [reset path](https://github.com/torvalds/linux/blob/v7.0/drivers/gpu/drm/i915/gt/intel_reset.c)
   (267–337, 561–657, 765–795, 1311) holds all forcewake domains
   across attempts and the IRQ-saving uncore lock within each Gen8
   attempt. Normal preparation requests ready on each engine with
   a 700 µs wait. Linux can accept pre-existing ready, handle
   catastrophic error specially and proceed on a non-ready retry.
   All-engine timeout permits up to three attempts. Exclude those
   exceptions from the proposed Pro model.
4. ALL_ENGINES selects the full domain. Linux issues two pulses on
   this generation, each waiting up to 2,000 µs for hardware clear,
   delays 50 µs for register stability and cancels engine requests.
   The second pulse follows a successful first acknowledgement.
   This is a Linux workaround also used on Broadwell. The
   [Intel register reference](https://cdrdv2-public.intel.com/690789/intel-gfx-prm-osrc-bdw-vol-02c-commandreference-registers.pdf#page=651)
   (volume 2c, printed pp. 609–610) defines full soft reset as
   GDRST bit 0 at 0x941c, blitter alone as bit 3 and clearing as
   hardware-controlled. It does not specify two pulses as a DMA fence.

## Both Air desktops require exclusion before the pulse

Trace the scanout flag chain in the [Makefile](../../Makefile) through
EARLY and SEED_DMA. The [wake adapter](../../kernel/src/drivers/intel_gt_wake.inc)
uses a state-aware ring transition and the [bootstrap adapter](../../kernel/src/drivers/intel_gt_bootstrap_trial.inc).
The standalone wake, BCS-only and reset-only diagnostics have smaller
scopes. Their success cannot stand in for a desktop takeover.

| Evidence | What transfers to a Pro model | Machine-specific dependency |
|---|---|---|
| [Air7,1](macbookair7-1.md), round trip 1eecdb37021ff9ff | Two pulses, both plane latches, panel CRC restored, surface zero recovered | Disabled entry ring, Air7,1 EFI recipe and subsystem 011a:106b, verified PCI transitions and DMA restoration |
| [Air7,2](macbookair7-2-current.md), wire9 and CPU-image trials | Two pulses, five cancellations, 32 fences and display backing checked | Air requester inventory, HDA parent, remapper drain and System Agent invalidation |
| Pro | Both inherited BCS states observed with software port closed | 162b, different requester inventory, active AHCI, no continuously protected translation interval |

The [Air7,2 display-only round trip](../intel-tearfree-roadmap.md#post-efi-display-only-flip-on-air72)
in f69b7e1b56d7ee8d used CPU-rendered pixels but still reset the GT
and kept peer translation active through presentation. Its firmware
assumption is cooperative EFI exit. A steady SMI count cannot prove
that assumption. The two Air builds select different identity tables
through intel_peer_dma_build_air71_scanout_identity and
intel_peer_dma_build_air_scanout_identity.

The Air7,1 BCS idle experiment in integration is a separate conditional
wake path. Its ring transition and new census do not convert a Pro
observation into a stopped queue. Both desktop adapters construct a
1626 binding. The [reset core](../../kernel/diagnostics/intel_bdw_gt_bootstrap.c)
independently checks that ID. Never substitute 1626 on the Pro.

The ordering matters. The desktop [peer setup](../../kernel/src/drivers/intel_gt_device.inc)
drains the peer unit and starts seed DMA protection *before* reset.
[seed_reset_bound](../../kernel/src/drivers/intel_gt_seed_dma.inc)
requires an active controller, matching root and inventory, firmware
and SMI checks, and downstream verification before each pulse and
again at closure. Post-reset memory maintenance is a separate step.
Skipping the pre-reset protection because Linux exempts graphics from
DMA remapping would remove the peer guarantee. Switching the shared
unit would affect the [running SSD](macbookpro12-1-vtd.md).

## What the Pro logs already answer

Replayed each archived session independently with
`tools/pro121_exclusion.py --require-peers --release RELEASE SESSION`.
In [traffic packets](../../kernel/src/drivers/pro121_traffic.inc) the
zero-based word 18 is GDRST. It brackets the completion census.

| Release | Session | Enabled mask | GDRST before / after | Software BCS seal |
|---|---|---:|---|---|
| 6008690d3e1cfb1d | 000662f39709d973-00 | 16 | 0 / 0 | yes |
| b79a37ce661aa30c | 000662f3c51cf31b-00 | 0 | 0 / 0 | yes |
| 3efb02c544bd2fb6 | 000662f3f527ab7e-00 | 0 | 0 / 0 | yes |

All three show no pending queue, flip wait or pending TLB operation.
The [92-read census](../../kernel/src/drivers/pro121_completion.inc)
samples engine offset 0x2d0, **not** RESET_CTL at 0xd0. Neither
GDRST sample proves readiness. All three lack continuous firmware
exclusion, display-audio exclusion, peer destination isolation and
peer write retirement. The separate EFI continuity replay of
c52f5528e7050136 returns zero grants. Never join those boots to
manufacture a continuous owner.

I applied the [takeover observer's geometry predicate](../../kernel/src/drivers/intel_takeover_preflight.c)
to both queue passes per boot. The disabled captures each match
0x1f twice. The enabled capture matches 0x0f twice. Its blitter has
empty head and tail but START 0x03eef000 and CTL 0xf001. Even five
clear controls would leave that capture outside the observer's
quiescent profile. Keep GGTT pages [16111,16127) and their 64 KiB
backing protected in both cases.

## Minimum proposed Pro model

1. Bind a single 162b owner to the CPU root, time bounds, PCI
   identity, display and HDA leases, UC register aliases, wake
   acknowledgement, thread status and current engine generation.
   Capture the original plane, live surface, panel, all 32 detiling
   fences, full X fence [0,8704), backing and queue reservation.
   Keep console and aperture writers excluded during any modeled
   uncertainty. No modeset, PCI function reset, context submission
   or framebuffer write is needed to evaluate admission.
2. Reuse the [six-word observation](../intel-takeover-preflight.md)
   under the same wake lease after the completion census. Take two
   ordered samples of RCS 0x20d0, VCS0 0x120d0, VECS 0x1a0d0,
   VCS1 0x1c0d0, BCS 0x220d0 and GDRST 0x941c. Preserve upper
   masks. Reject missing, floating, changing or busy values for
   admission. Clear means no observed request. Ready would need
   a separate owned handshake. The existing Pro engine and reset
   pages cover these offsets.
3. Require continuous firmware, peer, display-audio and submission
   exclusion before any modeled write. Refuse enabled BCS until
   an independently qualified stop and fresh census exist. Verify
   requester inhibition, outstanding traffic and peer protection
   separately. The current records must stop here or earlier.
4. Only with synthetic proofs, exercise the Air protocol. Require
   five fresh clear controls, request each once and verify low 16
   bits equal 3. The adapter caps preparation at 256 polls and
   10 ms per engine. Validate fences and clear GDRST again. Advance
   the engine generation once before the first possible pulse.
   Require two separately acknowledged full pulses, each bounded
   by 256 polls and 10 ms, then at least 50 µs settling. Never
   issue the next pulse after an ambiguous write or timeout.
5. Verify clear domain and controls. Restore only exactly cleared
   fences from the owned baseline using posted readbacks. Reject
   unexpected nonzero changes. Cancel the five owned requests in
   reverse order, revalidate all 32 fences, display, HDA, backing
   and a fresh post-reset census. An uncertain transition retains
   the owner and pinned resources. Never resume on a stale receipt.
   Even success grants zero GGTT writes pending independent reader,
   cache, DMA and invalidation proofs.

The next useful test is fault injection against these three archived
boots, including loss of the owner between samples. The first
new physical data worth collecting would be the two read-only
six-word samples. They cannot resolve the peer or firmware gaps.
