# MacBookAir6,2 bring-up

The USB Home desktop bring-up is complete for the agreed scope. For this
laptop with Wi-Fi, use [private Home v29](#private-saved-wi-fi-desktop-v29).
The portable build defaults to offline v27 and requires no private radio
object. See the [compatibility matrix](../device-compatibility.md#macbookair62)
for the limits of the native evidence.

## Regular desktop (2026-12-22)

Build the Air6,2 presentation kernel and Home image with
`make -j3 build/air62-present/srvros.elf build/air62-home-image/initramfs.tar`.
With the hardware boot prerequisites built, stage with
`python3 tools/hardware_boot.py stage --air62-desktop-volume UUID`, replacing
UUID with the prepared workspace volume ID. This selects synchronized Home
(v27). The explicit `--air62-home-volume UUID` retains direct framebuffer
recovery.

Home starts once with continuous trackpad servicing and no session time
limit. The progress watchdog remains active. Exit from the top menu to
Console. Use `desktop` to reopen USB Home, `desktop ram` for a temporary
session with the prepared workspace attached, or `reboot` to leave.
Only `desktop ssd` requests internal read-only access. The previous SSD
shutdown interrupt-status refusal remains under investigation. Keep the
USB attached on any refusal and follow the console recovery instructions.

Each synchronized session owns a separate system init and desktop process
tree. Kernel services start before the first launch and survive reopening.
The v6 report records fresh battery and AC status, CPU, fan, speaker,
keyboard light and panel availability on exit. An AC flag of zero with
no fresh battery sample means unknown. A repeat boot of the same release
uses a new report suffix such as `-b0002`. Additional launches append a
session number. Preserve the reports for diagnostics.

The preceding sustained build completed three operator-accepted sessions
with 1,505 flips, no late latches and all 2,712 mappings restored each time.
The operator waived the extended duration check. The longest recorded
session was 21.6 seconds. The [regular desktop return](#regular-desktop-return-643916abaae1b9c6)
confirmed the integrated providers in one synchronized session. Use v29 for built-in Wi-Fi on the first desktop launch.

## Scope and coordination

Branch `device/macbookair6-2/bringup` starts at `ef378a198` on main.
The first change covers SMBIOS identification, laptop firmware checks and an
opt-in read-only backlight diagnostic. The [Air6,1](macbookair6-1.md) scanout
work, xHCI transport, battery service and audio routes remain separate.
No companion pin changes are required. Keep raw captures under ignored
`build/hardware/`. The privileged capture at 19:09 UTC reports zero missing
or partial reads, including all 17 ACPI tables.

## Comparison with the Air6,1 inventory

| Component | Air6,1 | This Air6,2 |
| --- | --- | --- |
| Firmware | 122.0.0.0.0 | 119.0.0.0.0 |
| Core i5-4260U | 8 GB RAM | 4 GB RAM |
| Intel 8086:0a26 | 106b:011a, 1366×768 | 106b:011b, 1440×900 eDP |
| Topcase, revision 0171 | 05ac:0290 | 05ac:0291 |
| Cirrus CS4208, revision 100300 | 106b:7100 | 106b:7200 |

Ubuntu 26.04.1, kernel 7.0.0-48-generic, UEFI64, Apple board
`Mac-7DF21CB3ED6977E5`. Both inventories show Intel LPC 9c43, xHCI 9c31,
analog HDA 9c20, HDMI HDA 0a0c, Marvell 1b4b:9183 AHCI, Broadcom
14e4:43a0 Wi-Fi and Apple 05ac:828f Bluetooth. The Air6,2 also has an
internal 05ac:8406 USB card reader. Identify any external workspace by UUID.

The 84-byte topcase configuration after the USB device descriptor matches
both existing Apple 0290 and 0291 fixtures byte for byte. Linux bound two
HID interfaces and bcm5974 on interface 2. The xHCI host suite passed with
the captured configuration in the 0291 slot and synthetic input packets.
Native mode switching, live reports, coordinates and gestures still need testing.

The 31,777-byte DSDT has the same FNV-1a fingerprint `af9a47bc352dc6bf`
as the recorded Air6,1. The original Air6,1 power-resource parser also
accepts this ECDT/FADT pair. These matches cannot identify the model.

Six SSDT fingerprints match the Air6,1 battery allowlist. SSDT3 and SSDT8
differ on this unit. Leave the battery service off. The audio codec revision
matches but the subsystem differs, so the Air6,1 speaker route remains closed.
No fan count was verified on this Ubuntu boot.

## First implementation and checks

SMBIOS type 1 identifies the model. The read-only probe also requires the
Apple type 2 board above, GPU subsystem 106b:011b, the captured GPU and LPC
at 00:02.0 and 00:1f.0, and the shared DSDT fingerprint. The Air6,1 display
and power checks now require the Air6,1 model. Missing SMBIOS identification
leaves those services unavailable. Native Air6,1 regression testing is pending.

On an explicit `srvros.laptop-services=probe` boot the Air6,2 diagnostic
samples four Haswell PWM registers using read-only mappings, releases the
mappings and reports the decoded mode, duty and period. It does not bind a
brightness provider. A brightness request on that probe boot performs no PWM I/O.
Normal boot reports the model and board match with 1× desktop scale.

Reproduce the host checks from the repository root with `CAPTURE` set to
this unit's privileged inventory directory.

```sh
make -j2 test-display-profile test-laptop-resources test-battery-preflight \
  test-laptop-firmware-digest test-air61-battery-profile test-backlight test-smc test-hda
build/tests/laptop-resources-host "$CAPTURE/acpi" air62
build/tests/air61-battery-profile "$CAPTURE/acpi" air62
```

The ISO and USB image built. QEMU Q35 passed the guest shell and sysabi
smoke test with the matching model and board, a mismatched board, and generic
SMBIOS. Only the matching pair logged `board=matched`. The VM exercised
identification. Host tests modeled PWM access and cleanup. Neither tested
the physical display controller.

## First physical console return (2026-12-15)

Release `f70946c32098ef3f` from `d89c82c11` used the v7 RAM-root console
profile. The VM harness fix in `7ea0d4dd2` restored release selection without
changing this payload. The exact stage passed standard GRUB and Ubuntu EFI
chainload rehearsals. A disposable GPT USB rehearsal also verified the monitor
write, read, sync and unmount sequence.

Before the first boot, the workspace bitmap length was corrected from 59,149
to 59,148 bytes for 473,184 clusters. The original record and all files were
backed up. Offline checks passed and all seven file hashes matched after repair.

The operator reported that the attended trial worked normally. Ubuntu returned
with a changed boot ID, an empty GRUB one-shot selection and no pending EFI
override. The installed payload and the independent backup still match the
tested manifest. The workspace contained the expected eight bytes `Air62-OK`
in `srvros-work/air62.txt` without a trailing newline. Only that file and
`.srvros/meta` were added. All seven pretrial hashes still match.
Offline exFAT and writable checks passed. The allocation checker counted
nine files and 15 clusters with zero leaks, FAT/bitmap mismatches or errors.

This establishes basic console interaction, the bounded USB write across
reboot and Ubuntu return. The v7 profile has no automatic session log. Exact
framebuffer mode, individual keys, repeat and the final unmount message were
not separately recorded. Trackpad, desktop and PWM were outside this trial.

## Trackpad capture preparation

Base `5a01f909c` on the bring-up branch. Scope covers raw Type 3 capture,
USB identity reporting, staging and host verification. The existing decoder
and interface 2 endpoint 0x83 already match the captured 05ac:0291 rev 0171.
Leave transport, Wi-Fi, camera and scanout behavior unchanged. Preserve the
verified console release while testing a compact RAM volume. No native
pointer, button or gesture acceptance is implied by the rehearsal.

Build with `make build/kernel/srvros.elf build/trackpad-capture/initramfs.tar`.
With the verified workspace mounted, run
`python3 tools/hardware_trackpad.py prepare --air62 --uuid <UUID>` once.
This creates a new request and records the run ID in
`build/trackpad-tests/latest`. Rehearse the resulting release with
`python3 tools/trackpad_capture_smoke.py --release <release> --workspace-table gpt`.
The VM lacks the physical device, so expect an incomplete input report.

On hardware follow the raw capture prompts, including physical clicks and
`AaZz09` followed by Enter. Photograph the final report and unmount status.
The kernel halts for manual restart. After returning to Ubuntu, mount the
same workspace and use `python3 tools/hardware_trackpad.py collect --run <run>`.
For a detected device the collector checks 05ac:0291, revision 0171 and
Type 3 before accepting the capture.

## Physical trackpad return (2026-12-15)

Release `f298da7976204662` from `0031b351d`, run `33d79e6f6e83728f`,
returned a CRC-verified report and matching completion marker. The Apple
05ac:0291 rev 0171 Type 3 device produced 250 reports in 13.1 seconds.
There were 244 contact reports, up to two simultaneous contacts, three
lifts and 51 reports with the mechanical button down. Multiple reports can
cover one press. No malformed frames or transport errors were recorded.
The built-in keyboard delivered `AaZz09` with 17 reports and zero drops.

Host replay through `apple_trackpad_decode` confirmed one contact in the
66-byte touch sample, two in the 94-byte sample and a pressed button in
the 66-byte click sample. The operator confirmed USB unmount and the
expected halt before manually restarting. Ubuntu returned with the
one-shot consumed. Eight workspace files were unchanged. Only the request
and metadata changed, and the report and completion marker were added.
Both installed releases matched their durable backups.

## Desktop pointer trial preparation

Base `83a0adc59` retains the physically tested Type 3 path. Main at
`a00f1e526` also changes the USB stack and adds Type 4 reports. Keep this
trial on the tested branch. Scope covers opt-in v11 staging, desktop
instructions, xHCI motion accounting, reporting and collection. Keep
transport, pointer tuning, gestures and companion pins unchanged.

Build `build/kernel/srvros.elf` and `build/trackpad-pointer/initramfs.tar`.
Prepare once with `python3 tools/hardware_trackpad.py prepare --air62 --pointer --uuid <UUID>`.
Use the exact-stage rehearsal above. The VM uses an emulated mouse to click
Text size, move the window by its title bar, release and click the relocated
button. Physical Apple input coverage should remain incomplete in QEMU.
Install with `--keep-previous` to retain the console recovery entry.

In the desktop study, check direction and speed, type a few letters, click
Text size and drag the title bar with a mechanical press. Release, move
again and check the window stays put. Repeat the drag. Escape opens the
raw capture prompts above. The v11 report freezes motion and button counts
at desktop exit. It requires movement while pressed and at least two
complete press/release pairs in addition to the raw checks. Operator
observations establish whether the window actually followed and released.

## Physical desktop pointer return (2026-12-15)

Release `cc8f3d0ef4e3c2c2` from `d34769019`, run `8cc65ecadc3c1e6c`,
returned a matching v11 report and completion marker. CRC and USB identity
checks passed. The desktop recorded 1,675 motion events, including 370
with the primary button held, and eight button transitions. There were no
pointer cancellations or queue overflows. The compositor exited cleanly.

Across the desktop and console checks the driver recorded 2,252 reports,
2,180 with contact, up to two simultaneous contacts and 36 lifts. No
malformed reports, transport errors or keyboard drops were recorded.
The keyboard check matched `AaZz09`. Host replay decoded the single-contact,
two-contact and pressed-button samples. The collector reported `EXERCISED`.

Ubuntu returned with the one-shot consumed. The installed release and
console recovery `f70946c32098ef3f` matched their backups. Eleven workspace
files were unchanged. The request and metadata changed, and the report
and completion marker were added.

The operator reported very slow movement, about four full swipes to cross
the screen. Speed is not accepted. Click targeting, window movement and
release, and the final unmount and halt messages remain unconfirmed.
The trial did not enable gesture recognition. Keep Ubuntu as default and
preserve the console recovery entry. Check free EFI space before staging
another release.

## Accelerated pointer return (2026-12-15)

Release `c0bb80e804b8fe85` from `fec20c7da`, run `fc849a747aff034c`,
started the Air6,2 v11 desktop study at speed 4 with acceleration as the
only enabled option. The prior trial used fixed speed 3. The study restores
the previous settings on exit. Ordinary desktop and gesture settings remain
unchanged.

The CRC-verified report recorded 1,108 desktop motion events including
263 with the primary button held and 10 button transitions. The compositor
exited cleanly with no cancellations or queue overflows. Across both phases
there were 1,832 reports, no malformed frames or transport errors and no
keyboard drops. The keyboard check passed. Host replay confirmed one and
two contacts and the physical button. Event counts do not measure travel
per swipe.

Ubuntu returned with the one-shot consumed. The installed trial and
console recovery matched their backups. Fourteen existing workspace files
were unchanged. Only the request and metadata changed, and the report
and completion marker were added.

The operator reported good movement after the speed change. Accept cursor
movement at speed 4 with acceleration for this study. The exact swipe count,
click targeting and drag release were not separately reported. The operator
did not check the final USB unmount and halt messages. Keep speed 4 with
acceleration as the comparison setting for subsequent pointer work.

## Two-finger scrolling study

Start from `bc42bf4b4` with unchanged companion pins. Scope covers the Air6,2
v12 desktop study, vertical wheel counts, desktop instructions, compact
staging and collection. Keep the existing Type 3 decoder and USB transport.
Use the speed 4 accelerated study as the pointer baseline.

Build `build/kernel/srvros.elf` and `build/trackpad-pointer/initramfs.tar`.
With the verified workspace mounted, prepare one request using
`python3 tools/hardware_trackpad.py prepare --air62 --gestures --uuid <UUID>`.
Rehearse the exact release with
`python3 tools/trackpad_capture_smoke.py --release <release> --workspace-table gpt --air62-scroll`.
The VM uses matching SMBIOS identifiers and an emulated mouse to move the
scrollbar both ways, click and drag. Apple event counts must stay zero.
Keep the console recovery entry with `--keep-previous`.

On the physical desktop, position the cursor over the numbered lines.
Slide two fingers up together without clicking, reverse direction and
try both short and long strokes. Check that the text follows the fingers
and that the cursor stays still. Lift both, check one-finger aiming, type
a few letters, physically click Text size and drag the title bar. Release
and move again. Press Escape and follow the capture prompts. Record the
unmount status and expected halt before restarting manually.

Collect the matching run as above. The Air6,2 collector requires speed 4,
acceleration only, and desktop vertical input in both directions for an
exercised gesture result. The counts exclude the console swipes after
Escape. The operator must still verify direction, smoothness, cursor
stability and click/drag behavior. Tap-to-click is disabled.

## Physical two-finger scrolling return (2026-12-15)

Release `40431bfbb6d5adc8` from `9beef3eb8`, run `d6ef3c0e6002c867`.
The first restart returned directly to Ubuntu with no launch record and
all 19 workspace files unchanged. The retry recorded the one-shot launch,
consumed the request and saved a matching report and completion marker.
Both CRC checks passed.

The v12 desktop started at speed 4 with acceleration. Before Escape the
driver recorded 454 vertical scroll events (218 positive and 236 negative),
818 pointer movements including 133 while pressed, and six button transitions.
Both pointer and gesture checks reported `EXERCISED`. The desktop exited
cleanly with no pointer cancellations or queue overflows. Across both phases
the driver recorded 1,777 reports, no malformed frames or transport errors,
and no keyboard drops. The keyboard check passed. Host replay decoded the
single-contact, dual-contact and pressed-button samples.

Ubuntu returned with the one-shot consumed. The installed trial and console
recovery matched their backups. Seventeen existing workspace files were
unchanged. The request and metadata changed, and the report and completion
marker were added.

The operator reported good overall behavior. Accept bidirectional
two-finger scrolling for this Air6,2 study with speed 4 and acceleration.
Cursor stability, click targeting and drag release were not individually
rated. The operator did not check the final USB unmount or halt messages.
This result covers the opt-in desktop study only.

## Tap and typing study

Start from `e629b2eb4` with unchanged companion pins. Scope covers the
Air6,2 v50 trial, physical secondary press counts, desktop feedback,
compact staging and collection. Keep the existing Type 3 decoder and
USB transport. Preserve speed 4 with acceleration and two-way scrolling.

Use `python3 tools/hardware_trackpad.py prepare --air62 --tap-typing --uuid <uuid>`
on the verified workspace. Rehearse that exact release with
`python3 tools/trackpad_capture_smoke.py --release <release> --workspace-table gpt --air62-scroll`.
The VM checks the board profile, options 15, secondary-click feedback,
scrollbar round trip, click, drag, save and halt. Emulated mouse input
must leave native coverage incomplete.

On hardware, lightly tap Text size for one activation. Tap with two fingers
and then physically press with two fingers. Each should increment the
secondary counter once without a primary click. Hold A and brush the pad
without pressing. Verify the cursor stays still and no clicks appear.
Release the key, lift completely, wait a second and check motion again.
Scroll both ways over the numbered lines, click Text size and press-drag
the title bar. Escape freezes desktop counts. Complete the console checks,
save with AaZz09 and Enter, and observe USB unmount and halt before restart.

Collect with `python3 tools/hardware_trackpad.py collect --run <run>`.
Require both tap types, a separate physical secondary press, filtered typing
frames and the prior scroll and drag checks. Ask about false clicks, drift
and recovery after typing before judging usability. Physical presses can
override typing suppression. Normal desktop preferences remain unchanged.

## Physical tap and typing return (2026-12-15)

Run `cc2a1a31487b174d`, release `267eff9fcc72fa4f`, source `1abc73fb7`.
The launcher receipt was absent. The standard collector declined the run.
Recovered the matching report separately using the archived installation
boot ID, changed Ubuntu boot ID, consumed USB request, device identity,
CRC and completion marker. Verified the installed and recovery images
against their backups. Only the request and workspace metadata changed
among existing files. The report and completion marker were added.
Ubuntu was current and first with no pending one-shot.

Speed 4 and options 15 were active. The desktop recorded 2 primary taps,
11 secondary taps, 1 physical secondary press and 144 typing-filter frames.
There were 1,316 motion events, 330 held-motion events, 10 button edges
and no cancellations or queue overflows. Keyboard and desktop exit passed.
Sample replay with modeled gestures passed. The operator reported good
overall behavior and did not see the final unmount or halt messages.

Combined coverage remains incomplete. Three scroll events included only
one negative and zero positive vertical events. Repeat both directions
over the numbered lines before Escape and watch for unintended taps.
Keep the previous v12 scrolling result separate from this run.

## Vertical reversal investigation

From `6e070bf37` with unchanged pins, compare the v12 and v50 runs.
Scope is the Air6,2 attended v50 trial, two-contact movement arbitration,
diagnostic counts, desktop feedback and tests. Keep the current pointer
profile, taps, physical clicks, drag, scrolling and typing filter enabled.

A modeled pair moving together in 32-unit steps at 10 ms intervals gave
the same result in either direction. With options 15, lifts at 64, 96 or
128 native units produced a secondary tap and no wheel movement. At 160
only the final 32 units reached the wheel. The first tap candidate had
discarded earlier deltas. The physical report contains individual examples,
not a sequence, so the reason for that run's missing direction is unresolved.

For the Air6,2 tap study only, recognize vertical travel when both fingers
move in the same direction from their anchors, each at least 64 units,
with at least 16 units already traveled and another 16 on this sample.
Vertical displacement must dominate lateral motion on each contact.
Emit the net vertical travel once, keep the fractional remainder and cancel
the tap until lift. Preserve the original settling rule for isolated jitter.
The modeled 64/96/128/160 strokes now give 4/6/8/10 wheel units with
opposite signs and no tap. This is a provisional study threshold.

Use the v50 preparation, exact rehearsal and collection steps above. Start
over the numbered lines before typing. Slide up then down, reverse without
lifting and repeat with separate short strokes. Verify line movement and
both live counts with no extra secondary click. Repeat after the typing
check, full lift and one second of rest. Save even if a direction is missing.
The footer counts delivered events, which can be coalesced. Native evidence
still requires both signs before Escape. The new report records starts
recognized from tap candidates, frames pending a tap decision and two-contact
frames filtered during typing. These counts cannot identify user intent.

## Physical vertical reversal return (2026-12-15)

Run `d8354ee196fc9754`, release `aa82d84644f60bd9`, source `05a1324f9`.
The operator reported everything worked within the available test area.
Accept vertical scrolling in both directions with speed 4, acceleration,
taps, physical secondary presses, dragging and typing suppression enabled
in this attended study. The client had no horizontal range. Horizontal
scrolling remains untested and can wait for a wider document or canvas.

The desktop recorded 309 positive and 319 negative vertical events, five
vertical starts from tap candidates, 143 pending two-contact frames and
79 typing-filtered frames (zero two-contact). There were four primary taps,
four secondary taps, four physical secondary presses and 134 held-motion
events. Keyboard and desktop exit passed. No malformed reports, USB errors,
pointer cancellations, queue overflows or dropped keyboard reports appeared.
Aggregate counts cannot attribute individual taps to particular strokes.

The launcher receipt was missing. Recovered the report using the archived
installation record, changed Ubuntu boot ID, consumed request, device
identity, CRC and completion marker. Only the request and workspace metadata
changed among existing files. Verified the installed and recovery payloads,
Ubuntu default, empty one-shot selection and durable archive. The final
unmount and halt messages were not separately confirmed.

The first local sample replay assumed at least 37 pixels for the modeled
drag. Its previous sample left a signed remainder of -2176/4096 pixel,
giving 36 whole pixels and 3968/4096 carried forward. Checking the exact
fixed-point displacement passed on all three captures without driver changes.

## Regular desktop integration

Base `b998e88aa`, unchanged companion pins. Reviewed origin/main
`cf3f14639` and the Pro11,2 display work in PR 616. Scope covers
Air6,2 board-gated gesture startup, compositor defaults, saved preferences,
the ordinary app bundle image, attended checklist and host evidence.

The matching SMBIOS product and board enable native gesture input on
ordinary boots. Explicit capture and pointer-only studies keep their input
modes. The compositor queries the kernel for machine defaults with
`gui_pointer_config(0,0)`. Air6,2 starts with speed 4, acceleration, typing
suppression and both taps. Other boards retain their existing preferences.
A valid saved desktop configuration takes precedence. The Air6,2 vertical
stroke rule runs only with two-finger tapping enabled.

Build `build/kernel/srvros.elf` and `build/air62-desktop-image/initramfs.tar`.
Use `python3 tools/hardware_trackpad.py prepare --air62 --regular-desktop --uuid <uuid>`
and rehearse the staged v150 release with
`python3 tools/trackpad_capture_smoke.py --release <release> --workspace-table gpt`.
The v150 command line identifies the run without selecting an input mode.
The guest starts the regular traced app desktop with the ordinary app
registry, dock, menus and Settings. The compact RAM home is temporary.
The physical report records the first pointer configuration accepted from
the compositor. VM input must leave physical gesture evidence incomplete.

Follow the checklist in Text. Check both directions, tapping, context
menus, dragging and the typing filter, then use SrvrOS > Return to console
or Ctrl+Alt+Escape. Discard trial edits if prompted. Complete the console
checks and wait for USB unmount and halt. After restarting Ubuntu, use
`python3 tools/hardware_trackpad.py collect --run <run>`. Compare native
counts and operator feedback before accepting the regular desktop.

## Regular desktop return (2026-12-15)

Run `4ac4c074d07a648a`, release `090cc94e1de8f18b`, source `3cef7f108`.
The operator reported that the regular desktop trackpad worked and
identified leaving the desktop for the console as the unsuccessful step.
Preference persistence was not tested. The operator is ready to move on.

The USB request was marked STARTED. Neither a report nor a completion
marker was present. The collector returned “No complete capture report”.
The launcher receipt was absent. Only the request and workspace metadata
changed among 28 files. Archived the incomplete return, checked the changed
Ubuntu boot ID, installed and recovery images, Ubuntu EFI hashes, default
boot order and empty one-shot selection. The console checks, USB unmount
and halt remain unverified. Retain the previous study as the last measured
gesture result. Do not reuse the consumed request.

For a subsequent regular desktop trial, check the exit flow after editing
Text and opening Settings and Files. Capture the exact prompt or last
visible screen if the console fails to appear. The successful clean VM
exit does not establish the cause of this physical exit problem.

## Attended backlight and desktop exit work

Starting at `2a39af107` with unchanged pins and origin/main `cf3f14639`.
PR 616 is separate Pro11,2 scanout work. Scope is the Air6,2 backlight
probe, verified duty updates, physical key handling, desktop exit and
a dedicated RAM desktop trial with automatic workspace reporting.
Keep battery, audio, internal storage and display modes unchanged.

Use `tools/hardware_trackpad.py prepare --air62 --brightness --uuid 2E52-FFE0`
with the checked workspace and compact desktop image. Rehearse that exact
release with `tools/trackpad_capture_smoke.py --release ID --workspace-table gpt --air62-scroll`.
The v151 session checks the Air6,2 board, GPU subsystem, PCH and firmware
before sampling the four backlight registers. Only stable PCH control
0xc0000000, CPU control zero, period 2777 and duty 139–2777 permit changes.
Other configurations should finish the trial to save diagnostic readings.
There is no automatic sweep. F1 and F2 request five percentage point steps
within 5–100%. Check the notice and actual panel response in both directions.
Try the Devices slider if available. On clean exit the driver checks the
original duty, restores it if changed by the trial and releases its mappings.

Use F12 or SrvrOS > Finish trial and save with Settings still open.
Respond to any unsaved document prompt. The kernel saves the trial report
after desktop exit without a console typing step. Wait for USB unmounted:
yes and HALTED before restarting. If blocked, photograph the last screen.
This path avoids the previous handoff. The cause
of the prior incomplete session is still unconfirmed.

## Brightness and desktop exit return (2026-12-15)

Run `4e38b11d271333b0`, release `892a60baf5e5cd61`, source `e657f12e3`.
The operator confirmed visible changes with the keys and Settings slider.
The trial matched PCH control 0xc0000000, CPU control zero and period 2777.
All 15 F1 and 13 F2 presses changed brightness in the requested direction.
The driver verified 30 adjustments, restored the original duty of 772
from 444 at exit and released the mappings. This remains opt-in.

The operator used the top menu. Desktop exit and keyboard passed.
The automatic report and matching completion marker passed CRC validation.
Only the request and workspace metadata changed among existing files.
The physical F12 shortcut and final unmount and halt messages remain
unconfirmed. This run recorded only one vertical scroll direction and
was not a full gesture retest.

Archived the return and verified the changed Ubuntu boot ID, default
boot order, empty one-shot selection, Ubuntu EFI hashes and installed,
previous desktop and recovery payloads. The request is consumed.

## Regular brightness and battery work

Starting at `8b001dd5d`, integration `cf3f14639`, unchanged companion pins.
PR 616 covers separate Pro11,2 work. Scope is Air6,2 regular brightness,
read-only SMC battery telemetry, AC transitions and the existing desktop
battery view. Keep AML, EC, charging controls, fan control and sleep out
of scope. Retain the verified brightness boot and console recovery.

On this unit Ubuntu applesmc returned ACIN and BBIN as one-byte flags,
B0AC as si16 and B0AV, B0RM, B0FC and BRSC as ui16. With ADP1 online,
both flags were 1, voltage 8450 mV, current zero and remaining and full
charge both 5425 mAh. BRSC read 100%, while Linux reported capacity 76%
and design capacity 7150 mAh. Display the live gauge reading, keep the
capacity measurements separate and verify the result on the laptop.

The regular desktop now uses the guarded brightness provider, F1/F2 and
the Settings slider. It leaves the selected duty in effect for the boot.
F12, automatic reporting and exit restoration remain trial-specific.
The opt-in v152 trial uses the regular apps desktop and the same key path.
Prepare with `tools/hardware_trackpad.py prepare --air62 --power --uuid 2E52-FFE0`
and rehearse the exact release on a disposable GPT workspace as above.
The SMC worker verifies key metadata, brackets each sample with ACIN,
and publishes coherent readings to the menu bar through the battery cache.
A stale or unavailable reading must not show an old percentage as current.

Start with the charger attached. Only when AC and a charge above 30% are
visible, disconnect the charger for 15 seconds and reconnect for 15 seconds.
Leave USB connected throughout. Check the AC marker disappears and returns,
try both brightness keys and the slider, then finish via the top menu or F12.
If unavailable, leave power connected and finish to save diagnostics.
Acceptance requires the visible readings, ordered AC/battery/AC samples,
fresh AC at exit, a stopped worker and a matching saved report.

## Battery and brightness return (2026-12-15)

Run `02f7484e4a268c03`, release `fd966fa3d5a11137`, source `b082b5a62`.
The operator confirmed that the menu percentage remained visible, AC
disappeared and returned, and brightness worked as expected. The SMC
worker accepted all 24 samples (17 AC, 7 battery), observed the ordered
AC/battery/AC cycle and stopped cleanly. Final fresh AC reading was 100%,
8442 mV, 5323 mAh remaining and full. Ubuntu after restart showed Full,
5323 mAh remaining and full, 7150 mAh design and capacity 75%.
The gauge percentage describes charge relative to the present full value.
Battery monitoring remains opt-in pending regular desktop integration.

All 20 dim and 23 raise presses moved brightness in the requested direction.
The driver verified 46 adjustments, restored duty 772 from 889 and released
both mappings. Keyboard and desktop exit passed. The exit method and final
unmount and halt messages remain unconfirmed. This was not a gesture retest.

The standard collector refused the missing launcher receipt. Recovered
the matching report and completion marker using the archived pre-boot
record, changed Ubuntu boot ID, exact payload and CRC checks. Only the
request and workspace metadata changed among pre-existing files. Archived
the verified return, retaining the missing receipt as such. Verified Ubuntu
EFI hashes and boot order, empty one-shot selection, installed image,
brightness fallback and console recovery. The request is consumed.

## Regular battery and attended sensor work

Starting from `1e51f9743`, integration `cf3f14639`, unchanged pins. PR 616
is separate Pro11,2 allocation work. Scope is normal Air6,2 SMC battery
startup, CPU thermal sampling, read-only fan speed and keyboard light
discovery. Keep one SMC owner and leave fan and charging controls alone.

The normal Air6,2 desktop now starts the validated battery service after
the diagnostic and capture paths. It is independent of brightness binding.
The sensor trial requires the same exact battery identity and adds fan
reads between complete AC-bracketed battery samples. It shares the existing
CPU thermal service (Intel 06_45 stepping 1 on this Air). Ubuntu exposes
one Exhaust fan, 1200–6500 RPM limits, CPU package and core temperatures,
and a keyboard illumination LED with a 0–255 range.

Use `tools/hardware_trackpad.py prepare --air62 --sensors --uuid 2E52-FFE0`
for the v153 trial. Rehearse the exact stage on a disposable GPT workspace.
Keep the charger and USB attached. Confirm AC and percentage, exercise F1
and F2, then press F5 and F6. Check both key acknowledgments. Inspect
System > Sensors for 15 seconds and note the CPU core, package and fan
readings. Finish via the menu or F12 and wait for unmount and halt.

The worker checks FNum, one fan, F0Ac metadata and fixed-point speed.
LKSB discovery requests key information only. No keyboard illumination
change is expected. The write-only key needs a proven current command
and a restoration path before an attended adjustment. Fan control is
unchanged. The sensor report checks repeated fresh CPU and RPM samples,
fresh battery state, stopped SMC worker, LKSB metadata, key events and
desktop exit. The separate AC cycle can be incomplete in this AC-only run.

## Sensor trial return (2026-12-15 local)

Run `58b682c7837cd5fd`, release `229a3e288e16e7ec`, source `85c57bc80`.
The operator reported working readings and controls and did not try F5/F6.
The CPU service produced 38 samples. Final fresh readings were 57 °C core
and 58 °C package. One fan produced 24 samples, ending at 1213 RPM with
no fan error. Ubuntu recorded FNum 1 and F0Ac fpe2. The two-byte LKSB
metadata matched with attributes 0x50. Both key counters were zero,
so the combined trial remains INCOMPLETE. Test F5/F6 in a fresh run.
Physical keyboard light adjustment was outside this trial.

All 24 battery samples were accepted, including 17 AC and 7 battery.
The AC/battery/AC cycle completed, ending at 100% with AC connected.
The SMC worker stopped. All 10 dim and 11 raise presses moved display
brightness in the expected direction and the original duty was restored.
Desktop exit and report saving passed. The final unmount and halt
messages were not separately confirmed.

No launcher receipt was present. The standard collector refused collection.
Verified the changed boot ID against the archived installation, checked
the report and completion CRCs, and archived the recovered return.
Only the request and workspace metadata changed among existing files.
Verified the installed, battery and recovery payloads, Ubuntu EFI hashes,
default boot order and empty one-shot selection. The request is consumed.

## Regular sensors and attended keyboard illumination

Starting at `9e31974dc` with integration `cf3f14639` and unchanged pins.
PR 616 concerns a separate Pro11,2 allocation. Scope is normal Air6,2
CPU and fan reporting and an attended F5/F6 trial on the existing SMC
worker. No fan control, charging changes or other SMC writes.

Normal boot starts the thermal service and the shared battery and fan
worker. The preceding v153 trial remains a key-discovery profile. Only the
new v154 trial enables LKSB requests, after the matching USB request,
board and SMC identity, one live fan and exact LKSB metadata (two bytes,
type `{lkb`, attributes 0x50). The compositor queues single F5/F6 events.
The worker serializes them between samples and writes only LKSB. The
[Linux applesmc driver](https://github.com/torvalds/linux/blob/v6.12/drivers/hwmon/applesmc.c)
uses the brightness byte followed by zero. There is no state readback.

Check the Linux keyboard LED in dim light from off through 32, 64, 32
and off. Require a visible change and leave it off. Prepare using
`tools/hardware_trackpad.py prepare --air62 --keys --uuid 2E52-FFE0` and
rehearse the exact release with a disposable GPT workspace. Install only
after confirming the Linux check. Keep AC and USB connected. In SrvrOS
wait ten seconds and only if the keyboard is dark press F5 to issue a
known off command. Without that command F6 is refused. Press F6 twice and
F5 twice at two-second intervals. Look for a rise and fall in actual light,
ending dark. Compare F1/F2, battery and System > Sensors. Finish from the
menu or F12 and wait for unmount and halt.

Normal trial exit requests off if the last commanded level was nonzero.
An ambiguous write permits only a bounded off attempt after an independent
idle check, then stops the worker. A failed controller, lost power or forced
reset can interrupt cleanup. Check the keyboard visually and lower it in
Ubuntu if needed. Verify both command counts and operator observations.

## Keyboard illumination return (2026-12-15 local)

Run `cc88ba72d555d8f3`, release `23c44821509a1a91`, source `63c7e8506`.
The operator confirmed both brightness controls worked. The desktop
received 12 F5 and 27 F6 presses with no keyboard drops. The SMC accepted
an off baseline, three increases and three decreases. Peak command was
64/255 and the last was off, with no command errors or automatic off.
The 32 refusals share one counter across limits, busy and other admission
checks. This evidence covers the bounded trial only. The key is write-only.

All four F1 and four F2 presses changed panel brightness as requested.
The original display duty was restored and mappings released. Both CPU
readings ended at 55 °C (41 samples), fan at 1203 RPM (29 samples).
All 29 battery samples were accepted on AC, ending at 100%. No new AC
transition or full gesture retest was required. Desktop exit passed.

The standard collector refused the absent launcher receipt. Recovered the
matching report and completion marker using both CRCs, the archived
installation and the changed Ubuntu boot ID. Only the request and workspace
metadata changed among existing files. Checked installed, sensor and
recovery images, Ubuntu EFI hashes, default boot order and empty one-shot
selection. Archived the return with the missing launcher receipt noted.
The request is consumed.

The operator found the 64/255 ceiling low and kept pressing the keys.
No responsiveness issue was reported. The operator did not check the
USB unmount or halt messages. Final keyboard darkness remains unconfirmed.

## Keyboard illumination range and Settings

Starting from `f5f838269` and SrvrApps `c2cc1dcbc`. Integration remains
`cf3f14639`. PR 616 concerns Pro11,2 allocation. Scope is Air6,2 keyboard
light range, key handling, Settings and an attended trial. No changes to
fan controls or charging. Keep the existing bounded trial and recovery.

Normal Air6,2 desktop startup now admits F5/F6 and the Devices slider on
the same validated SMC worker. No illumination command is issued at boot.
The first regular command sets a level explicitly, with F5 selecting off
and F6 starting at 16. The trial requires a dark keyboard and F5 first.
Held keys and fast taps use the latest requested target. Pending changes
can merge before a hardware transaction. A new request never changes an
in-flight command. The existing v154 trial retains its three levels.

The matched Settings client sends a keyboard level plus one in the width
of DESK_BRIGHTNESS. Zero leaves keyboard brightness alone. Only focused
Settings may set a level. The server replies with the requested level
plus one (zero if unknown) and height 1 for enabled, 2 for waiting for F5,
3 for unavailable, or 0 to hide the control on other profiles. This
is session state, not a readback or persisted preference.

For v155 use `tools/hardware_trackpad.py prepare --air62 --full-range --uuid 2E52-FFE0`.
Check Ubuntu LED levels 0, 64, 128, 192, 255 and back down before installation.
Start the attended test dark. Press F5 and then raise the light gradually,
then quickly to 100%. Test dimming and the keyboard slider in Settings >
Devices. Check intermediate and maximum levels and end at zero. Verify
F1/F2, AC, battery and System > Sensors. Finish with F12 or the menu.
Watch for USB unmount and halt. Record responsiveness and actual light
output separately from counters for limits, busy, first-key requirements,
unavailable hardware and merged requests.
Matched SrvrApps commit `c81e2660b2d709bb35ca258fd8046b45d34fdf3f`. Host tests
covered 560×480 and 280×240 Settings layouts and burst input. The guest rehearsal checked unavailable controls, focus, exit and workspace reporting.

### Physical return, 2026-12-15

Release `44e1432df3a1b24c` at `d918a5a61`, run `cf1eda9a2fc3dbb8`.
The operator reported that dimming and brightness worked. The display
handled four F1 and seven F2 events and restored the initial brightness
on exit. The keyboard reached 255 with 41 F5 events, 31 F6 events and
156 slider requests. The controller completed 38 increases and 32
decreases without errors. All 33 refusals were range limits. The worker
merged 124 requests while processing rapid changes.

The desktop exit passed. The controller accepted an automatic off command
during shutdown. The v155 result remains `INCOMPLETE` because it requires
a manual return to zero before exit. The command records cannot confirm
physical darkness.
The operator did not recall the last setting. The final USB unmount and
halt messages remain unconfirmed.

The matching launcher, report and completion marker were verified and
archived. Only the request and workspace metadata changed among existing
files. The installed release, console recovery and Ubuntu EFI hashes
matched. Ubuntu remains first with no one-time selection pending.

## Air6,2 attended analog audio

Local scope from `96562ecf3` against main `cf3f14639` covers HDA,
desktop volume keys, trial reporting and the compact image. Companion
pins stay unchanged. No microphone, HDMI or changes to other models.
The Ubuntu capture identifies 00:1b.0 8086:9c20 rev 04 (8086:7270),
CS4208 address zero 1013:4208 subsystem 106b:7200 revision 100300.
Speaker pin 12 feeds from DAC 03, headphone pin 10 from DAC 02.
Both support stereo 48 kHz 16-bit PCM. GPIO0 is high for speakers.
Firmware defaults 90100110/002b4020 and live 90170011/032b401f
match the two captured pairs on Air6,1. Pins 11, 13 and 14 stay unused.

Stage with `tools/hardware_trackpad.py prepare --air62 --audio --uuid 2E52-FFE0`.
The v156 recipe binds the audio request to the same run as the regular
desktop and sensor checks. Earlier recipes retain F12 for saving.
In v156, use F9 or the top menu to save. F8 plays a half-second stereo
500 Hz tone. F10 toggles mute and F11/F12 adjust gain in 5 percentage
point steps. Initial gain is 10%, capped at 25%. No automatic test tone.
The existing jack worker confirms a changed reading twice and stops
playback before switching. Wait three seconds after plugging or unplugging.
Use wired headphones off the ears for this first check. Listen for speaker
output, silence when muted, isolated headphone output, then speakers again.

Host tests exercise both pin pairs, sibling and malformed route refusal,
jack changes, the volume ceiling and tone completion. The exact-stage
rehearsal uses an emulated ICH9 controller, checks the saved report and
analyzes stereo PCM from a muted and unmuted test. A VM cannot verify
the native amplifier or jack. Keep the operator's observations separate
from route counts. No AC transition or keyboard light sequence required.

### First audio return

Run `ec51b6eac8067888` on `1b3a1d1947e22f0c` at `11b137d5b`.
The operator heard the built-in speakers. The CS4208 reported the
expected 106b:7200 subsystem. One speaker tone started and completed
at the initial 10% setting with no pending commands or controller
errors. Desktop exit passed. No mute, volume or jack changes were
recorded. Headphone testing was explicitly deferred. The combined
trial is incomplete. No final unmount or halt observation was supplied.

The launcher receipt was absent. The standard collector refused the
run. Recovered the USB report using both checksums, the matching
archived installation, changed Ubuntu boot ID and consumed request.
Verified the installed release, previous keyboard build, recovery,
Ubuntu EFI hashes, boot order and empty one-time selection. Only the
request and workspace metadata changed among existing files. The
physical archive records the missing receipt.

### Regular desktop speaker scope

Continue from the verified tone with the same pins and integration
baseline. Limit changes to the Air6,2 board's ordinary startup, HDA
service, desktop keys and tests. Keep the attended jack trial separate.

Ordinary Air6,2 startup checks the physical PCH identity and the verified
CS4208 profile. The emulated controller remains available only to the
attended Air6,2 recipe. Startup is silent. Gain starts at 10% with a
25% ceiling. Sound and Settings use the existing audio service.
F10 toggles mute, F11/F12 step by five percentage points while idle.
F8 Test and F9 Finish remain exclusive to the listening trial. PCM
playback owns gain until it stops. Settings uses the shared 0–100
slider and refreshes from the capped service value.

On the ordinary desktop, wait for the first jack reading before accepting
playback. A detected plug cancels audio and blocks new playback until
removal. Require a new playback request after unplugging. Keep headphone
routing in the attended profile pending a separate listening check.
Physical acceptance so far covers the attended speaker tone only.

## 2026-12-17 — internal SSD qualification scope

From main 63604478e with unchanged companion pins. Scope covers the
standalone RAM boot gate, AHCI read-only probe, GPT checks, Ubuntu
reference and receipt verification, staging and foreign-machine tests.
Keep normal AHCI discovery, startup journal, Air6,1 scratch authority
and desktop boot separate. No internal filesystem mounts or write trials.

### First SSD read recipe

Use the matched default kernel. Stage with
`python3 tools/hardware_boot.py stage --air62-ssd-probe-volume YOUR_USB_UUID`.
The exact grammar accepts only RAM storage, this capture, a compact USB
UUID and the staged release. The initramfs is empty. Run
`tools/hardware_boot_smoke.py` with the release on both GRUB paths and
require foreign-board refusal before PCI storage or workspace access.

The SD0128F on 04:00.0 shares the Air6,1 transport and capacity. This
unit reports ATA word 106 = 6003h. After checking for active slots and
taking ownership of DMA buffers the trial permits one port 0 COMRESET
only for BSY/DRQ. It permits IDENTIFY and 68 single-sector reads. Both
GPT headers, CRCs, arrays and the two expected extents must agree before
sampling EFI at LBA 4096. The boot partition ends at 618495. Ubuntu spans
618496–236978109. No Ubuntu data sectors are sampled. No block device
is published. Unproved ownership or retirement halts the machine.

After installation on Ubuntu, use
`sudo python3 -B tools/air62_ssd_probe.py reference /dev/sda > reference.json`
with the reference stored outside the ESP. This checks the mounted EFI
identity, temporarily unmounts it for direct reads and restores the mount.
Preserve the installed manifest, baseline, Ubuntu boot ID and recovery
state. Require a fresh receipt path and offline USB checks. Leave the
workspace attached during boot. Expect automatic return after saving and
unmounting. Photograph a halt or refusal before manual restart.

On return compare the saved baseline using
`python3 tools/air62_ssd_probe.py check reference.json USB/srvros-work/air62-ssd-probe.log RELEASE COMPACT_UUID`.
Verify the boot ID changed, Ubuntu remains default and the workspace is
clean. Require independent cold and warm evidence before expanding access.

### Architecture decision

Keep the bounded polled AHCI transport, slot retirement and block layer.
The normal initializer publishes writable callbacks and the existing
primary GPT scan publishes partition views. Neither belongs in raw
qualification. The new mirror validator works directly on captured bytes
without publishing anything. The issuer enforces the read allowlist even
if a caller requests a different operation. Linux DMA configuration does
not establish firmware handoff behavior. Before ordinary internal storage access, separate
controller acquisition from publication and carry explicit per-device
read-only permissions through partition discovery, mount and recovery.
Do not grant a journal replay path merely because a filesystem is readable.

### 2026-12-17 — warm and cold SSD reads verified

Both runs used release `949bdb8425386ea8` from `71c9bc8b3` and SanDisk
`554B-27A0`. The launcher recorded the one-shot entry and the previous
Ubuntu journal confirms power-off for the cold run. The two distinct
receipts matched the same clean Ubuntu hashes for all 68 sectors.

| Start | Firmware PxTFD | COMRESET hold | Wait for ready |
| --- | --- | --- | --- |
| Warm restart | 0x80 | 1,001 µs | 3,947 µs |
| Cold start | 0x80 | 1,000 µs | 3,865 µs |

Each run needed one reset, retired both engines with no active commands,
reported zero ATA writes and left the SSD unmounted. Ubuntu returned with
the GRUB selection consumed. Both installed releases and Ubuntu EFI
binaries matched their archives. The cold return added the probe receipt
and updated workspace metadata. Offline USB fsck after return remains
unverified. Acceptance covers standalone raw reads only. Next qualify
read-only GPT partition views before filesystem access.

### 2026-12-17 — read-only partition trial scope

Continue on the unit branch from 3cd18829a, main 63604478e and the same
companion pins. Extend only the standalone Air6,2 AHCI probe, staging,
receipt checks and tests. Keep raw v1, Air6,1 profiles, regular discovery
and filesystem startup unchanged.

Build the default kernel and use the same SanDisk as the raw trials.

```sh
python3 tools/hardware_boot.py stage --air62-ssd-probe-volume 554B-27A0 --air62-ssd-partition-read
```

The standalone v2 profile repeats the 68-sector proof. Only after both
GPTs agree does the block scanner parse the captured primary bytes and
register two read-only views. Both must match the expected parent, type,
offset and length. No filesystem is mounted on either view. The scan
cache is discarded before reading through the EFI view. Four fresh 4 KiB
DMA reads cover relative sectors 0–7, 32–47 and 614392–614399. The first
sector must equal the raw sample. The controller rejects reads of Ubuntu
data, other transfer windows, writes and flushes. Retirement invalidates
the parent and both views before USB logging.

After installing, capture the reference with the EFI partition temporarily
unmounted. Keep both existing raw receipts on the USB. Verify a fresh
`srvros-work/air62-ssd-partition.log` against this release after return.

```sh
sudo python3 -B tools/air62_ssd_probe.py reference /dev/sda --partition > reference.json
python3 tools/air62_ssd_probe.py check reference.json USB/srvros-work/air62-ssd-partition.log RELEASE 554b27a0 --partition
```

Require both read-only extents, six matching SHA-256 digests, command
counts 1/2/1, safe port retirement and Ubuntu recovery.

### 2026-12-17 — physical partition trial passed

Release `660318cd93d67e90` from `a888c18d6` registered both GPT views
read-only on a warm restart. The EFI view started at LBA 4096 and covered
614400 sectors. The Linux view started at LBA 618496 and covered 236359614
sectors. All three raw hashes and all three EFI view hashes matched the
Ubuntu reference. The EFI reads used four fresh DMA commands (1/2/1)
for 16 KiB. The port retired cleanly with no outstanding commands.
SrvrOS reported zero ATA writes and no internal mounts.

Ubuntu returned with the one-shot selection cleared. Ubuntu EFI files and
both installed SrvrOS releases matched their archives. The archived USB
receipt passed replay. No offline USB filesystem check was performed
after return. This qualifies GPT discovery and bounded EFI reads only.
Linux partition data and filesystem mounts remain untested.

### EFI FAT32 trial

2026-12-17. Continue on the SSD unit branch from `1c3cee9f4`, main
`63604478e`, with unchanged companion pins. This standalone v3 profile
runs the v2 GPT and partition checks before admitting FAT32 reads. It
does not affect desktop storage discovery or the Air6,1 profiles.

Build the default kernel, stage and rehearse the exact release through
both GRUB paths. After installation, capture the reference from Ubuntu
and repeat it just before the one-shot boot. Require identical references
and a fresh receipt on the designated SanDisk.

```sh
python3 tools/hardware_boot.py stage --air62-ssd-probe-volume 554B-27A0 --air62-ssd-partition-read --air62-ssd-efi-fat32
sudo python3 -B tools/air62_ssd_probe.py reference /dev/sda --partition --fat32 > reference.json
python3 tools/air62_ssd_probe.py check reference.json USB/srvros-work/air62-ssd-fat.log RELEASE 554b27a0 --partition --fat32
```

The existing FAT32 driver scans the validated EFI view under
`/air62esp`. During this phase the controller permits only READ DMA EXT
within LBAs 4096 through 618495, at most eight sectors per command.
Both partition views remain read-only. No Linux data reads are allowed.
Require exactly the five regular files in `/EFI/ubuntu` (BOOTX64.CSV,
grub.cfg, grubx64.efi, mmx64.efi and shimx64.efi), each nonempty and
at most 4 MiB. Compare stored names case-insensitively for ASCII and
emit canonical names, sizes and SHA-256 digests. Release file buffers,
unmount and verify claim release before retiring AHCI. Uncertain
teardown halts before USB logging. The final internal mount flag describes
state after cleanup. Native acceptance requires the Ubuntu collector to
verify all eleven hashes, mount and unmount evidence, port retirement,
zero ATA writes and a successful Ubuntu return.

### 2026-12-17 — physical EFI FAT32 trial passed

Release `a03969f785d46bc1` from `e8e6d3993` mounted the internal EFI
view read-only and enumerated all five files in `/EFI/ubuntu`. All
4,651,450 bytes were hashed. Each file size and SHA-256 digest matched
the Ubuntu launch reference and the files checked on return. All six
raw and partition sample hashes matched as well.

The driver released the mount before AHCI retirement. Both engines
stopped with no active commands or SATA errors. The probe reported zero
ATA writes. Ubuntu returned with the one-shot cleared and both SrvrOS
releases matching their archives. The archived receipt passed replay.
The SanDisk gained only the receipt and a workspace metadata update.
No offline USB filesystem check was performed after return.

Acceptance covers this standalone read-only EFI profile. The Linux
partition remained unmounted and its data was outside the read allowlist.

### Ubuntu ext4 superblock trial

2026-12-17. Continue on the SSD unit branch from `6895c3693`, main
`63604478e`, unchanged companion pins. The live Ubuntu inventory shows
29,544,951 blocks of 4 KiB, 902 groups of up to 32,768 blocks, 7,389,184
inodes of 256 bytes, 64-byte descriptors, journal inode 8 and orphan
file inode 12. This fits the ext4 geometry probe's 1,024-group limit.
A full root mount would need a separate design for on-demand lookups.
The existing driver's eager tree walk has a 4,096-node limit.

Use the standalone v4 profile on the dedicated SanDisk. Rehearse the
exact release with both GRUB paths. Capture the reference after installing,
then require the same reference again immediately before one-shot launch.

```sh
python3 tools/hardware_boot.py stage --air62-ssd-probe-volume 554B-27A0 --air62-ssd-partition-read --air62-ssd-ext4-super
sudo python3 -B tools/air62_ssd_probe.py reference /dev/sda --partition --ext4 > reference.json
python3 tools/air62_ssd_probe.py check reference.json USB/srvros-work/air62-ssd-ext4.log RELEASE 554b27a0 --partition --ext4
```

Repeat v2's GPT and EFI sample checks without the v3 FAT32 mount. After
validating both partition views, discard the cached samples and admit
one two-sector DMA read at LBA 618498, byte offset 1024 in partition 2.
Run the ext4 driver's read-only probe on that same cached superblock.
No mounts, directory or file reads, journal access, replay or SSD writes
are permitted. Retire the controller before logging to USB.

Linux sets needs_recovery and orphan_present while running. Validate the
live CRC32C before excluding these two bits from the reference. Require
both clear in SrvrOS, a clean state, no orphan chain, valid CRC32C and
matching feature masks, geometry and SHA-256 of UUID plus checksum seed.
Do not compare mutable counters or the whole superblock across shutdown.
A refusal is evidence to investigate, never permission to replay or repair.
Acceptance also requires the six earlier hashes, exactly one superblock
command, safe AHCI retirement and Ubuntu return.

### 2026-12-17 — physical ext4 superblock trial passed

Release `b377e4b03b2d1408` from `88c65db35` read the Ubuntu superblock
in one two-sector DMA command at LBA 618498. The driver accepted its
CRC32C and geometry. The identity and all feature masks matched the
Ubuntu reference. Both runtime flags cleared on shutdown and the last
orphan field was zero. All six raw and EFI sample hashes matched.
SrvrOS reported no mounts, journal replay or ATA writes. AHCI retired
with no active commands or SATA errors.

Ubuntu returned with the one-shot cleared. The Ubuntu EFI files and both
installed SrvrOS releases matched their archives. The archived receipt
passed verification again. No offline USB filesystem check was performed
after return. Acceptance covers the superblock only. Group descriptors,
inodes, directory contents and file reads remain untested on this SSD.

### Ubuntu ext4 directory trial

2026-12-17. Continue on the SSD unit branch from `5eaa8d3be`, main
`63604478e`, unchanged companion pins. The v5 standalone trial uses
the v4 superblock checks, then the ext4 driver's group, inode, extent
and directory validators. Desktop startup and ordinary mount policy
remain unchanged.

The read-only `ext4_inspect_path` API claims the partition for one
absolute directory path. It validates the groups and allocation bitmaps
once, then reads only the requested directory inodes and their extent
and directory blocks. It checks dot entries, allocated child inode
numbers, duplicate names and directory checksums. Each visitor receives
one byte-sorted listing. No sibling inode is needed for enumeration.
This diagnostic accepts checksummed volumes and limits each walk to
16 directories including the root and 1,024 entries per directory.
It rejects symlink traversal, regular file targets and dot components.
It releases the claim without publishing VFS nodes or opening the journal.

For this unit the controller permits the primary descriptor sectors,
bitmap blocks for 902 groups in 57 flex groups, four inode sectors
and the four directory blocks for `/`, `/usr`, `/usr/local` and
`/usr/local/bin`. The 3,000-command metadata ceiling and existing
five-second deadline apply. Compare the physical layout with
`dumpe2fs -g` and `filefrag -v` before launch. If placement changes,
stop and review the new inventory. Never expand the read ranges from
unverified disk pointers.

Rehearse the clean staged release through both GRUB paths. Capture the
reference after installation and require an identical one at launch.

```sh
python3 tools/hardware_boot.py stage --air62-ssd-probe-volume 554B-27A0 --air62-ssd-partition-read --air62-ssd-ext4-super --air62-ssd-ext4-walk
sudo python3 -B tools/air62_ssd_probe.py reference /dev/sda --partition --ext4 --walk > reference.json
python3 tools/air62_ssd_probe.py check reference.json USB/srvros-work/air62-ssd-walk.log RELEASE 554b27a0 --partition --ext4 --walk
```

Require all prior sample and superblock checks, descriptor validation,
and four matching inode numbers, modes, link counts, sizes, block
locations, entry counts and SHA-256 digests. Hash each listing in raw
name order using the little-endian 32-bit inode, one-byte ext4 type,
one-byte name length and name bytes. Exclude dot entries. Require claim
release, no mounts, no replay, zero ATA writes, safe AHCI retirement and
Ubuntu return.

### 2026-12-17 — physical ext4 directory trial passed

Release `c8e95f67223a862f` from `e2b696ab5` validated all 902 groups
and traversed `/usr/local/bin` on demand. Root inode 2 was a 4 KiB
directory with 19 links. The listings for `/`, `/usr`, `/usr/local`
and `/usr/local/bin` contained 22, 10, 10 and 0 entries respectively.
All four digests and inode attributes matched Ubuntu before launch and
after return. All six earlier sample hashes and the superblock proof passed.

The ext4 phase used one superblock command and 603 metadata commands.
SrvrOS released the claim with no mount, journal replay or ATA writes.
Both AHCI engines stopped without active commands or SATA errors.
Ubuntu returned with the one-shot cleared. Ubuntu EFI and both SrvrOS
payloads matched their archives. The archived receipt passed replay.
No offline USB filesystem check was performed after return. Regular file
contents and a full ext4 mount remain untested on this SSD.

### Ubuntu ext4 regular file trial

The 2026-12-17 v6 trial builds on the directory result at `c62362683`
with main at `63604478e`. The retry passed on this machine. This profile
checks the clean Ubuntu filesystem without mounting it, publishing VFS
nodes, replaying its journal or permitting ATA writes.

The inspector holds one read-only claim while walking from inode 2 to
`/usr/share/common-licenses`. It matches exact basenames, checks both
directory record type and inode mode, and resolves the extent tree using
the ext4 driver. A caller must approve the block map before data reads.
The original v6 inspector buffered one file at a time up to 64 MiB.
The current inspector streams data in 64 KiB chunks, reads holes and
unwritten ranges as zeroes, and refuses symlinks. An error invalidates
the batch. The physical profile accepts only the captured contiguous
maps for BSD (1,499 bytes), Apache-2.0 (11,358) and GPL-3 (35,149).
AHCI independently bounds and orders the 95 file sectors, with a combined
limit of 3,000 metadata and file commands after the superblock. SHA-256
covers exactly 48,006 bytes across the three independent digests.

Stage with `tools/hardware_boot.py stage --air62-ssd-probe-volume 554B-27A0
--air62-ssd-partition-read --air62-ssd-ext4-super --air62-ssd-ext4-walk
--air62-ssd-ext4-files`. Use `--partition --ext4 --walk --files` with
both `tools/air62_ssd_probe.py reference` and `check`. Confirm group
placement, filefrag mappings and Ubuntu hashes before installing and
recapture after installation and immediately before launch. Stop if
any reference changes. Keep the recovery payload and Ubuntu default.

Require the fresh USB receipt named in the launch record, matching the launch
reference, all earlier GPT and superblock proofs, 902 groups, four
directory hashes, three matching file identities and digests, completed
I/O counts, claim release, clean port retirement and zero writes.
The USB stores the receipt without file contents. Both VM rehearsals
must refuse the foreign board before AHCI access. Only the physical
return can establish native acceptance.

### 2026-12-17 — first physical ext4 regular file trial failed

Release `5fbe68d1836bc484` from `708db95f7` booted and saved a fresh
failure receipt. All six GPT and partition samples, the ext4 identity,
902 group descriptors and the listings of `/` and `/usr` matched the
launch reference. The first missing listing was the indexed directory
`/usr/share`. The probe reported one superblock read, 601 metadata
commands and zero regular file commands. No file digest was produced.
The receipt does not distinguish an inode, index, directory entry or
read refusal. Check this path before retrying. Keep v6 unaccepted.

The probe reported no mount, replay or ATA writes. Both port engines
stopped with no outstanding commands or SATA errors. Ubuntu returned
with the one-shot cleared. Ubuntu EFI, the installed and recovery
payloads, the four Ubuntu directory listings and the three Ubuntu file
hashes still matched. The archived receipt reproduced the failure.
No offline USB filesystem check was performed after return.

### 2026-12-17 — indexed directory checksum retry

The captured 4 KiB HTree root of inode 3932170 has two leaf pointers.
Its index tail starts with `0xde00000c`, the marker used by an ext4
directory leaf. The old reader rejected that word and assumed zero
when computing the checksum. Zeroing both words gives `0xaff2a5d8`.
Hashing the first word as stored and zeroing only the checksum gives
`0x4f059737`, matching the disk and Ubuntu's debugfs.

The shared ext4 reader now includes those four bytes in CRC32C. The
writer still initializes new tails to zero. The captured block failed
the old reader and passed the corrected reader. A disposable two-leaf
fixture also passes e2fsck and regular file lookup, while changes to the
index, marker or checksum without a matching CRC fail validation.

Repeat the v6 file trial with the original SSD sector restrictions and
the same three Ubuntu files. The retry writes a fresh USB receipt named
`srvros-work/air62-ssd-files-<release>.log` using the 16 hex digits from
the validated boot profile. Preserve the original failure log. Use the
launch record's receipt path for collection. All four directory listings,
three file digests and clean retirement remain required for acceptance.

### 2026-12-17 — physical ext4 regular file retry passed

Release `0588759caac29eed` from `4cfe7168b` validated all 902 groups
and all four directory listings, including 251 entries in the indexed
`/usr/share` directory and 17 in `common-licenses`. The three regular
files BSD, Apache-2.0 and GPL-3 totalled 48,006 bytes. Their inode numbers,
sizes, contiguous extents and SHA-256 digests matched Ubuntu before launch
and after return. The ext4 phase used one superblock command, 608 metadata
commands and 16 file commands. The probe released its claim without a
mount, journal replay or ATA writes. Both AHCI engines stopped with no
pending commands or SATA errors.

Ubuntu booted with the one-shot cleared. Ubuntu EFI and both SrvrOS
payloads matched the archives. The original failure log remained intact
and the new receipt passed archived replay. No offline USB filesystem
check was performed after return. Physical acceptance covers these bounded
reads. Sparse and fragmented file reads remain host-tested only.

### Ubuntu ext4 large and sparse file trial

The 2026-12-17 v7 profile extends the v6 probe from `357f9bc91`.
The integration baseline inspected was `5e6c62d06`. The companion pins
are unchanged. The physical trial passed on this unit.

Ubuntu created three dedicated read-only files under the private directory
`/var/tmp/srvros-air62-ranges` on this unit. Keep these files in place
through return collection. A copy can have a different inode, map or hole
layout even when its hash matches. Stop and recapture if the layout changes.

| File | Logical bytes | Mapped 4 KiB blocks | Physical runs | Hole blocks |
| --- | ---: | ---: | ---: | ---: |
| large.bin | 4,194,427 | 1,025 | 2 | 0 |
| fragmented.bin | 917,577 | 225 | 2 | 0 |
| sparse.bin | 8,388,695 | 7 | 3 | 2,042 |

The fragmented file crosses a 32-block physical gap at logical block 64.
The sparse file has leading, interior and trailing holes. The inspector
validates the entire map before reading each file, then streams at most
64 KiB at a time into SHA-256. The block map still scales with the file's
logical length and existing map and stream limits apply. Zero ranges
contribute to the digest without issuing I/O. AHCI independently permits
only the next sectors of each captured run, rounded to the final sector
at EOF. The five-second deadline and combined 3,000-command limit after
the superblock still apply. No SSD mount, replay, flush or write is allowed.

Stage with the v6 arguments followed by `--air62-ssd-ext4-ranges`. Append
`--ranges` to the v6 reference and check commands. Require the four
directory identities and exact lookup of the fixture directory. Compare
full listings for `/`, `/var` and the fixture directory. For `/var/tmp`,
compare inode, mode, size and block only because systemd changes unrelated
entries across boots. Require a fresh release-specific receipt, the three
map summaries and all 13,500,699 logical bytes verified against Ubuntu.
Check claim release, zero ATA writes, clean retirement and Ubuntu recovery.

### 2026-12-17 — physical ext4 large, fragmented and sparse reads passed

Release `de880582ea91965b` from `e28c839a4` validated all 902 groups,
the three stable directory listings and the identity of `/var/tmp`.
All three files matched their pre-launch and post-return Ubuntu inode
numbers, lengths, extent maps and SHA-256 digests. The reader verified
13,500,699 logical bytes across seven physical runs. It issued 1,257
file commands for 1,257 mapped blocks and skipped all 2,042 holes.
The ext4 phase also used one superblock command and 605 metadata commands.

SrvrOS released the claim without mounting the SSD, replaying the journal
or issuing ATA writes. Both AHCI engines stopped with no active commands
or SATA errors. Ubuntu returned with the one-shot cleared. Ubuntu EFI and
both SrvrOS payloads matched their archives. The new USB receipt passed
archived replay. No offline USB filesystem check was performed after
return. Physical acceptance is limited to the pinned read-only probe.

### Ubuntu ext4 console and desktop trial

Selected reads verified. Shutdown classification still needs confirmation.
Build the compact desktop with
`make build/air62-ssd-image/initramfs.tar`. Text opens the SSD checklist
when entering the desktop. Stage the attended v9 profile with
`python3 tools/hardware_boot.py stage --air62-ssd-probe-volume 554B-27A0 --air62-ssd-browse`.
Use `--partition --ext4 --browse` with the Air6,2 reference and check
commands. Preserve earlier receipts. Verify both sets of captured paths,
their placement and the six content hashes before launch.

The system runs from RAM. The regular ext4 driver publishes a selected
read-only tree at `/ssd` after checking the clean Ubuntu filesystem,
group metadata, indexed directories, file identities and extent maps.
Only the three public licenses from v6, the three fixtures from v7 and
their ancestor directories are visible. Other paths and symlinks are
excluded. No journal replay, SSD writes or SSD flushes are permitted.
Once mounted, the controller admits only data reads within those six
maps. Each live request has a fresh five-second deadline. The kernel reads
and hashes all six through the VFS before opening the console.

Keep AC and the test USB attached. The monitor shows the checklist and
`ssd` repeats it.

1. Run `df /ssd` and confirm ext4 in read-only mode.
2. Run `ls /ssd/usr/share/common-licenses` and
   `cat /ssd/usr/share/common-licenses/BSD`. Confirm readable text.
3. Run `ssd desktop`. In Files choose System root, then browse through
   `ssd`, `usr`, `share` and `common-licenses`. Open `BSD` in Text.
4. Browse `/ssd/var/tmp/srvros-air62-ranges` and check the sizes of
   `large.bin`, `fragmented.bin` and `sparse.bin`. Avoid printing the binaries.
5. Return via the top menu's Console action. Confirm both read counts are
   positive. Type `reboot` to release the mount, retire AHCI, write
   `srvros-work/air62-ssd-browse-<release>.log` and unmount the USB.
   Photograph any refusal or error.

The receipt covers startup verification and shutdown, excluding the
interactive transcript. Require all six Ubuntu hashes, console and desktop
reads, a normal desktop return, stopped engines and no outstanding commands.
Confirm visible listings and displayed text separately with the operator.

### 2026-12-18 — SSD console and desktop trial refused before AHCI

Release `4d9104e0639a8b6c` from `a2bacf668` reached the monitor startup
sequence. The photographed console shows the SanDisk mounted at `/work`
with 13 files. Workspace marker validation succeeded, write admission
failed and SrvrOS unmounted the volume. The SSD trial stopped before
the AHCI probe. There is no session receipt. The launcher verified USB
allocation, write eligibility and headroom before boot. After return,
the USB file tree matched the archive, the boot ID changed, the one-shot
cleared and the Ubuntu EFI files, test and recovery payloads matched.
No offline USB check was run on return. Preserve the photograph and launch
record in the release's `browse-return` archive.

The v8 writable RAM copy used the ordinary inode allocator for `/fat`.
The USB sidecar assigns inode 2 to `/work`, also the first ordinary inode
after the VFS root. A conflict during metadata restore blocks writes.
The original console message combined filesystem and USB enable failures,
so the photograph alone cannot distinguish them.

The v9 retry uses the read-only embedded desktop image with reserved boot
inodes and skips disk fallback. The workspace keeps its original metadata
and all write admission checks. USB enable and filesystem refusals now have
separate messages. Physical acceptance of both interfaces remains pending.

The disposable exFAT regression reproduced the blocked workspace alongside
a clean writable RAM mount. With `FS_BOOT_IMAGE` the same workspace
restored its saved identities and passed the writable check without
changing the USB fixture. The collision guard still rejects an attempted
restore over a live boot inode.

### 2026-12-18 — SSD workspace recovered, metadata walk stopped

Release `9e18cf2301a0fbf4` from `bf02e3c85` saved the matching failure
receipt. The screen confirmed USB unmount and write revocation. Both GPT
views were read-only, all six disk and partition sample hashes matched,
and the Ubuntu superblock passed its compatibility and checksum checks.
The controller recorded one superblock and 627 metadata commands, zero
file commands and zero ATA writes. Both engines retired with clear CI,
SACT and SERR. Neither interactive interface was reached. Ubuntu returned
with the one-shot cleared and the installed payloads and EFI files intact.
The receipt and workspace metadata were the only USB file changes.
No offline USB check was run after return. See the release archive's
`browse-return` directory for the photograph, failed receipt and trace.

The receipt does not record the rejected LBA. Replaying the captured path
order with the production 32-sector cache and the earlier license trial's
metadata baseline reproduced refusal after command 627. Revisiting the
root directory requested the first three sectors of block 9264 because
the remaining five were cached. The filter required all eight sectors.
The revised v9 browse filter accepts a missing run wholly inside one
approved metadata block. The exact single-sector inode and descriptor
rules, terminal probes, data-only live phase and write refusal remain.
Host replay completed at 684 metadata commands. This count depends on
cache state and filesystem allocation. Physical file verification and
console and desktop acceptance remain pending.

### 2026-12-18 — SSD console and desktop reads observed, reboot incomplete

Release `a731ddf68d7ef09a` from `083ca255c` reached the interactive
checklist after the six VFS content checks. The operator confirmed console
and desktop reads, including opening BSD in Text. The photograph shows
`reboot` reached the controller trace after releasing `/ssd`. The last
port snapshot shows stopped engines, no active commands, SSTS `0x630`
and SERR `0x50000`. The stop routine rejected any nonzero SERR and
returned before writing the receipt. No saved byte counts or final USB
unmount proof are available. The trial remains incomplete.

The launch reference and boot ID transition were verified, the USB tree
matched its preboot copy, the one-shot cleared, and Ubuntu EFI and both
SrvrOS releases matched their archives. No offline USB check ran on
return. See the release's `browse-return` archive for the photograph
and operator report.

The retry checks for an idle port both before and after stopping it.
Only the captured Slumber state with the PHY ready change and COMWAKE
bits, ATA signature, ready task file and zero interrupt status qualifies
for the nonzero SERR exception. This applies only at final retirement.
The trace retains the original diagnostics. A stopped port with a fault
produces a failed session report. An unproved stop still blocks shutdown.
Repeat the same checklist and leave the desktop idle for about a minute
after opening BSD before returning to Console and issuing `reboot`.
Verify the matching receipt and Ubuntu return before accepting shutdown.

### 2026-12-18 — selected SSD reads verified, idle interrupt reported as failure

Release `9df5d8646a0246e1` from `44a5913ca` recorded 1,499 bytes read
by the console and 1,499 by the desktop, a normal desktop exit and zero
ATA writes. The operator reported success. The six VFS SHA-256 hashes
matched the launch and post-return Ubuntu files, covering 13,548,705
logical bytes. The session used 686 metadata and 1,277 file commands.
The internal filesystem was unmounted, both engines stopped, CI and SACT
were clear, and the USB received the complete report. Ubuntu returned with
the one-shot cleared. Ubuntu EFI and both SrvrOS payloads matched their
archives. Only the receipt and USB metadata changed. No offline USB check
was performed on return.

The recorded result remains `FAIL`. The stopped SATA link showed SSTS
`0x630`, SERR `0x50000`, TFD `0x50`, signature `0x101` and PxIS
`0x00400000`. The previous check required PxIS zero. Bit 22 reports
[PHY ready change](https://github.com/torvalds/linux/blob/master/drivers/ata/ahci.h),
consistent with the link event already present in SERR. The revised
terminal check allows only this bit or zero for that exact idle case.
The collector still rejects a failed receipt. See the release's
`browse-return` archive for the original report and independent checks.
Repeat the idle checklist to confirm the corrected shutdown result.

### Automatic SSD console and desktop confirmation

Stage with `tools/hardware_boot.py stage --air62-ssd-probe-volume 554B-27A0 --air62-ssd-auto`
after building the same kernel and RAM desktop as the attended trial.
Version 10 selects `srvros.ssd-browse=auto`. The manual version 9 option
`--air62-ssd-browse` remains available for testing navigation by hand.

Use the usual Ubuntu reference and receipt checks with
`--partition --ext4 --browse --auto`. Keep AC and the designated workspace
connected. After the six read-only hash checks, the console lists three
files per directory and reads BSD. The desktop opens the license and range
directories in Files in succession and loads BSD directly in Text. Leave
the keyboard and trackpad alone. Text stays open for a minute before the
desktop requests its normal exit. The trial checks window readiness,
client exits, elapsed time and file byte counts. It does not inspect
rendered pixels or test double-click dispatch.

The normal restart checks retire the SSD, save the release-specific USB
report and unmount the workspace before automatic reboot. Photograph any
refusal. A return to Ubuntu alone does not establish success. Check the
report for the automatic session, controller state and final PASS.

On December 18, a disposable KVM guest with copies of the six Ubuntu
files in its RAM image ran `run /fat/bin/deskd --ssd-auto`. Both Files
listings returned status zero, Text read 1,499 bytes and all three clients
exited without errors. The desktop returned status zero. This exercised
the desktop sequence independently of the physical AHCI and USB paths.
The matched pins were SrvrApps `9515e4cd`, SrvrUI `4c05fc09` and
SrvrPorts `a38f4d52`.

### 2026-12-18 — Automatic SSD confirmation passed on Air6,2

Release `25fc2a3035acc3d5` from `874feb081` passed the physical v10
trial and Ubuntu receipt verification. The console listed six files.
All six SHA-256 hashes matched across 13,548,705 bytes. The console and
desktop each read 1,499 bytes of BSD. The desktop exited normally after
66.018 seconds including the idle interval.

The same PHY ready change occurred at retirement (PxIS `0x00400000`,
SSTS `0x630`, SERR `0x50000`). Both engines stopped with CI and SACT
zero. The internal mount was released with no ATA writes or journal
replay. This confirms the idle handling for this drive and the six
selected files. Broader Ubuntu filesystem access remains untested.

Ubuntu resumed with the GRUB one-shot cleared. The installed release,
recovery and Ubuntu EFI files matched their archives. Only the receipt
and workspace metadata changed on SanDisk `554B-27A0`. No offline USB
filesystem check was run on return. The release's local `browse-return`
archive holds the launcher, references, report and verification results.

### On-demand read-only Ubuntu browsing

The opt-in general trial extends the selected-file mount after the existing
GPT, filesystem identity, extent and six content checks. It permits reads
inside the captured Ubuntu ext4 block range, one filesystem block per DMA
at most. The SSD and both GPT views have no write or flush callback.
The controller rejects writes, flushes and reads outside that range in
the expanded session. Dirty filesystems and journal replay remain excluded.

A VFS lookup discovers the requested path. Opening a directory or running
`ls` adds its immediate public children. New directories require read and
search permission for others. New regular files require read permission
for others. The original six explicitly selected files remain available.
Symlinks, special files, unsupported inode formats and external attribute
blocks are excluded. This view does not implement Linux user identities
or ACL evaluation. It is intended for the owner of this test laptop.

The driver checks inode checksums before publishing names and checks
extent ownership when first using a map. Hard links share the map. Names
and validated maps stay resident until unmount. The current limits include
4,096 retained nodes per mount, 4,096 entries per directory scan, 16 MiB
of directory data, 512 MiB per streamed file and 64 MiB per whole-file
read. Exceeding limits can prevent further discovery until unmount.
No recursive scan runs at boot.

Build the same kernel and RAM desktop as the selected-file trial. Stage
the automated v12 profile with the following command.

```sh
python3 tools/hardware_boot.py stage --air62-ssd-probe-volume 554B-27A0 --air62-ssd-general --air62-ssd-auto
```

Add `--partition --ext4 --browse --general --auto` to the Ubuntu reference
and receipt commands. For an interactive v11 trial substitute
`--air62-ssd-browse` for `--air62-ssd-auto` and omit `--auto` from both
collector commands. The original v9 and v10 trials keep the tighter
selected-file controller limits.

The general trial hashes `/etc/debian_version`,
`/usr/share/distro-info/devuan.csv` and `/usr/share/common-licenses/Artistic`
through the mounted VFS. Compare all nine hashes with Ubuntu after return.
The automated trial lists 14 licenses and four distribution files, prints
the 468-byte CSV in the console, opens both folders in Files and reads the
6,111-byte license in Text. Leave AC and the workspace connected through
the one-minute idle interval and automatic restart. Photograph any refusal.
A normal return requires a matching report, desktop exit, stopped port,
released internal mount and zero ATA writes.

A disposable KVM RAM desktop with the 18 public files showed both listings
and the full Text read, then exited with three clients reaped and no
errors. Host ext4 fixtures separately exercise discovery, hard links,
access filtering and read failures. Pins match the v10 confirmation.

### 2026-12-18 — On-demand Ubuntu ext4 browsing passed on Air6,2

The automated v12 trial on release `48fd0f724daaac87` from `ec6c2c122`
passed physical and Ubuntu receipt checks. All nine SHA-256 hashes matched
across 13,555,294 bytes, including the three on-demand paths above. The
console listed 18 files and read all 468 bytes of `devuan.csv`. The desktop
read all 6,111 bytes of `Artistic` and exited normally after 66.11 seconds,
including the idle interval. The trial covered these paths and automatic
app launches. Manual navigation and other directories remain unverified.

The SSD reported the previously confirmed idle notification. Both engines
stopped with CI and SACT zero. SrvrOS released the mount with no journal
replay or ATA writes. Ubuntu resumed with the GRUB one-shot cleared.
Ubuntu EFI, the installed release and recovery matched the archives.
Only the new report and workspace metadata changed on SanDisk
`554B-27A0`. No offline USB filesystem check ran on return. The local
release archive contains the verified evidence under `browse-return`.

### 2026-12-18 — Regular desktop SSD integration scope

Starting at `bdf7ec391` with integration baseline `448791bf4` and the
existing matched pins. The next opt-in Air6,2 profiles will exercise the
regular desktop, public ext4 symlinks confined to the mount, larger
listings and Files document activation. Changes span the ext4 reader,
desktop file service, deskd, SrvrApps Files and the Air6,2 trial tools.
Keep the existing SSD partition and command bounds and the v12 recovery
evidence. Check the combined guest before staging physical media.

### Regular desktop SSD trial

The two opt-in profiles use the regular desktop supervisor with SrvrApps
`ff35230f4f63a6664e3bac7b23e6d38190c45d3b`. The existing Air6,2 hardware,
clean ext4, partition and read-only command checks still apply. There is no
journal replay, SSD write or automatic mount on an ordinary Ubuntu boot.

For attended use, stage with `--air62-ssd-probe-volume YOUR_USB_UUID
--air62-ssd-general --air62-ssd-desktop --air62-ssd-browse` (v13).
Files opens at `/ssd`. Use Internal SSD in the wide sidebar or navigate
from System root. Open a document in Files, return to Console from the
top menu, read `cat /ssd/etc/os-release` and type `reboot` to save the
report. Use `ssd desktop` to reenter the desktop.

The reader retains up to 8,192 nodes per desktop mount and scans up to
8,192 entries per directory. Previously visited folders share that node
budget. Files pages through eligible names in groups of 256, sorts each
page separately and remembers the page in navigation history. Existing
path, name and application limits still apply, including the 64 KiB
desktop document read limit. Absolute symlinks start at the Ubuntu
partition root. Relative links start at their containing directory.
Resolution stops at 40 links and refuses traversal above the mount.
Files omits inaccessible targets. Console listings mark links with `@`.

For the automated trial (v14), replace `--air62-ssd-browse` with
`--air62-ssd-auto`. Use `--partition --ext4 --browse --auto --general
--desktop` for both Ubuntu reference and report checks. Retain the nine
existing file comparisons and compare the two linked documents against
Ubuntu SHA-256 values. The console counts 14 regular licenses and four
distro files and reads 410 bytes through `/etc/os-release`. Files must
reach page two of `/usr/share/doc`, go up to `/usr/share`, enter
`common-licenses` and activate `LGPL`. Text must read 7,652 bytes.
The return check compares the discovered doc entry count with Ubuntu.
Leave AC and the report USB connected. Allow a minute of idle time
after Text appears, followed by desktop exit, SSD retirement, USB
report and unmount, then automatic restart. Photograph any refusal.

Host coverage includes a 4,200-file indexed directory, short and
block-backed links, cycles, confinement, page changes and worker errors.
The disposable ext4 VM exercises the regular supervised session and
Files-to-Text dispatch. Physical validation of this profile is pending.

### Regular desktop shutdown timing investigation

On release `aecbbcc77be477ec` (SrvrOS `1ec5808b7`), the automated
physical desktop trial discovered 1,761 doc entries. Files and Text
exited after 61.53 seconds. Console and desktop reads were 410 and
7,652 bytes. All eleven hashes matched Ubuntu across 13,563,356 bytes.
The report is **FAIL**. At retirement the engines were stopped and
CI and SACT were zero, but TFD was 0x80 and SSTS was 0x133.
SERR 0x50000 and IS 0x400000 also appeared in the earlier successful
idle run with TFD 0x50 and SSTS 0x630. A single final sample cannot
distinguish a transition from a persistent fault. No replay or ATA
writes were reported. Ubuntu and recovery verified on return. The
failure evidence is archived under the release's `browse-return`.

Scope from this checkpoint against integration baseline `6c8d5ff62`
is Air6,2 read-only AHCI shutdown timing, receipt checks and tests.
Keep the desktop pins, command restrictions and stopped-state gate.

### Bounded SSD readiness retry

Repeat the regular desktop v14 trial with the same file and timing
checks. After unmount, the Air6,2 reader samples readiness before
clearing ST and again after CR clears, while FIS reception is still
enabled. Both phases share 500,000 microseconds and 250,000 samples.
These are conservative trial limits. The single failed sample does
not establish the SSD's actual transition latency.

The reader only polls registers. It issues no wake command, reset,
retry or diagnostic clear. An active link with the sticky wake
diagnostics cannot pass as idle. Expiry stays a failure even if the
last stopped-port snapshot looks healthy. A safely stopped failure
can be reported to USB. Uncertain DMA ownership prevents normal exit.

Use the same reference command and add `--require-readiness` to the
return check. The `air62-ssd-ready` row records elapsed microseconds,
total polls and the first TFD and SSTS samples on each side of command
engine stop in decimal. The separate final `retire-return` snapshot
must still pass the original checks after FIS shutdown. Older reports
remain readable without the new option.

Host tests exercised transitions on either side of ST, the shared
deadline, a frozen or regressing clock, task-file errors, new DMA
activity and a late busy status. Files, ext4 and boot-tool regressions
passed with unchanged pins (SrvrApps ff35230f4, SrvrUI 4c05fc09c,
SrvrPorts a38f4d527). Physical acceptance is pending.

### Bounded SSD readiness return

Physical release `c7df2f0d3659d733` at `c0bcf8c30` failed shutdown.
The first pre-stop sample already showed TFD 0x80 and SSTS 0x133.
The readiness gate rejected that sample after 5 microseconds and one
poll. The 500 ms deadline was never reached. The zero fields for the
second readiness phase mean it was skipped. The separate retirement
snapshot showed both engines stopped, CI and SACT zero, TFD 0x80,
SSTS 0x133, SERR 0x50000 and IS 0x400000. The first sample lacks
CMD, SIG, IS and SERR. Capture those and the rejecting condition
before changing any acceptance criteria.

The console read 410 bytes and the desktop read 7,652 bytes, discovered
1,761 doc entries and exited after 61.53 seconds. All eleven hashes
matched 13,563,356 bytes of Ubuntu references. No replay or ATA writes
were reported. Ubuntu EFI, the installed payload and recovery verified.
GRUB's one-shot selection cleared. Only the report and workspace metadata
changed on the USB. No offline USB filesystem check ran on return.
The release archive retains the failure under `browse-return`.

### First readiness sample investigation

From `5de5f7853` against main `6c8d5ff62`, instrument the Air6,2
read-only AHCI readiness gate and its report collector. Capture the
values actually tested, the failing condition and the independent
retired-port state. Keep the existing desktop pins, sample and time
limits, readiness criteria and DMA ownership checks.

### Shutdown register capture retry

Repeat the v14 automated desktop trial without changing the controller
policy or desktop pins. The new kernel retains the first poll before ST
clears and the first poll after CR clears if reached. If a later poll
rejects the device, the report also retains that poll. The decision
uses the recorded TFD, SSTS, SIG, SERR, IS, CMD, CI and SACT values.
The remaining standard controller and selected port registers are
read consecutively for context. This is not an atomic hardware snapshot.
Reserved and vendor fields are excluded. Only the driver's own FIS
page may supply the three status words.

Each `air62-ssd-snapshot` includes the phase, cumulative poll number,
timestamp and decision. `air62-ssd-gate` identifies the first rejecting
condition in evaluation order or readiness. A ready gate alone does
not establish successful retirement. Keep the final stopped-port and
receipt checks. Unproven DMA shutdown still requires a photograph
and manual restart, with no USB report attempted.

Use `--require-readiness --require-snapshot` on the return check.
The local collector saves diagnostic rows separately even on rejection.
The driver tests covered each register rejection, deadline, poll
exhaustion, changed registers and foreign FIS refusal. The host
collector decoded 20 simulated shutdown cases. Storage, ext4, Files
and boot tool tests passed. Physical register capture is pending.

### First readiness sample return

Release `85de79fed54f4a3f` at `6af3473e1` recorded **FAIL**.
Before clearing ST, poll 1 rejected `interrupt-status` after 5 µs.
TFD was 0x50, SSTS 0x630, SIG 0x101, SERR 0x50000, CMD 0x11c017
and PxIS 0x400021. CI and SACT were zero. The final sample 32 µs
later showed both engines stopped and PxIS 0x400000. TFD, SSTS,
SERR, CI and SACT were unchanged. This run isolated extra PxIS bits
0 and 5 (D2H register FIS and descriptor processed). The snapshots
do not establish their origin or explain the earlier busy samples.
Compare a verified final read completion with the first shutdown
sample before changing policy. Retain the final stopped-port checks.

Console and desktop read 410 and 7,652 bytes. The desktop exited
after 61.54 seconds with 1,761 doc entries. All eleven SHA-256
values matched Ubuntu over 13,563,356 bytes. No ATA writes or replay
were reported. Ubuntu EFI, the installed payload and recovery verified,
and the GRUB one-shot cleared. Only the receipt and workspace metadata
changed on USB. No offline USB filesystem check ran on return.
The archived `browse-return/shutdown.json` preserves the first sample.

### Final read correlation scope

From `d54c9d1d1` against integration baseline `6c8d5ff62`, correlate
the last Air6,2 live Ubuntu partition read with the raw shutdown samples.
Limit completion handling to proven notifications while the controller
still receives FISes. Preserve the independent stopped-port checks,
command limits, DMA ownership rules and matched desktop pins.
Work covers the AHCI reader, return verifier and host tests.

### Last DMA read and shutdown correlation trial

Repeat the automated v14 desktop profile. The previous run did not
capture the last read, so it cannot establish where the two flags came
from. The new `air62-ssd-read` row records the final live Ubuntu read's
sequence, global command count, timestamp, sector range, transfer count,
pre-issue interrupt status, completion registers, owned DMA addresses
and device-to-host status. Only a fully copied, in-bounds READ DMA EXT
can qualify. A subsequent command invalidates the previous evidence.

Before FIS shutdown, the readiness check can classify bits 0 and 5
together as completion notifications only when they were absent before
issue, appeared as exactly 0x21 at successful completion and remained
present in consecutive readiness samples. It checks the latest command,
full byte count, status, idle queues, DMA ownership and unchanged status
FIS. No new interrupt acknowledgement, device command or SSD write is
issued. The raw samples retain both bits. A `read-wait` decision must
still reach readiness within the original deadline and poll budget.
A `read-ready` decision only passes that phase. Neither permits completion
bits to remain in the raw retired-port sample.

Keep the existing v14 reference and add `--require-completion` alongside
`--require-readiness --require-snapshot` on return. The collector compares
the final read with the session command count, both readiness samples
and the separate retirement snapshot. A clean run without the pair
during shutdown does not exercise the notification classification.
Preserve failed receipts and their decoded `shutdown.json` separately.

The host model exercised consecutive reads, short transfers, stale
evidence, changed DMA buffers, late interrupts, busy status and faults.
The Ubuntu verifier decoded driver output from simulated disappearance
and persistence of the pair at retirement and rejected persistence.
Storage, Files, ext4, boot tooling and receipt regressions passed with
unchanged pins. Physical correlation is pending.

### Last read correlation return

Physical release `d283985a83bc0c52` at `e542eeb7f` recorded **FAIL**.
The final read (sequence 2467, command 3227, LBA 135355518) transferred
512 of 512 bytes. PxIS changed from 0x400000 to 0x400021, adding
exactly 0x21. TFD was 0x50, D2H was 0x00504034 and SERR was 0x50000
at completion. No pre-command SERR sample was captured. The proof
requires zero initial PxIS, exactly 0x21 at completion and zero SERR.
This run did not satisfy those conditions.

The first shutdown poll 60.848 seconds later still had PxIS 0x400021,
but TFD was 0x80 and SSTS 0x133. It rejected interrupt-status after
5 microseconds. The stopped port showed PxIS 0x400000 with TFD still
busy. Both engines stopped and CI and SACT were zero. The addresses,
D2H word and SERR agreed across completion and both shutdown samples.
Capture pre-command link and error state to separate existing flags
from new faults. Preserve the independent busy and retirement checks.

Desktop exit took 61.53 seconds including idle. The console and desktop
read 410 and 7,652 bytes and the session discovered 1,761 doc entries.
All eleven hashes matched Ubuntu across 13,563,356 bytes. No ATA writes
or journal replay were reported. Ubuntu EFI, installed release and
recovery verified with GRUB one-shot cleared. Only the new receipt
and workspace metadata changed on USB. No offline USB filesystem check
ran on return. Evidence is archived under the release's `browse-return`.

### Completion baseline and busy-state scope

From `1e1cc7163` against main `6c8d5ff62`, retain the link state and
sticky diagnostics around the last Air6,2 live partition read. Compare
the completion delta against a narrowly validated pre-command state
and measure busy transitions during the existing shutdown wait. Scope
is the AHCI reader, report verifier and tests. Preserve read-only
admission, queue and DMA checks, the shared readiness bounds, the
independent retired-port checks and the matched desktop pins.

### Pre-command baseline and busy history trial

Repeat the regular v14 automatic desktop run with the same desktop pins.
Three previous automated runs retired with TFD 0x80 and SSTS 0x133.
Another (`85de79fed54f4a3f`) saw 0x50 and 0x630 at nearly the same
desktop duration. The last run rejected the interrupt state on its
first poll. Those observations cannot establish how long busy lasted.

The extended `air62-ssd-read` row records PxIS and SERR before the
existing interrupt acknowledgement, then the link, signature, task
file, engine, queues, PxIS and SERR immediately before issue. It also
records the link and signature at completion. A read can explain
exactly the new 0x21 pair. The pre-issue baseline must be zero or
PxIS 0x400000 with SERR 0x50000. Prior PxIS may include the preceding
0x21 pair. Require unchanged SERR through completion, an active link
and the original read and DMA proof. If the PHY flags were already
present, they must remain consistent while matching the pair. The
driver never clears extra bits or treats busy as ready.

Each sampled shutdown phase adds an `air62-ssd-busy` row. The first
and last busy timestamps and the subsequent clearing timestamp are
absolute monotonic microseconds. Zero indicates no observation.
Counts describe polling samples, not the entire preceding minute.
Transitions count changes in TFD or SSTS. A phase that never ran has
no row. Keep the 500 ms and 250,000 poll shared limits and check
the raw stopped port independently. No additional ATA commands,
wake requests, resets, journal replay or writes are enabled.

Keep the existing reference options. Add `--require-baseline` to the
completion return check. The local collector saves the diagnostic
history before testing success. Host tests and the collector agreed
on clean and persistent PHY baselines, busy clearing during polling,
persistent busy and residual completion interrupts at retirement.
Storage, Files, ext4, receipt and boot-tool checks passed. Physical
baseline validation and the cause of busy remain open.

### Physical completion baseline return

Release `2391479272de552b` at `1792714f8` **passed** on the Air6,2.
The last read (sequence 2467, command 3227, LBA 135355518) transferred
512 of 512 bytes. PxIS went from 0x400021 before acknowledgement to
0x400000 before issue and back to 0x400021 at completion. SERR stayed
0x50000. TFD was 0x50 and SSTS 0x133 before and after the read.

After the idle period, the first shutdown poll classified the pair as
`read-ready`. After ST cleared, PxIS was 0x400000 and the second poll
was ready. Both samples showed TFD 0x50 and SSTS 0x630. Readiness took
39 microseconds total. Neither poll observed busy, so recovery from a
busy state remains unverified on hardware. The retired port had both
engines stopped, CI and SACT zero and no residual completion bits.

The desktop exited after 61.56 seconds including idle. Files discovered
1,761 doc entries. The console read 410 bytes and Text read 7,652.
All eleven SHA-256 values matched 13,563,356 bytes of Ubuntu references.
The internal mount was released with no journal replay or ATA writes.
Ubuntu EFI, installed payload and recovery verified on return with the
GRUB one-shot cleared. Only the new report and workspace metadata
changed on USB. No offline USB filesystem check ran on return.
The verified records are archived under the release's `browse-return`.

### Repeated SSD shutdown trial scope

From `2465938b2` against main `95159fd9b`, prepare repeated Air6,2
automated desktop trials using the same kernel, initramfs and bootloader
as `2391479272de552b`. Scope is the release naming in hardware boot
tooling, tests and evidence comparison. Keep each USB report and all
previous failure records. Preserve one-shot selection and Ubuntu recovery.

Count the existing pass as boot 1. For boot 2 use the following stage
command from the same clean build. For boot 3 change the run number to
3 only after collecting and checking boot 2.

```sh
python3 -B tools/hardware_boot.py stage --air62-ssd-probe-volume 554B-27A0 \
  --air62-ssd-auto --air62-ssd-general --air62-ssd-desktop --air62-ssd-run 2
```

The optional run number (2 through 99) changes the v14 configuration
identity and thus the release-specific report path. Reusing a number
with identical inputs reproduces the same ID. Never remove an old
report to make room for a repeat. Compare the kernel, initramfs and
EFI loader byte for byte with boot 1 before installing each release.

Use a fresh Ubuntu one-shot launch for each boot. Verify the report
against that launch's references with the readiness, snapshot, completion
and baseline checks enabled. Compare the workload, first decision, busy
counts, polls and elapsed time at shutdown. Verify retirement, zero ATA
writes, a distinct Ubuntu return boot ID, cleared one-shot and intact
recovery before counting a pass. Record failures and stop the series on
any mismatch. A series with zero busy samples leaves the busy retry
path untested on hardware.

### SSD shutdown reliability, boot 2 of 3 (2026-12-19)

Release `c0266be9d600edd8` from `ab0fe36aa` passed. The kernel,
initramfs and EFI loader matched boot 1 byte for byte. All eleven
hashes matched over 13,563,356 bytes. Files saw 1,761 doc entries,
the console read 410 bytes and Text read 7,652 bytes.

Readiness took 38 microseconds across two polls versus 39 on boot 1.
PxIS changed from 0x400021 (`read-ready`) to 0x400000 (`ready`).
Neither boot observed busy. Both engines stopped with CI and SACT
clear. The internal mount was released with no replay or ATA writes.

The Ubuntu boot ID changed, the one-shot cleared and Ubuntu EFI,
the installed payload and recovery verified. Only the new report and
workspace metadata changed on USB. No offline USB check ran on return.
The release's archived `browse-return/series.json` compares both passes.
Boot 3 remains pending.

### SSD shutdown reliability, boot 3 of 3 (2026-12-19)

Release `dbd095fdc0e9f9e8` from `b8547371b` **failed** shutdown readiness.
The series ended with two passes and one failure. The desktop exited
after 61.47 seconds. A separate check of the recorded paths, sizes and
SHA-256 values against the launch reference matched all eleven files
(13,563,356 bytes). The internal mount was released with zero ATA writes.

The first poll was `read-ready` with PxIS 0x400021, TFD 0x50 and SSTS
0x630. The first sample after clearing ST, 33 microseconds later, showed
PxIS 0x400000, TFD 0x80 and SSTS 0x133. All 63,906 post-ST polls
saw busy through the 500 ms deadline. The final port snapshot still
showed busy with both engines stopped, CI and SACT zero and SERR
unchanged at 0x50000. The trace bounds the transition to the interval
around clearing ST. Its cause remains unresolved. Preserve the deadline
and rejection checks while investigating the link transition.

The new Ubuntu boot ID, cleared one-shot, Ubuntu EFI, installed payload
and recovery verified. Only workspace metadata and the new report changed
on the SanDisk. No offline USB check ran on return. The release's
`browse-return` archive contains the failed receipt, shutdown samples,
verifier rejection and comparison of the two prior passes.

### Post-ST link recovery scope

From `793514a8b`, checked against main `4eaaa7dbf`, investigate the
Air6,2 shutdown transition in the AHCI driver and receipt decoder.
Use a bounded terminal port reset only for the recorded busy timeout
after a correlated read, with host fault tests and a new automated
physical desktop release. Preserve all shutdown decisions, DMA safety
checks and evidence. No change to the Air6,1 path or dependency pins.

### Terminal link recovery trial

The failed boot changed from Slumber (SSTS 0x630) to Active (0x133)
between the two samples around clearing ST. Completion bits cleared
and BSY appeared despite zero CI and SACT. The two passing boots stayed
in Slumber. The trace cannot distinguish an autonomous wake from one
triggered by stopping the engine.

The automatic Files trial keeps the same idle interval and the original
500 ms readiness deadline. After a failed deadline only, the Air6,2
driver can attempt one port COMRESET using the sequence in
[AHCI 1.3.1 §10.4.2](https://www.intel.la/content/dam/www/public/us/en/documents/technical-specifications/serial-ata-ahci-spec-rev1-3-1.pdf#page=106).
Require the correlated final DMA read, matching port and FIS ownership,
no active commands or claims, and the recorded continuously busy
post-ST state. Quarantine the disk first. Keep ST and CR clear, retain
FIS reception, assert DET for at least 1 ms, release and poll for up to
500 ms or 250,000 polls. Keep raw error and interrupt bits for diagnosis.
Never restart I/O, override BSY or issue an ATA command. Loss of reset
control or DMA safety requires manual intervention.

Inspect the archived `shutdown.json` and raw retirement trace on return.
A new `air62-ssd-recovery` response requires the reset-specific D2H
word, task file and active link. Even a response leaves the original
deadline and FAIL intact. A clean pass without a timeout leaves reset
recovery unexercised. Preserve both outcomes separately from the earlier
three-boot series. Photograph a refusal or an unproved stop.

### Terminal link recovery build, first return (2026-12-19)

Release `f9cd14f2926d81b2` from `029aa7411` passed the ordinary
shutdown path. Readiness took 40 microseconds over two polls, with
zero busy samples. SSTS stayed at 0x630 and TFD at 0x50 while PxIS
went from 0x400021 to 0x400000. Both engines stopped with CI and SACT
clear. No terminal reset ran. The recovery sequence remains unverified
on hardware and the earlier timeout remains a failure.

The automated desktop exited, all eleven hashes matched over 13,563,356
bytes, and the internal mount was released with no journal replay or
ATA writes. Ubuntu returned with a new boot ID and the one-shot cleared.
Ubuntu EFI, recovery and the installed release verified. Only the new
report and workspace metadata changed on USB. No offline USB check ran
on return. The release's archived `browse-return` includes the trace
and a comparison with both prior successful workloads.

### Terminal link recovery build, second return (2026-12-19)

Release `55bee5e76d08a9ad` from `5f5478b13` passed with the same kernel,
initramfs and EFI loader as the first recovery trial. Both boots took
40 microseconds and two polls to reach shutdown readiness. The link
stayed in Slumber with no busy samples. Both engines stopped with CI
and SACT clear. Neither boot exercised the terminal reset.

The desktop exited and all eleven SHA-256 values matched over 13,563,356
bytes. The internal mount was released without journal replay or ATA
writes. Ubuntu returned with a new boot ID, the one-shot cleared and
EFI, recovery and the installed payload verified. Only the new receipt
and workspace metadata changed on USB. No offline USB check ran on
return. The archived `browse-return/series.json` compares both boots.

### Terminal link recovery build, final return (2026-12-19)

Release `fd6978949df386e8` from `96c69b5e7` passed. All three boots
of the same recovery kernel reached readiness in 40 microseconds over
two polls with no busy samples. All eleven hashes matched 13,563,356
bytes on each boot. The final desktop exited, the internal mount was
released without journal replay or ATA writes, and the port retired
with both engines stopped and CI and SACT clear.

Ubuntu returned with a distinct boot ID and the one-shot cleared.
Ubuntu EFI, recovery and the installed release verified. Only the new
receipt and workspace metadata changed on USB. No offline USB check
ran on return. The archived `browse-return/series.json` compares the
three passes. None exercised terminal COMRESET. The earlier intermittent
timeout remains unexplained and physical reset recovery remains unverified.

### Read-only SSD desktop integration scope

From `96c69b5e7` against main `4eaaa7dbf`, add an explicit Air6,2
regular desktop session with a read-only internal volume. Scope covers
boot tooling, session dispatch, Files navigation and return verification.
Start from Apps `ff35230` on the device branch, with UI and ports
unchanged. Preserve the board and disk checks, USB evidence, shutdown
deadline, terminal recovery and diagnostic profiles. Next checkpoint
is an automated session through the Internal SSD shortcut.

### Regular desktop with read-only internal SSD

Use only the matched Air6,2, Ubuntu SSD, reference data and SanDisk
workspace. The desktop session is opt-in. Other desktop boots do not
probe a new disk or widen an existing storage profile. Stage the
automated session on a clean, matched checkout with Apps `d184b64`,
UI `4c05fc0` and ports `a38f4d5`.

```sh
make -j3 build/kernel/srvros.elf build/air62-ssd-image/initramfs.tar
python3 -B tools/hardware_boot.py stage --air62-ssd-probe-volume 554B-27A0 \
  --air62-ssd-auto --air62-ssd-general --air62-ssd-desktop --air62-ssd-session
```

For attended use replace `--air62-ssd-auto` with `--air62-ssd-browse`.
These select the v16 automated and v15 interactive session profiles.
Both require the exact board, standalone RAM boot, workspace, disk,
partition, ext4, public access and confined link checks. They retain the
read-only AHCI provider and the monitor's storage shutdown path. No
journal replay or internal writes are enabled.

Files exposes **Internal SSD** in Places. Type `/ssd` in the location
field in narrow windows. The listing identifies read-only folders.
Use **Copy to** for a writable destination. Return to Console from the
top menu and enter `desktop` to reopen without remounting. Use `reboot`
to retire the port and save diagnostics. An attended session without
both diagnostic reads can close normally with `CLOSED`, which does not
count as a trial pass. A failed retirement still fails. Additional
attended boots preserve existing logs with numbered suffixes 01 to 99.
Automated boots always require the release's exact unused report path.

The automatic session exercises the Internal SSD action, opens usr,
share and doc, changes pages, returns to share, then opens the LGPL
link through common-licenses in Text. It retains the console checks,
one-minute idle, client exit checks and full shutdown evidence. Use
`--session` with the existing desktop receipt checker to bind the
session profile, volume marker, pre-command baseline, final DMA,
readiness and busy history. A reset response cannot convert a failed
deadline into a pass. Keep AC and the workspace connected. Photograph
any refusal or stop that requires a manual restart.

Run `tools/host-env.sh python3 -B tools/air62_desktop_volume_smoke.py`
for the desktop path in QEMU. The guest test passed with a disposable
ext4 USB image containing 300 document directories and a symbolic link.
It checked Files navigation, Text loading, both application exits,
unmount and an unchanged image hash. This covers the desktop path only.
The physical trial must separately verify AHCI reads and shutdown.

### Integrated desktop return and standard desktop scope (2026-12-19)

Release `b9fe455eae1de399` passed on this Air6,2. The integrated automatic
session counted 1,761 doc entries, 410 console bytes and 7,652 desktop
bytes. The return checker matched the Ubuntu references and verified
shutdown in two polls over 39 us with no busy samples, no terminal
reset, no mounted internal volume and zero ATA writes. The USB report
and launch evidence are archived locally. This does not exercise the
timeout recovery branch.

On device/macbookair6-2/ssd-read, promote the same guarded mount into
the attended Air6,2 desktop profile. Scope is boot configuration, kernel
dispatch, monitor diagnostics, receipt checking and tests. Preserve
other profiles and the existing AHCI and ext4 gates. Matched Apps
d184b64, UI 4c05fc0 and ports a38f4d5 stay pinned. Checked main
4eaaa7dbf and open device work including Air7,2 sleep before starting.

### Standard Air6,2 desktop (v17)

For the matched Air6,2 with the verified Ubuntu layout, use the following
standalone profile. Supply the UUID of the approved exFAT workspace.
The old SSD probe and automation flags are not part of this command.

```sh
make -j3 build/kernel/srvros.elf build/air62-ssd-image/initramfs.tar
python3 -B tools/hardware_boot.py stage --air62-desktop-volume 554B-27A0 --air62-ssd-first
```

The system runs from RAM. The standard profile binds the desktop release
and workspace to read-only SSD access. It starts Files at `/ssd` after
the board, device, ext4 and file checks pass. It does not replay the
journal. Normal desktop use has no scripted input or automatic timeout.
The USB holds the diagnostics. Keep it connected until shutdown. The
monitor retains the same mount across desktop exits, verifies that it is
still read-only and records successful exits, launches and combined time.
A failed launch or exit remains a failure even after a later success.
Other machine and recovery profiles do not acquire SSD access.

For the attended acceptance run, keep AC connected and photograph these
steps before rebooting.

1. In Files, confirm **Internal SSD** is read-only. Browse
   `/ssd/usr/share/doc` and try the next page.
2. Open `/ssd/usr/share/common-licenses/LGPL` in Text. Leave the
   desktop idle for about a minute, then return to Console via the top menu.
3. Run `cat /ssd/etc/os-release`, then `desktop`. Confirm Files returns
   to the internal SSD and open `/ssd/usr/share/common-licenses/BSD`.
4. Return to Console and run `reboot`. Photograph any refusal or stall.

Use the same launch reference as the integrated desktop, omitting
`--auto`. Check the matching report with `--partition --ext4 --browse
--general --desktop --standard`. The return check requires the exact
standard profile, successful exits, positive console and desktop reads,
and full baseline, completion, readiness and shutdown diagnostics. Verify
at least two successful launches for this reopen trial. Confirm the UI
steps separately. Ordinary sessions without diagnostic reads can end
with `CLOSED` and do not count as acceptance.

Preflight on the matched pins passed 408 boot and SSD unit tests,
Files, file service, storage, Air6,2 ext4 and EFI checks. In QEMU,
`tools/air62_desktop_volume_smoke.py` opened the normal desktop twice
on one disposable read-only ext4 mount. Both sessions opened Files at
`/ssd` and exited to Console. Paging, the linked Text document,
unmount and the unchanged disk hash also passed. Native acceptance
remains pending.

### Standard desktop return and health scope (2026-12-19)

Release `5289d0ee31fe50f2` passed the attended trial. The operator
confirmed paging, both documents and reopening Files. The report
verified two launches and exits, 410 console bytes, 9,151 desktop
bytes and readiness in 40 us over two polls. No busy sample, terminal
reset, remaining mount or ATA write was recorded. Evidence is in the
release's local browse-return archive.

On device/macbookair6-2/ssd-read, generalize the read-only AHCI data
path and remove selected-file dependencies from normal browsing.
Add read-only SMART and read timing diagnostics. Keep device identity,
GPT, filesystem and shutdown safeguards and the older capture profiles.
Scope includes AHCI, ext4 lazy mount, boot, monitor and evidence tools.
Checked main 2b3ce19ba and open device work including #671 and #669.
Pins remain Apps d184b64, UI 4c05fc0 and ports a38f4d5.

### Standard desktop with read-only SMART and live read statistics (v18)

Use the same standalone stage command with the matched Air6,2 and its
approved SanDisk workspace.

```sh
make -j3 build/kernel/srvros.elf build/air62-ssd-image/initramfs.tar
python3 -B tools/hardware_boot.py stage --air62-desktop-volume 554B-27A0 --air62-ssd-first
```

The v18 command line adds `srvros.ssd-health=read`. The read window is
bound to the verified GPT view. Each DMA must fit one filesystem block
and exclude trailing partition padding. The clean ext4 identity, block
geometry, descriptor checks, root inode, public access and confined
link rules remain required. The new path publishes just the root and
loads files on demand. The six file fixtures, their extent locations
and the five additional content probes are no longer prerequisites.
Older profiles keep their original file proofs. The controller,
board, drive model and Ubuntu disk layout remain specific to this unit.

When IDENTIFY confirms SMART support and enablement, the driver issues
only RETURN STATUS and READ DATA before GPT discovery. It verifies the
returned signature, DMA length, page checksum and attribute IDs. No
enable command, diagnostic self-test, data-out transfer or cache flush
is permitted on this path. Unsupported, disabled and unknown are
distinct from a passing status. A threshold warning concerns the drive
even if the read and shutdown tests pass.

At Console, `ssd health` displays the cached boot status and raw,
normalized and worst values, plus the matched drive's temperature,
power-on hours and power cycles when available. Other vendor fields
stay raw. Live read timing covers successful host transfers including
controller waits and service time. It excludes desktop idle time, cache
hits and startup inspection. The return checker derives mean latency
and MiB/s over those transfers. Treat this as a workload observation,
not a peak throughput benchmark. No health commands run at shutdown.

For the attended trial follow the v17 reopen checklist and run
`ssd health` on both Console visits. Use `cat /ssd/etc/os-release`
on the first visit. On the second, run `reboot` after reading the
summary. Keep AC and USB connected. Photograph a warning or stall.
The receipt must include two successful exits for this trial, positive
desktop and Console reads, the health snapshot, consistent command
counts, and the same final DMA, baseline, readiness and retirement
proof as before. The boot SMART snapshot may differ slightly from the
cached Ubuntu readings. Use the following options on the reference
and check commands, adding `--standard` on check only.

```sh
--partition --ext4 --browse --general --desktop --health
```

The preflight passed 408 boot and SSD tests. Host tests exercised both
mount paths, command bounds, SMART disabled and unsupported states,
threshold warning, bad signature, checksum and short transfer, final
read correlation and terminal recovery refusals. The disposable QEMU
desktop test confirmed two opens and exits, paging, a linked document
and an unchanged ext4 image. These checks do not establish the physical
SMART result or exercise a real controller timeout.

### Health return and integration scope (2026-12-19)

On the physical Air6,2, release `b5b7837a005abed3` passed the return
checker. SMART status was OK with 13 attributes, 53 °C, 3,724 hours
and 25,954 power cycles. Two desktop opens and exits completed. The
1,198 live reads transferred 720,384 bytes with no errors. Readiness
took 39 us and two polls, with no terminal reset or ATA writes. The
matching report is archived under the release's browse-return directory.
This is evidence for the read-only profile only.

Consolidate the matched Files and read-only OS changes against Apps
eb854b4 and OS 81de83248. Resolve shared build, boot and deskd overlap
while preserving other device profiles and the current ports/UI pins.
After integration, develop and exercise AHCI writes solely in disposable
QEMU storage. Keep native SSD access read-only and preserve the installed
payload and recovery path. Checked open device work including #673,
#672, #671 and #669.

### Read-only integration checks

Merged Apps #41 (c831f78, tree identical to tested 22a52b5) with UI
4c05fc0, ports d1868d1 and OS baseline 81de83248. The paired build
passed 426 boot and SSD tests, storage, both desktop ext4 mounts, EFI
FAT32, Files, file service, deskfs and metadata restore checks. The
disposable QEMU volume retained its hash across both normal desktop
exits and the linked-document test. The physical result above is for
the earlier installed release. This integration did not replace it.

### Air6,2 persistent Home scope

On device/macbookair6-2/persistent-home from 300e05a0e, pair Apps c831f78,
UI 4c05fc0 and ports d1868d1. Add a workspace-backed Home, explicit
temporary recovery desktop and optional read-only SSD browsing. Scope
includes staging, the monitor, deskd and preference lifecycle tests.
Preserve v18, all hardware admission checks and shutdown ownership.
No Wi-Fi, sleep, SSD write or sibling profile changes.

### Persistent Home desktop and first physical acceptance

The v19 attended profile and v20 daily profile share the same 36 MiB
RAM image, app bundles, screenshot worker, image worker and wallpaper
assets. The earlier v18 SSD-first session retains its own image and
admission rules. Select one standalone recipe on the matching host.

```sh
make -j3 build/kernel/srvros.elf build/air62-home-image/initramfs.tar
tools/host-env.sh python3 -B tools/air62_home_smoke.py
python3 -B tools/hardware_boot.py stage --air62-home-volume 554B-27A0 --air62-home-trial
```

Omit the final trial flag for the same v20 image as the regular desktop. Never combine
these recipes with a capture, automatic SSD test or a different Home
profile. The [attended checklist](../../tools/air62-home.txt) opens
in Text on the first successful v19 launch. The daily session opens
at the desktop. Use the dock to open Files at Home.

The kernel checks the board and exact command line, then pins the
matched, marked exFAT workspace mounted at boot. Home is
`/work/srvros-work`. Use Documents for user files. Existing diagnostic
logs stay in place. The desktop applies the saved desktop.conf, including
cursor, pointer behavior, clock, appearance and wallpaper preferences.
The default input configuration applies when no file exists. Ignore
saved display dimensions from another panel. Brightness, keyboard
illumination and audio remain live controls with their existing bounds.

**Return to console** waits for preference completion. A failed save
keeps the session available. Correct the problem and retry from the
SrvrOS menu. Retry preserves the original file version check. Invalid
or externally changed files cannot be overwritten by retry. Explicitly
exiting without saving settings abandons unsaved edits. Keep the USB
attached until unmount succeeds. The monitor synchronizes after desktop
exit and before releasing the volume for power transitions.

- `desktop` reopens the workspace session. If the boot volume was
  unavailable, do not substitute another USB. Use `desktop ram` for a
  temporary desktop before SSD admission or return to Ubuntu. The RAM
  system image is read-only and changes in memory are temporary.
- `desktop ssd` requests read-only admission. No AHCI probe is needed
  to start Home. The monitor checks report space and flushes the USB
  before attempting the same v18 hardware, SMART and ext4 checks.
  A missing report destination leaves AHCI untouched. Once started,
  a rejected probe still stops the trial. Do not retry an uncertain
  controller. A successful mount is available through Internal SSD in
  Files and stays mounted across desktop exits. `ssd health` reports
  the snapshot and live read statistics.
- `reboot` follows the existing open-file checks, unmount, controller
  retirement and report path when SSD access was requested. The USB
  must flush and unmount successfully. No SSD report is expected for a
  Home-only boot. Ubuntu remains the normal boot target.

Collect the v19 launch reference with the same flags as v18. Use
`--home trial` in addition to `--standard --health` and all prior
shutdown evidence flags at check time. For v20 use `--home daily`.
Keep each launch's evidence separate and use the new numbered report
when repeating a release. Compare the saved document, screenshot and
settings after boot A with the same workspace on boot B. Check the
values in Settings before making edits. Require two successful SSD
desktop launches per checklist, clean retirement, zero ATA writes,
USB unmount and unchanged Ubuntu recovery. Neither VM rehearsal nor
an ordinary CLOSED report counts as physical acceptance.

Local preflight on the matched pins passed 442 boot and SSD tests,
43 workspace inspection tests, file services, storage, settings,
preferences, image and capture tests. Three Q35 processes exercised
the actual Home image through the ordinary VM monitor. The first saved
Graphite, a triangle cursor and a screenshot. The second applied both
preferences and opened the checklist. The third refused exit on damaged
settings, preserved the damaged bytes on explicit discard, refused USB
Home after unmount and exited a temporary desktop. The physical results follow.

### Regular Air6,2 desktop with persistent Home (v20)

The attended v19 release `6b67658eac9be055` passed both boots. Boot A
saved preferences, Documents/Home-test.txt and a 1440×900 screenshot.
The operator reopened Home and skipped the optional SSD steps on A.
On B the operator confirmed restoration before editing. All three files
matched byte for byte. Two SSD desktop sessions exited normally, with
410 console bytes, 9,151 desktop bytes, 1,198 reads without errors,
SMART OK, no replay, zero ATA writes and successful controller retirement.
Ubuntu returned with the one-shot cleared and recovery intact.

The regular staging command now selects daily Home. The scope is the
Air6,2 profile selector, its tests and the Q35 Home rehearsal on the
existing app, widget and port pins. The Home image retains the stereo sample
and omits the two-minute battery workload fixture. This lets the EFI
partition hold two Home releases and the pinned recovery while keeping
the installer’s 32 MiB reserve. The kernel, AHCI driver and recovery
policy are unchanged.

```sh
make -j3 build/kernel/srvros.elf build/air62-home-image/initramfs.tar
python3 -B tools/hardware_boot.py stage --air62-desktop-volume 554B-27A0
```

Daily Home starts without the trial checklist. For the first physical
v20 run, capture the instructions before reboot. Check that the desktop
opens directly, review the saved preferences, document and screenshot,
then follow steps 4 and 5 of the [Home checklist](../../tools/air62-home.txt).
Use the daily receipt check above. Physical v20 acceptance is pending.
The earlier v18 SSD-first image remains available with
`--air62-desktop-volume 554B-27A0 --air62-ssd-first` and its own build target.

### Daily Home result and desktop diagnostics scope

The operator confirmed direct startup, restored settings and files on
`f617c6526f481ead` using the saved checklist. The verified v20 receipt
recorded two launches and exits, 1,198 reads, no errors, no replay,
zero ATA writes, SMART OK and clean retirement. Only the new report
and workspace metadata changed. Ubuntu and recovery were verified.

Based on merged #679 (4ec9163fe), add an Air6,2 Home menu action,
a System diagnostics window in SrvrApps and disposable Q35 tests.
Keep the UI and ports pins, storage admission and shutdown policy.
Collect observations separately from measured events. No headphone
routing, fan control, charging policy, sleep or internal writes.

### Milestone 3 — attended offline qualification

Use the regular v20 staging command with SrvrApps 5f574c7, SrvrUI
4c05fc0 and SrvrPorts d1868d1. The new **SrvrOS → Desktop Diagnostics**
item opens a dedicated System window in USB Home only. It does not
start storage or change startup policy. Capture the [trial steps](../../tools/air62-diagnostics.txt)
before reboot. Run the checklist after requesting read-only SSD access.
Keep headphones off the ears during the optional jack check. No native
SSD mutation is part of the test. Use disposable media in the host
ext4 tests for attempted writes, renames and deletions.

The two-axis field reports delivered scroll event counts by sign. Manual
observations cover pointer behavior, display and keyboard lighting,
redraw, AC and battery, idle sensors, speaker and jack behavior, and
document handling. A full AC cycle requires fresh AC, battery and AC in
order. Save creates a new USB report, verifies the temporary file after
two writes, then renames, syncs and verifies the destination. An uncertain
write can leave a temporary file. Preserve it for diagnosis. Reports are
snapshots, and closing the window does not save automatically.

Run the regular Home smoke plus the following checks from the OS tree.

```sh
tools/host-env.sh python3 -B tools/air62_home_smoke.py --diagnostics
PYTHONPATH=tools python3 -B -m unittest test_air62_diagnostics
python3 -B tools/air62_diagnostics.py /path/to/Air62-PID-TICKS.txt
```

Compare new reports with the prelaunch inventory. Run the normal v20
SSD verifier with all retirement checks before calling
`air62_diagnostics.summarize`. Review missing samples, skipped checks,
the new document and any other changes. A successful storage receipt
alone does not qualify hardware. Repeat shutdown on a separate boot
with its own receipt and verify previous files remain intact. Record
keyboard light shutdown and USB unmount from observation. Headphone
output still requires the separate listening profile.

Local validation with these pins passed 445 diagnostics, boot and SSD
tests plus pointer, preferences, capture-independent file operations,
storage leases, ext4 write refusal, EFI, Settings, System, SMC, thermal,
battery view, audio service and HDA tests. Q35 opened the menu item,
rendered normal and tiled windows, saved two distinct reports and closed
with the desktop. The separate Home exercise passed save and restore,
malformed preferences and RAM recovery. Physical qualification is pending.

### Milestone 3 return and Air6,2 presentation scope

The operator reported visible tearing and otherwise normal operation on
7bcc3927bf50a6da. The storage verifier confirmed two launches and exits,
1,198 reads, no errors, no replay, no writes and clean controller retirement.
No Diagnostics snapshot was present. M3.txt was in Home with contents M3,
so the guided observations and exact document edit remain unverified.

Integrate main ed685b4dd (#682) with Apps 5f574c7, UI 4c05fc0 and Ports
d1868d1. Keep both Home test recipes. Start with a separate Air6,2
read-only scanout observer. Do not change Air6,1 PCI, firmware, backing
or scanout admission. No new GPU writes, GGTT mappings, forcewake,
page flips, SSD writes or recovery policy changes.

### Air6,2 inherited display trial (v21)

Stage with `python3 -B tools/hardware_boot.py stage --air62-desktop-volume UUID --air62-scanout`
using the workspace volume ID. Omitting the flag keeps daily v20.
Before Home starts, the trial checks the board, bound panel provider, GPU,
power state and firmware framebuffer. It takes three read-only samples of
eDP timing, pipe A, primary plane and frame counter about 100 ms apart.
The five temporary register pages must retire before saving the report.
Uncertain cleanup or a failed save stops the trial. A refused observation
can still produce a partial report. Missing workspace or a filename
collision skips observation. No SSD attachment is needed.

Decode `srvros-work/air62-scanout-RELEASE.log` with
`python3 -B tools/air62_scanout.py REPORT RELEASE`. Review the raw layout,
timing, live surface and frame progression. These samples cannot establish
ownership of a spare buffer or demonstrate tear-free presentation.
Keep the existing renderer until backing, synchronization and restoration
have been qualified separately on this board.

Run `make test-air62-scanout` for simulated register access, refusal,
retirement and report decoding. Both machines' Q35 Home tests passed
settings persistence, damaged settings and RAM recovery. The separate
Diagnostics run passed menu, resize, independent reports and exit.
Physical display qualification is pending.

### Air6,2 display return and backing scope

Release 4452684119e509d6 on 01da675b6 returned with persistent Home and
dragging working, visible tearing, unchanged user files and no SSD receipt.
Three observations showed the same pipe A layout at 1440 × 900 with a
6144-byte pitch, plane control 0xd8004400 and offset zero. The counter
advanced 12 frames in 200019 µs. All five register mappings retired.

Next scope on main ed685b4dd with Apps 5f574c7, UI 4c05fc0 and Ports
d1868d1 is opt-in Air6,2 backing inspection before Home. Compare the
inherited tiled span, fences, GGTT space and free host RAM. Do not change
Air6,1 admission, bind pages, write GPU registers or change SSD policy.

### Air6,2 backing trial (v22)

Stage with `python3 -B tools/hardware_boot.py stage --air62-desktop-volume UUID --air62-backing`.
The selector requires regular USB Home with optional read-only SSD.
v20 daily and v21 scanout keep their existing behavior. The probe runs
before Home, saves automatically and does not require SSD attachment.
Keep AC and USB attached. Check Home, then return to Console and run
`reboot`. Photograph refusals or display corruption.

The v21 measurements imply 1350 visible pages and 1356 pages through the
last X tile row (6144 × 904). Require the Air6,2 pipe state and matching
host/GPU memory configuration before sampling graphics translation entries.
Compare all 524288 words twice with a two-second limit per pass, check
all 32 fence pairs, CPU tiling and the complete padded front buffer.
Use one additional read-only register window. No page table entry is
followed. Uncertain mapping cleanup stops the session.

Decode with `python3 -B tools/air62_scanout.py --require-backing REPORT RELEASE`.
A candidate requires two empty 8 MiB GGTT ranges at 0x14000000 and
0x14800000, one aligned 16 MiB span of usable free RAM below graphics
reservations and no present GGTT references to either half. The offsets
are hypotheses tested for vacancy. This neither reserves memory nor
establishes DMA reachability, cache behavior or a safe page flip. Repeat
all checks under ownership before any future binding. Physical results
are pending. Use `make test-air62-scanout` for the host fixtures.

### Air6,2 backing return and GGTT scope

Release fc0a1cd319c5c9d0 on 869b2d399 returned to Ubuntu. All 1356
padded front pages were contiguous in reserved graphics memory starting
at 0x8da00000. Both full table passes agreed. A free host RAM span was
observed at 0x01000000. Both proposed GGTT ranges had 2048 nonzero
entries each. Keep the occupied refusal. No ownership was acquired.
Home files were unchanged and no SSD session was requested.

On main ed685b4dd with Apps 5f574c7, UI 4c05fc0 and Ports d1868d1,
extend only the Air6,2 opt-in survey and its host tools. Classify entries
and search the already compared snapshot after register retirement.
No new device accesses, mapping changes, flips or storage policy changes.

### Air6,2 GGTT survey (v23)

Stage with `python3 -B tools/hardware_boot.py stage --air62-desktop-volume UUID --air62-ggtt`.
The v22 read-only backing checks run unchanged, including the two complete
GGTT passes. After register mappings and the display lease retire, analyze
the private copy. Missing or inconsistent passes cannot yield alternatives.
The report saves before Home. Leave AC and USB attached, verify Home,
return to Console and run `reboot`. No SSD command is needed.

Decode with `python3 -B tools/air62_scanout.py --require-ggtt REPORT RELEASE`.
The six disjoint regions cover the CPU aperture, the managed area on either
side of the original two slots, those slots separately and the upper GiB.
Counts distinguish zero, nonzero invalid, front aliases, other stolen pages
and other present mappings. Equality counts compare nonzero words against
the region's first entry, table tail, first original slot and page zero.
Repeated and linear counts cover adjacent pairs within each region.
Even a uniform mapping to the first page remains occupied.

The decoder cross-checks every fully empty 8 MiB slot with all maximal
zero runs of at least 1356 pages. Intervals are half-open GGTT page indices.
Alternative offsets are in bytes and restricted to whole aligned slots
between 256 MiB and 1 GiB, excluding the original two. Smaller openings
remain visible for review. The occupied result can coexist with a complete
survey. No observation establishes ownership or permission to write.
Host coverage includes fragmented tables, cache and high address bits,
repeated aliases, invalid entries, boundary exclusions, inconsistent
snapshots and retirement failures. Native survey results are pending.

### GGTT survey return and mapping rehearsal scope

Release 2f7dea6043fe353f on 8f46c2856 found no empty GGTT entries.
Both proposed windows and every entry above the 256 MiB aperture
matched 0x8da00001. The aperture included 1267 external pages.
Both full passes agreed and user files were unchanged. Occupied entries
remain unavailable to the regular renderer.

On main ed685b4dd with Apps 5f574c7, UI 4c05fc0 and Ports d1868d1,
adapt the cooperative Haswell v15 one-slot rehearsal only. Require a
dedicated build, board-specific validation, private pinned memory and
verified restoration. No page flips, no changes to daily admission, SSD
write policy or recovery. Firmware and engine state remain unqualified
on this unit until observed under the new guards.

### Air6,2 off-screen mapping rehearsal (v24)

Build `make build/air62-rehearse/srvros.elf build/air62-home-image/initramfs.tar`
and stage with `python3 -B tools/hardware_boot.py stage --air62-desktop-volume UUID --air62-map`.
Only the dedicated kernel accepts the exact recipe. Run on AC with
the workspace attached, no external display and no other graphics client.
Ubuntu remains the default. Keep the independent recovery release.

Before launching init, block the ordinary graphics client and take the
display lease. Require the v23 checks plus a full journal matching the
reserved 32 MiB prefix, one reserved external run and uniform page-zero
aliases elsewhere. Require the PCI firmware pointer to identify a single
covering ACPI NVS descriptor, matching idle Intel mailbox observations,
stable cache configuration, a sole kernel root and the exact display
route. The command buffer must be unique. Pin 1356 private pages plus
128 guard pages below 2 GiB, outside all present mappings. Check the
direct alias, initialize and flush the allocation. Recheck the complete
table before any wake request.

This is a cooperative boot experiment. It assumes no hidden firmware or
DMA client. The shared Haswell wake and idle blitter checks can refuse
before binding. A successful run disables the idle blitter until reset,
temporarily replaces 1356 entries at 320 MiB, verifies each store,
invalidates and reads back, restores in reverse and repeats verification.
The primary plane stays read-only. Full table, guards, firmware and
wake release are checked after the transaction. No published pages
are freed before reset. A posting read cannot prove TLB retirement.

Safe refusals save diagnostics and continue to Home. An uncertain
transition requires a full power cycle without retry. Photograph a
halt and leave USB attached. When Home starts, check settings, return
to Console and run `reboot`. Use `python3 -B tools/air62_map.py REPORT RELEASE`.
The nested v3 survey describes the initial read-only observation only.
Require a restored receipt and a clean workspace comparison. Neither
a safe refusal nor a simulated restore qualifies physical page flips.

The Air6,1 wake, park, rehearsal, flip and motion regressions, the
Air6,2 simulated mapping and scanout tests, and the regular USB Home VM
passed. Mapping faults exercise retained pins and fail-stop behavior.
Physical qualification remains pending.

### Air6,2 first mapping return and retry scope

Release 6e8916e4593b5241 on 6c9958dca refused at layout, before GPU
wake, park or any mapping store. The 1267-entry external interval began
at 0x7fcbe000. A linear run would end at 0x801b1000 (exclusive).
The old lower-bound rejection preceded the whole-table and reservation
checks. The USB inventory and Ubuntu recovery verified on return.

Retry scope on main ed685b4dd with Apps 5f574c7, UI 4c05fc0 and Ports
d1868d1 is confined to Air6,2 external interval validation, receipt and
tests. Prove reservation and separation from the complete guarded DMA
allocation. Keep the dedicated image, no plane writes and no flips.

The retry accepts a run starting below 2 GiB only when it extends
past that boundary. It reconstructs all 524288 entries and requires a
terminated linear run of 2–4096 present-only pages below the GGTT table.
Every external frame must remain reserved before allocation, after
pinning, before wake and after cleanup. Exclude the firmware OpRegion
and the entire private allocation including 128 guard pages. An uncertain
restore or failed final reservation check requires a power cycle.

Use `python3 -B tools/air62_map.py --require-v2 REPORT RELEASE` for this
retry. A restored receipt must show four reservation checks, 1356 binds
and restores, zero plane writes and zero flips. The v1 reader remains
available for earlier captures. The simulated boundary crossing and
refusal tests passed. Physical mapping remains unqualified.

### Air6,2 single identical-frame round trip

Release f6a74e564acc6a01 on 12250cd0a passed physical mapping. All four
reservation checks passed, all 1356 entries restored, no plane writes.
USB contents and Ubuntu recovery verified. No SSD receipt was produced.

Scope on ed685b4dd with the same pins above is a separate Air6,2 pre-Home
image, shared Haswell bounded flip helper, profile staging and receipt
tests. Copy and verify the visible frame, switch once, restore and prove
the original live before unbinding. No desktop presenter or SSD changes.

Build `build/air62-flip/srvros.elf` and the regular Home image. Use
`tools/hardware_boot.py stage --air62-desktop-volume UUID --air62-flip`
for v25. Only that kernel accepts the flip selector. The v24 rehearsal
retains its no-plane-write contract. Run `make test-air62-flip` and
verify both boot paths against the exact release.

This attended trial retains the cooperative ownership assumptions above.
The fenced aperture supplies the 1440 × 900 visible pixels at 6144-byte
pitch. Pack 512-byte × 8-row X tiles, zero the padding through line 904
and verify pixels, padding and guards after flush, before wake and after
cleanup. Keep the boot aperture and the original GGTT entries unchanged.
Only the dedicated alias of primary A permits a surface store. Require
one counter increment and matching live surface within four frames each
way. Hold 0x14000000 for 60 frames and the inherited surface at zero for
three frames before reverse restore. A broken clock, changed route or
ambiguous latch after park stops with the pin retained. Never attempt a
blind recovery store. The two-second wake budget is specific to v25.

Watch the message before Home for any blanking, shifted pixels or flashes.
Check settings and open Documents/M3.txt without editing. Use Console
`reboot`. Photograph a halt or a 60-second stall, then power off fully.
Keep AC and the workspace attached. On return run
`python3 -B tools/air62_map.py --flip REPORT RELEASE` and compare Home
and recovery. Require a restored stage, no review flags, three pixel
comparisons, two confirmed latches and full mapping cleanup. A receipt
cannot establish visual quality. Desktop presentation remains unchanged.

Local validation with the pins above passed 464 host checks, the Air6,1
wake, park, rehearsal, flip and motion suites, and USB Home save, restore,
daily and RAM recovery. The first damaged-settings VM stopped at the
Limine countdown. A fresh full Home run passed. Physical flip pending.

### Air6,2 bounded continuous motion scope

Release df09e195c79e1d47 (68de778eb) completed both switches in one
frame each. Live addresses were 0x14000000 and zero, all 1356 entries
restored. Home inventory and Ubuntu recovery verified. No SSD receipt.
The operator reported stability with remaining ordinary desktop tearing.

On ed685b4dd with Apps 5f574c7, UI 4c05fc0 and Ports d1868d1, add a
separate attended Air6,2 pre-Home motion image, reuse the shared Haswell
latch and reverse-restore code, and extend staging, receipts and tests.
No normal desktop rendering or storage driver changes.

Build `build/air62-motion/srvros.elf` plus the normal Home image and use
`tools/hardware_boot.py stage --air62-desktop-volume UUID --air62-motion`
(v26). The regular, mapping and single-flip kernels omit this selector.
Use `make test-air62-motion` and both exact-stage boot paths.

The dedicated image retains three guarded DMA runs 8 MiB apart. The
third holds the original pixel reference and is never published. Bind
1356 entries per X-tiled buffer at 0x14000000 and 0x14800000, retaining
128 guards per run. Alternate for 180 frames. After verifying the live
surface, redraw and flush only the affected cache lines of the inactive
buffer, including its old bar position two frames ago. Require one flip
count increment, matching live surface and frame advance within four
refreshes for every switch. Keep the original surface live for three
refreshes before restoring all 2712 entries in reverse. The bounded
forcewake budget is eight seconds. A failed post-park transition
requires a full power cycle. Keep the workspace attached.

Watch the white-edged orange bar traverse the teal screen right, left
and right in about three seconds. Note tearing, pauses, trails, flashes
or corruption. The original image should return before Home. Verify
settings and Documents/M3.txt, then use Console reboot. Photograph a
halt or 60-second stall and power off fully.

Use `python3 -B tools/air62_map.py --motion REPORT RELEASE`. Each of 181
trace entries records the starting frame, confirmed counter, latch delay
and live GGTT page in 8, 8, 1 and 5 hex digits. A safe refusal or missed
cadence requires review. Confirm the visual result separately. This test
does not enable continuous presentation in the regular desktop.

Local validation passed 469 host tests, Air6,1 wake, park, rehearsal,
flip and motion regressions, archived v24/v25 report replay and the
USB Home persistence and recovery VM. The simulated controller completed
181 on-time latches and detected a separately injected late latch.
Physical motion and visual quality remain unqualified.

### Air6,2 compositor trial scope

Release c7dc88a78f91af89 (eab52de4f) passed physical motion. The
operator saw a smooth bar. All 181 switches latched on the next refresh,
zero missed refreshes, 2712 entries restored, Home and recovery verified.
No SSD receipt. On ed685b4dd with the same pins, integrate a bounded
interactive USB Home compositor session through the owned presentation
broker before normal startup. Scope covers deskd, the dedicated Air6,2
image, shared Haswell hooks, staging and verification. No SSD changes.

Build `build/air62-present/srvros.elf` and the Air6,2 Home image. Stage
with `tools/hardware_boot.py stage --air62-desktop-volume UUID --air62-present`
(v27). Only the dedicated kernel accepts that selector. The display
owner pins an exclusive lease and registers the existing presentation
broker. Only its kernel-root callbacks can touch the display while
the scoped desktop process tree is present. CPU staging is private
to the broker. Never publish its physical pages. Require the sole
kernel root before registration and again before retiring the backend.

The original timed v27 trial opened Files and requested normal exit
after 30 seconds. For current v5 receipts use the sustained procedure below. Drag Files, scroll and move the cursor. Avoid edits.
The two private X-tiled surfaces each track their outstanding damage.
Copy and flush changed tiles into the inactive surface. Service input
only at stable boundaries, recheck both PTE vectors, and require the
live address and counter before reuse. The original client had a 55-second budget
checked on hardware access and handback. Setup and retirement share
the prior eight-second limit. No automatic recovery store on an
uncertain latch. A failed retirement keeps the display excluded.

Require the original surface live for three frames, 2712 restored
entries, unchanged guards and reference pixels, intact private tile
digests, retired processes and mappings, and a synced workspace.
Regular Home starts afterward using the previous renderer and the
usual optional read-only SSD path. Check settings and Documents/M3.txt,
then Console reboot. Photograph a halt or 60-second stall and power off
fully. Leave AC and USB attached.

Check `tools/air62_map.py --present REPORT RELEASE` on return. A gap
between desktop frames includes idle time. Check late latches separately
and pair timing with operator observations. Use `make test-air62-present`
for simulated hardware with the real broker and
`tools/host-env.sh python3 -B tools/air62_home_smoke.py --present`
for a timed 1440 × 900 VirtIO desktop on disposable USB storage.

Local validation passed 473 host checks, shared Air6,1 and presentation
regressions, replay of the v26 physical receipt, the timed VirtIO session
(15 frames, Files opened and reaped, preferences saved), and normal
USB Home save, restore, malformed settings and RAM recovery. Physical
compositor timing and visual quality remain pending.

### First synchronized desktop return and pointer latency scope

Release 655e279bf26d6e4b passed the physical handback. The operator saw
tear-free motion with several frames of apparent pointer lag and exited
after 18.543 seconds. All 734 desktop flips and the restoration latched
on the next refresh after arm. All 2712 entries were restored, with three
reference comparisons and unchanged Home contents. The reopened desktop
used the ordinary renderer and showed tearing as expected. The 16237 us
peak packing time includes startup. No pointer timing was captured.

Next work is confined to the dedicated Air6,2 presentation build, input
timing, damage packing and associated receipt and tests on the existing
dependency pins. Retain both service windows, all lease and restoration
checks, persistent USB Home, SSD write exclusion and the ordinary fallback.

### Pointer timing trial

The timed USB Home selector missed the paced desktop path. After blocking
for a confirmed latch, a painted iteration also called srv_sleep_ticks(1).
Use the existing present-or-input policy for this fenced selector. Poll
immediately after presentation and wait on input when idle. Leave the
trackpad curve, damage packing and GPU ownership sequence unchanged to
isolate the scheduling change. The ordinary second desktop still uses
the previous renderer.

Use tools/air62_map.py --present --require-latency for this release.
The v2 receipt pairs the latest dequeued trackpad motion with the next
submission, split by primary button state. Counts are frames, not input
reports. Queue, scan to submit, pack, other pre-arm work and arm to latch
are microsecond sums. The decoder reports means, newest-event peak, count
above 33333 us and mean age of the oldest coalesced event. Wheel reports
are excluded. Scans over 250 ms before submission are counted separately.
This association cannot prove visible cursor motion at a clipped edge or
measure USB arrival, panel response or full touch-to-photon latency.

Exercise free motion and Files dragging in the first 30 seconds. Let the
lease close automatically and verify saved settings and Documents/M3.txt
in the reopened Home, then use Console reboot. No internal drive exercise
required. Physical improvement and tear-free behavior remain unconfirmed.

Checked with Apps 5f574c75, widgets 4c05fc09 and Ports d1868d11.
Passed pointer and display host suites, 474 Python regressions including
fault injection, byte-identical decoding of the previous receipt, and
VirtIO timed presentation with the wait policy asserted. Disposable USB
Home save, restore, daily startup and malformed-settings fallback passed.

### Pointer timing return, December 21

Release 00960d221afa1aff (bdcb94989) returned to Ubuntu. The operator
reported cursor delay in both otherwise working sessions. Display recovery
passed. Pointer latency remains open. The first session ran 30.452 s with
1188 frames and 2376 checkpoints. All 1189 flips including restoration
latched on the next refresh after arm. All 2712 entries were restored and
three reference comparisons passed. Home files were unchanged. Only USB
metadata and the new scanout receipt changed. No SSD receipt was produced.

| Motion | Samples | Queue mean | Compose | Pack | Checks | Arm to latch | Latest to latch mean / max |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Free | 485 | 0.23 | 0.09 | 0.11 | 2.33 | 13.49 | 16.25 / 16.63 |
| Primary held | 590 | 2.46 | 2.02 | 5.27 | 2.41 | 6.58 | 18.74 / 25.71 |

Times in ms. Zero unmatched samples. Oldest held motion averaged 24.39 ms.
Only the first desktop was instrumented. The ordinary --air62-home path
still sleeps a tick after paint. Both load saved speed 4 with acceleration.

Air6,1 commit 5e116a335 added the two stable checkpoints already used here.
Air7,2 desk_pause in intel_bdw_desktop.inc additionally calls its service
checkpoint during the flip wait and rechecks ownership. Haswell excludes
a scheduler yield there. A completed USB transfer could wait before enqueue
and delay posting the next request. This remains a hypothesis. Compare
passive xHCI completion observation, dispatch and rearm with both desktop
loops, following the bounded observation in pro112_ring.inc. Preserve the
Air's own endpoint identity, FIFO order and all display and storage gates.
Do not import the Pro device match or introduce an in-flight scheduler yield.

### Continuous input service scope

On bdcb94989 with the same pins and the recorded return, adapt bounded
FIFO trackpad service in the dedicated presentation build. Touch the
private xHCI ring helper, display wait and checks, motion scan, direct
Home upload checkpoints, monitor launch, desktop pacing and trial tests.
Use the observed 05ac:0291 revision 0171 on root port 5, Type 3 DCI 7,
and 0a5c:4500 three-port hub on root port 3. Both match Ubuntu sysfs.
Preserve the original renderer after handback, the normal USB worker,
all ownership guards, acceleration, Home and internal disk policy.

### Continuous input service trial

The presentation-only kernel checks the xHCI event head at mouse scans
and upload chunks in both desktop sessions. During the first desktop's
live non-restoring flip, it also checks every fifth 100 us poll for at
most 32 probes. Wake, mapping, plane and counter checks still run on
each iteration. The callback does not yield or switch address spaces,
and the two stable scheduler service windows remain. Stop service before
restoration, including on abnormal client exit. Ordinary Home reopens
after handback with the original framebuffer. Its trial selector polls
again after painting and uses GUI input waits when quiet. The normal
USB worker remains responsible for idle service.

Each probe accepts one matching Type 3 completion at the head, optionally
preceded by one completed quiet internal hub status. The hub predicate
is shared with Pro11,2 using each machine's own port. Keep ring order and
use the normal acknowledgement, dispatch and rearm routines. Reject
changed ports, unknown or failed transfers, stale addresses and ownership
conflicts. No runtime SSD, acceleration or settings policy changes.

Decode the first session with tools/air62_map.py --present --require-service.
The v3 receipt retains v2 pointer timings and adds USB probe counts, reports
served during waits, total served, hub pairs, rearms and maximum service
time. Require evidence of service during a wait and matching rearms for a
clean review. The second session prints air62-input counters on console
exit. Its direct framebuffer has no confirmed latch timing. Compare free
motion and dragging separately in each session. A clean return does not
by itself establish responsiveness.

With Apps 5f574c75, widgets 4c05fc09 and Ports d1868d11, both ring
fixtures passed including the Air Type 3 path and Pro Type 2 regression.
Pointer, presentation, mapping, flip, motion and refusal fixtures passed,
as did 481 Python tests and byte-identical v1 and v2 receipt replay.
QEMU covered the timed desktop and supervised reopen on VirtIO, a separate
unfenced motion/save/exit run, USB Home persistence and RAM fallback.
The physical USB path and perceived latency remain to be verified.

### Continuous input return and endpoint correction scope

Release cf8e623668e1ef8d on fcd1b94c0 returned to Ubuntu. Keep REVIEW.
The operator found the second session slightly faster with perceptible
delay remaining. First Home confirmed 1185 next-refresh latches including
restoration, 2712 entries restored and three reference comparisons.
Latest enqueue through latch averaged 16.35 ms free and 17.68 ms held.
The 21844 wait probes, 2755 scans and 18716 uploads served zero reports.
The second exit photo shows 7100 scans, 26770 uploads, zero served,
status 43 (Console), supervisor status 0 and a flushed workspace. Neither
session reported controller ownership conflicts. Home contents unchanged.
No SSD receipt. Ubuntu default and recovery verified.

The private Air6,2 predicate expected DCI 3 on the keyboard. Ten earlier
native keyboard rows on port 5 show DCI 5. The 84-byte 0291 configuration
matches live sysfs exactly. Interface 0 is generic HID, interface 1 is
keyboard and interface 2 is the trackpad. Scope the retry to correcting
the private match and replaying real configuration parsing in the ring
fixture, keeping the integration pins and all other gates unchanged.

Corrected only the keyboard DCI equality from 3 to 5 in the trial kernel.
The host fixture now selects both endpoints via the production parsers
from apple-05ac-0291-config.bin and explicitly refuses DCI 3. Air6,2 and
Pro11,2 ring checks and all six presentation tests passed. Retry the
same movement sequence and capture the second console counters. Native
service and subjective responsiveness still require confirmation.

### Corrected endpoint physical return

Release 3ef0537b99aabdd8 (847c151af) passed the bounded synchronized Home
trial. The operator described the first session as basically perfect.
All 913 switches including handback latched on the next refresh after
arm. The 912 desktop frames included 910 partial updates. All 2712 entries
were restored and three reference comparisons passed. The fast path
served and rearmed 1509 transfers, 1278 during display waits, with 933
hub pairs and a 16 us maximum. Newest enqueue to latch averaged 19.99 ms
free and 19.96 ms held. Earlier USB processing moves the start of that
measurement, so it cannot quantify a change in touch-to-panel delay.

The reopened direct desktop still lagged during free movement and felt
more responsive while dragging. The exit photo shows 8307 scans, 38905
uploads, 467 served and rearmed, 412 pairs, zero blocked and 16 us maximum.
Console exit, supervisor status 0 and workspace flush were visible. The
archived USB inventory changed only in metadata and the scanout report.
Ubuntu and recovery verified. No SSD receipt or new SSD qualification.

Keep the second session open for latency work. It lacks the flip wait
that serviced most first-session transfers. Larger drag uploads provide
more opportunities to service input. The aggregate console counts cannot
prove this explains the difference. Next qualify synchronized presentation
on reopen with fresh ownership checks and complete restoration per session.

### Repeatable Home presentation scope

Build on 847c151af with the same Apps, widgets and Ports pins. Extend the
Air6,2 presentation profile to automatic Home, Console reopen, temporary
RAM Home and opt-in read-only SSD Home. Reacquire display ownership and
revalidate the retained DMA runs and already parked engine on each launch.
Use per-session init lifetime supervision so no user root survives into
the mapping boundary. Keep the existing trial deadlines and fail closed
on uncertain retirement. Scope includes the dedicated Haswell path, Air6,2
boot and monitor dispatch, deskd, receipt verification and tests. No
changes to AHCI, filesystem policy or other machines' hardware gates.

### Repeated presentation qualification

The dedicated v27 presentation image now uses the same synchronized
presenter and input callbacks for every Home launch. The first launch
still runs before system init. On each subsequent launch the monitor
retains its exclusive workspace hold and the display client starts init
and deskd inside one revocable lifetime. Each session has the existing
30-second cooperative close and independent controller limits. No direct
framebuffer fallback is allowed in this image. Even temporary Home needs
the prepared USB for the display report. The legacy daily image is
unchanged pending hardware qualification.

The first acquisition parks BCS once. Later acquisitions require two
matching samples of that parked engine at its original position, a new
display epoch, unchanged firmware layout, intact pinned buffers and the
previous confirmed switch counter. A failed or unreported retirement
blocks another acquisition. Uncertain hardware ownership still halts.
The SSD remains opt-in and read-only with its existing shutdown gates.

The first v4 report keeps the original name. Later reports append
`-0002`, `-0003` and so on before `.log`. Decode each with
`tools/air62_map.py --present --require-latency --require-service` and
use `verify_sessions` in launch order. Only the first report may show
a park write. Compare free motion with dragging on the initial launch,
automatic reopen and a manual `desktop` from Console. Verify saved Home
and return with `reboot`. Host simulation exercises three leases and
changed guards, counters, engine state, ownership and leaked roots.
QEMU verified two timed Home launches with Files and saved preferences
on virtio, plus standard Home persistence and damaged settings recovery.
Physical repeat acquisition and pointer feel remain unverified.

### Reopen return ce3edc07339ccf6d and corrective scope

The operator reported good operation except that `desktop` did not reopen
Home. Session 1 restored 2712 entries, with 1059 flips, no late latches
and 1797 transfers served and rearmed. The automatic second acquisition
stopped at firmware with zero firmware samples, wake requests, mappings
bound or plane writes. The firmware and external addresses matched. The
subsequent bare command is valid but the prior refusal blocks reentry.
This is a failed repeat trial. The later SSD attempt had zero desktop
reads, zero ATA writes, no internal mount left and a failed shutdown gate
(interrupt-status, TFD 0x80, PxIS 0x400000). Ubuntu returned, the recovery
release is retained and the inventory changed only in metadata and reports.
Preserve both failures in the release archive.

On bfd776035 with unchanged pins, correct the Air6,2 retained DMA alias
inspection context, test the IRQ requirement and prevent launching optional
SSD Home when another lease is already barred. No change to AHCI policy.

The retained-buffer path called the DMA alias walker with IRQs enabled.
The VMM rejects that context. Modeling the predicate in the host fixture
reproduced the failure. Reentry now compares against the original cache
snapshot under IRQ exclusion and restores flags before firmware sampling.
The monitor suppresses the reopen hint and blocks SSD activation after
refusal. Both kernel builds and 30 scanout, mapping, flip, motion and
presentation tests passed, including three leases and a cache mismatch.
Physical confirmation is pending. Use USB Home only for the next repeat.
The SSD shutdown refusal remains separately open.

### Reopen return c721c07184c3b462 and client correction

The first Home worked well, with 943 flips, zero late latches and 1580
transfers served and rearmed. The second acquisition passed firmware,
cache and parked engine checks and restored all 2712 entries again. Its
counter stayed at 947. No client began, so the subsequent manual command
was blocked. USB changes were limited to metadata and two display reports.
No SSD receipt. Ubuntu returned with recovery f70946c32098ef3f retained.

On bf0b7e2e3 (main ed685b4dd, apps 5f574c7, UI 4c05fc0, ports d1868d1)
correct Air6,2 client launch and test the real process orchestration with
one root per lifetime. Keep independent revocation, bounded retirement,
the sole-root guard and the existing hardware limits. Integrate the
opt-in qualification profile and diagnostics without claiming physical
reopen acceptance. Next checkpoint is a three-launch USB Home repeat.

The allocator reserves one root for each process lifetime. Spawning init
used that reservation and prevented the next deskd from launching. The
presentation profile now gives system services and deskd separate tokens,
revokes both before draining either and requires both releases under one
two-second deadline. The pre-init session still needs only one token.
The host harness now runs the actual launch and retirement logic. Modeling
the single-root rule reproduced the second-launch failure before the fix.
Three launches, failed service startup and failed draining are covered.

Local checks passed for the process allocator, display and input fixtures,
483 host cases, documentation and two timed virtio USB Home launches with
Files, settings save and handback. SrvrApps PR #42 contains the pinned
diagnostics revision. Use the opt-in v27 image for physical verification.
The daily profile remains v20 pending repeated launches, sustained display
qualification and separate read-only SSD retirement confirmation.

### USB Home reopen return 55f0c1e8d49bc306

The operator reported success. The initial desktop and automatic reopen
both completed on merged main 86cca508e. The second session resumed the
switch counter at 832 and finished at 1694 with the same parked engine
and a fresh display epoch. The two sessions recorded 828 and 862 flips
with no late latches. Each restored 2712 entries. All 2798 serviced input
transfers were rearmed, with zero blocked. Mean newest motion enqueue to
latch was approximately 20 ms in both free movement and dragging.
These measurements do not include physical touch or panel response.

Only workspace metadata and two display reports changed. Ubuntu and
recovery f70946c32098ef3f verified. No new SSD receipt. The automatic
reopen fix passes physical verification. The series remains REVIEW because
a third manual launch has no receipt. Sustained operation and the prior
SSD retirement refusal remain separate qualification items.

### Sustained synchronized USB Home scope

From main 86cca508e with Apps 5f574c7, UI 4c05fc0 and Ports d1868d1,
replace the v27 client timer with explicit Console exit and a renewable
55-second progress check. Only a verified frame can renew it. Keep setup,
retirement, wake, root, latch and hardware counter checks. Bound the
history storage and accumulate full-session diagnostics. Scope is the
Air6,2 presenter, gated Haswell code, deskd, verifier and host/VM tests.
Keep the daily image, SSD policy and recovery release unchanged. Next
checkpoint is a sustained physical USB Home launch and manual reopen.

### Sustained v27 procedure (presentation receipt v5)

Use the same dedicated presentation selector. Home now waits for a menu
exit in every session. The first exit starts the second desktop. Later
exits return to Console. During idle time deskd requests a small repaint
after five seconds without a frame. Only a confirmed latch followed by
the post-submit ownership, surface and counter checks renews progress.
The kernel checks the 55-second progress limit on hardware access and
at handback. It does not interrupt a hung client asynchronously. Setup
and retirement still share eight seconds, and both process lifetimes
must retire under their existing two-second deadline.

Trace slots can be reused after verification. Counts and timing summaries
span the session, including late latches before the history rolls over.
Hardware counter wrap remains prohibited. The v5 report includes
`max_progress_us`, the longest interval between startup, confirmed frames
and retirement. Older receipts retain their original acceptance limits.

Keep AC and the prepared USB connected with no external display. Exercise
free cursor movement, Files dragging and scrolling for at least two minutes
total, including a minute idle. Check input again and exit via the top
menu. Check saved settings in the automatic reopen. Exit and run `desktop`
at Console for the manual reopen. Repeat motion tests on each launch, then
return to Console and `reboot`. Leave SSD access unselected. Photograph
a refusal or stall. If instructed to power off or unresponsive for a full
minute, power off fully. Collect all three reports and verify continuity.

Local evidence includes 484 host checks, Air6,1 desktop and park tests,
input, display and process lifetime tests, and documentation checks.
The sanitized controller simulation ran 4102 draws over 243 simulated
seconds, preserved one deliberately late early latch through history
rollover and restored 2712 entries. A separate mid-session stall was
refused. VirtIO passed 60 seconds, explicit exit, preference saving and
reopen. Physical sustained operation is pending.

### Physical Home return f485a6abd9575e4c

The operator accepted the three launches and waived the two-minute
physical duration check. Preserve the collector's REVIEW result for that
duration. The sessions lasted 21.6, 11.9 and 7.0 seconds with 788, 426
and 291 flips. Each had zero late latches, matching service and rearm
counts and all 2712 entries restored. Both automatic and manual reopens
worked. The USB changes were metadata and three display reports. Ubuntu
and recovery verified. There was no SSD test. The operator suspected
missing battery indication. The synchronized path bypassed initialization
of SMC, CPU temperature and speaker audio.

### Regular synchronized Home integration

On 5ea957e72, main 86cca508e, same companion pins. Promote the verified
presenter to regular desktop staging. Start the Air6,2 hardware services
before Home, scope init on every launch, route panel controls through the
owned presenter, return directly to Console on exit and preserve prior
display reports on later boots. Keep USB Home, read-only opt-in SSD,
legacy profiles and the display and shutdown refusal paths. Record
provider readiness in session evidence. Physical provider confirmation
is distinct from the waived duration check.

### Regular desktop return 643916abaae1b9c6

Release `643916abaae1b9c6` from `7b5c3f260` passed the regular synchronized
Home and services check. The operator reported everything worked except
Wi-Fi. The single 48.6-second session recorded fresh battery data with
AC present, CPU and fan readings, panel and keyboard lighting availability
and ready audio. All 915 flips latched on time. The input service rearmed
all 1,570 transfers. Desktop exit restored all 2,712 mappings.

The collector verified the installed image, Ubuntu EFI files and recovery
release `f70946c32098ef3f`. Only workspace metadata and the display report
changed. This boot provided no second session, AC transition or SSD report.
The earlier SSD shutdown refusal remains open.

Ubuntu identifies a BCM4360 at `03:00.0` (14e4:43a0 revision 03, Apple
106b:0117). The synchronized kernel lacked the BCM4360 driver and its
boot recipe did not request one. This run provides no association or
network traffic evidence. Compare the Air6,1 hardware checks with the
Air6,2 board and PCI layout before enabling any radio access.

### Air6,2 Wi-Fi integration scope

Starting from 7b5c3f260 and the desktop return, reuse the Air6,1 BCM4360
Settings path in a private Air6,2 synchronized Home build. Ubuntu reports
03:00.0, 14e4:43a0 rev 03, 106b:0117, 32 KiB registers at 0xb0600000 and
2 MiB RAM at 0xb0400000. The installed Broadcom STA object matches the
pinned hash. Keep the ordinary image offline, retain the hardware and DMA
checks and use the existing session-only network UI for this first boot.
Check attach, join, address configuration and clean retirement together.

### Private synchronized Wi-Fi desktop (v28)

Build locally with `make -j3 air62-wifi` and stage with
`python3 tools/hardware_boot.py stage --air62-desktop-volume UUID --air62-wifi`
using the prepared Home workspace ID. This image links the locally installed,
hash-checked Broadcom STA object. Keep the kernel and stage private.
The ordinary v27 build and recovery selection stay independent of STA.

The first Home launch uses the Air6,1 controller and the Air6,2 display
and input services. The exact board, PCI layout, controller watchdog,
DMA fencing and retirement checks still apply. A clean attach refusal
leaves Home offline. Reopening from Console does not reclaim the radio.
Internal SSD access stays opt-in and read-only.

In Settings → Wi-Fi, select a WPA2-Personal network and enter the password
locally. The connection lasts for this session. No saved profile or wrapping
key is used. Once connected, a background check requests three replies
from the local private IPv4 gateway. A router can decline pings even when
DHCP succeeds. The check does not test internet access. Leave the connection
active when exiting Home to exercise automatic disconnect and retirement.

The v7 display report includes radio attachment, network list availability,
connection and DHCP flags, data frame counters, provider removal and shutdown
status without recording SSIDs or credentials. The host model covers board,
scope, subsystem and BAR refusal, manual join, disconnect and reconnect.
See the [first physical Wi-Fi result](#first-private-wi-fi-return-d7d5a1646bbaa35b) for the current limits.

### First private Wi-Fi return d7d5a1646bbaa35b

The operator connected and saw Ping OK, but manual Ping in Network Utility
failed. Release `d7d5a1646bbaa35b` from `ac5c8bedc` reported 12 rows,
a connected station, DHCP, clean disconnection, provider removal and radio
retirement. Preserve the REVIEW result. The final lease recorded zero
transmitted and one received data frame. The report cannot establish a
gateway round trip or internet reachability.

The 69.5-second session completed 1,860 flips with no late latches, restored
all 2,712 mappings and rearmed all 3,462 serviced transfers. Ubuntu EFI,
the installed payload and recovery were verified. Only the display report
and USB metadata changed. No SSD trial ran.

The verified RAM image lacks both programs used by Network Utility,
`/fat/bin/ping` and `/fat/bin/host`. The automatic check uses `/init`.
Include both utilities in the Air6,2 Home image and exercise their exact
paths on a disposable guest network.

After adding both commands, `tools/host-env.sh python3 -B tools/air62_home_smoke.py --network`
booted the rebuilt Home archive on an isolated Q35 network. The packaged
Ping command received four replies from the virtual gateway. The DNS helper
printed its usage and exited successfully. Live DNS and the corrected
Network Utility on the physical laptop remain unverified.

### Saved network integration scope

On the Air6,2 Wi-Fi branch at d49f12400, keep v28 session-only. Add a
separate private build with the shared saved-network controller, a local
Air6,2 wrapping key, USB profile storage, and counters across connection
generations. The first trial will exercise Save & join, the short gateway
check, manual Ping and DNS lookup. A subsequent cold start is needed to
confirm automatic connection on this unit. Keep the firmware recovery
entry, read-only SSD policy, synchronized Home and radio retirement checks.

### Private saved Wi-Fi desktop (v29)

Build with `make -j3 air62-saved`, then use
`python3 tools/hardware_boot.py stage --air62-desktop-volume UUID --air62-saved`.
The offline default and v28 remain separate. The first desktop owns the
radio. Console relaunches and the optional read-only SSD desktop do not
claim it again. Keep Home attached through shutdown.

In Settings → Wi-Fi, **Save & join** remembers a WPA2-Personal network
after connection. Enter alone joins once. **Forget** removes a saved
entry. At startup the controller tries visible saved networks, preferring
the saved channel. Up to eight entries fit in the sealed 544-byte
`/work/srvros-work/air62-networks-v1.bin` on USB Home. The private kernel
contains the wrapping key from `~/.local/share/srvros/private/air62-wifi-v1.key`.
Protect that file, the image, EFI copies and the USB. Anyone with the
image and profile could recover reusable network credentials. Do not
publish them or include the profile in diagnostic archives.

The v8 presentation report keeps the final lease's post-DHCP frame counts
and adds totals across resets, completed leases, save and automatic join
results, and separate gateway and manual Ping attempts and replies.
Transmit counts cover frames accepted for transmission, including queued
frames. They do not establish delivery. A simulated reset reproduced
zero final transmissions and one receive after earlier traffic. The v7
report cannot establish whether the physical connection reset.

Run `make test-air62-saved test-air62-wifi` for the simulated controller.
For hardware, save once, check the automatic gateway result, Ping the
router by IPv4 and use DNS lookup on example.com. Exit connected and
reboot. Check for automatic connection on the next saved-profile boot
before entering anything. The physical result below covers the one-time connection.

### Saved Wi-Fi desktop return 11b8a6446c8a4dd3

On the first v29 boot (219e34a7a), the operator reported success.
One DHCP lease recorded 10 transmitted and 12 received frames in both
the final and cumulative counters. The gateway check received 3/3 replies
and manual Ping received 4/4. No reconnect occurred in this sample.
The report does not measure DNS answers.

The driver closed, removed and retired the provider. Display restoration
completed after 982 flips with zero late latches. Ubuntu returned first
in boot order with no BootNext and recovery f70946c32098ef3f retained.
The return check found only the new display report and workspace metadata
changed. No optional SSD session ran.

Keep the overall result at REVIEW. No profile commit, saved entry,
storage error or autojoin attempt was recorded. The read-only USB check
found no profile file. Automatic connection needs a successful explicit
save first. The receipt does not identify which join button was used.


### Desktop profile closeout

The operator confirmed a deliberate one-time join on 11b8a6446c8a4dd3
and waived a separate save and restart trial. Zero saved entries were
expected. Retain the original REVIEW flag for the unused save checklist.
Accept the on-device connection, traffic counters, Ping and radio teardown.
Save and autojoin passed controller simulations. A live DNS answer was
not separately recorded. Neither is a prerequisite for this handoff.

The integration baseline is ba5945d0f with SrvrApps 5f574c75f,
SrvrUI 4c05fc09c and SrvrPorts d1868d112. The physical result belongs to
219e34a7a. Keep the installed private release and Ubuntu recovery available.
The one-shot trial launcher is spent. Do not reuse its pre-boot record.
