"""Correlate deskd releases and EHCI button reports in one Pro8,1 display trial."""
import argparse
import json
from pathlib import Path
import re


# deskd timestamps a batch before scanning up to 32 events, so a report
# can arrive on either side of the poll timestamp. This is a matching
# tolerance for stored logs, never a debounce interval.
POLL_WINDOW_US = 25_000


def analyze(text):
    def rows(tag):
        return [dict((key, int(value)) for key, value in re.findall(r"(\w+)=(\d+)\b", line))
                for line in text.splitlines() if line.startswith(tag + ": ")]

    ids = re.findall(r"^ehci-snb-disp: release=([0-9a-f]{16}) phase=(startup|final)\b", text, re.M)
    if len(ids) != 2 or ids != [(ids[0][0], "startup"), (ids[0][0], "final")]:
        raise ValueError("expected one complete display report")
    summary, = rows("pro81-buttons")
    edges = rows("pro81-button")
    if len(edges) + summary["omitted"] != summary["edges"]:
        raise ValueError("inconsistent button trace length")
    for i, edge in enumerate(edges):
        if edge["raw"] != 1 - i % 2 or (i and (
                edge["report"] <= edges[i-1]["report"] or edge["us"] < edges[i-1]["us"])):
            raise ValueError("invalid button sequence")

    # Old reports contain just the edges. Never infer continuous contact
    # between two single-contact samples or across omitted reports.
    gaps = rows("pro81-gap")
    pairs = list(zip(edges[1::2], edges[2::2]))
    if gaps and len(gaps) != len(pairs):
        raise ValueError("incomplete interval trace")
    intervals = {}
    for i, (up, down) in enumerate(pairs):
        interval = dict(next_down_us=down["us"] - up["us"], next_contacts=down["contacts"],
                        samples=down["report"] - up["report"] - 1)
        if gaps:
            gap = gaps[i]
            if (gap["up"] != up["report"] or gap["down"] != down["report"] or
                    gap["lifts"] + gap["multi"] > interval["samples"] or
                    gap["moves"] > interval["samples"] or gap["max_us"] > interval["next_down_us"]):
                raise ValueError("inconsistent release interval")
            interval["gap"] = gap
        intervals[up["report"]] = interval

    captures = rows("pro81-drag")
    releases = rows("pro81-release")
    if sum(c["releases"] for c in captures) != len(releases):
        raise ValueError("incomplete deskd release trace")
    # Only pair unique, one-to-one matches. A short double click can put
    # more than one transition near the same batch.
    primary_ups = [up for down, up in zip(edges[::2], edges[1::2])
                   if down["logical"] == 1 and up["logical"] == 0]
    matches = [[up for up in primary_ups if abs(up["us"] - r["poll_us"]) <= POLL_WINDOW_US]
               for r in releases]
    for release, near in zip(releases, matches):
        if not near:
            release["match"] = "unmatched"
        elif len(near) != 1 or sum(near[0] in group for group in matches) != 1:
            release["match"] = "ambiguous"
        else:
            up, = near
            release.update(match="unique", up=up, poll_minus_raw_us=release["poll_us"] - up["us"],
                           interval=intervals.get(up["report"]))
    start = 0
    for capture in captures:
        end = start + capture["releases"]
        capture["events"] = releases[start:end]
        start = end
    return dict(release=ids[0][0], buttons=summary, captures=captures, marks=rows("pro81-mark"),
                intervals=intervals if not captures else None)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("report", type=Path)
    args = parser.parse_args()
    try:
        print(json.dumps(analyze(args.report.read_text(errors="replace")), indent=2))
    except (KeyError, ValueError, OSError) as error:
        parser.error(f"cannot analyze report ({error})")
