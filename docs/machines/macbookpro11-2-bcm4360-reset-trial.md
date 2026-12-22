# MacBookPro11,2 BCM4360 reset trial criteria

**22 December 2026 — no-go for native STA attachment, reset or DMA.**
The [Ubuntu query](../../tools/fixtures/pro112-ubuntu-sta.txt) confirms
the simulated board 106b:0134 revision 0x2420 and radio 0x42069000.
Linux ran that query with its own PCI and DMA support. The Pro still lacks
a proven way to retire inherited work and recover independently if a
device access stalls. No trial image or boot authorization is provided.

## Native attachment review

### What happens before the query

On 89ebaf14b the [host harness](../../tools/test_pro112_attach.c) ran the
STA object against RAM with PHY 0xcb01 and the measured radio words. A
local instrumented copy recorded the driver phase, both window selectors,
access width and requested writes. Its original trace matched the
uninstrumented run byte for byte. Substituting the Ubuntu, warm and cold
PCI pairs gave identical requests. These are positions in one scripted
path. Physical replies could change the path.

| Phase | MMIO reads | MMIO writes | PCI configuration write requests |
| --- | ---: | ---: | ---: |
| Attach, accesses 1–817 | 587 | 230 | 131 |
| GET_REVINFO | 0 | 0 | 0 |
| Detach, accesses 818–820 | 3 | 0 | 0 |

- The first selector request precedes MMIO access 1. Of the 131 requests,
  66 address +0x80, 58 address +0x70 and six use legacy +0xac. The model
  redirects those six to +0x70. Native +0xac is the PCIe capability header.
  The [remaining +0xd4 request](../../tools/test_pro112_policy.inc)
  matches 0x0400 and causes no store.
- The first MMIO write is ChipCommon +0x28 at access 331. There are
  23 writes before the first D11 clock request at 384. The D11 wrapper
  at 0x18101000 receives 19 clock and reset requests, including six
  assertions, three releases and four IOCTL 5 requests. Accesses 788–800
  include **five more** clock and reset writes to the ARM CR4 wrapper at
  0x18102000, including two assertions. A zero `wl_reset` callback count
  misses those direct register requests.
- With the D11 window selected, accesses 677–737 include 17 writes in
  +0x200–0x37f, starting with 0xffffffff at RX base +0x228. They also
  touch four TX base and control pairs. The model allocated and freed ten
  rings, mapped no packets, published no queue and never granted bus
  mastering. A guard on producer updates alone misses these earlier writes.
- Detach reads +0x3064, +0x3068 and +0x308c. It provides no evidence
  that a partial attachment can unwind the preceding writes.

### Evidence from this unit

The [fence verifier](../../tools/pro112_fence.py) and
[reset audit](../../tools/pro112_reset_audit.py) covered 26 distinct
archived attempts. One refused before writing under its then-current
RP03 profile. In 25, the single Command change 0x0006 → 0x0402 left
memory decoding enabled, bus mastering disabled and INTx masked at
the checks through exit. Transactions Pending was clear at poll one.
Hold intervals were 20,090–20,107 µs. VT-d translation was disabled at
the samples. No sample proves retirement of earlier posted or internal
work. A readback can order posted writes as described in the
[Linux MMIO guidance](https://docs.kernel.org/driver-api/device-io.html#accessing-the-device).
The core still needs an independent indication of completion.

RP03 Device Status was 0x11 in 19 held sessions and 0x10 in six.
Six matched reboot and power-off pairs reproduce the difference. The
endpoint retained Device Status 0x12 and AER UE/CE 0x8000/0x2000 in
both profiles. The [RP03 recovery model](../../tools/test_pro112_rp03.inc)
requires clean status. The [Air pool reuse check](../../kernel/diagnostics/air_bcm4360.c)
also rejects 0x12. Keep those checks intact. Clearing sticky flags to pass
would destroy evidence and unchanged flags can hide recurrence.

Three complete D11 clock captures each returned the entry values in the
checklist twice. One earlier capture omitted IOCTL and another stopped
after one load. None observed a native release. The host guard stopped
11,960 pairs of indistinguishable release outcomes before IOCTL 5.
The [BCMA control sequence](https://github.com/torvalds/linux/blob/v7.0/drivers/bcma/core.c#L29-L70)
is a reference for core control. Its delays cannot establish full-chip
reset or a safe terminal state on this unit.

### Requirements in order of investigation

1. **Prove an independent exit first.** Identify a bounded way to stop
   the trial even if the CPU never returns from MMIO, and an independent
   witness of full-device reset or verified power removal. Cover every
   point from the first selector change, including forced clocks, CR4
   reset, partial DMA programming and missing logs. The
   [unit inventory](macbookpro11-2.md#bcm4360-pcie-recovery-evidence--21-december-2026)
   found no FLR, D3hot reset guarantee or qualified RP03 or firmware power
   cycle. A reboot, a shutdown record and `restore=reset` cannot supply
   that witness. If no route can be established, stop here.
2. **Establish containment before any new exposure.** Prove exclusive
   ownership, block every interrupt route and keep bus mastering off.
   Account for old work independently of the pending bit. Verify effective
   isolation for this requester through reset and link changes, including
   any bypass or peer path. For a query allow no DMA mappings, queue
   publication or master grant. A later DMA trial needs its own review of
   minimal mappings, fault reporting, invalidation and teardown. Require
   confirmed quiescence before reclaiming memory, consistent with
   [Linux PCI teardown guidance](https://docs.kernel.org/PCI/pci.html#stop-all-dma-activity).
3. **Qualify a Pro-specific owner offline.** The hosted policy and the
   read-only native BAR mapping do not implement this. Check selector
   ownership, target, width, value and ordering at each access. Require
   independent reset completion and evidence of new errors even when a
   bit was already set. Inject failure before and after each request.
   Verify that no failure permits a later store, run or DMA grant. The
   narrower D11 experiment below would cover only part of this review.
4. **Quarantine on uncertainty.** After possible exposure, stop device
   operations, retain containment and reserve all potentially reachable
   memory. No speculative detach, rollback, retry, scrub or reuse.
   Use only the qualified independent exit. Before readmission require a
   [new reset epoch and two fresh fenced and drained samples](../../tools/test_pro112_d11_recovery.h),
   recheck identity, link, ownership, selectors and error state, and verify
   Ubuntu recovery. An incomplete record remains a failed qualification.

The following 21 December proposal remains blocked independently of STA.

## What the experiment could establish

The narrow question is whether one bounded wrapper sequence produces
the expected *observations* on BCM4360 rev 3, D11 rev 42. The proposed
trial ends before the run command (IOCTL 5). It does not test MAC or
radio operation. A successful observation cannot authorize driver
attachment, DMA, a second sequence or a subsequent run command.

A stop before IOCTL 5 may leave forced clocks active and the core in
an unknown reset state. It is **not** a safe terminal state by assumption.
If safe termination from that state cannot be established, do not start.

## Admission checklist

Every row must pass independently. Missing evidence is a refusal.

| Gate | Evidence required before the first wrapper store | Current assessment |
| --- | --- | --- |
| Separate authority | Explicit approval of the specific native writes and recovery route, attended checklist captured, exact candidate qualified with workspace present and missing, pinned recovery verified and Ubuntu first | Future trial only |
| Identity and ownership | Same board, RP03 and 02:00.0 route, chip rev 3, D11 rev 42, expected BARs and WIN2. Exclusive access through termination including firmware exclusion, no competing client or selector change | Identity captured. Exclusive control unproven |
| Containment and drain | Bus mastering off, INTx masked, no other enabled interrupt route, no queue or DMA grant. Establish old work retired or independently contained before reset, including posted work. Maintain the fence until recovery | Command 0x0402 observed. Pending clear and elapsed time do not establish drain. Translation was disabled |
| Register path | Revalidate the specific candidate's aligned 32-bit single accesses, UC type, no aliases and bounded mapping lifetime. Permit stores only to wrapper clock and reset controls. No broader writable BAR or reusable mapping. Check the emitted instructions and injected cleanup failures | Existing verified image is read-only |
| Entry and error baseline | Two fresh guarded samples of IOCTL 0, IOST 0x1008, RESETCTRL 1 and RESETSTATUS 0. Freeze the observed RP03 profile for this attempt. Preserve endpoint PCI, AER flags, masks, pointer and header. Establish independent coverage for errors hidden by sticky bits | Passive values captured. No same-bit recurrence detector established |
| Timing and meaning | Establish that assertion is effective and held long enough before release. Bound internal propagation and validate release semantics, or independently contain every outcome of the limited observation including a lost assertion, late release or rebound | No rev-specific guarantee or independent completion indication established |
| Failure exit | Demonstrate an independent bounded abort and full-device reset or verified power removal from every exposed state, including forced clocks, core still high, a stalled MMIO access and missing logs. Preserve evidence without relying on the affected path | RAM quarantine only. A routine reboot or shutdown log cannot prove endpoint reset |

## Bounds and verdicts for a future proposal

- Use one boot, one owner and one attempt. Limit the scope to the initial
  forced-clock transition, one assertion and at most one release. Keep
  the primary selector unchanged. No reset retry, PCIe flag clearing,
  bus reset, firmware loading, MAC access or compensating write.
- The host experiment uses a 6000 µs phase budget, 10 µs after assertion
  issue, another 10 µs after a valid high, a second high and an idle
  check. Release is polled every 10 µs for at most 5000 µs to the first
  low and confirmed 10 µs later, all within the phase budget. These
  numbers are **test parameters**, not qualified hardware bounds. A
  software deadline cannot interrupt a load that never returns.
- Capture phase, operation, width, raw value, monotonic issue and return
  times, fence and error snapshots, last successful checkpoint and
  terminal disposition. Compare against the same boot's baseline. Keep
  the command issue, register observation and core completion distinct.
- **Refuse before exposure** on any failed gate, unknown value or
  incomplete record. **Quarantine after possible exposure** on timeout,
  clock failure, missing or conflicting response, rebound, loss of
  ownership, selector or mapping drift, link or error change, or inability
  to confirm release. Stop further device operations. No retry, no run
  command and no transition to a second phase. Use only the prequalified
  independent exit. Missing or truncated evidence counts as incomplete.
- **Observation complete** requires a complete trace, no detected drift,
  verified mapping retirement and fence retention, followed by independent
  reset evidence and verified Ubuntu recovery, PCI binding, default boot
  and filesystem checks. Even two matching lows leave release unconfirmed
  without an independent source. A later attempt needs a new reset epoch
  and two fresh, fenced and drained samples.

Before any proposal to run the core, separately establish protection
through the interval from the last sample to the action. An atomic
interlock or independently validated stability guarantee would address
that interval. Adding a final poll only moves it.
