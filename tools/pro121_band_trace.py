"""Validate consecutive Pro desktop waits and unchanged-image band recopy timings."""
import argparse
import json
from pathlib import Path
import re
from statistics import median

from pro121_bands import divide
from pro121_cycle import verify_exit
from pro121_dsl import verify
from pro121_exclusion import receipt
from pro121_scanline import batch, workloads
from pro121_upload import parse_pairs

FIELDS = 'n bytes start copy fence clock wait blocked ready max dispatch late copy_ready copy_dispatch'.split()
ROW = re.compile(r'pro121-band:(?: [0-9]{1,16}){14}')


def layout():
    slots = [('control', ())]*8
    for name, height in [('window_move', 96), ('full', 104)]:
        slots.extend((name, b.pieces) for b in divide(workloads()[name], height, 1, 0))
    return slots


def stats(data):
    return dict(min=min(data), median=median(data), max=max(data))


def measure(text):
    verify_exit(text)
    start = text.index('pro121-cycle: Help rendered')
    end = text.index('pro121-cycle: requesting normal exit')
    lines = [s for s in text[start:end].splitlines() if s.startswith('pro121-band:')]
    slots = layout()
    if len(lines) != 2*len(slots) or text.count('pro121-band:') != len(lines):
        raise ValueError('missing, extra or misplaced band samples')
    samples = []
    earliest = 1
    for i, line in enumerate(lines):
        if not ROW.fullmatch(line):
            raise ValueError('malformed band sample')
        r = dict(zip(FIELDS, map(int, line.split()[1:])))
        run, slot = divmod(i, len(slots))
        name, rects = slots[slot]
        size = batch(rects).payload if rects else 0
        if (r['n'] != i or r['bytes'] != size or r['start'] < earliest+r['wait'] or
                r['blocked']+r['ready'] > r['wait'] or r['max'] > r['ready'] or
                (r['ready'] and not r['dispatch']) or (r['copy_ready'] and not r['copy_dispatch'])):
            raise ValueError(f'inconsistent band sample {i}')
        r.update(run=run, workload=name, rects=rects, ordered=r['copy']+r['fence'])
        if slot:
            r['interval'] = r['start']-samples[-1]['start']
        earliest = r['start']+r['ordered']+r['clock']
        if slot == len(slots)-1:
            earliest += 4000000
        samples.append(r)
    cases = {}
    for name in ('control', 'window_move', 'full'):
        rows = [r for r in samples if r['workload'] == name]
        # Only adjacent starts within this workload and burst.
        intervals = [r['interval'] for r in rows if 'interval' in r and
                     samples[r['n']-1]['workload'] == name]
        spans = []
        for run in range(2):
            group = [r for r in rows if r['run'] == run]
            spans.append(group[-1]['start']+group[-1]['ordered']-group[0]['start'])
        cases[name] = dict(count=len(rows), interval_us=stats(intervals),
                           intervals_over_1ms=sum(t > 1000 for t in intervals),
                           intervals=len(intervals), spans_us=spans,
                           **{k: stats([r[k] for r in rows]) for k in
                              ('copy', 'fence', 'clock', 'ordered', 'wait', 'ready', 'blocked')})
    return dict(cases=cases, samples=samples, longest_ready_us=max(r['max'] for r in samples),
                wait_samples_with_dispatch=sum(bool(r['dispatch']) for r in samples),
                visibility_measured=False, hard_bound_established=False,
                live_scheduling_allowed=False, native_retirement_allowed=False,
                native_vtd_allowed=False, mapping_allowed=False)


def match(text, samples):
    pairs = parse_pairs(text)
    indices = []
    for r in samples:
        start = r['start']
        stop = start+r['copy']
        group = [p for p in pairs if start <= p['pre']['begin'] and p['post']['end'] <= stop]
        if tuple(p['rect'] for p in group) != r['rects']:
            raise ValueError(f"band geometry or time mismatch at {r['n']}")
        r['indices'] = [p['index'] for p in group]
        indices.extend(r['indices'])
    if len(indices) != 66 or len(set(indices)) != 66:
        raise ValueError('incomplete band upload coverage')
    return dict(uploads=pairs, matched=len(indices), other_uploads=len(pairs)-len(indices),
                unqualified=[p['index'] for p in pairs if not p['nominal_consistent']])


def native(folder, release):
    if not verify(folder, release)['nominal_consistent']:
        raise ValueError('invalid scanline baseline')
    text = receipt(folder, release)
    report = measure(text)
    report.update(match(text, report['samples']))
    return dict(session=folder.name, release=release, **report)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--release', required=True)
    parser.add_argument('session', type=Path)
    args = parser.parse_args()
    result = native(args.session, args.release)
    print(json.dumps(result, indent=2))
    if result['unqualified']:
        raise SystemExit('review scanline exceptions')
