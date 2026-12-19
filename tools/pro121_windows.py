"""Attach graphics and scheduler transitions to the selected Pro tick intervals."""
import argparse
import json
from pathlib import Path
import re

from pro121_exclusion import receipt
from pro121_tick_edges import correlate
from pro121_timer import native

EVENTS = ('io_yield', 'io_resume', 'switch', 'sleep', 'wake', 'halt', 'idle_return')
TOTALS = ('pieces', 'dropped', 'checkpoints', *EVENTS)
GRAPHICS = (None, 'framebuffer', 'surface_create', 'surface_blit', 'surface_copy')


def observe(text):
    report = correlate(text)
    mhz = report['tick']['tsc']['mhz']
    lines = [s for s in text.splitlines() if s.startswith(('pro121-window:', 'pro121-windows:', 'pro121-edge:'))]
    if len(lines) != 33 or not re.fullmatch(r'pro121-windows: v=1(?: [0-9]{1,20}){10}', lines[0]):
        raise ValueError('incomplete transition trace')
    totals = dict(zip(TOTALS, map(int, lines[0].split()[2:])))
    if not totals['pieces'] or not totals['switch']:
        raise ValueError('no graphics or scheduler coverage')
    report['totals'] = totals
    seen = {}
    lower = dict.fromkeys(TOTALS, 0)
    for n, edge in enumerate(report['shortest']+report['longest']):
        line, pair = lines[1+2*n:3+2*n]
        if not re.fullmatch(r'pro121-window:(?: [0-9]{1,20}){15}', line) or not pair.startswith('pro121-edge:'):
            raise ValueError('malformed transition row')
        i, kind, end, width, pieces, checks, switches, first, *events = map(int, line.split()[1:])
        entry, gap = map(int, pair.split()[3:5])
        start = entry-gap
        if (i != edge['index'] or kind >= len(GRAPHICS) or bool(kind) != bool(pieces)
                or (kind and not start < end-width < end < entry)
                or (not kind and (end or width))):
            raise ValueError('invalid graphics window')
        last = dict(zip(EVENTS, events))
        if (any(t and not start < t < entry for t in events) or bool(switches) != bool(last['switch'])
                or first > 1 or (first and (edge['interrupted'] != 'kernel' or
                                           not last['halt'] or last['halt'] != max(events)))):
            raise ValueError('invalid scheduler transition')
        if i in seen and seen[i] != line:
            raise ValueError('conflicting transition rows')
        if i not in seen:
            seen[i] = line
            lower['pieces'] += pieces
            lower['checkpoints'] += checks
            for key, t in last.items():
                lower[key] += switches if key == 'switch' else int(bool(t))
        edge['window'] = dict(graphics=GRAPHICS[kind], pieces=pieces, checkpoints=checks,
                              duration_us=width/mhz, end_to_tick_us=(entry-end)/mhz if end else None,
                              covers_nominal=end-width <= start+10000*mhz <= end,
                              switches=switches, first_dispatch_after_halt=bool(first),
                              last_before_tick_us={k: (entry-t)/mhz for k, t in last.items() if t})
    if any(lower[k] > totals[k] for k in TOTALS):
        raise ValueError('transition totals inconsistent')
    return report


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--release', required=True)
    parser.add_argument('session', type=Path)
    args = parser.parse_args()
    worker = native(args.session, args.release)
    result = observe(receipt(args.session, args.release))
    print(json.dumps(dict(session=args.session.name, release=args.release, **result), indent=2))
    if worker['unqualified']:
        raise SystemExit('review scanline exceptions')
