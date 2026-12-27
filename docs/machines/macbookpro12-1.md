# MacBookPro12,1 bring-up

## 2026-12-14 · Ubuntu inventory and first console trial

Branch `device/macbookpro12-1/bringup` starts at `4af521f9f` on main.
Scope is the SMBIOS scale hint in `kernel/src/display_profile.c`, its host
fixture and this record. The first native checkpoint is console, keyboard,
USB enumeration and return to Ubuntu. See the native result below.

Ubuntu 26.04.1 on firmware 186.0.0.0.0 reports board Mac-E43C1C25D4880AD6,
an i5-5257U, 7.2 GiB usable RAM, Iris 6100 (8086:162b),
and an internal 2560 × 1600 eDP panel. The proposed 2× hint gives a
1280 × 800 logical desktop at panel resolution. It leaves the firmware
mode alone. Check actual mode and scale before claiming Retina support.

- Wildcat Point xHCI 8086:9cb1 hosts Apple 05ac:0273 on port 5.
  Linux binds bcm5974 to interface 2. The SrvrOS xHCI trackpad parser
  excludes this product. Capture and validate its report format separately.
  Check the boot keyboard independently.
- Internal Samsung AHCI 144d:a801, 113 GiB visible. Replacement history
  unknown. Ubuntu is the recovery OS. Use a separate GPT/exFAT USB disk.
- Cirrus Logic CS4208, Broadwell HDMI, BCM43602 Wi-Fi 14e4:43ba,
  Bluetooth 05ac:8290 and FaceTime HD 14e4:1570 are Ubuntu observations.
  No audio, brightness, power, wireless or GPU ownership changes here.

Keep the complete Linux capture and per-unit volume identifier local.
Follow the [Ubuntu device guide](../ubuntu-device-agent-setup.md) before booting.

The exact-model host test passed at 2560 × 1600, including scale refusal
below threshold, for another vendor and for a longer model identifier.
The v7 RAM-root console stage passed QEMU GRUB chainload, keyboard case,
Caps Lock, repeat and renderbench. This required restoring the missing
release selection and validation in `tools/hardware_boot_smoke.py`.
This console rehearsal does not attach the physical GPT workspace.

### First native return · f9cbab44a38847a8

The operator photo shows boot completion, the monitor echoing Hello123,
xHCI device output, the RAM filesystem and an unmounted workspace.
Ubuntu returned with the same installed payload and no pending GRUB selection.
This demonstrates console input. It does not establish trackpad operation
or desktop scaling.

The operator confirmed the flash drive was unplugged for this boot.
The visible mass-storage device was the empty Apple 05ac:8406 card reader.
USB workspace discovery and persistence remain untested. Ubuntu detected
the Phison 13fe:6700 after reconnection. The marker and all three starter
files matched. Ubuntu's one-byte allocation bitmap warning is a separate
offline filesystem check.

Offline exfatprogs 1.3.2 flagged a bitmap length one byte over the minimum,
then printed a clean summary. No fix was applied. The SrvrOS allocation
and writable checks at `/work` both passed with six files, 11 clusters,
no leaks, mismatches or errors and zero writes. Retry the installed
console with the prepared drive attached before changing any USB code.

### Second console return · f9cbab44a38847a8

The second photograph again shows only the RAM disk and no mounted
workspace. Ubuntu saw the Phison before the trial, but its return boot
also lacked a Phison enumeration. The empty Apple reader was present.
This leaves detection across reboot unresolved. The native boot did
not reach an exFAT mount of the intended drive. Compare an Ubuntu-only
restart with the same drive and port before attributing this to xHCI.

### Hub trial · f9cbab44a38847a8

Ubuntu detected both devices through a Genesys Logic 05e3:0608 hub on
root port 2. The Phison on downstream port 1 and Realtek 0bda:c811 on
port 2 negotiated 480 Mbit/s. All six files matched the pretrial backup.
This changes both the root port and the USB path. It does not isolate
the original connection issue. The operator confirmed the workspace mounted in SrvrOS. Ubuntu
returned with the same topology and release. All six files still matched
the pretrial hashes with no additional files. The console profile has no
automatic log capture. A native file read, write persistence and clean
unmount were not independently verified. The direct port remains unresolved.

### Desktop return and trackpad scope

The operator launched the desktop successfully from the console on
`f9cbab44a38847a8` and used hotkeys to return. The physical mode and
scale were not measured. All six USB files matched on return.

Next scope is capture only for Wellspring 9 ISO 05ac:0273 revision 0622.
The observed full-speed configuration is 141 bytes with five interfaces.
Interface 1 is the keyboard. Interface 2 is a boot mouse with interrupt
IN 0x83 (64 bytes, 1 ms). Use the [Linux bcm5974 wire format](https://github.com/torvalds/linux/blob/master/drivers/input/mouse/bcm5974.c)
for Type 4. Validate contact, lift, multiple fingers, button and concurrent
keyboard reports before admitting pointer input. This touches the xHCI
trackpad path, Apple report decoder and diagnostic capture and collector.

Capture candidate `2836b541caeff77e` passed the decoder, report collector,
xHCI and exact staged GPT VM checks. The VM saved a checksummed report,
unmounted and halted. Replay and read-only checks refused as expected.
QEMU had no Apple trackpad, so hardware coverage was incomplete by design.
The candidate remains capture-only pending a physical run.

### Type 4 capture · 2836b541caeff77e

Run `921394b7727d2164` returned a valid checksummed USB report and
completion marker. Of 208 reports, 200 had contact, 48 had the physical
button down, and four transitions lifted all contacts. Peak contact count
was two. Zero malformed frames, transfer errors or dropped keyboard reports.
The built-in keyboard check passed. Ubuntu verified the previous six files
and the installed recovery image. The physical fixture covers 76-byte
single-contact and button reports and a 106-byte two-contact report.

Next scope is the pointer trial for this exact USB identity. Check motion,
physical button edges, drag, keyboard coexistence and clean desktop exit.
Scrolling, taps and gesture policy remain outside this trial.

Pointer candidate `3f047b8c9f976025` passed native-frame replay on the
host, modeled xHCI press, motion and lift, pointer and mouse tests, and
the exact GPT QEMU save, replay and read-only checks. QEMU exercised
desktop exit but has no Apple trackpad. Physical pointer behavior is pending.

### Basic pointer return · 3f047b8c9f976025

Run `1c9da9f022eff3b5` passed the desktop exit and keyboard checks. The
operator confirmed normal basic pointing and observed no two-finger scroll.
The pointer-only profile recorded 2,688 reports, up to two contacts,
1,478 motion events and 28 button edges. No malformed reports, transport
errors, pointer cancellations, queue overflows or dropped keys occurred.
The profile did not enable scroll translation.

Next scope is opt-in gesture handling on this same revision and endpoint.
Check two-finger scrolling, light taps and typing suppression independently.

Candidate `733a83c5dbfc6f94` enables the existing gesture pipeline for
the validated Type 4 device. The host xHCI regression exercised both scroll
directions with no unintended tap and preserved pointer-only behavior.
The exact staged GPT rehearsal passed desktop exit, USB report save, halt
and replay/read-only refusal. Native scrolling and tap feel remain pending.

### Gesture return · 733a83c5dbfc6f94

The operator confirmed two-finger use and keyboard behavior. The saved
report contains 472 scroll events and 113 typing-suppressed frames across
2,001 reports with zero malformed reports, transport errors or dropped
keyboard input. Desktop exit passed. The final text field was empty, so
the formal keyboard and dependent gesture checks remain INCOMPLETE.
No primary or secondary tap or broad-contact suppression was recorded.
These remain unverified. The earlier dedicated keyboard check passed.

Next check is the full v53 desktop on the hub, including ordinary Text
save/reopen, scrolling, keyboard use, screenshot and clean workspace exit.
Keep audio, brightness, battery probing and networking off for this run.

### Desktop candidate · 8339b6bb67a0f77e

A focused two-boot KVM rehearsal on disposable GPT exFAT media saved
Text and a BMP screenshot, reopened the 15-byte file after reboot and
exited cleanly twice. The final image and both session logs were checked
separately after the runner stopped before writing its summary. The
concurrent-copy smoke test timed out awaiting Text save. Concurrent I/O
and native desktop persistence remain unverified.

### Native desktop return · 8339b6bb67a0f77e

The operator confirmed general desktop use. The firmware framebuffer was
2560 × 1600. Four verified snapshots include desktop exit after 4,598
frames. The trackpad recorded 7,951 reports, 1,781 scroll events and
zero malformed reports or transport errors. No tap was recognized.

Text logged a successful save. Ubuntu found two identical six-byte files
on the USB workspace. All 15 pre-existing files outside the SrvrOS metadata
sidecar retained their hashes. The updated sidecar lists both files and
the new logs. No screenshot was found. Reopen, screenshot, scale and
post-snapshot USB unmount remain unconfirmed.

Of 32 collector flags, 28 were scheduler records with invalid=0 and
reason=0, and two were tap rejections for duration and physical click.
Two Terminal close requests ended with surface-copy warnings after
Terminal reported successful exit. Both child statuses were zero.
Retain these warnings for follow-up. Ubuntu returned with the current
and recovery releases verified. The Ubuntu CPU package reached its
reported 105 °C critical threshold and recorded throttling. This profile
did not sample native temperature. Prioritize read-only thermal monitoring
before further load testing.

### Read-only temperature and fan trial

The i5-5257U (family 6, model 0x3d, stepping 4) is covered by the
existing Intel thermal reader. The captured 35,326-byte DSDT identifies
APP0001 with I/O at 0x300–0x31f. Ubuntu applesmc reports one fan.
The new SMC match requires Iris 6100 8086:162b, LPC 8086:9cc3, the DSDT
checksum and full-table fingerprint. Only FNum and F0Ac metadata and
reads are needed. A different fan count stops the reader. Optional SMC
probes are refused and the firmware retains fan control.

Stage the basic desktop with `--desktop-basic --desktop-sensors` and
the unit's desktop volume. This uses the existing System → Sensors view
and USB snapshot log. Check core and package, both thermal indicators,
one fan RPM and sample ages. Compare advancing sample counters at exit.
No stress workload. A VM should show unavailable sensors.

Candidate `e56a985f697aa390` passed the local DSDT match and refusal
tests, SMC transport/service, thermal decoding, workspace logging and
basic boot profile tests. Exact-stage KVM opened System with both
providers unavailable and zero fan transactions, saved the exit snapshot
and unmounted cleanly. Native sensor readings remain unverified.

### Native sensor return · e56a985f697aa390

Read-only CPU and single-fan monitoring verified on this firmware. Both
counters reached 43 samples in 43.6 seconds. All six saved snapshots
were fresh, with boot core 57–68 °C, package 58–68 °C and fan
6,196–6,200 RPM. None showed a thermal limit or critical flag. The
controller completed 46 transactions with zero failures, fan control
disabled. System → Sensors was visible in the saved 1280 × 800 screenshot
with 58 °C core, 59 °C package, 105 °C reference, 820 ms CPU sample age
and 6,196 RPM. The screenshot and exit snapshot survived Ubuntu return.

The three collection flags were scheduler records with invalid=0 and
reason=0. All 21 prior USB files outside the metadata sidecar retained
their hashes. Both EFI payloads verified. This short trial establishes
visible reporting and refresh. It does not establish sustained cooling
behavior, fan response over a range of speeds or sensor calibration.

### Read-only battery and AC trial

A Linux applesmc comparison captured three samples each on AC, unplugged
and reconnected. ACIN agreed with ADP1 both before and after every sample.
BBIN was set. B0AV was 12.102–12.592 V, B0FC 6,600 mAh and B0RM
6,571–6,587 mAh. BRSC reported 99–100%. Keep that gauge separate from
BAT0, which also reported 103% on this unit. Signed B0AC reached −4.608 A
on battery. Negative current also occurred with AC present, so charger
presence must come from ACIN independently of charge direction.

The opt-in `--pro121-power` desktop uses the exact one-fan firmware gate
and leaves the original CPU/fan trial unchanged. One SMC worker alternates
F0Ac with complete battery groups, validates key metadata and rejects an
AC change within a group. It publishes through the cached battery interface.
No fan, charge or power settings are changed. No AML or EC runtime is
requested. A transport fault stops both SMC readers. The CPU temperature
reader is independent.

Start on AC, open System → Sensors, then disconnect and reconnect only the
charger. Allow ten seconds in each state. Check the menu AC indicator and
battery detail independently, plus CPU and fan freshness. Exit promptly
on a thermal warning. Require three consecutive accepted samples per phase,
negative current on battery and a quiesced SMC worker in the exit log.

Candidate `27b8f5100c44ad00` passed the combined reader, battery cache,
firmware, thermal, workspace and basic profile tests. Exact-stage KVM
reported unavailable CPU and SMC providers, zero SMC transactions, no
power samples, a quiesced worker and a clean USB exit. Native battery and
charger transition testing remains pending.

### Native power return · 27b8f5100c44ad00 · first session

The 41.5-second session recorded 37 consecutive accepted battery groups
with both ACIN reads set in every group. The SMC reported 100%, 6,600
of 6,600 mAh, 12.616–12.630 V and 0 A. Two saved screenshots ten seconds
apart show AC · 100% and 100% · On AC power in System → Sensors. The
operator confirmed the charger remained connected throughout. This is
the AC baseline. Charger transitions await a separate run.

CPU readings were 63–70 °C across five snapshots with no thermal warning.
Fan readings fell from 1,440 to 1,298 RPM. The desktop reported physical
2560 × 1600, logical 1280 × 800 and scale 2. The SMC worker stopped at
a transaction boundary with zero reported failures. The exit snapshot,
screenshots, prior USB files except the metadata sidecar, and installed
current and recovery releases were verified after Ubuntu returned.

### Native charger cycle · 27b8f5100c44ad00 · second session

The operator disconnected and reconnected MagSafe. All 16 battery groups
were accepted. Both ACIN reads agreed each time, with four on AC, eight
unplugged and four back on AC. Current direction lagged the first change
by one sample. Seven consecutive unplugged readings showed −0.910 to
−0.876 A. After reconnection the current went from −0.930 A through zero
to +0.282 and +0.286 A. The gauge stayed at 100%. The change in AC state
and the return to charging are verified in the logs. This run did not
capture the on-screen transition or a Sensors page visit.

The three saved snapshots showed fresh CPU and fan readings, 60–70 °C
and 1,288–1,304 RPM, without thermal flags. The desktop exited and the
SMC worker quiesced with zero reported failures. The collector flagged
no issues. All 32 prior files outside the metadata sidecar and both
installed boot payloads verified on Ubuntu return.

### Attended display brightness trial

The built-in eDP panel uses Ubuntu intel_backlight. Three read-only
observations during a manual adjustment showed CPU control and duty zero,
PCH control 0xc0000000, and PCH period/duty 0x056c056c → 0x056c052b →
0x056c056c. The low field matched actual_brightness 1388 → 1323 → 1388.
This unit uses period 1388 and the PCH override route.

The separate `--pro121-brightness` profile retains the combined read-only
sensor and charger readers. Display admission requires the captured DSDT,
GPU 00:02.0 8086:162b revision 09 with subsystem 106b:013f, LPC
00:1f.0 8086:9cc3 and an enabled memory BAR. The CPU PWM page is
read-only. Only the PCH duty register is written. Binding performs no
write. Each operation checks the route, period and nonzero in-range duty.
A mismatch or failed readback disables further writes. The desktop exit
path restores the original raw duty while the provider remains valid.

Keep AC and USB attached. In Settings → Devices, scroll to Display
brightness and note the initial percentage. Try 40% then 75% and
confirm the panel visibly dims and brightens. If the slider is unavailable,
record that result and exit. A screenshot documents the UI and cannot
show the physical brightness. Use F10, End, Enter, wait for the saved
diagnostics and USB unmount, then reboot. Check the provider startup,
requested and returned percentages, exit duty, restoration and SMC stop
in the matching session. Keep physical confirmation separate from readback.

Candidate `f2a449a575cfe1d7` passed the 5–100% host sweep and readback
and restoration failure tests. A local simulation with the captured DSDT
verified mapping permissions, identity and route refusal, 40% then 75%
and restoration to 1323. Exact-stage KVM rejected the mismatched display,
Settings returned unavailable, no PWM writes occurred and the test volume
unmounted cleanly. Native panel response and restoration remain pending.

### Native brightness return · f2a449a575cfe1d7

The operator confirmed visible changes across the range. All 227 requests
matched the panel register readback, covering 92 distinct percentages
including 5% and 100%. The initial duty was 276 of 1388 (20%). After the
last request at 13% (180), the driver restored and verified the exact
initial duty before Ubuntu booted. This confirms session-only behavior.
No new screenshot was recorded.

All four saved sensor snapshots were fresh, with CPU readings of 62–65 °C
and no thermal flags. All 23 battery groups were accepted. The SMC worker
stopped cleanly. Six scheduler records with invalid=0 and reason=0 and
one trackpad tap rejected for duration accounted for all seven flags.
The four logs, 35 pre-existing USB files outside the metadata sidecar
and both installed EFI releases verified on Ubuntu return.

### Built-in speaker and volume trial

Ubuntu reports the analog HDA controller at 00:1b.0, 8086:9ca0 revision
03 with subsystem 8086:7270. The separate 00:03.0 HDMI controller is
outside this trial. Codec 0 is CS4208 1013:4208, subsystem 106b:7b00,
revision 0x100300. The firmware pin defaults and live Linux dump agree.

| Output | Pin | DAC | Default |
| --- | --- | --- | --- |
| Main speakers | 0x12 | 0x03 | 0x90100110 |
| Bass speakers | 0x13 | 0x04 | 0x90100112 |
| Headphone jack | 0x10 | 0x02 | 0x002b4020 |

The captured GPIO 0 is enabled and configured as an output, high on
speakers. The dedicated `--pro121-audio` profile checks the captured
firmware, chipset and analog PCI identity before controller setup. The
codec checks include the revision, three pin defaults, connections,
capabilities and headphone detection before codec writes. Audio starts
muted. Playback requires a user action. Power, fan and brightness support
remain enabled. The brightness trial restores its starting duty on exit
when the route remains valid.

For the first attended trial leave the jack empty. Use Settings → Devices,
select Speakers, start at 10% and use Test sound. Allow two seconds for
each test to finish. If comfortable repeat at 25%, then 0% for silence.
Stop if distorted. Compare the audible results with accepted requests,
completed test counts, output, jack status and errors in the exit log.
An unavailable provider is diagnostic evidence. No physical headphone,
microphone, HDMI or separate bass-channel acceptance is implied.

Release `8cf7b4c9bb49552a` passed simulated speaker and headphone routing,
jack changes, invalid codec refusal, volume, mute and PCM tests. The
exact staged KVM guest refused audio on unmatched firmware, started no
tones and saved diagnostics before unmount. The operator has speakers
only for this trial. Native playback and physical jack response remain
unverified.

### Native built-in speaker return · 8cf7b4c9bb49552a

The operator confirmed audible volume changes. The CS4208 completed all
five speaker tests at 25%, 72%, 8%, 92% and 47%, in that order. Audio
returned ready on speakers at 47%, with no pending operation or reported
error. Jack sense reported disconnected. No test ran at 0%, so the full
replay checklist remains incomplete. Zero-volume silence and physical
headphone switching remain unverified. No screenshot was saved.

The four collector flags were three scheduler records with invalid=0 and
reason=0 and one tap rejected for duration. All 24 battery groups were
accepted. CPU readings ranged from 59–66 °C across four fresh snapshots
without thermal flags. The desktop exited with panel duty unchanged at
276, and the SMC worker stopped cleanly. Four logs, 39 pre-existing USB
files outside the metadata sidecar and both installed boot payloads
verified on Ubuntu return.

### Internal Wi-Fi · BCM43602 inventory

The internal PCIe endpoint at `03:00.0` is `14e4:43ba` revision 1 with
Apple subsystem `106b:0133`. The earlier speaker boot saw BAR0 at
`0xc1400000`. Ubuntu reports a 32 KiB BAR0 and a 4 MiB BAR2 at
`0xc1000000`. Its brcmfmac driver identifies BCM43602/1. The active
Ubuntu connection used a separate Realtek USB adapter.

The installed generic station image `brcm/brcmfmac43602-pcie.bin`
matches Ubuntu's reported version 7.35.177.61 and FWID 01-ea662a8c.
The decompressed file has 635449 bytes and SHA-256
`bf4cfc23ee952a3d82ef33a0f5f87853201c98f1bed034876a910f354f37862d`.
Ubuntu reported missing model-specific firmware and optional board and
regulatory files. This observation does not establish which board data
SrvrOS will require. No firmware is bundled with this trial.

Stage with `tools/hardware_boot.py stage --desktop-volume UUID --pro121-wifi-inventory`.
This adds `srvros.bcm43602=inventory` to the speaker profile. The probe
requires the captured platform, PCI layout and D0 power state. It disables
bus mastering and waits for pending transactions, then temporarily selects
ChipCommon and enumeration ROM pages through PCI config offset 0x80.
It reads at most 512 ROM words, checks restoration of the selector and
memory decode, leaves bus mastering off and removes its temporary mapping.
It performs no MMIO writes, firmware upload, scan or association.
See Linux brcmfmac's [PCI window access](https://github.com/torvalds/linux/blob/master/drivers/net/wireless/broadcom/brcm80211/brcmfmac/pcie.c)
and [component enumeration](https://github.com/torvalds/linux/blob/master/drivers/net/wireless/broadcom/brcm80211/brcmfmac/chip.c).

Run `make test-bcm43602-probe` for simulated guard, cleanup and parser
tests. After an attended desktop exit, run
`python3 tools/bcm43602_inventory.py --release RELEASE SESSION/boot.log`.
Inspect the ChipCommon, D11, PCIe2 and ARM CR4 regions before planning
firmware startup. Preserve the raw log on any refusal or parsing error.

### Native BCM43602 inventory · 1f1a2add3dc7b707

The endpoint reported chip ID register `0x1601aa52` (43602 revision 1)
and ROM at `0x1810b000`. The 81 words yielded 11 component records.
The four expected cores reported these first slave regions.

| Core | Revision | Base | Master wrapper |
| --- | ---: | --- | --- |
| ChipCommon | 48 | `0x18000000` | `0x18100000` |
| D11 | 49 | `0x18001000` | `0x18101000` |
| ARM CR4 | 7 | `0x18002000` | `0x18102000` |
| PCIe2 | 9 | `0x18003000` | `0x18103000` |

The probe restored the original selector `0x18001000` and memory decode,
confirmed bus mastering disabled and removed the mapping. The desktop
exited and all four logs verified. The replay fixture contains only the
probe lines. Firmware execution, radio operation and networking remain
untested. Verify the CR4 memory layout and board data requirements
before writing a firmware image.

### BCM43602 layout verification scope

Use the captured Pro12,1 component map to check CR4 bank sizes and
ChipCommon board storage indicators before attempting firmware startup.
Changes are limited to the opt-in probe, staging, offline replay and tests.
No companion pin changes or changes to the BCM4331 or USB drivers.

The first native ROM gives CR4 port 1 regions at zero (640 KiB),
`0x180000` (512 KiB) and `0x200000` (448 KiB). Starting at the
[Linux BCM43602 RAM base](https://github.com/torvalds/linux/blob/master/drivers/net/wireless/broadcom/brcm80211/brcmfmac/chip.c),
the latter two describe a candidate 960 KiB range ending immediately
before `0x270000`. Exclude the zero-based region. BAR2 exposes 4 MiB
of address space and does not measure physical RAM. The pinned station
image lacks the RAM-size override at offset `0x6c`. Its 635449 bytes
would end immediately before `0x21b239`, leaving 347587 bytes before
the candidate final word at `0x26fffc`. This is a bounds calculation,
not authorization to use the remainder as scratch space.

On this Ubuntu boot the generic station image initialized without an
external board text file, CLM blob or TXCAP blob. No matching brcmfmac
EFI nvram variable was present. Linux treats these files as optional in
[PCIe setup](https://github.com/torvalds/linux/blob/master/drivers/net/wireless/broadcom/brcm80211/brcmfmac/pcie.c)
and checks [fallback NVRAM sources](https://github.com/torvalds/linux/blob/master/drivers/net/wireless/broadcom/brcm80211/brcmfmac/firmware.c).
Use the generic station image as the initial candidate for this exact
unit. Do not substitute another board's calibration, fabricate regulatory
data or assume all channels are available. Boot success alone cannot
identify the calibration source. Linux also handles BCM43602 banks 5
and 7 and the internal memory core separately during firmware startup.
Those operations are outside the layout trial.

Stage with `python3 tools/hardware_boot.py stage --desktop-volume UUID --pro121-wifi-layout`.
This adds `srvros.bcm43602-layout=trial` to the inventory boot. Only this
profile maps BAR0 writable. Once the captured CR4 descriptors match, it
reads ChipCommon capabilities and SROM control, saves the CR4 bank
selector, selects each bank twice and restores the selector. The only
device MMIO writes target the selector. It does not read OTP contents,
map BAR2, change power or reset state, load firmware or start the radio.
Replay with `python3 tools/bcm43602_inventory.py --require-layout --release RELEASE SESSION/boot.log`.
Require consistent bank data across passes, an independent 960 KiB sum
and verified selector, mapping and PCI cleanup. Storage presence bits
alone cannot validate calibration contents.

### Native layout return · 670d18c455a7ca3b

The 81 ROM words matched. ChipCommon capabilities were `0x58680009`.
SROM control `0x25` has both SROM and OTP presence bits set. Contents
and calibration source remain unknown. CR4 capability and bank selector
both read zero. The probe stopped before any bank writes. The PCI window,
memory decode, DMA fence and unmap checks passed. Keep this as an
incomplete measurement. The 960 KiB figure still comes from the ROM.

### Halted CR4 diagnostic

[Linux brcmfmac](https://github.com/torvalds/linux/blob/master/drivers/net/wireless/broadcom/brcm80211/brcmfmac/chip.c)
places CR4 in a passive state before sizing memory. The preceding
capture did not include the wrapper state, so it cannot establish why
the capability register read zero.

Stage with `python3 tools/hardware_boot.py stage --desktop-volume UUID --pro121-wifi-halted`.
This separate profile uses `srvros.bcm43602-layout=halted`. It requires
the prior CR4 descriptor sequence and inspects the master wrapper at
`0x18102000`. A running core, busy reset status or unknown control bits
stop the trial before wrapper writes. With reset already asserted, it
sets the clock and halt bits and checks readback before temporarily
releasing reset. It keeps the CPU halted for bank enumeration and
attempts to reassert reset before restoring the original control value.
It does not reset D11, upload firmware, touch bank power or enable DMA.
Require the reset and control restoration record in addition to the
bank, PCI and mapping checks. Use the same `--require-layout` replay.

### Native halted CR4 return · 9e95872323f7043b

The wireless core started in reset with control and status zero. With
the CPU halted and reset released, capability `0x2544` reported eight
banks. Both passes agreed across 16 reads. Banks 0–4 and 6 reported
128 KiB each. Banks 5 and 7 reported 96 KiB each. The sum of 983040
bytes (960 KiB) confirms the ROM-derived span `[0x180000, 0x270000)`.
The selector returned to zero, reset and control were restored, PCI
window and memory decode were restored, DMA remained fenced and the
temporary mapping was removed. The fixture preserves only the new
register lines alongside the unchanged inventory fixture.

ChipCommon again reported SROM control `0x25`. Both presence bits are
set. No contents were read. The pinned Ubuntu station image fits with
347587 bytes before the last word. The evidence supports trying that
image without an external board file on this unit. Firmware startup,
calibration source, regulatory operation and network access remain
unverified. No image was loaded in this trial.

### BCM43602 station firmware startup trial

The dedicated `--pro121-wifi-start` profile adds `srvros.bcm43602-fw=start`
to inventory. It stages only a local copy of the Ubuntu station image in
the private release initramfs. Keep the staged archive and EFI copy local.
The base initramfs and the repository contain no added firmware. Staging,
release verification and the kernel check the exact length and digest
recorded above. Other profiles cannot request startup through layout flags.

The trial follows the [brcmfmac PCIe startup sequence](https://github.com/torvalds/linux/blob/master/drivers/net/wireless/broadcom/brcm80211/brcmfmac/pcie.c).
Require the captured endpoint, board status, CR4 in reset, exact bank
registers and matching D11, PCIe and internal memory descriptors. Mask
legacy interrupts and keep PCI bus mastering disabled. Use the reset
vector page and only the measured TCM span of BAR2. The trial holds D11
in reset for download, sets bank power-down controls 5 and 7 to zero,
copies the image with zero padding of the final partial word, clears
the final shared pointer and verifies the transfer before activation.
No board text, artificial calibration, credentials or channel data are
injected. Firmware may initialize internal hardware autonomously.
No host DMA buffers, ring setup, network commands or traffic tests.

On return collect the exact desktop session and run
`python3 tools/bcm43602_inventory.py --require-startup --release RELEASE SESSION/boot.log`.
Require a fresh, aligned in-range pointer within 100 polls at 50 ms,
a stable shared header with protocol 5–7, and bounded mailbox and ring
information addresses. Require the reset, PCI and unmap checks too.
Firmware RAM and power controls are volatile and are not rolled back.
The host attempts to leave CR4, D11 and internal memory in reset.
A timeout or cleanup failure is incomplete. Preserve the boot log.

| Last phase | Operation reached |
| --- | --- |
| 0 | Mapping BAR2 pages |
| 1 | Checking halted CPU and PCI command |
| 2 | Holding D11 and preparing banks |
| 3 | Upload and readback |
| 4 | Resetting internal memory |
| 5 | Installing vector and holding CPU in reset |
| 6 | Releasing CPU |
| 7 | Waiting for and validating the firmware response |

### Native startup return · 6972378354ce1ea3

Failed before the desktop. The operator reported an unexpected restart.
All USB hashes were unchanged. The early PCI probe precedes USB logging,
so there is no proof which stage ran or whether the card executed code.
Ubuntu initialized the adapter on return. Do not infer a thermal event,
firmware fault or successful teardown from this return.

### BCM43602 upload isolation

Stage with `python3 tools/hardware_boot.py stage --desktop-volume UUID --pro121-wifi-copy`.
This uses `srvros.bcm43602-fw=copy` on its own. CR4 is taken out of
reset under CPU halt for the verified bank check. The transfer maps only
TCM, holds D11 in reset, prepares banks 5 and 7, writes and reads back
the pinned station image and clears the final shared word. It skips the
internal memory restart, reset vector mapping and firmware launch.
The probe attempts CR4 and D11 reset and checks mapping and PCI cleanup.
Device RAM and bank power changes are volatile and are not rolled back.

Record the screen from boot selection through desktop entry. If the
machine restarts, preserve the last visible message and do not retry.
These markers identify the next operation, not proof of its completion.

| WIFI | Check |
| --- | --- |
| 01 | Platform and firmware identity |
| 02 | PCI fence, CR4 reset and bank verification |
| 03 | Map the TCM span |
| 04 | Hold D11 in reset |
| 05 | Prepare banks 5 and 7 |
| 06 | Write the image |
| 07 | Clear final word and verify readback |
| 08 | Report transfer result and begin cleanup |
| 09 | Report cleanup result and continue boot |

On return use `python3 tools/bcm43602_inventory.py --require-copy --release RELEASE SESSION/boot.log`.
Only a verified transfer and teardown qualify. A passing copy does not
establish firmware execution or shared memory readiness.

### Native upload return · b6a15200a3a1f1fe

All nine markers appeared in the boot log. The 635449-byte station image
passed readback while the wireless CPU was halted. CR4 reset, D11 reset,
PCI window and decode restoration, DMA fence and unmapping passed.
The operator reached the desktop and the exit snapshot verified. The
transfer is now confirmed on this unit. The first startup failure remains
unlocalized because upload-only mode also changes the mapping and timing.

### Instrumented startup follow-up

Use the existing `--pro121-wifi-start` profile with the updated kernel.
The first seven markers follow upload verification, with the vector
page mapped as well. Record from boot selection. If a restart occurs,
report the last marker and message and return to Ubuntu without retrying.
The host avoids accessing card RAM after reset during cleanup. The
volatile image and vector are left in place with the card held in reset
on successful teardown. No change to DMA fencing or networking scope.

| WIFI | Operation |
| --- | --- |
| 08 | Readback passed, restart internal memory |
| 09 | Install the wireless CPU vector and assert reset |
| 10 | Release the wireless processor |
| 11 | Poll for a stable shared header |
| 12 | Report response status and stop the wireless cores |
| 13 | Report the combined startup and cleanup result |

Only the saved session passing `--require-startup` qualifies. The last
marker alone cannot prove success. Markers 11 and 12 have no deliberate
delay while firmware is running.

### Native controlled firmware startup · cf599ed5e6a4cd48

Passed once on this unit. The verified station image started without an
external board file. The shared pointer appeared on poll 8 (eight 50 ms
waits). The header at `0x1de30c` reported flags `0x20005`, protocol 5,
mailboxes `0x269ff8` and `0x269ffc`, and ring information at `0x269b88`.
The fields were stable on reread. These addresses describe this boot
only. Discover and validate them again on every boot.

All 13 markers and the final teardown records were present. The wireless
cores stopped, CR4 reset and control were restored, DMA remained fenced
and the mappings were removed. The desktop exited cleanly. The first
failed startup remains unexplained. The new replay fixture stores only
the two firmware response lines. No ring contents, host DMA, scan,
association or packet exchange were tested. Inspect the protocol-v5
ring descriptors with bus mastering disabled before enabling transfers.

### BCM43602 protocol-v5 ring and mailbox trial

Stage locally with `python3 tools/hardware_boot.py stage --desktop-volume UUID --pro121-wifi-rings`.
The separate `srvros.bcm43602-fw=rings` mode runs once between startup
and reset. The trial adds marker WIFI 11A. Keep recording from the boot
menu as in the startup trial. The normal desktop exit saves diagnostics.
A partial capture or a shutdown timeout must be kept as incomplete.

The implementation uses the [Linux brcmfmac PCIe protocol layout](https://github.com/torvalds/linux/blob/master/drivers/net/wireless/broadcom/brcm80211/brcmfmac/pcie.c).
For the observed v5 image, the low 16 bits at ring-info offset 52 give
the submission count including two common submissions. Subtract two to
obtain flow capacity. There are three common completions. Inspect the
16-byte descriptors in order for control submission, RX posting, control
completion, TX completion and RX completion. The four device index
arrays use 4-byte slots with 16-bit indices. Unconfigured descriptors
can have zero geometry. This does not establish a usable DMA queue.

Recheck the previous native header addresses before binding. Reject
unbounded or overlapping regions, changing metadata, nonempty common
indices, populated DMA addresses or an unexpected PCI command register.
Take two snapshots. Host memory addresses are never installed. Neither
queue contents nor queue indices are written. Bus mastering remains off.
Only when the interface validates and both mailboxes are empty, post one
host D3 notification in device RAM, signal PCIe2 revision 9 via two
SBMBX writes and poll for up to 100 ten-millisecond intervals. Require
the card to consume the request and return only the D3 acknowledgment.
Clear that response and check the fence again. The trial does not put
the PCI function into D3, request association or send network frames.
It attempts the same core reset and PCI cleanup on error as on success.

Replay with `python3 tools/bcm43602_inventory.py --require-rings --release RELEASE SESSION/boot.log`.
Preserve the raw table, queue lines and mailbox result even on refusal.
A successful exchange proves this one power-management message only.
The ordinary DMA-backed command and data paths are outside this trial.

### Native v5 ring inspection and mailbox return · 131168bdfa4734f6

Passed on this unit. The shared header appeared on poll 8. Ring info at
`0x269b88` reported 42 submissions (two common plus 40 flow slots) and
v5 uses three completions. The descriptor table began at `0x269bc0`.
Submission write/read arrays began at `0x269e90` and `0x269f38`,
completion write/read arrays at `0x269fe0` and `0x269fec`. All five
common descriptors had zero tag, geometry and host address. Their
indices were zero on both samples. These are inactive queues.

PCI command was `0x0006` on entry. The probe disabled bus mastering
before device access and verified the fence during messaging and exit.
Both mailboxes started empty. On the first 10 ms poll the request was
consumed and the response was exactly 1. Clearing the acknowledgment,
stopping the cores, restoring reset and removing the mappings succeeded.
This establishes a single shutdown exchange. Ordinary ring messages,
DMA transfers and network operations remain untested. The replay
fixture adds only the nine ring and mailbox lines to the startup data.

### Fenced control descriptor rehearsal

Use the dedicated desktop stage option `--pro121-wifi-control` with the
existing private station image. This is an opt-in diagnostic. It requires
the v5 table and index addresses from 131168bdfa4734f6, idle mailboxes,
five empty common queues, zero DMA index pointers and PCI command 0x0402.

Four contiguous DMA-tagged frames reserve 16 KiB. Each has a 64-byte
prefix and a guarded tail. The submission and completion pages hold
64 entries of 40 and 24 bytes respectively. The other two pages each
expose a four-byte field in the prepared messages. A response buffer post
and a single GET_VERSION request stay in host memory. The wire layouts
follow Linux brcmfmac [msgbuf.c](https://github.com/torvalds/linux/blob/master/drivers/net/wireless/broadcom/brcm80211/brcmfmac/msgbuf.c)
and [msgbuf.h](https://github.com/torvalds/linux/blob/master/drivers/net/wireless/broadcom/brcm80211/brcmfmac/msgbuf.h).

WIFI 11B tests base and geometry readback in slots 0 and 2, then clears
them. Bus mastering stays off. The physical addresses are test values.
No index advances, queue doorbells or live control transfers are permitted.
Only the shutdown mailbox exchange runs after successful withdrawal.
The successful path requires the shutdown ACK, reset of all three cores,
BAR2 unmapping, an intact 16 KiB image, no pending PCI transaction,
verified zeroing and frame release. Failed checks before release keep
the allocation reserved for this boot. Use `tools/bcm43602_inventory.py
--require-control` on the returned boot log. A successful return only
establishes descriptor handling and cleanup with DMA disabled.

The host test simulates a one-shot completion and checks malformed and
duplicate replies. A live exchange still needs a verified requester-specific
DMA mapping and invalidation path in SrvrOS. The Ubuntu IOMMU group
does not carry over to a SrvrOS boot.

### Native control descriptor return · 650c721e5bbb9770

Boot and exit captures agreed. Firmware published its stable v5 header
on poll 8 with the same 42 submission slots and five idle common queues.
Both control descriptors read back correctly and were withdrawn without
publishing a request. Shutdown was acknowledged on the first poll. All
four guarded pages passed the integrity check, were scrubbed and returned
to the allocator. The cores stopped, CR4 was restored, bus mastering
remained disabled during the trial and the temporary mappings were removed.
Ubuntu reattached brcmfmac with FWID 01-ea662a8c.

The eleven queue, mailbox and control records are preserved in
`tools/fixtures/bcm43602-pro121-control.txt`. The next step is to verify
DMA isolation for PCI requester 03:00.0 before a live GET_VERSION request.

### BCM43602 requester isolation preflight

Ubuntu enumerated requester `0000:03:00.0` below `00:1c.2` (8086:9c94,
revision e3, secondary and subordinate bus 3). The only member of Linux
IOMMU group 13 was this card. Its group type was DMA-FQ with only the
MSI range reserved. Linux reported 25 functions on dmar1. Group numbers
and device counts are observations from this boot. They are not firmware
identities or evidence of a SrvrOS mapping.

The captured 136-byte Apple Broadwell DMAR matches the existing strict
decoder. It assigns 00:02.0 to the dedicated graphics unit and the only
reserved-memory region to graphics. The segment-zero include-all unit at
0xfed91000 covers the Wi-Fi requester. The Linux register identity is
version 1.0, CAP 0xd2008c20660462 and ECAP 0xf010da. The firmware memory
map places the register page in the gap from 0xfed20000 to 0xffd70000.

Stage with `--pro121-wifi-isolation` for the attended desktop. The profile
excludes the station image. WIFI DMA 01 through 03 check identity, clear
inherited bus mastering on the card, verify the PCI path and firmware
table, and temporarily map a single read-only, cache-disabled, NX page.
Two register samples 20 ms apart compare the unit identity, global status
and root register without following or printing the root address. The
probe checks the fence and removes its alias. It never changes the
remapper, takes over another device, or submits a Wi-Fi request.

Replay the boot and exit logs with `tools/bcm43602_inventory.py` using
`--require-isolation` and the staged release. GSTS bit 31 reports global
translation status per the [Linux Intel IOMMU register definitions](https://github.com/torvalds/linux/blob/master/drivers/iommu/intel/iommu.h).
A clear bit rules out translated isolation by this unit. A set bit alone
cannot establish a private domain for requester 0300. Both outcomes must
report `domain_verified=0 live_allowed=0`. A missing or unstable sample
is inconclusive. Keep the card fenced until SrvrOS can verify ownership,
the exact requester context, permissions and bounds of the four buffers,
and completed invalidations on setup and teardown while preserving all
other requesters. Never switch the shared unit globally for this trial.

### Native VT-d observation · 039be5d1adf4f9dc

The boot and exit logs contain the same observation. Requester 0300
was the only endpoint on bus 3 under 00:1c.2. Both samples from
0xfed91000 returned GSTS 0x41000000 and a nonzero root register.
Translation was disabled. The probe counted 23 other PCI functions
with bus mastering enabled, excluding graphics. It removed its temporary
mapping and verified the BCM43602 fence. No station image or live
command ran. Ubuntu subsequently reattached brcmfmac.

This rules out relying on inherited VT-d translation for Wi-Fi on this
boot. Keep live requests disabled. Before changing the shared unit,
inventory the other requesters and determine how SrvrOS will preserve
their mappings during any transition. The native regression fixture is
`tools/fixtures/bcm43602-pro121-isolation.txt`.

### PCI requester inventory

The [VT-d initialization plan](macbookpro12-1-vtd.md) records the
Linux baseline, native comparison procedure, outstanding device ownership
questions and tests for unpublished translation tables.

## 2026-12-15 · Integration and display follow-up

The [SSD reservation trial](macbookpro12-1-vtd.md#native-reservation-result--2026-12-15)
passed on the second return. Boot and exit decodes agreed. The three
collector attention lines were first-frame scheduler records with zero
invalid events. Package temperature was 75 °C early and 62 °C at exit.
The only changed pre-existing USB file was workspace metadata.

Integrate the device profile, peripherals, tests and fenced diagnostic
paths with main at `ef378a198`. Companion gitlinks are unchanged. Native
results above apply to the indicated releases, not a rebuilt merge.
Next scope is inherited scanout on Iris 6100 at 2560 × 1600, 32 bpp,
10240 bytes per row. Evaluate display profile, presentation and Intel
handoff gates independently of other Macs. Keep RAM storage, avoid SSD
commands and keep wireless bus mastering disabled in attended trials.

## 2026-12-15 · Iris 6100 inherited scanout

Branch `device/macbookpro12-1/tearfree` starts with a read-only panel
observation. The ordinary desktop still draws into the firmware framebuffer.
The Air7,2 presenter binds a different PCI ID, 1440 × 900 source and
6144-byte stride. Do not install its surface or reuse its GPU addresses.

Stage the attended RAM desktop with `--pro121-display` and the appropriate
`--desktop-volume`. This selects the Intel observer instead of the legacy
initializer. It requires the Pro12,1 DSDT, the completed engine audit,
held SSD reservations, untranslated DMA and the fenced Wi-Fi function.
Only Intel 8086:162b with Apple subsystem 106b:013f, the
captured BAR layout and a single 2560 × 1600 RGB framebuffer at pitch
10240 are eligible. The display observer reuses the Broadwell read
allowlist, power-well checks and two bounded snapshots. It has no display
register writes, forcewake, GGTT access or ownership transfer. The
separate user-controlled brightness trial remains available.

After returning to Ubuntu, check both boot and exit with
`tools/bcm43602_inventory.py --require-pins --release RELEASE LOG`
and `tools/intel_display_capture.py --pro121 --release RELEASE --log LOG`. Require
status `observed`, nine temporary mappings retired, stable plane and
transcoder state and a plausible frame count advance. The two logs
include the same early observation. They are not distinct timing runs.
A matching surface address establishes only a numerical relationship.

Before enabling flips, verify backing and exclusivity for the original
surface and both full-size buffers (16,384,000 bytes each). Check pipe
routing, format, tiling, cache visibility, completion timing and original
surface restoration. Keep firmware presentation until the full handoff
and rollback path is qualified. Test visible tearing during motion and
handback separately from the register observations.

Ubuntu eDP EDID base block checksum passed. Preferred timing is
268.50 MHz with 2720 × 1646 totals, 2560 × 1600 active, 59.972 Hz
(16.675 ms per frame). Compare these totals with the active inherited
transcoder. A 46-line vertical blank is about 466 µs. Copying the entire
15.625 MiB surface during that interval alone would require about
35 GB/s. Waiting for vertical blank before a full front-buffer copy
does not guarantee a tear-free frame. Prefer a verified, hardware-latched
surface flip with a completion check before reusing the old surface.

### Native panel observation · 2026-12-15

Release `e5f45115afa35e5f` on `1ceb0ec8f` returned to Ubuntu with
matching boot and exit decodes of the same early capture. Nine display
mappings retired, with zero register writes by the observer. Each
snapshot completed 58 reads. The desktop exited after 346 frames.
Package temperature fell from 64 °C early to 58 °C at exit.
The SSD reservations held, BCM43602 remained fenced and VT-d translation
remained off.

Only primary A was active. Its source was 2560 × 1600, control
`0x98000400` (X tiled) and stride 10240. Programmed and live offsets
were both zero. The eDP transcoder totals were 2720 × 1646, including
46 blank lines, matching the preferred Ubuntu timing. Over 20.070 ms
between sample starts the frame counter changed from 579 to 581 and the
scanline from 1286 to 1621. These are two samples of a running display,
not a refresh-rate benchmark or evidence of synchronized presentation.

The [Broadwell primary range](../intel-bdw-primary-range.md) calculation
gives 4000 pages for the image and 128 additional translations, 4128
entries total. The height is already a multiple of eight. The linear
relation check correctly returned zero for this tiled plane. The
existing Air backing observer caps the image at 1536 entries. Keep its
identity and limit intact. Next verify the Pro's full translation range,
fences, secondary readers and backing stability read-only. No backing
pages, free alternative surface, ownership or page-flip authority have
been established by this observation.

Host checks passed seven display decoder tests and six primary-range
tests, including 18,220 arithmetic cases. A synthetic fence one page
short of the required tail and a candidate overlapping the last page
both refused. Reader and fence fields in that test are synthetic.
At the observed zero offset, 4128 eight-byte entries span 33,024
bytes. A subsequent bounded observer would need eight full GGTT pages
and only 32 entries in the ninth. Do not read the rest of the ninth
page or assume the tail maps 128 unique physical pages.

### Read-only GPU backing trial · 2026-12-15

On the tearfree branch at base `29fb6d9a8`, stage `--pro121-ggtt` with
the attended desktop volume. This opt-in extends the inherited panel
observation with `srvros.pro121-ggtt=read-only`. The earlier display
profile remains available. This uses the same matched apps, widgets
and ports revisions as the panel capture.

The probe requires the observed Pro route, PCI and DSDT identity,
stable power, framebuffer aperture and full MMIO resource checks.
It verifies the CPU translations of all 4000 framebuffer pages
without accessing their contents. The Wi-Fi fence, SSD pins and
untranslated state remain prerequisites. The normal SSD driver stays
out of this RAM boot. No page flip, GGTT write, GPU submission,
VT-d change, SSD command or live wireless request is part of the audit.

Two bounded passes compare raw GGTT entries, using high/low/high reads,
and bracket each pass with route, fence and endpoint checks. The last
GGTT page stops after 32 entries. The image and the 128-entry
translation tail have separate counts. The Pro's scratch array does
not enlarge the Air's 1536-entry limit. The observer clears its raw
comparison array and reports counts only. A stable sample may contain
holes, aliases, noncontiguous pages, or no matching tiling fence.
Inspect those results independently of collection success.

On Ubuntu decode both logs from the matching release with
`python3 tools/intel_display_capture.py --pro121 --require-ggtt --release RELEASE --log LOG`.
Require nine temporary panel mappings and 34 backing mappings retired,
zero observer writes, two passes of 12596 reads and a verified fence
on the BCM43602. Check the 32 tiling fences for the reported number of
matches and compare the image and tail counts with the expected span.
Any refusal or missing receipt leaves backing unresolved. Even a complete
sample does not establish exclusive ownership, safe reuse or permission
to flip. The host fixture with an absent tail is synthetic.

### Native GGTT observation · 2026-12-15

Release `15f46730b495cded` on `6674e9df5` returned with matching boot
and exit reports of one early inspection. Pipe A retained the X-tiled
2560 × 1600 layout and 10240-byte stride. The two passes took 2057 and
2053 µs, each with 12596 reads. All 4128 translation entries matched
between passes. The 4000 image entries mapped a contiguous 15.625 MiB
run in firmware-reserved graphics memory. The 128 extra translations
were also present in that region. Their counts do not establish that
they are distinct, contiguous or disjoint from the image.

One X-tiling fence matched the image. All nine temporary display
mappings and all 34 backing mappings retired. The observer performed
zero writes. The desktop exited after 789 frames. Package temperatures
were 65 °C early and 56 °C at exit. Both SSD pins held, AHCI stayed
running in both samples, Wi-Fi remained fenced and translation stayed off.

Keep the entire inherited surface protected. Before considering a
second surface, determine the full active fence boundaries and exclude
aliasing with the image, tail and other display readers. This capture
establishes neither exclusive ownership nor space for a second frame.
Page flipping remains disabled.

### Read-only fence and second surface survey

Stage with `--pro121-fences` and the desktop volume. Check the returned
boot log with `tools/intel_display_capture.py --pro121 --require-fences`,
the expected `--release` and `--log`. This profile retains the RAM desktop,
AHCI pin checks and fenced BCM43602 engine inventory. It requires the
previous display and GGTT observations on the same boot.

Fence windows use 4 KiB GPU pages, first inclusive and end exclusive.
The encoded last page is inclusive, following the
[Linux i915 Gen6+ fence encoding](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/i915/gt/intel_ggtt_fencing.c#L58-L88).
Check all 32 slots and reject overlapping or malformed windows. Require
one X-tiled window at zero covering the image and translation tail at
a 10240-byte pitch. Protect its full extent, including any padding.

Two bounded passes read every GGTT entry through one temporary read-only
BAR mapping at a time. Each pass checks the original 4128 entries exactly,
brackets the walk with endpoint, route, reader, reservation and fence
checks and counts all present mappings of each graphics-reserved page.
The first 65536 entries must also agree exactly between passes. Other
entries contribute to duplicate detection only. The scan never follows a
translation to read pixels. The time limit is 1.5 seconds per pass.

A prospective range needs 4000 image pages plus 128 translations rounded
up to 4160 pages (16.25 MiB), aligned to 64 pages. Require contiguous
present-only mappings outside every enabled fence with exactly one
reference per page in each pass. Exclude the first graphics page and
the upper firmware reservation. `longest` measures an aligned run under
these mapping constraints. A reader or auxiliary conflict suppresses
the candidate even if such a run exists.

For a complete scan, reason 0 reports a numerical candidate, 5 means
reservation evidence was insufficient, 6 indicates reader or auxiliary
state and 7 means no qualifying run fit. Incomplete scans include bounds
or prerequisites (1), inconsistent observations (2), clock or budget (3),
read failure (4) and mapping retirement failure (8). Keep the raw log on
any refusal. All outcomes leave ownership unverified. Firmware use, CPU
aliases, DMA exclusion, cache policy and tiled access still need separate
proof before any reservation, write or flip. The survey alone cannot authorize scanout.

### Native fence survey · 2026-12-15

Release `349a099632b71372` on `ace259e1f` completed the survey. Boot
and exit copies agree on the same early capture. Only fence 0 was
enabled. Its X-tiled, 10240-byte pitch window covers GPU pages
[0, 8704), or [0, 34 MiB). Protect all of it. Both walks of 1048576
entries completed in approximately 420 ms each, with 3146026 reads per
pass and all 4136 temporary scan mappings retired. No observer writes.

The upper reservation begins 16128 pages into graphics memory. The
longest aligned, contiguous, singly mapped run outside the fence was
7423 pages. That exceeds the 4160-page requirement. The scan reported
`reason=6 readers=0 aux=4 first=0`. Zero is a refusal sentinel. No start
address was established. Compression and panel self-refresh enable bits
were clear, but the panel self-refresh status word was nonzero. The
observer retained only a Boolean for that word. The
[i915 status definitions](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/i915/display/intel_psr_regs.h#L97-L116)
distinguish state, link, counters and auxiliary activity. This receipt
cannot distinguish idle link status from a busy or error condition.

Next capture the stable control and status fields and the prospective
run bounds separately, read-only. Preserve refusal on unknown state.
No second surface has been reserved, mapped for use or written. Hardware
page flipping remains disabled.

The desktop exited after 813 frames. Package temperature was 67 °C at
the first sample and 63 °C at exit. Both SSD pages remained reserved.
AHCI command list and receive engines stayed running in both samples.
Wi-Fi stayed fenced, translation off, with no live request.

### Panel self-refresh and precise range receipts

The updated `--pro121-fences` observer retains its existing read set.
Use `--require-psr` with the display validator for this revision. A complete
scan with the Wi-Fi fence intact reports control and status after exact
agreement before and after each of the two table walks. The decoder uses
the [i915 eDP PSR status fields](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/i915/display/intel_psr_regs.h#L95-L117).
State, link, timers, counters, auxiliary error, transmission and unknown
bits are separate. Preserve the raw words. A nonzero status still vetoes
the existing candidate field, even if the state field alone is idle.

All ranges are half-open in 4096-byte pages. GPU offsets are relative to
GGTT zero. Data offsets are relative to the start of graphics-reserved
memory. No absolute physical address is emitted. The longest aligned run
and the first 4160-page span that fits may differ. A missing range is
`0..0`. Within the span the first 4000 pages are the image, the next
128 are extra translations and the final 32 are alignment padding.
These are numerical bounds even when reader or panel state blocks use.
They do not establish ownership. No second-surface mappings, buffer
writes, PSR transitions or page flips are enabled by these receipts.

### Native panel status and range verification · 2026-12-15

Release `df2beff7022ed727` on `d7562e79d` returned matching boot and
exit copies of the same early observation. All four guard samples agreed.
Control `0x00100001` has enable clear. Status `0x04000000` is idle with
the link fully on under the [i915 PSR definitions](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/i915/display/intel_psr_regs.h#L24-L117).
No error, transmission, counter or unknown status bits were set. The
existing whole-word veto still emitted `reason=6 aux=4 first=0`. The
link indication alone explains that veto. Keep it separate from the
measured ranges below.

| Extent | GPU pages | Graphics-reserved memory pages |
| --- | --- | --- |
| Inherited X fence | [0, 8704) | No physical extent inferred |
| Longest qualifying run | [8704, 16127) | [8705, 16128) |
| Prospective second surface | [8704, 12864) | [8705, 12865) |

Both walks of 1048576 entries agreed on the aperture. Each page in the
run was contiguous and mapped once per walk across the full table. The
GPU span starts at the exclusive fence end and is 256 KiB aligned. Its
4160 pages occupy 16.25 MiB including the tail and padding. Backing
offsets are one page higher. The upper reservation starts at data page
16128, leaving 3263 pages after the proposed span. All 9 display, 34
backing and 4136 scan mappings retired. There were no observer writes.

Both SSD pages stayed reserved, AHCI remained running in both samples
and Wi-Fi stayed fenced. The desktop exited after 144 frames. Package
temperature went from 64 °C to 57 °C. No visual acceptance is implied.
Before any writes, revalidate the live layout and establish exclusive
use, CPU alias and cache safety, DMA exclusion and correct tiled access.
The measured offsets must never be treated as a persistent allocation.
Page flipping remains disabled.

### Temporary CPU exclusion and X tiling · 2026-12-15

The updated `--pro121-fences` profile tests a **temporary CPU exclusion**
only on the exact returned 162b layout. The whole-word PSR veto remains
intact. The test recognizes the prior disabled, idle, link-on sample for
a mapping denial only. It never promotes that sample to a reader grant.
Use `--require-cpu` on both boot and exit logs. This also requires the
earlier display, backing, fence, panel and SSD pin evidence.

With interrupts excluded on the sole kernel root, check every reserved
frame tag and walk the root separately for direct graphics RAM and the
CPU aperture. Evaluate hypothetical PAT selectors 0 through 3 over
both 4000-page images and their 160-page tails including alignment.
A nonuniform, undefined or incomplete tuple is reported as 255 throughout.
Each row gives MTRR, PAT and effective type, in that order. Stable CPU
snapshots and matching policy across the split are required for a usable
tuple. A matching UC tuple does not prove GPU visibility or permission
to create an alias. On a conflict the reported selector describes only
the first conflicting leaf, including the different PAT bit on large pages.

With no aliases, the VMM guard covers all 4160 backing pages, both
pieces of the 4160-page aperture, the nine GGTT entry pages, the fence
register page and the primary control page in one epoch. Check and
close repeat the real tag and mapping checks. A failed live close halts.
Result 0 means the temporary guard closed. Results 5, 6 and 7 record
tag, page-table walk and guard admission refusals. Treat all other
results as incomplete. No target loads, writable mappings, persistent
allocation, cache changes or display writes are authorized. The guard
is gone before the desktop starts. It cannot exclude firmware or DMA.

Run `make test-pro121-owner` on Linux for the synthetic layout, actual
VMM guard, cache boundary and exhaustive tile-index checks. For a separate
Ubuntu hardware check, build `tools/pro121_i915_tile.c` with GCC and run
as the desktop user on this laptop. The tool uses the i915 render node
and a new private GEM object. It never imports the firmware surface.
On this unit the write-back view received a unique pattern in X tiles
of 128 pixels by 8 rows. All 4096000 pixels matched through the fenced
GTT view, all 655360 guard bytes remained intact in the raw view and
the object closed. i915 reported no swizzle, consistent with its
[Gen8 policy](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/i915/gt/intel_ggtt_fencing.c#L544-L554).
This test establishes address ordering under i915 using its domain
transitions. The prospective SrvrOS span has no such fence or owner.

The missing hardware step is to establish a continuous graphics-driver
lifetime that owns the backing and protects it from other requesters.
If there is no firmware transfer, use the
[OS-allocated backing route](../intel-tearfree-roadmap.md#boot-ownership-decision)
and preserve the entire inherited fence. Keep the CPU guard experiment
separate from any binding, visibility, retirement or flip operation.

### Native temporary CPU exclusion · 2026-12-15

Two boots of release `26cf8c0c0134b448` on `3fd1de3c8` produced the same
CPU, PSR, fence and DMA results. Each exit snapshot matched its own early
observation. The graphics range remained GPU pages [8704, 12864) backed
by graphics-reserved pages [8705, 12865). The sole-root walks found no
aliases through either view. All 4160 backing pages were tagged reserved.
Both guards entered, rechecked and closed with zero errors. The CPU test
neither mapped nor accessed the proposed surface.

The cache snapshots were stable. Both views, including the 160 pages
beyond the image, produced identical hypothetical 4 KiB leaf policies.

| Selector | MTRR | PAT | Effective |
| --- | --- | --- | --- |
| 0 | UC | WB | UC |
| 1 | UC | WT | UC |
| 2 | UC | UC-minus | UC |
| 3 | UC | UC | UC |

Only selector 3 met the strict all-UC condition. No leaf was installed.
The test establishes temporary CPU exclusion and a uniform prospective
cache policy. It leaves device visibility, firmware release, GPU and DMA
exclusion and continuous ownership unverified. The private Ubuntu tiling
test remains separate. Keep both writes and flips disabled. Preserve the
inherited mappings and fence while pursuing driver-owned backing.

On both boots, the original link-on PSR warning persisted with self-refresh
disabled and idle. All observer mappings retired. Both SSD buffers stayed
pinned on separate pages, AHCI kept running and Wi-Fi stayed fenced.
The desktops exited after 1063 and 840 frames with no launch-owner errors.
The final package sample was 59 °C on each boot. No visual pass is implied.

### Driver-owned graphics RAM trial

Stage with `--pro121-private` and the desktop volume. This is the only
profile that adds `srvros.pro121-private=ram`. Keep the RAM desktop, SSD
pins, fenced Wi-Fi and immutable Intel observer claim. On return use
`tools/intel_display_capture.py --pro121 --require-private` with the
expected release and each new boot and exit log. This requires the full
previous display, fence, PSR, temporary guard and inventory checks.

The private surface occupies 4160 new pages of general system RAM above
4 GiB. No DMA tag or device address is assigned. The existing scanout
memory API caps each allocation at 1536 pages. Three full-width X-tiled
bands start at rows 0, 560 and 1120. The first two use 1400 pages each.
The last uses 1200 image pages plus 128 translation pages and 32 padding
pages. All boundaries fall between complete eight-row tiles. Separate
physical allocations require a future contiguous GPU address range.

The boot-only driver acquires three epoch-checked tokens and takes
exclusive holds across two additional full GGTT passes. It rejects any
present entry referencing any of those three ranges, including addresses
beyond the CPU aperture. It rechecks the inherited display, live Wi-Fi
fence, PMM tags, CPU cache snapshot and sole-root mappings. It requires
a unique writable supervisor alias and WB MTRR, PAT and effective type
for each complete allocation. The inherited UC graphics span stays
untouched. A CPU borrow writes a deterministic pattern to private RAM,
zeros the tail and padding and reads back all 4096000 pixels in physical
tile order. A second pair of walks under fresh holds repeats the checks
before reverse-order release. The allocator verifies the free tags.

Phase 6 and reason 0 require both checkpoints, zero hits, three verified
bands and three clean releases. Reason 1 covers allocation, 2 covers
admission or pattern verification and 3 covers final checks or release.
Preserve refusal evidence. Uncertain allocations stay pinned until reset.
The host tests exercise the RAM lifecycle and mapping conflicts. Run
`make test-pro121-private test-intel-display-backing` for those checks.

This establishes the unbound RAM portion of driver startup and teardown.
The observer cannot reset engines, claim a GGTT interval, publish pages,
change the active plane or enable flipping. No GPU ownership or display
visibility follows from the CPU pattern test. Future binding requires a
live graphics owner, firmware and requester exclusion, engine retirement,
translation invalidation, visibility and rollback evidence.

### Native private graphics RAM result · 2026-12-15

Release `24eeec4cca37bb81` on `12164aa27` completed phase 6 with
reason 0. The driver created three bands totaling 4160 pages above 4 GiB,
verified unique supervisor write-back views, checked all 4096000 tiled
pixels and the zeroed 160-page tail and padding, then released all three
allocations. Both private checkpoints completed two full GGTT walks,
each checkpoint retiring 4136 temporary mappings with zero hits on the
private pages. The driver never bound those pages or wrote GPU registers.

Pipe A retained the inherited 2560 × 1600 X-tiled layout and 10240-byte
pitch. The 34 MiB fence and idle, link-on PSR sample matched the previous
boot. Both SSD pins held, AHCI remained running and Wi-Fi stayed fenced.
The desktop exited after 1717 frames with three launches and three reaps.
Package temperature was 66 °C early and 62 °C at exit.

The capped exit log omitted the first 1100 bytes including the command
line. The boot and both periodic logs were exact successive prefixes.
The final periodic log and exit tail overlapped by 52330 identical bytes.
Restoring the missing prefix in a separate copy reproduced the recorded
exit marker offset. The boot, periodic and reconstructed exit decodes
agreed on the same startup experiment. No visual acceptance is inferred.

This verifies unbound RAM allocation through retirement on this unit.
Before a device-visible test, qualify the live graphics owner and a
disjoint GGTT interval with firmware, engine and requester exclusion.
Keep the inherited surface pinned. A single-page bind and verified
restore must precede any full-surface binding or hardware page flip.

### One-page mapping comparison and native handoff checks

Ubuntu on this unit ran the following as the desktop user.

```
cc -Wall -Wextra -Werror tools/pro121_i915_page.c -o build/pro121-i915-page
timeout 8 build/pro121-i915-page
```

The i915 BLT engine read a 4 KiB linear source at private GPU address
0x04000000 in one new context. A, B and A each produced the expected
4,096 bytes in a separate cleared destination. Both sources and the batch
compared equal after every submission. The active eDP encoder, CRTC and
2560×1600 mode stayed the same with frame deltas 3, 3 and 3. This verifies
functional restoration in i915's private address space. It says nothing
about byte identity of PTEs, firmware queues or ownership across reboot.
The batch uses Gen8 XY_SRC_COPY_BLT as in [IGT](https://android.googlesource.com/platform/external/igt-gpu-tools/+/refs/heads/android13-qpr2-s1-release/lib/intel_reg.h).

On SrvrOS use the private RAM profile and validate the new capture with
`intel_display_capture.py --pro121 --require-page --release RELEASE --log LOG`.
Two pairs of PCI samples bracket the existing four table walks with the
RAM holds active. Validate the Pro PCI identity and capability chain before
reading AF status. Compare the complete samples including command/status,
ASLS and SWSCI, keeping addresses private. A prefix failure or drift stops
the trial with uncertain allocations retained. The slot observation counts
zero entries beyond BAR2 coverage, outside all enabled fences, excluding
the final table page. It follows the first such entry from pass one without
reselection. A missing candidate is a valid negative result.

The observer claim remains immutable. Even four identical empty entries at
one address and clear transactions-pending status cannot exclude outstanding
engine work, firmware or another DMA writer. Keep global stores disabled
pending a same-boot owner with queue retirement, peer exclusion, display
pinning, cache and invalidation guarantees and a verified rollback path.
No SSD, Wi-Fi or display control changes are part of this check.

### Native page observation, release `058de885dfedffa4`

Boot, both periodic snapshots and exit agreed under the page and SSD pin
validators. All four GPU PCI samples matched across 11 words. Bus mastering
was on, AF transactions pending was clear, and ASLS and SWSCI were nonzero.
Neither firmware inactivity nor GT ownership follows from those readings.

Each of four GGTT walks found **zero** eligible all-zero entries among
983,039 off-aperture slots (pages 65536 through 1048574). Slot 0 is the
absence sentinel, never a proposed address. The census did not distinguish
nonzero invalid PTEs from present scratch or other mappings. No slot was
selected, written or restored. The X-tiled primary stayed inherited.
Both private checkpoints retired 4,136 mappings apiece with zero aliases.
All three bands returned to the allocator. No flip was attempted.

AHCI command and receive engines stayed running in both samples with both
pages reserved. BCM43602 command stayed at 2 with translation off and no
live request. The 26 PCI functions matched the Ubuntu inventory. No native
bus-master transitions occurred. The four new USB logs matched the saved
copies and all prior file payloads apart from filesystem metadata matched.

Next, classify off-aperture entries by presence, flags and repeated backing
without dereferencing or modifying targets. Repetition alone grants no
right to replace a mapping. Retain the ownership and rollback gates above.

### Read-only GGTT population census

Use the existing private RAM trial and add `--require-classification` to
the Pro12,1 capture validator. The first watched walk saves 1,048,576 raw
64-bit entries in 8 MiB of boot kernel BSS. Three further walks compare
each word exactly. Sampling cannot detect a transient change between walks.
The census adds no MMIO reads. After mapping retirement and the RAM trial,
group the saved present entries by physical page in place and wipe the
snapshot, including on trial failure. Never follow a PTE as a pointer.
The capture contains aggregate counts and low flags only.

For the observed single aperture fence, the following buckets must cover
983,039 slots from index 65,536 through 1,048,574 inclusive.

| Bucket | Meaning |
| --- | --- |
| zero | All bits clear |
| invalid | Nonzero with the present bit clear |
| single | Present page referenced once across the entire table |
| uniform | Multiple references to one page with identical flag bits |
| mixed | Multiple references to one page with differing flag bits |

An unsupported present encoding above bit 38 anywhere or any observed drift
invalidates the report. Aperture and final guard references participate in
grouping but do not contribute to bucket totals. Cross counts interior slots
whose backing also appears in either excluded region. Stolen counts interior
references into the graphics reservation. Largest and flags describe the
uniform group with the most interior slots. Longest is the longest adjacent
run of identical present entries in the interior, even if the page has a
different flag tuple elsewhere.

A large uniform group is a possible scratch mapping. A single reference is
occupied for planning purposes. A nonpresent entry could still be reserved.
These observations establish neither intent nor permission to reuse memory.
No GPU stores, SSD commands, Wi-Fi firmware or display changes are added.

### Native population result, release `aca80ce5487e8178`

Boot, one periodic snapshot and exit contained the same validated census.
Four full walks of 1,048,576 entries found no word changes. Every one of
the 983,039 interior off-aperture slots (indices 65,536 through 1,048,574)
was present and pointed to the same page in graphics-reserved memory with
low flags 0x001. The identical run spanned the entire interior. Zero,
nonzero nonpresent, unknown, single-reference and mixed counts were all
zero. No entry was changed and no ownership was granted.

This is a strong scratch-page candidate. The cross count of 983,039 counts
interior references, not additional copies. At least one matching reference
exists in the aperture or the final guard slot. The combined count cannot
identify which. A useful next read-only check is to count those separately,
splitting the aperture by active image, translation tail, remaining fence
coverage and unfenced space. Preserve the original page and all translations
until independent ownership and rollback requirements are met.

Both private checkpoints reported zero hits and 4,136 mapping retirements
each. All 4,160 private pages returned. Both inherited AHCI engines were
running in both samples with two pages pinned. BCM43602 command stayed at
2 and no live request was permitted. The three saved log hashes matched USB.
All prior USB file payloads except filesystem metadata matched. Ubuntu
returned with brcmfmac loaded, recovery verified and no next boot selected.

### Locating the shared page in the aperture and guard

The private RAM trial uses the four-walk snapshot before the in-place
classification. Require identical present words in all 983,039 interior
slots and a target inside the graphics reservation. The observer checks
present aperture and guard entries against that backing page and rejects
conflicting flags. It never follows a target or publishes the physical
address. The final slot (1,048,575) has separate present and match bits.
A present guard can refer to a different page.

Use `--require-shared` with the Pro12,1 release and log validator. The
report gives sorted half-open GPU page ranges within the aperture and
splits their intersections with the verified layout as follows.

| GPU pages, end excluded | Interpretation |
| --- | --- |
| 0–4,000 | Active image |
| 4,000–4,128 | Primary translation tail |
| 4,128–8,704 | Remaining coverage of fence 0 |
| 8,704–65,536 | Unfenced aperture |

The validator checks the aggregate cross count against the union of the
aperture and guard matches. It rejects overlap with the independently
observed single-reference run [8704,16127), multiple hits in the contiguous
image, and inconsistent, missing or truncated ranges. More than 32 runs
invalidates the location report. Total references include the interior,
each matching aperture slot and the guard if matched. A match gives no
permission to borrow either a slot or the page.

### Native shared page result, release `03db0ddfdb8328f9`

The shared backing is active display memory. Boot, both periodic logs and
exit carried identical validated observations from four full GGTT walks
without drift. All 1,032,194 references had low flags 0x001.

| Region | Matching GPU page indices, inclusive | Count |
| --- | --- | ---: |
| Active image | 0 | 1 |
| Translation tail and remaining fence | None | 0 |
| Unfenced aperture | 16,383 through 65,535 | 49,153 |
| Off-aperture interior | 65,536 through 1,048,574 | 983,039 |
| Final guard | 1,048,575 | 1 |

Both primary samples showed programmed surface, live surface and offset
zero with a progressing frame counter. At X tiling and 32 bits per pixel,
page 0 backs pixels x=0 through 127 and y=0 through 7. Writing through any
of these aliases could change that tile. Preserve the backing and inherited
translations. The repeated pattern does not establish firmware intent,
unused GPU addresses or authority to change the table. Any future mapping
trial needs separate driver-owned backing and independently verified GPU
address ownership, invalidation and restoration.

The observer made no GPU writes. Both private checkpoints had zero hits
and all three bands returned. AHCI command and receive engines remained
running with two reserved pages. BCM43602 command stayed at 2 with no live
request. Four USB log hashes matched, and prior payloads were unchanged
apart from filesystem metadata. EFI release and recovery verified.

### Proposed single-page GPU mapping protocol

Scope is the Pro12,1 host model in `tools/test_pro121_mapping.c` and the
existing Broadwell page transaction. Run `make -j1 test-pro121-mapping`.
The test links the actual memory, display, interval, publication and boot
page cores to process-local arrays. No native provider or boot option is
added. The reference addresses and marker data are synthetic. The model
preserves the observed alias boundaries only. Physical acceptance remains
blocked at the ownership gate.

**Default decision.** Keep the immutable observer. All GPU slots remain
unavailable. The captured page is live scanout backing, including its
aliases beyond the aperture. A driver may never write through those aliases,
clear the shared page, remap the primary, or use the last slot as temporary
storage. A temporary loan would change a single translation while keeping
its old target pinned. The owner must prevent all access to that address
other than a separately authorized readback for the entire transaction.

**Required sequence before a first native store**

1. Obtain an independent same-boot GPU handoff. Bind the device identity,
   BARs, page-table root, reset epoch, display token, full inherited fence,
   frozen front buffer and exact original PTE to one owner. Hold exclusion
   against other writers, queued display fetches, engines, proxies and
   firmware. Retire prior GPU work and verify peer exclusion and completion
   of older posted writes. PCI pending clear and a stable table cannot
   provide these guarantees. If exclusion would require stopping AHCI,
   refuse. Keep the SSD pins, controller state and BCM43602 fence unchanged.
2. Require a one-page hardware grant outside BAR2 and below the final
   guard. The model uses index 65,536 only as a fixture. Register exactly
   that granted GPU-only interval, then borrow a single child. Check the
   original objects, parent and child serials, root and epoch on every
   access. Retain the parent until the child returns. No permanent seed.
3. Allocate a separate aligned 4 KiB driver page with a verifiable allocator
   token. The existing Broadwell entry planner requires an address below
   4 GiB. The earlier allocations above 4 GiB cannot be truncated or used
   here. Require a normal RAM frame outside reserved, MMIO, framebuffer,
   table and DMA spans. Prove CPU cache compatibility, unique CPU access,
   full-table absence of physical aliases and DMA visibility. Initialize
   every byte of private RAM with a distinct pattern, finish CPU access,
   establish visibility and hold the original allocation through rollback.
4. Require a separately qualified GPU reader and an independently tested
   restoration path before exposing a writer. An aperture read cannot
   sample a GPU-only address. Establish an immutable baseline for the
   front tile and the selected translation. Check the exact live word and
   the complete authority chain again immediately before each exchange.
   No live stores are permitted by this model or by a passing host test.

**Future transaction and release rules.** Use a conditional exchange of
the exact saved word for the private translation. Order, invalidate, post
and verify the PTE and device-visible data. Restore only from that exact
replacement to the original 64-bit word. Repeat the invalidation, posting
and independent GPU data checks. Compare the complete saved table and
front tile, reconfirm the same display and retire readers before returning
the child, owner, memory hold, allocation and display exclusion. A correct
PTE with a stale translation is a failure. A foreign PTE must never be
overwritten. On uncertainty keep both targets, loan and display protection
pinned through recovery. Do not retry, free the page, resume a writer or
attempt an unconditional rollback.

The device reader is a separate dependency. It must already be able to
sample the selected slot without needing the very mapping under test.
Neither Ubuntu's private i915 round trip nor the mock reader supplies
this native capability. No page flip is part of this protocol.

**Host acceptance criteria.** The successful case must observe the original
translation, the private translation and the original again through a
separate cached-translation model, matching all 512 words each time. It
must compare all 1,048,576 restored entries, issue exactly two simulated
stores and two posted invalidations, then release private RAM exactly once.
A bad reverse word, missing posting callback or reader, stale loan, pending
peer or moved plane must produce zero stores. An uncertain store, epoch
loss, foreign entry, stale forward or reverse translation, failed posting,
changed guard or interior data corruption must retain the loan, display pin
and private allocation. The injected faults affect only process memory.

The next native design dependency is a read-only inventory of the GT
submission and firmware ownership paths under a valid access guard.
Document which paths cannot be inspected without forcewake or other
writes. Leave them unresolved until a separate takeover design is tested.
A quiet snapshot is insufficient to grant an interval.

### Passive GT and firmware ownership audit

Scope is the Pro12,1 private RAM profile, its capture decoder and this
unit record. The previous native release `03db0ddfdb8328f9` had four stable
PCI samples, BME set, AF pending clear and nonzero ASLS and SWSCI. The
observer owns no GT or GPU addresses. The new check runs after the shared
page census and RAM release. It adds no SSD, Wi-Fi or VT-d operations.

Ubuntu i915 at 00:02.0 (8086:162b, revision 09, subsystem 106b:013f)
reported these engine names, classes, instances and BAR-relative register
bases under the card's `engine/` sysfs directory. This identifies the
paths to cover. Linux has already taken over by this point.

| Engine | Class | Instance | Register base |
| --- | ---: | ---: | --- |
| Render rcs0 | 0 | 0 | 0x02000 |
| Copy bcs0 | 1 | 0 | 0x22000 |
| Video vcs0 | 2 | 0 | 0x12000 |
| Video vcs1 | 2 | 1 | 0x1c000 |
| Video enhancement vecs0 | 3 | 0 | 0x1a000 |

The five bases agree with `intel_engine_pages`. SrvrOS's engine census
reads ring tail, head, start and control plus two execution-list status
words per engine. Its guard requires an awake, pinned GT lease. Acquiring
one can write the forcewake request register. The immutable Pro observer
cannot supply that lease. Keep all five queues unobserved, including
prefetch and pending contexts. A foreign wake request grants no rights.
See [GT register prerequisites](../intel-gt-access.md) and the
[Broadwell domain in i915](https://codebrowser.dev/linux/linux/drivers/gpu/drm/i915/intel_uncore.c.html#2228).

**Firmware paths on this unit.** Ubuntu associates the device with
`\_SB_.PCI0.IGPU`. The saved Apple DSDT (35,326 bytes) defines IGDP in
PCI configuration space starting at 0x40. GSSE and GSES are in the
SWSCI word at 0xe8. ASLS is at 0xfc. GPE method `_L66` can invoke
`IGPU.GSCI`, which dispatches GBDA or SBCB and changes status and event
fields. AINT can update panel fitting, brightness or ambient-light fields
and signal ASLE. The 8 KiB IGDM operation region is based on GNVS.ASLB.
Equality with PCI ASLS is unproven. The DSDT disassembly has unresolved
external methods. These paths demonstrate possible participation, not
activity during boot or a complete SMM/firmware inventory. No AML method
is invoked by the check.

**Native capture.** Use `--require-gt` with the Pro release validator.
The adapter pins participating CPU display access by exclusion, checks the
observer, identity, PCI state, root, cache, physical alias absence and
Wi-Fi fence, and admits only two passive GT offsets (0xa188 and 0x130044).
The existing preflight compares two request/ACK pairs and verifies stable
ASLS/SWSCI. No engine, thread, reset or submission register is sampled.
The optional firmware pass requires a single ACPI NVS extent containing
the whole OpRegion and a cache-compatible read-only header page. It checks
the signature, size, version, advertised mailboxes and two equal samples.
Only aggregate metadata leaves the observer. A rejected firmware read is
incomplete evidence. Uncertain mapping retirement stops the trial.

**Decision.** Request/ACK and mailbox values, even if all zero, cannot
exclude future firmware calls, seal submission ports or demonstrate
completion of previous work. The missing prerequisites are an exclusive
same-boot handoff, a qualified wake lease, engine and peer retirement,
independent display and proxy exclusion, and a GPU translation reader.
Keep the mapping protocol host-only. Leave the SSD running and the BCM43602
fenced. Do not use a global reset, peer shutdown or a write-based wake
trial to fill gaps in a read-only audit.

### Passive GT trial return and quiet boot admission

All three quiet boots of release `729900acdc5a92e4` saved exit logs. Ten
snapshots passed the SSD pin and shared-page checks. None recorded the
passive GT samples. The private RAM trial completed, the page observation
was valid, and the Wi-Fi fence was held. The boot console was muted.
`console_sync()` returns false on a muted console, so the original short
circuit skipped display acquisition and all GT and OpRegion reads. No
request, ACK, mailbox or engine state can be inferred from this release.

The correction keeps the boot console muted. Only a presenting console
needs a sync. Both paths still require the Wi-Fi fence, exclusive CPU
display token and every original adapter check. A competing presenter
blocks acquisition. Record the console mode and any admission refusal.
The host regression uses the actual admission helper and display exclusion
with a simulated muted console, sync failure and competing presenter.
Require the new entry record and both result records for validation.

Across the three sessions the current framebuffer retained 1,032,194
references to its first tile. Both AHCI engines were running and both pages
reserved. BCM43602 command stayed at 2. All ten USB hashes matched the
copies, with no prior payload changes outside filesystem metadata. Ubuntu
returned with the same i915 topology and brcmfmac loaded. EFI current and
recovery verified. No new hardware ownership or write access was granted.

### Native quiet GT audit, release `19e32e035da1b7df`

Quiet admission succeeded. Two matching passive observations gave request
0x00010000 (active low 16 bits clear), ACK 0 and SWSCI low word 0x8000.
All four temporary register mappings retired. Neither these values nor PCI
transactions-pending clear establish a wake lease. Bus mastering remained
enabled on the GPU. No engine register reads, writes or ownership grants
occurred. The five queue states remain unknown.

The entire firmware interval passed ACPI NVS containment, but IFW_ACCESS
with zero firmware mappings means no header or mailbox field was sampled.
The zeros in those log columns are placeholders. This release cannot
distinguish the exact failed mapping prerequisite.

The boot log alone contains the validated early observations. Both periodic
snapshots and exit were rolling 64 KiB tails of a longer session. Their
overlaps matched exactly. Do not reconstruct missing early records from
these tails. All four hashes matched USB. Both AHCI engines were running
in both samples with two pages reserved. BCM43602 command stayed at 2.
Ubuntu returned with identical i915 topology and brcmfmac loaded. Current
EFI and recovery verified.

### Firmware header view prerequisite

The kernel requests Limine base revision 6 and retains the boot root.
The bundled Limine protocol includes ACPI NVS in the higher-half direct
map from revision 4. The old zero-alias condition can therefore reject
a legitimate NVS page. Confirm the actual view during the next capture.
For firmware alone, allow either no alias or exactly the matching supervisor
direct map with PAT index 0 and verified write-back cache policy. Reject
other views, extra aliases, a changed view between passes, or any walk
failure. Keep the original direct map untouched. Only read via the existing
bounded read-only NX temporary alias. GPU MMIO still requires zero prior
aliases. The new `pro121-gt: view=` record reports the prior view and
specific access refusal, without logging addresses. Even successful reads
do not establish firmware exclusion.

### Native firmware view result, release `69423eeb698a3d1c`

The quiet-boot observer validated the unique supervisor write-back direct
map of the ACPI NVS header page (view 2, refusal 0). Two matching firmware
samples reported OpRegion major version 2 and mailbox mask 0x1f. DRDY,
CSTS, CEVT, SCIC, ARDY and ASLC were all actually read and zero. This
distinguishes the result from the previous inaccessible header. Both GT
samples gave request 0x00010000 (no active low bits), ACK 0 and SWSCI low
word 0x8000. All four register views and both firmware views retired.
No wake request, SCI invocation, engine register read or GPU write occurred.

Boot, periodic and exit logs carried identical validated startup evidence.
These are copies of the same audit. The two samples do not establish
continued firmware exclusion. The immutable observer has no wake lease.
All five engine queues remain unobserved, and the shared backing still
covers the first active tile. No mapping or flip is authorized. The next
design step is to specify how a boot owner could obtain exclusive requester
control, exclude firmware reentry and release a bounded wake lease before
attempting an engine census. Preserve the SSD and Wi-Fi constraints.

Both AHCI engines remained running in both samples with two pages pinned.
BCM43602 command stayed at 2 and live requests remained disabled. The
three USB log hashes matched, and all prior file contents except filesystem
metadata were unchanged. EFI current and recovery verified. Ubuntu restored
the same five-engine i915 topology and brcmfmac. GRUB reported its device
lookup warning and an empty next_entry.

### Pro12,1 illumination and idle baseline · 2026-12-15

Scope is an opt-in diagnostic on the existing serialized Pro12,1 SMC
worker and a scheduler/thermal baseline from workspace logs. Keep the Air
profiles, GPU, fan controls and normal desktop unchanged. Retain AHCI pins
and the firmware-free BCM43602 engine inventory. No SMC key writes.

Linux exposed smc::kbd_backlight at 0 of 255 and a two-byte {lkb LKSB.
No original command bytes were readable. The Linux LED setting alone
cannot establish the command to restore after a firmware handoff. Leave
F5/F6 and native SMC writes disabled. ALV0 was ten-byte {alv. With the
sensor uncovered, covered and uncovered, the big-endian word at offset
2 was 218, 24, 200 and at offset 4 was 90, 5, 81. The existing shifted
level and Linux light summary stayed zero. Retain those additional raw
words without inferring lux or changing panel brightness.

Stage with --pro121-illumination and --desktop-volume. The worker checks
LKSB metadata only after the first accepted generation and samples ALV0
after accepted even generations through 50. It accepts only readable
ten-byte {alv data on this profile. Each probe follows the trailing AC
reply and retains the next fan deadline. A failed transport quarantines
the worker. A refused ALS format ends further light sampling.

This trial also opts into the existing read-only CPU power sampler.
There is no MWAIT trial or power policy change. In the preceding GT
session, the first 9.994 seconds between checkpoints had 98.9% idle
ticks, 459.8 switches/s, ending at 63 C and 1307 RPM. The final 8.375
seconds included desktop exit. No CPU energy counters were enabled then.
Run python3 tools/pro121_illumination.py on one complete exit.log for
intervals, worker activity and raw light data. --baseline-only also works
for earlier logs. Power is a recent CPU package sample. It is not averaged
over the scheduler interval. Compare worker lifetimes and light readings
against the attended sequence before drawing conclusions.

Release dfb235ce0124fe7d passed test-pro121-illumination and
test-bcm43602-probe. The exact Q35 stage refused native SMC, CPU power
and Wi-Fi access and completed desktop exit and clean USB unmount.
The kernel was rebuilt with the unchanged initramfs verified against
69423eeb698a3d1c. Native lighting and CPU power results remain pending.

### Native illumination returns · dfb235ce0124fe7d

Two separate sessions saved boot, both periodic logs and exit. All eight
files matched USB. The strict BCM43602 pin decoder agreed across all four
copies in each session. Both AHCI reservations held and Wi-Fi stayed
fenced. Both SMC workers quiesced with zero reported fan failures.
The first desktop logged a surface-copy close after a close request and
the child exited with status zero. The second recorded one policy-rejected
tap. These observations do not establish general desktop acceptance.

LKSB reported two bytes, type {lkb and flags 0x50 on both boots. There
is no readable original command. Keep native writes disabled. ALV0
reported ten bytes, type {alv and flags 0xd0. Offset 2 stayed at 147
for the first 15 samples. The second session recorded 18 readings,
145 dropping through 63 to 53 and recovering to 137. Accept raw response
only. The existing shifted summary cannot distinguish these conditions.

The second session's first two ten-second intervals had 98.9% and 99.3%
idle ticks. One-second package samples at their ends were 5965 and
5884 mW at 60 and 59 C. The later interval dropped to 70.7% idle.
The fan fell from 6199 to 5855 RPM. These short runs with a fast fan
do not establish steady-state cooling. Over the second session xhci-hid
had 3912 timeout wakes and zero sampled ticks. Measure before changing
polling or drawing energy conclusions. No power or fan policy changed.

### Pro12,1 keyboard control, ambient readings and USB activity

Opt-in Pro keyboard trial using the shared Air6,2 keyboard service after
exact Pro qualification. The operator selected off on normal exit after
use. Observe xHCI event work without delaying shared storage completions.
Expose raw ambient readings to System. No SSD, Wi-Fi or fan policy change.

Build build/kernel/srvros.elf and build/pro121-keys/initramfs.tar and
stage with --pro121-keys --desktop-volume VOLUME. This separate profile
uses srvros.smc=pro121-keys. It requires the existing Pro firmware and PCI
match, one active fan and two-byte LKSB metadata with attributes 0x50.
The server admits F5 and F6 only, without the Air slider. F5 first sets
an explicit zero since no preboot command is readable. Commands use the
shared serialized writer, 16-step increments capped at 255 and a zero
second byte. Pending requests can merge. On normal exit a nonzero level
is sent back to zero. No key use requires no write. An interrupted boot
or a quarantined transport cannot guarantee that outcome. The hardware
has no readback, so observe the keyboard while testing.

System > Sensors exposes the 16-bit ALV0 word at offset two via the
existing 72-byte status, guarded by SRV_SMC_AMBIENT_VALID and a three
second expiry. Continuous sampling is specific to the keyboard profile.
The raw reading does not apply a brightness policy.

The prior 3912 xhci-hid timeouts in roughly 39 seconds agree with a
one-tick wait. usb-hotplug runs every five ticks. The synchronous desktop
also uses a one-tick sleep even on quiet hardware-trial iterations. Use
tools/pro121_illumination.py EXIT_LOG --keys for the attended sweep and
counter checks. A pass without events can still serve repeat, hub and
endpoint work. A quiet desktop loop is a candidate for event-driven
waiting. Neither counter measures hardware sleep residency. Timings
remain unchanged pending input and USB completion tests.

Local pair uses SrvrApps c05b5ca, SrvrUI 4c05fc0 and SrvrPorts 6c30b9a.
Release dffdd0db44fb0b48 passed test-pro121-illumination,
test-bcm43602-probe, System, GUI and targeted xHCI integration-lifecycle,
pro121-trackpad and uvc-adapter checks. The full xHCI suite was stopped
during unrelated radio tests to limit host heat. Q35 refused unsupported
hardware and passed desktop System and Settings, exit and USB checks.
Native LED behavior, ambient UI and poll attribution remain pending.

### Native keyboard and ambient returns · dffdd0db44fb0b48

The operator confirmed visible keyboard brightness control and live
ambient updates. Both sessions matched LKSB and quiesced without write
errors. There were 13 increases and 13 decreases to peak 112 in the first
and 8 each to peak 128 in the second. Three additional F5 requests at
zero returned the limit result. Both reached zero through F5 before exit.
The strict --keys check correctly failed its automatic-off requirement
on both (auto_off=0). Leave the keys visibly lit on a future normal exit
to verify automatic off. No acceptance of the untested upper range.
Second-session ALV0 changed from 137 to 35 and 29 then 141 and 142.

Only 9 of 1545 and 14 of 2875 xHCI passes drained no event. All 1803
and 4283 events were transfer completions. This does not establish the
endpoint or whether the payload changed. Keep the shared poll period.
Desktop quiet sleeps were 1338/1499 and 1679/2628. Evaluate the existing
event-driven desktop wait first, with input latency and exit checks.
These counts measure opportunities only. End package temperatures
were 59 and 69 C. All seven new log hashes matched USB. The strict
pin decoder agreed within each session, both SSD reservations held and
BCM43602 remained fenced. Only prior filesystem metadata changed.
EFI current and recovery verified. Ubuntu returned with no pending boot.

### Event-driven desktop trial · Pro12,1

Scope is an opt-in desktop wait comparison against dffdd0db44fb0b48.
Reuse the keys trial, its compact app set, CPU power samples and USB
audit. Leave xHCI, SSD reservations and Wi-Fi fencing unchanged.

Build build/kernel/srvros.elf and build/pro121-keys/initramfs.tar.
Stage --pro121-events with --desktop-volume. The keys boot configuration
gets one extra srvros.pro121-wait=events token. The launcher selects the
new compositor argument only on that trial. The original keys image and
ordinary desktop behavior remain available. Keyboard light control still
requires F5 to establish off before F6, and turns off on normal exit.

On a quiet iteration gui_server_wait(10) blocks until keyboard, pointer,
client queue readiness or the housekeeping deadline. The kernel checks
again during scheduler registration. Keep the original one-tick sleep
after paints, during active input, while handling outstanding client or
background work, and on error. The ten ticks bound the requested timeout,
not the scheduling delay before userspace resumes. Check the exit log
with tools/pro121_illumination.py EXIT_LOG --events. A longer idle poll
gap is expected. Check interaction timing and the operator's experience
separately. The F5/F6 sweep check remains optional.

### VM comparison · dffdd0db44fb0b48 and 0b8effc6810fec23

Using the second to third checkpoint in each Q35 run (about ten seconds
idle after Help opened), desktop bootstrap timeout wakes and switches
each dropped from 98.91/s to 9.99/s. Total scheduler switches were
427.6/s and 337.5/s. xhci-hid stayed at 99.11/s and 98.91/s, and
usb-hotplug at 19.84/s and 19.78/s. These are CPU0 thread counters.
No claim about physical package energy or hardware wakeups follows.
The new run had 67 ready returns, 276 timeouts, zero errors and a longest
elapsed wait of 11 ticks including dispatch. Both ran pointer motion,
keyboard input, System, Settings, saved exit and clean workspace unmount.
Four pointer samples per run measured mean consume-to-final-blit times
of 556 and 1268 microseconds respectively (maxima 757 and 2847). These
exclude waiting for input and display scanout. Native latency and energy
remain pending. Host test-pro121-events and test-bcm43602-probe passed.

### Additional keyboard trial return · 2026-12-16

EFI and the new session both identified dffdd0db44fb0b48. The operator
reported the desktop looked good. The strict keyboard decoder confirmed
a nonzero peak of 144, nine increases, two decreases, one automatic off
command, zero write errors and clean quiescence. Four F5 presses at the
lower limit were refused. Visual confirmation of shutoff was not explicit.
Boot inventory passed the SSD pin and Wi-Fi fence checks. All four new
logs matched. The later snapshots had rolled past the boot inventory.
The original desktop had 6055 quiet sleeps out of 8916. In the interval
from 63.22 to 73.22 seconds bootstrap recorded 1000 timer wakeups.
The event-driven release 0b8effc6810fec23 still awaits a native boot.

### Event desktop idle investigation

The attended 0b8effc6810fec23 run returned with responsive input, 228 ready
events, 456 timeouts and zero wait errors. The next local scope is the
Pro12,1 events desktop and its workspace diagnostics only. Pair the existing
read-only Broadwell samples with scheduler and energy checkpoints. Keep the
matched apps, HLT policy, USB schedule, inherited SSD reservations and BCM43602
fence unchanged. This work does not depend on the other machines' display or
network trials.

Run `python3 tools/pro121_residency.py SESSION_DIRECTORY` on the four
collected logs from a single verified boot. Use `--legacy` only for records
predating workspace-idle. Duplicate rolling checkpoints collapse by timestamp.
Package watts use wrapped 32-bit energy deltas over the power sample interval.
Active MHz is the CPU0 APERF/MPERF ratio times nominal MHz. Hardware residency
uses the outer TSC brackets, separately for the CPU0 core (C3/C6/C7) and
package (C2/C3/C6/C7). Unaccounted time cannot identify C0 or C1. Scheduler
idle ticks cover checkpoint times, which can differ slightly from sample times.

The 0b8effc6810fec23 return from 12.88 to 42.88 seconds showed 99.3%
scheduler idle in each window, 6.046, 6.042 and 6.041 W package power and
61–62 °C. The earlier dffdd0db44fb0b48 return at 63.22–73.22 seconds
showed 99.2%, 5.863 W and 56–57 °C. Different temperatures and workloads
preclude attributing a power change to event waiting. Neither run has
periodic hardware residency evidence. For the next trial keep AC, brightness
and USB topology fixed and leave Help untouched for 40 seconds.

### Read-only CPU0 entry and firmware audit

The 00bcc0093b3f96a4 return recorded 99.3% scheduler idle and 5.846 W
package power over 30 quiet seconds. All seven raw counters were zero at
every checkpoint, with no rejected samples. Next scope is the events
desktop workspace logger and host CPU capture decoder. Reuse the shared
Broadwell read-only capture to check HLT entries/returns, firmware limits
and CPU0 topology. No secondary CPU launch, MWAIT trial, policy writes,
USB timing changes, SSD operations or Wi-Fi enablement.

After confirming the release, USB session, SSD pins and Wi-Fi fence, select
a quiet interval using the worker and scheduler records. Run
`python3 tools/pro121_hlt.py SESSION/exit.log START_US END_US` with monotonic
microseconds. The bounded capture keeps up to 24 samples at least five
seconds apart. The decoder requires at least ten seconds of paired coverage
within the chosen interval. Use a 40-second hands-off period after Help
opens and exit promptly after a brief input check. Reject missing, mismatched
or overflowing captures. Report any configuration changes and unknown topology.
The entry counts cover the CPU0 scheduler only. Firmware limits describe
configuration, and CPUID reports addressable topology. Neither shows the
current state of other hardware threads or how long CPU0 slept.

Native release 783169ef80ac5665 (367972d10, apps c05b5ca) returned
session 000662c499af0709-00 with ten retained samples, no overflow and
zero desktop wait errors. Between 14.380 and 50.379 seconds CPU0 recorded
3,579 entries and 3,579 returns at 5.919 W package power. All seven deep
residency deltas were zero. The final total includes one outstanding HLT
at stop. E2 stayed 0x408 (limit C10), APIC and miscellaneous configuration
were unchanged. CPUID describes two cores with two threads each. Remote
thread state and the reason for absent deep residency remain unknown.
SSD buffer pins and the Wi-Fi fence passed the inventory check.

### Broadwell family surfaces (in development)

The shared work starts from 7cc4336d3 and targets the CPU side of private
X-tiled presentation for Air7,1, Air7,2 and Pro12,1. Keep the Air live
ownership checks and original-surface recovery. The Pro can exercise the
same damage and copy path in host RAM, with its existing three-band private
allocation. A surface plan gives no permission to program a plane, modify
GGTT entries or reuse Air GPU addresses. No new native flip is enabled.

| Panel | X tile columns × rows | Image pages | Private allocation in pages |
|---|---:|---:|---:|
| Air7,1 | 11 × 96 | 1,056 | 1,184 |
| Air7,2 | 12 × 113 | 1,356 | 1,484 |
| Pro12,1 | 20 × 200 | 4,000 | 1,400 + 1,400 + 1,360 |

The Pro needs 128 additional translations and 32 alignment pages. Its
allocation boundaries are at y=560 and y=1120. The CPU path keeps the
existing per-allocation limit. A 32-bit mask per tile row covers all 20
columns, with independent pending changes on each image. Padding and the
translation tail stay outside visible pixel updates. The owner initializes
padding, maintains exclusion, checks each dirty row and flushes each tile.
Any failed update leaves the back buffer ineligible for presentation.

Host checks use `make test-intel-bdw-surface test-intel-gt-desktop
test-intel-gt-air71-desktop test-pro121-private`. The Pro rotation test
alternates two sets of three separate allocations, then checks every
visible row against the linear source after each update. This only exercises
CPU memory. The Pro still needs independent exclusion of other readers and
writers, two non-overlapping GPU ranges, verified bind/restore and a qualified
primary-plane transition. Current Air slots are only 6 MiB apart. A single
Pro allocation spans 16.25 MiB. Do not reuse those slot addresses.

### Pro12,1 paired private surfaces and GPU addresses

Scope on the Broadwell family branch is six simultaneous private memory
leases, two disjoint software GPU reservations and reversible translation
planning. Keep the existing observer, inherited framebuffer and its aliases,
SSD pins, Wi-Fi fence and USB service schedule. A successful software loan
does not exclude firmware, engines or peer requesters. The native observer
may exercise the plan in a RAM copy only. It has no hardware writer.

The existing opt-in `--pro121-private` diagnostic now checks two complete
surfaces. Each has 4,000 image pages, 128 fetch-tail pages and 32 alignment
pages. Hold all six bands simultaneously, check four complete table walks
for conflicting mappings and drift, and verify each CPU alias, WB cache
policy, PMM owner, image pattern and padding. Keep all allocations on
uncertain evidence.

With the inherited 8,704-page fence protected, acquire the CPU0 boot gate,
two address reservations and two child loans. Use half-open GPU page ranges
[65536, 69696) and [69760, 73920), separated by 64 pages. Both exclude
the aperture and final guard. The registry only excludes cooperating OS
clients. The inherited entries still alias live display memory. Model the
two replacements in ordinary RAM, verify every entry against the held
physical bands, restore in reverse order and compare all 8,320 words with
the saved baseline before returning the loans and allocations. Never
dereference the inherited backing or publish the modeled words to hardware.

Run `make test-pro121-private test-pro121-mapping test-intel-display-backing`
for the paired RAM model, the separate single-page model and the observer.
After a native return run `python3 tools/intel_display_capture.py --pro121
--release RELEASE --require-pair --log SESSION/boot.log`. The decoder rejects
an older one-surface receipt. No model result supplies a wake lease, requester
drain, firmware exclusion, visibility or TLB retirement proof. Live binding,
scanout and flipping remain blocked on those separate requirements.

The first paired run (a7513ed212229470, session 000662c54a63ea2a-00)
stopped in phase 3. All six CPU fills verified and the four GGTT walks
found no hits or drift. The second checkpoint incremented the completed
scan count to two, but the rehearsal still required one. It could never
start. No entries were modeled, no allocations were released before reset
and the GT audit was skipped. SSD pins and the Wi-Fi fence verified.

The retry requires two completed scans. The host fixture and native path
now use the same checkpoint completion routine through fill, rehearsal
and return. Require both scan-end records, including CPU alias checks,
phase 3 after the first checkpoint and phase 6 after the second. Keep the
earlier one-surface decoder independent.

### Paired RAM rehearsal on 976df2dee4274910

Session 000662c570b76662-00 on 861704ddbf passed both checkpoint
transitions. Four full 1,048,576-entry GGTT walks found no drift and no
references to the six private bands. Both images passed CPU verification
(8,192,000 pixels). The software reservations covered 4,160 pages each
starting at 65,536 and 69,760. All 8,320 shadow entries were checked and
restored, the loans retired and all six allocations returned. SSD buffer
pins and the BCM43602 fence verified. The four saved logs repeat one
startup observation.

The inherited display fence still reported reason 6 with auxiliary mask 4
and PSR status 0x04000000. The shared aliases still resolve to the first
active tile. The passive GT check retired all six views without observing
engine queues or proving firmware exclusion. No GPU translation or plane
was written. Hardware takeover and page flipping remain unqualified.

### Pro12,1 wake and queue qualification boundary

This follow-up to release `976df2dee4274910` changes host tools only.
It uses the shared [Broadwell wake protocol](../intel-gt-access.md)
and census at the existing branch pins. No new app, port, USB timing,
AHCI, BCM43602 or native kernel dependencies are required.

The captured Pro DSDT (SHA256
`b98865fbfe9b5212d039f43ec94878946b9bc62022a120faf84f71054c5d57ce`)
has these graphics paths in an independent iasl disassembly.

* IGDP starts at PCI offset 0x40. GSSE and GSES occupy bits 0 and 15
  of SWSCI at 0xe8. ASLS is at 0xfc. IGDM uses GNVS.ASLB at offset
  0x130 as its 8 KiB mailbox base. Equality to the PCI pointer must be
  established separately for a given boot. Never reuse an old NVS address.
* GPE `_L66` dispatches IGPU.GSCI when GSSE is set and GNVS.GSMI
  (byte 0x172) is clear. GSCI can call GBDA or SBCB. Both the handler's
  fallback and the GSCI completion path clear GSSE and SCIE. A quiet
  follow-up sample can therefore miss activity. A Linux GPE count alone
  cannot identify the branch taken.
* AINT can set ASLC and signal ASLE. The lid path can change CLID.
  No AML method was invoked for this inspection. The eight captured SSDTs
  were disassembled individually after joint namespace conflicts. No
  direct IGPU reference appeared in those listings. This leaves indirect
  paths, dynamically loaded tables and SMM unresolved.

The interactive Pro observer does not meet the Air's dedicated cooperative
EFI recipe. Keep the native grant zero. A separate early image would need
to establish the pinned EFI handoff, sole CPU and display client, no AML,
SCI dispatch, competing drivers or runtime firmware calls during the lease,
and current endpoint, alias, cache, mailbox and requester checks. Even that
contract assumes cooperative SMM. Do not infer it from samples or use it
as proof of exclusive GPU memory ownership. The required first store clears
all requesters, so a speculative wake to check who owns them is unsafe.

Run `make test-pro121-wake` for a synthetic transaction through the shared
wake, CPU exclusion and engine census code. It checks refusal with a missing
grant or a foreign requester, request/ACK/C0, ten guarded groups across five
engines, changing queue state, release and retained exclusion on guard loss.
No native queue data comes from this test.

For an independent Ubuntu reference run `sudo python3 -I tools/pro121_i915.py`
on the matching machine. It opens the [i915 user wake file](https://github.com/torvalds/linux/blob/v7.0/drivers/gpu/drm/i915/i915_debugfs.c)
once, samples [request and RC status](https://github.com/torvalds/linux/blob/v7.0/drivers/gpu/drm/i915/gt/intel_gt_pm_debugfs.c)
around two [engine dumps](https://github.com/torvalds/linux/blob/v7.0/drivers/gpu/drm/i915/gt/intel_engine_cs.c)
and checks user reference retirement. It emits selected words only. Linux
masks ring pointers and can have active clients. No direct ACK or thread
register is sampled. A zero user reference count does not guarantee hardware
sleep. These results cannot authorize native wake, GGTT changes or flips.

### Dedicated cooperative EFI wake and engine trial

The Linux reference on this Pro showed request 0x10001 in three held
samples, user references 0/1/1/1/0, and two identical five-engine dumps
over 1.15 ms. No reset or pending indicator appeared. GPE 0x66 stayed at
two and SWSCI at 0x8000. Linux already owned the GPU during this capture.

The separate `build/pro121-wake/srvros.elf` adds one EFI type request and
one early adapter to the Pro observer. Stage only with `--pro121-wake
--desktop-volume 8adf57e0`. The normal probe has no writer. The exact
cooperative-efi recipe opts into the [shared boot assumption](../intel-gt-access.md#opt-in-cooperative-efi-wake-contract)
for one transaction. It assumes that EFI has relinquished GT requesters
and SMM will leave them alone. Opaque reentry is still possible. The
immutable observer claim alone supplies no requester authority.

Run after PCI identity, BCM43602 fencing, SSD pins, four GGTT walks,
private RAM retirement and passive firmware checks, before USB, audio and
desktop clients start. CPU0 holds display exclusion with interrupts masked.
There is no AML dispatch, EFI runtime call, submission, reset, reader
retirement or panel change in the transaction. Keep both AHCI engines
running and preserve the inventory-only WLAN recipe and existing USB timing.

Nine temporary CPU views cover one WB OpRegion page and eight UC register
pages. Only the request page permits stores. The shared protocol initializes
all requester bits after fresh quiet checks, requests bit zero, waits for ACK
and C0, then guards each of ten six-register groups before and after reading.
It clears its bit and waits for ACK retirement even on incomplete samples
while the lease remains valid. Uncertain ownership or teardown stops startup
with the exclusion retained. Never retry automatically. No GPU PTE is written.

Run `make test-pro121-wake` for the synthetic adapter and shared protocol.
For the attended return use `tools/intel_display_capture.py --pro121
--release RELEASE --require-wake --log BOOT_LOG`. Require phase 8, three stores,
both request and ACK retired, all nine views removed, two complete passes
and independently recomputed stability, enabled and pending masks. The
earlier pro121-gt zero-write line covers the passive preflight only.
A clean release still grants no GPU memory or display ownership.

### Native wake return for 3fd97f3eb7313334

Two sessions from source 25a82dbba completed the bounded cooperative
wake transaction. Session 000662c5f05521de-00 took 22,814 microseconds
and 000662c62397cfc0-00 took 22,687. Each recorded three stores, three
polls, request 0xffff0000 (low 16 clear), ACK zero, nine retired CPU
views and zero GPU mapping writes. All five engines returned identical
words on both passes. Tail, head, start, control and high status were
zero and low status was one. Both indicator masks were zero. These
observations cannot prove DMA retirement or future firmware exclusion.

The original logs contain a conflicting passive diagnostic, view 2 and
refusal 4. The wake adapter reused the page validator, which set step 4
before a successful physical walk and left it behind on success. Only
the passive mapping wrapper cleared that field. The strict combined
parser correctly rejects that inconsistency. The wake records passed
direct verification on all eight original files. For separate prerequisite
checks the local return script reconstructed only the passive refusal
field in memory after checking both completed firmware observations and
wake release. The second exit ring had lost its initial command line.
Its controller and wake interval matched the same boot log byte for byte.
The source now clears the step on success and snapshots the passive
result before wake. This reporting fix has host coverage only.

Both boots kept the two SSD pages pinned and the AHCI list and receive
engines running. BCM43602 remained fenced with live requests disabled.
Keep hardware mappings and flips blocked pending ownership and retirement.

### Reader retirement and translation preflight

This revision extends only the dedicated Pro cooperative EFI wake
image. The same three writes target the wake register. Five additional
supervisor NX read-only CPU views cover display pipes A, B and C,
the per-engine translation request page and the System Agent flush
register page. All fourteen views must retire. Do not use this recipe
to change a plane, take an HDA lease, stop an engine or edit the GGTT.
The SSD pins, BCM43602 fence and existing USB timing remain required.

Under a single wake lifetime, bracket the shared [completion
census](../intel-completion-prerequisites.md) with two display passes.
Compare thirteen primary, cursor and sprite words per pipe including
programmed and live surfaces. Recheck the GPU capability ID and sample
its pending bit and the System Agent register each pass. The display
comparison borrows the shared register list only. The Air reader
provider requires a pinned HDA owner which the Pro does not have.
Report changed words, address mismatches, active readers and pending
requests independently. A non-posted status bit cannot drain posted
traffic or exclude later readers.

Both completion samples read six queue words, saved flip waits and
the five translation controls plus six render/blitter context words.
Require stable data and compare the queue words to the earlier census.
Record both sets of control values. The release check still runs on
an incomplete census while the wake lease remains valid.

[Per-engine invalidation](../intel-bdw-tlb-protocol.md) requires evidence
that each pipeline was flushed and cleared of memory accesses before
requesting a translation flush. [System Agent invalidation](../intel-ggtt-invalidation.md)
has no completion bit. Two zero reads provide only a baseline. The
existing writers admit device 1626, and the per-engine provider also
limits backing to 1536 pages below 4 GiB. The Pro is 162b with 4160
pages per surface above 4 GiB. No Air writer is selected or widened.

Build and stage with the same dedicated wake target and option. Use
`tools/intel_display_capture.py --log BOOT_LOG --pro121 --release RELEASE
--require-retirement` on return. Require the complete two-pass records,
92 completion reads, no queue drift, and a verified wake release.
The original nine-view wake logs cannot satisfy this check. All eight
obligations remain open even if both passes look idle. Hardware mapping
requires independent evidence for retirement, ownership and ordering.

### Native reader and translation preflight return

Release `3f25183757be0e3c` from `6603eee2c`, session
`000662c7168b5b5b-00`, passed the observation checks. Boot, both periodic
logs and the exit log passed the strict retirement parser unchanged and
carried the same startup result. They represent one boot. The passive
firmware report now records view 2 and refusal 0.

The 53,388 µs wake lease closed with three stores, low request bits and
ACK clear and all fourteen CPU views removed. The 92-read completion
census took 21,764 µs. Neither pass showed engine enablement, queue drift,
saved flip waits or pending translation requests. Render and blitter parser
idle bits were set. The GPU transaction-pending bit was clear and both
System Agent reads were zero. The primary on pipe A remained active.
No cursor or sprite was enabled. Programmed and live addresses matched
and the sampled plane words were stable.

These observations leave all eight completion obligations open. No
pipeline flush, engine invalidation, System Agent trigger, hardware mapping
or flip occurred. The active reader and shared first display tile remain
protected. The next ownership work must account for the live scanout and
independently establish pipeline and memory retirement before any
per-engine request.

Both AHCI samples had command-list and FIS reception running, both
reservations held, and the Wi-Fi command stayed at 2 with live requests
disabled. All four new USB files matched their collected hashes.
Only filesystem metadata changed among the 194 previous files.

### Bounded pipeline procedure and traffic baseline

This follow-up to `3f25183757be0e3c` has separate host and machine
parts. It reuses the shared Broadwell traffic checks, completion register
list and existing cooperative EFI wake lifetime. No changes to the Air
admission rules, normal desktop, USB timing, AHCI state, BCM43602 fence
or submodule pins are required.

#### Synthetic procedure

Run `make test-pro121-pipeline`. The hosted specification
`kernel/diagnostics/pro121_pipeline.h` cannot be built into a freestanding
kernel. Its callbacks model a future independent owner of firmware,
peer DMA, display proxies, submissions and the full original scanout
including the fetch tail. The native Pro has no such provider. A provider
must preserve these holds even across short gaps between samples.

1. Bind a single epoch and check the original Pipe A source, control,
   stride, queued address, offset and live address from the Pro capture.
   Check that the arbiter, five engines and WiDi are open. Apply a single
   10 ms model budget from admission through reopening, with at most 256
   polls per transition. Require bounded callbacks and clock progress.
   At every guard check, preserve the exact five empty queue signatures,
   the firmware reservation serial, GGTT pages [16111, 16127) and stolen
   pages [16112, 16128). Only the blitter may be enabled. Keep submissions
   frozen for both entry states through reopening. Sample a clean retirement
   generation before taking the ticket.
2. Acquire one traffic ticket. Require fresh closure of requests and
   replies, five flush acknowledgements, WiDi closure and quiet media
   queues. Require independent peer destination completion and a subsequent
   low then rising L3 acknowledgement under the same ticket.
   Wait for independent pipeline and memory completion from all five
   engines. The synthetic provider must report a newer generation bound
   to the original epoch and active ticket. Once observed, that generation
   must remain fixed. Each mask may only gain bits and memory completion
   requires the corresponding pipeline bit. Reject stale, foreign or
   regressing evidence. Verify the eight bank policies with both slices
   powered and restore the selector.
3. Revalidate the blocked state, Pipe A and independent memory retirement
   at each request. Check all five [translation controls](../intel-bdw-tlb-protocol.md)
   before issuing any request. Model a single request per engine and
   require fresh self-clear before the next engine. Order the separate
   [System Agent trigger](../intel-ggtt-invalidation.md) with a posting read.
   Zero there is never an acknowledgement. No page-table operation exists
   in this procedure.
4. Return the ticket once and verify full reopening and the original
   display. Faults after a possible block retain the transaction for
   diagnosis without retry. Even a successful simulated return grants no
   mapping authority. The model does not establish that the Pro can
   perform those transitions within the budget or invalidate under a hold.

#### Attended machine observation

The dedicated wake image adds two read-only UC CPU views (BAR0 offsets
0x8000 and 0x9000). It reads 23 words before and after the existing
completion census. Capture GAM requests/replies and reset flow at both
ends, engine and WiDi GO, L3, media queues, GAM idle, fuse and slice
power, global reset and prepare signals. The two samples may differ.
They have no ownership semantics. The only three stores remain the
previously qualified wake sequence. No L3 steering, traffic block, reset,
translation or GPU mapping write is enabled.

Use the same wake target and staging recipe. On return require all 16
temporary views removed, a clean wake release, complete reader and
completion records and both packets with
`tools/intel_display_capture.py --pro121 --release RELEASE --require-traffic --log BOOT_LOG`.
Review the raw values even when the verifier accepts their structure.

### One-shot GPU observation

Build the separate `build/pro121-auto/srvros.elf` and
`build/pro121-auto/initramfs.tar` targets and stage with
`tools/hardware_boot.py stage --desktop-volume 8adf57e0 --pro121-auto`.
This keeps the cooperative EFI wake and traffic observation recipe. It adds
no mapping writes, pipeline commands, USB timing changes or storage takeover.
The exact command line selects the automatic kernel and dedicated desktop.

Help opens without input. The first painted Help window starts a 15 second
dwell. A missing window after 30 seconds requests a failed exit. A 60 second
loop deadline bounds normal desktop progress. Neither deadline recovers a
hung kernel. Check the saved exit log with `pro121_cycle.verify_exit` and
validate the GPU records separately with `intel_display_capture.py`.
An orderly reboot requires successful log save, workspace unmount and
cleanup checks. A failed desktop can return with failure logs.

Use `pro121_cycle.arm_and_reboot` only after exact-stage VM validation,
recovery verification, workspace checks and confirmation that Ubuntu is
the generated default. It requests the current entry once, verifies GRUB
readback and clears its request on reboot failure. Leave the workspace and
power attached. Collect the matching session in Ubuntu before any retry.

The first native automatic trial (`e8f76a6cf730f6c8`) saved three matching
snapshots. Both 23-word traffic samples agreed, with no reset overlap,
no outstanding media requests and both slices powered. Wake was released.
No traffic hold, reader retirement, invalidation or mapping was attempted.
The desktop requested exit after 15.004 seconds and returned status zero.
Automatic return was blocked because the ownership audit had consumed the
early GPU guard. The exit check now requires a completed ownership audit
with full USB and audio DMA page accounting. It rechecks the SSD buffer
pins and Wi-Fi PCI fence at desktop exit and after unmount. It cannot
authorize early GPU operations. The operator confirmed automatic return on the corrected release below.

### Pro12,1 engine idle messages

On release `38dbd12e9f0c8ab0` the exit guard and cleanup checks passed,
the operator confirmed an unattended return to Ubuntu, and the one-shot
selection cleared. The USB exit snapshot ends before the reset.

All three logs from each release agree. Each column below gives the two
observations around the read-only completion audit. The copies in the
logs describe one pair per boot. All values are hexadecimal.

| MMIO | Engine | e8f76a6cf730f6c8 | 38dbd12e9f0c8ab0 |
|---|---|---|---|
| 8000 | Render CS | c0001f → c0001f | c0001f → c00010 |
| 8004 | Media VCS0 | 1f → 1f | 1f → 10 |
| 8008 | Media VCS1 | 10 → 10 | 1f → 10 |
| 800c | Blitter BCS | 1f → 1f | 1f → 10 |
| 8010 | VEBox VECS | 1f → 1f | 1f → 10 |

[Intel Broadwell PRM 2c, printed pages 805–814](https://cdrdv2-public.intel.com/690789/intel-gfx-prm-osrc-bdw-vol-02c-commandreference-registers.pdf#page=847)
defines the low four bits of MSG_IDLE. In the second boot every engine
reported idle then busy. GT C6 permission and primary clock gating
permission cleared. Secondary gating permission applies only to render.
These permissions do not measure actual clocks or power residency.
GO acknowledgement stayed set and flush/block acknowledgement stayed
clear. The other 18 packet words were unchanged.

The sampled queues showed no drift. The sequential reads cannot establish
simultaneity, identify the source of activity or exclude work between
samples. In particular VCS1 reported busy even in the stable first boot.
Keep raw stability strict. The decoder's `idle_message_only` classification
describes which bits changed and gives no permission to modify mappings.
No reader retirement, traffic hold or invalidation was demonstrated.

To distinguish time-dependent changes from changes associated with the
audit, compare repeated time-stamped idle reads across a matched quiet
interval and the completion audit under the same bounded wake budget.
Keep the wake release and DMA exit checks independent of the result.

### Time-matched MSG_IDLE observations

The automatic image records three sets of five sequential reads during
the completion census, just before the first engine group and after the
context reads of each pass. Each set has start and end timestamps in
microseconds relative to the existing wake lease. After the second
traffic packet, the same lease covers a second series at the measured
offsets. This quiet interval omits the completion census. Wake, device,
firmware and mapping guards remain active. Output is deferred until
after the release attempt.

The audit span must fit 40 ms. The quiet interval can start only within
150 ms of wake, with a spin cap, a 200 ms sampling deadline and the
existing 300 ms total wake limit. No extra wake request is issued.
Use `tools/intel_display_capture.py --pro121 --require-timeline --release RELEASE --log LOG`.
The strict comparison requires all six sets, a verified release and
quiet sample starts no more than 1 ms late relative to the first point
in each series. Inspect `engine_timeline` for actual offsets, individual
engine states and changes between adjacent samples. The two windows are
ordered, so elapsed time, sampling activity and firmware remain possible
confounders. Neither outcome grants permission to modify GPU mappings.

#### Native comparison on release `6cc56615c9cde7c5`

All three saved snapshots contain the same six observations from one
boot. Times are relative to the first sample of each window. The quiet
samples were 846 and 805 microseconds late, within the 1 ms tolerance.

| Window | Elapsed ms | Engines reporting busy |
|---|---:|---|
| Audit | 0 | VCS1 |
| Audit | 8.770 | All five |
| Audit | 19.211 | All five |
| Quiet | 0 | None |
| Quiet | 9.616 | Render, VCS1, blitter |
| Quiet | 20.016 | VCS1 |

All changes within the windows were confined to the low four bits of
MSG_IDLE. GO stayed acknowledged and flush/block stayed clear. Render
and blitter returned to idle by the last quiet sample. The two outer
traffic packets differed only for render, so comparing endpoints alone
missed intermediate changes. The completion reads were absent during
the quiet changes. Sampling, wake guards and elapsed time remain common
factors. The ordered windows started in different states and cannot
establish a causal effect of the audit.

The wake lease closed after 78.425 ms. All 16 temporary CPU views were
removed, SSD buffer reservations held and Wi-Fi remained fenced at the
recorded checks. No mapping, invalidation or retirement grant followed.

### Wake and safety check comparison

The automatic diagnostic takes its first five MSG_IDLE readings after
the wake acknowledgement and thread check, before the queue census.
A second series follows the existing audit and quiet interval. Both
series use the same wake lease and preserve the release deadline.

Each series starts with a baseline followed by four 2.5 ms slots.
Every slot ends with the same full access check before reading the five
registers. Extra checks run at the start of the slot. The sampler waits
out the remaining time using the existing bounded clock loop.

| Series | Extra checks in successive slots |
|---|---|
| After wake | 2, 0, 0, 2 |
| After quiet interval | 0, 2, 2, 0 |

Collect with `tools/intel_display_capture.py --pro121 --release RELEASE --require-guards --log LOG`.
The guard comparison checks the initial delay and spread of actual gaps
against 1 ms and requires the extra checks to fit their slots. Inspect
the recorded timing without the strict flag if either limit is missed.
Compare per-engine busy indications and transitions in both orders.
The first read already includes the checks required to confirm wake.
This experiment measures sensitivity to additional checks. It cannot
separate wake from mandatory checks or establish exclusive ownership.
No change to the number of wake writes, mapping permission or retirement
policy is part of this trial.

#### Native wake comparison on release `018a748f0d07295e`

All three logs captured the same ten observations from one boot. The
first sample began in the same recorded microsecond as verified wake,
2.093 ms into the lease. All five engines reported busy before the queue
census. By 12.036 ms all five reported idle. The gaps between sample sets
ranged from 3.305 to 3.341 ms. Each pair of extra checks fit the slot.

| Series | Baseline busy | Busy counts after successive slots | Extra checks per slot |
|---|---:|---|---|
| Early | 5 | 5, 1, 0, 0 | 2, 0, 0, 2 |
| Late | 0 | 5, 1, 1, 5 | 0, 2, 2, 0 |

Nine engine indications changed from idle to busy across the usual
intervals. All occurred in the late series. None did so across the
extra-check intervals. These are differences between samples. Transient
changes between reads remain unobserved. Every interval included the
mandatory checks. The readings cannot isolate wake from its prerequisites
or show that extra checks suppress activity.

Both queue samples showed all five rings disabled and no pending work.
The blitter ring at base `0x22000` had zero start and control, whereas
the three previous traffic trials showed it enabled with no pending work.
The census followed the early series, leaving the initial ring state
unknown. A follow-up should compare the ring before and after that series
under the same wake guard. Wake released after 107.148 ms with all 16
temporary views removed. No pipeline retirement or mapping grant followed.

### Blitter queue at wake and guard boundaries

The automatic image reads the six existing BCS queue registers on the
read-only page at offset `0x22000`. It records tail, head, ring start,
control and both execution list status words. The ring address is never
dereferenced. Each group has begin and end times relative to wake.

| Point | Observation |
|---|---|
| 0 | After verified wake, before the first MSG_IDLE reading |
| 1 | After the early guard sequence and its final check |
| 2 and 3 | Actual BCS samples from the two queue census passes |
| 4 | After the late guard sequence, before wake release |

The first, second and last observations add 18 register reads. The two
census points reuse the original reads and must match the queue records.
All output is deferred until after the release attempt. An invalid word
or time prevents a complete result. The verified wake and cleanup gates
remain in force.

Use `tools/intel_display_capture.py --pro121 --release RELEASE --require-blitter --log LOG`.
Inspect `blitter_sequence` for the enabled bit, pending indications and
the fields that changed between consecutive samples. A change brackets
a time interval. It does not identify the writer. Equal endpoints can
miss transient activity. Even an empty disabled queue gives no authority
to retire GPU readers or modify mappings.

#### Native blitter observations on release `55a8856be40f84fd`

All three saved logs agreed. The first BCS read began in the same
recorded microsecond as verified wake. Relative to that point the five
groups started at 0, 14.101, 22.862, 31.621 and 103.407 ms. Each had
zero head, tail, start and control, with execution list status low 1
and high 0. The queue was already disabled before the early checks.
No pending work was indicated in any group.

The separate MSG_IDLE_BCS indication alternated between busy and idle
during both check sequences. A busy indication alone cannot establish
a ring submission. Across eight saved boots with queue records, the
two census passes agreed within every boot. Three boots showed the
blitter enabled and five showed it disabled. Only this release sampled
at wake. The data cannot locate a transition before verified wake,
exclude changes between reads or establish pipeline retirement.

Wake released after 107.103 ms with all 16 temporary views removed.
SSD reservations and the Wi-Fi fence held at the recorded checks.

### Comparing inherited graphics state across boots

Run `python3 tools/pro121_inheritance.py BOOT_LOG_1 BOOT_LOG_2` with one
original boot snapshot per session. The comparison requires successful
Pro session checks and a stable, released wake census. It ignores the
moving scanline, frame count and sample durations in the pre-wake
configuration comparison. It keeps the first available BCS observation
separate from the census. Run `PYTHONPATH=tools python3 -m unittest
test_pro121_inheritance` to exercise the range and comparison checks.

Six independent sessions through `55a8856be40f84fd` passed the full
comparison. The two older `3fd97f3eb7313334` boots remain excluded because
their passive view and refusal records conflict. The six accepted boots
agreed on GPU identity, display layout, panel status, translation and
fence summaries, GT request and acknowledgement, and observed OpRegion
fields. All reported major version 2, mailbox mask 31, six zero sampled
readiness and command fields, and SWSCI low bits 0x8000. These are
selected observations, not a complete firmware trace. Of the five
automatic launches, all five preceding Ubuntu journals reached the reboot
target with Apple EFI 1.1, BIOS 186.0.0.0.0 and kernel 7.0.0-48-generic.

Only BCS differed among the five queues. Three accepted boots had zero
start and control, and three had start 0x03eef000 and control 0xf001.
The [Broadwell register reference, printed pp. 1345–1347 and 1352](https://cdrdv2-public.intel.com/690789/intel-gfx-prm-osrc-bdw-vol-02c-commandreference-registers.pdf#page=1387)
defines the length in bits 20–12 as pages minus one. The enabled ring
therefore occupies GGTT pages [16111, 16127), the final 16 pages of the
observed run [8704, 16127). It does not intersect the shorter candidate
[8704, 12864). Treat the ring range as potentially firmware-owned across
boots. A disabled queue does not release that memory.

Both states occurred after Ubuntu reboot requests. The three enabled
images sampled the queues before the extra guard series was introduced.
Only the latest image measured BCS immediately after wake. These records
cannot distinguish boot variation from changes in diagnostic order.
Repeat the identical installed image before attributing the difference
to firmware or extending the hardware procedure.

#### Same-image repeat of `55a8856be40f84fd`

The repeat used the same installed EFI payload, kernel, boot options and
initramfs. Both preceding Ubuntu journals reached the reboot target and
reported the same EFI, BIOS, kernel and i915 device. Both verified boot
logs agreed on all pre-wake fields compared by `pro121_inheritance.py`.

| Session | First BCS read after verified wake | START | CTL | Five samples |
|---|---:|---:|---:|---|
| `000662c867ac874d-00` | 0 µs | 0 | 0 | Disabled throughout sampling |
| `000662cafb51a5c9-00` | 1 µs | 0x03eef000 | 0xf001 | Enabled throughout sampling |

Both series showed zero head and tail, low status 1 and high status 0.
The other four queues and the completion context samples matched.
The reported wake thread word also varied (0xc0030000 versus 0x40030000).
Earlier disabled boots also recorded 0x40030000, so this value cannot
classify the queue. Both releases of wake succeeded without mapping writes.

This reproduces the variation without changing builds. It was present
before the early safety-check sequence. The observations do not isolate
firmware, the earlier boot path or the mandatory wake handshake. Protect
GGTT pages [16111, 16127) in both states. Neither reading proves reader
retirement. The repeat added one enabled census to the six accepted
sessions above.

### State-aware Pro queue initialization

The automatic image imports the firmware blitter interval [16111, 16127)
into the shared scanout registry before the private framebuffer rehearsal.
This static firmware reservation is never lent and lasts until reboot.
Both watched checkpoints validate the 16 translated pages against the
saved GGTT baseline. The existing four scans already require stable,
unique translations throughout the contiguous stolen run. The expected
backing is [16112, 16128) relative to the stolen base. The observer
never accesses the buffer contents. Missing protection prevents wake.

After wake release, compare all five BCS observations, both queue
censuses and both completion passes. Check the display readers, other
queues, wait flags, pending transactions, parser status and reservation
before reporting the initialization result.

| State | Required BCS words | Action |
|---|---|---|
| 1 | START and CTL zero | Keep the ring disabled and reserved |
| 2 | START 0x03eef000, CTL 0xf001 | Preserve the enabled firmware queue and reservation |
| 0 | Unrecognized, changing or incomplete evidence | Block further initialization and retain protection |

Both accepted states require zero head and tail and execution status
low 1, high 0. A disabled queue with a stale start address also fails.
This observer never shuts down the ring, submits work, modifies GPU
mappings, retires readers or enables flips. The registry excludes
competing SrvrOS claims. Firmware exclusion remains unproven.

Use `tools/intel_display_capture.py --pro121 --release RELEASE --require-init --log LOG`.
Check for a protected range and verified backing with zero writes,
retirement and grant. A missing record is not an accepted initialization.
Run `make test-pro121-wake test-pro121-private test-scanout-space` for
the adapter, backing corruption, interval conflict and RAM model cases.

#### Native disabled-queue result on `4f863d030184a82a`

All three snapshots of session `000662cb3b0989f6-00` agreed. The five
BCS samples had zero head, tail, start and control and execution list
status 1 and 0. Initialization selected state 1. The firmware reservation
was held over all 16 GGTT pages [16111, 16127) and the backing checks
passed. The wake lease closed after 107.280 ms and all 16 temporary
CPU views were removed. No ring or GPU mapping writes, translation
invalidation or pipeline retirement occurred. The SSD pins and Wi-Fi
fence held. This boot exercised only the disabled path.

Two more boots of the same release (sessions `000662cb4ff56ed4-00` and
`000662cb8131693c-00`) also reported state 1. All 15 BCS observations
across the three boots were disabled. Earlier enabled captures predate
the reservation check. At this point state 2 remained unverified. Native retirement also
requires independent ownership and completion evidence. The hosted tests exercise both states, including
completion on poll 256, without supplying any native authorization.

#### Power-on comparison on `4f863d030184a82a`

The launching Ubuntu journals reached `reboot.target` for the three
runs above and `poweroff.target` for session `000662cbc98dd261-00`.
All three snapshots of the power-on run agreed. The five blitter samples
remained disabled, the 64 KiB reservation and backing checks passed,
and wake was released after 107.006 ms. The recorded pre-wake configuration
and engine queues matched all three warm runs. Earlier release
`55a8856be40f84fd` produced both queue states after warm restarts.
Startup type alone cannot explain the variation. The one-shot comparison
ended without an enabled sample under the current protection policy.
Native retirement and mapping remain blocked.

#### Ubuntu activity before the automatic launches

Match each launch.json boot ID to its Ubuntu journal and the one new
boot.log in that launch's collection. Across ten automatic launches
through the power-on comparison, four subsequent SrvrOS censuses had
BCS enabled and six had it disabled. The first enabled sample on
`e8f76a6cf730f6c8` is usable for early queue observation only. Its
later desktop cleanup failed. Only the last four launches included the
firmware reservation proof, all with BCS disabled.

All ten Ubuntu kernels were 7.0.0-48-generic. The same eight i915-related
kernel messages appeared in each journal. No logged GPU hang, reset or
suspend entry explained the split. Ubuntu uptime overlapped, as did
the time from GNOME Shell stopping to the reboot or poweroff target
(2.48–2.73 seconds overall). The journals lack per-engine shutdown counters.

One exploratory difference occurred at Ubuntu startup. Compare kernel
`_SOURCE_MONOTONIC_TIMESTAMP` for the display audio component binding
at 00:03.0 with the i915 primary fbcon message. Audio bound first in
three of four enabled and zero of six disabled observations. On
`55a8856be40f84fd` audio bound 254.636 ms after fbcon before the disabled
run and 0.986 ms before fbcon before the enabled run. An enabled run
on `6cc56615c9cde7c5` had audio bind 14.966 ms after fbcon. The ordering
is neither a prerequisite nor proof of the inherited queue state.
The sample spans different images and does not establish causation.

Run `python3 -I tools/pro121_clients.py` as the Ubuntu desktop user for
a five-second observation of readable i915 client counters. The tool
reads procfs and sysfs without opening a DRM device or requesting wake.
Match by client ID, count shared clients once, and exclude disappearing,
new or regressing counters. Two observations after the power-on trial
each matched nine clients with render activity and zero copy time delta.
Some descriptors were inaccessible. This excludes other users and
kernel work and cannot measure later shutdown or firmware activity.
Keep any future pre-launch capture paired with its Ubuntu boot ID.
Neither journal order nor client counters authorize native retirement.

For a paired launch, finish the release and workspace checks first.
Run the five-second sampler under the desktop UID before arming the
one-shot reboot. Store both snapshots, the Ubuntu boot ID, a monotonic
receipt timestamp, the release and the pre-launch workspace inventory
digest together. Use `pro121_clients.verify_sample` at capture and replay.
It requires comparable clients, a window of at least five seconds and
a receipt within two seconds of the final sample (15 seconds overall).

After return, use `pro121_clients.reboot_gap_ns` with the preceding
Ubuntu journal to verify the same boot reached the system reboot target
after the receipt. Record that unsampled interval alongside the one new
SrvrOS session, its three verified log digests and the protected queue
result. A valid pairing says nothing about GPU work during shutdown.

#### First paired warm return on `4f863d030184a82a`

Session `000662cc1d2e1fea-00` followed a 5.025 s Ubuntu sample with
11 matched i915 clients, 37.470 ms of aggregate render time and zero
copy time. Both snapshots reported active runtime status. Two processes
and 150 descriptor links were inaccessible in each snapshot. The reboot
target followed the sample receipt by 3.930 s. Display audio had bound
12.331 ms after fbcon at Ubuntu startup.

All three SrvrOS logs agreed. BCS was disabled at all five checkpoints,
matching the prior four boots of this image. The 64 KiB reservation and
backing checks passed. Wake was released after 106.945 ms. All temporary
views were removed, the SSD pins held and Wi-Fi stayed fenced. Desktop
exit and cleanup passed. This observation leaves the cause of the queue
state unresolved. This passive run exercised only state 1.

#### Controlled Ubuntu copy before a paired restart

The Ubuntu page comparison helper accepts `--measure-copy` as the
desktop user. This mode opens only the render node and skips the panel
queries and frame waits. It uses the same three private A/B/A copies
and byte comparisons. Each destination wait has a one-second timeout.
Read the fresh client's copy counter from its own fdinfo before submission
and again while the context is live, after verifying the data. Report success only after closing the
render node with positive measured copy time.

Run the helper with an eight-second outer timeout after the passive
sample. Save the binary digest, boot ID and monotonic invocation bounds.
Use `pro121_clients.verify_copy` before requesting a single reboot and
again on return. Compare the new queue evidence with the passive run
on the same image. The helper closes before shutdown, so its counter
cannot establish that any queue state survives Linux driver teardown.
Record earlier activity on the same Ubuntu boot separately. A rehearsal
on this unit verified three 4096-byte copies and measured 10,400 ns.

The first launch stopped before GRUB because the post-destroy counter
was zero despite verified copies. Reproduction showed one live reading
of 11,200 ns falling to zero immediately after destroy and returning to
11,200 ns after 10 ms. Other clients reported zero throughout. Even
a longer workload on one client sometimes reported zero.

For the follow-up use `--measure-series` with an eight-second process
timeout. Three warm-up copies use their own client. Five fresh clients
then each run the same three alternating copies. Each must start at zero,
verify all data, destroy its context and close. Sample live counters up
to 20 times at 5 ms intervals without submitting further work. Preserve
each reading including zeros. Require `verify_copy(..., series=True)`
to check the five readings sum to a positive total excluding warm-up.
Seven rehearsals passed including six after five-second gaps. Treat the
total only as evidence of activity. The byte comparisons establish copy
correctness. This Ubuntu boot also includes the earlier failed attempt
and rehearsals, so it cannot isolate the effect of the final copies.

#### First protected enabled queue on `4f863d030184a82a`

Session `000662cc604b9c03-00` verified state 2 on the same image that
preserved disabled BCS on five previous boots. The 11 visible Ubuntu
clients showed zero copy delta before the workload. The helper verified
15 private 4096-byte copies. Its five measured clients reported 12,320,
4,320, 16,240, 18,160 and 23,200 ns, totaling 74,240 ns excluding warm-up.
The Ubuntu reboot target followed helper exit by 3.790 s. Audio bound
232.457 ms after fbcon. Earlier rehearsals and the unsampled shutdown
interval prevent attributing the inherited state to the final copies.

All three logs agreed. Only BCS differed among the five queues and the
recorded pre-wake configuration matched. From 2,070 to 105,530 µs all
five BCS samples showed START 0x03eef000, CTL 0xf001, zero head and tail,
execution status 1 and 0, and no pending work. The firmware reservation
covered GGTT pages [16111, 16127) with verified stolen backing
[16112, 16128). Preserve all 64 KiB in either state.

Wake was released at 107.100 ms and all 16 temporary CPU views were
removed. Desktop exit and cleanup passed. The SSD remained running with
its buffers pinned and Wi-Fi fenced. Both inherited queue dispositions
are now physically verified. Firmware exclusion, exclusive submission
control and independent completion remain unproved. Native retirement,
translation invalidation and mapping writes remain blocked.

#### Submission exclusion work block

Starting at `92aecee7d` on the device branch, with upstream main inspected
at `ad5ab33b4`, reserve the shared Broadwell software blitter port for
the Pro observer before checking ring backing. Exercise competing claims
and independent firmware, proxy and peer holds in the hosted pipeline.
The next checkpoint is a linked diagnostic and host fault tests. Preserve
the installed release and keep native retirement and mapping blocked.

#### Broadwell software submission block

The Pro automatic diagnostic closes the shared BCS software port before
importing the firmware interval. It competes for the same atomic slot
as the standalone blitter submitter and the command mapping owner.
An existing owner or outstanding loan stops the observer before wake.
Once closed, the port stays unavailable until reset, even if the ring
import fails, the queue is disabled or the display lease ends. No caller
receives a releasable or lendable identity. The normal Air path does
not request this closure.

Use `tools/intel_display_capture.py --pro121 --require-port --release RELEASE --log LOG`
for this image. Require the software closure and the protected queue
record in each snapshot. Older logs can still verify initialization
with `--require-init` alone. The new receipt describes participating
SrvrOS BCS clients only. It leaves firmware, peer DMA and hardware
ownership unproved. It changes no GPU register or page table.

In the hosted pipeline, bind the reservation serial, owner epoch and
aligned address-space root to independent continuous holds on firmware,
display proxies, peer access and all five submission paths. Reject a
missing hold or partial engine mask before requesting traffic closure.
A changed generation after a possible side effect retains the transaction,
including during reopening. These synthetic holds have no native provider.
Quiet OpRegion fields cannot substitute for them. In particular, the
previously identified GPE handler can clear evidence between samples.

Host checkpoint on the Pro at this change: the separate diagnostic
linked with the seal and query symbols. The pipeline passed 173 cases.
The standalone submitter passed 2,519 cases in each of three build
configurations and rejected direct and borrowed submission after the
seal. Both archived queue states passed legacy replay and rejected
`--require-port` until a synthetic port line was supplied. This is
parser coverage only. Release `4f863d030184a82a` predates this change.

#### Native software port closure on `3175fb57ea53b80f`

The exact image from `48e7e4f9a` passed the disposable Q35 rehearsal,
including refusal of foreign hardware, automatic desktop exit, log save,
clean workspace unmount and reset. Native session `000662ccb039c1db-00`
passed `--require-port` in the boot, periodic and exit logs. The observer
reported the software BCS port sealed. All five queue observations
were disabled with no pending work. The 64 KiB firmware reservation
and backing checks passed. The pre-wake configuration and all queues
matched the earlier passive run. Only BCS differed from the earlier
controlled copy run on `4f863d030184a82a`.

Wake released after 107.100 ms and all 16 temporary CPU views were
removed. SSD buffers stayed pinned, the controller remained running
and Wi-Fi stayed fenced. Desktop exit and cleanup passed. This boot
verified the software block in state 1 only. The earlier state 2 boot
predates the block. Firmware and peer exclusion remain unproved.
No pipeline retirement, translation invalidation or GPU mapping writes
occurred.

#### Controlled copy with software port closure on `3175fb57ea53b80f`

Session `000662cd0d269fdb-00` was inconclusive for enabled BCS. The
same Ubuntu helper as in `000662cc604b9c03-00` verified 15 private
4096-byte copies. Client counters reported 0, 18,080, 11,760, 4,240
and 8,400 ns, totaling 42,480 ns excluding warm-up. The reboot target
followed helper exit by 3.913 s. The earlier enabled trial used a
different SrvrOS image and included prior Ubuntu rehearsals. Verified
copy activity alone does not reliably reproduce enabled BCS.

All three logs confirmed the software port closure and protected 64 KiB
backing. All five BCS samples were disabled and empty. The recorded
pre-wake configuration and all queues matched the passive boot of this
image. Only BCS differed from the earlier enabled trial. Wake released
after 107.231 ms and all 16 temporary views were removed. The SSD stayed
running with buffers pinned, Wi-Fi stayed fenced, and desktop exit and
cleanup passed. No native retirement, invalidation or GPU mapping writes
occurred. State 2 with the software block remains unverified.

#### Firmware and peer exclusion audit

Replayed six sessions on `4f863d030184a82a` and two on
`3175fb57ea53b80f`. Only `000662cc604b9c03-00` inherited enabled BCS,
before the software seal existed. Both sealed boots inherited disabled
BCS. Keep native retirement blocked. Even a sealed state 2 receipt would
only verify the software path.

Run `python3 tools/pro121_exclusion.py --release 3175fb57ea53b80f COLLECTION/session-000662cd0d269fdb-00`
with the collected directory substituted for COLLECTION. The offline
report verifies the manifest hashes, cumulative snapshots, observer
sequence and desktop exit. Supply the older release explicitly for
historical comparisons. Each result describes one boot independently.

All eight boots had SWSCI low word 0x8000 and zero sampled DRDY, CSTS,
CEVT, SCIC, ARDY and ASLC. The Pro wake checks compare a subset of the
OpRegion and check GT wake requests and acknowledgement. The local
requester check concerns forcewake. It gives no PCI exclusion. Both
WiDi observations reported open on every boot.

The captured DSDT (SHA-256
`b98865fbfe9b5212d039f43ec94878946b9bc62022a120faf84f71054c5d57ce`)
contains a display audio path. GPE _L66 can dispatch IGPU.GSCI when
GSSE is set and GSMI clear. GEFC 6 selects SBCB. For GESF 0x15, PARM 1
sets PCI0.AUDE bit 5 and calls HDAU.ASTR, AINI and CXDC, which can
initialize the controller and issue codec commands. PARM 0 clears the
bit. Both cases notify PCI0 and the method clears GESF and PARM.
PARM at offset 0x204 is outside the six status fields. The early
observer parses ACPI tables without evaluating this handler. There is
no evidence it ran. Quiet samples cannot exclude intervening work or
SMM, and the GNVS ASLB to PCI ASLS correspondence remains unresolved.

The shared VT-d unit at 0xfed91000 reported GSTS 0x41000000 twice
before wake, with a root present and translation off. The graphics
unit at 0xfed90000 was outside this observation. PCI command samples
span driver initialization. Excluding graphics and fenced Wi-Fi,
23 functions had bus mastering enabled at both ends, including 11
PCI bridges. Enablement alone tells us nothing about active transfers.

* Of the other 12 functions, xHCI and speaker HDA showed no run bits
  and had unavailable pending status. HDA command changed from 0x006
  to 0x406, preserving bus mastering. SSD command list and FIS receive
  remained running with no issued or active commands sampled. The
  two pinned pages protect the inherited buffers from reallocation.
* Nine functions lacked engine samples, including camera and HDAU
  at 00:03.0 (command 0x006 both times). Speaker HDA at 00:1b.0
  cannot cover HDAU. Ubuntu identifies display audio as 8086:160c,
  subsystem 106b:013f. The Air proxy expects 106b:011b.

Next inspect Pro HDAU identity, firmware routing and mailbox coverage
around wake without taking over audio. Continuous firmware and display
audio exclusion, verified peer destination isolation and retirement
of earlier peer writes must be established independently. Matching
bookends cannot supply the live ownership required by
`intel_bdw_boot_drain.h`. Leave native retirement, invalidation and
mapping writes disabled.

#### Pro-only wake route trial

Scope limited to the dedicated Pro automatic observer and offline
exclusion replay. Reuse the existing read-only OpRegion view and
Pro PCI inventory. No sibling dependencies, shared driver changes,
new mappings, submission, retirement or ownership grants.

The three samples bracket GT access, with the middle sample after
the final BCS read and before release. The observer checks HDAU PCI
identity and subsystem, command and BAR assignment/change, host AUDE,
PCH ACPI control and PMCON, SMI enable/status under validated PMBASE
decode, GPU SWSCI and the six OpRegion status words. PARM is compared
privately with the first sample. Only its nonzero and change flags are
logged. DSLP is sampled at 0x208. No HDAU MMIO, commands, status
acknowledgements or AML evaluation. A failed first sample skips wake.
A later failure leaves the existing release path intact. Sampled SMI
status may be sticky and gives no attribution to a firmware handler.

Use `tools/pro121_exclusion.py --require-routes` with the release and
collected session to require all three samples and cross-check their
times with wake duration and the last BCS read. This measures changes
visible at the sample points. HDAU engine ownership, GNVS ASLB and
GSMI, intervening SMM work and peer isolation remain unresolved.
Synthetic tests exercise both queue states, mailbox activity, wrong
subsystem, invalid PMBASE and failed in-wake observation. Physical
acceptance pending.

#### Native route observation on `974d4c5add37310f`

Session `000662ce0fb61ebd-00` from `c8731bab8` passed the three-snapshot
check. Relative to wake start, the observer sampled at −312 to −301,
105799 to 105810 and 107835 to 107846 µs. Wake ended at 107556 µs.
All three samples agreed.

* HDAU 8086:160c subsystem 106b:013f had command 0x006, an assigned
  unchanged BAR and AUDE 0x31. Display audio and PCI bus mastering
  were enabled. Engine activity and exclusive ownership remain unknown.
* PCH ACPI control was 0x80, PMCON 0x12e4, SMI enable 0x33 and SMI
  status 0x100. That status was already present before wake. SWSCI
  was 0x8000 with GSSE clear. All six sampled mailbox status words,
  PARM and DSLP were zero. No transition was visible at the sample
  points. Intervening firmware work remains possible.

The software submission block held with BCS disabled and empty at all
five checkpoints. Enabled BCS under the block remains unverified.
Native retirement, invalidation and mapping writes stayed blocked.
All 16 temporary views were released. SSD buffers remained pinned,
the SSD engines remained running at both observations and Wi-Fi stayed
fenced. Desktop exit, cleanup, Ubuntu return and recovery hashes passed.

#### Display audio DMA inspection

Starting from `af13092a4` with integration baseline `81286f990` reviewed.
Add a separate Pro12,1 endpoint to the shared read-only Intel HDA
observer and call it only in the Pro automatic diagnostic after verified
wake release. Keep both Air profiles and all requester ownership paths
unchanged. No companion revision changes.

The Pro profile requires 00:03.0, 8086:160c revision 9, subsystem
106b:013f, PCI command 6, D0, AUDE 0x31 and BAR0 at 0xc1810000.
After all three route samples and removal of the GT mappings, the
observer checks cache attributes and existing aliases before mapping
one read-only, non-executable register page. Two bounded passes sample
CORB, RIRB, position buffer and up to eight stream descriptors. The
observer never follows the addresses, accesses codec data, enables
DMA, acknowledges events or resets the controller.

Replay with `python3 tools/pro121_exclusion.py --release RELEASE --require-hdau SESSION`.
The DMA mask uses bits 0, 1 and 2 for CORB, RIRB and position writes.
Each run bit corresponds to one stream. A nonzero base can survive a
stopped engine. Clear run bits cannot establish retirement of earlier
writes. The new observer supplies no ownership or retirement grant.
Physical validation pending.

#### Native display audio DMA observation on `3437356d7ffd311d`

Session `000662ce63a2b435-00` from `c75a0b750` passed all three log
checks. GT wake released after 107342 µs and all 16 views were removed.
The HDAU census began 548 µs after release. Two matching passes took
3910 µs total, with 58 reads and one temporary read-only page removed.

GCAP was 0x3001, GCTL 1 and INTCTL 0. CORB, RIRB and position buffer
bases and DMA enables were zero. All three output streams had control
0x040000 with RUN clear and zero CBL, LVI and BDL base. No inherited
buffer address was visible. The observer followed no addresses and
issued no writes. PCI command remained 6 across the three route
samples, with no sampled firmware change. PCI bus mastering remains
enabled. These observations cannot prove earlier transfers drained or
exclude firmware restarting the controller.

Eight other bus-master-enabled functions outside the PCI bridge list
still lack engine samples. Shared VT-d translation remained off.
All five BCS samples were disabled and empty with the software block
held. Enabled BCS under that block remains unverified. Native retirement,
invalidation and mapping writes remained blocked. SSD engines were
running at both samples, pins held, Wi-Fi stayed fenced and desktop
cleanup, Ubuntu return and recovery verification passed.

#### Remaining PCI requester audit

Pro-only automatic diagnostic based on `58e1d1027`, reviewed against
`origin/main` at `e4b6889e5`. Inspect conventional PCI configuration
for the eight functions without engine samples and the four bridges
on the camera and Thunderbolt paths. No changes to shared drivers,
PCI configuration, the GPU lease, device mappings or dependency pins.

Ubuntu sysfs showed no driver bound to the FaceTime camera at
02:00.0. Thunderbolt NHI 07:00.0 shared group 15 with 06:00.0.
Only domain0 and host router 0-0 were present. Domain security read
`user` and `iommu_dma_protection` read 0. These are Linux observations
only. Serial IO DMA 00:15.0 shared group 3 with SPI 00:15.4. All eight
channels reported in_use, bytes_transferred and memcpy_count as zero.
Other targets are the host bridge, MEI, LPC and PCH thermal function.
A set bus master bit alone does not establish an active engine.

The automatic observer takes two PCI samples after GT release, bracketing
the HDAU observation. Replay with `python3 tools/pro121_exclusion.py
--require-peers --release RELEASE SESSION`. Each pass checks BDF, device,
revision, header and command stability and records subsystem or bridge
bus numbers, PM state, PCIe transactions pending, link training, MSI
and MSI-X enable and function mask. PM 4 and binary 2 mean unavailable.
The replay compares both passes with the original topology and the
earlier and later command samples. Neither a clear pending bit nor
unchanged fields prove DMA retirement. Camera firmware buffers, NHI
rings and device-specific engine state remain outside this PCI check.
Native acceptance pending.

#### First native sealed enabled BCS and partial PCI observation

On `e06dc09c36e78007` session `000662cecdbb99c1-00`, all three
snapshots independently verified state 2 under the software submission
block. All five BCS reads had start 65990656, control 61441 and zero
head and tail. The 64 KiB reservation and backing were verified.
The queue matched the earlier unsealed enabled boot. This verifies
preservation of an enabled, empty queue under the software block.
No pending work was submitted or retired. Firmware and peer exclusion
remain unproved. Keep native retirement, invalidation and mappings blocked.

Wake released after 107496 µs and all 16 temporary views were removed.
Route samples agreed and both HDAU passes had clear run and DMA masks.
SSD pins held, the SSD remained running at the sample points, Wi-Fi
stayed fenced and desktop exit, cleanup and recovery verification passed.

The strict PCI check failed on 00:1f.6 in both passes. The probe expected
header 0x80 but the independent native inventory and Ubuntu baseline both
show 0x00. Both passes rejected that function before sampling capabilities.
The other seven functions and four bridges had matching valid observations.
Camera, Thunderbolt NHI and their four upstream bridges were D0 with
transactions pending and link training clear. MSI was disabled on all six,
and NHI MSI-X was disabled. Serial IO DMA, SPI and MEI were D0. Host and
LPC power state and pending status for all five integrated functions
were unavailable. All eleven had bus mastering enabled. These are PCI
observations only.

Correct the exact thermal header without relaxing identity checks.
The host test now takes PCI identity and header data from the independent
topology fixture. It reproduced the failure before the correction and
passed afterward. The thermal sample still requires a new native boot.

#### Native PCI audit with corrected thermal header

Release `872795e8fe96eea4`, session `000662cf298639b0-00`, passed
all three log checks. Both PCI passes agreed for all eight targets
and four upstream bridges. The eleven previously valid rows matched
the prior enabled BCS boot. No command changes were observed.

The PCH thermal function 00:1f.6 reported subsystem 8086:7270, command
0x006, D0 and MSI disabled. Its PCIe pending indicator was unavailable,
as on the five other integrated targets. Camera, Thunderbolt NHI and
their four upstream bridges had clear pending and link training bits.
All twelve had bus mastering enabled. The shared VT-d unit still had
translation off. The PCI audit is complete. Engine inactivity, earlier
write retirement and continuous peer exclusion remain unproved.

BCS was disabled under the software block on this boot. The previous
boot independently verified preservation of enabled, empty BCS. GT
wake released after 107505 µs and all 16 temporary views were removed.
Firmware route samples agreed. Both display audio passes had clear
DMA and stream run masks. Native retirement, invalidation and mapping
writes stayed blocked. The SSD remained running at both observations,
pins held and Wi-Fi stayed fenced. Desktop exit, cleanup, Ubuntu
return and recovery verification passed.

#### Offline VT-d rehearsal with all 26 functions

The [shared-unit simulation](macbookpro12-1-vtd.md#complete-inventory-simulation--2026-12-17)
replayed `000662cf298639b0-00` and preserved the inherited root.
Even with all other prerequisites supplied synthetically, the running
SSD alone blocks the proposed two-context root. Keep the Wi-Fi fence,
SSD reservations and existing USB timing. No native retirement or
translation change. The simulation required no new boot.

#### SSD continuity simulation

The [running SSD model](macbookpro12-1-vtd.md#running-ssd-continuity-model)
kept the inherited root on the archived evidence. A two-page synthetic
domain covered frozen submissions only under explicit continuity and
ownership assumptions. A second synthetic image needed seven pages for
two prepared commands. Both preserved the exact USB and audio mappings,
excluded Wi-Fi and retained all SSD pages. No hardware trial or native
retirement was authorized by this result.

#### Firmware submission exclusion investigation

The [AHCI handoff audit](macbookpro12-1-vtd.md#can-firmware-submissions-be-excluded-with-the-ssd-running)
found no supported BIOS/OS handoff in the cached Ubuntu capabilities.
The RAM-only recipe and inspected Apple task-file methods do not
establish continuous exclusion of firmware writers. Keep the running
SSD undisturbed, Wi-Fi fenced and native VT-d activation and GPU
retirement blocked. No new hardware trial was scheduled.

#### Graphics-only isolation investigation

The [offline aperture replay](macbookpro12-1-vtd.md#can-the-graphics-unit-alone-isolate-the-pro)
found possible incoming write paths to the reserved blitter buffer,
every aligned spare in the observed run and linear aliases of the first
image page. The graphics remapper alone cannot establish exclusion.
The private pair also needs protection from direct peer DMA into RAM.
Keep native retirement, VT-d changes and mapping writes blocked. This
work changes only host analysis, tests and documentation. No boot,
SSD operation, USB timing change or Wi-Fi enablement is required.

#### Scanline-aware presentation simulation

This host-only follow-up to the [graphics isolation investigation](macbookpro12-1-vtd.md#presentation-with-the-inherited-mapping)
uses the existing front buffer geometry. It changes no presenter,
interrupts, poll intervals or hardware state. Replay the complete archived
session with the following commands.

```sh
python3 tools/pro121_scanline.py --release 872795e8fe96eea4 \
  COLLECTION/session-000662cf298639b0-00
PYTHONPATH=tools python3 -m unittest test_pro121_scanline test_pro121_graphics_isolation test_pro121_exclusion test_bcm43602_inventory
```

The two pipe A observations were frame 930 line 1254 and frame 931 line
1590. At 2720 × 1646 totals and the preferred 268.50 MHz EDID clock,
1982 lines take approximately 20.078 ms, consistent with the recorded
20.058–20.082 ms observation interval allowing timestamp rounding.
This checks plausibility only. It cannot establish the live line origin,
clock stability, counter coherency near wrap or display fetch lead.

Model one already rendered generation at one scheduling opportunity.
Both desktop and displayd can restore old and new cursor areas and then
draw the cursor separately. Charge three 16 × 16 copies for this example,
including a synthetic rectangular cursor draw. The real cursor stores,
blit fallback, rendering and system call overhead require separate
measurement. For a window move charge two overlapping 1024 × 768 copies
offset by 32 pixels along both axes. Clip each copy and count overlap
twice. Round the combined vertical extent outward to eight-row X tile
boundaries for timing only.

The earliest possible sampled position must be past the last affected
row plus a trailing guard. The latest possible completion must be strictly
before the next scan of the first affected row minus the prefetch guard.
Reserve one line for phase uncertainty, then account for sample age,
dispatch delay, copy and completion. This also handles a copy across line
zero. Never split a batch around the beam. On a miss, stale observation
or missing bound, decline the optimization immediately. No busy wait,
extra wakeup, dropped damage or change to the existing fallback is modeled.

Each column counts eligible starting lines out of 1646, with one
opportunity per line. These are synthetic phase counts, not measured
success rates. The last two columns change one baseline input each.

| Batch | 2 GB/s, 50 µs delay | 500 µs delay | 0.5 GB/s |
| --- | ---: | ---: | ---: |
| Cursor down 16 rows | 1593 | 1548 | 1592 |
| Cursor from top to bottom | 25 | 0 | 24 |
| Window move | 485 | 441 | 0 |
| Full redraw | 0 | 0 | 0 |

Other illustrative assumptions are 15 µs sample age (50 µs maximum),
5 µs per copy, 200 ns per copied row, 20 µs for write completion,
8 lines of prefetch and 2 trailing lines. At baseline the full copy
costs 8.587 ms before sample age. The entire nominal blank lasts only
0.466 ms. The two cursor workloads each cost 96.136 µs but the long
jump needs the same vertical gap as a full redraw.

The independent absolute-frame test checks all lines for six batches
under three cost profiles. Before considering any native path, establish
how to stage the entire generation including cursor writes, measure
worst-case costs through visible completion and bound scanout uncertainty
and interruptions. Average throughput alone cannot provide those bounds.
No tear-free result is claimed. Native retirement, mapping changes and
VT-d activation remain blocked. USB timing, SSD operation and the Wi-Fi
fence remain unchanged.

#### Automatic front-buffer timing trial

Scope is the dedicated Pro automatic deskd build and host log analysis.
After Help appears, reuse the allocated physical canvas and normal
blit syscall to copy unchanged pixels. Trace the existing desktop wait
and copy separately. Leave the kernel, boot arguments, USB timing, SSD
pins, Wi-Fi fence and both native activation blocks unchanged.

The automatic build runs six rounds of the four physical rectangle
sequences from the scanline simulation. Each starts after an ordinary
desktop wait, at least 350 ms after the preceding sample completes.
There are no added sleeps or scanline reads. The 2× canvas must be
1280 × 800 logical with a 2560-pixel physical stride, on the unfenced
2560 × 1600 presentation path. This benchmarks uploads only. It excludes
compositing and uses a repeated already-painted rectangle for the cursor.

After verifying the normal cycle return, run the archived log check.

```sh
python3 tools/pro121_copy.py --release RELEASE COLLECTION/session-ID
```

All durations are microseconds except late ticks. Wait tracing separates
blocked time from total and maximum ready-to-run delay. A wait without
dispatch supplies no dispatch latency. The upload time includes syscall
entry, staging, service checkpoints and return. Copy ready time overlaps
that interval and the surrounding instrumentation. A subsequent MFENCE
interval includes timestamp overhead. The adjacent clock-only interval
shows the measurement floor. Zero is below resolution. Neither the CPU
fence nor successful blit return timestamps write arrival at the display
engine or visible panel completion. Do not subtract medians to infer a
hardware latency. No sampled maximum authorizes a scheduling guarantee.
Reject partial sequences, invalid scheduler traces and failed exits.
Keep the existing presenter policy.

#### Native framebuffer timing return · 2026-12-17

Release `0cc2f84da7f3ba2a` from `3e41109b1`, session
`000662dc6573df99-00`, passed all three snapshot and exit checks.
Help ran for 15.004 seconds at 2560 × 1600, 2× scale. Six repetitions
per case copied already composed pixels. The times include syscall and
staging costs. Payload rates count overlapping regions separately.

| Upload | Median µs | Range µs | Median MB/s | Maximum through CPU fence µs |
| --- | ---: | ---: | ---: | ---: |
| Nearby cursor | 25 | 24–27 | 122.88 | 29 |
| Top-to-bottom cursor | 23 | 22–24 | 133.57 | 26 |
| Two window rectangles | 1854 | 1825–1926 | 3393.45 | 1928 |
| Full image | 4465.5 | 4456–4507 | 3669.02 | 4510 |

All 24 waits included dispatch. Median ready delay was 40 µs and the
maximum was 245 µs. No dispatch occurred during the upload traces.
The 1–3 µs fence interval overlaps the 2–3 µs timer control range.
Panel-visible completion remains unknown. Even the fastest full upload
exceeded the nominal 466 µs blank by over nine times.

For sensitivity, feed each maximum through-fence time into the scanline
model as the whole cost with the original 15 µs sample age, two trailing
and eight prefetch lines. In table order, 1599, 31, 644 and 0 of 1646
phases fit. Adding 245 µs after sampling yields 1575, 7, 620 and 0.
This added delay is hypothetical. The observed dispatch delays preceded
the uploads. These illustrative counts omit unknown display visibility
latency and cannot establish a tear-free guarantee. Prioritize sampling
after dispatch and testing complete small damage batches offline.

The disabled blitter queue stayed sealed. Wake was released, with zero
mapping writes, retirement or VT-d activation. SSD pins and running
engines, Wi-Fi fence and unchanged USB recipe verified. PCI snapshots
matched. Ubuntu returned with an empty one-shot entry and recovery
`f9cbab44a38847a8` intact. No new boot scheduled.

#### Measured partial presentation development

Scope is a Pro-specific RAM presenter and host tests using the pinned
deskd geometry and SrvrUI damage merger. There is no production call
site, live scanline read, new wake source or hardware grant.

The [RAM presenter](../../userspace/deskd/pro121_partial.h) composes
the complete pending batch before sampling. It checks the desktop
generation, sample coherence, mode and age (at most 50 µs). A fallback
uploads all pending rectangles immediately in normal order. A miss can
defer the entire batch once if the caller already expects a pass within
1 ms and both predicted line phases fit. A retry recomposes the latest
merged damage, samples again and either fits or falls back. There is no
sleep, polling or request for a new deadline. A failed upload preserves
the batch for repaint. This cannot undo earlier visible writes.

The profile charges 29 µs per rectangle plus 29 µs per 48 rows and
1928 µs per 6,291,456 bytes, each term rounded up. This deliberately
charges overlapping overheads. The latter rate is slower than the
observed full-copy rate. Add 245 µs of hypothetical interruption and a
separate **assumed** 50 µs visibility margin. Neither is a hard bound.
An absent margin forces fallback. Use 15 µs sample age, the existing
8-line prefetch and 2-line trailing margins, and one line of uncertainty.
Only the hazard interval is rounded to tile rows.

| Real damage merger input | Uploaded bytes | Model µs | Fits now | Retry candidate | Immediate fallback |
| --- | ---: | ---: | ---: | ---: | ---: |
| Default arrow moved 8 logical pixels on each axis | 8,640 | 360 | 1542 | 100 | 4 |
| Arrow from top left to bottom right | 7,104 | 401 | 0 | 0 | 1646 |
| 512 × 384 logical window moved 16 pixels on each axis | 3,379,200 | 1844 | 652 | 100 | 894 |
| Damage overflow to full image | 16,384,000 | 6312 | 0 | 0 | 1646 |

Each row sweeps 1646 synthetic phases with a hypothetical existing pass
in 1 ms. Without that pass every retry candidate falls back immediately.
The nearby arrow becomes one 40 × 54 physical rectangle. The two window
positions merge to 1056 × 800. These are illustrative workloads using
real geometry, not captured desktop motion or measured success rates.

Run the host tests and optionally validate the profile against the
archived session from the previous section on Linux.

```sh
PYTHONPATH=tools python3 -m unittest test_pro121_partial test_pro121_scanline test_pro121_copy
python3 tools/test_pro121_partial.py COLLECTION/session-000662dc6573df99-00
```

The host tests passed all 6584 phase comparisons, both retry prediction
endpoints, rollover, freshness, clipping, failed uploads and retained
damage. The archived profile replay and existing desktop presentation
fixture passed. Before live use, establish coherent post-composition
sampling, real visibility and interruption bounds and an existing
deadline for any deferred work. Keep the native path unchanged.

#### Read-only scanline timing diagnostic

Scope is the Pro automatic image's existing boot observation interval,
a host fixture and a saved-log verifier. Keep the desktop timing workload
and hardware gates unchanged. No native scheduling decision uses this data.

The dedicated automatic kernel replaces only the capture object in the
verified kernel link. The exact Pro recipe, identity checks, firmware
framebuffer, power wells and existing read-only mappings precede sampling.
Require the observed pipe A source, X-tiled plane and eDP totals before
reading the two already allowlisted registers. The first boot CPU samples
during the existing 20 ms gap before USB startup. No new forcewake,
mapping, interrupt, waiting loop or panel operation is requested.

At most 2000 attempts, spaced at least 10 µs apart, bracket DSL
(0x70000) with frame counts (0x70040) and monotonic timestamps.
Discard a bracket crossing one frame transition. Reject larger jumps,
invalid lines and register failures. Save roughly 500 µs anchors and
both sides of every accepted line wrap and frame transition. The fixed
64-entry trace is printed only after successful endpoint checks and
unmapping. Missing coverage, overflow or retained mappings cannot pass.
The unchanged automatic desktop still exercises the previous CPU copy
benchmark after boot. The scanline diagnostic itself has no write path.

Run the C-backed host test and, after a native return, the saved-log
verifier with the release and collected session directory.

```sh
PYTHONPATH=tools python3 -m unittest test_pro121_dsl test_pro121_cycle test_pro121_copy
python3 tools/pro121_dsl.py --release RELEASE COLLECTION/session-ID
```

The verifier unwraps DSL independently of the frame counter, reports
the lines bracketing both transitions, and checks whether all retained
timestamps permit a common line-zero origin at 5440/537 µs per line.
Allow one line of phase and the microsecond timer resolution. Report
excess phase separately from the endpoint rate interval. A mismatch
calls for inspection of the actual clock, scanout and sample latency.
The simulated frame increment at line 1600 is a fixture input only.
A consistent boot trace cannot establish desktop sampling latency, the
pixel fetch origin, prefetch lead or visible write completion.

#### Native scanline timing return · 2026-12-17

Release `2d191659987164a4` from `b912b0022`, session
`000662dcacfaae1e-00`, passed the three-snapshot and exit checks.
All 1999 frame–line–frame samples in the boot interval were accepted.
The longest read bracket was 3 µs and the largest start-to-start gap
was 11 µs. All 45 saved anchors were consistent with the nominal
10.13035 µs line period. The endpoint interval was 10.12563–10.13793 µs.
This was one boot interval with one observed frame change and one wrap.

| Timestamp bracket (µs) | Pipe A line | Frame |
| --- | ---: | ---: |
| 845640–845641 | 1598 | 675 |
| 845650–845651 | 1599 | 676 |
| 846120–846121 | 1645 | 676 |
| 846130–846131 | 0 | 676 |

The first new frame reading preceded the first zero-line reading by
480 µs. Keep frame and line transitions independent. Using a frame
increment as line zero would misplace the beam near the end of the
active image. The trace does not identify the pixel fetch boundary.

The repeated desktop workload passed all 24 samples. The maximum ready
delay was 95 µs. Window and full-image maxima through the CPU fence rose
to 1963 and 4559 µs from 1928 and 4510 µs. Preserve both sets of raw
results. The earlier model uses a single run and supplies no hard bound.
Next compare post-composition samples against upload completion in
observation mode, including delays around both counter transitions.
Keep live scheduling disabled pending display visibility evidence.

The blitter remained disabled and sealed. GPU wake was released with
no mapping writes or retirement. Shared translation remained off, peer
snapshots matched, SSD pins and running engines were preserved and
Wi-Fi stayed fenced. USB timing was unchanged. Recovery was verified
and the one-shot boot entry cleared.

#### Desktop upload observation

Scope is the dedicated automatic kernel only. Bracket existing gfx blit
calls in the kernel address space and report after desktop exit. Preserve
the exact userspace archive and boot recipe. Do not use samples for
scheduling, submit GPU work, change USB service or activate translation.

After the earlier sealed boot observation and the Wi-Fi exit fence,
revalidate the device identity and two reserved display pages. Use
temporary supervisor-only read-only NX views of the power well and
pipe A. Verify their cache attributes in the kernel address space,
recheck the mode at close and verify unmapping before automatic return.
A retained mapping blocks the normal return. The observer has no GPU
write callback, userspace mapping, polling loop or new user ABI.

Only the dedicated automatic syscall object samples scale-one uploads.
Read frame, line, frame between monotonic timestamps immediately before
the first kernel blit and immediately after the last successful blit.
The existing 64 KiB staging loop, address-space switches and service
checkpoints are unchanged. Time between stamps includes intermediate
staging and any interruptions. Initial staging precedes the first stamp.
The last stamp precedes return and the existing userspace CPU fence.
These observations cannot prove when pixels became visible.

Buffer up to 80 records in RAM and log them after desktop exit. No logging
or sleep occurs in the sampled path. The unchanged benchmark supplies
54 uploads in 24 batches. Match their exact rectangles, ordering and
timestamps, retaining other desktop uploads separately. Reject overflow,
missing pairs and invalid cleanup. Mark frame-straddling stamps, brackets
over 50 µs, possible hidden refreshes and timing mismatches for review.
A scanline intersecting a rounded vertical damage band measures geometry
only. It does not establish tearing or grant permission to schedule.

```sh
PYTHONPATH=tools python3 -m unittest test_pro121_upload test_pro121_copy test_pro121_cycle test_pro121_dsl
python3 tools/pro121_upload.py --release RELEASE COLLECTION/session-ID
```

The host adapter exercises both views, refused identity, wrong root,
mapping and cleanup failures, mode mismatch, software seal loss,
invalid lines and capacity. The prior kernel link reproduced the verified
release before rebuilding the automatic main, probe and syscall objects.
The userspace archive matches release `2d191659987164a4` byte for byte.

#### Desktop upload return · 2026-12-17 · incomplete

Release `764e7265891e1865` from `674a42443`, session
`000662dcf814d7ee-00`, returned to Ubuntu. All three snapshots verified.
The upload observer reported `active=0 valid=0 clean=1 count=0 dropped=0`.
The verifier correctly refused the run. There are **zero of 54** expected
pairs. The original header cannot distinguish a skipped entry from a
failed prerequisite, mapping or mode check. Do not infer upload phase or
enable scheduling from this run.

The independent boot trace accepted 1998 samples with 45 saved anchors,
a 3 µs maximum bracket and 11 µs maximum gap. Nominal timing remained
consistent. The frame change was bracketed by lines 1598 and 1599, and
the line wrap by 1645 and 0. All 24 ordinary benchmark records survived.
Median copy times in µs were 26.5 for the nearby cursor, 24 for the
long jump, 1852.5 for the window and 4520.5 for the full image.

This boot also captured the enabled firmware blitter with zero head and
tail at all five observations, verified 64 KiB protection, the software
seal and a complete unchanged peer census in one session. This does not
establish firmware or peer exclusion. Wake was released, no GPU mapping
writes or native retirement occurred, shared translation stayed off,
SSD pins and running engines were observed and Wi-Fi remained fenced.
Recovery verified and the one-shot entry cleared.

The follow-up records the first refusal after cleanup without additional
hardware reads. For `identity-field`, indices 0–8 mean device ID, class
and revision, subsystem, PCH, command, power state, power validity,
firmware match and MMIO safety. Indices 9–12 are BAR0–3. Mode fields
are register offsets. Map and leaf fields are capture page indices.
The host fixture checks skipped entry, refusal details and cleanup.
This reporting change has not been booted.

#### Desktop observer refusal identified · 2026-12-17

Release `ce29ba93af68f552` from `848515ea6`, session
`000662dd28d6bb72-00`, recorded `stage=before-map reason=map field=0
value=0 clean=1`. Field zero is the power-well page. The zero value is
a placeholder for mapping failure. No power register was read. The
desktop completed all 24 timing batches but captured zero of 54 pairs.
The verifier correctly rejected the upload trial. All 1999 boot samples
were accepted separately.

The early capture releases its temporary views before HDA starts.
The Pro audio driver then mapped four pages at `0xffffc001f5000000`
for BAR `0xc1814000` and reported a working codec before desktop entry.
The observer reused that base and the existing-mapping check refused
page zero. The production mapping helper reproduced this collision
in the host fixture with the audio range present.

Only the Pro desktop observer now selects a separate kernel virtual
window 64 KiB above the early base. The power and pipe pages are at
offsets 0x10000 and 0x15000 from that base. All map, read, leaf and
cleanup paths use the same selector. Existing destinations still cause
refusal. The host tests cover conflicts at either new slot, including
cleanup of the first when the second is occupied. The shared probe test
and 17 focused tests passed. The fix awaits native verification.

The return showed the inherited blitter disabled and sealed, wake
released, no retirement or mapping writes, shared translation off,
stable peers, SSD pins held and both AHCI engines running. USB timing
and Wi-Fi fencing remained unchanged. Recovery verified, one-shot
entry empty. No rearm.

#### 2026-12-17 · Separate-region scheduling replay

Release `ac11de43f32f423e` at `6d5f7aba3`, session
`session-000662ddb136f190-00`, verified the corrected desktop mappings.
All 2000 baseline observations and 61 upload pairs qualified. The 24
timed batches matched 54 pairs, with seven incidental uploads and no
drops. Cleanup and recovery verified. The observer did no scheduling.

From the repository root, replay the archived session directory containing
the three original logs with
`python3 tools/pro121_regions.py --release ac11de43f32f423e SESSION_DIRECTORY`.
Run `python3 -m unittest discover -s tools -p 'test_pro121*.py'` for host checks.

The offline planner keeps copy order, duplicate rectangles and one target
scanout for the entire batch. For each eight-row-rounded region it intersects
the permissible delays between the previous scan and the next read.
It searches less than one turn ahead, using nominal line timing and
allowing for the full unknown phase within the first sampled line.
A delay shifts the entire trace. No timers or device code run.

The separate model uses each region's earliest observed start relative to
the first pre-upload stamp and the latest common CPU ordering point across
six repetitions, widened for timestamp rounding. The whole-band comparison
uses the same end point. The hypothetical post-stamp comparison would
require a separate completion guarantee for each copy. Neither a post stamp
nor a CPU fence proves visibility to scanout.

With two trailing lines, eight prefetch lines, 50 µs jitter and 20 µs
completion allowance, immediate opportunities out of 1646 starting lines
and outcomes for the six recorded starts per case were as follows.

| Workload | Whole | Separate | Separate immediate / delayed / deferred |
| --- | ---: | ---: | ---: |
| Cursor | 1593 | 1593 | 6 / 0 / 0 |
| Long jump | 26 | 26 | 0 / 6 / 0 |
| Window move | 639 | 671 | 2 / 4 / 0 |
| Full screen | 0 | 0 | 0 / 0 / 6 |

The four delayed window moves saved about 324 µs each in simulation.
For long jumps the scan missed every individual upload region, yet the
two cursor positions would land in different frames at the observed
starts. Raising jitter to 500 µs left no feasible long jump. Full-screen
copies exceed blanking in both scenarios.

These are in-sample estimates. A faster second-copy start can invalidate
the assumed minimum offset. Before live use, establish enforceable start
and completion bounds, scanout visibility and a fallback for missed
deadlines. Native scheduling, GPU retirement, mapping changes and VT-d
activation remain blocked. USB timing, SSD operation and Wi-Fi fencing
are unchanged.

#### 2026-12-17 · Deadline and fallback experiment in RAM

Run `python3 tools/pro121_ram.py --release ac11de43f32f423e SESSION_DIRECTORY`
on the same archived logs. The simulator uses 2560 × 1600 RAM surfaces
with one generation byte per pixel. It replays measured upload offsets
and the final CPU ordering event on a virtual clock. Initial sample age
is zero. Separate regions share one target frame and the ordering point.
There is no native display access, timer, page flip or production change.

The first decision checks the entire admissible interval including the
last integer nanosecond. The experiment assumes one existing pass 1 ms
later, following the earlier RAM presenter's retry limit. Both possible
predicted lines must admit a fresh sample aged up to 50 µs. A prediction
only retains damage. The retry uses a new simulated sample, with the
initial phase at mid-line. It cannot request a second retry.

| Measured starting phases | Immediate | After retry | Ordinary redraw |
| --- | ---: | ---: | ---: |
| Cursor | 6 | 0 | 0 |
| Long jump | 0 | 0 | 6 |
| Window move | 2 | 1 | 3 |
| Full screen | 0 | 0 | 6 |

Both 50 and 500 µs jitter assumptions gave these counts. The long jumps
missed the retry budget in the first case and had no common window in
the second. Ordinary redraw copies all pending regions without a timing
guarantee. It can tear. The simulator checks final pixels against the
composed RAM surface, without assuming an atomic swap.

Across both scenarios, all 18 admitted runs were repeated with a failed
last upload and separately with ordering one nanosecond past budget.
All 36 retained damage through a failed redraw and recovered on repair.
Both injected stale retries fell back. A partial copy can leave mixed
pixels until repair. The model checks copy starts and final completion,
but cannot prevent an overrun inside an upload or establish panel
visibility. The observed offsets are estimates, and there is no proof
that a real pass occurs at 1 ms. No authorization for live scheduling,
GPU retirement, mapping or VT-d follows from these results.

#### 2026-12-17 · Horizontal band replay on RAM surfaces

Run `python3 tools/pro121_bands.py --release ac11de43f32f423e SESSION_DIRECTORY`
on the archived Pro session. The host model takes a frozen composed
surface and splits damage into strips of 64, 96, 104, 112, 128, 256,
512 or 1600 physical rows. Intersections retain the original copy order
within each strip and include duplicate writes. Empty strips cost nothing.
No live driver or desktop path uses the experiment.

For each workload, scale the largest measured interval from first
pre-upload sample through CPU ordering by bytes copied, round up and
add an assumed 10 µs per rectangle piece. Compare continuous copies
with virtual starts at least 1 ms apart. Reserve a possible 1 ms retry
and require total modeled duration with margins below one scanout period.
The original two trailing and eight prefetch lines apply to every band.
A single target frame must satisfy all bands. The 50 or 500 µs jitter
margin limits total lateness relative to planned offsets. The assumed
completion allowance is 20 µs. No individual band timing was measured.

At 50 µs jitter these paced heights admitted the most immediate starts
among the tested heights when each strip could complete independently.
The phase sweep counts immediate starts out of 1646. Recorded starts
use six original scanlines per workload.

| Workload | Rows | Strips | Modeled span | Immediate phases | Recorded starts scheduled | With shared final completion |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Window move | 96 | 9 | 8.05 ms | 1488 | 6/6 | 4/6 |
| Full screen | 104 | 16 | 15.12 ms | 1420 | 5/6 | 0/6 |

At 500 µs jitter the corresponding immediate counts fell to 1444 and
1375. The recorded individual-completion results were unchanged. A full
redraw starting at line 1632 fell back. Continuous copying at these
heights scheduled four of six per workload including one retry each.
Pacing improves phase coverage at the cost of longer transactions.

An independent absolute-clock test checks common scan generations
across every start line. Fault tests cover stale retries, late strips,
overruns, partial pixels and retained damage through a newer composition
and repair. Fallback has no timing guarantee. Before any live scheduling,
measure strip cost, dispatch spacing and completion visibility, and
address frame changes during a multi-pass transaction. The RAM results
confer no GPU, mapping or VT-d authorization.

#### 2026-12-17 · Automatic band timing probe prepared

Only the Pro automatic diagnostic desktop replaces the previous 24
whole-batch samples. After Help appears, record two bursts separated by
at least four seconds. Each burst samples eight no-copy control passes,
nine 96-row window strips (17 uploads including overlaps) and sixteen
104-row full-width strips (16 uploads). The last strips are 32 and 40
rows. Recopy the current composed pixels after each ordinary desktop
wait. Do not change wait policy, pace the copies or select a scanline.
Buffer each burst before reporting. The existing kernel observer has
room for 66 measured uploads and 14 incidental ones. Reject drops.

Use `python3 tools/pro121_band_trace.py --release RELEASE SESSION_DIRECTORY`
on the archived return. Check both bursts, the CPU copy and ordering
times, timestamp overhead, ready and blocked time, dispatches, adjacent
start intervals and spans. Match every rectangle against the existing
pipe A stamps. No-copy controls still include trace and fence overhead.
Intervals are measured under this diagnostic workload. The CPU fence
does not establish panel visibility. Earlier archives remain readable
with pro121_copy.py and pro121_upload.py.

No USB timing, SSD, Wi-Fi, GPU retirement, mapping or VT-d changes.
Native verification remains pending.

#### 2026-12-17 · Band return and dedicated virtual presentation queue

Release `6bfd42390cbe7382`, session `session-000662de0c59b718-00`,
returned with 1999 accepted baseline samples, 66 matched and seven
incidental uploads, no drops and verified cleanup and recovery.
All 64 consecutive intervals were 9962–10038 µs. The ordinary Help loop
took about 80 ms for nine window strips and 150 ms for sixteen full-width
strips. CPU copy plus ordering summed to 1.944–1.965 ms and 4.731–4.732 ms.

From SrvrOS run
`python3 tools/pro121_presenter.py --release 6bfd42390cbe7382 SESSION_DIRECTORY`
on the original three logs. The RAM presenter reserves absolute virtual
callbacks independently of input and desktop waits. For each position it
charges the larger of two measured ordered times plus 1 µs for rounding.
All strips must fit one target frame before the first copy. Schedule each
release after both the previous reservation and the previous scan of the
strip, with two trailing lines. Allow an entire uncertain sample line,
eight prefetch lines and 20 µs assumed visibility lag. Require the entire
job, including initial delay, to finish within one turn. No real timer runs.

The table counts admissible starts out of 1646 phases, including delayed
first callbacks. Each callback has its own dispatch allowance. The 74 µs
case uses the longest observed ready delay as a sensitivity input. It is
not a measured timer bound.

| Dispatch allowance | Window individual | Window shared | Full individual | Full shared |
| --- | ---: | ---: | ---: | ---: |
| 50 µs | 1646 | 1646 | 1624 | 1111 |
| 74 µs | 1646 | 1646 | 1620 | 1071 |
| 500 µs | 1646 | 1646 | 1496 | 0 |

With independent completion and 74 µs dispatch allowance the two original
starting phases yielded modeled reservations of 2.66 and 4.67 ms for
window moves, 7.52 and 5.96 ms for full redraws. Shared completion requires
the final CPU ordering point to precede every strip's deadline. It rejected
the full redraw starting on line 1328. Neither visibility model has been
verified on the panel.

An independent backwards calculation checks all phases at 74 µs.
Tests inject lateness, overrun and superseding content at all 25 positions.
A stopped job retains damage for ordinary redraw, which can tear. No rollback
is assumed. Before live use, qualify actual callback latency under load,
buffer lifetime and scanout visibility. GPU retirement, mapping changes
and VT-d remain blocked. USB timing, SSD operation and Wi-Fi fencing are
unchanged.

#### 2026-12-17 · Dedicated timer worker prepared for observation

The automatic diagnostic desktop starts one joinable worker after Help
settles. It issues 48 independent one-shot requests, each due 1000 µs
from arm. Even samples use absolute CLOCK_MONOTONIC clock_nanosleep.
Odd samples use the next scheduler tick with a bounded recheck on early
wake. Neither path changes the Pro's 100 Hz LAPIC or creates a hardware
timer. No spinning, presentation callback or new desktop wait is used.

The first 24 requests run with Help idle. During the second 24, the UI
recopies one unchanged 104-row strip after each normal wait, bounded to
56 uploads. The worker cannot access the display. The UI logs after
joining it. Verify actual upload overlap by path on the native return.
This is a synthetic desktop load. No user input is required.

Use `python3 tools/pro121_timer.py --release RELEASE SESSION_DIRECTORY`
on the archived three logs. Report first userspace timestamp after wake
minus deadline separately from blocked and ready durations. Attribute
wake, scheduler selection and return only on unambiguous single-timeout
samples. The two paths share the existing tick service. No latency bound,
live scheduling, GPU retirement, VT-d or mapping grant follows. USB timing,
SSD operation and Wi-Fi fencing remain unchanged. Native results pending.

#### 2026-12-17 · Timer return and shared deadline simulation

The timer worker returned 48 single-timeout observations in native
session `session-000662deba4712ce-00`, release `1760ac0a1e8aad7f`.
All active requests overlapped strip copies and no idle ones did. At
100 Hz the absolute and direct tick paths missed the requested 1 ms
deadline by about 19 and 9 ms respectively. Maximum observed ready
delay was 260 µs. No hardware deadline was programmed.

Run `python3 tools/pro121_deadline.py --release 6bfd42390cbe7382 SESSION_DIRECTORY`
on the earlier band archive, session `session-000662de0c59b718-00`.
The host model uses one virtual 2.7 GHz comparator, one outstanding
presentation ticket and a stream of 100 Hz deadlines derived from a fixed
epoch. Recompute the minimum after cancellation or dispatch. A stale
interrupt checks current due times. A cancelled deferred ticket cannot
claim replacement work. On ties the system tick wins, and RAM copies run
outside the interrupt. Each tick provides one modeled network service,
preemption opportunity and idle USB poll eligibility. Presentation alone
provides none. No USB controller or actual scheduler runs in this model.

A delayed interrupt spanning multiple ticks advances logical time once,
records missed periods, coalesces service and abandons presentation.
This records a failure to maintain cadence. It cannot recover missed
polls. Restoring tick-only mode keeps the original phase, without testing
any real LAPIC mode transition.

Two measured starts per workload crossed with 12 simulated offsets in
the system tick give 24 trials per cell. The reservation allows 74 µs
per dispatch, with 20 µs assumed visibility lag. The table counts jobs
completed on schedule. Costs below are modeled, not measured TSC-deadline
interrupt overheads.

| Dispatch / tick cost | Window individual | Window shared | Full individual | Full shared |
| --- | ---: | ---: | ---: | ---: |
| 0 / 0 µs | 24 | 24 | 24 | 12 |
| 50 / 20 µs | 24 | 24 | 24 | 12 |
| 50 / 50 µs | 17 | 13 | 8 | 3 |
| 260 / 20 µs | 0 | 0 | 0 | 0 |

All 384 trials checked four tick boundaries and returned to tick-only
operation. Rejected, late or overrun jobs used ordinary RAM repair, which
has no tear-free guarantee. The simulated tick can preempt a copy. The
model does not bound interrupt masking, measure panel visibility or prove
native USB latency. Test predictable collision avoidance before a live
transition. No native timer, GPU retirement, VT-d, SSD, USB or Wi-Fi change.

#### 2026-12-17 · Predicting 100 Hz tick collisions in RAM

Use the preceding band archive with
`python3 tools/pro121_deadline.py --predict --release 6bfd42390cbe7382 SESSION_DIRECTORY`.
Omit `--predict` for the original simulation. The virtual phase is known
exactly. Reserve 50 µs after every 10 ms boundary, including the initial
epoch. A band must fit its full 74 µs dispatch allowance and measured
copy budget strictly before the next boundary. Otherwise move its release
past tick service, propagate the delay through later bands and check the
entire frame again. A later target is valid only within the same one-turn
budget. Report newly infeasible jobs as tick_conflict before any scheduled
copy. No actual dispatch delay or tick cost feeds the planner.

In the 50 µs dispatch plus 50 µs tick scenario, each cell compares
24 jobs before and after prediction.

| Workload | Independent band completion | Shared final completion |
| --- | ---: | ---: |
| Window | 17 → 24 | 13 → 24 |
| Full | 8 → 24 | 3 → 12 |

Partial repairs in this scenario fell from 31 to zero. Twelve shared full
redraws still lacked a frame window. Ideal and moderate results were
unchanged. At 260 µs dispatch no job met the 74 µs budget. All 384 jobs
checked the original system tick phase, service counts, USB eligibility
and tick-only restoration. Fallback remains an unsynchronized RAM redraw.

The separate admission sweep crossed 1646 starting scanlines with 12
tick offsets per workload and completion model. Each row totals 19752.

| Workload and completion | Admitted | Already infeasible | New tick conflicts | Admitted on later frame |
| --- | ---: | ---: | ---: | ---: |
| Window, individual | 19752 | 0 | 0 | 20 |
| Window, shared | 19752 | 0 | 0 | 50 |
| Full, individual | 19420 | 312 | 20 | 0 |
| Full, shared | 12217 | 6900 | 635 | 0 |

Window reservations finished up to 8.54 ms later. The sweep counts
modeled opportunities, not a real-world success rate. Tests compare
forward admission with a backward calculation, exercise exact boundaries
and verify refusal when actual service exceeds the assumed allowance.
Tick phase uncertainty, service duration and panel visibility still need
qualification. No production or device settings changed.

#### 2026-12-17 · Variable tick and dispatch margins in RAM

Run `python3 tools/pro121_jitter.py BAND_SESSION TIMER_SESSION` with the
original session directories for releases `6bfd42390cbe7382` and
`1760ac0a1e8aad7f`. The verifier requires matching archived snapshots
and qualified scanline and timer traces. The replay combines separate
experiments. It does not measure a native TSC-deadline interrupt.

Use wake-to-userspace time (ready plus resume) from each of 24 idle
and 24 loaded observations as a dispatch proxy. Exclude the original
tick sleep. Preserve burst order and rotate each series through every
start. Independently rotate synthetic tick service of 20, 50, 100 and
200 µs. Each admitted plan has 192 timing replays. The 96 proposed plans
per margin pair cover two workloads, two observed starts, two completion
models and 12 offsets including starts inside tick service. Offsets
differ from the earlier fixed-cost experiment. Each executed replay
checks five 100 Hz boundaries, network and USB eligibility and restoration.
The large sweep uses timing events only. Host tests also replay failures
against the RAM pixel presenter.

| Dispatch / tick reserve (µs) | Plans admitted | Runs late / executed | Failed after copying began |
| --- | ---: | ---: | ---: |
| 74 / 50 | 84 | 11308 / 16128 | 6742 |
| 260 / 200 | 72 | 3264 / 13824 | 2976 |
| 263 / 200 | 72 | 608 / 13824 | 560 |
| 264 / 200 | 72 | 0 / 13824 | 0 |
| 300 / 100 | 72 | 282 / 13824 | 132 |
| 300 / 150 | 72 | 47 / 13824 | 22 |
| 300 / 200 | 72 | 0 / 13824 | 0 |
| 300 / 250 | 72 | 0 / 13824 | 0 |
| 500 / 250 | 72 | 0 / 13824 | 0 |

At exactly the largest observed 263 µs, rounding releases up and cutoffs
down to integer cycles can exhaust the budget. The 264/200 pair leaves
only 1 µs dispatch slack and no tick headroom. Use 300/250 as a provisional
comparison for a future observation-only trial. It leaves 37 µs above the
largest dispatch proxy and 50 µs above the synthetic tick maximum. At
these settings replacing the 200 µs tick with 350 µs caused 342 misses,
132 after a write. Substituting one 500 µs loaded dispatch caused 3264
misses, 2976 after a write. These are correlated scenarios, not independent
samples or failure probabilities.

At 300/250 all 19752 phase combinations for window moves fit in either
completion model. Independent full redraws admitted 18503 of 19752.
Shared final completion admitted zero full redraws. Keep full redraws
on fallback unless independent visibility is established. Tick phase
was exact, copy budgets were in-sample and the 20 µs visibility margin
was assumed. No bound for timer entry, actual service or visibility is
established. No hardware programming, USB timing, GPU retirement, VT-d,
SSD or Wi-Fi change.

### Automatic IRQ0 timing audit

The Pro automatic diagnostic records at most 2,400 IRQ0 entry and completion
pairs in RAM during the desktop cycle. Service covers tick accounting, network
service and EOI. It excludes interrupt entry, sample storage and subsequent
preemption. Inter-entry variation relative to 10 ms includes any delays before
dispatch and cannot isolate hardware delivery latency or establish a bound.
The diagnostic brackets ACPI PM time with TSC reads at start, after tick 750
and at exit. Compare both calibration segments and review bracket widths before
using the conversion. Only groups contained within a workload window contribute
to its reported peak. The complete trace summary includes intervening work.

Replay a collected session with
`python3 tools/pro121_tick.py --release RELEASE SESSION_DIRECTORY`.
Physical results are pending. The audit preserves periodic timer configuration
and USB timing. It grants no GPU retirement, mapping, VT-d or wireless access
and requires no SSD commands.

The first physical timing run (049bae4b748869a9) recorded 1,541 ticks.
Service peaked at 20.33 us. Entry intervals ranged from 8.151 to 12.256 ms.
Both extremes were outside the worker windows. The two TSC estimates differed
by 0.014 ppm around 2,700 MHz.

### Tick interval context

Replay the follow-up using
`python3 tools/pro121_tick_edges.py --release RELEASE SESSION_DIRECTORY`.
The diagnostic keeps per-tick context in fixed RAM and prints the eight
shortest and eight longest intervals after capture. Each row includes the
following interval, interrupted privilege, counts of syscall and other
non-timer entries, last entry and last completed dispatch without intervening
entries. Dispatch envelopes can include time with interrupts enabled. A
suspended handler that resumes after another entry loses its completion tag.

The longest sampled masked section per interval comes from console, heap,
serial, physical allocator or a framebuffer blit chunk. Nested site counts
can overlap. IF must be clear at both hooks and no new dispatch may intervene.
This is partial coverage. The hooks cannot exclude internal changes to IF,
firmware pauses or measurement overhead. Nominal overlap uses the previous
entry plus 10 ms, not the hardware expiration time. It cannot prove causation.
The native follow-up is pending. Normal images omit the instrumentation.

The native context run (94c4e9ece6629863) placed a 1.810 ms surface copy
dispatch 2.5 us before the longest tick gap ended. The separately sampled
inner sections did not explain the gap. Eight consecutive intervals around
the second cluster had sleep as the last syscall and totaled 79.999 ms.

### Graphics windows and scheduler transitions

Replay the automatic diagnostic with
`python3 tools/pro121_windows.py --release RELEASE SESSION_DIRECTORY`.
For each selected interval the observer records the longest completed piece
of framebuffer blit, surface create, surface blit or surface copy work inside
the service window. An observed I/O yield ends a piece before enabling
interrupts. Its continuation starts another after masking them. An intervening
dispatch invalidates a piece. Checkpoints and yields are counted separately.
The I/O checkpoint threshold and the periodic tick are unchanged.

Event ages are measured backward from IRQ0 dispatch. They are the last
observed occurrences within that interval across all threads. A yield can
return without switching. A switch is recorded when a different runnable
thread is selected. Sleep observations bracket the sleep loop. The idle marker
identifies the first observed dispatch after entering the intact STI/HLT/CLI
sequence. Its return can occur later if the scheduler switches threads.
These timestamps do not prove continuous masking, hardware wake latency or
causation. Review coverage and discarded pieces before interpreting gaps.
The physical follow-up is pending. No live scheduling or device grants change.

The physical window run (78ba04c54ae9e4f7) observed a 1,806.85 us surface
copy piece spanning the nominal tick. It ended 4.28 us before IRQ0 entry.
Seven other entries followed the I/O yield marker by 0.34 to 0.48 us.
The window log omitted caller identity and individual checkpoint times.

### I/O yield attribution and graphics budget simulation

Use `python3 tools/pro121_callers.py --scenarios --release 78ba04c54ae9e4f7 SESSION_DIRECTORY`
to vary synthetic checkpoint spacing over previously observed overlaps.
For the new automatic image, omit `--scenarios` and pass its release and
collected session. Keep the verified staged ELF available for objdump.
The parser checks relative return-site fingerprints, rejects collisions and
unrecognized jumps, and resolves the USB storage checkpoint tail branch.
Tags identify the compiled caller, not a particular disk, transfer or cause.
The last yield and resume in an interval can belong to different calls.

After capture the kernel replays up to 4,096 observed checkpoints across
256 graphics pieces in RAM. Overflow, discarded pieces or incomplete caller
counts invalidate the report. Each piece starts with a fresh simulated
budget. Cuts occur at the first recorded checkpoint at or beyond the limit.
The model retains existing piece boundaries, excludes yield and rescheduling
cost, and holds the nominal tick fixed at previous entry plus 10 ms. This
estimates uninterrupted work and time to the next opportunity. It does not
predict actual dispatch latency. Real I/O budgets can span multiple commands.
The 4 ms native checkpoint policy, USB timing and device permissions remain
unchanged. Physical caller attribution awaits a new run.

The physical caller trial (7e2c3e7857f2f1a5) recorded 98 yields, including
71 in xHCI storage_bulk_transfer. A 1,808.52 us surface copy covered one
nominal tick. Across 1,547 graphics checkpoints the previous 250 us replay
estimated 88 cuts and 200.15 us remaining at that overlap, before yield cost.
The exit log lost 659 leading bytes at the 64 KiB boundary. The preceding
session snapshot supplied those bytes with a 45,989 byte verified overlap.

### Existing yield cost and graphics-only replay

The standard Pro automatic trial now uses the existing 128 KiB capture mode.
Replay with `python3 tools/pro121_yields.py --release RELEASE SESSION_DIRECTORY`
and the staged ELF. The first 256 paired observations fit in RAM. Overflow
or inconsistent pair counts invalidate the cost summary. A stack-local mark
brackets the existing interrupt-enable, yield and remask sequence. It includes
timestamp overhead and any intervening work, excludes admission checks and
does not measure end-to-end presentation latency. A dispatch may be a syscall
or interrupt. Samples with a thread switch are reported separately even if
they also include a dispatch. An uninterrupted sample has neither event.

Only framebuffer blits and surface create, blit and copy pieces participate
in the 250 us model. It preserves real boundaries and avoids counting the
last checkpoint twice when a piece already yielded there. Extra cuts are
priced using observed elapsed times as sensitivity scenarios. Graphics
samples can be sparse. Multiplying a median or observed maximum by the cut
count is not a bound or a prediction of future contention. The replay holds
tick phase fixed and does not shift later deadlines. Normal scheduler and
USB policy remain unchanged. Physical timing validation is pending.

The first physical yield trial (2a764242ae924728) returned 80 paired
observations. Only one was graphics work (24.28 us, four switches).
The GPU completion census was unstable, so upload observation was refused.
These are timing-only results. The new 128 KiB snapshots were cumulative.

### Repeated native framebuffer copies

The follow-up adds 16 unchanged 2560 by 1600 copies after the original
timer thread joins. The first is eligible 2.5 seconds after Help is ready.
Each subsequent copy needs an ordinary desktop wake at least 300 ms after
the previous copy finished. No new timer, yield request or graphics budget
is installed. Fixed capture storage now supports 8,192 checkpoints, 512
graphics pieces and 512 yield pairs. The 15 second desktop dwell is unchanged.

Use `python3 tools/pro121_repeat.py --release RELEASE SESSION_DIRECTORY`
with the staged kernel. Verify the copy times against pipe samples. Count a
framebuffer yield only if its calibrated interval fits fully inside a copy,
including the PM clock and rate uncertainty. Report copies without yields
and samples outside or ambiguous separately. Elapsed times can include
other work. The test measures framebuffer transfers only and cannot establish
a cost for GUI surface copies. A timing-only result without pipe observation
does not qualify the display. Physical results are pending.

### First framebuffer copy and I/O ownership (18 December 2026)

Release `aa8bdbd0a4d76587`, session `session-000662ea0b7afed6-00`,
recorded one uninterrupted yield in each of 16 repeated copies (median
0.830 us). The initial upload followed a different path. All 59 confirmed
uploads account for 5,502 chunks at the syscall's 64 KiB staging limit.
The scheduler recorded 5,235 framebuffer checkpoints. The difference is
exactly the first frame's 267 chunks (six rows per chunk, four in the last).

The raw TSC interval for yield 4 from xHCI storage_bulk_transfer encloses
the initial SYS_GFX_BLIT_RECT dispatch, its one 4,428 us graphics piece
with zero checkpoints, and the following IRQ0 entry. Both display stamps
fit inside that piece even allowing for the PM calibration brackets.
The trace recorded eight switches during the storage yield. Ownership is
inferred from this ordering and the scheduler invariants. No owner ID was
logged for the copy.

The scheduler permits an eligible desktop service thread to run while the
yielding thread retains I/O ownership. scheduler_io_begin refuses a different
owner. The graphics service window then completes the copy synchronously
and bypasses scheduler_io_checkpoint on every chunk. The host graphics test
reproduces 267 copies with zero or 267 checkpoints under the two admission
outcomes. The scheduler test verifies that service eligibility preserves
the original owner. Run `make test-graphics-service test-gfx-blit test-io-scheduler`.

Reducing the checkpoint threshold alone cannot bound the initial copy.
Investigate deferring the first upload to a free ownership boundary before
allocating staging memory. Do not yield a live private buffer under another
thread's I/O scope. No native scheduler, display or device policy changed.

### Deferring the startup blit (host investigation, 18 December 2026)

The candidate wait belongs at raw user syscall entry in
`dispatch_syscall_with_cancellation`, before reading the request, allocating
a staging buffer or switching address spaces. Limit it to a pending first
unscaled blit from the authorized compositor under foreign ownership.
Identify the compositor and startup generation from trusted state. Do not
inspect user geometry to decide whether to wait. Keep the continuation
ineligible for foreign I/O service while parked. On return, check cancellation
again, revalidate compositor identity and generation, then dispatch with
interrupts still masked through acquisition on CPU0. Leave the blit service
classification intact. Consume the pending marker only on successful copy.
Keep ordinary blits, nested self-ownership and early boot outside this trial.

The scheduler host fixture runs the actual wait queue with simulated switches.
An inner release leaves the desktop blocked. The final release wakes it, but
immediate reacquisition excludes it again. After the next release the desktop
can take its own scope. The previous owner's READY request remains pending
for its own turn. In a separate probe a one-tick timeout expired during a
synthetic 30 ms hold. The desktop became READY but could not run until release.
The ordinary wait has no deadline. A stalled owner can delay startup indefinitely.
Never force release or retry under a live staging allocation.

Separate host tests exercise the raw blit handler with both admission outcomes.
A free gate restores all 267 checkpoint calls. Invalid request size, null
pixels, lost display permission and allocation failure each stop the first
write. The dispatcher cancellation test covers a kill during an ordinary gate
wait. These tests do not wire a startup selector into the native dispatcher.
Run `make test-io-scheduler test-syscall-cancel test-graphics-service test-gfx-blit`.

The observed xHCI bulk loop polls controller completion without a desktop
acknowledgment. Its transfer deadline does not bound the enclosing I/O scope.
The recorded yield return is not a release timestamp, and the copy itself
occupied part of that yield. Before enabling deferral, passively record the
owner identity and depth at raw entry, outermost release, reacquisitions and
desktop dispatch timestamps across startups. Check the enclosing owner for
desktop dependencies. Measure actual startup delay separately in a later
opt-in trial. Keep the 250 us policy disabled during both steps.

### Startup ownership observation (18 December 2026)

The Pro automatic diagnostic records the first user SYS_GFX_BLIT_RECT
entry and handler return, successful I/O depth changes and scheduler
selections of the calling thread or the original owner. The existing
tick audit provides the TSC calibration. No syscall arguments, pointers or
thread IDs leave the kernel. The trace uses 64 fixed slots on CPU0 and
closes after the return, four outer releases and a desktop selection after
release. The first VM run exhausted the buffer during nested reads before
the desktop ran again. After four releases and handler return, retain only
outer acquisition and release counters and the first subsequent desktop
selection if still pending. Report after capture. Reject overflow, incomplete transitions,
unmasked samples and timestamps outside the calibration interval.

Replay a verified cumulative exit log with `pro121_startup.replay(text)`
from tools. A release at depth zero marks the decrement before wakeup.
Selection precedes the context switch. Reacquisitions count new outer
scopes between that first release and selection. With foreign ownership,
the entry-to-release measurement includes any intervening synchronous
copy work. It cannot predict the latency of a deferred copy. A free gate
at entry gives no foreign release measurement. Confirm the first upload
geometry separately against the existing upload trace.

Scope is the diagnostic scheduler, syscall entry and tick report only.
No deferral, budget or device policy change. Run
`PYTHONPATH=tools python3 -m unittest test_pro121_startup test_pro121_tick test_pro121_repeat`.
Physical evidence pending.

Native release `503544a281b369ad` (source `b50404183`), session
`session-000662ebd55d1268-00`, passed return and receipt validation.
The initial 2560×1600 blit ran inside an xHCI storage_bulk_transfer yield.
A different thread held SYS_OPEN_MODE at depth six throughout the
4,479.88 us syscall. It was selected 35.35 us after handler return and
finished unwinding 53.03 us after return. The first new scope began
12.48 us after release. Eighteen outer acquisitions intervened before
desktop selection with a free gate 1,010.25 us after release. The observer
retained three of those acquisitions in detail and counted fifteen more.

The 59 uploads still account for 5,502 chunks and 5,235 framebuffer
checkpoints. The first copy missed all 267, while all 16 repeated copies
yielded. This confirms the ownership conflict on this boot. Neither the
53 us tail nor the 1.01 ms selection interval predicts a parked wait.
Test the sequence with a registered waiter and competing acquisitions
before trying a one-shot startup wait. No native policy changed.

### Registered startup waiter simulation (18 December 2026)

The host scheduler fixture parks the desktop through `scheduler_io_wait`
at depth six, before reading a blit request. The final release wakes it.
Other READY continuations acquire their gate requests through the scheduler's
ordinary exclusion check. The fixture drives the actual acquisition, release,
round-robin handoff and selection code, with simulated context switches.
It checks that the desktop takes a fresh scope with interrupts masked and
that outstanding peer requests survive. Run `make test-io-scheduler`.

The native trace identifies the first three scopes and counts fifteen more.
It does not identify competing threads, their pending requests or the cursor.
The 29 cases vary the desktop's place in the rotation and work per peer.
The second acquisition includes the observed nested open. Each case ends at
desktop admission, so work after that point is outside the replay.

| Competing work before an eligible handoff | Cases | Outer acquisitions before desktop admission |
| --- | ---: | --- |
| No pending peer | 1 | 0 |
| One peer returning after PATH_CONTEXT | 2 | 0 or 1 |
| One uninterrupted batch (stress case) | 2 | 0 or 18 |
| Four peers handling 1, 1, 1 and 15 scopes | 5 | 0, 1, 2, 3 or 18 |
| Eighteen peers handling one scope each | 19 | 0 through 18 |

Registration preserves a turn across competing scopes. A release alone
does not dispatch the waiter. In particular SYS_OPEN_MODE and SYS_PATH_CONTEXT
normally reach the handoff on user return, while a validated directory
metadata attempt can take a different route. The uninterrupted batch tests
missing handoff opportunities and does not reconstruct those syscall returns.
These are possible orderings, not frequencies or a bound on wait time.
The original 1,010 us gap includes scheduling decisions with no registered
desktop waiter. Measure actual handoff opportunities and pending contenders
on the Pro before deciding whether to enable a startup wait.

### Startup handoff observation (18 December 2026)

In the automatic diagnostic kernel, take a snapshot after the first outer
release wakes waiters. Record calls to `scheduler_io_handoff` up to the
next selection of the first blit thread. This window can contain zero
calls. Each row records the calling role, syscall, ownership depth, whether
the caller could hand off if a request existed, pending and READY peers,
READY peers ahead of the desktop in cursor order, desktop readiness and
registration, and the target passed to `yield_to`. The initial snapshot
is a baseline and does not count as a handoff call.

Only read scheduler fields under the existing interrupt mask. In particular
do not call `io_thread_allowed` while sampling because it can register
requests. Record scan cycles, keep 64 rows in RAM and reject dropped rows,
inconsistent counts and timestamps outside the release-to-selection window.
The scan itself adds work. A clear rotation describes one instantaneous
queue ordering, not a prediction of how an earlier park changes the queue.

Replay verified exit logs with `pro121_handoff.replay(text)` from tools.
Run `PYTHONPATH=tools python3 -m unittest test_pro121_startup` for the
capture and replay fixtures. No desktop registration, native deferral,
budget or device policy change. Physical evidence pending.

Native release `3cb25e8565dfe54b` (source `d001d7087`), session
`session-000662ec9221e7d2-00`, passed return and receipt validation.
The desktop found a free gate and owned its first 2560×1600 blit.
The 4,660.34 us syscall included 267 checkpoints (230 then 37) and
one 29.94 us yield with four switches. All 5,502 expected framebuffer
checkpoints were present across 59 uploads.

At the desktop's own release four peers were ready and three were ahead
of its slot. The SYS_READ and SYS_PROCESS_CREDENTIALS handoffs at +16.80
and +41.57 us targeted other threads, with three and one ready peers ahead
respectively. The scheduler selected the unregistered desktop at +49.34 us.
Three queue scans took 1.85 us in total. No rows dropped. This is an
uncontended entry baseline. The earlier foreign SYS_OPEN_MODE release
still needs a matching handoff trace before evaluating native deferral.

Repeat B of the same image, session `session-000662ecccd7f714-00`,
again found a free gate. All 5,502 expected framebuffer checkpoints
were present. The first recorded storage_bulk_transfer yield came
5,861.86 us after blit entry, after the 4,688.97 us syscall finished.
The two handoffs at +15.99 and +40.72 us after release again had three
and one READY peers ahead. Both targeted peers. The desktop was selected
at +47.79 us. The three scans consumed 1.64 us. Neither free-entry run
qualifies a foreign-owner wait.

Repeat C, session `session-000662ecf0121e7d-00`, passed receipt and
recovery checks. The desktop owned the 4,665.92 us first blit. All 5,502
expected framebuffer checkpoints were present. Both handoffs targeted
peers at +17.05 and +43.11 us after release, with three and one READY
peers ahead. Desktop selection followed at +49.90 us. The scans consumed
1.72 us in total.

Across all three boots of `3cb25e8565dfe54b`, the first recorded
storage_bulk_transfer yield began 5.855, 5.862 and 5.863 ms after blit
entry. In the contended boot of `503544a281b369ad` it began 4.515 ms
before entry. Yield timestamps do not establish when the read began.
To distinguish ordering from transfer duration, observe the first
workspace open, bulk transfer entry and desktop readiness before the
first blit. Keep native deferral disabled pending a contended trace.

### Startup open and transfer ordering (18 December 2026)

The automatic Pro image uses separate process and xHCI objects. From the
tick audit start, timestamp OPEN and OPEN_MODE at interrupt-masked syscall
entry and again after namespace resolution. Keep the first twelve resolved
attempts and the first resolved /work attempt separately. An attempt does
not imply successful descriptor publication. Store no filename or payload.
For the first 48 accepted synchronous xHCI storage transfers record entry
before submission and successful completion after the inbound copy, along
with direction, size, I/O depth and desktop thread state. Match to a user
open by its raw entry stamp, including transfers during path resolution.
The transfer window includes CPU work and suspension, not just bus time.

Check the console claim against the first blit thread. Report the desktop's
existing main-loop timestamp at exit. Convert it using the PM calibration
brackets. Compare transfer spans, open entry, readiness and first blit
against the existing yield trace. A saturated prefix cannot rule out later
events. An absent workspace attempt remains unconfirmed. No forced overlap,
polling or timeout change, ownership wait or scheduling policy change.

Run `PYTHONPATH=tools python3 -m unittest test_pro121_order` and replay
`pro121_order.replay(text)` on the verified exit receipt. Physical test pending.

The first VM image saw no resolved workspace open. Also retain the first
OPEN_MODE kernel copy with a literal /work prefix, its raw syscall entry and
return status. This covers an attempt that fails during path resolution.
A literal prefix can differ from the final namespace. Correlate each
classification independently with transfer rows by raw syscall timestamp.

Native release `0f0a1e0db46b2aa4`, session `session-000662ed645c257b-00`,
passed recovery and receipt checks. The desktop claimed the console
10.65 ms and entered its main loop about 4.72 ms before the first blit.
The gate was free. All 5,509 expected checkpoints across 60 uploads were
present. The 4,607.70 us first blit returned 88.67 us before the first
workspace OPEN_MODE entered. Literal and resolved paths matched by syscall
timestamp. The open succeeded.

The first xHCI transfer began 17.10 us into the open. The 31-byte outbound,
512-byte inbound and 13-byte inbound transfers all matched that open at
depth six. At all three entries the desktop was neither running nor READY.
The 512-byte read took 1,741.65 us including an 82.49 us storage yield
starting 1,079.15 us into the read. The open itself began after the copy,
so a late transfer yield alone does not explain the lack of overlap.

A candidate controlled trial is one diagnostic-only userspace `srv_yield()`
before the first `desktop_present` on the inherited display. This gives
other runnable threads a turn without sleeping or holding a blit allocation.
It cannot guarantee selection of the file worker. Require a storage span
and foreign gate at blit entry before counting a contended sample. No such
yield, deferral or budget change was enabled in this run.

### Combined automatic trial (18 December 2026)

Keep the automatic startup measurement separate. Yield once from the
desktop before its first inherited-display presentation. After the existing
48 timer samples, retain 16 full-size unchanged copies with the existing
minimum spacing. The first four are controls. For the remaining twelve,
submit a read to a separate deskfs process and yield zero, one, two or
three times before the blit, cycling three times. Drain the checked reply
before the next request. Require all replies and worker retirement.

A VM pilot reading the same marker twelve times reached xHCI only once.
Use the workspace marker, README.txt, welcome.sh and nine existing small
trackpad trial artifacts instead. The worker only lists and reads. It
does not execute file contents. VM fixtures use synthetic data. There is
no cache invalidation, polling change, artificial sleep or forced ownership.

The diagnostic records the worker's last wake and first selection following
it, syscall and scope boundaries, and up to 96 initial xHCI transfers.
Correlate by raw open timestamp and scope sequence. Count a USB overlap
only when the same worker owns the gate and a transfer spans the copy.
Report missing transfer coverage separately from observed cache behavior.
Frame records track actual scheduler checkpoints, enclosing tick gaps,
switches and idle events. Scanline intersection is a geometric risk
indicator, not evidence of a visible tear. Idle counts do not measure watts.
Use the existing offline budget replay for 125, 250, 500 and 1000 us.

Run `python3 -m unittest discover -s tools -p 'test_pro121*.py'` and use
`pro121_paired.replay(text, cost, uploads)` for the verified native exit
log. The VM cannot qualify physical pipe observations. Production scheduler
and device policies remain unchanged. Native results pending.

### Combined return and registered waiter replay (18 December 2026)

Release `4848b315e2fc3d8e` reproduced the startup collision. The first
512-byte workspace read covered a 4470.5 us upload at depth six with
zero of 267 checkpoints. The remaining 58 uploads met their checkpoint
counts. All twelve later worker reads reached USB but none overlapped
a copy. Only the exit receipt contains the complete startup trace.

Run `python3 tools/pro121_waiter.py /path/to/exit.log` and
`make test-io-scheduler`. Hold the observed peer order fixed and model
the desktop parking before blit setup and waking at the outer release.
Times below are observed offsets from that release.

| Offset (us) | Recorded event | With registered waiter |
| ---: | --- | --- |
| 1.17 | Wake snapshot, one ready peer ahead | No dispatch |
| 2.45 | OPEN_MODE selects that peer | Same peer |
| 6.05 | PROCESS_CREDENTIALS returns without a target | Desktop selected |

Stop at that changed decision. The first recorded reacquisition at
13.90 us, 18 total reacquisitions and desktop selection at 1009.53 us
describe only the original run. Both host scheduler configurations
admitted the desktop into a fresh scope after the peer returned without
acquiring I/O. Reversing the order preserved the other pending request.

The model cannot predict wall time or USB latency. Parking removes the
original 4.47 ms copy from the owner's critical path and can change the
queue before release. Before a native trial, exercise cancellation,
request revalidation, cleanup and renewed contention at blit entry.
No production policy changed.

### Host checks before initial blit deferral (18 December 2026)

Run `make test-io-scheduler test-syscall-cancel test-graphics-service test-gfx-blit`.
These tests leave the native blit classification and USB timing unchanged.

* Both scheduler fixtures retain the desktop reservation through 18
  successive reacquisitions and admit a fresh scope after dispatch.
  Forced thread removal while parked at depth six, after wake, and during
  renewed ownership clears the desktop request and wait linkage. It
  preserves the other pending peer and the live owner's nesting.
* The IDT fixture models an ordinary gated first blit. A pending exit
  before entry or during the wait prevents handler execution. Cancellation
  during the handler or handoff exits only after the handler unwinds.
  A fresh call succeeds after each case.
* The graphics fixture runs 17 cases with zero and 18 simulated renewals.
  No user read or staging allocation occurs while parked. On admission
  the real rectangle handler reads the current request, including a
  replacement source. Test malformed headers, stride, mappings, display
  authority, allocation failure and first or second chunk failure.
  Verify address-space restoration, free staging storage and close the
  service window on error. The fixture passed ASan with leak detection
  and UBSan. Earlier chunks can remain visible after a later failure.
* These are separate fixtures with simulated context switches, a stubbed
  IDT handler and modeled admission in the graphics test. A pending exit
  during a copy allows cleanup before exit. Forced removal of a running
  owner with a live allocation is outside these tests.

Before a physical trial, exercise the combined diagnostic path in a VM.
Keep admission ahead of any user request read and preserve the existing
cancellation checks. Check that only the intended desktop startup call
can wait, that the owner can make progress, and that a successful wake
leads to a held service window. No native deferral or budget is enabled.

### Initial blit deferral in the automatic diagnostic (18 December 2026)

Only the automatic Pro diagnostic builds with `SRVROS_PRO121_DEFER`.
At the first userspace rectangle blit, require the successful console
claimant's slot and thread identity, active capture and scheduler services.
A foreign I/O owner routes that call through the existing gated syscall
path. This preserves the cancellation checks, reads the user request after
admission and performs a normal handoff after cleanup. A free gate and all
later blits keep their previous classification. No service budget changes.

Build and exercise both paths on disposable Q35 disks from the repository root.

```sh
make -j2 build/pro121-auto/srvros.elf build/pro121-auto/initramfs.tar build/pro121-vm/srvros.elf
python3 tools/hardware_boot.py stage --desktop-volume 8adf57e0 --pro121-auto
# Set release to the identifier printed by stage.
python3 -I tools/pro121_defer_smoke.py "$release" --ram-owner
python3 -I tools/pro121_defer_smoke.py "$release"
```

The VM fixture substitutes a separate kernel in a temporary copy of the
staged payload. Its scheduler starts a RAM-only thread before the entry
snapshot, holds six nested scopes and yields to the desktop. The fixture
has its own kernel digest and FIXTURE_PASS status. Only the second command
using the original kernel can produce release evidence. Keep the fixture
out of every install. Each run prints the directory containing its JSON
results, first admission, paired uploads, startup edges and serial log.

Staged release `913724592602ab1e` (source `9a8fd3061`) passed with the
gate free and no deferral. The fixture exercised the contended path.
The final release woke the registered desktop, which resumed with no
owner and acquired a fresh depth-one graphics window. Both first copies
completed 267 checkpoints. The fixture's release-to-selection interval
was 3.23 ms with zero explicit handoff opportunities. This was ordinary
scheduler selection, so the earlier replay's 6.05 us handoff remains
unverified on hardware. No VM duration estimates native latency.

Both runs completed all 12 worker reads through emulated USB. No transfer
spanned a follow-up copy. Both saved cumulative receipts, unmounted the
workspace cleanly and reset. Physical probes refused Q35. Native acceptance
still requires a real contended entry, evidence of the original owner and
its release, the registered wake, clean admission, actual upload checkpoint
coverage and normal return. A free first entry cannot establish contention.

### Native first blit deferral verified (18 December 2026)

Release `913724592602ab1e`, session `session-000662ef38f9073b-00`.
The first workspace open held six levels of the I/O scope at blit entry.
Its incoming 512-byte transfer completed 10.62 us after entry. The outer
release followed at 27.58 us. The wake snapshot showed the registered
desktop READY with one peer ahead. Relative to that release, OPEN_MODE
handed off to the peer at 2.68 us and PROCESS_CREDENTIALS targeted the
desktop at 6.81 us. Selection occurred at 7.32 us without reacquisition.
Admission occurred 36.69 us after syscall entry.

The 2560 by 1600 copy acquired its own scope and completed 267 of 267
checkpoints in 4.60 ms. All 60 uploads met their expected counts. The
12 later reads reached USB without spanning a repeat copy. The first
upload intersected scanout geometrically. This run establishes deferral
under real contention on one boot, without establishing tear-free output
or a latency bound. The 250 us budget remains simulated only.

The three receipts, EFI release, recovery and cleared one-shot entry
verified. No changes to production scheduling, USB timing or device gates.

### Automatic framebuffer service trial (18 December 2026)

Release `5ef884921f07f82d` from `ab536ed2b` enables
`SRVROS_PRO121_FB250` in the automatic diagnostic. Use the two VM commands
in the initial blit deferral section. No installation or physical boot
was performed for this result.

During active capture the original console claimant must own a fresh
depth-one unscaled rectangle blit with the PM clock available. Start a
per-frame clock and yield on the first completed chunk at or beyond 250 us.
Restart after resumption to exclude other threads' work. The existing
4000 us checkpoint path remains in effect outside this trial. A synchronous
foreign-owner copy cannot yield. The first busy blit still waits before
reading the request. No scanline scheduling is enabled.

The post-run encoder groups up to four yield intervals per line using
time deltas and repeated caller tags. Replay checks the linked call sites,
individual timestamps, totals and per-copy eligibility. The 128 KiB log
limit and periodic logging schedule remain unchanged. Verify every
cumulative receipt, including session-b.log when the VM crosses a second
periodic save. Reject interleaved or truncated data.

| VM | First checkpoints | First yields | Eligible uploads | Framebuffer yields | Longest elapsed time at a budgeted checkpoint |
| --- | ---: | ---: | ---: | ---: | ---: |
| Exact release, free entry | 267 | 88 | 46 of 47 | 2318 | 3492 us |
| Separate six-level RAM owner | 267 | 84 | 58 of 58 | 2316 | 3553 us |

Both verified runs retained four receipts, twelve worker reads reaching
emulated USB, zero dropped windows and a clean reset. The exact release
used the existing fallback on repeat index 9. The worker owned I/O across
that copy. No individual transfer spanned it. The other 15 repeats and
all 16 fixture repeats yielded. The threshold is a checkpoint decision,
not an upper bound on chunk duration, dispatch latency or visible tearing.

Earlier VM observations exposed a worker-owned repeat and a second
periodic save. The verifier now checks ownership for every repeat and
validates both receipt sequences. One fixture run had interleaved output.
Another encountered SYS_EXEC before fixture injection and exhausted the
64-entry startup trace. Neither was accepted as a six-level test. Native
timing and contention remain unverified for this budget.

### Native framebuffer service comparison (18 December 2026)

Release `5ef884921f07f82d`, session `session-000662f174b36a21-00`,
compared with `913724592602ab1e`. All three receipts and the recovery
image verified. The passing VM and native runs used the same staged image.
At startup a 512-byte workspace read completed 23.59 us after entry.
The registered desktop resumed 7.18 us after release and gained admission
48.85 us after entry. The first copy took 4636.41 us with 267 checkpoints
and 17 yields. Across 60 budgeted uploads the trace counted 5509 checks,
344 yields and a maximum 267 us elapsed at a checkpoint.

| Measure | Previous | 250 us trial |
| --- | ---: | ---: |
| Median of 16 owned repeat copies (us) | 4540.76 | 4556.59 |
| Yield count across repeats | 16 | 272 |
| Time inside yields including switches (us) | 56.13 | 128.87 |
| Share of repeat copy time | 0.077% | 0.177% |
| Longest tick gap enclosing repeats (us) | 10001.63 | 10000.89 |
| Longest tick gap overall (us) | 11724.15 | 11689.05 |
| Mean IRQ0 service (us) | 3.17 | 3.30 |
| Peak IRQ0 service (us) | 18.82 | 20.75 |

Both boots recorded 1541 ticks. In both, the longest gap crossed the
nominal tick inside SYS_GUI_SURFACE_COPY. The trial's surface copy window
lasted 1923.64 us and ended 4.47 us before interrupt entry. Investigate
this separate path before attributing system-wide jitter to framebuffer
uploads. These are entry gaps and service durations. Hardware delivery
latency, a hard upper bound and tear-free presentation remain unverified.
No production budget, USB schedule or device gate changed.

### Automatic surface copy trial (18 December 2026)

Release `318317db796dab22` from `ddeb9965a` retains the framebuffer
trial and adds `SRVROS_PRO121_SURFACE250` only to diagnostic objects.
The Help commit uses SYS_GUI_SURFACE_COPY to populate a private desktop
cache. The desktop publishes that cache after the copy succeeds. Each
chunk rechecks the surface and access rights, copies at most 64 KiB into
a temporary allocation, then writes the validated user destination.
The existing checkpoint comes after the complete chunk.

Use the 250 us clock only for the original claimant in a fresh,
depth-one owned scope with a PM reference. Each caller has its own
token, cleared before the window closes. Other clients, nested scopes,
foreign-owner fallback, creation and blitting retain existing behavior.
The host tests exercise ownership loss, short and incomplete traces,
padded destinations, failed second chunks and the foreign-owner path.
A partial failure may leave a written prefix in the unpublished buffer.

Use the two automatic VM commands from the initial deferral section.
The verifier matches each yield to the linked syscall checkpoint, checks
the 108 chunks, validates the result and rejects ambiguous readbacks.

| VM | Surface yields | Minimum trigger (us) | Maximum checkpoint elapsed (us) | Longest interval between service boundaries (us) |
| --- | ---: | ---: | ---: | ---: |
| Exact release | 37 | 250 | 457 | 516 |
| Separate six-level startup fixture | 33 | 253 | 439 | 512 |

Both runs verified four cumulative receipts, the 267-checkpoint first
frame, 16 repeat copies, 12 workspace requests and clean resets. These
timings include VM effects. The threshold applies at a completed chunk.
Compare native tick gaps, surface work and yield cost with the
framebuffer-only release `5ef884921f07f82d` before drawing conclusions
about interrupt jitter. No production or hardware policy changes.

### Native surface service comparison (18 December 2026)

Release `318317db796dab22`, session `session-000662f32ebadf95-00`,
compared with `5ef884921f07f82d`. All three receipts verified, the
one-shot entry cleared and the recovery image verified. The first
frame again deferred behind a 512-byte USB read and completed all 267
checkpoints. There were no dropped service windows.

The Help surface readback used 108 checkpoints and seven yields. The
longest interval between service boundaries was 262.15 us, down from
1923.64 us uninterrupted. The trial took 1887.51 us including 58.13 us
in yields. One yield spanning a tick and eight thread switches accounted
for 55.40 us. The complete yield duration includes other threads' work.

| Metric | Framebuffer only | Framebuffer and surface copy |
| --- | ---: | ---: |
| Maximum tick entry gap (us) | 11689.05 | 11010.75 |
| Mean IRQ0 service (us) | 3.30 | 3.11 |
| Median of 16 owned framebuffer copies (us) | 4556.59 | 4649.82 |
| Framebuffer yield share | 0.177% | 0.175% |

The tick gap ending at the surface-copy checkpoint was about 10228 us.
The three longest gaps ended just after storage_bulk_transfer yielded.
SYS_MOUSE_SCAN was the last completed syscall in those intervals. These
observations do not identify the cause or measure interrupt delivery
latency. Compare ownership and interrupt masking across those transfers
read-only before considering any policy change. This is a single boot
per configuration. No production scheduling or device changes.

### Read-only xHCI service timing (18 December 2026)

In the previous surface-copy run all three longest IRQ0 entry gaps
ended inside the session-a.log save. The last yield site before each
entry was storage_bulk_transfer. A call-site fingerprint alone cannot
distinguish time spent polling from time spent servicing another thread.

Release `6008690d3e1cfb1d` from `1f1eccfe9` adds a CPU0 RAM trace to the
automatic diagnostic. Keep the original doorbell, event reads, 256-spin
clock sampling, 1000 us service decision, wait threshold, deadline,
quarantine and completion handling. There are no new PM timer or
controller reads. Record ordered TSC stamps after the existing initial
clock sample, on both sides of existing service calls and at successful
return. The measurements add execution time and do not change policy.

Count every transfer. Keep up to 128 service intervals with a transfer
ordinal, direction, length, owner depth, syscall, spin delta inputs,
existing PM samples and tick counts. Never retain the data buffer or its
address. Emit the summary after tick collection stops. A changed owner,
overflow, incomplete transfer or mismatched yield invalidates the trace.
Replay the exit receipt with `pro121_usb_gap.replay(text, cost)`. Match
storage yields by their linked call site and timestamps. Correlate the
eight longest tick intervals with service calls and check whether the
preceding poll crossed the nominal tick. An unchanged interrupt epoch
does not by itself prove continuous masking. Controller completion
observation is a software timestamp, not the hardware completion time.

Use the two VM commands from the initial deferral section. The exact
image completed 219 transfers and the RAM-owner fixture completed 216.
Both saved four cumulative receipts and reset cleanly. Neither reached
a USB yield or wait. The host fixture exercises a yield followed by a
wait on the same command, checks the tick join and rejects malformed
records. Native correlation is pending. Both graphics budgets and the
existing hardware gates remain in force.

### USB poll and yield interrupt-enable observations

Release 6008690d3e1cfb1d recorded 271 transfers, 36 yields and no waits.
Five of the eight longest intervals crossed the nominal tick in a poll
during the session-a.log save. Their IRQ0 entries followed the service
boundary by 0.96–1.19 µs. The worst gap was 10.983 ms. The original
timestamp helper required IF clear, which limits that evidence.

The automatic Pro version 2 trace reads RFLAGS.IF independently of the
timestamp at poll start, service entry, service return and transfer
completion. A resumed poll starts with the service return sample.
Fast transfers contribute to the aggregate entry and finish counts.
For each IRQ0 in a service interval, record the interrupted context's
saved IF bit by tick index. The raw encoding reserves zero for missing
data, one for clear and two for set. The replay exposes ordinary 0/1
bits and keeps version 1 evidence separate. A service interval may
include a task switch. Samples cannot prove continuous masking, identify
the interrupted task on their own or measure timer assertion time.

Use the same automatic build and both VM checks above. Exercise both
flag values and malformed traces with test_pro121_usb_gap.py. Keep
the USB loop, scheduler, controller and device ownership unchanged.

### Consecutive USB transfer timing

Release b79a37ce661aa30c saw IF clear at all 271 transfer boundaries
and around 35 yields. Six timer entries during yields had saved IF set.
The largest interval was 11.346 ms. Transfer 238 started polling 266 µs
after the nominal tick. Seven intervening transfers had no service
record between the end of transfer 230 and the start of 238.

The automatic Pro version 3 diagnostic retains up to 512 transfers,
including those with no yield or wait. It reuses the existing post-doorbell
poll start and software completion samples, including IF. It records
dispatch epoch and IRQ0 count at those boundaries. The first chain row
starts with absolute counters. Later rows encode deltas from the preceding
finish, followed by within-transfer deltas for each counter. Flag bits
0 and 1 are start and finish IF. Print only after collection closes.

Use the same two VM boots and replay command. Check chain length, startup
prefix, service coordinates, IF totals and peak tail before interpreting
a capture. A gap includes setup and other work between the two samples.
A time inside a transfer can include a yield. The longest interval report
locates the estimated tick relative to transfer start and counts preceding
transfers without service. Inspect gap epochs and ticks before grouping
these into a burst. Endpoint IF does not establish continuous masking.
Neither hardware completion nor timer assertion is timestamped.

### Display-only flips with inherited mappings · 2026-12-18

**Decision.** The observed Pro layout has space for one additional
full-resolution image in the verified external run. It cannot reproduce
the Air desktop's two private slots while leaving the original in reserve.
An original-plus-one experiment is geometrically plausible. Neither
mapping ownership nor permission to write a spare follows from this result.

Compared upstream `981944a06` with Pro `302233922`. The two Air profiles
share [desktop rotation](../../kernel/src/drivers/intel_bdw_desktop.inc)
and [platform operations](../../kernel/src/drivers/intel_gt_desktop.inc).
At session start they check both translation vectors, exchange GGTT
entries for private RAM, invalidate and verify. During rotation they
update the back image with the CPU, arm Pipe A, check completion and
retire prior readers before reuse. At exit they return to the original
and restore both vectors. The fixed mappings during rotation depend on
that setup. A separate [existing-mapping diagnostic](../../kernel/diagnostics/intel_bdw_existing_flip.c)
requires a live transfer, visibility and reader retirement even with zero
GGTT writes. The [Air7,2 v55 result](../intel-bdw-stolen-scanout.md#native-v55-ownership-gate-result)
stopped at firmware transfer.

| Profile | GPU | Pixels | Pitch in bytes | X tiles per row × rows | Pages per slot |
|---|---|---|---:|---|---:|
| Air7,1 | 1626 | 1366 × 768 | 5632 | 11 × 96 | 1184 |
| Air7,2 | 1626 | 1440 × 900 | 6144 | 12 × 113 | 1484 |
| Pro12,1 | 162b | 2560 × 1600 | 10240 | 20 × 200 | 4160 |

Each profile includes 128 extra translations. The Pro reserves another
32 pages for alignment. The Air GPU offsets 0x10200000 and 0x10800000
are 1536 pages apart. Reusing them for Pro slots would overlap by 2624
pages. On this Pro those offsets also alias the first visible tile.
The upstream 16-bit damage mask cannot cover 20 columns. The local
[family helper](../../kernel/include/srvros/intel_bdw_surface.h) handles
20 columns in RAM, but the desktop still requires one allocation band.
Both the desktop binding and the [primary flip validator](../../kernel/diagnostics/intel_bdw_primary_flip.c)
are specific to 1626. Preserve their refusal of unsupported devices.
Each Air passed all 22 host desktop modes on upstream and on this branch.
A separate host check used the Pro ID, 2560 × 1600 source, 10240-byte
pitch, original offset zero and each aligned spare offset in turn.
The unmodified primary validator rejected all 51 before device callbacks.
This tests software admission only.

#### Replay of three Pro boots

| Release | Session | Blitter state |
|---|---|---|
| `6008690d3e1cfb1d` | `000662f39709d973-00` | Firmware queue preserved |
| `b79a37ce661aa30c` | `000662f3c51cf31b-00` | Disabled |
| `3efb02c544bd2fb6` | `000662f3f527ab7e-00` | Disabled |

Each replay preserved the whole X fence [0,8704) and the 64 KiB blitter
[16111,16127). The external run [8704,16111) provides 7407 pages. Its
51 aligned candidate starts overlap. The first candidate [8704,12864)
is backed by graphics-reserved pages [8705,12865). Two slots would
need another 913 pages. Even ending the second immediately after its
fetch tail leaves an 881-page deficit. The unused-looking area inside
the inherited fence was excluded from the spare scan. No claim about
its availability follows from the fence size.

#### Narrowest remaining experiment

First simulate a single flip and return with the original image untouched,
a saved copy of the candidate and failed completion paths. Sustained
rotation with only these two targets would need exclusive control of
all original-image writers including the console, and separate recovery
for the original content. The flip binding has one byte count for both
targets. Use the proven common 4128-page translation extent when modeling
the pair. The extra 32 alignment pages of the spare are outside the
verified boot image and fetch tail. Prove that the old target stopped being read
before drawing into it. Retain both surfaces on ambiguous completion.
The [inherited mapping audit](macbookpro12-1-vtd.md#can-the-graphics-unit-alone-isolate-the-pro)
still requires firmware handoff, protection from peer writes, prior
traffic completion and cache visibility. The Pro's temporary CPU guard
and link-only PSR sample do not supply those guarantees. Keeping GGTT
entries fixed removes the translation exchange and its invalidation
step. It does not establish ownership. No native provider is enabled.

Replay from SrvrOS with the archived session folder including exit.log.

```sh
python3 tools/pro121_graphics_isolation.py --release "$release" "$session"
PYTHONPATH=tools python3 -m unittest test_pro121_graphics_isolation
make test-intel-bdw-surface test-intel-gt-air71-desktop test-intel-gt-desktop
make test-scanout-transfer test-intel-bdw-stolen-scanout test-intel-bdw-primary-flip
```

### Original-plus-one flip simulation · 2026-12-18

Run `make test-pro121-original-flip` for the
[host-only model](../../tools/test_pro121_original_flip.c). The host uses
the family damage and X-tile copy functions on full-size RAM images.
It models the plane independently. No native admission, MMIO, GPU
mapping, engine retirement or timer policy changes are involved. The
simulator assumes exclusive writers, stable mappings, peer exclusion,
route ownership, visibility and auxiliary-reader control. The actual
Pro has no such grant.

Use the original at GPU offset zero and one candidate outside the
inherited fence and below the protected blitter. The model counts 51
aligned starts and exercises the first and last. Only 4000 image pages
per slot may change. It checks the 128-page translation tails and 32
padding pages as canaries. The original's final 32 pages exist only in
the test allocation. Save each image before drawing. The two backups
together cost 31.25 MiB, excluding the compositor image and metadata.

A programmed surface may remain pending. Require a fresh sequence,
frame advancement and two matching live reads. Hold both buffers until
a later sample confirms the same target and retirement of prior readers.
The model allows 256 observations and 100 ms per transition, including
that last check. These are synthetic bounds. It does not measure real
time, panel output or cache visibility.

| Presented frames | Total flips including handback | Return sequence |
|---:|---:|---|
| 0 | 0 | Verify originals |
| 1 | 2 | Flip back to the untouched original, then restore spare |
| 32 | 34 | Refresh and flip to spare, restore original offscreen, flip back, restore spare |
| 33 | 34 | Restore original offscreen, flip back, restore spare |

The tests decode every displayed pixel in RAM, check pending damage on both
buffers and compare both restored images with their initial patterns.
Cancellation before posting can discard prepared work. Once posted,
wait for latch and retirement. A stale observation, missing frame
advance, uncertain store, lost ownership, failed visibility or corrupt
snapshot stops the model with both buffers retained. No retry, blind
return flip or release is allowed in that state. Fresh fault fixtures
are independent sessions. Backup checks detect the injected corruption
and are not a hardware integrity guarantee.

The first physical question remains whether the spare can be held
exclusively and its contents made visible to the display. The original
also needs all competing writers stopped before sustained reuse.
Simulation does not authorize either step.

### Ownership for a single reversible flip · 2026-12-18

**Keep the Pro observer read-only.** A single excursion to an
existing spare and back avoids changing GPU translations and avoids ever
drawing into the original. It still needs a live owner before the first
CPU alias or plane write. None of the three archived sessions in the
[comparison](#display-only-flips-with-inherited-mappings--2026-12-18)
establishes that owner. No boot or device access is part of this audit.

#### What the hardware records establish

Replayed the same three releases with the graphics isolation tool and
the CPU, PSR, GT, port and retirement checks from `pro121_session`.
Both queue states yielded the same limits.

* Pipe A reported offset, programmed base and live base zero in both
  samples with control 0x98000400 and stride 10240. Keep the original
  X fence [0,8704), image and 128 fetch translations intact. Block writes
  through its aliases as well. The repeated first tile is live content.
* Only the first external candidate [8704,12864) has the Pro CPU guard
  evidence. Its GPU base is 0x02200000. The corresponding aperture span
  is [0xb2200000,0xb3240000). Its graphics-reserved backing is pages
  [8705,12865) relative to the stolen base. The other 50 aligned starts
  are overlapping geometry choices. Do not transfer the guard evidence
  to another choice. Keep the firmware ring [16111,16127) reserved.
* [The temporary guard](../../kernel/src/drivers/pro121_owner.inc)
  checks both CPU views, nine translation-table pages, the fence and
  the primary control page. It denies aliases and **closes** before
  [the GT observation](../../kernel/src/drivers/pro121_gt.inc) obtains
  its display token. The token is later released. The guard cannot
  authorize a writable view or plane access. Only selector 3 matched
  strict UC in both views. Visibility and safe X-tiled writes are separate.
* The console was muted and no pending flip was sampled. PSR was disabled
  with link status 0x04000000. The conservative auxiliary check still
  recorded reason 6. No observation retired readers. The software
  blitter seal and stable firmware fields give no continuous firmware
  exclusion. The peer audit establishes neither protection from DMA
  into the spare and control paths nor completion of earlier writes.
  No actual conflicting write is inferred.

#### Software ownership is narrower than the required hardware rights

Run `make test-pro121-flip-ownership`. The [host test](../../tools/test_pro121_flip_ownership.c)
links the actual display lock, boot gate, interval registry, transfer
admission and blitter port in an isolated process. It never supplies
a device callback or framebuffer. An active shared user prevents
acquisition. The exclusive pin then blocks participating clients, stale
tokens and early release. The registry can hold each full spare separately
and refuses all 2601 overlapping claims, including duplicate requests.
The ring and boot fence stay reserved. Uncertain release blocks reentry.

[Transfer admission](../../kernel/src/scanout_transfer.c) rejects both
4128 and 4160 pages before it can examine live ownership. Its
[fixed original vector](../../kernel/include/srvros/scanout_transfer.h)
holds 4096 entries, 32 short of the fetch requirement and 64 short of
the entire reservation. The test checks both sizes without a competing
claim, with all five assurances declared synthetically. A 4096-page
control reaches the assurance check but omits required translations.
Never truncate the vector or claim independent portions as one grant.
The [Air existing-flip experiment](../../kernel/diagnostics/intel_bdw_existing_flip.c)
also fixes its own slot, backing, image and restoration sizes. Increasing
one constant or adding device 162b would leave the ownership gap open.

#### Minimum contract for any future trial

1. Keep ordinary output away from the original from entry through clean
   handback. Use a quiet pre-desktop boundary with no presenter, staging
   client or pending console flush. Do not sync by painting into the
   original. Pin the display gate and protect the exact route, original
   aliases, spare, control registers, table and ring in one lifetime.
2. Require a same-boot firmware handoff or verified exclusion, exclusion
   of engine and peer accesses, completion of prior traffic, and no
   outstanding readers of the spare. The current records supply none
   of these continuous guarantees. Stop here under the current limits.
3. A future provider would have to allow one controlled CPU view while
   denying competing aliases. Save and verify only the spare's 4000
   image pages (15.625 MiB). Leave its 128 translation-tail and 32
   padding pages untouched. Prove cache visibility before publication.
4. Validate both complete vectors and all rights again before each leg.
   Require an advancing frame, matching live reads and an independent
   reader check. Preserve the original unchanged for the reverse leg.
   Returning to base zero alone does not prove that the spare is idle.
5. Only after confirmed return and spare reader retirement may the
   provider restore and verify the spare, close its alias and release
   the display pin. After uncertain posting or lost ownership, retain
   both ranges and the backup. Never blindly retry, repaint or release.

The next useful host experiment is a single continuous, read-only
reservation of the full candidate vector with simulated proof loss
between stages. The first hardware dependency remains an actual source
of firmware and peer exclusion. A larger software record cannot supply it.

### Host-only single-flip ownership model · 2026-12-18

Run `make test-pro121-single-lease`. The [fixture](../../tools/test_pro121_single_lease.c)
links the real software display lock, boot gate, interval registry,
scanout space allocator and blitter submission seal. A synthetic provider
supplies the hardware assurances. Only ordinary process RAM is accessible.
The host binary contains no original framebuffer pointer or MMIO backend.

The model records all 4160 entries of the first spare in one immutable
33,280-byte baseline. It imports the complete range into the lower-level
scanout space under a simulated handoff. It never opens the production
transfer object, whose 4096-entry limit remains in place. The original
fence and 16-page firmware ring stay reserved throughout. No translation
is installed, invalidated or restored by the fixture.

The provider must hold a single generation from admission to handback.
It attests firmware, engine, DMA, reader and cache rights along with
writer exclusion, prior DMA completion and the display route. The model
checks the pinned token, boot gate, both interval serials, lease identity,
alias count, monotonic clock and all 4128 original and 4160 spare entries.
Admission checks the expected synthetic vectors before copying the spare
baseline. Later checks also compare the live spare with the saved vector.

| Phase | Required evidence |
|---|---|
| Backup | Original live, spare idle, one controlled alias, verified backup |
| Paint | Same lease on both sides of every chunk, fresh visibility and readback |
| Forward and return | Alias closed, distinct completion sequence, frame advance, matching programmed and live addresses, subsequent reader check |
| Restore | Original live again, spare readers gone, backup intact, same controlled view and visibility checks |
| Release | Both translations unchanged, spare restored, no open alias, full final check under serialization |

Backup, paint and restoration each process the 4000 image pages in
chunks of at most 64 pages. Check all 128 fetch-tail and 32 padding
pages for untouched contents. A successful round trip makes two
simulated posts. A failure after exposure quarantines the lease,
preserves the pin and backup, and stops further work. No speculative
return follows an uncertain post.

The [runner](../../tools/pro121_single_lease.py) starts each case in a
fresh process. It checks 46 targeted failures and separately changes
the provider generation at each of the successful run's 400 checkpoints.
It checks the exact partial image and the number of pages copied and
posts issued at failure. The existing rotation model separately tests
asynchronous completion, reader delays and bounded polling.

Continuous protection is a provider assumption between checkpoints.
A loss and reacquisition must invalidate the generation even when the
rights look identical again. Snapshots alone cannot establish this.
The tests provide no physical ownership, timing, visibility or flip
qualification. Production scheduling, USB, the SSD, Wi-Fi fencing,
GPU retirement and VT-d are unchanged.

The [continuous exclusion replay](macbookpro12-1-vtd.md#continuous-exclusion-for-one-display-round-trip)
adds paired firmware and peer DMA cases. With the spare live, a simulated
writer changes the last image word and restores it before the reverse
flip check. An independent simulated reader sees the changed word.
A provider generation change stops both cases after one post and retains
the resources. When the provider silently reasserts the same rights and
generation, both cases pass all 400 checks and final byte comparisons.
The runner requires these two false negatives to remain distinguishable
from a qualified run. Revocation can stop further work but cannot undo
an already visible change.

### Destination protection and cooperative exit · 2026-12-18

The [three-boot replay and handoff design](macbookpro12-1-vtd.md#destination-protection-and-cooperative-exit)
found that the selected spare's minimum protected range includes a page
outside the observed run. Matching protected ranges on both remappers
cannot implement peer-only exclusion. Keep the Pro observer read-only.
A future cooperative EFI record can check continuity through boot but
cannot independently prove the absence of firmware or DMA writers.

### Pro observation-only EFI handoff · 2026-12-18

The standalone [observer](../../boot/pro121-handoff/observer.zig) is
excluded from normal builds and installation. Its only output is a
versioned observation in one reserved EFI ACPI NVS page under its own
configuration table GUID. It publishes no ownership or permission bits.
The loader and VM use the same callback and page layout. Neither the Air
selector nor the SrvrOS kernel boot path changes.

* The producer identifies segment zero 00:02.0, 162b:8086, subsystem
  013f:106b, and loads the sibling BOOTX64.EFI from the same volume and
  release. It binds the page to its address, release, a TSC boot sample
  for correlation, CPU ID and SMI count. This is no authentication or
  continuous firmware exclusion.
* Each pass brackets 1,048,576 GGTT entries with configuration, pipe A,
  primary plane and fence checks. Compare both SHA-256 digests and check
  the original fetch extent, spare run, reserved ring backing, repeated
  first-page aliases, guard and separation of the NVS page. The only PCI
  protocol operations are location and reads. No PTE destination is
  dereferenced. The observer does not sample queue registers that need
  GT wake or infer the inherited queue state from ring translations.
* The callback compares the reserved page with the captured record,
  checks zero fill and CPU continuity, copies once and publishes the
  marker last. It uses no EFI services. Duplicate notification clears
  the marker. A returned child closes the event, clears the page and
  removes the table before freeing the allocation.
* The [VM child](../../boot/pro121-handoff/child.zig) exits boot services,
  checks the system table and final memory map, then compares the exit
  record with an independent synthetic survey. Its known test release,
  nonce and synthetic flag are separate from the native observer. A real
  kernel importer still needs independent release and boot correlation,
  safe mapped table bounds, CPU continuity and live Pro revalidation.
  No Pro boot is armed. The [DMA and firmware limits](macbookpro12-1-vtd.md#destination-protection-and-cooperative-exit)
  continue to apply.

Run `make test-pro121-efi` for host fault injection and
`make vm-pro121-efi` for the disposable OVMF test. The latter uses
Q35 with KVM or TCG, copied variables and a temporary FAT image. No host drive,
network adapter, hardware passthrough or emulated VT-d unit is attached.
The synthetic launcher, producer and child are VM fixtures only.

Validation on Ubuntu with Zig 0.15.2 and QEMU Q35/KVM passed the
three host cases and the complete OVMF trace. The hardware adapter
refused the virtual device. With synthetic inputs the child rejected
premature import, then saw both EFI surveys agree with the post-exit
survey. It rejected a damaged system table CRC, an empty memory map and
a synthetic record passed as native. Initial TCG runs did not complete
under the short timeout. Only KVM has a passing VM result here.
No native boot, changes to USB scheduling, SSD interaction, Wi-Fi DMA,
GT retirement or remapper activation were part of the trial.

Source baseline `a4536c018` with unchanged apps `9515e4cdb575`,
widgets `4c05fc09ce10` and ports `6c30b9a753f1`. The EFI targets
do not build the companion repositories.

### Kernel import of the Pro EFI observation · 2026-12-18

The diagnostic [SrvrOS importer](../../kernel/diagnostics/pro121_efi_import.c)
uses Limine base revision 6 after PMM and VMM initialization. It checks
the HHDM system table, x64 CRC, cleared boot and console fields, physical
configuration directory and unique Pro GUID. Each read requires one
covering memory descriptor of the expected type and matching translations
on every page. The observation must occupy one aligned ACPI NVS frame
tagged reserved. The importer compares both copies, marker, zero fill,
version and physical address, then rechecks the directory, system table
and observation bytes. It returns status only.

The [caller](../../kernel/diagnostics/pro121_efi_vm.c) supplies independent
expectations. In this VM they come from a fixed test release, test nonce,
simulated CPU and SMI count, and a C reconstruction of the register
stream and all 1,048,576 translation words. It hashes private RAM without
reading the guest display. The synthetic flag must match. Ordinary builds
do not link either diagnostic object. The VM entry runs without the
normal device startup sequence and exits through the QEMU debug port.

* `make test-pro121-efi-import` runs the importer against a simulated
  physical map, including straddling tables, translation errors, duplicate
  GUIDs, incorrect page tags, changes between reads and stale copies.
* `make vm-pro121-efi-kernel` boots OVMF, the synthetic EFI producer,
  the repository's Limine loader and the diagnostic SrvrOS ELF. It
  checks an exact trace for a match, seven rejected expectations and a
  final match. A fresh OVMF variable store and direct Limine boot of
  the same ELF must report a missing record.
* `make vm-pro121-efi` retains the standalone EFI child test.

A physical importer still needs trusted same-boot correlation independent
of the page and a live read-only Pro snapshot provider. Comparing copied
bytes cannot establish uninterrupted exclusion. Do not use the VM's
constants as native expectations. No kernel installation, native reboot,
GPU retirement, VT-d activation, SSD command, USB timing change or Wi-Fi
unfencing is part of these targets.

All 30 host cases, both Q35/KVM kernel boots and the EFI-only regression
passed on Ubuntu with Zig 0.15.2. The source baseline was `ae71d9b09`
with the same three companion pins recorded above.

### Native EFI snapshot and boot correlation · 2026-12-18

This revision supersedes the single-page fixture and fixed nonce above.
The [EFI observer](../../boot/pro121-handoff/observer.zig) now reserves
two adjacent ACPI NVS pages with separate configuration table GUIDs.
Both pages must be absent from every present GGTT mapping. The exit
callback checks that the second page is still clear, records the first
page's address, release, starting TSC and exit TSC, then publishes the
observation marker last. The TSC at the start replaces the test nonce
in both real and synthetic launches.

The [importer](../../kernel/diagnostics/pro121_efi_import.c) derives
the release from Limine's exact executable path. The independently
mapped boot page must match it. Require start < exit < kernel sample,
with at most 2^38 TSC ticks from start through each check. This is a
conservative diagnostic cutoff chosen for stale data detection, with
no claim about calibrated elapsed time. Reject missing, overlapping,
dirty or unreserved pages, a foreign source type and CPU or SMI drift.
Retain the initial EFI snapshot through the kernel passes. Even matching
replacement copies and a changed live snapshot cannot replace it.
These checks correlate a cooperative boot. They cannot rule out replay
of a whole matching environment or interference between observations.

The [shared collector](../../kernel/diagnostics/pro121_efi_snapshot.c)
reads all 1,048,576 translations twice. It compares raw words across
passes with config, plane and fence checks before, between and after.
It compares SHA-256 digests of registers and translation words with EFI.
Neither reader follows a translation into its target. The firmware ring
backing and aliases are checked without waking an engine.

The [native diagnostic](../../kernel/diagnostics/pro121_efi_native.c)
is a separate build target, `build/pro121-efi/native.elf`. It requires
the Pro identity, hardware CPU checks, the existing engine inventory
with the Wi-Fi fence and inherited SSD pins, the observer claim and a
sealed software submission port. It uses one temporary supervisor-only,
read-only, non-executable CPU window at a time with PAT index 3 verified
as UC. Only the specified plane, fence and GGTT offsets are read.
Check the translation and attributes around reads and verify removal.
Uncertain teardown stops the diagnostic. No GPU page table updates,
engine retirement, VT-d activation or SSD command occurs. USB startup
follows the observation only when the platform checks pass.

The VM exercises the same collector with generated reads. Only the
RAM-backed host test exercises the native adapter's window logic with
mocked CPU, PCI and VMM operations. Actual register accessibility, SMI
continuity and successful native teardown remain unverified.

Validation from `0277638ba` with the same companion pins used Zig 0.15.2
and Q35/KVM. The native ELF linked. `make test-pro121-efi-import` passed
47 importer and 17 reader cases, including 4,123 verified mock mappings
and removals on the clean path. `make test-pro121-efi` passed three
tests. `make vm-pro121-efi-kernel` passed nine mismatch checks and a
direct Limine missing-record boot. `make vm-pro121-efi` passed the
EFI-only regression. No result here qualifies a native flip.

### Persistent EFI observation and one-shot return

The [return path](../../kernel/diagnostics/pro121_efi_return.c) is
specific to the diagnostic ELF. It binds the exact command line to the
release directory and retains the RAM summary. A safe refusal, including
a missing EFI record, can also be logged. An uncertain CPU mapping,
unbalanced teardown or failed platform guard blocks automatic reset.

After collection, start only the services required for the ordinary USB
workspace logger. Keep the 100 Hz tick and existing USB driver timing.
Check the Pro identity, observer claim, sole kernel address space, SSD
pins and Wi-Fi fence. Require zero DMA allocations before USB and exact
accounting for every DMA frame by xHCI afterwards. Skip desktop, display
attachment, audio, network and internal storage driver startup.

The prepared USB workspace with serial `8adf57e0` receives cumulative
`boot.log`, `session-a.log` and `exit.log` snapshots in a new session.
The version 2 report includes the release, source, importer result,
boot counters, available EFI and live fingerprints, mapping counts and
zero grants. The exit snapshot records the checkpoint guard. Reset also
requires successful final save, clean unmount, inactive workspace and
a final guard check. A stopped diagnostic may need a manual restart.
An exit file alone cannot prove unmount, reset or the OS reached.

Use `python3 tools/pro121_efi_report.py SESSION_DIRECTORY RELEASE` on the
three original files in their session directory with the independently
expected release. It rejects synthetic sessions and returns nonzero for
invalid reports and recorded refusals. A consistent report establishes
neither continuous exclusion nor ownership.

[Offline configuration](../../tools/pro121_efi_trial.py) generates the
current Pro entry through `loader/PROBOOT.EFI`, sibling Limine config
and a separate ordinary recovery entry. It does not stage or arm a boot.
Before any physical trial verify the installed release, USB, recovery,
Ubuntu default and generated menu. Use the existing
[one-shot helper](../../tools/pro121_cycle.py) only after those checks.
The kernel resets to the configured default after GRUB consumes the
one-shot choice. It never selects an EFI boot variable itself.

`make test-pro121-efi-import` includes reset fault injection and offline
report and menu checks. `make vm-pro121-efi-kernel` uses a disposable
GRUB environment and USB disk. It checks a synthetic match, a reset to
a default marker, a separate missing-record session preserving the first
and a refusal to reset without USB. Q35 substitutes a guard callback for
the Pro hardware checks. The marker represents Ubuntu selection only.

### Physical EFI observation on 2026-12-18

Release `c52f5528e7050136` from `cdedc9aa7` recorded native session
`session-000662f56b40d9bc-00`. The three cumulative snapshots passed
the release-bound verifier. EFI and kernel register and GGTT digests
matched, with 1,032,194 scratch aliases, 4,123 temporary CPU mappings
and 4,123 removals. The inherited SSD buffers were stable, Wi-Fi was
fenced and both shared VT-d samples showed translation disabled.
The observation granted no ownership. Continuous exclusion, GPU reader
retirement and safe page flipping remain unproved.

The local launcher used a separate, one-shot-only GRUB custom entry.
Ubuntu returned with a changed boot ID and empty next_entry. The installed
desktop and recovery still matched their backups. The operator confirmed automatic return.
The exit snapshot alone precedes unmount and reset. The dormant custom entry and
trial directory remain installed. Only the three log files were added.
The exFAT metadata sidecar changed and validated against all 424 paths.
All other pre-existing file hashes matched the baseline.

### Continuous ownership assessment · 2026-12-19

Keep the 4,160-page spare closed. The verified handoff establishes
agreement between observations. It supplies no mechanism for preventing
a competing access during or after those observations.

Run `python3 tools/pro121_efi_continuity.py RUN_DIRECTORY` on the archived
trial above. The [offline replay](../../tools/pro121_efi_continuity.py)
checks the launch and return, recorded file hashes, cumulative logs and
native result. It uses only that session for engine and remapper evidence.
The candidate spans GPU pages [8704,12864) and data stolen pages
[8705,12865), relative to their respective bases. The log contains
digests, not a recoverable PTE vector or framebuffer contents.

| Required assurance | Evidence limit in this boot |
| --- | --- |
| Firmware | Boot services exited. No continuing exclusion of runtime firmware or SMM was supplied. |
| Engines | The SrvrOS submission port stayed sealed. Inherited execution and pending work were not retired. |
| DMA | Both shared-unit samples showed translation off. The count of 23 other bus masters does not establish traffic. SSD list and receive engines were running. USB started after the graphics survey. |
| Readers | The sampled primary remained at zero. No independent completion or retirement fence covered all spare readers. |
| Cache | UC CPU windows accessed registers and the GGTT. No controlled framebuffer alias or data visibility test occurred. |

`make test-pro121-efi-import` now exercises the real collector and
importer with a simulated concurrent table. It tests both endpoints
of the 4,000 image pages, 128 fetch-tail pages and 32 padding pages.
Both fixed extra mappings were detected at each endpoint. With two
overlapping mapping lifetimes, each table scan could instead assemble
the clean reference while a second mapping existed continuously.
All six such cases returned consistent with zero grants. This is a
counterexample in RAM, not evidence of a competing mapping on this Mac.

The existing single-lease test independently shows that silent data
writes need not change translations. Repeating the EFI survey, extending
the digest or pinning the CPU allocator cannot close these gaps. A
future lease could start **after** exit if a provider first prevents
new conflicting accesses, drains prior work and establishes a fresh
baseline under protection. Bind all five assurances to that same
lifetime through restore and release. A generation number can report
loss only when coupled to actual enforcement. The stock observer
provides no such provider. Do not combine earlier boots' queue or
cache checks with this session to justify access. For work within the
current hardware limits, use the inherited framebuffer presentation
path and keep the spare inaccessible.

### Fresh baseline after EFI exit · 2026-12-19

**Decision.** Do not start a native acquisition. There is a window after
the kernel has checked EFI exit and before USB starts, but the receipt
for `c52f5528e7050136` already shows both SSD engines running and the
shared remapper untranslated there. The 23 other bus-master enables
include PCI functions such as bridges and do not count active transfers.
The earlier xHCI halt does not exclude those peers. The observer checks
the CPU root and seals the software submission port. Neither operation
drains inherited work. No same-boot source of continuous firmware, engine,
DMA, reader and cache protection was identified in that window.

Run `make test-pro121-post-exit` for the
[host experiment](../../tools/test_pro121_post_exit.c). It exercises
the SrvrOS display pin, boot gate, interval registry, submission seal
and full graphics collector. The exit history, device reads, protection
and completion reports are synthetic. There is no native access path.

1. Keep the original display fence and firmware ring reserved and
   exclude participating clients. Require protection over the controls,
   whole translation table, aperture, stolen memory and CPU aliases
   before deriving any narrower range from a new scan. Using the old
   candidate alone to decide what to protect would assume the translations
   stayed fixed during acquisition.
2. After exclusion takes effect, require independent completion of prior
   work under the same boot, release and protection generation. In the
   fixture a transfer completes at step 72. An earlier completion report
   at 70 fails even with zero pending work. A new report at 75 permits
   the first sample at 80. These steps are logical order, not delays.
3. Start with empty live data. Check protection around every read window.
   Compare two entire GGTT passes and retain the exact 4,160 spare entries
   from the first protected pass in private RAM. Require the protected
   results to agree with EFI as an additional veto. A stable difference
   requires separate qualification. The old observation cannot replace
   any new read.
4. Recheck before making the baseline available and on every comparison.
   Never return the stored vector to a caller. Loss invalidates it even
   if identical permissions return. Keep software exclusions held on
   uncertain capture. No pixel backup, spare access or display post occurs.

The test rejected 101 incomplete or mismatched receipts and 17 conflicting
live states before the first read. It also rejected two forms of PTE drift,
nine losses during acquisition or publication and loss after publication.
The protected RAM run used 4,123 windows. The EFI importer and single-flip
ownership suites passed, and the archived continuity audit reproduced the
same result. These checks establish ordering only. A provider that silently
loses protection cannot be repaired by another scan. Without independent
enforcement, continue presentation through the inherited framebuffer.

### Integration checkpoint · 2026-12-19

Reconcile PR #627 with main at 6c8d5ff62. Scope covers the Broadwell
CPU surface helpers, opt-in Pro diagnostics, shared scheduler and
desktop hooks, boot recipes and regression tests. Preserve the existing
Air paths and new companion pins. Keep native ownership and shared
translation blocked. Next check the matched build and guest boot,
then assess inherited presentation, idle residency, fenced networking
and outstanding peripheral tests separately from native acceptance.

### Integration on 6c8d5ff62 and packed framebuffer diagnostic

The integrated build includes both Air paths. Both Air desktop simulations
passed. Physical acceptance stays with each machine. The Pro EFI observation
on c52f5528e7050136 returned automatically to Ubuntu. It provides same-boot
evidence only. A second framebuffer still needs continuous protection from
firmware and DMA before taking a fresh baseline. No flip, GPU retirement,
shared VT-d activation or wireless bus mastering is authorized.

Release ad34389e889b1c84 (bf7aa45a2) uses the existing CPU framebuffer
writer. Only the automated Pro diagnostic batches contiguous source rows
inside a chunk. Padded rows keep the previous path. Host tests compared
all 2560 × 1600 pixels and rejected an inaccessible final page. Page checks
fell from 4,800 to 4,000 aligned and from 5,600 to 4,267 with a four-byte
offset. All 267 checkpoint boundaries remain. These counts measure software
work. Native copy duration and visible tearing remain unverified.

The exact Q35 guest completed 16 repeats, four cumulative receipts, clean
USB unmount and reset without initial contention. In a separate VM fixture
a storage owner arrived before injection and exhausted the 64-event trace.
Replay rejected that capture. The repeat captured the six-level simulated
owner, deferred admission, four outer releases and 267 copy checkpoints.
Never install the fixture. Compare native timing against 3efb02c544bd2fb6
as historical context only because the integrated base also changed.

### Follow-up observations on this Pro

A 30.084 s Ubuntu desktop sample with no build running showed intel_idle
C9 driver time of 10.36–12.00 s and C10 time of 0.74–1.05 s across the
four logical CPUs. Sibling pairs were 0/2 and 1/3. Driver counters cannot
establish physical package residency. Linux package energy was inaccessible.
Before changing the SrvrOS halt path, correlate the other logical CPUs'
startup and park states with the same boot's residency deltas.

Linux identifies the CS4208 headphone pin as 0x10. Speaker tests leave
physical jack switching open. The 05ac:8290 USB device combines HID
interfaces 0/1 and Bluetooth interfaces 2–4. Future Bluetooth work must
preserve HID and avoid device resets. The 14e4:1570 camera at 02:00.0
had no bound Linux driver. Keep its DMA disabled in SrvrOS. Linux offering
deep sleep does not qualify SrvrOS resume. Controller restoration and
inherited SSD continuity remain prerequisites.

### Processor ownership and parking diagnostic

Scope on 95159fd9b: isolated Pro12,1 VM guest and host validation using the
existing secondary processor entry and private mailboxes. No production
kernel, scheduler, USB, device ownership or boot profile changes. Verify
APIC 0 as bootstrap processor and 1/2/3 as distinct secondary processors.
Measure neither power nor idle residency from virtual HLT. The physical
machine remains unqualified for secondary processor startup.

The Ubuntu AC sample with ChatGPT minimized covered 36.014 s. CPU numbers
0/1/2/3 mapped to APIC IDs 0/2/1/3, with all four enabled in MADT. Both
core C7 counters advanced (95.979% and 97.064%). Package C2/C3 were
42.102%/52.579%, C6/C7 zero, at 2.402 W. No throttle count increase in
that interval. The older SrvrOS HLT sample at 5.919 W is a separate
workload. These measurements do not isolate the effect of AP ownership.

Run `make vm-pro121-park` on Linux x86-64 with KVM, QEMU, OVMF, mtools
and mkfs.fat. Run `PYTHONPATH=tools python3 -m unittest test_pro121_park_vm`
for register rejection tests. Matched Apps fd2ec0782, UI 4c05fc09c and
Ports d1868d112. The guest links no runtime or companion payloads.

The isolated guest requests Limine MP before kernel entry. **Never boot
this ELF on hardware.** A kernel hypervisor check comes too late to gate
Limine startup. Q35 uses two cores with two threads each. APIC 0 validates
the complete inventory before handing out any entry point. The existing
AP assembly uses private static slots, PAUSE mailboxes, and terminal
interrupt-masked HLT. No MWAIT hint is requested. The VM spin and TSC
bounds are uncalibrated for native use. A READY receipt alone is insufficient.

The normal guest completed 32 rounds per secondary. Missing readiness
on APIC 2 and an injected invalid opcode on APIC 2 both refused success
and stopped all four vCPUs. Two-CPU and wrong-profile boots refused
before guest mailbox publication. QEMU register snapshots 50 ms apart
confirmed halt status, kernel privilege, interrupts masked and the exact
post-HLT instruction on all four CPUs for each protocol case. Replay
also checked private GDT, IDT, TSS, stack, slot and command state. The
faulting CPU used its emergency stack. The missing-ready loop directly
compares STOP in memory. Register tests rejected 14 corruptions.

This is terminal parking in a disposable VM. It does not establish
physical residency, wake safety or resumption. Before a physical test,
design a separate guarded boot path with model, topology and reset checks
before MP startup, protected boot memory including inherited SSD buffers,
Wi-Fi fencing, calibrated timeouts, persistent receipts and return to
Ubuntu. Keep the bootstrap processor available to save evidence and reset.

Native follow-up on 6beab2d77: separate EFI CPU diagnostic and Q35
persistence fixture only. Reuse Pro observation, DMA checks, USB logger
and reset. Keep production images, Air recipes and the VM-only terminal
guest separate. Require a one-shot guarded launcher before physical use.

Build with `make test-pro121-cpu` and run `make vm-pro121-cpu`. Only
the dedicated CPU ELFs add an MP request. Pair native.elf with the CPU
PROBOOT.EFI and the observation loader configuration, inserting exactly
`srvros.pro121-park=once` after `srvros.pro121-efi=observe`. Never launch
the ELF directly. The EFI front end checks the boot CPU and CPUID topology
before starting Limine. The Linux trial launcher must check this unit,
MADT, Ubuntu default and consumed one-shot routing. Limine starts peers
before entering the kernel. Kernel ownership starts later, after EFI
correlation, board, inventory, SSD pins and Wi-Fi fence checks. No power
policy, deep waits or programmable interrupt wake tests are included.

APIC 0 uses the ACPI PM timer and a spin bound. APIC 1–3 receive private
slots, 32 sequenced exchanges and a terminal STOP. Recheck parked state
after a millisecond and at USB safety checks. A missing terminal state
blocks persistence and reset. An accounted fault can be recorded as a
refusal. Normal reset requires the existing USB checkpoint, final save,
clean unmount and post-unmount guard. The last durable record precedes
unmount and reset. After Ubuntu return verify the changed boot ID, empty
next_entry, unchanged prior files, release and receipt chain via
`pro121_efi_report.verify(..., park=True)`. The receipt cannot establish
hardware HLT residency or power improvement.

Four-vCPU OVMF with the synthetic EFI producer passed all 96 exchanges,
three cumulative USB snapshots, unmount, reset and default boot. Missing
handoff produced a refusal with no AP publication. Missing USB blocked
reset. Host controls covered EFI identity, snapshot and reset checks,
corrupt CPU records and missing DMA evidence. Physical acceptance pending.

Native release 12378d7f0013d63c (f14a491ad), session 000662f69148af12-00,
passed the processor protocol. Bootstrap APIC 0 received 32 replies each
from APIC 1/2/3, signature 0x306d4, terminal state 2 and zero faults.
Ready times were 3/3/2 µs, worst round times 2/1/2 µs, and STOP observations
0/0/1 µs. Zero is within timer resolution. All three cumulative snapshots
verified. EFI correlation matched with 4,123 balanced mappings and zero
grants. Both AHCI samples showed running engines, SSD pins installed,
Wi-Fi fenced and translation off. USB checkpoint and guards passed.
Ubuntu boot ID changed, next_entry cleared and recovery verified. The
receipt ends before final unmount and reset. Operator confirmation of
unattended return is pending. This establishes mailbox ownership and
terminal park acknowledgments only. No physical C-state residency or
power savings were measured.

The operator confirmed the automatic Ubuntu return for 12378d7f0013d63c.
Next scope on the verified CPU branch: measure CPU0 core and package
residency, RAPL package energy and scheduler HLT counts while all three
peers remain terminally parked. Use a dedicated EFI receipt build and
four-CPU VM. Preserve the tested USB and scheduler objects for comparison
with the parking boot. Main through 4eaaa7dbf includes Air Home and USB
changes outside this trial. No changes to power policy or native device gates.

### Read-only parked residency trial

Use `make build/pro121-residency/native.elf build/pro121-cpu/PROBOOT.EFI`
and `make vm-pro121-residency`. Use the CPU trial recipe with
`srvros.pro121-residency=read-only` immediately after the parking option.
The CPU0 measurement requires a successful three-peer protocol, the
calibrated periodic timer, known Broadwell counters and the existing
safety checks. The bootstrap task blocks on ordinary scheduler timeouts.
After 200 settling ticks, ten RAM samples spaced 400 ticks apart bracket
36 seconds. USB is initialized, the workspace is still unmounted and
there is no desktop. No peer is woken to read the second physical core.

Replay with `python3 tools/pro121_parked.py SESSION_DIRECTORY RELEASE`.
Each row contains index, PM-clock microseconds, ticks, package energy
(2^-14 J), E2, idle epoch, HLT entries/returns, ready bypasses, TSC
brackets, core C3/6/7 and package C2/3/6/7. One HLT return may be
pending when the bootstrap task is rescheduled. Use differences and
preserve all intervals. Reject lost guards or invalid samples. Never
attribute a change versus the desktop run solely to parking.

The four-CPU VM completed 3,600 ticks in 36.039377 seconds. Replay
recovered synthetic 3 W, 50% core C7 and 25% package C3. The three USB
snapshots, default return and refusal controls passed. Scheduler and
xHCI object hashes matched the prior build. Physical results pending.

Native release d531d97144284cad (042e4e399), session 000662f81ca47e7a-00,
passed all 96 mailbox exchanges. APIC 1/2/3 each acknowledged terminal
state 2 without faults. Ten guarded samples covered 35.999425 s, 3,600
ticks, 3,600 CPU0 HLT entries, 3,599 returns (one outstanding at the
boundary) and 1,800 ready bypasses. Energy was 207.663 J or 5.7685 W
(range 5.76401–5.77741 W across nine intervals). No measured core 0
C3/C6/C7 or package C2/C3/C6/C7 residency. E2 remained 0x408. Core 1
residency was not sampled. Explicit parking with ordinary HLT did not
produce deep residency under these conditions. The 0.1505 W difference
from the previous desktop run cannot be attributed to parking alone.

EFI matched with zero grants. Both AHCI samples were running and idle,
SSD pins installed, translation off and Wi-Fi fenced. USB receipts and
recovery verified. Ubuntu boot ID changed and next_entry cleared. The
operator has not yet confirmed whether the return was unattended.

The operator confirmed unattended return from d531d97144284cad.
Next isolate the first coordinated C3 test to the three secondary
processors. Retain the tested Pro CPU base, dedicated EFI guard, stock
scheduler and xHCI. Scope covers a separate AP probe build, USB receipts,
replay and Q35 controls. CPU0 stays active throughout the bounded holds.
No boot CPU MWAIT until independent backup wake is qualified on this Pro.

### Secondary C3 qualification

Run `make test-pro121-peer` and `make vm-pro121-peer`. The separate
`build/pro121-peer/native.elf` uses the CPU EFI guard and requires
`srvros.pro121-peer=c3` immediately after `srvros.pro121-park=once`.
Keep the Pro CPU pins and standard recovery. This stage runs before
USB driver startup. The APs use PAUSE for ordinary mailbox exchanges.
The dedicated Broadwell entry checks each AP's signature, CPUID.5 and
E2 before its monitored C3 waits. CPU0 stays active and uses the ACPI
PM clock to hold for 3 ms per round. The original 20 ms protocol limit,
independent spin bound, release stores and terminal checks still apply.
No timer programming, BSP MWAIT, GPU or power policy changes.

Each of 32 C3 rows records sequence, elapsed microseconds, BSP TSC,
core C3 and package C3 deltas, followed by TSC/core C3 deltas for APIC
1, 2 and 3. Replay with `pro121_peer.replay` using the three snapshots
and expected release. The two readings on each physical core overlap.
Never sum them. The AP brackets include coordination overhead. A pass
proves the protocol completed. Check counter movement separately. This
short trial cannot establish sustained power savings.

The first low-priority VM rejected processor admission. The specific
cause is unknown because the temporary serial file was removed. After
adding serial retention, the same guest at normal priority passed all
96 simulated waits (maximum 9,840 µs), three USB snapshots, default
return and missing-record/USB controls. Simulation uses PAUSE without
hardware counter reads. Host tests exercised missing, early, faulted,
future, lost acknowledgment, late and frozen-clock cancellation. All
sent STOP to every peer.

Native release `b090d1b333f02450` (source `dab5db624`, session
`000662fee416ac6e-00`) passed all 32 rounds in 3,013–3,034 µs each.
All three APs completed 32 waits each without early returns or faults
and parked again. E2 stayed at 0x408. Core 1 recorded C3 in every
round. Its overlapping APIC 2 and 3 observations measured 99.42210%
and 99.43474% residency respectively. CPU0 stayed active to release
the APs. Core 0 and package C3 remained zero. This establishes short
secondary core C3 entry and mailbox wake only. Qualify independent
CPU0 timer wake with a bounded peer release fallback before testing
simultaneous idle. Package power savings remain unmeasured.

All three snapshots replayed consistently. Ubuntu boot ID changed,
GRUB next_entry cleared and installed and recovery hashes matched.
Operator confirmed automatic return to Ubuntu.

### CPU0 wake qualification

Scope on device/macbookpro12-1/cpu-park is a separate Pro diagnostic
before USB startup. Reuse the private vector 240 timer, APIC 2 timed
store assembly and existing EFI evidence path. No changes to normal
timer, scheduling, USB, graphics, storage, wireless or companion pins.

Build with `make test-pro121-cpu-wake`, then
`make build/pro121-cpu-wake/native.elf build/pro121-cpu/PROBOOT.EFI`
and `make vm-pro121-cpu-wake`. Use the Pro parking recipe with
`srvros.pro121-cpu-wake=once` immediately after `srvros.pro121-park=once`.
This uses the same pins as the peer trial (branch base 95159fd9b,
origin/main inspected at 4eaaa7dbf).

The isolated boot first calibrates and drains a private 10 ms LAPIC
interrupt while polling. APIC 2 then executes three bounded TSC loops
with a separate iteration cap. Command 33 proves a 16 ms store while
CPU0 polls. Command 34 targets a 3 ms monitored store before the 10 ms
timer, then drains that timer. Command 35 requires vector 240 pending
at 9–11 ms before the 16 ms store. Each store must complete even if the
timer wins. The 20 ms protocol bound is checked on return. It cannot
recover a processor if both wake sources fail. Only the native image
uses MONITOR/MWAIT with IF clear and interrupt break enabled. APIC 1
and 3 park before calibration. This does not measure C3 residency.

Replay the three saved snapshots with `pro121_cpu_wake.replay` and
the staged release ID. In each row elapsed is time to first observation
after timer arm began (zero for the dry test), finish is total time
including completion of both sources where applicable. IRQ counts
include the initial polling delivery. Verify timer restoration before
allowing the ordinary return path. A restoration failure blocks USB.
First Q35 polling trial rejected a late 6,611 µs store observation.
Keep the same bounds for subsequent runs.

A later VM refused before the first row, with the timer restored.
After moving APIC 1 and 3 parking ahead of calibration the Q35 polling
fixture observed the dry store at 15,967 µs, the early store at 3,022 µs
and the private timer at 10,016 µs with backup completion at 15,971 µs.
Timer restoration, three terminal slots, USB replay, default reboot and
missing-record and absent-USB controls passed. Six host tests passed.

Native release `b3730d8ef41118ec` (source `2cf3bcfd6`, session
`000662ffb9f35529-00`) passed the single CPU0 wake trial. The dry
APIC 2 store completed at 15,999 µs. The deliberate store woke CPU0
at 3,000 µs with no timer pending. The private timer then drained.
In the timer trial CPU0 returned at 9,999 µs with vector 240 pending
and no backup store yet. APIC 2 completed at 16,000 µs. All three
interrupts drained, the timer restored and APs 1–3 parked without
faults. The return path calibrated the standard 100 Hz tick.

All three USB snapshots replayed. The EFI observation issued no grants,
both SSD engines remained running in both samples, translation stayed
off and Wi-Fi remained fenced. Ubuntu boot ID changed, next_entry was
empty and recovery hashes matched. Operator confirmed automatic return.
Repeat guarded wakes with core residency counters before
drawing conclusions about sustained idle or power savings.

### CPU0 repeated wake scope

Extend only the Pro diagnostic build and EFI replay tools on the CPU
parking branch. Use existing APIC 2 commands 33 (dry proof) and 34–65
(32 timed wakes), with APIC 1 and 3 parked, and sample core 0 C3/TSC.
Keep the single-wake build and companion pins unchanged. No production
scheduling, USB, graphics, VT-d, SSD or Wi-Fi changes.

Use `make test-pro121-cpu-wake`, then
`make build/pro121-cpu-cycles/native.elf build/pro121-cpu/PROBOOT.EFI`
and `make vm-pro121-cpu-cycles`. Replace the single-wake option with
`srvros.pro121-cpu-wake=cycles32` in this image only. The dry store
must complete before the first wait. The earlier single test covered
the deliberate 3 ms wake. Each of these 32 waits instead requires the
timer first at 9–11 ms, followed by the independent store completing
at 14.5–18 ms. Stop on the first failure. Restore the timer before
printing the buffered rows. Keep the existing terminal AP checks.

Use `pro121_cpu_wake.replay_cycles` on the three snapshots. The ratio
of summed core 0 C3 deltas to summed TSC deltas covers only the native
wait intervals, including monitor setup and wake source checks. It
excludes waiting for the backup after the interrupt. A zero delta
is valid evidence of no observed C3. The VM polls and supplies no
residency readings. APIC 2 stays active, preventing an all-core test.

Seven host tests passed. Old native single-wake logs replayed only
under the single-wake profile. Q35 first refused the 18,909 µs backup
completion on command 34 and restored the timer. The failed guest was
stopped during firmware restart after saving the serial evidence.
With guest CPUs 0–3 pinned to Ubuntu logical CPUs 2,0,3,1 respectively
for this VM run, the same image passed all 32 waits, restored the timer,
parked all APs and passed USB replay, default boot, missing EFI record
and absent USB controls. No timing thresholds changed.

Native release `a720aa54a3290923` (source `a5d2f200e`, session
`000663009f30bf75-00`) passed 32 consecutive guarded timer wakes.
Dry store took 16,000 µs. Each wake had vector 240 pending before the
backup fired. Timer observations ranged from 10,001 to 10,002 µs and
backup completion from 16,001 to 16,002 µs. All 33 IRQs including the
initial proof drained. The timer restored, all APs parked without faults
and the standard 100 Hz timer calibrated.

Core 0 C3 increased by zero on all 32 rows across 863,979,464 TSC ticks.
No C3 residency or power savings were demonstrated. APIC 1, the sibling
of CPU0, was parked with HLT. A useful comparison would repeat these
guarded waits with APIC 1 requesting C3 through its monitored mailbox
while retaining APIC 2 as the independent backup.

All three USB snapshots replayed. No EFI grants, translation off,
Wi-Fi fenced and both SSD engines running in both samples. Ubuntu
boot ID changed, GRUB next_entry cleared and recovery hashes matched.
Operator confirmed automatic return.

### Paired core 0 C3 trial

Compare with a720aa54a3290923 on the same branch and pins. Add a
separate Pro diagnostic build and replay profile. APIC 1 requests C3
alongside CPU0, APIC 2 retains the backup and APIC 3 stays halted.
No changes to production scheduling, USB timing, GPU, VT-d, SSD or Wi-Fi.

Use `make test-pro121-cpu-wake`, then
`make build/pro121-cpu-pair/native.elf build/pro121-cpu/PROBOOT.EFI`
and `make vm-pro121-cpu-pair`. Only the paired image accepts
`srvros.pro121-cpu-wake=pair32` in place of the cycles32 option.
It keeps the 16 ms dry proof, 9–11 ms private timer acceptance and
14.5–18 ms backup completion bounds. Each round arms APIC 2 first,
then APIC 1 on its own command line. CPU0 requests C3 after APIC 1
reports armed. Release APIC 1 after observing the wake source, before
draining the IRQ. Require its completion and resume acknowledgement
before reusing the slot. Abort sends STOP even on pre-entry failure.

Replay all three snapshots with `pro121_cpu_wake.replay_pair`. Compare
CPU0's weighted core 0 C3 percentage against the previous zero result.
APIC 1 brackets a longer interval including the mailbox exchange.
Both threads sample the same core counter. Report both independently.
A timer pass alone does not establish C3 residency. The VM polls with
zero counter fields and the replay reports unavailable percentages.
APIC 2 stays active during these waits, so package savings are untested.

Eight host tests passed. The previous cycles32 session replayed and
was rejected as paired evidence. Retained four VM refusals. Two
stopped during setup after eight and zero paired waits respectively.
The first guest was stopped during firmware return after log capture.
Two observed late completions of 18,301 and 19,236 µs. All restored
the timer. The same image passed Q35 polling in session
`00066300c29c9491-00` with the desktop minimized, KVM threads 0–3
pinned to 2,0,3,1 and the virtual ESP first in firmware boot order.
All 32 paired waits, timer restoration, AP parking, USB replay, default
return and missing EFI and USB controls passed.

Native release `3316d963355e67d0` (source `a901e6453`, session
`00066300c79a6d72-00`) passed all 32 paired waits. CPU0 measured
99.81034% core 0 C3 compared with 0% in the replayed HLT sibling
baseline. APIC 1 measured 99.77039% over its slightly longer windows.
The shared C3 counter deltas matched exactly in all 32 rounds.
APIC 1 had zero early returns. Timer observations were 10,008–10,028 µs
versus 10,001–10,002 µs in the baseline. APIC 2 completed at
15,997–15,999 µs after the timer won every round. These short windows
do not measure sustained package power.

The timer restored and the 100 Hz tick calibrated. All APs parked
without faults. All three USB snapshots replayed. Both SSD engines
remained running at both checks, translation stayed off, Wi-Fi stayed
fenced and EFI granted no ownership. Ubuntu boot ID changed, GRUB
next_entry cleared and recovery hashes matched. Automatic return
awaits operator confirmation.

### Independent wake source qualification

On the Pro CPU parking branch, qualify the RTC update-ended edge
with the private LAPIC countdown stopped and APIC 2 still active.
Scope is a diagnostic build, shared early RTC helpers, mapping the
I/O APIC without initializing other routes, and EFI evidence replay.
Preserve production scheduling, USB timing, GPU and VT-d blocks, SSD
operation, Wi-Fi fence and matched companion pins. No all-core wait.

Use `make test-ioapic test-pro121-cpu-wake`, then
`make build/pro121-cpu-rtc/native.elf build/pro121-cpu/PROBOOT.EFI`
and `make vm-pro121-cpu-rtc`. Replace the paired option with
`srvros.pro121-cpu-wake=rtc`. Ubuntu reported a CMOS RTC, edge IRQ8,
no HPET emulation and no enabled alarm, periodic or update interrupts.
Recheck ownership in the diagnostic. Only accept a masked reset GSI8
with no override, PIC IRQ8 masked, valid RTC and no SET or interrupt
enable bits. Only the diagnostic maps the I/O APIC before ordinary
initialization. The early probe routes IRQ8 alone to vector 241.
Use the Air update-ended helpers without changing the clock, alarm or
divider. Reading status C acknowledges pending RTC flags.

After proving the local timer while polling, leave its countdown stopped
and masked. Prove APIC 2's timed store awake, observe two RTC edges,
then arm APIC 2 and the core 0 sibling about 992 ms after edge two.
The third edge must arrive 4–12 ms into the wait before the backup,
with vector 241 pending alone in its class and RTC status C confirming
IRQ and update. Require a fourth edge, restore RTC B, the masked route
and LAPIC state and verify terminal AP states before USB. A restoration
failure blocks the normal save path. Replay with
`pro121_cpu_wake.replay_rtc`. Inspect the two C3 readings separately.
The 1 Hz update is a backup for an aligned interval only. It does not
promise an 8 ms response at arbitrary times.

Nine host tests and I/O APIC controls passed. Air all-idle probe and
Pro single and paired images rebuilt. Q35 first declined the 18,866 µs
dry store before RTC use. The unchanged retry passed the masked loss
control, four edges and polling wake at 7,804 µs before the 16,232 µs
store, restoration, USB replay, default boot and missing record and USB
controls (session 00066300e1049817-00).

Native release `036f229611dac3f5` (source `1b3f1da50`, session
`00066300eb6d0b1e-00`) passed one aligned RTC wake with both threads
on core 0 requesting C3 and APIC 2 active. The four IRQ8 edges were
1,000,411, 1,000,082 and 1,000,083 µs apart. CPU0 began waiting
992,011 µs after edge two. With the LAPIC countdown masked and stopped,
vector 241 woke CPU0 after 8,071 µs. APIC 2 completed at 15,998 µs.
The local timer IRQ count stayed at one from the polling proof.
Both threads measured 21,720,096 core 0 C3 ticks, or 99.79% and
99.65% over their respective overlapping windows. All APs parked
without faults. RTC B, GSI8 and local timer restoration passed and
the standard 100 Hz timer calibrated.

The operator confirmed automatic return. Ubuntu initially timed out
enumerating the USB device. After reconnecting, all three snapshots
replayed and prior workspace files matched except for expected metadata.
The boot ID changed, next_entry cleared and recovery hashes matched.
Both SSD engines remained running at both samples, translation was off,
Wi-Fi was fenced and EFI issued no grants. A simultaneous all-core
wait and package power measurements remain untested.

### Simultaneous C3 trial scope

On the CPU parking branch, combine the verified three-peer mailbox,
private timer and IRQ8 helpers in a separate Pro image. Measure core
C3 and package C2/C3/C6/C7 during four aligned waits. Rehearse loss
of the primary timer only in Q35. Keep standard scheduling, USB timing,
GPU and VT-d blocks, SSD operation, Wi-Fi fencing and pins unchanged.

Build with `make test-pro121-cpu-all`, then
`make build/pro121-cpu-all/native.elf build/pro121-cpu/PROBOOT.EFI`
and `make vm-pro121-cpu-all`. Use the dedicated
`srvros.pro121-cpu-wake=all4` option in place of the RTC option.
Prove a local timer delivery and two RTC edges while awake. For each
of four waits, align the AP start to 984 ms after the last edge and
require all three monitored mailboxes armed within 1.5 ms. Only then
arm the private 10 ms timer. All threads request hint 0x10. CPU0
breaks on pending interrupts with IF clear and releases all peers
before evaluating the result. Require vector 240 alone at 9–11 ms,
the next update edge after it and peer completion within 20 ms.
An early, ambiguous or backup wake stops the native sequence. No
processor stays awake as a guard. If both hardware sources fail,
a manual restart may be needed. Restore IRQ8 and LAPIC before USB.

Replay all three snapshots with `pro121_all.replay`. Columns are
sequence, age since RTC, wait time, pending high vector bits (1 timer,
2 RTC), RTC gap and peer completion time in µs, then TSC and core C3
deltas per APIC 0–3, and package C2, C3, C6 and C7 deltas. Use the
CPU0 bracket for package ratios. APIC 0/1 and 2/3 are overlapping
readings of the two cores. Do not sum siblings. Percentages cover the
measured windows only. This test excludes sustained power estimates.

Eleven Python tests and the mailbox fault and I/O APIC suites passed.
The first Q35 run cancelled late setup at 986,867 µs, restored timers
and parked all peers. The unchanged retry (session 000663010d4bdc8d-00)
with ChatGPT minimized passed four primary waits at 10,083–10,086 µs
and a VM-only fifth wait with the timer stopped. IRQ8 arrived after
15,923 µs and all peers completed by 15,961 µs. The VM polls without
residency counters. Replay, default return, missing EFI and absent USB
controls passed.

Native release `c7fadd34539a03bc` (source `e1e4ef46c`, session
`000663011c6bdade-00`) passed all four waits. Local timer wakes
took 10,040, 10,024, 10,027 and 10,024 µs. Six RTC edges were
verified and no backup wake was needed. Both physical cores recorded
C3 in every window. Each sibling pair reported identical C3 deltas.
Core 0 measured 99.73% and 99.57% across the overlapping APIC 0/1
brackets and core 1 measured 99.63% and 99.64% across APIC 2/3.
Package C2, C3, C6 and C7 deltas were all zero in every wait. These
40.115 ms of observations do not identify the package constraint
or establish sustained power savings.

Timer and IRQ8 restoration passed, all three APs parked without faults
and the standard 100 Hz timer calibrated. Both SSD engines remained
running in both samples, translation stayed off, Wi-Fi was fenced and
EFI issued no grants. All three USB snapshots replayed. Ubuntu boot ID
changed, next_entry cleared and installed and recovery hashes matched.
Operator confirmed automatic return to Ubuntu.

## 2026-12-19 · Unified Home integration

Branch `device/macbookpro12-1/unified-home` starts at integrated main
`2b3ce19bacb8d4f4b01c71b0bb1fe43b8b719952`. Scope covers opt-in stage
selection and verification, kernel desktop startup and cleanup, host tests
and a disposable exact-stage VM check. Reuse ordinary deskd Home with the
compact app image, a writable USB workspace and the existing Pro providers.
Preserve the inherited display, Wi-Fi fence, SSD reservations, USB timing,
production scheduler and blocked GPU retirement and VT-d activation.
Native acceptance is pending.

### Offline Home rehearsal

Source `5e44690dda4293c90960afa3a7904738e32fc96e` uses the integrated
pins for apps `0f24b0aac`, widgets `4c05fc09c` and ports `d1868d112`.
Build `build/kernel/srvros.elf` and `build/pro121-keys/initramfs.tar`.
Stage with `python3 tools/hardware_boot.py stage --desktop-volume 8adf57e0 --pro121-home`.
The ordinary Home session uses the existing event wait and scale hint. The
Pro path checks the firmware, GPU and PCH identity, early Wi-Fi fence,
inherited buffer audit and live fence before starting the desktop. No
Air display provider or automatic diagnostic cycle is requested.

Nine host tests passed across test_pro121_home, test_pro121_illumination
and test_pro121_parked. The test-pro121-events target also passed.
Exact release `b4654e0e4c669125` passed hardware_boot_smoke.py with
`--desktop-check --workspace-table gpt --ubuntu-efi /boot/efi/EFI/ubuntu`
under KVM. Q35 advertised the model for scaling and correctly refused the
native providers. The VM remounted its disposable workspace, ran
`desktop home` at 2560 × 1600 with a 1280 × 800 logical desktop, saved
Text, exited and unmounted. The recovered bytes matched and exFAT checked
clean. This verifies the monitor session only.

On hardware check automatic Home startup, file save and reopen, input after
idle, two-finger scrolling, panel and keyboard lighting, speaker volume,
telemetry and a preference change. Exit with Ctrl+Alt+Esc, verify the panel
and keyboard light cleanup, wait for USB unmount and type `reboot`.
Verify persistence in a subsequent session. Keep Ubuntu as default.

### Native Unified Home return and keyboard follow-up

The operator reported generally good results on b4654e0e4c669125 and
requested hotkeys and tear-free output. Session 000663030d46f916-00
recorded 2560 × 1600, the SSD reservation held, Pro Home startup,
F5/F6 responses, successful desktop return and the exit snapshot.
Ubuntu boot ID changed. No pending GRUB entry was reported. Both EFI
payloads matched recovery copies. ProHome1.txt persisted. No prior files
disappeared. desktop.conf was unchanged. Post-snapshot cleanup and a
second-boot preference check remain unverified.

On the same Home branch, scope the shortcut follow-up to deskd and host
tests. Reuse the admitted panel percentage interface and CS4208 speaker
controls. Keep modified shortcuts and legacy trials. Recheck the existing
display backend and ownership replay before any presentation changes.

Release `6dbd8ebcbad333ff` from `733fdc834` uses F1/F2 for five-point
panel steps and F10/F11/F12 for mute, volume down and volume up on the
confirmed CS4208 subsystem 106b:7b00. F5/F6 retain their prior behavior.
Host event, GUI, backlight and profile tests passed. Exact-stage Q35/KVM
repeated the 2× Home refusal and monitor save/unmount rehearsal. Q35 lacks
the hardware for these key effects. Verify them on the Pro and reopen
ProHome1.txt before acceptance.

The Air scanout profiles target 8086:1626 with strides 5632 or 6144.
Home recorded 8086:162b and stride 10240. The original-plus-one flip
simulation and ownership tests passed, including rejection at the 4096
page transfer limit (4128 required, 4160 reserved). Replaying the prior
EFI observation still returned zero grants. Keep inherited presentation
until the spare and its complete lifetime are protected.

### Native Home hotkey return · 2026-12-19

The operator confirmed all seven hotkeys on release `6dbd8ebcbad333ff`.
Session `00066303588f1205-00` recorded a 2560 × 1600 inherited display
at 2×, the SSD reservation held and a complete Home return with an exit
snapshot. F2 raised panel brightness to 25% and 30%, then F1 lowered it
to 25%. F5/F6 returned keyboard levels from 0 through 96. All 14 audio
requests succeeded, including F10 mute and F11/F12 volume changes.
A second F10 press to restore the previous level was not recorded.

Ubuntu boot ID changed and GRUB reported no pending entry. Installed
and recovery manifests matched verified local copies. Archived all four
session logs and checked their hashes. Only log files and filesystem
metadata changed. ProHome1.txt remained byte-identical. Text opened an
11-byte file successfully, consistent with its size. The log omits the
filename. Preference changes, post-snapshot cleanup and tear-free output
remain outside this result.

### 2026-12-24 · Standard Home integration into main

Integrate the tested Pro12,1 desktop through #671 against main
`982163034`. Keep main's ports, apps and widget pins. Carry the
passive cache and ring admission checks, ordinary desktop scanline
scheduling, paired boot image and host/guest fixtures from #672.
Reserve a distinct graphics flag because Pro11,2 uses bit 7.
Keep the other GPU experiments, VMM and scheduler work on #672.
Preserve other models' staging, hotkeys, presentation and storage
paths. Validate with the matched build, host checks and disposable
VMs. Native acceptance refers to the original releases only.

### Offline Home on the integrated desktop

Use `make pro121-home` and stage with
`python3 tools/hardware_boot.py stage --desktop-volume 8adf57e0 --pro121-home`
on this unit. The RAM kernel uses the inherited panel and a separate
USB workspace. The exact command line and board, BCM43602 fences,
SSD reservation, unbound memory census and protected firmware ring
are prerequisites for scanline timing. No GT wake adapter is linked.
Home still works with ordinary copies when observation is unavailable.
This profile provides no native GPU submission, reset, retirement,
page flipping, VT-d activation, internal SSD mounting or wireless access.

The desktop declares up to 16 regions per update. Only the first
strip can request a retry, before writing any pixels. The kernel
restores the caller address space and releases the service window
before a userspace yield. A fresh line check precedes each retry.
Regions share a 10 ms wait allowance, with up to eight retries per
region. Oversized updates and exhausted waits fall back to ordinary
copies. A missed copy reserve disables subsequent timing hints.
The Home kernel and desktop use bit 8 (v2). Fresh staging rejects
the older experimental pairing with bit 7, which main already uses
for the Pro11,2 desktop. Archived releases retain their own recipes.
The current bundles needed 10,277 clusters on a volume with 10,205
available. Home uses a dedicated 44 MiB RAM volume to keep the full
app set. The original 40 MiB recipe remains unchanged for other units.

The original physical run of source `a9cd1f915`, release
`7b9305b9337b741b`, session `0006635c3c8aca46-00` recorded 1,583
frames and 1,772 rectangles. Of 1,584 size-eligible rectangles,
1,475 used scanline scheduling, including 215 taller than 1,056
rows. Another 109 hit timing or retry limits and 188 exceeded the
size bounds. Peak charged wait was 9,996 µs. No scheduled copy
overran its reserve. The operator found dragging smooth with
occasional visible tears. The counters cannot attribute individual
tears. Help scrolled and exited normally. The desktop reaped both
children, one with status 143 during shutdown. Home returned cleanly.
The trial, recovery and Ubuntu EFI files verified on return.
Only the logs and workspace metadata changed.

### 2026-12-24 · Merged Home acceptance

The operator confirmed the full MacBookPro12,1 checklist on release
`c975495ba4b2080d`, session `0006635d1ecf91bb-00`. Staged source
`4fdfd9bea` and merge `245ff1baa` (#671) have the same tree.
This acceptance covers that tree and the offline Home profile.

The 2× desktop, Text, Help scrolling, app switching, dragging through
reversals and release, System readings and all seven hotkeys worked.
An extra F5 at zero returned the expected lower limit (`-4`). F6 then
raised the level to 96 and F5 brought it back to 32. All four apps
exited with status zero. The desktop completed 2,332 updates and
returned cleanly. The operator confirmed the exit checklist, including
panel and keyboard light cleanup and USB unmount after the last snapshot.
Only session logs and workspace metadata changed. Ubuntu returned with
no pending one-shot boot. The trial, recovery and Ubuntu EFI files verified.

Of 2,584 rectangles, 1,690 used scanline scheduling, 75 reached a
timing or retry limit and 819 exceeded size bounds. The desktop received
354 wait hints. Timing remained enabled and no scheduled copy exceeded
its reserve. These counters cannot establish tear-free output.

**Timing review remains open.** Peak charged wait reached 12,511 µs
against the shared 10,000 µs allowance, up from 9,996 µs on a different
workload. The charge includes elapsed time through the next scanline
check. A host replay delayed a yield after a 6,487 µs hint and reproduced
that peak. The next unsafe region fell back without a further wait.
The native totals lack the individual request and return timestamps
needed to identify the cause or frequency. Keep the existing limit
and capture those timestamps before closing the timing review.

### 2026-12-24 · Locate the 12,511 µs charge

On `device/macbookpro12-1/home-acceptance`, keep the tested #671
desktop and pins fixed for comparison. The newer main at `5ed78897e`
also changes storage and is outside this comparison. Instrument only
the Pro Home scanline observer and its syscall boundaries. Reuse the
desktop's existing clock samples. Distinguish time spent sampling,
returning a hint, yielding and re-entering the blit, including earlier
regions of the same update. Test the accounting with delayed returns
in the host and Q35 fixtures. Preserve the original wait limit, copy
rules, hardware gates, 100 Hz scheduler and USB timing.

The kernel's remaining-budget check reserves 20 µs for re-entry, so
the sum of requested delays in an update cannot exceed 9,980 µs.
A 12,511 µs charge therefore includes at least 2,531 µs beyond the
requested time. It need not contain a single 12 ms pause. In the host
fixture, two regions charged 6,503 and 6,008 µs respectively. A slow
probe with no hint also reproduced the peak, as did separate delays
on hint return, during the yield loop and on re-entry. These are
synthetic cases. The native log contains no attribution timestamps.

The Pro-only recorder keeps fixed storage and prints at close. For a
complete update, compare `pro121-home-charge` with the original peak.
Sum probe, hint return, yield loop, re-entry, requested-time floor and
unknown durations. Requested time is a reference, already included in
the charge. Re-entry includes preparation of the first strip. Missing
or out-of-order clock pairs count as unknown. `late_updates` counts
updates above 10 ms once each. On that peak update `pro121-home-retry`
describes the valid retry with the greatest excess over its hint.
The longest gap brackets a yield and adjacent syscall overhead.
Tick, switch and preemption deltas cover that retry system-wide.
They cannot identify a competing task. No change to wait policy,
scanline admission, copy order, interrupt routing or device ownership.

Source `8039f664a` passed the host and single-CPU Q35 scanline
fixtures across 1,646 phases. An isolated comparison against #671
matched admission, fallback, write and timing counters for 16,460
synthetic cases, including 13,887 multi-region updates. This checks
logic under identical inputs. It cannot measure recorder overhead.
Stage `72c3607c8f632acb` retained the accepted RAM desktop and EFI
loader. The Ubuntu GRUB VM refused the unsupported hardware path,
then opened monitor Home, saved Text and unmounted a disposable GPT
workspace. No physical run of this diagnostic yet. Keep the original
peak under review until a native return captures a late update with
a complete breakdown. A run without a recurrence cannot settle it.

### 2026-12-24 · Native Home wait trace

Release `72c3607c8f632acb` from `8039f664a`, session
`00066368b1a39b4d-00`, completed 9,583 updates. The operator saw
some tearing without lag. Of 10,992 rectangles, 8,078 used scanline
scheduling, 1,111 hit timing or retry limits and 1,803 exceeded the
size bounds. No scheduled copy exceeded its reserve. The log cannot
locate a visible tear within the session.

Three updates exceeded 10 ms. Peak update 9,006 charged 10,708 µs.
Scanline probes accounted for 3 µs. One interval from hint to recheck
lasted 10,705 µs against a 9,644 µs request. The recorder rejected
the event sequence (`missing=1`) and omitted the retry breakdown.
The 1,061 µs excess in that interval cannot be assigned to a yield,
return or re-entry. The earlier 12,511 µs peak remains unexplained.

A host replay reproduced those fields with omitted samples, an extra
clock read under the same PID or an unfinished yield pair. A separate
PID's clock read was ignored. For the next diagnostic, identify the
issuing thread, count each event, record the rejection reason and
preserve the timing boundaries even for an incomplete sequence.

The desktop and its one child exited cleanly. Only workspace metadata
and session logs changed. The one-shot entry cleared and the EFI and
recovery files verified. The isolated collector needed an explicit
local decoder import. The archived exit snapshot already contained
the incomplete timing record. Keep both review findings open.

### 2026-12-24 · Thread identity and fallback causes

Continue on `device/macbookpro12-1/home-acceptance` at `788a158ed`
with the exact desktop from `72c3607c8f632acb`. The newer integration
head `7c6200c96` has unrelated storage and pin changes. Isolate the
Pro Home recorder, its decoder and test fixtures. Bind each hint to
the issuing scheduler thread, preserve failed sequences and distinguish
size limits from timing decisions without changing admission. Check
the previous peak in simulation and rehearse the new kernel with the
same Home and loader before a new one-shot trial.

The observer uses the scheduler's boot-lifetime thread ID at the hint
and recheck. Only that thread can supply phase samples. Other calls
under the same PID contribute to a sibling count. The peak keeps its
largest excess even for an invalid sequence. Session storage keeps the
first three failures and the largest subsequent excess, with retained
and omitted counts. A missing recheck has no inferred end time.
Run `python3 tools/pro121_home_trace.py EXIT_LOG` on one verified
exit snapshot. Rejected sequences remain unclassified. Review any
nonzero fault or late count independently of desktop cleanup.

The previous 2,914 ordinary rectangles comprise 1,803 oversize and
1,111 timing decisions. That session has no shape or per-cause data.
The new size counters separate full screen, height alone, area alone
and both limits. Timing causes in priority order are retry cap,
exhausted update, delay plus re-entry above 10 ms, then insufficient
remaining allowance. Each reason records pixels, multi-region and
retried counts, unstable probes and the largest example. Near size
misses are within 64 rows and 5% of the area cap. Near timing misses
require up to 250 µs beyond the remaining allowance. These thresholds
only describe the samples. Pixel totals include overlapping writes.

A deterministic 1,646-phase sweep with 5 µs yields and one rectangle
at y=160 found 453 long waits at 1,651 × 1,120. Adding one column
made the area 1,850,240 pixels and bypassed timing at all phases.
At 1,400 × 1,121 only the height limit applied. These are examples,
not a reconstruction of the native shapes. Across 16,460 synthetic
comparisons, the admission, copy and retry decisions matched #671.

Source `dcee934f2` passed the host and single-CPU Q35 fixtures across
1,646 phases. The 10,708 µs replay excluded sibling calls and retained
the rejected sequences. The offline decoder reconciled both timings
and bytes on synthetic exit logs. The first staging check looked for
a literal retry label. The binary uses one format for both retry and
incomplete records. Verification against that format and both labels
passed on the same staged bytes. Release `e86392d00f831d9a` passed
the Ubuntu GRUB rehearsal with the expected identity refusal, manual
Home path, Text save and unmount. The launcher and interrupted slot
rollback passed on disposable copies.

### 2026-12-24 · Help and Text drag comparison

Release `e86392d00f831d9a` returned to Ubuntu. The verified exit
snapshot shows three launches and three reaps, clean observer shutdown
and no admitted copy overrun. The operator saw frequent tearing when
moving Help slowly and little tearing with Text.

Across 8,829 updates, 4,954 rectangles used scanline timing and 4,947
fell back to the ordinary copy. All 48,285,212,768 bytes reconcile.
Size accounted for 4,594 fallbacks (2,462 height, 42 area, 2,087 both
and three full screens). Another 352 needed longer than the wait cap
and one encountered an exhausted update. These are session totals.
There is no window identifier or visible tear counter per rectangle.

The desktop damages the old and new frames, merges overlapping damage
and scales the result by two. For an unclipped, isolated drag, a
one-unit horizontal move turns the default 760 × 540 Help client into
a 1,538 × 1,186 physical update including borders and shadow. That
exceeds the 1,120-row limit even at the slowest speed. The default
720 × 480 Text client produces 1,458 × 1,066. The largest recorded
height-only fallback, 1,552 × 1,192 on update 5,311, matches the
geometry of Help moving eight units across and three down. A horizontal
move of 12 units already exceeds the 1,850,000-pixel limit too.

Host replay combined the pinned widget damage merger and desktop
scaling with the Home scanline fixture at y=160 and 5 µs yields.
Across 1,646 starting phases, the one-unit move was admitted 1,247
times at either width with a 480-high client. The remaining 399
required too long a wait. At either width with height 540, all 1,646
fell back for height. Swapping heights preserved this result across
both widths. With height 480, 27 logical units of vertical motion
still fit and 28 exceeded the limit. The replay tests geometry under
synthetic timing. Confirm on hardware with matched short and tall
windows before qualifying a larger copy budget.

Two updates exceeded the shared 10 ms wait allowance. The peak was
11,124 µs on update 2 with 8,476 µs requested. The recorder filtered
four sibling events and rejected all 2,223 sequences. All four retained
examples had clocks without yield markers, including the peak. The
raw I/O backend handles SYS_YIELD before the instrumented switch.
The shared syscall_yield helper now records it under the Pro Home
guard. The raw backend host regression failed before the change and
passed after it. The synthetic host and Q35 timing fixtures passed
and the Home kernel linked. The fixed recorder awaits physical
verification. The original peak remains unattributed. No display
limits, app defaults, scheduler or hardware policy changed.

### 2026-12-24 · Air ownership audit

On `device/macbookpro12-1/home-acceptance` at `9079c2a22`, compare
the Air7,1 and Air7,2 Home prerequisites on main `cc7b0298d` with the
Pro private pair in PR #672 at `38aeff887`. Trace the actual boot
chain and the desktop separately. Check the host adapters against
archived Pro observations. Stop before any native ownership change.
This is a documentation and offline testing task only.

The [audit and reproduction steps](macbookpro12-1-air-ownership.md)
trace two different lifetimes. Both Air Home paths first require an
early single-image round trip with peer VT-d active, ten downstream
bus masters stopped and a reset-backed engine epoch. The later
desktop rotates two driver-owned images after restoring peer state.
The standard Pro has no equivalent takeover. Keep its native path
closed. Do not extend the wake-only firmware agreement to writes.

Both Air scanout and desktop host suites, peer controls, Pro private
memory, mapping and pipeline fixtures and 32 Python tests passed.
All 15 Pro archives replayed with zero grants. The Air host runs
also kept the passive obligation mask at 255 after a successful
reset. The next decision is whether an alternate early owner can
prove submission and peer exclusion without the prohibited operations.
No driver edits, VM trial, boot staging or native changes.

### 2026-12-24 · Early ownership without a shared remapper switch

Review `7859fbb0a` against main `cc7b0298d` and Pro11,2 PR #681
at `bca7ce4c2`. Compare the Haswell display path separately from
the new PCI, DMA and firmware work. Test what the shared interfaces
can prove against the archived Pro12,1 DMAR and requester inventory.
Stop at missing hardware authority. No PCI, storage, remapper,
GPU or firmware changes and no native boot.

The [combined investigation](macbookpro12-1-early-ownership.md) found
that the new PCI and DMA cores can reserve the software writers and
represent six high memory runs in host simulation. The inventory-only
parser experiment preserved the x2APIC opt-out flag and matched all
26 routes on the archived DMAR. The active API remained strict.
Neither inherited queue can proceed on these software claims alone.
The existing Haswell display path keeps RAM pinned until reset and
does not establish a Broadwell transfer. Keep the SSD undisturbed,
Wi-Fi fenced and all native gates closed.

The local `early-review-7859fbb0a` reproduction bundle retains the
fixture sources, setup script, controller tests and results. Both
queue refusals, six guard losses and six partial unmap cases were
reproduced. No Q35 or physical boot was performed for this review.

### 2026-12-24 · Simulated early graphics ownership

Scope on `c46b43235` is a host-only integration of the Pro11,2 PCI and
DMA interfaces with the Pro12,1 private scanout model. Check admission,
two inherited blitter states, loss of any participating claim, restoration
and pair retention under one lifetime. No firmware, kernel or boot changes.

The [integrated simulation](macbookpro12-1-early-ownership.md#integrated-host-simulation-on-december-24)
uses #681 at `bca7ce4c2` and #672 at `38aeff887`. The archived startup
inputs alone stop before the first simulated traffic block. With explicit
synthetic external holds, disabled and enabled-empty BCS each passed six
full pixel comparisons, inherited return and restoration. Each passed
13 pipeline and 26 DMA/display containment cases under both the normal
build and address/undefined behavior sanitizers. The 8,320 pages and
four claims remain reserved through simulated reset even on success.
An audio PCI command change seen later in the archived boot would
invalidate this early reservation. No ordinary driver handoff is implied.

Reproduce with `make test-pro121-early-owner`. No VM, boot media, recovery
or physical state changed. A read-only EFI agent census is the next
candidate hardware investigation. It cannot establish the continuous
external holds. Require firmware and peer exclusion. Keep GT reset and retirement,
VT-d and all native graphics mutations blocked.

### 2026-12-24 · EFI graphics and audio client survey

From `c153f35cb` with main `cc7b0298d`, compare the Pro11,2 client
observer at `e14e3f7e7`. Check open protocols for graphics, display
audio and PCH audio before Limine. Preserve the Pro EFI handoff guards,
USB logging and one-shot Ubuntu return. A missing or changed record is
inconclusive. Even a stable empty list grants no hardware authority.

The separate `agent_native.zig` entry samples PCI I/O open records
before the ordinary observer opens graphics. It reads locations and
selected PCI identities and commands, closes its temporary GET queries
and rechecks the handle list and exact client tuples. The report covers
00:02.0, 00:03.0 and 00:1b.0. It separates driver, child-controller and
exclusive opens from ordinary users. Shared-agent bits 0, 1 and 2 follow
that device order. On each selected handle and distinct direct child,
two protocol samples count graphics output separately from other
interfaces. A missing audio function has a distinct absent row. A
refusal, unlinked output or no recorded client cannot certify exclusion
of firmware, SMM or DMA.

Only bounded counts, mode masks and PCI identity fields travel in the
exit witness. The diagnostic kernel checks both reads with the original
release, CPU, exit, register and full GGTT checks. The ordinary ABI still
requires zero padding. The USB writer runs after observation under the
existing RAM-only guards. It never invokes a client, disconnects a driver
or requests exclusive access during enumeration.

Reproduce with `make test-pro121-agents vm-pro121-agents` and
`make build/pro121-agents/native.elf`. The first VM exposed an ordering
error on a deliberately changed synthetic flag. Check the original
binding first and validate the extension only for an accepted handoff.
The corrected OVMF rehearsal checked and released nine PCI handles,
identified one graphics driver and child and found no managing PCI I/O
opens on either emulated audio function. These are guest results only.

Native candidate `d7d0ca6e6237dc09` from `1b7fa8850` is staged locally
in `hardware-macbookpro12-1/efi-agents-c153f35cb`. All four loadable
segments and the entry point match the unstripped ELF. The host suite
passed 47 import and 17 reader cases, return, client and decoder tests.
The synthetic guest saved and unmounted its USB report, consumed the
one-shot and reached the default. Missing-record and missing-USB controls
refused. The exact native EFI rejected Q35 and GRUB returned to default.
The separately loaded native kernel stopped at the expected foreign
hardware guard. Neither refusal constitutes a physical result.

Dry run verified the workspace, current `67797f99737744c2`, recovery
`f9cbab44a38847a8` and the separate trial capacity with the 32 MiB
margin intact. No existing EFI release needs removal. No installation
or next boot has been requested at this checkpoint. Use the staged
`sudo python3 -I launch.py --run` once, then `python3 -I collect.py` on
return. Preserve any early return without a receipt as incomplete.

#### Native EFI client return · 2026-12-24

Release `d7d0ca6e6237dc09` from `1b7fa8850`, session
`0006636bd3e2fd01-00`, returned to Ubuntu with the one-shot cleared.
The installed images matched the stage. The three snapshots agreed,
including the EFI and kernel fingerprints for the display registers and
GGTT. All 4,123 read windows closed. USB checkpoint and guards passed,
550 prior files outside the metadata index retained their hashes, and
the Ubuntu loaders and both standard SrvrOS releases matched their
backups. The local return record and archived snapshots are in
`hardware-macbookpro12-1/efi-agents-c153f35cb`. Replay with
`python3 -IB verify-return.py` there before changing the installed menu.

| PCI function | Command | PCI I/O entries | BY_DRIVER entries | Other protocol managing entries |
| --- | ---: | ---: | ---: | ---: |
| Graphics 00:02.0 | 7 | 4 | 1 | 7 |
| Display audio 00:03.0 | 6 | 2 | 0 | 0 |
| PCH audio 00:1b.0 | 6 | 4 | 1 | 0 |

The observer closed its own queries on all 27 PCI I/O handles. No
selected PCI I/O entry was exclusive or a child-controller open, and
no managing agent was shared between the three PCI functions. These are
pre-Limine relationships. The survey cannot tell whether either driver
continued to act after EFI exit or who made the PCH command change on
the earlier boot. Both inherited PCH samples had no running audio
streams. Both SSD engines stayed running in the samples, the buffer
reservation was installed, shared translation stayed off and Wi-Fi
remained fenced. Hardware grants remain zero.

Two Graphics Output Protocol handles existed globally. Neither appeared
on the selected devices or their observed PCI I/O children. The kernel
counted 26 PCI devices and Ubuntu matched all 26 addresses and IDs across
the reboot. The EFI summary omits the full address list, so the count
difference cannot identify a device or establish an extra DMA requester.
Next compare normalized EFI and kernel PCI addresses and trace both
graphics outputs by device path and agent relationships in one read-only
pass. Keep native ownership, reset, retirement and page flips blocked.

### 2026-12-24 · EFI PCI inventory and graphics output routing

From `a4ac32fbd` after checking main `e26d9f797` and Pro11,2
`947626089`, extend only the client diagnostic. Compare EFI and kernel
PCI addresses and identities in the same boot. Enumerate global GOPs,
trace paths, child links and managing agents, and retain ambiguous
results without granting ownership. Preserve USB logging and one-shot
Ubuntu recovery. No driver disconnects, device writes by the observer,
GT operations, SSD changes or remapper activation.

#### Output routing rehearsal · 2026-12-24

Candidate `af7f6d00f77290bc` from `4025d1317` is staged locally in
`hardware-macbookpro12-1/efi-routes-a4ac32fbd`. The diagnostic adds a
bounded 3,600-byte extension in the existing handoff page. Only scalar
references, firmware file IDs and protocol observations cross the handoff.
No GOP method or driver binding method is invoked by the survey. It closes
its queries and checks the observer's PCI and GOP client records. The kernel
compares both copies and prints its existing PCI inventory for correlation.

Run `make test-pro121-agents test-pro121-efi-import` and
`make vm-pro121-agents`. Replay the saved VM log with
`python3 tools/pro121_efi_agents.py build/pro121-agents/exit.log --vm --require-routes`.
Host checks covered missing and ambiguous paths, overlapping images, an
EFI-only address, changed IDs and malformed records. An initial test fixture
accidentally replaced the prefix of an audio ID when changing the handle
count. Narrowing the fixture substitution preserved the ID and the tests passed.

In Q35/OVMF all nine PCI addresses and identities matched. The first GOP
had a path and child link to 00:02.0. Its three entry points resolved to the
image managing PCI I/O there. The GOP client was a different image. The
console GOP lacked a device path and resolved to a third image. All three
USB checkpoints agreed. Missing handoff and missing USB controls refused
as expected. The exact staged image refused foreign hardware, GRUB consumed
the selection and the default boot ran. Direct kernel entry without the
observer reached the expected halt in the separate negative VM test.

The Ubuntu dry run verified the archived and installed previous diagnostic
`d7d0ca6e6237dc09`, current, recovery, Ubuntu loaders and USB inventory.
The launcher reuses only that completed diagnostic slot, with at least
33.04 MiB projected free at preflight. Local copies passed restoration after
each of three injected write failures. Installation and one-shot selection
remain pending. Run `sudo python3 -I launch.py --run` from the staging
directory with AC and USB attached. On return run `python3 -IB collect.py`
and `python3 -IB verify-return.py` there. Preserve any incomplete receipt.
Compare EFI-only, kernel-only and changed devices, including unreadable
identities. Check each method image against path, binding and consumer
evidence. A pre-exit association provides no post-exit exclusion guarantee.
No physical route result or hardware grant yet.

#### Missing output routing receipt · 2026-12-24

The Mac returned to Ubuntu after the one-shot for `af7f6d00f77290bc`.
The boot ID changed and the selector cleared. The installed image, menu,
Ubuntu loaders, desktop and recovery matched their verified copies.
All 554 files on the mounted USB, including the metadata index, matched
the preflight hashes. No new session was present. The screen was
unattended. The last executed stage is unknown. Treat this as incomplete.
Preserve the launch and comparison in `efi-routes-a4ac32fbd/return.json`.

From `1ecd4dae4` after checking main `0dbe6a14d` and Pro11,2 bringup
`2ed55d9b3`, localize early failures in the Pro12,1 EFI client diagnostic.
Keep PCI identity and release checks independent of optional route data.
Never accept partial driver attribution. Retain all platform safety gates,
the existing USB reporting path, automatic return and zero hardware grants.

#### PCI-only receipt and early refusal display · 2026-12-24

Release `7446912d410589f9` from `2b31b4fd7` is staged locally in
`hardware-macbookpro12-1/efi-refusal-1ecd4dae4`. The route extension uses
12 more bytes of the reserved page for a stage, item and reason. An
optional metadata failure discards all output, image and relationship
records. PCI-only reporting still requires stable handle lists, checked
PCI clients and releases, the existing verified handoff and platform
safety checks. Failed closes, failed rechecks and drift stop the survey.
If the EFI observer returns an error, it attempts to show the failing
step and error name on the firmware text console for eight seconds.
No firmware variables or extra storage writes are needed for this message.

Host checks passed with `make test-pro121-agents test-pro121-efi-import check-docs`.
Both `make vm-pro121-agents-partial` and `make vm-pro121-agents` passed,
including missing handoff and missing workspace controls. The injected
first GOP path failure preserved nine matching PCI addresses and reported
`4/1/3` across all three checkpoints with no provider attribution.
The normal VM resolved both outputs. The full-survey decoder rejected
the partial log. Archived native v1 and VM v2 results decoded unchanged.

The staged foreign-hardware test showed `Pro EFI stopped - PCI inventory /
ForeignDevice`, cleared the one-shot and reached the default boot. Kernel
entry without the observer reached the expected halt. The Ubuntu dry run
verified the current, recovery, Ubuntu and prior trial files. Local slot
rollback tests passed. The launcher reuses only the archived incomplete
trial slot with 33.03 MiB projected free. No installation or selection
yet. Run `sudo python3 -I launch.py --run` there with AC and USB attached.
Watch for a stop message and preserve it if visible. After Ubuntu returns,
run `python3 -IB collect.py` and `python3 -IB verify-return.py`. Check for
a refusal before interpreting any route. No physical provider attribution,
extra PCI identity or authorization for graphics writes has been established.

#### EFI route selection and manual Home return · 2026-12-24

Trial `7446912d410589f9` is incomplete. The operator reported an
automatic return to Ubuntu followed by a manual selection of current.
The only new session, `0006636c60f0c703-00`, matched the exact Home
command line for `67797f99737744c2`. Help ran for 15 seconds and clean
exit and the normal power cleanup were recorded. All three snapshots
agreed, 553 older non-index files retained their hashes and the installed
trial, Ubuntu, current and recovery files verified. The one-shot cleared.
The two Home samples showed both SSD engines running, shared translation
off and Wi-Fi fenced. No EFI routing receipt exists for the first boot.
Clearing the selection alone cannot distinguish a skipped entry from
an early observer return. Keep the mismatch in the prior run directory
`efi-refusal-1ecd4dae4` with its separate `review-home.py` replay.

From `b8aeff4f9` after checking main `a3f66ef40`, reuse the exact installed
observer and kernel. Limit the retry to the unit's local one-shot menu,
launcher and evidence directory. Test explicit GRUB selection and early
return, keep the default Ubuntu entry, preserve current and previous,
and require a fresh preflight before every launch. No change to firmware,
the diagnostic payload or any device driver.

The retry lives in `hardware-macbookpro12-1/efi-menu-7446912d410589f9`.
The dry run checked all 557 USB hashes and the original installed image.
The launcher only replaces the diagnostic custom menu and requests a
single boot. Current and previous stay on their existing releases. The
revised one-shot menu uses the target ID for visibility and checks
`boot_once` and the cleared selection before starting the observer.
The Q35 GRUB rehearsal included separate current and previous entries.
It selected the diagnostic once, showed the selected, cleared and loaded
steps in order, displayed the expected foreign-device refusal, then
reached the Ubuntu stand-in with no pending selection. No physical
selection has been requested at this checkpoint.

From the retry directory run `sudo python3 -I launch.py --run`. Leave GRUB
alone. Watch for “EFI CHECK” and capture any “Pro EFI stopped” message.
On return run `python3 -IB collect.py` then `python3 -IB verify-return.py`
there. A manual boot of current starts Home and cannot supply this receipt.

#### EFI menu retry return · 2026-12-24

The retry of `7446912d410589f9` returned to a new Ubuntu boot. The
one-shot was clear, the exact revised custom menu was installed and all
observer, Ubuntu loader, desktop and recovery files matched. The mounted
workspace `8adf57e0` retained all 557 hashes including the metadata index.
There was no new session. Keep this result incomplete. The local directory
`hardware-macbookpro12-1/efi-menu-7446912d410589f9` contains the launch,
failed collection log, before and after inventories, and `return.json`.
The comparison can be replayed with `python3 -IB record-return.py` there
while this menu and payload remain installed. There is no kernel evidence
of a PCI difference or graphics provider from this run.

The operator confirmed automatic return with no observed stop. The
last EFI step remains unknown. From `79fbfa5f0`, checked against main
`505f425fc` and Pro11,2 bringup `2ed55d9b3`, isolate the PCI inventory
from graphics attribution in a separate observation-only EFI profile.
Use the Pro client survey and the existing protected kernel transport,
USB checkpoints and one-shot return. Compare segment-zero PCI functions
and identities on the same boot. No GOP inspection, route attribution,
disconnects, GPU operations beyond the inherited read-only fingerprint,
storage driver changes, remapper changes or hardware grants.

#### Dedicated PCI comparison rehearsal · 2026-12-24

Candidate `e8a438e8a7b1d305` from `663c06f27` is staged locally in
`hardware-macbookpro12-1/efi-pci-79fbfa5f0`. The separate EFI producer
keeps the checked PCI locations, identity and class reads, client census,
GOP handle count and handle list recheck. It omits the optional image
enumeration, path parsing, GOP method reads and driver binding inspection.
The kernel requires a distinct PCI-only tag and an empty attribution
payload. Unreadable PCI identities remain unknown. The cause of the
previous missing log remains open.

`make test-pro121-agents test-pro121-efi-import check-docs` and
`make vm-pro121-pci` passed. All nine guest addresses, IDs and classes
agreed across EFI and kernel in three checkpoints. Missing handoff and
USB controls refused as expected. The decoder rejected a PCI-only receipt
as a full survey and rejected both older route profiles as PCI-only.
The exact GRUB VM selected PCI CHECK once, refused foreign hardware and
returned to default. Direct kernel entry reached the expected halt.
Temporary copies restored correctly after each injected write failure.
The dry run checked the old diagnostic archive, standard images and all
557 USB files. Two Ubuntu reads yielded 26 stable PCI identities.

The launcher reuses only the archived diagnostic slot and keeps at least
33.03 MiB projected free on the EFI volume. No installation or selection
yet. From the candidate directory run `sudo python3 -I launch.py --run`
and let PCI CHECK run automatically. On return run `python3 -IB collect.py`,
`python3 -IB verify-return.py` and `python3 -IB compare-linux.py --after`.
Only a matched receipt can identify the address difference. Both graphics
providers and post-exit ownership remain unverified.

#### Native PCI inventory return · 2026-12-24

The operator saw PCI CHECK 3/3. Release `e8a438e8a7b1d305` from
`663c06f27` saved a consistent receipt in session
`0006636cb0b815bd-00`. All three snapshots agreed. EFI checked and
released 27 PCI I/O handles. The 26 SrvrOS devices matched the addresses,
IDs and class/revision values from Ubuntu before and after the trial.

**00:16.1** was the only EFI-only handle. No BY_DRIVER open was observed.
The ID field was 0xffffffff, which also represents a read error in this
collector. The class read was skipped. The address corresponds to MEI 2
in the [Intel 9 Series PCH datasheet, section 23.2.1.18](https://www.intel.com.tw/content/dam/www/public/us/en/documents/datasheets/9-series-chipset-pch-datasheet.pdf#page=775).
The adjacent 00:16.0 was 8086:9cba. The evidence identifies a firmware
handle at that address. It does not establish a responding second MEI
controller or another active DMA requester.

Both graphics outputs were counted. This profile intentionally omitted
provider lookup. The read-only display and GGTT fingerprints matched.
All 4,123 windows closed with zero grants. Both sampled SSD engines
remained running, the buffer reservation was installed, translation
remained off and Wi-Fi was fenced. Ubuntu returned with no pending
selection. Loaders, desktop, recovery, and all 556 prior non-index USB
files verified. See `return.json` and `comparison.json` under
`hardware-macbookpro12-1/efi-pci-79fbfa5f0`.

From `9c7f92d24` after checking main `505f425fc` and Pro11,2 bringup
`2ed55d9b3`, isolate GOP provider lookup in a separate observation
profile. Compare published entry points with loaded image ranges. Inspect
file IDs only for relevant images. Omit controller and output device path
walks and the Apple EG2 query. Retain all PCI checks, release checks,
guarded reporting and automatic return. No graphics method invocation,
driver disconnects, GPU writes, remapper activation or device timing changes.

#### EFI graphics provider rehearsal · 2026-12-24

Release `012ca513ffe45f54` from `7f59a0fae` is staged locally in
`hardware-macbookpro12-1/efi-providers-9c7f92d24`. It records whether
each existing PCI ID read failed so a successful all-ones result can
be distinguished from an EFI error. There are no additional PCI reads.

The OVMF test with synthetic display data resolved all three methods
on each output. Image 1 also managed 00:02.0, image 2 was a client and
image 3 provided the console output. The three USB snapshots agreed.
Missing handoff and missing USB controls refused import and saving,
respectively. The previous PCI, full route and metadata refusal records
decoded unchanged. Host tests passed. The exact candidate refused the
foreign VM, consumed the GRUB selection once and returned to default.
The kernel halted without a handoff. A local copy of the archived PCI
slot passed restoration after each of three injected write failures.

The dry run preserved Home, recovery and the Ubuntu loaders and projected
33.16 MiB free on the EFI volume after replacing only the archived PCI
trial. No selection is pending. Native providers remain unverified.
From the candidate directory run `sudo python3 -I launch.py --run`
and allow GOP CHECK to run unattended. After Ubuntu returns run
`python3 -IB collect.py`, `python3 -IB verify-return.py` and
`python3 -IB compare-linux.py --after`. Even a complete provider match
grants no permission to change display state or GPU mappings.

#### Graphics provider return incomplete · 2026-12-24

The operator saw GOP CHECK 3/3 and then a reboot. For release
`012ca513ffe45f54` that message follows successful GRUB chainloading
and precedes control transfer. It cannot establish EFI application entry.
Ubuntu started with a new boot ID and an empty one-shot selection.
Installed payload, menu, Ubuntu loaders, Home and recovery matched their
archives. All 26 Ubuntu PCI identities matched before and after the trial.

Two collection attempts found no new session. All 560 workspace files,
including the index, matched the preboot inventory by path and hash.
The normal diagnostic kernel requests a reboot only after a verified
save and unmount. GRUB also has a reboot path if the observer returns.
The evidence cannot distinguish an early return from an unexpected
reset. Neither graphics provider, the ID read outcome for 00:16.1,
nor the native guard results were captured. Leave ownership unverified.

Replay the installed checks with `python3 -IB record-return.py` in
`hardware-macbookpro12-1/efi-providers-9c7f92d24` while this diagnostic
is installed. See `return.json` and `recheck.log`. Before another trial,
distinguish EFI entry, image enumeration, output inspection, binding
lookup and child loader handoff with visible stage markers. Keep the
same protected reporting and return conditions.

#### Locating the provider interruption · 2026-12-24

From `aa1c83dcd`, checked against main `505f425fc` and Pro11,2 bringup
`2ed55d9b3`, instrument the dedicated Pro12,1 EFI provider profile
and its VM counterpart. Record the last visible step if there is no USB
receipt. Use the existing EFI text console before the timed handoff.
Keep console calls and delays outside the paired GPU surveys, exit
callback and kernel. Preserve the existing one-shot return, release
checks, refusal paths and hardware restrictions. A screen marker proves
entry into a step only. Require a consistent saved receipt for attribution.

#### EFI progress rehearsal · 2026-12-24

Release `9d44197e1a560f37` from `633adc5a5` is staged in
`hardware-macbookpro12-1/efi-steps-aa1c83dcd`. The kernel and Limine
binary are identical to the previous trial. GRUB shows GOP STEPS 1/3
through 3/3. The EFI observer then prints each PRO STEP on the existing
text console and allows 1.5 seconds to read it. With two outputs the
ten lines add about 15 seconds before the timing checks.

| Last visible step | Operation about to start |
| --- | --- |
| 01 | PCI inventory inside the observer |
| 02 | Loaded image enumeration |
| 03.1 or 03.2 | Inspect the first or second output and its clients |
| 04 | Match PCI driver bindings |
| 05 | Recheck the image list and read referenced file IDs |
| 06 | Confirm the outputs and PCI clients |
| 07 | Check the graphics device and handoff slots |
| 08 | Load the child and reserve handoff pages |
| 09 | Begin paired surveys and guarded handoff |

SKIP indicates an optional lookup refusal. A returned child has a
distinct ChildReturned refusal. No console calls or delays occur between
the timed baseline and exit. Console visibility on this Mac is unverified.

Host tests passed. OVMF rejected the foreign device at 01 and then
showed the complete sequence on the simulated path. Three saved reports
agreed and decoded identically to the previous VM run. Missing handoff
and USB controls passed. The exact GRUB VM saw 01 only, showed the
expected refusal and returned to default. Direct kernel entry halted
as expected. A temporary slot copy restored after both injected write
failures. Dry run verified the archived slot, USB, Home and recovery,
with 33.16 MiB projected EFI free. No boot is queued.

From the candidate directory run `sudo python3 -I launch.py --run`.
Keep AC and USB attached. Observe the last PRO STEP and any refusal.
On Ubuntu return run `python3 -IB collect.py`, `python3 -IB verify-return.py`
and `python3 -IB compare-linux.py --after` in order. If collection fails,
retain the failure and check recovery separately with
`python3 -IB check-installed.py`.

#### Numbered observer return and failure policy · 2026-12-24

The intervening Home session `0006636d7c6be5bc-00` added two logs.
After verifying them and refreshing the baseline, the operator launched
`9d44197e1a560f37`. Ubuntu returned with no pending selection. The
installed observer, Home, recovery and Ubuntu loaders verified. All
562 workspace files remained unchanged. No new receipt, last step or
provider attribution was recovered. Evidence remains in
`hardware-macbookpro12-1/efi-steps-aa1c83dcd/return.json`.

Operator requirement for photo diagnostics going forward: detected
failures must stay stopped for a photograph. Only successful runs
may return automatically. From `b7e46373f`, checked against main
`6f738500b` and Pro11,2 `2ed55d9b3`, cover GRUB, EFI and the provider
kernel return decision. Keep protected logging, device checks and
recovery. Demonstrate a persistent failure screen, cleared selection
and default boot after manual restart in the VM.

#### GOP HOLD rehearsal · 2026-12-24

Release `e210b883cd4a9f3e` from `a47b2c0bc` is staged locally in
`hardware-macbookpro12-1/efi-hold-b7e46373f`. Use the dedicated
`hold.efi`, `hold.elf` and `tools/pro121_efi_hold.cfg.in` for this
trial. GRUB waits indefinitely on load or selection errors. On refusal,
including optional lookup errors, EFI shows the failing operation, reason
and last step, requests cancellation of the firmware boot watchdog and
halts with interrupts disabled. There is no timed failure reboot.
Once EFI exits the kernel retains its existing display restrictions.
A kernel halt may leave only the last screen visible. An unexpected
firmware or hardware reset can preempt all software failure handling.

When safe, the kernel preserves even a negative report on USB. Only a
consistent import with two resolved outputs, each with three methods
in a single loaded image, can authorize reset after guarded save and
unmount. Neither output attribution nor a successful return grants
permission to change graphics state.

Host tests and `make vm-pro121-hold` passed. The successful VM returned
to default. Missing handoff produced a negative USB receipt without
reset permission. Missing USB also blocked reset. In the exact-stage VM,
the foreign device error remained visible at the same halted instruction
across two samples 12 seconds apart. A manual VM restart reached default.
A missing observer stopped in GRUB. Both cases cleared the one-shot.
See `efi.png`, `grub.png` and `stage-vm.log`. Direct kernel entry halted.
The first rehearsal was interrupted during the GRUB control and retained
separately. The complete repeat passed. Three injected slot write
failures restored the archived diagnostic. Dry run verified 33.16 MiB
projected EFI free, Home, recovery, USB, loaders and PCI inventory.

No physical launch yet. Run `sudo python3 -I launch.py --run` in the
candidate directory. Photograph a stopped screen before manually
restarting. On return use `python3 -IB collect.py`, then
`python3 -IB verify-return.py` and `python3 -IB compare-linux.py --after`
for a consistent report. If there is no report, preserve the failed
collection and use `python3 -IB check-installed.py` for recovery.

#### GOP HOLD return and GRUB reporting · 2026-12-24

The last visible line was GOP HOLD 3/3. The display stayed there.
GRUB printed this after loading `e210b883cd4a9f3e` and before starting
the EFI application. The new Ubuntu boot had a cleared selection.
All 562 USB files were unchanged. Installed payload, standard entries,
Ubuntu loaders and 26 Linux PCI identities verified. See
`hardware-macbookpro12-1/efi-hold-b7e46373f/return.json`. This proves
neither a hang inside the survey nor that EFI console output was visible.

From `e19500bb1`, checked against main `129adf847` and Pro11,2
`2ed55d9b3`, isolate EFI entry from the provider survey. Let GRUB
report a successful entry round trip and display cleanly unwound
EFI refusals. Retain the indefinite photo stop, protected kernel,
unchanged USB timing, SSD continuity, Wi-Fi fence, and existing GPU
and remapper restrictions. No diagnostic disk writes from EFI.

#### GOP TRACE rehearsal · 2026-12-24

Candidate `5d751bdd893a1506` from `0b156567e` is staged in
`hardware-macbookpro12-1/efi-relay-e19500bb1`. One cleared GRUB
selection loads the same tested image twice. The first call
checks the entry argument and returns without surveying devices.
The second performs the protected survey. The observer skips EFI
console progress and its delays. After a clean unwind, it returns
a bounded error string through EFI ExitData to the
[GRUB chainloader](https://github.com/rhboot/grub2/blob/master/grub-core/loader/efi/chainloader.c#L60-L96).
GRUB stays on the error for a photo. Uncertain release or cleanup
retains the original in-place EFI halt. A hard hang, unavailable
console or post-exit halt may leave only a GRUB marker.

| Screen | Last confirmed event |
| --- | --- |
| A | One-shot entry selected |
| B | Entry probe loaded |
| C | EFI application started and returned success |
| D | Survey image loaded, about to start |
| PRO STOP | Observer returned the displayed operation and error |

Host tests and `make vm-pro121-relay` passed. The simulated provider
run confirmed entry, two survey passes, three consistent checkpoints
and default boot. Missing handoff and USB controls blocked automatic
return. The exact native image in OVMF displayed the expected foreign
PCI refusal through GRUB, stayed stopped and reached default after
manual restart. The missing-image control stayed stopped too. See
`efi.png` and `grub.png`. Direct kernel entry halted. The native
kernel and Limine match the previous release. Two injected slot write
failures restored the archived observer. The launch dry run verified
Home, recovery, USB and 33.16 MiB projected EFI free.

Not yet installed. Run `sudo python3 -I launch.py --run` in the
candidate directory. Photograph a stopped screen before restarting.
On return use `python3 -IB collect.py` followed by
`python3 -IB verify-return.py` and `python3 -IB compare-linux.py --after`
for a consistent result. Preserve missing-session evidence and check
recovery independently with `python3 -IB check-installed.py`.

#### First graphics output mismatch · 2026-12-24

The photo for release `5d751bdd893a1506` shows GOP TRACE A through D,
then PRO STOP 03.1, Graphics output 1, graphics output, Drift. GRUB held
the error for a photograph. The entry probe and survey both ran. At
this step only the ordered comparison of GOP open records can report
Drift. The comparison precedes the check of the inspection result, so
the photograph alone cannot prove the open and close succeeded. This
observation establishes neither a change of GPU state nor a new owner.
The survey stopped before the kernel. The Ubuntu return verified the
installed diagnostic, Ubuntu, Home, recovery, cleared selection, 26
stable Linux PCI identities and all 562 unchanged USB files. See
`hardware-macbookpro12-1/efi-relay-e19500bb1/return.json`.

From `300c873ba`, checked against main `0cbd6cded` and Pro11,2
`2ed55d9b3`, classify the existing two snapshots on refusal. Keep
strict equality, fail closed on release failure, disclose no handles
and perform no additional protocol or hardware probes. Keep the GRUB
photo stop and protected kernel unchanged.

#### GOP difference rehearsal · 2026-12-24

Candidate `fdc32bb0ff031d2c` from `a195d89f1` uses the same GRUB
relay and unchanged kernel and Limine. On ordered comparison failure
it pairs identical records once each in RAM. Order alone still stops.
The photo lists the change category, inspection result, total records
and observer records before and after. Removed and added count unmatched
tuples. A count change on one entry contributes one of each. The
manager flag describes whether any unmatched tuple has a managing mode.
The mode and opens fields show the first unmatched record on each side,
with zero for an absent side. Multiple differences do not establish a
unique correspondence. A close failure takes priority and retains the
in-place EFI stop.

Host tests covered duplicate multiplicity, order, membership, observer
presence and changes to each field. The successful VM decoded identically
to the prior provider test. Missing handoff and missing USB still blocked
automatic return. The first injected trial stopped with a generic error
because the synthetic wrapper dropped the reason. After correcting that
VM-only wrapper the complete rehearsal displayed the injected increase
from one to two opens at 03.1 and stopped for a photo. This is a fixture
result only. The native binary was unchanged by the fixture correction.
Foreign-device and missing-image stops, manual restart, direct kernel
halt, two injected installation failures and the launch dry run passed.

Local evidence and the uninstalled release are under
`hardware-macbookpro12-1/efi-drift-300c873ba`. See `first-stage-vm.log`,
`stage-vm.log` and `drift.png`. Run `sudo python3 -I launch.py --run`
from this directory with USB and AC attached. Photograph the full stop,
including the two lines after Drift, before restarting. On return use
`python3 -IB collect.py` followed by `python3 -IB verify-return.py` and
`python3 -IB compare-linux.py --after` for a consistent report. Preserve
any failed collection and verify recovery using
`python3 -IB check-installed.py`. An EFI refusal precedes USB capture.

#### 2026-12-25 · Preserve the initial GOP client list

Release `fdc32bb0ff031d2c` stopped after TRACE A through D at output
03.1. Inspection returned normally. The sole record disappeared, including
the only agent matching the current EFI image. The removed record had
mode 2 (GET_PROTOCOL), one open and no management rights. The photograph
does not establish who created the record or its controller field.
The explicit close in the original survey could remove an earlier open
with the same identity. No provider identification was recovered.
The one-shot cleared, all 562 workspace files matched the baseline and
the Ubuntu inventory of 26 PCI functions matched. Installed payload,
Home and recovery checks passed. The incomplete receipt is in
`hardware-macbookpro12-1/efi-drift-300c873ba/return.json`.

Scope on `12a1598f3` with main at `471eb6ec4` and the Pro11,2 work
at `2ed55d9b3` is the Pro12,1 EFI diagnostic and its disposable VM
tests. Check for the exact passive record before the survey touches PCI
or enumerates loaded images. Preserve the full ordered list and refuse
ambiguous clients. No new handoff privileges, kernel, device control,
production desktop or boot default changes are in scope.

The relay in `6b63e9eaa` compares each initial GOP list after PCI
enumeration, immediately around interface inspection and again after
provider file lookup. It also checks any matching PCI child GOP against
the baseline. Only a sole GET_PROTOCOL record matching this image with
one open and no controller qualifies for an exact-handle lookup with
a null agent. No close is issued for that lookup. The record remains
in the counts. A controller on this record yields PassiveController.
Clients in the usual path still require explicit release of our own
tracked lookup. The observer invokes no graphics methods. These are
point-in-time observations and convey no ownership.
See [UEFI protocol services](https://uefi.org/specs/UEFI/2.10_A/07_Services_Boot_Services.html#efi-boot-services-openprotocol).

Host tests covered the single passive record, changed fields, additional
clients, removal, ordering and non-GOP rejection. In OVMF the fixture
acquired its own tracked GOP open, verified that the null-agent lookup
returned the same interface with all clients intact, then released its
own open and confirmed the original list. The resulting ordinary survey
decoded identically to the previous two-provider VM run. The native
single-record branch still needs physical verification. Missing handoff
and missing USB prevented automatic return. The exact EFI stage refused
foreign hardware and held until manual restart. Missing loader, injected
open-count drift, direct kernel halt, installation rollback including
two injected failures and the dry run passed.

Release `9a9ff8b93eca054d` is staged locally under
`hardware-macbookpro12-1/efi-borrow-12a1598f3` and remains uninstalled.
Only the observer and release-specific Limine configuration differ from
the prior trial. Home `67797f99737744c2` and recovery `f9cbab44a38847a8`
remain installed. Leave AC and USB `8adf57e0` attached. Run
`sudo python3 -I launch.py --run` from the trial directory. On a stop,
photograph the entire display before manually restarting. Automatic
return requires the complete successful path. After Ubuntu returns use
`python3 -IB collect.py`, then `python3 -IB verify-return.py` and
`python3 -IB compare-linux.py --after` for a matching session. Preserve
any failed collection and check installation with
`python3 -IB check-installed.py`.

#### 2026-12-25 · Native graphics provider survey completed

Release `9a9ff8b93eca054d` from `6b63e9eaa` saved session
`0006636ea12afb6c-00`. Boot, session and exit decoded identically.
The relay passed its ordered client checks through provider lookup.
The exported counts do not retain the agent identity or lookup branch,
so they cannot establish who opened the passive record on the prior boot.

Of 173 loaded EFI images, five were referenced. Numbers below are local
to this boot. Both GOPs reported the inherited framebuffer at
`0xb0000000` with space for the 2560 × 1600 display. Each output's
QueryMode, SetMode and Blt addresses resolved to a single loaded image.

| Interface | Image providing the methods | Management observed |
| --- | --- | --- |
| GOP 1, EFI console | 1 | One GET_PROTOCOL record, no managing open |
| GOP 2 | 2 | Three records including a BY_DRIVER open by image 3 |

Image 4 managed GPU PCI I/O at `00:02.0`. Image 5 managed audio PCI
I/O at `00:1b.0`. No BY_DRIVER open was recorded at `00:03.0`.
The two GOPs provide views of the same framebuffer. The observations
do not establish a second buffer or which image controls scanout after
EFI exits. This profile skipped device path routing and Apple EG2.
All five firmware file IDs decoded as absent. The current fileId helper
returns zeros for a null path, failed path parse or no recognized
firmware file node. Before comparing against Air driver IDs, distinguish
these outcomes with bounded path status reporting for the referenced
images only. Keep paths, pointers and file names private.

The observer released all 27 PCI I/O opens. The sole EFI-only address
`00:16.1` had no BY_DRIVER open. Its ID read succeeded with `0xffffffff`
and the class read was skipped. This resolves the prior read-error
ambiguity without establishing an active device. All 26 kernel devices
matched Ubuntu before and after the trial.

Display and GGTT fingerprints matched. All 4,123 inspection mappings
closed with zero uncertainty and zero grants. Both SSD samples retained
running command and receive engines. Translation stayed off in both
samples and Wi-Fi was fenced. The return checkpoint and guards passed.
Ubuntu restarted with the one-shot clear. Home, recovery, Ubuntu loaders,
the trial payload and 561 prior non-index workspace files verified.
The workspace added only the three session logs and updated its index.
See `result.json`, `comparison.json` and `return.json` under
`hardware-macbookpro12-1/efi-borrow-12a1598f3`. No hardware ownership
or display write permissions follow from this result.

#### 2026-12-25 · Identify the source of missing firmware file IDs

From `9d14d177f`, after reviewing main `d9b8b9907`, Pro11,2 bringup
`2ed55d9b3` and open PRs, limit this change to the Pro12,1 EFI relay,
its diagnostic importer, decoder and tests. Compare the referenced
images' relative FilePath with the optional full loaded-image device
path. Distinguish absent data, path structure, bounds failures and
unambiguous firmware file IDs. Preserve legacy receipt decoding and
the boot-local provider graph. No raw paths, names, pointers or
driver invocations. Keep recovery, USB timing, SSD, graphics, Wi-Fi,
remapper and production behavior unchanged.

The photo-stop relay from `808064baa` emits provider report version 2.
Only loaded images referenced by graphics methods or recorded clients
are inspected. Each gets a separate status for the relative file path and
the [full path supplied at image load](https://uefi.org/specs/UEFI/2.10/09_Protocols_EFI_Loaded_Image.html).
The full-path lookup distinguishes a missing protocol from an installed
protocol with a null interface, compares its client list before and after
a null-agent GET_PROTOCOL and checks presence again. Controller and GOP
device path walks remain disabled, as indicated by `device_paths=0`.

Each path is limited to 64 nodes and 1,024 bytes including its terminator.
Only a single well-sized, nonzero firmware file ID with a complete path
can supply an ID for that source. A disagreement stops the survey. A
missing ID with a recorded reason is a useful observation and can be
saved normally. Neither an ID nor an Air reference match grants access
to the GPU or establishes a firmware version.

Host tests passed, including both Air reference IDs. The kernel validator
and host decoder agreed on all 648 status and ID combinations tested.
Legacy native and VM reports replayed unchanged. Both OVMF path sources
identified the same file on each of the three referenced VM images.
The graph matched the previous VM run. The VM controls covered missing
handoff and USB, a foreign device, a missing observer, injected client
drift, manual restart and the direct kernel halt. Rehearsal on a copy of
the prior diagnostic slot restored all three changed files after each
injected write failure. The dry run projected 33.14 MiB free on the ESP.

Release `dead1bef75231380` is staged locally and uninstalled in
`hardware-macbookpro12-1/efi-path-9d14d177f`. The launcher replaces only
the archived diagnostic slot `9a9ff8b93eca054d` and its one-shot menu.
Leave AC and USB `8adf57e0` attached. Run `sudo python3 -I launch.py --run`
there. Allow the automatic boot and return. If stopped, photograph the
whole display before manually restarting. After return run
`python3 -IB collect.py`, `python3 -IB verify-return.py` and
`python3 -IB compare-linux.py --after` in order. Compare image roles
across boots using the method and management relationships. Image
indices are local to each boot. On early refusal preserve any failed
collection and run `python3 -IB check-installed.py`.

#### 2026-12-25 · Native path results and marked node inspection

Release `dead1bef75231380` saved matching boot, session and exit
snapshots in `session-0006636ef5361b3c-00`. The decoded report matched
the preceding provider run after removing just the new path fields.
Every referenced image had a relative path with a high type bit and
no separately installed loaded-image path protocol. The v2 parser
returned `unpacked` at the first such bit. It cannot say whether that
bit belongs to the FV file node, a preceding node or the terminator.
It supplied no IDs to compare with the Air.

Display and GGTT fingerprints matched within and across these boots.
All 4,123 windows closed and no grants were issued. SSD engines stayed
running across both samples, translation was off and Wi-Fi was fenced.
All 27 PCI opens were released. The EFI-only address and the Ubuntu
and SrvrOS inventories were unchanged. Return guards passed. The
one-shot cleared and Ubuntu, Home, recovery, the installed trial,
564 prior non-index files and updated USB metadata verified. See
`hardware-macbookpro12-1/efi-path-9d14d177f/return.json`.

On `bd893e2ae` with main `d9b8b9907`, Pro11,2 `2ed55d9b3` and no
overlapping open PR, limit follow-up to path decoding in the Pro relay,
its diagnostic importer and host tests. Compare the
[GNU-EFI type mask](https://github.com/ncroxon/gnu-efi/blob/master/inc/efidevp.h)
and [aligned node layout](https://github.com/ncroxon/gnu-efi/blob/master/lib/dpath.c)
against bounded fixtures. Preserve the previous collector's limits
and separate the locations of high bits. Do not infer a particular
firmware implementation from the presence of a high bit. No changes
to controller path lookup, hardware access or normal desktop behavior.

The relay in `aca2524ed` uses provider version 3. Each source records
file, end and other type markers independently. The parser advances
by the declared length and accepts a fixed-size node at its normal size
or a marked aligned size with zero padding. It requires a complete
single-instance path with a unique, nonzero file ID for attribution.
A marked terminator alone does not establish a marked file node.
Keep checking the management links as well as any Air file ID match.

Host checks covered mixed and aligned fixtures, both Air references,
every truncation of the aligned example, nonzero padding, duplicate
IDs and conflicts. Kernel and host validation agreed on 2,048 cases
spanning versions 2 and 3, both sources, every status byte and presence
or absence of an ID. Both earlier native reports replayed unchanged.
OVMF supplied ordinary nodes with both paths agreeing for each image.
The normal VM, missing handoff, missing USB, exact-stage foreign refusal,
missing loader, simulated client change, manual restart and direct kernel
halt checks passed. The previous slot was restored in a local fixture
after each of three injected write failures. The dry run projected
33.14 MiB free on the ESP. Marked layouts still need physical evidence.

Release `d3e0b7da884dba32` is staged locally and uninstalled in
`hardware-macbookpro12-1/efi-markers-bd893e2ae`. With USB and AC
connected, run `sudo python3 -I launch.py --run` from that directory.
Allow automatic selection and return. Photograph the entire display
if stopped and restart manually. After return run `python3 -IB collect.py`,
`python3 -IB verify-return.py` and `python3 -IB compare-linux.py --after`
in order. Preserve any failed collection and check recovery with
`python3 -IB check-installed.py`. Compare each output and managing
driver by role against the preceding session.

#### 2026-12-25 · Pro graphics provider IDs recovered

Native release `d3e0b7da884dba32` from `aca2524ed` completed session
`0006636f7d870774-00`. All five relative paths carried bit 7 **only on
the end node**. Each had one valid firmware file node. No referenced
image exposed the separate loaded-image device path protocol. The v2
parser had discarded the file ID when it encountered the terminator.
Boot, session and exit all yielded the same five IDs. After excluding
path metadata the decoded survey matched `dead1bef75231380` exactly.

| Observed role | Firmware file label | File ID |
| --- | --- | --- |
| Console GOP methods | ConSplitterDxe | `408edcec-cf6d-477c-a5a8-b4844e3de281` |
| Non-console GOP methods | CoreEG2 | `4ddeafa4-f480-4b9d-889b-1e3ae6605bd6` |
| BY_DRIVER client of the non-console GOP | GopConsole | `7ed59fc2-3395-5dd2-a31c-1ef2f098e166` |
| PCI I/O driver at 00:02.0 | Broadwell EG2 | `0cb4e51b-a3ca-4afe-b5b6-cb387ed1aee3` |
| PCI I/O driver at 00:1b.0 | AppleHDA | `201a92e1-2d0f-48e9-a3ab-93e1695a92f2` |

The two EG2 IDs match the constants in the
[Air handoff](../../boot/air-handoff/main.zig). Other labels come from
[EDK II's console splitter](https://github.com/tianocore/edk2/blob/master/MdeModulePkg/Universal/Console/ConSplitterDxe/ConSplitterDxe.inf)
and the [UEFITool GUID database](https://github.com/LongSoft/UEFITool/blob/984316690e029bcfbfbcd0daa50b85989f73e0e4/common/guids.csv).
The role assignments come from the method ranges and client records
in this boot. File IDs do not establish binary equivalence. Each GOP's
three methods resolved to one image. Both GOPs exposed the same
inherited framebuffer. The Pro recorded no BY_DRIVER client for
display audio at 00:03.0.

The private EG2 client relationship and active child selection remain
unverified on this Pro. This profile omitted both checks. The
[Air7,2 record](macbookair7-2-current.md) describes a direct CoreEG2
driver open and a unique child path matching the active output. Next
compare the private protocol's open records on the GPU with the CoreEG2
method provider, then correlate the non-console output with ConOut and
a unique EG2 child. Recheck the selection within one boot. Do not
assume the Air's child count, ordering, path or GPU permissions.

Display and GGTT fingerprints matched before and after the EFI handoff
and across both trials. All 4,123 windows closed with zero grants.
All 27 PCI opens were released. Ubuntu and SrvrOS agreed on 26 devices.
The only additional EFI address was still 00:16.1 with a successful
all-ones ID read. Both SSD samples retained running command and receive
engines, translation stayed off and Wi-Fi remained fenced. The return
guards passed, Ubuntu came back with no selection pending and Home,
recovery, the Ubuntu loaders, the installed trial, the updated index and
567 prior non-index USB files verified.

The local evidence directory is
`hardware-macbookpro12-1/efi-markers-bd893e2ae`. See `return.json`,
`comparison.json` and `provider-roles.json`. Run
`python3 -IB compare-providers.py` there to repeat the role comparison.

#### 2026-12-25 · Private graphics clients and active panel branch

From `8496ff763`, after reviewing main `dfe22e520`, Pro11,2
`2ed55d9b3` and open PRs, restrict work to the Pro observer,
diagnostic import and evidence checks. Compare the GPU's private EG2
client with the actual CoreEG2 method image and match the active
non-console GOP to ConOut and a single EG2 child. Repeat observations
without assuming child order or Air topology. No invocation of Apple
methods, binding changes, hardware writes, new ownership grants,
production scheduling or device timing changes. Keep Ubuntu, Home
and recovery available and retain the photo stop on failure.

#### 2026-12-25 · CoreEG2 and panel trial preparation

Diagnostic commit `2996d19c5` builds release `f2dc3892a15e3f4d`.
The observer checks the Broadwell PCI client and CoreEG2 output
provider IDs from the preceding boot. On the GPU handle it reads the
open records for `53cfeb0d-9b9e-4d0a-90b6-024a79906a58`. The sole
BY_DRIVER client must have a matching DriverBinding handle and name
the same loaded image as all three non-console GOP methods. The
observer never obtains the private interface or calls Apple methods.

The active output must match one complete ConOut instance. Exactly
one EG2 child path must lie strictly between the GPU and this output.
Both passes must agree on client records, handles, paths, selection
and the observed backlight and connector protocol flags. The report
includes whether the child agent is the same as the driver. Child
indices are local to the boot. Interface presence alone cannot identify
a connector's driver. This check grants no control of the device and
provides no exclusion after EFI exit.

Host tests rejected incorrect binding handles and images, competing
drivers, ambiguous paths and late changes. Prior reports still
decoded and 21 mutated records failed validation. OVMF used a
synthetic two-child topology. Both passes selected the second child
and second ConOut instance with zero grants. The three USB reports
agreed. Only the physical trial can establish the Pro's actual route.

The first recovery rehearsal was interrupted. A fresh VM run confirmed
the exact staged observer refused a foreign GPU, a missing observer
stayed stopped and injected GOP drift left a photographable error.
Each failure cleared the one-shot. A manual VM restart reached the
default loader. The staged kernel also halted on direct entry. A local
slot copy passed install, restoration and three injected write failures,
and rejected an extra file. The dry run projected 33.08 MiB free on the
EFI partition.

The trial is staged locally, uninstalled, in
`hardware-macbookpro12-1/efi-panel-2dd39b6a8`. With AC and USB
attached, lid open and only the internal display connected, run
`sudo python3 -I launch.py --run` there. Allow GOP TRACE to run
automatically. Photograph any stopped screen before restarting
manually. On success let the machine return to Ubuntu automatically.

After return run `python3 -IB collect.py`, `python3 -IB verify-return.py`
and `python3 -IB compare-linux.py --after` in order. Preserve any
incomplete collection and check the installed state with
`python3 -IB check-installed.py`. Review the private driver, selected
child and interface flags alongside the previous provider roles.

#### 2026-12-25 · CoreEG2 client and active panel verified on the Pro

Release `f2dc3892a15e3f4d` from `2996d19c5` completed session
`00066370066171b2-00`. The three native logs agree. Removing only
the new EG2 and panel observations gives the same decoded provider
survey as `d3e0b7da884dba32`, including all five firmware file IDs.

Broadwell EG2 managed PCI I/O at 00:02.0. Of eight private EG2 open
records, exactly one was BY_DRIVER and six were BY_CHILD_CONTROLLER.
None was exclusive. The driver's binding referenced the same loaded
CoreEG2 image as all three methods of non-console GOP 2. GopConsole
remained the driver client of that GOP.

Both passes selected the first of six children in this boot's record
order. Its three-node path extended the two-node GPU path and uniquely
prefixed the four-node output matching the sole ConOut instance. The
child advertised the connector and backlight protocols. The selected
child record's agent handle **differed** from the private driver's
binding handle. Different handles can refer to one image. This survey
did not resolve the child agent's image or inspect connector clients.
No handle index should be reused in a later boot.

After return Ubuntu reported only eDP-1 connected and enabled, at
00:02.0 with ACPI path `IGPU.DD1F` and first listed mode 2560×1600.
Ubuntu's 76-byte ConOut contained the ACPI root, PCI 2.0 and two
vendor messaging nodes. Its FNV-1a 64-bit hash including the end node
was `a9167657801a6afb`, matching the [Air7,2 record](macbookair7-2-current.md).
The EFI survey compared its own paths directly. It exported counts
and match results only, so the hash comparison is between Ubuntu
observations. These results establish the pre-exit route. They grant
no authority to detach drivers, change mappings or flip buffers.

Display and GGTT fingerprints matched across both boots and on both
sides of the handoff. All 4,123 inspection windows closed, 27 PCI
opens were released and grants stayed zero. The two SSD samples
retained running engines, VT-d translation remained off and Wi-Fi
stayed fenced. The 26-device Ubuntu and kernel inventories agreed.
EFI alone still reported 00:16.1 with an all-ones ID. The return guards
passed, the one-shot cleared, Ubuntu, Home and recovery verified and
all 570 prior non-index USB files matched.

Evidence is in `hardware-macbookpro12-1/efi-panel-2dd39b6a8`.
Replay `python3 -IB compare-panel.py` against `panel-comparison.json`.
Next resolve the selected child agent and the connector's BY_DRIVER
client independently by binding and loaded image. Use existing open
records only, keeping the panel and all drivers attached.

#### 2026-12-25 · Active connector client scope

From `3b74e8eb7` after checking main `df3c86d9c`, companion pins and
open PRs, extend the Pro diagnostic only. Resolve the agent on the
selected EG2 child and the driver using its connector protocol against
the loaded images and the established CoreEG2 binding. Compare handles
and image identities separately on two passes. Reject drift and ambiguous
ownership, retain the photo stop, USB logs and Ubuntu recovery. No
private interface calls, controller changes, device writes, scheduler
changes or new hardware permissions.

#### 2026-12-25 · Active connector observation rehearsal

Diagnostic commit `19e04d1b8` builds release `31e3c0c28f2d1ae3`.
The v5 report repeats the v4 selection in this boot, then reads the
open records of connector protocol `cf611019-a212-4075-83a7-39f7364dea6b`
on the matched EG2 child. It requires a sole non-exclusive BY_DRIVER
open and checks that the binding handle refers back to the agent. For
the EG2 child record it accepts either a verified binding or an agent
that directly names a loaded image when no binding is present. Both
image handles must occur in the loaded-image census. A new referenced
image triggers another file ID survey with prior identities checked.
No connector interface is opened. No driver methods are invoked.

Use the connector report with the EG2 record from the same boot.

| Evidence | Interpretation |
| --- | --- |
| `driver_image` and `child_image` | Compare each to `eg2.core` and `eg2.gpu` to distinguish the loaded instances. File IDs alone cannot do this. |
| `same_private` and `same_child` | Compare the connector driver handle with the private driver handle and the selected child agent respectively. |
| `eg2.same_agent` | Compares the private driver and the selected child agent. |
| `child_binding` | The child agent resolved via Driver Binding when set, or directly via the image census when clear. |
| `output_child` and `output_same_agent` | A connector child record names the active GOP handle, and that record names the connector driver as its agent, respectively. |

The EFI service doubles covered distinct bindings for one image, an
alternate loaded image and a direct image agent. Invalid bindings,
unloaded images, competing or exclusive opens and second-pass changes
were rejected. The synthetic OVMF case used two bindings in one image,
with the child agent also managing the connector. Both passes and all
three USB reports agreed. Missing handoff and missing USB controls
refused completion. The VM has no Apple firmware. The Pro's actual
connector driver and its relationship to CoreEG2 remain unverified.

The kernel validator and decoder agreed with an independent model
on 1,600 combinations of handles, images and output relationships.
Earlier reports replayed unchanged and all 51 mutated log cases failed
validation. The exact staged VM stopped on foreign hardware and reached
the default loader after a manual restart. Missing EFI and injected GOP
drift also held for a photo. Each cleared the one-shot. Direct kernel
entry halted. A local installation copy passed rollback with three
injected write failures and refused an unexpected file. The dry run
projected 33.07 MiB free on the EFI partition.

The uninstalled trial and checkpoint are in
`hardware-macbookpro12-1/efi-connector-3b74e8eb7`. With AC and USB
connected, lid open and only the internal panel attached, run
`sudo python3 -I launch.py --run` there. Allow GOP TRACE to proceed.
Photograph any stopped screen before a manual restart. Success should
return to Ubuntu automatically. Home and recovery stay in their slots.

From the same directory after return, run `python3 -IB collect.py`,
`python3 -IB verify-return.py`, `python3 -IB compare-linux.py --after`
and `python3 -IB compare-connector.py` in sequence. Preserve incomplete
collections and run `python3 -IB check-installed.py` for recovery checks.
No observation here authorizes driver detachment or graphics writes.

#### 2026-12-25 · Active panel connector resolved on the Pro

Native release `31e3c0c28f2d1ae3` from `19e04d1b8` completed session
`000663709a51cfb0-00`. Both EFI passes agreed. Boot, session and exit
decoded identically. Excluding the connector record, the entire survey
matched the previous Pro release `f2dc3892a15e3f4d`.

| Observed role | Loaded image in this boot | Evidence |
| --- | --- | --- |
| GPU PCI driver at 00:02.0 | 4 · Broadwell EG2 | PCI I/O BY_DRIVER |
| Agent for the selected EG2 child | 4 · Broadwell EG2 | Child record resolved through Driver Binding |
| Private EG2 driver on the GPU | 2 · CoreEG2 | Same loaded image as the three methods of GOP 2 |
| Driver on the selected child's connector | 2 · CoreEG2 | Distinct binding from the private EG2 driver |
| Agent for the active GOP under the connector | 2 · CoreEG2 | Same handle as the connector driver |
| Driver client of GOP 2 | 3 · GopConsole | GOP BY_DRIVER |

The connector had three open records, one driver and one child. That
child was the active non-console GOP. The private driver, selected EG2
child agent and connector driver used three distinct handles. The two
CoreEG2 bindings resolved to the same loaded instance. The selected
child agent and the GPU PCI manager shared a loaded image. This report
does not compare the latter two binding handles directly.

All 4,123 inspection mappings closed, all 27 PCI opens were released
and grants stayed at zero. Display and GGTT fingerprints matched across
the handoff and the previous trial. Both SSD samples retained running
command and receive engines, VT-d translation stayed off and Wi-Fi
remained fenced. Ubuntu and the kernel agreed on 26 PCI devices.
The only EFI-only address was again 00:16.1 with an all-ones ID.
The USB return guards passed, all 573 prior non-index files matched,
the one-shot cleared and Ubuntu, Home and recovery verified.

The evidence directory is
`hardware-macbookpro12-1/efi-connector-3b74e8eb7`. Replay with
`python3 -IB compare-connector.py`. See `connector-comparison.json`,
`return.json` and `comparison.json`.

The result establishes the pre-exit driver relationships only. The
[Air7,2 firmware review](macbookair7-2-current.md) describes multiple
CoreEG2 bindings and a conditional Broadwell panel callback at EFI exit.
Check the Pro's own firmware evidence for exit callbacks and teardown
scope before considering a takeover. A separate binding alone cannot
prove independent shutdown, continuous exclusion or GPU completion.
Keep the inherited display attached and native mapping writes blocked.

#### 2026-12-25 · Pro graphics firmware exit review scope

Starting from `9105d8936`, checked main `df3c86d9c`, Pro11,2
`2ed55d9b3`, pins and open PRs. Inspect only the two local graphics
firmware files identified in session `000663709a51cfb0-00`. Determine
what the bindings can stop and whether firmware declares exit callbacks.
Keep raw firmware outside the repository. Separate static findings from
runtime evidence. No callback execution, driver disconnect, hardware
writes or change to the boot selection.

#### 2026-12-25 · What the EFI exit evidence covers

The same register and GGTT fingerprints were present in releases
`dead1bef75231380`, `d3e0b7da884dba32`, `f2dc3892a15e3f4d` and
`31e3c0c28f2d1ae3`. All twelve archived log files matched their receipts.
The [observer](../../boot/pro121-handoff/observer.zig) captures graphics
state before starting the child loader. Its exit notification checks the
CPU sample and publishes that earlier observation and a timestamp. The
[kernel reader](../../kernel/diagnostics/pro121_efi_snapshot.c) checks
the hardware again after exit. These samples cannot identify transient
panel operations or establish the order of another driver's callbacks.

For the local static review, check both legacy event type `0x201` and
the two exit event group GUIDs described in
[UEFI Boot Services](https://uefi.org/specs/UEFI/2.10_A/07_Services_Boot_Services.html).
Trace the binding Stop methods independently of event registration.
Use the [UEFI driver model](https://uefi.org/specs/UEFI/2.10_A/11_Protocols_UEFI_Driver_Model.html)
to distinguish a child list from a whole-controller request. Do not
invoke either path. The presence of registration code alone cannot
establish that a notification ran on this Pro.

Local review directory `hardware-macbookpro12-1/efi-exit-9105d8936`
contains `exit-history.py` and `exit-history.json`. The extractor and
static index were tested on local OVMF images. The test distinguished
a VirtioBlk exit notification from an unrelated method at the same
table offset and found five console splitter binding candidates.
The Pro exposes its 8 MiB BIOS NOR via root-only `/dev/mtd0ro`. Run
`python3 -I capture.py` as the desktop user in that directory. Only
the read command uses sudo. Keep the full image in temporary memory
and retain just the two selected graphics drivers locally. Review
the images and their receipt before drawing Pro-specific conclusions.

The captured images contain a conditional registration and distinct Stop
routines. Extend only the Pro observer and diagnostic import to sample
those images before loader entry. Require identity, EFI memory coverage
and code hashes. Read fixed fields only. Never follow an event pointer,
signal an event or change the existing exit callback. Retain the photo
stop and the verified USB and Ubuntu return on success.

#### 2026-12-25 · Pro firmware shutdown paths, BIOS 186.0.0.0.0

Read the two graphics files from this Pro's BIOS dated 2019-06-14,
matching the native connector session's file IDs. The local extraction
receipt, `firmware-proof.json`, and `proof.py` in
`hardware-macbookpro12-1/efi-exit-9105d8936` bind the analysis to those
files. The review used PE section and relocation data, Capstone and
GNU objdump. Offsets below are relative to the loaded image base.
Neither driver was executed during the review.

| Image | PE bytes | SHA-256 of extracted PE |
| --- | ---: | --- |
| CoreEG2 | 47,204 | `642d2fd1e1e8be21a94a12c8243e08b4d21d7c9a1d7a6574f64625b4d4e4e8f2` |
| Broadwell EG2 | 56,196 | `fb16583db02ca34457ab90b0b9d53c901ee33e19cc4beb3f14b29dafd5b88c0a` |

CoreEG2 installs three bindings from `0xb480`, `0xb4b0` and `0xb4e0`.
Their Stop routines use the controller argument without consulting
the child count or list. These entry points differ from those recorded
for the Air.

| Binding | Stop | Observed teardown path |
| --- | --- | --- |
| Private EG2 | `0x4a80` | Looks up the controller and transfers to `0x11f1`. Closes the private protocol, walks two lists via `0x1bf8` and `0x27e6`, then frees controller state. |
| Connector | `0x49d1` | Transfers to `0x1b0f`. Closes the connector, walks associated output records via `0x3b19`, closes child relationships and releases their state. |
| Third binding | `0x4877` | Transfers to `0x26c9`. Its conditional path calls `0x52ac`, which attempts to uninstall GOP and a companion protocol. |

Broadwell EG2 constructs its binding at `0xd8e8`. Stop at `0x1774`
branches on the child count. The nonzero path walks driver-owned lists
at `0x2c5f` and `0x21e3` without selecting the caller's child handles.
The latter can uninstall connector and backlight interfaces. The zero
path attempts to uninstall private EG2 and release the controller.
Neither image provides a verified way to detach just the desired client
while preserving the inherited display. Do not call these methods.

Broadwell EG2 caches the value published as `AAPL,ig-platform-id`
at `0xd928`. The lookup at `0x13ab` selects a profile. The panel path
checks profile byte `+0x19` and other conditions. Byte `+0x64` gates
the call to `0x8f47`. Of the four table IDs with high word `0x162b`,
only `0x162b0002` has both bytes set. PCI device ID alone cannot select
a row. The default profile has the second byte clear.

At `0x90be` Broadwell EG2 calls CreateEvent with type `0x201`, callback
`0x8eb5`, and event storage at `0xd980`. A separate protocol notification
for `0dfd015e-a1bb-4e63-8372-89bd526de956` targets `0x8ead`, which
sets byte `0xd979` to ten. When that byte is ten the exit handler skips
the panel sequence. Otherwise it calls `0x4c9c` four times for addresses
`0x4e0`, `0x4f1`, `0x4e0` and `0x4f4`. That helper constructs native
AUX writes and calls the transfer routine at `0x4a0d`. The review found
no corresponding direct exit registration in CoreEG2. Neither driver
contained either standard exit group GUID. This search cannot exclude
indirect registrations or callbacks in other firmware components.

The Pro v6 diagnostic checks the two loaded providers against the
observed bindings, their EFI memory coverage and their relocation-free
code section hashes. It compares both CoreEG2 Stop targets, their
binding handles and the Broadwell Stop target with the reviewed layout.
Two samples of the platform, table flags, event slot and suppression
byte must agree. An opaque event value stays local and is never
dereferenced. Only its presence is logged. The observation precedes
child loader entry. Later suppression changes, callback delivery and
actual AUX writes remain unobserved. No part of this grants ownership.

#### 2026-12-25 · Graphics exit profile rehearsal

Release `5c172fe84c007cd5` from `ef4b535b0` is the read-only Pro exit
profile trial. The local reader test used the extracted code as data
and supplied synthetic map, binding and global values. It checked all
five reviewed platform choices with the event slot empty or populated
and the suppression byte clear or set. Replacing the event value
between passes and altering either code image were rejected. The
kernel and decoder tests passed. A replay of the prior native logs
with simulated exit fields accepted 60 consistent combinations and
rejected 180 contradictory ones.

The synthetic VM selected `0x162b0002` and reported both profile gates
set, a populated event slot and no suppression. All three USB records
agreed and matched the previous VM survey after dropping the new
profile. The fixture does not establish the native platform ID.
Missing handoff and USB controls refused completion. Decoder replay
preserved earlier captures and rejected 72 mutations.

The staged GRUB and EFI path held on a foreign machine, missing
observer and injected open count drift. Each case cleared the one-shot
selection. Manual restart took the default route after EFI rejection.
The direct kernel failure test halted with interrupts disabled. A
local copy of the trial slot recovered from three injected write
failures and refused an unexpected file. The Ubuntu dry run verified
the current inventory, desktop, recovery and USB baseline. Minimum
projected EFI space was 32.94 MiB with the 32 MiB reserve enforced.
The physical trial has yet to run.

From the workspace, use the built-in panel with lid open, AC and USB
attached. The installer replaces the previous diagnostic slot and
requests one boot. Leave GOP TRACE to run. Photograph a stopped
screen before restarting manually. Only a successful survey, verified
log save, unmount and hardware checks should trigger automatic return.

```bash
cd hardware-macbookpro12-1/efi-exit-9105d8936
sudo python3 -I launch.py --run
```

After Ubuntu returns, run these checks in the trial directory in order.
If collection fails, preserve the evidence and inspect the installed
slot with `python3 -IB check-installed.py` before another attempt.

```bash
python3 -IB collect.py &&
python3 -IB verify-return.py &&
python3 -IB compare-linux.py --after &&
python3 -IB compare-connector.py
```

#### 2026-12-25 · Native graphics exit profile verified before loader entry

Release `5c172fe84c007cd5` from `ef4b535b0` returned to Ubuntu.
Session `000663712fa129ea-00` supplied three consistent native logs.
Both loaded code sections and all three checked Stop targets matched
the reviewed Pro images. Both pre-loader samples reported platform
`0x162b0002`, panel and AUX gates set, event slot populated and the
suppression condition false. Treat the Broadwell panel callback as a
possible writer through EFI exit. This observation cannot establish
that the event was delivered, that suppression stayed clear through
exit or that any AUX transfer occurred.

The provider survey otherwise matched `31e3c0c28f2d1ae3`. The observer
released all 27 checked handles and balanced 4,123 mappings with 4,123
unmaps. The kernel's 26 PCI devices matched Ubuntu. EFI alone still
reported `00:16.1` with all-ones configuration values. All 15 archived
logs across five boots matched their receipts and showed the same
display register and GGTT fingerprints at both endpoints. Transient
activity remains outside this measurement.

The USB checkpoint and guards passed. All 576 prior files outside the
metadata index were preserved. The installed diagnostic, Ubuntu loaders,
standard desktop `67797f99737744c2` and recovery `f9cbab44a38847a8`
verified and the one-shot selection cleared. Both AHCI samples showed
the inherited command list and receive engine running. VT-d translation
stayed disabled in both samples and Wi-Fi stayed fenced. No ownership
was granted. Local evidence includes `return.json`,
`connector-comparison.json` and `exit-history-return.json` in
`hardware-macbookpro12-1/efi-exit-9105d8936`.

Next, check which Pro firmware components publish or consume the Apple
notification and whether a separate platform callback can change GPU
controls at exit, as seen in the [Air7,2 review](macbookair7-2-current.md).
Keep the display attached. Do not signal the notification, disconnect
a driver or infer permission for native GPU writes from these samples.

#### 2026-12-25 · Platform notification review scope

At `eeee34c81` with main `df3c86d9c`, checked the active Air and
Pro11,2 work and open PRs. Scope is the Pro12,1 diagnostic only.
Trace the Apple notification through local firmware images and compare
the platform driver's candidate PCI access with this machine's MCFG.
The existing observer and kernel both require Command 7, but the
display hashes omit render forcewake request and acknowledgement.
Qualify a read-only comparison in the GRUB relay and its matching
diagnostic kernel. Keep the ordinary loader, desktop, USB, SSD and
Wi-Fi policy unchanged. Never publish the notification or access
driver storage in the exit callback.

#### 2026-12-25 · Separating the Apple notification from GPU wake activity

The Pro's checksummed MCFG from `captures/20261214-195441/acpi`
describes segment zero, buses 0 through 155, ECAM base `0xe0000000`.
This places the PCI Command field for `00:02.0` at `0xe0010004`.
Session `000663712fa129ea-00` observed Command 7. Setting bits 1 and 2
again would be invisible to a before and after comparison.

The [Air7,2 record](macbookair7-2-current.md) identifies a conditional
install and immediate uninstall of the Apple protocol. A
[protocol notification](https://uefi.org/specs/UEFI/2.10_A/07_Services_Boot_Services.html)
can be triggered at installation. Looking for a surviving handle at
the next snapshot cannot rule this out. The Air also has a separate
platform consumer. That discovery alone cannot identify one on the Pro.

Rechecking the Pro Broadwell image with Capstone and objdump confirmed
the byte store and return at `0x8ead` and `0x8eb4`. The notification
handler itself does not program PCI Command or forcewake. Elsewhere
the driver's helper at `0x3b5a` forms a masked wake request and writes
BAR 0 offset `0xa188`. It samples `0x130044`. These offsets match the
[i915 register definitions](https://github.com/torvalds/linux/blob/master/drivers/gpu/drm/i915/gt/intel_gt_regs.h).
Its register reader at `0x3c99` brackets reads at offsets up to
`0x3ffff` with that helper. The panel AUX base `0x64010` exceeds this
threshold. The reader's existence does not prove a wake on the panel
path. The SrvrOS observer uses the EFI PCI I/O protocol directly.

The v7 relay samples PCI Command around a pair of request and
acknowledgement reads twice after the final graphics surveys. It
publishes saved scalars only. The matching kernel repeats the samples
after device identification and DMA fencing, before the kernel mapping
survey. The four extra read-only, uncached windows bring the native
total to 4,127. Check each endpoint for stability independently. Retain
the entire request DWORD because the upper mask is distinct from the
low requester bits. A change across the loader is a valid observation.
Equality cannot exclude a temporary write, identify a callback or grant
ownership. Neither endpoint requests a wake or accesses an event object.

In the extracted Broadwell image, the two registrations use different
storage. The call at `0x90be` supplies the exit event slot at `0xd980`.
The following call at `0x90d7` passes the Apple GUID and handler to
`0x4dd`. That helper creates a separate notify event and passes it to
RegisterProtocolNotify at `0x513`. It uses stack slots for the event and
registration key and returns zero without checking either service
status. The only two direct RIP-relative references to `0xd979` found
in this image were the handler's store and the exit routine's comparison.
An occupied exit slot and clear suppression flag cannot prove successful
notification registration or absence of a prior protocol installation.

The paired VM test deliberately changed the raw request from `0x10000`
to `0x10001` and ACK from zero to one. Command stayed at 7. The three
USB records agreed, the default boot returned and missing record and
workspace controls refused completion. These are simulated values.
The native reader ran against RAM with 17 cases in each build, 4,123
windows for the original and 4,127 for the wake diagnostic. The
ordinary reader refused both offsets. Host replay of the v6 Pro log
layout with synthetic wake fields accepted 36 combinations and rejected
396 invalid reads or mapping counts. No physical v7 result yet.

Local working directory is `hardware-macbookpro12-1/efi-platform-eeee34c81`.
The earlier extraction retained only CoreEG2 and Broadwell EG2.
`capture.py` reads the same BIOS through the read-only MTD node, scans
unpacked PE and TE sections for the exact Apple notification GUID and
retains only matching images locally. Verify the Broadwell control,
then run `preflight.py` and `trace.py`. Trace each call site before
classifying a publisher, consumer or separate exit writer. A GUID match
by itself cannot establish any of those roles. Indirect references or
code outside the scanned sections may escape this search.

#### 2026-12-25 · Wake comparison staged locally

Release `68d7737766c88522` at `016a46ee1` passed the relay VM,
including the simulated wake transition, driver and handle checks,
USB verification and default return. The exact staged GRUB trial held
on foreign hardware, a missing observer and an injected open count
change. The one-shot cleared and manual restart selected the default.
Direct kernel rejection halted with interrupts disabled. Local slot
tests restored the prior release after three injected write failures
and refused an unexpected file. The installer dry run verified the
desktop, recovery, USB and PCI inventory. Projected minimum EFI space
was 32.94 MiB. No physical trial was installed or armed.

The separate platform driver's identity and behavior are still open.
Finish the local firmware capture and review before the next reboot.
The run directory contains `checkpoint.json` and the unarmed launcher.
On a later physical return, run `collect.py`, `verify-return.py`,
`compare-linux.py --after` and `compare-connector.py` with
`python3 -IB` in that order. Preserve any stopped screen for a photo.

#### 2026-12-25 · Pro notification publisher and additional GPU writer

On this Pro, 7 of 262 extracted PE or TE sections contained the Apple
notification GUID. The Broadwell PE matched the earlier physical
capture exactly. Local `efi-platform-eeee34c81/platform-proof.py` checks
104 instruction sites with Capstone and GNU objdump and binds them
to the captured images. No code from the capture was executed.

| Firmware file GUID | Static evidence in the Pro image |
| --- | --- |
| `2eced69b-2793-4388-ba3c-823040ebccd2` | Compares a supplied string with `Apple Inc.` at `0x5b0` and checks a one-time flag. The selected path passes the GUID to `0x373`, which attempts InstallProtocolInterface and immediately UninstallProtocolInterface with a null interface. |
| `de23acee-cf55-4fb6-aa77-984ab53de811` | Platform notification targets `0xa806`. Also contains separate exit event creation sites. |
| `0cb4e51b-a3ca-4afe-b5b6-cb387ed1aee3` | Verified Broadwell image. Notification targets `0x8ead`. |
| `77402340-a443-4b7e-9456-9589ffd5d7ba` | Another graphics image with a similar byte setter at `0x7b6f`. |
| `201a92e1-2d0f-48e9-a3ab-93e1695a92f2` | Two notification sites for handlers `0x631e` and `0x6d1a`. Prior EFI survey tied this file ID to the PCI manager at 00:1b.0. |
| `1c41d73f-0eb4-4f5c-922c-1956e7218459` | Registers a byte setter at `0x9e3` and a separate exit handler at `0x9af`. |
| `f7731b4c-58a2-4df4-8980-5645d39ece58` | Notification targets `0x2562`, which branches to a protocol lookup and conditional indirect call. |

The platform notification sets byte `0x11d52` to ten. A nonzero
cached base at `0x11e08` enables calls to `0x6760` and `0x9dd3`.
The latter ORs 6 into the byte at `0xe0010004` and calls `0x9d17`
to assert wake. That helper stores `0x10000` OR the desired bit to
base plus `0xa188` and polls `0x130044`. The path saves and clears
`0xa090`. The Broadwell branch includes writes at `0x907c`, `0x1229c`
and `0x320f0`, then restores `0xa090` and requests wake release.
A base initialization path masks the low PCI BAR at `0x68b4`.

The notification also transfers to `0xa380`. Firmware separately
passes this same routine to CreateEvent at `0x3a87` for EFI exit.
The routine checks a one-time guard at `0xd751`. With a cached base,
`0x6760` can assert and release wake and set byte `0x11df0`. The
later pair of calls at `0xa401` and `0xa408` depends on that byte
still being clear. Therefore the presence of those two calls alone
does not prove they ran. The routine also contains PCI Command stores
of 6 at `0xe0018004` (display audio) and, on the path without the
Apple marker, 3 at `0xe00fb004` (SMBus). Other exit event sites pass
`0xa672` and conditionally `0x35b5`. The first two registrations
reuse the same event output slot at `0x11d58`. Its contents cannot
identify a specific event. No delivery order, successful service
return or callback execution is inferred.

At `e75e04850`, extend the Pro-only relay and paired diagnostic to
identify the platform driver in the same boot as the wake readings.
Retain the earlier uninstalled v7 rehearsal separately. Do not follow
the cached base, signal events or read firmware image memory at exit.

#### 2026-12-25 · Pro-only platform identification in the paired trial

The v8 relay uses the existing loaded-image census. For this diagnostic
only it examines a relative file path for a PE-sized or page-rounded
candidate (`0x11ec0` or `0x12000`). A unique platform FV file ID,
disjoint image range, stable handle, size and path, and boot-services
memory coverage are required before sampling the platform image.
The two passes independently check the SHA-256 of relocation-free
code at `[0x240, 0xcb20)` against
`d2f55df78780dff11405febabd71b6cf997c228d0b475104a0c14f717d8aa64b`.
Changes to a sampled field, including a change between two nonzero
event values, refuse the observation. The cached GPU base and event
are opaque values. Neither is dereferenced or exported.

| Platform field | Interpretation before child loader entry |
| --- | --- |
| `matched` | One verified image. Zero with all other fields zero records no qualified relative-path match. Other loading paths may exist. |
| `marker` | Byte at `0x11d52` equals ten. The Broadwell suppression byte is a separate observation. |
| `guarded` | One-time guard at `0xd751`. The shared routine has multiple possible callers. |
| `gate` | Current byte at `0x11df0`. Other code can change it before a conditional wake. |
| `bar` | Zero for an empty cached base, one for the known BAR and two for another nonzero value. |
| `slot` | Shared event slot populated. No specific callback identified. |
| `passes` | Two consistent samples for a verified image, zero without a match. |

Only the saved fields are copied during the EFI exit notification.
The kernel records the live wake endpoint alongside the pre-loader sample
through the same guarded path as v7. The remaining ambiguity includes
changes between samples and the identity of any writer. Preserve the
inherited display. GPU reset, retirement, GGTT stores, page flipping
and VT-d activation remain blocked. The diagnostic does not change
PSR, USB timing, SSD ownership or the BCM43602 fence.

#### 2026-12-25 · Combined platform and wake trial ready for physical observation

Release `978769398aff11f4` from `6a48bc875` supersedes the uninstalled
v7 candidate for this test. Use the local directory
`hardware-macbookpro12-1/efi-platform-live-e75e04850`. The physical
diagnostic slot remains at the verified `5c172fe84c007cd5` until
the launcher is run. Ubuntu remains the default.

The host fixture used the extracted platform image as data with a
synthetic EFI memory map and mutable fields. It checked 48 states,
event drift, damaged code, bad size and alignment. Replaying the
archived native layout accepted the 48 simulated states and one
no-match report and rejected 335 inconsistent records. The relay VM
recorded the synthetic platform and changed wake values consistently
in all three USB logs. Missing-record and USB controls refused
completion. The exact-stage VM held on EFI refusal, a missing image
and a client count change. It cleared the one-shot and verified
default recovery after manual restart. Direct kernel refusal halted.
Local install rollback passed three injected write failures. The
Ubuntu dry run projected 32.93 MiB minimum free EFI space.

With AC, USB and the built-in display, start the one-shot from that
directory with `sudo python3 -I launch.py --run`. Allow GOP TRACE
to run. On a stop, photograph the full screen before restarting.
Success saves and unmounts the USB workspace and returns automatically.

After Ubuntu returns, run the matching checks in order in that directory.

```bash
python3 -IB collect.py &&
python3 -IB verify-return.py &&
python3 -IB compare-linux.py --after &&
python3 -IB compare-connector.py
```

Preserve incomplete results. Use `python3 -IB check-installed.py` to
verify the installed slot separately if no matching session appears.

#### 2026-12-25 · Native platform driver matched across the wake trial

Release `978769398aff11f4` at `6a48bc875` returned to Ubuntu.
Session `0006637913927c58-00` supplied three consistent physical logs.
The platform FV identity and loaded code matched the reviewed Pro
image. Both pre-loader samples found the known GPU BAR cached and the
shared event slot populated. The Apple marker, one-time guard and
wake gate were all clear. The independent Broadwell profile remained
`0x162b0002` with both gates set, its event slot populated and
suppression clear. These values leave the conditional firmware paths
possible. The event slot cannot identify either registration.

| Readback | EFI before loader | Early kernel after fencing |
| --- | --- | --- |
| GPU PCI Command | `0x0007` | `0x0007` |
| Raw forcewake request | `0x00010000` | `0x00010000` |
| Acknowledgement | `0x00000000` | `0x00000000` |
| Stable samples | 2 | 2 |

The request's low 16 bits were clear in both samples at each endpoint.
A request followed by release, or a repeated store of the same Command
bits, can leave these values unchanged. No callback execution or
continuous exclusion was established. The six boots now archived
have matching display and GGTT fingerprints at the two endpoints in
all 18 logs. Only this boot measured the paired wake fields.

All 27 checked EFI handles were released. All 4,127 kernel windows
closed without uncertainty. The provider survey otherwise matched
`5c172fe84c007cd5`. All 26 kernel PCI identities matched Ubuntu and
the prior EFI-only all-ones entry at 00:16.1 persisted. Both AHCI
samples showed the inherited command and receive engines running.
Translation stayed disabled in both samples and Wi-Fi stayed fenced.
No ownership was granted. The USB guards and checkpoint passed, 579
prior non-index files were preserved, the boot selection cleared and
the installed trial, Ubuntu loaders, desktop and recovery verified.
Evidence is in `efi-platform-live-e75e04850` under the local unit
directory, including `return.json`, `connector-comparison.json` and
`exit-history-return.json`.

For the takeover model, treat the EFI interval as firmware-owned.
Start with fresh kernel observations after successful EFI exit.
Require separate evidence for runtime firmware and peer exclusion
and GPU completion before any mapping or display change. Repeating the
same endpoint comparison cannot establish those conditions.

### 2026-12-25 · Post-EFI takeover model

Scope on `a2d1d0218` is confined to the host-only early ownership
fixture, its archived inputs and the unit record. Check fresh kernel
admission, runtime firmware and DMA exclusions, completion order and
display retirement against Pro11,2 #681 at `3acbd2133` and the Pro
scanout model #672 at `38aeff887`. Preserve all native gates. No
shared kernel changes, physical writes, boot selection or new trial.

The [post-EFI model](macbookpro12-1-early-ownership.md#post-efi-admission-on-december-25)
requires fresh protected samples after successful exit, independent
firmware and submission holds, destination coverage and ordered peer
and GPU completion. The updated DMA broker accounts for each incoming
front and keeps the old one outstanding until verified reader retirement.
The original framebuffer and the 64 KiB ring remain protected.

Replaying the three native v8 snapshots with
`python3 -IB tools/pro121_early/inspect_return.py RUN_DIRECTORY`
confirmed zero grants. Nine altered archive copies were rejected,
including a changed Wi-Fi fence with recomputed file hashes. The
earlier HDA change and both queue states remain separate test inputs.
Local host evidence is under `post-exit-a2d1d0218`. No VM or hardware
action was required. Keep native takeover blocked until a continuous
provider can protect the destinations while preserving SSD operation
and supply independent GPU completion. Repeating the wake observation
alone cannot do that.

Both `make test-pro121-early-owner` and its `SANITIZE=1` variant passed
with disabled and enabled-empty blitters. Per state, the new matrix
checked 223 pre-block refusals and 222 post-block quarantines. The
combined path also checked 13 pipeline and 39 DMA/display failures,
six successful flips, original display return and retention of all
8,320 pages. The separate single-spare post-exit model still reported
zero native grants.

### 2026-12-25 · Destination protection without a shared switch

At `66a90131a`, investigate intrinsic Broadwell address filtering,
aliases and the high-memory pair against the host takeover contract.
Use recorded Pro observations and the Intel specifications. Limit code
to host tools and tests. Leave firmware, drivers, remappers, AHCI, USB
and the Wi-Fi fence untouched. No physical experiment unless a specific
read-only observation would distinguish viable protection mechanisms.

The [destination comparison](macbookpro12-1-early-ownership.md#destination-filtering-on-december-25)
replayed three snapshots each from the cache trial `a5fd425aab55b9ec`
and platform trial `978769398aff11f4`. Both recorded a 64-bit-capable
AHCI engine, running command and receive engines, Wi-Fi fenced and
translation off on the shared unit. Neither established an active
selective protection mechanism. The recorded DMA capability does
not imply transfers to the private memory.

The two off-aperture layouts passed the RAM checks. The host fixture
now checks the full synthetic table before binding, after binding and
after return. It rejected 16,640 injected aperture aliases. Of 1,176
aligned high regions inside the two synthetic arenas, three covered all
six runs. None established selective display access. The minimum 46 MiB
envelope is specific to the simulated allocator. No physical addresses
of the native six runs were inferred.

Reproduce with `make test-pro121-early-owner` and its `SANITIZE=1`
variant. The optional replay takes `cache-a5fd425aab55b9ec` and
`efi-platform-live-e75e04850` from the unit directory. Local results
are under `protection-66a90131a`. Hardware takeover remains blocked.
No changes to native code or boot media. No new boot would establish
the required external access policy from configuration alone.

### 2026-12-25 · Air and Pro DMA requirements by phase

On `ea2dfc1e4` compare both Air startup and steady-state drivers with
main `df3c86d9c` and the Pro host model. Check exactly which addresses
the Air peer tables cover and when, including storage, the high pair
and the extra desktop allocation. Limit changes to hosted checks and
records. No kernel, device, remapper or boot changes.

The [phase comparison](macbookpro12-1-air-ownership.md#dma-reassessment-on-december-25)
found no basis for a stronger permanent Pro DMA barrier under the
Air runtime assumptions. Both Airs restore the temporary peer root
before allocating the second desktop image. A targeted host walk found
that neither Air root protects the six hypothetical Pro high runs.
All four successful Air controls returned peer state. Twelve injected
activation, SSD and Wi-Fi failures stopped before reset and plane arm.
Both 22-mode desktop suites and the peer tests passed. The new walker
also passed with address and undefined behavior sanitizers. Local
evidence is in `parity-ea2dfc1e4`.

Keep the stronger continuous model as a fault test. The first Pro
takeover and handback remain unqualified. No permission to change the
shared remapper, SSD, Wi-Fi, GPU, PSR or production scheduling. No VM
or hardware trial was needed for this reassessment.

### 2026-12-25 · Bounded first image and desktop handback

Host-only scope on `aa8a11bb4`. Use the existing Pro post-exit model,
#681 PMM and PCI claims and #672 Broadwell presenter to test a protected
one-image round trip, revocation, fresh desktop leases and delayed second
allocation. Preserve the strict two-image test separately. No native
grant, kernel changes, boot media or hardware interaction.

The [single-image experiment](macbookpro12-1-air-ownership.md#single-image-handback-in-ram)
passed for both disabled and enabled-empty blitters. Each completed the
first flip and rollback, revoked the temporary provider, renewed the
display and four PCI claims and admitted B after revalidating A. Six
desktop flips and restoration followed. All 26 injected failures per
state stopped at the expected boundaries. Two declined before the
traffic block and 24 retained resources in quarantine. The tests include
a stale fetch despite a successful latch, a missing reader receipt and
corruption between owners. The original two-image suite still passed.

The alternate fixture retains tagged RAM directly because the DMA
broker closes mapping admission when its domain starts. Runtime
cooperation is an input to this experiment. The remaining hardware
question is how to protect the first 4,160 pages and the graphics path
through verified return while preserving running AHCI, the Wi-Fi fence
and the inherited remapper configuration. No physical test or reboot
is justified by the simulated handback alone.

Both `make test-pro121-early-owner` and its `SANITIZE=1` variant passed.
Local logs are under `handback-aa8a11bb4`.

### 2026-12-25 · Running AHCI during first-image checkout

At `46e5fc469` with main `df3c86d9c`, check whether the SSD's contribution
to the first-image exclusion can be bounded at the source. Replay the
two archives independently and replace the assumed SSD bit in the
single-image host fixture with a conditional model. Test for continuing
receive traffic, lost authority and old work across both flip directions.
Stop on missing evidence. Keep the original two-buffer control, #681
and #672 pins, all hardware and the installed recovery unchanged.

The [source model](macbookpro12-1-early-ownership.md#running-ssd-during-the-first-flip)
passed with both queue states and allowed simulated receive writes
at six stages through handback. Each state declined eight missing
prerequisites and quarantined two invalid drains and 18 subsequent
losses. An alternate interrupt destination, a new command or a
reported ownership lapse each stopped the checkout. Other routes
remain synthetic. No native exclusion or reader completion was earned.

The [archive comparison](macbookpro12-1-early-ownership.md#efi-client-and-independent-home-control)
found one managing PCI I/O entry for the SSD in all eight matched EFI
surveys. They do not identify the image. A separate Home control used
different physical pages for both structures. Eight altered, missing,
duplicated or mismatched archive cases were refused. The next useful
read-only question is which EFI image owns that open record and what
it does during exit. Preserve both running engines, all graphics gates,
Wi-Fi fencing, USB timing and the shared remapper. No VM, staging or
boot selection. Local records are in `first-route-46e5fc469`.

`make test-pro121-early-owner` and its `SANITIZE=1` variant passed,
including the existing two-image and handback suites. The archive
replays and `python3 -IB tools/pro121_early/test_protection.py` passed.

### 2026-12-25 · EFI storage driver identity

Starting at `0a54cd88b` with main `df3c86d9c`, identify the EFI
PCI I/O driver managing 04:00.0 and look for storage activity during
boot services exit. Limit changes to Pro observation, validation and
replay. Check image and binding identity twice, retain the current
graphics checks and stop on conflicting evidence. Keep the SSD
running, the original display and all hardware safeguards intact.
No storage protocol invocation or takeover.

The local Apple 186.0.0.0.0 capture had two storage candidates among
262 inspected sections. The PCI AHCI image is firmware file
`95af7e4d-c45d-47ff-aeb2-d9bc13466b3f`. Its binding at RVA 0x5dc0
has version 0xfffffff0 and Supported, Start and Stop at 0xaa8, 0xbd3
and 0x1613. A conditional path at 0x14f6–0x1558 can arrange a 500 ms
periodic callback at 0x23fd. Stop can cancel the timer, clear PxCMD.ST
and conditionally clear PxCMD.FRE. No direct exit event registration
was identified in this image. An indirect or external caller remains
possible. The captured binaries stay local.

[UEFI boot services](https://uefi.org/specs/UEFI/2.10/07_Services_Boot_Services.html#efi-boot-services-exitbootservices)
deactivate timer events during exit. This does not establish that the
[driver binding Stop routine](https://uefi.org/specs/UEFI/2.10/11_Protocols_UEFI_Driver_Model.html#efi-driver-binding-protocol-stop)
ran or that the command and receive engines stopped. Earlier running
snapshots also cannot exclude a stop and restart.

Version 9 of the wake diagnostic follows the single managing PCI I/O
open to the binding and loaded image twice, checks all three methods
against a unique image range and compares the candidate offsets and
version on a file match. A different identified driver is reported
separately. The kernel checks the SSD identity against its independent
PCI inventory. The observer never calls the methods, accesses AHCI
registers or follows SSD buffers. A match would identify the live
manager only. It grants no DMA exclusion or graphics authority.

`make test-pro121-agents test-pro121-efi-import check-docs` and
`make build/pro121-agents/wake.elf vm-pro121-relay` passed. The VM
identified its actual Q35 SATA manager at 00:1f.2, saved a consistent
report and refused a missing record. An initial VM check ran before
PCI enumeration. The VM now checks the inventory at save, while the
Pro checks before the kernel wake sample and again at save. The
connector matrix exposed a possible alias with the added storage
image. Both validators now reject that alias and agree across 1,600
connector cases. Replay covered the candidate and an alternate file
and rejected 27 corrupted records. Hardware confirmation is pending.
Local staging and evidence are under `efi-storage-0a54cd88b`.

#### Native storage identity return

Release `dceccf0ab9aa5912` at `23c1a8132` returned to Ubuntu with
session `0006637ee85ef016-00` on workspace `8adf57e0`. The three
growing snapshots agreed. The one-shot was clear, and verification
covered the Ubuntu loaders, current and recovery releases and prior
workspace data. The 26 kernel PCI identities matched Ubuntu. The
EFI-only 00:16.1 entry was unchanged. The graphics provider graph,
display and GGTT digests matched the prior survey. Wake request and
acknowledgement were unchanged at the sampled endpoints. No grants.

The [storage association](macbookpro12-1-early-ownership.md#native-ssd-manager-association)
matched the captured PCI AHCI file, binding version and three method
offsets. The two post-exit samples showed the command and receive
engines running, no active commands and stable buffer bases. The page
reservation was installed. This run had no late pin check or trace of
Stop execution. Shared translation stayed off in both samples and
Wi-Fi remained fenced. The local `efi-storage-0a54cd88b` archive
includes `return.json`, `storage-return.json` and `audit-return.py`.
Keep native graphics ownership blocked. Next investigate indirect
firmware submission paths and the evidence needed to bound SSD DMA
across exit without stopping the controller.

### 2026-12-25 · Indirect storage clients and completion

At `9d8eff5ee` with main `df3c86d9c`, trace indirect SSD users and
check what evidence could bound DMA without stopping the running
controller. Limit work to the Pro observation profile, replay, tests
and unit records. Preserve the accepted graphics and storage identity
checks. Stop on drift, ambiguity or any need for a live command or
controller change. No production, remapper, GPU, USB timing or Wi-Fi
changes. Rehearse a useful passive survey and its return path before
requesting any native boot.

Static inspection of the [indirect paths](macbookpro12-1-early-ownership.md#indirect-submissions-and-the-limits-of-passive-completion-checks)
found a private submission path that can skip the driver's normal
wait. Its companion status method can stop the port during recovery.
The survey uses EFI metadata only. It compares the full open records
and paths twice before the loader, including agent changes that leave
the totals unchanged. No live storage, interrupt or graphics method
was added. The new profile retains the existing EFI and kernel wake
samples, one-shot USB log checks and failure hold.

The single-slot experiment using the prior return as a baseline
still allowed a conflict with ideal read ordering when submissions
were left open. No continuous exclusion or DMA completion follows
from observed inactivity. Keep the first native graphics transfer
blocked. Count opens on the private pair separately from the other
client records during the next observation. A zero count alone
cannot establish whether the methods ever ran.

An initial unpartitioned SATA VM run distinguished the test disk
from other media. The host compiler then rejected a signedness mismatch
in the totals check. The corrected validator uses a promoted integer
sum. The partitioned VM selected exactly the disk and partition among
five Block I/O handles, observed two Disk I/O interfaces, one filesystem
and no Apple split I/O interface. The three snapshots agreed. The
negative VM runs refused automatic return without valid evidence.

`make test-pro121-agents test-pro121-efi-import check-docs` and
`make build/pro121-agents/wake.elf vm-pro121-relay` passed. Local
replay preserved the v9 archive, rejected 69 contradictory v10
records and compared the kernel and Python rules on 1,800 private
interface subsets (440 valid). The prior path and connector matrices
also passed. Device-specific files, static checks, model and stage
evidence stay in `efi-submit-9d8eff5ee`. Physical confirmation pending.

### 2026-12-25 · Diagnose the SSD client refusal

Release `60b6cb9f141af48a` from `1ad84f400` reached TRACE A through D,
then held at 05e with `SSD media clients / UnexpectedClient`. The
photo confirms the expected release and GRUB stop. The preceding
binding checks returned, but the EFI survey never published a result.
There is no USB session. All 586 files matched the baseline, the
one-shot cleared and all 26 Ubuntu PCI identities matched. The
installed payload, current Home, recovery image and Ubuntu loaders
verified. The photo and incomplete return are in `efi-submit-9d8eff5ee`.

On this device branch with main at `df3c86d9c`, distinguish a self
entry from zero opens. Identify the affected protocol, path role and
record shape, with a pre-survey baseline for the boot device. Retain
the existing client refusals, bounded metadata access, no storage
calls, unchanged kernel and strict failure hold. Use disposable VM
fixtures to check success, refusal and recovery before a retry.

The wake survey now takes a bounded snapshot of protocol open lists on
the loaded image's boot device before PCI enumeration. On a client
refusal, GRUB reports the pass and distinguishes the controller path,
an enumerated block path and a protocol on an SSD-matched handle.
An enumerated path can belong to unrelated media. The first rejected
row shows the protocol name and GUID prefix, observer identity match,
total observer rows, open mode and count, and controller relationship.
No handle values are printed. The baseline compares the full ordered
list for that protocol on the boot device only. Missing evidence or a
different handle gives `n/a`. Even an identical list grants nothing.
The observer calls no storage methods. Neither the successful report
format nor the running controller's ownership changes.

Host tests exercised observer matches, zero opens, changed and missing
baselines and list drift. OVMF distinguished SATA disk and partition
from USB and boot media, saved the same decoded v10 report as the
preceding VM run and refused a missing handoff. The kernel image was
byte-identical to the previous trial. The C/Python comparisons and
replays passed, including rejection of 69 conflicting v10 records.
The separate VM fixture opens a device path, exercises the refusal
and checks restoration of the entire list before returning to GRUB.
Local evidence goes in `efi-clients-1ad84f400`. Native client identity,
indirect submission exclusion and SSD DMA completion remain unresolved.

### 2026-12-25 · Identify pre-existing block device path records

Release `187e35922e1c895a` from `8f51bd2ac` held at 05e, pass one,
first unclassified path, on a handle different from the boot volume.
The DevicePath list contained ten entries. Its last record matched
the image once, GET_PROTOCOL, three opens, no controller. The baseline
covered only the boot volume and was unavailable for this path.
This check precedes the path lookup. Neither SSD affiliation nor who
created the row can be inferred. No USB session was saved. The 586
files and all 26 Ubuntu PCI identities matched. The one-shot cleared,
installed image, Home, recovery and Ubuntu verified. The photo and
incomplete return are in `efi-clients-1ad84f400`.

With main at `df3c86d9c`, check whether the photographed passive
DevicePath record predates PCI enumeration and remains identical
through the full survey. Limit changes to the Pro observer, its
disposable tests and this record. Refuse changed paths or lists,
ambiguous records and storage protocol self opens. Preserve all client
counts, both scans, unchanged kernel and zero grants. Keep failure
holds and the successful USB save and return path. No controller,
GPU, remapper, Wi-Fi, production scheduler or USB timing changes.

For the wake survey, record up to 64 block handles in order and up
to 512 DevicePath open records in total before PCI enumeration.
Require the same handles in both passes and on final recheck. Compare
each full ordered list before and after the null-agent lookup, while
examining any matching SSD protocols and again after PCI revalidation.
The only newly recognized self record is one passive GET_PROTOCOL
row per non-boot DevicePath with three opens and no controller. The
list must match its own handle's baseline, including other clients.
A different handle at the original index cannot substitute. No path
record is closed by the observer. Generic client validation, the SSD
controller path and every storage protocol retain their strict checks.

In disposable OVMF, the fixture created three tracked DevicePath opens
on non-boot media. It checked both reads, verified unchanged counts and
list contents, released the fixture's own record and detected the
removal at recheck. The ordinary survey produced the same decoded v10
report as before. The kernel image was byte-identical. Missing handoff
or USB evidence still prevented automatic return.

A successful v10 report retains matched client totals. It cannot
distinguish a boot with no self record from a stable passive record or
attribute earlier opens to a particular program. No result of this
check establishes exclusive submission control or SSD DMA completion.

An initial host assertion confused the decimal open total with the
hexadecimal mode mask. The corrected test checks both named flags
separately from the total. The VM fixture also verifies the exact
three-open row. The rebuilt native EFI image matched the first build.
The agent and importer suites, documentation, three comparison matrices
and archived replays passed. Local evidence is in `efi-paths-8f51bd2ac`.
Physical confirmation remains pending.

### 2026-12-25 · Stable DevicePath opens on the boot volume

Release `b005224ce9c8a141` from `b77aff442` passed the first path
and stopped at 05e on path 2 of pass one. This was the boot volume.
The last of nine DevicePath rows matched the image, GET_PROTOCOL,
eight opens, no controller. The complete list matched the pre-PCI
baseline. Path 1's client count on this boot is unknown. No USB
session was created. All 586 files and 26 Ubuntu PCI identities
matched. The one-shot cleared and the installed image, Home, recovery
and Ubuntu verified. Photo and receipt are in `efi-paths-8f51bd2ac`.

Scope with main at `df3c86d9c` is the Pro observer and disposable
tests. Check whether the same passive DevicePath rule can cover boot
and non-boot handles without selecting a particular open count. Require
agreement with the independent boot protocol snapshot for the boot
record. Retain strict rejection for storage protocols, list changes,
ambiguous records and controller opens. Rehearse count changes and
the photo hold before a native retry. No changes to hardware access,
production code, kernel, boot defaults, USB timing or permissions.

[UEFI OpenProtocolInformation](https://uefi.org/sites/default/files/resources/UEFI_Spec_2_9_2021_03_18.pdf#page=276)
reports a count for an agent, controller and attribute combination.
The photographs show two different counts on different handles in
different boots. Neither count identifies a driver or pending DMA.

The observer now accepts a single pre-existing image-matching
GET_PROTOCOL row on a block handle's DevicePath only when the count
is positive, the controller is null and the full ordered lists match
the pre-PCI snapshot. A boot path additionally requires the same list
in the separate boot-handle protocol inventory. The comparison still
includes exact counts, agent and controller handles, modes, order,
arithmetic overflow checks and both passes. The existing lookup uses
a null agent. The observer neither creates nor closes a tracked path
record. During path comparisons a change can now show the first
differing row and its before and after counts on the stopped screen.
Other protocols continue to reject image-matching records.

The v10 receipt still reports totals. It cannot establish a particular
opening history or prove uninterrupted exclusion. No new permissions,
SSD DMA completion evidence or GPU takeover follow from this change.

Host tests covered both photographed counts, count changes, conflicting
or missing boot evidence, other clients and storage protocol refusal.
The importer, comparison matrices, archived replays and OVMF relay
passed. The VM preserved the non-boot record and detected its removal.
Its ordinary decoded report matched the previous run. The kernel image
was identical. The separate boot-volume fixture creates eight opens
on a disposable volume, checks two reads, adds a ninth open and checks
restoration before reporting the refusal. Evidence stays in
`efi-passive-b77aff442`. Physical confirmation is pending.

### 2026-12-25 · Trace storage client identity before PCI enumeration

Release `afddde3c114ab148` from `334df100b` completed the first
path classification and held at 05e, matched handle 1, a non-boot
SSD path. Row 9 of 9 on BlockIO was the only image-handle match.
It showed GET_PROTOCOL, three opens and no controller. No early
BlockIO list was available on this handle. The observer did not
request that interface. The matching numeric handle alone cannot
identify the opener, any command submission or DMA completion.
The photo and incomplete receipt are in `efi-passive-b77aff442`.
The one-shot cleared. All 586 USB files and 26 Ubuntu PCI identities
matched, with no new session. The installed image, Home, recovery and
Ubuntu loaders verified.

Scope on main baseline `df3c86d9c` is Pro12,1 observer metadata, tests
and this record. Compare open records on the SSD paths with a pre-PCI
baseline. On refusal show the distribution of image matches across
protocols and the relationship to the parent image. Keep every storage
self-open refusal. Never obtain a storage interface or issue, stop or
drain commands. Keep the existing kernel, GPU, remapper, Wi-Fi and USB
timing safeguards. Retain the photo hold and the verified success path.

The observer reads only EFI protocol lists and open-record metadata
for up to 64 block handles, with a combined limit of 512 protocols
and 512 rows in each new inventory. The first inventory precedes PCI
enumeration. Each storage pass gathers the lists on all SSD-matched
handles before validating the first record. Full per-handle agreement
is required in addition to the two existing matched passes. A change
from the early sample can prevent handoff. Agreement can never excuse
a storage self open. The first refusal still ends the survey.

On the first GRUB test the last line of the long report was truncated.
The compact version keeps the full message under 240 bytes. In the
row line, `self` shows whether that row matches the image followed by
the number of matches on its protocol. `base` compares that protocol
with the early sample. `stable` gives unchanged handles over total
matched handles, including all ordered protocols and rows. `parent`
uses D for distinct, S for self or ? for missing and gives the count
of rows attributed to that parent. `code` checks whether the invocation
routine falls in the reported image extent.

The last line counts image-matching rows across all matched handles.
B means BlockIO, D DiskIO, F SimpleFS, S the private split protocol,
P DevicePath and O all other protocols. The exclamation mark counts
rows with a controller, non-GET mode or zero opens. These are row
counts, not sums of opens or commands.
These relationships are clues only. Neither the opener's history nor
continuous submission exclusion can be reconstructed from snapshots.
No handles, paths or addresses are exported.

Host tests verified that both unchanged and changed BlockIO self
records stop the survey. Tests covered unrelated devices, reordered
entries, added protocols, limits, parent rows and mixed self opens.
The importer, comparison matrices, archived replays and OVMF relay
passed. The VM's ordinary decoded v10 report and kernel image matched
the previous trial. A disposable GRUB fixture uses a synthetic nine-row
BlockIO list with three opens and an additional filesystem row on a
second handle. No BlockIO method is used in that fixture. Local evidence
is in `efi-block-334df100b`. The physical inventory remains pending.

### 2026-12-25 · Separate the EFI observer from the GRUB image handle

Release `7384baa7def845b1` from `b3f802e8b` stopped at 05e on the
first matched handle, a non-boot BlockIO row with three GET_PROTOCOL
opens and no controller. The pre-PCI snapshot agreed on all three SSD
handles. Three BlockIO rows and three DevicePath rows matched the
current handle. None had an unusual mode, controller or zero count.
The reported parent was distinct and had no matched rows. The
invocation code fell within the reported image. The first pass halted
before publication. No USB session was created. The one-shot cleared,
all 586 files and 26 Ubuntu PCI identities matched, and the installed
image, Home, recovery and Ubuntu verified. Local photo and receipt
are in `efi-block-334df100b`.

[GRUB 2.14 peimage](https://sources.debian.org/src/grub2/2.14-3/grub-core/loader/efi/peimage.c/#L1827)
can reuse GRUB's own image handle. Its EFI exit reporting matches
the screen. This explains how an observer could inherit a handle
already present in multiple open lists. It does not prove which code
opened a protocol or whether it issued any command.

On this device branch with main at `df3c86d9c`, test a Pro diagnostic
launcher which asks firmware to load the observer from embedded bytes
under a distinct child handle. Preserve the original boot volume,
release, inventory, storage self-open refusal, zero grants and GRUB
failure hold. Exercise parent/child identity, refusal forwarding and
USB return in disposable VMs. No storage interface calls, controller
changes, GPU writes, remapper activation, Wi-Fi, production scheduling
or USB timing changes.

In a disposable Q35 guest with copies of this Mac's Ubuntu shim and
GRUB, the direct probe reported one BlockIO and one DevicePath row on
its own handle. Repeating with an embedded probe reported zero such
rows on the probe and both rows on its distinct parent. Both refusal
screens held with the one-shot cleared. This reproduces the attribution
problem on a virtual disk. The physical three-handle case still needs
verification.

Passing a filesystem path to LoadImage changed the DevicePath list in
OVMF and stopped the first experiment. The launcher now supplies only
the embedded image bytes, with no path. It verifies all ordered client
records across the load, then the child checks the parent, boot device,
release and bounded reply area and takes independent snapshots. The
original launcher path is rechecked for the sibling Limine lookup.
Matched launcher rows stay counted and must be unique controllerless
GET_PROTOCOL records with positive counts on BlockIO or DevicePath.
An observer BlockIO record still stops the survey. Even stable opens
do not establish firmware exclusion or SSD DMA completion.

The synthetic `make vm-pro121-origin` survey saved and unmounted its
USB receipt before returning to the default boot. Boot, session and
exit reports agree. Compared with the last VM run the only decoded
change was 111 loaded images instead of 110, accounting for the new
child. The missing-record control refused the save. The native kernel
matches the previous trial byte for byte. Local validation artifacts
are under `efi-origin-b3f802e8b`.

### 2026-12-25 · Native EFI observer and SSD client survey completed

Release `f6651b9b0e8fac62` from `7d95f210c` passed on this Pro.
The separate observer cleared the prior 05e refusal without relaxing
the observer's BlockIO check. A single USB session contained three
growing logs with consistent reports. Ubuntu returned with the
one-shot cleared. All 585 earlier files outside the workspace index,
the installed trial, Home, recovery and Ubuntu loaders verified.
All 26 kernel PCI identities matched Ubuntu before and after the run.

The extra image accounts for the increase from 173 to 174 loaded
images. After accounting for that increase and the three new storage
sections, every field matched the preceding successful v9 survey.
The display and GGTT digests also matched. The [native client
inventory](macbookpro12-1-early-ownership.md#native-split-io-observation)
found one split interface and zero tracked records on it in two passes.
The receipt has aggregate counts. It cannot assign individual opens
to GRUB or prove a method ran.

Both post-exit AHCI samples showed running command and receive engines
and clear issue and active masks. The two inherited pages had stable
bases and the initial reservation was installed. No late pin check
ran. Shared translation stayed off at both samples, Wi-Fi remained
fenced and no permissions were granted. The replay still admits late
work. Keep graphics takeover blocked. The next question is how to
bound submissions after the final loader access and establish completion
while the SSD stays running. Local evidence in `efi-origin-b3f802e8b`
includes `return.json`, `audit-return.py`, `storage-return.json` and
`order-return.json`.

### 2026-12-25 · Post-loader SSD boundary investigation

At `3a763168a` with main `df3c86d9c`, investigate whether the existing
post-exit AHCI samples and later reads could bound outstanding DMA
without interrupting the SSD. Scope is this record, the Pro ownership
notes and host-only replay under `tools/pro121_early`. Use the archived
`f6651b9b0e8fac62` handoff and the pinned Limine release. Separate
outstanding requests, data writes, ongoing receive traffic and new
submissions. Require a counterexample when a necessary guarantee is
missing. Stop before any controller access, firmware call, native test
or change to the kernel, GPU, VT-d, USB timing or Wi-Fi.

### 2026-12-26 · Post-loader replay result

The [post-loader candidate](macbookpro12-1-early-ownership.md#post-loader-completion-candidate)
is the existing final PxFBU read after the second empty mask pair,
subject to independent ordering and ownership guarantees. No native
completion source is established. The tested kernel lacks the Limine
Keep IOMMU request. The two post-exit samples cannot determine whether
Limine changed inherited translation before entry.

The archived kernel, observer, bootloader, configuration and three USB
logs matched. Truncating each of these seven files separately or marking
the return pending caused rejection in local copies. The host model
covered 16 combinations of ordinary or queued work, submission closure,
issue delivery and write ordering. Each missing condition admitted
conflicts. The existing owner suite passed with both blitter states,
including ongoing receive bounds and interrupted ownership. Local
evidence is in `post-loader-3a763168a`. No native trial, boot changes,
device access or new hardware permissions. Next investigate the
addressing state on each side of the loader and which agents can still
issue work after exit. Preserve the running port and current fences.

### 2026-12-26 · Loader translation continuity and remaining issuers

At `e5f5cfd23` with main `df3c86d9c`, use the collected `f6651b9b0e8fac62`
boot, the archived Pro DMAR and the pinned loader to determine which
earlier translation states could produce the kernel observations.
Trace potential post-exit command paths in the staged kernel and review
the EFI boundary. Scope is offline tests in `tools/pro121_early` and
the Pro records. Preserve all physical safeguards. Stop before any
device access, changes to boot policy, live VT-d operation or new boot.

The [loader experiment](macbookpro12-1-early-ownership.md#translation-continuity-across-limine)
reproduced identical shared-unit status, root and table digest after
two different Q35 histories. Default Limine preserved disabled
translation or disabled previously active translation. Keep IOMMU
preserved the active test mapping. The three cases repeated with
identical traces and summaries. These are synthetic DMA checks with
the pinned loader. The Pro's earlier state remains unknown.

The regenerated wake kernel matched the trial byte for byte and its
link report discarded every AHCI driver code section. The corresponding
captured Apple manager is an EFI boot service driver. No ordinary
post-exit storage issuer was identified on this path. Earlier work,
SMM, indirect writers, FIS traffic and interrupt routing remain
unresolved. The private replay rejected five changed inputs and 40
storage, exclusion and inventory tests passed. Traces, link evidence
and replay results are local in `continuity-e5f5cfd23`. No native
changes. Next qualify read-only pre-loader evidence for the shared
unit without changing the translation policy or the running port.

## 2026-12-26 · Pre-Limine shared VT-d observation stopped at CPU I/O lookup

Device branch `device/macbookpro12-1/home-acceptance`, source
`19affa849`, release `acaafd20dc108334`. The
[terminal observer](macbookpro12-1-early-ownership.md#pre-limine-vt-d-observation-qualification-2026-12-26)
passed host and Q35 tests. The staged image refused foreign hardware
and a separate simulated match held in GRUB. The Pro photo shows
`PRO STOP 09v Pre-Limine shared VT-d / GPU wake readback / NoCpuIo`.
The middle label persisted after captureWake succeeded. A segment-zero
bridge was found. Both the first EFI CPU I/O 2 lookup and the repeat
after sampling can report this error, as can a missing interface on
open. The read count is unknown. No valid GSTS or table comparison.
Limine never started and the diagnostic made no ownership grants.

The installed payload, new Ubuntu boot, empty one-shot selection,
default and recovery payloads, Ubuntu loaders and 589 unchanged USB
files verified. The photo and incomplete receipt are in the local
`efi-prelimine-19affa849` directory. Replay via
`python3 -IB verify-return.py` there while this release remains installed.
No new boot is queued. Preserve the previous kernel baseline separately.

The captured Apple platform image `de23acee-cf55-4fb6-aa77-984ab53de811`
in `efi-platform-eeee34c81/images/match7.efi` references the
[Framework CPU I/O GUID](https://raw.githubusercontent.com/tianocore/edk2/UDK2018/IntelFrameworkPkg/Include/Protocol/CpuIo.h)
at image offset 0xccb0 in a LocateProtocol call at 0x53ca. The following
calls use port I/O. This does not establish live protocol availability
or memory access. Next distinguish discovery, open and recheck for
both protocol GUIDs, without invoking either interface's I/O methods.
Retain all guards and the photo stop. Avoid a repeat of the same image.

### EFI CPU I/O discovery scope · 2026-12-26

On device/macbookpro12-1/home-acceptance at 7d624b34b, main df3c86d9c,
add a separate Pro terminal observer in boot/pro121-handoff. Compare
Framework CPU I/O and PI CPU I/O 2 discovery, unique-handle GET and
repeat identity. Reuse the guarded photo relay and test the new code in
host fixtures and OVMF. No calls through the returned interfaces, VT-d
register access, table inspection, loader start or production changes.
Stop in GRUB for a photograph, then return manually to Ubuntu. The next
checkpoint is an exact-stage rehearsal and a verified one-shot dry run.

Build with `make build/pro121-agents/cpuio.efi build/pro121-agents/cpuio_vector.efi`.
The vector uses the Pro device model and real EFI protocol services in
OVMF. Only cpuio.efi is a candidate for the Pro. Run
`build/tooling/zig/zig test boot/pro121-handoff/cpu_io_discovery.zig`
for the host controls. Both GUIDs are present in each observer and
neither DRHD base literal is present. The previous terminal image
rebuilt byte-for-byte. Stable matching LocateProtocol and unique handle
GET results are reported as present. Two consistent not-found results
per pass count as absent. Failures, ambiguity and inconsistent pointers
are unclear or changed. The alias flag only compares returned interface
addresses. No method is sampled or authorized.

### EFI CPU I/O discovery return · 2026-12-26

The photograph matches release `07c3e321f3730ed4` from `f3990df09`.
The Pro completed the two discovery passes before the intentional
GRUB photo stop. Each triplet records LocateProtocol, handle enumeration
and GET_PROTOCOL in order.

| Protocol | First pass | Second pass | Result |
| --- | --- | --- | --- |
| Legacy Framework CPU I/O | ok/one/ok | ok/one/ok | Present, stable handle and interface |
| PI CPU I/O 2 | none/none/skip | none/none/skip | Absent, no open attempted |

The OVMF control observed the opposite pairing. PI2 absence here
explains why a PI2-only reader can stop with `NoCpuIo`. The earlier
boot's lookup phase remains unknown. The probe called no CPU I/O
methods and took no VT-d samples. This establishes discovery only.
Limine never started. No grant, kernel acceptance or USB session.

After the manual restart the installed files, Ubuntu loaders, current
and recovery payloads, cleared one-shot and all 589 USB files verified.
The photo and receipt are in local `efi-cpuio-7d624b34b`. Replay with
`python3 -IB verify-return.py` there while installed. No boot pending.
Next qualify the legacy memory-read ABI and provider in isolation with
mocked calls before considering hardware access. Keep register access
blocked and preserve the running SSD and existing DMA safeguards.

### Legacy CPU I/O memory-read simulation scope · 2026-12-26

Device branch device/macbookpro12-1/home-acceptance at 3d8bd2753,
main df3c86d9c. Check the x64 Framework Mem.Read ABI with an independent
C provider, synthetic EFI discovery and the Pro two-pass sampler. Use
host tests and a disposable OVMF guest in tools/pro121_early. Stop on
provider drift, bad transfers or sample differences. No live protocol
lookup, firmware registration, VT-d device, installed payload change,
native boot or authorization of hardware access. Retain the original
discovery and terminal observer binaries as regression controls.

#### Simulation contract and results

The [Framework CpuIo.h](https://raw.githubusercontent.com/tianocore/edk2/UDK2018/IntelFrameworkPkg/Include/Protocol/CpuIo.h)
uses the [CpuIo2.h](https://raw.githubusercontent.com/tianocore/edk2/UDK2018/MdePkg/Include/Protocol/CpuIo2.h)
interface layout with the legacy identifier. The simulation targets
Framework discovery only. The four x64 function slots are Mem.Read,
Mem.Write, Io.Read and Io.Write, in that order. A separate C translation
unit provides the table and checks the Microsoft x64 ABI call from Zig.
It expects the precise provider, a 32-bit width argument of 2, the
64-bit address token, a native-sized count of 1 and the aligned output
pointer. The synthetic base 0x100004000 exercises the high address bits.
The C mock compares tokens numerically and supplies data from constants.
No system table, real protocol installation, MMIO or table dereference
is involved in the test. The VM uses debug and exit ports for reporting.

Run `tools/pro121_early/legacy_sim.sh` from the repository root. Select
`ACCEL=kvm` or `ACCEL=tcg` to override acceleration. The host and both
disposable Q35/OVMF runs passed these cases.

* Four stable synthetic status words each completed the original two
  15-read passes and reconstructed both 64-bit table tokens. Enabled
  states are inputs to the sampler only.
* All 330 single-call faults were rejected. These cover 11 variations
  at every position, including failure with data, a warning, untouched
  or all-ones output, inconsistent halves, changed status, a damaged
  buffer guard and a changed or missing method.
* A missing method at admission and 24 discovery failures were rejected.
  The fixture repeated legacy discovery twice before and twice after
  sampling. No other method ran. Host controls also rejected each of
  five invalid arguments, including truncated address and oversized count.

This qualifies the caller against a known mock provider. It cannot
establish the identity, implementation or MMIO permissions of Apple's
actual method. A stable pair of lookups cannot rule out transient
changes. Next establish the provider image, method address and readable
interface extent without calling any method. The Pro's physical
pre-Limine VT-d state remains unknown.

The two rebuilt native observer images compared byte for byte with
the archived discovery release 07c3e321f3730ed4 and the earlier
PI2-only release acaafd20dc108334. Local simulation evidence is in
`legacy-sim-3d8bd2753`. No native retry was staged or armed.

### Legacy CPU I/O provider identification scope · 2026-12-26

Device branch device/macbookpro12-1/home-acceptance at 2c57b3b1d,
main df3c86d9c. Identify the firmware provider and bound the interface
and Mem.Read method within the EFI map and loaded image census.
Compare offline image evidence with a dedicated terminal survey under
boot/pro121-handoff. Test invalid extents, drift and the photo stop with
host and OVMF fixtures. Do not invoke an interface method, access VT-d,
change DMA policy or start Limine. Preserve the preceding release's
evidence and use manual restart after the terminal observation.

### Provider profile and offline checks · 2026-12-26

The private read-only BIOS capture on Apple 186.0.0.0.0 found the
Framework GUID in 22 of 262 image sections. Only the runtime driver
`bae7599f-3c6b-43b7-bdf0-9ce07aa91aa6` also references it in an
InstallProtocolInterface tail call. Its entry at RVA b4d passes the GUID
at e80 and the table at eb0. The four DIR64 relocations at eb0 through
ec8 point to 628, 6de, 798 and 8bf. Mem.Read is the first slot. The
captured image SHA-256 is
`8e72dc6ad06305873aaa3aea46d387ba93fd941ca407dd464a847c2f4898fc63`.
Keep modules private in `efi-cpu-provider-2c57b3b1d`.

The separate cpu_provider observer requires the Apple runtime code map,
FV identity, unique containing image, text digest, four relocated slots
and matching protocol identities on both passes. Only relative offsets
are shown. The cpu_provider_vector control uses OVMF's distinct PI2
boot-services driver. Ten host tests passed. Offline replays of both
images rejected unrelocated slots and altered code. An initial VM run
stopped at NoSpaceLeft formatting the GUID. A compact fixed-size GUID
format passed the next run. A one-byte mismatch in the expected first
slot stopped at MethodOffset. The previous discovery binary rebuilt
byte-identically. The attended Pro check must show the matching release,
x2 Legacy, file ID, eb0, 628 and four matching slots before crediting
provider identity. Photograph the held result and restart manually.
No physical acceptance, permission to call a method or translation
continuity follows from these tests.

### Native legacy CPU I/O provider verified · 2026-12-26

Attended release `ea07440d7dd676cc` from `393a9661a` reached
`PRO STOP CPU PROVIDER` with `x2 Legacy`. Both passes matched the
expected runtime code mapping, image extent, firmware file
`bae7599f-3c6b-43b7-bdf0-9ce07aa91aa6`, code digest and four relocated
slots. The readable 32-byte table started at RVA 0xeb0 and Mem.Read
pointed to RVA 0x628. EFI status 21 is the intentional aborted return
that holds the report at GRUB. The photographed release and complete
measurement distinguish this stop from a refusal.

The Ubuntu boot ID changed, the selector cleared and the installed
payload, Ubuntu loaders, current `67797f99737744c2` and recovery
`f9cbab44a38847a8` matched their archives. All 589 files on workspace
`8ADF-57E0` matched. The local photo, transcription and return receipt
are in `efi-cpu-provider-2c57b3b1d`. Limine never started. No new
kernel session was expected.

The observer made zero CPU I/O method calls and sampled no VT-d
registers. Two samples establish provider identity at those instants.
Pre-Limine translation state and continuity through exit remain unknown.
Next qualify single aligned reads from observer-owned RAM with known
values, buffer guards and provider revalidation before considering
any MMIO. GPU reset, retirement and VT-d activation remain blocked.
Keep USB timing unchanged, the running SSD undisturbed and Wi-Fi fenced.

### Legacy Mem.Read RAM trial scope · 2026-12-26

On device/macbookpro12-1/home-acceptance at 06af80e9c, with origin/main
df3c86d9c, check whether the identified provider reads known 32-bit
values into a guarded output word. Limit the separate observer in
boot/pro121-handoff to two private EFI loader-data pages. Require stable
provider evidence, intact pages and successful release. Exercise RAM
and refusal paths on the host and the PI2 control in a VM. Hold the
release and outcome at GRUB for a photo, then restart manually. No
VT-d register access, controller changes, kernel run or new grants.

### RAM observer and controls · 2026-12-26

Build `build/pro121-agents/cpu_ram.efi` and `cpu_ram_vector.efi` with
make. Test `boot/pro121-handoff/cpu_ram.zig` using the repository Zig.
The observer requires a two-page loader-data allocation below 2 GiB,
write-back support, unambiguous map coverage and no loaded-image
overlap. Two initial admissions and a fresh check before and after
each read compare the provider identified by the previous boot.
The only callable method is the pinned Mem.Read entry. Each call uses
width 2 and count 1. Its source is one of four aligned words on page
one and its destination is one guarded word on page two. Both pages
are checked and successful FreePages is required before reporting.

Fourteen host tests passed, including 44 single-read fault cases,
allocation, admission and release failures. The previous provider
observer rebuilt byte-identically. The OVMF PI2 control matched all
four words. Changing the adjacent output guard in a disposable VM
copy on read two stopped at OutputGuard. Both held for a photograph
and cleared their VM one-shot entries. The native result must show
the exact release, Legacy, 4/4, stable provider, intact guards and
freed pages. Evidence directory `efi-cpu-ram-06af80e9c`. These checks
do not establish device memory access or translation continuity.

### Native legacy Mem.Read RAM result · 2026-12-26

Release `9953966e1608817a` from `2de1758db` reached the attended
`PRO STOP CPU RAM` result on MacBookPro12,1 firmware 186.0.0.0.0.
The photo identifies the Legacy provider and shows four of four
aligned, count-one 32-bit reads matched. The provider checks agreed,
the guards remained intact and FreePages succeeded for both test
pages. The complete result precedes the deliberate GRUB hold.
EFI status 21 is expected on this reporting path.

The launch and return boot IDs differ, the selector cleared, and the
installed trial, Ubuntu loaders, current `67797f99737744c2` and
recovery `f9cbab44a38847a8` matched the archives. All 589 files on
workspace `8ADF-57E0` retained their hashes. The photo, transcription
and return receipt are in `efi-cpu-ram-06af80e9c`. Limine did not
start. No new kernel session was expected.

This qualifies the guarded legacy method for the tested private RAM
reads only. The observer sampled zero VT-d registers. Next validate
the legacy binding with the pre-Limine remapper reader in simulation,
including its existing platform, memory-map, identity and refusal
checks, before a separate physical observation. Translation continuity
and DMA completion remain open. No new hardware permissions follow.

### Legacy pre-Limine integration scope · 2026-12-26

Device branch device/macbookpro12-1/home-acceptance at f95274cfa,
main df3c86d9c. Integrate the verified private RAM control with the
fixed shared-remapper read sequence in boot/pro121-handoff. Exercise
it against a synthetic EFI provider under host and disposable Q35
tests. Compare the existing observer binaries and compile the separate
Pro terminal path without installing or booting it. Require refusal on
platform, identity, data or cleanup drift. Keep all native hardware
settings, GRUB, USB and release selections unchanged.

### Integrated legacy reader in simulation · 2026-12-26

`make test-pro121-legacy-prelimine` compiles the separate terminal
observer and runs the host and disposable Q35 fixture. The physical
image stays in build/tests/pro121-prelimine. The VM boots only the
fixture. Select KVM or TCG with `ACCEL=kvm` or `ACCEL=tcg`.
The existing C ABI controls remain available with
`tools/pro121_early/legacy_sim.sh abi`.

The new path admits the segment-zero bridge, Pro PCI identities,
DMAR and EFI map before the RAM control, again before sampling and
again afterward. It pins the bridge handle, read entry and covering
descriptor, or requires the previously bounded gap. One provider
identity and the same two private pages span four RAM controls and
two passes of the 15-word sequence. Each read requires its expected
method slot and guarded output. All 72 provider observations must
agree. The surrounding terminal observer retains its boot CPU SMI
check. A successful report requires page release and shows GSTS,
decoded flags and table presence only. No table address is followed
or printed. The historical comparison covers only GSTS and the root
presence flag. Even a match ends at the attended photo stop.

All 18 host tests passed. Both KVM and TCG accepted six modeled
cases and rejected 330 word faults, 71 identity changes, 22 admission
or cleanup failures and four RAM control failures. The guest uses
synthetic services, PCI responses, mapping descriptors and a mock
legacy provider. Its register addresses are numeric checks only.
The production DMAR verifier and Apple image census are compiled
into the separate observer. Their outcomes are modeled in this
fixture. Firmware timing and physical device reads remain untested.

The archived kernel and Q35 comparison replayed identically. Both an
initially disabled remapper and one disabled by the loader can precede
the archived kernel status. The previous RAM and PI2-only observers
rebuilt byte-for-byte. Evidence is in `legacy-reader-f95274cfa`.
No new release was installed or queued. Next rehearse the exact
terminal boot and recovery path before a separately authorized
physical observation. Keep GPU retirement and reset, VT-d activation
and Wi-Fi DMA blocked. Preserve SSD operation and USB timing.

### Shared VT-d active before Limine · 2026-12-26

Attended release `790c63d70af66efd` at `f9b29d2ad` reached the full
`PRO STOP LEGACY` report. The legacy CPU I/O RAM control matched
4/4 and the pages were freed. Two 15-word passes agreed on the
shared remapper. Translation and interrupt remapping were enabled.
The observer loaded the sibling image but stopped before StartImage.
EFI status 21 returned the completed report to the GRUB photo hold.
There was no EFI exit, kernel session or automatic restart in this path.

| Physical observation | GSTS | Translation | Interrupt remapping | Queued invalidation | Root present | IRTA base present |
| --- | --- | --- | --- | --- | --- | --- |
| Pre-Limine, this trial | `0xc3000000` | On | On | Off | Yes | Yes |
| Kernel, earlier boot `f6651b9b0e8fac62` | `0x41000000` | Off | Off | Off | Yes | Unrecorded |

The archived kernel replay reproduced both samples. Only bits 31
and 25 differ across boots. Neither sample identifies the tables
or establishes SSD DMA permissions or completion. This comparison
cannot locate a transition or attribute one to Limine or firmware.
The prior active Q35 case began with interrupt remapping off. Next
model the observed combination with both bits enabled and validate
a same-boot read-only EFI to kernel comparison before another trial.

Ubuntu boot ID changed and the one-shot selector cleared. The installed
observation image, Ubuntu loaders, current `67797f99737744c2` and
recovery `f9cbab44a38847a8` matched their archives. All 589 files
on workspace `8ADF-57E0` retained their hashes. Photo, transcription,
replay and return receipt are in `efi-legacy-vtd-f9b29d2ad`.
No new hardware permissions. Preserve the running SSD, USB timing,
scheduling and PSR. Keep VT-d changes, GPU reset and retirement,
private framebuffer mapping and Wi-Fi DMA blocked.

### Same-boot remapper comparison scope · 2026-12-26

Device branch at `2abae3b5b`, main `df3c86d9c`. Can the pinned
Limine path reproduce the two native status values during one
emulated boot starting with translation and interrupt remapping on?
Extend the Pro Q35 fixture under tools/pro121_early and reuse the
EFI reader in boot/pro121-handoff. Carry an observation through NVS
and compare fresh kernel reads against QTest and the command trace.
Reject missing, stale or inconsistent evidence. Exercise default
and Keep IOMMU only in disposable guests. Leave installed releases,
hardware settings and production loader and kernel policy unchanged.

### Guest EFI and kernel measurements · 2026-12-26

Tested `f36f40ac3` on device/macbookpro12-1/home-acceptance. The
[same-boot Q35 fixture](macbookpro12-1-early-ownership.md#same-boot-q35-comparison-with-interrupt-remapping-2026-12-26)
reproduced both native status values with the exact loader. On
the default path the emulated shared unit went from `c3000000`
through `43000000` to `41000000`. The test device could then
write a previously excluded address. Keep IOMMU retained both
enabled bits and the denial. Inactive and translation-only controls
passed. All four runs verified two 15-read passes per endpoint,
stable table pointers and matching endpoint table digests. Missing,
stale and damaged handoffs each stopped before kernel register reads.

The first guest stopped during early receipt handling with SIMD
instructions in the generated copy. Compiling the fixture kernel
without SSE resolved it. Trace replay initially expected the wrong
incoming status on the translation-only command. Corrected that
expectation against the recorded single write and replayed all seven
cases. Host tests covered 88 receipt byte changes, 60 read faults,
five identity or pointer changes, stale token and wrong root.
Six altered replay records were rejected. The earlier three Q35
controls replayed identically and both prior EFI binaries rebuilt
byte-for-byte. Private evidence is in `same-boot-2abae3b5b`.

No native boot staged or pending. No production changes. The
physical table contents, device permissions, continuity and SSD
completion remain unproven. Next design a Pro-only read-only
handoff using the verified legacy reader, a dedicated reservation
and the existing early kernel observer. Validate refusal and the
attended halt in the VM before any physical run. Preserve default
loader policy, the SSD, PSR, USB timing and scheduling. Keep VT-d
changes, GPU reset and retirement and Wi-Fi DMA blocked.

### Native adapter scope · 2026-12-26

At `31f66353c` on the device branch, main `df3c86d9c`, adapt the
same-boot comparison to the legacy reader and early EFI observer.
Use an opt-in slot inside the two existing reserved, alias-checked
NVS pages. Sample through the early inventory window in the separate
diagnostic kernel. Require matching boot evidence, checked teardown,
a complete USB report and refusal tests with synthetic VM inputs.
Touch only Pro observers, the diagnostic inventory hook and fixtures.
Keep default Limine policy, normal kernel behavior and all physical
settings unchanged. No installation, one-shot selection or reboot.

### Paired Pro adapter · 2026-12-26 · VM only

At `19520f993`, the [paired observer](macbookpro12-1-early-ownership.md)
uses the Pro legacy EFI reader and the early inventory mapping with
a 128-byte receipt in the existing reserved page. The default loader
matches the previous trial. Neither diagnostic ELF requests Keep IOMMU.
The earlier terminal EFI profile rebuilt with different bytes after
extracting the reader. Its installed image remains unchanged.

- Host checks passed 61 inventory scenarios, all 128 single-byte
  receipt mutations, binding and drift checks, the standard BCM43602
  probe, legacy reader, EFI import, return and report tests. All seven
  archived Q35 traces replayed successfully.
- Two synthetic Q35 runs with real Limine recorded `0xc3000000` before
  loader entry and `0x41000000` in the kernel with equal pointer values.
  They saved the snapshots on disposable USB, unmounted and returned.
  Missing receipt and absent USB prevented automatic return.
- The native observer refused Q35 PCI identity and the native kernel
  halted on unqualified CPU state. GRUB held both the EFI refusal and
  missing observer cases. Manual guest restart reached the default.
  A refusal before panel validation can leave the prior screen visible.

Private evidence in `native-pair-31f66353c`. Verified the installed
`790c63d70af66efd`, current `67797f99737744c2`, recovery
`f9cbab44a38847a8`, Ubuntu loaders and 589 unchanged workspace files.
No physical change, boot pending or new grant. The next step is a
separate attended native preparation and exact-stage VM check. The
Mac's same-boot transition and pointer equality are still unknown.
Two matching endpoints cannot establish table contents, continuous
protection, attribution or SSD DMA completion. Preserve all hardware
restrictions from the preceding scope.

### Attended VT-d pair prepared · 2026-12-26

Private stage `efi-pair-7534b4cd6`, source `7534b4cd6`, release
`54ffefa42a092837`. The default Limine binary matches the preceding
trial. All four load segments and the entry point match the tested
native ELF. The staged observer and Ubuntu EFI loaders held the foreign
PCI refusal in Q35. GRUB cleared the selection, held a missing observer
and reached the default on manual guest restart. A direct guest boot
of the paired kernel halted on the foreign platform. Both synthetic
paired receipts verified again.

The unprivileged GRUB probe warned about raw partition access. The
Ubuntu UUID, environment file and empty selection agreed. Recheck
privileged GRUB and offline USB allocation at launch. Desktop, recovery,
Ubuntu loaders, 589 USB files and PCI inventory passed the dry run.
Reuse only the archived photo trial slot at installation. Projected
EFI reserve 32.39 MiB. A disposable copy restored successfully after
each of three injected write failures.

No installation or pending selection at preparation. Leave AC and USB
connected. On success expect one three-snapshot session followed by
Ubuntu. On a stop photograph the full screen before manual restart.
After return verify the new boot, release and USB with the staged
`verify-return.py`. Require both status endpoints and table pointer
equality before recording a match. No new hardware authority.

### Physical VT-d pair verified · 2026-12-26

Source `7534b4cd6`, release `54ffefa42a092837`, private archive
`efi-pair-7534b4cd6`, session `session-0006638e7f32d298-00`.
The [same-boot comparison](macbookpro12-1-early-ownership.md)
verified GSTS `0xc3000000` before Limine and `0x41000000` in the
early kernel. Both full pointer values matched by digest. DMA
translation and interrupt remapping were off at kernel observation.
All seven archived VM cases replayed. The physical endpoints matched
the default case with the same loader binary.

All 27 EFI handles were released. The graphics fingerprints matched,
all 4,127 observation windows closed and the remapper window was
unmapped. Both AHCI samples showed running command and receive engines
with no issued or active command. The inherited buffers remained
reserved. Wi-Fi remained fenced. No peer writes or grants recorded.

All three USB snapshots passed validation and archived replay. Only
the workspace index changed among 589 prior files. Ubuntu boot ID
changed, the one-shot cleared and Ubuntu loaders, current and recovery
verified. Automatic return assumed per operator instruction. No boot
pending. Next qualify read-only inspection of the SSD translation
context and table lifetime in simulation. Leave Keep IOMMU confined
to the VM. No SSD completion, GPU ownership or new permissions inferred.

### SSD context simulation scope · 2026-12-26

At `cf5136a85` with main `df3c86d9c`, use the archived paired
observation and synthetic legacy tables under `tools/pro121_early`
to check the two SSD buffer mappings, shared table reachability and
page lifetime across handoff. Compare against the existing peer
table builder as a host fixture. Reject missing pages, unsupported
formats, permission loss, aliasing and stale reservations. Archive
evidence locally. No physical table reads, boot, kernel or loader
changes, device access or new authority.

### SSD translation and allocator replay · 2026-12-26 · host only

At `3ce2d7491` the [SSD context model](macbookpro12-1-early-ownership.md)
replayed the sealed paired archive and rejected changes to the receipt
and each snapshot. The observed 1,280 bytes on two pinned pages supply
the input addresses. Every table, permission and lifetime is simulated.

The narrow layouts used seven and twelve total table pages and covered
only one or two of 25 inventory candidates. The identity control used ten
pages and exposed the buffers to the other 24 candidates. All 240 table
lifetime faults were rejected. Twelve host PMM boots showed that putting
a root or interrupt table in the allocator's first usable range can
overwrite it while leaving reserved tags and intact SSD pins. This is a
counterexample in RAM. The Mac's physical tables remain unidentified.

Normal and sanitizer fixture results agreed. The early ownership suite
passed for both queue states. Private evidence in `ssd-context-cf5136a85`.
No installation, hardware changes, new authority or pending boot. Next
test an EFI reservation list against loader allocations and early memory
map changes before PMM initialization, in simulation. Keep the shared
unit unchanged, Wi-Fi fenced, SSD running and native GPU takeover blocked.

### Inherited table reservation scope · 2026-12-26

At `e422ae002`, main `df3c86d9c`, test whether every discovered
translation and interrupt page remains outside loader and allocator
use. Extend only the Pro host fixtures and add a disposable Q35 test
under `tools/pro121_early`. Use the existing synthetic peer tables,
pinned Limine and kernel memory allocator. Compare an independently
held EFI reservation with missing, conflicting or stale coverage.
Require refusal before allocation on any bad kernel handoff. No
native reads, remapper commands, installation or reboot.

### Pre-allocation reservation simulation · 2026-12-26

At `ce88205fc` the [host and Q35 checks](macbookpro12-1-early-ownership.md)
used the archived two-requester example. The host rejected 576 injected
reservation faults over six boundaries. The sanitized fixture and full
early ownership suite passed, including both blitter states.

The first guest stalled during EFI path lookup and was stopped before
the loader test. The bounded Air fixture path routine resolved it.
KVM and TCG each ran three cases with identical final binaries and
the loader from `54ffefa42a092837`. In the protected case the synthetic
producer owned twelve NVS pages before loading Limine. EFI refused
three conflicts. All bytes survived PMM startup and 245 allocations.
A missing interrupt-page reservation and a changed peer table each
stopped the guest before allocator initialization.

Private evidence in `ssd-reserve-e422ae002`. The guest had no active
remapper. Its expected table list was fixed. These results do not
identify the Mac's table pages, their owner or uninterrupted protection.
No physical changes or boot pending. Next simulate classification of
the existing root and full interrupt table extent against EFI memory
descriptors without dereferencing either. Keep all native safeguards.

### EFI table extent classification scope · 2026-12-26

From `17747c1ff`, main `df3c86d9c`, simulate checking the full
legacy VT-d root page and IRTA extent against EFI descriptors.
Use only synthetic register values, host fixtures and disposable
guest maps under `tools/pro121_early`. Check ambiguity, descriptor
attributes, address width, split coverage, size and repeatability.
No table access, native code path, hardware changes or boot selection.

### Descriptor-only VT-d simulation · 2026-12-26

At `247bfd7b8`, all nine [metadata tests](macbookpro12-1-early-ownership.md)
passed in Debug and ReleaseSafe. They cover 32 size and EIME combinations
and sweep one-page gaps, mixed types and attribute changes across all
256 interrupt page positions. An extra fixture replay initially hit a
Zig test formatter error. Field comparison fixed the test build.

KVM and TCG each compared two Q35 OVMF maps. Both classified the
synthetic root as NVS and all 256 interrupt pages as conventional,
detected a one-page hole above guest RAM and refused a changed
descriptor boundary. No target pages were read or allocated.

The previous layout replay also showed identical summaries when ten
subordinate translation pages lost NVS coverage in a separate pair.
This diagnostic cannot establish ownership or safe reuse. The real
Mac's descriptor types and interrupt table size remain unknown.

Private evidence in `vtd-map-17747c1ff`. No physical trial, installed
changes or pending one-shot. Next test pairing the descriptor report
with the existing pre-Limine observer in a VM, retaining redaction,
an attended stop on failure and all native safeguards.

### Pre-Limine descriptor integration scope · 2026-12-26

From `98544f446`, main inspected at `1be3c6092`. Connect the descriptor
classifier to the guarded legacy pre-Limine sampler in a separate
terminal diagnostic under `boot/pro121-handoff` and `tools/pro121_early`.
Test the bracketed maps, redacted output and stop path in disposable
guests. Keep the fixed read budget, existing boot profiles and hardware
fences. No table dereferences, native staging or reboot.

### Terminal descriptor integration · 2026-12-26 · VM only

At `a0aee6afc`, the [separate observer](macbookpro12-1-early-ownership.md)
passed all 19 host tests, including 26 cases for the new path.
The original legacy and descriptor suites also passed independently
on host and KVM (18 and nine tests respectively).

Initial KVM reports passed. The first TCG run timed out at 90 seconds
in the first modeled graphics survey. A separate CPU-model probe
was stopped after reproducing the slow survey. The final harness
uses ReleaseFast for the VM observer, the existing 360-second TCG
test allowance and two full graphics walks. The native image was
compiled in ReleaseSmall only. No installed profile was replaced.

Both KVM and TCG ran the same two final vectors through GRUB.
Each verified real guest EFI maps before the synthetic Pro checks.
Four RAM controls, 30 register words and three platform checks
produced the expected 1/1 root and 256/256 interrupt coverage.
Changing one descriptor flag produced `DescriptorDrift`. Both
messages stayed visible on the serial terminal for 12 seconds.
The loader from `54ffefa42a092837` was loaded but never started.

Private evidence in `vtd-observer-98544f446`. No pending reboot or
hardware grant. Neither table was dereferenced. Actual Pro descriptor
types, size and subordinate page ownership remain unknown. Next
prepare an attended read-only photo trial with exact-stage rehearsal
and the existing independent fallback. Keep native safeguards.

### Attended descriptor trial preparation scope · 2026-12-26

From `d4e908359`, main inspected at `1be3c6092`. Prepare the terminal
EFI map diagnostic and validate its storage footprint, exact staged
refusal, synthetic results and manual recovery before native use.
Bound any packaging changes to the Pro observer and fixtures. Reuse
only the archived paired trial slot with its existing EFI reserve.
No installation, boot selection, table access or hardware change
during preparation.

### Attended descriptor trial ready · 2026-12-26

Release `68b5ec7cc315e53b` at `e51b27d21` is staged locally only.
Private evidence and launcher in `efi-descriptors-d4e908359`.
The kernel and Limine match paired release `54ffefa42a092837`.
Only the observer and release-specific configuration change in
that archived trial slot. Keep Home `67797f99737744c2`, recovery
`f9cbab44a38847a8` and Ubuntu as default. The dry run projects at
least 32.38 MiB free. No installation or pending one-shot.

The first image exceeded the available margin. A dedicated PE
section now reserves all 2,236,520 scratch bytes without initial
file data. Two builds of the native inner image matched. Section
layout checks and 19 host tests passed. KVM and TCG verified the
entire scratch area, OVMF maps, full synthetic report and drift stop.

The exact staged observer refused Q35 at PCI inventory as expected.
GRUB held both the refusal and missing-image failure. The next
manual VM start reached the default entry. Direct kernel entry
halted. Copies of this unit's Ubuntu loaders verified the same
photo hold and one-shot clearance with the native image and both
synthetic vectors. The first synthetic transcript parser counted
the instructions as a result. Checking the EFI exit message
separately fixed the rehearsal without changing the stage or menu.

Two interrupted slot writes restored the original files in local
tests. The dry run verified all 592 USB files, recovery copies and
PCI inventory. Unprivileged GRUB device warnings matched the prior
run after accounting for disk naming. The environment file and
GRUB listing both showed an empty next entry. Privileged checks
remain in the launcher.

On operator launch keep AC and USB attached. Capture the entire
stop screen including the release and both rows or refusal before
powering off and restarting manually. No desktop or USB session
is expected. Run `python3 -IB verify-return.py` from the private
directory on return and review the photo separately. No table
reads or grants. Keep all native safeguards.

### Descriptor trial return · 2026-12-26 · recovery verified

For `68b5ec7cc315e53b`, Ubuntu has a new boot ID and the GRUB
one-shot cleared. All four installed files match the staged release.
The Ubuntu loaders, Home and independent recovery copies verified.
All 592 USB files match the preflight snapshot. No kernel log was
expected from this terminal profile.

Private recovery evidence is in `efi-descriptors-d4e908359/return-recovery.json`.
The screen result is outstanding. Clearance alone cannot establish
which observer step ran. Preserve the photo and check the release
and both rows with `python3 -IB decoder.py` on a complete `photo.txt`
or record the exact refusal. No native grants or further boot pending.

### Descriptor photo repeat prepared · 2026-12-26

The first screen was unavailable. The later USB session was Home
`67797f99737744c2` with a boot and exit log, separate from the
terminal trial. It reported `desktop_ok=0 cleanup_ok=1`. Preserve
it as an incomplete desktop run. The only prior file changed was
the workspace index. The repeat baseline has 594 files.

At `9a170e41b`, main inspected at `4812caf8e`, verified the installed
`68b5ec7cc315e53b` observer and menu against the original exact-stage
VM evidence. Private repeat handoff in `efi-map-repeat-68b5ec7c`.
The dry run and six mock selection and rollback checks passed. Ubuntu
blocked privilege elevation from this session. The operator command
`sudo python3 -I rearm.py --run` selects the installed entry once
without replacing the payload or menu. No pending selection at handoff.

On return use `python3 -IB verify-return.py` in the repeat directory,
then review the photo of the full result or refusal. Keep both
attempts separate. No new USB log expected and no hardware grants.

### Descriptor photo repeat verified · 2026-12-26

The repeat photo matches `68b5ec7cc315e53b`. Both pre-Limine samples
agreed. The root and interrupt-remapping table each occupied one
4 KiB page with complete coverage by one EFI descriptor per range.
Both rows showed `T=0001` (bit 0, `EfiReservedMemoryType`), common
attributes `0xf` and no variation. The interrupt table reported
`IR=4096B EIME=0`. The observer read no table contents and issued
no grants. The intentional EFI abort held the result in GRUB before
Limine started.

The repeat collector verified a new Ubuntu boot, cleared one-shot,
installed payload, Ubuntu loaders, Home, recovery and all 594 unchanged
USB files. The photo, decoded rows and return record are private in
`efi-map-repeat-68b5ec7c`. No boot pending.

Next, replay EFI type 0 through the pinned Limine memory map conversion
and early SrvrOS allocator using synthetic pages. Check both ranges
through reclamation. This observation leaves subordinate table coverage,
post-exit protection and DMA completion unresolved. Keep all gates closed.

### EFI type 0 reservation replay scope · 2026-12-26

From `4dc6ccedb`, main inspected at `4812caf8e`. Extend only the
Pro host and disposable Q35 fixtures under `tools/pro121_early`.
Check whether the pinned loader and production PMM preserve both
reserved pages and how an unreserved child affects the handoff.
Compare synthetic bytes independently of allocation tags. Stop
on any unexplained map or content change. No native work or grants.

### Type 0 reservation replay and child coverage · 2026-12-26

Replayed the two photographed descriptor rows for `68b5ec7cc315e53b`
using synthetic addresses. All six [guest cases](macbookpro12-1-early-ownership.md)
agreed under KVM and TCG. Pinned Limine `5be26a73d` delivered reserved
memory for EFI type 0. The actual PMM kept all twelve synthetic pages
reserved. External guest RAM checks matched all bytes before PMM,
after startup and after single-page and contiguous allocation and reuse.

The first Zig build caught a shadowed name. The first KVM child control
stopped before PMM as intended but contradicted the expected map type.
Limine delivered bootloader-reclaimable for loader data. Corrected the
expectation and required both endpoints reserved and the exact child
reclaimable. Both the SSD context and peer leaf controls stopped there.

Sanitized host replay passed 32 PMM boots and the paired archive check.
The current PMM leaves reclaimable pages alone. In ten separate usable
controls an individual child was allocated while both endpoint pages
stayed intact. Scattered children passed the positive hold and all
300 injected faults were refused. The endpoint report alone cannot
establish coverage of the real tree.

All ten descriptor tests passed in Debug and ReleaseSafe.
The full early ownership suite passed with the blitter disabled
and enabled-empty.

Private evidence in `type0-4dc6ccedb`. No physical boot or installed
changes. Next investigate firmware allocation records for independent
evidence of the shared unit's complete child page set and lifetime.
No native table reads, VT-d activation, GPU reset or retirement.
Keep the SSD running, USB timing unchanged and Wi-Fi fenced.

### Firmware allocation provenance scope · 2026-12-26

From `081a1afab`, main inspected at `5a55babc6`. Trace table lifetime
in archived firmware modules and compare the allocation pattern with
pinned Limine and the production allocator using only disposable
guest memory. Limit changes to Pro fixtures and records. Stop short
of native table access, activation or changes to the boot path. Keep
firmware images and disassembly in private evidence storage.

### Firmware table lifetime findings · 2026-12-26

The [offline review](macbookpro12-1-early-ownership.md) matched
three archived Apple firmware images, the Pro DMAR and the earlier
paired return. The PCI driver candidate allocates the root and
interrupt table as reserved memory, a contiguous 256-page context
array and on-demand translation pages as boot services data. Its
exit callback can request translation and interrupt remapping off
on the shared unit or clear root presence depending on policy.
The AHCI driver has a conditional pass-through request path. The actual writer, SSD context and full native
allocation list remain unobserved.

In KVM and TCG the default loader passed two reserved and 299
bootloader-reclaimable synthetic pages to the guest. The initial
classification run found no free child pages. Both final replays
preserved all 301 pages across PMM startup and 301 allocations.
All six earlier Q35 reservation controls passed again under KVM.
Private receipt checks, replay binaries and reports are under
`efi-tree-081a1afab`. No additional BIOS read or reboot needed.

Next qualify a read-only identity check for the PCI provider and
its policy interface. Keep all native grants closed. No table reads,
GPU reset or retirement, VT-d changes or storage interruption.
Preserve USB timing and the Wi-Fi fence.

### PCI firmware policy observation scope · 2026-12-26

From `f453e1d0b`, main inspected at `7bc67a9c2`. Prepare a separate
attended pre-Limine EFI profile under `boot/pro121-handoff`. Correlate
the SSD's PCI I/O dispatch with the PCI image and installed protocol,
then check the policy provider and its exit selector twice. No calls
through either new interface, no table reads or changes, no storage
operations or grants. Verify refusal and photo hold in disposable
Q35 before offering a one-shot launch. Preserve Home and recovery.

### Attended PCI exit policy trial prepared · 2026-12-26

Source `a9eb400e6` on `device/macbookpro12-1/home-acceptance`, release
`be25b1f1502e46d2`. The [observation procedure](macbookpro12-1-early-ownership.md#pre-limine-pci-policy-observation)
checks two provider images, the SSD's PCI I/O dispatch and two
samples of the exit selector before starting Limine. No request to
Map, Unmap, change translation or invoke an Apple policy method.
The inherited storage engine, USB timing, Wi-Fi fence and existing
GPU restrictions remain unchanged.

* All 14 host checks passed. A separate private replay also matched
  both archived Apple driver tables after relocation, including
  the SSD dispatch offsets. The receipt audit reproduced exactly.
* Under Q35/KVM the exact image rejected foreign PCI hardware and
  held for a photo. Default boot worked after manual restart. A
  missing observer also held. The unchanged kernel tested separately
  reached its expected halt. With the installed Ubuntu shim and GRUB
  in a disposable guest, the exact refusal and both OVMF controls
  held and cleared the selection. The stable synthetic control showed
  bits 0. A change in bit 2 produced PolicyDrift despite unchanged low
  bits. Neither control measured Apple hardware.
* Local slot replacement and restoration passed, including both
  injected write failures and rejection of an extra file. Preflight
  verified Home `67797f99737744c2`, recovery `f9cbab44a38847a8`, the
  previous descriptor slot, all 594 files on `8adf57e0` and the PCI
  inventory. Projected EFI reserve 32.38 MiB. The same unprivileged
  GRUB disk warnings as the previous trial accompanied an empty
  next entry, independently checked in the environment file.

Private stage and evidence in `efi-policy-f453e1d0b`. No installation
or pending selection at preparation. The trial always stops for a
full-screen photo and manual restart. On return verify the launch
receipt, installed payload, Ubuntu, recovery, selection clearance and
USB, then correlate the photo with the full release. No kernel log
expected. Live identity, selector and actual exit behavior remain
unconfirmed. Even a matching photo cannot establish execution of
the callback or DMA completion. No ownership grant.

### PCI provider and selector observed · 2026-12-26

The photo for release `be25b1f1502e46d2` from `a9eb400e6` matched the
installed observer and reported two consistent samples. The Apple
PCI provider was active, both SSD PCI I/O methods matched, and OS
Info v3 reported selector bits 0. This predicts a request to disable
DMA translation and interrupt remapping if those inputs persist.
The EFI application returned deliberately and GRUB held for the
photo. The [observed result](macbookpro12-1-early-ownership.md#native-pci-policy-result-2026-12-26)
does not identify the writer in the previous paired boot.

Ubuntu returned on a new boot with the one-shot cleared. The launch
receipt, all four trial files, Ubuntu loaders, Home and recovery
matched. The first collection found no workspace volume. Ubuntu
logged repeated descriptor timeouts at hub port `1-2.1`, followed
by enumeration failure. The photo, transcription and initial failure
are preserved under `efi-policy-f453e1d0b`. After reconnecting the
drive in the same Ubuntu boot, the collector verified USB workspace
`8ADF-57E0`. All 594 file paths and digests matched the preboot
snapshot, including `.srvros/meta`. The final receipt and archived
metadata passed independent verification. This closes the return
checks for `be25b1f1502e46d2`.
No Limine or kernel start in this observation, no VT-d table reads
and no ownership grant. Next test in simulation whether status can
be sampled after EFI exit before the loader changes remapping.

### Post-exit observation simulation scope · 2026-12-26

From `be170a74e`, main inspected at `45b12d762`. Use the existing
same-boot Q35 harness, a test-only EFI event and an external VM
breakpoint at the pinned loader's successful EFI exit. Compare
emulated firmware and loader changes with a complete access trace.
Only disposable fixtures and Pro tooling are in scope. No hardware
trial, installed boot changes, native grants or production changes.

### Successful EFI return observed in Q35 · 2026-12-26

Source `27c450e8a` on `device/macbookpro12-1/home-acceptance`, unchanged
pins and unmodified Limine v11.4.1. The [post-exit VM comparison](macbookpro12-1-early-ownership.md#q35-observation-at-successful-efi-return-2026-12-26)
distinguished three histories behind the same preboot and kernel
statuses. Both features were still on when the default loader alone
made the change. Both were already off for the simulated firmware
change. Only interrupt remapping remained on in the split case.

* All seven Q35 cases passed with full trace replay. A stale EFI
  map key forced an actual retry before measurement. A temporary
  disable and restore was visible only in the trace.
* The replay rejected 420 bad reads, six altered records and 12
  damaged or substituted logs. A separate host check replayed all
  seven captures through the shared C sampler and rejected 210
  single-word changes. The prior seven Q35 comparison cases and
  existing host tests passed again without the new probe.
* Evidence and exact pins are local under `efi-boundary-be170a74e`.
  The test uses a paused virtual CPU and reads the emulated unit
  through QTest. No physical EFI installation, selection or reboot.
  No native remapping, GPU, storage, Wi-Fi or USB changes.

Next qualify a loader-side diagnostic in simulation, including
register access and a reserved handoff record. Repeating the
installed observer cannot capture this point. The Pro's actual
writer, DMA completion and continuous protection remain unresolved.

### Loader observation scope · 2026-12-26

From `9f729855e`, main inspected at `11206fad6`. Build a separate
diagnostic from Limine v11.4.1 sources in disposable storage. Validate
the post-success read, a reserved same-boot record, refusal paths
and handoff to the Q35 kernel against the external VM trace. Work
is confined to Pro test tooling and the unit record. Preserve the
pinned production loader, boot selection and hardware safeguards.

### Loader observation results · 2026-12-26

Source `6915ff963` on `device/macbookpro12-1/home-acceptance`.
The [Q35 loader diagnostic](macbookpro12-1-early-ownership.md)
and clean rebuild matched byte for byte. Exact pins, outputs, checksums
and traces are local under `efi-loader-9f729855e`.

* All 14 VM cases passed. With EFI starting at `c3000000` and kernel
  at `41000000`, the loader distinguished both active, both inactive
  and only interrupt remapping active at the successful return. The
  retry sampled only after success. A control without debugger stops
  reproduced the default result. A temporary disable and restore was
  invisible to all three snapshots.
* All six refusal cases passed, including restoration after an identity
  mismatch. Host checks rejected 768 bit flips, 12 invalid records with
  recomputed checksums and 46 altered observations or logs. The original
  pinned loader passed a fresh VM regression. Production boot files and
  selection remain unchanged. No physical trial or hardware changes.
* Next qualify CPU mapping and cache attributes across EFI exit for
  the Pro's shared unit. The VM addresses and scratch allocation are
  specific to Q35. Keep the physical SSD running, Wi-Fi fenced and
  native VT-d changes, GPU reset and retirement blocked.

### Inherited CPU mapping scope · 2026-12-26

From `1ce540032`, integration baseline `11206fad6`. Qualify a
read-only CPU mapping and cache inventory for the Pro shared unit.
Use host and OVMF tests before preparing an attended EFI stop. Limit
changes to the Pro observer, tests and unit notes. Inspect CPU paging
metadata only. No remapper access, loader policy changes, VT-d table
walks, device writes or automatic reboot. Keep installed recovery.

### CPU mapping trial prepared · 2026-12-26

Source `f1d66a4ae` on `device/macbookpro12-1/home-acceptance`.
Local release `ea9dc4520d578548` in `efi-cpumap-1ce540032`.
No physical install, one-shot selection or reboot. Current
`67797f99737744c2`, recovery `f9cbab44a38847a8` and workspace
`8ADF-57E0` verified. Prior policy receipt `be25b1f1502e46d2`.

* Host checks passed all three leaf sizes, permission propagation,
  cache selection, mixed aliases, drift and 16 refusals.
* KVM/OVMF refused full CPU map continuity despite unchanged CPU
  controls. Tracing confirmed 40 permission changes at guest RAM
  pages `1fac5000` through `1faec000`. A fresh double walk after exit
  matched the summary for the Pro address. Pre-exit OVMF showed
  one writable supervisor 2 MiB identity leaf with MTRR/PAT/effective
  types 0/6/0. These observations apply only to the VM.
* Exact stage, manual restart, missing observer, kernel halt,
  Ubuntu shim and GRUB checks passed. The native build rejected
  foreign hardware. A fixture using real OVMF CPU tables displayed
  the expected census and the invalid-map control stopped. Both
  simulated slot write failures restored the prior diagnostic.
* The attended trial stops before Limine. Keep AC and USB attached,
  photograph the complete result or refusal, power off manually and
  restart Ubuntu. Use the local checkpoint and return verifier.
  Require fresh CPU mapping evidence across exit before considering
  a physical register read. No GPU, remapping, SSD or Wi-Fi grants.

### Native CPU mapping return · 2026-12-26

The photo for `ea9dc4520d578548` matched the attended trial built
from `f1d66a4ae`. Ubuntu returned after the intended GRUB photo stop.
Verified a new boot, cleared selection, Ubuntu loaders, installed
payload, current and recovery images and all 594 workspace files
including metadata. The local receipt, photo and replay are under
`efi-cpumap-1ce540032`.

* Two matching pre-Limine walks made 132 table visits each. Two CPU
  mappings covered the shared unit page, one at its identity address.
  Both were effectively UC. The identity mapping used a 2 MiB leaf,
  supervisor writable and executable, with CR0.WP set, PAT index 0,
  and MTRR/PAT/effective types 0/6/0. The UC slot mask was `0x08`.
* The second mapping contributed to the counts only. A host replay
  with synthetic tables reproduced all displayed fields for each of
  the eight possible W/U/X combinations on that mapping. The replay
  demonstrates ambiguity and does not reconstruct the Pro's tables.
* The observer stopped before Limine. No VT-d registers or VT-d
  tables were read. The next inventory should distinguish both CPU
  paths, including their leaf sizes, permissions and PAT selectors.
  A post-exit access decision still requires fresh evidence after
  successful EFI exit. No ownership, DMA completion or write grant.

### CPU alias inventory scope · 2026-12-26

From `5e1628f1a`, main inspected at `936265a67`. Extend the Pro
EFI CPU walker to distinguish the identity and alternate mappings
by canonical address, inherited permissions, leaf size and cache
selector. Compare both walks and exercise the report with synthetic
tables and the existing VM controls. Prepare a pre-Limine attended
photo stop only. Preserve loader policy, recovery and all device
restrictions. No remapper reads, page-table edits or post-exit grant.

### CPU alias trial prepared · 2026-12-26

Device branch `device/macbookpro12-1/home-acceptance` source
`b04e03a3d`, staged release `661700fe5f1b3bae`. Local evidence and
checkpoint in `efi-alias-5e1628f1a`. No install or reboot performed.

* Host and decoder covered 768 synthetic combinations each. The first
  zero-address fixture accidentally retained another path. The walker
  refused it. Removing those stale test entries gave the expected
  result. Extra-alias refusal, permission drift, address zero and
  15 invalid photo transcriptions passed. The separate KVM exit
  regression again rejected full-map continuity on 40 changes.
* Exact staged EFI refused foreign hardware as expected. The VM
  reported the live OVMF identity mapping and separately showed both
  records and their checksum using a synthetic high-half alternate
  in the MODEL profile. Invalid memory map and missing observer tests
  held for a photo. One-shot clearance and manual restart passed.
* Dry run verified standard `67797f99737744c2`, recovery
  `f9cbab44a38847a8`, Ubuntu loaders, prior CPU mapping receipt, PCI
  inventory and workspace `8ADF-57E0`. Temporary installation tests
  verified rollback after both injected write failures. The launcher
  rechecks the 32 MiB reserve before replacing the prior diagnostic.
* Photograph the entire ALIAS block including CRC or any refusal and
  manually restart. Check the release, both mapping rows and cache
  results against the photo with the local decoder. The VM address
  is synthetic. No native alternate address is known yet. No VT-d
  access, device changes or post-exit authority.

### Native CPU alias return · 2026-12-27

Release `661700fe5f1b3bae` from `b04e03a3d` returned after the
attended GRUB stop. The complete physical ALIAS report matched
CRC32 `ddfe1e54`. Verified the fresh Ubuntu boot, cleared one-shot,
Ubuntu loaders, installed release, both standard and recovery
payloads and all 594 workspace files including metadata. The local
`efi-alias-5e1628f1a` directory holds the photo, decoded report,
receipt and host replay.

Two matching pre-Limine CPU walks each visited 132 tables and found
two mappings of physical page `0xfed91000`. The identity address
`0x00000000fed91000` and alternate `0xffff8000fed91000` use 2 MiB
leaves. Both have WUX 101 (writable, supervisor-only, executable),
PAT index 0 and MTRR/PAT/effective types 0/6/0. Both are effectively
UC. CR0.WP was set and the UC selector mask was `0x08`.

The paging indices were (0, 3, 502) and (256, 3, 502), each with
offset `0x191000` in the leaf. A RAM replay reproduced the same
report with either shared or separate lower paging structures.
This evidence establishes the CPU permissions and cache selections
at those samples only. No VT-d registers or tables were read.
Limine never started. No hardware permissions were granted.

Next test fresh validation of both paths at successful EFI return
in a VM, including loss of either path, altered permissions, changed
cache selection and extra aliases. Keep physical post-exit register
access blocked pending that qualification and live mapping evidence.

### Paired CPU paths at EFI return · scope · 2026-12-27

From `c9517b112`, main inspected at `cdd4ded7d`. Exercise both
observed 2 MiB paths across a successful EFI exit in disposable
single-vCPU KVM guests. Test permission, cache and alias changes,
retain the independent whole-map check and report no grants. Limit
changes to the Pro VM fixture, tests and notes. Use only private guest
pages for injected changes. Preserve native boot files, recovery,
scheduling, USB timing, storage and the Wi-Fi fence. No remapper or
GPU access, physical install or reboot.

### Paired CPU paths at EFI return · VM results · 2026-12-27

Tested `7a887a4b7025f6ea7e2fdfb9690aa39f4df4f2c5` on
`device/macbookpro12-1/home-acceptance`. Private logs, replay and
checksums are in `../hardware-macbookpro12-1/efi-pair-exit-c9517b112`
relative to the repository. The [guest and replay procedure](macbookpro12-1-early-ownership.md)
ran in 19 isolated single-vCPU KVM guests.

All 38 pre-exit walks matched the two addresses, leaf sizes, WUX,
WP and selected cache fields from the Pro's `661700fe5f1b3bae` photo.
The full UC mask differed (guest 0x88, Pro 0x08). Both unchanged
controls kept the pair across EFI exit with shared and separate
lower tables. All 16 observable changes were rejected, including
permission changes, selector changes with unchanged effective type,
lost, moved or extra aliases, a replacement table with identical
contents and a change between the two post-exit walks.

The remaining guest removed and restored the high alias within the
exit notification. Its endpoint pair still matched. No guest passed
whole-map continuity. All restored CR3, cleared the private pages
and reported zero grants. The first replay checker could miss a
damaged fingerprint when the two samples intentionally differed.
After adding a checksum and explicit disagreement checks, the final
replay rejected 2,603 single-word faults and 2,584 mutations with
updated checksums. The 768-combination host regression and original
single-path VM control also passed.

This standalone EFI test leaves continuous coverage, cached CPU
translations and DMA safety unproven. Next exercise the two-path
observer inside diagnostic Limine in a VM with device access still
blocked. No physical or remapper access was enabled. The installed
loader and GRUB configuration were unchanged, the one-shot was
clear and the Mac stayed in Ubuntu.

### Paired paths inside diagnostic Limine · VM scope · 2026-12-27

From `3a5a3a7a4` on the same Pro branch, extend the VM test to
Limine v11.4.1's actual EFI return site. Use a private loader build,
the same guest-only pair fixture, a disposable virtual disk and
the existing log validator. Terminate in the guest before loader
remapping policy or kernel entry. No hardware or installed boot
changes. Limit edits to Pro test tooling and notes.

### Paired paths inside diagnostic Limine · VM results · 2026-12-27

The guest from `cb8ce73f823d2d42a8d7d5fe75c3e913608aad6e`
on the Pro branch ran 19 times. The first command-line replay
could not import the local builder with isolated Python. Runner
`aa88eb813` fixed the import and replayed all records. Private
evidence is in `../hardware-macbookpro12-1/efi-pair-limine-3a5a3a7a4`.
The guest image SHA-256 was
`71f2fd032a1513f4f2c119c96f171c9c5ed8503ad88a2574176bc1872a8c9e46`.
CLI at RVA `0x1171a` led directly to the hook at `0x10fe0`.
The offline check rejected all 65 single-byte instruction changes.

All 76 decoded walks and 19 verdicts agreed with the standalone
guest. Both controls matched. The 16 observable changes were
rejected. Removal and restoration during notification again
escaped endpoint detection. All 19 refused whole-map continuity,
restored the guest root and granted no access. No physical changes,
reboot or pending one-shot. The production loader remains intact.

The next missing measurement is the actual Pro pair at firmware
return. A physical diagnostic must omit all synthetic table changes,
record only mapping evidence before loader policy, preserve recovery,
and retain a visible failure result. Keep post-exit VT-d access blocked.

### Attended CPU mapping check at EFI return · scope · 2026-12-27

From `e93cdd701` on the Pro branch with main at `cdd4ded7d`,
test whether both CPU paths match at successful ExitBootServices.
Limit edits to the Pro EFI observer, isolated test tooling and notes.
Use the pinned Limine exit sequence in a terminal diagnostic, omit
normal boot and policy code, preserve native device gates, avoid
all remapper accesses and leave the original tables untouched.
Display a photo record and hold for manual power off. Keep Ubuntu,
current Home and recovery intact. Rehearse before operator launch.

### Terminal EFI exit trial · ready for operator · 2026-12-27

Release `f1cd35289f44a14b` from `7c11767b3fb3739e95f8ccdd014ebc7ba16a7109`
on `device/macbookpro12-1/home-acceptance` is staged locally in
`../hardware-macbookpro12-1/efi-pair-native-e93cdd701`. The
[terminal procedure](macbookpro12-1-early-ownership.md) stops at
firmware return before starting the sibling loader. No kernel log
or automatic reboot is expected.

Host ASan/UBSan checks passed for both paths and refusal cases.
The first OVMF rehearsal refused an unexpected second GOP. The guest
uses both handles now, skipping a zero-sized absent backing only in
the fixture. Both Pro outputs must still match. KVM verified a single
OVMF alias and wider map drift, the invalid-key failure screen,
held screenshots, one-shot consumption and the exact native image's
foreign-device refusal. The missing-image case held too. Manual
guest restart reached the default entry. No physical acceptance yet.

The launcher dry run verified USB `8adf57e0`, Ubuntu, Home
`67797f99737744c2`, recovery `f9cbab44a38847a8`, PCI inventory,
the previous diagnostic archive and 32.25 MiB projected EFI free
space. GRUB used its partition fallback and returned an empty
next_entry. Local rollback passed both injected member-write
failures. Checkpoint saved, no install or selection made.

From that private directory the operator uses
`sudo python3 -I launch.py --run` in this Ubuntu session. Keep AC and
USB attached, photograph the entire stop panel including the CRC,
then power off and restart manually. On return run
`python3 -IB verify-return.py` and review the photo against the
checkpoint. Do not infer uninterrupted coverage or grant VT-d access.

### Terminal EFI exit trial · native return · 2026-12-27

Release `f1cd35289f44a14b` from `7c11767b3` completed the Pro
terminal observation. The photo's CRC `a2e2bfee` verified against
the staged decoder. The launch, exact installed payload and changed
Ubuntu boot ID matched the private receipt in
`../hardware-macbookpro12-1/efi-pair-native-e93cdd701/return.json`.

The two walks before exit and two immediately after successful return
agreed. RC and WALK were zero, PAIR and WHOLE were one. Each walk
visited 132 tables. The fingerprint was `2a347484b1ab8561` on both
sides with hardware accessed and dirty bits ignored. The sampled
SMI count stayed at 12. CR0.WP was set and the UC mask was `0x08`.
The identity and alternate addresses `0x00000000fed91000` and
`0xffff8000fed91000` retained their six checked slots, 2 MiB leaves,
supervisor writable executable permissions, selector 0 and
MTRR/PAT/effective types 0/6/0. Both were effectively uncacheable.

The one-shot cleared. Ubuntu loaders, current Home and recovery
matched their backups. All 594 USB files including metadata matched
the preflight hashes. Linux disk names changed on return. The EFI,
Ubuntu and workspace UUIDs still matched. The observer stopped for
a photo. Neither normal Limine startup nor the kernel ran.

This qualifies the sampled CPU paths for this terminal exit only.
The observer never accessed VT-d registers or tables. It did not
establish uninterrupted mappings, cached translation state, SSD DMA
completion or device ownership. No access was granted. Next compare
the terminal observer's admission checks with the actual loader path
in a VM before considering any physical register reads.
