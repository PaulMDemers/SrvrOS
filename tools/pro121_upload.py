"""Match kernel pipe A stamps to the unchanged native desktop upload workload."""
import argparse
import json
from pathlib import Path
import re

from pro121_copy import measure
from pro121_dsl import verify
from pro121_exclusion import receipt
from pro121_scanline import CLOCK, LINE, VTOTAL, batch, workloads

HEADER = re.compile(r'pro121-blit: v=1 active=1 valid=1 clean=1 count=([0-9]+) dropped=0 writes=0 schedule=0')
ROW = re.compile(r'pro121-blit:(?: [0-9]{1,16}){15}')


def stamp(words):
    begin, end, line, frame, after = words
    if (not 0 < begin <= end or line >= VTOTAL or max(frame, after) >= 2**32 or
            (after-frame) % 2**32 > 1):
        raise ValueError('invalid pipe sample')
    return dict(begin=begin, end=end, line=line, frame=frame, after=after,
                coherent=frame == after and end-begin <= 50)


def compare(a, b):
    # Do not use the frame edge as line zero. A long gap can hide whole turns.
    duration = b['end']-a['begin']
    low = max(0, b['begin']-a['end']-1)
    delta = (b['line']-a['line']) % VTOTAL
    edges = (b['after']-a['frame']) % 2**32
    usable = a['coherent'] and b['coherent'] and (duration+1)*CLOCK*1000 < (VTOTAL-1)*LINE
    consistent = (edges <= 1 and (delta-1)*LINE <= (duration+1)*CLOCK*1000 and
                  (delta+1)*LINE >= low*CLOCK*1000) if usable else None
    return dict(envelope_us=duration, lines=delta if usable else None,
                frame_changes=edges, nominal_consistent=consistent)


def parse_pairs(text):
    lines = [s for s in text.splitlines() if s.startswith('pro121-blit:')]
    header = HEADER.fullmatch(lines[0]) if lines else None
    if not header or not 1 <= int(header[1]) == len(lines)-1 <= 80:
        raise ValueError('missing, truncated or unsafe pipe observer')
    pairs = []
    for n, line in enumerate(lines[1:]):
        if not ROW.fullmatch(line):
            raise ValueError('invalid upload record')
        nums = list(map(int, line.split()[1:]))
        index, x, y, w, h = nums[:5]
        a, b = stamp(nums[5:10]), stamp(nums[10:])
        if (index != n or not w or not h or x+w > 2560 or y+h > 1600 or
                a['end'] > b['begin'] or (pairs and pairs[-1]['post']['end'] > a['begin'])):
            raise ValueError('invalid upload extent or order')
        pairs.append(dict(index=n, rect=(x, y, w, h), pre=a, post=b, **compare(a, b)))
    return pairs


def analyze(text, samples):
    pairs = parse_pairs(text)
    groups = []
    cases = list(workloads().items())
    for sample in samples:
        start = sample['start']
        stop = start+sample['copy']
        name, rects = cases[sample['kind']]
        group = [p for p in pairs if start <= p['pre']['begin'] and p['post']['end'] <= stop]
        if [p['rect'] for p in group] != rects:
            raise ValueError(f"upload mismatch for desktop sample {sample['n']}")
        first, last = group[0]['pre'], group[-1]['post']
        hazard = batch(rects)
        window = compare(first, last)
        # Compare the sampled path to the whole tile-rounded vertical band.
        # Intersection is a geometric observation only, never a tearing test.
        crosses = None
        if window['nominal_consistent'] and all(p['nominal_consistent'] for p in group):
            crosses = any(hazard.top <= (first['line']+i) % VTOTAL < hazard.bottom
                          for i in range(window['lines']+1))
        groups.append(dict(n=sample['n'], workload=name, indices=[p['index'] for p in group],
                           before_line=first['line'], after_line=last['line'],
                           lead_us=first['begin']-start, tail_us=stop-last['end'],
                           intersects_band=crosses, **window))
    if len(groups) != 24 or len({n for g in groups for n in g['indices']}) != 54:
        raise ValueError('incomplete benchmark coverage')
    return dict(uploads=pairs, batches=groups, matched=54, other_uploads=len(pairs)-54,
                unqualified=[p['index'] for p in pairs if not p['nominal_consistent']],
                unknown_batches=[g['n'] for g in groups if g['intersects_band'] is None],
                visibility_measured=False, live_scheduling_allowed=False,
                native_retirement_allowed=False, native_vtd_allowed=False)


def native(folder, release):
    boot = verify(folder, release)
    if not boot['nominal_consistent']:
        raise ValueError('boot scanline baseline failed')
    text = receipt(folder, release)
    return dict(session=folder.name, release=release, **analyze(text, measure(text)['samples']))


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--release', required=True)
    parser.add_argument('session', type=Path)
    args = parser.parse_args()
    report = native(args.session, args.release)
    print(json.dumps(report, indent=2))
    if report['unqualified'] or report['unknown_batches']:
        raise SystemExit('review timing exceptions')
