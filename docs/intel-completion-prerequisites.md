# Broadwell completion prerequisites

The accepted [pinned HDA/display-reader audit](intel-pinned-reader-audit.md)
observes non-posted TXP clear and stable plane surfaces. It does not complete
posted writes or prefetched GPU work. The isolated image qualifies the
remaining engine, saved flip-wait and translation/cache-control state under one
cooperative GT wake lifetime. All eight completion obligations remain open.

## Why a zero control is not a completion fence

Intel's [Broadwell PRM Volume2c](https://cdrdv2.intel.com/v1/dl/getcontent/690789),
SHA256 `09b48addae09923e35dcbf0d07fcf8d578f060ac68d58c42bb9b66a76a7e0742`,
defines BTCR/RTCR/M1TCR/M2TCR/VTCR on printed pages180,1327,973–974,1713.
Their bit0 requests TLB invalidation and self-clears when complete, but the
programming prerequisite is a pipeline already flushed and clear of memory
accesses. An initially clear bit, idle parser or empty sampled ring cannot
establish that prerequisite. This image never writes those controls.

The same manual's RCS INSTPM pages824–826 and BCS INSTPM page159 mark the old
invalidation/flush bit positions reserved on Broadwell. Do not transplant an
older-generation INSTPM sync-flush implementation. RCS GFX_MODE is0229c (page618),
not the older-generation02520 offset; bit13 configures invalidation behavior but
is not proof that a flush completed. BCS BLT_MODE is2229c (pages177–179).
The independent host adapter fixture checks every actual register offset against
a separately pinned list, including the different VCS1/VECS TLB order.

MI_MODE at0209c/2209c reports parser/arbiter idle for RCS and parser idle for BCS;
it does not flush the execution pipelines or prove posted writes drained. Saved
SYNC_FLIP_STATUS at each engine's base+2d0 is described on pages1793 onward.
The manual forbids software programming it. Nonzero saved wait flags are useful
observations, not an exhaustive live display flip-pending witness. There are
no status acknowledgements, Stop Ring, reset, pipeline/translation flushes,
PTE changes or completion-buffer submissions in this image.

## Exact observation and lifetime

The [engine pages](intel-engine-reader-handoff.md) stay RCS02000, VCS012000,
VECS1a000, VCS11c000 and BCS22000. Each of two passes reads the existing six
ring/execlist DWORDs, saved flip-wait flags and the associated TLB control. TLB
addresses in that engine order are04260/04264/04270/04268/0426c. Each pass also
reads six RCS/BCS context words at0209c/020c0/0229c/2209c/220c0/2229c. This is
80 group plus12 context reads,92 total. Raw DWORDs are preserved as unsigned
decimal. Floating words, reserved TLB bits, state changes and invalid/expired
clocks refuse completion; active/busy but stable states remain observations.

A separate exact RO/NX/UC page at GPU MMIO+04000 contains the TLB controls.
Earlier cache/observer allowlists are unchanged; a dedicated predicate requires
physical identity, reserved resource coverage and a fresh unchanged PAT/MTRR
snapshot with independently derived effective UC. All nine aliases are prepared
before the first existing GT wake store. Only the earlier wake-request page is
writable; engine and TLB pages are RO. Guards retain the owned request/ACK/C0,
CPU0/IRQ exclusion, root, mapping and native firmware/backing prerequisites.

The core consumes a zeroed, address-sealed result once and keeps the100ms census
bound inside the unchanged300ms wake/500ms full brackets. The existing wake
protocol has three masked request stores; this image adds no device-control
store. Failed read-only observation can close a still-valid parent and return
incomplete diagnostics. Ambiguous mappings, parent faults and unsafe retirement
retain mappings/wake/exclusion until reset. No partial data becomes acceptance.

The wake receipt is version4 with nine maps/cache checks and92 engine/context
reads. Older versions retain their own strict counts and native contracts. The
new receipt independently derives enabled/queued/saved-wait/TLB-pending/parser
idle masks, binds timing to that wake lifetime, validates full raw coverage and
fresh native/UC/checkpoint provenance. The obligations mask stays255: posted,
prefetch, pipeline, translation, cache, flip, firmware and backing. All authority
fields remain zero, regardless of the observed masks. No `scanout_handoff` grant
or memory reuse follows. The HDA inhibit and plane audits retain their independent
accepted lifetimes; combining separate boots cannot prove joint ownership.

The next isolated step is [BCS reset readiness](intel-reset-readiness.md), a
bounded request/ready/cancel handshake. It performs no actual reset or memory
completion, and keeps all eight obligations open.

## Next implementation boundary

Select a documented completion or controlled engine-reset path only after the
native state is known. A command path needs a driver-owned ring/context, private
completion backing and explicit ordering; it cannot reuse an arbitrary firmware
allocation. A reset path needs exact domain/side-effect and outstanding-memory
retirement guarantees while preserving the visible display. Then bind posted/
prefetch completion to maintained ownership before requesting TLB invalidation,
prove its completion and CPU/GPU cache ordering, and only then transfer a precise
backing/GGTT interval. PCI BME readback, CPU fences, arbitrary waits, parser idle,
saved flip flags and initially clear TLB bits do not replace these obligations.

The [bounded Broadwell TLB request/completion core](intel-bdw-tlb-protocol.md)
now implements the downstream five-engine sequence and fault handling. It has
no native provider/caller. Fresh pipeline/memory-retirement proofs remain
mandatory; this observer and its old recipes still perform no TLB writes.

### Reset and display recovery decision

On the Air7,2, Linux reports `af_flr pm` for GPU `00:02.0`.
Its PCI Advanced Features capability advertises both Transaction Pending and
Function Level Reset. The GPU was in D0 with its 1440×900 eDP panel enabled
during the read-only inventory. These observations establish capability and
current state.

| Path | Documented boundary | Implication for the first GGTT write |
| --- | --- | --- |
| GT full soft reset | `GDRST` bit 0 clears when the graphics reset completes. The captured run preserved the inherited display and translations. | The register documents reset completion. Outstanding memory, prefetch and cache completion still need a separate witness. |
| Conventional PCI AF FLR | Intel specifies that resetting `00:02.0` resets both display engines, the display audio codec and much of the device configuration. AF Transactions Pending describes non-posted traffic. | A display-preserving trial cannot use this path. An independent takeover would require panel and audio restoration, plus explicit memory-retirement evidence. |
| PCI D3hot to D0 | The processor datasheet describes internal initialization on this transition as optional. Linux lists a PM reset method when the No Soft Reset bit is clear. | Capability discovery supplies no Broadwell-specific proof of a completed drain or preservation of scanout. |

[Intel Broadwell Registers, pp. 609–610](https://cdrdv2-public.intel.com/v1/dl/getcontent/690789) ·
[Intel Broadwell Display, p. 125](https://www.x.org/docs/intel/BDW/intel-gfx-prm-osrc-bdw-vol11-display_0.pdf) ·
[Processor datasheet, §§3.2.30–3.2.34](https://cdrdv2-public.intel.com/330835/5th-gen-core-family-datasheet-vol-2.pdf) ·
[Linux v6.12 PCI reset handling](https://github.com/torvalds/linux/blob/v6.12/drivers/pci/pci.c#L4303).

For any reset-based takeover that clears the inherited display, qualify a
separate recovery path first. Keep the inherited backing pinned until its
readers are accounted for. The native display path needs to demonstrate
ordered panel power and backlight sequencing, clocks and wells, eDP link
training, and a restored pipe scanning the known-good mode. The saved
pre-reset checkpoint and return path also need to work with the panel dark.
Even after those recovery steps are ready, the first GGTT write requires
independent requester exclusion and completion of outstanding memory work.

Exact release `9b727e958b7591d3` passed two recovery rehearsals in QEMU
without a guest framebuffer. With its workspace attached, the image refused
native GPU access, saved its diagnostic, unmounted cleanly and requested reset.
With the workspace missing, it halted and reported the failure over serial.
An injected VGA device was rejected by the framebuffer check. These results
cover boot and return without a framebuffer in QEMU. Native recovery after
an in-flight display reset remains unqualified.
[Rehearsal commands](device-workflow.md#intel-recovery-without-a-framebuffer).

## Engine and L3 acknowledgement trial

The isolated wire12 image samples the five `MSG_IDLE` registers and
`MSG_L3_LPFC` at `0x8038`. `MSG_IDLE` bit 5 reports the respective engine's
pipeline flush-and-block acknowledgement. `MSG_L3_LPFC` bit 0 reports an L3
flush-and-block acknowledgement and the GPM unit clears it on sampling.
The collector reports each raw word and each engine bit that rose across the
original Prepare for Reset requests. It reports individual L3 samples without
attributing a sampled bit to a software request. An absent bit cannot rule out
a short acknowledgement. [Intel Broadwell PRM Volume 2c, pp. 805–814 and 859](https://cdrdv2-public.intel.com/v1/dl/getcontent/690789).

The first two snapshots bracket the original five Prepare for Reset requests
under PCI Command 3. The second ends before the reset core enters. The third
follows the original reset, remapper and GGTT maintenance, translation
preservation, and primary and auxiliary display checks. It finishes before
requester restoration. Each snapshot uses a fresh, exact read-only NX UC3
alias and the existing parent clocks. Faulted or floating reads and uncertain
alias retirement prevent parent completion. The new probe adds 18 reads and
three temporary aliases. All message registers remain read-only to SrvrOS.

An observed engine transition identifies the engine pipeline acknowledgement.
The usual VT-d completion still covers only requests that reached that unit.
The Power Management L3 word remains observational, and neither receipt
supplies GT-wide posted-write visibility, prefetch completion or display-reader
retirement. A private command can establish visibility for its own scope once
an executable ring and its completion backing are independently owned. Keep
all writable GGTT and scanout authority closed until those remaining proofs
are available. [Private BCS completion](intel-bdw-bcs-flush.md).

### Native wire12 result

MacBookAir7,2 ran release `9d2b6c6ea286892a` from source `fd2bcf6e` and
returned to Ubuntu automatically. All five reset controls reached Ready for
Reset. The message snapshots, taken before preparation, after preparation and
after maintenance, showed engine flush-and-block masks `0, 0, 0` and L3 flush
acknowledgements `0, 0, 0`. The first two complete vectors matched. After
maintenance the VEBox and blitter message words changed from `0x1f` to `0x10`,
while their flush bits remained clear. The L3 bit can be transient, so the
sampled zeros leave L3 completion unresolved.

The snapshots took 284, 283 and 295 µs. All three read-only aliases retired,
all 129 translations matched, and both live display checks completed.
Preparation took 229.362 ms and the enclosing trial took 460.760 ms under the
wider diagnostic policy. Preparation, GT and HDA exceeded the original
timing limits. The saved exit log, offline USB integrity and Ubuntu recovery
verified. The run closed as `DIAGNOSED`, with zero PTE writes and zero managed
pages. The observations leave outstanding GPU accesses, prefetch, and cache
completion unproved.

### Firmware interference check inside the original GT owner

The current wire12 image reads `MSR_SMI_COUNT` (0x34) on the preinit boot
CPU with interrupts disabled. Admission requires native GenuineIntel
CPUID signature 0x306d4 and architectural MSR support before reading the
32-bit counter. Intel documents this register for Broadwell 06_3DH through
SDM Volume 4 section 2.15 and Table 2-20. The snapshot applies to the
executing logical CPU.
[Intel SDM Volume 4](https://cdrdv2-public.intel.com/835765/335592-sdm-vol-4.pdf).

The adapter samples once before entering the full-GT bootstrap borrow,
before each of its PCI Command, engine reset/control/fence and VT-d/GGTT
maintenance stores, immediately before returning the borrow, and again before
reporting the child complete. A changed count, including a wrap, ends the
diagnostic and retains the outer GT exclusion. The active child stays held
if it has yet to return. The clocks and allowed GPU operations stay as
specified above. The existing firmware-preservation tests still apply.

Flush summaries from version 2 require one `intel-smi-guard` record. The
record includes the first and last count, count of reads, last checkpoint
and fault. The collector binds those reads to the actual store and
retirement counters. Historical version-1 summaries remain replayable.
QEMU refuses the native path before this counter or any protected store.

An unchanged count only means these samples detected no SMI on the boot
CPU during this interval. It leaves other logical CPUs, firmware-owned
device activity, access between samples, outstanding GPU transactions and
cache effects outside its scope. It supplies no GGTT, DMA, cache, or
display-reader authority.

### Graphics memory arbitration observations

Version 3 of the flush summary adds two DWORDs to each of the original three
snapshots, all through the same read-only 0x8000 alias. `MSG_GO_GAM`
at 0x8028 reports which engine groups the arbiter allows to issue graphics
memory cycles. The collector decodes bits 0–4 and 6 for render, Media0,
Media1, VEBox, blitter and WiDi. `ECO_MSG` at 0x8040 reports GAM idle in
bit 0. The collector retains the raw DWORDs and requires all 24 reads on a
complete return. A partial sample never contributes a decoded value.
[Intel Broadwell PRM Volume 2c, pp. 403–405 and 587–588](https://cdrdv2-public.intel.com/v1/dl/getcontent/690789).

The result distinguishes observed graphics-memory admission from engine and
L3 acknowledgements. Both values are snapshots. The GAM idle bit defaults
to one, so a post-reset idle sample alone cannot distinguish completed work
from the register's reset value. This measurement grants no ownership and
does not establish completion of earlier accesses, prefetch or cache effects.

#### Native graphics memory arbitration result

MacBookAir7,2 ran source `b35b5219`, release `9b727e958b7591d3`, and
saved session `session-000660962df5b7a5-00`. Before preparation, after all
five engines reached Ready for Reset, and after maintenance, the arbiter
returned `MSG_GO_GAM=0x7f` and `ECO_MSG=0x1`. The decoded permission
mask was `0x5f` and the idle bit was set in each sample. Engine and L3
flush-and-block acknowledgement masks were clear in all three snapshots.
The sampled Ready for Reset boundary therefore supplies no evidence that
the arbiter revoked permission for those request groups.

All 24 reads completed and the three temporary aliases retired. The boot
CPU SMI count was 12 from the first to the last of 19 checks through
retirement. Both display packets and all 129 checked translations were
preserved. Preparation took 229.193 ms and the enclosing run took 465.384 ms
under the wider diagnostic policy. Automatic Ubuntu return, offline USB
integrity, exact log replay and recovery checks passed. The run closed as
`DIAGNOSED` with zero PTE writes and zero managed pages.

### Broadwell power controls during the GPU memory observations

Version 5 records the power manager's memory request at `0x40d0` alongside
the arbiter response. It reads `RC_CTRL0` at `0xa090`, `RC_CTRL1` at
`0xa094` and the RC6 promotion threshold at `0xa0b8`. The collector reports
hardware control, RC6 enable, timeout and evaluation modes separately. The
three-bit software target is a request. The threshold is a 24-bit count in
1.28 µs units. Both registers can retain values while hardware control is off.
[Intel Broadwell register reference, pp. 589–592, 1300 and 1315–1317](https://cdrdv2.intel.com/v1/dl/getcontent/690789)

Each sample reads 16 words through five guarded read-only mappings. The
first precedes engine preparation, the second follows preparation, and the
third follows the GT reset and primary-plane observation. All three run
with the existing GT wake held. The separate dark-display sample records
actual power state with wake released. These observations can distinguish
disabled policy from a configured target and identify a reset-induced
change. Context backing, exclusion of new requests and completion of
outstanding memory traffic each require separate evidence.
[Air7,2 dark-display samples](intel-bdw-edp-recovery.md#gt-power-state-during-the-dark-pci-hold)

The mobile Broadwell datasheet describes RC6 entry after render, blitter
and video workloads and outstanding graphics memory transactions finish.
`MISC_CTRL0[21]` selects whether entry requires both command streamer and
CP/MBC/DT idleness. The Air's captured locked word `0xc5280000` sets that
bit. An advancing residency counter with that policy gives evidence of
completed GT activity during the observed idle interval. Intel also
identifies RC6 entry as the main use of the power manager's L3 flush,
which requests completion status from the cache. The residency counter
carries no cache-response status or bank coverage. Continuing
requester exclusion, all-bank L3 writeback and display-proxy or firmware
retirement still need separate proof. On this Air, acquiring forcewake
leaves RC6 before the powered engine and L3 registers can be sampled.
The earlier qualification therefore cannot use those samples as evidence
of a maintained hold across an invalidation.
[Mobile Broadwell datasheet, section 4.4.2](https://cdrdv2-public.intel.com/330834/5th-gen-core-family-datasheet-vol-1.pdf#page=58)
[Broadwell PRM volume 2c, printed page 607](https://cdrdv2-public.intel.com/690789/intel-gfx-prm-osrc-bdw-vol-02c-commandreference-registers.pdf)
[Broadwell PRM volume 7, printed pages 744–745](https://kiwitree.net/~lina/intel-gfx-docs/prm/bdw/intel-gfx-prm-osrc-bdw-vol07-3d_media_gpgpu_1.pdf)
[Air forcewake comparison](machines/macbookair7-2-current.md#reset-free-primary-plane-flip)

#### Air7,2 inherited RC6 controls and reset reasons

Release `9eb54abb15203e80` (source `4888fb6d`) saved
`session-000660b9f65af921-00`. All 48 reads completed under forcewake and all
15 aliases retired. The three samples reported `RC_CTRL0=0x90040000`,
`RC_CTRL1=0x00040000` and `RC6_THRESHOLD=625`. Hardware RC6 and timeout mode
were enabled, the software target was RC6, and the promotion timer was 800 µs.

| Checkpoint | GAM request | GAM response | Allowed client mask | Engine flush ACK mask | L3 flush ACK |
| --- | --- | --- | --- | --- | --- |
| Before engine preparation | `0x00ff` | `0x7f` | `0x5f` | 0 | 0 |
| After engine preparation | `0x00ff` | `0x7f` | `0x5f` | 0 | 0 |
| After GT reset | `0x7fff` | `0x7f` | `0x5f` | 0 | 0 |

The post-reset request added `0x7f00` in the reset-reason field while the
six client permission bits stayed set. GAM reported idle and all four media
counters were zero in each sample. These measurements do not establish how
long the reason bits persisted or whether the clients were blocked between
samples. The USB evidence passed offline verification.

A host replay held each captured set of register values fixed for one modeled
PCI reset attempt. With either pre-reset sample, the guard invoked the modeled
block provider once and failed to observe a block. With the post-reset sample,
the existing reason bits stopped the attempt before that call. All three
attempts kept memory decode open and issued zero remapper drains and zero PCI
reset writes. The physical run closed as `DIAGNOSED` under its wider timing
budget.

### GT3 video memory request counters

Version 4 samples both video engines under the same GT borrow and inhibited
PCI bus master as the arbitration observations. Each of the three phases
reads `MFX_LAT_CT1` and `MFX_LAT_CT3` at 0x12870/0x12878 and
0x1c870/0x1c878. Bits 23–16 count outstanding reference-picture reads and
row-store/bitstream prefetch reads, respectively. The collector retains the
four raw DWORDs and decodes only complete phases. A complete run has 36
reads, nine retired read-only aliases and three observations of at most
10 ms each. A nonzero count stops the trial before its next transition.
[Intel Broadwell PRM Volume 2c, pp. 994 and 1034](https://cdrdv2-public.intel.com/v1/dl/getcontent/690789).

Each reading describes one queue at one instant. The registers default to
zero and the reads are sequential. Establishing a function-reset drain
still requires control of new requests and evidence for other clients,
writes and caches in the same dark-display ownership interval.

#### MacBookAir7,2 media counter result

Source `240f0c8d`, release `8e5b856650ecf306`, saved session
`session-000660b898e4a615-00`. Both video engines returned a raw zero in
both registers before preparation, after all five engines reached Ready for
Reset, and after maintenance. The three snapshots took 849, 848 and 856 µs.
All 36 reads completed and all nine temporary aliases retired.

At every checkpoint the arbiter still allowed requests (decoded mask
`0x5f`), and the engine and L3 flush acknowledgements were clear. The zero
counts therefore describe sampled queues only. The enclosing diagnostic
took 462.976 ms under its wider timing policy. Preparation, GT and HDA
exceeded their original timing limits. Raw log replay, offline USB integrity
and the installed recovery checks passed. The workflow closed as `DIAGNOSED`.

## Automated trial

```sh
make -j2 all test-intel-completion build/intel-completion/srvros.elf
python3 tools/hardware_boot.py stage --laptop-probe-volume YOUR_UUID --intel-completion-audit
tools/host-env.sh python3 tools/hardware_boot_smoke.py --probe-check --workspace-table mbr
tools/host-env.sh python3 tools/hardware_boot_smoke.py --probe-check --probe-missing-workspace --workspace-table mbr
```

Use the actual machine/volume/partition table and [Ubuntu workflow](ubuntu-device-agent-setup.md).
The distinct completion firmware request/image requires the exact14-token
recipe, including the existing engine/wake tokens and the new explicit
`srvros.intel-completion=read-only`. Ordinary/old diagnostic recipes cannot enter
it. Persist the native prerequisite checkpoint before any wake store; pause
periodic logging before serialized entry. The guest shows progress and needs no
human input. Volume1%, audio off; save/unmount/return after safe handled outcomes,
halt on retained state or unsafe persistence. Q35 must refuse before stores,
save and return; missing workspace halts. These VM results cannot accept native
registers, completion, cache/engine ownership or physical tear-free presentation.

## Accepted Air7,2 observation

Release `6c2fffbf241a110a`, source `a24c164a`, completed native session
`session-00065fb6dba7b000-00` and returned automatically. Both samples agree:
all five engines have zero tail/head/start/control, execlist low/high 1/0,
saved flip-wait zero and TLB-control zero. RCS/BCS context words are
512/24704/10240/512/0/0 in the order above. Derived enabled/pending/flip-wait/
TLB-pending masks are zero; parser-idle mask is 3. These are sampled states,
not completion witnesses. All eight obligation bits remain open (255).

The 92-read observation takes 63,525 us; the surrounding wake lifetime takes
231,818 us, with nine retired aliases/cache checks, 93 guards, three existing
wake stores and retained=0. Bounds remain unchanged. Native/checkpoint/UC,
complete 58,470-byte saved exit, zero collector attention/errors, prior-file
preservation, offline media, recovery/default/consumed one-shot all pass. The
[unit checkpoint](machines/macbookair7-2.md#earlier-engineflip-waitcache-prerequisite-audit-accepted)
records evidence and independent backup. No engine/TLB/reset/cache command ran;
no posted/prefetch, pipeline, firmware, translation, backing or tear-free
acceptance follows. Separate HDA/plane trials do not establish joint ownership.

## Historical validated Air7,2 candidate

Before the trial, source `a24c164a`, release `6c2fffbf241a110a`, was installed
and not armed, with native acceptance pending. The [unit readiness record](machines/macbookair7-2.md#engineflip-waitcache-prerequisite-audit-ready-for-hardware)
identifies451 passing validation jobs,21 core/25 actual-adapter fatal sanitizer
modes,46 detected compiled negatives,282 collector/staging cases and12-image
isolation. Exact-stage Q35 verifies no-store refusal/save/unmount/return and
missing-workspace halt; prior Intel/Haswell/VirtIO regressions pass. Conservative
saved-tail projection is60,192/65,536 bytes including1,536 allowance. Recovery,
media and independent evidence are recorded there. No hardware completion or
memory authority follows from these host/VM receipts.

#### Timing reset reasons and checking the block during maintenance

Version 7 of the flush summary binds the four packets to the requester's
slot-8704 reservation. The diagnostic checks the live reservation on each
guarded read. The collector requires the version 2 slot receipt for this
format. Earlier reports retain their original meaning.

Flush summary version 6 adds an observation immediately after the second GT
reset and epoch change, before memory maintenance starts. Each of the four
packets reads the request, arbiter response, five engine states, L3 state and
GAM idle on both sides of the media and power samples. All 100 register reads
use read-only aliases. The collector compares the two packets surrounding the
maintenance interval with the intervening request samples.

While PCI bus mastering is inhibited, existing guard checks also sample
`GO_GAM_REQ` through the verified wake mapping. The trace splits at raw-word
changes and completed reset pulses. A change in bits 15:8 is timestamped from
the start of the last read with the old value to the end of the first read
with the new value. The report gives the largest gap between samples, the
last observed bits and any overflow of the 32-span buffer. Sampling pauses
during each reset pulse and ends before bus mastering is restored.

The report distinguishes a sampled block and fresh engine/L3 acknowledgements
from a quiet queue or a reason bit that stays set through the final read.
The retained time bounds describe the observed transitions. Exclusive blocking
of all future requests and authority to issue a native PCI function reset
still require the display owner to control the request across the drain.

#### Air7,2 two-pulse request trace

Release `78276fdd559a38cd` (source `814eb242`) saved
`session-000660ba79e6f52e-00`. All 1,077 guarded reads fit in three spans.
Times below are microseconds on the guest monotonic clock.

| Completed reset pulses | Reads | First read began | Last read ended | Raw GAM request |
| --- | ---: | ---: | ---: | --- |
| 0 | 265 | 3,746,356 | 3,787,975 | `0x00ff` |
| 1 | 2 | 3,788,697 | 3,788,841 | `0x7fff` |
| 2 | 810 | 3,789,562 | 3,960,130 | `0x7fff` |

Bits 14:8 first asserted between 3,787,974 and 3,788,698 µs, across the
first pulse. They were still asserted at the final read, at least 171.431 ms
after the first observation. The largest interval between the start of one
read and the end of the next was 17.635 ms. Transient changes inside those
gaps or after the final sample remain unresolved.

Every sampled request allowed all six documented clients (`0x5f`). The four
packets also read an arbiter response of `0x7f` at both ends. Across the
83.615 ms memory-maintenance interval, the trace continued to show permission.
The five engine flush-and-block acknowledgements and the L3 acknowledgement
were clear at both ends of each packet. GAM reported idle and all four media
counters were zero. This leaves the request-block and GPU-write/cache-drain
prerequisites for PCI reset open. All 100 packet reads completed, all 28
aliases retired, and the USB evidence passed offline integrity checks.
