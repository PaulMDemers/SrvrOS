# MacBookPro11,3 / A1398

Updated 2026-12-25. Native RAM console, raw trackpad input, keyboard
text entry and USB report persistence passed. Trial 05 verified battery source changes,
both fans, panel brightness keys and audio hotkeys. Trial 06 verified two
keyboard brightness levels and automatic off. Trial 07 verified full-range keyboard lighting and one clean SuperSpeed return on retry.

## USB warm reboot comparison for MacBookPro11,2

**Start at the first xHCI sample of boot B.** In [Trial 09](#trial-09-usb)
the same drive stayed connected through SrvrOS A → GRUB → SrvrOS B.
A exited at 5000 Mb/s. B already saw the USB 2 peer before SrvrOS
requested firmware ownership, reset the controller or enumerated storage.
Ubuntu booted only after B and found SuperSpeed on its first attempt.
The final Ubuntu speed alone would have hidden the fallback.

| Trial 09 observation | A | B |
| --- | --- | --- |
| Entry time on that boot (µs) | 62754 | 62802 |
| SS / HS PORTSC at entry (hex) | 00081203 / 000002a0 | 000802a0 / 00000e63 |
| XUSB2PR / USB3_PSSEN at entry (hex) | 00003fff / 0000003f | 00003fff / 0000003f |
| Desktop workspace root port / Mb/s | 16 / 5000 | 1 / 480 |
| Console port_changes during halt | 0 | 0 |

The two clocks restart independently. An unchanged halted register
does not establish continuous electrical link. The interval still includes
late shutdown, platform reset, firmware, loader and time before B's entry
sample. The 11,2 report is a reason to compare traces. A shared cause
has yet to be established.

### Reproducing the observation on another unit

1. Identify the local controller, protocol ranges, connector's two root
   ports and workspace device. Confirm the starting speed. The 11,3
   uses Intel `8086:8c31` revision 05 and a directly attached drive.
   Derive the mapping independently on 11,2. Keep its own board, storage,
   recovery and DMA ownership checks. Avoid enabling the 11,3 profile
   or copying its port writes, timing assumptions or PCI offsets.
2. Start with read-only samples. See [trace fields and sampling](../../kernel/diagnostics/pro113_trace.inc)
   and the `p113_record` call sites in [xhci.c](../../kernel/src/drivers/xhci.c).
   Read entry after capability mapping and before the ownership request.
   Skip port reads while CNR is set. `ffffffff` means unavailable, including
   the ownership field before legacy capability discovery.
3. Keep AC, connector, drive, payload and warm restart path fixed across
   both attended boots. Confirm saves and clean unmounts. Record shutdown
   on video through screen blanking to retain the post-unmount samples.
   Collect each boot separately. With this trace format, extract the rows
   from one session directory at a time.

   ```sh
   grep -E '^usb08 (entry|firmware|owned|reset|running|scanned) ' boot.log
   grep -E '^(usb08 desktop |pro113-link: )' exit.log
   ```

4. Compare A's desktop, retirement, handoff and final halt with B's entry.
   If B starts at SS-U0, find the first change through ownership, reset,
   start and scan. Check negotiated speed after enumeration because a
   transient SS-other during reset also occurred on the successful A boot.
   Capture Ubuntu's **first** attempt, subsequent retries and final speed
   before replugging. Report each pair, including incomplete runs.

### Comparing shutdown policies

[Handoff code](../../kernel/diagnostics/pro113_usb.inc) and
[the host fixture](../../tools/test_pro113_usb.c) are in `43c9626e9`.
Run these host tests from the repository root, without attaching a drive.

```sh
make -f Makefile -f kernel/diagnostics/pro113.mk test-pro113-usb
make -f Makefile -f kernel/diagnostics/pro113.mk PRO113_NO_WPR=1 test-pro113-usb
```

The second policy keeps Disable Slot, halt observation and the system
reboot. It omits the shutdown warm port reset, its acknowledgements and
waits. A timing difference remains. Trial 10 is staged for this comparison.
Its two QEMU boots checked the workflow and identity refusal. Native evidence
is pending. Neither policy is a proposed default for other machines.

This branch records the tested base below. At publication, main
(`df3c86d9c`) had intervening xHCI edits and the 11,2 work in PR #681
had its own device scope. Review the sampling points against the receiving
branch before porting. No companion pin changes are needed here.

## Identity and ownership

The local branch is `device/macbookpro11-3/bringup`, based on
`61771159e2d21f3e30700863c835936bc722abcc` with its recorded submodules.
Scope covers this unit's inventory, setup and attended RAM trials. The local
process image lifecycle test fixture now handles directory preparation
for its existing directories.

Ubuntu 26.04.1 LTS, kernel `7.0.0-30-generic`, booted via UEFI on board
`Mac-2BD1B31983FE1663` with firmware `478.0.0.0.0`. The CPU is an
i7-4870HQ with 15.5 GiB of memory visible to Linux.

| Component | Ubuntu observation |
| --- | --- |
| Internal display | NVIDIA GT 750M `10de:0fe9` at `01:00.0` uses nouveau, reports boot VGA and has the enabled eDP connector with 2880×1800 preferred mode. |
| Other graphics | Intel `8086:0d26` at `00:02.0` uses i915 and reports boot VGA off. apple-gmux binds to PNP device `00:01`. |
| Input | Apple internal keyboard and trackpad `05ac:0262` with 156-byte and 27-byte HID report descriptors. |
| Audio | Cirrus Logic CS4208, NVIDIA GPU 42 HDMI/DP and Intel Haswell HDMI. All three controllers use snd_hda_intel. |
| Storage | APPLE SSD SM0256G on Samsung AHCI `144d:a801`. Replacement history unknown. |
| Wireless | Broadcom BCM4360 `14e4:43a0` binds to bcma-pci-bridge. A separate Netgear USB adapter `0846:9055` uses rtw88_8822bu. |

The local capture at `build/hardware/20261224-001137/` contains all 17
ACPI tables and both topcase descriptors. The collector reported no missing
or partial reads. The descriptors match the earlier unprivileged capture
byte for byte. Keep raw data local.

## Development checks

- Host checks, 35 Linux inventory tests and the ISO and USB image builds
  passed. All captured ACPI lengths and applicable checksums matched.
- QEMU passed the system ABI, 498-command CLI, shell editing, UEFI USB input
  and display service checks. The guest tests ran separately from the core
  suite. Both image hashes were unchanged afterward.
- The process image lifecycle host test passed with the fixture change.
  The broader core suite still has failures. See the local logs in
  `build/setup/` for details.

## Capability ledger and next step

Ubuntu remains the default and recovery OS. The working console
is preserved as `srvros-previous`.
No boot is armed. Native return without input, full keyboard coverage,
headphone routing, screenshot persistence, SuperSpeed recovery, networking, sleep and
persistent Home remain open.

The Ubuntu default and boot backup were verified before rehearsal. Console
release `4f8bd41804bc2f84` uses only `srvros.storage=ram`. QEMU booted
through the unit's Ubuntu EFI loaders with no PS/2 controller or USB devices.
The console showed `srv>`, reported AHCI disabled and mounted the initramfs
filesystem. After a QMP reset, GRUB had consumed its one-shot choice and
selected entry zero. The matching Ubuntu 7.0.0-56-generic kernel launched
a minimal test initramfs and powered down. The staged hashes still matched.
This checks reset recovery in a VM. It does not establish automatic guest
reboot, full Ubuntu startup or physical recovery.

**Native trial 01, 2026-12-24.** The operator reached the terminal on
`4f8bd41804bc2f84` and entered `reboot`. Ubuntu returned on kernel
`7.0.0-56-generic` with a new boot ID. GRUB consumed the one-shot choice,
Ubuntu stayed first in firmware and the installed and backup payloads
still match the rehearsal. The RAM profile produced no persistent guest
report. The operator confirmed typing `reboot` on the built-in keyboard.
This verifies basic console typing. The display mode and input driver remain
unverified. Preserve this console release as fallback.

**Native trial 02, 2026-12-24.** Release `adfbb9e3ade00b64` used the
console kernel and compact v10 capture image. The native `05ac:0262`
revision `0225` Type 2 report recorded 320 frames including 317 contact
frames, up to two simultaneous contacts, 90 button-down frames and three
lifts. No malformed reports or transport errors occurred. The built-in
keyboard produced 17 reports with zero drops and the exact text `AaZz09`.
The final string does not establish which editing keys were used.

The panel photo confirmed USB unmount and the expected halt. After Ubuntu
returned, the report and completion checksums matched the run and release.
All six prior non-request files were unchanged. The previous Ubuntu boot ID
matched the preparation record. No separate launch receipt was available.
Ubuntu remains first and GRUB has no pending selection.

**Native trial 03, 2026-12-24.** Release `d278ec954ebac73a` passed the
attended v11 Type study desktop trial. The operator reported that everything
worked. The Apple Type 2 device recorded 1,426 desktop motion events,
including 305 while pressed, and 12 button transitions. There were no
cancellations, queue overflows, malformed reports or transport errors.
Desktop exit and keyboard input passed. The exact text was `AaZz09`.

Ubuntu returned with a new boot ID and no pending GRUB choice. The saved
report and completion marker passed both checksum checks. All nine prior
content files matched. The request was consumed and the workspace metadata
changed. No independent unmount photo or latency measurement was collected.

## Combined desktop trial 04 · native return 2026-12-24

Comparison with the [MacBookPro11,2 inventory](macbookpro11-2.md) applies
to these two units. Matching device IDs provide test candidates. Firmware
and wiring still determine which services may start.

| Hardware | Common ground and differences | Trial 04 |
| --- | --- | --- |
| CPU and RAM | i7-4870HQ, 16 GiB installed | Observe CPU temperature in System. |
| Display | Intel `8086:0d26`, HM87 `8086:8c4b`, 2880×1800. The 11,2 starts on Intel. This 11,3 starts on NVIDIA with GMUX. | Keep the firmware framebuffer at 2×. No Intel takeover or routing changes. |
| USB and input | xHCI `8086:8c31`, Apple `05ac:0262`, flash drive `13fe:6700` | Test two-finger scroll, secondary clicks, drag, keyboard shortcuts, saves and reopening. |
| Analog sound | Controller `8086:8c20`, CS4208 `1013:4208`, subsystem `106b:5e00` | Existing HDA driver selects the Pro11,2 codec path. Listen for speaker output and optionally test the wired jack. Leave display audio alone. |
| Radio and camera | BCM4360 `14e4:43a0`, Bluetooth `05ac:8289`, camera `14e4:1570`. External wireless adapters differ. | Inventory only. |
| Internal AHCI | 11,2 uses `144d:1600` and SM0256F. This unit uses `144d:a801` and SM0256G. | RAM root and designated USB workspace only. |

The host test of `laptop_pro_display_match` rejected this unit's valid
27,681-byte DSDT. The 11,2 check requires 27,679 bytes and a specific
hash. Expect unavailable panel controls and SMC fan samples. Keep the
existing identity checks. No optional AML probing, battery experiments,
fan control, sleep or GPU power changes.

Release `0632a5a9ee4d26a8` uses the v36 desktop profile. The local compact
image uses 42 MiB because the stock app set exceeded 40 MiB. The first
rehearsal reached Text save but failed the screenshot because the compact
recipe omitted `shotworker`. Including the worker in the trial image fixed
the failure. Shared build recipes and device drivers are unchanged.

The exact corrected stage passed the QEMU GPT USB desktop and audio
checks. System opened, Text saved, a 1440×900 screenshot and session logs
were read back, and USB unmounted cleanly. The emulated audio test completed
at the console.

A separate QEMU capacity rehearsal needed a larger disposable fixture.
The stock test mounts 8,191 files using the older host budget and starts
the desktop on this kernel. With 32,586 filler files against the current
32,768 shared nodes, the same guest refused startup, created no session
and cleanly unmounted. Filesystem and file-content checks passed. Retain
the conservative host budget for media shared with older kernels.

### Native results

The operator reported a working desktop, gestures, app interaction and
sound. The firmware framebuffer was 2880×1800 with 2× scaling requested.
The retained logs show Help, System, Calculator, Text and Settings launching.
Desktop exit recorded 3,243 frames. The trackpad delivered 4,441 reports
without malformed packets or transport errors, 344 scroll events, two
primary taps and one secondary tap. One physical press suppressed a tap
candidate. Keyboard input recorded 70 reports and no drops.

Text saved and reopened 13 bytes. Ubuntu verified the matching 13-byte
`mbp113.txt` on USB. No screenshot file or save receipt was recovered.
The CS4208 completed one sound test without a driver error. Speakers
were selected at exit. Headphone switching remains unconfirmed.
The CPU thermal service recorded 127 samples and ended at 59 °C.

Battery status, fan readings, display brightness and hotkeys were reported
unavailable. This profile did not enable battery service. The SMC recorded
zero transactions and the laptop probe declined register access. These
results say nothing about physical fan operation. Identify the affected
keys separately from their actions. Next, compare read-only SMC identity
and keyboard reports on this unit before considering any new driver gates.
Keep GMUX and display routing unchanged.

Ubuntu returned with the expected preceding journal boot, the installed
release pair intact and no pending boot choice. The single matching USB
session contained boot, rotating and exit logs. All 12 prior files outside
the metadata sidecar matched. The exit snapshot precedes unmount.

## Trial 05 · verified native return

Can a unit-gated RAM desktop deliver two fan readings, battery source
transitions, panel brightness and function-row controls together? Use
private build objects for SMBIOS, the existing SMC reader, GMUX, GUI and
deskd. Retain the pinned runtime and the console. Reject unexpected
identity or register responses, restore panel level on normal exit and
collect USB logs before assessing hardware. No fan, GPU or SMC key writes.

**Staged release `38ca1a03e90184d7`.** The private build in
`kernel/diagnostics/pro113.mk` uses the same desktop and USB profile as
trial 04. It requires matching SMBIOS model and board, Crystal Well host
bridge, HM87, the Apple NVIDIA subsystem and the captured DSDT. The Intel
graphics function was absent from the previous native probe path and is
not required. No changes to GPU visibility or ownership are requested.

The SMC worker checks two fans and seven battery descriptors. It samples
the adapter before and after each battery read. The existing Pro11,2
reader retains its diagnostic prefixes. Indexed GMUX must report 4.0.8,
maximum 1023 and a stable initial level. Settings and F1/F2 use readback
and restore the raw starting level on normal exit. On timeout or drift
further panel commands stop. F10 toggles mute, F11/F12 change volume.
F5/F6 are observation only. Use Ctrl+Alt+Esc to exit.

Host tests passed for board and DSDT rejection, paired fan and battery
readout through AC/DC/AC, GMUX timeout, drift, range and restoration.
QEMU rejected hardware access and passed the exact-stage desktop, Text,
screenshot, audio and unmount checks. The checklist opened in Text and
was visually verified.

The Ubuntu installer confirmed the captured DSDT and GMUX maximum.
All seven battery and adapter keys, fan count and both fan speed keys
matched the expected types and lengths. Installed bytes matched the
rehearsed release. Console recovery, USB contents and Ubuntu boot order
were verified with no pending one-shot selection.

### Native return

The operator reported that the trial worked as outlined, including
battery source changes, two fan readings, display brightness and the
F1/F2 and F10–F12 controls. F5/F6 only record presses in this build.
Ubuntu returned with the expected prior journal boot, matching EFI
payloads, console fallback and no pending selection. Ubuntu showed the
original 342/1023 panel level. This alone cannot verify restoration
before reboot.

Initial USB collection was blocked. Ubuntu timed out reading the device
descriptor on port `2-1` (error `-110`), where the workspace was attached
on the preceding boot. Reconnecting the drive restored access. The cause remains undetermined.


All four logs from one new session matched their USB copies and the
session identified release `38ca1a03e90184d7`. All 17 prior files outside
the metadata sidecar were unchanged. Ubuntu logged the same one-byte
exFAT bitmap size discrepancy before and after this trial. The exit log
precedes unmount and does not independently prove it.

- All seven battery key descriptors matched. AC → battery → AC completed
  with 74 samples and zero rejects. Discharge reached −2,365 mA at sample
  30. Remaining and full capacity estimates shifted across the transition.
  Treat the percentage as the SMC reading, not a calibrated measurement.
- Both fans were sampled together 81 times. Final readings were 2,160
  and 1,998 RPM. All 765 SMC transactions completed without failure and
  the worker drained without a partial pair.
- Six F2 and seven F1 presses produced 13 verified steps, reaching 63%
  then 28%. GMUX restored the initial raw 342/1023 on the 14th write.
  No separate Settings slider write was recorded.
- All 12 mute and volume requests succeeded within the trial's 25% cap.
  F5 and F6 generated six and thirteen presses respectively. Keyboard
  illumination changes remain untested.

## Trial 06 · keyboard backlight verified, USB speed recovery open

Can bounded F5/F6 control coexist with the verified sensor services and
a clean USB return? Use the private 11,3 build, a separate explicit SMC
profile, and controller retirement after storage flush on monitor reboot.
Check the SMC transport, desktop input and shutdown, then compare Ubuntu
enumeration on the same port before any replug. Keep the console fallback.

Release `1c038ed3e5c28a10` selects `srvros.smc=pro113-keys`. The original
v36 profile remains read-only. The worker verifies both fan channels and
all battery metadata before checking the two-byte LKSB descriptor and
attributes. Start with the keyboard dark. Press F5 to establish off, then
test levels 32 and 64, step back to zero, and exit at 32 to verify the
automatic off command. No fan control or changes to GPU routing.

The previous monitor reboot flushed storage without retiring xHCI.
This private trial also stops xHCI after the final flush and before the
ACPI reset. It retains controller allocations. If the stop is unverified,
the monitor reports the failure and does not request reset. Leave the
drive connected in the same port on return. Record the first Ubuntu
enumeration attempt before unplugging anything. One successful reboot
cannot establish the cause of the earlier timeout.

The host model passed read-only isolation, invalid LKSB metadata,
off-first behavior, limits, AC/DC/AC reads, automatic off and failed-write
containment. The exact-stage QEMU rehearsal opened the checklist, saved
Text, screenshot and logs, unmounted the disposable GPT workspace, stopped
xHCI and reset. The workspace matched its post-unmount bytes after reset.
Native acceptance needs visible light changes and the Ubuntu port history.

### Native return

Two new boot and exit pairs matched the trial 06 release. All eight logs
matched the USB originals. The 21 prior files outside the metadata sidecar
were unchanged. Ubuntu returned first with the console fallback intact.

| Session | Keyboard light | Battery / paired fan samples |
| --- | --- | --- |
| First | Six increases, four decreases, automatic off from 64 | 37 / 45 |
| Second | Three increases, two decreases, automatic off from 32 | 60 / 68 |

Both matched LKSB attributes 0x50, reached level 64 and finished at zero.
All 24 refusals were attempts beyond the requested limits. No light command
errors, SMC failures or rejected battery samples occurred. The operator
confirmed both visible brightness levels and automatic switch-off on exit
in both sessions.

The operator confirmed the drive stayed connected through both trials
and the return to Ubuntu. Ubuntu detected the workspace drive at 1.78 seconds with no descriptor
timeouts or disconnects in this boot's journal. The original collector
watched only SuperSpeed path `2-1`. The volume mounted on `1-1`, its
verified USB 2 peer on the same connector, at 480 Mb/s versus the original
5 Gb/s. Detection succeeded, but SuperSpeed recovery remains open. The
session logs end before controller retirement. They cannot establish
whether the controller stopped on either reboot.

## Trial 07 · full-range lighting and one SuperSpeed return

Release `94579c55a90d1606` selects `srvros.smc=pro113-range` in the
private RAM build. The previous bounded profile remains separate.
After matching fan, battery and LKSB metadata, F5 establishes off.
F6 steps by 16 through 240 and then 255. F5 reverses that sequence.
Held keys and the focused Settings > Devices slider can replace pending
targets. Check visible low, middle and full brightness, then leave the
keys lit and confirm off on desktop exit. Check paired fans, battery
and panel keys again. The exit log reports slider requests, merged
changes, limits and worker completion.

Start with the same workspace connected at 5 Gb/s. The exit snapshot
records the mounted drive's root port, negotiated speed and peer state.
After unmount and flush, the monitor reboot path attempts one warm port
reset only for the identified direct SuperSpeed workspace on port 16
of this unit's Intel controller. It requires a quiet USB 2 peer, a stable
link, storage retirement and Disable Slot completion. A 480 Mb/s fallback
skips the reset. The existing terminal controller halt follows. Photograph
the handoff result because logging ends before retirement.

The host models exercised full-range commands, write merging, automatic
off, identity refusal, retirement failure, stale completion, timeout and
link loss. The exact staged GRUB/QEMU run verified the checklist, desktop,
workspace persistence, refusal of the native handoff on Q35, controller
halt and ACPI reset. Physical acceptance requires the operator's observations,
matching exit logs and first Ubuntu port history without unplugging.
Report 480 Mb/s detection separately from 5 Gb/s recovery.

### Native return

The operator saw only the console. The installed desktop release and
recovery payload still matched their archives. No saved log identifies
the release that ran. Ubuntu recorded eight SuperSpeed descriptor
timeouts on the first return and failed to enumerate the drive.
After reconnection at 5 Gb/s, all 30 file hashes and eight directory
paths matched the pre-trial backup, including four earlier sessions.
There was no new session, partial log or trial 07 release marker.

The unmounted UDisks filesystem check passed. On remount Ubuntu repeated
the unclean-volume and allocation bitmap size warnings. The latter also
appeared on earlier boots. SrvrOS disables writes on dirty exFAT volumes,
and the desktop trial requires a writable workspace. Either missing USB
enumeration or a refused mount could explain the console. No native
evidence distinguishes those paths or confirms execution of the reset.
Full-range lighting and SuperSpeed handoff remain unverified.

After clean unmount the primary exFAT flags were `0x0002` (dirty).
The detailed read-only check reported a 59,149-byte allocation bitmap
where Ubuntu expected 59,148 bytes. It declined the fix and printed a
clean summary. No repair was performed. The measured flags block SrvrOS
workspace writes, but the native boot's flags were not captured.

### Trial 07 retry preparation

UDisks repaired the unmounted workspace. Both offline checks passed.
Neither warning recurred on read-only remount. All 30 files and eight
directory paths matched the backup. The unchanged installed release and
console fallback passed preflight. The drive was left connected at 5 Gb/s
and unmounted. The retry uses a separate four-session baseline. Capture
the messages above the prompt if the desktop again fails to open.

### Trial 07 retry result

The operator reported success for the observable checks. All four new
logs matched the USB originals and release `94579c55a90d1606`. The 29
previous files outside the metadata sidecar were unchanged.

F6 and F5 requested all 16 steps each way between 0 and 255. All 12
slider requests matched their responses, ending at 127. The worker
merged 14 requests, reached 255 and switched off automatically with
zero errors. All 11 refusals were limit events. The display returned to
342. There were 66 battery samples on AC and 74 paired fan samples,
with no battery rejections or SMC failures.

The exit snapshot showed 5 Gb/s on port 16. Ubuntu detected the drive
on its first SuperSpeed attempt at 1.65 seconds and mounted it without
the earlier exFAT warnings. No disconnect or retry appeared in the
return trace. This confirms one successful return. The USB log closes
before the handoff, so the reset branch and its effect remain unconfirmed.

### Trial 07 repeat plan

Measure three additional attended warm returns on the same release and
connector. Capture each Ubuntu boot before any replug. Require a fresh
matching desktop session, 5 Gb/s native exit, clean unmount and first
attempt Ubuntu SuperSpeed detection without retries or intervention.
Record post-unmount handoff status separately. Stop on a failure or
missing evidence. Keep the earlier successful retry separate from the
three additional observations.

### Trial 07 repeat 1 of 3

The exit snapshot recorded the mounted drive at 5 Gb/s on port 16.
Ubuntu first announced a high-speed attempt at 1.104 seconds on the
USB 2 peer. It announced SuperSpeed at 1.766 seconds and identified the
workspace at 1.783 seconds. Only the SuperSpeed path produced a device
identity. There were no reported descriptor errors, disconnects or exFAT
warnings. The drive returned at 5 Gb/s, but this misses the single-attempt
criterion. The trace does not prove that the USB 2 attempt completed.

All four logs matched the USB originals. The 64 KiB exit snapshot had
rolled past the command line. Exact overlapping bytes tied it through
both session snapshots to the boot log for release `94579c55a90d1606`.
The one-shot selection cleared. The operator reported a clean exit and tentatively
recognized `reset-5000`. The trace shows no disconnect. The two attempts
remain recorded. Repeat 2 was prepared with the same release after
review, with 38 files and six prior sessions verified. No override was set.

### Trial 07 repeat 2 of 3

The operator confirmed `reset-5000` and reported the shutdown message
as shown. The exit log recorded 5 Gb/s on port 16. Ubuntu tried the USB 2
peer at 1.142 seconds, started SuperSpeed detection at 7.170 seconds and
identified the workspace at 7.187 seconds. Only the SuperSpeed path
identified a device. No timeout, disconnect or exFAT warning was logged.
All four new logs matched their archived copies.

Both repeats recovered at 5 Gb/s. Neither met the single-attempt criterion.
The delay between attempts grew from 0.66 to 6.03 seconds. The confirmed
reset does not establish the cause of the delay. Repeat 3 was prepared
unchanged after review. The offline check passed, 42 files and seven
sessions were backed up, and the drive was unmounted with no boot override.

### Trial 07 repeat 3 and series outcome

The operator confirmed `reset-5000`. Ubuntu identified the workspace on
the USB 2 peer at 1.172 seconds. The UUID resolved to the same drive at
480 Mb/s. There was no SuperSpeed attempt, descriptor error, disconnect
or exFAT warning in the return trace. All 12 archived logs across the
three runs matched the original USB files.

| Repeat | SrvrOS exit | Handoff observation | Ubuntu detection sequence | Final speed |
| --- | --- | --- | --- | --- |
| 1 | 5 Gb/s | Tentative reset-5000 | USB 2 attempt, then SuperSpeed | 5 Gb/s |
| 2 | 5 Gb/s | Confirmed reset-5000 | USB 2 attempt, then SuperSpeed | 5 Gb/s |
| 3 | 5 Gb/s | Confirmed reset-5000 | USB 2 only | 480 Mb/s |

The workspace returned on all three repeats. Two returned at SuperSpeed,
and none met the first-attempt SuperSpeed criterion. The earlier successful
retry is separate. Reset completion before controller halt did not predict
the next OS's negotiated speed. The logs do not locate the transition
between controller shutdown, firmware and Ubuntu enumeration.

## Trial 08 · USB shutdown diagnostics

Release `61e73e43382b9a0d` retains the Trial 07 native reset policy.
The earlier `reset-5000` check ran before the controller halt. The stop
path clears Run and interrupt enable, verifies halted and ready status,
drains pending events and retains the DMA allocations until platform
reset. It does not hand the legacy semaphore back to firmware explicitly.
The earlier delay used one bounded timer call without recording its
return value. The new diagnostic uses bounded 50 ms waits with actual
elapsed times, targeting the same nominal 3.5 seconds. Timing can change.

The private build logs both root PORTSC values, USBCMD, USBSTS, legacy
ownership, and the Intel USB 2 routing and SuperSpeed enable registers.
The read-only controller observations require this board, trial profile,
PCI identity and protocol layout. All storage and port-reset write gates
remain in place. The early samples cover mapped entry, legacy ownership
before and after acquisition, controller reset, start and enumeration.
Entry precedes the legacy ownership read, so its ownership field is
unavailable. Compare boot.log with the desktop exit snapshot.

After unmount the only evidence is the console. Film from before typing
reboot through screen blank. Compare flushed, retired, handoff, pre-halt,
halt and the final hold. The collector records the first Ubuntu peer-port
trace even if the volume is absent. A stable halted register sample cannot
exclude unobserved link changes or isolate firmware from Ubuntu.

Host tests cover identity refusal, read-only sampling, unavailable ports,
a stable halt, a simulated peer transition and a failed delay. The staged
QEMU run covered the checklist, persistence, non-native refusal, unmount,
xHCI halt and ACPI reset. The console fallback remains pinned.

### Trial 08 native return

All four archived logs matched session `session-0006636e843040e9-00`.
The incoming SrvrOS entry, ownership and desktop snapshots showed SS-U0.
The controller briefly reported SS-other during startup reset and returned
to SS-U0 by enumeration. The desktop snapshot recorded 5 Gb/s on port 16.

The operator's shutdown frame showed `reset-5000`, controller stop and
SS-U0 to SS-U0 with zero reported port changes through the approximately
three-second hold. The final sample count was not visible. A halted
controller can retain a stale state, and the screen cannot establish
physical link continuity.

Ubuntu identified the workspace at 1.206 seconds on USB 2 peer 1-1 at
480 Mb/s. There was no logged SuperSpeed attempt, disconnect, descriptor
error or exFAT warning. The incoming SrvrOS snapshots predate this reboot.
The next useful comparison is an attended SrvrOS-to-SrvrOS warm restart
to sample the next entry before ownership and controller reset. That
changes the boot path and cannot by itself identify Ubuntu as the cause.

<a id="trial-09-usb"></a>

## Trial 09 · USB 2 fallback before second ownership claim

Release `9e4f92fcadd6d71f` keeps the Trial 08 kernel and USB policy
byte-identical and replaces the on-screen checklist. Start at 5 Gb/s.
Boot SrvrOS once, exit cleanly and record the shutdown. Select the same
current entry manually at the middle GRUB menu. Record the second exit
and let Ubuntu start by default. No automatic second boot is configured.

Compare the first shutdown with the second boot's earliest `usb08 entry`
before legacy ownership or controller reset. Firmware, GRUB, Limine and
PCI enable precede this sample. Compare the ownership, reset, enumeration
and desktop stages separately. If the second boot already sees the USB 2
peer, Ubuntu was unnecessary for that fallback. A stable SuperSpeed entry
alone cannot establish the cause of a later fallback.

The staged VM completed two boots and two ACPI resets in one QEMU process
with one GPT workspace. The test fixture auto-selected the current entry.
Both checklists appeared. The second session preserved the first session's
boot and exit snapshots. The host collector requires two distinct matching
sessions and the early native observations. Stop after a missed menu,
missing workspace or failed save and collect partial evidence.

Trial 09 installation verified against the two-boot VM receipt. Both EFI
payloads, all 50 USB files, the offline check and the 5 Gb/s link passed.
The workspace was left unmounted with Ubuntu first and no pending choice.

### Native return

Both sessions matched release `9e4f92fcadd6d71f` and all eight archived
logs matched the USB originals. The photos appear to show `reset-5000`
on A and `skip-480` on B. The operator confirmed `port_changes=0`
on both shutdown screens. Neither sampling window showed a change in
the two port status registers. A halted controller can retain stale
values, so the exact physical transition remains unresolved.

| Stage | A | B |
| --- | --- | --- |
| Entry before ownership | SS-U0 | HS-peer |
| Firmware and ownership | SS-U0 | HS-peer |
| Reset and controller start | SS-other | no-link |
| Enumeration and desktop exit | Port 16, 5 Gb/s | Port 1, 480 Mb/s |

B already showed `SS=000802a0 HS=00000e63` at 62,802 microseconds.
Both boots showed the same routing and enable values. Ubuntu subsequently
identified the workspace at 5 Gb/s on its first attempt at 1.254 seconds.
Ubuntu was unnecessary for the A-to-B fallback. These observations leave
late shutdown, platform reset, firmware, loader activity and the early
pre-sample interval unresolved. They do not prove that the port reset
caused the fallback.

### Local launch workflow

Use the shared one-command launcher in the unit's recovery directory
for Trial 09 and subsequent compatible attended trials. From that directory
use the staged trial's directory name with the launcher. Keep the per-trial
installer and verifier pinned to the release and VM receipts. The launcher
handles replug prompts, installation, verification, one-shot selection and
a normal reboot. The middle GRUB selection remains manual for Trial 09.
The verification-only path passed on the laptop. For Trial 09 the
launcher requested reboot and cleared the one-shot selection. The operator confirmed a launcher error and a manual
reboot. The host journal places the manual restart 17 seconds after
rollback. The original systemctl diagnostic was not retained. Both native
sessions were collected successfully.

The revised launcher checks logind reboot permission before arming,
requests reboot as the desktop user with inhibitor checks enabled and
preserves the error on rollback. The live permission check and eight
simulated reboot tests passed. Trial 10 also separates the original
preparation boot from the launch boot after an intervening Ubuntu restart.
Five more tests cover refresh and refusal. The local launcher, drive backup,
firmware files and raw logs remain in the unit's recovery directory.
A live reboot with the revision is pending.

### Trial 10 warm reboot without a shutdown port reset

Release `b23073253e44e40f` is staged for two consecutive native boots.
Use `./launch.py native-10 --reboot` from the recovery directory with AC
and the original workspace attached. Follow the checklist on both desktops.
Pause GRUB with an arrow within five seconds after A and select
**SrvrOS (current, RAM filesystem)**. After B allow Ubuntu to start.
Leave the drive connected for first detection and log collection. Stop
on launcher failure or an early Ubuntu return.

The private `PRO113_NO_WPR=1` build retains the Trial 09 slot retirement,
link checks, usb08 trace, halt observation and ACPI reboot. It omits the
shutdown warm port reset, associated acknowledgements and polling, so
time between retirement and halt can also differ. Boot initialization
is unchanged. Both exit logs must contain `shutdown-wpr=disabled`.
Record the console after each unmount through blanking. A valid SS
comparison needs `handoff=no-reset-5000` on A. Compare A's final HALT
state and port_changes with B's earliest entry and exit. A B-side
`skip-480` would indicate fallback by shutdown. A single pair cannot
establish reliability or isolate firmware from pre-sample activity.

Both controller models and the installer preview passed. QEMU completed
two desktop sessions on one workspace with distinct logs, clean unmounts
and two resets through GRUB. Its unmatched hardware takes skip-identity.
Native results and the revised launcher's live reboot remain pending.
