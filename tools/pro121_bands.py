"""RAM-only horizontal band experiment for the archived Pro desktop trial."""
import argparse
from collections import Counter
from dataclasses import asdict, dataclass, replace
import json
from pathlib import Path

from pro121_copy import measure
from pro121_exclusion import receipt
from pro121_ram import MAX_RETRY, Sample, Surface, opportunity
from pro121_regions import Guards, Region, profiles
from pro121_scanline import CLOCK, HEIGHT, LINE, VTOTAL, WIDTH, batch, workloads
from pro121_upload import native


@dataclass(frozen=True)
class Band:
    pieces: tuple
    region: Region


def divide(rects, height, ordered_ns, cadence_ns, call_ns=10000):
    """Partition a frozen composed image. Preserve original order within each strip."""
    if (any(type(v) is not int for v in (height, ordered_ns, cadence_ns, call_ns)) or
            not 8 <= height <= HEIGHT or height % 8 or ordered_ns <= 0 or
            cadence_ns not in (0, MAX_RETRY) or call_ns < 0):
        raise ValueError('invalid strip or timing model')
    whole = batch(rects)
    if any(x < 0 or y < 0 or x+w > WIDTH or y+h > HEIGHT for x, y, w, h in rects):
        raise ValueError('out of bounds')
    bands = []
    start = 0
    for top in range(whole.top, whole.bottom, height):
        pieces = []
        for x, y, w, h in rects:
            first, last = max(y, top), min(y+h, top+height)
            if first < last:
                pieces.append((x, first, w, last-first))
        if not pieces:
            continue
        b = batch(pieces)
        # Only the original whole batch was timed. Charge duplicate pixels,
        # round transfer time up and add an illustrative per-call penalty.
        cost = (ordered_ns*b.payload+whole.payload-1)//whole.payload + b.copies*call_ns
        bands.append(Band(tuple(pieces), Region(b.top, b.bottom, start, start+cost)))
        start += max(cost, cadence_ns)
    return bands


def windows(bands, shared):
    end = bands[-1].region.latest_ns
    return [replace(b.region, latest_ns=end) if shared else b.region for b in bands]


def decide(regions, line, guards):
    # Bound even a multi-pass update to one turn including a possible retry.
    duration = regions[-1].latest_ns + guards.jitter_ns + guards.completion_ns
    if (duration+MAX_RETRY)*CLOCK >= VTOTAL*LINE:
        return 'budget', None
    return opportunity(regions, Sample(line, 0, 0, 1), 1, guards, MAX_RETRY, False)


def present(surface, height, ordered_ns, cadence_ns, line, guards, shared=False,
            late_at=None, overrun_at=None, stale_retry=False):
    """Run one virtual transaction. Leave all damage pending on partial failure."""
    if surface.repair:
        return surface.fallback('repair')
    if not surface.pending:
        return 'empty'
    bands = divide(surface.pending, height, ordered_ns, cadence_ns)
    regions = windows(bands, shared)
    action, p = decide(regions, line, guards)
    retried = action == 'retry'
    if retried:
        line = (line+(LINE//2+MAX_RETRY*CLOCK)//LINE) % VTOTAL
        s = Sample(line, MAX_RETRY, MAX_RETRY, surface.generation, not stale_retry)
        action, p = opportunity(regions, s, surface.generation, guards, 0, True)
    if action != 'admit':
        return surface.fallback(action)
    # A single admission covers the frozen image. Recheck before every
    # strip. Times are absolute offsets, so simulated slippage carries over.
    elapsed = 0
    for i, band in enumerate(bands):
        r = band.region
        start = max(elapsed, r.earliest_ns)
        if i == late_at:
            start += guards.jitter_ns+1
        finish = start+r.latest_ns-r.earliest_ns
        opening = ((p['target']-1)*VTOTAL+r.bottom+guards.trailing_lines)*LINE
        deadline = (p['target']*VTOTAL+r.top-guards.prefetch_lines)*LINE
        if (start > r.earliest_ns+guards.jitter_ns or
                line*LINE+start*CLOCK < opening or
                (line+1)*LINE+(finish+guards.completion_ns)*CLOCK >= deadline):
            if not i:
                return surface.fallback('late')
            surface.repair = True
            return 'aborted'
        for rect in band.pieces:
            surface.copy(rect)
        elapsed = finish + (guards.jitter_ns+1 if i == overrun_at else 0)
        if (elapsed > r.latest_ns+guards.jitter_ns or
                (line+1)*LINE+(elapsed+guards.completion_ns)*CLOCK >= deadline):
            surface.repair = True
            return 'overrun'
    surface.finish()
    return 'retry_scheduled' if retried else 'scheduled'


def exercise(rects, height, ordered, cadence, lines, guards, shared):
    bands = divide(rects, height, ordered, cadence)
    regions = windows(bands, shared)
    phases = Counter(decide(regions, line, guards)[0] for line in range(VTOTAL))
    outcomes = []
    surface = Surface()
    for generation, line in enumerate(lines, 1):
        surface.compose(rects, generation)
        outcome = present(surface, height, ordered, cadence, line, guards, shared)
        if surface.pending or surface.front != surface.back:
            raise ValueError('incomplete redraw')
        outcomes.append(outcome)
    return dict(bands=len(bands), duration_ns=regions[-1].latest_ns,
                phases=dict(phases), observed=dict(Counter(outcomes)), outcomes=outcomes)


def simulate(folder, release):
    report = native(folder, release)
    if report['unqualified'] or report['unknown_batches']:
        raise ValueError('unqualified observations')
    samples = measure(receipt(folder, release))['samples']
    cases = {}
    guards = dict(example=Guards(), stress=Guards(jitter_ns=500000))
    for name in ('window_move', 'full'):
        rects = workloads()[name]
        groups = [g for g in report['batches'] if g['workload'] == name]
        ordered = profiles(groups, report['uploads'], samples, rects)['whole'][0].latest_ns
        lines = [g['before_line'] for g in groups]
        runs = {}
        for height in (64, 96, 104, 112, 128, 256, 512, HEIGHT):
            for cadence in (0, MAX_RETRY):
                for shared in (False, True):
                    for key, guard in guards.items():
                        label = f"{height}-{'paced' if cadence else 'continuous'}-" \
                                f"{'shared' if shared else 'individual'}-{key}"
                        runs[label] = exercise(rects, height, ordered, cadence, lines, guard, shared)
        cases[name] = dict(lines=lines, ordered_ns=ordered, runs=runs)
    return dict(session=folder.name, release=release, workloads=cases,
                assumptions={k: asdict(g) for k, g in guards.items()},
                extra_per_call_ns=10000, simulated_pass_ns=MAX_RETRY,
                band_cost_measured=False, visibility_measured=False, fallback_synchronized=False,
                live_scheduling_allowed=False, native_presentation_allowed=False,
                mapping_allowed=False, native_retirement_allowed=False, native_vtd_allowed=False)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--release', required=True)
    parser.add_argument('session', type=Path)
    args = parser.parse_args()
    print(json.dumps(simulate(args.session, args.release), indent=2))
