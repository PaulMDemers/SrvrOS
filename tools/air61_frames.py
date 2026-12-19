#!/usr/bin/env python3
"""Check the QMP drag sentinel or compare two timed native Home captures."""
import argparse
import json
import re
from pathlib import Path

from air61_submit import analyze


def rows(text, tag):
    return [dict((k, int(v)) for k, v in re.findall(r"(\w+)=(\d+)\b", line))
            for line in text.splitlines() if line.startswith(tag + ": ")]


def one(text, tag):
    found = rows(text, tag)
    if len(found) != 1:
        raise ValueError("expected one " + tag)
    return found[0]


def check_vm(text):
    """The VM injects a half-second pause early in one held drag."""
    trace = one(text, "desktop-drag-trace")
    drag = one(text, "desktop-drag-range")
    records = rows(text, "desktop-drag-stall")
    if not (trace["ranges"] == 1 and 0 < drag["first"] < drag["last"] <= trace["requests"]
            and 0 < trace["stalls"] < drag["moves"] <= drag["last"] - drag["first"] + 1
            and len(records) == min(64, trace["stalls"])
            and len(records) + trace["dropped"] == trace["stalls"]):
        raise ValueError("incomplete slow frame prefix")
    last_seq, last_end = drag["first"], drag["first_us"]
    gaps = []
    for row in records:
        times = [row[k + "_us"] for k in ("prev", "poll", "draw", "upload", "submit", "end")]
        gap = times[-1] - times[0]
        if not (last_seq < row["seq"] <= drag["last"] and last_end <= times[0]
                and times == sorted(times) and times[-1] <= drag["last_us"] and gap > 25000):
            raise ValueError("invalid slow frame timestamps")
        last_seq, last_end = row["seq"], times[-1]
        # Check the input gap, not an unrelated slow draw or the later save hold.
        if row["seq"] - drag["first"] <= 32 and times[1] - times[0] >= 300000:
            gaps.append(dict(seq=last_seq, pre_poll_us=times[1]-times[0], interval_us=gap))
    if not gaps:
        raise ValueError("early held-input pause was not captured")
    return dict(mode="injected VM input pause", retained=len(records),
                dropped=trace["dropped"], pauses=gaps)


def native(text):
    result = analyze(text)
    if ("air61-fixture:" in text or "laptop-capture: completed=yes" not in text.splitlines()
            or result["phase_version"] != 2 or one(text, "hsw-session")["late"]
            or one(text, "hsw-desktop")["clean"] != 1):
        raise ValueError("expected completed native capture with on-time latches")
    pad = one(text, "air61-input-end")
    service = [row for row in rows(text, "air61-services") if "completed" in row]
    if len(service) != 1:
        raise ValueError("expected one service completion")
    battery = service[0]
    if (pad["ready"] != 1 or pad["errors"] or pad["malformed"] or pad["overflows"]
            or battery["completed"] != 1 or battery["error"] or not battery["attempts"] or battery["rejected"]):
        raise ValueError("input or battery service failure")
    for key in ("backoffs", "batches", "deliveries"):
        if result[key] and result[key]["dropped"]:
            raise ValueError("truncated " + key)
    saves = [(int(a), int(b)) for a, b in re.findall(
        r"^workspace-cost: version=3 name=session-[ab].log start_us=(\d+) end_us=(\d+)", text, re.M)]
    if (not saves or len(saves) != one(text, "workspace-home")["periodic_attempts"]
            or any(a >= b for a, b in saves)):
        raise ValueError("missing or invalid periodic saves")
    runs = []
    for i, r in enumerate(rows(text, "desktop-drag-range"), 1):
        duration = r["last_us"] - r["first_us"]
        if not 18_000_000 <= duration <= 22_000_000:
            continue
        if any(a < r["last_us"] and b > r["first_us"] for a, b in saves):
            raise ValueError("periodic save during drag")
        slow = [x for x in result["stalls"] if x["drag"] == i]
        if not (len(slow) < r["moves"] <= r["last"] - r["first"] + 1 and r["moves"] >= 2):
            raise ValueError("invalid move count")
        peers = [x["backend"]["peer"] for x in slow if x["backend"]]
        runs.append(dict(duration_us=duration, intervals=r["moves"]-1, gaps=len(slow),
                         ready_us=sum(x["ready_us"] for x in slow),
                         pre_poll_over_10ms=sum(x["pre_poll_us"] > 10000 for x in slow),
                         acpi_longest=sum(1 for p in peers if p and p["name"] == "acpi-work")))
    if len(runs) != 2:
        raise ValueError("need exactly two timed drags")
    return dict(drags=runs, **{k: sum(r[k] for r in runs)
                               for k in ("intervals", "gaps", "ready_us", "pre_poll_over_10ms", "acpi_longest")})


def drag_costs(text):
    """Summarize whole ranges independently of the bounded stall detail."""
    trace = one(text, "desktop-drag-trace")
    ranges = rows(text, "desktop-drag-range")
    costs = rows(text, "air61-drag-cost")
    if not ranges or len(ranges) != len(costs) or len(costs) != trace["ranges"]:
        raise ValueError("incomplete drag summaries")
    previous = 0
    result = []
    for r, c in zip(ranges, costs):
        n = r["moves"] - 1
        duration = r["last_us"] - r["first_us"]
        paint = sum(c[k] for k in ("draw_us", "upload_us", "present_us"))
        if not (previous < r["first"] == c["first"] <= r["last"] <= trace["requests"]
                and 0 <= n <= r["last"] - r["first"] and c["samples"] == n
                and c["slow"] <= n and c["peak_us"] <= duration <= n*c["peak_us"]
                and bool(c["slow"]) == (c["peak_us"] > 25000)
                and paint <= duration and bool(duration) == bool(n)
                and c["changed"] in (0, 1)):
            raise ValueError("inconsistent drag summary")
        previous = r["last"]
        result.append(dict(**c, intervals=n, duration_us=duration,
                           movement_hz=round(n*1000000/duration, 2) if n else None,
                           before_draw_us=duration-paint))
    if sum(c["slow"] for c in costs) != trace["stalls"]:
        raise ValueError("wrong total slow interval count")
    return result


def gateway_drags(text):
    """Only compare sustained connected movements entirely inside or outside the echo run."""
    if rows(text, "air61-gateway") != [{"started": 1}, {"exited": 1, "status": 0}]:
        raise ValueError("gateway child did not complete")
    run = one(text, "air-gateway")
    period = one(text, "air-gateway-period")
    start, end = period["first_us"], period["last_us"]
    if not (run["replies"] == 1040 <= run["attempts"] <= 1060
            and 50000*(run["attempts"]-1) <= end-start <= run["span_us"] <= 80000000
            and 50000 <= period["peak_gap_us"] <= end-start):
        raise ValueError("invalid gateway timing or replies")
    groups = dict(before=[], during=[], after=[])
    for r, c in zip(rows(text, "desktop-drag-range"), drag_costs(text)):
        if c["duration_us"] < 5000000 or c["intervals"] < 30:
            continue
        if c["changed"] or c["wifi"] != 11:
            raise ValueError("unstable connection during drag")
        if r["last_us"] < start:
            groups["before"].append(c)
        elif r["first_us"] > start+run["span_us"]:
            groups["after"].append(c)
        elif start <= r["first_us"] <= r["last_us"] <= end:
            groups["during"].append(c)
        else:
            raise ValueError("drag crosses traffic boundary")
    if not groups["before"] or len(groups["during"]) < 2 or not groups["after"]:
        raise ValueError("missing sustained comparison")
    return dict(run=run, period=period, **groups)


def compare(before, after):
    a, b = native(before), native(after)
    # Gate on the rate, since faster drags produce more completed moves.
    return dict(before=a, after=b, gap_rate_increased=b["gaps"]*a["intervals"] > a["gaps"]*b["intervals"])


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("baseline", type=Path)
    parser.add_argument("candidate", type=Path, nargs="?")
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--gateway", action="store_true", help="verify connected drags around gateway traffic")
    mode.add_argument("--drag-costs", action="store_true", help="report one session by drag, including cached Wi-Fi flags")
    args = parser.parse_args()
    try:
        if args.gateway:
            if args.candidate is not None:
                parser.error("use --gateway EXIT_LOG")
            print(json.dumps(gateway_drags(args.baseline.read_text()), indent=2))
            raise SystemExit(0)
        if args.drag_costs and args.candidate is None:
            print(json.dumps(drag_costs(args.baseline.read_text()), indent=2))
            raise SystemExit(0)
        if args.drag_costs or args.candidate is None:
            parser.error("use --drag-costs EXIT_LOG or BASELINE CANDIDATE")
        report = compare(args.baseline.read_text(), args.candidate.read_text())
    except (KeyError, ValueError, OSError) as exc:
        parser.error(str(exc))
    print(json.dumps(report, indent=2))
    raise SystemExit(int(report["gap_rate_increased"]))
