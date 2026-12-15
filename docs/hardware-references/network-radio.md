# Network and radio implementation references

Reviewed November 30, 2026, against integration base `d93fcc865`. The [inventory](../hardware-driver-inventory.md)
is the status index. A Linux binding or upstream ID is a starting point, not
SrvrOS acceptance. Results below apply to the identified unit, adapter, topology,
image and workload. Planned units need their own captures.

## Ethernet

### Broadcom PCIe `14e4:16b4` and unidentified Mini

The [Pro8,1 branch inventory](https://github.com/PaulMDemers/SrvrOS/blob/d29e669f/docs/machines/macbookpro8-1.md#identity-and-baseline)
captures `14e4:16b4`. The integrated BCM57765 provider has bounded native link and cable recovery evidence. [Pro8,1 capability ledger](../machines/macbookpro8-1.md#capability-ledger)

Linux v6.17's
[TG3 PCI table and implementation](https://github.com/torvalds/linux/blob/v6.17/drivers/net/ethernet/broadcom/tg3.c)
and [register definitions](https://github.com/torvalds/linux/blob/v6.17/drivers/net/ethernet/broadcom/tg3.h#L55-L58)
identify `16b4` as BCM57765 and provide a concrete family reference. Verify the captured revision,
subsystem IDs, Linux binding, firmware and PHY before selecting revision-specific
sequences on the captured device. Public upstream source provides an
implementation reference; the vendor programming manual and permission to
copy code into the project require separate review. Check applicable source and
firmware licenses and redistribution terms before reuse.

Capture `lspci -nnvvk` and resources, interrupt mode, link/PHY identity and
negotiation, MAC handling, firmware requests and relevant Linux logs. Start with
read-only PCI/resource admission, then design reset, DMA rings, completion,
link and shutdown ownership for the observed revision. Test descriptor bounds,
timeouts and failure cleanup before a native bounded link, DHCP, gateway ping,
DNS and exact HTTP read, followed by cable drop/recovery and clean retirement.
Keep the known-good recovery and workspace independent of the new NIC.

[Mini7,1](../machines/macmini7-1.md) has no captured controller or Linux binding.
Capture those same facts on the actual Mini before selecting a driver profile.

### Captured ASIX `0b95:1790` revision `0200`

The [USB network record](../usb-network-2026-10-18.md#captured-0b951790-revision-0200-adapter)
records three configurations: Linux used NCM, SrvrOS uses CDC ECM configuration
3. Its SuperSpeed notification companion requires an exact-descriptor exception;
strict generic parsing remains in place. No vendor-register programming or NCM
framing is claimed. The [USB-IF CDC 1.2 package](https://www.usb.org/document-library/class-definitions-communication-devices-12)
includes the Ethernet Control Model subclass and errata through April 3, 2025.
Linux v6.17 provides [CDC ECM](https://github.com/torvalds/linux/blob/v6.17/drivers/net/usb/cdc_ether.c)
and a separate [AX88179 vendor-interface driver](https://github.com/torvalds/linux/blob/v6.17/drivers/net/usb/ax88179_178a.c#L1773-L1777),
which matches `0b95:1790` with vendor-specific interface attributes. The
recorded Ubuntu NCM configuration and SrvrOS ECM configuration are distinct
from that vendor-interface path. Reuse [ECM](../../kernel/src/drivers/usb_ecm.c),
[xHCI network transport](../../kernel/src/drivers/xhci_network.inc), and
[network stack](../../kernel/src/net.c).

Air7,2 and Pro11,2 have bounded physical DHCP, DNS, HTTP and cable recovery
on their recorded adapter/configuration; see their unit records and the
[network evidence](../usb-network-2026-10-18.md). Air6,1 has no accepted
Ethernet result: capture the actual adapter descriptors and speed, then repeat
those checks on that unit. Cable removal is distinct from USB device removal:
active USB unplug/re-enumeration and DMA/provider retirement remain a separate
qualification. Exercise held transfers, lost completions, stale events and
replug without freeing live DMA, with keyboard and workspace traffic intact.
Do not generalize the exception to all AX88179 products.

## Broadcom PCIe Wi-Fi

Air6,1 and Pro11,2 captured internal `14e4:43a0` BCM4360; Pro8,1 captured
`14e4:4331`. Neither has an accepted SrvrOS driver. Air7,1, Pro11,3 and Mini7,1
have no unit inventory, and Air7,2 has no accepted internal Wi-Fi profile. See
[Air6,1](../machines/macbookair6-1.md#initial-inventory-2026-10-22),
[Pro11,2](../machines/macbookpro11-2.md), and the
[Pro8,1 branch record](https://github.com/PaulMDemers/SrvrOS/blob/d29e669f/docs/machines/macbookpro8-1.md#identity-and-baseline).

Linux's pinned [BCMA PCI match table](https://github.com/torvalds/linux/blob/v6.17/drivers/bcma/host_pci.c#L264-L285)
lists both IDs and identifies a bus route. Radio support requires further work.
The [b43 configuration](https://github.com/torvalds/linux/blob/v6.17/drivers/net/wireless/broadcom/b43/Kconfig)
describes its firmware requirement and separate PHY options: HT-PHY includes
BCM4331, while BCM4360 AC-PHY is marked broken in that version.
Linux Wireless describes b43 as reverse engineered and documents
[firmware extraction from Broadcom binary drivers](https://wireless.docs.kernel.org/en/latest/en/users/drivers/b43/firmware.html).
Its [firmware provenance table](https://wireless.docs.kernel.org/en/latest/en/users/drivers/b43/developers.html)
lists wl and fwcutter versions. It does not establish a redistributable image
for either captured unit. Ubuntu publishes a restricted
[`bcmwl-kernel-source` package](https://packages.ubuntu.com/noble/bcmwl-kernel-source)
and Debian describes [Broadcom STA](https://sources.debian.org/src/broadcom-sta/6.30.223.271-32/debian/control)
as a binary-only driver listing both chip families. These packages are Linux
reference and provenance leads. Their proprietary components require separate
rights and an implementation suitable for SrvrOS. BCM4360 and BCM4331 need separate
PHY and firmware investigation. Compare the actual Ubuntu driver and version, PCI revision,
subsystem, BARs, IRQ and board/SPROM data, RF bands, regulatory state and
firmware loading on each unit. Record missing or restricted reads explicitly.
Vendor programming information and a redistributable firmware path for each
captured board are not established here; identify an authoritative source,
version, hashes and license before implementation or distribution.

An implementable first milestone is an exact-board read-only PCI/BCMA and
firmware provenance capture, with no radio writes. Then establish reset, DMA,
firmware, calibrated RF and RX/TX for that board, before exposing a provider.
Test passive discovery first, then bounded WPA2, DHCP, DNS and exact HTTP data,
disconnect and clean reset on the physical unit. Reuse the lifecycle lessons below and establish a board-specific register and
firmware profile.

## USB Wi-Fi

### Edimax `7392:a711` revision `0100`: MT7610

The [Edimax EW-7711MAC datasheet](https://download.edimax.com/mw/cufiles/files/download/datasheet/EW-7711MAC_Datasheet_English.pdf)
specifies 5 GHz for the assembled product. Linux's
[MT76x0 USB table](https://github.com/torvalds/linux/blob/v6.17/drivers/net/wireless/mediatek/mt76/mt76x0/usb.c#L11-L16)
identifies this device. This is MT7610, distinct from MT7612U. Air7,2 passed
[direct USB reconnect after cold and warm startup](../machines/macbookair7-2-current.md#warm-wpa2-and-reconnect)
on channel 161, including WPA2, DHCP, gateway ping, DNS and explicit
disconnects. The Air also passed [orderly replug with HTTP and file I/O](../machines/macbookair7-2-current.md#http-workspace-files-and-same-port-replug)
and [automatic recovery after active removal](../machines/macbookair7-2-current.md#live-edimax-removal-and-automatic-recovery).
Ordinary Home supports one replacement per session on the same direct port.
Pro11,2 has accepted bounded
Demers5 WPA/DHCP/DNS traffic, orderly disconnect and same-boot replug, and
terminal active-removal handling; see [unit evidence](../machines/macbookpro11-2.md)
and [USB Wi-Fi](../usb-wifi.md). The separate
[hub branch at `b413c685`](https://github.com/PaulMDemers/SrvrOS/blob/b413c685/docs/machines/macbookpro11-2.md#external-usb-wi-fi-hub)
records one successful connect, traffic and disconnect through a Genesys
`05e3:0608` hub with three adapters attached. A preceding hub connect held USB
ownership and needed manual recovery; the later success does not accept general
hub hotplug or all topologies. Other machines need independent capture and
native qualification; no 2.4 GHz claim follows from a generic chipset band list.

Reuse [MT76 probe](../../kernel/src/drivers/mt76_probe.c),
[firmware loader](../../kernel/src/drivers/mt76_firmware.c),
[network provider](../../kernel/src/drivers/mt76_net5.c),
[xHCI](../../kernel/src/drivers/xhci.c) and
[Wi-Fi service](../../kernel/src/wifi_service.c), within their existing gates.
Preserve firmware identity, calibration, root/hub ownership, key erasure and
retained-DMA proofs. The tagged [linux-firmware manifest](https://kernel.googlesource.com/pub/scm/linux/kernel/git/firmware/linux-firmware.git/+/refs/tags/20250211/WHENCE#5905)
lists MT7610 images and [MediaTek terms](https://kernel.googlesource.com/pub/scm/linux/kernel/git/firmware/linux-firmware.git/+/refs/tags/20250211/LICENCE.mediatek).
Compare hashes and format with the exact locally pinned firmware before use. Qualify cross-machine device descriptors, host controller,
workspace coexistence, connection, disconnect, actual unplug and recovery
separately. Long-lived service, lease renewal, WPA group rekey and broader
reliability require their own evidence.

### Realtek `0bda:8176` revision `0200`: RTL8188CU family

The Pro hub record captures a 2.4 GHz device using Linux `rtl8192cu` and
`rtl8192cufw_TMSC.bin`. The [v6.17 USB match and firmware declarations](https://github.com/torvalds/linux/blob/v6.17/drivers/net/wireless/realtek/rtlwifi/rtl8192cu/sw.c#L18-L26)
and [ID table](https://github.com/torvalds/linux/blob/v6.17/drivers/net/wireless/realtek/rtlwifi/rtl8192cu/sw.c#L232-L246)
are useful references. The tagged [linux-firmware manifest](https://kernel.googlesource.com/pub/scm/linux/kernel/git/firmware/linux-firmware.git/+/refs/tags/20250211/WHENCE#3273)
identifies its vendor-driver origin and lists the TMSC image. The applicable
[Realtek license](https://kernel.googlesource.com/pub/scm/linux/kernel/git/firmware/linux-firmware.git/+/refs/tags/20250211/LICENCE.rtlwifi_firmware.txt)
permits unmodified binary redistribution subject to conditions. Match actual
bytes and license to the captured chip and intended distribution.

In the combined MAC-control cold trial, firmware reached ready and the
controller retired safely. The 4 KiB receive timed out with no data or target
beacons. PHY parity failures rose and RX counters stayed zero. The
loopback-register comparison image passed fixtures and exact-image VM
rehearsal and awaits its cold result. [Branch at `587ab9b9`](https://github.com/PaulMDemers/SrvrOS/blob/587ab9b9668a35f9f145fe2d877a19c4235d58d9/docs/machines/macbookpro11-2.md)
Compare matched cold Linux and SrvrOS traces, preserving exact write/readback,
calibration, firmware, RX endpoint and teardown state. After RX is proven,
independently implement bounded TX, discovery, authentication and network
traffic, then disconnect/removal under concurrent hub and workspace I/O.

### Netgear `0846:9055` revision `0210`: RTL8822BU

[Air6,1 inventory](../machines/macbookair6-1.md#initial-inventory-2026-10-22)
and the [Pro hub record](https://github.com/PaulMDemers/SrvrOS/blob/b413c685/docs/machines/macbookpro11-2.md#external-usb-wi-fi-hub)
identify Linux `rtw88_8822bu`; upstream's
[USB table](https://github.com/torvalds/linux/blob/v6.17/drivers/net/wireless/realtek/rtw88/rtw8822bu.c#L57-L60)
matches `0846:9055` to `rtw8822b_hw_spec`. The Pro capture reports both bands
and USB2 endpoint layout. This is a different radio family from both MT7610
and RTL8188CU, with no accepted SrvrOS provider. Capture each actual revision,
firmware filename/version/hash and licensing, descriptors at negotiated speed,
board/eFuse calibration, channel restrictions and Linux cold traces. The
[tagged linux-firmware manifest](https://kernel.googlesource.com/pub/scm/linux/kernel/git/firmware/linux-firmware.git/+/refs/tags/20250211/WHENCE#3388)
lists `rtw88/rtw8822b_fw.bin` and references the Realtek license above;
verify the actual loaded file and bytes. The
[chip implementation](https://github.com/torvalds/linux/blob/v6.17/drivers/net/wireless/realtek/rtw88/rtw8822b.c)
shows board/eFuse inputs that cannot be inferred from the USB ID. Establish
identity, firmware and bounded RX/TX before separate 2.4 and 5 GHz connection
and teardown tests; USB3 operation is not proved by a USB2 capture.

## Bluetooth

Air6,1 captured Apple USB `05ac:828f` and Pro11,2 `05ac:8289`; other unit
identities and all native Bluetooth providers remain unverified. Capture complete
USB descriptors, interfaces, alternate settings, topology, Linux driver/quirks,
controller version, firmware request and initialization on each unit. The
[Bluetooth HCI USB transport specification](https://www.bluetooth.com/wp-content/uploads/Files/Specification/HTML/Core_v7.0/out/en/host-controller-interface/usbtransport-layer-hci-usb--specification.html)
and pinned [Linux btusb](https://github.com/torvalds/linux/blob/v6.17/drivers/bluetooth/btusb.c)
are starting points. The v6.17 table includes a generic Bluetooth class match
and an Apple vendor-specific interface rule with `BTUSB_BCM_APPLE` and
`BTUSB_IFNUM_2`; it does not list either captured ID as an exact match.
Capture the interfaces before applying that rule and establish vendor
initialization and firmware availability separately. Confirm firmware provenance and rights.

A bounded first implementation needs USB HCI command/event and ACL transport,
controller initialization and a host stack with explicit packet ownership and
shutdown. Validate descriptor refusal and malformed/late event handling first,
then controller identification and passive discovery on the matching unit;
pairing, persistent keys and coexistence are separate capabilities. Bluetooth
audio also needs the applicable isochronous USB endpoints and alternate-setting
handling, with independent controller, bandwidth and playback validation.

## Shared implementation and validation

Use [PCI discovery](../../kernel/src/arch/x86_64/pci.c),
[xHCI](../../kernel/src/drivers/xhci.c), [network stack](../../kernel/src/net.c),
and the exact existing provider interfaces where appropriate. The captured USB
Wi-Fi work is tied to its own transport, firmware and RF. A VID/PID table
entry alone does not establish support. Record board restrictions, legal channel and
power policy before transmit; Linux's [wireless regulatory processing](https://wireless.docs.kernel.org/en/latest/en/developers/regulatory/processing_rules.html)
explains why hardware capabilities and permitted channels are separate. Pin and
hash firmware and verify licensing instead of assuming Linux's local blobs can
be redistributed. Add deterministic malformed-descriptor, timeout, stale
completion and teardown tests, then exact-image VM checks where representative,
and finally the specified native session and recovery receipt. VM and sibling
results do not replace physical evidence.
