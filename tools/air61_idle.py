"""Summarize adjacent Air6,1 checkpoints. Package power excludes the rest of the laptop."""
import json
import re
import sys
from pathlib import Path


def residency(before, after):
    """Use outer TSC brackets, checking core and package totals separately."""
    if before.get("valid") != 1023 or after.get("valid") != 1023:
        return None
    if not 0 < before["t0"] <= before["t1"] < after["t0"] <= after["t1"]:
        return None
    span = after["t1"] - before["t0"]
    result = {}
    for group in (("c3", "c6", "c7"), ("pc2", "pc3", "pc6", "pc7", "pc8", "pc9", "pc10")):
        deltas = [after[k] - before[k] for k in group]
        if min(deltas) < 0 or sum(deltas) > span:
            return None
        for key, value in zip(group, deltas):
            result[key] = round(value * 100 / span, 3)
    return result


def wake_gaps(text):
    """Verify Home release pairs and final handback for both trials and normal sessions."""
    def fields(name):
        rows = [line for line in text.splitlines() if line.startswith(name + ": ")]
        if len(rows) != 1:
            raise ValueError("Missing or duplicate " + name)
        values = {}
        for item in rows[0].split()[1:]:
            key, value = item.split("=")
            if key in values:
                raise ValueError("Duplicate " + key)
            values[key] = value
        return values

    idle = fields("hsw-home-idle")
    session = fields("hsw-session")
    power = fields("hsw-power")
    bind = fields("hsw-bind")
    desktop = fields("hsw-desktop")
    try:
        stats = {key: int(value) for key, value in idle.items()}
        n = stats["gaps"]
        frames = int(desktop["frames"])
        if any(line.startswith("hsw-home-adaptive:") for line in text.splitlines()):
            policy = fields("hsw-home-adaptive")
            stats.update({key: int(policy[key]) for key in ("held_frames", "last_drop_us", "last_latch")})
            if ("hsw-adaptive:" in text or stats["held_frames"] < 0
                    or n + stats["held_frames"] > frames - 1
                    or not n + 1 <= stats["last_latch"] <= frames
                    or not 0 < stats["last_drop_us"] <= int(session["client_us"])):
                raise ValueError("Inconsistent adaptive Home counters")
        elif n > 256:
            raise ValueError("Trial exceeded release limit")
        ok = (1 <= n <= frames-1 and stats["pending"] == stats["failed"] == 0
              and 0 < stats["longest_us"] <= stats["total_us"] <= int(session["client_us"])
              and stats["max_resume_us"] >= 0
              and all(n <= stats[k] <= 4096*n for k in ("on_polls", "off_polls"))
              and int(session["latches"]) == frames+1 and int(session["checkpoints"]) == frames*2
              and desktop["exited"] == desktop["clean"] == desktop["guards"] == "1"
              and bind["bound"] == bind["restored"] == "2112" and bind["checked"] == "1"
              and bind["invalidations"] == "2" and power["ggtt_writes"] == "4224"
              and int(bind["display_writes"]) == int(power["display_writes"]) == frames+1
              and power["v"] == "7" and power["stage"] == "observed"
              and power["maps"] == power["retired"] == "16" and int(power["writes"]) == 2*n+2
              and power["acked"] == power["stable"] == power["released"] == power["restored"] == "1"
              and power["uncertain"] == power["ownership"] == power["req"] == power["ack"] == "0")
    except KeyError as exc:
        raise ValueError("Incomplete Home wake records") from exc
    if not ok:
        raise ValueError("Inconsistent Home wake records")
    return stats


def rc6_delta(text):
    """Raw modulo counter change only. No conversion to a residency percentage."""
    hits = re.findall(r"^air61-rc6: samples=2 start=(\d+) end=(\d+) client_us=(\d+)$", text, re.M)
    if len(hits) != 1:
        return None
    start, end, duration = map(int, hits[0])
    # Only report a modulo delta when a second wrap is impossible.
    # Keep the historical trial limit. One hour is below the nominal
    # 5,497 s wrap period and does not constrain the session itself.
    limit = 3_600_000_000 if "hsw-home-adaptive:" in text else 600_000_000
    if max(start, end) >= 0xffffffff or not 0 < duration <= limit:
        return None
    return (end - start) & 0xffffffff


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
        active = None
        if 0 < dt <= 60_000_000 and row.get("mhz", 0) > 0 and row["mhz"] == older.get("mhz"):
            ratio = (row["mperf"] - older["mperf"]) / (dt * row["mhz"])
            if 0 <= ratio <= 1:
                active = round(100 * ratio, 3)
        # An instantaneous pack reading, independent of the package energy integral.
        pack = None
        if source == "battery" and row.get("uv", 0) > 0 and row["ua"] < 0:
            pack = round(-row["ua"] * row["uv"] / 1e12, 3)
        yield dict(active_pct=active, residency_pct=residency(older, row), battery_sample_w=pack,
                   start_us=older["us"], end_us=row["us"], source=source,
                   idle_pct=round(100 * idle / ticks, 2), switches_per_s=round(switches * 1e6 / elapsed, 2),
                   package_w=watts, package_c=row["package_mc"] / 1000, fan_rpm=row["fan_millirpm"] / 1000)


def adaptive_comparison(text):
    """Compare fixed quiet windows and require evidence of actual release."""
    matches = re.findall(r"^hsw-adaptive: begin_us=(\d+) control_us=210000000 end_us=540000000 held_frames=(\d+)$",
                         text, re.M)
    if len(matches) != 1:
        raise ValueError("Missing or repeated adaptive trial summary")
    begin, held = map(int, matches[0])
    pairs = [(int(t), int(g)) for t,g in re.findall(r"^air61-gap: us=(\d+) released_us=(\d+)$", text, re.M)]
    stamps = [int(t) for t in re.findall(r"^air61-idle: us=(\d+) ", text, re.M)]
    if not stamps or stamps != [t for t,g in pairs] or len(set(stamps)) != len(stamps):
        raise ValueError("Unmatched wake and power checkpoints")
    coverage = dict(pairs)
    groups = {"held": [], "adaptive": []}
    for row in intervals(text):
        a,b = row["start_us"],row["end_us"]
        released = coverage[b] - coverage[a]
        if not 0 <= released <= b-a or (b <= begin+210_000_000 and coverage[b]):
            raise ValueError("Impossible release interval")
        # Keep both sources on battery. Exclude user actions, stale data and
        # long logger deferrals. Pack values are samples, not energy integrals.
        if (row["source"] != "battery" or row["battery_sample_w"] is None
                or row["package_w"] is None or not 8_000_000 <= b-a <= 12_000_000):
            continue
        if begin+60_000_000 <= a and b <= begin+200_000_000 and not released:
            group = "held"
        elif begin+260_000_000 <= a and b <= begin+430_000_000 and released >= .95*(b-a):
            group = "adaptive"
        else:
            continue
        groups[group].append(dict(row, released_us=released))

    result = dict(begin_us=begin, held_frames=held, windows=groups, comparison=None)
    if all(len(rows) >= 8 for rows in groups.values()):
        result["comparison"] = {
            key: {name: round(sum(r[name] for r in rows)/len(rows), 3)
                  for name in ("battery_sample_w", "package_w")}
            for key,rows in groups.items()
        }
    return result


if __name__ == "__main__":
    print(json.dumps(list(intervals(Path(sys.argv[1]).read_text())), indent=2))
