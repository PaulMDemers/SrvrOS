# SrvrOS computer and driver inventory

See the [device compatibility matrix](device-compatibility.md) for the
December 2026 comparison across all recorded models.

Reviewed November 30, 2026, against integration base `d93fcc865`. Physical results apply to the recorded unit, hardware configuration,
and test image. An **accepted** function passed a recorded hardware trial.
**Partial** coverage identifies a narrower working function or diagnostic.
**Verify** identifies an existing path that still needs device-specific evidence.
**Implement** identifies a missing operational driver or capability in the
reviewed baseline. PCI and USB IDs are hexadecimal vendor:device pairs. A
hardware ID from Ubuntu establishes the component identity.

The [hardware driver knowledge base](hardware-references/README.md) links
specifications and upstream code for the open device and platform work.
The [driver implementation plan](driver-implementation-plan.md) ranks that work
and records machine dependencies and physical acceptance tests.

## Computers and execution environments

| Computer or environment | SrvrOS support | Evidence |
| --- | --- | --- |
| **MacBookAir7,2 / A1466** | Native reference desktop. Internal panel, keyboard, trackpad, brightness, speakers/headphones, one-fan telemetry, opt-in battery/AC, USB workspace, and a matched USB Ethernet adapter have bounded physical evidence. | [Machine record](machines/macbookair7-2.md) · [Air parity review](air-profile-parity.md) |
| **MacBookAir6,1** | Independent native desktop. Internal panel, keyboard, trackpad, brightness, speakers/headphones, one-fan telemetry, opt-in battery/AC and USB workspace have bounded physical evidence. Networking remains unverified. | [Machine record](machines/macbookair6-1.md) · [Air parity review](air-profile-parity.md) |
| **MacBookPro11,2 / A1398** | Independent native Retina desktop at 2×, built-in input, brightness, speakers, CPU/two-fan telemetry, USB workspace, matched USB Ethernet and the specific Edimax 5 GHz USB Wi-Fi setup. | [Machine record](machines/macbookpro11-2.md) · [USB Wi-Fi](usb-wifi.md) |
| **MacBookPro8,1** | Native 1280 × 800 desktop, built-in keyboard and trackpad, brightness, read-only telemetry, USB workspace, BCM57765 Ethernet and bounded BCM4331 Wi-Fi. Each result applies to its recorded release. | [Machine record](machines/macbookpro8-1.md#capability-ledger) · [Merged PR #552](https://github.com/PaulMDemers/SrvrOS/pull/552) |
| **MacBookAir7,1 / A1465** | Linux inventory confirms 1366×768, topcase 05ac:0290 and CS4208 subsystem 106b:7d00. Native 1366×768 desktop, guided keyboard (10/10), trackpad button and scroll activity, and USB document and screenshot persistence observed. Tap-to-click and automatic recovery remain open. | [Machine record](machines/macbookair7-1.md) |
| **MacBookPro11,3 / A1398** | Planned dual-GPU Retina model. Confirm Intel/NVIDIA GT 750M, firmware display routing, GMUX and display audio on the actual unit. | [Machine record](machines/macbookpro11-3.md) |
| **Macmini7,1 / A1347** | Planned late-2014 desktop. Identify the installed drive/controller, display connection, built-in Ethernet and audio routes. Initial input is wired USB keyboard/mouse. | [Machine record](machines/macmini7-1.md) |
| **QEMU x86_64 / Q35** | Supported emulator target with repeatable boot, desktop, storage and network tests. Q35 legacy-device and modern VirtIO configurations have separate coverage. | [Project README](../README.md) · [VirtIO baseline](virtio-baseline.md) |
| **Apple Silicon Mac running macOS** | ARM64 build and UI development host. Runs x86_64 SrvrOS in QEMU TCG. The kernel build targets x86_64. | [macOS development](macos-development.md) · [UI host record](machines/apple-silicon-ui-host.md) · [Build targets](../Makefile) |

The accepted native desktop configurations use a firmware framebuffer and a
RAM boot image with a separate USB workspace. The repository also has installed
disk qualification in QEMU. Other physical PC models have no qualification in
the reviewed records. [Support status](status.md) · [Disk installation](disk-installation.md)

## Native component matrix

The machine columns describe integrated driver paths and their recorded
physical evidence.
Each source link points to the implementation or evidence for the row.

| Component | MacBookAir7,2 | MacBookAir6,1 | MacBookPro11,2 | MacBookPro8,1 | Driver status and remaining work |
| --- | --- | --- | --- | --- | --- |
| **Boot display and GPU** | Intel HD 6000 `8086:1626`, 1440×900 eDP. Desktop accepted. | Intel `8086:0a26`, 1366×768 eDP. Desktop accepted. | Intel Iris Pro `8086:0d26`, 2880×1800 Retina. Desktop accepted at 2×. | Intel Sandy Bridge `8086:0126`; internal LVDS is 1280×800 in Ubuntu. Native 1280 × 800 desktop verified. | **Partial.** Firmware framebuffer presents the desktop. Air7,2 Broadwell scanout ownership and tear-free flips are in draft PR #301. Air6,1 Haswell has bounded read-only observations. [Presentation code](../kernel/src/display_present.c) · [Air6,1 ownership record](macbookair6-1-display-ownership.md) · [PR #301](https://github.com/PaulMDemers/SrvrOS/pull/301) |
| **Internal panel backlight** | Broadwell profile accepted. | Haswell profile accepted at 5–100%. | Haswell/Retina profile accepted. | Sandy Bridge brightness adjustment and restoration verified. | **Accepted** on the four recorded units. [Backlight driver](../kernel/src/drivers/backlight.c) · [Pro8,1 ledger](machines/macbookpro8-1.md#capability-ledger) |
| **USB host and hubs** | Intel xHCI `8086:9cb1`. | Intel xHCI `8086:9c31`. | Intel xHCI `8086:8c31`. | Both Intel EHCI controllers (`8086:1c2d`, `8086:1c26`) enumerated native devices. Internal hub `0424:2513` provides the split route to the topcase. UHCI `8086:1c2c`/`8086:1c27` observed in Ubuntu. | **Accepted** xHCI routes for the recorded devices. **Accepted** EHCI routes from merged PR #552, with exact routes and bounded profiles. **Implement** UHCI if a required physical route needs it. [xHCI driver](../kernel/src/drivers/xhci.c) · [EHCI branch record](https://github.com/PaulMDemers/SrvrOS/blob/d29e669f5d7fa63444ab79c3f5523adf56b9f837/docs/machines/macbookpro8-1.md) |
| **Built-in keyboard** | Apple topcase `05ac:0291`, accepted. | `05ac:0290` rev `0171`, accepted. | `05ac:0262`, accepted. | `05ac:0245`, monitor and desktop typing verified. | **Accepted** on recorded USB routes. [xHCI](../kernel/src/drivers/xhci.c) · [EHCI](../kernel/src/drivers/ehci_keyboard.inc) |
| **Built-in trackpad** | Pointer, drag, scroll and bounded secondary click. | Pointer, drag, scroll and bounded tap/typing suppression. Secondary tap remains open. | Native pointer/input. Latency qualification remains open. | Wellspring5 Type 2 over EHCI. Motion, clicks, two-finger scroll and held-click dragging verified. | **Accepted** exact profiles with per-model gesture limits. [Apple decoder](../kernel/src/drivers/apple_trackpad.c) · [Pro8,1 ledger](machines/macbookpro8-1.md#capability-ledger) |
| **USB mass storage and exFAT workspace** | Native read/write/flush and saved-file workloads accepted. | Native read/write and concurrent desktop/audio workloads accepted. | Captured flash drive `13fe:6700`. Native workspace and safe return accepted on recorded releases. | EHCI desktop Text save and reopen and report persistence verified. | **Accepted** xHCI USB bulk-only/SCSI path on matched workloads. **Accepted** bounded EHCI desktop storage. Wider drive and hot-unplug coverage remains open. [USB storage driver](../kernel/src/drivers/usb_storage.c) · [Hardware workflow](hardware-development.md) · [EHCI branch record](https://github.com/PaulMDemers/SrvrOS/blob/d29e669f5d7fa63444ab79c3f5523adf56b9f837/docs/machines/macbookpro8-1.md#capability-ledger) |
| **Internal SATA/AHCI storage** | Internal-disk acceptance absent from the laptop profile. | Apple SSD SD0128F on Marvell `1b4b:9183`. | Apple SSD SM0256F on Samsung `144d:1600`. | Internal SATA on Intel `8086:1c03`. The EFI partition was used to stage the boot payload. | **Verify.** The AHCI driver has QEMU coverage. Qualify exact physical controller, media, read/write/flush and recovery before claiming internal-disk support. [AHCI driver](../kernel/src/drivers/ahci.c) · [Support status](status.md) |
| **NVMe storage** | No qualified drive. | Captured drive uses AHCI. | Captured drive uses AHCI. | Captured drive uses SATA/AHCI. | **Implement** NVMe for units with an NVMe drive. Capture the exact factory or replacement controller first. [Support status](status.md) · [Expansion plan](apple-hardware-expansion-plan.md) |
| **Analog HDA audio** | `8086:9ca0` / CS4208 `1013:4208`, subsystem `106b:7e00`. Speakers/headphones and bounded PCM accepted. | `8086:9c20` / CS4208, subsystem `106b:7100`. Speakers/headphones and bounded PCM accepted. | `8086:8c20` / CS4208, subsystem `106b:5e00`. Speakers and automatic headphone switching have bounded evidence. Sound updates are integrated in PR #577. | `8086:1c20` / CS4206 `1013:4206`, subsystem `106b:1c00`. Right speaker and teardown verified. | **Accepted** matched CS4208 playback routes. **Verify** left-channel output on working Pro8,1 hardware. Capture completion evidence for Pro11,2 Sound controls on an integrated candidate. [Audio driver](../kernel/src/drivers/audio.c) · [HDA codec profiles](../kernel/src/drivers/hda_codec.c) · [Pro11,2 audio branch record](https://github.com/PaulMDemers/SrvrOS/blob/92226f94/docs/machines/macbookpro11-2.md) |
| **HDMI/display audio** | Display HDA appears in GPU ownership experiments. | HDMI HDA `8086:0a0c` / codec `8086:2807`; bounded controller snapshots only. | HDMI HDA `8086:0d0c` / codec `8086:2807` captured. | Intel HDMI audio observed. | **Implement** an operational display-audio route and qualify it independently of analog playback. [Audio implementation](../kernel/src/drivers/audio.c) · [Air6,1 display-audio observations](macbookair6-1-display-ownership.md) |
| **Microphone/audio input** | No accepted capture route. | No accepted capture route. | No accepted capture route. | Capture route still to inventory. | **Implement** HDA capture and match microphone routes against the codec and machine. [Audio implementation](../kernel/src/drivers/audio.c) · [HDA codec profiles](../kernel/src/drivers/hda_codec.c) |
| **CPU temperature and SMC fans** | Read-only CPU temperature and one fan accepted. | Read-only CPU temperature and one fan accepted. | Read-only CPU temperature and two fans accepted. | Read-only internal fan, core and package readings verified. | **Accepted** readout on captured firmware matches. Fan control is separate implementation work. [SMC](../kernel/src/drivers/smc.c) · [Thermal driver](../kernel/src/drivers/thermal.c) · [Power telemetry](power-telemetry.md) |
| **Battery, charger and AC status** | Opt-in EC/SMBus cached battery and AC transitions accepted. | Independent opt-in battery/AC sampling and desktop coexistence accepted. | Battery profile and native checks deferred. | Read-only battery and connected/disconnected AC transitions verified. | **Accepted** bounded read-only Air service. **Verify and implement** Pro-specific resources and lifecycle as needed. Keep calibration, charging policy and suspend separate. [Power driver](../kernel/src/drivers/power.c) · [Battery service](battery-service.md) |
| **CPU idle, ACPI and suspend** | Read-only Broadwell idle-residency and CPU0/package diagnostics. | Bounded Haswell MWAIT/AP diagnostics reached coordinated core C3. Package C3 was zero in the recorded native short rounds. | Ordinary x86_64 boot; no accepted laptop suspend/resume. | Attended lid-triggered S3 wake and same-session desktop recovery verified. | **Partial.** CPU0 is the normal execution baseline and VM AML fixtures cover their own profile. **Implement** and qualify general suspend/resume and broader power policy. General SMP scheduling remains open. [Air parity review](air-profile-parity.md) · [ACPI source](../kernel/src/acpi.c) · [uACPI port](../ports/srvros/uacpi/PORT.md) |
| **Wired Ethernet** | Matched `0b95:1790` CDC ECM with DHCP/DNS/HTTP and cable recovery. | No accepted Ethernet adapter. | Matched CDC ECM with independent DHCP/DNS/HTTP evidence. | BCM57765 `14e4:16b4` with connected/disconnected startup, 1 Gb/s DHCP and cable recovery. | **Accepted** bounded paths on the recorded units. Identify Mini7,1 Ethernet before choosing a driver. [ECM](../kernel/src/drivers/usb_ecm.c) · [Pro8,1 ledger](machines/macbookpro8-1.md#capability-ledger) |
| **Internal Wi-Fi** | No accepted internal Wi-Fi. | `14e4:43a0` BCM4360 captured. | `14e4:43a0` BCM4360 captured. | BCM4331 `14e4:4331` has bounded Settings connect/reconnect and cold-start results. | **Partial** BCM4331 coverage. Implement the separate BCM4360 path and check AP outage and reassociation on BCM4331. [Pro8,1 ledger](machines/macbookpro8-1.md#capability-ledger) · [Radio references](hardware-references/network-radio.md) |
| **USB Wi-Fi** | No accepted unit configuration. | Netgear `0846:9055` rev `0210`, RTL8822BU in Ubuntu. | Matched Edimax MT7610U has bounded 5 GHz evidence. Integrated RTL8188CUS and RTL8822BU opt-in profiles stalled at DHCP in the latest 2.4 GHz matrix. Edimax desktop hostname resolution also remained open. | No accepted USB Wi-Fi configuration. | **Partial** per adapter and host. [USB Wi-Fi](usb-wifi.md) · [Merged PR #577](https://github.com/PaulMDemers/SrvrOS/pull/577) |
| **Bluetooth** | No accepted provider. | Apple USB `05ac:828f` captured. | Apple USB `05ac:8289` captured. | Inventory and acceptance pending. | **Implement** Bluetooth transport and host stack. [Air6,1 inventory](machines/macbookair6-1.md#initial-inventory-2026-10-22) · [Pro11,2 record](machines/macbookpro11-2.md) · [Support status](status.md) |
| **Camera** | No accepted provider. | Inventory needed. | PCIe FaceTime HD `14e4:1570` captured. | No USB video device seen in the separate EHCI topology trial or Ubuntu. | **Partial** opt-in root xHCI bulk MJPEG diagnostic with modeled capture and QEMU absence coverage. The PCIe ISP and physical USB paths need their own qualification. [Trial](hardware-references/lower-device-trials.md#save-one-usb-webcam-jpeg) · [PR #574](https://github.com/PaulMDemers/SrvrOS/pull/574) |
| **SD card reader** | Inventory needed. | Inventory needed if present. | Inventory needed. | Native read-only Files mount, eject and reinsertion verified on the matched SDXC path. | **Accepted** bounded Pro8,1 Files path. The separate Q35 SDHC monitor fixture covers whole-card read-only exFAT and teardown. Identify controllers on other machines. [Pro8,1 record](machines/macbookpro8-1.md#sdxc-files-integration) · [QEMU trial](hardware-references/lower-device-trials.md#read-only-sdhc-volume-in-qemu) |
| **Thunderbolt** | No accepted provider. | No accepted provider. | No accepted provider. | No accepted provider. | Identify the actual controllers before implementing support. External display, hotplug and PCIe tunneling need separate qualification. [Expansion plan](apple-hardware-expansion-plan.md) |

### Additional device evidence

- **Air7,2 display, `84d038a6`.** The prior native park trial captured the first RC6 sample and missed the second within the 10 ms window. The next candidate brackets the window with full inherited backing checks. The desktop still uses the firmware framebuffer. [Current device-branch record](https://github.com/PaulMDemers/SrvrOS/blob/84d038a6b7177f20d51d3b0449042db1af38cf49/docs/machines/macbookair7-2-current.md) · [PR #301](https://github.com/PaulMDemers/SrvrOS/pull/301)
- **Pro11,2 sound, `92226f94`.** Automatic speaker/headphone switching has operator and diagnostic evidence. The operator also confirmed volume, mute, manual routing and unplug during playback. The saved log stops before those later actions and lacks the final exit receipt. [Sound branch record](https://github.com/PaulMDemers/SrvrOS/blob/92226f94/docs/machines/macbookpro11-2.md)

## Emulated hardware drivers

| Q35 device or subsystem | What the repository exercises | Source |
| --- | --- | --- |
| Standard VGA display | Firmware framebuffer desktop with standard VGA selected. | [QEMU launch targets](../Makefile) · [macOS launcher](../tools/macos/run.py) |
| Input and USB | PS/2 keyboard/mouse paths plus a separate QEMU xHCI profile for USB HID and mass storage. | [PS/2 keyboard](../kernel/src/arch/x86_64/keyboard.c) · [PS/2 mouse](../kernel/src/arch/x86_64/mouse.c) · [xHCI](../kernel/src/drivers/xhci.c) |
| ICH9 AHCI and Intel e1000 | AHCI storage and guest persistence, and the Intel 82540EM NIC with IPv4 traffic. | [AHCI](../kernel/src/drivers/ahci.c) · [e1000](../kernel/src/drivers/e1000.c) · [Test guide](testing.md) |
| Emulated Intel HDA | Bounded playback and audio regression paths. | [Audio driver](../kernel/src/drivers/audio.c) · [Hardware workflow](hardware-development.md) |
| Modern PCI VirtIO | GPU 2D presentation `1af4:1050`, keyboard/mouse/tablet `1af4:1052`, block `1af4:1042`, network `1af4:1041` and RNG `1af4:1044`. Recorded guest tests cover desktop, disk persistence, input, networking and entropy. The transport uses polling and modern PCI split queues. | [VirtIO baseline](virtio-baseline.md) · [PCI transport](../kernel/src/drivers/virtio_pci.c) |
| ACPI, PCI and x86 platform | Early firmware tables, PCI discovery, interrupt controllers, clocks, and explicitly scoped Q35 AML work/EC fixtures. | [ACPI](../kernel/src/acpi.c) · [x86 architecture](../kernel/src/arch/x86_64/arch.c) · [uACPI port](../ports/srvros/uacpi/PORT.md) |

## What the remaining work requires

| Work type | Components |
| --- | --- |
| **Qualify an existing path on the actual unit** | Physical AHCI devices, Pro11,2 Sound controls on an integrated image, longer Pro8,1 desktop USB workloads, and the Pro11,3 and Mini7,1 baseline boots. Capture firmware, PCI, USB/HID, codec and storage identity before reusing a profile. |
| **Complete experimental implementations** | Broadwell native scanout and tear-free flips, and the Pro11,2 Realtek USB Wi-Fi data path. |
| **Add missing drivers or capabilities** | BCM4360 internal Wi-Fi, Bluetooth, the captured FaceTime camera, NVMe, and display audio/microphone paths. Add GMUX/GPU switching, SD readers, Thunderbolt and UHCI where the intended configuration requires them. |
| **Add platform policies with their own acceptance** | Suspend/resume, broader CPU idle/frequency control, native ACPI ownership for new firmware profiles, and fan control. Read-only telemetry is already usable on the matched units. |

Use the [machine record template](machines/TEMPLATE.md) for new unit captures
and the [device coordination guide](agent-coordination.md) for exact-source
verification and shared driver changes.
