# Native input and display latency

Use this alongside [bringup](device-bringup.md) at the first interactive
desktop, when changing input or presentation, and during integrated use.
A frame can latch on the next refresh while input waits an extra frame.
Measure both. Record any missing timestamps as gaps in coverage.

## Run the comparison

1. Keep a working fallback. Record unit, runtime source, release, session,
   workload, physical and logical mode, refresh, scale, pointer speed and
   acceleration, controller, power state and active services. Pick one change.
2. With the same settings and window, make slow unheld sweeps, fast reversals,
   held title-bar drags, releases and edge movements. Check two-finger scroll
   and click suppression separately. Repeat during a save or busy redraw.
   Ask about visible jumps, lag, lost holds and unintended clicks.
3. Use an unchanged baseline and repeat with the candidate. Prefer replay of
   identical motion for gain experiments. Report differences in manual input.
   Keep each service policy in a separate trace. For the original alternating
   Pro11,2 experiment use its phase-aware decoder below.
4. Compare each interval's count, median, p95 and maximum in microseconds.
   Include observed/total reports, moving and stationary scans, queue loss,
   frame cadence, latch misses and teardown from the profile's own receipts.
   Compare held and unheld work separately. Report competing explanations
   and incomplete coverage. Avoid a universal pass threshold.
5. For long runs keep bounded time bins with frame and input counts, worst
   queue age, gap and present duration, large steps and policy changes.
   Exercise input again late in the run. Preserve startup and exit separately.
   Minute maxima cannot recover per-event percentiles. An idle gap can include
   a pause while the operator reads or saves.

## Choose the decoder

Use one saved session snapshot per command. Verify its origin and return
with the profile collector first. These decoders describe timing only.

| Log markers | Command |
| --- | --- |
| `device-latency: v=1` | `python3 tools/device_latency.py "$LOG"` |
| Historical `pro112-pointer: v=1` | `python3 tools/pro112_pointer.py "$LOG"` |
| Same trace with `pro112-ring: v=1` counters | `python3 tools/pro112_ring.py "$LOG"` |
| `pro112-daily:` and `pro112-minute:` | `python3 tools/pro112_daily.py "$LOG"` |

For historical pointer captures check `full`, unmatched scans, motion sum
mismatches and clock continuity. A full buffer can preserve useful failure
evidence while losing the end. The ring decoder handles crossings between
service modes and excludes transition frames from its position comparison.
Use `--mixed` on daily replay to investigate profile changes and report the
unmet fixed-profile goal. Keep the original app, USB and broker checks.

The [Pro11,2 investigation](machines/macbookpro11-2.md#december-18-cursor-latency-investigation)
saw the median latest observed motion to frame acceptance change from
30.460 to 20.660 ms. Different gestures and sampled observations limit the
comparison. Neither value is a target for other machines.

## Add a short trace to a new diagnostic profile

The [recorder](../kernel/diagnostics/device_latency.h) is an optional include.
No production profile is switched on by this guide. Use a private diagnostic
build, one serialized writer, one monotonic microsecond clock and fixed
storage sized for both the memory budget and available log space. For example,
512 events occupy 24 KiB before text formatting on x86_64.

```c
#include "device_latency.h"

static struct latency_event events[512];
static struct latency_trace trace = {
    .events = events, .capacity = sizeof events / sizeof events[0],
};
```

Start with an empty queue. Use the existing driver's synchronization and
collect timestamps at the actual boundaries. Do not log to the console,
poll extra endpoints or change controller ownership in the measured path.

| Hook | What the adapter supplies |
| --- | --- |
| `latency_motion(&trace, seen, dispatch, enqueue, dx, dy)` | One successfully queued nonzero relative motion after gain. First observation of a pending event or zero if unavailable, then dispatch and enqueue times. |
| `latency_scan(&trace, now, parts, dx, dy, held, moved)` | One dequeued motion batch. Carry the exact count of constituent motions, its signed sum, button state and whether the position changed after clipping. Preserve button boundaries. |
| `latency_frame(&trace, entry, arm, accepted, sequence)` | Every accepted frame with entry, hardware arm, acceptance and consecutive sequence. A motion queued during a wait can be scanned for a later frame. |
| `latency_dump(&trace)` | Stop capture after the last queued batch has a following accepted frame. Dump once after handback. Retain the device's own error, latch and restoration receipts. |

The short trace assumes ordered relative motion and synchronous presentation.
Use a dedicated decoder if the backend has multiple frames in flight, no
observable arm or acceptance, or a different input model. Never substitute a
submission timestamp for a latch. Record drops, cancellations and pure button
or scroll events with the existing device diagnostics. Exclude a lossy run
from the timing comparison.

The [replay tool](../tools/device_latency.py) rejects overflow, invalid
timestamps, missing frames, motion mismatches and unmatched batches. It
associates each scan with the next frame. `oldest_to_scan_us` measures queue
age. `scan_to_entry_us`, `entry_to_arm_us` and `arm_to_accept_us` separate
client and presentation work. `seen_to_dispatch_us` measures observed waiting.
`last_seen_in_update_us` uses the latest **observed** constituent of each
position-changing scan. The held and unheld versions use the same sample rule.
Counts show which scans had an observation. The replay uses the Pro11,2
nearest-rank convention, including the lower median for even counts.
Unobserved events contribute to queue timing only
where timestamps exist. Multiple scans can share one presentation opportunity.
The first observation misses earlier transport delay and acceptance precedes
physical scanout. These intervals cannot establish finger-to-photon latency.

Run `make test-device-latency` for the recorder-to-replay fixture and the
original Pro11,2 pointer, ring and daily replay tests. No hardware is required.
