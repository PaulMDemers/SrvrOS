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
            if seq in phases:
                start, prepare, pre, flip, post, tail = phases[seq][:6]
                total = prepare + pre + flip + post + tail
                require(begin <= start and start + total <= finish, "backend outside trace")
                # Checkpoints are wall intervals inside the scheduler trace.
                # Charge only the overlap forced by their shared time bounds.
                result["backend"] = dict(peer=peers.get(seq), prepare_us=prepare, pre_us=pre, flip_us=flip,
                                         post_us=post, tail_us=tail, outside_us=elapsed-total,
                                         min_checkpoint_wait_us=max(0, wait-(elapsed-pre-post)))
            stalls.append(result)
        require(len(stalls) == app["stalls"], "missing submission records")
        return dict(requests=count, ranges=len(ranges), phase_version=version,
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
