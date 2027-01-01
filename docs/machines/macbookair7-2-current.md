# MacBookAir7,2 current status

Updated 2026-12-31 (America/New_York). Reference A1466 with partial desktop/device acceptance.
The [dated journal](macbookair7-2.md) preserves exact-source history.

## Shared machine detection · December 31

Air7,2 owns the shared detector, boot entry and test matrix on
`device/macbookair7-2/unified-image`. See the
[device handoff](../unified-machine-bringup.md) and
[rollout](../unified-machine-image.md). Code `7ec15df69` is based on
`d9fa1f02f` with Apps `cfd3576dd`, UI `85cc018b3` and Ports `ff7f4aa8e`.
The local Ubuntu comparison found the expected topcase on xHCI.

```text
source=linux-dmi status=matched model=MacBookAir7,2 input=xhci topcase=05ac:0291 scale_hint=1 mode=observation-only
source=linux-usb status=matched mode=observation-only
```

Host fixtures passed all seven exact pairs, 42 crossed pairs, corrupt
and conflicting tables and the existing display and radio checks.
One Q35 probe ISO, SHA-256
`f49b2daae1f7dcd79bcb650bff70248a98ec137b0298e2e1c5197d58006a854f`,
reported seven matches and three refusals before PCI startup. Next,
compare the other units' input evidence and rehearse framebuffer
recovery. No native trial or new hardware acceptance. Installed
`1a8afb3de1fe19db` and recovery `ae7b5048c0683033` remain unchanged.

## Sleep and wake on Air7,2

**December 31, both desktop lid cycles passed.** The operator confirmed
normal operation after both openings in [ordinary Wi-Fi Home](../testing.md#air-bcm4360-in-ordinary-home).
Release `1a8afb3de1fe19db` from `2afd8923d` used the regular desktop
kernel with the short Text checklist. With AC and the workspace attached,
the lid stayed closed for 4.28 and 5.69 seconds. Fresh sensor samples
triggered both display restores without Escape. Home PID 2 repainted
twice, Text stayed open and Wi-Fi kept one DHCP lease with zero losses
or drops. The trackpad delivered 887 reports with no malformed reports
or errors. This verifies short connected idle on AC.

Session `000663f612bbf82e-00` exited cleanly. The first host report
omitted the two display park and restore pairs from its expected totals.
Replay of the same logs verified 328 frames, 333 retired flips, six
invalidations, 17,808 page table writes and a clean display release.
All six archive hashes, the Ubuntu return and recovery `ae7b5048c0683033`
verified. No further boot is queued.

**December 31, two S3 wakes passed on each of two boots.** The operator
confirmed all four wakes on release `cdbf89dcbb60f039` from `5488ed0dc`.
Both boots used the same image and profile, AC power, an open lid,
the direct workspace on port 13 and an empty SD slot.

| Session | Home PID 2 frames | DHCP leases | Clean exit |
| --- | --- | --- | --- |
| `000663f5233119eb-00` | 5 → 10 → 14 | 3 | Yes |
| `000663f583370d4a-00` | 5 → 9 → 13 | 3 | Yes |

Each session has a distinct EFI trace, 17 continuous snapshots and
12 recovery checkpoints. All four wakes recorded power-button status
`0x8100`, lid status zero and zero 10 ms reset waits. The panel CRCs
passed, the same task remounted the workspace and Wi-Fi reconnected
after each wake. Both second wakes [repeated the PCI withdrawals](../air72-sleep.md#same-build-repeat)
for MEI memory decode and bus mastering and SMBus I/O decode
(`0x4040`). All 40 archive hashes, both Ubuntu returns, the installed
release and recovery `ae7b5048c0683033` verified.

**S3 coverage.** Typing, trackpad motion and audible playback after
each firmware wake remain open. The input workers and audio codec
resumed in both trials. Longer sequences in one boot remain untested. Ordinary lid
closure uses connected idle. Battery S3 and lid-triggered S3 wake remain open.

**December 31 retained MEI permission change.** Release
`fb7cc545a8ad6387` from `9611c5836` saved session `000663f4d352634e-00`.
Wake one recorded power 3, reader `0x1263`, zero reset waits and
13 root images. Home PID 2 advanced from 16 to 20 frames and Wi-Fi
reconnected. Port 14 changed from `0x201343` to `0x1343` at the
second park. The operator reported **5–2–5–3**. The second xHCI reset
passed. [PCI planning](../air72-sleep.md#retained-pci-access-refusal)
stopped on Intel MEI at `00:16.0`, index 6. Firmware returned command
6 and the same six BAR words as wake one. Memory decode and bus
mastering were new relative to park. No second receipt or exit was
saved. All 12 hashes, Ubuntu return and recovery `ae7b5048c0683033`
verified.

This signal identified only the first refusal. The subsequent
[withdrawal trial](../air72-sleep.md#repeated-firmware-permission-withdrawal)
checked MEI and SMBus independently with the reader policy and
desktop pins unchanged.

**December 31 second controller reset completed.** On release
`7d0677361c610acd` from `1a758e93f`, session `000663f484686974-00`
recorded a stable first pre-reset sample (power 3, reader `0x1263`)
and zero polling waits. Home PID 2 advanced from five to nine frames
and reconnected. The [reader test](../air72-sleep.md#reader-reset-change-and-pre-reset-samples)
cleared both CSC and PRC on port 14 (`0x220340` to `0x340`). All
retained checks passed with EC status `0x20`.

The operator saw **2–1–4–4** on wake two. Under `pci-detail=3` this
requires successful xHCI reset and a refusal in PCI root planning.
At least one device with a displaced BAR or bridge window had gained
decode or bus mastering since park. The device and bits are unknown.
One return cannot establish what made reset succeed. No second USB
receipt or exit survived. All 12 hashes, Ubuntu return and recovery
`ae7b5048c0683033` verified.

**December 30 reader acknowledgement.** Release `e518e389a5d9ac73`
from `e962c172b` saved session `000663e5d81eac69-00`. The first reset
cleared before polling delays. Home PID 2 advanced from six frames
to ten and Wi-Fi reconnected. On the second park, EC status was
`0x20` and all retained checks passed. The kernel issued the port 14
CSC acknowledgement. CSC was already clear. The verified readback
matched `0x201343`, with PRC still set. The operator reported
**2–1–4–1** under `pci-detail=2`. HCRST remained set through 1000
waits on wake two. No second receipt or exit survived. All 12 hashes,
Ubuntu return and fallback `ae7b5048c0683033` verified.

Initial discovery on this run cleared port 14 PRC before sleep one.
This motivated adding PRC to the guarded acknowledgement.

**December 30 reset still asserted.** Release `2e918f955e2edb63` from
`2cb932896` saved session `000663e09c076877-00`. The first wake read
HCRST clear immediately after the 1 ms quiet period. USB port 13,
Home PID 2 (five to nine frames), input and Wi-Fi recovered. The
second park recorded EC status zero and all retained checks passing.
The operator reported **2–1–4–1**. Under `pci-detail=2` that means
HCRST alone on all 1001 reads, including the last after 1000 successful
10 ms waits. Increasing the wait did not restore the second wake.
The second wake receipt and exit are absent. All 12 hashes, Ubuntu
return and fallback `ae7b5048c0683033` verified.

The empty reader's port 14 showed Compliance mode after wake one in
all three runs with the four-count failure up to that point. This
motivated the [CSC trial](../air72-sleep.md#retained-reader-connection-change).

**December 29 repeated xHCI reset failure.** Release `9fd7ec52df59ffea`
from `8daf1c5bc` saved sessions `000663d1af7d531d-00` and
`000663d1b77a2f2e-00`. Both first wakes reopened port 13, restored
Home PID 2, advanced four frames and reconnected Wi-Fi. Both second
park snapshots report EC status zero and all retained checks passing.
Neither session has a second wake receipt or an exit. All 21 archive
hashes, Ubuntu return and recovery `ae7b5048c0683033` verified.

The operator reported **2–1–4–1 on both runs**. With `pci-detail=1`
this places the second failure after issuing xHCI HCRST and before PCI
root repair. A delay failure, an unexpected command register or reset
still asserted at the last poll all give that code. The logs cannot
distinguish them.

The [xHCI reset wait](../air72-sleep.md#second-wake-controller-reset-wait)
was extended only on a retained firmware return with HCRST alone still
asserted. The updated build records successful waits and separates
command, timing and reset failures.

**December 29 second firmware return.** Release `2ef7d8b64a398faf`
from `0ddad206e`, session `000663cc4b585f6e-00`, advanced past the
repeat entry refusal. The first power-button wake reopened the workspace
on port 13. Home PID 2 advanced from six frames to ten, reconnected
and requested sleep again. All six recovery checkpoints and the second
park snapshot survived. The last lines show EC status `0x20`, retained
checks passing and rearm ready. No second wake receipt or exit survived.

The operator reported **2–1** on cycle two. On that image the code
requires a firmware return, power-button wake status, CPU and vector
checks, and successful ACPI cleanup. The kernel then signals failure
during xHCI reset or PCI root repair and deliberately resets. The repeat
of the light pattern was not reported. The EC reply and exact failing
check are unknown. All 12 archive hashes, Ubuntu return and recovery
`ae7b5048c0683033` verified. Two-cycle resume remains incomplete.

**December 29 repeat entry.** Release `ed149dd3bb0d2223` from
`152351f05` returned twice. Session `000663cbc0e1e023-00` saved startup
only. The keyboard flashed before the power tap, but the pattern was
incomplete. All four archive hashes checked out. Sleep and wake remain
unknown for that attempt.

The retry, session `000663cbe8a3aee3-00`, recorded a power-button wake
and six recovery checkpoints. Home PID 2 advanced from five frames to
nine and reconnected. The second attempt saved its park checkpoint.
EC status was `0x20` at rearm, event setup and the first `before-fields`
check. This last check refused entry before timed sampling. The driver
disarmed the lid, restored the event enables and recovered USB. The
exit snapshot, all 13 hashes, Ubuntu return and recovery verified.
There was no second sleep. The pending event's identity is unknown.

The [retained notification change](../air72-sleep.md#retained-ec-notification-on-the-second-request)
passed host replay with the Air tables, all 256 EC replies, loss of
AC, a power button event, a vanished request, repeated SCI, stale output
and timeout. The receipt tests require a single passive reply and 25
fresh samples. Desktop, power, USB, Wi-Fi and 447 boot tests passed.
Generic Q35 suspended and resumed in one boot. Those Air attempts
lacked a second receipt. The December 31 two-wake run later recorded
the early query and reply `0x40`.

**December 29 wake-source diagnostics.** Repeat the attended revision 47
trial on the December 26 integration baseline (`7a0b472bf`, Apps
`16bacfa4`, UI `7ddcbd3e`, Ports `f50e279e`). The Air event handler
now records the [first failed check](../air72-sleep.md#early-wake-source-diagnostics)
before timed sampling, using the existing reads. Preserve all sleep vetoes
and rollback. If the second attempt stops again, check the USB exit log
for the failing phase and whether the EC notification reached the first
idle check. Require both wake receipts for a two-cycle pass.

The host model passed with an EC notification pending from event setup
and with one arriving at each idle check before sampling. It rejected
entry, issued no EC query and restored the borrowed enables. Air firmware
replay, power, USB, Wi-Fi and all 447 boot image tests passed. The generic
Q35 fixture suspended and resumed in the same boot.

**December 27 physical regression.** Release `f8075f2e626cb672` from
`ad5dc43f0` completed one of two requested S3 cycles in session
`000663973952e49c-00`. Home PID 2 resumed, drew four more frames and
reconnected to Wi-Fi. The second attempt stopped during wake-source
checks before S3 entry. SrvrOS restored the USB workspace, saved
`exit.log` and restarted automatically. All 13 hashes and recovery
`ae7b5048c0683033` verified. Ubuntu returned with no pending one-shot.
The [second attempt](../air72-sleep.md#december-27-merged-regression)
reproduced the December 23 refusal. The specific check is still unknown.

**December 26 integration.** Merged main through `7a0b472bf` into
`device/macbookair7-2/sleep-wake` with Apps `16bacfa4`, UI `7ddcbd3e`
and Ports `f50e279e`. The S3 entry trial keeps the USB workspace as its
only disk and skips automatic SSD startup. Ordinary Home retains USB
discovery and SSD access. After a controller reset the workspace probe
keeps the original cache sync policy and rejects write access during
verification.

Host tests passed for the recorded Air firmware tables and PCI layout,
USB reset and rollback, and two simulated Wi-Fi handoffs with three
leases. The desktop suite and all 447 boot image tests passed. Q35
suspended and resumed in the same boot with the generic S3 fixture.
Both AIRBOOT and direct Limine correctly refused the Air-specific S3
image on Q35 and saved USB reports. Home opened the lid checklist in
Text. The SSD edit and collision checks and the Files USB hotplug
test also passed in QEMU.

**December 23 baseline.** The sleep branch was rebased on main `3f191f990`
(#687) with Apps `6815962d0`, UI `4c05fc09c` and Ports `9ee416270`.
The Air7,1 Wi-Fi profiles share the radio code and use their own battery
and desktop services. Keep the Air7,2 lid handler out of those builds.
Only the Air7,2 S3 Home image reads the trial markers, switches USB to
workspace-only mode for the trial and calls the Air7,2 AML probe.

Revision 40, release `1f82509c2c4c211b` from `054d358cb`, passed connected
S3 in session `000663515f848ad3-00`. The prior session `000663514af7dec1-00`
refused before sleep with the Thunderbolt switch disabled. The retry
retired the saved connection, resumed Home PID 2, reconnected automatically
and got a second DHCP lease. All 12 hashes verified. The operator confirmed
the keyboard, trackpad, Wi-Fi and tone. Home drew 763 more frames and
exited cleanly. The corrected checker accepts an idle packet worker after
both DHCP responses, as observed on the first lease.

Revision 41, release `d3a982ab98957dcd` from `667f5573a`, stopped before
Home in session `00066351c285a0cc-00`. The USB Ethernet adapter added a
fifth device outside the sleep topology. Thunderbolt passed. The workspace
saved the refusal and Ubuntu recovered.

Revision 42, release `da32212ecfa10b1b` from `d52b977dd`, passed menu S3
in session `00066351fce0d950-00`. All 12 hashes verified. The AX88179
remained attached but unconfigured on port 12. Ubuntu recognized it
again. Home PID 2 presented 786 more frames, reconnected to saved Wi-Fi
and exited cleanly. The operator confirmed that unsaved Text content
survived, typing continued and the Settings tone sounded normal.

Revision 43, release `4e7764601c008a36` from `ba233fa64`, resumed in
session `00066352fe03ad29-00`. The 12 verified records show level 112
before and after S3, four F5 and five F6 changes after wake and zero
light errors. LKSB is write-only. Visual brightness is unconfirmed.
Home PID 2 drew 95 new frames, rejoined Wi-Fi and exited cleanly. Ubuntu
recognized Ethernet and Wi-Fi.

Revision 44, release `199fccf851dbcab4` from `d46ac7b22`, passed one
automatic Sleep request, power-button wake and reconnection. In session
`0006635356e144d9-00` all 12 hashes verified. Home drew 80 frames after
wake. The operator exited manually. Automatic exit was waiting on the
original Wi-Fi provider, which the post-wake rescan replaces.

Revision 45, release `5467dd80d51a9c9e` from `94ac2a793`, saved session
`000663548d4dbfaf-00`. All 12 hashes verified. Home resumed and requested
a second sleep. USB, DMA, ACPI and PCI passed the second preparation.
The display driver rejected its own retained power request before S3
entry. The workspace reopened and saved the refusal before restart.

Revision 46, release `a9c5c6ffc80786ec` from `8be686a21`, verified all
11 hashes in session `000663553f76856b-00`. Home PID 2 resumed through
Wi-Fi. On the second dark screen a power tap produced no visible response
and the operator forced shutdown. There is no second wake or exit log.

**December 23 revision 47.** Release `e4ad450a4ea51579`
from `2bf35cad6` saved session `000663558902fdbb-00`. All 13 hashes,
the changed Ubuntu boot ID and recovery `ae7b5048c0683033` verified.
Home PID 2 returned through Wi-Fi and saved the second preparation.
The second wake-source check refused sleep before the timer and wake
vector steps. The [USB rollback](../air72-sleep.md#revision-47-handles-a-rejected-second-sleep)
restored the workspace and saved the exit log. Ubuntu restarted.

The EC reported `0x20` at rearm and at the start of event setup.
That run could not identify the failed source check or establish
whether the notification persisted into the first idle check.

Follow the [device bringup standard](../device-bringup.md) and use the
Air7,2 S3 entry profile with AC and the workspace attached. Reserve
[latency capture](../device-latency.md) for desktop input measurements
after resume. Earlier source IDs below describe the original trials.

### Batch 9 history

Batch 9 starts from `4eaaa7dbf` on `device/macbookair7-2/sleep-wake`
with Apps `0f24b0a`, UI `4c05fc09c` and Ports `d1868d112`. Use the
accepted connected Home session as the baseline. Start with physical
lid evidence, then test reversible display and keyboard blanking,
quiet device operation and session continuity. Distinguish awake
display blanking, software idle and firmware S3 in every result.
Check wake, Wi-Fi, input, audio and workspace integrity across repeated
cycles. Scope includes the SMC owner, Broadwell presentation, desktop
and driver lifecycle, boot tools and return checks. Preserve the Pro8,1
sleep implementation and keep its board-specific firmware gates.
Coordinate independently of USB Wi-Fi #590, login #550 and Pro graphics
#616. No Apps, UI or Ports pin changes planned.

**Two short connected idle cycles verified on the reference Air.**
The attended release built from `1e46eec82` kept the same Home process
and a connected Wi-Fi snapshot through two lid opens. The waits lasted
3.750 and 6.650 seconds. Both restored the panel and keyboard level 16.
The session recorded 1,361 frames, 83 drag frames, a completed test tone,
55 battery samples without rejection and clean media, audio, graphics
and radio handback. The first automatic report flagged event ordering.
Replay verified all six saved hashes and the original logs after allowing
the kernel to re-arm before the queued repaint message. One CPU0 HLT
return can cross the end of the audit (375/374 and 665/665).

On the reference board the one-byte `MSLD` key agreed with ACPI on
open, closed, open, closed, open, with values 0, 1, 0, 1, 0. Ubuntu
offers both s2idle and deep sleep. Its ACPI tables and sleep settings
were left unchanged.

The operator confirmed that the lights, trackpad and sound worked on
both returns. That first image used a 30-second recovery limit.

**Sustained connected idle verified in ordinary Wi-Fi Home.**
On release `2521eee6347b15fd` from `fb5aa74f0` the same Home process
resumed after 8.150 seconds on AC and 64.698 seconds on battery.
Both lid opens restored the panel and keyboard level 96 without Escape.
Wi-Fi remained connected at both wake checks. The desktop saw both
power changes. The battery worker accepted 96 of 97 samples and reported
no fault. The operator confirmed normal operation. A test tone completed,
898 frames were presented, and the workspace, radio, audio and graphics
shut down cleanly. Ubuntu returned with its original radio driver.
The [battery reading](../power-telemetry.md#air72-connected-idle-with-the-lid-closed)
remains near awake power. Do not rely on this for closed-bag use.

The same lid policy runs with or without the optional
`--air-bcm4360-desktop-sleep` checklist in RAM. The shared SMC service checks the key's
type and samples between battery transactions. A stable open arms one
stable close. With audio and namespace I/O quiet, the compositor holds
the desktop in its syscall and the CPU0 scheduler excludes other user
threads. The idle worker and kernel services stay runnable. The display
owner saves its current PWM duty, blanks and verifies it, then restores
the same duty. Keyboard light restoration requires a known F5 baseline.
The compositor retries busy admission while the lid remains closed.
A stable open ends the wait. Lost sensor data or a fresh Escape press
also restores the display and releases clients. Only an open counts
as a successful lid wake. Wake clears drag capture, queued pointer
input and stale modifiers. No fixed timeout ends a healthy closure.

The trial leaves the GPU, radio and USB powered. It neither enters
firmware S3 nor measures deep sleep residency. Keep the Air on a desk.
Default staging omits the guide. See the
[testing guide](../testing.md) for checks and return evidence.

### Firmware suspend inventory

The observed Air tables differ from the Pro8,1 resource profile. This
branch adds an opt-in, awake inventory with `--air72-s3-preflight`.
It reuses the exact Wi-Fi Home image and exits before STA attachment,
SMC startup or desktop launch. No native S3 transition is authorized
by a successful inventory. See the [Air sleep audit](../air72-sleep.md).
The test prints progress and returns automatically after saving the
USB log. Preserve the existing Pro and Q35 gates.

**Awake inventory verified on the reference Air.** Release
`90633a32718113b3` from `89cf688af` saved one session. The five
collected hashes matched. SrvrOS found the expected 64-byte FACS at
`0x8ad06000` in ACPI NVS with both vectors clear, free low page
`0x1000`, and sole kernel root `0x8af32000`. PM1 control, lid status,
lid wake enable and EC query enable all read zero. Ubuntu returned
with the recovery entry intact. Wake sources still need arming.

**Private wake page verified while awake.** Release `19d72ac7eb6ee523`
from `1d45680f9` used a private root at `0x205a000`, read back the
398-byte image and padding at `0x1000` and returned to kernel root
`0x8af32000`. All temporary frames retired, the 64-byte FACS was
unchanged and all five collected hashes matched. Ubuntu and the
recovery entry checked out. Only Q35 exercised the new S3 return stub.

**ACPI entry and rollback verified while awake.** Release
`e65f2ee69276e999` from `3f3c8b770` passed the checks above, read
the open lid and AC supply twice, and temporarily enabled lid GPE
`0x70` while SCI delivery stayed masked. The EC lid-open wake bit
was clear. Both GPE enable banks remained unchanged after rollback.
Firmware left PWRBTN_EN set on mode exit. SrvrOS restored the original
zero halfword and verified the route and FACS. All five hashes and
Ubuntu recovery verified. No sleep request was issued.

Release `7f1c748014319447` passed two awake lid arming and disarming
cycles on the reference Air with no retry. The USB workspace stayed
unmounted with writes revoked. Reopening the same volume, saving the
report and returning to Ubuntu passed. The controller kept running.

Release `328d7a11eadf2ec8` failed to reopen the workspace. The screen
showed both lid checks and a successful xHCI restart, then a bulk OUT
transaction error (slot 1, DCI 4, CC 4). The device was quarantined
with writes revoked. Only the startup snapshot survived.

Release `d9783c31574e21c2` stopped with writes revoked before link
suspend or either lid check. Port 13 showed `PORTSC=0x281203` with
both reset completion flags set. Only the startup snapshot survived.

Release `658dae8cbcfadc4f` passed the awake storage test. Ports 13
and 14 went from `0x281203` and `0x201203` to `0x1203` before device
addressing. The drive entered U3. Both lid checks passed without retry.
The controller restarted, U0 returned, sector zero matched and the same
workspace reopened. The exit log and Ubuntu recovery were verified.

Release `73a37021490bee03` stopped after controller restore and both
awake lid checks. The workspace link returned to U0, but the internal
SD reader on port 14 reported `0x202e0` (connection change, Polling).
No sector comparison or reopen occurred. Only the startup log survived.

Release `d0c7d88b1bdb091a` from `9864df45a` passed the powered
controller test. All six endpoints stopped, CSS and CRS completed and
all four links resumed. Both lid checks passed without retry. Sector
zero matched and the same workspace reopened. All five hashes and
Ubuntu recovery verified. The reader resumed normally. Readdressing
after a disconnect has only been exercised by the host model.

Release `4ac398324bd946e6` stopped with USB writes revoked before
controller halt or timer rehearsal. The Air addressed the workspace
drive (13fe:6700) on USB 2 root port 2. The test required SuperSpeed.
The zero in the failure message came from an unset register offset.
Only the startup log and photo survived. The negotiated USB 2 speed
was not logged. Ubuntu saw the drive at 5000 Mb/s after the restart.

Release `d75295cfa9d70e1e` from `f705f31c9` passed on port 13 at
SuperSpeed with 1024-byte bulk packets. The timer delivered three
ticks after restoration. Both lid cycles passed, all four USB links
resumed, the sector matched and the workspace reopened. All five
hashes and Ubuntu recovery verified. GNVS reported OSYS and PWRS
zero, LIDS one and TCNT four. The old graphics check used a relative PCI offset, so
this result says nothing about the graphics lid field.

This branch includes main `db4e238eb` (#680) with Apps `c831f78`, UI
`4c05fc09c` and Ports `d1868d112`.

Release `fd0f2a44705e72c2` from `c8664b8f7`
verified the direct high-speed workspace on port 2 with 512-byte bulk
packets. All four USB links resumed, the physical sector matched, the
workspace reopened and all five hashes and Ubuntu recovery verified.
The overall run failed before lid arming. ECSS read 5 on entry. The
reported 255 was an unread placeholder. ACPI rollback passed. Neither
the wake vector nor the timer test ran.

The storage-only EC test checks the ECSS initialization performed
by the captured EC `_REG` method before lid arming. Scope is the Air
event code, the isolated image marker, return checker and AML model.
Keep `--air72-s3-state` as the read-only ECSS comparison. Use the
separate `--air72-s3-connect` image to initialize only stable 5 to
zero and verify it. No change to Home, Pro8,1 or companion pins.
The Air remains awake.

Release `4ff146cf4b0d0717` from `20a8915c5` passed the EC startup
and awake wake address test. Both initial reads returned 5. One zero
write completed and ECSS stayed zero through both lid cycles. The
vector at 0x1000 was verified and withdrawn with the full FACS
restored. Three timer ticks arrived, all four USB links resumed and
the high-speed workspace on port 2 reopened. The offline replay used
the two captured GPIO bytes and the inherited ECSS value. Five
saved hashes and Ubuntu recovery verified. No physical S3 request.

The shared SMC worker checks the Air lid sampling deadline before
selecting the transaction. Pro11,2 battery metadata and values retain
their separate stage checks. The isolated USB boot exercises neither
desktop worker. Keep physical Home acceptance separate.

Release `31bca1a1b569dc84` from `c1c7b7acd` passed the awake
controller reset in `session-00066308cd2dd984-00`. SrvrOS stopped six
endpoints, rebuilt all four USB devices and reopened the same high-speed
workspace on port 2. Serial, configuration, geometry, first sector,
timer delivery, the five receipt hashes and Ubuntu recovery verified.
The integrated Q35 guest now carries a previously mounted workspace
across S3. Its evidence is independent of the Air boot.

Release `62c108b99ceeb5ab` from `dfb9a0882` produced a startup
snapshot in `session-00066309850f5b17-00`. All four saved hashes and
Ubuntu recovery verified. The console photo showed close, arm, reopen
and rollback with unchanged status `0x8001`. It showed USB rebuild
stopped on the internal reader (port 14, `0x2002e0`). The USB workspace
on port 2 remained unmounted. There was no exit log or sleep request.

Release `c115a6bd6c12b0ac` from `53a6a8160` recorded startup in
`session-00066309deb87fe8-00`. All four saved hashes and Ubuntu recovery
verified. The console showed all five samples. The EC SCI flag rose
on close. The lid GPE stayed clear through the half-second sample
after reopen. Arming, rollback and the timer check completed. USB
rebuild stopped on port 14 again, with the workspace on port 13
at SuperSpeed. There was no exit log or physical sleep request.

Enlarged photos of both post-reset failures show `0x2002e0` (PRC).
The previous transcription omitted a zero. Release `2cfb4f48a7a7735f` at `c3bb41d99` completed the awake survey
in `session-0006630a22132748-00`. All four USB devices came back
without the reader fallback. The port 13 SuperSpeed workspace matched
its serial, configuration, geometry and first sector, then reopened.
Both snapshots, five receipt hashes, Ubuntu recovery and the offline
firmware replay with the captured GPIO bytes verified.

Across five samples PM1 stayed at `0x8001`. The EC SCI flag rose on
close and stayed high while GPE 0x70 remained clear. The timer and
wake vector checks passed. This is a completed observation with no
fresh lid wake signal. It does not establish physical S3.

Release `a4f383b314e838b7` at `49bcf0368` saved startup only in
`session-0006630a99b37f57-00`. Four saved hashes and Ubuntu recovery
verified. The console photo showed PM1 changing from `0x8001` to
`0x0001`, all 25 paired samples, rollback, vector withdrawal, timer
delivery and 26 PCI entries. The SD reader on port 14 failed the
rebuild with one reset attempt, reset sample `0x12f1` and later
`PORTSC=0x2202e0`. The SuperSpeed workspace on port 13 remained
unmounted. No exit log or sleep request. This is incomplete evidence.

Release `d3e511adf3ee05cc` at `830154801` passed the [awake check](../air72-sleep.md#isolated-wake-sources-while-awake)
in `session-0006630ad1ca240f-00`. Five hashes, both snapshots, disk
identity, workspace reopening, firmware replay and Ubuntu recovery
verified. Port 14 read `0x201203` with zero reset attempts and no
slot. All three required devices returned. The disk stayed on USB 3
port 13. PM1 changed from 0x8001 to 1 with 25 paired samples,
three timer ticks and all 26 PCI command words unchanged. No S3.

Release `f4220e3259697d09` at `50af7bcb7` saved only startup in
`session-0006631409a46f29-00`. Four hashes and Ubuntu recovery
verified. The photo shows three timer ticks, PCIe held=1 checked=3
restored=1 and 26 PCI functions. USB stopped at `reset-reader-status`.
The workspace was on USB 2 port 2 at high speed. That stop covers
the disk link as well as the reader. No live port sample, exit log,
workspace reopening or physical S3 was established.

Release `52ddb18911dd821f` at `9b782789a` passed the awake PCIe and
USB rehearsal in `session-000663147d2bb0ad-00`. Verified five hashes,
both snapshots, three timer ticks, PCIe rollback, all 25 wake samples,
disk identity, workspace reopening, firmware replay and Ubuntu recovery.
Both USB samples showed port 13 at 0x1203 and the unassigned reader at
0x2202e0 for five polls without a reset. The earlier USB 2 failure
remains unexplained. The vector and timer tests ran after ACPI rollback.

Next scope on `86f982578` with unchanged companion pins combines the
awake Air7,2 PCIe, USB, interrupt, ACPI and firmware vector checks
in one interval. Update the opt-in peers profile and verification.
No physical sleep request or change to ordinary Home or Pro8,1.

Release `f1506c64f39803a9` at `cfc79f7a5` saved only startup in
`session-00066314c1002cde-00`. Four hashes, the USB 3 workspace on port
13 and Ubuntu recovery verified. No exit report or last phase is
available. Combined arming, rollback and USB return are unverified.
The captured XHC1._PS0 loops while any SuperSpeed port reports
powered Polling. The offline replay reached its access limit on
0x202e0 and 0x2202e0. This method did not run in that trial.

Next scope on `86f982578` with unchanged companion revisions covers
the Air S3 rehearsal, progress recording across the USB outage,
separation of preparation from the timer stop, and offline firmware
and reader checks. Use the Pro8,1 code as a reference. Keep its
hardware policy and the ordinary desktop unchanged. Verify the
revised path on this Air before relying on it for physical sleep.

Release `fb0dc43809fd6f07` at `893783fdb` recorded both snapshots in
`session-00066316477b5919-00`. All five hashes, the workspace on USB 3
port 13 and Ubuntu recovery verified. Private Darwin selection, the S3,
lid and XHC1 packages and interpreter cleanup passed. Preparation
refused before USB shutdown. The logs cannot separate a physical OSYS
change from alarm admission failure. Ubuntu reported a different alarm
after reboot despite no checkpoint writes. Neither the combined wake
interval nor hardware S3 was reached.

Next scope on `86f982578` with the same companion revisions covers
the Air7,2 peers profile, console checkpoints, preflight and observer
validation. Remove the RTC dependency, retain physical OSYS and PM1
checks, and distinguish refusal reasons before the USB outage.
The Pro and Q35 RTC users and ordinary Home are unchanged.

Release `674f86f2e3f829c5` at `b728e3eb6` completed all nine console
steps in `session-00066316b119fefa-00`. Both snapshots and five hashes
verified. The second lid arm held across 25 samples, timer pause and
live vector checks. All 26 PCI command words matched on return, with
five PCIe checks and three timer ticks. The disk on USB 3 port 13
returned at 0x1203. The empty reader remained unassigned at 0x2202e0.
The original sector matched, the workspace reopened and Ubuntu recovery
verified. No physical sleep request was issued.

Next scope on `86f982578` with unchanged pins covers the Air7,2 kernel
interpreter, private operation regions, firmware transition testing and
return verification in the peers profile. Exercise the pinned Apple
methods with interrupts enabled before USB shutdown. Preserve the
physical event checks and ordinary Home. No live AML writes, flash
changes or hardware S3 request in this rehearsal.

Release `44f6a08a1b1a28ae` at `25937b702` passed the private firmware
transition in `session-00066316e1645def-00`. The native interpreter
reported 120750 us for _PTS, 13 EC accesses, ten port accesses and
28 private stores. _WAK returned two zeros. Physical OSYS, GPIO, NVS
mirrors and graphics CLID matched. All nine awake steps passed, with
USB 3 port 13 reopened, both snapshots, five hashes and recovery verified.
No physical S3 was requested.

Release `4fd47057e8b4f2c6` at `5e826dac0` passed the controller
rehearsal in `session-0006631715aa5e36-00`. GN46 was held through
a 100048 us delay. ECSS read 3 on both sides of vector publication,
then zero without retry. Both pads, wake sources, timer, PCI commands
and USB 3 workspace on port 13 recovered. Both logs, five hashes and
the recovery image verified. This was an awake test.

Release `a6e9f79c9109f90a` at `a5f8d4625` passed the awake return
in `session-00066317a46b3c4f-00`. The copied 64-bit branch reported
the expected root 0x205a000. All 26 PCI functions and 11 bridge windows
matched. ECSS cleared without retry, both pads recovered and the disk
sector matched on port 13. Both logs, five hashes and recovery verified.

Release `54f9b68982bf6f8d` at `152a26ae0` saved the startup snapshot
in `session-00066317e03563ec-00`. The reset register and readiness
light passed validation. The operator saw a black screen with a blinking
keyboard. All four hashes, the installed payload and recovery verified.
There is no exit snapshot. Neither the sleep transition nor a CPU
return is established by that evidence.

**Physical S3 CPU return observed.** Release `cceb17adcd709dbf` at
`4d4c1afac` saved the revision 2 readiness record in
`session-0006632713bc87d7-00`. The operator reported darkness until
a power tap, three short keyboard flashes and the long end marker.
That code requires the private and kernel roots, PAT, FACS withdrawal,
fresh WAK_STS and power button status with the lid bit clear. Startup
hashes (four), installed image and recovery verified. The Air failed
to restart automatically. The operator restarted it manually after
about a minute. Device recovery and Home resume remain unverified.

**Wake context retirement and automatic restart observed.** Release
`47d74868324441e9` at `65144eab3` saved revision 3 startup in
`session-000663275ccfdafb-00`. All four hashes, installed image and
recovery verified. The operator reported two short flashes followed by
the long light and automatic restart. Button wake, FACS withdrawal,
TSS selector and page retirement passed. Controller cleanup stopped
before the runtime events and PCI comparison. The signal does not
identify which controller check failed.

**Wake controller cleanup observed.** Release `a6e179a72ef79abb`
at `1b4d70eb4` saved revision 4 startup in
`session-00066327b778917d-00`. The four hashes, installed payload and
recovery verified. The operator reported 3 then 3 and automatic restart.
The PM1 control, embedded controller and GPIO checks passed. The
runtime enable check stopped before acknowledgement and PCI comparison.
The signal cannot distinguish a lost fixed enable from GPE state or
a pending event.

**Early wake event handoff observed twice.** Release
`33a6f21e8d9aaca3` at `100cb94aa` saved revision 5 startup in
`session-000663280124770e-00` and `session-0006632804c779ab-00`.
The one-session collector flagged the second startup. Both receipts,
five hashes, installed image and recovery verified separately. The
operator reported 4 then 4 twice and automatic restart. Event cleanup
passed. PCI layout or access failed. This result does not identify the
device, and neither boot resumed Home.

**Integrated USB identity and D0 verified after wake.** Revision 6
`7204fd96e164f0e3` at `f8c7c88a4` saved startup in
`session-0006632866c4c18e-00`. All four hashes, installed image and
recovery verified. The operator observed 2 then 2 and automatic
restart. The PCI command check stopped before BAR or controller
access. The signal does not identify which bit caused the refusal.

**USB command accepted, register address unresolved.** Revision 7
`bfb2947f3cd07439` at `04fdce9cc` saved startup in
`session-00066329dfb58821-00`. All four hashes, installed image and
recovery verified. The operator observed 2 then 1. The saved address
was unavailable under the original rules or assignment failed.
The signal does not establish whether bus mastering was withdrawn.
The operator was holding the power button when the machine restarted
before its usual timeout. Automatic reset remains unconfirmed.

**Active PCI endpoint drift observed.** Revision 8
`d419114d89fbf6ec` at `0e91be69c` saved startup in
`session-0006632a2c7ab1c3-00`. The two adjacent Ubuntu boot IDs for
launch and collection matched the journal on replay after another
Ubuntu boot. All four hashes, installed image and recovery verified.
The operator observed 2 then 2 and automatic restart. This establishes
a change on a memory-enabled root endpoint. It cannot identify that
device or establish an overlap with the USB window.

**USB PCI window verified after S3.** Revision 9 at `ea4577666`,
release `bb24c5d99d8b35ee`, saved `session-0006632a9b399875-00`.
All four hashes, installed image and recovery verified. The operator
observed 3 then 3 and automatic restart. The saved USB address, memory decode, master
disable and root checks passed. The layout gate refused the owner
or capability check. This does not establish a halted controller.

**USB halt and capabilities verified after S3.** Revision 10
`7f031f5c30ea1d4a` at `186f06454` saved `session-0006632b811ec8de-00`.
All four hashes, USB baseline, installed image and recovery verified.
The operator observed 4 then 3 and automatic restart. The controller
matched and was halted with bus mastering off. The subsequent root
PCI comparison failed. No USB transfers were attempted after wake.

Next scope on `86f982578` with unchanged pins covers the Air xHCI
legacy handoff, halted controller reset, cleared DMA registers and
a root-only PCI resource comparison. Include host fixtures, signal
decoder and observer. Keep DMA disabled, USB unmounted and interrupts
paused after wake. The Air6,1
Home update on `ed685b4dd` overlaps boot tooling and deskd. Keep this
hardware comparison on the existing base pending integration.

**Wake preparation refused before S3.** Release `b234547a8ea09a19`
at `891eca5a9` saved startup session `session-0006632c0430c041-00`.
Four hashes, the installed release and recovery verified. The legacy
capability at `0x8460` reported ID `0x0801` with OS ownership and
SMI enables clear. The operator photo shows the second wake check
stopping after 14 of 25 samples. The source and peer settings were
restored. During rollback the workspace on port 13 reported `0x1203`
while the unassigned reader timed out after 251 polls with no reset
attempts. No exit log was saved. This run did not test a wake reset.

Next scope on `86f982578` with unchanged pins covers Air wake check
diagnostics and bounded USB reader settling during rollback, with host
fault tests and receipt verification. Keep the revision 11 signal map
and the full set of entry and disk checks. Recheck the same controller
reset after physical wake. Shared USB work in #590 and camera work in
#574 remain separate. No change to ordinary Home or its dependencies.

**First verified physical xHCI reset after wake.** Revision 11
`c64a7d96d62245c5` at `1d07a7e16` produced three startup receipts
on USB 3 port 13. The original collection covered one. A separate
read-only collection verified all six hashes and the other two starts
against the same release and marker. No exit snapshots. The operator
reported 4 then 4 and automatic restart for the series. This confirms
one halted controller reset with DMA disabled and cleared bindings.
Both endpoint BARs and bridge resources differed. The three individual
outcomes are unknown. No USB transfer or Home resume was attempted.

Next scope on `86f982578` with unchanged pins covers the Air root PCI
resource restore after xHCI reset, SMC signal repetition, host fixtures
and return checks. Restore saved resources only on disabled functions.
Never touch the SSD, enable downstream traffic or cross a changed bus
route. Keep the Air6,1 integration separate pending the hardware check.
The Pro11,2 PCI survey in #681 and USB work in #590 remain independent.

**Root bus recovery refused before any peer writes.** Revision 12
`19fcd7fdff752013` at `f9675e2ca` saved two distinct startup receipts
on port 13, `session-0006632cf8bfb8ce-00` and
`session-0006632cfcaf066f-00`. Both verified against the installed
image and recovery. Neither had an exit snapshot. The operator consistently
observed 2 then 3. The xHCI reset passed. The bus check refused a
saved or live route or an associated bridge window before root repair.
The signal does not identify the port or distinguish these conditions.

Next scope on `86f982578` with the same pins covers the Air root bus
planner, a pre-sleep route receipt, host fault injection and signal
decoder. Separate the latency byte from the routing fields and separate
bus restoration from window restoration. Keep PCI commands unchanged,
require nonoverlapping targets, and leave active routes, downstream
devices and ordinary Home untouched. Main remains at `ed685b4dd`.
The separate PCI survey in #681 and USB work in #590 do not change
this hardware checkpoint.

**Bus validation passed with both resource classes outstanding.**
Revision 13 b09eb8be56543f69 from 73b34fe79 recorded
session-0006632e63eba59b-00 on port 13. Verified all four hashes, the
installed image, recovery and startup with no exit snapshot. The five
ports had command 7 and ranges 1, 2, 3, 5 through 155 and 4. The operator
reported 3 then 3 and automatic restart. USB reset, bus planning and
readback of any attempted repairs passed. Both endpoint BAR and bridge
window differences remained. No evidence identifies the live commands
or the specific functions involved.

Next scope on the same matched pins covers revoking decode and mastering
on eligible changed root resources, validating relocated BARs, testing
interrupted command writes and reporting remaining layout failures.
Keep the SSD itself, downstream configuration, Home and sibling machine
paths untouched. The shared integration point remains ed685b4dd with
the Air6,1 integration pending. PRs #681 and #590 remain independent.

**Endpoint comparison passed with a bridge window outstanding.**
Revision 14 85fdf5319bdaf973 from 9748a7d71 recorded
session-0006632eda97ebac-00 on port 13. All four hashes, the installed
payload, recovery and the five route receipts verified. No exit snapshot.
The operator saw 3 then 2 with automatic restart. USB reset and the
endpoint resource comparison passed. At least one root bridge failed
layout validation. The code does not locate the port or field.

Next scope covers the upper address registers, Intel prefetch restore
sequence and readback on disabled root bridges. Bind the startup receipt
to the parked window snapshot and test failures at each write. Keep the
existing peer hold, no downstream access on wake and no DMA restart.
The matched pins, integration point ed685b4dd and separate scope of
PRs #681 and #590 are unchanged.

**Two preparation refusals before S3.** Revision 15 f9386e73425a0025
from 5b5cff8a5 produced session-0006632f25b04a20-00 and
session-0006632f27000b09-00 on port 13. Verified all seven hashes,
the installed image, recovery and both startup and exit snapshots.
Both passed USB ownership, stopped before the first bridge receipt with
signal=0 and kept USB online. The rapid automatic returns give no wake
result. The exact failed register is unknown.

Next scope covers validation of disabled 64-bit bridge windows, stable
identity and field-specific preparation diagnostics. Keep all other
device and activity gates. No change to the matched pins, integration
point ed685b4dd or the scope of PRs #681 and #590.

**Root PCI restoration verified twice on the Air.** Release
046b362b1d0b9804 from 82890c0d4 saved three valid starts with the
disabled prefetch encoding on functions 0, 2 and 5. All seven hashes,
installation and recovery verified. The operator observed 4 then 4
after Ubuntu (session-0006632f75afa3f0-00) and cold startup
(session-0006632f7d417079-00). Both reached physical return, USB reset,
and endpoint and bridge repair with complete root resource readback.

Manual GRUB reselection between them (session-0006632f799ed49d-00)
refused before sleep. The switch on bus 5 had command zero. Buses
6 and 7 returned inaccessible commands. The peer hold stopped on
Thunderbolt without attempting any writes. USB recovered with a sector
match and the workspace reopened. Do not count this as a failed wake.

Next scope covers a parked CPU0 timer delivery check with no console,
device callbacks or USB transfers and a bounded read-only Thunderbolt
check before parking USB. Test the same isolated interrupt path on Q35.
Keep the normal scheduler parked to reset on the Air. Shared scope is
clock, interrupt gates and the S3 fixture. No pin change or ordinary
Home change. Main ed685b4dd, #681 and #590 remain independent.

**Isolated timer delivery verified on the Air.** Release
94b96c95c7413ebb from 448edbf21 saved session-000663300b5aac8b-00.
All four hashes, startup, installed payload and recovery verified.
Thunderbolt was ready on the first sample. The reported 4 then 4
requires the PCI comparison, three timer deliveries with CPU0 parked
and the original interrupt table restored. No repeated pair or reset
method was reported. The disk stayed offline through wake.

Next scope covers the Air-only xHCI command path after timer recovery.
Check DMA translation and protection, bind fresh rings with no active
slots, request one No Op, halt and clear mastering. Keep storage,
device callbacks and display offline until reset. Shared scope is
the xHCI driver, S3 fixture and receipts. No pin or Home changes.
Main ed685b4dd, #681 and #590 remain independent.

**First isolated USB command verified after S3.** Release
a0bfe5cfc40bc332 from d0fdff2f2 saved session-000663307ba609f5-00.
Four hashes, startup, installation and recovery verified. Thunderbolt
was ready at the first check and the USB reservation passed. The
reported 4 then 4 confirms command completion on fresh rings, halt,
withdrawal of mastering and final checks. Neither a repeat nor the
reset method was reported. No media transfer was attempted on wake.

Next scope covers a private read on the same physical workspace
port after reset. Match descriptors, serial, geometry and sector zero.
Keep the old transport offline and writes revoked. No publication to
Home. Shared scope is xHCI, USB storage, the S3 fixture and reports.
No pin changes. Main 86cca508e adds the independent Air6,2 input
include. PRs #681 and #590 remain separate.

**First physical workspace sector matched after S3.** Release
0f10c679f85843ab from cd478dfbc saved session-00066330d27e1ded-00.
All four hashes, the installed payload, port 13 at SuperSpeed and
recovery verified. The operator's 4–4 confirms private enumeration,
matching identity, geometry and sector zero, controller halt and DMA
withdrawal. No repeat or reset method was reported. The startup log
does not cover wake. No partition or filesystem was opened on wake.

Next scope covers temporary read-only exFAT admission of the parked
workspace, fresh UUID and marker reads, unmount and transport retirement.
Keep CPU0 parked and the screen dark. Test the same check before normal
reopen on disposable Q35 media. Shared scope includes the scheduler I/O
gate, xHCI, storage, workspace, exFAT and return checks. No ordinary
Home or pin changes. Main 86cca508e, #681 and #590 remain independent.

**Read-only workspace recovery verified after S3.** Release
9b6aa5bb850ba6d6 from 3e9a3f174 saved session-000663317c3f5c91-00.
The port 13 startup, installed image, recovery and all four hashes
verified. The operator reported 4–4 and automatic return to Ubuntu.
This confirms a fresh read-only exFAT mount, marker comparison,
unmount, transport retirement and USB halt. No post-wake disk write
was enabled. Only one copy of the signal was reported.

### Batch 9 kernel continuation and display parking

Revisions 17 through 20 all signaled 4–4 on success. The checks covered
the isolated timer, a command on new USB rings, sector zero and a
read-only mount respectively. Skip the standalone revision 21 boot.

[Revision 22](../air72-sleep.md#revision-22-kernel-continuation) returns
through the kernel stack after physical wake. It keeps the new xHCI
generation, restores ordinary timer delivery, queues keyboard and
trackpad input and wakes the same task to reopen the workspace. The
dedicated session still ends after saving its report. Its physical
return remains unverified. The Q35 guest delivered a keypress and
release, resumed the same workspace task and saved the report with
one kernel start. The guest used a keyboard added after wake.

Home continues to use connected idle. The Air7,2 presenter now withdraws
both private mappings while blanked and restores the saved front on a
validated original pipe. Host tests exercised three cycles, a changed
reader, table drift, an invalidation failure, an uncertain flip and a
backlight retry. The December 31 desktop lid check verified two
physical park and restore pairs.

Shared scope includes x86 S3, xHCI, the Broadwell presenter, workspace
logging and the Q35 fixture. Reviewed against main 86cca508e with the
same companion pins. Air6,1, Air6,2 and Pro11,2 work remains separate.
No post-S3 Home desktop, lid wake or downstream PCI recovery is claimed.

### Attended Home resume on Air7,2

[Revision 23](../air72-sleep.md#revision-23-first-home-transition)
moves the single power-button transition into the first running Home
session. The compositor keeps its process and private front. The driver
recovers the original pipe and verifies CRCs before the front becomes
visible again. BCM4360 waits at the initial survey rendezvous through
sleep. HDA and SMC start after wake. Normal lid closure remains connected
idle. A busy network or playback session, external USB and repeated
sleep are outside this transition.

Shared changes touch kernel scheduling, x86 S3, SMC, Broadwell and the
BCM4360 controller. The extra panel register access requires the private
Air7,2 S3 marker. Host tests cover cleared translations and fences,
changed PCI assignments, a parked radio and interrupted recovery. Q35
verified guest suspend, HID and remount. Physical Home resume remains
unverified. The last Air result is revision 20.

The first revision 23 boot returned before S3 because a repeated
console mute released the presenter. [Revision 24](../air72-sleep.md#revision-24-preserves-the-home-display-lease)
kept Home's display lease through the workspace handoff. Two physical
boots saved power-button wake receipts with the workspace restored.
Neither reached normal dispatch. [Revision 25](../air72-sleep.md#revision-25-restores-the-interrupt-route-and-records-the-cpu-handoff)
uses the Pro8,1 masked SCI restore helper, checks normal timer delivery
before and after USB recovery and records the first check on disk.
Scope covers the Air wake path, shared Q35 CPU recovery fixture and
report verifier. No companion pin changes.

Revision 25 found GSI 9 masked and idle after S3 with a high word of
`0x96dd0000`. A legacy destination check refused that discarded word
before CPU restoration. [Revision 26](../air72-sleep.md#revision-26-replaces-the-masked-sci-entry)
checks stability and replaces the route with the original masked pair.
The shared masked restore helper also serves Air7,1 and Pro8,1. It no
longer echoes the stale low word. Both the exact register replay and
Q35 S3 passed. Revision 26 restored the masked route on the physical
Air and delivered two normal timer ticks. The USB wake receipt passed.
The screen remained dark and there was no exit log.

[Revision 27](../air72-sleep.md#revision-27-brings-the-panel-back-before-starting-input)
reopens the disk in the original foreground and records the remount,
PCI, panel and input results separately. It restores the display before
starting input and the radio survey. Shared work covers xHCI attachment
with a pinned workspace, the log writer and Q35 fixture. Companion pins
are unchanged. Physical return to Home, Wi-Fi and audio remains open.

### S3 panel timing on the reference Air

Revision 27 (`2dcc754ef`, release `a588fdc06c371b17`, session
`0006633e3a78d148-00`) recovered the original task, workspace generation
2 and PCI devices. All nine archived hashes matched. PID 2 remained
parked. The panel stopped at step 6 with SOUTH_CHICKEN2 at `0x04`
and no verified frames. The exit snapshot survived. Input, Wi-Fi and
audio recovery were never reached.

Revision 28 targets the Air7,2 S3 panel adapter and shared Broadwell
PWM helper, their tests and the power log verifier. Preserve the captured
PWM clock selection through S3 and verify the existing desktop, then
exercise input, Wi-Fi and audio. Companion pins stay unchanged.
Revision 28 (`69cec0139`, release `f183c9b7423c6dfb`) saved
`0006633ea20184c6-00` with all nine hashes verified. The power button
woke the Air. Five PWM stores restored `0x04` to `0x24` and the driver
verified the framebuffer mappings. DDI A read `0x81` at step 8. The
source rejected that reset word before training. The screen stayed dark
and the trial rebooted automatically.

Revision 29 targets the Air S3 handoff, Broadwell eDP source, display
fixtures and power log verifier. Restore the captured DDI lane settings
at the first training pattern under the same display owner. Companion
pins stay unchanged. Physical return to Home remains open.

### S3 notification during the wake-source check

Revision 29 (`1102ee18e`, release `f8c44f3908d61a70`) saved
`0006633eff1b02fb-00` with all five hashes verified. Sample 15 saw
SCI_EVT alone (`0x20`). The EC event code is unknown. The Air restored
the enables and EWLO, rebuilt USB, matched the disk and rebooted
before the operator pressed power. There was no sleep or wake receipt.
The DDI change still needs a hardware result.

Revision 30 targets the Air event owner and host evidence checks. Use
the existing EC transport only during the desktop trial's isolated
observation window. Handle a bounded notification before requesting
sleep. The display, device and companion pins remain unchanged.

Release `0f02f269fe80f5ac` from `36dc246a7` saved session
`0006633f75f38c5d-00`. All ten archive hashes, Ubuntu return and
recovery verified. The EC window completed without interruption.
The original task reopened the workspace at generation 2. Both frame
CRCs matched, Home PID 2 retained the front buffer and the operator
saw the desktop. Keyboard and trackpad reattached. The radio check
stopped before the compositor could run again. Audio, a new desktop
frame and network service remain unverified after S3.

Revision 31 (`7ac929937`, release `f0757b22e0247b62`) saved session
`00066340360f87f1-00`. All ten archive hashes, the installed payload
and recovery verified. Both panel CRCs matched `0xcddceb97`. The
keyboard and trackpad reattached. At PCI offset `0x80`, the BCM4360
returned `0x18003000` instead of `0x18001000`. The driver refused the
change before writing selectors or starting DMA. The host reproduced
the refusal and passed the same transition through saved-profile
startup with the revision 32 change.

Revision 32 (`e75b8ceaf`, release `fadc53735e0b656c`) saved two sessions.
All 16 archive hashes verified. Both restored the display and input.
The operator restarted `00066340e8c0f12f-00` because Home was slow or
unresponsive. The last checkpoint was input attachment. Session
`00066340f1933a79-00` restored the primary selector and WIN2, validated
520 mappings and presented 448 new frames under the original Home PID 2.
It exited cleanly but did not pass the device checks. The BCM4360 driver
refused a change at PCI offset `0xb4`, and the CS4208 returned subsystem
`0x10134208`. Revision 33 addressed both checks.

Revision 33 (`76b23f09f`, release `4d8818faaaf27f1b`) saved session
`00066341ed94e29d-00`. Nine archive hashes and recovery verified.
Home PID 2 retained its front buffer and input reattached. The operator
estimated 10–15 fps, saw Wi-Fi link and then a freeze. The last durable
snapshot ends before radio and audio startup. There is no exit log.
The same arithmetic loop took 47 µs before sleep and 1,009 µs on wake.
The memory loop took 3 µs and 142 µs. The fresh CPU cache sample changed
from `0xc06` to `0xc00` in IA32_MTRR_DEF_TYPE.

Revision 34 (`f1bf7de14`, release `c4aaa2af7082ca64`) saved session
`000663424d5dcce9-00`. All 12 hashes and the recovery image verified.
The Air restored five variable and six fixed MTRRs and the default
write-back type. Arithmetic took 48 µs before and 71 µs after sleep.
Memory took 3 µs and 6 µs. Home PID 2 presented 960 more frames and
exited cleanly. The radio reached the connected worker loop after DHCP.
The codec came back ready with zero errors. No test tone was requested.

All 1,765 trackpad reports decoded without error. The oldest queued
event averaged 8.88 ms and peaked at 81.64 ms. Contact dispatch gaps
averaged 10.44 ms and peaked at 50.01 ms. Neither measure establishes
physical pointer latency. Ubuntu and SrvrOS agree on the direct port 5
Apple 05ac:0291 rev 0171 top case. The USB configuration matches the
0291 fixture. Air7,2 previously omitted the bounded Type 3 service even
on a fresh boot. Revision 35 enables it in offline and Wi-Fi Home,
including the S3 trial.

Revision 35 (`09ccbdce7`, release `58c9cdff4c957680`) saved session
`000663430605b810-00`. All 12 hashes and recovery verified. Home PID 2
presented another 1,482 frames with no display faults. The link checkpoint
confirmed Wi-Fi after DHCP. One test tone completed without error.
The operator reported success. Scrolling and a 510-movement drag were
recorded. Six of 508 adjacent drag intervals exceeded 25 ms. Tracking
movement across polls while the button was down caught one more long
gap. The longest took 99.07 ms
with 96.44 ms after submission.

All 3,506 reports decoded cleanly. The bounded service rearmed all 2,928
transfers it processed, including 2,311 in display waits. Contact dispatch
gaps averaged 8.03 ms. Mean age of the newest queued event fell from
5.18 to 3.27 ms. Mean age of the oldest rose from 8.88 to 10.13 ms.
The two sessions had different workloads. This accepts functional input
after wake without establishing a whole-session frame or latency bound.

Revision 36 retains the idle audio service across S3. The Air7,2
controller must be in polling mode with DMA disabled at PCI capture.
The worker stays paused through controller reset and muted route discovery.
Release `577e63fd7a461765` at `9a9673a51` saved session
`00066343f584cc90-00`. All 12 hashes and recovery verified. The Air
parked the audio worker, restored it and completed two tests with
zero errors. Home PID 2 presented 895 more frames and exited cleanly.
Wi-Fi reached the connected worker loop. All 2,227 trackpad reports
decoded cleanly. The 31 adjacent drag intervals peaked at 19.09 ms.
The operator reported that everything worked nicely.

Revision 37 starts the Air7,2 SMC worker before S3. Hold it between
complete samples and rediscover the sensor keys on wake. Require a
new battery cache epoch, a later generation, AC, a fan sample, matching
keyboard light metadata and two consistent open lid readings before
Home runs again. Release `ba52c34134b35868` at `968358a2c` saved session
`00066344aed33cb9-00`. All 12 hashes and recovery verified. The battery
epoch advanced from 1 to 2 and generation from 2 to 3. The Air recorded
36 AC samples without error. Home PID 2 presented 966 more frames with
no display fault, completed one test tone and exited cleanly. Wi-Fi
connected and all 2,499 trackpad reports decoded cleanly.

The operator reported that the hotkeys failed. The keyboard delivered
56 reports without errors, but Home recorded zero panel or keyboard
brightness presses. The USB counts alone cannot identify the keys.
Revision 38 starts desktop services before launching Home so it sees
the light profile when it selects its hotkeys.

Revision 38 release `07d50e64d916359c` at `6753c59a8` saved session
`000663450d0f8389-00`. All 12 hashes and recovery verified. The operator
confirmed success. Home accepted 15 panel, 17 keyboard light and 11
volume requests after wake. The SMC established the off baseline,
raised the keyboard light ten times, lowered it six times and switched
it off at exit without error. Home PID 2 presented 766 more frames.
All 1,849 trackpad reports decoded cleanly, Wi-Fi connected, one test
tone completed and Home exited cleanly.

Revision 39 tests one S3 cycle with active built-in input. The scope
is the Air7,2 startup path, the xHCI poll worker and its two internal
HID endpoints, with return checks for both device lifetimes. The USB
controller still uses the existing reset and read-only disk checks.
Release `2b01d878806cec32` at `e7832a33d` saved session
`000663504484ea9a-00`. All 12 hashes and recovery verified. The operator
reported success. The keyboard and trackpad delivered 2 and 297 reports
before sleep. Both endpoints stopped. After wake the fresh slot delivered
66 and 1,549 reports without error. Home PID 2 drew 654 additional frames
with no display fault. All three hotkey groups worked. Wi-Fi connected,
one test tone completed and Home exited cleanly.

Revision 40 moves the Air7,2 S3 request from the initial survey to a
completed BCM4360 disconnect. It depends on automatic saved-network join,
normal worker and PCI retirement, profile reload from the verified
workspace and fresh DHCP. The controller and foreground synchronize
between leases. The radio stays blocked until Home services recover.
A failed fence must prevent sleep. The physical check is pending.

## December 26 physical Text saves

**Both Text saves and connected Home passed.** Release `ea9f5b963a1b246e`
used `device/macbookair7-2/ssd-write` at `7ae087aaa` (main through
`11206fad6`) plus the trial changes in `tested.patch` (SHA-256
`50c2f558b6b832e8e25f034496400fdeef83192d25f3a68edad9ccf2cf10bbb8`).
The pins were Apps `4ffe2abfd`, UI `7ddcbd3e` and Ports `f50e279e`.

In the [automated Text trial](../testing.md#air72-text-save-trial),
Files opened a private 35-byte document on the Samsung SM0256G's Ubuntu
ext4 partition at `/internal`. Text appended `edited` and a newline,
saved with Ctrl-S and exited. Files reopened the 42-byte result in
a second Text process, which appended `again` and a newline and saved.
Both reads and both writes succeeded. All three clients exited cleanly.

Ubuntu verified the exact 48 bytes, the original directory and file
inodes, one link, owner and group `1000:1000`, mode `0600` and no other
directory entries. The guest file ID stayed stable across both processes.
SrvrOS verified all 44 page writes, issued 60 flushes and stopped the SSD
port with zero read errors. Ubuntu reported zero ext4 errors. The Air
joined Wi-Fi, acquired a DHCP lease and retired the connection cleanly.

The EFI trace and USB session `session-000663946ad89de8-00` matched.
Ubuntu returned with no pending one-shot and recovery `ae7b5048c0683033`
intact. Evidence is under `evidence/ssd-air72/20261226/text/` in the
Ubuntu workspace. The disposable Q35 collision case refused an extra
file with zero writes and flushes. Ordinary Home still mounts the SSD
read-only. Power-loss recovery remains untested on this SSD.

## December 26 physical permission trial

**SSD and Files passed.** Release `a15d1fb6b0e4021f` used `34f5b08de`
plus the working tree patch recorded in `tested.patch` (SHA-256
`01fd96e434cf7c11f1619c4c139448f375b62d54ac3bedc45f809b2614a650a6`).
The companion pins match the SSD integration below. The newer main
at `a7c42cb01` was outside this trial.

The [two-file trial](../testing.md#air72-files-write-trial) ran on the
Samsung SM0256G with Ubuntu ext4 mounted at `/internal`. Files duplicated
the private document, renamed the copy without changing its inode and
opened all 36 bytes in Text. The command-line tests used mask `0077`.

| Operation | Result after reboot | UID and GID | Mode |
| --- | --- | --- | --- |
| Duplicate and Rename | `verified.txt` | `0:0` | `0600` |
| Ordinary copy of a `0751` file | `masked.txt` | `0:0` | `0700` |
| Explicit `cp -p` | `preserved.txt` | `1000:1000` | `0751` |
| Overwrite of a preserved private copy | `replaced.txt` | `1000:1000` | `0600` |

SrvrOS verified the contents of all six files and the overwrite kept
the destination inode while changing its length from 36 to 32 bytes.
Ubuntu confirmed six distinct inodes, unchanged inputs and no temporary
copy. The ordinary Ubuntu account read the four user-owned files and
was denied access to both private root-owned files. All 235 page writes
verified, with 328 flushes, zero SSD read errors, a clean port stop and
zero ext4 errors reported by Ubuntu.

**Combined check incomplete.** Home exited while the BCM4360 scan was
incomplete. The worker retired at `phase=receive retired=1 ready=0`
without joining a network or obtaining a DHCP lease. The EFI trace and
USB session `session-00066392082c0e65-00` matched. Recovery
`ae7b5048c0683033` remained installed with no pending one-shot boot.
The original combined receipt and independent storage check are under
`evidence/ssd-air72/20261226/permissions/` in the Ubuntu workspace.

## December 26 copy permissions

The follow-up on `device/macbookair7-2/ssd-write` covers the kernel’s
guarded copy operation, `cp` and QEMU regression fixtures in SrvrOS.
It uses the existing process credentials, creation mask and filesystem
metadata operations with the same companion pins. The [copy rules](../disk-installation.md#macbookair72-ubuntu-write-access)
leave the SSD mount policy unchanged. The earlier merged Files trial
below predates this change.

In QEMU, Files created a separate root-owned `0600` inode from a
`1001:1002` source with mode `0600`. The original retained its identity
and access bits. Explicit ownership and permission preservation, rename,
recursive copying and overwrite passed offline ext4 checks. The two-user
test verified masked copies and refused ownership changes across reboot.
Moving a private file between two writable ext2 USB images also preserved
mode `0600`. Evidence is in `evidence/ssd-air72/20261226/unix-copy/`
in the Ubuntu workspace.

## December 26 SSD integration

On `device/macbookair7-2/ssd-write`, merge `1af8b5b8d` combines
`18482e39b` with main `9dfd36033`. The matched pins are Ports
`a319b1007`, Apps `4ffe2abfd` and UI `7ddcbd3e6`.

The merged build passed 25 Air7,2 SSD QEMU cases, including read-only
access, opt-in writes, Files, unattended reboot and refusal paths. Both
AHCI persistence modes, nine installed ext4 and three legacy exFAT
checks passed. Host coverage included storage, leases, ext2/3/4,
desktop, display and 447 hardware-boot tests. The Broadwell DisplayPort
model passed on the host and in QEMU.

The primary VirtIO display test timed out twice when an entry message
interrupted the background launch receipt. Test-only commit `5c45cfcf8`
recognizes a complete intervening deskd record with the same PID. Both
saved traces replayed correctly. The primary, mirrored and extended
display checks passed. Logs and the original failures are under
`evidence/ssd-air72/20261226/integration/` in the Ubuntu workspace.

## December 26 Files write trial

**Merged physical regression passed.** Release `702a267ca2bf805f` used
clean commit `34f5b08de` with the integration pins above. Home audited
472,182 inodes in 1,862 groups and mounted Ubuntu ext4 read-write at
`/internal`. Files duplicated `source.txt`, renamed the copy to
`verified.txt` and opened it in Text. Text read all 36 bytes. Both
clients and the desktop exited cleanly. The Samsung SM0256G reported
SMART OK. All 39 page writes matched on readback, with 55 flushes,
346,140 reads, zero read errors and a clean controller stop.

Ubuntu verified two distinct files with the expected bytes, unchanged
source and directory inodes, no temporary copy and zero ext4 errors.
The duplicate was owned by root with mode `0644`. The source retained
the Ubuntu user's ownership and mode `0600`. The test establishes content
persistence. It does not establish permission preservation or a save
from Text. Ordinary Home still defaults to read-only SSD access.

The BCM4360 connected, acquired a DHCP lease and shut down cleanly
with `phase=home-complete retired=1 ready=1`. The EFI trace and USB
session `session-000663903ca511ff-00` matched the run. Ubuntu returned
with recovery `ae7b5048c0683033` intact and no pending boot. The
combined and independent storage receipts are in the Ubuntu workspace
under `evidence/ssd-air72/20261226/files-merged/`.

### Before the merge

**Files and SSD passed on retry.** Release `bceeac1c41e2ccc1` used the
uncommitted SSD write branch at `d9b8b9907` and the companion pins below.
The [Files trial](../testing.md#air72-files-write-trial) waited for the
parent menu to disable the next action before accepting each dialog.
The six inputs used menu revisions 2, 3, 4, 6, 7 and 9. After auditing
469,294 inodes across 1,862 groups, Home mounted the Samsung SM0256G's
Ubuntu partition at `/internal` read-write. Files duplicated `source.txt`,
renamed the copy to `verified.txt` and opened it in Text. Text read all
36 bytes. Both clients and the desktop exited successfully. All 39 page
writes verified with 55 flushes, zero SSD read errors and a clean port stop.

Ubuntu verified the original directory and source inodes, a distinct copy,
identical expected contents, no temporary file and zero ext4 errors. The
same Ubuntu partition moved from `/dev/sdd2` to `/dev/sda2`. Both the EFI
trace and workspace logs matched the run. Recovery `ae7b5048c0683033`
remained installed with no pending boot. Ordinary Home remains read-only.

**Combined check incomplete.** Home exited with the BCM4360 scan incomplete
and no connection. The Wi-Fi result was `phase=receive retired=1 ready=0`,
so the collector's required `home-complete` marker was absent. The original
`return.json` and separate `storage-result.json` are in the Ubuntu workspace
under `evidence/ssd-air72/20261226/files-retry/`. This trial does not
establish connected Wi-Fi operation during desktop writes.

**First attempt.** Release `89083c7b7dbf3afc` on the uncommitted SSD write
branch at `d9b8b9907` audited 469,230 inodes and mounted Ubuntu read-write.
Files duplicated the private 36-byte document. The desktop began shutting
down before the worker reported success and refreshed the folder. Files
exited with status 143. Rename and Open did not run. All 23 page writes
verified, with 31 flushes, zero SSD read errors and a clean port stop.
Ubuntu confirmed identical contents, the original file's inode and zero
ext4 errors. The USB exit snapshot matches the archive in
`evidence/ssd-air72/20261225/files-write/`. Recovery `ae7b5048c0683033`
remains installed and the one-shot was consumed.

## December 25 physical SSD write test

**Passed on the reference Samsung SM0256G.** Release `8dcf9c8256c50f7d`
ran the [unattended Ubuntu write check](../testing.md#unattended-air72-ubuntu-write-check)
from RAM. This build used the uncommitted write branch on `d9b8b9907` and
the companion pins below. Main's later display change at `6c34c8236`
was outside this run.

SrvrOS verified the controller, both GPT copies and the filesystem
identity. It audited 468,938 inodes across 1,862 block groups and mounted
the existing Ubuntu ext4 partition at `/internal` read-write. After checking
a reference file and the trial marker, it exclusively created `proof.txt`,
read it back, replaced its contents and checked both files. SMART reported
OK. All 60 page writes matched on readback, with 83 cache flushes and
a clean controller stop.

The driver recorded 341,130 reads (1,397,268,480 bytes) with zero errors.
Read commands took 148.27 seconds in aggregate across the session. The
report has no separate timer for the ownership scan. Profile the scan
before considering automatic write admission during ordinary Home startup.

On the next Ubuntu boot the USB receipt matched the archived copy. The
33-byte proof matched exactly. The directory and marker retained their
inode numbers, the marker was unchanged and both reference hashes matched.
Ubuntu mounted its root read-write and reported zero ext4 errors. The
one-shot selection was consumed and recovery `ae7b5048c0683033` remained
intact. Local evidence is under
`evidence/ssd-air72/20261225/physical-write/` in the Ubuntu workspace.

This covers a controlled write and a clean reboot. Long sessions and
power loss remain untested on the physical Air. The
offline filesystem checks ran on the QEMU replicas only.

## December 25 internal SSD writes

Branch `device/macbookair7-2/ssd-write` starts at `d9b8b9907` with
Ports `d2be59c13`, Apps `4ffe2abfd` and UI `7ddcbd3e6`.
The [write profile](../disk-installation.md#macbookair72-ubuntu-write-access)
mounts the existing Ubuntu ext4 partition at `/internal` on explicit
request. Ordinary Home and `ssd mount` retain read-only `/ssd`. There is
no new partition, container file or provisioning step. The driver holds
an exclusive lease, checks disk identity and SMART, and enables writes
only after a clean full ownership walk. File maps load on demand.
It flushes and reads back each aligned 4 KiB write.

The [QEMU write regression](../testing.md#air72-ubuntu-writes-in-qemu)
audited 4,613 synthetic inodes in 1,862 block groups on the first boot.
The console edited an existing mode 0600 file in a private home directory,
created files there and under `/usr/share`, rebooted, read them and
overwrote one. All 65 first-boot and 19 second-boot page writes matched
on readback. Both `e2fsck -fn` checks passed. EFI and GPT stayed unchanged.
The dirty and inconsistent-link fixtures each had zero writes, flushes
and discards. A fifth boot opened Files in the opt-in Home profile and
closed without writing. This was a navigation check. The console performed
the writes.

All 18 Air SSD QEMU cases passed, including the 13 existing read-only
cases. The shared AHCI persistence tests passed in both modes, along
with nine installed ext4 cases, three legacy exFAT cases and the single,
mirrored and extended displays. Host checks passed for storage, leases,
fault injection, desktop, display and 447 hardware-boot tests.

## December 25 read-only SSD integration

Commit `2ae5dbe8a` included main `471eb6ec4`, Ports `d2be59c13`,
Apps `4ffe2abfd` and UI `7ddcbd3e6`. All 13 Air SSD QEMU cases passed,
including Files navigation, safe refusal and controller shutdown.
Both AHCI persistence modes, three legacy exFAT cases and the single,
mirrored and extended display tests passed. The first ext4 run detected
an older desktop binary in the install image. After `make install-image`
and binary verification, all nine ext4 cases passed.

Commit `430382552` integrated main `556ac562c` with the same companion
revisions. Targeted host checks passed for storage, Files, display
presentation, VirtIO GPU, desktop scenes, sessions and overdraw.
The physical retest was deferred. The December 24 results below apply
to the named releases. Home still exposes the internal SSD read-only.

## December 24 read-only internal SSD

Branch `device/macbookair7-2/ssd-readonly` uses base `505f425fc`,
Ports `8bd6f3997`, Apps `4ffe2abfd` and UI `7ddcbd3e6`.
[RAM console commands](../disk-installation.md#macbookair72-read-only-ubuntu-volume)
provide opt-in read-only browsing.

**Physical Home browsing passed** on the reference 2017 Air with
release `367438c28a18baab` built from this base plus local changes.
The automated BCM4360 Home session mounted the Ubuntu partition at
`/ssd` read-only. Files selected **Internal SSD**, showed 256 entries
on each of the first two pages of `/ssd/usr/share/doc`, went back and
opened `common-licenses/LGPL`. Text read 7,652 bytes. Both clients
exited cleanly.

SMART reported OK. The controller recorded 1,296 reads totaling
5,308,416 bytes with zero errors and a maximum latency of 10,239 µs.
Home unmounted the SSD and stopped AHCI before saving the exit log.
The EFI trace matched the armed release and nonce. Ubuntu returned with
a new boot ID, no pending one-shot and verified fallback `ae7b5048c0683033`.
The three archived logs matched the sole new USB session byte for byte.
The two xHCI descriptor failures on slots 3 and 4 recurred. Both storage
devices were discovered. This run exercised automated navigation and
reads only. Write counters and full image comparisons were checked in QEMU.

**Normal use.** Ordinary BCM4360
and offline RAM Home check the matched Samsung volume before launching
desktop clients. Files shows **Internal SSD** for a successful read-only
mount. USB remains the Home workspace. An ordinary refusal allows Home
to run without the SSD. Closing Home retires the port after clients
exit. The driver allows one SSD session per boot.

The [Home rehearsal](../testing.md#air72-home-browsing) passed on Q35.
Files navigated from the sidebar, paged through 300 entries, returned to
the parent and opened the LGPL link. Text read 7,652 bytes. Both clients
exited, AHCI stopped with zero read errors and the USB exit log survived.
A wrong-model disk stayed detached while Home ran and shut down. Both
disposable SSD images retained their hashes with zero writes, flushes
or discards. Evidence lives in `evidence/ssd-air72/20261224/home` in
the parent workspace.

**Physical read-only check passed** on the reference 2017 Air with
release `e9b5a2818644e12e` built from this base plus local changes.
SrvrOS verified the Samsung identity and both GPT copies, mounted the
Ubuntu partition at `/ssd` read-only and confirmed that its block view
had no write or flush callback. Both SHA-256 digests matched Ubuntu
before and after the trial. The regular GPL-3 file supplied 35,149 bytes
and the LGPL symbolic link resolved to 7,652 bytes.

SMART returned OK with 12 attributes. The live read counters recorded
1,044 reads, 4,276,224 bytes, zero errors and a maximum of 1,107 µs.
The filesystem unmounted and the AHCI port stopped before the USB report
was saved. The new Ubuntu boot ID, consumed one-shot, verified fallback
`ae7b5048c0683033` and matching USB and archived reports confirm the return.
Two xHCI descriptor requests failed on slots 3 and 4 during enumeration.
Both USB storage devices were discovered and the report was readable.

That standalone trial used an empty RAM archive. It never opened Files,
attempted an SSD write or measured full-disk hashes on hardware.

* Ubuntu identified board `Mac-937CB26E2E02BB01` and Samsung AHCI
  `144d:a801` revision 01 at `04:00.0`, with the matching subsystem
  and an 8 KiB BAR5 at `c1300000`. Linux's cached ATA IDENTIFY words
  confirm APPLE SSD SM0256G, LBA48, 490,234,752 logical sectors,
  512-byte logical and 4 KiB physical sectors, and enabled SMART.
* GPT has an EFI partition starting at LBA 2,048 and the Ubuntu ext4
  partition at LBA 2,203,648 for 488,028,160 sectors. The driver checks
  the mirrored GPT, volume fingerprint and clean filesystem. The native
  mount verified 61,003,520 ext4 blocks of 4 KiB each.
* The implementation shares Air6,2 controller setup, SMART sampling,
  bounded reads and Files browsing. The Samsung path uses its own ATA
  command filter and skips Marvell-specific shutdown recovery. Ordinary
  discovery cannot register this controller for writes on the matched board.
  The lazy read-only ext4 view allows up to 2,048 groups for 4 KiB blocks.
  The disposable image uses 1,862. Writable mount limits are unchanged.

[QEMU regression](../testing.md#air72-read-only-ssd-in-qemu) passed
all eight cases. The Q35 fixture mounted at `/ssd`, reported SMART,
opened Files from `desktop ssd`, paged through a 300-entry directory
and opened a linked document in Text. A write failed. Explicit close
and reboot stopped the controller. The wrong model, changed UUID,
damaged backup GPT, bad superblock checksum and recovery-required
volume all stayed unmounted. The production kernel ignored the surrogate.
All eight sparse images retained their hashes with zero guest writes,
flushes and discards during the console sessions.

Both QEMU AHCI persistence modes, nine installed ext4 cases and three
legacy exFAT cases passed. Host coverage included storage leases, AHCI,
Air6,1 discovery, Air6,2 EFI and ext4, ext2 through ext4, links and VFS.
Updated the stale authenticated mount expectation for journaled ext4 and
checked that read-only devices still refuse installed-system mounts.
The compact Air6,2 desktop image exceeded its capacity, so the SSD
regression uses the ordinary RAM image. A Limine countdown stalled in
one preliminary boot. The full rerun used immediate boot. Repeated the
verified-write run after a source change invalidated its first receipt.

Evidence in the parent workspace at `evidence/ssd-air72/20261224`
includes `images.sha256`, `host-final.log`, `ssd-repeat.log`, the
`ssd-repeat/` serial logs and QEMU receipts. The `native/` directory holds
the staged manifest, source patch, handoff, `receipt.log` and `return.json`.

The [automatic rehearsal](../testing.md#unattended-air72-ssd-check)
verified 35,149 bytes from GPL-3 and 7,652 bytes via the LGPL link,
stopped AHCI, saved the USB report and reset. Existing-report and
missing-USB runs skipped AHCI. All three preserved the disposable SSD
and passed the offline exFAT check. The exact production stage booted
under Ubuntu shim and GRUB in Q35 and refused the foreign board before
storage access.

## December 24 installer integration through #752

Merged main `a3f66ef40` into the ext4 installer branch as `8d1128c11`
with Ports `8bd6f3997`, Apps `4ffe2abfd` and UI `7ddcbd3e6`. Only
documentation was edited during verification. The kernel, initramfs,
ext4 and exFAT image hashes matched the earlier #748 regression.

All nine ext4 and three legacy exFAT cases passed in QEMU TCG.
The documented image build, preparation, publication and inspection
commands passed, as did recovery configuration for both formats.
The 26 focused installer tests, normal and sanitized root selection,
exFAT admission and VFS time checks passed. See
`evidence/ext4-install/final-20261224` in the parent workspace.
Physical results below apply to `de3e680d2`. No new reboot is armed.

## December 24 installed ext4 system on external USB

The 29.3 GiB ProductCode drive passed two physical EFI boots on
`de3e680d27e5b640e3b12456af1006e165ccff6f`. The operator confirmed
PASS 1, reboot, then PASS 2. The first boot wrote and synced
`/home/air-proof`. The second read it and synced `/home/air-return`.
The saved native log showed six GPT partitions, writable USB storage,
AHCI disabled and `usb0p2` selected as the `ext4-v1` system.

Ubuntu verified both files, the three trial scripts, both GPT copies,
the EFI partition and all 12 prior files on the four data volumes.
Offline filesystem checks passed. Ubuntu remained the default with no
one-shot pending. Both recovery copies verified. This covers external
installed-system persistence. Internal installation remains untested.
See `evidence/ext4-install/usb29-20261224/return.md` in the parent workspace.

## December 24 physical USB regression on the merged installer branch

MacBookAir7,2 booted Home release `6318c2ca75e53dba` built from
`de3e680d27e5b640e3b12456af1006e165ccff6f`. Session
`0006636a572e5cd9-00` recorded six writable mounts on three drives.
The four partitions of one drive mounted together at `/usb2` through
`/usb5`. FAT16, ext2, ext3 and ext4 each passed write, flush, remount
and readback of `SR7FA123.TXT`. All six paths closed cleanly.

Ubuntu verified the four hashes against QEMU, both older sets of files,
the FAT12 and exFAT markers and the workspace check. The EFI trace,
all six archived hashes, Ubuntu default and both recovery copies passed
verification. No one-shot remained. See
`evidence/usb-hotplug/ext4-merged-20261224/return.md` in the parent workspace.

This run used the RAM system. The separate physical installed-system
trial on a 480 MiB UDisk stopped with `recovery reason=missing` before
init. Ubuntu saw the expected system GUID. Both GPT copies matched and
offline e2fsck passed. Neither proof file nor the guest boot log existed.
Ubuntu had mounted the ext4 partition before collection. The photo and
disk copy are under `evidence/ext4-install/native-20261224` in the parent workspace.

The earlier hardware log also showed `udisk barrier=unavailable`.
The checked FAT12 exception does not provide ext4 write durability.
This independently rules out this stick for the writable system trial.
The missing-device cause remains open. The 29.3 GiB retry above used
the same kernel and passed two QEMU boots before the physical trial.

## December 24 ext4 installer after merging main through #748

**Host and QEMU only.** Tested `9b2d3daf097517a39e42f28203e7e044b12ed538`
on `device/macbookair7-2/ext4-install-default` with main `cc7b0298d`,
Ports `c17707b05`, Apps `4ffe2abfd` and UI `7ddcbd3e6`. Both branches
aligned application read-only data to a page boundary. The merge kept
main's linker script comment.

All nine ext4 and three legacy exFAT installer cases passed in QEMU TCG.
Both formats saved and reopened a document across reversed disk order.
The first legacy run timed out after interleaved serial output split the
Settings geometry line. The test used the previous file picker position.
An unchanged rerun passed on a fresh image. The harness can still miss
that click.

All 14 volume cases, desktop apps, widgets, 26 focused installer tests,
normal and sanitized root selection, exFAT admission, VFS time, process
loading and services, futex contracts, 16 package tests, six system pin
tests and documentation checks passed. The full profile export suite was
outside this run. See `evidence/ext4-install/merged-748-20261224` in the
parent workspace for both legacy attempts, disk receipts and test logs.

## December 24 default installed system

**Host and QEMU only.** Tested `b4eb49fa6e595dc29fe35d691dbf1e96667a4baa`
on `device/macbookair7-2/ext4-install-default` from `daa8ce5c3` with Ports
`6dceca0e9`, Apps `6815962d0` and UI `290014624`. The new installer defaults
to a clean journaled ext4 system partition. Existing exFAT installations
remain bootable. Offline profile provisioning and export still use exFAT.

Both formats passed desktop save, reboot and reopen with reversed disk
order in QEMU TCG. The exFAT workspace stayed writable as the ext4 system
grew. All five ext4 refusal cases preserved both disk hashes. Enrollment,
sign-in and a second login preserved a private user file with mode 0600.
All three offline ext4 checks passed. A KVM run stalled in firmware on
the wrong-ID fixture. TCG passed the entire sequence. No hardware trial.

All 14 volume cases, 26 focused installer and build-record tests, normal
and sanitized root selection, VFS time and exFAT admission checks passed.
The larger host suite was interrupted during profile export. See
`evidence/ext4-install/20261224` in the parent workspace for `tcg.log`,
`final-legacy.log`, `volumes.log`, `targeted.log` and the matching receipts.

## December 24 simultaneous removable partitions

**Host and QEMU only.** Commit `505deaa49` on
`device/macbookair7-2/usb-partitions` used base `7c6200c96`, Ports
`6dceca0e9`, Apps `6815962d0` and UI `290014624`. Seven partitions
mounted together on two disposable USB drives. Six accepted writes,
journal-free ext4 stayed read-only and discovery skipped an unformatted
GPT partition. The workspace and both untouched regions kept their contents.
Eject from one partition closed its siblings and left the other drive usable.

All nine hotplug scenarios passed. Files opened all four MBR volumes with
**Next** and created a folder on the fourth. It survived eject and replug.
The four-partition diagnostic verified separate paths, flushes and remounts.
A mismatched final ID prevented all writes. Both three-drive diagnostics,
the syscall ABI checks, host USB retirement, claims, streams, Files and
xHCI lifecycle tests passed. See `evidence/usb-hotplug/multi-20261224`
in the parent workspace. The earlier physical test below rotated one mount.

## December 24 physical USB regression after integration

Release `46036055a8525b25` from `c2a077f08` passed on the MacBookAir7,2
in session `000663687edf7bc1-00` with the integration pins below.
SrvrOS wrote `SR798C37.TXT` to each existing FAT16, ext2, ext3 and
ext4 partition on one spare. Every flush, unmount, cache drop, remount
and readback passed. All three drives ejected cleanly.

Ubuntu verified both sets of proof files, the four filesystems, the
FAT12 and exFAT controls, workspace, EFI trace and saved snapshots.
The default remained Ubuntu with no one-shot pending. This trial used
the automated write diagnostic with all hubs attached throughout.
See `evidence/usb-hotplug/four-merged-20261224` in the parent workspace.

## December 24 USB branch integration

Merge `83c530391` brought `main` at `f2174866f` into
`device/macbookair7-2/usb-fat16-ext` with Ports `6dceca0e9`,
Apps `6815962d0` and UI `290014624`. The kernel sources match
the physical run below. This build was tested on the host and in QEMU only.

* Host filesystem, USB storage, xHCI lifecycle, Files, workspace,
  package, system pin and boot-tool checks passed. FAT and ext recovery
  tests passed 13,404 interruption and replay cases.
* All 21 QEMU USB runs passed. These included the seven cases in
  `make usb-hotplug-smoke`, Files edits on all four formats, checked
  FAT12 writes and removal, both write trials and their refusal cases.
  The exFAT drive reappeared after a 45-second insertion delay behind
  nested hubs, retained its first file and accepted a second write.
* The first run used a restrictive umask that made the Air6,2 ext4
  fixture's public directory private. The full build and host checks
  passed with the workspace's usual `0002` umask.

Local logs and image checksums are in
`evidence/usb-hotplug/fat16-ext-merge-20261224` in the parent workspace.

## December 24 physical FAT16 and ext readback

**All four formats passed on the MacBookAir7,2.** Release
`4627a0348de5fc02` from `91460f172` ran session
`000663679b2ed3c2-00` using the pins below. The opt-in diagnostic
tested one 29.3 GiB spare with four 32 MiB primary partitions. It
rotated the same `/usb2` mount through each partition using the normal
removable admission checks. Each write was flushed, unmounted and
read back after dropping the block cache and remounting.

| Partition | File | Bytes | Ubuntu check after reboot |
| --- | --- | ---: | --- |
| FAT16 | `SRA1A681.TXT` | 42 | Clean, contents matched |
| ext2 | `SRA1A681.TXT` | 41 | Clean, contents matched |
| ext3 | `SRA1A681.TXT` | 41 | Clean, contents matched |
| ext4 | `SRA1A681.TXT` | 41 | Clean, contents matched |

All three removable drives ejected safely at shutdown. Ubuntu verified
the saved snapshots, EFI trace, installed release, recovery image and
default boot selection. No one-shot remains pending. The FAT12 and
exFAT control drives retained their marker hashes and empty folders.
Their offline checks and the workspace check passed.

The stick retains the trial layout. The original 129 MiB prefix backup
matched its recorded hash. See `evidence/usb-hotplug/four-native-20261224`
in the parent workspace. Ordinary Files still exposes the first mountable
partition on each drive. Separate-drive hotplug and Files edits for these
four formats have QEMU coverage. This physical run tested clean writes
and remounts on a single device.

## December 24 removable FAT16 and ext writes

**QEMU and host evidence only.** Branch `device/macbookair7-2/usb-fat16-ext`
from `9fc3ef082` passed the four-format QEMU test at `c215e28b0` with
Ports `51ae0ce1b`, Apps `6815962d0` and UI `290014624`. No physical
drive was formatted or written and no new boot payload was installed.

* `tools/usb_hotplug_smoke.py --tree fat16-ext` tested writable automatic
  mounts of FAT16 and ext4 partitions alongside whole-disk ext2 and ext3.
  The guest wrote, renamed, ejected, reconnected, read back and wrote again.
  Independent filesystem checks and content comparisons passed. The exFAT
  workspace and a journal-free ext4 control disk retained their hashes.
  The control mounted read-only and rejected a write.
* `--desktop-fs` passed separately for all four formats. Files created
  a folder, ejected, reopened and handled removal. Host tools confirmed
  the new directory and checked each filesystem.
* `make usb-hotplug-smoke` passed all seven QEMU cases, including the
  original FAT12, FAT32 and exFAT drives, hub replacement, keyboard and
  pointer input, surprise removal and Files. The kernel and initramfs
  hashes matched after the run.
* The host FAT and ext write, recovery and orphan tests passed. Pending
  journal cases verified that USB discovery leaves repair to explicit recovery.

Local logs and image checksums are in
`evidence/usb-hotplug/fat16-ext-20261224` in the parent workspace. See the physical readback results above.

## December 24 merged Home return and delayed hub insertion

Release `e2804b2c3ed13ee0` at `818cc193e` mounted all three spares
writable at startup in both sessions. The Air observer expected one
session. Its review flag and both sets of snapshots are preserved under
`evidence/automatic/20261224-034839-e2804b2c3ed13ee0` in the parent workspace.

* `0006635d488ca780-00` created folders on all three drives. An extra
  empty `/work/srvros-work/New folder` was left in place. After
  safe eject the FAT32 device appeared briefly on USB 2 with a bulk
  error before returning via SuperSpeed. Files opened the folders on
  FAT32 and FAT12. No new attachment attempt was logged for exFAT.
* `0006635d5244261f-00` remounted all three after removal. Files listed
  exFAT at `/usb6`. This run did not repeat the folder writes.
* Both sessions closed media. Ubuntu remained the default, the installed
  release and recovery `ae7b5048c0683033` verified, all four offline checks
  passed, and each spare had its new empty folder and unchanged markers.

The first physical log lacks per-port status history. There was no
operator deadline. The cause of that missed connection remains open.
The runtime hub observer now remembers an empty port and can discover
a later powered connection without a change bit. The worker logs probe
times and a hub status summary on shutdown. The xHCI host fixture passed
after a simulated 25 hours. QEMU passed the 45-second delayed exFAT test,
nested hub replacement, checked writes, two hub cycles and checked Files
reinsertion. See `evidence/usb-hotplug/merged-native-20261224`.

**Delayed insertion passed on the physical Air.** Release
`a3c3f378f96eba3b` at `b5a811a5d` ran session `0006636454215c35-00`
with the pins below. All three spares mounted writable at startup and
again after safe removal. The operator reported success. Probe times
come from the hotplug worker's monotonic clock.

| Spare | Startup | Reconnected | Hub slot / port | Probe time |
| --- | --- | --- | --- | --- |
| FAT32 | `/usb2` | `/usb4` | 15 / 2 | 56.755 s |
| FAT12 | `/usb1` | `/usb5` | 1 / 3 | 58.735 s |
| exFAT | `/usb3` | `/usb6` | 2 / 3 | 132.825 s |

The nested exFAT probe followed FAT12 by 74.090 seconds. Files listed
`/usb6` twice. All six ejects completed, including three at shutdown.
The nested hub was still polling at 153.525 seconds with no queued
insertions or control failures. This run verifies delayed discovery.
It does not establish whether the earlier miss involved a lost change
flag. The host fixture covers that case separately.

Ubuntu verified the installed and recovery images, the default boot
selection and the session snapshots. All four filesystems passed
offline checks. Each spare retained its empty test folder and both
marker hashes. This was a readback trial. The next checkpoint is a
new port trace if the intermittent miss recurs. See
`evidence/usb-hotplug/late-insert-20261224/return.md` in the parent workspace.

## December 24 USB integration

**Host and QEMU checks passed.** Merge `823e40ed6` combined `4928cc77b` with main `982163034`.
After the exFAT fix, `2305ca94b` brought in main `245ff1baa` with the Pro
Home changes. The matched pins are Ports `63d048a28`, Apps `6815962d0`
and UI `290014624`.

The first stream test reported no space on a 32 MiB removable fixture
with 128 KiB clusters. The shared VFS limit allowed a larger metadata
file than the entire disk. Fix `272718059` uses the mount's reserved
metadata buffer for the pending write. Portable mounts reserve none.
The test now verifies the data after remount and checks that no
`.srvros` directory appeared.

* Host checks passed for both Air hub layouts, USB storage and retirement,
  FAT recovery, exFAT streams, crash handling and 12,000-file import,
  Files, boot tooling and Pro Home. An interrupted exFAT replacement can
  still leave the source intact and a duplicate target that repair truncates.
* All 13 disposable QEMU hotplug cases passed, including three-drive write
  persistence, checked FAT12 removal, trial refusals, hub replacement and
  Files reinsertion. USB reload, timeout and the Text guide passed separately.
* The exact Air Home stage `56e13aa5acf9be76` from `2305ca94b` reached
  the expected BCM4360 profile stop and saved logs through AIRBOOT and
  direct Limine on Q35. Local evidence is under
  `evidence/usb-hotplug/integration-20261224` in the parent workspace.

The documentation commit changed the release ID. The new exact stage
passed both VM paths before the physical sessions recorded above.

## December 24 ordinary Home hotplug

**All three drives came back writable and Files listed each again.**
Release `ff9e010eff2c915d` at `d3f30f772` ran session
`session-0006635a5ce3d4b4-00`. The operator reported that the drives
and hubs went down and came back up normally. The log shows seven
successful listings and seven safe ejections, including three at shutdown.

| Spare | At startup | After reconnection |
| --- | --- | --- |
| FAT12 | `/usb1` | `/usb6` |
| FAT32 | `/usb2` | `/usb7` |
| exFAT | `/usb3` | `/usb4`, then `/usb5` |

The first external hub's USB 2 and SuperSpeed branches returned on
root ports 1 and 12. Its downstream hub moved from port 4 to port 2
and reappeared again with the parent. exFAT followed it through the
parent cycle. The workspace remained connected on the other branch.
The FAT32 stick moved from USB 2 to SuperSpeed there. Four physical
drive removals followed safe ejection. The two checked FAT12 mounts
reported zero writes. No write test was requested during this run.

The original collector expected eight listings in a fixed sequence and
the original downstream port. Its review flag remains in the archive.
Replaying an isolated copy by drive, mount generation, safe removal
and hub lifecycle passed. Ubuntu verified all six archive hashes, the
trace, clean shutdown, installed release and recovery. Offline checks
passed on all four filesystems. Read-only comparisons matched all three
pre-boot marker hashes. Wi-Fi reported no drops or lease loss.
See `evidence/usb-hotplug/home-cycles-20261223/return-a.md` and
`evidence/automatic/20261224-001934-ff9e010eff2c915d`.

The other external hub (root ports 2 and 13) and its downstream hub
remained connected in the first run.

### December 24 second hub and exFAT startup

**The second hub disconnected in Home. The next run confirmed its return.**
The workspace moved to the first hub in Ubuntu before session
`session-0006635a9ce63b21-00` on the same release. The operator reported
that exFAT appeared only after moving it to another hub.

FAT12 and FAT32 mounted writable at startup. The spare exFAT disk
never registered at startup. Just after discovery of the downstream
hub on root port 1, xHCI logged `control request=6 failed cc=0`.
That line lacks a device identity and provides no measurement of power.
After slot 3 disappeared, the 483655680-sector drive (`13fe:6300`)
registered on hub 7 port 2 and mounted writable as `/usb3`.
Files listed all three drives and the returning FAT12 at `/usb4`.
All four mounts ejected safely. Three physical removals followed
ejection. Both FAT12 mounts reported zero writes.

The collector flagged removal of the downstream hub on the first
branch as well as the three hub slots on the second branch. The
workspace and its parent stayed connected. No hub returned in the
Home log before shutdown. Ubuntu detected the second parent about
31 seconds into boot, followed by its downstream hub and FAT32.
All six archive hashes, normal Home exit, radio services, four offline
filesystem checks and three unchanged markers were verified.

See `evidence/usb-hotplug/home-cycles-20261223/return-b.md` and
`evidence/automatic/20261224-003727-ff9e010eff2c915d`.

### December 24 second hub return and repeated startup miss

**Both populated external hubs have now returned in Home on separate
runs. The spare exFAT drive still missed startup behind the USB 2 hub.**
Session `session-0006635b3394d838-00` on `ff9e010eff2c915d` confirmed
the operator's FAT32 observation. Files listed writable `/usb2` before
safe removal. The hub on ports 2 and 13 and its downstream hub
returned as slots 18–20. FAT32 reappeared on slot 21, mounted writable
as `/usb3`, was listed again and ejected at shutdown. The workspace
stayed connected. All four offline checks passed and the three spare
markers matched.

Initial discovery repeated the previous descriptor failure with the
spare in a different downstream socket. Ubuntu found it at `1-1.2.3`.
The missing drive keeps the combined check incomplete. No current or
voltage was measured. See `evidence/usb-hotplug/home-cycles-20261223`
and `evidence/automatic/20261224-011936-ff9e010eff2c915d`.

### December 24 first descriptor retry

**The retry executed and the spare exFAT disk still missed startup.**
Release `827843c97d75a52a` at `2ba870aff`, session
`session-0006635b6e1279dd-00`, recorded the same unanswered eight-byte
request on slots 3 and 4. Both were high-speed devices on root 1,
hub 2 port 3, route `0x32`, pending with no removal. The hub reported
`0x0503` between attempts, powered and enabled with no overcurrent flag.
That status cannot establish supply voltage. No storage device was
registered on that route. Ubuntu saw `13fe:6300` at `1-1.2.3` with a
64-byte control endpoint. FAT12 and FAT32 mounted writable, were listed
and ejected safely. Home shut down cleanly. All four offline checks
passed and the three labels and three markers matched. See
`evidence/usb-hotplug/descriptor-20261224`.

### December 24 full descriptor comparison

**Changing the retry length did not recover the spare exFAT disk.**
On `3fdf822a09f195ad` at `cc89c2b9e`, session
`session-0006635b8c903078-00`, high-speed root 1, hub 2 port 3
timed out at eight bytes on slot 3 and 18 bytes on slot 4. Both
reported pending, no removal, EP0 state 1 and cursor 0. The cursor
alone cannot identify a transfer stage. The hub again reported
`0x0503`. No spare exFAT disk registered. Ubuntu found `13fe:6300`
on the same route. FAT12 and FAT32 mounted writable, Files listed
both, and shutdown safely ejected them. All four offline checks
passed and all six marker and label hashes matched. See
`evidence/usb-hotplug/full-descriptor-20261224`.

### December 24 deferred discovery, two sessions

**The spare exFAT device missed startup twice.** On `3306923f675dbefd`
at `a7cae00c1`, both sessions failed on high-speed hub 2 port 3.
The retry ran after the other drives registered. Both transfers reached
the poll limit with EP0 still pending, without a disconnect. The hub
reported `0x0503` both times. No electrical measurement was available.

| Session | Eight bytes | Deferred 18 bytes | After removal |
| --- | ---: | ---: | --- |
| `0006635bcf2456f0-00` | 842.071 ms | 842.069 ms | Same socket, writable `/usb4`, listed and safely ejected |
| `0006635bd53af579-00` | 911.003 ms | 910.252 ms | No recorded insertion before Home closed |

The first run also recorded a FAT32 bulk transfer failure on slot 19.
The driver quarantined that connection. FAT32 subsequently remounted
on SuperSpeed as `/usb5`. The operator reinserted exFAT shortly before
exiting the second session. Its hotplug outcome remains inconclusive.
Both logs show removal of the other spares, so these runs do not
isolate the effect of electrical load.

The single-session collector flagged two sessions. Independent checks
verified each set of snapshots and Home exit, all nine archive hashes,
the installed pair, the EFI trace and Ubuntu default. All four offline
checks passed. All three labels and three markers were unchanged.
See `evidence/usb-hotplug/late-discovery-20261224` and
`evidence/automatic/20261224-020304-3306923f675dbefd`.

### December 24 five-second retry and same-port replug

**The longer wait expired. Replugging exFAT on the same port worked
while the other drives stayed connected.** On release `4018ce034b9c15fe`
at `41c33654a`, session `session-0006635c0e090a91-00`, hub 2 port 3
timed out at eight bytes in 842,056 µs. After the other drives registered,
the 18-byte retry took 5,000,011 µs. Both requests stayed pending on EP0.
The operator replugged the drive during the trial. Slot 18 left and slot
19 registered `13fe:6300` on that same port. Files listed writable
`/usb3` and the two other spares. Shutdown ejected all three safely.

The fixed-layout check correctly flagged a removal. Separate replay
confirmed the startup miss and later recovery. All four offline
filesystem checks passed and the six labels and markers matched.
Ubuntu found the drive at `1-1.2.3`. Power remains unmeasured.
See `evidence/usb-hotplug/descriptor-window-20261224` and
`evidence/automatic/20261224-022036-4018ce034b9c15fe`.

### December 24 address-zero retry

**The spare exFAT device never registered.** Session
`session-0006635c34eb918d-00` on `9f588d688d011950` at `5c9b94e6a`
recorded the initial eight-byte timeout after 1,037,687 µs. Hub 2
port 3 still reported `0x0503`. The deferred address-zero probe on
slot 18 reported zero usable bytes after 190,484 µs. That log does
not distinguish a command failure from an incomplete transfer. No
removal or later attachment was logged. FAT12 and FAT32 mounted
writable, were listed in Files and ejected safely. The workspace
stayed available. Ubuntu found the stick on `1-1.2.3`. All four
offline checks passed and all six file hashes matched. See
`evidence/usb-hotplug/default-address-20261224` and
`evidence/automatic/20261224-023132-9f588d688d011950`.

### December 24 first successful startup behind the nested USB 2 hub

**All three spares mounted writable without a retry or replug.**
Release `aba746f3f80d9857` at `38524f4fe` ran session
`session-0006635c566f6ae9-00` with the same USB routes as the preceding
failure. FAT12, the workspace and FAT32 registered before the nested
scan. That scan began at 4,385,231 µs on root 1, hub 2. The spare
`13fe:6300` registered on slot 17 before the next nested scan at
4,518,610 µs, ahead of runtime hotplug. The address-zero fallback
did not run. Separate descriptor failures on slots 8 and 9 preceded
the scan and did not prevent any of these disks from registering.

Files listed FAT12 at `/usb1`, FAT32 at `/usb2` and exFAT at `/usb3`.
All three ejected safely and Home closed the media. This run checked
discovery and browsing. Earlier write tests remain separate. The
observer and archived replay passed. Ubuntu verified four clean
filesystems and unchanged hashes for three labels and three markers.
The installed release and recovery `ae7b5048c0683033` have verified
backups. Ubuntu remains the default with no pending one-shot.

See `evidence/usb-hotplug/nested-scan-20261224` and
`evidence/automatic/20261224-024056-aba746f3f80d9857`.

### December 24 repeat with the same hub layout

**All three drives mounted writable on two consecutive boots.** The
second session, `session-0006635c72ddd252-00`, used the same release
`aba746f3f80d9857` at `38524f4fe`. The EFI traces and session histories
confirm separate boots. All four USB routes were unchanged.

| Session | Root 1 nested scan began | Root 2 nested scan began | Spare exFAT |
| --- | ---: | ---: | --- |
| `0006635c566f6ae9-00` | 4,385,231 µs | 4,518,610 µs | Slot 17, first attempt |
| `0006635c72ddd252-00` | 4,395,734 µs | 4,529,568 µs | Slot 17, first attempt |

Both times the spare exFAT disk registered between the two scan markers,
before runtime hotplug. Neither run needed a replug or descriptor retry.
The earlier slot 8 and 9 descriptor failures recurred independently.
Files listed FAT12 at `/usb1`, FAT32 at `/usb2` and exFAT at `/usb3`.
All three ejected safely. The four offline filesystem checks passed,
the three label files and three write markers matched, and the installed
and recovery images matched their backups. Ubuntu remained the default.

This confirms startup and browsing on the tested layout. The two runs
did not exercise new writes or identify an electrical cause. See
`evidence/usb-hotplug/nested-confirm-20261224` and
`evidence/automatic/20261224-024854-aba746f3f80d9857`.

## December 23 ordinary FAT12 writes

**Ordinary Home saved an edit on the physical FAT12 stick and the edit
survived reboot.** Release `ff9e010eff2c915d` at `d3f30f772` passed both
exact-stage boot paths. Session `session-00066359a80c8d8e-00` mounted
all three spares writable at startup. Files opened `/usb1` and Text
read 42 bytes, saved and reopened 53 bytes. SrvrOS verified 20 writes
across 18 sectors and six checkpoints. All three spares reached safe
eject as Home closed. No diagnostic request was present.

Ubuntu mounted the FAT12 drive read-only. Comparing against the private
pre-boot backup showed that `SRAE5A95.TXT` grew from 42 to 53 bytes.
All six other files matched byte for byte. The directory listing was
unchanged. This run exercised editing an existing file. Folder creation,
shell writes and reinsertion on this checked mount have VM coverage.
Offline filesystem checks passed on all three spares and the workspace.
All four were left unmounted. Wi-Fi logged zero receive drops and zero
lease losses during this run.

The changed Ubuntu boot ID, six session hashes, EFI trace and installed
pair verified. The installed Home image is archived in
`recovery/ff9e010eff2c915d`. Recovery remains `ae7b5048c0683033`.
Ubuntu is the default with no pending one-shot selection. See
`evidence/usb-hotplug/fat12-home-20261223/return.md` and
`evidence/automatic/20261223-232900-ff9e010eff2c915d` beside the checkout.

### Implementation and rehearsal

Work on `device/macbookair7-2/usb-writes` started at `86f343751`
with unchanged companion pins. The baseline review covered `origin/main`
at `a26ab96ac` and open device work.

The normal removable mount now holds a private, bounded view for each
matching no-flush UDisk, with no fixed port, mount number or volume ID.
The lease excludes other mounts. Direct comparison covers each write,
changed sectors at checkpoints and all touched sectors at eject.
A mismatch blocks further I/O and safe eject. Hot removal discards the
view without further I/O. Readback cannot guarantee power-loss safety.

Host storage, lease, Files, sanitizer and 443 boot tests passed. In QEMU,
the ordinary mount wrote 103 distinct sectors, survived reinsertion and
passed independent checks of file contents, allocation, the unused tail
and the workspace. Files created a folder and reopened the drive. Hub
replacement, stale eject and all four diagnostic cases passed. The
initial host compiler warning about the boot buffer was resolved by
zero-initializing it.

## December 23 checked FAT12 trial

**All three physical file writes survived a clean restart.** Release
`da4416656c7dee1b` at `5896d8ad5` passed both exact-stage VM paths.
On the Air, session `session-000663591a30819f-00` created a fresh 42-byte
file on each spare. SrvrOS discarded cached data, remounted and compared
each file. Ubuntu independently matched all three format-specific payloads
using read-only mounts. The three spares and separate exFAT workspace
passed offline UDisks checks and were left unmounted.

| Drive | Path this boot | Native evidence |
| --- | --- | --- |
| FAT12, 480 MiB | `/usb1` | 14 writes across 12 sectors, 5 checkpoints, `flush=0` |
| FAT32, 29.3 GiB | `/usb2` | `flush=1` and exact readback |
| exFAT, 230.6 GiB | `/usb3` | `flush=1` and exact readback |

The FAT12 trial verified the private pre-boot backup and used a single
temporary writable view of the 2,880-sector filesystem. Ordinary access
to this UDisk stayed read-only in that release. No durability claim covers power loss.
All three volumes reached safe eject and Home closed the media service.
The automatic collector flagged 21 Wi-Fi receive drops with no lease
loss. The zero-drop Wi-Fi check failed. The USB checks passed independently.

The changed Ubuntu boot ID, one new session, six archive hashes, EFI
trace, installed pair and retained recovery `ae7b5048c0683033` verified.
Ubuntu remains the default with no pending one-shot selection. The
diagnostic image was subsequently replaced by ordinary Home. Local evidence is in `evidence/usb-hotplug/usb-readback-20261223`
and `evidence/automatic/20261223-224751-da4416656c7dee1b` beside the checkout.
The diagnostic release is archived under `recovery/da4416656c7dee1b`.

### Preparation and scope

The Ubuntu launcher refused `b6689b2d8def8a14` before installation.
The 480 MiB spare rejected every cache command with 05/24/00, including
one sector, the entire FAT12 extent and the 16-byte form. Both MODE SENSE
requests returned a descriptor without a cache page. TEST UNIT READY
succeeded. Neither readiness nor Linux's write-through assumption proves
power-loss durability. That refusal left the installed releases unchanged.

The host fixture passed lease denial, sector and extent limits, mismatch,
failed-write quarantine and access revocation with sanitizers. The disposable
QEMU monitor reproduced the no-flush state, created all three files and
checked the FAT12 writes across five checkpoints. FAT12 reported `flush=0`,
the larger disks reported `flush=1`, and the disk checks passed. Normal
flush, preexisting filename and wrong-device rehearsals also passed.
The last two preserved all four disk hashes. The checklist opened in Text.
The physical results above came from the subsequent attended run.

## December 23 USB cache commands

After the incomplete native session, Ubuntu checked all four unmounted
filesystems without repair. The FAT32 and exFAT spares accepted
SYNCHRONIZE CACHE(10). The FAT12 spare returned CHECK CONDITION with
sense 05/24/00 for the same all-zero arguments. This reproduces a
barrier failure before the first file creation. The missing exit log
prevents a direct attribution of the earlier halt.

The cache probe tested which command this FAT12 device can honor. Scope covers USB bulk storage, removable admission,
the isolated three-drive trial and fault tests. Keep the workspace and
other spares on their existing barriers. Do not recover from an
ambiguous write by retrying it. At `origin/main` `a26ab96ac` no other
open work covers this storage path. The matched pins remain unchanged.

The [USB transport](../usb-storage-2026-10-17.md#implementation) now tests
alternate full-disk flush forms before publishing this firmware. Unknown
support never grants write access. The host fixture covers the observed
rejection, all four command forms, full range coverage, mismatched firmware,
unavailable flushes and quarantine after publication. The matched VM passed
the three-drive trial, both refusal controls and eject/reinsert persistence.
The launcher subsequently checked the physical cache responses before boot.
The current recovery and the failed trial are both archived locally.

## December 23 removable writes

Branch `device/macbookair7-2/usb-writes` builds on `f29329487` and the
same companion pins. Scope covers automatic FAT12 and FAT32 write
admission, exFAT allocation across bitmap clusters, and USB hotplug tests.
The selected workspace remains separate. Automatic writes require clean
ownership, write and flush support and no pending recovery.

A local host harness used read-only UDisks handles with the SrvrOS
filesystem drivers. It advertised write and flush callbacks that reject
and count every request. All three passed writable admission with zero
write or flush requests. This checks filesystem compatibility only.

| Medium | Observed layout | Write handling |
| --- | --- | --- |
| 480 MiB FAT12 | 2,847 clusters of 512 bytes | Both BPB counts specify 2,880 sectors. Use only that 1,440 KiB filesystem. |
| 29.3 GiB FAT32 | 1,918,848 clusters of 16 KiB | Paired boot and FSInfo sectors pass journaled write admission. |
| 230.6 GiB exFAT | 1,889,200 clusters of 128 KiB | The 236,150-byte allocation bitmap occupies two FAT-linked clusters. |

The matched build with FAT `93be69117`, exFAT `92066dffe` and USB tests
`fe2d4bed6` passed the [mixed media checks](../testing.md#usb-hot-plug-and-files).
The workspace and monitor discovery cases preserved all four image hashes.
The write case created and replaced a file on each spare, safely ejected
and reinserted each, verified the new contents and wrote a second file.
A separate local run used sparse media with the observed capacities and
cluster sizes, formatted independently. Both runs passed read-only
`fsck.fat` and `fsck.exfat` checks. The FAT12 tail was untouched and the
workspace hash was unchanged. Desktop Files, surprise removal and hub
replacement also passed. Local logs are in `build/review/usb-writes/`.

Host fixtures covered pending FAT journals without replay, conflicting
sector counts, lost clusters, missing flush, a fragmented exFAT bitmap,
a partial bitmap failure and stream round trips with 128 KiB clusters.
The exFAT fault suite still shows a rename interruption can leave a
duplicate destination that offline repair truncates. The append test
reproduced an existing recovery issue in 81 of 131 injected failures.
The strict allocation check failed after offline repair on both the
candidate and baseline. Treat these images as unsafe for writes.
Always eject before removing a drive.

The first physical [write trial](../testing.md#air72-removable-write-trial)
failed. Release `5a0578528be7412a` from `a066aeac0` passed both exact-stage
VM paths. On the Air it found the three spares and the separate workspace.
The only new session saved boot and clean attach checkpoints. The operator
photo shows `phase=home-complete retired=1 ready=1` and then
`saved=0 unmounted=0`. No exit log survived. The last screen does not
identify which shutdown check failed. The saved checkpoints precede
the write test and cannot establish whether any writes were attempted.

After returning to Ubuntu, read-only checks found the test file absent
on all three spares. Ubuntu UDisks filesystem checks passed on all four volumes.
The FAT32 disk returned on the USB 2 companion port at 480 Mb/s. Verified
the changed boot ID, all five archived hashes, installed pair, Ubuntu
default, empty one-shot selection and recovery `ae7b5048c0683033`.
Local evidence is in `evidence/automatic/20261223-215604-5a0578528be7412a`
and `evidence/usb-hotplug/usb-writes-20261223` beside the checkout.

The updated shutdown report retained the trial step and count in QEMU.
The three-drive rehearsal reported three verified files. Mismatched
identity and existing-file cases reported their distinct refusal steps
and kept all four image hashes unchanged. Host storage and media
retirement checks passed. The [subsequent physical trial](#december-23-checked-fat12-trial)
used the restricted FAT12 path. The original failed session remains archived.

## December 23 USB hub and media discovery

Branch `device/macbookair7-2/usb-tree` starts at main `6d20cf0cf` with
Apps `6815962d0`, UI `290014624` and Ports `88f7a4c45`. Can ordinary
Home find the workspace and publish the other flash drives across both
USB buses, including after removal and insertion? Scope covers shared
xHCI hub enumeration, the hotplug worker, mount capacity and removable
volume tests.
Keep workspace ownership, device-specific Wi-Fi gates and the separate
[paused sleep trial](https://github.com/PaulMDemers/SrvrOS/pull/669) intact.
Stop on an ambiguous route, unsafe teardown or a conflicting disk claim.
Check controller fixtures and disposable QEMU disks before any native
trial. Ubuntu remains the default with the existing recovery payload.

Ubuntu reported two `05e3:0610` high-speed branches with downstream
`05e3:0608` and `1a86:8095` hubs, plus two `05e3:0626` SuperSpeed
branches. All six reported four ports. Each storage device advertised
SCSI transparent bulk-only transport. The AX88179 sibling on the first
SuperSpeed branch advertises the existing optional ECM configuration 3.
Network provider selection is unchanged.

| Ubuntu route | Drive | Layout | Discovery release use |
| --- | --- | --- | --- |
| 1-1.4.2 | `abcd:1234` | FAT12, whole device | Read-only removable |
| 1-2.4.3 | `13fe:6700` | MBR exFAT | Prepared workspace |
| 2-1.3 | `13fe:6300` | MBR exFAT, 128 KiB clusters | Read-only removable due to multi-cluster allocation bitmap |
| 2-2.1 | `346d:5678` | MBR FAT32 | Read-only removable |

The table describes this inventory only. The kernel derives paths and
endpoint sizes at enumeration. Workspace selection still requires the
unique volume identifier and prepared marker.

### Checks on source `1d000c37b` including mount capacity `7058fea1c`

* The matched build and host controller, storage, filesystem, Files and
  workspace tests passed. Modeled xHCI completions exercised the six
  branches at boot and on insertion, then a changed route with a second
  SuperSpeed tier. This covers enumeration up to the SCSI handoff.
* QEMU/KVM used full-speed hubs and two direct SuperSpeed disks. The first
  harness check missed an interleaved startup banner. After switching the
  check to actual publications, both [mixed disk tests](../testing.md#usb-hot-plug-and-files)
  passed with all four disposable image hashes unchanged. The guest
  selected the workspace and exposed three read-only drives, replaced
  a nested hub, rejected stale eject and read the unaffected FAT32 disk.
  With no selected workspace, the monitor published four volumes on demand.
* Guest mount snapshots returned ten entries at peak and six after
  unmount. Legacy callers received overflow and then a complete snapshot.
  The syscall, desktop Files, hub cycles and interrupted read/write
  regressions passed. Local evidence is in `build/review/usb-tree/`
  and `build/review/usb-hotplug/`.

### Native USB result

**Passed on the reference Air7,2.** Release `e6bb3c537ddef50f` from
`d48934eac` ran ordinary Home with the [USB checklist](../testing.md#air-bcm4360-in-ordinary-home)
and built-in Wi-Fi. Both Q35 paths passed on the staged image.
Native session `00066356851c7635-00` enumerated four high-speed and two
SuperSpeed external hubs, all four drives and the separate internal hub.
The prepared workspace mounted at `/work`. Files successfully listed each
spare read-only and reported safe eject on all three.

| Media | At boot | After reconnecting the non-workspace hub |
| --- | --- | --- |
| FAT12 | `/usb1` | `/usb5` |
| Large exFAT | `/usb2` | `/usb4` |
| FAT32 | `/usb3` | Remained ejected on the workspace branch |

The two removed drives returned in reverse order. Files listed and safely
ejected both, then returned to the workspace during the final ejections.
The operator reported normal behavior. Home recorded `media_closed=1` and
restored the display. The collector initially required a connected Wi-Fi
Settings window, which this guide leaves closed. Replaying the archived
logs with USB checks and the automatic connection checks passed. The Wi-Fi
window, writes to the spares, surprise removal and disconnection of the
workspace branch were outside this native check.

The return verified all six archived hashes, the EFI trace and both
installed images. Ubuntu remains the default with no pending boot.
The current release and fallback `ae7b5048c0683033` have independent
verified backups. The paused sleep trial remains separate.

## Unified Home on Air7,2

**Accepted for the built-in hardware on the reference 2017 Air.**
Use ordinary Home with the private BCM4360 package on this machine.
Select it with `make air72-home-wifi` and stage with
`python3 tools/hardware_boot.py stage --desktop-volume "$SRVROS_USB_UUID"`.
The selection is local to the build directory. The attended guide is
optional. Use `make air72-home-offline` to return to offline staging.

The physical check used source `7a720d051`, Apps `0f24b0a` (SrvrApps
#39), UI `4c05fc09c` and Ports `d1868d112`. Release `930e07ce3746c784`,
session `000662f67fb7a696-00`, opened the 682-byte checklist in Text.
The operator confirmed the built-in controls worked. The release predates
the integration of the shared Broadwell changes from #627.

* Saved Wi-Fi joined in 5.96 seconds and the Wi-Fi window showed the
  connection. Home exited connected with no recorded drops or lease loss.
* F1 and F2 changed the panel brightness six times each. The keyboard
  light reached 255 and switched off at exit. Both reported zero errors.
* The volume and mute keys worked and one speaker test completed.
  Settings showed live CPU, fan and battery data on AC. The log recorded
  89 samples each from the CPU, fan and battery.
* Home retired all five app launches and restored the native display
  after 1,757 frames, including 72 drag frames. The radio, audio and
  removable media services shut down cleanly.

Headphones, a spare drive, an external keyboard and a mouse were unavailable.
Their combined operation with the internal radio remains unverified.
See the [earlier USB runs](#usb-hot-plug-and-removable-media) for separate
coverage. The earlier battery and dimming runs remain the evidence for
operation off AC.

### Session behavior

The internal radio path now starts the laptop services after opening
the desktop display and before admitting radio traffic. It stops audio
and retires hot-plug media after the clients exit. The workspace stays
under its original owner. Dedicated power measurements retain their
previous startup paths.

* The active display owner handles F1/F2, the Settings slider and
  temporary battery dimming. Exit restores the original PWM duty.
* One SMC worker handles battery, fan and keyboard light. The first F5
  establishes off on the write-only keyboard light before F6 or the
  slider can raise it. Shutdown turns off a light that Home raised.
  Settings > Devices shows fresh temperatures, fan and battery.
* The PCH audio driver checks the Air7,2 controller and CS4208 routes,
  starts at 10% and waits for a playback request. F10 toggles mute,
  F11/F12 adjust volume and jack changes switch the output.
* The existing xHCI worker handles spare drives, keyboards and mice.
  Unresolved claims or flush failures prevent a clean shutdown report.

Use the [combined check](../testing.md#air-bcm4360-in-ordinary-home)
and `tools/air72_power.py --services` with the complete exit log.
Check both exact-stage Q35 paths before the physical run. Keep observed
playback and physical controls separate from synthetic results.
Fan control, suspend and firmware changes remain out of scope.

**First combined session, partial.** Source `725b66e3e` on the reference
Air automatically joined the saved network in 4.98 seconds. Home exited
connected with no drops or lease losses. System saw fresh CPU and fan
readings. The log recorded 433 CPU samples, 272 fan and battery samples,
430 desktop battery reads and 107 drag frames. The display, radio, audio
and removable media services closed cleanly. Text opened blank and
the operator explored the desktop. The dedicated Wi-Fi view, Settings
sensor section, brightness keys, sound and removable devices were not
exercised. This led to the optional in-guest guide used above.

## Connected desktop power

**Batch 7 result.** Ordinary Home on this Air uses the verified
Broadwell engine idle limits with built-in Wi-Fi or offline services.
The built-in Wi-Fi image also shows live battery status and dims the
screen after a minute idle on battery. The dedicated comparisons for
adaptive Wi-Fi polling and deeper CPU idle remain opt-in. Neither
demonstrated a clear enough net benefit to change the default.
[Measured power and limits](../power-telemetry.md#paired-backlight-comparison)
cover connected idle operation. Suspend, fan control, charging policy
and runtime estimates remain separate work.

Batch 7 on `device/macbookair7-2/connected-power` starts at `981944a06`
after #640 and #666. Measure scheduler activity and package energy in
matched connected Home windows on the 13-inch Air. Bound idle BCM4360
service without delaying active traffic or losing lease and link service.
Keep Air7,1 diagnostic hardware gates separate. USB adapter selection
in #590 is independent. Changes cover the network worker, Air owner,
power sampling, desktop trial and checks. Require synthetic network
and desktop checks, boot staging tests, both Q35 handoffs and native
comparison with a retained link, responsive input and clean exit. Report
wake counts and energy separately. No battery-life claim from AC trials.

The opt-in [connected power comparison](../power-telemetry.md#air72-connected-home-comparison)
uses the pinned Apps `fd2ec07`, UI `4c05fc09c` and Ports `a38f4d527`.
It adds a saved-network startup with a three-minute unattended exit.
The controller and packet worker test shorter and longer waits in one
session. Local sends wake the worker without counting a hardware IRQ.
The Ubuntu inventory matches the Air7,1 internal Bluetooth hub on port 3
(`0a5c:4500`, three downstream ports), with the Air7,2 keyboard and trackpad
on port 5 (`05ac:0291`). The comparison holds USB polling fixed. The
Air7,1 hub experiment reduced requests without demonstrating lower power.
Its GPU, audio and multiprocessor experiments remain model-specific.

### First native comparison and secondary core scope

Release `87ebea8737182536` from `0348eb8db` completed one automatic
saved join, four windows and a timed exit. Session
`session-000662eedc16402a-00` verified all six archived hashes, zero
data drops or lease losses, 44 frames, clean retirement, the restored
display, Ubuntu radio driver and recovery entry.

| Policy | Polls/s | Switches/s | Delivered packets | Package mW |
| --- | ---: | ---: | ---: | ---: |
| Original, outside windows | 100.30 | 441.14 | 15 | 6438 |
| Adaptive, inside windows | 51.91 | 312.80 | 4 | 6398 |

The 40 mW difference is small against the traffic imbalance and drift.
All four windows reported zero basis points for core C3 and deeper and
package C2/C3. Leave the ordinary polling deadlines unchanged.

Next on #667, isolate the secondary processors using the Limine MP
diagnostic on the same base and pins. Ubuntu CPUID on all four logical
CPUs returned signature `306d4`, APIC IDs 0, 2, 1, 3, leaf 5
`40/40/3/11142120` and leaf B topology `1/2/100`, `4/4/201` in hex.
Scope includes AP probe admission and entry, packaging, the VM harness,
return checks and the local launcher. Require all three C1 mailbox checks
before any deeper request, a bounded wake by an active boot processor,
strict peer deltas, full retirement and automatic return. Test a
four-CPU VM, refused topology and failed peers. No BSP deep waits, timer
reprogramming, GPU changes or power-policy writes in this probe.

### Native secondary core result and connected comparison

Release `45ae6c8d7a524b71` from `c963ffc5a`, session
`session-000662ef32ade3d5-00`, completed all 32 C1 exchanges and all
32 secondary C3 requests per processor. The longest C3 round took
3,031 us. Register E2 stayed at `0x408`, all three processors acknowledged
terminal state 2 with no faults, and Ubuntu and recovery verified.
APIC 2 recorded 99.35% core C3 residency during its short brackets.
APIC 3 shares that core. The boot processor stayed active.

Continue #667 on the same pinned dependencies with a separate Limine MP
Home image, timed AP handoffs, desktop sampling, staging, VM and return
checks. Compare monitored C1 and C3 only on the secondary processors
while keeping the original Wi-Fi polling intervals. Require an automatic
join, four matched energy windows, second-core counter deltas,
unchanged configuration, bounded acknowledgements, clean desktop and
radio teardown, and processor retirement. Ordinary Home and the Air7,1
profiles remain independent. Check both Q35 loader paths and verify
that simulated counters cannot be accepted as physical measurements.

### Sustained secondary C3 and boot processor scope

Release `5f0524bdfa0798aa` from `0ae9850b4`, session
`session-000662f04a3c5ebd-00`, completed the four connected windows
with one saved join, zero drops or lease losses, a timed Home exit,
clean display and radio teardown, and verified Ubuntu recovery. All
three secondary processors retired without faults. The slowest mailbox
exchange took 20 us and E2 remained `0x408`. Second-core C3 reached
99.98% in the middle windows. Boot-core C3 and deeper and package
C2/C3 stayed at zero. With 100.34 and 100.12 polls/s respectively,
mean package power was 6,181 mW in C1 and 6,114 mW in C3. The 67 mW
difference is smaller than the variation within each pair. Packet counts
were 17 and 6. This AC measurement does not establish battery savings.

Continue #667 on `981944a06` with the same pins. Isolate the boot
processor in a private Home image. Hold the peers in C3, prove timer
wake with a secondary processor store as backup, then compare the
existing HLT loop with interruptible C3 using the same Wi-Fi cadence.
Scope covers the idle worker only, AP diagnostic, connected windows,
staging, verification and host tests. Leave runnable selection, timer
programming, ordinary Home and Air7,1 unchanged. Check failure fallback,
both loader paths and native wake, residency and retirement receipts.

### Boot core result and graphics idle scope

Release `d8bfe4526c3ba65c` from `6b0ca0588`, session
`session-000662f31a7fb301-00`, completed 64 guarded waits with no
backup fires. All 5,011 measured MWAIT returns had the timer pending.
The longest took 9,661 us. Boot-core C3 or deeper reached 95.05% and
the second core recorded 99.99% C3 in the two middle windows. Package
C2 and C3 stayed at zero. Package power averaged 6,147 mW with HLT
and 6,123 mW with C3. This small difference does not establish savings.
The saved network joined once, with zero drops and no lease loss.
The display, radio and peers retired cleanly. Ubuntu recovery verified.

The same trace showed RC6 enabled with a threshold of 625 and five
engine MAX_IDLE values of 64 after GT reset. Earlier Air7,2 release
`0de8f1147c7d3102` observed advancing RC6 residency at 10 on all five.
Continue #667 with a private boot policy on the same base and pins.
Use the existing early GT owner to check and initialize those five
values once for this boot. Restore attempted writes on failure while
ownership is valid. Never extend forcewake into Home. Add read-only
counter sampling to the private display driver, keeping the same CPU
comparison, Wi-Fi cadence and boot recovery. Scope includes the Air7,2
boot recipe, staging, receipt checks, display adapter and both Q35
paths. PR #627 concerns shared surface work. Leave its APIs and
ordinary Home unchanged. Require native evidence before adoption.

Release `cb0e7d7c0eef6050` from `a8c694d9d`, session
`session-000662f35eafba90-00`, verified all five limits. Package power
averaged 3,747 mW with HLT and 3,647 mW with C3. Compared with the prior
boot that is 39% and 40% lower respectively. Packet counts differed.
These AC runs measure the CPU package only. The nominal GPU counter
ratio reached 100.39% in the outer windows, so withhold that residency
percentage. In the middle pair it was 99.20%, with package C2 at
94.67% and C3 at zero. All 5,002 measured waits returned with the
timer pending. No loss, drops or display faults. Clean retirement and
verified return to Ubuntu.

Continue #667 on the same pins. Enable the five checked limits only
in ordinary Air7,2 Home with built-in Wi-Fi or offline services. Keep
the processor comparison, diagnostic profiles and peer startup separate.
Cover recipe isolation, rollback, telemetry and both staged Q35 paths.
Check saved Wi-Fi and interactive display under the ordinary scheduler
on the Air before declaring this integration verified.

Release `4ee6892f51531f30` from `a437e60f4` passed ordinary connected
Home in `session-000662f3b0494517-00`. All five engine limits verified.
The original CPU scheduler presented 1,178 frames with 659 drag frames,
no fallback or display fault and a clean handback. The tester confirmed
smooth movement without visible issues. The saved join, zero drops,
zero lease losses, shutdown and Ubuntu recovery all verified.

Continue #667 at the same main and dependency pins with a separate
Air7,2 discharge profile. Measure battery voltage and signed current
from the existing read-only SMC worker alongside package counters.
Require the exact board, GPU, chipset, DSDT and key metadata. Keep
ordinary Home, the older comparison profiles and the ACPI runtime
independent. Scope covers the SMC service, connected controller,
desktop countdown, staging, reporting, host fixtures and both Q35
handoffs. No overlap with #652 scheduler or #627 surface work.
Validate disconnected power, continuous Wi-Fi and a clean return
before drawing conclusions about whole-machine idle power.

Release `a4d69ef2b61a300f` from `892e384e3`, session
`session-000662f3de4d292d-00`, completed the timed discharge run with
the regular CPU and network policy and all five engine limits verified.
71 consecutive discharging readings bracketed the four windows.
Battery power averaged 9,258 mW and package power 3,814 mW. Individual
battery windows measured 9,333, 9,264, 9,236 and 9,200 mW. The 115 SMC
attempts had zero rejections. One saved join, zero packet drops, zero
lease losses and clean display, SMC and radio retirement verified.
This is a connected idle baseline on one machine. Battery charge
reported by the SMC is relative state of charge. It can differ from
Ubuntu's reading. No comparison to a previous discharge run is available.

Continue #667 on the same pins. Connect the internal Wi-Fi Home image
to the SMC battery cache using the existing status ABI and menu bar.
Keep the ACPI battery runtime in its existing dedicated images and the
offline desktop. Check that an unsupported machine never starts this
worker, old comparison modes keep their policy, and the normal session
quiesces it. Cover the desktop label and low-charge policy, both Q35
handoffs and an attended AC to battery to AC cycle on the Air.
No new register access, scheduler or shared graphics work.

Release `27f84cf05699e8a8` from `45a56b871` passed ordinary Home in
`session-000662f41fdde53a-00`. The SMC accepted 20 AC samples and 9
battery samples without rejection. Home saw two changes in 44 fresh
reads. The tester verified AC with a percentage, percentage alone,
then AC again. The saved Wi-Fi link had no drops or lease losses.
All 765 frames completed without display fault and Ubuntu recovery
verified.

Integrate main `448791bf4` (#652) into #667, including the scheduler
and Ports `d1868d1` with unchanged Apps and UI pins. Retest the combined
desktop. The next bounded change is battery-only idle dimming in
ordinary Air7,2 Home with built-in Wi-Fi. Use the existing display
owner, brightness syscall and compositor activity clock. Restore
the exact inherited duty on input, AC, stale status or session end.
Scope covers the Air7,2 display backend, presentation and GUI dispatch,
desktop idle policy, native reporting and tests. No changes to the
shared surface work in #627, panel timing or power sequencing. Require
host checks for lost ownership, duty drift and restore, both Q35 routes
and a reversible native check before accepting the feature.

Release `fdce9c46f2e856d9` from `90067fbc2` passed the attended battery
idle check in `session-000662f47b1f6687-00`. The desktop waited 60.008 s
and the driver changed duty from 388 to 194 of 2777. Input restored 388
on battery before handback. The tester confirmed the visible behavior.
All 61 battery samples were accepted (8 AC and 53 on battery). Home
saw both transitions and retired 281 frames plus handback without
fault. The original collector flagged a missing connected Settings
redraw. Only Text opened. A separate replay verified saved Wi-Fi startup,
DHCP, traffic with zero drops or lease losses, radio retirement, display
release and Ubuntu recovery. This run did not test Settings.

Continue #667 on the same pins. Compare inherited and dimmed backlight
power in a single three-minute discharge run on this Air. Scope covers
the connected comparison's settling intervals, the timed desktop
profile, reporting, tests and the local collector. Reuse the verified
display owner and fixed Wi-Fi cadence. Reject samples spanning a duty
change, input, charger changes during measurement or failed restores.
Keep normal Home policy unchanged. Require both Q35 handoffs and the
native record. Report whole-machine and package power separately.

### Paired discharge result

Release `2dfb26ff25e98871` from `471e1f5c6`, session
`session-000662f4b3ce6f28-00`, completed the three-minute comparison.
Both exact-stage Q35 handoffs passed before the native run. Under
the regular scheduler the panel duty changed from 388 to 194 at
64.097 s and back to 388 at 133.016 s. The nearest window boundary
was 6.97 s away. There were 111 recorded pack samples, no rejected
attempts and 88 consecutive discharging samples spanning the comparison.

The original pair averaged 9.127 W at the battery and 3.699 W for the
processor package. The dimmed pair averaged 8.939 W and 3.697 W.
Each pair handled 11 packets at 100.22 polls/s. The 188 mW difference
is about 2.1% of total draw in this run. Wi-Fi joined from the saved
profile, received 431 data packets with zero drops and no lease loss,
then retired cleanly. The display restored after 47 frames. All six
archive hashes, the Ubuntu radio driver, recovery entry and independent
payload copy verified. No further boot is pending.

## Everyday network reliability

Batch 6 on `device/macbookair7-2/network-reliability` pairs SrvrOS
`b761de932` with SrvrApps `fd2ec07`, SrvrUI `4c05fc09c` and SrvrPorts
`a38f4d527`. USB adapter selection in #590 and accounts in #550 are separate.

The desktop Wi-Fi status opens Settings. The table includes the latest
passive scan strength in dBm. Recent peer traffic and a quiet link are
reported separately. Release `4918a46af27b9b93` found networks during
discovery but the last two-channel confirmation returned no records.
The Air did not join. The driver now uses the full-channel passive request
with the selected SSID. A valid empty result permits one unfiltered
pass under the same deadline. Both paths still verify the original
BSSID, channel and RSN information before transmitting. A second empty
result leaves the network disconnected. Each retired attempt records
aggregate scan and probe counts without identifying the peer.

The connection worker owns the DHCP clock. It requests an extension at
T1 and broadcasts at T2. Expiry or a valid negative reply blocks use of
the address. The supervisor retires the connection before surveying again.
Only saved profiles may reconnect automatically. The station handles
protected WPA2 group-key changes with a single CCMP GTK element.
It can acknowledge a repeated update without resetting packet counters.
A fresh protected pairwise handshake request causes reassociation.
In-place pairwise replacement and roaming remain out of scope.

Host tests exercised seven HTTP connections, four renewals and a group
key update in one simulated session spanning over two hours. Other runs
covered rebinding, old replies, address expiry and beacon loss followed by
recovery. These tests use synthetic traffic with accelerated idle time.

Release `0fac5e8b6e53cb4f` passed [two ordinary Home boots](macbookair7-2.md#ordinary-home-network-reliability)
on this Air. Save & join took 5.19 seconds. The same image then joined
automatically in 5.98 seconds with no network commands or provisioned
input. Each confirmation visited 38 channels and took 4.57 seconds.
Neither needed a wildcard retry. Both sessions remained connected until
exit and returned the display and adapter to Ubuntu.

The physical checks cover association, DHCP, Settings status and teardown.
Long-running traffic, renewal, forced loss and key changes have synthetic
coverage for this revision. Keep the working full survey as the baseline
for any further timing work. Use the [ordinary procedure](../testing.md#air-bcm4360-in-ordinary-home)
and preserve the existing workspace and Ubuntu recovery.

## Saved networks and live discovery

Branch `device/macbookair7-2/wifi-profiles` starts at SrvrOS `725cb8c14`
and SrvrApps `a8bfed7` after PRs #663 and SrvrApps #36. The app merge
has the same tree as pin `24bec41`. Retain the SrvrUI and Ports pins.
Scope includes the private BCM4360 image, a local encrypted profile
store, Home radio ownership, the additive Wi-Fi API and Settings.
Preserve the USB provider contract in #590 and keep this independent of
the desktop login work in #550. Test new joins, rescans, loss, explicit
disconnect and profile removal separately from the earlier baseline.

Settings now offers Save & join, Forget and Rescan on the private Air
image. Enter confirms the chosen action. Home ranks saved networks by
save order, checks the visible peer again and starts a new lease for
each connection. Manual Disconnect pauses automatic joining. A lost
peer triggers a fresh survey after the old lease and DMA mappings retire.

Host coverage includes simulated signal loss, rejoin, explicit disconnect,
a full list with an absent favorite, stale requests, storage errors and
Forget. The exFAT fixture checks a real remount.

On December 18, the Air ran SrvrOS 9d07c15b8 with SrvrApps 9413af8.
The operator confirmed a mistyped password on the first attempt. Two
subsequent one-time joins completed DHCP and two explicit Disconnect
commands retired both leases. Rescan changed the list from nine rows
to ten. The exit snapshot, display shutdown, radio teardown and Ubuntu
driver recovery passed. The saved-profile check failed because both joins
used Connect or Enter. No save was requested and no profile was stored.

Two subsequent ordinary Home boots on the same 2017 Air passed with
SrvrOS 0ca86814e, SrvrApps 681506a, SrvrUI 4c05fc09c and Ports a38f4d527.
The revised Settings lets the operator choose Save & join before typing.

- On the first boot Home saved one profile. Settings issued Disconnect
  and Rescan. The list changed from 14 rows to 11. The saved row then
  connected without another password. Settings issued another Disconnect
  before exit. Both leases retired and the workspace held one committed
  544-byte store with no temporary file.
- On the next boot the same image selected the saved network automatically
  from 13 compatible rows. No Wi-Fi input was provisioned and Settings
  issued no network commands. From join acceptance to DHCP completion took
  6.03 seconds, including 4.57 seconds of surveys and 1.23 seconds for DHCP.
  Home exited while connected. The worker stopped, the lease and keys
  were cleared, the display was restored and Ubuntu recovered the adapter.

Neither boot recorded a link loss or a storage error. The automatic
startup run verified a lease and connected UI. It did not measure Internet
throughput. The workspace store is shared across users. Protect both the
image and workspace as described in the [ordinary Home procedure](../testing.md#air-bcm4360-in-ordinary-home).

The automated radio model covers beacon loss, missing and returning
networks, explicit Disconnect and Forget. It exercises the receive parser,
the eight-second silence threshold and two failed discovery passes before
a fresh lease. Recovery from a physical access point outage and Forget
on the Air remain unverified. The access point and saved profile were
left in place.

## Ordinary Home Wi-Fi integration

Branch `device/macbookair7-2/home-wifi` starts at `5e6c62d06` after
SrvrOS #614 and SrvrApps #35. SrvrApps starts from `afaa9e656`, with
the same files as pin `861e6ebfb`. Retain SrvrUI `4c05fc09c` and
SrvrPorts `a38f4d527`. Scope includes private Air image selection,
Home startup, BCM4360 discovery and link ownership, the Wi-Fi service,
Settings connection input and lifecycle tests. Preserve the USB provider
contract used by #590 and leave shared display ownership unchanged.
Keep credentials, raw identifiers and STA bytes out of Git and evidence.
The previous one-peer proof remains the regression baseline. New
acceptance requires a matched image and its own Air return.

The [ordinary Home procedure](../testing.md#air-bcm4360-in-ordinary-home)
adds a private build selection, passive catalog and per-attempt password
entry in Settings. Host fixtures cover selecting a second row, three
leases, rejecting an incorrect key and accepting a fresh user command
after retirement. The model uses a synthetic peer and recorded handshake.
The [two physical returns](macbookair7-2.md#ordinary-home-wi-fi-on-the-bcm4360)
passed on the 2017 Air at SrvrOS `ada2f698e` with SrvrApps `24bec41`.
The automated run selected a network from 10 compatible rows, completed
three leases, verified HTTP and USB file operations and exited connected.
Ordinary Home listed 12 compatible networks. The operator connected and
disconnected twice from Settings, then exited while disconnected.
Both runs restored the display, retired the radio and returned to Ubuntu
with the built-in adapter available.

The catalog reflects the startup scan. Each Connect rechecks the chosen
access point and requires the password again. These results cover the
tested network, with no claim of roaming, saved profiles or automatic
recovery after a lost link. The STA object stays local to the Air build.

## Internal Wi-Fi on the 2017 Air

The earlier single-peer Air kernel passed a manual Settings connection and
disconnect, plus a separate unattended run covering reconnect, idle,
network traffic, USB file checks and exit while connected. The operator
reported smooth interaction during Connect. That image used one configured
WPA2 peer and a locally supplied Broadcom STA object. The generic image
does not include the object. See the [Home test instructions](../testing.md#air-bcm4360-interactive-home-and-connected-exit)
and [integration scope](#integration-scope) for the revision boundaries.

### Bring-up history

Branch `device/macbookair7-2/bcm4360` starts at `a00f1e526` with the
Batch 2 app pin. Ubuntu reports Broadcom BCM4360 at 03:00.0, PCI
`14e4:43a0` revision 03, subsystem `106b:0117`. BAR0 spans 32 KiB at
`c1200000` and BAR2 spans 2 MiB at `c1000000`. Ubuntu uses wl
6.30.223.271 (r587334). Its private revision ioctl returned EOPNOTSUPP.

The first checkpoint is an opt-in Air kernel and automated return with
device identity, PCI ownership, a local Broadcom STA platform adapter
and a bounded attach test. Keep the live Ubuntu interface up, exclude
vendor bytes from Git and default builds, and verify bus mastering stays
off before proceeding to DMA. Reuse Pro8,1's PCI retirement checks and
Pro12,1's inventory experience. Their BCM4331 and BCM43602 radios have
different programming interfaces. PR #590 covers USB adapter selection.
The local AMD64 object matched this PCI ID through its public
`wlc_chipmatch` entry point. Its attach routine returned error 1 and
released all 2,024 allocated bytes on a simulated absent device. The
separate [BCM4360 test](../testing.md#air-bcm4360-attach) passed the
host model, including partial mappings, command filtering, pending
transactions, outstanding callbacks, failed cleanup and mismatched
silicon. The boot installer suite passed 363 cases after preserving old
manifest verification. The initial VM stopped at the early recipe gate.
Both VM paths subsequently refused the missing Air board, saved one log
and returned.

On the Air, release `c9178d43d19d4967` attached in the first test and
read chip 4360 rev 3, D11 rev 42, PHY 11 rev 1, radio 0x42069000 and
board 0x117 rev 0x2205. The PCI owner retired and Ubuntu reconnected.
Acceptance failed because STA left a 24-byte timer and requested a
wrapper selector at 0xac, the PCIe capability header. SrvrOS refused
that write. The follow-up frees platform timers after detach and checks
the interconnect ROM before using the Gen2 selector at 0x70. A clean
first detach gates the second attach, radio startup and receive descriptor
checks. Bus mastering stays off.

Release `3b8ccbc3c11d4ac5` returned without a new session, including
after the operator reported a retry and a stop at two adapter lines.
Both read-only collections found the same 66 sessions and EFI trace.
The old sequence started logging after the entire test, so neither
attach nor radio startup can be accepted from those lines. Ubuntu
recovered with wl connected. The revised trial saves the startup log
before touching the card, saves a clean detach before radio startup,
and bounds driver polling.

On release `fd51feb4c2de0eda`, the Air saved one startup log and a
verified clean detach in `session-a.log`. Six window selections were
translated, one timer reclaimed, zero requests refused and zero bytes
left allocated. The operator saw step 29 after the second attach and
reset. No final log was saved. That step preceded `wlc_init` but had no
matching return marker. Ubuntu reconnected. The next trial checks a
timer escape before probing the card and reports operations within step
29.

Release `0050ef712602d074` passed the timer self-test and saved another
clean attach. The operator saw step 297 on the Air. That marker follows
validation of the first packet mapping, before the rest of the receive
queue is built. No exit log was saved. Ubuntu recovered with wl connected.
The next trial holds the receive producer update inside the adapter,
checks the queue twice and leaves PCI bus mastering disabled. Whether
the controller stalled on queue publication remains unconfirmed. Radio
startup, packet transfers, association and IP remain open.

Release `fdc34130eeb17452` completed radio initialization, reported
power on, two bands and 38 valid channels, shut down and returned. All
256 RX mappings were released. The queue remained unpublished. The
driver requested 0x011f9000 while the card showed producer 0x8000
and idle status 0x20008000. The previous empty-queue check rejected this
combination. A 4096-byte batch implies a base of 0x011f8000. Verify
that inference against the actual base register before allowing DMA.

Release `9402f2086f23ce6e` confirmed the base at 0x011f8000, the idle
position at 0x8000 and all 256 distinct RX buffers on channel 161.
TX queues 0 through 3 were idle. The enable-bit test also flagged RX
positions 2 through 5 (`other_rx=0x3c`). The log did not contain the
full register values. The PCI owner kept mastering off and released
all 256 mappings. Ubuntu reconnected after the automatic return.
The next trial samples the secondary registers twice to distinguish
a uniform all-ones pattern from real activity or inconsistent reads.

Release `146fe8f9c26593c5` confirmed RX1 disabled (control 0x40) and
two identical all-ones readings across all 24 words of RX2 through RX5
without STA writes. PCIe status was 0x11. The Air opened one receive
window on channel 161 and accepted producer 0x9000. The reader went
from idle to active at 0x8000 without advancing (0x10008000), so no
packet reached a completed descriptor. RX reported no error, stopped,
and the PCI owner fenced the card and reserved the exposed pool. All
256 mappings retired and Ubuntu reconnected. The next test requests
beacons while unassociated and checks for valid frame checksums after
the fence. Filtering as the cause of the quiet window is unconfirmed.

Release `c020631f6ca233f0` (source `d1374cebe`, session
`session-000662b4469c3319-00`) received eight broadcast infrastructure
beacons on channel 161. All eight passed independent FCS checks.
MAC control went from 0x40020403 to 0x40120403 and back. RX advanced
to 0x8080 in 2065 polls, MAC interrupt status was 0x8000 and RX interrupt
status was 0x10000. RX stopped without errors, PCI was fenced, the
exposed pool was retained and all 256 mappings retired. Ubuntu returned
with wl connected. This confirms the first physical packet reception.

Release `a600036cabb883bb` (source `498cd2c4f`, session
`session-000662b46f87c7d3-00`) decoded eight of eight verified beacons
on channel 161. Three access points advertised RSN and two visible
ones matched the WPA2 PSK/CCMP policy. None conflicted. The read-only
Wi-Fi service snapshot and removal passed before returning to Ubuntu,
where wl reconnected. Home did not run. The interrupt handler claimed
the event and requested deferred work. Stopping RX reset the hardware
reader from 0xa080 to 0xa000, so processing after stop would lose the
live completion position.

Release `8d81ad8b4f4a19b4` (source `34d00315c`, session
`session-000662b4958ef91f-00`) completed two live interrupt and deferred
processing rounds on channel 161. The card advanced from 0xa000 to
0xa100. The owner verified both eight-packet replenishments and the
producer advanced from 0xb000 to 0xb100. All 272 mappings retired,
with zero transmit mappings and no pending callbacks. Eight of eight
sampled beacons passed FCS and three access points reached the read-only
service snapshot. Ubuntu reconnected after the automatic return.

Release `df18bd916d3f760d` (source `ec026e94e`, session
`session-000662b4bebee50f-00`) completed three live rounds, replenished
24 packets and reused 16. The reader reached 27 completions and the
producer read back 0xb180. At 0.97 seconds the first timer requested
a write to the RX producer at 0x224. The owner blocked the write and
withheld the service snapshot. All 280 mappings retired and Ubuntu
reconnected. This build did not record the requested value.

Release `76caad959d6eb22e` (source `c76592e65`, session
`session-000662b512e77997-00`) processed 40 frames across five rounds
and reused 32 packets. The first timer repeated the published producer
0x0120b280 exactly (readback 0xb280). The owner suppressed the write.
MAC control returned to its original 0x40020403 from 0x40120403,
clearing only the beacon filter. The trial stopped at 0.97 seconds
before wrap. All 296 mappings retired, with no TX mappings or pending
callbacks. Ubuntu reconnected.

Release `80ecf4071a220f9c` (source `c9827ad0d`, session
`session-000662b5c838cdcf-00`) completed a full 1,024-slot receive
circuit and 16 more packets in 32.47 seconds. Across 130 rounds it
reused 1,032 buffers. The driver suppressed all 32 repeated producer
requests and verified 32 beacon filter refreshes. Eight sampled beacons
passed FCS. The service snapshot contained three access points including
two visible WPA2 PSK/CCMP candidates. The provider withdrew, all 1,296
mappings retired with no TX, and Ubuntu reconnected.

Release `b1e37e95695f0198` (source `56305f362`, session
`session-000662b62aed9c59-00`) began on channel 1. Passive mode read
back as enabled and the scan request returned zero. The control word
changed from 0xc0120403 to 0xc4020403, setting WAKE and dropping the
temporary beacon filter. The fixed-channel check rejected this before
the first channel poll. RX stopped and PCI mastering was fenced. The
owner skipped vendor teardown because MAC restoration was unconfirmed,
leaving all 256 mappings in the reserved pool until reboot. No TX
buffers were mapped. Ubuntu reconnected.

Release `aad1843ba451874f` (source `41792e803`, session
`session-000662b64f1bca3e-00`) preserved the wake override, validated
eight individual beacons on channel 1 and reused seven buffers. At
119 ms the second timer encountered a blocked write at TX1 control
(0x240). This image did not record the value. The scan stopped after
one channel. RX stopped, PCI mastering was fenced and the owner removed
its filter while leaving WAKE to STA. All 264 mappings retired with
zero TX mappings. Ubuntu reconnected. Full MAC restoration and passive
discovery did not pass.

Release `51c374672e1982bd` (source `af9e9d7b4`, session
`session-000662b66c5095c7-00`) visited 19 channels in 2.18 seconds.
The first and last observed channels were 1 and 157. STA repeated
77 existing TX control words, with zero suspends or resumes. The
owner processed 93 frames, reused 92 buffers and verified eight beacon
checksums. The scan event reported status 8 (PARTIAL). The old error
check stopped before another channel poll or result retrieval. MAC
control returned to its original value and all 349 mappings retired
without TX. Ubuntu reconnected. No scan list or return to channel 1
was verified.

Release `514a6f6e6174a64c` from `2c1e5fbff` returned to channel 1
after visiting 11 low-band and eight high-band channels. The partial
list held 64 records in 25,480 bytes after one buffer expansion. All 64
passed input checks. The service kept the first 24, all on 2.4 GHz,
including nine visible WPA2 PSK/CCMP candidates. Readback and removal
passed. Both WSEC and wpa_auth were readable. The sup_wpa query returned
-23 (unsupported). The owner released all 369 mappings without TX and
Ubuntu reconnected.

Release `7acf3d4a69caa361` from `93c5b5532` retrieved a partial list
after 20 channel visits. All 64 APs survived readback over three pages,
27 on 2.4 GHz and 37 on 5 GHz. The first page held 13 and 11 respectively,
including all 18 WPA2 PSK/CCMP candidates. The radio confirmed that it
was unassociated before and after applying, reading and restoring WPA2
PSK and AES. All 344 mappings retired, with no TX. Ubuntu reconnected
on its built-in wl interface.

Release `450efac76ddc784c` from `b71bc5b50` integrates main
`4c6372139` with SrvrApps `1de274664`, SrvrUI `4c05fc09c` and
SrvrPorts `6c30b9a75`. The filtered passive scan found one eligible
Home AP after 38 channel visits. The partial wildcard list held 32
APs per band. Both checks of the four empty TX queue heads passed
with at least 16 KiB of descriptor storage per queue. The station
check returned -23 and did not build a join. Its single error field
cannot identify which getter was unsupported. The WPA2 policy and
rollback passed. All 480 RX mappings retired without TX and Ubuntu
reconnected.

Release `019dc0c87d72ef9b` from `2881792cc` identified the unsupported
getter as `cur_etheraddr` (-23). The local STA public interface provided
the same valid station address on all three reads. Infrastructure and
open system authentication read back correctly. The filtered pass made
38 channel visits and found one eligible Home AP. The partial wildcard
pass visited 19 channels and returned 36 APs on 2.4 GHz and 28 on 5 GHz,
including 17 WPA2 PSK/CCMP candidates. The peer and 50-byte join request
matched before and after shutdown. All 464 RX mappings retired, the four
TX queues stayed empty and Ubuntu recovered the built-in interface.

Release `47d589166ea2539e` from `fb57d7b24` passed the held TX trial.
The local STA accepted SET_SSID and immediately proposed a 269-byte
directed probe with a 128-byte hardware header on queue 3. The single
16-byte producer request was intercepted and the hardware stayed idle.
The masked TX head readback was 0x7. Cancellation returned success,
channel 1 and the original security policy were restored and Ubuntu
recovered wl. All 461 RX mappings and the single TX mapping retired.
No outgoing frame was released. The two passive surveys found one
eligible Home peer and a partial list of 64 APs with 15 WPA2 candidates.

Release `9f033c4ca5f882c3` from `c1e998ef7` completed the first native
two-way exchange on the Air. The radio was on channel 161. Queue 3
advanced from 0x4000 to 0x4010 and the reader reached 0x20004010.
Two RX descriptors completed in the reply window. One held an FCS-valid
probe response addressed to this station from the selected AP with the
matching network name and RSN element. The driver cancelled, returned
to channel 1, restored policy and retired all 473 RX and one TX mapping.
Ubuntu recovered wl. No association or key exchange was attempted.

Release `db591ca4e0a81765` from `bd1e473c5` received a matching Home
probe reply. Two probes were published and consumed on queue 3, including
a separate TX completion interrupt. At poll 80 the guarded timer proposed
a 169-byte authentication request. The owner rejected it at frame check
5 before publication (refusal 12 at 0x2c4). Its 128-byte hardware header
left 41 bytes where the validator required exactly 30. The log does not
identify the extra bytes. No authentication or association request was
sent. Cancellation and policy rollback were incomplete and MAC control
still differed by WAKE and GMODE. RX stopped, PCI was fenced, all 475 RX
and three TX mappings retired, and Ubuntu recovered wl.

Release `6854865c02ce723c` from `2def7978d` confirmed the 11-byte
Broadcom v2 element at poll 80. After two completed probes and one
matching response, the channel check blocked authentication before TX.
The idle radio reported 155 after probing on 161. The center alone
cannot distinguish the four possible 80 MHz primary channels. Policy
restoration was incomplete. RX stopped, PCI was fenced, all 480 RX and
three TX mappings retired, and Ubuntu recovered wl.

Release `5bfbe2ccccbd1e13` from `b13fc03b7` stopped at receive gate
1 before PCI bus mastering. All 256 staged buffers verified, the idle
reader matched the producer at 0xc000 and the four TX engines were
enabled. The STA allocator reported six coherent allocations. The gate
required seven, counting even allocations subsequently freed. This log
cannot distinguish live allocations from retries. All 256 mappings
retired, no TX was mapped and Ubuntu recovered wl.

Release `e324346f83ed49d9` from `ec3d50a6d` verified six live coherent
allocations, zero prior frees, four independent empty TX heads and six
final frees. The scan and both directed probes ran. The selected peer
reported `0xe39b` in the survey and primary 161 with center 155 in the
matching reply. At poll 80 the idle radio reported 155, but the STA
chanspec query returned `0x1001`, consistent with startup channel 1.
The authentication request stayed held. Cancellation and policy
restoration succeeded, RX stopped, PCI was fenced and all 468 RX and
three TX mappings retired. Ubuntu recovered wl.

Release `fe1e14349ffa1e00` from `f0bde3eb0` reached the first
verified Air association. The initial probe header reported `0xd0a1`
and 145 bytes. Two probes, one open system authentication request and
one association request completed. Both responses had status zero,
and GET_BSSID matched the selected peer. Both wide transmissions
passed the channel checks with the STA setting still at `0x1001`.

At poll 97 STA proposed a 154-byte disassociation on queue 3. Frame
check 5 refused the proposal at 0x2c4 before publication. This build
required reason 3 even for disassociation. The log does not distinguish
a reason mismatch from a peer address mismatch. Disconnected readback
and policy and MAC restoration were incomplete. No EAPOL was delivered
before cancellation. RX stopped, PCI was fenced, all 457 RX and five
TX mappings retired and Ubuntu recovered wl.

Release `79120218b86f4a12` from `7295dbfde` passed association and
disconnect. The Air found 64 networks in a partial scan, including 14
WPA2 candidates. Two probes, open system authentication, association
and disassociation all completed. The peer sent a well-formed first
WPA2 message at listen poll 40. The Air sent no WPA2 response.
Disassociation used reason 8 with both peer addresses verified. STA
released the packet at drain poll 44 before retuning. The BSSID cleared,
the station address, policy and channel 1 returned, and all 479 RX and
five TX mappings retired. Ubuntu recovered the built-in radio.

Release `cab56e525173488f` from `481c0dd1a` exercised the local password
prompt and SrvrOS supplicant. STA reports unsupported for `sup_wpa`.
The Air associated, accepted message 1 and built message 2. During
submission STA queued a 33-byte action frame (0xd0) on queue 3 first.
The gate rejected it at stage 8. The next 283-byte mapping was refused
with the previous descriptor still held. Only the four earlier management
frames reached the radio. This run cannot establish password validity.
Disconnect and policy restoration were unconfirmed. SrvrOS cleared the
proof state, stopped RX, fenced PCI and retired 491 RX and five TX
mappings. Ubuntu recovered wl on 5805 MHz.

Release `b81a19e182009b55` from `c48610c6c` tried to suppress automatic
block-ack setup. Both `ampdu_tx` and `ampdu_manual_mode` returned
unsupported (-23) on the Air. Startup stopped before radio up or PCI
bus mastering. There were zero mappings, zero transmissions and a
clean detach. SrvrOS cleared the proof state. Ubuntu recovered wl on
5805 MHz. This run did not test the password.

Release `ca552a32653bf149` from `58b60da42` confirmed the extra
action frame was an immediate ADDBA request. The Air associated,
received WPA2 message 1 and transmitted the ADDBA request and the
155-byte QoS message 2 on queue 3. Both used traffic identifier 7.
The requested block-ack window was 64. The hardware reader advanced
over all six transmissions. The first interrupt after message 2
triggered a 148-byte mapping request, refused before publication.
The length fits a Block Ack Request (BAR). The log cannot establish
its contents. WPA2 message 3, in-session release, disconnect and
policy restoration remain unconfirmed. The driver cleared the proof
state, stopped RX, fenced PCI and retired all 482 RX and six TX
mappings. Ubuntu recovered wl on 5805 MHz.

Release `1a168006ff50b42a` from `7d7fd4299` verified the peer's
ADDBA response with a 64-frame window. The following request was a
compressed BAR advancing by one. All seven frames completed and were
released, including the QoS WPA2 message 2 and the BAR. In 7,717 polls
the STA Ethernet callback delivered no message 3. The earlier build
cannot distinguish a missing response from one filtered by STA or
establish password validity. The Air confirmed disconnected state
without transmitting a departure. Policy, station and channel were
restored. RX stopped, PCI was fenced and 777 RX and seven TX mappings
retired with no refusals. Ubuntu recovered wl on 5805 MHz.

Release `00eb07efd9ede937` from `dbd4bd53a` verified WPA2 message 3
on the Air. The station RSNE was 22 bytes but differed from the old
default. Message 2 used the actual association RSNE. Both the native
receive path and STA delivered the same third message within two polls.
The supplicant verified its MIC, replay counter, nonce and wrapped key
data. All eight transmissions were released, including one BAR and a
reason 8 disassociation. The policy was restored, all 473 RX and eight
TX mappings retired and Ubuntu recovered wl. This build erased its
handshake state without exporting keys or sending message 4.

Release `78317b86da92d14c` from `5872d5b09` completed the local
four-way handshake on the Air. The 133-byte QoS message 4 used queue 3
and was released before software CCMP activation. The Air observed no
protected frame in 4,000 polls and no repeat of message 3. Encrypted
traffic and acceptance by the AP remain unverified. The driver removed
the keys, disconnected with reason 8, restored policy and retired 640
RX and nine TX mappings. Ubuntu returned with wl present.

Release `708242dbb8cb1aef` from `164e7a310` deferred network selection
until CCMP activation. The two-minute input window elapsed after clean
attach. The Air returned to Ubuntu before WPA2 or DHCP started.

Release `6ab9b2edac7730ad` from `ee77140fb` passed the isolated
[automatic input](../testing.md#air-bcm4360-wpa2-peer-verification) and
encrypted DHCP trial. The Air consumed the wrapped input before radio
startup. The read-only return mount confirmed removal. WPA2 completed,
then the SrvrOS DHCP client sent two Discovers, accepted an Offer, sent
one Request and accepted the ACK. Six protected frames decrypted and two
were delivered to DHCP. The driver released all three data transmissions,
cleared the IPv4 configuration, retired the provider, erased the keys
and disconnected. All 723 RX and 12 TX mappings were released. Ubuntu
recovered the wl interface. This trial did not exercise DNS or HTTP.

Release `6f891ff67f68ccd2` from `f40f5fe84` repeated automatic input,
WPA2 and encrypted DHCP. The client sent one Discover and one Request.
The radio released the protected ARP request for the gateway. Before
an ARP reply reached the stack, STA proposed another transmission during
receive service. The queue guard refused it with code 12 and detail 161.
No DNS query went out. The provider retired and keys were removed, but
local IPv4 cleanup and disconnect were unconfirmed. The radio was fenced
with two packets still charged. All 553 RX and 11 TX mappings were
unmapped. Ubuntu regained the wl interface. USB input removal and the
single matching return session were verified.

Release `6ae876bd17ecb571` from `afaaf6b22` identified a peer-initiated
Block Ack request for TID 0 with a 64-frame limit and a 161-byte ADDBA
response proposal. The proposal was mapped, but the queue guard refused
the write at offset `0x244` (FIFO 1) before validating or publishing the
response. This time it happened after one Discover, before any Offer.
DNS never started. The IPv4 state was clear and the provider retired.
There was no lease to clear, so hardware cleanup of a configured lease
after a fault remains unverified. Disconnect was unconfirmed. All 687 RX
and 10 TX mappings were retired, with one packet still charged at the
fence. Ubuntu recovered the wl interface and confirmed removal of the
wrapped input. Eight protected candidates were seen and four checked.
These counts cannot identify the contents of the unchecked frames.

Release `235084888b82bc33` from `f68db8bd9` completed the first protected
DNS lookup on the Air. The AP requested immediate Block Ack on TID 0.
The 161-byte response used FIFO 1, passed all six checks and was
released with a window of 64. All four protected transmissions on queue
3 were released. Six frames authenticated, four reached the stack, and
the receive queue peaked at two with no drops or pending frames.

One Discover and Request produced a matching Offer and ACK. The client
configured IPv4, resolved the gateway MAC and received an answer for
`example.com` on the first query. It cleared IPv4, retired the provider,
erased keys and confirmed disconnect with reason 8. All 545 RX and 14 TX
mappings were released with no outstanding packets or allocations.
Ubuntu recovered wl and confirmed removal of the wrapped input.

Release `62690e5383c4ee23` from `c04d923ff` received HTTP 200 from
the first GET over the internal radio. The boot client completed WPA2,
DHCP, gateway ARP and DNS, then sent a SYN, two ACKs, the GET and a
final reset on a single TCP connection. Three TCP segments reached the
stack. The AP requested immediate Block Ack on TID 0 and the response
was released on FIFO 1. All nine protected transmissions completed.
Of 12 protected candidates, 11 authenticated and seven reached the stack.
The FIFO peaked at one with no drops. IPv4 was cleared, keys erased and
disconnect confirmed. All 609 RX and 19 TX mappings were released, with
no packets or allocations left. Ubuntu recovered wl and confirmed
removal of the temporary credential record.

Release `e746ab4c333f2801` from `3a7776e14` stopped during DNS before
the scheduled network worker started. WPA2, DHCP and gateway ARP passed.
All four protected transmissions were released. The driver rejected a
receive update at service gate 2. The reader, consumption and refill
counts all stood at 256 with 246 rounds, 247 refill requests and an
unchanged full producer matching the hardware readback. The client
cleared IPv4 and retired the provider. The radio was fenced with all
512 RX and 13 TX mappings released. One packet and 538 allocated bytes
remained charged at the fence. Disconnect was unconfirmed. Ubuntu
recovered wl and confirmed removal of the wrapped input.

A simulated TX completion with a repeated receive request before the
DNS reply reproduced the stage 8 fault and refusal detail `0x505`.
Release `db5557d0137ff212` from `076e50308` passed the
[scheduled TCP trial](../testing.md#air-bcm4360-scheduled-tcp) on the Air.
The card consumed and refilled 386 RX descriptors in 321 rounds with
zero idle repeats. Suppression remains model-tested. WPA2, DHCP, gateway
ARP and DNS succeeded. A separate worker delivered all three TCP
segments in 35 turns and received HTTP 200 from one GET. All nine
protected sends completed. The worker stopped, IPv4 cleared, the
provider retired and the client erased the keys and confirmed disconnect.
All 642 RX and 19 TX mappings were released with no packets or allocation
left. Ubuntu recovered wl and the wrapped input was gone.

Release `f780825caf7cb33d` from `57b195dfd` stopped before radio startup
in the [automated Home cycle](../testing.md#air-bcm4360-home-cycle).
The attach checkpoint passed and init became ready. The display reserved
its backing but stopped at step 6 and fell back to the framebuffer. Home
requires native presentation for this check. No Settings process, Wi-Fi
provider, association or RX/TX mappings followed. The input was removed,
the proof erased, the PCI owner retired and Ubuntu recovered wl.

The display was idle and accessible after the refused claim. A shared
reader such as a deferred console paint can produce that sequence. The
log cannot identify the reader.

Release `430c76454bb6a347` from `65092f91a` drained the console after
init. Home opened Settings on the Air display with zero claim retries.
Four frames and the return flip retired, the original surface was
restored, and the display closed without a fault. Settings reached
phase 0 only. The radio checked all 256 RX buffers but refused before
bus mastering or queue publication. It reported code 12, detail
`0x220` during cleanup. The failed STA session recorded 256 active
software mappings, zero TX and zero unmaps. The outer PCI owner retired
with no DMA grant. Ubuntu recovered wl and confirmed input removal.

The grant repeated a sole-kernel-root assertion after Home created user
roots. The host model had always returned true for that assertion.

Release `3a1234021e91c4ff` from `1e12fb29d` passed the first automated
[Home cycle](../testing.md#air-bcm4360-home-cycle). Both runtime DMA
checks covered the tagged pool and all 520 BAR pages. Settings progressed
from zero adapters to one selectable row. Home connected, received an
address and resolved the HTTP target. The independent worker delivered
three TCP segments in 147 turns and the GET returned HTTP 200. All nine
protected TX frames completed. Home requested Disconnect and closed
Settings. The driver stopped the worker, cleared IPv4 and retired the
provider, erased the keys and confirmed disassociation. All 826 RX and
19 TX mappings retired. The desktop presented 62 frames and restored the
original surface. Ubuntu recovered wl and confirmed removal of the input.

The operator saw a blank list until touching the trackpad. The log has
130 contact reports, zero button reports and an 8.79 s receive window
including both surveys and the network test. Settings read a row before
the directed probe. These records do not time the first contact against
the row. The radio polled both surveys with little scheduling time for
Home and published no adapter until it had verified the peer.

The scan progress change covers the Wi-Fi snapshot ABI, service, private radio, deskd
check, SrvrApps Settings and return checks. Pair SrvrApps `861e6ebfb`
with SrvrUI `4c05fc09c` and SrvrPorts `6c30b9a75`. The 640×400 and
760×500 host fixtures and disposable 1024×768 and 1280×800 guests
updated without input. Both guests used a synthetic adapter for the
Settings check and redrew the scanning state 20 times before the row
appeared.

Release `3054c89f83dad7ce` from `f599a84f0` passed on the Air. Startup
and both surveys took 9.29 seconds. Home got 113 scheduler turns and
sampled the scanning adapter 66 times. Settings drew the scanning state
31 times, received the verified row and drew Connected twice. The
trackpad recorded zero contacts and zero button presses. The worker
delivered four TCP segments in 247 turns and HTTP returned 200. All ten
protected transmissions completed. The system disconnected, reaped
Settings, removed the provider and retired 1,126 RX and 20 TX mappings.
The native presenter submitted 35 frames and restored the display.
Ubuntu recovered wl and confirmed input removal.

Release `abd2dc0b8789b62a` from `6f80d512e` passed the
[three-request check](../testing.md#air-bcm4360-repeated-http).
Home started and scanned in 6.97 seconds with no trackpad reports.
Settings drew the scanning state 23 times and Connected five times.
One association and lease supported three TCP flows in 3.52 seconds.
The final status was HTTP 200. The worker delivered ten segments in
556 turns. All 20 protected transmissions completed. No RX frames
were dropped and no redundant refill was requested. After Disconnect
the driver released 1,638 RX and 30 TX mappings and restored the
display after 30 frames. Ubuntu recovered wl and verified input removal.

Release `b747645550b92a84` from `622a4768f` passed
[two cycles in one Home session](../testing.md#air-bcm4360-reconnect).
Home connected, disconnected, rejected the old selection and reconnected
with a new station challenge and a fresh DMA pool. The same network
worker served both leases. Each series completed three kernel requests,
ended with HTTP 200 and transferred ten TCP segments. Both cycles
released all 20 protected transmissions. The first retired 1,831 DMA
mappings and the second retired 1,875. Settings recorded 24 scanning
draws, ten connected draws and zero client errors. No trackpad reports
were recorded. The display restored after 31 frames and Ubuntu recovered
wl and verified input removal.

Release `5cb1f85fce7043ff` from `c3d88554f` passed
[userspace traffic](../testing.md#air-bcm4360-userspace-client) in both
generations. Each client resolved example.com, saw HTTP 200, read body
data through EOF and closed its socket. The worker delivered six packets
per cycle. Both cycles released all 11 protected sends. On reconnect a
sealed send queued behind its predecessor. No receive frames dropped
in that cycle. The driver retired 1,752 mappings on the first disconnect
and 1,848 on the second. Settings drew 22 scanning frames and ten
connected frames without trackpad input. The display restored after
31 frames. Ubuntu recovered wl and confirmed input removal.

Release `a1e4449ffa4211cd` from `6bf53e5b7` passed
[sustained application traffic and file operations](../testing.md#air-bcm4360-sustained-application-traffic).
Seven GETs completed on one lease over 31.28 seconds and an eighth on
reconnect. Each returned HTTP 200 with data, EOF, a closed TCP slot
and a verified file. Ubuntu independently verified all eight 4 KiB
files on remount. The same worker delivered 52 then seven Ethernet
frames. The two sessions released 57 and 11 protected sends and retired
6,611 and 1,493 DMA mappings. Settings showed scan progress and the
display restored after 62 frames without trackpad input. Ubuntu recovered
wl and verified input removal.

Release `54050619d260c72d` from `108724b9e` passed
[desktop supervision and DMA reuse](../testing.md#air-bcm4360-desktop-supervision-and-dma-reuse).
Home launched and reaped both clients. All eight GETs returned HTTP
200 with file readback. The first client ran for 31.35 seconds. One
4 MiB allocation served both associations, with one reuse and two
verified scrubs. The same worker delivered 40 then seven packets.
The radio released 55 then 11 protected sends and retired 6,672 then
793 mappings. The display restored after 62 frames without trackpad
input. Ubuntu recovered wl, verified all eight samples and confirmed
the temporary input was removed.

Release `f60154db40e9d27c` completed six HTTP and file checks and
353 of 354 gateway echoes. A 148-byte unsolicited STA proposal stopped
the run after 401 completed data sends, before a transmit wrap. Its
length fits a Block Ack Request but the old receipt cannot prove that.
DMA was fenced with zero mappings left and two packets outstanding.

Release `4bdbeb47568336ea` from `33f88784c` passed
[transmit ring wrap](../testing.md#air-bcm4360-transmit-ring-wrap).
All 1,040 gateway replies arrived in 58.57 seconds. Queue 3 completed
1,110 descriptors on 1,024 slots with one wrap and 1,100 data buffer
reuses. Both connections completed with the same worker, retiring
22,457 and 874 DMA mappings. Seven HTTP 200 responses took 85.92 seconds
and the eighth completed on reconnect. Ubuntu verified all eight files,
wl recovery and temporary input removal. The display restored after 118
frames. No live recovery BAR was needed on either connection. That path
has host coverage only.

Release `b38230ae73ee5f86` from `960f7ece1` ran the
[radio controller](../testing.md#air-bcm4360-radio-controller) separately
from the foreground and packet worker. It completed six GETs and files,
622 of 623 gateway replies and one verified data-phase BAR on queue 3.
A second 148-byte proposal arrived before the pump recorded that BAR's
release. The driver refused it and did not reconnect. The worker stopped,
network configuration cleared, and 16,896 DMA mappings retired, with
two packet allocations outstanding. Home exited with status 1. Ubuntu
verified all six files, input removal and wl recovery.

Release `fcf60340888daada` from `755ba6858` passed both connections
with the dedicated controller and a separate packet worker. The first
lease sent and released a live data-phase BAR. Neither connection needed
an overlapping retry. The host covers that timing case. All 1,040
gateway replies arrived in 58.66 seconds, queue 3 wrapped once, and
1,096 TX buffers were reused. The same worker delivered 1,096 then eight
packets. All 21,961 and 878 DMA mappings retired, the pool was scrubbed
twice, and Home restored the display after 119 frames. Ubuntu recovered
wl and verified all eight files and temporary input removal.

Release `c7dcda81bd5b6e3c` passed three connections on the same worker.
Home ran seven HTTP transfers, disconnected, held a second connection
idle for two seconds and reconnected for the eighth file. Ubuntu verified
all eight files and recovered wl. The gateway answered 1,040 of 1,041
requests. All 19,418, 882 and 719 DMA mappings retired across the three
leases. The pool was scrubbed after each lease.

Release `60dcbbb7e10bc45b` from `706a4e237` passed passive discovery
and delayed Connect. The first scan used zero TX mappings, retired 410
RX mappings and waited 3.143 seconds before Connect. The new attach
associated and completed WPA2. DHCP expired after two Discovers and
two seconds. Four protected frames decrypted but none reached DHCP.
No Offer, worker or HTTP transfer followed. The cause of the missing
Offer is unknown. The Air left the network, retired all 881 mappings,
scrubbed the pool a second time, removed the row and restored the display.
Ubuntu recovered wl and verified temporary input removal. This run failed.

Release `fe1122183e708658` from `deb007200` passed. The passive survey
retired 420 mappings and waited 3.012 seconds with TX disabled. All three
connections received an address on the first attempt in 213, 140 and
220 ms. This confirms the normal DHCP path. Backoff remains host-tested.
All 1,040 gateway requests received replies and the eight HTTP samples
matched on USB. The 1,024-slot TX queue wrapped and reused 1,095 buffers.
The three leases retired 19,036, 929 and 847 DMA mappings. The display
returned after 135 frames, the temporary input was removed and Ubuntu
recovered wl.

At 5c9271b11 the unattended Home run obtained three leases on the first
attempt, received 1040 of 1040 replies over 58.33 seconds, matched eight
4096-byte samples and exited connected. The worker stopped, keys cleared
and display returned after 134 frames. Interactive Settings then connected
and disconnected once. DHCP took 136726 us without retry. The display
returned after 725 frames. The operator reported severe lag while connecting.

At 41f037066 all three connections worked in one Home session. Verified
1040 gateway replies in 1041 attempts, eight HTTP 200 responses and eight
matching file samples. The last connected exit stopped the worker, scrubbed
the pool and restored the display after 130 frames. Ubuntu recovered wl.
Each Connect yielded 685 times while scanning with peak scan work of
5.9 to 6.4 ms. Setup took 87 ms, scans 6.85 s and joining 151 to 157 ms.
The first two leases retried Request once. DHCP took 1160, 1155 and 126 ms.
Home loop gaps peaked at 234, 196 and 187 ms including idle GUI sleeps.

At a0fbcd1a9 the first connection presented 544 frames in 9.261 s
(58.7 fps, three gaps over 50 ms, maximum 79.6 ms). Guarded startup
took 56.7 ms and the directed probe took 60.9 ms. Seven HTTP transfers
and file checks completed. The second attempt presented 410 frames in
6.973 s (58.8 fps, two gaps over 50 ms, maximum 92.9 ms). It captured
two frames after probe TX with zero probe responses. No authentication
or DHCP followed. This run failed. The radio stopped with 491 mappings
retired, three pool scrubs and the display released. Ubuntu recovered wl.

Release `d77c5f1c55dd863a` at `403e3a30d` passed all three unattended
Home connections using the internal BCM4360. Each received an address
on the first attempt. The probe finished in 8, 8 and 16 polls respectively.
No silent probe occurred. Recovery from a lost reply remains host-tested.

| Connect | Probe | Surveys | Total | Presented frames | Average fps | Longest interval |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| First | 2.55 ms | 6.72 s | 7.15 s | 422 | 58.9 | 78.5 ms |
| Idle lease | 2.55 ms | 6.77 s | 7.24 s | 429 | 59.1 | 73.4 ms |
| Final | 4.55 ms | 8.47 s | 8.95 s | 529 | 59.0 | 78.6 ms |

Each connection still had two intervals over 50 ms. The longest began
45 to 60 ms after the request, overlapping the 56.6 ms guarded radio
startup. The moving indicator exercises presentation during Connect.

The Air received 1040 gateway replies in 1043 attempts. All eight HTTP
transfers returned 200 and all eight 4096-byte files matched on remount.
The three leases retired 22516, 1030 and 950 DMA mappings. Exiting Home
while connected stopped the worker, cleared the address, removed the
provider and released the display after 1504 frames. Four pool scrubs,
input removal, recovery hashes and Ubuntu wl recovery were verified.

Interactive release `3e8e5e8c6dbb0150` at `3d8e41379` used the same
kernel, initramfs and loader. In session `session-000662de2500ed52-00`
the operator reported smooth desktop interaction while connecting in
Settings and stopped after Disconnect. The single connection took 7.169 s,
including 6.687 s for two surveys, 159 ms for the link and 204 ms for
DHCP. The probe completed in eight polls without retry. Teardown retired
928 mappings and scrubbed the pool twice. Home exited disconnected and
restored the display after 887 frames. Input removal, recovery hashes
and Ubuntu wl recovery passed. Reconnect and connected exit were tested
in the unattended run above.

### Integration scope

The Air branch incorporated `main` at `63604478e` in `cb0d4b10f`.
Staging rejects the Air7,1 and mixed radio options. The Air7,2 radio
requires an exact board match from every supplied SMBIOS entry. The
desktop suite also exposed a GCC warning in the shared getcwd syscall.
Commit `14cf947d2` passes NULL for its unused input path.

Tested `14cf947d2` with SrvrApps `861e6ebfb`, SrvrUI `4c05fc09c`
and SrvrPorts `a38f4d527`. All 388 boot tests and 487 Broadcom cases
passed, including sanitizer and Zig runs of the Broadcom cases. The
desktop suite, process tests and both exact Q35 boot paths passed.

Release `277e9ae843a6e778`, session `session-000662de965f7184-00`,
passed the unattended Home test on the 2017 Air. All three connections
received a probe reply in eight polls and a DHCP lease on the first
attempt. Recovery from a silent probe still has host coverage only.

| Connect | Surveys | Total | Presented frames | Average fps | Longest interval |
| --- | ---: | ---: | ---: | ---: | ---: |
| First | 6.75 s | 7.24 s | 432 | 59.1 | 73.6 ms |
| Idle lease | 6.67 s | 7.12 s | 424 | 58.9 | 73.5 ms |
| Final | 6.74 s | 7.24 s | 431 | 59.1 | 73.5 ms |

Each connection had two frame intervals over 50 ms. The longest
overlapped radio startup. These measurements cover the moving indicator.
The manual smoothness report above belongs to the earlier build.

The gateway answered 1040 of 1042 requests. Seven HTTP transfers before
disconnect and one after reconnect returned 200. All eight 4096-byte
files matched on USB remount. The middle connection stayed idle for
2.01 s. The three leases retired 19224, 1028 and 918 DMA mappings.
Home exited while connected, stopped the worker, cleared the address,
retired the provider and restored the display after 1419 frames.
The verifier confirmed four pool scrubs, removal of the automatic input,
all 14 saved hashes and the recovery image. Ubuntu brought the internal
wireless interface back up with wl.

Acceptance covers the opt-in image and one configured WPA2 peer on
this Air. The generic image does not include the private STA object.

## USB hot-plug and removable media

Branch `device/macbookair7-2/usb-hotplug` starts from `c8f4ee4d8` and pairs
SrvrApps `aaa09fe7f700710c5e982d4b8186644086b97d5c` with unchanged SrvrUI
`4c05fc09c` and SrvrPorts `6c30b9a75`. The scope includes xHCI ownership,
block retirement, exFAT, the volume syscall and Files. The Edimax radio
keeps its own port and replacement policy. PR #590 remains independent.

[QEMU checks](../testing.md#usb-hot-plug-and-files) passed 35 direct-port
cycles with 105 attachments, 421 command completions and zero mismatches.
Two downstream cycles and nested-hub keyboard replacement passed. Files
created a folder, ejected the drive, reopened the folder listing on a new
insertion and returned Home on unexpected removal. The disk checked clean.
Interrupting a read returned an error. Interrupting a separate write left
the scratch disk read-only at the next mount. Unformatted media was unchanged.
Host checks passed xHCI, keyboard, Files, file service, USB storage, claims,
exFAT retirement, failed flush, stale eject and 128 descriptor reuse cycles.

The physical return for `162048191c65518a` (source `e96c6fcd7`) verified
five archived hashes and one completed Home session. The exit snapshot
retained a safe eject of `/usb2`, 54 keyboard reports and 1,445 mouse
reports. It is a bounded tail and does not establish two complete cycles.
The operator confirmed storage and keyboard operation. The mouse moved
horizontally and drifted upward. Motion is not accepted. The follow-up on
this branch covers relative HID report decoding, axis validation and
retaining summary counts when the session log rolls over.

Ubuntu identified the external mouse as YSPRINGTECH `10c4:0005`. Its
64-byte HID descriptor specifies buttons, two little-endian signed 16-bit
deltas and a wheel. Reading the high byte of X as Y would move the pointer
up one step for each small leftward movement. The new xHCI path selects
report protocol for a supported relative mouse layout. Unsupported boot
mouse layouts retain boot protocol. The model uses the captured configuration
and report descriptors with synthetic motion. It passed signed 16-bit
motion without cross-axis drift, packed 12-bit motion with a report ID,
truncated input rejection and boot fallback. QEMU confirmed all four
directions over three direct and two hub connections using an 8-bit mouse.
The physical retest on `d17de93064cc2c06` (source `74a46221a`) verified
five archived hashes, one clean Home exit and safe ejection of both
insertions. The operator confirmed correct flash drive and pointer operation.
The mouse remained attached through exit. The earlier two-cycle input
checklist was incomplete. The USB mouse driver now maps signed
Wheel and AC Pan fields to the existing 48-pixel desktop step, with positive
viewport coordinates right and down. Boot fallback retains motion and
buttons only. For a wheel check leave the mouse attached, open SrvrOS Help,
choose Keyboard shortcuts in Topics and scroll the document down and up.
Check the wheel receipt and Help offsets in the saved exit log alongside
the operator's observations. The captured mouse fixture passed signed
wheel and stationary input tests. QEMU passed both wheel directions over
three direct and two downstream connections. Help scrolled 0, 48, 96,
48 and 0 pixels before and after mouse replacement. The two final screen
captures matched the initial capture byte for byte.

Release `c7f76189dea11e04` (source `d78e24ddb`) passed two Home sessions
on each Q35 boot path. On the Air, all five archived hashes matched and
Home exited cleanly. The mouse on port 1 reported both directions on its
8-bit wheel. The operator confirmed good scrolling in both Text and
Settings, including comfortable movement in both directions with the
pointer stationary in Settings. This accepts vertical wheel input
on the Air with the YSPRINGTECH mouse. The automated Help check remains
incomplete for this boot because the session did not record the Keyboard
shortcuts page or its offsets.

Separate QEMU checks used the Devices page in Settings and a 200-line
document in Text. One notch moved each viewport 48 pixels. Reversing
the wheel restored the original pixels in both sampled content areas.

Use the ordinary desktop release without
an Edimax package and the additional `--usb-hotplug` release check. Leave
the workspace attached. In the other port browse a backed-up exFAT spare,
eject and wait for **Safe to remove**. Repeat. Next test an external keyboard
by typing in Text. Move the mouse left, right, up and down independently,
then drag a window in a circle. Unplug each device after use and repeat.
The removal receipts count accepted reports without logging keys or motion.
Save the session with Control + Option + Escape and reboot after the log saves.

## Edimax USB Wi-Fi on Air Home

Branch `device/macbookair7-2/edimax-home` starts at `f5ddb4e9a`. On the
reference Air, Ubuntu reports a directly attached Edimax `7392:a711`
revision `0100` at high speed on root port 1 and the workspace on port 2.
The installed firmware and upstream license match the package pins.
This branch reuses the [native MT7610 provider](../usb-wifi.md) and the
ordinary Home display lifetime. The Pro's multi-adapter selection in PR 590
remains separate.

The directly attached Edimax passed two Settings cycles after both a
[cold start](#cold-acceptance-and-warm-mac-initialization) and a
[warm restart from Ubuntu](#warm-wpa2-and-reconnect). Ordinary Home also
[reconnected automatically](#live-edimax-removal-and-automatic-recovery)
after removal on the second connection and reinsertion on the same port.
These results cover the packaged Air Home image on channel 161 with a session-only
password. The internal radio and other networks remain unverified.

### First physical Wi-Fi connection

Release `77eba932aa0484a7` from `a4eefefb6` used Apps `c2cc1dc`, UI
`4c05fc0` and Ports `6c30b9a`. The warm session `0006628d2d33946e-00`
read MCU status 1 and correctly refused cold upload. The identical image
after shutdown and adapter power removal produced session
`0006628d4820201a-00`. All six firmware chunks transferred. Settings
queued Connect and Disconnect for generation 1. WPA2, DHCP, gateway
ping and DNS succeeded. The provider completed 11 submissions with no
pending request or provider fault and retired safely. The display retired
969 presentations including handback for 968 frames. Ubuntu returned with
the previous recovery payload intact and no pending one-shot.

The operator stopped after one cycle on this release. A later build
demonstrated [reconnect](#first-physical-reconnect).

### Connect failure after Ubuntu restart

Release `df4286b0e2b33ec3` from `0da14053b` added startup with an already
running MCU and offline Home notices. Sessions `0006628ec59577d9-00` and
`0006628ec942f12a-00` both saved a startup snapshot with the Edimax detected.
The operator saw the console after clicking Connect and manually reset each
time. Neither session saved an exit snapshot. The firmware mode, failing
connection step, teardown and display handback remain unknown. Ubuntu
returned with recovery `ae7b5048c0683033` intact and no pending one-shot.

The host model reproduced the stop after an authentication timeout, an
authentication rejection, a missing third WPA2 message and a rejected third
message. In all four cases both endpoints had stopped and the original
adapter state was restored. The new [cleanup path](../usb-wifi.md) returned
each case to offline Home with a failed connection. The model also verified
second-connection failure and retained USB ownership after a failed outer
restore. These cases do not identify the cause of either physical stop.

### Warm clock and stop screen

Release `e6f460555036c72e` from `449813078` produced two sessions.
In `0006628f3a13dd6a-00`, the resident MCU passed startup and replied to
the native commands with zero firmware chunks uploaded. Radio reset and
the first two initialization batches completed. The clock check refused
PBF `0x80c00` at read 3 without writing. The cold boot had changed
`0x80000` to exactly that value. Home opened offline and released the
display after 483 frames. No Settings connection was attempted there.

The operator reached Settings on `0006628f3cfaf899-00` and saw the console
after Connect. The photographed session and timestamp (8,685,109 µs) match
the final line of that session's boot snapshot. There is no exit snapshot.
The photo shows the previous contents of the firmware surface. It cannot
identify the firmware mode, failing protocol step or USB retirement state.

The new path accepts an already enabled PBF clock only in the verified
Air resident startup path. It reads back the clock independently and
rechecks the idle MAC. On a terminal USB hold, the Air ends presentation
without scheduling device callbacks, closes the display lease and checks
console access before drawing the cached diagnostics. A failed handback
still forbids drawing. The USB owner remains held.

### First physical reconnect

Release `ad9d6eb0e1b14c5d` from `90a7e2209` produced two sessions. The
operator saw a console stop on `0006628f893c23a9-00`. Only the initial
snapshot survived. It confirms USB detection but cannot establish the
firmware mode or the cause of the stop.

Session `0006628f8cb60a6c-00` uploaded all six firmware chunks from cold.
Settings connected twice in one Home session. Both epochs completed WPA2,
DHCP, gateway ping and DNS. All 19 submissions completed with no reported
provider or DMA faults. Both epochs sent Leave and erased keys. The
operator clicked Disconnect twice. Only the first command appears in the
log. Home exit closed the second connection and released the display
after 970 frames. This run established reconnect only.

For the attended Home launch, `deskd` records up to 32 button presses,
releases or cancellations delivered to Settings, with focus and tick.
No pointer positions, keyboard input or packet contents are included.
These records establish delivery to a window. A `wifi-ui-command` record
is still required to establish a Settings action.

### Handling a failed address request

The host model reproduced a separate USB hold by withholding DHCP ACK
after successful WPA2. The old path finished the network probe without
disconnecting its scope. This is a possible failure mode on the Air.
There is no physical evidence identifying the console stop as DHCP.

Home can retry a settled DHCP Request once after 250 ms within the
existing two-second budget. A timeout, polling limit or server NAK can
close a worker-free scope after transport and ownership checks. The
driver still requires Leave, key erasure, endpoint restoration, DMA
retirement, provider detach and parent restoration. This ends the
attempt with Connection failed. It never counts as a completed cycle
or authorizes another attachment. If the driver retains USB, the stop
screen reports firmware mode and the last connection stage from memory.

### Cold acceptance and warm MAC initialization

Release `d85f6363098bf24e` from `d37f0961d` produced three sessions.

- On `000662a06b2bb07f-00`, the resident MCU replied without reset or
  upload. The radio reset, retained packet-buffer clock and baseband
  readiness checks passed. The MAC routing step refused before submission.
  Registers `0x080c` and `0x0230` already read `0x03ff0223` and
  `0x00041201`. These are the exact readbacks from a cold initialization.
  Offline Home returned after 796 frames. No Wi-Fi command was issued.
- The operator powered off `000662a06dce98eb-00` manually. Only the boot
  snapshot survived. The firmware mode and connection result are unknown.
- On `000662a07026913b-00`, the cold upload completed all six chunks.
  Settings issued both Connect and both Disconnect commands. Both epochs
  completed WPA2, DHCP, gateway ping and DNS. All ten submissions completed,
  both key sets were erased and the provider retired. Native display
  handback followed 493 frames. Ubuntu recovered with no pending one-shot
  and recovery `ae7b5048c0683033` intact.

Release `e73759f50439938d` from `2d6afde65` reached the next command
in session `000662a0ac71bfde-00`. With the adapter attached, the resident
MCU and retained clock checks passed. Sequence 6 acknowledged both
retained routing registers and read them back unchanged. Sequence 7
stopped before submission. TX timeout at `0x1348` read `0xa2490` and
auto-response at `0x1404` read `0x3`. The cold post-write values were
`0xa2090` and `0x13`. The driver never published a provider, consistent
with no adapter in the UI. Offline Home returned after 758 frames.

Release `26c23880490c1c1a` from `1dab0dd23` completed all ten MAC
commands, including the seven runtime groups, on warm session
`000662a0fd0ea8bd-00`. All 32 readbacks matched. Fixed MAC setup,
address programming and board setup passed. The antenna snapshot read
`0xff000013` at `0x80` and `0x00e007c9` at `0x20`. The other three
registers matched the configured state. The snapshot gate refused
before any antenna EFUSE transfer or antenna write. Offline Home
returned after 616 frames. Ubuntu recovered with no one-shot pending
and recovery `ae7b5048c0683033` intact.

Release `89f91f8c5824528b` from `13441c376` passed all five antenna
readbacks in session `000662a14826c0bb-00`. The clock request survived
and `0x20` changed from `0x00e007c9` to `0x00e007ff`. The RF probe
confirmed trim `0x44`. The MCU acknowledged all 44 central writes.
RF bank 0 registers 5 through 7 read `47 39 01` in hex, where a cold
boot read three zeros. All other words matched. Bank 5 stopped before
the first transfer. The earlier MAC snapshot also showed inherited
transmit level control `0x2f2f0505` and nonzero per-rate power settings.
No connection request reached the driver. Offline Home handed back
after 669 frames. Ubuntu recovered with no pending one-shot and
`ae7b5048c0683033` intact.

### Warm reset and Ubuntu return

Release `3b985facb5f2a7fe` from `6b6a7d01d` completed the automatic
log save and return on session `000662a1e2e35285-00`. Both WLAN reset
edges completed. The clock, ASIC and MAC identity checks passed. Step
55 stopped on `MAC_SYS_CTRL=0x7003` before the first post-reset MCU read.
The old log's `mcu_after=0` was an unfilled field. No firmware upload,
discovery, Connect or desktop session followed. Recovery
`ae7b5048c0683033` remained installed and the one-shot was consumed.

On that first Ubuntu return, USB found the Edimax and read both chip IDs.
The driver then logged 682 vendor request timeouts and failed to probe
with error -110. After a USB disconnect and reattachment Ubuntu created
the wireless interface. The next Ubuntu boot also bound normally. Count
this as a failed handback even though SrvrOS saved both snapshots.
Whether the unfinished reset caused the Linux timeouts remains unproven.

Release `fdc864f068a3d954` from `6ead2c25e` saved both snapshots for
automatic session `000662a2cd67a94d-00`. It verified the transition from
`0x7003` to `0x20` and measured MCU status 1. The radio reset completed
but the first MCU exchange sent 16 bytes and got no completion. No clock
record, provider or connection followed. On return Ubuntu had five
timeouts, one disconnect and a failed probe. It registered Wi-Fi after
reattachment. The login checker correctly rejected this run. Recovery
`ae7b5048c0683033` remained installed.

Release `f81779533b376d8c` from `e9cc39cd7` saved boot and exit snapshots
for automatic session `000662a31ad4e267-00`. The resident MCU replied
without a WLAN or RF reset. All 11 idle words were written and verified.
The RF bank 5, bank 6 and VGA tables completed. The 49 read-only band
operations measured `50007 3e0002 1 63707400 89040000 45 44` (hex).
Selection stopped in phase 1 before the first band write. No network row
or connection followed. Ubuntu bound the Edimax on the first attempt,
with no probe failure, disconnect or timeout. Recovery `ae7b5048c0683033`
remained installed.

### First warm discovery and clean Ubuntu return

Release `eddc1bbce0f929ef` from `1498ec2b8` passed the [automatic
warm discovery check](../usb-wifi.md) in session `000662a39a97ab81-00`.
The Edimax stayed powered through restart. SrvrOS reused the running
firmware and verified the eleven idle settings. The 42-word inventory
matched the retained high-band and external PA groups. The driver
changed 34 words, verified all 42 and issued 164 MCU commands.
The subsequent 2,507-operation band transaction selected channel 161
and restored the original settings. The adapter associated, received
the first EAPOL message and left without installing keys or sending
an EAPOL response. The Settings provider published a selectable row.
The run closed safely without opening Home or making a data connection.

Ubuntu registered the Edimax on its first attempt with zero USB
disconnects and zero vendor timeouts. Both log snapshots matched the
release. Recovery `ae7b5048c0683033` remained installed and the GRUB
one-shot was clear. This proves discovery and return on this Air.
The automatic profile exits before a user can connect.

### Warm WPA2 and reconnect

Release `6b68a05e7d5a51d5` from `14b0d4512` passed on the reference
MacBookAir7,2 in session `000662a3d38ba56f-00` on 2026-12-14. The
matched revisions were Apps `c2cc1dc`, UI `4c05fc0` and Ports `6c30b9a`.
Both Q35 boot paths passed on this image before the physical restart.
The Air reused the live MCU without a WLAN, RF or loader reset.
All 11 idle words and 42 channel settings verified after 34 channel
writes. Channel selection and restoration completed all 2,507 operations.

| Settings cycle | Network checks | Disconnect and cleanup |
| --- | --- | --- |
| First, epoch 1 | Four WPA2 handshake messages, DHCP, gateway ping and DNS passed | Explicit Disconnect, keys erased, 5 of 5 cumulative submissions complete |
| Reconnect, epoch 2 | Fresh WPA2 handshake, DHCP, gateway ping and DNS passed | Explicit Disconnect, keys erased, 10 of 10 cumulative submissions complete |

The first connection retired before the second Connect. Both queues
closed with zero pending requests, drops or provider faults. The provider
retired and Home returned normally. The display retired 607 presentations
for 606 frames including handback, with no fallback or fault. All five
archived file hashes verified. Ubuntu registered the Edimax on its first
attempt with zero timeouts or USB disconnects. No further one-shot was
pending and recovery `ae7b5048c0683033` remained installed.

### HTTP, workspace files and same-port replug

Release `017c01a05774664c` from `d377ccdf3` passed on the reference
Air in session `000662a455460f25-00`. The test used the native desktop
Wi-Fi provider with a client in init. It ran outside Home, starting with
the Edimax firmware resident after Ubuntu. Seven HTTP requests to
`example.com` returned 200 over 31.18 seconds. Each request used a new
connection and included a 4096-byte workspace write, close, reopen and
readback before the client read the response.

The driver retired the first connection before prompting for removal.
After removal it disabled slot 1 on root port 1. Reinsertion on that
port produced slot 9. The driver loaded firmware for that slot and
published a new owner and generation. Both connections passed WPA2,
DHCP, gateway ping and DNS. The eighth request returned 200 with another
successful file check. Both disconnects completed with keys erased.
The provider completed all 78 submissions with no pending requests,
drops or provider faults. All 1,381 borrowed USB buffers were returned.

The checkpoint held 2,215,496 bytes and the exit log continued at that
offset for another 2,047,509 bytes. All 14 archived hashes and eight
file patterns verified after reboot. Ubuntu registered the adapter on
the first probe with zero disconnects or timeouts. Recovery
`ae7b5048c0683033` remained installed and the one-shot selection cleared.

Add `--air-edimax-replug` to the firmware staging command below. Check both
Q35 boot paths on that release. Each must take the no-adapter exit without
a password prompt, save the log, unmount and reboot. On the Air leave AC
and both devices connected. Enter the network password once at the hidden
prompt. Empty Return skips the test. Wait for the full-screen heading
**UNPLUG EDIMAX NOW** after the first disconnect. Remove only the Edimax,
wait five seconds and reconnect it to the same port within two minutes.
Leave the workspace attached throughout. Sign in to Ubuntu after the
automatic return. Photograph a stop screen before restarting.

Run `python3 tools/air_http_report.py SESSION RELEASE` on the collected
session directory to check both log segments and all eight saved files.
The [workload and acceptance checks](../usb-wifi.md#air-http-and-file-test)
cover one orderly adapter replacement. The separate tests below cover
removal during an active connection.

### Live Edimax removal and automatic recovery

Both the live traffic trial and ordinary Home passed on this Air.
Both used the same direct port, firmware package and session key as the
warm test.
The driver replaces the xHCI Wi-Fi owner and network worker. The existing
Settings client already refreshes the provider when an owner goes stale.

Release `5778d3c38509592a` from `5bb39671a` returned early in session
`000662a4e9af9c66-00`. The running firmware answered the MCU probe.
All 44 central RF commands were acknowledged. RF bank 0 registers 5
through 7 read `48 39 00` in hex. The previous warm pass read `47 39 01`.
The other 41 readbacks matched. Startup refused the new combination
before the first idle write, Connect or the unplug prompt. The guest
saved its exit snapshot at 8.87 seconds. Ubuntu registered the Edimax
without a disconnect, timeout or probe failure. All five archived
digests verified. Recovery `ae7b5048c0683033` remained installed.

Release `6cb0a3dd5aab28a2` from `d5b7c09db` passed on December 15
in session `000662a689126563-00`. The warm radio read `47 39 01`.
All 54 gateway requests received replies before removal during the
ping loop. No USB transmit or receive request was pending at detection.
The lost transport reported one fault, 60 completed submissions and zero
drops. Its worker stopped, software keys were erased and slot 1 was
disabled. The same port enumerated slot 9. Owner 2 reconnected
automatically. Fresh WPA2, DHCP, gateway ping and DNS succeeded. HTTP
returned 200 and the 4096-byte file matched in SrvrOS and Ubuntu.
The second transport completed 14 submissions with no faults and
retired after Disconnect. All seven archived hashes verified. Ubuntu
registered the Edimax without a disconnect, timeout or probe failure.

Ordinary Home release `757d02a68d974b76` from the same commit opened
offline in session `000662a6aadc95bf-00`. The only difference among
703 radio startup records before the idle check was RF0:6, reported
as `3b` instead of `39` in both the command reply and register log.
The driver stopped before the first idle write. Home closed cleanly
after 924 frames. Ubuntu registered Wi-Fi cleanly, all five hashes
verified and recovery `ae7b5048c0683033` remained installed.

The revised [warm RF check](../usb-wifi.md) treats the closed-loop
calibration code as variable. Replaying 616 recorded operations from
each of these three sessions passed. The `47 3b 01` and `48 39 00`
readings still need on-device connection evidence.

Release `85990f14b556ef9a` from `54be822f6` reached ordinary Home
in session `000662a6f845ec62-00`. Settings connected, disconnected
and reconnected. Both connections passed DHCP, gateway ping and DNS.
Removal on the second connection stopped the worker with one USB receive
pending. Slot 1 was disabled, keys were erased and the provider retired.
No reattachment started because the two connection contexts had both
been used. The adapter did not reappear. Home exited cleanly after
1253 frames and Ubuntu registered the Edimax without an error. All five
archive hashes verified and recovery `ae7b5048c0683033` remained installed.

Ordinary Home release `3bee88f551894bc7` from `d6f488121` passed on
December 15 in session `000662ae20ae2538-00`. The driver reserves a third
context for the replacement and keeps the earlier DMA pages separate.
Settings connected, disconnected and connected again. Removal during
the second connection interrupted one pending USB receive. The worker
stopped, software keys were erased and slot 1 was disabled. The old
transport recorded one fault, ten completed submissions and zero drops.

Port 1 enumerated the adapter in slot 9. Owner 2 started generation 3
without another Settings Connect. Fresh WPA2, DHCP, gateway ping and DNS
succeeded. The new transport completed all six submissions with no faults
or drops. Settings Disconnect retired it cleanly. Home released the
display after 852 frames with no display fault. Ubuntu registered the
adapter without a disconnect, timeout or probe failure. All six archived
hashes verified. Recovery `ae7b5048c0683033` remained installed and no
one-shot boot was pending.

### Repeating the live removal checks

Add `--air-edimax-surprise` to the firmware staging command below and
check both Q35 paths. On hardware keep AC and the workspace USB attached.
Enter the password at the local prompt. On **UNPLUG EDIMAX NOW**, remove
only the Edimax while gateway pings continue. Wait five seconds and
reinsert it in the same port within two minutes. Do not click Disconnect.
The trial checks automatic recovery, HTTP and workspace readback, then
disconnects, saves the evidence, unmounts and restarts. Photograph any
stop screen. After Ubuntu returns, replay the collected session with
`python3 tools/air_http_report.py SESSION RELEASE --surprise`.

For the ordinary Home check omit both test selectors. In Settings,
connect, disconnect, then connect again. Wait for each state change.
Remove only the Edimax while the second connection is active. Check
that Home remains responsive, the network disappears and returning the
adapter to the same port after five seconds restores the connection
automatically. Do not click Connect after reinsertion.
Click Disconnect once, wait for Disconnected, exit Home and collect
the evidence. Run `python3 tools/air_http_report.py SESSION RELEASE --home`.
The report accepts removal on connection 1 or 2. It verifies the earlier
disconnect if present, both log segments, a changed provider owner, an
automatic reconnect and a clean display handback.
If removal happens before the first Connect or after the first Disconnect,
reinsertion makes the network available for manual selection. See the
[driver limits](../usb-wifi.md#air-live-removal-and-recovery).

### Repeating the Air Home Wi-Fi checks

If Ubuntu has no Wi-Fi after collection, unplug only the Edimax for five
seconds and reconnect it. Keep the workspace drive attached.

Build and check with `make air72-desktop test-mt76-prepare test-mt76-rf-table test-mt76-compact test-xhci test-air-home-wifi test-intel-gt-desktop`.
For a focused replay during development, run
`make build/tests/xhci-host && build/tests/xhci-host --wifi-air-warm`.
Use `tools/wifi_firmware_package.py` to prepare the local firmware and license
outside Git. On the Air, run
`python3 tools/hardware_boot.py stage --desktop-volume "$SRVROS_USB_UUID" --air-edimax-package "$PACKAGE"`
and run `python3 tools/test_intel_gt_early_q35.py --release "$RELEASE"`
against that exact release. For the attended image, both VM boots must open and reopen Home
without a password prompt or radio activity. The regular ECM recipe stays
available by omitting the package. Do not add a PMK or a startup journal.

To repeat the warm discovery check, add `--air-edimax-auto` to
the staging command. Run the same two VM boots on that release. With no
adapter, each must record one unavailable result, save the exit log,
unmount the test volume and reboot without keyboard input. On hardware,
leave AC, workspace and adapter attached from Ubuntu through the return.
This [automatic check](../usb-wifi.md) examines the provider that feeds
Settings and exits before Connect.
Use the attended release for the complete two-cycle acceptance run.
To repeat that original test instead of the live removal checklist, leave
the adapter plugged in throughout both cycles.

For the warm test, restart from Ubuntu with AC, the Edimax and Home attached.
Keep the adapter powered. The checklist appears on the local password
screen before Home starts. Check the returned `air-edimax-start` mode.
Initial mode `cold` establishes only the cold path. For warm startup,
check `air-edimax-reuse`, `wifi-mcu-capture`, `air-edimax-idle` and
`air-edimax-channel` in order.
The supported target is the existing single WPA2 network on channel 161.
The local prompt takes a hidden US-layout passphrase of 8–63 printable
ASCII characters. Empty Return opens offline Home. The key only serves
this first desktop session. In Settings, select the network, click Connect
and wait for Connected. Click Disconnect and wait for Disconnected in the
row. Reselect the network and repeat. If the row stays Connected for five
seconds, photograph Settings and retry once. If Settings reports failure,
exit normally to save the log. Use Control + Option + Escape to exit.
At the monitor wait for the log save, then run `reboot`. If the driver
retains USB ownership, photograph the stop screen and follow its instructions.

After read-only return collection, run
`python3 tools/air_edimax_report.py --release "$RELEASE" "$SESSION/exit.log"`.
It checks the last Home session for two `air-edimax-data` records
with DHCP, gateway ping and DNS, separate connection epochs, two explicit disconnects,
retirement before reconnect, final provider retirement, safe return, native display close and a clean Home exit.
Exit status 2 indicates one verified cycle with no second request, or two
verified connections with Home exit closing the second. Failed checks
exit with status 1. Only a full pass returns 0.
Automatic network services stay pending while the connection belongs to
Home. See [session-owned networking](../wifi-connection-lifecycle.md#session-owned-networking).
The logger pauses periodic USB writes during radio use. An incomplete exit
may leave only the initial snapshot. A successful offline fallback, the host
packet model and Q35 cannot establish physical Wi-Fi acceptance. Unplug,
replug, other networks and credential persistence remain outside this run.

## Ordinary Home display merged

[SrvrOS PR 301](https://github.com/PaulMDemers/SrvrOS/pull/301) merged
as `fe1c77c1d`. The follow-up on `device/macbookair7-2/trial-handoff`
covers return collection, archive checks and host reporting. Replay the
accepted and regressed sessions with the [drag report](../intel-tearfree-roadmap.md#checking-an-entire-drag).
This follow-up leaves the runtime and companion pins unchanged.

[Release `c65af6c0cdd94a8a`](macbookair7-2.md#home-drag-after-the-service-and-preview-fixes)
ran at 59.995 Hz for 929 consecutive refresh intervals on the internal
panel. No adjacent drag completion exceeded 25 ms. The operator reported
smooth operation and confirmed a pause before release. The strict
[whole-drag check](../intel-tearfree-roadmap.md#checking-an-entire-drag)
includes that pause and remains negative. This run covered one Home session.

The build incorporates `origin/main` at `a6557c7d3` and uses Apps
`c2cc1dc` from [SrvrApps PR 31](https://github.com/PaulMDemers/SrvrApps/pull/31).
Ordinary Air startup runs `/init`. Private staging compares clipped 128 × 8
blocks and preserves pending changes on both buffers. The supervisor
enumerates the service directory and snap previews redraw four corners.
Hardware ownership checks, changed-tile flushes and frame retirement remain
in place.

## December 13 sustained presentation on ordinary Home

PR 301 on `device/macbookair7-2/tearfree` at `e9d9ec90c` with
`origin/main` reviewed at `a6557c7d3`. Checkpoint scope is the
physical cadence receipt, recovery backups, unit journal, machine index
and presentation guide. No change to the installed kernel or boot policy.

Release `952156f32b241cb8` passed the [sustained presentation check](macbookair7-2.md#sustained-home-presentation)
in one ordinary Home session. The longest run was 728 consecutive
one-refresh intervals in 12.134378 seconds (59.995 FPS). The operator
reported that the session ran fine. Four of 1,526 adjacent drag intervals
exceeded 25 ms. All 1,699 early submissions hit the next refresh. The
driver completed 1,752 desktop frames with clean handback, no fallback
and no fault. Reopening was exercised on the preceding release only.

The current and recovery releases are archived outside the build tree.
Ubuntu is current and default. The USB passed the offline check and was
left unmounted. If pursuing a full-session lock, first correlate late
submissions with input, composition and hardware arm times. The worst
drag gap ended before either periodic USB write began.

## December 13 ordinary Home passed

PR 301 on `device/macbookair7-2/tearfree` from `21d0b7817` (main reviewed at `a6557c7d3`). Scope covers Air desktop selection, early display handoff, Home session and presenter lifetime, frame pacing, staging and Q35 coverage. Preserve the separate Air6,1, login and wireless work and existing recovery profiles.

The inherited-framebuffer desktop remains usable, with independent evidence for
keyboard/trackpad, secondary click, window navigation, saved Home documents,
brightness, sensors, battery and earlier USB Ethernet/audio rounds. The
dedicated Air desktop profile passed continuous double-buffered presentation
on the internal panel. Ordinary Home now selects the same presenter on this model. Release
`2527fafbed9c7d73` passed [startup and a second login](macbookair7-2.md#ordinary-home-presentation).
The operator reported smooth motion without visible tearing in both sessions.
All 814 early submissions caught the next refresh. The full interval counts
also include pauses, so these results alone cannot certify a sustained lock.
See the [Home procedure](../intel-tearfree-roadmap.md#ordinary-home-startup).

## December 13 hardware-paced desktop passed

Release `0f62508f7c6b0c8c`, source `102c215c834de674df21d46e22ac2178869d83b0`.
The operator reported much smoother motion and continued functionality.
The [verified session](macbookair7-2.md#hardware-paced-desktop-presentation)
recorded 1,328 frames and 1,327 fast rotations with zero fallback or faults.
Only entry and return used the extended hold. Mean spacing between
consecutive motion polls fell from 52.988 ms to 17.613 ms. Of 1,306
observed latch intervals up to 100 ms, 1,172 spanned one refresh.

The accepted release and recovery `ae7b5048c0683033` are backed up outside
the build tree. Ubuntu is current and default. No one-shot is pending.
PR 301 checkpoint against main `a6557c7d3` covers recording these results
in the unit journal, machine index and presentation guide. No boot or
driver change is needed for this checkpoint.

## December 13 continuous desktop passed on the internal panel

Release `779d7c596adff481` from `13f5e0896bb6e7c8bdbc8f81d79e828e39ac43f7`
booted with trackpad gestures. The operator reported normal responsiveness
and no visible tearing, with motion feeling like 15–20 updates/s. The
verified USB session `0006628a0c8d5bc5-00` recorded 685 desktop frames,
570 cursor frames, 230 window drag frames, 2,602 trackpad motion reports
and no input errors. All 686 retirements including return completed.
Both ranges were restored with 5,936 stores and two invalidations.
Process exit, release, USB check and Ubuntu one-shot cleanup passed.
The release and recovery `ae7b5048c0683033` are backed up outside build.

The 532 consecutive motion gaps averaged 52,988 µs (18.9 updates/s).
The mean draw through presentation took 49,113 µs. The v2 policy waited
two extra refresh transitions after each confirmed latch.

PR 301 scope on main `a6557c7d3` is the Air7,2 desktop pacing trial,
Pipe A primary flip completion, deskd wait policy, telemetry and staging.
Keep the verified v2 baseline, early qualification and conservative exit.
PR 567 targets Air6,1 and PR 550 covers desktop accounts separately.

The v3 profile polls Pipe A primary flip completion while CPU delivery
for that source stays disabled. It retains the full hold on entry and
exit and for fallback. The compositor drops its extra tick of sleep
after synchronous presentation. The model covers one- and two-refresh
cadence, unavailable and lost events, stale status, mask changes and
failed acknowledgements. The v3 hardware result is recorded above.
See the [presentation guide](../intel-tearfree-roadmap.md#repeated-presentation-trial).

## December 13 desktop input retry

Release `f28168d2d5a8ffb7` from `c5b854a11` reached the desktop.
The operator saw a stationary cursor when using the internal trackpad.
USB session `00066289eac1873e-00` contains boot.log only. The initial
64 progress updates, measured test flip and return completed. The recipe
omitted the Apple trackpad opt-in, so xHCI opened the slot 7 keyboard
without enabling the trackpad interface. Desktop motion, continuous
presentation and handback remain unverified. The Ubuntu one-shot cleared,
USB checked clean and recovery `ae7b5048c0683033` is unchanged.

PR 301 scope on main `a6557c7d3` is the dedicated Air desktop recipe,
matching boot admission, input readiness, motion evidence and Help. Reuse
the existing gesture path and preserve verification of older releases.
Air6,1 PR 567 and desktop account PR 550 are separate.

The v2 trial requires exactly one `srvros.trackpad=gestures` option.
The startup check skips the interactive session if the Apple trackpad
is unavailable. The exit receipt checks motion reported by xHCI and
successful cursor and drag presentations from deskd. Help at SrvrApps
`8535cfdabdd8c50181d8b051d6b568d5c519b187` includes the keyboard exit.
The Apple report fixtures, pointer and capture tests, generated command
line against the kernel parser, 132 boot-tool tests, presentation model,
scanout receipt checks and Help suite passed. The v2 retry passed above.

## December 13 repeated desktop presentation work

PR 301 base `8472b3be9`, main `a6557c7d3`. PR 567 covers a different
generation on Air6,1. PRs 574 and 590 remain separate. Scope is an
opt-in Air7,2 desktop backend, staging, private display buffers,
synchronous Pipe A flips, retirement and handback. Reuse the existing
display owner and desktop presentation API. Preserve the accepted
one-shot profile, verify the driver against a register model and
rehearse both exact boot paths before an attended run.

The new `--intel-gt-desktop` profile requires the physical qualification
flip and return on this boot. Its fixed 1440×900 desktop uses two private
X-tiled surfaces. The original image remains the recovery target. A
runtime kernel mapping check permits other address spaces to exist while
preserving the sole-root checks used in early boot. Help opens the attended
checklist from SrvrApps `8bfe199f51752afda146e9fb4544eb5b0052b362` with
SrvrUI `3a695ce51e06af0a7ab9c21beedcb8dfe221be9c`.

The host model completed 103 frames, 105 retirements and two sessions.
Nine fault cases, the existing scanout tests, VMM alias and range tests,
display lease, Help content and hardware boot tests passed. The v2 and
v3 trials above verified repeated presentation. See the
[trial guide](../intel-tearfree-roadmap.md#repeated-presentation-trial).
Keep `f69b7e1b56d7ee8d` as the accepted scanout reference and
`ae7b5048c0683033` as the recovery entry.

## December 13 first independent hardware flip and return

PR 301 source `22e95902f`, main `a6557c7d3`. PRs 567, 574 and 590
remain separate. Release `f69b7e1b56d7ee8d` passed the [physical round
trip](macbookair7-2.md#first-independent-hardware-flip-and-return).
SrvrOS drew a private image with the CPU, displayed it through Pipe A
and restored the original surface, mappings and peer DMA state. The
primary CRC changed and returned exactly. Both bank sweeps completed
in 8,879 µs. Ubuntu is still the default and the one-shot is clear.

This accepts one display-only round trip. The next checkpoint is
repeated presentation with explicit buffer reuse after retirement.
The desktop backend and GPU command submission remain separate work.

## December 13 scanout reached the second powered traffic sample

PR 301 base `a06a426e4`, main `a6557c7d3`. PRs 567, 574 and 590
remain separate. Air release `cfc1cb07ca1914d2` stopped at 93C. This
confirms the first bank sweep, first traffic sample and all 96 reads
of the render vector. The second packet and transition to 93D remain
unconfirmed. The installed image, recovery `ae7b5048c0683033`, EFI
nonce and trace and USB marker on `0EF5-0236` verified. The USB still
had 28 previous sessions with no new log. Ubuntu returned as current
and default with the one-shot cleared.

Scope is the timing and diagnosis of the pinned interval, including
the second traffic packet and its status updates. Preserve hardware
checks and ownership through both bank sweeps. Rehearse both exact
boot paths before an attended trial.

The previous scanout path ran a complete two-pass framebuffer check
at every power sample. Instrumenting the host adapter counted 65,088
GGTT word reads and 3,072 fence word reads in the bank interval. Adding
20 µs per 100 GGTT reads reproduced a 93C stop during the sixth check.
This models a possible timeout. The Air supplied no timing evidence.

The [scanout driver](../intel-tearfree-roadmap.md#post-efi-display-only-flip-on-air72)
now checks the complete framebuffer and fences before acquiring and
after returning the selector pin. All eight power samples remain inside
the same 10 ms window. With the same simulated costs, the model completed
both sweeps in 5,295 µs with 16,272 GGTT and 768 fence word reads.
Codes 93A through 94C show elapsed time at entry in milliseconds.
Another physical run is needed to verify the flip and restoration.

## December 13 scanout reached the traffic check

PR 301 base `3ed0dae98`, main `a6557c7d3`. PRs 567, 574 and 590
remain separate. Air release `f42375d5715685e6` stopped at 93. The first
bank sweep and its interval check succeeded. The last visible number
cannot distinguish the operations before 94A. EFI nonce and trace, USB
marker on `0EF5-0236`, installed release and recovery `ae7b5048c0683033`
verified. The USB retained 28 sessions with no new log. Ubuntu returned
as current and default with the one-shot cleared.

Scope is the cost and visibility of the traffic and command reads within
the pinned bank interval. Preserve both bank sweeps, live ownership,
the 10 ms deadline and all hardware observations. Rehearse the driver
and both exact boot paths before another attended trial.

With 8 µs added per aperture check and 500 µs per selector audit, the
previous host model stopped with one bank sweep and one traffic sample.
The Air supplied no timing record to confirm that explanation.

The [scanout path](../intel-tearfree-roadmap.md#post-efi-display-only-flip-on-air72)
now brackets read-only batches with the full reservation audit and
checks live pins and the shared deadline during the reads. The two
traffic samples reuse wake slot 8, reducing temporary mappings from
six to two. Codes 93A through 93D separate the initial panel and
traffic reads, 96 render words, second traffic sample and closing checks.

The host model completed both sweeps with 649 aperture checks and two
selector audits. With 4 µs per aperture check the interval went from
9,540 to 6,181 µs. With 8 µs it took 8,777 µs. Injecting expiry or
selector loss on the last render word stopped at 93B with the requester
still disabled and no scanout entries written. Physical flip and
restoration remain unverified.

## December 13 scanout reached the second GPU bank sweep

PR 301 base `0e783863d`, main `a6557c7d3`. PRs 567, 574 and 590
remain separate. Air release `0cabfac62869c2bb` stopped at 94,
Rechecking GPU banks. The first bank sweep, powered traffic packets
and intervening render vector completed. The second sweep and the
transition to 95 remain unconfirmed. The EFI nonce, USB marker on
`0EF5-0236`, installed release and recovery `ae7b5048c0683033`
verified. The 28 previous sessions remained with no new log.
Ubuntu returned as current and default with its one-shot cleared.

Scope is the cost of the two bank sweeps, their CPU mappings and
the scanout progress display. Preserve the 10 ms deadline, both peer
inventories, both power and selector checks, and refusal on drift.
Rehearse the modified profile and both exact boot paths before the Air.

The host adapter reproduced a stop at 94 with a synthetic 4 µs
charge per aperture check and 500 µs per selector pin or release
audit. The old path made 2,461 aperture checks and four audits on
a successful low-cost run. With the added cost, the second PCI
inventory did not finish. The panel gives no timing evidence to
establish whether this also happened on the Air.

The [scanout path](../intel-tearfree-roadmap.md#post-efi-display-only-flip-on-air72)
shares one selector pin across both sweeps. Each sweep still restores
the selector. The driver checks the two mappings and selector again
before a second write sequence and returns the mappings before peer
DMA reuses their addresses. The preflight and queue guards now check
their common parent and slot once per observation. The model completed
the flip and return with the same synthetic costs, 1,532 aperture
checks and two audits in a 9,540 µs bank interval. The separate page
diagnostic retains two selector reservations around its own writer.

Panel codes 94A, 94B and 94C distinguish the repeated PCI inventory,
bank sweep and release checks. The model decoded all three suffixes
and refused a lost pin, selector drift, power loss and late release
without reopening PCI or publishing the scanout entries. Physical
presentation and restoration remain unverified.

## December 13 scanout v3 reached display writer preparation

PR 301 base `97ace5194`, main `a6557c7d3`. PRs 567, 574 and 590
remain separate. Release `eec06573a8b42390` stopped at 89. The Air
passed the final traffic sample, private image generation and translation
recheck. The flip and restoration remain unconfirmed. The matching EFI
trace, USB marker on `0EF5-0236`, installed image and recovery
`ae7b5048c0683033` verified. All 28 old sessions remained with no new
log. Ubuntu returned as default and current with the one-shot cleared.

Scope is the scanout writer, its PCI reopening and page checks, and
their host coverage. Preserve queue, DMA, CPU mapping and display
ownership checks. Requalify both boot paths before a new attended run.

The old label covered PCI sampling, queue checks, page tests, both
bank sweeps, peer DMA, writer admission and PCI restoration. Without
a later receipt, the specific failing operation is unknown. The
[scanout path](../intel-tearfree-roadmap.md#post-efi-display-only-flip-on-air72)
now keeps slot 16385 read-only and leaves the temporary writer pair
to the separate page trial. Both bank and peer checks remain in force.
The display writer checks its own 1,484 entries and idle invalidation
register before PCI reopening. Steps 89–98 identify the last phase
entered. Only 99 precedes the checksum and flip sequence.

The host model completed both ring states and the round trip. Injected
failures covered every new panel code, all six additional writer pages
during preflight and immediately before the PCI store, a changed last
entry on either side of PCI reopening and both invalidation reads.
The real VMM fixture admitted all seven pages with 14 read-only pins
held, blocked secondary aliases and permission changes, and returned
the writer. The separate page profile retained its writer pair. No
physical flip or return has been verified.

## December 13 scanout v3 reached the fourth traffic sample

PR 301 base `2f5dc1709`, main `a6557c7d3`. PRs 567, 574 and 590
remain separate. Release `1e11836ecc217666` held at 85, Checking GPU
traffic. The preceding geometry, backing and EFI comparison completed.
The separate auxiliary stability check and independent image are still
unconfirmed. The release, recovery `ae7b5048c0683033`, EFI trace nonce,
USB marker and 28 existing sessions verified. No new session. Ubuntu
returned as default and current with the one-shot cleared.

Scope is the post-reset video-engine register read path, the host
adapter's mapping rules and traffic accounting. Keep the VMM mutation
barrier intact. Check the held aliases and downstream mapping lifetimes
before a new attended run.

The fourth [traffic check](../intel-tearfree-roadmap.md#post-efi-display-only-flip-on-air72)
tried to map the VCS0 and VCS1 register pages a second time after the
device drain pinned their read-only wake aliases. With the real VMM rule
added to the host adapter, the old driver refused `0xc0012000` after 84
reads and 23 retired mappings. This reproduces the stop in the model.
The panel alone cannot identify the failed operation on the Air.

The driver now uses the exact two pinned addresses for reads 85–88.
The real VMM fixture allowed temporary aliases before pinning and refused
both after pinning. On the updated model both initial blitter states
completed a flip and return. Losing either pin, a bad read, a busy
counter or a missed deadline stopped before drawing. The physical
checkpoint remains a successful saved receipt or the last panel label.

## December 13 scanout v3 reached post-reset display checks

PR 301 base `5e12c2ef2`, main `a6557c7d3`. PRs 567, 574 and 590 are
separate. Release `bd870f0850d19a22` held at 76, Checking display readers.
This is panel evidence that both GPU reset pulses, the post-reset epoch,
device drain, GPU memory checks and second translation comparison passed
their entry gates. It does not confirm a private image or a flip. The
release, trace nonce, USB marker, previous 28 sessions and recovery
`ae7b5048c0683033` verified. No new session. Ubuntu default and current
with the one-shot cleared.

Scope is the dedicated Air display reader and presentation preflight,
hardware model and progress receipts. Preserve every ownership, time
and scanout check. The next checkpoint is a narrower panel indication
or saved scanout evidence.

The [reader progress layout](../intel-tearfree-roadmap.md#post-efi-display-only-flip-on-air72)
uses 50 updates. The earlier Air power registers from `4937c3ffd2f86a0b`
and auxiliary reader values from `19e263fec39500ce` passed together in
the model. Neither is a fresh reading from the stalled run. In 18
injected failures the panel stopped between 76 and 86 with no private
mapping write or flip. The driver now requires stable auxiliary snapshots
before rendering, including when both individual snapshots looked idle.
A completed receipt checks reader counts, stability and the fourth
traffic sample. Both reader suites, including sanitizer checks, passed
along with 131 boot-tool tests and six Q35 boot paths.
The cause of the physical stop remains open.

## December 13 scanout v3 reached peer isolation

PR 301 base `59a46084a`, main `a6557c7d3`. PRs 567, 574 and 590 are
separate. Air release `b44e95b14e60815e` displayed 51, Isolating peer
DMA. This puts the stop after engine preparation and the second flush
sample. There is no confirmation of a peer table change, reset or flip.
The matching EFI trace and USB marker verified. No session was added to
the previous 28. Ubuntu returned with the one-shot cleared and recovery
`ae7b5048c0683033` intact.

Scope is the dedicated scanout peer controller and stage reporting, plus
a read-only physical frame tag range query. Keep the shared release
and single-frame interfaces compatible. Test the cost of register guards,
retention on failures and the original deadlines before another Air run.

The [updated v3 trial](../intel-tearfree-roadmap.md#post-efi-display-only-flip-on-air72)
separates codes 51 through 59. In the host model, adding 40 microseconds
per full GPU audit during a peer controller transition exhausted the old
deadline after seven attempted table-controller writes. With full audits
at transaction boundaries and before stores, the model completed a
round trip at both 40 and 60 microseconds. These are synthetic costs.
The physical cause of the stop remains open.

The page allocator checks all 1,504 tags and bitmap bits under one
interrupt save. The host tests rejected first, middle and last page
damage. An expired admission stopped at 53 before the drain store, and
injected failures at each code 51–59 retained ownership without a reset
or flip. Expiry and SMI count changes after each of the seven activation
writes stopped at 57, with no further writes. The scanout model passed
address and undefined behavior sanitizers. All six Q35 boots and 131
hardware boot tests passed. The next physical checkpoint is a new number
and label or a saved session with the original, alternate and restored
panel CRCs.

## December 13 scanout v2 stopped without a USB session

PR 301 base `34d97bd0c`, main `a6557c7d3`. PRs 567, 574 and 590
remain separate. Release `ed618bb09709bdf3` held at a black screen.
Its EFI trace matched the successful ring trial except for the run
nonce and release. The USB marker matched, all 28 prior sessions
remained, and no session was added. The one-shot cleared, Ubuntu
booted and recovery `ae7b5048c0683033` verified. No kernel phase,
reset or flip is confirmed by this trace.

Scope is the dedicated Air scanout kernel, early progress on the
inherited plane, Air hardware model, staging and receipt checks.
Preserve the reset, DMA and display admission checks. The next
checkpoint is visible evidence of the last phase entered or a saved
round trip before further changes to the driver.

The [v3 trial](../intel-tearfree-roadmap.md#post-efi-display-only-flip-on-air72)
draws the current phase on the inherited CPU framebuffer while its
owner is live. The host model checked the displayed digits, row
boundaries and both CRC outcomes. It stopped at 27, 35, 45, 51 and 72
under injected command RAM, firmware, preparation, DMA allocation and
memory failures. The full model passed address and undefined behavior
sanitizers. Only a new Air run can verify panel visibility.

## December 13 physical blitter disable and mapping scans passed

PR 301 base `4566e82c0`, main `a6557c7d3`. PRs 567, 574 and 590 remain
separate. Air release `4937c3ffd2f86a0b`, session `0006627f82e70807-00`,
disabled the empty blitter with one control write. START stayed
`0x03eef000`, CTL changed from `0xf001` to `0xf000` and the epoch
advanced once. All other engine and context words matched in both logs.
The driver compared 1,656 entries twice in 24,680 microseconds including
the PCI and display checks, retired 18 GGTT aliases and 15 wake aliases,
restored audio and stopped before reset. The one-shot cleared.

Scope is one full display-only trial with the live pre-reset vector,
the existing reset and peer isolation, independent drawing, two surface
latches and verified restoration. Preserve the recovery entry and
record clean refusals. Keep the separate power experiment out of this
boot. The earlier black screen remains unexplained.

The v2 model passed both blitter entry states and the full display round
trip. It rejected drift at slot 67531 before reset and retained ownership
on a failed unmap. A late mismatch exposed a report buffer sized for 132
entries. Preflight now discards the 1,656-entry temporary sample on every
exit and the encoder checks its bound. Both image comparison failures
restored the mappings and DMA state and failed the receipt check. Hardware
acceptance still requires the matching session and return to Ubuntu.
See the [trial and receipt procedure](../intel-tearfree-roadmap.md#post-efi-display-only-flip-on-air72).

## December 13 enabled blitter at entry

Air release `bb1c545b07cb56d0`, source `e3c201f3d`, session
`0006627f1c5291b3-00` cleanly refused the disabled-only check at stage 1.
Both samples showed the empty blitter enabled at START `0x03eef000`,
CTL `0xf001`. All other engines were disabled and the two context
vectors were identical to the preceding boot. Wake and audio returned.
The driver made no ring write and sampled no prospective GGTT slots.

PR 301, main `a6557c7d3`. PRs 567, 574 and 590 remain separate.
The [ring check](../intel-tearfree-roadmap.md#check-either-captured-blitter-state-on-air72)
uses the original ring transition before the two read-only mapping scans.
The dedicated adapter and the full scanout model matched every one of
the 92 initial words on both boots. Both models preserved every word
apart from clearing the enable bit on the enabled branch. These post-state
results are simulated. The physical result above supersedes this checkpoint. The disabled-only image and recovery path remain separate.

## December 13 physical forcewake confirmed

PR 301 base `2df3e1bdf`, main `a6557c7d3`. PRs 567, 574 and 590
remain separate. Air release `554306319d25b240`, session
`0006627ed8bb0609-00`, returned the display audio command through
6, 2, 2, 6. It closed forcewake, retired 15 of 15 mappings and saved
both logs. All 92 engine and context reads match the disabled ring
model. Two matching samples show no enabled ring, pending request,
flip wait or TLB request. This does not establish cache writeback.

The disabled-only [entry check](../intel-tearfree-roadmap.md#check-the-disabled-ring-and-ggtt-before-reset-on-air72)
shares disabled ring admission, the original PCI and display checks and
the read-only GGTT sampler with scanout. The Air adapter passed both ring
states, two passes over 1,656 entries, and refusal and retention cases.
The full model also completed a flip and restore with the captured disabled
engine state. This check alone did not exercise reset or presentation.

## December 13 physical handoff confirmed

PR 301 base `e6d4cbc22`, main `a6557c7d3`. PRs 567, 574 and 590
remain separate. On the Air, release `37b13e1ccd64c386` recorded EFI
capture step 6, successful installation and transfer through the UEFI
configuration table. Session `0006627e9b6f1d2a-00` verified all 51 pages,
the 1440 by 900 tiled plane, backing, window, GT and firmware preflight.
Both receipts stopped before wake with no reset or flip. Ubuntu recovered.
Scope is a separate bounded forcewake and engine census with display and
audio exclusion, clean return and USB evidence before ring changes.
Keep the recovery entry and the original handoff checks.

## December 13 black screen investigation

PR 301 base `f6b8c40b5`, main `a6557c7d3`. PRs 567, 574 and 590
remain separate. Release `2870b4c83deb878d` produced a black screen and
no new USB session. The one-time boot was consumed and Ubuntu recovered.
The cause and last hardware action remain unknown. The separate
[handoff observer](../intel-tearfree-roadmap.md#diagnosing-a-silent-early-stop-on-air72)
stops before forcewake and reports clean refusals. Q35 saved the refusal
to an exFAT fixture and recorded GRUB and EFI progress. The missing-helper
fallback recorded a load failure and halted on missing USB. The physical result above supersedes this plan.

## December 13 post-EFI scanout

PR 301 base `433fc7b0a`, main `a6557c7d3`. PRs 567, 574 and 590
remain separate. Scope is the opt-in Air EFI takeover, private scanout
allocation, peer exclusion, reversible GGTT binding and synchronous Pipe A
presentation. Reuse the post-reset device lifetime and test the writer and
its rollback before physical staging. Keep Apple firmware and the recovery
installation unchanged.

The [display-only trial](../intel-tearfree-roadmap.md#post-efi-display-only-flip-on-air72)
now draws and verifies independent X-tiled RAM under the reset owner.
The model observed a forward and return latch, a changed primary CRC
and recovery of the initial CRC. It verified all 2,968 translation stores
and both invalidations. The 22 failure cases include partial publication,
partial restoration, incorrect pixels and latch timeouts. The peer tables
passed boundary and overlap checks, the guard passed its mutation and
sanitizer suite, and the early path passed 3,013 injected failures.
Three Q35 boots refused unsupported hardware or a mismatched recipe.
The first physical attempt ended with a black screen. The release and
desktop still lack physical flip acceptance. The installed Air trial service
accepts only the older peer profile. Keep its policy and the existing
Ubuntu default intact.

## December 13 firmware recovery and training validation

PR 301 base `456b1a36b`, integration `a6557c7d3`. PRs 567, 574 and 590
remain separate. Scope covers the Air7,2 external recovery workflow,
read-only board inventory, image comparison, and isolated execution of
the pinned memory-training entry. Next checkpoint is an independent
restore rehearsal before any physical firmware experiment.

The [recovery bench](../air72-firmware-recovery.md) records the local
8 MiB NOR geometry, JEDEC ef4017 and the unresolved difference between
the Linux part label and the J113 schematic. Ubuntu 0000 remains first in
BootOrder. The owner reports no external recovery hardware. No flash reads,
writes or physical trials were performed. No verified backup exists here.

The offline capture tests and flashrom 1.6.0 dummy recovery rehearsal passed.
The isolated build passed 58 board cases (22 bootblock, 26 romstage, 10
post-CAR), including injected pattern corruption. In separate Unicorn runs
the pinned Intel code rejected PEI 21 and 23 and accepted the stage's PEI
22 input through POST 0xdd00. Execution stopped on the first unmapped
32-bit ME HFS2 read at 0xf00b0048. Neither controller training nor
firmware exclusion is established. Air pre-memory, Q35 reset/scanout
and Make bootstrap regressions passed. The next physical dependency
is an independent reader and a recoverable alternate boot fixture.

## December 13 Broadwell board port

PR 301 base `bd56c47c1`, integration `2ebfba776`. PRs 567 and 590 remain
separate. Scope covers Air7,2 cold memory initialization, observed memory
topology and graphics exclusion during firmware execution. Keep all
firmware artifacts separate from normal OS builds and recovery media.

The [J113 development port](../intel-tearfree-roadmap.md#air72-broadwell-board-port)
targets the 8 GiB Micron configuration only. Ubuntu reports Intel 306d4
revision 2f microcode, board Mac-937CB26E2E02BB01, firmware 489.0.0.0.0
and two 4 GiB devices at 1600 MT/s with part field `MT52L512M32D2PF-10`.
The published 820-00165 drawing yielded a complete permutation for both
channels. The checker verified all 128 data lines and both polarities
of 16 strobes. Physical PCB revision and strap readings are pending.

The isolated bootblock, romstage and post-CAR stages linked with a
separate Intel microcode component. Unicorn exercised 22 bootblock cases,
22 romstage cases and 7 post-CAR cases. The successful case recovered
the actual allocator output from simulated DRAM and reached the pinned
SrvrOS observer. The board tests also refused device substitution during
or after training, a missing handoff and changed microcode. The Air
pre-memory object, Q35 reset scanout with ten refusals, and Make bootstrap
regression passed.

The test substituted the return from Intel memory training. The pinned
Samus binary was inspected and hashed without executing it. The current
Air still boots through Apple firmware. Physical reset, memory training,
management and SMI isolation, graphics ownership, flush and flip remain
unverified. No Apple image was modified, no flash image was produced and
no boot device, EFI entry or Ubuntu default changed.

## December 13 reset entry

PR 301 base `a4032ddc7`, integration `2ebfba776`. PRs 567 and 590
stay independent. Scope covers a separate x86 reset entry, the first
PCI owner and tests from reset on Q35. Identify the board-specific
prerequisites before attempting any physical handoff. Keep the EFI
loader and installed recovery path unchanged.

The [reset experiment](../intel-tearfree-roadmap.md#direct-reset-entry-before-graphics)
ran directly from the Q35 reset vector through the SrvrOS display
exclusion code. The first independent screen capture caught a blank
VGA output despite correct framebuffer readback. Enabling VGA scanout
after filling the frame fixed it. QMP then verified all 307,200 pixels.
All ten refusal cases preserved the tested PCI state. The existing
boot-claim regression, three EFI refusal boots and Make bootstrap
test passed. The Air instruction test used Unicorn 2.1.4 unpacked
under the ignored build directory, with no system installation.

The Air assembly ran in Unicorn with synthetic configuration reads.
It rejected both the local post-boot IGD values and the same assignments
with PCI command cleared. Its simulated success ends before memory
training. Board `Mac-937CB26E2E02BB01` on Apple ROM `489.0.0.0.0`
has no verified earlier handoff in the inspected firmware interfaces.
A fresh read of the BIOS MTD was unavailable in this session. No
firmware or boot changes were made. This path grants no physical
Broadwell ownership, cache retirement or graphics BAR drain.

## December 13 standalone render backing

PR 301 base `e5e05e4b0`, integration `2ebfba776`. PRs 567 and 590 remain
separate. Scope is the early EFI reservation, native render image, peer
DMA protection and host/Q35 checks. Avoid inherited command backing and
retain the physical publication checks. No Ubuntu driver dependency.

The [revision 10 early path](../intel-tearfree-roadmap.md#early-boot-display-exclusion)
reserves 51 NVS pages below the RMRR, including 32 new RCS pages.
The EFI helper checks for present GGTT aliases twice. With the peer root
active the native driver builds the render context and its private VM,
computes 24 high GGTT replacements, checks the image and plan at four
boundaries and scrubs the image before restoring peer access.

The CPU alias inventory accepted reserved memory as a leaf and refused
it as page-table backing. Both peer layouts rejected 8,192 corrupted
table words each. Three emulated Q35 requesters were denied reads and
writes across all 51 protected pages and retained access to the tested
neighbors. Q35 does not exercise the Broadwell hardware.

All six EFI tests, the 16 early refusals, 3,013 reset fault injections
and 2,478 pre-mapped executor fault cases passed. These include 192
render page changes and 72 plan changes in the reset fixture. Both
kernels linked, the prior seed fixture returned cleanly and all three
early Q35 boots stopped as expected.

There is no physical submission. Two GGTT surveys cannot guarantee
exclusion of later Apple firmware or SMM activity. The previous coherent
L3 contents and previously posted graphics BAR writes still lack a
verified retirement point. No GGTT changes, install or reboot.

## December 12 private render submission

PR 301 base `778c61e2d`, main `2ebfba776`. PRs 567 and 590 remain
separate. Scope is the Broadwell RCS packet encoder, private i915
submission and on-device verification. Keep native ownership gates
closed and the installed releases `b37de9a703964631` and `ae7b5048c0683033`
unchanged. The host run uses no USB workspace or boot changes.

The [private RCS path](../intel-tearfree-roadmap.md#physical-render-flush-in-a-private-address-space)
ran on Ubuntu kernel `7.0.0-48-generic`, i915 device `8086:1626`,
subsystem `106b:011b`. The initial three submissions advanced CRTC 52
from frame 1007602 to 1007603. After adding DRM client accounting, six
fresh processes completed 18 submissions with 18 distinct markers and
5,466,160 ns of aggregate render-engine time. Every output fence
succeeded. All 24 pages and the inactive context matched after every
submission. The panel advanced on every run. Local logs are under
`evidence/private-rcs` in the workspace.

The host test challenged all 9,218 command words and 12,288 result
words. The pre-mapped executor passed 2,478 fault cases. The early
kernel linked and the native adapter model returned cleanly. All three
Q35 refusal boots passed. Linux retained device ownership throughout
the physical runs. No native command, display flip or global ownership
grant resulted.

## December 12 downstream PCIe hold

PR 301 base `e74908da6`, integration `2ebfba776`. PRs 567 and 590 are
separate. Scope covers the early Air reset controller, PCIe requester
commands and host fault tests. Check the downstream hold under active
peer translation and the existing display owner. Preserve the previous
seed profile and keep posted destination completion separate.

The [early build](../intel-tearfree-roadmap.md#downstream-pcie-isolation-during-early-reset)
checks the boot CPU's APIC ID and SMI count from the first EFI survey
through exit and reset. The host fixture refused a changed CPU or
initial count before any reset pulse. This covers the sampled CPU only.
The Air's legacy PCH trap remains enabled and no SMI routing was changed.

Under active peer translation the model verified ten PCIe command
inhibits and ten restorations, with seven complete sweeps. The CPU
orders its stores before six protected BAR0 queue reads. The early
fixture passed 2,695 injected failures covering 1,140 downstream PCI
reads, 110 pending-status samples,
lost writes, capability cycles and uncertain transitions. The previous
seed model returned without entering this path. All three Q35 boots and
2,478 modeled render executor faults passed. Q35 has no matching Air GPU
and exercises refusal before the new PCI writes.

Neither firmware exclusion nor delivery of previously posted writes
from other requesters follows from these checks. The original coherent
pipeline policy still requires execution on protected command storage.
The Air build remains unstaged. No physical GPU submission or GGTT
store was attempted.

## December 12 EFI exit handoff

Air7,2 PR 301 base `11fb269af`, integration `2ebfba776`. PRs 567 and 590
remain separate. Scope is the isolated early EFI loader, reserved handoff
page, kernel import and test harness. Require a real exit notification
through Limine and check refusal before reset on Q35. Keep the normal
helper and physical recovery path unchanged.

The [revision 8 handoff](../intel-tearfree-roadmap.md#early-boot-display-exclusion)
keeps AIRBOOT resident as Limine's parent. On Q35 OVMF the kernel saw
the exit copy and a valid post-exit system table, then refused the
unsupported GPU before reset. Direct Limine had no transfer. The added
park profile was refused. The host tests altered each byte of the
marker and record area, each of the seven retired EFI fields and the
system table CRC. Both the modeled Air and the earlier seed adapter
completed their clean return paths. The early reset adapter also passed
1,023 injected failures.

The event transfers the 19 private staging pages. Apple EG2 remains
bound during boot services. Its exit callback and the platform forcewake
callback are outside this helper's control. No stock interface has been
verified to exclude later SMM, retire inherited dirty GT lines and drain
prior graphics BAR writes. The exit copy is consumed before command
staging and cannot confer any of those permissions. No Air installation,
firmware change, GGTT publication or GPU submission occurred.

## December 12 early display ownership

Air7,2 PR 301 base `9ac48cb2d`, integration main `2ebfba776`. PRs 567
and 590 remain separate. Scope is an isolated EFI seed census, boot CPU
display exclusion and pre-driver GT reset using the seed controller.
Keep ordinary kernel startup, existing helpers and recovery images intact.

The [early pair](../intel-tearfree-roadmap.md#early-boot-display-exclusion)
passed the two-pass EFI reader test with 168 injected read failures,
30 invalid record cases, the modeled return and 16 refused boot stages,
and the reset adapter with 1,023 injected failures. Q35 OVMF stopped
before reset on unsupported hardware and rejected an added park token.
No Air staging or reboot occurred. Physical firmware exclusion, coherent
writeback, posted BAR completion and the first submission remain open.

## December 12 reset interval protection

Air7,2 PR 301 at `fb70ba584`, main `2ebfba776`. PRs 567 and 590 remain separate.
Scope covers the seed trial's peer root before GT reset, firmware memory
decode, L3 bank history and validation through PCI restoration. Preserve
the original panel and refuse submission without independent retirement.

The [seed reset profile](../intel-tearfree-roadmap.md#peer-isolation-during-the-first-render-bootstrap)
now starts peer translation after all five engine preparations and before
the first full GT reset. It keeps the unique peer register alias pinned
until the display preservation check. The driver samples the actual root,
translation status, interrupt table and fault status before each pulse
and after reset. Four inventories cover the requester set. Fourteen
checks verify the ME segment and CPU remap locks, including three
inside the reset interval.

The host fixture rejected 1,023 injected failures. Its initial L3STAT
mask was `0xaa`, followed by two zero masks. This synthetic transition
still produced zero writeback authority. The first render executor
passed 2,478 fault cases. Both native kernels linked and only the seed
image contained the new reset and fill reports.

No new physical trial. The Air's handoff has no SMM exclusion for the
low pages. The L3 fill flags cannot establish coherent writeback and
the root-complex drain cannot confirm delivery at the graphics targets.
No seed installation, hardware flush, GGTT update or panel change.

## December 12 command page ownership

Air7,2 PR 301 base `a3e646743`, main `2ebfba776`. PRs 567 and 590 are separate.
Scope covers the low command pages, the existing peer remapper and the
GT reset owner. Keep Pipe A pinned. Check hardware exclusion and prior
traffic separately before granting any command-page writes.

The [opt-in seed trial](../intel-tearfree-roadmap.md#peer-isolation-during-the-first-render-bootstrap)
activates a peer identity root during graphics maintenance and retains it
through PCI restoration. It uses the same reset owner as the software
loan. The original page kernel retains the disabled-state drain alone.
Both kernels linked locally and contain only their own boot selectors.

The reset fixture completed 16 remapper writes and ten tree and image
checks. It passed 461 injected failures. The modeled render executor
passed 2,478 fault cases without page table stores.

The tree validator rejected 8,192 single-entry corruptions. Q35 passed
read and write denial for three emulated requesters against the 19 EFI
image pages and the 24 used low pages through both physical and aperture
addresses. Permitted neighbors remained usable. The model restored the
original root and disabled translation. These results establish no
physical completion on the Air.

No install, reboot, native submission or physical acceptance. Earlier
posted graphics writes, firmware access and inherited dirty GPU lines
remain unaccounted for. Keep the low image uninstalled and all 24 high
mappings unpublished.

## December 12 pre-mapped render bootstrap

Air7,2 PR 301 base `77c047b09`, main `2ebfba776`. PRs 567 and 590 are separate.
Scope covers the Broadwell RCS image and the GT page reset owner. Build
and verify a first flush context using the existing slot 12352 interval
without changing global translations. Preserve Pipe A and all other
hardware ownership conditions.

The [first flush image](../intel-tearfree-roadmap.md#first-render-flush-using-existing-translations)
uses 24 already translated pages inside a 26-page child reservation.
The native page kernel linked and the register adapter verified the image
at all three checkpoints, scrubbed it and released the loan. All 1,083
page and device fault cases passed. The separate executor model restored
every byte, refused replay and passed 2,478 faults, including a descriptor
change immediately before issue. The executor suite passed ASan and
UBSan. The high render VM and 613 scanout regression cases passed.

No Air boot or physical execution. The Air has no verified independent
grant for the low span. Its old cache contents, firmware users and posted
peer traffic must be accounted for before any overwrite. No global
translation changed and the existing display remains the only active image.

## December 12 render retirement checks

Air7,2 PR 301 base `f4fabef0b`, main `2ebfba776`. PRs 567 and 590 are separate.
Scope covers firmware interference, coherent L3 and peer destination
evidence inside the reset owner. Preserve the original display and verify
that missing completion evidence prevents publication of the 24 entries.

The [reset owner](../intel-tearfree-roadmap.md#render-reservation-and-retirement-checks)
pins the render BAR page read-only and excludes its direct DRAM alias.
Nine checks cover firmware and host bridge routing. Three full inventory
checks around the drains and PCI restoration share the baseline with two
more during bank steering. The original eight-bank policy must match
before the first reset pulse and through both post-reset checks.

GT page and flush kernels linked. The modeled page suite passed 725
device and 271 page faults. The VMM guard suite, 613 scanout cases,
context, peer DMA and flush smoke tests passed. These are local results.
No physical run, publication or submission. A successful observation
still reports zero firmware exclusion, peer BAR retirement and coherent
L3 writeback. The read-only render guard remains mandatory.

## December 12 unified reset and DMA owner

Air7,2 PR 301 base `8655c0c6a`, main `2ebfba776`. PRs 567 and 590
remain separate. Scope covers the GT page diagnostic, reset and sealed
submission pages, the peer DRHD and the 32-slot render reservation.
The [GT page owner](../intel-tearfree-roadmap.md#single-reset-and-dma-owner-in-the-gt-page-image)
preserves the inherited display and CPU root through the reset transition.
The native image links. The modeled success path checks six queue snapshots
and all 32 slots three times. All 334 new injected failures retained the
owner. No Air run yet. Firmware exclusion, coherent cache writeback and
peer BAR retirement still block the 24 render mappings and first flip.

## December 12 render memory retirement

Air7,2 PR 301 base `5ae97b799`, main `2ebfba776`. PRs 567 and 590
remain separate. Scope covers the peer and graphics remappers, frame
owner and render tests. Keep the original display pinned and require
separate evidence for engine, firmware, cache and peer BAR ownership.

The [post-draw memory drains](../intel-tearfree-roadmap.md#post-draw-memory-retirement)
run under the original frame and PCI deadlines. Q35 exercised the extra
peer invalidation and replay refusal with three DMA devices. The test
checked each of the 32 render pages for denied reads and writes and
verified restoration of the original root. Peer control passed 79 fault
cases per drain. The graphics controller passed 20154 baseline cases,
80 losses of the render owner and additional refusal tests including
clock regression immediately before issue. Peer table, PCI hold and
render mapping regressions passed.

This is host and virtual-machine evidence. No physical boot or publication
was attempted. The existing Air firmware has CPD GO messaging locked off.
The peer image lacks a maintained GPU engine hold, coherent GPU cache
writeback and prior posted-write completion for the graphics BARs.
The 24 entries therefore remain read-only under the CPU guard.

## December 12 render GGTT ownership

Air7,2 PR 301 base `bba6ba477`, main `2ebfba776`. PRs 567 and 590
remain separate. Scope covers the peer diagnostic, Air split guard,
BAR inventory and render reservation. Preserve the active display and
use only read-only table access under the original CPU and DMA roots.

The [render GGTT guard](../intel-tearfree-roadmap.md#render-ggtt-observation)
now checks the original 32 entries at four points during the frame
session and reuses the pinned page during the closing census. The isolated
peer kernel linked. The render host test passed 128 injected PTE changes,
135 interruptions and the corruption suite under ASan and UBSan. Peer
DMA, BAR inventory, split and reserved guard tests passed. The split
guest passed under Q35 TCG and KVM. These are software results only.
No physical trial, live table publication or GPU submission. Ownership
of inherited engines, cache and outstanding device writes remains open.

## December 12 driver-managed graphics memory

Air7,2 PR 301 base `7151c36bf`, main `2ebfba776`. PRs 567 and 590
remain separate. Scope covers the private render VM, frame allocator,
peer boot driver and lifetime tests. Keep the inherited fence pinned.
Use the peer-protected physical allocation after the full GGTT alias
walk. No global mapping is implied by a private context mapping.

The [private VM](../intel-tearfree-roadmap.md#private-mapping-lifecycle)
in `peer-rcs` now binds and restores one page and then the whole frame.
It prepares the display plan from that same pinned run. The isolated
kernel linked. All 613 host scanout scenarios and 392 Q35 cases passed,
including nine private VM cases. Peer DMA host regressions passed.
The integrated render test also passed ASan and UBSan with 115 injected
interruptions, 4096 batch/scrub and 32 post-draw corruptions.

Software evidence only. No Air boot, live GGTT write, GPU submission
or flip. The next hardware boundary is publishing the 24 global render
entries under verified ownership while preserving the active panel.

## December 12 native page traffic ownership

Air7,2 PR 301 base `9d3588481`, main `2ebfba776`. PRs 567 and 590
remain separate. Scope covers the isolated page image, guarded L3 bank
steering, sealed engine queues, peer PCI ownership and render flush evidence.
Keep the panel active and require an independent destination receipt.

The [post-reset control path](../intel-tearfree-roadmap.md#native-post-reset-checks)
built in the isolated page kernel. Host testing passed 232 injected
failures, two eight-bank sweeps with 16 selector writes, four complete
PCI inventories and the previous flush-image regression. Peer PCI,
DMA table and render tests passed. The render checker rejected 4096
single-word changes and eight bank changes. ASan and UBSan passed.
The peer DMA kernel builds the extended indirect image in RAM only.

No native boot or hardware bind was attempted. The page kernel contains
the guarded selector and PCI observer and excludes the bind and PTE
store. Neither the measured PCI enables nor a programmed cache policy
provides hardware completion. Earlier BAR writes, a held GPM request
and fresh coherent writeback remain unresolved.

## December 12 same-session completion

Air7,2 PR 301 base `95d19d512`, main `2ebfba776`. PRs 567 and 590 are
separate. Scope covers the private i915 reference, direct storage I/O,
and the Air boot window's peer and L3 completion checks. Keep the
inherited page pinned. Private memory evidence cannot release a BAR loan.

The [private hardware reference](../intel-tearfree-roadmap.md#same-session-completion)
passed four complete A/B/A runs with inactive-page checks on Ubuntu.
The final session used i915 context 1, filesystem device 8:2, first
nonce `703e2ec4c109951d` and eDP CRTC 52 frames 324245–324248.
Two temporary control builds reused A instead of B or omitted the last
four bytes. Both failed the payload check after successful GPU fences.
These private PPGTT results do not transfer to SrvrOS.

The native page image built. The reset adapter passed with two powered
traffic packets and rejected 56 injected failures with zero stores.
604 host transfer cases and 383 Q35 cases passed. The 12 added cases
reject incomplete BAR coverage, stale or misbound evidence, lost pins
and early L3. The native driver still needs a platform source of these
receipts and a maintained hardware traffic request. No native page bind,
boot media change, reboot or panel switch.

## December 12 single-page boot takeover

Air7,2 PR 301 base `badd53d64`, main `2ebfba776`. Scope covers the boot
GT reset owner, single-page aperture and guarded GGTT writer pair, VMM
read-only capacity and rollback tests. Keep Pipe A and its backing pinned.
No translation store without continuous engine and peer completion.

The opt-in `build/intel-gt-page/srvros.elf` checks the guarded mappings
without changing the translation. The modeled reset preserved the panel
and both page samples. All 24 injected failures stopped with zero stores.
Q35 passed 371 cases, including seven guarded window cases covering
success, stale forward and restored translations, a failed posting read,
lost ownership, missing peer completion and baseline drift. The native
boot path still needs the same-epoch hardware completion signals described
in the [roadmap](../intel-tearfree-roadmap.md#implementation-order).
No physical trial, boot media changes or flip in this round.

## December 12 native Broadwell render context

Air7,2 PR 301 base `bd61169cf`, main `2ebfba776`. Scope covers the peer
boot driver, private RCS address space, status pages, ring and context
initialization. Depends on the existing peer isolation and frame guard.
Keep the original scanout pinned and preserve live hardware admission.

The [v2 render preparation](../intel-tearfree-roadmap.md#protected-command-preparation)
builds in the peer diagnostic kernel. The CPU creates a 32-page render
image adjacent to the private frame and prepares 24 GGTT replacements.
Host tests verified the image, interval conflict, all 24 changed mappings,
13 interrupted steps, 4096 batch and scrub faults and 32 post-draw page
faults. ASan and UBSan passed. Q35 tested denial for three PCI requesters
with the extended 1516-page exclusion, neighbor access and root restoration.
The emulated remapper uses substituted Air capabilities. No hardware
trial, translation store, engine submission, coherent writeback receipt
or independent display flip. The initial context ID is provisional.

## December 12 protected render command preparation

Air7,2 PR 301 base `a3496e87f`, main `2ebfba776`. Scope covers the native
peer owner, active VT-d memory drain and Broadwell render workaround in
private RAM. Depends on the existing CPU guard and peer exclusion. Keep
GGTT publication, command submission and scanout closed.

Built the [protected command recipe](../intel-tearfree-roadmap.md#protected-command-preparation)
in `build/intel-edp-peer-dma/srvros.elf`. Host tests passed 79 refusal
paths per drain, 11 interrupted staging steps and 4096 readback corruptions.
The context suite passed 4463 cases, 11 compiled controls and sanitizers.
The Q35 peer suite exercised DMA between the two live drains, denied access
to both candidate addresses and restored the previous root. Q35 substitutes
Air capabilities and does not run the Broadwell GPU. No staging to boot
media, physical run, GPU execution or independent flip in this round.

## December 12 fenced flip completion ordering

Air7,2 PR 301 base `9adc0a332`, main `2ebfba776`. Scope covers the
fenced boot drain, existing-surface writer and transfer fixtures. Require
peer destination completion followed by coherent GPU writeback in the
writer's own lifetime. Keep the original gate through reader retirement
and pixel restoration. Physical use depends on native requester control,
completion providers and an exclusive CPU mapping.

Host transfer tests passed 585 cases and Q35 passed 364, including
25 fenced flip cases. Missing or early completions stop before mapping.
A lost root before either plane arm keeps the reservation. The primary
flip suite passed 10,000 modeled cases, mutation and sanitizer checks.
All three updated cores compiled freestanding with the 2 KiB stack
frame check. The physical boot kernel still has no fenced writer.

A private i915 run on the Air used epoch `0x7978c281adf391` with
`intel-bdw-engine-drain-host --private-image`. All five engines
produced their own markers and successors. RCS gathered the four
sibling values before release. eDP CRTC 52 advanced from 129165 to
129166. The results cover private queues under Ubuntu only. No native
writer was installed and no scanout address changed.

The Air still needs destination completion for earlier peer writes,
a controllable all-engine hold with coherent L3 completion, continuing
firmware and proxy exclusion, safe CPU mapping and reader retirement.
The [system agent datasheet, p. 32](https://cdrdv2-public.intel.com/330835/5th-gen-core-family-datasheet-vol-2.pdf#page=32)
lists peer writes to tiled graphics addresses as unsupported. This
does not acknowledge earlier posted traffic. The memory drains cannot
substitute for that completion.

## December 12 dual VT-d drain under engine preparation

Air7,2 PR 301 base `9a50bf1a3`, main `2ebfba776`. Scope is a separate
native build extending the five-engine graphics drain with the Air peer
unit and the boot fence reservation. Keep the original v36 image and
the peer identity trials separate. No GGTT or plane store. Hardware
publication still depends on destination, cache and reader retirement.

The [dual drain](../intel-vtd-drain.md#air-dual-drain-under-the-five-engine-hold)
kernel built. The host fixture used the captured Air DMAR for 158
cases across both entry routes, including loss at each peer read,
engine restart, stuck invalidation and late record changes. Both
boot recipe checks, peer control, the 20,154-case VT-d core matrix,
sanitizers and selected v36 timing and compatibility tests passed.

No physical run. This build holds engine reset preparation and
serializes the two memory drains. The peer remapper remains disabled
and new peer requests can arrive. No guarantee covers earlier posted
GPU BAR writes, on-chip writeback or retirement of display readers.
Keep the calibrated image installed and the alternate writer disabled.

## December 12 fenced framebuffer reservation

Air7,2 PR 301 base `f21ce28ac`, main `2ebfba776`. Scope covers scanout
space, Broadwell fenced drain and flip, and the Air peer guard. Serialize
access to the protected boot fence across PCI restoration and retain the
reservation on uncertain exit. Hardware writes depend on independent
device exclusion, prior write completion and reader retirement.

The driver now rejects overlapping fenced operations, stale releases
and re-entry after a retained failure. The Air route path rechecks CPU
exclusions and display readers around its second full GGTT walk under
restored PCI command 7. The peer kernel built and 575 host and 354 Q35
cases passed, along with the color, peer DMA table, control and PCI hold
tests. These changes have no physical acceptance yet.

In the last physical session the order and watch records still reported
`destination=0 engines=0`, with `l3=0` in watch. The protected CPU
aperture denies even the renderer. No native exclusive writer or reader
retirement proof exists. No new image was installed or booted.

## December 12 inherited framebuffer calibration passed on the Air

Release `b37de9a703964631` from `27497fc7b`, session
`00066278373d64f1-00`, returned to Ubuntu after stage 13 and full
release. The USB marker matched the installed manifest. The checkpoint
and terminal log agreed. Recovery was unchanged, Ubuntu remains the
default and no one-shot is pending. This calibration release is installed.

Pipe A reported **`0xe880eed0`** for BGRX pixel `0x00306090` twice
on the inherited 1440 × 900, 6144-byte pitch display. Original CRC
`0x4c5c597d` returned after each fill. All five four-frame captures
(frames 1010–1037) matched backing hash `0x012970c1aee06011` before
and after the PCI hold. The checker verifies this against the boot
receipt. Keep this reference scoped to this Air and pipeline settings.
The original image CRC is session-specific. No alternate pixels or
GGTT entries were written. Continuous ownership and reader retirement
for the fenced alternate remain open.

Air7,2 PR 301 base `f166087f4`, main `2ebfba776`. The opt-in peer-color
profile runs the existing ordering probe, then calibrates Pipe A on
the original framebuffer after PCI restoration and a saved checkpoint.
Scope is the Air boot recipe, display capture and receipt validation.
The calibration writes only the original visible pixels. It preserves
the padding and the alternate, with no GGTT or plane changes. The
pre-driver probe still performs the existing read-only alternate checks.

Five four-frame windows must agree on the route and backing, with
fresh frames across each transition. The original screen must return
twice and the two `0x00306090` samples must agree. Keep the second
buffer disabled until the independent ownership checks pass. Replay
the terminal log with `intel_edp_peer_dma.result(..., color=True)` after
checking its pre-driver checkpoint. Host coverage includes a failed
capture with clean restoration and a retained control failure that
prohibits further writes.

## December 12 fenced rendered frame passed on host and Q35

Air7,2 PR 301 base `bbd6932bf`, main `2ebfba776`. The
[fenced flip](../intel-bdw-primary-flip.md#rendered-flip-inside-the-air-boot-fence)
uses GPU offset `0x01080000` and preserves the firmware mappings. The
model saves, paints and restores 1,356 image pages. Both 1,484-entry
vectors and all 32 fences are checked. The CPU never maps the extra
128 display translations. The native alias diagnostic and modeled
paths now keep the display pinned on early primary-plane failure,
including loss of ownership before a surface write.

The 575 host scanout cases and 354 Q35 cases include 15 fenced flip
scenarios. Primary-plane and eDP baseline tests passed. The native
peer and alias images built. The fenced writer was compiled separately
and remains disconnected from physical boot. Logs are in the workspace
under `evidence/fenced-flip`. No installation or reboot was scheduled.
The last native result is still the PCIe inventory below.

The next hardware step requires a boot owner that keeps the tile fence,
both buffers, prior write completion and requester exclusion valid after
PCI reopening. Three four-frame CRC captures exceed the existing 100 ms
PCI limit at 60 Hz. Keep that limit. The subsequent calibration above supplies a reference
for the same Pipe A settings. The fixture's software CRC is unsuitable for hardware.

## December 12 boot bind ordering passed on host and Q35

Air7,2 PR 301 base `4bbc97d49`, main `2ebfba776`. PRs 567 and 590 remain separate.
Every Broadwell boot bind now checks peer destination completion under
the live engine ticket before accepting a fresh L3 writeback. Firmware,
proxy and peer generations must remain unchanged through rollback and
reopening. A regression test reproduced release after peer replacement
during the last clock read. The drain now rechecks ownership before release.

All 560 host scanout cases and 339 Q35 owned-page cases passed. Local
logs are in `evidence/bind` in the workspace. No installation or reboot
was scheduled. The last native return remains the PCIe inventory below.
Hardware publication stays disabled pending native proof of peer write
completion and continuous engine exclusion.

## December 12 PCIe ordering inventory passed on the Air

Release `79eb23976533d1ba` from `f9bd5fab5`, session
`000662779d176e8f-00`, reached stage 13 and released all holds.
The automatic one-shot returned to Ubuntu. The USB marker matched
the manifest and both native checkpoints agreed. PCI command returned
from 2 to 7 after 78.761 ms. All 1,484 page pairs passed under 694
monitor checks. The backing hashes matched with zero GGTT writes.

Both PCIe samples agreed. All ten downstream functions had Relaxed
Ordering and No Snoop enabled (mask `0x03ff0000`), all five root ports
had both clear, and neither sample saw request IDO or Transactions
Pending. Eight integrated masters remained outside the PCIe mask
(`0xa0fc`). Enabled attributes do not show which requests used them.
The next design must cover previously posted writes from these sources
and establish continuous engine exclusion before publishing mappings.

Air7,2 PR 301 at `47823f9fb`, main `2ebfba776`. PRs 567 and 590 remain separate.
The opt-in `peer-order` diagnostic rechecks all 26 functions under
graphics command 2, before the memory drains and after private rollback.
Both samples must fit the existing hold with 5 ms reserved for restoration.
Bit positions follow `intel_peer_pci_hold.c`. Indices 8–12 and 16–25
cover five root ports and the downstream devices including bridges.
The remaining peer masters need independent chipset evidence.

Check Device Control and ID-based ordering enables for drift. Report
Relaxed Ordering, No Snoop, request IDO and the union of Transactions
Pending observations. Fault 1 indicates timing or sequence, 2+i indicates
inventory, 32+i indicates PCIe capabilities or changed controls.
Transactions Pending describes non-posted traffic. Even identical clear
samples cannot establish continuous exclusion or posted write completion.
No GPU page table or plane writes. The previous forcewake session replays
unchanged.

## December 12 peer completion and engine hold audit

Air7,2 PR 301 at `4d04ec2d2`, main `2ebfba776`. PRs 567 and 590
remain separate. The boot drain and reset fixtures reproduced acceptance
after media queues or the arbiter became busy following the peer
completion check. A later L3 pulse could hide the interruption.
The shared guard now requires all five engine replies, closed WiDi,
the same closed arbiter and idle queues through a fresh L3 edge.
Renewed activity invalidates the attempt while retaining the hold.

Host testing passed 548 transfer cases and 24,676 display recovery
cases, including restarts on four queues and the arbiter. Q35 passed
327 owned-page cases and the display takeover suite. These are modeled
providers. The Air still needs a live destination completion provider
and continuous engine exclusion. No native reset or GGTT write was
authorized or attempted.

## December 12 forcewake request monitoring passed on the Air

Release `e188dc55e6177d56` at `adb511ed1`, session
`session-00066276d745eb2d-00`. Stage 13 replay passed. All four phases
completed with 694 monitor samples and 17 remapper checks. All request
words were `0x10000` with zero ACK, so the previous zero-mask entry
case remains host-tested only. GT status showed Wakeup Request alone
686 times, Core Active alone once and both seven times.

The CPU copied, flushed and verified 1,484 pages in 46,879 µs. All
1,484 simulated mappings were reversed and 1,484 destination pairs
rechecked. Both full GGTT scans matched and the closing frame digest
was `f71421456a483ba5`. The owner returned 7,722 µs before its deadline.
The PCI hold took 88,249 µs of 100,000 µs. PCI command, CPU mapping,
peer root and display digest returned to baseline. No GGTT stores or
plane changes occurred. Peer writes to GPU destinations, firmware and
internal requester exclusion, engine retirement and L3 completion
remain unverified.

Air7,2 PR 301 at `85b20f1d0`, main `2ebfba776`. PRs 567 and 590
remain separate. The opt-in `peer-mask` profile checks both entry
samples and every monitored read for zero requests in bits 15–0
of `0xa188`. It records zero and nonzero write masks separately and
reports their bitwise union. Require all 32 ACK bits clear and preserve
the prior core, residency, SMI, DMA, PCI and destination checks.
Older diagnostics retain exact request-word comparisons. No forcewake,
GGTT or plane writes are added. This remains a private RAM trial.

## December 12 GT signal trial refused at forcewake admission

Release `88bbe99d9af9fe7f` at `851fd55d5`, session
`session-00066276958960a4-00`. Hashes and checkpoint verified. Replay
reports stage 9, monitor fault 1 during admission, zero signal counts.
Before the drains the core read `0x10800303` and request `0x10000`.
Both subsequent pairs read core `0x40800000` and request zero, with
zero ACKs. The last pair fails the exact request comparison. The monitor
never reached the live checks that previously recorded fault 16.

[Broadwell PRM vol. 2c, p. 493](https://cdrdv2-public.intel.com/690789/intel-gfx-prm-osrc-bdw-vol-02c-commandreference-registers.pdf#page=535)
places bit 16 in the write mask. Both words have all request bits
clear. Distinguish mask readback from request state at entry, during
the draw and in replay. Keep ACK and requester checks strict.

Both memory drains completed. PCI command, CPU mapping, peer root
and display digest returned to baseline. No copied frame pages or
hardware GGTT stores. Closing destination verification remains pending.

Air7,2 PR 301 at `8a2b0733e`, main `2ebfba776`. PRs 567 and 590
remain separate. The opt-in `peer-signals` diagnostic uses the existing
private frame owner, live remapper checks and rollback with zero hardware
GGTT or plane writes. Leave the older trace profile strict.

[The Broadwell PRM, volume 12, printed pp. 22–24](https://cdrdv2-public.intel.com/690865/intel-gfx-prm-osrc-bdw-vol-12-pcie-config-registers.pdf#page=26)
defines `0x138060` bit 31 as Core Active and bit 30 as Wakeup Request.
The latter can reflect an event or a PCODE request. Neither field is
the core C-state (2–0) or power-down state (6–4). All three observed
words retain `0x00800000` in the low 30 bits, including RFO enabled.
Count the four signal combinations during the owner interval. Require
that exact low word on both entry samples and each monitored read.
Preserve forcewake, residency, SMI, destination and timing checks.
Activity is relevant to GPU access. No combination proves engine idle,
write retirement, firmware exclusion or permission to publish a mapping.

## December 12 fault 16 isolated to GT core status on the Air

Release `05849c8701a36675` at `53483f218`. Both independent three-log
sessions passed hash and checkpoint validation and stopped at stage 9.
Both captured a valid step 3 read of `0x138060` against `0x40800000`.

| Session | Phase | Sample | Observed | XOR with expected |
| --- | --- | ---: | --- | --- |
| `session-00066274f43ea49e-00` | Draw | 86 | `0xc0800000` | `0x80000000` |
| `session-0006627522ea250e-00` | Admission | 3 | `0x80800000` | `0xc0000000` |

Forcewake request and ACK matched before each failure. The comparison
stopped before the subsequent residency and final SMI checks. Both
memory drains completed. Neither run copied frame pages or wrote GGTT
entries. The PCI command, CPU mapping, peer root and display digest
returned to baseline and both owners released. Keep the full comparison
until the meaning of bits 31 and 30 is established for this hardware.
The earlier uninstrumented refusal cannot be attributed conclusively.

Air7,2 PR 301 at `a82220c75`, integration `2ebfba776`. PRs 567 and 590
remain separate. Instrument the existing DMA monitor and its receipt
without relaxing any refusal, changing the PCI budget or enabling GPU
writes. Capture the original failing read without polling it again.

## December 12 DMA monitor refused before rendering on the Air

Release `6248c923b3630e06` at `5669237ff`, session
`session-00066274c99148c0-00`. Both drains completed. Two remapper
rounds passed, including the round on entry to draw. After four good
monitor samples, fault 16 stopped stage 9 before the first frame copy.
The three earlier samples agree on core `0x40800000`, residency
`0x17d5c4`, request `0x10000` and zero ACK. The failing sample was
not recorded. Fault 16 combines read failures, forcewake request or
ACK drift, core or residency changes and the final boot CPU SMI check.
Capture the first failing operation and observed value before retrying
with the same limits. No closing destination pairs were tested.

The PCI command returned to `0x00900007` after 30,702 µs. The CPU
mapping and peer root were restored, the display digest matched and
the owner released its resources. No hardware GGTT stores occurred.
The archived logs passed integrity and checkpoint validation. Replay
correctly reports an incomplete trial.

Air7,2 PR 301, base `210b48979`, integration `2ebfba776`. PRs 567 and
590 remain separate. Extend the opt-in early boot frame owner with
live checks of both remappers, boot CPU SMI count and GT wake state.
Recheck both destinations before restoring PCI. Keep all hardware
translation, engine and plane writes disabled.

The `peer-watch` profile checks the graphics remapper between two
checks of the active peer root and invalidation results on phase entry,
every 64 samples and after the closing sweep. Each owner sample requires
the Air's prior core status, residency, forcewake and SMI count. Before
PCI restoration, reread the 1,484 upper and 1,484 tiled entries and the
fences. Keep the original 95 ms work deadline within the 100 ms hold.
Host fault injection covered 1,957 live checks and 2,968 mapping reads.
This detects drift at the observations. In-flight peer writes to GPU
destinations, intervening firmware activity and engine or L3 completion
remain outside this evidence. No authority to change the GGTT follows.

## December 12 early boot frame owner passed on the Air

Release `ddbef46c95af1674` at `8a6dc8ec1`, session
`session-0006627451097843-00`. Stage 13 replay passed. Both memory
drains completed before the owner entered. Phase 5 returned after 667
checks in 48,273 µs. The CPU copied, flushed and verified 1,484 pages
in 41,002 µs. All 1,484 simulated mappings rolled back before PCI
restoration. The full PCI hold took 67,448 µs of the 100,000 µs budget.
The independent RAM check matched digest `f71421456a483ba5` across
all pages. The CPU split, peer root and PCI command were restored
and the driver released its resources. No hardware GGTT stores, engine
submission, reset or plane switch occurred.

Outstanding work includes firmware and internal requester exclusion,
retirement of writes targeting GPU registers, engine and cache retirement,
and an independent check of translated access before scanout.

## December 12 CPU graphics register exclusion passed on the Air

Release `1134b16437e81475` at `da147a852`, session
`session-0006626a5497ed6f-00`. Stage 13 replay passed. Both CPU walks
found only the expected read-only BAR0 mappings (17 opening, 29 closing)
and no direct mapping of the physical GGTT. All three ordered upper
entry checks passed. Pipe A advanced from frame 622 to 721. Both full
GGTT scans matched, all 1,484 simulated replacements were reversed,
and the closing RAM image matched all 1,484 pages in 7,509 µs.
CPU mapping, PCI command, peer root and display digest returned to
baseline. No hardware GGTT stores or plane changes occurred. Peer
posted writes, firmware and internal requester exclusion, engine
completion and L3 writeback remain unverified.

Air7,2 PR 301 at `8b9b10642`, integration base `2ebfba776`. PR 567
(Air6,1) and PR 590 (Pro11,2) remain separate. Check the full graphics
BAR0 and physical table backing under the Air CPU split and peer root.
Use the existing alias inventory, mapping rehearsal and private frame
checks. Keep GPU writes disabled.

Profile `intel-edp-peer-bar-v1` requires CR0.WP and interrupts masked.
At both ends of the mapping trial, walk the CPU root for every page
of the 16 MiB BAR and the physical 8 MiB table at `0x8b800000`. Require
the physical backing absent and BAR0 absent except the exact 17 opening
or 29 closing supervisor-only, NX, read-only UC aliases. The active
split restricts temporary graphics mappings to read-only scratch and
sampling pages. Check the CPU guard epoch and peer root throughout.

Order CPU stores before the two Pipe A frame reads and before reads
of the first and last upper GGTT words at each of the three PCI hold
samples. These reads concern the issuing CPU only. They provide no
peer destination, SMM, engine, or L3 retirement proof. See the
[device I/O ordering reference](https://docs.kernel.org/driver-api/device-io.html).
Run `make test-air-mailbox-split` for the full alias fault matrix.

## December 12 upper framebuffer mapping rehearsal passed on the Air

Release `902c0f65f6e736fa` at `7e1398fdb`, session
`session-0006626a2e248b8a-00`. Stage 13 replay passed. All six ME
and CPU remap samples matched the locked layout. All four active
DMA tree checks passed. Both full GGTT scans matched. The RAM rehearsal
encoded and reversed all 1,484 entries for the image at `0x411000`
with replacement digest `0x587901ced03ce401`. The closing readback
matched all 1,484 pages in 7,515 µs. CPU mapping, graphics command,
peer root and display digest returned to baseline. No hardware GGTT
stores or display switches occurred. Posted write completion, continuous
firmware and internal GPU exclusion, and engine and L3 completion remain
open.

PR 301 at `98d9b233b`, integration base `2ebfba776`. Air6,1 PR 567
and Pro11,2 PR 590 are separate. Check Management Engine and CPU
remap boundaries inside the active Air7,2 shadow trial and rehearse
the full GPU-only mapping and rollback in ordinary RAM. This uses the
existing GGTT encoder, CPU image verifier and peer DMA checks.

The opt-in `intel-edp-peer-plan-v1` diagnostic captures all 1,484
original words from the first scan at GPU offset `0xffa00000`. After
the second full scan it encodes the verified RAM image, compares every
entry in a separate simulation vector, and restores that vector in
reverse order. Replay recomputes the expected replacement digest from
the same session's private address. No hardware PTE or plane stores.
The simulated vector is disposable even if the trial stops early.

Require the [Air ME memory layout](../intel-bdw-primary-range.md#management-engine-memory-decode-on-air72)
with ME enable and lock, locked remap base and limit, and low private
RAM below graphics stolen memory. Sample once before drawing, three
times during the PCI hold, and around the rehearsal and final readback.
The [Intel system agent datasheet, sections 2.14, 3.1.19–20 and 3.1.30–31](https://www.mouser.com/pdfdocs/5th-gen-core-family-datasheet-vol-2.pdf)
describes VCm bypass and register locks. Matching constraints only
address this dedicated ME path. SMM, earlier posted transactions,
internal GPU work and L3 retirement remain independent gates. The
upper range has no direct BAR2 address. Its inherited words still
alias the first framebuffer page, so keep the original display pinned.
Run `make test-intel-peer-dma-tables` for corruption and hold-loss tests.

## December 12 CPU-rendered private image passed on the Air

Release `24e29af85bfd88f9` at `01fb08225`, session
`session-00066269f5d0e87d-00`. Stage 13 replay passed. The first copy,
flush and readback took 45,945 µs. After both system-memory drains
and the closing GGTT scan, the 7,737 µs recheck matched all 1,484 pages
at `0x411000` without redrawing. Both digests were `0xf71421456a483ba5`.
All four active DMA tree checks passed and both 1,048,576-entry GGTT
scans matched. The CPU mapping, peer root, PCI command and display
digest returned to baseline. The private image remained reserved in
RAM through reset. No display switch or GPU write grant was tested.

Air7,2 PR 301 at `9d3e720e1`, integration base `2ebfba776`. Air6,1
PR 567 and Pro11,2 PR 590 remain independent. Audit the encoded Air
mailbox VT-d tree and test an independent X-tiled RAM image across
both system-memory drains and the closing GGTT scan. Keep the upper
reservation, peer root and CPU guard in place. No plane, pixel aperture
or GGTT stores. This work depends on the existing private image codec,
peer DMA harness and recovery path.

Use `intel-edp-peer-shadow-v1` only for the Air. Check all root and
context entries, the single high-level pointer and every reachable
translation word against the Air identity policy. Require canonical
child addresses, exact page permissions and no alternate mappings.
The last arena page stays available for the CPU split. Recheck the
tree before enabling translation, then four times under the live root
around the first and second image observations. Render once after the
first GGTT scan. After PCI command restoration and the second GGTT scan,
decode every word again including the 128-page fetch tail without
repairing the image. Require both digests `0xf71421456a483ba5` before
accepting the diagnostic. Preserve the two-second census limit.

For CPU rendering, reserve space above BAR2 to avoid a linear aperture
route to the new image. This allows deferring blitter submission and
accelerated rendering. It still requires exclusive GGTT control,
retirement of prior register/table writes, firmware and internal GPU
exclusion, engine and cache completion and a translated access witness
before publishing a new backing. Matching snapshots cannot grant those
rights. The private allocation stays reserved until reset.

## December 12 GPU destination layout passed on the Air

Release `e37712f31540d80e` at `066066821`, session
`session-00066269b7869ff8-00`. Stage 13 replay passed. Both full
GGTT scans matched the expected layout and digest, with zero mismatches
and six successful host decode samples. The second pass retired all
2,041 temporary mappings and reused seven pinned pages. The GPU command,
peer root, CPU mapping and display digest returned to baseline. No loans
were retained. Posted write completion, engine retirement and L3 flush
remain unproven.

PR 301, main `2ebfba776`. The Air-only `intel-edp-peer-route-v1`
profile checks all 1,048,576 GGTT words twice under one CPU guard and
peer root. The first pass precedes the graphics command hold. The
second follows command restoration and precedes peer restoration.
Each word must match the EG2 layout. Slots 0 through 16382 map
consecutive pages from `0x8c001000` with flags 1. The suffix repeats
`0x8c001001`. Both hashes must be `0xc9a9606e1812d325`. A nonzero
mismatch field identifies the first differing slot plus one.

Require the host stolen-memory boundaries and graphics BARs before
the initial scan, at all three held samples, and around the second
scan. Keep the existing fence, DMA, firmware and display requirements.
Recheck every entry for private RAM overlap. The second scan borrows
2,041 scratch mappings and reads seven existing pinned pages without
adding aliases. Preserve the original deadlines and restoration reserve.
Test with `make test-intel-peer-dma-tables` and the paired drain suite.

This checks for other GGTT routes to the fenced candidate and for
unexpected mappings of the private frame. Cached translations and
transactions in flight are outside the observation. DMI VC0 can
carry GMADR writes but provides no matching GMADR read operation
([Broadwell system agent datasheet, p. 35](https://www.mouser.com/pdfdocs/5th-gen-core-family-datasheet-vol-2.pdf#page=35)).
CPU reads of GGTT words cannot certify arrival of another requester's
posted writes. The peer retirement gate remains closed. No GGTT,
candidate pixel or plane writes are authorized by this profile.

## December 12 paired system memory drains and closing checks passed on the Air

Release `95839c4fe71000a0` at `f5402df46`, session
`session-0006626988b0a5e1-00`. Replay verified stage 13. Both drains
completed inside the same 12,922 µs PCI hold. The peer drain took
80 µs with 37 checks. The graphics drain started 4 µs later and took
1,920 µs. Each range matched all 4,452 comparisons across three passes.
Both display audio observations completed. PCH samples matched and the
mailbox route was stable across 278 checks. The GPU command, peer root,
CPU mapping and display digest returned to baseline. No loans were
retained and no GGTT entries were written.

This qualifies the paired system memory diagnostic. Earlier posted
writes to GPU destinations, continuous firmware and internal requester
exclusion, engine and L3 completion and page flipping remain unverified.

## December 12 paired drains observed, closing proxy observation incomplete

Release `3c9bf77c6fb9e223` at `12ec61c5c`, session
`session-0006626973b550ab-00`. The peer memory drain completed in
80 µs with 37 checks. The graphics drain followed four microseconds
later and took 1,922 µs. Both occurred in the same 18,650 µs PCI
hold. All 4,452 upper and 4,452 alternate comparisons matched.
The original PCI command, peer root, CPU mapping and display digest
returned. All loans were released and no GGTT writes occurred.

Stage 9 is incomplete. Only one proxy sample and one PCH sample
were recorded. The final mailbox stability check was never reached.
The 17 permanent trial mappings and 12 drain mappings occupied
all 29 slots before the final two temporary display audio mappings.
The first additional mapping was therefore guaranteed to fail.
This result cannot establish a firmware change or GPU completion.

The retry reserves 31 slots, checks capacity before switching and
keeps both closing mappings subject to the original admission rules.
The proxy fixture reproduces refusal at 29 and 30 slots and checks
successful observation and retirement at 31. Require stage 13,
both samples and stable routing in a new native session.

PR 301, integration main `2ebfba776`. The Air-only
`intel-edp-peer-retire-v1` diagnostic extends the joint isolation
trial. The previous peer drain on release occurred after the GPU PCI
command was restored. This profile adds one global IOTLB read/write
drain on the active peer unit while the GPU command is 2. It must
follow sample 0 and precede the graphics remapper drain. The separate
release drain stays mandatory. Expect 14 peer writes, a fresh global
acknowledgement with high word `0x12030000`, stable translation and
interrupt table pointers, no faults and no deadline extension.

Both drains must occur inside one PCI hold under the same CPU guard.
Pin all three read-only upper GGTT pages in addition to the four
alternate pages. Compare every one of the 1,484 upper candidate
translations to the inherited fallback before the drains, after both
drains and after frame progress. Require 4,452 matches on each range.
No write to a GPU translation, plane or candidate pixel is permitted.
Retain on uncertain DMA return. A halt may precede USB logging.

The coverage boundary is [Intel VT-d §6.5, draining of requests](https://cdrdv2-public.intel.com/831418/vt-directed-io-spec.pdf#page=136).
This establishes evidence for system memory only. The three comparisons
can detect drift. They cannot prove that every posted write to a GPU
destination arrived. Broadwell permits DMI GMADR writes in a path
that lacks GMADR reads ([processor datasheet §2.13](https://www.mouser.com/pdfdocs/5th-gen-core-family-datasheet-vol-2.pdf#page=35)).
Require a separate ordering guarantee for each covered writer and
destination before crediting peer retirement. Firmware and internal
requester exclusion, fresh engine completions and a subsequent L3
acknowledgement remain open. Replay rejects any such credit here.

Use `make test-intel-peer-dma-control test-intel-peer-dma-tables`,
`make test-intel-peer-dma-q35`, and the CPU split tests below.
The Q35 test substitutes Air capability values while executing the
additional command against the emulated IOMMU.

## December 12 joint peer DMA exclusion passed on the Air

Release `9dba1974cc698542` from `4fc0fcc78`, session
`session-000662693ed688ed-00`. Native replay matched the checkpoint
and exit at stage 13. The 14-page peer root at `0x401000` matched
digest `0x4b2805f5c2132adc`. All three PCI inventories matched.
The full 1,048,576-entry GGTT scan found no alternate surface aliases.
All 1,484 fenced translations matched on each of three passes.

The graphics VT-d drain completed in 1,931 µs within a 9,074 µs
PCI interval. Command `0x900007` returned after the hold at `0x900002`.
The peer root returned to `0x8afa8000`. The mailbox route passed
264 checks. Guard epoch 1 closed at stage 3, both absence scans passed
and all 512 CPU translations returned under entry `0x8ac000a3`.
The display digest matched, all loans returned and GGTT writes were zero.
This validates the bounded diagnostic only. Full ownership and tear-free
presentation remain open.

PR 301, integration main `2ebfba776`. On this Air only,
`intel-edp-peer-isolate-v1` nests the existing peer root switch,
full GGTT census and graphics drain inside the reversible CPU split.
Require matching mailbox, display audio, alternate surface and routing
receipts, three PCI inventories, both DMA units restored, the same
guard epoch through close and the full split restoration record.
The temporary page table occupies the last of 16 peer-denied arena
pages. It must lie beyond the independently reconstructed DMA tables.

During the callback only, an active guard can admit the graphics
remapper scratch page, read-only backing checks and ten fixed
read-only sample slots. The peer remapper alias may only be retired.
Existing guard checks still apply. A failed return with unknown
DMA state keeps the guard and table live and halts before USB.
The CPU-only split profile continues to block all public mutations.

Run the split guest and host tests below and `make test-intel-peer-dma-q35`.
The latter checks the temporary table address with three emulated peers.
The exclusion is limited to the live peer root. It does not cover earlier
posted writes to GPU destinations, continuous SMM or internal GPU access,
or fresh engine and L3 completion. No GGTT writes, private pixel writes
or plane switch. The existing firmware framebuffer remains active.

## December 12 reversible CPU split passed on the Air

Release `211c87db7e13d12e` from `14715b96c`, session
`session-000662690af9ab26-00`. Guard epoch 1 reached stage 3.
Both absence checks passed, 509 neighbors survived and all 512
translations returned after 1,030 invalidations. The restored entry
matched `0x8ac000a3`. Both display digests matched and the arena was
released. No PCI command, remapper or GGTT writes occurred.

PR 301 at `98f75fd2b`, integration main `2ebfba776`. Only the
`intel-edp-peer-split-v1` profile enters this trial. It prepares the
mailbox peer tables but never activates them. Its peer remapper alias
is read-only. The CPU uses the unused final page of the verified
16-page arena for the temporary page table. All public VMM mutations
are refused while the split is in progress.

Admission requires the exact `0x8ac000a3` direct-map entry, one
translation of each mailbox page, CPU0 with interrupts masked, sole
kernel root, the reserved NVS range and the earlier display checks.
Both page-size changes preserve the translations across the change.
Only at 4 KiB granularity are indices 259–261 removed and reinstated.
The code invalidates all 512 addresses after each page-size change,
plus the three affected pages after each change in presence. See
[Intel SDM 3A §4.10.4.2](https://www.intel.la/content/dam/www/public/us/en/documents/manuals/64-ia-32-architectures-software-developer-vol-3a-part-1-manual.pdf#page=147).

Require two whole-root absence checks around the full reserved guard,
509 preserved neighbors, guard stage 3 and 512 restored translations.
Restoration carries any neighbor dirty bit into the original leaf.
A refused guard must still roll back. An uncertain live table or guard
must retain its storage and halt before USB initialization. Require
unchanged display digest, firmware routing, both wireless observations
and zero PCI command, remapper or GGTT writes.

Run `make test-air-mailbox-split` and `bash tools/test_air_split_guest.sh`.
On the Air also use `bash tools/test_air_split_guest.sh --kvm`.
The disposable Q35 RAM fixture warmed all 512 translations, observed
exactly three nonpresent faults and checked every page on rollback
and success under TCG and KVM. The native code never probes mailbox
contents. Neither CPU test supplies SMM or device exclusion, posted
write retirement, fresh engine/L3 completion or scanout authority.

## December 12 direct-map conflict confirmed on the Air

Release `4c1a9b5a68d64eb6` at `77646c7f0`, session
`session-00066268c5b6eaeb-00`. The stage 5 admission failure and
all six follow-up scans identified the same level 3 entry
`0x8ac000a3`. The writable supervisor mapping has NX clear and
PAT index 0. Its 2 MiB physical interval is `[0x8ac00000,0x8ae00000)`
at direct-map offset `0xffff800000000000`. Each page in
`[0x8ad03000,0x8ad06000)` had exactly one translation both before
and after the temporary MMIO mappings retired.

The mapping diagnosis is complete. Ownership remains blocked by
`VMM_ALIAS_PRESENT`. The peer root never switched, no PCI command,
remapper or GGTT writes occurred, and the display lease was released.
Before changing this mapping, verify a reversible split in host tests
that preserves the other 509 pages, cache attributes, translation
invalidation and restoration. Keep the admission check mandatory.

PR 301 at `ad398dc4a` with integration main `2ebfba776`. The same
`peer-mailbox` recipe now emits mailbox receipt version 2. A stage 5
CPU guard refusal for an existing mapping must include seven
`intel-peer-alias` rows. Slot 0 preserves the actual first leaf from
guard admission, including its virtual and physical bases, level, size,
raw entry and effective R/W, user and NX bits across all ancestors.

Slots 1–3 count mappings of each OpRegion page and report the first
leaf for each. Slots 4–6 repeat the scans after the temporary MMIO
aliases have retired, still under the display pin. Only page tables
are read. An interrupted scan is invalid even if no leaf was recorded.
The decoder checks leaf geometry and permissions, derives the PAT
index and compares against the logged direct-map offset. A direct-map
address alone does not identify who installed a translation. Counts
above one require further investigation of the additional aliases.

The original guard remains mandatory. A completed mapping diagnosis
on refusal leaves the ownership trial incomplete. It cannot reenter
the switch path. If admission succeeds, the existing reversible
mailbox trial runs. No GGTT writes or plane changes are enabled.
The VMM host fixtures covered 4 KiB, 2 MiB and 1 GiB leaves, duplicate
aliases, ancestor restrictions and interrupted scans.

## December 11 firmware mailbox trial stopped at CPU guard admission

Release `0eab623b22da6101` on `acf8dd8bb`, session
`session-000662688dbe9103-00`, stopped at stage 5. The NVS resource
and first routing check passed. The 14-page peer table matched the
expected digest `0x4b2805f5c2132adc` and was released without activation.
The CPU guard reported `VMM_ALIAS_PRESENT` (12) before issuing an epoch.
There were zero PCI command, remapper or GGTT writes. No graphics
drain took place. The display lease and interval were released.

The new OpRegion span is a suspect. The receipt records only the
reason, so it cannot identify the conflicting page or mapping rights.
Preserve the refusal and capture the VMM conflict detail (physical
and virtual leaf, size, level and entry flags) before considering any
mapping change. Do not repeat this release to determine the address.

PR 301 on `dfe1b513e`, integration main `2ebfba776`. The opt-in
`intel-edp-peer-mailbox-v1` trial preserves the display audio profile
and adds a fourth reserved CPU span. The unaligned 8 KiB graphics
OpRegion at `0x8ad03190` must occupy three pages in one ACPI NVS
resource. The guard rejects even a read alias. The peer root also
excludes those three pages, the PCH trap page and both VT-d units.

Require ASLS and SWSCI to match the reference values throughout the
inventory and graphics root checks. Also check PCH routing, PMCON,
SMI enable and CPU SMI count. Require matching PCH status and trap
samples before and after the trial. No mailbox access, SMI masking,
GGTT store or plane switch. An uncertain restoration can halt before
USB logging. The sample checks do not exclude SMM or internal device
traffic, retire earlier peer writes or establish fresh GT completion.

Q35 exercised DMA reads and writes to all three OpRegion pages and
checked reachable neighbors. Host tests checked the trap and remapper
holes without writing those registers. Require a reconstructed table
digest on replay and the full proxy and surface evidence.

## December 11 display audio exclusion diagnostic passed on the Air

Release `57463dbc51c70def` from `ee75df7e2` reached stage 13 in
`session-00066267eb7d0a57-00`. The 12-page peer root matched the
reconstructed HDA exclusion policy. All 454 endpoint checks passed.
Both samples matched with video function zero, codec `0x80862808`,
audio control `0x540`, well `0x40000000` and SMI count 12.

The guard covered 1,484 alternate pages. Three translation passes
matched and six display samples found no blockers. The graphics
remapper drain took 1,207 µs within an 8,677 µs PCI interval.
The PCI command and original peer root were restored, all loans
returned and the CPU guard closed without a fault.

The opt-in `intel-edp-peer-proxy-v1` profile extends the surface
trial with CPU and peer exclusions for all four pages of display HDA
at `0xc1610000`. It checks 00:03.0 identity, BARs and command during
the three inventories and on graphics root checks. The controller
remains enabled. The CPU guard now uses all twelve port slots.

The two short-lived read-only GPU aliases must retire before guard
entry. After restoration and guard close the second observation must
match the first, including the video fuse and function, powered audio
well, codec identity, wireless audio control and CPU SMI count.
Acceptance requires both observations, all surface checks and a
reconstructed peer root digest that includes the HDA hole. Q35 tested
denied DMA reads and writes with three requesters and reachable
neighbors. Host tests cover mapping conflicts, observation failures
and endpoint drift.

A matching sample pair cannot rule out intervening activity. Firmware
and internal requester exclusion, earlier posted write retirement and
fresh engine and L3 completion remain open. No GGTT or scanout changes.

## December 11 alternate surface CPU guard verified

Release `38b47fcc7787941c` on `9ff6c6c18` reached stage 13 in
`session-000662678ba4dc55-00`. Guard epoch 1 covered all 1,484 pages
at physical `0x8d081000` and CPU aperture `0xb1080000`. Four GGTT
register pages stayed pinned read-only. All three translation passes
matched. The six display samples surrounding those passes found zero
blockers and a stable wireless-video fuse value of `0x20100042`.

The graphics VT-d drain took 1,137 µs during a 12,371 µs PCI interval.
The original PCI command and peer root returned, and the display,
GGTT and peer-table digests matched the preceding trial. The guard
closed without a fault. There were no GGTT stores or plane switches.

The CPU exclusion lasted for this diagnostic only. No RC6 residency
advance was observed. Sampled readers cannot establish continuous
firmware or display-proxy exclusion. Prior posted writes and fresh
five-engine and subsequent L3 completion remain unverified.

### Alternate surface CPU and display reader scope

Air7,2 PR 301 at `a55401cda`, main `2ebfba776`. PRs 567 and 590
remain separate. Extend the reserved-memory guard and the opt-in peer
diagnostic. The previous CPU guard covered the original physical span,
the linear test span at GPU offset `0x03040000` and eight submission
pages. Its three fenced PTE observations did not guard the alternate
physical span or its CPU aperture. Add both under that same guard,
pin the four PTE register pages read-only, and sample hardware readers
around each pass. No changes to the active surface or its translations.
No GPU write grant follows from CPU exclusion or sampled readers.

## December 11 native fenced translation checks passed

Air7,2 release `873dd9169f3f6db5` on `586ceeda7` completed stage 13 in
`session-000662675c9d7de1-00`. The 11-page peer root at `0x401000`
matched the independent reconstruction (digest `0xa2a85e4dfb6284e4`).
It excluded the graphics RMRR, both graphics BARs, private RAM and
the table arena from new requests through that remapper.

The full 1,048,576-entry GGTT digest matched the previous trial.
All 1,484 alternate entries matched physical base `0x8d081000` with
zero outside aliases. The three additional reads of the full vector
and fence checks passed before and after the graphics VT-d drain and
after a frame advance. The drain took 1,136 µs in a 20,126 µs PCI
window. Graphics Command returned from 0x0002 to 0x0007, the peer root
returned to `0x8afa8000`, and Pipe A retained digest `0x012970c1aee06011`.
There were zero GGTT stores. The original surface stayed active.

All three GT samples reported `0x40800000` on both core reads and no
RC6 residency change. They do not demonstrate a parked GPU. Matching
PCH samples do not exclude firmware writers. Before modifying the
alternate surface, establish continuous firmware and display proxy
exclusion, prior peer write retirement, and fresh responses from all
five engines followed by L3 completion during the same hold.

### Fenced range drain scope

PR 301 at `8a534dc0d`, main `2ebfba776`. Air6,1 and Pro11,2 remain separate.
For `peer-fenced-drain` only, use the Air peer root that omits the
graphics RMRR as well as both BARs, the table arena and private RAM.
Check the full existing alternate PTE vector around the graphics
remapper drain under the original display pin. Keep PCI memory decode
active and restore both controllers. No pixel, fence, plane or GGTT
writes. This narrows peer access during the test only. It supplies no
firmware or proxy exclusion and no retirement of earlier peer writes.

## December 11 private framebuffer verified in RAM

Release `b5b8ba3b8e78f4d0` on `b2373bb4d` completed stage 13 in
`session-0006626717880b26-00`. Both snapshots agree. The private image
at `0x411000` passed copy, flush and readback across all 1,484 pages
in 29,200 µs including the closing checks. The word digest matched.
The full peer interval lasted 777,961 µs. All 2,048 table mappings
retired, the original peer root returned, and the Pipe A digest stayed
`0x012970c1aee06011` with zero GGTT and PCI command writes.

The separate fenced range at GPU offset `0x01080000` matched 1,484
pages starting at physical `0x8d081000` with zero observed GGTT aliases.
This observation does not establish ownership of those pages. The image
verified in this trial stayed in ordinary RAM and was never scanned out.

### Trial scope

PR 301 at `035929fc1`, integration main `2ebfba776`. PRs 567 and 590
remain separate. Add an opt-in private image test to the Air7,2 peer
remapper diagnostic, with shared X-tile conversion, receipt validation
and host/guest fixtures. Require the full GGTT census and original
Pipe A pin before CPU stores to reserved ordinary RAM. Do not change
any GGTT entries or the active plane. This tests the second image and
peer isolation before a separate GPU mapping and retirement trial.

Use `--intel-edp-span-handoff=peer-frame` only for this diagnostic.
It temporarily switches the live peer VT-d root. Require all 1,048,576
GGTT entries checked and all 1,484 candidate slots still pointing at
the inherited fallback. The image uses 1440×900 XRGB pixels, a 6144-byte
tiled pitch and 128 zeroed fetch-tail pages. Expect 1,484 pages copied,
flushed and verified, word digest `0xf71421456a483ba5`, and the original
root and panel verified before USB. An uncertain restore can halt the
machine before logging. Keep the RAM reserved until reset.

A pass gives no authority to replace a GPU mapping. Firmware and display
proxy exclusion, retirement of prior writes and fresh engine and L3
completion under the same hold remain open.

## December 11 native EFI audit and clone verified

Release `f2428840e707fd10` on `9f8865fd3` matched the pre-boot nonce
and USB session `session-00066266d4e8083e-00`. The two EFI samples
agreed across all 87 pages and 48 translated contexts. Both passed
`0x763b8000`. Neither passthrough nor device-TLB contexts were present.
The kernel matched the source digest `0xbbce203ba8645935` and the
unpublished clone at `0x3ff7f000` with digest `0xb974daa081e72a4f`.
Both arenas remained reserved with no observed writable alias in the
audited tree. The incumbent root and IRTA remained `0x8afa8000` and
`0x8afa7007`. Pipe A backing digest `012970c1aee06011` stayed unchanged.
PCI, VT-d and GGTT write counters were zero.

The include-all table still maps requester IDs 0x10–0x17 writable to
reserved graphics backing. Only 00:02.0 returned a PCI identity. The
graphics remapper was disabled. These mappings alone cannot establish
which requesters issued traffic. A live exclusion of peer, firmware and
display-proxy access, retirement of earlier writes and fresh five-engine
and L3 completion under the same hold remain prerequisites for a bind.

All three USB logs and both EFI records were archived and hash checked.
The earlier logs matched their archive. Ubuntu returned, the USB was
unmounted, and offline exFAT, allocation, headroom and writable checks
passed. Ubuntu remained default with console recovery `ae7b5048c0683033`.
This accepts the read-only handoff only. No scanout flip was attempted.

## December 11 native return and EFI audit follow-up

The console baseline `ae7b5048c0683033` passed the attended display,
keyboard, workspace write, sync, unmount and Ubuntu return checks.
The test file matched on Ubuntu. The console remains the previous
GRUB entry and has an independently verified copy outside the build.

Air7,2 release `cb7dc61be4b41557` on `6926b3c3d` matched USB session
`session-0006626699c92dda-00` and the pre-boot EFI nonce. Both EFI
register samples matched the kernel's incumbent root and interrupt
table. The kernel reached stage 12 with unchanged Pipe A backing and
zero PCI, remapper and GGTT writes. The combined audit is incomplete.
Both EFI walks stopped after 44 pages at `0x763b8000`, inside the same
Boot Services Data descriptor `[0x763a9000, 0x763ce000)` with attributes
`0xf`. No lifetime or clone record was published. The five raw files
were archived and hash checked. Offline media checks passed before the retry.

Scope on PR 301 is the Air-only EFI table reader and its host fixture.
Recognize the observed descriptor only at the matched root and IRTA,
retain the 128-page ceiling and validate both boundaries. This supplies
no authority to switch roots, change translations or flip the panel.

The fixture reproduced the refusal on the original reader. The revised
reader passed the descriptor replay, type and attribute refusal, boundary
and identity checks, all five Zig cases, 21 peer parser cases and four
Q35 loader modes. The native repeat is recorded above.

## December 11 restart on PR 301

Local base `5ccabb821`, main `2ebfba776`. Audit the Broadwell primary
flip, presenter and scanout transfer tests at the handoff from a latched
surface to reader retirement. Reproduce a changed live or queued surface
and verify both buffers remain pinned. This depends on the existing
exclusive provider contract. Air6,1 PR 567 and Pro11,2 PR 590 are separate.
This Ubuntu installation has an active 1440×900 eDP panel, Intel
`8086:1626` with subsystem `106b:011b`, and a newly connected exFAT
volume. No earlier session was present on that volume. The EFI partition
has Ubuntu and fallback loaders only. Historical SrvrOS boot and recovery
state does not apply here.

At the branch tip, only the host and Q35 fixtures call
`intel_bdw_present_attach`. The ordinary boot retains the inherited
framebuffer. The native alias trial exercises a change of GPU address
over the same backing. Neither that result nor the equivalent VT-d root
test provides two independently writable images. Do not promote these
to a native provider. The next hardware gate remains a held exclusion
of peer, firmware and display-proxy writers, retirement of earlier
writes and fresh engine/L3 completion before changing translations.
The [presentation contract](../intel-bdw-primary-flip.md#fixed-mode-presentation-lifetime)
describes the CPU alias and retirement requirements after ownership.

The old presenter accepted a requeued original surface while waiting
for retirement. The new cases cover a requeue, a live reversal, a change
inside the retirement callback, a wrong CPU alias, loss after 64 KiB and
failed visibility. All 536 host transfer modes and 315 guest modes passed,
along with private staging, primary flip controls and sanitizers, 100,000
lifetime interleavings, Q35 DMA and all four loader modes. The four changed
C files compiled with the freestanding 2 KiB frame check. The workspace
console release passed Ubuntu EFI chainload, RAM root and USB input in
QEMU. No native driver was enabled or booted.

## Current Air7,2 work on PR 301

The active-root handoff starts at `2bcb45752` against main `9e5071e63`.
Air6,1 PR 567 and Pro11,2 PR 590 remain separate. Scope is the EFI peer
root receipt, the existing peer-remapper controller and its Q35 loader
fixture. Carry the exact prepared root and its original disabled state
into the kernel, and make kernel admission depend on the live remapper
and the reserved table contents. Keep the original Pipe A backing
pinned. Check that a missing, replaced or retired root cannot grant
ownership or completion of any GPU operation.

Source `5bfdf0813` passed the Q35 activation, wrong-root refusal,
read-only adoption and predecessor restoration. Native read-only release
`d93ba7b3666deafa` matched USB session `session-000661adfe7c733c-00`.
All three log hashes, offline exFAT and unmount verified. The one-shot
was consumed and Ubuntu returned at 1%. The kernel preflight kept the
original Pipe A backing digest `012970c1aee06011` and observed disabled
peer root `0x8afa8000`. PCI, peer-remapper and GGTT store counts were
zero. The pre-driver and terminal EFI rows agreed on `matched=0` with
no root or digest. The run closed as incomplete. The firmware root,
IRTA match and live requester and GPU completion remain unverified.

Review found that the EFI PCI Root Bridge I/O declaration omitted
`CopyMem` ahead of `SegmentNumber`. This made the segment check read the
preceding firmware function pointer. The corrected declaration checks
the x64 member offset. All three Q35 boots passed after the fixture began
using OVMF's real protocol to select segment zero and read the host bridge
PCI ID. [EDK II PCI Root Bridge protocol](https://github.com/tianocore/edk2/blob/master/MdePkg/Include/Protocol/PciRootBridgeIo.h)

Corrected native release `cf38a825aa0894e6` at source `e3457a314`
matched USB session `session-000661aeaffc6ff6-00`. All three hashes and
the offline exFAT check passed, the USB was unmounted, the one-shot was
consumed, and Ubuntu returned at 1%. Stage 12 preserved Pipe A backing
digest `012970c1aee06011` and the disabled peer root `0x8afa8000`, with
zero PCI, remapper and GGTT stores. The EFI rows still agree on
`matched=0` with no root or digest, so the EFI table and the incumbent
IRTA comparison remain unverified. The run closed as incomplete.

The next preflight saves the release-bound GRUB load status and the
EFI helper's entry and final outcome on the ESP. A refusal records the
first failed EFI stage, and successful publication can be compared
with the kernel's USB import row. The helper writes its receipt around
the sampling interval and preserves the existing admission checks.
This instrumentation supplies no requester hold or GPU completion.

Instrumented release `64808e842966cd83` at source `191856d38` matched
USB session `session-000661af612170aa-00`. GRUB loaded the helper, which
completed display and DMAR validation and refused the firmware-time peer
remapper as `ForeignPeerState`. The kernel saw no prepared root. It
completed its separate stage 12 with the original Pipe A backing digest
`012970c1aee06011` and disabled peer root `0x8afa8000`. The EFI nonce,
all three USB hashes, offline exFAT, unmount and the consumed one-shot
verified. Ubuntu returned at 1%. PCI, peer-remapper and GGTT stores were
zero. The run closed as incomplete. The next check records the peer
remapper registers before Limine so we can identify which requirement
refused and compare it with the kernel's post-Limine view.

Release `590d6ac904661467` at source `89aa8e841` matched session
`session-000661afad3eddac-00`. Both bookend reads reported firmware
GSTS `0xc3000000` with DMA translation and interrupt remapping enabled.
The other gates agreed with the Air profile. The incumbent root was
`0x8afa8000` and IRTA was `0x8afa7007`. The kernel passed stage 12 with
its disabled GSTS `0x41000000` and the same root. That run did not
record post-Limine IRTA. The EFI nonce, USB hashes, offline exFAT and
unmount verified, the one-shot was consumed, and Ubuntu returned at 1%.
Pipe A kept backing digest `012970c1aee06011` and SrvrOS issued zero
PCI, remapper and GGTT stores. The prepared-root checkpoint remained
incomplete. [Intel VT-d GSTS](https://cdrdv2-public.intel.com/831418/vt-directed-io-spec.pdf#page=258) · [Pinned Limine protocol](https://github.com/Limine-Bootloader/limine-protocol/blob/3a0526b700e356f0eac1b71a77697b3fd1c707a3/PROTOCOL.md)

The next image admits the observed active EFI state for preparation of
unpublished tables. It brackets the firmware snapshot, keeps both
incumbent pages outside the candidate arena, and checks the root and
IRTA again in the kernel's disabled state. This stage grants no live
requester or GPU completion authority.

Release `070a67fdfff77dc0` at source `e552b8dd7` matched session
`session-000661afe6c3f9cb-00`. EFI published root `0x0ffee000` and the
kernel independently matched the complete table digest
`a9918b1565b778be`. The EFI bookends agreed on every sampled register.
Across Limine, GSTS changed from `0xc3000000` to `0x41000000`; the
incumbent root `0x8afa8000` and IRTA `0x8afa7007` stayed unchanged.
Pipe A retained digest `012970c1aee06011`. All three USB hashes, exFAT,
unmount, consumed one-shot and Ubuntu return at 1% verified. SrvrOS
issued zero PCI, VT-d and GGTT stores. This closes read-only preparation.

The next checkpoint on PR 301 audits the current firmware peer root
before Limine. Scope is the guarded EFI table reader and its host and
Q35 checks. The EFI reader follows legacy root, context and
second-level tables inside the Air's observed reserved RAM and checks
the EFI memory descriptor before reading each page. It separately
counts passthrough and device-TLB contexts and reports effective
translated writes to GMADR, GTTMMADR and the graphics RMRR. Both
observations must agree. An unexpected pointer or format returns the
first refused page. The audit leaves the running root, interrupt table
and Pipe A in place.
The inspected main tip `f1cdf2ee5` adds desktop changes under PR 598.
This checkpoint stays on the device branch's validated boot baseline.

Release `a3ad8dad6ed5d75d` at source `17370c1d1` matched session
`session-000661b029766695-00`. Both EFI table snapshots read the
incumbent root and stopped before reading its first context page,
`0x7877f000`, outside the recorded reserved window. Ubuntu's boot map
classifies that address as System RAM. The audit did not reach any
requester contexts. Passthrough, device-TLB access and translated
writes to graphics resources remain unknown. The EFI register samples
matched, the root and IRTA stayed at `0x8afa8000` and `0x8afa7007`,
and the kernel matched the full prepared-table digest
`a9918b1565b778be`. Pipe A kept digest `012970c1aee06011` with zero
SrvrOS PCI, VT-d and GGTT stores. The release-bound EFI nonce, three
USB hashes, offline exFAT and unmount verified. The one-shot was
consumed and Ubuntu returned automatically at 1%. The audit closed
as incomplete.

The successor records the EFI memory descriptor that covers each
refused page in the before and after snapshots, including the type,
extent and attributes. It distinguishes a missing or ambiguous
descriptor. The reader still refuses to dereference the page outside
the recorded reserved window. The result will show whether the EFI
map supplies a basis for a separately bounded context-table read.

Release `cd4a8b6d52df0e47` at source `925d25bac` matched session
`session-000661b117ce673d-00`. Both EFI samples placed the refused
page `0x7877f000` in `EfiBootServicesData` (type 4), covering
`[0x78704000, 0x78883000)` with attributes `0xf`. The helper
recorded the descriptor without reading the page. The descriptor
identifies firmware boot-services data and supplies no table ownership
or lifetime guarantee for SrvrOS. Requester classification remains
incomplete. [UEFI memory types and map ownership](https://uefi.org/specs/UEFI/2.10/07_Services_Boot_Services.html#efi-boot-services-getmemorymap)

The raw EFI nonce, GRUB return and helper publication matched the
run. Both EFI register samples kept root `0x8afa8000` and IRTA
`0x8afa7007`. The kernel retained the same root and IRTA and verified
prepared-table digest `a9918b1565b778be`. Pipe A retained its original
backing digest `012970c1aee06011`. SrvrOS issued zero PCI, VT-d and
GGTT stores. All three USB hashes, offline exFAT and unmount verified.
The one-shot was consumed and Ubuntu returned automatically at 1%.
The descriptor checkpoint is verified and the table audit closed as
incomplete. Native requester exclusion and GPU completion under the
same hold remain prerequisites for GGTT writes.

The same-hold qualification review starts at `b97cc0429` on the
device branch. Main `7941dccd4` adds desktop sign-in. Air6,1 PR 567
and Pro11,2 PR 590 remain separate. This review covers the Air's
native admission and its fenced drain verifier.

Reverified all ten saved log hashes from the ordered requester,
graphics I/O decode and EFI descriptor trials. The ordered trial
kept Pipe A pinned and returned with `held=0` and no fresh engine
or L3 acknowledgements. The I/O-decode trial excluded traffic on
its covered paths and preserved frame progress. The descriptor trial
identified the EFI memory type of the first context page before the
firmware audit stopped. These observations came from separate boots.
The fenced verifier's only callers are test fixtures. The Air still
needs live firmware, display-proxy and peer exclusion, a posted-write
completion witness at the peer destination, five fresh engine replies
and a subsequent fresh L3 acknowledgement before returning that same
hold. The active firmware VT-d root also cannot be replaced with a
restrictive root in place. Intel requires identical remapping results
when changing the root pointer with translation enabled.
[Intel VT-d specification, §§6.5.4 and 6.6](https://kib.kiev.ua/x86docs/Intel/VT-d/D51397-011.pdf#page=122)

All 528 host and 307 Q35 scanout cases passed, including refusals for
pending peer writes, replaced holds and an L3 pulse before peer
retirement. These are verifier tests with modeled device controls.
No native payload qualifies for the combined test. Ubuntu remains at
1%, with no one-shot armed. The latest verified USB session remains
`session-000661b117ce673d-00`.

The closing check review starts at `bb0435766` on the device branch.
The inspected main tip, `b1058450e`, adds Terminal and local profiles.
It updates the Air's full-surface no-write verifier and fixtures.
The old verifier credited completion and called release after its
last provider callback, even when the hold's original deadline
expired or its ticket changed during that callback. Both faults
reproduced in the fenced Pipe A fixture. The verifier now rereads
the ticket and samples the deadline before crediting completion.
On either fault, it keeps the original framebuffer and range pinned,
with zero GGTT stores. The change does not extend the hold deadline.
All 530 host cases and 309 Q35 cases passed, including both closing
faults. The freestanding core passed the 2 KiB frame-size check.

An ordered PCIe read completion can flush a requester's prior posted
writes only with the applicable destination and traffic-class ordering.
The Air has no qualified requester-side operation covering both
graphics apertures and all prior writers. Broadwell's unsupported DMI
GMADR reads and VT-d's system-memory drain leave peer-destination
completion open. There is still no native provider that carries the
required requester exclusion through fresh engine and L3 completion.
[PCI Express Base Specification, §2.2.5](https://courses.cs.washington.edu/courses/cse548/26au/readings/PCI%20Express%20Base%20Specification%20Revision%206.0.pdf#page=152)
· [Broadwell-U datasheet, §2.13](https://www.mouser.com/pdfdocs/5th-gen-core-family-datasheet-vol-2.pdf#page=34)

The peer-remapper verification follow-up starts at `fe4a04548`
with main `b1058450e` reviewed. It covers the controller used by
the Air's no-GGTT-write diagnostic and the earlier-owner Q35 fixture.
A register sample could accept unchanged translation status after
the peer root or the inherited interrupt-table pointer had changed
during the invalidation-state read. The controller now checks the
pointers both before and after that read. The boot-handoff fixture
injects each change during active verification and again at restore
admission. Each refusal retains the owner and issues no further
remapper stores. The hold deadline has the same bound.
The host remapper and PCI hold tests, directed Q35 DMA and all three
Q35 loader boots passed. The Air diagnostic built.

The native evidence still supplies no peer-destination completion
or combined firmware, display-proxy, engine and L3 hold. Keeping
the Apple root enabled across the loader would also require
protecting its complete table tree through that transition. The
first context page is in boot-services data and the current audit
does not establish its lifetime. The published prepared root remains
an inactive diagnostic result.
Ubuntu remains at 1% with no one-shot armed.

The stock firmware handoff review starts at `ce5c551e7`. The
inspected main tip `885d97537` adds account settings. This review
traces the Air's late firmware writers without invoking their
interfaces. The CoreEG2 and Broadwell EG2 images read from the Air's
read-only BIOS device matched the earlier image hashes.

A conditional Apple boot path installs and immediately uninstalls
protocol `0dfd015e-a1bb-4e63-8372-89bd526de956` with no interface.
Broadwell EG2's notification updates a flag that controls its later
panel AUX callback. A separate Intel platform driver consumes the
same notification. Its path can set PCI Command bits 1 and 2
(`0x06`) and write the graphics forcewake request. The Air's
checksummed MCFG maps that command access to the integrated GPU
at `00:02.0`. The platform driver also registers a separate
`ExitBootServices` callback with a conditional forcewake write.
The trace shows where firmware can change those controls and does
not establish that either callback ran on a recorded native boot.
[UEFI boot services and exit notifications](https://github.com/UEFI/UEFI-Specification-Release/blob/main/source/07_Services_Boot_Services.rst)
· [Broadwell-U graphics PCI Command](https://www.mouser.com/pdfdocs/5th-gen-core-family-datasheet-vol-2.pdf#page=73)

A hold started in the EFI helper must account for those writers
through successful `ExitBootServices`. A later acquisition can
observe the post-exit state and still needs independent coverage of
SMM, display-proxy and peer requesters, peer-destination completion
and fresh engine/L3 completion. The Apple notification supplies no
ownership receipt. No native test was armed.

The next Air-only preflight samples IGD PCI Command and render forcewake
request and acknowledgement in the EFI helper and again at the pre-driver
kernel checkpoint. It joins the observations to the same boot's original
Pipe A backing and incumbent VT-d root and IRTA. The EFI helper publishes the
optional observation in the existing reserved NVS page. The kernel samples
through read-only uncached aliases under the framebuffer pin. Missing or
unstable reads remain distinguishable from zero register values. The USB
collector checks agreement between the pre-driver and final logs.

This checkpoint measures what arrives at the kernel across Limine and
`ExitBootServices` without attributing changes to a particular callback.
Scope is the Air EFI helper, pre-driver display diagnostic and its
collector at main baseline `885d97537`. Hardware ownership still requires
independent requester exclusion, peer-destination completion and fresh
engine and L3 completion under one continuous hold before GGTT stores.

The exact candidate `77b4e3d93f7eea56` at source `d1d773f91` is
locally qualified. Host, sanitizer, Q35 DMA and Q35 Limine transport
checks passed. The exact stage passed saved-log automatic return,
missing-workspace handling and the missing-helper case. The frozen
stage and bank agree.

The native run returned automatically to Ubuntu at 1% and consumed the
one-shot. Recovery release `9aa8dbf6fbda8252` verified. All three USB
files in `session-000661be0ab84668-00` matched their SHA-256 records.
Offline exFAT and unmount checks passed. The raw EFI nonce matched, GRUB
returned from the helper, and the kernel verified the unpublished root
digest `0xa9918b1565b778be`.

Both graphics samples were complete. EFI and the kernel each observed
IGD PCI Command `0x0007`, render forcewake request `0x00010000` and ACK
`0x00000000`. Pipe A stayed on the pinned `0x8c001000` backing. The
preservation digest matched at release. The incumbent VT-d root
`0x8afa8000` and IRTA `0x8afa7007` matched across the loader, while
GSTS changed from `0xc3000000` in EFI to `0x41000000` in the kernel.
Stage 12 completed with zero SrvrOS PCI, VT-d or GGTT stores and retired
the private identity allocation.

The graphics observation is verified. The combined run record closed as
incomplete because both incumbent table walks refused the first context
page at `0x7877f000` in EFI Boot Services Data. The native traffic hold,
peer-write retirement and fresh engine and L3 completion remain open.

The Air-only follow-up at main baseline `885d97537` extends the EFI
helper and trace collector. It admits the observed `0x78704000` to
`0x78883000` Boot Services Data descriptor only for the matched incumbent
root and IRTA and with the original descriptor attributes. The walk
follows validated table pointers within the two known windows, excludes
the interrupt table and snapshots at most 128 pages per pass. It rereads
every captured page before recording a complete pass. The collector
requires matching opening and closing results from the new receipt
format and preserves the first page that is outside the scope, unstable,
or beyond the budget.

The copies are temporary EFI loader memory and are freed before the
helper returns. The original Pipe A backing and read-only kernel checks
remain part of the same boot. Boot Services Data may be reclaimed after
`ExitBootServices`. This audit describes the firmware's translations
while boot services are active. It supplies no continuing requester hold
or completion authority. [UEFI boot services specification](https://uefi.org/specs/UEFI/2.10_A/07_Services_Boot_Services.html)

Source `808aeadd1` / release `0dcd613c3fc6034d` passed the host,
sanitizer, Q35 and exact-image recovery checks. On the Air, both
version 2 snapshots advanced past `0x7877f000` and agreed on 41
pages, nine translated contexts and digest `0x1912dff8fd589319`.
The partial walk found a writable mapping into the reserved graphics
backing from requester `00:02.0` (IGD). It observed no passthrough
or device-TLB contexts within the portion it walked. Both snapshots
stopped at `0x773a6000` in a second EFI Boot Services Data descriptor
spanning `[0x763ef000, 0x78559000)` with attributes `0xf`.
The rest of the firmware requester census remains incomplete.

The EFI nonce, root publication and kernel receipt matched. Pipe A
stayed on backing `0x8c001000`, the incumbent root and IRTA agreed,
and the preflight recorded zero PCI, VT-d and GGTT stores. All three
USB files from `session-000661be8a3aa127-00` matched their recorded
hashes, offline exFAT and unmount checks passed, and the one-shot
returned automatically to Ubuntu at 1%. The run closed with the
verified partial audit preserved. Independent live requester
exclusion, peer-write retirement and fresh engine/L3 completion under
the same hold remain prerequisites for any GGTT write.

The next Air-only audit adds the observed `[0x763ef000, 0x78559000)`
Boot Services Data descriptor to the EFI reader's exact allowlist.
Admission still requires the original root, IRTA and descriptor attributes.
The walker follows table pointers from the incumbent root and tracks only
the pages it has copied, so the wider descriptor consumes no extra stack
space and the limit stays at 128 pages per snapshot. The fixtures check
the prior refusal at `0x773a6000`, reject descriptor drift, and prove the
next page is never read when the budget is exhausted. The device branch
retains its `885d97537` baseline. The reviewed main tip `7421ab71d`
changes desktop account switching and does not touch this audit.

Source `cd1c6dac0` / release `f5ed4df806d76bc6` passed the descriptor,
page-budget, Q35 and exact-image recovery checks. Both native snapshots
advanced through `0x773a6000` to 44 pages and nine translated contexts
with digest `0x320098daad37375a`. They again found a writable IGD
mapping into reserved graphics backing. Neither observed passthrough,
device-TLB contexts or writes to either graphics BAR in the audited
portion. Both stopped at `0x763d1000` within the separate
`[0x763c3000, 0x763d9000)` Boot Services Data descriptor with
attributes `0xf`. The 128-page budget was sufficient for the observed
portion, and the full census remains incomplete.

The nonce and EFI publication matched the kernel receipt. The original
Pipe A backing, incumbent root and IRTA agreed, and the audit recorded
zero PCI, VT-d or GGTT stores. All three USB files in
`session-000661c0524eddca-00` matched their hashes. Offline exFAT and
unmount verified, the one-shot was consumed, and Ubuntu returned
automatically at 1%. The run closed with the partial audit preserved.
The native requester hold, prior peer-write retirement and fresh engine
and L3 completion under that hold remain open.

The next Air-only preflight adds the observed `[0x763c3000, 0x763d9000)`
descriptor containing `0x763d1000`. The firmware reader still requires
Boot Services Data with attributes `0xf` and the matched incumbent root
and IRTA. The host fixture covers the original context and translation
regions, the newly observed page, and refusal on descriptor type,
protection or boundary drift. The walker retains the 128-page cap.
The device branch retains baseline `885d97537`. Reviewed main tip
`d2a9f5cd6` adds desktop lock-screen behavior, outside this EFI scope.

Source `23affc33b` / release `40255328ca8b91b4` passed the descriptor,
page-budget, Q35 and exact-image recovery checks. The native run again
stopped at `0x763d1000`. Both snapshots saw the covering Boot Services
Data descriptor at `[0x763c2000, 0x763e8000)`, with attributes `0xf`.
That larger descriptor contains the full prior interval
`[0x763c3000, 0x763d9000)`. The exact-boundary admission refused the
page. Both snapshots agreed on 44 pages, nine translated contexts,
digest `0x2588c0c78b4df75a` and a writable IGD mapping to the reserved
graphics backing. They observed zero passthrough and device-TLB
contexts and no graphics BAR write targets in the audited portion.
The budget was sufficient for that portion. The result establishes
descriptor boundary drift across boots and leaves the census incomplete.

The raw EFI nonce and helper result matched the kernel receipt. Pipe A
stayed on the original `0x8c001000` backing, the root and IRTA matched,
and there were zero PCI, VT-d or GGTT stores. All three USB files in
`session-000661c111d54dd3-00` matched their SHA-256 records. Offline
exFAT and unmount passed. The one-shot was consumed and Ubuntu returned
automatically at 1%. The partial run is closed with its evidence intact.
The native requester hold, peer-write retirement and fresh engine/L3
completion under that hold remain open.

The boundary-drift follow-up lets the current EFI descriptor cover any
whole page within the three already verified Boot Services Data
windows. The fixed windows still bound every read. The code requires
unique descriptor coverage, the original descriptor type and attributes,
and the matched incumbent root and IRTA. It keeps the 128-page cap.
The host fixture uses the observed expansion, checks refusal on both
newly covered edges and tests that a shorter descriptor can admit only
pages it still covers. Scope is the Air-only EFI audit on the existing
device baseline. Main `d2a9f5cd6` was reviewed for overlap.

The Air reran the read-only audit on source `2ce88cb30` / release
`a75007c7f2460ab5`. Both version 2 snapshots completed past the previous
refusal at `0x763d1000`, with 87 distinct table pages under the 128-page
cap and matching digest `0x30ba2a05a89cff28`. They saw 48 translated
contexts, zero passthrough or device-TLB contexts, and writable mappings
to reserved graphics memory. The first writer was IGD (`00:02.0`).
Neither graphics BAR appeared as a writable target.

The EFI nonce, GRUB return, helper publication and kernel receipt
matched. Pipe A stayed pinned to `0x8c001000`, the EFI and kernel graphics
samples agreed, and the incumbent root `0x8afa8000` and IRTA `0x8afa7007`
matched. The receipts recorded zero PCI, VT-d and GGTT stores. All three
USB hashes matched for `session-000661c1c31911b5-00`, offline exFAT and
clean unmount passed, and the consumed one-shot returned to Ubuntu at
1% automatically. The startup collector ran out of Ubuntu disk space
after copying the raw evidence. Collection succeeded after reclaiming
space and retrying on Ubuntu. The closed audit describes the firmware
translations. Native requester exclusion, prior peer-write retirement
and fresh engine/L3 completion under one hold still gate GGTT writes.

The requester attribution checkpoint starts at `5dc56fac1`. The Air
EFI table walk and its trace reader will report each translated requester
that can write to the graphics BARs or reserved graphics backing. They
must attribute shared translations to each requester while respecting
read-only parent edges, the fixed EFI read windows and 128-page cap.
Main `0c666bc0d` adds account profile exports. Air6,1 PR 567 and
Pro11,2 PR 590 have separate device scopes.

Source `1c0d719b4` / release `b8e0e9488518b6cc` passed exact-stage
save/return and refusal checks, the host and Q35 drain fixtures,
and the Q35 test that retains peer DMA denial across Limine.
The native version 3 EFI snapshots agreed on 87 distinct pages out of
128, 48 translated contexts, zero passthrough and device-TLB contexts,
and digest `0x56b93e940f3a044a`. The eight writable requester IDs in the
audited root were `0x0010` through `0x0017`, the function numbers for
PCI `00:02.0` through `00:02.7`. Each had target mask `4` for reserved
graphics backing. Neither graphics BAR appeared as a writable target.
Ubuntu's PCI inventories matched before and after the boot and enumerated
only IGD at `00:02.0` within that device slot. The other seven IDs need
native routing evidence to determine whether they can issue traffic.

The EFI nonce, GRUB return, helper publication and kernel receipt
matched. Pipe A stayed pinned to `0x8c001000`, and the graphics samples,
incumbent root `0x8afa8000` and IRTA `0x8afa7007` matched. The trial
recorded zero PCI, VT-d and GGTT stores. All three USB hashes matched
for `session-000661c3aa2c1776-00`. Offline exFAT and clean unmount passed,
the one-shot was consumed, and Ubuntu returned automatically at 1%.
The result is an EFI translation census. Native requester exclusion,
prior peer-write retirement and fresh engine/L3 completion under one
hold still gate GGTT writes.

The routing checkpoint starts at `db2965b04`, with main `0c666bc0d`
reviewed. It joins the eight PCI function reads and both VT-d units to
the same two EFI audit snapshots. Scope is the Air EFI helper and trace
collector. Keep the original Pipe A pin, fixed read windows and aggregate
128-page cap. Unresolved requester routing carries no exclusion evidence.

Source `6713a9175` / release `cbd70a5554d05a00` passed the bounded
graphics-context fixtures, exact-image Q35 recovery checks and Q35
loader hold check. Both native EFI routing samples matched. The pinned
DMAR describes `00:02.0` explicitly on the graphics unit `0xfed90000`
and the separate include-all unit at `0xfed91000`. EFI successfully read
all eight PCI IDs, returning `0x16268086` for `00:02.0` and `0xffffffff`
for `00:02.1`–`00:02.7`. Ubuntu's PCI inventory agreed before and after
the boot. Graphics VT-d reported version `0x10`, GSTS `0` and root `0`,
so the helper needed no graphics context table reads.

On the active include-all unit, all eight legacy context pairs were
`(0x7877e001, 0x202)`. They name the same second-level translation
root `0x7877e000` and domain `2`. The walk used 87 of 128 permitted
pages and matched digest `0x0af6a9ba0dd0a44a`, with 48 translated
contexts, zero passthrough and device-TLB contexts, and all eight IDs
mapped writable to reserved graphics backing. Only function 0 had a
PCI identity. Internal requester aliases and live traffic for the
other IDs remain unresolved and stay in scope for requester exclusion.

The nonce and GRUB/helper/kernel receipts matched. Pipe A stayed on
`0x8c001000`, with unchanged backing, include-all root and IRTA. The
run recorded zero PCI, VT-d or GGTT stores. All three hashes matched
for `session-000661c55a3f5e01-00`, offline exFAT and unmount passed,
and the consumed one-shot returned automatically to Ubuntu at 1%.
Live requester exclusion, prior peer-write retirement and fresh
engine/L3 completion still require evidence under one continuous hold.

The peer-table lifetime checkpoint starts at `384450fca`, with main
`0c666bc0d` reviewed. Scope is the Air EFI table walker and the disposable
Q35 loader fixture. Verify that the incumbent legacy translation tree
can be copied into protected pages with identical leaf mappings, domains
and permissions. Keep the same audit bounds and refuse a destination
arena with a writable DMA alias. This qualifies one prerequisite for
preserving active translation across the loader. Native ownership still
requires the interrupt table lifetime and a safe firmware handoff.

The copier rewrites parent links into reserved memory and preserves
leaves, domains, permissions and shared subtrees. It refuses an unstable
walk, passthrough or device-TLB contexts, source overlap and writable
DMA aliases to the clone arena. All five Zig cases and 21 collector
tests passed. After exercising the endpoint's DMA on the original root,
Q35 switched to the equivalent root with translation enabled, invalidated
the context cache and IOTLB, booted Limine, and restored the exact
original root. The endpoint kept its permitted DMA and could not change
the clone or the protected framebuffer addresses. The existing three
loader controls passed alongside the new case. Intel requires identical
remapping results during an active root replacement. [Intel VT-d
specification, §6.6](https://kib.kiev.ua/x86docs/Intel/VT-d/D51397-011.pdf#page=123)

Ubuntu's map on this Air marks `[0x8afa7000, 0x8afdf000)` reserved,
including the prior EFI interrupt table and root. The observed
second-level root at `0x7877e000` falls in System RAM. The runtime
handoff must independently verify the interrupt-page reservation and
identify a native clone arena excluded from incumbent writes. The Q35
arena is emulator-only. The native drain still needs sustained firmware
and display-proxy exclusion and independent peer-write and engine/L3
completion. The Air is on Ubuntu at 1% with its one-shot clear.

The native table-lifetime feasibility checkpoint starts at `db62694a7`
with main `0c666bc0d` reviewed. Reserve two empty 128-page EFI ACPI NVS
arenas below 1 GiB and 2 GiB. Use the existing two incumbent table walks
to check writable mappings to both arenas and the interrupt table page.
Carry matching evidence through the existing EFI preparation record and
verify the page types in Limine's memory map. The profile keeps Pipe A
pinned and observes the active EFI incumbent without changing its root
or accessing the contents of the interrupt table.

Source `22646adf7`, release `e05d540e69f30525`, completed on the Air.
Both EFI samples agreed on all 87 source pages under the 128-page cap,
48 translated contexts, zero passthrough or device-TLB contexts and
source digest `0x26bf9113ea4f144a`. The writable mask was zero for the
lower clone candidate `[0x3ff7f000, 0x3ffff000)`, the upper candidate
`[0x73c31000, 0x73cb1000)` and the incumbent interrupt-table page at
`0x8afa7000`. The matching kernel receipt set reservation mask `0x3`:
Limine classified both complete 128-page arenas as ACPI NVS. EFI marked
`[0x8afa7000, 0x8afdf000)` reserved (type 0, attributes `0xf`), and Limine
also marked the interrupt-table page reserved (type 1). The interrupt
table contents were outside the scope of the read-only check.

The EFI nonce and GRUB/helper/kernel receipts matched. Pipe A stayed on
`0x8c001000`. The incumbent root `0x8afa8000` and IRTA `0x8afa7007`
matched across the handoff. The run recorded zero SrvrOS PCI, VT-d or
GGTT stores. All three USB hashes matched for
`session-000661c7757d8f75-00`, offline exFAT and unmount passed, and the
consumed one-shot returned automatically to Ubuntu at 1%. The arenas
are candidates for a native clone. Live requester exclusion, prior
peer-write retirement and fresh engine/L3 completion still require
separate evidence under one continuous hold before any GGTT write.

The native equivalent-clone checkpoint starts at `be7b4114e`, with main
`0c666bc0d` reviewed. Scope is the Air EFI table walker, the Limine
receipt and the Q35 loader fixture. Prepare an equivalent unpublished
clone in the verified low arena using the high arena for scratch and
check its byte digest after the handoff. Keep Pipe A pinned. Activation
and any GGTT writes require a separate live ownership checkpoint.

Source `99ca87830`, release `f131dc3255a3002e`, passed the Q35
loader, digest-tamper refusal and exact save-and-return qualification.
The native run produced a clone but closed as incomplete. The helper
sampled the incumbent registers twice into the closing record and
reported 18 register reads for a nine-register vector. The collector
correctly rejected the malformed count. The EFI sampler now clears
the output record at entry, including when a subsequent read fails.
This correction has not run on hardware.

Forensic review preserved the raw EFI files and all three original USB
logs. After correcting only the count in a temporary memory copy, the
EFI and kernel agreed on the 87-page clone at `0x3ff7f000`, with
whole-arena digest `0x4d70ffbaeae4e372` and matched source digest
`0x9b308c21db8a5f28`. Both arenas remained ACPI NVS and showed no
writable aliases in the observed firmware tree. EFI and Limine
classified IRTA page `0x8afa7000` as reserved. The nonce, both audits
and requester-route observations, original Pipe A at `0x8c001000`,
incumbent root `0x8afa8000`, and IRTA `0x8afa7007` agreed. The
clone stayed unpublished and the run recorded zero PCI, VT-d and GGTT
stores. USB session `session-000661c8035d2ca9-00` passed all three
hash checks, offline exFAT and unmount. The one-shot was consumed and
Ubuntu returned automatically at 1%. Live requester exclusion,
peer-destination retirement and fresh engine/L3 completion under one
continuous hold remain open.

The live root relocation checkpoint starts at `8c2c6f01f`, with main
`0c666bc0d` reviewed. Air6,1 PR 567 and Pro11,2 PR 590 have separate
scopes. Move the previously emulated root replacement into the guarded
VT-d controller. Exercise equivalent-root activation and restoration
with translation and interrupt remapping enabled, keeping the same
interrupt table. Scope is the controller and the host and Q35 loader
fixtures. In-flight peer-destination writes, firmware and display-proxy
exclusion, and fresh engine/L3 completion are separate admission checks.
The combined native test requires all of them under the Pipe A pin.

The guarded controller now relocates an equivalent legacy root with
both translation and interrupt remapping enabled. It checks the root
and IRTA through context-cache and IOTLB invalidation, and restores
the predecessor without toggling either enable bit. An uncertain
transition retains both table sets under the owner. The Q35 fixture
ran this controller across Limine, verified the interrupt-table digest
and demonstrated permitted DMA alongside denied writes to both
graphics BARs and the reserved backing. All four Q35 loader modes
passed, along with the DMA suite, controller ASan/UBSan, 530 host
scanout cases, 17 fenced-drain Q35 cases and 21 peer receipt tests.
The Air peer diagnostic image built. [Intel VT-d specification, §6.6](https://cdrdv2-public.intel.com/831418/vt-directed-io-spec.pdf#page=138)

The equivalent root preserves the incumbent access policy. The
combined native test still needs a requester hold that covers both
graphics destinations and firmware/display-proxy traffic, independent
destination retirement for earlier peer writes, and fresh five-engine
and L3 completion under that hold. VT-d draining covers memory requests.
The Q35 relocation kept both table sets reserved. On the Air, restoring
the incumbent after Limine also depends on preserving its boot-services
table pages for the entire hold. The installed and banked current and
recovery payloads matched, the one-shot was clear, and Ubuntu stayed at
1%. No new USB session was generated.
[Intel VT-d specification, §6.5.4](https://cdrdv2-public.intel.com/831418/vt-directed-io-spec.pdf#page=136)

The EFI peer-root preparation checkpoint starts at `670bfa996` on main
`9e5071e63`. Air6,1 PR 567 and Pro11,2 PR 590 remain separate. Scope is
the Air EFI preflight, the shared VT-d table encoder and its Q35 loader
fixture. Prepare an unpublished EFI-reserved root that excludes the two
graphics BARs and the full graphics RMRR from ordinary peer DMA while
preserving the separately routed GPU. Prove the tables in the disposable
loader fixture. Native activation and any reboot depend on the Air's
live requester and completion evidence.

Source `a87a6692e` builds `AIRPEER.EFI`. Before publishing an EFI NVS
preparation record, it checks the Air DMAR fingerprint, the disabled
legacy peer-remapper state and the active EG2 GOP branch on both sides of
table construction. It checks the Pipe A geometry, backing and inherited
translations across the same interval. The root omits both graphics BARs,
the full graphics RMRR, the table arena and the handoff page. The GPU
continues to use its separate remapper. The preparation records the old
root and interrupt-table pointer and leaves the native registers in place.

The host encoder/control/PCI hold tests and both Q35 loader boots
passed. The guest found the EFI record through Limine in reserved NVS
and independently matched the full 64 KiB table digest `a9918b1565b778be`
at root `0x0ffee000`. The Q35 test endpoint could DMA immediately above
the graphics RMRR but could not touch the handoff page, original backing,
or the start and fetch tail of the candidate. With `Keep IOMMU`, the
same protections held after kernel entry and the trace showed no
translation disable or root reload. The default control disabled
translation and allowed the writes. The native helper refused the
foreign Q35 configuration. The fixture activated the EFI-built tables
on the emulated device.

The Air's last verified USB session remains
`session-0006619c4a2d9f76-00`. It kept Pipe A pinned, recorded a 1,132 us
graphics-remapper drain and zero GGTT writes, and returned automatically
to Ubuntu at 1%. Intel's VT-d write drain covers system memory and gives
no guarantee that writes to peer destinations have retired. The native
handoff still needs a destination-level completion witness, a continuous
firmware and display-proxy hold, and fresh completion from all five
engines and L3 under that hold. There is no new hardware result or armed
one-shot. [Intel VT-d specification, §6.5.4](https://cdrdv2-public.intel.com/774206/vt-directed-io-spec%20.pdf#page=124)

The earlier-owner checkpoint starts at `456107905` on main `9e5071e63`.
Air6,1 PR 567 and Pro11,2 PR 590 remain separate. Scope is the dedicated
Limine handoff request, the fenced no-write drain and the EFI-to-kernel
and transfer Q35 fixtures. Preserve the same enabled peer DMA remapper
and root across the loader transition. Use a separate fixture build and
check actual blocked DMA after kernel entry. This qualifies a transport
prerequisite. The Air still needs the native peer-write and fresh
engine/L3 completion sources and the original Pipe A pin.

The pinned Limine bootloader defaults to disabling VT-d at protocol
base revision 6. The opt-in `Keep IOMMU` request is compiled into the
test ELF so it is present before Limine enters the kernel. The Q35 EFI
fixture reserved its root, context and data pages before chainloading
the pinned `BOOTX64.EFI`. An actual PCI test endpoint could write the
reserved page after the default loader disabled translation. With the
request, the same root kept translation enabled and blocked the DMA
on both sides of entry. The trace recorded the root installation and
translation enable before Limine, with no later disable or root reload.
[Pinned Limine protocol](https://github.com/Limine-Bootloader/limine-protocol/blob/3a0526b700e356f0eac1b71a77697b3fd1c707a3/PROTOCOL.md#x86-64-keep-iommu-feature)

The fenced drain now requires the earlier owner's exact peer unit,
root and requester generation. It rechecks the enabled root and live
holds before sampling, accepting the peer-destination receipt, accepting
the subsequent L3 edge and returning. The transfer fixture uses modeled
Air completion and requester providers. Native EFI has yet to establish
this owner or supply the independent peer-destination and engine/L3
receipts. The existing native recipes do not opt into the loader request.

Source `0a72d944f` passed both loader-policy boots with the pinned Limine
binary. Source `f2bd04bf7` passed all 528 host transfer cases, 15 fenced
Q35 cases and the freestanding 2 KiB stack-frame check. The new cases
exercise a missing root reader, the wrong remapper, inactive translation,
a stale generation, replacement after the peer receipt and loss during
return. The no-write fixture keeps the original Pipe A pin when the
hold is lost after the request. Ubuntu is at 1% with the one-shot clear.
There is no new native USB session.

The fenced boot-handoff checkpoint starts at `35b4efe7e` on main
`9e5071e63`. Air6,1 PR 567 and Pro11,2 PR 590 remain separate. Scope is
the boot no-write drain, the protected scanout range and their host/Q35
fixtures. Allow the exact 1,484-page fenced candidate to participate in
the drain without importing a firmware loan or opening pixel or GGTT
write authority. Keep Pipe A pinned. Carry the candidate, firmware,
display-proxy and peer holds through the five fresh engine replies,
peer-destination receipt, subsequent fresh L3 completion and verified
return. Native qualification depends on live completion and requester
providers.

The no-write transaction samples both complete PTE vectors and all 32
fences at admission, after the same-hold completion sequence and after
reopening. It keeps the candidate outside the writable interval registry.
After the hardware request, an uncertain completion or a changed fence
or fetch-tail entry retains the display pin and prevents another fenced
trial. The candidate's full-table alias audit and exclusion of table and
fence writers are provider prerequisites for this transaction.

On the stock Air boot path, GRUB starts the EFI helper before it chainloads
Limine. The helper returns before `ExitBootServices`. EFI PCI reads can
observe the present route, and the existing marker can observe a firmware
blitter completion if firmware issues one. UEFI can still dispatch exit
notifications later. There is no verified peer-destination or fresh
five-engine/L3 receipt for this boundary. A native implementation needs a
cooperating earlier owner that can preserve the active scanout and pass a
live exclusion and completion receipt through the loader transition.
[UEFI boot services and exit notifications](https://uefi.org/specs/UEFI/2.10/07_Services_Boot_Services.html)

Source `f62f9849f` passed all 522 host and 301 Q35 transfer cases,
including nine new fenced cases. The same-hold drain also passed the
freestanding 2 KiB stack-frame check. The fixtures model completion
providers. They exercise the abort and return paths with zero pixel or
GGTT writes, including pending peer traffic, an early L3 edge and drift
in an active fence or fetch-tail entry. The Air remains in Ubuntu at 1%
with the one-shot clear. The last physical USB session remains
`session-0006619c4a2d9f76-00`.

The fenced second-buffer checkpoint starts at `2d272f16b`. Main
`9e5071e63`, Air6,1 PR 567 and Pro11,2 PR 590 were reviewed. Scope is the
Broadwell read-only GGTT audit and its peer-DMA receipt on the Air branch.
Audit the already mapped, tile-row-aligned interval at GPU offset
`0x01080000` while keeping the original Pipe A framebuffer pinned. Check
the entire candidate including the fetch tail and check all other GGTT
entries for aliases. Keep the inherited fence protected. The later flip
can use existing translations. Any first pixel write still depends on
firmware and display-proxy exclusion, prior access retirement and fresh
GPU completion for those pages.

Reverified the 10 USB file hashes from releases `aa2c4bed41ec15f4`,
`00942eabeda08e29` and `cfc24dd087361ee3`. The latter's full-table digest
`0xc9a9606e1812d325` matches the reconstruction from the Apple EG2 initial
fill. The reconstructed 1,484-page candidate spans GPU offsets
`[0x01080000, 0x0164c000)` and physical addresses
`[0x8d081000, 0x8d64d000)`. It includes 1,356 image and padding pages and
128 fetch-tail pages. The interval fits the inherited fence, starts at
both a tile-row and a 256 KiB boundary, and is disjoint from the original
backing. The digest corroborates the layout. The new reader counts exact
candidate PTEs and outside physical aliases directly during the existing
full-table walk under the peer remapper and original display pin. It
checks all 32 fences around the observation and records zero authority.

The Broadwell-U system-agent datasheet supports DMI writes to linear
GMADR and lists writes to X- or Y-fenced GMADR as unsupported. Its DMI
VC0 main-DRAM decode excludes stolen ranges. Use those facts to narrow
the route review to this candidate. Qualify the hardware disposition of
earlier requests separately. The graphics PRM describes the fence as
CPU tiling metadata. Prove the firmware and display-proxy exclusions and
fresh engine/L3 completion independently for the lifetime of the
candidate. CPU-owned X-tiled staging and a Pipe A vblank flip can then
keep the current PTEs, fence and original backing intact. Verify the
actual live surface and CRC, rollback to the original, and reader
retirement before reusing either buffer.
[Broadwell-U system-agent datasheet, §§2.11–2.14](https://cdrdv2-public.intel.com/330835/5th-gen-core-family-datasheet-vol-2.pdf)
· [Broadwell graphics PRM, fence registers](https://cdrdv2-public.intel.com/690789/intel-gfx-prm-osrc-bdw-vol-02c-commandreference-registers.pdf)

Source `c7aeeea9d` builds the capped native diagnostic. The GGTT and
peer-control host tests, 16 peer receipt tests and Q35 peer-remapper
fixture pass. Exact release `035bdb5b3d22f203` passed the Q35
save-and-return and missing-workspace rehearsals. Q35 reports no native
range authority. The source and VM qualification are recorded for a
future trial with a live completion provider. The last physical run
remains `cfc24dd087361ee3`. Ubuntu is at 1%, recovery
`9aa8dbf6fbda8252` is installed, and the one-shot is clear.

The boot framebuffer identity checkpoint starts at `2d65a987d` on main
`fc8410da9`. Air6,1 `dfdfd2da4` and Pro11,2 `9cba70db8` were reviewed.
Scope is the same-boot EFI helper, Broadwell import and Q35 transport.
Bind the inherited Pipe A source, stride and offset across firmware and
kernel observations before the reset path can borrow the original display.
Keep the existing framebuffer pin and separate hardware requester and
completion checks before any GGTT store.

Release `16530a35cbb3a7a6` at `e8d47a6ef` matched the same-boot EFI
and kernel Pipe A layout on the Air: 1440 × 900, stride 6,144 bytes and
offset zero. The configuration table preserved all seven sampled GGTT
entries and all 19 reserved pages. The original framebuffer stayed pinned.
All 1,536 alternate entries matched at the three PCI boundaries, and the
park diagnostic reported no powered requester block, no fresh engine
acknowledgement and no fresh L3 completion. GGTT stores and grants stayed
at zero. The system returned to Ubuntu automatically at 1%. The four USB
logs in `session-0006618672e7648d-00` passed offline verification. The 53
flush and guard tests, 16 memory and invalidation tests and four
exact-release Q35 cases passed before installation.

The framebuffer-backing handoff starts at `be639cda0`. Review main
`d93fcc865`, Air6,1 `dfdfd2da4` and Pro11,2 `9cba70db8` as separate
integration references. Scope is the Air EFI record, the guarded Pipe A
backing import and the transport fixtures. Compare the full firmware
image and fetch-tail translations with the physical range SrvrOS is
about to pin before changing PCI command. Carry the same backing into
the post-reset check. Keep all hardware requester and retirement gates.

Release `0a7825891dd76354` at `bbddddf42` matched all 1,484 original
Pipe A translations across EFI capture and both kernel pin boundaries.
The original base remained `0x8c001000` and the backing guard closed
cleanly. The Air returned to Ubuntu at 1% and all four USB files from
`session-00066186ea0db8de-00` passed offline verification. The powered
park diagnostic again saw no requester block or fresh engine and L3
completion. GGTT stores and grants remained zero.

The next local checkpoint uses the existing slot 12352 CPU-rendered
flip transaction and its host and Q35 fixtures. Main `d93fcc865`, Air6,1
`dfdfd2da4` and Pro11,2 `9cba70db8` were reviewed. Require the device
provider's prior-reader retirement before opening a candidate CPU alias
for the first frame, and recheck the original mapping after that callback.
The native transfer still needs a verified requester and completion provider.

All 470 host and 249 Q35 transfer cases passed. The new cases refuse the
CPU mapping when prior readers remain active or the tail translation
changes during the provider callback. The latter keeps the range and
original framebuffer pinned. This is a local qualification of the
rendered flip path. The Air's latest USB result still withholds native
requester exclusion and GPU completion.

The inbound aperture review used the collected `0a7825891dd76354`
session and read-only Ubuntu PCI and IOMMU inventory. The linear BAR2
offsets used by slots 12352 and 16385 are within the DMI VC0 write path
and beyond the inherited tile fence. Ubuntu shows DMA-FQ domains for
xHCI, SSD, camera, wireless and Thunderbolt NHI on the include-all DRHD
at `0xfed91000`. The graphics DRHD at `0xfed90000` is separate. Existing
SrvrOS drain evidence is confined to the graphics unit. For a native
in-aperture writer, qualify inbound peer exclusion and posted completion
under the same owner. A driver-only address above BAR2 avoids the aperture
route if its backing is private and has no writable lower alias. The
accepted upper read-only flip still aliases the pinned original backing.
[Inbound PCI access review](../intel-tearfree-roadmap.md#inbound-pci-access-to-the-aperture)

The next checkpoint starts at `1e1ddcdb5`. Main `d93fcc865`, Air6,1
`dfdfd2da4` and Pro11,2 `9cba70db8` were reviewed. Scope is a read-only
include-all DRHD packet under the existing Air GT-flush diagnostic,
before PCI bus mastering is inhibited and again before it is reopened.
Match the exact DMAR and resource, keep the original framebuffer pinned,
and report the two observations without enabling the remapper or claiming
inbound exclusion. Ubuntu's driver reports `VER=0x10`,
`CAP=0x00d2008c20660462` and `ECAP=0x00f010da` for this separate unit.

Release `59d0c49b3a7c085d` at `503dbbb65` observed the same version and
capabilities on the include-all unit in both pinned phases. Its root
pointer was `0x8afa8000` and GSTS was `0x41000000` at all four
endpoints, with translation disabled across the sampled boundaries.
The diagnostics performed no remapper or GGTT stores. All 1,484 original
translations matched at the three pin boundaries. The GT park check
again observed an open requester path and zero fresh engine or L3
acknowledgements. Ubuntu returned automatically at 1% and all four logs
in USB session `session-00066187847d719c-00` passed offline verification.
The exact-release Q35 cases and the local flush, memory and invalidation
checks passed before installation.

The next local checkpoint keeps the second framebuffer above BAR2.
Review main `d93fcc865` and the independent Air6,1 and Pro11,2 scopes.
Qualify absence of a lower-aperture alias to the private backing before
either publishing or recycling it. The include-all snapshot provides
no peer hold or posted completion. Keep those proofs and the native
GT and firmware proofs independent of the GGTT address check.

The aperture check now covers all 65,536 lower entries, including the
last aperture entry and any alias of the final private fetch-tail page.
All 472 host and 251 Q35 cases passed. A lower alias before publishing
prevents all GGTT writes. An alias after restoration keeps the backing
out of the allocator. These cases exercise the modeled hold. The next
native checkpoint must connect the census to the real read-only GGTT
window and pin before considering any writable range.

The native BAR2 checkpoint starts at `b030db26c`. Main `d93fcc865`,
Air6,1 `dfdfd2da4` and Pro11,2 `30614ce55` were reviewed. Scope is the
existing Broadwell upper-alias flip, its read-only table adapter and
strict USB receipt. With Pipe A and the original backing pinned, reserve
one private low-memory extent of 1,484 pages and sweep the real 256 MiB
aperture twice. Record entry coverage, guard timing, alias retirement and
matching table fingerprints before the established read-only flip series.
The private extent is unused and stays reserved until Ubuntu recovery.
The sweep adds no hardware ownership or store authority.

Release `7be946efaf3ae2d2` at `9d03b0b94` reserved 1,484 pages at
`0x906000`. Both 65,536-entry read-only scans completed in 45.310 and
45.396 ms with hash `0xb74a01e9c3f7d325` and all 256 register windows
retired. The closing check refused at stage 6 before the flip series.
It attempted the general backing probe after the exclusive Pipe A alias
was pinned, which conflicts with the guard's mapping restriction.
The machine returned to Ubuntu at 1% and the three exact USB logs in
`session-00066187e11daab3-00` verified offline. No GGTT, plane or pixel
writes occurred. The retry reads the closing geometry through the pinned
Pipe A alias and verifies all original translations and fences through
their existing read-only register windows.

Release `fcd9efa36e1bb88c` at `f6b02d085` reserved 1,484 pages at
`0x918000`. Both native BAR2 passes agreed, found no alias to that
extent and retired all 256 windows in 90.639 ms. The closing front
and live Pipe A checks passed. All four upper-alias round trips latched
in one frame per direction and restored the original CRC. The run issued
zero GGTT or pixel writes and returned automatically to Ubuntu at 1%.
The three exact logs in `session-000661880c5426b7-00` passed offline
verification. This qualifies lower-aperture observation and display
restoration. The private extent still needs direct DMA exclusion and
the GPU transfer still needs its own completion proof.

The next checkpoint starts at `f6b02d085`. Main `d93fcc865`, Air6,1
`dfdfd2da4` and Pro11,2 `30614ce55` were reviewed. Scope is the Air
include-all VT-d protection registers, the existing guarded pre-reopen
diagnostic and its receipt. Observe the apertures and protection status
before and after the graphics reset boundary to determine whether the
peer unit already holds a protected interval. Keep the inherited backing
pinned and collect the register state without changing it. A later
range-specific protection trial also needs aligned reserved RAM and an
independent posted-write completion proof.

Release `a2425f3d8b7659e9` at `43e1fd1cb` found the include-all unit's
PMEN and all four protected-memory bounds were zero before the graphics
reset and before PCI requester reopening. GSTS stayed `0x41000000`.
Both reads completed, all 1,484 original translations passed the three
pin checks, and the guest performed zero VT-d and GGTT writes. The GT
park data still showed no powered requester block and no fresh engine or
L3 completion. Ubuntu returned at 1%. The four exact files from
`session-000661887fe71ac8-00` verified offline.

The next local checkpoint starts at `43e1fd1cb`. Main `3ad809b29`,
Air6,1 `dfdfd2da4` and Pro11,2 `694e9e8f3` were reviewed. Scope is a
host-tested VT-d table builder for boot-owned peer DMA buffers. Broadwell's
documented protected-memory mechanism requires matching ranges across its
remappers. A shared protected range would also apply to GPU memory access.
Use the separate include-all unit's second-level page tables instead. Give
each admitted requester only its own DMA pages and keep the complete private
scanout buffer, original framebuffer, remapping tables and unowned requesters
outside those mappings. Table construction performs no MMIO and cannot
activate translation. Any later native handoff needs requester ownership,
root-table activation and drain qualification, independent of GT completion.

The table builder passed the host checks and a Q35 run with three EDU PCI
endpoints. Both admitted devices transferred through their own tables. The
remapper refused cross-device access, writes to read-only pages, an unknown
requester and accesses to the protected scanout tail and table arena.
The real Air still runs with inherited translation disabled. The activation
checkpoint must take ownership before DMA drivers start, reserve their DMA
buffers, validate the exact include-all unit and prove drain completion at
the translation-enable edge without programming the graphics DRHD.

The include-all control sequence now checks the exact inherited identity,
replaces the disabled root, completes global context and IOTLB invalidations,
and verifies a fresh translation enable edge. Restoration drains under the
active root, disables translation, and relatches the original disabled root.
Host faults across the sequence keep the ownership and table pages retained
after any possible write. Q35 executes the control sequence and demonstrates
allowed and denied EDU transfers, then restores the original disabled state.
The Q35 transport substitutes the Air capability fields, so native identity,
timing, and the boot-time requester owner remain to be qualified. The next
checkpoint is a pre-driver requester hold. USB storage must run only through
its owned DMA buffers or after the original root is safely restored.

The PCI hold checkpoint starts at `df5bf1e0c`. Main `9f61b1ce7`, Air6,1
`dfdfd2da4` and Pro11,2 `e5e8158b2` were reviewed. Scope is the Air's
pre-driver PCI requester inventory and a reversible Command-register
hold. The matching USB boot enumerated 26 functions and Ubuntu identifies
their addresses and devices. Require the full capture before writes,
leave the host bridge and graphics command unchanged, and verify every
covered function after clearing bus mastering. Restore the original
commands only after the include-all owner proves that it restored the
disabled root. The PCI hold prevents new ordinary requests under the boot
owner. The remapper supplies the memory drain separately.

The host qualification checks the full inventory before any Command write,
blocks downstream requesters before their upstream ports, and restores the
original Command words only after the disabled-root proof. It refused every
single-entry identity substitution and every injected write failure. Native
integration needs a pre-driver display pin and a live ownership check for
the xHCI controller before changing its Command register. The previous USB
receipt reported xHCI ownership only after the regular driver had claimed it.
The deny-all root also passed Q35 activation and restoration. All three EDU
endpoints were rejected until the disabled root returned. The first native
trial can therefore test remapper control before USB starts, then release the
PCI hold before regular enumeration. It does not need to map USB buffers
during that trial.

The dedicated peer DMA boot image runs before regular xHCI initialization.
It checks the original 1,484 translations and fence, reads xHCI firmware
ownership and halt state, and admits the exact disabled include-all unit.
The experiment then restores the disabled root, reopens PCI bus mastering
and rechecks the pinned scanout before regular USB startup. A safe refusal
is saved as incomplete. An uncertain restoration retains the boot owner
before USB starts. This diagnostic does not change the GGTT or establish
device ownership for the later desktop buffers.

The first exact Q35 run exercised the safe refusal and saved its exit
log. It exposed a missing `session-a.log` checkpoint after USB startup.
The retry writes that checkpoint before the terminal log, so the receiver
can verify that both files contain the same pre-driver receipt.
The saved-return case passed on retry. The missing-workspace case now
checks the peer-specific refusal, zero controller writes in Q35 and the
halt without an automatic reboot when no USB evidence can be saved.

Release `02b48804bf1760ee` at `54d86016d` observed the Air's original
framebuffer backing but refused before acquiring the display pin. It
performed zero PCI, VT-d or GGTT writes in the trial. The three matching
USB files in `session-00066189240dfec4-00` verified offline, and Ubuntu
returned automatically at 1%. This is an incomplete diagnostic.

The retry starts at `54d86016d`. Main `cb6a61b37`, Air6,1 `dfdfd2da4`
and Pro11,2 `e5e8158b2` were reviewed. The dedicated early boot trial ran
while quiet boot had muted the framebuffer console. Console synchronization
requires an unmuted framebuffer. Enable the console before showing the trial
instructions and synchronizing it for the display pin. Keep the existing
pre-driver requester, remapper and framebuffer checks unchanged.

Release `1cdceb2cf9278d0f` at `1ad049060` acquired and released the
display pin. It reached the backing check and refused before xHCI or any
PCI, VT-d or GGTT writes. All three USB files from
`session-00066189576f3274-00` verified offline after automatic Ubuntu
return at 1%. The early GGTT tail map needs PAT/MTRR validation that was
only performed by the later USB report. The retry starts at `1ad049060`
with main `44b416386`, Air6,1 `dfdfd2da4` and Pro11,2 `e5e8158b2`
reviewed. Run the existing cache qualification before taking the pin and
refresh it for the later report. Its native identity, equality, page and
backing checks still apply at both points.

Release `d2293d0603765ac7` at `fbc3b4cab` qualified the early cache
context and fingerprinted all 1,484 pinned framebuffer translations.
It refused during the passive xHCI admission before reading the halted
state. There were zero PCI, VT-d or GGTT writes and the pin released
cleanly. Ubuntu returned at 1% and all three USB files in
`session-0006618aa71167dc-00` verified offline. The next diagnostic,
based on `fbc3b4cab`, with main `44b416386`, Air6,1 `dfdfd2da4` and
Pro11,2 `e5e8158b2` reviewed, records the exact xHCI admission boundary.
It keeps the PCI, MMIO, cache and controller gates unchanged.

Release `13b312f207d13779` at `88351948f` confirmed xHCI PCI command
`0x0006`, the `0xc1600000` BAR and effective UC for its first page. The
controller advertises its extended capabilities at BAR offset `0x8000`,
outside the first page. The run refused before reading those capabilities
and before any PCI, VT-d or GGTT writes. Ubuntu returned at 1% and all
three files in `session-0006618aca88911e-00` verified offline. Starting
from `88351948f`, with main `44b416386`, Air6,1 `dfdfd2da4` and Pro11,2
`e5e8158b2` reviewed, map the observed capability page read-only in a
separate lifetime, then remap the first page for the final halted-state
check. Preserve the original display pin and the BIOS-ownership refusal.
[xHCI specification, section 7](https://www.intel.com/content/dam/www/public/us/en/documents/technical-specifications/extensible-host-controler-interface-usb-xhci.pdf#page=517)

Release `ae045110505b5aaa` at `0f7a27a7b` displayed the pre-driver trial
banner and did not return automatically. After recovery, Ubuntu was at
1% and the offline USB check passed with no new session. The boot was
rejected. The last check reached and any PCI or remapper writes remain
unknown. The next checkpoint starts from `0f7a27a7b` with main
`44b416386`, Air6,1 `dfdfd2da4` and Pro11,2 `e5e8158b2` reviewed. It
separates observation from activation. Save the xHCI result, remapper
baseline and both pinned-framebuffer checks without executing PCI,
remapper or GGTT writes in the preflight.

Release `779f6b05820be1d7` at `9c5a9e28c` completed the native
read-only preflight. xHCI had released firmware ownership and was halted
(`USBCMD=0x8`, `USBSTS=0x19`, `USBLEGSUP=0x801`). The include-all
remapper's disabled root was `0x8afa8000`. The original 1,484
translations and fences matched across the pin. PCI, remapper and GGTT
writes remained zero. Ubuntu returned automatically at 1%, and all three
files in `session-0006618b37ed96af-00` passed offline verification. This
isolates the earlier failure to code after xHCI and remapper baseline
admission or to an intermittent condition. Root preparation, the PCI hold
and remapper activation still need independent native evidence.

The next local checkpoint uses `77893321a` as the reviewed main
baseline, with Air6,1 `dfdfd2da4` and Pro11,2 `e5e8158b2` still
independent. Under the same original display pin, sample all 26 PCI
identities and Command words, then read them back in a second pass. Record
the mask of peers whose bus-master bit is set using a read-only interface
and require both passes before closing the preflight. This lets a later
native run identify the exact functions the hold would change.

Release `8a2838146fee4c71` at `902488be3` matched both native inventory
passes. Bus mastering was enabled on 23 of the 24 peers covered by the
proposed hold (mask `0x03ffbffc`). The framebuffer fingerprint and fence
matched across the read-only trial. PCI, remapper and GGTT writes were
zero. Ubuntu returned automatically at 1%, and all three files from
`session-0006618b5dc6eab5-00` verified offline. The run is closed and the
one-shot is clear. Native table preparation, activation and restoration
remain unqualified, as do the independent GPU completion and the writable
second scanout buffer.

The next native DMA checkpoint starts at `0642151ca`. Main `77893321a`,
Air6,1 `dfdfd2da4` and Pro11,2 `a28756e4f` were reviewed. Exercise
the real VT-d root allocator, inherited-root reservation, CPU cache alias
and deny-all publication while the original scanout stays pinned. Return
the unpublished root to the allocator and save the evidence before
retrying the PCI hold and native translation activation. The preflight
keeps PCI, remapper and GGTT registers read-only. Even a successful peer
isolation trial cannot supply the separate GPU completion proof.

Release `5c6e140bdf300355` at `e02d9291a` prepared the deny-all root in
RAM at `0x401000`, read back all zero entries and retired the page. The
inherited `0x8afa8000` root stayed reserved and unchanged. Both display
fingerprints matched, the 23-peer inventory was stable, and PCI, VT-d
and GGTT writes were zero. Ubuntu returned at 1% and all three files in
`session-0006618bdb4e2a79-00` verified offline.

The next checkpoint uses main `77893321a`, Air6,1 `dfdfd2da4` and
Pro11,2 `a28756e4f` as reviewed integration references. Retry the
native activation and restoration only with the original display pinned.
If the PCI hold fails mid-acquisition, recover only when a complete
readback accounts for each Command word and the untouched VT-d root is
still verified disabled. Unknown PCI or remapper state remains retained.
This trial never requests a GGTT store.

Release `050a5e54f50652c5` at `ef7c62a2c` refused during PCI
acquisition and recovered the original PCI commands before USB startup.
The stopped mask `0x03ff8000` accounts for 11 successful holds. There
were 23 PCI command attempts in total, including 11 restorations. The
inherited root `0x8afa8000` and framebuffer fingerprint
`0x012970c1aee06011` matched on return. VT-d and GGTT writes were zero.
Ubuntu returned automatically at 1% and all three files in
`session-0006618c045f9420-00` passed offline verification.

The hold order and earlier BME mask identify the next enabled device
after those 11 as the LPC bridge at `00:1f.0` (`8086:9cc3`). Ubuntu
reads Command `0x0007`, and Intel documents its BME bit as read-only.
The live DMAR also lists the I/O APIC source ID `f0:1f.0` and the HPET
source ID `f0:0f.0` on the include-all unit under test. The new guard
requires separate live LPC exclusion before the first PCI store and
through restoration. The Air has no such provider, so the boot diagnostic
refuses early and saves that reason. The peer image, host fault cases,
receipt parser and Q35 remapper fixture pass. No follow-up boot is armed.
The next provider needs requester-specific isolation that preserves the
platform routes, or independent platform ownership and completion evidence
across the root switch. The GPU-side completion grant remains separate.
[Intel Broadwell I/O datasheet, section 10.1.3](https://device.report/m/f04de5eab9e303b98414d047210336d368843a8c07025ad7e2207dc14f8e103e.pdf#page=387)

The next checkpoint starts at `e68a8c2e3`, with main `0fedcb3d6`,
Air6,1 `dfdfd2da4` and Pro11,2 `0533f713f` reviewed. Scope is the
peer VT-d table builder and Q35 fixture. Give each peer requester a
translated identity view with the new private span and table arena
absent. Keep interrupt remapping and the graphics unit out of the
transition. The Air firmware lists I/O APIC and HPET scopes, so the
model must preserve the peer memory view while those platform IDs
remain represented. Exercise the root switch while Q35 endpoints
retain their Bus Master Enable bits. Native activation still requires
same-boot backing, requester, and restoration evidence.
[Intel VT-d 4.1, sections 3.15–3.17 and 11.4.4.1](https://cdrdv2-public.intel.com/774206/vt-directed-io-spec%20.pdf)

The host tests cover all 65,536 source IDs and the private, interrupt
and table boundaries. The Q35 fixture keeps three bus-mastering
endpoints enabled across activation and restoration. Each can access
ordinary RAM with translation active, loses read and write access to
the two private pages, and regains access after the disabled root
returns. The Air preflight reserves a 16-page table arena and one
private page, verifies their write-back CPU aliases and compares the
table digest before and after cache-line flush. It checks the unchanged
disabled remapper, framebuffer translations and fence before releasing
both allocations. This boot exercises unpublished RAM and performs
zero PCI, VT-d and GGTT stores.

Physical release `6f0ea55f799ccc01` at `d27587630` completed the
stage-12 identity preflight. It built nine table pages in the 16-page
arena at `0x401000`, excluding the private page at `0x411000`. A host
rebuild at the recorded addresses matched the native cache-flushed
digest `0xd0a2f8861cd56640`. Both allocations returned to the PMM.
The peer root stayed disabled at `0x8afa8000`, the PCI inventory was
stable (`0x03ffbffc`), and the inherited framebuffer and fence matched
across the pin. PCI, VT-d and GGTT writes were zero. All three files in
`session-0006618ccb64bbe7-00` verified offline after automatic Ubuntu
return at 1%, and the one-shot cleared.

The next trial needs to qualify a bounded native enable, drain and
disabled-root restoration with the PCI requesters left enabled and
the inherited framebuffer pinned. The independent on-chip GPU
completion proof is still required before any GGTT write.

The active identity trial starts at `4c752b8f2`, with main `949da67a6`,
Air6,1 `dfdfd2da4` and Pro11,2 `ce752ca9` reviewed. Scope is the
Air peer VT-d controller, its boot recipe, Q35 fixture and USB receiver.
Under the original framebuffer pin, retain the published identity table
and private page, compare every PCI Command word before, during and after
translation, and verify unchanged interrupt-remapping state. Require a
fresh active status and drain, restore the original disabled root and
recheck the backing before releasing storage. Issue zero PCI, GPU and
GGTT stores. The exact automated trial runs at 1%.

`intel-edp-peer-identity-v1` uses the qualified identity table layout
and the same bounded VT-d controller sequence. Its separate recipe
never opens the PCI Command writer. The expected receipt includes
three matching PCI inventories, a freshly enabled translation status,
the same interrupt table pointer in all three samples, 13 remapper
writes and the original disabled root on return. Uncertain restoration
retains the table and framebuffer leases before USB startup. The
host fault cases and Q35 activate, exercise and restore the identity
root with bus mastering left enabled.

Physical release `e1b604eff28d8c54` at `322775385` activated and
restored the Air's include-all remapper in 2.828 ms. It latched
`GSTS=0xc1000000` with root `0x401000`, then restored the disabled
`0x8afa8000` root after a fresh read and write drain. The nine used
table pages matched the preflight digest. All three PCI inventories
and interrupt table pointers matched, and the original framebuffer
and fence stayed pinned and unchanged. All 13 remapper writes completed
with zero PCI or GGTT writes. The three exact USB files from
`session-0006618d78b952fe-00` passed offline verification, the one-shot
cleared, and Ubuntu returned automatically at 1%. The physical trial
did not inject a DMA transfer. This qualifies the controller transition
and restoration, with the private-hole behavior exercised in Q35.

The next checkpoint starts at `322775385` with main `949da67a6`,
Air6,1 `dfdfd2da4` and Pro11,2 `0533f713f` reviewed. Scope is the
peer identity root, private backing allocation and read-only BAR2
translation census. Reserve one complete second-scanout backing,
including the fetch tail. With the original framebuffer pinned, keep
the peer root active while checking every lower GGTT entry for an
alias into that backing. Verify all inherited framebuffer entries
before, during and after the census. Restore the disabled root before
releasing its table pages. Keep the private extent reserved until reboot.
The census and direct peer translation checks cover the same physical
extent. The on-chip GPU and platform firmware proofs remain separate.

Physical release `501bd0645a310b0d` at `4c4ab5a7b` checked all
65,536 aperture entries against the private 1,484-page extent at
`0x411000` while the peer root was active. The 45.646 ms census retired
128 read-only windows. Its hash `0xb74a01e9c3f7d325` matched the earlier
aperture observations, and Pipe A advanced from frame 729 to 732 on
the original backing. The joined lifetime took 50.081 ms. The original
root, PCI inventory, interrupt table, framebuffer and fence verified
on return. There were zero PCI and GGTT writes. All three USB files in
`session-0006618dc2a30dad-00` matched after offline exFAT verification,
the one-shot cleared, and Ubuntu returned automatically at 1%.

The next checkpoint starts at `4c4ab5a7b`, with main `949da67a6`
and the independent Air6,1 `dfdfd2da4` and Pro11,2 `0533f713f`
scopes reviewed. Join the native graphics-remapper drain to the active
peer identity root and private-range census under the same framebuffer
pin. Use the verified PCI bus-master hold and preserve memory decode.
Keep the peer root active through the drain and IGD command restoration.
The receiver must distinguish the two remappers, count their requests
separately and report the panel's progress during the hold. This joins
the memory-side drains. The register and cache evidence for prior
on-chip work remains a separate prerequisite to any GGTT write.

Physical release `ea69eb6b7a42298e` at `1f134b7c7` completed the
paired drain in 68.879 ms. The peer root stayed active through the
45.800 ms lower-aperture census and through the separate graphics
remapper request. IGD Command changed from `0x00900007` to `0x00900003`
and back. The graphics unit acknowledged a fresh global read and
write drain in 1.070 ms, and Pipe A advanced from frame 734 to 735
with BME clear. All 1,536 borrowed entries matched during return, all
aperture windows retired, and both owners and the original pinned
framebuffer verified restoration. The host matched all three files
in `session-0006618e029819c9-00` and verified offline exFAT, one-shot
consumption and automatic Ubuntu return at 1%. No GGTT writes
were issued.

The next checkpoint starts at `1f134b7c7` on main `949da67a6`.
The independent Air6,1 `dfdfd2da4` and Pro11,2 `0533f713f` scopes
were reviewed. With both remapper lifetimes and the IGD BME hold in
force, sample the always-on RC6 status, residency and forcewake before
and after the graphics drain and at the later Pipe A frame. Bracket a
read-only upper GGTT entry at each point, with the original framebuffer
still pinned. This checks whether pre-driver memory ownership can retain
a measurable cold interval while the System Agent window is accessible.
A cold counter or a powered snapshot alone grants no cache, requester
or GGTT write authority.

Physical release `124bd9160b8051db` at `75b5ca1f8` read the same upper
GGTT entry, `0x8c001001`, before and after the graphics drain and at a
later Pipe A frame with IGD bus mastering still disabled. All three
brackets read core status `0x40800000`, a clear forcewake request and
ACK bit, and the same RC6 residency value, `0x17f595`. The graphics
remapper produced a fresh drain acknowledgement in 1.070 ms while
Pipe A advanced from frame 734 to 735. The 69.526 ms diagnostic
restored both owners and the original framebuffer without a GGTT
write. All three files from `session-0006618e3c0de293-00` matched after
offline verification. The one-shot cleared and Ubuntu returned at 1%.
These samples show that the paired remapper drain alone did not put
the GPU into RC6.

The next checkpoint starts at `75b5ca1f8` on main `949da67a6`.
Use the previously observed VCS1-only MAX_IDLE adjustment and guarded
pre-reset software park to check the upper GGTT entry during a
measured RC6 interval. Add the upper read-only mapping to the
existing original-framebuffer owner before forcewake is released,
check it around the cold reads, and retire it with the existing
park resources. Keep the 10 ms park window. This checks whether a
parked GPU can coexist with the upper GGTT access needed by the
driver. The `intel-gt-park-upper-v1` recipe records two samples of
the inherited upper alias to the first framebuffer page, with
core state before and after each read. The USB timing file carries
the samples and verified CPU alias retirement. The existing full-GT
restoration path runs after the park has returned its resources.
Requester exclusion and GPU completion require independent proof.

Physical release `63af48ce7237e777` at `286235886` read
`0x8c001001` through the upper GGTT window at both cold checkpoints.
Core status was `0x10800303` on both sides of each read, with forcewake
clear. The RC6 counter advanced by 1,675 ticks. The original Pipe A
backing stayed pinned, VCS1 MAX_IDLE returned from 10 to 64, and the
CPU alias and park owner retired in 9.430 ms against the 10 ms window.
The powered samples saw zero fresh engine and L3 acknowledgements.
The full-GT restoration completed, GRUB consumed the one-shot and
Ubuntu returned at 1%. All four files from
`session-0006618edfc85cd4-00` verified after offline exFAT checks.
The first collector applied 64 KiB to the 98,257-byte exit log.
The reviewed replay used the existing 96 KiB full-GT limit while
keeping the frozen source, raw files and receipt checks intact.
Full-GT profiles now share the same media-read limit.

The next checkpoint starts at `1ce1143e0` on main `949da67a6`.
Air6,1 `dfdfd2da4` and Pro11,2 `ce752ca97` have separate active scopes.
Run the already qualified disabled-state graphics-remapper drain
between the two upper GGTT samples in the guarded software RC6
interval. Prepare the remapper alias while awake, then verify the
locked idle policy on the awake sides. Verify the original Pipe A
pin, clear forcewake, sampled RC6 state and PCI bus-master inhibition
throughout the remapper accesses. Keep the 10 ms park deadline,
restore the policy and retire both aliases. The
`intel-gt-park-drain-v1` recipe reports the new remapper request
and readback in the USB timing file. This tests a same-boot
memory-side acknowledgement while the GPU is measurably parked.
The native writer still requires separate cache completion and
continuing requester exclusion.

Physical release `1c7d4c1d49cb552a` at `e42389df6` saved
`session-0006618fc41c36e6-00`. The first cold sample showed core
status `0x10800303` and inherited GGTT entry `0x8c001001`. The
graphics-remapper alias opened and retired with policy `0xc5280000`
unchanged. The drain helper recorded zero attempts, reads and writes.
Forcewake, VCS1 MAX_IDLE, both aliases and the original Pipe A backing
returned cleanly. The subsequent full-GT reset and restoration completed
with zero GGTT writes and no ownership grant. All four USB files
matched after an offline exFAT check. GRUB consumed the one-shot and
Ubuntu returned at 1%.

The native blitter was already disabled at entry, so the inherited GT
epoch was zero. The drain helper requires a nonzero lifetime generation.
The same disabled-blitter fixture reproduced its refusal before any
remapper access. Bind the helper to the reserved writer's generation
and keep the independent inherited engine-epoch check for the park.
Repeat the RC6/remapper trial with its original 10 ms limit.

Physical release `4c7ba88b843a8d25` at `11b9fb9ef` saved
`session-000661902a68f4a6-00`. The first cold sample again matched the
original Pipe A backing and reported RC6. The remapper completed all
25 admission reads and issued one drain request. The adapter refused
the first post-request status read, before any acknowledgement could be
recorded. The child retained its aliases and stopped before forcewake
reacquisition or full-GT reset. The capture recorded zero GGTT writes
and no ownership grant. All four USB files matched after offline exFAT
verification. The one-shot cleared and Ubuntu was later verified
running at 1%. Automatic recovery was not observed for this trial.
The outstanding question is which live check changes after the drain
store. This receipt establishes neither drain completion nor which
guard rejected the read.

The next checkpoint starts at `4a25fe80b` on main `949da67a6`.
Air6,1 PR 567 and the Pro11,2 network work have separate scopes.
Record the first failed check in the parked graphics-remapper adapter,
including its caller, register offset, clock and available sample. Save
that receipt to USB, preserve the existing 10 ms window and retention
rules, and keep the original framebuffer pinned with zero GGTT writes.

Physical release `d28e635149c76bc0` at `8a63b929f` saved
`session-00066195c0aed3d4-00`. The first cold sample read core status
`0x10800303` with the original Pipe A PTE `0x8c001001`. After the
single remapper drain request, the adapter rejected the first status
read at offset `0x1c` because the core status had changed to
`0x40800300`, outside RC6. The refusal was 312 µs after drain admission
and about 3.25 ms into the 10 ms park window. The earlier checks on
that read passed, including the original pipe, inhibited GPU bus
mastering, unchanged boot-CPU SMI count and clear forcewake.
No completion register value was captured. The diagnostic retained
its mappings and recorded zero GGTT writes. All four USB files
verified after offline exFAT checks. The one-shot cleared and Ubuntu
was subsequently verified at 1%.

Treat pre-issue RC6 residency and remapper completion as separate
observations. Any follow-up that polls while the core is awake needs
its own maintained requester exclusion, existing alias and panel pin
checks, a fresh remapper acknowledgement, and verified restoration.
GPU cache and reader completion remain separate requirements before a
GGTT write.

The next Air7,2 checkpoint starts at `fe00179af`. Main `2a4216d60`
adds app bundles and does not change the remapper path. Air6,1
PR 567 is separate. Require an RC6 sample immediately before the single
drain request and a different initial acknowledgement value. During
polling, admit the Air's observed awake core status under the same
bus-master, forcewake, framebuffer and alias checks. Record the
transition and verify restoration within the existing deadlines, with
zero GGTT writes.

Physical release `5682a73699ee454c` at `feee67097` saved
`session-000661962ddc97c3-00`. One request was issued with core status
`0x10800303`. The first post-request status read passed with
`0x40800300`. Six microseconds later the guard refused `0xc0800300`
before the next register read. Only bit 31 differed, the read-only
Core Active signal. Both values report the same actual core state and
power-down state. The trial retained its mappings before an
acknowledgement could be read, with Pipe A pinned and zero GGTT
entry writes. The four USB files passed offline verification. The
one-shot cleared and Ubuntu was subsequently verified at 1%.
[Broadwell PRM volume 12, pp. 22–24](https://kiwitree.net/~lina/intel-gfx-docs/prm/bdw/intel-gfx-prm-osrc-bdw-vol12-pcie_config_registers_1.pdf#page=26)

For the next checkpoint, allow the documented Core Active, Wakeup
Request, and requested-state fields to vary after issuance. Keep the
actual state, normal power-down policy, RFO state, and other checks
required by the observed awake samples. Retain the original time bound,
bus-master and forcewake checks, framebuffer pin, and GGTT write gate.

Physical release `cb5b851fed04893f` at `de328b3a9` saved
`session-000661969da3465c-00`. The guarded graphics-remapper drain
issued once in RC6 and completed in 595 µs, with the acknowledgement
changing from `0x0200000000000000` to `0x1203000000000000`. The core
briefly reported `0x40800300` and was back at `0x10800303` by the
closing drain check. All 53 guards and 50 reads completed under the
same held bus-master, forcewake and original framebuffer checks.
Both upper PTE samples matched `0x8c001001`, and the park restored the
original policy, VCS1 limit and CPU aliases. The drain and scheduled
powered samples fit the 10 ms window. The full park owner returned
10.230 ms after the window origin, including restoration.

The subsequent full-GT restoration completed under the wider
diagnostic timing policy. All four USB files passed offline
verification, the one-shot cleared and Ubuntu returned at 1%.
This qualifies the memory-side drain and restoration for this
checkpoint. The powered samples recorded zero fresh engine or L3
acknowledgements. There were zero GGTT entry writes, and native
writable scanout and tear-free desktop acceptance remain open.

The next checkpoint starts at `b0257d346` on main `e0f81e3c3`.
The main profile-package changes, Air6,1 tear-free PR 567 and Pro11,2
Wi-Fi PR 590 have separate scopes. After the acknowledged drain, take
the second protected PTE sample immediately and capture the first
powered GAM, WiDi, engine and L3 packet after verified forcewake.
Keep the 250 µs packet and 10 ms park limits, original framebuffer
pin and restoration rules. The packet can expose an acknowledgement
missed by the later samples. It cannot supply the maintained hold.
The native profile performs no GGTT entry writes.

Physical release `b7438d9c103f7237` at `84157fbf9` saved
`session-000661971060af70-00`. The guarded graphics-remapper drain
completed in 594 µs with one request and a fresh acknowledgement. The
second RC6 sample began 3 µs after the drain returned. Both original
framebuffer PTE samples matched `0x8c001001`, and Pipe A kept scanning
the inherited physical backing at `0x8c001000`. The 13-word powered
packet took 50 µs and began 34 µs after verified forcewake and RC0,
246 µs after the drain returned. GAM read `0xff/0x7f`, WiDi read
`0x1f` at both reads, and all five engine ACK bits and the L3 ACK bit
were clear. Later polls also recorded zero fresh engine or L3
acknowledgements and no powered requester block.

The park restored the original policy and returned 10.227 ms after the
window origin, including restoration. The full-GT diagnostic finished
with zero GGTT entry writes. All four USB files matched their saved
hashes, offline integrity and unmount passed, the one-shot cleared, and
Ubuntu recovered at 1%. The run is closed as a wider-policy diagnostic.
The memory-side drain is repeatable. The first powered packet supplies
no exclusion or completion proof for a writable scanout grant. The
next native checkpoint needs an ownership mechanism that remains in
force through a fresh completion check and rollback.

The boot-time writer checkpoint starts at `0845134cc` on integration
baseline `e0f81e3c3`. Air6,1 PR 567 and Pro11,2 PR 590 do not overlap.
Scope is the Broadwell one-page writer, its original display and range
loan, and the host/Q35 transfer fixtures. Revalidate the timed hardware
proof inside the MMIO helper before either PTE store, the invalidate
trigger, and the posting read. Consume each operation before calling the
provider and recheck the CPU mappings before touching the registers.
Fault injection removes requester exclusion and GPU completion
independently after the caller has authorized the operation. Missing
proof stops access and keeps the original framebuffer and child pinned.

All 476 host transfer cases and 255 Q35 cases passed. All four new
failures reproduced against the previous MMIO helper and passed with the
new checks. Both affected translation units passed the freestanding
2 KiB frame check.

The native boot owner still needs an actual requester hold and
independent on-chip completion. The dedicated WiDi soft-reset bit is a
self-clearing pulse. Its reset-flow acknowledgement distinguishes reset
preparation and deassertion, and supplies no sustained hold. The separate
WiDi TLB command requires a flushed pipeline and cannot supply that proof.
The earlier remapper result covers the memory path. A native bind or
rollback remains gated on the missing device proofs.
[Broadwell register reference, pp. 609–610, 1334 and 1823](https://cdrdv2-public.intel.com/690789/intel-gfx-prm-osrc-bdw-vol-02c-commandreference-registers.pdf)

The peer graphics BAR checkpoint starts at `5754e117b` on main
`e0f81e3c3`. Air6,1 PR 567 and Pro11,2 PR 590 have separate scopes.
The observed 256 MiB aperture starts at `0xb0000000` and the 16 MiB
register and GGTT window starts at `0xc0000000`. The boot-owned peer
identity root now omits both ranges as well as the private scanout RAM.
The opt-in trial uses the original Pipe A pin, checks the exact BARs
across the remapper lifetime, sweeps the lower GGTT without writes,
and restores the inherited root before USB starts. Host table walks
verify the boundaries and Q35 verifies DMA refusal at both real address
ranges using RAM-backed peer devices, with access restored after the root
returns. Older boot recipes retain their original identity roots.

This checkpoint is for new peer transactions routed through that remapper.
Its drain covers prior untranslated memory requests. Intel does not
guarantee that operation drains old requests to peer destinations.
The trial supplies no GT or firmware completion proof and keeps the
native GGTT writer unavailable.
[Intel VT-d specification, §§3.17 and 6.5.4](https://cdrdv2-public.intel.com/774206/vt-directed-io-spec%20.pdf)

Physical release `237e4e4e389a39f2` at `bb9c2041f` activated the
guarded root at `0x401000` and restored the inherited disabled root at
`0x8afa8000` in 50.203 ms. All three inventories agreed on both BARs,
PCI Command, and the interrupt-remapping pointer. The 45.760 ms lower
GGTT sweep checked all 65,536 entries and retired all 128 read-only
windows. Pipe A advanced from frame 729 to 731 on the original pinned
framebuffer. The original backing and fences matched after restoration.
The trial issued 13 peer-remapper writes and zero PCI Command or GGTT
writes. An independent host reconstruction matched all 11 used table
pages by digest `0xbbd5a42fae22d9e0`. The table arena was released and
the private scanout span stayed reserved through the trial.

All three files in USB session `session-000661977a3d0e92-00` matched
their recorded hashes after offline verification. The one-shot cleared
and Ubuntu recovered at 1%. The native test qualifies guarded root
activation and restoration with the inherited panel live. It did not
inject a peer access on the Air. Q35 provides the directed DMA-denial
evidence. Native requester exclusion for on-chip and firmware clients,
earlier peer-destination writes, and GPU completion remain open.

The posted-peer checkpoint starts at `dfae59b08`. Upstream `479aa4c6b`
changes application bundles, and Air6,1 PR 567 and Pro11,2 PR 590 do
not overlap this change. The Broadwell boot-page writer and joined
bind now require a separate peer completion check for the exact pinned
interval. It runs before the joined bind requests the GPU hold and
again at the MMIO boundaries. The on-chip acknowledgement and
firmware/display-proxy checks remain independent. Hosts that cannot
prove a peer destination has retired refuse before the hold. Loss
of proof during the hold or rollback retains the original framebuffer
and tentative mappings.

All 480 host transfer cases, 259 Q35 transfer cases, and 47 takeover
cases in each environment passed. In four regression cases a compiled
control without the peer checks failed. The new cases cover refusal
before requesting the GPU hold, loss of peer proof after the five
engine and L3 acknowledgements, and loss before rollback. The native
diagnostic objects passed the 2 KiB frame check.

The native peer-root test qualifies the new exclusion mapping for
requests routed through the peer remapper. Intel VT-d's read/write
drain does not guarantee completion at a peer destination, and the Air
tests have no independent completion signal for that route. The
Broadwell on-chip verification still needs a sustained hold and
independent completion. There is no write-capable hardware trial at
this checkpoint.
[Intel VT-d specification, §6.5.4](https://cdrdv2-public.intel.com/774206/vt-directed-io-spec%20.pdf#page=124)

The boot-hold review at `b712b840d` on main `479aa4c6b` kept the same
Air7,2 scope in PR 301. Air6,1 PR 567 is a separate Haswell path and
Pro11,2 PR 590 concerns USB Wi-Fi. The three archived files for
`session-000661977a3d0e92-00` still match the closed USB receipt.

The Air's include-all remapper reports `CAP=0x00d2008c20660462`, with
`RWBF=0`. VT-d Write Buffer Flush covers CPU updates to DRAM-resident
remapping tables on units that require it. It supplies no retirement
of posted writes to GMADR or GTTMMADR. The peer identity root continues
to exclude new untranslated requests to those BARs that are routed
through the include-all unit. [Intel VT-d specification, §§6.5.4 and 6.8](https://cdrdv2-public.intel.com/831418/vt-directed-io-spec.pdf)

Broadwell's `MSG_FIFO_MGSR` acknowledges a power-manager FIFO block and
self-clears when sampled by the power manager. Its definition supplies
no software-held exclusion or guarantee of L3 writeback. The GAM
request-count limits require a minimum of one, so those fields cannot
close requester admission. `GAMT_DONE` covers translation and FIFO
state. It provides no independent fence for L3 or prior peer writes.
The next write-capable checkpoint requires a boot owner that can hold
firmware and display-proxy requests out while verifying earlier peer
destination retirement and fresh on-chip completion. Keep Pipe A on the
inherited mapping throughout. There is no new qualified payload for
that test. [Broadwell register reference, printed pp. 469, 532 and 966–967](https://cdrdv2-public.intel.com/690789/intel-gfx-prm-osrc-bdw-vol-02c-commandreference-registers.pdf)

The firmware command-handoff review starts at `52915feb4` against main
`479aa4c6b`, with Air6,1 PR 567 and Pro11,2 PR 590 still separate. A
read-only BIOS extraction matched the exact Apple CoreEG2 and Broadwell
EG2 images from the prior stop review. The active GOP's video readback
can copy on the CPU. Its accelerated branch first writes temporary
GGTT entries for the destination pages, so GOP readback cannot qualify
the no-GGTT-write completion test. No firmware method was invoked, and
no new one-shot was armed. The first native GGTT write is still gated
on independent peer and GPU completion and continuing requester exclusion.
[GOP dispatch and marker review](../intel-bdw-bcs-flush.md#gop-readback-and-a-fresh-marker)

The joined remapper checkpoint starts at `dc3efce7c` against main
`479aa4c6b`. Air6,1 PR 567 and Pro11,2 PR 590 have separate scopes.
The opt-in Air7,2 trial keeps both graphics BARs excluded by the
include-all remapper through graphics PCI bus-master inhibition,
the separate graphics remapper drain and PCI Command restoration.
Keep the original framebuffer pinned and record when peer-root
restoration starts so the collector can verify the nested lifetimes.
This trial covers untranslated memory requests and the two remappers.
Earlier peer writes to graphics BARs and on-chip completion still
require separate proof before a GGTT store.

Physical release `a5e9a187915b9e6d` at `34d0ee81c` completed the joined
trial in 59.771 ms. Both graphics BARs stayed excluded under the peer
root while the graphics remapper drained in 1.127 ms. PCI Command
read back `0x900007`, `0x900003`, then `0x900007`. The graphics hold
closed 1.160 ms before peer-root restoration began. The trial returned
both controls and the interrupt-remapping pointer remained unchanged.
Pipe A advanced from frame 719 to 723 on the original pinned backing,
including one frame while PCI bus mastering was off. All 65,536 lower
GGTT entries were checked, all 128 windows retired, and all 1,536
guarded translations matched after the drain. GGTT writes stayed at zero.

All three files in USB session `session-000661991e7eab3f-00` matched
the receipt hashes. The offline exFAT check passed and the drive was
unmounted. The one-shot cleared, Ubuntu returned at 1%, and the exact
run closed as `EDP_PEER_BARS_AND_GRAPHICS_DRAIN_RESTORED`. The joined
remapper controls are qualified on this Air. Native posted-write
completion at a peer destination, on-chip cache retirement and
firmware/display-proxy exclusion remain open.

The inherited no-GGTT-write proof checkpoint starts at `60e5be30c`.
Main `e00ee17f4` changes Settings and desktop smoke tests. Air6,1 PR 567
and Pro11,2 PR 590 remain separate. Scope is the inherited test's
completion checks and its host and Q35 fixtures. Require independent
peer-destination retirement after the engine and L3 acknowledgements,
under the same framebuffer pin and firmware/display-proxy exclusion.

The Ubuntu comparison enumerated 26 PCI functions using read-only
configuration access. No Address Translation Services capability was
reported. Only 16 functions exposed extended configuration space, and
the integrated GPU exposed 256 bytes. The inventory supplies no device
TLB invalidation route for proving earlier writes reached graphics BARs.
The native boot owner still needs independent peer-destination evidence
and fresh L3 writeback inside a live firmware/display-proxy hold.
[Intel VT-d specification, §6.5.4](https://cdrdv2-public.intel.com/774206/vt-directed-io-spec%20.pdf#page=124)

The read-only comparison also found the graphics I/O BAR enabled at
`0x3000` with a 64-byte extent. Intel documents this address/data port as
a way for CPU I/O instructions to reach the graphics registers and GGTT.
The previous joined trial held PCI Command at `0x0003`, leaving I/O
decode enabled. Firmware exclusion therefore needs to account for this
route in addition to CPU MMIO. The datasheet also specifies writes to
linear GMADR from DMI with unsupported GMADR reads, so a requester-side
readback through that aperture cannot serve as the destination witness.
[Intel Broadwell-U datasheet, §§2.3, 2.13 and 3.2.12](https://cdrdv2-public.intel.com/330835/5th-gen-core-family-datasheet-vol-2.pdf)

The inherited no-write verifier passed all 485 host transfer cases,
264 Q35 transfer cases and 47 host takeover cases. It refuses a missing
peer completion provider before acquiring the hold. A pending peer
write, expired clock, firmware return or display-proxy reopen after
acquisition retains the original pin and issues zero GGTT writes. The
freestanding build passed the 2 KiB frame check. These results qualify
the verifier under modeled device controls. Ubuntu remains at 1%
with release `a5e9a187915b9e6d` installed and no new one-shot armed.

The graphics I/O decode checkpoint starts at `df3eed55b` against main
`e00ee17f4`, with Air6,1 PR 567 and Pro11,2 PR 590 separate. Scope is the
Air internal display's existing boot remapper diagnostic, PCI Command
guard and exact receipt. Hold memory decode open and close both I/O
decode and bus mastering while the original Pipe A backing stays pinned.
Verify the original I/O BAR and exact PCI Command restoration before
returning the peer root. The native peer-destination, L3 and remaining
firmware/display-proxy ownership proofs are independent of this control.

Physical release `b7fa7812d58e2e30` at `92f7dd69f` completed the I/O
decode trial in 70.116 ms. PCI Command read back `0x900007`,
`0x900002`, then `0x900007`. The assigned I/O BAR remained `0x3001`
across 2,056 held checks. The graphics remapper drained in 1.130 ms
inside the hold, and PCI Command restoration was verified 1.144 ms
before peer-root restoration began. The interrupt-remapping pointer and
the original framebuffer fingerprint were unchanged. Pipe A advanced
from frame 733 to 734 during the hold. The scanout census checked
65,536 lower GGTT entries and retired all 128 read windows. All 1,536
guarded translations matched after the drain. GGTT stores stayed at zero.

All three files in USB session `session-00066199a6e3bf6e-00` matched
their SHA-256 receipts. The offline exFAT check passed and the drive was
unmounted. The one-shot cleared and Ubuntu returned automatically at
1%. The exact run closed as `EDP_PEER_GRAPHICS_IO_DECODE_RESTORED`.
The next native no-write checkpoint still needs to prove that earlier
peer writes reached their destination and that L3 writeback completed
while firmware and the display proxy remain excluded.

The full-surface no-write checkpoint starts at `50fe6d811`. Main
`8160256cd` and the independent scopes of Air6,1 PR 567 and Pro11,2
PR 590 were reviewed. The Broadwell boot drain core and its host and Q35
fixtures will require independent peer-destination completion for the
entire alternate surface, after fresh engine and L3 acknowledgements
and before returning the requester hold. Keep both translation vectors
and the original Pipe A pin under the same owner. A native test needs
live hardware providers for all of these checks.

The Broadwell DMI VC0 status bit reports flow-control negotiation.
Graphics PCI Advanced Features status reports outstanding non-posted
requests. Neither supplies destination completion for earlier posted
writes, and DMI reads through GMADR return unsupported. Three read-only
Ubuntu samples of the Air's LPC `GEN_PMCON_1` read `0x12e4`, with
`SMI_LOCK` clear. The earlier PCH capture showed an enabled I/O trap,
and Intel requires SMI to stay enabled while a trap is armed. The lock
sample establishes no firmware exclusion. The review changed no chipset
or GPU controls.
[Broadwell configuration and memory datasheet](https://www.intel.com/content/www/us/en/content-details/330835/5th-generation-intel-core-processor-family-volume-2-of-2-datasheet.html)
· [Intel platform I/O datasheet, pp. 166 and 431](https://www.intel.com/content/dam/www/public/us/en/documents/datasheets/core-m-processor-platform-i-o-datasheet.pdf)

The full-surface verifier now checks independent peer completion for
the exact loan after all five engines and fresh L3 acknowledge, then
rechecks the pinned original and alternate translation vectors before
returning the requester hold. The five new regression cases covered a
missing provider, pending peer writes, returning firmware, a reopened
display proxy and a changed alternate fetch-tail PTE. All reproduced
against the old path. The corrected path passed all 490 host and 269 Q35
cases with zero GGTT writes in the no-write tests. Twelve focused cases
also passed fatal ASan/UBSan, and the freestanding object met the 2 KiB
stack-frame limit.

The Air has no qualified provider for posted peer destination
completion or fresh L3 writeback under continuous firmware and
display-proxy exclusion. The earlier native park receipt observed no
powered block and zero fresh engine or L3 acknowledgements. Ubuntu
stayed at 1%, the one-shot stayed clear, and the I/O-decode USB session
remains the latest physical result.

The PCH firmware-source checkpoint starts at `929dd12cf` on main
`8160256cd`. Air6,1 PR 567 and Pro11,2 PR 590 are separate. Scope is the
Air peer I/O-decode capture and its receipt. Record the actual LPC
interrupt controls and trap configuration before the peer-root switch
and after restoration with Pipe A still pinned. Use read-only access
and keep the samples outside the remapper timing window. These samples
can identify which firmware controls need a handoff.

Three fresh read-only Ubuntu samples matched. LPC revision 3 had
`PMBASE=0x1801`, `RCBA=0xfed1c001`, `GEN_PMCON_1=0x12e4`,
`SMI_EN=0x33`, `SMI_STS=0x4900` and `TRSR=0`. Global SMI, APMC
and sleep-triggered SMI were enabled. `IOTR0=0x000000f000fc2001`
was the only armed trap. The sampling did not clear status or issue a
trapped cycle. The PCH's global enable controls its own delivery path,
and the CPU also supports SMI messages through the APIC. This evidence
does not supply a complete firmware hold.
[Intel platform I/O datasheet, pp. 329 and 444–447](https://www.intel.com/content/dam/www/public/us/en/documents/datasheets/core-m-processor-platform-i-o-datasheet.pdf)
· [Intel SDM, §33.2](https://cdrdv2-public.intel.com/868136/252046-081-sdm-change-document.pdf#page=904)

Release `aa508aa266295ff3` at `89fcc6f61` passed 14 local validation
jobs and both exact-payload Q35 paths. The VM refused the unsupported
chipset before device access, then saved verified files and reset
automatically with a workspace. It halted with no workspace. The collector
also replayed the previous physical I/O-decode receipt successfully.
The staged image is qualified for this prerequisite only. Its PCH
snapshots await native evidence. Ubuntu stayed at 1% with no one-shot
armed, and the full-surface no-write test still requires a maintained
firmware and display-proxy hold with independent peer and L3 completion.

The physical run of `aa508aa266295ff3` saved both PCH snapshots in USB
session `session-0006619a2ed8ef89-00`. The reads took 722 µs before
the peer-root switch and 724 µs after verified restoration. Both showed
`GEN_PMCON_1=0x12e4`, `SMI_EN=0x33`, `SMI_STS=0x100`, `TRSR=0`
and the same single armed trap, `IOTR0=0x000000f000fc2001`. Global SMI
delivery and the trap were already enabled before the SrvrOS device
drivers started. The PCH probe made no register writes.

Pipe A advanced from frame 728 to 732 on the unchanged pinned original
framebuffer, including a frame while graphics I/O decode and bus
mastering were held off. PCI Command and both remapper controls
restored, all 1,536 guarded translations matched, and GGTT writes
stayed at zero. All three USB logs matched their SHA-256 receipts and
passed the offline exFAT and unmount checks. Ubuntu returned
automatically at 1% and the one-shot cleared. This closes the read-only
PCH checkpoint. Native firmware exclusion, peer-destination completion,
and L3 writeback remain open.

The requester-hold checkpoint starts at `0409e6f5f` on main
`69c2047d9`. Air6,1 PR 567 and Pro11,2 PR 590 have separate scopes.
Scope is the Broadwell no-write drain and its host and Q35 fixtures.
Bind independent firmware and display-proxy hold generations to the
same pinned loan. A replacement hold cannot inherit evidence of engine,
L3 or peer completion from the previous generation. Keep both outer
holds through verified graphics reopening.

Read-only Ubuntu checks after the PCH test found
`IA32_VMX_BASIC=0x00da040000000012`, `IA32_SMM_MONITOR_CTL=0` and
`IA32_FEATURE_CONTROL=0x5` on all four logical CPUs. The processor
advertises dual-monitor support. The SMM transfer-monitor valid bit is
clear, and the feature-control MSR is locked with SENTER disabled. The
prior native PCH snapshots show the legacy trap still armed. The
available receipts supply no firmware graphics hold. The review used
read-only access throughout.
[Intel SDM, §33.15](https://cdrdv2-public.intel.com/868136/252046-081-sdm-change-document.pdf#page=921)

The display-fuse and codec receipts account for the video and audio
producers. Their native trial still read `0x1f` from the device-side
WiDi window after requester reopening, with no fresh engine or L3
acknowledgement. The firmware and display-proxy generation providers
cannot be backed by these endpoint observations. The Air needs a
sustained hardware hold, a fresh after-engine L3 acknowledgement, and
a separate destination-level witness for prior peer writes in that
same interval.

The verifier now records separate firmware and display-proxy generations
for the pinned loan before the drain touches graphics registers. It
checks both through the five engine acknowledgements, fresh L3
writeback, peer completion and return. Six regressions reproduced on
the previous core, covering missing or absent holds, loss during the
L3 wait, and replacement of either hold after the drain. The updated
core passed all 496 host cases and 275 Q35 cases, including retention of
the loan and Pipe A pin on late loss. It also passed the freestanding
2 KiB stack-frame check. Ubuntu stayed at 1%, with no new one-shot
or USB session. The verified native PCH session remains the latest run.

The native hold review at `c41e88caa` checked main `6ce8d9333` and the
separate Air6,1 and Pro11,2 device work. Scope is the Air7,2 host-bridge
and GT completion paths in PR 301. The archived PCH and ordered-hold USB
files matched their recorded SHA-256 hashes. The PCH run established
Pipe A frame progress with the original backing pinned while graphics
I/O decode and bus mastering were off. The ordered-hold run bracketed
every sample with the original Pipe A pin, with no sustained powered
block, fresh engine acknowledgements, or fresh L3 acknowledgement.

Read-only Ubuntu PCI configuration confirmed the `8086:1604` host
bridge, the `8086:1626` graphics function, and MCHBAR enabled at
`0xfed10000`. The documented graphics alias at GTTMMADR offsets
`0x10000–0x13fff` routes to MCHBAR and requires graphics memory decode.
Direct host MCHBAR exposes graphics frequency and power state fields.
The GAM request (`0x40d0`) and GT-protected L3 acknowledgement
(`0x8038`, bit 0) are graphics registers outside that alias. The direct
host window provides no documented way to request the hold or observe
that acknowledgement with graphics memory decode closed. The available
Broadwell uncore events count write allocations or outstanding
requests to the memory controller. A quiet counter supplies no proof
that an earlier write reached its peer destination.
[Broadwell-U datasheet, §§2.7 and 4.2.46–49](https://www.intel.com/content/www/us/en/content-details/330835/5th-generation-intel-core-processor-family-volume-2-of-2-datasheet.html)
[Broadwell register reference, printed p. 859](https://cdrdv2-public.intel.com/690789/intel-gfx-prm-osrc-bdw-vol-02c-commandreference-registers.pdf)
[Intel Broadwell uncore event definitions](https://perfmon-events.intel.com/platforms/broadwell/uncore-events/uncore/)

The combined no-write trial remains gated on a native hold that keeps
firmware and display-proxy requests excluded while SrvrOS observes
both peer-destination completion and a fresh L3 acknowledgement after
the engine drain. The Air stayed on Ubuntu at 1% with no one-shot
armed. No new trial or USB session was created.

The peer exclusion lifetime checkpoint starts at `35e9446d6` on main
`6ce8d9333`. Air6,1 PR 567 and Pro11,2 PR 590 remain separate. Scope is
the Broadwell no-write verifier and its host and Q35 fixtures. Keep the
same live peer exclusion from admission through verified reopening.
Destination completion still requires its own observation under the
active GPU ticket. The Pipe A pin and range loan stay held on uncertain
return.

The Air's Thunderbolt root port exposed PCIe Transactions Pending, and
its integrated, bus-master-enabled xHCI controller exposed only power
management and MSI capabilities. Root-port status cannot cover that
integrated requester. The host DMI VC0 Resource Status register reports
virtual channel negotiation and flow-control initialization. Neither
observation provides a destination receipt for previously posted peer
writes to the graphics aperture.
[Broadwell-U datasheet, §§2.14 and 4.1.7](https://www.intel.com/content/www/us/en/content-details/330835/5th-generation-intel-core-processor-family-volume-2-of-2-datasheet.html)

The verifier now checks the peer exclusion generation separately from
the destination receipt and the firmware and display-proxy holds. Five
new cases reproduced on the previous implementation. They cover a
missing provider, an absent hold, loss during the L3 wait, and replacement
after the completion receipt or during reopening. All 501 host cases and
280 Q35 cases passed, along with the freestanding 2 KiB frame check. The
Air still lacks a qualified destination receipt under a sustained native
hold with fresh L3 completion. Ubuntu stayed at 1% and no boot was armed.

The fresh backing checkpoint starts at `11e936ea0` with main `6ce8d9333`,
Air6,1 PR 567 and Pro11,2 PR 590 reviewed. Scope is the Air pre-driver
peer root, a whole-table GGTT census and its exact USB receipt. Reserve
ordinary RAM separately and inspect the upper Pipe A candidate with
the peer root denying both graphics BARs and access to the private RAM.
Keep the inherited surface pinned. This trial can establish the backing
and layout prerequisite while leaving the occupied mapping unchanged.

Release `f6134fa730f8bf2f` at `1111c8cc0` completed the native
fresh-range census in USB session `session-0006619b023e6bdd-00`. The
active peer root excluded the two graphics BARs and the reserved
1,484-page private extent at `0x411000` for covered requesters. The
census checked all 1,048,576 GGTT entries in 731.028 ms and found no
alias to that backing. All 1,484 entries starting at GPU address
`0xffa00000` matched the inherited fallback PTE `0x8c001001`.

Pipe A advanced 44 frames with the original backing pinned and its
digest unchanged. All 2,048 read windows retired, the upper diagnostic
loan returned, and the peer root and interrupt-remapping state restored.
The run made zero PCI Command or GGTT stores. All three USB files passed
SHA-256 verification and the offline exFAT and unmount checks. Ubuntu
returned at 1%, the one-shot cleared, and recovery `9aa8dbf6fbda8252`
remained installed.

This closes the no-write layout prerequisite. The upper PTEs still
point to inherited backing. The first one-page bind and rollback needs
continuous requester exclusion and independent GPU completion before
changing any of those entries.

The upper one-page transaction starts at `6e75de1a7` on main
`6ce8d9333` with Air6,1 PR 567 and Pro11,2 PR 590 still separate.
Scope is the Broadwell inherited one-page drain, bind and Q35 fixtures.
Use a GPU-only driver loan for a temporary bind and require an independent
translated read through the upper address. Keep firmware, display-proxy
and peer exclusion live through rollback and reopening.

The shared one-page transaction now accepts a GPU-only driver loan
bounded by the full Air GGTT. The observer checks the original, scratch
and restored contents through the live GPU address. The BAR2 reader
refuses GPU-only addresses. Both PTE stores and invalidations stay under
the original ticket and the independent requester holds. Nine new cases
passed on the host and in Q35, including stale translation in either
direction, pending peer writes, missing L3 completion, and loss of peer
exclusion during the bind or reopening. The complete suites passed
511 host and 290 Q35 cases.

The Air still needs the native hold, independent GPU completion and an
admitted translated reader for this operation. The no-write census is
the latest hardware evidence. No new boot was armed.

The joined upper-range remapper checkpoint starts at `98ef8f425` on
main `9e5071e63`. The Air6,1 and Pro11,2 device work remains separate.
Scope is the Air pre-driver peer root, the upper GGTT reservation and
the guarded graphics-remapper diagnostic. Keep Pipe A pinned and the
same peer root active while independently bracketing the graphics
remapper drain with upper-slot and GT power observations. Completion of
this checkpoint covers that remapper and layout. Native on-chip
completion and write authority remain separate.

Release `cfc24dd087361ee3` at `d4d003874` completed the joined
checkpoint in `session-0006619c4a2d9f76-00`. Under the same peer root,
the census checked all 1,048,576 GGTT entries and retired all 2,048 UC
read windows. All 1,484 entries from GPU address `0xffa00000` matched
fallback PTE `0x8c001001`. Pipe A advanced 44 frames during the census
and one more during the graphics PCI hold, with the original backing
pinned and its preservation digest unchanged.

Graphics PCI Command changed from `0x0007` to `0x0002` and back,
keeping memory decode enabled. The graphics remapper acknowledged the
drain in 1.132 ms. Three ordered GT and upper-PTE samples bracketed the
acknowledgement and PCI reopening. All three returned the same PTE,
clear forcewake ACKs and unchanged RC6 residency. The graphics controls
and peer root restored in order, interrupt-remapping state and sampled
PCH SMI/trap registers matched, and the private backing reservation
returned. The trial performed zero GGTT stores.

All three USB logs matched their SHA-256 records. Offline exFAT and
unmount checks passed. Ubuntu returned automatically at 1%, the one-shot
cleared, and recovery `9aa8dbf6fbda8252` remained installed. A writable
bind still requires a live native hold covering firmware and the
display proxy, independent completion of outstanding peer writes and
on-chip GPU work including engine and L3 completion, and an independent
translated read through the upper address to verify bind and rollback.

The same-hold completion checkpoint starts at `e4396fbe7` on main
`9e5071e63`. Air6,1 PR 567 and Pro11,2 PR 590 remain separate. Scope is
the Broadwell no-write drain verifier and its host and Q35 fixtures.
Keep Pipe A pinned and require a fresh L3 acknowledgement after the peer
destination receipt. Preserve the original deadline and all requester
checks. The physical test still depends on providers for the native hold
and the peer destination receipt.

The verifier now takes the peer-destination receipt after a quiet packet
with all five engines acknowledged and WiDi closed. It then requires a
new quiet L3-low packet and a subsequent rising acknowledgement under the
same ticket and requester generations. An earlier L3 pulse alone keeps
the loan and Pipe A pin held. A later ordered pulse permits the no-write
return. The original 10 ms deadline is unchanged. All 513 host cases,
292 Q35 cases and 16 peer receipt parser cases passed, along with the
freestanding 2 KiB frame check.

The Air still needs two native providers. The first must keep the GPM
request and WiDi exclusion live while engine and L3 acknowledgements
remain readable. The measured `MISC_CTRL0=0xc5280000` locks CPD GO
messaging off and the L3 message acknowledgement is GT-controlled. The
second must witness prior writes reaching the graphics BAR destination.
Intel's VT-d drain and UEFI's PCI Flush describe completion to system
memory. The verified upper-range run supplies that narrower remapper
evidence. Ubuntu remains at 1% with the recovery image installed and no
new one-shot armed or USB session generated.
[Broadwell register reference, pp. 587–592, 607 and 859](https://cdrdv2-public.intel.com/690789/intel-gfx-prm-osrc-bdw-vol-02c-commandreference-registers.pdf)
· [Intel VT-d specification, §6.5.4](https://cdrdv2-public.intel.com/774206/vt-directed-io-spec%20.pdf#page=125)
· [UEFI 2.10, §14.2.15](https://uefi.org/specs/UEFI/2.10/14_Protocols_PCI_Bus_Support.html#efi-pci-root-bridge-io-protocol-flush)

The boot-owned reset admission checkpoint starts at `6fc36e9e1`
against main `9e5071e63`. Air6,1 PR 567 and Pro11,2 PR 590 remain
separate. The upper-range session still matches the 26-function profile,
with the `8086:9cb1` xHCI function halted and bus mastering enabled.
Read-only Ubuntu inventory confirms `00:1c.4` and `07:00.0` as the
Thunderbolt root port and NHI. Their clear Transactions Pending fields
and xHCI's halt establish controller state. No reviewed interface
establishes destination completion for earlier posted DMI VC0 writes
to GMADR. Reads through that route are unsupported. This leaves at
least the aperture path uncovered, so the continuous inherited
handoff test is blocked.
[Broadwell-U datasheet, §2.14](https://cdrdv2-public.intel.com/330835/5th-gen-core-family-datasheet-vol-2.pdf#page=35)
· [xHCI specification, §5.4.1](https://www.intel.com/content/dam/www/public/us/en/documents/technical-specifications/extensible-host-controler-interface-usb-xhci.pdf#page=393)

Scope shifts to the existing brief-blank display takeover, its Broadwell
PCI reset admission and host/Q35 fixtures. Require independent peer
destination completion under the original request and a subsequent fresh
L3 acknowledgement before closing PCI decode. Keep the original backing
pinned. Native testing still requires a working requester hold and a
destination receipt, plus qualified panel and range recovery.

The boot-owned takeover now refuses before blanking when the peer
completion provider is missing. Once the native-style block is active
in the fixture, the PCI reset core requires the receipt for both saved
graphics BARs, rechecks the hold, and arms L3 only from a new quiet low
sample. Pending peer writes, loss of the owner during the receipt, or an
L3 pulse before the receipt can qualify keep the backing pinned and
prevent PCI decode closure, remapper stores, AFCTL and GGTT writes.
The early-pulse case reached reset on the previous core. The new gate
passed 24,671 host eDP checks, all 51 takeover cases on the host and in
Q35, the 16 peer parser cases and the freestanding 2 KiB frame check.

This qualifies the reset admission sequence with modeled providers.
The Air still needs a native hold and independent completion for the
uncovered graphics aperture path before a new payload can be armed.
Ubuntu stayed at 1% with the recovery image installed. The one-shot
remains clear and the verified upper-range USB session remains current.

The upper takeover probe starts at `84bf0973a` on main `9e5071e63`.
Air6,1 PR 567 and Pro11,2 PR 590 remain separate. Scope is the existing
no-PTE-write takeover, its post-reset reservation and host/Q35 fixtures.
Probe the already exercised `0xffa00000` Pipe A address with a live
matching GGTT capacity and the original backing pinned. The native
requester hold, peer destination receipt and reset proof still gate
admission to this read-only loan.

The Air's read-only Ubuntu configuration sample matched host bridge
`8086:1604`, `GGC=0x02c1` and both saved graphics BARs. The closed
upper-range boot receipt records an 8 MiB GGTT. The takeover probe now
checks that live size before reserving the upper entry and brackets
the dark and restored PTE reads with the same size and owner checks.
It returns a matching inherited PTE without using a CPU aperture alias.
An absent or undersized GGTT refuses before the first PTE read. A size
change after panel recovery keeps the loan and framebuffer pinned.

The previous probe refused `0xffa00000` in the fixture. All 57 takeover
cases now pass on the host and in Q35, including six upper-range cases.
The full 24,671-case host eDP suite and the freestanding 2 KiB frame check
also pass. The probes make zero GGTT writes. The physical requester hold
and peer-completion prerequisites remain open. Ubuntu stays at 1%, with
the existing USB evidence and recovery release and no reboot armed.

The interrupt-ordering review starts at `2c82dbee7` on main `9e5071e63`.
It uses read-only PCI and DMAR evidence on this Air, with the inherited
upper-range session as the SrvrOS reference. Air6,1 PR 567 and Pro11,2
PR 590 remain separate. The include-all remapper at `0xfed91000`
reports `CAP=0x00d2008c20660462` and `ECAP=0x0000000000f010da`.
Interrupt remapping is available and active in xAPIC mode on Ubuntu.
The distinct VT-d interrupt-posting and device-TLB capability bits are
clear. The interrupt-posting mechanism in VT-d §5.2.4 is unavailable on
this unit.

The integrated xHCI has MSI and exposes no PCIe Device Control capability.
The Thunderbolt NHI and AHCI SSD have Relaxed Ordering Enable set in this
Ubuntu snapshot, and the Thunderbolt root port, camera and wireless
endpoint have it clear. That observation establishes current configuration
only. An ordinary interrupt would need a freshly identified terminal
operation for every relevant source and documented ordering to the
graphics destination for the earlier requests. The observed settings and
the controller interfaces reviewed leave those receipts unverified.
[Intel VT-d specification, §5.2.4](https://cdrdv2-public.intel.com/774206/vt-directed-io-spec%20.pdf)
· [PCI Express Base Specification, §6.1.4](https://www.pedestrian.com.cn/_downloads/d2f2495e73c44b8c3a8dfd4c399f50f0/PCIE_V4.0.pdf#page=498)

Broadwell's GT write-watermark timeout governs when the write pipe issues
queued requests. The GPM L3 message at `0x8038` reports completion of the
separate cache block and flush, and GPM can clear the bit when it samples
it. The read-only Air trace still supplies no held, fresh L3
acknowledgement. The same-hold checkpoint therefore remains blocked on a
destination receipt and a live GPM requester hold or a firmware handoff
that can establish both guarantees. No chipset or GPU control was written,
and no new SrvrOS boot or USB session was created.
[Broadwell register reference, `WR_WATERMARK` and `MSG_L3_LPFC`](https://cdrdv2-public.intel.com/690789/intel-gfx-prm-osrc-bdw-vol-02c-commandreference-registers.pdf)

The repeated native Pipe A flip checkpoint starts at `61d4f6e98`. Main
`fc8410da9` and the separate Air6,1 branch `dfdfd2da4` were reviewed. Scope
is the existing aliased-scanout diagnostic and its boot/USB collector. Keep
the original display, read-only PTE vectors and pipe writer pinned across
four independently admitted vblank flip/return pairs. Check frame and CRC
evidence for every pair. Maintain zero pixel and GGTT writes. Separately
inspect the Air's read-only firmware inventory for the inherited requester
handoff required by a writable second framebuffer.

Physical release `9d14efd305604c84` (`56c8b3a50`, session
`session-000661830177db53-00`) completed all four Pipe A round trips in
320.783, 333.376, 333.372 and 333.342 ms, including the diagnostic CRC
windows. In every pair both surface changes latched one frame after they
were armed. The original and alternate CRCs were `0x3a6265c6` and
`0xb6a2f285`, with the original CRC restored each time. All 25 guarded
translation checks passed, with zero GGTT or pixel writes. The three
USB logs passed offline exFAT verification. The one-shot returned to
Ubuntu automatically at 1%. This qualifies repeated aliased flips and
restoration. The writable second buffer and desktop backend are pending.

The read-only firmware inventory for Boot ROM `489.0.0.0.0` found legacy
EFI SMM registration and dispatch protocols in conventional firmware
driver files. The inspected drivers did not establish a display-range
handoff or attest that their SMM paths are unable to access IGD. Ubuntu
i915 also reports that this internal eDP sink lacks panel self-refresh
and panel replay.

The next CPU staging checkpoint starts at `56c8b3a50`. Main `fc8410da9`
and Air6,1 `dfdfd2da4` were reviewed. Scope is the Broadwell private
scanout buffer preparation and its joined transfer fixture. Copy desktop
XRGB8888 staging into an explicitly admitted unswizzled X-tiled inactive
buffer, including its padded rows and fetch tail, then verify the image
through the modeled published mapping and flip/return. Native layout,
live range ownership and cache visibility still require hardware proof.

All 452 host transfer cases and 231 Q35 cases passed. The joined test
verifies the linear source against the displayed CRC after tiling and
publication, checks all padding and fetch-tail bytes, and refuses invalid
strides, spans and overlapping buffers before writing. The exact routine
also matched 1,388,544 pixels including padding through the Air's
hardware-detiled aperture on an Ubuntu/i915 private object. The panel
remained active at 1%. A SrvrOS-admitted buffer and native Pipe A CRC of
its staged pixels remain to be qualified.

The mapped-buffer update checkpoint starts at `425b27c6e`. Shared main
`fc8410da9`, Air6,1 `dfdfd2da4` and Pro11,2 `ae07da8ec` were reviewed.
Scope is the scanout publication and RAM lifetimes. Serialize a CPU copy
into an inactive, already mapped buffer with software reader pins and an
independent device-retirement check. Finish cache publication before
admitting another reader, without changing GGTT entries. Reuse the live
range provider and existing host and Q35 transfer fixtures.

Mapped-buffer updates now verify retirement before the copy and again
before permitting any new reader. The joined Broadwell fixture copies
two frames into the existing mapping, observes the latest frame through
modeled scanout, and restores the original surface and translations.
All 452 host and 231 Q35 transfer cases passed. Publication and backing
checks also passed under fatal ASan/UBSan. Failed cache publication keeps
both the mapping and RAM pinned. The native writable range remains pending.

The two-buffer flip checkpoint starts at `de0316886`. Shared main
`fc8410da9`, Air6,1 `dfdfd2da4` and Pro11,2 `ae07da8ec` were reviewed.
Scope is the Broadwell primary-plane runtime controller and the joined
scanout fixture. Reuse the existing lifetime and publication interfaces
to alternate two owned buffers, keep the original pinned, and separate
the vblank latch from old-reader retirement before reusing either buffer.

The controller now alternates two published surfaces and restores the
inherited surface through the same vblank protocol. The fixture checks
the staged pixel after each latch and keeps both reader pins on an
uncertain surface store, an elapsed retirement deadline or exhausted
retirement polls. All 456 host transfer cases and 235 Q35 cases passed.
All four runtime cases passed under fatal ASan/UBSan. The actual core also
compiled with the kernel's 2 KiB stack-frame limit.
The live Air range provider and connection to normal desktop presentation
are pending.

The desktop backend checkpoint starts at `724df1495`. Shared main
`fc8410da9`, Air6,1 `dfdfd2da4` and Pro11,2 `ae07da8ec` were reviewed.
Scope is the fixed-mode owned presentation API, its Broadwell adapter,
and the joined host and Q35 fixture. Use the normal desktop staging,
checkpoint, close and owner-reacquisition paths with two persistent mapped
buffers. The adapter requires a live device owner before registration.

The Broadwell backend now runs through the normal owned display API.
The joined fixture stages three changing frames, restores the inherited
surface on owner exit, and admits a new process with a later request
sequence. An uncertain second flip retains both reader pins and staging.
All 458 host transfer cases and 237 Q35 cases passed, along with the normal
presentation regressions, both desktop cases under fatal ASan/UBSan, and the
freestanding compiler stack check. The
Air's ordinary boot continues to use its inherited framebuffer until a
native provider can supply both writable scanout mappings.

The i915 boot-order comparison starts at `70b671f18`. Main `fc8410da9`
and the separate Air6,1 `dfdfd2da4` scope were reviewed. The local Ubuntu
test uses its stock kernel and initramfs with a one-shot trace for GT
reset, initial plane import, first GGTT bind and invalidation. A private
buffer calibrated the bind and invalidation function tracepoints. Keep
Ubuntu's default and the installed SrvrOS recovery payload available.
This comparison supplies reference ordering for the native owner.

The stock Ubuntu `7.0.0-44-generic` one-shot captured the Air's actual
probe with zero trace overruns and eDP enabled. It entered the first Gen8
engine reset 0.617 ms into probe. The initial-plane import began 166.447 ms
after the reset entry and bound offset zero, spanning `0x54c000` bytes.
The trace shows the GGTT insert and invalidate in that bind. Private
binds near the top of the 4 GiB GGTT followed, and the first traced
Pipe A primary update came after GT hardware initialization. Ubuntu
returned normally at 1%. The trace supplies execution order. It does
not establish reset completion, prior memory retirement or firmware
and proxy exclusion for SrvrOS.

The next above-aperture desktop checkpoint uses main `fc8410da9`,
Air6,1 `dfdfd2da4` and Pro11,2 `30614ce55` as reviewed references.
Scope is the joined Broadwell host and Q35 presentation fixture. Drive
both compositor buffers from one modeled GPU-only range, retain the
original framebuffer, and verify both the inherited base and the
original GPU-only translations on return. Native range admission
continues to require independent requester exclusion and completion.

The next physical checkpoint reuses the read-only alias flip recipe and
qualifies a Pipe A base of `0xffa00000`, near the top of the observed
4 GiB GGTT. The aperture and original framebuffer stay pinned. Read and
compare the full alternate extent and original backing before each
flip. Keep zero GGTT and pixel writes, retain the existing rollback and
record the exact high address in the USB receipt. This checks the upper
address bits used by scanout while the native range grant is still pending.

Physical release `5ecc9926160a2a6e` (`3d3aaac8a`, session
`session-0006618411fb7e7c-00`) completed all four round trips at
`0xffa00000`. Each of the eight switches latched on the next frame.
The stable alternate CRC was `0xb6a2f285` and the restored original CRC
was `0xf6aa04e2`. All 25 vectors passed with zero GGTT or pixel stores.
The matching USB receipt passed offline verification and Ubuntu
returned automatically at 1%. The modeled desktop also passed 459
host and 238 Q35 cases with two buffers beyond BAR2.

The next checkpoint starts at `3d3aaac8a`. Main `fc8410da9`, Air6,1
`dfdfd2da4` and Pro11,2 `30614ce55` were reviewed. Scope is the shared
scanout publication interface, its Broadwell command and scanout
callers, and the host and Q35 fixtures. Give the retirement check the
exact publication so two buffers can share a device owner and retire
independently. Preserve the original framebuffer pin and hardware
admission requirements.

Both CPU-update and mapping-restore checks now receive the original
publication. The desktop fixture verifies each buffer against its own
reader state while the other is active. The host scanout, command mapping,
blitter and eDP suites passed, along with 238 Q35 scanout cases and 46 Q35
takeover cases. The Broadwell alias image also built. Native deployment
still requires the live range and independent requester and completion
proofs.

The next presentation lifetime checkpoint starts at `15836e4a0`. Main
`fc8410da9`, Air6,1 `dfdfd2da4` and Pro11,2 `30614ce55` were reviewed.
Scope is the Broadwell two-buffer controller, publication lease validation
and the joined host and Q35 fixture. Recheck both exact allocator entries
around the provider callback so loss of a lease cannot complete a flip or
release a reader pin. Preserve the native hardware admission checks.

The Broadwell controller now checks each buffer's exposed allocator
entry before and after the device owner's validation. The late-fault
fixture quarantines the old buffer after the new surface latches and
before releasing the old reader. The previous controller accepted the
flip. The fixed controller faults and retains both pins and the display
reservation. Host scanout, command-mapping, blitter and eDP suites
passed. Q35 passed all 239 joined scanout cases and both presentation
fixtures. The Broadwell alias image built. The native writable range
and hardware completion proof remain pending.

The next one-page bind checkpoint starts at `3c0a5f785`. Main
`fc8410da9`, Air6,1 `dfdfd2da4` and Pro11,2 `30614ce55` were reviewed.
Scope is the Broadwell boot-page borrower, its guarded MMIO adapter and
the host and Q35 fixtures. Keep the original allocator loan serial from
admission through exchange, invalidation, marker reads and return. Reject
use of the same loan storage after it has been released and reissued.

The one-page transaction now retains the original loan serial and checks
the lender's serial and extent. The guarded MMIO path checks the same loan
before any store, invalidation, posting read or aperture sample. Both
regressions reproduced stale-loan acceptance on the previous code. The
fixed code refused the first store in one case and refused the first
posting read in the other. Both failures retained the display pin. The
host suites, 241 Q35 scanout cases and 46 Q35 display-takeover cases passed.
Both updated objects passed the freestanding compiler's 2 KiB stack-frame
check. The native traffic hold and writable grant remain unverified.

The outer drain follow-up starts at `8c28d7481`. Main `fc8410da9`, Air6,1
`dfdfd2da4` and Pro11,2 `30614ce55` were reviewed. Scope is Broadwell
traffic-drain cleanup and its joined fixture. A failed observation before
the first traffic request must verify the original allocator loan before
returning it or the framebuffer pin. This uses the existing drain guard
and keeps all hardware prerequisites intact.

The new drain regression reissues the interval during the first Pipe A
read. The previous cleanup released the replacement and the framebuffer
pin. The fixed path retains the pin and leaves the replacement untouched,
with no traffic request, release callback or PTE write. The joined host
suite and all 242 Q35 scanout cases passed. The updated drain also passed
the freestanding 2 KiB stack-frame check.

The display-takeover cleanup follow-up starts at `281dc37be`. Main
`fc8410da9`, Air6,1 `dfdfd2da4` and Pro11,2 `30614ce55` were reviewed.
Scope is the original parent and child allocator loans across dark-panel
observation, panel restore and cleanup. The Air6,1 Makefile changes are
outside the Broadwell takeover fixture. Keep the inherited pin if the
original loan is replaced during provider validation.

The takeover now records both original allocator serials and verifies their
reservations before returning the framebuffer pin. The regression replaces
both records during the dark-panel check. The fixed path restores the panel,
keeps the pin and leaves the replacement loans untouched. It issues no GGTT
store. The host suite and all 47 Q35 takeover cases passed, along with the
freestanding 2 KiB stack-frame check.

Three read-only Ubuntu samples of the Air's Wildcat Point-LP LPC
controller (`8086:9cc3`, revision 3) found global SMI enabled and I/O
trap 0 enabled (`IOTR0=0x000000f000fc2001`). The other three trap
registers were zero. Intel requires SMI to remain enabled while
chipset I/O traps are armed. This rules out toggling global SMI with
that trap configuration. No PCH control or status register was written.
[Intel platform I/O datasheet, pp. 166 and 329](https://www.intel.com/content/dam/www/public/us/en/documents/datasheets/core-m-processor-platform-i-o-datasheet.pdf)

Decoding the saved IOTR0 word shows a write-only port-I/O trap at
`0x2000`–`0x20ff`, with all byte enables ignored for matching. The raw
address mask covers the entire low address byte. Ubuntu's resource map
has no assigned I/O port resource in that window. The trap covers port
cycles and gives no bound on which memory the handler could access.
[IOTRn register fields, p. 329](https://www.intel.com/content/dam/www/public/us/en/documents/datasheets/core-m-processor-platform-i-o-datasheet.pdf#page=329)

The read-only Boot ROM review found two legacy SMM-related modules
with code for the same four RCBA trap registers. The code corroborates
firmware management of the trap configuration. Cross-references found
one executable consumer of both trap-provider interfaces, plus a second
module with a dispatch dependency. The executable consumer registers
both fixed and dynamically assigned I/O ranges. The active trap's owner
and whether its handler accesses the GPU remain unverified.

The two dynamic write registrations in the captured consumer ask for four
bytes each. The provider's allocation branch programs a 256-byte hardware
trap, which reproduces the saved IOTR0 word if it allocates base `0x2000`.
One candidate's fixed PCI table covers PCH devices and root ports. The other
candidate enters a PCH root-port power path. The register word cannot
distinguish those callbacks or account for their indirect accesses. The
review used the saved ROM bytes and did not trigger the trap.

An Ubuntu `7.0.0-44-generic` read-only comparison sampled `MSR_SMI_COUNT`
on all four online logical CPUs 61 times over 15 seconds. Every sample
read `13,14,14,14`. CPU 0 and CPU 2 share a physical core and reported
different totals. The earlier SrvrOS boot-CPU check covers its own sampled
counter. The Ubuntu comparison does not identify when the counts diverged
or establish firmware exclusion during the native transaction.
[Linux turbostat SMI counter reference](https://raw.githubusercontent.com/torvalds/linux/v7.0/tools/power/x86/turbostat/turbostat.8)

The Air's `IGPU._DOS` method updates the ACPI output-switch policy.
The OpRegion event paths use the ACPI video and backlight readiness
fields. Ubuntu's read-only i915 snapshot confirmed OpRegion 2.0.0,
`DRDY=1`, `ARDY=1`, and `TCHE=2` (backlight). These readiness fields
describe display event handling. The interface supplies no completed
GPU drain or exclusive GGTT interval.
[ACPI display methods](https://uefi.org/htmlspecs/ACPI_Spec_6_4_html/Apx_B_Video_Extensions/display-specific-methods.html)
[Linux i915 OpRegion readiness](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/i915/display/intel_opregion.c#L1095-L1132)

The loaded ACPI tables were checked for an independent IGPU power-off or
reset route. The DSDT identifies `\_SB.PCI0.IGPU` as `00:02.0`. It has no
device power or reset methods, and none of the eleven SSDTs, including
three dynamic CPU tables, extends that scope. All twelve raw tables lack
`_PR3`, `_PRR` and `_RST`. Linux reports `d3cold_allowed=1` as policy
while the GPU is active in D0. The firmware tables supply no ACPI IGPU
power-removal or reset operation for this handoff. The Linux check used
read-only queries and did not evaluate AML methods.
[ACPI device power management objects](https://uefi.org/specs/ACPI/6.5_A/07_Power_and_Performance_Mgmt.html)
[Linux PCI power policy attribute](https://github.com/torvalds/linux/blob/v7.0/Documentation/ABI/testing/sysfs-bus-pci#L260-L270)

Five read-only Ubuntu samples matched the native display WD fuse and
disabled capture function. The WD activity counters and KVMR display-well
request also read zero. The [display reader review](../intel-bdw-primary-range.md#auxiliary-display-readers-under-the-same-hold)
records the documented scope of the fuse and the separate open GT requester.

Three Ubuntu reads with the i915 forcewake reference held returned zero
from `GAMTARBMODE` (`0x4a08`). Bit 0 is an arbiter-wide translation bypass.
The register provides no interval boundary or retirement receipt. Bit 2
forces the HDC invalidation acknowledgement instead of relaying the client
value. Both controls were clear in the sampled i915 state. The native bind
uses ordinary translations and requires the actual client completion.
[Broadwell register reference, pp. 535–537](https://cdrdv2-public.intel.com/v1/dl/getcontent/690789)

Intel specifies `GTTMMADR` as the CPU programming route for GGTT entries.
The physical GTT stolen-memory address therefore provides no alternate
writer while PCI memory decode is closed.
[Broadwell Memory Views](https://www.x.org/docs/intel/BDW/intel-gfx-prm-osrc-bdw-vol05-memory_views_0.pdf#page=16)

Three read-only Ubuntu host-bridge samples confirmed a locked 16 MiB
Management Engine DRAM segment above 4 GiB. The CPU window at the same
numeric address maps to reclaimed low DRAM. The [address-decode review](../intel-bdw-primary-range.md#management-engine-memory-decode-on-air72)
accounts for the dedicated DMI VCm path when choosing private backing.
Native GPU retirement and the other firmware access paths remain open.

Reclaimed 181 MiB from zero-filled extents in three archived initramfs
paths, two of which reference the same inode. All three kept their original
length and manifest SHA-256. The current and recovery payloads were outside
the cleanup.

The preparation follow-up starts at `efce8dff4`. Main `fc8410da9`, Air6,1
`dfdfd2da4` and Pro11,2 `30614ce55` were reviewed. Scope is the host-side
staged initramfs and verified payload bank. Preserve zero extents as holes
while keeping the original bytes, release manifest, independent recovery
copy and FAT installation checks. The Air6,1 stage code has separate profile
changes. This follow-up keeps its copy behavior scoped to the initramfs.

The staged and banked copies preserve the initramfs bytes and mode. The
banked copy of exact release `5ecc9926160a2a6e` used 54.1 MiB of allocated
space for a 139.1 MiB file. Q35 booted that copy, saved diagnostics to clean
exFAT, verified the offline file bytes and reset. With the workspace removed,
the same copy halted as expected. All 173 boot and workflow host tests passed.

The runtime flip retirement follow-up starts at `8d15aa9f9`. Main
`fc8410da9`, Air6,1 `dfdfd2da4` and Pro11,2 `30614ce55` were reviewed.
Scope is the Broadwell presentation controller and joined host/Q35 fixture.
Check both scanout leases after the final clock sample and before releasing
the old reader pin. Keep the same deadline and preserve both pins if the
closing sample loses a loan. A writable native range remains a separate
hardware prerequisite.

The regression quarantines the new scanout buffer during the deadline sample
after the provider confirms old-reader retirement. The previous path reported
the flip complete. The fixed path faults and keeps both reader pins and the
inherited display pin. All 464 host transfer cases and 243 Q35 cases passed,
along with the lifetime and publication suites and the freestanding 2 KiB
stack-frame check.

The one-page write-admission follow-up starts at `b3f167f77`. Main
`fc8410da9`, Air6,1 `dfdfd2da4` and Pro11,2 `30614ce55` were reviewed.
Scope is the Broadwell boot drain and joined transfer fixture. Sample the
original deadline again after the final powered traffic and owner checks
for the exact PTE exchange and invalidation. Keep the inherited framebuffer
and any uncertain mapping pinned. A native request provider and fresh GPU
completion remain prerequisites for every GGTT store.

Both fault injections reproduced a late write on the previous code. The
fixed path refuses the exchange if the original deadline has expired. If
the entry was already exchanged when the deadline expires, it refuses
invalidation and retains the original framebuffer, interval, traffic
ticket and uncertain translation. The same clock check covers posting.
The fix adds a clock sample at those three boundaries under the existing
10 ms deadline. All 466 host transfer cases and 245 Q35 cases passed, along
with the publication and lifetime suites and the freestanding frame check.

The traffic ticket timing follow-up starts at `469af303e`. Main `fc8410da9`,
Air6,1 `dfdfd2da4` and Pro11,2 `30614ce55` were reviewed. Scope is the
Broadwell drain transaction before acquisition and relinquishment of the
device traffic ticket, and its joined fixture. Check the original clock after
the final hardware observation and before requesting or releasing the ticket.
An expired held transaction keeps the range and framebuffer pinned.

Both regressions reproduced a late hardware callback. The corrected
admission refuses before asking for a ticket. Expiry during the closing
observation retains the existing ticket, slot and framebuffer pin. The
separate reopen window still begins at the release boundary. All 468 host
transfer cases, 247 Q35 cases, lifetime and publication suites, and the
freestanding frame check passed.

The upper-GGTT VM qualification exhausted host disk space while
copying the 128 MiB disposable workspace before compression. With
sparse copying, the exact `5ecc9926160a2a6e` Q35 rerun allocated 4 MiB
for the 128 MiB image. The guest saved its diagnostics, passed the
offline file and exFAT checks, and reset automatically. The archive
passed decompressed SHA-256 verification and all 48 workflow tests
passed. The Air6,1 branch modifies neighboring profile checks and
uses the same image output.

The firmware review also followed the Broadwell EG2 blit operation 1.
Its accelerated path programs temporary GGTT entries before the copy.
It cannot supply an untouched-translation checkpoint. The review used
the extracted code and left the running firmware and panel untouched.

The boot-time takeover follow-up starts at `df0f8bb61`. Main `fc8410da9`
and the independent Air6,1 branch `dfdfd2da4` were reviewed. Scope is the
native Broadwell PCI reopening boundary and its queue and display owner
checks. Reread all five held queues after the framebuffer and range census
and before the command write. Keep the original Pipe A pin and existing
clocks. A no-write takeover result still requires a maintained device and
firmware exclusion and fresh evidence of retired inherited accesses.

`97c6b5b6e` adds a final live queue sample bound to the same completed
reset and original read-only aliases. The Broadwell image built and all
52 host tests passed. Injecting a late pending request into each of the
five queues independently left PCI Command at `3` and kept the original
display and range pins. Three read-only Ubuntu samples found the PCH
global SMI enable set. The current hold covers the OS aliases and the
sampled queues. Device-side requester closure and L3 writeback are still
unproved, so Ubuntu stayed at 1% and no new USB run was armed.

The ordered native no-GGTT-write diagnostic starts at `d9e629cbb`.
Reviewed main `fc8410da9` and the independent Air6,1 branch `dfdfd2da4`.
Scope is the Air RC1e park sampler, USB receipt and workflow fixtures.
Require a quiet post-engine low packet before an L3 pulse can qualify.
Keep the original Pipe A backing pinned and report an open requester as
a completed negative diagnostic. The trial grants no writable range.

Physical release `e6b0bc1441ad1308` (`4419a847e`, session
`session-000661770514d747-00`) completed the ordered no-GGTT-write trial.
Pipe A and all 1,484 original backing pages stayed pinned through the
request and return. Slot 16385 still matched its original PTE across
PCI reopening. All eight polls through 8.779 ms showed GAM request and
response `0xff` and `0x7f`, WiDi `0x1f`, engine acknowledgement mask `0`
and L3 `0`. The first unmet condition was requester closure. Both park
controls were restored by 9.246 ms. The report recorded zero GGTT stores
and grants. The native hold and one-page bind remain unqualified.

The 53 source-bound flush and guard checks, 16 memory/VT-d/invalidation
checks and all four exact-image QEMU paths passed before boot. The Air
saved four files to USB and returned automatically to Ubuntu at 1%. The
return collector verified their hashes and offline exFAT integrity,
authenticated the truncated exit prefix by its overlap with the saved
checkpoint, and verified the recovery release and consumed GRUB one-shot.
The run closed as a diagnostic under the wider timing policy.

The one-page MMIO writer follow-up starts at `57fbb53ff`. Main
`8ae4d0f16` and the independent Air6,1 branch at `dfdfd2da4` were reviewed.
Scope is the Broadwell one-page writer and its scanout fixtures. Require
post-engine L3 writeback under the same requester hold as the newer
boot-page and reset paths. Keep the inherited framebuffer pinned. The
hardware bind still requires a native maintained requester hold.

`a8d8ae84f` applies the ordered L3 verifier to the one-page MMIO write
path. All 452 host transfer cases and 231 Q35 cases passed. A pulse
before the last engine acknowledgement leaves the original framebuffer
pinned and the original slot unchanged, with zero GGTT invalidations.
Disabling the ordering check makes the new regression case fail at its
write-refusal assertion. The Broadwell register reference confirms PCI
function reset preserves `MISC_CTRL0`, including the Air's lock on
disabled CPD traffic messaging. The native requester hold is still open.
Ubuntu stayed at 1% and no one-page reboot or new USB result was armed.

The native reset admission checkpoint starts at `f6c32d2d0`. Main
`e2a0b4a8a` and the separate Air6,1 work at `dfdfd2da4` were reviewed.
Scope is the Broadwell PCI reset gate and its joined eDP host and Q35
fixtures. Require the same post-engine L3 writeback edge before closing
PCI decode, with the original framebuffer pinned. A reset receipt can
underpin the driver-owned range only if the native provider also holds
firmware and display-proxy requests out across the reset.

`5baac393b` uses the ordered L3 verifier at PCI reset admission. It
requires a quiet low sample after all five engine acknowledgements and
a later L3 rising edge under the same hold. The 10 ms budget is unchanged.
The 24,663 eDP recovery cases and all 46 joined takeover cases passed on
the host. All 46 takeover cases also passed in Q35. The new early-pulse
case retains the original framebuffer pin and leaves PCI decode open,
with zero remapper drain, reset or GGTT stores and no range grant.
The existing loss-of-owner case still stops before AFCTL even after
remapper completion and alias retirement. The Air has yet to supply the
live firmware/display-proxy hold or post-engine L3 acknowledgement.
Ubuntu stayed at 1% and there was no armed one-page run or new USB result.

The driver-owned takeover checkpoint starts at `4287b4102`. Integration
main `e2a0b4a8a` and Air6,1 at `dfdfd2da4` were reviewed. The Air's native
EFI teardown still supplies no framebuffer-preserving range handoff.
Scope is the joined Broadwell display takeover and its host/Q35 fixture.
Require the writable path to check the exact post-reset loan and live
requester scope across panel recovery, scratch publication and rollback.
The original framebuffer stays pinned. Native testing depends on a real
reset and range provider with independent completion evidence.

`3e264ff62` makes the writable path verify the original GGTT word and live
scope on the same loan before and after panel recovery. It checks ownership
again after seeding scratch and after rollback. All 45 takeover cases passed
on the host and in Q35. The four new cases cover refusal before acquiring
scope, scope lost after panel recovery, proxy return after the scratch seed
and firmware return after rollback. Once a live scope has been observed,
failed validation keeps the loan and framebuffer pin for recovery. The Air
remains in Ubuntu at 1% volume. The native reset and range grant are still
pending, so the one-page hardware run has no armed boot.

The L3 writeback ordering checkpoint starts at `d940f65ec`. Integration
main `e2a0b4a8a` and the independent Air6,1 scope at `dfdfd2da4` were
reviewed. The shared Broadwell traffic verifier must see a closed,
quiet, fully acknowledged engine packet with L3 low before crediting a
fresh L3 writeback pulse. Qualify the one-page writer's refusal when
that ordering fails or the provider can no longer exclude firmware or
the display proxy. Keep the original framebuffer pin and existing
deadlines. A hardware write still depends on a native request provider.

`0de706110` rejects an L3 pulse observed before the last upstream
engine acknowledges. A fresh pulse after a qualifying low sample permits
the modeled bind and exact rollback. Losing the provider's firmware
check during forward invalidation or its display-proxy check during
rollback retains the ticket, both backings and the original Pipe A pin.
The 451 host transfer cases and 230 Q35 cases passed, along with the eDP,
blitter, command-mapping and 52 GT flush checks.

The last native report still shows open GAM and WiDi and no fresh L3
acknowledgement. The Broadwell documentation describes a global L3
invalidation, but the reviewed register definitions supply no CPU trigger
and completion pair for it. A live, maintained firmware and display-proxy
hold is also still missing. The physical one-page test remains gated.
Ubuntu is at 1% volume and GRUB has no one-shot selected.

The arbiter completion checkpoint starts at `382895eb8`. Main
`fdfbf169d` and the separate Air6,1 work at `dfdfd2da4` were reviewed.
Scope is the optional Broadwell flush sampler, its USB collector and
host/Q35 qualification. Read the GAM and GAMT done signals around the
last packet before reset and the first packet afterward. Bind these reads
to the original pinned scanout and current boot owner. Keep the deadlines
and write admission gates. The done signals cover their documented GT
queues and do not authorize an inherited or separate range.

An eight-sample Ubuntu/i915 comparison with forcewake held and the
internal panel active read `DONE_REG=0x07ffffff` and
`GAMT_DONE=0xffffffff` in seven packets. The final packet read
`0x0387f07f` and `0xe777ffff`. GAM request and reply stayed at
`0xff` and `0x7f`, and the L3 acknowledgement stayed zero. The new
report keeps both raw values and their clear documented bits. It leaves
firmware and display-proxy exclusion and L3 writeback unverified.

`d06084846` brackets the two reset-boundary packets using the existing
forcewake alias. The 52 flush, six auxiliary and 47 workflow checks
passed. Exact Q35 release `4cec1c480d167559` passed USB save and automatic
return with clean exFAT, missing workspace and both missing ACPI cases.
Q35 exercised the unsupported-device path. The Air stayed in Ubuntu at
1% volume. A writable bind still requires a live native range grant.

Physical release `bbf8071e043619b2` at `0e0c2b2a7` returned to Ubuntu
and saved `session-00066174f1592965-00` to USB. Main `e2a0b4a8a` was
reviewed and the frozen Air source was used for this comparison. Both
brackets read `DONE_REG=0x07ffffff` and `GAMT_DONE=0xffffffff`, identical
to the repeated Ubuntu result. The pre-reset bracket took 2.650 ms and
the post-reset bracket took 1.679 ms, within the 10 ms phase limit. The
video reference and prefetch counters were zero throughout. After PCI
reopened, GAM request/reply were `0x7fff`/`0x7f`, WiDi reply was `0x1f`,
and the engine and L3 acknowledgements were still zero.

The original Pipe A pin and all five parser stops verified. All 1,536
alternate PTEs matched at each of the three checks. The diagnostic made
zero PTE writes and issued no grant. Ubuntu automatically recovered the
1,770-byte exit-log prefix using the verified overlap, and offline exFAT
and allocation checks passed. The result establishes the reset-boundary
register readings with the original scanout pinned. L3 writeback and
continued exclusion of firmware and display-proxy traffic remain open.
Ubuntu returned at 1% volume and the one-shot entry was consumed.

The hardware parser-stop checkpoint starts at `2dbc9f705`. Integration
main `fdfbf169d` and Haswell PR 567 `dfdfd2da4` were reviewed. Scope is
the Air-only Broadwell full-GT bootstrap, its controlled register writer
and the matching USB receipt. Extend the existing blitter stop-before-reset
sequence to the other four command streamers. Require all inherited
streams to be disabled and idle before stopping, hold them until reset,
and preserve the original display pin and the alternate reservation. Parser
shutdown supplies no L3, memory completion or framebuffer grant.

`654dc4c4c` adds a live check for empty rings and execlists before the
four peer stop writes, then verifies the stop through preparation and
checks that reset clears it while the peers stay disabled and idle. The
USB receipt records each engine's observed state, including partial
progress on refusal. The host adapter rejects an enabled or busy peer,
a pending queue, a failed write readback, a stop lost before reset and
a stop that remains set afterward. All 51 flush, six auxiliary and 46
workflow checks passed. Exact release `d771fca7da796a4e` passed Q35 save and automatic
return with clean exFAT, missing workspace and both missing ACPI cases.
Q35 exercised the unsupported-device path.

Physical release `b728f57848f1b659` at `fa595a191` saved and returned to
Ubuntu in `session-00066173996d860f-00`. All five engines read `0x200`
before the stop, `0x300` after the write and immediately before reset,
then `0x200` again with their ring controls disabled. Pipe A kept its
original backing pinned and advanced a frame in the park observations.
All 1,536 alternate translations matched on each of the three checks.
The four powered samples reported zero outstanding video reference and
prefetch counts, but GAM still advertised open traffic. After PCI reopened,
the WiDi reply was `0x1f` and fresh engine and L3 acknowledgements were zero.
The trial issued no GPU PTE stores and granted no write authority.

The USB passed offline exFAT and allocation checks. The 96 KiB exit
snapshot omitted the first 1,416 bytes, including the loader line. An
explicit replay recovered that prefix from the matching early snapshots and
passed the original strict checks. The original files and replay hashes
remain in the run record. Future flush captures apply the same recovery
only when the snapshot offsets, line boundary and overlap agree. Ubuntu
returned automatically at 1% volume.

The live alternate-translation checkpoint starts at `dd5c6caf7`.
Integration main `fdfbf169d` and Haswell PR 567 `dfdfd2da4` were reviewed.
Scope is the Broadwell boot owner, guarded GGTT read path and USB
collector. Verify the complete alternate translation vector before
PCI inhibit, after GT reset and remapper maintenance, and after PCI
reopen, all under the same owner and inherited display pin. Preserve
the existing clocks and report this hardware observation with zero
write grants. The device-side completion and exclusion requirements
still apply before a writable test.

`75a15154f` verifies the expected backing for all 1,536 entries using four
read-only BAR aliases at each boundary. The version 2 USB receipt records
the number checked, alias retirement and elapsed time. Each pass keeps the
existing 10 ms limit. A modeled last-entry difference in any pass stops the
sequence and retains the owner. A failed read-alias retirement also
retains the owner. The previous owner receipt remains replayable.

The 50 flush, eight primary and six auxiliary tests passed. Exact Q35
release `643632a30e169c12` saved and reset with clean exFAT, and passed the
missing workspace and both missing ACPI variants. Q35 exercised the safe
unsupported-device path. The Air's most recent USB capture still reports
open GPU requesters and zero fresh engine and L3 acknowledgements. The new
checks do not establish drain or a writable grant. Ubuntu stayed at 1%
volume and no new hardware run was armed.

The early-boot owner checkpoint starts at `099817de8`. Integration main
`fdfbf169d` and Haswell PR 567 at `dfdfd2da4` were reviewed. Scope is the
Broadwell requester-hold lifetime and its VMM protection for the existing
6 MiB alternate at slot 12352. Join the alternate's software reservation
and CPU-side backing, aperture and GGTT protection to the original
framebuffer pin before PCI bus mastering is inhibited. Verify the same
owner before requester return and exercise lifetime failures locally.
Hardware activation still requires an independent completion witness.

`204b83aeb` reserves all 1,536 candidate slots and places their physical
backing, CPU aperture and four GGTT table pages under the same live VMM
guard as the original framebuffer and fetch tail. The boot owner returns
the reservation after requester restoration and guard retirement. A
candidate alias refuses before the first PCI command write. Losing the
guard on reopen retains the reservation. The isolated recipe reports
the lifetime to the USB collector with zero hardware grants.

The 50 flush tests, five VMM guard tests and 46 workflow tests passed.
The exact disposable release `19ace365d5140407` from `438ca2b8a` passed
Q35 save and return with clean exFAT, as well as the missing workspace
and both missing ACPI cases. The Air still needs device-side retirement
and a live writable grant. Ubuntu remains at 1% volume and the previous
USB capture is still current.

Physical release `611f57c3cf89ae16` at `b9238469` completed the idle
configuration comparison in session `session-0006610d19691536-00`.
The four GT timer registers matched the three Ubuntu/i915 reference samples
both before and after reset. Wake-rate limit was 0x280000, evaluation interval
125000, idle hysteresis 25 and sleep 0.

| MAX_IDLE register | Ubuntu/i915 | SrvrOS before reset | SrvrOS after reset |
| --- | ---: | ---: | ---: |
| RCS, VCS0, VECS and BCS (each) | 10 | 10 | 64 |
| VCS1 | 10 | 64 | 64 |

The before- and after-reset register reads took 19 and 26 µs. Across the
eight panel observations, forcewake ACK was clear, the programmed and live
surfaces matched EFI, and RC6 residency stayed at 1,553,895 ticks. The last
idle interval after display-audio release was 102.735 ms. All seven original
command-slot translations matched, all 19 EFI-reserved pages verified and
the offline exFAT allocation check found zero errors.

Release `0de8f1147c7d3102` at `1a0b2213` completed the MAX_IDLE trial
in session `session-0006610fd7bb5311-00`. All five engines started at 64
after reset, read back 10 immediately and again after the measurement, and
read back 64 after restoration. With display audio held and forcewake
released, RC6 residency advanced by 19,876 ticks over the 22.716 ms window
and by 84,585 ticks over the full 105.436 ms window. After restoration
and display-audio release, it advanced by zero ticks over 102.735 ms.
All nine samples showed clear forcewake ACK and the original enabled
primary plane, programmed surface and live surface. Ubuntu collected the
matching report and the offline exFAT allocation check found zero errors.

Release `5f166567f6a39e43` at `85aeb4ba` saved the software park trial
in `session-0006611073f4eda2-00`. The open-state guard read
`GO_GAM_REQ=0x7fff`, `MSG_GO_GAM=0x7f` and `RSTFCTLMSG=0`. The
reset-reason bits appeared across the first GT reset pulse. They remained
set at park admission, while GAM still permitted all six clients. The driver
refused the request before writing either park register. All five MAX_IDLE
values returned to 64, the temporary alias retired and the guest returned its
display and forcewake leases. Ubuntu verified the session and offline USB
integrity. This run closed as rejected. Device-wide traffic blocking and
fresh engine/L3 acknowledgements remain unverified.

The Air7,2 pre-reset park trial runs after the first traffic sample, while the
display and GT leases are held and PCI bus mastering is inhibited. It restores
the original park policy and verifies open traffic before the blitter stop,
five-engine preparation and first GT reset. Each powered sample checks the
enabled primary plane and its programmed and live surface on both sides of
the traffic reads. The version 2 receipt records the park return and the start
of preparation on the same guest clock. A completed observation can report
that traffic stayed open. Only new acknowledgements from all five engines, a
fresh L3 pulse with WiDi closed, and two subsequent held samples establish a
powered block during this interval.

Release `5c3e73bb4e1a2aed` at `6548205e` completed this diagnostic in
`session-00066110f8945ca4-00`. Both park writes read back as requested.
All eight polls over 155 µs saw `GO_GAM_REQ=0x00ff` and `MSG_GO_GAM=0x7f`.
All five engine acknowledgements stayed clear, WiDi continued to permit
traffic and the L3 flush acknowledgement stayed low. All 20 plane checks
matched the original enabled scanout. The driver restored both policy
registers and retired the temporary alias at 6,029,553 µs. Preparation
started at 6,029,554 µs and the subsequent reset sequence completed.
Ubuntu verified the matching logs and clean exFAT return. Device-wide
traffic exclusion and tear-free scanout remain pending. The eight polls
occupied only 155 µs of the existing 10 ms budget with forcewake held.

Release `0ae4269ba6159861` at `7f276f8c` completed the spaced pre-reset
park trial in `session-000661117c203eb8-00`. The eight polls started at
0, 1,251, 2,501, 3,750, 5,001, 6,251, 7,502 and 8,751 µs. The last
read finished at 8,764 µs within the 10 ms window. Every poll saw
`GO_GAM_REQ=0x00ff`, `MSG_GO_GAM=0x7f` and WiDi open. None of the
five engines acknowledged and the L3 flush acknowledgement stayed low.
All 20 display checks matched the enabled Pipe A plane and original
programmed and live surface. Both park registers were restored and the
temporary alias retired before engine preparation. Ubuntu replayed
the saved session and the offline exFAT check found zero errors.

Forcewake was held throughout park polling. In the separate post-reset
MAX_IDLE=10 measurement with forcewake released, RC6 residency advanced
by 84,605 ticks over 105,435 µs. A follow-up can use a bounded forcewake
release during the pre-reset park and measure residency across it. That
measurement alone cannot establish a device-wide traffic block.

The Air diagnostic pauses the original forcewake request with the
display and HDA leases pinned and PCI bus mastering inhibited. It samples
the always-on RC6 counter with request and ACK clear at the start and
again at 5 ms. It then reacquires the same request before checking
powered engine and L3 status at 7.5 and 8.75 ms. The park receipt binds
both samples and reacquisition to the existing 10 ms interval.

Release `b273f44d500cb3f3` at `fce8e91c` saved two incomplete sessions,
`session-000661126088712d-00` and `session-000661371c93d279-00`.
Both retained the same failure. The software park writes read back, and
the driver issued the masked forcewake release. The last recorded
request and ACK were clear, but release verification timed out before
either RC6 sample. Neither run attempted reacquisition, policy restoration,
engine preparation or a GT reset. The initial enabled Pipe A plane and
original live surface matched. The saved records end before a final
display or ownership return.

Ubuntu verified both saved checkpoints, launch recipes and log hashes.
The offline exFAT check found zero errors. The run closed as rejected after
reviewing both sessions. The release path needs separate timestamps for the
store, the first clear ACK and the closing guard to determine where the
10 ms budget was spent.

Release `77a21050a4a1632c` at `6b456a1b` saved the measured failure in
`session-000661378d68ce57-00/exit.log`. Relative to the start of the
10 ms window, the driver entered the release write at 4.080 ms and
issued it at 5.441 ms. The first verified clear request and ACK came
at 10.885 ms, and the closing guard finished at 12.245 ms. The measured
interval includes the guarded reads required to observe the ACK.
The deadline expired before RC6 sampling or engine preparation.
Ubuntu collected the report and verified exFAT integrity.

The Air park profile now saves the launch options, forcewake timings,
RC6 samples and result to `park-timing.log` in the USB session directory.
It verifies and flushes this file before writing `exit.log`. A stall
inside the probe leaves the earlier `session-a.log` checkpoint available.

Physical release `04f8f381c448b72c` at `9b997ecd` verified the compact
report in `session-0006613942583cf0-00`. Ubuntu read back all 1,199 bytes
from exFAT, matched them byte for byte against the selected exit log rows,
and verified the raw hashes, preflight checkpoint and offline USB integrity.
The compact report captured `completed=NO`. The release store occurred at
5.447 ms, the first verified clear request and ACK at 10.904 ms, and the
closing guard finished at 12.265 ms. Times are measured from the start of
the 10 ms park window. The repeat missed the deadline during ACK sampling
and ended before RC6 sampling, engine preparation or GT reset. The run is
closed as an incomplete GPU trial with verified physical log persistence.

The Air park probe groups the two always-on forcewake reads under one fresh
adapter admission. The separate closing guard, original panel, HDA lease,
PCI checks and 10 ms deadline remain in force. Physical release
`20f421f22c817cf1` at `8ae06d45` passed exact-image VM and host qualification.
Native session `session-00066139bd55b6e9-00` issued the release store at
5.444 ms, verified the clear request and ACK at 6.804 ms, and passed the
closing guard at 8.165 ms. The paired reads moved both verification points
4.100 ms earlier than the preceding physical run.

The remaining 1.835 ms did not yield a complete RC6 sample. The report does
not identify which check stopped the first sample. Forcewake reacquired at
24.509 ms and both park registers were restored, with the temporary alias
retired. The later diagnostic reset completed two writes, but park evidence
contained no fresh engine or L3 acknowledgements. Ubuntu matched the
1,217-byte USB `park-timing.log` to the exit log and verified the raw hashes,
checkpoint and exFAT integrity. The run is closed as an incomplete GPU trial.

Release `16baf15f52d96abe` at `af822833` kept the park and powered poll deadlines
and the original display/HDA/PCI checks. Native session
`session-0006613a3f1825c6-00` verified release ACK at 5.445 ms and finished the
independent closing guard at 6.805 ms. The first RC6 sample finished at
9.529 ms. Its register reads took 1 µs between two 1.361 ms guards. The next
entry guard finished at 10.893 ms, so the second RC6 register read was skipped.
The full park result remains incomplete, with no fresh engine or L3
acknowledgement in this interval.

Forcewake reacquisition verified its ACK and thread C0 at 14.992 ms and
finished its closing guard at 16.350 ms. The preceding run finished at
24.509 ms. All times are relative to the same point in each park window.
The driver restored both park registers and retired the temporary alias.
Ubuntu verified all 1,602 bytes of USB `park-timing.log` against the exit log,
replayed the native checkpoint and passed the offline exFAT checks. The run
is closed as an incomplete GPU trial.

Release `adac45682bb62e5f` at `84d038a6` verified the reduced guard overhead
in native session `session-0006613ab13c9770-00`. The full inherited GGTT and
fence census runs at park entry and at the independent release and
reacquisition checks. Inside the interval, each operation still rechecks the
live GPU and HDA endpoints, CPU exclusion, aliases, firmware registers, SMI
count and original panel. The window starts after the two park policy stores
and ends at 10 ms.

| Check | Time from park window start |
| --- | ---: |
| Forcewake release ACK clear | 1.500 ms |
| First RC6 sample completed | 2.949 ms |
| Second RC6 sample completed | 5.072 ms |
| Reacquisition ACK and thread C0 | 5.177 ms |
| Reacquisition closing guard completed | 6.540 ms |
| Park policy restored and temporary alias retired | 9.249 ms |

The timed interval recorded 13 live admissions and zero fallbacks. The two
RC6 reads returned the same residency count of 1,570,942 ticks. Neither
powered poll observed a device-wide traffic block, and the fresh engine mask
and L3 acknowledgement remained zero. The original display was preserved and
the later diagnostic reset completed both writes. This closes the timing
diagnostic. Native GPU ownership, submission and tear-free scanout remain open.
The larger diagnostic still used the practical timing profile. The earlier
system-wide timing targets remain unqualified.
The Air returned to Ubuntu, which matched the 1,805-byte USB `park-timing.log`
against the full exit log and verified the checkpoint, raw hashes and offline
exFAT integrity. All 19 source-bound host checks and four exact-image QEMU
cases passed before the physical trial.

Release `ca0caeabad167f12` at `98c44e49` completed the VCS1-only MAX_IDLE
diagnostic in `session-0006613b397dc42a-00`. The other four engines already
read 10 before reset. VCS1 read 64 at admission, read 10 after programming
and again before restoration, and read 64 after restoration. Restoration
finished at 9.322 ms, before the temporary alias retired at 9.427 ms and
engine preparation started at 9.428 ms. The original panel and HDA
exclusions remained in force. Shared baseline `c523e036` was inspected.
[Broadwell i915 RC6 initialization](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/i915/gt/intel_rc6.c#L216-L234)

Both cold samples reported core status `0x10800303`. The RC6 counter
advanced by 1,676 ticks, from 1,543,470 to 1,545,146. The samples completed
at 2.929 and 5.072 ms, forcewake ACK and thread C0 verified at 5.210 ms,
and the closing guard finished at 6.573 ms. All timings use the unchanged
10 ms window origin. The powered polls at 7.502 and 8.751 ms still saw
GAM request and response at `0xff/0x7f`, WiDi open at `0x1f`, and zero
fresh engine and L3 acknowledgements. The diagnostic recorded RC6 entry
and safe restoration. A sustained device-side traffic block and native
GPU ownership remain unverified.

The Air returned to Ubuntu at 1% volume. Ubuntu matched the 1,897-byte
USB `park-timing.log` to the full exit log and verified the checkpoint,
raw hashes, and offline exFAT integrity. All 19 source-bound host checks
and four exact-image QEMU cases passed before this run. The result is
closed as a diagnostic, with tear-free scanout still pending.

Release `cd860d3427dd926a` at `a3bc6c09` completed the early forcewake
observation in `session-0006613bc5fb0e56-00`. The 13-DWORD packet ran from
34 to 85 µs after verified ACK/C0 and preceded the independent full closing
census. The packet and both scheduled polls saw GAM request/response
`0xff/0x7f`, WiDi open at `0x1f`, and clear engine and L3 flush
acknowledgements. VECS idle status varied between the early and scheduled
samples while its GO indication stayed open. The early packet establishes
the sampled state from 34 µs after ACK/C0. The RC6 interval and the wake
transition before that point remain outside this packet's coverage.

RC6 residency advanced by 1,678 ticks. Both cold samples completed at
2.936 and 5.072 ms, ACK/C0 at 5.210 ms, and the closing guard at 6.655 ms.
The scheduled polls began at 7.500 and 8.751 ms. VCS1 returned to 64 at
9.322 ms and the temporary alias retired by 9.424 ms before engine
preparation. These times use the unchanged 10 ms window origin. The
original panel was preserved. The Air returned to Ubuntu at 1% volume.
Ubuntu matched all 2,031 bytes of the USB timing report to the exit log
and verified the checkpoint, raw hashes, and offline exFAT integrity.
All 19 source-bound host checks and four exact-image QEMU cases passed.
The run is closed as a diagnostic. A sustained traffic block, GPU
ownership and tear-free scanout remain open. Shared baseline `93e10a44`
was inspected for this run.

PR 301 release `9850d46d65e6dad9` (source `9b6d31c8`, session
`session-0006613c9cbc8051-00`) saved its full exit log and 2,030-byte park
timing report to USB. Ubuntu verified the checkpoint, raw hashes and offline
exFAT integrity. The original Pipe A surface was sampled before PCI reopen
at frame 880, with a 6,144-byte stride and both surface registers at zero.
Both GT resets completed and PCI command readback was `7,3,3,7`. The loan
stopped at stage 3, after reopening and before the second engine queue
sample completed. The final Pipe A sample and writer return were absent.
There were zero display register stores and zero GPU page-table writes.
The run is closed as incomplete. Shared baseline `37de62ed` was inspected.

The second queue census revalidates the inherited scanout through a
temporary Pipe A mapping. The VMM rejects that second alias while the writer
pin is held. The host fixture reproduces the same stage-3 stop when it
enforces the native VMM rule. The corrected sequence samples and returns
the writer immediately after the PCI readback, then runs the unchanged
queue and scanout checks under the remaining owners. The writer deadline
and the VMM exclusivity rule are unchanged.

Physical retry `1407ff34e228d690` (source `5f45432b`, session
`session-0006613d404ab7c3-00`) completed the Pipe A lease and both
five-engine queue checks. PCI command readback was `7,3,3,7`. The Pipe A
samples were 1.334 ms apart on frame 911, with the same stride and programmed
and live surfaces. The alias returned to read-only 2.200 ms after the first
sample. The parent reset and retirement both completed, with zero display
register stores and zero GPU page-table writes.

The Air returned automatically to Ubuntu at 1% volume. The collector verified
the checkpoint, all four raw file hashes, the 2,031-byte timing report, and the
offline exFAT allocation with zero errors. Fifteen source-bound workflow
checks, four supplemental checks and four exact-image QEMU cases passed
before boot. The native park sample again showed RC6 residency and no fresh
engine or L3 acknowledgements. This run closes the Pipe A CPU register lease
diagnostic. Sustained traffic blocking, GPU ownership and tear-free scanout
remain open. Shared baseline `54632d47` was inspected for this run.

Physical release `25ba8230eafc61f4` (source `c9d74941`, session
`session-0006614506b36a3d-00`) acquired and returned the VMM guard across
reset and PCI reopening. It protected 1,356 inherited image pages and the
128-entry fetch tail at `0x8c001000–0x8c5cd000` (end exclusive), plus the
candidate backing and seven firmware command pages. Both engine queue
checks matched. PCI command readback was `7,3,3,7`, the Pipe A mapping
returned to read-only 2.181 ms after its first sample, and the original
framebuffer stayed programmed. The run recorded zero display register
stores and zero GPU page-table writes.

The full guarded reset sequence took 227.216 ms under the wider diagnostic
policy. The Air returned automatically to Ubuntu at 1% volume. The four raw
file hashes, 2,031-byte timing report, and offline exFAT allocation verified.
All 15 source-bound checks and four exact-image QEMU cases passed before
boot. This closes the inherited CPU backing guard diagnostic. The
device-side traffic block and fresh engine and L3 acknowledgements remain
unverified, so the first native translation store is still gated.

Physical RC1e release `0b8aeb4fce7c1c8d` (source `6ec3a815`, session
`session-00066145876393dc-00`) read back the software target `0x20000` with
forcewake held before GT reset. Across eight polls, ending 8.751 ms into
the 10 ms window, GAM request and response stayed at `0xff` and `0x7f`,
WiDi stayed open at `0x1f`, and the L3 acknowledgement stayed at zero.
The fresh engine acknowledgement mask was zero. Native `MISC_CTRL0` was
`0xc5280000` before the request and after rollback. The firmware lock was
set and the CPD GO-message enable bit was clear. The run restored both RC
control words and confirmed the original open state 9.257 ms after the poll
origin.

Pipe A kept the inherited framebuffer across reset and PCI reopening.
The backing guard covered 1,484 inherited pages and seven firmware command
pages. PCI command readback was `7,3,3,7`, both engine queue checks matched,
and the Pipe A mapping returned to read-only in 2.136 ms. The run recorded
zero display register stores and zero GPU page-table writes. All 15
source-bound checks and four exact-image QEMU cases passed before boot.
The Air returned automatically to Ubuntu at 1% volume. The collector
verified the USB checkpoint, all four file hashes, the 1,266-byte park
timing report and offline exFAT integrity. The run is closed as a diagnostic.
Device-wide traffic stayed open, so the first native translation store
remains gated. Shared baseline `0d764d9f` was inspected.

The shared Broadwell verifier now requires L3 to read low after GAM and WiDi
close and to pulse on a later guarded read under the same block. It brackets
the L3 register with WiDi GO reads for the mapping, submission and PCI-reset
paths. The Air park recipe uses the same verifier and keeps its existing wire
format and deadlines. This scope covers the traffic verifier and its modeled
consumers. The inherited-slot loan still needs a documented way to hold the
request while observing the acknowledgements. The locked CPD policy survives
PCI function reset, and the WiDi-only soft-reset request clears on completion.
Main `d29abcf1` was inspected and contains separate Air6,1 SSD work.

The diagnostic image built and all five local suites passed. Q35 passed 44
one-page and 33 blitter cases. Removing either the closed-low requirement or
the WiDi read immediately after L3 reproduced the corresponding regression.
The saved RC1e hardware receipt still replays with zero fresh acknowledgements.

The architecture review traced i915's startup reset, firmware framebuffer
adoption, GGTT binding and per-mapping retirement. Ubuntu's current boot on
this Air logged `simpledrm` followed by i915 (`8086:1626`) with eDP enabled at
1440 × 900. For native presentation, the next SrvrOS milestone is a boot-scoped
owner that pins the live framebuffer and qualifies a separate one-page bind
and rollback. The first display path will use CPU-rendered scanout buffers.
The seven command mappings and inherited-slot experiments remain separate
work. The review used branch `86004738` and inspected main `5cb57eab`.
[Boot ownership decision](../intel-tearfree-roadmap.md#boot-ownership-decision)

The one-page milestone covers a boot-scoped range owner, the Broadwell GGTT
bind and rollback transaction, and host/Q35 fault coverage. It uses the
original display exclusion, range allocator and publication lifetime. The
native producer must demonstrate range-specific exclusion for firmware,
engines, DMA and display readers before a write-capable Air image is armed.
The scope starts at `eb038ff0` with main `5cb57eab` reviewed.

The boot-owned one-page transaction now runs against modeled registers in
the host suite and Q35. It binds the source to the same driver, CPU root and
reset epoch throughout the trial and locks the exact interval. The fixture
uses slot 12292, outside the boot fence and the inherited-slot trial at 12291.
It checks the original, private and restored contents through the aperture.
A stale translation or a lost alias after the rollback store retains the
range, backing and display pin. The test covers 17 new cases. Across the full
suites, 282 host cases and 61 Q35 cases passed.

The Air adapter still needs to supply the source. Its integration point is
the sealed five-engine queue boundary after GT reset and remapper maintenance,
before PCI bus mastering reopens. That boundary already supplies engine and
CPU-writer exclusion. It has no established way to exclude firmware and the
display proxy for the exact page throughout the operation or to attest that
earlier device access to that page has retired. Native PTE and aperture access
must also remain pinned as the page is bound and restored. No hardware image
was armed for the modeled result.

The current work starts from `290d84ed` with main `94a65bc9` reviewed. It
covers the native handoff at the five-engine queue boundary before PCI bus
mastering reopens, using the existing GT reset, remapper, VMM and display
guards. The next qualification must distinguish exact-page retirement and
maintained firmware/proxy exclusion from read-only observations. The
original active surface stays pinned throughout.

The GT flush diagnostic now takes an exact-page preflight at this boundary.
With the engine and WiDi programming pages guarded, it records two samples
of the WIN clock request and reply, WiDi `GO`, and the original Pipe A
surface. Between them it captures both WiDi translation-valid vectors,
`WTCR` on each side, and the unchanged slot 12292 entry. It checks the boot
CPU's SMI count on both sides of the sample and retires all four temporary
register aliases before continuing. A changed PTE, display, SMI count or
unsafe alias stops the diagnostic before PCI bus mastering reopens. The
collector always reports `authority=none` for this checkpoint.

Gated WIN clocks and empty translation vectors can coexist with `GO=1`.
Intel requires the WiDi pipeline to be drained before software initiates its
TLB invalidation. The remapper and System Agent invalidations do not provide
that engine/proxy drain or an exclusion held through a store and rollback.
The native build contains no one-page writer. [Broadwell register reference,
pp. 234–237, 815–816, 1607, 1620 and 1823](https://cdrdv2.intel.com/v1/dl/getcontent/690789)

Review release `f7f826b7bb1f815f` passed four exact-image QEMU boots using
this unit's Ubuntu shim and GRUB. The normal case saved diagnostics,
verified the exFAT files and reset. Missing workspace, missing ACPI protocol,
and missing ACPI vector refused the trial. The review image was staged
locally. Ubuntu and installed recovery `9aa8dbf6fbda8252` were left in place
with an empty GRUB one-shot entry.

Physical release `48e671599eb9867e` (source `fd722b07`, session
`session-000661470813bda0-00`) completed the pre-reopen checkpoint in
910 µs. All 19 reads and four alias retirements verified. PCI command read
back `7,3,3,7` across the full trial, and all five engine queues matched on
both sides of reopening. Slot 12292 stayed at `0x8f005001`. Pipe A stayed
on the original programmed and live surface, with the frame counter
advancing from `0x38f` at the checkpoint to `0x390` before reopening. The
boot CPU's SMI count remained 12. The run issued zero GGTT entry writes.

Both WiDi translation-valid vectors and both `WTCR` reads were zero. The
WIN clock-gate request and its acknowledgement were set on both sides of
the sample, even as the raw clock words changed from `0x30` to `0x7f`.
WiDi `GO` remained open (`0x1f`) and GAM returned `0x7f`, with both GAM
request samples at `0x7fff`. The GPU engines and L3 had zero fresh flush
acknowledgements. The completed VT-d drain and System Agent invalidation
therefore leave the on-chip drain and continuing exclusion unverified.
The display WD fuse and disabled wireless audio route still cover their
respective CPU-programmed producers under the same HDA and VMM guards.

The Air returned automatically to Ubuntu at 1% volume. Collection verified
one new session, all four raw file hashes, clean offline exFAT and recovery
`9aa8dbf6fbda8252`. This closes the read-only checkpoint as a diagnostic.
The occupied slot stays outside the writable allocator until its native
owner can prove the [drain and rollback lifetime](../intel-tearfree-roadmap.md#native-rollback-admission-after-the-air-checkpoint).
Main `dc4a48d3` was reviewed for this trial.

The follow-up starts at `baff806d` with main `dc4a48d3` reviewed. It adds
an owner qualification without a GGTT store before PCI bus mastering
reopens. The diagnostic will exercise acquisition, fresh drain witnesses,
original-slot and Pipe A preservation, and release through the existing
Broadwell traffic verifier. Local models include the Air's captured
pre-reopen state. A physical run requires a documented request provider.

The recorded GAM trace sampled `0xff` before reset and `0x7fff` after
the first reset pulse. Across 844 reads after the second pulse, from
3,034,147 through 3,172,683 µs of boot time, it still read `0x7fff`.
The client request bits stayed open in those samples, and no clear
reset-reason state was observed at the pre-reopen boundary. The
no-store fixture replays the final native request, GAM reply and WiDi
reply and refuses before issuing a request.

The same fixture exercises a provider with a fresh drain, separate
existing 10 ms acquisition and reopening budgets, identical slot and
Pipe A readbacks, and a clean return. Uncertain request or reply keeps
the interval and display exclusion pinned. All 299 host cases and 78
QEMU cases passed, including 17 new cases. The Air stays in Ubuntu at
1% volume while the native request provider is pending.

The native provider follow-up starts at `d588f83a` with main `dc4a48d3`
reviewed. It checks the real GPM policy under the original pre-reopen
owner and keeps that evidence bound to the PTE, Pipe A and WiDi sample.
The first no-store request needs a documented request source and a
clear opening state before it can run on this Air.

The pre-reopen receipt now brackets the PTE, WiDi and Pipe A reads with
two reads of `MISC_CTRL0` through the original guarded wake mapping.
A changed or unreadable value stops before PCI bus mastering reopens.
The collector reports whether firmware locked CPD GO messaging off,
and continues to replay version 1 receipts with their original scope.
The existing physical RC1e packet read `0xc5280000` before and after the
request. The same boot's post-reset trace recorded `0x7fff` for every
sample after the second reset. The published Broadwell interface assigns
GO requests to GPM and reports the engine and L3 responses separately.
The Air firmware leaves the documented CPD messaging path locked off.
The native diagnostic image built, all 44 host tests passed, and the
saved Air version 1 report replayed with identical decoded evidence.
The no-store hardware trial still requires a native source of a sustained
request. Ubuntu and the existing recovery remain installed.
[Broadwell register reference, pp. 587–592, 606–607 and 859](https://cdrdv2-public.intel.com/690789/intel-gfx-prm-osrc-bdw-vol-02c-commandreference-registers.pdf)

The provider review at `a1d7de5b` checked main `dc4a48d3`, the Broadwell
graphics initialization in coreboot and U-Boot, and the published PCODE
mailbox commands. It found no maintained GO request available to the OS
with the observed firmware lock. The [rollback plan](../intel-tearfree-roadmap.md#native-rollback-admission-after-the-air-checkpoint)
records what could unblock the occupied-slot test and the acceptance
requirements for a driver-owned interval. No new hardware run was armed.

The driver-owned range work starts at `e83f19e0` with main `dc4a48d3`
reviewed. It covers the Broadwell boot page transaction, its range claim
and retirement, and the shared host and Q35 fixture. The Air6,1 Haswell
observer in PR 567 is independent. Qualify a one-page bind and rollback
with the original plane pinned and keep the occupied-slot protocol intact.
Physical staging depends on a same-boot source of authority for the range.

The driver range now lends one page from its own pinned scratch mapping and
refuses copied, foreign, overlapping or firmware-owned claims. It keeps the
parent range and the original Pipe A surface pinned through both translation
invalidations. All 312 host transfer cases and 91 Q35 cases passed, including
13 new range cases. The Air's earlier aperture census found all 53,760
eligible entries populated. The EFI handoff supplies zero range grants, so
no native test was installed or armed. Ubuntu is running at 1% volume.
[Driver range qualification](../intel-tearfree-roadmap.md#driver-owned-range-qualification)

The follow-up starts at `502394bc` with main `dc4a48d3` reviewed. It
covers first scratch publication in the Broadwell boot page transaction,
range retention in the shared allocator, and the host and Q35 fixture.
The checkpoint is an explicitly granted vacant page, its first scratch
mapping, and a private bind and rollback while the original plane stays
live. The Air6,1 work in PR 567 is independent.

The scratch transaction passed all 8 new host and Q35 cases. They cover
first publication followed by bind and rollback, missing ownership, an
occupied PTE, stale translation, uncertain write, and changes to the
original plane or closing PTE. The complete runs passed 320 host transfer
cases and 99 Q35 cases. The saved Air EFI record still has `grants=0`, and
the native aperture census supplies no vacant, granted entry. No physical
trial was installed or scheduled. [Scratch publication and native prerequisite](../intel-tearfree-roadmap.md#driver-owned-range-qualification)

The full display takeover starts from `3e241194` with main `dc4a48d3`
reviewed. The user approved a brief boot blank. This block joins the
Broadwell eDP shutdown and recovery, the existing reset completion gate,
and the first driver-owned GGTT mapping under one display lease. Work is
limited to the recovery and page diagnostic cores and their host and Q35
fixtures. The Haswell observer in PR 567 remains independent.

The joined takeover passed 11 host and Q35 cases and the existing eDP
recovery and baseline suites. The positive case exercises shutdown, the
actual reset/drain cores against modeled hardware, fixed-mode recovery
with both CRCs, and the scratch/private/rollback sequence. It restores the
original display after a clean reset refusal. Replay of the Air's open
traffic prevents reset, and an absent or stale post-reset grant prevents
all GGTT stores. The native diagnostic image still builds for the existing
eDP profiles. The native takeover needs a real GPM request and a range
grant from the post-reset owner. The Air stayed in Ubuntu at 1% volume.
[Full takeover sequence](../intel-bdw-edp-recovery.md#full-takeover-with-a-boot-blank)

The native-hold follow-up starts at `9edfbe67` with main `dc4a48d3`
reviewed. This work checks the all-bank L3 flush policy in the Broadwell
PCI reset lifetime, including selector retirement and the existing hold
deadline. It covers the reset core and the joined eDP host/Q35 fixtures.
The Air6,1 Haswell scope in PR 567 is independent.

The reset core now verifies all eight L3 banks before requesting the
traffic hold and again before closing PCI decode. It records the fresh
five-engine mask, L3 pulse, policy checks and selector retirement. The
existing 10 ms deadline covers both sweeps. The host suite checks each
bank in both phases and injects loss of slice power and uncertain,
unposted or late selector writes. All 14 joined Q35 cases passed. The
native Air receipt `ee4cf3b2ed98c61a` establishes the earlier bank steering
and open-state policy only. The Air still needs a real maintained GPM
request and post-reset address range before a takeover can run. No
hardware test was armed. [Reset admission](../intel-bdw-edp-recovery.md#joined-pci-reset-and-panel-recovery-fixture)

The panel-recovery checkpoint starts from `5857dc46` with main
`dc4a48d3` reviewed. It extends the existing Broadwell PCI decode hold
and collector to sample slot 12292 and its neighbors before blanking,
with memory decode reopened and bus mastering off, and after native
panel recovery. Release `51b86bfdd5df5da0` (source `26e3f621`)
completed this isolated test on the Air. The panel recovered with both
original CRCs and all three occupied GGTT entries matched during the cycle.
USB integrity and automatic Ubuntu return passed. The real GPM traffic
hold and a driver-owned range after reset remain open. The independent
Haswell scope in PR 567 is unaffected.
[Native panel result](../intel-bdw-edp-recovery.md#protected-translation-evidence-across-panel-recovery)

The next takeover checkpoint starts at `555a8de5`; main `24feebdd`
and the independent Haswell PR 567 were reviewed. This block binds the
post-reset range to the completed remapper drain and restored PCI BARs,
and reserves the exact page through native-style panel recovery in the
Broadwell host and Q35 fixtures. All 16 joined cases passed, including a
competing loan and parent release during recovery, a mismatched PCI BAR,
and a failed panel CRC that retains the reservation with zero PTE stores.
Native reset and mapping require the on-device traffic provider and range
grant. Ubuntu stayed at 1% volume. [Range handoff](../intel-bdw-edp-recovery.md#joined-pci-reset-and-panel-recovery-fixture)

The traffic-owner follow-up starts at `b17d5441` with main `24feebdd`
reviewed. It covers the Broadwell PCI reset core and its host and Q35
fixtures. The same registered remapper source, result and callbacks must
remain in place from the initial traffic request through PCI reopen.
The Haswell work in PR 567 has a separate hardware lifetime.
All 20 joined cases passed on the host and in Q35. The new cases reject
a replaced I/O callback, a changed source sequence, lost drain completion,
and a changed result root. None reaches the reset store or a range grant.
A replay of the saved Air RC1e run found zero fresh engine and L3
acknowledgements in eight powered samples. The pre-reopen EFI record still
has zero range grants. Ubuntu remained at 1% volume with no trial armed.
[Traffic and remapper owner lifetime](../intel-bdw-edp-recovery.md#display-owner-block-lifetime)

The private-backing checkpoint starts at `99dbb8e2` with main `24feebdd`
and Haswell PR 567 at `1b582efe` reviewed. It applies the Air's existing
graphics DMAR reservation to the post-reset Broadwell range offer. The
current Ubuntu DMAR read matches the exact native profile hash. Its IGD
reservation covers the three physical pages sampled in slots 12291–12293
by release `51b86bfdd5df5da0`. All 22 host and Q35 takeover cases passed.
Both reserved-backing offers restored the modeled panel with zero PTE
stores. A maintained native traffic hold and the GGTT range grant remain
open. [Physical backing and DMAR result](../intel-bdw-edp-recovery.md#protected-translation-evidence-across-panel-recovery)

The separate-range traffic checkpoint starts at `efc06d12` with main
`24feebdd` and the independent Haswell requester audit `d7ecead3` reviewed.
It extends the Broadwell no-store traffic trial to an explicitly granted
vacant page. The test holds an exact loan from the driver range while
checking the fresh engine and L3 responses and through clean release.
All 327 host cases and 106 Q35 cases passed, including seven new
driver-range cases. The modeled roundtrip recorded all five engine
acknowledgements and a fresh L3 acknowledgement while the candidate stayed
vacant and the inherited plane stayed unchanged. The Air still lacks a
native request source and matching range grant. Ubuntu stayed at 1% volume.
[Separate-range traffic trial](../intel-tearfree-roadmap.md#native-rollback-admission-after-the-air-checkpoint)

The held-bind checkpoint starts at `06c3f58e` with main `24feebdd`
reviewed. It composes the Broadwell driver-range traffic test with the
existing scratch and one-page writers under the same ticket and loan.
The 331-case host matrix and 110-case Q35 matrix passed, as did the 22
joined eDP Q35 takeover cases. The new fixture covers scratch publication,
private bind and rollback, missing L3 before any write, ticket loss after
the private store, and stale translation after rollback. The checkout
still has no native provider for the maintained hold and range grant.
[Held bind fixture](../intel-tearfree-roadmap.md#native-rollback-admission-after-the-air-checkpoint)

The November 27 Ubuntu/i915 comparison recorded eight powered IDI and
GAM samples. IDI was awake and unblocked, GAM remained open, all five
engine flush acknowledgements and both L3 bits were clear, and the firmware
policy stayed locked at `0xc5280000`. Raw register data was saved in local
diagnostic evidence. The one-page hardware test remains unarmed and Ubuntu
is running at 1% volume.
[IDI register scope and comparison](../intel-tearfree-roadmap.md#native-rollback-admission-after-the-air-checkpoint)

The boot-owned range work starts at `5b34e270` with main `24feebdd`
reviewed. The first target is GGTT slot 16385, disjoint from the
inherited display fence and known firmware command reservations. Scope
is a read-only pre-reopen sample under the original native reset owner,
the collector and its fixtures. A stable zero is vacancy evidence only.

Source `1fd41a81`, stage `41b5fe53adafdcee`, samples slot 16385 twice
with bus mastering off after same-epoch memory maintenance and before PCI
reopen. It verifies read-only alias retirement, the original Pipe A surface,
and the closing SMI and owner guards within the existing phase deadline. The
45-test host suite passed, including occupied and drifting entries and guarded
refusal. Four exact-stage OVMF runs using the unit's Ubuntu shim and GRUB passed
the save/return, missing workspace, missing ACPI protocol and missing ACPI
protocol with EFI vector cases.

The physical retry at source `bb459b98`, release `22098cdc89f8d227`,
saved `session-0006614d4ff914ba-00` and returned automatically to Ubuntu.
Both reads of slot 16385 returned `0x8c001001` in a 478 µs bracket. The
same-boot backing guard identifies physical `0x8c001000` as the first page
of the active framebuffer. PCI bus mastering was off during both reads,
both MMIO aliases retired, and Pipe A's programmed and live surface matched
the original. All five engine queues matched before and after bus mastering
reopened. The diagnostic issued zero GGTT writes. Offline collection
verified all four saved files, a clean unmount and zero allocation errors.
Slot 16385 remains reserved because it aliases live backing. Native ownership
of a writable range remains pending. Ubuntu is at 1% volume with no one-shot
boot armed.
[Driver-owned range qualification](../intel-tearfree-roadmap.md#driver-owned-range-qualification)

The takeover range block starts at `3b575888`, with main `24feebdd` and
the separate Haswell work in PR 567 reviewed. Scope is the Broadwell
takeover core, its guarded one-page publisher and the paired host/Q35
fixtures. The takeover will register the exact post-reset candidate and
keep the same reservation through panel recovery, bind and rollback. The
native prerequisite remains a verified traffic retirement and a range
handoff that excludes firmware and the display proxy.

The joined takeover now registers one exact page and keeps the same loan
through dark-state vacancy, both original CRC windows, scratch publication,
private bind and rollback. It also rejects scratch or private frames inside
the inherited physical fetch extent. All 27 takeover cases passed both on
the host and in the SrvrOS Q35 guest. The saved Air framebuffer alias was
refused as an occupied entry both at admission and when injected after
panel recovery. An uncertain rollback kept the existing loan and backing
pinned. The current Air boot path supplies neither the sustained drain needed
by the takeover reset nor the exclusive post-reset grant, so no write-capable
trial was armed.
[Joined takeover and recovery](../intel-bdw-edp-recovery.md#full-takeover-with-a-boot-blank)

The next native checkpoint starts at `3f05f022` with main `24feebdd`
reviewed. It extends the qualified eDP PCI hold to census the CPU-visible
GGTT outside the inherited fence while the panel is dark and hardware
reports memory decode on and bus mastering off. Scope is the Air eDP
adapter and receipt collector. The original framebuffer and the normal
panel recovery path stay pinned. The census makes no PTE writes and
grants no ownership.

Release `96bc0d488b190eac` saved `session-0006614d9cec73fb-00` and
returned automatically. The original framebuffer verified across dark
recovery, both CRC checks matched, slot 12292 stayed unchanged, and the
offline filesystem and allocation checks passed. The census itself stopped
before its first map. Its guard still required one completed pixel sample
after the dark framebuffer comparison had recorded the second sample.
The retry starts from `b189f81a`, binds the census to that verified second
sample, and records the precise admission or survey failure without changing
the PCI, SMI or time guards. Main `24feebdd` and PR 567 were reviewed again.

Release `ffe69ac65cad6101` saved `session-0006614e8d9b8471-00` to USB
and returned automatically. The panel recovered with both CRCs matching,
slot 12292 stayed unchanged and offline filesystem and allocation checks
passed. At PCI Command `0x0402` the census mapped and retired its first
register page and stopped at alias verification before reading any entries.
The next retry masks local interrupts for each sole-root page-table walk
and restores the prior interrupt state before the census reads. It retains
the exact alias attribute checks, 500 ms budget and zero PTE writes.

Release `c8e7e1b94465f1aa` saved `session-0006614f0bd9ad6f-00` to USB
and returned automatically. Both restored CRCs and all three framebuffer
digests matched, slot 12292 stayed unchanged, and offline filesystem and
allocation checks passed. Even with local interrupts masked, the census
stopped at the first alias check after 6 µs. It retired the mapping, read
zero entries and made zero GGTT PTE writes. The log shows PID 1 started
before the census. System init stays resident, and its registered address
space conflicts with the verifier's sole-kernel-root requirement. The next
checkpoint is to defer user init only for this terminal capture and record
the VMM refusal reason or verified alias attributes in the USB receipt.
This retry touches the dedicated eDP boot recipe, alias receipt and collector.
It uses main `24feebdd`. Air6,1 PR 567 at `654ad9d9` records a separate
Haswell census and supplies no Broadwell ownership evidence.

Release `a73eb19a306f716e` completed the native read-only census in
`session-0006614fc04615c1-00`. Before user init, PCI Command `0x0402` kept
memory decode enabled and bus mastering off while the panel was dark. The
driver read all 56,832 entries in `[8704, 65536)` in 38.954 ms. Every entry
was nonzero, and 49,153 matched the first framebuffer PTE exactly. All
111 CPU mappings were verified and retired, with zero GGTT writes. The
original framebuffer digests and restored CRCs matched, slot 12292 was
unchanged, and the USB save, offline checks and return to Ubuntu passed.
A reversible PCI decode hold therefore leaves the entire surveyed aperture
populated. The next ownership test must establish an explicit handoff for a
specific occupied entry or initialize a driver-owned range after a qualified
reset. The existing occupied-entry refusal remains in effect.

The occupied-slot work starts at `6a4ebc43` with main `24feebdd` and Air6,1
PR 567 at `4b8fcf94` reviewed. It joins the Broadwell traffic, interval
and one-page writer cores for a single occupied-slot loan while Pipe A stays
live. The physical prerequisite is a native provider that can exclude firmware
and WiDi and hold fresh engine and L3 completion through both PTE stores.
The native census establishes occupancy only. The Air's earlier request
samples do not supply that provider.

The occupied-slot core now has a no-write drain trial and a two-store bind
and rollback trial using the same exact firmware loan. The host transfer
suite passed 341 cases and the Q35 suite passed 120, including ten occupied
slot cases. Both check fresh acknowledgements before writing and retention
on lost ownership or stale rollback. Open WiDi, missing L3, and missing
firmware exclusion prevent the first write. The saved Air baseline refuses
before requesting the hold. The branch leaves Ubuntu at 1% volume with
recovery `9aa8dbf6fbda8252` and no occupied-slot trial armed. The native
provider for the on-chip traffic hold is still required for a hardware boot.

The native traffic-hold review uses `c07bd825`, main `24feebdd` and the
separate Haswell PR 567 at `0220fb23`. The current collector replays the
RC1e, early RC6 wake, slot 12292 and slot 16385 USB captures. All four raw
file sets and their timing packets match. Each replay reports zero fresh
engine and L3 acknowledgements. The pre-reset observations leave the
clients open, while both pre-reopen slot samples read `GO_GAM_REQ=0x7fff`
with WiDi open. The latest sample brackets the slot with `MISC_CTRL0`
`0xc5280000`, confirming the CPD GO control is locked off in the exact
owner lifetime. The Broadwell register descriptions scope the FIFO ACK to
register traffic and the soft-reset request to a self-clearing operation.
The outstanding prerequisite is an OS-accessible or firmware-provided
request that remains held while the acknowledgement registers are readable
and the original display runs. The native occupied-slot trial stays unarmed.
[Broadwell register reference, pp. 469, 587–592, 606–610 and 859](https://cdrdv2-public.intel.com/690789/intel-gfx-prm-osrc-bdw-vol-02c-commandreference-registers.pdf)

Release `025f89dd3986e36b` at `e69ae6fa` finished the full GPU-only GGTT
census in session `session-000661507bbafc2c-00`. The scan read all 983,040
entries in `[65536, 1048576)` in 677.324 ms. Every word matched the first
framebuffer PTE. There were zero empty entries and all 1,920 read-only
aliases retired. Pipe A advanced 40 frames while the programmed and live
surface, framebuffer digest and PCI Command stayed fixed. SrvrOS made no
PTE stores or resets. Ubuntu returned automatically and collected the USB
receipt. The offline exFAT check found no leaked allocations or errors.

Together with the completed CPU-aperture census, the Air has zero empty
entries across `[8704, 1048576)` in these two captures. The next checkpoint
uses a boot-scoped driver range while preserving the inherited scanout and
its fetch tail. It needs proof of inherited engine, firmware and display
proxy retirement before qualifying one backed page under a new owner.
The occupied-slot publisher remains gated on a native traffic provider with
fresh engine and L3 acknowledgements. Main `24feebdd` and the separate
Haswell PR 567 at `91a11411` were reviewed for this checkpoint.
[Takeover contract](../intel-bdw-edp-recovery.md#full-takeover-with-a-boot-blank)

The occupied driver-range checkpoint starts at `2cbb749e` with main
`24feebdd` and Haswell PR 567 `91a11411` reviewed. Scope is the Broadwell
boot drain and one-page publisher, their host and Q35 fixtures, and the
Air pre-reopen read-only receipt for slot 16385. The new driver loan will
restore the exact inherited alias under the same traffic ticket while the
protected scanout remains pinned. Native writes require a qualified ticket
and proof of backing, firmware and proxy exclusion in the same boot.

The occupied driver loan passed all 351 host cases and 130 Q35 guest cases,
including exact rollback while the original framebuffer was pinned. Physical
release `82e4c4dc7d57534b` at `9827235e` saved four files in session
`session-00066151336e7118-00`. Both raw reads of slot 16385 were
`0x8c001001`, matching the first page of the pinned scanout. Both powered
packets recorded `GO_GAM_REQ=0x7fff`, reply `0x7f`, zero engine and L3
acknowledgements and WiDi GO still set. All six temporary read-only aliases
retired. SrvrOS issued zero PTE stores.

The closing slot check did not pass after the 17.594 ms bracket, so bus
mastering stayed inhibited and the boot owner was retained. The receipt
records no timer or SMI fault and does not identify the exact closing
subcheck. Ubuntu recovered the incomplete run and verified all four
file hashes and a clean offline exFAT check. The next diagnostic must
record each closing check separately. Native drain and write ownership
remain open.

The closing-check retry starts at `e0d6dfc4` with main `24feebdd` and
Air6,1 PR 567 `b9121084` reviewed. It covers the Broadwell slot 16385
closing checks, their USB receipt and the paired parser and host fixture.
It uses the same pinned scanout and read-only traffic observations. The
report distinguishes explicit open-client evidence from an unverified drain.

Release `d5c1ff8a3445cc4c` at `a6f88f77` saved the closing checks and
timing report in USB session `session-000661527aa07a8d-00`. The first 23
checks passed. The final phase limit failed at 18.567 ms against 10 ms, with
17.650 ms inside the driver-slot bracket. The original scanout stayed
pinned at `0x8c001000`, Pipe A advanced one frame with stable surface
registers, and both reads of slot 16385 returned `0x8c001001`. The six
temporary aliases retired. PCI bus mastering stayed inhibited and the
bootstrap owner was retained. SrvrOS wrote no GPU PTEs.

Both powered packets showed open GAM and engine requests, WiDi GO set
and zero engine or L3 flush acknowledgements. Inherited GPU traffic drain
remains unverified. Ubuntu verified a clean offline exFAT check and all
four file hashes. The first collection used the 100 ms GT budget for the
closing check. The corrected parser uses the 10 ms limit from the
validated receipt and can replay the same raw bytes without a reboot.

The timing retry starts at `04d4fb19`. Shared main `117a0294` and Air6,1
PR 567 `6c42e738` were reviewed. Scope is the Broadwell powered traffic
sampler and its receipt and host fixtures. Each powered sample uses a
single fresh wake census and rechecks request and acknowledgement before
reading the powered thread register. The retry measures each traffic packet,
the PTE pair and closing separately within the same 10 ms phase. The
Air's original scanout, PCI requester hold and read-only scope are required.

Release `651b1269f6de3d14` at `a4caecc7` passed all 24 closing checks on
the Air in USB session `session-000661537e1f2677-00`. The full phase took
7.647 ms against 10 ms, down from 18.567 ms. Inside it, each traffic
packet took 3.126 ms, the PTE reads took 384 µs and closing took 94 µs.
The four wake censuses accounted for 5.444 ms of the two traffic packets.
Both reads returned `0x8c001001`, matching the pinned framebuffer at
`0x8c001000`. The panel registers held, all six temporary aliases retired,
and PCI bus mastering was restored after the read-only checks. SrvrOS
issued zero GPU PTE writes.

Both traffic packets still showed open GAM and engine requests and WiDi
GO, with zero engine and L3 flush acknowledgements. No device-wide drain
or native write authority was established. Ubuntu collected and verified
all four USB files, and the run closed as a diagnostic with a clean offline
exFAT check. This qualifies one run under the unchanged 10 ms slot limit.
The full sequence still used the wider diagnostic timing policy.

The native traffic-hold follow-up starts at `4556ffdf` with main
`117a0294` and independent Air6,1 PR 567 `35e76b8b` reviewed. Scope is
the no-store Broadwell drain verifier for a driver interval whose exact
inherited PTE aliases the pinned framebuffer. The same reset-free hold
must exclude WiDi and competing resets, witness fresh engine and L3
acknowledgements and preserve the original PTE across release. Native
execution depends on a provider for the hardware request.

The new no-store entry point passed all 359 host cases and 138 Q35
guest cases. The inherited-slot cases cover clean release, wrong
backing, the saved open-GAM baseline, unavailable request, open WiDi,
missing L3 and two foreign-reset timings. A reset reason observed
after the fresh engine and L3 acknowledgements still retains the
ticket and framebuffer pin. All eight cases leave the original PTE
intact with zero stores.

Replaying the verified v4 Air files again produced `GO_GAM_REQ=0x7fff`,
`MSG_GO_GAM=0x7f`, WiDi `0x1f` and zero engine and L3 acknowledgements
in both packets. The Intel reference designates GPM as the request
originator. Its message fields and EventBus vectors do not specify an
OS acquire-and-release protocol, and the Air's CPD policy remains
locked with GO messaging disabled. The no-store hardware trial remains
unarmed until a native provider can keep the actual request live with
the panel running and the acknowledgement registers powered.
[Broadwell register reference, pp. 426–427, 587–592, 606–607 and 859](https://cdrdv2-public.intel.com/690789/intel-gfx-prm-osrc-bdw-vol-02c-commandreference-registers.pdf)

The firmware-interface checkpoint starts at `4b1aa8fb`. Main
`117a0294` and separate Air6,1 PR 567 `273a9b7d` were reviewed. Scope is
the Air UEFI handoff record, protected import and collector. The probe
will inventory protocols on the matched GOP and its child and on the
bound PCI and CoreEG2 driver handles. This keeps the original panel
active and records what firmware exposes without opening new interfaces
or changing the controller binding.

Release `5afb11538a09de41` at `d91ef758` recorded the inventory on the Air
in USB session `session-000661542acbb81c-00`. The kernel and ESP agreed on
the selected display branch `0xf85dfc5100000201`. The active GOP exposed
eight GUIDs, including GOP, EDID, Device Path and the text console. Its
matched child exposed three GUIDs including Device Path. The bound PCI
driver exposed Driver Binding, Component Name and Loaded Image. The
CoreEG2 driver handle exposed Driver Binding alone.
[EDK II UEFI protocol definitions](https://github.com/tianocore/edk2/blob/master/MdePkg/MdePkg.dec)

The original framebuffer remained pinned at `0x8c001000`. The two reads
of slot 16385 both returned `0x8c001001`. All 24 closing checks passed in
6.747 ms within the 10 ms slot limit, and SrvrOS issued zero GPU PTE
writes. Both powered samples still showed WiDi GO and zero engine and L3
flush acknowledgements. No GPU drain or ownership grant was established.
The machine returned to Ubuntu automatically. Collection verified all
four USB files and a clean offline exFAT check. The run closed as a
diagnostic under the wider policy.

The read-only firmware review starts at `4158764d`. Shared main `117a0294`
and separate Air6,1 PR 567 `b65bfd4c` were reviewed. The native USB
inventory was matched against PE images from this Air's read-only BIOS MTD.
The local receipt binds the USB session and ESP branch to the firmware
file GUIDs, image hashes and inspected offsets. These roles describe the
observed implementation on this unit.

| Handle | GUID | Observed firmware role |
| --- | --- | --- |
| EG2 child | `e49d0dc9-9d03-4047-8cdc-812458bed435` | Broadwell EG2 `BkLt` backlight controls, including PWM programming |
| EG2 child | `cf611019-a212-4075-83a7-39f7364dea6b` | Broadwell EG2 connector interface. CoreEG2 opens it as a driver and follows its display data. |
| Active GOP | `69e12d5a-9d27-462c-93d1-c6df5e896884` | Graphical console companion to Simple Text Output, with console font operations |
| Active GOP | `03622d6d-362a-4e47-9710-c238b23755c1` | CoreEG2 gamma interface. Its only method forwards to display controls that program the pipe palette. |

Broadwell EG2 also registers an `ExitBootServices` callback in a
conditional panel-backlight path. The callback issues panel DPCD writes
through the display AUX helper. The inspected callback and four interface
paths provide no verified acquire, hold and release operation for GAM or
WiDi, and provide no engine or L3 flush receipt. Registration in the image
alone cannot establish whether the callback ran on the captured boot.
No interface was invoked during the host review. The physical no-store
trial still needs a verified hardware traffic provider.
[EDK II event types](https://github.com/tianocore/edk2/blob/master/MdePkg/Include/Uefi/UefiSpec.h)
· [i915 display AUX registers](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/i915/display/intel_dp_aux_regs.h)
· [i915 palette registers](https://raw.githubusercontent.com/torvalds/linux/v6.12/drivers/gpu/drm/i915/display/intel_color_regs.h)

The boot-owned range follow-up starts at `ebc50c7d`. Shared main
`b062ba18` and Air6,1 PR 567 `3af7fde0` were reviewed. Scope is the
Broadwell one-page publisher and joined takeover. The provider must prove
continuing requester exclusion and prior GPU completion independently, with
the original framebuffer pinned throughout. The Q35 fixture covers clean
refusal before the initial store and retained ownership if either proof
is lost after scratch publication.

All 30 joined takeover cases passed on the host and in the SrvrOS Q35
guest. Missing requester exclusion produced zero PTE stores. With either
proof lost before private publication, the fixture kept the verified
scratch translation, the exclusive range loan and the original display
pin. The no-fault path verified all three stores and their invalidations,
then restored scratch and returned the child loan. Host eDP recovery and
scanout transfer regression suites passed.

The native checkpoint remains the USB report for `5afb11538a09de41`.
It verifies the original framebuffer but finds an occupied slot 16385,
open WiDi and zero engine and L3 acknowledgements. The EFI firmware
inventory established no allocator grant. There is no writable Air
candidate from this qualification. Ubuntu remains the active system.

The native grant follow-up starts at `78270702`. Shared main `b062ba18`
and Air6,1 PR 567 `05931e32` were reviewed. The scope is the Broadwell
firmware's initial GGTT provisioning and controller-stop path. This review
uses the same Air firmware file and keeps all hardware access read-only.

The Broadwell EG2 image fills all 1,048,576 GGTT entries with the first
stolen framebuffer PTE, then overlays a contiguous stolen-memory prefix.
The USB capture's `GGC=0x02c1` selects 64 MiB, and `BDSM=0x8c000001`
places the first mapped page at `0x8c001000`. The prefix covers slots
`[0, 16383)` and the suffix repeats `0x8c001001`. This predicts exactly
49,153 framebuffer aliases in the dark CPU-aperture sweep (`a73eb19a306f716e`)
and 983,040 in the active-panel GPU-only sweep (`025f89dd3986e36b`). All ten
raw file hashes across the three saved sessions verified. The repeated word
identifies the firmware's fill pattern. It supplies no exclusive lease.

Full-controller Driver Binding `Stop()` calls the teardown that clears the
blitter queue registers and then writes zero across the entire GGTT,
including the live framebuffer entries. It requests PCI I/O, memory and
bus-master disable after that loop. The loop ignores each write status and
the teardown returns success without propagating the attribute result.
The routine supplies no verified live completion proof before those writes.
We did not invoke it. The native one-page grant still requires independent
requester exclusion and completion with the inherited framebuffer pinned.
[UEFI Driver Binding](https://uefi.org/specs/UEFI/2.10_A/11_Protocols_UEFI_Driver_Model.html)
· [EDK II PCI I/O definitions](https://raw.githubusercontent.com/tianocore/edk2/master/MdePkg/Include/Protocol/PciIo.h)

The EFI handoff now captures the exact Apple EG2 driver's existing
GPU-written blitter marker using two aperture reads. It brackets those
reads with the active plane, seven command translations and the marker
translation, and verifies the selected firmware driver before decoding
its sequence. The receipt is written to the same-boot workspace log before
any GT reset can change the evidence. It can verify the last firmware
blit observed in UEFI. The device-wide drain and continuing requester and
WiDi exclusion remain open, so the driver-owned range stays write-refused.
[Marker capture and limits](../intel-bdw-bcs-flush.md#efi-handoff-on-the-air72)

Release `51daa3bdb7d9f457` at `046fa04c` completed the 1% one-shot
diagnostic, saved USB session `session-0006615ab7b6a1ed-00`, and returned
to Ubuntu. The offline exFAT check passed. The firmware image and marker
translation validated. Both aperture reads gave `0x0cd30583` while the
firmware sequence still held its initial value `0x1000`. This boot supplied
no matching firmware blitter completion.

The original framebuffer remained pinned at `0x8c001000`. Its alias in
slot 16385 was stable across both reads, and all 24 range closing checks
passed. All seven command translations and 19 reserved pages verified,
and the reservation returned to its boot owner. Both powered samples
still showed WiDi GO open and no fresh engine or L3 acknowledgement.
SrvrOS made zero GPU page-table writes and issued no range grant.

The next Air7,2 checkpoint in PR 301 tightens the command trigger and
closing ownership checks. Main `b062ba18` and Air6,1's separate Haswell
observation in PR 567 were reviewed. The host and Q35 fixtures reject a
premature marker or cursor movement before submission and changes to the
device lease, WiDi lease, marker or cursor at completion. Each fault retains
the command pages and framebuffer exclusion without attempting restoration.

Two new Ubuntu/i915 comparisons completed fresh blitter markers on this
Air. Both verified all 4,096 result bytes and kept the same programmed and
live eDP surface. A third attempt stopped on a pending page flip. Both
successful comparisons still saw WiDi GO open and no L3 acknowledgement.
The native test remains unarmed while the device requester provider and
persistent WiDi hold are unverified.

The boot-handoff follow-up in PR 301 starts at `db56c766` against main
`b062ba18`. Air6,1 PR 567 covers separate Haswell bring-up. The Air7,2
work covers the CoreEG2 controller/child stop paths, sustained WiDi
checks in the Broadwell command owner and the joined Q35 fence and
rollback fixture. Native admission requires a firmware handoff that
preserves the active panel and a mechanism that keeps the WiDi requester
out while the blitter runs.

The matching CoreEG2 image exposes three Driver Binding instances. The
instance that opens Broadwell EG2's private protocol uses Stop entry
`0x4edc`. It looks up the controller and enters its full teardown at
`0x187a` without inspecting the child count or handle list. The teardown
closes the private protocol and walks both child lists. The framebuffer
child path calls connector methods and uninstalls GOP and gamma before
releasing its state. The two other Stop entry points also ignore the child
arguments and tear down the passed controller. The reference Air has no
verified child-only detach or requester hold through these entry points.
No firmware driver was stopped. [UEFI Driver Binding Stop semantics](https://uefi.org/specs/UEFI/2.10_A/11_Protocols_UEFI_Driver_Model.html)

The command owner now requires the WiDi GO acknowledgement to stay closed
alongside its clock gate and lease while GAM reopens for BCS. The host
and Q35 regressions cover reopened GO at execution admission, immediately
before the fourth descriptor store, at completion, and after the first
rollback store. The joined Q35 suite passed all 43 cases. The safe native
reboot remains gated on a verified firmware and device handoff.

The device-side WiDi follow-up starts at `e724caa2` with main
`b062ba18` and the separate Air6,1 work in PR 567 reviewed. It covers
GT arbitration interface review and the Broadwell command owner's
transition from blitter execution back to the global drain. The original
scanout pin and WiDi epoch must cover that transition and every rollback
store. Native staging still depends on a verified hardware hold.

The host and Q35 replay now cover a transient WiDi GO reopen immediately
after the rollback block request and inside the first drain packet.
Both faults stopped before any original PTE was restored and retained the
command publication, BCS register loan and display exclusion. The clean
Q35 path finished a fresh fence and verified all seven restored PTEs.
All 45 Q35 scenarios passed.

Three read-only arbitration comparisons under Ubuntu/i915 bracketed
fresh blitter fences with the same enabled panel surface. Each verified
4,096 result bytes. All six register samples showed
`MSG_GARB_MBC=0x0c`, `MSG_GARB_GCP=0`, `MSG_RESET_GCP=0`,
and WiDi GO open at `0x1f`. The documented GARB messages describe
handshakes for the GT boot controller and clocking unit. The samples
establish no native WiDi hold or host acquire/release sequence.
[Broadwell register reference, pp. 544–546 and 1337–1338](https://cdrdv2-public.intel.com/690789/intel-gfx-prm-osrc-bdw-vol-02c-commandreference-registers.pdf)

The WiDi control review started at `219802b5` with main `b062ba18` and
the separate Haswell work in Air6,1 PR 567 reviewed. PCI enumeration and
individual disassembly of this Air's DSDT and eight SSDTs exposed the
integrated GPU and a separate display-audio function. The IGPU `_DSM`
returns the audio association. None of the nine tables describes a
separate WiDi device or power resource. No firmware methods were run.

Five stable Ubuntu/i915 comparisons each retired a fresh blitter fence,
verified 4,096 result bytes and observed the same primary surface on both
sides. All ten register samples reported WiDi GO open with `MSG_IDLE_WIN=0x1f`
and zero `MSG_RESET_GCP`, `GDRST` and WiDi reset acknowledgement.
Two observations were discarded after the desktop switched surfaces or
changed state within a sample. The comparisons supply no SrvrOS ownership
or native WiDi exclusion.

The command path now rejects raw WiDi or FLR prepare requests and WiDi or
full-GT reset activity before trusting the clock and GO observations. The
49 Q35 cases cover a fresh fence and seven-entry rollback, with four new
faults covering the execution transition, final trigger, completion and
mid-rollback. A fault keeps the framebuffer pinned. The Air remains at the
last saved read-only result pending a sustained device-side WiDi hold.

The next command-owner change starts at `6eca24c2` with main `b062ba18`
and the separate Haswell PR 567 checked. It moves independent WiDi
acquisition ahead of the seven command PTE stores. It uses the existing
register and display guards and keeps the original surface pinned. The
native boot still depends on a device-side provider for the hold.

The live Air DMAR matched the existing graphics topology fixture. The
graphics DRHD and reserved-memory record both name PCI `00:02.0` as their
sole endpoint. The Air exposes no separate WiDi PCI source for the IOMMU
to hold while the blitter uses that graphics function. The table was
read in Ubuntu without changing the remapper.
[Intel VT-d Architecture Specification, §3.4.1](https://cdrdv2-public.intel.com/774206/vt-directed-io-spec%20.pdf)

All 52 host and Q35 command scenarios passed. Provider refusal and a
claimed lease without a WIN clock acknowledgement both leave all seven
original PTEs untouched. Loss of the WiDi lease after the first update
leaves the other six PTEs and the original display pin in place. The
normal case still verifies a new blitter fence and restores all seven
entries. Ubuntu remained at 1% volume with no one-shot entry armed.

The boot-owned address-space work starts at `85edbf33` against main
`b062ba18`. Air6,1 PR 567 continues its separate Haswell bring-up. This
change connects the common transfer allocator to a sealed range granted
by the native driver. The Air's GGTT, requester and scanout proofs stay
in the hardware backend. The initial checkpoint is a modeled one-page
bind and rollback with the boot framebuffer and firmware ranges pinned.

All 361 host transfer cases and 140 Q35 scanout cases passed. The new
cases reject an unsealed, copied, foreign or out-of-range grant and keep
the display pinned on provider failure. A complete round trip defers
rollback while a reader is live, restores the driver's scratch PTE and
returns only the child. The shared path starts after the first scratch
seed. The Air still needs a native handoff before that seed can run.

The first-scratch follow-up starts at `595e376a` against main `b062ba18`.
Air6,1 PR 567 remains separate. This work qualifies a separate permanent
seed operation for an exact firmware alias already relinquished by the
boot owner. The Broadwell one-page writer must keep the original
framebuffer pinned and check the old PTE, requester retirement and
producer exclusion before writing. It needs a native handoff supplying
that proof before a physical scratch trial can be armed.

The saved USB report for release `51daa3bdb7d9f457` confirms the Air
candidate at slot 16385 still reads `0x8c001001`, matching the first pinned
framebuffer page. The EFI import reports `grants=0`. The joined takeover
now carries that exact type of alias across reset and panel restoration.
It requires permanent relinquishment before seeding scratch and refuses
the new path if the comparison or live ownership proof fails. The
original framebuffer remains pinned throughout.

All 368 host transfer cases passed. Q35 passed 147 scanout cases and 32
joined takeover cases. The new positive cases seed scratch, bind a private
page, and roll back to scratch. The refusal cases cover missing or lost
relinquishment, a changed PTE, overlapping or mismatched backing and a
stale translation. No Air trial was armed and Ubuntu stayed at 1% volume.

The slot 16385 ownership follow-up starts at `968fe88f` against main
`b062ba18`. Air6,1 PR 567 remains separate. It joins the Broadwell
pre-reopen drain to permanent scratch admission and checks that the
old owner stays excluded through traffic reopening. The native input
still requires a same-boot provider that can drive and hold the drain.

The native USB receipt `51daa3bdb7d9f457` has two matching observations
of slot 16385 and the pinned framebuffer. Both traffic packets show
GAM request `0x7fff`, reply `0x7f`, WiDi `0x1f`, and zero engine and L3
acknowledgements. No request was issued. This leaves prior on-chip access
retirement and permanent exclusion unverified.

All 374 host transfer cases and 153 Q35 cases passed. The six new cases
include the saved Air traffic state, missing ownership, missing L3,
loss after scratch is written and loss after reopening. The success
case verifies all five engine acknowledgements and new L3 completion,
publishes scratch, binds and restores a private page, then verifies
scratch and the original plane after reopen. The Air replay performs no
request or GGTT store. No physical trial was armed.

The i915 boundary comparison starts at `5c33e713` against main
`b062ba18`, with Air6,1 PR 567 covering separate Haswell work. It uses the
Air's Ubuntu boot journal and matching i915 package source. The SrvrOS
no-write test brackets slot 16385 across requester reopening while
the original display and all five submission ports are still guarded.
The observation carries no write grant.

The current Ubuntu boot records `simpledrm` at 1.330 s, i915 detecting
Broadwell `8086:1626` at 6.981 s, i915 registration at 7.187 s and
`i915drmfb` at 7.369 s. The installed i915 module belongs to Ubuntu
`linux` version `7.0.0-44.44`. The matching source archives were checked
against the Ubuntu source descriptor. The journal establishes the
driver transition. The order inside the probe comes from that source.
[Ubuntu source descriptor](https://archive.ubuntu.com/ubuntu/pool/main/l/linux/linux_7.0.0-44.44.dsc)

The driver sets up MMIO and performs an early Gen8 engine reset when it
can preserve display, removes conflicting aperture drivers, initializes
the GGTT and enables PCI bus mastering. It reconstructs the initial
plane before GEM starts its engines. This version of the Gen8 backend
uses a no-op for generic hole clearing and a separate scratch writer
for selected ranges. The regular bind writes the allocated entries and
invalidates translations. The sequence gives SrvrOS an ordering to
compare. The i915 boot itself supplies no grant to SrvrOS or slot 16385.

The Air completed the no-GGTT-write comparison on source `30b9ee7d`,
release `5084d5394b50191a`. The offline USB check passed for
`session-0006615e2b698beb-00`, including the saved timing report. All 24
closing checks passed, Pipe A advanced one frame, and the active plane
and its programmed and live surface readbacks matched across PCI bus
mastering reopening. Slot 16385 returned `0x8c001001` before and after
reopening and still decoded to the first pinned framebuffer page. The
post-reopen observation took 2.150 ms and retired all four read-only
aliases. GGTT writes and managed pages stayed at zero.

The pre- and post-reopen samples showed WiDi open, GAM request `0x7fff`,
GAM reply `0x7f`, and zero engine and L3 flush acknowledgements. The
boot completed as a diagnostic under the practical timing policy and
returned to Ubuntu. It supplied no native write authority. The scratch
trial remains gated on a native traffic hold and fresh drain evidence
for a range independent of the pinned framebuffer.

The next Air checkpoint starts at `91970378` with shared main
`b062ba18` and the separate Air6,1 EG2 work in PR 567 at `47df4a8d`
reviewed. It extends the isolated live eDP GGTT survey and its collector
to qualify the layout of two existing stolen-memory scanout spans.
It checks both spans against the whole table with the original panel
active. The goal is to find out whether a first flip can reuse existing
translations without rewriting an inherited alias. A layout result
alone supplies no reservation, device drain, or write authority.

Source `cf4ddb15`, release `00942eabeda08e29`, completed the whole-table
survey on the Air and saved USB session `session-0006615ea3ef268c-00`.
It read all 1,048,576 PTEs in 727.117 ms. Both 6 MiB spans matched all
1,536 expected entries with zero possible aliases outside their own
spans. GPU offsets `0x03040000` and `0x03640000` map from physical
`0x8f041000` and `0x8f641000`, respectively. No PTE was empty and
1,032,194 matched the first inherited framebuffer PTE.

The original framebuffer stayed pinned. Programmed and live Pipe A
surfaces stayed fixed and the frame counter advanced by 43. All 2,048
read-only aliases retired with zero PTE writes or resets. The offline
USB check passed and Ubuntu resumed. Next establish a live reservation
for these existing mappings and prove requester, cache and display-reader
ownership before a reversible first write and flip. The diagnostic grants
no write authority, and native tear-free acceptance remains open.

The next checkpoint starts at `795322cb` with shared main `b062ba18` and
Air6,1 PR 567 at `47df4a8d` reviewed. It extends the VMM reserved-span
guard and the isolated eDP census to hold the two observed stolen-memory
spans and their complete BAR2 aperture interval in the same boot lifetime.
The original framebuffer stays pinned. The CPU guard will be checked and
retired before display exclusion returns. Firmware, on-chip DMA, cache
completion and display-reader ownership remain separate prerequisites.

Source `d3e264de`, release `0bb34a5424c68913`, verified CPU mapping
exclusion on the Air in USB session `session-0006615f2288e11c-00`.
The guard protected 3,072 pages of stolen backing from `0x8f041000`
and the corresponding 3,072-page BAR2 interval from `0xb3040000`.
Admission, recheck and close each walked 110 table paths. The guard
retired before the original display lease returned. The complete
GGTT sweep and guard checks took 730.234 ms within the two-second limit.
Both 6 MiB spans matched all translations, with zero possible outside
aliases. Pipe A advanced 43 frames and all 2,048 temporary MMIO aliases
retired. The trial wrote zero PTEs, performed no reset and passed the
offline USB and Ubuntu return checks.

That lifetime verifies CPU mapping exclusion for the candidate spans.
The first candidate pixel store still requires native firmware and
requester exclusion, cache completion and independent display-reader
retirement. No flip or scratch test was armed.

The next Air checkpoint starts at `65830a83`, with shared main
`b062ba18` and the separate Air6,1 EFI exit audit in PR 567 at
`c5842c93` reviewed. It adds fresh display reader and fence checks to the
isolated eDP census under the same CPU aperture guard. It must distinguish
the original Pipe A fetch from candidate access by other planes, VGA, FBC
or PSR. Firmware yield and outstanding GPU work remain independent gates.

Release `e1d04e559bfcc00e` (`6f49f398`, session
`session-0006615f88a3051b-00`) completed that read-only checkpoint on the
Air. Both reader snapshots agreed with zero blockers. Pipe A's original
primary plane was the only enabled plane. The cursor, sprite, stereo
surface, VGA, FBC and PSR checks found no candidate reader, and all 32
fences matched at both checks. Pipe A advanced 43 frames while the CPU
guard covered the two 6 MiB spans at GGTT slots 12352 and 13888. The
1,048,576-entry sweep took 730.955 ms, matched all 3,072 candidate pages
without outside aliases and retired all 2,048 temporary MMIO aliases.
The run made zero PTE writes, saved to USB, passed the offline filesystem
check and returned automatically to Ubuntu at 1% volume.

The sampled layout clears the display-reader census. The first write
still requires sustained device-side requester exclusion, retirement of
any inherited reader accesses, and fresh engine/L3 completion covering
posted writes and prefetch. The scratch and flip tests remain gated.

The traffic-hold checkpoint on shared baseline `b062ba18` covers the
shared Broadwell verifier, isolated RC1e adapter and replay collector.
It rejects any GAM reset reason and any engine, WiDi, GTI or FLR reset-flow
acknowledgement on either side of each traffic sample. The already-pinned
framebuffer stays held on a late rejection. The register review confirms
that the documented GO fields carry GPM-to-GAM requests and that L3
responses can clear when GPM samples them. No documented CPU-owned
trigger or firmware acquire/release contract has been identified for
holding those requests while the verifier reads them. Native traffic-hold
testing is pending that provider. QEMU passed all 155 modeled scanout
cases, including both new pinned-framebuffer reset tests. The previous
physical RC1e timing report still replays with zero fresh acknowledgements.
[Traffic-hold contract](../intel-tearfree-roadmap.md#native-rollback-admission-after-the-air-checkpoint)

The follow-up on `b062ba18` covers the boot drain core, its L3 bank I/O
contract and scanout fixtures. It checks the policy of both powered slices
before the request and again after fresh engine and L3 acknowledgements
while the ticket and original framebuffer are still held. It verifies the
original selector before returning either lifetime. Ubuntu's PCI inventory
confirms the I/O BAR at `0x3000` on this unit. The Mobile Broadwell register
description routes I/O BAR reads back to the selected MMIO register.
The MGSR FIFO block and wake controls provide no documented GPM hold or
always-on engine/L3 receipt. The saved `5afb11538a09de41` session records
`SCRATCH1=1` on all eight banks with both slices powered and exact selector
restoration. Its 1,186 GAM trace samples all allowed the six clients, and
no fresh engine or L3 acknowledgements appeared. The active native recipe
remains unarmed.
[Native rollback admission](../intel-tearfree-roadmap.md#native-rollback-admission-after-the-air-checkpoint)

The host scanout suite and all 160 modeled Q35 cases passed at
`bf700423`, including missing slice power, a coherent-only bank and an
uncertain selector store. VM-only release `390c1e4b3d5a34d3` verified
the version 11 receipt, virtual USB save and automatic return, plus
the missing-workspace and two ACPI fault cases. That release was kept
in the review directory for VM evidence.

The boot-owned range follow-up starts at `2c83d1f8` on reviewed main
`b062ba18`. It covers the single-page publisher and its scanout fixtures.
The writer borrows slot 16385 from a boot driver, requires independently
verified exclusivity and retirement for that exact alias, and keeps all
1,484 inherited framebuffer and tail pages pinned. It compares the
private aperture marker, restores `0x8c001001` and verifies the original
marker after the second invalidation before returning the loan. Native
write testing depends on a source of those range rights in the same boot.
The host eDP and scanout suites passed. All 392 scanout cases passed
ASan/UBSan, and all 171 Q35 scanout cases passed, including the eleven
temporary alias cases. The scoped bind makes no GPM request. A stale
rollback or loss of the live proof retains the loan and the display pin,
even when the original PTE reads back. The native test remains unarmed.
[Driver-owned range qualification](../intel-tearfree-roadmap.md#driver-owned-range-qualification)

The same-boot handoff follow-up starts at `d8f7ec7e` on main `b062ba18`.
It extends the native Air range diagnostic, VMM guard coverage and collector
receipt. The v4 eDP census found that slot 16385 aliases the first inherited
framebuffer page. Before PCI inhibit the CPU guard now excludes its aperture
page at `0xb4001000` and reserved GGTT backing page at `0x8b820000`, alongside
the existing 1,484 pinned framebuffer and fetch-tail pages. Both exclusions
must hold across requester reopening until the guard is returned. The bounded
GGTT register sample remains read-only. A native bind still requires same-boot
proof that prior GPU accesses have retired and that firmware and the display
proxy remain excluded through rollback.
The native diagnostic image at `f77d72b9` built successfully. VM release
`54ab06c47436f8f6` saved to virtual USB and returned automatically and
passed the missing workspace and both missing ACPI protocol cases. Version
2 keeps virtual hardware classified as unsupported and requires matching
pre-reopen and post-reopen PTE and plane samples for diagnostic completion.

The single-buffer no-write handoff starts from `08d6658c` with main
`b062ba18` and the independent Haswell branch in PR 567 at `d9bbaaee`
reviewed. It covers the Air eDP adapter, exact boot recipe and USB collector.
The profile reserves only the first existing 6 MiB mapping at slot 12352,
pins the inherited surface and records which checks complete across a
read-only software loan. It requires the native framebuffer, VMM guard and
live GGTT census. All GPU accesses in the trial are reads and the hardware
ownership fields remain unset.

Source `6eb3764b`, release `4b186ea749dbf2b0`, completed the read-only loan
on the Air in session `session-00066161776a8406-00`. The full 1,048,576-entry
sweep found zero outside aliases and matched all 1,536 selected entries on
both reads. Pipe A advanced 43 frames with the original framebuffer pinned.
The 732,919 µs lifetime rejected a competing reservation, retired all 2,048
survey mappings and returned the loan. Both display-reader checks were clear.
PCI AF read zero at both endpoints, the wireless-display strap stayed
`0x20100042`, and the SMI count stayed 12. The diagnostic made zero GPU or
candidate stores, saved to USB and returned automatically to Ubuntu at 1%
volume. Offline integrity and the installed recovery payload verified.
GPU drain and continuing firmware and display-proxy exclusion remain open
before any pixel write or flip.

The requester follow-up starts from `da6e56e3` with main `b062ba18` and
the independent Haswell branch in PR 567 at `16eafbcba` reviewed. Its scope
is the Air single-buffer diagnostic, the CPU aperture guard and the USB
collector. It keeps the existing framebuffer pin and excludes the Broadwell
submission and WiDi programming pages for the same interval. The trial will
sample the graphics remapper and firmware registration at both ends of the
loan. Device-side drain and write authority remain separate gates.

Release `07103e7456329a90` at `d3eaec22` saved two incomplete native
sessions, `session-000661624dfe546f-00` and `session-0006616259483c45-00`.
Both pinned the inherited framebuffer and stopped at geometry and backing
admission with retained software state, zero requester samples and zero GPU
stores. Ubuntu preserved both raw receipts. The USB was unmounted and passed
offline integrity checks. Skipping the WiDi page had left a hole between
the MMIO virtual addresses and the adapter's dense lookup table. The follow-up
repairs the native map and retirement indexing, verifies the skip with a host
fixture, and lets the device workflow reject an ambiguous multi-session return
after preserving the evidence. It uses main `b062ba18`. PR 567 at `20f5f486`
is qualifying Haswell framebuffer copy timing on the Air6,1.

The corrected native retry at `1160d387`, release `01863096e9b6ef53`,
completed in session `session-000661629e5d2e94-00`. Pipe A advanced 43
frames with the original framebuffer pinned across the 744,455 µs loan.
The guard excluded CPU aliases for all eight submission and WiDi pages. The full
1,048,576-entry sweep found zero outside aliases, checked all 1,536 slot
12352 translations twice and retired all 2,048 survey mappings. Both
display reader checkpoints were clear and the loan returned cleanly.
The two requester samples took 119 and 114 µs and agreed. IGD VT-d
translation was disabled at both endpoints with root and status zero.
The candidate span was inside the IGD reserved range
`[0x8b800000, 0x90000000)`. PCI ASLS stayed `0x8ad03190`, SWSCI stayed
`0x8000`, and the SMI count stayed 12. The trial made zero GPU or candidate
stores, saved both samples to USB and returned to Ubuntu at 1% volume.
Offline USB integrity, one-shot consumption and the recovery payload
verified. GPU drain and device-side exclusion of firmware and display
proxy traffic remain unverified.

The next Air checkpoint covers the single-span adapter, the CPU alias guard
and the exact boot recipe and collector. It joins the already qualified
disabled-state graphics VT-d read/write drain to a bounded PCI bus-master
hold while keeping memory decode and the original Pipe A framebuffer live.
It checks the original plane and a new frame before returning the hold.
There is no GPU MMIO or GGTT store. The USB receipt distinguishes the PCI
and remapper boundary from on-chip cache, firmware and display-proxy
ownership. Shared main is `b062ba18`. Air6,1 PR 567 at `7bba5b3e`
continues independent Haswell vblank copy qualification.

Source `8ef9c467`, release `2102c2b6c12e803c`, completed the PCI and
remapper diagnostic in USB session `session-0006616301b989ce-00`.
PCI command readbacks were `0x00900007`, `0x00900003` and `0x00900007`
across the 2,754 µs PCI interval. Memory decode remained enabled. The
disabled graphics remapper completed a fresh global read/write drain in
738 µs. Its first poll acknowledged global completion, and the final IOTLB
value was `0x1203000000000000`. Pipe A advanced from frame 896 to 897 with
bus mastering disabled and the original framebuffer pinned.

Both requester samples agreed. The 749,641 µs loan retired the remapper
writer and all 2,048 survey aliases and verified the original backing and
all 1,536 slot 12352 translations again after PCI restoration. The trial
made zero GPU MMIO and GGTT stores, returned the loan, saved to USB and
returned automatically to Ubuntu at 1% volume. Offline USB integrity,
one-shot consumption and the recovery payload verified. The drain covers
prior `AT=00` requests that reached the graphics remapper. On-chip GPU
completion and a maintained firmware and display-proxy hold remain open.

The boot-owned retry starts at `50734b0f` with main `b062ba18` and Air6,1
PR 567 at `2ab96f2b` reviewed. Its first checkpoint is a named boot-driver
command range in the graphics-only window above the CPU aperture and below
Broadwell's 512 MiB ring address limit. The range registry, blitter image
builder and local fixtures must keep that loan tied to its original owner
and preserve the inherited framebuffer fence. The separate command window
cannot be used by an aperture-based publisher. The firmware's existing PTEs
remain protected, and native boot remains gated on an actual address-space
grant and a fresh on-chip completion witness.

The command-image fixture now checks slots 65536–65542
(`[0x10000000, 0x10007000)`) with the inherited display lease pinned.
It requires a live child of the named boot driver and derives the command
nonce from that loan's serial, independently of the reset epoch. The host
and Q35 fixtures refuse a copied or released loan, loss of the display
pin, a range crossing 512 MiB, a partial marker and a result from the
prior loan. The existing aperture publisher refuses this command image.

On the same Air under Ubuntu, i915 completed two fresh private blitter
markers, one dispatched through a ring batch. The latter verified all
4,096 result bytes, observed hardware context entry and completion, and
preserved Pipe A's live surface at `0x00b00000` with frame progress on
the same eDP CRTC. GAM and WiDi permissions remained open. This qualifies
the command and marker on Broadwell under an existing graphics owner.
The candidate SrvrOS GGTT interval still needs a live boot grant before
publication or command submission. Ubuntu remains the active OS at 1%
volume. No native trial was armed.

The live-grant follow-up starts at `5dd89031e` with main `b062ba18` and
Air6,1 PR 567 at `3e38dbb04` reviewed. It covers the seven Broadwell
command entries, the fresh blitter completion check and preservation of
the inherited framebuffer. It depends on the boot driver obtaining those
entries from firmware and retiring previous GPU access. The Air6,1
Haswell copy path is independent.

The saved GPU-only census found all 32 sampled entries at slot 65536
populated, covering the proposed seven command entries. Broadwell's
wireless-capture base uses GGTT address bits 31:12, so the CPU aperture
boundary supplies no requester exclusion. The earlier Air fuse and codec
checks still establish that both wireless capture routes were disabled
during those samples. The PCI/VT-d drain supplies no on-chip completion
receipt for the boot-owned range. The matched firmware driver exposes no
range handoff, and its full detach clears even the live framebuffer PTEs.
[Broadwell WD_SURF register, printed p. 1815](https://cdrdv2-public.intel.com/690789/intel-gfx-prm-osrc-bdw-vol-02c-commandreference-registers.pdf)

The blitter now checks the full 4 KiB result page immediately before
the descriptor trigger and again after the closing owner checks. It
matches the command nonce independently of the reset epoch. The host and
Q35 cases reject an unrelated word written before the trigger or during
the final completion callback and keep the mapping and display pinned.
The live hardware grant remains open, so Ubuntu stayed up at 1% volume
and no new USB session was created.

The seven-slot publication follow-up starts at `c1da33c96`, with main
`b062ba18`, Air6,1 `3e38dbb04` and Pro11,2 network work `44a6515a1`
reviewed. Scope is the Broadwell graphics-only transfer, existing blitter
queue and rollback, and the exact pre-reopen native census. The trial
depends on a live range grant, continuing requester exclusion and hardware
translation retirement. Preserve the original Pipe A backing throughout.

The new publisher binds slots 65536–65542 without a BAR2 mapping and
checks the posted invalidation, seven absolute PTEs and independent
translation evidence before BCS submission. It keeps the original display
pin through the nonce-bound marker, context completion and a second reset
that detaches the hardware status writer. It restores the seven original
words and checks translation retirement before returning the child loan.
All 59 Q35 cases passed, including stale translations during installation
and rollback and a missing marker after the queue advances. Each fault keeps
the exposed storage pinned. The native flash-drive collector can now decode
the exact read-only PTE census before and after PCI reopening. The Air
still needs a live provider for the range and translation evidence. The
automated native marker trial remains unarmed, with Ubuntu at 1% volume.

The live-provider follow-up starts at `50d7b6cf`, with main `ff941dfc`,
Air6,1 `f7295ce0` and Pro11,2 networking `8eb9cbc4` reviewed. It covers
the Air's exact boot-owned window, Broadwell's inherited-request retirement
boundary and the same Air's running i915 reference. The i915 reference can
qualify an address and a GPU command while Pipe A remains live. The native
provider must independently establish the continual range ownership.

Under Ubuntu on the same Air, all five engines produced new drain and
resume markers and the final render batch gathered the four peer markers.
Pipe A advanced during the held interval. In a separate comparison, i915
soft-pinned seven private PPGTT pages at `[0x10000000, 0x10007000)` and
completed two new blitter markers. Both result pages matched all 4,096
bytes. The second run kept framebuffer ID 93 and advanced eDP CRTC 52
from frame 223588 to 223589. The request for global GTT binding at the same
address failed with `EINVAL`, as expected for a full-PPGTT context. The
raw GGTT comparison could not run without host authentication. The
private comparison supplies no live grant for the inherited GGTT entries.
[i915 execbuffer validation](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/i915/gem/i915_gem_execbuffer.c#L475-L487)
· [Full-PPGTT context rules](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/i915/gem/i915_gem_execbuffer.c#L779-L790)

Stock i915's shutdown disables KMS and suspends GEM. A handoff from an
i915-owned device would require an explicit in-kernel transfer that keeps
scanout and the required mappings live. The normal render-node request
and shutdown path supply no such transfer. The boot-owned SrvrOS trial
still needs independently established retirement of inherited on-chip
accesses and sustained ownership of the seven GGTT slots. No native test
ran. Ubuntu remained at 1% volume and the USB workspace was untouched.
[i915 shutdown](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/i915/i915_driver.c#L882-L908)

The native takeover follow-up starts at `4d6d854e`, with main `ff941dfc`,
Air6,1 `a2140ed8` and Pro11,2 networking `817c359f` reviewed. Scope is the
seven-slot Broadwell publisher, its engine translation retirement path and
the VMM guard that pins the submission and TLB register aliases together.
Use the five documented self-clearing TLB controls under the same GPU
traffic block as the GGTT stores. The original Pipe A pin, independent
firmware and WiDi exclusion and fresh pipeline/L3 drain are prerequisites.

The graphics-only publisher now issues the five documented engine TLB
requests after the posted System Agent invalidation. It observes a fresh
self-clear for each request before submission and again after restoring
the originals. The rollback round belongs to the newer reset epoch that
detached the hardware status writer. The VMM audits and pins the BCS and
TLB writable UC aliases as a pair. A lost alias or pending invalidation
keeps the command backing and inherited framebuffer pinned. All 59 Q35
blitter cases passed, including pending engine requests at installation
and rollback. The host TLB and VMM guard suites passed with sanitizers.

This supplies the engine translation operation after a live drain. The
Air still has no verified provider for the initial drain and continuous
grant of slots 65536–65542, so its native marker trial remains unarmed.
Ubuntu remained at 1% volume and no new USB session was created.
[Broadwell engine TLB protocol](../intel-bdw-tlb-protocol.md)

The current Air7,2 milestone is the internal eDP desktop. From `65723b44`,
with shared main `69a88264` and Air6,1 `6bed46b7` reviewed, focus on the
CPU-rendered Pipe A flip. Establish ownership of the candidate scanout
buffers and their translations while keeping the original backing pinned.
The first native acceptance is a vertical-blank latch, frame progress and
primary CRC followed by a verified return to the original surface. The
seven-slot command publisher and wireless-display support are follow-ups.
[Internal-panel roadmap](../intel-tearfree-roadmap.md)

The Q35 internal-panel fixture now checks the 1,484-entry original mapping
throughout the 1440 × 900 round trip. It samples the alternate CPU image via
the modeled display translation cache and verifies the original CRC and PTEs
after the return at vblank. Stale install translations and wrong pixels fail
the candidate and still verify return. An uncertain return retains the pin.
The primary trial also stops if the powered link changes between captures.
The latest native span-drain receipt still only covers the remapper drain
with original scanout live. The exact second range still needs a boot-owned
mapping and an ordered native Pipe A adapter before a write-capable run.
[Primary flip qualification](../intel-bdw-primary-flip.md)

Next Air7,2 work block from `f69f288e` targets native publication of one
complete CPU-rendered second surface and an exact ordered Pipe A adapter.
Reuse the guarded boot reset, scanout range, and original framebuffer
lifetime. Verify the grant and both translations before arming; preserve
the original through CRC capture and rollback. Shared main `69a88264`
and the Air6,1 motion/presentation work through `be06338c` were reviewed.
The hardware checkpoint is the first vblank round trip at 1% volume with
USB evidence and the existing Ubuntu recovery path.

The full-surface path can now publish and restore an exact GPU-only GGTT
range through four privileged MMIO pages while leaving the original mapping
pinned. Q35 verified all 1,484 entries and the original/alternate/return
CRCs. The VMM fixture verifies the contiguous writer pin and retained failure.
The saved Air census found zero empty entries across all 1,048,576 slots.
The native owner must reclaim an already populated interval after taking
ownership of its inherited users. The boot owner and Pipe A adapter still
need to carry that grant through the complete flip; no one-shot was armed.
[GPU-only qualification](../intel-bdw-primary-flip.md#driver-owned-second-surface-on-air72)

From `26de052c`, qualify the Pipe A latch and return on the Air using
existing aliases of the pinned original backing. The trial owns the CPU
plane writer and temporarily reserves the second address, verifies the
complete alias vector, and leaves both framebuffer RAM and GGTT unchanged.
Shared main `69a88264` and Air6,1 `8ce04a22` were reviewed. This isolated
display test targets vblank and CRC behavior independently of writable
second-buffer ownership.

Release `b5a4987fa27d6a11` at `7501fe2f6` saved matching session
`session-000661659d83779e-00` and returned to Ubuntu with clean offline USB
integrity. The native diagnostic stopped at stage 5 before either vblank
flip or any plane, GGTT or pixel write. It released its temporary state.
The aperture admission used a two-page exclusion while read-only register
registration required a single-page guard. The retry uses the same active
guard for both, preserves the full exclusion, and records individual
admission checks in the USB receipt. Air7,2 owns the changes to the reserved
VMM guard, native alias adapter and receipt parser on PR 301. Main `69a88264`
and Air6,1 `8c6f45112` were checked for overlap.

The corrected release `b1c2e08c833390d0` at `df6ccdde1` completed the native
Pipe A round trip in USB session `session-000661664badb453-00`. The existing
GPU address `0x10000000` latched at frame 950 after arming at 949. The original
base latched at frame 957 after arming the return at 956. The original CRC
`0xf1b55c7c` changed to `0xb6a2f285` and returned to `0xf1b55c7c`. Seven full
vector checks verified the 1,484 alternate aliases and the inherited
translations including the fetch tail. The trial made zero PTE and pixel
writes, kept the original backing pinned through rollback, and released all
temporary state. It used the inherited first framebuffer page as alternate
backing. This proves the native panel latch and rollback with a distinct
image. A separately writable second buffer and desktop presentation remain
pending.

Both exact-stage QEMU paths and the VMM, primary flip and receipt fixtures
passed before boot. The startup collector matched the USB logs and verified
offline integrity. Review closed the run as `EDP_ALIAS_FLIP_COMPLETE`.
Ubuntu is active with the one-shot consumed. Recovery `9aa8dbf6fbda8252` is
still installed. The separate 6 MiB mapping at slot 12352 is the next
candidate for an independent buffer using existing translations. Its
read-only loan and remapper drain evidence must be joined to a live grant
covering on-chip accesses, firmware and other display readers before a CPU
writer is admitted.

The rendered-surface work block starts at `1444ff17` on main `69a88264`.
Air6,1 PR 567 at `dfdfd2da` covers the separate Haswell presentation path.
Air7,2 owns the Broadwell flip transaction and Q35 fixture for existing
slot 12352. Reuse the live scanout transfer, reserve the whole aperture
interval including padding, preserve the candidate pixels, and keep the
original framebuffer pinned through vblank rollback and reader retirement.
Native CPU writes depend on the same-boot device ownership provider.

The slot 12352 transaction passed all 405 host scanout cases and all 184
Q35 cases. Eleven new cases cover the rendered round trip, scope refusal,
translation drift, stale pixels, lost ownership and unsafe retirement.
The modeled success restores the original Pipe A CRC and all 6 MiB of saved
candidate pixels with the exact GGTT vector intact. Native firmware yield,
on-chip completion and cache visibility for this span are still open.
Ubuntu is active with the accepted alias-flip release and recovery installed.

The fallback work block starts at `ac34c941` on main `69a88264`.
Air6,1 PR 567 at `dfdfd2da` covers independent Haswell presentation.
Air7,2 owns the private backing diagnostic and receipt. Prepare the full
OS-owned X-tiled image and 128-page fetch tail before any device publication.
The pre-PCI-reopen provider still owns the subsequent driver-range grant,
device completion and reader retirement.

The private-backing fixture `c62a04017ebb0851` passed the exact-image Q35
save/return and missing-workspace tests. Both large allocations contained
1,484 pages. The CPU read back 3,040,256 words and flushed 190,016 cache lines
across the completed patterns. The guest returned with verified USB bytes
and clean exFAT. The missing workspace refused before allocation. Seven host
tests passed including a final fetch-tail byte corruption and version 1 log
replay. The staged kernel matches `c420603a` code. Its manifest names the
preceding `858c5d78` commit because the amendment changed only documentation.
Ubuntu remained active. Native publication still awaits a live GGTT grant.

Air7,2 PR 301 owns the mapped Broadwell flip's display-reader retirement
check on main `69a88264`. Air6,1 PR 567 covers independent Haswell
presentation. After Pipe A rollback, the mapped flip now holds the candidate
reader pin until the live owner confirms retirement of display reads and
prefetch. All 406 host transfer cases passed under ASan and UBSan, all 185
Q35 transfer cases passed, and the primary flip suite passed. The new case
restores the original CRC while a reported pending reader still prevents
GGTT rollback and backing release.

Intel documents fence-bound updates as flushing pending CPU aperture cycles.
This leaves earlier GT and display transactions outside that fence operation's
scope. The native grant still needs completion and requester exclusion for
the exact range. Ubuntu remained active with no new hardware run armed.
[Broadwell register reference, pp. 613–614](https://cdrdv2-public.intel.com/690789/intel-gfx-prm-osrc-bdw-vol-02c-commandreference-registers.pdf)

Air7,2 PR 301 owns the boot scratch-seed and driver-range transfer lifecycle
on main `69a88264`. Air6,1 PR 567 at `dfdfd2da` covers separate Haswell
presentation. Keep a range reserved after any possible scratch write, and
require seed completion from the same child loan before allowing transfers.
All 407 transfer cases passed under ASan and UBSan. Q35 passed 186 transfer,
32 takeover and 59 blitter cases. A sealed but unverified range refused both
direct loans and transfers, and another registered child could not confirm
the seed. The hardware grant and prior-access completion remain provider
prerequisites. Ubuntu stayed active and no hardware run was armed.

Ubuntu exposed AUX A for the connected internal eDP panel. Its DPCD revision
was `0x11` and the six bytes from `0x070` were zero. The panel advertises no
panel self-refresh, so panel-local refresh cannot provide an alternate path
for this unit. [DPCD capability definitions](https://github.com/torvalds/linux/blob/v6.12/include/drm/display/drm_dp.h#L333-L353)

The read-only Apple CoreEG2 image review found that GOP initialization
defaults to its CPU copy route if the `gop-mode` override is absent and the
software buffer allocates. The loaded GOP method dispatches through that
route or the Broadwell backend based on its instance flag. The variable was
absent in Ubuntu. This is consistent with the unchanged firmware blitter
sequence in `51daa3bdb7d9f457`; a normal GOP request is not evidence of a GPU
completion. This review called no GOP method and changed no firmware state.

Air7,2 PR 301 owns the one-page Broadwell GGTT store and its qualification
on main `69a88264`. Air6,1 PR 567 at `dfdfd2da` covers separate Haswell
presentation. Bind the aligned hardware store to the active boot-page
transaction, exact PTE and original CPU root's pinned MMIO writer. The
native provider must still supply the independent hardware traffic grant.

The next local checkpoint is the one-page CPU aperture reader. Air7,2 PR 301
owns the boot-page adapter, VMM exact-alias query and associated transfer
fixtures. Verify that the original root's frozen uncached BAR2 alias is
required for the baseline, private and restored marker reads. Keep native
staging gated on the independent hardware traffic grant.

The local marker reader now checks the exact physical page and virtual leaf
before reading both end words. Q35 passed all 191 transfer and 32 takeover
scenarios. The transfer fixture exercised loss of the BAR2 alias at baseline,
after bind, and after restoring the PTE. Baseline loss prevented the first
store. Later loss retained the backing and the inherited display pin.
The VMM guard suite checked the actual root and alias lifecycle separately.
All 412 host transfer cases passed under ASan and UBSan, and the boot-page
objects passed the native compiler's 2 KiB frame limit.
Native staging still needs the live grant, ordered invalidation and the
read-only BAR2 mapping under that grant. Ubuntu stayed running.

The next PR 301 checkpoint on main `69a88264` covers the Broadwell boot-page
invalidation protocol, its traffic-hold and display-takeover callers, the
pinned native register adapter and their local fixtures. Recheck the grant
before issuing and posting each invalidation, with the exact PTE and
framebuffer still pinned. The physical test remains gated on a native
provider for inherited access retirement and sustained requester exclusion.

The boot-page core now checks the grant separately before the forward and
rollback invalidation triggers and their posting reads. The native register
adapter verifies the exact stored PTE and both pinned BAR0 leaves before
accessing `0x101008`. Q35 passed all 196 transfer and 32 takeover scenarios.
Injected WiDi reopening between trigger and posting read on either leg
retained the range, both backings and the original framebuffer pin. The
restored PTE by itself could not release an unverified translation.
All 417 host transfer scenarios passed under ASan and UBSan. All four
modified diagnostics compiled with the native flags and 2 KiB frame limit.

The saved slot 16385 trace in `session-000661527aa07a8d-00` still showed
`0x8c001001` in both PTE samples, GAM reply `0x7f`, WiDi GO `0x1f`
and no fresh L3 acknowledgement. An actual sustained grant is still
required before staging a store. No candidate was installed or armed.

The next Air7,2 PR 301 checkpoint on main `69a88264` is an opt-in native
no-PTE-write test under the existing RC1e park request. Add the original
framebuffer and fetch-tail guard to each traffic observation, carry Pipe A
frame-counter endpoints beside the raw packets, and verify the receipt in
the collector. Keep the current clock limit and recovery path. A completed
run with open traffic is a failed drain test. Stop before the hardware reboot.

Physical release `85528f112a258eb7` on source `a0ab3d968` returned
automatically to Ubuntu. The collector verified the four USB logs from
`session-0006616f53627d5e-00`, including `park-timing.log`, and passed
the offline exFAT integrity check. The guest ran without audio and the
Ubuntu sink was verified at 1%.

The park diagnostic confirmed the original Pipe A control and programmed
and live surface at both ends of all ten observation packets. All 20
checks matched the backing at `0x8c001000` under the closed VMM guard
for all 1,484 pages, including the 128-page fetch tail. The frame counter
stayed at `0x38b` over these packets, so this run verifies the pin and
the observed plane state only. After PCI reopening, slot 16385 still
held `0x8c001001` and matched the pinned backing.

The pre-reset park request returned after 9,235 µs with zero held
samples. All eight polls reported GAM request `0xff`, reply `0x7f`,
WiDi GO `0x1f`, and L3 message `0`. The fresh engine mask was zero,
and no fresh L3 acknowledgement was observed. The RC1e controls were
restored, GPU PTE writes stayed at zero, and no native traffic or range
grant was issued. Keep the writable bind and rollback gated on a fresh
same-boot drain under sustained requester exclusion.

The next PR 301 block covers the Broadwell inherited-alias drain and bind
contract and its host/Q35 fixtures. The branch base is `4016abf0`; integration
main `69a88264` and Air6,1 Haswell PR 567 were reviewed. Require the same
explicit alias relinquishment and full inherited framebuffer extent for the
no-PTE-write trial and temporary bind as for permanent scratch seeding.
Distinguish early refusal from ownership loss after the hardware request.
Do not repeat the unchanged RC1e trial.

The borrowed-alias drain and temporary bind now require the provider to
maintain exclusive use of the exact slot with the full inherited framebuffer
and fetch tail pinned. The no-PTE-write path rechecks that proof through
traffic reopening. The writable child requires its own matching extent
proof before the first store and through verified rollback. A replacement
page in the fetch tail is refused before the traffic request. Lost alias
ownership after acquisition or during reopening retains the reservation and
display pin. Permanent scratch seeding still requires permanent yield.

All 424 host transfer scenarios passed with ASan and UBSan, as did all
203 Q35 transfer and 32 Q35 takeover scenarios. The new cases
cover a missing provider, a refused proof, a shortened extent, overlap with
the fetch tail, and loss of ownership during a hold, after the first store
or during reopening. Both modified objects compiled with the native
flags. Next connect a native provider that can independently demonstrate
requester exclusion and fresh engine/L3 completion on this Air. The
diagnostic changes alone do not supply those hardware facts. Ubuntu is
running at 1% volume and no new image is installed or armed.

The next PR 301 checkpoint starts at `f2d8a9ff5`; branch base
`4016abf0`, integration main `69a88264` and Haswell PR 567 were
reviewed. Extend the Air's slot 16385 observation across PCI reopening
to include all three pipes' primary, cursor and sprite registers, the
VGA/FBC/PSR controls, and the WiDi clock/translation vector. Bind the
measurements to the existing pinned framebuffer and sealed submission
ports under the original boot owner. This tests display-side reachability
after reopening before connecting a writable range. Scope is the optional
Broadwell boot-page sampler, its collector and the frozen flush recipe.

Release `371d1e731fa97a53` at `caa34eff7` saved
`session-000661709521a7f3-00` to USB and returned to Ubuntu. All four
saved files verified, and the offline exFAT and allocation checks passed.
The reader census completed in 1.300 ms in reset epoch 1, with 57 reads
and all six temporary aliases retired. Across PCI reopening, all three
pipe vectors, the VGA/FBC/PSR controls, the eDP route, and the WiDi
clock and translation state matched. Pipes B/C and the cursors and
sprites stayed disabled in the samples, and the sampled WiDi translation
validity and control words were zero.

Pipe A advanced one frame with its original control and surfaces unchanged.
Slot 16385 still held `0x8c001001`, and the guard closed over all 1,484
original framebuffer and fetch-tail pages. Both five-engine queue samples
matched. WiDi GO remained open at `0x1f`, and the test saw zero fresh
engine or L3 acknowledgements. GPU PTE writes and managed pages stayed
at zero. The result verifies reader state and pin preservation across
reopening. A native range grant still requires prior-traffic retirement
and sustained requester exclusion. Preparation completed in 240.882 ms
under the 250 ms diagnostic budget. The final USB log used 98,177 of
98,304 bytes. Ubuntu is at 1% volume with the one-shot consumed.

The next Air7,2 checkpoint starts at `715d8de67`. The branch base is
`4016abf0`; integration main `fdfbf169` and Haswell PR 567 at
`dfdfd2da` were reviewed. Add a no-PTE-write entry to the existing
dark-display takeover core and its host/Q35 fixtures. Exercise the same
reset and display recovery with one exact post-reset loan, require live
reader and requester proof both before and after panel recovery, and
verify that the original PTE survives. This checkpoint depends on the
native traffic-hold/reset provider before it can be tried on the Air.

The no-PTE-write entry now exercises the existing PCI function reset and
eDP recovery sequence in the joined fixture. It checks one unsealed range
loan and the original pinned framebuffer extent while dark and again
after both CRC windows, backlight and interrupt-mask restoration. It
checks the same original PTE with live scope checks on either side of each
read. A matching vacant or occupied alias completes with zero GGTT stores
and returns the loan. Failure after an accepted ownership check retains
the loan and display pin.

All 41 takeover cases passed on the host with ASan and UBSan and in the
Q35 guest. The nine added cases cover vacant and occupied entries, an
initial scope refusal, loss of reader exclusion, changed epochs in either
phase, a changed PTE and failed panel CRC. The changed object compiled
with the native flags. For the native trial the Air still needs a device
provider that can hold the GPM request, verify fresh engine and L3
acknowledgements, and preserve exclusion through decode closure and
recovery. The last native receipt saw open permissions and zero new ACKs.
Ubuntu remains at 1% volume with no new hardware image armed.

The first-bind follow-up starts at `e8aa68d78`. The device branch still
uses base `4016abf0`; integration main `fdfbf169` and Haswell PR 567 at
`dfdfd2da` were reviewed. Scope is Broadwell boot-slot admission, the
read-only PTE sampler and its receipt and fixtures. Reserve slot 16385
before PCI requester inhibition and GT reset, then match the baseline
PTE and the same reservation through reopening. This qualifies the
software ownership boundary. The device drain and platform producer
proofs are still needed before a scratch write.

The driver now claims slot 16385 before lowering PCI bus mastering,
samples it high/low/high under a read-only UC alias, and carries the
original reservation serial through guarded reset and reopening. The
version 5 receipt checks the first sample against the post-reset and
reopened values. A competitor is refused at the early claim. A lost
reservation stops the protected sequence, and a changed PTE across
reset defeats preservation even if the two later observations agree.
Aliases and related command-range observations must close before
the slot reservation can be returned.

All 49 flush tests, including the sanitizer cases, passed and the
native Broadwell flush image compiled. The previous Air v4 receipt
replayed identically through the updated collector. The i915 source
trace identifies an inherited-framebuffer VMA pin before GEM engine
initialization and a later explicit scratch reservation. The former
uses the existing framebuffer backing. The comparison supplies no
platform proof that slot 16385 can be rebound to unrelated RAM.
Ubuntu remains at 1% and no new hardware test is armed.
[i915 first-bind trace](../intel-tearfree-roadmap.md#boot-ownership-decision)

The next Air7,2 checkpoint starts at `7b16c27f3` on draft PR 301.
Integration main `fdfbf169` and Haswell PR 567 at `dfdfd2da` were reviewed.
Scope is the compositor presentation lease and VirtIO's connection to it.
Add a fixed-mode backend entry that can keep desktop writes in private
CPU staging while the inherited framebuffer stays available for console
recovery. Keep VirtIO's existing admission and mode switching. Qualify the
lease and the existing VM desktop path. Native registration still depends
on a boot range grant and verified hardware retirement and restoration.

Commit `69a0b0e9d` adds the boot-selected presentation backend. A fixed-mode
driver can use private CPU staging at the panel dimensions and advertise
fenced presentation without advertising mode switching. The host lease
fixture verifies that the inherited pixels stay untouched during staging,
clean fallback returns the staging, and unverified restoration retains the
lease and RAM. The presentation, VirtIO transport and compositor suites passed,
including ASan and UBSan for the lease fixture.

Both QEMU desktop suites passed with kernel SHA-256
`a97d20bd3048eee3d0292554544a2d48b8d69f2e5b7c6adcda36df409cb28297`.
VirtIO passed drag, scroll, console restoration, compositor and supervisor
termination, and reacquisition. A first run missed an interleaved startup
line on serial. The full rerun passed. The display-settings suite verified
mode apply, keep, three rollback routes and persisted selection after restart.

The native diagnostic's global display exclusion currently blocks both
inherited framebuffer and private staging writes. Separate the runtime
staging permission before registering a persistent Broadwell owner. The
second writable scanout still needs a same-boot range and retirement grant.
Ubuntu stayed at 1% volume and no new one-shot was armed.

The next Air7,2 PR 301 checkpoint starts at `851825162`. Integration main
`fdfbf169` and Haswell PR 567 at `dfdfd2da` were reviewed. Scope is the
console, graphics-syscall and presentation paths while a native driver holds
the original display exclusion, and the proof needed to admit one exact
writable second scanout extent. Bind private staging to the boot owner's
current display token and the compositor PID. Keep inherited writes excluded
and refuse hardware publication while the live range and retirement proof
is missing. Qualify the joined path locally before arming a physical test.

Commit `c29e6e51f` adds a fixed-mode staging permission tied to the boot
owner's pinned display token and the active compositor PID. The ordinary
framebuffer and text paths remain gated. Pixel, fill and scaled uploads use
the exact private buffer even while inherited output is excluded. Faulting
the display token within a frame callback retained the staging and refused
further work. A clean end released staging while keeping inherited writes
excluded until the device owner explicitly retired its gate.

The presentation and console fixtures passed on the host and in Q35. ASan
and UBSan passed both fixtures, and the graphics syscall suites passed host
checks. Q35 passed all 41 modeled takeover cases and 203 mapping and rollback
cases, including refusal with the saved Air traffic state. The full VirtIO
desktop smoke passed drag, scroll, console restore and both forced-exit
recoveries using kernel SHA-256
`e741bca4183f07e1e60a4eced721cb266a0440af4516188ef12ca0730535b2ef`.

The last physical receipt for `371d1e731fa97a53` still records slot 16385
aliasing the first pinned framebuffer page. Its request and reply were
`0x7fff/0x7f`, WiDi GO remained `0x1f`, and there were no fresh engine or L3
acknowledgements. The Air still needs a same-boot producer that establishes
prior-access retirement and maintained ownership over the whole writable
second-buffer extent. The Q35 provider exercises that contract with modeled
hardware state. The machine remained in Ubuntu at 1% with no new boot armed
or USB result created.

Air7,2 PR 301 continues from `9f31b0ccd` with integration main `fdfbf169`
and Haswell PR 567 at `dfdfd2da` reviewed. Scope is the boot range registry,
Broadwell scratch handoff and their bind and rollback fixtures. Require a seed
loan to cover the exact driver interval before it can authorize the interval.
Refuse a one-page seed for a larger range before requesting hardware control.
The original framebuffer pin stays in the transaction. Native staging still
depends on a live provider proving prior accesses have retired.

`ca2fb1818` records the exact extent at seal and checks it at confirmation,
borrowing and active transfer. A one-page scratch bind refuses an oversized
range before the traffic request. A transfer checks its original driver and
loan serial. If the extent changes or the loan is replaced after a store,
rollback refuses and the mapping, backing and original display pin are held.

Q35 passed all 209 mapping, 41 takeover and 59 blitter cases with kernel
SHA-256 `ad98a198540eedb3b86da90e71a300cedbe9c6090a67dbc6bc7afe3d15fe3ad5`.
The full scanout bind and rollback passed with the inherited translations
intact. The new partial seed cases performed no request, store or
invalidation. Both lost-scope cases retained the backing. All 430 host
transfer cases passed under ASan and UBSan.

The native EFI handoff still records zero grants. The last physical boot
preserved the original framebuffer but left requesters open and supplied no
fresh engine or L3 acknowledgement. Earlier access to the entire second
scanout extent therefore remains unverified. No new trial was armed. Ubuntu
remained active at 1% and the existing USB run stayed `DIAGNOSED`.

Air7,2 PR 301 continues from `84306d04e`. Main `fdfbf169` and the
independent Haswell PR 567 at `dfdfd2da` were reviewed. This checkpoint
covers the Broadwell held-traffic verifier shared by boot bind, FLR and
command publication. Qualify a fresh L3 pulse only after the media
reference and prefetch queues and GAM idle are sampled under the closed
hold. Keep the original display and exact range pinned and retain the
existing deadlines. The Air still needs a native producer for the hold.

`a6b928f52` brackets the L3 message with outstanding-reference, prefetch and
GAM-idle samples once the arbiter is closed. A pre-idle pulse cannot satisfy
acquisition. A later pulse can qualify after a fresh low sample in the idle
interval. The bind, FLR and command paths use that result. Repeated store
guards retain their existing queue checks and the 10 ms deadline. The RC6
observer keeps the same USB packet and remains observational.

All 49 native-adapter host tests passed, including receipt validation.
Q35 passed 212 mapping, 41 takeover and 59 blitter cases using kernel
SHA-256 `6478b56ae659332f779a2e9f9580a787ae600746ba06484e71f0297f746d0c72`.
The three new cases reject L3 pulses sampled before prefetch retirement or
GAM idle and accept a later pulse once both are idle. The dedicated Broadwell
flush kernel compiled locally. All 433 transfer cases passed under ASan and
UBSan.

Ubuntu still reports the GPU in D0 with `af_flr pm`. Linux's generic PCI
power reset sequences D3hot and D0. That capability supplies no observation
of outstanding Broadwell accesses. The current EFI handoff supplies no live
range grant, so no new hardware trial was armed. Ubuntu stayed at 1% volume.
[Linux PCI power reset](https://github.com/torvalds/linux/blob/v6.12/drivers/pci/pci.c#L4359-L4384)

Air7,2 PR 301 continues from `e6bfbd615` with main `fdfbf169` and Haswell
PR 567 `dfdfd2da` reviewed. This checkpoint covers the Broadwell boot
drain, its exact range loan and the Q35 fixtures. Exercise the complete
second-framebuffer translation vector under the same traffic ticket, with
the inherited framebuffer pinned throughout. Hardware testing requires a
native requester owner and a grant for the complete range.

The full-buffer drain borrows the existing 6 MiB span at GGTT slot 12352
and verifies its 1,536 PTEs and the 1,484 pinned original scanout pages
before the request, after fresh engine and L3 completion, and after
requester return. It keeps the original range loan and display pin through
all three checks. It performs no framebuffer or PTE stores and retains the
loan on uncertain drain or return. The two 10 ms windows are unchanged.

Commit `4d72d538a` passed all 226 Q35 mapping cases, including 14 new
full-buffer cases. The cases cover a short reservation, the captured Air
traffic state, missing or lost ownership, missing L3 completion, original
and candidate fetch-tail changes, an expired hold and a replaced loan.
All 41 host eDP cases and 447 transfer cases passed. The transfer cases
also passed under ASan and UBSan.

The last USB receipt, `371d1e731fa97a53`, still shows the original scanout
pinned, open GPU requesters and zero grants in the EFI handoff. The
full-buffer verifier still needs a native owner able to request and hold
GPU retirement and keep firmware and proxy access to the candidate
excluded. Ubuntu stayed active at 1% and no new run was armed or saved.

The guarded store passed all 188 Q35 transfer cases and all 32 takeover
cases, including loss of the MMIO pin before the first store and during
rollback. All 409 host transfer cases passed under ASan and UBSan. The host
eDP suite passed. Both C objects compile with
the native kernel flags and 2 KiB frame limit. The modeled Q35 transfer
checks the exact store path. The writable native image still needs the
live grant before it can enter exact-stage persistence and return testing.

The installed and banked `9aa8dbf6fbda8252` recovery payloads both match
all six known-good hashes. The workspace UUID matches the unit and its
offline exFAT check passed. Ubuntu remains the GRUB default with the
one-shot empty and audio at 1%. No candidate was installed or armed.

Release `7508b67b55c47747` returned to GRUB on the Air. The offline USB
check passed and found zero new sessions. The same release failed to reach
SrvrOS in OVMF using this Air's installed Ubuntu shim and GRUB. The repaired
GRUB entry runs the EFI probe, then chainloads the same Limine binary used by
recovery. With the Ubuntu binaries the guest recovered all 19 EFI pages,
saved the report and restarted.

Physical retry `7878ec2039051e30` reached SrvrOS and saved session
`session-000660f87d2503b3-00`. Ubuntu verified a clean unmount and zero
allocation errors. The kernel recorded `intel-efi-boot: imported=0 backing=0`.
The framebuffer snapshot was preserved. Admission stopped before GT wake or
any GPU page-table write. All seven command slots had zero observations. This
confirms the direct GRUB boot repair. The EFI handoff prerequisite failed.

Physical release `7ad8a1e15a360b58`, session `session-000660f90e1a5366-00`,
located the failure. The matching ESP receipt records probe entry and capture
state 2, step 6. The helper sampled all seven translations twice and matched
the active framebuffer. Locating the EFI ACPI table protocol then returned
`EFI_NOT_FOUND` (`0x800000000000000e`) before allocation or publication.
GRUB recorded `start-failed` and successfully booted SrvrOS. The kernel saw
17 ACPI tables and zero OEMG records. The original framebuffer was preserved,
GPU PTE writes remained zero and the offline USB check passed. The missing
protocol QEMU case reproduced this sequence.

Release `4ee4688f2965deff`, session `session-000660f99ec3d386-00`, physically
verified the EFI configuration-table handoff. GRUB returned from the helper.
SrvrOS imported all seven original PTEs at slots 11744–11750 and verified all
19 reserved pages at `0x8aced000`. One EFI driver had the PCI controller open,
with firmware file GUID `0cb4e51b-a3ca-4afe-b5b6-cb387ed1aee3`. The three
command-slot samples agreed across GT reset and PCI reopening. The diagnostic
retired all seven temporary mappings and returned the backing reservation.
The original display was preserved, GPU PTE writes and device grants stayed
at zero, and Ubuntu verified a clean USB volume. Four release-bound Q35
boots covered save/return, missing workspace, and the configuration-table
fallback with both the production helper and a seven-word test fixture.

Release `ec83b32f33ae4388` on source `f633b954`, session
`session-000660fb262080ec-00`, verified the CPU mapping loan for the blitter
registers at BAR0+0x22000 on the Air. With PCI bus mastering off and four peer
ports protected, SrvrOS acquired the loan, read HWS_PGA = 0 and
HWSTAM = 0xffffffff, and returned it. Both queue samples matched across
PCI reopening. All five register mappings were restored. SrvrOS verified
19 reserved EFI pages, retained the seven original translations at slots
11744–11750, released the temporary mappings and preserved the original
display. Ubuntu verified the saved session and clean USB return.

The four sampled windows showed idle GPU memory arbitration and empty media
queues. None showed a device-wide traffic block or a fresh flush acknowledgement.
The diagnostic issued zero GPU page-table writes and submitted zero commands.
Preparation took 207 ms and the GT sequence took 344 ms, within the diagnostic
limits but above the original timing targets.

The Air reset census and command driver now share a VMM check for the four
non-blitter submission ports. The driver checks their write protection before
each blitter descriptor store. The host fixture withheld the fourth word when
a competing port became writable after the third and retained all seven pages.
All 53 blitter cases passed on the host and in the SrvrOS Q35 guest. The
native adapter suite also rejected loss of each of the four ports on either
side of PCI bus-master reopening. The release above exercised the successful
protection and restoration path on hardware.

The host and Q35 command tests now cover loss of the device or WiDi lease on
the final clock read before submission. In both cases the driver withheld the
fourth word and retained the seven command mappings. The driver also checks
both WiDi translation-valid registers after publication and rollback. On this Air
under Ubuntu/i915, three blitter requests each verified 4,096 bytes. All six
boundary samples showed zero valid vectors and zero WTCR with WiDi GO open.
An earlier attempt stopped at the baseline because the compositor had a pending
flip. The completed comparisons preserved the active primary surface within
each run. Raw comparisons and regression logs are in `build/air-trigger-leases/`.

The Air's read-only BIOS MTD identified the PCI-bound firmware file above as
the **Broadwell EG2 Graphics Driver**. Its PE subsystem is EFI boot-service
driver (11). The private device protocol GUID on that PCI handle,
`53cfeb0d-9b9e-4d0a-90b6-024a79906a58`, also occurs in the CoreEG2 image,
file `4ddeafa4-f480-4b9d-889b-1e3ae6605bd6`. CoreEG2 contains the standard
GOP GUID as well.

On the Air, release `0aa8d40a0735e90d` at `3b9095f5` verified that
**CoreEG2 had the Broadwell driver's private protocol open**. Of eight open
records, one was BY_DRIVER and resolved to the CoreEG2 firmware file, six
were BY_CHILD_CONTROLLER, and none requested exclusive access. The probe
left both drivers attached. Session `session-000660fd04cfe476-00` confirmed
the seven inherited entries at slots 11744–11750, all 19 reserved pages,
the original framebuffer and a clean USB return to Ubuntu.

All four samples still permitted GPU traffic (mask `0x5f`). The driver
observed zero fresh engine or L3 flush acknowledgements and submitted no
command.

Release `4424637c0edb47cd` at `42a6fd03` completed the direct child check
on the Air. Session `session-000660fd9968899a-00` found six child records
and zero child handles exposing the Graphics Output Protocol (GOP). The
global GOP search still found the active 5,529,600-byte framebuffer at
`0xb0000000`. Pipe A and all seven translations were preserved across the
query, all 19 reserved pages verified, and Ubuntu found the USB volume clean.

Ubuntu identifies the connected eDP panel as `IGPU.DD1F`. On this unit the
76-byte EFI `ConOut` path passes through PCI device 2, function 0, then two
vendor messaging nodes. The path has no ACPI display-address node. Its
FNV-1a 64-bit hash including the end node is `a9167657801a6afb`.

Release `f4e57e160cd7022a` at `8ad1c753` traced the console and all six
EG2 children between two Pipe A snapshots. In physical session
`session-000660fe2599690c-00`, two GOP handles exposed the active framebuffer.
One was the system console handle and had no device path. The other's four
nodes matched the boot-time `ConOut` path byte for byte. Child 0 supplied
its first three nodes. The active path continued one vendor node beyond it.
Children 1 through 5 shared the two-node PCI prefix and diverged at the
third node. Child numbers refer to this boot's open-record order.

The original framebuffer remained active at `0xb0000000`, all seven
translations matched, all 19 reserved pages verified, and the USB volume
returned clean. All four samples still allowed GPU traffic and none showed
a fresh engine or L3 flush acknowledgement. The display handoff can now
identify the branch to preserve by matching the active GOP and console paths.

Release `57ccbd10d68e0d48` at `989ebe3f`, session
`session-000660ff0a10772f-00`, verified that selection on the Air. EFI
matched the four-node GOP path to the console and selected its unique
three-node EG2 ancestor out of six children. The kernel admitted GT preparation
with token `0xf85dfc5100000201`. Ubuntu independently reproduced the token
from the saved device paths. Pipe A kept its original framebuffer, the seven
command-slot translations matched across three observations, and all 19
reserved pages verified. The session returned with zero USB allocation errors.

The five samples taken immediately after each engine prepared all saw the
same request (`0xff`) and arbiter reply (`0x7f`) at both ends of the sample.
The permitted-client mask was `0x5f`, WiDi reported `0x1f`, and L3 reported
zero each time. Engine status changed during preparation, but none of the five
samples recorded a fresh flush acknowledgement. SrvrOS submitted no blitter
command. The next prerequisite is for the traffic owner to withdraw the GO
requests while preserving this display branch, then verify closure and fresh
engine and L3 acknowledgements before publishing command pages.

Release `9a95e69f4ea72e97` at `4b385108`, physical session
`session-000660ffcddd5548-00`, isolated the blitter's contribution. One
masked Stop Ring write changed BCS_MI_MODE from `0x200` to `0x300` on the
idle, disabled ring. It still read `0x300` immediately before the first GT
reset and returned to `0x200` after reset. Immediately after the stop and
again after each of the five engine preparations, both request reads were
`0xff`, both arbiter reads were `0x7f`, WiDi was `0x1f` and L3 was zero.
All six samples lacked a fresh engine or L3 flush acknowledgement.

Pipe A kept its original framebuffer, the seven command-slot translations
matched and the kernel verified all 19 EFI-reserved pages. The guest completed and
Ubuntu found zero USB allocation errors. Preparation took 211 ms and GT
ownership lasted 348 ms, both within this diagnostic's timing limits.
The driver can now stop the blitter parser. With global GO still asserted,
the device-wide drain and independent WiDi exclusion remain prerequisites
for replacing the seven mappings and issuing the first native command.

Release `77a7fbfaab1db2dd` at `fb582f40`, session
`session-0006610072e95c7a-00`, sampled the original Pipe A surface and
always-on GT power registers twice before forcewake acquisition and twice
after release. Both pairs had a 2 ms gap between read windows. All four
samples showed RC0 (`0x40800000`), a clear forcewake acknowledgement and
the same RC6 residency count (1,582,670 ticks). The programmed and live
surface matched EFI throughout the samples. The blitter stop verified,
all 19 EFI-reserved pages verified, and the USB allocation check passed.
All six powered observations still showed GO open and no fresh engine or
L3 flush acknowledgement.

In a separate Ubuntu/i915 comparison on this Air, 14 of 19 trials with
matching panel surfaces showed RC6 and a clear forcewake acknowledgement
about 2 ms after release. All 20 acquisitions showed RC0. SrvrOS sampled
after GT release while the display-audio owner was still held. The Linux
manual park sequence disables hardware timers before writing the RC6 target.
[i915 RC6 park and unpark](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/i915/gt/intel_rc6.c#L681-L718)

Release `380e9dc159c30a3d` at `ee3b159b`, session
`session-000661023c32d543-00`, completed all eight active-panel samples.
RC6 residency stayed at 1,527,378 ticks. After forcewake release, the
measured idle interval with display audio held was 22.723 ms. After display
audio released, the intervals were 20.005 ms and 102.713 ms. Forcewake ACK
was clear at both ends of each read, and every programmed and live surface
matched the EFI panel. The blitter stop verified, all seven original
translations matched and all 19 EFI pages verified. Ubuntu collected the
completed session and the offline exFAT check found zero allocation errors.
The engine and L3 flush observations still lacked a fresh acknowledgement.

After return, the Ubuntu i915 residency counter on this Air advanced by
723, 626 and 779 ms across three successive one-second intervals. For the
next comparison, the Gen8 i915 initialization supplies concrete reference
settings for the per-engine idle limit, GT idle hysteresis, evaluation interval,
wake-rate limit and sleep register. The inherited 625-tick threshold already
matches that reference.
[Gen8 RC6 initialization](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/i915/gt/intel_rc6.c#L216-L236)

The Ubuntu installer now recognizes completed EFI traces with appended GOP
paths. It validates the existing trace before copying the next release. The
installer suite and a replay of this Air's 1,014-byte trace cover the repair.

Current scope is the Broadwell blitter handoff between GGTT publication and
first submission. It depends on the original display exclusion, the seven-page
transfer, and independent WiDi exclusion when global GO reopens. The native reset
owner binds the captured wireless routes and their VMM guard to these
seven pages. The command driver now checks distinct engine and L3 flush
acknowledgements for acquisition and rollback. The driver suite includes an uncertain release after
all seven original translations were restored. Three i915 comparisons kept
Pipe A on its original surface. Each saw a gated WiDi clock and open WiDi GO
together. The Air still needs a hardware owner for the GPM request and the
independent WiDi hold. [Register evidence and test](../intel-bdw-bcs-flush.md#command-submission-while-widi-stays-excluded)

The Air7,2 flush diagnostic now starts before Limine. Its EFI loader records
the graphics controller's protocols and bound driver identities when firmware
exposes them. It captures slots 11744–11750 twice against the active GOP
framebuffer and reserves 19 pages for the command image and page tables.
SrvrOS checks the EFI record, page contents, original panel and seven mappings
before using the reservation. The backing stays reserved across reset and
PCI reopening and returns to the boot reservation on clean retirement.

The host suite passed all 23 tests. The first OVMF trial recovered all 19 pages.
The Air now has physical evidence for kernel import of the driver inventory,
raw translations and backing reservation.
The first native command still depends on a device-wide drain and
an independent WiDi hold. [EFI handoff](../intel-bdw-bcs-flush.md#efi-handoff-on-the-air72)

The blitter can promote that exact reservation when the original owner
supplies live DMA, cache and reader assurances. It then installs seven PTEs,
invalidates the GGTT and reads a distinct temporary marker through each
aperture page before allowing the first submission. On this Air under
Ubuntu/i915, all seven markers and restored words matched in three runs.
The original eDP CRTC advanced in each run. SrvrOS still needs the native
device exclusion and drain required to promote the reservation. The most
recent physical reset report recorded WiDi at `0x1f` and L3 at zero.
Hardware acceptance of the new SrvrOS path remains pending.
[Command-page handoff and qualification](../intel-bdw-bcs-flush.md#seven-page-command-handoff)

The Air driver can now initialize a cold blitter queue under its own full GT
reset. It takes the original submission port on loan, installs the private
status page, initializes both completion cursors, and posts the first command.
The owner keeps the port and mappings pinned after command retirement.
Rollback requires the next full reset on the same device, an idle queue, a
detached status page and an independent reader drain.

All 33 driver cases passed on the host and in the SrvrOS Q35 guest.
The same cases passed under the host address and undefined-behavior
sanitizers. Changing the reset epoch after the first PTE was restored
prevented the second store and held the FIFO and backing for recovery.
Raw results are in `build/air-cold-queue/`.

The last physical reset capture recorded an idle blitter with MI_MODE
`0x200`, BLT_MODE zero and execution-list status one on both sides of PCI
bus-master reopening. The new initialization and rollback still need physical
qualification. The Air6,1 and Pro11,2 paths are independent.
[Cold queue lifetime](../intel-bdw-bcs-flush.md#cold-entry-after-a-full-gt-reset)

The Broadwell blitter driver now prepares a standalone request for the Air.
The kernel mapping path takes a transferred GPU interval, installs seven
global entries, selects the request’s engine status page and posts the
context descriptor. It waits for a fresh completion for that context, checks
both result cache lines and all padding, restores the original status page
and returns the original translations. A lost completion keeps the DMA
allocation and address interval pinned.

All 18 driver cases passed on the host and in a SrvrOS Q35 guest with modeled
registers. These include exact rollback of all seven entries, refusal of a
pre-existing GPU alias, and retaining the mapping when completion is lost.
The host cases also passed with address and undefined-behavior sanitizers.
Local build, guest and hardware comparison logs are in `build/air-first-marker/`.

On the Air under Ubuntu/i915, three paired runs executed both the direct
batch and its SrvrOS ring dispatch instructions. All six verified 4,096 bytes
and advanced the original eDP CRTC. A separate read-only device comparison
captured three fresh blitter context completions. The status-buffer write
cursor advanced by two each time, including a wrap from slot 5 to slot 1.
The native submission diagnostic uses the new image builder. The new cold
entry can initialize the blitter once the device owner transfers the command interval. The original panel and slot
12291 remain under their existing owners.
[Driver and qualification procedure](../intel-bdw-bcs-flush.md#first-native-blitter-request)

The Air executed the new SrvrOS render batch under Ubuntu/i915. RCS copied
the complete 64-bit post-flush markers from BCS, both video engines and VECS
before publishing its final PIPE_CONTROL marker. Three consecutive trials
checked those four values before replacing slot 12291, after replacement and
after exact rollback. Five competing requests stayed pending at all three
checkpoints and completed after release. Slot 8704 and the programmed/live
surface were preserved. The panel advanced and all 1,024 original words
were verified on each return.

At the held checkpoints GAM request/reply read `0xff/0x7f`, WiDi read `0x1f`,
and the L3 message read zero. These results establish visibility of the
sampled cache lines with i915 owning the contexts and mappings. Cold-boot
device exclusion and native submission still precede the first SrvrOS slot
write. An initial comparator run rejected the post-release render value
because it compared against the initial data word. The corrected comparison
uses the complement of the request’s marker. Raw runs are in
`build/air-gpu-peer-markers/`.
[Private command image and hardware comparison](../intel-bdw-bcs-flush.md#private-command-pages-on-broadwell)

The shared Broadwell writer now checks the WiDi reset-flow acknowledgement
during acquisition, both changes to slot 12291, and release. All 42 Q35
owned-page cases passed, including six new reset-flow faults. On this Air under
Ubuntu/i915, five competing GPU requests stayed pending through replacement
and rollback, then all five completed. The original PTE and all 1,024 words
returned, the protected slot 8704 stayed intact, and eDP advanced.

In the separate five-engine hold trace, all 560 register sweeps saw WiDi GO
open and both reset-ack samples clear. The held interval contained 443 sweeps
with a maximum sampling gap of 35 µs. The four rollback checkpoints also had
WiDi GO open. The i915 result validates rebind under an established driver
owner. SrvrOS still needs a native device-side handoff before its first store.
Raw host logs and the Q35 output are in `build/air-widi-reset-flow/`.

Release `7aa6d9b2ca48e720` (source `937b8a24`, session
`session-000660ec70119182-00`) held all five CPU submission-register pages
read-only while PCI bus mastering reopened. Both 46-word queue snapshots
matched. Slot 12291 read back as `0x8f004001`, with zero GPU page-table writes.
The driver restored write access to all five pages and returned the reservation.
The original panel stayed active. Preparation and final return took 197.850 ms
against the 250 ms limit.

The frozen manifest expected reopened-slot receipt v2 while this image emitted
v3. A collection-only review checked the version against the staged source,
recollected the same USB session, verified the original snapshot and raw hashes,
and closed the diagnostic as `DIAGNOSED`. Both offline exFAT checks passed.
All four observations still lacked a fresh engine/L3 flush acknowledgement or
device-side WiDi exclusion. These remain prerequisites for the slot write trial.

Release `3221b5025d194aa1` (source `6782d5c0`, session
`session-000660ebf03315b7-00`) completed preparation and the final return in
191.927 ms on the Air, leaving 58.073 ms under the existing 250 ms limit.
Both runs performed 1,206 guards. After segmenting the firmware identity check,
total framebuffer/endpoint validation fell from 87.095 to 33.427 ms. CPU cache
validation took 57.185 ms, compared with 57.401 ms previously. The workflow
closed as `DIAGNOSED` with the matching exit report and a clean offline exFAT
check.

The original display stayed active. Both 46-word queue/context samples for the
five engines matched across PCI bus-master reopening. The independent slot
12291 reservation returned with its original PTE `0x8f004001` and zero PTE
writes. The CPU-side WiDi programming guard closed. Device-side WiDi exclusion
and fresh engine/L3 flush acknowledgements remain prerequisites for replacing
the entry and exercising rollback.

Release `f1d4509e69f7f50a` (source `6a0ce5be`, session
`session-000660eb6b5b1fca-00`) matched all 46 engine and context words
before and after PCI bus-master reopening to the same post-reset sample.
The slot 12291 PTE read back as `0x8f004001`. The driver released the
reservation and WiDi programming guard with zero PTE writes. All four
engine and L3 observations lacked a fresh flush acknowledgement.

The run was rejected at the final timing check after returning the GT
borrow. The clock was at 248.600 ms entering the return and 251.782 ms
at the failing check against the 250 ms preparation limit. The exit log
was collected and the offline USB integrity check passed. Across 1,206
guard calls, framebuffer/endpoint validation consumed 87.095 ms and CPU
cache validation consumed 57.401 ms. These are full-run totals.

Release `31cf9ad2837cdcb6` (source `b7ce1048`, session
`session-000660eaf9bfabb7-00`) held all three WiDi programming pages
and the slot 12291 reservation across GT reset and PCI requester reopening.
The original display remained active. After bus mastering reopened, three
reads confirmed the original PTE `0x8f004001`. SrvrOS issued zero PTE
writes and returned the reservation. The exit report and offline USB
integrity checks passed.

Video and audio producers were disabled, but the device-side WiDi window
read `0x1f` and reset flow read zero in all four samples. There was no
fresh engine acknowledgment or L3 flush acknowledgment. Replacing and
restoring this entry on hardware still requires a native submission path
that retires inherited accesses and holds device-side exclusion through rollback.
[Trial and receipt](../device-workflow.md)

On Ubuntu/i915, four trials on this Air held a blitter request for a private
GPU address. An independent render request completed, while a competing
submission for that same address waited inside the kernel. Releasing the
first request allowed the second binding to complete. Both backing pages
contained their expected results and the original eDP frame count advanced
in each run. The address belonged to the process's private page table.

SrvrOS now pins the candidate's published range through the return flip
and original-image CRC check. The Q35 fixture exercises successful return,
wrong candidate pixels with clean return, and an uncertain return that keeps
the mapping pinned. The remaining native dependency is a cold-boot owner
that can retire inherited accesses and exclude every user of slot 12291,
including WiDi, through rollback.
[Mapping lifetime and first native ownership](../intel-bdw-primary-flip.md#mapping-lifetime-and-first-native-ownership)

Release `51a95ee689defdf0` (source `88767a7e`, session
`session-000660ea03769bd3-00`) found all 53,760 eligible entries in the
CPU-visible aperture occupied. Immediately above BAR2, all 1,484 entries
starting at slot 65536 read `0x8c001001` on both passes. The independent
display-backing capture identifies physical page `0x8c001000` as the first
page of the active boot framebuffer. Writing pixels through any of those
GPU addresses would therefore alias the same live page.

The allocator left the candidate unclaimed and issued zero PTE writes.
The original Pipe A frame counter advanced from 1160 to 1165. Ubuntu
collected the matching session and the offline exFAT check passed.
Further progress on rebinding slot 12291 requires control of new GPU
requests, fresh engine and L3 completion evidence, and WiDi exclusion
through rollback. This read-only trial exercised none of those operations.

## Driver-owned one-page trial

The slot 12291 verifier now samples GAM request and response on both sides
of each acquisition poll. It credits a fresh L3 flush acknowledgement only
when all six clients are closed throughout those observations. In the Q35
guest, a pulse before WiDi closed previously admitted a PTE write. The
corrected writer refused that sequence, a pulse that stayed high through
closure, a late WiDi response and a reopening during acquisition. A new pulse
after closure allowed replacement and rollback. All 33 one-page cases passed.

On the reference Air, the live Intel OpRegion is version 2.0 with mailbox mask
`0x1f`. The DSDT's IGPU device-specific method handles the Apple `hda-gfx`
property. The eleven loaded SSDTs examined on Ubuntu contained no additional
IGPU or GFX0 scope. These interfaces provided no identified callable GAM hold.
Broadwell's WiDi TLB invalidate at `0x4278` also requires an already-drained
pipeline. The hardware slot-write trial remains pending a driver-controlled
request that can stay asserted through both invalidations.
[Intel Broadwell register reference, pp. 587–592, 859 and 1823](https://cdrdv2-public.intel.com/690789/intel-gfx-prm-osrc-bdw-vol-02c-commandreference-registers.pdf)

Three Air7,2 acquisition-only runs under Ubuntu/i915 parked and released all
five queues and verified the five scratch markers. Across 4,086 register sweeps
the GAM request/response stayed at `0xff/0x7f`. WiDi remained permitted and
no engine flush or L3 block acknowledgement was sampled. Each run observed an
advancing eDP frame counter and preserved the primary surface and both PTEs.
Maximum gaps across the three traces were 54 µs during acquisition, 67 µs
during the hold and 33 µs during release. Shorter pulses remain unresolved.

On the Air, SrvrOS release `5a6a18d4a1777ca7` (source `a4e4085e`,
session `session-000660e9697155cb-00`) completed the five-engine prepare,
hold and cancellation sequence in 93.015 ms with PCI bus mastering enabled.
All five controls went from 0 to 3, stayed at 3 for both held snapshots, then
returned to 0. The GAM request read `0xff` on both sides of every snapshot.
All six clients, including WiDi, still had permission at those observations.
Engine preparation alone therefore cannot authorize a write to slot 12291.
This run measured the GAM request and engine controls. It did not measure
L3 acknowledgements. Both display snapshots matched, the driver issued zero
reset or PTE writes, and the returned USB session passed the offline check.

On November 22 the i915 comparison queued one independent request on each of
the five engines while two lower-priority contexts held the queues. The kernel
reported priorities −1023, −1023 and 0. None of the five scratch markers or
fences completed before replacement, after replacement or after rollback of
slot 12291. All five then completed after release. All 1,024 original words
returned, slot 8704 retained its PTE, and eDP CRTC 52 advanced from 126288 to
126289. At each checkpoint GAM request/response were `0xff/0x7f`, WiDi was
`0x1f` and the L3 message was zero. Queue exclusion worked under i915 while
the power manager still allowed traffic. Two attempts with 40 MiB allocations
were rejected when i915 placed the replacement across slot 8704. The completed
priority-readback trial used 16 MiB allocations on the text VT.

The SrvrOS hardware-window command mapper now claims the same blitter submit
port as the one-page writer. Both sample the arbiter on either side of engine
and L3 checks. The Q35 guest passed 28 one-page cases, including rejection of
the permissive Air sample and retention of the private page if the block opens
during rollback. The native slot-write trial still needs a device-side owner
that closes all six clients and witnesses fresh replies with the panel active.
[One-page qualification](../intel-bdw-primary-flip.md)

Release `6c37f322e69fefa6` (source `f34f8a09`, session
`session-000660e88ddc04f8-00`) held a private 4 KiB page and the blitter
submit port through GT reset and PCI bus-master reopening. All 512 marker
words in the page at `0xc47000` passed all three checks. The proposed PTE for
slot 12291 was `0xc47001`. Both 132-entry hardware snapshots retained the
original `0x8f004001` there and `0x8e201001` at slot 8704. The primary
display registers matched the original capture. After verified reopening
the driver released both reservations, the page and the submit port.

The guest made zero PTE writes. All four GPU samples saw the client mask
at `0x5f`, with zero engine or L3 flush acknowledgements. The next physical
milestone is to demonstrate the device-side traffic block and fresh flush
acknowledgements before installing and rolling back the private translation.
The Ubuntu collector initially rejected the v4 range vector because it
counted the three independent-slot entries in the primary footprint.
Collector `a5d0343f` separates those entries and checks the full vector length.
Replay of the original USB session completed with offline integrity verified.
Preparation took 239.991 ms within the 250 ms diagnostic budget. Preparation,
GT and HDA exceeded their original timing targets.

On PR 301 the Broadwell blitter submitter and one-page GGTT writer now share
a CPU-side claim on the submit port. An incomplete descriptor keeps the port
claimed. The page writer holds it through rollback and device reopening. The
host queue tests passed under all three timing policies, and all 25 Q35
one-page scenarios passed. [Blitter submission protocol](../intel-bdw-bcs-submit.md)

On November 22 the Ubuntu i915 comparison on this Air observed blitter status
`0x00054032` and context `0x20` at all three held checkpoints. Five engine
receipts preceded the final render flush. Slot 12291 changed and returned to
its original PTE, slot 8704 stayed protected, and the original panel advanced
from frame 68718 to 68721. All five engines resumed. An earlier attempt
refused an overlapping i915 allocation before the held trial. Both attempts
returned to the original VT. For native command submission the cold-boot driver
still needs GPU-visible private ring, context, status and completion storage
and an independent device-side drain covering cache and display readers.

Release `418d18e891298e1b` (source `f72b78e2`, session
`session-000660e7c9767b13-00`) held both GGTT reservations through PCI
bus-master inhibit, five-engine preparation, GT reset, translation maintenance
and verified requester reopening. Both reservations returned. The two 132-entry
samples matched, including slot 8704 (`0x8e201001`) and slots 12290–12292
(`0x8f003001`, `0x8f004001`, `0x8f005001`). The original primary surface
passed preservation checks. The run made zero PTE writes and the USB report
passed offline integrity verification.

In all four samples the GPU reported idle with client mask `0x5f` still
allowed. The five engine flush acknowledgement bits and the L3 flush
acknowledgement stayed clear. This closes the reservation-lifetime trial.
The one-page replacement still needs a native submission owner that can
block new work and demonstrate completion through rollback. Preparation
took 240.784 ms under the 250 ms diagnostic budget. The preparation, GT
and HDA intervals exceeded their original timing budgets.

The shared scanout publisher and Broadwell one-page writer on PR 301 now
hold the address and backing RAM until the device reopens after rollback.
The Q35 guest checks slot 12291 changing before release and during reopening,
plus a timeout or a lost transfer owner during release. Each fault leaves the address quarantined and
the RAM pinned. The physical write still requires a native traffic provider.

Release `7f7c88c0fa69ae38` (source `389a992d`, session
`session-000660e6b02f39c7-00`) completed the read-only slot 12291 trial.
Both samples showed wireless video fused off and wireless audio disabled
on the powered codec `0x80862808`. Pipe A kept its primary surface and
advanced from frame 1085 to 1086. All 52 display register comparisons
matched. Slot 12291 retained `0x8f004001`, both neighbours were preserved
and slot 8704 retained `0x8e201001`. All 94 temporary mappings retired.
The saved USB session passed offline integrity checks. Firmware transfer is
an unimplemented prerequisite in this read-only image. Native replacement
and rollback still require a driver-held traffic block and fresh engine
and L3 acknowledgements. This trial made zero GPU page-table writes.

Release `163e5b4eb7ce6403` (source `2b9d307e`, session
`session-000660e6539eafa9-00`) qualified CPU-side display-reader exclusion
on the Air. The VMM held the Pipe B and C programming pages through return
of slot 12291. All 52 register comparisons matched. Pipe A kept its original
primary surface with cursor and sprite disabled and advanced from frame 1165
to 1166. The driver refused both competing slot reservations and passed all
three guard checks. Slots 12290–12292 retained `0x8f003001`, `0x8f004001`
and `0x8f005001`. Slot 8704 retained `0x8e201001`. All 84 temporary mappings
retired, and the returned exFAT volume passed offline checks. The trial made
zero GPU page-table writes. The next hardware milestone is a driver-held
traffic block with fresh engine and L3 acknowledgements through rollback.

The Air7,2 objective is to map one driver-owned GGTT page beyond both
firmware imports, keep slot 8704 reserved and Pipe A active, then restore
the exact PTE and retire its translation. The mapping core ran inside
SrvrOS under Q35 with an explicit model grant for slot 12291. It restored
both tested originals exactly, waited for readers and retained backing
after a failed rollback invalidation. The existing Air census found
nonzero entries throughout the eligible CPU-visible aperture. The cold-boot
driver still lacks a hardware write grant for any of them.
[Mapping, hardware prerequisites and QEMU reproduction](../intel-bdw-primary-flip.md#driver-owned-second-surface-on-air72)

Release `ec94f04d158f8a13` (source `34d5123f`, session
`session-000660e530bf89ae-00`) reserved and returned slot 12291 on the Air.
Both samples read the same three PTEs at slots 12290–12292,
`0x8f003001`, `0x8f004001`, `0x8f005001`. They point into graphics-reserved
RAM beyond all three measured display buffers. Their addresses fit the same
linear mapping as slot 8704, whose original entry stayed `0x8e201001`.
The allocator refused both competing claims to slot 12291. Pipe A kept its
original surface and advanced from frame 1111 to 1112. All 80 temporary
mappings retired, and the returned USB report passed offline integrity checks.
The remaining requirement for a native replacement is exclusive control of
GPU access to that address through both translation invalidations.

Release `7b0c251bb4317d66` (source `013e72a5`, session
`session-000660e59735fe0c-00`) verified the CPU mapping guard on the Air.
The same guard covered the target aperture at `0xb3003000`, its GGTT
backing at `0x8b818000`, the inherited aperture and table backing, and the
eight engine and WiDi submission ports. All three guard checks passed
through return of slot 12291. The driver verified the uncacheable policy
for register page `0xc0818000`. Slot 12291, both neighbours and slot 8704
kept their original entries. Pipe A advanced from frame 1112 to 1113.
All 80 mappings retired and the offline exFAT check passed. The guarded
Intel writer exercised replacement and rollback in QEMU. The physical run
performed zero GPU page-table writes.

The native writer now verifies the guarded GGTT backing for both slots before
requesting traffic exclusion and throughout rollback. It also waits for both
L3 message bits to settle before returning the CPU guard after release.

On November 22, three Ubuntu i915 trials replaced and restored slot 12291
on this Air. i915 rebound 40 MiB objects containing the tested page.
In each run a separate occupied interval kept slot 8704 outside the loan. The original PTE and all 1,024 data words returned. The protected
PTE matched at all seven checks and the trace recorded no binding changes at
8704 during the loan. All five engine fences completed after the rollback.
The text console kept its original primary surface while CRTC 52 advanced
66563–66564, 66618–66619 and 66674–66676. At the nine held samples the GAM
request/response read 0xff/0x7f, all five engine flush acknowledgement bits
were clear, WiDi reported 0x1f and the L3 message was zero. Ubuntu owned
submission and the GGTT throughout. The cold-boot SrvrOS writer still needs
a device owner that excludes inherited GPU readers and accounts for outstanding
cache traffic. [Reproduce the independent slot comparison](../intel-bdw-primary-flip.md#independent-slot-comparison-under-i915)

## Reset-free primary plane flip

The Air7,2 work covers native GGTT register access for the blitter
context and the device-wide traffic block needed to change slot 8704.
The qualification keeps the original Pipe A scanout active.

On November 22, 60 alternating Ubuntu trials started in RC6 with forcewake
clear and advancing residency. Acquiring i915 forcewake took the GPU to RC0
in all 30 trials. At the subsequent reads all six GAM clients were permitted,
WiDi GO was open and the five engine flush bits and L3 flush bit were clear.
Across the 30 control intervals without forcewake, 26 remained in RC6 at
both subsequent samples. Slot 8704 read the same throughout the experiment.
Ubuntu changed the panel surface in four forcewake trials; the other 26
showed the same outcome with an unchanged panel surface at all four samples.
This rules out forcewake as a way to inspect an ongoing RC6 traffic block
on this unit. The cold-state register FIFO is configured to return zeros
when blocked. The separate CPD transition has GAM GO messaging disabled
by locked firmware policy (`MISC_CTRL0=0xc5280000`).
[BCS context and firmware policy](../intel-bdw-bcs-context.md)

The rollback verifier samples the hardware request before counting replies.
It rejects a client acknowledging closure while its own request line is
still open, including the distinct blitter, VEBox and WiDi bits. An L3
pulse while every request line is open also disqualifies the transaction.
The synchronous host fixture covers each of these seven sequences and
a staggered positive handshake. An independently sustained device request
remains outstanding. This qualification leaves the SrvrOS slot write unarmed.

Three runs under Ubuntu i915 held all five queues on the Air. Both RC6
control words read `0x40000` during each hold. GAM still allowed all six
clients, all five engine flush acknowledgements were clear, and the L3
flush acknowledgement was clear. Each run verified all five scratch
and resume markers while the internal panel advanced. A separate Linux
trace recorded 731 ms of RC6 residency in each of two one-second idle
intervals. The driver called its park and unpark routines repeatedly.
These observations rule out using the RC6 target readback as a held
traffic block. MGSR acknowledges a blocked **register FIFO**. The clock
arbitration messages report exchanges between hardware units.
[Register definitions, pp. 469, 546, 587–593, 1042](https://cdrdv2.intel.com/v1/dl/getcontent/690789)

The Air can access its global translation table while the render engine is
parked. Under Ubuntu, 330 of 600 one-millisecond intervals bracketed reads
of slot 8704 with RC6 at both ends, forcewake clear, advancing RC6 residency,
a stable PTE and the same live panel surface. In 57 intervals the engine
started in RC6 and ended outside it.

In a second experiment, a Linux process mapped 30 newly allocated private
GEM pages through the aperture. The i915 trace recorded one GGTT insertion
and one invalidation in each first-page fault. In 28 cases both power samples
showed RC6, forcewake was clear, residency advanced and the programmed and
live panel surfaces matched throughout the sampled endpoints. The median
interval in those 28 cases was 42 µs. i915 chose the locations. This gives
SrvrOS a way to observe translation-table access and render sleep together.
The native writer still needs to prevent a wake during the update and to
witness the engine and L3 handshakes. On Broadwell, i915 uses render forcewake
to read the handshake registers. [i915 register access](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/i915/intel_uncore.c#L1229-L1234)

With the display-audio controller awake under Ubuntu runtime PM, nine
samples across three more runs returned codec `0x80862808` and wireless
audio control `0x540`. Audio output to wireless memory was disabled at
all nine boundaries. The well read zero when Ubuntu suspended the
display-audio controller, returned to `0xc0000000` on resume and read zero
again after autosuspend. WiDi GO remained open during the queue holds. The
SrvrOS submission diagnostic now verifies the powered codec around each
wireless audio control read and excludes its MMIO page during the loan.
The CPU guard now excludes the five engine submission pages, the three
WiDi programming pages and the five aperture pages at slots 8704–8708
together. The slot writer checks the submission pages before requesting
the device block and keeps checking them through rollback. Physical acceptance
still requires an independently sustained device request and fresh engine
and L3 acknowledgements on the Air.
[Wireless audio control, p. 117](https://cdrdv2.intel.com/v1/dl/getcontent/690789)

On PR 301 the native submission diagnostic allocates 19 DMA frames and
populates a Broadwell private GPU address space. The blitter context points
at all four private page directories. Its ring selects a batch in that
address space. Three readbacks span the loan of slot 8704 and its return.
Each checks all seven proposed global bindings, the context, private tables,
commands and scratch contents. The driver frees the frames after returning
the command interval. The global context binding is still outstanding.

Three November 22 i915 runs captured the blitter ring at GGTT address
`0xfffaa000` and the engine hardware status page at `0xfffe7000` while
all five queues waited. Pipe A kept scanning surface `0x00600000` and its
frame counter advanced on all three runs. All five scratch markers and resumes
verified. In each held sample all five engine flush acknowledgements were
clear, WiDi GO was set and the L3 flush acknowledgement was clear. Receipt
v7 now checks a dedicated engine status page in addition to the context's
per-process status page.

The host fixture binds command pages 8705–8708, replaces and restores slot
8704 and retires both ranges under one device request. It checks all five
engine acknowledgements, a fresh L3 flush, WiDi exclusion and the active
panel throughout. The physical GPU still needs an owner that can issue and
sustain that request. The fixture's adjacent test interval and the native
diagnostic's firmware tail at 11744 are separate. These three captures left
slot 8704 untouched. [Mapping and rollback](../intel-command-mapping.md#one-hold-for-the-command-pages-and-slot-8704)

On November 22 the Air executed the exact private command page three times
under Ubuntu i915. Each run produced five distinct drain markers, a subsequent
render flush marker, five pending fences and five resume markers. All 512
words of each 64-bit scratch array matched. Internal CRTC 52 advanced from
frame 2886718 to 2886719, 2886719 to 2886720 and 2886720 to 2886721 in
the three holds. i915 owned the active page tables in these runs. The
SrvrOS device-wide WiDi hold and coherent L3 acknowledgement remain open.

An instrumented fourth run sampled GAM, WiDi, all five engine messages and
L3 together after the private flush and before the common semaphore release.
The five command streamers reported GO open and flush ACK clear (low six
bits `0x10`). WiDi returned `0x1f`, GAM request/response returned
`0xff/0x7f` and L3 returned zero. Private PAT entry 3 was zero in all
three snapshots. The Ubuntu compositor changed the panel surface before the
held sample. The panel continued scanning. This comparison made zero
changes to the inherited slot.
[Private command layout and hardware comparison](../intel-bdw-bcs-flush.md#private-command-pages-on-broadwell)

The native slot writer checks the live primary plane, WiDi and engine
traffic immediately after each store to slot 8704 and again after the
System Agent invalidation posts.

On November 22 the Ubuntu comparison completed a render-context switch
after fresh markers from all five engines. The programmed render indirect
pointer and length read `0xffffd002` at all three held checkpoints. i915
replaced `0x118874001` with `0x1239d7001` at slot 8704 and restored the
original PTE and all 1,024 words. Pipe A stayed on surface `0x1700000` at
each sample and advanced from frame 2752202 to 2752203. Fourteen other
attempts with the indirect-pointer check stopped at the panel guard.
The five private queues resumed after rollback. GAM still permitted all
six clients, WiDi GO remained set and the sampled L3 message was zero.

The next native dependency is ownership of GPU-visible command, scratch and
context storage and all issuers that can reach the inherited slot, including
the WiDi display proxy. The CPU image and Ubuntu completion receipts supply
no native device-wide hold. The SrvrOS slot-write trial remains unarmed.
[Render flush procedure](../intel-bdw-bcs-flush.md#device-side-queue-hold-through-slot-8704-rollback)

Release `ee4cf3b2ed98c61a` (source `05f62fd0`, session
`session-000660d7f63163aa-00`) completed the native eight-bank check.
After all five engines were prepared and before the first GT reset, the
driver read `L3SQCREG4=0x40400000` and `SCRATCH1=0x1` on every bank.
Both slices reported power around each pair of reads. Eight selector writes
covered the sweep and restoration to `0x10000000`. The driver retired both
MMIO mappings before reset. The pipeline flush policy covers noncoherent
lines only. The power-manager policy permits flushing both line types.

All four engine and L3 acknowledgement samples were clear. Clients remained
permitted during maintenance (mask `0x5f`). The driver returned slot 8704
with zero PTE writes. Ubuntu collected the matching report and the offline
exFAT check passed. The next milestone is a driver-held block on new GPU
requests with a fresh engine and L3 completion acknowledgement. The block
must remain in force through replacement and rollback of slot 8704.

SrvrOS release `653a13d92f2e78f2` (source `5f53e4a0`, session
`session-000660d723ab302b-00`) completed the slice-power diagnostic on
November 22. Both available slices reported power at the beginning and end
of all four samples around GPU engine preparation and reset (mask `0x3`).
All four engine-ack masks were zero and the L3 flush acknowledgement stayed
clear at the sampled endpoints. The maintenance interval still allowed GPU
clients (mask `0x5f`). The driver rechecked and returned the reservation
of slot 8704 with zero PTE writes. Ubuntu collected the report and the
offline exFAT check passed. The result uses the diagnostic timing limits.

In the November 22 Ubuntu comparison, i915 reported two available slices
and zero powered slices at idle. With all five private queues held, both
slices were powered before and after each of six policy reads. MCR stayed
at `0x10000000`. Slot 8704 changed from `0x6f77f001` to `0x1ee3a1001`
and back, with the 1,024 original words restored and a frame advance from
291009 to 291010. Two other attempts stopped on the panel check. These
reads cover the selected bank. The publisher now steers each of the eight
banks in its host fixture and checks live slice power around every read.

SrvrOS release `9f2a7089ffb12693` (source `1329b823`, session
`session-000660d5b2987ebf-00`) qualified a software reservation of slots
11744–11775 on the Air. These 32 pages start at GPU address `0x02de0000`,
20 pages beyond the second imported buffer’s tiled image and fetch allowance.
The driver built a private 16 KiB blitter image in CPU memory for these
addresses. It verified the image and all 32 original translations twice
during the slot 8704 loan and once after its return. All three competing
borrow requests were refused. The command interval was then returned.
The original command-interval PTE started at `0x8ede1001` and the context
descriptor was `0x102de100d`.

Both reads of slot 8704 returned `0x8e201001`. The original Pipe A frame
counter advanced from 1159 to 1160 during the range check. The diagnostic
issued zero PTE writes. Ubuntu collected the completed session and the
offline exFAT check passed. The next step is establishing device-side
submission and cache ownership before publishing the private command
backing or changing the mapping at slot 8704.

In a separate Ubuntu i915 comparison at slot 11744, one of four attempts
replaced and restored a private mapping, verified all 1,024 original words
and resumed all five queues. Three attempts stopped at the original-panel
guard. The successful Linux run used i915-owned pages and queues.

Current PR 301 work covers native command memory and exclusion of the
wireless-display requester while Pipe A keeps scanning. The display fuse,
HD-audio input path and per-bank L3 policy have separate effects on this
handoff. Three reads with the Ubuntu i915 driver found `FUSE_STRAP=0x20100042`
(WiDi video fused off) and `TRANS_WD_FUNC_CTL=0`, while GT WiDi GO remained
open. On the separate display-audio controller at 00:03.0, two GET_HVV
reads on codec 0x80862808 returned 3 (WiDi audio input disabled).
The Ubuntu comparison also observed the fuse set and GET_HVV equal to 3
at all six checks across an i915-owned replacement and rollback. All five
private queues resumed and the 1,024 original words matched. Native audio
exclusion and coherent flushing across all active L3 banks remain open.

SrvrOS release `a3b6a5ce1f663e68` (source `f63cecfd`, session
`session-000660d549554360-00`) confirmed the same video-disable fuse at
both boundaries of the slot 8704 loan. Wireless video capture stayed
disabled. Both reads of slot 8704 returned `0x8e201001`. The driver
returned the loan with zero PTE writes, and the original Pipe A frame
counter advanced from 1101 to 1102. Ubuntu collected the report and the
offline exFAT check passed.

All 32 entries in each GPU-only window starting at slots `0x10000`,
`0x80000` and `0xffe00` were nonzero. This run claimed no command pages.
The occupancy masks do not identify the backing or its owner. The later
command-interval trial above used the imported buffer’s padding. i915 uses its address allocator to distinguish
reserved ranges from holes when initializing the GGTT.
[Linux GGTT initialization](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/i915/gt/intel_ggtt.c#L785-L849)
· [SrvrOS trial guide](../device-workflow.md).

On November 21 the Air ran the SrvrOS command encoder on five i915-owned
hardware queues. Each engine drained its preceding batch and parked. Only
then did RCS issue the final render flush and park again. i915 rebound a
private GGTT allocation covering slot 8704 and restored it before the CPU
released the five successors. In one completed run the slot contained
`0x14cd5a001`, then `0x14d123001`, then exactly `0x14cd5a001`. All 1,024
original words matched and Pipe A advanced from 90301 to 90302 on the same
surface. Two of eight final trials completed. The other six refused when
the original-plane check failed. Both hardware controls with an omitted
wait refused before replacement. [Reproduction and scope](../intel-bdw-bcs-flush.md#device-side-queue-hold-through-slot-8704-rollback)

The hardware also identified the boundary of the private-queue result.
At every held check of the completed run the sampled L3 bank had coherent
pipeline flushing disabled (`L3SQCREG4=0x40400000`). The arbiter and
WiDi still allowed traffic (`GO_GAM_REQ=0xff`, `MSG_IDLE_WIN=0x1f`).
The SrvrOS writer for the inherited entry still needs a native submission
owner, a full coherent/noncoherent cache drain, and exclusion of the
independent display proxy. Original Pipe A scanout must continue across
the entire loan. The native write trial remains unarmed.

PR 301 adds a System Agent GGTT invalidation after each PTE store and
readback in the one-page publisher. Replacement and rollback use the same
traffic hold. The 193 host transfer cases cover missing, uncertain, late and
unposted requests. The native traffic provider is still outstanding.

On Ubuntu, i915 bound a 40 MiB object at `0x1700000`. The probe's bind of
that object called `gen8_ggtt_insert_entries` then `gen8_ggtt_invalidate`.
At slot 8704 it verified blitter completion and restored all 1,024 words.
The matching GGTT unbind followed verification. The eDP panel stayed enabled.
The register trace did not report an individual MMIO write.

Release `2bb7163ce847d9f5` (source `22163267`, session
`session-000660d49023a911-00`) excluded CPU mappings of seven register
pages throughout the slot 8704 loan and return. These cover the five command
engines, the WiDi queue and the wireless-display capture registers. The
capture surface, tail configuration and status read `0`, `0x10` and `0`
at both ends of the loan. Pipe A advanced from frame 1083 to 1084 on the
original framebuffer. Both PTE reads returned `0x8e201001`, and all three
competing claims were refused. All 78 temporary mappings retired. Ubuntu
collected the matching report and the offline exFAT check passed.

The trial issued zero GPU page-table writes. Before replacing slot 8704,
the native display driver still needs to hold off new device-side requests
and observe fresh engine and L3 flush acknowledgements under that hold.
The capture register samples alone cannot establish that drain.

Release `d407fda266aee3db` (source `eafdd4d3`, session
`session-000660d42be2ac76-00`) kept all five command-streamer register
pages and the WiDi queue page unmapped in the boot CPU address space
through the slot 8704 loan and return. The guard closed cleanly. Both
reads of slot 8704 returned `0x8e201001`, and the allocator refused all
three competing claims. The original Pipe A frame counter advanced from
1083 to 1084. All 76 temporary mappings retired and the offline exFAT
check passed after Ubuntu collected the report. The trial issued zero GPU
page-table writes. Device-side submission, including the display proxy,
and outstanding engine and cache traffic still need an owner before the
first replacement.

Release `a773b6292dc27551` (source `71af1064`, session
`session-000660d3b60bcb64-00`) imported both 6 MiB firmware buffers into
the SrvrOS GPU address allocator. The allocator lent slot 8704 to the driver
and accepted its return. It refused a competing claim before, during and
after the loan. Both reads of the slot returned `0x8e201001`.

Pipe A stayed on the inherited framebuffer and advanced from frame 1151
to 1152. The trial checked 1,484 candidate entries, completed 42 closing
reader checks and retired all 76 temporary CPU mappings. Ubuntu collected
the matching report and the offline exFAT integrity check passed.

The trial issued zero GPU page-table writes. The remaining prerequisite
for replacing the slot is a native graphics owner that can block new GPU
and display-proxy requests to it, witness outstanding engine and L3 work
finish, and hold that exclusion through rollback while Pipe A keeps scanning.

Release `5d1fa7400ba472cc` (source `bccf2409`, session
`session-000660d30f73afdb-00`) completed the independent-range diagnostic.
All 53,760 entries in slots 11,776 through 65,535 (46–256 MiB) contained
nonzero values. The search thus exhausted the tested aperture with zero
private pages claimed. The receipt counts nonzero entries without identifying
their target pages or owners.

The original Pipe A frame counter advanced from 1165 to 1168. The diagnostic
rechecked all 1,484 entries of the older candidate at slot 8704 and released
its software reservation. All 179 temporary CPU mappings retired, all 42
closing reader observations matched, GPU writes were zero, and the offline
exFAT integrity check passed after the return to Ubuntu.

For comparison, Ubuntu i915 on this unit reported the console framebuffer
pinned at GGTT offset zero. Two 6 MiB desktop surfaces appeared at offsets
`0x01080000` and `0x01680000`, inside the 34 MiB fence SrvrOS currently
preserves. These are allocations under Linux's ownership. The next PR301
milestone is to establish the SrvrOS graphics address-space owner, keep the
inherited display and its dependencies pinned, then bind and restore a single
private page under that owner. [Implementation sequence](../intel-bdw-primary-flip.md#driver-owned-second-surface-on-air72)

Release `e6fb694136606470` (source `9771e874`, session
`000660d2bf57904a-00`) returned to Ubuntu with intact USB evidence.
The CPU guard closed, all 64 temporary mappings retired, and GPU writes
were zero. The first frame counter was 1100. The probe refused before
checking the aperture page or scanning any private entries. On this path
the aperture-guard query requires IRQs masked and its caller did not mask
them. The retry fixes the caller, models the IRQ contract locally, and
records a distinct refusal if the aperture page is still unprotected.

The version 4 context diagnostic checks the CPU path to the wireless-display
(WiDi) queue tail registers while inspecting slot 8704. It requires their
register page to be absent at both held boundaries. Local qualification also
injects a premature block acknowledgement on each of the five command engines.
The display proxy can write the WiDi queues independently of the CPU. The
physical result below used version 3. [Diagnostic coverage](../intel-bdw-bcs-context.md#widi-submission-coverage)

PR301 also covers per-bank L3 policy in the slot writer and
per-engine completion packets shared with the Ubuntu hardware reference.
It depends on exclusive native admission for any GGTT publication.

The bootstrap task on PR301 is to keep the private blitter ring,
context and completion address independent of slot 8704. It touches the
isolated context-image driver, the shared GPU interval registry as a caller,
and the corresponding collector. The original panel remains on its inherited
surface. Native command submission depends on a separate hardware grant.

Release `9a8fbc4f973644df` (source `fa41b54e`, session
`session-000660c464c6780d-00`) verified the CPU submission block on this
Air after the GT reset. The driver made all five command-streamer register
pages read-only, completed six alias walks and restored all five mappings
after 30 GGTT reads covering slots 8704–8708. Both samples returned
`GO_GAM_REQ=0x00007fff`, with all six client-permission bits set
(`0x005f`). The two video engines each reported zero outstanding reference
and prefetch reads at both samples. The display register samples matched,
the driver issued zero GPU page-table writes, and the return and offline
USB integrity checks passed.

That run physically verified CPU write exclusion on the five command-streamer
pages. The later slot-loan trial above also covered the WiDi CPU mapping.
The post-reset version 4 context trial has separate acceptance.
The next native ownership step is to acquire and hold a GPU-side traffic block with
Pipe A active, witness fresh engine and L3 acknowledgements, and keep that
block through replacement and rollback of slot 8704.

The one-page writer on PR301 now samples an open arbiter before asking
for a block, then witnesses the five engine flush acknowledgements and a
fresh L3 flush acknowledgement under that request. It checks the cache
flush policy on all four banks in each of the two enabled slices, keeps the same block through both
stores and translation retirement, and verifies that requests reopen
before returning the register and display exclusion. Host tests cover a
delayed fifth engine, a lost block during rollback, a pending plane flip
and an uncertain release. Both programmed and live plane addresses must
match the original enabled plane through the final unblock.

Ubuntu's i915 topology query on this unit returned slice mask `0x03`
with eDP enabled before and after the query. The SrvrOS hardware test still
needs a driver operation that acquires and holds the block with Pipe A
active. The latest physical packet still permits all six clients. The
one-page replacement and rollback have only run in the host fixture.

On this Air under Ubuntu, one private i915 context submitted two batches
to each of RCS, BCS, VCS0, VCS1 and VECS. The first batch on each engine
flushed and wrote a distinct completion marker. One unsignalled fence
held all five successor batches while the CPU checked the five markers.
After release all five successors wrote their own markers. The eDP
connector was enabled before and after. This provides a hardware reference
for explicit per-engine barriers once SrvrOS owns submission. It covers
the private queues only. Device-wide admission and L3 coverage under
the same owner remain open.

Three subsequent Ubuntu trials executed the SrvrOS private-address barrier
encoder on all five engines. The CPU observed an earlier GPU write on a
separate cache line when each fresh post-sync marker arrived. The five
successors still had zero payloads, zero markers and pending fences as the
internal panel advanced a frame on CRTC 52. Releasing the gate let each
successor write and signal. The result covers 30 private submissions.
Two on-device negative controls also failed as expected. Omitting the
successor dependency exposed early execution, and changing the payload
exposed an incorrect earlier write despite a valid post-sync marker.

Separately, with i915 holding forcewake, the Air read `GO_GAM_REQ=0xff`,
`MSG_GO_GAM=0x7f`, `MSG_IDLE_WIN=0x1f`, L3 message `0`, and
`FUSE2=0x46000280`. WiDi was idle with GO acknowledged open, and both
slices were enabled. The reset-free writer now requires WiDi to
acknowledge closure and rejects a new reset reason before either PTE
store. The physical SrvrOS slot trial is pending a native request owner
and verified per-bank policy access. [Engine trial](../intel-bdw-bcs-flush.md#five-engine-private-queue-test)

Current Air7,2 work on PR301 covers exclusive access to the first candidate
GGTT slot during publication and rollback, with the inherited panel scanning
out. The VMM and Intel scanout adapter share this scope. The CPU aperture
address and original stolen RAM are distinct paths to the same slot. Native
GPU admission also depends on the firmware, engine, DMA, cache and reader
handoff. The aperture diagnostic holds the candidate CPU address across two
advancing primary-A frame counts and checks the inherited surface addresses.
It saves the aperture address and both frame counts. A live firmware/GT
range transfer is still required before publishing or restoring a PTE.
Current implementation work binds the aperture exclusion to the same one-page
publication through restoration, translation completion and reader retirement.
This depends on the VMM guard and the Broadwell page-store adapter.
On PR301 the GT range and flush trials hold the same reservation object the
one-page publisher can promote. The display exclusion stays pinned across
promotion. Both page-table writes require a single continuously held traffic
block and fresh closing checks. This path has passed host qualification.

On this Air, the GGTT table page containing slot 8704 (`0x8b811000`) and
its inherited backing page (`0x8e201000`) both fall in the EFI runtime
descriptor `[0x8b000000, 0x90000000)`, type `EfiReservedMemoryType`.
This classifies the physical memory. Authority to reassign the GPU address
must come from the graphics owner. The captured IGPU methods and OpRegion
driver-ready flags provide no identified per-slot loan. [UEFI memory map](https://uefi.org/specs/UEFI/2.10/07_Services_Boot_Services.html#memory-allocation-services) · [i915 OpRegion driver notification](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/i915/display/intel_opregion.c#L1109-L1144)

Replaying the four native traffic packets from release `78276fdd559a38cd`
through the page writer's closing check refused each at the render engine
(`0x8000`). Media counters were empty, all six request permissions were
open, and the engine and L3 flush acknowledgements were absent. The next
physical write needs a native graphics owner that can transfer this slot
with the boot scanout pinned and keep new requests blocked through both
writes, translation invalidation and reader retirement. The automated
replacement and rollback are pending.

On November 21 the native range adapter began excluding the physical GGTT
table page along with the CPU aperture. The writer pins the only writable
MMIO alias for slot 8704. Its original traffic block and alias must survive
the final reader-retirement callback before memory can be reused.

Under Ubuntu's i915 on this unit, a 40 MiB private GEM object occupied GGTT
`[0x01200000, 0x03a00000)`. Its page at offset `0x01000000` was slot
8704. A private blitter request wrote data and a post-sync marker on that
page. After GEM wait, both the independent GEM read and the aperture view
matched. All 1,024 words also matched after a CPU write and restoration.
The i915 trace showed a single binding through verification, followed by
the matching unbind. The internal panel was enabled before and after.
This verifies the exact address and one blitter request under Linux. Native
SrvrOS still needs a device-wide drain with the original panel active.

The independent CPU context layout reserves slots 8705–8708 and rechecks
them along with 8704 under the post-reset arena hold. Saved native windows
from November 17 and 20 both put these five pages at physical addresses
`0x8e201000` through `0x8e205000`. Release `9a8fbc4f973644df` verified the reservation and
held reads on this Air. Under Ubuntu on November 21, i915 submitted a private
batch to each physical engine (render, copy, two video engines, and video
enhance). All five individual sync-file fences signaled success, with the
panel enabled before and after. Those batches used per-process addresses
from `0x04000000` to `0x04040000`. Their completion does not cover work left
by firmware at SrvrOS boot. The remaining prerequisite is an independent
native graphics-address-space takeover that can install the snoopable
command backing with inherited submission excluded.

Broadwell's render `MI_MODE` programming notes rule out using STOP_RING
as a reversible pause during an inherited batch. Resuming can use the
wrong memory access type. The next driver step is to retire inherited
submission and bring up an owned command context for explicit completion
fences. A completion on one engine still leaves the other engines, caches
and GPU readers to account for. [Intel Broadwell register reference, p. 1322](https://cdrdv2-public.intel.com/690789/intel-gfx-prm-osrc-bdw-vol-02c-commandreference-registers.pdf#page=1364)

Release `f3961550b358c858` (source `7e3af989`, session
`session-000660c0d078f7b5-00`) completed the one-page reservation trial.
The GT requester held slot 8704 across the GT-only reset, rechecked it while
PCI bus mastering was disabled, and returned it before bus mastering resumed.
All 129 sampled translations matched, including the slot's original
`0x8e201001` entry. The programmed display state was preserved, the trial
issued zero GPU page-table writes, and offline USB integrity passed.
Preparation took 221.213 ms under the 250 ms diagnostic limit. The original
preparation, GT and HDA timing limits remain unqualified. The next mapping
step requires a live handoff from the firmware owner and proof that outstanding
GPU accesses have drained before replacing and restoring the entry.

Release `88b98be2420eb2dc` (source `0eaf94b3`, session
`session-000660c05d0472e9-00`) completed the aperture diagnostic on this Air.
The CPU guard excluded BAR2 page `0xb2200000` for slot 8704 and closed
cleanly after 66.552 ms. Pipe A advanced from frame 1095 to 1096 on the
inherited surface. All 1,484 candidate translations matched and the
reservation returned. The USB integrity and Ubuntu recovery checks passed.
The first unmet condition was `firmware-transfer`. The GPU page table
received zero writes. Single-page replacement and rollback still await
a live device owner.

The range diagnostic now registers the entire inherited 34 MiB fence for the
rest of the boot. Both kernel handoff APIs reject a conflicting framebuffer
description even after the candidate lease closes. The one-page publisher
checks this independent registration before preparing or writing the mapping.
The version 11 receipt records the number of protected pages. GPU ownership
of the second range and a physical page flip remain pending.

Source `aef29e75` passed 65 transfer cases and the 336-case native adapter
fixture under fatal ASan/UBSan. Release `b05a2ddf2ec897ad` booted in QEMU,
recorded zero protected pages and zero writes on the unsupported GPU, saved
the report to exFAT and reset. The same image halted on missing workspace.

PR301 on main baseline `4016abf0` now exercises a synchronous flip to a second
surface and restores the original using the same display owner. The local
fixture runs the plane and primary CRC cores together at the Air's captured
geometry. It checks a distinct alternate CRC and exact restoration, including
rollback after an incorrect alternate image. A timed-out or uncertain return
retains both pins. Neither leg requires a PCI reset.

The physical flip trial remains pending. The native capture on release
`42cdc13b60340ddd` found both 6 MiB candidate spans firmware-reserved. The
OS-allocated alternative needs an owned GPU address interval and visible
X-tiled backing before the native adapter can arm the first flip.
[Trial contract and local coverage](../intel-bdw-primary-flip.md#reset-free-hardware-trial)

PR301 now takes OS-allocated X-tiled backing through Broadwell GGTT encoding,
publication, a synchronous flip, rollback and mapping retirement in the local
fixture. At 6144 bytes per row the padded image occupies 1,356 pages. The
128-page translation tail brings the lease to 1,484 pages. A one-pixel fault
in the back buffer fails the image check and the original still returns.

The earlier physical session `session-000660ba79e6f52e-00` records firmware
framebuffer memory at `0xb0000000` with length 5,529,600 bytes (1,350 pages).
That is exactly one 1440 × 900 image at this pitch. The same fields match
in all 128 saved exit logs containing this endpoint in the latest collection.
The native source transfer currently describes one GGTT entry and supplies
zero ownership assurances. A native test needs a live transfer covering the
whole second surface, plus the ordered publication and display adapters.
[Private scanout mapping](../intel-bdw-primary-flip.md#private-backing-in-a-transferred-interval)

PR301 now checks the second surface’s exact 1,484 original GGTT entries
under the native display and CPU mapping guards, bracketed by two reads of
all 32 hardware fences. Local coverage includes a changed last padding entry
and a changed last fence on return. The shared transfer admission still
requires five hardware assurances. The source offers none, so the
reset-free hardware flip remains pending.
[Native range observation](../intel-bdw-primary-flip.md#native-reset-free-range-observation)

The exact staged diagnostic from `748f615f`, release `a6262aa628bf2e85`,
booted in QEMU. With the workspace attached it saved its unsupported-GPU
result to exFAT and reset. The missing-workspace run halted. On the Air the
cooperative EFI lease covers the boot GT requester. It does not transfer
these mappings. The next implementation needs a native graphics owner that
can reserve them across publication, both flips and restoration, or receive
that reservation from a preceding owner. The physical flip is pending.


The native range adapter now reserves all 1,484 candidate translations across
both kernel handoff APIs before it checks them against hardware. Version 10
records the reservation generation and clean return. A conflicting reservation
cannot enter while a flip, rollback or reader retirement holds the pages. The
native source still needs control of the firmware mappings, GPU traffic, caches
and display readers before it can promote this reservation and publish a second
image.
[Reservation lifetime](../scanout-transfer.md#reserving-the-second-framebuffer-interval)

The exact staged kernel from `5134dc1e`, release `c75840e6674be3a6`, passed
both QEMU boot paths. With the USB workspace it saved a version 10
unsupported-device receipt and reset. Without the workspace it displayed
the expected halt. The QEMU receipt records zero reservations and writes.
The full 1,484-page flip, rollback, competing-owner and delayed-reader cases
run in the host fixture. A physical flip remains pending.

The Broadwell one-page publisher now exercises its aligned 64-bit store and
exact restoration in the host fixture at GGTT index 8,704. A simulated stale
device translation after a successful store keeps the range and RAM pinned.
The fixture restores both the captured Air entry `0x8e201001` and an
original with a nonzero upper word. All 63 transfer cases passed under fatal
ASan/UBSan. The write primitive
compiled with the freestanding kernel flags and is absent from the ordinary
kernel and read-only range diagnostic.

On this Air under Ubuntu kernel `7.0.0-43-generic`, i915 bound one 4 KiB
page at GPU offset `0x554000`. All 1,024 words matched an independent GEM
read after both changing and restoring them. The trace recorded the matching
unbind. This confirms the physical aperture works under i915 ownership.
SrvrOS still needs a native owner to exclude prior GPU users and maintain
completed translation invalidation and reader retirement. The next native
trial publishes and restores one entry with the original display pinned.
The 1,484-page flip follows that qualification.
[One-page implementation and Ubuntu reference](../scanout-transfer.md#broadwell-one-page-checkpoint)

## Native display recovery after PCI decode reopens

Release `40de8de2891163f4` (source `7e227182`) passed all 47 checks on this
Air. With bus mastering inhibited and BIOS keeping the well powered, the
driver released and reacquired its display power request. The complete PCI
hold took 197.912 ms. All 5,529,600 framebuffer bytes matched and the restored
primary produced the reference CRC in both windows. The USB return passed
offline verification. The run is closed.

The next prerequisite for a PCI function reset is proving completion of
outstanding GPU traffic in the same ownership lifetime. The native trial
exercised the BIOS-powered well path. Cold-well recovery, post-reset display
restoration and native tear-free scanout remain pending.
[Hardware evidence](../intel-bdw-edp-recovery.md#native-resource-recovery-under-inhibited-pci-bus-mastering)

PR301 now joins the graphics VT-d read/write drain to the PCI function reset
in the host recovery fixture on main `4016abf0`. The fixture checks loss of
requester ownership, a missing drain acknowledgement, changes in the PCI
configuration and failure to retire the remapper mapping. The native Air
still needs the same dark-display owner to control the remapper and account
for remaining GPU pipeline, cache and prefetch work. The Wi-Fi and WebCore
PRs have separate scopes.

Release `8e5b856650ecf306` (source `240f0c8d`) completed the GT3 media
counter diagnostic on this Air. All four reference and prefetch counters
read zero at each of three checkpoints. The arbiter continued to allow
requests and the engine and L3 flush acknowledgements stayed clear.
The USB evidence and Ubuntu recovery checks passed. The next reset milestone
is to exclude new GPU requests and verify outstanding writes and cache
completion while the same owner holds the display off.
[Media counter measurements](../intel-completion-prerequisites.md#macbookair72-media-counter-result)

PR301's host recovery fixture now exercises the request to block GPU
memory traffic before PCI memory decode closes. Loss of an engine or L3
acknowledgement, a busy video queue or a reopened arbiter blocks reset.
A physical trial needs a native provider that can initiate and maintain
the power manager's request under the dark-display hold.
[Reset ordering and dependencies](../intel-bdw-edp-recovery.md#joined-pci-reset-and-panel-recovery-fixture)

As an Ubuntu reference, i915 reported RC6 enabled on this unit's
`8086:1626`. Its GT0 residency counter advanced 679 ms over a 1.000 s
interval. Upstream i915 has a software park operation for an initialized
RC6 context. A candidate SrvrOS provider must account for that context,
the GT wake held to read the acknowledgements and whether the block remains
observable before PCI decode closes. Residency alone cannot establish any
of those conditions.
[i915 RC6 park](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/i915/gt/intel_rc6.c#L643-L668)

A second Ubuntu comparison measured 764 ms of RC6 residency over one
second before opening i915's forcewake handle, 0 ms while the handle was
held, and 753 ms in the second after release. Each interval followed a
200 ms settling period. This motivates sampling with the guest's GT wake
released.

Release `c49a10f84b3db492` (source `efcf3ff7`) completed the physical
dark-display PCI hold. With bus mastering inhibited, both samples showed
RC0 and a clear forcewake acknowledgement. The RC6 residency counter
stayed at 1,594,584 ticks across the 2.004 ms between sample starts. All
47 reopen checks passed, the framebuffer bytes matched, and both restored
frames produced the reference CRC. Offline USB verification passed.

Release `9eb54abb15203e80` (source `4888fb6d`) confirmed that the inherited
policy already enables RC6, selects timeout mode and targets RC6 with an
800 µs promotion timer. The controls matched before engine preparation,
after preparation and after GT reset. All six memory clients retained
permission in those snapshots. After GT reset the power manager also reported
reset reasons `0x7f00`. A host replay of that sample stopped before requesting
a fresh block. The physical diagnostic closed with verified USB evidence.
[Native samples and reset-guard replay](../intel-completion-prerequisites.md#air72-inherited-rc6-controls-and-reset-reasons)

Release `78276fdd559a38cd` (source `814eb242`) traced the request through
both GT reset pulses. The seven reason bits first appeared across pulse one,
within a 724 µs interval, and were still set at the last read 171.4 ms later.
All six client permission bits were set in every one of 1,077 guarded reads.
The four engine/cache packets showed no flush acknowledgement. The 83.615 ms
maintenance interval therefore ran with sampled permissions open. The result
closed as `DIAGNOSED` after USB integrity and Ubuntu recovery verification.
[Physical trace and coverage](../intel-completion-prerequisites.md#air72-two-pulse-request-trace)

The next dependency is a native mechanism for the display owner to request
and hold a traffic block across the drain. To locate any later reason-bit
clearing, a follow-up observation needs to span wake release with a documented
register-access path and an independently held display/requester guard.
[Dark-display samples and recovery](../intel-bdw-edp-recovery.md#gt-power-state-during-the-dark-pci-hold)

PR301 now binds the modeled block to the display owner's original reset
attempt. An observed client reopening or loss of an engine acknowledgement
invalidates the transaction before decode closure. On this Air, an Ubuntu
i915 trace recorded 60 park calls before obtaining the forcewake handle,
zero during the hold and 49 after release. The engine and L3 message registers
used for verification are in the render-forcewake range. The native PCI reset
trial still needs an independently observable, maintained block.
[Owner checks and Ubuntu trace](../intel-bdw-edp-recovery.md#display-owner-block-lifetime)

## Native eDP recovery scope

PR301 owns the Broadwell port-A AUX transport and fixed-mode eDP link
training in `kernel/diagnostics`, with host tests in `tools`. The first
checkpoint is bounded AUX traffic and link-training state transitions using
this unit's Ubuntu display reference. Native use depends on verified panel
power and clock sequencing, an owned display route, and a known-good scanout
backing. GGTT writes and reset-based takeover remain downstream. The base is
main `4016abf0`. The open Pro11,2 Wi-Fi and WebCore PRs have separate scopes.

The [eDP recovery core](../intel-bdw-edp-recovery.md) now uses the single
enhanced-framing 2.7 Gb/s lane and panel power delays observed for this
unit's 1440×900 mode through Ubuntu i915. The host fixture covers dark panel power-up,
AUX link training, live-primary verification and backlight admission. The
native clock, PHY, primary restore and recovery provider is the next
checkpoint. There is no new release or physical acceptance.

PR301's next checkpoint is the source-side DDI A and pipe A restore in
`kernel/diagnostics`, using Intel's ordering and the Air7,2 reference mode.
It joins the AUX/PPS sequence to actual source register programming and live
primary readback in a host fixture. Native use requires a separate authority
for the powered display wells, restored CDCLK/LCPLL, and the original
framebuffer translation lifetime. Main is `4016abf0`. The open Wi-Fi and
WebCore work has no shared display-driver changes.

The source adapter joins LCPLL 1350 selection and PHY replay to the
1440×900 timing, M/N, watermark, and original tiled primary programming.
The same register sequence runs through PPS and AUX in the host fixture.
Backlight permission requires advancing frames, a clean underrun latch,
and independent fetch evidence. The native reset and restore adapter
still needs to supply that evidence after reinitializing the display.

PR301 now owns the inherited-route qualification for pre-reset DDI PHY,
the original framebuffer pin and its primary-plane CRC. Work is limited to
the Broadwell display diagnostic, its host/native checks and the boot recipe
that carries them. The first trial keeps the inherited display running and
leaves PCI reset and translation writes out of the sequence. It requires an
exclusive CPU display lease, verified primary mappings, and independent
CRC completion and retirement. Main remains `4016abf0`; Wi-Fi and WebCore
have separate scopes.

The first native trial, release `752c58ee0fb72b7e`, captured all nine DDI A
PHY entries and verified the 1,356 visible PTEs and 128-entry fetch tail
around the CRC window. The first window accepted zero CRC completions and
restored its control state. It saved logs, unmounted, and returned to
Ubuntu automatically. The retry unmasks only CRC-done and records the
raw poll status. The reason for the original CRC failure remains unconfirmed.

The retry, release `5d36f1891358bf06`, closed as
`EDP_PHY_CRC_BASELINE_COMPLETE`. Both windows preserved all nine PHY
entries and all 1,484 backing translations. Each produced four fresh
completions, and the stable CRC changed with the console content. The
probe restored the CRC control and interrupt mask, saved its report, and
returned to Ubuntu. The next step is to reproduce a known frame during
native display restoration and verify its CRC across reset.
[Pre-reset trial result](../intel-bdw-edp-recovery.md#physical-pre-reset-result).

Release `43785d3ecb432ae1` physically qualified the fixed A–B–A reference
sequence and passed Ubuntu return verification. The restore adapter now
requires two fresh CRC windows matching the reference before enabling
the backlight. Host fixtures cover missing and mismatched CRCs,
backing changes and uncertain retirement. On main `4016abf0`, the open
Pro11,2 Wi-Fi and WebCore PRs have separate scopes. The remaining native
checkpoint is continuous ownership of powered MMIO, clocks and the
original framebuffer across reset.

Release `d68c99c294da7d5c` physically verified the Broadwell driver
well request and release around the final reference CRC in 94.452 ms.
The firmware request remained asserted, and the pinned backing, clock,
panel sequencer and PWM state held steady. USB and Ubuntu return checks
passed. The native restore still needs to carry the backing pin across
reset and reestablish the sampled clock, panel sequencer and PWM state.
[Display-well trial result](../intel-bdw-edp-recovery.md#display-well-reservation-trial).

The PR301 host fixture now connects ordered display disable to the fixed-mode
restore adapter. It keeps PCI and LCPLL running and proves the original
backing again with the eDP pipe off. The isolated native preflight exercises
the route-independent backing census and records the live shutdown
prerequisites. Main remains `4016abf0`, with separate Wi-Fi and WebCore scopes.

Release `81cfc92b023e51c5` verified the same framebuffer translation and
fence digest through the independent native census and repeated the
reference CRC. It returned automatically and passed offline USB checks.
The preflight identified the inherited Pipe A FIFO underrun mask as the
only blocker in its shutdown prerequisite census.
[Display-cycle preflight result](../intel-bdw-edp-recovery.md#display-disable-and-restore-rehearsal).

Release `f9ac1a127a36316f` physically verified the temporary underrun
unmask and exact mask restoration in two sessions. Both stopped after
the panel-off request, before the dark backing check or any restore
writes. The inactive display remained leased and the USB reports
survived.
[Native cycle result](../intel-bdw-edp-recovery.md#first-native-display-cycle).

Release `e3e5a1cc22c5e3a6` completed the isolated native shutdown and
restore. The PPS reached panel-off in 324.117 ms with T12 still active.
The full dark backing digest held and both restored primary CRCs matched
the reference before the panel lit. The underrun mask, driver-well
request and display lease retired cleanly. The single session returned
to Ubuntu with verified USB integrity.
[Panel-off timing retry](../intel-bdw-edp-recovery.md#panel-off-timing-retry).

## PCI reset needs independent display recovery

The Air7,2 advertises PCI AF FLR, which Intel documents as resetting the
display engines and audio codec. PR301 now checks that the exact Intel
diagnostic can record a refused probe and reset in QEMU without a
framebuffer. It also verifies a serial halt without a workspace and
rejects a VM that unexpectedly has a framebuffer. The isolated native
eDP cycle now passes. Carrying the display owner and original backing
through PCI AF FLR, reestablishing the reset display resources, and an
independent memory-completion witness remain open before reset-based
GGTT takeover.
[Reset decision](../intel-completion-prerequisites.md#reset-and-display-recovery-decision).

PR301 owns the PCI AF FLR recovery work on main `4016abf0`, in the
Broadwell display diagnostic and its host and native trial tools.
Release `373cffdfd77b05c3` physically verified a 5,529,600-byte CPU-owned
framebuffer copy and identical PCI snapshots before shutdown, while the
panel was off and after restore. Both restored primary-plane CRCs
matched the reference before the backlight came on. The trial saved its
result, returned to Ubuntu and passed the offline USB integrity check
with zero reset writes. The PCI reset and configuration recovery state
machine passed its fault-injecting host fixture. Native reset requires
proof of requester and memory retirement and a provider that can
reestablish the reset display resources. Wi-Fi and WebCore are separate.
[PCI function reset preflight](../intel-bdw-edp-recovery.md#pci-function-reset-preparation).

Release `2d343940a84a3f33` verified release and reclaim of the driver
well request in 35 µs with the panel dark and firmware holding the well
powered. All framebuffer, PCI and restored CRC comparisons passed.
The one-shot returned to Ubuntu with verified USB integrity and zero reset
writes. Pipe A interrupt mask recovery after reset passed in the host
fixture. A native AF reset still depends on independent requester and
memory-retirement proof and recovery of any display resources that lose
power or state.
[Driver well recovery result](../intel-bdw-edp-recovery.md#pci-function-reset-preparation).

Release `e897744dfc0800ec` verified PCI decode close and memory reopen
with bus mastering inhibited and the panel dark. The CPU-owned copy
retained its reference digest while decode was closed. The first live
validation after reopen failed, so SrvrOS retained the display lease,
left bus mastering inhibited, and halted before panel restore. The
collected result passed offline USB integrity and was rejected as
incomplete. The host restore fixture covers the documented 450 MHz
CDCLK reset default. Native FLR and whole-device memory completion
remain open. [Decode-hold trial](../intel-bdw-edp-recovery.md#pci-decode-hold-and-reset-default-clock).

Release `8f3ddab113407403` traced the refusal to mapping the fence page
at MMIO offset `0x100000`. The display lease, all fourteen platform
registers, and the live PCI endpoint checks passed at Command `0x0402`.
The run saved its diagnostic and halted before invoking reset. USB
integrity passed after the manual return.

Release `c05862653e0d1140` passed the PCI decode hold with cache
admission bound to the original display lease and verified Command
`0x0402`. All 45 reopen checks passed. Both restored CRCs matched
before backlight. The run selected return after save and unmount, and
Ubuntu collected the session with verified USB integrity. The run
closed as `DIAGNOSED` with zero retained state and zero PCI reset
writes. [Decode-hold result](../intel-bdw-edp-recovery.md#pci-decode-hold-and-reset-default-clock).

Release `a112eede6e6eb39c` passed the native dark-panel PWM rehearsal.
It restored the captured period, duty and override with five verified
stores in 111 µs, and both frame CRCs matched before backlight enable.
PCI configuration and the framebuffer were preserved across the cycle.
The run saved and unmounted its USB workspace, returned to Ubuntu and
closed as `DIAGNOSED` with offline USB integrity `PASS`. Native PCI
function reset and whole-GPU memory retirement remain open.
[Backlight PWM result](../intel-bdw-edp-recovery.md#backlight-pwm-recovery).

### Panel power-sequencer recovery checkpoint

Release `b97772bb1e3c7432` passed the native panel timing rehearsal.
After a 501.202 ms T12 wait, five verified stores took 111 µs and
restored the original timing words. The framebuffer, PCI state and
both reference CRCs matched. The run saved, unmounted and rebooted
into Ubuntu, closing as `DIAGNOSED` with offline USB integrity `PASS`.
Native PCI function reset and whole-GPU memory retirement remain open.
[Panel timing result](../intel-bdw-edp-recovery.md#panel-power-sequencer-timing-recovery).

### Joined PCI reset recovery checkpoint

PR301 on main `4016abf0` owns joining the verified PPS and PWM
recovery to the modeled Air7,2 PCI reset and eDP source cycle. Work
covers the Broadwell recovery core and its host fixture. The same
display owner and PCI memory decode must survive into resource
verification, and captured timings and duty must agree before the
panel can light. A native AFCTL write still depends on independent
GPU memory retirement and native recovery of all reset resources.
The open Wi-Fi and WebCore PRs have distinct scopes.

The joined host fixture now models AF reset, T12, PPS and PWM
reprogramming, and both reference CRCs under the original owner.
The source refuses panel power if the restored resources are missing
or changed, and keeps the backlight dark on duty drift detected after
the final CRC. Native hardware evidence covers the isolated rehearsals.
[Joined fixture](../intel-bdw-edp-recovery.md#joined-pci-reset-and-panel-recovery-fixture).

### Display power and clock recovery after decode reopen

PR301 on main `4016abf0` owns the bounded Broadwell display-well
and clock-register recovery in `kernel/diagnostics` and its joined
host fixture. The Air's captured 675 MHz LCPLL selection should
survive Device 2 FLR. The provider will require that exact locked
state, own the original display exclusion with memory decode
reopened, reacquire only the driver well request and restore the
known timing encoding and LP clock gate before PPS/PWM recovery.
The joined fixture now exercises both a cold well with default timing
registers and a firmware-powered well with its timing intact. It requires
the original PLL and verifies the driver request and clock readbacks
before PPS/PWM writes. Native requester retirement, an adapter for the
reopened hardware resources, and a physical FLR remain open.
Wi-Fi and WebCore have distinct scopes.

## Owned blitter completion observed on Ubuntu

On the Air7,2 Broadwell GPU, the i915 probe observed 20 fresh 64-bit post-sync
markers and their earlier writes through private PPGTT mappings before calling
the userspace wait ioctl. Ten controls submitted the earlier write alone and
kept the marker at zero. SrvrOS still needs a native provider for its private
command mappings, completion and retirement.
[Ubuntu blitter check](../intel-bdw-bcs-flush.md#physical-ubuntu-reference-probe).

## Native graphics memory arbitration diagnostic complete

PR301 release `9b727e958b7591d3` returned automatically and closed as
`DIAGNOSED`. The graphics memory arbiter reported all six documented
request groups allowed and idle in all three samples. The sample after
all five engines reached Ready for Reset showed the same permission mask
as the one before preparation. Both display packets and all 129 checked
translations were preserved. USB integrity, recovery and the consumed
one-shot verified. An independent completion witness is still required
before a writable GGTT interval can be granted.
[Native arbitration result](../intel-completion-prerequisites.md#native-graphics-memory-arbitration-result).

## Firmware interference detection added to the held GT owner

On main `4016abf0`, PR301 adds a read-only SMI counter check before the
Air7,2 full-GT bootstrap stores and borrow retirement. Ubuntu read the
counter on all four logical CPUs on this unit. The host fixture injects a
count change at every checkpoint and verifies that the original GT owner
stays pinned. Release `fd9743c1fe226cd4` passed both exact-stage QEMU cases.
QEMU refused the native bootstrap before sampling the counter. It saved and
reset with a workspace, and halted visibly when the workspace was missing.
The later native arbitration run sampled the counter 19 times through
retirement and observed a stable count of 12. This covers the boot CPU
checkpoints in that run. GGTT access and GPU completion still need their own proof.
[Firmware interference check](../intel-completion-prerequisites.md#firmware-interference-check-inside-the-original-gt-owner).

## First-page physical disjointness checked

PR301 now joins the candidate's original target to the inherited primary image
and translation tail. The latest archived runs agree that the original points
into firmware-reserved stolen memory and is physically distinct from the 1,484
sampled display pages. The new kernel and collector checks refuse a candidate
that aliases a display page. Host qualification and replay cover the new
check. A live firmware and GPU ownership provider is still required before
the first write. [Physical backing check](../intel-bdw-primary-range.md#first-candidates-original-physical-backing).

## Native GT pipeline and L3 acknowledgement observation complete

PR301 release `9d2b6c6ea286892a` captured three message snapshots and returned
to Ubuntu automatically. All five Prepare for Reset requests reached Ready
for Reset. The samples showed no engine flush-and-block acknowledgement or L3
flush acknowledgement. All 18 reads completed, the three temporary aliases
retired, and USB integrity and recovery checks passed. The run closed as
`DIAGNOSED` under the wider timing policy. Outstanding GPU accesses, prefetch,
and cache completion still need an independent hardware witness before GPU
ownership can be granted.
[Native wire12 result](../intel-completion-prerequisites.md#native-wire12-result).

## Native auxiliary display-reader observation complete

PR301 release `19e263fec39500ce` captured matching control and status words
for VGA, framebuffer compression and eDP panel self-refresh while the
original requester hold was in force. Both samples showed all three paths
inactive. All eight temporary auxiliary aliases retired, all 129 checked
translations matched, and the Mac returned to Ubuntu automatically. The
USB integrity and recovery checks passed. The run closed as `DIAGNOSED` under
the wider diagnostic timing policy. The next ownership checkpoint needs
evidence that outstanding GPU accesses and prefetched reads have drained and
that cache effects have completed before a writable GGTT interval can be granted.
[Native wire11 result](../intel-bdw-primary-range.md#native-wire11-result).

## Native post-maintenance primary display footprint

PR301 release `2945aece351aa904` captured two matching live primary geometry,
reader and display-well samples after reset and memory maintenance, while the
requester was still inhibited. The 112 DWORD reads matched the original
display records and all ten temporary aliases retired. The laptop returned to
Ubuntu, and automatic collection passed. The wire11 follow-up added the
VGA, FBC and PSR register observations in the same held window.
[Native wire10 result](../intel-bdw-primary-range.md#native-wire10-result).

## Native preservation of the inherited display translation tail

PR301 release `12d3110bd495bbc2` completed the wire9 trial and returned to
Ubuntu automatically. The 128 inherited display-tail PTEs and one prospective
GGTT slot matched before and after reset and memory maintenance. Both
exact-image VM checks and all nine local validation jobs passed. The initial
collection needed a read-limit correction for wire9. The reviewed collection
verified the raw checkpoint and USB integrity and closed as `DIAGNOSED`.
Pipeline, cache and display-reader completion remain prerequisites for a PTE
write. See the [native result](../intel-bdw-gt-bootstrap.md#native-wire9-result).

## Bind GGTT publication to the transferred entries

On main `4016abf0`, PR301 binds the original PTE vector in
`scanout_transfer` to every child publication and restore. The one-page
fixture refuses drift before a write and retains exposed backing if its
restore vector no longer matches. The two-buffer fixture verifies that a
conflict in the second buffer's translation tail also blocks the first
buffer from publishing. The first physical write still requires a live
native GGTT owner with all requester, cache and display-reader prerequisites.
See the [transfer contract](../scanout-transfer.md#capture-and-maintained-ownership).

## OS-allocated scanout backing

On main `4016abf0`, PR301 adds an explicit translation tail to the existing
private scanout allocation, mapping and retirement path. The Air7,2 linear
surface has 1,350 image pages and 128 tail pages per buffer. The host fixture
uses two independently backed buffers with aligned GPU bases and verifies
exact restoration across the full interval before releasing the owner.
The native GGTT interval owner, cache/DMA completion and first live plane
transition remain dependencies. See the
[private backing contract](../scanout-memory.md#broadwell-translation-tail).

## Native scanout ownership gate diagnosed

PR301 on main `4016abf0` covers the isolated ownership gate. The native v55
trial from `c767ee23`, release `42cdc13b60340ddd`, closed as `DIAGNOSED` in
session `session-00066087a8a5365f-00`. Both PCI samples agreed, with bus
mastering enabled and transaction pending clear. The 42 fresh display-reader
words matched the earlier sample. The first unmet condition was an explicit
firmware transfer for the two 6 MiB spans. The CPU guard closed and the display
exclusion unpinned in 35.624 ms, with all 64 temporary aliases retired and
zero GPU control or pixel writes.

The matching session, prior USB files, offline allocation and installed
recovery checks passed. Current `42cdc13b60340ddd` and recovery
`9aa8dbf6fbda8252` verified after the return to Ubuntu. See the
[native gate result](../intel-bdw-stolen-scanout.md#native-v55-ownership-gate-result).
The next design step is to establish a source for live scanout ownership.
The [roadmap](../intel-tearfree-roadmap.md#existing-mapping-reservation-bridge)
records what must be proven before a first flip.

## Native CPU mapping guard lifetime complete

Source `e4d7772e`, release `7daeada549485c7e`, v54/wire7/configuration8,
completed the CPU mapping guard diagnostic in session
`session-00066087356fa4c7-00`. The original display exclusion stayed pinned
through guard acquire, check and close, then unpinned cleanly. Each whole-root
walk checked 110 table paths, 56,320 entries and 47,472 leaves. The guard took
24.119 ms and both full passes stayed within their original two-second limits.
All 59 temporary aliases retired. See the [native guard result](../intel-bdw-cpu-backing.md#native-guard-result).

The run is `DIAGNOSED`. Raw receipts, media preservation, all 1,621 prior USB
files apart from expected metadata, four new logs, offline integrity and the
installed recovery and consumed one-shot checks passed. At that checkpoint the release was
`7daeada549485c7e` with recovery `9aa8dbf6fbda8252`. Firmware, DMA, cache and
display-reader ownership remain prerequisites for writable scanout buffers.

## Native CPU backing admission diagnostic complete

On baseline4016abf0, PR301 adds the native provider's CPU backing guard:
firmware-map/PMM reservation checks for both complete candidate spans and a
bounded whole-root search for any existing CPU alias. Scope is the VMM
read-only reverse walker, isolated stolen probe, actual-core fixtures and its
versioned collector/workflow. Existing unique-alias callers keep their original
contract. No target RAM is read or written, no mapping is changed and no
firmware/DMA/cache/display-reader right is issued.

Source `bc8af8e1`, release `6771b4c6bb8713cc`, v53/wire6/config7, run
`air-stolen-cpu-backing-20261117`, session `session-000660858468bf7b-00`
[completes the CPU backing diagnostic](../intel-bdw-cpu-backing.md#native-result).
Both complete6MiB candidates have1,536 reserved firmware carriers and reserved
PMM tags, with no uncovered/other/framebuffer page. The actual whole-root walk
checks110 table paths /56,320 entries /47,470 leaves and finds no intersecting
CPU alias. The CPU phase takes22,924us; both original passes660,826/705,920us
remain below2s. All59 metadata aliases retire with no writes or retained state.

All7 frozen jobs and both exact-stage VMs passed. Matching raw/checkpoint/source,
all1,617 prior USB files apart from expected metadata, four exact new logs,
offline integrity and fresh recovery/default/consumed-one-shot checks verify.
The run is `DIAGNOSED`;19 native evidence files are independently sealed outside
build. At that checkpoint the installed pair was 6771/9aa8. The CPU observation
establishes backing eligibility for the maintained VMM guard described above.

After collection, the standalone generated USB image was losslessly archived
and verified before removing its build copy. The inactive1070 EFI copy was
removed only after full equality with its independent bank and current/recovery/
GUI/protected checks. Banks, raw evidence and the current6771 stage remain.
Root/EFI free space was 644/207 MiB at that checkpoint.

## Native reader/cache preflight complete

Source `2d7b164b`, release `10703e82a2760453`, v52/wire5/config6, run
`air-stolen-owner-final-20261117`, session `session-00066083dd93046c-00`
[completes the live reader/cache diagnostic](../intel-bdw-stolen-scanout.md#native-v52-reader-and-cache-observations-complete).
Both full census passes finish in830,295/406,653us below the unchanged2s bound;
all59 aliases retire, with zero writes/refusals/retained resources. Only primary
A is enabled; cursor/sprite readers are disabled, programmed/live addresses
agree and no sampled starting address hits a candidate. Both complete6MiB
physical spans have MTRR UC0 and effective WC1 at the existing PAT slot5.
Other PAT slots resolve UC0. This is hypothetical CPU policy, not a writable
alias, GPU cache/visibility guarantee or maintained reader retirement.

All7 frozen jobs/both VMs, matching raw/checkpoint/source, USB preservation,
offline integrity and fresh recovery/default/consumed-one-shot checks pass.
The run is `DIAGNOSED`;19 native evidence files are independently sealed outside
build. At that checkpoint current1070/recovery9aa8 and accepted GUI/banks remained.
The v53 result above supersedes the current installation. Next implement the
original live firmware/DMA/cache/all-reader ownership
provider and reservation before the first writable CPU alias. Do not repeat
this completed snapshot or turn saved packets into live authority.

## Earlier private CPU context image milestone

Source `4ce676bd`, release `08ae0d63f7b821c4`, profile `intel-bcs-context-v46`
/wire8, run `air-bcs-context-isolation-20261117`, session
`session-0006607c842689c0-00` completes one original kind2 epoch0→1
[CPU context-image lifetime](../intel-bdw-bcs-context.md#native-result-one-cpu-image-lifetime-complete).
All46 frozen validation slots and both exact-stage VM paths passed before boot.
The matching raw session and original checkpoint reparse strictly; the run is
`DIAGNOSED` and732 independently verified evidence files are banked outside build.

The complete16KiB ring/HWSP/register/completion candidate is constructed and
verified before GPU exclusion, checked at both original held-source guards,
then checked and erased only after actual GT/HDA/outer retirement. All four
CPU aliases retire,2048 zero QWords verify and the original four pages release
once, with DMA57→57. The two temporary UC aliases and15 original GPU aliases
also retire. Proposed GPU addresses remain unmapped; no command is submitted.

| Clock | Observed | Existing practical limit |
| --- | ---: | ---: |
| Preparation including guarded return | 219.532 ms | 250 ms |
| Largest original GT maintenance phase | 77.210 ms | 100 ms |
| Original GT total | 379.409 ms | 500 ms |
| HDA total | 399.125 ms | 750 ms |
| Outer total | 451.007 ms | 1000 ms |
| CPU arena setup / held / cleanup | 87 / 401 / 82 us | Existing parent and100 ms setup/cleanup |
| Image construction / erasure | 9 / 2 us | Inside the original CPU arena bounds |

The same owner completes both reset pulses/five cancellations, all32 fences and
inherited display/backing preservation. Its memory child completes remapper DR/DW
in36.987ms and System Agent GGTT invalidation in2.321ms (83.119ms child).
All1,590 prior USB files preserve apart from expected metadata; three exact logs
yield1,593files/187sessions. Boot/preflight/exit are9,204/39,096/74,581bytes,
within96KiB. Offline fsck/allocation/writable/headroom, unchanged boot region,
installed/banked recovery, Ubuntu default and consumed one-shot pass.

At the accepted CPU-image checkpoint current08ae/recovery9aa8, acceptedf0a8
and protected installed releases remained. The later census installs9fbb as
current under the unchanged9aa8 recovery; independent accepted banks remain.
Prior a382 remains independently banked; only its equal inactive EFI/staged
copies were pruned to make room for the next read-only image.
USB is unmounted, host volume is1%, this profile is silent and no reboot is armed.
Review current root/EFI capacity before staging; generated copies are retired
only after full comparison with the independent bank.
Only inactive installed/staged434e duplicates were removed after full equality
with its independently verified external bank; bank/raw evidence remain. Preserve
dirty `build/repro-7032f10` and all accepted payload/evidence banks.

This accepts CPU image construction/preservation/retirement in one original
hardware lifetime under the explicit practical policy. It does not accept the
historical stricter preparation/GT limits, actual executable LRC/mode/cache
policy, GPU mappings, DMA/cache/prefetch/firmware/display-reader ownership or
native tear-free. All eight obligations (mask255) remain, with zero managed GPU pages/PTE
writes/submissions. Enabled entry for this source and repeatability remain open.
The prior zero-arena result remains in the [dated journal](macbookair7-2.md#native-full-gt-private-cpu-arena-completes).

## Earlier native layout census

Source `aad02bb5` / release `aa2c4bed41ec15f4` / v51/wire4 / session
`session-00066082b1847677-00` completes the
[read-only existing-mapping census](../intel-bdw-stolen-scanout.md).
An isolated main defers user init for the exact terminal recipe; the unchanged
sole-root and alias checks now pass. Both complete11,776-entry vectors agree.
The passes take479.746ms and232.507ms within their original2-second bounds.
All53 CPU mappings retire, exclusion releases, and there is no retained alias,
refusal, clock failure or GPU write. Strict UC3,107 cache checks,70,770 alias
checks,23,552 translation checks and8 metadata reads verify.

| Range | GPU interval (exclusive end) | Physical interval (exclusive end) |
| --- | --- | --- |
| Complete inherited fence | 0–0x2200000 (34MiB) | 0x8c001000–0x8e201000 |
| First6MiB candidate | 0x2200000–0x2800000 | 0x8e201000–0x8e801000 |
| Second6MiB candidate | 0x2800000–0x2e00000 | 0x8e801000–0x8ee01000 |

These are observed existing translations within sampled stolen-memory bounds,
not allocated/free buffers or transferred firmware memory. Sampled FBC/PSR gates
are clear; maintained DMA/cache/prefetch/display-reader ownership remains open.
The candidate cold alias preflight retires before any metadata load.

All7 frozen steps,27 census/boot/VMM/receipt methods,197 source/return methods,
22 additional legacy boot dispatchers and both exact-stage VM paths passed.
Exact four raw files/recipe/journal/exit, prior USB contents, boot region,
offline integrity and fresh installed/banked recovery/default/consumed-one-shot
checks pass. Raw hashes/checkpoints are reparsed before the run closes DIAGNOSED;
self-contained native evidence is independently sealed outside build. At that
checkpoint currentaa2c,
recovery9aa8 and accepted GUI/protected banks remained; USB was unmounted and no
trial was armed. Earlier refusals and startup-conflict evidence remain in the
[dated journal](macbookair7-2.md#native-pre-init-read-only-census-completes).

The next bounded milestone is explicit original-lifetime borrowing of these
candidate spans, including firmware reservation and maintained engine/DMA/cache/
prefetch/display-reader exclusion before any RAM store. Then bind exact CPU
aliases/visibility, the first inherited-X-tiled-to-linear primary transition,
actual live latch and independent old-reader retirement, followed by compositor,
restoration and endurance qualification. Keep the first-write refusal until the
required live ownership witness exists. A stable layout or CPU image is not that
witness; native tear-free remains unaccepted.

The [primary-A flip core](../intel-bdw-primary-flip.md) is host-qualified for
10,000 single-leg cases plus rollback/CRC trials, bounded polling and live-latch/reader
handling, but has no native caller. All broader bootstrap ownership obligations
remain open. Ordinary desktop startup is unchanged; this exact terminal image
has its own recipe-gated pre-init dispatch.

Integration main4016abf0 and draft PR301 own this scope. PR19 Wi-Fi and PR379
WebCore do not overlap; no agents/chats were contacted or Actions requested.

## Existing-mapping borrow backend: host-qualified

The [reservation backend](../intel-bdw-stolen-borrow.md) now binds an original
live source/provider/root/epoch and the exact classified pair to the existing
scanout_memory lifecycle. It pins real CPU display exclusion, registers children
before callbacks and stops new CPU borrows while original users drain. Returning
a child never frees firmware RAM or returns the outer reservation; final return
requires fresh provider proof. Missing rights refuses before admission; later
uncertainty retains the original source, backing and exclusion.

The actual backend/memory/hold/exclusion pass7,360 cases,16 runtime-detected
compiled controls, fatal sanitizers and native2KiB frames, with the existing
memory/hold/transfer/handoff regressions passing. It is excluded from ordinary
image linkage and has no native ownership producer, CPU alias or RAM/PTE writer.
No new trial is armed. Next supply the live reservation/firmware/DMA/cache/reader
provider specified in the contract; the completed census is historical data,
not that live source. PR301 owns the software bridge; other device scopes remain
unchanged and no Actions/other agents were used.

## Qualified software prerequisites

The [mapping transaction](../intel-managed-memory-plan.md) supports the existing
practical250/500/750/1000ms aliases, retaining both legacy policies and nested
100ms transfer/publication caps. Three policies pass26,712 composed cases,
25 compiled controls, fatal sanitizers and2KiB native compiler frames.

The [primary-range classifier](../intel-bdw-primary-range.md) passes18,216 cases,
12 controls, fatal sanitizers and native frames/image isolation. It includes tile
padding,256KiB alignment,128-PTE display tail and full protected-fence separation.
Saved-Air replay is offline geometry, not a live reader/ownership token.

The [primary flip protocol](../intel-bdw-primary-flip.md) has no native caller.
Its finite9-read polling batch and100ms original operation bound cover arm and
live-latch checking without a frame-wait loop. It supplies no old-reader
retirement, GPU mapping or native tear-free grant. Related full-fence geometry,
100,000 buffer-lifetime interleavings and publication/restore regressions pass.

The [submit port](../intel-bdw-bcs-submit.md) and actual joined flush/nonce cores
pass2,519 port,2,326 flush and35 joined cases per policy,24 new plus24 existing
controls, fatal sanitizers and native frames. Port issuance is separate from
command completion and retirement; all partial/uncertain effects retain backing.
The new blitter driver uses the submit port. Calling it during a physical
SrvrOS boot requires the live range and exclusive engine owner described above.

The [CPU image codec](../intel-bdw-bcs-context.md) passes4,463 decode/all-word-
corruption/input cases and11 controls. The actual context adapter passes72 new
and292 original retained-prefix faults on two modeled routes, three native
controls, fatal sanitizers and2KiB frames. The complete PCI matrix passes8,237
fault cases. All42 prior frozen slots remain among the46 qualified slots.
Earlier failed candidates and staging/collector history remain in the
[GPU qualification history](macbookair7-2-gpu-history.md) and dated journal.
