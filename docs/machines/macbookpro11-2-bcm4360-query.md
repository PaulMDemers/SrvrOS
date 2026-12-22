# MacBookPro11,2 BCM4360 attach, query and detach

22 December 2026. **The pinned STA driver can return the Ubuntu identity
with all 59 D11 DMA probes handled in software.** The complete query is a
host simulation. The separate [Pro PCI owner](../../kernel/diagnostics/pro112_owner.c)
now compiles for the kernel and stops at the first selector request.
Neither path is in a Pro boot image.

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
The R11 image, local MAC, chip control, most device replies and all DMA
addresses are synthetic. The EROM and clock archives come from separate
boots. For example, the SrvrOS D11 clock sample has reset asserted and
IOCTL 0, while Ubuntu's later radio measurement has IOCTL 0x45.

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

- `make test-pro112-query-local` runs one isolated transaction.
- `make test-pro112-query-cuts-local` starts a fresh process per injected
  width fault. All 59 stopped in attach, skipped query and detach, preserved
  outstanding allocation counts, checked the restored config and scrubbed
  the arena. Each owner rejected immediate reuse.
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
3. Read the verified snapshot in order. The adapter initializes its
   window from +0x80. STA reads +0x88, then +0x80. Both profiles gave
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

The pinned object stopped with three adapter callbacks, a 2,024-byte
allocation high-water mark, 2,008 bytes outstanding and zero timers.
The owner cleared the storage. This interruption did not call vendor
detach or prove driver cleanup. No BAR reads or writes, descriptor
allocations, packet maps or bus-master requests occurred through the
adapter. This tests a returning software refusal. It cannot establish
recovery from a stalled hardware transaction.

### Verification

- `make pro112-owner-objects` compiles the freestanding x86-64 pair
  without linking a kernel or changing startup.
- `make test-pro112-owner` runs 47 Linux host cases against those
  objects. Each starts in a fresh process. The [harness](../../tools/test_pro112_owner.c)
  supplies PCI, memory-management and timer services, seeds an existing
  fence and exercises its real readback checks. It supplies no PCI
  writer. Tests include wrong hardware, changed windows, loss of
  isolation, illegal accesses, a deadline and a direct scratch-store
  control. Both normal and failed attempts reject reuse.
- `make test-pro112-owner-local` runs 31 cases with the hash-checked
  private object using BCM4360_DIR and BCM4360_STA. With PRO112_CLOCK_SESSION
  set, the [archive reader](../../tools/pro112_owner.py) also feeds
  validated PCI, AER and window fields from that session. The +0x88 and
  +0xd4 inputs come from the separate Ubuntu capture. Both RP03 profiles
  (0x0011000e and 0x0010000e) reproduced the stop. Host services and
  topology are fixtures even during archive replay.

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
   a synthetic ChipCommon +0x28 value. By the first DMA probe at 677,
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

The next software checkpoint is to handle the first selector only in
private RAM, verify the next two ChipCommon reads against the saved chip
ID and EROM pointer, and stop before selecting the ROM. Keep both hardware
BARs unmapped and retain the first-refusal test as a control. The
[recovery and containment conditions](macbookpro11-2-bcm4360-reset-trial.md)
for a live trial remain unresolved. No electrical measurement is needed
for this software work.
