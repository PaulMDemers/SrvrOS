"""Measure existing I/O yields and price a graphics-only 250 us replay."""
import argparse
from collections import Counter
import json
from pathlib import Path
import re
from statistics import median

import hardware_boot
from pro121_callers import decode, image_sites, rows
from pro121_exclusion import receipt
from pro121_timer import native
from pro121_windows import GRAPHICS


def summary(samples):
    costs = sorted(s['us'] for s in samples)
    if not costs:
        return dict(count=0)
    return dict(count=len(costs), min_us=costs[0], median_us=median(costs),
                max_us=costs[-1], total_us=sum(costs))


def analyze(text, sites):
    report = decode(text, sites)
    totals = report['totals']
    tick = report['tick']
    mhz = tick['tsc']['mhz']
    headers = [s for s in text.splitlines() if s.startswith('pro121-cost:')]
    match = re.fullmatch(r'pro121-cost: v=1 valid=1 count=(\d+) budget_us=250', headers[0]) if len(headers)==1 else None
    changed = 'pro121-service:' in text
    if not match or not 0 < int(match[1]) <= (4096 if changed else 512) or int(match[1]) != totals['io_yield'] or totals['io_yield'] != totals['io_resume']:
        raise ValueError('incomplete yield capture')
    anchors = list(rows(text, 'pro121-ref:', 4))
    previous = anchors[0][3]
    samples = []
    for i, tag, kind, start, cycles, dispatches, switches, ticks in rows(text, 'pro121-yield:', 8):
        if (i != len(samples) or tag not in report['callers'] or kind >= len(GRAPHICS)
                or not previous < start < start+cycles < anchors[-1][1] or ticks > dispatches):
            raise ValueError('invalid yield interval')
        previous = start+cycles
        category = 'switched' if switches else 'dispatched' if dispatches else 'uninterrupted'
        samples.append(dict(tag=tag, caller=sites[tag]['function'], graphics=GRAPHICS[kind],
                            us=cycles/mhz, dispatches=dispatches, switches=switches,
                            ticks=ticks, category=category))
    if (Counter(s['tag'] for s in samples) != {k: v['count'] for k, v in report['callers'].items()}
            or sum(s['switches'] for s in samples) > totals['switch']
            or sum(s['ticks'] for s in samples) > tick['count']):
        raise ValueError('yield totals inconsistent')
    groups = {}
    for kind, pieces, points, existing, work, extra, peak, overlap, delay in rows(text, 'pro121-g250:', 9):
        if not 0 < kind < len(GRAPHICS) or GRAPHICS[kind] in groups:
            raise ValueError('invalid graphics class')
        name = GRAPHICS[kind]
        measured = [s for s in samples if s['graphics']==name]
        if (existing != len(measured) or existing > pieces or extra > points or overlap > pieces
                or bool(peak) != bool(pieces) or not delay <= peak <= work
                or (not overlap and delay) or (not pieces and (points or work))):
            raise ValueError('graphics coverage inconsistent')
        groups[name] = dict(pieces=pieces, points=points, existing=existing, work_us=work/mhz,
                            additional=extra, peak_us=peak/mhz, overlaps=overlap,
                            max_remaining_us=delay/mhz, observed=summary(measured))
    raw = next(s for s in report['simulation'] if s['budget_us']==250)
    cuts = sum(g['additional'] for g in groups.values())
    if (len(groups) != 4 or sum(g['pieces'] for g in groups.values()) != totals['pieces']
            or sum(g['points'] for g in groups.values()) != totals['checkpoints']
            or sum(g['overlaps'] for g in groups.values()) != raw['nominal_overlaps']
            or not 0 <= raw['extra_cuts']-cuts <= sum(g['existing'] for g in groups.values())):
        raise ValueError('graphics totals inconsistent')
    classes = {k: summary([s for s in samples if s['category']==k])
               for k in ('uninterrupted', 'dispatched', 'switched')}
    classes['graphics'] = summary([s for s in samples if s['graphics']])
    # Sensitivity only. Never substitute non-graphics samples for observed graphics.
    sensitivity = {k: dict(count=v['count'], median_total_us=cuts*v['median_us'],
                           max_total_us=cuts*v['max_us']) for k, v in classes.items() if v['count']}
    return dict(yields=samples, classes=classes, graphics=groups, additional=cuts,
                sensitivity=sensitivity, native_budget_changed=changed, live_scheduling_allowed=False,
                report=report)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--release', required=True)
    parser.add_argument('session', type=Path)
    args = parser.parse_args()
    if not re.fullmatch('[0-9a-f]{16}', args.release):
        parser.error('invalid release')
    worker = native(args.session, args.release)
    stage = hardware_boot.STAGE/args.release
    hardware_boot.verify(stage, args.release)
    result = analyze(receipt(args.session, args.release), image_sites(stage/'srvros.elf'))
    print(json.dumps(dict(session=args.session.name, release=args.release, **result), indent=2))
    if worker['unqualified']:
        raise SystemExit('review scanline exceptions')
