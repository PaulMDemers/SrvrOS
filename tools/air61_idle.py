"""Summarize adjacent Air6,1 checkpoints. Package power excludes the rest of the laptop."""
import json
import re
import sys
from pathlib import Path


def intervals(text):
    previous = None
    for line in text.splitlines():
        if not line.startswith("air61-idle: "):
            continue
        row = {key: int(value) for key, value in re.findall(r"(\w+)=(-?\d+)", line)}
        older, previous = previous, row
        if older is None:
            continue
        elapsed = row["us"] - older["us"]
        ticks = row["ticks"] - older["ticks"]
        idle = row["idle"] - older["idle"]
        switches = row["switches"] - older["switches"]
        if not (elapsed > 0 and ticks > 0 and 0 <= idle <= ticks and switches >= 0):
            raise ValueError("Out of order Air6,1 checkpoints")
        # Compare only fresh samples with the same power source at both ends.
        source = "unknown"
        if all(x["flags"] & 7 == 3 for x in (older, row)) and row["battery_us"] > older["battery_us"]:
            if (row["flags"] ^ older["flags"]) & 8:
                source = "transition"
            else:
                source = "AC" if row["flags"] & 8 else "battery"
        watts = None
        dt = row["energy_us"] - older["energy_us"]
        # The hardware counter is 32-bit. Bound gaps so multiple wraps are excluded.
        if older["shift"] == row["shift"] == 14 and 0 < dt <= 60_000_000:
            delta = (row["energy"] - older["energy"]) & 0xffffffff
            value = delta * 1_000_000 / (2**14 * dt)
            if 0 < value <= 100:
                watts = round(value, 3)
        yield dict(start_us=older["us"], end_us=row["us"], source=source,
                   idle_pct=round(100 * idle / ticks, 2), switches_per_s=round(switches * 1e6 / elapsed, 2),
                   package_w=watts, package_c=row["package_mc"] / 1000, fan_rpm=row["fan_millirpm"] / 1000)


if __name__ == "__main__":
    print(json.dumps(list(intervals(Path(sys.argv[1]).read_text())), indent=2))
