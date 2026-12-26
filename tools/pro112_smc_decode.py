"""Compare a saved bus decode with recorder latches. No hardware or command backend."""
import csv
import re

from pro112_binding import require


HEADER = "start_ns end_ns operation key raw status".split()


def correlate(stream, trace, setting):
    """Review a single complete episode, retaining ambiguity about the timer unit."""
    require("smc" in trace, "SMC latches required")
    require(isinstance(setting, (tuple, list)) and len(setting) == 2 and
            all(type(v) is int for v in setting) and setting[0] in (1, 2) and 1 < setting[1] <= 65535,
            "expected job and initial counter required")
    job, initial = setting
    expected = f"{job:02x}"
    error = trace["time_error_ns"]
    edges = trace["smc"]["edges_ns"]
    rows = csv.reader(stream, strict=True)
    require(next(rows, None) == HEADER, "wrong SMC decode header")
    previous = None

    def take(operation, key, value=None, marker=None):
        nonlocal previous
        row = next(rows, None)
        require(row and len(row) == 6 and row[2:4] == [operation, key] and row[5] == "ok" and
                all(re.fullmatch(r"-?[0-9]+", x) for x in row[:2]),
                f"missing or unexpected SMC transaction at line {rows.line_num}")
        start, end = map(int, row[:2])
        require(start <= end and (previous is None or start-error > previous+error),
                "ambiguous SMC transaction ordering")
        previous = end
        if marker:
            lo, hi = edges[marker]
            require(lo <= end-error and end+error <= hi, "decode disagrees with "+marker+" latch")
        raw = row[4]
        if key != "-":
            require(re.fullmatch(r"[0-9a-f]{4}" if key == "NATi" else r"[0-9a-f]{2}", raw),
                    "invalid SMC bytes")
        require(value is None or raw == value, "unexpected "+key+" value")
        return raw, start, end

    def bracket(selected, marker=None):
        take("read", "NATJ", selected)
        timer, begin, end = take("read", "NATi")
        take("read", "NATJ", selected, marker)
        return timer, [begin-error, end+error]

    # Only this narrowly defined capture profile is supported. Preserve
    # failures, gaps or other transactions for review instead of skipping.
    _, _, first = take("begin", "-", "-")
    require(first+error <= trace["capture_ns"][0], "late decoder start")
    require(bracket("00")[0] == "0000", "timer not idle")
    staged, _, _ = take("write", "NATi", marker="staged")
    take("write", "NATJ", expected, "selected")
    loaded, earlier = bracket(expected)
    require(loaded == staged, "initial counter readback mismatch")
    lower, later = bracket(expected, "decrement")
    _, last, _ = take("end", "-", "-")
    require(last-error >= trace["capture_ns"][1] and next(rows, None) is None,
            "short or trailing SMC decode")
    candidates = {}
    for order in ("big", "little"):
        start, finish = (int.from_bytes(bytes.fromhex(raw), order) for raw in (loaded, lower))
        if start == initial and 0 < finish < start:
            candidates[order] = dict(remaining=finish, decrease=start-finish)
    require(candidates, "no matching nonzero countdown")
    return dict(job=expected, loaded_raw=loaded, lower_raw=lower, interpretations=candidates,
                read_windows_ns=[earlier, later],
                read_separation_ns=[later[0]-earlier[1], later[1]-earlier[0]],
                arming_readback_matched=True, expiry_verified=False,
                exclusive_owner_proven=False, independent_card_reset_proven=False)
