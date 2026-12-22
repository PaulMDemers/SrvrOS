# MacBookPro11,2 BCM4360 attach, query and detach

22 December 2026. **The pinned STA driver can return the Ubuntu identity
with all 59 D11 DMA probes handled in software.** This is a host diagnostic.
The Pro has no native STA attach entry point. No driver, boot image,
interrupt registration or live PCI access is part of this change.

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

## Decision before native testing

**Hold live attachment.** No discrepancy in the board, radio or PCI pair
currently justifies another identity probe. The [existing Pro fence](../../kernel/diagnostics/pro112_fence.c)
can change 0x0006 to 0x0402 and check pending state. It does not incorporate
the hosted interception or provide a native STA owner.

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

The next software checkpoint is a Pro-specific owner with the STA object
confined to a private register aperture. Start with **zero forwarded
stores**, including PCI selectors. Compare its first requested side effect
with the current profile and test refusal, selector cleanup and unmapped
exit under injected faults. Keep physical writes disabled while the
[recovery and containment conditions](macbookpro11-2-bcm4360-reset-trial.md)
remain unresolved. No electrical measurement is needed for this software work.
