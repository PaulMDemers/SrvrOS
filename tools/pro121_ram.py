"""Host-only front-buffer experiment. All times are simulated nanoseconds."""
import argparse
from collections import Counter
from dataclasses import asdict, dataclass, replace
import json
from pathlib import Path

from pro121_copy import measure
from pro121_exclusion import receipt
from pro121_regions import Guards, plan, profiles
from pro121_scanline import CLOCK, HEIGHT, LINE, VTOTAL, WIDTH, batch, workloads
from pro121_upload import native

MAX_AGE = 50_000
MAX_RETRY = 1_000_000


@dataclass(frozen=True)
class Sample:
    line: int
    stamp: int
    now: int
    generation: int
    coherent: bool = True


def opportunity(regions, sample, generation, guards, next_ns, retried):
    """A prediction can retain damage but can never authorize a later copy."""
    s = sample
    if (s.coherent is not True or any(type(x) is not int for x in
            (s.line, s.stamp, s.now, s.generation, generation, next_ns)) or
            not 0 <= s.line < VTOTAL or not 0 < generation == s.generation or
            s.stamp < 0 or not 0 <= s.now-s.stamp <= MAX_AGE):
        return 'invalid', None
    p = plan(regions, s.line, guards)
    if p is None:
        return 'no_window', None
    age = s.now-s.stamp
    if p['delay_ns'] <= age <= p['last_delay_ns']:
        return 'admit', p
    if not retried and 0 < next_ns <= MAX_RETRY:
        # Check both possible phases of the already scheduled next pass.
        step, rem = divmod((age+next_ns)*CLOCK, LINE)
        for delta in {step, step+bool(rem)}:
            q = plan(regions, (s.line+delta) % VTOTAL, guards)
            if not q or q['delay_ns'] or q['last_delay_ns'] < MAX_AGE:
                break
        else:
            return 'retry', None
    return 'miss', None


class Surface:
    """One byte per pixel labels its content. No hidden swap or rollback."""
    def __init__(self):
        self.front = bytearray(WIDTH*HEIGHT)
        self.back = self.front.copy()
        self.pending = []
        self.generation = 0
        self.retry_at = None
        self.repair = False

    def compose(self, rects, generation):
        if not rects or not self.generation < generation <= 255:
            raise ValueError('expected new content')
        for x, y, w, h in rects:
            batch([(x, y, w, h)])
            if x < 0 or y < 0 or x+w > WIDTH or y+h > HEIGHT:
                raise ValueError('invalid RAM extent')
        self.generation = generation
        for x, y, w, h in rects:
            for row in range(y, y+h):
                i = row*WIDTH+x
                self.back[i:i+w] = bytes([generation])*w
        self.pending.extend(rects)

    def copy(self, rect):
        x, y, w, h = rect
        for row in range(y, y+h):
            i = row*WIDTH+x
            self.front[i:i+w] = self.back[i:i+w]

    def finish(self):
        if self.front != self.back:
            raise ValueError('lost damage')
        self.pending.clear()
        self.retry_at = None
        self.repair = False

    def fallback(self, reason, fail=False):
        # Ordinary redraw of retained damage. Never count it as synchronized.
        for r in self.pending:
            if fail:
                self.repair = True
                return 'fallback_failed'
            self.copy(r)
        self.finish()
        return 'fallback_'+reason

    def present(self, s, rects, regions, starts, ordered, guards, next_ns=0,
                fail_at=None, completion_ns=0):
        if not self.pending:
            return 'empty'
        if self.repair:
            return self.fallback('repair')
        if self.pending != rects:
            return self.fallback('changed_damage')
        if (len(regions) != len(rects) or len(starts) != len(rects) or
                any(type(v) is not int or v < 0 for v in [*starts, ordered, completion_ns]) or
                starts[0] != 0 or sorted(starts) != starts or starts[-1] >= ordered or
                len({r.latest_ns for r in regions}) != 1):
            raise ValueError('invalid ordered trace')
        for rect, r in zip(rects, regions):
            b = batch([rect])
            if (b.top, b.bottom) != (r.top, r.bottom):
                raise ValueError('wrong region profile')
        action, p = opportunity(regions, s, self.generation, guards, next_ns,
                                self.retry_at is not None)
        if self.retry_at is not None and action != 'invalid' and s.stamp < self.retry_at:
            return self.fallback('stale_retry')
        if action == 'retry':
            self.retry_at = s.now+next_ns
            return 'retry'
        if action != 'admit':
            return self.fallback(action)

        # Check actual event times against the common target, independently
        # of the planner's predicted interval. Never grant an early second copy.
        age = s.now-s.stamp
        for i, (rect, r, start) in enumerate(zip(rects, regions, starts)):
            opening = ((p['target']-1)*VTOTAL+r.bottom+guards.trailing_lines)*LINE
            deadline = (p['target']*VTOTAL+r.top-guards.prefetch_lines)*LINE
            if (i == fail_at or start < r.earliest_ns or
                    s.line*LINE+(age+start)*CLOCK < opening or
                    (s.line+1)*LINE+(age+start+guards.completion_ns)*CLOCK >= deadline or
                    start >= r.latest_ns+guards.jitter_ns):
                self.repair = True
                return 'aborted'
            self.copy(rect)
        # The final ordering event can be late even after the last copy.
        # Do not pretend the old pixels can be recovered in this frame.
        for r in regions:
            deadline = (p['target']*VTOTAL+r.top-guards.prefetch_lines)*LINE
            if (ordered > r.latest_ns+guards.jitter_ns or completion_ns > guards.completion_ns or
                    (s.line+1)*LINE+(age+ordered+completion_ns)*CLOCK >= deadline):
                self.repair = True
                return 'overrun'
        self.finish()
        return 'scheduled'


def inject(rects, regions, starts, ordered, guards, sample):
    """Repeat an admitted trace with a failed upload and a late ordering event."""
    results = []
    for failure, expected in [(len(rects)-1, 'aborted'), (None, 'overrun')]:
        surface = Surface()
        surface.compose(rects, sample.generation)
        late = regions[0].latest_ns+guards.jitter_ns+1
        status = surface.present(sample, rects, regions, starts,
                                 late if failure is None else ordered, guards, fail_at=failure)
        if status != expected or surface.pending != rects or not surface.repair:
            raise ValueError('fault lost damage or falsely claimed completion')
        if surface.fallback('repair', fail=True) != 'fallback_failed' or surface.pending != rects:
            raise ValueError('failed fallback lost damage')
        if surface.fallback('repair') != 'fallback_repair' or surface.pending:
            raise ValueError('redraw failed')
        results.append(status)
    return results


def simulate(folder, release):
    report = native(folder, release)
    if report['unqualified'] or report['unknown_batches']:
        raise ValueError('unqualified observation')
    samples = measure(receipt(folder, release))['samples']
    cases = {}
    faults = Counter()
    margins = dict(example=Guards(), stress=Guards(jitter_ns=500000))
    for name, rects in workloads().items():
        groups = [g for g in report['batches'] if g['workload'] == name]
        regions = profiles(groups, report['uploads'], samples, rects)['separate']
        trials = []
        for g in groups:
            ps = [report['uploads'][i] for i in g['indices']]
            row = samples[g['n']]
            anchor = ps[0]['pre']['begin']
            starts = [(p['pre']['begin']-anchor)*1000 for p in ps]
            ordered = (row['start']+row['ordered']-anchor)*1000
            trial = dict(n=g['n'], line=g['before_line'])
            for mode, guards in margins.items():
                surface = Surface()
                surface.compose(rects, 1)
                s = Sample(g['before_line'], 0, 0, 1)
                args = rects, regions, starts, ordered, guards
                result = surface.present(s, *args, next_ns=MAX_RETRY)
                if result == 'retry':
                    if any(surface.front):
                        raise ValueError('retry modified pixels')
                    # Synthetic existing pass at 1 ms, sampled at mid-line initial phase.
                    line = (s.line+(LINE//2+MAX_RETRY*CLOCK)//LINE) % VTOTAL
                    s = Sample(line, MAX_RETRY, MAX_RETRY, 1)
                    result = 'retry_'+surface.present(s, *args)
                    missed = Surface()
                    missed.compose(rects, 1)
                    if (missed.present(Sample(g['before_line'], 0, 0, 1), *args,
                                       next_ns=MAX_RETRY) != 'retry' or
                            missed.present(replace(s, now=s.now+MAX_AGE+1), *args)
                            != 'fallback_invalid'):
                        raise ValueError('expired retry accepted')
                    faults['expired_retry'] += 1
                if result in ('scheduled', 'retry_scheduled'):
                    faults.update(inject(*args, s))
                if surface.pending or surface.front != surface.back:
                    raise ValueError('incomplete RAM presentation')
                trial[mode] = result
            trials.append(trial)
        cases[name] = dict(trials=trials, **{m: dict(Counter(t[m] for t in trials))
                                             for m in ('example', 'stress')})
    return dict(session=folder.name, release=release, matched=report['matched'],
                workloads=cases, simulated_retry_ns=MAX_RETRY, fallback_synchronized=False,
                assumptions={k: asdict(v) for k, v in margins.items()},
                injected_faults=dict(faults), measured_cost_bounds=False,
                native_presentation_allowed=False,
                visibility_measured=False, live_scheduling_allowed=False, mapping_allowed=False,
                native_retirement_allowed=False, native_vtd_allowed=False)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--release', required=True)
    parser.add_argument('session', type=Path)
    args = parser.parse_args()
    print(json.dumps(simulate(args.session, args.release), indent=2))
