"""Join slow Home drag submissions and Haswell phases by fenced request number."""
import json
from pathlib import Path
import re
import sys


def analyze(text):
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

    def records(tag, size, limit):
        previous = 0
        for line in lines(tag):
            parts = line.split()
            require(len(parts) == size + 2 and parts[1] == "v1" and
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
        require(driver["v"] == 1 and not (app["dropped"] or driver["dropped"] or
                driver["invalid"]), "incomplete or invalid trace")
        ranges = [fields(line) for line in lines("desktop-drag-range")]
        require(len(ranges) == app["ranges"], "missing drag ranges")
        last = 0
        for r in ranges:
            require(last < r["first"] <= r["last"] <= count and
                    0 < r["first_us"] <= r["last_us"], "invalid drag range")
            last = r["last"]

        phases = dict(records("hsw-phase", 7, count))
        require(len(phases) == driver["over_20ms"], "missing phase records")
        for start, *spans in phases.values():
            require(start and sum(spans) > 20000, "invalid backend timing")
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
                          trace_less_wait_us=elapsed-wait, backend=None)
            if seq in phases:
                start, prepare, pre, flip, post, tail = phases[seq]
                total = prepare + pre + flip + post + tail
                require(begin <= start and start + total <= finish, "backend outside trace")
                # Checkpoints are wall intervals inside the scheduler trace.
                # Charge only the overlap forced by their shared time bounds.
                result["backend"] = dict(prepare_us=prepare, pre_us=pre, flip_us=flip,
                                         post_us=post, tail_us=tail, outside_us=elapsed-total,
                                         min_checkpoint_wait_us=max(0, wait-(elapsed-pre-post)))
            stalls.append(result)
        require(len(stalls) == app["stalls"], "missing submission records")
        return dict(requests=count, ranges=len(ranges), slow_backend=len(phases),
                    stalls=stalls)
    except KeyError as exc:
        raise ValueError("missing field " + str(exc)) from exc


if __name__ == "__main__":
    print(json.dumps(analyze(Path(sys.argv[1]).read_text()), indent=2))
