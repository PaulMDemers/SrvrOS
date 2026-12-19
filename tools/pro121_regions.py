"""Offline replay of ordered, separate damage regions on the Pro's pipe A."""
import argparse
from collections import Counter
from dataclasses import asdict, dataclass, replace
import json
from pathlib import Path

from pro121_copy import measure
from pro121_exclusion import receipt
from pro121_scanline import CLOCK, HEIGHT, LINE, VTOTAL, batch, workloads
from pro121_upload import native


@dataclass(frozen=True)
class Region:
    top: int
    bottom: int
    earliest_ns: int
    latest_ns: int

    def __post_init__(self):
        if (any(type(v) is not int for v in vars(self).values()) or
                not 0 <= self.top < self.bottom <= HEIGHT or self.top % 8 or self.bottom % 8 or
                not 0 <= self.earliest_ns < self.latest_ns):
            raise ValueError('invalid region or time interval')


@dataclass(frozen=True)
class Guards:
    trailing_lines: int = 2
    prefetch_lines: int = 8
    jitter_ns: int = 50000
    completion_ns: int = 20000

    def __post_init__(self):
        if any(type(v) is not int or v < 0 for v in vars(self).values()):
            raise ValueError('invalid replay margin')


def plan(regions, line, guards):
    """Earliest common integer-ns delay, relative to the first pre-upload stamp."""
    if (not regions or type(line) is not int or not 0 <= line < VTOTAL or
            not isinstance(guards, Guards)):
        raise ValueError('missing regions, phase or margins')
    # Model a rigid translation of the original sequence, never a reorder,
    # split or wait between copies. Target zero is the current scanout.
    # At most one turn of delay, including a possible target two wraps out.
    for target in range(3):
        lower, upper = 0, VTOTAL*LINE
        for r in regions:
            # Earliest start must follow the previous scan of this region.
            opened = (target-1)*VTOTAL + r.bottom + guards.trailing_lines
            lower = max(lower, (opened-line)*LINE - r.earliest_ns*CLOCK)
            # Latest completion must precede its next scan, even if the
            # sampled line was about to end. Strict upper bound.
            closes = target*VTOTAL + r.top - guards.prefetch_lines
            cost = r.latest_ns + guards.jitter_ns + guards.completion_ns
            upper = min(upper, (closes-line-1)*LINE - cost*CLOCK)
        delay = (lower+CLOCK-1)//CLOCK
        if delay*CLOCK < upper:
            return dict(target=target, delay_ns=delay, last_delay_ns=(upper-1)//CLOCK)
    return None


def profiles(groups, pairs, samples, rects):
    """Pool six repetitions. Keep duplicates and original copy order."""
    starts, ends, fences = [], [], []
    for g in groups:
        ps = [pairs[i] for i in g['indices']]
        s = samples[g['n']]
        anchor = ps[0]['pre']
        fence = s['start'] + s['ordered']
        if ([tuple(p['rect']) for p in ps] != rects or
                anchor['begin'] < s['start'] or ps[-1]['post']['end'] > fence):
            raise ValueError('unexpected upload sequence or ordering point')
        # Unknown sub-microsecond phase on both timestamps.
        starts.append([max(0, p['pre']['begin']-anchor['end']-1)*1000 for p in ps])
        ends.append([(p['post']['end']-anchor['begin']+1)*1000 for p in ps])
        fences.append((fence-anchor['begin']+1)*1000)
    if len(fences) != 6:
        raise ValueError('incomplete repetitions')
    ordered = max(fences)
    whole = batch(rects)
    regions = []
    for i, rect in enumerate(rects):
        b = batch([rect])
        regions.append(Region(b.top, b.bottom, min(row[i] for row in starts),
                              max(row[i] for row in ends)))
    return dict(whole=[Region(whole.top, whole.bottom, 0, ordered)],
                separate=[replace(r, latest_ns=ordered) for r in regions],
                hypothetical_post=[*regions])


def outcome(p):
    return 'defer' if p is None else 'delay' if p['delay_ns'] else 'immediate'


def evaluate(regions, groups, guards):
    phases = Counter(outcome(plan(regions, line, guards)) for line in range(VTOTAL))
    trials = []
    for g in groups:
        p = plan(regions, g['before_line'], guards)
        trials.append(dict(n=g['n'], line=g['before_line'], outcome=outcome(p), plan=p))
    return dict(phases=dict(phases), observed=dict(Counter(t['outcome'] for t in trials)),
                trials=trials)


def replay(folder, release):
    report = native(folder, release)
    if report['unqualified'] or report['unknown_batches']:
        raise ValueError('inconsistent scanline trace')
    samples = measure(receipt(folder, release))['samples']
    cases = {}
    margins = dict(example=Guards(), stress=Guards(jitter_ns=500000))
    for name, rects in workloads().items():
        groups = [g for g in report['batches'] if g['workload'] == name]
        models = profiles(groups, report['uploads'], samples, rects)
        cases[name] = dict(rectangles=rects,
                           regions={k: list(map(asdict, v)) for k, v in models.items()},
                           results={m: {k: evaluate(v, groups, guard) for k, v in models.items()}
                                    for m, guard in margins.items()})
    return dict(session=folder.name, release=release, matched=report['matched'],
                anchor='first pre-upload stamp, delay shifts entire sequence',
                assumptions={k: asdict(v) for k, v in margins.items()}, workloads=cases,
                hypothetical_post_requires_per_region_completion=True,
                measured_cost_bounds=False, visibility_measured=False,
                live_scheduling_allowed=False, native_presentation_allowed=False,
                native_retirement_allowed=False, native_vtd_allowed=False, mapping_allowed=False)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--release', required=True)
    parser.add_argument('session', type=Path)
    args = parser.parse_args()
    print(json.dumps(replay(args.session, args.release), indent=2))
