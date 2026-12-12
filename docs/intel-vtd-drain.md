# Broadwell graphics-unit memory drain

The isolated `intel_vtd_drain` core implements one global read/write-drain
operation for the reference Air's graphics remapping unit. The distinct opt-in
**v36 native adapter** joins it to the complete original v35 held lifetime.
One bounded kind2 native lifetime is now accepted; see the
[first native result](#first-bounded-native-drain-acceptance). The inherited-framebuffer
desktop, old read-only DMA observer and v35 receipts remain independent, with
all255 GPU hardware obligations still open.

## Air dual drain under the five-engine hold

The separate `build/intel-dual-drain/srvros.elf` target recognizes
`srvros.intel-ring=dual-drain-v1` in place of the original v36 ring
option. The normal desktop and v36 image cannot select this operation.
This is a build and host-test target. It has no physical acceptance,
release installer profile or matching hardware receipt collector.

The [native adapter](../kernel/src/drivers/intel_dual_drain.inc) takes
the boot fence reservation before changing graphics PCI command from
7 to 3. The source driver prepares all five engines under its existing
GT and audio owner. It checks all five reset-ready replies and the
reset register at entry and around each of two global DR/DW requests.

1. Validate the Air DMAR, cache type, peer unit at `0xfed91000`,
   disabled translation state, root and interrupt table. Issue only
   the IOTLB high-word command at offset `0x10c`. Check global
   acknowledgement, faults and unchanged context, then unmap.
2. Reuse the vacant scratch address for the original graphics unit
   at `0xfed90000`. Require the original v36 drain at offset `0x50c`
   and retire the mapping. Neither command changes the remapping root.
3. Cancel engine preparations in reverse order. Verify both drain
   records at PCI restoration and hold the software reservation until
   the source requester has returned. A missing acknowledgement or
   ambiguous command prevents a successful return.

The existing preparation budget covers both commands. The peer root
stays disabled, so other masters can issue new requests. Intel limits
the completion guarantee to eligible untranslated memory requests
already at the respective unit. See [VT-d section 6.5.4](https://cdrdv2-public.intel.com/774206/vt-directed-io-spec%20.pdf#page=124).
Reset readiness supplies no GPU cache writeback or display retirement
guarantee. The adapter has no path to paint or flip a framebuffer.

Run `make test-intel-dual-drain` with `SRVROS_VTD_DMAR` pointing to
the Air's local DMAR capture to exercise both native source routes.
The boot recipe tests also run without the private capture.

## Why this mechanism

The accepted read-only observation, runtime `d5ad0c54`, release
`53460fd7c2c0f337`, session `session-00065f6cb059ee67-00`, already supplies:

| Field | Captured value |
| --- | --- |
| GPU | `8086:1626`, segment0/bus0/device2/function0 |
| Exact DMAR hash | `0x722775ad66626863` |
| Graphics DRHD | `0xfed90000` |
| VER / CAP / ECAP | `0x10` / `0x01c0000c40660462` / `0x7e1ff0505e` |
| GSTS / RTADDR | `0` / `0` in both snapshots |

CAP reports both read and write drain support. ECAP.IRO is `0x50`, locating
the invalidate-address register at `0x500` and IOTLB register at `0x508`.
Reuse this evidence; another unchanged observation boot is unnecessary.
See the [resource admission and original result](macbookair7-2-dma-observation.md#native-observation-accepted-2026-11-04).

Intel's [VT-d architecture specification, revision4.1](https://cdrdv2-public.intel.com/774206/vt-directed-io-spec%20.pdf),
sections6.5.1 and6.5.4, specifies register invalidation independently of TES/IES,
with queued invalidation disabled. A global invalidation with DR and DW completes
the supported memory drains before IVT clears. Writes reach the point where CPU
accesses can observe them; reads finish fetching their memory response data.
The specification's explicit disabled-state requirement avoids enabling
translation just to obtain a drain.

The Broadwell datasheet, **330835-003, June2015, volume2**, sections4.3.2,
4.3.3,4.3.7 and4.3.31, gives the matching capability fields, context-command
interlock and IOTLB layout. The retained copies have SHA-256:

- VT-d4.1: `b0c122a5fa927578ff963636dd3abe87aed0a28f73bbf50e74dc54c099bf4aeb`.
- Broadwell330835-003: `22368ca371590a6eb5d85c02256936d6eb92badc27d2345e5d6ce8bee9c128b3`.

Do not substitute graphics remapping activation. Pinned
[Linuxv6.12 graphics quirks](https://github.com/torvalds/linux/blob/v6.12/drivers/iommu/intel/iommu.c)
disable it for Broadwell, including `0x1626`. This unit's Ubuntu graphics device
also has no IOMMU group. That is consistent with the quirk, not proof that every
disabled-unit command works on this machine. A native drain still needs its own
bounded trial; no remapping-enable, root-pointer or queue writes are proposed.

## Operation and refusal

The one-use source binds its original owner, provider, lifetime, source epoch,
operation sequence, CPU root, exact topology/unit, GPU ID and original
preparation/GT/HDA/outer starts. The provider must independently match that
descriptor's address and registered child against the actual ownership graph.
An echoed description or a clear BME/TES bit cannot supply this registration or
exclusive invalidation-register control. Only scalar binding/progress/callback
data is copied for callback-integrity checks; ownership objects are not copied.

1. Admit the original lifetime and all **100/300/400/500ms** budgets, without
   starting a new allowance. Fresh ordered UC DWORDs bracket VER, stable
   high/low/high CAP, ECAP, RTADDR and CCMD with GSTS. Require the exact captured
   capabilities, RTADDR0, GSTS0 and FSTS0. CCMD must be its conservative default
   `0x0800000000000000`, including no ICC request. This last field was not in
   the earlier capture; the future writer must check it live rather than claim
   the old observation accepted it.
2. Read IOTLB high/low/high before any write. Only the reset value
   `0x0200000000000000` or a prior exact completed global DR/DW operation
   `0x1203000000000000` is accepted. Refuse pending, torn, floating, reserved or
   differently configured state. Recheck GSTS, CCMD and FSTS before issuance.
3. Write **one DWORD**, offset`0x50c`, value`0x90030000`: IVT, global IIRG,
   DR and DW. The upper DWORD includes the register's triggering upper byte.
   Never write its reserved low DWORD, invalidate address, root table, GCMD,
   context command, queue, fault status or the other remapping unit.
4. Poll at most256 fresh upper DWORDs, with original-lifetime guards, clocks,
   GSTS/FSTS and stable CCMD throughout. Require global+DR+DW request fields;
   only IVT/IAIG may change. After a definitely issued request, immediate
   self-clear is legal. Clear IVT must report **IAIG=global**, not ignored,
   domain or page granularity. A missing busy sample is not a failure by itself.
5. Repeat the full context, verify the reserved low DWORD and exact final high
   DWORD, and perform the final original guard/clock check. Validate counters,
   response trace, known issuance and advancing time before completion.

Zero/backward/expired/frozen clocks, failed callbacks, changed binding/epoch,
rolled-back progress, incorrect granularity or uncertain writes are terminal.
Every admitted failure retains its original enclosing lifetime. There is no
retry, command clearing, forced release or rollback API. Even success consumes
the descriptor; it is a completion witness within the held owner, not a release
or mapping capability. Raw context, initial/final command, poll responses and
first failed clock remain available for a future strict receiver.

## What completion would establish

Only **AT=00 requests to memory already processed by this graphics remapper**
are in scope. It does not cover peer destinations, ATS translated requests,
later requests or work still inside GPU pipelines/caches/prefetch queues.
Request generation must remain controlled if a later phase needs the drained
state to persist. A unit-wide drain is not a per-page allocation or source
ownership proof, and the other include-all DRHD stays untouched.

In particular, this cannot supply the independent flushed-pipeline prerequisite
of the [five-engine TLB protocol](intel-bdw-tlb-protocol.md). Do not turn a
successful drain, reset ACK or ready-for-reset state into that prerequisite.
Cache maintenance, every firmware/display reader and the source-bound private
GPU range/publication/restoration still need their own evidence.

## Native v36 adapter and collection

`build/intel-vtd-drain/srvros.elf` and `--intel-vtd-drain` select the distinct
15-token `srvros.intel-ring=vtd-drain-v1` recipe. Other images omit the writer.
Only this image defers user services with `vtd-drain-preinit` and emits wake
version36. The guest explains that no input is needed, saved safe outcomes
return automatically and unsafe retained state halts visibly.

The adapter retains the entire original private CPU preparation and v35
PCI/cache/alias/inventory/reader audit. After that audit, still inside the
original inhibited requester and five-engine hold, it registers its original
source/result as a dependent of that same provider. It uses the existing
cooperative EFI boot-observer/exclusion lease, IRQ exclusion and original
source/root/epoch/GT/HDA/outer clocks. This is bounded OS command serialization,
not proof of SMM retirement or a generalized IOMMU/firmware ownership grant.

Before mapping, the port checks exact DMAR bytes and the original resource
policy, fresh PAT/MTRR context and an empty dedicated VA. It maps one NX,
supervisor, writable4KiB UC alias at `0xffffc001f5150000`. Every register callback
checks the original ownership graph, live registration, actual translation and
entry attributes, fresh equal CPU cache context and original deadline. A clean
operation removes that exact alias, verifies absence and checks policy/clock
again before dropping its registration. Any uncertainty retains the enclosing
source/requester/engine/HDA/backing lifetime. Nothing clears a pending request.

The requester restoration gate independently rechecks the complete original
drain record: source and both bindings, callbacks, counts, full control/poll
trace, all four clock limits, actual alias retirement and enclosing child order.
A later damaged record cannot authorize restoring BME, even if the nested
operation had once completed. The old complete audit must also pass its own
independent return gate.

Historical `intel-vtd-drain: v=1 b=...` carries a canonical1552-byte little-endian record:
50uint64 header words, two eight-word contexts and256 DWORD poll positions.
The header includes original clocks/source, first failed clock, all counts,
initial/final controls, map/retire/registration, actual alias/cache attributes
and core flags (complete/busy/retained/original object/source/consumer).
`intel-vtd-table: v=1 b=...` preserves the independently decoded136-byte DMAR.
The receiver checks the operation against the original audit and its independently
parsed GT/HDA/outer binding, and independently computes the native UC policy.
No copied v35 receipt, foreign recipe/version, missing/duplicate record or false
completion can pass. Raw session files are saved before normalization/decoding;
the report retains the actual wake version36.

The [manifest workflow](device-workflow.md) selects `intel-vtd-drain-v36`, keeps
the old full audit matrix and adds port/core/boot/image qualification. The local
captured DMAR fixture is mandatory and content-bound; raw firmware stays out of
Git. Exact-stage QEMU validates refusal, saving, unmount and return only. Before
physical execution, preserve recovery and matching durable receipts, use the
local USB identity and volume1%, and collect the matching result on Ubuntu.
A VM has no matching Broadwell remapper and cannot accept the positive operation.

## Host qualification

`make test-intel-vtd-drain` passes20,154 actual-core cases, fatal ASan/UBSan
and23 compiled weakening controls. The matrix covers every callback position
of a multi-poll lifetime with source/progress/I/O drift, every clock/guard/read
failure including polling pauses, immediate completion,256-poll completion and
pending refusal, both admitted initial states, reentry/reuse, uncertain stores,
torn/foreign/reserved/floating controls and wrong completion granularity.
The original four deadline boundaries pass at their exact limit and refuse+1us;
a wholly frozen clock refuses final completion.

The core compiles with both GCC freestanding and the actual Zig kernel flags
under `-Wframe-larger-than=2048`. The original host-only checkpoint checked37 default/Intel image plans. The
new explicit v36 image alone links the core; ordinary and v35 images omit it. Current strict decoding replays the original raw DMA capture
and confirms both recorded capability values; that is revalidation of old
evidence, not a new native run. Documentation links pass. Durable local evidence
and pinned primary references survive `make distclean`.

The port fixtures cover both original entry routes, target faults, permission/
cache failures, every original callback boundary, no later register access after
a broken boundary, and the final original-record return gate. Fatal sanitizers,
compiled weakening controls and raw-first collector tests accompany them.
The private local `build/device-fixtures/macbookair7-2-dmar.bin` is checked against
the exact captured table; hosts without it skip these unit-specific positive
fixtures. Generic protocol and exact boot-gate tests remain available without
firmware. Frozen-source full qualification and native acceptance are tracked
in the local workflow run, not inferred from an initial model result.


### Native deadline failure and bounded retry

The first v36 native run (`b84dc1ef`, release `59f18ff1270fa5bd`) records one
expected global DR/DW completion, then fails the last verification at the
original preparation budget: last successful core clock99,915us, parent
rejection100,001/100,000us.49/50 register reads complete. The complete lifetime
is rejected; the alias and enclosing ownership remain retained. Offline files,
allocation and recovery verify. This does not accept even a completed nested
drain without its original full return.

The retry validates pure original identity before the clock callback, then
performs the full hardware census after that callback. It removes the duplicate
pre-clock census, keeping every predicate and the fresh final alias barrier
before register access. No deadline or polling bound changes. Phase envelopes
and the actual rejected timestamp use existing clock samples, with **no added
clock reads**; they describe inter-sample intervals, not exclusive function costs.
The canonical version2 receipt appends16 uint64 words (1680bytes total): calls,
full parent checks, failed timestamp, previous timestamp, failure stage (1parent
admission,2parent deadline), first/last sample, largest gap/ending phase, and
seven ending-phase interval totals. Failed zero/backward clocks preserve their
last valid prefix. Historical version1 remains decodable; new frozen manifests
require version2, so removing timing data cannot satisfy the new trial.

The collector allows a completed local audit followed by a retained failed
drain only inside that same faulted, registered, blocked, unreturned child.
The older v35 rule stays strict. CPU preparation is validated locally without
promoting full-chain completion. A well-formed negative run can be collected
for rejection; incomplete chains cannot be accepted through a supplied proof.


### Later return evidence and clock-only admission

Retry `8e26448a` / release `442502e3c2fc8288` records two matching original
kind2 runs. Both complete the drain (9,697/9,723us), retire its UC alias and
restore engines and requester by99,558/99,724us from preparation. The next
required full hardware validation takes1,596/1,592us; the enclosing transfer
then rejects101,154/101,316us. Both complete chains remain **incomplete**.
All prior files, offline allocation and installed recovery verify. Both raw
sessions are retained; unexpected multiplicity does not select a passing run.

The next adapter keeps clock callbacks to original software/CPU-root/alias/HDA
borrow identity and original time propagation. They authorize no hardware access.
All guard callbacks retain full original hardware admission. Register loads and
the single store still have a full hardware check after the final clock/alias
checks; CPU alias map/unmap and final child deregistration gain the same fresh
hardware boundary. The closing full census and all100/300/400/500ms limits stay
unchanged. A changed HDA endpoint, HDA alias or HDA borrow at a clock boundary
must prevent later register I/O, alias mutation and deregistration. Compiled
controls remove those individual closing checks to verify the barriers.

Declared-gap resource admission already validates every exact DMAR byte, so
that admission is used once per policy check. Reserved-region admission still
performs its explicit full topology validation; a reserved-region bad-table
case must stop before any map/write. Ordinary/read-only resource policy is
unchanged. Both model routes retain107 fresh cache and157 alias checks, while
full parent attempts fall from369 to161 in the immediate-completion model.
This is a call-count result, **not** a native speedup or ownership acceptance.
Version2 timing and all original protocol/return predicates remain mandatory.


Native `ef48998b` / `9679a4a7b8948d8c` completes drain/alias retirement in
8,479us and requester return by98,558us, then fails the enclosing transfer at
100,155us after the required1,597us closing full census. This remains an
incomplete retained original lifetime. One matching session, prior files,
offline integrity and recovery verify; no hardware authority is promoted.

The provider-consolidation retry preserves every full core guard and the same
107 cache/157 alias checks. Each register provider checks original identity,
registration, root, cache and aliases before its clock; it then rechecks clock
identity/registration, alias and fresh full hardware admission immediately
before I/O. The earlier duplicate full hardware call in that provider is
consolidated into the final call, with no witness or token reused across the
clock. Model full-parent attempts become110 instead of161. Separate compiled
controls must kill removal of the final load and store admissions when an HDA
endpoint changes at their clock boundaries. Closing census, alias map/unmap,
deregistration, complete-record requirements and all four deadlines stay intact.
The changed call count is host evidence only; native timing remains pending.


The `31c80788` native retry selects kind1/epoch2/mode2, unlike the earlier
kind2 samples, so its8,047us drain observation is not a controlled performance
comparison. Its child, engines, requester and pure transfer return, but the
final GT borrow return's two required full hardware censuses consume3,171us.
The original reset fails102,775/100,000us and retains the enclosing lifetime.
The existing collector rejects the completed-source/incomplete-reset combination;
raw-first preservation, independent original reset decoding and manual negative
review retain that failure without granting full completion. All prior files,
offline integrity and recovery verify. Neither route nor GPU ownership is
accepted by these partial returns. A subsequent reporting change must cover
this later-parent failure and preserve strict positive full-chain requirements.


### Explicit150ms aggregate policy (authorized2026-11-15)

The preparation-and-return100ms limit is a software diagnostic policy, not a
documented hardware expiry at that exact duration. The user authorized a modest
relaxation after the102.775ms final-return failure. Only the new VT-d image
selects150ms through `intel_diagnostic_timing.h`; ordinary images and the v35
audit retain100ms. All six nested source/reset/buffer/transfer/requester/engine
cores are separately compiled with that policy, rather than linking their
legacy100ms objects. The original start time is never reset.

Admission and source age remain100ms. Individual10ms hardware waits and poll
caps, GT300ms, HDA400ms, outer500ms, CPU maintenance100ms and all ownership,
cache, alias, preservation and complete-return checks stay in place. The
smallest applicable remaining parent budget still wins;150ms is no promise
that a150ms child can fit an already older parent. No new hardware assurance
or timeout recovery/retry behavior follows.

Version3 appends one uint64 policy value of150000 to the version2 raw record
(1688bytes total). The receiver requires exactly that value; it scopes nested
validation to150ms only for this explicitly admitted format. New workflow
manifests require version3. Historical versions1/2 retain100ms and cannot be
reinterpreted under the newer policy. Scope is restored on success and error,
with no process-global budget mutation or raw-evidence rewriting. Earlier
failed runs stay failed; they require a new physical trial to establish any
completion under this changed policy.100ms can remain a performance target
without being the correctness threshold for the extended diagnostic.


### First bounded native drain acceptance

Air7,2 source `e271fd2c` / release `03ea83a4578614d5`, session
`session-0006605639ae4307-00`, accepts one original kind2/epoch1/mode1 lifetime.
One exact command returns the expected global read/write-drain response in one
poll, with50 reads/53 guards. Native child and exact UC-alias retirement take
8,009us; complete preparation/verified return is102,810/150,000us. All original
engines/requester/source/reset/HDA/root and private allocation cleanup passes,
with offline file/allocation/recovery preservation. See the
[unit record](machines/macbookair7-2.md#native-disabled-state-vt-d-drain-and-diagnostic-return-accepted)
for precise counts, scope and retained earlier failures.

This accepts only the bounded AT00 memory already processed by this graphics
remapper. It does not close any of the255 full GPU ownership obligations or
supply pipeline/prefetch/cache/translation/firmware/display-reader completion,
managed pages, PTE publication, submission or page-flip authority. This source's
enabled route and repeatability remain pending. Ordinary images/historical
receipts still use100ms; individual hardware/parent limits remain unchanged.

The general collector must first validate the original raw VT-d receipt and its
checkpoint before projecting shared wake/completion fields under that receipt's
policy. It must not infer150ms from a command-line token. Each reader's policy
scope resets on success/error and the next historical session retains100ms.
The frozen original report's two false legacy-policy warnings stay archived;
corrected host replay preserves all raw bytes and the exact native result.

## Original full-GT composition

The separately selected [wire6 full-GT memory child](intel-bdw-gt-bootstrap.md#same-owner-post-reset-memory-preparation-wire6)
reuses this protocol after a full reset on its original new-epoch owner. It has
its own native provider, registration, two UC aliases, clocks and receipts;
the legacy source graph and v36 evidence are not transferred. The operation core
inherits the explicitly selected practical aggregate clocks, while ordinary and
legacy images retain their existing defaults. The256-poll cap and narrow AT00
processed-request scope are unchanged. One bounded native kind2 composition now completes; see
[the unit result](machines/macbookair7-2.md#native-full-gt-memory-child-completes).
Enabled-entry coverage, repeatability and whole-device ownership remain pending.
