# MacBookPro11,2 BCM4360 reset trial criteria

**23 December 2026 — no-go for native STA attachment, reset or DMA.**
The [Ubuntu query](../../tools/fixtures/pro112-ubuntu-sta.txt) confirms
the simulated board 106b:0134 revision 0x2420 and radio 0x42069000.
Linux ran that query with its own PCI and DMA support. The Pro still lacks
a proven way to retire inherited work and recover independently if a
device access stalls. No trial image or boot authorization is provided.

## Interrupt and remapper audit

23 December 2026. The [offline audit](../../tools/pro112_reset_audit.py)
checks the PCI interrupt state and independently decodes both twelve-word
VT-d samples. Both must match the saved interpretation and unit profile.
The archive contains 33 distinct attempts with matching snapshot hashes.
Two refused before the Command write. Of the 31 held sessions, RP03
Device Status was 0x11 in 24 and 0x10 in seven. All 31 entered with
bus mastering enabled. The endpoint advertised pin 1 and line 0, with
MSI disabled on the endpoint and RP03 at inventory. Command 0x0402
masked INTx at the checks. Neither pin numbering nor a masked interrupt
establishes exclusive ownership.

All 62 passes on the include-all unit bracketed the reads with
GSTS 0x41000000. Translation, queued invalidation and interrupt
remapping were disabled at those samples. Table pointer status alone
cannot establish effective isolation. No evidence covers earlier posted
work, all peer paths or the entire interval through a reset. The hold
range is 20,090–20,113 µs. The first audit replay rejected Python
tuple pairs because the fixture used JSON lists. Both representations
are now tested against the same offset and value.

The interval from the hold check to the exit check ranged from
2,009,117 to 3,070,925 µs across those sessions. For the
[PMU control run](macbookpro11-2-bcm4360-query.md#measured-warm-pmu-control)
the checks were at 321,852 and 2,530,397 µs. The 2,208,545 µs gap
contains no intermediate fence snapshot. Equality at the endpoints
cannot prove continuous control. The audit rejects short holds,
truncated timestamps and out-of-order exit samples.

### Timing and Ubuntu returns

Run `python3 -B tools/pro112_return_audit.py RUN [RUN ...]` with local
archives for **held** trials. The [reader](../../tools/pro112_return_audit.py)
checks each four-file snapshot against live and replay hashes, then
uses the verified register slot timestamps from the remapper envelope.
Both the sampler and the PCI fence use the boot CPU's monotonic timer.
The last slot ends before page retirement. The firmware table address
and the Ubuntu IOMMU group cannot tell us what happened after that slot.

Across the 31 held sessions the final VT-d register read ended
5,804–6,019 µs **before** the initial PCI Command check. The final
read preceded the exit fence check by 2,035,082–3,096,979 µs.
There was no post-write remapper sample. The PMU control run
had gaps of 5,825 and 2,234,564 µs respectively. The PMU status
run had gaps of 5,876 and 2,255,102 µs. Its two clear interrupt
pending bits describe only those status reads. Neither is an
independent observation of the host interrupt route.

All 31 Ubuntu boot pairs changed boot ID and matched the original
driver, endpoint, link, group and core list. Twenty had complete
automatic service receipts for the restored selectors, GRUB, boot
selection and filesystem. Ten lacked a service receipt. One earlier
D11 check raced GRUB startup and failed. Its separate fallback passed.
The audit retains that failure. These are observations of responsive
returns. None provides a reset witness for a stalled transaction.

An independent trigger and a record of its effect on the card are still
missing. The [trace reader](macbookpro11-2-bcm4360-rails.md#offline-analysis)
can compare both supplies and reset simultaneously. Only synthetic
traces were available. The reader can now account for uncertainty in
sample times as well as voltages. A return to Ubuntu cannot fill that gap.

### Recovery archive cross-check

Add `--payloads DIRECTORY` to the return audit to check an independent
local archive. It uses the specified directory and validated release
IDs. It checks each distinct payload once and compares the manifest
digest, workspace and clean source for each run. Require distinct
candidate and recovery releases, one consistent fallback, Ubuntu first,
no pending selection and unique starting and returning Ubuntu boots.
A return may serve as the start of the next trial.

The 31 held sessions matched 25 candidate images and one recovery
image, `b9104e58fb899f42`. Recomputing the expected markers from the
saved log bytes agreed with collection and replay. **29 sessions had
complete marker sets.** The earlier shadow identity failure
(`975b331e6d009086`) and first D11 wrapper stop (`75f1d358e7700d61`)
both lacked `pro112-ccinfo:`. They remain failed diagnostics despite
successful PCI handback. Marker presence by itself cannot certify
a particular diagnostic, an independent reset or a safe retry.

The [clock return](macbookpro11-2-bcm4360-query.md#measured-chipcommon-clock)
locates both passes on the PCI fence timer. The final remapper read
ended at 295,620 µs, 5,854 µs before the initial Command check.
The delayed hold check at 321,668 µs preceded the first pass by
1,174 µs. The second pass ended at 326,216 µs, leaving 2,466,100 µs
until the exit check. The pass times establish ordering for this
completed trial. They provide no post-write remapper observation,
stall bound or evidence that the device stayed quiescent.

## Native attachment review

### What happens before the query

The [warm status replay](macbookpro11-2-bcm4360-query.md#clock-dependent-query-and-interruption-checks)
shows that the positions below depend on the simulated clock response.
The first D11 DMA probe moved from 677 to 662 with HAVEHT set, after
174 write requests instead of 179. The same 59 probes remained.
Keep containment in place from the outset. An access count cannot
serve as an admission rule.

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
- With the D11 window selected, accesses 677–738 include 17 writes in
  +0x200–0x37f, starting with 0xffffffff at RX base +0x228. They also
  touch four TX base and control pairs. The model allocated and freed ten
  rings, mapped no packets, published no queue and never granted bus
  mastering. A guard on producer updates alone misses these earlier writes.
- Detach reads +0x3064, +0x3068 and +0x308c. It provides no evidence
  that a partial attachment can unwind the preceding writes.

### Evidence from this unit

In the earlier 26-attempt review, the [fence verifier](../../tools/pro112_fence.py) and
[reset audit](../../tools/pro112_reset_audit.py) matched the archived
snapshots. One attempt refused before writing under its then-current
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

### Pro interrupt routes and DMA denial

**SrvrOS has no continuous native DMA or interrupt isolation receipt.**
At `a881fb7f9` a separate Pro diagnostic covers the kernel PCI and
I/O APIC write paths. A second test exercises a cold remapper in Q35.
The VM writer is absent from the Pro diagnostic and ordinary boot.

#### What the physical Mac supports

Run `python3 -B tools/pro112_route_hold.py --ubuntu ARCHIVED_ACPI` from
the checkout with this unit's saved ACPI directory. The
[comparison](../../tools/pro112_route_hold.py) pins the DMAR, MADT and
DSDT, checks two live Ubuntu inventories and reads the current boot's
kernel journal. The December 23 Ubuntu return from the clock run showed
translated default domains, queued invalidation on dmar1 and interrupt
remapping in x2APIC mode. These observations establish platform support.
SrvrOS cannot inherit Linux's ownership.

* Requester 0200 was alone in its Linux group. The include-all remapper
  at 0xfed91000 covered 22 PCI functions, including xHCI, storage and
  Thunderbolt. 21 had Command bus master enabled. The count describes
  configuration, not activity. An all-absent root installed here would
  affect the controllers needed to save evidence.
* On the pinned DSDT the APIC branch of RP03._PRT selects AR06. Device
  zero pin A maps to GSI 18. PCI0._PRT selects AR00 and device 31 pin C
  also maps to 18. Ubuntu reported both 02:00.0 and SMBus 00:1f.3 on
  that level-triggered input with i801_smbus registered. The native
  endpoint's PCI line byte of zero cannot identify this route.
* The MADT describes I/O APIC 2 at 0xfec00000 with base GSI zero.
  DMAR scopes that controller and HPET to the same remapper. Replacing
  the interrupt table requires preserving those routes and validating
  interrupt sources independently of endpoint MSI. A shared legacy
  input cannot identify which endpoint asserted it.

#### What is held continuously in Q35

Run `make test-pro112-isolation test-pro112-isolation-q35` on Linux x86-64.
The [freestanding controller](../../kernel/diagnostics/pro112_isolation.c)
requires the cold Q35 register profile for installation. It installs empty DMA and
interrupt tables, enables queued invalidation, verifies the latched queue
address and submits global context, IOTLB (read/write drains) and
interrupt cache invalidations followed by a fenced completion write.
It checks the queue head, status word, all four pages and fault status
before enabling interrupt remapping and then DMA translation. See the
[Intel VT-d specification](https://cdrdv2-public.intel.com/831418/vt-directed-io-spec.pdf)
and [descriptor definitions](https://github.com/torvalds/linux/blob/v6.12/drivers/iommu/intel/iommu.h#L362-L390).
The first run stopped because Q35 returned zero for the queue address
before enablement. Verify the address immediately after enablement
and before submitting any descriptor. The first secondary interrupt
fixture drove input 20 instead of 16. Moving it to another function
in the same slot gave a verified positive control on input 16.
Neither emulated input number describes the Mac's GSI 18.

Failure after any attempted write retains ownership. There is no restore
or retry. Host tests cut 288 operations and changed 384 register bits.

The [base cases](../../tools/test_pro112_isolation_q35.py) use TCG, a
halted guest CPU, no assigned devices and a single qtest writer.
A [PCI EDU device](https://www.qemu.org/docs/master/specs/edu.html)
behind 00:1c.2 issues traffic as 02:00.0. Before denial it can write
every test destination and assert both interrupt formats used for
positive controls (legacy INTx and compatibility MSI).

During the protected interval the writer records every command.
It allows only reads, PCI address selection and the two devices'
stimulus registers. All 32 stimulus writes left the tables and targets
intact, Command at 0x0402 and MSI disabled. The second device still
asserted the shared I/O APIC input. A temporary re-enable followed by
restoration invalidated the interval despite equal final PCI values.
This argument depends on exclusive control of the test environment.

Separate disposable VMs deliberately break exclusion to test each
layer. Twelve read/write challenges with bus mastering on produced
fresh faults naming requester 0200, direction and address for RAM, a
peer BAR and all four owner pages. A remappable MSI produced interrupt
fault 0x22 and no new local APIC pending vector. With QEMU 10.2.1,
**a compatibility MSI reached the local APIC with bus mastering on**.
With bus mastering off it did not. QEMU's
[compatibility branch](https://github.com/qemu/qemu/blob/v10.2.1/hw/i386/intel_iommu.c#L3989-L3993)
passes that format through. Do not promote these results to universal
interrupt exclusion or use them as evidence of physical peer routing.

#### Native route diagnostic

Build with `make pro112-route-hold` and select only
`SRVROS_PRO112_ROUTEHOLD=1` for Retina qualification. Check a returned
session with `python3 -B tools/pro112_route_hold.py --session SESSION`.
The [guard](../../kernel/diagnostics/pro112_route_hold.c) begins before
the one 16-bit Command change from 0x0006 to 0x0402. It requires
the existing GSI 18 entry masked with no pending delivery or remote
IRR, both MSI controls disabled and the expected pin. It repeats those
checks immediately after the write, after the hold and at exit.
The private build rejects further kernel PCI configuration writes to
bus 02, RP03 and device 31, and rejects changes to GSI 18 through the
I/O APIC API. A rejected attempt invalidates the run until reset.
It leaves unrelated routes alone. No BCM4360 BAR or VT-d store occurs.

A pass addresses these software paths only. Direct accesses outside
those APIs, firmware writers, existing work, requester aliases and
peer routing still require independent evidence. The native profile
has firmware pointers already latched and a noncoherent remapper.
A hardware transition requires an exclusive handoff, reserved and
visible tables, every live peer and interrupt route accounted for,
a verified drain and a bounded external recovery path. The Q35
controller explicitly refuses that profile before its first write.

The [host regression](../../tools/test_pro112_route_hold.c) changes
one bit on one sampled read of GSI 18. It covers all 32 bits in each
half of both passes at all four phases. All 512 cases latch failure
without rewriting either route. A simulated GSI 16 stays in service
and the USB Command value is preserved. This catches changes during
an observation. It cannot detect a pulse entirely between reads.

#### Physical route hold on 23 December 2026

Release `8bd929f9f4f823bc`, built from `a881fb7f9`, completed all four
checks. Each included two reads of the masked I/O APIC entry, the
port and endpoint MSI controls, pin and PCI Command. The one halfword
store cleared bus mastering and masked INTx. The pending bit was
clear on the first poll. Neither PCI error profile changed.

| Event | Time on boot CPU (µs) | Evidence |
| --- | ---: | --- |
| Last VT-d sample ends | 295,921 | Translation and interrupt remapping disabled |
| Entry check | 301,779 | Command 0x0006 |
| Immediate check | 301,898 | Command 0x0402 |
| Delayed check | 322,011 | Command 0x0402 after 20,113 µs |
| Boot snapshot | 2,529,272 | Taken after USB handoff and interrupt enable |
| Exit check | 2,815,979 | Command 0x0402, no rejected kernel route operation |

The [route verifier](../../tools/pro112_route_hold.py) checks the PIC
mask, ACPI and I/O APIC identity, the sole logged serial route,
xHCI ownership, interrupt enable, boot snapshot and its later durable
receipt in order. The [return audit](../../tools/pro112_return_audit.py)
requires the route checks for the corresponding trial. The times refer
to the fence log and snapshot markers, not individual interrupt reads.
The software guard remained in effect through the last check. **There
is no independent observation of the hardware throughout the 2,493,968 µs
between the delayed check and exit.** The last VT-d read preceded entry
by 5,858 µs. This run cannot establish uninterrupted enforcement, prior
work retirement, or control over firmware and other writers.

Both Ubuntu inventories contained the same 22 functions and 21 master
bits set. All identity, parent, pin and Command fields matched. The
only changes were the two audio controllers exchanging Linux IRQ
numbers 64 and 65. Both returned on their respective remapped MSI
sources. Wi-Fi and SMBus still shared line 18. The two Ubuntu boots
and the SrvrOS interval remain separate observations.

#### Keep a USB controller running in Q35

USB must keep working to save the native evidence. The cold all-absent
tables would also stop the workspace controller. The separate
[Q35 USB test](../../tools/test_pro112_isolation_q35.py) adds a
`qemu-xhci` controller at 00:14.0. The
[table builder](../../kernel/diagnostics/pro112_isolation.c) gives only
requester 00a0 a context. The test compares all eight pages against
an independently constructed image. The No Op profile grants two DMA permissions,
read access to the command and event segment table page and write
access to the completion page. Interrupt entry zero targets vector 97
and [compares every source bit](https://cdrdv2-public.intel.com/774206/vt-directed-io-spec%20.pdf#page=199).
Bus 02 has no root entry.

The positive control requires a successful No Op command completion,
unchanged command bytes and the expected local APIC vector. In fresh
VMs requester 0200 received a source validation fault (0x26) on that
same interrupt entry and eight DMA faults across both I/O addresses
and both backing pages, in both directions. The data and table images
stayed intact. Reading the write-only event page as a command faulted.
Pointing the event ring at the read-only command page left the data
unchanged but QEMU 10.2.1 still signaled the interrupt without reporting
a fault. An interrupt and a clear fault register alone cannot certify a
successful completion.

#### USB storage and controller shutdown in Q35

The [host test](../../tools/test_pro112_isolation.c) adds a separate
storage profile. Only the xHCI output device context needs a third
page with both read and write permission. The command page holds the
input contexts, rings and bulk command wrappers. The event page receives
status and sector data. The harness compares every translation and
interrupt table byte against the expected image.

A temporary read-only disk has a known pattern at LBA 1. The test
consumes the initial TEST UNIT READY failure before READ(10). In the
first experiment a direct READ completed at the USB layer with a failed
disk status and all 512 bytes outstanding. The test now checks the two
disk status records, the full sector, all ten xHCI events and unused
event bytes. It challenges the data buffer from requester 0200 before
the read and the backing page after shutdown, with bus mastering off.

The single-writer check starts after controller startup. It permits
a fixed sequence of doorbells, command publications and shutdown
writes. The controller disables the slot, advances the event dequeue
pointer, masks interrupts and halts. The test then disables its MSI
and bus mastering. A wrong sector and a temporary loss of the requester
fence between slot disable and halt each fail their respective checks
in separate VMs.

Run `make test-pro112-isolation test-pro112-isolation-q35`. The current
suite runs 114 cases, with 19 base cases, 12 No Op cases, 12 disk cases,
ten selective retirements, 19 three-level takeovers, 17 four-level cases,
12 concurrent USB and shared interrupt cases and 13 combined SATA
and USB cases. It builds a ROM for interrupt service. The SATA tests
also require `qemu-img` and QEMU's block debug support.
No assigned device or persistent disk is involved.

#### Retire USB DMA and interrupt entries in Q35

**Only the cold Q35 storage profile can enter this test.** The
[owner](../../kernel/diagnostics/pro112_isolation.c) needs the same
object, uninterrupted control of writes and a stopped USB controller.
The [transport](../../tools/test_pro112_isolation_q35.py) records the
successful slot disable, event consumption, masked interrupter, halt,
disabled MSI and cleared bus master bit. It checks PCI and xHCI state
throughout retirement. Requester 0200 remains fenced. Translation and
interrupt remapping stay enabled.

1. Clear the present words of interrupt entry zero and the 00a0
   context before clearing their high words. Remove all three leaves
   and their directory links. Keep the bus 00 root pointing at an empty
   context table. Compare all eight pages, including both wait slots.
2. Advance the queue tail once from 64 to 128 bytes. The second batch
   invalidates the context cache, IOTLB with read and write drains and
   interrupt entry cache globally. A fenced wait writes 0x51494452
   at offset 0x3040 in the image. The installation receipt at 0x3000
   is distinct. Require a matching head, tail, new status, full image,
   active remapper and clear fault status. Keep all memory and vectors
   reserved through VM destruction, including on success.
3. In separate disposable VMs, break the fence after the verified
   interval to test the result. Restarted xHCI could no longer read its
   command ring (fault 2 for 00a0). Requester 0200 faulted on DMA
   (1) and on interrupt entry zero (0x22, absent, versus 0x26 for a
   source mismatch before removal). The three USB buffers and all table
   pages stayed intact. Compatibility MSI still requires separate
   containment.

**CPU delivery is a separate check.** The
[Intel VT-d interrupt drain rules](https://cdrdv2-public.intel.com/774206/vt-directed-io-spec%20.pdf#page=125)
allow a fixed interrupt to be pending in the local APIC after the wait.
Vectors 97 (USB) and 81 (earlier positive control) were both pending.
An initial QMP NMI experiment left the guest halted and produced no
handler receipt. The [test ROM](../../tools/test_pro112_irq.S) now waits
for a separate RAM flag before enabling interrupts. It records each
in-service bit, counts the handlers and sends EOI. Both APIC sets then
emptied. A new rejected MSI did not increment either counter. With USB
EOI deliberately omitted, 97 stayed in service and 81 stayed pending
despite a successful remapper wait. Neither outcome authorizes reuse.

**Recovery limits.** The host interrupted each of 201 retirement and
verification operations. It also dropped each of nine table clears,
tested an expired deadline and rejected stale status, a stuck queue,
an invalid head and late faults. A lost tail acknowledgement precludes
retry even if the wait completed. In two VMs the supervisor withheld
a response after the second clear or after publishing the tail. It
terminated the blocked controller process after a 100 ms test timeout
and checked the retained state twice with QEMU still running. It then
discarded each VM. A separate cold VM completed the sequence. This
models a blocked transport. It gives no bound on a physical MMIO stall
and supplies no reset or power evidence for the Mac.

**Native dependencies.** The archived Ubuntu inventories on both sides
of the route trial agree on 12 functions on bus 00 and ten downstream.
Only SMBus had bus mastering off. As well as the verified GSI 18 sharing,
04:00.0, 05:00.0 and 07:00.0 all reported Linux IRQ 16. That number
alone does not establish the physical route. The two audio controllers
exchanged Linux IRQs 64 and 65. Account for sources by identity and
topology, including the I/O APIC and HPET scopes. The USB-only table
cannot replace the Mac's firmware state or preserve those peers.

#### Selective retirement with a live peer

Run `make test-pro112-isolation test-pro112-isolation-q35`. Ten more
VMs use a [separate eleven-page profile](../../kernel/diagnostics/pro112_isolation.c).
Both devices use I/O addresses 0x400000 and 0x401000, with different
backing pages. Requester 0200 has no DMA context. All table bytes are
checked independently, including the shared bus 00 context page.

| Device | Requester | Domain | DMA permissions | Interrupt entry and vector |
| --- | --- | --- | --- | --- |
| xHCI | 00a0 | 1 | Read commands, write events, update output context | 0, vector 97 |
| [PCI EDU](https://www.qemu.org/docs/master/specs/edu.html) | 0030 | 2 | Read one source page, write one destination page | 1, vector 113 |

Installation uses global invalidations on a cold unit. After disk
completion, slot disable and controller halt, the owner clears only
USB's present words, upper fields, leaves and directory links. The
second [queue batch](https://github.com/torvalds/linux/blob/v6.12/drivers/iommu/intel/iommu.h#L372-L390)
selects USB's exact requester, domain 1 with both drains and
[interrupt index zero](https://cdrdv2-public.intel.com/831418/vt-directed-io-spec.pdf#page=126).
The test verifies the descriptor bytes and observable behavior. It
cannot determine which internal caches QEMU actually evicted.

The [fixture](../../tools/test_pro112_isolation_q35.py) enables the guest
handlers after USB halt and before retirement. The second device copies
four distinct eight-byte words. One completes before removal, another
between present-bit clears and invalidation, the third remains busy
across the fresh wait and the last completes after verification.
Each write must reach its own page, raise EDU status 0x100 and run
the vector 113 handler exactly once. The local APIC must leave no
pending or in-service vector. USB memory is compared at every stop
check. The other INTx source can still assert the shared input while
0200 stays masked.

In separate VMs a restarted USB fetch faulted, an out-of-range peer
write failed and 0200 could not write the peer page or use either
interrupt entry. The initial source-mismatch check incorrectly expected
a zero fault address. For the surviving entry Q35 recorded index 1 in
bits 63–48. Require both the index and source validation fault 0x26.

**Uncertain completion.** A deliberately injected late change to the
USB event ring invalidated the stop evidence after the remapper wait.
A lost queue acknowledgement also barred retry. The supervisor stopped
blocked owners after the two present words were cleared and after tail
publication. In all four cases the peer completed another transfer
and interrupt with the exact partial or completed table image retained.
This is a simulated late write and process failure. It cannot qualify
a physical stall exit. No context, vector or data page was reused.

#### Takeover with outstanding work in Q35

The [takeover test](../../tools/test_pro112_takeover_q35.py) starts
with a cooperative emulated owner. The cold installer must refuse both
latched pointers alone and a working remapper. A separate retirement
entry accepts only the exact active Q35 profile, both queue indexes at
64, no faults and a byte comparison of all twelve pages. An advanced
producer, an extra interrupt entry or an old completion in the second
slot stops the handoff before any change. The first pointer test stopped
on the root address because it equaled the interrupt pointer command.
The corrected setup checks both register and value and verifies GSTS.

1. The old owner transfers a first word through requester 0200 and
   submits a second write before handoff. The supervisor checks the
   busy engine, the first word and the empty second destination. Both
   words identify this handoff. Only the old owner can finish its work.
2. Require both words, the source flag and pending vector 97. The guest
   services the interrupt and issues EOI. The old owner clears the source,
   disables MSI and bus mastering and releases control. Missing EOI,
   stale generation, missing release and a transient re-enable all fail.
3. The controller rechecks the release and memory while clearing the old
   interrupt entry, context and mapping. Its only remapper write advances
   the prepared queue to 128. Check the device context, domain 1 IOTLB
   and index 0 interrupt invalidations through a fresh wait at a separate
   address. The root, peer domain and peer vector 113 stay in place.
   Requester 0030 completes a transfer at the same I/O addresses backed
   by different pages. All pages and vectors stay reserved until VM exit.

**An idle device and a completion flag were insufficient.** Clearing bus
mastering early left EDU status 0x100 with the second word missing.
Stopping the controller process while the write was pending allowed the
write and interrupt to arrive after it stopped. Separate stops after the
first two clears and after tail submission left partial or completed
state intact. The peer still worked in both cases. A lost acknowledgement
and an injected late buffer change also prevented reuse or retry.

In independent VMs after retirement, re-enabling the old requester
produced fault 2 for DMA and 0x22 for remappable MSI. The guest still
handled compatibility MSI with bus mastering restored. It saw no second
delivery with bus mastering off. These are observations of Q35 under one
supervised writer. They cannot exclude other hardware interrupt paths.
The host tests interrupt 279 operations and alter 128 observation bits
and 384 inherited register bits. The exact Pro capability profile fails
before the first change.

#### Limits of the saved Pro handoff

Across all 31 held sessions the two include-all passes agreed within
each boot. All 62 had the same nonzero page-aligned RTADDR value.
The [decoder](../../tools/haswell_vtd_capability_audit.py) reports a
39-bit maximum guest address width, a 48-bit adjusted walk and no
page-walk coherency. The original Q35 mapping uses a 39-bit adjusted walk.
The Pro's GSTS 0x41000000 matches neither a cold install nor the
active cooperative case. Repeated register values cannot identify
the loaded tables or establish their ownership. No table was walked.

The saved reads omit IRTA, IQA, IQH, IQT and FSTS. No sample covers
the interval after fencing. There is no firmware release, record of
pending jobs or proof of prior DMA and interrupt retirement. The four-level
fixture below models delayed visibility. Actual cache maintenance and
inherited queue contents remain unverified on this Mac. The shared
interrupt, peer inventory and independent stall and reset requirements
still apply.

#### Four-level translation and delayed invalidation

The [four-level test](../../tools/test_pro112_four_q35.py) runs two
disposable 48-bit Q35 profiles under the same single-writer supervisor.
The [controller](../../kernel/diagnostics/pro112_isolation.c) accepts
the exact Q35 capability words for each profile. The cold installer
still requires the original 39-bit profile. The physical Pro matches
neither fixture.

Both domains use the same I/O addresses with separate backing pages.
Each has a private fourth-level page. The twelve high-address cases
use slot 1, setting bit 39 on both devices. With that bit cleared, a
read at 0x400000 faulted at level 4. The first check matched reason 6
but expected a zero PASID field. The recorded high word was
0xc0ffff0600000200. The test now requires the complete word, including
0xffff in that field. Five cases use slot 0 with both EDU DMA masks
limited to 32 bits, matching the observed width of the Ubuntu Wi-Fi
masks. A fourth level is still required.

* Stage ten clears in the CPU view. Publish once and compare the entire
  fourteen-page device view before advancing the tail. Withholding the
  top-level clear or reporting publication failure prevents submission.
  Reject a low alias, wrong context width or incomplete prior batch.
  The prior owner finishing its wait later cannot revive a refused owner.
* The supervisor holds the single tail write until the fourth head poll.
  The peer transfers data and the guest services vector 113 during this
  delay. QEMU processes the write upon delivery. After head and tail
  reach 128 the supervisor returns three stale zero samples before
  exposing the real wait word. This models delayed visibility without
  measuring QEMU latency or exercising physical cache flushes.
* Require the fresh completion and a second full image check. The peer
  transfers again after retirement. Re-enabled old DMA and remappable
  MSI fault separately. Damage to the peer's top level and a wrong
  nonzero token invalidate the result. A blocked owner or lost write
  acknowledgement leaves the image retained even if delivery happens
  later. Never repeat the submission.
* The host cuts 384 callback operations. Queue progress and completion
  visibility share a 256-iteration budget and the original absolute
  deadline. Completion at the limit succeeds. One more stale sample,
  a regressing head, a stuck queue or a deadline crossing fails.

These experiments use an identified cooperative predecessor. They
provide no way to adopt an unknown firmware queue. A physical proof
must cover cache maintenance, other writers and pending work through
every transition. All pages and vectors remain reserved until VM exit.

#### Concurrent storage and shared interrupts in Q35

The [combined test](../../tools/test_pro112_shared_q35.py) gives
domain 2 to xHCI at 00:14.0. Both devices use four-level walks with
32-bit DMA masks and distinct backing pages at the same I/O addresses.
IRTE 0 belongs to the retiring 0200 requester, IRTE 1 to USB vector
113 and IRTE 2 to a level-triggered input on vector 145. Two additional
EDUs at 00:1c.0 and 00:1c.1 drive Q35 input 16. The Mac uses GSI 18
for Wi-Fi and SMBus.

1. Complete the old transfer, service vector 97 and fence 0200 as in
   the cooperative handoff. Before publishing the ten staged clears,
   assert both shared sources. The [ROM](../../tools/test_pro112_irq.S)
   records the local in-service and trigger-mode bits for 145 and
   waits for supervisor acknowledgement. The first probe encountered
   QEMU's `145(level)` annotation. Only the combined test accepts that
   annotation and checks both local bits and I/O APIC remote IRR.
2. Configure the USB disk and issue READ(10) for LBA 1. Hold the
   data and status descriptors until the invalidation head reaches
   128. Check the pending USB vector and both asserted sources while
   the queue write is delayed. This spans the invalidation with an
   outstanding USB command. It does not time individual bus transactions.
3. Receive the sector and status. Clear the first level source and
   issue EOI. The second source must cause another entry before the
   USB handler runs. Clear it and issue a second EOI. Require the USB
   handler, both cleared level sources, no pending or in-service
   vectors and cleared remote IRR. Compare both pages, including
   the sector, status tags, event ring and untouched bytes.
4. Read LBA 2 with a new tag, pattern and destination. Check all
   twelve events, both USB deliveries and the returned ring credits.
   Trigger the retired device behind its INTx mask. Only the surviving
   source may cause a third shared delivery. Leave storage running
   and retain every page and vector through VM destruction.

A wrong sector, a changed status tag, a missing second EOI and a
temporary route mask all prevent acceptance. With the controller
blocked or its tail acknowledgement lost, the supervisor delivers
the one posted write and completes the disk and shared interrupt work.
The controller cannot resume. In separate VMs the retired requester
faults on DMA and on remappable MSI targeting either surviving entry.

**Source validation limit.** Removing IRTE 2 raised fault 0x22 with
source 0xffff. Remote IRR was set although the guest received no
vector 145. With the entry present the guest received 145 with either
0xff00 or 0xabcd in the source field. QEMU 10.2.1's
[I/O APIC](https://github.com/qemu/qemu/blob/v10.2.1/hw/intc/ioapic.c#L127-L131)
sends a memory write. The [remapper](https://github.com/qemu/qemu/blob/v10.2.1/hw/i386/intel_iommu.c#L4063-L4078)
uses the invalid source sentinel for unspecified attributes and
[skips that source comparison](https://github.com/qemu/qemu/blob/v10.2.1/hw/i386/intel_iommu.c#L3882).
The successful deliveries cannot establish the Mac's source checks.
They also cannot identify which device asserted a shared wire.

#### Simultaneous SATA and USB takeover in Q35

The [SATA fixture](../../tools/test_pro112_sata_q35.py) adds an
emulated AHCI controller at 04:00.0 behind 00:1c.4. Its private
four-level domain 3 uses the same low I/O addresses as domains 1
and 2. Compare all 19 remapper pages through retirement. Check the
controller's PCI state, command list, received FIS, sector buffers,
command tables and unused bytes separately. The AHCI disk is a
temporary qcow2 image. The USB disk is a read-only temporary image.

1. Keep the USB READ(10) outstanding after the command transfer. Issue
   SATA READ DMA EXT for LBA 1. Wait for the backend to stop at
   [the qcow2 read](https://github.com/qemu/qemu/blob/v10.2.1/block/qcow2.c#L2268).
   Check that slot 0 remains issued, its byte count is zero and the
   destination is untouched through page publication and all four
   queue polls. USB vector 113 is pending behind vector 145.
2. After hardware queue progress, complete the USB transfers and drop
   both EDU sources. Resume the SATA read with the second shared
   handler still active. Require the full 512 bytes, the expected
   D2H FIS, command completion and a third delivery of 145 from SATA
   alone. Acknowledge port and host status before the final EOI.
   Only then may the USB handler run.
3. Park another SATA command in slot 1 across the second USB read.
   Verify the second sectors, independent destinations, both USB
   interrupts, twelve events and the fourth level delivery. The
   surviving EDU alone causes delivery five with 0200 masked.
   Both disks remain configured until the VM exits.

A one-shot error rule initially returned good data. The final
[block error rule](https://github.com/qemu/qemu/blob/v10.2.1/block/blkdebug.c#L202-L226)
stays active. Require a reported SATA read error from QMP, the AHCI
task file error interrupt, status 0x441 and the exact failed FIS.
After interrupt acknowledgement the slot remains issued with zero
bytes transferred and the destination unchanged. USB completes. The
handoff fails with no retry or reuse of the outstanding slot.

Wrong sectors on either disk, a short SATA byte count, a stale USB
status tag, late SATA completion and a persistent interrupt each
prevent acceptance. In the persistent case an extra EOI causes a
fourth level entry while USB is still waiting. The supervisor can
clear the cause and let USB run. In the late case USB can complete
before SATA. Neither recovery reopens the rejected handoff. After a
lost acknowledgement or blocked owner the supervisor delivers the
one outstanding queue notification and verifies both reads on each
disk. Separate VMs challenge the retired requester with DMA and
both live interrupt entries. Retain every page and vector.

This establishes overlapping commands in a supervised model. The
new AHCI source shares Q35 input 16 with the two EDUs. The Mac's
AHCI IRQ 16 and Wi-Fi/SMBus GSI 18 are distinct. The ROM and the
block breakpoint cannot establish firmware release, native cache
visibility, a physical bus drain or recovery from a stalled CPU.

#### SATA writes and cache flushes during takeover

The [write tests](../../tools/test_pro112_flush_q35.py) at `a134baba9`
add nine cases to `make test-pro112-isolation-q35`. Only the temporary
qcow2 disk receives writes. The supervisor parks either WRITE DMA EXT
or FLUSH CACHE EXT across selective retirement using QEMU's
[write](https://github.com/qemu/qemu/blob/v10.2.1/block/qcow2.c#L2522)
and [flush](https://github.com/qemu/qemu/blob/v10.2.1/block/io.c#L2862)
events. The source page is device-readable and the separate readback
page is device-writable. Check command order, DMA counts, received FIS,
interrupt cause, EOI and full sector contents. A successful readback
within the VM cannot establish persistence across power loss.

The two injected backend failures require a matching block error event,
task file error, command still issued and completed USB service. Neither
failure permits another command on that disk. A late completion or stuck
interrupt rejects handoff even when subsequent supervisor readback
succeeds. The remaining cases cover owner loss and retired DMA.

During the first sanitized run, host scheduling allowed the last EDU
transfer to finish before the required initial busy observation.
`4e1047918` stops virtual time immediately before that submission,
requires busy status, the old buffer and the pending control interrupt,
then allows time to advance. This artificial barrier is confined to
the initial observation. The guest runs through completion, interrupt
service and retirement. The 13 SATA read and nine write cases passed
in both regular and sanitized runs after that change.

#### Kernel DMA and queue retirement in Q35

`make test-vtd-legacy test-vtd-legacy-q35` uses the kernel's PCI claims,
pinned pages, DMA domains and four-level tables. The kernel code runs
on the host. The supervisor moves the images to Q35 and configures its
devices. Both EDUs transfer distinct markers. The old interrupt must
be serviced before selective removal. The other device continues DMA
and MSI, including in the case with equal I/O addresses.

At `13bd81615` the kernel controls one queue notification and checks
the source guard, stable registers, progress, table image and fresh
completion twice before release. The eight guest cases passed with
and without sanitizers. Delayed notification and visibility can complete.
A hidden clear, lost acknowledgement, wrong token or late change keeps
all four DMA pages pinned. The host suite checks 231 guard positions,
116 callback failures and 108 register changes. The poll cap limits
returning callbacks only. The platform still owes exclusive ownership
and an independent exit from any stalled access.

#### Translated storage in the guest

`make test-vtd-kernel-q35` boots the separate
[SrvrOS test kernel](../../kernel/diagnostics/vtd_q35.c) in 41 single-CPU cases,
including [exclusive handoff](#exclusive-handoff-and-external-recovery-in-q35--24-december-2026),
a [lost completion](#kernel-dma-request-ownership), two
[independent stops](#independent-dma-containment) and three
[chipset watchdog cases](#chipset-recovery-without-cpu0). Eight cases use
a separate [SMC timer model](#smc-timer-model-in-q35).
The [runner](../../tools/test_vtd_kernel_q35.py)
creates new images for each boot. The two storage controllers and
two EDUs have four distinct domains. A controller address can have a
different physical backing in every domain. The opt-in driver objects
use the [controller address helpers](../../kernel/src/drivers/controller_dma.h).
The ordinary drivers keep their previous allocation path.

The AHCI controller must have exactly one usable disk on port zero.
Check for other links and outstanding work before changing engines,
then confirm the unused ports are stopped before enabling bus mastering.
The extra-disk case must report port one, keep both storage masters
off and preserve every byte of both SATA images. For xHCI, first
confirm reset, halt, masked interrupts and a translated pool. Enable
bus mastering before publishing ERSTBA. In the first VM attempt the
NOOP timed out with no remapper fault. [QEMU 10.2.1 reads the event
segment table during register programming](https://github.com/qemu/qemu/blob/v10.2.1/hw/usb/hcd-xhci.c#L2928).

The [guest](../../kernel/diagnostics/vtd_q35_storage.inc) checks both
disk sizes and sector markers before any test write. It writes, flushes
and reads back a unique SATA sector and reads an independent USB sector
at each of three points. The middle operation runs after the nine
retiring entries clear and before the invalidation tail write. The
second EDU must still be transferring on both sides of this operation.
Storage I/O is polled in sequence. The earlier simultaneous-request
tests cover the two storage engines with commands outstanding together.
The host verifies all three SATA sectors after exit. The lost-ack case
keeps the retired device's claim and pages. Neither storage pool is
recycled. There is no physical controller drain or recovery claim.

Two further cases start with a cold VM and simulate a predecessor
after initial inspection. The predecessor completes a real wait,
disables queued invalidation and resets the tail. QEMU [latches the
queue base on enable](https://github.com/qemu/qemu/blob/v10.2.1/hw/i386/intel_iommu.c#L2429-L2461)
and [returns the latched base on read](https://github.com/qemu/qemu/blob/v10.2.1/hw/i386/intel_iommu.c#L3396-L3409).
Simply programming IQA first produced a zero readback. The incoming
kernel refuses both the nonzero IQA with zero GSTS and the additional
loaded root and interrupt table with GSTS 0x41000000. Every master
stays off and the old pages stay pinned. The Mac has different
capabilities, firmware ownership and cache behavior.

#### Read-only inherited register inventory

The separate `pro112-vtdstate` kernel uses the identity, topology,
cache and alias guards for the Pro include-all remapper. After the
usual twelve reads agree with the saved status, version, capabilities
and root constraints, each pass reads FSTS, then high/low/high DWORDs
for IQH, IQT, IQA and IRTA, and repeats FSTS and GSTS. The offsets and
aligned access widths follow [Intel VT-d revision 1.3, sections 10.2
and 10.4](https://kib.kiev.ua/x86docs/Intel/VT-d/D51397-005.pdf#page=95).
No pointer is followed. The probe issues no PCI Command, WLAN BAR or
remapper write. The ordinary USB logger runs after successful retirement.

Both 27-load passes require 28 cache admissions each. The extra 15
firmware rechecks bring the count to 6,936 bytes per pass. At most
2,625 extra RAM word loads cover unaligned firmware and both CPU paths.
The original 100 ms per-window limit still applies. Older profiles retain
their budgets and reject the R4 receipt. Incomplete loads or inconsistent
brackets can halt the probe. A deadline cannot interrupt a stuck load.
Keep a supervisor available for manual recovery.

Run `make test-pro112-vtdstate test-pro112-peer test-pro112-sample`.
The host checks every interrupted load and changed second-pass word,
including no retry after failure. After a supervised warm return use
`python3 -B tools/pro112_vtd_state.py --payloads ARCHIVE RUN` on the
private run. Require both release manifests, the four matching logs,
the matching Ubuntu service result and unchanged PCI binding.
An observed pointer, equal queue positions or zero fault status cannot
establish exclusive ownership, prior retirement or continuous isolation.
Independent recovery remains required before exposing an active device.

#### Returned register inventory and released-table rehearsal · 24 December

The two windows on release `9e9ae17431a9d80d` completed all 54 loads,
retired their claims and agreed. GSTS was `0x41000000` with translation,
interrupt remapping and queued invalidation disabled. IQA, IQH, IQT and
FSTS were zero. The root at `0x7af7b000` and IRTA `0x7af7a007` describe
distinct adjacent pages in reserved memory. The low size bits encode
256 entries of 16 bytes each with extended interrupt mode clear
([Intel VT-d 1.3 §10.4.29](https://kib.kiev.ua/x86docs/Intel/VT-d/D51397-005.pdf#page=147)).
The verifier checks unambiguous reserved coverage of both full extents
without reading table memory. Register values do not prove what was
loaded, whether firmware is finished or whether earlier writes drained.

Four Q35 guests reproduce that layout and empty queue. Refuse takeover
without explicit release or if the table size changes. Quarantine the
four claims and pin both generations on loss of ownership after the root
changes. Only the cooperative fixture with all masters initially stopped
and no prior translation activity proceeds through DMA and MSI, SATA
write, flush and readback with USB reads across selective retirement.
Both predecessor pages remain intact. This simulated release is absent
on the Mac. On return Ubuntu retained all 432 prior workspace files and
the PCI binding. Two hub children still failed native enumeration.
The management engine's Linux interrupt number moved from 60 to 62.

#### Private PCI census around the register sample

Build with `make pro112-census`. Use only the dedicated Retina qualification
with `SRVROS_PRO112_CENSUS=1`. The profile requires the existing Pro sample
gates and all 23 cached PCI identities in order. It skips the separate
graphics unit. It reads conventional configuration on the adopted segment
zero ECAM mapping. There is no fallback to the port-based interface.
Each phase samples the other 22 functions in forward and reverse order
within 100 ms. An incomplete observation closes the sequence to retry.

The first pair precedes the alias check, the second follows both VT-d
mapping retirements and the last follows USB startup and the boot
snapshot. Compare command bits, interrupt pin and line, type 1 bus
ranges, MSI and MSI-X enable bits and both PCIe Transactions Pending
samples. A zero in the last three capability fields means absent, one
means present and clear, two means present and set. The conventional
capability list begins at the recorded anchor. Each aligned header in
0x40–0xfc is visited at most once. The only extra capability read is
PCIe Device Control/Status. See the [PCI register definitions](https://github.com/torvalds/linux/blob/v7.0/include/uapi/linux/pci_regs.h).
No message target, MSI-X table, WLAN BAR or linked remapping page is
read by the census. The normal USB driver still runs. An elapsed-time
check cannot recover a stalled configuration access.

Run `make test-pro112-census` and use
`python3 -B tools/pro112_census.py --payloads ARCHIVE RUN` after collection.
Require the matching release pair, unchanged workspace files, matching
Ubuntu service and binding, four log digests and identical early records
in both snapshots. Inspect every change between phases. A line byte does
not identify an interrupt route. Clear pending samples cannot establish
drain, and either enabled or disabled masters still require a real
ownership transfer and independent recovery before takeover.

#### Native peer observations and the command hold · 24 December

Release `963854d190ffb5e2` from `e4c1a160f` returned all three PCI
pairs. The captures lasted 471, 519 and 522 µs. Both passes in each
pair and all three phases agreed. All 54 VT-d register reads completed
and both mappings retired. The same two programmed pages, clear queue,
zero fault status and disabled translation and interrupt remapping were
observed. No WLAN or RP03 error boundary changed.

* Sixteen of 22 functions had bus mastering enabled. Wi-Fi, SATA and
  xHCI each had Command `0x0006`. No function had MSI or MSI-X enabled.
* Of the 17 functions exposing PCIe Transactions Pending, none reported
  it set. The host bridge, xHCI, management engine, LPC and SMBus functions
  supplied no such field. These observations cannot establish a drain.
* Ubuntu returned with 21 bus masters enabled. All headers and storage
  paths matched. The management engine and two audio devices changed
  Linux IRQ numbers while retaining remapped source identities. All
  436 existing workspace files survived. Two USB hub children again
  failed native enumeration.

Three new cases in `make test-vtd-kernel-q35` change one bit on the
second idle test device after release, separately exercising bus
mastering, INTx and MSI. The check consumes the release on an observed
change. Even after the simulated predecessor restores that word, the
consumer refuses the root switch. No storage operation is submitted.
The guest checks the old pages and the runner compares the entire
disposable SATA image. This does not detect a change between checks.

Build `make pro112-peerhold` and qualify only with
`SRVROS_PRO112_PEERHOLD=1` for the dedicated Retina recipe. This uses
the original two 12-load translation samples and the one-shot command
fence. The 27-load inventory remains read-only and separate. The
[private guard](../../kernel/diagnostics/pro112_peer_hold.inc)
uses the existing PCI claim registry for the Wi-Fi pair and the other
20 functions in groups of eight, eight and four. It retains all
acquired keys on partial failure. Before the first observation it
holds the 23 masked I/O APIC inputs and the existing serial route
on GSI 4, vector 36. GSI 18 also retains its own fence guard. The
serial delivery bit may vary while the live route remains unchanged.

Require the returned PCI profile on forward and reverse passes at
four boundaries. Check before the alias census, after both mapping
retirements, after the delayed fence check and after the final fence
check following USB startup. Only Wi-Fi Command may change, once from
`0x0006` to `0x0402`, leaving 15 masters enabled. The USB driver
requests its existing Command value once. Verify the original device
pointer, live identity, value and phase, then skip that redundant
store. Unexpected writes through the guarded APIs or lost holds
invalidate the receipt. The probe programs no remapping tables,
acknowledges no PCI error and accesses no WLAN BAR.

Run `make test-pro112-peerhold test-pro112-isolation test-pro112-census`.
After a supervised return verify the four saved files, unmodified
workspace, release pair and Ubuntu binding with
`python3 -B tools/pro112_peer_hold.py --payloads ARCHIVE RUN`.
A physical pass would show exclusion through these software interfaces.
It cannot exclude firmware, other hardware paths, earlier transactions
or a stall that prevents a later check. The [recovery requirements](#recovery-during-a-stalled-mmio-access)
and the prohibition on native takeover and STA attachment still apply.

#### Refused exit and graphics policy · 24 December

**The first peer hold failed.** Release `15cf8bed06a98fb6` from
`f222a6bfc` returned all four logs. Even a complete set of marker
prefixes was insufficient. The final fence reported `held=0` and the
last PCI census was refused. Keep that run failed.

| Native observation | Boot time (µs) | Evidence |
| --- | ---: | --- |
| Before the alias census | 113597–114062 | 16 masters, 24 input holds |
| After two mapping retirements | 305699–306214 | No PCI changes |
| Before and after the single Command write | 306638, 307088 | Wi-Fi 0x0006 to 0x0402 |
| Delayed check | 327291 | One pending poll and 20203 µs hold |
| Before USB | 327294–327758 | 15 masters, only Wi-Fi changed |
| After USB | through the saved boot snapshot | Legacy graphics client claimed, no valid final hold |

The Intel graphics initializer ran after USB startup. It requests a
Command write to the separate graphics device before mapping its BAR,
even if the bits already match. The all-peer trial rejects that
request and quarantines the claims. The old log did not identify the
first rejection. The [host test](../../tools/test_pro112_peer_hold.c)
now runs the real initializer and reproduces the rejection including
the subsequent refused exit. There is no evidence of a successful
GPU Command write or of a hardware change to the Wi-Fi fence at exit.

Only the native RAM peer-hold recipe selects the blocked Intel client
policy for this check. It keeps the boot framebuffer. Require the
post-xHCI guard check, the blocked policy with zero clients, no legacy
initializer and the fourth route and census confirmations. A failed
guard retains the first available reason and source for the refusal
log. Never permit a second store or retry. The normal graphics driver,
other trials and the PCI write rejection rules are unchanged.

Ubuntu returned with matching headers, routes, driver, both storage
paths, recovery release and 440 unchanged prior files. Two hub children
still failed to enumerate. A corrected physical pass is pending.

#### Corrected hold and USB logging path · 24 December

Release `aa1eaa8e42018e81` from `60a60bac0` passed the corrected peer
hold. The blocked policy reported zero clients. xHCI skipped the
redundant Command write and the guard survived USB startup and exit.
All four paired observations covered 22 claims and 24 I/O APIC inputs.
Only the serial input was unmasked. GSI 18 stayed masked at the four
checks and neither port nor card had MSI enabled at those checks.

| Paired PCI sample (µs) | Masters | Position |
| --- | ---: | --- |
| 113197–113669 | 16 | Before temporary mappings |
| 305690–306207 | 16 | After both 12-read windows retired |
| 327294–327761 | 15 | After the delayed fence check |
| 3120978–3121494 | 15 | After writing the USB snapshots |

Only the card changed, with one Command write from 0x0006 to 0x0402.
The check at 327291 µs followed one pending poll and 20202 µs of delay.
The last check at 3120965 µs still reported a held fence. All four
logs, both release archives, 444 existing files, Ubuntu binding, boot
selection and storage paths verified. Two hub children still failed
enumeration. The logger and keyboard worked.

**The remaining 15 enabled masters still need an ownership decision.**
There was no enabled message interrupt or observed pending transaction
in the pairs. Five functions including xHCI lack the sampled pending
field. Both remapper samples precede the fence. They showed translation
and interrupt remapping disabled. This establishes neither continuous
isolation nor a drain. Firmware release, whole-module reset and an
independent escape from a stalled transaction remain open.

The private `pro112-usbplan` build retains this fence and checks the
active log controller before any proposal to change translation.
After the third PCI pair it reserves 128 pinned frames below 4 GiB.
Only xHCI uses that pool. Every issued page must occur exactly once
in the retained controller and device fields, including scratchpads,
retired rings and storage buffers. Require the identified logger,
the same visit order and unchanged tags after the boot log is saved.
A drop, unsupported allocation, late allocation or failed walk refuses
the result. No pinned pages are recycled. An unavailable pool leaves
ordinary logging available with no valid plan.

The [private check](../../kernel/diagnostics/pro112_usb_plan.c)
builds one unpublished four-level image using synthetic table links.
An independent walk compares every word twice. Only the issued pages
for 00:14.0 are represented, at identity addresses. All other contexts,
interrupt entries and spare leaves must be absent. This checks the
software allocation set only. It cannot establish the controller's
actual fetches, outstanding work or safe publication. No additional
register access, table publication, DMA grant or WLAN attachment.

Run `make test-pro112-usbplan test-vtd-legacy` and verify the private
return with [the USB plan auditor](../../tools/pro112_usb_plan.py)
using `--payloads ARCHIVE RUN`. Require both receipts in order around
durable logging and all earlier guard and recovery evidence. Physical
USB plan verification is pending.

#### Returned USB plan and submission checks · 24 December

Release `6b590625615b2584` from `11e35ba56` passed. At both checkpoints
all 63 allocated pages from the pinned 128-page pool were retained.
The four-level image used nine pages, with no interrupt entries and
no publication. The remaining 65 pages were absent. The boot snapshot
was taken at 2865711 µs. The final fence still held at 3219668 µs,
2892285 µs after the delayed check. The earlier two 12-read VT-d
windows retired. All four PCI pairs held the same 22 claims and 24
inputs with 16, 16, 15 and 15 masters. The only change was the single
Wi-Fi Command fence. Four logs, 448 prior files, both release archives,
the Ubuntu binding and one-shot cleanup verified. Two hub children
still failed to enumerate.

Run the [peer comparison](../../tools/pro112_peer_release.py) with
`--payloads ARCHIVE RUN` on a complete USB plan or submission return.
It replays the native receipt and both Ubuntu inventories, matching
remapped interrupts by source, hardware index, mode and handler.
Numeric IRQs moved and the HDA functions exchanged ALSA card numbers.
Require the same two PCI functions and drivers and each label exactly
once. These Linux allocations cannot describe native engine state.

* Fourteen of the remaining 15 enabled functions have no modeled DMA
  pages. The host bridge and camera had no bound Ubuntu PCI driver.
  Four enabled functions lack the pending field, including xHCI.
* The 37 Linux message allocations and the shared GSI 18 remain
  accounted for separately. No requester has a release receipt.
  The SATA recovery path and USB evidence path still share the unit.
* The recorded scratchpad array was in the first 16 MiB. Linux lists
  a direct-relaxable reservation there for the LPC and SMBus group.
  The overlap is numerical. Neither an active mapping nor cross-device
  access was observed.

**USB submission check.** Do the CPU's outgoing xHCI commands and
transfers stay within those same 63 pages through saving the logs?
The separate `pro112-usbspan` build moves the entire pool above the
low reservation and below the previously observed table extents.
The [observer](../../kernel/diagnostics/pro112_usb_span.inc) checks
the initial controller pages, slot and endpoint context addresses,
ring links and outgoing transfer addresses and lengths. Each page
has one role, with the two bulk directions on a device sharing its
own buffer. A fault invalidates the check and leaves logging available.
The observer reads no transfer payload and follows no device-provided
address. There is no new MMIO operation, live remapper change, WLAN
BAR access, device reset or DMA grant.

Run `make test-pro112-usbspan` and qualify only the dedicated Retina
recipe with `SRVROS_PRO112_USBSPAN=1`. Require eight slots and fourteen
transfer rings, traffic in both directions on the log device after
the first checkpoint, ring wrap, unchanged command count and the
original peer, plan and recovery checks. Verify the [submission
return](../../tools/pro112_usb_span.py) with `--payloads ARCHIVE RUN`.
The last checkpoint precedes writing the exit snapshot itself.
The observations cover software submission, leaving actual controller
fetches, earlier DMA, firmware exclusion, isolation through reset and
independent recovery open.

#### Native USB submission return and interrupt checks · 24 December 2026

Release `9ff7f6d117529b49` from `185ca09d6` passed the submission
check. The 128-page pool began at 16 MiB. The scratchpad array was at
`0x1001000`. Both checks covered all 63 assigned pages with nine
unpublished translation pages, eight slots and 14 rings. The driver
issued 23 commands before the first observation and none between
checks. Transfer entries advanced from 2621 to 9757, including 5434
more logger IN and 1496 more logger OUT entries. Wraps went from
39 to 152. Two hub children still failed enumeration.

Both 12-read remapper windows retired before the fence. Translation
and interrupt remapping were disabled at the samples. Four pairs of
PCI observations held 22 claims and 24 interrupt inputs. Enabled
masters went from 16 to 15 with only the card Command changing from
`0x0006` to `0x0402`. Four route checks found GSI 18 masked and MSI
off on both the port and the card. The delayed check followed one
poll and 20202 µs of delay. The boot snapshot at 2830936 µs preceded
the last fence check at 3209395 µs, 2882054 µs after the delayed
check. Four logs, 452 prior files, the two installed releases, Ubuntu
binding and one-shot cleanup verified. The two HDA IRQ numbers moved.
Fourteen enabled functions still have no DMA model.

**Next private question.** Can we keep all I/O APIC inputs masked and
account for CPU0 dispatch while the USB logger runs? Use
`make test-pro112-irqquiet` and the private Retina RAM qualification
with `SRVROS_PRO112_IRQQUIET=1`. The board gate omits the normal COM1
receive route and enable. The [observer](../../kernel/diagnostics/pro112_irq_quiet.c)
forwards both assembly dispatch paths. It latches an unexpected
vector even if it clears before the next sample. Counters for vector
32 and vector 128 cannot identify a source. A direct legacy timer
entry would advance the clock without a matching vector 32 entry.

Require five checks, after each of the first three PCI pairs, before
logging and after the final pair. With maskable interrupts paused,
check the PIC masks, local APIC task priority and LINT configuration.
Read the seven xAPIC banks for vectors 32 through 255 in both orders.
Reject any in-service bit, pending bit other than 32, level-triggered
32 or change in trigger state. Record existing trigger bits separately
from activity. Require matching tick deltas, a running calibrated
periodic timer and progress across the last two intervals. Keep the
same single Command change, USB coverage and return checks. Replay
the [interrupt return](../../tools/pro112_irq_quiet.py) with
`--payloads ARCHIVE RUN` and the peer comparison above.

Coverage ends at the final
check before writing the exit log. A dispatch count can miss an
undelivered, coalesced or misdirected message. No check establishes
firmware release, prior work retirement, continuous interrupt or DMA
isolation, escape from a stalled access or full module reset. The
diagnostic grants no authority to publish tables, write the remapper,
access the WLAN BAR or attach a driver.

#### CPU0 interrupt return and outstanding USB work · 24 December 2026

Release `6f1925b6f3e5cce8` from `b499e29da` passed all five interrupt
checks. All 24 I/O APIC inputs were held masked, with no serial route.
Each pass found a masked PIC, zero task priority, LINT configuration
`0x10700` and `0x10400`, zero trigger words and no in-service bits.
Only vector 32 was pending in both passes at the first three checks.
Neither of the final two checks saw a pending vector.

| CPU0 checkpoint | Vector 32 | Vector 128 | Other dispatch |
| --- | ---: | ---: | ---: |
| First three PCI pairs, before enabling interrupts | 0 | 0 | 0 |
| Before the boot log | 65 | 304 | 0 |
| After the last PCI pair | 122 | 307 | 0 |

The only Command change was the card fence. The delayed check at
329177 µs followed one pending poll. The last check at 3228162 µs
was 2898985 µs later. During logging the driver submitted 7182 more
transfer entries including 5475 logger IN and 1504 logger OUT entries.
All 63 pages and 14 rings still matched. Both remapper observations
preceded the fence. Four logs, 456 prior files, both archived releases,
Ubuntu binding and boot selection verified. Hub slot 3 ports 1 and 2
again failed child enumeration. There is no proof that an undelivered
message cannot arrive later.

**Next private question.** Which requests remain outstanding on the
USB evidence path? Use `make test-pro112-usbevents` and qualify the
dedicated Retina RAM build with `SRVROS_PRO112_USBEVENTS=1`. The
[observer](../../kernel/diagnostics/pro112_usb_events.inc) sees only
outgoing metadata and the driver's existing copy of each consumed
event. It never follows device pointers or reads transfer payloads.
Keep the same pool, PCI holds, interrupt checks and Ubuntu return.
No new register access, controller action or memory release.

* Require ordered command completions, matching slot, endpoint and
  live ring address, correct event cursor and cycle across wraps,
  and one outstanding user at most per shared bulk buffer. Count
  port events separately. A short EP0 data event leaves the request
  pending until the status event, even on a failed descriptor read.
* At each USB checkpoint require every logger submission to have a
  matching successful completion. Count outstanding hub, keyboard
  and trackpad requests only with matching driver state. Reconcile
  the submitted entries against completed control stages, normal
  transfers and still-live requests. Keep all pages pinned on failure.
* Replay the [event check](../../tools/pro112_usb_events.py) with
  `--payloads ARCHIVE RUN` and the peer comparison. The last checkpoint precedes exit log
  writes. Matching events cannot distinguish an old reply reusing
  an identical ring address, prove actual fetch bounds, retire
  earlier firmware work or establish controller halt. Hardware
  containment, independent escape and full reset remain open.

#### USB event return and idle interval · 24 December 2026

Release `4a2f026ff4f609e9` from `450550f11` matched the driver's
consumed events and its outstanding request state at both checks.

| Observation | Before logging | After window log |
| --- | ---: | ---: |
| Events consumed | 1003 | 8096 |
| Command completions | 23 | 23 |
| Port events | 9 | 9 |
| Completed control requests | 851 | 916 |
| Control requests with data | 834 | 899 |
| Additional short data events | 2 | 2 |
| Completed bulk transfers | 118 | 7146 |
| Logger IN / OUT completions | 73 / 37 | 5589 / 1549 |
| Outstanding keyboard / trackpad | 0 / 0 | 1 / 1 |

The 7225 additional transfer entries reconcile to 7028 logger
transfers, 65 three-stage control requests and two input requests
with no matching reply yet. Neither snapshot had a pending command,
hub request or bulk transfer. Slot 3 ports 1 and 2 still failed child
enumeration. These aggregate counts do not assign a short transfer
to a particular child.

The single Wi-Fi Command change held through 3261087 µs. The five
CPU0 checks found no other dispatch through 124 timer and 306 vector
128 entries. Both remapper windows retired before the fence. The
63 pages, 14 rings, 22 claims and 24 masked inputs matched. Four
logs, 460 previous files, the installed releases, Ubuntu binding
and one-shot cleanup verified.

**Next private question.** Can this unattended RAM path pause its USB
work without losing the return log? Run `make test-pro112-usbidle`
and qualify the dedicated build with `SRVROS_PRO112_USBIDLE=1`. Keep
enumeration intact. With a matching pool and slot 2 logger, omit the
background input and hub worker. The [private gate](../../kernel/diagnostics/pro112_usb_idle.inc)
checks the software owner, ring, index, length and buffer before a
logger doorbell. Reject other doorbells after enumeration. Input
polling remains off for this diagnostic only. No manual interaction
is required in the guest.

After the window log, close logger admission for five bounded 10 ms
delays. Check six times for no owners, no tracked requests and no
unread event at the current ring head. Require an unchanged event
count, timer progress and a total interval between 50 and 150 ms.
Exercise a separate, unpublished revoked image. Verify the empty bus
context page, absent leaves, no interrupts and every unused word.
Recheck the original model and retain all pinned frames. Reopen only
the logger path to save the exit record and unmount. A mismatch
refuses the result. Never reclaim or publish either image.

Replay the [idle verifier](../../tools/pro112_usb_idle.py) with
`--payloads ARCHIVE RUN` and the peer comparison. The observations cover the software path through the
pause. They cannot establish a halted controller, drained hardware
writes, firmware exclusion, isolation through reset or an independent
exit. The existing one-write fence remains the only PCI change.

#### Refused idle window and hotplug startup · 24 December 2026

Release `7405aeb111b916d6` from `41f03b429` **failed**. The first
checkpoint found no worker or pending requests. After the workspace
mounted, `usb-hotplug: enabled=1` appeared before logging. Startup
had a second path to create the input worker. Withholding the worker
during enumeration alone left that path open.

The doorbell guard latched fault 2. The second check reported 7076
logger doorbells and zero idle samples. Transfer entries advanced
by 7081 and consumed events by 7076. The five extra entries are
consistent with two input polls and a three-stage hub status request.
The exit snapshot showed both keyboard and trackpad pending. The
failure record cannot identify the first refused endpoint. Neither
the idle interval nor the revoked model was verified.

The single card Command change held through 3281595 µs. Five CPU0
checks recorded no unexpected dispatch through 126 timer and 306
vector 128 entries. Both remapper windows retired before the fence.
Four logs, 464 prior files, both releases, the PCI binding and Ubuntu
boot selection verified independently. The original failed receipt
remains a refusal. Two hub children again failed enumeration.

**Correction awaiting native verification.** A host case calls the
real [hotplug startup](../../kernel/src/drivers/xhci_hotplug.inc)
after the first USB checkpoint and counts scheduler requests. Before
the correction this requested both the HID and hotplug workers. The
private gate now blocks that call and guards direct input polling
before it can enqueue work. Outside the reservation, ordinary startup
still requests both workers. Require exactly one
`pro112-logger: slot=2 hotplug=0 worker=0` line after workspace readiness
and before the pre-log interrupt check in each saved snapshot. Reject
hotplug startup, a missing or repeated check, any pending request or
a change in the original logger, timing and recovery requirements.
Use the same private target and idle verifier. This introduces no
additional controller operation or change in release authority.

#### Logger-only idle return and controller readback · 24 December 2026

Release `94f71f45d27a72dd` from `9e5af2811` passed the corrected
reservation. Hotplug stayed off. The initial and final counts matched
all 8107 events with no pending requests. Between checks the logger
completed 5596 IN and 1528 OUT requests with 112 additional ring
wraps. The command count stayed at 23. Six empty samples spanned
3298489–3364756 µs and six ticks. The separate four-level revoked
image omitted the USB context. Neither image was published. All 63
issued pages remained in the pinned 128-page pool.

The BCM4360 Command fence held at 3364978 µs. Five CPU0 checkpoints
covered 134 timer entries, 320 vector 128 entries and zero other
dispatches. All 24 inputs were held masked. Both 12-read remapper
samples preceded the fence. The latest PCI pair still had 15 masters,
including xHCI. No enabled message or set pending bit was seen.
All four log hashes, 468 prior files, release pair, peer bindings and
Ubuntu return verified. The same two hub children failed enumeration.
The experiment checked the driver's work. It established no controller
halt during the pause, posted-write drain or firmware exclusion.

**Next private experiment.** Build `make pro112-usbowner` and run
`make test-pro112-usbowner`. Select only `SRVROS_PRO112_USBOWNER=1`
for the dedicated Retina VM rehearsal. The [observer](../../kernel/diagnostics/pro112_usb_owner.inc)
uses the existing 64 KiB xHCI mapping and the legacy capability found
by normal handoff. It adds no device writes. Require two equal reads
of each selected field at nine ordered checkpoints.

| Stage | Evidence required |
| --- | --- |
| 0 | Halted after ordinary boot halt, before the driver requests reset |
| 1 | Still halted, reset and controller-not-ready clear before DMA allocation |
| 2 | Running at enumeration completion with the primary interrupt disabled |
| 3–8 | Same running profile and expected event dequeue during closed admission |

Each pair checks the legacy OS and BIOS flags, low control enables,
command and status. At live checkpoints verify the primary interrupter,
one segment, DCBAAP at the pool base, ERSTBA at page 20 and ERDP at
page 19 plus 16 times the event count modulo 64. Count page zero as
the first page. Compare both high halves to zero. Never follow a
register address. The two halted pairs leave live fields unsampled.
See the [legacy register definitions](https://github.com/torvalds/linux/blob/master/drivers/usb/host/xhci-ext-caps.h)
and [interrupter layout](https://github.com/torvalds/linux/blob/master/drivers/usb/host/xhci.h).

Stop observation at the first mismatch and preserve logger admission
for recovery. Time limits cannot interrupt a stalled MMIO read. Use
the [return verifier](../../tools/pro112_usb_owner.py) with
`--payloads ARCHIVE RUN` and recheck the peer obligations. A missing,
refused or mixed profile fails. These samples cannot attest command
ring fetches, exclude other firmware activity or retire every peer.
The original fence and recovery limits remain in effect. No new WLAN
access, DMA grant or live remapper change.

#### Controller readback return · 24 December 2026

Release `0bf976fdba94fdfb` from `e7c4411ae` passed the nine paired
observations. The OS flag was set and the BIOS flag clear in every
pair. The controller reported halt at 329500 µs before boot reset and
was ready and halted at 329512 µs after reset. The observer made
no stores. The driver performed its ordinary initialization.

| Live check | Events consumed | Ring index | ERDP |
| --- | ---: | ---: | --- |
| Enumeration | 981 | 21 | `0x1013150` |
| All six idle samples | 8153 | 25 | `0x1013190` |

DCBAAP remained at `0x1000000` and ERSTBA at `0x1014000` with one
segment. The additional 5636 IN and 1536 OUT requests all completed.
The closed interval lasted 64756 µs with six ticks. The largest gap
between readings was 24633 µs. No sampled empty ring proves a drain
between observations.

All seven running pairs showed USBCMD 1, USBSTS 0x18 and IMAN 1.
The [primary interrupt pending bit](https://github.com/torvalds/linux/blob/master/drivers/usb/host/xhci.h#L227-L230)
was set with delivery disabled. The event status bit was also set.
No acknowledgement was attempted by the observer. The five CPU0
checkpoints recorded 137 timer and 309 vector 128 entries and no
other dispatch. The PCI fence held at 3385750 µs. The last remapper
read ended 3085561 µs earlier, before the fence. Translation was
disabled at the samples. The four-level images remained unpublished.

The four saved logs matched live and replay digests. All 472 prior
files, both releases, Ubuntu binding, peer routes, clean exFAT and
one-shot cleanup verified. Hub slot 3 ports 1 and 2 again failed
enumeration. The boot reset covered xHCI only. Terminal controller
halt, source retirement and hardware isolation through reset remain
unverified. Preserve an independent record of any future terminal
check since stopping this controller also stops the USB logger.

#### Terminal USB shutdown trial · 24 December 2026

The private `SRVROS_PRO112_USBSTOP=1` Retina image extends the
controller readback trial. The previous readback image and normal
driver do not run the terminal sequence. Require all nine pairs and
the exact running state in the table below. A changed hub topology,
another pending transfer or a changed hold must stop the trial.

Save the plan in the exit snapshot. Finish logging, sync and unmount
the workspace, then check that the same USB disk is parked with writes
revoked. Require one completion per additional logger doorbell, no
outstanding requests and an empty event ring. Check the 22 PCI claims,
24 masked inputs, CPU0 interrupt state and pinned pool. Close admission
permanently before the first store. Keep interrupt delivery disabled.

| Step | Store | USBCMD | USBSTS | Primary IMAN |
| --- | --- | ---: | ---: | ---: |
| Before halt | None | 1 | 0x18 | 1 |
| Halt | USBCMD = 0 | 0 | 0x19 | 1 |
| Clear event status | USBSTS = 8 | 0 | 0x11 | 1 |
| Clear primary pending | IMAN = 1 | 0 | 0x11 | 0 |

Allow 20 ms and at most 100,000 polls for halt. Read back each step
twice and preserve the port change flag. See the Linux xHCI definitions
for [event status](https://github.com/torvalds/linux/blob/master/drivers/usb/host/xhci.h#L152-L154)
and [primary pending and enable](https://github.com/torvalds/linux/blob/master/drivers/usb/host/xhci.h#L227-L230).
Require six stable observations over 50 to 150 ms with timer progress,
unchanged ring pointers and no unexpected dispatch. Recheck the PCI
inventory at the end. On a mismatch, stop immediately and retain every
page and claim until reset. No retry, restart, remapper write, further
PCI change or WLAN access is part of shutdown.

The archive ends before shutdown. A verified plan leaves
`terminal_result=unobserved`. Photograph the full USB STOP screen
during its 25-second hold before automatic return. Record refusals as
well as passes. Verify the Ubuntu return and archive, then pass an
exact transcription of the four PASS lines to the verifier. It checks
the session, additional completions, store count, clock and verdict.
A missing, incomplete or mismatched photo leaves shutdown unverified.

```sh
make test-pro112-usbstop test-pro112-isolation-q35
python3 -B tools/pro112_usb_stop.py --payloads "$payloads" "$run"
python3 -B tools/pro112_usb_stop.py --payloads "$payloads" "$run" --screen "$transcript"
```

The 27 host cases cover the successful sequence and refusals before
and after stores. On disposable Q35, consuming the polled event and
halting left IP set. Acknowledging EINT followed by IP cleared both
for six checks. Q35 had no port change flag. Native shutdown still
needs a witnessed run. Even a pass would leave prior DMA, firmware
exclusion, the other 14 bus masters, continuous isolation, independent
stall recovery and whole-module reset unresolved. Keep both translation
images unpublished and all 128 pages reserved.

#### Refusal before the terminal stores · 24 December 2026

Release `8e77f60088063178` from `6a33f065c` returned to Ubuntu. The
screen matched the saved session and showed fault 4, zero shutdown
stores and zero samples. Those zero event and doorbell fields are
unset. The guard had already refused the transition before copying
the totals. The log shows 242 events at enumeration and 7462 at
the idle check, including 5676 further IN and 1544 OUT completions.
All seven live pairs still had USBSTS 0x18 and primary IMAN 1.

The first recorded failure was dispatch vector 14 before the pre-log
interrupt check. Only three of five checkpoints were recorded. The
exit fence reported one write and `held=0`. Phase 3 of the PCI census
refused and the stop plan was zero. The final PCI state is unknown.
The fence verifier rejected the run as intended. Both payloads, four
snapshots, all 23 marker names, peer and PCI recovery, clean exFAT,
Ubuntu default and cleared one-shot entries verified independently.
All 476 prior files were unchanged. Marker presence alone cannot
establish a successful check.

Vector 14 is a synchronous page fault. Commit `879388dd2` introduced
the demand pager now called by the user exception path. The failed
image captured neither the privilege level nor the pager result.
Do not attribute the vector to USB or assume successful resolution.

The next USB stop kernel observes the normal init call only. It pairs
each non-present user data miss (error 4 or 6) with exactly one
`process_page_fault` call for the same address and error, successful
resolution and return through the original frame. Record counts only.
Fail on an unpaired call, nesting, incomplete return, unexpected
dispatch or failed init. Keep the other interrupt checks and the
post-unmount sequence unchanged. Require identical `pro112-usbpf:`
totals in the boot and exit snapshots and a separate screen witness.
This experiment cannot establish hardware isolation or a DMA drain.

#### Witnessed terminal USB shutdown · 24 December 2026

Release `6d090ddce264e2e2` from `104b799f5` passed on the Mac.
Init recorded one user write miss, one successful resolution and
one completed return. No read miss occurred. All five CPU0 checks
passed, with 161 timer and 37 system call entries at the last check.
The 24 I/O APIC inputs remained masked at the checks. The WLAN fence
changed Command once from 0x0006 to 0x0402. It held through the exit
check and the terminal guard. Two hub children still failed descriptor
reads during enumeration.

| Checkpoint | Events | Logger doorbells | Primary interrupt |
| --- | ---: | ---: | --- |
| Enumeration | 242 | 0 | Pending, disabled |
| Idle before exit logging | 7520 | 7278 | Pending, disabled |
| Photographed after unmount | 7843 | 7601 | Clear, disabled |

The idle interval covered 61,847 µs. The archive ends at the plan.
The independent session-matched photograph showed PASS, three stores,
fault zero and six stable samples over 50,973 µs with five ticks.
The 323 additional events match the 323 final requests. The controller
reported halt with event status, primary pending and interrupt enable
all clear. Four snapshots, 24 receipts, 480 unchanged prior files,
both payloads, PCI and peer bindings, clean exFAT, Ubuntu default and
one-shot cleanup verified.

Replay the peer report with the four transcribed result lines. Without
the screen option the report covers only the saved archive and Ubuntu
inventories. Preserve the original photo alongside the transcription.

```sh
python3 -B tools/pro112_peer_release.py --payloads "$payloads" "$run" --screen "$transcript"
```

The report groups all 22 functions by stable Ubuntu group membership.
Twelve of 14 groups contained at least one of the 15 native functions
with bus mastering enabled. The Thunderbolt group retained all eight
members, including four with bus mastering disabled. Keep all 37 Ubuntu
message allocations in scope, including the 21 without handlers. The
WLAN port and endpoint, both sides of shared GSI 18, the SATA recovery
path and the USB logger are identified separately. These groups and
allocations describe the Ubuntu bindings, not live SrvrOS tables.

The last remapper read ended 6470 µs before the first WLAN fence
check and 3,572,431 µs before the logged exit check. Translation was
disabled at both samples. The xHCI PCI bus master bit remained set.
The controller has no pending-transaction field in this census.
All 128 pages stay pinned. Neither translation image was published.
The observed halt and primary interrupt retirement cannot release any
requester. Outstanding DMA, firmware exclusion, continuous interrupt
and DMA isolation, independent stall recovery and module reset remain
open. No Wi-Fi attachment or page reuse is authorized.

#### Fencing the halted USB logger

Build the separate diagnostic with `make pro112-usbdma`. For a Retina
qualification set `SRVROS_PRO112_USBDMA=1`. The ordinary kernel and
the earlier shutdown diagnostic have no new PCI write path.

Require the entire shutdown sequence above, including the parked disk,
halted xHCI, quiet interrupter, matching transfers and retained peer
holds. Copy the 63 issued pages to temporary CPU storage and compare
them before spending a single permit for the original 8086:8c31 at
00:14.0. Recheck identity and Command/Status before a 16-bit ECAM
store of 0x0002 at offset 4. Require exactly 0x0006 before the store,
no pending INTx or PCI errors and an unchanged Status half afterward.
There is no retry or re-enable. Repeat the controller, interrupt, peer,
PCI and byte comparisons six times over 50–150 ms and once at the final
boundary. Wipe the temporary copy. Keep all 128 original pages pinned.

The USB receipt adds only `pro112-usbdma: planned=1 after_halt=1 pages=63 release=0`
immediately after the shutdown plan. Capture the entire 25-second
screen. For a pass, transcribe the six lines from `USB DMA PASS` and
the session ID through `USB Command=2   stable=63   pinned=128   released=0`.
Include both sets of counters and the halted line verbatim. Replay with

```sh
python3 -B tools/pro112_usb_dma.py --payloads "$payloads" "$run" --screen "$transcript"
python3 -B tools/pro112_peer_release.py --payloads "$payloads" "$run" --screen "$transcript"
```

A receipt alone leaves the terminal result unobserved. A refusal retains
the earlier shutdown fault and a separate DMA fault. Zero in the latter
can also mean the shutdown failed before the PCI step. DMA faults 1–6
identify preflight, PCI write or readback, delay, lost holds, changed
memory and final validation respectively. Preserve the refusal and the
Ubuntu recovery evidence. Never infer success from the reboot.

Run `make test-pro112-usbdma` for host fault injection and
`make test-pro112-isolation-q35` for an emulated halt and Command
transition with peer and disk checks. Q35 compares its two test pages.
The physical test covers only the issued pool at its sample boundaries.
Linux also treats [clearing bus mastering](https://github.com/torvalds/linux/blob/master/drivers/pci/pci.c#L4090-L4146)
and [waiting for PCIe pending transactions](https://github.com/torvalds/linux/blob/master/drivers/pci/pci.c#L4286-L4299)
as separate operations. This xHCI has no such pending counter in the
observed inventory. Stable bytes cannot exclude intervening changes,
reads or posted writes still in flight. Leave the other 14 bus masters
in scope even on a witnessed pass. No device, interrupt route or page
is released, and no translation is installed.

For the matching profile the retirement report separates those 14
functions into 11 with clear pending samples and three without the field
(00:00.0, 00:16.0 and 00:1f.0). Keep the eight disabled functions in
the inventory too. Trace both storage controllers and their upstream
paths. Include the WLAN port, BCM4360, SMBus and its active LPC sibling
when accounting for shared GSI 18. The sibling shares a group with
SMBus. This does not imply it drives that interrupt.

#### Witnessed USB DMA check · 24 December 2026

Release `6ce209621f981601` from `e05e006ec` passed on this Mac. The
photograph matches one new session and all four saved logs. The two
hub children at slots 4 and 5 still failed descriptor reads. The
enumeration baseline was 242 events. At the last saved check the
counters were 7,571 events and 7,329 logger requests. The screen
showed 7,894 and 7,652 respectively. All 323 additional requests
during save and unmount had matching completions.

The controller halted in the three-store sequence. EINT, IP and IE
were clear over six checks spanning 50,978 µs. One subsequent PCI
write disabled xHCI bus mastering. Six checks over 56,830 µs found
Command 0x0002, intact PCI and interrupt holds and 63 stable issued
pages. All 128 pages stayed pinned. Ubuntu recovered with the same
PCI bindings, default boot and GRUB configuration. Both payloads,
25 receipts, all 484 prior files and the clean exFAT return verified.

The [paired verifier](../../tools/pro112_dma_retirement.py) replays
the earlier stop and this DMA return independently. Provide both
private archives and their respective screen transcriptions.

```sh
python3 -B tools/pro112_dma_retirement.py "$stop_run" "$dma_run" \
  --payloads "$payloads" --stop-screen "$stop_screen" --dma-screen "$dma_screen"
```

The two runs share the intervening Ubuntu boot and identical peer
evidence at that boundary. Across the four corresponding censuses all
22 device records matched. Only 00:14.0 changed bus-master state
between the terminal results. The other 14 enabled functions include
the SATA recovery controller. Keep the 11 with clear pending samples
and the three without the field in scope.

The include-all remapper advertised both read and write drain support
in CAP [bits 55 and 54](https://github.com/torvalds/linux/blob/v6.12/drivers/iommu/intel/iommu.h#L158-L159).
The last register reads ended 6,470 and 6,498 µs before the respective
first WLAN fence checks. Translation, queued invalidation and interrupt
remapping were disabled at each sample. No drain completion was
observed. A live invalidation would require ownership of the remapper
and preservation of all peer mappings and interrupt routes. The quiet
window gives no authority to reuse pages, reset a peer or attach WLAN.
Independent stall recovery and firmware exclusion remain unresolved.

#### Global read and write drain checks · 24 December 2026

Intel describes [the scope of request draining](https://cdrdv2-public.intel.com/774206/vt-directed-io-spec%20.pdf#page=124)
and [the legacy IOTLB register](https://cdrdv2-public.intel.com/774206/vt-directed-io-spec%20.pdf#page=241).
Global invalidation with DR and DW covers untranslated memory requests
already processed by this remapper. Reads must finish fetching the data
and writes must become visible to the CPU before IVT clears. Account
separately for work still inside the endpoint, translated requests,
peer destinations and interrupt delivery.

**Test controller.** Run `make test-pro112-draincheck` and
`make test-pro112-drain-q35`. The test binary can submit one high DWORD
of 0x90030000 with translation, interrupt remapping and queued
invalidation disabled. Check IVT clear, global actual granularity and
both request bits (0x12030000), then repeat both register observations.
Refuse a stale acknowledgement, an occupied context or invalidation
interface, changed pointers, faults, lost guards and expired deadlines.
Never retry or infer success from a lost reply. The disposable Q35
uses its own capability words and IRO at 0xf0. Allow two seconds for
supervised qtest transport. The Mac inventory limit remains 100 ms.

Q35 acknowledged the request with an endpoint read or write still
busy. Check the busy bit on both sides of acknowledgement, then check
the data independently after device completion. Repeat with the
controller blocked on the write reply. Only the external VM supervisor
can stop that owner and verify the late data, peer DMA and shared INTx.
[QEMU's register handler](https://github.com/qemu/qemu/blob/v10.2.1/hw/i386/intel_iommu.c#L2575-L2593)
models invalidation and acknowledgement. These tests cannot measure
root-complex ordering or establish a physical escape path.

**Mac inventory.** Use `make pro112-draincheck` and
`SRVROS_PRO112_DRAINCHECK=1` for the separate Retina qualification.
Only the read-only register path is linked. After the WLAN fence and
third PCI census, before USB startup, borrow the retired virtual slot
for one supervisor-only UC, NX, read-only mapping of 0xfed91000. Verify
the boot CPU root, original parent entries, cache policy, MCFG and
DMAR bytes, PCI claims, IRQ holds and new table contents. The two
33-load observations require matching version and capabilities,
GSTS 0x41000000, the recorded RTADDR and IRTA, zero fault status and
empty queue registers. Read PMEN, CCMD and IOTLB (IRO 0x100 plus 8)
without following either table pointer. Unlink, invalidate the VA,
verify absence and free only the two temporary CPU table frames.
Halt on uncertain teardown. A stalled load may require manual recovery.

The existing six-line USB DMA photograph still covers only terminal
USB shutdown and its Command change. Verify it and the 26 receipts
against the same archive.

```sh
python3 -B tools/pro112_drain_check.py --payloads "$payloads" "$run" --screen "$transcript"
python3 -B tools/pro112_peer_release.py --payloads "$payloads" "$run" --screen "$transcript"
```

A preexisting global result, a busy command or a profile mismatch
cannot authorize a new command. This observation ends before the
USB logger starts. The 128 pages remain pinned. The next hardware
decision requires exclusive ownership through submission and completion,
preserved SATA and USB recovery, continuous interrupt protection and
independent recovery from a stuck access. No native drain, WLAN access,
peer reset or translation change is authorized by these checks.

#### Fenced register inventory and concurrent DMA · 24 December 2026

Release `5f4d2c76ac245678` from `d7fdf95ea` passed the read-only
inventory on this Mac. Both sets of 33 loads agreed. The CPU mapping
was retired with two invalidations and two temporary frames freed.
There were zero remapper writes.

| Register | Both observations | Interpretation |
| --- | --- | --- |
| CCMD | `0x2800000000000000` | Idle, global request and global result |
| IOTLB | `0x1200000300000000` | Idle, global request and global result, DR and DW clear |
| PMEN | `0x00000000` | Protected memory enable clear |

The [context command fields](https://cdrdv2-public.intel.com/774206/vt-directed-io-spec%20.pdf#page=238)
and [IOTLB fields](https://cdrdv2-public.intel.com/774206/vt-directed-io-spec%20.pdf#page=242)
describe inherited register state. The [domain field](https://cdrdv2-public.intel.com/774206/vt-directed-io-spec%20.pdf#page=243)
contains 3 and is ignored for a global request. The samples cannot
identify the issuer, establish when the result arrived or show either
drain completed.

The original sampler ended 6,450 µs before the first WLAN fence check.
The later inventory began 22,162 µs **after** that check and lasted
28,968 µs. It ended 2,421 µs before the first USB owner observation
and 3,242,801 µs before the logged exit check. With the matching screen,
`pro112_peer_release.py` reports these intervals under `drain_inventory`
and labels the earlier sampler separately. The intervals leave gaps
in both ownership and interrupt evidence.

The photograph matched 7,945 events and 7,703 doorbells, including
323 requests beyond the last saved count. Six halt checks spanned
51,003 µs. Three controller writes left EINT, IP and IE clear. One PCI
write changed xHCI Command from 6 to 2. Six checks over 56,812 µs
found 63 issued pages stable. All 128 remained pinned. The 22 functions,
24 input holds, Ubuntu peer inventory and remapper baseline matched
the previous DMA run. Fourteen other bus masters remained enabled.
Both releases, 26 receipts, four logs, 488 prior files and Ubuntu
recovery verified. Two hub children still failed descriptor reads.

**Host and Q35 replay.** Select the exact inherited pair independently
of the observed input. Test every single-bit deviation in CCMD, IOTLB
and PMEN, a dropped store, stale drain bits, a retained domain field,
guard loss and deadline expiry. A fresh test request must replace the
inherited high word with a global DR+DW request and yield the exact
completion twice with unchanged context. The native object contains
only the read-only inventory.

Q35 creates the inherited pair with its own commands. In the concurrent
cases two independent endpoints kept a read and a write busy across
the same acknowledgement. Verify both payloads separately, the shared
INTx input, PCI Commands, pending interrupts and unchanged table bytes.
Repeat under delayed polling, guard loss, lost acknowledgement and a
blocked controller. The supervisor is external to the VM. There is no
equivalent verified recovery mechanism on this Mac. Before allowing a
physical drain, establish continuous ownership, preserve SATA, USB and
shared GSI 18, and provide independent recovery for a stalled access.
Keep the WLAN fence and page holds in place through any uncertain result.

#### Exclusive handoff and external recovery in Q35 · 24 December 2026

**Scope.** A single SrvrOS CPU, a cooperative predecessor, two EDU
endpoints and disposable SATA and USB disks. No assigned devices.
Run `make test-vtd-kernel-q35` with QEMU 10.2.1, OVMF, Limine and FAT
tools. The additional cases require the QEMU trace events named in
[the trace verifier](../../tools/vtd_q35_trace.py). A missing event or
different output format requires review. To repeat just the new cases
after building the guest, run

```sh
python3 -B tools/test_vtd_kernel_q35.py qemu-system-x86_64 build/vtd-q35/srvros.elf \
    storage-exclusive storage-stale storage-unreleased storage-claim-loss \
    storage-drain-lost storage-tail-lost storage-halt-drain storage-halt-work storage-halt-tail
```

**Ownership.** The [guest](../../kernel/diagnostics/vtd_q35_exclusive.inc)
turns off all nine bus masters. It reserves the four active requesters
separately and quarantines the five others as a group. Duplicate claims
using copies of the PCI descriptors must fail. Attempts to change the
retiring endpoint's Command and MSI via byte, halfword and word writes
must leave the device unchanged. Repeat after retirement. A successful
retirement frees two data pages and keeps the PCI source quarantined
and the vector reserved for the rest of this boot.

The fixture allocates its own adjacent predecessor pages and creates the
observed command pair. Only the fixture can release those pages. Require
a single fresh DR+DW command and two matching completion observations
under the claims before replacing either pointer. The 48-bit guest uses
its own capabilities and allocated addresses. The Pro's read-only
diagnostic and 39-bit qtest retain their separate profiles. Missing
release, lost claim, stale completion and lost store reply all stop
before replacement or storage startup. A lost queue reply later in the
run keeps the requester and both data pages quarantined.

**Outstanding work.** The test enters the DMA broker's drain callback
with the retiring EDU's final write busy. Reject a second drain and
early unmap. Keep the original translation and handler until the device
finishes and vector 97 is pending in the local APIC. Allow service,
verify the EOI, disable the source and compare the whole output page.
Only then clear the nine retiring words. Verify a separate read and
write on the surviving EDU across the queue operation. Its vector 98
and both storage domains stay live.

The host checks QEMU's control writes starting at the nine-device stop
sequence. It compares the order of PCI and VT-d stores, interrupt and
translation enablement, both invalidation batches and their wait tokens.
It checks each traced DMA translation against the guest allocations and
each remapped MSI request and result. Reject extra I/O APIC writes,
faults, resets or unexpected control changes. Eleven changed recordings
exercise temporary enable and restore, late traffic, missing or changed
drains, bad addresses, interrupt changes and truncation. This covers the
selected events in this model. It cannot observe untraced firmware,
cache or physical interconnect activity.

**Loss of guest progress.** The [external supervisor](../../tools/vtd_q35_supervisor.py)
arms a 1.5-second host timer at the last progress report. The guest
disables interrupts and halts without reporting an outcome. The host
reads the unit and guest RAM twice, 250 ms apart. It checks the entire
arena against the appropriate predecessor or four-level layout. It
requires termination by the outside timer in under three seconds.

| Last guest progress | Independent observation | Flushed SATA sectors |
| --- | --- | --- |
| Before the global drain store | Fresh completion, old root and IRTA unchanged, two blank pages | 0 |
| Final write busy during drain | Original mappings and interrupt entries intact, last output word changed from zero to its expected value, interrupt cause pending | 1 |
| Before the selective queue notification | Head and tail advanced, wait token present, retired mappings and interrupt entry absent, peer transfer completed | 2 |

The host prepares a second boot disk and firmware variables before
starting each trial. After destroying the stalled VM it compares every
byte on both disks, boots a new VM with the same data disks and checks
all three sectors on each through the SrvrOS drivers. Compare both
whole images again. No reseeding, repair or retry is allowed.
In the full run the host measured 1.524, 1.523 and 1.530 seconds
respectively from progress detection to process exit. These are VM
observations. They exclude startup, detection latency and the time
needed to boot recovery.

**Physical boundary.** The VM can destroy the entire DMA fabric and
restart from new RAM. A halted guest CPU leaves its devices running
until then. The Mac still needs a verified release from firmware,
continuous protection of all requesters and GSI 18, proof of device
and fabric retirement, and an independent recovery trigger with
verified module reset scope. The guest cannot establish those facts
on the Mac. Keep the native remapper read-only and WLAN unattached.

#### Ubuntu peer inventory and reset scope

On the matching Ubuntu boot, collect and replay privately with
`python3 -B tools/pro112_peer_routes.py --ubuntu ARCHIVED_ACPI > routes.json`
and `python3 -B tools/pro112_peer_routes.py --replay routes.json`.
The [reader](../../tools/pro112_peer_routes.py) brackets the existing PCI,
ACPI and boot checks with two sysfs inventories. It compares identities,
parents and group membership and matches the PCI allocation list to the
kernel's remapped interrupt sources by device and hardware index.
See the Linux [PCI sysfs attributes](https://github.com/torvalds/linux/blob/master/Documentation/ABI/testing/sysfs-bus-pci#L78-L138).

Two captures on 23 December agreed on 22 functions in 14 DMA-FQ groups
and 37 MSI or MSI-X allocations. Of the 21 without registered actions,
seven were xHCI and fourteen were Thunderbolt. Preserve the whole
allocation until its owner releases it. These are Linux allocations,
not SrvrOS interrupt table indexes.

* xHCI had eight MSI allocations and its own group. Thunderbolt had
  sixteen MSI-X allocations and shared a group with seven bridges.
  Its PCI IRQ field still read 16. The registered action on the
  remapped level input 16 was AHCI.
* BCM4360 was the sole observed child below RP03 on bus 02. It had
  its own group and shared GSI 18 with SMBus. Linux reported only
  `bus` in the endpoint's enabled reset methods. No reset was issued.
  The available method does not establish that a stalled host can
  perform it or that the entire module returns to a known state.

Neither inventory proves firmware exclusion, continuous coverage through
a link change, or retirement of inherited work. The independent reset
and [supply evidence](macbookpro11-2-bcm4360-rails.md) are still missing.

#### RP03 reset scope on Ubuntu · 25 December 2026

Two read-only sysfs snapshots bracketed another successful peer inventory
and replay on Ubuntu 7.0.0-48-generic. Both showed RP03 and ARPT in D0,
each in its own DMA-FQ group. There were still 22 functions on the shared
unit, 21 enabled bus masters and 37 allocated MSI or MSI-X vectors.
The [Linux 7.0 PCI ABI](https://github.com/torvalds/linux/blob/v7.0/Documentation/ABI/testing/sysfs-bus-pci#L124-L139)
lists supported and enabled methods in order. Read each function separately.

| Observation | Implication |
| --- | --- |
| RP03 00:1c.2 reports `pm` and exposes `reset_subordinate`. Both bus limits are 02. | The bridge's own method and its downstream control have different scopes. |
| ARPT 02:00.0 reports only `bus`. It is the sole function on 02. None of ten PCI slot addresses match 0000:02:00. | The evidence points to secondary bus reset via RP03. There is no observed slot reset path or endpoint FLR. |
| Both functions permit D3cold. The [PCI audit](../../tools/pro112_reset_audit.py) found endpoint NoSoftRst+ and RP03 PwrCtrl−. | A policy setting provides no observation of power loss or a PM reset. |

Upstream [bus reset dispatch](https://github.com/torvalds/linux/blob/v7.0/drivers/pci/pci.c#L4604-L4633)
prepares the IOMMU, tries a slot callback, then considers the
[parent bridge](https://github.com/torvalds/linux/blob/v7.0/drivers/pci/pci.c#L4519-L4574)
when that path is unsupported. The parent check excludes other functions
on the bus. A successful probe can return before issuing a reset.
This is a source comparison. We did not run the installed kernel's reset
path, change the driver binding or write any PCI or GPIO control.

One PCI function still encompasses multiple blocks. The Linux
[BCMA core IDs](https://github.com/torvalds/linux/blob/v7.0/include/linux/bcma/bcma.h#L110-L150)
again matched D11 rev 42, ARM CR4 rev 2 and USB device rev 17.
ARPT also names a [BCMA GPIO controller](https://github.com/torvalds/linux/blob/v7.0/drivers/bcma/driver_gpio.c#L168-L193)
with 16 lines. This inventory cannot tell us which lines are wired or
which internal blocks retain state when the PCIe link returns.

Checked lengths and checksums of the 15 December DSDT and all nine
archived SSDTs. None contains the AML names `_RST`, `_PRR` or `_PR3`.
Only the DSDT mentions RP03, ARPT or APWC. A joint disassembly reported
duplicate objects, so these are direct byte searches plus individual
disassemblies. Dynamic SSDT10–12 were outside the archive. The conditional
APWC path still lacks evidence of a complete power cycle. A future test
needs an independent witness of reset scope, isolation across link loss
and a way out if the host stalls. Seeing the function enumerate again
would leave old DMA and internal state unaccounted for.

#### Ubuntu recovery dependencies and address reservations

The [read-only collector](../../tools/pro112_recovery_paths.py) binds
the most recent verified trial return to the current Ubuntu boot. It
cross-checks the archived candidate and recovery payloads, resolves the
workspace volume and mounted root and EFI partition by device number,
and follows their PCI ancestry. It samples the DMA masks, group
reservations and reset methods before and after the peer audit. Save
the full output privately. Replay checks the saved relationships only.

```sh
python3 -B tools/pro112_recovery_paths.py --ubuntu "$acpi" "$trial" "$payloads" > "$capture"
python3 -B tools/pro112_recovery_paths.py --replay "$capture"
```

Two captures agreed on 23 December. All 14 groups reported the MSI
reservation 0xfee00000–0xfeefffff. The LPC and SMBus group also listed
0–0xffffff as `direct-relaxable`. This range includes the fixture's
low I/O addresses in another domain. A reservation does not identify
an active mapping. Preserve this distinction when accounting for all
requesters. Six functions had 64-bit streaming and coherent DMA masks,
sixteen had 32-bit masks including Wi-Fi. The host bridge and camera
03:00.0 had bus mastering enabled without a bound PCI driver. Neither
driver absence nor a mask establishes engine state.

The USB workspace resolves through xHCI 00:14.0. Ubuntu and EFI are
distinct partitions on one disk behind 00:1c.4 and AHCI 04:00.0.
Those controllers and Wi-Fi have separate groups on the same include-all
unit. Global replacement could disrupt both the evidence path and the
Ubuntu disk path. Keeping another EDU alive in Q35 cannot establish
that these controllers will survive. Firmware exclusion, individual
release of peer DMA and interrupts, shared GSI 18 handling and
independent stall recovery remain required.

#### Ubuntu storage and interrupt observations

The [reader](../../tools/pro112_storage_window.py) revalidates the
returned trial and archived payloads. It brackets an aligned direct
read of the recovery archive's regular `initramfs.tar` file on the
Ubuntu root partition with two complete ownership inventories and
per-CPU IRQ and partition counters. The first development invocation
used an unsupported opener on a path object. The reader now uses
the built-in file opener with direct I/O and checks the file type,
root partition, full length and digest. No raw device or workspace
mount is needed. Keep captures private.

```sh
python3 -B tools/pro112_storage_window.py --ubuntu "$acpi" "$trial" "$payloads" > "$capture"
python3 -B tools/pro112_storage_window.py --replay "$capture"
```

On 23 December three captures verified the same 146,442,240 bytes.
The pinned DMAR and independent ACPICA disassembly agreed on the
include-all scopes for I/O APIC 2 at f0:1f.0 and HPET 0 at f0:0f.0.
Account for both separately from the 22 PCI functions. All 39 Linux
IRQ assignments and both disk paths were unchanged at the boundaries.

| Sample window | Root reads | Root writes | AHCI IRQ 16 | xHCI IRQ 36 | Shared IRQ 18 |
| --- | ---: | ---: | ---: | ---: | ---: |
| 732 ms | 280 | 0 | 281 | 61 | 0 |
| 712 ms | 280 | 3 | 286 | 86 | 0 |
| 761 ms | 280 | 0 | 282 | 47 | 0 |

No partition showed I/O in flight at either endpoint. The EFI and
workspace read and write counters did not advance. The root counts
include background activity. The collector opened the archive read-only.
The xHCI counts cover the whole controller. These differences do not
attribute an interrupt to a particular request. Quiet GSI 18 samples
cannot certify the shared source is isolated. The test measures
Ubuntu activity and archived bytes only. No installed boot payload
was changed and no independent stall recovery was exercised.

#### Simultaneous Ubuntu recovery reads

The [reader](../../tools/pro112_parallel_reads.py) requires the
matching returned exFAT partition already mounted read-only. Check
the UUID, USB ancestry, workspace marker and returned session against
the verified archive. Run with private output paths.

```sh
python3 -B tools/pro112_parallel_reads.py --ubuntu "$acpi" "$trial" "$payloads" > "$capture"
python3 -B tools/pro112_parallel_reads.py --replay "$capture"
```

Two workers read the regular recovery archive on Ubuntu and the four
saved return logs on the flash drive with direct I/O. The reader
checks sizes and SHA-256 digests and computes overlap from the
individual read calls. It samples outstanding reads in root, USB,
root order between the opening and closing counter inventories.

On 23 December all three runs verified 146,442,240 archive bytes and
385,134 USB bytes. The [controller inventory](../../tools/pro112_storage_owners.py)
and 39 IRQ assignments agreed at both boundaries. All three partitions
were idle at both counter snapshots. No workspace or EFI writes were
observed. GSI 18 did not advance. The workspace was unmounted afterward.

| Read overlap | Root reads | Workspace reads | AHCI IRQ 16 | xHCI IRQ 36 | All three queue samples busy |
| ---: | ---: | ---: | ---: | ---: | ---: |
| 4.581 ms | 280 | 11 | 280 | 118 | 10 of 35 |
| 4.127 ms | 280 | 4 | 280 | 63 | 9 of 31 |
| 4.770 ms | 280 | 4 | 281 | 106 | 10 of 30 |

The samples are sequential and the counters include background work.
Overlapping host calls cannot identify individual IRQs or prove
simultaneous DMA. Ubuntu retained ownership throughout.

**Recovery dependencies.** The SATA queue behind Ubuntu and EFI
reported depth 32 and write-back caching. Both USB queues reported
depth one and write-through caching. The second USB queue belongs
to the empty card reader. The inventory checks their parent devices
and tracks six non-root USB devices with eleven interfaces by port
chain and driver. The workspace, card reader, external Wi-Fi, hub,
Bluetooth and keyboard/trackpad all depend on xHCI. One Bluetooth
interface had no driver. Preserve that controller and its routes.
Local input and USB Wi-Fi cannot demonstrate independent recovery
from its loss. Neither idle endpoints nor queue policy establishes
that prior writes reached storage.

### Indirect PMU stores

The [protected PMU sequence](macbookpro11-2-bcm4360-query.md#resource-selector-timer-and-pll-delivery)
has no intervening read between index and data. A repeated selector
can leave the index unchanged. A lost selector can redirect the next
word. A plausible control reply, successful query or clean Ubuntu
return cannot establish which bank changed. Do not try to repair this
by replaying a selector, writing a guessed old value or issuing another
PLL update.

Run `make test-pro112-preserve` for the [host recovery exercise](../../tools/test_pro112_resource_recovery.inc).
Earlier ChipCommon stores would already have exposed the device on
entry to request 338. The fixture tests six starting index pairs
(resource 0 or 6 and PLL 0, 6 or 14) and seven store positions. At
each position, withdraw one of eight assumed prerequisites at a time
(ownership, PCI fence, DMA isolation, interrupt blocking, prior drain,
new error detection, bounded exit and independent reset path). All
336 denials and 252 wrong-order attempts required quarantine.

The same rule held for 126 interruptions with the last store absent,
already delivered or delivered after quarantine. Five selector writes
left the modeled state unchanged. Delivery information stays outside
the owner. Neither a late baseline sample nor a retry restores the
sequence. A confirmed new external reset epoch followed by two fresh,
fenced and drained samples requalifies only the D11 baseline. The old
PMU continuation remains invalid in the next epoch.

These are hypothetical inputs. Rechecking the 31 held archives still
found no continuous fence, proven drain, effective DMA or interrupt
isolation, independent stall exit or witnessed full reset. The
[physical requirements](#requirements-in-order-of-investigation) remain open.

## Recovery during a stalled MMIO access

**22 December 2026 — the Pro has a plausible independent way to shut
down the host. No available evidence establishes that the entire BCM4360
loses power or resets.** A successful escape needs both a bounded trigger
that survives the stall and a record of its effect at the card. The trigger
and recorder must work even if the last SrvrOS checkpoint never arrives.

### Power button

[Apple describes forced shutdown](https://support.apple.com/guide/mac-help/shut-down-or-restart-your-mac-mchlp2522/mac)
for an unresponsive Mac. The installed HM87 LPC controller is
8086:8c4b rev 05. In S0 the [Intel override logic, table 5-32](https://www.intel.com/content/dam/www/public/us/en/documents/datasheets/8-series-chipset-pch-datasheet.pdf#page=167)
can take the platform to G2/S5 after four consecutive seconds of active
PWRBTN# at the chipset without waiting for a processor response. This is
a chipset condition. It gives no bound from a physical key press or the
onset of a hang. Sleep transitions have additional timing rules.

The 820-3662-03 drawing is a reference. We have not verified this unit's
board revision, component population or card revision electrically.

- [Keyboard input](https://www.informaticanapoli.it/download/SCHEMIELETTRICI/APPLE/820-3662-820-3547-A1398/MacBook-Pro-A13981J45-DVT-MLB-820-3662-03-051-0456.pdf#page=39)
  reaches SMC_ONOFF_L. [SMC U5000](https://www.informaticanapoli.it/download/SCHEMIELETTRICI/APPLE/820-3662-820-3547-A1398/MacBook-Pro-A13981J45-DVT-MLB-820-3662-03-051-0456.pdf#page=41)
  receives that signal at L6 and separately drives PM_PWRBTN_L at J3
  toward the [PCH](https://www.informaticanapoli.it/download/SCHEMIELETTRICI/APPLE/820-3662-820-3547-A1398/MacBook-Pro-A13981J45-DVT-MLB-820-3662-03-051-0456.pdf#page=12). The drawing cannot establish the SMC's
  response time during an LPC or PCIe stall. The two-input manual reset
  at [U5110](https://www.informaticanapoli.it/download/SCHEMIELETTRICI/APPLE/820-3662-820-3547-A1398/MacBook-Pro-A13981J45-DVT-MLB-820-3662-03-051-0456.pdf#page=42) targets the SMC. It supplies no card reset guarantee.
- [Sheet 66](https://www.informaticanapoli.it/download/SCHEMIELETTRICI/APPLE/820-3662-820-3547-A1398/MacBook-Pro-A13981J45-DVT-MLB-820-3662-03-051-0456.pdf#page=66) shows the S4 supply enable depends on both
  PM_SLP_S5_L and the SMC wake-source control. The drawing predicts both
  low in deep S5. A PCH override alone does not establish both levels.
  On AC the wake-source path could retain the S4 supply. The
  [card circuit](https://www.informaticanapoli.it/download/SCHEMIELETTRICI/APPLE/820-3662-820-3547-A1398/MacBook-Pro-A13981J45-DVT-MLB-820-3662-03-051-0456.pdf#page=34) has separate WLAN and Bluetooth feeds and
  a reset supervisor. Its delay describes the supervisor, not the time
  needed to clear retained state in the module.
- [PM1_STS bit 11](https://www.intel.com/content/dam/www/public/us/en/documents/datasheets/8-series-chipset-pch-datasheet.pdf#page=439) can reflect several causes, including
  thermal events, and firmware can clear it. Either bit value is
  inconclusive. The [SMC samples](macbookpro11-2.md#wlan-voltage-and-smc-evidence--21-december-2026)
  already showed zero AirPort current and power with the device in D0.

### Do both card supplies turn off during a stall?

**Unverified on this Pro.** The chipset can enter soft-off without CPU
progress. Both card supplies should switch off if the SMC completes the
reference board's deep S5 sequence. The unresolved step is whether the
SMC drops its wake-source output when the host stops progressing. There
is no captured voltage history for that transition.

**Button and controller.** On [sheet 39](https://www.informaticanapoli.it/download/SCHEMIELETTRICI/APPLE/820-3662-820-3547-A1398/MacBook-Pro-A13981J45-DVT-MLB-820-3662-03-051-0456.pdf#page=39), J4813 pin 5
reaches SMC_ONOFF_L through R4810. [U5000](https://www.informaticanapoli.it/download/SCHEMIELETTRICI/APPLE/820-3662-820-3547-A1398/MacBook-Pro-A13981J45-DVT-MLB-820-3662-03-051-0456.pdf#page=41) has a G3H
supply, a [local crystal Y5110](https://www.informaticanapoli.it/download/SCHEMIELETTRICI/APPLE/820-3662-820-3547-A1398/MacBook-Pro-A13981J45-DVT-MLB-820-3662-03-051-0456.pdf#page=42) and distinct pins for the
button input, PM_PWRBTN_L output and PM_SLP_S5_L feedback. This permits
a controller response without host code. It does not establish the
firmware's response during a stalled transaction. A single power press
also does not meet the two-input manual SMC reset condition at U5110.

**Why chipset soft-off is insufficient.** In the
[sheet 66 state table](https://www.informaticanapoli.it/download/SCHEMIELETTRICI/APPLE/820-3662-820-3547-A1398/MacBook-Pro-A13981J45-DVT-MLB-820-3662-03-051-0456.pdf#page=66), dS4 and dS5 show the same four
sleep signals low on both AC and battery. SMC_PM_G2_EN stays high.
SMC_S4_WAKESRC_EN is high in S0 and dS4, low in dS5. Gate U8170 ORs
that signal with PM_SLP_S5_L. When the latter drops, the former alone
determines S4_PWR_EN. R5190 pulls an undriven signal low but cannot
guarantee that the SMC releases it. The dS4 comparison shows why the
sleep pins are ambiguous. It does not imply a forced shutdown enters dS4.

| After S0 with PM_SLP_S5_L low | Bluetooth feed | WLAN feed under sheet 66 design assumptions |
| --- | --- | --- |
| SMC wake output low, AC or battery | Switched off | Switched off |
| Wake output high, AC, WLAN requested | Retained | Retained |
| Wake output high, AC, WLAN disabled | Retained | Switched off |
| Wake output high, battery | Retained | Expected off if the SMC enforces the battery policy |

These are ideal switch states. They assume a functioning S5 supply and
controls. They do not model discharge, backfeed or actual off time.

- [U7501 on sheet 61](https://www.informaticanapoli.it/download/SCHEMIELETTRICI/APPLE/820-3662-820-3547-A1398/MacBook-Pro-A13981J45-DVT-MLB-820-3662-03-051-0456.pdf#page=61) supplies PP3V3_S5 under SMC control.
  [Q8002 and Q8000](https://www.informaticanapoli.it/download/SCHEMIELETTRICI/APPLE/820-3662-820-3547-A1398/MacBook-Pro-A13981J45-DVT-MLB-820-3662-03-051-0456.pdf#page=65) switch it to PP3V3_S4. The
  [J3501 circuit](https://www.informaticanapoli.it/download/SCHEMIELETTRICI/APPLE/820-3662-820-3547-A1398/MacBook-Pro-A13981J45-DVT-MLB-820-3662-03-051-0456.pdf#page=34) feeds Bluetooth pin 18 through L3505.
  PM_SLP_S4_L low selects the wake path at U3510 even if S4 power
  remains. USB disappearance cannot certify Bluetooth power loss.
- WLAN pin 1 receives PP3V3_WLAN through L3504 from the switched
  U3550 path. U3550 takes its input from S5. Its open-drain control
  PM_WLAN_EN uses a 330 kΩ pull-up R8125 to S4. Sheet 66 states an AC
  or S0 condition but shows no separate hardware gate for it on that
  net. Do not assume it survives a stuck controller. The specified
  [TPS22924C discharge circuit](https://www.ti.com/product/TPS22924C)
  acts when the switch turns off. It provides no measured off interval.
- [SLP_WLAN#](https://www.informaticanapoli.it/download/SCHEMIELETTRICI/APPLE/820-3662-820-3547-A1398/MacBook-Pro-A13981J45-DVT-MLB-820-3662-03-051-0456.pdf#page=12) terminates at a test point. The drawing
  lists [BT_PWRRST_L as unused](https://www.informaticanapoli.it/download/SCHEMIELETTRICI/APPLE/820-3662-820-3547-A1398/MacBook-Pro-A13981J45-DVT-MLB-820-3662-03-051-0456.pdf#page=70). Neither is a demonstrated
  independent cutoff for this connector.

**Archive limits.** The Pro DSDT's `_PTS` passes the target to ECSS and
conditionally clears EWLO. [ACPI sleep preparation](https://uefi.org/specs/ACPI/6.5/16_Waking_and_Sleeping.html)
requires host execution. A stalled CPU may never deliver that message.
Ten recorded shutdowns in nine trial directories reached Ubuntu's
`poweroff.target`, including a manual repeat. Eight had verified native
exit snapshots and two had no matching session. None measured forced
power loss. The six paired comparisons overlap these records.

**Decisive observation.** See the [signal map and offline trace analysis](macbookpro11-2-bcm4360-rails.md).
With the exact board and module confirmed,
the discriminating signals are PM_PWRBTN_L, PM_SLP_S5_L and
SMC_S4_WAKESRC_EN, followed by S4_PWR_EN and PM_WLAN_EN. Correlate
these with independent records of both connector supplies and
AP_RESET_CONN_L. Require simultaneous loss for the documented dwell
through each relevant AC or battery case, including a stalled host.
No timer, dark screen, USB disconnect or later boot supplies that record.
The [qualification requirements](#evidence-needed-to-change-the-decision)
remain in force. No physical test is authorized here.

### Watchdog and software reset

The saved FADT advertises a byte reset at SystemIO 0xcf9 with value
0x06. This encodes a hard reset with [FULL_RST clear](https://www.intel.com/content/dam/www/public/us/en/documents/datasheets/8-series-chipset-pch-datasheet.pdf#page=427).
It requires software to issue the operation. The value describes a
firmware recipe and says nothing about the current register setting.
The [Air timer escape](../../kernel/diagnostics/bcm4360_watch.c) needs
IRQ0 delivery and a saved instruction pointer inside the guarded code.
Its self-test interrupts a spin loop.
Neither can guarantee recovery from a load that never retires.

The [Ubuntu inspection](#hm87-watchdog-measurement) rules out the Intel
TCO watchdog as a recovery mechanism in the measured configuration.
[Second timeout](https://www.intel.com/content/dam/www/public/us/en/documents/datasheets/8-series-chipset-pch-datasheet.pdf#page=456) can cause a reset if reboot is enabled.
[Intel section 5.14.12 and table 5-39](https://www.intel.com/content/dam/www/public/us/en/documents/datasheets/8-series-chipset-pch-datasheet.pdf#page=177) distinguish a
host reset from escalation to a global reset with power cycling after
four seconds without a processor acknowledgement. That interval starts
with reset handling. An MMIO stall does not prove acknowledgement will
fail. The host may reset without cycling power, and even a platform
power cycle leaves the card's actual voltage and dwell unknown.

The two saved boot inventories and 18 static tables show no WDAT or WDRT.
Ubuntu 7.0.0-48-generic registered an iTCO_wdt platform child under
00:1f.0. At inspection it had no bound driver and the watchdog class
was empty. Neither observation determines whether the timer is running.
The subsequent read below resolves the Ubuntu timer state and reboot
policy. No evidence shows that a restart would contain DMA through firmware.

The FADT places PM1a events at 0x400 and the PM timer at 0x408. Ubuntu
records the same timer and reserves 0x400–0x47f. The
[Linux LPC resource layout](https://github.com/torvalds/linux/blob/v7.0/drivers/mfd/lpc_ich.c#L1130-L1150)
implies TCO at 0x460 for that base. Actual port numbers were masked in
the unprivileged resource listing. The DSDT's TCOI region at 0x1860
only exposes SCIS, assigned in two graphics interrupt paths. Its offset
and bit match the [DMI SCI status layout](https://www.intel.com/content/dam/www/public/us/en/documents/datasheets/8-series-chipset-pch-datasheet.pdf#page=456). Do not use
the AML name as an address or as evidence of a working watchdog.

### HM87 watchdog measurement

**22 December 2026 — timer halted and watchdog reboot inhibited.**
Two read-only Ubuntu samples 1,300 ms apart matched in every register.
The LPC identity was 8086:8c4b rev 05 at 0000:00:1f.0. PMBASE 0x401
and ACPI control 0x80 confirmed the enabled base at 0x400. Linux assigned
0x430–0x433 and 0x460–0x47f to the watchdog child, confirming 0x460.
RCBA 0xfed1c001 located GCS at 0xfed1f410. The driver binding and
address decode matched before and after sampling.

| Register | Both readings | Interpretation |
| --- | --- | --- |
| TCO1_CNT | 0x1800 | Bit 11 halts counting. Bit 12 locks the TCO SMI enable setting. |
| TCO_TMR and TCO_RLD | 0x0004 each | Four initial ticks and four remaining. No active countdown. |
| TCO1_STS and TCO2_STS | 0x0200 and 0x0000 | DMI SCI status set. First timeout, second timeout and boot status clear at both samples. |
| SMI_EN | 0x00000033 | Global SMI enabled, TCO SMI disabled and locked. |
| GCS | 0x00000c21 | Bit 5 NO_REBOOT set. Even a second timeout would not request reboot. |
| RST_CNT | 0x00 | FULL_RST clear. No forced sleep-line power cycle selected for the normal TCO reset path. |

[Intel's TCO control definitions](https://www.intel.com/content/dam/www/public/us/en/documents/datasheets/8-series-chipset-pch-datasheet.pdf#page=456) distinguish the SMI
lock from the timer halt and reboot policy. The four ticks represent
about 2.4 seconds per [nominal countdown](https://www.intel.com/content/dam/www/public/us/en/documents/datasheets/8-series-chipset-pch-datasheet.pdf#page=458).
They establish no expiry or reboot deadline. Clear status bits describe
the sampling instants only. The live RST_CNT and the FADT reset value
0x06 both have [FULL_RST](https://www.intel.com/content/dam/www/public/us/en/documents/datasheets/8-series-chipset-pch-datasheet.pdf#page=427) clear.

The [reference drawing, sheet 11](https://www.informaticanapoli.it/download/SCHEMIELETTRICI/APPLE/820-3662-820-3547-A1398/MacBook-Pro-A13981J45-DVT-MLB-820-3662-03-051-0456.pdf#page=11) shows a 4.7 kΩ pull-up
through R1177 from PCH_SPKR to PP3V3_S0. Intel samples this
[strap at PWROK](https://www.intel.com/content/dam/www/public/us/en/documents/datasheets/8-series-chipset-pch-datasheet.pdf#page=83). A high strap forces NO_REBOOT.
[GCS bit 5](https://www.intel.com/content/dam/www/public/us/en/documents/datasheets/8-series-chipset-pch-datasheet.pdf#page=358) can also be set by software when the strap
was low. The matching prediction cannot identify the installed resistor,
the sampled pin level or whether this setting can be changed.

This measurement covers Ubuntu only. No watchdog driver load, reload,
status clear, reset, writability test or SrvrOS access occurred. Keep
the independent power and recovery requirements below.

### Apple SMC timer candidate

25 December 2026. The [archived directory](macbookpro11-2.md#wlan-voltage-and-smc-evidence--21-december-2026)
on this unit provides a second lead. Both passes agreed on all 601
names, types and lengths. Replaying the [directory check](../../tools/pro112_wlan_smc.py)
confirmed `NATJ` at index 388 (one byte, `ui8 `) and `NATi` at 389
(two bytes, `ui16`). The newer `OSWD` key was absent.

The [VirtualSMC catalog](https://github.com/acidanthera/VirtualSMC/blob/master/Docs/SMCKeys.txt#L615-L624)
describes a countdown and a job that can request forced S5 or restart.
A [proposed Linux driver](https://lkml.iu.edu/2612.0/12008.html)
also distinguishes the paired interface from `OSWD`. These are leads
for investigation. The directory establishes neither behavior on this
firmware nor safe programming order. In particular, a zero timeout
combined with a live job could cause an immediate reset. Do not probe
writability or attempt to cancel another owner's timer.

The [Ubuntu collector](../../tools/pro112_smc_timer.py) only reads the
two SMC keys. It changes the [Linux driver's shared index](https://github.com/torvalds/linux/blob/v7.0/drivers/hwmon/applesmc.c#L941-L1028)
and restores the original selection on completion or an ordinary read
failure. Run alone with other SMC key browsers closed. The driver
cannot provide an atomic snapshot. A competing selection can invalidate
the capture. No part of this tool can arm or refresh the timer.

```sh
sudo /usr/bin/python3 -I -B tools/pro112_smc_timer.py
```

Each of three samples brackets the raw timer bytes with two matching
job reads. Inspect the raw values before interpreting them. Even stable
zeros provide no confirmation of expiry, shutdown or power removal.
The [tests](../../tools/test_pro112_smc_timer.py) use an in-memory driver
and cover interrupted reads, selection loss, a changed job and malformed
lengths. The SMC and Pro isolation suites and 340 Pro Python tests
passed. That first round verified the archived directory only.

**Qualification boundary.** The SMC could provide a trigger independent
of CPU0 if a countdown survives a stalled host or interconnect. A new
operation issued after the stall would already be too late. Before any
use, establish exclusive ownership, the exact command semantics,
timer clock, behavior across a partial transaction and terminal action
with the radio fenced. A software restart could hand control back to
firmware while the device is active. Even a forced S5 request needs
[measured card power and reset](macbookpro11-2-bcm4360-rails.md#independent-progress-and-restart-timing)
and a separate recovery boot. Keep the DMA grant closed.

### Live SMC timer observations

25 December 2026. The owner ran the collector from `f49529413` under
Ubuntu on this MacBookPro11,2. All three raw observations were zero.
The collector verified selector restoration and the index was 0 before
and after the run. The capture spanned 2,014,639,697 ns.

| Sample | NATJ before and after | NATi | Read window |
| --- | --- | --- | --- |
| 1 | 00 | 0000 | 4,590,910 ns |
| 2 | 00 | 0000 | 4,134,930 ns |
| 3 | 00 | 0000 | 5,668,755 ns |

The [replay](../../tools/pro112_wlan_smc.py) takes the original
directory and sensor files and the separate timer capture. It checks
raw widths, increasing timestamps, at least one second between windows
and successful selector restoration. A nonzero observation remains in
the report. No observation establishes recovery or exclusive ownership.

```sh
python3 -B tools/pro112_wlan_smc.py KEYS_JSON SAMPLES_JSON TIMER_JSON
```

The reads establish a baseline for comparison with a later SrvrOS
sample. They cannot distinguish byte order at zero, exclude changes
between reads, or establish power state across an SMC or LPC stall.
No timer value, job or reboot policy was changed on the Mac.

### Native timer inventory before USB

25 December 2026. The Ubuntu interface [caches flags and exports the type and length](https://github.com/torvalds/linux/blob/v7.0/drivers/hwmon/applesmc.c)
without the sixth descriptor byte. The archived DSDT and nine SSDTs
passed length and checksum checks. None contained literal NATJ, NATi
or OSWD names in forward or reverse byte order. APP0001 at
`\_SB_.PCI0.LPCB.SMC_` declares 0x300–0x31f, a 64 KiB memory range
at 0xfef00000 and IRQ 6. Ubuntu exposed 601 keys and no registered
watchdog in sysfs during this check. Constructed names, SMM and other
firmware owners remain possible.

The private [inventory](../../kernel/diagnostics/pro112_smc_inventory.inc)
runs once on the boot CPU after successful VT-d inventory, page release
and the WLAN Command change. The existing SMC driver reserves its
transport through reset. Before USB startup, with interrupts disabled,
each reader guard checks the PCI claims, interrupt holds and WLAN
Command via `pro112_drain_hold`. Two descriptor requests and three
value requests are the only SMC operations. The probe cannot program
or cancel a timer. It uses neither IRQ 6 nor the SMC memory range.
A failed observation cannot be retried by the SMC service in this boot.

```sh
make pro112-timer test-pro112-smc-timer
SRVROS_PRO112_TIMER=1 tools/trial qualify retina --uuid "$workspace_uuid"
```

The [return verifier](../../tools/pro112_smc_timer.py) requires matching
records in both logs, bracketed by the completed drain inventory and
firmware phase 2. Check the CPU0 SMI difference over phases 1–2.
A change leaves the interval ambiguous. Zero still cannot prove
exclusion. Keep both flags and the two timer bytes in transfer order.
Preserve any nonzero job or duration as evidence of possible existing
use. Never select, clear or refresh a job from this observation.
Readable metadata alone supplies no write authorization.

On 26 December 2026 the native return for `7c501a937d844cee` matched
in boot and exit logs. NATJ read `00` on either side of NATi `0000`.
Both descriptor flags were `c0`. The observation ran from 392321 to
407299 µs (14978 µs) with zero key writes. All five logged CPU0 SMI
counts were 13, including both sides of the observation. This confirms
the native idle reading seen in Ubuntu. Exclusive ownership, arming,
expiry and BCM4360 power removal or reset remain unverified.

The proposed [legacy Linux driver](https://www.mail-archive.com/linux-integrity%40vger.kernel.org/msg06270.html)
and [QEMU model](https://www.mail-archive.com/qemu-devel%40nongnu.org/msg1217520.html)
cannot establish the clock origin, zero handling or terminal action on
this SMC. A future isolated test needs independent observation of the
accepted operations, decrement and action. Include a responsive control
and preserve the original timing record, even if action never occurs.
Compare [both possible clock origins](macbookpro11-2-bcm4360-rails.md#timing-an-smc-action)
against the same recorded action. No external recorder or captures were
available. The boot log stops before any hypothetical stalled interval.

### Shutdown cause on the warm return

26 December 2026. The [VirtualSMC catalog](https://github.com/acidanthera/VirtualSMC/blob/master/Docs/SMCKeys.txt#L521-L609)
associates signed MSSD codes −61 and −62 with timer shutdown and
restart. It describes different possible sources for a read based
on MSPP. It also describes software that can overwrite the cause.
The local directory contains MSSD at 338, MSPP at 326, MSPS at 327,
and no MSSW. The catalog is a hypothesis for this firmware. Even a
matching code could be stale or software supplied.

On the first Ubuntu return from `7c501a937d844cee` the owner ran the
[reader](../../tools/pro112_smc_timer.py) with other SMC key browsers
closed. Only the driver's software selector is writable in this tool.
The [offline comparison](../../tools/pro112_smc_cause.py) matched
the current boot ID to the Ubuntu return service and replayed all
four native logs, both release archives and the key directory.

| Reading | Observed bytes |
| --- | --- |
| REV before and after | `02180f000015` |
| MSPP on both sides of each cause | `00` |
| MSPS on both sides | `0004` |
| MSSD in all three samples | `05` |
| NATJ on both sides of NATi | `00` |
| NATi | `0000` |

The three samples spanned 2,032,163,889 ns. The Linux selector was
restored to 0. This is one **unarmed warm return**. The cause could
predate SrvrOS. A timer experiment would still need a separate
observation of selection, countdown and action, along with evidence
at the card. No timer setting, shutdown cause or firmware variable
was written.

For a future comparison, use a fresh output file on the first Ubuntu
return. Preserve the raw data, including changes between samples.

```sh
sudo /usr/bin/python3 -I -B tools/pro112_smc_timer.py --shutdown-cause > "$new_reading"
python3 -B tools/pro112_smc_cause.py "$new_reading" "$keys" "$return_archive" "$payloads"
```

### SMC timer model in Q35

The [diagnostic reader](../../kernel/diagnostics/pro112_smc_timer.h)
uses the existing [read-only SMC transport](../../kernel/src/drivers/smc_transport.c).
Each observation verifies both readable descriptors and the matching
job on either side of the two timer bytes. It rejects a lost lease,
backwards clock, expired 500 ms observation or changed job without
publishing a partial result or retrying. The caller must already
own and serialize the transport. There is no registration with the
Mac desktop service. The [host tests](../../tools/test_pro112_timer_reader.c)
cover every guard position and changes to metadata, job and clock.

The [Q35 adapter](../../kernel/diagnostics/vtd_q35_smc.inc) connects
to a [separate controller model](../../tools/vtd_q35_smc.py) through
a private virtual UART. Ordinary COM2 carried firmware traffic during
the first run. That run was rejected. The dedicated UART uses 0x508 in
this disposable VM only. The model accepts a fixed six-second duration
and a single simulated shutdown selection. Neither message is an SMC
port write. The modeled flags (0xc0), big-endian seconds and job 1
are test assumptions. The [key catalog](https://floe.github.io/smc_util/)
describes a countdown. A [QEMU proposal](https://www.mail-archive.com/qemu-devel%40nongnu.org/msg1217520.html)
assumes that selecting a job arms it. Neither establishes the clock
origin on this machine.

Require both fields clear, then stage and read back the duration
while the job is zero. Reject a delay of 500 ms or more before job
selection even if the duration still looks fresh. Check the job
and a decrement before handoff. Recheck before the first storage
grant and final EDU operation. Use the earlier staging time for
the guest's remaining budget. Readbacks cannot extend it.

| Case suffix after `storage-smc-` | Observation required |
| --- | --- |
| `held`, `foreign` | Leave a nonzero inherited job or a duration with job zero untouched. |
| `stage`, `stale` | A lost duration reply or delayed selection prevents sending the job. |
| `stuck` | The pair reads back correctly but the countdown never advances. Refuse DMA. |
| `ack` | The controller accepts the shutdown job and drops its reply. No retry, cancellation or DMA. The outside timer still ends the VM. |
| `silent` | Count from job selection. CPU0 halts immediately after the final submission without reporting the write. |
| `lost` | Count from duration staging. The CPU keeps spinning after both independent DMA barriers fail. |

The observer checks every request and rejects a late refresh. In the
six refusal cases it requires the nine original PCI fences with no
subsequent control change or DMA. In the two active cases it requires
the pending transfer, the late write on the original pinned page, the
pending MSI and the unchanged remapper image. A timer outside the guest
terminates the QEMU process. The harness starts a fresh recovery VM
and checks both original disk images, including the exact number of
completed SATA writes. This demonstrates guest behavior under the
model. Physical shutdown, radio power loss and automatic restart
remain unverified.

```sh
make test-pro112-smc-timer
make test-vtd-kernel-q35
```

### Evidence needed to change the decision

1. Identify the actual board and module and obtain their reset scope,
   supply limits, minimum simultaneous off time and restart sequencing.
   Without those limits there is no defensible pass threshold.
2. Establish an independent time base, power source and recorder. Capture
   the trigger, chipset response, card-side WLAN and Bluetooth supplies,
   reset and any other sustaining feed through restart. Account for
   backfeed, voltage uncertainty, gaps and rebound. Count only the
   overlapping interval below all required limits. A reset-only route
   requires documented full-chip scope and independent completion.
3. Qualify the trigger separately from the card. A future controlled
   test would first compare ordinary shutdown and forced shutdown during
   a simulated loss of CPU progress with the device untouched. Record a
   deadline from the last independently witnessed progress, including
   detection and actuation time. A manual response has no automatic bound.
   Establish coverage of a stuck transaction separately. A CPU loop
   cannot reproduce a blocked interconnect.
4. Require independent evidence for each exposed attempt and the actual
   AC or battery condition. Reject missing records and premature restart.
   Even verified power loss cannot undo earlier DMA or establish that
   firmware retained the fence. Keep all other admission gates closed.

No forced shutdown, watchdog activation, physical stall or device action
was performed. The following 21 December proposal remains blocked.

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

## Physical firmware handoff checks · 24 December 2026

**Observation only.** The preceding physical register inventory
rules out continuous VT-d translation and interrupt remapping in that
run. All four bracketing status reads in the first two windows returned
0x41000000. The windows were 85,093 µs apart. Another 28,612 µs elapsed
between the second window and the post-fence inventory. That inventory
ended 3,242,801 µs before the last WLAN command check. The CPU interrupt
checkpoints and the PCI command holds remain useful within those limits.
They cannot account for outstanding requests or other writers.

The private `SRVROS_PRO112_FWMAP=1` profile extends the fenced USB DMA
trial. Its [kernel observer](../../kernel/diagnostics/pro112_fwmap.c)
checks the [EFI system table and memory descriptors](https://uefi.org/sites/default/files/resources/UEFI_Spec_2_10_A_Aug8.pdf#page=238)
provided by [Limine](https://github.com/limine-bootloader/limine-protocol/blob/trunk/PROTOCOL.md#efi-memory-map-feature).
It validates the system table CRC, cleared boot services and console fields,
then checks the map version, stride, coverage and CPU translations before
reading the descriptor array. The pages at 0x7af7a000 and 0x7af7b000
must still be reserved. Only their descriptors are read. No firmware
service, table pointer or new device register is accessed. The two
matching scans before enumeration are repeated before saving the exit log.

On this Intel 0x40661 CPU the observer reads the low 32 bits of
[MSR_SMI_COUNT](https://github.com/torvalds/linux/blob/v6.12/arch/x86/events/msr.c#L150)
before enumeration, before fencing, after the register inventory, after
USB initialization, before saving and after the USB stop and DMA checks.
Capture all seven result lines from the session through the EFI line.
An EFI refusal or a missing photo leaves the observation incomplete
even if the USB line says PASS. The [verifier](../../tools/pro112_fwmap.py)
checks both logs, both map observations, the boot CPU, sample ordering,
modulo counter deltas and elapsed time. A changed counter does not identify
which code ran. A stationary counter cannot exclude other CPUs or writers.
Exit from boot services and page classification supply no exclusive
remapper handoff. Retain all holds and pins until reset.

Run `make test-pro112-fwmap` for host checks. After a matching physical
return, use `python3 -B tools/pro112_fwmap.py RUN --payloads ARCHIVE
--screen TRANSCRIPT` and the same arguments with `tools/pro112_peer_release.py`.
Keep the Ubuntu default and the verified fallback. A failed return requires
manual recovery and review before any further trial.

### Verified physical return

Release `867efefe1f697684` from `c5cd15a71` completed one warm return.
All four snapshots, all 27 markers and the terminal photograph matched.
The initial verifier rejected the first counter because the preceding
PCI status text had no trailing newline. Archive replay now compares the
original rows in both logs before accepting that exact prefix on phase
zero. The first failure and original files remain intact. Subsequent
builds emit that sample after the complete PCI status line.

Both EFI checks validated boot services exit and reported 266 descriptors
at a 48-byte stride. The 0x7af7a000 interrupt page and 0x7af7b000 root
page lie in one 108-page type 0 reserved range, 0x7af79000–0x7afe4fff,
attributes 0x0f. Neither page appeared in the seven-entry Ubuntu runtime
subset before reboot. Ubuntu reported the same reserved extent after
return. The observer never read the table contents. Reservation gives
no permission to take over, replace or reuse the tables.

| CPU 0 checkpoint | Time (µs) | SMI count |
| --- | ---: | ---: |
| Before PCI enumeration | 50,398 | 13 |
| Before the WLAN fence | 342,450 | 13 |
| After the VT-d inventory | 394,817 | 13 |
| After USB initialization | 2,350,145 | 13 |
| Before saving the exit log | 3,655,721 | 13 |
| Photographed after terminal shutdown | 3,928,374 | 13 |

The photo extends the count by 272,653 µs beyond the last logged sample.
The terminal checks matched 323 final requests and completions. xHCI
halted with EINT, IP and IE clear. USB Command changed from 6 to 2.
All 63 checked pages stayed stable over 56,831 µs. All 128 remained
pinned. USB slots 4 and 5 again failed device descriptor reads.

The prior and current runs share the intervening Ubuntu boot, recovery
payload, PCI headers, raw remapper samples and outstanding peer obligations.
WLAN Command changed from 0x0006 to 0x0402. All four early GSTS reads
were 0x41000000. The 66-load inventory issued no command and ended
3,261,034 µs before the last WLAN fence check. Fourteen other bus masters
remained enabled, three without a pending field. No fresh read or write
drain was observed. Ubuntu verified unchanged GRUB, its default entry,
no pending one-shot selection, a clean workspace and restored PCI state.
The successful warm return did not exercise a stalled module.

### External stall recorder

The [offline trace verifier](../../tools/pro112_stall_trace.py) now accepts
`--max-slew-uv-per-us WLAN BT RESET` together with `--required-dwell-ns`.
Use only independently established physical bounds and a documented
module dwell requirement. Do not derive either from the trace. For each
channel, the larger absolute endpoint voltage plus instrument uncertainty
and the maximum excursion during half the worst-case sample interval
must stay within the supplied limit. An uncertain gap restarts the final
bounded span. Timestamp uncertainty reduces its duration at both ends.
A trace contradicting a supplied rate is rejected. Omitting the pair
leaves dwell unassessed.

This calculation is conditional. The Mac still needs an independent
trigger, synchronized progress and supply observations during a real
stall, and verified recovery of both functions. No such equipment or
qualified limits were available for this run. No stall or power change
is requested by this diagnostic.

## PCI clients before Limine · 24 December 2026

The opt-in `SRVROS_PRO112_EFICLIENTS=1` profile extends the firmware
map trial into the interval after GRUB and before Limine. The
[EFI application](../../boot/pro112/clients.zig) uses
[OpenProtocolInformation](https://uefi.org/specs/UEFI/2.10_A/07_Services_Boot_Services.html#efi-boot-services-openprotocolinformation)
to record the PCI I/O clients before requesting interfaces. It takes
GET_PROTOCOL references under its own image handle, checks locations,
runs the existing read-only RP03 and BCM4360 configuration sample and
closes its own references. Each original agent, controller, attribute
and open count must match in order afterward. A changed handle list,
duplicate PCI address, new client, missing close or incomplete sample
invalidates the inventory. This deliberately rejects reordering too.

The observer limits the inventory to 128 PCI handles, 128 records per
handle and 512 records total. The mirrored release record contains
counts and mode bits for the card, RP03, SMBus, xHCI, SATA and RP05.
It distinguishes an absent interface from an interface reporting no
clients. No agent or controller pointer leaves the EFI application.
Ordinary opens, child controllers, drivers and exclusive opens are
distinguished by their reported mode bits. The EFI command, link and
error readings must match the later pre-fence kernel observations.
A discrepancy requires review of the original evidence.

The two lookups for the [EDK II IOMMU](https://github.com/tianocore/edk2/blob/master/MdeModulePkg/Include/Protocol/IoMmu.h)
and [watchdog timer](https://github.com/tianocore/edk2/blob/master/MdePkg/Include/Protocol/WatchdogTimer.h)
protocols count providers only. No operation is submitted to either.
A count of zero cannot exclude private firmware or SMM access. The
[boot services watchdog](https://uefi.org/specs/UEFI/2.10_A/07_Services_Boot_Services.html#efi-boot-services-setwatchdogtimer)
is disabled at successful boot services exit. Its presence cannot supply
independent stall recovery for SrvrOS.

Run `make pro112-eficlients test-pro112-eficlients`. Verify both exact
Retina cases with the EFI helper before Limine and no native PCI fence.
On the Mac require all 30 current markers, the saved PCI and EFI records and
the seven-line USB DMA and EFI photo. Replay with
`python3 -B tools/pro112_eficlients.py RUN --payloads ARCHIVE --screen TRANSCRIPT`
and the same arguments for `tools/pro112_peer_release.py`. The photo
still covers the sixth SMI sample and post-unmount USB shutdown.

A stable handle database covers two instants. The helper cannot release
another driver's resources, establish exclusive control after EFI exit,
retire posted DMA or enforce interrupt isolation. No driver disconnect,
new remapper write or new device permission is part of the trial.

For an independent external recorder, `tools/pro112_stall_trace.py`
accepts `--recovery-limits-ns MAX_TRIGGER MIN_PULSE MAX_LOW MAX_RESUME`
alongside the calibrated slew and dwell inputs. Except for the minimum
pulse width, deadlines start at the earliest possible last progress
edge. Use a single clock. The verifier rejects ambiguous low onset,
a late trigger, a short pulse, delayed joint low voltage, insufficient
dwell and late resumption. Bounds must come from the supervisor and
module requirements. Synthetic checks do not qualify a physical reset.

### Physical PCI client observations · 24 December 2026

Release `187313e82307da03` from `8694943f7` generated two new session
directories for one recorded Ubuntu boot pair. Both live and archive
collection refused a unique match. Both four-file sets matched the
read-only USB source, passed the exit snapshot check and had all 29
markers. The independent seven-line photograph matched exactly one.
Keep both sessions and the ambiguity. The cause of the second session
and its terminal outcome are unknown.

Both boot and exit records in each session agreed. The EFI observer
closed all 25 of its own PCI I/O references. All six targets were
present. Counts include repeated opens and do not identify distinct
agents. Each row lists the combined attribute bits in decimal.

| PCI function | Entries | Opens | Modes |
| --- | ---: | ---: | ---: |
| BCM4360 | 4 | 23 | 27 |
| RP03 | 1 | 20 | 1 |
| SMBus | 1 | 20 | 1 |
| xHCI | 3 | 22 | 19 |
| SATA | 2 | 22 | 17 |
| RP05 | 1 | 20 | 1 |

The WLAN mode includes driver and child controller opens. Drivers also
held xHCI and SATA. These totals cannot reveal whether an agent is
shared. No exclusive mode appeared. The helper found no EDK II IOMMU
provider and one boot services watchdog provider.

In the photographed session CPU 0 stayed at 13 SMIs over 3,929,071 µs
through terminal shutdown. xHCI halted with all three interrupt flags
clear. Command went from 6 to 2. Six checks over 56,806 µs saw 63
stable pages, 128 pinned and none released. Two hub children failed
descriptor reads in each session. The 14 other enabled masters and
retirement obligations matched the previous return. Both remapping
functions were off at the four early observations. There was no fresh
drain completion. Ubuntu recovered its PCI bindings, boot default and
fallback. No independent physical recovery from a stall was exercised.

### Checking for shared EFI agents before a handoff

The next EFI client image uses a 208-byte mirrored record with a new
magic value. The helper compares handles already captured in the two
matching inventories. It makes no extra firmware calls. The
`pro112-efilinks:` row is required alongside `links=1` in the header.
The old 29-marker archive retains its original interpretation.
Both current exact-image VM cases must include the new row, even
when the Mac route is absent.

- `drivers` counts WLAN driver records including driver-exclusive
  opens. `children` counts child controller entries. `linked` counts
  child entries with the same agent as a WLAN driver. `pci_children`
  counts child entries whose controller is another PCI I/O handle.
- `shared` counts other PCI functions with a driver, child or exclusive
  open by a WLAN agent holding one of those modes. Only equal agent
  handles count. Repeated opens on one peer count once. Incidental
  handle, get and test opens are excluded.
- `targets` identifies shared RP03, SMBus, xHCI, SATA and RP05 functions
  in bits 1 through 5 respectively. The difference between `shared`
  and the number of set bits counts peers outside the selected list.

A shared agent on either recovery path needs explicit dependency
review. Zero shared handles cannot exclude coordination between
different agents or private firmware. No handle is exported and no
disconnect is authorized. Continue to require an independent reset
path, exclusion of other owners, continuous DMA and interrupt
protection and completion of outstanding work.

### EFI agent result and variable hub enumeration · 24 December 2026

The unique session from `d69a1d1f7a7c6439` matched all four USB
logs on replay. The EFI helper closed 25 references. Both records
agreed with the pre-fence PCI sample. One WLAN driver entry matched
the agent on the sole child entry. That child was outside the PCI
I/O handle list. The same agent held no management open on any of
the other 24 PCI functions. This establishes a dependency on the
child before Limine. It cannot establish exclusive ownership after
boot services exit. CPU 0 reported 13 SMIs at all six observations
over 3,770,375 µs.

The photograph confirmed **USB DMA REFUSED**. Slot 4 failed the
descriptor read. Slot 5 on root port 8, hub slot 3, port 2 completed
enumeration as a mouse. Configuring its interrupt endpoint allocated
one ring and one buffer. The first plan visited all 65 issued pages.
The fixed 63-page condition then short-circuited submission checking.
The second plan visited zero pages. Hotplug ran and the submission,
event, idle, logger and controller ownership reports were absent.
Both terminal plans were zero. Stop preparation latched fault 2.
The screen's zero event and doorbell fields are initial zero
counts. No terminal MMIO or USB PCI write ran. The earlier WLAN
Command fence still ran. Preserve this incomplete return and the
original verifier failure. Ubuntu verified the boot default, fallback,
PCI recovery and all 504 prior workspace files.

For the private DMA trial only, after the native allocation is active,
leave recognized HID children of the internal `0a5c:4500` hub on
ports 1 and 2 (slots 4 and 5) addressed on endpoint zero. Do this
before Set Configuration and interrupt endpoint allocation. Record
each deferral in both logs. Keep the descriptor transfers, contexts,
control ring and buffer under the ordinary accounting checks. A
descriptor failure remains a failure. A boot with no responding HID
child cannot confirm the new branch on hardware. Require the unchanged
63 pages, 14 rings, quiet logger and independent terminal photograph.
The normal driver, VM input and directly connected topcase retain their
existing paths.

### Direct workspace diagnostic · 24 December 2026

The return from `beb5e97a8e42ed1c` matched one session and all four
files. Both optional HID descriptor reads failed on this boot. The
third child of the hub never acquired a slot. Slots 6 and 7 now held
the keyboard and card reader. Losing one pair of contexts, a control
ring and its buffer accounts for the four missing pages. All 59
issued pages were visited. The exact 63-page check refused before
the submission walk. Both live inspection and archive replay lacked
the same five dependent markers. The photo confirmed stop fault 2
with zero terminal USB register and PCI writes. The later hotplug
messages show removal and reattachment after the refusal. They cannot
establish what caused the earlier enumeration change.

Ubuntu recovered with the original PCI state, boot default and 508
unchanged workspace files. The helper again closed 25 references and
found one WLAN agent linked to a child outside the PCI list. The six
CPU 0 samples remained at 13 SMIs across 7,708,835 µs. The WLAN
Command fence ran. Remapping remained off at the observations.

For `pro112-eficlients` only, once the native DMA pool is active,
limit port power and reset writes and device discovery to root port
5 of the matched xHCI controller. The ordinary controller reset and
port status reads still cover the whole controller. Require one
direct high-speed `13fe:6700` storage device in slot 1. Skip tree
discovery, input and worker startup even if reservation fails. A VM
without the native pool retains ordinary USB discovery.

Require `pro112-logdisk: port=5 slot=1 ready=1` in both logs, four
commands, three endpoint rings and exactly 28 retained pages. These
are 21 controller pages, two contexts, the EP0 ring and buffer, two
bulk rings and one shared bulk buffer. All 128 pages stay pinned.
Require all 31 markers, a clean unmount, matching terminal photo
with 28 stable pages and the ordinary Ubuntu recovery checks.
Preserve the earlier 63-page replay profile separately. Do not
switch profiles based on a failed count.

A successful return can only establish bounded logger shutdown and
the observed PCI fence. The image remains unpublished. Exclusive
firmware release, hardware DMA and interrupt isolation, fresh read
and write drain completion and recovery independent of a stalled
module remain prerequisites for attachment. Do not disconnect the EFI
driver, grant DMA, release pages or run the wireless module here.

### Direct disk result and WLAN child inventory · 24 December 2026

The return from `196ebf210dabfff8` matched one session, all 31 markers,
all four snapshots and the seven-line photograph. The first offline
check treated the storage status line as another discovery. Both
lines refer to the same disk. Require the VID and PID at enumeration,
then one matching storage and device dump between the first plan and
graphics refusal. Reject a duplicate, a changed endpoint, a hub or a
second device. The original collection error and evidence are preserved.

One slot and three rings covered 28 issued pages. The driver counted
125 events before logging, including six port events, four commands,
five control transfers and 110 bulk completions. Logging added 7,675
bulk completions and no other events. The final 325 doorbells matched
325 additional completions, bringing the photographed totals to 8,000
doorbells and 8,125 events. The counters start at different boundaries.

Three terminal stores halted the controller and cleared EINT and IP.
IE was clear. Six checks spanned 50,977 µs. The one PCI Command write
changed 6 to 2. Six more checks spanned 56,544 µs with 28 stable pages,
128 pinned and zero released. All six CPU 0 SMI readings were 13.
Ubuntu recovered the original PCI state and boot default with all 512
prior files intact. Fourteen other bus masters remained enabled after
the USB fence. Translation was disabled at the samples. Neither drain
bit was set. No fresh drain, independent stall recovery, exclusive
firmware release or continuous DMA and interrupt isolation was observed.

#### Identifying the non-PCI child

The EFI helper again closed 25 PCI references. The WLAN driver and
its only child entry had the same agent. The child was outside the
PCI list. To check for indirect dependencies the next private image
compares the child's protocol list and open records before and after
closing our PCI references. It uses ProtocolsPerHandle and
OpenProtocolInformation without opening child interfaces. Require
one linked non-PCI child on the native route. Refuse duplicate
identifiers, more than 64 protocols, more than 128 entries for one
protocol or more than 256 entries overall. Compare each identifier,
protocol boundary and open record, including handles and open counts.
Never export firmware pointers.

The version 5 mirrored record is 240 bytes. The `pro112-efichild:`
row follows `pro112-efilinks:`. Bits 0 through 7 of `known` indicate
Device Path, Simple Network, Managed Network, Managed Network Service
Binding, Block I/O, Simple File System, Simple Text Input and Simple
Text Output. Unclassified protocols still contribute to every check.
`managing` counts driver, child and exclusive entries. `other` counts
those using an agent different from the WLAN child link. The target
mask identifies management agents also managing PCI I/O on WLAN,
RP03, SMBus, xHCI, SATA and RP05 in bits 0 through 5. Incidental
opens cannot establish those relationships.

Require an empty child row in both VM cases and the same complete
inventory in both native snapshots. Verify all 32 markers, the
direct-disk photo and Ubuntu recovery. A missing or changed child
invalidates the inventory. Even zero management entries cannot rule
out private firmware activity or authorize a disconnect, remapper
write, forced stall, memory reuse or attachment.

### EFI client rejection and failure diagnostics · 24 December 2026

Release `3f6d1e207e86abfc` produced two matching sessions. Both
had four intact files and 29 of 32 markers. In both snapshots of
each session, rejection 9 replaced the client, relationship and child
rows. Version 5 discarded the first collection error. The same
rejection covers inconsistent counts. The cause remains unknown.

Only the second session has a matching photograph. The controller
halted with EINT, IP and IE clear. Six checks over 50,974 µs and six
PCI checks over 56,490 µs passed. Command was 2, all 28 pages stayed
stable, all 128 stayed pinned and none were released. The last 325
completions match the change in the event count. EFI exit was observed
on CPU 0 with no SMI count change during the measured interval.
The return service verified the first Ubuntu boot. Another boot
preceded collection. Keep the USB result separate and reject the
ambiguous return even though the live PCI baseline matched again.

Version 6 mirrors 272 bytes. On failure preserve the stage, reason,
query status, one-based item index where applicable, known protocol
mask and counts. The observer enumerates identifiers before querying
each protocol's open records. It attempts to close every acquired
PCI reference even after a failure. Stages 1–4 cover PCI inventory,
clients, opens and relationships. Stages 5–6 and 11–12 cover child
lists and clients before and after observation. Stages 7–10 cover PCI
observation, cleanup and repeated PCI inventory and clients. Stage 13
compares child snapshots. See `Trace.failed` for reason codes. Query
status 65535 denotes an unclassified EFI result.

Replay `tools/pro112_eficlients.py --refused SESSION` for diagnostics
only. A consistent refusal still exits nonzero. Never infer an empty
child or accept a partial report. Success requires the additional
`pro112-efistage:` row in both snapshots, all 33 markers, a unique
session, matching terminal evidence and same-boot Ubuntu verification.
No result here establishes exclusive firmware ownership, continuous
DMA or interrupt isolation, completed read and write drains or a reset
independent of a stalled wireless module. Keep attachment disabled.

### Matched EFI comparison refusal · 24 December 2026

Release `d86541e5c3d2dc9b` produced one session. Live collection and
archived replay agreed on four files, a verified exit snapshot and
29 of 33 markers. Both logs recorded stage 13, reason 6, status 0,
18 protocols, class mask 11 and 25 opens and closes. The helper got
through both protocol queries and PCI cleanup. The protocol list
includes Device Path, Simple Network and Managed Network Service
Binding. The comparison encountered its own agent or a zero open
count. Version 6 stopped at the first such entry. It cannot establish
which condition fired or whether later entries matched.

The matching photograph showed 8,269 events and 8,144 doorbells.
The final 325 requests completed. Six samples over 50,967 µs showed
the halt with EINT, IP and IE clear. The one PCI write changed Command
from 6 to 2. Six checks over 56,457 µs left 28 stable pages, 128
pinned and zero released. CPU 0 showed SMI count 13, delta 0 at
3,609,212 µs. The first Ubuntu boot matched the return service, PCI
state, peer paths and boot default. All 524 earlier files survived.

Version 7 compares the entire list, protocol boundaries and each
client record before classification. A stable comparison with suspect
clients and valid modes yields stage 13, reason 23. The normal report
stays empty. Four `pro112-efigroup:` rows follow the fault in both
snapshots. The 416-byte mirrored record contains no handle values.

| Flags | Open count | Agent |
| --- | --- | --- |
| 0 | Positive | Other or absent |
| 1 | Zero | Other or absent |
| 2 | Positive | Observer |
| 3 | Zero | Observer |

Each group reports its entry count, first protocol ordinal (one-based),
known class mask, unclassified entry count, mode mask, absent agents,
management entries, management entries from the parent driver agent
and the mask of PCI functions managed by those agents. The class and
target bit assignments match the original child report. Empty groups
must be all zero. Use the refusal replay to check both copies. Changes,
invalid modes and missing management agents remain separate failures.
Never close another agent's references, treat a zero count as proof of
release or accept the groups in place of the 33 success markers.
Exclusive ownership, continuous isolation, outstanding DMA retirement
and a recovery path independent of the wireless device remain required.

### Entry-time WLAN clients · 24 December 2026

The physical run of `20827880330f31e7` reached stage 13, reason 23
in both logs. All 25 PCI references closed. The complete comparison
matched 18 protocols and 56 open records. Group 2 had two positive
GET_PROTOCOL entries with the observer image handle. Its class mask
3 and two entries place one on Device Path and one on Simple Network.
There were no zero counts. Group 0 contained 54 entries, including six
management entries. None of the six had the WLAN parent driver agent
or an agent managing one of the six selected PCI functions. The
original acquisition time and creator of the two references are unknown.

The one matched session passed 29 of 33 markers. Four archived files
and the exit snapshot verified. The photograph matched 8,318 events
and 8,193 doorbells. All 325 final requests completed. Six shutdown
samples over 50,974 µs showed a halt with EINT, IP and IE clear. Six
PCI checks over 56,460 µs confirmed Command 2, 28 stable pages, all
128 pinned and zero released. CPU 0 SMI count 13 was unchanged at
3,626,993 µs. The same Ubuntu boot verified the PCI baseline, peer
paths and boot default. All 528 prior workspace files were unchanged.

Version 8 takes an earlier sample, before opening Loaded Image or
PCI I/O. The observer locates at most 16 Simple Network handles and
queries Device Path and Simple Network open records without opening
either protocol. Bound the initial capture to 128 entries per protocol
and 512 overall. Retain only local handles. Match the actual WLAN
child by handle and compare both lists in order at all three points.
The two later snapshots still cover every child protocol.

An image-handle pair must consist of exactly one positive GET_PROTOCOL
entry per named protocol present from the first sample, or both must
be absent. Preserve all entries and open counts in the child totals.
Reject any new, changed, duplicate, zero, managing or additional
image-handle entry. The observer only closes PCI references it took.
It cannot infer the original creator or release inherited references.
Stage 14 identifies initial lookup failures with odd indices for
Device Path and even indices for Simple Network. Stage 15 checks the
WLAN child and its two lists. Reasons 24–26 distinguish a missing
handle or protocol, changed entries and invalid image references.

The mirrored record is 440 bytes. Require all 34 markers including
`pro112-efiorigin:` after the completion row in both logs. The
new row reports the number of network handles, the child match,
entry counts for both protocols and the two image-agent open counts.
Q35 must report no matched child. A successful inventory grants no
ownership, disconnect, remapper change, DMA, memory reuse or attachment.
Neither sampled quiet nor Ubuntu return proves independent recovery
from a stalled radio.

### WLAN management dependencies · 24 December 2026

The physical run of `ed856f90d3a6c690` matched one session, four
files, all 34 markers and a verified exit snapshot. The observer
identified one Simple Network handle. Device Path had 10 client
entries and Simple Network had eight. Each list already contained
one GET_PROTOCOL open with the image agent before the helper opened
Loaded Image. The two lists matched both later samples. Both references
remain outstanding. Their creator is unknown.

All 25 PCI references closed. The WLAN child had 18 protocols, 56
entries and 193 opens. Six management entries used agents different
from the parent driver, with no management matches on the six selected
PCI functions. The count does not establish six distinct agents.

The photograph matched 8,366 events and 8,241 doorbells. All 325
final requests completed. Six shutdown samples over 51,018 µs showed
a halted controller with EINT, IP and IE clear. Six PCI checks over
56,474 µs confirmed Command 2, 28 stable pages, 128 pinned and zero
released. CPU 0 SMI count remained 13 at 3,638,264 µs. Fourteen
other masters remained enabled. The service and collection matched
the first Ubuntu boot, PCI state, peer paths and boot default.
All 532 prior workspace files were intact.

Version 9 follows only BY_CHILD_CONTROLLER links from the linked
WLAN child. Number that handle 1. Assign the next ordinal at the
first occurrence of each target or management agent. Visit each
handle once per snapshot, including when several protocols name
the same child. Stop at 32 handles or 64 management records. Reject
missing child handles, self links, PCI children and the loaded
image's device. Never invoke a child interface. Compare the ordered
protocol lists, entry boundaries, handle identities, modes and open
counts again after PCI cleanup. Stages 16 and 17 identify capture
and comparison failures by node. Reason 27 protects the boot path.

Require 35 markers including `pro112-efitree:`, followed by the
declared number of contiguous `pro112-efiedge:` rows in both logs.
The summary counts all nodes, distinct managing agents, management
records, protocols and entries. Its class mask covers the full walk.
Each edge reports the source, one-based protocol slot, class bit
(zero for unclassified), mode, agent, parent agent match, child
ordinal (zero for non-child modes), selected PCI target mask, count
of all PCI functions managed by the agent and the open count.
Subtract the target population from the peer count to find sharing
outside the six named functions. The 1,488-byte mirrored record
contains no firmware pointers. Q35 must produce an empty walk.

This is a dependency inventory. It cannot exclude private firmware
coordination or prove driver release, DMA retirement, continuous
interrupt isolation or independent recovery. Keep any disconnect,
remapper changes, stall injection, memory reuse and attachment blocked.

### WLAN dependencies and firmware release rehearsal · 24 December 2026

**Physical return.** Release `76acc602bd055dfa` from `66bb31b26`
passed all 35 markers and four saved snapshots. The matched photo
recorded 8,422 events and 8,297 doorbells. Six checks over 50,997 µs
showed xHCI halted with EINT, IP and IE clear. The PCI fence took one
write. Six checks over 56,484 µs confirmed Command 2, 28 stable pages,
128 pinned and zero released. Both faults were zero. CPU 0 recorded
13 SMIs with zero change at 3,597,262 µs. All 325 final USB requests
completed. The first Ubuntu boot recovered PCI state, peers and the
boot default. All 536 earlier files survived.

Replay the matched archive offline with
`python3 -B tools/pro112_efi_dependencies.py RUN --payloads ARCHIVE --screen TRANSCRIPT`.
The tool rechecks the return and peer evidence before analyzing the
management records. Pair each child link with a driver on the same
handle, protocol slot and agent. Reject duplicate parents, cycles,
ambiguous opens or missing driver matches. This analysis accepts one
rooted tree. More general graphs need separate review.

The 19 handles spanned five levels of 1, 3, 7, 5 and 3 handles.
All 18 child records paired. The 21 driver records described 20
controller and agent pairs. Four of 11 agents managed more than one
controller. One managed six. Of the two direct agents, one managed
Simple Network with three child links. The other managed Device Path
and an unidentified protocol. Sixteen managed protocol slots overall
were unclassified. No agent matched a PCI manager across the 25
inventoried functions. Both pre-existing image references remained.
The graph does not reveal private firmware users or give permission
to close someone else's open.

**Disposable guests only.** Run `make vm-pro112-efi-release` with
QEMU, OVMF 4M, the e1000 EFI ROM, dosfstools and mtools. The
[EFI application](../../boot/pro112/release_vm.zig) has its own build
target outside every trial recipe. It checks for the hypervisor,
QEMU signature, scenario byte and exact six-function Q35 inventory.
The [supervisor](../../tools/pro112_efi_release_vm.py) creates a
temporary FAT volume, an AHCI disk and two unconnected e1000 NICs.
No host disks, host NICs or assigned devices enter the VM.

The unbound control performs no disconnect. A request naming the
disk driver on the network controller must leave the target manager,
three network handles and PCI state in place. Check actual opens
after [DisconnectController](https://uefi.org/specs/UEFI/2.10_A/07_Services_Boot_Services.html#efi-boot-services-disconnectcontroller)
because a success status alone cannot establish release.

With the correct driver, require disappearance of exactly one PCI
manager and all three target network interfaces. Compare the remaining
PCI clients and the peer's network handles, reread the disk marker and
check peer and disk Command. Release alone leaves Command **0x0007**
with bus mastering enabled. Only after confirming removal, open PCI
I/O exclusively, verify the new open and issue a single 16-bit write
to **0x0403** to clear bus mastering and mask INTx. Preserve the open
until the guest is destroyed.

| Deliberate CPU halt | Last guest observation | Host Command |
| --- | --- | --- |
| After release | Driver gone, peer and disk checked | 0x0007 |
| After fence | Exclusive open and fence readback checked | 0x0403 |
| Immediately after write | Release checked, no write result or readback | 0x0403 |

The supervisor requires a running VM with its CPU halted and IF clear
at two observations. It reads PCI identity and Command externally and
checks the exact QEMU configuration trace from the last pre-decision
samples through both observations. Reject missing reads, extra writes,
or a transient regrant even if the final value matches. The peer and
disk must retain Command 7. After 1.5 seconds without a new report,
kill that VM within the three-second limit. Require a fresh boot with
new firmware variables, both NICs managed again and the same disk
marker. Check the entire disk digest after every boot. The original
sequence used eight boots. The active DMA and firmware transmit cases
below each add eight more.

All eight boots passed under both KVM and TCG. The six external
stops took 1.516 to 1.532 seconds from the last observed report.
This measures the time to stop QEMU. Booting the fresh guest takes
additional time.

**Limits.** The Mac has a managed WLAN child and no equivalent e1000
PCI driver handoff. An EFI exclusive open still leaves incidental
references. Command readback cannot establish continuous DMA or
interrupt isolation, retirement of outstanding requests or completion
of both drains. Host termination of a VM cannot witness power removal
or full reset on this Mac. Keep the physical disconnect, remapper
changes, selector writes, DMA grant and forced stall blocked pending
[an independent recovery path](#evidence-needed-to-change-the-decision).

### Active EFI handoff in Q35

The [VM fixture](../../boot/pro112/active_vm.zig) at `7399c72e9`
extends the release rehearsal with two e1000 transmit rings, a cold
emulated VT-d unit and masked legacy INTx. Repeat both backends on a
KVM host with QEMU 10.2.1 and OVMF 4M.

```sh
make vm-pro112-efi-release
python3 -B tools/pro112_efi_release_vm.py build/pro112-efi-release/fixture.efi --tcg
```

The guest accepts an empty firmware ring at any valid equal head and
tail. OVMF sometimes left both at 1. Reject mismatched or out-of-range
indices. The fixture stops the firmware engines with callbacks excluded,
then assigns the NICs identical I/O addresses backed by disjoint pages.
Only AHCI has pass-through. All 14 pages remain pinned until VM stop.

| Scenario | Required observations before external stop |
| --- | --- |
| `write_blocked` | Read-only target ring. Head advances to 1 and masked IRQ10 remains pending. The descriptor lacks writeback despite zero reported VT-d fault status. Refuse before disconnect. |
| `half_drain` | Two target completions and one peer completion. Withdraw the target context. A completed invalidation with only one drain bit must stop before disconnect. |
| `gap_halt` | Both drain bits confirmed. After disconnect and exclusive open, submit a third target descriptor at Command 7 and halt silently. Require the denied read, no writeback, pending masked IRQ10 and three peer completions. |
| `contained` | Deny the same fetch before the fence. Clear the interrupt, issue the single Command write to 0x0403 and require the fourth peer completion. |

The [host observer](../../tools/pro112_efi_active.py) reads the two
rings' registers, all 14 pages, remapper status, fault record and
interrupt controllers twice. The descriptor completion bit is checked
separately from head advancement. Trace order places the peer transfers
on either side of the driver's release checks. Four denied word reads
must cover precisely the third descriptor before any fence write.
The gap halt shares the ordinary release message and has no dedicated
stall report. Each recovery uses fresh variables, the same machine
configuration and the unchanged SATA image.

**Limits.** This is a cooperative guest with known rings and masked
interrupt routes. The fixture queues its own work, retires it before
disconnect and challenges the revoked mapping afterward. It cannot
identify private firmware work on the Mac or establish that an
in-flight physical transfer drained. The interrupt observations cover
legacy INTx only. Guest termination leaves independent physical
recovery unverified.

### Accounting for firmware transmit buffers

The [Q35 firmware test](../../boot/pro112/snp_vm.zig) at `5cbde6ed0`
uses OVMF's existing Simple Network Protocol (SNP) instance and ring.
Run the same `vm-pro112-efi-release` target and TCG command above.
A one-port virtual hub has no external connection. The three target
handles must expose the same protocol pointer. Two handles submit
different 64-byte frames. The third polls GetStatus for returned buffers.
The fixture never reuses a buffer. It retains all three pages and stops
before disconnect in every case, including the matched control.

| Case | Record visible to the caller | Expected result |
| --- | --- | --- |
| `snp_missing` | Both submissions, only one return collected | Missing return |
| `snp_unknown` | One submission, both returns followed by an empty poll | Unknown address |
| `snp_split` | One submission, its matching return and an empty poll. The second alias collected the other return. | Locally balanced, incomplete against the producer log |
| `snp_matched` | Both submissions and both distinct returns followed by an empty poll | Accounted for within this fixture |

The [host check](../../tools/pro112_efi_snp.py) requires both frames in
order and no extra packet. It reads all three guest pages and samples
the ring twice. The last two descriptors must show completion, the
head must equal the tail and the firmware's two private copies must
match the frames. Neither copy may overlap the caller pages or ring.
The host also checks PCI Command 7, the exact configuration trace,
the external stop and a fresh boot on the unchanged disk.

During development a TCG guest returned a buffer on the first poll,
before the fixture submitted anything. The capture contained one
86-byte IPv6 frame from the virtual target. The guest refused. Moving
the callback priority change before connecting the NIC limited the
window for background traffic. Any pre-existing return still fails.
These observations cover this OVMF build only.

**Mac evidence.** Replay the verified management archive with

```sh
python3 -B tools/pro112_efi_dependencies.py RUN --payloads ARCHIVE --screen TRANSCRIPT --transmit
```

The [offline review](../../tools/pro112_efi_dependencies.py) at
`4a212c990` pairs the matched entry and exit records with the network
management tree. The earlier `ed856f90d3a6c690` inventory lacks this
tree. Use the verified PCI census for its Command observations.
The transmit report refuses that archive. On `76acc602bd055dfa`,
four of eight Simple Network
entries were management records. One other entry referenced the image
on arrival. The remaining three are counted together. Device Path had
one management entry, one image entry and eight others. An entry may
represent multiple opens. Agent identities for those other records
were not saved individually.

The three Managed Network branches contained 1, 1 and 16 handles,
including each branch root. This does not show which clients submitted
frames or whether those handles alias an interface. Eight endpoint
Transactions Pending samples were clear across four census phases.
The last Command 6 and first Command 0x0402 reports were 451 µs apart.
That interval measures the distance between reports. No WLAN transmit
history, returned buffers or fresh DMA drain are in the archive.
Do not poll an inherited queue to discover its owner. A poll can take
a return away from another caller. Keep the native hold in force.

### Passive Simple Network references

The previous child inventory recorded 193 opens across 56 entries on
18 protocols. Each entry accounts for at least one open. The three
remaining Simple Network entries could therefore account for as few
as three or as many as 140 opens by these totals alone. The combined
mode bits cover all 18 protocols. Neither the mode bits nor the three
Managed Network branches identify the three entries.

In the private client profile at `10766e6cd`, the helper uses the
already compared WLAN snapshots. It skips management entries and the
matched image entry. It adds no EFI calls and never polls the network
interface. Two 1,688-byte records fit in the same ACPI NVS page. A
seventeenth reference causes refusal before the helper publishes a
successful result.

The 36th marker `pro112-efirefs:` declares the record count and the
number of additional agents. Each numbered `pro112-efiref:` carries
the open count and mode (1 by handle, 2 get protocol, 4 test protocol).
Agent numbers reuse the management tree's numbering before assigning
new numbers in encounter order. Zero means no agent. A node number
identifies an agent in the WLAN tree. The controller field independently
records a node, zero for absent or 255 for outside the tree. The remaining
fields identify matches to the parent PCI agent, PCI functions managed
by this agent and a Device Path record on the WLAN child. All identities
are local to this boot. No firmware pointers are logged.

Require agreement between the two copies, the two logs and the declared
profile. Management, image and other entries must sum to the Simple
Network entry count. After the session photo and Ubuntu return match,
the preceding `--transmit` command includes `network_references` for
this profile. Older captures omit that field. A shared agent cannot
establish who submitted a frame, who owns an outstanding buffer or
whether work retired. Keep references open and the native hold in force.

### Physical Simple Network reference result

On 24 December 2026 the attended return of `4ca4267519748957`
from `10766e6cd` matched the session photograph, 36 markers in both
logs, four archived files and the verified exit snapshot. The helper
closed its 25 PCI references. The full earlier EFI inventory agreed
with the prior capture apart from the release and the new rows.
Of eight Simple Network records, four were management records and
one referenced the image on entry. All three remaining records used
GET_PROTOCOL with controller 1, the WLAN child.

| Agent in this boot | Opens | Handles managed by this agent | Protocol at the managed slot |
| --- | ---: | --- | --- |
| 5 | 4 | 4 | Managed Network |
| 6 | 2 | 5, 6, 8, 9, 10, 11 | Unclassified on each handle |
| 7 | 1 | 7 | Unclassified |

All eight managed handles in the table lie in the 16-handle branch
rooted at 4. Neither single-handle branch has a driver matching these
references. None of the three agents matched a PCI manager or an
agent on the root Device Path. The seven opens are reference counts.
The capture contains no record of which agents transmitted packets.

Reproduce the mapping with the verified archive and screen transcript.

```sh
python3 -B tools/pro112_efi_dependencies.py RUN --payloads ARCHIVE --screen TRANSCRIPT --reference-roles
```

The report follows the managed handles up to their branch roots. It
keeps each handle's protocol slot separate and leaves unknown classes
unlabelled. It refuses aggregate-only captures. Do not transfer agent
numbers between boots or assume every handle in a branch shared a queue.

The photograph showed xHCI halted, Command 2, six checks, 28 stable
pages and all 128 pages pinned. CPU 0 reported 13 SMIs with zero
observed delta. Ubuntu recovered with the original PCI state, clean
exFAT, unchanged default and no pending boot selection. All 540 prior
workspace files were preserved. These checks establish the diagnostic
return only. The last submission and complete return history remain
unknown. Do not close firmware references or take over the WLAN device.

### A late submission after an empty poll

The [OVMF fixture](../../boot/pro112/snp_vm.zig) at `a62009768`
adds two cases to `vm-pro112-efi-release`. Both use a private Q35
hub. One alias submits frame A. Another collects its buffer and then
observes an empty GetStatus result. The host checks the capture,
caller pages, completed descriptor and private copy before it lets
the guest continue. A different alias then submits frame B from a
separate page on the same protocol instance.

| Case | Caller action after B | Observed before driver removal |
| --- | --- | --- |
| `snp_late` | No further poll | A returned, B uncollected |
| `snp_collected` | Collect B and poll again | Both addresses returned, final poll empty |

The first run stopped at the second checkpoint because the old test
expected two distinct firmware copies. The two original transmissions
in that test were both queued before either return. Here OVMF reused
the private address after A's return. Both completed descriptors then
pointed at B's bytes. The [host check](../../tools/pro112_efi_snp.py)
now requires this exact reuse for the late cases, advancement by one
slot including wraparound, unchanged other descriptors and the right
packet at each checkpoint. The earlier cases still require disjoint
copies. Any unexpected frame or receipt stops the experiment.

In both cases the guest closes its own three protocol opens and calls
DisconnectController on the target driver. The manager and all three
target network handles disappear. Command stays 7. Peer and disk
checks pass. After removal the host checks the three retained caller
pages twice and never follows a former firmware ring pointer. The
focused KVM and TCG runs had identical 2,303-event PCI traces and
the same two frames in order. Only the caller records distinguish
the missing return in these observations. B was transmitted in both
cases. An uncollected buffer does not establish that DMA is active.

The [UEFI 2.10 SNP contract, §§24.1.5–6 and 24.1.12–13](https://uefi.org/specs/UEFI/2.10/24_Network_Protocols_SNP_PXE_BIS.html)
separates queue acceptance from completion. Reading a recycled address
consumes that status. An empty poll describes what can be collected
then. Reset empties queues and Shutdown can discard pending traffic.
Neither reconstructs earlier returns. The fixture does not assume
which operations a driver performs internally during removal.

**Implication for the Mac.** The seven GET_PROTOCOL opens identify
references only. The Mac capture has no evidence of a final submission
cutoff, no list of outstanding addresses and no complete return log.
The outstanding count is unknown. A future cooperative handoff would
need to stop every producer before its final reconciliation, account
for other consumers and retain each buffer until its own return. Even
that would leave independent reset, DMA and interrupt checks. Do not
poll, reset or disconnect the inherited Mac interface to fill this gap.

### Stopping cooperative transmitters in Q35

The [shared gate](../../boot/pro112/snp_gate.zig) at `03af79ea5`
belongs only to the single-CPU OVMF fixture. Run
`make vm-pro112-efi-release` and repeat with
`python3 -B tools/pro112_efi_release_vm.py build/pro112-efi-release/fixture.efi --tcg`.
The three handles share one Simple Network instance and one record of
accepted addresses. All caller pages remain allocated through VM teardown.

Reserve a distinct 64-byte range before each send. Sealing immediately
rejects new sends. If a call is still in EFI, collection must wait for
that call to publish its result. An uncertain result stops the attempt.
Use one consumer at a time and match returned addresses in any order
across handles. Require each address exactly once and a final empty
result. This bounded test refuses an early empty result. It cannot tell
whether another poll would have produced the missing address.

After sealing, try a third valid frame on each handle before collection
and again afterward. All six calls must fail at admission. At both
checkpoints the guest waits while the [host](../../tools/pro112_efi_snp.py)
checks the caller pages, exact frame capture, ring and private packet
copies. The host can veto removal independently of the caller.

| Case | Activity outside the gate | Caller result | Host observation | Removal |
| --- | --- | --- | --- | --- |
| `snp_guarded` | None | Both buffers returned and queue empty | Same two packets and unchanged ring | Yes |
| `snp_stolen` | Another consumer collects A | Only B returned | Same two packets and unchanged ring | Refused |
| `snp_outside` | Another sender submits B after sealing | Unknown B returned | Second packet and one new descriptor | Refused |
| `snp_hidden` | Another sender submits B and another consumer collects B | A returned and queue empty | Second packet and one new descriptor | Refused |

The clean case removes the target driver only after both checks pass.
The host verifies the retained pages twice after removal. Each refusal
halts before closing the three opens or removing the driver. The host
checks the live ring twice in those cases. The experiment measures one
interval with two known sends. It cannot block a client that never
uses the gate or exclude work after the last checkpoint.

#### What this changes for the Pro

The [UEFI event contract](https://uefi.org/specs/UEFI/2.10/07_Services_Boot_Services.html)
leaves driver cleanup to the drivers at ExitBootServices. The
[EDK II driver guide, §25.2.1](https://tianocore-docs.github.io/edk2-UefiDriverWritersGuide/draft/edk2-UefiDriverWritersGuide-draft.pdf#page=624)
describes stopping DMA in a network driver's exit handler. That guidance
does not tell us which handler ran on this Apple firmware. The per-buffer
record here tests one cooperative design. UEFI does not supply the OS
with this fixture's ledger.

Three verified Pro returns (`ed856f90d3a6c690`, `76acc602bd055dfa`,
`4ca4267519748957`) each showed eight Simple Network entries and a
successful boot services exit. The EFI and early kernel WLAN Command
samples both read `0x0006`. SrvrOS later read back `0x0402` after its
own fence. Bus mastering was permitted at the early samples. That
does not establish that any work was outstanding. No capture shows
the firmware's last submission or completion state.

The [Air driver](../../kernel/diagnostics/air_bcm4360.c) can attach on
its supported profiles. The [Pro owner](../../kernel/diagnostics/pro112_owner.c)
stops before the first hardware store. Its PCI, board and inherited error
state differ. SrvrOS needs a Pro-specific handoff and protection for the
other devices on the shared remapper. The platform question is which
observable firmware shutdown or independently verified reset can retire
prior work if its history is unavailable. Keep the hardware hold until
containment and recovery are established. Replaying more empty polls
cannot resolve those questions.

### Following the firmware ring through ExitBootServices

27 December 2026. Run `make vm-pro112-efi-release` on the same disposable
Q35 profile. The [exit cases](../../boot/pro112/exit_vm.zig) keep the
drivers connected. The [supervisor](../../tools/pro112_efi_exit.py)
observes both caller submissions on the one-port hub, the matching
private copies and whether the caller collected the second address.
The guest closes its own opens and restores callback delivery.

The first attempt expected two frames and intact descriptor bytes.
Instead, the old 256-byte ring contained `0xaf` throughout after exit.
Some runs also captured an extra IPv6 multicast listener report.
The test now waits up to 3,000 one-millisecond stalls for that firmware
send before exiting. Require the exact 86-byte report, a single ring
advance, its completed descriptor, the matching packet copy and
unchanged caller records. This happens even with both addresses
collected and an empty final poll. The caller cannot identify the
last firmware send from its own return records.

After successful exit, require cleared boot services and stop before
the first PCI write. The supervisor checks both NICs' RX and TX controls,
TX ring registers, interrupt masks, the old ring fill, caller pages,
VT-d registers and the reserved eight-page arena. It never follows
packet pointers from the former ring. The fill and report are specific
to this OVMF build. Either changing requires review.

All three PCI Command words still read 7. Fence both e1000s and AHCI
at `0x403` before considering a new root. The SATA requester stays
fenced through teardown. Require a clean initial remapper and a global
invalidation acknowledgement with both drain bits before publishing
the peer-only tables. Only the peer has mappings for its descriptor
and read-only packet pages. Keep INTx disabled.

| Case | Expected observation |
| --- | --- |
| `exit_held` | Caller did not collect B. Block the last firmware descriptor fetch between two completed peer transfers. |
| `exit_returned` | Caller collected B. Require the same late report, denial and peer progress. |
| `exit_partial` | Acknowledgement `0x12010000` lacks one drain bit. Stop before publishing a root or enabling any master. |
| `exit_stall` | Halt after one peer completion. The supervisor must find the target still fenced and no fault. |
| `exit_inherited` | Before exit the supervisor loads root and interrupt table pointers with translation off. Require unchanged pointers, GSTS `0x41000000`, all three fences and no drain, replacement or grant. |

For the denial, enable the emulated target's bus mastering only under
translation with no target context. Point it at the slot observed by
the host before exit. Require four denied DWORD reads from requester
`0x28` at the exact slot, a matching fault record, no fourth packet and
the target fenced again. Compare the full PCI and VT-d event sequence
from the last device checks through two halted samples, including both
peer writebacks in RAM. Stop each guest externally and start a fresh
guest with the same profile and unchanged disk image.

This probes a new fetch at a previously used address. It cannot account
for requests already beyond the remapper, prove an Apple firmware
shutdown, transfer ownership of existing tables or recover a physical
CPU stalled in MMIO. The Mac resembles the refusal case in its loaded
table status. Its capabilities, cache behavior and devices differ.
The [native admission checklist](#admission-checklist) still applies.

### Kernel DMA request ownership

25 December 2026. The [CPU0 broker](../../kernel/src/dma.c) now records
individual submissions. The [API](../../kernel/include/srvros/dma.h)
covers work published through `dma_submit`. It cannot count old EFI
transmits, raw doorbell writes or work started by another requester.
An empty domain starts with zero **known SrvrOS requests**. A provider
must establish ownership and prior drain independently before opening it.

1. Reserve one of 64 tickets per domain before the bounded publication
   callback runs with interrupts masked. Validate the original claim,
   mapping, direction and device-owned byte range. Reject overlap, pool
   space beyond the assigned extent and reuse of active tickets. Save
   the ticket with the hardware request before starting the engine.
2. Seal admission once. A callback already admitted can finish. Keep
   the mapping and handler alive until each verified poll or interrupt
   returns its ticket exactly once. CPU sync of a private buffer waits
   for all of its ranges. A coherent ring still needs its own descriptor
   ownership protocol. Uncertain publication or completion quarantines
   the claim and leaves its pages pinned.
3. Keep the fence through teardown. [MSI](../../kernel/src/arch/x86_64/msi.c)
   cannot be newly enabled on a sealed or drained domain. Quiescence
   requires zero tickets and the broker's bus-master grant returned.
   Route retirement additionally requires a drained domain and the
   matching VT-d invalidation. The broker refuses unmap or detach while
   the route is pinned.

Run `make test-dma-domain test-msi test-pci-claim test-ioapic` for the
[host cases](../../tools/test_dma_requests.c). They cover reverse-order
returns at capacity, sealing before and during publication, two owners
using the same IOVA, stale tickets after handle reuse, loss of a guard
and a provider reporting success with an outstanding request.

In `make test-vtd-kernel-q35`, both [EDU endpoints](../../kernel/diagnostics/vtd_q35_dma.inc)
use the broker for polled reads and remapped MSI writes. The exclusive
handoff seals while the last write is outstanding, rejects a late read
and services the write interrupt inside drain. SATA and USB keep their
translated pools and their own command accounting.

The `missing-receipt` case services the interrupt and drops just the
driver's ticket return. The engine and LAPIC are idle. Bus mastering
and MSI are disabled, but the kernel refuses drain and retains both
pages, route and claim. The peer completes a second transfer and MSI
at the same IOVAs. This exercises SrvrOS teardown after a lost return.
Apple firmware and the Pro STA path have not supplied such tickets.

### Isolated BCM4360 receive batch

25 December 2026. `make test-pro112-rx` builds a freestanding
[Pro transport](../../kernel/diagnostics/pro112_rx.c) and
[STA adapter](../../kernel/diagnostics/bcm4360_sta.c) together as
`build/pro112-rx/transport.o`. This is a relocatable object with external
driver and platform dependencies. It has no boot entry. Only the private
`SRVROS_PRO112_RX` build accepts the batch transport. Other builds reject
it and retain their existing board criteria. The Pro variant checks
the [Ubuntu query](../../tools/fixtures/pro112-ubuntu-sta.txt) for
106b:0134 rev 2420, core 42, PHY 11 rev 1 and radio 42069000. The
R11 shadow product 0112 cannot substitute for the query.

**Ownership.** The caller supplies the existing fenced card and RP03
claim in requester-first order, an existing GSI 18 hold and a trusted
[DMA provider](../../kernel/include/srvros/dma.h). The adapter binds
their original handles and generations. A second hold joins the first
owner's observed route. Wi-Fi uses polling with INTx disabled and MSI
off. It never sets the shared vector, masks the line or issues an EOI.
A pending level delivery delays release of the Wi-Fi hold. The original
owner still controls its own hold after Wi-Fi releases its reference.

**DMA exposure.** A single D11 producer update covers two ranges.
The driver checks the original STA descriptors, then builds a separate
descriptor page. The new addresses refer to 256 private 2 KiB slots.
No mapping of the STA heap, original packet buffers or TX rings is
requested. The [host test](../../tools/test_pro112_rx.c) walks the
generated four-level legacy VT-d image and checks both boundaries,
every packet page and the absence of a remappable interrupt entry.

| Region | Device address | Device access |
| --- | --- | --- |
| 256 descriptors | Aligned RX ring base from the checked D11 queue | Read only, 4 KiB |
| 256 packet slots | 0x04000000 through 0x0407ffff | Write only, 512 KiB |

Both ranges receive tickets before the one producer write. Admission
closes inside the second publication callback. There is no refill.
A stop must clear bus mastering, confirm the reader stopped and get
independent drain confirmation from the platform before returning either
ticket. A short batch still requires retiring the unconsumed slots.
After CPU sync, copy at most eight completed samples for the existing
STA checks and scrub the packet pages before unmap. The first failed
return, sync or unmap prevents further teardown.

**Tests and limits.** The [STA harness](../../tools/test_pro112_rx_sta.c)
calls the production posting and stop functions on synthetic PCI, D11
and I/O APIC registers. In the live shared-line case the peer's handler
and post-EOI callback ran twice. Vector 41 and logical IRQ 9 belong to
that fixture. The physical shared input is GSI 18. At `c5eccc465` a route
change observed during polling left Command at 0x0406. SrvrOS kept the
claim, input hold and all 129 pinned pages. Quarantine alone cannot stop
a bus master. The supervisor below now handles this failure.

The real owner must establish firmware retirement and continuous
isolation on the include-all unit, protect peers, verify the PCIe
address produced by D11's high word 0x80000000 and establish recovery
if the host stalls. The test provider builds unpublished tables in RAM.
No radio, vendor attachment, physical table installation or over-the-air
receive has been tested by these cases. The existing stop-before-store
diagnostic remains unchanged.

### Supervised STA attachment in host memory

26 December 2026. The [host session tests](../testing.md#pro-bcm4360-sta-session-recovery)
enter the separate Pro receive build through `sta_prepare`. The vendor
functions and the D11 hardware are simulated. The STA adapter allocates
and validates its own rings and packets through the normal OSL hooks.
The test fills only the translated packet buffers. The original STA
buffers stay empty. The receive adapter must return both broker tickets
and verify closure before copying any samples.

The outer PCI reservation covers the card and RP03 before entry to
`wlc_attach` and after DMA detach. A single DMA domain can attach once
under this reservation. While the pin is active, another domain cannot
attach, the original cannot reopen and the group cannot be released.
CPU0 checks its recovery deadline before granting bus mastering and
again before publishing the receive queue.

The adapter records entry to and return from driver detach separately.
Clean refusal before a DMA grant can finish normally. A timed-out call,
outstanding shutdown work, missing detach return or resource imbalance
retains the PCI pair and shared input hold. On an active interruption
the independent stop paths handle the outstanding batch without calling
the interrupted driver again. After a clean detach the owner calls
`pro112_rx_release_input`. Pending delivery still delays release until
the peer has finished service and its completion callback.

The physical stop-before-store owner and attach-only replay remain
separate. The fixture establishes no real vendor startup, calibration,
radio operation, scan, association or traffic result.

### Recorded STA access sequences

26 December 2026. The [integrated host fixture](../../tools/test_pro112_sta_trace.inc)
called the STA adapter's PCI and register functions during `wlc_attach`,
`GET_REVINFO` and `wlc_detach`. The request sources were earlier hosted
STA runs. The Ubuntu, warm and cold readiness logs are identical, with
two copies of the same requests in each. They omit PCI reads and carry
zero placeholders for register reads. The clock and resource traces
include read replies from their respective models. Their first PCI read
matches the adapter's own initial window read.

| Source | Attach BAR reads / writes | D11 probe range | Detach reads | Vendor requests per run |
| --- | ---: | ---: | ---: | ---: |
| Readiness | 587 / 230 | 677–738 | 3 | 951 |
| Clock and resource, each | 577 / 225 | 662–723 | 3 | 969 |

All three streams agree on the 131 PCI write requests. The adapter now
reports PCI bus 2 for the Pro receive build. The Air still reports 3.
The host models +0x80 and +0x70 separately. The six legacy +0xac
requests change only the virtual wrapper. The unchanged +0xd4 request
does nothing. The owner keeps its original D11 windows and Command
0x0402 throughout these phases. The freestanding Pro receive build
refuses these vendor PCI calls and attachment, query and detach register
accesses. Only the host fixture can provide the scripted replies.

After PCI request 127 the [D11 checker](../../tools/pro112_query.h)
matched 42 reads and 17 writes, with three wrapper reads interleaved.
The adapter rechecked the owner before and after each request. The
fixture compared the complete 32 KiB aperture before and after each
phase. All eight runs completed. In 2,889 additional runs each altered
request stopped the session at the first mismatch. Early refusal
prevented DMA. Interrupted detach retained the PCI pair after DMA
retirement. A valid shared interrupt route continued to serve the peer.
Restoring a changed route's bits left both hold tokens invalid.

The simulated caller issued the recorded requests. Startup, the five
receive-fixture rings, eight frames and shutdown between query and
detach remain synthetic. These runs cannot establish the vendor's
startup order, physical clock responses or safe hardware writes.

### Vendor radio startup in host memory

26 December 2026. The [private startup test](../testing.md#pro-sta-startup-through-the-first-receive-producer)
links the pinned local STA object to the supervised Pro receive fixture.
The object itself called the OSL functions. The clock and resource reply
traces each matched all 966 vendor requests up through `GET_REVINFO`.
The separate verified EROM capture supplied 76 words for the 87 reads
redacted from each trace. The three archived detach reads were excluded.
The driver reached the Ubuntu revision, two bands and 20 valid channels.

The [startup model](../../tools/test_pro112_sta_start.inc) starts with
zeroed RAM banks after the revision query. It echoes stores within the
selected bank. This choice does not predict physical reset state,
indirect register behavior or firmware execution. The owner retains its
D11 selectors and Command 0x0402. All startup PCI requests stay virtual.
In particular, request 54 read a synthetic zero at PCI +0x94, request 55
offered 0x200 there, and requests 76–78 read, offered and reread the same
+0xb4 value. None of these writes is authorized on the Mac.

| D11 +0x1e0 after requesting bit 1 | Clock reads | Startup requests through RX0 +0x224 | Modeled delay including attach |
| --- | ---: | ---: | ---: |
| Return bit 17 set | 4 | 13,287 | 33,062 µs |
| Withhold bit 17 | 4,004 | 17,287 | 73,062 µs |

The vendor continued after both unacknowledged clock polls. Both runs
requested the same first producer update. Consequently, reaching the
producer does not establish clock readiness. The comparison binds each
mode's access order, primary and wrapper windows, widths, values, active
map count and delay counter via SHA-256. No firmware contents or EROM
words are included in the repository.

Of ten coherent allocations, four had been freed by the query. At the
first request the adapter checked six live allocations and four distinct
empty TX heads. During reset STA issued 18 queue operations. During init
it issued 29 more. TX0 received its base before enable, TX1–3 after
enable. STA wrote the RX base pair and control, mapped 256 receive
buffers of 2,048 bytes and requested a 4,096-byte producer advance.
The guard checked all 256 descriptors and held that write. The initial
queue pointer and idle status came from the device model. No prior STA
store initialized that pointer.

The duplicate final mapping failed descriptor validation. Loss of GSI
18 before the producer stopped the call before the hold. The separate
public no-idle case verified that a held producer with zero status still
fails the pre-DMA gate. All private cases ended in quarantine, including
the intended stop inside `wlc_init`. The tests establish no completed
`wlc_up`, teardown, physical DMA, RF activity, association or transfer.

### Checking the vendor initialization and up returns

26 December 2026. The [private host runner](../testing.md#pro-sta-startup-through-the-first-receive-producer)
now has a separate continuation model. The original producer-only
cases still use the unmodified archive. In the continuation the object
returned from `wlc_init` at startup request 30,163 and `wlc_up` returned
zero at 30,226. STA had requested the first producer advance at 13,287.
No additional queue access or PCI transaction followed that request.
The harness deliberately interrupted the session before `GET_RADIO`.
It checked quarantine, retained ownership and refusal of a second attempt.
The host result covers neither successful detach nor physical radio power.

**Additional model assumptions.** Returning zero for fixed PLL data
+0x3664 caused an arithmetic fault in the exploratory process. The
continuation uses the earlier ChipCommon policy's hypothetical PLL
words 0xc31 and 0x100e for selectors 2 and 3. With data unavailable
the negative case stops at request 13,306 before supplying a word.

The flat PHY model subsequently faulted inside vendor initialization.
The fixture now separates the radio and PHY indirect registers after
the producer hold. The old artificial reply for PHY +0x00b was
0x1234 XOR 0x00b. The 0x123f reply led to seven groups of register
requests and a host fault even with indexed storage. Only the extended
fixture changes this one reply to 0x123b. The archived bytes are
unchanged. This experiment provides no measurement of PHY +0x00b
or the two PLL words on this card.

**Unresolved PHY write.** The first sanitizer comparison disagreed with
the normal transcript. Comparing requests exposed one variable 16-bit
write at startup request 21,230, D11 +0x3fe with PHY selector 0x11.
Five complete transcript variants were observed. The runner pins
each digest including the actual data word. The indexed model checks
that the next access to this location is a write at 21,501. A separate
test denies the earlier write and verifies an immediate stop. The
physical effect of the variable word remains unknown. Keep that write
out of native operation.

**Independent owner checks.** The Pro adapter records both vendor returns
separately from accepting startup. The first held producer and both
returns must preserve all 256 packet addresses in order, the live RX
allocation, four distinct empty TX heads and the initial queue pointers.
The adapter blocks additional queue stores, ring changes and mapping
changes while held. The receive owner checks the pinned PCI pair, D11
selectors, GSI 18 claims and all idle banks. It reads D11 +0x1e0
directly before and after observing the queues. The two clock words
must agree with bit 17 set. The vendor cleared request bit 1 at 30,190.
A vendor-visible success with bit 17 absent from the owner aperture
was refused. The simulated owner status is an independent fixture
input. The physical clock transition remains unverified.

The integrated receive path rechecks these hardware conditions before
opening the DMA domain, enabling bus mastering and publishing. Losing
the clock at either of the last two gates in the public fixture left the
producer unchanged, invoked supervised containment and retained all 129
DMA pages. The private continuation never reached either grant.

### Checking radio power and channel before receive

26 December 2026. The [private runner](../testing.md#pro-sta-startup-through-the-first-receive-producer)
continues from the same 30,226-request startup transcript. The local
vendor object reported two bands and 20 valid channels. The adapter
selected listed channel 161 and disabled minimum power consumption.
After the up return the only additional vendor bus operations were two
32-bit reads of D11 MAC control at +0x120 with the original D11 window
and wrapper. Both read 0x40020403. The fixture checks each operation,
its position and the reply separately from the pinned startup digest.

| Request | Vendor result in the host model | Required before continuing |
| --- | --- | --- |
| 30,227, `GET_RADIO` (37) | Success, disable flags 0 | Complete word, no flags, stable MAC and held queues |
| 30,228, `GET_CHANNEL` (29) | Success, hardware 161, target 161, scan 0 | Listed non-DFS hardware channel, matching target and requested channel, no scan |

The Pro adapter initializes every reply word to all ones to catch a
missing field, including an unwritten scan channel. A failed band,
channel list, tune or power-policy call also prevents startup. When
161 is absent the adapter leaves tuning alone and still requires the
reported default to pass the board list and local channel policy.

The owner model supplies its own MAC control input of 0x40020403.
The adapter checks the clock, queue identities, ordered RX buffers
and PCI and GSI ownership across both queries and the listen callback.
Only the beacon filter bit changes, to 0x40120403. Gate 4 requires
readback and another ownership check. The private runner restored
0x40020403 and interrupted the session before `post_receive`. The
producer remained 0x9000 with 256 mappings held, no TX mappings,
bus mastering off and no translated DMA pages. The interrupted PCI
pair remained quarantined. A valid SMBus peer could still use GSI 18.

The public fixture exercises the later DMA path with synthetic replies.
The owner requires the accepted radio and channel state, stable filtered
MAC and idle queues before opening the domain, enabling bus mastering
and publishing. A changed radio result at grant or changed MAC before
publication left the producer untouched and retained 129 pinned pages
for supervised containment.

**Evidence limits.** The continuation still uses the modeled PHY and
PLL inputs described above. Neither the MAC words nor the vendor's
channel and radio replies establish physical RF state. This run did
not exercise vendor teardown, physical DMA, beacon reception or
association.

### Supervised vendor receive and shutdown

26 December 2026. The [private STA runner](../testing.md#pro-sta-startup-through-the-first-receive-producer)
now has a supervised continuation from the final gate. It uses the
original vendor allocations and the Pro transport's existing PCI
claim, DMA broker, simulated CPU1 watch and shared GSI 18 peer. The
provider checked a read-only descriptor page at IOVA 0x1019000 and
128 write-only data pages starting at 0x4000000. None of the 256
original packet addresses was mapped. The modeled PCI Command changed
from 0x0402 to 0x0406 only after the watch was armed. The single
producer store advanced the held pointer from 0x9000 to 0x101a000.

| Check | Eight synthetic completions | Empty batch |
| --- | --- | --- |
| Stopped RX reader | 0x9080 | 0x9000 |
| Sample lengths checked after fencing | 8 | 0 |
| Transport mappings retired | 2 | 2 |
| Original STA packet mappings returned | 256 | 256 |
| Coherent allocations freed, including four during attach | 10 of 10 | 10 of 10 |
| Outstanding allocations, packets, timers and pending callbacks | 0 | 0 |
| Driver detached | Yes | Yes |
| Receive result | Success | No reception |

**Transport shutdown.** The simulated reader reports idle until the
fixture observes the disable request. The owner requires a stopped reader,
an aligned position between the sampled count and the posted limit,
and no RX error. It rechecks the position after platform drain. Both
tickets must be returned and the watch must acknowledge closure
before the CPU reads the translated buffers. The provider checks
the data pages were scrubbed and translations revoked before release.
The adapter restores the beacon filter before entering vendor shutdown.

**Vendor shutdown.** The first continuation exposed a nested
`wl_reset` during `wlc_down`. The Pro adapter now preserves step 12
through this reset. It permits only TX suspend and disable, and an
RX0 disable, in the queue banks. New mappings, allocations of DMA
rings and producer stores remain blocked. In an exploratory run with
all four TX engines stuck at idle, the vendor polled each repeatedly
and still returned success. The successful model explicitly supplies
the disabled status for each engine. The owner checks the original
bases, pointers, stopped states and other banks before accepting
each unmap. An idle TX engine cannot satisfy this check.

The successful shutdown used 148 register operations, all in the
D11 aperture. After read 109 at +0x230 and before operation 110,
the vendor returned all 256 original RX mappings in posting order.
The adapter checks address, size, direction and remaining count.
Detach requires a clean down return with no live packets or mappings.
The final three reads at +0x3064, +0x3068 and +0x308c match the
archived detach offsets. The runner pins a complete shutdown and
detach digest for each batch. It checks six remaining ring frees
and zero outstanding allocations before releasing the PCI pair.
The peer completes pending GSI 18 service before Wi-Fi drops its hold.

**Failure boundaries.** Watch expiry, a reader still idle after
1,000 stop polls or an out-of-range reader left all 129 DMA pages
pinned. No vendor teardown ran. A stuck fourth TX engine still
reported idle after 1,000 extra polls. The owner refused the first
STA unmap even though the transport had safely retired. Separate
runs lost GSI 18 during reclamation or detach and interrupted each
of the 151 teardown requests in turn. All retained the PCI pair and
refused reuse. The portable cases also interrupt reclamation with
one packet left and exercise out-of-order unmap and a missing free.

**Limits.** The unmodified vendor object ran against host memory.
The fixture supplies lengths in translated slots, queue status and
watch steps. It does not prove RF reception, a physical D11 address
translation, an independent CPU deadline or safe native reset. The
earlier PLL, PHY, PCI mask and firmware ownership questions remain
open. No boot path was enabled.

### D11 client addresses and predicted PCIe requests

26 December 2026. For the tested 32-bit DMA profile the predicted
PCIe address is the complete low word. The D11 high word must be
0x80000000 and the address-extension field must be zero. This is a
prediction about the **device address before VT-d translation**.
Only the remapping tables select the host physical page.

**Independent Pro observations.** The [archive check](../../tools/pro112_d11_dma.py)
revalidated the two EROM passes in session `0006631406834d34-00`
and the separate D11 wrapper samples in `00066329f3017f70-00`.
The PCIe Gen2 component (0x83c, revision 1) describes a slave region
on port 1 starting at 2^63 with size 2^63. No other decoded region
intersects that upper half. The default responder's last range ends
exactly at the start of this window. Both D11 revision 42 wrapper
samples returned IOST 0x1008 at +0x500 with reset asserted. This
identifies the target core and DMA64 capability. The EROM range alone
cannot determine which address bits reach the host.

**Driver comparison.** Linux [BCMA](https://github.com/torvalds/linux/blob/v6.12/drivers/bcma/core.c#L131-L147)
uses [IOST bit 12](https://github.com/torvalds/linux/blob/v6.12/include/linux/bcma/bcma_regs.h#L32-L36)
to select the PCI client's [DMA64 translation](https://github.com/torvalds/linux/blob/v6.12/include/linux/bcma/bcma.h#L461-L464).
The [brcmsmac offsets](https://github.com/torvalds/linux/blob/v6.12/drivers/net/wireless/broadcom/brcm80211/brcmsmac/dma.c#L561-L576)
apply to both [packet descriptors](https://github.com/torvalds/linux/blob/v6.12/drivers/net/wireless/broadcom/brcm80211/brcmsmac/dma.c#L661-L682)
and [ring bases](https://github.com/torvalds/linux/blob/v6.12/drivers/net/wireless/broadcom/brcm80211/brcmsmac/dma.c#L725-L738).
FreeBSD's [Gen2 WLAN table](https://github.com/freebsd/freebsd-src/blob/releng/14.3/sys/dev/bhnd/bhndb/bhndb_pci_hwdata.c#L629-L635)
and [Gen2 constants](https://github.com/freebsd/freebsd-src/blob/releng/14.3/sys/dev/bhnd/cores/pcie2/bhnd_pcie2_reg.h#L26-L30)
place the client base at 0x8000000000000000 with selector mask
0xc000000000000000. The [host model](../../tools/pro112_d11_address.h)
checks that selector before subtracting the base. It rejects any
remaining upper bits, extension bits 17:16, zero lengths or spans
crossing 4 GiB. It makes no prediction for other modes.

| Hosted operation | D11 high | D11 low | Predicted PCIe byte range | Device permission |
| --- | --- | --- | --- | --- |
| Fetch RX descriptors | 0x80000000 | 0x01019000 | 0x01019000–0x01019fff | Read |
| Write slot 0 | 0x80000000 | 0x04000000 | 0x04000000–0x040007ff | Write |
| Write slot 255 | 0x80000000 | 0x0407f800 | 0x0407f800–0x0407ffff | Write |

**Checks against other interpretations.** The pinned vendor object
produced this high word at five simulated pool placements. The RX
base moved from 0x01019000 to 0x41019000, 0x81019000, 0xc1019000
and 0xfff09000. Each run preserved both top bits of the low word
in the five queue bases and 256 original packet addresses. These
moves stop before DMA. The supervised run uses a separate descriptor
page and replaces the original packet addresses with private slots.

The old test walker used only the four page indexes. It could silently
discard bit 63 and make a literal D11 address appear to work. The
[updated fixture](../../tools/test_pro112_rx.c) rejects addresses at or
above 2^48 before indexing, checks the requester context and walks the
predicted IOVA. It follows the ring and each slot through the generated
tables instead of supplying a physical pointer to the simulated device.
A separate matrix varies ring and packet bits 31:30 independently and
checks that alternative aliases remain unmapped. Read/write reversal,
page crossing and access after revocation must fail.

**Physical evidence still required.** Ubuntu exposed only 02:00.0 in
its DMA-FQ group on dmar1, with both DMA masks at 32 bits. The PCI
device was bound to `bcma-pci-bridge` and the D11 child had no bound
driver. Those observations supply no transaction address. The
[Air7,1 record](macbookair7-1.md#built-in-bcm4360-initialization-reception-and-shutdown)
reports real beacon reception on the same chip and D11 revisions
with a different Apple board. It cannot establish this Pro's DMA route.

To verify the prediction on this unit, correlate one live mapping
epoch with independently observed PCIe requests from 02:00.0. Match
the D11 ring pair and a descriptor pair to the descriptor read and
packet write addresses, directions and extents. Use separate pages
and distinguish the IOVAs from their physical backing. A logged DMA
allocation, table construction, or completion counter alone cannot
supply that evidence. No Pro firmware, DMA or boot gate changes here.

### Laptop-only observation of PCIe DMA

26 December 2026. The [passive audit](../../tools/pro112_pcie_observe.py)
found **no outbound BCM4360 request address**. The Mac has no external
bus recorder. Neither source below can exclude traffic outside the
recorded observations.

* The 141 retained Ubuntu kernel boots each identified this model,
  board, RP03, WLAN endpoint, group 12 and dmar1. No candidate TLP
  or DMA fault lines were returned. At both current checks 02:00.0
  was alone in a DMA-FQ group with the BCMA bridge bound and no D11
  driver. The script reads sysfs attributes and the local kernel
  journal. It neither samples live fault registers nor changes drivers.
* Six earlier SrvrOS sessions retained stable endpoint AER headers.
  Fenced pairs in all six and pre-Limine pairs in four gave the same
  decode. The ten checkpoints may all refer to one old error.
  `40000001 00000003 a060043c 00000000` describes a memory write from
  00:00.0 to the first two bytes at BAR0+0x43c. A requester of
  02:00.0 is required for the WLAN observation.

| Release | Rechecked session suffixes | Paired checkpoints |
| --- | --- | --- |
| d4820ad610024399 | 0006632af25a487c-00, 0006632bb040e970-00 | 2 |
| 53e79b39ab4daa8f | 0006632bd811dcda-00, 0006632bfba76d62-00 | 4 |
| 6e16d02b5a964d92 | 0006632cf2c665c7-00, 0006632cd70f03a5-00 | 4 |

**What the remapper can observe.** The Pro's dmar1 at 0xfed91000
reports CAP 0x00d2008020660462. Its [register count and offset](https://github.com/torvalds/linux/blob/v6.12/drivers/iommu/intel/iommu.h#L161-L169)
give one 16-byte primary fault record at +0x200. Linux decodes
[requester, direction, reason and page](https://github.com/torvalds/linux/blob/v6.12/drivers/iommu/intel/iommu.h#L323-L331)
and [rate limits reports](https://github.com/torvalds/linux/blob/v6.12/drivers/iommu/intel/dmar.c#L1826-L1886).
The address lacks the low 12 bits. There is no positive receipt for
a successful transfer in this record. For instance, slots 254 and
255 both land on page 0x0407f000.

The [read-only sampler](../../kernel/diagnostics/vtd_fault_page.h)
runs in host tests and the disposable Q35 diagnostic only. It checks
CAP before selecting the offset, brackets two record copies with
fault status and preserves all 52 page bits. A clean baseline requires
no pending status or valid record. It accepts only ordinary non-PASID
records for missing context or direction-consistent permission denial.
It never clears a fault. A foreign source, changed high address,
overflow, lost observation or stale valid record cannot confirm a
predicted request. A clean interval needs separate ownership of the
unit and the fault consumer.

In two independent Q35 boots the supervisor invalidated a previously
working requester while its next transfer was pending. The [host
trace](../../tools/vtd_q35_trace.py) verified distinct physical backing
for two devices using identical IOVAs, the invalidation sequence, both
blocked accesses and continued service of the peer. The guest observed
one record per boot. Q35 uses requester 00:06.0 and offset +0x220.

| EDU operation | QEMU fault events | Guest page | Reason |
| --- | --- | --- | --- |
| Read | 0xc1019008, 0xc101900c | 0xc1019000 | 2 |
| Write | 0x00401008, 0x0040100c | 0x00401000 | 2 |

**Distinguishing the two halves.** The [host placement test](../../tools/test_pro112_rx.c)
uses the same read-only descriptor page and write-only packet pages
in two separate runs. A permutation of all 256 descriptor targets moves
the first four writes from slots 0, 64, 128 and 192 to slots 1, 65,
129 and 193. This changes only the half of each page used for the
four writes. After revocation the CPU checks the original descriptor
image and every byte in the 512 KiB backing, independently of the
simulated device's address calculation. It rejects a mismatched count,
swapped halves, changed prefix, overrun, sibling write or distant change.
All 16 input address combinations ran both placements. The payloads
and completion counts here are synthetic.

The [supervised batch check](#checking-receive-memory-after-the-reader-stops)
below takes the first step toward observing effective addresses on
the laptop. Only the simulation can predict every payload byte.
A page fault is a stop condition.
Keep the record, pins and quarantine. Never use a fault to grant another
page or retry. Successful, placement-dependent writes could distinguish
the effective destination and support a descriptor-fetch inference.
They still cannot reconstruct exact TLPs. Firmware release, remapper
and peer ownership and recovery remain prerequisites for native DMA.

### Checking receive memory after the reader stops

26 December 2026. The [Pro owner](../../kernel/diagnostics/pro112_rx.c)
now compares the actual contents of the DMA allocation against a known
starting image. This ran with the simulated PCI device in host memory.
The physical BCM4360 still has no SrvrOS DMA grant.

**Before publication.** The owner fills each 2 KiB slot while it still
has CPU access. The first 40 bytes are zero, including the two-byte
little-endian length. This offset comes from the admitted RX control
word 0x036c0851. The remaining bytes have a nonzero pattern derived
from slot and position. A zero-filled packet is observable. The
read-only descriptor image still points exclusively at the 256 private
slots. No new pages, device rights or producer writes are needed.

**After shutdown.** Check the stopped reader before and after platform
drain. Return both tickets, confirm watch closure and synchronize both
allocations for the CPU. Check ownership and the stopped position around
the memory inspection. Compare all four words of every descriptor and
every byte of every slot. Reject an invalid sampled position, a rewind,
a length outside 1–2008, a claimed slot with no observable payload
change, any change past the declared end or any change to an unused
slot. Keep all 129 pages pinned on these failures and refuse STA
reclamation and detach. An invalid poll that rewinds to the initial
index must remain a failure even if shutdown advances the reader again.

Only the sampled prefix, bounded to eight frames, reaches the parser.
The owner clears each copied sample's unused tail and scrubs the
entire private packet allocation before release. After retirement it
retains counts of sampled slots, additional slots at stop and bytes
different from the starting image. Subsequent STA shutdown checks
compare the two reader positions with those counts.

| Hosted vendor case | Last poll | Additional at stop | Changed bytes | Stopped reader | Parsed samples |
| --- | ---: | ---: | ---: | --- | ---: |
| Empty | 0 | 0 | 0 | 0x9000 | 0 |
| Arrival during stop only | 0 | 1 | 9 | 0x9010 | 0 |
| Ordinary batch | 8 | 0 | 72 | 0x9080 | 8 |
| One additional slot | 8 | 1 | 81 | 0x9090 | 8 |
| Entire posted range | 8 | 248 | 2304 | 0xa000 | 8 |

Each synthetic packet changed one length byte and eight payload bytes.
The [vendor replay](../../tools/pro112_sta_start.py) pins five shutdown
transcripts. Each clean case retired both transport mappings, returned
all 256 original mappings and detached. Missing payloads, writes to an
unused slot or beyond a declared length, missing ninth or late data,
and a changed descriptor all prevented teardown. The portable fixture
also exercises a sibling slot, data and reader changes at CPU sync,
a poll rewind and a changed completion count during vendor shutdown.

**Limits.** Late means the reader advanced between observations. The
check cannot timestamp a particular store. Writes that reproduce the
initial bytes are invisible. A payload identical to its initial pattern
or real alignment padding that changes the guard will be refused.
This strict diagnostic does not establish every byte was written,
frame validity, over-the-air reception or the PCIe address emitted.
The linear cases above keep the original private packet order.

### Varying packet placement through supervised shutdown

26 December 2026. The [host fixture](../../tools/test_pro112_placement.inc)
now varies which page and half-page each private RX descriptor selects.
A second control moves physical backing while keeping device addresses
fixed. These controls exist only in the host test build. The freestanding
[transport](../../kernel/diagnostics/pro112_rx.c) retains linear slots.
The device model still uses the D11 address prediction and the VT-d
walk. No PCIe transaction on the Mac was captured.

**Four layouts.** Keep the read-only descriptor page at simulated
physical 0x100000. The 128 write-only packet pages always start at
IOVA 0x04000000. The first eight descriptors target pages 127, 111,
95, 79, 63, 47, 31 and 15. The next eight use the opposite halves
of those pages. Repeat one page lower in each group until every slot
is used once. In the moved cases, reserve and fill the original 512 KiB
as ordinary memory before the packet allocation. Verify it remains
unchanged after drain and again after clean detach.

| First descriptor | Device address | Physical destination | Ninth descriptor destination |
| --- | --- | --- | --- |
| Lower half first | 0x0407f000 | 0x180000 | 0x180800 |
| Upper half first | 0x0407f800 | 0x180800 | 0x180000 |
| Moved, lower first | 0x0407f000 | 0x200000 | 0x200800 |
| Moved, upper first | 0x0407f800 | 0x200800 | 0x200000 |

**Independent check.** Before publication the test provider snapshots
the packet allocation. Each synthetic payload begins with the descriptor
index and its byte complement. At CPU synchronization, after the drain
and watch closure, the provider walks the physical allocation directly.
It derives the expected descriptor from the physical page group and
half, independently of the submitted ring, the transport's placement
function and the simulated translation. It checks all payload tags,
lengths and remaining bytes against the expected changes. The transport
must report the same changed-byte total. Comparing bytes matters because
a tag may already equal the initial guard.

The CPU sample check runs before STA clears its samples. Require the
first eight packets in descriptor order for a nonempty sample and no
late data. Check the original STA addresses before reclamation. Each
of the four layouts repeats the five clean completion profiles above
with the existing shutdown digests. All 20 completed with the original
256 mappings returned in order, both transport mappings retired and
the driver detached. The full-ring tests cover all 256 destinations,
including the 248 slots that advance only at stop.

**Negative controls.** Redirect the eighth write to the sibling half
or an adjacent page by changing the modeled request address. Redirect
the ninth write during stop in a separate run. Keep the descriptor
image and reader counts unchanged. The independent check observed the
misplacement and the ordinary transport refused the batch. A fourth
case exchanges the first two writes. Both occupied slots and lengths
still agree, so only the host's known packet identities expose the
exchange. Its provider fails CPU synchronization on the two wrong
tags. All 16 failures retained 129 pinned pages, withheld samples and
vendor teardown, and preserved GSI 18 peer service.

**Limit.** A live receiver normally lacks the fixture's expected
payloads. The exchange case tests what an independent source of known
packet contents can establish. It supplies no native packet-identity
guarantee. Firmware handoff, remapper ownership and recovery remain
separate hardware gates.

### Independent DMA containment

25 December 2026. The [Pro RX adapter](../../kernel/diagnostics/pro112_rx.c)
now requires a [separate supervisor](../../kernel/diagnostics/pro112_rx.h)
before granting DMA. It owns the original stop key, an independent PCI
lease and one reserved invalidation job. Keep these outside the STA heap
and all device mappings. After translation starts and before setting
Command, check the live queue, context, full image, empty wait line and
both authorities. A failed preflight prevents the grant and producer
write. STA checks the lease while polling, after its last receive wait
and across each reader stop delay.

The [DMA broker](../../kernel/src/dma.c) accepts one `dma_cutoff_trip`
on CPU0, directly from the supervisor or on detected loss. It latches
quarantine before calling either control path. It never asks STA to
stop D11 or acknowledge a shared interrupt. It tries the remapper
first, then checks the separate PCI lease even if invalidation failed.

| Confirmed outcome | Evidence | Remaining risk |
| --- | --- | --- |
| VT-d only | Context absent, device context invalidation, domain IOTLB invalidation with both drains, fenced completion | Command may still be 0x0406. The device can continue issuing requests. |
| PCI only | Original endpoint, Command read back as 0x0402 and lease still valid | No proof of engine idle, retired transactions or revoked translations. |
| Both | Each check passed independently | No authority to release buffers or reuse the device. |
| Neither | No confirmed barrier | Treat DMA as active. Keep resources pinned and require independent recovery. |

The [VT-d operation](../../kernel/src/arch/x86_64/vtd_queue.c) requires
a dedicated domain and an exclusive legacy queue. The requester must
have no aliases and must use neither ATS nor MSI. Clear just the context
Present bit, publish that change and verify the entire image before one
48-byte tail advance. This follows
the [Linux context removal order](https://github.com/torvalds/linux/blob/v7.0/drivers/iommu/intel/iommu.c#L1158-L1177).
Keep the rest of the context and all backing pages. A stale token,
fault, timeout, lost confirmation or unrelated change prevents a
positive result. No queue reset or retry.

The [PCI operation](../../kernel/src/arch/x86_64/pci.c) requires
the original quarantined claim, generation, DMA binding and enumerated
endpoint. For the Pro, verify RP03, bus range, memory window, endpoint
revision, subsystem and BARs without accessing D11. Accept 0x0402 or
clear only bit 2 of 0x0406 with a halfword store and verify again.
The [PCI bus master control](https://github.com/torvalds/linux/blob/v7.0/drivers/pci/pci.c#L3896-L3903)
does not return either DMA ticket. Preserve PCI Status, the shared GSI
hold, both tickets and all 129 pages on active loss.

**Verification.** The [Pro cases](../../tools/test_pro112_cutoff.inc)
use synthetic PCI, I/O APIC, D11 and remapper registers. They include
loss before activation, during receive and during reader shutdown.
The supervisor can intervene even when the driver still accepts work.
A stale driver handle cannot veto a trip. A changed PCI generation
prevents a Command store. If both leases fail, neither a PCI store
nor a queue notification is allowed.

The [Q35 guest](../../kernel/diagnostics/vtd_q35_cutoff.inc) first
copies data successfully on two EDUs with overlapping IOVAs. It then
starts another write and withdraws the first driver's authority while
the request is busy. The [EDU timer](https://github.com/qemu/qemu/blob/v10.2.1/hw/misc/edu.c#L132-L161)
performs the transfer later. Check busy on both sides of the trip, then
wait for it to clear and compare the entire destination page. In
`cutoff-pci` the queue remains unchanged and there is no VT-d fault.
In `cutoff-vtd` Command stays at 0x0406 and the write faults at the
expected address for requester 0x30. In each case the second EDU
completes another copy and MSI. This covers a pending operation.
It cannot establish what happens to a PCIe write already in the fabric.

**Physical limits.** There is no native supervisor binding or automatic
stall recovery on this Mac. CPU0 must still execute and the control
accesses must return. The [measured watchdog](#hm87-watchdog-measurement)
cannot provide that guarantee. Before any native grant, establish
firmware release, D11 address translation, remapper ownership and peer
coverage, and demonstrate recovery independent of the stalled machine.
The passive diagnostic and ordinary boot path do not arm this mechanism.

### Chipset recovery without CPU0

25 December 2026. In the [disposable Q35 kernel](../../kernel/diagnostics/vtd_q35_tco.inc),
fence all nine PCI functions and check the cold remapper before arming
the emulated ICH9 TCO watchdog. Verify the LPC identity, PM decode at
0x600, RCBA, disabled SMI, empty status, timer configuration and reboot
policy. Read GCS through a read-only mapping. Keep the four-tick default
and issue one reload before remapper handoff. Check the running countdown
again before the first storage grant and before the final EDU transfer.
There is no guest refresh, watchdog interrupt handler or policy change.

The [QEMU 10.2.1 model](https://github.com/qemu/qemu/blob/v10.2.1/hw/acpi/ich9_tco.c#L30-L78)
uses the virtual machine clock. Require two 2.4 second intervals,
including the model's automatic reload at the first timeout, and
[forced VM poweroff](https://www.qemu.org/docs/master/system/invocation.html)
at the second. The [observer](../../tools/vtd_q35_supervisor.py) does
not schedule a host kill in these runs. Cleanup after a timeout is a
failure. The [trace check](../../tools/vtd_q35_trace.py) rejects a
second guest reload, an unexpected timer access, an inhibited expiry,
a different action or a missing final event. It verifies timer ordering
alongside the PCI, VT-d, DMA and interrupt records.

| Q35 case | Failure | Required observation |
| --- | --- | --- |
| `storage-tco-silent` | CPU0 halts immediately after submission with interrupts disabled | No guest report after the ordinary transfer checkpoint. The pending write completes and the chipset powers off the VM. |
| `storage-tco-lost` | The broker loses both independent authorities while a write is busy | Neither barrier confirms. The quarantined guest spins with interrupts disabled. The same timer expires. |
| `storage-tco-inhibited` | The model has NO_REBOOT set | No reload, handoff or DMA grant. Both original disk images remain unchanged. |

**Recovery can occur after a write.** In both poweroffs the observer
saw the late payload on the original private page, a pending MSI and
the unchanged remapper image. The two fresh recovery boots used the
original SATA and USB images. Whole-disk comparisons before and after
recovery required one completed SATA flush and no USB changes.
The harness supplies the fresh boot. No autonomous restart is implied.

In the first runs the final check required two whole ticks remaining
before the first expiry and refused at one. The revised minimum of one
leaves at least 600 ms for the final pair of [100 ms EDU operations](https://github.com/qemu/qemu/blob/v10.2.1/hw/misc/edu.c#L161-L184)
plus the full second interval before poweroff. The observer still
requires completion before the first timeout. This is a fixture budget.
The [measured HM87 policy](#hm87-watchdog-measurement) prevents using
this mechanism on the Mac. A halted vCPU also cannot reproduce a wedged
physical bus or establish loss of power on the BCM4360.

```sh
make build/vtd-q35/srvros.elf
python3 -B tools/test_vtd_kernel_q35.py qemu-system-x86_64 build/vtd-q35/srvros.elf \
  storage-tco-inhibited storage-tco-lost storage-tco-silent
```

### Silent submission and external recovery

The disposable Q35 case `storage-halt-silent` removes the last guest
message from the pending-write scenario. Start the external timer at
the preceding ordinary report of completed transfers. The supervisor
must observe the final eight-byte read in flight with the timer armed,
followed by the write to the original output mapping. Immediately
after submitting the write, the guest CPU halts without reading the
command register, reporting its outcome or servicing the interrupt.

The [supervisor](../../tools/vtd_q35_supervisor.py) checks direction,
source, destination and length, then compares the 21-page arena across
submission and completion. Require the late payload, the pending device
interrupt and repeated unchanged observations through the last portion
of the timeout. The [event trace](../../tools/vtd_q35_trace.py) separately
checks the four active domains, translated addresses, MSI remapping
and control writes. A successful disk boot alone cannot satisfy these
checks. The external timer never waits for a stall report or a reply
from the observer.

The observed run completed 13 additional arena and pending-interrupt
checks. The host terminated the stalled VM 1.529 seconds after detecting
the ordinary progress message. Whole-disk comparisons and the recovery
boot verified one completed SATA flush and the unchanged USB image.
This covers a halted guest CPU with a responsive emulated device.
Physical firmware, a wedged interconnect and actual card power remain
outside the test. The Q35 code is absent from the staged Mac image.

To repeat the focused case after building the diagnostic, run

```sh
make build/vtd-q35/srvros.elf
python3 -B tools/test_vtd_kernel_q35.py qemu-system-x86_64 build/vtd-q35/srvros.elf storage-halt-silent
```
