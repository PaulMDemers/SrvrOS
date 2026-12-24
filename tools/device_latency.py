#!/usr/bin/env python3
"""Replay one fixed-profile SrvrOS device-latency trace from a saved log."""
import argparse
from collections import defaultdict, deque
import json
from pathlib import Path
import re

from pro112_pointer import stats, xy


def events(text):
    lines = [line for line in text.splitlines() if line.startswith(('device-latency:', 'dl1 '))]
    header = lines and re.fullmatch(r'device-latency: v=1 rows=([0-9]+) overflow=0', lines[0])
    if (not header or lines[-1] != 'device-latency: end'
            or not 0 < len(lines)-2 == int(header[1])):
        raise ValueError('missing, clipped or incomplete device-latency trace')
    for line in lines[1:-1]:
        if not re.fullmatch(r'dl1( [0-9]{1,20}){6}', line):
            raise ValueError('invalid device-latency row')
        row = tuple(map(int, line.split()[1:]))
        if max(row) >= 1 << 64:
            raise ValueError('field outside uint64 range')
        yield row


def analyze(text):
    metrics = defaultdict(list)
    queue = deque()
    scans = []
    last = accepted = reports = observed = frames = updates = stationary = 0
    sequence = None
    for kind, now, a, b, c, flags in events(text):
        if not now or now < last:
            raise ValueError('invalid event clock')
        last = now
        if kind == 1:
            if flags or not 0 < b <= now or a > b or not c:
                raise ValueError('invalid motion')
            reports += 1
            if a:
                observed += 1
                metrics['seen_to_dispatch_us'].append(b-a)
            metrics['dispatch_to_enqueue_us'].append(now-b)
            queue.append((now, a, *xy(c)))
        elif kind == 2:
            if not 0 < a <= len(queue) or b or flags > 3 or (flags & 2 and not c):
                raise ValueError('invalid scan')
            parts = [queue.popleft() for _ in range(a)]
            if xy(c) != (sum(p[2] for p in parts), sum(p[3] for p in parts)):
                raise ValueError('motion conservation failed')
            metrics['reports_per_scan'].append(a)
            metrics['oldest_to_scan_us'].append(now-parts[0][0])
            metrics['latest_to_scan_us'].append(now-parts[-1][0])
            scans.append((now, parts, flags))
        elif kind == 3:
            if (flags or not 0 < a <= b <= now or a < accepted
                    or (sequence is not None and c != sequence+1)):
                raise ValueError('invalid or missing frame')
            if accepted:
                metrics['frame_gap_us'].append(now-accepted)
            metrics['entry_to_arm_us'].append(b-a)
            metrics['arm_to_accept_us'].append(now-b)
            frames += 1
            sequence, accepted = c, now
            for scan, parts, state in scans:
                if scan > a:
                    raise ValueError('scan after frame entry')
                metrics['scan_to_entry_us'].append(a-scan)
                age = now-parts[0][0]
                metrics['oldest_to_accept_us'].append(age)
                metrics['held_to_accept_us' if state & 1 else 'unheld_to_accept_us'].append(age)
                seen = [p[1] for p in parts if p[1]]
                metrics['seen_to_accept_us'].extend(now-t for t in seen)
                if state & 2:
                    updates += 1
                    if seen:
                        metrics['first_seen_in_update_us'].append(now-min(seen))
                        latest = now-max(seen)
                        metrics['last_seen_in_update_us'].append(latest)
                        group = 'held' if state & 1 else 'unheld'
                        metrics[group+'_last_seen_in_update_us'].append(latest)
                else:
                    stationary += 1
            scans.clear()
        else:
            raise ValueError('unknown event')
    if queue or scans or not reports or not frames:
        raise ValueError('unmatched or missing motion, scan or frame')
    return dict(reports=reports, observed=observed, frames=frames, moving_scans=updates,
                stationary_scans=stationary, metrics={k: stats(v) for k, v in metrics.items() if v})


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('log', type=Path)
    args = parser.parse_args()
    try:
        print(json.dumps(analyze(args.log.read_text(errors='replace')), indent=2))
    except (OSError, ValueError) as error:
        parser.error(str(error))
