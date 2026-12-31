# Ubuntu setup for an on-device SrvrOS agent

Use the [device bringup standard](device-bringup.md) to choose the next test.
This guide supplies commands for the Ubuntu recovery host. Use the exact
[unit record](machines/README.md) to select a supported recipe. Many examples
below are private diagnostics for one board or an earlier release.

1. [Checkout](#1-one-checkout-and-agent-per-machine), [host tools](#2-install-ubuntu-build-and-diagnostic-tools) and [inventory](#3-identify-this-machine-and-capture-linux-evidence)
2. [Workspace](#4-select-the-mounted-exfat-flash-drive) and [exact candidate](#5-stage-and-validate-the-exact-candidate)
3. [One-shot boot](#6-install-alongside-ubuntu-and-select-one-boot), [return and collection](#7-test-return-and-collect) and [handoff](#9-agent-handoff-and-integration-contract)

Keep Ubuntu the boot default. Standard RAM trials use a separate exFAT
workspace for persistence. Installed USB trials have their own procedures.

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

Follow the [fresh clone or update instructions](development.md#ubuntu--debian)
to obtain the matched submodules. Install the [host tools](#2-install-ubuntu-build-and-diagnostic-tools)
first if Git is missing. Record the chosen `main` commit and create a branch
for the actual unit, for example on a new Pro11,2 checkout.

```sh
git rev-parse HEAD
git switch -c device/macbookpro11-2/bringup
```

Use the slug in the [machine records](machines/README.md), such as
`macbookpro8-1` for MacBookPro8,1. Distinguish multiple physical units with a
local label. Do not run concurrent builds/staging from two agents in one checkout:
`build/hardware-boot/latest`, generated images and many VM logs are shared paths.

Give the local agent the repository directory and the
[handoff prompt](#9-agent-handoff-and-integration-contract).
Its machine-specific status belongs in `docs/machines/<slug>.md`.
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

Before removing a directory, compare the archive with the original tree.
For example, run `tar --zstd --compare -f ARCHIVE.tar.zst` from the same
parent used when packing. Save a SHA-256 digest and a list of paths beside
the archive. Verify the current and recovery copies independently with
`hardware_boot.verify(directory, release)`. Keep the exact VM logs, hardware
run record and matching unstripped ELF with the evidence. Cleaning a build
tree never requires editing the EFI partition or the physical USB.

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
and built-in 2× font rasters. The MacBookPro11,2 profile suggests 2× at HiDPI
resolutions. See [display scale](native-desktop.md#display-scale) for the launch and capture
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

### Qualify a Retina candidate

With the Retina kernel, initramfs and Limine EFI loader already built,
run the fractional-display and missing-workspace rehearsals together:

```sh
tools/trial qualify retina --uuid "$SRVROS_USB_UUID"
```

The command stages the built inputs once into a private directory. Both
QEMU cases must report the same release and staged manifest hash. The
present case attaches a disposable GPT workspace and exercises fractional
scaling, Text, screenshot and clean return. The missing case boots without
the workspace and checks that the guest skips the desktop and returns.
The command saves `qualification.json`, both case results and their logs
under a unique `build/trial-qualifications/retina-*` directory. Exit 0
means both rehearsals passed. Inspect the receipt and per-case logs on a
failure. Each invocation has its own staging selector and output paths.

Omit `--uuid` for a VM-only UUID. To qualify another built checkout, pass
`--source-root PATH`; its staging code and smoke harness must support the
Retina recipe. The manifest records the Git checkout at staging time and
hashes of the actual payload. Source revisions alone cannot identify when
existing build outputs were compiled. Use `--stage-parent PATH` to store the
payload on a separate filesystem; using tmpfs makes that copy temporary.
The receipt and VM evidence stay in the invoking checkout. This command
runs VMs only. The existing device workflow owns install and native tests.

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

Creating files requires free disk space and available VFS nodes. The current
kernel shares 32,768 nodes among all mounts. For compatibility with earlier
installed kernels, the host archival tool continues to budget 8,192 files
and 2,048 directories per mounted volume. Check the installed release's
limits and use matching source and payload. See the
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
sudo python3 tools/check_exfat_allocation.py --mountpoint /work --uuid "$SRVROS_USB_UUID" --require-headroom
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

On the configured MacBookPro11,2, ordinary `make` builds the private
[Unified Home desktop](machines/macbookpro11-2.md#current-handoff) with
built-in BCM4360 Wi-Fi alongside the generic ISO. To update just Home,
stage it and check both VM boots, use the usual commands.

```sh
make pro112-home
python3 tools/hardware_boot.py stage --desktop-volume "$SRVROS_USB_UUID"
tools/trial qualify retina --uuid "$SRVROS_USB_UUID"
```

No Wi-Fi flags are needed. Verify the same release ID in both stages
and check recovery before installing the qualified stage. Keep the
internal display active and the USB workspace attached. Home retains
2× page flipping, accelerated input, brightness, speaker controls and
read-only battery, CPU and dual-fan monitoring. Allow about 15 seconds
for the first percentage in the menu bar and System → Sensors.

On battery, the menu bar shows power draw while it gathers readings
for a remaining-time estimate. The Pro11,2 private Wi-Fi Home trial
starts CPU and graphics idle after 15 seconds without input on battery.
It requests 1.2 GHz across all eight threads and C7s during idle waits.
Graphics can idle between frames. The screen stays at the selected
level until a minute of inactivity. Input or AC restores the original
frequency requests and selected brightness from either stage.

To repeat the [Pro11,2 battery idle test](machines/macbookpro11-2.md#battery-idle-before-dimming--31-december-2026),
start on AC, wait for Ping OK and the battery percentage, set brightness
near 60% and unplug power. Check that the screen stays bright for
about a minute. Wait 45 seconds after dimming. Move the
pointer, check brightness and drag Text briefly. Let the screen dim
again. Wait another 45 seconds and reconnect power without touching
the keyboard or trackpad. Check that brightness returns and AC appears.
Use Return to console and collect the session.

Run `python3 tools/pro112_cpu.py SESSION/exit.log` to compare measured
frequency, core and package residency, and draw across both dim
periods and the active interval between them. Check the restored
ratios for all eight threads. For early idle, compare the two
`windows` pairs at selected and dimmed brightness. The short active
interval between them has no settled battery reading.
`rc6_pct_of_gaps` estimates the share of time the graphics engine
spent in RC6 while the wake request was released. An invalid counter
returns null. Use `python3 tools/pro112_battery.py SESSION/exit.log`
to compare draw before and during the first dim, including the screen
and graphics changes.

[Pro11,2 lid sleep](machines/macbookpro11-2.md#lid-suspend-to-idle-in-unified-home--27-december-2026)
uses suspend-to-idle. Keep the USB drive connected. For a repeat check,
wait for Ping OK, close the lid, reopen and check the same desktop and
Wi-Fi. Repeat after reconnection. Use Return to console to save
`exit.log`. Check both `pro112-s2idle: cycle=` and `pro112-awake:`
records along with DHCP and gateway replies for each wake. The initial
boot snapshot precedes the live desktop.

**One-time setup on a matching board.** Run
`make pro112-home-wifi BCM4360_STA="$local_sta_object"` with the local
amd64 Broadcom STA object. This verifies the driver and stores it under
`~/.local/share/srvros/private/pro112-home/`. Keep that directory and
the separate wrapping key below across updates. Both survive
`make distclean`. Run `make test-pro112-wifi` to check the controller.

Without this setup, Home on the captured board defaults to the offline
desktop. For an explicit offline test on this Mac, build
`make pro112-battery-desktop` and prefix the qualification command with
`SRVROS_PRO112_UNIFIED=1 SRVROS_PRO112_BATTERY_DESKTOP=1`.

The Pro controller uses the measured 02:00.0 endpoint and checks the
STA board identity before radio startup. It uses polling and the shared
Haswell DMA path. Release `29a9e1c833a69ad5` saved the network on one
boot and joined automatically on the next. Both boots passed WPA2,
DHCP and the gateway check on the [physical Mac](machines/macbookpro11-2.md#current-handoff).
Independent recovery from a hardware stall remains untested. The VM covers
the desktop without a physical radio.

In the saved Wi-Fi build, select a WPA2 Personal network in Settings →
Wi-Fi, click **Save & join**, type the password and press Enter.
**Connect** alone still joins once. **Ping OK** indicates three gateway
replies. Use SrvrOS → Return to console to save logs and return to Ubuntu.
Boot with the same USB workspace attached. The controller looks for
saved networks and joins automatically. Settings opens if a choice is
needed. To remove an entry, disconnect, select the network and click
**Forget**.

After a successful connection the controller stores the network name,
channel and derived WPA2 key in a wrapped profile on the USB workspace
at `/work/srvros-work/pro112-networks-v1.bin`. Up to eight networks fit.
Keep `~/.local/share/srvros/private/pro112-wifi-v1.key` across rebuilds.
The private image contains the wrapping key. Keep the kernel and its
EFI copies private and keep the USB profile out of diagnostic archives.

Use `--desktop-volume "$SRVROS_USB_UUID" --desktop-retina` for the Pro's
attended default-scale trial. It requests the 2880 × 1800 panel mode and
lets the firmware profile choose the scale. Help opens the full checklist
without a deadline. SrvrOS > Return to console saves the logs, safely
unmounts the workspace, and reboots into Ubuntu. The prepared USB workspace
must stay connected throughout. Rehearse the exact stage with
`--desktop-check --workspace-table gpt` and also with
`--desktop-check --retina-missing-workspace`.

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

For [Air7,1 services](machines/macbookair7-1.md#home-services-trial-2026-12-19),
use the dedicated `air71-services` kernel with the Air7,1 battery model
and exact EFI rehearsals. Reopen this profile with `desktop home`.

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
`sudo python3 tools/check_exfat_allocation.py --mountpoint /work --uuid "$SRVROS_USB_UUID" --battery-image`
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

For the captured Edimax USB Wi-Fi identity diagnostic, stage with
`python3 tools/hardware_boot.py stage --laptop-probe-volume "$SRVROS_USB_UUID" --wifi-capture`.
The immutable v39 profile enables only the read-only identity probe and automatic
capture/return. Run `python3 tools/hardware_boot_smoke.py --probe-check --workspace-table gpt`
against that exact stage. An absent radio in QEMU must report unavailable identity,
save `completed=NO`, unmount and reset. Require a saved matching native identity
before accepting the hardware read; neither capture completion nor VM refusal
accepts Wi-Fi connectivity. See [USB Wi-Fi](usb-wifi.md).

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
recovery. After GRUB validation and state publication a successful install
retires the superseded current release with `--keep-previous`, or the obsolete
previous release with ordinary rotation. Keep independently verified copies
of accepted artifacts. ESP space must cover the new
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
For an attended trial, finish the build, VM rehearsal, installation, workspace
preflight and on-disk run record before checking operator availability. Ask
whether the operator is at the machine only when arming the reboot is the next
step. With reboot authorized, work saved and the flash drive attached:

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

### Prepare the installed Retina return record

After installing the VM-qualified image and retaining the unit’s known-good
previous release, run the preflight on Ubuntu with the USB workspace
attached and unmounted. Use the accepted recovery release and backup
directory from this unit’s handoff.

```sh
tools/trial prepare-return "$QUALIFICATION_JSON" --sudo \
  --recovery-release "$RECOVERY_RELEASE" --recovery-archive "$RECOVERY_ARCHIVE"
```

The command reads the two VM results and checks that guest Help opened the
Retina checklist. It compares the installed payload hashes with the qualified
payload and the previous release with the independent backup. The installed
and qualification checkout revisions are recorded separately. It checks the
Ubuntu default, the generated GRUB release entries and pending GRUB/firmware
one-shot selections. Inspection runs `fsck.exfat -n`, mounts the UUID-matched
GPT workspace read-only to capture file hashes, prior sessions and node
headroom, then unmounts it. Only host inspection uses sudo. The invoking user
owns the saved files.

The printed record is under `build/trial-runs/retina-*/run.json`; pass its
directory to `tools/trial collect` after a return. Exit 0 means the installed
trial is verified and unarmed. Exit 1 means a prior file already occupies the
guest Help proof filename. The record contains the complete checklist with a
fresh filename. Deliver it to the operator and confirm they captured it before
any attended reboot. Exit 2 means an inspection failed. Installation, arming
and reboot remain explicit, separate actions.

## 7. Test, return and collect

### Air observer returns

Some Air7,2 workspaces have an attended `air-trial/scanout` launcher
beside the SrvrOS checkout. Ordinary Home opens **blank Text**. The
[drag instructions](intel-tearfree-roadmap.md#sustained-motion-check)
are printed in the Ubuntu terminal before reboot. Make sure the operator
has captured them, including how to reopen Home and return to Ubuntu.

For this launcher's `before.json`, `installed.json` and `observer.json`
record, use the matching workspace helper from the workspace root.
Match the release, machine, changed boot ID, USB and recovery first.
Mount that USB read-only. With `RUN` set to the exact run directory,
run `python3 -B air-trial/collect_observer.py "$RUN"`, then unmount the
volume. The helper creates `after.json` once. For a replay, verify its
saved hashes and use the archived logs. Preserve missing exit snapshots
as incomplete evidence. Count the new sessions before claiming a reopen.
If the helper is absent, preserve the raw records and verify them against
the launcher's format. Never manufacture a standard record from a guess.

### Standard trial returns

For a native desktop or laptop-probe run with a pre-boot session list, use
the exact run directory from the handoff. After Ubuntu returns with its
USB workspace mounted, collect the evidence into a private directory under
`build/trial-collections/` with:

```sh
tools/trial collect "$RUN_DIR" --save
```

The MacBookPro8,1 EHCI topcase diagnostic uses release-bound files directly
under `srvros-work`. It saves `ehci-trackpad-<release>-startup.txt` before
opening Text and attempts `ehci-trackpad-<release>.txt` on exit. Keep the
flash drive connected. If the pointer fails, press Control+Alt+Escape or
allow the 90-second deadline to end the trial. On Ubuntu, verify both files
against the run record and preserve a startup-only result as incomplete
evidence. Use the final report to verify desktop input and teardown.

The current `--ehci-desktop-trial UUID` opens the trackpad gesture
checklist in Text. Scroll the page in both directions, drag the title
bar with one finger, then repeat by pressing with one finger before
adding a steering finger. Confirm visual scrolling and release behavior.
The final report records wheel delivery to Text, completed window drags,
and held primary movement with two contacts.

The MacBookPro8,1 saved-file variant stages with
`--ehci-desktop-trial UUID --ehci-desktop-file`. It keeps the selected
workspace mounted while Text edits and reopens `ehci-desktop-<release>.txt`.
The instructions open in the file. After Ubuntu returns, compare the edited
document and both reports with the run record, and run the offline allocation
check. The final report includes the Text write and reopen receipts.

The MacBookPro8,1 built-in speaker variant stages with
`--ehci-desktop-trial UUID --ehci-desktop-audio`. Text opens the checklist
automatically. In Settings, scroll to Sound and click Test sound at 25%.
Listen for a low tone on the left, a middle tone on the right and a high
tone on both. Return to console from the SrvrOS menu, press
Control+Alt+Escape, or wait for the 150-second automatic exit. Keep the
flash drive connected until Ubuntu returns. Compare the startup and final
reports against the release and run the read-only allocation check.
Pair the final stream completion and amplifier stop results with the
operator's observations for each speaker.

The MacBookPro8,1 telemetry variant stages with
`--ehci-desktop-trial UUID --ehci-desktop-telemetry`. It opens System on
Sensors, shows a 25-second countdown, saves both flash reports, and
returns automatically to Ubuntu. Keep the flash drive connected.
The release-matched reports include boot-CPU and package temperatures,
fan RPM, sample age and count, and the SMC transaction outcome. Verify
both providers are fresh at startup and exit, the counts advance, and
the read-only allocation check passes.

The MacBookPro8,1 charger variant stages with
`--ehci-desktop-trial UUID --ehci-desktop-battery`. Start with the charger
connected and keep the flash drive connected throughout. System opens on
Sensors and prompts when to unplug and reconnect the charger. It requires
three fresh readings in each phase, saves both reports and returns to
Ubuntu automatically. Check the release, AC sequence, signed current,
SMC retirement and read-only allocation result. The percentage comes
from the SMC gauge on this profile.

Omit `--save` for a JSON report on stdout. The command reads the recorded
model and volume UUID, checks the marker, excludes pre-existing sessions,
and matches the release in boot-option records. An unidentified new session
beside a matching one makes the selection ambiguous. The live report checks
prior file hashes and the installed recovery against the archive when the
record contains those bindings. A null workspace comparison means no
fingerprint baseline was supplied. Read failures remain visible. Use the
recipe's offline filesystem, metadata, journal and physical acceptance
checks as applicable.

Use `tools/trial collect "$RUN_DIR" --archive` to replay the run's
`return-evidence/sessions` or single legacy `collection/collection-*`
directory without a device. The report keeps prior recipe results under
`previously_reported` and independently checks the archived snapshots.
Exit 0 means a unique match, a framed exit snapshot and the presence of
all declared receipt markers. A failed trial can produce a complete log.
Exit 1 means missing or ambiguous evidence. Exit 2 means an input or
collection error. Inspect the workspace changes, recovery checks,
attention counts and recipe verdict separately. A saved bundle includes
the matched session logs and JSON report. Move accepted evidence into
the unit's persistent recovery archive before cleaning the build tree.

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


For automatic diagnostics, use the default automatic-return recipe: results are
logged to the workspace before sync/unmount and return to Ubuntu, including
handled diagnostic failures. Do not require photographs when matching saved
logs contain the needed evidence. Reserve an explicitly attended hold for a
specific evidence gap, such as failure before persistent logging starts. Missing
or incomplete logs remain incomplete evidence, never a pass. After Ubuntu
returns, mount the same volume and reload its UUID/release from the local record.
The v1085GHz prerequisite inventory retains a1MiB complete common-init and
read-only MAC/PA/RF-selector prefix, shows progress and returns automatically.
It stops before band programming, frequency/VCO, RX and network traffic; warm
inventory completion does not accept cold reset or connectivity.
The explicit full RF bank5/bank6/VGA/G20/trim diagnostic selects a256KiB startup-proof window to
retain its complete command and guard receipts. Ordinary logging stays64KiB;
previous firmware captures stay128KiB. The selected profile determines the exact
`tail_limit`; require the whole prefix and matching byte count, and reject a
lost/truncated prefix even when a completion marker is present.

The v117 fresh-trim child inherits the held-channel2MiB prefix. Collect it with
an explicit matching session/release bound; ordinary collection remains1MiB.
Archive the byte-verified older large session first, preserving its accepted
backup. Require the full parent and fresh-field/trim/channel/restoration trace;
firmware completion alone does not accept this trial or Wi-Fi connectivity.

The v118 common DAC child uses the same automatic2MiB transport after the full
v117 fresh-field/trim/channel parent. Require the complete91-operation DAC
sequence and independent final word reads; word restoration is not analog
calibration or receiver acceptance. No VCO pulse or credential is part of v118.
Pro11,2 accepted this bounded contract in release `62e3a5325065719e`:11669
operations and1510049bytes, complete restoration/storage/recovery and automatic
return. Require a new source-bound proof for later VCO or receive trials.

The v119 common VCO child inherits the same full-prefix/automatic-return policy.
Require the entire v118 parent,105 new I/O records and six exact delay receipts,
monotonic self-clear, original RF word and inverse trim readbacks. Pending or
reasserted triggers are failures; do not force-clear/replay or accept calibration
from a cleared bit. Physical acceptance remains machine/source/release specific.
Pro11,2 accepted release `ace4b3dcaa85e353`/`11689cfa`:11774 operations,
1520120 complete bytes, immediate pending and all six delayed clear samples,
independent restoration and storage/recovery/automatic-return checks. This does
not accept a calibrated receiver or Wi-Fi connection.

The opt-in v120 selected-channel VCO coordinator keeps the2MiB automatic capture
bound. Require the complete v119 parent and3844 new I/O, with its77-operation
child inserted before the first inverse BBP write, six exact wait receipts,
monotonic trigger clear and all inverse originals. Pro11,2
`019299c5a721fcda`/`e2bf7e3b` now accepts the matching saved session
`session-00065f6d30db0147-00`:15618 operations and1991045bytes, trigger clear,
selected-state/inverse-original proof, offline allocation/fsck and recovery.
It does not accept MCU calibration or reception.

The separate v121 `--wifi-cal5` automatic profile requires all v120 flags and
keeps the2MiB limit. Inspect fresh IBI9 effect/raw restoration, exact R0/VCO161/
FULL901/LC1/RXDCOC1 replies and timing, all receive attempts and anonymous
metadata, MAC drain/disable/filter/TXOP restoration, exact endpoint cessation and
inverse band/trim originals. The selected-state hook must bracket these before
the first inverse BBP write. Missing completion, uncertain ownership or failed
restoration is incomplete evidence. Zero decoded beacons accepts no RF or
populated discovery. Firmware acknowledgements accept no analog calibration.
Use the matching source-frozen full-prefix checker; no generic G-band recipe,
network OUT or credentials. Cold shutdown/unplug remains required on this unit;
automatic save/unmount/Ubuntu return and progress require no guest commands.

Pro11,2 corrected v121 `285dad07e7a14417`/`128c25b0` now accepts session
`session-00065f785b60016f-00`:15719 operations/2004737 complete bytes,all five
firmware replies,eight retained receive transfers with seven decoded beacon/
probe-response observations,terminal cleanup/inverse originals and storage/
recovery/automatic return. The window is190863us;identifiers and distinct AP
count are not recorded. Initial3732593a failed before MAC/calibration and remains
preserved. This result accepts bounded command/restoration/management receive,
not endurance,analog quality,authentication,network TX or IP data.

Collect and inspect the matching session before preparing another run:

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
sudo python3 tools/check_exfat_allocation.py --mountpoint /work --uuid "$SRVROS_USB_UUID"
sudo python3 tools/check_exfat_allocation.py --mountpoint /work --uuid "$SRVROS_USB_UUID" --require-writable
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
report and investigate the write path. If a torn append left a directory
checksum mismatch, generic repair can delete the name. Before modifying
anything, preserve an untouched image and check whether the
[copy-only append recovery procedure](testing.md#recovering-a-torn-exfat-append)
applies. For proven orphan allocations, first
preserve boot/FAT/all allocated clusters outside `build`, rehearse
`fsck.exfat -y -s` on a disposable copy, and verify every existing file's bytes and
the recovered `LOST+FOUND` contents. Recheck unchanged source media before any
explicit recovery. Never clear allocation bits merely to pass a scratch test.
The Air's [recovery record](machines/macbookair7-2.md#allocation-check-discrepancy--october-20-resolved)
does not authorize applying that repair to another machine's unexplained error.
The [exfatprogs rescue implementation](https://github.com/exfatprogs/exfatprogs/blob/1.3.2/fsck/fsck.c)
handles orphan recovery separately from ordinary read-only checking.

### Compare two recorded returns

Run `tools/trial compare "$RUN_A" "$RUN_B"` for a Markdown table with
evidence links, or append `--json` for structured values and paths.
Each input can be an archived native run directory, a directory created by
`trial collect --save`, or its `return.json`. Comparison runs offline.
Archived runs go through release/session matching. Saved bundles must
reproduce their recorded log sizes, hashes, boot identity, exit framing
and marker presence.

The report gives the first unequal check observed on both sides in the
displayed stage order. One-sided observations stay visible. The order
describes the comparison and establishes no cause. For single Wi-Fi active
removal, the command reads the connection, traffic and cleanup measurements
from the framed exit logs and cross-checks overlapping recipe measurements.
Known successful checks are grouped. Additional recipe fields retain their
recorded values and verdicts.

Exit 0 means both inputs have complete log capture, including when their
outcomes differ. Exit 1 prints a comparison with incomplete capture. Exit 2
reports an invalid input or conflicting evidence.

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

> Use `$srvros-device-bringup` on this Ubuntu Mac. Read AGENTS.md and
> docs/device-bringup.md. Identify the unit and any outstanding trial.
> Plan the first missing check with its fallback, exact evidence and stop
> condition. Follow the unit recipe and existing authorization. Update the
> unit record with the result and the next question.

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

### MacBookPro8,1 Ethernet trials

The MacBookPro8,1 onboard BCM57765 has a separate unattended
`tools/hardware_boot.py stage --ehci-ethernet-probe UUID` recipe. Run
`tools/ehci_trial_smoke.py RELEASE` to verify foreign-platform refusal,
both reports, and one-shot return before installing. Leave the cable and
the selected EHCI flash workspace connected during the native trial.
The probe reports controller and PHY identity, carrier, speed and
duplex, and saves `ehci-ethernet-RELEASE-startup.txt` and
`ehci-ethernet-RELEASE.txt` under `srvros-work` before returning to
Ubuntu.

Use `tools/hardware_boot.py stage --ehci-ethernet-dhcp UUID` for the
unattended packet trial. The same exact-stage smoke command checks
foreign-platform refusal, both reports and one-shot return. On the
MacBook the packet trial verifies an exact MAC loopback frame, disables
loopback, and runs DHCP on the connected cable. Check TX and RX
completions, the accepted DHCP Offer and ACK, the configured address
and router, and verified DMA retirement in the final report. Both
reports use the same release-specific filenames as the link probe.

For the attended MacBookPro8,1 desktop cable trial, stage
`hardware_boot.py stage --ehci-desktop-trial UUID --ehci-desktop-ethernet`,
then run `ehci_trial_smoke.py RELEASE`. Text opens the complete
checklist. Start with Ethernet and USB connected, unplug only Ethernet
at the Connected prompt, and reconnect at the Link down prompt. The
trial verifies a fresh lease and gateway reply at both connected
checkpoints and confirms deconfiguration when the cable is out.
Ctrl-Alt-Esc ends the trial early. The startup and final Ethernet
reports are saved under `srvros-work` before returning to Ubuntu.

To qualify the ordinary wired startup path, add `--ehci-desktop-wired connected`
for the first boot. Leave Ethernet connected while the desktop acquires a DHCP
lease and sends sustained gateway echo traffic. Stage a second release with
`--ehci-desktop-wired disconnected` and start it with Ethernet unplugged, then
connect at the first prompt and follow the three unplug and reconnect prompts.
Each connected phase runs for about 20 seconds. Leave Ethernet connected for
the return to Ubuntu and leave the flash drive attached throughout. Run the
exact-stage smoke check for each release. On return, verify both flash reports,
the initial carrier state, gateway replies for each lease, deconfiguration on
each loss, and safe DMA retirement.

### MacBookPro8,1 internal Wi-Fi topology probe

Use `tools/hardware_boot.py stage --ehci-bcm4331-probe UUID` and run
`tools/ehci_trial_smoke.py RELEASE` before installing. The exact-stage VM
checks that other machines refuse PCI access, save both reports, and return
through GRUB. On the MacBook, keep the Ethernet cable and selected flash
drive attached. The one-shot probe reads BCM4331 ChipCommon and enumeration
ROM with temporary PCI access. It fences inherited bus mastering before
changing the selector and verifies PCI access restoration before rebooting.
It also samples the clocked PHY and attempts board ROM validation with
temporary pin selection and verified restoration.
Check `ehci-wifi4331-RELEASE-startup.txt` and
`ehci-wifi4331-RELEASE.txt` under `srvros-work`. The topology probe precedes
firmware startup and requires no network credentials or operator input.

Use `--ehci-bcm4331-firmware UUID` for the isolated D11 bootstrap. It uses
the matching Ubuntu `ucode29_mimo.fw` and verifies the microcode revision
and halt with the transmit MAC disabled. The same two reports capture
firmware startup and retirement. Use the topology recipe for read-only
MAC register access.

For the receive trial, stage with `--ehci-bcm4331-channel10 UUID` and
`--bcm4331-radio-profile PATH`. Use the pinned local profile extracted by
`tools/bcm4331_radio_profile.py` from the MacBook's Ubuntu trace. The stage
also verifies the Ubuntu HT register tables. Run the exact-stage smoke
check before installing. The native trial initializes the HT radio and
uses a bounded DMA64 receive ring. It qualifies `Demers2.4` on channel 10
by checking the hardware channel, beacon information and frame checksum.
The final report should show `BEACON_OK`, `receive_retired=1`,
`bus_master_off=1`, and `dma_pages=0`. Leave Ethernet and the flash drive
attached. Verify both release-specific Wi-Fi reports on return to Ubuntu.

For Open System authentication and association, extract the local
radio profile with `tools/bcm4331_radio_profile.py TRACE PROFILE --station`
and stage with `--ehci-bcm4331-station UUID --bcm4331-radio-profile PROFILE`.
The final report should show `ASSOCIATED`, status 0 for both exchanges,
and an acknowledged disassociation. The station profile includes the
captured transmit gain calibration.

Use `--ehci-bcm4331-dhcp UUID --bcm4331-radio-profile PROFILE
--bcm4331-station-key PATH` for the WPA2-PSK/CCMP and DHCP trial. The
private key record contains a derived PMK and fresh entropy. Generate a
new record for each one-shot with `tools/bcm4331_station_key.py`. Rehearse
the exact payload in the network-disabled VM, then verify `DHCP_OK`, the
four-way handshake, the DHCP offer and ACK, and key, provider, RX and TX
retirement in the final flash report. After Ubuntu returns, archive the
reports and manifest, restore a credential-free boot entry, and remove
the private stage and installed payload. Keep credentials off the flash
workspace and out of evidence archives.

Use `--ehci-bcm4331-reconnect UUID` with the same station radio profile
and a fresh private key record to qualify two connections in one
unattended boot. Verify `RECONNECT_OK` and both epochs in the final
report. Each must show WPA2, a DHCP offer and ACK, five matched probes
of the Wi-Fi gateway, acknowledged disassociation, cleared IPv4 and
route state, and key retirement. The second epoch must show a fresh
authenticator nonce. Verify provider and DMA retirement, collect both
flash reports, and use the same private-payload cleanup on return.

For the attended Settings trial, stage with
`--ehci-desktop-trial UUID --ehci-desktop-wifi --bcm4331-radio-profile PROFILE
--bcm4331-station-key PATH`. Use the qualified station profile and a fresh
private key record. The boot selects the BCM4331 for the single-adapter
network stack. Text opens the checklist. In Settings, open Wi-Fi, select
Demers2.4, connect, disconnect, then select the network and connect again.
Use Ctrl-Alt-Esc to finish and return to Ubuntu.

Verify the two release-matched `ehci-wifi4331-*` reports on the flash
drive. The final report must show the three requests from Settings,
two WPA2 and DHCP lifetimes, gateway replies on both, and safe adapter
retirement. Archive the reports and manifest, restore the credential-free
boot entry, and remove the private stage and installed payload.

Add `--ehci-desktop-wifi-loss` to qualify signal restoration. Connect once
from Settings, let the link settle, turn the selected radio off for about
15 seconds, then restore it. Keep the same channel and settings during the
test. The driver records a gap in valid beacons from the associated BSSID
and checks the gateway five times after that BSSID returns. Leave Settings
alone during the outage and restoration so the report measures the original
connection. Both reports use the release-matched Wi-Fi filenames and the
same private-payload cleanup.

Use `--ehci-desktop-wifi-gap` in place of that flag when the access point
must stay online. This automatic trial connects after saving the startup
report, drops received frames at the BCM4331 driver boundary for 15 seconds,
and resumes traffic on the original association. The report checks that a
gateway request was transmitted and acknowledged during the gap with no
delivered reply, followed by five gateway replies after reception resumes.
Keep the flash drive attached through the on-screen countdown and Ubuntu
return. This exercise does not qualify association recovery after an access
point goes offline.

For an attended RF outage without access to the router, use
`--ehci-desktop-wifi-range`. Start in reliable coverage and wait for the
desktop to prompt the operator to move. Keep the lid open and the flash
drive attached. Stay out of range until the return prompt, then go back to
the starting spot and reconnect Ethernet if unplugged. The final report
records the associated AP's beacon gap, the WPA2 and DHCP epochs, and
gateway replies after return. Recovery on the original association and
recovery through a new association provide different evidence.

Use `--ehci-desktop-wifi-startup` for repeated unattended startup checks.
The startup report records separate PCI identity, reference clock, kernel
root, and MMIO window results. After saving it, the desktop automatically
connects and tests the gateway. It returns to Ubuntu after a successful
connection or a bounded wait. Verify `STARTUP_OK`, WPA2, a DHCP ACK,
14 gateway replies, and clean retirement in the final report. Keep the
reports from each distinct boot, including any failure.

### MacBookPro8,1 lid state trial

Build the current kernel before staging `--ehci-lid-probe UUID`. Rehearse
the exact stage with `tools/ehci_trial_smoke.py RELEASE`. The VM verifies
foreign-platform refusal, both report files and the one-shot return.
For a repeat using the same kernel, add `--ehci-lid-run ID` with a fresh
16-digit lowercase hexadecimal ID to give both reports new filenames.
Use the verified Ubuntu recovery and run-record sequence for native use.
Start with the lid open and the charger and flash drive attached. The
guest prompts for two five-second close/reopen cycles within 90 seconds and automatically
returns to Ubuntu. Verify the release-matched `ehci-lidstate-*` startup
and final reports, the four ordered edges, and clean flash retirement.
The probe records lid state while the machine remains awake. Suspend to
RAM requires separate qualification.

For the S3 prerequisites, build the current kernel and run
`python3 tools/s3_fixture_smoke.py`. The isolated Q35 guest proves a
firmware S3 wake into the same kernel boot. Stage the awake MacBook
preflight with `--ehci-s3-preflight UUID` and rehearse it with the same EHCI
smoke test. The native preflight records the S3 tables, FACS mapping,
available low wake page, and lid wake GPE. It flushes and retires the
first EHCI attachment, checks SCI mode entry and rollback with delivery
masked, then rediscovers the selected workspace. Collect both
`ehci-lidstate-*` reports and check `before_retired=1 reopened=1`,
`mode_roundtrip=1`, and the second EHCI attachment. `CAPTURED` records
the observations and `sleep=0` identifies an awake test.

For the attended native trial, stage `--ehci-s3-lid-sleep UUID`.
Use a fresh `--ehci-lid-run ID` when repeating the same kernel to keep
both reports. Follow the exact-stage VM, recovery, and one-shot boot
sequence. Leave the charger and flash drive attached and follow the
on-screen timing for closing and reopening the lid. Confirm that the
final report has `result=PASS`, `sleep=1`, `lid_source=1`,
`power_wake=0`, clean AML and SCI restoration, and a new EHCI attachment.
Verify both matching reports, Ubuntu return, and RTC alarm restoration.
This procedure qualifies the dedicated lid-sleep profile. Desktop
display, input, and workspace recovery require their own trial.

For the attended MacBook desktop check, stage `--ehci-s3-desktop UUID`
and run the same exact-stage and Q35 rehearsals. Follow the instructions
in Text, then check for the same desktop after wake, the keyboard Find
check, and trackpad movement and clicks. To verify a corrected keystroke,
type `Ehci` followed by an extra letter, press Backspace, and type
`-42`. The final report should include `keyboard-checklist=matched`.
A report with
`phase=wake-checkpoint` preserves progress after the USB workspace
remounts, after the display restore, and before the compositor runs
again. A complete run also has
`phase=final` and the desktop input verdict. Verify both files and the
Ubuntu return against the recorded release.

Stage `--ehci-s3-regular UUID` for the unified MacBookPro8,1 RAM
desktop check. Rehearse the exact payload with
`tools/ehci_trial_smoke.py RELEASE`, repeat the desktop session with
`tools/pro81_desktop_smoke.py RELEASE`, then run
`tools/s3_fixture_smoke.py` with the same kernel. On the Mac, keep AC,
Ethernet and the workspace attached and leave the SD slot empty. Follow
the two 25-second lid closes and input checks in Text. Wait eight seconds
before each close. Verify both reports, two wake checkpoints,
`regular_cycles=2`, the final desktop verdict and Ubuntu recovery.

Require the Ethernet profile, presenter brightness, fresh CPU, fan and
battery readings and idle audio at startup and exit. Check routing, wired
worker, SDXC and audio recovery after each wake and clean shutdown of
all four services. The attended regular trial queues the existing 25%
speaker test after each successful audio restore. Listen after each wake
and wait eight seconds before proceeding. On this unit the left speaker
has a known hardware issue. Record right-speaker audibility for each
wake separately from DMA progress. Require two muted codec readbacks,
two accepted requests, two completed streams and a quiet final state.
Match each successful analog probe to its restored subsystem. The
[CS4206 observations](machines/macbookpro8-1.md#native-cs4206-reset-evidence)
list the two complete configurations allowed on wake. Boot requires the
Apple configuration.
An audio failure, even with a clean DMA shutdown, leaves the run
incomplete. The separate wired, audio, SDXC and brightness trials cover
traffic, interactive playback, media and duty changes.

The normal RAM desktop defers sleep while a card is mounted, storage
cannot retire, an audio stream is in use or the network cannot pause.
After a deferral, reopen the lid and clear the busy condition before
retrying. Authenticated EHCI system drives retain lock on close with
storage online. Their root volume has no suspend handoff.

Stage `--ehci-s3-wired UUID` for a separate Ethernet resume trial.
Leave the Ethernet cable attached and follow the waits in Text so
DHCP and the gateway probe can finish before the next lid close.
Verify two worker parks, two DMA fences, two wake vectors, and
gateway replies for wake counters 0, 1 and 2, each with a new lease.
Check the input verdict, complete flash reports, and Ubuntu return.

The regular MacBookPro8,1 RAM desktop can suspend with the built-in
BCM4331 as its sole network provider. Stage it with `--pro81-wifi-desktop`,
the pinned `--bcm4331-radio-profile` and a private `--bcm4331-station-key`
after building the normal initramfs. Launch `run /fat/bin/deskd` and
connect from Settings. Wake reconnects only if Wi-Fi was connected
before sleep. A pending connection change or another active DMA owner
defers sleep.

Stage `--ehci-s3-wifi UUID` with the same local assets for the
BCM4331 desktop lid trial. Connect from Settings, return to Text and
wait for the Wi-Fi banner above the dock before each lid close. Type
`Ehci-41` in Text's Find field after the first wake and `Ehci-42`
after the second.
Verify WPA2 association, DHCP ACK and all gateway replies in epochs
1, 2 and 3, and the keyboard receipts for wakes 1 and 2. Match both
lid reports on the flash drive. Archive the manifest and evidence,
then retire the credential-bearing test payload and restore the
credential-free recovery entry.

### MacBookPro8,1 SDXC host probe

Stage with `--ehci-sdxc-probe UUID` after building the current kernel.
Use a fresh `--ehci-sdxc-run ID` to repeat a stage without overwriting
release-specific reports. Rehearse the exact release with
`tools/ehci_trial_smoke.py RELEASE`. QEMU must refuse the MacBook-specific
register access, save two reports, and consume the one-shot selection.
The native console shows progress and returns to Ubuntu after retiring
the flash workspace. Verify `ehci-sdxc-pci-*` startup and final reports
for the same release. `CAPTURED` requires stable host register readback,
unmodified PCI command bits, and retirement of the temporary mapping.
The probe reads the card-present line with no controller writes or SD
card commands. Run it with the slot empty and with a card inserted to
compare detection before attempting card commands.

Stage `--ehci-sdxc-read UUID` for the separate initialization and block
comparison with the SD card already inserted. Capture reproducible
512-byte reads in Ubuntu first. Compare the capacity and SHA-256
digests for LBAs 0, 1, 2048 and the last LBA with the final flash
report. `READ_OK` requires four single-block PIO reads and verified
host retirement with bus mastering disabled. The trial uses 3.3 V
signaling and does not mount or write to the card.

Stage `--ehci-sdxc-mount UUID` to open the card's sole primary MBR
partition as a read-only exFAT volume at `/sdxc`. Capture the
directory tree and eligible file digests in Ubuntu first. Compare
relative paths, entry types, file sizes and SHA-256 digests with the
final report. The trial lists up to 128 entries, hashes files up to
64 KiB within a 256 KiB aggregate budget, and verifies unmount,
block-device retirement, and a safe return before acceptance.

Stage `--ehci-sdxc-write UUID` for the isolated scratch-file trial.
Use the card with the prior read-test fixture. The trial requires
clean writable exFAT and an unused scratch pathname. It creates
`srvros-sdxc-write-test.bin`, waits for card programming to finish,
reopens the file after discarding the block cache, and unmounts.
Compare its size and SHA-256 with a fresh read-only Ubuntu mount,
verify the previous files and both USB reports, and record the
native verdict and controller retirement.

Stage `--ehci-sdxc-desktop UUID` for the Files check. Use a card with
one primary MBR exFAT partition and capture its Ubuntu read-only
listing. Start with the card seated. In Files, mount it, confirm the
listing and eject it. Remove it once Files says Safe to remove, wait
for No SD card, then reinsert, mount and eject it again. Leave it
seated and exit with Control+Option+Escape. Verify both USB reports
for `FILES_OK`, matching listings and the ordered eject, removal,
insertion and remount. The Files mounts are read-only.

Stage `--ehci-sdxc-auto UUID` for two unattended initialization
traces through the same worker with the card seated. Verify both
USB reports, command completion, both listings and both ejects.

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
### Pro11,2 fixed161 private discovery candidate (v122)

The opt-in `--wifi-discovery5` child requires `--wifi-cal5` and its complete
existing automatic parent chain. It adds private copied aggregation and exact
requested-target PSK/CCMP candidate selection after stopped retained receive,
then inverse RF cleanup. Follow the normal matched build,exact-stage VM,recovery,
run-record,one-shot and collection sequence. This is an unattended console trial
with progress and complete saved results,not an attended desktop or an
authenticated/IP provider. See [USB Wi-Fi](usb-wifi.md) and the local unit's
record for acceptance. Pro11,2 still needs a cold adapter unplug;use shutdown
under the user's existing authorization rather than silently substituting a
warm reboot. Retain the workspace drive and collect the matching session first.


### Pro11,2 grouped power-only child (v123)

`--wifi-power5` requires the complete automatic `--wifi-discovery5` and calibration
chain. It admits fresh mapped power fields and a guarded nine-word apply/readback/
reverse-restore transaction while the same selected161 parent remains held and
MAC is disabled. It submits no network frames or keys. Follow matched build,
exact-stage VM,recovery and run-record preflight before a physical boot;collect
with the strict full-parent power checker before accepting hardware. Host tests
are not native acceptance. Progress and results are automatic;the captured
adapter still requires the local cold-unplug/shutdown sequence. See the unit
record and [USB Wi-Fi](usb-wifi.md) for current scope and limitations.

### Pro11,2 empty stopped RX context handoff (v124 candidate)

`--wifi-handoff5` requires the complete automatic `--wifi-power5` chain. It keeps
MAC disabled and posts no TD while proving fresh empty-ring ownership,selected
power readbacks and exact old stopped-context restoration. Follow matched build,
exact GPT/missing-workspace VM,recovery/run-record/USB eligibility and one-shot
collection rules before any native trial. The captured adapter still needs the
standing cold-unplug shutdown procedure. Guest progress and results are saved;
no commands/photos/attended UI checklist are needed. Require the full-parent
handoff checker;host fixtures or a restored context after handled failure are
not physical success. No live association/key/IP/data authority follows.

### Pro11,2 live management child (v127 candidate)

The opt-in `--wifi-join5` profile requires the complete automatic empty OUT
preview/peer/handoff/power parent. It adds independent fresh RX/data-OUT rings,
matched open-system authentication/association and leave submission,then MAC
drain/disable,endpoint cessation and exact old RX/shared-input restoration.
Follow the normal matched-build,exact-stage VM,independent recovery,workspace
eligibility,run-record,one-shot and collection sequence. The local cold-unplug
shutdown procedure remains required;progress,results and automatic return need
no user commands/photos. The strict full-prefix checker requires the old parent
and new exchange/retirement;USB completion alone is not a peer reply or WPA2.
No keys,credentials or authenticated IP/data provider are enabled. See
[USB Wi-Fi](usb-wifi.md) and the unit record for source-specific acceptance.

### Pro11,2 bounded native M1 capture (v128)

`--wifi-eapol5` requires the complete automatic `--wifi-join5` chain. It adds
one bounded private structural EAPOL M1 receive window after association,before
leave and the existing exact MAC/endpoint/input/parent cleanup. It sends no
EAPOL reply and installs no keys. Use matched build,strict complete-prefix,
sanitisers/stack/storage,exact staged GPT/missing-workspace VMs and independent
recovery/run-record checks before installation and one-shot boot. This local
adapter still needs shutdown and10second Wi-Fi-only cold unplug/reconnection
while off;leave workspace connected. Progress/save/return are automatic,with
no commands/photos. Collect the matching session first. Structural M1 and VM
success are not authenticated connectivity;the unit record owns acceptance.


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

### Pro11,2 bounded software-key four-way child (v129)

`--wifi-wpa5 --wifi-wpa5-pmk <private-record>` requires the complete automatic
v128 EAPOL parent. Provision the selected network's derived PMK privately with
`tools/wifi_wpa5_credentials.py`;use a0600 record and keep all credential-bearing
artifacts in protected local evidence. Ordinary builds do not add credentials.
This child validates M3,submits M4,activates and erases software keys,then leaves
and restores the retained endpoints/input/MAC/power/RF parent. It does not
exercise encrypted data or prove AP acknowledgement. Follow matched build,
strict complete-prefix,sanitizer/stack/storage,exact-stage VM,recovery and saved
run checks before installation. The initramfs credential store persists apart
from ephemeral key erasure. This unit still needs the standing cold shutdown
and Wi-Fi-only10second unplug/reconnect while off;leave workspace connected.
Guest progress/save/return are automatic. Collect the matching session first;
missing or failed receipts stay unaccepted even after a successful reboot.

The v130 revision retains those explicit WPA5 flags and adds one guarded
standard EP04 device-toggle clear before the independent host OUT context is
configured. Both rings must be empty and MAC disabled;an exact successful
zero-length status is mandatory before publication. The collector requires
that receipt as well as the unchanged full four-way/retirement proof. It
changes no WPA security gate,RF recipe or timeout. Follow the same private
provisioning,qualification,recovery,cold-shutdown and collect-first sequence.


### Pro11,2 bounded native provider TX handoff (v132)

The explicit `--wifi-provider5` child requires `--wifi-data5` and its entire
automatic/private-PMK parent. It defers ordinary network selection only in this
exact unattended profile,then registers/selects the verified post-M4 station.
Six existing strict encrypted IP requests exercise the copied provider queue,
nonblocking USB submission and exact epoch/token completions. Receive remains
the diagnostic path;ordinary provider RX,persistence,ring reuse,TCP/HTTP and UI
are separate native milestones. No key owner or DMA/time limit is widened.
Require early context-release refusal and final detach/registry retirement after
the full key/endpoint/input/MAC/power/RF parent,using the separate strict v132
saved-log checker. Follow matched build,sanitizers/stack/storage,exact-image GPT
and missing-workspace VM,recovery and saved-run preflight. Preserve the accepted
v131 data payload and its independent cold capsules. This unit still requires
authorized shutdown and10second Wi-Fi-only unplug/reconnect while off;leave the
workspace connected. Progress/save/return are automatic,no commands/photos.
Collect the exact new session first;local/VM success is not native acceptance.


### Pro11,2 real bounded reusable-page child (v133)

Add `--wifi-reuse5` only with the complete automatic provider5/data5/WPA5/private
PMK parent. The real owner uses the captured63 usable native TRBs and four pages
per direction within the unchanged48 RX/11 TX transfer positions. Raw validated
USB completions,copy/authentication/release and full late ledger/provider/hardware
retirement are required. No descriptor wrap is admitted. The separate reuse5
saved-log checker is mandatory;historical v132 cannot accept these receipts.
Follow matched build,strict full-prefix,sanitizers/stack/storage,exact GPT and
missing-workspace VMs,recovery/run-record and one-shot cold-shutdown workflow.
Preserve accepted815/e17/v130/M1/e47d payloads. This adapter still requires10second
Wi-Fi-only unplug/reconnect while off;leave workspace connected. No commands or
photos are needed;guest progress/save/return are automatic. Collect the matching
new session first. Ordinary receive/TCP/HTTP,persistence,descriptor wrap and UI
require their own subsequent native evidence.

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

### Pro11,2 controller-only descriptor boundary candidate (v134)

Use `--wifi-nop5` with the full `--wifi-tx5-owner` parent,not join/WPA/data/provider/
reuse flags or private credentials. This explicit unattended recipe tests63+1
bufferless controller No-Op descriptors and real asynchronous ring fencing with
MAC disabled;it does not test radio data or ordinary networking. Follow matched
build,actual-owner/strict-prefix fixtures,sanitizers/stack,exact staged GPT and
missing-workspace VMs,independent recovery and saved-run checks. Save exact raw
workspace metadata baseline outside USB and use the sidecar-aware preservation
verifier;do not require generated metadata byte identity or ignore it wholesale.
Preserve all other prior file bytes and strict metadata fields. No silent inode
remapping allowance or old capsule rewrite is authorized. Progress/results and
Ubuntu return are automatic;this local adapter still requires authorized shutdown
and Wi-Fi-only10second unplug/reconnect while off,workspace left connected.
Collect the matching session once first. Missing receipts,unmounted-state failure
or a halt are failures/incomplete evidence. No photos/guest commands are required.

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

The explicit v135 `--wifi-stream5` profile is a separate original-key encrypted
ring-reuse diagnostic;see [USB Wi-Fi](usb-wifi.md#original-key-encrypted-ring-reuse-diagnostic-v135-candidate)
and the Pro11,2 unit recipe. It requires the complete v128 parent,unit-private
PMK and automatic save/return,and excludes the historical WPA/data/provider/reuse/
No-Op child flags. Keep credentials local and preserve the capture reserve.
Software fixtures and absent-radio VMs do not accept native encrypted RX/TX across
ring boundaries or ordinary production networking. Collect its matching saved
session and independent workspace/recovery evidence before another trial.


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

#### Pro11,2 v136 return checkpoint (November 9)

The matching `38f2d76a` / `8529308170250844` run is collected exactly once and
accepted for bounded original-key encrypted streaming: one bounded Discover
retry, 71 data requests, 64 exact echoes, one TX / three RX real fences and full
parent/ledger retirement. Strict prior-file/metadata, offline allocation and
Ubuntu/recovery checks pass. Original native capsule has 255 files; separate
14-file acceptance notes include independent stream/storage reviews. Do not
recollect or reseal these capsules. No boot entry remains armed. Ordinary
provider/production IP/TCP/HTTP, lifecycle/UI and unlimited command reuse still
need their own matched qualification and native evidence; see the unit completion
plan. The new nonblocking adapter and explicit production DHCP retry are software
work in progress, not an installed candidate or a reason to reboot this host.

The optional independent MT7610 production-stack AP fixture uses host OpenSSL
EVP AES-CCM and Python `cryptography`, with public synthetic keys only. Ubuntu
agents running `make test-mt76-stack5-peer` or the explicit combined stack fixture
need `libssl-dev` and `python3-cryptography`. These host-only optional fixtures do
not add OpenSSL to the freestanding OS or portable default `test-core` dependency
set. The Pro host has installed `libssl-dev`; preserve normal host package policy
on other machines rather than copying this host's library paths.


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


Earlier Pro11,2 v137 candidate (superseded): runtime `6a26cb80`, release `815747ea8c559ec0`,
merged main `e85a6846`, UUID `0E53-5900`. The guarded production DHCP/DNS/64exact
ICMP candidate is qualified/installed; native acceptance remains pending. The
new local run record is `build/bringup/wifi-stack5-native/run.json`; collect its
matching session FIRST once with that directory's `run_root.py return_collect`.
The new capsule survives distclean outside build. Previous native255/accepted14
and software1233 capsules remain immutable. EFI space required removing only
v130's unreferenced duplicate after full177/24-file backup/seal and no-reference
proof; accepted8529/4a/3c9/815/e17 and Ubuntu/e47d remain installed. Continue the
existing authorized cold shutdown/Wi-Fi-only10second unplug protocol; never copy
this UUID or approval to another host. The record owns arming state; guest
progress/save/return are automatic. No native TCP/HTTP/lifecycle claim follows.


Pro11,2 latest diagnostic candidate: source2da2f400/release7026c0d52d23d45d,
UUID0E53-5900. The first native production run failed before second AUTH matched;
preserve its1605-file native capsule and separate11-file review. Current candidate
adds deferred AUTH observations without changing exchange/gates, passes local and
exact-image/workspace checks, and is installed for the authorized cold comparison.
The latest record/collector is `build/bringup/wifi-stack5-auth/run.json` and that
directory's `run_root.py return_collect`; collect FIRST once. Do not reuse the
older collector. Failed815747's EFI duplicate alone was retired after restoring
accepted8529 and verifying its immutable backup/no-reference proof. Ubuntu/e47d
and accepted8529/4a/3c9/815/e17 remain installed. Keep the same Wi-Fi-only10second
OFF-state unplug/reconnect protocol; guest progress/save/return are automatic.
The run record owns arming state; native production/HTTP/lifecycle remain pending.


Read-only host allocation/writable/headroom/extent inspection accepts an explicit
`--mountpoint` matching the guest's persisted metadata namespace. This RAM-workspace
workflow uses `/work`; that is not Ubuntu's `/media` mount directory. The host
fixture default stays `/vol` for compatibility with disposable test images.
A foreign prefix correctly refuses writable metadata admission even when fsck and
allocation ownership are clean. There is no namespace guessing, fallback or
sidecar rewriting. `make test-exfat-inspection` verifies explicit/default prefixes,
malformed/duplicate/dirty refusals, argument bounds and zero writes/flushes.


Pro11,2 current returned record is `build/bringup/wifi-stack5-response/run.json`.
Its matching `session-00065fdae4e5f609-00` was collected exactly once; do not run
that collector again. Sourcec75cdb78/release7a4442e75476090f FAILED calibration
RX cleanup before discovery/authentication/production traffic. All eight forward
buffers filled, then0xa30 remained0x500 through200 rounds; MACdisable and endpoint
Stop passed but RXdrain did not. The unchanged seven-quiet requirement correctly
refuses completion. The856-file failed capsule is immutable. All422 prior files,
strict metadata apart from RTC-bounded marker atime, offline allocation/fsck and
Ubuntu-unarmed recovery pass. Accepted2da's1155/109 and precedingfailed5ca's1877/14
remain historical immutable evidence. No identical retry is armed.

Current source now consumes actualmainf30ad7a5 while preserving Pro logger
isolation in portscd066bf. Next work is bounded cleanup-only retained RX service
and finite TCP syscall integration, with distinct software/VM/native gates.
Ubuntu/e47d and all six accepted payloads remain available. Read-only host mounts
are verified before workspace reads; metadata inspection remains explicitly/work.
Continue standing cold shutdown/Wi-Fi-only10second unplug while off, same-port
reconnect and power-on only after a newly qualified candidate is installed; leave
workspace connected. Guest progress/save/Ubuntu return are automatic, with no
commands or photos. Native TCP/process/IRQ, worker/service coexistence,
lifecycle/UI and reliability remain separate gates.


Historical preboot note: Pro11,2 v138 `20157ab5` / `becb29ad72ed94df` was qualified and installed for native
validation of separate immutable cleanup receive pages and per-buffer inspection
ownership. The old7a run is already collected once and failed; keep its856-file
native and12-file review capsules immutable. Use only the new
`build/bringup/wifi-cal5-cleanup/run_root.py return_collect` once after return.
Its run record owns arming. The new trial uses fixed4MiB capture and explicit
session/release-bound collection; legacy profiles retain2MiB. Complete MAC drain,
exact Stop/held/original-eight-buffer and original production-IP/key/provider/
fence/parent/ledger proof plus independent preservation/recovery remain mandatory.
424-file exact clone and all staged VM gates pass, not native Wi-Fi acceptance.
Ubuntu/e47d and six accepted recovery payloads are retained; only fully backed
failed7a's unreferenced EFI duplicate was retired after accepted7026 fallback.
Continue the authorized shutdown/Wi-Fi-only10second OFF-state unplug, same-port
reconnect and power-on sequence; leave workspace connected. Guest progress,
disk save and Ubuntu return are automatic. No commands or photos are needed.

The20157/BEC run is now collected once and failed before discovery/authentication.
MAC RX drain passed seven quiet samples without extra cleanup TDs, but the empty
Stop notification was refused before successful final ownership proof. Its920-file
primary and separate20-file review are immutable. Do not run its collector again.
The next bounded correction record is `build/bringup/wifi-cal5-stop`; it must retain
one exact nonpayload CC27 notification during its own Stop and require successful
command completion plus final stopped context/dequeue before inspection. Event-time
context was not logged, so an early context check is a hypothesis rather than an
established native cause. No new trial is armed until exact source qualification.

The next correction is now qualified/installed at `0e7dc297` / `d49a66bb7768f15f`,
native pending. Use only `build/bringup/wifi-cal5-stop/run_root.py return_collect`
once after its armed run. The frozen source-specific checker explicitly requires
the retained zero-post terminal receipt, including matching final dequeue and
original handoff slot; historical compatibility defaults cannot accept this run.
397.25seconds of selected build/tests, actual normal/fatal emitted-row/source
review,508 prefix refusals,258 stage cases and exact426-file desktop/GPT/
missing-workspace VM preservation pass. Only backed failedBEC's EFI duplicate
was retired after accepted7026 fallback; all six accepted payloads/Ubuntu/e47d
remain. The on-disk run record owns arming and collection. Cold shutdown still
requires Wi-Fi-only10seconds OFF-state unplug, same-port reconnect/power-on;
leave workspace connected. Progress/save/Ubuntu return are automatic.

The first `0e7dc297`/D49 attempt is now collected once with no new session and
no filesystem changes; it is incomplete, not a Wi-Fi result. Keep its 2,455-file
primary and separate 12-file exact zero-change review immutable. The controlled
retry uses `build/bringup/wifi-cal5-stop-retry/run.json` and its own one-time
`run_root.py return_collect`; do not reuse an older collector. It reuses the
qualified installed payload with identical code and 2,277 inputs. For this retry
only, reset BOTH Wi-Fi and workspace USB for ten seconds while OFF, reconnect
both to the same ports, then power on and keep both connected. No photos or
commands are requested. No install, payload retirement or new qualification pass
is claimed. Missing output cannot establish kernel entry or any Wi-Fi phase.


The controlled both-USB retry is now collected once: `session-00065fde277b7149-00`,
source0e7/D49. Its 103-file capsule is immutable. Exact empty-ring calibration
Stop passes, but first management MAC RX cleanup fails after successful
AUTH/ASSOC/M1/leave; production networking was not attempted. Workspace, metadata,
allocation/fsck and recovery checks pass; Ubuntu is unarmed. Neither the old
`wifi-cal5-stop` collector nor `wifi-cal5-stop-retry` may be run again. Next work
is bounded first-join receive cleanup and source/host qualification, with a new
record required before any physical trial. Preserve the unchanged drain policy
and all older accepted/failed/incomplete capsules.


Pro11,2 installed `5b91b743`/`689b8f2bdfdec593` (v138) has now passed
independent native acceptance for normal zero-extra management cleanup and the
complete production DHCP/DNS/64 exact ICMP/retirement regression. Matching session
`00065fdf424e803b-00` was collected once. The 6,175-file primary and separate
111-file acceptance capsule are immutable; never rerun that collector. Extra
cleanup pages and forward-completion reconciliation were not needed natively,
so those branches retain software qualification only. All 428 prior ordinary
file bytes and strict metadata survived except marker atime inside the proven
RTC window. Allocation/fsck, installed recovery checks and Ubuntu unarmed pass.

The prior cold procedure reset both USB devices for ten seconds while OFF,
reconnecting the same ports before power-on. A future run requires its own
source-qualified record and exact VM baseline; do not reuse old arming. Preserve
raw logs before protocol validation, post-tree evidence even on an incomplete
run, and strict no-clock/no-atime-allowance behavior. TCP/HTTP, real process/worker
coexistence, lifecycle/UI/reattach and reliability remain open. Main125eb2b5 is
merged for software qualification; native acceptance remains bound to5b91b743.


Pro11,2 v139 HTTP hold retry: source785e3605/release7cdfeeefca45728b is installed
with factorye47 previous, six retained recovery directories (factory plus five
accepted, including689b), and Ubuntu default unchanged. The prior387e27
native attempt is closed failed/incomplete (startup-only log, retained-owner
hold in photo); its6,636-file capsule and separate photo remain unchanged.
Only its now-unreferenced EFI duplicate was retired after accepted fallback
promotion/full backup equality. New local run/collection owner is
`build/bringup/wifi-http5-hold-state/run.json` and that directory's
`run_root.py return_collect`; collect the matching new session FIRST once.
Current numeric and production-DNS HTTP VMs and exact431-file clone preservation
pass, without native TCP/HTTP acceptance. Both USB devices need10seconds off
and disconnected, then the same ports. Safe completion saves and returns; an
unsafe hold prints five frozen diagnostic rows and explicitly requests a photo
before manual poweroff because disk activity cannot safely resume. Arming belongs
to the saved record, not this documentation. Do not reuse these UUIDs or approval
on another host.


Pro11,2 current return checkpoint (November9):785e3605/release7cdfeeefca45728b
has independently accepted bounded native actual-process DHCP/DNS/TCP/HTTP,
exact request/body/EOF and full named key/provider/parent retirement. Preserve
its1729-file primary and separate10-file acceptance notes unchanged. The ONE
unchanged-image cold repeat uses the NEW owner
`build/bringup/wifi-http5-repeat/run.json` and that directory's
`run_root.py return_collect` FIRST once. Its fresh433-file workspace clone VM
passes; old qualification is explicitly reused. Installed payload is unchanged
and seven recovery directories are retained. Both USB devices require10seconds
cold unplug, same ports. The run record owns arming; no old run is recollected.
Persistent service, reconnect/reattach, desktop controls and reliability remain
open. See the current unit handoff and completion plan.

Pro11,2 latest checkpoint: the unchanged785 repeat is now closed failed/incomplete
at terminal provider drain; its1135-file primary and photo remain immutable.
Runtime21387b54/releaseb865c96e670e52df is the separately qualified, installed,
physically unaccepted consuming terminal RX-handoff candidate. Its selected
source/fatal/format reviews, both actual HTTP VMs and exact native-stage,
missing-workspace, desktop and fresh434-file clone preservation pass. Use ONLY
`build/bringup/wifi-http5-rx-handoff/run_root.py return_collect` for its matching
NEW session, first once. Its frozen578 Python modules/nine RF fixtures enforce
workloadv2 receiver_closed plus the retained-raw-RX receipt and all original
hardware/key/parent closure proofs. New capsules seal nested indexes too.
Factory/accepted7cd/689 and Ubuntu recovery remain verified; only older815's
unreferenced EFI duplicate was retired after its exact197-file external backup
and payload/no-reference checks. Both USB devices need10seconds unplugged while
OFF and the same ports. The independent sealed preboot review and saved run
record own arming. Safe completion saves/returns; unsafe holds still request
five diagnostic rows before manual poweroff. Do not recollect prior capsules.


Pro11,2 November10 fixed Stop-context validation preparation used runtime776833e0 /
release7c3f531966cbbe0f after the full software audit. Its new collection owner is
`build/bringup/wifi-http5-stop-validation/run.json`; collect only its matching NEW
session first once through that directory's `run_root.py return_collect`.
The source-matched staged GPT/missing-workspace/desktop and fresh435-file clone
checks pass, alongside normal/fatal native-path and actual HTTP guest checks.
The earlier213/b865 trial is already closed failed/incomplete, and its2062-file
primary and the148-file audit capsule stay immutable. Both USB devices still
need10seconds disconnected while OFF, then the same ports. The saved record owns
installation and one-shot arming; preserve Ubuntu, factory and all six accepted
recoveries. This is hardware validation pending, not new physical acceptance.

That run is now collected FIRST once: session00065fe7075fb554-00 saved a complete
1896171-byte exit prefix but FAILED at DHCP before DNS/HTTP. One RX fence passed
without the preceding OWNER hold; two encrypted sends/two authenticated receives
do not establish DORA. Exact ACK arrival/admission is unobserved. Full parent/
provider retirement is incomplete, so no new native acceptance follows. Preserve
the1173-file primary and separate11-file return review unchanged, and never rerun
its collector. All435 prior files/strict metadata (apart from RTC-bounded marker
atime), offline allocation/fsck, installed candidate and six recovery backups
pass. Ubuntu is default and unarmed. No identical retry is scheduled; next work
is bounded DHCP state/refusal evidence and production/native-path qualification.

The next qualified Pro11,2 diagnostic uses runtime070089f5/releasec603901d483d3f86
and host validation3e61c3b6. Its ONLY new collection owner is
`build/bringup/wifi-http5-dhcp-diagnostics/run.json` and that directory's
`run_root.py return_collect` FIRST once after boot. Original normal55/fatal4
runtime results stay labeled0700; the two-file host absence-checker followup
passes263 units and all six fresh VM gates, including the437-file strict clone.
The content-addressed runtime payload retains its original manifest. A separate
DHCP diagnosis now survives a full-protocol refusal without accepting the run.
Keep the previous1173-file primary/11-file review and148-file audit unchanged.
Both USB devices require10seconds OFF-state unplug and same-port reconnect;
safe progress/save/Ubuntu return is automatic. Installation/arming belongs to
the saved record; protect all six recoveries and retire only fully backed failed
776/7c3's EFI duplicate if measured capacity requires it. Native acceptance is pending.


The Pro11,2 DHCP diagnostic is now collected FIRST once: runtime070089f5 /
releasec603, session00065fed77ae049a-00, immutable1880-file primary. Do not run
that collector again. The complete source-frozen protocol check observes one
accepted Offer and ACK without retry/rejection, production DNS, actual HTTP
request/body/EOF and full named software/key/provider/parent retirement. Its
separate12-file return reviews independently accept that bounded lifetime. Backend tombstones remain;
persistent service, reconnect/UI/reattach and unlimited reuse stay open. All437
prior file bytes/metadata survive except RTC-bounded marker atime, offline
fsck/allocation and six recovery equality checks pass, and Ubuntu is unarmed.
No new trial is scheduled; retain the same both-USB cold procedure for future
qualified native runs. The preceding776 DHCP failure remains failed/unexplained.


The next Pro11,2 ONE unchanged0700/c603 cold repeat has its own owner:
`build/bringup/wifi-http5-dhcp-repeat/run.json` and that directory's
`run_root.py return_collect` FIRST once after return. The closed diagnostics
collector must never run again. Runtime0700/host3e normal/fatal/six-VM results
are explicitly reused rather than presented as fresh; the current439-file
workspace exact-stage clone is fresh and passes. All seven factory/accepted
payloads, including acceptedc603, are protected. No new runtime build or install
is claimed. Mainc355's adjacent-extent exFAT fix is inspected/deferred for this
same-image comparison; integrate it before new runtime/lifecycle qualification.
The new shutdown helper's cancellation state and log-failure boot cleanup pass
11 actual-AST mock cases. Its final sealed installed-record review must pass
before arming; run.json owns that state. Both USB devices still need10seconds
disconnected while OFF, then the same ports. Progress/save/safe return are
automatic; uncertain native ownership still holds without disk activity.


The Pro11,2 unchanged0700/c603 repeat is now collected FIRST once in
session00065fef07bf175d-00. Its 1,164-file primary is closed; never run that or
the original diagnostics collector again. Complete source-frozen production
DHCP/DNS/actual HTTP/EOF and full named retirement pass, including one selected
authenticated RX data crossing. Independent return review passes with no findings; separate12-file notes
accept this bounded repeat. All439 prior files/metadata survive except RTC-bounded marker atime;
allocation/fsck and seven recovery equalities pass, Ubuntu is unarmed. Backend
tombstones remain retained; repeated connection generations, persistent service,
UI and reattach remain open. No new trial is scheduled. Integrate/requalify main
before new runtime/lifecycle work; keep both accepted c603 cold runs immutable.


### Pro11,2 independent startup capture

The opt-in v141 startup-only profile writes seven checkpoints to a preallocated
internal EFI file through the existing AHCI driver, independently of USB
workspace mounting. It stops before firmware/network capture. Prepare and pin
one fresh journal file, archive its descriptor and empty contents, then follow
the normal matched build, exact-stage VM, protected recovery, one-shot boot and
once-only collection sequence. See the [startup journal](startup-journal.md)
for disk binding, bounded data writes, checkpoint format and failure handling.


The separate v142 `--wifi-reconnect5-journal` profile carries the same bounded
journal around the full fixed-channel calibration and two connection lifetimes.
It requires `--startup-journal` with a fresh descriptor and the complete
`--wifi-reconnect5` recipe. The journal runs outside active MCU commands. A safe
return writes phase seven after USB capture cleanup; a held run may retain a
valid incomplete prefix. Collect the independent raw file and USB files before
success-only protocol checks. Seven checkpoints prove capture completion, while
full RF, fresh authentication, DHCP/DNS, traffic and retirement proofs determine
Wi-Fi acceptance. A populated journal must never be reused for another trial.


### Pro11,2 readable HTTP diagnostic handoff (November 11)

Runtime `d413e338` / release `e4e95e7d5e24fc7c` integrates main `ae869c9b` and
uses24×48 text on the2880×1800 panel. Its held HTTP display is a compact frozen
panel with error codes and manual-return instructions; ordinary console/desktop
and all ownership/protocol bounds remain unchanged. Normal/fatal/native-path,
actual-ELF HTTP, seven exact-stage journal cases, an additional exact-payload
high-resolution UEFI boot and fresh456-file clone preservation pass. The new
owner is `build/bringup/wifi-http-readable/run.json`; collect FIRST once with
that directory's `run_root.py return_collect` after return. Do not recollect the
closed failed835 primary, its separate return notes or any earlier run.

The user explicitly requests larger fonts and proceeding. Preserve Ubuntu and all
seven protected recoveries. While OFF, unplug only Wi-Fi for ten seconds, reconnect
to the same port, then power on; leave the workspace drive connected. Commands and
safe save/return are automatic. An unsafe hold displays large codes for a photo
before manual power-off/return. Run.json owns actual arming; this documentation
neither arms a test nor claims native HTTP-pair acceptance or a resolved cause.


The readable Pro return is now collected FIRST once and closed failed for Wi-Fi:
session000660021b689d1e-00 saved all seven checkpoints and both logs, and readable
24×48 text plus automatic return are user-confirmed. A first-R0 MCU receive timeout
prevents connection entry. Its1,438-file primary and separate return review stay
immutable; do not run the readable collector again. Current releasee4 remains
installed and Ubuntu is unarmed. Test-onlyec98 first-R0 timeout/delay coverage
passes normal/fatal without a production correction or new native candidate.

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

Pro11,2 November12 return: `build/bringup/wifi-bootstrap-abort5/run.json` is
collected exactly once and closed failed. A complete exit and seven independent
checkpoints survive; the eight-frame discovery window filled without the target
before any AUTH/DHCP/HTTP attempt. Its immutable primary and separate review
must not be recollected/resealed. See the [current unit handoff](machines/macbookpro11-2.md#current-handoff)
for source-bound software qualification, storage/recovery results and the next
discovery/cleanup scope. Main7c1a08a0 is integrated; installed runtime remains
f0f77ed7/release1b555afb6e2f942b. Ubuntu is default/unarmed and no next candidate
is installed. The unit's existing shutdown/unplug authorization is unchanged;
never copy it, its UUID or credentials to another machine.

The separate v2 attribution trial adds `--storage-command-trace` to that same
explicit storage-only stage command. Rehearse the exact GPT/MBR layout and require
version 2, all role masks/rows, exact command/status sums and the bounded wire
receipt, alongside every original sample, byte, lease and offline filesystem
check. It retains the original twelve writes/six pairs, 180-second bound and 1%
boundary cues. No controller policy, limit or integrity shortcut is enabled.


### Pro11,2 initial AUTH observations (v149)

The explicit `--wifi-first-auth5` flag extends the complete v148 survey/primed
journaled HTTP reconnect recipe. It is refused without that parent; ordinary
startup and older recipes remain unchanged. The guest records bounded initial
AUTH EXT/FIFO snapshots and anonymous receive framing under the original750ms
reply deadline. These are observations, never proof of AP acknowledgement or
successful authentication. A source-frozen collector preserves them even when
full RF/protocol success checking refuses. Require the exact-image journal,
workspace-copy and recovery rehearsals before installing; use this unit's own
run record and existing cold-shutdown authorization. See the
[current Pro handoff](machines/macbookpro11-2.md#current-handoff).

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

### Pro11,2 bounded DHCP/radio comparison return (November 13)

Source `cbf807de` / release `a2b2ed09ff25187b` is collected once and independently
accepted for one cold fixed161/20MHz two encrypted DHCP/DNS/actual-process
HTTP+EOF lifetimes with software disconnect/reconnect and full restoration.
The radio observer preserves all five DHCP tag bindings but credits no MAC
outcome because both final snapshots reach their17-entry cap before empty.
Do not recollect/reseal `build/bringup/wifi-dhcp-radio-hardware/run.json`. Its
primary and separate review are immutable. Ubuntu is unarmed; protect the newly
accepted current payload alongside the original eight recoveries. See the
[current unit handoff](machines/macbookpro11-2.md#current-handoff) for acceptance
limits and the next bounded scope. Reliability, persistent service, physical
reattach, UI and2.4GHz remain separate.
