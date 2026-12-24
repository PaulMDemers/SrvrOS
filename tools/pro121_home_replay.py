"""Compare fourth-tier heights with the archived Pro drag stream in RAM."""
import argparse
from collections import Counter
import json
from pathlib import Path
from statistics import median

from pro121_extreme import CAP, LINES, compare, simulate
from pro121_flip_evidence import archive
from pro121_launch import copy_budget
from pro121_turn import MOVE, PRESS
from pro121_wide import measure


REENTRY_US = 20


def budget(w, h, limit):
    return copy_budget(w, h, True, True, True, True) or (3000 if h <= limit and w*h <= 1850000 else 0)


def replay(root):
    _, _, logs, receipt = archive(root, 'fourth')
    text = logs['exit.log'].decode()
    scan = measure(text)
    if scan != receipt['scan']:
        raise ValueError('changed fourth-tier trace')
    positions = [list(map(int, row.split()[1:])) for row in text.splitlines() if row.startswith('pro121-turn: ')]
    gestures, tall, costs, rates = [], [], [], []
    for row, batch in zip(positions, scan['turn']['batches'], strict=True):
        _, t, _, _, _, flags, x, y, nx, ny, _, _, _, _ = row
        if flags & PRESS:
            gestures.append(((x, y), []))
        if not flags & MOVE:
            continue
        gestures[-1][1].append((t, nx, ny))
        rects = batch['rectangles']
        tall.extend(r for r in rects if r['reason'] == 'height')
        if len(rects) == 1 and rects[0]['rect'] == batch['window']:
            r = rects[0]
            costs.append(r['first_us']-t)
            rates.append(1000000*r['write_us']/(r['rect'][2]*r['rect'][3]))
    if len(tall) != 10 or sum(bool(r['hits']) for r in tall) != 6:
        raise ValueError('incomplete tall clips')
    cost, rate = round(median(costs)), round(median(rates))
    out = dict(compose_us=cost, us_per_mpix=rate, gestures=len(gestures), hardware=False)
    for limit in (1056, 1104, 1120):
        counts = Counter()
        peak = 0
        for r in tall:
            rect = r['rect']
            reserve = budget(*rect[2:], limit)
            if not reserve:
                continue
            peak = max(peak, r['write_us'])
            counts['included'] += 1
            for line in range(LINES):
                result = simulate(rect, r['write_us'], line*5440000, reserve, CAP-REENTRY_US)
                counts[result.action] += 1
                counts['unsafe_admissions'] += result.action == 'now' and (result.overrun or result.hit)
                counts['overrun_at_10pct_slowdown'] += result.action == 'now' and r['write_us']*11 > reserve*10
        queued = [compare(gestures, CAP-REENTRY_US, cost, rate, jitter=j, policy=lambda w,h:budget(w,h,limit))
                  for j in (0, 250)]
        out[limit] = dict(phase=counts, peak_us=peak, queued=queued)
    return out


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('archives', type=Path)
    print(json.dumps(replay(parser.parse_args().archives), indent=2))
