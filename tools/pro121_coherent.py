"""Offline horizontal drag replay. No timer, device or display access."""
import json
from pathlib import Path
import sys

from pro121_burst import window
from pro121_presenter import Strip
from pro121_regions import Guards
from pro121_scanline import CLOCK, LINE, VTOTAL

# Fixed measured footprint. Every permitted position is entirely inside it.
ROWS = tuple((256, y, 1056, 96) for y in range(320, 1088, 96))
GUARDS = Guards(jitter_ns=500000)


def limits(cost):
    return window([Strip(ROWS, cost)], GUARDS, True)


def picture(x):
    # One 8-bit label per pixel of the mutable area, with fixed background
    # and a nonuniform window so interior displacement matters too.
    row = bytes(x-256) + bytes(range(1, 129))*8 + bytes(288-x)
    return row*768


class Drag:
    def __init__(self):
        self.presented = self.latest = (0, 256)
        self.image = picture(256)
        self.front = bytearray(self.image)
        self.active = None
        self.repair = False

    def move(self, x):
        if type(x) is not int or not 256 <= x <= 288:
            raise ValueError('outside measured envelope')
        self.latest = (self.latest[0]+1, x)
        self.image = picture(x)

    def begin(self, line, budget):
        if self.active or type(line) is not int or not 0 <= line < VTOTAL:
            raise ValueError('busy or invalid phase')
        if self.presented == self.latest and not self.repair:
            return False
        lo, hi = limits(budget)
        if line >= hi:
            line -= VTOTAL
        if not lo <= line < hi:
            return False
        self.active = (self.latest, self.image, line)
        return True

    def finish(self, elapsed, count=8):
        if (not self.active or type(count) is not int or not 0 <= count <= 8 or
                type(elapsed) is not int or elapsed <= 0):
            raise ValueError('invalid completion')
        target, image, line = self.active
        self.active = None
        end = count*96*1056
        self.front[:end] = image[:end]
        if count != 8:
            self.repair |= count > 0
            return 'interrupted'
        self.presented = target
        self.repair = False
        # Actual elapsed already includes stalls. A late finish leaves
        # complete memory but cannot repair what the panel may have read.
        deadline = (320-GUARDS.prefetch_lines-line-1)*LINE
        return 'fit' if (elapsed+GUARDS.completion_ns)*CLOCK < deadline else 'at_risk'


def read(lines):
    groups = {(l, k): [] for l in range(2) for k in range(3)}
    for n, s in enumerate(lines):
        l, i, k, ns, chunks = map(int, s.split())
        if (n >= 384 or (l, i, k) != (n//192, n//3%64, n%3) or
                ns <= 0 or chunks < 0 or bool(chunks) != bool(l)):
            raise ValueError('bad sequence, timing or load witness')
        groups[l, k].append(ns)
    if len(groups[1, 2]) != 64:
        raise ValueError('truncated capture')
    return groups


def replay(samples, budget):
    # Synthetic 100 Hz input, poll immediately after every input when free.
    # Each offered move supersedes any pending one. Skip busy polls and
    # deliver their input before completing the immutable burst.
    d = Drag()
    outcomes = dict(fit=0, at_risk=0, skipped=0)
    i = 0
    while i < 320:
        d.move(256+min(i%64, 64-i%64))
        t = i*10000000
        line = (t*CLOCK//LINE) % VTOTAL
        i += 1
        if not d.begin(line, budget):
            outcomes['skipped'] += 1
            continue
        elapsed = samples[(outcomes['fit']+outcomes['at_risk']) % len(samples)]
        while i < 320 and i*10000000 < t+elapsed:
            d.move(256+min(i%64, 64-i%64))
            outcomes['skipped'] += 1
            i += 1
        outcomes[d.finish(elapsed)] += 1
        if d.front != picture(d.presented[1]):
            raise ValueError('mixed image')
    return dict(**outcomes, pending=d.latest != d.presented)


def aimed(samples, budget):
    # Ideal oracle. Poll at the first allowed line every turn, with the
    # same 100 Hz input as replay. Never launch outside the measured range.
    lo, hi = limits(budget)
    if lo == hi:
        return None
    d = Drag()
    i = turns = risk = 0
    now = 0

    def offer(until):
        nonlocal i
        while i < 320 and i*10000000 <= until:
            d.move(256+min(i%64, 64-i%64))
            i += 1

    while now < 3200000000:
        start = ((lo+(turns+1)*VTOTAL)*LINE+CLOCK-1)//CLOCK
        if start >= 3200000000:
            break
        if start < now:
            raise ValueError('previous copy still busy')
        offer(start)
        if not d.begin(lo % VTOTAL, budget):
            raise ValueError('missed ideal opening')
        now = start+samples[turns % len(samples)]
        offer(now)
        risk += d.finish(now-start) == 'at_risk'
        turns += 1
        if d.front != picture(d.presented[1]):
            raise ValueError('mixed image')
    offer(3200000000)
    return dict(completed=turns, at_risk=risk, pending=d.latest != d.presented)


def report(lines):
    groups = read(lines)
    result = {}
    for (l, k), data in groups.items():
        times = sorted(data)
        name = ('baseline_', 'loaded_')[l]+('overlap', 'union', 'full')[k]
        result[name] = dict(median_ns=(times[31]+times[32])/2,
                            p95_ns=times[60], max_ns=times[-1])
        if k == 1:
            for label, budget in [('p95', times[60]), ('max', times[-1])]:
                lo, hi = limits(budget)
                result[name][label] = dict(lines=hi-lo, **replay(data, budget),
                                          ideal=aimed(data, budget))
    return result


if __name__ == '__main__':
    print(json.dumps(report(Path(sys.argv[1]).read_text().splitlines()), indent=2))
