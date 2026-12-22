# MacBookPro11,2 BCM4360 reset trial criteria

**Decision on 21 December 2026 — no-go for native writes.** This is a
proposal for one future diagnostic on this unit. No image, write path or
boot authorization is provided. Keep the driver detached and DMA disabled.
See the [machine evidence](macbookpro11-2.md) for the inherited errors,
reset references, mapping audit and recovery limits.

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
