"""Pair existing graphics yields with unchanged full-screen copies."""
import argparse
import json
from pathlib import Path
import re

import hardware_boot
from pro121_callers import image_sites, rows
from pro121_exclusion import receipt
from pro121_timer import native
from pro121_yields import analyze, summary

FRAMES = 16
FOOTER = 'pro121-repeat-end: frames=16 policy=unchanged'


def match_frames(text, cost, pairs=None):
    changed = cost.get('native_budget_changed', False)
    footer = FOOTER.replace('unchanged', 'fb250') if changed else FOOTER
    frames = list(rows(text, 'pro121-repeat:', 3))
    if (len(frames) != FRAMES or [s for s in text.splitlines() if s.startswith('pro121-repeat-end:')] != [footer]
            or not text.index('pro121-timer-end:') < text.index('pro121-repeat:') <
            text.rindex('pro121-repeat:') < text.index(footer) < text.index('pro121-cycle: requesting normal exit')):
        raise ValueError('incomplete repeated workload')
    anchors = list(rows(text, 'pro121-ref:', 4))
    _, left, origin, right = anchors[0]
    cal = cost['report']['tick']['tsc']
    samples = []
    for raw, sample in zip(rows(text, 'pro121-yield:', 8), cost['yields'], strict=True):
        if sample['graphics'] != 'framebuffer':
            continue
        # Only associate samples fully inside a copy even with endpoint
        # quantization and both TSC frequency bounds.
        lo = origin+(raw[3]-right)/cal['high_mhz']
        hi = origin+1+(raw[3]+raw[4]-left)/cal['low_mhz']
        samples.append((lo, hi, sample))
    last = cost['report']['tick']['active']['end_us']
    matched, copies = [], []
    for n, (index, begin, end) in enumerate(frames):
        if (index != n or begin < last+(300000 if n else 0)
                or not begin < end <= anchors[-1][2]):
            raise ValueError('invalid copy order or timing')
        last = end
        hits = [s for lo, hi, s in samples if begin <= lo and hi <= end]
        matched.extend(hits)
        frame = dict(index=n, begin=begin, end=end, elapsed_us=end-begin, yields=summary(hits))
        if pairs is not None:
            uploads = [p for p in pairs if begin <= p['pre']['begin'] and p['post']['end'] <= end]
            if len(uploads) != 1 or uploads[0]['rect'] != (0, 0, 2560, 1600):
                raise ValueError('unmatched full-frame upload')
            frame['upload'] = uploads[0]['index']
        copies.append(frame)
    classes = {key: summary([s for s in matched if s['category']==key])
               for key in ('uninterrupted', 'dispatched', 'switched')}
    return dict(copies=copies, matched=summary(matched), classes=classes,
                with_yield=sum(bool(c['yields']['count']) for c in copies),
                outside_or_ambiguous=len(samples)-len(matched), pipe_checked=pairs is not None,
                native_budget_changed=changed, live_scheduling_allowed=False)


def replay(text, sites, pairs=None):
    cost = analyze(text, sites)
    return dict(repeat=match_frames(text, cost, pairs), cost=cost)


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
    result = replay(receipt(args.session, args.release), image_sites(stage/'srvros.elf'), worker['uploads'])
    print(json.dumps(dict(session=args.session.name, release=args.release, **result), indent=2))
    if worker['unqualified']:
        raise SystemExit('review scanline exceptions')
