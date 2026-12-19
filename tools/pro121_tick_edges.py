"""Correlate tick spacing with selected masked sections and dispatch activity."""
import argparse
import json
from pathlib import Path
import re

from pro121_exclusion import receipt
from pro121_tick import audit
from pro121_timer import native

SITES = {0: None, 1: 'console', 2: 'heap', 4: 'serial', 5: 'pmm', 6: 'blit'}
NAMES = {int(n): name for name, n in re.findall(
    r'^#define (SYS_\w+) (\d+)$',
    (Path(__file__).resolve().parents[1]/'shared/include/srvros/syscall_numbers.h').read_text(), re.M)}


def activity(code):
    if not code:
        return None
    if code <= 256:
        return f'vector {code-1}'
    return NAMES.get(code-257, 'unknown syscall')


def correlate(text):
    tick = audit(text)
    mhz = tick['tsc']['mhz']
    lines = [s for s in text.splitlines() if s.startswith(('pro121-jitter:', 'pro121-edge:'))]
    if len(lines) != 17:
        raise ValueError('missing or duplicate jitter records')
    header = re.fullmatch(r'pro121-jitter: v=1 ticks=(\d+) spans=(\d+) rejected=(\d+)', lines[0])
    if not header or int(header[1]) != tick['count'] or not int(header[2]):
        raise ValueError('missing masked coverage')
    groups = [list(map(int, s.split()[1:])) for s in text.splitlines() if s.startswith('pro121-irq:')]
    points = {}

    def point(i, t):
        if points.setdefault(i, t) != t:
            raise ValueError('inconsistent adjacent timestamps')

    for i, n, begin, end, *_ in groups:
        point(i, begin)
        point(i+n-1, end)
    edges = []
    seen = {}
    for rank, line in enumerate(lines[1:]):
        if not re.fullmatch(r'pro121-edge:(?: [0-9]{1,20}){16}', line):
            raise ValueError('malformed edge')
        row = list(map(int, line.split()[1:]))
        tail, i, entry, gap, following, user, calls, irqs, last, done, start, duration, spans, site, left, width = row
        if (tail != rank//8 or not 0 < i < tick['count'] or user > 1 or site not in SITES or
                bool(following) != (i+1 < tick['count']) or seen.setdefault(i, row[1:]) != row[1:] or
                bool(last) != bool(calls+irqs) or max(last, done) > 513 or
                any(code and not (calls if code > 256 else irqs) for code in (last, done)) or
                bool(spans) != bool(site) or spans > int(header[2])):
            raise ValueError('inconsistent edge')
        g = next(g for g in groups if g[0] <= i < g[0]+g[1])
        if not g[2] <= entry <= g[3] or not g[-2] <= gap <= g[-1]:
            raise ValueError('edge outside tick group')
        point(i-1, entry-gap)
        point(i, entry)
        if following:
            point(i+1, entry+following)
        for code, at, length in ((site, left, width), (done, start, duration)):
            if (not code and (at or length)) or (code and not entry-gap < at < at+length < entry):
                raise ValueError('activity outside tick interval')
        nominal = entry-gap+10000*mhz
        edges.append(dict(index=i, tick=tick['first_tick']+i, gap_us=gap/mhz,
                          offset_us=gap/mhz-10000, next_gap_us=following/mhz if following else None,
                          interrupted='user' if user else 'kernel', syscalls=calls, other_vectors=irqs,
                          last_entry=activity(last), last_complete=activity(done),
                          envelope_us=duration/mhz, envelope_to_tick_us=(entry-start-duration)/mhz if done else None,
                          spans=spans, longest_site=SITES[site], masked_us=width/mhz,
                          end_to_tick_us=(entry-left-width)/mhz if site else None,
                          covers_nominal=left <= nominal <= left+width))
    for block, reverse, key in ((edges[:8], False, 'min'), (edges[8:], True, 'max')):
        gaps = [e['gap_us'] for e in block]
        if (gaps != sorted(gaps, reverse=reverse) or len({e['index'] for e in block}) != 8 or
                gaps[0] != tick['interval_us'][key]):
            raise ValueError('wrong gap ranking')
    return dict(tick=tick, spans=int(header[2]), rejected=int(header[3]), shortest=edges[:8],
                longest=edges[8:], continuous_mask_proven=False, causal_attribution=False)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--release', required=True)
    parser.add_argument('session', type=Path)
    args = parser.parse_args()
    worker = native(args.session, args.release)
    result = correlate(receipt(args.session, args.release))
    print(json.dumps(dict(session=args.session.name, release=args.release, **result), indent=2))
    if worker['unqualified']:
        raise SystemExit('review scanline exceptions')
