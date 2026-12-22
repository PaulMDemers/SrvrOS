"""Summarize an external, synchronized Pro11,2 shutdown CSV. No hardware access.

Time zero is a recorded marker before the transitions. End the analysis
window before restart. All spans describe samples only, never reset proof.
"""
import argparse
import csv
import json
import math
from pathlib import Path

HEADER = ["time_s", "wake_v", "wlan_v", "bt_v"]


def require(ok, reason):
    if not ok:
        raise ValueError(reason)


class Channel:
    def __init__(self):
        self.base = 0.0
        self.pre_min, self.pre_max = math.inf, -math.inf
        self.low, self.high = math.inf, -math.inf
        self.at90 = self.at10 = self.peak_after10 = None

    def baseline(self, v, n):
        self.base += (v - self.base) / n
        self.pre_min = min(self.pre_min, v)
        self.pre_max = max(self.pre_max, v)

    def observe(self, previous, t, v, residual):
        # First downward crossings relative to the pre-event mean and 0 V.
        # Keep both adjacent timestamps, even for a single-sample drop.
        if self.at90 is None and v <= 0.9 * self.base:
            self.at90 = [previous, t]
        if self.at10 is None and v <= 0.1 * self.base:
            self.at10 = [previous, t]
        elif self.at10 is not None:
            self.peak_after10 = v if self.peak_after10 is None else max(self.peak_after10, v)
        if residual:
            self.low, self.high = min(self.low, v), max(self.high, v)

    def report(self, error):
        span = None
        if self.at10:
            span = [max(0, self.at10[0] - self.at90[1]), self.at10[1] - self.at90[0]]
        return dict(pre_mean_v=self.base, pre_range_v=[self.pre_min, self.pre_max],
                    first_90_s=self.at90, first_10_s=self.at10, fall_90_to_10_s=span,
                    peak_after_first_10_v=self.peak_after10,
                    residual_range_v=[self.low, self.high],
                    residual_abs_upper_v=max(abs(self.low), abs(self.high)) + error)


def analyze(stream, *, residual_start_s, end_s, max_gap_s, error_v, limits_v=None):
    require(all(map(math.isfinite, (residual_start_s, end_s, max_gap_s, error_v))) and
            0 <= residual_start_s < end_s and max_gap_s > 0 and error_v >= 0, "settings")
    if limits_v is not None:
        require(len(limits_v) == 2 and all(math.isfinite(x) and x > 0 for x in limits_v),
                "two positive comparison limits required")
    rows = csv.reader(stream, strict=True)
    names = next(rows, [])
    require(names in (HEADER, HEADER + ["reset_v"]), "unexpected CSV header")
    channels = {name: Channel() for name in names[1:]}
    previous = start = longest = first_residual = last = None
    pre = count = runs = residual = 0
    max_gap = 0.0
    for row in rows:
        require(len(row) == len(names), f"row {rows.line_num} width")
        t, *values = map(float, row)
        require(math.isfinite(t) and all(map(math.isfinite, values)), "nonfinite sample")
        if previous is not None:
            gap = t - previous
            require(gap > 0 and gap <= max_gap_s, f"gap or time reversal at row {rows.line_num}")
            max_gap = max(max_gap, gap)
        if t < 0:
            pre += 1
            for ch, v in zip(channels.values(), values):
                ch.baseline(v, pre)
        elif t <= end_s:
            if count == 0:
                require(pre >= 2 and all(c.pre_min > .9 * c.base and c.pre_min > error_v
                                         for c in channels.values()), "missing or unstable high baseline")
            count += 1
            last = t
            if t >= residual_start_s:
                residual += 1
                if first_residual is None:
                    first_residual = t
            for ch, v in zip(channels.values(), values):
                ch.observe(previous, t, v, t >= residual_start_s)
            if limits_v is not None:
                low = all(abs(v) + error_v <= limit for v, limit in zip(values[1:3], limits_v))
                if not low:
                    start = None
                else:
                    if start is None:
                        start = t
                        runs += 1
                    if longest is None or t - start > longest[1] - longest[0]:
                        longest = [start, t]
        previous = t
    require(residual >= 2 and previous >= end_s, "missing residual samples or truncated trace")
    joint = None
    if limits_v is not None:
        joint = dict(limits_v=limits_v, runs=runs, longest_interval_s=longest,
                     longest_span_s=longest[1] - longest[0] if longest else None,
                     final_run_start_s=start)
    return dict(pre_samples=pre, event_samples=count, max_gap_s=max_gap, error_v=error_v,
                residual_sample_window_s=[first_residual, last],
                channels={name: ch.report(error_v) for name, ch in channels.items()},
                both_rails_below_limits=joint, scope="sampled values only, no reset determination")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("trace", type=Path)
    for arg in ("residual-start-s", "end-s", "max-gap-s", "error-v"):
        parser.add_argument("--" + arg, type=float, required=True)
    parser.add_argument("--limits-v", type=float, nargs=2, metavar=("WLAN", "BT"))
    options = vars(parser.parse_args())
    with options.pop("trace").open(newline="") as stream:
        try:
            print(json.dumps(analyze(stream, **options), indent=2, allow_nan=False))
        except (ValueError, csv.Error) as error:
            parser.error(str(error))
