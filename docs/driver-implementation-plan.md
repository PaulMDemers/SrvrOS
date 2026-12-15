# Prioritized SrvrOS driver implementation plan

November 30, 2026. Integration base `d93fcc865`.
The [computer and driver inventory](hardware-driver-inventory.md) records
current coverage. The [driver knowledge base](hardware-references/README.md)
contains the specifications, upstream code and exact hardware identities.

The ordering favors a working desktop, persistent files and recovery on more
physical machines. It then favors services that can reuse an existing driver
on a captured device. Native graphics, internal installation and laptop power
features have independent milestones. Promote one of those milestones when a
specific release or workload requires it. The machine names below identify the
units to qualify first. Planned units are conditional on matching capture.

The [lower-priority device trials](hardware-references/lower-device-trials.md)
record the SDHC, webcam and laptop-control diagnostics, their modeled evidence
and their remaining physical checks.

## P0 — Inventory the planned units and establish independent baselines

Air7,1, Pro11,3 and Mini7,1 each need an exact firmware and PCI/USB
capture, a repeatable console and input check, and a proven return to the
recovery OS. The Pro8,1 desktop, input and bounded USB round trip have
separate native evidence in the integrated machine record. Retain that
coverage while qualifying longer USB workloads.

[Machine records](machines/README.md) · [Planned unit capture checklist](hardware-references/README.md#units-still-awaiting-inventory) · [Pro8,1 capability ledger](machines/macbookpro8-1.md#capability-ledger)

## P1 — Qualify existing paths and close bounded device gaps

| Driver or qualification | Machines and capability unlocked | Dependencies | Physical acceptance |
| --- | --- | --- | --- |
| **Matched CDC ECM USB Ethernet** | Air6,1 gets a first wired network path. Air7,1, Pro11,3 and Mini7,1 can qualify the same adapter after boot and USB bring-up. Air7,2 and Pro11,2 get explicit USB removal/recovery coverage. | Exact `0b95:1790` rev `0200` SuperSpeed ECM config 3 and actual xHCI route. Existing e1000 and ECM VM regressions. | DHCP, gateway ping, DNS and known HTTP response. Cycle the Ethernet cable and observe live link state. In a separate trial remove the USB adapter with bounded I/O, prove provider/DMA retirement and fresh re-enumeration, and verify input and workspace. |
| **Edimax MT7610 5 GHz USB Wi-Fi reuse** | Air7,2 passed [cold and warm Settings reconnect](machines/macbookair7-2-current.md#warm-wpa2-and-reconnect) on channel 161. The Air also passed [concurrent HTTP and file work with orderly replug](machines/macbookair7-2-current.md#http-workspace-files-and-same-port-replug) and [automatic recovery after active removal](machines/macbookair7-2-current.md#live-edimax-removal-and-automatic-recovery). Home supports one same-port replacement per session. Air6,1 needs separate qualification. Pro11,2 can qualify repeated operation through the captured hub. Planned xHCI units become candidates after baseline. | Edimax `7392:a711` rev `0100`, pinned firmware, existing 5 GHz owner, approved test AP and captured root or Genesys hub route. Pro8,1 would need an EHCI network transport or its PCIe Ethernet path. | On each unit and intended route, connect, verify WPA/DHCP/gateway/DNS and HTTP, save/reopen a file concurrently and disconnect. Exercise same-port replug after orderly disconnect and terminal active removal as distinct tests. Verify fresh ownership and key/DMA retirement with the workspace intact. |
| **Apple trackpad gesture/latency follow-up** | Air6,1 secondary tap, Air7,2 tap and cancellation evidence, and Pro11,2 physical latency under workload. | Exact accepted topcase profiles and existing targeted checklist. Establish the measurement method and workload before a latency claim. | Observe deliberate secondary taps and physical presses separately, normal primary taps, drag and scroll, palm/typing suppression as applicable, and cancellation without stuck buttons. For latency use measured input-to-visible results during the named workload. Record misses and recover cleanly. |
| **Pro11,2 CS4208 Sound integration** | Verified native automatic/manual speaker and headphone routing, mute, volume and unplug behavior on an integrated release. | Exact CS4208 `106b:5e00` profile, Sound branch candidate and rolling log fix. Earlier operator proof is recorded and the terminal log was missing. | Attended speaker/headphone channel check, automatic and manual route changes, volume, mute and unplug during active playback. Require timestamped route/stream receipts, terminal exit log and clean return. [Sound branch at `92226f94`](https://github.com/PaulMDemers/SrvrOS/blob/92226f94/docs/machines/macbookpro11-2.md) |
| **Panel backlight profiles** | Air7,1 and Pro11,3 on their captured panels. | Firmware display and exact panel power/PWM resources. | Compare visible brightness steps and restore the original value. The Pro8,1 already has a bounded adjustment and restore pass. |
| **Apple SMC readout** | Air7,1, Pro11,3 and Mini7,1 on captured resources. | Existing worker, exact SMC resources, key encodings and expected fan count. | Compare paired time-series and refuse mismatched metadata. Pro8,1 already has bounded fan and thermal readout. |
| **Pro8,1 CS4206 audio follow-up** | Left-channel playback on working hardware and independently qualified headphones. | Integrated CS4206 profile, verified working speakers or headphones, and captured pin and GPIO routes. | Check left/right tones, jack changes and stream teardown. |

Two active experiments have narrow evidence checkpoints that can run alongside
the P0/P1 work on their own units. Keep their current owners and frozen test
conditions. A completed experiment supports only the stated capability.

| Active experiment | Dependency and next physical proof |
| --- | --- |
| **Pro11,2 Realtek USB Wi-Fi** | The integrated RTL8188CUS and RTL8822BU 2.4 GHz trials reached acknowledged DHCP Discover with no Offer. Reproduce the receive window on the exact adapter, then qualify DHCP and traffic. [Merged PR #577](https://github.com/PaulMDemers/SrvrOS/pull/577) |
| **Air7,2 Broadwell GPU ownership** | Latest native 10 ms park attempt captured one RC6 sample and missed the second inside the bound. Candidate `84d038a6` brackets the window with full inherited backing checks. Verify two timely RC6 samples and reacquisition, preserved display/backing and safe retirement. A traffic-exclusion claim additionally needs fresh acknowledgements from all five engines, a fresh L3 pulse with WiDi closed and the required held samples. [Branch at `84d038a6`](https://github.com/PaulMDemers/SrvrOS/blob/84d038a6b7177f20d51d3b0449042db1af38cf49/docs/machines/macbookair7-2-current.md) · [PR #301](https://github.com/PaulMDemers/SrvrOS/pull/301) |

[Network and radio references](hardware-references/network-radio.md) · [Audio references](hardware-references/audio-camera-expansion.md) · [Attended device checklist](device-acceptance.md)

## P2 — Add independent drivers and storage or display capabilities

| Driver or capability | Machines and capability unlocked | Dependencies | Physical acceptance |
| --- | --- | --- | --- |
| **Physical AHCI qualification** | Air6,1 Marvell `1b4b:9183`, Pro11,2 Samsung `144d:1600` and Pro8,1 Intel `8086:1c03`. Mini7,1, Air7,2 and other units follow their actual fitted controllers. Enables qualified native disk access. | Existing AHCI driver, captured controller/drive/sector details, read-only admission, disposable write target and independent recovery. For native installation also require matching installer and recovery proof. | Compare read-only IDENTIFY and known blocks against Ubuntu. On disposable media write/flush, cold read back exact bytes and verify controller/DMA retirement and unchanged recovery media. Capture any controller-specific refusal. Run install, exact installed boot and recovery as a separate milestone if internal installation is in scope. |
| **Broadcom PCIe Ethernet reuse** | Mini7,1 only if capture confirms a compatible controller and PHY. Pro8,1 already has matched BCM57765 coverage. | Capture revision, PHY, BAR and IRQ mapping. | Verify production link, DHCP, sustained traffic and unplug/reconnect with clean shutdown. |
| **Pro battery/AC and sensor profiles** | Pro11,2, then Air7,1 and Pro11,3 if capture confirms compatible resources. Pro8,1 already has independent read-only coverage. | Exact firmware resources and an opt-in cache owner for the new profile. | Compare battery values and AC transitions with Ubuntu and verify service retirement. |
| **Broadwell native scanout and tear-free flips** | Air7,2 first. Air7,1 can later qualify an independent Broadwell profile. | Complete GPU/display ownership, backing lifetime and cache/translation proofs, verified publication/restoration and vblank/live-latch evidence. Preserve the firmware framebuffer path through qualification. | Prove safe ownership handoff and restore, then opt-in native flips with actual programmed/live surface transitions and frame progress. Exercise drag/scroll, repeated acquire/release and ownership fault cleanup with no lost display. Capture the native workload visibly and verify restored original state. |
| **Haswell/Sandy Bridge modesetting and external display** | Air6,1 and Pro11,2 Haswell, Pro8,1 Sandy Bridge, and planned units on confirmed GPU routes. | Each generation's actual GPU, connector, backing and power route. Internal LVDS/eDP and external HDMI/DP need their own state and link evidence. | Per unit establish stable ordinary display and read-only ownership evidence. Qualify one connector and controlled mode, then verify unplug/replug and restoration. |
| **HDMI/DisplayPort HDA** | Air6,1 and Pro11,2 captured Haswell codec `8086:2807` first. Other units follow their own display and codec route. | Working display link, HDA pin/converter routing, valid ELD and a matched sink. | Verify sink ELD and audible stereo, then mute, disconnect/reconnect and safe stop with analog audio still functional. |
| **HDA microphone/input** | Air6,1, Air7,2, Pro11,2 first after route capture. Pro8,1 after its CS4206 profile. Planned models follow their exact codec and input. | Input DMA owner, supported sampling format, actual ADC/pin/bias and stream-tag routing. | Capture a bounded generated test tone, confirm channel, rate and gain, repeat open/stop, and verify DMA release and continued playback operation. Qualify headset microphone and Mini line input separately if needed. |

[Storage references](hardware-references/usb-storage-input.md#physical-ahci-nvme-and-sd-readers) · [Display and power references](hardware-references/display-power.md) · [Analog and display audio references](hardware-references/audio-camera-expansion.md)

## P3 — Start when the hardware or intended workload requires it

| Driver or policy | First machines and capability unlocked | Gate before implementation | Physical acceptance |
| --- | --- | --- | --- |
| **NVMe** | Any unit confirmed to use NVMe, including a replacement drive. | Actual controller/namespace and intended native disk workflow. Base, PCIe transport and NVM commands, reset/queue ownership and QEMU NVMe rehearsal. | Identify controller and namespace and read known blocks. On a disposable target verify write/flush across reboot, timeout/reset handling and safe DMA retirement. |
| **RTL8822BU USB Wi-Fi** | Air6,1 and Pro11,2 Netgear `0846:9055`, for a verified dual-band path. | Exact USB speed, endpoints, eFuse/board calibration, firmware provenance and regulatory limits. Separate radio path from the Edimax and RTL8188CU. | Qualify cold receive and bounded transmit. Exercise association and IP traffic on each permitted target band independently, plus replug, resource retirement and concurrent workspace use. |
| **Broadcom internal Wi-Fi** | BCM4360 `14e4:43a0` for Air6,1 and Pro11,2. Pro8,1 BCM4331 has bounded connection coverage. | Exact board data, PHY, firmware and USB/PCI transport as captured. | Test cold/warm association, DHCP, sustained traffic and AP outage recovery on each matched device. |
| **Bluetooth HCI and host support** | Air6,1 `05ac:828f` and Pro11,2 `05ac:8289` first. | Captured USB interfaces, controller initialization and firmware, HCI transport and host packet ownership. Audio profiles need separate transport and stack work. | Identify the real controller and exercise passive discovery with clean detach. Then qualify pairing and reconnection for one intended peripheral and check Wi-Fi/USB coexistence. |
| **FaceTime HD camera and USB camera paths** | Pro11,2 PCIe `14e4:1570` first. Other models need PCI or USB class identification. | PCIe ISP firmware/sensor and exact power/interrupt/DMA resources, or verified USB UVC descriptors and the required host transfer type. | Boot and stop the camera provider, capture fresh frames in one declared mode, verify indicator and stop/power behavior, then reopen. Prove safe buffer/power retirement and failure cleanup. |
| **SD card reader** | Additional units with a verified reader identity, including Mini7,1 if present. Pro8,1 has a matched read-only Files path. | Physical PCI/USB identity and card/format capture. Q35 SDHC provides a separate read-only reference. | Compare known-file hashes, safe eject, reinsertion and unchanged media. |
| **UHCI companion USB** | Pro8,1 ports or peripherals actually routed to `8086:1c2c`/`1c27`. | Capture a required route through a companion controller. Confirm controller/port handoff and queue stop without disturbing the EHCI topcase path. | Enumerate the exact target at its captured speed, exercise its intended I/O, then prove stop, disconnect and retirement. Rerun existing EHCI keyboard/storage checks on that machine. |
| **Pro11,3 NVIDIA/GMUX** | Pro11,3 switchable graphics and any connector routed only through the discrete GPU. | First boot on the inherited route. Confirm both PCI identities, active GMUX resources, display/audio wiring, ownership and reversible power/routing transitions. | Qualify output on the selected route, then separately prove switching and restore with original scanout protection. Check both display visibility and subsequent recovery. |
| **Thunderbolt NHI, DP/PCIe tunnels and hotplug** | Any unit with a captured controller and required Thunderbolt peripheral. | Exact NHI/controller generation, topology, connection manager and hotplug/DMA isolation. VT-d work is gated by a concrete DMA admission requirement. | Verify host identity, then one intended tunnel with repeated attachment/removal and safe resource retirement. Test direct monitor routing independently from a Thunderbolt tunnel. |
| **VT-d DMA admission and retirement** | A unit and endpoint with a demonstrated isolation or ownership dependency, such as a required tunneled PCIe device. Air6,1 has a bounded read-only diagnostic to build on. | Exact DMAR scope, live firmware mapping state and resource admission. Prove the software translation/invalidation path and its recovery in fixtures before changing a mapping on hardware. | Verify one isolated, admitted mapping, controlled DMA completion and invalidation/unmap. Exercise refusal and fault recovery and preserve the original device path and subsequent Ubuntu boot. |
| **CPU idle, frequency and SMP** | Air6,1 and Air7,2 are measurement candidates. Other Intel units require matching firmware and topology capture. | CPUID, topology, power and interrupt evidence, timer wake and fallback. General SMP also needs scheduler/address-space ownership and AP retirement. | Compare matched idle/load/recovery measurements while preserving input, USB and audio. For SMP verify AP entry/exit, cross-core wakeups and shared-state integrity on the tested workload. |
| **SMC fan control** | Matched Air/Pro and Mini units with a demonstrated thermal control need. | Accepted SMC readout, exact fan keys, safe limits, firmware failsafe and verified restoration. | Observe bounded command and tachometer response under an attended workload, then restore native control. Exercise refusal and fallback while tracking temperatures. |
| **Ambient light and keyboard illumination** | Laptops with confirmed sensor and keyboard illumination hardware. | Actual SMC or device interface, key encodings and reversible illumination control. | Match read-only samples under two known light conditions. Qualify one reversible brightness change and restore the previous level. Automatic policy gets a separate test. |
| **Charger policy** | Laptop units with accepted battery/AC readout and a concrete policy requirement. | Exact charger control semantics, ownership, safe limits and firmware restoration. | First prove the requested policy under a bounded attended charge/AC transition and verify firmware policy resumes on exit and refusal. |
| **Suspend/resume** | Laptop units after ordinary input, panel and storage work. Mini7,1 if its use requires sleep. | Verified ACPI and device quiescence, flush, wake sources, restore/reinit and the existing recovery path. Qualify lid/power-button events separately. | Attended sleep and wake with console, panel, input and storage restored. Repeat through the intended wake sources and compare persisted data and offline allocation. |
| **FireWire OHCI** | Pro8,1, for an identified peripheral. | Confirmed OHCI function, bus reset/self-ID and the peripheral protocol. | Verify the real topology and one bounded device operation, then detach with DMA retired. |
| **ATAPI optical drive** | Pro8,1 with its SuperDrive or another confirmed ATAPI drive. | SATA/ATAPI packet path, actual media and filesystem required by the workload. | Read known disc blocks, exercise media-change/eject, verify clean stop and preserve other storage. |
| **Apple IR receiver** | Mini7,1 with the captured receiver and an intended remote. | Actual USB HID interface and matched Apple IR report format. | Pair one known remote, verify key events including repeat and release, and check for unintended keyboard events. |

## Physical test and handoff

1. **Bind the trial to the unit.** Record firmware, applicable PCI/USB and
   codec details, exact OS and submodule commits, staged release, unit-specific
   workspace, Ubuntu default and known-good recovery. Capture only the missing
   evidence for the milestone. [Ubuntu device workflow](ubuntu-device-agent-setup.md) · [Machine record template](machines/TEMPLATE.md)
2. **Rehearse the matched image.** Run the focused host fixtures for the
   changed driver and refusal/teardown behavior. Boot the exact staged image in
   the appropriate VM, verify checklist delivery and recovery, and retain the
   affected existing-path regressions. Use the device's existing limits and
   receipts for comparative work. [Hardware test guide](automated-hardware-tests.md)
3. **Exercise the actual capability.** Use a device-local run record and the
   existing authorization and recovery workflow. Separate human observations
   such as audible channels, brightness and gestures from software receipts.
   Before closing any trial, require the terminal proof appropriate to the driver,
   including stop/unmount or restoration, and subsequent Ubuntu recovery.
4. **Collect and classify the result.** Match the release and session. Verify
   reported data and prior-file integrity where storage participated, and record
   exact capabilities passed, failed or still missing. Before enabling a new
   profile in `main`, rerun relevant integration and fallback checks. Extend
   support status only for the tested unit, route and behavior. [Device coordination](agent-coordination.md)
