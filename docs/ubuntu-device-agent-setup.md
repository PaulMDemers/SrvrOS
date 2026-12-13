# Ubuntu setup for an on-device SrvrOS agent

Current workflow, 2026-10-28. Each Mac runs Ubuntu as its development/recovery
OS, has its own repository checkout and agent, and uses a plugged-in exFAT USB
drive for SrvrOS documents and diagnostics. Build and run disposable VMs on
that Mac; reboot it into SrvrOS for physical acceptance. Ubuntu is the normal
boot default. The boot filesystem stays in RAM; persistent work goes to USB.

Read this guide before the dated development journals. Those journals preserve
what was true at each checkpoint, including failed candidates. The
[hardware plan](apple-hardware-expansion-plan.md) describes model differences;
[machine records](machines/README.md) distinguish tested support from plans.

For the focused owned-dialog, Close/Quit and file-open round, see the
[application lifecycle contract and in-guest checklist](desktop-application-lifecycle.md#attended-hardware-trial).
That explicit attended profile opens all instructions in Help before testing.

Read the [coordination guide](agent-coordination.md) for ownership, overlapping
changes, PR integration and checkpoints across machines.

The reference Air's v35 automated source-audit profile now has a
[manifest-driven workflow](device-workflow.md) for validation, exact-stage VM,
install/one-shot boot, collection-only Ubuntu startup resume and durable reports.
Configure it with this unit's UUID/recovery and existing privilege helper. Other
profiles still follow their dedicated guides. Host reuse never accepts hardware.

The Air7,2 [three-run timing diagnostic](device-workflow.md#multi-second-diagnostic-series)
has a separate opt-in service for that bounded experiment. The ordinary return
collector remains collection-only. Do not enable a batch on another machine or
infer reboot permission from its presence; use that unit's existing authorization,
recovery, workspace and actual user-manager startup configuration.

## 1. One checkout and agent per machine

Use `main`, the shared integration baseline. The completed work from
`codex/linux-development-baseline` has been promoted into it. Use a
coordinator-selected commit from `main`, record that commit, and create a
machine branch. For example, on the Pro11,2:

If Git is not installed yet, install the packages in section 2 first; run its
repository commands after cloning.

```sh
git clone --branch main --recurse-submodules \
  https://github.com/PaulMDemers/SrvrOS.git
cd SrvrOS
git rev-parse HEAD
git switch -c device/macbookpro11-2/bringup
```

Use `macbookair6-1`, `macbookair7-1`, `macbookpro11-2`, `macbookpro11-3`, `macmini7-1`, or
`macbookair7-2` as the machine slug. Distinguish multiple physical units with a
local label. Do not run concurrent builds/staging from two agents in one checkout:
`build/hardware-boot/latest`, generated images and many VM logs are shared paths.

Give the local agent the repository directory and the handoff prompt at the end
of this guide. Its machine-specific status belongs in `docs/machines/<slug>.md`.
Keep raw captures, run manifests and images local; publish small source changes,
replay fixtures and factual summaries. Push device branches and integrate shared
fixes through review; do not have every agent push to the shared baseline branch.
Avoid duplicate kernel fixes by stating the files/subsystem being changed in the
machine record and coordinating shared work with the integration owner.

## 2. Install Ubuntu build and diagnostic tools

Use x86_64 Ubuntu booted in UEFI mode. CI targets Ubuntu 24.04; this does not mean
every physical Mac or Ubuntu version has passed. From a terminal with the user's
normal sudo access:

```sh
sudo apt-get update
sudo apt-get install -y --no-install-recommends \
  build-essential bison git python3 python3-pil xorriso \
  qemu-system-x86 qemu-system-gui qemu-utils ovmf acpica-tools \
  grub-common grub-efi-amd64-bin mtools dosfstools exfatprogs \
  pciutils usbutils efibootmgr mokutil udisks2 ripgrep
git submodule update --init --recursive
tools/host-env.sh make check-host
```

Bison generates the pinned awk parser during the normal image build.
Zig 0.15.2 and pinned Limine artifacts are downloaded by Make. Use the recorded
submodule revisions, not `git submodule update --remote`. The base image does not
build the full Node runtime; see [development setup](development.md) for the
historical Node port recovery. Internet is needed for initial packages/tools.
The optional `tools/setup_local_host.py` unpacks some VM tools without sudo, but
does not provision GRUB, filesystem utilities or physical boot permissions.

Use normal interactive sudo or the machine's existing approved privilege setup.
Credentials are machine-local; do not copy another agent's password file or put
credentials in Git, captures or handoff notes. Record the user's existing reboot
permission and honor it across turns; a device test cannot run while Ubuntu is
being used for work that must remain running.

Build on the internal Ubuntu filesystem, not the exFAT workspace:

```sh
mkdir -p build/review
tools/host-env.sh make -j2 all usb-image test-core
tools/host-env.sh make smoke
```

Start with `-j2`, especially on 4–8 GB machines. `make smoke` is the baseline
suite, including the older displayd regression; the current desktop has its own
staged test below. Do not run VM scripts concurrently unless their output paths
are isolated. `make clean` removes generated OS products; `make distclean`
removes **all of build**, including local test evidence and staged releases.
Archive needed evidence outside it first.

### Keep local artifacts within disk capacity

Check `df -h .` and `du -h -d 1 build` before long validation runs. Historical
VM volumes and staged initramfs archives can consume much more space than the
source tree. Keep installed current/recovery payloads and the next candidate
available, with verified independent copies outside `build`. Preserve run
records, manifests, logs, screenshots and failure evidence; a merge does not
make failed trials disposable.

For an inactive historical image or payload, lossless compression can reclaim
space without discarding evidence. Record the original path, size and archive
location, compress to a new file, verify the archive, then remove the original
only after success. For example, with Ubuntu's `zstd` package installed:

```sh
zstd -1 --check old-volume.img -o old-volume.img.zst
zstd -t old-volume.img.zst
# After successful verification, remove only the archived original.
rm -- old-volume.img
# Restore before rerunning a tool that expects the original path:
zstd -d --sparse old-volume.img.zst -o old-volume.img
```

Do this while no VM/staging process uses those artifacts. An archived stage must
be restored and pass its manifest verification before install or exact-stage
rehearsal. Do not compress active current/recovery/candidate files in place,
delete EFI releases indiscriminately, or run `make distclean` to solve a space
problem before required evidence has been independently preserved. Keep a local
cleanup ledger outside `build` alongside the retained checkpoint.

## 3. Identify this machine and capture Linux evidence

```sh
cat /sys/class/dmi/id/product_name
cat /sys/class/dmi/id/product_version
test -d /sys/firmware/efi
findmnt -M /boot/efi -o TARGET,SOURCE,FSTYPE,OPTIONS
sudo efibootmgr
sudo mokutil --sb-state
sudo python3 tools/capture_linux_hardware.py
```

The collector creates `build/hardware/<timestamp>/`. Read `capture.json`; missing
reads are not absent devices. It includes PCI/USB, ACPI tables, power/backlight,
CPU, sensors and audio codec dumps without consuming input events. Apple HID
report capture enumerates vendor `05ac` across product IDs and records missing
descriptors explicitly. `machine-topology.json` adds board model, PCI bindings,
DRM connectors/modes/EDID, boot-display flags and block-device ancestry. Raw EDID
may identify a monitor; retain raw captures locally. Inspect the actual topcase
descriptors and missing-read list before calling the capture complete. See the
expansion plan.

`cpu-policy.json` records Linux CPU topology, online sets, idle driver/governor
and per-CPU states, plus each frequency policy's membership, governor and limits.
It reads an explicit attribute allowlist without changing policy. Missing
optional fields are omitted; failed reads are null and listed in `capture.json`.
The snapshot has start/end times and an online-set recheck; it is not atomic or
an energy measurement. Capture it with power baselines, and retain the raw file
locally. See [CPU power telemetry](power-telemetry.md#linux-policy-baseline).
`make test-linux-inventory` runs portable fixture checks without privileged
hardware access and is included in `test-core`.

Record CPU, memory, GPU(s), screen, firmware revision, original/replaced storage,
USB input and audio identities in the machine record. On Pro11,3, preserve the
firmware-selected graphics route; do not guess GMUX or discrete-GPU power writes.
Desktop client surfaces remain bounded to 1440x900 logical pixels. An explicit
`deskd --scale=2` path and confirmed Settings choices use native-density backing
and built-in 2× font rasters; the default remains 1×. See [display scale](native-desktop.md#display-scale) for the launch and capture
contract. QEMU switching and rendering checks do not accept native modesetting or extend
Retina hardware acceptance. Do not copy the Air's firmware hash, register offsets or codec quirks to
another model just to make a probe succeed.

## 4. Select the mounted exFAT flash drive

Use an already exFAT-formatted USB volume. The following flow does not format
it. A separate drive per physical machine is recommended; do not clone its UUID
or use the Air's `37D8-C5D0` as a default on another machine. Keep the drive
plugged in before booting SrvrOS; hotplug discovery is not implemented for this
workspace workflow.

```sh
lsblk -o NAME,PATH,TYPE,TRAN,SIZE,FSTYPE,UUID,MOUNTPOINTS,MODEL
```

USB storage discovers validated primary GPT maps as well as primary MBR
partitions. GPT discovery checks both primary checksums, usable ranges, duplicate
GUIDs and overlaps before publishing partitions. It accepts a saturated
protective-MBR length but rejects hybrid maps, unsupported read-only attributes,
tables over 64 KiB and more than 32 used entries. It does not repair GPT or fall
back to its backup header. Rehearse the actual layout with
`hardware_boot_smoke.py --probe-check --workspace-table gpt` for a staged
unattended probe (omit the option for the default MBR fixture). A VM pass is not
physical USB persistence acceptance.

If SrvrOS mounts the volume but refuses writes, inspect the full output of an
offline `fsck.exfat -n` check after unmounting it in Ubuntu. A zero exit status
and a final clean summary can coexist with an invalid bitmap-size diagnostic.
Back up files and affected filesystem metadata before repairing; verify the
checker output and existing file hashes afterward. Do not relax the kernel's
write refusal to bypass a filesystem inconsistency.

Identify the intended **partition**, its USB ancestry, and UUID. Set the UUID
from that output in the current shell (replace the example text):

```sh
SRVROS_USB_UUID='YOUR-EXFAT-UUID'
SRVROS_USB_PART="/dev/disk/by-uuid/$SRVROS_USB_UUID"
readlink -f "$SRVROS_USB_PART"
# If not already mounted by Ubuntu Files:
udisksctl mount -b "$SRVROS_USB_PART"
```

Do not substitute a whole disk for its partition. The helper rejects non-USB,
non-exFAT, duplicate UUIDs and absent/ambiguous mounts. Confirm its resolution:

```sh
SRVROS_USB_MOUNT=$(python3 - "$SRVROS_USB_UUID" <<'PY'
import sys
sys.path.insert(0, 'tools')
from hardware_test import volume_id, volume_mount
print(volume_mount(volume_id(sys.argv[1])))
PY
)
printf '%s\n' "$SRVROS_USB_MOUNT"
python3 tools/hardware_workspace.py --uuid "$SRVROS_USB_UUID"
SRVROS_RELEASE=$(cat build/hardware-boot/latest)
```

Preparation verifies built artifacts, creates `srvros-work/.workspace` with the
selected compact UUID and adds starter files only when absent. It preserves
existing documents and rejects a conflicting marker. It stages a **v7 console
workspace** profile and updates `build/hardware-boot/latest`; that is not yet the
desktop profile. It does not install or reboot.

The whole selected exFAT volume becomes writable in SrvrOS. `srvros-work` is an
organizational directory, not an access boundary. `/fat` is the RAM root;
`/work` is the entire selected volume; `/work/srvros-work` is desktop Home.
Other USB volumes are not opted into writes. Keep source code/build tools on
Ubuntu and documents/screenshots/logs on this drive.

## 5. Stage and validate the exact candidate

For a new model, start with console/workspace boot and input enumeration before
trying all desktop providers. Use the release printed by workspace preparation;
its normal VM rehearsal is:

```sh
tools/host-env.sh python3 tools/hardware_boot_smoke.py --console-check
```

This checks boot and console input; the v7 rehearsal does not attach the
prepared physical workspace or establish USB persistence. Use the desktop
rehearsal below for disposable workspace coverage, then validate the real drive.

### Attended movement, dock and keyboard trial (Air7,2)

The explicit navigation profile opens the complete **Window navigation trial**
in Help automatically, with no timer. It combines partial offscreen movement,
dock counts/restore, Alt-Tab and same-app cycling, keyboard menus, owned dialogs
and fresh Home saves. Audio and cable changes are not required. Use the local
workspace volume serial and the release actually printed by staging:

```sh
tools/host-env.sh make -j2 all acpi-battery-kernel acpi-battery-vm-kernel
tools/host-env.sh python3 tools/hardware_boot.py stage \
  --desktop-volume VOLUME_SERIAL --desktop-battery --desktop-services \
  --desktop-navigation-trial
tools/host-env.sh python3 tools/battery_home_desktop_smoke.py \
  --boot-session --services --navigation-guide --case profile-refusal \
  --stage RELEASE
```

`VOLUME_SERIAL` is the local eight-hex-digit exFAT serial, without a dash; do not
copy another machine's value.

Exact-stage desktop keyboard injection uses QEMU's `hid_kbd_queue_empty` and
`hid_kbd_queue_full` trace events. Each native-desktop key edge waits up to ten
seconds for emulator consumption and refuses overflow; firmware-menu selection
still uses the original boot helper. `keyboard-trace.log` and the result's
`keyboard_delivery` receipt preserve the delivery evidence. This avoids filling
the emulator's sixteen-scancode queue during TCG guest service gaps. It does not
measure native typing latency; saved-file, lifetime and offline-integrity checks
remain mandatory. Missing trace support or acknowledgement is a test failure.

The exact-stage Q35 rehearsal validates guide
startup, persistence and retirement while refusing native firmware ownership.
It is not physical input, battery, sensor or audio acceptance. Follow the
installation/recovery/run-record sequence below before an attended native boot.
The user saves and chooses Return to console, then types `reboot` at the monitor;
normal reboot flushes and unmounts the retained Home workspace. This profile
requires tester input; never schedule it as an unattended timed acceptance run.

### Automated mixed-app capacity capture (Air7,2)

After preparing and checking this host's USB workspace, the explicit v73 profile
runs two rounds of 24 independent applications without human input. Current
builds also edit/save/rename/reread five fresh documents per round and exercise
shared picker cancellation, with progress displayed in the guest:

```sh
python3 tools/hardware_boot.py stage --desktop-volume "$SRVROS_USB_UUID" \
  --desktop-battery --desktop-services --desktop-capacity-test
SRVROS_RELEASE=$(cat build/hardware-boot/latest)
tools/host-env.sh python3 tools/battery_home_desktop_smoke.py \
  --boot-session --services --audio --capacity-auto \
  --stage "$SRVROS_RELEASE" --case profile-refusal
```

Build the matched native and VM battery kernels first. The exact-stage Q35 check
expects native battery-profile refusal; it must still verify both sets of 24
rendered apps, saved screenshots/logs, complete child retirement, clean USB
allocation and automatic return. Install only after this rehearsal and the
recovery/USB preflight below. On hardware keep AC/USB connected and leave input
alone. Collection must find both `desktop-capacity: result=PASS` receipts with
24 successful reaps in the matching release's exit logs. Return alone is not a
pass. This does not accept physical typing, pointer latency or manual documents.
See [window capacity](window-capacity.md#unattended-native-mixed-app-capture).

### Workspace log capacity and verified archival

Free disk bytes and clean fsck are insufficient for creating new files: the
current driver has 8192 file slots and 2048 directory slots per mounted volume,
allocated on demand, with a shared 32768-node VFS budget. Older installed releases
retain their old limits; use matching source and payload. See the
[capacity contract](filesystem-capacity.md) for memory admission and lifetime rules.
Metadata replacement also needs a temporary file slot. Check the entire mounted
USB before staging, using this host's UUID:

```sh
python3 tools/hardware_log_archive.py check --uuid "$SRVROS_USB_UUID"
python3 tools/hardware_log_archive.py plan --uuid "$SRVROS_USB_UUID"
```

The default admission reserve is 32 files and 8 directories, plus missing
metadata entries. Workspace preparation checks this reserve; automated tests
reserve 64 files and 8 directories per round. These are point-in-time checks,
not a capacity lease. The kernel logger independently checks the reserve before
creating a session. An attended trial refuses to start without diagnostics and
reports whether USB unmount succeeded, instead of opening a desktop with an
empty log directory. Existing failure/return policy remains profile-specific.

Archive only with an explicit command and a fresh destination on the Ubuntu
filesystem, outside the checkout. Create its parent first:

```sh
mkdir -p "$HOME/.local/share/srvros/log-archives"
python3 tools/hardware_log_archive.py archive --uuid "$SRVROS_USB_UUID" \
  --destination "$HOME/.local/share/srvros/log-archives/UNIQUE-RUN" --prune
```

The bounded batch contains at most 32 old completed sessions and retains the
newest 32 session names by timestamp. Incomplete sessions, unknown contents and
user documents are preserved. Every selected file is copied, SHA-256 verified
and flushed with a manifest on another device before its USB copy is removed.
Omit `--prune` for archive-only operation. There is no automatic deletion during
boot. If preserved evidence still fills the volume, stop and arrange additional
verified archival rather than deleting unknown files or increasing driver limits.

After archival, unmount and run both offline checks from the normal preflight
sequence. Add `--require-headroom` to the allocation checker to validate the
reserve with the real SrvrOS filesystem/VFS implementation:

```sh
sudo python3 tools/check_exfat_allocation.py --uuid "$SRVROS_USB_UUID" --require-headroom
```

A disposable exact-stage negative rehearsal is available for an ordinary desktop
trial: `tools/host-env.sh python3 tools/hardware_boot_smoke.py --desktop-check
--desktop-no-headroom --workspace-table gpt`. It verifies capacity refusal,
no session creation, preserved files and clean unmount; it does not replace the
normal positive desktop rehearsal or physical acceptance.

For the attended audio/Ethernet/input desktop candidate, after a successful build
(see [device checks](device-acceptance.md) for the required human actions):

```sh
python3 tools/hardware_boot.py stage --desktop-volume "$SRVROS_USB_UUID" --desktop-device-checks
SRVROS_RELEASE=$(cat build/hardware-boot/latest)
cat "build/hardware-boot/$SRVROS_RELEASE/manifest.json"
tools/host-env.sh python3 tools/hardware_boot_smoke.py --desktop-check --audio-check
cat build/review/hardware-grub-result.json
```

On the captured Pro11,2 firmware, the laptop probe now reads only the four
CPU/PCH PWM registers after exact GPU/HM87/DSDT matching. This diagnostic does
not enable brightness or sound and does not access EC ports. Use the v19
`--laptop-probe-volume` profile and exact GPT rehearsal for its unattended
save/unmount/return capture; retain the accepted desktop as recovery.

After the Pro's native read-only capture, its explicit brightness trial uses
`--desktop-volume "$SRVROS_USB_UUID" --desktop-scale 2 --desktop-brightness`.
This v30 profile preserves 2880x1800/2x, enables the exact matched brightness
provider and leaves audio/AML/SMC off. Rehearse with `--desktop-check` and the
actual workspace partition-table type. Startup does not adjust the panel;
Settings offers 5–100% only when the captured mode and period still match.
Physical visible adjustment remains a separate acceptance check.

The subsequent Pro audio trial adds `--desktop-audio` to that command (v31).
It retains brightness and scaled display while enabling the exact 8c20/CS4208
5e00 codec profile, including the main and bass speaker converters. Use
`--desktop-check --audio-check --workspace-table gpt` for the exact scaled
rehearsal. That path verifies one captured test tone after desktop exit; it does
not claim the unscaled harness's two-boot or bundled-WAV coverage. Speakers,
headphone isolation and audible quality require the on-screen listening checks.
Startup is silent; no optional AML, EC, SMC or HDMI audio is enabled.

For the captured MacBookAir6,1, use `--desktop-volume "$SRVROS_USB_UUID"
--desktop-basic --desktop-brightness --desktop-audio` for the distinct v57
attended audio trial. It keeps the unscaled desktop and exact brightness profile,
adding only analog HDA. The codec subsystem/revision/pin defaults are independently
gated. Battery/AML and other optional laptop services remain off. See the
[Air6,1 listening checklist](macbookair6-1-audio.md); bounded speaker/headphone playback is
accepted, with full native endurance still incomplete.
Use `--desktop-check --audio-check --workspace-table gpt` for its exact-stage VM.

For Air6,1 read-only CPU/fan acceptance, add `--desktop-sensors` to that
unscaled brightness/audio command. The distinct v59 recipe keeps battery/AML
and networking off. See the [Air6,1 telemetry trial](macbookair6-1-telemetry.md)
for captured resource gates and System/Sensors checks; native acceptance is pending.

On a MacBookAir7,2 host, build with `make -j2 air72-desktop` before
staging ordinary Home. The standard `--desktop-volume "$SRVROS_USB_UUID"`,
basic, battery and battery with services options select the Air display
kernel and EFI handoff automatically. For standard and basic Home follow
the [two-session VM and physical procedure](intel-tearfree-roadmap.md#ordinary-home-startup).
For battery Home use the staged battery check below, adding `--services`
when selected. Standard Home [passed on Air7,2](machines/macbookair7-2.md#ordinary-home-presentation).

The current v22 desktop profile includes gestures, brightness, HDA, CPU/SMC
telemetry and CDC ECM. Hardware matching may leave providers unavailable on new
models. It excludes the optional `srvros.aml=probe`, whose original Air7,2 stall was followed by a clean explicit v24 capture.
Do not re-enable that probe in routine desktop startup. The separate v19
`--laptop-probe-volume` profile is a bounded preflight capture; it is not the
isolated AML interpreter diagnostic.

The separate v54 **ordinary Home battery session** is an explicit opt-in:
`--desktop-volume "$SRVROS_USB_UUID" --desktop-battery`. Build the full native
battery runtime first and validate the exact stage with
`battery_home_desktop_smoke.py --boot-session --case profile-refusal --stage RELEASE`.
It starts ordinary apps with no capture timer or automatic reboot. Exit with
Ctrl+Alt+Esc, reopen with `desktop battery`, or use monitor `reboot` for a flushed,
unmounted return. This path is physically accepted on the recorded Air7,2
release; default startup stays off and siblings do not inherit its ownership. Follow the
[session contract](battery-home-lifecycle.md#opt-in-ordinary-home-startup) and
existing recovery/run-record steps before a hardware trial.

The [Air profile parity guide](air-profile-parity.md) documents the separate
Air7,2 v79–v82 reopen, stress and power recipes and their matching VM gates.

For the Air6,1 startup investigation, the explicit v72 `--desktop-reopen-test`
recipe automates two combined desktop lifetimes and normal Ubuntu return. It
retains terminal containment for fatal mounted ownership; see the
[Air6,1 startup diagnostic](macbookair6-1-battery.md#startup-timing-and-automated-reopen-diagnostic).
It does not change ordinary desktop timing or establish native reopen acceptance.

The v55 combined profile adds `--desktop-services` to `--desktop-battery`.
It enables the existing brightness, HDA, read-only CPU/SMC and ECM providers,
without scaling or an isolated AML probe. Use `--services` with the ordinary
battery VM harness, including its exact-stage run. Combined physical acceptance
is recorded for Air7,2 release `9aa8dbf6fbda8252`; see
[device parity](device-parity.md) for its scoped evidence and the attended checklist. Unsupported providers stay unavailable. Boot-scoped device
workers remain available after desktop exit; app PCM, battery ownership and
session logging retire before the Home hold releases.

For a bounded unattended idle sample after the basic workspace is accepted:

```sh
python3 tools/hardware_boot.py stage --laptop-probe-volume "$SRVROS_USB_UUID" --idle-capture
SRVROS_RELEASE=$(cat build/hardware-boot/latest)
tools/host-env.sh python3 tools/hardware_boot_smoke.py --probe-check
```

This distinct v23 profile initializes the same gated device services as v22,
leaves the console idle for 60 seconds, and saves periodic cached scheduler,
thermal, fan and audio status. It blocks the calling thread while waiting;
logging and device sampling still create some activity. It does not launch the
desktop or play audio and never enables AML. Success saves/flushes the exit log,
unmounts the USB workspace and returns to Ubuntu. Missing workspace, incomplete
sampling or failed save/unmount returns with failed/incomplete evidence in new
`-auto-return` stages. Older recipes retain their halt behavior. Rehearse the missing-drive failure with
`--probe-check --probe-missing-workspace`; that failure rehearsal does not replace
the successful exact-stage result. Collect using `hardware_desktop.py` and require
this release's exit log containing `idle-capture: ... completed=yes`, plus a healthy
collected session and verified unmount. Scheduler timer samples are
coarse occupancy evidence, not a wattmeter or proof of desktop responsiveness.
For a real desktop sample, use the separate v25 profile after desktop boot and
USB saving are known to work:

```sh
python3 tools/hardware_boot.py stage --laptop-probe-volume "$SRVROS_USB_UUID" --desktop-idle-capture
tools/host-env.sh python3 tools/hardware_boot_smoke.py --probe-check
```

It opens Text, allows startup to settle, samples CPU0 scheduler counters for
60 seconds, saves a screenshot to the selected workspace and closes the desktop.
Clean log save/unmount then returns to Ubuntu; new unattended stages also return
on handled failure. Leave input alone
during this measurement. This is an explicit unattended diagnostic, not a timed
exit added to ordinary desktop use. The collector's `desktop_idle_sample` requires
the complete measurement, screenshot success and clean process return. The
exact-stage VM rehearsal also reads and decodes the saved BMP from the disk image.
The sample excludes startup and screenshot writing, but includes normal Text
caret/clock updates and periodic USB/device logs. It measures scheduler occupancy,
not energy consumption, CPU frequency, equilibrium temperature or interactive
input acceptance. Keep the physical result separate from the console-idle sample.

For explicit read-only package energy and CPU0 active-frequency diagnostics,
add `--power-telemetry` to `--desktop-idle-capture` (separate immutable v26 profile).
It is refused for other capture types and does not enable AML or CPU controls.
Use the same exact-stage VM and missing-workspace rehearsals. An emulated CPU
reports power unavailable and the VM result explicitly records that limitation;
success of the capture/save/return workflow is not power measurement acceptance.
On hardware, require a non-null `power_idle_sample`, inspect its covered duration
and raw checkpoints, and review attention flags before accepting telemetry. The
covered interval lies inside the desktop measurement and excludes screenshot
writes. Missing, stale, rejected or refused readings produce no power result.
See [power telemetry](power-telemetry.md) for model gates, units and limitations.

Use the same recorded recovery/one-shot installation sequence below; keep the
accepted previous desktop when the current payload is only an automated test.

For explicit AML diagnostics, the separate v24
profile uses `--laptop-probe-volume "$SRVROS_USB_UUID" --aml-capture` and the
same `--probe-check` VM rehearsal. It starts USB logging before the snapshot-only
probe and returns only after clean completion and save/unmount. This is not a
normal desktop profile or a battery service. A kernel/interpreter stall can
still require manual recovery; only run it in an authorized recovery window.
Never silently substitute it for the idle capture or ordinary desktop.

The desktop VM harness uses disposable disks, tests two fresh boots, USB saves,
preferences and logs, and checks emulated audio. It reads `latest`, so do not
stage anything between the candidate and its rehearsal. In particular,
`make hardware-smoke` stages a different console profile. Check the PASS result
contains **this exact release**; archive logs before another test overwrites them.
VM success does not accept physical sound, sensors, topcase or GPU routing.

Before rebooting, create a local record under
`build/native-desktop-trials/<release>/` with model, branch/commit, dirty status,
workspace UUID, release manifest, VM results, intended checks, current/previous
installed release and previous USB session IDs. Copy the screenshots after the
run. Keep a durable copy of accepted boot payloads outside `build` before cleanup.
Shell variables do not survive reboot: retain this record and reload UUID/release
from it on return. Do not rely on an old `latest` pointer as a machine identity.

After the accepted passive capture, Air6,1's isolated **v61** `--battery-air61`
profile uses `make acpi-air61-battery-kernel` for five AC-connected battery/AC
samples. It requires automatic recovery and parked USB, and refuses desktop,
service and transition entry. Keep AC connected; collect matching retirement
and file-integrity evidence after automatic return. It does not widen Air7,2's
native profile or ordinary startup. See the same Air6,1 audit below.

For its query10 follow-up, use **v62** `--battery-air61 --battery-smbus`
with the unit's `--laptop-probe-volume`. This short parked capture uses the
existing host-event owner: at least one natural event and fresh generation 3,
a 30-second window and 128-event cap. It never dispatches AML `_Q10`; ordinary
service/Home/image/transition entry remains denied. Keep AC/USB connected and
photograph a failure during the 30-second terminal pause. Require the shared
SMBus event/cache/retirement proof and filesystem checks on return. Native
Air6,1 short completion-event sampling/retirement is accepted; alarms and AC
transitions remain separate. See its audit and machine record.

For the attended **v63** AC trial, stage `--battery-air61 --battery-transitions`
with the unit's laptop probe volume and native Air6,1 kernel. Rehearse the exact
stage, preserve recovery and save the run record before boot. **Tell the user to
start with AC connected, unplug only when UNPLUG AC appears, then reconnect when
RECONNECT AC appears; USB stays connected throughout.** Each phase requires three
coherent readings within 120 seconds. The parked service has a 4096-event cap;
timeout saves an incomplete result and returns automatically. Faults retain the
30-second photo/reset path. Require the matching `battery_smbus_transitions`
receipt after return; ordinary desktop battery startup stays off.

Air6,1 starts with the separate passive **v60** `--battery-preflight` profile
on `--laptop-probe-volume`. It records exact-gated PM1/GPE/EC status only, saves
logs and returns automatically. It does not admit the Air7,2 runtime or sample
battery data. See the [Air6,1 battery audit](macbookair6-1-battery.md).

The Air7,2 native battery candidate uses a separate **v31** profile and kernel:

```sh
tools/host-env.sh make kernel initramfs acpi-battery-kernel
python3 tools/hardware_boot.py stage --laptop-probe-volume "$SRVROS_USB_UUID" --battery-capture
tools/host-env.sh python3 tools/hardware_boot_smoke.py --probe-check
```

This is an explicit firmware/EC/SCI diagnostic, not ordinary desktop startup.
The newly staged native image must refuse Q35, save the refusal, unmount and reset;
the synthetic positive lifecycle uses another kernel and cannot grant physical
acceptance. On the matched Air it takes five battery/AC samples, retires the
runtime, saves and returns automatically, including a failed result. Keep AC connected for
the initial trials. The current diagnostic preserves the two observed firmware
graphics/wake-alarm events while it owns the battery event; unknown enabled
sources still refuse. Unattended battery captures checkpoint and unmount USB
before entering the runtime; a contained fault resets without unsafe cleanup.
Missing final reports remain failures. The last fault text may not reach USB.
Read the [runtime gate](native-ec-runtime.md#explicit-native-battery-diagnostic),
retain recovery, record the exact run and collect its matching session first
on return. The collector reports complete runtime evidence separately from
physical battery accuracy. Pro11,2 desktop profiles v27–v31 remain reserved on its
work branch; do not reuse a profile number or alter an installed recipe.

After the bounded AC-connected diagnostic, the separate **v32 laptop-probe**
profile adds a guided transition trial:

```sh
python3 tools/hardware_boot.py stage --laptop-probe-volume "$SRVROS_USB_UUID" --battery-transitions
tools/host-env.sh python3 tools/hardware_boot_smoke.py --probe-check
```

Start with AC connected and leave USB plugged in throughout. Follow the persistent
instructions to unplug AC and then reconnect it. Each phase needs three coherent
readings within 120 seconds; a missed phase saves an incomplete result and halts.
Successful retirement, save and unmount return automatically. Collect the exact
release/session and inspect `battery_transitions`, both event restorations and
attention items before claiming acceptance. Preserve the accepted v31 diagnostic
and ordinary desktop recovery. See the [transition contract](native-ec-runtime.md#guided-ac-transition-capture)
for sample validity, current signs and the distinction between VM and hardware evidence.

The separate **v40 laptop-probe** `--battery-desktop` profile runs the native
cached service alongside a RAM-only compositor study for one minute. Keep AC and
USB connected; no input is required and it returns automatically. The workspace
is checkpointed and parked during overlap; this profile does not use or replace
`battery-fs.img`. Use the native build, exact-stage `--probe-check`, install with
accepted recovery retained, and one-shot/collection sequence below. Require the
matching session's `battery_desktop` proof and clean offline filesystem checks.
VM input or generated redraws do not accept physical key/trackpad latency. See
[the capture contract](battery-service.md#ram-compositor-capture-v40). v39 is
reserved by the separate Pro Wi-Fi probe.

The separate **v38 laptop-probe** `--battery-filesystem` profile exercises an
isolated disposable filesystem image during battery sampling. Bounded native
acceptance is recorded for Air7,2; desktop/input coexistence remains pending.
Prepare a fresh `battery-fs.img` in this machine's `srvros-work`
directory with `python3 tools/battery_filesystem_image.py /your/mounted/volume/srvros-work/battery-fs.img`.
The tool exclusively creates a regular file; it refuses an existing path. Do not
replace a used image before collecting and archiving its associated session.
Then stage `--laptop-probe-volume "$SRVROS_USB_UUID" --battery-filesystem` and run
the exact-stage `tools/hardware_boot_smoke.py --probe-check` before installation.
Build `build/tests/exfat-driver` for post-return collection. Keep AC and USB
connected; the trial needs no input and returns automatically. Follow the
[isolation and recovery contract](battery-service.md#isolated-filesystem-image-trial-v38)
and retain both outer-volume preflight checks. Pro desktop v37 is a separate
profile; do not replace or renumber it when merging these staging changes.
With the selected partition unmounted, also run
`sudo python3 tools/check_exfat_allocation.py --uuid "$SRVROS_USB_UUID" --battery-image`
to reject a fragmented, aliased or incompletely initialized outer file before
reboot. This checks the outer extent; the kernel separately validates the inner
filesystem identity, marker and allocation graph before enabling its view.
A newly created file can still be fragmented; do not bypass this refusal. On
Air7,2 the first unused fixture occupied a one-cluster hole plus a larger run.
After archiving its bytes, retaining that unused allocation while writing a fresh
copy, then removing the temporary copy, produced an admissible contiguous extent.
Only apply such preparation to a disposable fixture whose bytes and lack of a
pending run have been verified; rerun both offline checks afterward. Used fixtures
must first be collected and archived. Never repair or relocate unrelated files to
make this diagnostic run.

The separate **v36 laptop-probe** `--battery-usb-write` profile adds bounded
scratch-data writes/flushes during battery sampling. It allocates and validates
a new 4096-byte scratch file before runtime, unmounts the workspace, and retains
only a private capability to that data extent. General USB write aliases stay
disabled. Use the same native build, exact-stage `--probe-check`, missing-workspace
rehearsal and automatic-return installation sequence. Collection must verify
both `battery_service` and `battery_usb_write`, including the saved scratch
payload; an incomplete report is failure. Keep AC/USB connected; no input is
requested. See [the scratch contract](battery-service.md#native-scratch-writeflush-overlap-capture-v36).
This does not accept concurrent filesystem metadata updates. The Pro11,2 branch
owns the separate v35 CPU-load proposal; do not reuse its profile number.

The separate **v34 laptop-probe** `--battery-usb-read` profile extends the service
trial with uncached reads of the validated, unmounted USB device while battery
sampling runs. It leaves USB writes revoked until clean retirement, verifies
each read against a baseline, and requires sampling progress inside storage
scopes. It is automatic; keep AC and USB connected. The same exact-stage
`--probe-check` rehearsal must verify native refusal and automatic return.
See [the read-overlap contract](battery-service.md#native-read-only-usb-overlap-capture-v34).
On collection require both `battery_service` and `battery_usb_read` evidence.
A missing final report remains failure. This does not accept concurrent writes
or human input responsiveness.

The **v33 laptop-probe** `--battery-service` profile runs a bounded automatic
cached-reader/start/stop test with AC and USB left connected. Follow the
[service guide](battery-service.md) and the same exact-stage/install/one-shot
sequence. New stages use the `-auto-return` recipe suffix, checkpoint/unmount
before risky runtime work and return on handled failures as well as success.
Full final logs are saved after normal retirement; contained faults retain the
pre-probe checkpoint and reset without touching the filesystem. Its
`battery_service` collection field does not accept desktop responsiveness or a
permanent background service.

Announce required human actions before rebooting. Use `--hold-on-failure` only
for an explicitly attended diagnostic. Existing installed recipes keep their
original behavior; restage to obtain automatic failure return. The guided v32
AC transition trial remains attended and must be announced in advance.

### Mounted Home battery boundary (Air diagnostic)

After the parked battery/filesystem captures, the explicit v48 `--battery-home`
profile keeps Home mounted under the battery owner's mount hold. It pauses
periodic log writes, takes fresh samples and retires the service before saving
and unmounting. It does not launch desktop apps or enable normal monitoring.
Use `stage --laptop-probe-volume "$SRVROS_USB_UUID" --battery-home`, then the
exact `--probe-check` and `--probe-check --probe-missing-workspace` rehearsals.
No input is required. Normal return or handled refusal saves and returns to
Ubuntu; uncertain live runtime state halts, with no filesystem cleanup/reset
claim. The exact Air firmware gates remain in force; unsupported models refuse.
Air7,2 release `71ab6b95892a9a8c` accepted this bounded no-client capture with
fresh samples, clean retirement, unchanged unrelated files and automatic return.
Desktop-session ownership and ordinary startup remain pending. See
[Home lifecycle](battery-home-lifecycle.md) for proof and remaining acceptance.
The subsequent v49 `--battery-home-session` capture adds explicit System-control
lifetimes and Text file work with Home held. It requires a fresh dedicated
`battery-study` directory as described in that guide, exact-stage VM validation,
and its own physical acceptance. The ordinary desktop recipe is unchanged.
Air7,2 release `fd6f6b9d397c339f` accepts the bounded v49 session with all five
file cycles, three service lifetimes and clean retirement/automatic return.
This does not enable normal startup or accept physical charging/gauge accuracy.
Use the collector containing the `7f1438d` session-identity fix; earlier v49
collection can mislabel the JSON session while leaving its saved logs intact.

### Air7,2 inherited Intel display observation

Use the separate [display capture guide](macbookair7-2-display-presentation.md#first-observation-implementation)
for `stage --laptop-probe-volume VOLUME_SERIAL --intel-display-capture`.
This unattended profile reads an exact hardware-gated register allowlist and
skips normal Intel initialization; it performs no GPU control writes. Run the
exact staged `hardware_boot_smoke.py --probe-check` and missing-workspace
negative rehearsal before the normal install/recovery/one-shot sequence below.
The report saves and returns automatically on a complete observation or handled
identity/access refusal, while refusal remains failed evidence. Failed save or
unmount halts. It needs no human input and does not exercise native page flips.

## 6. Install alongside Ubuntu and select one boot

The installer requires UEFI Ubuntu, a separate writable FAT ESP at `/boot/efi`,
GRUB tools, and Secure Boot disabled or unsupported. It verifies artifacts,
creates `EFI/srvros/<release>`, manages `/etc/grub.d/42_srvros`, regenerates GRUB
and retains a previous entry when available. It does not change the firmware
boot order or Ubuntu's default and does not reboot by itself.

Read the current host state before installing:

```sh
sudo cat /boot/efi/EFI/srvros/state.json  # Absent on a first installation.
sudo grub-editenv /boot/grub/grubenv list
cat /etc/default/grub
```

If `next_entry` already names a pending boot, reconcile it with the local run
record before replacing it. Do not assume an earlier test has returned merely
because the agent's conversation resumed.

On a first install there is no SrvrOS recovery release. On subsequent installs,
the old current becomes previous by default. If **previous already is the
accepted recovery**, add `--keep-previous` to retain it; that option fails on a
first install. Do not promote an untested current build over the last accepted
recovery. Keep an independently verified copy of accepted artifacts: future
installs can remove the obsolete previous release. ESP space must cover the new
payload plus 32 MiB; archive and verify unreferenced payloads before freeing any
space, never another OS loader or an active recovery entry.

```sh
sudo python3 tools/hardware_boot.py install --release "$SRVROS_RELEASE"
sudo grub-script-check /boot/grub/grub.cfg
```

Before arming a reboot, verify the expected simple Ubuntu return configuration:

```sh
sudo python3 - <<'PY'
from pathlib import Path
import sys
sys.path.insert(0, 'tools')
from hardware_test import check_ubuntu_default
check_ubuntu_default(Path('/etc/default/grub').read_text(),
                     Path('/boot/grub/grub.cfg').read_text())
print('Ubuntu default verified')
PY
```

A mismatch needs a host-specific boot plan; do not silently rewrite the default.
With reboot authorized, work saved and the flash drive attached:

```sh
sudo grub-reboot srvros-current
sudo grub-editenv /boot/grub/grubenv list
sync
sudo systemctl reboot -i
```

`-i` bypasses GNOME/user-session inhibitors. Use it only for the intended reboot.
GRUB consumes `next_entry=srvros-current` once, leaving Ubuntu for the following
boot. If a reboot is cancelled or rejected, clear the pending selection:

```sh
sudo grub-editenv /boot/grub/grubenv unset next_entry
```

A first boot can instead be selected manually from the GRUB menu. The helper is
not a macOS boot installer, and no raw USB image needs to be written over the
exFAT logging drive for this Ubuntu/GRUB workflow.

## 7. Test, return and collect

The desktop profile opens persistent Help instructions and has **no timed exit**.
Do the recorded tests; save screenshots with Command-Shift-3. Return through
SrvrOS → Return to console, check `USB unmounted=yes`, then type `reboot` at the
monitor. An unmount/write failure is not a successful exit. For a console
workspace use `workspace sync`, `workspace unmount`, then `reboot`.

The `srv>` monitor is not the userspace shell: `echo text > file` prints the
redirection literally. After `workspace shell`, require a prompt ending in `$`
before using shell redirection; if it stays at `srv>`, record the error and
check `workspace status`. For a monitor-only save check on a writable workspace,
use `write /work/srvros-work/console-test.txt test-text` followed by
`cat /work/srvros-work/console-test.txt`, then sync/unmount as above. Use a fresh
filename and verify its contents after returning to Ubuntu.


On a halt, photograph the complete diagnostics before manually restarting. After
Ubuntu returns, mount the same volume and reload its UUID/release from the local
record. Collect before preparing another run:

```sh
python3 tools/hardware_desktop.py --uuid "$SRVROS_USB_UUID" \
  --output "build/native-desktop-trials/$SRVROS_RELEASE/physical-after"
```

This verifies and copies session logs, not screenshots or documents. Copy the
relevant BMPs from `srvros-work/Screenshots` separately and verify their hashes.
A missing exit snapshot is flagged as an incomplete session, including when a
halt occurs before any failure text reaches USB. Match a new session's release
to the staged manifest, inspect `attention`, exit
status and device/sample-age fields, and record what the human actually heard or
felt. Old sessions are included in collection; their presence is not a pass for
the new build. No new session after a boot stall may mean failure before logging.
No agent resumes automatically after reboot merely because these scripts exist;
reopen its task and tell it Ubuntu has returned if it has not reconnected.

For an offline, read-only filesystem check, first finish collection, close open
Files/terminal views of the volume and unmount it:

```sh
make build/tests/exfat-driver
udisksctl unmount -b "$SRVROS_USB_PART"
sudo fsck.exfat -n "$SRVROS_USB_PART"
sudo python3 tools/check_exfat_allocation.py --uuid "$SRVROS_USB_UUID"
sudo python3 tools/check_exfat_allocation.py --uuid "$SRVROS_USB_UUID" --require-writable
udisksctl mount -b "$SRVROS_USB_PART"
```

Ubuntu may remove an automatically created mount directory when the volume is
unmounted. After remounting, resolve the current mountpoint again; scripts that
mount explicitly must recreate and verify their empty mount directory first.
Do not assume a path saved before unmount still exists.

Before a write trial, also require `--require-writable` to pass. This uses the
production importer to check write eligibility using mutation-refusing transport
callbacks and an `O_RDONLY` descriptor. A consistent allocation graph or sufficient headroom can still coexist with dirty
volume flags or conflicting boot records; those conditions must block staging a
write trial. This check does not clear flags or repair the volume.

Require successful results from all applicable checks. `fsck.exfat -n` alone can report
clean while the allocation bitmap contains orphaned clusters: this occurred on
the Air with exfatprogs 1.3.2. The additional helper runs the real SrvrOS
allocation checker with an `O_RDONLY` descriptor and no write/flush callbacks.
It verifies USB partition identity and refuses mounted volumes. Exit 0 means
the supported allocation graph passed, 1 means it failed, and 2 means it could
not be checked. Mount or capacity refusal is not a pass. This complements fsck;
it is not a complete filesystem certification or power-loss atomicity test.

Do not run repair flags automatically after a failed test. Preserve the failure
report and investigate the write path. For proven orphan allocations, first
preserve boot/FAT/all allocated clusters outside `build`, rehearse
`fsck.exfat -y -s` on a disposable copy, and verify every existing file's bytes and
the recovered `LOST+FOUND` contents. Recheck unchanged source media before any
explicit recovery. Never clear allocation bits merely to pass a scratch test.
The Air's [recovery record](machines/macbookair7-2.md#allocation-check-discrepancy--october-20-resolved)
does not authorize applying that repair to another machine's unexplained error.
The [exfatprogs rescue implementation](https://github.com/exfatprogs/exfatprogs/blob/1.3.2/fsck/fsck.c)
handles orphan recovery separately from ordinary read-only checking.

## 8. Unattended filesystem confidence tests

Once boot/input and the workspace work on that machine, use a fresh request:

```sh
python3 tools/hardware_test.py prepare --uuid "$SRVROS_USB_UUID" --stress
SRVROS_RUN=$(cat build/hardware-tests/latest)
SRVROS_RELEASE=$(cat build/hardware-boot/latest)
tools/host-env.sh python3 tools/hardware_test_smoke.py --release "$SRVROS_RELEASE"
# Record the printed run/release and preserve the accepted recovery first.
python3 tools/hardware_test.py run --run "$SRVROS_RUN"
# After returning to Ubuntu and remounting the drive:
python3 tools/hardware_test.py collect --run "$SRVROS_RUN"
```

`run` installs its own exact profile, arms GRUB and reboots immediately. Unlike
manual installation with `--keep-previous`, this launcher promotes the old
current to previous; independently preserve recovery first. Five successful
rounds save CRC-checked reports and return automatically. A failed/incomplete
round halts indefinitely for a photograph. `STARTED` without a valid `COMPLETE`
marker is incomplete, even if the machine returned automatically or a file exists.
Collection also checks retained file contents. These tests do not establish
physical key latency, right-click behavior or audible sound. See
[automated hardware tests](automated-hardware-tests.md).

The exact-release VM rehearsal uses disposable requests and a matching UUID;
the physical requests remain unused. Confirm its `autotest-cycle-result.json`
matches the intended release, and archive that evidence before another harness
run replaces it.

## 9. Agent handoff and integration contract

Use the [coordination guide](agent-coordination.md) alongside this prompt; publish
the new unit's bounded scope and dependencies before shared implementation.

Use this starting prompt, filling in the machine and the scope:

> Work on SrvrOS locally on this Ubuntu Mac. Read
> `docs/ubuntu-device-agent-setup.md`, `docs/machines/README.md`, this model's
> record, and `docs/apple-hardware-expansion-plan.md`. Confirm model, branch,
> source commit and attached USB UUID before making host changes. Develop on
> this device's branch and keep its record current. Preserve Ubuntu and the
> last accepted local recovery release. Reuse shared drivers and add only
> evidence-backed device profiles. Validate in disposable VMs, then perform
> authorized physical tests. Record each exact release and intended checks
> before reboot; collect logs/screenshots after return, including failures.
> Honor the user's existing sudo/reboot authorization and availability; do not
> assume another machine's permission, passwords, UUIDs or test results apply.
> Publish small reviewable changes with tests, device IDs and remaining limits.

The local agent owns its machine's inventory, boot/recovery state, diagnostics
and hardware acceptance. Shared input, filesystem, scheduler, UI and protocol
changes need coordination and regression on the original Air. Model-specific
success is not a pass for siblings. Prefer separate commits for a generic fix
and new device matching. Keep failed captures and document rollback/recovery;
never relabel an incomplete test as a pass to advance the milestone.

### Guided keyboard acceptance

Stage `hardware_boot.py stage --laptop-probe-volume "$SRVROS_USB_UUID"
--keyboard-capture` for the opt-in v28 guided trial. Rehearse with
`hardware_boot_smoke.py --probe-check --workspace-table gpt`; add
`--keyboard-fail` to exercise wrong-key recovery or `--keyboard-timeout` to
verify a saved deadline failure.
The screen prompts for lowercase, Shift, Caps Lock on/off, Backspace, Enter and
all four arrows. Each step has 90 seconds. Only keyboard input counts. Unexpected input repeats
the current prompt without resetting its deadline; a timeout records FAIL. Completed and timed-out trials save logs, flush/unmount and
return automatically if storage succeeds. Missing/failed storage still halts.
Use the built-in keyboard only for its acceptance. A successful VM rehearsal
or merely enumerating a keyboard is not physical typing acceptance.

### Retina desktop trial

For an explicit 2880x1800 framebuffer and a 1440x900 logical desktop, stage
`hardware_boot.py stage --desktop-volume "$SRVROS_USB_UUID" --desktop-scale 2`
(v29). Rehearse that exact payload with `hardware_boot_smoke.py --desktop-check
--workspace-table gpt`. This profile enables trackpad gestures and read-only
laptop diagnostics; it does not enable optional AML, audio or SMC probing.
The opening Help page displays pointer checks and keyboard-only exit instructions.
There is no deadline or automatic reboot. Save work, choose Return to console
(F10, End, Return), and type `reboot` only after `USB unmounted=yes`.

The `05ac:0262` trackpad candidate matches the captured vendor-HID interface 1,
endpoint 0x81/64-byte packets, interval 2. It uses an explicit Wellspring7 Type2
decoder and feature mode switch, separate from the Air0291 Type3 profile.
Synthetic protocol/transport tests do not accept physical gestures. Keep the
last accepted keyboard payload and collect the native session before proceeding.

### Prompted Ethernet cable checks

With `--desktop-network`, the hardware desktop opens the automated Terminal
trial. Connected diagnostics and report saving start automatically. Unplug only
the Ethernet cable when prompted, press Enter, then reconnect and press Enter at
the next prompt. Both gates wait indefinitely. Leave USB devices connected.
Reports are saved in Home (`network-before.txt`, `network-down.txt`,
`network-after.txt`, sequence state in `network-trial.txt`). Inspect statuses,
HTTP responses and System/Network Utility behavior; completion alone is not a
pass. The final screen gives the clean console-return and reboot instructions.


### Automatic Text and battery overlap

The captured Air7,2 can use the opt-in v41 `--battery-text` recipe after local
validation and exact-stage rehearsal. It runs a one-minute RAM Text editing
script with cached battery sampling, then saves and returns automatically. No
human input is needed; leave keys/trackpad alone and keep AC/USB attached. The
collector requires exact editing and retirement proof, not merely a reboot.
Follow the [battery capture contract](battery-service.md#native-automatic-text-capture-v41)
and retain the accepted desktop recovery. Other models must retain their native
refusal until independently matched and accepted.

### Automatic battery Start/Stop study

The captured Air7,2 can stage v44 with `--laptop-probe-volume <local-volume-id>
--battery-controls`. Build the native battery kernel and matched userspace first,
then follow the same exact-stage rehearsal, recovery preservation, run record and
one-shot boot sequence. This is unattended: keep AC/USB connected and leave input
alone. System starts, samples and stops twice; the outer workspace stays parked.
The capture saves logs and returns automatically, including handled failures.
A contained fault can return without final logs and must be recorded as incomplete.
Collect the matching `battery_controls` proof and verify unchanged prior USB files
and offline allocation before accepting the run. v44 does not replace or use the
old disposable filesystem image. See the [control contract](battery-service.md#scoped-asynchronous-controls-in-development).
Ordinary desktop battery startup and other models' native gates remain unchanged.


### Automatic parked battery query capture

The reference Air7,2 agent may stage `--laptop-probe-volume <this-host-volume-id>
--battery-query` after building `acpi-battery-kernel`. This v45 profile requires
an existing workspace and automatic return; it cannot be staged with hold-on-failure.
Follow the normal exact-stage VM, recovery, saved run record, install and one-shot
boot sequence above. No typing, AC change or other human action is required.
It waits up to 30 seconds for a natural unsupported EC query while USB is parked,
then retires and saves before returning. A no-event run is not exercised, not a
pass. A contained fault may reset without a final report; collect and treat that
as incomplete/failure. Require the collector's `battery_query` proof plus USB
preservation/offline checks before physical acceptance. Ordinary startup remains
off; other models must not reuse the Air firmware gate or acceptance.


## Parked SMBus host event capture (Air7,2 v46)

After the query-refusal baseline, the explicit `--battery-smbus` staging option
adds bounded natural host-controller event handling while the outer USB volume
is parked. See the [ownership and proof contract](battery-smbus-events.md#parked-native-capture-v46).
It is automatic and has no human interaction. Use this unit's UUID, exact native
stage refusal/save/return and missing-workspace VM checks, recovery copies and
normal preflight/collection sequence. The collector's `battery_smbus` field must
be present and valid; a quick reset or start log alone is not a pass. Physical
gauge accuracy, mounted Home and ordinary startup remain separate acceptance.
This profile adds no other machine's firmware gate or accepted capability.

Air7,2 release `a1451825851dc5f0` accepted natural completion events, fresh
sampling, clean retirement and saved automatic return with preserved files and
clean offline allocation. No alarms occurred; do not count an absent alarm as
acknowledgement or cache-invalidation acceptance. Keep event counts and physical
accuracy limits in the machine record rather than promoting all VM cases to
hardware passes.

## Parked SMBus with Text/file activity (Air7,2 v47, Air6,1 v64)

The separate `--battery-smbus-files` recipe uses the native diagnostic kernel,
automatic return, and a fresh exclusive `battery-fs.img`. Follow the image
preparation, exact-stage and backup steps above; preserve the prior diagnostic
image before replacing it. See the [ownership contract](battery-smbus-events.md#parked-smbustextfile-capture-v47).
Collect `battery_smbus_files`, including `image_verified`, and independently
check outer-file preservation, both filesystems/allocation, and Ubuntu recovery.
A valid v46 receipt does not accept v47. No physical interaction is required;
missing completion, interrupted work, event-limit failure or quick reset is not
a pass. Ordinary mounted Home and automatic battery startup stay off.

For the captured Air6,1, build `acpi-air61-battery-kernel` and add
`--battery-air61` to the `--battery-smbus-files` laptop probe command. This selects
the separate v64 recipe and exact Air6,1 gate. Follow the same fresh-image and
return checks; see the [Air6,1 audit](macbookair6-1-battery.md#bounded-usb-file-coexistence-candidate-v64).
Bounded Air6,1 exclusive-image coexistence is accepted on release `fc1d1f4c45d30252`;
ordinary mounted Home and startup remain unaccepted.

### Automatic continuous Home battery trial

For the reference Air's explicit continuous desktop trial, build both the normal
image and native diagnostic kernel, then stage with
`python3 tools/hardware_boot.py stage --laptop-probe-volume YOUR_VOLUME --battery-home-desktop`.
This selects v51 and automatic return. Use the normal exact-stage VM, durable
payload/evidence backup, verified install and one-shot Ubuntu recovery sequence
above. The separate Q35 capture fixture validates the positive path; exact-stage
VM rehearsal must refuse native hardware ownership and return cleanly.

The run needs no input. It opens ordinary Home/Text for three minutes while the
battery service and periodic logging run, saves a Home/Screenshots BMP, retires
all inherited clients and firmware ownership, saves `exit.log`, unmounts and
returns. Existing Home files and preferences must be preserved. No fresh
`battery-study` directory is needed. Allow several minutes for boot, screenshot
I/O and retirement. Only unresolved live ownership may halt; a clean refusal
returns automatically and is not a pass.

Collect the matching session before another run. Require the strict
`battery_home_desktop_records.check_capture` result plus the new screenshot,
source/release identity, prior-file hashes and offline filesystem checks.
Physical typing and AC/gauge accuracy remain separate attended acceptance.
See [the Home lifecycle contract](battery-home-lifecycle.md#explicit-automatic-home-capture-v51).


The reference Air7,2 accepted v51 release `8666698f5e5d4ed5` with a complete
201-second native session, periodic/final logs, screenshot and clean filesystem
retirement. This accepts the explicit automatic workload on that unit only;
ordinary startup, attended AC transitions and gauge accuracy remain separate.

### Attended Home AC transition capture

For the next battery/indicator checkpoint, stage
`python3 tools/hardware_boot.py stage --laptop-probe-volume YOUR_VOLUME --battery-home-transitions`.
This is v52, separate from v51's unattended idle capture. Validate the host and
VM transition/refusal cases, then rehearse the exact native stage with
`tools/host-env.sh python3 tools/hardware_boot_smoke.py --probe-check` and
`--probe-check --probe-missing-workspace`. Preserve recovery and save the normal
run record before install/one-shot reboot.

**Tell the user this test needs AC unplug/reconnect before triggering reboot.**
Keep the designated USB connected throughout. Start on AC; follow the desktop's
three prompts (connected, unplugged, reconnected). Each phase waits for three
fresh readings, saves a screenshot, then advances. Each prompt has a two-minute
limit; no 15-second photo window is involved. Successful or safely retired
incomplete trials return to Ubuntu automatically. Uncertain live ownership
retains the mount and halts visibly.

Collect the matching new session first. Require `battery_home_transitions` proof,
all four logs and all three verified screenshots, source/release identity,
retirement order, prior-file preservation and offline filesystem/allocation
checks. A missing image or timeout is incomplete evidence. The saved indicator
and AC/current changes establish transition behavior only, not calibrated gauge
accuracy. See the [v52 contract](battery-home-lifecycle.md#guided-home-ac-transitions-v52).

### Air6,1 short mounted Home trial

After accepted exclusive-image coexistence, the explicit Air6,1 v65 command is
`stage --laptop-probe-volume <this-unit-uuid> --battery-air61 --battery-home`.
Build `acpi-air61-battery-kernel`, rehearse the exact stage with `--probe-check`
and the actual partition table, and retain recovery. It holds normal Home during
short sampling without desktop clients. Normal completion/refusal saves and
returns; uncertain runtime faults halt with Home retained and never reset mounted
storage. Keep AC/USB connected. Follow the [Air6,1 audit](macbookair6-1-battery.md#explicit-mounted-home-candidate-v65)
and collect `battery_home` plus file/allocation proof before another trial.
Short mounted sampling is accepted below; ordinary battery startup remains off.


Air6,1 v65 release `30b0d713f1a9ed55` completed the short mounted Home trial
on October 23 (session `00065e8b198ee6ba-00`): three fresh samples, 45 events,
clean retirement/release, preserved prior file contents and clean offline
allocation. This accepts that bounded no-client diagnostic only; ordinary
Air6,1 desktop battery startup remains off. See the [unit record](machines/macbookair6-1.md).


### Air6,1 bounded Home controls and Text trial

After collecting the short mounted trial, use
`stage --laptop-probe-volume <this-unit-uuid> --battery-air61 --battery-home-session`
for v66. It uses the Air6,1 kernel and the existing bounded generated Home
session: three service lifetimes, five control requests and 60 edits/five Text
file cycles. Create a fresh `battery-study` directory at the workspace volume
root after preserving all prior files; refuse an existing directory rather than
overwriting a previous study. Rehearse the exact GPT stage and missing-workspace
path. Keep AC and USB connected; no input or charger changes are required.
Normal completion or checked refusal saves/unmounts/returns, while uncertain
runtime ownership halts with the mount retained. Collect the strict
`battery_home_session` proof and exact saved `text-1.txt` through `text-5.txt`
contents (`AA`), prior-file hashes and offline allocation before another trial.
Ordinary desktop startup and continuous battery admission remain disabled.

### Air7,2 inherited display backing study

After the first versioned display observation, the separate
`--intel-backing-capture` profile adds a bounded read-only fence/GGTT study. Use
it alone with `stage --laptop-probe-volume VOLUME_SERIAL`, then run the exact-stage
`--probe-check` and `--probe-check --probe-missing-workspace` rehearsals. Follow
the same durable recovery, one-shot boot, collection and offline integrity
sequence. No tester input is required; handled refusal returns after successful
save/unmount, while persistence failure halts. Inspect the collector's
`intel_display_backing` result, not just automatic Ubuntu return. See the
[display backing contract](macbookair7-2-display-presentation.md#bounded-backing-readout-implementation).
This diagnostic grants no display or buffer ownership.

### Air7,2 scanout lifetime trial

The opt-in `--intel-lifetime-capture` stage exercises private PMM buffers and
shadow publication after the accepted read-only backing prerequisites. No human
input is needed. Follow exact-stage VM, durable payload/recovery, run-record and
one-shot procedures above. Collect `intel_scanout_lifetime` plus full display/
backing receipts, preserve prior USB files and run all offline integrity checks
on return. Three injected faults deliberately retain six private buffers until
reboot; their exact accounting is required, not an unexpected failure to ignore.
The separate `--intel-lifetime-fixture` stage is synthetic QEMU evidence and
cannot replace a native trial. Neither profile enables physical flips. See the
[scanout buffer contract](scanout-buffer-lifetime.md).

### Air7,2 DMA-state observation

The isolated [read-only DMA capture](macbookair7-2-dma-observation.md) uses
`--intel-dma-capture` with this unit's workspace serial. It saves two bounded
VT-d status snapshots and automatically returns after clean save/unmount, with
no tester input. It does not enable mappings or DMA/scanout authority. Run its
exact-stage Q35 refusal/save/return and missing-workspace checks before native
installation; collect the matching release plus all display/backing/DMA receipts.
Other Mac profiles are not admitted by this capture.

### Air6,1 opt-in checked ECAM/census trial

The separate AP diagnostic **v5 hfw** profile uses the complete explicit flag set:

```sh
tools/host-env.sh make kernel initramfs ap-probe-kernel usb-image
python3 tools/hardware_boot.py stage --laptop-probe-volume YOUR_VOLUME --haswell-firmware-capture --haswell-cache-context --haswell-alias-context --haswell-alias-preinit --haswell-ecam-boot
tools/host-env.sh python3 tools/hardware_boot_smoke.py --probe-check --workspace-table gpt
```

Use this unit's UUID and actual partition table, retain recovery and follow the
saved run/install/one-shot/collection sequence above. This explicitly changes
only the diagnostic boot's ECAM CPU mapping before PCI; ordinary boot and v1–v4
remain unchanged. The native fresh gate must admit prepare/handoff and checked
one-use PCI adoption. Clean foreign refusal saves failure and returns; uncertain
publication/adoption stops visibly before PCI/USB. Photograph a terminal screen
and restart into Ubuntu if that occurs. No input is needed otherwise; keep AC
and USB connected. Require same-session complete `ecam.log` and `exit.log`, a
non-null completed `ecam_boot` collection proof, offline allocation/file checks
and automatic Ubuntu return. A Q35 refusal pass cannot accept the native mapper,
full native census, VT-d resource/alias admission or device ownership. See the
[exact-unit mapping contract](macbookair6-1-ecam-mapping-design.md).


For a v5 pre-PCI terminal halt, capture the entire diagnostic screen. It now
includes first-failed stage/reason, prepared/handoff/last-good and rejected clock
samples, elapsed validity, available raw expected/observed values and fresh-gate
context. The later display timestamp is labelled separately. A missing detail
flag is unavailable evidence, not a match. Restart into Ubuntu and collect the
recorded run before staging again; absence of USB receipts remains failure.
No deadline, word/census/log cap, strict comparison or source gate is relaxed by
these diagnostics.


## Air6,1 window-only qualifier (v6)

After the exact-unit boot ECAM/root baseline, stage `--laptop-probe-volume
<local-volume-id> --haswell-firmware-capture --haswell-cache-context
--haswell-alias-context --haswell-alias-preinit --haswell-ecam-boot
--haswell-window` against matched AP/userspace artifacts. Follow the existing
exact-stage VM, recovery, run-record, preflight and one-shot collection sequence.
Keep AC/USB connected and leave input alone. The guest shows progress, qualifies
mapping and retirement without target loads, saves and returns automatically on
clean outcomes. Poison retains the window resources and halts before user init;
photograph the complete screen and restart Ubuntu. Require matching window.log,
ecam.log and exit.log with strict collection and offline USB integrity before
acceptance. See the [window contract](macbookair6-1-vtd-read-window-design.md).
No register read, write, DMA policy or sibling acceptance follows from v6.

### Air7,2 isolated display-HDA requester trial

The separate [cooperative HDA policy](intel-display-hda-ownership.md) stages with
`--intel-hda-owner-trial`. It exercises only the exact Air7,2 display-audio PCI
command16 bus-master inhibit/restore under an explicit firmware submission
assumption. It is not ordinary audio setup or GPU memory ownership. Follow the
same exact-stage VM/install/run/collection sequence; volume1%, no input or audio
playback, automatic safe return, retained uncertainty halts. Keep the accepted
read-only `--intel-hda-capture` image and its evidence separate. The
[unit record](machines/macbookair7-2.md) owns current physical acceptance.

Successful `intel-hda-owner-phase:` rows include `reason=0`; collection must use
host classifier `619961ea` or later so these exact complete headers are not
mistaken for failures by the generic `reason=` rule. Full native/checkpoint/raw
controller proof remains mandatory; do not filter all reason lines or discard
an original collection when correcting host classification. Preserve raw hashes
and explicitly record offline reclassification separately from a hardware rerun.

### Air6,1 two-pass zero-target-load qualification

This v7 profile is separate from the accepted v6 single-window trial. It uses
`make air61-read-kernel` and the explicit stage options below, together with the
normal matched build/core and exact-stage VM checks:

```sh
python3 tools/hardware_boot.py stage --laptop-probe-volume "$SRVROS_USB_UUID" \
  --haswell-firmware-capture --haswell-cache-context --haswell-alias-context \
  --haswell-alias-preinit --haswell-ecam-boot --haswell-read-qualification
```

The dedicated ELF refuses other profiles and omits the old single-window
backend. Before user init, it captures the existing source census and executes
two fresh A-preseeded mapping/retirement lifetimes with twelve guarded markers
each and **zero target loads/writes**. Both retain their original 100 ms and
65536-word limits; the measured marker gap remains 20–100 ms including teardown
and fresh preparation. First-touch of next-pass private RAM is charged to
pass zero, with per-page clock/root guards, before its census. Pass one still
performs its complete first-touch/census work. No timer reset or work exclusion
is permitted.

Visible boot progress requires no input. After clean retirement, the ordinary
logger is quiesced and the bounded R1/Z1 receipt is saved to `window.log`, beside
`ecam.log` and the independent source/alias proof and saved references in
`exit.log`. `hardware_air61_read_qualification.read_result` checks all three
matching files and the session/epoch/root/profile bindings. It preserves exact
raw comparisons inside and between both claims. Only the already existing
source-to-claim one-way hardware A/D relation is allowed between distinct
initial-source and claim epochs; every changed raw word is retained explicitly.
It never authorizes register loads or device ownership.

Use the normal verified recovery, prior-file hashes, offline allocation,
on-disk run record, one-shot boot and automatic collection procedure. Keep AC
and the designated USB connected. A safely refused trial saves an incomplete
report and returns to Ubuntu. Uncertain ownership halts visibly before USB/user
reuse; photograph it and restart Ubuntu. A halt, missing receipt, missing saved
reference or missing whole-trial completion is a failure or incomplete evidence.
No native acceptance is inferred from host/VM fixtures.

### Air7,2 isolated BCS reset and preservation

The separate [BCS-only reset contract](intel-bcs-reset.md) adds
`--intel-bcs-reset-trial` and `build/intel-bcs-reset/srvros.elf`. This is an
explicit diagnostic, with physical acceptance tracked in the
[actual unit record](machines/macbookair7-2.md#guarded-requester-snapshot-candidate-ready-for-hardware).
Do not infer sibling support or memory/cache/backing ownership from it.

```sh
make -j2 all test-intel-bcs-native build/intel-bcs-reset/srvros.elf
python3 tools/hardware_boot.py stage --laptop-probe-volume "$SRVROS_USB_UUID" \
  --intel-bcs-reset-trial
python3 tools/hardware_boot_smoke.py --probe-check --workspace-table mbr
python3 tools/hardware_boot_smoke.py --probe-check --probe-missing-workspace \
  --workspace-table mbr
```

Use the actual volume/partition table and the full exact-stage, inventory,
offline filesystem, recovery, durable backup and one-shot procedure above.
Validate the compiled native MMIO/mapping bindings and saved-log bound; host
callbacks alone do not check the native register pointers. This image alone
links the reset core and a distinct firmware request/exact recipe. Older images
and ordinary startup cannot enter it. GDRST stores select only the BCS domain;
pre/post engines, display readers, HDA config and both software epochs must bind.
No inherited allocation is freed and no translation/cache/scanout writer is added.

Keep volume at1%, playback disabled. Instructions/progress are automatic and no
typing is needed. Safe saved/unmounted outcomes return to Ubuntu. Uncertain
stores, failed preservation or unsafe persistence halt visibly; photograph the
screen and restart manually. Collect the exact new session with the strict
BCS/preservation, wake/native-UC and preflight-checkpoint proofs before another
run. A halt, missing receipt or refusal is incomplete evidence, never a pass.


### Explicit screenshot write-admission timing

The existing `--capture-write-timing` stress-only flag also retains fixed-storage
admission companions for each exact kernel-identified screenshot worker. The
scheduler records each wait's complete blocked/READY/running wall partition and
all overlapping outermost I/O scopes; nested scopes do not double-count. Per-PID
totals and the worst wait's longest overlapping owner survive worker retirement.
Stable thread identity, PID, syscall and scope/overlap clocks are correlation
evidence, not a grant of I/O eligibility or a complete trace of foreign operations.
Hooks allocate and print nothing. There are at most eight active observations;
missing, unfinished, invalid or overflowing evidence fails strict collection.
Ordinary boot remains disabled and original recipes/configuration hashes remain
unchanged. `capture_gate_timing` validates companions against the selected final
raw-write snapshot; completed gates must fit the enclosing raw gate spans.

The next native run must retain all three exact BMP byte/write records and these
companions in addition to the unchanged1800-second PCM, USB readback/receipt,
three-screenshot,500ms loop,10s lifecycle, ownership and retirement requirements.
This diagnostic alone accepts no latency fix, allocation shortcut, scheduler
policy change or sibling hardware support.


The explicit screenshot-write diagnostic also records `SYS_SYNC` file-sync and
parent-device-flush wall phases in fixed per-PID storage (eight slots, retained
until reboot). Each PID keeps aggregates and its slowest completed call, with
separate existing BOT callback/event-dispatch/resume/service observations for
both phases. `sync-usb-timing` is a distinct record prefix, preserving legacy
logger/comparison parsing. `sync_timing` requires final complete records, exact
phase partitions, valid USB event coverage, and zero conflicts/drops/errors.
Incomplete or unavailable tracing does not alter synchronization; it invalidates
the observation. No extra transfers, allocations, console writes or yields occur
in measured hooks. Global barriers still execute after file-sync failure, and
all dirty live contents are still visited by the unchanged synchronization path.
These are software wall intervals; event observation is not hardware completion,
READY time can overlap ownership, and no record alone authorizes skipping work.

Periodic sync checkpoints print only per-PID counters. Complete worst-call and
USB phase rows are emitted at the final exit checkpoint, from retained fixed
kernel metadata. This avoids repeatedly evicting app lifecycle receipts from the
unchanged64KiB bootlog tail. Final collection still requires every sync/USB row
and all original application timing/ownership receipts; no UART fragments are
reconstructed and no deadline, log capacity or completion check is relaxed.

Global-sync observation uses one auxiliary USB timing slot independent of the
legacy logger/comparison slot. Starting or ending either leaves its peer intact;
a nested begin in the same slot refuses. Both consume one captured callback and
one controller metadata sample, with independent validity/overflow accounting.
This permits observation across legitimate diagnostic-scope overlap without
ending a foreign trace, issuing extra transfers or changing transport ownership.


The explicit sync-phase diagnostic also retains each phase's slowest CSW callback
with command opcode/size and its exact software event/resume/service clocks,
plus wall time in existing BOT scheduler checkpoints. `sync-usb-command` is
final-only, fixed metadata and logs no addresses or payloads. The strict sync
parser requires these rows, their agreement with the CSW maximum, phase bounds,
service coverage and a disjoint callback/checkpoint wall sum within the phase.
Checkpoint observation calls the existing scheduler checkpoint exactly once;
it does not add a yield, grant eligibility or change transfer policy. Time
outside callbacks/checkpoints remains unassigned, and software event timestamps
must not be described as device completion or CPU time.

### Air7,2 read-only cold-takeover preflight

Use `--intel-takeover-preflight` with the actual local `--laptop-probe-volume`
UUID. This dedicated image samples all five RESET_CTRL registers and GDRST
after a fresh completion census. It adds no reset, PTE or managed-memory writer.
Follow the [preflight contract](intel-takeover-preflight.md) and the same exact-stage
VM, independent payload/evidence backup, recovery, run-record and one-shot
workflow above. Keep volume at 1%. No human input is required: safe durable
save/unmount outcomes return automatically; uncertain ownership or failed
persistence halts visibly. Collect the matching release before preparing another
run; a stable sampled quiescence bit alone is not hardware or GGTT ownership.

### Air7,2 all-engine prepare/hold/cancel trial

Use the separate `--intel-engine-prepare` profile with the local workspace UUID.
The [engine-preparation contract](intel-engine-prepare.md) describes its exact
five request/cancel controls, preserved readers and retained-uncertainty policy.
Use the same exact-stage VM, durable backup, recovery, run-record and one-shot
workflow. Keep volume at1%. The automated test needs no input and returns after
safe durable save/unmount; uncertain ownership or failed persistence halts visibly.
A passing trial does not grant managed GPU memory or native tear-free rendering.

### Isolated fixed-file storage control

For the separate bounded filesystem/direct-extent comparison, use the ordinary
matched kernel and `--laptop-probe-volume <this-unit-UUID>
--storage-only-capture`, then the usual exact-stage `hardware_boot_smoke.py
--probe-check --workspace-table gpt`, verified recovery/install, saved run record,
one-shot and matching collection sequence. The guest needs no input and plays
brief1% boundary cues outside storage timing. See the
[comparison contract](storage-only-comparison.md) for twelve samples,180second
bound, strict receipt/byte/allocation checks and terminal quarantine on uncertain
I/O. This is a separate control, not a replacement for the combined stress trial.

The separate v2 attribution trial adds `--storage-command-trace` to that same
explicit storage-only stage command. Rehearse the exact GPT/MBR layout and require
version 2, all role masks/rows, exact command/status sums and the bounded wire
receipt, alongside every original sample, byte, lease and offline filesystem
check. It retains the original twelve writes/six pairs, 180-second bound and 1%
boundary cues. No controller policy, limit or integrity shortcut is enabled.

The separate v3 full-field trial uses `--storage-metadata-trace` with the same
storage-only command. Require version 3, twelve complete metadata rows, all role
and first-difference companions, and every original byte/lease/retirement check.
It reads the complete old sidecar, with that extra diagnostic cost charged to
the sample's proof role; compare directory-update reads separately. Keep the
same exact-stage, recovery, preflight, one-shot and matching collection sequence.
The [comparison contract](storage-only-comparison.md) defines the fields, strict
receipt bounds and private-directory END fallback. This does not change v1/v2
recipes, ordinary metadata restoration, power policy or limits.

### Original-owner entry/reset/requester diagnostic

The separate [v27 composition](intel-entry-requester.md) uses
`--intel-entry-requester --laptop-probe-volume <this-unit-UUID>` with the exact
23-token recipe and its own image/pre-init marker. It is an unattended, silent
diagnostic; retain volume at 1%. Follow the same immutable exact-stage VM,
installation, one-shot and collection sequence above. New-image completion is
`intel_entry_requester`; old standalone requester/reset results stay separate.
Local qualification and native acceptance are independent. Safe saved/unmounted
outcomes return to Ubuntu; retained ownership or unsafe persistence halts.
No memory grant, GPU PTE or native tear-free acceptance follows from this test.

### Separate original nonzero-geometry reset

The [v28 protocol](intel-nonzero-reset.md) uses its own
`--intel-nonzero-reset --laptop-probe-volume <this-unit-UUID>` image and exact
15-token recipe. It accepts only the original completed kind1 entry/post-census
under the same HDA/GT owner, maintains readiness through BCS8 reset and checks
strict whole-vector preservation/reset-default postconditions before return.
The old zero-geometry guard remains unchanged. It stops before requester/claim
and memory transfer; all original deadlines remain. The distinct collector
field is `intel_nonzero_reset`. Native acceptance requires this unit's matching
complete evidence. Safe saved outcomes return automatically; retained uncertainty
or unsafe persistence halts visibly. No human input is required for this trial.

Air7,2 source `2efa8028` / release `562d35107d14e298` now has one accepted
native v28 lifetime with strict reset-default geometry, preservation, clean
retirement and offline return integrity. Preparation is 94,051/100,000 us.
Four generic nested-capability attention rows are retained; acceptance uses the
dedicated strict native result and full lifecycle, not an empty generic alert
list. This does not accept re-arm/requester/managed backing or a sibling device.
Main `9a8d2377` integrated after collection has affected local checks only;
the installed physical payload and its acceptance remain frozen.

### Original live nonzero post-reset source

The separate [v29 source-binding image](intel-nonzero-source.md) uses
`--intel-nonzero-source --laptop-probe-volume LOCAL_UUID`, an exact 15-token
recipe and its own pre-init/collector. It adds six read-only original-candidate
GGTT loads as a registered child before reset return, sharing the original
preparation 100 ms and GT 300 ms origins. It adds no ownership/managed-memory
permission. Use the same unattended, silent 1% exact-stage and recovery flow;
collect `intel_nonzero_source` and full media/retirement evidence afterward.
Safe saved results return automatically; uncertain state halts visibly.

Air7,2 v29 frozen `a9418c83` / release `451cd4d6a9f36faa` is locally qualified,
including exact staged EFI/MBR refusal/persistence/automatic return and
missing-workspace halt. Its matching native session safely refuses an original
kind 2/epoch 0 already-disabled zero-geometry source before reset admission or
GGTT reads, with clean retirement and media/recovery checks. This is incomplete,
not source-read/timing acceptance. Require both source-child completion and
enclosing reset/retirement plus media integrity; never promote a partial child
or VM receipt to native ownership. Installed v29, accepted v28 and recovery stay
available; no reboot is armed. See the [strict result](intel-nonzero-source.md#native-result-already-disabled-source-safely-refused).

### Original state-aware startup source

The separate [v30 protocol](intel-startup-source.md) uses
`--intel-startup-source --laptop-probe-volume LOCAL_UUID`, an exact 15-token
recipe, own firmware/pre-init and collector `intel_startup_source`. It selects
only the actual original enabled/nonzero or disabled/zero entry and binds its
route/epochs through reset, preservation and six read-only GGTT DWORDs before
return. Old v28/v29 and zero-geometry gates remain unchanged. Follow the same
immutable exact-stage VM, independent banks, offline media/recovery, recorded
one-shot and matching collection workflow. Keep volume 1%; no input is required.
Safe durable save/unmount results return automatically; uncertainty halts visibly.
Require both source and enclosing reset/retirement, strict route and checkpoint
identity, and complete media evidence. Acceptance is independent for each route;
VM completion or safe refusal accepts neither native route.

Air7,2 frozen `82dd3da8` / `327a401a69ca3855` is locally hardware-ready after the
35-image/core, fatal sanitizer/two-route, native object/receipt/replay and exact
EFI/MBR VM gates plus host/media/recovery checks. Its matching native run now
accepts one original already-disabled kind 2 reset/source lifetime: preparation
97,434/100,000 us, six original GGTT DWORDs in 3,456 us, full preservation and
clean retirement/media/recovery. Collector `c0dcda2e` fixes v30 shared census
dispatch; exact unchanged logs and original errors are sealed. Current is v30;
no reboot is armed. Enabled-route acceptance stays pending. See the
[native result](intel-startup-source.md#native-result-original-already-disabled-route-accepted). This unit
retired only the unreferenced d260 EFI duplicate after full durable/evidence and
boot-reference equality checks; do not generalize that cleanup to another host.
Current, recovery, known GUI and latest accepted reset remain installed.


### Original-source private buffers

The separate [v31 contract](intel-startup-buffers.md) stages with
`--intel-startup-buffers --laptop-probe-volume LOCAL_UUID`. Its dedicated image,
firmware request, exact 15-token `startup-buffers-v1` recipe, own pre-init and
`intel_startup_buffers` collector bind two private full padded RAM holds to the
actual original live source, then retain RAM through outer retirement. Old raw
v28/v29/v30 receivers refuse it. The full collector saves raw bytes and validates
the new envelope before its internal shared-schema parsing; it never exports
v30 acceptance for a v31 run.

Air7,2 release `c154f8b4a6534d11` is locally qualified and independently banked,
not installed or armed. Runtime `876b500e` and host staging fix `7c3a7531` have
separate recorded qualification sources, with every runtime image hash equal.
Native v31 timing remains pending. Require complete source/reset/outer return,
full buffer patterns and release accounting, preserved readers/HDA/aliases and
media integrity; no partial child, safe refusal or VM result supplies acceptance.
Keep volume 1%, guest progress and automatic saved/unmounted safe return. Retained
uncertainty halts visibly; no interactive input is required. This still grants
no GPU interval, PTE store or managed GPU page.

On this reference host only, the unreferenced unaccepted v29 451c EFI duplicate
was retired after byte-identical durable payload, sealed refusal evidence and
boot-reference verification to provide candidate plus 32 MiB capacity. Current
accepted 327a, recovery, GUI and other protected payloads remain installed;
451c and the earlier d260 remain banked. Consult current state before using an
older helper that assumes every historical diagnostic still has an EFI copy.


Air7,2's subsequent [v31 native return](machines/macbookair7-2.md#native-v31-original-source-private-buffers-accepted)
accepts one original already-disabled route on c154: full buffer holds through
outer retirement, pattern verification and exactly-once release, within original
limits. Current is now c154, accepted prior327a and recovery9aa8 remain installed;
1,497 files/155 sessions and offline media/recovery verify. Raw evidence and proof
are separately banked; no reboot is armed. Enabled route, managed GPU mapping and
native tear-free remain pending. Use the existing checked internal schema view
for supplementary shared decoders; never relabel raw v31 as a legacy receipt.

The subsequent [v32 source-bound transfer profile](intel-startup-transfer.md)
uses `--intel-startup-transfer --laptop-probe-volume LOCAL_UUID`, its own image,
firmware request, exact 15-token recipe/pre-init and `intel_startup_transfer`
collector. It tests provider-facing ownership lifetime inside the original
source, with native transfer refused before provider/clock/arena activity.
Positive model providers are not native authority. Do not install until the
unit's matching host/image/VM/media/recovery checkpoint says hardware-ready.


Air7,2 source `f638ae7c` / release `8d0181c0ed0a4708` now accepts one native
v32 original kind 2 [registered source-transfer lifetime](intel-startup-transfer.md#native-original-kind-2-lifetime-accepted):
known authority refusal/check/close in45 us, preparation97,996/100,000 us,
complete source/buffer/root preservation and retirement, four padded patterns
and exactly-once2,712-page release. All1,497 prior files preserve apart from
expected metadata; three logs yield1,500files/156sessions. Raw/strict proof,
offline media/recovery/default and consumed one-shot pass. Current8d01,
acceptedc154/prior327a and recovery retained; USB unmounted, no reboot armed.
Zero transfer provider/clock/arena/PTE activity does not imply zero enclosing
wake/reset stores. Enabled route, repeatability and actual interval ownership
remain open; all255 obligations/0assurances/0managed GPU pages. No native
tear-free acceptance. Next integrate deferred main, then resolve hardware
ownership witnesses before a GPU writer; no unchanged refusal retry is needed.


The separate [v33 maintained source requester](intel-source-requester.md) uses
`--intel-source-requester --laptop-probe-volume LOCAL_UUID`, its own image,
firmware request, exact15-token recipe/pre-init and `intel_source_requester`
receiver. Its inhibited child remains nested beneath the actual source and both
RAM holds through verified Command restoration and the closing full hardware
guard. It adds only the exact PCI Command-halfword operation; no GPU mapping or
completion assurance follows. Old recipes/receivers stay distinct. Air7,2 frozen
source `a7c84ce5` / release `6f8fea336425b123` passes its full local/VM/media/
recovery gate and now accepts one native kind 1 enabled-entry control lifetime:
PCI7→3→3→7, full closing guard/retirement and98,884/100,000 us preparation.
Raw/strict/media/recovery proofs are banked;1,503files/157sessions verify.
No reboot is armed. Disabledv33 entry, pending-drain behavior, repeatability
and all actual memory/completion/tear-free grants remain unaccepted.
Use the [unit checkpoint](machines/macbookair7-2.md#active-implementation-maintained-source-requester)
and recheck local run/media/recovery state before install and one-shot boot;
another unit must establish its own evidence. Eventual unattended trials show
progress, persist results,
retain volume1% and return on safe outcomes; unknown ownership halts visibly.


For the separately gated [v34 original-source engine hold](intel-source-engines.md),
use `--intel-source-engines --laptop-probe-volume LOCAL_UUID`. Its own ELF,
firmware request, exact15-token recipe/pre-init and `intel_source_engines`
receiver prevent older receipts from accepting the new lifetime. All five
readiness requests remain held during its child, then reverse cancellation and
requester restoration precede the full closing guard. All deadlines and native
memory refusal remain. Air7,2 source `4fd81b45` / release `90dfc6ca035e19f7` is
hardware-ready after 39-image/core/fatal-fault/object/log/exact-stage VM and media/
recovery qualification. Its independently banked payload remains uninstalled
and unarmed; use the exact unit checkpoint before install. Automated trials need
no human input, show progress, save/unmount and return on safe outcomes at volume 1%;
unknown ownership halts visibly. Native v34 remains unaccepted.


Air7,2's matching v34 native return is now accepted for one original kind 2
already-disabled engine readiness lifetime on `4fd81b45` / `90dfc6ca035e19f7`.
The [unit result](machines/macbookair7-2.md#native-v34-original-source-five-engine-readiness-hold-accepted)
records exact restoration, complete retirement, media/recovery preservation
and 99,793/100,000 us preparation. Enabled entry, pending branches, repeatability
and GPU memory/tear-free remain open. This unit's user permits initiating needed
automated reboots without another question at 1%; record the run first and collect
its matching result before the next trial. This authorization is host-specific.

### Desktop control-phase attribution

For the explicit audio/disk/app stress profile, see
[the control timing contract](desktop-control-timing.md). Qualification and native
review require the same worst-loop companion with all three scheduler vectors
in saved workspace logs. Compact records preserve the existing row and 64 KiB
log caps; missing final workload or control evidence is incomplete, never repaired
from interleaved serial output. All original limits and integrity checks apply.
