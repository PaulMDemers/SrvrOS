# Air7,2 managed GPU memory after reset qualification

This is the implementation boundary after the [accepted bounded reset and
preservation trial](machines/macbookair7-2.md#accepted-full-census-retry-reset-and-preservation-complete).
The [private mapping lifecycle](intel-tearfree-roadmap.md#private-mapping-lifecycle)
now covers CPU-managed binds in a never-submitted render context.
Live global mappings remain pending.
The current [tear-free roadmap](intel-tearfree-roadmap.md) selects the cooperative
driver-takeover route and orders the next composition and software work.
The inherited framebuffer remains the desktop backend. The current native
provider still supplies zero hardware assurances to `scanout_handoff`.
The current [private command-memory preparation](intel-command-memory.md) adds
an isolated CPU-owned arena trial before native command submission. It preserves
the distinction between CPU aliases and managed GPU address-space authority.

The [source-audit version3 requested CPU mapping observation](intel-source-audit.md#native-version3-requested-alias-observation-accepted)
is now accepted on Air7,2 source `4b4b4d5d` / release `4751b92fb87ad132`,
one original kind 2 lifetime. Actual PAT0/WB and writable/supervisor entry bits
match in both full-buffer samples. Each allocation spans four 2 MiB leaves; raw
NX bits are clear. Neither neighboring large-leaf pages nor an executable/NX
policy is imported. All 255 hardware ownership obligations stay open.

The specialization follow-up source `634ab653` / release
`5a204843df11446b` now accepts one enabled-entry kind1 receipt3 lifetime with
entry0→1/reset1→2, the same requested-mapping observations and clean diagnostic/
file/recovery retirement. Its preparation is 99,679/100,000us,
leaving only 321us: useful new native headroom remains
unproved despite the host walker speedup. Source4b's prior kind2 measurement is
a different route, not a controlled performance comparison.

Next isolate original full-admission/control and remaining census costs using
bounded source-bound measurements. Existing timestamps account for 34,178 us in
control phases, 13,693 us in reset pulses, 10,279 us in post-census and 1,773 us
in the source-read phase, with 33,089 us outside selected disjoint
brackets; these are validation/I/O lifetimes, not GPU-wait attribution. Preserve
every fresh check and original deadline. Exhaustive aliases/coherence, actual
outstanding DMA/prefetch, GPU cache/translation and every firmware/display reader
must still bind to the original source before a private GPU interval, PTE or
submission grant. Clear AF/readers/cache endpoints are observations, not retirement.
All 255 hardware obligations stay open; ordinary desktop uses inherited framebuffer.

The latest42b/0ffff trial now records93,392/100,000us preparation with6,608us
margin, one original kind2 lifetime. The56 census sample envelopes account for
83,843us and overlap control brackets. Checks/deadlines and all255 hardware
obligations remain. See the [current measured result](machines/macbookair7-2.md#native-v35-span-admission-and-census-timing-accepted).
The subsequent [whole-root CPU alias inventory](vmm-alias-inventory.md) is now accepted for one original kind2 lifetime; it
does not establish GPU/IOMMU aliases, stale TLB coverage, cache coherence,
DMA completion or a native interval grant. Existing requested-alias checks remain.

## What is established

The accepted source `f68ab030` completes an already-disabled, zero-geometry BCS
reset with fresh engine/display/HDA preservation and clean retirement. It does
not reset the render/video engines, submit a command, invalidate a translation,
flush a GPU cache or transfer a GGTT interval. A successful BCS-domain reset
must not clear all eight `intel_completion_obligation` bits.

The [GGTT survey](intel-ggtt-window.md#reference-native-result) observes populated
entries at index8704 and the next15 slots. The whole inherited34MiB fence stays
protected, including its unobserved tail. Neither the candidate window nor its
physical targets are an allocator. The accepted private-RAM experiment also
supplies no GPU-visible address or native transfer token.

The first follow-up integrated main `928555f3` as `15c13b15`. The handoff lifetime
correction subsequently integrates main `e85a6846` as `15f8dc84`, including Air6,1
PR433 sync diagnostics. Its host/VM qualification remains separate from physical
acceptance of source `f68ab030`; see the machine record for exact tested sources.
PR19 Pro11,2 Wi-Fi and PR379 WebCore remain independent. None supplies an Air7,2
native graphics ownership grant.

The combined prerequisite is now accepted in source`9c788f3f`, release
`8d3839aaa57f707d`, session`session-00065fe55d829da0-00`: pre-user-init admission,
maintained PCI capture, BCS8 reset, reverse cancellation, full preservation and
clean return in97,414/100,000us (wake280,135/500,000us). The healthy admission
row classification correction is host-only; reviewed collection binds identical
native bytes and all original completion/integrity gates. One bounded pass
supplies no GPU interval, DMA drain, translation/cache or reader-retirement grant.
The milestones below, beginning with exclusive interval ownership, remain open.

The new [joined memory owner](scanout-memory.md) supplies the software connection
between private allocator backing, CPU borrows, an already admitted range and
publication/retirement. It supports the full1,356-page padded buffer while
keeping native GPU exposure refused. Its isolated backing qualification is now
physically accepted on Air7,2 in source`23af85e2`, release`d72619c4e02bb721`,
session`session-00065fe6c815e551-00`: all four cases complete in16,563us, two full
padded buffers verify, and2,714 allocated/2,713 released/1 intentional private
retained page account exactly. The checkpoint, inherited preservation, saved
completion and return integrity pass. This accepts private backing use and
lifetime checks only; no synthetic provider is substituted for native transfer.
Exclusive GPU interval ownership remains the next milestone.

The separate [complete transfer contract](scanout-transfer.md) now captures
up to4,096 exact originals, binds the source epoch/provider and drains joined
buffer/publication leases before terminal original-state validation. This
removes the software16-entry manifest limit for a future audited provider;
the legacy native observer remains16entries and no native GPU range is imported.

The isolated [held-interval qualification](intel-held-interval.md) is now
physically accepted in source`3315df79`, release`e07848a7c00d893d`, session
`session-00065fef0f0829d7-00`. Two samples of one original candidate entry bind
the actual post-reset preparation borrow, current identity/epoch and original
deadline before cancellation/return. Six DWORD reads complete in59us,
preparation in97,379/100,000us, and all14 aliases retire with full preservation
and clean saved return. It exports no positive assurance or usable GPU interval;
milestone1 and all eight completion obligations remain open.

The accepted raw post-reset controls are3/3/3/3/0, so the software borrow alone
cannot establish a maintained five-engine hold. The separate
[post-reset BCS re-arm](intel-engine-rehold.md) now passes its bounded native
trial in source`f2a6c116`, release`e83571c874bc17f1`, session
`session-00065ff078d4f70a-00`. It requests BCS ready again, drains a sealed
original-entry observer child and restores the original mixed state before
outer cancellation in358us. Preparation97,758/100,000us, preservation and all14
alias retirements pass. Original100/300/500ms limits stay fixed. All eight
obligations remain open: this is a prerequisite interlock, not milestone1
completion or proof of exclusion of other clients.

The [read-only interval claim](intel-interval-claim.md) now supplies the next
software lifetime: it registers on the original re-arm child, owns opening and
closing original-entry observations and blocks parent cancellation until clean
close. Copies, lost registration and failed source/clock/read/close retain the
pin. Its data remains assurances0/obligations255; transfer refuses before arena
or provider I/O. This does not complete milestone1 or enable a native writer.

The joined HDA/GPU claim now passes on Air7,2 source `e81caf7f`, release
`978d9be94b96243a`, session `session-00065ff636174005-00`. Preparation takes
91,213/100,000 µs, with both original-entry observations and clean GPU/HDA
retirement. The subsequent software consumer registers on that exact claim,
blocks early closure and supplies a pure low-address, one-page Broadwell entry
plan. Neither a registered consumer nor a calculated entry supplies the missing
interval transfer, RAM/DMA/cache admission or hardware completion witnesses.
Keep these prerequisites distinct from the first native mapping milestone.

The next isolated native prerequisite is the
[original-claim GPU requester hold](intel-gpu-requester-hold.md): exact PCI
Command 7→3, bounded AF pending-clear observation and 3→7 restoration while the
original interval consumer and HDA/engine owners remain live. It adds no address
or completion assurance and must qualify independently before being used by a
future memory provider.

The separate [v27 entry/reset/requester composition](intel-entry-requester.md)
now joins the accepted kind 2 entry/reset to that original-claim requester hold.
Its implementation and local qualification now pass; native acceptance remains
pending. Old v21/v26 evidence does not accept the new composition. Deadlines and all 255 obligations remain
unchanged. It supplies no native mapping or memory assurance.

The first native v27 trial (`cef27b1c` / `127a222d11cc79fc`) instead sees
kind 1 enabled/nonzero entry. Its bounded single-store entry and preservation
verify, but reset/requester admission correctly refuses; the full sequence stays
incomplete. The [unit record](machines/macbookair7-2.md) retains all alerts and
return integrity. Next requires an explicit nonzero-geometry reset/epoch ownership
contract, preserving the original zero-geometry gate. No memory milestone below
is promoted by the safe refusal or by the completed entry suboperation.

## Ordered implementation milestones

| Milestone | Required implementation and reviewable exit evidence |
| --- | --- |
| 1. Exclusive address-space owner | Define who transfers the exact GGTT interval, which GPU/firmware clients are excluded, and how that exclusion is maintained. Choose an explicit firmware transfer or an audited graphics-address-space takeover; populated/scratch/absent PTEs are insufficient. Keep all inherited physical allocations pinned. The native provider must continue refusing until this proof exists. |
| 2. One-page mapping transaction | On a genuinely transferred non-display interval, pin one private RAM page and the address lease, bind DMA address width/translation policy, CPU aliases/cache type and original raw PTE. Validate the generation-specific PTE write, posting and invalidation sequence before adding the first writer. First trial changes no plane, route, tiling or visible framebuffer. |
| 3. Command completion | If completion uses a BCS command, separately own the ring/context, status/completion page and their translations. Define a finite sequence, fresh nonzero completion value, ordering and retirement; prohibit submission through the inherited ring. Establish all render/video dependencies rather than treating BCS completion as device-wide. |
| 4. Restore and retire | Restore exact original entries, establish translation/cache and every reader's retirement, then release both RAM and address leases. A known write followed by an unknown result pins both leases. A timeout does not authorize replay, restore through uncertainty, or freeing. |
| 5. Full scanout buffers | Only after the single-page transaction passes, support two complete scanout allocations with verified stride, padding, tiling/swizzle and cache policy. The complete transfer API now holds4,096 originals; the legacy native observer still captures only16. Bind a complete real native vector and maintained ownership before framebuffer-sized imports. |
| 6. Display publication | Bind surface programming to the owned buffers, preserved route/brightness/link and a real flip latch/old-reader retirement witness. Integrate with the existing publication/quarantine lifetime. Keep the inherited framebuffer available for verified restoration; then qualify interactive desktop use and endurance. |

The first milestone is a prerequisite to the first GPU PTE store. A command
flush cannot bootstrap ownership of the ring and completion memory needed to
execute that command. Do not make a synthetic positive-assurance callback the
native provider. Existing software leases remain useful for enforcing a proven
transfer; they cannot create the transfer.

## Completion evidence must remain specific

| Open bit | Evidence still needed before clearing it |
| --- | --- |
| Posted writes | A documented completion witness covering the particular writes and mapping cache policy; an unrelated CPU fence or MMIO readback is insufficient. |
| Prefetch | Retirement of work that may still use the transferred interval, with all relevant engines and address-space users covered. |
| Pipeline | A completed generation-specific operation with owned command/completion backing and its exact scope established. |
| TLB | Required invalidation and its completion after the appropriate prerequisites, for the changed translations and users. |
| Cache | Maintained CPU/GPU cache policy, permitted alias topology and ordered visibility/retirement for those buffers. |
| Flip | Proof the requested surface latched and prior readers retired; a frame counter or unrelated command completion is insufficient. |
| Firmware | Declared cooperation plus maintained exclusion of submissions/mapping/power changes over the entire ownership lifetime; stable OpRegion samples alone are insufficient. |
| Backing | Exact imported GPU interval and pinned private physical pages, with inherited/firmware allocations retained and checked. |

These bits are separate from the five coarser `HANDOFF_*` assurances. Document
how each actual provider derives and revalidates each assurance; do not translate
an all-zero engine census or reset success directly to `HANDOFF_ALL`.

## Pinned instruction and mapping references

Intel's [Broadwell Volume2a](https://cdrdv2.intel.com/v1/dl/getcontent/690783),
November2015, SHA256
`b035c834a6e1dce2c7057165f2157f8597748bd2b0ccf63a982e0fc4f2dc95b5`,
describes BlitterCS `MI_FLUSH_DW` on printed pages834–837. Its post-sync write,
address-space and invalidation rules must be considered together with the
owned ring/context and completion location. The command's flip caveat on
printed page825 means a completed flush cannot certify a completed display flip.
This is a possible future completion mechanism, not a command currently emitted
by SrvrOS.

The pinned Linux v6.12
[non-render flush emitter](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/i915/gt/gen8_engine_cs.c)
uses an owned request/ring and post-sync scratch location. Its
[GGTT implementation](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/i915/gt/intel_ggtt.c)
separates insertion, mapping policy and invalidation. In particular, inspect
`needs_wc_ggtt_mapping`, `gen8_ggtt_invalidate` and their callers together;
copying only a flush register or one PTE store omits required context. These are
implementation references, not evidence that this Air's old allocations or
candidate entries are available.

Reference downloads and their SHA256 inventory are in ignored
`build/air-memory-next-20261109/reference`. Further implementation must also check
applicable Broadwell workarounds and the existing [completion prerequisites](intel-completion-prerequisites.md).

## Qualification and physical trial boundary

Keep ordinary startup, older diagnostics, exact device/firmware matching and
native gates unchanged until a separately reviewed provider exists. Host tests
must exercise the actual transaction's copied/stale owner, mapping, clock and
uncertain-store failures. Object/staged-image checks must bind actual addresses,
write widths/values, source and image isolation. VM evidence tests refusals and
persistence; it cannot accept native memory ownership.

Each new native operation needs its own exact recipe, immutable staged artifact,
in-guest progress, saved prerequisite checkpoint, bounded execution and strict
collector. Preserve existing diagnostic deadlines; do not lengthen reset or
owner limits to disguise a slower new operation. Capture completion separately
from grants. Saved safe outcomes return to Ubuntu; retained uncertainty halts
visibly. Keep volume1%, no interactive input for automated trials, and the
accepted reset payload/recovery until replacement qualification is complete.

## Software prerequisite: handoff lifetime enforcement

The [handoff core](intel-handoff.md#software-handoff-lifetime) now seals ownership
to the original object, pins admission validation, captures input storage, binds
the provider and rejects reentry. Closing stops new reservations before checking
retirement; copied owners and alternate callbacks cannot release the pin. This
is necessary groundwork for milestone1, not its native transfer proof. The
populated candidate interval remains unavailable and no hardware assurance bit
changes. Host cases exercise the actual handoff/space/exclusion implementation;
they do not substitute for the future native provider.

## Accepted native prerequisite capture

The separate [cold-takeover preflight](intel-takeover-preflight.md) reads all five
reset controls and GDRST with a fresh same-parent/epoch engine census. It addresses
a gap left by BCS-only qualification before choosing a broader takeover sequence.
Its completed readout and sampled quiescence remain separate from any reset or
GGTT transfer authority; this does not complete milestone1.

Air7,2 source `d860b63f` / release `b8afda22fe3f051e` now accepts that bounded
read-only capture: two identical zero reset-control/domain samples after a
complete stable census, verified borrow/parent return and alias retirement.
See the [accepted observation](intel-takeover-preflight.md#accepted-air72-observation).
It narrows the sampled-state uncertainty; posted-write/prefetch/cache/display
retirement and an explicit exclusive interval remain unproved. No milestone1
GGTT grant or mapping writer is accepted.

The isolated [all-engine prepare/hold/cancel trial](intel-engine-prepare.md)
now has one accepted bounded maintained readiness interval under a registered borrow
on source`ee4a15bc`:98,274/100,000us, fresh zero geometry, ten exact acknowledgements,
raw engine/display/HDA preservation, both borrows returned and13 aliases retired.
The1,726us margin is narrow and does not guarantee repeatability. The next adapter
work targets duplicate nested-census validation while retaining full provider
boundaries and every deadline, before considering additional reset work.
It must preserve all inherited backing and return after exact engine/display/HDA
comparison. It adds no GDRST, PTE, command or memory-transfer capability and does
not itself complete milestone1.

## Reset integration boundary after preparation qualification

Air7,2 has separate bounded passes for disabled-entry BCS reset/preservation
(source`f68ab030`) and five-engine prepare/hold/cancel/preservation
(source`292163ac`,93,246/100,000us). They cannot be concatenated as a maintained
ready interval: the latter explicitly cancels every request and returns its
borrow. A broader reset must obtain fresh readiness and keep its original
registered borrow through reset, settling, cancellation and preservation.
It must advance the owner epoch before any possible reset store, reject stale
censuses and preserve completed prefixes on uncertainty.

The immediate implementation step is the existing BCS-only adapter's
[provider-boundary integration](intel-bcs-reset.md#native-provider-boundary-integration),
with its generic core and exact disabled-entry/domain8 gate unchanged. This
reduces redundant full admission while preserving raw observations; it does
not turn an old preparation result into reset permission. Before a broader
writer, review each engine/domain and reset side effect against pinned PRM
register definitions and upstream ordering, define post-reset controls rather
than assuming ready3 survives, and qualify the whole single-lifetime path
within existing budgets. Do not stretch deadlines to compose separately tested
operations. No all-engine reset or GGTT store is introduced in this step.

After reset, a stable empty census still does not retire outstanding DMA,
prefetched requests, translation caches, firmware/SMM clients or display
readers. The reset register's non-posted completion applies to that register's
operation; it is not a witness that earlier memory writes reached their target.
An owned ring/status/completion location is required before using a command
as a cache/TLB completion witness. The candidate populated GGTT window and
its physical targets remain inherited allocations, not an available arena.
Therefore all eight completion obligations (mask255) and the zero-native-
assurance gate stay intact.

The provider-boundary BCS retry now has a matching native pass on source
`4873e6bd`:61,212/100,000us core,207,311/300,000us owner and279,649/500,000us
outer, with full engine/display/HDA preservation and clean retirement. The
[reset contract](intel-bcs-reset.md#native-provider-boundary-acceptance-2026-11-09)
records the exact-source evidence and already-disabled-only scope. This closes
that adapter qualification step; it does not close any of the eight ownership
obligations, qualify enabled shutdown or authorize a broader reset/GGTT writer.

## Next requester prerequisite: conventional PCI Advanced Features

The reference Air7,2's GPU exposes MSI90/PMd0/AFa4, with AF TP/FLR capabilities,
not a PCIe Device Status capability. The new isolated
[PCI requester capture](intel-pci-requester.md) observes that chain, bus-master
command and AF control/status twice under an original registered GT borrow.
Raw read completion and TP/BME masks stay separate from comprehensive DMA
completion, firmware exclusion and interval ownership. No configuration/reset
writer or positive hardware assurance is added. Native capture is now accepted
on source `fe6677c5`, release `3ff42f33e6c01391`:27,036/100,000us, both snapshots
match, BME enabled and TP clear, borrow returned and10 aliases retired. This is
one read-only capture, not DMA drain or an interval transfer. The next block
composes maintained preparation and an exact reviewed action under one original
lifetime; separate cancelled receipts cannot provide that authority.


The [native held requester capture](intel-held-requester.md#native-combined-result)
now accepts one read-only composition under the original preparation borrow:
source `8559ac44`, release `67a178af16c8983f`,96,728/100,000us with cancellation,
preservation and clean return. Its explicit provider witnesses and lossless
receipts create no reset or GPU interval authority.

The separate [reset-capable composition](intel-engine-held-reset.md) is now
locally/VM qualified: payload `d22194cd`, release `a25250e9a1f62f9e`, qualified
harness `41bb435f`. It owns the epoch change and mixed post-reset control state
under the same original borrow, retains the exact BCS8-only gate and original
bounds. The first native run completes both pulses, mixed controls, preservation
and clean retirement but misses the whole preparation deadline at103,702/100,000us;
it remains a timing nonpass with no native combined acceptance. All eight ownership obligations remain
open. GPU range transfer, owned command/mapping completion and reader retirement
remain distinct reviewed gates; neither a reset ACK nor PCI TP clear supplies
those assurances.

The next held-reset timing retry is source`8b91de5b`, release`b63d89044865e7a8`.
A fresh CPU translation walk shares ancestors inside each excluded endpoint
comparison while checking every leaf; no census or ownership check is removed.
Host/native-image/VM qualification passes, but timing acceptance remains pending.
This CPU page-table observation grants no GGTT or GPU-memory authority.

Its first native run (`session-00065fe36794a009-00`) refuses the excluded
inherited backing/window revalidation before any wake/reset write or mapping.
It returns cleanly with prior files preserved, but produces no preparation
timing measurement. The exact failed admission predicate remains to be captured;
no native optimization or ownership acceptance is added.

The next bounded diagnostic is source`e0ab9800`, release`b726c22e43838e36`:
one original first-failure witness, retained through cleanup and printed after
exclusion. Host/image/VM qualification passes. Its native run now records the
entry-context refusal: two registered address spaces (`phase=1 reason=7 value=2`)
before walking the framebuffer range. No wake mapping/write or reset occurs.
Next qualify diagnostic startup ordering to establish the existing sole-root
precondition; retain root/occupancy checks and all deadlines. This evidence
neither accepts combined timing nor adds GPU-memory authority.


The pre-user-init combined retry is now qualified in source`9c788f3f`,
release`8d3839aaa57f707d` (main`486b6d2a`). Its isolated main defers user init
only for the exact terminal held-reset recipe; ordinary-image service startup
and diagnostic save/unmount/return/halt paths pass separate VM regressions.
Original sole-root/count/occupancy guards, all preservation work and100/300/500ms
bounds remain. One native trial will exercise the full maintained preparation,
PCI capture, BCS8 reset and cancellation lifetime. Native timing, all255
completion obligations and managed GPU-memory/tear-free acceptance remain open.

## Current follow-up: original-source buffer ownership

The [v30 original already-disabled source](intel-startup-source.md#native-result-original-already-disabled-route-accepted)
now passes one native lifetime on runtime `82dd3da8`; preparation is
97,434/100,000 us. It supplies the live source boundary for the separate
[v31 private-buffer binding](intel-startup-buffers.md), not a later memory grant.
V31 prepares two full private padded allocations outside the hardware budgets,
registers RAM holds through the complete outer lifetime and binds them as a
registered child of the actual live source. Full verification and exactly-once
release follow clean outer retirement; uncertainty retains RAM/root. Encodings
remain data only and transfer refuses with zero assurances/255 obligations.
This implementation does not complete the exclusive interval or first GPU PTE
store milestones. The subsequent exact native kind 2 run now accepts this binding, as below.


V31 now [accepts one native original kind 2 buffer lifetime](intel-startup-buffers.md#native-result-original-already-disabled-route-accepted)
on runtime876b500e/releasec154: both full RAM holds survive actual outer
retirement, four full patterns pass and 2,712 pages release exactly once,
DMA57→57. Preparation98,198/100,000 us and full parent deadlines/retirement pass.
Enabled entry and repeatability remain pending. Exclusive live GPU interval,
usable GPU addresses, cache/completion/reader ownership and PTE publication are
still required; all255 obligations/0assurances/0managed GPU pages remain.

The next [source-bound transfer bridge](intel-startup-transfer.md) closes the
software registration gap between original RAM/source and generic address-owner
admission/live/close. Its native adapter supplies zero assurances and all255
obligations, so no interval is imported. This is the provider-facing lifetime
needed by a future audited takeover, not completion of native milestone1 or
permission for a first PTE store. Both full buffers and original CPU exclusion
remain bound through the original parent clocks and retirement.


## Current registered-transfer checkpoint

The separate v32 [original-source transfer owner](intel-startup-transfer.md#native-original-kind-2-lifetime-accepted)
now accepts one native kind 2 registration/refusal/check/close lifetime on
`f638ae7c` / `8d0181c0ed0a4708`, with full preservation, original source/RAM/root
retirement and verified media/recovery. This closes the software lifetime
prerequisite; milestone 1 above remains open. The next bounded implementation
is the [maintained original-source requester hold](intel-tearfree-roadmap.md#current-original-source-transfer-result-and-next-ownership-step),
which must enclose its child rather than restore before that child starts.
Existing PCI observations and old claim receipts cannot supply this lifetime.
Keep all255 completion obligations and zero positive hardware assurances until
their real witnesses are implemented; no first PTE writer is authorized by the
new acceptance alone.


## Maintained source-requester checkpoint

The separate [v33 original-source requester](intel-source-requester.md#native-result-original-enabled-entry-lifetime-accepted)
now accepts one native kind 1 lifetime on source `a7c84ce5` / release
`6f8fea336425b123`. The actual source/epoch, both RAM holds, transfer/root and
CPU exclusion remain registered through PCI7→3→3→7, inhibited child and full
closing validation. Requester658us, child38us, preparation98,884/100,000us,
complete preservation/retirement and full RAM patterns/exactly-once release pass;
strict raw, media and recovery proofs are banked. Disabledv33 route,
pending-drain branch and repeatability remain unaccepted.

This closes a control/lifetime prerequisite for native milestone1; it does not
complete that milestone or import any interval. All255 completion obligations,
zero positive assurances/managed GPU pages, cache/prefetch/translation and
actual display-reader ownership remain open. Command readback and AF clear do
not prove internal graphics accesses have retired. Integrate deferred main,
then establish the actual reviewed live witnesses before the first GPU PTE
transaction; no unchanged refusal retry is needed.

## Live held-child audit boundary

After native v34 readiness qualification, the separate
[v35 requester/cache/display-reader audit](intel-source-audit.md) binds fresh
PCI/AF, CPU cache-context and all three primary/cursor/sprite vectors inside the
original held child. This closes a same-lifetime observation gap; it cannot clear
any completion bit or complete milestone 1. Inherited display backing remains
pinned. Next actual transfer still needs documented outstanding posted/prefetch
completion, GPU cache/translation ordering and every affected firmware/display
reader's exclusion or retirement. No new PTE, submission or display writer is
introduced by the audit.


The earlier source-bound cache prerequisite checks both full pinned private-buffer
ranges against fresh original CPU cache contexts; see [audit version 2](intel-source-audit.md#full-private-buffer-cpu-cache-policy-prerequisite).
Uniform hypothetical WB policy closes no actual CPU-alias/DMA/GPU-cache/reader
retirement obligation. Hardware interval transfer remains refused.

The subsequent [whole-root CPU inventory](vmm-alias-inventory.md#acceptance) now
accepts one native Air7,2 original kind2 lifetime onb10517bd/3c9c4bfc2b632cc4.
Two held samples check every reachable present leaf of the sole active root and
find only each original private span's expected mappings. Preparation94,806us
retains5,194us under the original100ms bound; original retirement/media/recovery
pass. This resolves the present CPU page-table alias observation for that lifetime,
without resolving stale TLB, other roots, GPU/IOMMU translation, DMA/prefetch,
cache coherence or affected firmware/display readers. Establish those witnesses
before importing an interval or allowing a GPU PTE transaction. All255 hardware
completion obligations stay open; zero managed GPU pages/native tear-free pending.

The [private-buffer CPU writeback](private-buffer-cache-clean.md) phase runs before
the original GPU lifetime. This is an actual bounded CPU maintenance operation
on the already held WB allocations, with exact line coverage, fences and closing
identity checks. It does not clear GPU cache, DMA, prefetch, translation or reader
obligations. No GPU interval or PTE/submission writer is enabled. Its source-bound receipt and native lifetime have now completed the qualification
and one native kind2 result recorded below.

Air7,2 runtime2bde9498/release3807a53c3829ba9c now accepts one original kind2
[private CPU translation/writeback lifetime](machines/macbookair7-2.md#native-private-cpu-translation-and-writeback-accepted):
2,712 local target invalidations,173,568 line operations and fourfences complete
in12,205/100,000us before GPU acquisition. The original held observations and
full retirement pass, with GPU preparation94,782/100,000us (5,218us margin),
exact2,712page release/DMA57→57 and offline file/recovery preservation
(1,530files/166sessions). Banks survive distclean; USB unmounted and no trial
or one-shot outstanding. Main4016 remains integrated, PR19/379 independent.
This accepts the targeted CPU operation for that lifetime only; all255 actual
GPU/DMA/prefetch/cache/translation/firmware/display-reader obligations and zero
assurances/managed GPU pages remain. Next establish device-side completion and
reader exclusion/retirement before GPU interval/PTE/submission authority.
Enabled route for this source, repeatability and native tear-free remain pending.
