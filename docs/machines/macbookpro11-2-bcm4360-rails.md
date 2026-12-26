# MacBookPro11,2 wireless supply measurements

**22 December 2026 — feasible at a suitably equipped bench, unmeasured
on this unit.** An independently powered recorder can follow the SMC
output and both connector supplies even if the Mac stops executing code.
No validated onboard source retained those waveforms. Actual residual
voltage, discharge time, rebound and simultaneous off time are unknown.
This is a measurement specification. The [native hold](macbookpro11-2-bcm4360-reset-trial.md#do-both-card-supplies-turn-off-during-a-stall)
remains in effect.

## Candidate observations

The [820-3662-03 functional test list](https://www.informaticanapoli.it/download/SCHEMIELETTRICI/APPLE/820-3662-820-3547-A1398/MacBook-Pro-A13981J45-DVT-MLB-820-3662-03-051-0456.pdf#page=71)
names the two supply nets, AP_RESET_CONN_L and ground under J3501.
It gives no physical probe coordinates and does not list the SMC wake
enable there. Before any measurement, a qualified bench must identify
the installed logic board and card, match the layout and component
population, and verify continuity with power removed. The identifiers
below are schematic references only.

| Synchronized channel | Net | Candidate on the reference drawing |
| --- | --- | --- |
| SMC wake-source enable | SMC_S4_WAKESRC_EN | [R5190 pin 1](https://www.informaticanapoli.it/download/SCHEMIELETTRICI/APPLE/820-3662-820-3547-A1398/MacBook-Pro-A13981J45-DVT-MLB-820-3662-03-051-0456.pdf#page=42) on the signal side of the 100 kΩ pull-down, also [U8170 input 1](https://www.informaticanapoli.it/download/SCHEMIELETTRICI/APPLE/820-3662-820-3547-A1398/MacBook-Pro-A13981J45-DVT-MLB-820-3662-03-051-0456.pdf#page=66) |
| WLAN supply | PP3V3_WLAN | [J3501 pin 1](https://www.informaticanapoli.it/download/SCHEMIELETTRICI/APPLE/820-3662-820-3547-A1398/MacBook-Pro-A13981J45-DVT-MLB-820-3662-03-051-0456.pdf#page=34), same net as C3522 pin 1 and L3504 pin 1 |
| Bluetooth supply | PP3V3_S3RS4_BT_F | [J3501 pin 18](https://www.informaticanapoli.it/download/SCHEMIELETTRICI/APPLE/820-3662-820-3547-A1398/MacBook-Pro-A13981J45-DVT-MLB-820-3662-03-051-0456.pdf#page=34), same net as C3532 pin 1 and L3505 pin 2 |
| Card reset, recommended fourth channel | AP_RESET_CONN_L | [U3540 RESET* output, pin 4](https://www.informaticanapoli.it/download/SCHEMIELETTRICI/APPLE/820-3662-820-3547-A1398/MacBook-Pro-A13981J45-DVT-MLB-820-3662-03-051-0456.pdf#page=34), also in the J3501 test list |

Measure the two supplies on the connector side of the ferrite beads.
PP3V3_WLAN_F and the voltage divider for U3540 are upstream of L3504.
PP3V3_S4 is upstream of L3505. The connector voltage alone cannot rule
out a separate retained supply inside the module.

The SMC output of interest originates at [U5000 J13](https://www.informaticanapoli.it/download/SCHEMIELETTRICI/APPLE/820-3662-820-3547-A1398/MacBook-Pro-A13981J45-DVT-MLB-820-3662-03-051-0456.pdf#page=41).
SMC_PME_S4_WAKE_L and WIFI_EVENT_L are separate signals. S4_PWR_EN is
the output of the OR gate and cannot identify its individual inputs.
The [onboard sensor review](macbookpro11-2.md#wlan-voltage-and-smc-evidence--21-december-2026)
found zero AirPort current and power even in D0. Neither that pair nor
the ALS light sensor can measure rail decay.

## Capture requirements

- Use independently powered acquisition and storage on one timebase.
  Keep the module connected under its normal load. Record the button
  or PM_PWRBTN_L independently as a trigger with pretrigger history.
  Three analog channels cover the requested signals. Add reset and
  synchronized evidence of PM_SLP_S5_L, PM_WLAN_EN, S4_PWR_EN and host
  progress to attribute the sequence during a stall. Triggering solely
  on the SMC falling edge would miss a failure to fall.
- Use [DC coupling and high input impedance](https://www.tek.com/en/documents/application-note/getting-started-power-rail-measurements-application-note).
  Verify the reference and common-mode range for each probe. Preserve
  [protective grounding](https://download.tek.com/manual/5Series-MSO-Service_077130705_RevA.pdf#page=9).
  Account for probe loading, channel skew, offset, noise, gain error,
  bandwidth and clipping. Preserve full-resolution raw data including
  the near-zero region. A digital logic trace alone loses residual voltage.
- Loading matters most when other discharge paths are weak. For scale,
  10 MΩ across an isolated 10 nF capacitor gives a 100 ms time constant.
  This is a probe-loading example using the C3532 label. The actual
  connected Bluetooth load is unknown. For WLAN, TI lists a typical
  [1.25 kΩ output pull-down](https://www.ti.com/lit/ds/symlink/tps22924c.pdf#page=5)
  at 3.3 V input, ON low, 3 mA and 25 °C. Neither value sets the card's
  off time. Check loading against the intended voltage and timing accuracy.
- Preserve an uninterrupted record from stable operation through
  shutdown, the complete off interval and restart. Use a sample interval
  and analog bandwidth adequate for the shortest relevant glitch. Check
  actual record length at the chosen channel count. Compare ordinary
  shutdown, warm restart and any separately approved forced cases on AC
  and battery. A responsive-host test cannot establish stall independence.

## Offline analysis

The [CSV reader](../../tools/pro112_rail_trace.py) reads saved data only.
Use seconds relative to an independent marker before the first transition,
with at least two negative-time samples at stable high levels. Use volts.
The required header is `time_s,wake_v,wlan_v,bt_v`. A final `reset_v`
column is optional for a reset line initially high. Retain the original
instrument file and calibration record.

```sh
python3 -B tools/pro112_rail_trace.py "$trace" \
  --residual-start-s "$window_start" --end-s "$before_restart" \
  --max-gap-s "$largest_allowed_gap" --error-v "$worst_voltage_error"
```

Select the residual window independently of the observed minima. Record
its bounds and keep the end before restart. Supply a worst-case absolute
voltage error covering all channels. Set the maximum permitted sample gap
from the acquisition plan. The reader rejects missing fields, nonfinite
data, time reversal, excessive gaps and insufficient window coverage.

- Each channel reports the pretrigger mean, timestamp brackets for the
  first crossings of 90% and 10% of that mean relative to zero, the
  corresponding fall-time range, and the peak after crossing 10% through
  the analysis end. A missing crossing stays unknown. These descriptive
  levels have no reset significance. Timing brackets reflect sampling
  only. Apply instrument timing and voltage uncertainty separately.
- The residual range reports the minimum and maximum sampled voltages
  in the selected window. The absolute upper value adds the specified
  measurement error to the largest sampled magnitude. A rebound after
  the first drop must be reviewed even if the final reading is near zero.
- With documented comparison limits, add `--limits-v "$wlan_v" "$bt_v"`.
  The reader counts a joint sample only when both absolute voltages plus
  error are within their limits. It reports separate runs, the longest
  sampled span and the start of any final run. It never adds disjoint
  spans. A single sample has zero span. Without limits the joint result
  stays unset.
- For a synchronized `reset_v` channel with a documented low limit,
  also supply `--reset-limit-v "$reset_v"`. A separate result tracks
  samples where both supplies and reset are simultaneously below their
  respective limits including measurement error. A reset rebound splits
  this interval even when both supplies stay low. Compare the longest
  span with the final uninterrupted span through the last sample in the
  window. Neither span establishes a device reset or a minimum dwell.
- If the recorder has a known absolute timestamp error relative to
  the independent marker, pass `--time-error-s "$error_s"`. For error
  E the reader checks each gap plus 2E against the gap limit and
  requires the file to extend to at least the analysis end plus E.
  Sample membership uses nominal times. For both joint comparisons
  it subtracts 2E from the longest and final sample separations,
  flooring at zero. It adds E to the time of the first sample of the
  final run to give its latest possible timestamp. The bounds stay
  unset without a timing error. They describe the recorded samples
  only. Channel skew and unobserved transitions still need review.

Do not infer uninterrupted loss between samples, verified reset, absence
of backfeed or permission to attach. A decision requires the actual
module's voltage, dwell and sequencing specifications, measurement
coverage of that interval and independent evidence of the stall and exit.

## Independent progress and restart timing

23 December 2026. The [stall trace reader](../../tools/pro112_stall_trace.py)
has [synthetic tests](../../tools/test_pro112_stall_trace.py) only.
No external recording was available. This companion analysis covers
a longer interval than the pre-restart voltage summary above. Keep
the original synchronized recording and its calibration.

For a single recorded shutdown and restart, export the following CSV
header with integer nanoseconds, digital levels and signed microvolts.

```text
time_ns,progress,trigger,restart,wlan_uv,bt_uv,reset_uv
```

* Toggle `progress` once per independently observed progress event.
  Record at least two changes before the trigger and two after restart.
  Preserve the ordering on the recorder's time base. Use an independently
  observed trigger pulse, active high, followed by release. The restart
  marker rises at the start of restart and remains high in the export.
  The marker must be independent of the voltage thresholds under test.
* Use one worst-case absolute timing error per timestamp and one voltage
  error covering all three channels. Derive the sample gap budget from
  the capture plan. Each edge is bracketed by the preceding and current
  sample, expanded by timing error at both ends. The reader rejects
  ambiguous edge ordering, progress changes during shutdown, a repeated
  trigger, missing post-restart activity or an excessive sample gap.
* Provide documented comparison limits for both supplies and active-low
  reset. A sample counts only if all three absolute voltages plus error
  fit their limits. A rebound or uncertain sample discards the preceding
  span. The final run ends at the last sample before the restart marker.
  No final run gives a null result. A single low sample gives zero span.
  Values above the comparison limits do not prove operating voltage.

```sh
python3 -B tools/pro112_stall_trace.py "$trace" \
  --limits-uv "$wlan_limit" "$bt_limit" "$reset_limit" \
  --error-uv "$voltage_error" --time-error-ns "$time_error" \
  --max-gap-ns "$gap"
```

Compare the upper time bounds from the last progress edge to the
trigger, the first sample of the final joint run and resumed progress.
The lower bound on sample separation subtracts twice the timing error.
A recording can miss events between samples. Separately establish the
recorder's independence, signal meanings, actual stall mode, sustaining
feeds and restart sequence. No output grants permission to reset,
reuse memory or attach the card.

## Timing an SMC action

The optional extended [stall trace](../../tools/pro112_stall_trace.py)
uses three extra digital channels on the same recorder clock. Use
this format only for a decoded record with one duration, one job and
an observed decrement. This format describes evidence for review.
It provides no command sequence for the Mac.

```text
time_ns,progress,trigger,restart,wlan_uv,bt_uv,reset_uv,staged,selected,decrement
```

Use persistent recorder latches for completion of the duration
transaction, acceptance of the job and first verified decrement with
that job still selected. Preserve the underlying bus decode and raw
bytes to check those meanings and exclude retries, other writers and
refreshes. A host message alone cannot supply these edges. Keep the
latches set across restart. The trigger is an independently identified
controller action pulse. Do not derive it from a candidate countdown,
the card voltages, the last progress indication or a manual intervention.
Preserve an incomplete capture when the pulse is absent.

The reader requires distinct edge brackets and a final progress change
strictly after the decrement and before the action. For each candidate
origin it subtracts the latest origin time from the earliest action time
and the earliest origin from the latest action. With the optional
`--smc-window-ns EARLIEST LATEST`, compare each entire delay interval to
an independently specified window including clock tolerance and action
latency. Partial overlap is ambiguous. The six seconds used by Q35
supply no acceptance threshold here.

Separate final sample spans for WLAN, Bluetooth and reset show which
channels rebounded or stayed above their comparison limits. A null
span means no qualifying final sample. A single sample gives zero.
The original joint dwell check still applies to a power-loss claim.
Low reset voltage while the supplies remain above their limits cannot
establish valid supply voltage, a functioning reset driver or full-chip
reset. The [tests](../../tools/test_pro112_stall_trace.py) use synthetic
signals only.

### Cross-checking the recorder against the bus

26 December 2026. A latched event can have the right timing even when
the recorded bytes disagree. The [decode check](../../tools/pro112_smc_decode.py)
optionally compares a complete independent export with the three SMC
latches. It runs offline. It contains no device access or controller
backend. Add `--smc-decode "$bus_csv" --smc-setting "$expected_job" "$expected_count"`
to the extended trace command. The two expectations come from the
experiment plan. Never infer them from a convenient observed delay.

Use this header on the same clock as the electrical trace.

```text
start_ns,end_ns,operation,key,raw,status
```

Use integer timestamps, `read` or `write`, the exact key name, and
lowercase hex in transfer order. Include `begin` and `end` records
with `-` in both key and raw fields for decoder coverage. Only `ok`
denotes a successful decode and completed operation. Record failures
and gaps explicitly. Include every timer transaction from all writers
through resumed progress. Preserve raw bus data and acquisition loss
counters separately. The export alone cannot show that no row was omitted.

The supported trace has an idle observation, one duration and one job
transaction, a matching initial readback and a lower positive count.
Each observation requires matching job bytes around the count.
Completion brackets must match the recorder latches, including the
closing job read of the lower observation. Reordered, overlapping,
failed, repeated or additional transactions invalidate this comparison.
The decoder retains both byte orders if both fit the expected count.
Units, clock origin, expiry and causal attribution remain open even
when the readback matches. Inspect both action-delay intervals, the
actual trigger source, the separately observed stall and a responsive
control. A later [SMC cause](macbookpro11-2-bcm4360-reset-trial.md#shutdown-cause-on-the-warm-return)
may corroborate an event but cannot replace that evidence.

### Distinguishing a powered reset from supply loss

An alternate [pulse check](../../tools/pro112_reset_pulse.py) uses
`--reset-envelope-uv WLAN_MIN WLAN_MAX BT_MIN BT_MAX RESET_HIGH`
with the three independent slew bounds and `--required-dwell-ns`.
Use the documented minimum reset pulse width here. The third
`--limits-uv` value is the maximum reset-low magnitude. Supply
operating ranges must lie above their respective off limits. This
mode excludes joint power-off deadlines. Leave it disabled if the
installed module limits or driver supply behavior are unknown.

Both connector supplies must stay within their operating ranges
throughout the capture. For each adjacent pair the margins at both
samples must cover voltage error and the maximum excursion over half
the worst-case gap. Apply the same test to initial reset high through
the first trigger sample, the final uninterrupted low before restart
and the return to high before progress resumes. A rebound discards the
preceding low span. Subtract twice the timestamp error from its duration.
A pulse meeting these conditions is conditional evidence at the pin.
Separately establish the reset driver's power, reference clock,
the installed module's reset coverage and retirement of outstanding
transactions. This check cannot authorize a DMA grant or page reuse.
