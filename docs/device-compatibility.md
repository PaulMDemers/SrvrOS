# SrvrOS device compatibility

Baseline reviewed 19 December 2026 against [main at 300e05a0e](https://github.com/PaulMDemers/SrvrOS/commit/300e05a0e).
The Air6,1 Wi-Fi results include the two-boot test of release `14a29ac3c1550661`.
Air6,2 reviewed 22 December 2026 through [private Home release `11b8a6446c8a4dd3`](machines/macbookair6-2.md#saved-wi-fi-desktop-return-11b8a6446c8a4dd3).
Air7,1 reviewed 22 December 2026 through [Saved Home release `7d205a635fa64b5c`](machines/macbookair7-1.md#saved-home-trackpad-timing).

Seven Intel Macs have run the native desktop. Six have demonstrated tear-free
presentation on the internal panel. Six have connected using built-in Wi-Fi.
Two more models are planned. No model has a qualified internal-disk installation.

**How to read the tables** — **Yes** means the function worked on the recorded
unit. **Limited** means only part of the named function worked or the evidence
has a specific restriction. **Probe** means discovery or diagnostics only.
**Blocked** means a known technical obstacle remains. **—** means no qualifying
native result was found. A blank in the evidence is not proof of incompatibility.
The tables combine results across releases. Check the profile notes before
assuming two functions work together. Air and Pro abbreviate MacBookAir and
MacBookPro. Match the full model identifier, including the digit after the comma.

## Desktop and display

| Capability | Air6,1 | Air6,2 | Air7,1 | Air7,2 | Pro8,1 | Pro11,2 | Pro12,1 |
| --- | --- | --- | --- | --- | --- | --- | --- |
| Native desktop | Yes | Yes | Yes | Yes | Yes | Yes | Yes |
| Internal panel | 1366×768 | 1440×900 | 1366×768 | 1440×900 | 1280×800 | 2880×1800 | 2560×1600 |
| Desktop scale | 1× | 1× | 1× | 1× | 1× | 2× | 2× |
| Tear-free page flips | Yes | Yes | Yes | Yes | Yes | Yes | Blocked |
| Built-in keyboard | Yes | Yes | Yes | Yes | Yes | Yes | Yes |
| Trackpad pointer and clicks | Yes | Yes | Yes | Yes | Yes | Yes | Yes |
| Two-finger scrolling | Yes | Yes | Yes | Yes | Yes | Yes | Yes |
| Panel brightness | Yes | Yes | Yes | Yes | Yes | Yes | Yes |
| Keyboard illumination | Yes | Limited | Yes | Yes | — | Yes | Limited |

Page flips describe presentation of a completed frame. They establish no
general GPU rendering or 3D acceleration. Screen dimensions are panel pixels.
Trackpad entries do not cover every gesture, tap threshold or palm rejection.

## Audio, sensors and power

| Capability | Air6,1 | Air6,2 | Air7,1 | Air7,2 | Pro8,1 | Pro11,2 | Pro12,1 |
| --- | --- | --- | --- | --- | --- | --- | --- |
| Built-in speakers | Yes | Limited | Limited | Yes | Limited | Yes | Yes |
| Wired headphone playback | Yes | — | Probe | Yes | — | Yes | — |
| CPU temperature | Yes | Yes | Yes | Yes | Yes | Yes | Yes |
| Fan speed readout | 1 fan | 1 fan | 1 fan | 1 fan | 1 fan | 2 fans | 1 fan |
| Battery level | Yes | Yes | Yes | Yes | Yes | Yes | Yes |
| Unplug and reconnect | Yes | Yes | Yes | Yes | Yes | Yes | Limited |
| Lid suspend and wake | — | — | — | — | Yes | Yes | — |

Fan and battery readings are observations. Fan control, charger control and
runtime estimates require separate evidence. GPU idle or CPU sleep-state
measurements do not count as a lid suspend and wake cycle.

## Networking and storage

| Capability | Air6,1 | Air6,2 | Air7,1 | Air7,2 | Pro8,1 | Pro11,2 | Pro12,1 |
| --- | --- | --- | --- | --- | --- | --- | --- |
| Built-in Wi-Fi | Yes | Yes | Yes | Yes | Limited | Yes | Blocked |
| USB Wi-Fi | — | — | — | Yes | — | Yes | — |
| Wired Ethernet | — | — | — | USB ECM | BCM57765 | USB ECM | — |
| Persistent USB workspace | Yes | Yes | Yes | Yes | Yes | Yes | Yes |
| External ext4 system boot | — | — | — | Limited | — | — | — |
| Internal SSD file access | Probe | Read-only | — | Read-only | — | — | — |
| SDXC in Files | — | — | — | — | Read-only | — | — |

The usual Home desktop runs from RAM with a separate USB workspace. Keep the host OS
and recovery image available. No reviewed unit has an accepted native path for
general internal-disk writes, Bluetooth, microphone recording, camera capture
or HDMI audio playback. An enumerated device, Linux driver or VM test alone
does not qualify a physical device.

## Model notes and evidence

### MacBookAir6,1

- [Tear-free Home and Wi-Fi](machines/macbookair6-1.md#connected-drag-pacing-under-gateway-traffic) ran together with laptop services. The gateway test delivered 1,040 replies in 1,041 attempts with 2,655 on-time latches.
- The private BCM4360 release `14a29ac3c1550661` verified [saved WPA2 networks and automatic connection at startup](machines/macbookair6-1.md#saved-networks-in-tear-free-home). Recovery after an access point outage and bulk throughput remain unverified on this unit.
- [Unified Home](machines/macbookair6-1.md#unified-home-controls-and-battery-idle-dimming) reached keyboard level 255, handled the slider and turned the light off on exit. Battery idle dimming restored the panel on input and AC. [Cold and warm SSD discovery](machines/macbookair6-1.md#native-cold-and-warm-discovery-return) verified selected sectors without mounting the SSD.

### MacBookAir6,2

- **Display and input.** [Three USB Home launches](machines/macbookair6-2.md#physical-home-return-f485a6abd9575e4c) recorded 1,505 synchronized flips, zero late latches and full display mapping restoration after each exit. Continuous input servicing worked across launches. The extended duration check was waived. [Two-finger scrolling](machines/macbookair6-2.md#physical-vertical-reversal-return-2026-12-15) passed in both vertical directions. Horizontal scrolling remains untested.
- **Power and sensors.** Earlier runs verified the [menu percentage, AC disconnect and reconnect, and panel brightness](machines/macbookair6-2.md#battery-and-brightness-return-2026-12-15) and [CPU temperature and one fan](machines/macbookair6-2.md#sensor-trial-return-2026-12-15-local). The [regular synchronized desktop](machines/macbookair6-2.md#regular-desktop-return-643916abaae1b9c6) confirmed fresh battery data on AC and both sensor services in one session.
- **Storage.** [USB Home](machines/macbookair6-2.md#daily-home-result-and-desktop-diagnostics-scope) restored files and settings. Use `desktop ssd` to opt into [read-only ext4 browsing and SMART](machines/macbookair6-2.md#health-return-and-integration-scope-2026-12-19) on the matched AHCI layout. A [later SSD shutdown](machines/macbookair6-2.md#reopen-return-ce3edc07339ccf6d-and-corrective-scope) stopped at the interrupt-status check. The three-launch USB test did not exercise the SSD.
- **Lighting and audio.** [Keyboard brightness](machines/macbookair6-2.md#keyboard-illumination-range-and-settings) reached 255, but the manual return to zero was unconfirmed. The [speaker test](machines/macbookair6-2.md#first-audio-return) confirmed one tone. Volume, mute and headphones remain unverified.
- **Wi-Fi.** The [private BCM4360 desktop](machines/macbookair6-2.md#saved-wi-fi-desktop-return-11b8a6446c8a4dd3) obtained a DHCP lease, received 3/3 automatic and 4/4 manual Ping replies and retired the radio cleanly. The operator chose a one-time connection. Saved networks and automatic startup passed controller simulations only on this model.

### MacBookAir7,1

- **Display and input.** [Standard Home](machines/macbookair7-1.md#standard-home-presentation) verified tear-free startup and reopening. The operator confirmed [improved trackpad response in Saved Home](machines/macbookair7-1.md#saved-home-trackpad-timing). All 1,827 reports were valid. Seven of 142 drag intervals exceeded 25 ms. [Primary taps](machines/macbookair7-1.md#services-return-and-gpu-handoff) remain unconfirmed.
- **Lighting.** [Panel hotkeys](machines/macbookair7-1.md#keyboard-lighting-trial-2026-12-20) produced 21 brightness changes and restored the original setting on exit. [Keyboard lighting](machines/macbookair7-1.md#full-range-native-return-2026-12-20) reached 255, followed the Settings slider and stopped repeating on key release. The keys went dark on both exits.
- **Audio and sensors.** The [Home services trial](machines/macbookair7-1.md#services-return-and-function-keys) verified an audible speaker tone at 10%, CPU temperature and one fan. The operator also confirmed the audio hotkeys. Stereo playback and wired headphone output remain unconfirmed.
- **Battery.** Home tracked [charger disconnect and reconnect](machines/macbookair7-1.md#native-home-charger-transitions-passed-december-16). One [firmware table mismatch](machines/macbookair7-1.md#ordinary-home-battery-preflight) prevented monitoring. Later boots passed the same checks. The cause remains open.
- **Wi-Fi.** [Private Saved Home](machines/macbookair7-1.md#saved-wi-fi-in-home) automatically joined a saved WPA2 network on channel 10 alongside battery monitoring and tear-free presentation. A separate channel 161 startup test passed five DNS and HTTP checks. Recovery after signal loss remains unverified.

### MacBookAir7,2

- [Two firmware S3 wakes per boot](air72-sleep.md#same-build-repeat)
  passed on two boots of the same release on AC with the lid open.
  Each power-button wake restored the running Home session, panel,
  USB workspace and built-in Wi-Fi. Lid wake from S3 remains unverified.
- [Read-only internal SSD access](disk-installation.md#macbookair72-read-only-ubuntu-volume)
  passed on the Samsung SM0256G. The [unattended hardware check](machines/macbookair7-2-current.md#december-24-read-only-internal-ssd)
  verified two files, SMART and port shutdown. A second physical test
  verified automatic mounting in Home, directory paging in Files and
  opening a linked document in Text. [QEMU](testing.md#air72-home-browsing)
  also verified Home startup with a mismatched drive.
- The experimental [Ubuntu write mode](disk-installation.md#macbookair72-ubuntu-write-access)
  passed a [physical create and replace test](machines/macbookair7-2-current.md#december-25-physical-ssd-write-test)
  on this Air’s existing ext4 partition. In a separate
  [Files trial](machines/macbookair7-2-current.md#december-26-files-write-trial),
  Files duplicated and renamed a document and opened it in Text. Ubuntu
  verified both files after reboot. The merged build also completed the
  Wi-Fi connection and DHCP checks. A later [permission trial](machines/macbookair7-2-current.md#december-26-physical-permission-trial)
  verified root-owned private copies, masked permissions, `cp -p` and
  overwrite. Wi-Fi scanning was incomplete on that run. The subsequent
  [Text trial](machines/macbookair7-2-current.md#december-26-physical-text-saves)
  verified two saves across a close and reopen, preserved file ownership
  and permissions, and completed Wi-Fi and DHCP. Ordinary Home still
  mounts the SSD read-only.
- The [December 24 external ext4 trial](machines/macbookair7-2-current.md#december-24-installed-ext4-system-on-external-usb)
  verified two EFI boots and console file persistence on one 29.3 GiB USB drive
  with AHCI disabled. A 480 MiB stick stopped in recovery before init.
- [Unified Home](machines/macbookair7-2-current.md#unified-home-on-air72) is the reference for saved BCM4360 Wi-Fi, panel and keyboard lighting, speaker controls, battery and sensors together. Connected Home requires the private package. An offline build is available.
- [Direct Edimax USB Wi-Fi](machines/macbookair7-2-current.md#edimax-usb-wi-fi-on-air-home), [removable media](machines/macbookair7-2-current.md#usb-hot-plug-and-removable-media), headphones and [USB Ethernet](machines/macbookair7-2.md) have separate evidence. The matched Ethernet adapter uses CDC ECM.

### MacBookPro8,1

- The [capability ledger](machines/macbookpro8-1.md#capability-ledger) covers BCM57765 Ethernet, BCM4331 Wi-Fi on 2.4 GHz and analog playback. The right speaker worked. The unit's broken left speaker prevents stereo confirmation.
- [Lid wake and network recovery](machines/macbookpro8-1.md#network-resume-camera-and-sdxc-follow-up) have separate wired and wireless trials. [SDXC Files](machines/macbookpro8-1.md#sdxc-files-integration) covers a matched exFAT layout. A separate scratch-file write does not establish writable Files support.

### MacBookPro11,2

- [Lid suspend-to-idle](machines/macbookpro11-2.md#lid-suspend-to-idle-in-unified-home--27-december-2026) resumed the same desktop twice on AC power. The built-in BCM4360 reconnected automatically and passed DHCP and three gateway pings after each wake. Firmware S3 and battery savings remain unverified.
- [Keyboard brightness](machines/macbookpro11-2.md#keyboard-backlight-in-unified-home--27-december-2026) worked on the internal keyboard with F5 and F6. The operator also confirmed the slider in Settings → Devices.
- [Standard Unified Home](machines/macbookpro11-2.md#current-handoff) uses 2× presentation and USB Home. On this Mac the private build saved a WPA2 network and reconnected automatically on the next boot using the built-in BCM4360. Both boots passed DHCP and three gateway pings. [Headphone playback](machines/macbookpro11-2.md#headphone-isolation-preflight) was separately confirmed. [Battery monitoring](machines/macbookpro11-2.md#automatic-battery-monitoring) tracked AC removal and reconnection while both fans continued reporting.
- [Individual USB Wi-Fi tests](machines/macbookpro11-2.md#usb-wi-fi-release-check) passed with Edimax MT7610U at 5 GHz and Realtek RTL8188CU and Netgear RTL8822BU at 2.4 GHz through the tested hub. Switching adapters within one boot remains unverified.

### MacBookPro12,1

- [Offline Unified Home](machines/macbookpro12-1.md#offline-home-on-the-integrated-desktop) runs on USB with 2× scaling and seven hotkeys. The tested scanline scheduler provided smooth dragging with occasional visible tearing. Hardware page flips remain blocked.
- [Native desktop and services](machines/macbookpro12-1.md) include 2× framebuffer output, physical clicks, scrolling, speakers, visible keyboard lighting and ambient-light updates. Light taps and the full keyboard brightness range remain unverified. Charger transitions were logged without visual confirmation.
- [Display ownership work](machines/macbookpro12-1.md#ownership-for-a-single-reversible-flip--2026-12-18) and [VT-d checks](machines/macbookpro12-1-vtd.md) do not qualify panel flips. The [BCM43602](machines/macbookpro12-1.md#internal-wi-fi--bcm43602-inventory) remains fenced.

## Planned hardware and development environments

| Target | Status | Boundary |
| --- | --- | --- |
| [MacBookPro11,3](machines/macbookpro11-3.md) | Planned | No local inventory or native result. Verify dual-GPU routing and GMUX before borrowing any Retina assumptions. |
| [Macmini7,1](machines/macmini7-1.md) | Planned | No local inventory or native result. Start with wired USB input, external display, disk controller and Ethernet identification. |
| [QEMU x86_64 Q35](virtio-baseline.md) | Emulated | Legacy and VirtIO profiles provide repeatable boot, desktop, storage and network tests. [Disk installation](disk-installation.md) has separate VM coverage. |
| [Apple Silicon build host](machines/apple-silicon-build-host.md) | Host only | MacBookPro18,2 runs macOS and builds or emulates x86_64 SrvrOS. The [UI showcase](machines/apple-silicon-ui-host.md) runs on macOS. Native ARM64 boot is unqualified. |

## Updating this matrix

Use the [unit records](machines/README.md) for the exact release, physical
observations and recovery outcome. Link a matching hardware result when
changing a cell. Retain limits on the tested board, adapter and boot profile.
The [driver inventory](hardware-driver-inventory.md) supplies component IDs
and older implementation notes. [Boot selectors](../tools/hardware_boot.py)
describe what can be staged. Upcoming work and open PRs are excluded.
