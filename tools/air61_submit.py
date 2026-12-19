"""Join slow Home drag submissions and Haswell phases by fenced request number."""
import argparse
import json
from pathlib import Path
import re


def analyze(text, *, allow_phase_prefix=False):
    def require(ok, why):
        if not ok:
            raise ValueError(why)

    def lines(tag):
        return [line for line in text.splitlines() if line.startswith(tag + ":")]

    def fields(line):
        return {k: int(v) for k, v in re.findall(r"(\w+)=(\d+)\b", line)}

    def one(tag):
        found = lines(tag)
        require(len(found) == 1, "expected one " + tag)
        return fields(found[0])

    def records(tag, size, limit, version=1):
        previous = 0
        for line in lines(tag):
            parts = line.split()
            require(len(parts) == size + 2 and parts[1] == f"v{version}" and
                    all(x.isdecimal() for x in parts[2:]), "malformed " + tag)
            seq, *values = map(int, parts[2:])
            require(previous < seq <= limit, "unordered " + tag)
            previous = seq
            yield seq, values

    try:
        app, driver = one("desktop-drag-trace"), one("hsw-phases")
        count = app["requests"]
        require(one("hsw-desktop")["frames"] == count and
                one("hsw-session")["latches"] == count + 1, "unmatched frame totals")
        dropped = driver["dropped"]
        require(driver["v"] in (1, 2) and not app["dropped"] and not driver["invalid"]
                and (not dropped or allow_phase_prefix), "incomplete or invalid trace")
        ranges = [fields(line) for line in lines("desktop-drag-range")]
        require(len(ranges) == app["ranges"], "missing drag ranges")
        last = 0
        for r in ranges:
            require(last < r["first"] <= r["last"] <= count and
                    0 < r["first_us"] <= r["last_us"], "invalid drag range")
            last = r["last"]

        version = driver["v"]
        phases = dict(records("hsw-phase", 7 if version == 1 else 10, count, version))
        names = {}
        for line in lines("worker"):
            name = re.search(r"\bid=(\d+) name=(\S+)", line)
            if name:
                names[int(name[1])] = name[2]
        require(len(phases) + dropped == driver["over_20ms"] <= count,
                "missing phase records")
        # The driver retains the first N slow calls. Only that prefix can
        # distinguish a short backend call from an unrecorded slow one.
        through = max(phases, default=0) if dropped else count
        require(dropped <= count - through, "impossible phase suffix")
        peers = {}
        for seq, values in phases.items():
            start, *spans = values[:6]
            require(start and sum(spans) > 20000, "invalid backend timing")
            if version == 2:
                identity, offset, duration = values[6:]
                require((not identity and not offset and not duration) or
                        (identity and duration and offset + duration <= sum(spans)),
                        "invalid peer timing")
                if identity:
                    peers[seq] = dict(identity=identity, name=names.get(identity),
                                      offset_us=offset, turn_us=duration)

        profile = bool(lines("air61-poll-profile"))
        if profile:
            require(one("air61-poll-profile")["threshold_us"] == 10000, "unknown poll threshold")
        polls = dict(records("air61-poll", 8, count))
        backoffs = []
        summary = None
        if lines("battery-backoffs") or lines("battery-backoff"):
            summary = one("battery-backoffs")
            retained = summary["retained"]
            total = one("battery-home-waits")["fallback"]
            require(retained + summary["dropped"] == total == summary["pending"] + summary["refused"]
                    and retained == min(total, 160), "invalid backoff totals")
            last = 0
            for i, (start, stop, pending) in records("battery-backoff", 4, retained):
                require(pending <= 1 and 0 < start <= stop and start >= last, "invalid backoff interval")
                backoffs.append((start, stop, "pending" if pending else "refused"))
                last = stop
            require(len(backoffs) == retained, "missing backoff records")
            for reason in ("pending", "refused"):
                require(sum(b[2] == reason for b in backoffs) <= summary[reason], "wrong backoff reason")

        def overlap(a, b):
            return {reason + "_us": sum(max(0, min(b, stop) - max(a, start))
                                       for start, stop, kind in backoffs if kind == reason)
                    for reason in ("pending", "refused")}

        def capture(tag, row_tag, names):
            if not lines(tag) and not lines(row_tag):
                return None
            header = one(tag)
            n = header["retained"]
            require(n <= 160 and (not header["dropped"] or n == 160), "invalid " + tag)
            rows = [dict(zip(names, values)) for _, values in records(row_tag, len(names)+1, n)]
            require(len(rows) == n, "missing " + row_tag)
            return dict(**header, rows=rows)

        batches = capture("battery-batches", "battery-batch",
                          ("queued", "start", "end", "reads", "events", "methods",
                           "read_us", "event_us", "method_us", "ticks"))
        deliveries = capture("air61-deliveries", "air61-delivery",
                             ("previous", "scan", "oldest", "newest", "first_report",
                              "last_report", "max_gap", "reports", "changed", "empty"))
        last = 0
        for b in batches["rows"] if batches else ():
            require(0 < b["queued"] <= b["start"] <= b["end"] and last <= b["start"]
                    and 1 <= b["reads"] <= 8 and b["events"] + b["methods"] <= b["reads"]
                    and b["read_us"] + b["event_us"] + b["method_us"] <= b["end"] - b["start"]
                    and (b["events"] or not b["event_us"]) and (b["methods"] or not b["method_us"]),
                    "invalid query batch")
            last = b["end"]
        last = 0
        for d in deliveries["rows"] if deliveries else ():
            require(0 < d["previous"] <= d["scan"] and last <= d["previous"]
                    and 0 < d["oldest"] <= d["newest"] <= d["scan"]
                    and (d["empty"] > 1 or d["scan"] - d["previous"] >= 24000)
                    and d["changed"] <= d["reports"]
                    and (0 < d["first_report"] <= d["last_report"] <= d["scan"] if d["reports"]
                         else not (d["first_report"] or d["last_report"] or d["max_gap"])),
                    "invalid trackpad delivery")
            last = d["scan"]

        def query_overlap(a, z):
            # Wall overlap only. A query can itself be descheduled.
            return {i: min(z, b["end"]) - max(a, b["start"])
                    for i, b in enumerate(batches["rows"], 1)
                    if min(z, b["end"]) > max(a, b["start"])}

        stalls = []
        for seq, row in records("air61-submit", 15, count):
            (prev, poll, draw, upload, submit, end, snap_from, snap_to,
             begin, finish, ready, blocked, switches, excluded) = row
            require(0 < prev <= poll <= draw <= upload <= submit <= begin <= finish <= end
                    and end - prev > 25000, "invalid submission timestamps")
            drag = next((i for i, r in enumerate(ranges, 1)
                         if r["first"] < seq <= r["last"] and
                         r["first_us"] <= prev < end <= r["last_us"]), None)
            require(drag, "stall outside drag")
            elapsed = finish - begin
            wait = ready + blocked
            require(wait <= elapsed, "invalid scheduler totals")
            result = dict(seq=seq, drag=drag, end_us=end, interval_us=end-prev,
                          before_submit_us=submit-prev, submit_us=end-submit,
                          outside_trace_us=end-submit-elapsed, ready_us=ready,
                          blocked_us=blocked, dispatches=switches, exclusions=excluded,
                          trace_less_wait_us=elapsed-wait, backend=None,
                          phase_covered=seq <= through)
            result["pre_poll_us"] = poll - prev
            if profile and poll - prev > 10000:
                require(seq in polls, "missing poll gap")
                loops, events, paints, gui, sleeps, gui_us, sleep_us = polls.pop(seq)
                require(paints <= loops and events <= loops*32 and gui_us + sleep_us <= poll-prev
                        and (gui or not gui_us) and (sleeps or not sleep_us), "invalid poll gap")
                result["poll_gap"] = dict(loops=loops, events=events, paints=paints,
                                          gui=gui, sleeps=sleeps, gui_us=gui_us, sleep_us=sleep_us)
            if summary is not None:
                result["pre_poll_backoff"] = overlap(prev, poll)
                result["submit_backoff"] = overlap(submit, end)
            if batches:
                result["pre_poll_queries"] = query_overlap(prev, poll)
                result["submit_queries"] = query_overlap(submit, end)
            if deliveries:
                result["delivery_ids"] = [i for i, d in enumerate(deliveries["rows"], 1)
                                          if poll <= d["scan"] <= draw]
            if seq in phases:
                start, prepare, pre, flip, post, tail = phases[seq][:6]
                total = prepare + pre + flip + post + tail
                require(begin <= start and start + total <= finish, "backend outside trace")
                # Checkpoints are wall intervals inside the scheduler trace.
                # Charge only the overlap forced by their shared time bounds.
                result["backend"] = dict(peer=peers.get(seq), prepare_us=prepare, pre_us=pre, flip_us=flip,
                                         post_us=post, tail_us=tail, outside_us=elapsed-total,
                                         min_checkpoint_wait_us=max(0, wait-(elapsed-pre-post)))
                if seq in peers:
                    turn = start + peers[seq]["offset_us"]
                    turn_end = turn + peers[seq]["turn_us"]
                    if summary is not None:
                        result["peer_backoff"] = overlap(turn, turn_end)
                    if batches:
                        result["peer_queries"] = query_overlap(turn, turn_end)
            stalls.append(result)
        require(not polls, "unmatched poll gap")
        require(len(stalls) == app["stalls"], "missing submission records")
        return dict(requests=count, ranges=len(ranges), phase_version=version, backoffs=summary, poll_profile=profile,
                    batches=batches, deliveries=deliveries,
                    slow_backend=driver["over_20ms"], retained_backend=len(phases),
                    phase_dropped=dropped, phase_through=through, stalls=stalls)
    except KeyError as exc:
        raise ValueError("missing field " + str(exc)) from exc


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("exit_log", type=Path)
    parser.add_argument("--allow-phase-prefix", action="store_true",
                        help="keep complete desktop records and mark missing backend coverage")
    args = parser.parse_args()
    print(json.dumps(analyze(args.exit_log.read_text(),
                             allow_phase_prefix=args.allow_phase_prefix), indent=2))
