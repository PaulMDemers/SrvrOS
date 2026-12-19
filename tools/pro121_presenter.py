"""Offline Pro presentation queue. Absolute virtual events, no real timers or I/O."""
import argparse
from dataclasses import asdict, dataclass
import json
from pathlib import Path

from pro121_band_trace import layout, native
from pro121_ram import Surface
from pro121_regions import Guards
from pro121_scanline import CLOCK, LINE, VTOTAL, batch, workloads


@dataclass(frozen=True)
class Strip:
    pieces: tuple
    cost_ns: int


@dataclass(frozen=True)
class Slot:
    release_ns: int
    latest_start_ns: int
    finish_ns: int
    deadline_ns: int


@dataclass(frozen=True)
class Schedule:
    target: int
    slots: tuple


def schedule(strips, line, guards, shared=False, *, reserve=None):
    """Reserve every callback before admitting a frozen generation.

    Each absolute release includes one independent dispatch allowance in
    its reservation. A fast copy never advances the next release. The
    target is relative to the scan containing the initial line sample.
    An optional reservation policy may postpone a whole slot or veto it.
    """
    if not strips or type(line) is not int or not 0 <= line < VTOTAL:
        raise ValueError('missing damage or invalid phase')
    if any(type(b.cost_ns) is not int or b.cost_ns <= 0 for b in strips):
        raise ValueError('invalid duration')
    extents = [batch(b.pieces) for b in strips]
    for target in range(3):
        slots = []
        finish = 0
        # Strictly less than a nominal turn from the sample, including
        # initial delay, all dispatch costs and visibility allowance.
        limit = (VTOTAL*LINE-1)//CLOCK - guards.completion_ns
        for strip, extent in zip(strips, extents):
            opening = (target-1)*VTOTAL+extent.bottom+guards.trailing_lines-line
            closing = target*VTOTAL+extent.top-guards.prefetch_lines-line-1
            release = max(finish, (opening*LINE+CLOCK-1)//CLOCK)
            if reserve is not None:
                moved = reserve(release, guards.jitter_ns+strip.cost_ns)
                if moved is None:
                    break
                if type(moved) is not int or moved < release:
                    raise ValueError('reservation advanced a release')
                release = moved
            latest = release+guards.jitter_ns
            finish = latest+strip.cost_ns
            deadline = min(limit, (closing*LINE-1)//CLOCK-guards.completion_ns)
            if finish > deadline:
                break
            slots.append(Slot(release, latest, finish, deadline))
            if shared:
                limit = deadline
        else:
            return Schedule(target, tuple(slots))
    return None


class Presenter:
    """One immutable job. A missed callback never releases a later strip."""
    def __init__(self, surface, strips, line, guards, shared=False, *, reserve=None):
        self.surface = surface
        self.generation = surface.generation
        self.strips = tuple(strips)
        self.damage = tuple(surface.pending)
        for name in ('window_move', 'full'):
            if self.damage == tuple(workloads()[name]):
                break
        else:
            raise ValueError('unsupported pending damage')
        expected = [pieces for kind, pieces in layout() if kind == name]
        if (surface.repair or surface.retry_at is not None or
                [s.pieces for s in self.strips] != expected):
            raise ValueError('unavailable surface or mismatched timing profile')
        self.plan = schedule(self.strips, line, guards, shared, reserve=reserve)
        self.index = 0
        self.state = 'queued' if self.plan else 'no_window'

    def dispatch(self, now, cost):
        if self.state != 'queued':
            raise ValueError('no pending callback')
        if type(now) is not int or now < 0 or type(cost) is not int or cost <= 0:
            raise ValueError('invalid event')
        slot = self.plan.slots[self.index]
        if now < slot.release_ns:
            return 'early'
        ram = self.surface
        if (ram.repair or ram.generation != self.generation or
                tuple(ram.pending) != self.damage):
            self.state = 'superseded'
        elif now > slot.latest_start_ns:
            self.state = 'late'
        else:
            for piece in self.strips[self.index].pieces:
                ram.copy(piece)
            self.index += 1
            if now+cost > slot.finish_ns:
                self.state = 'overrun'
            elif self.index == len(self.strips):
                ram.finish()
                self.state = 'scheduled'
        if ram.pending and self.index and self.state not in ('queued', 'scheduled'):
            ram.repair = True
        return self.state


def profiles(report, name):
    rows = [[s for s in report['samples'] if s['workload'] == name and s['run'] == run]
            for run in range(2)]
    strips = []
    for a, b in zip(*rows, strict=True):
        if a['rects'] != b['rects']:
            raise ValueError('geometry changed between bursts')
        # Charge all CPU work through ordering, plus timestamp rounding.
        strips.append(Strip(a['rects'], (max(a['ordered'], b['ordered'])+1)*1000))
    return strips, rows


def replay(report, name, strips, rows, guards, shared):
    immediate = delayed = 0
    for line in range(VTOTAL):
        plan = schedule(strips, line, guards, shared)
        if plan:
            if plan.slots[0].release_ns:
                delayed += 1
            else:
                immediate += 1
    trials = []
    for run in rows:
        # Reuse only the first pre-stamp as a phase. Later native stamps
        # belong to the ordinary desktop loop, not this virtual schedule.
        line = report['uploads'][run[0]['indices'][0]]['pre']['line']
        ram = Surface()
        ram.compose(workloads()[name], 1)
        job = Presenter(ram, strips, line, guards, shared)
        trial = dict(line=line)
        if job.plan:
            for slot, row in zip(job.plan.slots, run, strict=True):
                job.dispatch(slot.latest_start_ns, row['ordered']*1000)
            if job.state != 'scheduled':
                raise ValueError('replay exceeded preflight')
            trial.update(target=job.plan.target, slots=list(map(asdict, job.plan.slots)),
                         reserved_ns=job.plan.slots[-1].finish_ns+guards.completion_ns)
        else:
            ram.fallback('no_window')
        trial.update(outcome=job.state)
        trials.append(trial)
    return dict(immediate=immediate, delayed=delayed, rejected=VTOTAL-immediate-delayed,
                trials=trials)


def simulate(folder, release):
    report = native(folder, release)
    if report['unqualified'] or report['matched'] != 66:
        raise ValueError('incomplete scanline evidence')
    scenarios = dict(example=Guards(), stress=Guards(jitter_ns=500000),
                     ready_max=Guards(jitter_ns=report['longest_ready_us']*1000))
    cases = {}
    for name in ('window_move', 'full'):
        strips, rows = profiles(report, name)
        cases[name] = dict(desktop=report['cases'][name],
                           ordered_budget_ns=[s.cost_ns for s in strips],
                           scenarios={key: {mode: replay(report, name, strips, rows, guard, shared)
                                            for mode, shared in [('individual', False), ('shared', True)]}
                                      for key, guard in scenarios.items()})
    return dict(session=folder.name, release=release, cases=cases,
                assumptions={k: asdict(g) for k, g in scenarios.items()},
                measured_dispatch_bound=False, visibility_measured=False,
                live_scheduling_allowed=False, native_presentation_allowed=False,
                native_retirement_allowed=False, native_vtd_allowed=False, mapping_allowed=False)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--release', required=True)
    parser.add_argument('session', type=Path)
    args = parser.parse_args()
    print(json.dumps(simulate(args.session, args.release), indent=2))
