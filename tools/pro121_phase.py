"""Score frozen drag predictions using IRQ service timestamps from the same boot."""
import argparse
from bisect import bisect_right
from fractions import Fraction
import json
from pathlib import Path
import re
from statistics import median

from pro121_retry import check, retry_report
from pro121_tick_retry import TICK, classify, counts, next_wake

# calibrate(load(5582359366448342)[:21], first), frozen before collection.
RATE = Fraction(8631, 5670496)


def records(text, tag, pattern):
    prefix = 'pro121-phase' + tag + ': '
    rows = re.findall(prefix + pattern + r'(?=\r?\n|\Z)', text)
    check(len(rows) == text.count(prefix.rstrip()), 'malformed '+prefix)
    return rows


def decode(text):
    end = records(text, '-end', r'v=1 count=(\d+) invalid=0')
    check(len(end) == 1 and 2 <= int(end[0]) <= 6000, 'invalid capture')
    stamps = []
    for num, anchor, packed in records(text, '', r'(\d+) (\d+) \+([0-9a-f]{0,156})'):
        if not stamps:
            base = int(num)
        check(int(num) == base+len(stamps) and len(packed)%4 == 0, 'broken tick sequence')
        stamps.append(int(anchor))
        for i in range(0, len(packed), 4):
            stamps.append(stamps[-1]+int(packed[i:i+4], 16))
    check(len(stamps) == int(end[0]) and stamps[0] > 0 and
          all(a < b for a,b in zip(stamps, stamps[1:])), 'incomplete or unordered ticks')
    return base, stamps


def predict(first, previous):
    # Microseconds relative to query start. Only the last serviced interrupt
    # known at sample return can enter this forecast.
    age = first['age']
    check(previous <= age, 'future tick')
    tick = next_wake(previous+TICK, age+5)
    calibration = (round(RATE*first['bytes']), 137, 9223)
    return tick, tick+calibration[0]+calibration[1], classify(first, tick, calibration)


def phase_report(text, *, vm=False, extras=None):
    result = retry_report(text, vm=vm, extras=extras)
    base, stamps = decode(text)

    def at(us):
        i = bisect_right(stamps, us)-1
        check(0 <= i < len(stamps)-1, 'outside tick trace')
        return base+i

    control = records(text, '-control', r'(\d+) (\d+) (\d+) (\d+)')
    check(len(control) == 1, 'missing control')
    start, end, before, after = map(int, control[0])
    check(end-start == result['control_us'][0] and at(start) == before and
          at(end) == after > before, 'control clock mismatch')
    control_ticks = after-before
    anchors = records(text, '-pair', r'(\d+) (\d+) (\d+) (\d+) (\d+) (\d+)')
    check(len(anchors) == len(result['pairs']), 'missing pair anchors')
    scores = {}
    errors = []
    last = 0
    for row, anchor in zip(result['pairs'], anchors):
        i, start, before, after, wake, wake_us = map(int, anchor)
        check(i == row['index'] and start >= last, 'pair order')
        last = start+row['complete']
        decision = start+row['first']['age']
        number = at(decision)
        previous = stamps[number-base]
        tick, gap, votes = predict(row['first'], previous-start)
        sleep = row['spans']['sleep']
        check(at(start+sleep['start']) == before and at(start+sleep['end']) == after
              and after > before and at(last) >= after, 'sleep clock mismatch')
        observed = stamps[before-base+1]
        if wake or wake_us:
            check(before < wake <= after and at(wake_us) == wake and
                  wake_us <= start+sleep['end'], 'wake mismatch')
        row['timing'] = dict(start_us=start, phase_us=decision-previous,
            tick=number, crossed_before_sleep=before-number, sleep_ticks=after-before,
            predicted_tick_us=tick, first_sleep_tick_us=observed-start,
            tick_error_us=observed-start-tick, wake_tick=wake, wake_us=wake_us,
            predicted_gap_us=gap, gap_error_us=row['gap']-gap, votes=votes)
        errors.append(abs(observed-start-tick))
        for policy, keep in votes.items():
            model = scores.setdefault(policy, dict(kept=[], lost=[], avoided=[], false=[]))
            key = ('kept' if keep else 'lost') if row['fit'] else ('false' if keep else 'avoided')
            model[key].append(i)
    result.update(ticks=len(stamps), first_tick=base, control_ticks=control_ticks,
                  tick_abs_error_median_us=median(errors) if errors else None,
                  predictions=scores, comparison={k:counts(v) for k,v in scores.items()})
    return result


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('log', type=Path)
    parser.add_argument('--vm', action='store_true')
    args = parser.parse_args()
    print(json.dumps(phase_report(args.log.read_text(), vm=args.vm), indent=2))
