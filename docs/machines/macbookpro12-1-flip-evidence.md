# MacBookPro12,1 private scanout evidence · 2026-12-24

**Native page flipping remains blocked.** The [held reader survey](#held-reader-survey)
verified that the same six RAM allocations stayed live through the reader
observations and post-wake checks. Both surfaces remained unbound. No
capture proves device visibility, prior reader retirement or continuous
exclusive ownership.

## Reproduce the review

From SrvrOS with the local archives available, run

```sh
python3 tools/pro121_flip_evidence.py ../hardware-macbookpro12-1
make test-pro121-private-desktop
```

The fifteen-boot [offline review](../../tools/pro121_flip_evidence.py) checks the launch
and return records, distinct sessions and return boot IDs, workspace hashes,
cumulative snapshot boundaries and pinned exit digests. It replays the
existing decoders against the same bytes. Success means that the archived
observations were reproduced. The output always denies admission. The
host test needs no archives and cannot supply hardware evidence.

| Archive | Physical observation | Limit |
| --- | --- | --- |
| `shapes-9c3c012beb99385f`, session `0006635bd52e1ec0-00` | [Tiles-first and matched replay](#native-matched-shape-result) checked 2,234 updates. | Private CPU updates only. No universal screen-area threshold. |
| `damage-d870fe48f73f6717`, session `0006635b5a15e5eb-00` | [Recorded desktop replay](#native-recorded-damage-result) on both slots. All 1,272 updates checked. | Hybrid ran first. Separate synthetic stress cases. No live presentation. |
| `hybrid-7ccfd60833f6eb64`, session `0006635a117e873b-00` | [Hybrid CPU timings](#native-hybrid-update-result) include six additional slot transitions. | No scanout from either private buffer. |
| `paths-ac4aeecf98cb8298`, session `0006635977f0b42b-00` | [Complete CPU update timings](#native-complete-update-result) include tracking, copying and flushing. | Both images unbound. No live presentation or GPU readback. |
| `balance-4b2de416729cf788`, session `00066358cdc67ce5-00` | [Alternating measurements](#native-alternating-flush-result) on both buffers. Selective flushing won every partial-update pair. | One synthetic workload on one boot. No device readback. |
| `select-eb34a1772b059b4e`, session `0006635858a22403-00` | [Nine paired flush measurements](#native-selective-flush-result) across both private buffers. All CPU checks passed. | Fixed order, one sample per policy and case. No device readback. |
| `publish-20b7a3f05bfc12c0`, session `00066358113397a5-00` | [Two patterns per private buffer](#native-cpu-publication-result). All 4,000 primary entries carried low bits 0x001. | CPU readback only. No GPU binding or display readback. |
| `pat-eb7f90cfdd1a7c34`, session `0006635713f0e927-00` | [Eight graphics PAT reads](#broadwell-graphics-pat-observation) matched both documented default words across the held reader survey. | Disabled blitter. No proof of active scanout policy or cache visibility. |
| `held-93420046c87e5a28`, session `000663566f7d8317-00` | Three CPU cache observations and six private GGTT walks. Both reader samples preceded release of all six allocations. | Disabled blitter. No private image fetch or reader retirement proved. |
| `fourth-5867ae203e463aa4`, session `000663519677c4da-00` | Two unbound write-back surfaces, 8,192,000 pixels checked by CPU, 320 tail pages, four table passes and 8,320 shadow entries restored. All six releases precede `pro121-gt: enter`. | No hardware binding, GPU readback, flip or common protected lifetime. The pair's `retired=1` applies to the RAM model only. |
| Same desktop boot | Two samples, 92 reads, five engines with no pending translation requests or flip waits. Primary active. No invalidations issued. | All eight [completion obligations](../../kernel/include/srvros/intel_completion_audit.h) open (`0xff`). Quiet samples give no completion fence. |
| `stream-7808a276ec364cc6`, `compare-7431edf0a2f5341f`, `linear-e94df44528f72134` | Five observations each. The first two preserved a disabled blitter and the third preserved an enabled, empty queue. All reserved the same 64 KiB ring. | Neither queue state excludes firmware or peers. Each boot independently reported zero grants. |
| `psr-dry-b2b455c25ea517ed` | Paired seven-register reader profile matched, including disabled VGA, FBC and PSR. 112 PSR observations, zero writes or grants. | Transient reader changes outside the samples remain possible. |
| Desktop DMA observation | 23 other bus-master enables on the Wi-Fi isolation path, translation off. | Enable bits describe capability. They neither measure traffic nor prove that a destination is protected. |

## Native cache inventory result

Release `a5fd425aab55b9ec` passed both checkpoints while the same six
allocations were held. The review checks the cache receipt against
those same archived bytes. To replay just this observation, run

```sh
python3 tools/pro121_cache_trial.py --replay ../hardware-macbookpro12-1/cache-a5fd425aab55b9ec/session-00066353abdd0a3f-00 a5fd425aab55b9ec
```

| Check | Before CPU fill | After CPU readback |
| --- | --- | --- |
| CPU inventory duration | 8,424 µs | 8,331 µs |
| Private pages with one supervisor WB mapping, PAT index 0 | 8,320 | 8,320 |
| GGTT table pages without a CPU mapping | 35 | 35 |
| Control pages without a CPU mapping | 2 | 2 |
| Strict UC candidates across all 37 pages | 3, 6, 7 | 3, 6, 7 |

The recorded x86 PAT was `0x0000010500070406`. The strict mask was
`0xc8` and the effective UC mask was `0xdf`. Index 2 selects UC−.
It gave effective UC on the sampled ranges but failed the strict
rule. No writer leaf was created or tested. No index has been
selected for live use. Both checkpoints saw identical cache state
and run attributes. Each run used a large page with NX clear. The
observation does not imply separate page-level write or execute
protection for the buffers.

Four complete GGTT walks found no drift or references to the private
frames. All 8,320 **RAM shadow** entries were restored and all six
allocations were released. The 64 KiB blitter ring stayed protected.
The observer issued no GPU wake, write, binding, flip or grant.
The next prerequisite is enforceable exclusion of other writers and
readers before taking a protected baseline. These observations cannot
prove continuous exclusion or device-visible pixel contents.

## Device visibility and reader retirement

The three pinned private-pair boots recorded **no device readback of
either private image**. All kept the pages unbound. The
[offline review](../../tools/pro121_flip_evidence.py) checks the actual
per-boot record order and emits `slot_coverage` for each. The data cannot
be joined across boots to produce a completion.

| Evidence | Slot A | Slot B |
| --- | --- | --- |
| Unbound CPU cache boot | Runs 0–2, 4,160 WB pages twice | Runs 3–5, 4,160 WB pages twice |
| Displayable data and padding | 4,000 + 160 pages | 4,000 + 160 pages |
| Device readbacks or flips | 0 | 0 |
| Held survey CPU cache checks | 4,160 WB pages three times | 4,160 WB pages three times |
| Engine completion observations while held in the new survey | 2 | 2 |
| Earlier desktop boot | Both engine samples followed release | Both engine samples followed release |

The [private allocator](../../kernel/src/drivers/pro121_private.inc)
finishes the CPU fill and inverse tile readback between its checkpoints.
In the earlier desktop profile, the second successful scan returns
the RAM before the phase 6 log. The held profile defers that return
until the third cache check after wake cleanup.
The [pair report](../../kernel/src/drivers/pro121_pair.inc) describes
retirement of a shadow vector in kernel memory. In the earlier desktop profile the 92 register
reads after release spanned 21,832 µs. They showed no pending translation requests
or flip waits. All eight completion obligations remained open, including
prefetch, pipeline, cache and prior flip retirement. The separate cache
image omits GT wake entirely.

### What the shared path needs

* **CPU publication.** The [Air adapter](../../kernel/src/drivers/intel_gt_desktop.inc)
  flushes 64 lines per 4 KiB tile and uses MFENCE. It also initializes
  and flushes the full private allocation before use. In Linux v6.12,
  [i915 GEM display preparation](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/i915/gem/i915_gem_domain.c#L88-L112)
  explicitly handles dirty CPU data. Its [display pinning path](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/i915/gem/i915_gem_domain.c#L395-L426)
  chooses a cache level with device-specific support. CPU write-back
  alias checks alone leave display visibility unmeasured.
* **GT policy and translations.** Linux's [Gen8 GGTT encoder](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/i915/gt/intel_ggtt.c#L277-L287)
  does not encode the supplied PAT index in a Broadwell system-RAM
  entry. The [private PAT setup](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/i915/gt/intel_gtt.c#L604-L631)
  is separate. The recorded x86 PAT cannot identify the inherited GT
  state. A translation invalidation can succeed while a pixel cache
  still contains old data. Keep the five-engine flush and retirement
  requirements independent of both System Agent and GT TLB completion.
* **Reader release.** The [shared desktop](../../kernel/src/drivers/intel_bdw_desktop.inc)
  verifies programmed and live addresses, a frame transition, and a
  fresh event or a bounded refresh hold. Linux [waits for flip completion](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/i915/display/intel_display.c#L6918-L6940)
  within its own atomic commit and interrupt lifecycle. Neither approach
  supplies evidence about independent firmware or engine readers on
  this Pro. Do not infer those readers have drained from an idle bit,
  flip event, timer or stable register samples alone.

### Hosted checks

Run `make -j2 test-pro121-private-desktop`. The [device model](../../tools/pro121_device_model.h)
stores CPU bytes, queued writebacks and display-visible bytes separately.
A flush captures the current tile. The fence moves only queued lines.
The test resolves synthetic cached translations and compares the complete
device image, including padding, before arm. The external pixel oracle
reads the device copy. A second comparison covers both private members
of a rotation before dropping the previous reader. These full comparisons
are host assertions about simulated memory, without a native equivalent.

A request pins the target alongside the old front. The simulated reader
reply must match the reservation epoch, flip sequence, direction, image
versions and separate flush and retirement masks for each slot. The test
checks again after event acknowledgement and plane revalidation. The two
hooks compile only in the hosted Pro model. Engine assurances remain
explicit simulator inputs. The model tests the consequences of losing
one. It cannot generate a completion fence for the laptop.

| Modes | Fault or delay, applied to both slots | Expected result |
| --- | --- | --- |
| 56 | Omit one 64-byte line at each end of all three bands | Refuse the arm |
| 57–60 | Missing fence, stale data, stale padding, or replay with identical pixels | Refuse the arm |
| 61 | Old reader lasts three refreshes past latch | Wait, reuse after completion, verify pixels and restore |
| 62–68 | Missing, mismatched or changed reader reply, including original return and no-event fallback | Retain both allocations |
| 69–70 | Omit one engine retirement or flush bit per slot and engine | Retain both allocations |
| 71 | Change target bytes after arm | Refuse old-reader release even after event acknowledgement |

### Next physical evidence boundary

The held survey closes the allocation-lifetime gap for the disabled
blitter. The enabled-empty state has separate native observations and a
simulated held test. No single held capture yet covers that state.
Repeated quiet samples alone cannot establish exclusive ownership.

The [dedicated PAT observation](#broadwell-graphics-pat-observation)
checks the cache register page independently of the passive inventory.
The ordinary wake recipe still uses CPU PAT index 2 for this page.
Only the opt-in observation substitutes a verified strict UC view.

Testing real pixel visibility requires an independent consumer of known
data from each bound surface and an owned path to retire the consumer.
For example, [i915 pipe CRC collection](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/i915/display/intel_pipe_crc.c#L550-L609)
programs display state. It is outside this read-only investigation and
would not verify padding or engine retirement. No additional GT reads,
CRC programming, hardware binding or physical boot was performed.

## Paired software ownership

The [host provider](../../tools/pro121_pair_ownership.h) models one
serialized lifetime for both 16.25 MiB private surfaces. The real
SrvrOS boot gate supplies a fresh generation on each acquisition.
The registry protects the original framebuffer and seals the 16-page
blitter ring. It reserves both GPU spans with full-length loans.
The provider binds their four serials, the display epoch, CPU root,
six physical runs and CPU pointers before setting up either simulated
writer view. Neither the display epoch alone nor a previous generation
can authorize the next pair.

The provider starts empty. The test explicitly supplies firmware, engine,
DMA, display reader and cache assurances for each slot. Every simulated
outside client must participate. The guard checks both slots together.
Only under that guard does the adapter search the full table for aliases
and record both original vectors. The pair stays reserved across scheduler
checkpoints, binding, invalidation, drawing and return to the original
display. Release requires both vectors restored, simulated reader retirement,
matching translations and a final alias check.

Mode 28 tests all 1,024 pairs of assurance masks, individual missing
rights, gate contention, partial rollback and stale generations. Modes
46–55 inject a loss followed by immediate restoration of the sampled
rights. Each test starts a new process. The source permanently records
the loss against that generation. At the next guard, work stops and
both reservations and all six runs remain held.

| Modes | Simulated interruption |
| --- | --- |
| 46–47 | Between the two baselines and between the two binding passes |
| 48–49 | System Agent and engine invalidation |
| 50–51 | Last tile of a row and first flip arm |
| 52–53 | Waiting for the flip and returning to the original |
| 54–55 | Between restoration passes and just before release |

The fixture assumes trusted serialization and immediate loss notification.
The copy guard runs at tile-row boundaries. A real asynchronous writer
could act inside a row or between any guard and its operation. Polling
cannot provide exclusion. The native adapter has no broker for such
writers. The review therefore reports zero grants, even when the PAT
and both sets of CPU aliases match. No native provider can be inferred
by combining multiple sessions.

## CPU exclusion for the private pair

Run `make test-pro121-pair-vmm` to exercise the
[host fixture](../../tools/test_pro121_pair_vmm.c) against the SrvrOS
mapping APIs and whole-root walker. This is a **no-access interval**
for CPU0. It is separate from the drawing simulation. No code can draw
through the removed mappings. No native kernel behavior has changed.

The test uses a single synthetic 39-bit root with interrupts excluded.
Each of the six test runs lies inside a distinct writable supervisor
1 GiB leaf with NX clear and PAT 0. The measured boot established one
large leaf per run. It did not establish six distinct physical leaves
or the synthetic addresses. The model rejects other source attributes
and assumes fixed, private page-table storage with no hardware updates
to accessed or dirty bits.

1. Acquire a fresh VMM guard for the simulated reserved spare, all
   2,048 GGTT pages, two invalidation controls, the fence and primary
   control pages. Pin against early close. Check both runs of each
   inventory batch under this one generation.
2. Build six directories and 18 leaf tables before publishing any.
   Initially preserve all translations. Then clear exactly the
   8,320 private entries, including fetch tails and padding. Verify
   whole-root absence. Compare all 1,572,864 page translations across
   the six 1 GiB regions and verify neighboring permissions.
3. The additional host filter in the VMM mutation gate permits one
   preallocated scratch VA for unrelated RAM. Exercise the immediate
   neighbor of every run. Refuse creation of roots, private aliases,
   replacement of direct mappings and competing access to the
   mapping pages. No other CPU or suspended root participates.
4. Restore the small leaves first. Verify, merge and compare all six
   original entries before dropping the guard. At each of the four
   transitions require a modeled invalidation acknowledgement and an
   independent per-page comparison of cached translations and leaf size.
   A missing acknowledgement, stale translation, alias, partial removal,
   permission change or context loss retains the guard and table storage.

The test covers both desktop and shadow table layouts by excluding the
whole GGTT. A new reference could otherwise appear in an unrelated
entry. This guard cannot control indexed port I/O, direct table writes
outside the VMM, hidden firmware, external DMA or cached device
translations. The following guest test exercises CPU faults and local
invalidation. A live desktop still needs a bounded writer lifetime for
the back buffer.

## Single-CPU guest faults and restoration

Run `make vm-pro121-pair` on the Linux development host. This builds
only a [standalone diagnostic](../../kernel/diagnostics/pro121_pair_vm.inc)
and runs a disposable Q35 guest with OVMF, a synthetic 8 MiB ivshmem
table, no passthrough and no network. The tested configuration used
KVM, 2,560 MiB guest RAM and 1 GiB below the PCI gap. It requires
1 GiB page support and the expected Limine high-memory mapping. A
different layout must refuse the trial.

The guest places the six runs above 4 GiB in a **shared** 1 GiB
direct-map leaf. Each slot has 1,400 + 1,400 + 1,360 pages, with
one extra allocated neighbor on each end of each run. Only the
guest CPU accesses these pages. The fixture fills each 64-bit word
with an address-dependent value and reserves 19 additional page-table
frames, one directory and 18 leaf tables.

* First split the warmed supervisor mapping without changing its
  translations. Check the leaf attributes and all contents. Reload
  CR3 after each size change with PCID and global target leaves
  excluded. Use INVLPG after clearing or replacing each 4 KiB entry.
* After removal require 8,320 read and 8,320 write faults. The
  [private handler](../../kernel/diagnostics/pro121_window_fault.S)
  checks the faulting instruction, CR2 and the exact error code.
  Absent reads require 0, absent writes 2 and protected writes 3.
  An unexpected success or fault fails the run.
* Keep the same exclusion pin across two ordered passes over all
  2,048 synthetic GGTT pages. Each visit has one supervisor read-only
  view. Check the protected write fault and both absent faults after
  revocation. The harness also compares the entire table file after
  every guest. The three preliminary sentinel visits account for
  the other three of 4,099 revocations.
* Verify both private spans are still absent and all 12 guard pages
  are intact. Refill the small leaves, verify the data, restore the
  original large entry and compare all 32.5 MiB and neighbors again.
  Check the table allocation is detached before dropping the guard.
  Require the free-frame count to recover exactly.

The five boots cover normal completion, wrong CPU count, omission
of the second slot's last padding page during removal and restoration,
and an altered synthetic table digest. Both omission cases run the
same whole-root checks as the successful path and stop with the
pair and table storage held through guest exit. The altered input
case is a read-only comparison and rejects the digest after cleanup.

The single-CPU test covers local faults and restoration. It cannot
establish remote invalidation or device visibility.

## Two-CPU guest invalidation and reuse

Run `make -j2 vm-pro121-pair-ipi` separately from other builds or VM
tests. The [peer diagnostic](../../kernel/diagnostics/pro121_pair_peer.inc)
uses the same synthetic BAR and six runs, with CPU0 as the only page
table and allocator writer. CPU1 runs the xAPIC interrupt receiver on
the same root. This target has no production or native entry point.

The two-CPU boot reported the high GiB as usable but left its direct-map
slot empty. The guest accepts an existing matching large mapping or
builds a temporary leaf in a zero slot. The latter requires 1 GiB page
support, an aligned address, a whole usable GiB, free allocator tags
and exact whole-root absence checks for all 262,144 frames. No partial
mapping is replaced. Both CPUs reload CR3 and verify the initial state
at teardown. For a temporary leaf, each CPU must fault on reads and
writes in all six runs after removal. CPU0 repeats the whole vacancy
check before continuing.

1. CPU1 reads all private pages under the large and split mappings.
   Immediately before CPU0 clears the first entry in each buffer, CPU1
   reads that page again. It then probes after the clear and before
   notification. A stale read demonstrates why the interrupt matters.
   Early eviction is also legal. Neither observation authorizes reuse.
2. CPU1 executes INVLPG on all 8,320 addresses and verifies both fault
   codes on every page. It repeats the fault probes after 4,096 GGTT
   visits without a second invalidation of the private pages. CPU0 and
   CPU1 check the neighboring pages throughout.
3. CPU1 invalidates each restored entry before reading it and reloads
   CR3 after the merge. CPU0 requires a matching root, reservation
   generation, sequence and phase, with interrupt return and a separate
   acknowledgement. The guest holds each request before service and
   again after EOI and IRET. While waiting, CPU0 checks ownership, guard
   closure refusal and the allocator state. Wrong or duplicate replies
   cannot advance completion.
4. After a successful merge and guard close, CPU0 frees and reacquires
   the exact 8,320 private frames, 12 neighbors and 19 former table
   frames as ordinary RAM. Both CPUs verify new address-dependent
   markers at both ends of each page before the second release. The
   guest restores the original high mapping state, exercises two private
   address spaces and checks the original allocator baseline.

The [runner](../../tools/pro121_window_vm.sh) checks nine disposable
boots. Besides success, wrong CPU count, incomplete removal, incomplete
restoration and a changed digest, it suppresses the removal interrupt,
withholds the removal or merge acknowledgement, and sends a merge reply
with a real expired reservation generation. Missing removal completion
blocks the first GGTT sweep. All four interrupt or reply failures retain
the allocations and guard through guest exit. The digest mismatch is
detected after cleanup. The runner compares the entire synthetic BAR
with the supplied bytes on every boot.

This is a serialized guest protocol. It does not cover arbitrary kernel
writers or CPU hotplug, and CPU invalidation does not flush GPU caches.
Device visibility, reader retirement, firmware and DMA exclusion remain
open. The test grants no hardware rights.

## Firmware and DMA coverage of the cache boot

The [offline review](../../tools/pro121_flip_evidence.py) now checks
the ordering of the remapper and requester observations against both
private checkpoints in release `a5fd425aab55b9ec`. Its observations are
specific to that capture.

* Both shared-unit samples preceded private allocation. Translation was
  off and a root was present. No remapper sample fell inside the private
  lifetime. The final requester summary followed release. The union of
  early and late bus-master enables contained 11 bridges and 12 other
  functions, excluding Wi-Fi and graphics. Nine of those functions had
  no engine sample in this capture. The SSD was enabled or busy.
  These are capability and activity observations. They do not establish
  a transfer to any private frame.
* The four GPU endpoint samples bracketed the two table surveys. Bus
  mastering was enabled, pending was clear, and ASLS and SWSCI were
  nonzero. The [sampler](../../kernel/src/drivers/pro121_private.inc)
  records nonzero fields, which cannot establish firmware activity or
  exclusion. The gap between the end of the first CPU census and the
  start of the second was 885,467 µs.
* Three separate queue boots covered both blitter states. Their
  firmware-routing sample gaps were 105,911–106,093 µs and
  1,991–2,002 µs. Each reported zero firmware and peer exclusion.
  Those records cannot fill a gap in the cache boot.

Moving private storage above 4 GiB supplies no per-requester policy.
Protection must cover the CPU page-table frames and guard metadata
as well as private RAM, GGTT, controls and alternative submission paths.
An outside writer could change a translation without writing the buffer
itself. The [shared-unit review](macbookpro12-1-vtd.md) still lacks a
transition that preserves the running SSD. Neither denser sampling nor
CPU-only protection establishes the required peer drain and continuing
firmware handoff. Native ownership remains blocked.

## Cache checks for a future binding

The desktop boot evaluated PAT indices 0–3 over the inherited spare
and aperture. Both had UC memory-type ranges. Index 2 selected UC−
(PAT type 7), index 3 selected UC (type 0), and both produced effective
UC there. The [host fixture](../../tools/pro121_cache_model.h) now uses
the full PAT from the cache inventory and index 3 over synthetic UC
ranges. It rejects index 2 on all 20 desktop candidate pages. **Do not substitute a PAT index
or change the native mapping policy from this result.**

For any future qualification, hold the two unbound allocations
through the entire inventory. Record the real CPU, physical address
width, address-space root, PAT and MTRR state, then repeat before
release. Walk existing CPU aliases and compute the proposed types
without creating writer mappings. Report unknown or absent leaves
explicitly. Require all of the following for eventual live use.

* Check all 8,320 frames across the six allocator runs, including the
  tails, for WB range, PAT and effective type. Account for every alias
  and permission, including direct maps, other roots and large pages.
  Require only authorized kernel access and no type conflicts.
* Fix the exact GPU intervals before deriving table addresses. The native
  shadow rehearsal used starting GPU pages 65,536 and 69,760. The
  [host desktop](../../kernel/src/drivers/intel_bdw_desktop.inc) uses
  131,072 and 139,264. Neither pair carries a hardware reservation.
  Each aligned interval covers 4,160 pages, or 16.25 MiB, with 4,000
  image pages, 128 fetch pages and 32 padding pages. Require a 39-bit
  high-memory encoding check for every frame without truncation.
  The ordinary [planner](../../kernel/diagnostics/intel_bdw_ggtt.c)
  retains its 4 GiB ceiling.
* Derive the first GGTT entry at MMIO base + 0x800000 + first GPU
  page × 8. Cover all nine table pages per slot and preserve all
  neighboring entries. Desktop slots leave 448 entries in each last
  page. For the shadow pair preserve the 64-entry gap on page 136
  and the last 320 entries of page 144. Include both control pages
  at MMIO offsets 0x4000 and 0x101000. Verify strict UC range, PAT
  and effective type on every target and check every alias. A prospective policy still requires
  validation of the actual leaves under protection before use.

This check can reject an unsuitable layout early. It cannot cause a
GPU read, demonstrate cache visibility or establish exclusive ownership.

## Required order for future hardware evidence

1. **Establish exclusion before taking a baseline.** Bind all evidence
   to one boot, release, 8086:162b endpoint, display mode, CPU root,
   allocation identities, table intervals and unique ownership generation.
   Maintain the five [handoff assurances](../../kernel/include/srvros/scanout_handoff.h)
   for firmware, engines, DMA, readers and cache. Require enforceable
   exclusion of firmware re-entry and submissions, other CPUs, active
   and suspended mappings, alternate MMIO and indexed I/O paths and
   external DMA to backing, table pages and controls. Account for
   in-flight traffic. EFI exit, quiet mailboxes, a software lock and
   separate Linux or VM evidence cannot supply these assurances.
   The [shared DMA unit](macbookpro12-1-vtd.md) stays unchanged.
2. **Capture and protect the original.** Under that exclusion take fresh
   full mapping, fence, plane, reader and buffer baselines. Preserve
   GPU pages [0, 8704), the original scanout and [16111, 16127) blitter
   ring in both states. The shared page aliases the first visible page
   and the final guard, with 1,032,194 references including 983,039
   upper non-guard entries. Treat aliases as occupied until explicitly
   granted. Require protected GPU intervals and private RAM, stable
   cache checks, and continuous control of primary, sprite, cursor,
   VGA, FBC and PSR access.
3. **Retire prior readers before changing translations.** Block new
   submissions and require evidence for each of RCS, VCS0, VECS, VCS1
   and BCS of a completed pipeline flush and retirement of memory
   accesses under the same generation. Cover posted traffic, outstanding
   fetches, prefetch, display and firmware readers. No such provider
   exists here. Stop before any PTE store if these prerequisites are
   missing.
4. **Qualify one reversible off-screen page first.** Only after separate
   authorization and the prerequisites above, prove a complete bind,
   device read and restore cycle. For each direction record the exact
   original and replacement, ordered store and posting evidence, the
   [System Agent operation](../intel-ggtt-invalidation.md) and fresh
   bounded [engine requests and self-clears](../intel-bdw-tlb-protocol.md).
   A zero System Agent read proves no completion. Require an independent
   device-side translation check excluding stale data after each change.
   Repeat the retirement checks before restoration. The host model's
   six per-run transactions do not specify a physical request count.
5. **Prove visibility for the full off-screen pair.** Repeat under the
   same protections for both complete slots. Use distinct generation,
   slot and band patterns, including dirty tile boundaries and initialized
   tails. Record CPU cache maintenance and ordering, then independently
   verify the expected device-visible data and reject old generations,
   cross-slot aliases or stale lines. CPU readback alone is insufficient.
   Verify exact restoration and unchanged neighbors, original and ring.
6. **Separate latch from reuse.** Only after off-screen qualification
   consider one authorized original → private → original trial. Correlate
   fresh frame and flip completion with programmed and live base, pitch,
   tiling and reader state. Require a separate old-reader drain before
   reuse, unbinding or freeing in each direction. Confirm original
   scanout, translations, cache state and guards before releasing claims.
   Alternating private buffers comes after this reversible trial.

Revalidate ownership and sequence before and after every operation.
Record timestamps, request identity, bounded completion and guard state.
A gap, change and return to the same values, timeout or ambiguous issue
invalidates the proof. Stop further writes and retain potentially exposed
frames and claims until safe recovery is independently established.
No step here authorizes a native write, reset, retirement or VT-d change.

## Passive native inventory profile

The dedicated `pro121-cache` image checks both prospective layouts.
The desktop intervals cover 18 table pages. The shadow intervals
touch nine pages each and share GGTT page 136. The first uses entries
0–63 of that page and the second starts at entry 128. Include the
whole shared page once in both the cache evaluation and the VMM
query. The shadow spans therefore cover 9 + 8 distinct pages. The
35 table pages and two control pages total 37 physical pages.

At both existing unbound checkpoints, the private allocator holds all
six bands while the observer checks their allocation epochs, tags,
physical ranges, sole CPU root, supervisor-only writable direct aliases
and WB type across every MTRR boundary. It records leaf sizes, NX and
PAT index. It intersects strict and effective UC masks across all 37
pages for all eight PAT entries, requiring no existing CPU aliases of
these pages. A missing writer leaf is intentional. The observer uses
whole-root absence checks and never creates a view of its own. A
present-leaf refusal records the first conflict and stops the census.
Group 0 covers the shared desktop, group 1 the shadow rehearsal, group
2 the controls. Only a completed group establishes sampled absence.

The CPU fills and reads back private RAM between checkpoints. Each
checkpoint brackets its walks with CPU cache snapshots and requires
a stable root, six live holds and a duration of at most 250 ms. The
second observation requires the same backing and a fresh hold on each
allocation. These are two samples across one allocation lifetime. They
cannot exclude changes between the walks. The RAM-only shadow operation
and release still require the prior mapping and ring checks. On
uncertainty the allocator retains potentially exposed allocations until
reset. The cache profile omits the GT and force-wake adapters.

From a clean matched checkout, run the following in order.

```sh
make -j2 test-pro121-cache test-pro121-private test-x86-cache
make -j2 pro121-cache
release=$(python3 tools/pro121_cache_trial.py --stage)
python3 tools/pro121_defer_smoke.py "$release" --cache
```

The stage uses the existing timed Help desktop and a distinct exact
boot recipe. Q35 must refuse hardware observation, save the log,
unmount and reset. Only the checked, unit-local one-shot launcher can
prepare the physical trial in this workflow. The return collector calls
`python3 tools/pro121_cache_trial.py --replay SESSION_DIRECTORY RELEASE`
for the matching cumulative snapshots. A successful result reports
prospective CPU compatibility and zero hardware grants.

## Held reader survey

Release `93420046c87e5a28` passed on the Pro. The five lifetime checks
spanned 143,576 µs. The wake lease lasted 112,639 µs. Reader samples
were 25,408 µs apart, enclosing a 20,657 µs completion audit of 92
register reads. Only the inherited primary was active. The blitter
was disabled, the firmware ring stayed sealed and the wake released
with three protocol writes and no mapping writes. The post-wake walks
reported zero changes, private references or retained views. The three
cache checks took 8,321, 8,310 and 8,323 µs. The strict UC indices
remained 3, 6 and 7. All six allocations returned after shadow restoration.

The first gap between firmware routing samples lasted 111,187 µs.
Display audio and the two peer passes completed after wake release.
Those records cannot rule out transient activity during the reader
interval. All eight completion obligations remained open (`0xff`).

Replay this physical session from SrvrOS with the local archive mounted.

```sh
python3 tools/pro121_held_trial.py --replay \
  ../hardware-macbookpro12-1/held-93420046c87e5a28/session-000663566f7d8317-00 \
  93420046c87e5a28
```

The dedicated `srvros.pro121-held=readers` recipe combines the private
cache survey with the bounded cooperative EFI wake. It preserves the
original and passive profiles. Run these in order from a clean matched
checkout.

```sh
make -j2 test-pro121-held
make vm-pro121-held
make -j2 pro121-held
release=$(python3 tools/pro121_held_trial.py --stage)
python3 tools/pro121_defer_smoke.py "$release" --held
```

The guest fixture uses synthetic addresses, register observations and
cache inputs. It exercises the real private allocator callbacks, holds,
GPU interval registry, shadow copy and restoration logic. Separate
host tests drive the actual wake adapter against simulated registers.
The exact staged Q35 boot must reject the physical observer and complete
the timed desktop, log persistence, unmount and reset.

A physical observation requires the six unbound allocations to survive
both original pairs of table walks. Checkpoint 1 remains at phase 3.
The two software loans cover 4,160 pages each. The diagnostic checks
the same owner, generations, root and sealed ring at entry, before wake,
before each reader sample and after verified teardown. A failed point
cannot prevent wake release. Two final comparison walks use the same
ordered table before the last cache census. Only complete evidence
admits the RAM shadow rehearsal and reverse return. Missing evidence
keeps the buffers out of reuse. The existing halt on uncertain wake
cleanup takes precedence over log persistence and automatic return.

Use `python3 tools/pro121_held_trial.py --replay SESSION_DIRECTORY RELEASE`
with the matching cumulative snapshots. The decoder checks the wake and
reader times against routing, peer and cache records, accepts either
preserved queue state and reports the remaining observation gaps.
There is no GPU binding or pixel fetch, cache flush, GPU invalidation,
reset, reader retirement, PSR change, translation activation or flip.
The observations cannot establish continuous firmware or DMA exclusion.

### Broadwell graphics PAT observation

The physical trial of `eb7f90cfdd1a7c34` passed with the blitter disabled.
Both words read `0x03030303` in both bursts. Each of the eight entries
had write-back type and zero target and age bits. All echoes agreed.
The first burst took 135 µs and the second 178 µs. The 40,444 µs
between them included the reader survey and control observations.
Changes within this gap could go undetected. Matching the documented
defaults gives no history of who programmed the table.

The CPU accessed this register page through strict UC index 3. Both
private surfaces stayed unbound. The CPU cache type of the register
page, the contents of the graphics PAT and the effective policy for
display fetches are separate questions. Only the first two have
measurements here. The 116,399 µs wake lease closed with three protocol
writes. All 16 temporary mappings closed, all six RAM runs returned and
the 64 KiB firmware ring remained sealed. All eight retirement
obligations remain open.

```sh
python3 tools/pro121_pat_trial.py --replay \
  ../hardware-macbookpro12-1/pat-eb7f90cfdd1a7c34/session-0006635713f0e927-00 \
  eb7f90cfdd1a7c34
```

[Intel Broadwell PRM volume 2c, printed pages 1170–1171](https://cdrdv2-public.intel.com/690789/intel-gfx-prm-osrc-bdw-vol-02c-commandreference-registers.pdf#page=1212)
describes PAT_INDEX_L at 0x40e0 and PAT_INDEX_H at 0x40e4 as 32-bit
read/write MMIO registers. Each contains four entries. From low to
high, each byte has two memory type bits (UC, WC, WT or WB), two
target bits, two age bits and two reserved bits. The documented default
for each word is 0x03030303. Firmware may have programmed other values.
The PRIV_PAT descriptions on printed pages 1258–1259 both give 0x40e8.
This diagnostic excludes that offset entirely.

Linux v6.12 [names the same pair](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/i915/gt/intel_gt_regs.h#L333-L334).
The offsets fall within the [render forcewake range](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/i915/intel_uncore.c#L1231-L1233)
with the [Broadwell wake protocol](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/i915/intel_uncore.c#L2219-L2222).
The [i915 setup routine](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/i915/gt/intel_gtt.c#L604-L631)
writes two separate words and notes per-context state. The
[Gen8 GGTT encoder](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/i915/gt/intel_ggtt.c#L277-L287)
does not encode its PAT index argument. A stable global table alone
cannot identify the active display cache policy or prove pixel visibility.

The separate Pro recipe retains the [held survey](#held-reader-survey).
It requires both unbound allocations and their original generations,
the sealed 64 KiB ring and the matching observer lease. CPU PAT index
3 is specific to the temporary MMIO mapping at 0xc0004000. Require
CR0.WP, enabled MTRRs and UC for the MTRR, CPU PAT and combined type.
Reuse the existing single page for the TLB observer. Check the 4 KiB
supervisor read-only NX leaf, whole-root uniqueness and CPU cache
snapshot before wake and after verified release. No extra alias or
change to the CPU PAT MSR is needed.

During the bounded wake, read low, high, high, low before the reader
samples and again after the control observations. Each burst must open
within 200 ms of wake and complete within 1 ms. Check the lease, page
and held resources between loads. Reject reserved bits, an empty table,
backward clocks, mismatched words and drift across bursts. Echoes can
detect some changes without guaranteeing atomicity or excluding transient
writers. The cleanup path still closes wake on refusal. Uncertain cleanup
still stops the diagnostic. The only GT writes are the existing wake
handshake. No register programming, reader retirement or mapping grant.

Run the following sequentially from a clean tree. The first VM uses
synthetic registers. The second boots the exact staged release with a
different GPU and must refuse physical access, save logs, unmount and
reset. Staging does not install the release.

```sh
make test-pro121-pat test-pro121-held test-pro121-cache
make pro121-pat
make vm-pro121-pat
release=$(python3 tools/pro121_pat_trial.py --stage)
python3 tools/pro121_defer_smoke.py "$release" --pat
```

After a physical trial, run
`python3 tools/pro121_pat_trial.py --replay SESSION_DIRECTORY RELEASE`.
Require cumulative boot, session and exit snapshots, the exact command
line, both bursts in order relative to the reader and control records,
all five held checkpoints, the original cache and DMA checks, clean
wake release and zero grants. The replay retains raw target and age
bits and reports the limits on what the sample proves.

### Display fetch policy and private CPU publication

On this Pro the inherited primary still occupies GPU page zero onward.
The private images are separate system RAM. Neither is a source of pixels
for the display engine. The two questions are which cache assumptions
the producer should use and how to observe what the consumer received.

* [Broadwell PRM volume 5, p. 54](https://www.x.org/docs/intel/BDW/intel-gfx-prm-osrc-bdw-vol05-memory_views_0.pdf#page=62)
  narrows the relevance of GGTT attribute fields for display and aperture
  accesses. Its wording on bits 0 and 1 is ambiguous. Preserve both
  exactly. The [Gen8 Linux encoder](https://github.com/torvalds/linux/blob/v7.0/drivers/gpu/drm/i915/gt/intel_ggtt.c#L281-L291)
  uses the address and present bit for system RAM without encoding the
  supplied PAT index. The [historical GT selector discussion](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/i915/gt/intel_gtt.c#L638-L653)
  is about GT accesses. It gives no license to assign PAT entry zero
  to the display engine. Nor does [CPU aperture snooping, p. 6](https://www.x.org/docs/intel/BDW/intel-gfx-prm-osrc-bdw-vol05-memory_views_0.pdf#page=14)
  establish display coherency.
* On Ubuntu 7.0.0-48-generic, `python3 -I tools/pro121_i915_policy.py`
  queried [i915 GETPARAM](https://github.com/torvalds/linux/blob/v7.0/drivers/gpu/drm/i915/i915_getparam.c#L62-L67)
  on the matched render node. Device 0x162b reported HAS_LLC=1 and
  HAS_WT=0. Linux v7.0 [ties WT support to eDRAM](https://github.com/torvalds/linux/blob/v7.0/drivers/gpu/drm/i915/i915_drv.h#L553-L557)
  and [requests I915_CACHE_NONE when pinning for display without WT](https://github.com/torvalds/linux/blob/v7.0/drivers/gpu/drm/i915/gem/i915_gem_domain.c#L435-L449).
  The archived Ubuntu framebuffer inventory independently labels fbcon
  and both full-size user surfaces UC. This is Linux object policy.
  It does not measure the effective type of a fetch under EFI or SrvrOS.
* [Linux display publication](https://github.com/torvalds/linux/blob/v7.0/drivers/gpu/drm/i915/gem/i915_gem_domain.c#L91-L104)
  can force a CPU cache flush. Keep the Pro's unique CPU WB alias,
  complete all producer stores and flush all image and padding lines
  before any future handoff. Do not create a second UC alias or
  reprogram the graphics PAT. A CPU fence cannot retire GPU readers.
* An independent display check requires an owned way to fetch these
  pages. [Linux pipe CRC collection](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/i915/display/intel_pipe_crc.c#L607-L613)
  changes display state and would only sample the current source.
  No CRC programming, inactive plane, GPU copy, new mapping or panel
  change is used here. CPU readback may hit refilled cache lines.
  It cannot distinguish those from DRAM or prove a device read.

The isolated `srvros.pro121-publish=cpu` diagnostic uses the passive
cache inventory with no GT wake adapter. It records the intersection
and union of low 12 flag bits across all 4,000 active image PTEs in
the existing snapshot. Require all entries present in contiguous stolen
memory and the ordinary four matching table walks. No physical addresses
are printed. These aggregate flags are descriptive only.

Between the two cache checkpoints, each CPU lease covers one verified
band. Write an inverted and then a normal position-dependent pattern in
X-tiled order, zero the padding each time, fence, CLFLUSH each 64-byte
line and fence again. Check every word by decoding the tiles in physical
order. Require matching lease generations, frame tags, root, ring seal
and strictly ordered timestamps for all twelve passes. Per generation
across both slots this covers 8,192,000 pixels and 327,680 padding words
in 532,480 lines. A failed check blocks the RAM rehearsal and reuse.
The VM adds a simulated consumer with separate pending and visible RAM.
Its results are never counted as hardware reads.

Run each step separately after a clean matched build.

```sh
make test-pro121-publish test-pro121-cache
make pro121-publish
make vm-pro121-publish
release=$(python3 tools/pro121_publish_trial.py --stage)
python3 tools/pro121_defer_smoke.py "$release" --publish
```

Replay the physical logs with
`python3 tools/pro121_publish_trial.py --replay SESSION_DIRECTORY RELEASE`.
The ordinary timed Help desktop follows the early probe. Only the
private buffers receive the test patterns. No cache policy change,
flip permission, pixel visibility claim or reader retirement follows
from any of these checks.

### Native CPU publication result

Release `20b7a3f05bfc12c0` passed all twelve band checks with both
private buffers unbound. Four walks of 1,048,576 GGTT entries showed
no drift or references to these pages. Across the 4,000 active primary
entries the bitwise AND and OR of the low twelve bits were both 0x001.
Only the present bit was set in that field on each page. This agrees
with the Gen8 system RAM encoding described above without establishing
a display fetch cache policy. The primary still used stolen memory.

| Slot | Pattern | Fill (µs) | Flush (µs) | CPU verification (µs) |
| --- | --- | ---: | ---: | ---: |
| 0 | Inverted | 4,488 | 9,227 | 13,670 |
| 0 | Normal | 4,458 | 9,367 | 13,667 |
| 1 | Inverted | 4,468 | 9,019 | 13,671 |
| 1 | Normal | 4,453 | 9,340 | 13,669 |

Each row sums three bands covering 4,096,000 pixels, 163,840 padding
words and 266,240 cache lines. The two patterns were interleaved by
band. The 13.487–13.825 ms fill plus flush totals exclude diagnostic
verification. These sums cannot predict frame rate or flip deadlines.
The entire twelve-pass interval spanned 109,587 µs, including verification
and gaps. A full CPU flush alone cost 9.019–9.367 ms per image here.
A useful next test is to track just the cache lines that actually changed
in each buffer and verify retained pixels across successive updates.

Replay from SrvrOS with the same local archive.

```sh
python3 tools/pro121_publish_trial.py --replay \
  ../hardware-macbookpro12-1/publish-20b7a3f05bfc12c0/session-00066358113397a5-00 \
  20b7a3f05bfc12c0
```

Both DMA samples preceded allocation. The CPU cache checkpoints were
958,908 µs apart from the end of the first to the start of the second.
No peer exclusion, independent device read, hardware reader retirement
or flip permission follows from this observation.

### Selective CPU flushing in the unbound pair

The [shared Broadwell path](../../kernel/include/srvros/intel_bdw_surface.h)
records pending tiles on both slots. A slot retains its damage until its
own refresh. The [Air flush callback](../../kernel/src/drivers/intel_gt_desktop.inc)
covers all 64 cache lines of a changed 4 KiB X tile. This experiment
leaves that path unchanged. The isolated Pro probe adds a 64-bit mask
per image tile per slot, or 64,000 bytes total. A bit represents 16 pixels
on one row. The mask uses the X-tile address order, including the
560-row allocation boundaries. Neighbor pixels on the same cache line
come from the current reference raster.

The probe retains the full two-pattern publication test and both passive
cache checkpoints. Between them it borrows three CPU bands at a time
and alternates destinations. Each update marks both slots. A successful
update clears only its own slot after the fence, verification and return
of the CPU leases. The other slot catches up on its next use. The test
writes the same dirty lines in both sweeps. The first sweep flushes
all lines of touched tiles and the second flushes only the marked lines.
This isolates flush coverage. It does not benchmark the entire Air copy
path. Unchanged pixels, neighbors and all 160 padding pages per target
are included in each CPU verification. The final repaint restores both
test patterns to their original normal values.

| Step in each sweep | Destination | Changes including pending work | Tile flushes in lines | Selective lines |
| --- | --- | --- | ---: | ---: |
| 0 | 0 | Cursor across a tile and band boundary | 512 | 48 |
| 1 | 1 | Cursor motion and clipped edge | 768 | 94 |
| 2 | 0 | Prior cursor update, corners and one-pixel seams | 960 | 99 |
| 3 | 1 | Overlapping window positions and prior seams | 49,088 | 44,124 |
| 4 | 0 | Direction reversal with duplicated damage | 50,176 | 46,510 |
| 5 | 1 | Catch-up without fresh damage | 49,792 | 45,898 |
| 6 | 0 | No pending or fresh damage | 0 | 0 |
| 7 | 1 | Full image repaint | 256,000 | 256,000 |
| 8 | 0 | Pending full repaint | 256,000 | 256,000 |

Counts are deterministic. Timings require physical evidence. The log
separates marking and reference updates, line stores, guarded flush and
fence, and diagnostic verification. Both policies pay the line tracking
cost. Timing excludes acquisition and release of the CPU leases. Fixed
order, single samples and a synthetic workload limit latency comparisons.

The Q35 model maintains separate visible copies. Only lines issued to
the modeled consumer and completed by its barrier become visible there.
Faults cover dropped lines in either slot, a missed catch-up, an absent
barrier, retained pixel and padding corruption, a damaged no-op, a
generation change and loss of the ring reservation. Faults must retain
both allocations. Neither CPU verification nor the modeled consumer
provides hardware readback or permission to flip.

Run these steps sequentially in a matched checkout.

```sh
make test-pro121-select
make pro121-select
make vm-pro121-select
release=$(python3 tools/pro121_select_trial.py --stage)
python3 tools/pro121_defer_smoke.py "$release" --select
```

For the physical return use
`python3 tools/pro121_select_trial.py --replay SESSION_DIRECTORY RELEASE`.
Require the exact recipe, all twelve full-image band passes, eighteen
ordered selective experiment records bracketed by the cache observations,
the independent row-union counts, sealed ring and six successful returns.
No GPU binding, wake, firmware handoff, submission, reset, retirement,
display programming or change to production timing is involved.

### Native selective flush result

Release `eb34a1772b059b4e` passed the twelve baseline checks and all
eighteen updates. CPU readback covered 4,096,000 pixels and 163,840
padding words on the target after each update. Both slots caught up
with pending damage. The no-change case issued zero flushes.

All times below are in µs. Flush includes the ownership check, CLFLUSH
loop and final fence. Update includes marking, reference changes, stores
and flush through that fence. CPU verification took another 19,675 to
20,017 µs per update and is excluded from both columns.

| Case | Slot | Tile flush | Line flush | Tile update | Line update |
| --- | ---: | ---: | ---: | ---: | ---: |
| Cursor | 0 | 24 | 12 | 48 | 27 |
| Cursor and clipped edge | 1 | 33 | 15 | 56 | 32 |
| Seams | 0 | 35 | 15 | 54 | 32 |
| Drag | 1 | 1,818 | 1,693 | 2,805 | 2,553 |
| Reversal | 0 | 1,837 | 1,745 | 2,828 | 2,724 |
| Catch-up | 1 | 1,877 | 1,780 | 2,570 | 2,473 |
| Unchanged | 0 | 10 | 10 | 24 | 24 |
| Full | 1 | 6,866 | 6,867 | 11,476 | 11,329 |
| Full catch-up | 0 | 6,866 | 6,865 | 10,458 | 10,452 |

The three small cases flushed 88–91% fewer lines and spent 50–57% less
time in the guarded flush. Drag, reversal and catch-up saved 92–125 µs
in that phase (5–7%). Of the 252 µs difference in the drag update,
126 µs came from marking and reference work. The full repaint had a
141 µs difference in marking despite identical coverage. Repeat with
balanced policy order and report medians and slow samples before using
these timings in a desktop budget. Both policies used the same line
tracker, so its cost relative to tile-only tracking remains unknown.

The CPU checkpoints were 1,374,931 µs apart. Both DMA samples preceded
allocation. Four GGTT walks reported no drift. All six allocations were
released with the blitter ring sealed and no GPU wake or binding.
Neither the signed differences in the offline report nor the CPU
readback establish device visibility, reader retirement or exclusion.

```sh
python3 tools/pro121_select_trial.py --replay \
  ../hardware-macbookpro12-1/select-eb34a1772b059b4e/session-0006635858a22403-00 \
  eb34a1772b059b4e
```

### Alternating flush experiment

The dedicated `srvros.pro121-select=balanced` image repeats the same
nine cases. Each sweep begins with both slots at the baseline pattern
and uses identical pixel values. The two full-image writes at the end
return both slots to baseline. Each pair uses both policies.

| Pair | First sweep | Second sweep | Included in comparison |
| --- | --- | --- | --- |
| 0 | Tiles | Lines | Warm-up only |
| 1, 3, …, 19 | Lines | Tiles | Yes |
| 2, 4, …, 20 | Tiles | Lines | Yes |

All 378 updates must pass, including warm-up. The probe keeps the same
250 ms per-update limit, both cache checkpoints, twelve initial pattern
passes and full pixel and tail verification. It logs the raw records
after the measurements. Each compact row gives the zero-based step,
destination, policy (0 tiles, 1 lines), dirty line count, touched tiles,
lines flushed and five timestamps in µs (begin, marked, filled, fenced,
verified). The [decoder](../../tools/pro121_balance_trial.py) checks
policy order even for the controls where flush counts are identical.

For each case and phase the report retains all 20 signed differences
(tile time minus line time), paired median, wins and ties, separate
medians by order, and each policy's median, nearest-rank p95 and range.
Positive differences favor lines. Use the minimum paired difference to
see whether even the worst comparison saved time. With 20 observations
the p95 is the second slowest. Check both orders and full-image and
unchanged controls for timing drift. Retain outliers. The samples share
one boot and cannot establish a permanent deadline. The experiment
measures CPU work only and keeps both buffers unbound.

Run sequentially with the pinned checkout and disposable guest disks.

```sh
make test-pro121-balance
make pro121-balance
make vm-pro121-balance
release=$(python3 tools/pro121_balance_trial.py --stage)
python3 tools/pro121_defer_smoke.py "$release" --balance
```

After collection use
`python3 tools/pro121_balance_trial.py --replay SESSION_DIRECTORY RELEASE`.
The earlier single-pair recipe retains its separate decoder.

### Native alternating flush result

Release `4b2de416729cf788` passed all twelve baseline checks and 378
updates. Excluding the warm-up left 20 comparisons per case. Selective
flushing reduced both flush time and CPU update time in every one of
the 120 partial-update pairs. The unchanged and full-image controls
showed no consistent advantage.

All times are in µs. The first two values are policy medians. Savings
are the median of the paired differences with the observed range in
parentheses. The order column splits median flush savings by which
policy ran first. The update spans marking through the final fence.
Readback took another 19,722 to 20,157 µs and is excluded.

| Case | Tile flush | Line flush | Flush savings | Tiles first / lines first | Update savings |
| --- | ---: | ---: | ---: | ---: | ---: |
| Cursor | 24 | 12 | 12 (11 to 13) | 12 / 12 | 12 (11 to 13) |
| Cursor edges | 32 | 14 | 17 (16 to 18) | 17.5 / 17 | 17 (16 to 18) |
| Seams | 35.5 | 14 | 21 (20 to 22) | 20.5 / 22 | 21 (19 to 22) |
| Drag | 1,817 | 1,693 | 124 (120 to 129) | 123.5 / 124 | 124 (114 to 133) |
| Reversal | 1,835 | 1,744 | 91 (89 to 95) | 91 / 92 | 92 (82 to 98) |
| Catch-up | 1,881 | 1,784 | 97 (94 to 99) | 97 / 97 | 97 (88 to 101) |
| Unchanged | 10 | 10 | 0 (−1 to 1) | 0 / 0 | 0 (−1 to 1) |
| Full | 6,868 | 6,869 | −0.5 (−3 to 3) | −0.5 / −0.5 | −0.5 (−12 to 13) |
| Full catch-up | 6,866 | 6,865.5 | 0 (−1 to 1) | 0 / 0 | 1 (−17 to 8) |

The drag flush saved at least 120 µs across these samples. Its p95
fell from 1,819 to 1,695 µs. The median paired update saving was
124 µs. The earlier single comparison showed a 252 µs difference,
including a 126 µs marking difference. Here the median paired marking
difference was zero in all nine cases. The two order medians for flush
savings differed by at most 1.5 µs. Across all three controls no paired
flush difference exceeded 3 µs in magnitude.

Both policies track and store the same dirty lines. To measure the net
benefit, compare the full cost against the shared Broadwell
[`bdw_surface_update`](../../kernel/include/srvros/intel_bdw_surface.h)
path using tile-only tracking and whole-tile copies. These timings
do not include a live compositor, display fetch or a hardware flip.

The passive CPU checkpoints were 9,685,141 µs apart. Four GGTT walks
reported no drift. The 64 KiB ring remained sealed, all six allocations
returned and neither private buffer was bound. Both DMA samples
preceded allocation. Device visibility, hardware reader retirement
and continuous exclusion remain unverified.

```sh
python3 tools/pro121_balance_trial.py --replay \
  ../hardware-macbookpro12-1/balance-4b2de416729cf788/session-00066358cdc67ce5-00 \
  4b2de416729cf788
```

### Complete CPU update comparison

The passive `srvros.pro121-select=paths` profile compares two CPU
implementations on the same unbound 2560×1600 X-tiled destinations.
It retains the warm-up pair, 20 alternating pairs and nine changes per
sweep. Each step prepares a linear 16,384,000-byte source in ordinary
kernel RAM using the slot's initial pattern and the current reference
changes. This gives both paths the same source pixels and preparation
order. Rendering that source, acquiring the leases and reading back
the finished image are outside the timed update. The 250 ms limit
includes source preparation and verification.

* The tile baseline uses the existing
  [`bdw_damage_add` and `bdw_surface_update`](../../kernel/include/srvros/intel_bdw_surface.h).
  It tracks tiles only, copies eight 512-byte rows per tile with
  `ram_copy` and flushes all 64 lines before advancing.
* The [selective path](../../kernel/src/drivers/pro121_paths.inc)
  tracks both affected tiles and their individual 64-byte lines in
  both slots. It copies contiguous runs on each tile scanline with
  the same `ram_copy`, flushes just those lines and consumes the
  destination's pending work. Neither path clears the other slot.

Each path checks its leases and the ring once per affected tile row.
It uses a common flush callback for whole tiles and one final MFENCE.
Timing starts before damage tracking, samples after marking and ends
after the fence. The copy and flush overlap in the per-tile loop, so
the report combines them. The total also includes tracking, pending
work cleanup and the row checks. It excludes a desktop switch or
hardware flip. The two no-new-damage catch-ups still have pending work.
Only the unchanged case should copy zero lines.

The compact rows record step, destination, policy, copied lines, tiles,
flushed lines, successful row checks and four times in µs (begin,
marked, fenced, verified). The [replay](../../tools/pro121_paths_trial.py)
checks the row count and both line counts against independent unions
of the scripted rectangles. It retains signed paired differences and
order-specific medians even when selective copying loses overall.

Run sequentially with pinned sources. The optional Linux `--host`
benchmark uses CLOCK_MONOTONIC_RAW for updates in process memory.
The guard callbacks operate on simulated state there. It does not
read native GPU registers or supply a physical boot receipt.

```sh
make test-pro121-paths
python3 tools/pro121_paths_trial.py --host
make pro121-paths
make vm-pro121-paths
release=$(python3 tools/pro121_paths_trial.py --stage)
python3 tools/pro121_defer_smoke.py "$release" --paths
```

After return use
`python3 tools/pro121_paths_trial.py --replay SESSION_DIRECTORY RELEASE`.
Require the twelve baseline passes, all 378 updates, both cache
checkpoints, unchanged mapping walks, sealed ring, six successful
allocation returns and saved desktop cleanup. No hardware visibility,
reader retirement, ownership or permission to flip follows.

### Native complete update result

Release `ac4aeecf98cb8298` passed all twelve baseline checks and 378
updates. Selective copying consistently helped on small changes and
straight drags. Both methods took about 4.18 ms on the reversal. Whole
tiles won every full repaint, including the other slot's catch-up.

Times are in µs. Tiles and lines are median complete CPU update times.
The savings columns give the median of the 20 paired differences
(tiles minus lines). Positive savings favor selective lines. Phase
medians need not sum to the total. The range and win count refer to
the complete update. Verification took another 19,704–19,789 µs and
is excluded.

| Case | Tiles | Lines | Tracking savings | Copy and flush savings | Total savings | Range | Line wins |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Cursor | 67 | 34 | 0 | 33 | 33 | 31 to 34 | 20/20 |
| Cursor edges | 112 | 66 | −1 | 47 | 46 | 45 to 47 | 20/20 |
| Seams | 146 | 86 | 0 | 60 | 60 | 59 to 61 | 20/20 |
| Drag | 4,097.5 | 3,950.5 | −129 | 277 | 147 | 139 to 157 | 20/20 |
| Reversal | 4,179.5 | 4,181.5 | −195 | 192 | −3 | −11 to 9 | 7/20 |
| Catch-up | 4,153.5 | 3,941 | 0 | 212.5 | 212.5 | 198 to 220 | 20/20 |
| Unchanged | 2 | 2 | 0 | 0 | 0 | −1 to 1 | 1/20 |
| Full | 18,988.5 | 19,520 | −507 | −25 | −532 | −549 to −510 | 0/20 |
| Full catch-up | 19,096.5 | 19,135 | 0 | −39 | −39 | −57 to −20 | 0/20 |

For a drag the median saving was 146 µs with tiles first and 148 µs
with lines first. The p95 fell from 4,107 to 3,955 µs. Tracking cost
an extra 129 µs, leaving 147 µs of the benefit in the complete update.
On reversal, tracking the three rectangles, including the repeated
one, cost an extra 195 µs against a 192 µs transfer saving. For a
full repaint both policies copied 256,000 lines. Tracking accounted
for 507 µs of the 532 µs median penalty.

Summing within each pair before taking the median gives 352.5 µs
saved across drag, reversal and catch-up (343–383 µs). Across the
two full updates the selective path lost 573.5 µs (538–585 µs).
It lost 76 µs across the entire nine-step script. Those proportions
were chosen for coverage. They do not estimate typical desktop usage.

A useful next experiment is to mark rectangular runs of lines with
one mask per tile and handle full damage directly with whole tiles.
Keep both slots' pending work until each refresh, including a reversal
or partial change after a pending full repaint. Measure the choice
and bookkeeping together before setting a cutoff.

The CPU checkpoints were 11,563,140 µs apart. Four mapping walks
showed no drift. The ring remained sealed, all six allocations
returned, and the probe reported zero GPU writes, wakes, bindings,
device reads and flips. Device visibility, hardware reader retirement
and continuous exclusion remain open.

```sh
python3 tools/pro121_paths_trial.py --replay \
  ../hardware-macbookpro12-1/paths-ac4aeecf98cb8298/session-0006635977f0b42b-00 \
  ac4aeecf98cb8298
```

### Hybrid CPU update comparison

The passive `srvros.pro121-select=hybrid` profile builds a 64-bit mask
per touched 128 × 8 pixel tile. Eight bits per row select 64-byte
cache lines. Clipped rectangles share a mask by union, and adjacent
lines are copied together within a row. A single rectangle covering
the entire 2560 × 1600 panel after clipping supersedes earlier line
masks. Both slots then owe a full update via Broadwell's existing
whole-tile routine. Large partial rectangles stay selective. There is
no estimated area threshold.

Each slot consumes its own damage. A repaint uses the latest raster,
including changes since the repaint was requested. Its full flag
clears only after the fence and confirmation of 200 rows, 4,000 tiles
and 256,000 flushed lines. Interrupted work fails the diagnostic and
retains both allocations. The host checks span masks against a
line-by-line reference and exercises 512 unions of rectangles.

Keep the same nine cases, one warm-up pair and 20 measured pairs in
alternating order. Charge route selection and mask construction to
the update. Replay requires route 0 for the whole-tile reference,
1 for selective work and 2 for hybrid full repaints, even where
the byte counts coincide. Six additional updates outside the timing
summary check a pending cursor, a superseding full repaint, a clipped
corner change while the other slot still owes that repaint, a
one-line catch-up and two full restorations.

Both surfaces stay in unbound private RAM. The 250 ms step limit,
CPU readback, padding checks, two inventories, four mapping walks
and sealed ring checks remain in force. The comparison gives no GPU
access or visibility evidence and cannot authorize a flip.

Run sequentially from a clean build source. The staged image must
refuse the Pro probe on Q35 and return through the normal exit path.

```sh
make test-pro121-hybrid
make pro121-hybrid
make vm-pro121-hybrid
release=$(python3 tools/pro121_hybrid_trial.py --stage)
python3 tools/pro121_defer_smoke.py "$release" --hybrid
```

After a physical trial, replay the three snapshots from one session.

```sh
python3 tools/pro121_hybrid_trial.py --replay SESSION_DIRECTORY RELEASE
```

### Native hybrid update result

Release `7ccfd60833f6eb64` passed the twelve baseline checks, 378
comparison updates and six transition checks. The table gives median
microseconds from starting damage tracking through the final fence.
Savings are medians of paired differences against whole tiles on
each boot. A negative value means the candidate took longer. The
previous column uses the [earlier selective path](#native-complete-update-result).
The 20 measured pairs per case exclude warm-up and transition checks.

| Case | Whole tiles | Hybrid | Previous saving | Hybrid saving | Hybrid range of savings | Hybrid wins |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Cursor | 67 | 34 | 33 | 33 | 32 to 34 | 20/20 |
| Cursor edges | 112 | 66 | 46 | 46 | 45 to 49 | 20/20 |
| Seams | 146.5 | 86.5 | 60 | 60 | 59 to 61 | 20/20 |
| Drag | 4,096.5 | 3,820 | 147 | 275.5 | 265 to 287 | 20/20 |
| Reversal | 4,177.5 | 3,986.5 | −3 | 191.5 | 181 to 201 | 20/20 |
| Catch-up | 4,152 | 3,941 | 212.5 | 212.5 | 199 to 219 | 20/20 |
| Unchanged | 2 | 2 | 0 | 0 | −1 to 1 | 2/20 |
| Full | 18,986.5 | 18,987.5 | −532 | −2.5 | −19 to 15 | 8/20 |
| Full catch-up | 19,090 | 19,092.5 | −39 | −5 | −18 to 17 | 5/20 |

The median extra tracking cost fell from 129 to 4 µs on a drag and
from 195 to 5 µs on reversal. The reversal saving was 193 µs when
hybrid ran first and 190 µs when whole tiles ran first. The p95
reversal cost fell from 4,186 µs for tiles to 3,992 µs for hybrid.

Sum each sequence inside a pair before computing its median. Drag,
reversal and catch-up together saved 678.5 µs (659–695 µs), or 5.46%
of the reference cost, up from 352.5 µs (2.84%) on the previous boot.
The two full updates together cost an extra 11 µs (savings ranged from
−27 to 16 µs), down from 573.5 µs. The complete script saved 815 µs
(783–835 µs) after a 76 µs penalty on the previous boot. The script
measures CPU work on a prepared raster. It cannot predict input latency,
visual tearing or the mix of updates in a desktop session.

The transition checks copied 48, 256,000, 256,000, 1, 256,000 and
256,000 lines. Slot 0 included the newest corner in a pending full
repaint. Slot 1 caught up with one line. Both returned to baseline.
The two CPU inventories were separated by 11,760,729 µs. Four mapping
walks, the sealed ring and all six allocation returns verified. No
binding, GPU wake, writes, device readbacks or flip grants occurred.

Keep the full-panel rule for further testing. A useful next comparison
would replay measured desktop damage across both pending buffers,
including near-full and fragmented partial updates, to check whether
any additional threshold earns its bookkeeping cost.

```sh
python3 tools/pro121_hybrid_trial.py --replay \
  ../hardware-macbookpro12-1/hybrid-7ccfd60833f6eb64/session-0006635a117e873b-00 \
  7ccfd60833f6eb64
```

### Recorded desktop damage replay

The `srvros.pro121-select=damage` diagnostic uses the ordered physical
rectangles of the fourth-tier session `000663519677c4da-00`. The
[fixture verifier](../../tools/pro121_damage.py) checks the archived
receipt and hashes, reruns the original desktop decoder and reconstructs
625 updates from 933 rectangles. The remaining-rectangle counter in
each upload identifies boundaries. Timestamp gaps and strip counts
are unnecessary for grouping. The fixture contains geometry and
independent expected coverage only. It excludes pixels, input events
and timing. The trial uses generated pixels with a distinct 16-bit
generation for each change and different sentinels for each slot.

Begin with the captured full repaint. Append all rectangles of an
update to both slots, then consume only the selected slot. Alternate
slots starting with zero. After the last recorded update, drain the
remaining damage in slot 1. Both slots thus receive 313 updates.
Run the entire sequence once with hybrid tracking, restore both
patterns after the stress cases and repeat with whole tiles. The
fixed order preserves dependencies across the trace. Timing on one
boot can include order and thermal effects. These are CPU costs for a
prepared raster, with no claim about real presentation or input latency.

The independent scanline unions predict these counts of 64-byte
lines, including pending damage. The fragmented group includes every
recorded update containing two or more rectangles.

| Recorded group | Updates | Hybrid lines | Whole-tile lines | Bytes avoided |
| --- | ---: | ---: | ---: | ---: |
| One rectangle | 480 | 38,079,628 | 40,501,184 | 154,979,584 |
| Multiple rectangles | 145 | 7,133,818 | 7,706,048 | 36,622,720 |
| All recorded | 625 | 45,213,446 | 48,207,232 | 191,602,304 |
| All plus final drain | 626 | 45,213,674 | 48,207,872 | 191,628,672 |

The largest captured partial rectangle covered 65.17% of the panel.
Including previous damage, the largest selective footprint needed
204,096 lines (79.725% of the image). The analysis groups selective
work by the percentage of lines needed inside touched tiles. The
bucket label gives the inclusive lower bound. Of 623 selective
updates, 28 needed every line in the touched tiles. The initial full
repaint and its catch-up are reported separately.

Each sweep also includes four **synthetic** pressure cases, each
followed by a drain on the other slot. They do not count toward the
recorded totals. Sixteen horizontal bands cover the full image
without triggering the single-rectangle full-repaint rule.

| Stress case | Rectangles | Hybrid lines per slot | Touched tiles |
| --- | ---: | ---: | ---: |
| Top 1,440 rows | 1 | 230,400 | 3,600 |
| Eight vertical strips with 16-pixel gaps | 8 | 243,200 | 4,000 |
| All but the last row | 1 | 255,840 | 4,000 |
| Sixteen bands of 100 rows | 16 | 256,000 | 4,000 |

The kernel checks expected counts, lease continuity, all pixels and
padding at every update. It retains the 250 ms guard including source
preparation and verification. The Q35 harness allows 360 seconds per
disposable guest for the 1,272-step workload. Its independent reader
copies only flushed lines. The native profile still uses two CPU
inventories, four mapping walks and a sealed ring. Neither private
buffer is bound. No GPU wake, reset, reader retirement, VT-d change
or live scanout is part of the replay.

Run sequentially from the SrvrOS checkout. The source archive check
requires this machine's external evidence directory. The host and
guest fixture tests work without the external desktop session.

```sh
python3 tools/pro121_damage.py ../hardware-macbookpro12-1
make test-pro121-damage
make pro121-damage
make vm-pro121-damage
release=$(python3 tools/pro121_damage_trial.py --stage)
python3 tools/pro121_defer_smoke.py "$release" --damage
```

Replay the matching archived snapshots after the native return.

```sh
python3 tools/pro121_damage_trial.py --replay SESSION_DIRECTORY RELEASE
```

#### Damage replay startup log

The initial release `540892cf10ac877a` reached the console with
power metrics but produced no USB session. Its boot log used the
default 65,536-byte ring until desktop admission. At that point
`workspace_log_start_capture()` requests 131,072 bytes and refuses
if any earlier output has been discarded. That refusal occurs before
the directory is created. The automatic desktop exit path runs only
after admission. The previous synthetic replay checked the final
snapshot budget and missed this earlier boundary. Q35 skips the
physical probe and its 1,272 timing records.

The updated damage image reserves the same 131,072 bytes just after
validating the recipe. All three snapshots must contain its early
marker before the command line. Other profiles keep their existing
budgets. Run `make test-pro121-damage-log test-workspace-log` to
exercise the actual ring and workspace logger with in-memory storage.
A simulated 94,209-byte transcript reproduced the refusal and zero
file writes with late reservation. Early reservation preserved it
byte for byte. Both outcomes also reproduced at exactly 131,072
bytes. This is a demonstrated failure path. The missing physical
session leaves the precise cause of that particular boot unconfirmed.

### Native recorded damage result

Release `d870fe48f73f6717` preserved the early reservation marker in
all three snapshots. The first workspace directory message began at
byte offset 90,815, already beyond the old 65,536-byte capacity.
Boot, periodic and exit snapshots contained 93,343, 98,878 and
106,795 bytes. The incomplete earlier attempt remains separate.

The twelve baseline checks and 1,272 updates passed, including six
allocation returns. The table sums CPU time from the start of damage
tracking through the final store fence in microseconds. A win means
that hybrid took less time on the same update. The recorded totals
exclude the last drain, stress cases and restorations.

| Group | Updates | Whole tiles | Hybrid | Time saved | Hybrid wins |
| --- | ---: | ---: | ---: | ---: | ---: |
| One rectangle | 480 | 3,187,351 | 3,051,431 | 135,920 | 454 |
| Multiple rectangles | 145 | 616,719 | 584,479 | 32,240 | 143 |
| All recorded | 625 | 3,804,070 | 3,635,910 | 168,160 | 597 |
| All plus final drain | 626 | 3,804,187 | 3,636,001 | 168,186 | 598 |
| Slot 0 including drain phase | 313 | 1,904,799 | 1,818,988 | 85,811 | 298 |
| Slot 1 including drain phase | 313 | 1,899,388 | 1,817,013 | 82,375 | 300 |

Hybrid saved 4.42% across recorded updates and 5.23% across fragmented
updates. Median savings were 243 µs and 127 µs respectively. Tracking
cost 2,127 µs extra over the recorded trace. Where hybrid copied fewer
lines, it won 593 of 595 comparisons, tied once and lost once by 9 µs.
Where line counts matched, it won four of 30 and cost 269 µs extra
in total. This includes the initial full repaint and its catch-up.

| Synthetic case including catch-up | Whole tiles (µs) | Hybrid (µs) | Extra hybrid time (µs) |
| --- | ---: | ---: | ---: |
| Top 90% of rows | 34,339 | 34,407 | 68 |
| 95% in vertical strips | 38,132 | 38,512 | 380 |
| All but the last row | 38,154 | 38,229 | 75 |
| Full panel in 16 bands | 38,134 | 38,221 | 87 |

Whole tiles won all eight stress comparisons. The strips saved
1,638,400 copied bytes but cost 380 µs extra. Fewer bytes alone
therefore cannot determine which routine to use. Hybrid ran first
on this boot. Before choosing a crossover, reverse the order and
repeat near-full cases with different shapes at matched coverage.
This replay measured private RAM updates using recorded geometry.
It provides no live tearing, input latency or device visibility data.

```sh
python3 tools/pro121_damage_trial.py --replay \
  ../hardware-macbookpro12-1/damage-d870fe48f73f6717/session-0006635b5a15e5eb-00 \
  d870fe48f73f6717
```

### Tiles-first replay and matched shapes · 2026-12-24

The separate `srvros.pro121-select=shapes` diagnostic retains the two
unbound 4,160-page surfaces. It replays the exact same 636-step
sequence twice, with the Broadwell whole-tile routine first and the
hybrid routine second. Compare the 625 recorded updates separately
from catch-up, synthetic pressure and baseline restoration. Compare
the sign of the savings with the earlier hybrid-first session. The
two sessions run on separate boots, so order and boot effects can
both explain a reversal.

The next 960 steps cover 40 cases in six rounds. At each of 75, 80,
85, 90, 92.5, 95, 97.5, 98.75, 99.375 and 100 percent of the panel,
use a top rectangle, a left rectangle, eight horizontal bands and
eight vertical strips. Each shape starts at the top or left of its
cell, with widths aligned to 16 pixels. At a given coverage, the
four shapes have equal pixel and cache-line counts. They can touch
different numbers of 128 × 8 tiles. At high coverage adjacent cells
can meet. The fragmented cases still submit eight input rectangles.

Every method applies one update and drains the other slot before the
next method starts. Change the starting case each round, visit all
40 once, and run each method first three times per case. The last two
steps restore both baseline patterns. Validate every update against
independent logical coverage and the full destination raster including
padding. Preserve the 250 ms per-step guard. Reserve 256 KiB before
the boot prefix can wrap and require the same strict workspace limit
through exit.

For each pair subtract the tiles time from the hybrid time, summing
both slots. Include marking, copying, flush and fence. Exclude source
generation and verification. Positive differences favor tiles. The
report gives the six pairs, medians grouped by which method ran first,
and coverage of the touched tiles. A candidate starts at the lowest
tested level in a continuous run up to the highest applicable level
where tiles win at least five pairs and both order medians favor
tiles. An exact single full rectangle already uses whole tiles and
is excluded from the decision. A missing candidate means the data
do not meet this rule. The rule describes these sampled shapes only.
It cannot establish an exact crossover, device visibility, ownership,
or live flip performance. No result changes the desktop policy.

```sh
make test-pro121-shapes
make vm-pro121-shapes
make pro121-shapes
release=$(python3 tools/pro121_shapes_trial.py --stage)
python3 tools/pro121_defer_smoke.py "$release" --shapes
# After collecting the native session
python3 tools/pro121_shapes_trial.py --replay "$session" "$release"
```

### Native matched shape result

The Pro completed all 2,234 updates and released all six allocations.
It reached Help and returned automatically. The 262,144-byte limit
preserved all three snapshots. The USB archive and the Ubuntu and
SrvrOS recovery files verified.

Hybrid saved 170,060 µs over 625 recorded updates with tiles first
(4.47%, previously 4.42%). Median savings stayed at 243 µs per
update. For the 145 fragmented updates the savings were 32,688 µs
(5.30%, previously 5.23%). The replay saved 191,602,304 copied bytes
in each order. Both boots measured CPU work on unbound private RAM.

The table shows median time saved by whole tiles in µs for an update
and its catch-up together. Positive values favor whole tiles. Negative
values favor selective copying. Each cell covers six paired comparisons.
A single 100% rectangle already takes the whole-tile path in hybrid mode.

| Screen coverage | Top rectangle | Left rectangle | Eight bands | Eight strips |
| ---: | ---: | ---: | ---: | ---: |
| 75% | +37 | +48 | -259.5 | -6774 |
| 80% | +43.5 | +52.5 | +46 | -5552.5 |
| 85% | +51.5 | +61 | -995 | -3874.5 |
| 90% | +51.5 | +59.5 | -624.5 | -1606 |
| 92.5% | +49 | -614.5 | -1157 | -571.5 |
| 95% | +49 | +57.5 | -245.5 | +347 |
| 97.5% | +81 | -596.5 | -792 | +149.5 |
| 98.75% | -24 | -215.5 | -352 | +156 |
| 99.375% | +11.5 | -49 | -84.5 | -34 |
| 100% | already whole | already whole | +54.5 | +76.5 |

The 99.375% top rectangle split by order (−3 and +17 µs). All
other partial cases agreed in the two order medians. Eight strips
switched back to selective at 99.375% after favoring tiles at 95,
97.5 and 98.75%. At 95%, the stripes touched 4,000 tiles and the
bands 3,840, although each needed 243,200 lines per slot. Even with
identical line and tile totals at 97.5%, columns and bands favored
selective while strips favored whole tiles. Neither screen area nor
tile density alone captures this difference. The paired data support
no lower continuous cutoff for either rectangle and only 100% for
the two eight-piece shapes.

**Candidate for a diagnostic fast path.** For one slot, consider
whole tiles when every touched tile needs all 64 cache lines. Across
the 228 pairs where the hybrid method actually used line tracking,
this condition held 90 times. Tiles won all 90, saving 5,000 µs
combined. For the other 138 pairs, selective won 115. Of the 23
exceptions, 18 came from the three strip coverages above. Keep
these exceptions in the next comparison.

On recorded geometry, selective won 595/595 when it saved lines
(previously 593 wins and one tie). With equal line counts and
excluding the two existing full routes, tiles won 27/28 (previously
23 wins and one tie). Substituting those 28 measured tile times
would save only 574 µs across the entire trace, previously 246 µs.
An extra scan costing even 1 µs per recorded update would exceed
both savings. Test a cheap sufficient condition during damage
tracking before changing policy. This offline comparison excludes
the cost of making that decision and supplies no GPU permission.

The offline `aligned_selective` check keeps one flag per slot. An
unaligned rectangle clears both flags. Consuming a slot resets only
its own flag. Exact 128 × 8 alignment of every pending rectangle
identified 24 of the 28 equal-work updates with zero extra lines
on both boots. Four other unions filled complete tiles despite
individual unaligned inputs. The 24 substitutions would save 530 µs
with tiles first and 178 µs with hybrid first, before overhead.
Keep the existing full-repaint shortcut and selective default for now.
