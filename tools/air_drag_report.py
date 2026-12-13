"""Correlate an Air Home exit.log with hardware presentation exceptions."""
import argparse
import json
from pathlib import Path
import re


def longest_drag_run(ranges, gaps):
    """Bound a run by request number, without estimating missing timestamps."""
    best = None
    breaks = sorted(g["seq"] for g in gaps if g["delta"] != 1 or not g["latch_us"])
    unchanged = {g["seq"] for g in gaps if not g["latch_us"]}
    for r in ranges:
        first, last = r["first"], r["last"]
        if r["moves"] != last - first + 1:
            # There is no per-request map locating the non-motion frames.
            return None
        start = first
        for stop in [seq for seq in breaks if first <= seq <= last] + [last + 1]:
            intervals = stop - 1 - start
            if intervals > 0 and (best is None or intervals > best["intervals"]):
                best = dict(first=start, last=stop - 1, intervals=intervals)
            # A late latch starts the next run. An unchanged request cannot.
            start = stop + 1 if stop in unchanged else stop
    return best


def analyze(text):
    # An exit snapshot can contain earlier sessions from the same boot.
    _, start, text = text.rpartition("desktop-home: starting deskd;")
    if not start or "desktop-home: returned complete=yes" not in text:
        raise ValueError("incomplete Home session")

    def rows(tag):
        return [dict((k, int(v)) for k, v in re.findall(r"(\w+)=(\d+)\b", line))
                for line in text.splitlines() if line.startswith(tag + ": ")]

    def one(tag):
        matches = rows(tag)
        if len(matches) != 1:
            raise ValueError(f"expected one {tag} record, found {len(matches)}")
        return matches[0]

    app, driver = one("desktop-drag-trace"), one("intel-desktop-trace")
    motion, drag = one("desktop-motion"), one("desktop-drag")
    result, pace = one("intel-desktop"), one("intel-desktop-pace")
    ranges, stalls = rows("desktop-drag-range"), rows("desktop-drag-stall")
    gaps = rows("intel-desktop-gap")
    by_seq = {g["seq"]: g for g in gaps}
    requests = app["requests"]
    exits = re.findall(r"^deskd: exited frames=(\d+)", text, re.M)
    reasons = []
    if (app["dropped"] or driver["dropped"] or requests != driver["requests"]
            or len(ranges) != app["ranges"] or len(stalls) != app["stalls"]
            or len(gaps) != driver["exceptions"] or len(by_seq) != len(gaps)
            or exits != [str(requests)]
            or sum(r["moves"] for r in ranges) != motion["drag_frames"]
            or sum(not g["latch_us"] for g in gaps) != driver["noops"]):
        reasons.append("incomplete or unmatched trace")
    if (not driver["session"] or driver["session"] != result["sessions"] or result["step"] != 9
            or result["bound"] or result["active"] or result["fault"] or not result["released"]
            or result["front"] != 2 or result["retired"] != result["frames"] + result["sessions"]
            or pace["fallback"] or pace["polling"] or pace["acks"] != result["retired"]):
        reasons.append("native handback or completion checks failed")
    # Trace completeness and handback are prerequisites. A pause can
    # disqualify a whole drag while leaving a valid shorter hardware run.
    matched = not reasons
    previous = 0
    for r in ranges:
        if not (previous < r["first"] <= r["last"] <= requests
                and 0 < r["moves"] <= r["last"] - r["first"] + 1):
            raise ValueError("invalid drag range")
        previous = r["last"]
        elapsed = r["last_us"] - r["first_us"]
        r["fps"] = round((r["moves"] - 1) * 1e6 / elapsed, 3) if elapsed > 0 else None
    if not any(r["moves"] >= 601 and r["fps"] and 59.9 <= r["fps"] <= 60.1 for r in ranges):
        reasons.append("no sustained 600-interval panel-rate drag")
    if any(r["moves"] != r["last"] - r["first"] + 1 for r in ranges):
        reasons.append("intervening non-movement frames")
    if drag["over_25ms"] or stalls:
        reasons.append("late drag completion")
    if any(not 1 <= seq <= requests for seq in by_seq):
        raise ValueError("invalid request index")
    # The gap before a press can span idle refreshes. Keep it visible and
    # check the first submission, but time movement from first to last latch.
    entries = [g for g in gaps if any(r["first"] == g["seq"] for r in ranges)]
    if any(not (0 < g["start_us"] <= g["arm_us"] <= g["latch_us"]
                and g["latch_us"] - g["start_us"] <= 25000) for g in entries):
        reasons.append("late or unchanged first drag submission")
    during = [g for g in gaps if any(r["first"] < g["seq"] <= r["last"] for r in ranges)]
    missed = [g for g in during if g["delta"] != 1 or not g["latch_us"]]
    if missed:
        reasons.append("non-unit refresh or unchanged request during drag")
    for s in stalls:
        g = by_seq.get(s["seq"])
        points = [s[k+"_us"] for k in ("prev", "poll", "draw", "upload", "submit")]
        names = ["before_poll", "input", "compose", "upload"]
        if g and g["latch_us"]:
            points.extend(g[k+"_us"] for k in ("start", "arm", "latch"))
            names.extend(["enter", "prepare", "latch_wait", "return"])
        else:
            names.append("present")
        points.append(s["end_us"])
        s["durations_us"] = dict(zip(names, (b-a for a, b in zip(points, points[1:]))))
        if any(b < a for a, b in zip(points, points[1:])):
            reasons.append("timestamp regression")
    return dict(session=driver["session"], requests=requests, drag_frames=motion["drag_frames"],
                drag_ranges=ranges, drag_stalls=stalls, drag_exceptions=missed,
                longest_one_refresh_drag=longest_drag_run(ranges, gaps) if matched else None,
                first_move_exceptions=entries,
                single_refresh_delays=[g for g in during if g["delta"] == 1 and g["latch_us"]],
                outside_drag_exceptions=len(gaps)-len(during)-len(entries), reasons=reasons,
                drag_lock=not reasons)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("logs", type=Path, nargs="+")
    failed = False
    for path in parser.parse_args().logs:
        try:
            report = analyze(path.read_text())
            print(json.dumps(dict(log=str(path), **report), indent=2))
            failed |= not report["drag_lock"]
        except (ValueError, KeyError, OSError) as error:
            print(f"{path}: {error}")
            failed = True
    raise SystemExit(int(failed))
