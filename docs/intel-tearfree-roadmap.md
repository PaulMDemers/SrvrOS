# Air7,2 native tear-free desktop roadmap

The Air7,2 milestone is tear-free presentation on the internal eDP panel.
Render the desktop into an owned, inactive buffer with the CPU and switch
Pipe A at vertical blank. Qualify the latch, frame progression, primary CRC
and return to the original framebuffer. The seven-slot blitter command
path and wireless-display support are separate follow-ups. For the display
path, establish ownership of the exact scanout backing and translations,
including safety against any inherited reader that can reach those buffers.

This roadmap orders the work in the [managed-memory plan](intel-managed-memory-plan.md).
The [Air7,2 unit record](machines/macbookair7-2.md) owns physical acceptance;
the [coordination guide](agent-coordination.md) governs shared implementation.
It does not accept another Mac's firmware or graphics profile.

## Ordinary Home startup

[Physical startup and reopening passed](machines/macbookair7-2.md#ordinary-home-presentation)
on December 13 with release `2527fafbed9c7d73`. All 814 early submissions
reached the next refresh. The operator saw smooth motion without tearing.

Build with `make -j2 air72-desktop` and stage with
`python3 tools/hardware_boot.py stage --desktop-volume 0ef50236` on the
Air7,2. Standard and basic Home and the two ordinary battery options
select the platform kernel on this host. Other machines and separate
diagnostics retain their recipes. Battery services remain opt-in.
The standard image uses `srvros.desktop=session`, gestures and the existing
laptop services. There are no display capture flags, guided app or automatic
reboot. AIRBOOT still supplies the pre-kernel handoff. The kernel keeps
the visible progress and short qualification flip before device startup.

For standard Home run `python3 tools/test_intel_gt_early_q35.py --release ID`
on the exact staged release. Both unsupported Q35 boots must use the
inherited display and save two sessions. The VM cannot validate panel timing.
On the Air, check Text, pointer movement, a sustained window drag, absence of
tearing and return to the monitor with Control + Option + Escape. Enter
`desktop home` to reopen and repeat. Use `reboot` after exit to sync and
unmount Home. Verify each session's exit log. Expect `display=air72`,
increasing session and frame counts, original front, no fault and released
pins. The driver holds its private pages and MMIO reservations until reboot.
A clean pre-publication refusal may use the inherited framebuffer.
Ambiguous live ownership stays blocked.

The cadence log counts requests reaching the driver within 8,333 µs of
the last private rotation. Compare `one` to `submitted_8333us` and inspect
preparation times and the broader latch and cursor counters. This subset
excludes entry and later submissions. It alone cannot prove a 60 fps lock.

### Sustained motion check

[Passed on the internal panel](machines/macbookair7-2.md#sustained-home-presentation)
on December 13 with release `952156f32b241cb8`. The hardware counter
showed 728 consecutive single-refresh intervals in 12.134378 seconds.
Four adjacent software drag gaps exceeded 25 ms in the session.
The hardware counter covers all content and cannot identify which specific
drag frames fell inside the longest run.

For ordinary Home, save these instructions from Ubuntu before reboot.
The Air opens a blank Text window. Keep AC and the workspace USB attached.

1. Drag the Text title bar continuously in small circles for 20 seconds.
   Watch for tearing, trails or freezes. **Release before pausing** for two seconds.
2. Press Control + Option + Escape and wait for the monitor and saved log.
3. Type `desktop home`, press Return and repeat the drag and exit once.
4. Type `reboot` at the monitor. Back in Ubuntu, collect both sessions.

Compare `intel-desktop-run` for each login. A run of 600 consecutive intervals in
about 10 seconds demonstrates ten seconds of uninterrupted panel-rate
flips. The counter resets on entry and a skipped hardware frame breaks
the run. The separate `desktop-drag` line reports software completion
gaps over 25 ms on adjacent drag iterations. Compare the worst interval
ending at `max_end_us` to `workspace-cost` start and end times.

Regular Home delays its ten-second USB snapshots until at least 100 ms
after the latest native flip. Continuous updates can postpone a snapshot
until motion stops. The worker checks every 100 ms while deferred and
coalesces missed snapshots. Boot and exit saves are unconditional when
logging is available. Battery and diagnostic logging keep their schedules.
Check `workspace-home` in the exit log for retries and periodic attempts.

### Checking an entire drag

For builds with `desktop-drag-trace`, run
`python3 tools/air_drag_report.py FIRST/exit.log SECOND/exit.log` on the
saved Home logs. Each request includes a present call even if all uploaded
pixels matched staging. The driver keeps a per-session index, counts
unchanged requests and records every non-unit Pipe A advance, including
idle gaps. The first rotation after entry can have a longer hold.
The first traced build retained 96 exceptions and 24 software stalls.
Current limits are 128 exceptions, 32 drag ranges and 64 software stalls.
Overflow, mismatched counts or an incomplete exit prevent a pass.

A drag range runs from the first moved frame through the last before
release. Empty input polls do not end it. A pass requires a sustained
600-interval drag averaging 59.9–60.1 Hz. The first move can follow
idle refreshes. Its recorded submission must latch within 25 ms.
Across **all** ranges require one refresh between moves,
no intervening non-motion frames,
no completion gap over 25 ms, and clean hardware handback. Outside-drag
exceptions are counted separately. Pausing while holding a window can
cause a real gap in this test. Release the button before pausing.
A timing pass still requires checking visually for tearing and stale pixels.

`longest_one_refresh_drag` gives the first and last movement request and
the number of consecutive one-refresh intervals between them. A pause
can split a run while the button stays down. The metric never overrides
`drag_lock`. A null result means there was no measurable run or the
records could not establish one. The [December 13 return](machines/macbookair7-2.md#home-drag-after-the-service-and-preview-fixes)
had 927 such intervals before the pause. Its 929-interval hardware streak
also counted frames outside the drag.

For each late movement, compare the previous completion, pointer poll,
draw, first upload, present call and return. Match its sequence to
`intel-desktop-gap` for preparation, arm and latch times. Check
`snap_from` and `snap_to` for preview changes and
`wait_checkpoint_max_us` for time spent servicing work during a wait.
Single-refresh delays appear separately from skipped refreshes. All timestamps
use the monotonic microsecond clock. They measure software observation,
including scheduler delays, without asserting a device arrival time.
The compositor and driver emit these records only on exit.

## Repeated presentation trial

**Passed on the Air7,2 internal panel on December 13.** The v2 and v3
[physical results](machines/macbookair7-2.md#hardware-paced-desktop-presentation)
cover continuous CPU-rendered desktop presentation, trackpad motion,
window drags and handback. The v3 run used hardware completion for all
1,327 switches between private buffers. The mean interval between
consecutive software motion polls improved from 52.988 ms to 17.613 ms.
Ordinary Home subsequently passed the separate procedure above.

The opt-in Air7,2 kernel first runs the accepted single-flip qualification.
It reserves two private 1,484-page intervals at GPU addresses `0x10200000`
and `0x10800000`. Both must still contain the dummy translation throughout
before binding. The firmware surface at zero stays mapped. The desktop
runs after ordinary device startup under SrvrOS driver ownership. This
profile assumes cooperative drivers using the kernel allocator, one
display CPU and no external graphics submitter or mode change. It provides
no protection against rogue DMA or firmware rewriting the device.

The display lease gives one process a linear staging image. Each damage
rectangle marks both sets of 128×8 pixel tiles. An inactive slot consumes
its own pending tiles, flushes those lines and fences before one synchronous
Pipe A surface write. The v2 trial confirmed the new live address and
frame advance, then held each image for two further refresh transitions.
At 60 Hz this limited throughput to about 20 updates/s or less. An unchanged
frame does no copying or flip.

The v3 trial adds a second hardware observation for ordinary rotations.
It polls the sticky primary flip completion bit on Pipe A, after checking
the live surface and frame count. See [Broadwell PRM 2c, pp. 354–355,
1223 and 1255](https://cdrdv2-public.intel.com/690789/intel-gfx-prm-osrc-bdw-vol-02c-commandreference-registers.pdf).
The driver claims only bit 4 of IMR A at `0x44404`, only when masked,
with no pending event and delivery disabled in IER A. It leaves IER and
master interrupt delivery untouched. Each arm requires a clear bit in
IIR A at `0x44408`. A new event is acknowledged by writing just bit 4,
with a posting read and a fresh check of live address, frame and controls.
The [Linux display IRQ handler](https://codebrowser.dev/linux/linux/drivers/gpu/drm/i915/display/intel_display_irq.c.html#1476)
also reads and acknowledges Pipe IIR. The Air trial polls synchronously.

The initial flip and return to the original surface still wait the two
extra refreshes. Both private images stay pinned throughout. If the event
is unavailable at entry, or absent after the full hold, the driver keeps
the v2 retirement delay for subsequent frames. On clean exit it restores
the original mask before restoring either translation range. The compositor
checks for input immediately after a successful present and sleeps on idle
iterations.

Ambiguous
device writes or timeouts block further presentation and retain resources
through reset. A driver refusal is recorded in the USB exit log.

From a clean checkout build and check the profile with the workspace
environment loaded. Use the matching local workspace volume and the
release ID printed by staging.

```sh
make -j2 test-intel-gt-desktop test-display-present test-vmm-kernel-alias test-help-app test-pointer test-trackpad-capture
make -j2 build/intel-gt-desktop/srvros.elf build/intel-gt-early/AIRBOOT.EFI build/initramfs.tar
python3 tools/hardware_boot.py stage --intel-gt-desktop --laptop-probe-volume 0ef50236
python3 tools/test_intel_gt_early_q35.py --release "$release"
```

Both Q35 boots must refuse graphics before desktop startup. The v2 and v3 profiles
require the Apple gesture option and checks trackpad readiness before
opening the interactive session. If the endpoint is unavailable, the trial saves
diagnostics and attempts to return automatically. On the Air
use the attended launcher with AC and the workspace USB connected. Wait
for the test pattern, then follow the Help checklist. Drag a window back
and forth for about ten seconds, scroll, resize and inspect the bottom and right edges. Choose
**SrvrOS > Return to console** to finish. If the pointer stops moving,
use **Control + Option + Escape**. Wait for log save, USB unmount
and automatic return to Ubuntu. If startup or input stalls for a minute,
photograph the last visible screen before manual recovery.

After collection run `python3 tools/intel_gt_scanout.py "$release" "$exit_log"`.
Acceptance requires the original 64-step qualification receipt, at least
three completed desktop flips, one additional retirement for return, 5,936
translation stores, two invalidations, clean process exit and release.
The v2 and v3 receipts also require trackpad motion during the session and
successful presentations with cursor and window movement. For v3 the
verifier checks event use, acknowledgements and restored mask. Fallback
does not count as a fast-path pass. In `intel-desktop-pace`, `one` and
`two` count intervals of one and two panel refreshes. The ratio
`gap_us / gaps` measures mean observed latch spacing for gaps up to
100 ms when samples exist. Longer pauses are excluded. Compare with the
separate software motion-gap measurements used in v2. Only the person
watching the panel can confirm visible tearing or trails.

## Diagnosing a silent early stop on Air7,2

A black screen with no new USB session cannot establish whether the early
kernel reached reset. Use the dedicated observation image first. The
installer seeds a release and nonce in the GRUB and EFI trace files.
Archive the previous files before installation. The helper records its
entry before loading Limine, reserves NVS before surveying graphics, and
records any survey error in the trace. The exit callback performs no file I/O.

```sh
make test-intel-gt-handoff
make test-intel-gt-handoff-q35
python3 tools/hardware_boot.py stage --intel-gt-handoff --laptop-probe-volume "$VOLUME"
python3 tools/test_intel_gt_early_q35.py --release "$RELEASE"
```

Look for `intel-handoff-check` on the display and in the matching USB
`boot.log`. A clean refusal releases the observer token and starts logging.
A retained mapping, lost token or failed safety check can still stop startup.
The last possible observation is `stop=before-wake`. This kernel has no
forcewake, reset or flip entry point. No observation counts as flip evidence.

After returning to Ubuntu, copy `AIRBOOT.ENV` and `AIRBOOT.LOG` from
`/boot/efi/EFI/srvros` before another trial. Decode them with
`tools/air_efi_trace.py` using the recorded release and nonce.
A GRUB state of `loaded` alone only proves GRUB loaded the helper.
Look for the EFI checkpoints and survey error, then the kernel's
handoff summary. Missing evidence leaves later phases unknown.

## Isolating forcewake on Air7,2

Once the handoff observation reaches `before-wake`, qualify the temporary
display audio DMA exclusion and one forcewake cycle independently. The
wake check uses the same EFI transfer, boot CPU, mapping checks and audio
ownership code as the flip. Only the request page is writable among the
15 GPU aliases. It takes two engine and context samples and retires the
aliases and both leases. A lost acknowledgment or ambiguous return can
halt before USB. The EFI trace remains available after reboot.

```sh
make test-intel-gt-wake-check
make test-intel-gt-wake-check-q35
python3 tools/hardware_boot.py stage --intel-gt-wake-check --laptop-probe-volume "$VOLUME"
python3 tools/test_intel_gt_early_q35.py --release "$RELEASE"
```

On the Air, require the matching release, nonce and completed USB session.
The `intel-wake-check` summary must show 15 maps retired, three request
writes, closed and restored owners, and a complete census. Check the two
samples and 92 reads under `intel-wake-census` and the final
`intel-handoff-check` stop of `after-wake`. A saved refusal only establishes
where the trial stopped. Pending work, cache visibility and transfer of the
ring remain separate questions. The wake image excludes ring control,
reset, GGTT stores and presentation.

## Check the disabled ring and GGTT before reset on Air7,2

The physical wake census for release `554306319d25b240` returned two
matching disabled samples. The entry check repeats the census under a
fresh owner, refuses an enabled ring and takes the disabled branch of
the same ring entry used by scanout. It checks two reader snapshots and
a fresh 92-read census, then borrows the GT for the original PCI, cache
and display checks. Only the forcewake request alias permits GPU writes.
The temporary display audio exclusion still applies.

```sh
make test-intel-gt-entry-check
make test-intel-gt-entry-check-q35
python3 tools/hardware_boot.py stage --intel-gt-entry-check --laptop-probe-volume "$VOLUME"
python3 tools/test_intel_gt_early_q35.py --release "$RELEASE"
```

The [entry check](../kernel/src/drivers/intel_gt_entry_check.inc) reads
1,656 entries per pass. These cover the 128-page inherited fetch tail,
one candidate, three second-surface entries, seven firmware command entries,
one driver slot, 32 render slots and 1,484 private framebuffer slots.
Each pass compares every high/low/high read against the expected mapping.
A mismatched word records its slot and both values. The final 39 display
registers must match the first sample. No slot is reserved or published.

For physical acceptance require a matching EFI trace and a completed USB
session with both logs. Check for `intel-entry-check` stage 4, ring 2,
two readers, 92 post reads, one PCI and two display samples, 18 mappings
retired, 9,936 reads, two passes, 3,312 verified entries and a completed
borrow return. Require the restored wake summary and `before-reset` stop.
A clean refusal can save its stage. Lost ownership or an unretired mapping
can halt before USB. Q35 exercises the missing seed and profile refusals.
The full flip must repeat all of its live checks on the next boot.

## Check either captured blitter state on Air7,2

Release `bb1c545b07cb56d0` stopped at stage 1. On this boot only the
empty blitter was enabled. The preceding boot had zero ring geometry.
Use the separate ring check to handle either starting state. The old
entry check remains disabled-only and cannot authorize the new recipe.

```sh
make test-intel-gt-ring-check
make test-intel-gt-scanout
make test-intel-gt-ring-check-q35
python3 tools/hardware_boot.py stage --intel-gt-ring-check --laptop-probe-volume "$VOLUME"
python3 tools/test_intel_gt_early_q35.py --release "$RELEASE"
```

This kernel adds write access to the blitter register page. It uses
the [same ring transition](../kernel/diagnostics/intel_ring_transition.c)
as native scanout and checks the EFI CPU and SMI count immediately before
the store clock. It permits at most one control store. There is no command
submission or re-enable. The ring stays disabled until reboot. The GT
reset, translation writer and display flip paths remain unavailable.

| Initial samples | Required `intel-ring-check` result |
| --- | --- |
| All rings disabled and zero geometry | Kind 2, zero attempts and writes, epoch 0 unchanged |
| Only the empty blitter enabled | Kind 1, one attempt and write, epoch 0 to 1, START stays `0x03eef000`, CTL changes from `0xf001` to `0xf000` |

Compare both `intel-wake-census` samples with both `intel-ring-census`
samples. Require the same 92 words apart from the permitted enable bit,
the returned ring owner, both reader snapshots and the complete stage 4
GGTT and display checks above. Require the restored audio and wake owners,
a matching EFI trace, a completed USB session and the `before-reset` stop.
A refused or uncertain transition cannot start the GGTT check. Unknown
store completion or a lost postcondition can halt before USB logging.
A successful check still grants no authority across boots.

## Post-EFI display-only flip on Air7,2

**One physical round trip passed on December 13.** Air7,2 release
`f69b7e1b56d7ee8d` switched to a CPU-rendered private test image and
returned to the original surface with its primary CRC restored.
The [unit record](machines/macbookair7-2.md#first-independent-hardware-flip-and-return)
identifies the exact source, session and measurements. The later
[desktop trial](#repeated-presentation-trial) exercised repeated buffer
reuse under the same fixed display mode.

The opt-in [scanout kernel](../kernel/src/drivers/intel_gt_native_flip.inc)
uses the revision 10 early AIRBOOT handoff. It assumes cooperative EFI exit
and normal PCI device behavior. Apple initializes RAM, the panel and the
original image. SrvrOS takes over before ordinary display, interrupt-driven
or storage clients start. There is no dependency on Linux or replacement
platform firmware at runtime.

The split follows i915's treatment of the [initial plane](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/i915/display/intel_plane_initial.c)
and [Gen8 GGTT updates](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/i915/gt/intel_ggtt.c).
The existing reset controller parks the engines, resets the GT, establishes
the new epoch and checks the display readers. The driver preserves all
original primary mappings and the active fence. It keeps the peer remapper
active and downstream requesters stopped during presentation. It assumes
no hidden firmware writer reenters. The SMI counter can detect some
violations of this assumption. It cannot exclude SMM or prove historical
BAR delivery or coherent GT writeback. This path grants no execution
rights for inherited command buffers.

The Air passed the physical ring check in release `4937c3ffd2f86a0b`.
It disabled an empty blitter once and checked all 1,656 entries twice.
The `gt-bootstrap-scanout-v3` recipe repeats those checks in the same
wake session as reset. A disabled blitter takes zero writes. The reset
owner takes fresh samples after preflight. No prior log authorizes a
store. This trial omits the separate post-reset MAX_IDLE experiment.
The first two full attempts stopped with a black screen. The second
had a matching EFI trace and no new USB log. Neither identifies a
specific kernel operation.

For the attended v3 trial, watch the upper left of the panel. The
[progress display](../kernel/src/drivers/intel_gt_progress.inc) uses
the existing CPU view of the first 960 pixels of 32 rows after the
boot owner has rechecked the display. It checks the active plane and
CPU mapping before each subsequent update. It never opens a second
console client or tries to draw through a failed lease. If the Air
stalls for 60 seconds, photograph the code (including any letter after
93 or 94), the label and any time in ms, then restart into Ubuntu.
A phone video can catch the last code if the panel goes dark. A number
marks entry into a phase. A guard can also stop the next update before
it reaches the panel.

| Code | Phase entered |
| --- | --- |
| 01 | Check the handoff, wake, engines and ring |
| 10 | Check both graphics mapping vectors |
| 20–28 | Reserve slots, check wireless display, CPU aliases and command pages |
| 30–36 | Check peer remapping, boot surface, firmware routes and render slots |
| 40–45 | Pause GPU bus mastering, park and prepare the engines |
| 50 | Check device traffic |
| 51 | Compare the two PCI inventory samples |
| 52 | Map and pin the peer remapping unit |
| 53 | Drain peer DMA with translation disabled |
| 54 | Allocate and validate the low RAM extent |
| 55 | Check address bounds, cache type and unique CPU mapping |
| 56 | Build, publish to memory and check the DMA tables |
| 57 | Activate translation, drain and verify the new root and firmware routes |
| 58 | Check downstream PCIe capabilities and pending traffic |
| 59 | Stop and verify downstream bus masters, leaves first |
| 60 | Reset the GPU, restore fences and check the new engine state |
| 70–74 | Retire writes and verify memory and mappings |
| 76 | Read the four display power controls |
| 77 | Read VGA, compression, panel self-refresh and eDP routing |
| 78 | Compare pipe A against the original and post-reset samples |
| 79 | Compare pipes B and C and recheck display power |
| 80 | Repeat the power and three pipe checks |
| 81 | Repeat the auxiliary reader and power checks |
| 82 | Classify the plane geometry, readers and translation extent |
| 83 | Check physical backing, translation tail and candidate separation |
| 84 | Match the EFI scanout base and page count |
| 85 | Sample final GPU traffic, reading the video engines through their pinned register pages |
| 86 | Require stable inactive auxiliary readers and reserve image pages |
| 87 | Draw the private image and flush its CPU cache lines |
| 88 | Recheck image ownership and DMA tables |
| 89 | Verify the disabled PCI requester and five parked queues |
| 90 | Check the read-only page samples and panel |
| 91 | Recheck the 1,536 boot surface entries |
| 92 | Check peer PCI state and eight GPU banks |
| 93A | Check the panel and read the first powered traffic sample |
| 93B | Read the 32 pinned render entries, high then low then high |
| 93C | Read the second powered traffic sample |
| 93D | Recheck the panel, SMI count, ownership and shared deadline |
| 94A | Recheck queue ownership, power and the PCI inventory |
| 94B | Recheck the selector and read the eight GPU banks again |
| 94C | Verify the restored selector, release its mapping and compare both sweeps |
| 95 | Recheck the peer DMA root and private allocation |
| 96 | Acquire the display writer and verify the active plane |
| 97 | Check all 1,484 alternate entries and the invalidation register |
| 98 | Recheck ownership and queues, restore PCI bus mastering and verify readback |
| 99 | Sample the baseline, attempt presentation and return the surface |

The v3 manifest records `progress_updates=64` for this layout. The
saved receipt must confirm the reader, traffic and bank counts, the
bank interval and the display writer preflight. The 61-update layout
used one code for 93. The 59-update layout also used one code for 94.
Earlier v3 runs ended at 90 with 50 updates (89 covered all writer
preparation), 39 updates with `peer_steps_version=1` or 31 updates in
the first layout.

The driver retires temporary register mappings before changing the
reader label. Both auxiliary snapshots must match and show no blockers
before the driver draws the private image. Progress writes occur outside
the timed controller transitions. The controller checks the pinned
writer, ownership, interrupt state, SMI count and deadline per access.
It audits GPU mappings and cache configuration at entry, before each
store and on successful exit. Each timed group retains its 10 ms limit.

At 85 the two video engines already have unique read-only mappings.
The final traffic check uses wake slots 4 and 6 for the reference and
prefetch counters at offsets `0x870` and `0x878`. The driver verifies
the exact pinned mapping before and after each read. All four reads
remain inside the same 10 ms sample and a nonzero outstanding request
still stops the trial. The version 10 traffic summary records four
pinned reads among 100 reads and 26 retired temporary mappings. Earlier
diagnostic profiles without pinned video pages use 28 temporary mappings.

Scanout leaves the slot 16385 witness read-only. The separate page
trial still exercises the two temporary writer mappings for that slot.
During scanout, powered traffic samples bracket the pinned render
vector. Both PCI inventories and both eight-bank sweeps run inside
one 10 ms window. The driver pins the selector once, restores it after
the first sweep and disables steering during the traffic reads. It
verifies both aliases and the original selector before steering again.
Only changed status characters are repainted inside this window.
Codes 93A through 94C show elapsed time since the start of the bank
interval, rounded down to tenths of a millisecond. The value is sampled
just before painting the code. It measures entry to the indicated step.
If a guard fails, the previous marker stays visible.

Eight power samples still surround the two bank sweeps and two traffic
packets. The first and last perform the full two-pass audit of the
inherited framebuffer PTEs and fences. Both audits count against the
same 10 ms deadline. While the selector is pinned, the six inner samples
check the active panel, PCI command, endpoint, wake mappings, sealed
device, SMI count and ownership. Each reads the forcewake request and
acknowledgement before accessing the powered thread register. A failed
check stops the operation before the scanout mappings can be published.
The separate page diagnostic retains the full audit on each sample.

The scanout path audits the full reservations around read-only batches
and each selector store. The individual reads check the active pins,
boot CPU context, device identity, epoch and clock. The first PCI
inventory precedes selector acquisition. The second requires the pin.
Each traffic sample reads the request twice through wake slot 8 and
takes one temporary read-only mapping for the twelve intervening words.
The render sample still reads all 96 words through the pinned GGTT view.
The second sweep restores the selector and retires both mappings before
peer DMA can reuse their addresses. The `intel-present-banks` receipt
requires a single pin and release, two complete sweeps and elapsed
time between 1 and 10,000 microseconds.

Once the display writer owns all seven pages, the driver checks
the invalidation register on both sides of a full read of the alternate
entries with bus mastering off. It checks the vector again after PCI
reopening and immediately before binding.

The line stays fixed across both reset pulses. Step 99 is the last
update before sampling the original CRC. Both readings of the original
surface include that same status line. A stall or missing line does
not establish whether the panel switched.

1. The allocator obtains a contiguous low-RAM extent with 20 table pages
   and 1,484 separate scanout pages. The peer root excludes the entire
   allocation. An independent page-table walk checks the exclusion.
   After reset and primary and auxiliary reader checks, the CPU draws a
   1440 by 900 test pattern into X-tiled memory at a 6,144-byte stride.
   It flushes the lines and verifies every word including the fetch tail.
2. The display owner reserves GPU address `0x10200000` above BAR2. One
   guarded writer owns Pipe A, three GGTT leaves, the invalidation register
   and the two register pages for primary CRC capture. Direct aliases of
   the GGTT table backing are excluded. Every displaced entry must equal
   `0x8c001001`. A mismatch refuses the bind. Only the status line uses BAR2. The test pattern stays in private RAM.
3. The driver captures the original primary CRC, publishes and reads back
   the 1,484 mappings and invalidates translations. It arms the synchronous
   primary surface and checks geometry, programmed address, live address
   and frame progression. It holds each latched target across two more
   frame transitions. It samples four primary CRC events per image and
   compares the last two. The new image must differ from the original.
4. After returning to the original live surface, the original checksum must
   recur. The driver restores and reads back the previous PTEs, invalidates
   again, verifies image memory and returns the peer root and devices.
   The frame stays allocated through reboot. A lost lease or ambiguous
   write stops the boot without attempting another store through that lease.
   An early halt can leave the display unchanged or on the test pattern.
   USB logging is unavailable until the driver has returned.

Build and rehearse with the attached workspace volume serial in lowercase,
without its separator. The separate small RAM log volume allows the current
and previous EFI payloads to remain in place during staging.

```sh
make test-intel-gt-scanout
make test-intel-gt-scanout-q35
python3 tools/hardware_boot.py stage --intel-gt-scanout --laptop-probe-volume "$VOLUME"
python3 tools/test_intel_gt_early_q35.py --release "$RELEASE"
```

The EFI trace records the handoff even if a later halt prevents USB
startup. A clean refusal saves an `intel-present` record. For example,
`stop=mapping-refused` identifies a failed preflight and includes the
first mismatching entry when available. `stop=crc-refused` means the
addresses, translation entries and device state were returned but the
image comparison failed. Only `stop=restored` with a matching v3 receipt
qualifies for this trial. The current receipt also requires step 99 and all
64 updates. A retained lease still prevents starting USB.

This profile leaves the default stage pointer alone. Both exact-release
Q35 boots must refuse before reset. The [model](../tools/intel_gt_scanout_model.inc)
exercises the positive path and fault cases. Physical acceptance requires
an attended Air run with saved work and verified recovery. If it stalls,
record the screen before manually returning to Ubuntu. Review the matching
USB session with `python3 tools/intel_gt_scanout.py "$RELEASE" /path/to/exit.log`.
Check the saved run record, session identity, filesystem and return to
Ubuntu separately. A round trip qualifies only this test image. Repeated
desktop presentation, buffer recycling and GPU rendering remain separate.

## Physical render flush in a private address space

This path runs on the Air7,2 Ubuntu host as the desktop user. Keep the
internal panel active. No USB installation or reboot is involved.

```sh
make test-intel-bdw-rcs-seed
make build/tests/intel-bdw-engine-drain-host
build/tests/intel-bdw-engine-drain-host --private-rcs
```

The [SrvrOS encoder](../kernel/diagnostics/intel_bdw_render.c) and
[i915 transport](../tools/intel_bdw_private_flush.inc) separate command
generation from device ownership. Linux retains the GPU, including the
context restore sequence. SrvrOS targets fresh GEM pages in a per-process
GPU address space (PPGTT). The numerical offsets mirror the Air's 24
used slots starting at 12352. No result object is supplied at offsets 2
or 3. These addresses give no access to the inherited physical pages.

The native ring and private batch share the six-word PIPE_CONTROL
encoder. Only the native path sets the global-address bit. The private
batch writes a unique 64-bit value at the beginning of 1,535 cache lines.
A stalled render, depth and data cache flush writes its post-sync value
on the remaining line, at byte 512 of page 5. A separate decoder
restricts the entire command stream to the expected operations and
private addresses. The host checks the uploaded bytes before submission
and again after completion.

Each run uses contexts A, B, then A with different nonces and the same
GPU virtual addresses. Check the output fence, object offsets, every
word of both sets of pages, context reset statistics, active eDP CRTC,
frame progression and an increase in the submitting client's
[DRM render time](https://docs.kernel.org/gpu/drm-usage-stats.html).
The code never submits an inherited descriptor, writes a display register
or asks for a modeset. Linux manages the actual GPU page tables.

A pass establishes physical execution and CPU visibility of these
private writes. It does not verify the policy of all eight L3 banks,
exclude Apple SMM or retire older peer writes targeting the graphics
BARs. The [i915 context workaround](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/i915/gt/intel_lrc.c#L1619-L1702)
belongs to the Linux owner. No result from this path authorizes a later
native boot to modify the global translations.

## First render flush using existing translations

The [GT page diagnostic](../kernel/src/drivers/intel_gt_rcs_seed.inc) takes
a child reservation inside the existing linear 6 MiB surface at slot 12352.
Its [first render image](../kernel/diagnostics/intel_bdw_render.c) can be
addressed before any of the 24 high GGTT entries exist. The high image
remains separate. No stage of the first image installs a translation.

| Use | GPU address | Location |
| --- | --- | --- |
| Ring and engine status | `0x03040000`, `0x03041000` | Existing pages 0 and 1 |
| Untouched holes | `0x03042000`, `0x03043000` | Pages 2 and 3 |
| Indirect batch and scratch | `0x03044000`, `0x03045000` | Pages 4 and 5 |
| Timeline and context | `0x03046000` through `0x03059fff` | Pages 6 through 25 |
| Completion marker | `0x03045200` | Separate cache line in scratch |

The image reuses the verified four legacy directory pointers from the
unsubmitted boot blitter image. The ring uses a global post-sync address.
All command, status and marker accesses stay in the low reservation.
The context ID of 2 is provisional until the submission owner can prove
it is unique. The indirect batch saves L3SQCREG4, enables coherent lines,
executes the stalled DC flush, records the temporary policy and restores
the original. The marker combines the reset epoch and reservation serial.
See the [Linux Broadwell coherent flush workaround](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/i915/gt/intel_lrc.c#L1619-L1702)
and [global PIPE_CONTROL addressing](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/i915/gt/intel_gpu_commands.h#L280).

**Hardware boundary.** The native reset owner stages the image in CPU
memory, checks it against the three existing translation surveys, then
scrubs it before returning the child reservation. Its report must show
`installed=0 submitted=0`. The low span begins at physical `0x8f041000`
and is inside BAR2. The VMM still excludes CPU writes to that aperture.
The firmware has supplied no grant establishing that these bytes are
available and protected against old dirty GPU lines, display or firmware
accesses and posted peer writes. A matching PTE or quiet queue cannot
supply that grant.

The [one-shot executor](../kernel/diagnostics/intel_bdw_rcs_seed.c) needs
an independent physical ownership generation before its first backup.
It verifies the software loan, all 26 PTEs and all eight bank policies,
backs up the 24 used pages twice, installs and reads back the image,
and requires a matching start, completion and retirement event. The
policy words, fresh marker, restored banks and unmodified commands must
all agree before reverse restoration. An uncertain write retains the
transaction. The original bytes are checked again after restoration.
There is no GGTT write callback. Only the host model supplies the
ownership and submission callbacks today. Run `make test-intel-gt-page`
to exercise both the modeled executor and the native adapter.

### Direct reset entry before graphics

The [reset block](../boot/reset-owner/entry.S) starts at the x86 reset
vector. The 16-bit jump and CS-relative GDT require the first byte of
the block at physical `0xffff0000` and the reset vector at `0xfffffff0`.
After switching to flat protected mode, it reads PCI configuration
through CF8/CFC without a stack, DRAM, PCI data writes or a firmware
callback. It rejects a configured display, PCI I/O, memory decode or
bus mastering on any visible bus-zero function, and bridges with bus
routes. It checks the expected host and display again during the scan.
There is no route from the EFI loader to this entry.

Two builds exercise different boundaries.

* `make test-reset-owner` builds a 64 KiB **Q35-only** ROM using an
  x86-64 host compiler, GNU binutils and QEMU TCG. Never install it on
  the Air. The test launches a single virtual CPU with SMM off, no
  disks and no VGA option ROM. The ROM uses Q35's ready RAM to enter
  long mode and passes the host and display identities and function
  count in registers directly to the
  [kernel diagnostic](../kernel/diagnostics/reset_display.c). It
  checks the entire bus against a fixed five-function layout twice,
  pins the normal SrvrOS display exclusion, and retains it across the
  first BAR assignments and scanout. Only memory decode is enabled.
  QMP checks the actual output of [QEMU standard VGA](https://www.qemu.org/docs/master/specs/standard-vga.html)
  and qtest checks the final PCI state. This image runs the diagnostic
  and exclusion code alone. It does not boot the desktop kernel.
* `make test-air-premem` needs the Python Unicorn 2 bindings. It runs
  the flat 32-bit part of the actual Air object against synthetic
  CPUID, MSR and PCI inputs with only the instruction page mapped.
  It checks all 256 function addresses, the Broadwell revision, PCH,
  BSP and SMI count, and stops before `air72_board_premem`. The three
  outgoing registers are EBP for the host ID, EDI for graphics ID
  and EBX for function count. This is an inventory, never a grant.
  The Air object has no linkable board continuation or flash target.

The [UEFI DXE dispatcher](https://uefi.org/specs/PI/1.8A/V2_DXE_Dispatcher.html)
can run firmware drivers before the boot manager chooses a loader. The
Air's existing EG2 and GOP state shows that happened on this machine.
Installing AIRBOOT first in the boot order cannot put it ahead of EG2.

A physical implementation requires a reset path the board actually
boots, verified cold-start behavior across the CPU, GT and PCH, and
a board-specific memory initializer that preserves the graphics hold.
The reviewed [coreboot Apple boards](https://github.com/coreboot/coreboot/tree/f00ce1b8831e232ba8504a3b868e399d6e64b7ca/src/mainboard/apple)
do not include MacBookAir7,2. The [Broadwell memory path](https://github.com/coreboot/coreboot/blob/f00ce1b8831e232ba8504a3b868e399d6e64b7ca/src/northbridge/intel/broadwell/raminit.c#L113-L127)
also calls platform memory reference code. A generic RAM-ready jump
would skip that requirement. The board port must establish how SMM,
management firmware and other requesters stay out, recheck the hold
after training and provide native panel and graphics initialization.
No zero command word, SMI sample or reset-vector address proves cold
power loss, BAR delivery or coherent cache retirement. Warm reset and
resume remain unqualified. Keep the EFI submission gates closed.

### Air7,2 Broadwell board port

The [recovery and memory-training bench](air72-firmware-recovery.md)
covers independent flash capture, the simulated recovery rehearsal and the
separate Unicorn test of the real MRC entry. No external reader or boot
fixture has been qualified on this unit.

The [board sources](../boot/air72/board) provide an independent development
path from a coreboot bootblock to SrvrOS before generic graphics startup.
The flat Air object above remains a separate reset diagnostic. The port
uses coreboot's reset vector, protected mode and cache-as-RAM setup. It
compiles the shared assembly census as a callable function for these stages.
There is no EFI entry point, ramstage, payload, complete ROM or flash target.

#### Board evidence

The reference Mac reports Mac-937CB26E2E02BB01, CPU 306d4, two 4 GiB
memory devices at 1600 MT/s, manufacturer 802C and the 18-byte part field
`MT52L512M32D2PF-10`. The [A1466 board listing](https://beetstech.com/product/macbook-air-13-inch-a1466-logic-board-661-02394)
and the [J113 drawing 051-00385](https://www.informaticanapoli.it/download/SCHEMIELETTRICI/APPLE/820-00165/schematic-macbook-j113-82000165-05100385.pdf#page=63)
identify 820-00165 as a candidate. The actual PCB revision and strap levels
remain unobserved. The model name alone cannot select this profile.

* Sheets 2, 15 and 18 associate Micron 8 GiB with RAMCFG[3:0] = 0101.
  The GPIOs in increasing bit order are 8, 9, 10 and 14. Only those pins
  are configured as inputs. Other straps, unstable levels and missing
  GPIO decode halt the board code.
* Sheets 7 and 20–23 give two channels, four x32 packages and both rank
  selects. The CAA/CLK0 group covers the low four bytes, CAB/CLK1 the
  high four. The phase masks follow the [Broadwell LPDDR3 convention](https://github.com/coreboot/coreboot/blob/f00ce1b8831e232ba8504a3b868e399d6e64b7ca/src/mainboard/google/auron/variants/samus/spd/spd.c).
  The drawing's sheet 63 gives CPU to package bytes A = 1 0 3 2 5 4 6 7
  and B = 1 0 3 2 5 4 7 6. On B the last row uses the CPU net name
  directly. Sheet 23 places that net on DQS3 of the upper package.
  The optional checker verifies both strobe polarities against all 128
  data pins by row position.
* The [Micron memory descriptor](https://github.com/coreboot/coreboot/blob/f00ce1b8831e232ba8504a3b868e399d6e64b7ca/src/mainboard/google/glados/spd/micron_8GiB_dimm_MT52L512M32D2PF.spd.hex)
  matches the part field and vendor. Its SPD CRC and digest are checked.
  This is a candidate timing table from another board, capped at 1600 MT/s.
  The exact Apple timings and the controller's interpretation still need
  physical verification.
* The [Intel 06-3d-04 patch](https://github.com/intel/Intel-Linux-Processor-Microcode-Data-Files/blob/microcode-20250512/intel-ucode/06-3d-04)
  matches the local package and current BSP revision 2f. The build checks
  the header, checksum and hash, and produces a separate microcode component.
  The board checks the running revision. No FIT was installed or executed.
* [Broadwell memory training](https://doc.coreboot.org/soc/intel/broadwell/blobs.html)
  uses proprietary code. The build extracts only the fixed-address MRC
  component from the LPDDR3 Samus image distributed by
  [MrChromebox](https://github.com/MrChromebox/scripts/blob/main/sources.sh).
  The Librem 13 v1 binary differs. The chosen entry checks PEI version 22
  and uses a stack ending at 0xff800000, at the top of the 192 KiB MRC
  area. The digest establishes byte identity only. The later `refcode`
  and generic PCI initialization are outside this diagnostic.

#### Execution and verification

1. Bootblock checks the BSP, host, PCH, display, straps and bus-zero
   functions. LPC and SMBus can use I/O for chipset startup. The scanner
   rejects bus masters, memory decode, routed bridges, assigned graphics
   BARs and a nonzero BSP SMI count.
2. Romstage requires power-loss status and S5 classification without wake,
   system reset or thermal trip. It compares all 256 PCI identities across
   chipset setup and training, checks the MRC location, size and SHA-256,
   and requests full training with no saved data. The two reported channels
   must match the profile and controller decoders. TOM, memory ratio, DPR,
   TSEG and graphics reservations must be consistent before CBMEM allocation.
   The firmware checks the MRC revision and writes two complementary
   address-dependent patterns to a dedicated 16 KiB CBMEM allocation.
3. Post-CAR checks the surviving pattern and compares the inventory again. It checks
   the graphics function twice, pins the SrvrOS observer and halts with
   a local checkpoint. This value conveys no authority. Graphics decode
   stays closed in the board code. No page bind, GPU flush or flip follows.

Use the workspace environment on x86-64 Linux. The isolated build uses
Python with tar extraction filters, GNU make, GCC with 32-bit libgcc,
binutils, flex, bison, pkg-config, zlib, OpenSSL and UUID development files.
Tests require Unicorn 2. The first build fetches pinned inputs into
`build/air72`. Subsequent builds reuse the verified inputs and extract a
fresh temporary source tree. The helper accepts local development packages
unpacked under `build/air72/local/usr`. No upstream tree is edited in place.

```sh
make test-air72-stages
# Optional independent check with Poppler and a local copy of the linked drawing
python3 tools/check_air72_wiring.py build/air72/j113.pdf
```

The [test](../tools/test_air72_stages.py) executes the linked 32-bit board
entry points separately, using simulated ports, registers and chipset
services. It runs the PEI setup, hash, power-state reader, CBMEM allocator,
handoff and observer code. The MRC mapping is non-executable. The test
inspects the call arguments, supplies a synthetic training reply and passes
the resulting DRAM bytes to post-CAR. A [second test](../tools/test_air72_mrc.py)
reuses only the call frame and verified MRC bytes. It runs the guest code
up to the first cold ME status dependency with no native I/O.
Reset, CAR creation and teardown,
real chipset setup and physical DRAM training are untested on the Air.

A physical trial needs a verified board match, a recoverable external
firmware test setup, the unit's own flash layout and platform data, and
verification of boot policy, power sequencing and cold reset. The MRC
receives a GTT base in the standard PEI structure. Only measurements around
the call are available here. Neither transient graphics access inside the
binary nor independent management, SMM and DMA activity can be excluded
from these samples. Do not install a donor image or treat this result as
hardware ownership. The installed Ubuntu and SrvrOS paths remain unchanged.

### Early boot display exclusion

Build and test the isolated pair from the repository with the workspace
environment loaded. The Q35 target uses a disposable disk.

```sh
make test-intel-gt-early
make test-intel-gt-early-q35
```

The original `build/intel-gt-early/{AIRBOOT.EFI,srvros.elf}` pair uses the revision 10
record and `srvros.intel-ring=gt-bootstrap-early-v1`. The
[VM test](../tools/test_intel_gt_early_q35.py) supplies the full recipe.
Keep this pair off the Air until there is a pre-driver recovery and
recording path. A refusal halts before USB logging and framebuffer
attachment, even with the capture failure reboot token. Early records
are available only through RAM and serial until a verified return.

1. GRUB invokes AIRBOOT after Apple has initialized the panel. Around
   the EFI display survey the helper checks both graphics BARs, PCI
   command and all 26 existing translations at slots 12352 through
   12377 twice. Each high word brackets its low word. The two holes in
   the command image are included. The helper leaves EG2 bound.
   Before initializing its 51 pages of ACPI NVS below the graphics RMRR,
   it also reads the full 8 MiB GGTT twice. A present entry naming any
   reserved command page, a read error or changed graphics decode
   prevents the Air handoff. These samples cover GPU addresses above the
   aperture. They cannot establish the history of those pages or inspect
   private address spaces.
2. [AIRBOOT](../boot/air-handoff/main.zig) loads the sibling Limine
   image on the same EFI volume before the survey. The path must name
   the same 16-digit release. The helper remains loaded as the parent of
   Limine and registers an exit event before starting it. If Limine
   returns, the parent closes the event and clears any transfer record.
3. During the [UEFI exit notification](https://uefi.org/sites/default/files/resources/UEFI_Spec_2_8_C_Jan_2021.pdf#page=223)
   the parent checks all 51 reserved command pages, including the marker
   on each page. The callback calls no services and uses no device
   protocols. It copies the complete EFI record to byte 16 of page zero,
   then publishes a marker bound to the physical base at byte 8. A
   repeated notification invalidates the transfer.
4. From kernel entry the dedicated display access code rejects ordinary
   CPU entrants, including between internal leases. Before console
   attachment the boot CPU selects the observer and takes the first
   lease. After VMM and reference clock setup the
   [early controller](../kernel/src/drivers/intel_gt_early.inc) runs PCI
   discovery, checks the EFI record against the live device and panel,
   then runs the existing reset trial before LAPIC, USB and storage
   startup. All three command range surveys must match the EFI record.
5. The [importer](../kernel/src/drivers/intel_air_boot.inc) checks
   the x64 EFI system table length and CRC32. It requires the six
   console fields and boot services pointer to be clear after
   [successful exit](https://uefi.org/sites/default/files/resources/UEFI_Specification_2_and_Errata_Sept16_08.pdf#page=224).
   It compares the exit copy with the published display record and
   verifies the entire reserved range before use. Command staging consumes this record in
   place. No additional page escapes peer DMA exclusion. A clean return
   requires restored device and peer state, a released command range,
   scrubbed staging pages and no retained display lease.
   Only then may the console attach and normal device startup proceed.
   Late capture reports that attempt without repeating the reset.

The [early render path](../kernel/src/drivers/intel_gt_fresh.inc) uses
the last 32 pages for a new RCS image. The first 19 still hold the BCS
image. The old stolen-memory seed remains a CPU model. The new RCS
context, indirect batch, ring, private page tables and result use the
new physical base. At each checkpoint the driver computes the 24
proposed GGTT entries for offsets 0, 1 and 4 through 25 of the high
reservation, comparing subsequent plans with the first one. The other
eight pages stay outside the plan. The CPU checks for a unique writable supervisor WB
alias without allowing page-table walks into reserved memory. With the
peer root active it checks every image word after construction, after
graphics maintenance, before reopening graphics PCI and again before
restoring peer access. It restores and reads back the EFI page markers
and zero padding under the same hold. A mismatch blocks release.
CPU cache synchronization here provides no GPU writeback evidence.

Q35 checks that the kernel sees exactly one matching transfer through
the nested loader, rejects an incompatible profile and receives no
record when booted directly through Limine. A no-GPU machine can verify
transport but must stop before reset. The physical address marker and
record comparison detect inconsistency. They provide no authentication
against another writer able to change both copies.

The Air-specific EFI path captures the boot CPU's initial APIC ID and
MSR_SMI_COUNT before the first display snapshot. It checks both after
the second snapshot and on both sides of the exit copy. The native reset
controller requires the same CPU and compares its SMI samples against
that original count. A different CPU, a hypervisor, an unsupported
processor or a changed count prevents takeover. Q35 tests the transport
without entering the Air-specific MSR path.

The exit event transfers private staging memory only. Other firmware
callbacks can still run. The [unit record](machines/macbookair7-2-current.md)
documents Apple display callbacks and controller teardown. Matching
samples cannot exclude intervening writes or later SMM activity.

A physical submission still requires a platform owner that controls
graphics before firmware starts using the command range, or a verified
handoff from that owner. The handoff must keep firmware out through
submission, retire inherited coherent cache contents and complete
prior graphics BAR writes. No receipt for these operations is available
on this boot path. The trial scrubs the private image, publishes zero
render mappings and submits no commands.

### Downstream PCIe isolation during early reset

This step affects only the early build. After installing and draining
the restricted peer VT-d root, the [downstream controller](../kernel/src/drivers/intel_gt_downstream.inc)
checks the ten functions at inventory indices 16 through 25. They include
the camera, Wi-Fi, storage and Thunderbolt path. The exact BDF, identity,
header and original command must agree with the two-pass Air inventory.

The controller walks PCI capability lists with cycle detection. It
requires PCIe v1 or v2, stable Device Control and Device Control 2
where present, no request ID-based ordering and no Transactions Pending.
The [PCIe status field](https://edc.intel.com/content/www/us/en/design/publications/core-processors-series-3-cfg-and-mem-registers/001/pci-express-device-status-register-devicests-0-2-0-pci-offset-7a/)
accounts for non-posted requests only. The original Relaxed Ordering
and No Snoop enables are preserved.

Before reset, stop bus mastering on the downstream functions in descending
inventory order so the Thunderbolt endpoint stops before its bridges.
Each transition uses a 16-bit PCI Command write to avoid acknowledging
adjacent status bits. Check the pinned remapper, identity and current
command before the store, then verify the new command and PCIe state.
Seven full sweeps cover the original state, inhibited state, both reset
pulses, display preservation, pre-restore and final restoration. The
remaining inventories and both L3 bank checks expect bus mastering off
on exactly this subset of the original peer inventory.

After the IGD command is restored, resume those functions in ascending
order under the same restricted root before the final VT-d drain and
root restoration. A failed or uncertain transition prevents release.
The held mask records verified changes only. A mismatch between attempts
and verifications means the last command may have changed. There is no
automatic recovery on this path. Do not stage it on the Air.

Six protected queue samples order the boot CPU's stores with an MFENCE
before reading RCS RING_TAIL through BAR0 and matching the complete reset
snapshot. This uses the CPU ordering principle in
[i915's GGTT write path](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/i915/gt/intel_gt.c#L389-L425).
The read cannot force delivery of earlier writes from other requesters.
The five root ports and integrated devices keep their original commands.
The peer root protects the selected memory while active. Neither operation
certifies posted writes already heading to either BAR.

The prepared [Broadwell indirect context](../kernel/diagnostics/intel_bdw_bcs_context.c)
saves L3SQCREG4, sets bit 21 for coherent lines, issues a stalled data
cache flush, records the policy and restores it. See
[Broadwell PRM volume 2c, L3SQCREG4](https://cdrdv2-public.intel.com/690789/intel-gfx-prm-osrc-bdw-vol-02c-commandreference-registers.pdf).
That sequence still requires safe instruction and context storage
before execution. The PCIe hold does not supply a writeback receipt
for those same inherited pages.

### Peer isolation during the first render bootstrap

Build `build/intel-gt-seed/srvros.elf` with Make. Only the separate
`srvros.intel-ring=gt-bootstrap-seed-v1` recipe selects this trial.
The [reset owner](../kernel/src/drivers/intel_gt_device.inc) keeps the
existing disabled-state drain. After disabling graphics bus mastering,
preparing all five engines and restoring the L3 selector, the
[seed adapter](../kernel/src/drivers/intel_gt_seed_dma.inc) enables a
private identity root on the peer DRHD **before** either full GT reset.
The pre-reset admission permits peer configuration while reset controls
are still writable. Graphics maintenance requires the separate sealed
post-reset owner. No active pixel or command byte in stolen memory is written.

The 16-page arena can use its last page for a translation table because
this trial has no CPU split page there. The tree excludes its own storage,
the saved root and interrupt table pages, the 19 EFI command pages
(51 for the early profile including private render backing), the
graphics RMRR, both graphics BARs, HDA, OpRegion, the trap configuration,
the DRHD pages and the interrupt range. Every other leaf must match the
identity layout. A layout that needs a seventeenth page is refused.

| Boundary | Required observation |
| --- | --- |
| Before GT reset | First PCI inventory, fresh translation enable acknowledgement and global read/write drain on the new peer root |
| Before each reset pulse and after display verification | Read live translation status, root, interrupt pointer and fault status through the same pinned peer alias |
| Before graphics maintenance | All five submission ports sealed, second inventory and fresh active peer drain |
| After graphics maintenance | Identical protected tree, verified command image, third inventory and third active peer drain |
| Before restoring graphics PCI | Translation still enabled on that root, unchanged interrupt pointer, no reported faults |
| After restoring graphics PCI | Fourth inventory, final drain, disable, original root installation, global invalidations and readback |

Fourteen checked reads of the [locked ME segment and CPU remap](intel-bdw-primary-range.md#management-engine-memory-decode-on-air72)
cover the eleven firmware checks and three live reset observations. The
identity arena, saved pointers and EFI image must stay in low DRAM below
the graphics RMRR. This rules out the dedicated VCm route on the captured
layout. It says nothing about an SMM access through the CPU.

For each of eight banks, the driver reads L3STAT at `0xb128` while the
same bank is selected for policy inspection. It reports the initial
fill mask and rejects invalid data or a set fill bit in either sealed
post-reset sweep. [Broadwell PRM volume 2c, pages 842 and 845](https://cdrdv2-public.intel.com/690789/intel-gfx-prm-osrc-bdw-vol-02c-commandreference-registers.pdf)
describes a history bit that can clear on a pipeline flush. The original
policy excludes IA-coherent lines from that flush. Even a transition
from a nonzero mask to zero grants no writeback credit.

The two DRHDs share one temporary CPU address. Only one writer is
pinned at a time. Loss of the owner or a failed transition stops the
trial and retains the allocation. Scrubbing and returning the arena
requires verified restoration and retirement of the peer register alias.
This trial restores the firmware root before returning the software loan.
It never carries a permission to a later session.

Run `make test-intel-gt-seed test-intel-peer-dma-tables test-intel-peer-dma-q35`.
The host fixture exercises the native control path. Q35 uses three emulated
DMA requesters and the same generated tree with test RAM addresses. The
test probes all 24 used pages through their stolen-memory and aperture
addresses, all 51 reserved EFI pages and permitted neighbors. The
simulated RAM witnesses for
the saved root and interrupt page do not model firmware activity.

The new root only controls requests traversing this remapper while it is
active. [Intel VT-d §6.5.4](https://cdrdv2-public.intel.com/831418/vt-directed-io-spec.pdf#page=136)
limits the drain guarantee to memory requests. It cannot account for
posted writes already heading to a graphics BAR. It also cannot exclude
SMM or write back a dirty GPU cache line. Keep the first render descriptor
unsubmitted until those obligations are covered in the same epoch.

## Protected command preparation

The Air peer diagnostic kernel accepts an isolated `peer-rcs` recipe.
It uses the same CPU guard, peer identity root and PCI command 2 as
`peer-order`. After the peer and graphics memory drains, it issues a
second global peer DR/DW inside the draw lease. The controller checks the
original identity root and interrupt table and consumes this step once.
A failed hardware transition retains the remapper. See
[Intel VT-d §6.5.4](https://cdrdv2-public.intel.com/774206/vt-directed-io-spec%20.pdf#page=124)
for the system-memory scope.

The v2 recipe reserves 32 GPU pages beginning at `0x10000000`, above BAR2
and below the ring address ceiling. It preserves the full upper display
reservation at `0xffa00000`. A single 1516-page DMA allocation places
the 32 render pages immediately after the 1484-page frame. The peer tree
excludes the full allocation. The frame-only and render tree decoders
reject each other's layouts.

| Render pages | CPU-prepared contents | Proposed GGTT use |
| --- | --- | --- |
| 0–1 | Ring with post-sync marker and separate engine status page | Global |
| 2–3 | Two additional private leaf tables | Leave unchanged |
| 4–5 | Indirect flush batch and register save area | Global |
| 6–25 | Broadwell render context including timeline status and register state | Global |
| 26–30 | One leaf table and four legacy 32-bit directories | Leave unchanged |
| 31 | Zero completion page at private GPU address `0x20002000` | Leave unchanged |

The driver captures the inherited PTEs in the full census and prepares
24 replacements in RAM. It verifies the render image before CPU drawing
and again after the independent frame readback, then clears and verifies
all 32 render pages. The descriptor uses a provisional context ID of 1.
The ring marker carries the current software reservation serial. See
[Gen8 render register layout](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/i915/gt/intel_lrc.c#L291-L326)
and [the Broadwell indirect workaround](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/i915/gt/intel_lrc.c#L1619-L1702).

### Post-draw memory retirement

The `peer-rcs` plan phase rechecks the private image and all 24 proposed
translations, then issues another peer DR/DW followed by a separate
graphics DR/DW before the third render GGTT inspection. The peer
controller accepts this transition only after the command drain under
the same root and interrupt table. It reaches nine writes, sixteen after
restoration. The graphics request consumes a second source with sequence
2, the original PCI hold start, the same register writer and the original
frame deadline. It requires the previous completed response before
issuing. Only its own controller polls while the request is pending.

The display lease, CPU guard, read-only render leaf, submission port
exclusions, peer DMA root and both reservations span the requests.
During a peer transition the controller checks the hardware root and
the parent separately checks the local display and CPU holds. A failed
paired drain retains the enclosing PCI hold and remappers.

The `intel-render-drain` memory field covers previously processed
system RAM traffic only. The [VT-d draining rules, §6.5.4](https://cdrdv2-public.intel.com/774206/vt-directed-io-spec%20.pdf#page=124)
do not give a completion receipt for posted device writes. Engine
control, coherent L3 writeback and BAR destination retirement are
still missing. No GGTT writer or submission path is enabled here.

### Render GGTT observation

Only `peer-rcs` adds the UC, read-only, non-executable BAR0 page at
`0xc0880000` in eDP slot 29. After the first census retires its scratch
mapping, the CPU guard pins the exact alias. Every frame owner sample
checks the guard, CPU root, peer DMA root and both address reservations.
The closing census reuses eight pinned pages and maps the remaining
2040 pages through the scratch slot. Other recipes retain their existing
inventory.

The driver reads each of the 32 entries at admission, after command
preparation, after drawing and after context scrub. This includes the
eight slots that must stay unchanged during a future publication.
The `intel-render-ggtt` record expects four passes, 128 comparisons,
zero faults and zero stores. Fault 1 indicates invalid preparation,
2 through 33 identify a failed check at slot `fault - 2`, and 34 marks
a lost final hold. A failed in-progress inspection prevents returning
the reservation. These samples detect drift at the observation points.
They cannot exclude a transient device write between observations or
establish retirement of an inherited GPU translation.

### Private mapping lifecycle

After CPU drawing, the boot owner uses the unpublished legacy 32-bit
PPGTT. Directory 0 slots 256–258 cover three leaf tables of 512 entries.
The driver binds one page at `0x20010000`, pins it for a CPU translation
check, unpins it and restores the original tables. A new serial then
covers the full 1484-page allocation at the same address. While pinned,
the verified physical run supplies the proposed display entries at
`0xffa00000`. Both global reservations stay held. The older simulated
display transaction remains available in the other planning recipes.

The `intel-private-vm` success record has two binds, two returns, 2970
private PTE stores, 1484 planned display entries and zero GGTT stores.
The driver checks every directory and leaf, flushes each changed table
and verifies the complete initial context before freeing each mapping.
A fault during mutation blocks reuse. Retirement here depends on keeping
the descriptor unpublished for its entire lifetime. Once an engine can
see a root, reuse will require completion and translation invalidation.

The global report keeps `mapped=0` and `submitted=0 l3=0 destination=0 authority=none`.
This recipe has no physical acceptance profile. Publishing the 24 bootstrap GGTT entries requires
retirement of the inherited aliases and an independent translation witness.
Submission additionally needs an owned engine and status registers, a
unique context ID, verified private PAT and DMA domain, uniform bank policy,
and evidence of actual indirect execution. A post-sync marker alone cannot
establish coherent writeback or device-wide quiescence. Prior posted
writes to peer BARs require separate destination
completion or a route proven inaccessible for the full write lifetime.
Neither the RAM readback nor the global memory drain grants a display write.

## Same-session completion

The Ubuntu reference uses one i915 render context and an anonymous
direct-I/O file on the internal volume. From the repository root run
`make build/tests/intel-bdw-engine-drain-host` and then
`build/tests/intel-bdw-engine-drain-host --private-io` as the desktop user.
Three fresh 4096-byte challenges use alternating userptr objects A, B, A
at the same private GPU address. Each direct read finishes before RCS
copies all 1024 words to another page and executes a flushing PIPE_CONTROL
with a unique post-sync marker. After the fence and marker, direct I/O
writes and reads back the result. Compare the entire payload, the input
and the inactive page. The same active eDP CRTC must advance.

That test demonstrates ordered data visibility for private system RAM.
The OS and storage stack manage the physical I/O path. It supplies no
evidence of a specific PCI transaction, global coherent L3 retirement or
drain of the inherited graphics BARs. Intel documents unsnooped DMI VC0
graphics aperture writes and unsupported reads on that route
([Broadwell-U datasheet §2.14, page 35](https://cdrdv2-public.intel.com/330835/5th-gen-core-family-datasheet-vol-2.pdf#page=35)).

For the Air boot window, the trusted platform owner must independently
cover both GTTMMADR and GMADR for inventory indices 2 through 25. A bit
means previous writes reached the destination or the route was continuously
excluded before any such write. At the peer boundary the window checks the
exact live ticket, loan, serial, root, reset epoch, peer generation and
observation time. The drain then needs a new low and high L3 sequence
under uninterrupted exclusion. The modeled provider exercises this
contract. The native page image samples the powered request, response,
reset, engines, WiDi, idle and L3 messages around the two PTE reads
while its writer pins are held. Unowned pulses cannot grant the ticket.
The Air lacks a verified hardware provider for those destination masks
and a maintained GPM request. The native image issues no translation store.

### Single reset and DMA owner in the GT page image

The [boot owner](../kernel/src/drivers/intel_gt_device.inc) starts with the
original CPU root, display exclusion, VMM guard, GPU borrow and driver slot.
Before disabling PCI bus mastering it reserves all 32 render slots starting
at GPU address `0x10000000`. Each high/low/high read must agree with the Air
scratch value `0x8c001001`. This is a required input for the trial. Hardware
acceptance of this whole range is pending. The image repeats the 32 reads
after reset with bus mastering inhibited and again after PCI restoration.

After reset the owner seals all five submission pages read-only before
draining the peer remapper. It pins one uncached peer writer, issues one
global drain with translation disabled and retires the alias before reusing
the virtual address for graphics. A paired writer pin then covers the
graphics remapper and GGTT invalidation page. Six queue and context checks
compare against the same post-reset snapshot through PCI restoration.
The owner releases the render interval only after the final mapping, panel
and queue checks. Loss of evidence stops the trial with ownership retained.

This image keeps the existing peer root. The separate peer-rcs experiment
with an activated identity root cannot lend evidence to this reset session.
The drains cover processed system-memory traffic. Firmware writers, earlier
posted device-register writes and coherent GT cache writeback remain open.
No render entry is published and no command is submitted.

### Render reservation and retirement checks

The GT page diagnostic now holds one uncached, read-only, supervisor-only,
non-executable CPU mapping of the render GGTT page at `0xc0880000`. The
same VMM guard excludes all CPU mappings of the underlying stolen memory
page at `0x8b880000`. The alias inventory covers the root before reset
and again at guard close. The render leaf stays pinned during all three
32-entry samples, the peer and graphics drains and PCI restoration. A
successful run therefore reports zero temporary maps for these reads.
The separate slot 16385 diagnostic still exercises its own writer pins.
It cannot write the render page.

The [retirement checks](../kernel/src/drivers/intel_gt_retirement.inc)
verify the host bridge, graphics memory layout, both BARs and aperture
size at nine points. Each check brackets ASLS, SWSCI, LPC routing,
PMCON and SMI enable/status with CPU SMI counts. The code never masks
SMIs or clears status. Three double reads of the 26-function PCI inventory
surround both drains and PCI reopening. The two inventories during bank
steering must match the same baseline. The only expected command change
is restoration of the graphics requester's bus-master bit.

The driver requires the Air's saved `L3SQCREG4=0x40400000` and
`SCRATCH1=1` on each powered bank before reset. Both post-reset sweeps
must agree with those values. Unsolicited engine, reset or L3
acknowledgements during the page checks stop the trial. A policy mismatch
before reset stops after restoring the selector and retiring its aliases.

A completed observation has **no publication authority**. The three
remaining conditions are independent.

| Condition | What the Air can currently establish | Missing evidence |
| --- | --- | --- |
| Firmware exclusion | The OS cannot create a second CPU alias. Changes in the sampled firmware routes or SMI count stop the trial. | Firmware must yield the exact interval for the whole session, including SMM and display proxies. The [Air PCH capture](machines/macbookair7-2-current.md) includes an armed trap. |
| Coherent writeback | The eight banks agree on the original policy. The pipeline starts with coherent flush disabled. | An owned operation must execute and complete before publication. The [i915 Broadwell workaround](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/i915/gt/intel_lrc.c#L1619-L1702) needs an executable context. The pre-mapped first image removes the high mapping dependency. It still needs a grant for its low backing. |
| Peer destinations | The render slots start just outside BAR2. The requester inventory and memory drains are checked in one epoch. | Account for queued writes reaching each affected destination or establish that the route was inaccessible for the entire relevant lifetime. [Intel VT-d §6.5.4](https://cdrdv2-public.intel.com/831418/vt-directed-io-spec.pdf#page=136) excludes peer destinations from its memory guarantee. |

The original page trial leaves translation disabled. The separate
[seed trial](#peer-isolation-during-the-first-render-bootstrap) activates
its own peer root across the reset owner's memory checks. A later boot or
a successful host test cannot supply the missing evidence for this owner.

### Native post-reset checks

The page image now runs the [control checks](../kernel/src/drivers/intel_gt_page_control.inc)
on both sides of the temporary PTE and invalidation mappings. The same
reset epoch, reserved slot and sealed engine ports must survive the whole
interval. Each pass rechecks the post-reset queue and context snapshots,
reads all 26 Air PCI functions twice and compares their identity, command
and header across passes. The bus-master masks describe current enables.
Even a zero mask would leave earlier posted writes unaccounted for.

A separate VMM writer pin covers the uncached MCR selector page during
each pass. With both slices powered, steer all eight banks, verify each
selection, read the pipeline and power-manager policies, then restore and
read back the original selector before releasing its pin. Reject a narrow
power-manager policy or any policy drift. These operations establish the
configured scope of a future flush. They do not trigger one. The original
10 ms phase budget applies across both passes and the page checks.

The separate [render image](../kernel/diagnostics/intel_bdw_bcs_context.c)
now saves the selected L3 policy to page 5 offset 320 after the stalled
DC flush and before restoring from offset 256. The two-cache-line batch
uses the Broadwell [i915 workaround](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/i915/gt/intel_lrc.c#L1619-L1702)
with one additional register store. The execution checker expects the
original and temporary values, all eight restored banks, unchanged ring
and indirect batch contents, and the context's private post-sync marker.
The caller must retire the context and synchronize RAM before that check.
This checker has only run on modeled results. The high render image
remains unsubmitted. The separate pre-mapped first image above avoids
its 24 new mappings but has no physical execution evidence.

## Boot ownership decision

SrvrOS currently approaches the first bind as a loan of firmware's populated
address space. The native observer reserves an interval and records the original
entries, then intentionally leaves firmware, engine, DMA, cache and reader
assurances unset. The transfer needs those assurances before activation. The
single-page writer and seven-page command handoff also require the native owner
to request a device-wide traffic block and witness five engine ACKs and a fresh
L3 ACK before modifying inherited entries. The GPU command path needs those
same mappings to load its own context, so it cannot supply the first owner's
flush evidence. These gates are appropriate for that live loan. Making the
loan mandatory for the first framebuffer left a gap in boot ownership.
[Native observer](../kernel/src/drivers/intel_stolen_probe.c)
· [Transfer admission](../kernel/src/scanout_transfer.c)
· [Live slot writer](../kernel/diagnostics/intel_bdw_scanout_page_store.c)

Intel describes `GO_GAM_REQ` as power-manager-to-arbiter messaging and the
L3 acknowledgements as self-clearing when the power manager samples them.
The reference Air reported the same locked CPD policy under Ubuntu and
SrvrOS. Its RC1e request read back while GAM and WiDi stayed open in every
sample. The public register manual and Linux driver paths reviewed for this
decision expose no OS interface that holds that transaction open for a GGTT
loan. Extending the poll window would only widen observation of the same
request. [Broadwell register reference, printed pp. 587–592, 606–607 and 859](https://cdrdv2-public.intel.com/690789/intel-gfx-prm-osrc-bdw-vol-02c-commandreference-registers.pdf)
· [Physical RC1e result](machines/macbookair7-2-current.md#current-air72-work-on-pr-301)

Booted Ubuntu on this Air shows `simpledrm` giving way to i915 on `8086:1626`,
with the internal 1440 × 900 eDP panel enabled. In the reviewed Linux v6.12
source, probe sanitizes the GT with an engine reset where that reset preserves
display, takes over the framebuffer aperture, and reconstructs the initial
plane as a pinned buffer. The Gen8 bind path writes the allocator's exact GGTT
entries and then orders translation invalidation. Unbind synchronizes with use
of that mapping and checks its pins. These paths contain no device-wide GAM/L3
acknowledgement prerequisite for the bind. Gen8 also uses a no-op for the
generic clear-range callback, so this is no precedent for sweeping or clearing
the firmware's entire table. The running Ubuntu driver and reviewed v6.12
source are separate references. In three earlier i915 comparisons on this Air,
the driver rebound slot 12291 and restored the original PTE while eDP advanced.
The sampled GAM and WiDi permissions stayed open, with engine and L3 flush
ACK bits clear. Those runs started with i915 already owning the device.
[i915 early reset](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/i915/i915_driver.c#L184-L192)
· [Aperture takeover](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/i915/i915_driver.c#L452-L482)
· [Initial plane](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/i915/display/intel_plane_initial.c#L127-L243)
· [Gen8 binding](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/i915/gt/intel_ggtt.c#L408-L472)
· [Gen8 callbacks](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/i915/gt/intel_ggtt.c#L1157-L1174)
· [Mapping retirement](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/i915/i915_vma.c#L1969-L1995)
· [Air slot comparison](intel-bdw-primary-flip.md#independent-slot-comparison-under-i915)

The earliest GGTT store reached on the successful initial-plane source
path can come from its fixed global VMA pin. i915 first disables display
user access and reads out the display configuration. It wraps the
existing backing in a preallocated object and pins it before
`i915_gem_init` starts the engines. If it relocates the framebuffer,
it reserves the original interval while pinning the destination so the
two ranges cannot overlap during scanout. Later, GEM's explicit error
capture reservation can be populated with scratch pages. SrvrOS's
proposed scratch bind changes the inherited alias's physical target
and requires retirement of its earlier users. This is source ordering, with execution of an
individual initial-plane bind dependent on its probe conditions.
[Display probe](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/i915/display/intel_display_driver.c#L430-L452)
· [Initial VMA pin](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/i915/display/intel_plane_initial.c#L191-L241)
· [GEM error capture reservation](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/i915/gt/intel_ggtt.c#L813-L829)

The Air's stock Ubuntu one-shot now shows that order on the physical
machine. The first Gen8 reset entry precedes the initial-plane import,
its offset-zero bind, and the associated GGTT insert and invalidate.
The trace then shows private binds near the top of the 4 GiB GGTT.
The Air's BAR2 aperture covers 256 MiB. Review higher GPU addresses
independently of that CPU aperture when selecting the two scanout
buffers. Function tracing records the order of entry. SrvrOS's
requester exclusion and completion checks still gate a new mapping.
[Air unit result](machines/macbookair7-2-current.md#current-air72-work-on-pr-301)
· [Linux v7.0 probe](https://github.com/torvalds/linux/blob/v7.0/drivers/gpu/drm/i915/i915_driver.c#L194-L202)
· [Linux v7.0 Gen8 invalidation](https://github.com/torvalds/linux/blob/v7.0/drivers/gpu/drm/i915/gt/intel_ggtt.c#L204-L217)

### Inbound PCI access to the aperture

Broadwell routes DMI VC0 posted writes to linear addresses in the graphics
aperture (GMADR). This path is unsnooped and enters the GPU target from the
host bridge. The IGD Bus Master Enable bit controls the GPU as a requester.
Clearing it while memory decoding stays enabled does not account for an
inbound peer write already posted to a linear aperture address. Intel
excludes DMI and PEG writes to regions covered by a valid X/Y tile fence.
[Broadwell-U datasheet, sections 2.11 and 2.14](https://cdrdv2-public.intel.com/330835/5th-gen-core-family-datasheet-vol-2.pdf#page=35)

On this Air, BAR2 is `[0xb0000000, 0xc0000000)` and the inherited X-tiled
fence ends at GPU offset `0x02200000`. Slots 12352 and 16385 are beyond that
fence and remain within BAR2. PCI inspection under Ubuntu found active bus
mastering on xHCI, the PCIe SSD, camera, wireless and Thunderbolt NHI. This
inventory identifies a route to account for. It does not observe a device
writing the graphics aperture. Before selecting an in-aperture range,
establish a live exclusion and prior posted-write completion for inbound
peers in addition to the on-chip GPU proofs.

Driver-only space above BAR2 avoids that aperture route to its addresses.
Prove that the complete backing has no writable below-BAR2 alias and
remains unavailable to ordinary peer DMA. The verified `0xffa00000` flip
still uses the original physical framebuffer through an inherited alias.
The high address therefore establishes reachability by Pipe A, while a
distinct backing grant remains open. A GPU-only spare page also needs an
independent translation witness because the existing one-page protocol
checks through BAR2.
[Air upper alias result](machines/macbookair7-2-current.md#current-air72-work-on-pr-301)

The Air include-all DRHD returned GSTS `0x41000000` on both sides of the
graphics reset boundary. The translation-enable status bit was clear.
The nonzero root pointer was therefore no evidence of active remapping
or isolation. The trial performed no VT-d or GGTT writes. Keep the peer
DMA decision separate from the GT and cache drain. [Air run record](machines/macbookair7-2-current.md#current-air72-work-on-pr-301)
· [VT-d status register definition](https://github.com/torvalds/linux/blob/v7.0/drivers/iommu/intel/iommu.h)

The GPU-only backing check now walks all BAR2 translations under a
provider's table hold. Every present entry is checked against the private
physical span, including its fetch tail, even if the entry's attributes
differ. The modeled provider checks this before publishing and again
before freeing the backing after restoration. The native provider still
has to establish table exclusion, direct DMA isolation and prior
translation retirement for that same span.
[Backing check](../kernel/diagnostics/intel_bdw_ggtt.c)

The include-all unit's protected memory registers apply to DMA routed to
that unit. With translation disabled, Broadwell specifies blocking
accesses to an enabled protected region. Its low-memory bounds use
1 MiB granularity. The read-only checkpoint observes both bounds and
the enable and status bits under the existing boot pin. A future holder
needs a fully reserved aligned extent, proof that posted accesses have
drained, and restoration of the original registers before release.
The GPU's separate requester and completion checks still gate GGTT
stores. [Broadwell-U datasheet, sections 4.5.14–4.5.18](https://cdrdv2-public.intel.com/330835/5th-gen-core-family-datasheet-vol-2.pdf#page=201)

Both matching Air samples found PMEN and all bounds at zero. Broadwell
requires configuring the same protected intervals on every remapping unit
for this mechanism. Blocking the same backing on the graphics unit would
also interfere with using it as scanout. The peer-only route uses the
include-all unit's second-level translations with device-owned DMA pages
and an unmapped scanout extent. The captured include-all capability
supports a 48-bit adjusted guest address width. Bound every host physical
address by the Air's 39-bit limit. Activation must independently commit
prior AT=00 reads and writes, and later recovery must keep both the
requesters and their table pages under ownership until translation is
retired. [Broadwell-U datasheet, sections 2.7 and 4.5.3](https://cdrdv2-public.intel.com/330835/5th-gen-core-family-datasheet-vol-2.pdf#page=25)
· [Intel VT-d specification, sections 6.5.4 and 9.3](https://cdrdv2-public.intel.com/774206/vt-directed-io-spec%20.pdf#page=188)

The include-all control requires translation, queued invalidation and
interrupt remapping disabled on entry. After setting the root it waits
for global context and IOTLB invalidations before enabling translation.
The transition drains earlier untranslated requests already processed by
that unit. Activation keeps exclusive register and table ownership until
all covered requesters are quiesced, a fresh drain completes, and the
original disabled root is restored. The local Q35 fixture exercises the
same control commands with three PCI DMA endpoints. A physical provider
still has to establish the boot-time requester hold and make its tables
visible to the Air's noncoherent walker. [Intel VT-d specification, sections 6.5.4 and 6.6](https://cdrdv2-public.intel.com/774206/vt-directed-io-spec%20.pdf#page=125)

Intel Gen8 CPU snoops into graphics L3 apply to globally coherent memory.
Sampler L1 and L2 are outside that coherency path. CPU cache maintenance
and readback can verify the CPU publication step without completing the
unsnooped peer path, sampler prefetch or earlier engine traffic.
[Intel Gen8 compute architecture, section 5.7.2](https://www.intel.com/content/dam/develop/external/us/en/documents/compute-architecture-of-intel-processor-graphics-gen8.pdf#page=16)

### Implementation order

Implement the boot-owned path in this order.

1. **Take ownership while Pipe A stays live.** Before desktop clients start,
   one driver claims graphics MMIO and the CPU framebuffer aperture. It
   imports and pins the original backing, translations, fence and fetch tail,
   excludes competing writers, and performs the already qualified bounded GT
   reset and new census with the original scanout preserved. Keep render
   submission disabled. The same owner must establish what earlier traffic can
   still reach the candidate range through the remapper, GT, display proxy or
   firmware. Bind the existing remapper and System Agent operations where their
   documented scope applies. Queue idle, a reset receipt, GOP handoff and
   sampled register stability each supply only their own evidence. Fail
   admission if the source or continuing ownership of any relevant reader is
   unresolved. [Native guard result](machines/macbookair7-2-current.md#current-air72-work-on-pr-301)
   · [System Agent ordering](intel-ggtt-invalidation.md#hardware-scope)
2. **Bind and restore one private page.** Choose one allocator-managed interval
   outside every protected active extent. Prove that no previous or future
   requester can reference it during the test. The raw PTE value alone cannot
   make that decision, including a zero entry or a repeated scratch mapping.
   Write one entry to pinned OS RAM, order and invalidate the translation,
   verify a marker through the aperture, restore the original word and verify
   translation retirement before freeing RAM. Keep Pipe A on the original
   surface and keep the existing inherited-slot gates. Test refusal at every
   boundary, especially an active proxy, alias loss, stale translation and
   uncertain rollback. [Existing GGTT exchange](../kernel/diagnostics/intel_bdw_ggtt.c)
3. **Flip CPU-rendered buffers.** Map two full buffers in the driver-owned
   range, including the required alignment and 128-PTE fetch tail. Render
   into the inactive buffer in the captured format, establish visibility,
   and arm the synchronous `PRI_SURF` update. Verify live-base latch, frame
   progress and primary CRC, then restore the original surface and prove
   reader retirement. Keep backing pinned on any uncertain latch or return.
   This uses the display engine directly. [Existing flip and CRC trial](intel-bdw-primary-flip.md#reset-free-hardware-trial)
4. **Connect the presentation backend.** Reuse the current compositor lease
   and front/back lifetime. Qualify repeated physical flips and input under
   load, console restoration, and fallback when admission fails. Add blitter
   or render contexts later, with their own queue, cache and completion proofs.
   [Desktop presentation contract](display-presentation.md)

The compositor now supports a fixed-mode backend with a separate staging
permission tied to the device owner's live display token. The original
framebuffer gate remains closed while the compositor writes its own staging.
Before registering a native backend, establish the live scanout range and
maintain its backing and device-reader proof through rollback. The original
framebuffer remains pinned until verified restoration.
[Presentation backend](display-presentation.md#kernel-presentation-backend)

The one-page transaction in step 2 passed the host and Q35 models. It
requires the original, private and restored aperture markers in order. A PTE
readback alone cannot retire the lease. The native owner must preserve Pipe A
and verify frame progress while it lends the exact slot, old backing,
private RAM and uncached aliases across both stores. Wire the native producer
at the pre-PCI-reopen queue boundary. Use the existing CPU-root, engine and
remapper guards for their proven scope. Account separately for outstanding
traffic to the slot and continuing proxy and firmware exclusion before giving
the transaction write access. `ExitBootServices` ends firmware boot services
and device-handle protocol calls. Use that boundary for the boot-services
producer and establish coverage for any platform firmware access separately.
[UEFI ExitBootServices](https://uefi.org/specs/UEFI/2.10_A/07_Services_Boot_Services.html#efi-boot-services-exitbootservices)
[One-page transaction](../kernel/diagnostics/intel_bdw_boot_scanout.c)
· [Air qualification](machines/macbookair7-2-current.md#current-air72-work-on-pr-301)

The one-page transaction admits one exact MMIO exchange at a time after a
fresh ownership check. The store adapter requires that live admission and
the original root's sole pinned writer. It checks the old word immediately
before the aligned store and checks its readback. The marker adapter samples
the first and last QWORD through the exact read-only BAR2 alias frozen in
the same CPU root. The bind uses those words for the baseline, private and
restored translations. A lost alias or stale marker retains the range and
backing. The transaction checks the grant before issuing each System Agent
invalidation, again before its posting read, and again before checking the
aperture marker. The adapter verifies the last PTE and both pinned BAR0
aliases before each access. The posting read orders the trigger. The
aperture marker independently verifies the translation. The boot owner
still has to establish the live grant.

The separate `gt-bootstrap-page-v1` image reserves slot 16385 for the
reset owner. It replaces that slot's CPU exclusion with one pinned,
read-only UC view at BAR2 physical address `0xb4001000`. Direct access to
the table RAM stays excluded. The prior flush image keeps both exclusions.
The new image compares the first and last 64-bit words across the reset
and PCI restore. With the five submission ports sealed, it temporarily
pins the PTE and invalidation register pages to the same transaction,
checks both registers twice and rechecks Pipe A before retiring the pair.

The [single-page window](../kernel/diagnostics/intel_bdw_boot_window.c)
also implements a guarded bind and restore for host and Q35 tests. The
native image calls only open, check and close. Slot 16385 points at the
first page of the visible framebuffer. Before invoking bind on the Air,
keep the display pinned and supply continuous firmware and peer exclusion,
destination completion of earlier peer writes and a fresh coherent GPU
writeback acknowledgement in the same reset epoch. An uncertain store
or failed restoration retains ownership. No display flip is issued.

[Boot-page protocol](../kernel/diagnostics/intel_bdw_boot_scanout.c)
· [System Agent register semantics](intel-ggtt-invalidation.md#hardware-scope)

### Shared driver-owned transfers

The scanout transfer layer can now borrow a child from a registered,
sealed boot-driver range. The caller names the real range object and its
driver. The allocator checks the device geometry and range bounds, keeps
the inherited display exclusion pinned, and excludes competing loans. A
child can become writable only after the backend revalidates the live
grant and exact baseline. The existing publication and retirement code
then manages backing, translations and reader lifetime. Clean closure
returns the child. The driver keeps its parent range and scratch backing
for the boot. [Shared scanout transfer](../kernel/include/srvros/scanout_transfer.h)

For a seeded range, rollback restores the driver's scratch mapping. A
backend must establish its address-space ownership before the initial
seed, and complete its own hardware invalidation and reader checks on
every subsequent bind and return. On Intel those checks belong to the
GPU generation and machine backend. The compositor can keep its existing
presentation lease with either the native or VirtIO backend.

The seeding loan must cover the entire driver range. The registry records
that extent when sealing the range and checks it at confirmation and on
subsequent borrows. The one-page Broadwell scratch diagnostic can seed an
exact one-page range. Admitting the second scanout requires a provider to
verify all of its translations, including the fetch tail, and to maintain
prior-access retirement and requester exclusion across that extent.

The next Air checkpoint is the initial seed from an actual boot-time
grant. Every surveyed candidate in the CPU aperture had a firmware PTE.
An Air backend needs to account for the earlier users of the selected
interval before it can keep that interval permanently and install
scratch. The original framebuffer and other firmware allocations stay
pinned. The shared transfer works after that boundary.

The native pre-reopen checkpoint now records the exact PTE, the original
Pipe A registers, the boot CPU SMI count and the WiDi clock, GO and TLB state
while the five submission ports are sealed. Its observed state identifies
what a live provider must cover. It grants no write access. A maintained
proxy exclusion and evidence of retirement for earlier GPU accesses remain
required before the one-page writer can attach to this checkpoint.
[Pre-reopen checkpoint](../kernel/src/drivers/intel_gt_boot_page_trial.inc)

The boot diagnostic rereads all five queue groups and the render and
blitter context words after the range census, with the PCI requester
still inhibited. It compares the result with the completed reset epoch
through the original read-only queue aliases. A queue or owner change
stops before the PCI Command write and keeps the framebuffer and range
pinned. Queue equality covers the sampled engine controls. Device-side
traffic closure and L3 writeback require independent evidence.

Three read-only Ubuntu samples on this Air found PMBASE `0x1800`, ACPI
decode enabled, `GEN_PMCON_1=0x12e4` and `SMI_EN=0x33`. The PCH's global
SMI enable was set with its lock clear in that boot. An unchanged boot-CPU
SMI count records the sampled interval. The OS's CPU aperture guard does
not make that control a firmware yield for the candidate page.
[Intel Core M platform I/O datasheet, §§10.1.13–14, 10.7.1.1, 10.7.3.5](https://www.intel.com/content/dam/www/public/us/en/documents/datasheets/core-m-processor-platform-i-o-datasheet.pdf)

The Broadwell diagnostic now reserves slot 16385 and samples its exact
original PTE before PCI bus mastering is inhibited. The existing reset
owner checks the same reservation serial through reset and PCI reopening.
The collector compares this baseline with the post-reset and reopened
readbacks. A changed PTE defeats the preservation proof even if both later
readbacks agree. The driver's live requester and cache-completion proof is
still required before lending a slot to the writer.

The inherited-alias drain now checks an explicit provider proof for the
exact driver loan and the entire pinned framebuffer extent, including the
fetch tail. The proof covers the no-PTE-write drain and the temporary
one-page bind. Temporary use requires exclusive alias access through
rollback and reopening. Permanent scratch seeding also requires the
previous owner's permanent yield. The page operation checks the same
extent again and refuses replacement backing that intersects it. Failure
before the hardware request permits a clean refusal. If proof disappears
after the request, the transaction retains the range and display pin for
recovery. [Boot drain contract](../kernel/include/srvros/intel_bdw_boot_drain.h)

## Native rollback admission after the Air checkpoint

The Air's pre-reopen packet shows an occupied slot, empty WiDi translation
vectors, no WiDi invalidation in progress, a gated WIN clock, and open
GAM and WiDi permissions in the same guarded interval. The five queues
matched after reset, and the VT-d drain and System Agent invalidation
completed. These observations establish the original state from which a
new drain must start. They leave completion of earlier GT/WiDi traffic and
the ability to block new traffic unproven. [Native Air checkpoint](machines/macbookair7-2-current.md#current-air72-work-on-pr-301)

1. Acquire a documented request under the existing boot owner, before
   reopening PCI bus mastering. The request must keep the relevant GT
   and WiDi clients closed while Pipe A still fetches from the inherited
   framebuffer. Check the request, matching `GO=0` replies, fresh engine
   completions, and a fresh L3 acknowledgement in that same held interval.
   The saved reset or clock-gate state supplies no opening edge. Intel
   identifies GPM as the sender and the GAM register as the response.
   The previous RC1e request restored cleanly with traffic still open.
   A post-reset read of the responder cannot acquire a lease. [Broadwell
   register reference, pp. 587–592, 815–816, 859](https://cdrdv2.intel.com/v1/dl/getcontent/690789)
2. Preserve both producer yields through the two stores. The display WD
   fuse prevents enabling the wireless video function. Keep the wireless
   audio path disabled under the existing display HDA owner and pin the
   exclusive programming pages. Keep the separate WIN/GAM device hold
   even with those producers sealed. Bind the firmware side to the exact
   interval and the completed UEFI handoff. Keep firmware-call paths out of
   the transaction, retain the SMI change check, and require a platform
   contract for any runtime producer that can still reach the range.
   A stable SMI counter is evidence for the observed boot CPU and window.
   [Broadwell display fuse, pp. 497–498](https://cdrdv2.intel.com/v1/dl/getcontent/690789)
   · [UEFI ExitBootServices](https://uefi.org/specs/UEFI/2.10_A/07_Services_Boot_Services.html#efi-boot-services-exitbootservices)
3. Exercise that owner in a no-PTE-store trial first. Hold it while checking
   the original surface and the candidate, then verify clean release with
   both still intact. For the subsequent one-page bind, keep the same owner
   through PTE replacement, posted translation invalidation and the private
   aperture marker, then through restoring the original and observing its
   marker. `WTCR` is usable after earlier WiDi traffic is drained. Keep the
   range and its backing pinned if either translation or ownership becomes
   uncertain. [WiDi TLB control, p. 1823](https://cdrdv2.intel.com/v1/dl/getcontent/690789)

The no-store diagnostic now exercises this lifetime in the host suite and
Q35. It borrows the exact page reservation and display exclusion, checks
the current owner and open baseline, and requires fresh closed traffic
before returning the provider's ticket. After return it checks that
traffic has reopened and that the original PTE and live plane still match.
The provider owns the actual request, checks the pre-reopen boot context
and retains the firmware, proxy and cache-policy guards. The saved Air
baseline refuses before any request. [Diagnostic core](../kernel/diagnostics/intel_bdw_boot_drain.c)

The full-buffer version borrows all 1,536 entries of the existing 6 MiB
alternate at slot 12352. It checks that vector and the original 1,484-page
scanout and fetch tail before the request, after fresh GPU drain, and once
traffic has reopened. The same display pin and range loan span all three
checks. A lost ticket, pin, or mapping after the request keeps the resources
reserved. The existing 10 ms traffic and return windows still apply. Clean
completion returns the ticket. A writable flip still needs a native owner
that can hold the candidate through rendering, the flip, and reader
retirement. [Full-buffer qualification](../kernel/diagnostics/intel_bdw_boot_drain.c)

The native GT bootstrap now reserves that 6 MiB GGTT interval before it
inhibits PCI bus mastering. The original display owner holds one VMM guard
over the original framebuffer and fetch tail, the alternate backing and
aperture, and the four RAM pages containing the alternate translations.
The reservation stays in place through requester restoration and VMM
retirement. The receipt records this CPU-side exclusion with zero hardware
grants. Device-side retirement and a maintained right to the candidate
are required before a write-capable transfer.
[Native range owner](../kernel/src/drivers/intel_gt_range_trial.inc)

The version 2 owner receipt requires all 1,536 alternate translations to
match the expected backing at three boundaries. The driver checks them before
inhibiting PCI bus mastering, after the reset and remapper work, and after
PCI bus mastering returns. Each check uses four temporary read-only BAR
aliases and the existing 10 ms phase limit. A mismatch stops the sequence
and retains the display pin and reservation. These checks establish the
observed translation contents. Fresh hardware completion remains a separate
requirement for the first store.
[Native translation check](../kernel/src/drivers/intel_gt_boot_page_trial.inc)

The Air boot owner now applies the Broadwell Stop Ring control to all five
command streamers before reset. It admits only disabled, idle inherited
rings, reads back the stop controls during preparation and immediately
before the first reset, and verifies disabled idle rings afterward. The
reset consumes the stopped inherited state. This closes command parsing
in that pre-reset interval. The memory arbiter, outstanding requests and
L3 still require a separate completion witness.
[Broadwell register reference, pp. 161–162, 1321–1322, 1701–1702 and 1745–1746](https://cdrdv2-public.intel.com/v1/dl/getcontent/690789)

The pre-reset and first post-reset traffic packets now bracket their reads
with `DONE_REG` and `GAMT_DONE`. The existing forcewake mapping provides
read-only access to both registers. Their documented flags cover local
credit and write FIFOs, translation work and fence state. The report
preserves the raw words and decodes clear flags without assuming that every
clear bit means pending work on the Air. The sample cannot establish L3
writeback or prevent future firmware or display-proxy requests. The
occupied-slot and separate-range write gates still require their own live
proof. [Broadwell register reference, pp. 528 and 532](https://cdrdv2-public.intel.com/v1/dl/getcontent/690789)

The occupied-slot path borrows one exact page from its original registered
firmware interval. It can qualify the hold with zero PTE writes, or keep the
same loan and traffic ticket for one private bind and exact rollback. It
waits for fresh engine and L3 acknowledgements before the first store and
checks the WiDi and GAM hold around each store and invalidation. Before
returning the ticket it verifies the restored PTE and original aperture
markers while Pipe A remains on the inherited scanout. A stale translation
or lost owner keeps the loan, both backings and display pin live. A verified
return releases the child and keeps the original firmware interval reserved.
The captured Air `GO_GAM_REQ=0x7fff` still refuses before requesting the hold.
The physical test needs a native provider with a verified acquire, hold and
release sequence. [Occupied-slot core](../kernel/diagnostics/intel_bdw_boot_drain.c)

The separate-range entry point borrows an exact slot from a registered
driver interval and requires an exactly zero PTE before requesting a hold.
It keeps the loan and the inherited display pinned through the fresh
five-engine and L3 acknowledgement checks and through reopening. It
rereads the vacant entry and original plane under both the closed and
reopened states. A successful report records all five engine bits, the
fresh L3 acknowledgement and a clock observation after the request. The
no-store trial returns the ticket and leaves the range unseeded. The later
bind must acquire its own live hold.

For an occupied driver interval that aliases the inherited framebuffer,
the no-store entry point requires the exact first framebuffer PTE and
borrows its slot with the original display pinned. It checks the same
PTE and live plane while the request is held and after traffic reopens.
A competing reset reason invalidates the reset-free transaction, even
after all five engine acknowledgements and the L3 edge have been seen.
The verifier also requires clear reset-flow acknowledgements at both
arbiter brackets. A latched engine, WiDi, GTI or FLR acknowledgement
can identify an overlapping reset even after the GAM reason has cleared.
The gate covers the open baseline, polls, held checks and reopening.
The version 11 RC1e collector applies the same rule and retains the
historical interpretation for older receipts.
Both the no-PTE-store trial and the paired bind check the power-manager
flush policy for all eight L3 banks while traffic is open, then repeat the
check after the fresh L3 edge under the same ticket. Both slices must be
powered during the bank reads. Each sweep restores the original MCR
selector and verifies the readback. A coherent-only bank fails the gate.
An uncertain selector write keeps the framebuffer and child range
pinned even if the request has yet to issue.

On each fully closed arbiter sample, the verifier brackets the L3 message
with GAM idle and both video engines' outstanding reference and prefetch
counts. For a boot-page drain it records the low observation only after the packet also shows
all five engines acknowledging flush and WiDi closed. The fresh high pulse
must follow while those conditions still hold. A queue or engine that
finishes after an earlier pulse needs a new low-to-high sequence. Held checks around a store or reset continue to
verify the queues and GAM idle. The 10 ms bound remains in force. The RC6
observer keeps its fixed USB packet layout and carries no write authority.
[Broadwell register reference, pp. 859, 980, 994 and 1034](https://cdrdv2-public.intel.com/v1/dl/getcontent/690789)

Broadwell's documented L3 global invalidation covers both coherency modes
and describes completion at the cache configuration agent. The register
named `GLBLINVL` at `0xb404` exposes a cross-sync read override and hash
selection. The manuals reviewed here leave the CPU trigger and completion
register unidentified. The existing System Agent invalidate applies to
GGTT translations. The command-streamer flush path still needs an owned
command mapping and a separate hold on firmware and proxy traffic.
[Broadwell 3D-Media-GPGPU, pp. 742–744](https://cdrdv2.intel.com/v1/dl/getcontent/690799)
· [Broadwell register reference, pp. 571 and 859](https://cdrdv2-public.intel.com/v1/dl/getcontent/690789)

A clean refusal before issuance returns the slot. Uncertainty while the request
is held prevents its release and retains the slot and framebuffer pin.
[Boot drain verifier](../kernel/diagnostics/intel_bdw_boot_drain.c) ·
[Broadwell register reference, pp. 589–592 and 1334–1336](https://cdrdv2-public.intel.com/690789/intel-gfx-prm-osrc-bdw-vol-02c-commandreference-registers.pdf)

The held bind fixture exercises that next transaction from a vacant slot.
After a fresh hold, it seeds scratch, binds the private page, and restores
scratch through one original range loan and one traffic ticket. Each store
has a verified translation update. A matching scratch aperture marker and
readback precede release, and the original panel and scratch PTE must still
match after traffic reopens. Missing L3, a lost ticket after the private
store, or stale translation on rollback all retain the loan and recovery
state. Missing L3 stops before the first PTE store. The native provider
must still establish exclusive hardware control and pin actual RAM.

The native pre-reopen sampler reads `MISC_CTRL0` through the guarded
power-register alias before and after the PTE, WiDi and Pipe A packet.
This checks whether the contemplated CPD route can send GO messages while
the same owner protects the original surface. The captured Apple policy
sets the lock and clears CPD GO messaging. The other published message
registers record GPM/GAM requests or device acknowledgements. A CPU
write to one of those messages would require a documented ownership and
release protocol before it could serve as the provider.
[Air native request evidence](machines/macbookair7-2-current.md#current-air72-work-on-pr-301)

The Broadwell initialization paths in coreboot and U-Boot both program
`MISC_CTRL0` with CPD GO messaging off and set ECOLOCK during graphics
initialization. Intel specifies that FLR leaves this policy locked. U-Boot
also refuses its low-level Broadwell initialization after a prior EFI
boot. The boot application on the reference Air already inherits an active
GOP, so moving the same policy operation from the kernel to that application
does not put it in charge of early graphics initialization.
[Intel register reference, pp. 606–607](https://cdrdv2-public.intel.com/690789/intel-gfx-prm-osrc-bdw-vol-02c-commandreference-registers.pdf)
· [coreboot initialization](https://github.com/coreboot/coreboot/blob/a13e296046cfe95e6cdca9303a03a752aa520c67/src/northbridge/intel/broadwell/gma.c#L139-L155)
· [coreboot lock](https://github.com/coreboot/coreboot/blob/a13e296046cfe95e6cdca9303a03a752aa520c67/src/northbridge/intel/broadwell/gma.c#L221-L229)
· [U-Boot initialization](https://github.com/u-boot/u-boot/blob/ece349ade2973e220f524ce59e59711cc919263f/drivers/video/broadwell_igd.c#L209-L220)
· [U-Boot lock](https://github.com/u-boot/u-boot/blob/ece349ade2973e220f524ce59e59711cc919263f/drivers/video/broadwell_igd.c#L293-L305)
· [U-Boot EFI entry check](https://github.com/u-boot/u-boot/blob/ece349ade2973e220f524ce59e59711cc919263f/drivers/video/broadwell_igd.c#L660-L678)

The documented driver-to-PCODE mailbox command list contains no GAM hold.
The PCU block-request status bit is unused by GT cores. `GFX_PAUSE` controls
execution-unit and sampler clock transitions. These interfaces supply no
maintained hold that can be tied to fresh engine and L3 acknowledgements.
Keep the occupied-slot no-store test pending a documented GPM request
and release interface, or a platform firmware contract that exposes one.
[Intel PCIe register reference, pp. 23 and 31–33](https://cdrdv2-public.intel.com/690865/intel-gfx-prm-osrc-bdw-vol-12-pcie-config-registers.pdf)
· [Intel register reference, pp. 1476–1477](https://cdrdv2-public.intel.com/690789/intel-gfx-prm-osrc-bdw-vol-02c-commandreference-registers.pdf)

The Air's matched GOP and EG2 child add panel backlight, connector, console
font and gamma controls. The Broadwell EG2 `ExitBootServices` handler found
in the same firmware image writes panel DPCD through AUX. The firmware
inventory establishes no GT traffic-hold interface or runtime reader yield.
Use the original scanout pin and the OS-owned interval checks for the
boot driver. Continue to require the independent requester and completion
proofs before admitting a GGTT store.
[Air firmware review](machines/macbookair7-2-current.md#current-air72-work-on-pr-301)

The GT's IDI path also exposes a request and a status. The Broadwell
register reference describes `IDIMSG[6]` at `0x8500` as a CPD-flow
request, and `MSG_GARB_MBC[4]` at `0x801c` as the interface's block
status. The reference supplies no CPU acquire, maintain and release
sequence for a GAM hold or its five engine and L3 handshakes. A fresh
read-only comparison on the Air under Ubuntu/i915 held driver forcewake
for eight bracketed samples. `IDIMSG` stayed zero, `MSG_GARB_MBC` stayed
at `0x0c` with IDI awake and unblocked, and GAM remained open at
request `0xff` and response `0x7f`. All five engine flush acknowledgements
and both L3 acknowledgement bits stayed clear. `MISC_CTRL0` remained
`0xc5280000`. This is an observation of the powered interval under i915.
[Broadwell register reference, pp. 544–545 and 801–802](https://cdrdv2-public.intel.com/690789/intel-gfx-prm-osrc-bdw-vol-02c-commandreference-registers.pdf)

The Air's PCI I/O BAR is enabled at `0x3000` under Ubuntu. Broadwell-U's
index/data pair redirects reads to the selected graphics MMIO register.
The hardware description does not identify a separate always-on copy of
GAM or the engine/L3 messages reachable through that path. `SHADOWREG1`
describes GT FIFO blocking and wake controls. Its FIFO acknowledgement
at `0x803c` comes from MGSR and can clear when GPM samples it.
An MGSR acknowledgement therefore witnesses the register FIFO alone.
Neither route currently supplies a held GPM request with readable fresh
engine and L3 acknowledgements. Gen8 i915's forcewake rules likewise
provide no alternate read path for those messages.
[Mobile Broadwell datasheet, pp. 36 and 83](https://cdrdv2-public.intel.com/332379/mobile-5th-gen-core-family-datasheet-vol-2.pdf) ·
[Broadwell register reference, pp. 469, 606 and 1042](https://cdrdv2-public.intel.com/690789/intel-gfx-prm-osrc-bdw-vol-02c-commandreference-registers.pdf) ·
[i915 forcewake range](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/i915/intel_uncore.c#L1231-L1233) ·
[i915 Gen8 uncore selection](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/i915/intel_uncore.c#L2448-L2452)

If the occupied interval cannot be transferred, the boot allocator needs
an interval explicitly yielded before any firmware or device client can
use it. The existing Air capture identifies preserved mappings and reserved
RAM. Slot 12292 still requires its own transfer. Use an explicit ownership
contract to qualify any new candidate. The first independent checkpoint is
a one-page bind and rollback under the new owner with the original Pipe A
surface pinned. Its acceptance needs a named source for the range, exact
translation invalidation and proof that every possible user of that range
is excluded or accounted for through retirement. This is the driver-owned
path described under [Boot ownership decision](#boot-ownership-decision).

### Driver-owned range qualification

The temporary occupied-alias path borrows one page from an already
registered boot-driver range while the original display stays active.
It requires a same-epoch proof for the exact alias, the original pinned
physical extent including the fetch tail, prior accesses to that alias,
and continued exclusion of requester, proxy and firmware paths. Scratch
and permanent relinquishment are unnecessary for a temporary loan.
The transaction replaces slot 16385 with a private RAM page, checks the
private marker after invalidation, and restores the original PTE. After
the second invalidation the original marker and PTE must both verify
before the child lease returns. Loss of scope or stale translation
after either store retains the child, private backing and display pin.
The transaction does not issue a PCI reset or request a global GPM hold.
[Boot page transaction](../kernel/diagnostics/intel_bdw_boot_scanout.c)

The native provider still has to grant the register and backing rights
before the first store. Start with the existing pre-PCI-reopen owner,
sealed ports and live Pipe A backing checks. Complete the lifetime with
range-specific retirement and continuous requester exclusion for slot
16385. Its saved raw PTE `0x8c001001`, open-state engine samples, and
firmware protocol inventory do not establish those rights.
[Air native range evidence](machines/macbookair7-2-current.md#current-air72-work-on-pr-301)

The takeover registers the exact page granted by the boot driver and verifies
an empty PTE while the panel is dark. It keeps the same loan across display
recovery, scratch publication, bind and rollback. The inherited framebuffer
fence and imported firmware ranges remain reserved. The page writer requires
fresh proof from the same driver, root and reset epoch, with its pinned scratch backing and
the original programmed and live Pipe A surface. It observes scratch, private
and restored scratch markers through the same aperture alias, with posted
translation invalidation after each store. Clean rollback returns the page
loan and leaves the driver range registered. Uncertain translation retirement
keeps the loan, range, both backings and display exclusion pinned.
[Range registry](../kernel/src/scanout_space.c)
· [One-page writer](../kernel/diagnostics/intel_bdw_boot_scanout.c)

The Q35 fixture established the driver range and its scratch translation
before calling the writer. On the Air, the native aperture survey found all
53,760 eligible entries populated, and the EFI handoff grants no GPU address
range. The physical trial needs a native takeover or firmware yield that
specifies a disjoint interval and excludes earlier and future GPU users of it
before the driver installs the initial scratch translation. The later
scratch-to-private-to-scratch trial tests that lifetime with Pipe A active.
[Air aperture survey](machines/macbookair7-2-current.md#reset-free-primary-plane-flip)
· [EFI handoff importer](../kernel/src/drivers/intel_air_boot.inc)

The Air's Broadwell EFI driver accounts for the repeated framebuffer PTEs
by filling the entire GGTT before overlaying its stolen-memory prefix.
Its full-controller stop clears all entries before disabling PCI access
and does not check each store. A firmware detach can therefore blank and
discard the inherited translations without giving the boot driver a
completion receipt. Keep the firmware detach outside the one-page grant
path until independent live completion and scanout preservation are proven.
[Air firmware review](machines/macbookair7-2-current.md#current-air72-work-on-pr-301)

The native boot-range checkpoint samples GGTT slot 16385 (`0x04001000`)
after reset and same-epoch memory maintenance, with all five engine
submission ports sealed and PCI bus mastering still off. It takes two
high/low/high readings through temporary read-only UC aliases, retires both
aliases, and rechecks the inherited Pipe A surface, reset owner and SMI
counter within the existing 100 ms phase. The `intel-driver-range-preflight`
record carries the exact words and closing status. An unstable or incomplete
sample keeps bus mastering off. A stable zero records the empty encoding at
that boundary. A stable nonzero preserves the occupied entry. Native range
registration still requires proof that every reader is excluded or retired
through the subsequent bind and rollback.

Air7,2 release `22098cdc89f8d227` read `0x8c001001` at slot 16385 in
both pre-reopen samples. The same-boot backing guard identifies the mapped
physical page as the first page of the inherited framebuffer. The offset is
outside the inherited fence, but the translation still aliases live scanout
backing after GT reset and memory maintenance. Preserve that entry and keep
the range ungranted. The next bind checkpoint needs a driver-owned interval
established during takeover with the inherited framebuffer pinned and the
old requesters for that interval retired.
[Physical result](machines/macbookair7-2-current.md#current-air72-work-on-pr-301)

The first-publication transaction takes an existing grant and requires an
exact zero PTE inside it. It verifies the page under the same live Pipe A
owner, seals the parent range until reboot, and installs one pinned scratch
mapping. It reads the aperture only after ordered invalidation and checks the
scratch markers and closing PTE before returning the child loan. A nonzero
entry refuses before the first store. If a write or translation is uncertain,
the child and display pin remain held. The next loan uses the verified scratch
PTE as the baseline for private bind and rollback. The zero check is a
publication precondition. The current EFI sample still supplies no grant.
[Scratch publication](../kernel/diagnostics/intel_bdw_boot_scanout.c)

The Air census showed that the firmware prepopulated the remaining GGTT
with the first framebuffer PTE. The permanent-alias seed entry point
accepts that exact encoding only under a separate live relinquishment
proof. The boot provider must bind the exact driver, epoch, GGTT slot,
and pinned physical framebuffer extent, including the fetch tail. It
must also prove prior accesses have retired and firmware, proxy and
engine users cannot return to that slot. The scratch frame must lie
outside the whole pinned extent. The transaction preserves the original
scanout mapping, exchanges one PTE, posts invalidation, reads both
scratch markers through the aperture, and verifies the closing PTE. An
uncertain store, invalidation or closing proof keeps the range, scratch
and display pinned. A successful seed leaves the new scratch mapping as
the boot owner's baseline for later allocations.

The joined display takeover now carries an exact alias across the same
range loan as it restores the original display. It checks the PTE against
the captured first framebuffer frame while the panel is dark. It asks for
the live permanent proof with the original panel restored and before
writing. The later bind and rollback use the verified scratch PTE. The
takeover retains its existing reset, CRC and requester gates.
[Joined takeover](../kernel/diagnostics/intel_bdw_display_takeover.c)

The pre-reopen scratch transaction also accepts a permanently
relinquished alias. It binds the relinquishment check to the exact
range, driver, boot epoch and inherited framebuffer extent. An actual
traffic request must yield fresh acknowledgements from all five engines
and L3 while WiDi and GAM are closed. The transaction keeps that same
ticket through the scratch write, private bind and rollback to scratch.
The relinquishment check runs separately during the final reopen, when
the temporary traffic ticket has ended. Failure there keeps the slot,
scratch backing and display pin for recovery. This path needs a live
hardware request provider and a live permanent range handoff.
[Pre-reopen boot drain](../kernel/diagnostics/intel_bdw_boot_drain.c)

The same-boot EFI import still supplies `grants=0`. The native candidate
is a repeated framebuffer alias, which identifies the expected original
word for the compare-and-store. The Air backend still needs a live
range relinquishment proof before it can call the permanent seed.
[Air range evidence](machines/macbookair7-2-current.md#current-air72-work-on-pr-301)

## Earlier qualifications

The read-only CPU backing guard has been qualified for two existing 6 MiB
candidates. The earlier original full-GT reset, memory and private CPU arena
lifetime remains separate evidence. See the
[current Air record](machines/macbookair7-2-current.md).
The mapping core now supports the selected practical timing aliases in host
qualification. A separate [primary-envelope classifier](intel-bdw-primary-range.md)
accounts for tiled padding,128 extra display translations and the full protected
fence using raw observations. Neither is a native ownership provider. The next
new native operation needs a documented outstanding-memory completion witness
and maintained firmware/all-reader exclusion before the exact-range transfer;
replaying or rebooting unchanged positive observations will not fill that gap.

The [private BCS submit step](intel-bdw-bcs-submit.md) now has a bounded
four-DWORD protocol and actual joined flush/nonce tests. The old MMIO sync-flush
shortcut is reserved on Broadwell, so it supplies no bootstrap mechanism.
The new host code still needs an independently initialized/owned context and
mappings; no queue sample, issued packet or nonce can create that prior authority.
Native startup memory-completion/reader ownership remains the next decision.

The [private CPU context-image trial](intel-bdw-bcs-context.md) now prepares
and verifies the complete byte image in the existing original-owner arena, with
post-retirement erasure and exact cleanup. This separates CPU construction from
actual GPU mapping, visibility and execution. Its own wire8/image/recipe retains
all255 obligations. One original Air7,2 CPU image lifetime now completes on
hardware (source4ce676bd/release08ae); exact source/evidence and the still-open
GPU ownership boundary are recorded in the linked contract.

The [primary-A flip protocol](intel-bdw-primary-flip.md) now implements the
separate synchronous arm/live-latch sequence with incremental bounded polling.
A queued surface, posting read or advanced frame alone cannot complete it.
Host qualification covers retained failures and late latch, but no native image
calls it. Actual mapping/visibility ownership and old-reader retirement remain
independent prerequisites; this is not native page-flip acceptance.

## Capability-sized trial plan

The next acceptance target is one complete **private one-page GPU mapping
lifetime**, not another collection of successful register observations. The
[current Air status](machines/macbookair7-2-current.md) separates CPU maintenance
already accepted from the still-open device obligations. Use the
[durable workflow](device-workflow.md) to freeze each candidate and collect it.

| Required part | Evidence required before advancing the original owner |
| --- | --- |
| Ownership | Maintained firmware/requester/engine exclusion tied to the actual source, epoch and exact range; every unknown keeps the grant refused |
| Completion | Actual outstanding DMA/posted-write/prefetch, GPU translation/cache and every remaining display/firmware reader have bounded completion witnesses; clear endpoints alone do not retire them |
| One-page transfer | Original entry captured, private backing held, encoding/cache policy checked, admitted store and required hardware visibility/completion confirmed |
| Publication | First private publication and any reader leases remain attached to the same owner; no reuse while any consumer remains |
| Restoration | Stop publication, drain consumers, restore exact original entry with required completion, retire aliases/holds and verify inherited display and USB/recovery integrity |
| Failure | Every partial store, missing ACK, stale identity, timeout and failed restoration retains the original exclusion/backing; no false success or free/retry |

Implement and host-test the whole protocol before scheduling the mapping trial.
Use pure-core tests, actual adapter fault points, mutation controls and fatal
sanitizers. Batch compatible subphases in one boot only when each live prerequisite
is established before the next action, with the **original deadlines unchanged**.
Never turn separate boots into a live ownership token. Where a required hardware
witness is still unknown, design and batch the discriminating read-only evidence
first; do not repeatedly boot an unchanged positive observation.

Freeze all required jobs and exact payload once, qualify it in QEMU, then run the
single bounded native question. Buffer compact source-bound timing, route,
failure and retirement data; persist after safe ownership return instead of
printing inside the critical interval. Save raw data before classification on
Ubuntu. Accept the whole capability only after strict original-chain, media and
recovery review. A retained unsafe outcome still halts; safe saved/unmounted
outcomes return automatically. No new GPU action is enabled by this plan.

The [Broadwell TLB protocol](intel-bdw-tlb-protocol.md) now implements and
host-tests the downstream request/self-clear sequence, with fresh mandatory
pipeline/memory proofs and original clocks. No native caller or image is added.
The next native decision remains the actual quiescence mechanism and its
memory-retirement guarantee; the current observations cannot supply it.

## Established boundary

| Native evidence | Accepted scope | Still excluded |
| --- | --- | --- |
| BCS reset provider integration, source `4873e6bd`, release `6365de27e20576b6` | Already-disabled BCS entry, bounded reset/preservation and clean retirement; core61,212/100,000us | Enabled shutdown, other reset domains, device-wide DMA retirement |
| Five-engine preparation, source `292163ac`, release `0cafc3a5551ab1b2` | Bounded prepare/hold/cancel and preservation;93,246/100,000us | Maintained readiness after cancellation, authority for a later reset |
| PCI AF requester capture, source `fe6677c5`, release `3ff42f33e6c01391`, session `session-00065fdf108c49b4-00` | Two matching nine-DWORD snapshots, BME enabled in both, TP clear, FLR control0;27,036/100,000us, borrow returned and10 aliases retired | Comprehensive DMA drain, firmware exclusion, cache/translation/reader retirement, memory transfer |
| Requester capture inside maintained preparation, source `8559ac44`, release `67a178af16c8983f`, session `session-00065fe0b883f61e-00` | Original preparation borrow, five ready requests, two matching PCI snapshots, cancellation/preservation/return;96,728/100,000us,13 aliases retired | Reset-capable action semantics, repeatability, all memory/completion obligations |
| Maintained preparation/PCI/BCS8 reset, source `9c788f3f`, release `8d3839aaa57f707d`, session `session-00065fe55d829da0-00` | Exact pre-user-init recipe; full reset/cancel/preservation/return in97,414/100,000us, wake280,135/500,000us;13 aliases retired | Repeatability, wider reset scope, all memory/completion obligations |
| Private backing lifetime, source `23af85e2`, release `d72619c4e02bb721`, session `session-00065fe6c815e551-00` | Four cases in16,563us; two disjoint1,356-page buffers, full patterns, CPU borrow drain, unknown-range refusal and one deliberate private-page quarantine; durable checkpoint, preservation and clean return | GPU interval import, native mapping/encoding, hardware cache/translation completion, real flip/reader retirement |
| Original GGTT entry inside held reset, source `3315df79`, release `e07848a7c00d893d`, session `session-00065fef0f0829d7-00` | Six read-only DWORD loads in59us under the original active post-reset borrow; original entry/source epoch bind, preparation97,379/100,000us, full preservation and14 aliases retired | Exclusive interval transfer, hardware/cache/DMA/firmware/reader assurances, PTE writes and page flips |

These are separate exact-source lifetimes. They cannot be combined into a
current owner or completion token. The [requester contract](intel-pci-requester.md)
records the accepted native capture; PCI AF TP clear is an observation, not
proof that all posted writes reached memory. Bus mastering remains enabled.
All eight completion obligations remain open (mask255), native hardware
assurances remain zero and no managed GPU pages are accepted.

The [post-reset BCS re-arm scope](intel-engine-rehold.md) is now accepted in
source`f2a6c116`, release`e83571c874bc17f1`, session
`session-00065ff078d4f70a-00`:358us scope/234us child, exact mixed-state
restoration,97,758/100,000us preparation and14 retired aliases with full
preservation. It closes no memory/completion obligation. The new
[source-bound interval claim](intel-interval-claim.md) registers its own child
dependent and owns opening/closing original-entry observations. Its software
lifetime and refusal path supply no native address transfer or positive assurance.

The joined claim now passes on Air7,2 source `e81caf7f`, release
`978d9be94b96243a`, session `session-00065ff636174005-00`: preparation
91,213/100,000 µs, HDA command phases 6/2/2/6, both original-entry observations
and clean alias/owner retirement. The next software layer registers an interval
consumer before callbacks and blocks early claim/HDA closure. Its conservative
one-page Broadwell codec calculates an entry for a private physical address
below 4 GiB; it performs no store or transfer. Actual interval ownership and
mapping visibility/completion remain the next native boundary.

The separate [complete transfer core](scanout-transfer.md), source`68489058`,
originally supplied 4,096-entry owned manifests and joined child drain/retirement with
host fault/sanitizer qualification. It preserves the legacy native16-entry
observer and has no native provider. The next boundary is genuine maintained
interval ownership and a one-page mapping, not another synthetic capacity trial.

The separate [original-owner HDA/BCS diagnostic](intel-hda-bcs-shutdown.md) now
accepts already-disabled observation on source`a720d774`, release
`bd77ce8cff00a4a3`, session`session-000660022da620b1-00`. Census and BCS entry
agree, full preservation and HDA6/2/2/6 pass, and GPU11/HDA1 aliases retire in
307,103/500,000us outer lifetime. BCS attempts/stores0 leave enabled shutdown
unexercised. This does not identify why an earlier requester boot saw enabled
entry, or supply a reset/claim/memory grant. Next compose legal entry/shutdown
and reset admission under the same original owner, retaining all existing
geometry, source, epoch and deadline checks; do not synthesize an enabled case
or repeat unchanged observation boots as a substitute for that integration.

The separate [disabled-entry/reset composition](intel-entry-reset-composition.md)
now qualifies a sealed zero-store child before the unchanged joint reset path.
Its original census age, epoch and borrow return remain mandatory. Host/VM
qualification is complete. Native source0fadb55b/release0994cd9762acfca1 now
refuses enabled inherited BCS before its child or reset enters; full native
composition remains unaccepted. The next step is an explicit source-bound
enabled-ring ownership transition with fresh epoch/census and valid nonzero-
geometry reset semantics, preserving the old gates. An unchanged retry, geometry
clearing or a saved-observation token cannot supply that route. No memory or
completion grant is added.

The [enabled-ring transition](intel-enabled-ring-transition.md) is now a separate
v24 hardware-ready candidate (`c43d30d0` / `811ff18f86cf3d17`), with host/VM
qualification complete and native acceptance pending. It uses the original HDA/GT
owners, the captured enabled ring, one guarded disable, a fresh full census at
an advanced epoch and exact engine/reader preservation. Its first native
milestone ends with disabled submission and clean retirement. Reset from that
nonzero geometry still needs a separate contract; no old reset gate is widened.

The first native v24 trial (`811ff18f86cf3d17`) instead observes already-disabled,
zero-geometry entry and safely refuses before its enabled-only child/write.
HDA and all mappings retire within bounds; this does not accept enabled shutdown.
These contrasting captures motivated explicit original-owner routes for both
naturally observed entry states, preserving old geometry/epoch gates.

A separate [state-aware entry contract](intel-ring-entry.md) has host/VM qualification
for both captured sources and native acceptance of its already-disabled route. It keeps enabled one-store/epoch
advance distinct from disabled NULL-writer observation, requires fresh full
post-census and reader preservation on both, and ends before reset. Both old
recipes and geometry gates remain unchanged; neither observed completion nor
host modeling accepts a physically unexercised enabled writer.

## First decision: how ownership begins

Before another destructive native operation, choose and document a complete
ownership route against generation-specific references and the captured profile.
The route must answer:

1. Who transfers the exact GGTT interval and which physical allocations remain
   pinned? The populated16-entry candidate and the protected34MiB inherited
   region are unavailable until that transfer is established.
2. Which render, video, blitter, display, firmware and other requester clients can
   still access or change that interval, and what maintains their exclusion?
3. What hardware operation completes earlier accesses, with what exact scope and
   postconditions? BCS reset acknowledgement or PCI TP clear cannot stand in for
   missing posted-write, prefetch, cache or translation evidence.
4. What can still be restored safely after each possible store, and when must
   memory, mappings and exclusion remain pinned instead?

The selected design route is an **explicit cooperative OS graphics-driver
takeover**, extending the [existing cooperative EFI policy](intel-gt-access.md#opt-in-cooperative-efi-wake-contract).
Conforming firmware yielding the OS requester is a declared platform assumption,
not something inferred from stable mailboxes or an assertion that SMM is absent.
There is no captured firmware service that grants a spare GGTT interval. The
native implementation still needs to maintain the expanded ownership lifetime;
the current bounded wake policy alone does not transfer graphics memory.

The now-accepted composition binds the real preparation/requester/reset
cores in one lifetime: fresh engine census; five reset requests held; requester
observation while that hold remains active; exact reviewed reset action; fresh
post-reset state; reverse cancellation; full engine/display/HDA preservation and
retirement. The original preparation API completes cancellation before return;
the separate maintained-action/reset API supplies the required live boundary. A cancelled preparation
receipt cannot serve as that boundary. Epoch invalidation must precede any
possible reset store, and old censuses must become unusable.

The first software piece is the separate
[maintained read-only action boundary](intel-engine-prepare.md#maintained-read-only-action-boundary).
It brackets an observation with original-borrow guards and matching held-state
samples inside the unchanged100ms budget. It has no reset permission. The
standalone requester observer acquires its own borrow and cannot be nested
unchanged. The [held requester sampler](intel-held-requester.md) explicitly
binds the active preparation borrow; its isolated native provider now accepts
one exact-source combined capture and clean return, with3,272us preparation
headroom. This answers whether requester observation can fit within the maintained
hold and existing budget. A reset-capable composition remains separate because it
changes epoch and control-state semantics.

The fresh CPU translation retry (`8b91de5b`, release`b63d89044865e7a8`) retains
all censuses and bounds. Its host/image/VM qualification passes; native combined
timing remains pending. Its first native run refuses excluded inherited
backing/window revalidation before wake/reset access; exact predicate attribution
is the next diagnostic. It grants no GPU range or completion assurance.

The next qualified diagnostic (`e0ab9800`, release`b726c22e43838e36`) retains
the original first failed predicate and query context without a second probe.
Its host/image/VM checks pass. The native row identifies an entry-context refusal:
two registered address spaces before the range walk (`phase=1 reason=7 value=2`).
System init precedes this diagnostic. Next qualify startup ordering to establish
the existing sole-root context without relaxing root/occupancy gates or any
deadline. No wake mapping/write/reset occurs and combined timing remains pending.

The complete composition needs host fault injection at every transition.
It must preserve the existing BCS-only writer gate until a separate review
settles wider domain semantics. Broadwell GDRST full-reset bit0 is distinct from
per-engine bits1/2/3/4/7. The pinned Linux reset path prepares engines, resets,
then cancels, and repeats reset with50us settling for delayed register stability.
Do not widen domain8 to0x9e or assume readiness bits survive reset. See the
[pinned reset references](intel-engine-prepare.md) and
[reset contract](intel-bcs-reset.md). That planning block selected no broader native reset writer. The separate
[held BCS reset composition](intel-engine-held-reset.md) now implements the
BCS8-only epoch-aware lifetime, with a distinct native image and qualification
gates. Its first native run completes the reset helper and clean preservation/
retirement but misses the preparation deadline at103,702/100,000us. The combined
lifetime remains a timing nonpass; no memory transfer is accepted.

Before staging that composition, record the exact native action, reference-backed
register/memory effects, per-obligation evidence and failure-state ownership.
Any unresolved completion/ownership dependency retains refusal. A synthetic
positive-assurance provider would not establish transfer. A hold-plus-requester
observation-only trial is warranted only if its result resolves a specific
composition decision, not merely because both operations exist separately.

The next isolated native prerequisite is the
[original-claim GPU requester hold](intel-gpu-requester-hold.md): exact PCI
Command 7→3, bounded AF pending-clear observation and 3→7 restoration while the
original interval consumer and HDA/engine owners remain live. It adds no address
or completion assurance and must qualify independently before being used by a
future memory provider.

## Ordered delivery blocks

| Block | Implementation | Observable exit gate |
| --- | --- | --- |
| 1. Ownership protocol | Encode the chosen route as a single original-object, same-epoch transaction; bind provider, resources, interval and clocks. Preserve raw attempted/completed prefixes and retained state. Keep unrelated ordinary startup unchanged. | Actual-core fault tests cover copied/stale objects, reentry, clock expiry, provider loss, every store boundary and retirement refusal. The reviewed native protocol identifies the witness for each claimed assurance; unsupported prerequisites refuse. |
| 2. Native ownership qualification | Implement only the exact reviewed operation and native profile, with its own immutable recipe, checkpoint and collector. Any all-engine preparation needed for reset must remain live through that reset and its cancellation/preservation path. | Matching hardware evidence proves the intended operation and its scope, full display/backing preservation and verified return, within existing bounds. A clean reset alone does not close the memory obligations. |
| 3. One-page GPU mapping | Lease a transferred non-display GPU interval and pin one private RAM page. Bind DMA addressing/translation, CPU aliases/cache policy and original PTE. Implement exact PTE write, posting and required invalidation/completion sequence. | The page is the only changed translation; exact readback and documented visibility/completion pass. No plane, route or visible framebuffer changes. Unknown completion retains both address and RAM leases. |
| 4. Owned command completion | Where required by the selected route, own ring/context/status/completion backing and implement a finite generation-specific command sequence with a fresh nonzero completion value. This block moves earlier if mapping/retirement depends on it. | Completion is tied to the submitted request, original mappings and exact scope. Stale completion values, timeouts and unrelated engine completion cannot release backing. Never submit through an inherited ring. |
| 5. Restore and retire | Restore original translations only while ownership remains established, complete the required translation/cache/reader retirement, then release address and RAM leases. | Success and injected failure paths have explicit ownership outcomes. A known store followed by an unknown result cannot free, replay or optimistically restore memory. Native trial verifies preserved original display and clean retirement. |
| 6. Full scanout buffers | Connect the existing complete 4,160-entry transfer contract to a real native owner, then own two full buffers with checked stride, padding, layout/tiling, swizzle, DMA and cache policy. | Host overflow/extent/alias/lease tests and native buffer validation pass. The legacy16-entry observer is not a full native import. No truncated import is accepted. |
| 7. Flip publication | Connect owned buffers to surface programming, latch detection and old-reader retirement while preserving link, route and brightness. Integrate [publication](scanout-publication.md), [buffer lifetime](scanout-buffer-lifetime.md) and [reservations](native-scanout-reservations.md). | A real latch witness identifies the displayed buffer; the previous buffer remains pinned until its readers retire. Failed/uncertain publication quarantines backing. A frame counter alone is insufficient. |
| 8. Desktop qualification | Enable the native backend as an explicit candidate, retain verified recovery, and exercise drawing, resize/drag, window churn and I/O/audio overlap. | Automated repeated flips and teardown, saved screenshots/timings and endurance pass; attended moving-content checks verify absence of visible tearing and normal interaction separately. Only then consider default enablement. |

Blocks3–5 are one ownership problem, not independent permissions. Their order
must follow the selected hardware protocol. In particular, no completion command
may be used to justify the memory ownership it already requires.

## Work that can proceed in parallel

- Audit the hardware bootstrap route and its exact generation-specific evidence.
- Audit generic handoff, address-space, buffer and publication lifetimes; implement
  bounded software fixes and actual-core failure regressions independently of
  positive native assurances.
- Maintain the milestone ledger, collector failure classification and acceptance
  documentation without editing another device's evidence.

Only the integration owner builds, stages or runs a VM harness in this checkout.
Integrate shared changes before preparing one candidate. Neither parallel work
nor a host test changes the installed native release's acceptance.

## Validation and stop conditions

Host tests establish software lifetime/order/failure behavior. Object and staged
image checks bind the real native addresses, permissions, widths and writer
isolation. Exact-stage VM trials establish refusal, persistence, safe automatic
return and missing-workspace behavior. None proves native GPU ownership.

Each physical candidate needs a matching model/profile, immutable source/release,
recovery, saved prerequisite checkpoint, in-guest progress and strict final
collection. Keep the existing100/300/500ms bounds for the current dependent,
owner and outer protocols; do not extend them to conceal a composition failure.
A distinct future protocol needs its own reviewed timing contract rather than
silently changing these receipts. Keep volume1% for automated trials.

Stop before issuing a new operation if its ownership, exact resource interval,
cache policy, completion scope or restoration safety is unresolved. After a
possible store, unknown ownership/completion retains resources and halts visibly;
a timeout is not permission to free them. Safe handled outcomes with verified
save/unmount return automatically to Ubuntu. Missing final markers, retained
state, incomplete raw coverage and failed persistence remain nonpasses. Keep
failed evidence and backups outside disposable build artifacts.

The next ready-for-hardware checkpoint must name the operation it will prove,
which obligations it can actually close, and what remains open. Do not schedule
another observation-only trial unless it resolves a specific protocol decision.


The pre-user-init combined retry is now qualified in source`9c788f3f`,
release`8d3839aaa57f707d` (main`486b6d2a`). Its isolated main defers user init
only for the exact terminal held-reset recipe; ordinary-image service startup
and diagnostic save/unmount/return/halt paths pass separate VM regressions.
Original sole-root/count/occupancy guards, all preservation work and100/300/500ms
bounds remain. One native trial will exercise the full maintained preparation,
PCI capture, BCS8 reset and cancellation lifetime. Native timing, all255
completion obligations and managed GPU-memory/tear-free acceptance remain open.


That pre-user-init native trial now passes in97,414/100,000us, including the
reset and complete preservation/return. The initial collector omission for the
healthy zero-code witness is fixed and reviewed against identical raw logs;
original classification is retained. This closes the bounded composition gate.
The next implementation is the exact interval/private-memory/completion owner
in the managed-memory plan, with no GPU PTE store before transfer is established.


The next hardware-ready checkpoint is source`23af85e2`, release`d72619c4e02bb721`:
[joined backing ownership](scanout-memory.md), full padded sizing and allocator/
CPU-borrow/range/publication retirement are qualified in host and guest tests.
The isolated native trial exercises two full private buffers and expected
unknown-range refusal, with no GPU writer or grant. Its PMM/frame-tag/CPU mapping
and quarantine accounting resolve the new backing-adapter qualification boundary;
it does not repeat or replace the accepted shadow publication. Exclusive GGTT
transfer, owned completion and real buffer/flip publication remain open.

## Current original-owner entry/reset result

Air7,2 source `9e67bce7` / release `74d46f42447d218e`, session
`session-0006600e477bf0c3-00`, accepts the bounded same-owner kind 2
zero-geometry entry/reset/re-arm/claim/preservation path. Original full initial
census, four read-only BCS8 samples, fresh full post-census/readers, source and
provider/epoch binding, registered returns and clean GPU/HDA/exclusion retirement
verify. Entry stores remain zero/epoch 0; the existing reset advances epoch 0→1.
Entry is 90,760/150,000 us, handoff 31,895/100,000 us, preparation
91,213/100,000 us, HDA 318,012/400,000 us and outer 368,571/500,000 us.
All deadlines remain unchanged; exact raw checkpoint, all prior files, offline
allocation and Ubuntu recovery pass. This one bounded pass does not establish
repeatability or native tear-free presentation. See the
[composition contract](intel-state-aware-reset.md) and [unit record](machines/macbookair7-2.md).

The entry/reset composition milestone is complete for this exact source and
observed route. Main `7c1a08a0` is integrated afterward with affected local
checks; the installed native payload remains frozen `9e67bce7`. Nonzero geometry
and enabled entry writing remain separately unaccepted. Next is the remaining
firmware/DMA/cache/translation/reader retirement and exclusive GPU address/RAM
ownership protocol, then managed backing, actual command completion where
required and real flip publication. Blocks 3–7 above remain open. A reset alone
does not close those obligations: mask 255, assurances 0 and managed pages 0.
Keep full original live-object/deadline rules; no geometry clearing, forced
enable, saved-receipt authority or unchanged observation/reset retry. No new
trial is armed.

## Current entry/requester trial: safe nonzero-geometry refusal

The v27 trial on Air7,2 source `cef27b1c` / release `127a222d11cc79fc`
verifies the naturally enabled kind 1 entry writer, fresh post-census/readers,
original return and clean HDA/GPU retirement. Its reset guard then refuses the
nonzero geometry, leaving preparation/reset/requester unentered. Full completion
is **not** accepted. The [composition result](intel-entry-requester.md#native-result-enabled-entry-completed-resetrequester-safely-refused)
and [unit ledger](machines/macbookair7-2.md) retain `completed=NO`, all alerts and
independent safe file/recovery proofs. Previous kind 2 zero-geometry reset
acceptance remains unchanged. A separate nonzero-geometry ownership/epoch protocol
is needed before this route can continue; no geometry clearing, forced state,
old-gate widening or unchanged retry is planned. Managed memory/real flips remain open.

## Current buffer ownership integration

The [original startup source](intel-startup-source.md) now accepts one native
already-disabled route, while its enabled route remains unaccepted. The next
[private-buffer binding image](intel-startup-buffers.md) connects original RAM
holds to that same live reset/source lifetime, without substituting a saved
receipt. Two full padded buffers must stay pinned through source, reset and
outer cleanup, then verify and release exactly once. Host/model evidence is not
native timing acceptance; this still grants no GGTT interval or GPU PTE writer.


The [v31 original-source buffer trial](intel-startup-buffers.md#native-result-original-already-disabled-route-accepted)
now passes one native kind 2 lifetime on runtime876b500e/releasec154. Both full
private buffers stay pinned through actual outer retirement, then pass full
patterns and release exactly once; preparation98,198/100,000 us. This closes
that route's RAM/source binding prerequisite only. Exclusive GPU address/range
transfer, completion/cache/reader ownership and actual GPU publication remain
open; no managed GPU pages or tear-free presentation are accepted.


## Current original-source transfer result and next ownership step

Source `f638ae7c`, release `8d0181c0ed0a4708`, now accepts one native v32
kind 2 source/buffer/transfer registration and known-authority refusal lifetime.
The transfer child is 45 us; preparation is 97,996/100,000 us and all original
source/root/alias holds retire, followed by full patterns and exactly-once RAM
release. The [unit result](machines/macbookair7-2.md#native-v32-original-source-transfer-lifetime-accepted)
records strict raw/checkpoint, media and recovery proofs. All five hardware
assurances remain absent and all eight completion obligations remain open.
No further identical refusal trial is needed for this completed prerequisite.

The next bounded implementation is a **maintained original-source requester
hold**, followed by an actual interval/completion proof. The existing
`intel_gpu_requester_hold_run` belongs to the older interval-claim graph and
restores Command 7 before returning. Its receipt cannot authorize a child of
the newer state-aware source, nor supply requester inhibition during mapping.
Do not transplant its claim pointer, use a receipt from another boot, or treat
Command 3/AF pending-clear as device-wide DMA completion.

1. Define an original one-use hold beneath the real state-aware source/buffer
   registration. It must retain the exact route, source/reset epoch, original
   provider, RAM holds and CPU exclusion. Its inhibited state must enclose the
   intended child and prevent parent return; restoring state follows child
   retirement, rather than preceding it.
2. Reuse the exact captured PCI capability/profile checks and Command-halfword
   7→3→7 operation semantics. Bind every full profile, pre-store read, issued
   prefix and pending sample to this original hold. Scope the expected Command
   change to the original native owner only. Lost source, ambiguous stores or
   unknown retirement retain the full chain and never replay restoration.
3. Enforce the original preparation 100 ms, GT 300 ms, HDA 400 ms and outer
   500 ms origins throughout. The latest 2,004 us preparation margin is measured
   once, not spare capacity promised to new work. Qualify batching or admission
   changes against actual guard/source/map/clock fault controls before adding
   the operation. Preserve each required full validation and final store clock;
   do not extend deadlines, skip witnesses or add an unbounded poll.
4. Exercise both naturally observed entry routes in actual-core/model tests,
   plus every read/store/clock/child/return failure. Native enablement needs a
   separate exact image/recipe/strict receiver, source-matched VM persistence,
   capacity and recovery checks, then one bounded physical trial. Its result
   accepts only the observed route and exact control/retirement scope.
5. After maintained requester control, specify the real cooperative firmware,
   engine/prefetch, translation/cache, inherited backing and display-reader
   witnesses for the proposed interval. These are independent requirements;
   neither this hold nor the BCS reset clears them. Only their reviewed live
   composition may reach the first one-page PTE transaction.

Steps 1–4 above are now implemented and one native enabled-entry lifetime is
accepted in the [v33 maintained requester result](intel-source-requester.md#native-result-original-enabled-entry-lifetime-accepted):
source `a7c84ce5`, release `6f8fea336425b123`, session
`session-0006602d3e4e59ec-00`. Original kind 1 entry0→1/reset1→2, both RAM
holds, transfer and CPU/root registration enclose PCI7→3→3→7, the inhibited child
and full closing validation. Requester scope is658us, child38us;
preparation98,884/100,000us, complete preservation and exactly-once RAM release,
strict raw/checkpoint and media/recovery proofs pass. Disabled v33 entry,
pending-drain branch and repeatability remain unaccepted. This closes the
requester-control lifetime prerequisite, not the actual interval/completion
requirements in step5. All255 obligations and zero positive assurances remain.

Main4016 is now integrated. Subsequent v34 all-five readiness holds and v35
original-source PCI/cache/reader observations are qualified as recorded in the
[unit history](machines/macbookair7-2.md). Latest source `4b4b4d5d` /
release `4751b92fb87ad132` accepts one kind 2 version3 requested-CPU-alias lifetime:
four full 1,356-page observations use actual PAT0/WB, writable/supervisor bits and
four 2 MiB leaves per span. Raw NX bits are clear. Diagnostic mappings/holds/RAM
retire cleanly and all prior files/recovery preserve. This neither donates whole
large leaves nor proves other aliases, coherence or any hardware completion bit.

Next bind exhaustive aliases/coherence and the actual step5 DMA/prefetch/cache/
translation/firmware/display-reader witnesses before a GPU PTE writer. The latest
preparation is 99,693/100,000us, leaving only 307 us
in one run; measure/reduce overhead before adding excluded work. No deadline is
extended, no full guard skipped, and no repeatability or timing cause is claimed.
A completed requester/readiness hold, clear AF status or saved reset receipt
must never be promoted to internal graphics/display DMA or cache retirement.
No new trial is armed. Ordinary desktop still uses the inherited framebuffer;
all 255 obligations, zero managed GPU pages and native tear-free remain pending.

The specialized VMM follow-up source `634ab653` /
release `5a204843df11446b` now passes one enabled-entry kind1 original lifetime,
including entry0→1/reset1→2, receipt3 requested mappings and full diagnostic/
media/recovery retirement. Preparation remains 99,679/100,000us,
with only 321us margin. Different routes prevent a
controlled comparison with the earlier4b kind2 run; no useful new native
headroom or repeatability is claimed. Next isolate full-admission/control and
census costs with bounded source-bound evidence before adding ownership work.
All checks/deadlines and all 255 hardware obligations remain; no trial is armed.

Air7,2 runtime42b17c5f now accepts one v35 kind2 span-admission/census timing
lifetime:93,392/100,000us preparation,6,608us margin, complete original retirement
and file/recovery preservation. The56 preparation census sample envelopes cover
83,843us and overlap control brackets; repeated census work remains the dominant
measured cost. Same-route4b was99,693us (one sample per source, no causation or
repeatability claim). No checks/deadlines were removed or extended. See the
[current unit result](machines/macbookair7-2.md#native-v35-span-admission-and-census-timing-accepted).
Next use this baseline to bound outstanding DMA/cache/translation/firmware/reader
protocol work. All255 actual ownership obligations and zero managed GPU pages
remain; ordinary desktop still uses the inherited framebuffer. No trial armed.

Air7,2 runtimeb10517bd/release3c9c4bfc2b632cc4 now accepts one original kind2
[v35 whole-root CPU alias inventory lifetime](machines/macbookair7-2.md#native-v35-whole-root-cpu-alias-inventory-accepted).
Two scans each visit110 logical table paths/56,320slots/47,369present leaves;
each1,356-page private span has only its expected present mappings. Preparation
94,806/100,000us leaves5,194us; original diagnostic retirement and all1,524prior
files except metadata preserve, with three exact logs and clean offline recovery
(1,527files/165sessions). Banks survive distclean; USB unmounted, no run/one-shot
outstanding. Fresh main4016 is integrated; PR19/379 remain independent. This is
point-in-time sole-root page-table evidence, with no stale-TLB/SMP/GPU/IOMMU,
DMA/cache/reader ownership or repeatability grant. Next establish remaining
completion/exclusion witnesses before GPU interval/PTE/submission authority.
All255 hardware obligations/zero managed GPU pages/native tear-free pending;
no sibling acceptance and no checks or deadline extensions.

Air7,2 runtime2bde9498/release3807a53c3829ba9c now accepts one original kind2
[private CPU translation/writeback lifetime](machines/macbookair7-2.md#native-private-cpu-translation-and-writeback-accepted):
2,712 local target invalidations,173,568 line operations and fourfences complete
in12,205/100,000us before GPU acquisition. The original held observations and
full retirement pass, with GPU preparation94,782/100,000us (5,218us margin),
exact2,712page release/DMA57→57 and offline file/recovery preservation
(1,530files/166sessions). Banks survive distclean; USB unmounted and no trial
or one-shot outstanding. Main4016 remains integrated, PR19/379 independent.
This accepts the targeted CPU operation for that lifetime only; all255 actual
GPU/DMA/prefetch/cache/translation/firmware/display-reader obligations and zero
assurances/managed GPU pages remain. Next establish device-side completion and
reader exclusion/retirement before GPU interval/PTE/submission authority.
Enabled route for this source, repeatability and native tear-free remain pending.

The [disabled-state graphics-unit VT-d drain protocol](intel-vtd-drain.md) is now
host-qualified against the prior captured CAP/ECAP. It deliberately avoids
graphics remapping activation and cannot satisfy a flushed GPU pipeline, cache,
prefetch or reader witness. Native integration must join its admitted command
alias, registered original source child, raw/strict receipt and clean retirement
in one bounded opt-in trial. No observation-only reboot or ownership-bit change
is scheduled from this host result.


Air7,2 now accepts one bounded original kind2 graphics-remapper drain and complete
diagnostic retirement on `e271fd2c` / `03ea83a4578614d5`; see the
[unit evidence](machines/macbookair7-2.md#native-disabled-state-vt-d-drain-and-diagnostic-return-accepted)
and [protocol scope](intel-vtd-drain.md#first-bounded-native-drain-acceptance).
The user-authorized version3 policy allows150ms aggregate preparation/verified
return, measured102,810us; original individual hardware and parent bounds remain.
This removes the observed software100ms aggregate refusal for one new sample;
older failures remain rejected. The operation drains only AT00 memory already
processed by this graphics remapper. It does not establish that all GPU work
has reached it, invalidate GPU translations/caches, exclude firmware/display
readers or permit a private GPU interval. Those remain the next ownership
protocol work before managed-memory publication. All255 obligations, zero
assurances/managed GPU pages and inherited-framebuffer desktop remain unchanged.


The subsequently integrated software component is the
[System Agent GGTT invalidation protocol](intel-ggtt-invalidation.md): one exact
MMIO101008 DWORD1 followed by an ordered posting read, with original source/
root/epoch/clock and retained-failure checks. Both100/150ms actual-core matrices,
sanitizers,16 weakening controls and image isolation are locally qualified.
The separate combined native image now accepts one Air7,2 kind2 lifetime on
`fe3919ec` / `451221606bdf74f7`: remapper drain plus exact GGTT operation and full
original retirement in103,582/150,000us, with752us GGTT child. Its write-only zero
read is not an ACK or a per-engine pipeline-flush proof. See the
[native scope](intel-ggtt-invalidation.md#first-bounded-native-combined-acceptance).
The next boundary remains actual outstanding DMA/prefetch, GPU pipeline/cache/
per-engine translation and every firmware/display-reader completion, tied to
the original owner before private mapping/publication. This bounded new witness
closes no whole-device assurance bit and creates no managed GPU page.

The next command layer now has a host-qualified
[private BCS packet/completion protocol](intel-bdw-bcs-flush.md). It requires an
already-owned stopped ring/context, fresh private completion page, admitted
mapping/cache policy and original source/clock. Its known publication/submission
and nonce completion are separate, bounded steps; unknown state retains backing.
It cannot bootstrap those prerequisites, execute through an inherited ring or
prove other engines/firmware/display readers retired. No native caller/image or
new hardware acceptance follows. Next establish the genuine private command
resource owner and its initialization/retirement before native submission.

One native original kind2 [CPU command-arena lifetime](intel-command-memory.md)
is now accepted on Air7,2 `4864ad3a` / `838082d16f6be16d`, with four WB CPU aliases,
full16KiB preservation, exactly-once release and complete parent retirement.
The subsequent [four-page GPU mapping transaction](intel-command-mapping.md)
is host-qualified: it registers that CPU hold, requires an already transferred
interval and fresh independent ownership, publishes/restores through the existing
cores and retains every uncertain lifetime. It has no native provider or image
caller. Next establish the actual firmware/engine/DMA/cache/reader interval and
ordered completion witnesses, then integrate the original native adapter and
receipt chain. Executable LRC and submission remain separate steps. All255 GPU
obligations, zero positive assurances/managed GPU pages and native tear-free
pending remain; host composition does not accept any new hardware operation.


The separate [full-GT reset/fence protocol](intel-bdw-gt-bootstrap.md) now has
host qualification for the next fresh-owner bootstrap. It preserves the old
BCS8-only writer and imports no memory-completion assurance. Both timing policies,
callback/clock/proof faults, exact 32-fence restoration, unknown issuance and
native compiler/image isolation are tested. Its new original native parent and
epoch-aware post-reset source are not implemented; the accepted BCS ancestry
cannot host it unchanged. Keep fenced CPU clients, including the console,
stopped through restoration, and qualify the new source/receipt/recovery chain
before a physical full-reset trial. Actual interval/DMA/cache/all-reader ownership
remains necessary before a native mapping or submission.

## Existing-mapping reservation bridge

The [native existing-mapping census](intel-bdw-stolen-scanout.md#native-v51-read-only-observation-complete)
now completes after isolated pre-init dispatch. A separate
[borrow backend](intel-bdw-stolen-borrow.md) connects an already owned reservation
of those two external spans to the existing memory/hold lifecycle without PMM
allocation/free or a GGTT store.7,360 host cases/16 controls, sanitizers/native
frames and lifetime regressions pass. No native producer grants its rights;
CPU aliases, first RAM store, live reader ownership and tear-free remain pending.
The next native integration must establish the original live provider before
wiring this bridge in; saved vectors and successful resets are insufficient.

The [native v52 reader/cache preflight](intel-bdw-stolen-scanout.md#native-v52-reader-and-cache-observations-complete)
now completes on Air7,2. Only primaryA is sampled active; existing PAT5 gives
uniform hypothetical WC throughout both full candidates. All aliases retire
and source/media/recovery evidence verifies. This closes those observation
questions. Next implement the original live reservation/firmware/DMA/cache/
all-reader provider before the first writable alias; then visibility, initial
plane transition, latch/old-reader retirement and compositor/endurance. Stable
snapshots and a valid cache-type combination supply no ownership right.

The [native v53 CPU backing guard](intel-bdw-cpu-backing.md#native-result) also
completes: all3,072 candidate pages have reserved carriers/PMM tags, and the
actual whole-root scan finds no intersecting CPU alias. The22.924ms phase fits
the original second-pass budget. This closes CPU eligibility observation only;
an exclusive maintained reservation and the firmware/DMA/cache/all-reader proof
producer are still needed. Do not repeat this unchanged diagnostic or treat its
saved admission result as a live borrowed-source token.

The [native v54 guard](intel-bdw-cpu-backing.md#native-guard-result) maintained
CPU mapping exclusion through pin, acquisition, check, close and unpin on both
candidates in 24.119 ms. The hardware ownership work now centers on the
original firmware reservation and maintained requester, engine, DMA, cache
and reader proof. Writable CPU aliases depend on that ownership.

The [native v55 ownership gate](intel-bdw-stolen-scanout.md#native-v55-ownership-gate-result)
completed with clean release. The first unmet condition was an explicit
firmware transfer of the two inherited candidates. UEFI GOP describes the
active framebuffer, and the captured Air7,2 firmware interfaces provide no
verified transfer for the two extra spans. The active route is OS-allocated
backing under a cooperative native graphics-driver takeover. Linux i915
provides a design reference: GGTT reservations and reclamation are part of
driver initialization, with separate handling for the inherited framebuffer.
[UEFI GOP](https://uefi.org/specs/UEFI/2.10/12_Protocols_Console_Support.html#graphics-output-protocol)
[Linux v6.12 GGTT initialization](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/i915/gt/intel_ggtt.c#L761)
[Linux v6.12 initial plane](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/i915/display/intel_plane_initial.c#L127).

1. Use [owned linear backing with a translation tail](scanout-memory.md#broadwell-translation-tail).
   Keep the full inherited fence, all existing display translations and their
   physical backing pinned.
2. Implement native admission of an exact GGTT interval under the boot-scoped
   owner. Bind all protected ranges and original entries to the same live
   requester/engine/firmware lifetime. Require actual completion and exclusion
   evidence before granting the interval to the allocator.
3. Qualify one mapping and exact restoration with private backing, real
   ordering, translation invalidation and observed completion. Then qualify
   both complete surfaces and the initial tiled-to-linear primary transition.
   Keep the inherited surface pinned until independent reader retirement.
4. Exercise repeated flips and restoration before compositor integration and
   physical tear-free acceptance.

The [transfer-backed publication path](scanout-transfer.md#capture-and-maintained-ownership)
now binds the leased entry to the original GGTT vector across preparation,
exposure and restoration. Host tests cover the one-entry transaction and a
late conflict in the second full buffer. The next native checkpoint is an
interval provider inside the [original post-reset owner](intel-bdw-gt-bootstrap.md#same-owner-post-reset-memory-preparation-wire6).
It needs to revalidate the enabled display's full footprint, other readers
and the original backing in that lifetime. It also needs separate pipeline,
cache and reader completion witnesses before arming the first aligned QWord
PTE store. [Linux v6.12 GGTT insertion](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/i915/gt/intel_ggtt.c#L405).

The [wire9 preservation image](intel-bdw-gt-bootstrap.md#held-display-translation-preservation-wire9)
adds exact comparison of the inherited display's 128 trailing translations
and one prospective slot before reset and after original memory maintenance.
The MacBookAir7,2 matched both vectors and retired all four read-only aliases.
The [wire10 hardware trial](intel-bdw-primary-range.md#native-wire10-result)
also verified the live primary footprint, reader controls and display wells
in the same held window after memory maintenance. The
[wire11 hardware trial](intel-bdw-primary-range.md#native-wire11-result)
showed VGA, framebuffer compression and panel self-refresh inactive in both
samples bracketing that footprint. The
[wire12 trial](intel-completion-prerequisites.md#native-wire12-result) reached
Ready for Reset on all five engines and observed no engine or L3 flush-and-block
acknowledgements. Before granting a writable interval, the hardware-backed
owner must maintain this exclusion and establish completion of outstanding
accesses, prefetched reads and cache effects. The Air7,2 has since verified
four consecutive vblank round trips to an existing read-only alias near
the top of the GGTT, with distinct Pipe A CRCs and exact restoration.
Physical qualification of newly staged pixels, writable range ownership
and desktop teardown remains open.
[Air7,2 upper-GGTT result](machines/macbookair7-2-current.md#current-air72-work-on-pr-301)

The [first candidate's physical backing check](intel-bdw-primary-range.md#first-candidates-original-physical-backing)
now checks aliases between the selected PTE's original physical target and the
complete sampled primary image and translation tail. Saved wires 10–12 confirm
that physical separation. Keep the target reserved while a live owner proves
firmware exclusion and interval-specific completion before the first write.

The [reset boundary review](intel-completion-prerequisites.md#reset-and-display-recovery-decision)
rules out PCI AF FLR for a trial that preserves the running display. A
reset-based takeover would first need independent eDP and audio reinitialization.
The exact diagnostic now has VM receipts for saving and resetting without a
framebuffer and for halting over serial when its workspace is missing.

The [Air7,2 eDP recovery core](intel-bdw-edp-recovery.md) now covers PPS
power-up, AUX/DPCD training, the DDI/pipe register sequence and backlight
admission in the joined host fixture. The next step binds original PHY,
clock and mapping evidence to native MMIO and an independent fetch proof.
Qualify that recovery before adding any GGTT store.
