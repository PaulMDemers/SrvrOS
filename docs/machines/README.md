# Per-machine development records

See the [device compatibility matrix](../device-compatibility.md) for the
December 2026 comparison across all recorded models.

Follow the [coordination guide](../agent-coordination.md) for shared ownership,
PR integration and handoff checkpoints. The [Air profile parity review](../air-profile-parity.md)
compares Air7,2/Air6,1 source support and independent acceptance.

One agent develops locally on each Ubuntu machine. Start with the
[Ubuntu device-agent guide](../ubuntu-device-agent-setup.md), then update the
matching record before the first physical trial. The
[expansion plan](../apple-hardware-expansion-plan.md) is shared planning; these
records own observed configuration and acceptance for each model/unit.

The [Apple Silicon build host](apple-silicon-build-host.md) has a separate
[macOS setup](../macos-development.md). It builds and emulates x86_64; its VM
results do not add a native ARM64 machine to the hardware support table.

| Model | Record | Current evidence |
| --- | --- | --- |
| MacBookAir7,2 / A1466 | [current status](macbookair7-2-current.md) · [dated journal](macbookair7-2.md) | Active reference with partial desktop and device acceptance. Release `f69b7e1b56d7ee8d` passed the [first independent hardware flip and return](macbookair7-2.md#first-independent-hardware-flip-and-return). Release `0f62508f7c6b0c8c` passed [hardware-paced desktop presentation](macbookair7-2.md#hardware-paced-desktop-presentation) on the internal panel. Release `2527fafbed9c7d73` passed [ordinary Home startup and reopening](macbookair7-2.md#ordinary-home-presentation). Release `952156f32b241cb8` [sustained 59.995 FPS for 12.134 seconds](macbookair7-2.md#sustained-home-presentation). Native GPU submission remains open. The direct Edimax USB adapter passed [cold and warm WPA2 reconnect](macbookair7-2-current.md#warm-wpa2-and-reconnect) on channel 161, [HTTP with file I/O across an orderly replug](macbookair7-2-current.md#http-workspace-files-and-same-port-replug) and [automatic Home recovery after active removal](macbookair7-2-current.md#live-edimax-removal-and-automatic-recovery). |
| MacBookAir6,1 | [macbookair6-1](macbookair6-1.md) | Native desktop/input, bounded concurrent USB work, rerun refusal and speed/acceleration persistence accepted; brightness 5–100% and bounded speaker/headphone playback accepted; parked battery sampling, AC transitions, observed alarm refresh/retirement and bounded battery/Text USB-image coexistence and short mounted Home sampling accepted; bounded Home Text/Start/Stop and three-minute continuous desktop capture and attended AC indicator updates accepted; default battery startup remains off; opt-in ordinary monitoring and a 22-minute combined battery/brightness/audio/sensor session accepted with file persistence and clean retirement; automated and attended combined reopen accepted after integrity-preserving heap optimization (four attended lifetimes, 3.60–3.79 s startup, Text/Files work and clean retirement); bounded 30-minute audio/disk/app stress with three screenshots passes 703 app cycles and clean exit under unchanged limits; read-only CPU package power/active-frequency console and battery-owned desktop idle/app/recovery phases accepted, with 13 automated app cycles, valid power/temperature/worker coverage and clean retirement; event-driven desktop worker waits accepted with zero lifecycle timeout wakes in idle/apps/recovery; measured package power remains about 4.1 W; battery supervisor event waits also accepted with zero timer wakes and no covered idle/recovery switches; read-only hardware idle residency capture accepted across 30-second idle/load/recovery phases, with valid zero core C3/C6/C7 and package C2–C10 counters; read-only idle-entry/firmware audit confirms HLT entry with unchanged permissive C10 package limit but zero deeper residency; native CPU0 topology/BSP/MONITOR prerequisite capture accepted, with support enabled; explicit shallow MWAIT trial accepts 32 returns, 9.971 ms maximum masked wait and mandatory HLT fallback under unchanged limits; bounded C3-hint trial also passes wakeup/fallback (9.968 ms maximum) but observes zero core/package C3 residency; separate explicit AP ownership accepts 96 native MONITOR/C1 mailbox exchanges across three APs with maximum measured acknowledgement 2 us, zero faults and terminal retirement; bounded coordinated C3 now records positive residency on both physical cores in all 32 rounds, maximum whole round 9.983 ms, clean HLT fallback and AP retirement; read-only package audit accepts C2 residency in all 32 short rounds (about 99.54% of those brackets), unchanged 67.584 us IRTL and 25 stable PCI snapshots; package C3 remains valid zero and its blocker unidentified; RC6 series capture completed but strict timing acceptance still fails (about 0.0932% nominal excess), with policy and limits unchanged; a separate read-only Ubuntu reference observes package C3 at 13–14%, without resolving the SrvrOS blocker or RC6 timing; native display-well endpoints show the BIOS request set; final-only receipt placement is physically accepted with all direct exit proofs retained, compact final telemetry is also physically accepted with all 15 power/idle/entry samples and source-matched stress coverage, while strict RC6 timing still fails (about 0.0966% excess); bounded native 26-control endpoints are accepted with pipe A/eDP/DDI A routing and disabled sampled fitters/other buffers, and two eight-control display-audio/IRQ endpoints now survive directly with sampled outputs disabled and all IRQs masked/disabled; display HDA now has two valid native snapshots with command/position DMA and both stream RUN bits clear while the controller is out of reset; a no-write owner dry run now physically verifies the expected seven-unknown refusal and clean software retirement, with zero hardware authority; native primary-A/framebuffer endpoints and 1,056 contiguous aperture-page mappings are observed; two native 1,056-entry Haswell GGTT vectors agree and point into firmware-reserved stolen RAM with verified temporary-window retirement; subsequent version-2/3 captures observe raw CPU TILECTL zero twice with ten maps retired, and version3 observes 32 matching fence rows under the exact Haswell Linux model (only row0 active); a native firmware-only capture also observes two matching pinned DMAR copies and all 42 boot-catalog entries, with the declared VT-d pages in a catalog gap; a subsequent read-only CPU/cache capture observes two stable PAT/MTRR/control contexts and eight matching RAM page-table walks, with the candidate HHDM and private aliases absent and the covering MTRR UC; the subsequent pre-user-init alias/NX census saved a bounded failure at the unchanged 64-table cap, so exhaustive aliases and mapping permission remain unproved; the first opt-in v5 checked ECAM trial then halted before PCI/USB during adoption (state5,35949 words), with all prior USB files preserved; the instrumented follow-up observed one valid early adoption in98.684ms but still exhausted64 census tables; deferred full-capacity process mapping storage then removed96MiB of static BSS, with one native adoption in93.775ms and a complete30-table first pass, but the strict second pass refused a raw accessed-bit change; bounded guarded first-touch preparation then passed the full native profile with93.608ms ECAM adoption and exact30-table snapshots in40.181ms including preparation, accepting boot-only mapping and sole-managed-root context with unchanged limits and no VT-d resource/read or ownership grant; the subsequent explicit window-only profile now physically completes fresh admission, exact mapping and verified retirement/claim release in77.402ms within the unchanged100ms bound, with zero target accesses; the later two-pass A-preseeded zero-load qualification also accepts exact raw graph equality and retirement in82.610/82.379ms with unchanged limits, followed by native acceptance of the guarded read-only register sampler as summarized below; translation state, resource admission, reference-count discrepancy, GT/full-path swizzle and real ownership remain unbound; actual ownership and unused-well proof remain open; ordinary boot still manages CPU0 only, and package-level idle, sustained policy and longer endurance remain pending; exact-source isolated two-pass read-only sampler accepts24 DWORD reads with identical raw samples/graphs, verified retirement and88.955/83.461ms lifetimes; no write/table-walk/ownership grant; ordinary desktop regression on runtimea9e72ecc remains historical FAILED evidence (21 excursions,752.295ms maximum loop); checked user timer-return preemption on runtimefac79995 now passes the native1800-second audio/disk/app/three-screenshot workload with1080 app cycles,56109 valid loop samples, zero excursions,130.032ms maximum loop, zero recorded audio underruns and clean file/allocation/worker retirement; a separate30-second speaker check at25% now has user-confirmed audible working sound, while unattended endurance sound remains unassessed; native write batching on runtime989846b3 also passes1800-second stress with1078 app cycles, three screenshots, zero underruns and120.142ms maximum loop; slowest screenshot improves from43.5s to23.2s (WRITE31.9s to12.7s), with remaining completion latency open; native private reserved append on runtime `51670ae6` now passes the original 1800-second workload with 1,079 app cycles, three exact screenshots, 80 proved copies, zero recorded underruns, 121.468 ms maximum loop and clean file/allocation/worker retirement; screenshot median is 11.05 s, with remaining ordinary admission latency open; runtime `4629fced` now passes the original native 1800-second workload with 1339 app cycles, three exact screenshots, zero recorded underruns, 121.488 ms maximum loop and intact files/allocation/retirement; screenshots still take 7.5–21.7 s and retained exec/fcntl gate waits remain 4.21/5.44 s, so native private-path coverage and latency acceptance remain open; runtime `126a0f18` subsequently provides valid native launch/fcntl diagnostics and 385 private handled results, but the original workload fails its ten-second Files cycle after 442 completed cycles: parent5095 exceeds4096 mappings, exec waits6.41s and legacy helper creation waits4.68s across close; two of three screenshots save, files/allocation remain intact, and full workload/performance acceptance remains failed; the later small launch-owner return on source `7a118678` completes the original 1800-second workload with 1310 cycles, three exact captures, zero recorded underruns, 120.026 ms maximum loop and 1311 launches/final reaps, zero owner errors and no retained exec admission wait ≥100 ms; full diagnostic acceptance remains incomplete because only one of two required completed live sidecar-equality samples survives; prior files/allocation pass, while a joined 4.500 s network-status admission wait, unbound worst-close delay and 8.35–23.44 s captures remain open; latest source `07b4efa7` / release `772f95d189e4dcfc` passes the full native 1800-second workload and diagnostic contract with 1328 cycles, three exact captures, zero recorded underruns, both completed live equality endpoints recovered from the final 64 KiB log, and clean file/allocation/launcher/battery retirement; ready/close are 0.941/1.470 s and captures 6.59–7.32 s, while a 419.979 ms maximum loop remains within 500 ms but its 411.886 ms control phase needs internal attribution; subsequent source `fb8247d5` / release `bfe6ca6ff45fe078` passes the original 1800-second workload with 1306 cycles, three exact screenshots, zero recorded underruns and final-log-only control companions; all 53765 loop samples are valid, with 127.140 ms maximum and 46 us control in that loop, so the prior stall did not recur and its cause remains unproved; child exit at 5.64 s and screenshot lifetimes 6.60–12.81 s remain performance targets; subsequent source `2eaea67b` / release `d26b9b1b2a825384` fails the original ten-second Files cycle after 880 completions, with explicit worker directory waits 4.866/7.790 s and third screenshot completing only during failure cleanup; all 36853 observed loops stay within 500 ms (121.565 ms maximum) and prior files/allocation remain intact, but no full-workload or native latency acceptance is granted; all limits unchanged; subsequent source `29f0dc24` / release `ba1a402c381b7a94` completes the original 1800-second workload with 1360 cycles, three screenshots, zero recorded underruns and 121.186 ms maximum loop, with all prior files/allocation intact; directory fix validation still fails because an outer namespace dispatcher acquires ownership before the prelude (handled/entries 0/0), so original workload acceptance is separate from unaccepted native directory admission; all limits unchanged |
| MacBookAir6,2 | [macbookair6-2](macbookair6-2.md) | Synchronized USB Home, continuous trackpad service and repeated launches verified. One regular Home session confirmed battery/AC, sensor, lighting and audio services. Private Wi-Fi build connected and obtained a DHCP lease. Manual Ping fix verified in QEMU only. Internal SSD opt-in read-only. |
| MacBookAir7,1 / A1465 | [macbookair7-1](macbookair7-1.md) | Native tear-free 1366×768 Home startup and reopening, keyboard, trackpad, USB persistence and automatic Ubuntu return verified. |
| MacBookPro8,1 | [macbookpro8-1](macbookpro8-1.md) | Native console, 1280 × 800 desktop, built-in keyboard and trackpad, and Ubuntu return verified. The [isolated two-buffer trial](macbookpro8-1.md#december-14-native-motion-results) ran two smooth 160-frame sweeps at 59.87 fps with no missed refreshes. The [corrected interactive trial](macbookpro8-1.md#panel-fitter-correction-return) latched 3,548 flips and restored the original display twice. The second session exited by keyboard, leaving its menu exit unverified. The [ordinary desktop trial](macbookpro8-1.md#december-15-ordinary-desktop-native-return) confirmed 2,592 of 2,592 flips, both menu exits and zero drag intervals over 25 ms across two native sessions. The [tear-free lid sleep and wake trial](macbookpro8-1.md#two-wake-native-pass) passed two consecutive S3 cycles in the same Text session with networking inactive. All 937 flips latched, all three GPU releases passed and the console returned cleanly. Text saved and reopened a file on the live EHCI flash workspace. Settings brightness, right-speaker sound, read-only CPU temperature and fan telemetry, and battery/AC disconnect and reconnect passed native checks. The unit's broken left speaker limits stereo verification. The dedicated lid trial passed native S3 suspend, lid wake, and post-wake USB recovery. Ubuntu verified both flash reports for the lid trial and each provider trial. |
| MacBookPro11,2 / A1398 | [macbookpro11-2](macbookpro11-2.md) | Native desktop, keyboard, trackpad, brightness, speaker audio, CPU and two-fan telemetry, and USB Ethernet accepted. [Offline Unified Home](macbookpro11-2.md#standard-offline-unified-home) is the standard profile on the captured board with 2× page flipping, accelerated input and persistent USB Home. Edimax, Realtek and Netgear passed [individual USB Wi-Fi release checks](macbookpro11-2.md#usb-wi-fi-release-check). Same-boot adapter switching awaits hardware qualification. |
| MacBookPro11,3 / A1398 | [macbookpro11-3](macbookpro11-3.md) | Planned; no local inventory or physical results |
| MacBookPro12,1 | [macbookpro12-1](macbookpro12-1.md) | Native console, command input and Ubuntu return observed. Operator confirmed a native USB workspace mount through the Genesys hub. Desktop launch and keyboard exit confirmed. Type 4 contacts, button frames and USB report persistence verified. Basic pointing, physical clicks and two-finger scrolling observed. General desktop use, USB Text persistence and desktop exit observed. Read-only CPU temperatures, single-fan RPM and screenshot persistence verified. 2× scale, battery reporting on AC and logged charger transitions verified. Visible 5–100% display brightness control and exit restoration verified. Built-in speakers and volume changes verified. Keyboard backlight and ambient light updates observed. Automatic EFI observation return confirmed. Hardware flipping and Wi-Fi remain blocked. Zero-volume silence, headphone switching and light taps remain unverified. |
| Macmini7,1 / A1347 | [macmini7-1](macmini7-1.md) | Planned; no local inventory or physical results |

Latest Air7,2 v27 trial (`cef27b1c` / `127a222d11cc79fc`) verifies a bounded
enabled-entry suboperation, then safely refuses reset/requester admission from
nonzero geometry. The full sequence remains incomplete; all alerts, return
integrity and unchanged recovery are recorded in the unit ledger. No sibling,
requester, managed-memory or native tear-free acceptance is inferred.

Use the [record template](TEMPLATE.md). Put portable observations, source
commits and acceptance summaries in Git. Keep raw inventories, images, local
mount paths, UUID/reboot state and full logs in the machine's ignored `build/`
records, with accepted recovery copies outside `build`. Do not commit secrets,
serial numbers or private documents. If there are multiple units of a model,
give each its own labeled record rather than overwriting another unit's evidence.

Before ending a work block or rebooting, record what is installed, what will run,
where evidence will be saved, whether reboot is armed, and what the next agent
turn should do. On return, collect first and clear stale planned/armed state only
after checking the host. Scripts do not provide cross-machine orchestration.

Updates to shared code should state the touched subsystem, base commit, tests,
physical evidence and remaining unknowns. Integrate through the shared branch's
owner/review process; other machines should record the new base and rerun relevant
regressions. An agent should not assume remote changes or another device's work
have landed until it fetches and inspects the actual commits.

The reference Air7,2 now has a separate [nonzero-geometry reset diagnostic](../intel-nonzero-reset.md)
physically accepted for one bounded original-owner lifetime on source `2efa8028`
/ release `562d35107d14e298`. Its
original kind1 source/epoch/borrow, maintained readiness, strict postconditions
and preservation verify on native hardware, including strict reset-default
geometry, clean retirement and offline return integrity. It does not widen the
legacy zero-geometry gate or any sibling
profile, or grant requester/managed-memory/native tear-free acceptance.

The separate [v29 original live post-reset source child](../intel-nonzero-source.md)
is locally qualified on Air7,2 source `a9418c83` / release
`451cd4d6a9f36faa`: 34-image/core, fatal sanitizer/clock matrices, historical
replays and exact-stage VM persistence/recovery pass. The matching native run
safely refuses an already-disabled kind 2/epoch 0 source before reset admission
or GGTT reads. Full retirement/media/recovery verify; this is incomplete, not
native source acceptance. No memory/claim/requester or sibling acceptance follows.

Air7,2 has locally qualified a separate [v30 original state-aware startup
reset/source](../intel-startup-source.md) image. It binds either actual original
kind 1/nonzero or kind 2/zero entry, preserving each epoch/source/borrow and all
existing limits. Old APIs/images remain strict. One native already-disabled
v30 lifetime is accepted below; enabled-route acceptance, managed backing and
tear-free remain pending. No sibling or historical receipt supplies live authority.

Frozen v30 source `82dd3da8` / release `327a401a69ca3855` passes 35-image/core,
fatal sanitizer/two-route matrices, historical replay, native object and exact
stage VM persistence/recovery checks. Its matching native session
`session-0006601f0dd19f83-00` now accepts one original already-disabled/zero-entry
reset/source lifetime: preparation 97,434/100,000 us, six original GGTT DWORDs
in 3,456 us, complete preservation/return and 14 GPU/HDA1 alias retirement.
Collector-only `c0dcda2e` corrects shared v30 census dispatch; unchanged raw bytes,
original rejection and strict replay proof are sealed. Offline media/recovery
verify; current is v30, recovery retained and no reboot armed. Enabled v30 route
and managed memory/native tear-free remain unaccepted. See the
[latest unit result](macbookair7-2.md#native-v30-original-already-disabled-resetsource-accepted).


Air7,2 now has a hardware-ready [v31 original-source private-buffer
binding](../intel-startup-buffers.md). Native code `876b500e` passes 36-image/core,
fatal adapter/hold sanitizer, nine historical native replay and isolation checks;
host-only staging fix `7c3a7531` passes 111 profile tests with all runtime bytes
unchanged. Exact release `c154f8b4a6534d11` passes EFI/MBR VM persistence/recovery.
Two full private buffers remain held through the actual source/reset/outer root,
then verify and release only after clean retirement. Transfer remains refused
with zero assurances/managed pages and all 255 obligations. Candidate is banked,
not installed or armed; native v31 and tear-free acceptance remain pending.


The subsequent [native v31 Air7,2 result](macbookair7-2.md#native-v31-original-source-private-buffers-accepted)
accepts one original kind 2 already-disabled source/private-buffer lifetime on
runtime `876b500e` / release `c154f8b4a6534d11`: two full buffers remain held through
outer retirement, verify and release exactly once (2,712 pages, DMA57→57).
Preparation is 98,198/100,000 us; full preservation/retirement and media/recovery
verify. Enabled entry and repeatability remain pending. No managed GPU page or
tear-free grant; c154 current, recovery retained, no reboot armed.


Air7,2 source `f638ae7c` / release `8d0181c0ed0a4708` now accepts one native
v32 original kind 2 [registered source-transfer lifetime](../intel-startup-transfer.md#native-original-kind-2-lifetime-accepted):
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


Air7,2 now [accepts one native v33 maintained source-requester lifetime](../intel-source-requester.md#native-result-original-enabled-entry-lifetime-accepted)
on source `a7c84ce5` / release `6f8fea336425b123`: original kind 1 enabled entry,
PCI 7→3→3→7 with inhibited child and full closing validation, 658 us requester
scope, preparation 98,884/100,000 us and complete preservation/retirement.
All 1,500 prior files preserve except expected metadata; three logs yield
1,503 files/157 sessions. Strict raw/native/media/recovery proofs are banked.
Current v33 and accepted v32/prior v31/recovery/GUI/joint/HDA stay installed;
USB is unmounted and no reboot is armed. Disabled v33 route, pending-drain
branch, repeatability and all actual GPU memory/completion/tear-free grants
remain unaccepted. The [unit result](macbookair7-2.md#native-v33-maintained-requester-lifetime-accepted)
records the exact boundary and next ownership work.


Air7,2 now [accepts one native v34 original kind 2 readiness lifetime](macbookair7-2.md#native-v34-original-source-five-engine-readiness-hold-accepted)
on runtime `4fd81b45` / release `90dfc6ca035e19f7`: all five requests held through
child, reverse cancellation/exact restoration, 10 stores/ACKs, 1,352 us engine scope
and full requester/source/RAM/root retirement. Preparation 99,793/100,000 us
leaves only 207 us; no repeatability claim. All 1,503 prior files preserve except
metadata; three logs yield 1,506 files/158 sessions. Raw/strict/offline/recovery
proofs are banked; current v34, accepted v33/v32/recovery retained, USB unmounted
and no boot armed. Enabled v34 entry, pending branches and actual GPU memory/
DMA/cache/reader/tear-free ownership remain unaccepted; all 255 obligations stay.
