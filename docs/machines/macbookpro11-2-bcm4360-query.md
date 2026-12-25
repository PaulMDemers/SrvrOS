# MacBookPro11,2 BCM4360 attach, query and detach

23 December 2026. **The pinned STA driver can return the Ubuntu identity
with all 59 D11 DMA probes handled in software.** The complete query is a
host simulation. The separate [Pro PCI owner](../../kernel/diagnostics/pro112_owner.c)
compiles for the kernel. Host tests now follow the driver through the
enumeration ROM (EROM), PCIe Gen2 shadow word and ChipCommon serial
ROM control read. With a matching ChipControl capture the owner returns
zero at read 96 and models D11 selectors 27 and 28. The R11 replay
returns synthetic 0x0001 and 0x0000 at reads 97 and 98, then the
captured R11 product 0x0112 and vendor 0x106b at reads 99 and 100.
Reads 101 through 160 return synthetic zeros at each halfword from
+0x3808 through +0x387e. STA then reads the verified R11 signature
0x0634 and board revision 0x2420, followed by six synthetic zeros.
Both station address variants complete all 234 R11 reads. Read 330 at
+0x39d2 returns a format and CRC word computed for the selected fixture.
The owner models selectors 29 and 30 in RAM, then interrupts STA before
its first BAR store, a four-byte ChipControl echo at +0x28.
Neither path is in a Pro boot image.

The separate protected host test uses the [warm PMU status](#measured-warm-status-and-clock-paths)
to reach ChipCommon clock control at request 337. Synthetic clock
replies then reach two different requests at 338.
Both [physical clock samples](#measured-chipcommon-clock) returned
0x01030000. Replaying that word leads to a resource selector write
request at 338. A separate [protected continuation](#resource-selector-timer-and-pll-delivery)
suppresses this and six more stores and stops before the mask reply at 347.

## What ran on this card

The successful Ubuntu measurement was a temporary modification of the
Ubuntu Broadcom STA 6.30.223.271 Linux wrapper. The amd64 object was
unchanged. The stock `bcma-pci-bridge` binding and unbound D11 child were
restored afterward. That binding alone does not demonstrate STA operation.

| Stage | Ubuntu on 0000:02:00.0 | SrvrOS Pro diagnostic |
| --- | --- | --- |
| Entry | Released the bridge, checked RP03, D0, identity, BARs, bus mastering off and zero endpoint AER status. | Validates two historical fence records, the D11 starting profile and enumeration ROM. The host checks a separate Pro inventory fixture. |
| Resources | Enabled PCI, claimed regions, mapped BAR2 (2 MiB), checked +0x40 and called `pci_set_master`. Linux OSL mapped BAR0 (32 KiB). | Host arrays model both BARs. Command stays 0x0402, with memory decode on, INTx masked and bus mastering off. No master callback. |
| Attach | `wl_attach` set up Linux objects and called `wlc_attach`, then selected interface 0. The wrapper stopped before IRQ and network registration. | [STA session](../../kernel/diagnostics/bcm4360_sta.c) calls the same core and interface lookup through the SrvrOS operating system layer (OSL). Bus number 2, slot 0. No prepare, radio up, scan or traffic. |
| Query | `wlc_ioctl_internal` dispatched command 98 to `wlc_ioctl` with a 68-byte response. | Calls `wlc_ioctl` once. Compares the [captured fields](../../tools/fixtures/pro112-ubuntu-sta.txt) only after teardown. |
| Return | `wl_free` called `wlc_detach`, then the wrapper cleared and checked bus mastering, unmapped, released and disabled the device. Zero pending callbacks and bytes. | Checks detach returned, all ten rings freed, no callbacks or bytes outstanding, selectors restored and private arena cleared. Refuses a second attempt. |

The Ubuntu result was 14e4:43a0 rev 3, Apple **106b:0134 rev 0x2420**,
D11 42, PHY 11 rev 1 and radio **0x42069000**. The PCI product takes
precedence over R11 product 0112 on this board. The radio agrees with the
[raw words](../../tools/fixtures/pro112-ubuntu-radio.txt). These checks
establish identity. Ubuntu granted permission for DMA. The receipt contains
no bus traffic trace, so it cannot show whether transfers occurred or which
individual register operations ran. The Ubuntu wrapper also logged a kernel
warning during module initialization. No repeat load was needed.

The [PCI pair](../../tools/fixtures/pro112-ubuntu-pci-pair.txt) was identical
under Ubuntu and both warm and cold SrvrOS starts. +0x88 is zero and +0xd4
is 0x400. The latter affects the wrapper write at +0x1160. The driver's
later request for 0x400 at +0xd4 is satisfied without a store. Six legacy
+0xac wrapper requests use +0x70 in the model, preserving the real PCIe
capability header. Counts below describe only the pinned hosted path.
The R11 image, local MAC, most device replies and all DMA addresses
are synthetic. A second run varies only [ChipControl](#ubuntu-chipcontrol-comparison).
The EROM and clock archives come from separate boots. For example,
the SrvrOS D11 clock sample has reset asserted and IOCTL 0, while
Ubuntu's later radio measurement has IOCTL 0x45.

## What to reuse from the Air

The [Air owner](../../kernel/diagnostics/air_bcm4360.c) checks the machine,
PCI resources, power and kernel root. It clears bus mastering, masks INTx,
checks Transactions Pending, maps uncached device pages and saves selectors.
Attach-only calls `sta_attach` without a master callback. Receive and network
modes use separate paths. On return it checks the fence and pending state,
restores windows, removes mappings and rechecks identity without restoring
inherited bus mastering. Keep its 03:00.0 and 0117/2205 checks intact.
The [Pro inventory](../../kernel/diagnostics/pro112_admission.h) has distinct
bus, BAR, board and status values. Passing all 820 Pro requests through
Air accessors in RAM checks their bounds and widths only.

[Air6,1](macbookair6-1.md#internal-bcm4360-attach) release 00c08199bce266f9
completed native attachment in 30,710 µs and detached cleanly. Later passive
release b7e9a6e7a4b61bcc returned to Ubuntu with 256 active buffers and 21
timers left at the interruption. PCI retirement and successful Ubuntu
rebinding can therefore coexist with incomplete vendor cleanup.
[Air7,2](macbookair7-2.md#ordinary-home-wi-fi-on-the-bcm4360) also has
working network profiles. Their DMA permissions and recovery behavior
are outside this diagnostic.

## Reproduce the software test

Run `make test-pro112-attach` for public synthetic checks. For the private
targets use an external BCM4360_DIR, the pinned BCM4360_STA object,
PRO112_SESSION pointing to a verified EROM capture and PRO112_CLOCK_SESSION
pointing to a verified D11 clock capture. The [runner](../../tools/pro112_query.py)
checks both via the existing archive validators. Neither can grant hardware
access.

- `make test-pro112-query-local` runs one isolated transaction per process,
  first with the synthetic ChipControl word and then with the captured
  Ubuntu word. The runner checks the complete Ubuntu receipt before
  starting the second process.
- `make test-pro112-query-cuts-local` starts a fresh process per injected
  width fault. All 59 stopped in attach, skipped query and detach, preserved
  outstanding allocation counts, checked the restored config and scrubbed
  the arena. Each owner rejected immediate reuse.
- `make test-pro112-echo-local` compares both station fixtures, both
  ChipControl inputs and storing or suppressing the first RAM write.
  `make test-pro112-echo-cuts-local` also interrupts every isolated DMA
  probe in a fresh process for each of the eight scenarios.
- `make test-pro112-after-echo-local` uses the six archive inputs for
  the complete R11 owner replay. Its separate Linux executable links
  the same owner objects and adds test-only callback wrappers.
- `make test-pro112-attach-local` retains the original comparison and
  descriptor, allocation failure, radio and board controls.

The [guard](../../tools/pro112_query.h) checks phase, PCI command, core,
wrapper, width, order, direction and write values before accepting a probe.
The [OSL hooks](../../tools/test_pro112_attach.c) check each accepted
request against a second script. Reads receive synthetic replies. Writes
are consumed without reaching even the simulated BAR. This includes the
all-ones RX base probe at +0x228 and four TX base/control pairs. Descriptor
allocation uses host storage and integer tokens. A packet mapping aborts
the test. No producer, address or enable is published to hardware.

| Requests | Reads | Writes |
| --- | ---: | ---: |
| Original RAM BAR path | 590 | 230 |
| Handled by DMA probe guard | 42 | 17 |
| Remaining RAM BAR path | 548 | 213 |

Of the 213 stores, 118 occur with ChipCommon selected. With D11 selected
there are 71 other stores and 19 wrapper clock/reset stores. The remaining
five target the CR4 wrapper. The selection describes the window at the
time, including fixed apertures. Attach accounts for all writes. The query
has no BAR traffic. Detach only reads +0x3064, +0x3068 and +0x308c.

## First selector refusal in the kernel objects

The [owner](../../kernel/diagnostics/pro112_owner.c) and
[adapter](../../kernel/diagnostics/bcm4360_sta.c) build separately with
`SRVROS_PRO112_OWNER`. Their only connection to the Broadcom core is via
`wlc_chipmatch` and `wlc_attach`. The adapter exports a separate
`pro112_stop_attach` entry restricted to the owner's exact bus and result.
The ordinary attach, query, prepare and network paths are unreachable in
this build. The hosted full simulation remains a separate target.

1. Consume the single attempt. Require the Pro board, one RP03 route,
   the exact endpoint and resources, segment-zero ECAM for both buses,
   a usable timer and the existing held fence. This code cannot establish
   the fence. An inherited Command of 0x0006 fails admission.
2. Require a sole kernel root and both physical BAR ranges outside RAM
   and absent from the root. Provide private memory for the STA register,
   device RAM and allocation pointers. Deny DMA allocation and packet
   mapping. The pool base is an arithmetic token.
3. In the control run, read the verified snapshot in order. The adapter
   initializes its window from +0x80. STA reads +0x88, then +0x80. Both profiles gave
   0x18001000, 0 and 0x18001000 respectively. The next operation requests
   **0x18000000 at PCI +0x80**, changing the primary window from D11 to
   ChipCommon. Record the request and unwind before the store. An
   unexpected core return also stops before interface lookup or query.
4. Preserve the outstanding allocation count, check for changes in the
   RAM apertures and clear and verify the entire scratch area. Recheck
   mapping absence, PCI identity, selectors, command, error status and
   RP03 profile. No restore write is necessary on a matching exit. A
   mismatch invalidates the result and cannot trigger a corrective write
   or another attempt.

The control run stopped after three adapter callbacks. Peak storage was
2,024 bytes, with 2,008 bytes outstanding and zero timers.
The owner cleared the storage. This interruption did not call vendor
detach or prove driver cleanup. No BAR reads or writes, descriptor
allocations, packet maps or bus-master requests occurred through the
adapter. This tests a returning software refusal. It cannot establish
recovery from a stalled hardware transaction.

## ChipCommon selection in private RAM

`pro112_chipcommon_once` shares the original owner's one attempt. The
[archive reader](../../tools/pro112_owner.py) verifies identical fixed
ChipCommon records in the boot and exit logs of each clock session.
The hardware measurement used the fixed BAR0 slice at +0x3000. The
adapter presents those two saved values in the first page of a RAM
array, where STA expects them after selecting ChipCommon.

| Driver operation | Result in the freestanding owner |
| --- | --- |
| Read PCI +0x80, +0x88 and +0x80 | The same three values as the control |
| Request 0x18000000 at PCI +0x80 | Only the private window changes. The PCI snapshot retains 0x18001000. |
| Read class, header, command and capability chain | 11 snapshot reads in order at +08, +0c, +04, +34, +48 twice, +58 twice, +68 twice and +ac |
| Read 32 bits at window +0 | Chip ID 0x15034360 |
| Read 32 bits at window +0xfc | EROM pointer 0x1810a000 |
| Request 0x1810a000 at PCI +0x80 | Stop before switching windows or reading any ROM word |

Each of the 14 configuration reads uses the saved entry values. The
adapter checks access width, the complete RAM address, window, order
and contents of both replies. No driver register store is allowed.
The owner rechecks both words and all other bytes of the RAM apertures
before clearing the scratch area. Exit checks still require both device
BARs unmapped and original PCI selectors intact.

Both archived RP03 profiles produced 17 callbacks with the pinned object.
Peak and outstanding storage stayed at 2,024 and 2,008 bytes. The test
deliberately interrupted attachment before the query and detach. There
was no packet mapping, DMA allocation, bus-master grant or live PCI access.

## Enumeration ROM replay in private RAM

`pro112_erom_once` consumes the same single attempt as the two controls.
Both RP03 profiles used **one** 304-byte EROM image from a separate boot
(`session-0006631406834d34-00`). The [archive reader](../../tools/pro112_owner.py)
checks the two recorded passes, decoded layout, PCI fence and selector
restoration. Both the reader and the owner check the pinned SHA-256 digest.
The owner copies the words into private storage and checks them again
before exposing a second copy to STA and on exit.

After 14 configuration reads and two ChipCommon replies, STA requested
0x1810a000 at PCI +0x80. The owner changed only the private array.
STA read **87 dwords across all 76 offsets** from +0 through +0x12c,
matching the complete hosted trace. Word indices 4, 6, 12, 18, 22, 28, 34,
40 and 43 occurred twice and index 45 occurred three times. The owner
checked the full address and contents of each 32-bit read in order.
It refused the third selector request, 0x18000000 at PCI +0x80, before
changing the window back to ChipCommon.

Both profiles reached 105 callbacks with zero timers. Peak storage was
2,024 bytes and 2,008 remained allocated at interruption. The owner
verified the aperture, cleared and checked all scratch storage, and
rechecked the simulated PCI state and absence of BAR mappings. There
was no DMA allocation, packet mapping, bus-master grant or hardware
access. Attachment ended before the query and vendor detach. Clearing
private memory does not demonstrate recovery of a physical device.

## Return to ChipCommon in private RAM

`pro112_return_once` continues after EROM read 87. The pinned driver
requested 0x18000000 at PCI +0x80, then 0x18100000 at PCI +0xac. The
[decoded Pro EROM](../../tools/pro112_erom.py) identifies those pages as
ChipCommon revision 43 and its first wrapper. The second wrapper is
0x18105000. Only the first is expected here.

The Pro adapter now changes the primary window only on +0x80. The
owner models the legacy wrapper request at Gen2 +0x70 in a private
copy of PCI configuration. It checks the selected pair before every
read and verifies the whole copy before clearing it. The entry snapshot
retains +0x80 = 0x18001000 and +0x70 = 0x18101000. **PCI +0xac remains
the capability header 0x00020010.** The third read below is in the
ChipCommon register window, a separate address space.

| STA read | ChipCommon register | Archived BAR0 offset | Both RP03 profiles |
| --- | --- | --- | --- |
| 90 | Status +0x2c | +0x302c | 0x00000a4d |
| 91 | Capabilities +0x04 | +0x3004 | 0x58680001 |
| 92 | Extended capabilities +0xac | +0x30ac | 0x00000003 |
| 93 | PMU capabilities +0x604 | +0x3604 | 0x10a22b11 |

The earlier hosted trace supplied the order. Each profile supplied its
own [fixed BAR0 measurements](../../kernel/diagnostics/pro112_barmap.c)
from two passes checked against the boot and exit logs. The driver asked
for status first, reversing the first two fields in the capture. The
owner checked width, full address, order and contents. It refused request
five, another 0x18000000 at PCI +0x80, before applying it.

Both runs ended at 111 callbacks, 14 PCI reads, 93 register reads,
zero timers and 2,008 outstanding bytes from a 2,024-byte peak.
The owner cleared and verified scratch memory and rechecked the
simulated PCI state. Both BARs remained unmapped. No hardware access,
DMA allocation, bus-master grant, query or vendor detach occurred.
This result tests the software translation and replay of prior reads.
It cannot establish how the card would respond to a live window change.

## PCIe Gen2 shadow word in private RAM

`pro112_pciepi_once` accepts the next twelve selector requests after
the four ChipCommon replies. The pinned STA driver visited five cores
and returned to PCIe Gen2. All primary and wrapper addresses matched the
[decoded EROM](../../tools/pro112_erom.py). The owner checks each request
against a fixed sequence and never treats a captured address as a pointer.

| Requests | Core | Primary at +0x80 | Wrapper | STA wrapper offset |
| --- | --- | --- | --- | --- |
| 5–6 | ChipCommon | 0x18000000 | 0x18100000 | +0xac |
| 7–8 | D11 | 0x18001000 | 0x18101000 | +0xac |
| 9–10 | ARM CR4 | 0x18002000 | 0x18102000 | +0xac |
| 11–12 | PCIe Gen2 | 0x18003000 | 0x18103000 | +0xac |
| 13–14 | USB device | 0x18004000 | 0x18104000 | +0xac |
| 15–16 | PCIe Gen2 | 0x18003000 | 0x18103000 | +0x70 |

The selector trace alone omitted a second PCI capability walk. Between
requests 14 and 15, STA read +0x0c, +0x04, +0x34, +0x48 twice, +0x58
twice, +0x68 twice and +0xac. Each value matched the saved snapshot.
The last read returned 0x00020010 because legacy wrapper requests had
changed only the private +0x70 selector. Request 16 used +0x70 directly.

Only then did the owner expose a single 16-bit value at Gen2 +0x800.
The [separate Pro capture](../../tools/pro112_pciepi.py) in
`session-00066316eb0a6993-00` recorded **0x3801 twice** and verified
selector restoration. Both RP03 replays used this same capture. Both
returned the full word 0x3801 to STA on register read 94, consistent
with core index 3. This tests delivery of the recorded value and the
driver's next request. It provides no new hardware measurement.

The owner refused request 17, 0x18004000 at PCI +0x80, leaving the
simulated Gen2 pair selected until scratch cleanup. Both profiles
reached 134 callbacks, 24 PCI reads and zero timers. Outstanding bytes
rose from 2,008 to 2,320 between request 14 and the second PCI walk,
matching the full hosted model. Peak usage was 2,360 bytes. The owner
cleared and checked scratch storage, then verified the simulated exit
state. No live access, DMA allocation, bus-master grant, query or vendor
detach occurred in this run.

## Serial ROM control in private RAM

`pro112_srom_once` requires the Gen2 read to complete before it
accepts selector 17. The owner checks and removes the 0x3801 halfword,
then follows the pinned driver's next three pairs. Each primary and
wrapper matched the decoded Pro EROM and the hosted trace.

| Requests | Core | Primary at +0x80 | Wrapper at +0x70 |
| --- | --- | --- | --- |
| 17–18 | USB device | 0x18004000 | 0x18104000 |
| 19–20 | D11 | 0x18001000 | 0x18101000 |
| 21–22 | ChipCommon | 0x18000000 | 0x18100000 |

Both archived RP03 profiles supplied their own serial ROM control
value. The [fixed-window diagnostic](../../kernel/diagnostics/pro112_barmap.c)
sampled BAR0 +0x3190 twice in each session. The archive reader checks
the two passes and their boot and exit records. Only after request 22
does the owner expose that value at ChipCommon +0x190 in private RAM.

On register read 95 the pinned driver received **0x00000023** once
through the 32-bit accessor. It issued no serial ROM command. The
owner refused request 23, 0x18001000 at PCI +0x80, before changing the
ChipCommon pair back to D11. The capability header at PCI +0xac stayed
0x00020010. Both profiles reached 141 callbacks, 24 PCI reads and zero
timers. Between requests 20 and 21 outstanding allocations increased
from 2,320 to 3,088 bytes and peak usage rose from 2,360 to 7,264
bytes, matching the full hosted simulation.

The owner checked the last register value and the rest of the private
window, cleared all scratch storage and verified the simulated exit
state. Both physical BARs remained unmapped. This replay performed no
hardware access, DMA allocation, bus-master grant, query or vendor detach.

## Stop before the ChipControl read

`pro112_chipcontrol_once` uses the same archive inputs as the serial
ROM control test. It checks and clears the +0x190 reply before request
23. The next two pairs match the Pro EROM and the complete hosted trace.

| Requests | Core | Primary at +0x80 | Wrapper at +0x70 |
| --- | --- | --- | --- |
| 23–24 | D11 | 0x18001000 | 0x18101000 |
| 25–26 | ChipCommon | 0x18000000 | 0x18100000 |

**STA requested a 32-bit read at ChipCommon +0x28. It received no
reply.** The owner checks the full pointer, width, direction, selector
sequence and window pair. The [adapter](../../kernel/diagnostics/bcm4360_sta.c)
unwinds before the load and before incrementing its completed-read
counter. No ChipControl sample is passed to the owner. The receipt's
last selector is the accepted +0x70 request for 0x18100000. The refusal
detail is the separate register offset 0x28.

Both RP03 profiles stopped with 95 completed register reads, 24 PCI
reads, 26 accepted selectors, 144 budget callbacks and no timers.
ChipControl would have been register read 96. The last completed read
was 0x00000023 at +0x190. The original PCI header at +0xac remained
0x00020010. Outstanding allocations stayed at 3,088 bytes from a
7,264-byte peak. The owner cleared and verified scratch storage and
rechecked the simulated PCI state and BAR mapping exclusions.
No hardware access, DMA grant, query, vendor detach or request 27
occurred on this path. Neither SrvrOS archive contains this read.

## Ubuntu ChipControl comparison

**Both [Ubuntu samples](../../tools/fixtures/pro112-ubuntu-chipcontrol.txt)
returned 0x00000000.** The synthetic input in the full query was
0x12340000. Linux [BCMA PCI access](https://github.com/torvalds/linux/blob/v7.0/drivers/bcma/host_pci.c)
uses the fixed ChipCommon page at BAR0 +0x3000. The
[direct ChipControl register](https://github.com/torvalds/linux/blob/v7.0/include/linux/bcma/bcma_driver_chipcommon.h)
at +0x28 therefore maps to BAR0 +0x3028. PCI configuration +0x28 and the
indexed PMU registers at +0x650 and +0x654 are separate locations.

The reader mapped one page read-only. Each pass checked chip ID
0x15034360 and EROM pointer 0x1810a000 on both sides of the 32-bit
load. The passes were separated by a 50 ms sleep. The D11 selectors
remained 0x18001000 and 0x18101000 at the checks. The BCMA bridge
remained bound, its three children unbound, power D0 and AER counters
unchanged. The reader issued no PCI or MMIO stores. It had no driver
lock, so these checks describe the sample points only.

This was the same Ubuntu boot as the **earlier** temporary STA attach,
query, detach and BCMA restoration. Zero is a measured runtime value.
Neither the word before Ubuntu attached nor its value before a warm
or cold SrvrOS attachment follows from this observation.

| Hosted access | Synthetic baseline | Ubuntu input |
| --- | --- | --- |
| 96 · 32-bit ChipControl read | 0x12340000 | 0x00000000 |
| 97–330 · 234 halfword reads | +0x3800 through +0x39d2 | Same addresses and data |
| 331 · first store, ChipControl in RAM | 0x12340000 | 0x00000000 |

A local trace comparison with each RP03 archive check found the other
818 of 820 register operations identical in phase, selectors, direction,
width, offset and data. The clock archives validate the entry conditions
for replay. Neither supplies the Ubuntu word. Both inputs produced the
same GET_REVINFO response for the compared fields, 59 isolated probes,
ten rings freed out of ten and zero packet mappings. The hosted test
checks read 96 and the matching echo at 331 on every complete query.
The hardware effects of writing this word remain untested.

## Warm pre-attachment ChipControl

Release 3a669cbde85ee8a2 from d5c78a9cb ran the standalone
[fixed-page reader](../../kernel/diagnostics/pro112_barmap.c) after a
warm reboot on 22 December 2026. Session-0006633eb9080654-00 recorded
**0x00000000 on both passes** at BAR0 +0x3028. This agrees with the
Ubuntu runtime observation and differs from the hosted baseline by
XOR 0x12340000. The [verifier](../../tools/pro112_chipword.py) checked
the same two samples in the boot and exit logs. These are two copies
of one transaction.

Each pass read the chip ID, EROM pointer, ChipControl, EROM pointer and
chip ID in order. The guards remained 0x15034360 and 0x1810a000.
The selectors stayed at 0x18001000 and 0x18101000. The only WLAN
write was the PCI command fence from 0x0006 to 0x0402, held through
the exit check. Both temporary BAR mappings were removed and all
three page-table frames freed. No DMA grant or attachment occurred.
VT-d translation was off at the samples and engine idle remains
unproven. The live effects of the later ChipControl echo are unknown.

## Cold-start refusal before the fence

After a confirmed power-off, the same image recorded session
0006633ed998b17f-00. Both RP03 +0x48 observations were 0x0010000e.
The earlier warm observations were 0x0011000e. The endpoint PCI and
AER observations matched. The original selector fence passed a constant
0x0011000e to [the AER check](../../kernel/diagnostics/pro112_aer.c).
The cold profile fails that condition. There is no phase-zero record,
so the log cannot distinguish other possible earlier refusals.

**No cold ChipControl measurement was taken.** The fence reported zero
writes and zero polls. No BAR mapping was linked and the load count was
zero. All four logs were saved. The empty chip identity fields cannot
supply a register value.

The dedicated image now reuses the D11 clock diagnostic's
[fence](../../kernel/diagnostics/pro112_fence.c). Its expected RP03
dword comes from the stable two-pass PCI inventory. Both enumeration
snapshots must match it and the only supported values are 0x0010000e
and 0x0011000e. Every later fence check requires that exact dword.
The D11 selectors are also checked before the command write. The
ChipControl reader and boot entry objects are unchanged. The D11
register reader is absent. Run `make test-pro112-chipword` to check
both port states, refusal on drift, read order and cleanup.

## Cold pre-attachment ChipControl

After Ubuntu reached poweroff.target, release 818a8b4f230bd8c9
from 3d5e806cb saved session 0006633efbc079f6-00. Both guarded
reads at fixed BAR0 +0x3028 returned **0x00000000**. The four
saved logs matched their archive copies and the exit check passed.

| Observation | RP03 +0x48 | ChipControl +0x28 |
| --- | --- | --- |
| Ubuntu after BCMA restoration | Outside this capture | 0x00000000 twice |
| Warm SrvrOS, 3a669cbde85ee8a2 | 0x0011000e | 0x00000000 twice |
| First cold attempt, 3a669cbde85ee8a2 | 0x0010000e | No read |
| Cold SrvrOS, 818a8b4f230bd8c9 | 0x0010000e | 0x00000000 twice |
| Hosted synthetic baseline | Outside this comparison | 0x12340000 |

The successful SrvrOS runs used different releases. The boot entry
and BAR reader objects had identical hashes. The revised fence held
the cold RP03 profile stable and checked the same D11 selectors as
the warm run. The PCI command changed once from 0x0006 to 0x0402.
The probe used ten 32-bit loads, removed both BAR mappings and freed
three page-table frames. There were no MMIO or selector writes.
VT-d translation was off at the samples. Engine idle remains unproven.

Use zero as the measured input for a RAM replay. Repeating the hosted
query with zero preserved board 106b:0134 revision 0x2420, radio
0x42069000, ten rings freed and zero packet mappings. The trace
comparison still differs only at read 96 and the echo at access 331.
The pre-attachment probe did not execute the echo.

## Measured ChipControl reply and refusal of selector 27

`pro112_after_chipcontrol_once` takes six ChipCommon dwords. The sixth
comes from a separate two-pass fixed-page capture at BAR0 +0x3028.
The archive reader checks the boot and exit receipts, the Ubuntu
comparison and the clock capture's RP03 profile. Missing evidence
cannot be replaced with a zero-filled buffer. The owner checks the
word again and allows one 32-bit load at +0x28 only after both
ChipCommon windows are selected and the serial ROM reply is retired.

| Host replay | RP03 +0x48 | Completed read 96 | Refused PCI request 27 |
| --- | --- | --- | --- |
| Warm capture | 0x0011000e | 0x00000000 | +0x80 = 0x18001000 |
| Cold capture | 0x0010000e | 0x00000000 | +0x80 = 0x18001000 |

STA issued 27 selector requests. The owner accepted 26. The simulated
primary and wrapper stayed at 0x18000000 and 0x18100000. The original
PCI window pair and +0xac header stayed intact. Both profiles recorded
24 PCI reads, 146 budget callbacks, no timers and 3,088 bytes outstanding
from a 7,264-byte peak at interruption. The owner cleared and checked its
private storage, rechecked the PCI snapshot and confirmed the simulated
BARs remained unmapped. No DMA, live I/O, query or detach occurred in
this test. It stops well before the full simulation's echo at access 331.

## D11 selection and first shadow read

`pro112_d11_pair_once` uses the same inputs as the selector 27 control.
The two [EROM passes](../../tools/pro112_erom.py) identify core 0x812
as D11 revision 42. Both selector values match the decoded pages and
the archived hosted STA trace.

| Request | PCI offset | Captured descriptor (zero-based index) | Selected page |
| --- | --- | --- | --- |
| 27, D11 primary | 0x80 | 11 | 0x18001000 |
| 28, D11 wrapper | 0x70 | 12 | 0x18101000 |

The owner checks the pinned descriptors against fixed targets before
changing either simulated selector. It requires the completed zero
reply at read 96 and a clean aperture before request 27. No register
access is allowed between the two requests. Both final selector values
also happen to match the initial PCI snapshot. The wrapped STA test
therefore checks each call and its order independently of the final
values.

**The next request was a 16-bit read at BAR0 +0x3800.** This is the
first word of the [serial ROM shadow](../../kernel/diagnostics/pro112_r11.h).
The owner checks the full pointer, direction, width and selected pair.
It interrupts before the load. No word was returned and read 97 never
completed. The [earlier native R11 check](macbookpro11-2.md#bcm4360-full-r11-shadow-diagnostic--21-december-2026)
retained its validation result without exporting the board contents.

Both RP03 profiles recorded 28 accepted selectors, 24 PCI reads, 96
completed register reads, 147 callbacks and no timers. The interrupted
driver held 3,088 bytes from a 7,264-byte peak. The owner scrubbed its
private storage and checked the unchanged PCI snapshot, +0xac header
and mapping exclusions. The host simulation used no hardware or DMA.

## Synthetic first shadow word

`pro112_synthetic_shadow_once` uses the same archived inputs as the
D11 pair control. Only after selector 28 passes does the owner put
0x0001 in the private aperture at BAR0 +0x3800. This is the little-endian
value of bytes 01 00 in the [hosted R11 fixture](../../tools/test_pro112_attach.c).
The Pro's actual word 0 remains unknown. No board image is loaded.

Both RP03 profiles followed the archived STA request order. The owner
requires the exact halfword pointer and width, the selected D11 pair and
the measured ChipControl reply. It checks word 0 again at retirement,
clears it and verifies the remaining aperture is blank. Each one-word
run recorded 28 selectors, 24 PCI reads, 148 callbacks and zero timers.
Scratch, PCI stability and mapping checks passed. No driver write, DMA
grant, query or hardware access occurred in this replay.

## Synthetic second shadow word

`pro112_synthetic_shadow_pair_once` extends the replay by one 16-bit
load. Bytes 2 and 3 in the same fixture
are both zero. The first two words are explicitly synthetic. The native
R11 validation retained neither value.

The reply count distinguishes a returned zero from an untouched slot.
The wrapped test checks the actual return value at each address and
requires the next STA request to be a halfword at BAR0 +0x3804.
The owner refuses it before the load. It checks both supplied words
again during cleanup and verifies the cleared scratch storage.

Both RP03 profiles matched the archived order and retained the D11
pair. Each recorded 28 selectors, 24 PCI reads, 149 callbacks and no
timers. The simulated PCI and mapping checks passed. No driver write,
hardware access, DMA grant or query occurred in the two-word replay.

## Captured R11 product at word 2

**Word 2 is 0x0112 at BAR0 +0x3804.** The
[identity reader](../../kernel/diagnostics/pro112_boardid.inc) computes
the offset as 0x3800 + 2 × 2. Both passes of release `06d536d5505f3b15`
logged product 0x0112, vendor 0x106b and revision 0x2420. The PCI
subsystem remained 106b:0134.

Release `3a9fddd469b4de30` separately validated two identical 234-word
images. Its [R11 check](../../kernel/diagnostics/pro112_r11.h) required
word 2 to equal 0x0112 and the CRC to pass. The image was wiped. The
replay takes bytes 12 01 from the logged identity and uses the full-ROM
verdict as a cross-check. Both sets of four archived snapshots matched
their original hashes.

`pro112_shadow_product_once` accepts the product as a separate 16-bit
input. Both RP03 profiles matched the archived STA order and stopped
before loading the vendor halfword. Each recorded 28 selectors, 24 PCI
reads, 150 callbacks and zero timers. The owner verified the three
supplied words, scrubbed scratch storage and rechecked PCI stability and
BAR mapping exclusions. No hardware access, DMA grant or query occurred
in this replay.

## Captured R11 vendor at word 3

**Read 100 returned Apple vendor 0x106b once at BAR0 +0x3806.** The
[saved shadow identity](macbookpro11-2.md#bcm4360-shadow-observation--20-december-2026)
logged that value in both passes at 0x3800 + 2 × 3. The separate
full-ROM validator required word 3 to equal 0x106b. The PCI subsystem
vendor agrees. The PCI device vendor is Broadcom 0x14e4.

The [archive reader](../../tools/pro112_owner.py) packs the logged R11
product and vendor in word order as bytes `12 01 6b 10`.
`pro112_shadow_vendor_once` checks both inputs before entry. With the D11
window and wrapper selected, the owner supplies exactly four halfwords
in RAM. STA next requested a 16-bit read at +0x3808. The owner refused
that request before the load. No value for word 4 was supplied.

Both RP03 profiles matched the archived STA request order. Each recorded
28 selectors, 24 PCI reads, 151 callbacks and zero timers. Scratch was
scrubbed, PCI state stayed stable and the BARs remained unmapped.

## Synthetic R11 word 4

**Read 101 returned synthetic 0x0000 once at BAR0 +0x3808.** The
[host fixture](../../tools/test_pro112_attach.c) zeroes the shadow
and leaves word 4 unchanged. The Pro identity capture omitted this
word, so its hardware value is unknown. `pro112_synthetic_word4_once`
uses the same captured product and vendor as the preceding control.
It accepts no additional archive bytes.

The [wrapped accessor](../../tools/test_pro112_owner_d11pair.inc)
counts the actual 16-bit return to distinguish a zero reply from an
untouched slot. STA then requested word 5 at +0x380a. The owner refused
read 102 before the load. A return of any value there fails the test.

Both RP03 profiles matched the archived STA request order with 28
selectors, 24 PCI reads, 152 callbacks and zero timers. Both retained
the +0x3808 refusal as a separate control. Scratch was scrubbed, PCI
state stayed stable and the BARs remained unmapped.

## Synthetic R11 word 5

**Read 102 returned synthetic 0x0000 once at BAR0 +0x380a.** The
identity capture omitted word 5. Its hardware value remains unknown.
`pro112_synthetic_word5_once` takes the same captured IDs as the
word 4 control and uses the host fixture for both zeros. The wrapper
checks each address and counts each return separately. It fails if
STA receives any reply to read 103 at +0x380c.

Both RP03 profiles matched the archived STA request order. Each recorded
28 selectors, 24 PCI reads, 153 callbacks and zero timers. The owner
scrubbed scratch storage and confirmed stable PCI state and unmapped BARs.

## Synthetic R11 word 6

**Read 103 returned synthetic 0x0000 once at BAR0 +0x380c.** The
identity capture omitted word 6, so its hardware value remains unknown.
`pro112_synthetic_word6_once` uses the same archived inputs as the word 5
control. Words 4 through 6 match the zeros in the
[host fixture](../../tools/test_pro112_attach.c). The wrapped accessor
checks their addresses in order and requires exactly seven shadow
returns in total. It fails if read 104 at +0x380e returns any value.

Both RP03 profiles matched the archived STA request order. Each recorded
28 selectors, 24 PCI reads, 154 callbacks and zero timers. Scratch was
scrubbed, PCI state stayed stable and the BARs remained unmapped.

## Synthetic R11 word 7

**Read 104 returned synthetic 0x0000 once at BAR0 +0x380e.** The
identity capture omitted word 7, so its hardware value remains unknown.
`pro112_synthetic_word7_once` takes the same archived inputs as the
word 6 control. The [wrapped accessor](../../tools/test_pro112_owner_d11pair.inc)
checks the address of each halfword and counts eight returns, including
four consecutive synthetic zeros at words 4 through 7. STA requested
word 8 at +0x3810 next. The owner refused read 105 before loading it.

Both RP03 profiles matched the archived STA request order. Each recorded
28 selectors, 24 PCI reads, 155 callbacks and zero timers. The owner
scrubbed scratch storage and verified stable PCI state and unmapped BARs.

## Synthetic R11 word 8

**Read 105 returned synthetic 0x0000 once at BAR0 +0x3810.** The
identity capture omitted word 8, so its hardware value remains unknown.
`pro112_synthetic_word8_once` uses the same archived inputs as the word 7
control. The [wrapped accessor](../../tools/test_pro112_owner_d11pair.inc)
checks the exact address and counts each return separately, including
the five consecutive zeros at words 4 through 8. STA requested word 9
at +0x3812 next. The owner refused read 106 before loading it.

Both RP03 profiles matched the archived STA request order. Each recorded
28 selectors, 24 PCI reads, 156 callbacks and zero timers. Scratch was
scrubbed, PCI state stayed stable and the BARs remained unmapped.

## Synthetic R11 word 9

**Read 106 returned synthetic 0x0000 once at BAR0 +0x3812.** The
identity capture omitted word 9, so its hardware value remains unknown.
`pro112_synthetic_word9_once` uses the same captured product and vendor
as the word 8 control. The [wrapped accessor](../../tools/test_pro112_owner_d11pair.inc)
checks each address and counts ten halfword returns, including six
consecutive synthetic zeros at words 4 through 9. STA then requested
word 10 at +0x3814. The owner refused read 107 before loading it.

Both RP03 profiles matched the archived STA request order. Each recorded
28 selectors, 24 PCI reads, 157 callbacks and zero timers. The owner
scrubbed scratch storage and verified stable PCI state and unmapped BARs.

## Synthetic R11 word 10

**Read 107 returned synthetic 0x0000 once at BAR0 +0x3814.** The
identity capture omitted word 10, so its hardware value remains unknown.
`pro112_synthetic_word10_once` uses the same archived inputs as the word 9
control. The [wrapped accessor](../../tools/test_pro112_owner_d11pair.inc)
checks the address of each 16-bit request and counts eleven returns,
including seven consecutive synthetic zeros at words 4 through 10.
STA requested word 11 at +0x3816 next. The owner refused read 108 before
loading that halfword.

Both RP03 profiles matched the archived STA request order. Each recorded
28 selectors, 24 PCI reads, 158 callbacks and zero timers. The owner
scrubbed scratch storage and verified stable PCI state and unmapped BARs.

## Synthetic R11 word 11

**Read 108 returned synthetic 0x0000 once at BAR0 +0x3816.** The
identity capture omitted word 11, so its hardware value remains unknown.
`pro112_synthetic_word11_once` uses the same archived inputs as the
word 10 control. The [wrapped accessor](../../tools/test_pro112_owner_d11pair.inc)
checks each 16-bit address and counts twelve returns, including eight
consecutive synthetic zeros at words 4 through 11. STA then requested
word 12 at +0x3818. The owner refused read 109 before loading it.

Both RP03 profiles matched the archived STA request order. Each recorded
28 selectors, 24 PCI reads, 159 callbacks and zero timers. The owner
scrubbed scratch storage and verified stable PCI state and unmapped BARs.

## Synthetic R11 word 12

**Read 109 returned synthetic 0x0000 once at BAR0 +0x3818.** The
identity capture omitted word 12, so its hardware value remains unknown.
`pro112_synthetic_word12_once` uses the same archived inputs as the
word 11 control. The [wrapped accessor](../../tools/test_pro112_owner_d11pair.inc)
checks each 16-bit address and counts thirteen returns, including nine
consecutive synthetic zeros at words 4 through 12. STA then requested
word 13 at +0x381a. The owner refused read 110 before loading it.

Both RP03 profiles matched the archived STA request order. Each recorded
28 selectors, 24 PCI reads, 160 callbacks and zero timers. The owner
scrubbed scratch storage and verified stable PCI state and unmapped BARs.

## Synthetic R11 word 13

**Read 110 returned synthetic 0x0000 once at BAR0 +0x381a.** The
identity capture omitted word 13, so its hardware value remains unknown.
`pro112_synthetic_word13_once` uses the same archived inputs as the
word 12 control. The [wrapped accessor](../../tools/test_pro112_owner_d11pair.inc)
checks each 16-bit address and counts fourteen returns, including ten
consecutive synthetic zeros at words 4 through 13. STA then requested
word 14 at +0x381c. The owner refused read 111 before loading it.

Both RP03 profiles matched the archived STA request order. Each recorded
28 selectors, 24 PCI reads, 161 callbacks and zero timers. The owner
scrubbed scratch storage and verified stable PCI state and unmapped BARs.

## Synthetic R11 word 14

**Read 111 returned synthetic 0x0000 once at BAR0 +0x381c.** The
identity capture omitted word 14, so its hardware value remains unknown.
`pro112_synthetic_word14_once` uses the same archived inputs as the
word 13 control. The [wrapped accessor](../../tools/test_pro112_owner_d11pair.inc)
checks each 16-bit address and counts fifteen returns, including eleven
consecutive synthetic zeros at words 4 through 14. STA then requested
word 15 at +0x381e. The owner refused read 112 before loading it.

Both RP03 profiles matched the archived STA request order. Each recorded
28 selectors, 24 PCI reads, 162 callbacks and zero timers. The owner
scrubbed scratch storage and verified stable PCI state and unmapped BARs.

## Synthetic R11 word 15

**Read 112 returned synthetic 0x0000 once at BAR0 +0x381e.** The
identity capture omitted word 15, so its hardware value remains unknown.
`pro112_synthetic_word15_once` uses the same archived inputs as the
word 14 control. The [wrapped accessor](../../tools/test_pro112_owner_d11pair.inc)
checks each 16-bit address and counts sixteen returns, including twelve
consecutive synthetic zeros at words 4 through 15. STA then requested
word 16 at +0x3820. The owner refused read 113 before loading it.

Both RP03 profiles matched the archived STA request order. Each recorded
28 selectors, 24 PCI reads, 163 callbacks and zero timers. The owner
scrubbed scratch storage and verified stable PCI state and unmapped BARs.

## Synthetic R11 word 16

**Read 113 returned synthetic 0x0000 once at BAR0 +0x3820.** The
[host fixture](../../tools/test_pro112_attach.c) leaves bytes 32 and 33
at zero. The identity capture omitted word 16, so its hardware value
remains unknown.

`pro112_synthetic_word16_once` uses the same archived inputs as the
word 15 control. The [wrapped accessor](../../tools/test_pro112_owner_d11pair.inc)
checks each 16-bit address and counts seventeen returns, including thirteen
consecutive synthetic zeros at words 4 through 16. STA then requested
word 17 at +0x3822. The owner refused read 114 before loading it.

Both RP03 profiles matched the archived STA request order. Each recorded
28 selectors, 24 PCI reads, 164 callbacks and zero timers. The owner
scrubbed scratch storage and verified stable PCI state and unmapped BARs.

## Synthetic R11 word 17

**Read 114 returned synthetic 0x0000 once at BAR0 +0x3822.** The
[host fixture](../../tools/test_pro112_attach.c) leaves bytes 34 and 35
at zero. The identity capture omitted word 17, so its hardware value
remains unknown.

`pro112_synthetic_word17_once` uses the same archived inputs as the
word 16 control. The [wrapped accessor](../../tools/test_pro112_owner_d11pair.inc)
checks each 16-bit address and counts eighteen returns, including fourteen
consecutive synthetic zeros at words 4 through 17. STA then requested
word 18 at +0x3824. The owner refused read 115 before loading it.

Both RP03 profiles matched the archived STA request order. Each recorded
28 selectors, 24 PCI reads, 165 callbacks and zero timers. The owner
scrubbed scratch storage and verified stable PCI state and unmapped BARs.

## Synthetic R11 word 18

**Read 115 returned synthetic 0x0000 once at BAR0 +0x3824.** The
[host fixture](../../tools/test_pro112_attach.c) leaves bytes 36 and 37
at zero. The identity capture omitted word 18, so its hardware value
remains unknown.

`pro112_synthetic_word18_once` uses the same archived inputs as the
word 17 control. The [wrapped accessor](../../tools/test_pro112_owner_d11pair.inc)
checks each 16-bit address and counts nineteen returns, including fifteen
consecutive synthetic zeros at words 4 through 18. STA then requested
word 19 at +0x3826. The owner refused read 116 before loading it.

Both RP03 profiles matched the archived STA request order. Each recorded
28 selectors, 24 PCI reads, 166 callbacks and zero timers. The owner
scrubbed scratch storage and verified stable PCI state and unmapped BARs.

## Synthetic R11 word 19

**Read 116 returned synthetic 0x0000 once at BAR0 +0x3826.** The
[host fixture](../../tools/test_pro112_attach.c) leaves bytes 38 and 39
at zero. The identity capture omitted word 19, so its hardware value
remains unknown.

`pro112_synthetic_word19_once` uses the same archived inputs as the
word 18 control. The [wrapped accessor](../../tools/test_pro112_owner_d11pair.inc)
checks each 16-bit address and counts twenty returns, including sixteen
consecutive synthetic zeros at words 4 through 19. STA then requested
word 20 at +0x3828. The owner refused read 117 before loading it.

Both RP03 profiles matched the archived STA request order. Each recorded
28 selectors, 24 PCI reads, 167 callbacks and zero timers. The owner
scrubbed scratch storage and verified stable PCI state and unmapped BARs.

## Synthetic R11 word 20

**Read 117 returned synthetic 0x0000 once at BAR0 +0x3828.** The
[host fixture](../../tools/test_pro112_attach.c) leaves bytes 40 and 41
at zero. The identity capture omitted word 20, so its hardware value
remains unknown.

`pro112_synthetic_word20_once` uses the same archived inputs as the
word 19 control. The [wrapped accessor](../../tools/test_pro112_owner_d11pair.inc)
checks each 16-bit address and counts twenty-one returns, including seventeen
consecutive synthetic zeros at words 4 through 20. STA then requested
word 21 at +0x382a. The owner refused read 118 before loading it.

Both RP03 profiles matched the archived STA request order. Each recorded
28 selectors, 24 PCI reads, 168 callbacks and zero timers. The owner
scrubbed scratch storage and verified stable PCI state and unmapped BARs.

## Synthetic R11 word 21

**Read 118 returned synthetic 0x0000 once at BAR0 +0x382a.** The
[host fixture](../../tools/test_pro112_attach.c) leaves bytes 42 and 43
at zero. The identity capture omitted word 21, so its hardware value
remains unknown.

`pro112_synthetic_word21_once` uses the same archived inputs as the
word 20 control. The [wrapped accessor](../../tools/test_pro112_owner_d11pair.inc)
checks each 16-bit address and counts twenty-two returns, including eighteen
consecutive synthetic zeros at words 4 through 21. STA then requested
word 22 at +0x382c. The owner refused read 119 before loading it.

Both RP03 profiles matched the archived STA request order. Each recorded
28 selectors, 24 PCI reads, 169 callbacks and zero timers. The owner
scrubbed scratch storage and verified stable PCI state and unmapped BARs.

## Synthetic R11 word 22

**Read 119 returned synthetic 0x0000 once at BAR0 +0x382c.** The
[host fixture](../../tools/test_pro112_attach.c) leaves bytes 44 and 45
at zero. The identity capture omitted word 22, so its hardware value
remains unknown.

`pro112_synthetic_word22_once` uses the same archived inputs as the
word 21 control. The [wrapped accessor](../../tools/test_pro112_owner_d11pair.inc)
checks each 16-bit address and counts twenty-three returns, including nineteen
consecutive synthetic zeros at words 4 through 22. STA then requested
word 23 at +0x382e. The owner refused read 120 before loading it.

Both RP03 profiles matched the archived STA request order. Each recorded
28 selectors, 24 PCI reads, 170 callbacks and zero timers. The owner
scrubbed scratch storage and verified stable PCI state and unmapped BARs.

## Synthetic R11 word 23

**Read 120 returned synthetic 0x0000 once at BAR0 +0x382e.** The
[host fixture](../../tools/test_pro112_attach.c) leaves bytes 46 and 47
at zero. The identity capture omitted word 23, so its hardware value
remains unknown.

`pro112_synthetic_word23_once` uses the same archived inputs as the
word 22 control. The [wrapped accessor](../../tools/test_pro112_owner_d11pair.inc)
checks each 16-bit address and counts twenty-four returns, including twenty
consecutive synthetic zeros at words 4 through 23. STA then requested
word 24 at +0x3830. The owner refused read 121 before loading it.

Both RP03 profiles matched the archived STA request order. Each recorded
28 selectors, 24 PCI reads, 171 callbacks and zero timers. The owner
scrubbed scratch storage and verified stable PCI state and unmapped BARs.

## Synthetic R11 word 24

**Read 121 returned synthetic 0x0000 once at BAR0 +0x3830.** The
[host fixture](../../tools/test_pro112_attach.c) leaves bytes 48 and 49
at zero. The identity capture omitted word 24, so its hardware value
remains unknown.

`pro112_synthetic_word24_once` uses the same archived inputs as the
word 23 control. The [wrapped accessor](../../tools/test_pro112_owner_d11pair.inc)
checks each 16-bit address and counts twenty-five returns, including
twenty-one consecutive synthetic zeros at words 4 through 24. STA then
requested word 25 at +0x3832. The owner refused read 122 before loading it.

Both RP03 profiles matched the archived STA request order. Each recorded
28 selectors, 24 PCI reads, 172 callbacks and zero timers. The owner
scrubbed scratch storage and verified stable PCI state and unmapped BARs.

## Synthetic R11 words 25 to 63

**One replay returned 39 additional synthetic zeros and stopped before
the signature.** The word 24 control still refuses +0x3832. With the
same archived inputs, `pro112_before_r11_signature_once` permits one
16-bit read per word in ascending order, beginning at +0x3832 (read 122)
and ending at +0x387e (read 160). The D11 core and wrapper stay selected.
The [owner](../../kernel/diagnostics/pro112_owner.c) compares the address
of read 161 with +0x3880 and refuses it before loading the halfword.

The [plain 234-word fixture](../../tools/test_pro112_attach.c) leaves
bytes 50–127 at zero. Word 63 carries a short-image footer only in the
separate nested-checksum tests. The card's values for words 25–63
remain unknown. The full-image validation wiped its scratch copy.

This control ends with 211 callbacks. Only the product and vendor
at words 2 and 3 enter it from the identity capture.

## R11 signature and board revision

**STA read the two verified halfwords and continued in order.**
The new `pro112_before_r11_mac_once` replay returns 0x0634 at +0x3880
(word 64, read 161) and 0x2420 at +0x3882 (word 65, read 162).
The [two-pass identity check](../../kernel/diagnostics/pro112_boardid.inc)
requires the exact signature on each pass and logs both revision samples.
The signature is established by that successful check. The log contains
no separate raw signature field. The independent [full R11 check](../../kernel/diagnostics/pro112_r11.h)
requires both values, the product and vendor, format 11 and a valid CRC.
The archive reader checks both captures before appending the four bytes
`34 06 20 24` to the earlier input. The word 72 control and both
station variants require this extension, including the full-image runs.
Earlier stops reject it.

Reads 163–168 return synthetic 0x0000 for words 66–71, matching bytes
132–143 in the [plain fixture](../../tools/test_pro112_attach.c).
The card's values for these six words remain unknown. The fixture begins
its optional station address at word 72. Although the request is still a
sequential 16-bit read, the data now depend on the station identity.
The owner checks the request at +0x3890 and refuses it before the load.
No station address enters this replay. Continuing the read sequence
does not establish that STA has validated the complete image. This
control ends with 219 callbacks.

## R11 station address comparison

**The station address changed two replies and left the request sequence
unchanged through the footer request.** Both modes of
`pro112_before_r11_footer_once` take the same verified input as the
word 72 control. The only option selects one of two fixed RAM fixtures.
Neither accepts a card address or additional image bytes.

| Word | Read | BAR0 | Synthetic station | Empty station |
| --- | --- | --- | --- | --- |
| 72 | 169 | +0x3890 | 0x0200 | 0x0000 |
| 73 | 170 | +0x3892 | 0x0000 | 0x0000 |
| 74 | 171 | +0x3894 | 0x0001 | 0x0000 |
| 75–232 | 172–329 | +0x3896 to +0x39d0 | 158 synthetic zeros | 158 synthetic zeros |
| 233 | 330 | +0x39d2 | Refused before load | Refused before load |

The [plain 234-word fixture](../../tools/test_pro112_attach.c) sets
bytes 145 and 148 to 2 and 1 for the populated variant. The empty
variant leaves all six bytes zero. Word 219 is zero in both images.
Only the nested 220-word fixture puts a footer there. The actual card
values for words 72–232 are outside the archived identity evidence.

These two controls stop before supplying word 233. Each records
28 selector requests and 380 callbacks with D11 still selected.

The separate [hosted descriptor tests](../../tools/test_pro112_base_cases.inc)
use complete fixtures with a CRC computed for each variant. Both read
234 words. With the empty address STA reports error 22 before the query
and frees all nine allocations. With the populated address it queries
the identity, detaches and frees all ten. This difference appears later
in the hosted attachment path. The bounded owner reaches neither outcome.

## R11 footer and selector 29

**Both images completed read 330. STA then requested ChipCommon at
PCI +0x80. The [owner](../../kernel/diagnostics/pro112_owner.c) refused
that request before changing either window.** The D11 core remained
0x18001000 and its wrapper remained 0x18101000.

| Station fixture | CRC byte | Final bytes in read order | Word 233 at +0x39d2 | Full-image residue |
| --- | --- | --- | --- | --- |
| Populated | 0x43 | `0b 43` | 0x430b | 0x9f |
| Empty | 0xd5 | `0b d5` | 0xd50b | 0x9f |

`pro112_before_selector29_once` feeds words 0–232 in little-endian
order followed by format byte 0x0b. It starts at 0xff, feeds each byte
low bit first into a left-shifting CRC register with polynomial 0xd5,
then reverses and complements the result. Both CRCs are synthetic.
No external checksum or station bytes enter the replay.

The independent [R11 validator](../../kernel/diagnostics/pro112_r11.h)
shifts right with reflected polynomial 0xab. It checks the complete
468-byte image in private RAM before the first shadow reply and again
from the returned words. The [host test](../../tools/test_pro112_owner.c)
tries all 256 check bytes against each returned prefix. Exactly one
passes per variant. Exchanging the two checksums fails, as does every
single-bit mutation of the format or CRC. The two complete images differ
only at words 72, 74 and 233. These two controls stop at selector 29
with 382 callbacks, preserving the D11 selection.

## ChipCommon return and ChipControl write refusal

**Both station fixtures reached the same first write request after 330
reads. Neither executed the store.** The
[owner](../../kernel/diagnostics/pro112_owner.c) checks the completed
R11 image, retires its private shadow bytes and models the two selectors
in its private PCI copy. The physical PCI snapshot remains unchanged.

| STA request | Requested operation | Verified state |
| --- | --- | --- |
| 29 | PCI +0x80, 0x18000000 | ChipCommon primary selected, D11 wrapper still at 0x18101000 |
| 30 | PCI +0x70, 0x18100000 | ChipCommon primary and first wrapper selected |
| BAR access 331 | ChipCommon +0x28, W4 0x00000000 | Interrupted before the store, zero completed BAR writes |

The Pro's two-pass EROM capture identifies ChipCommon revision 43.
Word 3 is 0x18000005 and word 6 is 0x181000c5. The later descriptor at
word 7 selects a second wrapper, 0x18105000, which is invalid for this
request. The owner checks the fixed targets against the descriptors.
It rejects an intervening access or reuse of the legacy +0xac selector.

The earlier hosted traces for the Ubuntu, warm and cold PCI inputs
use synthetic 0x12340000 for the ChipControl read. They agree on the
selectors, write offset and width. The new replay uses the measured
zero at read 96 and requires that exact value on the attempted write.
The [adapter](../../kernel/diagnostics/bcm4360_sta.c) records the attempt
and interrupts all owner writes unconditionally, including matching
echoes. Matching read and write values do not prove a hardware store
would have no side effects.

A separate local test changed only the value returned to STA after
the owner verified zero at read 96. It tried zero, all ones, both
alternating bit patterns, 0x12340000 and every single bit set or
cleared. STA proposed exactly the supplied value in all 69 cases
for each station fixture and RP03 profile. Only zero met the owner's
expected stop. All 276 attempts per build were refused. The normal
and sanitized tests kept both simulated BARs inaccessible from the
return of selector 30 through the adapter's interruption.

A second local check tried every aligned byte, halfword and word
destination on the first 4 KiB page. For each width it also changed
each of the 64 address bits in turn starting at +0x28. All 7,360
attempts per fixture and profile were interrupted. Only the four-byte
request at the exact ChipControl address met the expected stop, even
when a different address had the same low 32 bits.

## Suppressing the first store in the hosted query

**The requested operations stayed identical when the host skipped
the ChipControl assignment.** The [host experiment](../../tools/test_pro112_echo.inc)
keeps the adapter budget and equality check and makes the page read-only
until STA requests selector 31. The store control checks the actual RAM
assignment. The two bounded owner stops at 331 remain separate.

The [comparison](../../tools/pro112_echo.py) checks the ordered BAR
requests, PCI reads and PCI writes in fresh processes. It uses the
captured Ubuntu zero and the earlier synthetic 0x12340000 in turn.
Only read 96 and request 331 changed between those two inputs. The
driver selected the following sequence after the echo in all eight runs.

| Event | Request or reply |
| --- | --- |
| Selectors 31 and 32 | D11 0x18001000 and wrapper 0x18101000 |
| PCI read 25 | +0x2c returned 0x0134106b between requests 32 and 33 |
| Selectors 33 and 34 | ChipCommon 0x18000000 and wrapper 0x18100000 |
| BAR 332 and 333 | Four-byte zero writes at +0x58 and +0x5c |
| Selectors 35–38 | D11 pair, then ChipCommon pair again |
| BAR 334 and 335 | Synthetic zero read at +0x600 and a request to write 0x200 |

The subsystem read is absent from a log that records only PCI writes.
The PCI product 0x0134 and R11 product 0x0112 retain their separate
roles. The PMU control reply at +0x600 is independent of the measured
PMU capabilities at +0x604.

| Station fixture | BAR requests | PCI reads / writes | RAM stores with / without echo | Result |
| --- | ---: | ---: | ---: | --- |
| Populated | 820 | 34 / 131 | 213 / 212 | Ubuntu identity matched, detached, ten rings freed |
| Empty | 785 | 28 / 127 | 202 / 201 | Error 22 before query, nine rings freed |

Only the station halfwords at reads 169 and 171 and CRC at 330
differed in the common 940 events. Both variants reached all 59
isolated DMA probes. An empty address therefore provides no early
DMA protection. All 472 injected interruptions matched the corresponding
uninterrupted prefixes. Each stopped before query and detach, with no
DMA grant, packet mapping or retry. The normal and sanitized host
builds agreed. This comparison cannot establish hardware side effects.

## Protected continuation to PMU control

The [Linux test](../../tools/test_pro112_owner_after.inc) uses the
same verified inputs as the write refusal. After selector 30 it makes
the 32 KiB register array and the 2 MiB device RAM array inaccessible.
STA can still allocate from the separate CPU pool. A test wrapper
checks the exact requests in order, tracks its own selector pair,
supplies PCI read 25 from the saved endpoint and consumes the three
attempted writes at +0x28, +0x58 and +0x5c without accessing either
array. The last stop is the **unanswered** read at +0x600. No PMU
control value is inferred from +0x604.

Each of the 13 events from the first write through that read is a
separate stopping point in a fresh child. The test passes the last
request through to the unchanged adapter for refusal. Only the original
stop at 331 can yield a successful owner receipt. The other 12 are
deliberately outside that policy. The owner's PCI copy still selects
ChipCommon. Its receipt always accounts for 330 completed BAR reads,
zero completed BAR writes and no DMA. Page access returns only after
interruption for the owner to check and erase the scratch storage.

Between selector 32 and PCI read 25, STA requests two more allocations
and frees two blocks. The pool cursor never moves back on a free.

| Event | Bytes outstanding | Pool high-water mark |
| --- | ---: | ---: |
| Through selector 32 | 3,088 | 7,264 |
| Allocate 4,096 | 7,184 | 11,376 |
| Allocate 3,179 | 10,363 | 14,571 |
| Free 4,096 | 6,267 | 14,571 |
| Free earlier 768 | 5,499 | 14,571 |

For each allocation, a null return and a separate real allocator
refusal both led to error 1, no PCI read 25 and zero bytes outstanding.
The refusal test requests the full capacity of an already occupied
pool. In contrast, directly interrupting at PCI read 25 leaves 5,499
bytes outstanding for the owner to scrub. Scrubbing does not establish
that STA performed its own cleanup.

Both station fixtures on each RP03 profile ran the 13 stops and four
allocation failures with a stable exit and eleven changed exits apiece.
All 816 children agreed across normal and sanitized builds. Separate
checks on copies reject each changed bit in the address, width, value,
primary and wrapper and every wrong operation type.

## PMU control views and fixed-page diagnostic

The [BCMA register definitions](https://github.com/torvalds/linux/blob/v6.12/include/linux/bcma/bcma_driver_chipcommon.h#L321-L336)
place control at +0x600 and capabilities at +0x604. The
[PCI host driver](https://github.com/torvalds/linux/blob/v6.12/drivers/bcma/host_pci.c#L22-L36)
uses the fourth 4 KiB window for ChipCommon. Thus +0x3600 is the
fixed control address. The archived +0x3604 value 0x10a22b11 only
identifies the capability profile.

Use `make test-pro112-pmu-views-local` with the same private inputs as
`test-pro112-query-local`. Each fresh process uses a synthetic word from
zero, all ones, two alternating patterns and all single-bit changes to
zero or all ones. Both station fixtures and both ChipControl store
policies run against four models. The split model returns zero on the
fixed page, the frozen model always returns the input, the shared
model reflects writes across both views and the fourth model clears
the update bit after each fixed-page write. These are hypotheses.

| BAR requests | Observed driver behavior in RAM |
| --- | --- |
| 334–335 | Read +0x600 and request the input OR 0x200 (NOILPONW) |
| 350–352 | Read +0x3600, request the reply OR 0x400 (PLL update), read back |
| 359–361 | Repeat the fixed-page sequence using the new reply |

All 1,088 traces matched the independently predicted eight values and
the rest of their zero-input traces, including the exit results. This
held with ASan/UBSan on the second archived profile. Even when a bit
was already set, the driver requested a write. The experiment does
not establish live readback, PLL completion or the effect of omission.

Build with `make test-pro112-pmuctl pro112-pmuctl` and select only
`SRVROS_PRO112_PMUCTL=1` for Retina qualification. This opt-in image
uses the existing PCI Command fence. Each of two passes checks the
chip ID, EROM pointer, capability, extended capability and local PMU
capabilities before the 32-bit control load. It rechecks the pointer
and ID in reverse order. The two replies must agree and must differ
from 0xffffffff and 0xdeadbeef. Zero is allowed. All 16 loads stay on
the fixed page. No selector or MMIO write is issued.

After collection, run `python3 -B tools/pro112_pmuctl.py SESSION`.
The decoder checks the two snapshots, exact offset and width, profile,
fence and teardown. A pre-attachment sample cannot establish the later
readbacks after STA has requested changes. The bounded owner continues
to refuse the first store at 331.

## Measured warm PMU control

On 23 December release `f7de595a4c9ee2d2` read **0x01770381** twice at
fixed +0x3600 before attachment. The +0x3604 guard was 0x10a22b11.
NOILPONW was set and PLL update was clear. Both snapshots agreed.
Only the fixed window was sampled, before any STA requests.

Add `PRO112_PMUCTL_SESSION="$pmu"` to either
`make test-pro112-pmu-views-local` or `make test-pro112-after-echo-local`
with the usual local archives. The decoder checks the fence, interrupt
and remapper samples, cleanup and the exact measured pair. The clock
and PMU sessions must both have RP03 0x11000e. The protected test
also requires a matching ChipControl session. The 0x10000e profile
retains the original stops without this input.

The extra 16 full traces assume that banked +0x600 initially returns
the fixed sample. STA requested the unchanged 0x01770381 at BAR 335.
With the frozen, shared and clear-update models, both later fixed
writes requested 0x01770781. Only the shared model retained bit 0x400
on readback. The split control case used zero on the fixed page and
requested 0x400 there. All other events matched the respective zero
traces. These results cannot establish the effects of a physical store.

The measured replay supplies exactly one reply after selector 30 to a
BAR read, at request 334. One stop refuses the echo at 335. Later
stops suppress it and follow selectors 39–52, selecting D11, ChipCommon,
D11, ChipCommon, D11, D11 again and ChipCommon. The first attempt
to model the next BAR request directly caught the missing selectors.
The last stop refuses the four-byte read at +0x608 (BAR 336). This
run preceded the fixed status sample. Both simulated BARs stayed inaccessible.
The 16 additional stops, two station fixtures and 12 exit variations
added 384 cases. All 1,200 protected cases and 1,104 full traces
agreed in normal and ASan/UBSan builds of the host code.

### Synthetic PMU status branches

A separate sweep varies only the +0x608 reply, using the same 68
patterns as the control sweep. An exploratory run of the zero-status
script stopped on an unexpected write in 34 cases. The protected
test now checks both paths up to BAR request 337 for both stations.

| Bit 0x100 of synthetic status | Selector requests after 336 | Refused request at 337 |
| --- | --- | --- |
| Clear in 34 inputs | 53–58 select D11, ChipCommon, ChipCommon | Read four bytes at +0x1e0 |
| Set in 34 inputs | None | Write 0x80000000 at +0x66c |

For zero and 0x100, each intervening selector and each final request
also gets all eleven exit changes. The other 66 cases per station
stop at 337 with a stable exit. These 324 additional cases bring
the protected total to 1,524. No +0x66c store is consumed and no
+0x1e0 reply is supplied. The observed split applies to the tested
patterns. It gives no basis for assuming zero on the card.

### Fixed PMU status diagnostic

The [BCMA header](https://github.com/torvalds/linux/blob/v6.12/include/linux/bcma/bcma_driver_chipcommon.h#L337-L344)
defines bit 0x100 of PMU status as external low-power oscillator
availability. The [Linux crystal measurement path](https://github.com/torvalds/linux/blob/v6.12/drivers/bcma/driver_chipcommon_pmu.c#L53-L70)
reads that bit before requesting measurement at
[+0x66c](https://github.com/torvalds/linux/blob/v6.12/include/linux/bcma/bcma_driver_chipcommon.h#L366-L369).
This agrees with the synthetic STA split. Neither source establishes
the installed oscillator state or guarantees that a load will return.

Use `make test-pro112-pmustat pro112-pmustat` and
`SRVROS_PRO112_PMUSTAT=1 tools/trial qualify retina` for host and VM
checks. The separate image uses the same PCI Command fence as the
control diagnostic. Each pass requires the ID, EROM pointer, both
ChipCommon capability fields, PMU capabilities and the previously
measured control word 0x01770381. It reads a single aligned dword
at fixed BAR0 +0x3608 and checks the pointer and ID again. Require
18 loads, unchanged selectors, equal valid samples, verified teardown
and matching boot and exit records. No access to +0x66c, no MMIO
writes and no attachment. A refusal is an incomplete observation.

For a separately authorized physical run use
`python3 -B tools/pro112_pmustat.py SESSION` on the saved session.
Keep the full word, including watchdog reset and interrupt pending
bits. Neither bit proves recovery or interrupt isolation. Even a stable
pre-attachment value may change before STA reaches request 336.

### Measured warm status and clock paths

Release `47fe284b4349a043` read **0x0000002e** twice at +0x3608.
Bit 0x100 was clear. Neither sample indicated watchdog reset or a
pending interrupt. Both passes observed control 0x01770381. The PCI
fence and cleanup verified. This is a pre-attachment measurement of
the fixed page. Its use for the later banked read is a hypothesis.

Add both `PRO112_PMUCTL_SESSION="$pmu"` and
`PRO112_PMUSTAT_SESSION="$statdir"` to the private
`test-pro112-after-echo-local` and `test-pro112-pmu-views-local`
targets with the warm clock archive. The decoder verifies the separate
control and status sessions and requires RP03 0x11000e and the exact
measured pair. The original synthetic and unanswered stops still run.

In the protected replay, supplying 0x2e at request 336 led to
selectors 53–58 and a four-byte read of ChipCommon +0x1e0 at 337.
The first series stops before that read. The second series varies
only the synthetic clock reply. The [BCMA clock definitions](https://github.com/torvalds/linux/blob/v6.12/include/linux/bcma/bcma_regs.h#L4-L18)
identify bit 0x20000 as high-throughput clock availability (HAVEHT).

| Synthetic clock word | Selectors after 337 | Refused BAR request 338 |
| --- | --- | --- |
| HAVEHT clear in 34 inputs | None | Read four bytes at fixed +0x3660, PLL control address |
| HAVEHT set in 34 inputs | 59–62 select D11 then ChipCommon | Write 6 at +0x620, PMU resource table selector |

These [two register offsets](https://github.com/torvalds/linux/blob/v6.12/include/linux/bcma/bcma_driver_chipcommon.h#L350-L364)
belong to ChipCommon. A later +0x1e0 access with D11 selected cannot
supply this clock word. No pre-attachment clock value has been verified.

Each station adds 84 stops through request 337, 72 stops for the two
minimal clock inputs and 66 final stops for the other patterns.
All 1,968 cases matched across normal and sanitized builds. Both
simulated BARs remained inaccessible through the interruption. The
unchanged owner still refuses the first write at 331.

### Clock-dependent query and interruption checks

In the complete host model the same 0x2e input is paired with
synthetic clock replies of zero and 0x20000. With HAVEHT set, STA
omitted ten reads and five writes at positions 338–352 in the
clock-zero trace. These comprised two PLL address/data sequences
and the first fixed PMU update. STA still requested the resource
selector, later PLL writes and the second fixed update. In the shared
model the next fixed control read therefore returned 0x01770381
instead of the earlier update's 0x01770781.

The first exploratory run stopped at the PHY check because it expected
request 456. The harness now checks 441 with HAVEHT and 456 without.
The first radio check likewise moves from 657 to 642. The expected
PHY and radio values are identical on both paths.

| Clock reply | BAR requests, populated / empty | First D11 DMA probe | Last D11 DMA probe |
| --- | --- | --- | --- |
| 0 | 820 / 785 | 677 | 738 |
| 0x20000 | 805 / 770 | 662 | 723 |

Both paths attempted the same 59 probes. The populated station
matched the Ubuntu query and released ten rings. The empty station
returned error 22 before the query. The test compares all events
including PCI requests, offsets, values and teardown. It also injects
each probe interruption separately for both stations, both ChipControl
policies, four PMU views and both clock replies. All 1,888 interruptions
matched their path's expected prefix. A fixed cutoff at 677 would already be late
on the HAVEHT path. Neither path established a physical clock state,
hardware isolation or safe rollback.

### Fixed ChipCommon clock diagnostic

The [BCMA PCI implementation](https://github.com/torvalds/linux/blob/v6.12/drivers/bcma/host_pci.c#L23-L34)
uses the fourth 4 KiB page for ChipCommon. Adding
[CLKCTLST +0x1e0](https://github.com/torvalds/linux/blob/v6.12/include/linux/bcma/bcma_regs.h#L4-L20)
gives **BAR0 +0x31e0**. The D11 primary window remains at 0x18001000.
Reading +0x1e0 through that window would sample a different core.

Build with `make test-pro112-ccclock pro112-ccclock` and rehearse with
`SRVROS_PRO112_CCCLOCK=1 tools/trial qualify retina`. The separate
diagnostic reuses the PCI fence and read-only BAR mapping. Each of
two passes uses the following aligned 32-bit loads in order.

| BAR0 offsets | Required result |
| --- | --- |
| +0x3000, +0x30fc | Chip ID 0x15034360 and EROM pointer 0x1810a000 |
| +0x3004, +0x30ac, +0x3604 | Capabilities 0x58680001, 3 and 0x10a22b11 |
| +0x3600, +0x3608 | PMU control 0x01770381 and status 0x0000002e |
| +0x31e0 | Clock word, identical on both passes. Reject 0xffffffff and 0xdeadbeef. |
| +0x30fc, +0x3000 | Original pointer and ID in reverse order |

Run `python3 -B tools/pro112_ccclock.py SESSION` on the saved session.
Require both boot and exit records to match, 20 total loads, no selector
or MMIO writes, both mappings absent and three page tables freed. The
two guarded pass intervals must be ordered between the delayed hold
check and the exit check. They include validation work and cannot
measure individual load latency or bound a stalled read. The decoder
also reports the gap from the last pre-fence remapper observation.

Keep the entire word. HAVEHT (0x20000) selected the modeled path at
337. A request for HT (0x10), forcing HT (0x2) and running the backplane
on HT (0x80000) are distinct. A stable pre-attachment sample cannot
predict whether the clock will change before the later banked read.
No PLL or resource selector access, clock request or DMA grant follows.

### Measured ChipCommon clock

On the warm run of `052bb7054f4b4de8` both guarded passes read
**0x01030000**. Both PMU guards matched. The first pass ran from
322,842 to 324,529 µs and the second from 324,530 to 326,216 µs.
These are pass intervals including identity, mapping and PCI checks.

| [Clock field](https://github.com/torvalds/linux/blob/v6.12/include/linux/bcma/bcma_regs.h#L4-L20) | Both passes |
| --- | --- |
| ALP and HT available | Both set |
| Force HT and request HT availability | Both clear |
| Backplane on ALP or HT | Both clear |
| External resource request and status | 0 and 1 respectively |

The original receipt retained 0x01000000 in the remaining bits.
The extended decoder separates the external resource fields. It
does not identify the resource or infer the running backplane clock.

For both private replay targets above, add
`PRO112_CCCLOCK_SESSION="$clockstatus"` to the warm control and status
archives. The reader requires matching RP03 0x11000e, PMU control
0x01770381, status 0x2e and the entire clock word. A synthetic
HAVEHT-only word cannot substitute for a measured archive.

Assuming the later banked read agrees, the protected test stops at
each of selectors 59–62 and the four-byte write of 6 at +0x620.
Two station inputs and twelve exit states add 120 stops. The first
native BAR store is still refused at 331. In the complete RAM model
the [resource selector and timer](https://github.com/torvalds/linux/blob/v6.12/include/linux/bcma/bcma_driver_chipcommon.h#L350-L353)
requests are consecutive. STA asks to write 0x200001 to +0x628
before later PLL programming. No read of the previous selector
or timer value intervenes. The sequence cannot establish rollback.

All 16 measured-word traces agreed with the 0x20000 model except for
the clock reply. The first D11 DMA probe remained at request 662.
The 59 interruptions per trace matched all 944 expected prefixes.
Across all PMU and clock inputs, normal and sanitized host builds
agreed on 1,152 complete traces, 2,088 protected cases and 2,832
interruptions with the measured PMU pair.

### Resource selector, timer and PLL delivery

**The control reply did not distinguish a missed selector or data write
in the replay.** With the measured clock input above, STA requested
six consecutive writes before reading the fixed control page. Both
PLL data words were identical. Their destinations depended on which
address request reached the modeled device.

| BAR request | Four-byte operation | Offset | Value or protected result |
| --- | --- | --- | --- |
| 338 | Write resource table index | +0x620 | 6 |
| 339 | Write resource up/down timer | +0x628 | 0x00200001 |
| 340, 341 | Write PLL address, then data | +0x660, +0x664 | 6, then 0x09048562 |
| 342, 343 | Write PLL address, then data | +0x660, +0x664 | 14, then 0x09048562 |
| 344 | Read fixed PMU control | +0x3600 | Synthetic input |
| 345 | Write control with PLL update bit | +0x3600 | Input OR 0x400 |
| 346 | Read control again | +0x3600 | Synthetic reply |
| 347 | Read maximum resource mask | +0x61c | Refused before answering |

Names follow the [BCMA ChipCommon register definitions](https://github.com/torvalds/linux/blob/v6.12/include/linux/bcma/bcma_driver_chipcommon.h#L321-L364).
The indexed timer differs from the free-running PMU timer at +0x614.
No measurement establishes the identity of resource 6, timer units,
the physical PLL targets or lock. Even if a control read orders
[posted PCI writes](https://docs.kernel.org/driver-api/device-io.html#accessing-the-device),
its value alone cannot certify those effects.

The [protected continuation](../../tools/test_pro112_owner_after.inc)
keeps both simulated BARs inaccessible and suppresses each store.
It checks the expected index at the data callback, including single-bit
changes to the saved index. The measured profile adds nine stops at
339–347 with twelve exit conditions for each of two station fixtures.
For each station, 68 inputs at 344 produced the expected update request.
Holding 344 at 0x01770381, all 68 replies at 346, including zero and
all ones, reached 347. These 488 additional cases bring the protected
total to 2,576. The original owner still refuses request 331.

The complete RAM query independently varies delivery of the seven
stores. In the private PMU views target with all three archives,
bits 0–5 of the loss mask suppress requests 338–343 in order and bit 6
suppresses 345. The [bank model](../../tools/test_pro112_resources.h)
starts with a synthetic stale index of zero and reports the selected
indices and target masks separately from the STA trace. The
[Python comparison](../../tools/pro112_echo.py) checks every request,
reply, store count, terminal result and target mask.

* Across 128 masks, two station fixtures, two echo policies and four
  PMU models, all 2,048 traces matched predictions, including the 16
  controls. Omitting 338 sent the timer word to the stale index.
  Omitting 342 sent both PLL words to index 6 and left 14 untouched.
* Omitting any subset of 338–343 changed no control reply. Omitting
  345 changed reply 346 only in the shared model, from 0x01770781
  to 0x01770381. The next request stayed the same.
* Even omitting all seven writes left the synthetic station's Ubuntu
  identity match and the empty station's error 22 intact. The full
  model supplies subsequent replies independently of bank effects.
  This is a limitation of identity-based validation. It says nothing
  about how the physical card responds to a lost or delayed write.

See the [interruption and recovery checks](macbookpro11-2-bcm4360-reset-trial.md#indirect-pmu-stores)
before extending this path.

## Shadow replay stops

Each replay retains all preceding replies and stops at the next request.

| Added shadow words | BAR0 offset | Reply | Source | Completed reads | Refused at |
| --- | --- | --- | --- | --- | --- |
| None | — | — | D11 pair control | 96 | +0x3800 |
| 0 | +0x3800 | 0x0001 | Synthetic | 97 | +0x3802 |
| 1 | +0x3802 | 0x0000 | Synthetic | 98 | +0x3804 |
| 2 | +0x3804 | 0x0112 | Captured product | 99 | +0x3806 |
| 3 | +0x3806 | 0x106b | Captured vendor | 100 | +0x3808 |
| 4 | +0x3808 | 0x0000 | Synthetic | 101 | +0x380a |
| 5 | +0x380a | 0x0000 | Synthetic | 102 | +0x380c |
| 6 | +0x380c | 0x0000 | Synthetic | 103 | +0x380e |
| 7 | +0x380e | 0x0000 | Synthetic | 104 | +0x3810 |
| 8 | +0x3810 | 0x0000 | Synthetic | 105 | +0x3812 |
| 9 | +0x3812 | 0x0000 | Synthetic | 106 | +0x3814 |
| 10 | +0x3814 | 0x0000 | Synthetic | 107 | +0x3816 |
| 11 | +0x3816 | 0x0000 | Synthetic | 108 | +0x3818 |
| 12 | +0x3818 | 0x0000 | Synthetic | 109 | +0x381a |
| 13 | +0x381a | 0x0000 | Synthetic | 110 | +0x381c |
| 14 | +0x381c | 0x0000 | Synthetic | 111 | +0x381e |
| 15 | +0x381e | 0x0000 | Synthetic | 112 | +0x3820 |
| 16 | +0x3820 | 0x0000 | Synthetic | 113 | +0x3822 |
| 17 | +0x3822 | 0x0000 | Synthetic | 114 | +0x3824 |
| 18 | +0x3824 | 0x0000 | Synthetic | 115 | +0x3826 |
| 19 | +0x3826 | 0x0000 | Synthetic | 116 | +0x3828 |
| 20 | +0x3828 | 0x0000 | Synthetic | 117 | +0x382a |
| 21 | +0x382a | 0x0000 | Synthetic | 118 | +0x382c |
| 22 | +0x382c | 0x0000 | Synthetic | 119 | +0x382e |
| 23 | +0x382e | 0x0000 | Synthetic | 120 | +0x3830 |
| 24 | +0x3830 | 0x0000 | Synthetic | 121 | +0x3832 |
| 25–63 | +0x3832 to +0x387e | 0x0000 each | Synthetic | 160 | +0x3880 |
| 64–71 | +0x3880 to +0x388e | 0x0634, 0x2420, six zeros | Verified signature and revision, synthetic zeros | 168 | +0x3890 |
| 72–232 | +0x3890 to +0x39d0 | Three station words, 158 zeros | Synthetic or empty station fixture | 329 | +0x39d2 |
| 233 | +0x39d2 | 0x430b or 0xd50b | Computed format and CRC | 330 | Selector 29 at PCI +0x80 |
| None after 233 | — | Selectors 29 and 30 in RAM | Verified ChipCommon pair | 330 | Write at +0x28 |

Both RP03 profiles matched the archived STA request order. Each recorded
30 selectors in RAM, 24 PCI reads, 383 callbacks and zero timers. The owner
scrubbed scratch storage and verified stable PCI state and unmapped BARs.

## Verification

- `make pro112-owner-objects` compiles the freestanding x86-64 owner,
  STA adapter and SHA-256 implementation
  without linking a kernel or changing startup.
- `make test-pro112-owner` runs 47 control and 84 ChipCommon cases
  against those objects on Linux. Each starts in a fresh process.
  The [harness](../../tools/test_pro112_owner.c)
  supplies PCI, memory-management and timer services, seeds an existing
  fence and exercises its real readback checks. It supplies no PCI
  writer. Tests include wrong hardware, changed windows, loss of
  isolation, illegal accesses, a deadline and a direct scratch-store
  control. ChipCommon cases also change each capability read, corrupt
  the saved words, reorder or repeat reads and attempt writes or DMA
  after selection. Both normal and failed attempts reject reuse.
- `make test-pro112-owner-local` runs 31 control and 33 ChipCommon cases
  with the hash-checked private object using BCM4360_DIR and BCM4360_STA.
  With PRO112_CLOCK_SESSION set, the [archive reader](../../tools/pro112_owner.py) also feeds
  validated PCI, AER, window and ChipCommon fields from that session. The +0x88 and
  +0xd4 inputs come from the separate Ubuntu capture. Both RP03 profiles
  (0x0011000e and 0x0010000e) reproduced both earlier stops. Host services
  and topology are fixtures even during archive replay.
- Set PRO112_SESSION to the separate EROM session as well as
  PRO112_CLOCK_SESSION to run the third and fourth stops. The EROM
  control rejects ten exit-state changes.
  A [separate test executable](../../tools/test_pro112_owner_erom.inc)
  verifies the read order by counting repetitions. On each profile it
  rejected a changed word at each of 76 positions, a wrong address at
  each of 87 reads and eight other faults covering width, stores,
  selector requests, DMA, data changes and a read past the end.
- The return replay rejects eleven exit-state changes including a changed
  PCI header. A [separate check](../../tools/test_pro112_owner_return.inc)
  intercepts STA selector requests and loads, checks their sequence and
  injects 44 faults per profile. These include missing or altered samples,
  a direct +0x70 request in place of the expected legacy request, a read
  before wrapper selection, wrong addresses and widths, writes, DMA,
  early reselection and changes after the last read.
- Add PRO112_PCIEPI_SESSION to the clock and EROM inputs for the fifth
  through seventh stops. The [Gen2 tests](../../tools/test_pro112_owner_pi.inc) independently
  check all twelve selectors, the ten PCI replies and the halfword
  returned to STA. Each profile rejected eleven exit-state changes and
  94 faults. Tests flip each bit of the input, change or interrupt every
  selector and PCI read, and attempt wrong addresses, incorrect widths,
  a store, DMA, a repeated read, data changes and a wrong final request.
- The [serial ROM control tests](../../tools/test_pro112_owner_srom.inc)
  check the six requests and the dword returned to STA. Each profile
  rejected 77 faults and eleven exit-state changes. Cases include all
  32 single-bit input changes, skipped or changed Gen2 data, wrong
  selectors, early or repeated reads, wrong addresses and widths, stores,
  DMA, changes after the read and a wrong final request.
- The [ChipControl tests](../../tools/test_pro112_owner_chipstop.inc)
  independently check the four selectors. In the no-reply control the
  accessor must never return. Each profile rejected 31 faults and eleven changes
  to the simulated exit state. Cases include a skipped or changed serial
  ROM reply, early reads, wrong selectors, a different pointer with the
  same low 32 bits, a halfword read, a store, a PCI request at +0x28,
  DMA, an extra selector and a change to adjacent memory.
- To exercise the measured reply, also set `PRO112_CHIPWORD_SESSION`
  to the matching ChipControl session alongside `PRO112_CLOCK_SESSION`,
  `PRO112_SESSION` and `PRO112_PCIEPI_SESSION`. The wrapped run checks
  that the actual STA accessor returns zero once before requesting D11.
  Each profile rejected 72 faults and eleven exit-state changes. These
  include missing or incorrectly sized input, all 32 single-bit changes,
  substitution of 0x12340000, a second read, changed storage and an
  incorrect final selector, width or target.
- The same inputs also run the [D11 pair checks](../../tools/test_pro112_owner_d11pair.inc).
  Each profile rejected 87 faults and eleven exit-state changes. Faults
  include altered EROM descriptors, skipped or corrupted ChipControl,
  each single-bit selector change, early accesses, wrong widths, a store,
  DMA, an extra selector and a different address with identical low bits.
  Returning any value from the final halfword accessor fails the test.
- The archive reader also runs `--synthetic-shadow` on the host binaries.
  Each profile rejected 126 faults and eleven exit-state changes. The
  wrapped test checks the actual 0x0001 return and the second request
  independently. It flips every bit of word 0 before and after the read,
  retries the first address and tests faults at both halfword positions.
- With the same inputs, `--synthetic-shadow-pair` rejected 166 faults
  and eleven exit-state changes per profile. Cases include single-bit
  changes before and after both loads, skipped and repeated addresses,
  a return to word 0 after word 1, and incorrect access widths, writes
  and DMA requests at all three positions.
- To add the product stop, also set `PRO112_SHADOWID_SESSION` and
  `PRO112_FULLROM_SESSION` for `test-pro112-owner-local`. The archive
  reader takes the same two folders in order with `--shadow-product`.
  Each profile rejected 226 faults and eleven exit-state changes.
  These include substituting the PCI product, swapping the bytes,
  changing each input bit and revisiting earlier halfwords. All three
  earlier stops matched their prior receipts.
- With those same archives the reader also runs `--shadow-vendor`.
  Both profiles preserved the four earlier stops. Each rejected 288
  faults and eleven exit-state changes. Tests substitute 0x14e4,
  reverse the vendor bytes, swap the IDs and flip every vendor bit
  on input and before and after the load. The wrapper checks the
  returned 0x106b and fails if the +0x3808 accessor returns at all.
- The same archives also run `--synthetic-word4`. Both profiles matched
  all five earlier stops. Each rejected 328 faults and eleven exit-state
  changes, including single-bit changes to word 4 before and after the
  return, repeated reads, incorrect widths, writes and DMA requests.
- `--synthetic-word5` uses the same input bytes as `--synthetic-word4`.
  Both profiles matched the six earlier stops. Each rejected 368 faults
  and eleven exit-state changes. The tests include returning to +0x3808
  when +0x380a is due, flipping each bit of word 5 before and after
  the load, and repeating +0x380a when +0x380c is due.
- `--synthetic-word6` preserved all seven earlier stops. Each profile
  rejected 408 faults and eleven exit-state changes. The tests flip
  every bit of word 6 before and after its load, repeat earlier addresses
  and attempt wrong widths, writes and DMA at the final request. Both
  host harnesses also verify that no shadow replay can retry the attempt.
- `--synthetic-word7` preserved all eight earlier stops. Each profile
  rejected 448 faults and eleven exit-state changes. The tests include
  repeating +0x380c when +0x380e is due, flipping every bit of word 7
  before and after its load, and attempting DMA at +0x3810. The wrapper
  fails if the final accessor returns any value, including zero.
- `--synthetic-word8` preserved all nine earlier stops. Each profile
  rejected 488 faults and eleven exit-state changes. The tests include
  repeating +0x380e when +0x3810 is due, changing each bit of word 8
  before and after its load, and requesting a write or DMA at +0x3812.
  Returning even zero for word 9 fails the test.
- `--synthetic-word9` preserved all ten earlier stops. Each profile
  rejected 528 faults and eleven exit-state changes. The tests include
  repeating +0x3810 when +0x3812 is due, flipping each bit of word 9
  before and after its load, and requesting DMA at +0x3814. The wrapper
  fails if the final accessor returns any value, including zero.
- `--synthetic-word10` preserved all eleven earlier stops. Each profile
  rejected 568 faults and eleven exit-state changes. The tests include
  repeating +0x3812 when +0x3814 is due, flipping every bit of word 10
  before and after its load, and requesting a write or DMA at +0x3816.
  Returning even zero for word 11 fails the test.
- `--synthetic-word11` preserved all twelve earlier stops. Each profile
  rejected 608 faults and eleven exit-state changes. The tests include
  repeating +0x3814 when +0x3816 is due, flipping each bit of word 11
  before and after its load, and requesting a write or DMA at +0x3818.
  The final accessor must stop without returning even a zero.
- `--synthetic-word12` preserved all thirteen earlier stops. Each profile
  rejected 648 faults and eleven exit-state changes. Tests include
  repeating +0x3816 when +0x3818 is due, flipping each bit of word 12
  before and after its load, and requesting a write or DMA at +0x381a.
  Any reply to the word 13 request fails the test.
- `--synthetic-word13` preserved all fourteen earlier stops. Each profile
  rejected 688 faults and eleven exit-state changes. Tests include
  repeating +0x3818 when +0x381a is due, flipping each bit of word 13
  before and after its load, and requesting a write or DMA at +0x381c.
  Any reply to the word 14 request fails the test.
- The warm sanitizer run exceeded the launcher's 30-second limit for
  the word 13 fault batch. The same binary completed the batch in
  31.83 seconds on rerun. The [host launcher](../../tools/pro112_owner.py)
  now allows 60 seconds for each `--synthetic-wordN` fault batch.
  Single replays retain 30 seconds. The driver's
  callback limits are unchanged.
- `--synthetic-word14` preserved all fifteen earlier stops. Each profile
  rejected 728 faults and eleven exit-state changes. Tests include
  repeating +0x381a when +0x381c is due, flipping each bit of word 14
  before and after its load, and requesting a write or DMA at +0x381e.
  Any reply to the word 15 request fails the test.
- `--synthetic-word15` preserved all sixteen earlier stops. Each profile
  rejected 768 faults and eleven exit-state changes. Tests include
  repeating +0x381c when +0x381e is due, flipping each bit of word 15
  before and after its load, and requesting a write or DMA at +0x3820.
  Any reply to the word 16 request fails the test.
- `--synthetic-word16` preserved all seventeen earlier stops. Each profile
  rejected 808 faults and eleven exit-state changes. Tests include
  repeating +0x381e when +0x3820 is due, flipping each bit of word 16
  before and after its load, and requesting a write or DMA at +0x3822.
  Any reply to the word 17 request fails the test.
- `--synthetic-word17` preserved all eighteen earlier stops. Each profile
  rejected 848 faults and eleven exit-state changes. Tests include
  repeating +0x3820 when +0x3822 is due, flipping each bit of word 17
  before and after its load, and requesting a write or DMA at +0x3824.
  Any reply to the word 18 request fails the test.
- `--synthetic-word18` preserved all nineteen earlier stops. Each profile
  rejected 888 faults and eleven exit-state changes. Tests include
  repeating +0x3822 when +0x3824 is due, flipping each bit of word 18
  before and after its load, and requesting a write or DMA at +0x3826.
  Any reply to the word 19 request fails the test.
- `--synthetic-word19` preserved all twenty earlier stops. Each profile
  rejected 928 faults and eleven exit-state changes. Tests include
  repeating +0x3824 when +0x3826 is due, flipping each bit of word 19
  before and after its load, and requesting a write or DMA at +0x3828.
  Any reply to the word 20 request fails the test.
- `--synthetic-word20` preserved all twenty-one earlier stops. Each profile
  rejected 968 faults and eleven exit-state changes. Tests include
  repeating +0x3826 when +0x3828 is due, flipping each bit of word 20
  before and after its load, and requesting a write or DMA at +0x382a.
  Any reply to the word 21 request fails the test.
- `--synthetic-word21` preserved all twenty-two earlier stops. Each profile
  rejected 1,008 faults and eleven exit-state changes. Tests include
  repeating +0x3828 when +0x382a is due, flipping each bit of word 21
  before and after its load, and requesting a write or DMA at +0x382c.
  Any reply to the word 22 request fails the test.
- `--synthetic-word22` preserved all twenty-three earlier stops. Each profile
  rejected 1,048 faults and eleven exit-state changes. Tests include
  repeating +0x382a when +0x382c is due, flipping each bit of word 22
  before and after its load, and requesting a write or DMA at +0x382e.
  Any reply to the word 23 request fails the test.
- `--synthetic-word23` preserved all twenty-four earlier stops. Each profile
  rejected 1,088 faults and eleven exit-state changes. Tests include
  repeating +0x382c when +0x382e is due, flipping each bit of word 23
  before and after its load, and requesting a write or DMA at +0x3830.
  Any reply to the word 24 request fails the test.
- `--synthetic-word24` preserved all twenty-five earlier stops. Each profile
  rejected 1,128 faults and eleven exit-state changes. Tests include
  repeating +0x382e when +0x3830 is due, flipping each bit of word 24
  before and after its load, and requesting a write or DMA at +0x3832.
  Any reply to the word 25 request fails the test.
- The same `--shadow-product` inputs also run `--synthetic-words25-63`
  once per host binary. Both profiles preserved all 26 earlier stops
  and each rejected 2,688 faults and eleven exit-state changes. The
  [fault harness](../../tools/test_pro112_owner_d11pair.inc) records two
  16-bit masks and a seven-bit mask for each new word. It requires
  every bit flip before and after the load, plus a skipped address,
  a high-address alias, a wrong width, a write, a DMA request, an extra
  selector and a repeat of the previous address. Any missing test or
  reply to the signature request fails the run.
- The same captures enable `--r11-before-mac`. Both profiles preserved
  all 27 earlier stops, including the signature refusal. Each rejected
  3,049 faults and eleven exit-state changes. The 41 new input checks
  cover bit flips, zero, all ones, reversed bytes, substitute values and
  swapped fields before entry. Each word from 64 through 71 must pass
  both 16-bit mutation sweeps and all seven request checks individually.
  The wrapper fails if the word 72 accessor returns any value.
- `--r11-synthetic-mac` and `--r11-empty-mac` replay the same evidence
  independently. Both profiles preserved 28 earlier stops. Each station
  variant on each profile rejected 9,489 faults and eleven exit changes.
  The harness checks both 16-bit mutation masks and seven request faults
  for each of the 161 new words. It also checks all seven denials at
  the footer and refuses a retry with the other station variant.
- `--r11-synthetic-footer` and `--r11-empty-footer` preserve all 30
  earlier stops. Each variant on each profile rejected 9,567 faults
  and eleven exit-state changes. The [fault harness](../../tools/test_pro112_owner_d11pair.inc)
  retains the per-word pre-load and post-load bit flips and seven request
  checks through word 233. It substitutes the other fixture's CRC,
  tries extra accesses after the final word, flips each bit of selector
  29's target and tests incorrect offsets and width. The expected stop
  requires a four-byte request for 0x18000000 at PCI +0x80.
- `--chipwrite-synthetic` and `--chipwrite-empty` use the same evidence
  and preserve all 32 earlier stops on each profile. Each variant on
  each profile rejected 9,721 faults and eleven exit-state changes.
  The harness verifies the mutation and request checks for all 234
  shadow words. Separate sweeps flip every bit of EROM words 3 and 6,
  both selector targets and the proposed write value. Other cases
  include the second wrapper, early accesses, changed widths and
  offsets, a high-address alias, a read at the write address, a
  stale synthetic value, extra selectors, DMA attempts and dirty RAM.
- For the expected write the Linux fault harness uses `mprotect` to
  deny all access to the first 4 KiB of the simulated aperture through
  the adapter unwind. This catches even a zero store over an existing
  zero. It restores access for the owner's exit checks and scrub.
  The ordinary replay has no linker wrappers or page protection calls.
- Repeated private RAM checks scan the 2 MiB buffer in aligned 64-bit
  words. The open harness checks each byte lane at both ends. Aperture
  and metadata checks and scratch erasure remain bytewise.
- The fault processes for words 25–63, 64–71 and each later variant
  have limits of 180, 210 and 300 seconds respectively. The word 4–24 fault batches
  keep their 60-second limit. Individual replays retain 30 seconds.
  The driver deadlines and DMA policy are unchanged.
- AddressSanitizer and UndefinedBehaviorSanitizer covered the open C
  code in a separate host build. The precompiled STA object was unchanged.
  The 68 normal and sanitized replay results matched, with 158,944
  D11 faults per build. A separate GCC build with `-O3`,
  `-fstack-protector-strong` and `_FORTIFY_SOURCE=3` repeated all
  38,884 faults at the new write boundary and all four page guards.
  The earlier Air and complete hosted model comparison used 15fdcb589.

## Decision before native testing

**Hold live attachment.** No discrepancy in the board, radio or PCI pair
currently justifies another identity probe. The [existing Pro fence](../../kernel/diagnostics/pro112_fence.c)
can change 0x0006 to 0x0402 and check pending state. The new owner requires
that fence on entry and has no way to grant DMA.

1. **Containment.** The hosted test removed the observed DMA register
   operations. On the Pro, firmware handed off with bus mastering enabled
   and VT-d translation was off at the samples. Pending cleared in the
   archived checks, which leaves earlier posted and internal work unresolved.
   A physical owner needs verified exclusion of other owners, interrupts
   and old work. A software probe filter alone cannot isolate a PCI requester.
2. **Partial initialization.** The first BAR store at access 331 echoes
   the supplied ChipCommon +0x28 word. By the first DMA probe at 662
   or 677 in the [clock models](#clock-dependent-query-and-interruption-checks),
   the script has already touched power control, D11 reset, object memory
   and the PHY. Detach has no demonstrated rollback for these effects.
   A callback deadline can stop a returning path. It cannot interrupt a
   processor stalled in a register load. No guaranteed recovery from that
   condition has been demonstrated on the Pro.
3. **Observability.** The Pro entry state has Device Status 0x12 and
   AER UE/CE 0x8000/0x2000, unlike the Ubuntu query's zero AER entry.
   Those sticky bits do not date the errors. An unchanged bit can conceal
   recurrence. Do not import Air6,1's later acknowledgement procedure.
   No failure probability can be estimated from these replays.

Both owner variants stop at the first write. The complete host comparison
leaves the safety of a real store or its omission unresolved. The
[recovery and containment conditions](macbookpro11-2-bcm4360-reset-trial.md)
for a live trial remain unresolved.
