"""Replay a private Pro11,2 pointer trace. Times in microseconds.

First observation of a pending event is a lower bound on ring residence.
The next accepted frame after dequeue is a presentation opportunity, not
proof of a pixel transition. Neither clock measures finger-to-USB delay.
"""
import argparse
from collections import defaultdict
import json
from pathlib import Path
import re


def xy(pair):
    def signed(n):
        return (n & 0x7fffffff) - (n & 0x80000000)
    return signed(pair >> 32), signed(pair)


def stats(values):
    v = sorted(values)
    return dict(count=len(v), median=v[(len(v)-1)//2], p95=v[(95*len(v)-1)//100], maximum=v[-1])


def take_batch(queue, newest):
    # Mouse input preserves button edges. Several queue entries can be
    # waiting at once, each with its own final constituent enqueue time.
    end = 0
    while end < len(queue) and queue[end][0] <= newest:
        end += 1
    parts = [value for _, value in queue[:end]]
    del queue[:end]
    return parts


def analyze(text):
    match = re.search(r'^pro112-pointer: v=1 rows=(\d+) full=([01])$', text, re.M)
    if not match:
        raise ValueError('missing pointer header')
    body, end, _ = text[match.end():].partition('pro112-pointer: end')
    rows = [line.split()[1:] for line in body.splitlines() if line.startswith('p112 ')]
    if not end or len(rows) != int(match[1]) or len(rows) > 6144:
        raise ValueError('incomplete pointer trace')
    series = defaultdict(list)
    reports = scans = frames = observed = coalesced = lifts = 0
    last = contacts = 0
    pending = []
    jumps = []
    batches = []
    motions = []
    last_frame = edges = mismatches = 0
    for row in rows:
        kind, t, a, b, c, flags = map(int, row)
        if t < last:
            raise ValueError('clock regression')
        last = t
        if kind == 1:
            reports += 1
            if a:
                if a > t:
                    raise ValueError('late observation')
                observed += 1
                series['head_to_dispatch_us'].append(t-a)
            count = flags & 255
            x, y = xy(b)
            dx, dy = xy(c)
            if dx or dy:
                if not contacts or not count:
                    edges += 1
                if last_frame:
                    series['previous_accept_to_motion_us'].append(t-last_frame)
                if flags & (1 << 16):
                    motions.append((t, (reports, dx, dy)))
            if contacts and not count:
                lifts += 1
            if count == contacts == 1:
                series['single_gap_us'].append(t-prev)
                series['single_step_px'].append(max(abs(dx), abs(dy)))
                jumps.append((max(abs(dx), abs(dy)), dict(report=reports, gap_us=t-prev,
                              raw=[x-px, y-py], motion=[dx, dy], seen_us=t-a if a else None)))
            contacts, prev, px, py = count, t, x, y
        elif kind == 2:
            if not 0 < a <= b <= t:
                raise ValueError('invalid queue timestamps')
            scans += 1
            coalesced += a != b
            series['oldest_to_scan_us'].append(t-a)
            series['latest_to_scan_us'].append(t-b)
            series['scan_step_px'].append(max(map(abs, xy(c))))
            parts = take_batch(motions, b)
            if xy(c) == (sum(v[1] for v in parts), sum(v[2] for v in parts)):
                batches.append(dict(scan=scans, motion=xy(c), held=bool(flags), parts=parts))
            else:
                mismatches += 1
            pending.append((a, t, bool(flags)))
        elif kind == 3:
            if not 0 < a <= b <= t or (frames and c != prior_frame+1):
                raise ValueError('invalid frame')
            prior_frame = c
            frames += 1
            series['entry_to_arm_us'].append(b-a)
            series['arm_to_accept_us'].append(t-b)
            last_frame = t
            for oldest, scan, held in pending:
                if scan > a:
                    raise ValueError('scan inside presentation')
                series['scan_to_entry_us'].append(a-scan)
                series['oldest_to_accept_us'].append(t-oldest)
                series['held_to_accept_us' if held else 'unheld_to_accept_us'].append(t-oldest)
            pending.clear()
        else:
            raise ValueError('unknown pointer record')
    batches.sort(key=lambda batch: -max(map(abs, batch['motion'])))
    large = [v for v in batches if max(map(abs, v['motion'])) > 60]
    return dict(edge_motion=edges, sum_mismatches=mismatches, largest_batches=batches[:5],
                over_60px=len(large), combined_over_60px=sum(len(v['parts']) > 1 for v in large),
                within_200us=sum(v <= 200 for v in series.get('previous_accept_to_motion_us', [])),
                at_least_45ms=sum(v >= 45000 for v in series.get('oldest_to_accept_us', [])),
                reports=reports, observed=observed, lifts=lifts, scans=scans,
                distinct_enqueue_times=coalesced, frames=frames, unmatched=len(pending),
                full=bool(int(match[2])), largest_steps=[v for _, v in
                sorted(jumps, key=lambda pair: -pair[0])[:5]],
                stats={k: stats(v) for k, v in series.items()})


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('log', type=Path)
    print(json.dumps(analyze(parser.parse_args().log.read_text(errors='replace')), indent=2))
