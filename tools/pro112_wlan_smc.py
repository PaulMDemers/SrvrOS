"""Offline replay of the Pro11,2 applesmc directory and six sensor samples.
No sysfs access. A zero current/power pair is never a supply-loss witness.
"""
import hashlib
import json
from pathlib import Path
import re
import sys

from pro112_binding import require
from pro112_smc_timer import check_directory

DIRECTORY = "71e110f9386253617f80e9bef775cd50345f5feb3d848246beac6c48326056ef"
SENSORS = {"IAPC": "sp4b", "PAPC": "sp78", "VC0C": "sp2d", "VD0R": "sp5a",
           "VP0R": "sp4b", "VTPC": "sp69"}


def inventory(record):
    rows = record["keys"]
    require(record["passes"] == 2 and record["restored"] is True
            and len(rows) == record["count"] == 601, "incomplete key capture")
    require(hashlib.sha256(json.dumps(rows, separators=(",", ":")).encode()).hexdigest()
            == DIRECTORY, "unreviewed SMC directory")
    entries = {name: (fmt, length) for name, fmt, length in rows}
    require(len(entries) == len(rows) and all(entries[k] == (v, 2) for k, v in SENSORS.items()),
            "unexpected sensor descriptor")
    return {name: fmt for name, (fmt, _) in entries.items() if name.lower().startswith("v")}


def analyze(record):
    rows = record["samples"]
    require(record["restored"] is True and len(rows) == 12, "incomplete sensor capture")
    require(all(set(row) == set(SENSORS) for row in rows), "unexpected sensor set")
    ranges = {}
    for name, fmt in SENSORS.items():
        raw = [row[name] for row in rows]
        require(all(isinstance(x, str) and re.fullmatch("[0-9a-f]{4}", x) for x in raw),
                "unavailable or malformed " + name)
        values = [int(x, 16) for x in raw]
        # Scope limited to the nonnegative fixed-point readings seen here.
        require(max(values) < 0x8000, "negative or sentinel sample requires review")
        scale = 1 << int(fmt[-1], 16)
        ranges[name] = dict(minimum=min(values)/scale, maximum=max(values)/scale,
                            distinct=len(set(values)))
    return dict(samples=len(rows), ranges=ranges,
                zero_pairs=sum(row["IAPC"] == row["PAPC"] == "0000" for row in rows),
                evidence="No independently mapped WLAN voltage or shutdown history in these samples")


def timer_observations(record):
    """Summarize three separate raw reads without implying controller ownership."""
    require(isinstance(record, dict) and set(record) == {"samples", "selector_restored", "recovery_verified"}
            and record["selector_restored"] is True and record["recovery_verified"] is False,
            "missing selector restoration or unsupported recovery claim")
    rows = record["samples"]
    require(isinstance(rows, list) and len(rows) == 3, "need three timer observations")
    durations, values = [], []
    previous = None
    for row in rows:
        require(isinstance(row, dict) and set(row) == {"start_ns", "end_ns", "NATJ", "NATi"},
                "invalid timer fields")
        start, end = row["start_ns"], row["end_ns"]
        require(type(start) is int and type(end) is int and 0 < start < end and
                (previous is None or start-previous >= 1000000000), "timer capture order or cadence")
        previous = end
        durations.append(end-start)
        for key, width in (("NATJ", 2), ("NATi", 4)):
            require(isinstance(row[key], str) and len(row[key]) == width and
                    re.fullmatch("[0-9a-f]+", row[key]), "invalid raw "+key)
        values.append([row["NATJ"], row["NATi"]])
    return dict(raw_job_timer=values, windows_ns=durations,
                span_ns=previous-rows[0]["start_ns"],
                all_zero=all(pair == ["00", "0000"] for pair in values),
                selector_restored=True, recovery_verified=False)


if __name__ == "__main__":
    if len(sys.argv) not in (3, 4):
        sys.exit("usage: pro112_wlan_smc.py KEYS_JSON SAMPLES_JSON [TIMER_JSON]")
    directory, samples = (json.loads(Path(arg).read_text()) for arg in sys.argv[1:3])
    report = dict(voltage_family=inventory(directory), timer=check_directory(directory), **analyze(samples))
    if len(sys.argv) == 4:
        report["timer_observations"] = timer_observations(json.loads(Path(sys.argv[3]).read_text()))
    print(json.dumps(report, indent=2))
