# MacBookPro8,1 bring-up record

Physical results through December 16, 2026. **Earlier native trials verified console output,
EHCI enumeration of the built-in topcase and workspace flash drive, and
return to Ubuntu. Both controllers completed their scans and released DMA in the
enumeration trial. The operator verified built-in keyboard input, command
execution and readable mixed-case text in the regular monitor. The isolated
trackpad trial verified Wellspring mode recovery, one-finger motion, two
contacts, and click press and release. Ubuntu verified the release-matched
USB report. The native desktop verified pointer movement, physical clicks,
Ubuntu return, and the USB report. The instrumented retry passed with zero
malformed frames. The earlier malformed frame remains unexplained. The
BCM4331 native trials verified channel 10 radio initialization, beacons,
association, WPA2-PSK/CCMP, DHCP, and same-boot disconnect and reconnect
with gateway traffic on `Demers2.4`. The native desktop then verified
Connect, Disconnect, and reconnect from Settings with both USB reports.
The regular desktop passed two consecutive lid suspend/resume cycles in
one session with tear-free presentation enabled and networking inactive.
All 937 flips latched and the console handback passed. The unified
Ethernet desktop passed two lid cycles on December 16. The CS4206
recovered from reset defaults and completed playback after each wake.
All 1,133 flips latched.**

## Identity and baseline

- Apple `MacBookPro8,1`, board `Mac-94245B3640C91C81`, with firmware
  `MBP81.88Z.0050.B00.1804101331`. Intel Core i5-2415M, two cores and four
  threads, with 9.6 GiB visible to Ubuntu.
- Intel Sandy Bridge integrated graphics `8086:0126` drives the internal
  1280 × 800 LVDS panel under Linux. Internal storage is a 119.2 GiB SATA disk
  on Intel AHCI `8086:1c03`.
- The 6-series USB controllers are EHCI `8086:1c2d` and `8086:1c26`, with
  UHCI functions `8086:1c2c` and `8086:1c27`. The full-speed Apple ANSI topcase
  `05ac:0245` sits on port 2 of internal high-speed hub `0424:2513` and
  advertises an 8-byte endpoint-zero packet size. Linux uses HID for the
  keyboard interfaces and `bcm5974` for the trackpad. The attached MBR/exFAT
  flash drive takes a high-speed path through the other EHCI controller.
- Intel HDA `8086:1c20` exposes a Cirrus Logic CS4206 analog codec
  `1013:4206` with subsystem `106b:1c00` and Intel HDMI audio. The wired and
  wireless controllers are Broadcom `14e4:16b4` and `14e4:4331` respectively.
- Ubuntu 26.10 boots via its UEFI entry and is the verified GRUB default.
  Secure Boot is unsupported on this host. The EFI partition is mounted and
  has space for staging. Ubuntu is the recovery OS for both installed releases.
- The privileged Linux inventory has 58 files, including 17 ACPI tables,
  with zero missing or partial reads. Raw evidence is kept locally. The host
  tool check, baseline build and QEMU xHCI UEFI USB smoke passed on `61111819`.

## Active scope

### December 22 shared bringup standard

Branch `device/macbookpro8-1/bringup-standard` started at `ba5945d0f`
and was rebased onto `833cdd652`. The [standard](../device-bringup.md) isolates the next native check
using the Air7,2 and Air6,1 Home results and the Pro11,2 timing work as references. Scope covers the
agent entry points, machine template, shared guides and an opt-in diagnostic
[recorder](../device-latency.md). Existing device profiles and trial collectors
are unchanged. Host replay covers the new synthetic trace and Pro11,2
fixtures. The workflow, return and documentation checks passed. No new
physical result is claimed.

### December 15 unified desktop hardware profile

Branch `device/macbookpro8-1/unified-desktop` starts at `ef378a198` with
SrvrApps `c2cc1dcbc`, SrvrUI `4c05fc09c` and SrvrPorts `6c30b9a75`.
The exact board and normal RAM or authenticated EHCI desktop command
line select one boot-scoped profile. Other diagnostic, recovery and
foreign boots keep their own policies. The RAM desktop starts topcase
input without a separate trackpad flag. The installed desktop retains
lid locking with its system drive online. Its sign-in broker shares the
providers across user changes and retires them at shutdown.

The Sandy Bridge presenter maps the two brightness pages with its
registers and releases them before S3. One SMC worker alternates fan
and battery reads and yields between transactions for the lid sensor.
CPU telemetry uses the existing thermal service. Sleep parks idle HDA
and removes bus mastering. Wake verifies the controller and mapping,
then reinitializes the muted CS4206 before enabling DMA. Audio in use
and mounted cards defer sleep. Provisioned BCM4331 or ordinary BCM57765
owns the network. Its PCI resume path restores the idle SDXC reader
with DMA disabled and rechecks the slot before polling resumes.

Use `make test-pro81-profile test-smc test-pro81-private test-audio-service
test-bcm57765-packet` for the main host regressions. The attended
check uses `--ehci-s3-regular` with Ethernet and an empty SD slot. Require
the profile startup and final checks, two cycles in one desktop session,
complete provider retirement and both workspace reports. See the
[device guide](../ubuntu-device-agent-setup.md) for the procedure.

#### Unified Ethernet desktop return

Release `1986b7dfe20fef75` returned **INCOMPLETE**. The operator reported
that the desktop generally worked well. The report records one lid close
and one same-session wake out of two required cycles. All 1,011 display
flips latched. The presenter restored the original surface and released
its lease. Both topcase retirements were clean, with zero malformed
reports. The keyboard checklist matched, both pointer axes moved and
both maximize/restore clicks registered.

The workspace remounted after wake. Ethernet regained gigabit link and
a second DHCP lease. The empty SDXC reader resumed. Brightness read 94%
at both checks. CPU, fan and battery readings were fresh at entry and
exit. The CS4206 was ready before sleep. Wake logged
`pro81-audio: resumed=0 woke=1`, and audio alone failed the final
readiness and retirement checks. Playback was outside this trial.
The report does not identify the failed audio restore step. The driver
marks the codec unavailable on failure, which prevents a subsequent
audio park. Capture controller identity and BAR readback, power and
command state, reset, codec discovery and mute verification separately
before changing the resume policy. Keep the two-cycle requirement.

Ubuntu returned with the one-shot selection cleared, RTC alarm restored
and recovery release `c1a8e397a41363dc` verified. Both new reports were
archived. Of 1,156 prior files, only `.srvros/meta` changed. The pre-boot
offline allocation check passed. The post-return offline check is pending.

#### Audio resume follow-up

The previous image rejected any HDA address mismatch before entering D0.
It did not record the waking PCI state, so the hardware cause is still
unconfirmed. The revised path checks the controller, revision, class and
subsystem, blocks DMA and memory decoding and verifies D0. It restores
only a cleared 64-bit BAR (low word `4`, high word `0`) to the retained
`0xa0900000` window. A different assigned address is refused. After
readback the driver resets the link with bus mastering off, waits up to
20 additional milliseconds for codec zero, checks the CS4206 speaker
route and verifies mute before restoring DMA. A failed wake records the
stage and leaves audio unavailable. Subsequent retirement verifies the
PCI fence independently of codec readiness.

Starting with `d089dbf889459e42`, the `--ehci-s3-regular` trial requests
one test sequence at 25% after each verified audio restore using the
ordinary audio worker. Normal desktop boots never queue these tests.
The previously reported broken left speaker limits coverage. The host
audio service test covers two cleared BAR wakes, delayed analog codec
presence, playback, cancellation, mismatched hardware, failed readback
and safe retirement.

#### Two-cycle return and analog discovery

On `d089dbf889459e42` the operator confirmed sleep and wake but heard
no audio. The desktop checklist passed with two S3 cycles in one
session. All 1,331 flips latched and the console handback passed. Both
wakes restored input, Ethernet, the idle SDXC reader and the workspace.
Ethernet acquired three leases in total. Battery, CPU and fan readings
were fresh on exit. All services retired safely. Ubuntu returned with
the one-shot selection cleared, RTC alarm restored and recovery payload
verified. The two reports were added. Only `.srvros/meta` changed among
1,158 prior workspace files. The post-return offline check is pending.

The overall result is **INCOMPLETE**. On the first wake the Intel HDA
command was zero and the BAR read back as `4`. The driver restored
`0xa0900004` and saw the presence mask `0x9`. Discovery failed. The
last verb was `0x301f2000` on codec three, the Intel HDMI device
`8086:2805`. That response replaced the analog discovery evidence.
It does not establish what codec zero returned. The driver disabled DMA
and kept audio isolated through the second wake. Neither test queued,
and zero streams started or completed.

The follow-up image `7539ad03a454cfee` limits this board's analog
discovery to address zero. It samples the boot-verified CS4206 identity
up to five times at 5 ms intervals before any route changes. A transport
error stops the probe immediately. A persistent subsystem mismatch on a matching CS4206
revision and audio function group records the pin defaults without
programming the codec. The expected subsystem and pin checks remain
unchanged. Require an exact match on both wakes, two completed streams,
quiet retirement and separate confirmation of right-speaker sound.

#### Native CS4206 reset evidence

Release `7539ad03a454cfee` returned **INCOMPLETE**. The operator
confirmed sleep and wake and heard no audio. Both cycles in one session
passed the display and input checklist. All 1,329 flips latched. Ethernet
acquired three leases, and the empty SDXC reader and USB workspace
resumed twice. All services retired, Ubuntu returned, the one-shot
selection cleared and the RTC alarm was restored. The only change to
the 1,160 existing files was `.srvros/meta`. Both reports were added and
archived. Post-return offline allocation remains unchecked.

On the first wake the driver restored the cleared controller BAR.
Codec zero reported vendor/device `1013:4206`, revision `0x100302`,
function group `0x10001` and type `1`. Both the first and fifth samples
returned subsystem `1013:4206`. Waiting did not restore the Apple
identity. The driver fenced audio through the second wake and queued
neither cue. The final state showed zero streams started or completed.

| Observed CS4206 configuration | Subsystem | Main pin 0x0b | Headphone pin 0x09 | Bass pin 0x0a |
| --- | --- | --- | --- | --- |
| Boot with firmware configuration | `106b:1c00` | `0x90100120` | `0x0e2b4030` | `0x90100121` |
| Reset after S3 | `1013:4206` | `0x901700f0` | `0x022140f0` | `0x010140f0` |

Image `b19baccd1fb8ad72` keeps boot discovery restricted to the firmware row. A
parked, muted codec can resume using either complete row. Discovery
rechecks the live identity against the wake sample, validates all pins,
widgets, connections and PCM capabilities before programming the existing
speaker route, and verifies mute before DMA. The driver leaves subsystem
and pin defaults unchanged. Host tests passed two consecutive resets,
a return to firmware settings, rejection of mixed rows and playback
after each wake.

#### December 16 unified desktop and speaker return

Release `b19baccd1fb8ad72` returned **PASS**. The operator reported a
successful trial. The controller lost its BAR on both sleeps. Each time,
the driver restored the saved mapping, recognized the reset configuration
on the first probe and verified mute before enabling DMA. Both 25%
speaker tests started and completed. The final audio state was quiet
with no error.

Both wakes returned to the same desktop session. All 1,133 flips latched,
the input checklist passed with zero malformed reports, and the console
regained the original display. Ethernet acquired three leases with no
losses. The USB workspace and empty SDXC reader resumed twice. Brightness
remained at 94%. CPU, fan and battery samples were fresh at startup and
exit. All four services retired cleanly.

Ubuntu returned with the one-shot selection cleared, the RTC alarm
restored and recovery release `c1a8e397a41363dc` verified. Both reports
were archived. Of 1,162 prior workspace files, only `.srvros/meta`
changed. Pre-boot filesystem and allocation checks passed. Post-return
offline allocation remains unchecked.

#### December 16 integration

The hardware result above applies to the code in `b131379a7`. Integration
commit `bd47ed82e` includes main through `500dbcc54`, SrvrApps `9515e4cdb`,
SrvrUI `4c05fc09c` and SrvrPorts `6c30b9a75`. It preserves the other Macs'
codec and panel checks, coordinates the lid reader with the updated SMC
worker and uses the shared filesystem unmount path. The integrated image
`0bd6b13cb6b8e808` passed QEMU boot and return, two UI sessions and the
same-kernel Q35 suspend/resume fixture. The physical trial covered
the Ethernet RAM desktop with an empty SD slot. The operator reported
overall success without specifying audibility separately for each wake.

### December 15 trackpad drag investigation

Branch `device/macbookpro8-1/trackpad-drag` starts at `d485e18e6` after
the tear-free merge. Investigate the EHCI button reports around title-bar
releases on this Pro. Keep the standard desktop, gesture policy and release
timing unchanged.

[The report analyzer](../../tools/pro81_drag_report.py) matched eight
of the ten releases in `0ae1afbe65f9c2fb` to raw button-up reports.
The first three matches on the reopened desktop preceded a new press
by 46,441, 167,965 and 79,406 µs. Four edges were omitted by the original
32-edge limit. The report cannot show whether movement continued while
the button was up. It cannot establish intent or justify delaying release.

The attended `--ehci-display-desktop` trial now records up to 64 edges.
For each complete release-to-press interval it counts valid intermediate
reports with no contacts, multiple contacts or pointer movement. It also
reports malformed frames and the longest sampling gap including the edges.
The trace is opt-in and stores no contact positions. A single contact on
every sample does not establish that it was the same finger throughout.
The analyzer matches only unique primary releases within 25 ms of a
desktop poll. Polls timestamp the start of a batch and can precede an
event. It leaves ambiguous and unmatched releases unresolved.

For a repeat, follow the Text checklist in both passes.
If the window slips, press **Space** before the next click. In this trial
only, Space marks whether deskd still sees an active drag and a held left
button. Up to eight marks per pass are retained. Compare the reported
pass and drag number with the release, contact counts and motion. Save
the final USB report even if the checklist was incomplete.

```sh
make test-ehci test-pointer test-desktop-drag
python3 tools/pro81_drag_report.py "$REPORT"
```

#### Native drag return

On `95aa477bd51bd236` the operator reported no random drops. All four
drags moved and ended with a unique matching hardware button release.
There were no cancellations, omitted button edges or Space marks. Each
release was followed by at least one zero-contact report before the next
press. The shortest release-to-press interval was 1.18 seconds. The quick
re-presses from the earlier run did not recur. Keep release timing unchanged
and use this run as a baseline if the issue returns.

The first session recorded 1,062 drag frames and scrolling in both
directions. The window snapped, but the maximize/restore button count
was zero. The first pass required two clicks on that button, so the
checklist was incomplete and the reopen pass never started. Preserve the
overall `REFUSED` result. All 1,905 display flips latched, display handback
was verified and the input driver restored the trackpad mode.

Ubuntu returned with the one-shot boot selection cleared. Of 1,154
original workspace files, only `.srvros/meta` changed. The startup and
final reports were added. The offline USB allocation check after this
return is pending.

### December 14 tear-free display review

`device/macbookpro8-1/tearfree` starts at `4af521f9f`. The first target is
the existing 1280 × 800 internal LVDS mode on this unit. This review covers
the kernel presentation backend, desktop session lifetime and Pro8,1
display evidence. The native observation below records the first trial.

**What carries over from the Air.** [PR 301](https://github.com/PaulMDemers/SrvrOS/pull/301)
keeps CPU composition in [deskd](../../userspace/deskd/deskd.c). Its
[Broadwell presenter](../../kernel/src/drivers/intel_bdw_desktop.inc)
tracks changed 128 × 8 blocks separately for two private images. It updates
only the inactive image, flushes the writes and switches the primary plane
at vertical blank. It checks the live surface, frame progression and flip
completion before reusing the previous image. The firmware image stays
available for return to the console. The desktop submits no GPU rendering
jobs. The [Air results](macbookair7-2-current.md) distinguish a sustained
59.995 Hz run from the stricter check over an entire drag.

Reuse the [presentation API](../../kernel/include/srvros/display_present.h),
display ownership checks and [session hooks](../../kernel/src/desktop_session.c).
The [Air adapter](../../kernel/src/drivers/intel_gt_desktop.inc) depends on
the Broadwell boot handoff, fixed buffer addresses and device-specific
translation and interrupt handling. Keep those gates intact. The Pro's
EHCI file trial in [main.c](../../kernel/src/main.c) launches `deskd`
directly. Testing the Home hooks requires a session that actually calls
the display open and close callbacks.

**What the Pro already proves.** The [S3 driver](../../kernel/src/drivers/pro81_s3_display.c)
checks the Sandy Bridge GPU, PCH, Pipe A, FDI link and LVDS route. Trials
`8d10e151b767dfab` and `06027cc41cfcfdbb` recorded the same 5,120-byte
stride and 1,000 graphics translation table (GGTT) entries for the visible
image. The CPU sees linear pixels through a tiling fence covering 0–16 MiB
of the aperture. A second fence covered 16–32 MiB before suspend and
cleared on wake. Neither the padding nor the cleared range establishes
ownership of spare display memory. The ordinary Pro boot still uses the
inherited framebuffer.

**Implementation order**

1. Start with a Pro-only read-only capture, independent of the saved S3
   state. Check the exact board and PCI profile, then sample the route,
   plane, programmed and live surface, pitch, fences and GGTT twice.
   Require stable mappings and a moving frame counter. Exercise mismatches,
   timeouts and temporary mapping cleanup in host tests before a native run.
2. Establish ownership of private memory and disjoint GGTT ranges. Verify
   Sandy Bridge tiling, cache visibility, other readers and flip completion
   semantics before attempting a single flip and return. Preserve the
   firmware mode. If the active image is uncertain, retain the buffers and
   block console writes until ownership is resolved.
3. Add two-buffer presentation behind the existing desktop interface.
   Verify exit, forced process cleanup, reopen and handback before suspend.
   Measure physical refresh intervals, visible tearing during a sustained
   drag and input stalls during saves separately.

The nine host targets for the Air desktop, display presentation, desktop
composition, display ownership, scanout lifetime and space, Intel boot
claim, Pro S3 display and display profile passed on the baseline. At that
point no Pro flip had been attempted.

### December 14 read-only diagnostic

The [display observer](../../kernel/src/drivers/pro81_display_probe.c)
uses a dedicated RAM-only boot on base `4af521f9f` with Apps `c2cc1dcbc`,
UI `4c05fc09c` and Ports `6c30b9a75`. It skips the normal Intel initializer
and runs before the desktop. It shares register definitions with S3 and
keeps its own snapshots. It never programs the GPU, changes translations
in the GGTT or claims spare memory. Normal console output and saving the
two USB reports still write to the inherited framebuffer and workspace.

The probe requires matching Apple system and board records in one SMBIOS
table, the expected PCI devices and BARs, an exclusive boot observer and
the existing 1280 × 800 framebuffer. It maps 15 temporary read-only pages.
Each pass checks the panel route before and after reading the 16 fences
and 1,000 visible GGTT entries. The [i915 primary plane definitions](https://codebrowser.dev/linux/linux/drivers/gpu/drm/i915/display/i9xx_plane_regs.h.html#85)
identify the live address separately from the programmed surface. Both
must remain at offset zero. Allow 20–50 ms between samples and one to
three forward frame increments, including counter wrap. These bounds
check progress only. They do not measure sustained refresh rate.

Run `make test-pro81-display-probe test-display-profile test-pro81-s3-display`
for the host fixtures. To prepare an isolated rehearsal with an exFAT
workspace volume ID, use the following from the SrvrOS root.

```sh
make -j4 build/kernel/srvros.elf build/limine-binary/BOOTX64.EFI
python3 tools/hardware_boot.py stage --ehci-display-probe "$VOLUME"
python3 tools/ehci_trial_smoke.py "$(cat build/hardware-boot/latest)"
```

On a repeat, add `--ehci-display-run` with a fresh 16-digit lowercase hex
ID at staging. The probe requires a new `srvros-work/ehci-snb-disp-<release>-startup.txt`
checkpoint before sampling and saves `ehci-snb-disp-<release>.txt` alongside
it. Expect `status=stable mapped=15 retired=15` and `result=CAPTURED` on
the intended panel. A clean refusal reports the failed check. Unverified
mapping cleanup, report persistence or workspace retirement stops automatic
return. Both files and the return to Ubuntu require independent verification.

The kernel build, host fixtures, address and undefined behavior sanitizers,
EHCI, display and Intel ownership regressions, 353 boot tests and 12 RTC
tests passed. Q35 release `5e56afd85c00c01e` used a disposable workspace.
The guest refused the foreign platform with zero display mappings, saved
both reports and retired the workspace. The VM verified the Ubuntu default
fixture and consumed one-shot entry.

### December 14 native Sandy Bridge observation

Release `e81f2ed1b6164209` passed the exact-stage Q35 refusal and the
native read-only check on this unit. Both 1280 × 800 samples recorded
Pipe A driving LVDS, a 5,120-byte pitch and zero programmed and live
surface offsets. The frame counter advanced from 1,372 to 1,373 in
20,135 µs. All 1,000 visible GGTT entries and 16 fences matched across
samples, including the disjoint 16–32 MiB fence. The probe retired all
15 temporary mappings and reported `CAPTURED` with no ownership or
managed pages. This establishes frame progression only.

The offline allocation check passed before boot. Both USB reports were
archived and the startup bytes matched the final report prefix. Only
`.srvros/meta` changed among 1,126 prior files. The reports were the only
additions. A repeated launch stopped before installation or reboot because
the reports already existed. Post-run offline allocation remains unchecked.

Ubuntu returned as the default with the one-shot selection cleared.
The probe remains the current SrvrOS entry with console recovery
`c1a8e397a41363dc`. The installed payload, fallback and archived inactive
desktop were verified. No reboot is armed. The next step is to establish
which private memory and GGTT ranges the driver can safely own before
attempting a flip.

### December 14 private display buffers and one flip

Prepared on `device/macbookpro8-1/tearfree` from `4af521f9f`. Both
dedicated kernels repeat the native read-only admission above, take the
Pro-only Intel boot claim and exclude participating CPU display clients.
They require the original PCI resources, sole boot address space, idle
presentation and a bridge with VT-d fused off. This is a cooperative boot
handoff after firmware exit, before desktop or SMP. It assumes no hidden
firmware submitter or unrelated DMA into OS-owned memory. The trial does
not establish runtime GPU ownership across suspend or other clients.

**Ownership rehearsal** (`7ca4a1cec653a306`). The
[private buffer adapter](../../kernel/src/drivers/pro81_private.inc)
protects both 16 MiB regions and reserves two separate GPU intervals at
320 and 328 MiB, above the 256 MiB CPU aperture. Each has 1,152 dedicated
4 KiB PMM frames including 152 guard pages. Check tags, unique supervisor
aliases, WB RAM, UC registers and every entry in the 1 or 2 MiB GGTT.
Reject occupied candidate slots, backing aliases, active sprites, cursors
or compression and any drift. Fill, flush and read back distinct constant
colors so X tiling and bit swizzling cannot change the image. Release
clean, unpublished reservations after the rehearsal. `OWNED` records
that boot's software reservations and memory checks only. This kernel
contains no GPU writer. Review its two reports before the second boot.

**Single flip** (`dd41c220647664d2`). The
[writer](../../kernel/src/drivers/pro81_flip.inc) repeats the rehearsal.
It requires a fresh forcewake acknowledgement and disabled, empty render,
video and blitter rings before publishing any translations. Only the first
range can be bound. Read back each store, post GGTT invalidation and
compare the full table. Change only the synchronous primary surface,
leaving the mode, fences, offsets and original mappings intact. Expect
solid teal for at least 24 frames after latch, then the original console.
Require programmed and live addresses, exactly one flip count increment
and advancing frames in each direction. Wait three more frames after
return before clearing exactly the owned bindings in reverse, posting
invalidation and comparing the original table. Keep both physical buffers
and intervals reserved through reset once exposed. A posting read cannot
prove translation retirement. `RESTORED` covers handback for this test only.
Ambiguous latch, handback or cleanup retains resources and blocks display
clients. Save the report if possible and halt for manual recovery.

The register contract follows the [Intel Sandy Bridge PRM](https://www.intel.com/content/www/us/en/docs/graphics-for-linux/developer-reference/1-0/intel-core-processor-2011.html),
volume 3 part 2, pp. 144 and 171–173, the i915
[Gen6 page definitions](https://codebrowser.dev/linux/linux/drivers/gpu/drm/i915/gt/intel_gtt.h.html#72),
[global table handling](https://codebrowser.dev/linux/linux/drivers/gpu/drm/i915/gt/intel_ggtt.c.html#192),
[forcewake sequence](https://raw.githubusercontent.com/torvalds/linux/v6.12/drivers/gpu/drm/i915/intel_uncore.c)
and coreboot's [Sandy Bridge bridge setup](https://raw.githubusercontent.com/coreboot/coreboot/main/src/northbridge/intel/sandybridge/early_init.c).

```sh
make -j4 test-pro81-private test-pro81-display-probe build/pro81-own/srvros.elf build/pro81-flip/srvros.elf build/limine-binary/BOOTX64.EFI
python3 tools/hardware_boot.py stage --ehci-display-own "$VOLUME"
python3 tools/ehci_trial_smoke.py "$(cat build/hardware-boot/latest)"
# Separate stage for the second boot
python3 tools/hardware_boot.py stage --ehci-display-flip "$VOLUME"
python3 tools/ehci_trial_smoke.py "$(cat build/hardware-boot/latest)"
```

Host fixtures exercised both GGTT sizes, counter wrap, conflicting leases,
foreign mappings, failed wake, active rings, missing latches, damaged
firmware mappings, failed restore and cleanup. The flip fixture also
passed ASan and UBSan. All 353 boot tests passed. Both exact Q35 images
refused before register mapping, saved both reports and cleared the
one-shot selection with Ubuntu as the default. Native ownership,
visible color, restoration and eventual desktop presentation are pending.

### December 14 private buffer refusal and mapping survey

Native release `7ca4a1cec653a306` returned `REFUSED` at inventory.
Pipe A advanced from 1,311 to 1,312 in 20,134 µs. The RAM runs at
`0x10000000` and `0x10480000` passed the CPU checks. The 2 MiB GGTT
contained no alias of either run, but all 2,304 proposed entries were
occupied. The first entry of each range was `0x8ba00003`, matching the
first visible page. This sample cannot distinguish repeated mappings from
other live allocations. No painting, binding or flip occurred. All
temporary mappings retired with no quarantine. Keep `dd41c220647664d2`
blocked.

The USB startup report matched the final prefix. Only `.srvros/meta`
changed among 1,128 prior files and the two reports were the only additions.
Pre-boot allocation passed. Post-return offline allocation is pending.
Ubuntu returned with the boot selection cleared. The current entry is
`7ca4a1cec653a306` with verified console recovery `c1a8e397a41363dc`.

Follow-up `1fab1338ed829d4f` uses the same branch, pins and
`--ehci-display-own` recipe. On occupied slots with no backing aliases,
compare two entire table reads and recheck the original display. Look for
`pro81-ggtt` records followed by `stage=occupied` with zero exposure,
bindings, flips and temporary mappings. This remains a refused ownership
attempt even if the survey completes. Drift yields no stable summary.

The ranges use 4 KiB page indices. The first starts at the end of the
CPU aperture and stops at the conservative software lease limit. The
second covers the remainder of the hardware table. The last two describe
the proposed slots separately. Each reports zero entries, invalid nonzero
entries, exact repeats of the first visible entry, longest zero run and up
to two disjoint 256 KiB aligned starts fitting 1,152 pages. Zero means
no fit. The summary includes the shortest exact power-of-two period of
the entire table (zero if absent) and the start and value of its constant
tail. No pattern permits a write or selects a replacement slot.

Both private host fixtures and the observer passed. ASan and UBSan
passed the survey fixture, including a changed final entry. The exact
Q35 payload refused before mapping and saved both reports. The local
backup and launcher preflight passed. Installing this survey will move
the verified inactive EFI payload `517967e2acb70d08` to the local recovery
archive to preserve boot partition headroom. No reboot is armed.

### December 14 native GGTT survey and engine check

Release `1fab1338ed829d4f` returned `REFUSED` at `occupied` as expected.
The survey was verified independently of ownership. The two reads of
all 524,288 entries matched. Every entry from page 32,784 to the end
was `0x8ba00003`, including all 458,752 above the CPU aperture.
There were no empty slots in either upper range. Neither private RAM
run was referenced. Both proposed slots alias the first visible page.
This does not grant permission to replace a mapping. Keep the existing
flip image blocked. No entries were bound, no flip was armed and all
temporary aliases retired. Pipe A advanced from 1,366 to 1,367 in
20,134 µs.

The startup report matched the final prefix. The only additions were
the two USB reports. Only `.srvros/meta` changed among 1,130 prior files.
Offline allocation passed before launch and remains pending after return.
Ubuntu returned with no next boot selected. The collector verified the
installed release, recovery `c1a8e397a41363dc` and archived inactive
payload `517967e2acb70d08`.

The separate [forcewake test](../../kernel/src/drivers/pro81_wake.inc)
`936aa7008011a970` uses the same branch and pins. Build with
`make build/pro81-wake/srvros.elf test-pro81-private`, stage with
`python3 tools/hardware_boot.py stage --ehci-display-wake "$VOLUME"`
and run the exact-stage EHCI smoke check. Require the same 2 MiB table,
constant tail boundary, first entry, complete table stability and zero
private RAM aliases on this boot. Verify both private patterns in RAM.
Only the forcewake request page may be writable among GPU mappings.
Use the [Gen6 wake and power registers](https://codebrowser.dev/linux/linux/drivers/gpu/drm/i915/gt/intel_gt_regs.h.html#1523)
and [ring register offsets](https://raw.githubusercontent.com/torvalds/linux/v6.12/drivers/gpu/drm/i915/gt/intel_engine_regs.h).
Sample render, video and blitter queues twice while awake with an intervening
GGTT comparison. Release the request and verify the table and display
again. Expect `QUIET` only for stable disabled empty rings and clean
handback. A refused ring check can return its evidence. Lost wake,
uncertain release or failed cleanup quarantines the trial. No mapping
replacement or flip is authorized by a successful observation.

The host fault cases, ASan and UBSan, 353 boot tests, exact-payload
Q35 refusal and local recovery preflight passed. The following native result supersedes the staged status.

### December 14 native forcewake and blitter trials

Release `936aa7008011a970` returned `REFUSED` at `rings`. Forcewake
was acknowledged and released. The table and panel matched on return,
and Pipe A advanced 1,376 to 1,377 in 20,134 µs. Render and video had
zero ring geometry. Both samples of the blitter at `0x22000` showed
CTL `0xf001`, START `0x08000000` and HEAD = TAIL = `0x40`. It was
enabled despite the matching pointers. Its 16-page range ends at GGTT
page 32,784 exclusive, exactly where the repeated mapping starts.
No binding or flip was attempted. All temporary mappings retired.

Both reports were archived and their common prefix matched. Only
`.srvros/meta` changed among 1,132 prior files. The two reports were
the sole additions. Pre-boot allocation was clean, with post-return
offline inspection pending. Ubuntu returned, the one-shot entry cleared
and the installed release and console fallback `c1a8e397a41363dc` matched
the archives. Keep the original flip blocked.

The isolated [blitter trial](../../kernel/src/drivers/pro81_ring.inc)
`0a9c56825e572350` uses the same branch and pins. Build with
`make build/pro81-ring/srvros.elf test-pro81-private`, stage with
`python3 tools/hardware_boot.py stage --ehci-display-ring "$VOLUME"`
and run the exact-payload EHCI smoke check. The wake-only kernel keeps
its disabled-only acceptance rule.

The new kernel repeats admission on this boot. Require the observed
geometry, 16 distinct uncached command mappings outside the display
backing, idle parser, no pending preemption, active batch or flush,
and FIFO room without error. See [Intel SNB blitter PRM](https://cdrdv2-public.intel.com/690975/snb-ihd-os-vol1-part5.pdf)
pp. 93–96, 101–105 and the batch pointer description. The FIFO check
uses the [i915 free-entry guard](https://raw.githubusercontent.com/torvalds/linux/v6.12/drivers/gpu/drm/i915/intel_uncore.c)
and [Gen6 definitions](https://codebrowser.dev/linux/linux/drivers/gpu/drm/i915/gt/intel_gt_regs.h.html#1488).

In addition to forcewake, allow a single BCS control store at
`0x2203c` from `0xf001` to `0xf000`. Leave it disabled until reset.
Recheck wake before readback, check the parked state twice around
a full GGTT comparison and verify release and panel handback. Never
retry an uncertain store. Expect `PARKED`, one verified attempt,
no exposure, no residual mappings and no quarantine. A refusal before
the store can return cleanly. An uncertain disable or failed handback
halts for manual recovery. No command submission, reset, binding or
flip is available.

Host regressions, ASan and UBSan, 353 boot tests and the exact-payload
Q35 refusal passed. The lost-acknowledgement case exposed a missing
guard before control readback, fixed before staging. The local preflight
passed. Launch will archive the verified inactive EFI diagnostic
`7ca4a1cec653a306` to maintain partition headroom. Native disable
remains untested. The new image is staged only.

### December 14 native blitter handback and first presentation

Native release `0a9c56825e572350` returned `PARKED`. The blitter was
initially enabled and empty at offset `0x40`. Its 16 command pages ran
from entry `0x8da00003` to `0x8da0f003` with an idle parser (`0x200`),
no pending head, active batch or flush, 63 free FIFO slots and no FIFO
errors. One control write disabled it. Two checks of the parked state,
the full table comparison and forcewake release passed. Pipe A advanced
from 1,054 to 1,056 in 20,134 µs. There was no binding or surface write.

The two new reports matched at startup. Of 1,134 prior files, only
`.srvros/meta` changed. The pre-boot offline check passed. Post-return
offline inspection remains pending. Ubuntu returned with the one-shot
selection cleared. Installed release, console recovery `c1a8e397a41363dc`
and the archived inactive `7ca4a1cec653a306` matched their backups.

Release `0fbfe2f68d1718bf` uses `--ehci-display-present 37D8-C5D0`
on the same branch and submodule pins. The original empty-slot flip
recipe stays blocked. This separate diagnostic assumes a cooperative
firmware handoff without hidden firmware or peer DMA clients. It holds
both private allocations and GPU address reservations through reset
once it publishes a mapping. This grant covers only the one-shot test.

* Repeat the survey, check the original panel and command pages and
  park the blitter during a single forcewake request. Recheck the
  parked engines and display claim throughout the mapping changes.
* Rehearse binding 1,152 entries at GPU offset `0x14000000` and restoring
  their original values in reverse before writing the surface register.
  Compare all 524,288 entries after each bind and restore. Use the
  [Gen6 PTE encoding](https://raw.githubusercontent.com/torvalds/linux/v6.12/drivers/gpu/drm/i915/gt/intel_gtt.h)
  and [posting read after invalidation](https://raw.githubusercontent.com/torvalds/linux/v6.12/drivers/gpu/drm/i915/gt/intel_ggtt.c).
  The posting read alone cannot prove all translations have retired.
* Bind again, present the teal surface for 24 refreshes after latch,
  then return to offset zero for three more refreshes. Require the
  live and programmed offsets, one flip count increment per transition,
  continuous wake acknowledgement during polling and bounded frame
  progress. Restore the mappings, release forcewake and verify handback.
  Uncertain publication or scanout stops further GPU writes. The kernel
  attempts to save the final report and halts for manual recovery.

Host tests, ASan, UBSan, 353 boot tests, the Q35 refusal with the exact
payload and local preflight passed.

### December 14 native single flip and restoration

Release `0fbfe2f68d1718bf` returned `RESTORED` on MacBookPro8,1. The
1,152-entry mapping rehearsal restored the inherited entries before any
surface write. Both transitions latched on the next observed frame.

| Surface | Armed at frame | Live at frame | Last sampled frame | Flip count |
| --- | ---: | ---: | ---: | ---: |
| Private `0x14000000` | 1,389 | 1,390 | 1,414 | 2 |
| Original `0` | 1,414 | 1,415 | 1,418 | 3 |

All 524,288 entries matched the original table after restoration.
Both allocations remained reserved until reset. Forcewake release
passed with no remaining bindings, temporary mappings or quarantine.
The operator did not see the test, so visible color and console recovery
remain unconfirmed.
This trial covers one reversible flip. Sustained two-buffer desktop
presentation and visible tearing remain untested.

The pre-boot offline allocation check found no errors or leaks. Both
USB reports were collected. Only `.srvros/meta` changed among 1,136
prior files. Post-return offline inspection remains pending. Ubuntu
returned with the one-shot selection cleared. The installed diagnostic,
recovery `c1a8e397a41363dc` and archived survey `1fab1338ed829d4f`
matched their backups.

A second launcher invocation after return checked the previous boot ID
before identifying the pending collection. The local launcher now handles
armed and collected runs first. Replaying the saved records confirmed
that neither state schedules another boot.

### December 14 double-buffered motion trial

Release `71ac1f0ed58d7b53` uses `--ehci-display-motion 37D8-C5D0`.
Keep the prior board, GPU, display, engine, memory and single-address-space
checks. The normal desktop still uses the inherited framebuffer. The
[Pro backend](../../kernel/src/drivers/pro81_motion.inc) registers with
`display_present_prepare_owned` during the boot-only lease. Two synthetic
clients use the actual presentation broker, private linear staging and
damage tracking. This exercises the desktop interface before admitting
userspace, other CPU roots or suspend.

The journal now covers two disjoint intervals of 1,152 pages each.
The addresses start at `0x14000000` and `0x14800000`. Preserve the gap,
fetch guards and firmware surface. Rehearse binding and restoring both
ranges before a surface write. Keep the two allocations pinned through
reset. Recheck the inherited [display swizzle bit](https://raw.githubusercontent.com/torvalds/linux/v6.12/drivers/gpu/drm/i915/i915_reg.h)
throughout. Follow the [i915 preserved BIOS layout](https://raw.githubusercontent.com/torvalds/linux/v6.12/drivers/gpu/drm/i915/gt/intel_ggtt_fencing.c)
for X tiles. When enabled, XOR byte address bits 9 and 10 into bit 6.
Track damage for each image independently. Copy and flush affected
128 × 8 tiles only on the inactive image. Require one observed latch
and one flip count increment before recycling the old front.

Watch for a straight white stripe moving right on a teal grid, then left
on purple. Check for broken edges, scrambled rows, stale stripes or
flicker. Each pass presents 160 images, copies 19,600 tiles and returns
to the original surface. The first uses the owner cleanup path, the
second reopens and ends explicitly. Each return restores both ranges
and checks the whole table. Report frame intervals and missed refreshes
separately from correctness. Expect `ROTATED`, 322 arms and latches,
no residual bindings or temporary mappings, and no quarantine.

[Host tests](../../tools/test_pro81_motion.inc) ran both tile layouts
with read-only protection on pending and live buffers. A simulated live
mapping into the inactive buffer stopped the next copy before a store.
The host suite, ASan, UBSan, 353 boot tests, Q35 platform refusal with
both reports from this exact image and Ubuntu preflight passed.

### December 14 native motion results

Release `71ac1f0ed58d7b53` returned `ROTATED` on the internal 1280 × 800
panel. The operator saw smooth motion in both directions. The display
used the inherited X-tile layout with bit 6 swizzling off
(`DISP_ARB_CTL=0xc2240622`). Each pass copied 19,600 tiles.

| Sweep and exit path | First to last live frame | Elapsed | Mean fps | Missed refreshes | Original surface live |
| --- | ---: | ---: | ---: | ---: | ---: |
| Right on teal, owner release | 1436–1595 | 2.655732 s | 59.8705 | 0 | 1596 |
| Left on purple, explicit end after reopen | 1611–1770 | 2.655680 s | 59.8717 | 0 | 1771 |

The 160 images in each pass give 159 intervals. All 318 measured
intervals advanced exactly one refresh, averaging 16.703 ms. Timing
excludes console return and reopening. All 322 surface changes latched,
including both returns on the next refresh. The driver verified the
original 524,288 graphics mappings, released forcewake and reported
zero remaining bindings, temporary mappings or quarantine. Both private
allocations stayed reserved through reset.

Ubuntu returned with the one-shot selection cleared. The installed
image, recovery `c1a8e397a41363dc` and archived inactive image
`936aa7008011a970` matched their backups. The pre-boot offline allocation
check passed. Only `.srvros/meta` changed among the 1,138 existing USB
files. The only additions were the two matching reports. Post-return
offline allocation inspection remains pending.

### December 14 interactive display trial

Release `8759175a256e34ed` was the first attended test of
double-buffered `deskd` on the internal panel. It failed on pass one.
The normal Pro desktop still uses the inherited framebuffer. The dedicated
kernel and RAM disk use the local changes on
`device/macbookpro8-1/tearfree` at `4af521f9f`, SrvrApps `c2cc1dcbc`,
SrvrUI `4c05fc09c` and SrvrPorts `6c30b9a75`. The staging command was
`python3 tools/hardware_boot.py stage --ehci-display-desktop 37D8-C5D0`.

The trial repeats the display, engine, memory and binding checks from
the motion run before admitting a client. Only this image allows user
address spaces during the two sessions. The broker runs on the kernel
root and checks the pinned display owner, register mappings and wake
state around input service windows. Each flip copies changed tiles to
the back buffer and waits for the new live surface. After each process
exits, the kernel checks that the user roots are gone, the original
surface is live and all 524,288 graphics mappings match. Both private
buffers remain reserved until reset. Networking and suspend stay off.

1. Keep the lid open and the original 58 GB workspace in the same port.
   Drag Text by its title bar for about ten seconds, looking for torn
   edges, trails or pauses. Scroll down and back up with two fingers.
   Maximize and restore, then choose **SrvrOS → Return to console**.
2. Drag the reopened Text window and choose **Return to console** again.
   Allow the reports to finish and Ubuntu to return. Each pass allows
   150 seconds. If unresponsive for three minutes, photograph the screen
   and restart.

A complete run requires both UI passes, at least 30 presented drag frames
on the first pass, every armed flip latched including both console returns,
input retirement and a final `PRESENTED` report. Consecutive refresh
intervals are measured separately from idle time. Record visual quality
separately. Check the USB reports and workspace against the backup under
`recovery/macbookpro8-1/8759175a256e34ed` in the parent workspace.

Host regression tests, ASan, UBSan, 353 boot tests and the read-only Ubuntu
preflight passed. Q35 refused the exact image on unmatched hardware and
saved both reports. The [VirtIO smoke test](../../tools/pro81_desktop_smoke.py)
used the staged RAM disk and normal kernel to complete both sessions,
including 49 and 4 drag frames respectively. Neither VM runs the physical
Sandy Bridge display path.

#### First desktop return

The operator saw intermittent separation of the cursor and dragged window,
then a frozen image while scrolling with two fingers. Both reports reached
the USB. Text opened and recorded eight completed drags, two top snaps
and restores, 707 drag frames and both scroll directions. None of the 698
measured drag intervals exceeded 25 ms (maximum 17.289 ms). The topcase
recorded 279 scroll reports, 13 primary presses and 13 releases, no malformed
packets and no gesture cancellations. Input retirement succeeded.

The last frame failed in `gfx_present` after 1,455 successful requests.
The kernel counted 1,456 arms and 1,456 latches. The final route and timing
checks can still fail after the latch. The image did not record which
check failed. Presentation end failed and the kernel retained 2,304 bound
entries and 538 temporary mappings in quarantine through reset. The final
report says `FAULT`. Console restoration, a second session and clean GPU
handback remain unverified. Scrolling coincided with the failure. Its role
in triggering the failure is unknown.

Ubuntu verified the installed image, fallback, inactive archive, empty
one-shot selection and hashes of both reports. Of 1,140 existing workspace
files only `.srvros/meta` changed. Only the two expected reports were added.
The next launch must check the unmounted workspace before installation.

The follow-up keeps all ownership and register checks. It records the first
mismatched value and the failing presentation phase without rereading the
device. It also preserves the original title-bar grab height and scales the
horizontal grab point when pulling a snapped window across the menu bar.
The earlier code could permanently move the anchor above the title bar by
deriving it from a window clamped below the menu. Native confirmation of
that fix and the cause of the presentation fault are still pending.

#### Interactive retry

Release `891ac603493a6c5c` uses the v2 desktop checklist on the same
source base and pins. Follow Text, including a drag up into the menu
and back down after snapping, then about 30 seconds of two-finger
scrolling both ways. The `pro81-drag` line counts presses that started a
drag, releases, cancellations, samples outside the title bar and capture
state at exit. A temporary excursion over the menu while still holding
a window is expected. Verify the grab point when returning to the work
area. If the display freezes, keep the USB connected for three minutes
to allow the diagnostic to finish before photographing and restarting.

The host injected a single route mismatch after latch 1,456 and checked
that the first bad value survived quarantine without another read.
The host regressions, ASan, UBSan and 353 boot tests passed. Q35 refused the exact
kernel and saved both reports. VirtIO used the exact staged userspace
and verified title-bar tracking after leaving the menu, repeated scroll
input, exit, reopen and a second exit. Read-only Ubuntu preflight passed.
The launcher checks the unmounted USB before moving any inactive EFI
images. Preserve fallback `c1a8e397a41363dc`. Ubuntu verified the inactive
archives `e81f2ed1b6164209` and `0a9c56825e572350` after the run.

#### Interactive retry return

Release `891ac603493a6c5c` returned `FAULT` before scrolling. The operator
noticed losing the window and then a freeze about five seconds into the
interaction. The drag spanned requests 61–196, with 136 moved frames in
2.255 seconds. The server recorded one release, no cancellation and no
sample outside the title bar during capture. There were two primary
presses and releases at the input layer. The final successful presentation
was about 1.37 seconds after the last recorded drag movement. The existing
trace cannot establish why the button released. No snap, scroll, zoom or
second session ran. Trackpad retirement succeeded.

All 270 arms latched. The programmed second buffer became live at frame
2,956 with a flip delta of one. The next route check compared the entire
panel fitter control register at `0x68080` with zero. Its observed value
was `0x20000000`. The driver stopped presentation and held 2,304 bindings
and 538 temporary mappings in quarantine through reset. Both reports
survived. Ubuntu verified the installed and recovery images and the cleared
one-shot selection. Only `.srvros/meta` changed among 1,142 existing files
and both additions were the expected reports. The offline allocation
check is due before the next install.

[Intel's Sandy Bridge display register manual, §3.5.3, p. 127](https://kiwitree.net/~lina/intel-gfx-docs/prm/snb/snb_ihd_os_vol3_part2.pdf#page=127)
marks bit 29 reserved. Bit 31 controls the scaler and was clear. The Pro
probe and live route comparison now exclude only bit 29 at this address.
They still reject a scaler enable, filter change or bit 29 change on
another route register. A host replay injected the single observed value
on flip 270. It reproduced the halt before the correction and completed
both sessions and restoration afterward. This explains the retry. The
first failure on flip 1,456 lacks a register sample.

#### Panel fitter correction trial

Release `0ae1afbe65f9c2fb` uses the same v2 checklist, source base and
pins. The display trial counts reads with the reserved bit high. It
records the first 32 raw trackpad button transitions with monotonic
timestamps, report numbers, contact counts and logical buttons. Compare
these with `pro81-release` poll times and the operator's observations if
a drag ends early. The trace leaves input processing unchanged. Keep
the initial drag clear of screen edges before testing snap and restore.

Host display, presentation, pointer, EHCI and 353 boot-tool tests passed.
The EHCI tests passed ASan and UBSan. Q35 saved both reports on platform
refusal. VirtIO completed two sessions with the staged RAM disk. The
read-only Ubuntu checks verified the USB backup, image and fallback.
The launcher checked the unmounted workspace and archived the inactive
first desktop image `8759175a256e34ed` to make EFI space.
The local run record and collector are under
`recovery/macbookpro8-1/0ae1afbe65f9c2fb` in the parent workspace.

#### Panel fitter correction return

Release `0ae1afbe65f9c2fb` completed both graphics sessions and restored
the original surface twice. The first UI checklist passed, including snap
and restore, both scroll directions, maximize and restore, and menu exit.
The reopened session registered Ctrl+Alt+Esc after five drags, scrolling
and a minimize and dock restore. This early exit skipped the second menu
exit. The original `REFUSED` result and `desktop-incomplete` stage stand.
There was no timeout or display fault.

| Session | Displayed frames | Flips including return | Drag frames | Longest consecutive refresh run |
| --- | ---: | ---: | ---: | ---: |
| First | 2,203 | 2,204 | 699 | 402 intervals at 59.871 Hz |
| Reopened | 1,343 | 1,344 | 592 | 200 intervals at 59.871 Hz |

The reserved bit read high on three samples. All 3,548 flips latched.
The hardware flip counter advanced from 1 to 3,549. The driver verified
all 524,288 graphics mappings, released forcewake and recorded zero
bindings, temporary mappings and quarantine. Both private allocations
remained reserved through reset. Input retirement succeeded.

All ten drag captures ended with releases and none were cancelled.
The first 32 of 36 trackpad button transitions cover eight of those
releases. Each matched a raw button-up report with one contact present
within 8.81 ms of the desktop poll. On the reopened desktop the next
press followed the first three releases by 46.4, 168.0 and 79.4 ms.
The trace cannot distinguish a deliberate release from a button dropout.
The held-drag trace recorded seven gaps over 25 ms between movements.
The longest was 150.2 ms during snap preview, with 144.7 ms before the
next poll that produced movement. This interval can include a pause
in motion.

The operator reported that the desktop generally ran well and recalled
about two possible lost drags, both minor. No further freeze was reported.
The observations do not identify which releases were unintended. Keep
intermittent drag loss open as a separate input issue. The second menu
exit remains unverified.

Ubuntu verified both USB reports, the installed image, the inactive
archive, recovery `c1a8e397a41363dc` and a cleared one-shot selection.
Only `.srvros/meta` changed among the 1,144 original files. Both additions
were expected reports. The pre-boot offline check found zero leaks or
allocation errors. Post-return offline inspection remains pending.
The local `analyze_return.py` checks hardware restoration independently
and saves no changes to the collector's UI result.

### December 15 ordinary desktop presentation

The normal kernel selects the Sandy Bridge presenter on the exact
MacBookPro8,1 board for `srvros.storage=ram` and
`srvros.storage=ram srvros.ehci=trackpad`. These are exact recipes.
Adding `srvros.pro81-display=legacy` keeps the inherited framebuffer
and the previous lid sleep path. Other recipes keep their existing
display policy. That first release deferred lid sleep while the GPU reservations
were resident. The next trial below adds the S3 handoff.

Before user address spaces exist, the driver checks the 1280 × 800
internal panel, cache types, firmware mappings, GGTT, and idle engines.
It parks the blitter once, rehearses all 2,304 binding changes, restores
the table and releases forcewake. No private image is displayed at boot.
A clean refusal leaves the inherited console available. Uncertain
hardware ownership or restoration blocks further display use until reset.

The kernel retains two 4.5 MiB DMA allocations, the corresponding GPU
address ranges and 538 protected register and table mappings until reset.
Each desktop lease excludes console writes and checks the mappings,
route, forcewake and engines again. The ordinary desktop presents changed
tiles from linear staging at panel refresh, with no gesture trial or
timeout. End or process cleanup returns scanout to the original surface,
verifies the full table, releases forcewake and reopens the console gate.
A subsequent desktop acquires a new lease. The input policy is unchanged.

**Native trial passed on this unit.** Release `6589dadfbacb8910` uses the ordinary
kernel with a 40 MiB RAM volume, all 14 built-in bundles and a limited
selection of shell tools. Networking is inactive. The test wrapper starts
`/fat/bin/deskd --apps` twice, requiring a clean handback between launches.
Keep the workspace connected and the lid open. Move and resize windows,
scroll Text, open Calculator or Files, and choose **SrvrOS → Return to
console** both times. The second return saves the final report and
reboots into Ubuntu if retirement is clean. Changes to the RAM volume
are temporary. Check both reports before marking the hardware result.

The host model exercised release, reopening, staging allocation failure,
client termination and fault containment. QEMU rejected the foreign
display under the exact boot recipe and verified both reports. A second
QEMU run used the same kernel and RAM volume with VirtIO presentation.
Both launches opened Text and Calculator, moved a window for 12 frames
and returned to the monitor. The native results follow below.

To reproduce the staged payload and the two independent rehearsals, run
the following from the SrvrOS checkout with the workspace UUID and the
release printed by the staging tool.

```sh
make build/kernel/srvros.elf build/pro81-regular/srvros.exfat
python3 tools/hardware_boot.py stage --ehci-display-regular "$workspace_uuid"
python3 tools/ehci_trial_smoke.py "$release"
python3 tools/pro81_desktop_smoke.py "$release"
```

### December 15 ordinary desktop native return

Release `6589dadfbacb8910` reported `PRESENTED`. Both ordinary launches
opened Text and committed **Return to console**. The supervisor consumed
the expected session status 43 and each launch exited with status zero.
The operator reported that it worked well.

| Session | Desktop frames | Confirmed flips including console | Longest consecutive refresh run | Drag intervals | Longest drag interval |
| --- | ---: | ---: | ---: | ---: | ---: |
| First | 1,719 | 1,720 | 777 at 59.872 Hz | 1,260 | 16.866 ms |
| Reopened | 871 | 872 | 508 at 59.871 Hz | 541 | 16.858 ms |

The live surface and flip counter confirmed all 2,592 transitions. Both
exits restored the original surface and verified the GGTT with zero
private bindings and forcewake released. The console was available after
each exit. None of the 1,801 measured intervals between successive drag
frames exceeded 25 ms. These are software completion intervals. The
refresh rates above cover the longest uninterrupted runs only.

The first session released 32 stale Text commits while retaining the
previous complete image. Both sessions closed Text cleanly. The input
driver retired with 16 presses, 16 releases and no malformed reports.
This trial leaves intermittent drag loss open. Other app bundles,
networking and lid suspend with the presenter remain outside this
native result.

Ubuntu verified the startup and final reports, the installed release,
three archived inactive diagnostics, recovery `c1a8e397a41363dc` and
the cleared one-shot boot entry. Only `.srvros/meta` changed among
1,146 pre-existing workspace files. Both additions were expected reports.
The pre-boot offline allocation check passed. The post-return comparison
used the mounted workspace and the backup. Offline inspection remains
pending.

### December 15 tear-free lid sleep and wake

**Two native wakes verified.** [Release `338fae26b6cbfd47`](#two-wake-native-pass)
passed both cycles and the console handback after the forcewake correction.

The first trial, `4308ef3e1eee8036`, used the normal kernel and `--ehci-s3-regular` with networking inactive on the
MacBookPro8,1. The stock `srvros.storage=ram srvros.ehci=trackpad`
desktop uses the same presentation handoff. Keep the existing storage,
network, DMA and lid admission checks. The previous tested display image
is `6589dadfbacb8910` and the recovery image is `c1a8e397a41363dc`.

The scheduler parks before the GPU handoff. The desktop keeps its lease,
linear staging image and both DMA allocations. The presenter returns to
the firmware surface, verifies the complete GGTT journal, releases
forcewake and removes its register mappings before the LVDS driver
captures the mode. On wake, the panel driver restores scanout and retires
its own mappings first. The presenter checks the CPU cache types, both
backing ranges and the register mappings. It samples the panel twice,
checks the original GGTT, and requires idle engines with the original
parked geometry or completely reset rings. It never starts a ring.
It rebinds the two surfaces, redraws from staging and confirms a live
flip before the client continues. The second image receives a full update
on its next use. A canceled sleep must also restore the lease. Uncertain
ownership, changes to the table or failed retirement stop the handoff.

Host checks cover two consecutive wakes, changes to FDI swing, loss of
the unused fence, reset counters and swizzle, two canceled sleeps, and
refusal of mapping, ring, panel, frame clock and journal faults. The
exact staged Q35 boot refused the foreign platform and verified both USB
reports. The separate firmware fixture suspended and woke the same
kernel, restored PAT and the alarm, and verified interrupt delivery. The
first UI harness used ordinary profile selection on a disk without a
profile. The corrected VirtIO run checked the lid client's no-sensor
exit, then opened the staged checklist and exercised drag and console
return twice.

**First native return, incomplete.** The operator closed the lid once.
The driver parked PID 2 after 459 frames with 460 flips confirmed, no
bindings, forcewake released and no register mappings. A real lid wake
returned through the firmware wake vector. The kernel restored the panel,
USB workspace, timer and input. With the blitter reset and disabled, the
presenter rebound 2,304 pages and confirmed the first repaint at
`0x14000000`. The same Text session ran for another 551 frames, accepted
the Find input and both zoom clicks, and exited via the menu.

All 1,013 flips latched, including the final return to the original
surface. The driver cleared the private bindings but failed
`session-release`. The report's `wake=1` is a software flag. It does
not establish which hardware check failed. The duplicate failure lines
describe the same lease. The second sleep was never attempted. Ubuntu
returned with the one-shot selection clear, the RTC alarm unchanged and
inactive, the recovery image intact and both USB reports preserved.
Of 1,148 prior files only `.srvros/meta` changed. The next offline USB
check runs before launching the retry.

**Retry e6bc8e09735e81ba.** The driver now records each release phase, poll count, last
acknowledgment and first failed comparison using the original register
samples. The host exercises a stuck acknowledgment and nonzero request
and acknowledgment readbacks after a wake. All three cases must keep
the lease quarantined. On a pre-sleep retirement fault the isolated
checklist attempts to save an incomplete report, retire USB and reboot
without entering sleep or resuming the failed client. A normal desktop
still stops on an uncertain handoff.

Keep AC and the 58 GB workspace connected. Leave Text open and move
its window. Close the lid for 25 seconds and reopen it. Wait for **Awake
1 of 2**, move Text again and repeat the 25-second close. At **Awake 2 of 2**,
move the pointer on both axes, press **Ctrl+F**, type `Ehci-42`, press
**Escape**, then maximize and restore Text using its window button.
Click **SrvrOS → Return to console** within 90 seconds. Verify the
release-bound startup and final reports, both wake vectors and Apple
`_WAK` calls, both first live flips, subsequent frames, input retirement,
console handback, RTC state and Ubuntu recovery before acceptance.

#### Second lid-close return

**Incomplete.** Release `e6bc8e09735e81ba` parked after 52 frames,
released forcewake on the first poll, and woke PID 2 through the lid
wake vector. The desktop repainted and continued in the same session.
The second close retired input, restored the original surface, confirmed
all 476 flips and cleared all private bindings. The first acknowledgment
sample was zero. Register `0xa18c` read back `0x00010000`, exactly the
release word the driver had written. The full-width check failed before
the second sleep. The trial saved its incomplete report and deliberately
rebooted. Ubuntu returned with the one-shot cleared, inactive RTC alarm
unchanged and recovery payload intact. Both reports were added. Only
`.srvros/meta` changed among the 1,150 prior files.

#### Sandy Bridge forcewake correction

Release `338fae26b6cbfd47` retains the matched `4af521f9f` checkout
for comparison. The newer `c8f4ee4d8` baseline changes Air7,2 networking.
The [Gen6-specific i915 implementation](https://github.com/torvalds/linux/blob/v4.9/drivers/gpu/drm/i915/intel_uncore.c#L1113-L1122)
writes a plain request and zero for release. Coreboot's Sandy Bridge
[enable](https://github.com/coreboot/coreboot/blob/main/src/northbridge/intel/sandybridge/gma.c#L304-L310)
and [release](https://github.com/coreboot/coreboot/blob/main/src/northbridge/intel/sandybridge/gma.c#L481-L488)
also use bit 0 at `0xa18c`. The earlier code used the
[generic masked i915 helpers](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/i915/intel_uncore.c#L117-L119).
The observed bit 16 matched that write prefix after wake.

The Pro8,1 desktop and isolated trials now share one request helper.
Require an initially clear register, write `1` to request and `0` to
release, and keep the full zero checks for the desktop's request and
acknowledgment. The host fixture retains every written bit and separately
injects the captured `0x10000` to verify quarantine.

#### Two-wake native pass

**PASS.** The operator reported success on release `338fae26b6cbfd47`.
The regular desktop checklist ran with networking inactive on the internal
1280 × 800 panel. Both lid closes entered S3. Both lid opens returned
through the firmware wake vector, completed Apple `_WAK`, restored PAT,
panel scanout, timer interrupts, topcase and USB workspace, and resumed
the same Text session. The presenter retained PID 2 throughout.

| Transition | Frames | Confirmed flips | Display state |
| --- | ---: | ---: | --- |
| First park | 55 | 56 | Original surface, zero private bindings and register mappings |
| First wake | 56 | 57 | 2,304 pages rebound, first repaint live at `0x14000000` |
| Second park | 314 | 316 | Original surface, zero private bindings and register mappings |
| Second wake | 315 | 317 | 2,304 pages rebound, first repaint live at `0x14000000` |
| Console return | 934 | 937 | Original surface restored, zero private bindings and forcewake released |

All three GPU releases passed on the first acknowledgment poll with
zero request and acknowledgment readbacks. The previous second-close
failure did not recur. The extra three flips returned to the original
surface before each sleep and at exit. Find input, pointer movement on
both axes, maximize, restore and menu exit passed without a timeout.
All three input sessions retired cleanly. This run logged no drag frames
or scrolling and leaves the separate intermittent drag issue open.

Ubuntu verified both release-matched reports, the cleared one-shot boot
selection, unchanged inactive RTC alarm and recovery image
`c1a8e397a41363dc`. Only `.srvros/meta` changed among 1,152 existing
workspace files. The only additions were the two reports. The offline
allocation check passed before boot. After return, verification used the
mounted workspace and its backup. The next offline check is pending.

### December 13 architecture recheck

`device/macbookpro8-1/architecture-recheck` starts at `f5ddb4e9a` with
SrvrApps `c2cc1dcbc`, SrvrUI `4c05fc09c` and SrvrPorts `6c30b9a75`.
The initial host and VM checks preceded the December 14 native runs below.

Ubuntu still reports the board, firmware version, Sandy Bridge GPU, LVDS
panel, EHCI topcase, audio codec and Broadcom devices listed above.
The camera remains absent from USB and V4L2, consistent with the archived
`NO_VIDEO_SEEN` report for `67be4f3400e94750`. The firmware resource test
used this unit's November 23 ACPI capture.

The Air7,2 presenter is specific to Broadwell. Both Pro8,1 desktop stages
used the generic kernel without the Air EFI helper. The host test for
`8086:0126` checks the legacy Intel claim and no accelerated backend.
Expect the firmware framebuffer on the internal panel. Verify motion
and redraw on hardware before drawing conclusions about tearing.

The kernel, initramfs and loader built successfully. Host checks passed
for display ownership and transfer, EHCI, trackpad, storage, Broadcom
networking, backlight, HDA, thermals, power and lid display restoration.
All 364 boot and Pro8,1 RTC unit tests passed. The graphics fixtures now
model desktop ownership, the VM clicks the current Return to console row,
and the Q35 fixture supplies the manifest required by the disk builder.

| VM check | Result |
| --- | --- |
| Gestures `7abfa00d1fee762b` | Typed checklist, zoom, scroll both ways, drag twice and exit by pointer passed. |
| USB workspace `b2e45e14341b1719` | Text saved and reopened the edited file. Both reports verified on the disposable exFAT disk. |
| Q35 S3 | Suspended and resumed in the same boot. Wake state restoration and USB report checks passed. |

Both desktop rehearsals verified the exact staged payload and the default
Ubuntu boot fixture. The guest correctly reported `INCOMPLETE` without the
Apple topcase. Neither stage was installed. Logs are under `build/review/`.

### December 14 saved-file return and retry

Installed RAM desktop `e7d4da44b9e20973` targeted `37D8-C5D0` and retained
console recovery `c1a8e397a41363dc`. Ubuntu returned with the one-shot
selection cleared. The first attempt was **incomplete**. Text opened the
542-byte checklist. The 90-second timer expired with no keyboard reports,
trackpad motion, zoom clicks or pointer exit. Input retired safely. The
reports alone cannot distinguish inactivity from an input problem.

The startup report matches the beginning of the final report. The document
still matches the unedited checklist. Of 1,117 pre-existing files only
`.srvros/meta` changed, and the trial added just the three expected files.
The first return is in `../recovery/macbookpro8-1/e7d4da44b9e20973/host-evidence`.

Attempt two passed on the same installed image. The preflight allocation
check covered 1,120 files with zero errors. Both reports returned, the
startup bytes match the final prefix, and Ubuntu consumed the one-shot
selection. The desktop recorded both zoom clicks, pointer exit, 1,568
motion events, zero malformed frames and 33 valid keyboard reports.
The 549-byte document exactly matches the checklist plus `Ehci-42`.
The operator reported that the steps worked. The log shows a successful
save and the picker opening, but no second file-read receipt. The previous
three outputs match their archived bytes. All other pre-existing files
except `.srvros/meta` were unchanged. See `retry-02/host-evidence/return.json`.
The next preflight verified all 1,123 files offline with zero allocation
errors, leaked clusters or FAT/bitmap mismatches.

### December 14 save latency follow-up

The operator observed a system-wide pause during the save. The first
release did not time the save. USB storage already offers service between
commands and data chunks, but one EHCI bulk transfer could poll with
interrupts masked until completion or its five-second deadline. The
actual duration and cause of the observed pause remain unknown.

Candidate `517967e2acb70d08` calls the scheduler's existing I/O checkpoint
while a transfer remains active. The owner keeps its gate, DMA pages and
original deadline. Host tests covered immediate completion, a delayed
response and a timeout including service time. The USB storage, storage,
I/O scheduler, workspace and latency checks passed. Exact-stage QEMU
verified save, reopen, both reports and the Ubuntu default fixture. Its
virtual USB controller and PS/2 input cannot qualify native EHCI latency.

Native release `517967e2acb70d08` passed on `37D8-C5D0`. The operator
reported success. Text opened 542 bytes, saved successfully and reopened
549 bytes. The returned document matches the checklist plus `Ehci-42`.
Both zoom clicks and pointer exit passed with zero malformed trackpad
frames and zero invalid keyboard reports. The startup report matches
the beginning of the final report. Of 1,123 pre-existing files, only
`.srvros/meta` changed. The three expected trial files were added.

Text's file worker (PID 5) held the only I/O interval over 100 ms,
lasting 2.503 s. During the interactive session, the longest of 2,753
input polling gaps was 16.881 ms and the longest timer tick gap was
13.114 ms. Input polling continued through the long operation. These
measurements do not give end-to-end save time or frame presentation time.

Ubuntu returned with the one-shot selection cleared. The installed
release, console fallback `c1a8e397a41363dc` and archived cursor image
verified. The post-run offline allocation check remains pending.
See `../recovery/macbookpro8-1/517967e2acb70d08/host-evidence/return.json`.

Lid wake and SDXC rechecks on the current architecture are deferred.
Ordinary Pro8,1 lid and SDXC startup require the RAM desktop path, so the
installed account image cannot qualify them.

### Earlier work

The shared `codex/desktop-cursor` branch starts at `origin/main` (`e2a0b4a8a`)
and covers cursor rendering, desktop preferences, and Settings in SrvrOS
and SrvrApps. It uses the regular desktop VM for validation. The Haswell
scanout work in #567 also touches `deskd.c` in the presentation path, and
the account-owned profile work in #550 uses the portable preferences model.
PR #575 also covers restoring the SDXC Files host fixture before the full
desktop suite and merge.
The camera work remains on its device branch.

`device/macbookpro8-1/cursor-trial` starts at merged PR #575 (`8ae4d0f16`).
It reuses the MacBook EHCI workspace trial to verify live cursor changes and
load the same saved preferences after a reboot. The trial uses a separate
preference file and keeps the SDXC and camera scope independent.

The operator verified live changes across the cursor shapes and sizes and
confirmed persistence across reboots. Native release `3f1a6d814951cbb0`
saved both USB reports and logged verified preference saves through Crosshair
at 200%, followed by the final choice of Crosshair at 150%. Its completion
check expected 200% and recorded `INCOMPLETE` with safe input retirement.
The separate restore release `3dce8c4f182f1715` passed exact-stage QEMU
rehearsal. Native restart persistence is operator-confirmed and has no report
from that separately staged release.

`device/macbookpro8-1/bringup` starts from `origin/main` at
`61111819eb4d99bc397b0cdb944bd34bfa9813da`. This branch owns the initial
MacBookPro8,1 console, input and USB workspace milestones. The EHCI split
trials established the topcase descriptor path and verified the workspace
flash drive with a 600 ms bound for its initial device descriptor. The active
input milestone covers the captured keyboard and trackpad through EHCI
periodic interrupts. The attended RAM-only profile verified Wellspring5 Type 2
reports after mode recovery. Its implementation scope is the
EHCI split control and periodic paths, topcase descriptor matching, boot
staging and their fixtures. It reuses the existing Apple trackpad decoder.
Pointer mapping and native workspace reads and writes follow as separate
milestones.

The scope check found separate Air7,2 Intel display work at `7f276f8c` in
PR #301, Pro11,2 USB Wi-Fi work at `b52a0974`, and Apple Silicon runtime, login and export work
in PRs #551, #550 and #510. The initial MacBookPro8,1 scope has no identified
dependency on those branches. The Air7,2 branch at `85aeb4ba` also touches the
staging tool for graphics receipts, independently of the EHCI profile.
Coordinate shared HID, storage or initialization changes if they become
necessary. [Device coordination](../agent-coordination.md)

The next trackpad block starts from `a3e1c806` on the same `61111819` base.
Ubuntu uses alternate setting 1 (multi-TT) on the captured `0424:2513`
root-connected hub and submits 478-byte interrupt requests to endpoint `0x81`
after the `08 05` to `01 05` feature-mode transition. This block matches that
hub setting and tests consecutive requests on a single periodic queue. Scope
is the explicit EHCI trackpad trial, its enumeration and DMA fixtures, and
the existing release-bound USB report. Keyboard, xHCI and ordinary startup
keep their existing paths. No overlapping EHCI work was found in PR #301,
the Pro11,2 USB Wi-Fi branch, or PRs #551, #550 and #510. The checkpoint is an
exact-stage VM rehearsal followed by an attended native one-shot and USB
report collection.

The mode timing trial starts from `69c6e085` on the same `61111819` base.
It prepares the trackpad queue and displays the checklist before switching
the device mode. It then times the first queue activation and completed
transfer and saves the first payload in the release-bound USB report. The
feature readback moves to the end of capture, before mode restoration.
The scope is the EHCI trackpad trial, its control completion timestamp,
and its fixtures. The current open PRs and Pro11,2 USB Wi-Fi branch have
no overlapping EHCI work. The native checkpoint follows the exact-stage
VM rehearsal and uses the same Ubuntu recovery and prepared USB workspace.

The raw endpoint trace starts from `936d6c77` on integration base `61111819`.
The current `origin/main` at `c523e036` and open device scopes have no
overlapping EHCI changes. Keep the HID replay and endpoint `0x81` queue from
the last trial, record a length distribution and bounded raw samples, then
poll the sibling endpoint `0x84` separately in the same feature mode.
Compare with Ubuntu USB completions from this unit. Scope is the attended
EHCI trackpad trial, its queue fixture and existing USB report. The next
checkpoint is exact-stage VM rehearsal and an attended one-shot with Ubuntu
recovery.

The Wellspring recovery trial starts from `029910c2` on base `61111819`.
`origin/main` at `c523e036` and the open device scopes have no overlapping
EHCI changes. If an eight-byte response arrives on `0x81` before a valid
frame, the attended profile will pause at a verified retired request, select normal
mode, wait at least 1 ms, and retry Wellspring mode once. It will preserve
the queue head and data toggle, record the before and after results, and
save the report to the prepared flash drive. Scope is the existing EHCI
trackpad trial and its fixtures, with an exact-stage VM rehearsal before
the native one-shot. [Linux mode recovery](https://github.com/torvalds/linux/commit/fc1e8a6f129d87c64ac8e58b50d9dfa66217cfda)

The desktop trackpad block starts at `ea08f5c9` on base `61111819`.
`origin/main` at `93e10a44` and the open device scopes have no overlapping
EHCI input work. The captured topcase will feed the existing desktop mouse
queue from a resident EHCI worker and reuse the verified Wellspring recovery.
The attended boot will open a pointer and physical click checklist in Text
in the regular compositor. After the desktop exits, it will retire the topcase
controller and save the release-bound report through the separate flash
controller. Scope is EHCI trackpad ownership, the boot profile and desktop
checklist. The checkpoint is exact-stage VM rehearsal and native acceptance
on this unit.

The desktop USB follow-up starts from `7ed554ef`. The first desktop run
confirmed working trackpad input with the operator and returned to Ubuntu,
but the flash save failed. A read-only replay using the exact initramfs and
attached drive reproduced the writable-admission refusal. The follow-up
consumes `origin/main` at `93e10a44` and the boot-inode repair in PR #554.
Scope is integrating the landed fix, replaying this unit's USB workspace, and
verifying the same desktop checklist with a native flash report.

The malformed-frame trace starts from `628deda5` on `93e10a44`. The
`37de62ed` integration baseline and open device scopes have no overlapping
EHCI input changes. The resident `0x81` worker will retain a bounded set of
rejected frame bytes and the observation timing before republishing the
transfer descriptor. Scope is diagnostic capture and its fixture. The
attended retry will use the same desktop checklist and release-bound USB
report.

The combined desktop input block starts at `ecc9e0c4` on `93e10a44`.
`origin/main` at `37de62ed` and open PRs #551, #550, #510 and #301
have no overlapping EHCI input work. The captured keyboard and trackpad
share one transaction translator and will run under one EHCI worker. Scope
covers the periodic queues, the desktop checklist and its VM rehearsal.
Native acceptance requires built-in typing, pointer motion and clicking in
the compositor, safe retirement and a release-matched flash report.

The combined-input recovery block starts at `90f0d3b3` on `93e10a44`.
`origin/main` at `54632d47` and open device scopes have no overlapping
EHCI work. Scope is the captured topcase queue instrumentation, an early
report on the separate flash controller, and the attended desktop exit
path. The next trial will bound the observations, count keyboard reports
without retaining keystrokes, and keep an independent pre-desktop report
if input failure prevents the final report.

The three-boot repeatability check starts at `a1f21d9a` on `93e10a44`.
`origin/main` at `ae1a64d8` and the open device scopes have no overlapping
EHCI work. It reuses the accepted `3388f68afd5dc712` payload and checklist.
Only the staging identity changes so each boot can write two new files to
the same workspace. Collect and verify each run before arming the next.

The persistent Wellspring recovery block starts at `5086e27a` on
`93e10a44`. The integration tip `917e7c5c` and the open device scopes have
no overlapping EHCI work. Scope is the model-gated desktop trackpad's
startup retry policy, transport fixture and native reports. The retry
uses the observed eight-byte `0x02` response, keeps the captured shared
frame list and keyboard queue, and records the result of each attempt.
The checkpoint is a native desktop run with both reports verified.

Qualification of the revised recovery begins at `4342f2a5` on `93e10a44`.
The integration tip `d29abcf1` and open device scopes have no overlapping
EHCI work. Reuse the `be59d55498834452` payload across three attended warm
boots. Bind each startup and final report to its own release and collect
each pair before arming the next boot. Reassess trackpad initialization if
the persistent eight-byte response stream recurs.

The desktop saved-file block starts at `c6fbdbc4` on `93e10a44`.
The integration tip `e1b4ae47` and the open device scopes have no
overlapping EHCI storage work. Scope is a bounded desktop trial using
the captured flash controller and the selected exFAT workspace. Text
will edit and reopen one release-bound document while the keyboard and
trackpad run. The checkpoint includes startup and final USB reports,
safe controller retirement and Ubuntu readback of the edited file.

The display-brightness block starts at `c324781e`, with merge base
`93e10a44` and integration tip `5cb57eab` inspected. It reuses the local
desktop and flash-report path from `75525ae902f943ab`. Scope is the captured
Sandy Bridge LVDS backlight provider, its host fixture and one attended
Settings trial. PR #301 covers guarded Intel GPU ownership and GT reset.
This block leaves GPU ownership and modesetting with firmware and has no
dependency on that PR. The checkpoint is a visible dim and brighten in
Settings, hardware readback, and both release-matched USB reports.

Ubuntu exposes `acpi_video0` for the internal LVDS panel. On this unit,
switching Ubuntu's brightness from index 15 to 12, 7 and 14 moved the
Intel CPU PWM duty at `0x48254` from `0x0710` to `0x05a6`,
`0x034c` and `0x0690`. Restoring index 15 restored `0x0710`.
The PCH period stayed at 1,808 and both PWM enable words stayed
`0x80000000`. Source `2bbb3e0b` adds the trial-only Settings provider
with the exact GPU, PCH, DSDT and PWM-state checks. Release
`4befbb5325d5ed2f` passed both exact VM paths, with the provider
unavailable in Q35 and both USB reports verified. Its installed recovery
is `c1a8e397a41363dc`.

The November 27 native trial passed. Settings initially read 94%. The
operator saw the panel dim and brighten, and the register readbacks
matched all 68 requests across 30–76%. Exiting restored the original
duty of 1,707 out of 1,808. The built-in keyboard matched the Text
checklist and the trackpad recorded 4,678 reports with zero malformed
frames. Ubuntu verified both reports directly from the EHCI flash
workspace after return. The read-only allocation check passed with 145
files and 153 clusters, and all pre-existing user files were preserved.
The one-shot entry was consumed, and the exact payload and reports are
archived outside `build`. Brightness is enabled by the explicit
`--ehci-desktop-brightness` recipe on this unit.

The built-in speaker block starts at `29fe70a9` on merge base `93e10a44`,
with integration tip `dc4a48d3` and the open device scopes inspected. It
adds an opt-in Intel PCH HDA and Cirrus CS4206 speaker profile, a codec
fixture and an attended Settings trial using the accepted live EHCI
workspace. It uses the built-in speaker and bass routes from this unit's
Ubuntu capture. The checkpoint is audible left and right playback,
verified stream stop, and both release-matched USB reports after Ubuntu
return.

Source `53ce0ca9` and release `f88d28de4f58200d` verified the enabled
CS4206 routes, five completed test streams and muted stop. The operator
heard two of the intended three cues at each setting, so audible stereo
coverage remains incomplete. Ubuntu verified both startup and final
reports and a clean allocation check with 147 files and 155 clusters.
An Ubuntu PipeWire comparison with longer gaps and three pitches also
produced two audible cues. PipeWire showed the same gain for both
channels, with the analog sink mapped to front left and front right.

Source `109b1f19` and release `024a87e1e8d4bf42` used the longer gaps and
three pitches. The operator identified a broken physical left speaker
on this laptop. Right-speaker output was audible. SrvrOS completed all
three playback attempts without controller errors, stopped the stream
and read back the disabled amplifier GPIOs. Audible left-channel
coverage remains open. The desktop checklist timed out, and the
automatic exit saved both reports and returned to Ubuntu. Ubuntu
verified both files, retained all pre-existing user files and verified
149 files and 157 clusters in the read-only allocation check. The
accepted brightness profile and known-good recovery payload were
retained alongside the speaker trials.

The fan and CPU temperature block starts at `ac1971f4` on merge base
`93e10a44`, with integration tip `dc4a48d3` inspected. Open PRs #567 and
#301 cover graphics, with no telemetry dependency. Scope is the observed
Sandy Bridge thermal signature, one SMC exhaust fan, and an automatic
System Sensors trial with startup and final reports on the EHCI workspace.
The checkpoint is fresh boot-CPU and package temperatures, an exhaust fan
RPM reading, increasing sample counts, and normal return to Ubuntu.

Ubuntu exposed one Exhaust fan with a firmware range of 2,000–6,200 RPM.
The live DSDT matched the captured table byte for byte. Its APP0001 SMC
declares I/O `0x300–0x31f` and IRQ6. SrvrOS uses the data and command
ports at `0x300` and `0x304` for metadata and reads of `FNum` and
`F0Ac`. The fan remains under firmware control. The i5-2415M reported
CPUID signature `0x206a7`, core and package thermal support, and a 100 °C
reference from MSR `0x1a2`.

SrvrOS `70118226` with SrvrApps `ab69301` passed the native telemetry
trial in release `5e4d9efffb95d338`. System opened directly on Sensors
and reported both providers fresh. CPU core and package read 77 °C at
startup and 65 °C at exit. The fan read 3,100 and 2,182.75 RPM at those
checkpoints. Both sample counts advanced from 1 to 27 during the
25-second desktop trial. SMC completed 30 transactions with zero
failures and reached a transaction boundary before shutdown. Ubuntu
returned automatically, verified both flash reports and preserved all
existing user files. The read-only allocation check passed with 151
files and 159 clusters. The exact payload and reports are archived
outside `build`. This verifies the boot CPU and package readings on
this unit through the explicit `--ehci-desktop-telemetry` profile.

The battery and charger block starts at `c0881211` on merge base
`93e10a44`, with integration tip `dc4a48d3` inspected. Open graphics
work is independent. Scope is the exact unit's read-only SMC battery and
adapter keys, the existing cached battery interface and an attended
System Sensors trial. The checkpoint is fresh connected, disconnected
and reconnected readings, signed current, and both EHCI flash reports.
The SMC path requires no EC/SCI or AML ownership.

Ubuntu's charger cycle correlated SMC `ACIN` with ADP1 and the signed
`B0AC` current with BAT0 discharge. The sampler also verifies `BBIN`
battery presence and reads `B0AV`, `B0RM`, `B0FC` and `BRSC` for
voltage, remaining and full charge, and gauge percentage. Matching ACIN
reads bracket each sample. The SMC gauge was 98% while Ubuntu's BAT0
reported 92% during the comparison. Those values retain their respective
provider identities.

Source `f0651539` and native release `0cb82183e1678a63` passed the
three-phase System Sensors trial. Each phase used three consecutive
fresh samples. The accepted checkpoints recorded 12.433 V and 0 A on
AC, 12.234 V and −1.382 A unplugged, then 12.418 V and 0 A after
reconnect. The SMC gauge read 98% at each checkpoint. Twenty samples
completed with zero rejections, and SMC reached a transaction boundary
before shutdown. Ubuntu returned automatically and verified both reports.
The read-only allocation check passed with 153 files and 161 clusters,
and all existing user files were preserved. The release and reports are
archived outside `build`. This unit uses the explicit
`--ehci-desktop-battery` recipe for the read-only trial.

The integration check starts at `c28c8fd0` and brings in shared baseline
`dc4a48d3`. The conflicts overlap the Air6,1 storage work in the kernel
boot dispatch, hardware staging, and the exact-stage VM harness. Keep
both machines' paths and the published SrvrApps Sensors revision. The
checkpoint is one attended native desktop boot with built-in keyboard
and trackpad input, the Text save and reopen check, both USB reports,
and Ubuntu return before merging the bring-up PR.

The integrated source `513def33` booted release `7cf2eafd5fb1972a` on
this MacBook. The 1280 × 800 desktop checklist passed both pointer axes,
maximize and restore, and pointer-driven exit. EHCI recorded 1,025 valid
trackpad reports, five click presses and releases, and 28 valid keyboard
reports. Text saved and reopened the 550-byte document. Its original
542 bytes were preserved and the edit contained `Ehci-42` followed by
a newline. The trial's exact-text check requires only the seven-character
suffix and reported `INCOMPLETE` for that check. The trackpad mode was
restored and both EHCI queues retired safely.

Ubuntu consumed the one-shot entry and verified the startup and final
reports, the recovery payloads, and all previous user files. The read-only
allocation check passed with 156 files and 164 clusters. The exact payload
and both reports are archived outside `build`. The exact-stage VM passed
the desktop and keyboard-only exit paths. The integrated branch also
passed the EHCI hub and xHCI console smokes and the Air6,1 SSD probe's
foreign-platform refusal.

The wired Ethernet block starts from merged baseline `24feebdd`. The
open Air6,1 and Air7,2 graphics PRs and the Apple Silicon runtime PRs
have no Ethernet dependency. This checkout owns the exact BCM57765
`14e4:16b4` revision `10` at `02:00.0`, its standalone RAM boot
recipe, and the EHCI USB reports. Ubuntu's `tg3` reports firmware
`57765-v1.37`, PHY address 1 with ID `0362:5e44`, and a negotiated
1 Gb/s full-duplex link. BAR0 and BAR2 are each 64 KiB.

The first native checkpoint is PCI and ASIC identity, bounded PHY
register reads, carrier and link mode, verified MMIO retirement, and
two release-matched reports after Ubuntu returns. It precedes reset
ownership, descriptor and DMA setup, and packet exchange. The standard
network provider selection stays outside this probe.

Release `d6053aaf8786343a` enumerated the controller natively and
saved both reports. The first ASIC gate compared a truncated value
against the full register. The native probe refused before MMIO and
returned to Ubuntu. The privileged Ubuntu PCI read confirms raw ASIC
revision `0x57785100`. The retry uses that exact value.

Source `a23334fc` and release `c12c6db3391e7bc4` passed the native
link checkpoint. PCI memory decoding and bus mastering were already
enabled in D0. The probe used the existing decode, issued read commands
to PHY address 1, and observed ID `0362:5e44`, BMSR `0x796d`, and
auxiliary status `0x871c`. These decoded to carrier at 1,000 Mb/s
full duplex and matched Ubuntu. The temporary BAR mapping retired with
MDIO idle and the captured PCI state intact. Both startup and final
reports verified after the automatic Ubuntu return. The read-only
allocation check passed with 160 files and 168 clusters. The exact
payload and both native attempts are archived outside `build`.

The link checkpoint used no packet rings or DMA and registered no
network provider. The next acceptance step is a BCM57765 packet test
with bounded DMA ownership and retirement, followed by the normal
network stack's DHCP and local gateway checks. The Linux
[tg3 register definitions](https://github.com/torvalds/linux/blob/master/drivers/net/ethernet/broadcom/tg3.h)
provide the PHY status reference.

The packet block continues PR #568 from device source `6606f6e7` and
integration base `24feebdd`. This unit owns the BCM57765 polling path,
its early-boot recipe and EHCI reports. The open graphics, desktop login,
shared memory and installation export PRs have no Ethernet overlap.
The trial will verify an exact frame through the internal MAC loopback,
switch to the physical link for DHCP through the existing IPv4 stack,
then retire the provider and DMA before returning to Ubuntu. It uses a
single standard receive ring, receive return ring and send ring. The
startup report is saved before packet DMA is admitted.

Native releases `94abe4b864708a88` and `68a8a7c71f096dcc` refused
before enabling packet DMA. The second run isolated the refusal to the
firmware's SRAM window selector, which was left at `0x0c04` with the
packet engines idle. Both reports from each run verified after Ubuntu
returned. The retry accepts that exact selector and restores it after
each indirect SRAM access.

Source `3db072e0`, release `4236ecafdcb7e339`, passed the native
packet and DHCP trial. The MAC loopback returned the exact 60-byte frame
with one TX and one RX completion. After loopback was disabled, the
existing stack completed one Discover, Offer, Request and ACK on the
wired link and configured IPv4 and a default router. DHCP took 1,846 µs
in the bounded poll. Across both phases, all three TX and three RX
descriptors completed, with zero drops and zero reported read/write
DMA errors. The trial retired the provider, stopped bus mastering and
released the DMA allocation. The exact-stage VM confirmed refusal on
foreign hardware, both USB reports and one-shot return.

Ubuntu verified both native reports and the retained recovery payloads.
The read-only exFAT check passed with 166 files and 174 clusters. Earlier
workspace files were preserved. All trial payloads and reports are
archived outside `build`. This is an opt-in polled boot trial. Ordinary
desktop networking and link loss/reconnect remain separate acceptance
work.

The desktop cable block continues PR #568 from `35c8456e` on
`24feebdd`. It extends the BCM57765 lifetime across the existing EHCI
desktop and adds an attended checklist to the compositor. The open
graphics, login, shared-memory and export PRs do not touch this provider
or the cable state machine. The checkpoint is connected DHCP and
gateway traffic, observed cable loss and address retirement, renewed
DHCP and gateway traffic after reconnect, and both USB reports with
clean topcase, network and flash retirement.

Release `7dd94caf8a4f6945` passed connected DHCP and gateway echo on
the desktop. Unplugging cleared carrier, IPv4 and the resident worker.
Reconnect restored 1 Gb/s carrier and completed the Discover transmit.
The second DHCP round exhausted its poll count after 48,395 µs before
the time-based retry. Text startup also cleared the first cable prompt
after the compositor had logged it. Both native reports were verified,
and DMA retirement and Ubuntu return succeeded. The next candidate
keeps the prompt visible across app launches and paces DHCP polling so
the existing elapsed-time retry can run.

Source `4a60c26d`, release `fd24bb312a64131f`, passed the attended
desktop cable cycle. Text opened the checklist and the compositor
recorded all three phases. The initial connection and reconnect each
accepted a DHCP Offer and ACK, received a gateway echo and started
the same resident polling worker. Unplugging cleared IPv4 and the
default router and parked the worker. The paced DHCP rounds took
15,311 µs and 19,492 µs and needed one Discover each. The host fixture
separately proved the elapsed-time retry when the first Discover
was lost. The VM exercised the checklist, foreign-platform refusal,
both reports and one-shot return.

The native controller completed ten TX and fourteen RX descriptors
with zero drops, then stopped bus mastering and released DMA. Topcase
and flash retirement succeeded. Ubuntu verified both reports and all
previous workspace files. The offline exFAT check passed with 170
files and 178 clusters. The payload and reports are archived outside
`build`. The desktop cable recipe remains explicit. Ordinary boot
and sustained multi-cycle networking have separate acceptance.

The next work block enables the exact MacBookPro8,1 BCM57765 on ordinary
desktop startup from integration baseline `24feebdd`. The local branch
owns the provider, wired carrier and DHCP lifecycle, and release-specific
desktop trials in draft PR #568. The open graphics, login, shared memory
and export work has no Ethernet dependency. First qualify the staged
desktop in the VM, then boot with carrier present and absent and measure
gateway traffic through three cable cycles. Verify both flash reports
and Ubuntu recovery after each boot before recording acceptance.

Source `8d5af090`, connected-start release `657931e51d2152c8`, booted
the production wired provider with carrier present and acquired DHCP.
The desktop measured 35 gateway replies from 35 requests over 18.7
seconds. The controller completed 51 TX and 51 RX descriptors with zero
drops, then released DMA and stopped bus mastering. Ubuntu verified both
flash reports and preserved the existing workspace files. The offline
exFAT inspection passed with 172 files and 180 clusters. The same source
passed disconnected startup and three cable cycles on release
`e0c0bff8e7ef17ae`. The desktop opened without carrier or an IPv4 lease.
The first cable connection and all three reconnects negotiated 1 Gb/s
full duplex and acquired DHCP. Each unplug cleared IPv4 and the default
route while leaving the resident receive worker running. Each connected
phase returned all 35 gateway echoes over 17.4 seconds, for 140 of 140
across four phases. The controller completed 230 TX and 312 RX descriptors
with zero drops and verified DMA retirement. Ubuntu verified the hashes
of both reports and preserved the existing workspace files. The offline
exFAT inspection passed with 174 files and 182 clusters.

### Internal BCM4331 Wi-Fi

This block uses integration baseline `24feebdd`, the working Ubuntu `b43`
reference, and the verified EHCI report path. The captured PCIe function is
`03:00.0`, `14e4:4331` revision `02`. Linux reports chip package `09`, BCMA
ChipCommon revision `25`, D11 revision `1d`, and PCIe core revision `13` in
hex. Its HT PHY is type 7, revision 1. Firmware `784.2` joined the 2.4 GHz
test network on channel 10 and returned all four interface-bound gateway
probes while Ethernet stayed up.

The first SrvrOS checkpoint owns the exact MacBookPro8,1 PCIe and BCMA
probe, isolated boot recipe, and two release-specific flash reports. It
reads the chip and core topology and verifies restoration of temporary PCI
access before returning to Ubuntu. Firmware and board data, passive scan,
authentication, and DHCP on the wireless interface are subsequent native
checkpoints. The MediaTek work from PR #19 supplies Wi-Fi service and IP
stack references. The active Pro11,2 branch at `bf7a0112` covers external
USB Realtek hardware. It does not share the BCM4331 PCIe transport.

The first native release `867b4df92cd39cdc` read the expected ChipCommon
ID `13924331`, capabilities `58500000` and EROM pointer `18107000`.
Ubuntu left PCI bus mastering enabled across the warm reboot, so the
probe skipped the movable BAR window. Both reports and Ubuntu return
verified. The retry clears BME and checks PCIe transaction drain before
switching the BAR window. It restores the original selector and memory
decode, with DMA fenced through the return to Ubuntu.

The retry `dbe360115542ce8e` fenced DMA and read the EROM. Its parser
stopped at the PCIe core's 64-bit bridge aperture. Release
`a562b8bab2297e39` consumes those descriptors while admitting only the
captured 4 KiB core windows. It verified ChipCommon, D11 and PCIe at
`18000000`, `18001000` and `18002000` and the D11 wrapper at `18101000`.
The wrapper reported the inherited D11 clock enabled and reset clear.
All six reports from these three boots saved and Ubuntu verified each
return. The board-data follow-up samples the clocked PHY and temporarily
selects the board ROM pins with verified restoration before firmware work.

Release `81792b9f74d35454` identified HT PHY type 7 revision 1 and analog
revision 9, matching Ubuntu. It read revision 9 of the 220-word board ROM
with a valid CRC after selecting its pins, then restored the selector,
pin mux and mappings. Both flash reports verified and both Ubuntu links
came back. The next isolated recipe pins Ubuntu's D11 microcode bytes and
checks for a fresh `784.2` firmware response with the MAC disabled and DMA
fenced. PHY initialization and the channel 10 network trial follow.

Release `57f79380ace8e3fd` wrote all 10,804 microcode words. The warm
D11 state immediately reasserted its DMA interrupt after the interrupt
clear, so the probe stopped before it started the PSM. Both flash reports
and Ubuntu return verified. The retry uses a bounded D11 reset to clear
the inherited device state and verifies the HT and PLL clocks before
loading the same microcode.

Release `6a13ab07775b6428` passed the D11 reset and clock checks and
bootstrapped the complete pinned microcode. The PSM raised a fresh MAC
suspend event and returned firmware revision `784.2`. It halted with the
MAC disabled and PCI bus mastering fenced. Both USB reports verified,
the workspace allocation check passed with 186 files, and Ubuntu resumed
with both links up. The next native checkpoint is HT PHY and radio
initialization and passive receive on channel 10. Association, WPA2 and
interface-bound DHCP and gateway traffic remain to be verified in SrvrOS.

The channel 10 block starts from `fc1cb4f2` and fetched integration
baseline `24feebdd`. It owns the BCM4331 HT PHY and radio initialization,
passive receive, beacon matching, and release-specific EHCI receipts.
Use Ubuntu's working channel 10 session to measure the radio sequence
and check timing and receive format against the Linux driver. The first
native acceptance is a bounded receive window with a verified target
beacon and safe retirement. The Pro11,2 USB work at `4226e6f2` and the
open graphics and runtime PRs have separate hardware and paths.

Ubuntu's driver trace recorded the radio power-up, HT table programming
and channel 10 switch. The passive profile keeps the receive setup through
the last HT table and omits the driver's later TX sample calibration.
The associated AP advertises `Demers2.4` at 2457 MHz. The SrvrOS trial
checks the pinned local HT profile and firmware tables, requires fresh
radio calibration status, and validates complete beacon frames.

Release `bfa0d0c0f1f159de` completed the pinned init writes, radio
calibration, HT programming and channel 10 sequence. The receive gate
expected the entire DMA control register to be zero and never started
PIO. Firmware retirement, both flash reports and Ubuntu return verified.
The retry measures the initial control and status, checks disabled DMA
separately, and changes only the direct-FIFO control bits.

Release `c062a4edf12fc2ab` verified the control register's reset default
`0x40`, inactive RX DMA and PIO admission. It delivered one frame with
channel word `0x57`, which identifies channel 10 and HT PHY. It did not
match the target beacon. Both reports and safe return verified. Release
`f3e4d76b26c3d17f` acknowledged 31 receive events and read one frame whose
data repeated the channel word at the expected frame control offset.
Both reports and safe retirement verified again.

An Ubuntu monitor comparison on 2457 MHz reported zero target beacons
with forced PIO and 58 with DMA over identical eight-second captures.
The first PIO comparison had counted tcpdump's empty shutdown line as
a frame. Ubuntu's default DMA driver and both connections were restored.
The next trial uses a bounded DMA64 receive ring on the verified D11
engine. It checks all DMA channels are idle before enabling bus mastering,
posts a finite batch of receive buffers, and verifies the engine, PCI
fence and ring are retired before releasing memory. The exact-profile
trial leaves transmit queues disabled.

Release `7a49dd4251a58927` initialized the radio and saved both reports.
The DMA preflight stopped at channel 1 before granting bus mastering.
Readback with Ubuntu confirmed the BCM4331 has six TX register banks
and only one RX bank. RX control and status read all ones in channels
1 through 5. The revised preflight requires that exact topology while
checking the real RX and all six TX engines are disabled.

Release `116b5ca72139453e` initialized the radio and armed the RX ring.
The hardware pointer stayed at zero and no beacons were captured. The
MAC suspended and PCI bus mastering was fenced, but the RX engine did
not confirm disable. The trial withheld its DMA pages and saved both
reports before Ubuntu returned. The next retry verifies the ring base
before granting bus mastering, enables RX before posting descriptors,
and can hold D11 in reset after fencing PCI if RX retirement stalls.

Release `84541853f67eb293` verified normal RX shutdown, PCI fencing, and
ring clearing with zero DMA pages retained. The active descriptor moved
to `0x10`, but no frame completed. Both flash reports, workspace integrity
and Ubuntu return verified. The next retry supplies the Linux driver's
post-PHY MAC timing, capability and PHY information to the firmware.

Release `77845b0ad46fd3cb` (`6c7ef299`) passed the exact-stage VM check
and returned `BEACON_OK` on the MacBook. D11 firmware `784.2` reached
active state after HT calibration and channel 10 tuning. Five DMA frames
completed with no timeout. Three were checksum-valid `Demers2.4` beacons
with channel 10 in the hardware receive header and beacon information.
The MAC suspended, the RX ring stopped and cleared, PCI bus mastering
was fenced, and all DMA pages were released. Both flash reports verified.
The workspace allocation check passed with 200 files and zero leaks or
mismatches. Ubuntu returned with Ethernet and Wi-Fi connected. The exact
payload and reports are archived in the local recovery directory under
`77845b0ad46fd3cb`. Association and wireless IP remain subsequent tests.

The station trial starts from `f50c74bf` with fetched integration baseline
`24feebdd`. It owns BCM4331 D11 transmit and station lifecycle, a bounded
Demers2.4 connection recipe, and the two existing EHCI receipts. The
first checkpoint is Open System authentication and association with
verified wireless transmit status. Then use the existing WPA2 handshake
and software CCMP code, and qualify an interface-bound DHCP exchange.
The USB MediaTek driver from merged PR #19 and the Pro11,2 USB trials
are independent transports. PR #568 tracks this device branch. The open
graphics and runtime PRs have no overlapping D11 work. Keep the accepted
passive release and Ubuntu recovery available throughout.

Release `cbd2537e8ca4d612` (`691a58c9`) passed the exact VM rehearsal and
native station test. The AP acknowledged the Open System authentication
and association frames and returned status 0 for both. The station sent
an acknowledged disassociation. RX and TX stopped and PCI bus mastering
was fenced. Both flash reports verified, and Ubuntu returned with both
links up. The station radio profile includes the TX gain calibration from
this unit's Linux trace. Ubuntu's sanitized b43 capture confirmed the
1 Mb/s management header and the D11 transmit queue.

Release `5ae54bef0deab874` from `00355005` passed the exact-stage VM
rehearsal and the native association, WPA2 and DHCP trial. The AP
acknowledged authentication and association. The four-way handshake
verified M3 and the GTK, and the AP acknowledged M4. The bounded IPv4
probe selected only `bcm4331` and observed one Discover, Offer, Request
and ACK over CCMP. Linux supplied fresh per-trial entropy and the PMK
from the active profile. The receipt verified software key retirement,
acknowledged disassociation, stopped RX and TX, fenced PCI bus mastering,
and zero retained DMA pages. Both flash reports and the offline allocation
check passed with 204 files. Ubuntu returned with Ethernet and Wi-Fi up.
The collector archived the reports and manifest, removed the temporary
credential payload, and restored the credential-free association entry
alongside the known-good recovery.

The gateway and reconnect trial starts from `76d2ee02` with integration
baseline `24feebdd`. It extends the BCM4331 station trial and its existing
flash receipts. It uses the shared bounded network connection scopes to
verify gateway echo replies before and after an acknowledged disconnect,
fresh association, WPA2 handshake and DHCP exchange in the same boot.
The other Pro's external USB transport remains independent. PR #568
carries the device branch. There is no overlap with the current graphics
and runtime work. Keep the accepted passive and association payloads and
Ubuntu recovery available.

Release `c0aab7606708081f` (`b75e7929`) passed the exact-stage VM
rehearsal and returned `RECONNECT_OK` on the MacBook. The first
connection completed WPA2 and DHCP and received five of five matched
gateway echoes. The disconnect was acknowledged, cleared IPv4 and the
default route, and retired the software keys. After a 500 ms interval
with the network link down, the station rejoined the same AP. It verified
a distinct authenticator nonce, completed a fresh DHCP exchange, and
received five of five gateway replies again. The final disconnect and
provider retirement completed, all 26 transmissions had acknowledgments,
and both DMA queues stopped with no retained pages. Both flash reports
verified and the offline allocation check passed with 206 files and zero
leaks. Ubuntu returned with both links up. The collector restored the
credential-free association entry and removed the temporary payload.

The desktop Wi-Fi work starts from `1a24c9c1` with integration baseline
`24feebdd`. The BCM4331 will publish the validated `Demers2.4` network
through the existing Settings service and use the normal network worker
after DHCP. Scope covers the BCM4331 desktop owner, fixed-channel Wi-Fi
publication, and the EHCI desktop checklist and reports. The existing
network stack selects a single adapter per boot. Use a provisioned Wi-Fi
desktop boot for this trial while retaining the wired desktop profile and
Ubuntu recovery. PR #568 carries the device branch. The Pro11,2 USB Wi-Fi
owner and the graphics and runtime PRs have separate hardware and scope.

Desktop release `d6defd5b7a97090b` uses SrvrOS `24738e27` and SrvrApps
`6818e00`. The exact-release VM verified navigation from Settings to Wi-Fi,
report saving, platform refusal, and the Ubuntu boot fixture. The MacBook
returned `DESKTOP_OK`. Settings issued Connect, Disconnect, and Connect
again to `Demers2.4` on channel 10. Both connections completed WPA2 and fresh
DHCP, then received 14 of 14 gateway replies. Disconnect cleared the lease,
route, and keys. The TX ring wrapped with 45 acknowledged transmissions,
and the driver released the RX and TX DMA allocations. Both flash reports
matched their recorded hashes. The offline exFAT check found 208 files,
216 allocated clusters, and no leaks or bitmap mismatches. Ubuntu returned
with its default intact, and the collector restored the credential-free
entry and removed the temporary private payload. The native run record is
`build/review/macbookpro8-1-ehci-trial-d6defd5b7a97090b/run.json`.

The signal-loss qualification starts from device commit `4f044783` with
integration baseline `24feebdd`. PR #568 carries the work. The scope is
passive observation of the associated BCM4331 access point and a bounded
gateway check when the signal returns. The instrumented desktop trial
retains the behavior of the previously accepted connection owner so it
can establish whether recovery already works. The trial depends on an
attended interruption of `Demers2.4`, the existing private station profile
and matching EHCI workspace. Next checkpoint is the exact-stage VM boot,
followed by the native signal-loss and restoration capture. The Pro11,2
USB Wi-Fi transport has a separate acceptance record.

Signal-loss candidate `6c3a127638e660eb` (`ef27c918`) passed the
exact-stage VM and brought up the native BCM4331 and both input queues.
Text opened the checklist. The desktop reached its 180-second deadline
with no recorded pointer or keyboard activity and no Connect request.
The run is incomplete before the outage step. Both flash reports were
verified, the offline allocation check passed with 210 files and no leaks,
and Ubuntu return and private-payload cleanup were confirmed.

The retry `575c07efdf1118a4` (`a13b854d`) recorded the Settings
connection, WPA2, DHCP, baseline beacon tracking and 14 gateway replies.
It then recorded a manual disconnect and reconnect from System, and all
14 gateway echoes succeeded again in the new epoch. No beacon outage was
measured during the original connection, so RF recovery remains open.
Both flash reports and Ubuntu return were verified, and the exFAT check
passed with 212 files and no leaks. The checklist now identifies the
router or access point as the control for the outage.

The local receive-gap trial starts from `551901ee` against integration
baseline `24feebdd` on PR #568. The owner cannot interrupt the access point.
The replacement trial keeps the normal desktop, station and gateway in
use, and temporarily drops received frames at the BCM4331 driver boundary.
It measures the original connection before, during and after that gap.
Scope covers the BCM4331 probe, the automatic desktop trial and release
reports. It depends on the existing station profile and EHCI workspace.
The previously staged attended router trial has not been armed.

The unused router candidate `08447922b7838c8b` was superseded without
arming a native boot, and its temporary private payload was retired.
The first automatic local trial `634b61584f369b05` (`83c2fc03`) associated
and completed WPA2. DHCP failed before the injection began, so the
trial returned incomplete. Both flash reports, 214 intact files, and
Ubuntu recovery verified. The retry delays automatic Connect until
after desktop startup and records DHCP Discover, Offer, Request, and ACK
counts in the final report.

The delayed retry `8cf559613c3b0b22` (`e982b06b`) completed WPA2
and recorded one Discover, one accepted Offer, one queued Request and
zero accepted ACKs before the two-second DHCP bound. Both reports
verified and Ubuntu acquired its lease after reboot. The next bounded
candidate adds one Request retransmission for the local BCM4331 trial
within the existing paced DHCP scope and deadline. Shared DHCP parsing,
lease checks and the policies of other callers are preserved.

Release `c809111f83871175` (`f4725bbe`) passed the automatic local
receive-gap test. The MacBook completed WPA2 and DHCP on the first
Request and received 14 of 14 baseline gateway replies. The driver
dropped 278 received frames over 15.009 seconds. During the gap the AP
acknowledged the radio transmission of a gateway probe, and SrvrOS
received no IP reply. Reception then resumed and all five gateway
probes replied on the original association and lease. All 29 radio
transmissions were acknowledged, and the provider and DMA retired.
Both flash reports matched their checksums. The offline allocation check
passed with 218 files and no leaks. Ubuntu returned and the collector
removed the temporary private payload. The access point stayed online,
so reacquisition after an access-point shutdown remains open.

The attended out-of-range trial starts from `94360dfd` and integration
baseline `24feebdd` on PR #568. The MacBook will leave and return to the
coverage of the associated Demers2.4 AP with the same flash workspace.
The BCM4331 trial records a measured beacon gap, post-return gateway
traffic and the connection epoch. The existing station recovery behavior
is the subject of the test. Scope covers the trial boot recipe, status
and reports. The Pro11,2 USB provider has separate hardware and scope.

The out-of-range boot `6a40ad67a02ce1a9` (`c090766c`) returned
`INCOMPLETE`. The BCM4331 refused PCI identity or mapping context before
Connect was queued, and the desktop exited at phase zero. No RF gap or
reassociation was observed. The operator reported that walking out of
coverage was impractical. Both flash reports matched their checksums.
The offline allocation check passed with 220 files and the prior files
intact. Ubuntu returned and the collector retired the private payload.
Access-point disappearance and automatic reassociation testing are
deferred at the operator's request. The initialization refusal in this
boot remains open.

Startup investigation starts from `9c59f481` against integration baseline
`24feebdd` on PR #568. The failed release enumerated the BCM4331 at
`03:00.0` but the driver refused admission under a combined PCI and
mapping check. Add separate read-only admission evidence and prove the
existing desktop connection path through three unattended boots of this
unit. Scope covers the BCM4331 startup gate, a startup-only boot recipe,
and the matching flash reports. The existing qualified station profile,
EHCI workspace, and Ubuntu recovery are dependencies. Access-point
outage and automatic reassociation remain deferred.

On source `5e739194`, release `62e9f5ea86fe37c4` passed all admission
checks, WPA2, DHCP and 14 gateway probes. Release `d543cc55e339a0e0`
passed the same early admission and initialized firmware, the PHY,
channel 10, and the receive ring. The first beacon window expired before
the provider became ready. Both releases saved their flash reports and
confirmed hardware retirement and Ubuntu return. The earlier combined
PCI or mapping refusal did not recur in those two boots. The next
candidate records receive descriptors and validated beacons and allows
one more initialization after verified retirement of the first attempt.

Updated source `13e3c22a` passed three consecutive warm starts in
`a320a74962ddf056`, `9d3710a6d47b032c`, and `d7d63504a27a5668`.
Every start passed the PCI identity, clock, sole-root, and free-MMIO
checks, found the first qualified beacon in 39.674–205.708 ms, completed
WPA2 and DHCP, and received 14 of 14 gateway replies. All three boots
connected on the first attempt. The new retry remains unexercised on
hardware. The original combined refusal did not recur in five diagnostic
starts, so its specific cause remains undetermined. All ten reports
from the investigation matched their recorded flash checksums. Each boot
returned to Ubuntu with hardware retirement and allocation checks verified.

### BCM4331 cold starts (November 28)

Three unattended desktop starts on merged main `117a0294` tested the
existing BCM4331 admission path and provisioned Demers2.4 connection after
an Ubuntu power-off and a manual power-on. The kernel and EFI loader were
byte-identical across releases `2eaa1a38868bc855`, `379dd7a1952a3d6f` and
`89f40a72c9dd7101`. Each release passed its exact-stage VM rehearsal. The
shared driver and trial recipe were unchanged.

All three native boots reported `INCOMPLETE` before radio initialization.
PCI function `03:00.0` still identified as `14e4:4331` revision `02`, but
configuration offset `0x2c` held `0x00d6106b` (Apple `106b:00d6`). The
driver's identity check requires `0x433114e4` (Broadcom `14e4:4331`), the
value sampled while Ubuntu's driver was active before each shutdown. The
clock and kernel-root checks passed and both MMIO windows were free. No
association, DHCP, or gateway probe was attempted. The earlier warm starts
remain verified. The hardware or software transition between subsystem
values remains to be established before qualifying a cold-boot profile.

All six release-matched startup and final reports remained on the exFAT
workspace and matched the recovery archives by SHA-256. All prior files
were preserved and each offline allocation check passed. Each one-shot was
consumed, Ubuntu returned, and the temporary private payload was removed.

#### Cold-start PCI admission correction

Work on `device/macbookpro8-1/bringup` from merged `main` at `117a0294`
is limited to BCM4331 PCI identity admission and its host fixture. All
three cold reports matched this board's `03:00.0` endpoint, class `0280`,
and revision `02`. The local PCI ID registry lists `106b:00d6` under
`14e4:4331` as AirPort Extreme, and [Linux's BCMA board table](https://github.com/torvalds/linux/blob/master/include/linux/bcma/bcma.h)
identifies `00d6` as BCM94331X19. Admit that exact subsystem in the
existing MacBookPro8,1 probe alongside its observed warm-boot value.
The qualified station profile, firmware, clock, MMIO, SPROM and DMA
checks, EHCI workspace and Ubuntu recovery remain dependencies. The
trial checks for the matched subsystem, Demers2.4 traffic, and both flash
reports after Ubuntu returns.

Release `104e80d543d57898` was staged with the old kernel even though its
manifest named the fix commit. Its kernel digest matched the baseline,
and it again refused PCI identity. Both reports verified. The corrected
rehearsals rebuilt the kernel, checked that it contained the new admission
log and matched the staged ELF byte for byte, and ran on a distinct digest.

Source `1c813017` passed two native cold startups in releases
`f472b8457df5db2c` and `20713b95a55d1a47`. Both admitted `106b:00d6`,
matched the expected BCMA cores and PHY, and verified the 220-word
revision 9 SPROM CRC. The provider found its first qualified beacon in
26.354 and 44.860 ms. Both connected to Demers2.4 with WPA2, received a
DHCP ACK, received all 14 gateway replies, and reported `STARTUP_OK`
with clean adapter and DMA retirement. The four corrected-build reports
matched the flash and archive by SHA-256. Previous files, offline
allocation, one-shot Ubuntu return and private payload removal verified.

### Lid and suspend bring-up (November 28)

The next work block starts from integrated `b062ba18` on the existing
MacBookPro8,1 branch. In Ubuntu the ACPI lid device and Apple SMC `MSLD`
agreed over two physical close/reopen cycles. `MSLD` is a one-byte `ui8`
key with `0` open and `1` closed. The DSDT implements `_LID` through a
cached GNVS field. The EC query `_Q20` updates the field and notifies the
lid device. The first native trial uses the existing model-gated SMC
transport to record two cycles and saves both EHCI workspace reports.
Its implementation covers the SMC reader, isolated boot profile and
report verification. It does not claim ownership of the EC or SCI.

Ubuntu selected `deep`. After the lid closed, `systemctl suspend` drove
S3 and the kernel logged low-level resume and suspend exit alongside the
lid-open event. The boot ID and flash mount remained the same. The RTC
fallback deadline had not elapsed and the temporary alarm was cleared.
Native S3 still needs a waking vector and processor context restoration,
firmware sleep and wake handling, and a verified device quiesce and
resume sequence. The lid trial keeps those dependencies out of startup.
The captured FADT points both FACS addresses to the same region and
describes legacy PM1a control at `0x404`. SSDT5 advertises S3 sleep type 5.
These records identify the platform's firmware path for a later isolated
resume test.

Release `639707b0cfcad7d4` verified the startup sample as open but recorded
zero edges and returned `INCOMPLETE`. Both reports, all prior flash files,
offline allocation and Ubuntu recovery verified. The retry adds a sample
count, elapsed time, and on-screen reminders during a 90-second capture.
Release `383069e45f813bbe` reported 897 successful reads in 90.084 seconds
with the lid value unchanged at `0`. The four expected edges remain
unverified. The operator confirmed the lid stayed open during this run.
Both reports matched their archived copies by SHA-256, and the
workspace passed allocation and prior-file verification on both returns.
The attended repeat `080d4028bdb8a4e2` used a byte-identical kernel and a
distinct report release. It passed both close/reopen cycles, with raw
values `0 → 1 → 0 → 1 → 0` over 15.669 seconds. Both reports matched the
flash and archive by SHA-256, all previous files survived, the offline
allocation check passed, and Ubuntu recovery verified. Native sleep was
disabled during the lid trial. The Ubuntu S3 baseline provides the
reference for separate firmware wake testing.

#### Native S3 qualification

Work starts on `device/macbookpro8-1/bringup` at `53ad80a1`, over the
integration baseline `b062ba18`. It depends on the lid sampler from PR
#570. The first checkpoint exercises firmware wake and processor return in
an isolated Q35 guest. The MacBook's sleep controls require a verified
platform path for its `_PSW`, `_PTS` and `_WAK` methods, including EC and
GPE handling. The native EHCI workspace must flush and retire before
sleep, then be rediscovered and remounted after wake before saving the
final report. The normal desktop stays outside the test path.

On `0bf23f73`, Q35 entered S3 and QMP observed the suspended state. A wake
resumed the original SrvrOS kernel stack through the firmware waking
vector. The fixture verified the original kernel root, restored the
zero FACS vector, and retired the low identity mapping and wake frame.
The fixture runs before device drivers and uses a QMP wake source.

Native preflight `f32d2e4f96b80d54` matched the FADT and SSDT S3 object.
The FACS was mapped ACPI NVS at `0x8ad3e000` with zero vectors and Global
Lock bits clear. It found an available identity-map candidate at `0x1000`
and a sole, below-4-GiB kernel root. PM1a control and the lid GPE `0x23`
enable and status bytes all read zero. ACPI SCI mode and lid wake need
explicit setup for a native sleep attempt. The awake preflight saved both
reports to the flash drive, matched their archived digests, passed offline
allocation and prior-file checks, and returned to Ubuntu. The known-good
entry was restored.

Offline ACPICA execution of the captured Apple tables evaluated `_S3`,
EC `_REG`, lid `_PSW`, `_PTS(3)`, and `_WAK(3)` using simulated operation
regions. It showed EC, GNVS, GPIO, and chipset MMIO side effects. Native
execution still needs bounded ownership and rollback for these regions,
followed by EHCI retirement and fresh post-wake discovery. Lid-triggered
S3 and physical lid wake remain open.

The follow-up on `76b1299d` targets the native EHCI workspace lifecycle
and Apple SCI mode entry and rollback. The exact FADT, masked APIC route
and captured ACPI event enables are dependencies. The isolated trial saves the
startup report, retires the first USB owner, exercises the Apple firmware
mode change while awake, and checks a fresh EHCI owner before saving the
final report. The Ubuntu S3 reference traces firmware and EHCI phases.

The awake run `1cca8f213269593c` flushed and retired the first EHCI
attachment and rediscovered the same workspace through a second USB
owner. Its ACPI mode check refused before an SMI command because
firmware left GPE 6 enabled. Both flash reports and Ubuntu recovery
verified. The bounded repeat preserves that observed enable bit, keeps
SCI delivery masked, and requires the original register values on return.

The repeat `6a2b8eeaae69f3ee` entered SCI mode and returned to legacy
mode with the original GPE enable and masked APIC route. Firmware left
the fixed power-button enable bit set. The next candidate restores only
that observed enable halfword after mode exit. The repeat again
rediscovered the workspace and saved both reports.

Release `0a57d01e10e4b689` verified SCI entry and exact register rollback
with APIC delivery masked. It restored the captured fixed event enable,
preserved the firmware's GPE 6 enable and verified clean EHCI retirement
and a fresh attachment. Both reports from each of the three awake runs
matched their archived copies. Allocation, prior files and one-shot
Ubuntu recovery verified.

The Ubuntu reference captured wake-device preparation, ACPI sleep entry,
leave-sleep phases and both EHCI resume callbacks. The existing flash
report had the same SHA-256 before and after S3. Wake arrived before the
RTC alarm and its source was undetermined. The function trace did not
record individual AML method names.

The Q35 USB extension initially resumed the same kernel with the xHCI
BAR unassigned. QMP PCI snapshots confirmed the loss across S3. The
fixture now restores its captured xHCI BAR with memory decode and bus
mastering fenced. It verified fresh USB discovery, a mounted exFAT
workspace and a final report written after real Q35 S3 wake. The report
and original workspace anchor verified after the VM exited. USB starts
after wake in this fixture. Native Apple sleep/wake AML execution and
lid wake arming remain open before an end-to-end native sleep trial.

The next isolated boot targets this unit's Apple AML for EC registration,
lid wake arming, sleep preparation and wake. It depends on the captured
DSDT and SSDT set, the SCI rollback and FACS checks, and the proved EHCI
retirement and workspace rediscovery path. The two flash reports bracket
the sleep attempt. The final report records the kernel wake-vector return
and the lid wake status independently of USB recovery.

Release `b497ba89546bc264` saved and verified both reports, restored SCI
mode, rediscovered the flash drive through a fresh EHCI attachment and
returned to Ubuntu. The AML profile refused before the lid-ready prompt.
Ubuntu readback matched the capture byte for byte and showed a 36-byte
header-only SSDT in the expected set. The profile now accepts that length
with the same exact fingerprint and table count. Native sleep and lid
wake still require an attended trial.

Release `9c63e464c5ba9b71` passed the exact firmware profile and loaded
the Apple AML namespace. It returned to Ubuntu before the lid-ready
prompt. Both flash reports verified, including SCI rollback and fresh
EHCI attachment. The next unattended boot checks namespace admission and
firmware Global Lock ownership, then waits for the lid without entering
S3 while it remains open.

Unattended release `418d208d7499449d` reached the lid-ready prompt on
the MacBook. The captured namespace load needed the verified graphics
operation-region address and a read-only snapshot of the SMBus BAR dword.
Apple AML loaded, `PINI` and EC registration completed, and the SMC
reported an open lid. The run timed out with the lid open, restored SCI
and AML state, and rediscovered the flash drive through fresh EHCI
enumeration. Both reports and Ubuntu recovery verified. An attended
close and reopen remains necessary to test wake arming and S3 resume.

Attended release `d3f2a0e760a3e694` reached the lid prompt. The operator
reported a black screen after reopening the lid and hard-restarted the
MacBook. Both flash files verified, but their initial RTC timestamps
were 82 seconds apart and the second boot mounted the existing startup
report. The final file records that second boot. The first boot left no
wake-vector or post-wake EHCI evidence. S3 entry and the cause of the
black screen remain unverified. The known-good entry was restored after
Ubuntu recovery.

The next native diagnostic keeps the original two report paths. It updates
the startup report after observing lid close, completing the Apple
wake-enable and sleep-preparation methods, and reading back the lid GPE
arm. Before requesting S3 it flushes and retires USB, then rechecks the
lid and wake registers. A repeat boot with the same release preserves
that checkpoint and records the restart in the final report.

Port 0x80 checkpoints mark the S3 request, real-mode entry, protected-mode
entry, long-mode entry, and return to the kernel stack. The resume stub
captures PM1 and lid GPE status before cleanup, with framebuffer writes
muted through report collection. The on-screen checklist asks the
operator to observe the front sleep light as independent entry evidence.
A stop before USB is available leaves only the pre-sleep checkpoint on
the drive. Early port 0x80 checkpoints need a hardware POST reader.

Release `aa576b5c0e009fb9` saved the pre-sleep checkpoint on the flash
drive. It verified lid close, Apple `_PSW` and `_PTS`, and the lid GPE
enable readback. PM1 control was `0x0001`, PM1 status was `0x0001`, and
the lid GPE status byte was `0x00` at that checkpoint. The operator
saw the front light illuminated with the lid closed and extinguished
after reopening. The screen stayed black and the operator held the
power button for ten seconds, then booted Ubuntu. The final report
was absent. The checkpoint precedes the S3 request and there is no
native wake-vector record. The offline flash allocation check passed
with 265 files and all pre-existing files preserved. Ubuntu recovery
and restoration of the known-good entry verified.

The next native diagnostic uses the inactive BCD RTC seconds-alarm byte
for checkpoints that can be read in Ubuntu after a hard restart. The USB
startup report records the original alarm and the expected release tag
before the byte is borrowed. The trace requires the RTC interrupt and
ACPI RTC wake enables to be off. It leaves clock time and the minute and
hour alarm fields alone. The marker distinguishes USB retirement, the
S3 request, an in-place return, the real-mode waking vector, each
processor mode, kernel stack, wake method, and post-wake USB. Normal
completion restores the original byte. After an interrupted run Ubuntu
can restore the original disabled alarm after matching its own preboot
snapshot and the tagged startup report.

The lid remains the primary wake source. A brief power-button press
while the light is still pulsing after reopening can test a separate
fixed wake source. The report records the power-button status and only
accepts lid wake when it has lid GPE evidence without that fixed event.
A request marker alone does not demonstrate S3 entry. A firmware vector
marker or later checkpoint can establish progress even without USB.

Release `a5bf27cdc651c8ff` verified native S3 and wake-vector return. The
tagged RTC alarm marker survived the restart at stage 7
(`reference-clock`). SrvrOS restored the kernel stack and initialized
the ACPI PM timer after firmware returned. Stage 8 (`apple-wake-method`)
was absent. The remaining interval includes the wall-clock sample, EHCI
PCI resource restoration, SCI route recovery, and Apple `_WAK`. The
startup report verified and the final report was absent. Ubuntu
restored the original disabled RTC alarm and read it back unchanged.
The flash allocation check passed with 266 files and existing files
preserved. The known-good SrvrOS entry and Ubuntu default verified.
The operator saw the sleep light flash with the lid closed and go out
when reopening it, before tapping the power button. The screen stayed
black. A brief press had no visible effect and a long press forced the
restart. The order is consistent with lid wake. The missing final
report leaves the raw wake-source bits unverified.

The next diagnostic extends the MacBook-only RTC trace in the x86 S3
fixture and Ubuntu collector. Both decimal checkpoint groups occupy
the same inactive alarm byte and exclude its original value. The added
markers bracket the wall-clock sample, EHCI PCI recovery, fixed-event
and SCI route restoration, and Apple _WAK. The pre-sleep and final
flash reports remain the evidence pair. The staged VM must verify
the cross-group transition, alarm restoration, and both reports before
an attended hardware retry.

Release `2da2929511921f20` reached `apple-wak-entered` in the second RTC
group. The preceding EHCI PCI recovery and SCI route/readback completed.
There was no wake-routine return marker or final report. The marker
precedes the native wake routine, including its hardware admission
checks, so the exact internal stopping point remains unverified.
The startup report verified and the flash allocation check passed with
267 files.

Ubuntu initially refused RTC cleanup because its preboot alarm cache
showed 16 seconds while SrvrOS read the prior trial's verified 37-second
marker from hardware. The archived prior and current plans reconcile
the current 57-second marker without relaxing the collector's normal
ownership checks. The old disabled-alarm ioctl updated Linux's cache
without programming CMOS. The collector now programs the original
non-imminent alarm and immediately disables it through the kernel RTC
driver. The original inactive alarm and known-good boot entry were
restored.

The next diagnostic narrows Apple `_WAK` in the MacBook-only uACPI
adapter and x86 RTC trace. It brackets the LPC PCI checks, graphics PCI
and NVS checks, Global Lock acquisition, AML execution and lock release.
The added checkpoints share the inactive seconds-alarm byte. The
pre-sleep and final flash reports and the Ubuntu alarm restore stay
part of the trial. VM checks cover the expanded encoding and the exact
payload before an attended retry.

Release `79b9fc5f6da4f082` recovered a `wak-aml-entered` marker. LPC
PCI, graphics PCI and NVS checks, and Global Lock acquisition passed.
The last marker precedes `uacpi_execute` for Apple `_WAK(3)`. The AML
return marker is absent, leaving the interpreter or individual
operation-region access unverified. The startup report matched its
archive and the final report was absent. Ubuntu matched the actual
native preboot RTC baseline and restored the original inactive alarm.
The flash allocation check passed with 268 files and preserved all
previous files. The known-good boot entry and Ubuntu default verified.

The next diagnostic instruments only the captured Apple `_WAK(3)`
execution. The MacBook uACPI adapter records RCBA region binding and
register reads, writes and verification reads. It also records GNVS
access, the firmware POST write, EC sleep-state write and readback,
other EC reads, and the graphics lid-state access. The x86 RTC trace and
Ubuntu decoder add a fourth decimal group in the same inactive alarm
byte. Each access replaces the previous marker so repeated operations
remain distinguishable from the AML return. The two flash reports,
original alarm restore and exact-payload VM rehearsal remain required.

Release `fa3bd272629c69e5` (source `135a8a7a`) recovered
`wak-gnvs-access` after the attended lid trial. The marker requires a
return through the S3 wake vector and records entry to a permitted
firmware-memory access inside Apple `_WAK(3)`. It can represent
`P80D` in the early `P8XH(0, 0)` call, or a later `OSYS`,
`LIDS` or `PWRS` access. The RTC byte retains the latest marker
only. The field, read or write, and whether that access completed
remain unverified. The pre-sleep report matched its archive and the
final report was absent. Ubuntu restored the original inactive alarm.
The offline flash allocation check passed with 269 files, preserving
all prior files. The known-good SrvrOS entry was restored, with Ubuntu
still the default and no one-shot boot armed.

The next MacBook-only diagnostic splits `_WAK(3)` GNVS markers by
field and access direction. It covers `P80D`, `LIDS`, `PWRS` and
read-only `OSYS`, plus the GNVS region binding and validated `ASLB`
address read used for the graphics region. It marks a `TCNT` read
attempt from `PNOT` as refused under the existing uACPI allowlist.
The x86 trace and Ubuntu decoder use a fifth BCD group in
the same inactive seconds alarm byte and retain decoding for earlier
reports. The exact-stage VM and the pre-sleep and final flash reports
remain the handoff checks. Integration baseline inspected is
`origin/main` at `b062ba18` with this unit's draft PR #570.

Release `c9c031b5888fd0f6` (source `8f172270`) reached
`wak-gnvs-tcnt-read-refused` after the S3 wake vector. Apple `_WAK(3)`
progressed to `PNOT` after its other GNVS, EC and graphics accesses.
The adapter refuses the physical `TCNT` read and the uACPI shim
returns zero for a refused memory read. With that value, the captured
`PNOT` AML selects a CPU0 notification, a 100 ms sleep and a second
notification. Execution of those operations and return from `_WAK`
remain unverified. The startup report matched its archive and the
final report was absent. The flash allocation check passed with 270
files and all prior files preserved. Ubuntu restored the inactive RTC
alarm and the known-good SrvrOS entry.

The next diagnostic follows Apple `PNOT` through both CPU0
notifications and its 100 ms AML sleep. The isolated kernel uACPI
adapter uses the recovered ACPI PM clock for that delay on the current
stack and records completion or failure. `TCNT` remains a counted
refusal. The RTC layout reuses slots from the already observed wake
prologue and region binding, retaining per-field GNVS access markers.
The Q35 S3 fixture exercises the same uACPI path with a synthetic
notification/sleep/notification AML method. The MacBook will still
write a pre-sleep report and attempt the post-wake report on the flash
drive. Integration baseline is `origin/main` at `b062ba18` and this
unit's open draft PR #570.

Release `afc533d3a20323ba` (source `36959862`) verified a native
lid-triggered return through the S3 wake vector. The MacBook reached
both CPU0 notification requests with no listeners, completed the
bounded AML sleep in 100,023 microseconds, returned from `_WAK` with
uACPI status success, and reopened the EHCI workspace. Both reports
matched their archives and came from the same native boot. The last
in-boot RTC marker was `usb-workspace`. The original inactive alarm
was restored. The overall diagnostic remains `INCOMPLETE` because the
adapter still counts the refused `TCNT` access against AML acceptance.
The flash allocation check passed with 272 files and all previous
files preserved. Ubuntu returned, and the known-good SrvrOS entry was
restored with no one-shot boot armed.

A read-only Ubuntu sample on the same DSDT profile found `TCNT=4` in
the captured ACPI NVS range. An isolated ACPICA replay of the captured
DSDT and nine SSDTs, with only the simulated `TCNT` byte seeded to
that value, completed `_WAK(3)`. All eight simulated processor
capability fields held their initial `0x80000000` values, so this
branch issued neither CPU notification nor a 100 ms sleep. The next
test can qualify the exact wake-only, one-byte GNVS read and observe
the native branch. The Ubuntu sample is from the awake host and
establishes the field's observed value on this unit.

The next MacBook-only trial admits `TCNT` at GNVS offset `0x29` as
one byte read during `_WAK(3)`. It logs the actual value and updates
the RTC label for this access. The existing profile, ACPI NVS bounds,
AML wake and cleanup checks, and both USB reports remain the
qualification gates. Integration baseline is `origin/main` at
`b062ba18` and this unit's open draft PR #570.

Release `0b3e6e13228960a9` saved both reports and returned to Ubuntu
after the lid-close prompt timed out. It recorded no S3 attempt.
Release `1f963df6a1af2eb8` reused the exact kernel and used fresh report
filenames. It passed the attended S3 cycle on source `7e0c4e98`. The
machine entered sleep on lid close and resumed through the firmware
wake vector with the lid GPE set and the power-button wake bit clear.
Apple `_WAK(3)` read `TCNT=4` and completed. SCI and AML state were
restored, and EHCI rediscovered the flash drive after wake. The startup
and final reports matched their archives and came from the same native
boot. The last RTC marker was `usb-workspace`, and the original inactive
alarm was restored. The flash allocation check passed with 276 files
and all prior files preserved. Ubuntu returned and the known-good
SrvrOS boot entry was restored. This accepts the dedicated lid trial.
The next evidence for desktop integration is display, input, and
workspace recovery across repeated cycles.

The next scope is one attended S3 cycle in the running desktop on
MacBookPro8,1. It covers the compositor handoff, CPU and timer
continuation, EHCI topcase and workspace retirement and reattach, and
readback of the firmware display path. The trial uses the normal
desktop and saves a pre-sleep and final report. Display, built-in
keyboard and trackpad require post-wake interaction, and the flash
drive must reopen in the same boot. The build and VM checks precede
the hardware run. Integration baseline is `origin/main` at
`b062ba18` with this unit's open draft PR #570.

Desktop trial `4b76fbff908f9281` opened the Text checklist and timed out
without a lid close. On retry `a338f9767bb32560`, closing the lid reached
the suspend syscall, retired the topcase queues, and exited the desktop
with an incomplete result. The saved log showed no SCI transition,
AML initialization, pre-sleep checkpoint, or S3 request. Ubuntu
returned through the trial's normal exit and both flash reports matched
their archives. The flash allocation check passed with 280 files and all
prior reports preserved. The RTC alarm was unchanged and the known-good
boot entry was restored.

The Apple SCI entry and wake-vector setup now share the same CPU
context check. The parked desktop may retain user address spaces while
interrupts are masked and the kernel root is active. Standalone SCI
and console probes still require a sole kernel root. The Q35 S3 fixture
checks that keeping a user address space is refused before parking and
that the parked path preserves it across S3. The next native run will
check actual Apple SCI entry, lid-triggered wake, and the desktop and
flash checks after wake.

Release `ea95113ee4476200` entered S3 and resumed through the firmware
wake vector after 17.319 seconds. The lid GPE was the wake source and
Apple `_WAK(3)`, SCI restoration, LAPIC timer recovery, and workspace
reattach succeeded. The final report was written through the reattached
flash drive in the same native boot. Both files matched their archives,
the allocation check passed with 282 files, and the prior reports were
preserved. The RTC alarm was restored, Ubuntu returned, and the known-good
SrvrOS entry was restored. The last RTC stage was `usb-workspace`. The
display admission check failed before reattaching the topcase queues, so
the trial saved its incomplete result and rebooted before the desktop
checklist could resume.

The follow-up retains the same display admission checks and records the
CPU PAT before and after sleep, the live graphics PCI identity, command
and BARs, and the first rejected MMIO register access. This distinguishes
the reason for the early exit before any display programming is attempted.

The display diagnostic trial `a186880f8250ab89` resumed from lid-triggered
S3 after 16.545 seconds and reported `refused=pat`. IA32_PAT changed from
`0x0000010500070406` before sleep to `0x0007040600070406` after wake. The
GPU identity, command register and aperture BARs matched their startup
values. The trial stopped before reading the display MMIO registers or
reattaching the topcase. The flash drive remounted after wake and both
reports matched their archives. Allocation passed with 284 files, prior
reports were preserved, and the RTC alarm was restored. Ubuntu returned
and the known-good SrvrOS entry was restored.

The next candidate restores the saved CPU0 PAT in the S3 wake trampoline
before enabling paging. It retains the desktop's PAT readback and hardware
checks after firmware wake. Scope is the x86 S3 fixture and the existing
MacBook desktop trial on integration baseline `b062ba18` (draft PR #570).
The Q35 fixture must verify the restoration before the next native test
of the panel, keyboard, trackpad, and USB workspace.

PAT candidate `e990f68999dbd964` saved its pre-sleep report and reached
the `usb-workspace` RTC checkpoint after wake, which is emitted after
the flash drive is mounted again. The panel stayed black and the
operator forced a restart. The final report was absent, so the native
PAT readback, panel, and topcase were unverified. The flash check passed
with 285 files and preserved prior reports. Ubuntu returned with the
original RTC alarm and the known-good boot entry restored.

The follow-up flushes the post-wake result file as soon as the workspace
remounts and again before returning to the compositor. A hard restart
can leave a wake checkpoint in that file. Only a completed desktop
verdict and clean device retirement can pass the trial.

Release `781dec6872269ddb` resumed through the native lid wake vector
after 36.950 seconds. The trampoline observed the firmware PAT
`0x0007040600070406` and restored `0x0000010500070406`. The desktop
read back the saved value after Apple `_WAK`. GPU PCI resources were
stable and MMIO reads succeeded. Pipe A `0x70008` and primary plane A
`0x70180` changed from `0xc0000050` and `0x98004400` to zero. Panel
power and PWM controls also read zero and the LVDS enable bit cleared.
The flash drive remounted and both topcase endpoint queues reattached.
Both files on the flash drive matched their archives, with
`stage=desktop-handoff` as the last saved checkpoint and no final
desktop verdict. Allocation passed with 287 files, prior reports were
preserved, and the RTC alarm and known-good Ubuntu/SrvrOS boot path were
verified. This accepts the PAT restore and isolates the next display
work to native scanout recovery before desktop input acceptance.

The next trial is scoped to the firmware's 1280 × 800 LVDS mode on
this MacBookPro8,1. It touches the native display restore and existing
desktop S3 trial on `b062ba18` (draft PR #570). The restore depends on
the matching Apple GPU and PCH, the captured pipe A mode and a retained
GGTT framebuffer mapping. Ubuntu i915 confirms LVDS-1 uses pipe A, with
pipe B and external connectors inactive. No sibling platform is in scope.

Trial `8d10e151b767dfab` captured the native 5120-byte stride, 1000 GGTT
framebuffer entries, and fence 0 covering the first 16 MiB of the
aperture. S3 returned and the GGTT entries matched. The display guard
refused before programming because a second fence covering 16–32 MiB
had cleared. Both reports matched their archives, USB allocation passed
with 289 files, and Ubuntu returned. The retry may leave that disjoint
fence disabled while restoring the framebuffer fence. A changed active
fence or an overlapping captured range still refuses.

Trial `af2621f23d6977a6` restored fence 0 and left the disjoint slot
disabled. Pipe A accepted the enable request (`0x80000050`) but the
early wait for the active bit timed out before FDI and PCH clocks
were configured. Both reports matched and allocation passed with 291
files. The follow-up checks the request before training, then checks
active scanout and frame-counter movement after FDI, DPLL and the
transcoder are configured. This follows the ordering of i915's
Sandy Bridge modeset. The backlight still waits for active scanout.

On `06027cc41cfcfdbb`, native FDI training recorded bit and symbol lock
on the first swing setting and the display restore passed active pipe,
frame counter, panel and PWM readback. SrvrOS remounted USB and
reattached both topcase queues before the desktop handoff. Both files
matched their archives, with `desktop-handoff` as the last report
checkpoint. There is no final desktop verdict or post-wake input
receipt. Allocation passed for 293 files and the RTC alarm and known-good
boot entry were restored after returning to Ubuntu.

The operator reported that the screen stayed black. The follow-up
reasserts the LVDS port after the PCH is active, waits for the panel
assets and power sequence to settle, then programs CPU PWM duty after
enabling its controller. i915 documents that an earlier duty write does
not latch. The trial records and checks the panel status, duty, period,
and PWM enables before handing the session back to userspace.

Release `7ab7a5bb462b30f3` verified active scanout, panel status
`0xc0000008`, CPU PWM duty `0x06ab`, and PCH PWM period `0x07100000`.
It reattached both topcase queues and saved both flash files through
`desktop-handoff`, with no final desktop verdict. The operator reported
seeing the panic during boot before the desktop. The photo shows vector 1
and the log tail for this release's wake checkpoint. Its saved RIP,
`0xffffffff801c3a99`, resolves to `scheduler_trampoline` just after
`sti` and the first load of `current_thread`. That code also runs at
startup. The visible panic and the saved wake checkpoint are recorded
as distinct evidence. The debug source and interactive desktop and
input recovery remain unverified. USB allocation passed with 295 files,
and the original RTC alarm and known-good boot entry were restored.

The vector-1 investigation is scoped to x86 interrupt and debug state
in the desktop S3 trial on integration baseline `b062ba18` (draft PR
#570). It records boot and wake state, restores the kernel's legacy PIC
and local APIC routing before enabling interrupts, and checks that timer
interrupts arrive while the desktop is still parked. A repeated panic
prints the CPU debug status. Physical acceptance still requires the
desktop and input checklist and both release-matched flash reports.

Desktop trial `74c78e381f7c09be` (`b647217c`) opened Text, entered
S3 on lid close, and resumed the same desktop on lid open. No vector-1
panic occurred in this run. Firmware wake unmasked the legacy PIC and
both local APIC LINT inputs. The kernel restored the saved masks and
verified three timer ticks before handing control back. CPU debug
registers matched their pre-sleep values.

The display passed scanout and backlight readback. The trackpad moved on
both axes, toggled Text maximize twice, and selected Return to console.
The keyboard produced 26 valid reports, with ten presses and ten
releases. After a search miss and correction, Text selected bytes
274 through 280 of the staged checklist, the full `Ehci-42` token.
The compositor's keystroke matcher loses the matched prefix on a typo,
so the separate checklist receipt and final automated verdict remained
`INCOMPLETE`. The Text match and input report verify post-wake typing
independently of that verdict.

The USB workspace remounted after wake. Both release-matched flash
reports were verified byte-for-byte against their archives. The
allocation check passed for 297 files with zero errors, and Ubuntu
returned with the original RTC alarm and known-good boot entry restored.

The next lid trial starts from `52c49fe4` on integration baseline
`b062ba18` (draft PR #570). Its scope is the EHCI desktop checklist
in `deskd` and its VM input rehearsal. It reuses the Text field's edit
model so entered text can still match after a correction. Air6,1's
overlapping compositor file in PR #567 is for display presentation.
The native checkpoint repeats the same lid, display, input and USB
checks and compares both reports for a vector-1 recurrence.

Desktop lid trial `0f47cc3450640e35` (`8523a62d`) passed on November
29. After lid-triggered S3 wake, the same Text session recorded
`keyboard-checklist=matched`, both trackpad axes, two maximize clicks,
and the pointer exit. Scanout passed, the flash workspace remounted,
and the final report recorded `PASS` with `sleep=1`. No vector-1
panic was recorded in this or the previous desktop lid run with the
interrupt-state fix.

The keyboard VM rehearsal `dd5e915ed96e2fc6` used the same compositor
binary and confirmed that a mistyped query stayed unmatched until the
extra letter was removed with Backspace. The native report confirms
the final match. Both native flash files matched their archives. The
allocation check passed for 299 files with zero errors. Ubuntu returned
with the original RTC alarm and verified known-good boot entry.

The operator reported missing two-finger scrolling and intermittent
click-and-drag. This input pass starts from `ff941dfc` on `main`. It covers the
MacBookPro8,1 EHCI trackpad event path and an attended Text checklist
for two-finger scrolling and held-click window dragging. The EHCI path
currently uses legacy pointing mode and omits wheel events. The change
uses the existing gesture policy and mouse queue. PR #567 also touches
the compositor for Air6,1 presentation.

Trackpad UI trial `0461d583cba8b3e7` (`192c56aa`) passed on November
29. Text received wheel input in both directions and the compositor
recorded two completed title-bar drags. The EHCI driver recorded 436
scroll events, 558 held-primary movement events including 297 with
two contacts, and zero pointer cancellations. The keyboard checklist
also passed. The driver matched eight primary presses with eight
releases, restored the original feature mode, and retired both queues
with zero malformed frames.

Both flash reports matched their archived copies byte for byte.
The offline allocation check passed for 301 files with zero errors
and preserved the existing user files. Ubuntu returned through the
one-shot boot path.

The regular-session lid work starts from merge `69a88264` (PR #571).
It moves the MacBookPro8,1 lid check into the ordinary compositor loop
and reuses the qualified firmware, display, and EHCI resume paths. AML
opens only after a qualified lid close. The first native session check
uses the RAM desktop with networking inactive. Open workspace files,
busy storage, and other PCI bus masters defer sleep. The startup and
final reports stay bound to the designated flash workspace.

The first regular-desktop run `45ce5cd9f08a7e04` armed the lid check
and received the close event. The open Text window and both inputs
stayed usable. The sleep gate refused the firmware-managed Intel MEI
function `8086:1c3a` at `00:16.0`, so no S3 transition occurred.
Both reports matched their archives and allocation passed for 303
files. The retry leaves the exact captured MEI function under firmware
control and logs every other PCI endpoint that prevents sleep.

Retry `aa1e59266915857a` found firmware bus mastering still enabled on
UHCI, SATA, networking, SDXC, FireWire, and Thunderbolt, even though
the RAM desktop initialized none of those drivers. Both reports saved
and allocation passed for 305 files. The next candidate captures PCI
command state before driver startup. It defers sleep for a registered
network provider, an xHCI controller, or new endpoint bus mastering.
The existing S3 path continues to retire the EHCI devices it owns.

Release `aca3a6745b367cf0` completed one lid-triggered S3 cycle in the
regular desktop. Scanout, timer delivery, keyboard, trackpad, and USB
recovery passed in the same Text session. A second close deferred
because configuration reads for several firmware-only PCI functions
returned all ones after wake. Both reports matched their archives and
allocation passed for 307 files. The repeat-cycle candidate recognizes
the absent function only after a verified wake and only when both PCI
identity and command read back as all ones.

The repeat-cycle build `5f269dbe7dd75bdb` armed the lid check and
drew the Text checklist. The 150-second window ended with zero lid
closes and zero keyboard or trackpad reports. This boot did not
exercise the repeat-cycle change. Both flash reports matched their
archives and allocation passed for 309 files.

The attended retest `0e49cddf9c9964fe` recovered the regular desktop
after the first lid wake. The second close passed PCI admission and
captured the restored scanout, then the Apple AML namespace refused
to open. The adapter had retained its one-run-per-boot guard after
clean shutdown of the first session. Both reports matched their
archives, and allocation passed for 311 files. The retry will qualify
reopening the namespace after complete cleanup.

Release `99ed4664d3ae919e` at `905dc23e` passed two lid-triggered S3
cycles in the same regular Text session with networking inactive. Both
reopens reached the wake vector, completed Apple `_WAK`, and rearmed the
AML adapter after cleanup. The panel, timer interrupts, built-in keyboard
and trackpad, and USB workspace recovered. Text accepted the keyboard
checklist and the required pointer clicks. Both flash reports matched
their archived copies, and offline exFAT allocation passed for 313 files
with existing files preserved. The one-shot returned to Ubuntu. Sleep
with an active network provider remains deferred pending device quiesce
and resume support.

### Network resume, camera, and SDXC follow-up

This block starts on `caabd0f1` with `origin/main` at `69a88264`. The
open graphics, login, shared-memory and export PRs do not overlap the
MacBook Ethernet, Wi-Fi, SD host or EHCI discovery paths. First qualify
the BCM57765 worker and PCI DMA handoff before and after desktop S3.
BCM4331 needs a separate radio and association handoff. Keep the current
probe guards and collect the two flash reports for each native test.

Ubuntu binds the internal SDXC function `02:00.1`, `14e4:16bc` revision
`10`, subsystem `14e4:0000`, to `sdhci-pci`. BAR0 is a 64 KiB memory
window and Ubuntu registers `mmc0`. The slot was empty during this
inventory. Start with a read-only, model-gated host register snapshot.
Card initialization and a read comparison need an inserted card.

Native probe `dcb9f4754ac2454e` returned `CAPTURED`. It read BAR0
`0xa0420000`, capabilities `0x176ec8b0 / 0x03002177`, host version
`0x1502` and two matching present-state samples with the slot empty.
It retired the mapping, preserved PCI command bits, and issued zero
register writes and card commands. Ubuntu returned and verified both
flash reports, all existing files and the 315-file exFAT allocation.

Apple lists a built-in FaceTime HD camera for this model family. The
original Ubuntu inventory and the current boot both lack a USB video
device, and the current boot has no V4L2 node. The regular lid trial
also saw neither a camera nor a third connected device on the internal
three-port hub while enumerating the topcase. Camera scope starts with
enumeration on this unit. [Apple specifications](https://support.apple.com/en-gb/112600)

The explicit Ethernet lid trial keeps the existing BCM57765 registry
entry, parks packet processing, and verifies ring and PCI DMA
quiescence before S3. On wake it checks the same PCI function and
BAR, rebuilds the rings, restarts the worker, and requires a new
DHCP lease and gateway echo. The checkpoint is two successive wakes
in the same desktop, with an echo before sleep and after each wake.
Both flash reports remain required even when network recovery fails.

Native release `31419e23abe5cbf7` at `ac2f717e` reached the gateway
before sleep, parked the Ethernet worker and verified that PCI bus
mastering was off. Opening the lid resumed through the S3 wake vector
and restored the panel, interrupts, topcase and USB in the same Text
session. The keyboard and pointer checks passed. BCM57765 configuration
reads for command, PM and BAR0 all returned ones after wake. The driver
refused to access its MMIO, retained the DMA buffers and deferred the
second lid cycle. The run is `INCOMPLETE`. Ubuntu returned and verified
both reports, RTC restoration and the 317-file exFAT allocation with all
existing files preserved. Ubuntu's PCI topology places Ethernet and
SDXC behind `00:1c.0`, and Wi-Fi behind `00:1c.1`.
The follow-up records both root ports and their endpoints before S3,
at the wake vector, and before and after Apple `_WAK`. The reads cover
device identity, bus numbers, apertures, power and link state. This
can distinguish loss of configuration routing from a disabled link.

Native trace `c3e5f03605d2c16c` at `801622e8` found the loss at the
first wake-vector checkpoint. The root ports at `00:1c.0` and `00:1c.1`
still identified correctly in D0, with active links. Their command and
bus-number registers had cleared and their memory windows had lost the
pre-sleep values. Ethernet, SDXC and Wi-Fi downstream configuration reads
returned all ones. `_WAK` completed and the state was unchanged. The
next recovery step is to restore the captured root-port routing with
downstream DMA fenced, then verify endpoint identity before driver
resume. The same desktop recovered after one wake, but Ethernet did
not resume and the second cycle deferred. Both reports matched their
archives and the 319-file exFAT allocation check passed.

The routing recovery block starts at `2c127c8f` on `origin/main`
`69a88264`. The inspected open graphics, login, shared-memory and export
PRs do not touch this path. Scope is the MacBook wired S3 trial and its
two captured PCIe root ports. Snapshot each bridge's routing and the
BCM57765 BARs after the worker and DMA stop. On wake, verify both links,
restore routing with forwarding disabled, fence downstream functions,
and reopen forwarding before restarting Ethernet. The native checkpoint
requires two new DHCP leases and gateway replies after two lid wakes,
with both flash reports and the Ubuntu recovery path verified.

Native release `c1f68a2ad2978adc` at `d1aa1258` restored both bridges
and recovered configuration access to Ethernet, SDXC and Wi-Fi after
the first wake. Ethernet BAR and command readbacks passed with DMA
still fenced. The NIC restart reached station-address programming,
then refused before the worker could get a DHCP lease. The pre-sleep
SRAM signature was absent on wake. The retry restores the captured
BCM57765 host-control settings before SRAM access, programs the
station address already bound to the provider, and records separate
ring, command and RX mailbox checks. Linux's `tg3` also restores its
host-control settings before accessing controller state after reset.
[Linux controller recovery](https://github.com/torvalds/linux/blob/master/drivers/net/ethernet/broadcom/tg3.c)

The first desktop wake resumed the same session. The second close
deferred because Ethernet was offline. Both flash reports matched
their archives, Ubuntu returned, and the 321-file exFAT check passed.

Native release `8c23218b219f7543` at `17727bc7` completed two lid S3
wakes in one Text session. Both wakes restored the two PCIe routes
and BCM57765 host control from `0xf1000000` to `0xf100009a`. The SRAM
signature became readable again, the retained station address and DMA
rings verified, and gigabit full-duplex carrier returned. Fresh DHCP
leases 2 and 3 each produced a gateway reply after their respective
wakes. Exit released NIC DMA and read back bus mastering off, with 15
TX completions, 20 RX completions and zero drops. This verifies wired
Ethernet recovery for the two-cycle trial. The overall checklist
remains `INCOMPLETE` because no keyboard reports were recorded. Display,
pointer movement and clicks, and USB recovered. Both flash reports
matched their archives byte for byte, all existing files were preserved,
the 323-file exFAT check passed, and Ubuntu returned with its RTC alarm
restored.

The Wi-Fi resume block starts at `fba13c5d` on integration baseline
`69a88264`. The open graphics, login, shared-memory and export PRs do
not touch the MacBook radio or its desktop lid path. Scope is the
explicit BCM4331 lid trial, verified PCIe routing, D11/DMA retirement,
fresh WPA2/DHCP and gateway checks, and a keyboard receipt after each
wake. The trial uses the existing Demers2.4 assets and two flash reports.

Native release `3ce3227ec2f84bc3` at `98dff475` received a Demers2.4
beacon at startup, then failed association with one transmitted frame
and no acknowledgement. WPA2 and DHCP did not start. Both lid closes
deferred and the desktop recorded zero S3 cycles. The keyboard and
pointer worked in the running desktop. The 150-second checklist
timeout saved the final report and rebooted to Ubuntu. Both flash
reports matched their archives, the 325-file exFAT check passed, and
the credential-free recovery payload was restored.

The retry uses the same 18-second post-checkpoint connection delay as
the accepted Wi-Fi cold-boot recipe. It logs the beacon, authentication
and TX status for each association attempt and cues lid closure only
when Wi-Fi is verified.

Native retry `e5cad664ac1595cc` at `6de0f9a9` associated with
Demers2.4, completed WPA2, accepted a DHCP ACK, and received all 14
gateway replies before any lid close. The desktop opened Text and
timed out with zero recorded lid cycles and zero keyboard or pointer
reports. This verified startup connectivity for the retry. Both reports
matched their archives, the 327-file exFAT check passed, and Ubuntu
returned with its recovery payload and RTC alarm restored.

Native release `7b60f1921e20a7df` at `1649166e` fixed the idle banner
repaint and passed two S3 cycles in the same Text session. Each wake
restored PCIe routing and the BCM4331 BAR with DMA fenced. The radio
revalidated and reconnected to Demers2.4 with fresh WPA2 exchanges
in epochs 2 and 3. Both epochs accepted a fresh DHCP ACK and received
14 of 14 gateway replies. The keyboard matched `Ehci-41` after the
first wake and `Ehci-42` after the second. The pointer and Text
window controls passed the exit checklist. Both flash reports
matched their archives, the 329-file exFAT check passed, and Ubuntu
returned with the RTC alarm and credential-free recovery restored.
This qualifies the explicit BCM4331 lid trial on this unit.

Regular-desktop Wi-Fi resume starts from `9b190822` on the fetched
`69a88264` integration base. Scope is the MacBook desktop lid
controller, BCM4331 provider parking and reconnection, and a staging
recipe that starts from a Settings connection. The open display,
login, shared-memory and export work has no overlapping Wi-Fi scope.
The native checkpoint is two S3 wakes with fresh WPA2 and DHCP, gateway
replies, built-in keyboard input and verified flash reports.

Native release `38830191d26eae5f` at `75e7c344` identified the
BCM4331 and its board ROM, then stopped before the first D11 reset
write. Settings showed zero Wi-Fi adapters. The desktop accepted
pointer input and returned with no S3 cycles recorded. Both reports
saved, the 331-file exFAT check passed, and the recovery entry was
restored. The retry records the exact pre-reset readback that blocks
startup, allows the expected wrapper value to settle, and tries once
more after verified hardware retirement.

Native release `7cd4cf535b8955a1` at `5f272d3a` passed the
regular-desktop Wi-Fi checklist on this unit. The initial D11 reset
passed on the first attempt. Settings connected to Demers2.4,
then the same desktop session completed two S3 wakes. Each wake
verified PCIe routing, the BCM4331 BAR and radio identity, then
automatically established a fresh WPA2 connection and DHCP lease
with 14 of 14 gateway replies. Text matched `Ehci-41` after the
first wake and `Ehci-42` after the second. The desktop exited through
its normal pointer menu without a timeout. Both flash reports matched
their archives, the 333-file exFAT check passed, and Ubuntu returned
with the RTC alarm and credential-free recovery restored. This run
qualifies resume with an active Wi-Fi connection.

### Inserted-card SDXC detection

Desktop Ethernet and Wi-Fi resume landed in PR #572 at `fdfbf169`.
The next SDXC check uses that integration base and the existing
read-only `pro81_sdxc` and EHCI reporting code. Compare Ubuntu's
`mmc0` detection with a stable inserted-card bit in the SrvrOS
report. Preserve host PCI command bits, retire the MMIO mapping
and verify both flash reports after Ubuntu returns. The accepted
empty-slot baseline is `dcb9f4754ac2454e`. This step issues zero
card commands and makes zero SD host register writes.

Native release `e96c7099ea58a017` at `c9060552` returned
`CAPTURED` with the 64 GB SDXC card seated. Ubuntu enumerated the
same card through the built-in reader. SrvrOS read `inserted=1`,
`stable=1` and `card_detect_level=1` twice at present state
`0x1fff0000`, compared with `0x1ff80000` and all three bits clear
in the empty-slot baseline. The PCI command was unchanged, the MMIO
mapping was released, and the probe issued zero host register writes
and card commands. Both reports matched their archived copies, all
existing flash files were preserved, the 335-file exFAT check passed,
and Ubuntu returned with the known-good boot payload restored.
Card initialization and block reads remain separate checks.

### SDXC initialization and block comparison

This block starts at `92bb1d79` on integration base `fdfbf169`.
Scope is the MacBook SDHCI function and its isolated EHCI report
recipe. The open display, login, shared-memory and export work
does not overlap this path. Initialize the inserted card with
3.3 V signaling and one-bit PIO. Fence PCI bus mastering, admit
only SD initialization and single-block read commands, and compare
four 512-byte sector hashes and the reported capacity with Ubuntu.
Keep startup and final reports on the separate USB flash drive.

Ubuntu's default 64-bit ADMA path logged timeouts and produced
inconsistent direct reads. A temporary PIO session at 3.3 V
identified an MBR and an exFAT partition and returned matching
digests on both passes. The card reported 122,138,624 sectors of
512 bytes. Ubuntu's default driver parameters were restored after
the capture. [SD Association specifications](https://www.sdcard.org/downloads/pls/)

Native release `196e2f10b31be3e8` at `1df20a35` returned
`READ_OK`. The card initialized in one-bit PIO at 400 kHz and
reported the same 122,138,624 sectors as Ubuntu. SHA-256 digests
matched at LBAs 0, 1, 2048 and 122138623. All four reads completed
with no card writes. The host powered down, released its mapping
and left PCI bus mastering off. The startup and final flash reports
matched their archived copies, the 337-file exFAT check passed,
and Ubuntu returned with the known-good boot payload restored.
This qualifies the isolated card initialization and block-read path.

### SDXC read-only exFAT mount

This block starts at `e8b56a61` on integration base `fdfbf169`.
Scope is the isolated SDXC PIO block adapter, the existing MBR and
read-only exFAT mount APIs, and a report comparison against Ubuntu.
The open display, login, shared-memory and export work does not
overlap this path. Keep the SD partition separate from the USB
report volume and verify unmount and controller retirement.

Native release `e0e04ad02598735b` at `e04cbb86` returned
`MOUNT_OK`. SrvrOS mounted the SDXC partition at `/sdxc` read-only.
The root listing matched two read-only Ubuntu PIO mounts, including
the approved 12,289-byte `srvros-sdxc-read-test.bin` and its
SHA-256 digest. The trial unmounted the partition, retired the block
device and controller, and issued zero card writes. Both USB reports
matched their archived copies, all existing USB files were preserved,
and the 339-file exFAT check passed. Ubuntu returned with the
known-good boot payload restored.

### SDXC scratch-file write

This block starts at `8b6cbd1a` on integration base `fdfbf169`.
Scope is a separate MacBook SDXC PIO write trial, clean exFAT
admission and a single new scratch file. The open display, login,
shared-memory and export work does not overlap this path. Verify
the existing file is preserved, reopen the new file in Ubuntu and
compare its digest, and collect both trial reports from the USB
flash drive.

Native release `e17326cfefb74b8c` at `d7f33b8b` returned
`WRITE_OK`. SrvrOS created and flushed the 4,097-byte
`srvros-sdxc-write-test.bin`, reread it from the card, and completed
all 523 submitted single-block writes. Ubuntu reopened the file
read-only. Its SHA-256 matched the SrvrOS digest, and the existing
read-test file retained its size and hash. The write created the
usual `.srvros/meta` sidecar, and Ubuntu's read-only exFAT check
reported the card clean. Both USB reports matched their archives,
the 341-file USB allocation check passed, and Ubuntu returned with
the recovery payload restored.

### SDXC Files integration

Scope starts at `07b06279e` on integration base `fdfbf169`.
It covers the MacBookPro8,1 SDXC PIO adapter, a manual read-only
exFAT mount in Files, and the USB evidence profile. The current
display, login, shared-memory and export PRs do not touch this path.
Check card discovery at startup and after insertion, safe eject,
and mounting again after reinsertion.

Files accepts the single primary MBR exFAT layout qualified above.
It defers lid sleep while this mount or its controller is active.

Release `283489754f904c2e` booted into Files and returned to Ubuntu.
The SDXC PCI function reported the expected BAR, but the MMIO mapping
guard refused startup. Files recorded no SD card listing. Both USB
files were recovered and the final report began with the exact startup
bytes. The startup report lacked its phase marker. The offline USB
allocation check passed for 343 files and the SD card remained clean
with both test files preserved. The retry keeps the existing mapping
guard and applies IRQ exclusion during desktop admission. Record the
startup marker at the report writer before taking the snapshot.

Retry `633a6484fd6b77e0` detected the inserted card at boot, mounted it
from Files, matched both test file hashes, and unmounted it on Eject SD.
Files stayed at Safe to remove after removal. The reports show zero
removal and insertion edges. Both USB reports verified and the offline
allocation check passed for 345 files. The card was absent when Ubuntu
ran the post-trial readback. The empty-slot baseline `dcb9f4754ac2454e`
has both detect bits low with the stable bit also clear. Poll for two
consecutive samples with both detect bits low to confirm removal.

Retry `09ad60d4ebde8592` detected the card at boot and recorded one
removal and one reinsertion. The raw present register changed from
`0x1ff80001` to `0x1fff0001` on insertion. Both mount requests
returned zero sectors, so the safe-eject and remount sequence remains
unverified. Ubuntu did not enumerate the card before the one-shot
even after a driver rebind and a PIO probe. The operator confirmed it
was seated. After the trial, Ubuntu PIO readback matched the previous
card listing and file hashes, and the SD exFAT check passed. Both USB
reports verified and the offline USB allocation check passed for 347
files. The next check needs to distinguish host power and reset from
the first failed PIO command.

The initialization trace starts at `9d94e7338` on integration base
`fdfbf169`. It touches the MacBookPro8,1 SDXC PIO adapter and the
Files trial profile. The open display, shared-memory, login and export
PRs do not overlap. A second 58.2 GiB card exposed one empty, clean
exFAT partition under Ubuntu's read-only PIO check. Trace reset,
power, clock and command completion during the Files trial, and
compare each successful native listing against that empty baseline.

Trace release `ddc0326412f3a25a` found the card at boot. The desktop
timed out before Files opened and the SD command trace remained empty.
Both USB reports verified, the USB allocation check passed for 349
files, and Ubuntu read the same empty, clean card afterward. The
unattended follow-up queues two mounts through the same desktop worker
and ejects each successful mount. The Files UI and physical reinsertion
still require the attended checklist.

Unattended release `98280b440d7dcaaa` consumed the one-shot and
returned to Ubuntu with neither USB report. The USB allocation
check passed for 349 files. Source inspection found that the
unattended workspace attach ran with interrupts enabled, which
the EHCI mapping guard rejects. Apply the same IRQ exclusion as
the attended path and rehearse unattended report persistence
through the shared path on the foreign-platform VM.

Release `cc31e58408a798cb` mounted the second SD card read-only twice,
reported zero files both times and ejected both mounts cleanly. Ubuntu
returned, both USB reports verified, and the 351-file allocation check
passed. The unattended profile had started the worker without its trial
flag, so no command trace or listing verification was captured. Enable
the same trial flag for both attended and unattended initialization.

Unattended release `f823b19bd03af35b` returned `INIT_OK`. Both
mounts completed host reset, power and clock setup, CMD0 and CMD8,
card identification and MBR reads. Identification took 142.388 and
142.471 ms. Both read-only mounts reported the expected empty
directory, both ejected, and the controller retired cleanly. Both
USB reports verified and the 353-file allocation check passed.
The card stayed seated, so the full Files reinsertion sequence is
the next attended check. The earlier initialization failure did not
recur in this run.

Attended release `b34f13e052e6e00d` verified three read-only
mounts from Files, with three empty directory listings and three
complete initialization traces. Two manual ejects were each
followed by physical removal, reinsertion and a successful remount.
The keyboard exit arrived after the third listing and before the
last manual eject. Shutdown unmounted the card and retired the host.
The strict checklist returned `INCOMPLETE` because it requires the
final explicit eject. Both USB reports verified and the offline
allocation check passed for 355 files.

Attended release `c116d408e094aee2` completed the Files sequence
with the new card. Files opened an empty `/sdxc` after both mounts.
The operator ejected the first mount, physically removed and
reinserted the card, mounted it again and ejected it before leaving
the desktop. Both initialization traces were complete, both USB
reports verified, and the offline USB allocation check passed for
357 files. The two attended boots establish startup detection, live
removal and reinsertion, remount and manual eject. The historical
trial also counted a third mount and second reinsertion in each boot.
The Files checklist and verdict now use one complete reinsertion
sequence, with both mounts, listings, and ejects verified.

## Bring-up sequence

1. **Qualify a console-only candidate.** Rehearse the exact EFI payload in a
   VM. Plan an attended native check for firmware framebuffer output and the
   first kernel console markers. Prove a return path to Ubuntu that works
   without the built-in keyboard or the USB log volume before attempting the
   one-shot boot. Capture the screen if the volume is unavailable.
2. **Qualify EHCI transport.** Start with controller ownership, bounded reset
   and transfer timeouts, and verified DMA retirement. Rehearse high-speed
   hub enumeration and read-only mass storage in QEMU. Exercise the
   full-speed topcase path behind the actual hub, including the required
   split transactions, before claiming keyboard support. Add UHCI companion
   support if an observed route requires it. Retest the existing xHCI path.
3. **Validate native input and workspace.** Verify the built-in keyboard,
   then the trackpad reports and pointer. Check the selected exFAT volume
   read-only first. Rehearse its MBR layout on a disposable image, then use a
   bounded test file to verify native write, sync, unmount and Ubuntu readback.
   Compare the pre-trial files and collect the exact release and boot evidence.
4. **Advance to desktop and individual providers.** Verify the 1280 × 800
   desktop, pointer and a saved-file round trip. Qualify brightness, analog
   audio routing, fan/temperature telemetry, battery/AC and networking in
   separate trials using the unit's captured resources for each match.

Before a physical trial, verify the staged manifest and exact VM result,
bind the USB UUID and recovery state in an ignored local run record, and
record the checks and one-shot Ubuntu return. The workspace identifies the
boot-time logging volume and is not a boot installer. [Ubuntu device-agent guide](../ubuntu-device-agent-setup.md)

## First console checkpoint

Release `c1a8e397a41363dc` was staged from clean source `74f803ff` using
`ram-usb-v4-console`. The exact EFI payload passed the GRUB and Limine
chainload, RAM filesystem, USB input and console rendering rehearsal.
A second Q35 rehearsal disabled USB and i8042, reached the 1280 × 800
console, and verified that GRUB cleared `next_entry` on ext4 before
chainloading. After stopping the guest from the host, the next VM boot
selected the Ubuntu default fixture without keyboard input.

In the attended native trial, the operator reached the SrvrOS terminal on
the internal panel. Keyboard input had no effect. This establishes native
console output and records an input failure for this release. The physical
framebuffer mode was not measured. The console-only release uses RAM storage
and left USB workspace persistence untested.

After Ubuntu returned, its boot ID had changed, GRUB's one-shot entry was
consumed, and the firmware entries matched the pre-install snapshot. The
installed EFI payload matched the staged manifest and the exFAT volume was
mounted at the expected location. The method used to return was not reported.
An independent local archive preserves the payload and return evidence
outside `build/`.

## EHCI controller probe

The kernel runs the probe only with `srvros.ehci=probe` and
`srvros.storage=ram`. It discovers EHCI PCI functions, validates the BAR and
capability layout, waits for firmware ownership, and resets each controller
after verifying it is halted. A successful probe leaves interrupts, bus
mastering, schedules and the configured flag clear, then releases its
temporary MMIO mapping. The probe refuses a retained BIOS semaphore. Hub
enumeration and transfer queues are later milestones. [Intel EHCI specification](https://www.intel.com/content/dam/www/public/us/en/documents/technical-specifications/ehci-specification-for-usb.pdf)

Run the host fixture and staged VM rehearsals from the device checkout.
The EHCI rehearsal attaches two emulated controllers and adds the probe
option to a disposable copy of the plain console stage.

```sh
make -j2 test-ehci test-xhci
make -j2 hardware-stage
python3 tools/hardware_boot_smoke.py --ehci-probe
python3 tools/hardware_boot_smoke.py --console-check
```

Source `e062efae` staged as `321ddfa0f613f514`. With USB input and i8042
absent, QEMU exposed `8086:293a` and `8086:293c`. Both six-port controllers
reported OS ownership, halted reset completion and mapping retirement before
the kernel entered the console. The host fixture also covers a retained BIOS
semaphore, malformed capability data, stalled halt and stalled reset.
The xHCI host suite and staged console regression passed. The latter booted
the same kernel with USB input and the ordinary command line and produced
no EHCI probe output. This evidence is from the VM and host fixtures.

## EHCI high-speed enumeration

`srvros.ehci=enumerate` is a second RAM-only diagnostic. After the same
handoff and reset, it uses a single asynchronous endpoint-zero queue for
descriptor reads and no-data requests. It assigns addresses to high-speed
devices, reads their configurations and configures hubs to inspect connected
ports. A full-speed or low-speed child is disabled before the next address-zero
transaction. The bounded scan covers up to 16 devices, up to 16 ports per hub
and four downstream tiers. It disables the schedules and PCI bus mastering
before releasing the DMA page. An unproved halt retains the page.

The built-in QEMU hub is USB 1.1. The Q35 rehearsals use its high-speed tablet
model and a synthetic USB 2.0 hub attached over a local `usb-redir` socket.
A host fixture models a connected high-speed child, a full-speed child that
must be disabled, a malformed hub descriptor and a stalled reset. [QEMU USB emulation](https://www.qemu.org/docs/master/system/devices/usb.html) · [USB redirection protocol](https://github.com/SPICEorg/usbredir/blob/master/usb-redirection-protocol.txt)

```sh
make test-ehci hardware-stage
python3 tools/hardware_boot_smoke.py --ehci-enumerate
python3 tools/hardware_boot_smoke.py --ehci-hub
```

Source `b39cc8bc` staged as `12940cc028c792f5`. The tablet run assigned
addresses 1 and 2 on one controller and safely retired the other controller's
empty schedule. The redirected-hub run configured a three-port high-speed
hub, powered and read all three downstream ports, then addressed a second
root device. Both runs released the DMA pages after verifying controller
halt. The connected child and slower-port isolation evidence is from the
host fixture. The reset-only EHCI probe and ordinary xHCI console regressions
passed on the same staged kernel.

## EHCI full-speed split control

`srvros.ehci=split` enables full-speed endpoint-zero requests on the RAM-only
diagnostic. For a full-speed child directly behind a high-speed hub, the
asynchronous queue carries the parent hub address and the one-based port.
The driver reads the first eight descriptor bytes at address zero, adopts the
advertised endpoint-zero packet size, then keeps the same hub route through
`SET_ADDRESS` and the configuration reads. A failed request stops the scan
before another port can acquire address zero. The diagnostic defers low-speed
children and leaves any discovered full-speed hub's downstream ports alone.
[Intel EHCI specification, sections 3.6 and 4.12.1](https://www.intel.com/content/dam/www/public/us/en/documents/technical-specifications/ehci-specification-for-usb.pdf)

```sh
make test-ehci hardware-stage
python3 tools/hardware_boot_smoke.py --ehci-split
```

The host fixtures model the routed control requests, malformed packet sizes,
and the schedule's completion and timeout behavior. The VM exercises the
split boot option with the redirected high-speed hub and a high-speed tablet.
QEMU's built-in hub is a USB 1.1 model, and the redirected high-speed hub has
empty ports, so the VM run reports zero split devices. [QEMU USB hub model](https://github.com/qemu/qemu/blob/v11.0.3/hw/usb/dev-hub.c)

Clean source `51d279b4` staged as `0f5d544618bece74`. Split-mode boot reached
the console, configured the three-port high-speed hub and enumerated the
tablet. Both controllers released their DMA pages. The manifest, host test
output and VM logs are in `build/review/macbookpro8-1-ehci-split-0f5d544618bece74/`.
The reset-only, high-speed tablet, high-speed hub and ordinary xHCI console
regressions passed on the same staged kernel.
The installed console release `c1a8e397a41363dc` matches its recovery archive.
Ubuntu is the GRUB default and `next_entry` is empty.

## Attended EHCI split trial

The native profile displays the checklist during startup and holds the final
result for a photo and manual power-button return. It stops before storage,
ordinary input initialization and userspace. Its empty initramfs fits the
candidate beside the known-good console release on the internal EFI partition.
The exact-stage QEMU test uses the high-speed hub fixture, saves a screenshot,
checks the on-disk GRUB selection was consumed and starts the same virtual disk
again to check the Ubuntu default entry. A QEMU rehearsal pass yields an
incomplete guest result because the native topcase and controllers are absent.

```sh
make -j2 build/kernel/srvros.elf
python3 tools/hardware_boot.py stage --ehci-split-trial
python3 tools/ehci_trial_smoke.py "$(cat build/hardware-boot/latest)"
python3 tools/ehci_trial_smoke.py "$(cat build/hardware-boot/latest)" --stall-hub-status
```

Clean source `8a51702a` produced release `91a277b2e434e4b3`. The exact VM
rehearsal verified the readable 1280 × 800 result screen, both emulated EHCI
scans, DMA retirement and the Ubuntu default marker on the second boot.
The ordinary xHCI console rehearsal passed on the same source. For that
trial, `c1a8e397a41363dc` was retained as the previous release. Both installed
manifests and the firmware boot order were verified. The local handoff is
`build/review/macbookpro8-1-ehci-trial-91a277b2e434e4b3/run.json`.

The native screen must show the expected `05ac:0245` topcase through
`0424:2513` port 2 with an 8-byte control packet and both Sandy Bridge EHCI
controllers completing the scan and releasing DMA. Photograph the full screen,
including the release and result, then use the power button to return to
Ubuntu. The on-disk run record binds the photo or result lines to the release
and Ubuntu boot state. A missing completion line leaves the test incomplete.

The operator transcribed the native screen from `91a277b2e434e4b3` as
`INCOMPLETE`. Both controllers reached reset-halted and released their DMA
pages. `00:1a.7` (`8086:1c2d`) completed its scan. It read the `05ac:0245`
topcase device and configuration descriptors through hub `0424:2513` port 2
with an 8-byte endpoint-zero packet, assigning address 3 through hub address
1. This verifies the split control path for the built-in topcase.

`00:1d.7` (`8086:1c26`) stopped before completing its scan. Ubuntu shows a
low-speed Apple IR receiver `05ac:8242` on port 1 of that controller's hub
and the high-speed flash drive `13fe:6700` on port 2. The first trial screen
recorded completion per controller, leaving its failing operation unknown.
The new Ubuntu boot ID, cleared `next_entry`, unchanged
firmware boot order, mounted exFAT workspace and both installed manifests
were verified. The transcript, verification and exact payload were archived
locally outside `build/` alongside the known-good console release.

### Scan failure details

The retry profile keeps the first unfinished operation for each controller
and shows the root port or hub address and port, the controller's `USBSTS`,
and the last sampled port status. Control-transfer failures also show the
USB address, request number and queue descriptor status bytes. The QEMU
stall fixture exercises this screen by returning a USB stall for hub port
2's status request. The retry preserves the same scan and DMA retirement
rules as the first run.

Clean source `00211b89` staged as `47632d5174507ea3`. In QEMU, the normal
fixture completed both scans. The forced stall reported hub 1 port 2 during
preflight, a qTD error on `GET_STATUS` and `USBSTS=0x8007`. Both rehearsals
released both DMA pages, showed the result screen and selected the Ubuntu
default fixture on the next boot. That release was installed for the retry
with `c1a8e397a41363dc` retained for recovery. The prior partial result and
its payload remain archived. The retry record and VM
evidence are in `build/review/macbookpro8-1-ehci-trial-47632d5174507ea3/`.

The operator's native result for `47632d5174507ea3` was `INCOMPLETE`. The
topcase descriptor reads and address 3 were reproduced on `00:1a.7`, and both
controllers released their DMA pages. `00:1d.7` reached hub address 1 port 2
and timed out on the initial `GET_DESCRIPTOR` at USB address 0. The Ubuntu
sysfs route ties that port to the attached `13fe:6700` workspace drive at
480 Mb/s.

The sampled hub port status `0x00100503` shows a connected, enabled, powered
high-speed port and a reset-change indication. `USBSTS=0xa005` shows that the
asynchronous schedule was active at the stop. The setup qTD completed with
status 0, while the requested data IN and status qTDs both remained active
(`0x80`) under the configured 100 ms completion limit. That locates the
timeout before address assignment. The reason the data phase stayed active
remains open. [USB hub status bits](https://github.com/torvalds/linux/blob/master/include/uapi/linux/usb/ch11.h) · [Intel EHCI specification](https://www.intel.com/content/dam/www/public/us/en/documents/technical-specifications/ehci-specification-for-usb.pdf)

Ubuntu return was verified with a changed boot ID, consumed `next_entry`,
unchanged firmware boot order and matching manifests for the trial and the
previous console release. The workspace mounted in Ubuntu. The retry's
transcript, VM evidence and exact payload were archived outside `build/`
alongside the earlier trial.

### Initial flash descriptor timing trial

USB 2.0 allows up to 500 ms for the first data packet of a standard control
read and another 50 ms for status after the last packet. The trial allows
600 ms including host margin for the initial one-packet device descriptor
read at address zero on the captured `00:1d.7` high-speed hub route. The last
port, hub identity and exact request must match. Other requests use the
existing 100 ms limit. [USB 2.0 specification, section 9.2.6.4](https://www.usb.org/document-library/usb-20-specification)

The screen prints the measured wait and received byte count for that request.
It also reports the active EHCI queue overlay token when a transfer fails.
Trial acceptance requires both retired controllers, the topcase descriptors,
an 18-byte flash device descriptor and assigned-address enumeration of the
expected `13fe:6700` flash drive. The trial stops before storage I/O.

Clean source `88d26f10` staged as `7c634ec7f48273c4`. The host fixture passed
an 18-byte response after a simulated 120 ms on the selected route, stopped
at 100 ms on another port and bounded a stalled selected request at 600 ms.
It verified schedule disable after each case. Both exact-stage QEMU recovery
rehearsals and the ordinary EHCI hub regression passed. The trial record and VM
evidence are in
`build/review/macbookpro8-1-ehci-trial-7c634ec7f48273c4/`.

The operator's native result for `7c634ec7f48273c4` was `PASS`. The 18-byte
flash device descriptor completed after 493,456 µs of the 600,000 µs wait.
The flash drive `13fe:6700` reached USB address 2 on `00:1d.7`. The `05ac:0245`
topcase again reached address 3 through hub `0424:2513` port 2 with an 8-byte
endpoint-zero packet on `00:1a.7`. Both controllers completed their scans
and released DMA. The measured flash wait exceeded the former 100 ms limit.

The Ubuntu boot ID changed, GRUB consumed the one-shot entry, and the flash
workspace mounted on the same route. Firmware boot order and the installed
manifests matched preflight, including previous console release
`c1a8e397a41363dc`. The native transcript, verification and exact payload were
archived outside `build/`.

## Attended EHCI keyboard trial

The captured `05ac:0245` configuration identifies boot keyboard interface 0,
interrupt IN endpoint `0x83`, 10-byte maximum packets and an 8 ms interval.
The RAM-only `--ehci-keyboard-trial` profile verifies the topology and this
interface before issuing `SET_CONFIGURATION` and `SET_PROTOCOL` for boot
keyboard mode. It expects the 8-byte boot report. [USB HID specification](https://www.usb.org/document-library/device-class-definition-hid-111)

The periodic queue uses the existing hub and port route, start-split in
microframe 0 and complete-splits in microframes 2–4. Before reusing the queue
for another report, the driver verifies that the periodic schedule stopped
and preserves the endpoint's data toggle. It releases the frame list and
control page after verifying controller halt and PCI bus-master disable.
[Intel EHCI specification](https://www.intel.com/content/dam/www/public/us/en/documents/technical-specifications/ehci-specification-for-usb.pdf)

At the guided `srv>` prompt, type `echo Ehci-42` on the built-in keyboard
and press Return. The trial accepts that line through the kernel's HID
keyboard queue and displays the result for a photo and power-button return.
The prompt accepts this one test line. The keyboard interval is bounded by
90 seconds. The trial leaves the trackpad and flash data interfaces idle.

```sh
make -j2 build/kernel/srvros.elf test-ehci test-keyboard
python3 tools/hardware_boot.py stage --ehci-keyboard-trial
python3 tools/ehci_trial_smoke.py "$(cat build/hardware-boot/latest)"
```

Clean source `520f663f` staged as `241ed4d3abb212d7`. The host fixtures
verified the captured interface match, frame list, split queue layout,
alternating data toggle, 8-byte completion, timeout and DMA retention when
schedule stop is unproved. The kernel's keyboard decoder suite passed.
Both exact-stage QEMU rehearsals verified the held screen and one-shot
return with the native topcase absent. The ordinary xHCI console regression
passed on the same source. The keyboard release was installed for the trial,
with previous console release `c1a8e397a41363dc` and Ubuntu recovery verified.
The trial record and VM evidence
are in `build/review/macbookpro8-1-ehci-trial-241ed4d3abb212d7/`.

The native screen for `241ed4d3abb212d7` reported `INCOMPLETE`, with a typing
timeout, zero completed reports and zero report bytes. In this source the
timeout follows successful keyboard configuration, selection of boot
protocol and acknowledgement of the periodic schedule enable. The raw qTD
transcription is ambiguous. Its likely reading, `0x000a0d80`, matches the
prepared active 10-byte interrupt IN descriptor. The source qTD is written
back on retirement, so the receipt leaves queue traversal and the device's
response unresolved. [Intel EHCI specification, section 4.10](https://www.intel.com/content/dam/www/public/us/en/documents/technical-specifications/ehci-specification-for-usb.pdf)

Both scans completed and both controllers released DMA. The topcase again
reached address 3, and the flash drive returned 18 bytes in 493,359 µs and
reached address 2. Ubuntu returned with a changed boot ID and the GRUB
one-shot entry consumed. The topcase's Linux route and interface, installed
manifests, firmware boot order and exFAT mount were rechecked. The transcript
and exact payload were archived outside `build/`.

### Keyboard periodic polling evidence

Ubuntu's running `00:1a.7` schedule shows the same full-speed keyboard
endpoint 3 IN, 10-byte packet size, 8 ms interval and split mask `0x1c01`.
The trial keeps those settings and requests a keyboard report every 32 ms
using report ID zero. The result screen records whether `SET_IDLE` completed,
and the time to the first 8-byte report if one arrives. Typing still requires
the expected line from the built-in keyboard. [Linux EHCI schedule format](https://raw.githubusercontent.com/torvalds/linux/master/drivers/usb/host/ehci-dbg.c) · [USB HID specification, section 7.2.4](https://www.usb.org/document-library/device-class-definition-hid-111)

On failure the screen shows frame-index movement, whether the controller's
current pointer matched the submitted qTD, the observed complete-split
progress bits, and the last `USBSTS`, source qTD and queue-head overlay
tokens. Samples are taken before schedule disable. Frame-index movement
verifies the controller clock, while the current qTD pointer and overlay
give separate evidence of traversal. The sampled progress mask can miss
transient microframes. [Intel EHCI specification, sections 2.3.4 and 4.12.2](https://www.intel.com/content/dam/www/public/us/en/documents/technical-specifications/ehci-specification-for-usb.pdf)

Clean source `d384a8c2` staged as `0c509b2b181ab24d`. The host fixture
distinguished a moving frame index with an untouched queue from a loaded
qTD with observed complete-split progress. It also verified frame-index wrap,
8-byte report completion and schedule retirement. Both exact-stage QEMU
rehearsals and the ordinary xHCI console regression passed. Release
`0c509b2b181ab24d` is installed with `c1a8e397a41363dc` retained for recovery.
The run record, VM evidence and Ubuntu periodic schedule snapshot are in
`build/review/macbookpro8-1-ehci-trial-0c509b2b181ab24d/`.

The operator reported that the built-in keyboard worked properly on this
native retry. This records working input in the attended profile. The final
screen, exact test line, HID idle acknowledgement, report timing and DMA
retirement counters remain unverified for this run. The observation alone
leaves the reason for the earlier timeout unresolved. Ubuntu returned with
a changed boot ID and consumed `next_entry`. The installed manifests,
firmware boot order and exFAT mount matched preflight. The exact payload and
operator observation were archived outside `build/`.

### Resident keyboard in the regular monitor

Stage with `python3 tools/hardware_boot.py stage --ehci-keyboard-monitor`.
This RAM-only profile claims the captured topcase on `00:1a.7` and enters the
regular monitor. The periodic worker feeds the existing boot-HID decoder.
The on-screen checklist exercises mixed-case echo, history recall, cursor
movement, Delete and `reboot`. Reboot requires halted schedules, bus mastering
disabled, cleared schedule bases and verified MMIO release. The result line
shows completed reports and resource retirement for a photo before reset.
If that verification fails, use the power button to return to Ubuntu.

`tools/ehci_trial_smoke.py <release>` exercises the exact monitor payload
through serial in Q35, including echo, history editing, ACPI reset and
consumption of the one-shot entry. The host EHCI fixture checks periodic
report completion and halt-before-release behavior. The physical keyboard and
native reset are assessed from the installed laptop release.

On release `d7990a68cf4130ff` the operator confirmed the built-in keyboard,
command execution, and clear case distinctions in the regular monitor.
Ubuntu returned with a different boot ID and an empty GRUB one-shot entry.
The installed and recovery manifests, EFI boot order and exFAT mount matched.
The operator report did not specify history editing, the return method or
the EHCI release counters. The exact payload and evidence were archived
outside `build/`.

### Wellspring5 trackpad reference

Ubuntu on this unit binds `bcm5974` to interface 2, while the trackpad data
arrives on endpoint `0x81` of interface 1. The captured descriptor reports
64-byte full-speed interrupt packets and a 2 ms interval. Ubuntu's live EHCI
schedule uses a 1 ms interval and start/complete mask `0x1c01` on that endpoint.
Wellspring5 reports use a 30-byte type 2 header and 28 bytes per finger slot,
so a report with two slots spans multiple packets. Mode selection uses an
eight-byte HID feature read/modify/write with value `0x0300` and index 0.
[Linux bcm5974 reference](https://raw.githubusercontent.com/torvalds/linux/v6.12/drivers/input/mouse/bcm5974.c)

Native release `b47bd60baf233327` scanned the controller and reached the
gesture prompt. The capture timed out with zero decoded frames, 656 invalid
transfers, one ignored two-byte response and an eight-byte last transfer.
The recorded restoration, DMA and MMIO release checks passed. A changed
Ubuntu boot ID and empty GRUB one-shot entry confirmed return. The photo
and verified payload are archived outside `build/`.

Release `a4e7cdb4482bf5c1` read back feature mode 1 after writing it from
mode 8. The longest completed transfer was eight bytes. All 282 eight-byte
transfers failed type 2 decoding, and none started with report ID `0x44`.
The last started with byte 2. The run restored the mode and released DMA and
MMIO. Ubuntu returned and the result and payload were archived.

The next work block adds result logging to the attached exFAT workspace
through the captured high-speed EHCI storage route on `00:1d.7`. It reuses
the shared USB Bulk-Only Transport and workspace code, selects the prepared
volume by UUID and saves one release-named file. Checks cover bulk transfer,
volume selection, flush, unmount and controller retirement. Trackpad report
decoding remains open.

Prepare the workspace marker in Ubuntu and stage with
`python3 tools/hardware_boot.py stage --ehci-trackpad-trial --ehci-trackpad-log-volume <exFAT UUID>`.
Rehearse with `python3 tools/ehci_trial_smoke.py <release>`. The attended trial
opens the checklist before polling. It requires a change in one-finger
coordinates, two simultaneous active contacts, and both click transitions
within 60 seconds. A pass also requires the feature mode to be restored and
both the controller DMA and MMIO access to be retired. The keyboard monitor
payload remains available in the recovery archive.

The trial saves `srvros-work/ehci-trackpad-<release>.txt` and requests a restart
after verified unmount and controller retirement. The result screen stays
visible on a save or retirement failure. A power cycle then returns to Ubuntu.

After the `284f78cff9438b7a` one-shot, Ubuntu returned and mounted the
expected workspace with its marker intact. The release-named report was
absent. The installed payload and recovery images matched their manifests.
The native stopping point and restart method remain unknown. The return
record is archived with the exact payload.

On the second attempt with `284f78cff9438b7a`, the photo shows that SrvrOS
registered the USB disk with 512-byte sectors and found its MBR partition.
The exFAT directory scan failed before the workspace mounted. The controller
released DMA, and a manual power cycle returned to Ubuntu. The trackpad
produced 323 eight-byte responses and zero decoded reports. The photo and
return verification are archived separately from the first attempt.

The SrvrOS parser reproduced the failure in Ubuntu. A read-only metadata
capture verified an exFAT cluster count of 473,128, a 59,142-byte allocation
bitmap with one byte beyond the 59,141 required bytes, and a matching up-case
table checksum. The FAT chains for both streams terminate after one cluster.
The parser now accepts reserved bitmap padding and validates the declared
stream chain. The existing writable limit remains one bitmap cluster.
The host regression checks file creation and remount with the reserved bytes
preserved. Native report save and automatic return still need verification.
[exFAT allocation bitmap specification](https://learn.microsoft.com/en-us/windows/win32/fileio/exfat-specification#715-allocation-bitmap)

The updated Ubuntu checker read all 100 files with zero allocation errors.
The separate writable check found a primary volume dirty flag with valid,
matching boot regions. Offline exfatprogs cleared the flag and normalized
the bitmap length. The read-only writable check then passed with zero writes.
Native release `a730b00708a8820b` mounted the USB workspace and saved a
4,047-byte report that Ubuntu read back and verified by release and hash.
The saved log ends before the final unmount and reset messages. Ubuntu
booted with the one-shot entry consumed. The trackpad still timed out with
zero decoded reports, 242 eight-byte transfers and one ignored response.

Source `09b320bb`, release `1ee4e80c7cbf4111`, selects and verifies hub
alternate 1 before enumerating the topcase. It arms six interrupt transfers per
periodic schedule window. Short packets advance to the next report buffer,
and the next batch keeps the endpoint data toggle after the schedule stops.
The USB report adds the batch and completion counts and the latest eight-byte
sample. Local EHCI tests exercise the positive and refusal cases. The exact
release passed the VM's checklist, absent-controller and one-shot Ubuntu
default checks. Trackpad gestures require the attended native trial. A clean
Ubuntu `sync` and unmount cleared the mounted flash drive's dirty flag, and
the offline writable check passed with 102 files and zero writes or allocation
errors.

The native `1ee4e80c7cbf4111` run verified hub alternate 1 and completed
234 interrupt transfers across 40 schedule windows. One short response was
ignored and 233 eight-byte responses were rejected. The last was
`02 00 00 00 00 00 02 00`. Feature mode changed from 8 to 1 and was restored.
The capture decoded zero type 2 reports and timed out with motion, contacts
and clicks unverified. The topcase controller released DMA and its MMIO map.

Ubuntu read back the 4,178-byte report from the expected USB volume and
confirmed the consumed one-shot and unchanged EFI entries. The current,
console recovery and keyboard monitor payloads matched their manifests.
USB contents matched the pre-trial copy except for the new report and the
expected sidecar addition and workspace marker access time. The read-only
offline allocation check passed for all 103 files. The saved report ends
before the guest log controller's final teardown and reset messages.
The run record, report and exact payload are archived outside `build/`.

On the same topcase and controller, Ubuntu `7.3.0-11-generic` completed 988
gesture transfers on endpoint `0x81`. All began with `0x74`, with 718 reports
of 58 bytes and 270 of 86 bytes. SrvrOS's Type 2 decoder accepted all 988 in a
host replay, with one-finger motion, two active contacts and both click
transitions. The native eight-byte sample was absent from the Ubuntu capture.
The usbmon reader reported zero lost events.

In five Ubuntu starts, the mode-1 feature write completed 33–1,765 µs before
the first 478-byte interrupt submission, with a median of 156 µs. The saved
SrvrOS release performs an extra feature readback, programs the frame list
and renders the readiness prompt before enabling its periodic schedule.
Its mode-to-arm interval was unmeasured. The next native check should isolate
that sequence and log the arm timing and first endpoint payload. The Ubuntu
comparison was saved beside the original report on the USB workspace and the
offline check passed with 104 files. [Linux usbmon ABI](https://docs.kernel.org/usb/usbmon.html)

The timing candidate is source `5b446f31`, release `cacf59a022b41970`.
It prepares the first batch and displays the complete checklist before the
mode write. The timing starts when software observes the control transfer
complete. The report records the periodic enable request, the controller's
acknowledgment and the first observed interrupt completion relative to that
point. It includes the entire first payload as ordered hex chunks, then uses
the normal mode restoration and USB save path. The EHCI host tests verified
the request order and the retained multi-packet payload. The exact VM payload
passed the checklist, absent-controller and Ubuntu-default rehearsal.

The native `cacf59a022b41970` trial requested periodic enable 13 µs after
observed completion of the mode write. The controller acknowledged at 15 µs.
The first interrupt completion arrived at 474,169 µs and carried `60 02`,
which the decoder ignored as a two-byte response. The following 366
completions carried eight bytes, with the last sample matching the previous
trial. The post-capture feature read was 1, the original mode was restored,
and the topcase controller released DMA and its MMIO map. The trial timed
out with zero decoded Type 2 reports. Prompt rendering and intermediate
feature readback were eliminated from the mode-to-arm interval in this run.

The release-matched 4,363-byte USB report was verified after remount in
Ubuntu. The one-shot was consumed, firmware entries matched, and the
installed and recovery payloads verified. Prior file contents were preserved,
with the expected sidecar updates for the two reports and the workspace
marker access time. The offline allocation check passed with 105 files and
zero writes. The saved log ends before the final USB teardown and reset.
The exact payload and return evidence are archived outside `build/`.

The Ubuntu initialization comparison for `cacf59a022b41970` used live
topcase reauthorization on the same hub and EHCI controller. After
`SET_CONFIGURATION 1`, `usbhid` sent `SET_IDLE` and retrieved the 156-byte
keyboard report descriptor on interface 0, sent two keyboard output report
requests, then sent `SET_IDLE` and retrieved the 27-byte vendor report
descriptor on interface 1. The mode-1 write completed about 232 ms after
configuration in this sample. The native profile skips these HID requests.
The live Ubuntu schedule confirms 64-byte packets on endpoint `0x81` and
hub port 2, with a 1 ms period and mask `0x1c01` matching native construction.
Ubuntu resubmits its interrupt URB on the running schedule. Native keeps
six queued descriptors per window and checks schedule stop before rearming.
The usbmon evidence covers USB requests at the host driver boundary.
[Linux usbhid](https://raw.githubusercontent.com/torvalds/linux/v6.12/drivers/hid/usbhid/hid-core.c) · [Linux EHCI queue code](https://raw.githubusercontent.com/torvalds/linux/v6.12/drivers/usb/host/ehci-q.c) · [Linux usbmon ABI](https://docs.kernel.org/usb/usbmon.html)

Interface 2 declares a four-byte mouse report including ID `0x02`. Interface
1 declares a 512-byte HID input report including ID `0x44`. A separate Ubuntu
probe confirmed mode 8 and saw no completed interrupt payloads on `0x81`
or `0x84` in 20 seconds using their descriptor intervals. Ubuntu restored
the input drivers and mode 1, with valid Type 2 reports during the monitor
window. The source of the native eight-byte frames remains open. The
comparison report is saved on the USB workspace. The read-only allocation
check passed with 106 files, and the raw Ubuntu traces are archived locally.

The HID replay trial starts from `2ab5c95d` on the `61111819` base. A second
Ubuntu capture verified that both keyboard output requests carry `01 00`.
The native candidate replays the six observed HID requests and their
configuration-relative submission offsets before reading and writing the
trackpad feature report. It records partial progress and the timing of the
mode write. The scoped MacBookPro8,1 trial retains the existing EHCI interrupt
queue, gesture checks and USB report path. The open PRs and Pro11,2 branch
have no overlapping EHCI work. The next checkpoint is the exact VM rehearsal
and an attended one-shot with the same flash drive and Ubuntu recovery.

Source `7365fd5d`, release `c1a658684ae3c9e1`, is the HID replay candidate.
It uses the captured submission times as minimum offsets after
`SET_CONFIGURATION 1`, including the 247,973 µs offset for the feature
read. The host fixture verified all request fields and both keyboard output
payloads, and verified that a short HID descriptor response stops the trial
before the mode switch. The exact VM payload passed the checklist,
absent-controller and Ubuntu-default rehearsal with the USB report enabled.

Native release `c1a658684ae3c9e1` completed all six replay requests. It
requested the feature read at 247,975 µs and completed the mode write at
248,783 µs after configuration. The EHCI queue became active 5 µs after
the write. The first transfer completed at 224,369 µs with `60 02`, matching
the previous trial's first payload. The other 386 completions were eight
bytes each, with the same final sample as before. The gesture capture timed
out with zero decoded Type 2 reports. The post-capture feature read was 1,
the original mode was restored, and the controller released DMA and MMIO.

Ubuntu verified the 4,507-byte USB report, consumed one-shot, current and
recovery payloads, and unchanged firmware entries. The existing USB file
contents were preserved apart from the expected sidecar updates. The
read-only allocation check passed with 107 files and zero writes. The saved
report stops before the final USB controller retirement and reset. The
native evidence, exact payload and Ubuntu replay input are archived together.

The feature and queue comparison starts from `de014e05` on the `61111819`
base. It captures the complete native feature reports before and after the
mode switch and restoration, plus queue-head and qTD progress through the
first batch. It compares them with the archived Ubuntu USB trace and a live
Ubuntu EHCI queue sample. The native changes are observations within the
existing trackpad trial and its fixtures. The HID replay, interrupt queue
and USB write path retain their timing and configuration. No overlapping EHCI
work was identified in the open PRs. The next checkpoint is the exact-stage
VM rehearsal and an attended one-shot with USB collection.

Source `c1f1cbb8`, release `22f0ade122d96d67`, is the instrumented
candidate. Its exact VM payload passed the checklist, absent-controller and
Ubuntu-default rehearsal. The host fixture verified full mode byte retention
and split-state, token and link sampling for a multi-packet transfer. The
live Ubuntu reference retained 12 retired qTD snapshots from endpoint
`0x81`. Each completed 58 of 478 requested bytes, with matching qTD and
overlay tokens, alternating toggle and C-progress `0x04`. The earlier USB
trace supplies the complete mode payloads `08 05 00 00 00 00 00 00` and
`01 05 00 00 00 00 00 00`. The Ubuntu reference was saved to the flash
drive alongside the path reserved for the upcoming native report.

Native `22f0ade122d96d67` verified the full before, mode-write, post-capture
and restoration feature payloads against Ubuntu. The endpoint and capability
words agreed after masking the assigned device and hub addresses. All six
first-batch qTDs retired with matching overlay tokens, expected current and
next links, alternating toggles and sampled C-progress `0x04`. Their actual
lengths were 2, 8, 8, 8, 8 and 8 bytes. Each of 12 sampled Ubuntu qTDs
completed 58 bytes from the same 478-byte request. The native capture timed
out with zero decoded gestures and 649 rejected transfers. The source of
the short completions remains open. Linux reuses a running queue head and
resubmits through a dummy descriptor. That queue behavior remains a
separate variable from the measured feature payload and endpoint settings.

The native report, Ubuntu reference and comparison were verified on the
flash drive after remount. The offline allocation check passed for all 110
files with zero writes. The one-shot was consumed, Ubuntu returned, and the
installed and recovery payloads matched. The native report ends before the
USB controller's final teardown and reset. The evidence and exact payload
are archived outside `build/`.

The single-request trial starts from `1a3c2da6` on the `61111819` base.
The existing HID replay and mode timing stay in place. The candidate keeps
one periodic queue head linked, with one active interrupt request followed
by an inactive dummy qTD. On verified retirement it publishes work through
the old dummy while preserving the controller-owned overlay and toggle.
The changes are scoped to the trackpad trial and its fixtures. The current
open PRs have no overlapping EHCI changes. The next checkpoint is an exact
VM rehearsal and an attended one-shot with USB logging and Ubuntu recovery.
[Linux EHCI queue publication](https://raw.githubusercontent.com/torvalds/linux/v6.12/drivers/usb/host/ehci-q.c)

Source `1462416f`, release `bc98fee76d0e18c3`, is the staged running-queue
candidate. It records submissions, completions and the first six queue
snapshots. The host fixture verified one schedule start and stop across
11 requests, retained the hardware toggle, and refused to republish when
the fake controller advanced into the inactive dummy. The exact VM payload
passed the checklist, absent-controller and Ubuntu-default rehearsal.

Native `bc98fee76d0e18c3` completed all six HID requests and retained the
same complete mode payloads as the previous trial and Ubuntu. The periodic
queue started once and recorded 384 resubmissions and 384 completions, with
the final request still pending at the gesture deadline. The first six
snapshots verified alternating descriptors and data toggles, matching qTD
and overlay tokens, and C-progress `0x04`. Their transfer lengths were
again 2, 8, 8, 8, 8 and 8 bytes. The full run logged one ignored response,
383 rejected eight-byte transfers, and zero decoded gestures. The original
mode and topcase DMA and MMIO retirement verified.

Ubuntu returned with the one-shot consumed and the EFI entries unchanged.
The 6,275-byte native USB report matched its archived copy. The read-only
allocation check passed for all 111 files, and prior file contents were
preserved with the expected sidecar updates. The exact payload and report
are archived outside `build/`. The saved report stops before USB teardown
and reset.

Source `10917f4d`, release `d4a82982f7c2bccb`, adds the raw endpoint trace.
The host fixture verified separate queues on `0x81` and `0x84`, their
payload lengths, bounded sample logging, and refusal to run the mouse phase
after an unsafe primary queue state. The exact stage passed its QEMU
checklist, absent-controller, and Ubuntu-default rehearsal.

Ubuntu USBFS and usbmon captured matching mode-1 completions on this unit.
Endpoint `0x81` returned 765 58-byte and 561 86-byte frames, all beginning
with `0x74`, at the descriptor interval of 2 ms. All 56 requests on endpoint
`0x84` timed out at the 8 ms descriptor interval. The full feature payload
and all three driver bindings were restored. The existing Ubuntu
`bcm5974` 1 ms baseline shows the same frame lengths and leading byte on
`0x81`. Both fresh traces and their summary were saved to the USB workspace.

Native `d4a82982f7c2bccb` recorded one `60 02` completion about 224 ms after
the mode write and 308 eight-byte completions on endpoint `0x81`. The 15
logged eight-byte samples and the final response all start with `0x02`.
The queue head identifies endpoint 1 with a 64-byte max packet, and the
first six retired qTDs and their overlays agree on the transfer lengths.
The separate 15-second `0x84` phase had no completions. This agrees with
Ubuntu on `0x84`, whose mouse descriptor specifies a four-byte ID `0x02`
report. The native trial recorded zero Type 2 gestures and verified the
feature restoration and topcase DMA and MMIO release.

Linux `bcm5974` reports the same eight-byte symptom when the mode switch
is sent before the interrupt control response. It returns to normal mode,
waits about 1 ms, and retries Wellspring mode. That is the leading explanation
for the native `0x81` traffic even though the feature readback says mode 1.
The host-side traces identify the queue that completed and leave the physical
packet source and device state unverified. A bounded native retry after the
`60 02` response can test whether the Linux recovery restores Type 2 frames.
[Linux mode recovery](https://github.com/torvalds/linux/commit/fc1e8a6f129d87c64ac8e58b50d9dfa66217cfda)
[USB trace scope](https://docs.kernel.org/usb/usbmon.html)

Ubuntu returned and consumed the one-shot. EFI entries and the installed
and recovery payloads verified. The 8,434-byte native result and comparison
matched their archive copies after USB remount. The read-only allocation
check passed for 115 files with zero writes. The saved native report ends
before the flash controller's final teardown and reset.

Source `6489a417`, release `53177189337d3d65`, is the staged mode-recovery
trial. The host fixture verified the normal and Wellspring control writes,
the minimum 1 ms wait, queue resumption with the controller's data toggle,
and restoration on timer failure. The exact-stage VM verified the operator
checklist, absent-controller handling, and Ubuntu-default rehearsal. The
flash report records the trigger, feature writes, wait and resume timing,
and the first decoded Type 2 frame after the retry if one arrives.

Native `53177189337d3d65` passed. The initial `0x81` queue again completed
`60 02` followed by an eight-byte `0x02` frame. The diagnostic paused the
queue and wrote mode 8, recorded a 1,014 µs wait, read back mode 8, and
wrote mode 1. The two writes completed 1,605 µs apart. The same queue
resumed 14 µs after the retry, and its first Type 2 frame arrived 5,502 µs
after the Wellspring write. It was 58 bytes and began with `0x74`, matching
the Ubuntu reference. The first six transfer lengths were 2, 8, 58, 58, 58
and 58 bytes with alternating qTDs and data toggles across the retry.

All 224 post-retry completions decoded as Type 2, with a maximum length of
86 bytes. The trial verified one-finger motion, two contacts, and click press
and release. Endpoint `0x84` had no completions. The full original feature
payload and topcase DMA and MMIO release verified. This accepts recovery and
gesture decoding in the isolated native trial.

Ubuntu returned with the one-shot consumed, EFI entries unchanged, and the
installed and retained payloads verified. The 7,667-byte native report and
the recovery comparison matched the archived copies after USB remount. The
offline allocation check passed for 117 files with zero writes. The saved
native report ends before flash-controller teardown and reset.

Source `738795d8`, release `c431c3461b31a9a3`, is the desktop pointer
candidate. The boot option `srvros.ehci=trackpad` selects the resident
input worker for the captured topcase during regular startup. The attended
profile connects the same worker to the regular compositor and launches
the checklist in Text. It checks cursor movement on both axes, mouse
activation of maximize and restore, and pointer selection of Return to
console. A 90-second deadline allows an incomplete run to save its report.

The host fixtures passed EHCI transfer, Type 2 pointer, ordered button-edge,
and mouse ABI checks. The exact QEMU boot opened the in-guest checklist at
1280 × 800. Virtual PS/2 input exercised both axes, both title-bar actions,
and the return menu. The absence of the captured topcase kept the VM's
overall hardware result incomplete. The reboot rehearsal returned to the
Ubuntu default. The attended image carries the compositor, Text and its
required helpers in RAM so the recovery image still fits on the EFI volume.

The operator confirmed the built-in trackpad worked in native desktop
`c431c3461b31a9a3` and reported a flash save verification warning on exit.
Ubuntu returned and consumed the one-shot, and EFI entries and retained
payloads verified. The report was absent. All 117 workspace files matched
their backups, and offline allocation and writable checks passed. The
operator observation does not supply the compositor or retirement counters.

The exact staged initramfs and current USB partition reproduced the save
blocker in a read-only host replay. The desktop bootstrap allocated inode 2
to `/fat`, while the workspace sidecar already assigned it to `/work`.
Additional boot inode numbers overlapped saved metadata. Writable admission
refused even though exFAT allocation passed with zero I/O writes or flushes.
The shared fix in PR #554 assigns generated boot IDs to a separate range.

The merge at `3849ae3b` brings in the upstream boot-inode fix. The read-only
replay found eight collisions with the original code and zero after the
merge. Writable admission passed with the workspace metadata unchanged.
Release `0a4b6e655574e009` passed the host regressions, the exact desktop VM
rehearsal, and writable admission for the current 118-file USB workspace
using its exact staged initramfs. The previous run's Ubuntu return note is
on the flash drive. The native retry will check the release-bound desktop
report after the pointer and click checklist.

The native desktop retry on `0a4b6e655574e009` passed the compositor
checklist at 1280 × 800. The built-in trackpad moved the pointer on both
axes, maximized and restored the Text window, and selected Return to console.
The driver recovered Wellspring mode after a 1,013 µs wait. It recorded 910
valid reports, 691 motion events, and four presses and four releases. It
restored the original mode and released the topcase resources. The aggregate
marker was `INCOMPLETE` because the driver counted one malformed frame. The
runtime report does not include that frame's length or bytes.

The operator confirmed the trackpad and reboot worked. Ubuntu read back the
21,272-byte native report, consumed the one-shot, and verified the retained
EFI and recovery payloads. The offline allocation check passed for all 119
files with zero writes. The previous user files matched their backups, and
the flash-drive report matched its archived copy after remount. The one-time
Ubuntu verifier removed its own startup entry after collecting the report.

Source `89c9a802`, release `e064782e489c1a51`, retains the first four
malformed desktop completions in full and counts further rejects. The report
records the completion ordinal, length and bytes, the observation time in
the worker, time since queue activation and the previous valid frame, and
the EHCI frame index and descriptor tokens. The host fixture verifies that a
478-byte sample survives buffer reuse and that further rejects cannot
overwrite it. The exact desktop VM rehearsal and read-only USB admission
with all 119 files passed. The native run uses the same Text checklist.

Native `e064782e489c1a51` passed the desktop checklist and the strict
transport check. The initial eight-byte response triggered the expected
Wellspring recovery, with a 1,013 µs wait. The driver recorded 1,153 valid
reports, 841 motion events, five presses and five releases. The malformed
trace had zero samples and zero omissions. The isolated malformed frame
from `0a4b6e655574e009` did not recur. The original mode and topcase resource
release verified.

The 21,347-byte native report matched its archived copy after Ubuntu
returned and the USB was remounted. The read-only allocation check passed
for 120 files with zero writes, and prior user files were preserved. The
one-shot was consumed and the retained recovery payloads verified.

The combined input candidate uses the same `srvros.ehci=trackpad` boot
option for the regular desktop. One controller worker owns `0x81` and
`0x83`. The keyboard uses one frame per eight and the trackpad uses the
other seven, giving their shared transaction translator disjoint split
windows. Configuration replays the existing HID setup, selects keyboard
boot protocol and enters Wellspring mode. The v2 attended profile opens
Text, checks typing into Find, and exercises pointer motion, maximize,
restore and the return menu. The native report counts keyboard edges and
invalid reports alongside the existing pointer, mode and retirement data.

Source `9020482e`, release `159368a637be087a`, passed the EHCI and pointer
host fixtures and the exact-stage QEMU checklist with virtual PS/2 input.
The rehearsal showed `Ehci-42` in Text's Find field, completed both
window actions, and selected Return to console before restoring the Ubuntu
default. The stage passed read-only writable admission for all 120 files
on this unit's flash workspace. The release is installed for a one-shot
native trial with the working console and standalone keyboard retained.

In the native `159368a637be087a` run, the operator confirmed the built-in
keyboard worked in the desktop and the trackpad did not. Ubuntu returned
and consumed the one-shot. The automatic verifier and a subsequent remount
both found the release report missing. All 120 pre-trial files matched
their backups, offline allocation passed with zero writes, and the EFI
entries and retained releases verified. The combined trial is incomplete.
Trackpad queue progress, topcase retirement and the point at which the
native save stopped remain unknown.

The v3 topcase diagnostic keeps the failing combined schedule and HID
sequence for comparison. It logs both periodic queue heads, the last
observed descriptor state and the first six request lifetimes per endpoint.
The trackpad samples record the wire report ID. The keyboard samples
record lengths and queue progress only. The startup snapshot uses the
separate flash controller before the desktop opens. Exit attempts a new
flash report after the topcase worker retires. Control+Alt+Escape and the
90-second deadline both reach cleanup even when the pointer is unusable.

Source `273f99a1`, release `3388f68afd5dc712`, passed the host fixtures
and two exact-stage QEMU rehearsals. The regular checklist completed in
one run. The other exercised the keyboard-only exit, reached the final
save attempt and returned to the Ubuntu default fixture. The VM recorded
both save attempts with the captured flash controller absent. The exact
RAM image passed write admission against this unit's 120-file workspace.

Native release `3388f68afd5dc712` passed with both built-in inputs. At
startup `0x81` had returned the two-byte `0x60` status packet and still had
an active request. `0x83` had an active request and no completion before
typing. The first touch produced an eight-byte `0x02` response at 4.894 s
after queue activation. The existing recovery restored normal mode, waited
1,014 µs and reselected Wellspring mode. The next observed completion was
a 58-byte `0x74` report at 4.904 s. Both queues continued to make progress
with the same frame allocation as the previous trial. The added startup
observations and flash save changed when Text opened. The earlier
trackpad failure did not recur and its cause remains unverified.

The desktop recorded 1,285 valid trackpad reports, 980 motion events,
six click presses and releases and zero malformed frames. The keyboard
returned 22 valid reports and eight press and release transitions. Typing
into Find, maximize, restore and pointer exit all passed. Mode restoration
and topcase retirement verified. Ubuntu read back the 11,044-byte startup
report and the 31,676-byte final report, then verified both hashes after
remount. All 120 prior files were preserved apart from the expected
metadata update. The offline allocation check passed for 122 files with
zero writes. Ubuntu consumed the one-shot and the retained payloads
verified.

Repeat boot 1, `eef462bd3beddb22`, reproduced the unresponsive trackpad
with the same payload and both USB reports intact. `0x81` completed 537
requests and returned zero valid pointer reports. The first eight-byte
`0x02` packet triggered the same mode retry as the passing release. Its
next completion was another eight-byte `0x02` packet. At the same point,
the passing release returned a 58-byte `0x74` report. The failure recorded
535 rejected packets and 34 valid keyboard reports. The first keyboard completion came
after the failed mode recovery. The keyboard-only exit, resource retirement,
and readback of both files verified. The offline allocation check passed
for 124 files with zero writes.

Repeat boot 2, `71e6c80c0828b18a`, passed the desktop checklist. The
trackpad returned one more eight-byte `0x02` response after the retry, with
the same sample bytes as the first post-retry response on boot 1. The next
completion was a valid 58-byte `0x74` report. The trace ended with 1,058
valid trackpad reports and 22 valid keyboard reports. The single rejected
frame kept the strict aggregate result incomplete. Both USB reports and
the 126-file offline allocation check verified.

Repeat boot 3, `e55e9ccf651097bb`, passed the desktop checklist and strict
transport checks. The first post-retry completion was a valid 58-byte
`0x74` report. The trackpad recorded 891 valid reports, 677 motion events,
four click presses and releases and zero malformed frames. Keyboard input
returned 22 valid reports. Both files verified, and offline allocation
passed for 128 files with zero writes.

The repeat stages used byte-identical kernel, initramfs and EFI loader
artifacts from `3388f68afd5dc712`. The release IDs gave each startup and
final report its own path. The keyboard worked in all three warm boots.
The desktop checklist passed in two boots. On both boots with an eight-byte
post-retry sample, its first occurrence preceded the first completed
keyboard request. The first rejected bytes matched exactly. The failure
therefore reproduced while the trackpad queue continued to complete USB
requests. The underlying reason the report format persisted is still open.
Ubuntu consumed all three one-shots, and all six flash reports matched
their archived copies on the final remount. Prior user files were preserved.

The desktop recovery now waits an interval of one second before retrying
again on an eight-byte `0x02` startup response, up to four total attempts.
It stops retrying after valid trackpad reports begin. The first response
after each attempt and the time to the first valid frame are recorded in
the startup and final diagnostics. The worker preserves both queues and
their data toggles. A failed feature transfer can resume the keyboard
schedule after idle and parked-descriptor checks. The existing report
path records these attempts and continues to count other malformed frames.
Linux uses the same one-second throttle for a repeated mode reset.
[Linux mode recovery](https://github.com/torvalds/linux/commit/fc1e8a6f129d87c64ac8e58b50d9dfa66217cfda)

Source `c1145332`, release `942314bc1c6ab8ed`, passed the EHCI, keyboard
and pointer fixtures and the exact-stage normal and keyboard-only VM
rehearsals. On the MacBook the first retry yielded a valid 58-byte report
after 7,203 µs. Motion, physical clicks, resource release and 21 valid
keyboard reports verified. The exact Find-field text marker was absent,
so the desktop aggregate was incomplete. This boot did not exercise an
additional retry. Both reports matched after remount and the 130-file
offline allocation check passed.

Release `66f988ee64dc5135` reproduced the failure on the same build. All
four retry cycles completed and read normal mode `8` before writing
Wellspring mode `1`. The trackpad returned 406 eight-byte responses and
zero valid frames. The keyboard-only exit worked. Both flash files and
the 132-file allocation check verified.

The follow-up desktop recovery resumes periodic polling between the normal
and Wellspring writes. It keeps both queues live for up to 300 ms in normal
mode. A `60 02` status response allows the switch after the minimum 1 ms
wait. The timeout also advances the switch when the trackpad is quiet.
Both control exchanges still acquire an idle periodic schedule and keep
pending descriptors and data toggles intact. Each attempt records normal
mode completions and the status response alongside the final report.

Source `35572c70`, release `be59d55498834452`, passed the EHCI, keyboard
and pointer fixtures, both exact-stage VM exits and the native desktop
checklist. The first eight-byte response started a normal-mode poll.
The status wait expired at 309,459 µs with zero normal-mode completions.
After the Wellspring write, the next observed completion was a valid
58-byte `0x74` report, 8,724 µs after resuming. The desktop verified the
Find text, both pointer axes, physical clicks and pointer exit. It recorded
993 valid trackpad reports, zero malformed frames and 22 valid keyboard
reports. Mode restoration and topcase retirement verified.

The startup and final reports matched their archives after Ubuntu returned
and the drive was remounted. The offline allocation check passed for 134
files with zero writes.

Three more warm boots used the same kernel, desktop image and EFI loader
as `be59d55498834452`. Each boot passed the full desktop checklist and the
strict native result. Each observed one initial eight-byte response and
returned a valid 58-byte `0x74` report on the first completion after one
recovery attempt. The normal-mode dwell was 309,466–309,474 µs and the
valid completion followed resumption by 8,748–8,769 µs. No normal-mode
status responses or malformed frames were observed.

| Release | Valid trackpad reports | Valid keyboard reports | Flash readback |
| --- | ---: | ---: | --- |
| `886c207a4111afe2` | 873 | 21 | Startup and final |
| `256f075ccad6f9a4` | 888 | 36 | Startup and final |
| `207ea10a0545a290` | 844 | 22 | Startup and final |

Ubuntu consumed all three one-shots. All six reports matched their archives
after final remount. The offline allocation check passed for 140 files with
zero writes. This is four consecutive native passes for the revised image.
The persistent eight-byte stream did not recur. Recovery from an already
persistent stream remains unverified on this build.

## Live desktop saved-file checkpoint

Runtime source `0c067180` retains the captured `00:1d.7` flash controller
while the desktop runs. The v5 file trial at staging source `1664abbe`
opens a new release-bound document at `/work/srvros-work`. The startup and
final reports use the same mounted workspace. The file trial verifies the
edited bytes after Text exits and flushes the reports before unmounting
and retiring the flash controller. Its on-screen checklist uses pointer
placement to reach the last line on the built-in keyboard layout.

Release `75525ae902f943ab` passed the EHCI, keyboard and pointer fixtures.
The exact-stage VM used disposable MBR/exFAT media and verified Text
save and reopen, both report files, clean allocation and Ubuntu default
return. The keyboard-only variant saved both reports and left its trial
document at the original content.

The MacBook mounted the flash workspace over the captured EHCI controller,
then Text opened the 542-byte seed, saved the edit and reopened the
549-byte document. The native 1280 × 800 desktop passed typing, both
pointer axes, maximize and restore, and return. The topcase recorded
1,143 valid trackpad reports, 26 valid keyboard reports and zero malformed
frames. Ubuntu consumed the one-shot. After remount, all three new files
matched their archives and the 140 previous user files were preserved.
Offline allocation passed for 143 files with zero writes.

## Capability ledger

| Capability | State | Next evidence |
| --- | --- | --- |
| Native boot and display | Console and the 1280 × 800 desktop verified on the internal panel | Retain desktop boot coverage during later trials |
| Keyboard | Built-in monitor commands and desktop typing verified, including integration release `7cf2eafd5fb1972a` | Retain keyboard coverage during further topcase work |
| Trackpad | Revised normal-mode polling passed motion, clicks and strict transport checks on four consecutive warm boots. Gesture trial `0461d583cba8b3e7` passed two-finger scrolling in both directions and held-click dragging in Text, including movement with two contacts | Retain gesture coverage in later desktop trials. Capture a persistent eight-byte stream if it recurs |
| USB workspace | Live desktop Text save and reopen and both report files verified, including on integration release `7cf2eafd5fb1972a` | Qualify longer desktop file activity in a separate trial |
| Brightness | Internal panel adjustment and restoration verified on `4befbb5325d5ed2f` | Retain the explicit brightness trial |
| Audio | Built-in right speaker and stream teardown verified on `024a87e1e8d4bf42`. This unit has a broken left speaker | Qualify audible left-channel output with working hardware |
| Fan and CPU temperature | Read-only internal fan, core and package readings verified on `5e4d9efffb95d338` | Retain firmware fan control |
| Battery and AC power | Connected, disconnected and reconnected readings verified on `0cb82183e1678a63` | Retain read-only charger and battery coverage |
| Lid and suspend | The dedicated trial passed on `1f963df6a1af2eb8`. Desktop trial `0f47cc3450640e35` passed lid-triggered S3 wake, same-session display, keyboard, trackpad, and USB recovery. Both reports were verified. Two desktop lid runs with restored interrupt state recorded no vector-1 panic | Acceptance covers the attended MacBookPro8,1 desktop trial |
| Wired Ethernet | The production BCM57765 provider passed connected and disconnected desktop startup on `657931e51d2152c8` and `e0c0bff8e7ef17ae`, including 1 Gb/s full-duplex DHCP, sustained gateway traffic, and three cable cycles | Retain both startup and cable recovery checks |
| Wi-Fi | Settings Connect, Disconnect, and reconnect passed on BCM4331 against `Demers2.4` in `d6defd5b7a97090b`. The original association resumed gateway traffic after a 15-second driver receive gap in `c809111f83871175`. Both trials saved both reports | Three instrumented warm startups passed WPA2, DHCP and gateway traffic. Two corrected cold starts on `1c813017` admitted the Apple subsystem and passed the same connection checks, with both reports verified each time. Access-point outage and automatic reassociation testing are deferred |

The local host checkpoint, exact VM evidence and first console return are in
`build/review/`. Keyboard reports and trackpad input follow the native
enumeration checkpoint. Keep the verified console payload available for
recovery and retain the existing xHCI regression coverage.

## Local account USB trial preparation

The trial targets the separate EHCI controller used for the flash workspace.
Linux reports 090c:1000 for the 4 GB spare, with high-speed bulk endpoints
0x81 and 0x02, each using 512-byte packets. For this trial put that drive in
the port normally occupied by the 13fe:6700 flash workspace. Disconnect the
workspace drive first. The trial kernel checks the controller, hub route,
device descriptors and GPT system partition identity before enabling writes.
The Mac skips AHCI discovery in this mode. Ubuntu stays on the internal drive.

Build the matched kernel, applications, exFAT and display-scope probe. Record
their provenance, then run the preparer against a new directory on the host.

```sh
python3 tools/multiuser_trial.py build/review/macbook-account-trial \
  --ovmf /usr/share/OVMF/OVMF_CODE_4M.fd --ovmf-vars /usr/share/OVMF/OVMF_VARS_4M.fd
```

The preparer creates a distinct disk identity, an owner credential and 64
single-use password salts from the host OS. Enrollment and reset consume a
salt from the reserve when the native entropy device is unavailable. Build
a fresh image for each installation. After recovering or cloning an older
snapshot, replenish the reserve with fresh host-generated salts before adding
or resetting credentials. Exhaustion refuses new credential writes.
The owner password is in the preparer's private output directory. The image
has its own sign-in entry. An attended checklist opens in Text on owner login.
Trackpad, selected USB writes, lid locking and power-off require native evidence.

### December 11 shared-folder return

The operator reported that both accounts could save in their own public folders
on the December 5 trial at `2ebfba776`, but could not read each other's files.
The returned USB's SrvrOS metadata records mode 0755 on the shared parent and
both account folders, and 0600 on the published regular file. The follow-up
covers default creation modes and Files' guarded copy, with a two-account
guest check before another native trial.

The matched follow-up build used SrvrApps `3b7bf3f`, SrvrUI `4c05fc0` and
SrvrPorts `6c30b9a`. In the two-account QEMU run, alpha and beta each saved
a document from Text and copied a private document with Files. After reboot
each opened the peer's published document from Files and read both copies
from Terminal. Both peer overwrites and private-home reads failed. The
persisted files belonged to their publishers with mode 0644. The host
process, guarded-copy, whole-file write and streaming regressions passed.
The next native check is step 4 in the updated trial checklist.
