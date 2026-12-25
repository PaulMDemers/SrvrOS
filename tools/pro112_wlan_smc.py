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


if __name__ == "__main__":
    directory, samples = (json.loads(Path(arg).read_text()) for arg in sys.argv[1:])
    print(json.dumps(dict(voltage_family=inventory(directory), timer=check_directory(directory),
                          **analyze(samples)), indent=2))
