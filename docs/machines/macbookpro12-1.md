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

### 2026-12-19 · Full Pro transfer simulation

Branch `device/macbookpro12-1/scanout-transfer` starts from main
`2b3ce19bacb8d4f4b01c71b0bb1fe43b8b719952`, independent of Home PR #671.
Scope covers the shared scanout transfer vector, the existing native
probe limit, host transfer and Pro lease tests and documentation. Run
the 4,160-page spare through one software transfer with synthetic
provider checks. Preserve all native ownership, submission, mapping
and DMA restrictions. No hardware trial.

The transfer now captures 4,160 original entries in one 16.25 MiB slot.
This adds 512 bytes of snapshot storage per transfer. The native
stolen-memory observation remains limited to 4,096 pages. The host
reservation test rejected 4,161 pages, each missing assurance and each
open obligation. All 51 aligned starts fit individually. All 2,601
overlapping transfer pairs refused the competing reservation, including
when the requester already held the display token.

The RAM lease used the shared transfer open, check and close operations.
The clean run posted the spare and then the inherited surface, retired
the spare reader and restored 4,000 pixel pages. All 160 non-image pages
remained unchanged. The 47 failure cases retained exclusion, including
a translation change at the last padding page during final validation.
Separate runs revoked the provider generation at each of 400 checkpoints.
Two deliberate transient writes escaped polling when the provider
silently restored both bytes and rights. This proves software exclusion
under the simulated provider contract only. The Pro still lacks a
hardware provider that excludes firmware and DMA for the entire lease.
No native flip, mapping change, GPU retirement or VT-d activation.

Validation at `8e8400bcd` passed the transfer suite, Pro slot ownership,
single lease, original-plus-one flip, post-exit baseline, Broadwell GGTT
and boot-stolen tests. The native probe object also compiled. The
stolen-memory fixture now models display pinning. Of ten probe tests,
nine passed initially. Two controls in the remaining test targeted an
unrelated deferral message and an obsolete preprocessor guard. After
scoping them to the stolen-memory branch, the full dispatch-controls
test passed separately. Address and undefined behavior sanitizers passed
the clean lease, entry 4096, final entry, retirement-tail drift and
checkpoint 400 cases.

### 2026-12-19 · Continuous protection investigation

Continue on `device/macbookpro12-1/scanout-transfer` at `304ff4d4e`
against integrated main `2b3ce19ba`. Limit the follow-up to host replay
of the archived EFI observation, coverage tests and the machine DMA notes.
Check the minimum graphics aperture, alternate register access paths and
translation-page sharing. Keep all hardware and production code unchanged.

The [hardware protection review](macbookpro12-1-vtd.md#continuous-protection-of-the-inherited-spare-after-the-transfer-expansion)
found no qualifying provider. All 51 slots remain addressable through the
minimum enabled aperture. Nine translation pages per slot do not exclude
aliases created elsewhere. The indexed graphics I/O path also needs
firmware exclusion. The archived EFI replay reproduced the prior result
with zero grants. All 13 host checks passed. Six altered copies of the
archived evidence were rejected, covering translation status, Wi-Fi fence,
SSD receive state, alias count, permission claims and missing observations.
No native change or reboot.

#### 2026-12-19 · Inherited scanline presentation scope

Start at `1f0806d3f`, fetched main `2b3ce19ba`, draft #672.
Use a separate diagnostic build of deskd, the graphics syscall and
the Pro upload observer to sample after composition and retry partial
damage once on the ordinary desktop pass. Reuse the inherited console
blit and existing matched pins. Check RAM replay and diagnostic linkage
before physical work. No change to production scheduling, USB, SSD,
Wi-Fi fencing, retirement, translation or plane state.

#### 2026-12-19 · One-pass retry on the inherited desktop

`make pro121-scan` builds a separate kernel and deskd. Neither Unified
Home nor the existing timing image enables the new path. Use the
unchanged production scheduler, service windows, IRQ, process and xHCI
objects. This image omits the timing worker and synthetic storage
competitor. No new waits, polling loops, dedicated callbacks, GPU
commands, remapping, plane writes or auxiliary framebuffer.

After Help first displays, exercise 96 ordinary invalidations at different
heights on the 1280 × 800 logical desktop. The existing compositor handles
the current scene, including any real damage. Restrict decisions to the
unfenced 2560 × 1600 inherited output at 2×. Compose the entire batch,
then ask the paired diagnostic kernel for a Pipe A line using the otherwise
invalid empty blit tagged `0x44534c31`. Only the current GUI writer with
the muted console can request it. The boot observer, supervisor-only
mappings, mode and sealed submission checks must pass. Discard a
frame–line–frame bracket spanning a frame change or over 5 µs.
An invalid leaf, mode or read stops sampling. A failed query or round
trip over 50 µs falls back to the ordinary blit.

Use the existing partial planner with 50 µs visibility allowance. If the
vertical span conflicts, consider the ordinary nominal 10 ms pass only
when both rounded endpoint predictions fit. Retain the entire damage
list before any upload. Merge new damage, compose again and sample
afresh. A second conflict falls back immediately. Never split a batch
between passes or count deferred work as painted. Full-frame damage
takes the ordinary path. No guaranteed dispatch, visibility or tear-free
claim. The scan report counts predicted fits, deferrals, recovered and
missed retries, fallback uploads, invalid samples and elapsed CPU
overruns. A recovered retry means a fresh fit, not panel confirmation.

Use `PYTHONPATH=tools python3 -m unittest test_pro121_partial test_pro121_upload test_pro121_scanline test_pro121_presenter test_pro121_ram`.
The RAM adapter covers all 1,646 positions with a 5 µs sample for
physical rows [320,640) at width 1,280. It defers 432 starts and
immediately admits 1,214. A repeat at the same conflicting line
uploads on the second pass. Additional cases cover merged damage,
unavailable and stale observations, frame edges, mode loss, failed
uploads and cleanup. Replay of session `000662dc6573df99-00`
reproduced the 29/1,928/245 µs cost inputs. Pins are SrvrUI
`4c05fc09c`, SrvrApps `0f24b0aac` and SrvrPorts `d1868d112`.

All 26 host tests passed. `make -j2 test-pro121-scan-vm` built and
verified disposable Q35 payload `423262a768d05a03` in temporary storage.
Help displayed, all 96 probes ran and all 97 unavailable observations
fell back without deferring. No damage remained pending. The saved
exit receipt, clean exFAT check, unmount and guest reset passed.
This VM checks the refusal path only. No native install or boot.
Next measure real fit, recovery, missed retry and CPU overrun counts
before considering a visual trial in Unified Home.

#### 2026-12-19 · Native inherited scanline trial return

Release `423262a768d05a03` from `636f7ad43`, session
`00066304187a13f0-00`. Help ran for 15.004 seconds. Of 96 redraws,
42 fit immediately and 54 (56.25%) conflicted with the predicted scan
window. All 54 fit after one ordinary desktop pass and a fresh sample.
The 150 decisions yielded 96 completed batches, zero fallback uploads,
invalid readings, CPU budget overruns, missed retries or pending batches.
The observer reported active, valid and clean. These unchanged-image
probes measure scheduling opportunities. They cannot show visible tearing,
panel visibility or the added latency of a retry under interactive load.

Desktop exit and cleanup passed. Ubuntu returned with the one-shot
consumed. The recovery release, Ubuntu loaders and three new session
files verified. The original collector stopped on a changed
`.srvros/meta` hash. The index contains the new session and all three
log entries. All 365 other existing files matched their preboot hashes.
Only an index hash was saved before boot, so a row-level comparison
is unavailable. The local collector now checks the index separately.

The blitter port stayed sealed with protected backing, no retirement or
grant. Both shared remapper observations showed translation off. Wi-Fi
remained fenced. Both AHCI observations showed running list and receive
engines with no issued or active commands. SSD reservations held, with
zero peer writes reported. Production scheduling and USB timing were
unchanged. Next measure elapsed deferral and visible motion on an
interactive workload before enabling this path in Unified Home.

#### 2026-12-19 · Interactive inherited presentation scope

Continue from the tested `e9ba0dae1` branch with main now at
`81de83248`. Keep the exact prior Pro kernel and pins. Limit work
to a separate deskd diagnostic, its build recipe, host and disposable
VM checks and return evidence. Compare ordinary and scanline-aware
motion for cursor sweeps and actual window drags. Record retry intervals
and operator observations separately. No production scheduling, USB
timing, GPU retirement, VT-d, SSD or Wi-Fi changes.

#### 2026-12-19 · Interactive motion trial prepared

`make test-pro121-motion-vm` pairs a diagnostic compositor with the
byte-identical scan kernel from `423262a768d05a03`. No synthetic
invalidations or additional waits. The banner introduces the comparison
for four seconds, then shows four ten-second rounds and three seconds
for release. Move the pointer across Help without pressing during
rounds 1 and 2. Drag the title bar horizontally during rounds 3 and 4.
Use similar speeds and avoid snapping. Compare visible horizontal splits
and perceived lag within each pair. Help closes automatically.

A uses ordinary presentation. B uses at most one retry. Count batches
by actual motion, with window displacement taking precedence over
pointer displacement. Other damage has its own row. Attribute a retry
to the first batch, even when more motion is merged. Elapsed times in
microseconds run from the start of the original line query to the
next query and through CPU upload return respectively. The latter
includes the second composition and the upload. Neither measures
input-to-photon latency. Zero retries means no retry time estimate.
Use `tools/pro121_motion.py` to validate the phase sequence, per-class
totals, latency sums and maxima against the overall scan report.
Record the operator's observations separately.

33 host tests passed with the same three pins as the scan trial.
Disposable Q35 payload `c771a4e287fbd802` recorded 24/24 pointer
batches and 23/24 displaced-window batches using monitor input. All
51 scan queries fell back as required without a physical panel.
Saved evidence, clean unmount and reset passed. Native measurements
and visual comparison remain pending.

#### 2026-12-19 · Interactive Pro motion return

Release `c771a4e287fbd802` from `455f44bc8`, session
`00066308d05d79e4-00`. All four rounds ran for approximately ten
seconds each. The ordinary rounds recorded 619 pointer batches and
263 displaced-window batches respectively. The latter also contained
220 pointer-only batches. The corresponding B rounds had 541 pointer
batches and 513 window batches. Different motion exposure prevents
a like-for-like throughput comparison.

| B activity | Deferred | Fresh fit | Fallback after retry | Mean / max to resample | Mean / max through upload |
| --- | ---: | ---: | ---: | ---: | ---: |
| Pointer | 29/541 | 29 | 0 | 10.002 / 10.203 ms | 10.043 / 10.244 ms |
| Window drag | 43/513 | 25 | 18 | 13.538 / 20.444 ms | 15.348 / 22.649 ms |

For deferred batches only, intervals start at the initial scan query.
Further motion merged into 28 pointer and 39 drag retries. The
10 ms prediction was closer for the pointer. The counters do not
separate the cost of new damage, recomposition and dispatch delay.
Across both B rounds, 592 batches fit and 462 used ordinary fallback,
including 444 without a retry. No invalid samples, pending damage or
recorded fit overruns. The aggregate fallback count is not split by
activity. The counters cannot establish visible tearing or end-to-end
latency. Keep this diagnostic out of production.

Exit, mapping cleanup and the four archived log hashes verified. Only
the metadata index changed among existing USB files. Recovery and the
Ubuntu loaders matched, and the GRUB environment showed an empty
one-shot entry. Both AHCI samples showed running engines with no
commands outstanding. The reservations held. Wi-Fi stayed fenced,
both shared remapper samples showed translation off and the blitter
port stayed sealed with no retirement or grant.

The operator found both pointer rounds fine with little difference
and saw little difference between the drag rounds. This trial showed
no clear visible benefit from retrying. Retain ordinary presentation.
For further drag work, distinguish immediate fallback reasons and
record damage dimensions and elapsed recomposition time before
changing retry policy.

#### 2026-12-19 · Drag retry investigation scope

Continue from `ae1661977` with fetched main `db4e238eb`. Limit this
study to host fixtures, saved motion evidence and this record. Exercise
the tested compositor's damage merger and planner in RAM. Compare smaller
updates under common scan deadlines. No kernel, desktop, scheduler,
device, USB timing or boot changes.

#### 2026-12-19 · Drag retry timing and strip sensitivity

The [replay](../../tools/pro121_drag.py) verifies the saved exit log
by digest and rechecks the motion counters. There were 43 drag retries,
39 with new motion and 18 misses. Therefore 14–18 misses had new
motion. Motion can stay inside existing damage, so this does not
prove growth. The retry gaps totalled 582,123 µs and peaked at
20,444 µs. At most seven gaps of 12 ms or more would allow a total
of only 7 × 20,444 + 36 × 11,999 = 575,072 µs. At least eight gaps
were therefore 12 ms or longer. Individual phases, geometry, timing
and outcomes were not paired in the native log.

The [RAM fixture](../../tools/test_pro121_drag.c) renders the real
desktop scene with synthetic clients at 2×. Help opens at (32,64)
with a 760 × 540 client. A 16 logical pixel horizontal movement merges
the old and new window damage and pointer into 784 × 593, including
frame and shadow. The planner covers physical rows [128,1320) and
budgets 3,321 µs. Sweep all 1,646 initial lines with a 5 µs query,
the existing 50 µs visibility margin and the nominal line clock.
Both rounded phases must fit for a successful prediction. Counts
describe possible phases, not a distribution of native drag events.

| Logical damage | Fits now | Retry candidates | Recover at 10 ms | 10.5 ms | 11 ms | 12 ms |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| 784 × 593 | 115 | 110 | 110 | 65 | 16 | 0 |
| 404 × 593 | 224 | 219 | 219 | 174 | 125 | 26 |
| 784 × 323 | 794 | 653 | 653 | 609 | 560 | 461 |
| 404 × 323 | 853 | 654 | 654 | 609 | 560 | 461 |

Even allowing every accepted first query age, ±50 µs of sample
placement uncertainty and the most favorable second age, no predicted
Help retry fits between 12 and 20.444 ms with unchanged geometry.
Separately, growing the retry rectangle from 784 × 593 to 800 × 605
reduces recovery at 10 ms from 110 to 79. Widening alone to 800 × 593
retains all 110 at that gap. These are independent mechanisms that
could account for misses. Assigning actual misses requires paired data.

All 35 complete partitions across seven scenes reproduced the full
redraw pixel for pixel. Copying only the two outer edges left 298,291
stale physical pixels even with the sparse text pattern. Smaller
windows really change less area. Slicing the same window still copies
all its pixels. Four top-to-bottom strips sharing one completion point
reduced immediate fits from 115 to 107 due to additional call costs.
With hypothetical independent strip visibility, each cumulative copy
deadline targets the same refresh and immediate fits rise to 337.
Charging an extra 500 µs reduces that to 288. No independent visibility
bound or native strip policy is established.

Keep ordinary presentation. A follow-up diagnostic should pair each
retry with both line samples, pre/post damage extents and cost, time
waiting versus recomposing, and the result of testing the original
rectangle at the new phase. This would separate timing misses from
damage growth without changing the rendering order or USB timing.

From the SrvrOS checkout run the host checks and archive replay.

```sh
make test-pro121-drag
python3 tools/pro121_drag.py ../hardware-macbookpro12-1/motion-c771a4e287fbd802/session-00066308d05d79e4-00/exit.log
```

#### 2026-12-19 · Paired drag retry instrumentation scope

From `4f40ebb7b` with fetched main `db4e238eb`, instrument the
motion-only compositor and its host/VM checks. Pair each deferred
drag with its second sample, damage and elapsed scheduler intervals.
Keep the prior scan kernel, production desktop, scheduling policy,
USB timing and device fences unchanged. Check the exact release in
a disposable VM before a one-shot interactive trial.

#### 2026-12-19 · Individual drag retry trial prepared

Keep the same 47-second A/B motion sequence. During B, a drag that
defers saves its query and the damage as seen by the planner. Trace
the ordinary one-tick sleep, subsequent desktop work and recomposition
separately with the existing current-thread scheduler interface.
Each interval reports elapsed, blocked and ready time. The residual
includes bookkeeping and interruptions. Gaps outside the three
intervals remain separate. Sampling adds overhead. No wait is inserted.

Compare the first and second lines, sample ages, horizontal bounds,
rounded vertical bounds, rectangle and row counts, bytes and cost.
Recheck the original geometry and budget against the second sample
after the upload decision. A miss where the original still fits
isolates the effect of damage on admission. Otherwise timing alone
was sufficient to miss with the original geometry. This comparison
cannot exclude indirect effects of growth on recomposition time.
Only capture retries originating in actual window displacement.
Buffer up to 160 pairs in RAM and print after the lifecycle worker
stops. Reject drops, incomplete traces, incoherent pairs, decisions
that fail independent replay and discrepancies with phase aggregates.

Run `make test-pro121-motion-vm` and
`PYTHONPATH=tools python3 -m unittest test_pro121_retry`.
Read a physical receipt with `python3 tools/pro121_retry.py EXIT_LOG`.
40 host tests passed including successful, timing and growth cases
and invalid receipt rejection. Q35 release `5582359366448342`
recorded 24 motion batches in each round, 52 expected fallbacks
and a valid ordinary sleep trace in phase 3. The saved logs, clean
unmount and guest reset passed. Q35 has no physical scan samples.
The scan kernel hash matches the prior native motion trial. Pins
remain SrvrUI `4c05fc09c`, SrvrApps `0f24b0aac`, SrvrPorts
`d1868d112`. Physical paired measurements remain pending.

#### 2026-12-20 · Native paired drag retry return

Release `5582359366448342` from `94b5e6c8a`, session
`00066309fc88f6d4-00`. Verified all 42 drag retries against the
motion totals and both scanline decisions. None dropped or pending.
Of 401 B drag batches, 22 retries recovered and 20 fell back. New
motion merged into 41 of the 42. The two invalid drag samples were
outside the coherent retry pairs. No fit overruns were recorded.

| Outcome | Pairs | Query gap | Sleep | Other desktop work | Recompose | Through upload |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Recovered | 22 | 10.03 | 0.81 | 0.06 | 9.13 | 11.88 |
| Original also missed | 18 | 20.07 | 9.18 | 0.06 | 10.80 | 22.28 |
| Growth decisive | 2 | 10.24 | 0.20 | 0.06 | 9.96 | 12.21 |

Values are mean elapsed milliseconds. About 0.024 ms per gap lies
outside the traced intervals. The 18 original misses all had gaps
of 18.565–20.638 ms. The other 24 had gaps of 9.658–10.640 ms.
The mean gap difference between original misses and recoveries was
10.04 ms. The sleep interval accounted for 8.37 ms and recomposition
for 1.67 ms. During sleep, blocked time averaged 9.090 versus 0.731 ms.
Ready time averaged 0.085 versus 0.073 ms. The main difference was
time blocked in the ordinary tick wait. The trace does not show
that scheduler dispatch was slow or isolate CPU time from interrupts.
Damage may also affect the time needed to recompose.

For pair 4, the top moved up eight physical lines and estimated cost
rose by 97 µs. Replaying either change alone still fit. Together they
missed. For pair 32 the rounded bottom advanced from 1528 to 1536.
At line 1531 that change alone disqualified the upload. Testing the
old shape with the new cost still fit. A narrower copy alone cannot
explain or resolve the long-gap group.

The dedicated B pointer round recovered all 49 pointer retries.
Keep ordinary presentation. Next test an offline prediction using
time to the next tick plus measured recomposition, and score false
deferrals and skipped recoveries against these pairs. This receipt
does not supply the tick phase at the original decision.

The saved exit and cleanup passed. Ubuntu and recovery hashes matched,
GRUB consumed the one-shot and the four session files verified. Only
the metadata index changed among the 373 previous files. The SSD
reservations held with both AHCI engines running, both remapper
samples showed translation off, Wi-Fi remained fenced and the GPU
submission port stayed sealed with no retirement or grant.

#### 2026-12-20 · Tick-aware drag prediction scope

Start at `bfa2b61a0`, fetched main `db4e238eb`. Replay the verified
42 drag pairs offline with estimated time to the next tick and prior
recomposition measurements. Compare false deferrals and lost fits.
No desktop, kernel, scheduler, USB, storage, Wi-Fi or boot changes.

#### 2026-12-20 · Offline tick and recomposition predictor

[Replay](../../tools/pro121_tick_retry.py) verifies the archived
`5582359366448342` exit digest and all 42 paired drag decisions.
The cohort consists only of updates the existing planner deferred.
The experiment can veto a retry, never admit a new one. Report lost
successful retries and retained failed retries separately. A fresh
line check would still be required before uploading.

The original tick phase is unknown. Use sleep trace start relative
to the first sample plus measured blocked duration as an optimistic
proxy for the wake edge. This includes bookkeeping, can reflect
other wakes and is available only after the decision. Model sleep
entry at first query age plus 5 µs. In the offset sweep, an edge at
or before sleep entry rolls to the following 10 ms tick. Estimate
recomposition by multiplying first damage bytes by median prior
recomposition time per byte. Add median remaining time after the
proxy wake, excluding recomposition. The first 21 samples give
1,522 µs per million bytes and 137 µs remaining. The tolerance test
keeps a retry if some gap in the stated interval fits both rounded
lines with a 50 µs sample age. The edge variant considers the adjacent
wake too within 250 µs of sleep entry, using ±1 ms tolerance.

In chronological replay the cost models retain the first retry and
learn only from previously retained samples. The frozen comparison
calibrates on the first 21 observed retries and scores the final 21
without updates. The latter contain only five successful retries.

| Filter | Kept of 22 successes | Avoided of 20 misses | Frozen kept of 5 | Frozen avoided of 16 |
| --- | ---: | ---: | ---: | ---: |
| Existing | 22 | 0 | 5 | 0 |
| Wake within 5 ms | 22 | 18 | 5 | 15 |
| Byte-scaled point estimate | 20 | 17 | 4 | 15 |
| Byte-scaled ±1 ms | 22 | 17 | 5 | 15 |
| Also consider adjacent wake | 22 | 15 | 5 | 13 |

The simple cutoff benefits from a gap in observed phases. All
recoveries had proxy waits of 89–1,753 µs, all timing misses
7,445–9,903 µs. Both damage-driven misses had short waits.
These results cannot predict live savings or subsequent input.

For each of the final 21 rows, sweep 100 phases in 100 µs steps.
Translate the observed second line by the change in wake time,
holding damage and post-wake work fixed. Score ambiguous rounding
separately. All 2,100 baseline cases agreed at both endpoints.
At zero phase error the half-tick rule retained 931 of 1,981
unhelpful retries, the ±1 ms filter 139 and the adjacent-wake
variant 184. All three retained all 119 modeled successes.
With a −250 µs error the ±1 ms filter kept 103 successes and
the adjacent-wake variant 119. At −500 µs the latter kept 103.
This is a sensitivity study on one session. The tolerances are
exploratory, not bounds. Next capture tick phase at decision and
compare predictions in observation-only mode on independent drags.
Leave production presentation unchanged.

23 host checks passed. Reproduce with the existing drag fixture.

```sh
make test-pro121-drag
PYTHONPATH=tools python3 -m unittest test_pro121_tick_retry test_pro121_retry test_pro121_drag test_pro121_partial test_pro121_scanline
python3 tools/pro121_tick_retry.py ../hardware-macbookpro12-1/retry-5582359366448342/session-00066309fc88f6d4-00/exit.log
```

#### 2026-12-20 · Native tick phase observation scope

Continue at `38af6d4ba` against main `db4e238eb`. Create a separate
motion diagnostic to retain existing tick service timestamps and pair
them with the retry decisions. Score frozen predictions off-device.
No live prediction feedback, scheduling changes, timer reprogramming,
USB timing changes, GPU retirement, VT-d transition, SSD or Wi-Fi work.
Use host tests and a disposable VM before the native one-shot trial.

The phase image retains up to 6,000 existing 100 Hz service timestamps
in RAM while deskd runs. Only the boot CPU handles the tick. After
desktop exit, the kernel emits absolute anchors and lossless hex deltas.
The desktop adds absolute query origins and the scheduler's tick counters
for each traced sleep, including the control sleep. Reject overflow,
inconsistent clocks, missing anchors or incomplete retry accounting.

Use the first scanline query's return time as the decision boundary.
Project the last serviced interrupt forward in 10 ms steps past estimated
sleep entry (query return + 5 µs). This measures software service phase.
The hardware deadline and any delay before interrupt service remain unknown.
Freeze the first 21 pairs from 5582359366448342 at 8631/5670496 µs per byte,
137 µs residual and 9223 µs constant composition for the median comparator.
The host compares each forecast to the first tick in the traced sleep,
the measured next-query gap and the actual retry fit. A crossed tick before
sleep is reported separately. The scheduler's maximum-ready wake field
may be zero and does not supply the forecast.

Only previously admitted retries have observable outcomes. Kept and
lost count actual recoveries, false and avoided count actual misses.
An avoided miss says nothing about visible tearing or the behavior of
an immediate fallback. No score affects a running desktop.

```sh
PYTHONPATH=tools python3 -m unittest test_pro121_phase test_pro121_tick_retry test_pro121_retry test_pro121_drag test_pro121_partial test_pro121_scanline test_pro121_upload test_pro121_cycle test_pro121_presenter test_pro121_ram
make test-pro121-phase-vm
python3 tools/pro121_phase.py /path/to/session/exit.log
```

52 host tests passed. Q35 release `b2915091e835a22f` passed with
24 events per round and 4,802 ticks. An archive repeat failed the
serial quiescence check due to interleaved UART output. A full rerun
with unchanged checks passed, saving 4,793 timestamps, a one-tick
control and a clean USB exit. Keep the VM's saved exit log as primary
evidence. Q35 refuses the real display probe and supplied no retry
pairs. Native outcome comparison remains pending.

#### 2026-12-20 · Native tick phase return

Release `b2915091e835a22f` at `dd0357985`, session
`0006630acfa7bf12-00`. Archived exit SHA-256
`0b734d56698bb5f674c1975c7aca3f7dbe678b7f01172181f948015c4cdea242`.
Ubuntu boot ID changed, EFI and recovery verified, no pending one-shot.
GRUB reported device lookup warnings and the environment showed an
empty next_entry. Only workspace metadata changed among existing files.
SSD engines remained running in both checks. Wi-Fi fenced, translation
off, GPU retirement and mapping writes zero. The exit log alone cannot
confirm whether Ubuntu returned automatically.

The operator reported visible tearing while the desktop remained
functional and responsive. The report did not identify a specific
round or update. Tear-free presentation remains unresolved. Track
visible tearing and responsiveness separately in the next comparison.

The 4,741 service stamps passed the one-tick control. All 20 drag
retries came from round 4 (429 drag batches). Each sleep spanned
one tick and none crossed a tick before sleep. Absolute tick forecast
error was 0 µs median and 1 µs maximum. Absolute scaled query-gap error
was 393.5 µs median and 744 µs maximum. The two successful gaps were
10,010 and 10,092 µs. The other 18 took 19,714 to 20,691 µs and missed
even with the original geometry. No invalid or late samples.

Frozen scaled forecasts at all tested tolerances kept both successes
and would have skipped all 18 misses. The half-tick and median rules
tied them. The adjacent-tick guard retained one miss. Both successes
occurred over 9.3 ms into the tick and all misses within the first
2.2 ms. This leaves the middle untested. Collect independent drags
at varied speeds and window sizes before choosing a policy. No live
veto or latency improvement was tested.

```sh
python3 tools/pro121_phase.py ../hardware-macbookpro12-1/phase-b2915091e835a22f/session-0006630acfa7bf12-00/exit.log
```

#### 2026-12-20 · Expanded drag observation scope

Continue from `eee9b7b60` with main at `4ec9163fe` and unchanged
dependency pins. Reuse the phase kernel and frozen predictors. Add
a dedicated deskd trial with slow and fast horizontal drags at two
Help sizes, measured displacement, per-condition outcomes and a
disposable Q35 replay. Keep production scheduling, USB timing and
device fences unchanged. No GPU retirement, VT-d or SSD changes.

The sweep trial uses the identical kernel from `b2915091e835a22f`.
After Help appears, position the pointer over its title bar. At 8 s
drag slowly, at 16 s drag quickly over the same path. Release at
24 s so the normal desktop resize path can shrink Help. Reacquire
the title bar for slow motion at 29 s and fast motion at 37 s.
Release at 45 s. The automatic exit starts at 48 s. A pending retry
finishes before the condition changes. Only phases 2 and 4 use the
existing scanline trial. No prediction changes presentation.

For each condition record the observed frame dimensions and absolute
horizontal and vertical travel across movement batches. Divide horizontal
travel after the first batch by the time between first and last moving
scanline queries. This is logical window travel per second including
any pauses between those samples. Inspect the actual rates and duration
before interpreting the requested pace. A missing resize, wrong size
or insufficient motion invalidates the comparison.

The first 24 drag retries per condition get full timing records to
bound exit snapshot size. Report additional outcomes separately and
reconcile all counts, duration sums and maxima against the motion
totals. Prediction scores cover the detailed sample only. The middle
phase count tracks 2.2–9.3 ms after tick service, the previously
unsampled interval. Report visible tearing and responsiveness separately.

```sh
make test-pro121-sweep-vm
PYTHONPATH=tools python3 -m unittest test_pro121_sweep test_pro121_phase test_pro121_tick_retry test_pro121_retry test_pro121_drag test_pro121_partial test_pro121_scanline test_pro121_upload test_pro121_cycle test_pro121_presenter test_pro121_ram
python3 tools/pro121_sweep.py /path/to/session/exit.log
```

55 host checks passed. Q35 release `2efa455ecba687e7` recorded
5,079 service timestamps and a clean USB exit. Measured 55.3 and
156.6 logical px/s at 762 × 585, then 59.7 and 175.8 at 562 × 445.
Q35 refused native scanline access as expected. Physical observations
and per-condition forecast scores remain pending.

#### 2026-12-20 · Ubuntu graphics acquisition audit scope

At `ae5df4ea5`, compare the installed Ubuntu kernel and this boot's
i915 evidence against both Air paths on `origin/main` at `86f982578`
and the Pro's inherited display. Audit firmware reservation, allocation,
translation lifetime and reuse. Record evidence and limits in this
machine record and a companion note. No device writes, trial launch,
display takeover, GPU retirement, VT-d activation or USB timing changes.
The prepared drag sweep remains unlaunched.

#### 2026-12-20 · Linux allocator comparison result

The [i915 acquisition audit](macbookpro12-1-i915.md) found a console
at stolen offset 4 KiB and two pinned, non-stolen 16 MiB desktop
objects in Ubuntu. Neither desktop address transfers to the firmware
mapping. The installed Broadwell driver attempts an early engine
reset and disables graphics IOMMU translation through a chipset quirk
shared by both Air models and the Pro. Ubuntu's shared remapper
was active. These are separate from the SrvrOS boot evidence.

Prefer the Air architecture for the next RAM model, retaining the
original plus two independent private slots. Keep native admission
closed. Replay of `c52f5528e7050136` yielded zero grants. The host
surface, original-plus-one and ownership checks passed, as did
10,000 modeled primary flip cases, compiled negative controls, sanitizer
and isolation checks, and 22 desktop modes on each Air profile.
Checked recorded pins SrvrUI `4c05fc09c`, SrvrApps `0f24b0aac` and
SrvrPorts `d1868d112`. No runtime changes or physical trial.

#### 2026-12-20 · Two private Pro images in RAM

At `fa2c40261`, main `86f982578`, draft #672. Exercise the shared
Broadwell desktop rotation and primary flip protocol with a host-only
Pro profile. Model distinct GPU intervals, three noncontiguous backing
bands per slot, preserved original and rollback failures. Keep the
freestanding device gate, Air profiles and all native paths unchanged.
Run the shared desktop host regressions and negative controls. No
reboot, GPU retirement, VT-d, USB, storage or Wi-Fi changes.

#### Two private images through the shared Broadwell desktop

Run `make test-pro121-private-desktop` on the host. The [Pro adapter](../../tools/pro121_desktop_model.h)
drives the same process lease, [desktop backend](../../kernel/src/drivers/intel_bdw_desktop.inc),
damage masks, X-tile copy and [primary controller](../../kernel/diagnostics/intel_bdw_primary_flip.c)
as the Air tests. Only the host target defines `SRVROS_PRO121_DESKTOP_MODEL`.
The normal validator still refuses 162b. The [build boundary test](../../tools/test_pro121_desktop_gate.py)
checks the default and model validators and requires both simulation
paths to fail freestanding compilation.

| Image | Visible pages | Translation tail | Padding | Allocation |
|---|---:|---:|---:|---|
| Inherited | 4,000 | 128 | No grant | Preserved in the original 34 MiB fence |
| Private 0 | 4,000 | 128 | 32 | 1,400 + 1,400 + 1,360 pages |
| Private 1 | 4,000 | 128 | 32 | 1,400 + 1,400 + 1,360 pages |

The two 16.25 MiB images use six independent RAM allocations. Tile
rows cross allocation boundaries at scanlines 560 and 1,120. Each
slot has a contiguous GPU range and synthetic discontiguous physical
addresses. The modeled starts 0x20000000 and 0x22000000 are outside
the aperture and separate from the final guard. They convey no
authority on the Mac. The display lease covers both slots through
return to the original. The flip controller compares the common
4,128 pages for entry and return, and 4,160 for private rotation.
The mapping checks still cover all 8,320 private entries.

The model rejects Air spacing, Ubuntu aperture offsets, missing claims,
short bands and aliases. Modes 0–21 exercise the existing rotation,
delayed acknowledgement, stale or lost event, mapping drift and
failure handling cases. Additional modes cover the following.

* Mode 22 interrupts the binding primitive before and after every
  entry in both directions. The host resets its fixture between
  33,280 trials. It checks the exact changed prefix, absence of a
  subsequent invalidation or plane arm, and intact surrounding memory.
  Resetting the fixture is not a driver recovery procedure.
* Modes 23–26 withhold visibility, revoke access after the first
  band, fail the final invalidation or return an uncertain last
  restore write. Presentation stays blocked with the display token
  and both buffers retained.
* Mode 27 moves a 1,124 × 890 rectangle horizontally over 32 frames.
  Compare every displayed pixel through the simulated translations
  against the linear staging image. Verify that each prior front
  stays unchanged and that the final return and unbind complete.

The successful paths check all 1,048,576 translation entries against
their initial values. Checks also cover the original image and fence,
64 KiB queue canary, translation tails and alignment padding. MMIO,
timing, cache visibility, ownership, readers and physical addresses
are modeled. This gives no evidence of live exclusion or panel quality.
Native GPU retirement, GGTT changes, plane writes and VT-d remain blocked.

All 28 Pro modes and 22 modes per Air passed. The existing shared
surface, original-plus-one, ownership and primary flip suites passed,
including 10,000 modeled controller cases. Address and undefined
behavior sanitizers passed Pro modes 0 and 23–27. The normal primary
validator object compiled with host cc -O2 -ffreestanding matched the
pre-change object byte for byte. Pins remained SrvrUI `4c05fc09c`,
SrvrApps `0f24b0aac`, SrvrPorts `d1868d112`. No device test or boot
image was requested by this target.

### Broadwell reset admission audit · 20 December 2026

Scope from `d94a1bcaf` against integrated Air sources at `86f982578`.
Trace Ubuntu probe and both Air scanout paths, replay archived Pro
ownership evidence and test refusal in the host model. Documentation
and offline checks only. Preserve the inherited display, production
scheduling, USB timing, running SSD and Wi-Fi fence. No native reset,
GPU retirement, mapping change or VT-d activation.

[Reset admission findings](macbookpro12-1-reset.md) compare the Ubuntu
7.0.0-48.48 probe with both Air desktops. The Air scanout path checks
active peer protection before either pulse. The Pro's two sampled
GDRST values were zero on each of three boots. None recorded all five
RESET_CTL registers. Both passes of the enabled boot match only four
of five idle queue geometries. All three exclusion replays refused
retirement. The EFI continuity replay issued zero grants.

In a temporary host harness, ran the good Air fixture then changed
only the device field to 0x162b after setup. Both policies refused
before callbacks, registration or retention. No ID gate changed.

The existing image isolation check stopped at the shared Air host
fixture rule. Scope extension limited to the host test allowlist in
`tools/test_intel_bdw_gt_bootstrap.py` for the existing Air7,1 wake
and Air7,2 RC6 fixtures, including the integrated VCS1 BCS fixture.
Keep the native target list and all entry-point checks unchanged.

All four bootstrap checks passed across the original run and the
isolated rerun of the corrected image check. Each policy covered
50,291 cases and 826 sanitizer cases. All 23 compiled mutations were
caught. Three selected host adapter tests passed covering original
owners and epoch changes, 1,204 injected I/O faults and receipt
timing boundaries. The full adapter suite was not run.
Pins remained SrvrUI `4c05fc09c`, SrvrApps `0f24b0aac` and SrvrPorts
`d1868d112`. No new kernel, boot or hardware acceptance.

### Reset-control observation · 20 December 2026

From `63856ed0c` against integration `86f982578`. Scope limited to a
separate Pro wake probe and build target, Pro completion callbacks,
receipt checks and host simulation. Reuse the unchanged takeover
observer. No production flags, USB changes, GPU reset or retirement,
VT-d activation, SSD operations or Wi-Fi access.

Built `make build/pro121-controls/srvros.elf` as a separate manual
wake image using the existing cooperative EFI command line. This
target adds the protected ring and timeline checks to the wake probe.
It links the ordinary scheduler and xHCI objects. No upload budget,
automatic-cycle scheduler or hardware reset provider is selected.
No installer or boot selector changed.

The [observer](../../kernel/src/drivers/pro121_controls.inc) uses
the existing read-only aliases under the original wake owner. Two
46-word completion batches precede two ordered samples of RCS, VCS0,
VECS, VCS1, BCS and GDRST. Preserve both raw upper masks and low
control bits. Verify the borrow, protected queue and translations
before each load. The ordinary three wake handshake stores remain.
No reset-control store exists. An expired lease or lost engine
generation can prevent safe return and retain the resources.

Use `tools/intel_display_capture.py --pro121 --release RELEASE --require-controls --log LOG`
on a future matching log. Require clean release, two full samples
between the last audit stamp and first quiet stamp, stable values,
protected queue and consistent flags. A valid busy record is useful.
A quiet record grants no ownership. See the [admission audit](macbookpro12-1-reset.md).

`make test-pro121-controls` passed 91 host adapter cases, 13 corrupt
records and 80 ownership faults. The same suite passed with the C
fixture under address and undefined behavior sanitizers. The fixture
uses simulated MMIO with the Pro callbacks, shared lease and takeover
core. A separate Python model injects missing or stale proofs before
and after each modeled pulse, including missing acknowledgements.
It counts pulses in memory only. Loss after preparation retains the
modeled owner. No simulated result can enable a native path.

For parser integration only, replayed the three archived boots in the
audit with an in-memory manual recipe and synthetic clear controls
and timestamps. The two disabled entries classified quiet and the
enabled entry did not. The original unmodified logs still passed the
previous port checks. No physical reset controls were sampled.
The ELF linked and its symbol table includes the observer. No VM
or native boot, installation or reboot was performed. Pins remained
SrvrUI `4c05fc09c`, SrvrApps `0f24b0aac`, SrvrPorts `d1868d112`.

### Automated reset-control observation · 20 December 2026

From `8d9ef8494` against integration `86f982578`. Add a separate
automatic controls build with the existing timed Help and cleanup
path. Exclude timer experiments, upload scheduling and scanout
changes. Scope includes the build, conditional main and deskd
paths, Pro receipt validation, staging and disposable guest check.
No GPU reset, retirement, VT-d activation, USB timing change,
SSD operation or Wi-Fi enablement.

Release `67797f99737744c2` is staged from clean `e85f2c71c`.
Pins are SrvrUI `4c05fc09c`, SrvrApps `0f24b0aac` and SrvrPorts
`d1868d112`. Built with `make -j2 pro121-controls-auto` and staged
with `tools/hardware_boot.py stage --desktop-volume 8adf57e0 --pro121-controls-auto`.
Verified normal scheduler and xHCI linkage, observer present and no
bootstrap reset, timer probe or upload provider. Seven cycle tests,
91 observer cases, 13 malformed receipts, 80 ownership faults and
three synthetic control insertions into old automatic receipts passed.

`python3 tools/pro121_defer_smoke.py 67797f99737744c2 --controls`
passed the exact staged GRUB/OVMF Q35 boot on disposable disks.
The guest refused the foreign GPU and Wi-Fi, displayed Help for
15,002,935 µs, exited cleanly, persisted the log, unmounted and
issued ACPI reset. The disposable GPT workspace checked clean.
Manifest SHA256 `0ba1991cfbc45c6f1534644c3442c5e86f0a1ff1c38399d9a467db538b5de92d`.

The local run directory is `hardware-macbookpro12-1/controls-67797f99737744c2`.
Its launcher verified Ubuntu loader hashes, current `b2915091e835a22f`,
recovery `f9cbab44a38847a8`, backups and USB baseline. Only the
privileged launcher installs and arms the one-shot. Physical control
values and automatic return remain unverified pending that run.
Use the matching collect.py on Ubuntu return.

#### Native controls return · 67797f99737744c2

Session `00066316b1196537-00` from `e85f2c71c` verified against
the launch record. Ubuntu boot ID changed, GRUB next_entry was empty,
and installed trial, recovery and Ubuntu loader hashes matched.
The matching collector archived boot, session-a and exit snapshots.
Only .srvros/meta changed among prior USB files. Indexed the snapshots
using workspace-after.json for the separate --require-peers replay.
All three hashes, cumulative prefixes and snapshot order passed.

Both passes read zero for RCS, VCS0, VECS, VCS1, BCS and GDRST.
The 12 reads and guards occupied 68,900–75,913 µs after wake start.
The 92-read census had no drift, enabled queues, pending work,
flip waits or pending invalidations. Geometry mask 31 and parser
idle mask 3 matched. The disabled blitter retained its 64 KiB
reservation. The observer returned its borrow, wake released at
113,082 µs and all 16 temporary aliases were removed. No control,
mapping or invalidation writes. This establishes a clear baseline
only for disabled entry. No readiness handshake was attempted.

The SSD remained running with buffers pinned. Shared translation
was off in both samples and Wi-Fi stayed fenced. Firmware, display
audio, peer destination isolation and prior peer write completion
remain unproved. Keep reset, retirement, GGTT writes and VT-d blocked.
Help dwell was 15,003,602 µs. Desktop exit and cleanup passed.
The saved log ends before final unmount and reboot. Operator
confirmation of unattended return is separate.

#### Controlled Ubuntu copy repeat · 67797f99737744c2

The operator confirmed automatic return for the disabled baseline
`00066316b1196537-00`. Use the same installed, VM-verified image
without reinstalling it. The separate local run directory is
`hardware-macbookpro12-1/controls-copy-67797f99737744c2`. Its launcher
checks the first return, unchanged USB contents, installed hashes
and recovery. The unprivileged preflight opened and closed the
desktop render node and matched nine clients with zero copy delta
over 5.063 s. No workload was submitted by this check.

The one-shot launcher repeats the passive window after unmount.
Use the same helper as the prior enabled capture, three warm-ups
then five clients each verifying three private 4096-byte copies.
Require verified bytes, closed resources and positive aggregate copy
activity before requesting reboot. Preserve per-client counters and
the boot ID. Use this run's collect.py to distinguish enabled and
disabled inheritance without treating the workload as proof of either.
No native reset, retirement, VT-d change or mapping grant.

#### Controlled copy return · 00066316d21ee63a-00

The workload succeeded but the blitter was disabled at every sample.
On the launching Ubuntu boot 11 matched clients showed zero copy
delta over 5.022 s. After three warm-ups, the five measured clients
verified 15 private 4096-byte copies and closed. Counters were 4720,
15280, 8480, 26080 and 3600 ns (58,160 ns total). The journal reached
reboot.target 4.015 s after helper exit. This leaves the intervening
driver and firmware state unknown.

On release `67797f99737744c2` the five BCS samples from 2,072 to
111,238 µs showed zero head, tail, start and control. All five engine
queues matched baseline `00066316b1196537-00`. Both control passes
from 68,933 to 76,005 µs read zero on all five engines and GDRST.
Wake released at 113,116 µs, all 16 aliases retired and the protected
64 KiB interval stayed reserved. No hardware reset or retirement
authority follows. The enabled control baseline remains outstanding.

The collector verified all three cumulative logs, changed boot ID,
empty GRUB one-shot, EFI and recovery hashes. The desktop and cleanup
reported success. Only .srvros/meta changed among existing USB files.
SSD buffers stayed pinned with both engines running, shared translation
stayed off at both samples and Wi-Fi remained fenced. Peer replay
still denies retirement. Preserve the same restrictions.

### Ubuntu shutdown and inherited blitter · 20 December 2026

Read-only audit from `f1a8a4b71`. No build, device action or reboot.
Pins remain SrvrUI `4c05fc09c`, SrvrApps `0f24b0aac`, SrvrPorts
`d1868d112`. Keep the current safeguards and protected 64 KiB range.

**The observed enabled queue cannot be the unchanged Ubuntu copy
context.** The leading explanation is initialization of a fixed
legacy ring during platform startup. No sample identifies the writer
or explains which boots select that path. The copy workload may
indirectly affect timing or power state.

#### Matching Ubuntu source

Verified the 7.0.0-48.48 source package against APT and the earlier
[i915 audit](macbookpro12-1-i915.md) hash
`f830e195fd80fb933edba1ab185e476811a961bbefee87489b2d4a67921bab22`.
Local line numbers below refer to that package. Links compare upstream v7.0.

* [Kernel restart](https://github.com/torvalds/linux/blob/v7.0/kernel/reboot.c)
  calls device_shutdown before syscore shutdown and machine restart.
  The PCI shutdown callback resumes the device and dispatches the
  driver. PCI's explicit master clear there is conditional on kexec.
  The current Ubuntu boot reports ACPI and cold in /sys/kernel/reboot.
  These settings cannot identify which reset method succeeded on a
  prior boot. The x86 reset loop has fallbacks.
* i915_pci.c 1021–1033 invokes
  [i915_driver_shutdown](https://github.com/torvalds/linux/blob/v7.0/drivers/gpu/drm/i915/i915_driver.c)
  (Ubuntu 1024 onward). It shuts down display clients and modesetting,
  interrupts and encoders, then calls i915_gem_suspend. The
  [GEM path](https://github.com/torvalds/linux/blob/v7.0/drivers/gpu/drm/i915/gem/i915_gem_pm.c)
  (22–52) flushes deferred work and prepares each GT. The
  [GT path](https://github.com/torvalds/linux/blob/v7.0/drivers/gpu/drm/i915/gt/intel_gt_pm.c)
  (313–335) waits for idle if awake with an initial HZ/2 timeout
  and a wedge path on timeout. The normal reboot callback does
  not call i915_gem_suspend_late. Do not assume its later
  gt_sanitize path or the next Linux probe reset ran at shutdown.
* The [copy helper](../../tools/pro121_i915_page.c) creates a user
  context and submits I915_EXEC_BLT. Broadwell selects logical
  contexts. [GEM context setup](https://github.com/torvalds/linux/blob/v7.0/drivers/gpu/drm/i915/gem/i915_gem_context.c)
  (987–989) gives non-compute engines 16 KiB. The ordinary kernel
  context is 4 KiB (gt/intel_engine_cs.c 1423). The
  [logical ring](https://github.com/torvalds/linux/blob/v7.0/drivers/gpu/drm/i915/gt/intel_lrc.c)
  (1144, 1547–1550) encodes size minus 4096 plus VALID. This gives
  0x3001 for the helper and 0x0001 for the ordinary kernel context.
  The 4096-byte copy length is unrelated to ring size.
* [Execlists setup](https://github.com/torvalds/linux/blob/v7.0/drivers/gpu/drm/i915/gt/intel_execlists_submission.c)
  (2921–2933) sets [run-list bit 15](https://github.com/torvalds/linux/blob/v7.0/drivers/gpu/drm/i915/gt/intel_engine_regs.h)
  at engine base + 0x29c. The existing [completion observer](../../kernel/src/drivers/intel_completion_audit.c)
  includes BCS 0x2229c as its third BCS context word. Both passes
  on all 48 boots with context records gave BCS 512,0,0 including
  all 14 enabled boots. Bit 15 was clear in every sample. The
  enabled 0xf001 instead describes 64 KiB starting at 0x03eef000.
  Ten enabled boots also verified the 16 translations to stolen
  pages [16112,16128). This places the end exactly 1 MiB below
  the end of stolen memory. No command bytes were read.

#### Expanded comparison

The local hardware evidence directory `shutdown-audit` contains
replay.py, summary.json and source.sha256. Match each launch by
Ubuntu boot ID and one new boot.log from the USB before/after
inventories. Verify its hash, release, session and both queue passes.
This cohort concerns early GPU state only. It includes incomplete
later trials and is not an acceptance count.

| Observation | Enabled | Disabled |
|---|---:|---:|
| Matched boots | 14 | 35 |
| Reboot target | 14 | 34 |
| Poweroff target | 0 | 1 |
| Audio bound before primary fbcon | 5 | 9 |
| Explicit copy series | 1 | 2 |
| Five early blitter samples | 11 | 33 |
| GNOME Shell stopped to reboot target | 2.350–2.728 s | 2.402–2.753 s |
| Reboot target to journal stop | 87–124 ms | 87–125 ms |

All 49 reported Ubuntu 7.0.0-48-generic and Apple EFI 1.1.
Three releases produced both states on different boots. The earlier
audio-order pattern weakened with more data. No matching journal
message identified an i915 shutdown reset or hang. The journal ends
before we can verify the final GPU state. In all 44 complete series
the first sample began 2.034–2.087 ms after wake began and the queue
stayed in the same state through the last sample. One additional
disabled boot stopped after four samples. Its initialization was
blocked and it contributes no fifth sample or context result.

**Next discriminator.** Keep the control observer opportunistically
on appropriate diagnostic boots. Compare an early EFI snapshot of
GOP mode, plane and the 16 translations before and after loader
display setup with the first guarded kernel sample on the same boot.
The current EFI evidence does not capture the engine across that
boundary. Do not read sleeping engine registers or infer active
submission from a mapped buffer. Equal translation snapshots alone
could not identify a control writer. Neither branch conveys ownership.
No change to USB timing, GPU reset or retirement, VT-d, SSD or Wi-Fi.

### EFI mapping trace · 20 December 2026

Scope from `087a27049` against integration `86f982578`. Add an
opt-in EFI observer and diagnostic kernel variant with pre-LoadImage,
pre-StartImage and kernel mapping fingerprints. Compare GOP and
Limine framebuffer descriptors and preserve the existing exit stamp.
Bound changes to the Pro EFI code, host checks and disposable VM.
No native launch or changes to the production display, USB timing,
SSD, Wi-Fi fence, GPU reset, retirement or VT-d policy.

**Sampling contract.** The observer starts after GRUB. It samples the
current GOP base, width, height and byte pitch and surveys the plane,
fences and GGTT before loading the sibling Limine image. After LoadImage
it verifies the PCI interface again, requires two matching full surveys
and records GOP again before StartImage. Multiple GOP handles must agree
on a single direct framebuffer. Blt-only handles expose no direct pixels.
The EFI exit callback publishes the prior samples and a timestamp only.
It never invokes GOP, PCI or other boot services.

The trace occupies 296 previously zero bytes of the second NVS page
in this variant. The kernel records the Limine descriptor at import
entry after PMM/VMM initialization, converts the HHDM address back to
physical and repeats the descriptor check after the guarded survey.
The kernel mapping sample requires two identical passes before USB
startup. The observed timestamp marks import entry, not survey completion.
Compare SHA-256 over raw little-endian 64-bit translation entries
[0,4160) including tile padding and [16111,16127) for the 64 KiB
blitter reservation, alongside full-table and register hashes. No
target pages, engine registers or queue contents are read. The existing
Pro plane, alias, SMI, CPU and backing checks still apply. An unsupported
layout can stop the trace before it produces a comparable receipt.

The two intervals bracket loading and executing Limine. Neither localizes
a change to a particular GOP call, detects transient changes between
surveys or identifies the writer. Equal ring translations cannot
distinguish enabled and disabled BCS. Retain the reservation in both
states. No authority to reuse memory or submit work follows from a match.

**VM and host results.** `make vm-pro121-map` built both ELF variants
and ran the fixture through GRUB, OVMF, the pinned Limine and SrvrOS.
Only GOP and the loader descriptor were real guest observations. The
PCI and translation data came from separate Zig and C models. Python
independently reproduced both regional hashes. The first development
runs exposed duplicate GOP handles and a narrowed byte count in Zig.
After accounting for the console proxy and computing byte counts before
clamping, the boundary tests and importer agreed.

| VM session | Before load and before start | Kernel | Changed |
|---|---|---|---|
| `000663172ca54be8-00` | 1280×800 pitch 5120 | 1280×800 pitch 5120 | none |
| `00066317388f2c82-00` | 1280×800 pitch 5120 | 1024×768 pitch 4096 | descriptor only |

The second run used `PRO121_VM_MODE_CHANGE=1 make vm-pro121-map`.
All samples had base `0x80000000`. Neither fixture changed the plane,
GGTT or regional hashes. Both rejected five mapping mutations plus
the existing nine checks, saved the receipt and reached the default
VM boot. Host tests passed with `make test-pro121-efi test-pro121-efi-import`
and the original `make vm-pro121-efi-kernel` passed its positive,
missing-record and missing-storage controls.

For a later physical trial, pair only the trace observer and native
ELF from the same build. Replay the collected session with
`python3 tools/pro121_mapping_report.py SESSION_DIRECTORY --release RELEASE_ID`.
No physical EFI evidence was collected in this step.

**Native mapping trace, 20 December.** Release `7fc1cbac8e70e5c5`
from `482ac0c02` produced one verified USB session
`session-0006631763fe1a66-00`. The boot, session and exit snapshots
replayed consistently. Ubuntu returned with a new boot ID and empty
GRUB next_entry. Standard current `67797f99737744c2` and recovery
`f9cbab44a38847a8` matched backups. The receipt confirms the return
checkpoint. Whether return required intervention is operator evidence.

The pre-load, pre-start and first kernel descriptors all reported
`0xb0000000`, 2560×1600 and pitch 10240. SHA-256 prefixes for the
4,160 framebuffer entries (`9de57d73dc9b9aae`), 16 BCS entries
(`841fb0b34a0b1f44`), full GGTT (`5fb33a234b9183eb`) and guarded
registers (`28d7929ac7e2f08b`) were identical at all three samples.
Full GGTT and register hashes also matched the earlier kernel receipt
from `c52f5528e7050136`. All 4,123 temporary read mappings closed,
with zero uncertain mappings and zero grants. Wi-Fi stayed fenced
and both VT-d samples reported translation off.

This boot showed no persistent loader remap at the sampled boundaries.
It did not measure queue enablement. Keep the ring reserved and correlate
the same trace with the earliest guarded BCS control sample on a future
boot before comparing enabled and disabled cases.

The operator confirmed automatic Ubuntu return for `7fc1cbac8e70e5c5`.

### Same-boot mapping and first BCS sample · 20 December 2026

From `1f619d0b6`. Scope limited to a dedicated diagnostic kernel,
Pro observer hooks and offline receipt tests. Require the matched
EFI trace before entering the existing guarded wake path, then close
immediately after point zero. No production scheduling, USB timing,
GPU reset, retirement, VT-d, SSD or Wi-Fi policy changes.

`make vm-pro121-first` pairs the trace EFI producer with a separate
native ELF. Both native entry and wake adapter require the exact
`srvros.pro121-bcs=first` recipe. Kernel import and platform checks
precede the display probe. Compare all 1,048,576 raw entries from
the guarded private RAM checks to the kernel mapping snapshot before
the scratch is sorted. Require the protected 16-page interval, the
existing GT, firmware and routing checks, and a fresh handoff, CPU,
SMI and platform check before requesting wake.

After acknowledgement, read only point zero (BCS tail, head, start,
control and two status words). Go directly to the established release
and mapping teardown. The three forcewake handshake stores remain.
A lost lease or uncertain teardown still stops the machine. No ring
contents, submission, reset or retirement. The five-point completion
flag stays zero by design. Use `python3 tools/pro121_first.py SESSION_DIRECTORY --release RELEASE_ID`
to verify the dedicated receipt, including one point, sample timing,
wake release and the post-observation handoff check. Preserve unexpected
words as a separate state. The read is after wake and cannot establish
what the sleeping engine contained or who last programmed it.

Host tests exercised the existing GT protocol, Pro controls, EFI importer,
both boot option parsers and replay of disabled, enabled-empty and other
states with 13 malformed receipts. Disposable OVMF session
`000663177ff986fa-00` ran the synthetic EFI trace and tested ten invalid
table inputs before saving its log and reaching the default VM boot.
The VM never touches GT hardware. Physical correlation remains pending.

**Native return.** Release `b2f82be9f7c72745` from `5dbdf5646`
produced session `00066317a4f63ce3-00`. All three archived snapshots
verified. All three display descriptors and all regional, register and
GGTT hashes matched each other and release `7fc1cbac8e70e5c5`. The
full pre-wake table matched the kernel survey. The 64 KiB reservation
and backing checks passed with the submission port sealed.

Wake was acknowledged at 2,069 µs. Point zero ran from 2,070 to
2,085 µs and read tail, head, start, control, low and high as
`0 0 0 0 1 0`. The legacy BCS ring was disabled at that sample.
Release completed at 3,680 µs from wake start. All 16 temporary wake
mappings and 4,123 survey windows closed. The three wake handshake
stores were the only GT writes. No mapping writes or grants. Both
VT-d samples showed translation off and Wi-Fi remained fenced.

The return checkpoint passed, GRUB next_entry cleared, Ubuntu boot ID
changed and both standard releases matched backups. Automatic return
requires operator confirmation. The remaining comparison needs an
enabled-empty first sample under the same trace. This disabled sample
cannot establish the sleeping state, identify a writer or free the ring.

The operator confirmed automatic Ubuntu return for session
`00066317a4f63ce3-00`. The controlled repeat uses the same installed
`b2f82be9f7c72745` payload and unchanged one-shot entry. Local run
`hardware-macbookpro12-1/first-copy-b2f82be9f7c72745` preserves that
disabled baseline separately. Preflight verified the desktop render
node and matched 11 clients over 5.206 s with zero copy delta. The
launcher requires three warm-ups and 15 verified private 4 KiB copies
with positive aggregate i915 copy activity and closed resources before
arming one boot. Only the guarded SrvrOS sample can classify the result.

**Controlled repeat, session `00066317c33dcc86-00`.** The 11 matched
Ubuntu clients showed zero copy delta over 5.021 s. Three warm-ups
preceded 15 verified private copies across five clients (57,920 ns of
measured copy activity). The helper closed its resources. Ubuntu
reached reboot.target 3.831 s after helper exit. This journal interval
does not establish the GPU state at firmware entry.

The first guarded read again showed a disabled legacy ring. Wake
acknowledgement was at 2,038 µs, the sample ran from 2,039 to
2,041 µs and release completed at 3,626 µs. All six words matched
the disabled baseline. All three descriptors and mapping fingerprints
matched across boots on independent replay. The local collector's
initial display delta compared a tuple to a JSON list. The corrected
comparison is in `comparison.json` alongside the original report.

The 64 KiB reservation remained protected, all 16 wake and 4,123
survey mappings closed, Wi-Fi stayed fenced and both VT-d observations
showed translation off. The return checkpoint passed, the Ubuntu boot
ID changed, GRUB next_entry cleared and standard releases verified.
No enabled result or ownership grant. No further boot armed.

### Ubuntu late GPU activity window · 20 December 2026

Investigation from `8f2a328ff`. No shutdown unit installed, no
reboot armed and no SrvrOS or device policy changes. The local
`hardware-macbookpro12-1/shutdown-window` directory contains the
journal replay, scheduler capability query and bounded foreground
calibration. Ubuntu 7.0.0-48-generic, systemd 259.9.

**Where measurements are missing.** Replayed the 49 earlier
launching Ubuntu boot IDs plus both combined runs. Excluded one
power-off. The 50 reboots comprise 14 enabled and 36 disabled
first available BCS observations. Journal monotonic receive times
give these windows in milliseconds. They include delivery delay.

| Interval | Minimum | Median | Maximum |
|---|---:|---:|---:|
| Plymouth reboot service started to GNOME Shell stopped | 2.236 | 187.567 | 283.961 |
| GNOME Shell stopped to reboot.target | 2349.817 | 2603.371 | 2752.948 |
| User manager stopped to reboot.target | 893.641 | 1026.035 | 1406.036 |
| shutdown.target to reboot.target | 0.203 | 0.266 | 1.466 |
| reboot.target to journal stop | 87.280 | 106.410 | 124.770 |

Plymouth was already running when GNOME Shell stopped on all 50
boots. Service ordering does not prove GPU work. Shell-stop to
reboot medians were 2599.288 ms enabled and 2607.331 ms disabled.
Timing alone did not distinguish the two groups. Waiting for
shutdown.target to start a new collector would miss that interval.

**Measurement choice.** This Pro exposes i915 PMU bcs0-busy
(config 0x1000) and rcs0-busy (0) in ns on CPU 0. The unprivileged
scheduler GETPARAM returned 0x1b including ENGINE_BUSY_STATS.
[Linux i915 PMU](https://github.com/torvalds/linux/blob/v7.0/drivers/gpu/drm/i915/i915_pmu.c)
can use software engine time for busy counters and omit the sampling
timer for those events. Avoid frequency, wait, semaphore and RC6
events. Close the capability query's render descriptor before capture.
Read system-wide cumulative busy time across client exits. A delta
cannot identify a submitting process or prove a legacy queue is enabled.
A zero delta cannot exclude display scanout or unaccounted work.

**Proposed one-boot design.** Before the controlled copies, start a
bounded system service independent of the user session. Use an
already-open journal stream and only two read-only perf counters.
Record boot ID, sequence, monotonic read bounds, raw ns and coverage
every 50 ms. Confirm readiness before any workload or boot request.
No sleep in the shutdown transaction, restart, permanent install or
global perf policy change. Evaluate the
[default dependency rules](https://man7.org/linux/man-pages/man5/systemd.service.5.html)
with DefaultDependencies=no. The local unit passed systemd-analyze
verify offline. This does not prove late delivery or persistence.
Require a complete sample pair after user manager exit and record the
gap to reboot.target and journal stop. Bound any attribution to the
sample endpoints. Label the remaining tail unknown. Reject missing,
reordered, multiplexed or regressing samples. Validate positive BCS
accounting against known private copies before using zero deltas.

**Cutoff.** On the last launch, journald received SIGTERM 117 µs
after systemd-shutdown announced its SIGTERM sweep. Do not rely on a
final handler to write a receipt. The
[late system-shutdown hooks](https://man7.org/linux/man-pages/man8/systemd-shutdown.8.html)
run after services have stopped, with limited mounts. They still
precede [kernel device shutdown](https://github.com/torvalds/linux/blob/v7.0/kernel/reboot.c)
and [i915 teardown](https://github.com/torvalds/linux/blob/v7.0/drivers/gpu/drm/i915/i915_driver.c).
Pstore console, pmsg and ftrace are disabled in this kernel. Do not
write EFI variables, remount volumes, or use the USB workspace as a
late Linux sink. The first SrvrOS sample remains independent evidence.

The desktop account could enumerate the PMU but perf_event_open
returned permission denied (perf_event_paranoid=4). The first
foreground attempt left an empty output file and no captured error.
The revised local interval collector records raw
[perf enabled and running times](https://man7.org/linux/man-pages/man2/perf_event_open.2.html)
so that coverage can be checked by subtraction over each measured
interval. Synthetic replay passed 101 samples with one injected BCS
delta and rejected missing data, regressions and coverage gaps.
No late shutdown measurement has been made.

**Transient service preparation.** The Pro host's local
`hardware-macbookpro12-1/shutdown-window/service.py` prepares
separate five-second calibration and 30-second monitoring modes.
The transient system unit uses Type=exec, DefaultDependencies=no,
Restart=no and a 35-second runtime limit. No enablement, reboot
or boot selection. The collector opens both PMU descriptors then
drops privileges. The calibration requires a desktop-user copy
series bracketed by valid samples. The monitoring mode does not
submit any copies.

The systemd property fixture passed offline verification. A disposable
user service sent 101 synthetic readings to the journal and was
unloaded. Seven replay tests covered timing, coverage, cross-boot and
cross-process binding, early cutoff and exclusion of samples spanning
the user-manager stop marker. The late replay records the actual gap
from the final counters to reboot.target and journal shutdown. The
synthetic test supplies no evidence about physical counter values or
service survival through real shutdown.

**Live Ubuntu calibration.** Unit `pro121-cal-ee41b758b309.service`
completed successfully and unloaded. The archived 101 readings matched
the journal exactly. All 100 intervals had equal running and enabled
time deltas for both counters. Maximum sample spacing including read
bounds was 50.177252 ms. The longest paired read took 37.606 µs.

The five desktop clients verified and closed 15 private 4096-byte
copies after three warm-ups. The measured client total was 56,080 ns
plus 17,920 ns for warm-up. System-wide BCS activity was 1,208,127 ns
across intervals 5–6, 6–7 and 7–8, all within the roughly 150 ms
bracket around the helper. BCS was flat outside that bracket. RCS
reported 17,924,220 ns over the run and zero inside the bracket.
This validates detection of activity during the control window.
The engine and client counts differ, so do not infer client-specific
duration or queue state. No reboot was requested. Late journal
coverage after user-manager exit still requires a shutdown trial.

### Combined Ubuntu shutdown and first BCS return · 21 December 2026

Release `b2f82be9f7c72745`, session `00066327081d6cb5-00`. Local
`hardware-macbookpro12-1/late-b2f82be9f7c72745/combined.json` joins
the archived system journal and USB receipt via the launch record.
The temporary observer supplied 197 consecutive samples over 9.800 s
with full running time on both counters. Maximum spacing was 57.331 ms.
The final read ended 74.466 ms after reboot.target and 34.235 ms before
the journal stopped. The unit is gone and GRUB next_entry is clear.

All 15 private copies verified and closed. All 668,607 ns of system-wide
BCS busy time occurred in the three intervals bracketing the helper.
The BCS counter stayed flat for the remaining 4.200 s and the render
counter for the final 2.900 s. Neither increased across the 56 complete
intervals after Plymouth's reboot service started. The measurement
ends before kernel device shutdown. It cannot exclude later activity,
identify the ring writer or measure the sleeping engine.

All three mapping stages matched the prior controlled boot and the
pre-wake GGTT comparison passed. The protected legacy ring was disabled
at the first read, 2,041–2,043 µs from wake start, 1 µs after acknowledgement.
Release completed at 3,638 µs. All 16 wake and 4,123 survey mappings
closed. No grants, GPU mapping writes, reset or retirement. Wi-Fi was
fenced and both VT-d observations showed translation off. Both standard
releases verified. The remaining comparison needs an enabled sample.

### Enabled blitter under the same shutdown monitor · 21 December 2026

Session `000663272275e677-00` repeated release `b2f82be9f7c72745`.
Local evidence is in
`hardware-macbookpro12-1/late2-b2f82be9f7c72745/combined.json` and
`return.sha256`. All 15 private 4 KiB copies verified and closed.
Both engine counters ran continuously for 197 samples over 9.800 s.
The last read ended 81.608 ms after reboot.target and 17.752 ms before
journal stop. The transient unit was gone, GRUB next_entry was clear
and both standard releases verified on return to Ubuntu.

| Session | BCS busy in helper bracket | Final BCS quiet | Final render quiet | First guarded BCS read |
| --- | ---: | ---: | ---: | --- |
| `00066327081d6cb5-00` | 668,607 ns | 4.200 s | 2.900 s | Disabled |
| `000663272275e677-00` | 1,435,435 ns | 4.200 s | 3.000 s | Enabled, empty |

All measured BCS activity again fell in the three intervals around
the helper. Neither the observed quiet tail nor the matching EFI
preload, prestart and kernel mapping snapshots distinguish the two
queue states. The counters measure engine activity. Ring programming
and the interval after journal shutdown remain unobserved.

The pre-wake GGTT comparison passed. At 2,058–2,060 µs from wake start,
1 µs after acknowledgement, BCS showed start `0x03eef000`, control
`0xf001`, zero head and tail, and low/high words 1/0. Keep the 64 KiB
ring protected. A single sample establishes neither continued quiescence
nor exclusive ownership. Wake release completed at 3,610 µs. All 16
wake and 4,123 survey mappings closed. No grants, GPU mapping writes,
reset or retirement. Both VT-d samples showed translation off and
Wi-Fi remained fenced.

### State-aware Pro initialization · 21 December 2026

The operator confirmed automatic Ubuntu return for `000663272275e677-00`.
Scope is the Pro diagnostic wake adapter, its host fixtures and the
first-sample receipt reader. The shared Broadwell driver, production
desktop and device timing are unchanged. Companion pins remain UI
`4c05fc09c`, Apps `0f24b0aac` and Ports `d1868d112`.

Both the early EFI observer and the longer survey now bind the wake to
one firmware reservation serial. At each BCS sample the adapter checks
the software seal, reservation and prior backing verification. It never
reads the ring payload. Both disabled (1) and enabled-empty (2) keep
pages [16111, 16127) reserved. Unknown words, a changed queue or a lost
reservation block qualification (0) even if a later sample matches.
The post-release check requires a closed wake lease, no outstanding
borrowers, ordered bounded samples and all 16 temporary mappings removed.

A first reading reports inheritance only, with stability and grants zero.
Full initialization still requires five agreeing points, the two engine
and completion passes, reader checks and all three route observations.
The software reservation cannot exclude firmware or peer DMA. Reset,
retirement, submission, VT-d activation and mapping changes remain blocked.

`make test-pro121-wake HOST_CC=cc` passed both adapter builds, including
opposite-state drift and return, altered words, stale reservation identity,
incomplete release and invalid timing. Both December shutdown archives
replayed with their original classifications. `make vm-pro121-first`
built the native image and passed the 17 reader cases, synthetic EFI
handoff, receipt, default return, missing-record and absent-media controls.
The VM does not exercise physical Broadwell registers. The revised
adapter has not been booted on this machine.

### Dedicated EFI initialization trial · 21 December 2026

The point-zero profile deliberately returns before the full checks.
Build `build/pro121-first/init-native.elf` for the separate
`srvros.pro121-bcs=init` recipe. It retains the Pro EFI handoff,
pre-wake table match and platform guards. It runs the existing five
points, paired engine and completion surveys and route observations
during one bounded wake. No desktop, GPU reset, retirement, translation
changes or queue writes. The original first-read recipe stays separate.

Host adapter tests passed for both queue states, refusal cases and
receipt corruption. Replay the three returned USB snapshots with
`pro121_init_report.replay` to check the EFI binding, protection, five
points, software seal, wake closure and DMA observations. One physical
boot can qualify only the state encountered. Preserve failures without
rearming. Production scheduling, USB timing and companion pins unchanged.

### Native five-point initialization return · 21 December 2026

Release `8aa3bdedad27991c` from `c0cbe799f`, session
`000663278cea40b4-00`. Archived USB snapshot hashes are in
`hardware-macbookpro12-1/init-8aa3bdedad27991c/return.sha256`.
All three mapping stages matched both monitored shutdown boots. The
same-boot table and platform binding passed. All five BCS readings
from 2,040 through 105,577 µs showed the disabled tuple. Both engine
passes agreed with no pending work. The kernel and replay selected
`preserve_disabled`. The software port stayed sealed and the verified
64 KiB reservation remained held. All three routing samples agreed.

Wake closed at 107,482 µs. All 16 wake windows and 4,123 survey windows
closed. No GPU mapping writes, grants, reset or retirement. Both samples
showed VT-d translation off and the SSD command and receive engines
running without active commands. Wi-Fi remained fenced. The return
checkpoint passed, Ubuntu boot ID changed, GRUB next_entry cleared and
both standard releases verified. The operator confirmed automatic
return to Ubuntu. The enabled-empty path still needs a native five-point
capture. Firmware and peer exclusion remain unproven.

### Controlled copy and five-point return · 21 December 2026

Session `00066327b2b494ad-00` repeated release `8aa3bdedad27991c`.
After three warm-ups, all 15 private 4 KiB copies verified and closed.
Five Ubuntu clients reported 49,440 ns of copy time in total. The
archived receipt hashes are in
`hardware-macbookpro12-1/init-copy-8aa3bdedad27991c/return.sha256`.

All five BCS samples from 2,044 through 105,496 µs were disabled.
Both engine passes agreed. The three mapping stages matched session
`000663278cea40b4-00`. The kernel and replay selected `preserve_disabled`
with the 64 KiB buffer protected and port sealed. Wake closed at
107,370 µs. All 16 temporary wake mappings and 4,123 survey windows
closed. No mapping writes, reset, retirement or grants. Both SSD
engines remained running in both samples, translation was off and
Wi-Fi was fenced. The return checkpoint passed, GRUB next_entry cleared
and both standard releases verified. The operator confirmed automatic
return to Ubuntu. The enabled-empty five-point path remains unverified.

### Monitored five-point return · 21 December 2026

Session `00066327c4b4cf77-00`, release `8aa3bdedad27991c`. Local
`hardware-macbookpro12-1/init-late-8aa3bdedad27991c/combined.json`
joins the shutdown journal and USB snapshots. All 15 measured copies
verified and closed. The monitor recorded 193 samples over 9.600 s.
All 984,415 ns of system-wide blitter activity fell within the two
intervals around the helper. The counter stayed flat for 4.050 s.
The final read ended 41.257 ms after reboot.target and 53.198 ms
before journal stop. The remaining shutdown interval is unobserved.

The three mapping stages matched both the prior five-point boot and
the earlier enabled-empty single reading. All five current readings
from 2,050 through 105,469 µs were disabled. The port remained sealed,
64 KiB protected and wake released at 107,334 µs. All 16 wake and
4,123 survey mappings closed. No grants, mapping writes, GPU reset or
retirement. Both SSD engines remained running in both samples, VT-d
translation was off and Wi-Fi fenced. The temporary unit was gone,
GRUB next_entry clear and both standard releases verified. The operator
confirmed automatic Ubuntu return. Enabled-empty five-point validation
remains outstanding.

### Shutdown observation limits · 21 December 2026

Local `hardware-macbookpro12-1/shutdown-gap/audit.py` verified each
archived monitor stream and matched the launching Ubuntu boot ID to
the journal. Repeated replay reproduced `results.json` byte for byte.
Intervals use the monitor's monotonic read end and journal receive
timestamps. They include delivery delay. Never subtract across boots.

| SrvrOS session | First BCS | Last read to SIGTERM announcement | Announcement to journal stop |
| --- | --- | ---: | ---: |
| 00066327081d6cb5-00 | Disabled | 33.589 ms | 0.646 ms |
| 000663272275e677-00 | Enabled-empty | 17.606 ms | 0.146 ms |
| 00066327c4b4cf77-00 | Disabled | 52.575 ms | 0.623 ms |

The last delivered samples reached the journal within 94 µs of read
completion. On the latest boot another nominal 50 ms deadline fell
about 2.59 ms before the announcement. No record survived for it.
Delivery, dispatch and process termination cannot be distinguished
for that missing point. A final signal handler cannot guarantee a receipt.

[systemd 259 shutdown](https://github.com/systemd/systemd/blob/v259/src/shutdown/shutdown.c)
terminates remaining processes before the kernel enters
[device shutdown](https://github.com/torvalds/linux/blob/v7.0/kernel/reboot.c).
The installed Ubuntu 7.0.0-48-generic module matched the loaded i915
build ID `257c6c5f54c3dd73af75e2e8f5a5348a5f0d1297`. Direct references
connect i915_pci_shutdown, i915_driver_shutdown, i915_gem_suspend,
intel_gt_suspend_prepare and intel_gt_wait_for_idle. The
[GT preparation path](https://github.com/torvalds/linux/blob/v7.0/drivers/gpu/drm/i915/gt/intel_gt_pm.c#L291-L313)
can skip the wait when asleep. Static references cannot establish
which branch ran. The separate suspend-late path is not a direct
call from [driver shutdown](https://github.com/torvalds/linux/blob/v7.0/drivers/gpu/drm/i915/i915_driver.c#L964-L1007).
No reset or queue writer can be inferred.

Faster PMU sampling could narrow the first column of intervals only.
The time from journal stop through kernel teardown and firmware remains
unbounded by these logs. A [persistent trace buffer](https://docs.kernel.org/trace/debugging.html)
would need a proven reservation across Ubuntu, firmware, SrvrOS and
the returning Ubuntu kernel. No such reservation is established.
Do not assume RAM survives or use the SSD, USB workspace or EFI variables
as a late log sink. Keep the five-point observation available on future
diagnostic boots and retain the firmware reservation in both states.
No boot, service, hardware or tracing changes during this audit.

### Earlier EFI observation feasibility · 21 December 2026

Investigation from `226d1c8d0` on MacBookPro12,1. The Ubuntu boot
entry uses shim and GRUB. The one-shot menu checks that next_entry
cleared before chainloading PROBOOT.EFI. Its mapping profile finds the
unique GPU PCI interface, checks for duplicate records, allocates the
two handoff pages, samples CPU/SMI and inspects the current GOP mode.
It then surveys all GGTT entries before loading Limine. The observer
does not call SetMode or Blt. Moving a probe before its own GOP lookup
would still be after Apple firmware and GRUB. It cannot recover the
Linux shutdown interval. Keep the one-shot and recovery checks intact.

Local `hardware-macbookpro12-1/early-efi/replay.py` verified seven
archived USB sessions against their workspace hashes and profile readers.
Four had one BCS reading (one enabled-empty) and three had five
(all disabled). All 21 stage records agreed on display, register, GGTT,
frame and ring fingerprints. All seven later passive kernel preflights
reported request 0x10000, ACK 0, SWSCI 0x8000. These are kernel values,
not EFI measurements. The first EFI timestamp to completed LoadImage
spanned 3.212–3.246 billion TSC ticks. This includes the existing full
survey and child load. There is no separate timestamp for the ring read.

**Candidate for a separate observation profile.** After the existing
identity, range and CPU checks, before the observer's first GOP lookup,
bracket one GGTT block read with the same PCI, plane and fence checks.
Block 31 at BAR0 + 0x81f000 contains all 16 translations at byte offsets
[0x778, 0x7f8). Compare those 128 bytes by fingerprint against preload,
prestart and kernel observations. Never follow a PTE or read the ring
payload. Record separate begin/end stamps and require CPU/SMI continuity
before interpreting any delta. Keep both full surveys, the kernel
comparison, the permanent reservation and the five-point guarded wake.
Do not publish a stability or ownership grant from a matching digest.

The host-only Zig test exercises the candidate on synthetic RAM. The
first test incorrectly expected a missing framebuffer-tail page to
be visible inside the ring slice. The corrected control explicitly
requires the narrow probe to miss page 4127 and a remote alias while
the full survey rejects both. A transient mapping difference is the
only question this extra probe could address. It cannot distinguish
enabled and disabled queues with identical backing. The BCS registers
remain behind the [Broadwell wake gate](../intel-gt-access.md).
No new native reader, firmware variable, image installation or reboot.

`make test-pro121-efi` passed all five tests, including individual
flag changes on each ring page and unchanged fingerprints for adjacent
pages. `make test-pro121-wake` passed the wake simulation, seven adapter
tests and eight i915 tests. No changes to reset, retirement, VT-d, USB,
SSD or Wi-Fi policy.

### Can the five-point wake precede full GGTT surveys? · 21 December 2026

Investigation from `9ad1ffb6f`. Retain the existing order. An EFI record
at READY establishes the handoff identity. It still needs the post-exit
live comparison. The two kernel passes check 1,048,576 entries each,
including aliases of both NVS pages and the ring. The paired display
fence scan and two watched checkpoints then validate layout, CPU views,
requester stability and private RAM isolation. The watched baseline
must match the kernel import before sorting. The interval reservation,
port seal and verified backing remain mandatory. The final binding
check occurs after mapping temporary register views and before the
first forcewake store. An earlier EFI wake would also precede kernel
display exclusion, cache checks and verification of the Wi-Fi fence.

**RAM counterexamples.** After a clean paired read, change a flag in
the last entry of each of the 2,048 table blocks in separate trials.
The 16 ring entries stay identical in every case. The actual full
comparator rejects each change. A remote mapping of either NVS page
or any of the 16 ring pages likewise leaves the local slice intact.
All 18 differences failed comparison. The reader also refused each
injected ring alias without publishing a snapshot or retaining a view.
These address checks protect the observation contract. They do not
prove that any particular alias would cause DMA or that a GPU wake
would itself submit work.

The five-point host adapter refused missing backing before opening
any wake views. With its final EFI readiness callback forced false it
closed all 16 views. Both cases kept the reservation and produced zero
wake write attempts and zero BCS samples. `make test-pro121-wake`,
`make test-pro121-efi-import` and `make test-intel-gt-access` passed.

**Timing.** Local `hardware-macbookpro12-1/early-efi/prewake.py`
checked the three archived five-point boot logs against workspace
hashes. Six individual full fence passes took 420,511–420,633 µs.
The wake through release took 107,334–107,482 µs. Even one such pass
alone exceeds the Pro's 300,000 µs aggregate wake limit. Do not hold
wake over a scan, extend the deadline or treat later validation as
permission for an earlier write.

**Next experiment.** In RAM, test a separate observation-only path
after the paired live import and full fence checks. Omit private frame
allocation and fill entirely for that profile. Preserve the full
pre-wake table comparison, layout and alias classification, requester
and CPU checks, ring reservation, firmware checks and release bounds
independently of the private rehearsal. This requires new evidence
before native use. No native code, boot settings, USB timing, SSD,
Wi-Fi fencing, GPU reset, retirement or VT-d changes in this investigation.

### Five-point RAM simulation without private frames · 21 December 2026

From `7b0d6e415`. The host initialization adapter now reserves the
firmware interval and obtains its backing result from the RAM survey
instead of seeding an isolated ring. No private frame allocation, fill,
tile copy, interval lending or paired mapping rehearsal runs in this
path. The inherited display and 16 ring translations are metadata only.

The real snapshot reader scans the synthetic EFI table twice. A separate
display view goes through the backing reader, a pair of full layout
walks and four watched walks. Each pair checks all 1,048,576 entries
against the EFI baseline, the 64 KiB backing and the observed Pro layout.
The final synthetic pattern check covers every entry including flags,
scratch runs and the guard. Only the table and reader scratch use RAM.
The real wake adapter then runs against simulated register pages.

Both disabled and enabled-empty completed five samples, preserved the
ring, released wake and closed all 16 wake views. All 19 pre-wake
refusals had zero wake write attempts and zero blitter samples. Cases
include remote aliases, ring boundaries, transient and stable drift,
truncation, changed panel or PCI state, CPU alias and cache errors,
lost fencing and failed final binding. The platform, PCI requester,
cache, EFI binding and DMA fence inputs are modeled. CPU exclusion and
EFI import have separate host regressions. No hardware ownership,
physical timing improvement or enabled-empty native acceptance follows.

Passed `make test-pro121-wake test-pro121-owner test-pro121-efi-import
test-intel-gt-access`. No native changes, reset, retirement, VT-d
activation, USB timing changes, SSD intervention or Wi-Fi access.

### Streamlined five-point profile · 21 December 2026

From `28800119a`. The dedicated `build/pro121-stream/native.elf`
requires `srvros.pro121-bcs=stream` in the exact one-shot EFI recipe.
The original `first` and `init` images retain their own admission rules.
The streamlined probe omits both private frame allocations, tile fill
and readback, and the paired mapping rehearsal. It keeps the inherited
framebuffer and the permanent 64 KiB firmware ring reservation.

After EFI admission and the paired kernel import, the display reader
checks the image and tail, then performs six complete walks before
wake. Each pair checks the layout, all 1,048,576 raw entries against
the imported baseline and all 16 ring translations. The last two pairs
share a drift baseline and require four matching requester snapshots,
CPU root and cache rechecks. The final ordered comparison precedes
scratch classification and erasure. The existing guarded wake still
checks the EFI binding before the first handshake write. Receipt replay
uses `pro121_init_report.replay(..., stream=True)` and requires the
stream marker before wake, with no private or paired rehearsal records.

`make vm-pro121-stream` built the native image and a separate guest
fixture. Under OVMF/KVM the guest compared its display walks to the
imported EFI fixture, observed five enabled-empty samples in RAM,
released simulated wake and closed all 16 views. It saved and unmounted
the emulated USB volume and reached the default boot stand-in. Without
a handoff it recorded refusal. Without a verified USB volume it refused
to save or reset. The VM exercises shared mapping gates and the wake
adapter with simulated hardware and platform inputs. It does not boot
the native ELF on a physical GPU or measure any timing improvement.

Host regressions passed for wake, private frames, CPU exclusion, EFI
import and GT access. The original init image rebuilt. The stream
adapter accepted both stable states and refused all 19 pre-wake faults
without wake writes or blitter samples. No physical staging, GPU reset,
retirement, VT-d activation, USB timing change, SSD intervention or
Wi-Fi access.

### Streamlined observation timing · 21 December 2026

The stream image samples the same fenced TSC as the EFI handoff after
point zero and after verified wake release. It emits both values only
after closing the temporary wake views. Receipt replay requires import,
first sample completion, release and survey end in strict order. No
console output was added inside the wake lease.

For comparison, the three archived init observations of release
`8aa3bdedad27991c` spanned 2,825.46–2,825.56 ms from import to survey
end using the Pro's prior 2,700 ticks/µs calibration. Their point-zero
times were relative to wake only. Compare the complete intervals directly
and label any reconstructed historical point-zero timing as an estimate.
The elapsed time from EFI start includes variable loader time.

### Native streamlined survey · 21 December 2026

Source `3840c63ef`, release `7808a276ec364cc6`, USB session
`session-000663284e18561a-00`. The three receipts replayed successfully.
Ubuntu boot ID changed, the one-shot entry cleared and the exit checkpoint
passed. The operator confirmed automatic return to Ubuntu.

Point zero completed 2,681.870 ms after import and 7,916.625 ms after
EFI observation began. Import to survey end measured 2,787.832 ms,
37.630–37.731 ms shorter than the three previous init trials. Subtracting
each old wake tail and assuming the same remaining reporting overhead
gives an estimated median first-sample advance of 37.684 ms. This is one
stream boot. The old logs lack absolute point-zero stamps.

All five samples showed a disabled blitter. The three full table pairs
matched, no private frames were allocated and the 16-page reservation
remained sealed. Wake released in 107,419 µs with all 16 views closed.
No mapping writes, firmware or peer exclusion, ownership or retirement
grant. The SSD continuity, VT-d inactive and Wi-Fi fence checks passed.
No enabled-empty qualification or rearm.

### Mapping survey consolidation investigation · 21 December 2026

The two kernel import walks bind the handoff and reject aliases of
the NVS pages and the protected run. The six subsequent display walks
check high-low-high PTE reads, plane and fence stability, PSR, endpoints,
view closure, time limits and exact agreement with the imported table.
The first pair precedes CPU exclusion. Four requester snapshots bracket
the two later pairs, each followed by a sole-root and cache recheck.
These are sampled observations. Neither the sealed software port nor
agreement across samples establishes continuous exclusion of other writers.

A change confined to an omitted walk is indistinguishable from a clean
boot to the remaining walks. Reusing an earlier hash, copying the saved
table, or rereading just the ring and framebuffer would miss such a
change elsewhere. Combining two high reads into one also loses the
torn-read check. Preserve the number and order of live reads, the
intervening guards and the final EFI comparison before wake.

**RAM-only alternative.** The current stream classifier requires the
entire off-aperture interior to be a single present stolen page with
flags 1. It must also match slot zero and every slot from 16,383 through
the final guard. Those runs establish the required group size, uniformity,
longest run and cross-region sharing. Check every intervening aperture
slot for present addresses above bit 38 or extra references to the page.
Other gap entries remain subject to the independent EFI, framebuffer,
layout and ring checks. These predicates permit one read-only linear
classification instead of sorting the saved words by 27 address bits.
This argument applies only to the fixed stream acceptance predicate.
Keep the general classifier for reports and other layouts.

**Evidence.** The host reader refused a flag change isolated to either
import walk. At remote entry 700,000 the stream adapter rejected a flag
change and a second-high-word change independently in each display walk.
All twelve cases closed the mapped views, preserved the reservation and
reached neither wake writes nor blitter sampling. The two classifiers
agreed on 66 synthetic tables (19 accepted, 47 refused), including extra
aliases, guard drift, high address bits and changes to the whole group.

Five clean host iterations averaged 275.616 ms CPU for grouping and
5.656 ms for linear classification, excluding fixture copies. Do not
project that difference onto native boots. Only the first pair had
individual native durations (424.599 and 424.206 ms). If the other
four walks cost the same on average, about 137 ms of the 2,681.870 ms
to point zero remains for **all** other work. Before replacement,
compare both predicates on the same saved native table before erasure,
time them separately and reject any mismatch. Keep both outside wake.

Passed `make test-pro121-wake test-pro121-private test-pro121-owner
test-pro121-efi-import test-intel-gt-access`. Host tests only. No
native change, reboot, GPU reset, retirement, VT-d activation, USB
timing change, SSD intervention or Wi-Fi access.

### Same-snapshot classifier timing trial · 21 December 2026

`make vm-pro121-compare` builds the separate `srvros.pro121-bcs=compare`
profile in `build/pro121-compare`. Retain two kernel import walks and
six full display walks. After the final EFI comparison, time the linear
predicate, recheck all 1,048,576 ordered entries against the import,
then time the destructive grouping predicate on that same RAM table.
Grouping never starts after an intervening mismatch. Erase scratch on
either outcome. Only two acceptances, exact equality and increasing
timestamps can reach the remaining platform, ring and wake checks.
Neither timing nor the comparison requires a new GPU access.

The `pro121-compare` row records four ordered TSC readings before
wake. Replay with `pro121_init_report.replay(..., compare=True)`.
Report each classification and the intervening check separately.
Linear always runs first, so cache state and measurement order may
affect this single comparison. A native result is pending.

The OVMF guest used the shared predicates with the imported synthetic
table. It rejected a changed aperture flag, both disagreement directions,
joint refusal, a failed equality check and two invalid intervals. The
clean enabled-empty fixture completed the guarded survey, saved the
USB receipt and returned to the default boot stand-in. Missing handoff
and missing storage controls also passed.

Host tests passed for 66 table classifications, both stable queue
states, 37 pre-wake refusal cases in the compare adapter, receipt replay,
private RAM, CPU exclusion, EFI import and GT access. No change to GPU
reset, retirement, VT-d, USB timing, SSD handling or Wi-Fi fencing.

### Native classifier comparison · 21 December 2026

Release `7431edf0a2f5341f` from `c3b6d9717`, session
`session-0006632898d72b6c-00`. All three USB receipts verified. Both
classifiers accepted before wake. The full intervening comparison
matched every ordered entry. At 2,700 ticks/µs, linear took 1,604,452
ticks (0.594 ms), rechecking took 3,238,642 (1.199 ms), and grouping
took 124,874,920 (46.250 ms). The difference was 45.656 ms in one
fixed-order trial. A linear-only boot has yet to measure the impact on
time to point zero. The comparison boot reached that point 2,683.535 ms
after import.

All five blitter samples were disabled. Wake released in 107,234 µs,
all 16 views closed, and the protected 64 KiB interval remained sealed.
No mapping writes, retirement or ownership grant. SSD continuity,
VT-d inactive and Wi-Fi fencing checks passed. The exit checkpoint was
present, Ubuntu boot ID changed and the one-shot entry cleared.

The operator confirmed automatic Ubuntu return from the comparison trial.

### Linear classifier timing trial · 21 December 2026

The opt-in `srvros.pro121-bcs=linear` image built by
`make vm-pro121-linear` retains both full kernel import walks and
all six display walks. Each display pair still requires full-table
agreement, the ring reservation and its backing. After the final
ordered EFI match, run only the read-only linear classifier and
recheck every entry against the import before erasing scratch.
Classification failure, lost equality or invalid intervals prevent
the guarded wake. The full-table recheck is timed separately in RAM.
The general grouping code is excluded from this probe.

Replay `pro121_init_report.replay(..., linear=True)` with the original
three USB receipts. Compare import to completion of sample zero against
the grouped stream boot (2,681.870 ms) and the dual-classifier boot
(2,683.535 ms), at the prior calibration of 2,700 TSC ticks/µs.
Include EFI start to sample zero separately because loader times vary.
The grouped stream boot had no post-classification comparison. These
single-boot differences include changes in survey and reporting times.
Native timing is pending.

OVMF/KVM verified the synthetic EFI import, linear-only admission,
five predicate and timing refusals, five enabled-empty points, wake
release, USB persistence and default return. Missing handoff and
missing storage controls passed. Host tests passed for both stable
states and 35 pre-wake refusals in the linear adapter, receipt replay,
private RAM, CPU exclusion, EFI import and GT access. GPU reset,
retirement and VT-d remain blocked. No USB timing, SSD handling or
Wi-Fi fencing changes.

### Native linear trial with enabled-empty blitter · 21 December 2026

Release `e94df44528f72134` from `a362e5ed7`, session
`session-00066329c6cc322d-00`. All three USB receipts verified.
Ubuntu boot ID changed, the one-shot entry cleared and the exit
checkpoint passed. The operator confirmed automatic return to Ubuntu.
Both import walks and all six display walks passed.
Linear classification took 0.593 ms and the separate full-table RAM
recheck took 1.182 ms. The first sample completed 7,855.683 ms after
EFI observation started and 2,637.931 ms after import, 43.939 ms earlier
than the grouped stream run and 45.605 ms earlier than the comparison
run. These are observed single-boot differences.

All five samples from 2,052 to 105,377 µs relative to wake showed
head and tail zero, start 0x03eef000, control 0xf001 and low/high
status 1/0. The enabled-empty path selected preserve_firmware and
kept the 64 KiB interval sealed. Mapping records matched the previous
disabled comparison boot. This does not identify the cause of the
different queue state. All three routing samples showed no active
mailbox and display audio bus mastering enabled. Firmware and peer
exclusion remain unproven. No mapping or retirement authority.

Wake released in 107,242 µs, all 16 views closed, and no mapping
writes occurred. SSD continuity, VT-d inactive and Wi-Fi fencing
checks passed. No reset, retirement, USB timing changes or rearm.

### Exclusive ownership after both five-point states · 21 December 2026

**Decision.** Keep native flips, GPU reset, retirement, mapping changes
and VT-d activation blocked. The enabled-empty boot closes the missing
physical observation for **preserving** the firmware queue. Neither
state establishes exclusive use of the device. In particular, do not
treat an enabled empty ring as disabled, borrow it, or release its 16
pages on a disabled boot.

The [host replay](../../tools/pro121_queue_review.py) verifies each
archive independently before comparing records. It uses the raw
cumulative receipts, workspace hashes and the matching profile. It
does not combine assurances across boots.

| Release | Five BCS samples | Gap between first two routing samples | Gap between last two |
| --- | --- | ---: | ---: |
| `7808a276ec364cc6` | disabled | 106,093 µs | 1,992 µs |
| `7431edf0a2f5341f` | disabled | 105,911 µs | 1,991 µs |
| `e94df44528f72134` | enabled empty | 105,915 µs | 2,002 µs |

The display, register, framebuffer translation, ring translation and
full GGTT records agreed across all three boots and all three recorded
mapping stages. These fingerprints cannot distinguish the queue states
or detect silent pixel writes. All nine routing samples showed inactive
mailboxes and display audio bus mastering enabled. The gaps are from
the end of one routing sample to the beginning of the next. They are
not a measurement of actual firmware or DMA activity.

| Required same-boot assurance | Outcome in each boot |
| --- | --- |
| Firmware | EFI exit and a sealed SrvrOS port leave runtime firmware and SMM access unresolved. |
| Engines | Empty sampled queues and clear pending bits do not drain execution, posted writes or prefetch. |
| DMA | Shared translation was off twice. The 23 other master enables do not establish traffic. Both SSD engines were running. Wi-Fi remained fenced. |
| Readers | Primary A was stable. Auxiliary check reason 6 remained. No prior-reader completion or buffer reuse fence was issued. |
| Cache | The 4,160-page temporary CPU exclusion closed before the requester checks. It supplied no writable alias or device visibility guarantee. |

All [eight completion obligations](../../kernel/include/srvros/intel_completion_audit.h)
remained open in every boot. The five [handoff assurances](../../kernel/include/srvros/scanout_handoff.h)
are separate requirements. Neither is a count of failed mapping walks.

#### Which path is closest?

* **One reversible display-only excursion.** The 7,407 external pages
  before the ring fit one aligned 4,160-page slot. The 51 possible
  starts overlap. Only GPU pages [8704,12864) have the temporary CPU
  guard evidence. This path can keep the original untouched and avoid
  changing translations. It needs an owner for both surfaces, all
  aliases, visibility and the plane, plus a protected fresh baseline.
  Prove the forward and reverse latches and independent reader
  retirement before restoring the spare. Continuous rotation with
  only these two images would eventually overwrite the original.
* **Two private surfaces.** The external run falls 913 pages short
  for two complete slots. Publishing private RAM elsewhere adds GPU
  address ownership, removal of conflicting access, translation
  invalidation and verified restoration. The repeated off-aperture
  scratch mappings are occupied. The [Air bootstrap](../../kernel/diagnostics/intel_bdw_gt_bootstrap.c)
  requires device 1626 and platform-specific prerequisites.
* **Native code boundary.** The [primary flip core](../../kernel/diagnostics/intel_bdw_primary_flip.c)
  accepts 162b only in the hosted Pro model. It requires the caller
  to maintain ownership through every access. The Air adapter and
  completed simulated flips do not supply this provider. A live latch
  alone never releases the outgoing image.

Prioritize a provider capable of preventing conflicting firmware,
engine and peer access to both data and control paths, then completing
earlier work before capturing a fresh baseline. The [destination
protection review](macbookpro12-1-vtd.md#continuous-protection-of-the-inherited-spare-after-the-transfer-expansion)
found no such mechanism under these constraints. Another quiet queue
sample cannot supply it. Keep using inherited framebuffer presentation.
No physical retrial is needed for this decision.

From the checkout, with the recorded local archives available, run

```sh
h=../hardware-macbookpro12-1
python3 tools/pro121_queue_review.py --stream "$h/stream-7808a276ec364cc6" \
  --compare "$h/compare-7431edf0a2f5341f" --linear "$h/linear-e94df44528f72134"
```

Host checks passed for post-exit acquisition, original-plus-one,
transfer, private desktop, pipeline, EFI import and the shared primary
flip core including sanitizers and image isolation. The single-lease
model detected generation loss at all 400 checkpoints and retained
47 fault cases. Simulated silent firmware and DMA writes still escaped
all 400 checks when the provider failed to report them. This demonstrates
a limitation of polling, not an observed write on the Pro. The queue,
continuity, EFI report, isolation, exclusion and VT-d suites passed
23 tests. Offline replay also rejected ten altered copies of each of
the three sessions with updated test hashes. No hardware changes.

### Display-only guard for the existing spare · 21 December 2026

Investigated one reversible excursion on 162b with the inherited mappings
unchanged. The [host fixture](../../tools/test_pro121_owner.c) exercises
the [VMM mutation gate](../../kernel/src/memory/vmm.c) using synthetic
page tables and reserved tags. It asks whether a mapping would pass that
gate, without installing the requested mapping or reading device memory.
Both queue states require the same 64 KiB reservation.

| CPU guard held in RAM | GGTT pages admitting a new writable alias | How the observer can read the table |
| --- | ---: | --- |
| Existing Pro coverage | 2,039 of 2,048 | Ordinary read mappings denied for pages 17–25 |
| Spare and ring with 12 fixed read-only leaves | 2,038 of 2,048 | Reuse fixed leaves for 17–25 and 31, map the rest normally |
| Hypothetical full-table reservation | 0 of 2,048 | All ordinary read mappings denied |

The [current check](../../kernel/src/drivers/pro121_owner.inc) closes
before subsequent observation. Extending its lifetime alone conflicts
with the temporary read mappings in
[backing_map](../../kernel/src/drivers/intel_display_probe.c). Both
aperture windows are needed because each allows at most 4,096 pages.
The fixture confirmed rejection of a combined 4,160-page window.

The second configuration splits the spare into 4,000 and 160 pages in
each view. A third backing span protects stolen pages [16112,16128)
and all 16 port slots cover aperture pages [16111,16127). Frozen leaves
cover the fence array, primary control and ten table pages. Writable
leaves failed admission. The guard rejected replacement aliases,
permission upgrades and removals, and the held check failed with
interrupts enabled. The primary is read-only here. No writer was granted.
An unguarded entry elsewhere could introduce a new GPU alias even when
all nine spare table pages stay fixed.

The third case deliberately assumes a fourth reserved span for the
entire GGTT. This is an upper bound, with no evidence for such tags on
the physical BAR. It prevents the full walk needed after protection
starts. Closing for a walk breaks continuity. The existing 18 read-only
slots cannot pin 2,048 leaves.

A future CPU component would need an independently guarded MMIO range
with a single owner-bound read-only inspection window, checking the
exact table page, root, cache attributes and revocation before reuse.
Test stale handles, concurrent mutation, failed unmap and loss of
ownership in RAM before considering native work. This still leaves
indexed register access, firmware, engines, DMA, original-image aliases,
visibility and reader completion outside the proof. The current
single-root, interrupts-masked check cannot span normal desktop use.
Neither observed queue state permits a spare write or flip.

Passed host targets `test-pro121-owner`, `test-pro121-post-exit`,
`test-pro121-flip-ownership` and `test-pro121-original-flip`. No native
changes or boot trial.

### Protected read-only GGTT inspection in RAM · 21 December 2026

The [host model](../../tools/pro121_inspection_model.h) separates a
permanent denial of ordinary mappings of the 8 MiB table from one
private 4 KiB inspection slot. This is a proposed policy, separate
from the actual VMM guard above. The [post-exit test](../../tools/test_pro121_post_exit.c)
now routes both complete GGTT walks of the existing snapshot collector
through this slot. It assumes an exclusive provider with completed prior
work, a sole root, masked interrupts and no preexisting aliases. There
is no parent release between reads and no assumption of RAM tags on
the MMIO range.

Each use binds the owner, provider generation, root, next block and
nonwrapping serial. Only the exact next page can be read, with fixed
supervisor read-only, NX and cache flags. The simulated translation and
leaf must agree before and after reading into scratch. The caller gets
the data only after removal, simulated invalidation and revalidation.
Uncertain cleanup quarantines the slot and keeps the software claims.
A reset in the fixture starts an independent experiment.

The success case inspected 1,048,576 entries twice in 4,096 slot uses,
with 27 additional register reads. The collector compared both passes
and the historical digest before exposing the 4,160 spare entries.
Thirteen failure modes at six positions stopped all 78 captures.
Other checks covered partial and large overlaps, competing acquisition,
stale tickets on the same page, serial exhaustion, unchanged output on
failed invalidation, final-entry drift and root loss after publication.
Run `make test-pro121-post-exit test-pro121-owner test-pro121-single-lease`.

Continuous exclusion is an input to this experiment. Two equal walks
cannot detect a silent external write followed by restoration. The
model supplies neither actual page-table or TLB enforcement nor proof
of firmware, engine or DMA exclusion. It grants no display writer,
native flip or GPU operation. No native code or boot payload changed.

### Host VMM inspection of the Pro GGTT · 21 December 2026

The [host-only fixture](../../tools/test_pro121_vmm_window.inc) exercises
the actual VMM map, lookup, unmap, mutation barrier and whole-root alias
walkers on synthetic four-level tables. Run `make test-pro121-owner`.
The GGTT has no simulated PMM reservation in this test. The same guard
covers the spare and the inherited 64 KiB ring throughout collection.
A separate generated reference supplies expected register and table
digests. No device address is dereferenced.

The experiment holds the guard in CHECKING from before the first alias
census through final validation. This blocks *all* ordinary VMM changes,
including unrelated mappings and early guard close. Only the fixture
invokes the private mapping routines for a fixed slot on preallocated
tables. It verifies the exact supervisor-only, read-only, NX, PAT index
2 leaf and the absence of other table aliases before and after each
synthetic read. The result stays in scratch until removal, lookup and
the host invalidation check succeed. The native invalidation instruction
is unchanged. The host callback models stale translations and cannot
certify a physical TLB flush.

Two matching walks used 4,096 mappings and 8,192 invalidation callbacks.
Seventeen separate fault processes retained the guard. A prior 4 KiB
or 2 MiB alias and an occupied slot stopped admission. Root, IRQ, write
protection, epoch, PTE, alias and cleanup faults stopped publication on
table page 17. Final-entry drift failed the second walk. A failed guard
is never reused. No production entry point or new mapping permission
was added.

This fixture requires one root and masked interrupts. It cannot run as
a long-lived desktop service. A more selective policy would have to
exclude new table aliases and slot changes while admitting safe unrelated
mappings. Host execution supplies no firmware, engine or DMA exclusion,
cache qualification or native display authority. The original display
and spare remain untouched.

Host regressions passed for `test-pro121-post-exit`,
`test-vmm-alias-inventory` and `test-vmm-reserved-guard`, including
the Air7,1 selector, compiled weakening controls and guard sanitizers.
The freestanding preprocessed VMM source matched the parent revision
byte for byte with host test macros absent.

### Selective VMM protection during inspection · 21 December 2026

The [host policy](../../tools/pro121_selective_guard.inc) replaces the
fixture's long CHECKING interval with an ACTIVE guard and an inspection
borrower. The additional filter runs after normal VMM refusals and only
when both host and inspection test macros are defined. The borrower
blocks early close. Ordinary mutations stop briefly while the private
slot changes, during another mutation and at detachment. No protection
is dropped to admit an ordinary mapping.

The test admits supervisor leaves from a synthetic RAM interval
[0x40000000,0x50000000) in the existing 2 MiB virtual region. It checks
the old physical leaf on protect and remove, the requested frame on
map, and the unique parent path to the slot. The latter excludes a
second virtual path to the same PTE. The slot, page-table frames,
graphics MMIO, GGTT, spare and blitter ring remain excluded. Neither
new page-table allocation nor a second root is allowed.

Each of 4,096 reads exercises ordinary map, ensure, lookup, permission
change and removal twice, using the adjacent virtual pages while the
slot is vacant and populated. A third mapping spans both entire walks.
The test counts 8,192 complete ordinary cycles, 24,578 ordinary
invalidation callbacks and 8,192 inspection callbacks. It rejects
nested mutations, early release, stale handles and changes to the
inspection slot. The 23 isolated failure cases include existing and
late page-table aliases, a shared leaf table, lost epoch and borrower
replacement. Failure retains the guard.

This is serialized interleaving with one synthetic root and masked
interrupts. It does not establish concurrent desktop or SMP safety.
A next host test can admit multiple disjoint preallocated leaf tables
while proving the inspection path stays unique. Firmware, engine and
DMA exclusion still require independent evidence. No native flip,
GPU reset, retirement or VT-d activation was attempted.

Passed `test-pro121-owner` normally and with AddressSanitizer and
UndefinedBehaviorSanitizer, plus `test-vmm-alias-inventory` and
`test-pro121-post-exit`. Freestanding VMM preprocessor output matched
the parent revision byte for byte.

### Three independent leaf tables under one root · 21 December 2026

Extended the [host selective guard](../../tools/pro121_selective_guard.inc)
to three preallocated 4 KiB page tables at directory indices 0, 1 and
511. The filter checks the full virtual region and the exact parent
entry for every table. Only the inspection leaf at 0x3000 is exempt
from the ordinary RAM census. The same leaf index in the other two
tables must remain ordinary RAM. Sparse holes and addresses outside
the approved directory cannot trigger new table allocation.

The [inspection fixture](../../tools/test_pro121_vmm_window.inc) keeps
one distinct RAM mapping in each table through both full walks and
checks them after every group of ordinary mutations. Each of 4,096
protected reads interleaves a map, ensure, lookup, protect and removal
in each table before and during the slot mapping. All 24,576 cycles
completed and both GGTT walks matched. The 30 retained failure cases
include seven new faults on table page 17. They cover a shared sibling,
detachment, swapped tables, another parent of the inspection table,
a 2 MiB replacement, a sibling mapping a page-table frame and a sibling
alias of the inspected GGTT page.

This is still a serialized host test with masked interrupts, one CPU,
one root and one directory. It does not qualify multiple address spaces,
dynamic allocation, TLB shootdowns or native display ownership. No
kernel or device code changed in this step.

Normal and AddressSanitizer/UndefinedBehaviorSanitizer runs of
`test-pro121-owner` produced identical results. The
`test-vmm-alias-inventory` and `test-pro121-post-exit` targets passed.

### Controlled address-space switches in the host VMM · 21 December 2026

The [root inventory](../../tools/pro121_peer_roots.inc) registers two
preallocated, disjoint four-level address spaces after acquiring the
inspection guard. Both remain registered through both complete GGTT
walks. Each maps a different synthetic RAM frame at the same virtual
address. The inspection root retains its three leaf tables. The
ordinary sole-root diagnostic continues to reject registered peers.
For this fixture only, the [alias walker adapter](../../tools/pro121_alias_roots.inc)
requires the kernel root to be current and checks the exact peer
registry, occupancy, frame identities, parent links and permitted leaves.
The host mutation gate also checks the current and requested roots.

[Switch tests](../../tools/pro121_peer_switch.inc) use the VMM's public
switch function with a simulated CR3. Rejected targets are tested at
the mutation gate because the public void API traps on a refused foreign
switch. Each allowed route goes from the owner to peer 1, then peer 2,
then the owner. The private slot must be vacant, its invalidation
confirmed and the read serial and ownership epoch current. Each peer
can map, protect and remove one private RAM leaf. A peer cannot leave
with that temporary mapping present, change another root or use the
inspection slot. The owner rechecks all roots before publishing the
staged page. Only a successful round trip permits collection to continue.

The first round follows removal of GGTT page 17. Subsequent rounds
follow each 64-page group, including the end of each pass. The clean
run completed 65 rounds, 130 peer visits and 195 switches. All 4,096
protected reads and 24,576 ordinary owner mapping cycles completed.
Fifteen peer fault cases stop before publishing page 17. They cover
registry, mapping and control-state drift on either peer and an alias
introduced on resumption. Failed cases retain the guard until the
host process exits, even when the simulated CPU remains on a peer.

The test uses one CPU with interrupts masked, fixed peer lifetimes and
synthetic tables. It does not run the desktop scheduler or qualify
preemption, live root creation, cross-CPU invalidation, or device
exclusion. Native GPU reset, retirement and VT-d remain blocked.

Normal and AddressSanitizer/UndefinedBehaviorSanitizer runs of
`test-pro121-owner` matched, including all 45 retained failures.
`test-vmm-alias-inventory` and `test-pro121-post-exit` passed. The
native freestanding VMM preprocessor output was byte-identical to
the parent revision.

### Preemption and cancellation during inspection · 21 December 2026

The [deterministic host scheduler](../../tools/pro121_preemption.inc)
injects requests into the existing three-root VMM fixture. It rotates
among six points before mapping, in the map invalidation callback,
with a validated leaf, halfway through staging a page, in the unmap
callback and after verified removal. A request in a critical section
sets a pending flag. Dispatch waits for an empty slot and a confirmed
invalidation. No actual interrupts or scheduler changes are involved.

The continuation records the kernel root, guard epoch, read serial,
completed page count and invalidation count. During suspension a second
read is refused. Both peer address spaces run before the owner resumes.
Before publishing the staged page the fixture checks the continuation
against current state, the peer inventory and the absence of aliases.
It consumes the continuation once. Both full walks matched after 65
requests, 44 deferred dispatches, 65 resumes and 195 simulated switches.

Cancellation was tested at all six request points, on either peer,
on return to the owner, immediately before publication and immediately
before publication of the final page of the second walk. All 11 cases
left the interrupted page's destination unchanged and produced no live
snapshot. Clean cancellation returns to the owner, verifies removal,
unregisters peers, removes temporary RAM mappings and closes the guard.
A failed unmap during cancellation instead retains the guard. Altered
epoch, serial, root, progress and an unexpected peer alias also block
resumption. These are isolated fixture processes, with no native recovery
claim for an interrupted switch.

The next limitation is asynchronous work. These tests use one CPU,
fixed roots and deterministic callbacks with masked interrupts. They
cannot establish real preemptive, SMP, firmware or device exclusion.
No production scheduling, USB timing or hardware settings changed.

The `test-pro121-owner` cases produced matching results in optimized
and AddressSanitizer/UndefinedBehaviorSanitizer builds, including 51
retained faults. The alias-inventory and post-exit regressions passed.

### Asynchronous requests during recovery · 21 December 2026

The [Linux host producer](../../tools/pro121_async.inc) posts batches
from a pthread and sends SIGUSR1 to the inspection thread. The handler
only posts a semaphore. One notification is in flight at a time, with
separate acknowledgements for delivery and batch publication. The
fixture controls when the producer can start and when the owner must
collect its reply. The first delivery is requested with the inspection
leaf live. Further requests start on peer 1 and are consumed on return.
The worker and signal handler never mutate page tables.

The [scheduler fixture](../../tools/pro121_preemption.inc) retains one
continuation and revalidates it after every round. It services at most
four consecutive rounds before resuming a page. This is a test bound.
A fifth request stops inspection with the guard retained. Cancellation
takes priority over another round and discards all pending work. The
owner services the queue only after confirmed removal and revalidation.

The successful burst included three repeated interruptions during
recovery. Both GGTT walks matched over 4,096 reads with 68 requests,
65 completed resumes and 204 controlled switches. Four queued batches
produced one winning RAM mapping, one stale epoch and two collisions.
The losing batches could not remove the winner. All nine protected
mapping attempts failed. The cleanup fault replaced the winning mapping
before removal. Its replacement survived and the guard stayed held.

Run `make test-pro121-owner` for the full fixture. The five threaded
cases are `async-run`, `async-cancel`, `async-storm`, `async-stale` and
`async-cleanup`. Each adverse case stopped before publishing page 17.
Only clean cancellation released the guard among those four cases.

This tests real host signal delivery with controlled timing and
serialized VMM operations. Arbitrary native interrupt timing, simultaneous
page-table writers and cross-CPU invalidations remain unqualified. No
production scheduling, device code or boot configuration changed.

The optimized and AddressSanitizer/UndefinedBehaviorSanitizer runs of
the owner cases produced identical output, including 54 retained faults.
All five threaded cases passed under ThreadSanitizer. The alias-inventory
and post-exit regressions passed.

### Parallel host writers and cross-CPU invalidation · 21 December 2026

The [parallel fixture](../../tools/pro121_parallel.inc) runs four Linux
threads against one synthetic root during inspection of GGTT page 17.
The coordinator validates the existing tree before and after each batch.
The host mutation filter admits two writers only for the scheduled
operation and preallocated ordinary leaves. The VMM lookup counter is
thread-local for this fixture. No worker allocates a page table or
dereferences a GPU address.

In each of 32 rounds the writers map, remove write permission from and
unmap distinct leaves through the public VMM calls. A barrier in the
invalidation callback confirms both calls are in flight after their
stores. The coordinator and fourth participant also attempt prohibited
operations. In the second half of each round the writers compete for
one leaf. A host-only atomic claim selects a single winner and only
that writer can downgrade or remove the leaf. The run observed 96
overlapping pairs and 32 single-winner races.

Each participant keeps simulated translations. Acknowledgements must
match the CPU, root, guard epoch, read serial, invalidation generation
and virtual page. The coordinator delays CPU 3 on each invalidation,
checks that three replies cannot authorize reuse or release, then
requires all four replies and cleared translations. The successful
run covered 288 ordinary page invalidations plus the inspection slot
itself for 1,156 acknowledgements. Both full GGTT walks matched.

Ten failures retained the guard before page 17 could be published.
They cover an omitted reply, replay, duplicate CPU, wrong root, epoch,
serial, address or generation, a stale slot translation and stale write
access after a permission downgrade. The fixture injects these faults
in the simulated CPU or reply data. It does not send real processor
interrupts, perform hardware TLB invalidation or establish native SMP
safety. It assumes fixed membership and a stable page-table hierarchy.
No scheduler, driver, device configuration or boot changes.

Run `make test-pro121-owner` for the complete suite. The optimized
suite passed with 64 retained failures. All 11 new `smp-*` cases passed
under ThreadSanitizer and under AddressSanitizer/UndefinedBehaviorSanitizer.
The alias-inventory and post-exit regressions passed.

### CPU membership and address-space lifetime · 21 December 2026

The [host membership fixture](../../tools/pro121_membership.inc) combines
the registered peer roots with concurrent writers at GGTT page 17.
Four threads still participate in the test barriers. Logical CPU 3
leaves the target set after invalidation 2, stays offline for 3 and 4,
then rejoins with a new incarnation before the next cache fill. Its
old translations are drained before departure. A dirty rejoin attempt
is rejected. Each invalidation freezes the online mask and CPU
incarnations, and refuses membership changes while replies are pending.
The successful run requires 1,154 replies for 289 invalidations.

The [worker barriers](../../tools/pro121_parallel.inc) model delay in
logical ticks. The last reply at tick 3 succeeds. A reply at tick 4
cannot clear the expired operation even though the translation has
been removed. Separate cases reject a prior CPU incarnation, a changed
target mask, rejoining mid-operation and a replay from before departure.
All five failures stop before publishing page 17, retain the guard and
keep both peers registered. Three ticks is a fixture boundary with no
native timing implication.

The public VMM destroy operation returns no status. The fixture checks
the registry, tracked tables, simulated CR3 and retirement log after
every attempt. All 14 attempts on the successful path were refused
during the live inspection, pending invalidation, peer execution and
final check. Both peers stay registered through guard closure. After
the workers have joined, the owner has resumed and the guard has
closed, explicit retries retire each peer's three table frames in
reverse order followed by its root. All eight synthetic releases are
checked and the ordinary sole-root predicate must pass again.

These are logical membership changes on a host. They do not exercise
processor hotplug, device DMA, real TLB shootdown or production address
space destruction. No native code, boot payload or device settings changed.

All six `life-*` cases passed in optimized, AddressSanitizer plus
UndefinedBehaviorSanitizer, and ThreadSanitizer builds. The complete
optimized `test-pro121-owner` cases included 69 retained faults.
`test-vmm-alias-inventory` and `test-pro121-post-exit` also passed.

### Selective VMM integration review · 21 December 2026

Reviewed device branch commit `5e3ec31a2`. The next useful milestone is
a **VM-only, single-root inspection of synthetic data**. Keep normal
desktop integration and hardware access blocked. No additional host
stress count can establish how the loader's page tables behave.

#### What the existing evidence covers

The host suite uses actual VMM mutators with a test-only root predicate,
a [synthetic tree](../../tools/pro121_selective_guard.inc), direct calls
to private map/unmap implementations and simulated invalidation callbacks.
The [parallel fixture](../../tools/pro121_parallel.inc) freezes specific
preallocated paths before releasing the writers. Its membership, tick
deadline, shadow translations and retirement log are test inputs. The
[alias adapter](../../tools/pro121_alias_roots.inc) substitutes a host
predicate only for the walker. The shipping walker still requires a
sole kernel root. A fresh freestanding VMM compile with the repository
flags and a 2 KiB frame warning limit passed. The object contains the
reserved guard and none of the tested host inspection symbols.

The existing [EFI VM entry](../../kernel/diagnostics/pro121_efi_vm.c)
initializes PMM and VMM but passes the generated reader to the collector.
A successful EFI import does not exercise a real slot load or permission
fault. In the Pro path the [CPU check](../../kernel/src/drivers/pro121_owner.inc)
closes before later surveys. Simply extending that lifetime also prevents
the ordinary mapping used by
[backing_map](../../kernel/src/drivers/intel_display_probe.c).

#### New refusal probes

Temporary host variants were built under ignored build storage. No
process or VMM implementation was changed for this review.

* In the owner fixture, at the existing page-17 corruption point, OR
  bit 5 into `tables[2][0]` or `tables[3][3]` independently. Each
  accessed-only change retained the guard. Bit 6 on the read-only leaf
  also retained it. The host fixture compares raw synthetic entries and
  generates words without dereferencing the slot. Define which accessed
  transitions are permitted on present entries, keep unexpected dirty
  state on a read-only leaf fatal, and test against actual guest loads.
  Do not indiscriminately mask both bits or accept permission, address,
  cache or page-size changes.
* In a variant of [process mapping storage](../../tools/test_process_mapping_storage.c)
  with one tracked user page, make unmap return false without removing
  the translation and make destroy return without retiring the root.
  The checked helper retained one record and issued zero frees.
  Ordinary [process cleanup](../../kernel/src/process.c) dropped the
  record, issued one frame free and cleared the root after one void
  destroy request. This is a reproduced caller mismatch under injected
  refusal. It is not evidence of corruption on the laptop.

#### Required before the first VM run

1. Put a small freestanding inspection operation behind a dedicated
   diagnostic build. Bind the caller, guard epoch, root, full slot VA,
   target range and serial. Permit only an exact supervisor read-only NX
   leaf and reject early close, recursive access, alias creation and
   permission upgrades. Keep ordinary public mutations subject to the
   existing barrier. Use bounded preallocated scratch and verify kernel
   frame sizes. No pthread, signal, fixture globals or general bypass.
2. Resolve the actual loader hierarchy. [vmm_init](../../kernel/src/memory/vmm.c)
   inherits CR3 and [PMM](../../kernel/src/memory/pmm.c) uses a higher-half
   direct map. Inventory parent paths, large leaves, aliases, table frame
   ownership and cache types before admitting the test page. Host VA
   0x3000 and the fixture's physical constants are not reservations.
   Use an isolated synthetic source with compatible cache attributes.
   If a writable direct alias remains, refuse the exclusive case and
   report it. Do not split or retag inherited mappings to force a pass.
3. Use a separate one-vCPU guest entry after PMM/VMM initialization,
   before user roots or scheduling. Verify sole root, masked interrupts,
   write protection, NX, bounded execution and a safe return path.
   Verify each install, invalidation, actual read, removal and absence
   before reuse. Retain ownership and stop on uncertain cleanup.
   Do not connect the guest to real graphics or storage devices.
4. Give the VM its own serial assertions and negative boots. First
   prove an empty-slot map/read/revoke cycle and unrelated RAM changes.
   Alternate two distinct sentinel pages at one VA so a stale translation
   is observable. Test write and post-unmap faults only with controlled
   exception recovery. Reject wrong owner, generation, alias and cache
   drift. Then require two matching 2,048-page walks, unchanged neighbors,
   no surviving leaf or leaked reservation, and zero hardware grants.
   Compare ordinary and diagnostic image symbols and rerun host guards.

#### Additional gates before a scheduled or multi-CPU kernel

* Make unmap and destruction refusal actionable for every caller. Keep
  the frame, mapping record and root until successful retirement. Exercise
  retry, cancellation, exit and rollback with real process bookkeeping.
  The private retirement path currently halts on refusal. The ordinary
  path cannot safely treat a busy guard as absence.
* Coordinate [scheduler selection](../../kernel/src/scheduler.c) with
  switch admission before committing the next thread. The foreign-root
  switch API traps on refusal. Account for suspended kernel continuations,
  shared upper-half mappings, syscall switches, root creation/refresh and
  every direct page-table writer compiled into the selected image.
* Establish real locking, lifetime pins, captured CPU membership,
  remote invalidation delivery and bounded acknowledgement before
  reuse or destruction. Current VMM invalidations are local. Validate
  these separately with multiple running guest CPUs and observed
  translations. A four-vCPU machine declaration alone proves nothing.

The review reran `test-process-mapping-storage`, `test-vmm-alias-inventory`
and `test-pro121-post-exit` successfully. No VM or native trial ran.
Even a successful guest CPU guard would leave firmware, GPU engine and
DMA exclusion, cache visibility, plane ownership and reader retirement
unproven. Keep the inherited display, GPU reset and retirement blocked,
VT-d inactive for this work, USB timing unchanged, SSD undisturbed and
Wi-Fi fenced.

### Early-boot inspection window in QEMU · 21 December 2026

Run `make vm-pro121-window`. The [harness](../../tools/pro121_window_vm.sh)
boots a separate Limine ELF from a disposable FAT image. An 8 MiB
ivshmem file supplies synthetic GGTT entries. The harness checks guest
exit codes, debug console markers and byte equality of the backing file
after each boot. It uses no host disks as guest devices or PCI passthrough.

The [guest](../../kernel/diagnostics/pro121_window_vm.c) uses the real
PMM, inherited CR3 and VMM with interrupts masked, before scheduling or
user roots. Its private VMM build admits an aperture without stolen RAM
and restricts public mutations during the guard to one unrelated RAM
sibling. It verifies the whole aperture is unmapped before injecting a
conflict on its last page. Admission must identify that exact alias.
The guest removes its test alias before admitting the real guard.

Each request binds the owner, epoch, sequence, root, VA, page and flags.
A private three-table branch holds one supervisor read-only NX slot.
The guest checks PAT slot 3 for UC, verifies the exact leaf and counts
aliases before and after volatile loads. It verifies removal and a real
nonpresent read fault before publishing scratch data or reusing the slot.
[Fault recovery](../../kernel/diagnostics/pro121_window_fault.S) only
resumes the designated probe instructions with matching address and
error code. Unexpected failures terminate the guest without continuing
into normal startup.

On QEMU/KVM the following checks passed.

* Pages 0, 1 and 0 returned distinct then restored sentinels. The first
  write faulted with CR0.WP enabled. Competing removal, permission
  upgrade, recursive inspection, early close and invalid requests failed.
  The unrelated RAM sibling mapped, changed protection and unmapped.
* Two 2,048-page walks agreed with each other and the independent model.
  All 4,099 removals faulted on subsequent read. The private branch
  returned to empty, the guard closed and the PMM free count recovered.
* A two-vCPU boot refused entry. A separate single-vCPU boot with changed
  flags in the final PTE rejected the digest after verified cleanup.

The ordinary kernel built separately. Its preprocessed VMM matched
`1bb3d961f` and it had no guest entry or fault probe symbols.
`test-process-mapping-storage`, `test-vmm-alias-inventory` and
`test-pro121-post-exit` passed. This covers local CPU invalidation only.
Scheduled kernel integration still needs the lifetime, failure handling
and remote invalidation work above. The synthetic test establishes no
firmware, DMA, GPU or scanout ownership and enables no native operations.

### Scheduled inspection and root lifetimes · 21 December 2026

Run `make vm-pro121-schedule` for the separate one-vCPU guest. It reuses
the disposable synthetic GGTT and fault probes from `vm-pro121-window`.
The [scheduler fixture](../../kernel/diagnostics/pro121_schedule_vm.c)
uses SrvrOS thread allocation, selection, FPU save/restore, stack switch
assembly and CR3 switching. Interrupts stay masked. The test injects ticks
through `scheduler_preempt_tick`. It does not measure hardware interrupt
preemption or run userspace, process exit, syscall or device services.

The [inventory](../../kernel/diagnostics/pro121_schedule_inventory.inc)
admits just one additional registered root. It requires the expected PMM
tag and registry slot, no private tables, an empty lower half and the
same upper paths as the kernel, allowing accessed-bit differences on
present entries. These checks bracket each kernel inventory. An extra
private RAM mapping caused admission to fail. After unmapping, destruction
reclaimed the root and all three child tables. General process roots
still need a separate inventory of their private branches.

The [trial](../../kernel/diagnostics/pro121_schedule_trial.inc) passed on
QEMU/KVM. The live inspection leaf blocked selection before any scheduler
commit. A successful handoff required both slots empty, no borrower and
zero writers. The VMM consumed a single destination permit with exactly
one writer, the switch itself. The initial development run incorrectly
required zero at both points and stopped at the first handoff.

* Eight round trips during the two walks alternated explicit yields and
  four injected scheduling quanta. Twice the peer suspended in kernel
  CR3 and resumed there despite its separate address-space binding.
  The peer could use the unrelated RAM slot. It could neither inspect
  nor close the guard, create a root, refresh mappings or gain an alias.
* A pending continuation prevented destruction even after guard close.
  After peer exit the fixture reclaimed the stack and destroyed the
  root. A replacement worker reused the thread slot with a fresh ID.
  The stale ID was refused. Two worker lifetimes took 20 actual context
  switches including the final returns.
* Both 2,048-page walks and 4,099 revocation probes passed. The guest
  recovered its starting free-frame count. The changed final entry was
  rejected after cleanup and the two-vCPU negative boot refused entry.

This diagnostic uses the SrvrOS tree at `c29e677f9` plus these changes.
Companion pins remained ports `d1868d112`, apps `0f24b0aac` and widgets
`4c05fc09c`. All hooks are confined to the diagnostic build. The next
gates are private-root inventory, actionable teardown refusal with real
process records, interrupt-driven preemption and remote invalidation.
No native GPU, firmware or DMA authority follows from this result.

Regression checks passed for `vm-pro121-window`, `test-io-scheduler`,
`test-scheduler-status`, `test-scheduler-trace`, `test-process-mapping-storage`,
`test-vmm-alias-inventory` and `test-pro121-post-exit`. The ordinary kernel
built without the guest hooks. Its preprocessed scheduler and VMM sources
matched the baseline.

### Private mappings and retryable retirement in the scheduled VM · 21 December 2026

The updated `make vm-pro121-schedule` uses the [process fixture](../../kernel/diagnostics/pro121_process_vm.c)
with the kernel's process slots, image generation, mapping array, heap,
PMM, futex records and VMM. The companion pins remain as above, on the
SrvrOS baseline `c7dfd75d2`. The guest warms the heap for the full
65,536-record allocation before sampling free frames because the heap
retains its chunks. It also checks live heap usage after each release.

The [private walk](../../kernel/diagnostics/pro121_schedule_inventory.inc)
now checks the lower half of one registered peer at both ends of each
kernel inventory. Each child must be a unique PMM-tagged page table in
the root's VMM registry. Every 4 KiB leaf must match a process record,
the original frame, the user-frame tag and expected permissions, with
hardware accessed and dirty bits allowed. The five-page test spans two
PML4 entries and includes a read-only page. Extra leaves, permission
drift and an untracked branch each prevented admission. The worker
read and wrote private data across scheduler turns and faulted on a
write to the read-only page.

The [scheduled trial](../../kernel/diagnostics/pro121_schedule_trial.inc)
exercised two process lifetimes. A denied new mapping returned its
unpublished frame. A blocked unmap preserved the original wait key,
mapping, frame and translation. The VM build of the checked unmap moves
futex invalidation after confirmed removal. A suspended worker pinned
the root through guard close. After worker exit the guest retired one
page, acquired a fresh guard, verified refusal and retried after close.
Another guard delayed final release with zero leaves remaining. Only
after the last guard closed did cleanup release mapping storage, child
tables, the root and the process slot. The second image received a new
PID and generation and zeroed pages. Both lifetimes recovered the heap
baseline and the final free-frame count matched the warmed baseline.

QEMU/KVM completed 20 context switches, both synthetic 2,048-page walks
and 4,099 revocations. The two-vCPU entry and changed final PTE were
rejected as expected. The guest uses masked interrupts, injected ticks
and kernel workers. It stages mmap metadata and a futex key directly.
There is no ring-3 program, queued futex waiter, device service or full
process-exit syscall in this test.

Production cleanup remains a separate gate. Ordinary unmap can still
free a tracked frame on refusal, private cleanup can halt, and root
destruction has no failure return. The VM retires through the checked
path and calls final cleanup only when empty and unpinned. Before
integration, propagate refusal through all teardown and rollback callers
and test real exit, cancellation and waiters. No hardware ownership is
granted by these checks.

Regression checks passed for `vm-pro121-window`, `test-process-mapping-storage`,
`test-process-private-lifecycle`, `test-futex-contracts`,
`test-vmm-alias-inventory`, `test-pro121-post-exit` and `test-io-scheduler`.
The ordinary kernel built without guest helpers. Production `process.c`
matched the baseline after preprocessing.

### Ring-3 exit, cancellation and rollback under refusal · 21 December 2026

On SrvrOS baseline `237c8fa0d` with unchanged companion pins, run
`make vm-pro121-schedule`. QEMU/KVM booted the updated diagnostic with
one CPU. Two fresh processes executed the [user program](../../kernel/diagnostics/pro121_user_vm.S)
on a private RX page with a separate writable stack. The guest checks the
saved user selectors, RIP and stack bounds on its private DPL3 interrupt
gate. It accepts a fixed anonymous mapping request, futex wait and exit.
The [process fixture](../../kernel/diagnostics/pro121_process_vm.c)
uses the kernel's mapping implementation, futex wait loop, scheduler
queues, process identity, exit record and frame accounting. External
interrupts remain masked. Each case added ten real context switches.

* The first page of a two-page anonymous mmap succeeded. The bootstrap
  thread acquired the guard before the next map. The VMM refused that
  map and two attempts to roll back the first. Both retries retained the
  original frame, mapping count, PID, image generation, root and thread
  identity. The syscall stayed suspended until the guard closed. The
  user program received failure only after the page was released and
  neither a translation nor a mapped region remained.
* The guest required a blocked scheduler thread on the exact futex queue,
  one queued waiter and one active wait. A refused unmap preserved all
  three. A value change and wake released the first waiter. The second
  process received a kill request while blocked and the kernel woke its
  futex queue. Both retained their wait reference between dequeue and
  resumption. Cancellation took the exit path without returning to user
  code. The normal program returned through the gate and requested exit
  with the value 42 retrieved from its stack.
* The guest exit path stopped the thread and deferred resource release
  to the bootstrap reaper. With the guard still active, both attempts to
  start teardown preserved the five pages, root and process record.
  Cleanup retried after release, including the partial and final guard
  tests above. Only after release of the process slot was the expected
  status published (42 or 128 plus the kill signal). Free-frame and heap
  accounting returned to baseline for both processes.

The matching and changed-table boots passed both ring-3 cases. The latter
refused the changed digest after cleanup. The two-vCPU boot refused entry.
This is a single-CPU diagnostic with one waiter per process, a private
syscall gate and a bounded retry exercise. It does not exercise the
production syscall dispatcher, device cleanup, simultaneous sibling
waiters, asynchronous interrupt preemption or remote invalidation.
The VM hooks leave ordinary process cleanup unchanged. Production use
still requires refusal propagation through those paths. GPU reset,
retirement and VT-d remain blocked. No USB timing, SSD or Wi-Fi changes
are part of this test.

Regression checks passed for `vm-pro121-window`, `test-syscall-cancel`,
`test-process-mapping-storage`, `test-process-private-lifecycle`,
`test-futex-contracts`, `test-vmm-alias-inventory`, `test-pro121-post-exit`
and `test-io-scheduler`. The ordinary kernel built without the new VM
hooks. Production `process.c` matched the baseline after preprocessing.

### Production syscall dispatch and preempted teardown · 21 December 2026

Run `make vm-pro121-schedule`. On SrvrOS baseline `21a825efe` with the
same companion pins, the guest now links the ordinary kernel's
`arch/x86_64/syscall.c.o`. Its [interrupt entry](../../kernel/diagnostics/pro121_user_vm.S)
saves registers and SIMD state on the interrupted thread's stack. The
[VM handler](../../kernel/diagnostics/pro121_process_vm.c) checks the
ring, stack and allowed requests and passes the actual ISR frame to
[syscall_dispatch](../../kernel/src/arch/x86_64/syscall.c). The kernel
dispatches mmap, futex wait, futex wake and normal exit. Cancellation
takes the process kill path after the wait returns. The interrupted
mapping still encounters two guarded rollback refusals before cleanup.

Both normal exit and cancellation passed on one QEMU/KVM CPU. Each
case required 17 scheduler switches and four virtual local APIC timer
interrupts, distinct from the earlier injected scheduler ticks.

1. With the first user thread blocked, a second ring-3 thread ran on
   another stack in the same address space. Two timer deliveries
   preempted its polling loop. The bootstrap thread checked the suspended
   handler and switched back. The sibling verified a preserved register
   before entering the futex wait.
2. Both scheduler records were blocked on the same queue with two live
   references. A denied unmap preserved both. In the normal case the
   fixture changed the value and woke one waiter. That waiter issued
   `SYS_FUTEX_WAKE` and received a count of one. Cancellation woke both
   via the process futex wake path.
3. At exit the queue was empty and the sibling still held a wait
   reference. Two more timer interrupts preempted the kernel exit
   continuation. The sibling drained its reference. Reaping the exiting
   thread, unmapping and destroying the pinned root were refused while
   its interrupt frame remained suspended. After resumption, guard
   release and cleanup, the expected status appeared and the free-frame
   and heap baselines were restored.

The [trial](../../kernel/diagnostics/pro121_schedule_trial.inc) checks
the in-service bit on each delivery, sends EOI, masks the virtual timer
after each pair and removes its supervisor-only mapping before branch
release. Both one-CPU boots passed the two cases, including the boot
that subsequently rejected the altered GGTT digest. The two-CPU boot
refused entry. No host hardware was passed through.

The dispatcher is the production object. The interrupt gates, controlled
timer windows, scheduler bindings, deferred process reaper and service
substitutions remain VM-specific. The sibling has a separate scheduler
record, kernel stack and FPU state. The fixture creates it directly.
Production thread creation, general IRQ routing, device cleanup, arbitrary
preemption points and multi-CPU invalidation remain outside this result.
No production scheduling, USB timing, GPU, VT-d, SSD or Wi-Fi behavior
changed.

The guest disassembly showed all four call sites targeting
`syscall_dispatch`. The ordinary kernel built without the new diagnostic
entry points. Regression checks passed for `vm-pro121-window`,
`test-syscall-cancel`, `test-process-mapping-storage`,
`test-process-private-lifecycle`, `test-futex-contracts`,
`test-vmm-alias-inventory`, `test-pro121-post-exit` and `test-io-scheduler`.

### Production worker creation and local timer routing · 21 December 2026

In `make vm-pro121-schedule`, the [ring-3 program](../../kernel/diagnostics/pro121_user_vm.S)
now requests a worker through `SYS_THREAD_CREATE`. A read-only stack
was rejected with the thread slot unused, next ID still 2 and free frame
count unchanged. Retrying with a writable stack returned ID 2. The worker
entered through `usermode_enter`, checked its argument and yielded through
`SYS_YIELD`. The guest checked its stack pointer, process binding,
address space, image generation and separate FPU state.

After the early fault probes, the guest installs the kernel IDT and
initializes the IRQ layer and virtual local APIC with the legacy PIC
masked. Diagnostic wrappers forward to the kernel ISR and IRQ dispatchers.
For each vector 32 delivery the guest observed the in-service bit set
before dispatch, exactly one tick added and the bit cleared after EOI.
Two deliveries preempted the user loop and two exercised kernel exit.
Both normal exit and cancellation passed with two queued futex waiters,
18 switches per case, deferred cleanup and restored frame and heap counts.

Both single-CPU boots passed these checks. The altered mapping digest
was rejected after cleanup and the two-CPU configuration refused entry.
The guest still supplies the initial process, controls timer windows,
substitutes device services and uses a diagnostic reaper. It suppresses
recursive exit checks during the forced exit interruption. This covers
software interrupts and the local timer on one CPU. External device IRQs,
I/O APIC routing, concurrent CPUs and native hardware remain untested.
No passthrough, GPU reset or retirement, VT-d activation, USB timing,
SSD or Wi-Fi changes were involved.

The separate window VM and host checks for thread IDs, IRQ handlers and
completion, FPU traps, syscall cancellation, mapping storage, private
lifetimes, futexes, VMM aliases, post-exit protection and I/O scheduling
passed. The ordinary kernel built without the diagnostic dispatch wrappers
or worker and preemption probes.

### Two-CPU invalidation and teardown · 21 December 2026

`make vm-pro121-smp` builds a separate Limine guest with an MP request.
Only this guest accepts two CPUs. The [trial](../../kernel/diagnostics/pro121_smp_trial.inc)
uses CPU0 as the sole VMM writer. CPU1 polls for one sequenced request
at a time with interrupts masked. Release and acquire operations order
each publication and acknowledgement. Both CPUs use the shared kernel
root for the synthetic BAR. No physical devices are passed through.

* CPU1 read the first word of all 4,099 mappings and compared it with
  CPU0's sample. After each removal CPU1 executed INVLPG and had to take
  the expected non-present read fault before acknowledging. Holding the
  first and last revocations blocked guard close and a fresh inspection.
* CPU1 loaded two successive private roots and read the same virtual
  address in each. CPU0 removed the leaf while CPU1 still held the root.
  Teardown stayed blocked during delayed invalidation, after the remote
  fault and during delayed departure. After CPU1 switched back to the
  kernel root, the guest destroyed each private root once and recovered
  its frame count. CPU1 reloaded CR3 after the shared branch was detached
  and faulted on the absent slot before CPU0 reclaimed the tables.
* One CPU refused entry. An altered final GGTT entry failed the digest
  check after cleanup. A separate boot held CPU1 in the private root
  through a bounded wait. The guest refused destruction and exited with
  the root still registered and its frames retained. The host compared
  all eight MiB of synthetic BAR contents after each boot.

The guest supplies the remote pin and acknowledgement checks around
the existing VMM destructor. Production invalidation and current-root
checks remain local. This covers a fixed pair with cooperative polling,
one writer and no PCID. Interrupt-driven shootdowns, concurrent writers,
CPU hotplug and scheduled multi-CPU process exit remain open. No native
GPU reset, retirement, VT-d activation, USB timing, SSD or Wi-Fi changes.

QEMU/KVM regression runs passed for `vm-pro121-window` and
`vm-pro121-schedule`, along with `test-vmm-alias-inventory` and
`test-pro121-post-exit`. The ordinary kernel built without the guest
entry point or remote teardown probes.

### Interrupt-driven remote invalidation · 21 December 2026

`make vm-pro121-ipi` runs the shared two-CPU inspection and teardown
tests with a dedicated [virtual xAPIC handler](../../kernel/diagnostics/pro121_ipi_trial.inc).
CPU0 publishes one sequenced request and sends vector 0xe1 to APIC ID 1.
CPU1 waits in HLT. The [entry stub](../../kernel/diagnostics/pro121_ipi_vm.S)
accepts only the return site immediately after HLT with saved IF set.
The handler verifies the target, sequence, active CR3 and in-service bit,
executes the requested operation and verifies that EOI cleared the bit.
CPU1 acknowledges only after IRETQ returns to the wait stub.

The normal QEMU/KVM run completed 8,205 interrupts. These covered 4,099
remote samples, 4,099 revocations with non-present read faults, two sets
of private root entry, leaf invalidation and departure, and one final
park request. Both roots were reclaimed. The virtual APIC shares the
branch under test. After the park acknowledgement, CPU0 unmaps the APIC
and detaches the branch. A final shared-memory handshake lets CPU1 reload
CR3 and check that both addresses fault before CPU0 frees the tables.

* Delaying the first revocation interrupt left the request pending and
  guard close blocked. Delivery then completed the same request.
* Dropping a private invalidation IPI and withholding a departure
  acknowledgement in separate boots each prevented root destruction.
  The guest checked registration, the root frame tag and free-frame count.
* One CPU refused entry. A changed final synthetic GGTT entry was rejected
  after cleanup. The harness compared the entire synthetic BAR after
  every boot.

The private interrupt gate assumes a dedicated waiting CPU. This does
not validate arbitrary interrupted register state, scheduled concurrent
writers, changing CPU membership or production SMP routing. The ordinary
kernel retains local invalidation. No hardware passthrough, GPU reset,
retirement, VT-d activation, USB timing, SSD or Wi-Fi changes.

Regression runs passed for `vm-pro121-smp`, `vm-pro121-window`,
`vm-pro121-schedule`, `test-vmm-alias-inventory`, `test-pro121-post-exit`
and `test-irq-completion`. The ordinary kernel and those three regression
guests built without the diagnostic IPI symbols.

### IPIs during scheduled CPU1 work · 21 December 2026

`make vm-pro121-active` runs the two-CPU QEMU/KVM test with a
[guest round-robin dispatcher](../../kernel/diagnostics/pro121_active_trial.inc)
and the kernel's `scheduler_context_switch` assembly. Two CPU1 workers
resume on separate 32 KiB stacks. CPU0 waits for a sequence published
from the arithmetic loop before sending vector 0xe1. The
[interrupt entry](../../kernel/diagnostics/pro121_active_vm.S) checks
the interrupted instruction and stack pointers and saved IF. It clears
DF for C code and saves the general registers, CR2 and FXSAVE state.
The handler deliberately resets x87 and clears all 16 XMM registers.
After IRETQ, the worker checks the arithmetic relationships, register
sentinels, stack, direction flag, CR2 and the x87/SSE image. The
dispatcher acknowledges only after switching back from that worker.

The complete run handled 8,205 IPIs over 4,103 and 4,102 worker slices.
All 4,099 revoked inspection mappings faulted as expected. During each
of two private-root lifetimes, CPU0 waited for active CPU1 work in that
root before removing the leaf. Destruction was refused while invalidation
and departure were pending, including a separate pause after CPU1 had
reloaded kernel CR3, returned from the interrupt and switched back to
the dispatcher. Both roots were reclaimed after acknowledgement and
the guest recovered the original free-frame count.

Separate boots detected corruption of R10 and XMM15 before the first
work acknowledgement. A lost invalidation IPI and a missing departure
acknowledgement each left the root registered and its frames retained.
One CPU refused entry and the altered synthetic table failed its digest
after cleanup. The harness compared the complete synthetic BAR on exit.

This diagnostic schedules cooperative kernel workers with one page-table
writer. Interrupts are enabled in the workload loop only. The production
scheduler's shared state, arbitrary kernel or user preemption, AVX state,
multiple writers and changing CPU membership remain outside this test.
No hardware was passed through. GPU reset, retirement and VT-d activation
remained blocked. USB timing, SSD and Wi-Fi handling were unchanged.

Regression runs passed for `vm-pro121-ipi`, `vm-pro121-smp`,
`vm-pro121-window`, `vm-pro121-schedule`, `test-vmm-alias-inventory`,
`test-pro121-post-exit`, `test-irq-completion` and `test-fpu-user-trap`.
The ordinary kernel and four regression guests built without the active
worker or corruption probes.

### Competing mapping writers and root retirement · 21 December 2026

`make vm-pro121-active` now exercises two writers on a private leaf
after CPU1 returns from the root-entry IPI and before it acknowledges
the request. The [guest writer guard](../../kernel/diagnostics/pro121_writer_trial.inc)
uses a compare-and-exchange on the root generation, revision, writer ID,
draining flag and remote reference. Both CPUs call the kernel's page
mapping, protection and removal functions on a preallocated page table.
CPU0 alone allocates frames and registers and destroys address spaces.

The normal QEMU/KVM boot ran 64 contests in each of two address spaces.
The first two contests in each forced opposite ownership orders. In the
other 62 both CPUs attempted admission from the same barrier. Every
contest produced one winner. The loser rejected its stale revision,
retried with the current revision and verified that a conflicting map
could not replace the winning frame. It made the page read-only and
the winner removed it. CPU1 invalidated its local translation at the
barriers, checked the winning sentinel, faulted on write and then faulted
on read after removal. The second lifetime rejected the first generation's
ticket independently of the physical root address.

CPU0 began retirement while CPU1 held a final writable mapping. Admission
closed, destruction failed and CPU1 could finish removing the mapping.
Reclamation required writer release, remote departure and acknowledgement.
Both roots and their backing allocations returned to the frame baseline.
A separate stalled-writer boot retained the registered root, its live
mapping and the tagged backing frame through a bounded wait.

The writer guard is diagnostic only. The competing edits use explicit
barriers with interrupts masked. The existing IPI checks run around
this phase. Concurrent page-table allocation, arbitrary preemption of a
writer and production SMP scheduling remain untested. No passthrough
or changes to GPU reset, retirement, VT-d, USB timing, SSD or Wi-Fi.

All eight active guest boots passed their expected outcomes, including
the existing corruption and lost-interrupt checks. Regression runs passed
for `vm-pro121-ipi`, `vm-pro121-smp`, `vm-pro121-window`,
`vm-pro121-schedule`, `test-vmm-alias-inventory`, `test-pro121-post-exit`,
`test-process-private-lifecycle`, `test-irq-completion` and
`test-fpu-user-trap`. The production kernel built without the writer probes.

### Preempted writer cancellation and recovery · 21 December 2026

The [recovery test](../../kernel/diagnostics/pro121_recovery_trial.inc) in
`make vm-pro121-active` adds four controlled interrupt windows per private
root. CPU0 sends a virtual xAPIC IPI while CPU1 holds its write reference.
CPU1 verifies EOI and uses the kernel context-switch assembly to suspend
the handler on the worker stack and run the guest dispatcher. The worker
must resume through the saved handler and IRETQ. CPU0 and the dispatcher
both attempt competing admission and retirement during each suspension.

1. Before mapping, a cancellation for an older revision is refused. The
   writer resumes and installs its writable page.
2. With the page live, CPU0 cancels the current revision once. Duplicate
   requests fail. CPU1 revalidates the frame and permissions, removes write
   access and verifies a write fault.
3. During rollback, CPU1 is interrupted again. It rechecks the lease,
   current root, page size, backing frame and read-only permissions before
   unmapping. The now-absent address must fault.
4. After removal, the writer remains pinned across another suspension.
   Only after resumption and an absence check can it release the lease.
   CPU0 then maps a different frame. Replaying the cancelled cleanup
   cannot remove that replacement.

The complete QEMU/KVM run passed both lifetimes, including eight writer
interrupts in addition to the existing 8,205 request interrupts and 128
mapping contests. Register, CR2, x87/SSE, stack and frame-accounting
checks passed. A separate fault-injection boot replaced the read-only
page before rollback resumed. Cleanup refused to unmap the unexpected
frame and the guest verified the replacement and retained root.

These are diagnostic cancellation requests and interrupt windows between
VMM calls. The test does not establish safe arbitrary interruption inside
page-table edits or production scheduler cancellation. No physical devices
were passed through. GPU reset, retirement and VT-d remained blocked.
USB timing, SSD and Wi-Fi handling were unchanged.

All nine active guest boots passed their expected outcomes. Regression
checks passed for `vm-pro121-ipi`, `vm-pro121-smp`, `vm-pro121-window`,
`vm-pro121-schedule`, `test-vmm-alias-inventory`, `test-pro121-post-exit`,
`test-process-private-lifecycle`, `test-irq-completion`, `test-fpu-user-trap`
and `test-syscall-cancel`. The ordinary kernel and four regression guest
images built without the recovery probes.

### Concurrent allocation and interrupted publication · 21 December 2026

`make vm-pro121-active` now runs the [allocation trial](../../kernel/diagnostics/pro121_allocation_trial.inc)
inside each of two private-root lifetimes. CPU0 creates two registered
staging roots that are never loaded into CR3. Both CPUs call the ordinary
VMM mapping function on separate candidates for the same virtual address.
A guest-only linker wrapper requires both requests to reach the first
allocation before either proceeds. It serializes the shared PMM bitmap
and injects zero returns at selected table depths. The production PMM
uses local IRQ exclusion, which alone cannot serialize separate CPUs.

Each root passed 12 rounds in QEMU/KVM.

* Three rounds failed both candidates at the same depth, covering the
  PDPT, PD and PT allocations. Six failed one candidate at a time at
  each depth. When CPU1 was interrupted inside the third allocation,
  CPU0 verified two tracked links in the inactive root, one outstanding
  VMM mutation and an absent live parent. CPU1 resumed and took the
  injected failure.
* Two complete candidates competed for one publication lease. Another
  round aborted after reserving two destination tracking entries. It
  removed those reservations and left ownership with the staging root.
  The final round interrupted the publisher after two reservations,
  immediately before compare-and-exchange of the live PML4 entry and
  immediately after it. The live address stayed absent until publication
  and then resolved to CPU1's frame.
* CPU0 destroyed both staging roots before CPU1 tested the winning
  mapping and its write protection, or confirmed a non-present fault.
  After detachment CPU1 reloaded CR3 and verified the original private
  sentinel and the missing test address before CPU0 freed any published
  tables. Free-frame and page-table tag counts matched the starting
  values after every round.

The complete boot exercised 24 allocation failures and 10 additional
IPIs across 24 rounds. The bitmap lock, staging, publication and rollback
are diagnostic only. This leaves production SMP allocation, concurrent
root registration, unguarded same-root edits and arbitrary preemption
inside allocator bookkeeping unverified. No hardware was passed through.
GPU reset, retirement and VT-d remained blocked. USB timing, SSD and
Wi-Fi handling were unchanged.

All nine active guest boots passed their expected outcomes. Regression
runs passed for `vm-pro121-ipi`, `vm-pro121-smp`, `vm-pro121-window`,
`vm-pro121-schedule`, `test-vmm-alias-inventory`, `test-pro121-post-exit`,
`test-process-private-lifecycle`, `test-process-mapping-storage`,
`test-irq-completion`, `test-fpu-user-trap` and `test-syscall-cancel`.
The ordinary kernel and four regression guests built without the
allocation wrapper.

### Kernel synchronization readiness · 21 December 2026

**Decision at d107754cb.** Start with checked ownership and retirement
interfaces in the single-CPU kernel. Keep the two-CPU machinery in the
diagnostic guest. The current results do not justify enabling concurrent
production writers, general SMP scheduling or native display writes.

**Integration baseline.** The tested branch pins ports d1868d112, apps
0f24b0aac and widgets 4c05fc09c. Fetched main ed685b4dd pins apps c831f780e
and the same ports and widgets. The merge base is 2b3ce19ba. At assessment
the branch had 92 unique commits and main had 387. A merge-tree check for
[PR 672](https://github.com/PaulMDemers/SrvrOS/pull/672) reported content
conflicts in `tools/hardware_boot.py` and `userspace/deskd/deskd.c`.
Neither was merged here. Before shared changes, reconcile on the current
integration base and retest its pins, including main's Pro11,2 display
reservations in the PMM and the changed process lifetime and mmap paths.
Results below apply to the device branch only.

#### What the VM establishes

The two CPUs overlap mapping requests on separate, registered staging
roots. A guest wrapper serializes bitmap access. A single writer publishes
a prepared branch into an empty private PML4 slot. The guest exercises
injected failures, an interrupted third allocation, rollback of tracking
reservations, delayed and missing acknowledgements and retained ownership
under cancellation. This is useful regression coverage for a future
kernel implementation. The following differences determine its scope.

* [Guest sequencing](../../kernel/diagnostics/pro121_window_vm.c) closes
  the aperture guard **before** the competing private-root trials. The
  single-CPU scheduled guest and two-CPU active guest are separate images.
  No run proves concurrent production guard admission, process exit and
  publication on the same live, protected address space.
* [Allocation](../../kernel/diagnostics/pro121_allocation_trial.inc) uses
  fixed test slots and explicit barriers. CPU0 creates and destroys roots.
  Both failed candidates are discarded by destroying their staging roots.
  There is no automatic undo of an arbitrary live mapping operation, no
  test of merging an existing subtree and no general rollback after a
  failed final compare-and-exchange. That check stops the guest.
* [Remote invalidation](../../kernel/diagnostics/pro121_smp_trial.inc)
  has a fixed peer, a single outstanding sequence and known interrupt
  windows. CPU1 also performs local invalidation or a CR3 reload at
  barriers. The active worker uses the real switch assembly with a
  private dispatcher. Failure boots stop with resources retained. A
  production kernel needs a durable owner for those retained resources.

#### Blocking findings in the ordinary kernel

1. **A refused unmap can still release a frame.** In
   [process.c](../../kernel/src/process.c) `process_unmap_mapping_at`
   invalidates futex state first, falls back to freeing the tracked frame
   on false and drops the record. The boolean unmap result can mean a
   policy refusal while the PTE remains live. Cleanup can also clear
   `process->address_space` after a void destroy call. These are source
   findings about refusal handling. No native failure was observed.
   The checked private retirement path and the diagnostic deferred reaper
   do not cover all ordinary callers.
2. **Switch and destruction have no success result.** In
   [vmm.c](../../kernel/src/memory/vmm.c) a refused foreign switch traps,
   a refused kernel switch can return without switching, and destruction
   can return without reclaiming. The destructor checks only local CR3
   and can reach the root free without a matching registry record.
   [Scheduler selection](../../kernel/src/scheduler.c) updates running
   state before switching. The early selection check is guest-only.
   Saved continuations and temporary switches in syscalls, display and
   drivers also need pins. Physical CR3 equality cannot identify a reused
   generation.
3. **Local IRQ exclusion does not serialize peers.** The
   [PMM](../../kernel/src/memory/pmm.c) shares bitmap, tags, counters,
   hints and boot reservations. The wrapper covers only selected allocation
   calls. Free, poison, reuse and observation must follow the same
   synchronization rules. The VMM mutation counter counts entrants.
   It does not exclude a second writer. The
   [guard](../../kernel/src/memory/vmm_reserved_guard.inc) checks for zero
   mutations separately from publishing its owner. Concurrent admission
   needs one atomic exclusion protocol across both operations.
4. **Publication and reclamation are local.** `ensure_next_table` links
   each parent immediately. A later allocation failure can leave empty
   tracked tables until root teardown. Shared kernel mapping propagation
   can fail after updating a subset of roots. Unmap and protect use local
   INVLPG for the current root. Shared upper-level tables can be visible
   through other roots. No general remote acknowledgement precedes reuse.
5. **CPU execution state is shared.** The ordinary scheduler's current
   thread and switching state, the [TSS](../../kernel/src/arch/x86_64/gdt.c)
   and [FPU ownership](../../kernel/src/arch/x86_64/fpu.c) are global.
   A dedicated kernel worker interrupted in an assembly probe does not
   establish arbitrary kernel or ring-3 interrupt safety.

#### Focused refusal experiment

An isolated host harness included
[the private lifecycle fixture](../../tools/test_process_private_lifecycle.c)
with its original main renamed, which compiles the actual process code.
After reset with three tracked pages, it marked an active futex wait on
the last page and called `mmap_rollback_pages(&p, 2)` without the process
VM override. Only the unmap stub's failure flag differed between runs.

| Simulated unmap | Unmap calls | Frame free calls | Records left | Futex invalidated |
| --- | ---: | ---: | ---: | --- |
| Success | 1 | 1 | 2 | Yes |
| Refusal | 1 | 1 | 2 | Yes |

The refusal should retain all three records, issue no free and leave
the waiter valid. This is the ordinary rollback path. The existing
private-lifecycle regression separately expects private retirement to
retain the mapping and fail-stop. An isolated extraction of
`cleanup_process_address_space` with an empty mapping list and a no-op
destroy stub also cleared a nonzero root handle. Neither probe establishes
how often a refusal can occur in a normal desktop boot.

#### Recommended order and acceptance tests

1. **First patch, no AP startup.** Introduce checked unmap of an expected
   frame and checked root retirement. Return distinct outcomes for
   completed, busy and inconsistent ownership. On refusal preserve the
   mapping record, frame, futex waiters, root handle and retry owner.
   On mismatch quarantine the record. Do not spin through a cleanup
   loop without progress. Test real exit, exec rollback, cancellation
   and address reuse through ordinary callers without guest cleanup
   substitutions. Require exactly one release after retry.
2. **Root lifetime and switch admission.** Bind references to a registry
   slot and generation. Pin active, saved and temporary roots before
   publishing a switch. Block new references during drain. Admit a
   switch before committing scheduler state. Exercise refused kernel
   and user switches, stale handles, repeated destruction, and saved
   interrupt frames. Retain the original CR3 and thread on refusal.
3. **Allocator and writer exclusion.** Cover all PMM allocation, free,
   reservation and observation paths. Define IRQ-safe lock order and
   measure worst hold time during scans and poisoning. Keep allocation
   outside the publication lock. Pin the root, prepare privately,
   revalidate generation, permissions, guard and expected parent under
   exclusion, then commit. Test duplicate claims, full tracking capacity,
   parent replacement, partial propagation and retry with no leaks.
4. **Remote reuse barrier.** Track all CPUs that can cache the mapping,
   including shared kernel aliases. Order CPU entry against invalidation,
   acknowledge only after the required flush and keep retired frames
   unavailable until all relevant CPUs acknowledge. Release locks needed
   by responders before waiting. Test lost, late and duplicate messages,
   CPU departure, re-entry, root reuse and recovery without stopping the VM.
5. **Combined validation before enablement.** Use per-CPU execution state
   and production interrupt routing. Exercise an active guard, concurrent
   allocation, userspace exit, futex waiters and preempted recovery in one
   guest. Require protected aliases to remain inaccessible, ordinary
   mappings to proceed, no stale translations, and exact frame and root
   accounting. Keep single-CPU regression coverage and make SMP opt-in
   until the combined tests pass.

CPU-side exclusion alone cannot establish continuous firmware or DMA
exclusion for scanout. This review grants no GPU, VT-d or device authority.

#### Review validation

All nine `vm-pro121-active` boot cases passed their expected outcomes on
the recorded device branch. The ordinary kernel built without the guest
entry, IPI handler, active worker or allocator wrapper. Fifteen host
targets passed, including the compiled weakening controls and sanitizers
in the physical-unmapped and reserved-guard suites. Reproduce serially
with the matched pins above.

```sh
make -j1 test-pmm test-vmm-prepare test-vmm-user-range test-vmm-user-frame-copy \
  test-vmm-diagnostic-range test-vmm-kernel-alias test-vmm-physical-unmapped \
  test-vmm-reserved-guard test-vmm-alias-inventory test-process-private-lifecycle \
  test-process-mapping-storage test-irq-completion test-fpu-user-trap \
  test-syscall-cancel test-pro121-post-exit build/kernel/srvros.elf vm-pro121-active
```

The temporary refusal experiment above is separate from these passing
targets. Add it as a permanent regression with the checked cleanup patch.

### Checked CPU0 mapping cleanup and root retirement · 21 December 2026

This change starts from device branch 541164b33 with the pins above.
It addresses the ordinary cleanup finding in the readiness review.
Integration with main and its other device changes remains outstanding.

The checked VMM entry points require interrupts masked. Removal checks
registry membership, alignment, a present 4 KiB leaf, the expected frame
and its PMM user tag before clearing the PTE. The process keeps interrupts
masked through futex invalidation, frame release and tracking removal.
An unmap refusal leaves the affected page and its wait key intact. An
ordinary multi-page unmap can have made partial progress. Its region
remains registered until cleanup succeeds. Failed ordinary mmap rollback
retains the unpublished range for retry before the next ordinary mmap.
Private allocation and fork cannot bypass that pending rollback.

The checked destructor refuses the current CR3 and never switches roots.
On terminal cleanup, including failed ELF loads and image replacement,
a busy result transfers the remaining mapping array and registered root
to a fixed queue with one slot per possible VMM root. Exit still drains
waiters before detaching the process. No queue entry borrows the process
slot. Before another ELF load or address-space clone allocates a root, it
tries each available queue entry once. The first busy page stops that
entry for this pass. A claim covers service checkpoints during progress.
There is no periodic reaper. Without another creation attempt, retained
memory can remain allocated. A detected ownership mismatch quarantines
the remaining image even if a subsequent translation would match. There
is no automatic release from quarantine.

This is a single-CPU ownership contract for existing process paths.
It assumes unique frame ownership, a valid root registry and the existing
scheduler detach order. Production saved-context pins, root generations,
cross-CPU invalidation and concurrent PMM writers remain separate work.
The legacy destructor retains switch-away behavior for non-process users.
No GPU reset, retirement, VT-d activation, USB timing change, SSD operation
or Wi-Fi enablement is part of this trial.

#### Validation on the device branch

The normal kernel linked. Host tests covered mismatched frames, wrong PMM
tags, large leaves, masked entry, repeated removal, active roots, ordinary
and private cleanup, a blocked futex, failed allocation followed by busy
rollback, process slot reuse, failed exec, and 12 exit and worker fault
schedules. The 33-page detached image remained intact through refusal,
drained once, survived a second refusal at root destruction and completed
without a duplicate free. The six reserved guard tests passed, including
21,676 guard cases. The process writeback integration test passed.

Two runs of the single-vCPU Q35 schedule harness passed. The fixture now
also checks an incorrect expected frame against a real PTE and keeps the
empty user CR3 active during terminal cleanup. It verifies the page-table
tag after a denied retry, switches to the kernel, retries twice and checks
the free tag, registry and heap baseline. Ring 3 exit and cancellation
still use diagnostic scheduling hooks. Both negative controls refused
as expected (CPU count and changed digest). No physical boot was run.

```sh
make -j1 test-vmm-user-range test-vmm-prepare test-process-private-lifecycle \
  test-process-mapping-storage test-process-service test-process-loader \
  test-process-image-lifecycle test-process-private-spawn test-process-spawn-failure \
  test-process-thread-ids test-process-output test-futex-contracts \
  test-syscall-cancel test-process-lifetime build/kernel/srvros.elf vm-pro121-schedule
make -j1 test-vmm-reserved-guard test-process-writeback build/tests/process-pipe-handoff-host
build/tests/process-pipe-handoff-host
```

The separate pipe handoff executable passed all six groups. The broader
`test-http-child` target failed to link the unrelated Wi-Fi HTTP mock
because `srv_getaddrinfo_trace` was unresolved. That fixture remains unchanged.

### CPU0 address-space generations and scheduler admission · 21 December 2026

The device branch starts this change at ddc0314f9. Each occupied VMM
record receives a boot-monotonic generation. Exhaustion refuses a new
registration. A process receives its physical root and generation in the
same IRQ-masked publication. This identity follows the image through exec,
and follows outstanding cleanup into the retirement queue. The process
image generation continues to identify the userspace binding separately.
The permanent kernel root uses generation zero.

A scheduler binding holds one pin across running, ready and blocked
states. Workers and prepared children take their pins before publication.
A foreground child rebinds the same stack, so its parent takes an extra
pin until the parent binding is restored. A suspended thread can resume
in the kernel while retaining its user pin. The scheduler captures the
actual outgoing CR3 and verifies both the binding and resume generation
before committing the selected thread, switch counts, FPU, FS or TSS.
A refused yield retains the original thread and CR3. A refused wait
withdraws the blocked queue entry. The existing mandatory bind and clear
interfaces still halt on an invalid binding or refused switch.

A killed noncurrent worker releases its pin under IRQ exclusion. A dying
current worker retains it until a successful switch away. Terminal drain
blocks new pins while allowing existing continuations to resume. The
process must wait for zero pins and an inactive CR3 before removing any
remaining page. The address-only destructor cannot free a process-owned
root. A stale queued generation fails closed even when the same physical
frame has been registered again.

Scope is the single-CPU scheduler and process lifecycle. The pin count
relies on balanced kernel callers. It does not establish cross-CPU
exclusion. Temporary kernel CR3 excursions keep the thread's binding pin.
Direct driver and syscall switch sites retain their legacy interfaces.
A saved foreign user CR3 outside the current binding is refused. The
scheduler does not search for a different candidate on failed admission.
The prior opportunistic retry and quarantine limits still apply. No
production SMP, GPU reset or retirement, VT-d, USB timing, SSD or Wi-Fi
changes are included. Physical boot and integration with main remain
outside this validation.

#### Reproduction and evidence

The normal kernel linked. The host VMM reused the identical physical
address, rejected the old generation for pin, unpin, switch, drain and
destruction, and refused generation wrap. The scheduler tests rejected
both user and kernel destinations, stale saved and binding generations,
and checked wait withdrawal. The real VMM guard executable passed 21,676
cases. The reserved append host replay passed the sequential and overlap
controls and both failure cases using disposable exFAT images.

The Q35 single-CPU guest uses the production registry pin count for
destruction. Its independent thread scan remains an observation. A live
mapped page survived process slot release and a denied retry, then the
guest recovered the exact heap and PMM baselines after the last pin
dropped. Corrupting each of the two saved generations separately left
CR3, thread identity, states and switch count intact. Two temporary
kernel CR3 resumptions, ring 3 exit and cancellation, blocked futex
waiters and interrupted exit passed. The guest observed two pins with
both user threads present and zero after switch-out. The wrong CPU count
and changed final PTE digest were rejected as required.

```sh
make -j2 build/kernel/srvros.elf test-vmm-prepare test-io-scheduler \
  test-vmm-user-range build/tests/vmm-reserved-guard
build/tests/vmm-reserved-guard
make -j2 vm-pro121-schedule
make -j2 test-process-image-lifecycle test-process-service \
  test-process-private-lifecycle test-process-private-spawn test-process-output \
  test-process-spawn-failure test-process-loader test-process-mapping-storage \
  test-process-lifetime test-syscall-cancel test-futex-contracts
make -j2 test-reserved-append
```

### Temporary address-space ownership on CPU0 · 21 December 2026

Starting at f047c235a, temporary address-space changes in the console and
graphics syscalls, presentation broker, AHCI, QEMU SDHCI, VirtIO block and
network paths, and the Pro11,2 lid path use a scheduler-owned scope. The
VirtIO GPU checkpoint checks the return to kernel CR3 against the current
binding. The only remaining direct calls to the legacy switch function
under kernel/src are internal to the VMM.

A user-origin scope must match the current thread's registered generation
and physical root. It takes a separate pin before entering the kernel.
An entry refusal unwinds that pin without publishing the scope. A scope
starting in kernel CR3 requires no additional user pin. Each transition
checks the owning thread's top stack object, the expected current CR3 and
the saved generation with interrupts masked. The helper preserves the
caller's IRQ state. A checkpoint can return to the caller and reenter
the kernel while retaining the same pin. The last return restores the
caller before dropping the pin. A failed mandatory restoration traps
with the reference retained, since continuing could access a caller
buffer or device mapping from the wrong address space.

The scheduler refuses rebinding, clearing or quarantining a thread with a
live scope. Cancelling a noncurrent worker releases its temporary pins
before its binding pin. A dying current worker keeps both until successful
switch-out. Cancellation uses a per-thread count without reading the
discarded stack. This only handles CR3 ownership. Device request and DMA
lifetimes remain governed by their existing driver contracts.

#### Evidence

The kernel linked. Host driver fixtures used simulated devices and the
same scope transition code. They covered early pin and switch refusal,
normal and failed graphics uploads, service checkpoints, storage errors,
network reentrancy and quarantine. The single-CPU Q35 scheduler guest
checked stack identity, refused stale and out-of-order returns, suspended
twice in kernel CR3, and discarded a worker stack holding two extra pins.
Drain refused a fresh pin and the guest recovered all three references,
heap and physical frame baselines. The CPU count and digest negative
controls rejected their inputs. The synthetic guest granted no hardware
rights. No native boot, SSD commands or changes to USB timing, Wi-Fi
fencing, GPU reset, GPU retirement or VT-d activation were made.

Both scheduler host variants verified refusal and retry, generation
mismatch, cross-thread rejection, interrupted and masked caller state,
and cancellation of a blocked worker. The Pro and Air Broadwell desktop
models passed, together with the Air6,1 desktop suite and Pro8,1 motion
and desktop fixtures. The QEMU SDHCI wrapper was compiled into the kernel.
Only its underlying PIO and card tests ran separately. The Pro8,1 lid
suspend path was not exercised on physical hardware.

```sh
make -j2 build/kernel/srvros.elf
make -j2 test-storage test-virtio-block test-virtio-net test-virtio-gpu-probe \
  test-display-present test-graphics-service test-gfx-blit test-air61-present \
  test-io-scheduler test-scanout-transfer build/tests/sdhci-pio build/tests/sdhci-card
make -j2 vm-pro121-schedule
make -j2 test-pro121-private-desktop test-intel-gt-air71-desktop test-intel-gt-desktop
make -j2 test-air61-desktop build/tests/pro81-motion build/tests/pro81-desktop
build/tests/sdhci-pio
build/tests/sdhci-card
build/tests/pro81-motion
build/tests/pro81-desktop
```

### Physical allocator and page-table writers · 21 December 2026

Based on a59a4f035 with ports d1868d112, apps 0f24b0aac and widgets
4c05fc09c. Production mapping operations remain on CPU0. This change
covers the shared PMM and ordinary VMM writers. It adds no AP startup,
device access or changes to USB timing, Wi-Fi fencing, SSD operations,
GPU reset, GPU retirement or VT-d activation.

After single-owner boot setup the allocator masks interrupts and acquires
a lock over the bitmap, frame tags, allocation hints, mutable counters and
inherited reservations. Free validates the entire range before poisoning
it. Status output uses a snapshot. Both locks release before restoring
the original interrupt state. The only nested order is VMM publication
then PMM for a checked tag lookup. Allocation, poisoning and freeing
happen outside the publication lock.

An admitted mapper keeps the guard's in-flight count across preparation.
A missing branch pins the registered root while the caller builds private
tables. Under writer exclusion the mapper checks the generation, drain,
remaining tracking capacity, guard state and every parent entry including
permissions. Even a hardware accessed-bit change during preparation can
cause a conservative refusal. A failed attempt drops its pin and frees
all unpublished frames. A successful one tracks the frames before one
release store links the branch. A shared upper-half update checks every
registered parent before changing the first one. The writer lock serializes
these stores with other writers. It cannot make several root stores appear
simultaneous to hardware walkers. Retirement detaches the record under
the lock and reserves its tracking array until all detached tables are freed.

#### Validation and limits

The Linux fixture uses the actual allocator and VMM with synthetic RAM.
Four threads performed 20,000 allocation and release cycles. Two writers
contended for the same empty branch 64 times. Each race produced exactly
one winner and recovered the frame baseline after destruction. Pausing
allocation allowed drain, tracking exhaustion, parent replacement and
generation changes before commit. A divergent final kernel parent caused
no partial propagation. Retry succeeded after the conflict cleared.

The fixture also rejected a same-frame ensure with different permissions.
The optimized host run recorded maxima of 1,128,032 ns for a fragmented
scan of a 16,384-frame store and 1,909,843 ns for poisoning and releasing
256 frames over 32 samples each. An earlier run measured 61,056 ns and
347,128 ns respectively. The clock runs inside the allocator lock around
the protected work. Host scheduling can inflate these intervals. The
measurements exclude lock acquisition and cannot bound native IRQ latency.
Measure large contiguous releases and contention in a guest before using
these results to size a kernel service budget.

The two-CPU synthetic VM no longer supplies an allocator lock. The third
allocation can be interrupted while the two earlier frames remain private.
The guest checks for a held pin, an empty root slot, zero attached tables
and exact frame counts. The guest still uses its own protocol for CPU
membership, invalidation and publishing to a live remote root.

The normal kernel linked. Both Q35 suites passed, including the missing
invalidation and departure acknowledgements, stale generations, scheduler
preemption and deferred reap controls. The reserved guard fixture passed
21,676 cases. The memory writer fixture passed with AddressSanitizer and
UndefinedBehaviorSanitizer together and ThreadSanitizer separately.

Before concurrent production mapping, integrate remote invalidation and
deferred frame reuse for all possible translation holders, including
shared kernel mappings. Also cover reader lifetime, guard transitions,
cancellation of a suspended mapper and specialized split paths before
admitting a second live kernel writer. No native trial was run.

```sh
cc -std=c11 -O2 -Wall -Wextra -Werror -pthread -I shared/include \
  -I kernel/include -I build/limine-protocol/include tools/test_memory_writers.c \
  -o build/tests/memory-writers
timeout 30 build/tests/memory-writers
make -j2 test-pmm test-vmm-prepare test-vmm-user-range build/tests/vmm-reserved-guard build/kernel/srvros.elf
build/tests/vmm-reserved-guard
make -j2 vm-pro121-active
make -j2 vm-pro121-schedule
```

### Cross-CPU invalidation and deferred reuse · 21 December 2026

Based on e30884106 with ports d1868d112, apps 0f24b0aac and widgets
4c05fc09c. The [VMM protocol](../../kernel/src/memory/vmm_reuse.inc)
is linked into the kernel. Only synthetic guests enroll remote CPUs and
supply the interrupt transport. Production scheduling stays on CPU0.
No native boot, GPU reset, GPU retirement, VT-d activation, USB timing
change, SSD operation or change to Wi-Fi fencing was involved.

#### Ownership contract

The initiator is CPU0. Remote CPUs enroll in the shared set before using
the managed mappings. Each private root has its own CPU mask. Enrollment,
generation-checked CR3 entry, membership removal, mapping publication
and taking an invalidation snapshot share the writer lock. Switching back
to kernel CR3 alone does not release a private root. The departing CPU
must finish its interrupted continuation, discharge outstanding flushes
and explicitly drop membership. A CPU in kernel CR3 remains responsible
for shared translations until it quiesces and goes offline.

For an exclusively owned 4 KiB leaf the checked removal paths validate
the expected physical frame and tag. Private pages target the root's
remote mask. A shared kernel page targets every enrolled peer, even a
CPU running a different process. The VMM clears the leaf and handles
the local translation. A nonempty remote set produces one pending
request and a busy result. Admission remains held against guard acquisition.
Legacy boolean unmap and protect refuse remote edits. The active guest's
older writer test retains its explicit rendezvous for its single leased
scratch VA only.

The [caller](../../kernel/src/memory/vmm_reuse.h) keeps the frame allocated
and retains its bookkeeping. It can read the pending mask, send interrupts
and retry without holding the writer lock. Each peer identifies itself,
checks the sequence and executes INVLPG before clearing its own bit.
No elapsed timeout grants release authority. The same address and frame
are blocked from republication during the wait. Once all peers finish,
the owner retries the exact removal. Only a successful retry permits
futex cleanup and returning the frame to the allocator. The VMM also
blocks destruction while the root has remote holders or a pending private
removal. There is no general PMM interception of erroneous direct frees.

#### Scope and evidence

The Linux fixture models three remote CPUs across two roots. It checks
two private holders and three shared holders, masks changing after each
completion, an unrelated responder, departure before acknowledgement,
blocked re-entry, an old generation at a recycled root, allocation while
a frame is held and exact first-fit reuse after completion. Its CPU state
is simulated. Q35 supplies the hardware translation and fault checks.

The scheduled two-CPU guest read both mappings before revocation, observed
faults for both addresses after invalidation and recovered the baseline
after two root lifetimes. Suppressing the first interrupt until retry
tested recovery within one boot. Separate lost-interrupt and missing
departure runs deliberately stopped with ownership retained. Stale and
duplicate sequence calls were rejected inside the guest. The VM also
checked the interval after switching CR3 and before accepting departure.

The protocol supports a single outstanding removal, non-global leaves,
untagged CR3 and physical xAPIC IDs below 64. Callers must exclude other
aliases and DMA. Whole-branch detachment in the VM still has a separate
flush handshake. Before production SMP, integrate per-CPU scheduler and
interrupt state, an interrupt transport with retry ownership through
cancellation, reader lifetime and all remaining mapping paths. Exercise
these with live process cleanup and futex waiters in a combined guest.

The normal kernel linked. The allocator, root lifetime, user range and
21,676 reserved guard cases passed. The memory writer fixture passed
optimized, with AddressSanitizer plus UndefinedBehaviorSanitizer, and
separately with ThreadSanitizer. The polling, interrupt, scheduled
two-CPU and single-CPU scheduler suites passed their positive and
refusal controls. The single-CPU scheduler guest covered process exit,
cancellation and blocked futex waiters separately from remote invalidation.

```sh
make -j2 test-pmm test-vmm-prepare test-vmm-user-range build/tests/vmm-reserved-guard build/kernel/srvros.elf
build/tests/vmm-reserved-guard
cc -std=c11 -O2 -Wall -Wextra -Werror -pthread -I shared/include \
  -I kernel/include -I build/limine-protocol/include tools/test_memory_writers.c \
  -o build/tests/memory-writers
timeout 30 build/tests/memory-writers
make -j2 vm-pro121-smp
make -j2 vm-pro121-ipi
make -j2 vm-pro121-active
make -j2 vm-pro121-schedule
```

### Per-CPU scheduling and process teardown in Q35 · 21 December 2026

Starting at bc4131fc4 with ports d1868d112, apps 0f24b0aac and widgets
4c05fc09c. The [combined guest](../../kernel/diagnostics/pro121_schedule_combined.inc)
uses a [separate build](../../tools/pro121_combined.mk) with
`SRVROS_PRO121_COMBINED_VM`. Only this guest requests a second CPU for
the schedule test. The normal kernel retains its CPU0 scheduler, interrupt
routing and device policy. No native boot, GPU reset, GPU retirement,
VT-d activation, changes to USB timing, SSD commands or Wi-Fi changes.

#### Execution and interrupts

The guest requires two QEMU xAPIC processors with IDs 0 and 1. The kernel
scheduler uses a separate thread table, current index, switch state,
stack accounting, quantum and counters per CPU. CPU1 uses the high bit
of thread identities. The BSP initializes the FXSAVE template before
starting CPU1. CPU-local FPU ownership, descriptor tables, TSS and entry
stacks keep the AP's kernel switches separate from CPU0 user returns.
CPU1 runs an ordinary kernel worker pinned to its own queue. User threads,
I/O services and process bookkeeping stay on CPU0.

Both CPUs use the kernel IDT, common interrupt entry and return, and
IRQ dispatcher. Two CPU1 timer interrupts preempt its worker through
the scheduler. The bootstrap thread resumes and reschedules the worker
with the original interrupt frame. CPU0's tick, thread ID, switch count
and preemption count must stay unchanged during that quantum. The guest
uses vector 46 for fixed IPIs to CPU1 with the legacy PIC masked. The
secondary path acknowledges its local APIC without running system timer,
network or PIC services. The harness checks the in-service bit before and
after completion. This vector assignment is specific to the isolated VM.

#### Process and mapping checks

Each normal exit and cancellation uses ring 3, SYS_THREAD_CREATE, the
syscall dispatcher, two blocked futex waiters and timer preemption in
user code and during exit. CPU1 is refused enrollment and a protected
mapping while both waiters are blocked. CPU0 verifies the waiters and
guard again before wake or cancellation.

Across the two lifetimes, 32 pairs of competing writers each claim one
empty leaf in a temporary root. Every pair must produce a single winner.
CPU1 then loads each process root and reads the remaining user pages.
For each of ten removals, the allocator wrapper pauses CPU1 before the
second page-table allocation in a different root. CPU0 observes a pinned
root with zero published tables and starts checked process removal. The
image keeps its mapping record and user frame. CPU1 completes publication
and CPU0 destroys the temporary root with the process flush still pending.
Only after CPU1 invalidates the translation and returns from its interrupt
does CPU0 retry the removal and check the allocator and futex state.
A fresh guard interrupts each lifetime after the first page. CPU1 leaves
the root before guard admission and reenters afterward.

The guest checks 63 CPU1 IPIs including the final park request, reaps the
secondary worker stack and reconciles heap, frame and root counts. The
AP stops accessing its local APIC, waits for CPU0 to detach the shared
branch, reloads CR3 and invalidates the APIC VA before the table frames
can be reclaimed. CPU-count and corrupted-digest controls must refuse.

This qualifies a fixed-affinity guest. The AP borrows the process root
only in a bounded kernel worker with scheduling disabled during the loan.
Migration, arbitrary preemption inside the loan, production AP startup,
shared I/O scheduling and native interrupt routing remain unqualified.

```sh
make -j2 -f Makefile -f tools/pro121_combined.mk vm-pro121-combined
make -j2 vm-pro121-schedule
make -j2 build/kernel/srvros.elf test-io-scheduler test-irq-handlers \
  test-irq-completion test-fpu test-fpu-user-trap test-syscall-cancel \
  test-process-mapping-storage test-scheduler-trace test-scheduler-status
```

One development run stopped at a joint assertion on the command sequence
and CPU1 worker ID after HLT. The assertion did not identify which value
differed. The worker now checks its identity separately, publishes and
loads the handled sequence with release/acquire ordering, and rechecks
the expected sequence with interrupts masked before sleeping. It refuses
skipped commands and bounds unexpected wakes. Four consecutive final
suites passed, each including the normal boot, wrong CPU count and digest
control. No unexpected wake was logged in those runs. The original cause
remains unconfirmed.

The normal kernel linked without the guest CPU queues and interrupt
hooks. The single-CPU scheduler VM and the host scheduler, interrupt,
FPU, syscall cancellation and process mapping storage regressions passed.
The separate vm-pro121-active suite also passed its writer preemption,
allocation rollback, remote flush and missing acknowledgement controls.

### Preemption during a CPU1 address-space loan · 21 December 2026

Based on 11a580ff6. The combined guest now binds the kernel worker to
the borrowed root generation. A scheduler pin covers saved continuations
and a separate CPU membership covers cached translations. The worker
can return a normal loan or exit after a cooperative cancellation.
Only the combined VM enables these scheduler and VMM hooks.

For each of ten removals CPU1 takes two local timer interrupts before
allocating the second of three page tables. The second tick suspends the
worker on its interrupt stack, returning CPU1 to its bootstrap thread in
kernel CR3. Stale binding and resume generations cannot select the saved
continuation. CPU0 observes the protected process and the pending private
branch, starts teardown, and checks that the frame stays allocated.
The CPU1 bootstrap rejects cancellation requests with the wrong worker
identity, wrong generation or a duplicate request.

Six operations resume and publish. In four cases the scheduler
records a cancellation while the worker is suspended. All three frame
allocations must succeed. The VMM refuses publication at the final writer
check and unwinds all three frames before the worker exits. The scheduler
switches away and drops the binding pin. CPU membership cannot depart
with a pending flush. A replacement with a new identity handles the IPI
in kernel CR3 before CPU0 can release the process frame. The guest checks
32 CPU1 switches, 11 quanta including startup, 67 IPIs, two ordinary
loan returns and the original heap and frame baselines.

This covers cooperative unwind at a known publication boundary. It does
not qualify arbitrary stack abandonment or migration. The production
scheduler remains on CPU0. No GPU reset, GPU retirement, VT-d activation,
native boot, SSD commands, Wi-Fi change or USB timing changes were made.

```sh
make -j2 -f Makefile -f tools/pro121_combined.mk vm-pro121-combined
make -j2 build/kernel/srvros.elf test-io-scheduler test-vmm-prepare test-process-mapping-storage
make -j2 vm-pro121-schedule
```

### Graphics reassessment after the CPU1 loan tests · 21 December 2026

Compared the integrated Air drivers at origin/main ed685b4dd against
the common base 2b3ce19ba. The upstream brightness, handback and engine
observation changes leave the native flip and bootstrap ownership
requirements intact. The tests below ran on the Pro branch.

Both 0x1626 Air paths keep the original surface for recovery and rotate
private images at 0x10200000 and 0x10800000. Air7,1 uses 1,184 pages per
image and Air7,2 uses 1,484. At the Pro's 10,240-byte stride each padded
image takes 4,160 pages. Reusing those bases would overlap by 10.25 MiB.
The bootstrap requires a GPU reset and the native owner checks require
active peer DMA protection. CPU translation invalidation alone supplies
neither guarantee.

The existing-mapping trial also fixes its geometry at 1,536 pages and
6,144-byte stride. On the Pro, [8704,12864) fits one image within the
7,407-page run ending at 16111. That leaves a deficit of 913 pages for
two images. Reserve the blitter's [16111,16127) in both queue states.
A trip to one spare and back could preserve the original, but continuous
rotation would need another owned image. Before any write, require
continuous firmware, engine, peer DMA and CPU alias exclusion, a fresh
mapping baseline under protection, cache visibility and plane ownership.
Before reuse, establish outgoing reader retirement separately from latch.

The Pro fence veto (reason 6, aux 4) rejects the entire nonzero PSR
status word at 0x6f840. The recorded 0x04000000 has zero in the Air
state field (bits 31–29). This alone proves neither active PSR nor safe
reuse. Keep the veto. Next compare Pro VGA, FBC and eDP reader evidence
with the full Air register set in a host fixture, including missing and
contradictory samples. No native flip is enabled.

```sh
make -j2 test-pro121-flip-ownership test-pro121-original-flip test-pro121-private-desktop
make -j2 test-intel-gt-air71-desktop test-intel-gt-desktop
```

### Display reader comparison in RAM · 21 December 2026

Scope is a host fixture and its test target only. The fixture includes
the shared Air GT sampler with a RAM alias adapter, the eDP census with
both Air primary controls, and the Pro route and layout predicates. It
uses the Air wire11 example from the bootstrap fixture and the Pro PSR
and route values above. The added Pro VGA and FBC words are synthetic.
The fixture skips the span search and never grants a surface.

| Input | Air GT blocker | Air eDP blocker | Pro layout auxiliary bit |
| --- | --- | --- | --- |
| VGA disable bit clear | 1 | 2 | Unchecked |
| FBC enabled | 2 | 4 | 1 |
| FBC status 2 low 12 bits nonzero | 4 | 4 | Unchecked |
| PSR enabled | 8 | 8 | 2 |
| PSR state bits 31–29 nonzero | 16 | 8 | 4 |
| PSR status 0x04000000 alone | 0 | 0 | 4 |
| Pro DDI 0x82010006 with config 0xc0000000 | 32 | 16 | Separate Pro route matches |

Both Air panels expect DDI 0x82200000. Copying their route check would
reject the Pro. Conversely, clearing only the Pro PSR veto would leave
VGA and FBC status untested. With a zero PSR word and one FBC segment
set, the fixture finds zero Pro auxiliary bits and both Air checks flag
FBC. This is a synthetic counterexample, not evidence of active FBC on
the laptop.

The host comparison requires two complete, identical seven-word samples,
the exact Pro route, the recorded PSR pair and no Air blocker except the
expected route mismatch. It exercises 224 stable bit mutations, 224
second-sample drifts, missing and floating reads at all 14 positions,
and simultaneous blockers. Keep the native veto. The remaining evidence
gap is repeated VGA and FBC status alongside the other five words under
the same guard, with the Pro route independently cross-checked. Even a
matching observation cannot establish continuous exclusion or retirement.

```sh
make test-pro121-readers
make -j2 test-intel-gt-aux test-intel-bdw-edp-baseline test-intel-display-backing \
  test-intel-gt-air71-desktop test-intel-gt-desktop
```

### Dedicated paired display observation · 21 December 2026

`make -j2 vm-pro121-readers` builds a separate EFI mapping observer with
`srvros.pro121-readers=pair`. It retains both full kernel translation
walks and the 4,123-window receipt. After a consistent handoff on the
Retina mode it accounts for 53 additional read-only windows separately.
Three guards each check four powered, stable wells and the existing
plane and fence digest, with CPU and SMI checks. Between guards it
records two ordered sets of VGA control, FBC control and status 2, DDI,
PSR control and status, and eDP configuration. TSC bounds describe each
sequential set. Samples are neither atomic nor proof of continuous
ownership. No forcewake, reset, retirement, translation activation,
display writes or changes to the ordinary USB path are requested.

The RAM window test passed 159 fault injections. OVMF exercised a
synthetic pair, a verified disposable workspace receipt, one-shot
return, missing handoff and missing workspace. The native kernel requires
the exact release and options. After return use the recorded collector
with `pro121_reader_report.replay` to check all three snapshots, DMA
guards, mapping history, sample order, changes and the separate window
counts. Missing data is a refusal. A complete observation can still show
an active reader or a changed route. Physical results remain pending.

### Paired reader native result · 21 December 2026

Release `707adea4bb41f7e1` from `d1618535a` returned one verified USB
session `session-0006633038b71576-00`. Boot, session and exit snapshots
preserved the same early pair. Both samples matched exactly.

| VGA | FBC | FBC status 2 | DDI | PSR | PSR status | eDP config |
| --- | --- | --- | --- | --- | --- | --- |
| 0x80002900 | 0 | 0 | 0x82010006 | 0x00100001 | 0x04000000 | 0xc0000000 |

VGA was disabled, FBC disabled with no segments, and PSR disabled with
state zero. The Pro panel route matched. The nonzero PSR link indication
still trips the existing whole-word veto. All three guards passed.
All 4,123 survey and 53 reader windows closed. Frame and blitter mapping
digests, full GGTT and plane/fence fingerprints matched across preload,
prestart and kernel. The SSD buffers remained pinned with both engines
running and no active commands in either sample. Wi-Fi remained fenced
and translation disabled. No ownership was granted.

Ubuntu boot ID changed and the one-shot entry was empty. The current
and recovery releases verified. Automatic return awaits operator
confirmation. Keep flips blocked pending continuous protection and
proof that prior readers have finished.

### Pro display reader validator · 21 December 2026

The operator confirmed automatic Ubuntu return for `707adea4bb41f7e1`.
Replaying its three archived snapshots against the exact seven-word
profile above produced zero mismatches and zero changes. This validates
the recorded samples. The new kernel validator ran in the VM only.

The paired observer now emits a version 2 summary. Blocker bits 0–6
identify deviations from the table in column order, bit 7 marks
disagreement between samples, and bit 8 marks invalid evidence. Require
both samples, three guards, powered wells, ordered timestamps and closure
of all 53 native windows (zero for the RAM fixture). Preserve unexpected
stable bits as mismatches even when the Air activity masks are clear.
The log reader independently recomputes the verdict and checks it against
version 2. Original version 1 logs have no kernel verdict.

Host and sanitizer runs covered 224 stable and 448 one-sided bit changes,
invalid capture state, floating values and the two Air profiles. The
same 672 mutations on copies of the native rows produced the expected
log verdicts. The VM verified persistence, default return and refusal
paths. The backing, single-flip ownership and original-plus-one tests
passed. The paired validator has no write authority. Keep the older
partial fence survey veto because it lacks the complete paired evidence.

```sh
make -j2 test-pro121-readers vm-pro121-readers
make -j2 test-intel-display-backing test-pro121-flip-ownership test-pro121-original-flip
```

### Paired readers during simulated ownership · 21 December 2026

Both host models now feed synthetic seven-word pairs through the Pro
validator. Each pair begins after the preceding pair ends on a separate
model clock. These checks do not estimate MMIO cost or flip deadlines.

* The single-lease test uses the real software display gate and transfer
  callbacks. It checks the pair before acquiring the display, at admission,
  on each live check and at final release. Only the spare has image
  storage. With a reader failure after admission the transfer stays
  pinned, the gate remains held and no further copy or post is allowed.
  The spare's 160 non-image pages and the firmware ring stay protected.
* The rotation test replaces the assumed auxiliary idle flag with fresh
  validation at acquisition, drawing, cancellation, posting, observation,
  handback and release. An observed latch still requires a separate
  outgoing-reader completion. Losing the pair during either step holds
  both buffers. Restoration checks each 64-page chunk and the final
  result. Injecting PSR activity after the first chunk leaves its prefix
  restored, the entire remaining tiled image unchanged and backups held.
  Both destinations are simulated in private RAM only.

The single-lease test also injects a transient PSR change while the spare
is live. An independent observer sees it. Advancing the provider generation
blocks return. Without that notification the next normal pair misses the
change, just as polling misses transient firmware and DMA writes. Native
ownership still needs continuous exclusion or reliable change reporting.
No kernel paths or device settings changed.

```sh
make -j2 test-pro121-readers test-pro121-flip-ownership test-pro121-post-exit
make -j2 test-pro121-single-lease test-pro121-original-flip
```

All five host targets passed. The single lease completed 400 live checks,
two posts and 4,000 restored pages. Separate runs retained ownership in
63 fault cases and on generation loss at each of the 400 checks. Clean
rotation restored both images after 0, 1, 32 and 33 frames.

### Broadwell reader protection and notification · 21 December 2026

**Decision.** Keep native flips blocked. The documented PSR history can
veto an operation. I found no single Broadwell control that freezes all
seven reader words or reports every change before an access. The actual
Pro interrupt masks, routing and ownership have yet to be measured.

**Correction to the transient example.** The simulated `live-psr` pulse
models a non-idle state without reaching sleep. A completed entry leaves
history even after exit. In [Intel's Broadwell register manual](https://cdrdv2-public.intel.com/690789/intel-gfx-prm-osrc-bdw-vol-02c-commandreference-registers.pdf)
(printed pp. 1468–1474), eDP `SRD_STATUS` at 0x6f840 contains a rolling
four-bit sleep-entry count in bits 19–16. Both archived Pro samples
had count zero. Their exact-word check rejects even one completed entry
from that baseline. An unchanged count cannot rule out a wrap, reset or
an aborted transition. No tested timing bound excludes those cases.
The 24-bit `SRD_PERF_CNT` at 0x6f844 measures sleeping milliseconds
with the display clock running. It is writable and cannot be treated as
an immutable event sequence.

| Candidate | Useful evidence | Remaining gap |
| --- | --- | --- |
| SRD_IMR 0x64834 and SRD_IIR 0x64838 | eDP bits 0, 1, 2 cover pre-entry, post-exit and error. Unmasked events persist until acknowledged by writing ones. | The documented reset mask 0x03030307 masks all three. Masked events leave no source bit. Repeated events can share a bit. A second consumer can clear it. |
| DE miscellaneous bit 19 and master interrupt | The source feeds DE miscellaneous. Inspect ISR/IMR/IIR/IER at 0x44460–0x4446c and master 0x44200 bits 22 and 31. | Delivery also requires downstream routing and service. A pending handler cannot prevent a store that already passed its check. |
| Primary flip done | Pipe interrupt bit 4 indicates completion of a primary flip. | No proof that other readers have stopped, that the outgoing image can be reused, or that its mappings remained unchanged. |
| FBC, VGA and eDP controls | Current state, compression segments and route remain useful refusal inputs. | No documented equivalent of a complete change history across these controls was identified. Even disabling VGA display does not lock the VGA aperture. |

See the same manual pp. 355, 361–362, 450, 953–954, 1255, 1522–1527
and 1768. The [Broadwell display sequence, p. 149](https://www.x.org/docs/intel/BDW/intel-gfx-prm-osrc-bdw-vol11-display_0.pdf)
requires waiting for idle after PSR disable. A control sample alone cannot
replace the wait. Linux v6.12 [defines the eDP source bits](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/i915/display/intel_psr_regs.h#L61-L80),
[selects the entry/exit events under debug control](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/i915/display/intel_psr.c#L364-L379)
and [services the Gen8 source](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/i915/display/intel_display_irq.c#L871-L893).
Ubuntu's handling does not establish the state inherited by SrvrOS.

**Protection boundary.** Keep the display token, read-only CPU windows,
pinned translations and boot gate. These constrain cooperating software.
They provide no independent guarantee against SMM, commands from an
inherited queue or peer writes. For a future writer require a protected
baseline, exclusion of competing writers throughout the lease, and
a hardware or cooperative protocol that blocks conflicting reader
activation until the current access finishes. Latch any loss of authority
before acknowledging it, retain the buffers and refuse further writes.
Even perfect eventual notification alone cannot close the interval
between validation and the memory access.

**Host evidence.** The event model assumes an otherwise quiet interrupt
tree. It covers 448 combinations of source, mask and downstream gates.
The extra veto checks pending source bits before and after a modeled copy.
A pending bit prevents the next copy even with delayed delivery. Injection
after admission leaves one modeled store completed before the veto.
Counter wrap tests are arithmetic cases, not measured transition rates.
The single lease now includes a completed entry while the spare is live
and refuses the reverse post even with the PSR state back at idle.
All 64 retained failures and all 400 generation changes passed.

**Next read-only measurement.** Bracket both existing guarded samples
with the SRD mask, source, counters and downstream registers listed above.
Record power, SMI, time and route stability. Preserve pending bits, never
acknowledge, unmask, install a handler or induce sleep. Report masked,
pending and unknown separately. A quiet run cannot qualify delivery or
unlock a flip. No native trial or kernel changes in this investigation.

```sh
make -j2 test-pro121-reader-events test-pro121-readers test-pro121-flip-ownership
make -j2 test-pro121-single-lease test-pro121-original-flip
```

### Inherited display interrupt audit · 21 December 2026

`make -j2 vm-pro121-reader-irq` builds a dedicated observation kernel
with the exact `srvros.pro121-readers=irq` option. The prior paired
profile remains separate. Four timestamped snapshots bracket the two
reader samples. Each reads SRD mask and identity, DE miscellaneous
status, mask, identity and enable, master control, SRD status and the
sleep counter. It also records PCI command/status, pin/line and the
MSI capability header after checking the fixed capability pointer.
This describes the route through the GPU's PCI interface. It does not
verify CPU delivery, consult an interrupt handler or change routing.

The extra 36 read-only windows bring the reader total to 89 in addition
to 4,123 mapping survey windows. Three power and plane guards and the
CPU/SMI checks remain required. No identity acknowledgement, mask write,
forced transition, reset, engine retirement or VT-d activation is part
of the observer. The existing USB receipt and return path is unchanged.

Use `pro121_reader_report.replay(..., irq=True)` on the archived session.
Treat the samples as sequential. Compare raw changes separately from the
reader verdict, including six entry counts and four sleep counters.
All-ones mask words remain unknown. Unexpected upper sleep-counter bits
suppress the millisecond interpretation. A pending source can predate
the trial. Quiet snapshots cannot establish delivery or exclusion.

Host tests passed 267 read injections and refusal of four incorrect PCI
inputs. OVMF preserved a synthetic pending source across all four reads,
saved the receipt, and returned to the default entry. Missing handoff
and missing workspace controls refused. The previous native pair replayed
under its own profile and failed IRQ profile verification as expected.
Physical measurements remain pending.

### Native interrupt audit result · 21 December 2026

Release `d3fe91b16454e27c` from `db61bb3de` returned one verified USB
session `session-000663309fc59494-00`. The four snapshots spanned
366,498 TSC ticks and agreed on all twelve words. Both reader
samples matched the Pro profile. All six PSR status reads
were 0x04000000 with state and entry count zero. All four residency
reads were zero.

| Path | Observed values | Interpretation |
| --- | --- | --- |
| SRD | IMR 0x03030307, IIR 0 | Pre-entry, post-exit and error masked |
| DE miscellaneous | IMR 0xbbf88000, ISR/IIR/IER 0 | Bit 19 masked, disabled and clear |
| Master | 0 | Graphics interrupt delivery disabled |
| PCI | command/status 0x00900007, pin/line 0x0100, MSI header 0xd005 | INTA declared, line 0, MSI disabled |

The inherited route cannot supply PSR notifications as sampled. A clear
source under this mask cannot exclude transient activity. These results
cover a short early-boot interval and supply no delivery or ownership
proof. No event was stimulated, unmasked or acknowledged.

All 4,123 survey and 89 audit windows closed. Mapping fingerprints and
display mode matched at all three stages. SSD reservations remained
installed with both AHCI engines running and no active commands in either
sample. Wi-Fi remained fenced and translation off. The standard desktop
and recovery releases verified. Ubuntu boot ID changed and next_entry
was empty. The operator confirmed automatic return to Ubuntu.

### Reversible display interrupt ownership in RAM · 21 December 2026

The host model starts from the four configuration words captured in
`d3fe91b16454e27c`. It rejects pending source, miscellaneous or unrelated
interrupts before acquisition. A separate synthetic provider supplies
exclusive ownership. The model separates configuration from event
history and never acknowledges an identity bit.

| Mode | Configuration changed in RAM | Observation |
| --- | --- | --- |
| Source only | Unmask the three eDP events in SRD_IMR | A pending source vetoes the next operation even without CPU delivery. |
| Routed | Enable and unmask DE miscellaneous bit 19, enable the master, then unmask eDP | A simulated handler records an event and revokes the lease. A delayed handler still leaves pending evidence for the polling check. |

Routed tests assume exclusive control of the interrupt tree and an
available private handler and PCI path. They do not configure PCI or
establish that the laptop provides those conditions. Setup opens the
source last. Cleanup masks it first and unwinds in reverse order. Each
step requires the owner generation and expected register values.
Interrupted cleanup retains the token for retry. A competing configuration
or lost ownership stops restoration without overwriting the foreign state.
The original configuration can be restored with new pending bits intact.
Restoring the interrupt settings never authorizes image reuse.

The single-lease simulation checks interrupt evidence alongside the
seven-word reader pair at admission, every transfer check and release.
Both modes completed a forward and reverse flip and restored 4,000 image
pages. All 16 IRQ faults ran in both modes, including events at arm,
post, latch, outgoing reader completion, partial restoration and final
release. The retained-failure suite covered 80 cases and separate
generation loss at all 400 live checks. The independent tests exercised
192 pending-bit refusals, ten acquisition and cleanup failure points,
repeated retry, handler loss and stale callbacks.

**Limit.** A transient source mask change can hide an entry pulse when
the actor also restores the mask before the next check and fails to
report the ownership loss. A detected event can stop subsequent work
but cannot prevent a memory access already in progress. Prefer the
source-only model for further simulation because it avoids sharing the
master route. Neither mode proves continuous exclusion. No native
interrupt access, hardware flip, engine reset or retirement, VT-d,
USB, SSD or Wi-Fi changes were made.

```sh
make -j2 test-pro121-irq-lease test-pro121-reader-events test-pro121-single-lease
make -j2 test-pro121-readers test-pro121-flip-ownership test-pro121-original-flip
```

### Source-only PSR monitor and mask recovery · 21 December 2026

The Pro single-lease rehearsal now uses a separate, serialized source
monitor. Its only configuration operation requests a change to the three
eDP mask bits under the same owner generation. The host adapter requires
the captured source mask `0x03030307` and unchanged downstream controls.
It requests `0x03030300` for monitoring and verifies the exact inherited
word on exit. It has no identity-clear, route-enable or handler operation.

A snapshot checks the mask twice, reads source identity on both sides of
the status checks, and accumulates observed source, miscellaneous and
other pending bits. It refuses a nonzero entry counter, unexpected PSR
state, residency change from the captured zero baseline, unreadable
registers or lost exclusion. The independent seven-register reader check
remains in the flip rehearsal. Pending events before admission cause no
writes. Later events revoke use and remain pending after mask recovery.

A mask request can be queued, dropped or applied despite a lost reply in
the fault fixture. An ordered mask read drains queued requests in this
model. Failed verification after a possible change leaves the monitor in
recovery. A retry first checks ownership and reads back the mask. It can
verify a completed restore without writing again. It refuses to replace
a foreign mask. Successful cleanup does not clear revocation or release a
framebuffer held after a failed flip.

Tests cover 192 single-bit baseline deviations and five injections at
each of 42 operations in a clean start, poll and stop. Additional cases
cover repeated failed reads, copied sessions and all seven combinations
of source bits cleared by a simulated external consumer after detection.
The integrated lease tests cover 80 retained failures and ownership loss
at each of 400 checks. All access is to private RAM. No native provider,
interrupt change, GPU reset or retirement, VT-d activation, USB timing,
SSD or Wi-Fi change is included.

The posted-write ordering and exclusive provider are model assumptions.
Neither the start nor the stop check can prevent a competing writer
between observations. Hardware flips remain blocked.

```sh
make -j2 test-pro121-psr-source test-pro121-irq-lease test-pro121-single-lease
```

### Source-only PSR monitor in the diagnostic kernel

Run `make -j2 vm-pro121-psr-source` for the isolated OVMF profile.
The VM entry and host tests share the serialized monitor in
`kernel/diagnostics/pro121_psr_source.h`. Only the VM profile links
`pro121_psr_vm.c`. It starts after a consistent synthetic EFI import and
a matching seven-register reader pair. Each of the four inherited IRQ
samples has a foreign route and pending events. The provider refuses
ownership before a mask request. The evidence remains intact.

A separate RAM bank models the Pro's quiet route. The clean case requires
two posted requests, two mask readback drains and verified handback.
All seven nonempty event combinations are injected before admission,
while active and immediately before the restore drains. Each case checks
the original bits and sticky evidence. Six further cases cover lost
replies on both requests, entry and residency drift, downstream pending
bits and a stale generation. The stale owner cannot restore the mask.
That private bank stays quarantined for the rest of its test.

The exercise assumes serialization and modeled posting semantics. It
cannot establish continuous exclusion, physical event latching or safe
scanout reuse. No native register provider or new hardware permission
is included.

QEMU/KVM passed the four refusals, one clean cycle, 21 event cases and
six faults. Session `session-00066330dd1aa287-00` retained the four
IRQ brackets on the disposable USB image. The guest returned to the
default boot marker. The same ELF skipped monitoring when the EFI record
was absent and refused to save without the virtual USB device. The
harness checks the monitor verdicts on the debug port separately from
the unchanged reader receipt.

### Guarded PSR register adapter before physical mask changes

`make -j2 test-pro121-psr-port` builds a separate native observer ELF
with the exact `srvros.pro121-readers=psr-dry` recipe and runs its
RAM-backed host fixture. It does not stage or boot that ELF. The existing
IRQ profile keeps its previous recipe and observation count.

The new profile requires the complete 89-window observation, matching
reader pair and four ordered quiet IRQ samples from the profile recorded
in session `session-000663309fc59494-00`. It then requests two fresh
snapshots. Each of eight reads per snapshot is bracketed by three route
reads on each side, for 112 read-only windows in total. The observer
checks the EFI nonce, CPU and SMI count, GPU claim, sealed blitter port,
sole kernel root, PCI routing, Wi-Fi fence and window cleanup. It treats
the live DE misc ISR separately from the pending IIR. The native setter
is absent. A quiet result grants no exclusive access.

The host fixture passed 48 IRQ field mutations, malformed timestamps,
336 failed, floating or changed loads, and five mapping or cleanup
faults. A retained window prevents further access. The fixture passed
again with address and undefined behavior sanitizers. Source and lease
regressions passed. The VM uses the same offset decoder with a private
RAM mask setter. QEMU/KVM session `session-00066330f04d98fe-00` passed
five additional refusal and recovery cases covering the misc mask,
enable, master, foreign mask and floating mask. Recovery required the
fixture to restore the external condition under the same ticket.
Generation loss still quarantines the bank. The default boot marker and
both refusal controls passed.

No physical trial was run. The observer cannot exclude transient
firmware interference or establish physical posted-write ordering.
GPU reset, retirement, VT-d and flips remain blocked. USB timing, the
SSD and Wi-Fi fencing are unchanged.

### Preparing the read-only PSR trial

The dry observer now buffers each completed offset and value in RAM.
It prints the numbered rows after sampling, before the existing USB
checkpoint. No extra MMIO loads or console output are added between
samples. The native profile has no mask setter. Its dedicated replay
requires the exact boot command, matching mapping and reader evidence,
four quiet IRQ brackets, two ordered groups of 56 loads, 112 matching
unmaps and zero writes or grants. All three USB snapshots must retain
the same trace. Short or changed traces remain diagnostic evidence only.

The RAM-backed native window emitted 112 matching rows. The parser
rejected deletion or corruption at every row and at the summary.
The synthetic VM exercises the shared register decoder and the return
path. The separate staged EFI VM must refuse the foreign machine and
consume the one-shot entry. Neither qualifies the physical observations.

### Physical PSR read-only result

Release `b2b455c25ea517ed` from `537b3c869` produced exactly one
new USB session, `session-0006633178ac8527-00`. All three snapshots
retained the same 112 ordered register reads. All 112 windows closed.
The four IRQ samples and paired reader observations matched the prior
quiet baseline. The source mask stayed at 0x03030307 when sampled,
with no pending bits, status 0x04000000 and zero residency count.
No mask writes or ownership grants occurred.

Both AHCI samples showed the list and receive engines running with no
issued or active command. Translation stayed off and Wi-Fi stayed fenced.
The current and recovery releases verified. Ubuntu's boot ID changed
and GRUB next_entry was empty. These checks alone cannot distinguish
an automatic return from an assisted reboot. The archive and checksums
are under `hardware-macbookpro12-1/psr-dry-b2b455c25ea517ed` beside
the checkout. This qualifies the read path only. Masked events between
reads, exclusive ownership and physical restoration remain unverified.

### PSR mask ownership review after the dry trial

The operator confirmed automatic return for `session-0006633178ac8527-00`.
The archived checksums verified. The 112 numbered rows from the RAM
fixture matched the physical boot log byte for byte.

**Decision.** No exclusive source ownership was established. Keep the
native setter absent. No additional native trial is necessary to show
the gap. The following tests are counterexamples in RAM, not evidence
of interference during the physical trial.

* The boot policy rejects the legacy GPU client and the sealed blitter
  port denies cooperating submitters. The VMM checks the current kernel
  root, clear IF and absent secondary address spaces. Those checks do
  not serialize all users of the same observer identity. The boot claim
  deliberately accepts a repeated matching claim. A second observer
  with its own trace passed at each of 111 gaps in a serialized replay.
  The current native entry has a single call site.
* The same 111 gaps each admitted an interval of unmasking followed by
  remasking without a visible change. A second model added a source
  event and an independent acknowledgement during that interval. The
  route stayed disabled. All traces matched. A changed SMI count was
  detected at every gap. A lasting mask change after read 102 escaped
  the final ten reads, which check routing and identity. Moving the
  final mask read would shift the gap.
* The VM provider was exercised on the host with its exclusion assumption
  deliberately violated. A second opener normally fails while the mask
  is open. After an external restore and reopen with the same ticket,
  the old owner could close the new session, both in normal cleanup and
  after a lost reply. Advancing the generation blocked both stale
  restores, leaving the RAM bank quarantined.

The Broadwell [register reference](https://cdrdv2-public.intel.com/690789/intel-gfx-prm-osrc-bdw-vol-02c-commandreference-registers.pdf)
pages 1468–1469 describe an R/W mask and a write-one-to-clear identity.
Neither word identifies the writer. No same-boot contract excludes
firmware, other engines or peers from modifying these registers or
consuming events. The dry boot nonce is shared across the boot.

A future writer needs a single non-reentrant reservation covering both
configuration and acknowledgement, a fresh generation per acquisition,
and exclusion of external actors through verified restoration. A stale
owner must retain the failure without attempting cleanup against a new
owner. A software reservation alone covers only participating clients.

Run `make -j2 test-pro121-psr-ownership test-intel-boot-claim test-pro121-psr-source test-pro121-irq-lease`.
Both new host tests also passed address and undefined behavior sanitizers.

### Non-reentrant PSR reservation

The dry observer uses one atomic slot for the Pro source. Its boot
nonce remains a binding check. Each successful reservation instead
receives a fresh 64-bit ticket for the lifetime of that slot. Two low
bits encode free, reserved between calls and in use. Admission does
one compare-and-exchange and never waits on an interrupted owner.
An exhausted slot stays closed. Tickets must travel with callbacks,
including cleanup, even if a session address is reused.

The read-only path acquires before resetting the trace and releases
on return. Existing native mapping failure guards still apply. The
VM models one slot per RAM device and retains the reservation across
polls, lost replies and incomplete restoration. A competing start
cannot use an externally restored mask to take the source. Stale
callbacks fail before reading mutable session fields. Recovery verifies
the drain and inherited mask before release. Loss of the independent
provider epoch leaves the reservation quarantined.

The host test denied same-client reentry at all 111 gaps and retained
the 112 exact reads from the archived dry trial. External changes can
still escape the same trace. The reservation covers participating
software only. No physical mask setter, acknowledgment or hardware
permission was added. Native qualification of the previous read trace
does not qualify this revised binary.

Four host threads completed 512 rounds with one reservation winner,
one successful start and one successful stop per round. Both ownership
tests passed address and undefined behavior sanitizers. QEMU/KVM session
`session-00066331a24769d9-00` blocked competing owners during active
use and recovery, denied stale callbacks after reuse, passed 21 event
and 11 fault cases, preserved the pending IRQ evidence and reached the
default boot marker. Missing-record and absent-USB controls passed.

Run `make -j2 test-pro121-psr-ownership`, then
`make -j2 test-pro121-psr-port`, then `make -j2 vm-pro121-psr-source`.

### PSR source register exclusion · 22 December 2026

**Keep the native setter absent.** The reservation excludes participating
SrvrOS callers. No reviewed interface gives SrvrOS an exclusive lease
over both source words, including all access paths and event consumers.
This is an unresolved ownership question. No interference was observed
on this laptop. Another quiet sample cannot settle it.

#### Two CPU access paths

* The dry kernel checks GTTMMADR at PCI 00:02.0 offset 0x10 and
  requires 0xc0000004 with zero high word. The two DWORDs are
  SRD_IMR at 0xc0064834 and SRD_IIR at 0xc0064838, within the same
  4 KiB page. The first is a shared R/W mask. The second latches
  unmasked events and has write-one-to-clear semantics. Neither exposes
  an owner, generation or transactional restore. A write to the first
  can change another user's mask. A consumer of the second can erase
  the history needed by the monitor. See the [Broadwell register
  reference](https://cdrdv2-public.intel.com/690789/intel-gfx-prm-osrc-bdw-vol-02c-commandreference-registers.pdf)
  pages 1468–1469 and the Device 2 IOBAR definition.
* Intel's [fifth generation processor datasheet, volume 2](https://www.mouser.com/pdfdocs/5th-gen-core-family-datasheet-vol-2.pdf#page=31)
  documents indexed I/O access to graphics MMIO. Ubuntu capture
  20261214-195441 reports a 64-byte BAR4 allocation at 0x3000.
  The documented index/data pair occupies the first eight bytes.
  The previous native PCI command had I/O decode enabled. Its
  fingerprint omits PCI offset 0x20, so the Ubuntu port base cannot
  be attributed to that SrvrOS boot. The checker treats the pair as
  a candidate path and never accesses the ports. A read-only CPU PTE
  cannot mediate port I/O or independent firmware mappings.

#### Firmware inventory

The offline checker validates the Pro model, Ubuntu resources, DSDT
hash, nine ACPI headers and checksums, and the archived native receipt.
It disassembles the DSDT with SSDT4 and SSDT6 as external definitions,
then each SSDT with the DSDT. This avoids duplicate CPU definitions and
resolves the Thunderbolt GNVS fields. HDOS and HNOT remain guessed
externals in the DSDT. No AML is run.

| Address space | Literal ranges disjoint | Literal overlaps | Unresolved expressions |
| --- | ---: | ---: | ---: |
| SystemMemory against both source words | 7 | 0 | 21 |
| SystemIO against Ubuntu's index/data pair | 7 | 0 | 4 |

No explicit hexadecimal source offset or absolute DWORD address appeared
in these listings. This conservative count leaves named bases unresolved
even where an initializer exists. GFXH declares a PCI region spanning
the BARs but its displayed fields only cover vendor and device IDs.
IGDP starts at 0x40. IGDM uses ASLB. CCDC uses a computed HDAU address
and the shown VSTR path reads CDEC. SSDT8 contains three Load sites.
Static declarations cannot rule out computed targets, additional AML,
SMM or runtime firmware. The early diagnostic does not dispatch AML
during sampling. It supplies no binding promise from SMM covering
either CPU access path through restoration.

#### Other possible writers

* **GPU engines.** [Broadwell command stream programming](https://cdrdv2-public.intel.com/690866/intel-gfx-prm-osrc-bdw-vol-06-command_stream_programming.pdf#page=29)
  distinguishes privileged and non-privileged operations. FORCE_TO_NONPRIV
  can extend register access (register reference p. 491). It supplies no
  universal write veto. A sealed software blitter port cannot establish
  the privilege, reachability or lifetime of inherited work. No specific
  command stream was shown to write these two words.
* **Peripheral requests.** The processor datasheet §§2.13–2.14 restricts
  upstream I/O and configuration cycles and describes aborted DMI memory
  writes above TOLUD and below 4 GiB outside PCIe and GMADR decode.
  The captured graphics aperture ends at 0xc0000000 exclusive, before
  the PSR page. This is a candidate exclusion for traffic governed by
  those rules. Applying it requires the actual Broadwell-U OPI routing,
  same-boot TOLUD, decode windows and requester paths. Do not infer
  reachability from bus mastering alone or extend DMI rules to internal
  agents. See also [PCI peer routing limits](https://docs.kernel.org/driver-api/pci/p2pdma.html).

The archived Ubuntu bridge inventory has five PCH root ports at
00:1c.{0,1,2,4,5}. Of 15 downstream windows, eight are disabled and
seven are disjoint from the corresponding target. These are downstream
resource assignments. They do not prove upstream isolation. The audit
produced identical reports from the build and preserved capture copies.

**Next useful evidence.** Audit the same-boot host bridge and root port decode
windows, TOLUD and GPU BAR4 from PCI configuration only. Keep indexed
I/O untouched. This can narrow peripheral uncertainty. It cannot grant
firmware ownership. Require a documented platform exclusion or explicit
cooperative handoff that also protects acknowledgements before any
physical mask change. Without one, retain the read-only path.

Run `make test-pro121-psr-ownership`. To reproduce the local report
from the checkout with iASL installed, use

```sh
python3 tools/pro121_psr_exclusion.py build/hardware/20261214-195441 \
  ../hardware-macbookpro12-1/psr-dry-b2b455c25ea517ed/evidence/session-0006633178ac8527-00 \
  b2b455c25ea517ed
```

The report describes two separate captures. Every result keeps grants
at zero. The 112 native rows revalidated, with no new boot or hardware
changes.

### Preparing the native PCI routing observation · 22 December 2026

The dedicated `srvros.pro121-readers=routing` image brackets the existing
89 display-reader windows with two 81-DWORD PCI configuration samples.
It requires the Pro EFI import, the expected bus-zero ECAM mapping and
seven enumerated functions. The new reader uses aligned configuration
loads only. It never sizes a BAR, accesses graphics index/data ports,
writes PCI configuration or traverses downstream endpoints.

* Host 00:00.0 supplies GGC, DEVEN, PCIEXBAR, BDSM, BGSM, TSEGMB and
  TOLUD. See [Intel 330835-003, pp. 42–43](https://www.mouser.com/pdfdocs/5th-gen-core-family-datasheet-vol-2.pdf#page=42).
* GPU 00:02.0 supplies both halves of the MMIO and aperture BARs and
  the I/O BAR at 0x20. Command and status accompany each function.
* Root ports 00:1c.{0,1,2,4,5} supply bus numbering, I/O and memory
  windows including upper words, and bridge control. Decoding separates
  geometric overlap from command enable. Downstream placement cannot
  establish upstream exclusion. All grants remain zero.

Run `make -j2 vm-pro121-routing`. The RAM fixture intentionally retains
a pending interrupt. QEMU/KVM session `session-00066332be6edd46-00`
verified both routing brackets, the reader and IRQ evidence, USB save,
default return and both refusal controls. Host fixtures rejected six
binding failures and 28 identity/header/command faults. Replay tests
cover missing rows, swapped profile, BAR drift, disabled and wide
windows and address overlap. Native evidence requires a separate
one-shot boot and replay with `irq=True, routing=True`.

### Native routing result · 22 December 2026

Release `6224165b7a2c4cc1` from `0098e82f5` returned one verified
session, `session-00066332ca18ab44-00`. Both 81-word samples matched
exactly. The three USB snapshots agree. All four IRQ brackets were
quiet and the reader pair had zero blockers. Configuration writes
and grants were zero.

* Host 8086:1604 reported DEVEN 0x31 (PEG function bits clear),
  PCIEXBAR 0xe0000001, GGC 0x2c1 and locked TOLUD 0x90000000.
  TSEG, GTT stolen and data stolen bases were 0x8b000000, 0x8b800000
  and 0x8c000000 respectively.
* The MMIO base was 0xc0000000. The PSR DWORDs were above TOLUD and
  outside the graphics aperture. BAR4 confirmed the index/data pair
  at 0x3000 and 0x3004 with I/O decode enabled. Neither port was used.
* All 15 downstream windows matched the archived Ubuntu assignments
  in both samples. Eight were disabled. The other seven missed both
  targets in their respective spaces. VGA forwarding was clear on
  all five ports.

This resolves the native BAR4 and window placement questions. Upstream
OPI forwarding, processor firmware and internal GPU access remain
unverified. Keep physical mask changes disabled. Wi-Fi remained fenced,
translation was off and both samples showed running AHCI command and
receive engines with no active command. The current and recovery
payloads verified. Ubuntu boot ID changed and GRUB next_entry was empty.
The archive is in `hardware-macbookpro12-1/routing-6224165b7a2c4cc1`
beside the checkout.

### Upstream OPI and firmware review · 22 December 2026

The operator confirmed automatic Ubuntu return for release
`6224165b7a2c4cc1`, session `session-00066332ca18ab44-00`. The saved
checksums verified. This review used the archived logs and ACPI tables
only. It did not rearm a boot or exercise any port or register.

**Decision.** The measured addresses match Intel's rejection rules for
ordinary upstream DMI memory writes to the two source words. This
narrows the peripheral question. It does not establish continuous
exclusion or justify a physical mask change.

#### Applying the processor decode rules

[Intel 330834, pp. 10 and 16](https://cdrdv2-public.intel.com/330834/5th-gen-core-family-datasheet-vol-1.pdf#page=16)
covers the i5-5257U and identifies 330837 as its I/O companion.
The available [330837-002 §5.1](https://www.intel.co.uk/content/dam/www/public/us/en/documents/datasheets/core-m-processor-platform-i-o-datasheet.pdf#page=125)
uses OPI for on-package DMI. That revision is Core M branded. It
supports the terminology, without providing a per-requester guarantee
for this U-series board. The applicable processor-side rules are
[Intel 330835-003 §§2.13–2.14 and Figure 7](https://www.mouser.com/pdfdocs/5th-gen-core-family-datasheet-vol-2.pdf#page=34).

* Both words lie in [0xc0064834, 0xc006483c), above locked TOLUD
  0x90000000 and below 4 GiB. The CPU PEG function enables were clear.
  The PCH bridge windows are a separate consistency check. They do
  not supply a filter on inbound traffic.
* The native GMADR BAR read 0xb000000c with high word zero. MSAC was
  not sampled. [§3.2.24](https://www.mouser.com/pdfdocs/5th-gen-core-family-datasheet-vol-2.pdf#page=83)
  requires bit 28 of the base to read zero for 512 MiB and wider
  apertures. It read one. The compatible sizes are 128 and 256 MiB.
  Their exclusive ends are 0xb8000000 and 0xc0000000. Neither includes
  the mask or identity DWORD. This uses the native BAR alignment alone.
* For ordinary VC0 writes the aperture exception therefore does not
  cover these MMIO words. The documented above-TOLUD rule predicts
  master abort outside the PCIe and aperture ranges. VCp and VC1
  restrict peer writes. VCm targets ME stolen memory. Upstream I/O
  and configuration cycles are unsupported, including attempts to
  access the index/data pair as I/O. A memory transaction at 0x3000
  is a different address space. No invalid transaction was attempted.
* This conclusion applies only while decode is unchanged and to
  requests traversing that decoder. It does not prove requester paths,
  special message handling, exclusion of on-die agents, or protection
  of framebuffer contents through the aperture. In particular the
  aperture write exception still matters for page flipping.

#### Firmware and local writers

[UEFI ExitBootServices](https://uefi.org/specs/UEFI/2.10/07_Services_Boot_Services.html#efi-boot-services-exitbootservices)
ends boot services. Its memory handoff does not document a reservation
of either PSR word against SMM. CPU-originated graphics MMIO and indexed
I/O remain distinct from incoming OPI requests.

The captured Pro DSDT has a PCI host bridge UUID in PCI0._OSC.
The Darwin OSYS path gates negotiation on NEXP and calls empty NHPG
and NPME methods for the corresponding control bits. No register
ownership exchange appeared. IGPU._DOS stores the low three bits
in DSEN and can call an optional HDOS. [ACPI Appendix B.4.1](https://uefi.org/specs/ACPI/6.6/Apx_B_Video_Extensions.html)
covers output switching and brightness policy. GSCI can process and
clear mailbox requests. Neither that handshake nor driver readiness
binds SMM or an independent event consumer to the SrvrOS ticket.
The optional HDOS and HNOT implementations remain unresolved. No
firmware write was observed or inferred from these paths.

Keep the native setter absent. Another routing snapshot or a direct
MSAC read cannot settle the firmware question. Reopen physical writes
only with a documented exclusion mechanism or cooperative owner covering
both CPU paths and the GPU, including pending events and restoration.
Until then, prefer presentation work that needs no PSR writes.

```sh
python3 tools/pro121_routing_report.py ../hardware-macbookpro12-1/routing-6224165b7a2c4cc1
python3 tools/test_pro121_routing_report.py
```

The offline report checks the archive, replays both native samples,
and keeps ownership grants at zero. Synthetic evidence, drift, a
conflicting window, enabled PEG, an unexpected ECAM base or a failed
low-memory boundary check prevent a positive address match.

#### 2026-12-22 · Presentation without PSR writes

Host investigation from `0b589a8cb`. No kernel, dependency, scheduling,
device or mask changes. Keep GPU reset, retirement, translation changes
and VT-d blocked, USB timing unchanged, SSD undisturbed and Wi-Fi fenced.

[Synchronized flips](https://docs.kernel.org/gpu/drm-kms.html#page-flipping)
remain the preferred way to switch complete images at vertical blank.
Leaving PSR untouched does nothing to acquire a second surface, exclude
other writers or prove when the outgoing surface can be reused. An
asynchronous flip permits tearing. A RAM back buffer freezes composition
but still needs a visible upload. Blank alone lasts about 466 µs against
roughly 2 ms for the measured move and 4.73 ms for the full image.

Test one alternative on the inherited surface. Freeze all damage from
the last presented position to the newest composition. Sample once just
before launch. Require every affected row already past the previous
scan plus two lines, even if all stores start immediately. Copy the
existing strips in order with no planned waits. Require completion before
the same target scan reaches each strip, charging eight prefetch lines,
one uncertain sample line, 20 µs visibility allowance and one cumulative
stall allowance. Shared completion charges the whole burst against the
first deadline. Individual completion assumes each ordered prefix can
become visible independently. Neither visibility assumption is verified.

Reuse the two unchanged-image band passes from `6bfd42390cbe7382`,
taking the larger ordered cost plus 1 µs per strip. These are separated
measurements of a fixed 1024×768 move by (32,32) and a full redraw.
They do not measure consecutive writes or arbitrary interactive damage.

| Stall allowance | Move shared / individual starts | Full shared / individual starts |
|---:|---:|---:|
| 0 µs | 639 / 813 | 0 / 3 |
| 500 µs | 589 / 764 | 0 / 0 |
| 2000 µs | 441 / 616 | 0 / 0 |
| 5000 µs | 145 / 319 | 0 / 0 |
| 10000 µs | 0 / 0 | 0 / 0 |

Of 1646 nominal line phases, the shared 500 µs move admits lines
1122–1645 and 0–64 across wrap. The ideal wait to the next opening is
at most 10.708 ms. Aiming at its center instead allows roughly ±2.98 ms
of phase error. Always resample before writing. These figures exclude
composition and assume nominal timing. They are separate from time to
panel display.

Use 4741 service stamps from the independent `b2915091e835a22f` boot
as hypothetical polling opportunities. For each complete six-poll
sequence, rotate the launch interval by each elapsed time and check
coverage of the entire phase circle. With zero extra stall the worst
wait from first poll is 42.046 ms every tick or 82.499 ms every other
tick. With 500 µs reserved, 4 of 4736 and 4 of 4731 sequences respectively
leave some initial phases uncovered. This is a coverage test, not an
observed miss rate. No tick or timer changes follow from it.

Next measure consecutive copies of unchanged content and cumulative
interrupt delays under load. In RAM, test coalescing from the last
presented image, rechecking actual geometry and rejecting unsafe starts
without an immediate upload. Keep full redraws separate. A late stall
after the first store can still expose mixed images. No atomicity or
tear-free guarantee follows, and indefinite skipping risks starvation.

```sh
python3 tools/pro121_burst.py \
  ../hardware-macbookpro12-1/band121-6bfd42390cbe7382/native-return/collection-0p3kazeo/session-000662de0c59b718-00 \
  ../hardware-macbookpro12-1/phase-b2915091e835a22f/session-0006630acfa7bf12-00/exit.log
PYTHONPATH=tools python3 -m unittest test_pro121_burst test_pro121_presenter test_pro121_band_trace test_pro121_phase
```

All 15 host tests passed, including direct comparison across every
phase, strict deadline equality, wrap, coverage gaps and invalid inputs.

#### 2026-12-22 · Consecutive offscreen writes and coherent horizontal motion

Host tools only from `2aea3056e`. On the Pro's i5-5257U in Ubuntu,
allocate a private linear write-combined i915 object through the render
node. Use the direct RGB volatile store loop and 64 KiB staging limit
from the SrvrOS blit. Finish each burst with one MFENCE. No per-strip
wait, syscall or log. Warm each case and check every pixel, including
unchanged background. Rotate order across 64 samples per case per
condition. A second thread continuously copies 64 KiB blocks between
two 16 MiB arrays during the loaded pass. Its progress counter advanced
during every loaded measurement bracket. Baseline includes ordinary
Ubuntu activity. No display access, GPU command submission, PSR change,
reset, retirement, VT-d activation, USB timing, SSD or Wi-Fi changes.

| Consecutive writes | Baseline median ms | Loaded median ms | Loaded p95 ms | Loaded max ms |
|---|---:|---:|---:|---:|
| Both 1024×768 rectangles | 4.413 | 6.033 | 12.485 | 13.497 |
| One 1056×768 union | 2.580 | 3.186 | 6.505 | 7.591 |
| Full 2560×1600 | 12.423 | 13.801 | 30.471 | 37.169 |

For a 32 px horizontal move, each of eight 96-row bands copies
either both overlapping spans or the union once. The full case uses
sixteen strips. The union reduces bytes from 6,291,456 to 3,244,032.
This differs from the previous diagonal case. The linear object omits
tiled scanout, kernel validation, yields and display traffic on that
object. CPU elapsed time through ordering cannot establish panel
visibility or a native time bound.

Replay a single opaque window over a fixed background. A 100 Hz
triangle wave moves its left edge between 256 and 288 at y=320 for
3.2 s. Freeze the newest composed image on admission. Hold further
input separately until completion. Always cover the entire envelope,
including the last visible and any partially copied position. A failed
prefix keeps repair pending. Reject movement outside this footprint.
Compare completed pixels with the expected generation. Large jumps,
unrelated damage, occlusion and actual input latency remain untested.

Cycle the measured loaded union samples in order, using nominal scan
timing and the previous shared guards including 500 µs extra margin.
Start the synthetic clock at line zero. With nearest-rank p95 cost,
174 launch lines qualify and ordinary 10 ms polls complete 42 updates
with the last input pending. Using the maximum leaves only lines
1090–1156 (about 679 µs). All 320 polls miss for this starting phase.
An ideal poll on line 1090 once per turn completes 192 updates with
either budget, no modeled deadline misses and the last position visible
in RAM. The ideal poll assumes composition is ready, with no dispatch
delay. It provides a comparison point, not a measured frame rate.
A missed deadline can still tear even with correct final pixels.

Prefer testing measured dispatch against that narrow interval before
any live policy. Verify the same consecutive union writes through
SrvrOS on unchanged content before applying the Ubuntu estimates.
No live scheduling, visible copy, hardware trial or reboot here.

Archive `../hardware-macbookpro12-1/burst-abc242a8606c/burst-host.txt`
has SHA-256 `abc242a8606c6f42265f016a785ba1612ff0b76d123887cc5a74cf050af3b448`.
All 20 host tests passed including every interrupted prefix, newer
input during a copy, late completion, phase wrap and load validation.

```sh
cc -O2 -Wall -Wextra -Werror -pthread tools/pro121_burst_host.c -o build/pro121-burst-host
timeout 25 build/pro121-burst-host > build/burst-host.txt
python3 tools/pro121_coherent.py build/burst-host.txt
PYTHONPATH=tools python3 -m unittest test_pro121_coherent test_pro121_burst test_pro121_presenter test_pro121_band_trace test_pro121_phase
```

#### 2026-12-22 · Native combined-copy measurement scope

Starting at `5a5443285`, main `4ff0f466b`, matched SrvrUI `4c05fc09c`,
SrvrApps `0f24b0aac`, SrvrPorts `d1868d112`. Build `make -j2 pro121-burst`
using the existing scan kernel and a separate automatic desktop. After
Help settles, sample before and after 64 ordinary waits with no copy,
then 64 waits each followed by eight consecutive unchanged 1056×96
blits at x=256 starting at y=320. Buffer timestamps through one MFENCE
and the final scanline read. Do not gate uploads or add waits.

Use `python3 tools/pro121_defer_smoke.py RELEASE --burst` on the staged
image. Require all 384 scanline queries refused on Q35, all 128 records
in the saved exit log, clean USB unmount and reset. For native returns
use `python3 tools/pro121_burst_trace.py EXIT_LOG` after device and
session checks. Report line 1090–1156 hits, conservative query returns
inside that window, signed time from the first future opening estimated
before the wait, and nearest phase offsets. Use nominal timing, reject
inconsistent brackets, and retain rejected timings separately from
phase qualification. Compare ordinary wake alignment only. No targeted
timer is armed. CPU ordering cannot establish panel visibility.

Keep PSR unchanged, GPU reset, retirement and VT-d blocked, Wi-Fi fenced,
SSD undisturbed, production scheduling and USB timing unchanged.

#### Combined-copy VM result and native handoff

23 Python tests passed. The first Q35 release `a6a974e7f6adeeb4`
overflowed the 64-slot UI report queue by 65 messages. It failed
desktop status and was never armed. Release `ee8dc54485373460` at
`5f7a09d17` drains up to four records per subsequent loop after all
measurements. The C fixture verified 512 blits, 384 probes, backpressure
and refusal of incompatible surfaces. Q35 saved all 128 rows and
the footer, refused all hardware samples, dropped zero messages,
returned status zero, unmounted cleanly and reset. VM exit SHA-256
`9458a2a934e94dccab61efa2248c246433c38cfdcc4eec9bcd824a5b8842bac7`.

Prepared `../hardware-macbookpro12-1/burst-ee8dc54485373460`.
Ubuntu boot `4bb31622-e847-4824-ae96-b0d8a00c2bb7`, EFI `8021-69D8`,
USB `8ADF-57E0` with 435 matching files, current `67797f99737744c2`
and recovery `f9cbab44a38847a8` verified. GRUB emitted disk lookup
warnings, next_entry empty. Unprivileged validation passed. The
launcher requires a privileged Terminal for separate EFI staging and
one-shot selection. No physical results yet. Save work, leave AC and
USB attached and let the automatic Help trial finish without input.
After Ubuntu returns check launch.json, changed boot ID, default and
recovery, then run `python3 -I collect.py` in that directory. Confirm
automatic return with the operator. Never rearm on a partial receipt.

```sh
cc -Wall -Wextra -Werror -Ishared/include tools/test_pro121_burst_trace.c -o build/check-burst
build/check-burst >build/check-burst.log
PYTHONPATH=tools python3 -m unittest test_pro121_burst_trace test_pro121_coherent test_pro121_burst test_pro121_presenter test_pro121_band_trace test_pro121_phase
```

#### 2026-12-22 · Native combined-copy return

Release `ee8dc54485373460`, session `0006633caf55b900-00`, Ubuntu boot
`3917ce2d-d210-4129-8952-e654296796da`. The archived exit SHA-256 is
`715141fe2a3db9122baad8930a606127fdbd4a200aa047b25af2507680bfb244`.
Collection verified EFI, menu, recovery, new log files and the sole
existing file change in workspace metadata. GRUB reported device lookup
warnings, next_entry empty. Both SSD engines remained active and the
reservation held. Translation stayed off, Wi-Fi fenced, GPU grants,
mapping writes and retirement zero. No PSR, reset or USB timing changes.

All 128 brackets qualified with no dropped UI messages. Neither the
64 controls nor the 64 copies sampled lines 1090–1156. Median launch
spacing was 10 ms in both sets. Combined copies through ordering took
947–1036 µs, median 957 µs and p95 999 µs. Controls took 4–5 µs.
Combined ready time was 31.5 µs median and 218 µs maximum. A short ready
delay does not imply alignment with the scan.

Replay with `python3 tools/pro121_burst_trace.py ../hardware-macbookpro12-1/burst-ee8dc54485373460/session-0006633caf55b900-00/exit.log`.
Using the longest launch-query start through CPU ordering plus 1 µs
rounding gives 1045 µs. With the prior 500 µs stall allowance, 20 µs
visibility assumption and unchanged line guards, the modeled interval
spans 1090–1645 and 0–156. This covers 713 lines or 7222.94 µs.
26 of 64 combined launches fall inside. This retrospective estimate
reuses its calibration data. Test it frozen on independent moving
content with recomposition and superseding damage before live gating.
The unchanged image did not test visible tearing or targeted dispatch.

#### 2026-12-22 · Automatic moving Help observation

Operator confirmed automatic Ubuntu return for `ee8dc54485373460`.
From `85bc5b15a` with unchanged pins, build `make -j2 pro121-glide`
and test the staged release using `tools/pro121_defer_smoke.py RELEASE --glide`.
Reuse the same scan kernel. Resize Help to 506×376 logical pixels.
Move it horizontally in 32-step runs of 4, 16 and 32 physical pixels
per frame. Recompose the entire 1056×768 envelope, including shadow,
then copy all eight strips. Skip iterations with unrelated pending
damage. Record before composition, at launch and after CPU ordering.
Always draw the move. No timing-based gating, synthetic input, timer
change, PSR change, reset, retirement, VT-d or USB timing changes.
Keep SSD undisturbed and Wi-Fi fenced.

Freeze the prior 1090–1645 and 0–156 line ranges. Report composition
losses and gains, launch hits, deadline overruns, and hypothetical
supersession at the actual observed cadence. Replacing a pending move
is safe in the model only because the fixed envelope covers every
position. No interactive input backlog or panel visibility is measured.

#### Moving Help VM and native handoff

Release `b4b5250bce7dfa2f` from `93ac1428e` has the identical kernel
hash to `ee8dc54485373460`. All 26 host tests passed. Q35 completed
96 moves, refused all 288 line probes, dropped no messages, saved exit
SHA-256 `fa624c94d37d29b01716d6d74d465111b7cb5c4098ad2871bdd671f32cb6451c`,
unmounted and reset. No physical timing evidence yet.

Prepared `../hardware-macbookpro12-1/glide-b4b5250bce7dfa2f` on Ubuntu
boot `3917ce2d-d210-4129-8952-e654296796da`. EFI `8021-69D8`, Ubuntu
loaders, current `67797f99737744c2`, recovery `f9cbab44a38847a8`,
USB `8ADF-57E0` and prior menu verified. GRUB emitted disk lookup
warnings with no one-shot pending. Privileged Terminal launch required.
Leave AC and USB attached and allow Help to move without user input.
On return check launch.json, boot ID and pending entry, then run
`python3 -I collect.py` from that directory and confirm automatic
return separately. Keep any failed receipt and do not rearm.

#### 2026-12-22 · Moving Help native return

Release `b4b5250bce7dfa2f`, session `0006633d96f47d58-00`, Ubuntu
boot `c3273939-5fa5-44af-ac27-57e6805a4119`. Operator confirmed automatic
return and did not watch the motion. Visible tearing is unassessed.
Archived exit SHA-256
`2e850bae7b00c933344d0adc447d5d292de5cb691ece929188820abfba4778e7`.
EFI, menu, recovery and USB verified. Only workspace metadata changed
among existing files. GRUB warned on device lookup with next_entry
empty. SSD reservation held with both engines running, Wi-Fi fenced,
translation off and GPU writes, retirement and grants zero. PSR and
USB timing unchanged.

All 96 automatic moves qualified for analysis. No dropped messages.
Every move was drawn. The following choices are offline predictions
on the recorded cadence, using the frozen 713-line launch interval.

| Physical step | Median composition µs | Median ordered copy µs | Before hits | Lost | Gained | Launch hits | Repeated x |
|---:|---:|---:|---:|---:|---:|---:|---:|
| 4 | 4636.5 | 1013.5 | 20 | 13 | 6 | 13 | 1 |
| 16 | 4615.5 | 1005 | 19 | 13 | 6 | 12 | 3 |
| 32 | 4607 | 1002 | 19 | 13 | 7 | 13 | 7 |

All 38 post-composition hits finished before the modeled deadline,
minimum margin 2551.67 µs. Maximum query through ordering plus rounding
was 1066 µs versus the 1545 µs allowance. Eligible starts were
19.822–30.030 ms apart, median 29.955 ms. Eleven would repeat the
last selected x coordinate due to the short oscillating trajectory.
Equal x does not prove equal pixels. In replay 57 pending moves were
superseded. The last remained pending at logical x=128 after the last
selection at x=144. These results cannot establish panel visibility.

Replay with `python3 tools/pro121_glide.py ../hardware-macbookpro12-1/glide-b4b5250bce7dfa2f/session-0006633d96f47d58-00/exit.log`.
26 host tests passed. Prefer simulating a bounded retry of an immutable
composed image with a fresh phase check, replacement on new damage and
explicit final-position delivery before an attended comparison. Keep
live gating disabled.

#### 2026-12-22 · Bounded retry and final-position replay

Host only from `bba8c5590`. Replay the same 96 qualified Help updates
and their ordered costs. Hold the recorded composition starts fixed.
Freeze a generation for the entire envelope. During movement allow
one retry within 3500 µs of the launch query. This leaves the 1545 µs
budget before the shortest observed 5202 µs gap to the next composition.
A replacement at or before the callback cancels it. Once copying begins,
finish and report any overlap. At explicit release allow two retries
within 20 ms. Compare a fixed 10 ms delay with aiming 250 µs inside
the next opening. The fixed delay is a reference, not an emulation
of the time remaining to the next timer interrupt.

Use the nominal line clock, both ends of the query uncertainty interval
and the frozen 1090–1645 or 0–156 range. Retry samples are virtual.
The simulator assumes a running watchdog at 20 ms and a successful
ordinary redraw if resampling fails. Such a redraw can tear. A stalled
CPU, loss of ownership or permanent upload failure has no delivery
guarantee. The full envelope is represented by generation labels, not
the actual Help pixels. Final-position checks fork at each of the 96
possible stops. Times below start at the post-composition query.

| Delay policy | Extra delay | Active retries recovered | Longest gap µs | Final fits / redraws | Worst final ordering µs |
|---|---:|---:|---:|---:|---:|
| Fixed | 0 | 0 | 30030 | 96 / 0 | 21028 |
| Fixed | 500 µs | 0 | 30030 | 77 / 19 | 21028 |
| Target | 0 | 19 | 20189 | 96 / 0 | 9962 |
| Target | 500 µs | 19 | 20189 | 96 / 0 | 10462 |
| Either | 8000 µs or missing retry sample | 0 | 30030 | 38 / 58 | 21066 |

The target policy with 500 µs added delay delivered the last x=128
after a 6150 µs launch delay. No modeled copy overlapped the next
composition. All 768 final images matched. Test all 1646 starting lines,
replacement races, overruns and each interrupted strip prefix. Failed
repair retains pending damage. All 19 host tests passed. No device,
timer, production, USB, SSD, PSR, GPU, Wi-Fi or VT-d changes.

```sh
python3 tools/pro121_glide_retry.py ../hardware-macbookpro12-1/glide-b4b5250bce7dfa2f/session-0006633d96f47d58-00/exit.log
PYTHONPATH=tools python3 -m unittest test_pro121_glide_retry test_pro121_glide test_pro121_burst_trace test_pro121_coherent test_pro121_burst
```

Before live gating, verify whether an independent callback can actually
reach the target during composition and pending input without changing
USB or production scheduling. A real callback must recheck generation,
ownership and scanline. A stale prediction alone grants nothing.

#### 2026-12-22 · Targeted retry dispatch observation

From `14122c7bf`, main `4ff0f466b`, unchanged component pins. Separate
`make -j2 pro121-dispatch` desktop and existing scan kernel. During
the 96 automatic Help moves, publish the post-composition line to a
joinable worker before copying. On a miss, request the first opening
plus 250 µs via absolute monotonic sleep. Record worker entry even
when the target has passed, sleep count, time and phase at resampling,
and generation on either side. Do not cancel stale measurements or use
them to upload. A refused initial query schedules a 2 ms control only.
The worker never receives a framebuffer address or changes presentation.
Join before logging and on early exit.

Score intended active targets within 3500 µs separately from longer
targets. Exclude stale, early, inconsistent, refused and over-limit
callbacks from usable counts. Longer targets still occur under motion,
so this cannot qualify an actual release drain. All original copies
still run. Delays include their interference and any earlier worker
backlog. No timer reprogramming, policy, PSR, GPU reset, retirement,
VT-d, USB timing, SSD or Wi-Fi changes.

#### Targeted dispatch VM and native handoff

Release `68c73db79a93b2ed` from `151d507b1`, kernel identical to
`b4b5250bce7dfa2f`. All 34 host tests passed. Q35 completed 96 control
callbacks, all hardware queries refused, zero usable grants, worker
joined, no dropped messages, clean unmount and reset. VM exit SHA-256
`06aecc9a4a23b1d689eeca5e11075b569983565431a9ea7be807e78704ddac55`.
Recheck the staged payload via
`python3 tools/pro121_defer_smoke.py 68c73db79a93b2ed --dispatch`.

Prepared `../hardware-macbookpro12-1/dispatch-68c73db79a93b2ed` on
Ubuntu boot `c3273939-5fa5-44af-ac27-57e6805a4119`. Verified EFI
`8021-69D8`, current `67797f99737744c2`, recovery `f9cbab44a38847a8`,
Ubuntu loaders, menu and USB `8ADF-57E0`. GRUB reported disk lookup
warnings with no pending one-shot. Privileged Terminal needed to launch.
Keep AC and USB connected, no interaction during automatic Help motion.
After return check launch.json, changed boot and one-shot consumption,
then `python3 -I collect.py` in the run directory. Confirm automatic
return separately. Do not rearm. Native dispatch accuracy pending.

#### 2026-12-22 · Native targeted dispatch return

Release `68c73db79a93b2ed`, session `0006633dddf1d190-00`, Ubuntu boot
`012b73ab-1a49-499d-9382-d3459318e911`. Exit SHA-256
`5209eef4865f8f08d1fa8ccdbc5535b55984061659eadbbb520d1948aa476200`.
Verified EFI, standard releases, menu, Ubuntu loaders and USB archive.
Only workspace metadata changed among existing files. GRUB emitted
device lookup warnings with next_entry empty. Worker joined, no dropped
records, desktop status zero. Both SSD engines remained running and
the reservation held. Wi-Fi fenced, translation off, no GPU grants,
reset, retirement, mapping writes, PSR or USB timing changes.

All 96 moves were drawn. 56 qualified immediately under the frozen
window with no modeled overruns. No line samples were rejected. The
changed timing distribution precludes attributing the difference from
the prior 38 hits to retries. All 40 callbacks were observation-only.

| Target | Requests | Entered late | Stale | Line hits | Usable | Median target error |
|---|---:|---:|---:|---:|---:|---:|
| Within 3500 µs | 14 | 1 | 13 | 1 | 0 | +11976 µs |
| Longer under motion | 26 | 0 | 26 | 2 | 0 | +8678.5 µs |

For the 13 short requests that slept, median time remaining on worker
entry was 2284 µs. Median entry to resample took 14265 µs, including
sleep setup and scheduling. Every sleeping callback was stale. The
one current callback (move index 24) entered at 5607 µs and sampled
at 5609 µs, beyond the 3500 µs limit. No release drain was tested.

[SrvrOS clock_nanosleep](../../userspace/lib/src/posix_time.c#L196)
converts an absolute deadline into a relative interval. For a positive
interval under 10 ms, [nanosleep](../../userspace/lib/src/posix_time.c#L105)
rounds up to one tick and adds another for the partial tick. This
explains the scale of the miss. The trace cannot separate timer expiry
from subsequent scheduling latency. Keep live gating disabled. Prefer
testing a separate high-resolution deadline in a VM while retaining
the 100 Hz tick and existing POSIX semantics. Include expiration,
ready and actual dispatch timestamps.

Replay using `python3 tools/pro121_dispatch.py ../hardware-macbookpro12-1/dispatch-68c73db79a93b2ed/session-0006633dddf1d190-00/exit.log`.
The report now separates worker entry from time to resample. All
34 host tests passed.

#### 2026-12-22 · Independent high-resolution deadlines in Q35

From `9731bd5cf`, main `7b5c3f260`, unchanged SrvrUI `4c05fc09c`,
SrvrApps `0f24b0aac`, SrvrPorts `d1868d112`. The
[VM kernel](../../kernel/diagnostics/pro121_deadline_vm.c) links only
into a dedicated one-vCPU KVM image. Early link wrappers initialize
the ordinary calibrated 100 Hz LAPIC and count its normal tick path.
The guest exits before device startup. Production kernel, scheduler,
POSIX sleeps and USB code are unchanged. No host boot, device passthrough,
physical timer programming, PSR, GPU reset, retirement, VT-d, SSD or
Wi-Fi changes. Guest timing under USB traffic remains untested.

Use Q35's dedicated 64-bit HPET comparator 0 with legacy replacement
off, GSI 16 and vector 43. The [register reference](https://github.com/torvalds/linux/blob/master/arch/x86/include/asm/hpet.h)
and [emulated device](https://github.com/qemu/qemu/blob/master/hw/timer/hpet.c)
describe this guest interface. The fixed guest address and spare
interrupt route convey no permission to use them on a physical Mac.
The single-owner prototype accepts one absolute ACPI PM deadline at
a time, with 100–20000 µs remaining and interrupts masked. Enforce
generation checks and no reuse before completion is consumed. Record
ISR entry, completion of scheduler wake and actual thread return.
An idle worker or competing kernel task runs during the blocked wait.
The load task yields after 200 µs slices.

Test expired and excessive requests, double arms, wrong-generation
cancellation, an injected early callback and a masked edge. The
independent tick releases the timed-out waiter after two ticks.
Then cancel its generation and verify subsequent deliveries. Restore
the comparator, counter, configuration and masked route, remove the
handler, unmap the guest page and observe another three ticks. A
second guest with HPET disabled must refuse. No native admission.

```sh
make -s -j2 vm-pro121-deadline
PYTHONPATH=tools python3 -m unittest test_pro121_deadline_result test_pro121_deadline test_pro121_dispatch test_pro121_glide_retry test_pro121_glide
python3 tools/pro121_deadline_result.py build/pro121-deadline/on.result
```

20 host tests passed. Three complete on/off runs archived under
`../hardware-macbookpro12-1/deadline-vm-9731bd5cf`. Mean tick intervals
were 9992.25, 9995.55 and 9998.43 µs. Each workload per run includes
24 deadlines at 1–3.5 ms and the 13 positive remaining delays from
native release `68c73db79a93b2ed`. Exclude the already-late request.

| Guest workload | Same tick start and return | Median IRQ lateness | Median wake completion lateness | Median / max thread lateness | Projected within 3500 µs |
|---|---:|---:|---:|---:|---:|
| Idle | 79/111 | 261 µs | 429 µs | 535 / 3209 µs | 3/39 |
| Competing task | 80/111 | 195 µs | 374 µs | 493 / 4230 µs | 2/39 |

All 222 requests completed. The last column adds guest thread lateness
to the original native target offset. It excludes the subsequent scanline
query, so these are optimistic projections. Timing includes guest clock
reads, emulation and host scheduling. Keep live gating disabled. Compare
earlier wake targets with a mandatory fresh phase and generation check
before considering a desktop worker integration.

#### 2026-12-22 · Earlier deadline and mandatory phase revalidation

VM only from `e81524b32`, main `7b5c3f260`, same component pins.
Reused the 13 sleeping short requests from `68c73db79a93b2ed`. Checked
origin lines, query widths, worker entry delays and next composition
times against the native exit log. The already-late request is excluded.
The guest rotates five leads within each case and reverses their order
under load. Each timer expiry wakes a kernel waiter. After resumption,
with interrupts enabled, the guest takes a fresh PM time bracket and
models the range of possible scanlines from the recorded origin. There
is no physical panel reading in this test.

Require the entire range inside the next opening, completion by 3500 µs,
a bracket of at most 50 µs and the same modeled generation on both
sides. The next recorded composition invalidates the generation.
Reject a straddled boundary, stale generation, overly wide bracket or
late return even if the predicted target was eligible. Check the flags
independently in Python. No display writes or worker integration.

| Wake lead | Idle fits / 52 | Loaded fits / 52 | Loaded phase refusals / 52 |
|---:|---:|---:|---:|
| 0 µs | 7 | 1 | 0 |
| 200 µs | 11 | 10 | 0 |
| 400 µs | 19 | 26 | 0 |
| 600 µs | 19 | 23 | 10 |
| 800 µs | 23 | 15 | 21 |

Four runs delivered 520 timer samples. The 400 µs lead qualified
24/39 loaded attempts across the first three runs and only 2/13 in
the separate confirmation run. All 11 remaining loaded attempts in
that run were late. The result varies with guest latency. Do not
promote a fixed offset to the desktop. Next compare a bounded second
observation for early wakes with dropping late or superseded requests.
Do not spin or commit using a prediction alone.

Tick intervals averaged 9.976–9.996 ms per run. Timeout recovery,
restoration, missing HPET refusal and the original VM regression
passed. 22 host tests passed. Production timing, USB, PSR, GPU reset,
retirement, VT-d, SSD and Wi-Fi paths remain unchanged. No native boot.

```sh
make -s -j2 vm-pro121-early
make -s -j2 vm-pro121-deadline
PYTHONPATH=tools python3 -m unittest test_pro121_early_result test_pro121_deadline_result test_pro121_deadline test_pro121_dispatch test_pro121_glide_retry test_pro121_glide
python3 tools/pro121_early_result.py ../hardware-macbookpro12-1/early-vm-e81524b32/early-*.result
```

#### 2026-12-22 · One bounded follow-up after early wake

From `11c89c186`, main `ba5945d0f`, unchanged component pins. A
separate Q35 target retains the original 13 short requests per lead
and workload. Every first and second observation brackets a fresh
guest PM time and models all possible scanlines from the original
Pro timing. The guest has no physical scanout access.

A first check failing **only** for an early phase gets at most one
more observation. Keep the 3500 µs absolute limit, original image
identity and replacement time. If over 300 µs remain until the
conservative opening, arm a different HPET generation. Otherwise
yield once. Never spin. Reject an expired request before rearming.
After resumption, repeat the phase, bracket, original deadline and
generation checks, even on a successful timer interrupt. Inject
replacement before and during a bracket and a late finish. Independently
verify both records and the timer generation sequence on the host.

Six completed paired runs gave 780 first observations and 120 follow-ups.
Each cell shows first fits → fits including the second check, out of 78.
These are the same attempts within each cell. No upload was performed.

| Lead µs | Idle | Competing kernel task |
|---:|---:|---:|
| 0 | 8 → 8 | 5 → 5 |
| 200 | 15 → 15 | 26 → 26 |
| 400 | 35 → 35 | 54 → 54 |
| 600 | 45 → 49 | 39 → 63 |
| 800 | 24 → 38 | 18 → 61 |

Idle recovered 18/44, leaving 26 still early. Under load 67/76
recovered. Six were late and three remained outside the phase window.
Only three follow-ups used HPET rearming. The rest yielded. All
16 stale first observations were rejected. No natural replacement
occurred during a second observation. The forced replacement checks
cover that case. At 600 µs under load, individual runs ranged from
8/13 to 13/13. Keep desktop integration disabled.

The third VM attempt stopped at the initial arm or stale cancellation
assertion before emitting a complete receipt. Its exact cause remains
unknown. Preserve `second-3.refused` and exclude it from timing totals.
Split that assertion and log arm timing on failure. All four subsequent
runs passed with the same checks. Their loaded 600 µs result was 24 →
40 out of 52. Mean tick intervals across completed runs were 9.990–
9.994 ms. Missing HPET refusal, masked-edge timeout, restoration,
both prior VM profiles and 26 host tests passed.

```sh
make -s -j2 vm-pro121-second
make -s -j2 vm-pro121-early
make -s -j2 vm-pro121-deadline
PYTHONPATH=tools python3 -m unittest test_pro121_second_result test_pro121_early_result test_pro121_deadline_result test_pro121_deadline test_pro121_dispatch test_pro121_glide_retry test_pro121_glide
python3 tools/pro121_second_result.py ../hardware-macbookpro12-1/second-vm-11c89c186/second-*.result
```

Next isolate missed arm and cancellation behavior under injected
delays before desktop integration. Production tick, USB timing, PSR,
GPU reset and retirement, VT-d, SSD and Wi-Fi paths are unchanged.
No native trial or physical device access.

#### 2026-12-22 · Timer arm and cancellation recovery in Q35

The guest can lose time between reading the PM clock and reading the
HPET counter. A relative comparator can still be in the future after
the absolute deadline has expired. Check both clocks before enabling
the source and again after enable readback. Verify disable readback
on cancellation and failure. Keep issued generations consumed even
when the caller receives no token. Arm refusal receipts include elapsed
time, epoch and the arm status (8 means comparator missed, 9 means
absolute PM deadline expired with comparator still ahead at its check).

The one-vCPU fixture injects a 2.5 ms delay at entry, after reading
each clock, after comparator programming and after enabling the source
for a 1.5 ms request. Also suppress enable, cancel early and cancel
with an interrupt pending. For the two pending cases, allow up to
3 ms extra for the local APIC pending bit before disarming. Require
the bit to survive disarm. Keep interrupts masked until a fresh 4 ms
request owns the slot. Require one ignored edge for each pending
case, zero for the others, and a replacement
IRQ at or after its own deadline. Reject stale and duplicate cancellation
and overwriting an unconsumed completion. Then run all 74 ordinary
deliveries with the original checks, including cooperative load.

Local evidence is in `../hardware-macbookpro12-1/recovery-vm-6b7b3b676/`.
The initial fixed-delay probe failed a pending-bit assertion once and
passed once. It did not identify the failing case. Exclude both from
the revised test. In the revised runs, one injection failed the expected
status or generation assertion. Added case and status logging for any
repeat. Retain incomplete runs separately. Ordinary 1 ms arms also
failed outside the injected cases, including a comparator miss after
1247 µs and an absolute deadline rejection after 1207 µs. The earlier
combined assertion failure remains unattributed.

Three of seven revised recovery runs completed, including both final
runs. Four stopped (one injection mismatch above and three subsequent
ordinary arm failures). Across completed runs, 24 replacements completed
at or after their own deadlines, six pending edges were ignored and
222 ordinary deliveries passed. Mean periodic tick intervals were
9.976–9.995 ms. The baseline deadline profile passed on its third run
after two arm failures. Earlier wake and second-check profiles passed.
All completed profiles verified restoration and absent HPET refusal.
All 28 host tests passed.

```sh
make -s -j2 vm-pro121-recovery
PYTHONPATH=tools python3 -m unittest test_pro121_recovery_result test_pro121_second_result test_pro121_early_result test_pro121_deadline_result test_pro121_deadline test_pro121_dispatch test_pro121_glide_retry test_pro121_glide
python3 tools/pro121_recovery_result.py ../hardware-macbookpro12-1/recovery-vm-6b7b3b676/7.result
```

Keep desktop integration disabled. Next exercise dropping a missed
arm and continuing with a fresh image under load in the VM, including
a stale edge delivered after the replacement deadline. The current
pending-edge cases require delivery before that deadline. Production
100 Hz tick and USB timing unchanged. No physical trial, PSR changes,
GPU reset or retirement, VT-d activation, SSD operations or Wi-Fi access.

#### 2026-12-22 · Dropping missed images and rejecting late old interrupts

Added `vm-pro121-frame-stream` for a disposable one-vCPU Q35 guest.
Each pass uses 65 synthetic images idle and 65 with the competing
kernel task. Assign image IDs independently of timer tokens. A late
arm drops that image. Never extend its budget or retry its pixels.
Keep unsupported configurations and unexpected state fatal. A fresh
image still needs the original phase, generation and 3500 µs checks.
This profile uses one observation per wake. No desktop or upload.

In each half, delay entry, delay after programming, delay after enable
and cancel with an interrupt pending. For the last two, confirm the
old vector in the LAPIC and mask the guest HPET route at the IOAPIC.
Arm the replacement and hold interrupts through at least 50 or 1200 µs
past its deadline. Only the old interrupt can arrive. A vector already
pending at replacement entry makes that generation ambiguous. Wake
the waiter with a separate discard result, never a success. Record
the hypothetical phase and verify the next image can use a fresh
token. This tests a visible pending bit. It cannot exclude an edge
still in transit at the time of that check.

Three final runs passed. Local receipts are `3.result` through
`5.result` under `../hardware-macbookpro12-1/frame-stream-vm-f4eae2fcc/`.
Exclude two preliminary passes that only rejected at the image check.

| Across three runs | Idle | Competing task |
|---|---:|---:|
| Images | 195 | 195 |
| Injected misses and cancellations | 12 | 12 |
| Other arm misses | 2 | 16 |
| Wakes including discards | 181 | 167 |
| Old interrupts discarded | 6 | 6 |
| Eligible images | 50 | 50 |
| Eligible after the last forced discard | 23 | 18 |

All 12 old interrupts arrived 111–5433 µs after replacement deadlines.
Two would have passed the phase and timing checks alone. Run 4 had
16 unforced comparator misses and two expired requests. The stream
continued with fresh images under load. The final two images missed
so no subsequent recovery is claimed for them. Mean periodic tick
intervals were 9.989–10.024 ms. All three guests restored the timer
and routing and the paired guests refused absent HPET. Thirty host
tests and the bounded second-check regression passed. The strict
recovery regression stopped at ordinary sample 55 after a 1 ms arm
took 1615 µs and failed the PM deadline check.
Its unchanged repeat passed all eight cases and 74 ordinary deliveries.

```sh
make -s -j2 vm-pro121-frame-stream
python3 tools/pro121_frame_stream_result.py build/pro121-frame-stream/on.result
PYTHONPATH=tools python3 -m unittest test_pro121_frame_stream_result test_pro121_recovery_result test_pro121_second_result test_pro121_early_result test_pro121_deadline_result test_pro121_deadline test_pro121_dispatch test_pro121_glide_retry test_pro121_glide
```

Next test late in-flight edges and overlapping delivery from both
generations before integrating the desktop worker. Production 100 Hz
tick and USB timing unchanged. No physical trial, PSR changes, GPU
reset or retirement, VT-d activation, SSD operations or Wi-Fi access.

#### 2026-12-22 · Interrupts in transit and overlapping HPET delivery

The single-vCPU Q35 transit profile uses KVM with a QEMU IOAPIC and
a kernel LAPIC. Record HPET comparator writes and rising edges at
IOAPIC inputs 16 and 17. Both routes target vector 43. Match the
comparator values, enable and disable order and input pulses against
the guest receipt. Check LAPIC in-service and pending bits, callback
times, post-EOI counts and generation ownership. Reject an unmatched
trace, missing interrupt or unexpected order. The trace format was
tested with QEMU 10.2.1.

Each run exercises six cases idle and again with a competing task.

| Case | Controlled condition | Observed callbacks before clean request |
|---|---|---:|
| In service | Cancel A inside its IRQ before expiry processing. B becomes pending while A remains in service | 2 |
| Early | Delayed A arrives before B is due | 2 |
| Late only | B input masked. Delayed A arrives after B is due | 1 |
| Old first | Both inputs pulse with interrupts held, A then B | 1 |
| New first | Both inputs pulse with interrupts held, B then A | 1 |
| Tail | B disarmed before delayed A arrives | 2 |

The in-service case uses the same virtual comparator for both requests.
For the other five cases, mask A at input 16, let it expire, then
program comparator 1 on input 17 before cancelling A. It replays one
delayed pulse. Require the LAPIC vector to look idle at cancellation
and after rearming B. This models a delivery still in transit. It
does not measure a physical controller's propagation delay.

Cancellation marks the shared vector ambiguous even when its pending
bit is clear. Expiry can publish a discard for B, never a successful
completion. Keep that result until the expected callbacks and EOIs
have drained. Recheck the count after every scheduler wake with the
original five-tick timeout. The test clears the restriction only at a
controlled boundary with both sources disabled, known pulse counts
and a clear LAPIC. Verify a clean timer afterwards and restore both
comparators and routes. A native driver cannot assume these test
conditions or use an empty pending bit as proof of safe reuse.

Local evidence is under `../hardware-macbookpro12-1/transit-vm-f5467e7ba/`.
Keep each result and matching trace together. After setup probes, the
first three numbered attempts failed the intended pending, callback
count or rearm checks. Separate the two-callback targets by 6000 µs
and the held targets by 2200 µs. Allow the tick to run during the
masked old expiry and bound the wait for pending status. Keep strict
ordering checks. Of five revised attempts, runs 5, 6 and 8 passed.
Run 4 failed the old arm check before enable. Added explicit arm
refusal details. Run 7 reached guest restoration but the host trace
lacked an old input pulse before cancellation. Exclude both.

The three complete runs discarded all 36 ambiguous replacements and
delivered all 36 clean controls. Twelve pairs of pulses produced one
callback per pair. Six in-service cancellations showed simultaneous
ISR and IRR bits. In total 90 callbacks matched 90 EOIs including
the clean controls. Mean tick intervals ranged from 9.986 to 9.996 ms.
Absent HPET refusal, frame-stream regression and 33 host tests passed.

```sh
make -s -j2 vm-pro121-transit
python3 tools/pro121_transit_result.py build/pro121-transit/on.result
make -s -j2 vm-pro121-frame-stream
PYTHONPATH=tools python3 -m unittest test_pro121_transit_result test_pro121_frame_stream_result test_pro121_recovery_result test_pro121_second_result test_pro121_early_result test_pro121_deadline_result test_pro121_deadline test_pro121_dispatch test_pro121_glide_retry test_pro121_glide
```

Keep desktop integration disabled. Next test distinct delivery vectors
with delayed old edges and bounded refusal when no clean vector remains.
No changes to the production 100 Hz tick, scheduling or USB timing.
No native trial or device passthrough. PSR unchanged, GPU reset and
retirement and VT-d activation blocked, SSD undisturbed and Wi-Fi fenced.

#### 2026-12-22 · Distinct timer vectors and desktop observation candidate

From `7f57362da`, main `ba5945d0f`, unchanged SrvrUI `4c05fc09c`,
SrvrApps `0f24b0aac` and SrvrPorts `d1868d112`. No production changes.
The Q35 vectors profile repeats the six transit cases idle and loaded
using vector 43 for the old source and 42 for its replacement.
Bind each arm to the selected route, retire that vector on cancellation
and check the mask before issuing another generation. Only the matching
handler may complete B. The controlled test resets after the expected
edges and EOIs. It provides no native vector reuse guarantee.

See `../hardware-macbookpro12-1/vectors-vm-7f57362da/`. The initial
probe and runs 1–3 missed the intended arm or ordering window. Prepare
the replacement route while masked before starting the delayed pulse.
Run 4 passed, 5–6 missed the in-service arm. Separate that target from
route programming with an 8 ms total in-service bound and verify the
selected route before programming. Runs 7 and 9 passed, 8 refused a
late arm. Shared-vector regression attempts missed an arm and failed
to start the competing worker after a single yield. Allow up to ten
startup yields and still require measured load. Both final paired
profiles passed including missing HPET refusal and restoration.

Final vectors run `vectors-1` recorded 34 callbacks and EOIs. Both
pending vectors remained distinct in either input order. Ten of ten
unmasked replacements completed. Both masked replacements timed out
despite the old callbacks. With both vectors retired, six further arms
refused without changing comparator or epoch. All 12 clean controls
completed. Mean tick interval 9992.42 µs.

The previous physical timer audit in
`timer121-1760ac0a1e8aad7f/timer-audit/` records Ubuntu disabling HPET
for PC10, missing ACPI resources and a single CPU0 local timer already
used for the 100 Hz tick. Keep the HPET and routing work VM-only.
The next native question is whether a short retry can be observed
under real composition using ordinary scheduler yields. The separate
`pro121-coop` desktop retains every original upload, the real Help
trajectory, 3500 µs active deadline and the previous scan kernel.
Observe only misses targeting that interval. Aim 600 µs early, allow
one follow-up toward the original target, cap the combined work at
32 yields and check generation around each observation. A refused
launch uses a worker-relative 2 ms control, never a grant. The worker
has no framebuffer and joins before reporting. No live gating.

No changes to PSR, GPU reset or retirement, VT-d, USB timing,
SSD handling or Wi-Fi fencing. No boot media or host boot changes.

#### 2026-12-22 · Cooperative observation VM and local trial handoff

Source `c049ee9c5`, release `69f0bebd3243a02c`. Matched submodules
as above. The kernel SHA-256 is identical to the original timed-sleep
dispatch trial. The native candidate contains neither VM timer fixture.
The data path remains observation-only. A new scene, late entry,
refused probe or elapsed budget can eliminate the observation.
A skipped read is encoded as line −2 and hardware refusal as −1.
The yield count is bounded. A single yield may still return late.

```sh
make -s -j2 vm-pro121-vectors
make -s -j2 vm-pro121-transit
make -s -j2 pro121-coop
python3 tools/pro121_coop_stage.py
python3 tools/pro121_defer_smoke.py 69f0bebd3243a02c --coop
PYTHONPATH=tools python3 -m unittest test_pro121_coop test_pro121_vectors_result test_pro121_transit_result test_pro121_frame_stream_result test_pro121_recovery_result test_pro121_second_result test_pro121_early_result test_pro121_deadline_result test_pro121_deadline test_pro121_dispatch test_pro121_glide_retry test_pro121_glide test_pro121_burst_trace test_pro121_coherent test_pro121_burst
```

52 host tests passed. The staged Q35 desktop completed 96 control
requests with 54 follow-ups and zero fits. Ten became stale and 32
ran late. The worker joined, USB unmounted and the guest reset.
Exit SHA-256 `0783407a6e716a90f32c618ff0776ea605f7524b9a3f781cfe43208ce7b78550`.
Control timing does not predict the panel phase.

Prepared local `../hardware-macbookpro12-1/coop-69f0bebd3243a02c/`
on Ubuntu boot `012b73ab-1a49-499d-9382-d3459318e911`. Read-only
validation matched the staged files, desktop VM evidence, Ubuntu
loaders, current `67797f99737744c2`, recovery `f9cbab44a38847a8`,
EFI `8021-69D8`, existing menu and workspace `8ADF-57E0`. GRUB
emitted device lookup warnings with no one-shot pending. No installation,
menu update or reboot. A physical trial is needed to measure actual
worker entry, wake latency and fresh eligible lines during Help motion.
Leave AC and USB connected during any approved run. After a launch,
verify `launch.json`, changed boot and consumed one-shot, run
`python3 -I collect.py` in that directory and confirm automatic return.
Do not rearm an existing attempt.

#### 2026-12-22 · Cooperative worker return and bounded wait replay

The operator confirmed automatic Ubuntu return from `69f0bebd3243a02c`.
Boot `6cdb716d-27c1-4a97-9213-9d7f31f97d81`, one-shot consumed,
menu, loaders and recovery intact. Collection from workspace `8ADF-57E0`
matched existing data except the expected metadata change. Session
`0006633ec7d59cf5-00` exit SHA-256
`3d90331a7fa18611e3dc8efde57cc63b63277303ff7f2ce5878111ba395608c1`.
Normal desktop exit, 100 Hz tick, SSD engines held with no active
command, Wi-Fi fenced, translation off and no GPU writes or retirement.

96 original Help updates completed, 38 modeled immediate fits, maximum
query to ordering 1061 µs. All 19 short retries were current and valid.
Workers entered 1036–1053 µs after launch with 789–1382 µs to target.
All spent 32 yields in 129–132 µs and sampled 659–1251 µs early on
lines 991–1049. None reached line 1090 or had a follow-up left.
This measures the observation schedule only.

Keep the same kernel and original draws. Stop requesting yields after
1500 µs from worker entry or 384 yields total across both checks.
Record the last pre-yield timestamp at each check. A yield can return
late. Reject stale observations and retain the absolute 3500 µs limit.
Keep the original parser for previous evidence.

```sh
python3 tools/pro121_coop_replay.py ../hardware-macbookpro12-1/coop-69f0bebd3243a02c/session-*/exit.log
```

Holding worker entry and query durations fixed, the C worker with a
nominal scan model scored 19/19 at 4 µs per yield (196–344 yields),
5/19 at 2 µs, zero with frozen time and all late at 3000 µs.
53 host tests passed with the suite above. Neither simulation nor
successful scheduling demonstrates that tearing has been eliminated.

#### 2026-12-22 · Timed cooperative observation VM and handoff

Source `ab26120bb`, release `683cfd68868b1866`, same pinned components
and scan kernel as the prior run. Desktop archive SHA-256
`4d5e46eaaa9c0ca34075ad03f99607696644ef7f356b3ee6d4374e378a4112eb`.

```sh
make -s -j2 pro121-coop
python3 tools/pro121_coop_stage.py
python3 tools/pro121_defer_smoke.py 683cfd68868b1866 --coop
```

Q35 completed 96 refused-probe controls, four follow-ups, 11 stale,
37 late and zero fits. No yield was requested beyond the observed
cutoff. The last check started up to 22296 µs after entry, so the
cutoff cannot bound time descheduled. Worker joined, log saved,
virtual USB cleanly unmounted and guest automatically reset.
VM exit SHA-256
`f735de6493bd676db31c5475e1d0f6330a446fe98f6e05b525aab92bce26a09b`.

Local handoff `../hardware-macbookpro12-1/timed-683cfd68868b1866/`
is bound to the Ubuntu boot above. Read-only `python3 -I launch.py`
passed stage, VM evidence, recovery, desktop and USB checks. GRUB
reported device lookup warnings, with `next_entry=` independently
verified empty. No boot files changed or one-shot armed. Keep AC and
workspace attached. The next hardware trial measures eligibility and
late returns on the real panel. All draws remain unconditional. No
change to PSR, GPU reset or retirement, VT-d, SSD handling, Wi-Fi
fencing, the 100 Hz tick or USB timing. After the trial confirm the
automatic return and collect once with `python3 -I collect.py` from
the handoff directory. Do not rearm a prior attempt.

#### 2026-12-22 · Timed cooperative return and phase coverage

Automatic return confirmed for `683cfd68868b1866`, boot
`8f2c92d6-bccf-4f1a-948c-247ebac65b3c`. Collected workspace
`8ADF-57E0` session `0006633efa14d687-00`, exit SHA-256
`37b67980b8cec437330fb2fd7fac4ccca48ce03160f556555c24a19b895bc1bd`.
Only metadata changed among previous files. Recovery, EFI and Ubuntu
loaders verified. GRUB device lookup warnings persisted, with an empty
one-shot. Normal automatic exit and cleanup, 100 Hz tick, SSD engines
held with no active commands, Wi-Fi fenced, no GPU writes, retirement,
ownership grant or translation activation.

All 96 moves completed. 39 immediate modeled fits, 13 per speed, no
rejected triples, late or over-budget copies. Maximum query to order
1061 µs. The 19 short retry requests all matched on the first read,
lines 1114–1177. Worker entry took 1038–1056 µs from query. The sample
started 2–3 µs later, from 8 µs early to 633 µs after target. All were
current and within deadline. Zero yields or follow-ups. The launch lines
were 1011–1073 and the unconditional original copy was already complete.
This does not validate waiting on an early entry or visible tear removal.

From `bc8f4086a`, main `3f191f990`, unchanged pins. Change only the
cooperative diagnostic and evidence tooling. Preserve the first 16 moves
and vary workload start before composition for the remaining 80. Eight
fixed offsets from 0 to 2800 µs are independent of line readings. Stop
requesting extra yields at each offset or 768 attempts. Retain actual
times and counts separately from the 384-yield worker. Keep all original
copies, eligibility, generation and deadline checks. No production or
kernel changes. Keep PSR unchanged, GPU reset, retirement and VT-d
blocked, USB timing unchanged, SSD undisturbed and Wi-Fi fenced.

```sh
for dir in ../hardware-macbookpro12-1/{coop-69f0bebd3243a02c,timed-683cfd68868b1866}
do
    python3 tools/pro121_stagger_replay.py "$dir"/session-*/exit.log
done
```

Replay rotated each native trace through 1646 starting lines. Holding
other timings fixed, 1062 and 1059 starting lines respectively had no
opportunity with 789–1382 µs remaining across the measured worker
entry range. With the offsets each trace had 1–8 opportunities per
starting line, median three. This estimates coverage only. Scheduling
and the actual phase can change. 54 host tests passed, including
overshoot, frozen and reversing clocks and corrupted receipts.

#### 2026-12-22 · Staggered Help observation VM and handoff

Source `ba0e35a6a`, release `62f6c9c6d689dbc4`. Identical scan kernel.
Desktop archive SHA-256
`e332b40207391870509784a1dcf45f73dc6ef4b301285a69ff6a42a81323d30d`.

```sh
make -s -j2 pro121-coop
python3 tools/pro121_coop_stage.py
python3 tools/pro121_defer_smoke.py 62f6c9c6d689dbc4 --coop
```

Exact-stage Q35 passed with 26 unshifted and 70 shifted moves.
Pre-compose delay overshoot was 1–422 µs, median 25 µs and no
attempt cap reached. All 96 refused-probe controls remained ineligible,
including 10 second checks. 12 stale and 17 late requests. Logs saved,
virtual USB unmounted and automatic reset confirmed. VM exit SHA-256
`7112a7aa0779df0d439628f17ad9931676196b5c39ec1771701a65fe66953b94`.

Prepared `../hardware-macbookpro12-1/stagger-62f6c9c6d689dbc4/` on
the Ubuntu boot above. Unprivileged `python3 -I launch.py` verified
stage, VM proof, desktop, recovery and USB. GRUB lookup warnings,
empty next_entry independently checked. No installation, boot changes
or reboot. Leave AC and workspace attached. After the physical trial,
confirm automatic return, run `python3 -I collect.py` there, compare
waited fits, fits beyond 32 yields and second checks separately from
immediate hits. Do not reuse an existing attempt. Observation only.

#### 2026-12-22 · Staggered native return and pre-copy handoff observation

Automatic Ubuntu return confirmed from `62f6c9c6d689dbc4`, boot
`bb658502-b47d-463f-8f32-3b5043461b42`. Collected USB `8ADF-57E0`
session `0006633f197e764f-00`, exit SHA-256
`da39e85da46a9db9102b2b9b6ef49fd526b5f9c308c15e50427977d69ebb6659`.
One-shot empty despite GRUB lookup warnings. Recovery and EFI matched,
only metadata changed among existing workspace files. The desktop
returned and saved normally. Calibrated 100 Hz tick, SSD engines held
with no active command, Wi-Fi fenced, translation off, GPU writes,
retirement and grant zero.

All 96 moves ran. The 70 offsets overshot by 0–4 µs. 43 immediate
modeled fits, no rejected triples or over-budget copies. The longest
query to ordering took 1067 µs. The 18 short observations split as follows.

| Outcome | Count |
|---|---:|
| Immediate worker hit without yielding | 4 |
| Second read eligible after more than 32 total yields | 11 |
| Superseded by a new generation before the first read | 2 |
| Still early after the time cap | 1 |

No deadline misses or yield-count exhaustion. Move 19 reached line
1053 after 375 yields. Moves 39 and 79 skipped reads on replacement.
For the 15 fits, subtract the last sample end and 1545 µs from the next
recorded stagger begin. Remaining time ranges from 371 to 1579 µs.
The next generation can be published before that timestamp. These
are estimates, never an ownership check. All original copies were
already issued, so this trial cannot show successful retry delivery.

From `7ba2d9499`, same component pins and scan kernel. In the cooperative
diagnostic alone, publish an immutable post-compose query to the worker.
Record completion generation with release and acquire operations. The
UI takes a fresh sample before the unconditional eight-strip copy. The
worker never sees the canvas. There is no wait for completion and no
decision based on the reply or line values. Use fixed pre-copy offsets
of zero for the first 16 moves, then up to 1600 µs with the sum of
both requested offsets capped at 3200 µs. Each delay has its own 768
attempt cap and may overrun on descheduling. The original worker
limits remain. In this profile the glide compose interval includes
the pre-copy offset. Use the handoff request for composition alone.

Require a matching generation already observed by the UI, eligible
worker and fresh samples, consistent brackets, fresh check completed
within 3500 µs and actual query to ordering within 1545 µs. Report
refusals and misses without granting live presentation. 55 host tests
passed including malformed generations, timing, late copies and
inconsistent scanlines. No production scheduling, 100 Hz tick or USB
timing changes. Keep PSR unchanged, GPU reset, retirement and VT-d
blocked, SSD undisturbed and Wi-Fi fenced.

#### 2026-12-22 · Pre-copy handoff VM and local trial handoff

Source `f8344c0ac`, release `2e9cb377ccf041ac`, unchanged kernel and
pins. Desktop archive SHA-256
`6c1e8aa177f72a2a9c36bc70e4eeb62f06a23ab3b662504b93500a0fe1c6f71d`.

```sh
make -s -j2 pro121-coop
python3 tools/pro121_coop_stage.py
python3 tools/pro121_defer_smoke.py 2e9cb377ccf041ac --coop
```

Exact-stage Q35 saved all 96 handoff records. The UI observed 31
same-generation replies before querying again. All probes refused,
with zero worker hits or confirmed copies. One stale and 49 late
worker observations. Fixed pre-copy delays overshot by 14–509 µs.
The virtual USB unmounted cleanly and the guest reset automatically.
VM exit SHA-256
`2e16f4559274ac5205f6c21edc70ee4fdd0e760dcf7ffc00b8490c2da1557b04`.

Prepared `../hardware-macbookpro12-1/handoff-2e9cb377ccf041ac/`
on the Ubuntu boot above. Replayed the VM log and verified all stage
and evidence hashes. Unprivileged `python3 -I launch.py` passed.
GRUB reported device lookup warnings. Direct verification found
`next_entry=` empty. No installation, menu change or one-shot armed.
Leave AC and workspace attached. After the hardware trial confirm
automatic return and run `python3 -I collect.py` in the new directory.
Compare worker fits, same-generation replies available to the desktop
and fresh confirmations. Do not rearm the old trial or infer visible
tear removal from timing alone.

#### 2026-12-22 · Pre-copy handoff native return and selective wait replay

Automatic Ubuntu return confirmed for `2e9cb377ccf041ac` on boot
`5693739a-795d-4a0c-be07-794416d5b417`. USB `8ADF-57E0` session
`0006633f35fc2f0c-00`, exit SHA-256
`bd4e1004e6a8b70ff6df3c5ed8476e160300c3df14f9d1f7a93abd80c4f48490`.
Only metadata changed among existing files. GRUB lookup warnings with
empty next_entry. Recovery, menu and EFI matched. Clean desktop exit,
calibrated 100 Hz tick, SSD engines held without active commands,
Wi-Fi fenced, translation off and GPU writes, retirement and grant zero.

96 moves, 19 short requests. Worker entry was 1055–1065 µs after query
on the three no-delay requests, 23–26 µs on the other 16. Twelve
worker hits, no stale or late samples. Ten replies reached the UI in
time. Eight were usable, all eight confirmed by the fresh read and
actual ordered copy. Four other worker hits came after the fresh check.
No rejected triples or over-budget copies. Maximum fresh query to order
1047 µs. Both initial and fresh readings had 41 eligible frames. The
80 fixed gaps cost 104000 µs requested and gained eight opportunities
while losing eight. The last move was ineligible but was drawn in full
as required. Equal x coordinates do not prove final image delivery.

From `1e4a5e908`, main `3f191f990`, unchanged pins. For the automatic
diagnostic alone, request a wait only on a qualified short miss. Aim
250 µs inside the opening plus up to 80 µs for worker publication.
Count elapsed time since the request against a 1600 µs cap and keep
the sum with the pre-compose target within 3200 µs. Skip extra waits
on invalid, already eligible, expired and distant requests. Always
sample again and draw all eight strips regardless of a reply or line
value. A single yield can still overrun. No production scheduling,
100 Hz tick, USB timing or kernel changes. Keep PSR unchanged, GPU
reset, retirement and VT-d blocked, SSD undisturbed and Wi-Fi fenced.

```sh
python3 tools/pro121_select_replay.py ../hardware-macbookpro12-1/handoff-2e9cb377ccf041ac/session-*/exit.log
```

Holding the original composition times and query overhead fixed,
11 waits requested 11443 µs. Nominal whole-bracket replay projected
51 eligible copies, gaining 11 and excluding one ambiguous boundary
case. Adding up to 1500 µs to each wait retained that score in the
tested cases. At 3500 µs extra, all 11 were late and overlapped the
next recorded move. Predictions cannot establish actual handoff or
visible tear removal. 57 host tests passed, including every line,
refused probes, expired targets and malformed gaps.

#### 2026-12-22 · Selective wait VM and hardware handoff

Source `1028ed523`, release `8b068f389fe95d17`. Unchanged kernel
and component pins. Desktop archive SHA-256
`6c33315c8abadc5b5774a874e43e2062f0a1d8e3dc29cf796ebec6845e674e49`.

```sh
make -s -j2 pro121-coop
python3 tools/pro121_coop_stage.py
python3 tools/pro121_defer_smoke.py 8b068f389fe95d17 --coop
```

Exact-stage Q35 refused all 96 probes. Zero UI pre-copy waits, zero
eligible callbacks and zero confirmed copies. The worker ran its
controls with 16 stale and 23 late observations. Diagnostic logs saved,
virtual USB cleanly unmounted and automatic guest reset verified.
VM exit SHA-256
`133ab54a8a4261106e0571bdf56932cb0016a90f10f66e48cfca1638566e701e`.

Prepared `../hardware-macbookpro12-1/select-8b068f389fe95d17/` on
the Ubuntu boot above. Saved VM log replay matched. Unprivileged
`python3 -I launch.py` verified stage, desktop, VM, USB and recovery.
GRUB device lookup warnings persisted, with empty next_entry verified
directly. No installation, menu change or pending boot. Leave AC and
USB connected. After the trial confirm automatic return and run
`python3 -I collect.py` in that directory. Compare same-boot gains,
losses, rejected samples, waits and ordered copy times before any
decision about production use. Do not reuse an earlier launch.

#### 2026-12-22 · Selective wait return and final-position replay

Operator preference for this machine from now on is to assume automatic
Ubuntu return unless an intervention is reported. Still verify boot ID,
one-shot consumption, matching release, recovery and exit evidence.
Record discrepancies. Do not ask for routine return confirmation.

Collected `8b068f389fe95d17` after Ubuntu boot
`af37cff1-d19a-438f-b501-eb42e54b088a`, workspace `8ADF-57E0` session
`0006633f6a7013b7-00`, exit SHA-256
`bedee6c638494e3ec1d6aaf8598670723e3719696af2fc5575babf65608fbf5d`.
Automatic return assumed per operator, consistent with clean desktop
exit and changed boot. EFI, menu, recovery and Ubuntu loaders matched.
GRUB emitted lookup warnings with empty next_entry. Only expected
metadata changed among existing workspace files. Calibrated 100 Hz
tick, SSD engines held without active commands, Wi-Fi fenced, translation
off, GPU writes, retirement and grant zero.

96 moves, 40 initially eligible. Seven pre-copy waits gained seven
without losing any. Requested 3925 µs total and measured 3936 µs.
The worker had 16 hits out of 20 short requests. Only seven arrived
before copying, all seven confirmed by the fresh reading 65–72 µs
after worker completion. No invalid samples, deadline misses or over-
budget copies. Maximum fresh query to ordering 1041 µs. This leaves
49 copies outside the modeled window. The final move to x=128 launched
at line 971. It was drawn unconditionally. Dropping misses would have
left x=144. Visibility and absence of tearing are unverified.

From `8d602d068`, main `3f191f990`, unchanged pins. Simulate each move
as an independent stop. Hold query overhead fixed and charge 1545 µs
for the copy. Replace the full envelope in RAM including an older
generation at the same x. The final move projects a 1539 µs wait and
3104 µs to ordering. All 96 stops fit at nominal timing and with 500 µs
added scheduling delay. Worst modeled ordering took 11319 and 11819 µs
respectively. With 8000 µs extra, all 56 delayed samples missed. With
20000 µs extra they also overran the deadline. Refused probes skipped
all waits and credited zero fits. All 192 nominal and refused RAM
images matched. 58 host tests passed.

```sh
python3 tools/pro121_stop_replay.py ../hardware-macbookpro12-1/select-8b068f389fe95d17/session-*/exit.log
```

The next diagnostic designates every sixth move as a scripted release,
including move 96. For these 16 moves only, allow one wait toward the
next opening within 10000 µs from the post-compose read or 3072 yields.
Always refresh the scanline and draw the full envelope. A yield can
overrun. Score release separately using consistent readings, fresh
eligibility, 1545 µs copy allowance and 20000 µs overall limit. No
worker reply is needed to finish. Other moves retain the previous
short limits. No production scheduler, 100 Hz tick, USB timing or
kernel changes. Keep PSR unchanged, GPU reset, retirement and VT-d
blocked, SSD undisturbed and Wi-Fi fenced.

#### 2026-12-22 · Scripted stop VM

Source `c6317ed00`, release `90939aa338a4380d`. Same scan kernel
and component pins. Desktop archive SHA-256
`46716add64fed6dba8b826a43733e547a96d541ab6d7fab223b1ecb36daad8cc`.

```sh
make -s -j2 pro121-coop
python3 tools/pro121_coop_stage.py
python3 tools/pro121_defer_smoke.py 90939aa338a4380d --coop
```

Exact-stage Q35 saved all 96 records, including all 16 scripted stops.
Refusal caused zero pre-copy waits, zero eligible hits and zero stop
fits. The 16 unconditional stop copies reached ordering in 4726–13708 µs.
Worker controls recorded 15 stale and 22 late. Virtual USB unmounted
and guest reset automatically. VM exit SHA-256
`c45e261c2bf0dda00b28c99197b59551fbbdaa3784f23a5470c30aa9ac4fa208`.

Initial local handoff preflight correctly refused installation.
The EFI volume had 73.1 MiB free before the approximately 55 MiB
payload and 32 MiB reserve. Keep the reserve intact. The VM result
does not qualify physical stop timing.

#### 2026-12-22 · Disk cleanup and refreshed scripted stop handoff

Retired 27 archived SrvrOS EFI images and 25 superseded custom entries.
Preserved Ubuntu and fallback loaders, current `67797f99737744c2`,
recovery `f9cbab44a38847a8`, and recent diagnostic copies
`2e9cb377ccf041ac` and `8b068f389fe95d17`. Verified the archive and
retained hashes after cleanup. EFI free space increased from 73.1 to
750.2 MiB. The root filesystem gained approximately 4.3 GiB, with
83.7 GiB available at the final check. No reboot or one-shot pending.

The local ledger and extraction instructions are in
`../hardware-macbookpro12-1/cleanup-20261222/README.md`. Standalone
retired payloads and older log collections may now require extraction
into a separate folder before replay. Source, toolchains, current
and recovery backups, recent run evidence and the stop trial remain.
The December 19 archive was recompressed with matching uncompressed
SHA-256. Its updated checksum is stored alongside it.

Refreshed only the local menu snapshots and associated digests in
`../hardware-macbookpro12-1/stop-90939aa338a4380d/` against the
cleaned menu. The staged image and Q35 evidence were unchanged.
Unprivileged `python3 -I launch.py` passed stage, VM evidence, desktop,
ESP space, recovery and USB verification on boot
`af37cff1-d19a-438f-b501-eb42e54b088a`. The GRUB device lookup warning
persisted with independently verified empty next_entry. This is an
unlaunched candidate. After a future run collect with
`python3 -I collect.py` in that folder and check all 16 stops.

#### 2026-12-22 · Scripted stop preflight dependency restored

First launch of `90939aa338a4380d` stopped before EFI installation,
receipt or one-shot. Cleanup had removed `build/tests/exfat-driver`.
The missing helper was detected after USB unmount. The expected
bitmap-size warning was present and fsck was run without repairs.
No native allocation result or graphics result came from this attempt.

Rebuilt with `make build/tests/exfat-driver`. Added the host inspector
as a prerequisite of `pro121-coop`. The local launcher now checks
the executable and tested digest before unmount. Missing and altered
helpers were rejected in host tests. `make test-exfat-inspection`
passed 49 synthetic checks with zero writes or flushes and five
allocation-check tests. Mounted USB `8ADF-57E0` read-only in Ubuntu
and verified its unchanged contents, recovery and exact staged VM
evidence again. Preflight logs preserved in `preflight-missing-driver/`.
The physical allocation check still runs after unmount on the retry.
No guest payload, safety gate or boot configuration changed.

#### 2026-12-22 · Native scripted stops verified

Release `90939aa338a4380d`, Ubuntu boot
`76e79e26-557d-4f83-9d61-e8742d0c7a84`, workspace `8ADF-57E0`,
session `0006634035553d66-00`. Exit SHA-256
`a1e5910c81f0f1f48888c481df4bf992a91e1e47e7c4c29ae57a3c2a3f5eeaaf`.
The retry passed the launch checks and reached the desktop. Automatic
return assumed per operator preference. Changed boot, normal exit,
cleanup, empty next_entry, installed hashes, GRUB menu, Ubuntu loaders
and both standard releases verified. GRUB lookup warnings persisted.
Only expected metadata changed among existing USB files. Calibrated
100 Hz tick, SSD engines running with no commands active, Wi-Fi
fenced, translation off, GPU writes, retirement and grant zero.
The run is complete. Do not rearm.

Collected with `python3 -I -B collect.py` in
`../hardware-macbookpro12-1/stop-90939aa338a4380d/`.
The local `stops.csv` compares the expected and logged logical x,
request, launch and completion scanlines, measured waits and order
times against the saved log. All 16 stops started outside the window,
waited 779–8855 µs and launched on lines 1122–1123. Fresh query to
ordering was 1007–1049 µs within 1545 µs. Request to ordering was
1812–9913 µs, median 5872.5 µs, within 20000 µs at every stop.
The final move went from x=144 to x=128 and reached ordering in
5425 µs. No rejected samples, missed stops or pending final image.

All 96 moves were drawn. Initial eligibility was 36. The 16 stop waits
and one short wait gained 17 with no losses. A separate RAM replay
using `pro121_glide_retry.trace`, `deliver` and `image` applied only
the 53 eligible generations. The full labeled envelope matched at
each stop including repeated positions. Up to two moves in a row
would have been dropped, with up to 34242 µs between eligible starts.
This verifies scripted coordinates and ordered timing. Actual panel
pixels, interactive drag smoothness and live frame skipping remain
unverified. No production behavior changed.

### 2026-12-22 — bounded coalescing in the automatic Help trial

Scope on device/macbookpro12-1/scanout-transfer from 6e3360858,
origin/main inspected at f4ca74fe2, matched SrvrUI 4c05fc09c,
SrvrApps 0f24b0aac, SrvrPorts d1868d112. Only the Pro cooperative
diagnostic desktop changes its upload behavior. Keep the frozen scan
kernel, 100 Hz tick, scheduler, USB timing, inherited display and PSR.
No GPU reset, retirement, remapping, page flip or VT-d activation.
Leave SSD running and Wi-Fi fenced.

Recompose all 1056 × 768 pixels including shadow at every move. After
the existing selective wait, skip an intermediate upload only on a
consistent, timely miss. Allow two consecutive holds. Every sixth move,
the depth limit and invalid observations force delivery if needed.
An ordinary frame interrupts the sequence with full envelope damage.
Retry one failed upload from the first strip. Abort on repeated failure.
Verify decision, strip count, generation and depth independently in
tools/pro121_coop.py. Record interrupted holds and repaired uploads
separately. Timing qualification requires an unrepaired eligible stop.

62 host tests passed. Running tools/test_pro121_coalesce.py on the
90939aa338a4380d exit log replayed the original timestamps through
the diagnostic C path with labeled RAM pixels. 53 uploads, 43 holds,
peak two, all 16 stops including generation 96 at x=128, 171933696
scripted bytes. Checked all eight single-strip failure positions and
persistent failure. Address and undefined behavior sanitizer run clean.
The prior VM trace forced 96 fallback copies. Replaying frozen timings
cannot predict the next scanline after a skipped copy or prove visibility.

Exact stage c54d3ec35f4ddf7f from 2b1f1c9e5 passed
`python3 -B tools/pro121_defer_smoke.py c54d3ec35f4ddf7f --coop`.
Q35 refused the physical probe, sent all 96 fallback copies with
zero holds and zero repairs, including all 16 stops. No scanline
timing credit. Log saved, USB unmounted and reset automatic.
VM result SHA-256
`5ee002dacb0ea193f87338fd042fa2ac67978bad601e291155622ffc69e53fcf`.
VM exit SHA-256
`e5164947b1a25d2d753937678363453d81c52cb8c1a01fa853d2222994256887`.

Prepared `../hardware-macbookpro12-1/merge-c54d3ec35f4ddf7f/`
on Ubuntu boot 76e79e26-557d-4f83-9d61-e8742d0c7a84. Dry run
`python3 -I -B launch.py` verified payload, VM evidence, exFAT
inspector, USB 8ADF-57E0 contents, EFI 8021-69D8, Ubuntu loaders,
current 67797f99737744c2 and recovery f9cbab44a38847a8. Known GRUB
device lookup warnings. Direct check of next_entry empty and menu
unchanged. Native trial pending. Operator command in this directory
is `sudo python3 -I launch.py --run`. On return collect once with
`python3 -I -B collect.py` and inspect merge and handoff.stops.

### 2026-12-22 — live coalescing return, visible tearing remains

Physical release c54d3ec35f4ddf7f from 2b1f1c9e5, workspace 8ADF-57E0,
session 00066340e966462c-00. Ubuntu boot changed to
`ae7a8df3-abc4-4610-9d8e-1183e4312ae6`. Returned automatically per
operator convention. Exit SHA-256
`ef3a26e934b48a75b2f866ff8e5de00c0168da8a3ca0b4a4a4352cee8cc87362`.
Collected with `python3 -I -B collect.py` in
`../hardware-macbookpro12-1/merge-c54d3ec35f4ddf7f/`. Complete,
do not rearm. Desktop exited normally, saved and cleaned up. EFI,
Ubuntu loaders, standard and recovery releases, one-shot menu and USB
archive verified. GRUB device lookup warnings persisted, next_entry
empty. Only .srvros/meta changed among prior USB files. 100 Hz LAPIC
calibrated, SSD samples running with no commands active, Wi-Fi fenced,
translation off, GPU writes, retirement and grant zero.

Operator observed tearing without stutter. Do not promote this policy.
The script coalesced 42 of 96 moves (43.75% less scripted traffic
than 90939aa338a4380d). 54 complete uploads, 175177728 bytes, peak
two holds and zero fallbacks, repairs, interruptions or invalid
triples. All 16 stop coordinates matched. Request to ordering took
1038–10272 µs, median 5559.5 µs against a 20000 µs budget. Move 96
reached x=128 in 5778 µs with nothing pending. Across all uploads,
fresh sample to ordering took 1008–1052 µs. Longest gap between
uploads was 33895 µs. Nine uploads repeated the previous x. The
fastest oscillation could repeat x=128 for 99259 µs between changes.

Local motion-comparison.csv pairs moves against the previous run.
Running `python3 -I -B scan-opportunity.py` reconstructs the interval
between uploads in scan-opportunity.csv. No scripted copy bracket
crossed rows 320–1087. Four stop generations (6, 48, 66, 84) were
overwritten by a different position before the next modeled pass
reached row 320, even allowing one line and 0.2% period uncertainty.
The other 11 nonterminal stops had time for a complete scan. There
was no later scripted upload after 96. Neither ordering nor a scan
opportunity proves the panel displayed a complete image. The four
overwrites do not establish the cause of tearing.

Next diagnostic should keep each stop through one complete pass of
the affected rows, using frame and line together. Trace all writes
overlapping the window, including ordinary desktop damage, and
correlate individual strip boundaries with scanout. Keep the existing
hardware restrictions and avoid production scheduling changes.

### 2026-12-22 — guarded stop and framebuffer write trace

Branch device/macbookpro12-1/scanout-transfer from 4640933cc,
origin/main inspected at 0a912b864. Matched SrvrUI 4c05fc09c,
SrvrApps 0f24b0aac, SrvrPorts d1868d112. Dedicated
`make -j2 pro121-pass` image only. Reuse the automatic Help
trajectory, cooperative worker and existing read-only Pipe A mapping
with an owner-only diagnostic request. Keep the inherited display,
PSR, USB timing, production scheduling and 100 Hz tick unchanged.
No GPU reset, retirement, remapping, VT-d activation, SSD operations
or Wi-Fi enablement.

* After ordering every sixth move, including the last, hold the
  desktop loop until the frame counter has advanced and consistent
  time and scanline samples cover at least 1654 lines plus any
  additional distance needed to traverse rows 320–1087 in full.
  Require eight lines of trailing margin. The frame edge need not
  coincide with line zero. Yield outside the kernel mapping scope,
  limiting each stop to 8192 polls and a 45 ms sampling interval.
  Missing evidence, console unmute, trace overflow or competing
  writes during the hold invalidate the run.
* From before the first move through the final hold, record each
  intersecting SrvrOS graphics operation at the console writer,
  including pixels, fills, ordinary damage and scaled blits. Store
  the clipped rectangle, writer, type and frame/line/time brackets
  for each physical chunk in RAM. Emit after desktop exit into the
  extended 1 MiB saved log. Collect no pixel data. Each scripted
  strip covers 1056 × 96 pixels in seven chunks. Independently
  correlate them with the handoff, ordering and stop records in
  tools/pro121_pass.py. Preserve ambiguous samples and other writes
  separately. This cannot observe external writers, panel pixels,
  internal prefetch or the instant a CPU store reaches scanout.
* 67 host tests passed including all 1646 anchor phases, 32-bit
  counter wrap, wrong owner, timeout, interrupted and malformed
  evidence, trace saturation, bounds and concurrent writes.
  The actual C guard rejected all four same-gap launches from the
  preceding physical run. Address and undefined behavior sanitizer
  replay passed. The preceding VM and native results reproduce
  exactly. Q35 uses only wall-clock brackets and cannot qualify
  a physical pass. Production presentation remains unchanged.

Exact stage `4142dd96bb2c098e` from 3de874481. Staging now checks
the linked trace functions with nm because the compiler folded the
short output tags. Kernel SHA-256
`f8346c2dccea6b4ce2db6fa9fff3b7d0011d7b1ee985ab044392744b1adbe0a6`.
Used tools/pro121_coop_stage.py --pass with that digest and
tools/pro121_defer_smoke.py 4142dd96bb2c098e --coop. Q35 refused
physical probes and completed all 96 fallback uploads, 768 strips,
5376 chunk pairs, no extra writes and all 16 control checkpoints.
No native pass credit. The 495693-byte exit snapshot survived save,
unmount and automatic reset. VM result SHA-256
`4d38d60e5844333c4e22f905e22e2769c77dcc575a0728a2bb43caf0b913e08e`.
VM exit SHA-256
`f4e9aa7f50cb8c02fbbe07282a4250c8a6b1f1b82e874028bae097027ba03ebe`.

Prepared `../hardware-macbookpro12-1/pass-4142dd96bb2c098e/`
on Ubuntu boot ae7a8df3-abc4-4610-9d8e-1183e4312ae6. Dry run of
launch.py verified the image, VM evidence, installed Ubuntu loaders,
current 67797f99737744c2 and recovery f9cbab44a38847a8 on EFI
8021-69D8, exFAT inspector and USB 8ADF-57E0 contents. Known GRUB
lookup warnings. Direct next_entry empty and menu unchanged.
No launch armed. Native trial pending via
`sudo python3 -I launch.py --run`. On return use
`python3 -I -B collect.py` in the same directory. Inspect
scan.passes including other writes, unknown intervals, per-strip
timings and actual stop coverage. Record the operator's observation.

### 2026-12-22 — guarded trial interrupted, wider comparison prepared

Release 4142dd96bb2c098e, session 00066341fb395258-00, workspace
8ADF-57E0, Ubuntu boot d707efa2-bf16-4061-aa93-e06bd00fecec.
Exit SHA-256
`8417a8cba0c75ff60010fd34593ec595d985af37ff3f61685f275b1f6f6aa522`.
The operator used Return to Console before the timed exit. Mark the
run incomplete. Do not rearm. The collector verified USB archive,
installed payloads, recovery, GRUB consumption, SSD and DMA checks
before refusing the missing normal-exit record. desktop_ok=0,
cleanup_ok=1. GRUB lookup warnings persisted. The archived log and
incomplete-return.json are in the local pass-4142dd96bb2c098e folder.

Separate inspection of the saved trace verified 16 full scan holds
of 16750–16765 µs, 52 scripted uploads, 44 held moves, two ordinary
interruptions, 416 strips, 3080 chunks including 168 other writes.
No sampled chunk crossed its own rows. Coverage ended immediately
after the final guard. Operator reported that the 32 physical pixels
of automatic travel were inadequate and that manual dragging tore.
The manual path uses ordinary desktop damage, outside the custom
scripted presenter. The evidence cannot attribute tearing to input.

Next bounded comparison on device/macbookpro12-1/scanout-transfer
from 85ef1cf48, origin/main fetched at 182594481. Same pinned
companions. Dedicated pro121-wide profile uses desktop_window_drag,
old and new window damage and desktop_present for both phases. Watch
16 sweeps of 768 physical pixels, six steps each, with minimum spacing
of 40 then 20 ms. Hold each endpoint using the existing scan guard.
Then drag Help horizontally when prompted. Capture up to 16 actual
drag updates, including cursor damage, until 13 seconds after ready.
Automatic exit at 15 seconds. Record all graphics writes across the
screen during the comparison in the existing bounded trace. Neither
phase uses coalescing. Distinguish scan overlap from visible tearing.
No changes to production presentation, scheduling, USB timing, PSR,
GPU reset or retirement, VT-d, SSD handling or Wi-Fi fencing.

Exact image 85141327db48a269 from abefca06b with kernel SHA-256
`b997ad6462ec4fd431ed2a75627acd3c092e182605c1f2682aa0e73c0190e321`.
Used make pro121-wide, tools/pro121_coop_stage.py --wide with
that digest and tools/pro121_defer_smoke.py 85141327db48a269 --wide.
Q35 completed 96 automatic moves with zero pointer events, then
16 pointer-driven moves from a QMP title-bar drag. 6284 chunk records
including 124 other writes. Saved and unmounted, automatic reset,
no physical scanout credit. Five altered receipt checks rejected and
19 related regressions passed. VM result SHA-256
`ef0926863bcdceb461d6c9db432ef69791d8666e7c81947d5f3c6e2148c61a52`.
Exit SHA-256
`71c049ec25052cced6fb7df86eb423b5220f0ceac522628efc3307a839c8640a`.

Local `../hardware-macbookpro12-1/wide-85141327db48a269/` dry run
verified matched payloads, VM evidence, Ubuntu loaders, current
67797f99737744c2 and recovery f9cbab44a38847a8, EFI 8021-69D8,
exFAT inspector and USB 8ADF-57E0 contents on Ubuntu boot
d707efa2-bf16-4061-aa93-e06bd00fecec. Known GRUB lookup warnings,
empty next_entry directly verified, existing menu unchanged.
Pending physical launch with `sudo python3 -I launch.py --run`.
Watch first, drag Help horizontally when prompted, release and
wait for automatic return. Collect with `python3 -I -B collect.py`.
Check manual frame count, automatic pointer events, timing, overlap
and operator observations separately. Drag speed and cursor damage
can differ between phases even with the same presentation code.

### 2026-12-22 — wide comparison reproduced tearing in both phases

Physical release 85141327db48a269 from abefca06b, USB 8ADF-57E0,
session 00066342607e39a8-00, Ubuntu boot
`2e29697d-1c51-4a02-8597-4e994eb18e5e`. Automatic return assumed
per operator preference. Matched exit SHA-256
`f1e290f689896cfa4064cda5dcaf1ae8e1ed7b338ecdfaedc916b5792474a90c`.
Collected with `python3 -I -B collect.py` in the local
`../hardware-macbookpro12-1/wide-85141327db48a269/` directory.
Normal exit after 15003567 µs, cleanup passed, no pending boot.
Known GRUB lookup warnings, directly checked empty next_entry. EFI,
Ubuntu, recovery, menu, prior USB contents and archive verified.
Only .srvros/meta changed among existing files. Calibrated 100 Hz
tick, SSD engines running without active commands, Wi-Fi fenced,
translation off, GPU writes, retirement and grant zero. Complete,
do not rearm.

Operator saw tearing in both phases. All 96 automatic moves recorded
zero pointer events. This reproduces the symptom without pointer
motion. The manual sample covers the first 16 changed positions with
16 events. Of 6314 physical chunks, 191 were outside the measured
moves. No uncertain chunk brackets. Scanout was within the affected
vertical band during 61/96 automatic and 10/16 manual uploads. It
intersected an individual chunk's rows during that chunk's write
bracket on 58/96 automatic and 8/16 manual moves (74 and 11 chunks,
plus 8 other intersections). These are exposure counts, not measured
tear counts. For example automatic move 7 wrote rows 320–1087 while
the sampled line advanced 572–689, intersecting the chunk at 614–627.
Manual move 4 advanced 632–743 across writes to rows 674–703.
All 16 endpoint holds succeeded (16755–22370 µs), yet 11 endpoint
uploads had a chunk intersection before the hold. Waiting afterward
does not protect the pass already underway.

Local compare-wide.py rechecks the archive against return.json and
writes wide-overlap.csv and launch-replay.csv. At fixed observed
phases, reserving 1545 µs plus 20 µs, eight guard lines on each side
and 0.2% line-period uncertainty would delay 62 automatic and 10
manual launches, including every observed intersection. Predicted
delays among those 72 were 1219–9136 µs, median 5989.5 µs. 62 exceed
the earlier 3500 µs short wait. First kernel bracket through ordering
peaked at 1244 µs. This model omits future dispatch and phase changes.
Next candidate is a diagnostic check after composition, before the
first ordinary write, revalidating the scanline and latest damage
after waiting. Preserve the stop guard and measure input latency and
visual behavior separately. No production change or tear-free claim.

### 2026-12-22 — pre-write scheduling for ordinary desktop rectangles

Scope on device/macbookpro12-1/scanout-transfer from 8b3b96c4c,
origin/main inspected at b4ee5fcd3, matched SrvrUI 4c05fc09c,
SrvrApps 0f24b0aac and SrvrPorts d1868d112. Dedicated pro121-launch
build reuses the wide profile, stop guard, display observer, console
writer and 64 KiB chunk boundaries. Only this diagnostic kernel and
desktop interpret positive blit replies as pre-write retry hints.
Keep production scheduling, 100 Hz tick, USB timing, inherited display
and PSR unchanged. No GPU reset, retirement, remapping, VT-d activation,
SSD commands or Wi-Fi enablement.

Schedule ordinary unscaled blits during the recorded comparison.
After composition and first-chunk staging, reread the pipe before
row zero. Keep 8 lines on each edge and 156 lines for the 1545 µs
budget, 20 µs setup and line quantization. A miss unwinds the root
scope, copy buffer and service window before the owner yields.
Resubmit the same rectangle with fresh validation. No input dispatch
or scene mutation between attempts. Never retry a partially written
rectangle. At most 8 retries, 3072 yields and 10 ms of requested
waiting per rectangle. Actual dispatch can run late. Oversize
(>800 rows or >921600 pixels) or exhausted opportunities fall back
to ordinary delivery with no timing credit. Missing ownership, mode
or mapping checks invalidate the run. Save each attempt in RAM and
correlate with physical chunks after desktop exit.

23 related host tests passed. Actual C scheduling and retry code
passed 8230 phase and geometry cases, ownership, damage, deadline,
clock and retry faults under ASan and UBSan. Replay of the prior 112
moves deferred 72 including all recorded conflicts with the original
timestamps as inputs. This does not establish live timing or visibility.
The first link reused the older syscall object. Corrected the target
before staging and verified the relocation to pro121_launch_try.

Exact stage 8dcfa4c11d481eaf from 29a07e107, kernel SHA-256
`0eb66bfde56ddd35e752dac63be3e4cfcd98060f7af83b55602d08701beb679a`.
Built with make pro121-launch, tools/pro121_coop_stage.py --launch
and tools/pro121_defer_smoke.py 8dcfa4c11d481eaf --launch. Q35
refused physical probes. One synthetic 100 µs delay hint per rectangle
forced 133 retries in 266 attempts. Verified 6284 actual chunks, 96
automatic moves, 16 QMP-driven drag updates, zero pending retries,
saved USB log, clean unmount and automatic reset. No native timing
credit. VM result SHA-256
`fbe256045de04cc2ab47c12f244caa0f9349fd3ac8dcdb5886870a46dd42af81`.
VM exit SHA-256
`65127c26ff82b821c10e6b7fe48426acec5092001ba19bdd16c9fd115257df8b`.
Five altered receipts rejected. Prior wide native result reproduced.
All 71 tests in the expanded timing and presentation suite passed.

Local `../hardware-macbookpro12-1/launch-8dcfa4c11d481eaf/` on
Ubuntu boot 2e29697d-1c51-4a02-8597-4e994eb18e5e verified via dry
run. Checked stage, desktop, VM evidence, USB 8ADF-57E0, exFAT
inspector, EFI 8021-69D8, Ubuntu loaders, current 67797f99737744c2
and recovery f9cbab44a38847a8. Known GRUB device lookup warnings.
Menu unchanged and next_entry directly verified empty. Native run
pending with `sudo python3 -I launch.py --run`. Watch the sweeps,
drag horizontally on prompt, then release and wait for automatic
return. Collect with `python3 -I -B collect.py`. Compare launch
exceptions, delays, actual chunk intersections, pointer events and
operator feedback on tearing and lag with 85141327db48a269.

## 2026-12-22 · Restore the single diagnostic GRUB slot and retry launch

The first attempt at 8dcfa4c11d481eaf stopped before installation.
The Ubuntu boot ID recorded at staging had expired before invocation.
There was no launch receipt, EFI trial, new menu entry or pending
selection. USB session 0006634405102fd4-00 instead ran the standard
67797f99737744c2 desktop and reported desktop_ok=0 cleanup_ok=1.
Do not credit that session to the scanline scheduler.

Scope is the Pro Ubuntu launcher and its tests. No guest or hardware
policy changes. The refreshed local launch directory preserves the old
manifest, menu, logs and USB inventory under `before-refresh/`. The
473-file inventory changed only for those two logs and workspace
metadata. Exact Q35 result reproduced from the exit log. New local
launch manifest SHA-256
`cb3a659046dfd14b6a9fcfb5ed9fd9de648977bb0eca76378f22b746f968a63e`.

Use `sudo python3 -I clean-menu.py --apply` in the same launch directory
to replace only the exact six-entry custom menu with an empty slot.
Retain the EFI images. The rollback copy is
`/boot/grub/custom.cfg.before-pro-43271c0273c60dff`. Use `--restore`
only while the slot is still empty. Keep one diagnostic entry on future
refreshes. Do not append superseded trials. Preserve generated Ubuntu,
SrvrOS current and previous entries, the Ubuntu default and the timeout.

Capture the Ubuntu boot ID at launch preflight, check it again before
arming and record it for return correlation. The Pro helper requires a
unique menu definition for the requested ID and prints the verified
next_entry before requesting a restart. Tested the replacement, restore
and rejection of unrelated edits on temporary files. 34 host tests passed
(cycle, launch, pass, coalesce, phase, sweep, upload). Selection and
restart were mocked. Physical scanline trial still pending. After menu
cleanup, use `python3 -I -B launch.py` to verify, then the same one-shot
and collection instructions above.

## 2026-12-22 · Native pre-write scanline trial 8dcfa4c11d481eaf

Complete, do not rearm. Ubuntu boot 7420774d-bc49-4a05-8b62-9d1ece18613f
to 9898ea63-f434-4b1f-afaf-db605839ac7c via USB 8ADF-57E0 session
000663447f03ff1f-00. Automatic return per operator convention. Verified
the backup of the six superseded entries and the single new diagnostic
in custom.cfg. GRUB lookup warnings persist but next_entry is empty.
EFI trial, Ubuntu loaders, current and previous images verified. Only
.srvros/meta changed among existing files. Normal desktop exit after
15003339 µs and clean teardown. Tick calibrated at 100 Hz. No change to
production scheduling, USB timing or PSR. GPU writes, retirement and
grant zero in the initialization record, VT-d off, SSD engines running
with no commands active at both checks, Wi-Fi fenced.

Collected with `python3 -I -B collect.py` under the local
`../hardware-macbookpro12-1/launch-8dcfa4c11d481eaf/`. Archived exit
SHA-256 `f0f4e40b08ba52a90d3b80f87320ea87874ad6a83ab8bb5bb1e84da08a66af89`.
Local `python3 -I -B compare-launch.py` revalidates both returns from
the archived exit logs and produces launch-overlap.csv.

Operator saw clean automatic motion, tearing when dragging, no stutter
or input lag. Across 203 rectangles and 235 probes, 197 passed all
timing checks. All 6349 strip brackets classified. Counts below measure
scanline intersection with a strip during its write. They cannot
establish which pixels the panel displayed.

| Phase | Previous moves with intersections | This trial | Strips this trial |
| --- | ---: | ---: | ---: |
| Automatic | 58/96 | 0/96 | 0 |
| Pointer drag | 8/16 | 5/16 | 6 |

All 96 automatic updates qualified, including 16 retries. All 16 stops
held for a complete scanout. The first 16 changed drag positions cover
only about 206 ms. Five waited for a fresh sample. Ten qualified and
one more (13) missed the 1545 µs budget by 8 µs with no intersection.
Its physical write interval was 1135 µs, followed by 416 µs between the
last strip sample and the ordering timestamp. That gap includes the
return to userspace and the fence. Its cause is unresolved.

All six intersections were in ordinary size fallback on moves 4, 8,
11, 14 and 16. Measured damage in physical pixels was 1212×782,
1184×804, 1090×804, 1024×832 and 1102×814 respectively. One exceeded
only 921600 pixels, one exceeded both limits and three exceeded only
800 rows. Even pure vertical motion (14) exposed the height limit.
No other strip intersections, including cursor or ancillary writes.

Offline candidate only. Model at most 960000 pixels and 832 rows with
1650 µs through ordering, retain 20 µs setup, line uncertainty, guards,
fresh validation and 10 ms wait cap. At the original first probes all
five would request waits (2975, 3188, 7187, 1746 and 5786 µs). Modeled
second samples clear the guard across the measured 13–61 µs dispatch
overhead range. Changing actual timing will change subsequent phases.
For 832 rows, 30 of 1646 starting lines exceed the modeled wait cap
with a 1 µs probe. Test the expanded envelope and cap misses in host
and VM diagnostics before another physical trial. Measure larger and
diagonal moves and distinguish post-copy delay from copy time. No
change to deployed limits or claim of tear-free manual presentation.

## 2026-12-22 · Expanded diagnostic drag coverage

From b5390197e, origin/main inspected at a762b5d47. Same matched
SrvrUI 4c05fc09c, SrvrApps 0f24b0aac and ports d1868d112. Scope is
the diagnostic pro121-launch kernel gate, desktop motion script,
receipt replay, host tests and Q35 control. Test up to 960000 pixels
and 832 rows, reserve 1650 µs through ordering, keep the existing
10 ms wait, yield and retry caps. Use a horizontal reference and
three diagonal trajectories returning to y=160 at each stop. Keep
the inherited display, production scheduling, USB timing and all
device exclusions unchanged.

### Diagonal launch verification and native handoff

Source 51151633b. Built with `make -j2 pro121-launch`. Rechecked
the syscall reference to pro121_launch_try. The 167-line reservation
includes setup and quantization. The eight-line edge guards remain.
35 host tests passed. ASan/UBSan C fixture passed 16460 phase cases,
faults and 112 previous physical first samples. 27 would wait,
including all five size fallbacks. Both prior receipts replayed.
At 804 and 832 rows, 2 and 30 of 1646 simulated starting phases
respectively used immediate limit fallback with a 1 µs probe. Keep
counting those as unprotected. Actual scheduling may exceed the
requested wait. Measure the separate interval after the last strip.

Staged 9291a1ff3738853d via `tools/pro121_coop_stage.py --launch`
using the kernel hash below. Ran
`python3 -B tools/pro121_defer_smoke.py 9291a1ff3738853d --launch`.
Q35 refused physical probes. 24 horizontal reference moves targeting
20 ms intervals, then 72 diagonal moves targeting 10 ms intervals
in groups of 24 (physical damage 1212×782, 1184×804, 1152×832).
All 16 stop coordinates verified at y=160. 16 pointer-driven diagonal
updates, both directions, via paired QMP axes every 40 ms. 6828
physical strips, 133 rectangles and 266 attempts, synthetic retry
on each, none pending. Saved, clean unmount and automatic reset.
Reproduced the VM receipt and rejected five altered traces. No
physical timing or visual acceptance from the VM.

- Kernel SHA-256 `160b63d603d8b2856df7d56b25996d077d2927f25f37f56ec2d67665fac66889`
- Initramfs SHA-256 `0439093acd99181407b6bd06b26f0c15806b9520aecc72ed15cc0b398ea8bf0b`
- VM receipt SHA-256 `e0a67addaab1ccb173bdf1ad28a7b83a14166d3afff8d55c9efa4800b6be3cdd`
- Local manifest SHA-256 `7ee3107c1d7da0615baf6831516121fd62b0c64701d976030c46dd810c2c5fd6`

Local `../hardware-macbookpro12-1/diagonal-9291a1ff3738853d/`.
Dry run passed on Ubuntu boot 9898ea63-f434-4b1f-afaf-db605839ac7c.
USB 8ADF-57E0 (476 files), EFI 8021-69D8, current 67797f99737744c2,
previous f9cbab44a38847a8, Ubuntu loaders and exFAT inspector verified.
Known GRUB lookup warnings. Direct next_entry empty. No installation
or boot selection during preparation. Run `sudo python3 -I launch.py --run`
to replace the single prior diagnostic menu slot and request one boot.
Watch the sweeps, then quickly drag Help down-right and up-left on
prompt and wait for automatic return. Use `python3 -I -B collect.py`
on return. Check actual cadence, strip intersections, fallbacks,
order times, pointer events, responsiveness and operator feedback.

### 2026-12-22 · Diagonal returns and manual coverage limit

Ubuntu returned on e24c3ee1-55cb-48d7-9684-cc46504677c9. The single
session collector correctly refused three new session directories.
Local `multi-collect.py` in the diagonal launch directory checked all
three identities, hashes, metadata, launch files, installed EFI,
recovery, Ubuntu loaders, GRUB slot and empty next_entry. Only
.srvros/meta changed among prior USB files. Preserved all archives
and multi-return.json. Exclude the standard session from analysis as
requested. Both diagnostic exits show SSD engines running without
issued commands at both samples, Wi-Fi fenced, translation off, no
GPU writes, retirement or grant in the initialization record, and
cleanup_ok=1. No new boot requested.

Operator saw clean automatic movement and tearing on manual drags.
Local `drag-review.py` reads both 9291a1ff3738853d exit snapshots
independently. The second is partial evidence only.

- 00066344be2245fb-00, exit SHA-256
  `52b9c77eab4389d71baaa621c2a7d4eed92c9cfa7261f78b4a19c10b500174b0`.
  Normal exit, all 16 stops, 96 automatic moves, 16 drag moves,
  6750 strips with zero unknowns or intersections. 12 manual waits.
  Manual update 1 through close covered 231220 µs. All recorded
  launches qualified. Desktop session reported 984 frames and
  3140700896 bytes, of which the strip trace covered 420055376.
- 00066344c23f7906-00, exit SHA-256
  `cd1b5925aec5b38497a51f39384f0f90e92c6e54c9367b14dc68d6e8c20495ab`.
  No normal exit request. desktop_returned=0 status=1 safe=1.
  Do not count as a completed trial. Independent interval review
  found 96 automatic moves, 16 drag moves, 14 manual waits, 6713
  strips without unknowns or intersections. Manual interval 248879 µs.
  No cause assigned to early exit.

The diagnostic stops scheduling when it stops tracing. In
`userspace/deskd/pro121_wide.h`, wide_order closes the trial at
manual move 16. Command 4 clears trace121.active in pro121_pass.inc.
pro121_launch_try then returns immediately and the ordinary inherited
framebuffer writes continue. The guard ended 11 and 10 µs after the
16th ordering timestamp. The unmeasured remainder can tear. The logs
cannot date the visible breaks. Each captured drag update consumed
one queued event, which can represent multiple raw input reports.

Next diagnostic should separate guard lifetime from detailed trace
capacity. Keep validation, retry limits and ownership checks for the
full interactive phase, record bounded aggregate coverage including
fallbacks through release, and sample individual strips without
turning off scheduling. Retain the stop and exit checks. No change
to device behavior in this review.

### 2026-12-22 · Full-session guard scope

Pro branch from bfe814aad, main inspected at 435e9d741. Keep UI
4c05fc09c, Apps 0f24b0aac and ports d1868d112. Separate launch lifetime
from the bounded strip trace in the Pro-only kernel gate, syscall and
desktop. Verify physical write accounting across the entire desktop
loop, including sustained motion and release after detailed recording
ends. Exercise in host tests and a disposable Q35 guest. No production
scheduler, USB, PSR, SSD, GPU ownership, VT-d or Wi-Fi policy changes.

### Sustained guard verification and one-shot handoff

Source 935ead771, profile pro121-launch. Commands 5 and 6 bracket the
desktop loop. Commands 2 and 4 still delimit the original 96 moves,
16 complete scanout stops and up to 16 manual changes. Recording uses
fixed arrays. The live retry, owner, strip progress and aggregates
stay independent. A full array marks the detailed receipt incomplete
and continues scheduling with scratch storage. Refuse gaps, wrong
geometry, pending retries and mid-write shutdown. Keep size and
10 ms limit fallbacks, counted separately. Per-phase bytes reconcile
with the desktop total. No atomic flip or tear-free guarantee.
Measure later drag frames from mouse poll to composition start,
first upload and userspace fence. Trackpad queue ages are independent
session aggregates. Kernel max_write_us ends at the last physical
strip sample, before the userspace fence. Do not treat these metrics
as direct input-to-photon latency.

37 host tests passed. ASan/UBSan fixture passed 16460 phases and
five original fallbacks. Exhausted both arrays and tested another
2000 updates, 110000 strips, after closing detail. Compared the C
intersection classifier with 26126 archived native strips including
99 hits. All matched. This is retrospective validation only.

Built `make -j2 pro121-launch` and staged e4ab021673b81a78 via
`tools/pro121_coop_stage.py --launch`. Exact-stage Q35 run via
`python3 -B tools/pro121_defer_smoke.py e4ab021673b81a78 --launch`
refused physical probes and retried all 201 rectangles synthetically.
Desktop and kernel agreed on 691048512 bytes in 11123 strips, with
11/133/57 rectangles before/during/after detail. All 16 stop checks
ran in control mode. QMP supplied diagonal motion through the first
16 updates plus 54 later changes spanning 2831671 µs and release.
Saved USB snapshot, clean unmount, automatic reset, no native timing
credit. Replayed the receipt and rejected five altered snapshots.

- Kernel SHA-256 `f3b9feb25210365ab66e16751cdfd96465b3c5baa28e4c86fdeff621103c6521`
- Initramfs SHA-256 `06e14b9331beff9cfa35bf7a1e0b89d376cfaa2462ff50a85e69dcd3931d532c`
- VM receipt SHA-256 `32edeafc1f187aa3af187eca515e0bb6cf256124dfa681c2dec573ac74ff22bd`
- Launch manifest SHA-256 `71ff7832bc17e61232785da6b16065e0bdb8caca296dc53f74a9c62ce40c921b`

Local `../hardware-macbookpro12-1/sustain-e4ab021673b81a78/`.
Dry run verified Ubuntu boot e24c3ee1-55cb-48d7-9684-cc46504677c9,
USB 8ADF-57E0 (484 files), EFI 8021-69D8, Ubuntu loaders, inspector,
current 67797f99737744c2 and previous f9cbab44a38847a8. GRUB lookup
warnings as before, direct next_entry empty. No installation or
selection yet. Run `sudo python3 -I launch.py --run` once to replace
the prior diagnostic slot. Watch the sweeps, drag Help diagonally
back and forth by its title bar continuously until prompted to
release, then wait for automatic Ubuntu return. Collect with
`python3 -I -B collect.py`. Inspect scan.guard phases, later movement
count and duration, release, queue ages, size and limit fallbacks,
physical overlap and user observations. Treat absent sustained input
or release as incomplete interactive coverage.

### 2026-12-22 · Native sustained drag return e4ab021673b81a78

Ubuntu boot 064427c8-3074-45a7-937b-7fda337978e4, USB session
00066345005b4c4f-00, normal exit after 15003449 µs, cleanup passed.
Automatic Ubuntu return per operator convention. No pending GRUB
entry, matched menu, EFI payload, Ubuntu loaders and recovery.
Only .srvros/meta changed among existing USB files. Calibrated 100 Hz
tick, both SSD engine samples running without active commands, Wi-Fi
fenced, translation off, GPU initialization writes, retirement and
grant zero. No production or hardware changes. Do not rearm.

The original collector rejected the shared pro121-guard tag. The
native GPU wake comparison emits eleven named records before the
desktop appends its numeric interval. Fixed both host readers and
replayed the original archive without modifying the diagnostic.
Boot and exit wake checks agree. Previous diagonal and sustained VM
receipts reproduced. Local `python3 -I -B collect.py` in
`../hardware-macbookpro12-1/sustain-e4ab021673b81a78/` passed.
Exit SHA-256 `481fe81d9d9fe049800d1f314bd497e2380be5d1658446c72d9c3c6e16e439d2`.
Result SHA-256 `95ef3470e2cc089e67fa89972c8360c4b16f6b50cda671439310041e38e75fc6`.

Operator reported substantial improvement and possible tearing at drag
onset. Kernel and desktop agreed on 2471061984 bytes across 754 frames.
Guard interval 15092891 µs, no pending retries, incomplete writes or
truncation. All 16 stops completed. First 96 automatic and 16 manual
updates had no measured vertical band or strip intersections. The first
manual write covered rows 308–1087, starting at scanline 1104 after
4132 µs of deferral. The sampling does not establish visible pixels.

| Interval | Rectangles | Retries | Size fallback | Strips | Strip intersections |
| --- | ---: | ---: | ---: | ---: | ---: |
| Startup | 10 | 2 | 4 | 761 | 5 |
| Detailed | 170 | 111 | 0 | 6721 | 0 |
| Sustained | 589 | 454 | 46 | 32001 | 55 |

No wait-limit fallbacks, unknown brackets, flagged stale launches or
admitted copy overruns. The 587 later motion updates spanned 8755970 µs.
Mean poll through ordering 9.795 ms, including 4.659 ms composition
and 5.119 ms upload plus waiting. Peak 16.014 ms. Queue latest mean
205 µs over 651 samples, separately measured. No Help drag release
was recorded before shutdown. Last motion ended 15101 µs before
guard close. Native release coverage remains unverified.

Size fallback is the leading candidate for remaining exposure. The
aggregates cannot associate hits with specific rectangles or date a
visible tear. Next isolate by launch decision and time since press,
record bounded examples of affected geometry and distinguish release
from desktop shutdown before considering any larger limits.

Host validation passed after rebuilding missing test adapters via
`make -j2 test-pro121-wake`. All 56 Python tests passed across wake,
i915, presentation, timing and one-shot handling.

### 2026-12-22 · Oversize attribution scope

From 4b813dae1, main inspected at 3a3620a91. Matched UI 4c05fc09c,
Apps 0f24b0aac and ports d1868d112. Trace the Pro diagnostic only.
Join desktop capture starts, drag displacements and releases to each
physical rectangle and its scanline decision, separating height, area
and combined limits from wait exhaustion and admitted copies. Keep
the launch policy, live owner checks, production scheduling and all
device safeguards unchanged. Test on the host and disposable Q35 VM.

### Drag reversal analysis, validation and native handoff

Help's 506×376 logical frame includes a 6×8 damage extension. For
overlapping, unclipped positions the old/new bounding box at scale 2
has physical dimensions 1024+2|dx| by 768+2|dy| for a logical move.
This alone exceeds 832 rows above 32 vertical pixels. At zero vertical
travel, 113 horizontal pixels reach exactly 960000 pixels. At 24
vertical pixels the horizontal maximum falls to 76. Direction alone
does not change the dimensions. Cursor, intermediate positions and
other overlapping damage can enlarge the actual region. Replay of the
first 16 drag updates of each completed wide, launch, diagonal and
sustained trial matched the old/new box in all 64 cases, all within
the current limits. Prior sustained counters cannot localize the 46
later oversize updates.

Diagnostic source dbc56c699. Each completed rectangle has an ordinal,
geometry, first probe time, final line, action, retry count, duration,
hit and unknown counts. Desktop input batches reference the actual
upload range across retries. Counters and sample strips check the join.
Both new RAM logs are bounded to 1536 records. Dropped records invalidate
attribution without disabling scheduling. Report after the desktop loop.
First displacement is classified per press. A rapid reversal requires
opposite motion on an axis with at least 4 logical pixels in each
direction and at most 75 ms between significant polls. Early covers
other moves within 100 ms of the press. These are analysis thresholds
on observed batches, not hardware event rates or scheduling changes.

41 host tests passed. ASan/UBSan fixture passed 16460 prior phases
and 6584 additional geometry/phase cases using synthetic strip timing.
Built make pro121-launch, staged via tools/pro121_coop_stage.py --launch
and passed tools/pro121_defer_smoke.py d79cb49ffae5e192 --launch.
Q35 refused physical probes. Four presses and releases, 64 moves
including 27 rapid reversals. All matched the window box.

| Logical step | Physical redraw | Limit exceeded | Rapid reversals |
| --- | --- | --- | ---: |
| 96 × 24 | 1216 × 816 | Area | 7 |
| 40 × 34 | 1104 × 836 | Height | 6 |
| 64 × 36 | 1152 × 840 | Both | 7 |
| 64 × 16 | 1152 × 800 | Neither | 7 |

The VM used synthetic retries for all 206 rectangles. Match across
11061 strips and 695062208 bytes. No native timing credit. Saved,
unmounted and reset automatically. Reproduced the receipt exactly and
rejected six mutated traces.

- Kernel SHA-256 `74eba213dd5278e590e1eb575d151f4edbfc7349dc54ab4cedda9ce895e6a601`
- Initramfs SHA-256 `1558447b868ec85e03414e77657ae7a825d25afdf6ba7a338d0213811eb6adce`
- VM receipt SHA-256 `12e5230d71c95aed5179bcdc106f0da91f5c99d838aaa4c0b30bc783f48ea0a4`
- Launch manifest SHA-256 `bbb31f4a8b97f717845a0108f0f9725105e92f8d558b0af5f9c39d27ebd04c92`

Local `../hardware-macbookpro12-1/turn-d79cb49ffae5e192/`.
Dry run verified Ubuntu boot 064427c8-3074-45a7-937b-7fda337978e4,
USB 8ADF-57E0 (487 files), EFI 8021-69D8, Ubuntu, current 67797f99737744c2,
previous f9cbab44a38847a8 and exFAT inspector. Known GRUB warnings,
direct next_entry empty. No install or boot selection yet. Use
`sudo python3 -I launch.py --run` for one diagnostic boot. After
the sweeps, drag Help by its title bar with fast diagonal changes,
release and repeat away from screen edges. Wait for Ubuntu. Collect
with `python3 -I -B collect.py` and compare scan.turn groups, batches,
hits, sizes, outside records, release and visible behavior.

### 2026-12-22 · Native drag size attribution d79cb49ffae5e192

Returned automatically to Ubuntu c71f8dab-11d2-42c7-add7-6765f447086c.
Collected USB 8ADF-57E0 session-000663458564f8d1-00 for the staged
dbc56c699 build. Normal desktop return after 15,002,686 µs, status 0,
safe exit, power quiesced and cleanup complete. Recovery and workspace
checks passed. Only .srvros/meta changed among existing files. GRUB
lookup warnings persisted, direct next_entry empty. Tick stayed at
100 Hz. No GPU writes in the ownership probe, retirement or grant.
Both SSD observations showed running engines without active commands.
Translation remained off and Wi-Fi fenced. No change to PSR or USB timing.

Operator saw mostly tear-free movement with some tears on large drags.
815 frames, 847 rectangles and 2,372,959,456 bytes reconciled. No dropped
records. All 96 automated moves and 16 stops were clean. Of 564 manual
batches, 562 moved the window. Two first displacements and one intervening
release were captured. Final release was not observed before automatic exit.

| Movement | Moves | Over limit | Moves with overlap | Intersecting strips |
| --- | ---: | ---: | ---: | ---: |
| First displacement | 2 | 0 | 0 | 0 |
| Rapid reversal | 97 | 15 | 12 | 17 |
| Other ongoing movement | 463 | 45 | 34 | 40 |
| Total | 562 | 60 | 46 | 57 |

All 502 within-limit moves had zero measured overlap. All 57 drag
intersections were on ordinary copies after size fallback. Four startup
intersections were outside the drag. Strip intersections measure exposure
to tearing and cannot count visible tears. Both starts fit, but two
starts and no additional early movements give limited evidence on initiation.

All 60 oversized moves wrote exactly one rectangle matching the bounding
box of the old and new window with shadow. No excess cursor damage.
At 2× scale a vertical step of 33 logical pixels alone takes the 768-row
box past 832 rows. Of the 60, 24 exceeded only 960,000 pixels (16 with
overlap), 20 exceeded only height (17 with overlap) and 16 exceeded
both (13 with overlap). Largest was 1316 × 866 after (+146, −49),
1,139,656 pixels in 1,584 µs. Tallest was 1232 × 910. Sustained phase
had 414 retries, peak wait 9,832 µs, no wait-limit fallback, stale,
unknown or overrun. The existing wait budget is already close to binding.

Replayed the VM and native receipts locally with replay-turn.py. For
the 60 zero-retry fallbacks, used recorded launch lines, coherent probes,
5 µs probe charge, existing guards and an illustrative 1,800 µs copy
reserve. Three immediate opportunities, 56 initial waits of 163–9,958 µs
(median 4,385.5 µs), including all 46 moves with overlap. Rectangle 298
had no observed overlap and would request 10,182 µs, exceeding the cap.
At 910 rows, 124 of 1,646 possible lines exceed the available wait.
Replay holds later inputs and phases fixed and cannot verify dispatch,
second checks, copy duration under load or visible improvement.

Next candidate is a diagnostic-only larger tier up to 1,150,000 pixels
and 912 rows with a 1,800 µs reserve. Test phase boundaries and late
retries first. Retain scanline revalidation, 10 ms total wait cap and
fallback. No policy change or additional boot staged on return.

Local evidence in the handoff directory above, SHA-256

- exit.log `2b8ca2e46a6f8a303050fa1bce38bc9051ef5668fba5bbc7764462aa42ca1c7c`
- return.json `513452275bf71c8bb91e295c2cfa098a51ebd81c2da9a65e6ff97209fe932db5`
- oversize.csv `81faa2799b9f3338a3100abcbae7b5121a58b1ff8e51d2ea6060268e0bb0de54`

### 2026-12-22 · Large drag diagnostic scope

Starting at 4b136a5f8 on device/macbookpro12-1/scanout-transfer.
Fetched origin/main f27de946c, no intervening Pro launch changes.
Use the previous trial's pins for a controlled comparison. Extend only
the Pro launch diagnostic, paired desktop, evidence checks and fixtures.
Preserve the original small-copy reserve, retry bounds and fallback.
Exercise the new range automatically, then compare large title-bar drags
and reversals. No production scheduling, 100 Hz tick, USB timing, SSD,
Wi-Fi, PSR, GPU reset, retirement or VT-d changes.

### Large copy limits and replay

The launch diagnostic keeps the 1,650 µs allowance for rectangles up to
960,000 pixels and 832 rows. Above either threshold it reserves 1,800 µs
through ordering up to 1,150,000 pixels and 912 rows, inclusive. Both use
20 µs setup, the shortest modeled line period, one quantization line and
eight guard lines on each side. Fresh checks on retry, eight retries and
the 10 ms wait budget remain. An unschedulable phase or larger extent can
still use ordinary copying. No guarantee of tear-free presentation.
The final 24 automated steps now cover 1224 × 908 physical pixels.
The detailed receipt checks each launch. Later receipts check the final
line and per-size overrun totals but cannot prove earlier probe coherence.

Matched Pro source ebb3cddbe, SrvrUI 4c05fc09c, SrvrApps 0f24b0aac,
SrvrPorts d1868d112. 46 host tests passed. ASan/UBSan fixture passed
32,920 phases including full-reserve synthetic strip timing, 6,584 Q35
geometry phases, late and incoherent retries, rejection of changed damage,
and overrun checks at both boundaries. Replayed the previous 60 native
fallbacks through the host fixture. Three immediate, 56 delayed, one wait
limit. These are fixed-input simulations. Prior native and VM receipts
still reproduced. Local checks in ../hardware-macbookpro12-1/large-check-FJTp7y/.

Two stage attempts refused a missing contiguous kernel tag. The optimized
logger split both the short and extended tags. Prevented inlining for
post-measurement launch reporting only. Kept both stage and receipt
checks. First Q35 run (build/review/auto-121-1798000824279725255) ended
cleanly but failed coverage. Only 14 of 16 large moves were recorded in
the last gesture. Retried the unchanged release and assertions.

### Large drag one-shot handoff 51dbc941efb05478

Exact-stage Q35 repeat passed (build/review/auto-121-1798000876774920637).
Four presses and releases, 58 observed moves including 19 reversals.
16 manual rectangles in the new tier. Both first displacements and
reversals covered fitting, area, height and combined cases. 199 rectangles
each retried once in control mode, 7,481 detailed strips, 720,405,696
bytes across all intervals. No dropped records. Physical probes refused,
save, unmount and automatic reset verified. Matched the archived receipt
and rejected six corruptions. No native timing or visibility credit.

- Kernel SHA-256 `7bb3c4a52c48ed4ec6d19a152e99f93789c6f8c3739a007c31b8a237775545f1`
- Initramfs SHA-256 `28c8023b8983164f1be4aaf8230b5b07d793a0c27f81067ecd3a205ddfbf7e2c`
- VM receipt SHA-256 `ab6c4ae0b9eff43380404a4d1eeb60528cf1cadce6ae3f2d0cf9befd2b3ff0bd`
- Launch manifest SHA-256 `cebf1e2d7b9abafddb5ba7ead755e8c5009eba2374897816aec57936917ae74f`

Local `../hardware-macbookpro12-1/large-51dbc941efb05478/`.
Dry run on Ubuntu c71f8dab-11d2-42c7-add7-6765f447086c verified the Pro,
USB 8ADF-57E0 (490 files), EFI 8021-69D8, Ubuntu, current 67797f99737744c2,
previous f9cbab44a38847a8 and exFAT inspector. Known GRUB lookup warnings.
Direct next_entry empty. No installation or boot selection yet.
Run `sudo python3 -I launch.py --run` in that directory for one trial.
After the sweeps use fast diagonal title-bar drags with reversals,
release and repeat, then release at the prompt and wait for Ubuntu.
Collect with `python3 -I -B collect.py`. Compare scan.turn.large_drag,
phase overruns, size and wait fallbacks, overlaps and observed lag
against d79cb49ffae5e192. Keep standard and recovery images intact.

### 2026-12-23 · Large drag native return 51dbc941efb05478

Operator saw no tearing. Automatic Ubuntu return from the launch recorded
on 190642ac-5a95-4a89-9694-5f9bd758f994 to aea7eac3-d4e4-4212-97da-ffacbc056ceb.
Verified release, USB 8ADF-57E0 session-00066350386862b8-00, Ubuntu, EFI,
standard and recovery payloads. Only .srvros/meta changed among existing
files. Known GRUB lookup warnings, direct next_entry empty. Normal exit
after 15,002,788 µs, status 0, safe, power quiesced and cleanup complete.
Calibrated 100 Hz, graphics scan valid and clean, GPU ownership probe
writes=0 retire=0 grant=0. Two SSD observations with engines running and
no active commands. Translation off, Wi-Fi fenced. No changes to PSR,
production scheduling, USB timing or hardware policy.

711 frames, 764 rectangles, 2,357,559,424 bytes and all 530 manual
batches accounted for. Both presses and releases captured. Final batch
combined movement with release before ordering completed, explaining
released_after_motion=false. All 96 automatic movements including the
24 larger steps, 16 stops and first 16 manual moves had zero observed
overlap. Automatic move 80 hit the wait limit. The two other wait-limit
fallbacks occurred during manual dragging. None intersected scanout.
No unknown strips, stale launches or admitted overruns in any phase.

| Manual movement by largest required tier | Moves | With overlap | Intersecting strips |
| --- | ---: | ---: | ---: |
| Original | 382 | 0 | 0 |
| Newly covered | 120 | 0 | 0 |
| Above both tiers | 26 | 20 | 24 |
| Total | 528 | 20 | 24 |

Overlap-free manual movements rose from 516/562 (91.8%) to 508/528
(96.2%) on different input traces. In the new size range the previous
run had 46/60 movements with overlap. This time 119 of 120 were admitted,
one reached the wait limit, 108 retries total and peak write 1,582 µs.
The operator's visual result and strip intersections measure different
things. All 24 drag intersections came from ordinary size fallback.
Five additional intersections were during startup.

Of 128 rapid reversals nine were oversized and seven showed overlap.
Both starts were clean. 25/26 oversize rectangles matched the window
bounds. Rectangle 422 was larger, crossing the area limit. Tallest was
1,034 rows. Largest was 1630 × 980 after a (−303, +106) logical step,
taking 2,153 µs. Five exceeded 1,800 µs. Sustained poll-to-order mean
10.29 ms, peak 16.12 ms over 512 moves, versus 9.51 and 15.79 ms before.
Peak wait 9,992 µs. No end-to-end latency claim.

Local compare.py reproduced both native and VM receipts. A hypothetical
1,600,000 pixel, 1,040 row tier with 2,400 µs reserve, coherent 5 µs
probe and unchanged guards gave 24 possible initial waits, including all
20 overlapping moves, one immediate and one over cap (436). At 1,040
rows 313/1,646 phases exceed the 10 ms allowance. Fixed-input replay
cannot predict later scanlines or input coalescing. Test responsiveness
and fallback under repeated large movements in simulation before widening
coverage. No further trial armed.

- exit.log SHA-256 `900a27b138d41a0508874f2950584f59075b4ef1a119805657040111f841dc88`
- return.json SHA-256 `788add44ba24c6ad5190663ce29ad8b802d4d6b0b1576766134c6231d20a7066`
- oversize.csv SHA-256 `7ef4a523cf88c2285373d6267a9c386585df44e4215557e457d3dd380ea702d5`

### 2026-12-23 · Extreme drag simulation scope

From 3e0cc3087, fetched origin/main 703cf65de. No intervening Pro
launch changes. Host tools and tests only. Compare the current two
allowances with a third covering up to 1,600,000 pixels and 1,040 rows
at 2,400 µs. Use the 51dbc941efb05478 receipt, phase sweeps and repeated
reversals to check copy exposure, fallback, accumulated delay, coalescing
and final positioning. Keep the existing wait cap. No guest, production,
timer, USB, PSR, GPU, VT-d, SSD, Wi-Fi or boot changes.

### 2026-12-23 · Third copy allowance in RAM

Run `python3 -B tools/pro121_extreme.py PATH/exit.log` on the archived
51dbc941efb05478 session above. The tool verifies the log hash and
replays the native receipt. Local simulation.json SHA-256
`7e30b47795ad2c9f3101e1da349d42d6aeb5c4fc2a091ea3a4522acff8e90495`.
The 52 host tests passed. The C fixture uses the diagnostic desktop
retry loop, kernel delay calculation and strip classifier with a fake
clock and a host-only third budget. Python and ASan/UBSan C agreed
across 44,442 cases at nominal and ±0.2% line periods. 29,730 admitted,
4,836 wait limits and 9,876 size fallbacks. No admitted strip overlap.
Also tested failed probes, late delivery, a queued burst and final state.

Of 26 recorded size fallbacks, the proposed tier at 10 ms gave one
immediate copy, 24 delayed and one ordinary fallback. All 20 moves with
recorded overlaps had a modeled opening. The fixed replay produced
zero overlapping moves, versus 20 with the existing policy and three
with a 6 ms cap on the third tier. C agreed on the 25 admissions and
one limit. The model uses uniform strip cost and a 5 µs coherent probe.
Largest measured write 2,153 µs, leaving 247 µs. Scaling the recorded
durations up by 10% gave no overruns. At +12%, +15% and +25% there
were respectively one, two and three. Count overruns as failures even
if no strip intersection is detected.

For the moving-clock comparison use each gesture's observed poll times
and window positions as arrivals across 32 starting phases each. Merge
queued positions up to 32 at a time. Recompute the window union after
each wait. Observed medians on single exact boxes give 4,795 µs from
poll to first probe and 1,388 µs per megapixel. Excludes cursor and
other damage, raw input before polling, real scheduling and panel latency.
Timing below is from latest modeled target to copy completion on drawn
updates. The adaptive variant subtracts queue age, preparation time and
the new reserve from one frame period before offering up to 10 ms.
Only the new tier varies between policies.

| Policy | Draws | Overlapping draws | Merged targets | Mean µs | P95 µs |
| --- | ---: | ---: | ---: | ---: | ---: |
| Existing | 16,896 | 379 | 0 | 9,353 | 15,151 |
| Third, 6 ms | 16,896 | 178 | 0 | 9,424 | 15,182 |
| Third, 10 ms | 16,879 | 2 | 17 | 9,652 | 15,370 |
| Adaptive | 16,894 | 27 | 2 | 9,591 | 15,294 |

Every simulated gesture ended in the requested position. Both 10 ms
and existing policies peaked at 15,283 µs to final position. Injecting
500 µs extra dispatch latency increased third-tier P95 to 17,689 µs,
with 65 merges and a peak elapsed wait of 10,495 µs. The cap bounds
requested waiting, not time lost to descheduling. Always resample.

Synthetic stress alternated a 303 × 106 logical step every 10 ms for
161 targets at 32 starting phases. With the third tier at 10 ms, 3,104
draws from 5,152 targets, 1,024 merged and 1,024 net-zero batches.
No modeled overlap, but P95 reached 25,359 µs. Adaptive preserved
5,152 draws with 2,050 overlaps and 15,708 µs P95. These stress
cases bound neither real event rates nor visible tearing.

Keep the third tier experimental. For a subsequent paired diagnostic,
measure actual wait, copy and overrun per tier, intermediate positions
and release latency under rapid reversals. Preserve current caps and
fallback. No guest changes, installation or boot selection.

### 2026-12-23 · Third tier diagnostic scope

Starting from a9308b9ad after reviewing origin/main 100879de8 and open
device work. Same matched dependencies as 51dbc941efb05478. Implement
the simulated 2,400 µs allowance up to 1,600,000 pixels and 1,040 rows
in the paired Pro launch diagnostic only. Preserve the first two tiers,
10 ms requested-wait limit, fresh scanline checks, eight retries and
ordinary fallback. Extend the automatic sweep, RAM timing evidence,
host verification, disposable Q35 checks and one-shot preparation.
No production, 100 Hz timer, USB timing, PSR, GPU ownership, reset,
retirement, VT-d, SSD or Wi-Fi changes. Do not arm a boot in preparation.

### 2026-12-23 · Third tier implementation and host checks

Launch profile only. Existing two allowances retain priority. The third
covers widths within the panel up to 1,600,000 pixels and 1,040 rows,
reserving 2,400 µs plus setup, quantization and both scanline guards.
Use the simulated 10 ms policy, without the adaptive variant. The last
six automated moves alternate the measured 303 × 106 logical displacement
and return to the grab point, with 1630 × 980 physical updates. The
previous six alternate horizontally to start that sequence at x=128.
All 16 stop checks remain. Report initial-to-final probe wait and final
probe duration per rectangle, and final position, poll, release detection
and ordered completion per manual batch. Release timing excludes time in
the device or input queue. Reconcile sampled launches, phase maxima,
sustained totals and release ordering. Preserve legacy receipt parsing.

Source 49e550148 with SrvrApps 0f24b0aac, SrvrUI 4c05fc09c, SrvrPorts
d1868d112. Host ASan/UBSan launch fixture passed 42,796 phase cases,
6,584 additional drag phases, late and incoherent retries, changed
geometry, wait, size and overrun boundaries. All 26 previous size
fallbacks matched independent first hints. One immediate, 24 delayed,
one wait limit (10,862 µs requested). Reproduced both previous VM and
native receipts. Local check files in ../hardware-macbookpro12-1/extreme-check-ILvMRV/.

### 2026-12-23 · Third tier native handoff 74f190dec478afa0

55 host tests passed. Built make pro121-launch and staged via
tools/pro121_coop_stage.py --launch. Exact release passed
tools/pro121_defer_smoke.py 74f190dec478afa0 --launch on disposable
Q35 disks (build/review/auto-121-1798047155094777863). Verified 96
automatic movements, all 16 stops and six final 98-strip rectangles.
Four presses and releases, 62 observed manual movements including 25
rapid reversals. The VM recorded 16 small, 16 large and 30 third-tier
manual copies. Every tier appeared on a first move and on a reversal.
206 total rectangles, 7,172 detailed strips, 744,598,656 bytes and
no dropped records. VM forced a retry per rectangle and refused physical
probes. Saved, unmounted and reset cleanly. Reproduced receipt and
rejected eight corrupted traces. No native timing or visibility claims.

- Kernel SHA-256 `08e0d3c6a470decfa7195429530beb1c0e537df0af3f47e42626cce6b230810c`
- Initramfs SHA-256 `6927daccfbac35a999cec326ee202d1914e211678c998b3c31707fb92afb8d1d`
- VM receipt SHA-256 `c952da17d8d6d701338d0ae869a6ad245f8077b76080d683d103bfb757e59b8b`
- Launch manifest SHA-256 `c7baf5ce91a964984720cfe5a6c13b0e5bc3a4d24b9d8573b89706f0e2888f48`

Local `../hardware-macbookpro12-1/extreme-74f190dec478afa0/`.
Dry run verified Ubuntu aea7eac3-d4e4-4212-97da-ffacbc056ceb, host,
EFI 8021-69D8, current 67797f99737744c2, previous f9cbab44a38847a8,
Ubuntu loaders, exFAT inspector and USB 8ADF-57E0 (493 files).
Known GRUB device lookup warnings. Direct next_entry empty. No install
or boot change yet. Use `sudo python3 -I launch.py --run` in that
directory for a single boot. Watch Help, drag far diagonally at the
prompt, reverse, release and repeat. Let go at the release cue and
wait for Ubuntu. Run `python3 -I -B collect.py` in the same directory.
Compare scan.turn.tiers, release_us, positions, phase maxima, limits
and intersections with the 51dbc941efb05478 baseline. Record operator
observations of tearing, stutter and motion after release.

### 2026-12-23 · Native third tier return 74f190dec478afa0

Operator reported good visual results. Automatic Ubuntu return from
aea7eac3-d4e4-4212-97da-ffacbc056ceb to 22e39a30-73a2-4f25-9e72-efad7a8f5884.
Collected USB 8ADF-57E0 session-0006635084492020-00 for source 49e550148.
Current, recovery, Ubuntu loaders, menu and release verified. Known
GRUB warnings, direct next_entry empty. Only .srvros/meta changed among
existing files. Normal exit after 15,002,794 µs, status 0, safe return,
power quiesced and cleanup complete. Calibrated 100 Hz. Graphics scan
clean, ownership probe writes=0 retire=0 grant=0, two SSD observations
running without active commands, translation off, Wi-Fi fenced. No
production, USB timing, PSR, GPU reset or ownership changes.

All 96 automatic moves including the final six 1630 × 980 copies were
admitted with zero overlap. All 16 stops verified. Final six launch to
ordering times 2,153–2,197 µs. 670 frames, 784 rectangles, 2,147,780,720
bytes, 414 manual batches, no dropped records. Zero stale admissions,
copy overruns or unknown strips. One startup intersection outside dragging.

| Largest allowance needed per manual movement | Moves | Moves with overlap |
| --- | ---: | ---: |
| 1,650 µs | 198 | 0 |
| 1,800 µs | 114 | 0 |
| 2,400 µs | 88 | 0 |
| Beyond size limit | 13 | 9 |

404/413 (97.8%) manual movements without measured overlap. Previous
508/528 (96.2%) on a different trace. In the newly covered range,
previously 20/26 with overlap, now 0/88. Of 88 third-tier rectangles
87 admitted, one wait limit, 82 retries, longest physical write 2,194 µs,
peak wait including final probe 9,139 µs. One second-tier wait limit.
Neither limit intersected scanout. All 13 drag strip intersections came
from area fallback beyond 1,600,000 pixels. Largest 1,940,864 pixels,
longest fallback 2,619 µs. Overlaps indicate exposure, not visible tears.
Of 124 rapid reversals two overlapped, both on area fallback.

Poll to ordered completion across 413 manual movements averaged 10,566 µs,
P95 15,380 µs, peak 18,928 µs. Sustained mean 10,596 µs versus 10,287 µs
previously. One release observed with final motion, logical (426,205),
ordered 10,526 µs after detection. This excludes device and queue time.

The 10 ms requested wait bound is per rectangle. Peak update 304 used
six rectangles. Waits of 8,037 µs on 606 and 3,929 µs on a 96 × 96
rectangle (608) added to 11,966 µs. Separately, rectangle 613 had one
retry with elapsed wait 10,677 µs, fresh sample at line 1320 and total
update time 16,568 µs. Sustained logging cannot separate requested
delay from late dispatch. Neither update overlapped. Before broadening
desktop use, model a shared wait allowance across a complete presentation
and measure requested versus elapsed waits. Retain ordinary fallback.

Local analyze-return.py reproduced both native and VM receipts from
this and the previous run. No further trial armed.

- exit.log SHA-256 `bb842c273df544f5496dd6ce80195c96eddc9a8511e336a6da6dacb19b9685bc`
- return.json SHA-256 `7d201280954e4f21dffe88e81744e57a4d77682299b06a5f3691dddf47d1eb0f`
- manual.csv SHA-256 `698c34b85b5ca40dc94c9bac406cbecbfe9aaad29a9a288ac0d4b7c63bb70613`

### 2026-12-23 · Shared wait diagnostic scope

From e2492de6a after fetching origin/main f70857f9c and reviewing
open device work. Keep the exact previous pin set. Bound requested
waiting to 10,000 µs across one frozen desktop presentation including
all rectangles. Keep per-copy scanline checks, size tiers, retry and
fallback rules. Validate the prior multi-rectangle outlier, a delayed
return and accounting at each new presentation. Changes confined to
the Pro launch diagnostic's desktop, blit control, receipt and host
and VM tests. No production scheduler, USB, tick, GPU ownership,
reset, retirement, PSR, VT-d, SSD or Wi-Fi changes. No reboot.

### 2026-12-23 · Shared update allowance implementation

Pro diagnostic only. For each desktop_present call, count the nonempty
physical clips, up to DESK_DAMAGE_MAX (16). Declare them once using an
owner-checked empty control command. Empty updates grant no waits.
Require completion of every strip in the declared group before accepting
a new declaration, measurement boundary or close. Desktop retry loops
share elapsed waiting and the 3,072 yield guard across all clips. Each
clip still requires a new scanline check after a hint, with eight retries
at most. Preserve ordinary copying on size or wait refusal.

Charge each completed rectangle the greater of its requested hints and
its measured first-to-final sample wait. Within a retry sequence use the
greater of hints already issued and elapsed time through the new probe.
No double charging, refunds on early retries, or renewal after a late
wake. Composition and actual writes are outside the wait allowance.
Descheduling can still make elapsed time longer than 10 ms. This
limits requested waits. Actual frame duration can exceed that limit.

The receipt adds a countdown and total requested delay per rectangle,
matching detailed retry samples and verifying group boundaries across
automatic moves, manual batches and measurement phases. Reject partial
groups and overspending. Preserve older receipts. In Q35 the first
clip of a multi-rectangle presentation gets a synthetic 6,000 µs hint.
The remaining clips would each require another 6,000 µs and must
complete without a second hint. Singletons use 100 µs.

The six-clip host case uses the prior 8,037 µs elapsed wait with
synthetic conflict phases. Only 1,963 µs remains, so a subsequent
conflict falls back and all six clips finish. A separate injected
10,677 µs return admits a fresh safe line and denies any further wait
on a conflicting second clip. Exact native initial scanlines were not
available in the sustained log. Replayed both preceding native and VM
receipts. Local checks in ../hardware-macbookpro12-1/shared-check-J7iF3l/.

### 2026-12-23 · Shared wait verification and one-shot handoff

Matched guest source 1c4bc8b5d, SrvrApps 0f24b0aac, SrvrUI 4c05fc09c,
SrvrPorts d1868d112. 57 host tests passed. ASan/UBSan launch fixture
passed 42,796 phases, 6,584 additional drag geometry phases and replay
of all 26 previous size fallbacks. The additional host-only three-clip
case granted two short waits and denied the third while completing all
copies. Also checked early retries with a frozen clock, invalid declarations,
phase changes, missing rectangles, late delivery, all 16 clips, reset on
the following presentation and receipt mutation.

Built make pro121-launch, staged via tools/pro121_coop_stage.py --launch
and passed tools/pro121_defer_smoke.py 657db170cfac1958 --launch with
disposable Q35 disks (build/review/auto-121-1798049863609081528).
187 updates reconciled with 187 frames. 172 singletons, ten pairs and
five triples. 207 total rectangles, 187 synthetic retries, maximum
6,000 µs requested and 8,357 µs measured waiting per update. No late
groups. All 96 automatic steps, 16 stops, four manual grabs and releases,
64 manual movements and 28 reversals. 7,172 detailed strips and
750,680,960 bytes across the session. Exact receipt replayed and 12
corruptions rejected. VM refused physical probes, saved, unmounted
and reset. Native responsiveness and tearing remain untested.

- Kernel SHA-256 `ecb38808028a41aa968cd687f7f7b0abe9b829f4a40cbb75b20b52745ecdaac6`
- Initramfs SHA-256 `66c3a1c99b6b700c3350b41f1a112acbc76a817c747d75f5ba079def836935cd`
- VM receipt SHA-256 `2ca8d02aa9b897ddea22bb2d0efc517c54b2a50d5394347e720916320bf8b5e1`
- Launch manifest SHA-256 `91620f4a9d0813a7016846520ba472656c807f42617ef868938347492bb75438`

Local `../hardware-macbookpro12-1/shared-657db170cfac1958/`.
Dry run on Ubuntu 22e39a30-73a2-4f25-9e72-efad7a8f5884 verified the Pro,
USB 8ADF-57E0 (496 files), EFI 8021-69D8, current 67797f99737744c2,
previous f9cbab44a38847a8, Ubuntu and the exFAT inspector. Known GRUB
lookup warnings, direct next_entry empty. No install or boot selection.
For one native run use `sudo python3 -I launch.py --run` in the directory.
After the sweeps, drag Help far and fast including rapid diagonal reversals,
release and repeat. Let go at the release prompt and wait for Ubuntu.
Collect with `python3 -I -B collect.py`. Compare scan.turn.shared with
batch elapsed and release timing, checking all multi-rectangle updates
against the previous 74f190dec478afa0 run. Keep observed tearing separate
from strip intersections and late returns separate from excess requests.

### 2026-12-23 · Native shared wait trial

Release 657db170cfac1958 saved session-000663513c584fc3-00 and returned
automatically to Ubuntu. The operator reported smooth motion with no
visible tearing or lag. All 96 automatic movements and 16 stops completed.
The collector verified the trial, current and recovery payloads, Ubuntu
EFI, menu, new session, normal desktop exit and cleanup. No one-shot
pending. Only workspace metadata changed among existing files. Timer
target 100 Hz, scanline checks clean, GPU grant and retirement zero,
Wi-Fi fenced, translation off and both SSD observations running with
no active commands. No production or hardware policy changes.

All 739 presentations accounted for 901 rectangles, including 55
multi-rectangle updates. Maximum requested wait 9,999 µs, maximum
measured wait 9,992 µs. No group exceeded 10 ms in this run. Of 48
multi-rectangle manual movements, nine waited on two rectangles and
three on three. On diagonal reversal 338 the first two waits consumed
1,149 + 7,998 µs. With 853 µs left, both remaining 96 × 96 rectangles
took the time-limit fallback. All four completed without overlap in
16,294 µs from poll. The allowance covers waiting only.

| Manual motion | Previous 74f190dec478afa0 | Shared 657db170cfac1958 |
| --- | ---: | ---: |
| Moves / reversals | 413 / 124 | 564 / 175 |
| Moves with measured waits above 10 ms | 2 | 0 |
| Peak summed wait on multi-rectangle moves (µs) | 11,966 | 9,992 |
| Mean / p95 / peak poll to ordered copy (µs) | 10,566 / 15,380 / 18,928 | 10,504 / 15,458 / 16,453 |
| Release to ordered copy (one sample each, µs) | 10,526 | 13,891 |
| Moves with strip intersections | 9 | 14 |

The two gestures differed. One release per run cannot establish a
latency trend. None of the 541 moves within the three size tiers had
a measured strip intersection. All 14 affected moves (22 strips) came
from the 23 oversized fallbacks above 1,600,000 pixels. One exceeded
1,040 rows too. The four other strip intersections occurred at startup.
Strip intersections indicate risk and do not establish visible tearing.
Keep the shared allowance in the diagnostic. Replay oversized damage
offline with conservative copy margins before expanding coverage.

Local compare-shared.py reproduced both native and VM receipts for both
releases. Evidence in ../hardware-macbookpro12-1/shared-657db170cfac1958/.

- exit.log SHA-256 `512b899d2b6b9e23c2564852cb8ba56ba678e8b9c20d005bb32607f017e1ffa9`
- return.json SHA-256 `064bdf18895105aeeea1d2f7ad14f89cf9880234d2a01225e7ef58e011c3edbb`
- manual.csv SHA-256 `588c35d513a67da565472f56c42293a2ad6ea92d7ac81ebb034928e55f18ae58`

### 2026-12-23 · Oversized drag replay scope

From 587639552 with origin/main f70857f9c. Host tools and tests only.
Replay all 23 oversized movements in the shared trial and check against
the previous 13. Compare area, height and copy-time limits, including
other rectangles in the same presentation, the 10 ms shared wait,
scanline phase, delayed retries and slower copies. Retain all three
current tiers and ordinary fallback. No guest, hardware or boot changes.

### 2026-12-23 · Fourth copy allowance in RAM

Run `python3 -B tools/pro121_oversize.py PATH/exit.log` on either
657db170cfac1958 or 74f190dec478afa0. The tool checks the SHA-256
and parses the native receipt. Both native and VM receipts replayed
with the previous compare-shared.py. All 36 oversized movements have
one oversized clip, no retries on any clip and known launch lines.
Four also include other damage. Retain measured poll-to-order costs,
shift subsequent clips by added waits and copy costs and debit each
clip against the same allowance. Assume coherent 5 µs probes, 5 µs
yields and uniform strip cost. The current model matched the presence
or absence of overlap on every recorded clip in these groups.

The candidate keeps all three smaller tiers. For additional sizes
through 1,850,000 pixels and 1,056 rows, reserve 3,000 µs plus the
existing setup and scanline guards. Keep fresh checks, eight retries,
10 ms shared allowance and ordinary fallback. At 1,800,000 pixels
and 1,040 rows one intersecting 1,042-row update still fell outside.
Raising height alone to 1,056 at that area covered 21/23. The larger
1,950,000-pixel alternative added only one prior nonintersecting copy.

| Recorded starting lines | Shared | Previous |
| --- | ---: | ---: |
| Oversized movements | 23 | 13 |
| Immediate / delayed / size fallback | 1 / 22 / 0 | 0 / 12 / 1 |
| Movements with overlap, original / candidate | 14 / 0 | 9 / 0 |
| Max requested / elapsed wait (µs) | 8,101 / 8,110 | 7,350 / 7,355 |
| Mean / p95 / peak poll to order (µs) | 11,016 / 13,243 / 15,567 | 11,910 / 14,810 / 14,810 |

The longest newly admitted measured copy took 2,493 µs, leaving
507 µs. At +20% oversized copy time there were zero reserve overruns.
At +25% five exceeded the reserve. With 500 µs of extra dispatch delay
per retry the latest peak rose to 16,067 µs. No overlap in either
fixed replay with this delay. Update 416 spent 3,825 µs before the
window and 1,295 µs before a later 96 × 96 copy.

Sweep all 1,646 offsets at nominal and ±0.2% line periods. Shift all
saved lines in a group together and advance subsequent probes for
added delays. Counts below are comparisons over equally weighted
synthetic phases, not estimates of how frequently a user sees tearing.

| Latest 23 × 4,938 cases | Current | Fourth, 10 ms | Fourth, 8.5 ms |
| --- | ---: | ---: | ---: |
| Groups with modeled strip intersections | 52,625 | 2,285 | 11,539 |
| Poll to order longer than one scan | 0 | 7,495 | 3 |
| P95 poll to order (µs) | 8,147 | 16,919 | 15,418 |

At 10 ms, 20,969/113,574 oversized copies hit the wait limit. No
admitted copy intersected or exceeded its reserve. Fallback remains
exposed. On the previous 64,194 cases, 28,787 groups with intersections
fell to 2,705. Each update starts independently. Future coalescing,
real scheduling and visible tearing remain unverified. Prefer 10 ms
for a diagnostic experiment and monitor slow frames, input backlog
and final release before considering wider use.

55 focused host tests passed. ASan/UBSan C and Python agreed on 29,628
boundary cases (10,887 admitted, 8,865 wait limits, 9,876 size refusals)
and all 36 original oversized clips. The fixture uses the desktop retry
loop and kernel delay, allowance and strip checks with a host-only tier.
A full extra scan after a wait landed on a safe line, while 8 ms of
extra delay landed inside the box. Both rechecked and neither waited
again. No native code, boot selection or hardware state changed.

Local reports in ../hardware-macbookpro12-1/oversize-check-w2Z4KU/.

- Shared SHA-256 `ef9932cbb07eaa5a107f1a7bdd9ce8e3e6095e31c1fa2f93865b520323584614`
- Previous SHA-256 `11d2300ad76c2aa31725929a60d7c29eeb950dae231b055727756bc4fa5c05c3`

### 2026-12-23 · Fourth tier diagnostic scope

From 85bbfea0b with origin/main f70857f9c and unchanged companion pins.
Extend the Pro launch diagnostic only through 1,850,000 pixels and
1,056 rows with a 3,000 µs reserve. Exercise both area and height during
the automatic sweep and retain the shared 10 ms allowance. Update the
host tests, evidence replay, stage pairing and Q35 coverage. Prepare
one guarded manual trial after exact-stage VM validation. No change to
production presentation, scheduling, 100 Hz tick, USB timing, PSR,
GPU reset or retirement, VT-d, SSD or Wi-Fi. No native boot requested.

### 2026-12-23 · Fourth tier VM and native handoff

Guest bb679fb54, SrvrApps 0f24b0aac, SrvrUI 4c05fc09c, SrvrPorts
d1868d112. Diagnostic only. Retain the original three budgets and
add 3,000 µs through 1,850,000 pixels and 1,056 rows with all existing
guards, rechecks, fallback and the shared 10 ms wait allowance.
Moves 91–92 retain a third-tier pair. Moves 93–96 exercise 1766 × 1030
and 1676 × 1042 in both directions before returning to (128,160).
Paired desktop and kernel markers required for staging and replay.

61 host tests passed. ASan/UBSan fixture passed 52,672 scanline cases,
including area, height, screen boundaries, late and incoherent samples,
overrun detection and an exhausted shared allowance. Replayed all 35
eligible prior size refusals, 34 delayed and one immediate. A separate
case checked the remaining 1888 × 1028 fallback. The previous two native
and VM results reproduce exactly.

Built make -j2 pro121-launch. Staged via tools/pro121_coop_stage.py
--launch and ran tools/pro121_defer_smoke.py 5867ae203e463aa4 --launch
on disposable disks. First run build/review/auto-121-1798051509779854517
saved and reset but failed sampled movement matching. Two events in
batch 9 returned to the starting position. The desktop logged the
redraw without advancing the 16 sampled displacements. The host reader
now verifies the preceding position, multiple events, timing, upload
and extent separately. This failure remains recorded. Its 30 sustained
movements also missed the required 32.

Unchanged repeat build/review/auto-121-1798051585865079076 passed before
the host reader fix and reproduces identically after it. 96 automatic
moves, 16 stops, all four fourth-tier control copies, four grabs and
releases, 64 manual displacements and 26 reversals. 186 presentations,
206 rectangles, 15 multi-rectangle groups, 186 synthetic retries,
7,242 detailed strips, 753,238,624 bytes overall. Peak request 6,000 µs.
Three elapsed waits exceeded 10 ms, peak 18,256 µs. Q35 refused physical
probes, saved, unmounted and reset. 13 altered receipts rejected.
VM timing and control copies cannot validate native scanout or lag.

- Kernel SHA-256 `7aa9e109c8cc435dd4bb2a5e8c807a6ffc225ab8282fc5c86ffc24a401422c6b`
- Initramfs SHA-256 `88d930b058a5f957d4778bc0241b718af9d049382380c3c52d6d2a3f5d015a88`
- VM receipt SHA-256 `83832563145834f5f659b42c8a9c37372df17e41dcf8cf19ae575fbe8ba5e755`
- Launch manifest SHA-256 `5d77a733fffb4712ff2d8448976c1e01ca25f5ddd863d900ef83e3886cf47dc2`

Local ../hardware-macbookpro12-1/fourth-5867ae203e463aa4/. Dry run
on Ubuntu 0383c7a7-1577-4663-88c0-2f2c1baf38e4 verified stage, VM
evidence, USB 8ADF-57E0 (499 files), EFI 8021-69D8, Ubuntu, current
67797f99737744c2, recovery f9cbab44a38847a8 and exFAT inspector.
Known GRUB lookup warning, direct next_entry empty. No install or reboot.

For one trial run `sudo python3 -I launch.py --run` there. Leave AC
and USB connected. Watch the last automatic reversals. At the prompt
drag Help rapidly over large diagonals, reverse, release and repeat.
Release at the cue and wait for Ubuntu. Collect with
`python3 -I -B collect.py`. Compare automatic and manual fourth-tier
admissions, strip intersections, time limits, overruns, shared waits,
queue delay and release timing with 657db170cfac1958. Separate any
sampled redraws from net movements. Record visible tearing and lag.

### 2026-12-23 · Native fourth tier return

Release 5867ae203e463aa4, session-000663519677c4da-00. The operator
reported smooth movement with no visible tearing or lag. Normal exit,
cleanup, save and automatic Ubuntu return. Verified the installed
payload, recovery, Ubuntu EFI, GRUB menu and USB archive. Only metadata
changed among prior workspace files. The one-shot entry is clear.
100 Hz timer target, clean scanline check, GPU grant and retirement
zero, Wi-Fi fenced, translation off and both SSD observations running
with no active commands. No new boot armed.

All 96 automatic movements and 16 stops completed. The four new
automatic jumps had three admissions and one wait refusal. Move 94
would have required 11,988 µs. Its whole window band intersected
scanout, but no individual copy strip intersected. The largest interval
from final probe to ordering in those four was 2,481 µs. Help returned
to (128,160). All 625 presentations reconciled with 933 rectangles,
including 145 multi-rectangle presentations. Peak requested wait
9,928 µs, measured 9,991 µs. No late groups, stale or uncertain
samples, or admitted copy overruns.

| Manual motion | Previous shared trial | Fourth tier |
| --- | ---: | ---: |
| Movements / reversals | 564 / 175 | 408 / 116 |
| Movements above size limits | 23 | 32 |
| Movements with strip intersections | 14 | 18 |
| Mean / p95 / peak poll to order (µs) | 10,504 / 15,458 / 16,453 | 10,212 / 15,248 / 17,507 |
| Latest trackpad event queue mean / peak (µs) | 162 / 10,094 | 238 / 10,279 |
| Release to order (one sample each, µs) | 13,891 | 11,079 |

All 376 in-range manual movements were free of measured intersections.
Of eight fourth-tier copies, seven were admitted and one reached the
wait limit. Peak write 2,423 µs. Update 355 waited 9,827 µs and took
17,507 µs from poll to order, the only manual update over one scan.
One grab and release with no separate same-position sampled redraw.
Gestures differed between trials. Queue and release statistics cannot
establish total input latency.

All 26 intersecting manual strips belonged to 18 oversized movements.
Of 32 size fallbacks, 10 exceeded height alone (six affected moves),
three exceeded area alone (one affected), 19 exceeded both (11 affected).
Four additional intersections at startup. These are exposure indicators.
Peak oversized copy 2,669,328 pixels and 3,646 µs. Nine size fallbacks
took over 3 ms. Keep ordinary fallback beyond qualified bounds.

Local compare-fourth.py reproduced both native and VM results for both
runs. A fixed-line screen with area unchanged, 3 ms reserve and 10 ms
shared allowance modeled openings for four of the six height-only
intersections at 1,104 rows and all six at 1,120 rows. One wait refusal
at each height. Modeled peaks 15,190 and 17,102 µs respectively. These
single-clip samples assume coherent probes and uniform strip costs.
Compare both heights across scanline phases and queued input before
changing the diagnostic. No production or hardware policy changes.

- exit.log SHA-256 `d8c49b010b551880f31f9c9b41b82c9d3fa9899e0dcf91847cdc01f22cc48c94`
- return.json SHA-256 `80c3a6801a8238ca92aebe05d776f81b8e9536784a213a7c2f71c0bbf3e4160d`
- manual.csv SHA-256 `6ea9f600a54f75514f955e172af62f1aa8ee02792cf2b0c55755b6df49c95a84`

### 2026-12-23 · Private graphics memory simulation scope

Starting at b5118ee20, checked against origin/main 1938b55b6. Connect
the Pro host desktop fixture to the existing scanout interval registry.
Model both 4,160-page slots, partial GGTT pages and checked cleanup.
Scope is the host test tools and their Makefile rule. Next checkpoint
is host rotation, fault injection and Air regressions. No native grants,
driver changes, boot staging or physical testing.

#### Two private graphics memory reservations in the host desktop

The [Pro host adapter](../../tools/pro121_graphics_memory.h) now holds
two separate driver intervals and full-length child loans in
[scanout_space](../../kernel/src/scanout_space.c). The inherited 34 MiB
fence stays registered. Both temporary grants are explicit simulation
inputs. No scratch or repeated entry grants ownership. The model checks
the original objects, serials, display epoch, root and pinned display
token. The loans block overlapping borrowers and early parent release.

The 0x20000000 and 0x22000000 GPU addresses each cover 4,160 pages.
Each uses nine synthetic 4 KiB GGTT views. Only 64 entries in the ninth
are writable by the adapter. It checks view identity, root, writable
access and modeled UC table / WB RAM attributes. Six disjoint backing
runs total 32.5 MiB. Before filling RAM and before freeing it, the
shared Broadwell alias checker scans all 1,048,576 entries for each run.
The shared GPU-only entry planner and checked exchange operate on RAM.
Simulated translation state changes separately from the table. Clean
release requires return to the original, completed display retirement,
both restored vectors and a matching translation for every page.

Run `make test-pro121-private-desktop`. Modes 0–27 now exercise the
adapter. The new cases cover these boundaries.

| Mode | Expected result |
|---|---|
| 28 | Unwind all 28 acquisition failure positions. Refuse grant conflicts, stale loans, aliased backing, overlapping physical spans and all 896 neighboring entries. |
| 29 | Lose the second slot's ninth view after the first frame. Stop before another tile copy or plane arm and retain both slots. |
| 30 | Simulate reported invalidation completion with the last translation still private. Refuse disposal despite restored PTEs. |
| 31 | Add an external alias after restoration. Refuse release until the test removes that alias and the full check passes again. |

The [Pro private RAM diagnostic](../../kernel/src/drivers/pro121_private.inc)
uses allocations above 4 GiB. The [shared planner](../../kernel/diagnostics/intel_bdw_ggtt.c)
accepts only low physical addresses. The desktop fixture deliberately
uses synthetic low spans and refuses a span straddling 4 GiB. No address
is truncated. A native adapter would need separately qualified backing
and cache policy, continuous firmware, engine and DMA exclusion, and
independent proof of translation and reader retirement. The full-table
sweeps and simulated invalidation provide no such hardware evidence.

Host validation passed on 2026-12-23. All 32 Pro desktop modes passed,
including 33,280 interruptions before and after individual bind and
restore stores and 32 moving frames with full pixel and previous-front
comparisons. Both 22-mode Air desktop suites, desktop boot and drag
checks, the Pro private RAM, single-flip ownership, original-plus-one,
reader and reader event tests, Broadwell surface and scanout space tests
passed. Normal Pro refusal and freestanding exclusion passed. GCC
AddressSanitizer and UndefinedBehaviorSanitizer with leak detection
passed modes 0, 6, 7 and 23–31. No guest or native run. Hardware grants
remain zero and no boot, kernel or device policy changed.

### 2026-12-23 · High physical addressing simulation scope

Starting at a77967573 with origin/main d5f17b616 inspected. Exercise
the Pro allocator's [4 GiB, 512 GiB) physical range in both simulated
desktop slots. Scope is the shared Broadwell GGTT planner and alias
walker internals, host-only entry points, Pro host fixtures and their
Makefile rules. Preserve the low-address production APIs and native
refusal. Compare the allocator rehearsal against the desktop encoding,
then check boundary errors, aliasing, full rotation and recovery. No
changes to either Air desktop, physical driver policy or boot state.

#### Simulated high backing for both desktop slots

The two GPU addresses remain 0x20000000 and 0x22000000. The
[host-only planner](../../kernel/diagnostics/intel_bdw_ggtt.c) checks
the complete 4,160-page GPU span against the aperture and final guard
separately from the physical address of each 4 KiB page. The shared
entry and alias-checking internals accept an explicit physical ceiling.
The ordinary entry points keep the 4 GiB ceiling. Only the Pro host
model admits aligned RAM from 4 GiB up to the exclusive 39-bit limit.
The low present bit in the RAM rehearsal remains a simulated marker.

Both fixtures use the [same synthetic allocator responses](../../tools/pro121_high_ram.h).
The allocator test checks every held physical page against the original
Pro pair rehearsal and the new planner. The desktop independently
resolves a cached physical translation to a backing allocation before
checking pixels. Both slots intentionally include pages with equal low
32 bits. Tests exercise the first and last permitted pages, all 127
nonzero high words, the allocation tail, unaligned and out-of-range
addresses, the final GPU guard, aliases and high attribute bits.

Run `make test-pro121-private test-pro121-private-desktop`. Modes 0–31
now use high RAM. Mode 32 truncates the same mapping in the CPU table
and simulated GPU cache between frames and requires the session to stop
before the next copy, retaining both slots. Mode 33 runs the original
low-address desktop as a control. The model makes no claim about
installed RAM capacity or the hardware interpretation of these bits.
No physical address, translation or ownership grant is imported from
the Mac.

Host results on 2026-12-23

* All 8,320 high physical pages matched the original pair rehearsal.
  The ordinary GPU-only planner refused all 8,320. The shared GGTT
  test checked 1,048,575 low addresses. The host gate rejected a
  freestanding high-address model and the mixed Air7,1 profile.
* All 34 Pro desktop modes passed, including 33,280 bind/restore
  interruptions and 32 moving frames with full pixel comparison. Both
  Air desktop suites, private allocator, original-plus-one, ownership,
  surface, reader, reader-event and scanout-space tests passed.
* GCC AddressSanitizer and UndefinedBehaviorSanitizer passed desktop
  modes 0, 6, 7 and 23–33 and the private allocator test.
* A standalone freestanding GCC -O2 build against a77967573 had no
  model symbols in either object. Object files differed in internal
  helper order and constant-propagation names. With separate function
  sections and those suffixes normalized, the only disassembly
  difference was exchanged addends in the alias walker's LEA.
* The first parallel run hit the 10-second subprocess timeout in four
  existing-flip cases. Roundtrip, stale image, uncertain return and
  reader pending passed separately. A standalone rerun of the full
  unmodified scanout-transfer suite passed all 621 cases in 21.121 s.

No VM or native boot. High backing remains simulation-only. Native
page flipping still requires independent ownership, cache, DMA and
retirement proofs. All hardware restrictions remain in place.

### 2026-12-23 · High-memory cache and translation simulation scope

Starting at bc432e670, origin/main d5f17b616 checked. Use the x86 cache
evaluator and the Broadwell System Agent and engine translation protocols
with synthetic Pro bindings and RAM callbacks. Check both high slots,
all six backing runs, GGTT views, publication and restoration. Scope
is the Pro desktop host fixture, host build rule and simulation-only
protocol admission. Preserve the ordinary device gates. Next checkpoint
is host failure injection and the shared cache and invalidation suites.
No physical operations or boot changes.

#### Cache policy and independent translation checks for the simulated pair

The [host cache fixture](../../tools/pro121_cache_model.h) supplies
a synthetic 39-bit CPU snapshot to the existing x86 cache evaluator.
Each 4,160-page slot uses separate 1,400, 1,400 and 1,360-page runs.
Every run must be uniformly write-back in the variable MTRRs, PAT
and effective type. The 18 GGTT views and the control pages must be
uncacheable in all three checks. A later change to the captured CPU
context invalidates admission. A per-tile visibility ledger blocks an
arm if a dirty tile remains after the simulated fence.

The [translation fixture](../../tools/pro121_invalidation_model.h)
runs the shared System Agent and five-engine protocols using synthetic
register callbacks. Both high slots stay reserved through publication
and restoration. The posting read checks ordering. It supplies no
completion acknowledgement. Engine flush and memory retirement are
separate assumed inputs. Both must cover all five engines before any
table change and remain present during the protocol.

For each bind or restore, the fixture exercises one System Agent
sequence and six five-engine protocol instances under one synthetic
clock budget. Each instance binds one contiguous allocation and its
GPU subrange to the original loan. This division tests all six
allocations without inventing a contiguous physical pair. It specifies
no native request count. A fresh self-clear is required after each
simulated request. The desktop then compares every PTE with the
expected backing, the simulated System Agent translation and each of
five independent engine views. Later checks include both slots and
their full fetch and alignment tails. No failed operation retries,
arms another frame or frees either slot.

Run `make test-pro121-private-desktop`. Mode 28 now tests a conflicting
cache type at every page position. Modes 34–45 add uncertain issue,
failed posting, missing or lost engine prerequisites, cache drift,
expired time, stale translations at completion and after a frame,
and incomplete pixel visibility. Mode 38 takes a second argument
0–29 to stall each allocation/engine combination on restoration.
The low-address control remains separate.

Host evidence on 2026-12-23

* Passed 46 Pro modes across 75 process runs. All 8,320 individual
  one-page UC conflicts were rejected. All 30 stalled engine cases
  exhausted their 256-poll limit and retained both slots. The 33,280
  interrupted exchanges, moving-frame pixel checks, both Air suites,
  private allocator, ownership, original-plus-one, reader, event,
  surface, address-space and GGTT tests passed.
* The shared cache tests, 6,148 engine protocol cases and 1,248
  System Agent cases under each of two time budgets passed. Compiled
  negative controls and protocol sanitizer tests passed. Desktop
  AddressSanitizer and UndefinedBehaviorSanitizer passed modes 0, 6,
  7 and 23–45 with leak detection.
* The two image-isolation checks initially rejected host links. Both
  passed after listing the Pro host target and correcting the System
  Agent test's stale list of existing Air host adapters. The native
  image exclusion checks remain in force. Standalone GCC freestanding
  -O2 builds of both invalidation objects were byte-identical to
  bc432e670.

These tests qualify behavior under synthetic cache, exclusion and
retirement assumptions. No native cache or register access, engine
retirement, GPU reset, VT-d activation, boot change or device trial.
Real ownership, visibility and retirement evidence is still required
before native page flipping.

### 2026-12-23 · Hardware evidence review for two private slots

Starting at a1b75fa25 with origin/main b5e9f9b3f inspected. Recheck
archived native receipts against the new host model and record the
specific requirements for cache visibility, retirement and continuous
exclusion. Scope is offline evidence tooling, host-only cache controls,
tests and this unit's documentation. No staging, boot, hardware writes
or changes to the native admission policy.

#### Evidence decision

[Private scanout evidence and hardware requirements](macbookpro12-1-flip-evidence.md)
records the ordered checks and scope of each observation. Running
`python3 tools/pro121_flip_evidence.py ../hardware-macbookpro12-1`
reproduced five boots and 15 cumulative snapshots. Both inherited
blitter states kept the ring reserved. All five handoff assurances
remain unproven. The desktop boot released both private surfaces
before engine sampling, with all eight completion obligations open.
There is no native device visibility or reader retirement proof.

The sampled PAT had UC− at index 2 and strict UC at index 3 over the
inherited spare and aperture. The host replay rejected index 2 for
all 18 synthetic table and two control pages. The live policy for
those specific addresses is unknown. Next collect prospective cache
types and existing aliases for the chosen intervals while the same
six allocations are held, without adding any writer mappings.

All 75 Pro desktop process runs passed, including the new PAT control.
The private allocator, readers, reader events and x86 cache targets
passed. All 22 Python report tests passed using the archived mapping
VM fixture for the two tests requiring it. Five additional in-memory
mutations of the desktop capture were rejected. No new VM boot or
hardware trial. Native page flipping stays blocked. No changes to
PSR, GPU mappings, reset, retirement, VT-d, USB timing, scheduling,
SSD operation or the Wi-Fi fence.

### 2026-12-23 · Live private-pair cache and alias inventory

Starting from cae083ebc on the scanout-transfer branch, main b5e9f9b3f
and open device work inspected. Use a separate automatic Pro image
with the existing unbound allocator, VMM observers and x86 cache
evaluator. Hold both surfaces at each checkpoint. Audit the actual
six RAM runs and prospective table and control addresses. No candidate
writer mappings, force wake, retirement, GPU reset, VT-d, PSR or policy
changes. Reuse the normal USB, scheduler and SSD/Wi-Fi safeguards.
Next checkpoint is host tests and exact-stage Q35 refusal, durable
logs and reset before the one-shot native trial. Existing return
5867ae203e463aa4 collected. Current 67797f99737744c2 and recovery
f9cbab44a38847a8 on EFI 8021-69D8, workspace 8ADF-57E0.

#### Staged passive inventory, physical return pending

Source fbd4da294, matched widgets 4c05fc09c, apps 0f24b0aac and
ports d1868d112. See [private scanout evidence](macbookpro12-1-flip-evidence.md)
for the read-only coverage and commands. The final kernel has the
dedicated cache recipe, hardware observer and ring seal. It omits
the GT wake path and links the normal scheduler, IRQ and xHCI objects.
The automatic Help desktop is from the matched controls build.

Host tests passed for the cache fixture at both checkpoints, private
allocator, x86 cache, VMM diagnostic range, kernel aliases, inventory,
physical absence and reserved guard. These include 1,350 leaf faults,
3,160 physical absence cases, 21,676 guard cases, negative builds and
sanitizers. The cache report, cycle, controls and evidence Python tests
passed (19 tests). A synthetic cumulative replay using the structure
of a prior Help run passed. No physical cache conclusions from it.

Staged 803ebe43c2bde604 with the cache trial tool. Kernel SHA-256
298d3ede652846f3f6ae2b2e6c2aa73d6d50941e54909e12468dd9a702a8b828.
The exact staged --cache Q35 VM passed refusal, Help, persisted logs,
clean unmount and automatic reset on a disposable GPT workspace.
VM result SHA-256
0250a46e7020cc25e05616108ab734b152829b51ceec8dfe16b905af9298d41f.

Unit-local directory ../hardware-macbookpro12-1/cache-803ebe43c2bde604
has the verified independent payload, VM proofs, release-specific
launcher, prior single menu slot and collector. Dry run passed on
Ubuntu boot 039413bf-6b1d-406f-a7cf-b9c7b30cb18c. Both recovery
payloads match backups, no selection pending and 502 workspace files
unchanged. GRUB environment reading emitted hostdisk fallback warnings.
The launcher rechecks the default, selection and readback as root.
No install or boot request yet. Ubuntu NoNewPrivs requires the operator
to run `sudo python3 -I -B launch.py --run` from the unit-local directory.
Keep AC and the workspace connected. Help should exit after 15 seconds.
On return check launch.json and run `python3 -I -B collect.py` there
before another trial. A refusal, missing evidence or incomplete cleanup
requires review. GPU visibility, retirement and ownership remain open.

### 2026-12-23 · Passive cache census refused, preserve and correct

Release 803ebe43c2bde604 from fbd4da294, session-0006635358e529ad-00
on 8ADF-57E0. Return boot fd7888f0-6db4-415b-851c-8d629c5b1796.
The success collector correctly rejected the result. The local
record-refusal.py verified the launch and recovery payloads, pinned SSD
buffers, unchanged Wi-Fi and DMA fences, one USB session, all cumulative
snapshots and clean Help exit. The archived return has status refused.
Exit SHA-256 e88273173dba28cc2960720926d080f1870744c7284858295cce0bd6bf946add.

At checkpoint 0 the six held RAM runs (8,320 pages) passed the unique WB
checks at PAT index 0. Two GGTT walks found no private backing hits and
the first 18 table pages had no CPU aliases. The second VMM request
failed input validation. GGTT pages 128–136 and 136–144 share page 136.
The count of 36 included it twice. The partial masks 200 and 223 do not
cover either control. No completed cache bracket, second checkpoint,
pixel check or release. All six allocations stayed unbound and held until
reset, with ring protection and seal intact, no wake, writes or grants.
Current and recovery still verify and the GRUB one-shot was consumed.

On 71097de91 with origin/main 2dfb3ec06 and active PRs inspected, correct
the Pro-specific query, receipt and tests. Exercise exact addresses with
the existing VMM walker and retain disjoint-input enforcement. No VMM,
boot policy, GPU authority or other device changes. Next checkpoint is
exact-stage Q35 validation before repeating the passive trial.

#### Corrected passive inventory staged for repeat

Source 49591e536 on the same pins. The Pro probe uses the whole
shared page in the first shadow span and the remaining eight pages
in the second. Both the PAT intersection and absence queries cover
35 distinct GGTT pages plus two controls. The new host test runs
the actual VMM walker with synthetic host-width page tables and
the native target addresses. It reproduced the old input refusal,
accepted all three corrected queries and refused an alias on each
of 37 pages in turn. The paired checkpoint, allocator, cache and
receipt tests passed. Production VMM admission is unchanged.

Exact release a5fd425aab55b9ec, kernel SHA-256
056788e211714af773445381aa2c3d3897d1ab7a4ba61400d59ac0b3177bf9aa.
Q35 --cache passed physical refusal, Help, log save, clean unmount
and automatic reset. VM result SHA-256
00f5262445aac13142b3d16cc33db3b93591c9d5a155529359ca7435306587db.
Local ../hardware-macbookpro12-1/cache-a5fd425aab55b9ec/ dry run
verified the workspace, loader, trial archive, current, recovery and
menu. GRUB hostdisk fallback warnings persisted, no pending selection.

About 40 MiB free on EFI. On explicit --run the checked launcher
reuses only refused slot 803ebe43c2bde604 after verifying the
independent archived payload. The identical RAM image and EFI loader
stay in place. Temporary directory tests passed replacement, rollback
and an injected config write failure. No changes yet to EFI or GRUB.
Ubuntu NoNewPrivs requires the operator to run
`sudo python3 -I -B launch.py --run` there. Leave USB and AC attached.
Check launch.json and run `python3 -I -B collect.py` on return before
another trial. No physical pass, ownership or page flip authorization.

#### Corrected cache inventory passed on the MacBookPro12,1

Release a5fd425aab55b9ec from 49591e536, workspace 8ADF-57E0,
session-00066353abdd0a3f-00. Return boot 3bd30f19-f055-42a5-bfdb-5a0e07f5d501.
The unit collector verified all three cumulative logs and the release,
standard and recovery images, Ubuntu loader, custom menu and consumed
one-shot. GRUB emitted its hostdisk fallback warnings. An independent
read of grubenv confirmed no pending selection. Only .srvros/meta
changed among 505 existing workspace files. The three new logs are
archived in ../hardware-macbookpro12-1/cache-a5fd425aab55b9ec/.
The earlier refused image remains archived separately.
Exit SHA-256 f5aef3d8d7385922eb11d10d36f912de97da9631b23035a857cfb39a2e4d7381.

Both checkpoints passed in 8,424 and 8,331 µs. Six held runs covered
8,320 pages, each with a unique CPU WB mapping at PAT index 0.
All 35 distinct table pages and both controls were unmapped in the
sole root. Strict UC candidates were 3, 6 and 7. Index 2 produced
effective UC but selected UC−. See the [inventory report](macbookpro12-1-flip-evidence.md#native-cache-inventory-result).
Offline replay matched return.json. Eight corrupted checkpoint variants
were rejected in memory. The allocator released all six runs after
restoring the RAM shadow. The GPU stayed unbound, the queue sealed,
SSD buffers pinned and Wi-Fi fenced. Both DMA samples showed translation
off. Help exited normally after 15,003,907 µs with cleanup_ok=1.
No native writer mappings, engine retirement, cache invalidation or
flip was authorized. Continuous exclusion and device visibility remain
open. No further trial staged.

### 2026-12-23 · Pair ownership scope

Starting from 32d399001 after checking origin/main at 66ce84bb9 and
open work. Scope is the host Broadwell Pro desktop fixture, its build
dependencies, tests and evidence notes. Require a single ownership interval
for both private surfaces before sampling either baseline. Exercise
competing claims, stale generations and transient loss through restoration.
This depends on the existing interval registry and simulated providers.
No native grants, hardware trial, production scheduling, USB, SSD, Wi-Fi,
PSR, GPU reset, retirement or VT-d changes.

### 2026-12-23 · Both private surfaces share one host ownership interval

The [pair ownership test](macbookpro12-1-flip-evidence.md#paired-software-ownership)
now reserves both GPU spans and six runs before the first simulated
writer view or saved baseline. It keeps the boot gate, display pin and
both interval loans through restoration. A transient provider loss
invalidates the entire generation. The test retains both surfaces,
including when loss arrives after restoration but before disposal.
The host uses the observed PAT and strict UC index 3 in synthetic
views. The native mapping policy is unchanged.

The following host suites passed.

```sh
make -j2 test-pro121-private-desktop test-pro121-cache test-pro121-private test-pro121-readers test-pro121-reader-events test-x86-cache test-intel-gt-air71-desktop test-intel-gt-desktop
PYTHONPATH=tools python3 -B -m unittest test_pro121_cache_trial test_pro121_flip_evidence
python3 -B tools/pro121_flip_evidence.py ../hardware-macbookpro12-1
```

Results include 1,024 mask combinations, 10 transient loss cases,
33,280 interrupted bind/restore cases, 30 engine timeouts and 10
Python tests. The six-session review verified the cache archive and
both blitter states. It returned blocked with zero hardware grants.
The host assumes cooperating clients and a loss signal. Hardware
exclusion, in-flight reader retirement and device visibility remain
unproven. No native image, mapping, flip, wake, reset, retirement,
PSR change, VT-d activation or reboot. USB timing and scheduling are
unchanged. The SSD and Wi-Fi paths were untouched.

### 2026-12-23 · CPU exclusion scope

Starting at 31dd3ba06 with origin/main 66ce84bb9 and open PRs
inspected. Exercise exact private-page isolation, large-leaf splitting,
GGTT and control exclusion, competing VMM mutations and restoration in
a sole-root host fixture using the real VMM and synthetic RAM. Review
firmware and DMA paths against archived Pro observations. Scope is
host tests, their dependencies, offline analysis and machine notes.
No native permission or page-table changes, scheduling or USB changes,
GPU wake, PSR changes, reset, retirement, VT-d, SSD or Wi-Fi operations.

### 2026-12-23 · Private-pair VMM exclusion and peer coverage

The [CPU exclusion rehearsal](macbookpro12-1-flip-evidence.md#cpu-exclusion-for-the-private-pair)
passed on the host. The actual SrvrOS VMM with a host-only filter
denied CPU access to all 8,320 private pages, the complete 2,048-page
GGTT and four controls in a synthetic sole root. It preserved neighbors
and restored all six original large leaves. All 20 fault runs retained
the guard. Translation invalidation and the table allocator are modeled.
No drawing or writer grant occurred during exclusion.

The [same-boot review](macbookpro12-1-flip-evidence.md#firmware-and-dma-coverage-of-the-cache-boot)
found both DMA translation samples before allocation and an 885,467 µs
gap between CPU inventories. No firmware or DMA exclusion was verified.
Retain the native block. There was no hardware trial, change to the
active OS, GPU reset, retirement, VT-d activation, PSR change, USB or
scheduler adjustment, SSD operation or Wi-Fi enablement.

Host validation passed, including 21,676 reserved-guard cases, 44 Python
tests and the six-archive replay with zero grants.

```sh
make -j2 test-pro121-pair-vmm test-vmm-user-range test-vmm-alias-inventory test-pro121-cache build/tests/vmm-reserved-guard
build/tests/vmm-reserved-guard
PYTHONPATH=tools python3 -B -m unittest test_pro121_cache_trial test_pro121_flip_evidence test_pro121_exclusion test_pro121_vtd test_pro121_ssd_firmware test_bcm43602_inventory
python3 -B tools/pro121_flip_evidence.py ../hardware-macbookpro12-1
```

### 2026-12-23 · Guest CPU exclusion scope

Starting from 963491b1f with origin/main at 153305221 and open work
inspected. Scope is a dedicated single-vCPU QEMU diagnostic, guest
page-fault probes, test harness, build dependencies and evidence notes.
Verify invalidation, absent private RAM and table access, neighboring
translations, restoration and retention on uncertainty with synthetic
graphics only. No production scheduling, USB, physical display, GPU
reset, retirement, PSR, VT-d, SSD, Wi-Fi or native boot changes.

### 2026-12-23 · Guest private-pair fault results

[Single-CPU VM verification](macbookpro12-1-flip-evidence.md#single-cpu-guest-faults-and-restoration)
passed with QEMU/KVM, Q35, OVMF and synthetic graphics. The original
1 GiB mapping covered all six high-memory runs in this guest. After
splitting and revoking the private leaves, 8,320 reads and 8,320 writes
faulted as expected. Both synthetic GGTT sweeps ran under the same pin.
All bytes, 12 neighbors, the original leaf and the allocator baseline
were verified after restoration.

The VM rejected two CPUs, incomplete removal, incomplete restoration
and an incorrect digest. The two partial cases retained all allocations
and the guard. The original window guest also passed its three boots.
The host pair test passed all 20 fault cases and the cache suite passed.

```sh
make -j2 vm-pro121-pair
make -j2 vm-pro121-window
make -j2 test-pro121-pair-vmm test-pro121-cache
```

Tested guest ELF SHA-256
`cb53d1f84e5b8e8145efc1dcd4860f4c7fa171d62e6db88f5cdd54afca46bb47`.
Matched checkout pins were apps `0f24b0aacbbc57a24a9471d34584bfb965d23e71`,
widgets `4c05fc09ce101ee503b26c2b84580a0916a1bded` and ports
`d1868d11259b5c72c0c93de617ab3ff37a00906a`. No companion changes.

The trial granted no hardware rights. No native boot or installation,
display or PSR changes, GPU reset, retirement or VT-d activation.
Production scheduling and USB timing are unchanged. The guest had no
access to the physical SSD, GPU or Wi-Fi device.

### 2026-12-23 · Two-CPU guest pair scope

Starting at c9dc3f840 with origin/main 153305221 and open work
inspected. Extend the dedicated synthetic pair guest with the existing
Q35 xAPIC transport. Scope is the VM-only pair, window and peer tests,
harness, build dependencies and evidence. Exercise remote translation
invalidation, delayed or absent completion, stale deliveries and actual
frame reuse in the guest. Preserve the single-CPU and earlier SMP
profiles. No native staging, device access, production scheduling or
USB changes, GPU reset or retirement, PSR, VT-d, SSD or Wi-Fi changes.

### 2026-12-23 · Two-CPU guest pair results

[Cross-CPU invalidation and reuse](macbookpro12-1-flip-evidence.md#two-cpu-guest-invalidation-and-reuse)
passed all nine Q35/OVMF boots under KVM. In each of the eight
two-CPU boots CPU1 could still read the first page of **both** buffers
after CPU0 cleared the entries and before notification. The single-CPU
negative control refused entry. This establishes a stale translation
window on the tested guest. Other runs may evict early.

* The successful guest handled 8,213 IPIs. After remote invalidation,
  CPU1 faulted on reads and writes to all 8,320 pages. It repeated the
  probes after two complete GGTT sweeps. All 4,099 inspection visits,
  including three sentinels, had a matching remote revocation.
* Delay before service and after interrupt return held the allocations.
  A missing removal IPI or missing removal acknowledgement blocked the
  sweeps. A missing merge acknowledgement and a reply with an expired
  guard generation each prevented frame reuse. Both partial updates
  kept the allocations. Altering the final table entry caused digest
  refusal after cleanup.
* The successful path restored the large mapping before releasing the
  private frames. CPU0 reacquired the exact 8,351 frames including
  neighbors and table storage. Both CPUs verified the new contents
  at each page's endpoints. All allocator counts recovered.
* Unlike the one-CPU boot, the two-CPU boot left the 4–5 GiB direct-map
  slot empty. Initial runs stopped on missing coverage. The final VM
  created a temporary 1 GiB leaf only after validating the entire free
  and unmapped span. Both CPUs verified its removal after the reuse
  test. This setup is confined to the disposable guest.

Tested `make -j2 vm-pro121-pair-ipi` ELF SHA-256
`39f2c7d20afebed8c5833624ba937e356288c46f859ed5cd496582bee6699368`.
Companion pins match the single-CPU results above. The host pair VMM
test passed all 20 injected faults and the cache suite passed.

The separate regression suites also passed. The single-CPU pair and
original two-CPU IPI profiles ran five boots each. The active CPU1
profile ran nine boots including competing writers and corrupt register
controls. The active workload used its own guest, separate from the
private pair. These four VM suites covered 28 boots in total.

```sh
make -j2 test-pro121-pair-vmm
make -j2 test-pro121-cache
make -j2 vm-pro121-pair
make -j2 vm-pro121-ipi
make -j2 vm-pro121-active
```

Replaying the six hardware archives with
`python3 tools/pro121_flip_evidence.py ../hardware-macbookpro12-1`
still returned zero grants. No native staging or reboot. The single
guest writer and fixed CPU membership do not establish production SMP
support, GPU visibility, reader retirement or exclusion of firmware and
DMA. Native page flipping, reset, retirement and VT-d remain blocked.
No PSR, scheduler, USB timing, SSD or Wi-Fi changes.

### 2026-12-23 · Private framebuffer visibility and retirement scope

Starting at b45273dec. Reviewed origin/main d538bd3f7 and the open
device work. Investigate publication and retirement of both high-memory
slots in the host Broadwell desktop model. Compare the Linux i915 and
SrvrOS paths, replay the existing Pro observations and test independent
simulated device data and delayed reader completion. Scope is the host
test, its build dependencies and evidence. Keep native admission closed.
No staging, reboot, GPU reset, retirement, PSR, VT-d, scheduler, USB
timing, SSD or Wi-Fi changes. No companion edits.

The model will also exercise a host-only retirement check in
`intel_bdw_desktop.inc` under the existing hosted Pro guard. Verify
ordinary preprocessing for both Air profiles is unchanged. This adds
no native call, host-to-device interface or permission.

### 2026-12-23 · Private framebuffer visibility and retirement results

The [device visibility review](macbookpro12-1-flip-evidence.md#device-visibility-and-reader-retirement)
separates CPU writeback, device-visible bytes, translation invalidation
and old-reader completion. The hosted Pro model now keeps a separate
device image for each slot. Actual display data remains unmeasured.

* All 58 added cases passed. The 56 refusals held both allocations.
  Losing a line at either end of any band, a fence, padding integrity
  or a current publication prevented arm. A changed image after arm
  prevented old-reader release even after the flip event was acknowledged.
* Holding a reader past two refreshes on each slot delayed reuse.
  A fresh matching completion allowed a subsequent update and a return
  to the original display. A stalled return retained both allocations.
  Missing any one of five simulated engine flushes or retirements blocked
  progress on each slot.
* The existing 32-frame drag, 33,280 GGTT store cuts, 30 translation
  timeout positions and 1,024 assurance combinations passed. The two
  Air desktop suites passed. Preprocessed freestanding shared desktop
  code matched b45273dec byte for byte for both Air variants.
* The archive audit replayed six distinct native boots. Neither slot had
  a device readback or a reader census during its allocation. All eight
  obligations remained open for both observed blitter states. The model
  cannot supply proofs to the native driver.

The source pins remain apps `0f24b0aacbbc57a24a9471d34584bfb965d23e71`,
widgets `4c05fc09ce101ee503b26c2b84580a0916a1bded` and ports
`d1868d11259b5c72c0c93de617ab3ff37a00906a`. No change to the native
desktop, scheduling, USB timing, internal SSD or Wi-Fi fence. No native
boot or staging. PSR, GPU reset, retirement, page flipping and VT-d
remain untouched.

Passed `make -j2 test-pro121-private-desktop`, both Intel GT desktop
tests, the Pro readers and reader-events tests, Intel completion, BDW
TLB, GGTT invalidation and Pro cache suites. Reran the expanded desktop
gate and all ten offline evidence tests separately. The 32-frame drag
and 12 selected cases also passed GCC address and undefined-behavior
sanitizers. Both hosted callbacks were absent in freestanding output.

The next physical observation requires a separate boot profile. Keep
the unbound RAM held through a guarded reader survey. The current
passive cache profile cannot access the GT. Repeating either old image
would preserve the gap. No new native payload was built or installed.

### 2026-12-23 · Held private-pair survey scope

Starting at ceb3ba48e with origin/main 2ac22c5c5 and open device work
reviewed. Add a dedicated diagnostic profile retaining the six unbound
allocations and their holds through the existing cooperative early GT
reader observation. Scope includes Pro probe, reader lifetime checks,
isolated recipe, boot tooling, VM validation, tests and evidence.
Preserve both earlier profiles, the inherited display and ring, the
existing wake limits, USB timing, scheduler, internal SSD and Wi-Fi
fence. No hardware mapping change, PSR change, reset, reader retirement,
VT-d activation, installation or physical reboot.

### 2026-12-23 · Held reader diagnostic ready for physical observation

Built and staged `93420046c87e5a28` from `0e690aa4c`. The
[held reader survey](macbookpro12-1-flip-evidence.md#held-reader-survey)
keeps both 16.25 MiB RAM surfaces and both software address loans
through the existing early reader audit. Five lifetime checks bracket
the cooperative observation. Two additional full mapping comparisons
and a third cache census precede shadow restoration and release.

* The host adapter exercised disabled and enabled-empty firmware BCS,
  including three interruption points in each state. The replay tests
  rejected altered, misplaced, duplicate and missing records. A separate
  synthetic in-memory replay used previous control and cache records to
  exercise the cumulative decoder. No physical held observation yet.
* The final Q35 fixture passed ten boots. Success returned all six
  allocations after 8,320 shadow restores. Skipped sample, changed loan,
  missing cleanup, wrong root, lost ring, unexpected CPU alias, changed
  hold serial, mapping drift and a private-page reference each retained
  both allocations. These are injected observations.
* Passed the private RAM, cache, reader, wake, controls, Intel completion
  and takeover suites. The exact GRUB/EFI stage refused the Pro hardware
  path on Q35, ran timed Help, saved the session, cleanly unmounted the
  disposable GPT workspace and issued ACPI reset. VM proof is archived
  with the local launch bundle.
* The non-installing check of `held-93420046c87e5a28/launch.py` verified
  the stage, evidence, USB 8ADF-57E0 and installed recovery pair.
  Unprivileged grub-editenv warned about host disk access. The GRUB
  environment also showed an empty next_entry on direct inspection.
  The privileged launcher rechecks boot selection before installation.
  With about 40 MiB free on EFI, the proposed one-shot reuses only the
  independently archived cache trial slot `a5fd425aab55b9ec`. Current
  `67797f99737744c2`, recovery `f9cbab44a38847a8` and Ubuntu stay in place.

No EFI or GRUB change, launch or physical reboot in this step.
No GPU mapping, PSR change, native reset, retirement, VT-d activation
or flip. USB timing, production scheduling, internal SSD and Wi-Fi
fencing are unchanged.

### 2026-12-23 · Private pair held through the physical reader survey

Release `93420046c87e5a28` from `0e690aa4c` passed the
[held reader survey](macbookpro12-1-flip-evidence.md#held-reader-survey).
Archived USB session `000663566f7d8317-00` and verified its cumulative
logs. The five checks covered both unbound 4,160-page buffers and the
same software reservations. All three cache checks passed. Six GGTT
walks reported no drift or private references. Both reader samples and
the 92-read completion audit preceded RAM release. The disabled blitter
retained its sealed 64 KiB ring. Wake released cleanly, all 16 temporary
views closed, 8,320 RAM shadow entries were restored and all six runs
returned. The inherited primary remained the sole sampled display reader.

Both AHCI observations found command list and receive engines running
with no active commands. Wi-Fi remained fenced. Both translation samples
were off. The desktop and cleanup succeeded after timed Help. Ubuntu
returned with a new boot ID, empty GRUB next_entry and verified Ubuntu,
current and recovery EFI files. Only workspace metadata changed among
existing USB files. Unprivileged grub-editenv reported host disk access
warnings. Direct inspection also confirmed the empty next_entry.

The seven-boot offline review reproduced the receipt and kept all
permissions denied. Eleven evidence tests and six held and cache tests
passed. No live binding, flip, reset, retirement, invalidation or VT-d
activation. No production timing changes. The next investigation is the
read-only access and cache policy needed for the Broadwell graphics PAT
registers. The CPU cache observations alone cannot establish GPU pixel
visibility, continuous exclusion or reader retirement.

### 2026-12-23 · Broadwell cache register qualification scope

Starting from e691eecc3 on the device branch after collecting the held
trial. Reviewed origin/main 894b2c67f and open device work including
#672, #671 and #669. Keep this checkout's matched gitlinks. Review
Intel's Broadwell register definitions and Linux i915 wake and cache
policy. Scope is the Pro-only early diagnostic, synthetic register and
cache tests, isolated boot recipe, VM refusal, replay and documentation.
Require the same held-pair checks. No GPU writes beyond the already
bounded cooperative wake handshake, no extra MMIO aliases, GPU mapping
changes, submission, reset, retirement, PSR changes, VT-d, scheduler or
USB changes, SSD operations or Wi-Fi activation. Stop before installation
and physical reboot.

### 2026-12-23 · Broadwell graphics PAT trial ready for first physical observation

Built release `eb7f90cfdd1a7c34` from clean SrvrOS `028993f02` with
widgets `4c05fc09ce10`, apps `0f24b0aacbbc` and ports `d1868d11259b`.
The [register investigation and recipe](macbookpro12-1-flip-evidence.md#broadwell-graphics-pat-observation)
limit the new accesses to eight 32-bit reads of 0x40e0 and 0x40e4
through the shared, strict UC, read-only page. Keep both private
framebuffers unbound through the existing held survey. No new GT writes.

The host adapter passed 36 cases across both blitter states. The VMM
fixture rejected duplicate mappings and seven bad leaf variants.
PAT, held and cache tests passed. An in-memory synthetic extension of
the previous held capture passed end-to-end PAT replay and failed the
older replay as intended. The eleven flip evidence tests passed and
the seven archived observations still permit no grants.

The synthetic Q35 adapter passed both inherited states and eight
refusals with verified wake cleanup. The exact staged Q35 boot refused
the unsupported GPU, reached the Help trial, saved logs, unmounted the
disposable USB and reset. The local launcher dry run verified the VM
hashes, previous archive, Ubuntu loader, standard and recovery releases,
GRUB slot and workspace contents. Unprivileged grub-editenv printed
disk access warnings. Direct inspection confirmed an empty next_entry.

No installation or reboot yet. The launcher can reuse the verified
archived diagnostic slot 93420046c87e5a28, preserving current
67797f99737744c2 and recovery f9cbab44a38847a8. Physical access,
the inherited register values and wake cleanup on this machine still
need a receipt. GPU reset, retirement, binding, PSR changes, flips and
VT-d activation remain blocked. No changes to scheduling, USB timing,
SSD operation or the Wi-Fi fence.

### 2026-12-23 · Native graphics PAT observation passed

Collected release `eb7f90cfdd1a7c34` from `028993f02`, USB session
`0006635713f0e927-00`. [Both graphics PAT words](macbookpro12-1-flip-evidence.md#broadwell-graphics-pat-observation)
matched the documented default 0x03030303 across eight reads, with
no PAT writes or grants. The strict UC register mapping passed both
checks. Samples lasted 135 and 178 µs with a 40,444 µs observation gap.
The disabled blitter retained its sealed ring. Both 4,160-page buffers
stayed allocated and unbound through the reader checks. Wake released
cleanly, all 16 temporary mappings closed, all 8,320 RAM shadow entries
were restored and all six allocations returned.

Both AHCI samples showed running command and receive engines with no
commands active. Translation was off in both DMA observations and
Wi-Fi stayed fenced. Timed Help, exit and cleanup passed. The return
collector verified the new Ubuntu boot ID, Ubuntu loader, diagnostic,
current and recovery releases. Only workspace metadata changed among
existing files. Unprivileged grub-editenv produced disk access warnings.
Direct inspection confirmed empty next_entry.

Independent replay reproduced the receipt. All twelve evidence tests
and the PAT, held and cache suites passed. The eight-boot review still
denies all grants. Effective display cache policy, actual pixel
visibility, reader retirement and exclusive ownership remain unproved.
No change to hardware permissions, scheduling or USB timing.

### 2026-12-23 · Display fetch policy and visibility scope

Starting at 37f13455b after reviewing origin/main eecf29aef, PRs
#732, #681, #672, #671 and #669. Keep the matched dependency set.
Trace Broadwell display fetch policy separately from CPU and render
cache policy. Check which pixel evidence can be collected with the
primary unchanged. Scope covers the Pro diagnostic and offline replay,
synthetic tests and isolated VM validation. Keep private surfaces
unbound. No display programming, GPU reset, retirement, GPU mapping
writes, submissions, PSR changes, VT-d, SSD operations, Wi-Fi activation
or changes to production scheduling or USB timing.

### 2026-12-23 · CPU pixel publication trial staged

[Display fetch policy investigation](macbookpro12-1-flip-evidence.md#display-fetch-policy-and-private-cpu-publication)
and diagnostic release `20b7a3f05bfc12c0` from clean `5f7d4294b`
with widgets `4c05fc09ce10`, apps `0f24b0aacbbc` and ports `d1868d11259b`.
Two read-only Ubuntu i915 queries returned 0x162b, HAS_LLC=1 and
HAS_WT=0. This matches the archived UC framebuffer policy. The PAT
table and a CPU alias cannot establish how the panel reads pixels.

The separate cache-only profile records the primary GGTT flags and
verifies two CPU patterns over both private images including their
tails, with per-band store, flush and verify timings. No GPU wake or
device readback. Host tests checked 1,064,960 line flushes. The Q35
RAM fixture passed a complete simulated read and nine refusals covering
missed lines, an absent barrier, image and padding damage, a stale
generation, changed primary flags and loss of the ring reservation.
All refusals retained both allocations. The publication, cache, held,
PAT and evidence suites passed. All eight archived boots still deny
admission. A temporary synthetic publication replay passed, and the
original passive replay rejected that recipe.

Exact-stage Q35 refused the physical path, completed timed Help,
saved logs, unmounted the disposable USB and reset. The existing
missing svscan startup warning also appeared in the preceding VM and
physical image. Init still signaled ready. The local launcher dry run
verified the archive, Ubuntu, recovery and USB. Unprivileged grub-editenv
warned about disk access. Direct inspection found empty next_entry.

Nothing installed or armed. The one-shot launcher in
`hardware-macbookpro12-1/publish-20b7a3f05bfc12c0` reuses the archived
PAT diagnostic slot, preserving Ubuntu, current 67797f99737744c2 and
recovery f9cbab44a38847a8. Use the matching collect.py after return.
No binding, display programming, reset, retirement, VT-d activation,
SSD controller changes, Wi-Fi activation, USB or scheduler changes.

### 2026-12-23 · Native CPU pixel publication passed

Collected `20b7a3f05bfc12c0` from `5f7d4294b`, USB session
`00066358113397a5-00`. The [native timings](macbookpro12-1-flip-evidence.md#native-cpu-publication-result)
cover all twelve band passes. Both patterns passed CPU readback for
both private buffers, including all padding. Fill plus flush summed
to 13,487–13,825 µs per slot and pattern across three interleaved
bands. The primary low flag field was 0x001 on all 4,000 image pages.
No GPU wake, hardware binding, reader retirement or flip occurred.
Both CPU cache checks passed, all 8,320 RAM shadow entries were
restored, the 64 KiB ring remained sealed and all six allocations returned.

Wi-Fi remained fenced. Both VT-d samples showed translation off. Both
AHCI samples showed command and receive engines running with no active
commands. The prior missing svscan warning recurred. Timed Help, exit
and cleanup passed. Ubuntu returned with a new boot ID. The collector
verified the EFI copies, menu and workspace. Only metadata changed among
existing USB files. Unprivileged grub-editenv warned about disk access.
Direct inspection confirmed empty next_entry.

Independent replay matched the receipt. The nine-boot review and 25
host tests passed with zero grants. CPU readback cannot establish
visibility to the display engine or continuous exclusive ownership.
No changes to hardware permissions, production scheduling or USB timing.

### 2026-12-23 · Selective CPU publication scope

Start from ed076a2c1 after reviewing origin/main a26ab96ac and work
including #681, #672, #671 and #669. Keep the matched gitlinks.
Use an isolated passive Pro profile to test 64-byte dirty line coverage,
independent damage on both unbound X-tiled images, alternating updates,
retained pixels and padding. Compare against the existing whole-tile
Broadwell strategy and full publication. Scope includes host and Q35
fault tests, evidence replay and an exact staged boot. Leave shared
desktop behavior, scheduling, USB timing, GPU wake, display programming,
GGTT, GPU reset and retirement, VT-d, SSD and Wi-Fi state unchanged.

### 2026-12-23 · Selective CPU flush trial ready for native timing

Staged `eb34a1772b059b4e` from clean `b800ebffa` with widgets
`4c05fc09ce10`, apps `0f24b0aacbbc` and ports `d1868d11259b`.
The [selective experiment](macbookpro12-1-flip-evidence.md#selective-cpu-flushing-in-the-unbound-pair)
repeats nine alternating-buffer cases with whole-tile and individual
line flushes over identical dirty regions. The cursor covers 48 lines
versus 512 in its tiles. The drag covers 44,124 versus 49,088. Full
repaint covers 256,000 image lines with either policy. These are line
counts. Latency and guard overhead remain to be measured on this Pro.

The host verified 18 updates and 512 rectangle unions including edge
clipping and independent slot histories. AddressSanitizer and
UndefinedBehaviorSanitizer passed. All 28 Python tests passed. The
nine archived boots still grant no rights. A synthetic cumulative
receipt passed the new replay and failed the older decoder as intended.
The Q35 model passed one complete run and nine refusal cases, each
retaining both allocations on failure. Exact-stage Q35 declined the
physical probe, reached timed Help, saved logs, unmounted and reset.
The existing missing svscan warning did not prevent init readiness.

Verified the local launcher and collector in
`hardware-macbookpro12-1/select-eb34a1772b059b4e`. The dry run
checked USB, boot files, the previous archive and both normal releases.
Unprivileged grub-editenv printed disk warnings. Direct inspection
confirmed empty next_entry. No installation or boot selection yet.
The launcher reuses archived diagnostic slot 20b7a3f05bfc12c0 and
preserves Ubuntu, current 67797f99737744c2 and recovery f9cbab44a38847a8.
After return use collect.py in the new run directory. The test has no
native device readback, GPU binding, wake or display reprogramming.
All prior safeguards remain in force.

### 2026-12-23 · Selective CPU flush trial returned

Release `eb34a1772b059b4e` produced one new session
`0006635858a22403-00` on USB 8ADF-57E0. The only changed existing file
was `.srvros/meta`. The archive replay matched the collector. Ubuntu
returned with a new boot ID and no pending one-shot. The Ubuntu EFI
files, GRUB menu, trial, current and recovery payloads verified.
The existing svscan warning recurred. Help rendered, completed its
15-second dwell and exited with successful desktop cleanup.

All twelve baseline passes and eighteen selective updates passed on
the two unbound buffers. The [native timings](macbookpro12-1-flip-evidence.md#native-selective-flush-result)
show a 12–20 µs reduction in guarded flush time on small updates and
92–125 µs on the drag, reversal and catch-up. Full-image flush times
matched within 1 µs. This was one fixed-order synthetic comparison.
Measure repeated runs in both orders before drawing conclusions about
desktop performance.

Both SSD samples showed the command list and receive engine running
with no active commands. Translation stayed off at both samples and
Wi-Fi remained fenced. All six allocations returned. No GPU wake,
mapping write, reset, retirement or flip occurred in the probe.
The ten-boot review grants no hardware access. GPU visibility,
reader retirement and continuous ownership remain open.

Post-return checks passed all 29 Python tests and both host targets
`test-pro121-select` and `test-pro121-private-desktop`. Replaying the
ten archives twice produced identical reports. The native timing table
matched the archived measurements for all nine pairs.

### 2026-12-23 · Alternating selective flush timing scope

Start at `9fa189a21` with unchanged pins, after checking origin/main
`a26ab96ac` and active work including #681, #672, #671 and #669.
Add a separate passive Pro diagnostic to repeat the same nine changes
on both private buffers in alternating policy order. Keep raw phase
times, paired differences, order effects and controls. Validate on the
host and disposable Q35 guests, then stage one automatic return trial.
Preserve the previous recipe, CPU guards, original display, PSR, GPU
mapping and wake state, reset and retirement blocks, VT-d, SSD, Wi-Fi
fence, scheduler and USB timing.

### 2026-12-23 · Alternating CPU flush trial ready

Staged `4b2de416729cf788` from clean `38b3faf58` with widgets
`4c05fc09ce10`, apps `0f24b0aacbbc` and ports `d1868d11259b`.
The [alternating experiment](macbookpro12-1-flip-evidence.md#alternating-flush-experiment)
uses one warm-up pair and 20 measured pairs. Keep all 378 updates,
including the unchanged control and both full repaint steps per sweep.
Compare signed differences, order effects and tails after native return.

The host passed 378 updates, 512 rectangle unions, all 32 Python tests,
the prior selective host target and replay of ten archived captures.
A synthetic cumulative receipt used 71,285 bytes in the 131,072-byte
capture. Q35 verified both slots and six returns on success and retained
both buffers in all nine fault cases. Exact-stage Q35 refused the
physical probe, rendered timed Help, saved logs, unmounted and reset.
The existing svscan warning did not prevent desktop readiness.

The local launcher and collector are in
`hardware-macbookpro12-1/balance-4b2de416729cf788`. The dry run
verified USB 8ADF-57E0, staged files, prior archive, VM evidence,
Ubuntu EFI, current `67797f99737744c2` and recovery `f9cbab44a38847a8`.
GRUB printed the unprivileged disk lookup warning. Direct inspection
confirmed empty next_entry, unchanged menu and no installation yet.
The one-shot launcher reuses the archived `eb34a1772b059b4e` diagnostic
slot only after its checks pass. After Ubuntu returns run collect.py in
the new folder and replay the matching session. No GPU wake, binding,
display programming or change to the previous safeguards.

### 2026-12-23 · Alternating flush measurements returned

Release `4b2de416729cf788` produced one USB session
`00066358cdc67ce5-00` on 8ADF-57E0. All three snapshots were cumulative.
The final 72,208 bytes replayed exactly against the receipt. The only
prior workspace file changed was `.srvros/meta`. Help completed its
15-second dwell and exited safely despite the existing svscan warning.
Ubuntu returned with a new boot ID. EFI, menu, trial and both standard
payloads verified. Direct inspection confirmed empty next_entry despite
the unprivileged GRUB disk lookup warning.

The [balanced timing results](macbookpro12-1-flip-evidence.md#native-alternating-flush-result)
cover 378 successful CPU checks after twelve baseline passes. Both
orders favored selective flushing for all six partial-update cases.
Median paired CPU update savings were 124 µs on drag, 92 µs during
reversal and 97 µs for catch-up. The controls showed no consistent win.
Compare against whole-tile tracking and copying before adopting a
policy. The current figures only isolate the flush choice.

All six allocations returned without GPU binding, wake, mapping writes,
reset, hardware retirement or flips. Both samples showed translation
off and the SSD engines running without commands in flight. Wi-Fi stayed
fenced. The eleven-boot offline review remains blocked with zero grants.

### 2026-12-23 · Complete CPU update comparison scope

Starting at `31d02bb8a` with unchanged pins after reviewing origin/main
`a26ab96ac` and active work including #681, #672, #671 and #669.
Benchmark the unmodified Broadwell whole-tile RAM routine against
selective line tracking, copying and flushing from a prepared linear
raster in a separate passive diagnostic. Compare complete CPU costs
in both orders. Test host coverage and disposable Q35 failure paths,
then stage one trial with automatic Ubuntu return. Keep the real
desktop, display, GPU mappings, wake, reset, retirement, VT-d, SSD,
Wi-Fi fence, scheduling and USB timing unchanged.

### 2026-12-23 · Complete update comparison ready for native timing

Staged `ac4aeecf98cb8298` from clean `a15268cbf` with widgets
`4c05fc09ce10`, apps `0f24b0aacbbc` and ports `d1868d11259b`.
The [complete comparison](macbookpro12-1-flip-evidence.md#complete-cpu-update-comparison)
times damage tracking through the final fence using the existing
Broadwell tile routine and the diagnostic selective implementation.
Compare the 20 measured pairs per case after warm-up, including
row counts, pending updates, both test orders and regressions.

The host correctness run passed all 378 updates and 512 rectangle
unions. All 37 Python tests, prior selective host checks and eleven
archived replays passed. The synthetic cumulative log used 69,613 bytes.
The independent Q35 consumer passed all updates and six returns.
Eleven injected failures retained both allocations, including a guard
refusal on the second affected row in each implementation. Exact-stage
Q35 refused the physical probe, rendered timed Help, saved logs,
unmounted and reset. The existing svscan warning recurred.

The optional Linux wall-clock comparison did not produce accepted
timings. The first attempt stopped at the initial scan assertion.
After adding host-only diagnostics, attempt two exceeded the 250 ms
guard at step 61. The pinned retry exceeded it during the first update.
Verification alone took 272.4 ms on that retry. Cause undetermined.
Retain all failures. No timing limit or hardware guard was relaxed.

The launcher and collector are in
`hardware-macbookpro12-1/paths-ac4aeecf98cb8298`. A dry run verified
USB 8ADF-57E0, the archive, VM proof, Ubuntu EFI, normal payload
67797f99737744c2 and recovery f9cbab44a38847a8. Direct inspection
confirmed empty next_entry despite the unprivileged GRUB disk lookup
warning. No installation or selection yet. The launcher checks the
archived 4b2de416729cf788 diagnostic before reusing its slot.
Collect the matching session with collect.py on return. Both surfaces
remain unbound and all previous safeguards remain in force.

### 2026-12-23 · Complete CPU update comparison returned

Release `ac4aeecf98cb8298` produced one new USB session
`0006635977f0b42b-00` on 8ADF-57E0. The three cumulative snapshots
replayed against the return receipt. Only `.srvros/meta` changed among
existing files. Help completed its 15-second dwell and exited safely
despite the usual svscan warning. Ubuntu returned with a new boot ID.
The Ubuntu EFI files, trial, menu and both standard payloads verified.
Direct inspection confirmed empty next_entry despite the unprivileged
GRUB lookup warning.

All 378 native updates and twelve baseline checks passed.
The [complete timing results](macbookpro12-1-flip-evidence.md#native-complete-update-result)
show consistent savings on cursor movement and straight drags.
Damage tracking consumed the reversal savings and made a full
repaint 532 µs slower with selective lines. The median saving across
drag, reversal and catch-up was 352.5 µs. Evaluate cheaper marking
and a whole-tile fallback for full repaint in simulation.

The offline review reproduced twelve boots with zero grants.
Both SSD samples showed running engines and no active commands.
Translation was off at both samples and Wi-Fi stayed fenced. Neither
buffer was bound. No GPU wake, reset, retirement, mapping writes or
flips occurred in the probe. All six allocations returned. No desktop
policy changed.

### 2026-12-23 · Hybrid CPU update scope

Starting at `2a8b8926c` with the same pins after checking origin/main
`a26ab96ac` and work including #681, #672, #671 and #669. Compare
tile-level masks for partial damage and whole-tile full repaints
against the shared Broadwell CPU path. Check both slots independently
through superseded damage, full catch-up and subsequent partial updates.
Use a separate passive Pro diagnostic, host tests and disposable Q35
guests before staging the one-shot trial. Leave the desktop, PSR, GPU
mappings, wake, reset, retirement, VT-d, scheduling, USB timing, SSD
and Wi-Fi fence unchanged.

### 2026-12-23 · Hybrid CPU update handoff

Staged release `7ccfd60833f6eb64` from clean `ab1f502fb` with widgets
`4c05fc09ce10`, apps `0f24b0aacbbc` and ports `d1868d11259b`.
The [comparison](macbookpro12-1-flip-evidence.md#hybrid-cpu-update-comparison)
uses selective masks for partial updates and the shared whole-tile
routine for full repaints. Both private surfaces remain unbound.
The standard kernel has no hybrid profile. No change to production
scheduling, USB timing, display, PSR, SSD, Wi-Fi fencing, VT-d,
GPU wake, mappings, reset or retirement.

Host checks passed 1,296 tile spans, 512 rectangle unions and all
384 updates. The 41 replay and related tests, original selective
checks and twelve archived captures passed with no grants. After
rebuilding the standard kernel required by one staging test, all
397 boot tests passed. The synthetic final snapshot used 70,543
bytes. Ubuntu performance testing was skipped by request. Native
timing remains pending with the same 250 ms limit.

The independent Q35 fixture finished all 378 comparisons, six
transitions and six returns. All twelve injected failures retained
both buffers, including interruption of full catch-up. The exact
staged image on Q35 refused the physical probe, ran timed Help,
saved logs, unmounted and reset despite the existing svscan warning.

The launcher and return collector are in
`hardware-macbookpro12-1/hybrid-7ccfd60833f6eb64`. The dry run
verified the payload, VM receipt, USB 8ADF-57E0, Ubuntu EFI, normal
67797f99737744c2 and recovery f9cbab44a38847a8. The launcher checks
the archived ac4aeecf98cb8298 before replacing only that diagnostic.
GRUB reported the unprivileged disk lookup warning. Direct inspection
confirmed empty next_entry. No installation or boot selection yet.
Run collect.py from the trial folder after automatic Ubuntu return.

### 2026-12-24 · Hybrid CPU update comparison returned

Release `7ccfd60833f6eb64` produced one new USB session
`0006635a117e873b-00` on 8ADF-57E0. All three snapshots verified.
Only `.srvros/meta` changed among existing files. Help ran for
15,003,606 µs and the desktop exited safely despite the existing
svscan warning. Ubuntu returned with a new boot ID. The menu,
Ubuntu EFI files, trial and both standard payloads verified. Direct
inspection confirmed empty next_entry despite the GRUB lookup warning.

The [hybrid comparison](macbookpro12-1-flip-evidence.md#native-hybrid-update-result)
passed 384 updates. Median savings against whole tiles across drag,
reversal and catch-up rose from 352.5 to 678.5 µs. The penalty for
the two full updates fell from 573.5 to 11 µs. The next useful test
is to replay representative desktop damage with both slots pending.

All 42 related tests passed. The offline review reproduced thirteen
sessions with zero grants. Both SSD observations showed running
engines with no active commands. Wi-Fi stayed fenced and translation
was off in both samples. The buffers remained unbound. All six
allocations returned. No production or hardware policy changed.

### 2026-12-24 · Recorded damage replay scope

Starting at `dc9ac735c` with unchanged pins after checking origin/main
`7ee349d83` and #681, #672, #671 and #669. Replay the fourth-tier
desktop's ordered physical rectangles and update boundaries through
the two private slots. Separate derived near-full stress cases from
the recorded trace. Compare hybrid and whole tiles in the passive
CPU diagnostic, check the independent consumer in Q35 and stage one
automatic trial. Keep both buffers unbound and the existing display,
PSR, GPU wake, reset, retirement, mappings, VT-d, USB timing, production
scheduler, SSD and Wi-Fi fencing unchanged.

### 2026-12-24 · Recorded desktop damage replay handoff

Staged `540892cf10ac877a` from clean `de70a7a05` with widgets
`4c05fc09ce10`, apps `0f24b0aacbbc` and ports `d1868d11259b`.
The [recorded replay](macbookpro12-1-flip-evidence.md#recorded-desktop-damage-replay)
reproduces all 625 updates and 933 rectangles of the verified fourth-tier
session. Four extra stress cases and their catch-ups are reported
separately. Hybrid runs first, followed by whole tiles. The expected
6.21% reduction in copied bytes across recorded updates is geometric.
Native CPU timings remain pending.

Host and Q35 passed 1,272 updates and six allocation returns. All
twelve injected failures retained both buffers. The final two cursor
rectangles touch ten tile rows across their two positions. Corrected
the initial test expectation of six after checking the trace. All
47 related and 397 boot tests passed. Thirteen prior captures replayed
with zero grants. The synthetic final snapshot used 111,431 bytes.
Q35 refused the physical probe on the exact stage, showed timed Help,
saved logs, unmounted and reset despite the existing svscan warning.

The launcher and collector are in
`hardware-macbookpro12-1/damage-540892cf10ac877a`. Dry-run checks
verified the VM evidence, USB 8ADF-57E0, Ubuntu EFI, normal payload
67797f99737744c2, recovery f9cbab44a38847a8 and the archived prior
diagnostic 7ccfd60833f6eb64. GRUB reported the unprivileged lookup
warning. Direct inspection confirmed empty next_entry. No installation
or boot selection yet. Only the prior diagnostic slot is replaced on
launch. Use collect.py after automatic Ubuntu return. Both private
buffers remain unbound. No production or hardware policy changed.

### 2026-12-24 · Incomplete damage trial and early log capture scope

The operator saw continuing power metrics at the console and no
desktop on `540892cf10ac877a`. Ubuntu returned with a different boot
ID. The EFI files, menu, trial and both standard payloads verified.
GRUB next_entry was empty. All 529 prior USB files matched their
original hashes with no new session. The collector stopped at its
metadata check. Keep incomplete.json and workspace-incomplete.json
in the original trial folder. No native timings, completed replay,
safe exit or automatic return are established by this run.

Starting at `d4c2349df` with unchanged pins after checking origin/main
`7ee349d83` and #681, #672, #671 and #669. Reproduce the risk of
losing the boot log prefix before the workspace opens. Test early
capture in the isolated damage image and validate a replacement in
Q35. Keep the same replay, timing guards, hardware gates and USB policy.

### 2026-12-24 · Early capture retry handoff

Release `d870fe48f73f6717` staged from clean `c3f3a0de2` with unchanged
pins. The [logging regression](macbookpro12-1-flip-evidence.md#damage-replay-startup-log)
reproduced the pre-directory refusal with late reservation and passed
with early reservation at 94,209 and 131,072 bytes. A second simulation
using surrounding text from the previous hybrid session reproduced both
outcomes at 94,872 bytes. The synthetic final snapshot was 111,472
bytes. The standard workspace and ring suites, 47 related tests and
thirteen archived replays passed. The graphics probe object matched
the earlier build. The RAM consumer results in the new folder are
preserved from the original damage fixture. No replay code changed.

Exact-stage Q35 verified the early marker in all three snapshots,
refused the physical probe, rendered Help, saved logs, unmounted and
reset despite the existing svscan warning. Launcher dry run verified
the USB, Ubuntu EFI, VM evidence, standard payloads and the prior
incomplete archive. GRUB emitted its unprivileged lookup warning.
Direct inspection showed empty next_entry. No installation or boot
selection yet. On launch, replace only the archived 540892cf10ac877a
diagnostic. Use launch.py and then collect.py on return under
`hardware-macbookpro12-1/damage-d870fe48f73f6717`. Native recovery
and timing remain unverified. All hardware safeguards remain in force.

### 2026-12-24 · Recorded desktop replay returned

The operator confirmed desktop startup. Release `d870fe48f73f6717`
created only session `0006635b5a15e5eb-00` on USB 8ADF-57E0. Only
`.srvros/meta` changed among existing files. Early capture verified
in all three snapshots. Workspace logging started after 90,815 bytes.
Help ran for 15,004,278 µs and the desktop exited safely despite the
existing svscan warning. Ubuntu returned with a different boot ID.
The menu, Ubuntu EFI, both standard payloads and trial verified.
Direct inspection confirmed empty next_entry despite GRUB's disk
lookup warning. Retain the incomplete first attempt separately.

The [native replay](macbookpro12-1-flip-evidence.md#native-recorded-damage-result)
passed all 1,272 updates. Hybrid saved 4.42% across the recorded
trace and 5.23% on fragmented updates. Whole tiles won all eight
synthetic stress comparisons. Reverse the fixed order and repeat
matched shapes before selecting a threshold.

All 48 related tests passed. Fourteen archived sessions replayed
with zero grants. The SSD engines were running with no active
commands in both observations. Translation was off and Wi-Fi stayed
fenced. Both buffers stayed unbound, with no GPU wakes or writes
from the probe. All six allocations returned. No scheduling, USB
timing or hardware policy changed.

### 2026-12-24 · Reversed trace and matched shapes scope

Starting at `72207ce28` with matched pins after checking origin/main
`7ee349d83` and #681, #672, #671 and #669. Run the recorded damage
sweeps with whole tiles first. Compare equal pixel areas for horizontal
and vertical damage, contiguous and fragmented, with balanced policy
order on both slots. Test the early and workspace capture budgets,
the independent RAM reader and the exact stage in disposable guests.
Leave desktop policy, USB timing, PSR, GPU wake, bindings, reset,
retirement, VT-d, SSD and Wi-Fi fencing unchanged.

### 2026-12-24 · Tiles-first and 240 matched comparisons staged

Implementation `b8a5a12f7`, release `9c3c012beb99385f`. The deterministic
host check and independent Q35 consumer passed 2,234 updates, both
slot restorations and all six returns. Each of twelve injected faults
stopped publication and retained the buffers. 449 Python tests passed.
The archived geometry matched the 933 rectangles. All fourteen prior
sessions replayed with flipping blocked. The in-memory log rehearsal
retained the full 165,722-byte synthetic exit snapshot. Real boot and
workspace log tests preserved 262,144 bytes and refused late reservation.

The exact image reached Help on Q35, refused hardware probes, preserved
all three snapshots at the larger limit, unmounted and reset. Launcher
dry run verified USB `8ADF-57E0`, the prior diagnostic and both normal
payloads `67797f99737744c2` and `f9cbab44a38847a8`. Unprivileged GRUB
device lookup warned as before. Direct inspection confirmed an empty
`next_entry` and the previous custom menu. Nothing installed or armed.

Local archive `../hardware-macbookpro12-1/shapes-9c3c012beb99385f/`
contains the exact stage, evidence, guarded one-shot launcher and
`collect.py`. After Ubuntu returns, check the matching receipt and
compare the reversed trace with `d870fe48f73f6717`. Report the paired
results by shape before considering any switch. Native results pending.
All work stays in private RAM with the inherited display unchanged.

### 2026-12-24 · Tiles-first and matched shapes returned

Release `9c3c012beb99385f` returned automatically from Help. The
collector verified session `0006635bd52e1ec0-00`, all three cumulative
snapshots, the installed trial, Ubuntu files, standard and recovery
payloads and the empty one-shot selection. Unprivileged GRUB lookup
warned again. The environment file confirmed `next_entry=`. The
workspace added one session and only updated existing metadata.

All 2,234 updates passed. The [matched results](macbookpro12-1-flip-evidence.md#native-matched-shape-result)
show hybrid saved 4.47% on recorded geometry and 5.30% on fragmented
updates, consistent with 4.42% and 5.23% in the opposite order. No
universal area threshold emerged. Whole tiles won 90/90 matched
comparisons where tracking saved no lines. Checking pending rectangle
alignment offline identified 24 recorded opportunities without extra
lines. Their aggregate advantage was under 0.6 ms in each boot before
decision overhead. No change to the desktop policy.

Both private buffers remained unbound, all 8,320 shadow entries were
restored and all six allocations returned. No GPU wake, writes,
retirement, reset, VT-d activation or changes to PSR, USB timing or
scheduling. Both SSD engines were running with no commands in flight
in both samples. Wi-Fi stayed fenced. The offline review now verifies
15 distinct boots with zero grants. Device visibility, reader retirement
and continuous ownership remain unproven.
All 54 related offline replay and refusal tests passed.

### 2026-12-24 · Standard Home scanline integration scope

Starting at 3f3fda302 after reviewing origin/main 7ee349d83 and
#672, #671, #681 and #669. Integrate the Pro Home hotkeys and ordinary
session from 4a570cf33 with the matched apps 0f24b0aacbbc, widgets
4c05fc09ce10 and ports d1868d11259b. Replay oversized motion before
selecting bounds. Limit changes to this Pro's Home recipe, read-only
scanline observation, desktop uploads, tests and staging. Keep the
shared 10 ms allowance and ordinary fallback. No changes to production
scheduling, timers, USB, PSR, SSD, Wi-Fi fence, VT-d or GPU permissions.

### 2026-12-24 · Home scanline policy and qualification

The Home integration combines 4a570cf33 with the display work on
#672. Use `make pro121-home` then stage with
`python3 tools/hardware_boot.py stage --desktop-volume 8adf57e0 --pro121-home`.
The existing Home recipe selects the ordinary app set, gestures,
lighting and sound keys. The dedicated kernel includes the passive
boot census and the two read-only desktop observation pages. It has
no forcewake adapter. Timed Help and automatic diagnostic commands
are absent. The Home provider opens after the log starts and closes
before the exit snapshot. The retained ring and Wi-Fi fences, CPU
alias checks, inherited mode, timing and mapping checks must pass.
Failed sampling disables hints. Ordinary uploads remain available.

`python3 tools/pro121_home_replay.py ../hardware-macbookpro12-1`
replays the pinned fourth-tier movement and all 1,646 phases of
height-only candidates. In 32 modeled streams of 408 moves, the
1,056 / 1,104 / 1,120 row choices yielded 637 / 535 / 490 potential
intersections and p95 response estimates of 15,901 / 16,013 / 16,077
µs. With 250 µs added wake jitter the counts were 624 / 520 / 475.
The model uses observed positions, median composition cost and
uniform strip timing. It cannot establish physical tear freedom.
No admitted model overlap or overrun. Nine of ten height-only
candidates fit 1,120 rows and peaked at 2,524 µs. Keep the 3,000 µs
reserve and 1,850,000 pixel limit. No area increase.

A deterministic test caught a 9,999 µs hint returning at 10,003 µs.
Allow 20 µs for re-entry inside the shared 10 ms budget. Count a
late yield in full and sample afresh before writing. A delayed task
can still exceed the requested wait. No retry after strip zero, no
wait with a service window or temporary root held. Disable timing
on an admitted copy overrun. Exact full repaints, oversized and
fractional uploads use ordinary copies.

`make test-pro121-home-scan` and `make vm-pro121-home-scan` run the
same kernel decisions and user retry loop against synthetic data.
The first VM stopped before the test because the guest omitted SSE
setup. After matching the other Q35 fixtures, both passed all phases,
shared allowance, late return, invalid mapping, changed rectangles,
missing ring, timing and cleanup tests. The prior launch fixture
passed 52,672 phases. No production scheduler, USB timing, PSR, GPU
mapping, retirement, reset, VT-d, internal storage or radio policy
changes. The physical Home path still requires native qualification.

#### 2026-12-24 — Attended Home trial ready, native result pending

Clean source `a9cd1f915` staged as `7b9305b9337b741b` on the Pro
display branch. The 430 Python checks and five input regressions passed.
The exact image booted through the Ubuntu EFI loaders and GRUB in
Q35 with a disposable GPT workspace. It declined the Pro hardware
profile. Monitor Home saved Text and unmounted. Hardware timing remains
unverified on this image.

Local handoff is `hardware-macbookpro12-1/home-scan-7b9305b9337b741b`.
The launch dry run matched the payload, EFI backups, current
`67797f99737744c2`, recovery `f9cbab44a38847a8` and USB baseline.
Unprivileged grub-editenv printed device warnings. The direct environment
read showed an empty next_entry. Root checks the full menu and pending
selection before installing. Reuse only the archived `9c3c012beb99385f`
trial slot. Leave Ubuntu as default. No boot selected during preparation.

Capture the launcher's checklist before the one-shot reboot. Check
diagonal drags, reversals, release, scrolling and keys. Home is untimed.
Exit with Ctrl+Alt+Esc, wait for the USB unmount confirmation and type
`reboot`. On return use `python3 -I collect.py` in the handoff directory.
Check observations against admission, wait, fallback, overrun and
cleanup counts. Synthetic return tests accepted a complete example
and flagged an overrun with scheduling disabled for review.

#### 2026-12-24 — Standard Home native scanline return

Release `7b9305b9337b741b`, source `a9cd1f915`, session
`0006635c3c8aca46-00`. The collector verified and archived all four
logs. The boot and exit snapshots were 92.18 seconds apart. The
inherited 2560 × 1600 mode passed 1,997 boot scanline samples. The
observer stayed active and valid through shutdown and released cleanly.

All 1,583 desktop frames had a corresponding update. Of 1,772 rectangles,
1,475 used scanline scheduling, including 215 taller than 1,056 rows.
That covers 93.1% of the 1,584 size-eligible rectangles. Another 109
reached a timing or retry limit and 188 exceeded the size bounds.
Both paths used ordinary copies. The kernel issued 357 retry hints.
Peak charged wait was 9,996 µs per update. No admitted copy overran
its reserve and scheduling never disabled. These counters do not
measure visible tears or end-to-end input latency.

Help recorded scrolling and a normal exit. The logs include F1/F2,
F5/F6 and F10–F12. The desktop reaped both children, had no pending
or dropped UI log entries and returned status zero. PID 6 exited
with status 143 at shutdown, consistent with the bounded SIGTERM
path and the earlier Home hotkey run. Its identity is absent from
the retained launch lines. Graceful exit of every app remains unproven.

Both AHCI observations showed the engines running with no active
commands. The reservation held, Wi-Fi remained fenced and both
translation samples were off. The graphics census recorded no wake,
writes or grants. Only session logs and filesystem metadata changed.
Ubuntu returned with a new boot ID, an empty GRUB next_entry and
verified trial, current, recovery and Ubuntu EFI files. The exit
snapshot precedes panel restoration and USB unmount. No boot armed.

The operator reported smooth dragging with occasional visible tears
and found the experience generally satisfactory. Treat this release
as the baseline for responsive dragging in standard Pro Home. Visible
tearing remains an open issue. The session totals cannot identify
whether a particular tear coincided with a timing fallback, an
oversized rectangle or a scheduled copy.
