"""Offline analysis of synchronized external progress, trigger and card samples.

All times and voltages are integers. Neither digital edge timing nor sampled
voltage establishes a stalled bus, full reset, or continuous loss of power.
"""
import argparse
import csv
import json
from pathlib import Path
import re

from pro112_binding import require

HEADER = "time_ns progress trigger restart wlan_uv bt_uv reset_uv".split()


def analyze(stream, *, limits_uv, error_uv, time_error_ns, max_gap_ns,
            max_slew_uv_per_us=None, required_dwell_ns=None, recovery_limits_ns=None):
    require(len(limits_uv) == 3 and all(type(v) is int and v > 0 for v in limits_uv),
            "three positive comparison limits required")
    require(all(type(v) is int and v >= 0 for v in (error_uv, time_error_ns, max_gap_ns))
            and max_gap_ns > 2*time_error_ns, "measurement settings")
    slew = max_slew_uv_per_us
    if slew is not None or required_dwell_ns is not None:
        require(isinstance(slew, (list, tuple)) and len(slew) == 3 and
                all(type(rate) is int and rate > 0 for rate in slew) and
                type(required_dwell_ns) is int and required_dwell_ns > 0,
                "provide all three physical slew bounds and the required dwell together")
    if recovery_limits_ns is not None:
        require(slew and isinstance(recovery_limits_ns, (list, tuple)) and len(recovery_limits_ns) == 4 and
                all(type(t) is int and t > 0 for t in recovery_limits_ns),
                "deadline checks require slew, dwell, trigger, minimum pulse, low and resume limits")
        max_trigger, min_pulse, max_low, max_resume = recovery_limits_ns
    bounded_start = prior_volts = None
    rows = csv.reader(stream, strict=True)
    require(next(rows, None) == HEADER, "unexpected stall trace header")
    previous = last_progress = trigger = release = restart = resumed = None
    first_low = last_low = None
    before = after = runs = gap = 0
    for row in rows:
        require(len(row) == len(HEADER) and all(re.fullmatch(r"-?[0-9]+", v) for v in row),
                f"integer samples required at line {rows.line_num}")
        t, progress, active, starting, *volts = map(int, row)
        require(all(v in (0, 1) for v in (progress, active, starting)), "digital level")
        high = all(v-error_uv > limit for v, limit in zip(volts, limits_uv))
        low = all(abs(v)+error_uv <= limit for v, limit in zip(volts, limits_uv))
        if previous is None:
            require(not active and not starting and high, "missing high baseline")
            previous = t, progress
            prior_volts = volts
            continue
        prior, level = previous
        previous = t, progress
        interval = t-prior+2*time_error_ns
        gap = max(gap, interval)
        require(t > prior and gap <= max_gap_ns, "sample order or gap")
        if slew:
            require(all(1000*(abs(u-v)-2*error_uv) <= rate*interval
                        for u, v, rate in zip(prior_volts, volts, slew)),
                    "samples contradict the supplied slew bound")
        # An edge could occur anywhere between two observations. Expand
        # both ends by the timestamp error before testing event order.
        edge = [prior-time_error_ns, t+time_error_ns]
        if active and trigger is None:
            require(before >= 2 and last_progress[1] < edge[0], "missing or ambiguous last progress")
            trigger = edge
        if trigger and not active and release is None:
            require(trigger[1] < edge[0], "ambiguous trigger pulse")
            release = edge
        require(not (release and active), "trigger repeated")
        if starting and restart is None:
            require(release and release[1] < edge[0], "premature or ambiguous restart")
            restart = edge
        require(not restart or starting, "restart marker dropped")
        if not trigger:
            require(high, "pre-trigger voltage changed")
            if progress != level:
                last_progress = edge
                before += 1
        elif not restart:
            require(progress == level, "progress during shutdown")
            if low:
                if first_low is None:
                    first_low = t
                    runs += 1
                if slew and last_low is not None:
                    # At every point one endpoint is at most half the largest
                    # possible interval away. Bound the excursion from that
                    # endpoint using a separately established physical limit.
                    safe = all(2000*(limit-error_uv-max(abs(u), abs(v))) >= rate*interval
                               for u, v, rate, limit in zip(prior_volts, volts, slew, limits_uv))
                    if not safe:
                        bounded_start = None
                    elif bounded_start is None:
                        bounded_start = prior
                last_low = t
            else:
                # A rebound or uncertain voltage ends the prior run.
                first_low = last_low = bounded_start = None
        else:
            if progress != level:
                require(restart[1] < edge[0] and high, "ambiguous progress after restart")
                resumed = resumed or edge
                after += 1
            require(not resumed or high, "voltage changed after progress resumed")
        prior_volts = volts
    require(restart and after >= 2, "incomplete return")
    joint = None
    if first_low is not None:
        joint = dict(first_ns=first_low, last_ns=last_low,
                     separation_min_ns=max(0, last_low-first_low-2*time_error_ns),
                     from_last_progress_max_ns=first_low+time_error_ns-last_progress[0])
    conditional = None
    if slew:
        span = 0 if bounded_start is None else max(0, last_low-bounded_start-2*time_error_ns)
        conditional = dict(max_slew_uv_per_us=slew, required_dwell_ns=required_dwell_ns,
                           final_bounded_span_ns=span, meets_dwell_if_bounds_valid=span >= required_dwell_ns)
    # Do not credit an earlier plateau separated from restart by an
    # uncertain excursion. Exclude samples with ambiguous edge ordering.
    pulse = release[0] - trigger[1]
    deadlines = None
    if recovery_limits_ns is not None:
        require(trigger[1]-last_progress[0] <= max_trigger, "late trigger")
        require(pulse >= min_pulse, "trigger pulse too short")
        require(bounded_start is not None and bounded_start-time_error_ns > trigger[1],
                "low interval absent or overlaps trigger")
        require(bounded_start+time_error_ns-last_progress[0] <= max_low, "late joint low")
        require(conditional["meets_dwell_if_bounds_valid"], "low interval too short")
        require(resumed[1]-last_progress[0] <= max_resume, "late progress after restart")
        deadlines = dict(limits_ns=recovery_limits_ns, pulse_min_ns=pulse,
                         progress_to_bounded_low_max_ns=bounded_start+time_error_ns-last_progress[0],
                         conditional_only=True)
    return dict(last_progress_ns=last_progress, trigger_ns=trigger, release_ns=release,
                restart_ns=restart, resumed_ns=resumed, max_gap_upper_ns=gap,
                progress_to_trigger_max_ns=trigger[1]-last_progress[0],
                progress_to_resume_max_ns=resumed[1]-last_progress[0],
                limits_uv=limits_uv, error_uv=error_uv, time_error_ns=time_error_ns,
                joint_low_runs=runs, final_joint_samples=joint, conditional_dwell=conditional,
                recovery_timing=deadlines,
                continuous_off_proven=False,
                independent_stall_exit_proven=False, full_reset_proven=False)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("trace", type=Path)
    parser.add_argument("--limits-uv", type=int, nargs=3, required=True, metavar=("WLAN", "BT", "RESET"))
    for name in ("error-uv", "time-error-ns", "max-gap-ns"):
        parser.add_argument("--" + name, type=int, required=True)
    parser.add_argument("--max-slew-uv-per-us", type=int, nargs=3, metavar=("WLAN", "BT", "RESET"),
                        help="independently established absolute maximum rates, never estimated from this trace")
    parser.add_argument("--required-dwell-ns", type=int, help="independently established module requirement")
    parser.add_argument("--recovery-limits-ns", type=int, nargs=4,
                        metavar=("MAX_TRIGGER", "MIN_PULSE", "MAX_LOW", "MAX_RESUME"),
                        help="require bounded external actuation and restart from last progress")
    options = vars(parser.parse_args())
    with options.pop("trace").open(newline="") as stream:
        try:
            print(json.dumps(analyze(stream, **options), indent=2))
        except (ValueError, csv.Error) as error:
            parser.error(str(error))
