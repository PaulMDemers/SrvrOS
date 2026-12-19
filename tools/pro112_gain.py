"""Compare unity and accelerated motion at the observed scan boundaries.

Build build/tests/pro112-gain first. This is a fixed-input comparison.
Different gain in a live session can also change scan timing and user motion.
"""
import argparse
import json
from pathlib import Path
import subprocess

from pro112_pointer import analyze, stats, take_batch, xy


def replay(text, binary):
    base = analyze(text)
    if base['full'] or base['sum_mismatches'] or not base['scans']:
        raise ValueError('need a complete, reconciled trace with mouse scans')
    linear = 'pro112-gain: v=1 service=continuous speed=3 acceleration=0' in text
    rows = [list(map(int, l.split()[1:])) for l in text.splitlines() if l.startswith('p112 ')]
    raw, actual = [], []
    scroll_reports = 0
    for kind, t, _, b, c, flags in rows:
        if kind != 1:
            continue
        count, button, delay = flags & 255, (flags >> 8) & 255, (flags >> 25) & 63
        # Unpressed two-contact scroll emits only wheel deltas. The
        # second contact is absent from the trace. Represent it as a
        # pointer reset so the next single contact starts a fresh baseline.
        # Do not infer wheel travel or synthesize a two-finger drag.
        if count == 2 and not button and not c:
            scroll_reports += 1
            count = 0
        if count > 1 or button > 1 or flags & (15 << 17):
            raise ValueError('requires single-contact data without suppression or handoffs')
        if linear and (flags >> 31 or delay == 63):
            raise ValueError('configuration changed or sample time saturated')
        raw.append((t+delay, *xy(b), count, button))
        actual.append(xy(c))
    data = ''.join('%d %d %d %d %d\n' % row for row in raw)
    out = subprocess.check_output([binary], input=data, text=True)
    vectors = [list(map(int, l.split())) for l in out.splitlines()]
    if len(vectors) != len(raw) or any(len(v) != 12 for v in vectors):
        raise ValueError('invalid replay length')
    if any(v[:2] != v[4:6] or v[:2] != v[8:10] for v in vectors):
        raise ValueError('linear movement changed with delivery interval')
    index = 0 if linear else 2
    mismatch = sum(tuple(v[index:index+2]) != m for m, v in zip(actual, vectors))
    if linear and mismatch:
        raise ValueError('linear driver output differs from hardware')
    # Include fractional and zero-output reports. A different policy can
    # emit motion on a report that the recorded policy rounded to zero.
    batches, pending, i = [], [], 0
    for kind, t, _, newest, c, flags in rows:
        if kind == 1:
            pending.append((t, vectors[i]))
            i += 1
        elif kind == 2:
            parts = take_batch(pending, newest)
            totals = [sum(col) for col in zip(*parts)] if parts else [0]*12
            batches.append([max(abs(totals[j]), abs(totals[j+1])) for j in range(0, 12, 2)])
    peak = max(range(len(batches)), key=lambda n: batches[n][1])
    policies = {}
    for j, name in enumerate(('linear', 'accelerated', 'linear_2ms', 'accelerated_2ms',
                              'linear_16667us', 'accelerated_16667us')):
        steps = [b[j] for b in batches]
        policies[name] = dict(stats(steps), over100=sum(x > 100 for x in steps))
    return dict(reports=len(raw), scroll_resets=scroll_reports, clock='sample' if linear else 'dispatch estimate',
                report_mismatches=mismatch, trailing_reports=len(pending), policies=policies,
                peak_accelerated_scan=peak+1, linear_at_peak=batches[peak][0])


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('log', type=Path)
    parser.add_argument('--driver', type=Path,
                        default=Path(__file__).resolve().parents[1]/'build/tests/pro112-gain')
    args = parser.parse_args()
    print(json.dumps(replay(args.log.read_text(errors='replace'), args.driver), indent=2))
