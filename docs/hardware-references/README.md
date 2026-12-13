# Hardware driver knowledge base

Reviewed November 30, 2026, against integration base `d93fcc865` and the
separately linked device evidence. Start with the [computer and driver inventory](../hardware-driver-inventory.md)
for support status. Use this index to find the specification, relevant upstream
code, SrvrOS entry point, unresolved device evidence and first validation for
each open capability. Upstream source links use Linux release tags or project
commits so implementers can recover the version reviewed here.
The [driver implementation plan](../driver-implementation-plan.md) records the
current order, dependencies and hardware acceptance checkpoints.
The [SD, camera and laptop control trials](lower-device-trials.md) record the
monitor commands, local verification and first native handoff.

## Find a device or capability

| Device or open work | References |
| --- | --- |
| Air7,2 Broadwell `8086:1626`, scanout ownership and tear-free flips | [Broadwell PRM, i915 and PR #301](display-power.md#macbookair72-broadwell-display-and-panel) |
| Air6,1 and Pro11,2 Haswell `8086:0a26`/`8086:0d26`, native graphics and power/reader ownership | [Haswell PRM, i915 and local audit](display-power.md#macbookair61-and-macbookpro112-haswell-display) |
| Pro8,1 Sandy Bridge `8086:0126`, inherited desktop, LVDS and backlight | [Sandy Bridge display and PWM](display-power.md#macbookpro81-sandy-bridge-lvds-and-backlight) |
| Air7,1 panel, Pro11,3 dual GPUs/GMUX, Mini external monitor, HDMI and DisplayPort | [Connector discovery, routing and switching](display-power.md#external-displays-air71-pro113-and-mini71) |
| EHCI `8086:1c2d`/`1c26`, hub `0424:2513`, conditional UHCI `8086:1c2c`/`1c27` | [Host controller scheduling, split transactions and retirement](usb-storage-input.md#ehci-hubs-and-conditional-uhci-macbookpro81) |
| Pro8,1 `05ac:0245` keyboard/trackpad, Air gesture gaps, Pro11,2 latency and planned USB input | [Wellspring5, USB HID and native input checks](usb-storage-input.md#wellspring5-and-other-usb-input) |
| USB BOT/SCSI, physical exFAT teardown and hot-unplug | [Transport, media and end-to-end persistence](usb-storage-input.md#usb-bulk-storage-exfat-and-retirement) |
| Physical Marvell, Samsung and Intel AHCI, NVMe and SD readers | [Disk/controller identification and required transport specifications](usb-storage-input.md#physical-ahci-nvme-and-sd-readers) |
| Broadcom `14e4:16b4`, Mini Ethernet identification and ASIX `0b95:1790` USB removal | [TG3, ECM and Ethernet qualification](network-radio.md#ethernet) |
| Internal Broadcom `14e4:43a0` and `14e4:4331` Wi-Fi | [Broadcom bus, PHY and firmware paths](network-radio.md#broadcom-pcie-wi-fi) |
| Edimax `7392:a711` through a hub or on another unit, Realtek `0bda:8176`, Netgear `0846:9055` | [MT7610, RTL8188CU-family and RTL8822BU](network-radio.md#usb-wi-fi) |
| Apple Bluetooth USB `05ac:828f`/`8289` and uncaptured siblings | [Bluetooth HCI transport and device initialization](network-radio.md#bluetooth) |
| Pro8,1 HDA `8086:1c20` and CS4206 `1013:4206` | [Intel HDA and the exact upstream Apple codec quirk](audio-camera-expansion.md#macbookpro81-analog-audio-and-cirrus-cs4206) |
| Pro11,2 Sound controls, CS4208 microphone routes and audio capture | [CS4208 route completion and microphone DMA](audio-camera-expansion.md#cs4208-route-completion-and-microphone-capture) |
| HDMI/DP audio, including Haswell codec `8086:2807` | [ELD, codec dispatch and display-link coordination](audio-camera-expansion.md#hdmi-and-displayport-audio) |
| FaceTime camera `14e4:1570` and cameras with unknown transport | [PCIe ISP and firmware](audio-camera-expansion.md#facetime-hd-pcie-camera) · [USB Video Class identification](audio-camera-expansion.md#usb-camera-identification) |
| Thunderbolt, legacy FireWire, optical drive and IR receiver | [Thunderbolt NHI and tunnels](audio-camera-expansion.md#thunderbolt-host-interface-and-external-ports) · [Other product-specified devices to confirm](audio-camera-expansion.md#additional-ports-to-confirm-on-the-unit) |
| Apple SMC, unsampled fans, ambient light and keyboard illumination | [SMC telemetry and control](display-power.md#apple-smc-temperature-and-fan-telemetry) · [Ambient sensors and keyboard backlight](display-power.md#ambient-light-and-keyboard-illumination-conditional-laptop-devices) |
| Laptop battery/AC, EC/SMBus and charger policy | [ACPI and Smart Battery references](display-power.md#battery-ec-and-ac-air-follow-ups-and-pro-models) |
| CPU idle and frequency, SMP, ACPI sleep/wake and VT-d | [Processor and suspend interfaces](display-power.md#cpu-idle-frequency-smp-and-suspendresume) · [DMA remapping and ownership](display-power.md#conditional-vt-d-and-device-ownership) |

## Units still awaiting inventory

Use Apple's specifications to identify the model and enumerate likely ports.
Choose a register or firmware reference only after the unit's capture confirms
the device and route.

| Unit | First device evidence to gather | Product and repo records |
| --- | --- | --- |
| **MacBookAir7,1** | Firmware/UEFI framebuffer and actual 1366×768 panel, Intel GPU and backlight resources, USB topcase descriptors, fitted storage controller, HDA codec and pins, SMC/EC and radio identities. Start by qualifying console, input and a RAM boot with a USB workspace. | [Apple Early 2015 11-inch Air specifications](https://support.apple.com/en-ca/112441) · [Unit plan](../machines/macbookair7-1.md) |
| **MacBookPro11,3** | Exact Intel and discrete GPU IDs, active framebuffer route, mux and power resources, display-audio functions and an identified external connector. Also capture topcase, disk, camera, radio and battery identities. Keep the existing firmware route through the first console and desktop test. | [Apple model identification](https://support.apple.com/en-gb/108052) · [Mid 2014 15-inch options](https://support.apple.com/en-us/111935) · [Unit plan](../machines/macbookpro11-3.md) |
| **Macmini7,1** | Exact graphics and monitor connection, onboard Ethernet PCI/PHY identity, fitted HDD/SSD/Fusion layout and every backing device, port topology, wired USB input, HDA/line input, SD, IR and radio IDs. Start on a single monitor with a separate USB workspace. | [Apple Late 2014 Mini specifications](https://support.apple.com/en-ca/111931) · [Unit plan](../machines/macmini7-1.md) |

## From reference to an implementation handoff

1. **Capture the exact hardware.** Start with the existing read-only
   Ubuntu collector. It records PCI/USB details, ACPI, codec dumps and other
   resources and reports failed or partial reads in `capture.json`. Keep raw
   captures in ignored local storage. Publish only the sanitized IDs, interface
   shape, relevant state, capture lineage and any gaps. [Hardware collector](../../tools/capture_linux_hardware.py) · [Ubuntu device workflow](../ubuntu-device-agent-setup.md) · [Machine template](../machines/TEMPLATE.md)
2. **Confirm the reference applies.** Record the hardware/firmware revision,
   subsystem, port/route, upstream tag, exact source symbols or specification
   sections and any board-specific behavior. For firmware, record the publisher,
   origin, extraction process if relevant, filename, version/hash and license
   status. Treat unavailable vendor documents and unresolved firmware provenance
   as dependencies in the device handoff.
3. **Define the proof.** Name the first bounded native capability and the
   fault/timeout/recovery case that must accompany it. Exercise deterministic
   fixtures and exact-payload QEMU tests where applicable. Record native results
   separately by unit, source, release and trial. [Device acceptance](../device-acceptance.md) · [QEMU boundaries](usb-storage-input.md#qemus-role) · [Device coordination](../agent-coordination.md)

## Separate branch evidence used here

| Branch scope | Snapshot and remaining work |
| --- | --- |
| Air7,2 Intel graphics | `84d038a6`. Next park candidate adds inherited backing checks. The prior incomplete native trial captured one RC6 sample within the deadline. Native tear-free scanout remains open. [Current machine status](https://github.com/PaulMDemers/SrvrOS/blob/84d038a6b7177f20d51d3b0449042db1af38cf49/docs/machines/macbookair7-2-current.md) · [PR #301](https://github.com/PaulMDemers/SrvrOS/pull/301) |
| Pro11,2 Sound | `92226f94`. The operator confirmed the checklist. The later Sound actions and exit are missing from the saved log. [Machine record](https://github.com/PaulMDemers/SrvrOS/blob/92226f94/docs/machines/macbookpro11-2.md) |
