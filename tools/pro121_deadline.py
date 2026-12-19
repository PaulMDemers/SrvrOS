"""Host-only TSC deadline arbitration. Integer virtual cycles, no hardware access."""
import argparse
from collections import Counter
from dataclasses import dataclass
import json
from pathlib import Path

from pro121_band_trace import native
from pro121_presenter import Presenter, profiles, schedule
from pro121_ram import Surface
from pro121_regions import Guards
from pro121_scanline import VTOTAL, workloads

NS = 1_000_000_000
HZ = 2_700_000_000
TICK_NS = NS//100
MAX = (1 << 64)-1


def number(value, minimum=0):
    if type(value) is not int or not minimum <= value <= MAX:
        raise ValueError('invalid virtual time')
    return value


@dataclass(frozen=True)
class TickGuard:
    """First clear interval relative to the initial scanline timestamp.

    The tick phase and service allowance are fixed before admission.
    No access to actual dispatch times, copy durations or tick cost.
    """
    phase_ns: int
    service_ns: int = 50000

    def __post_init__(self):
        if number(self.phase_ns) >= TICK_NS or number(self.service_ns) >= TICK_NS:
            raise ValueError('invalid tick phase or service allowance')

    def __call__(self, release, duration):
        # A tie goes to the tick, so a copy must finish strictly before it.
        # All gaps have the same size. Only this gap and the next can matter.
        if number(duration, 1) >= TICK_NS-self.service_ns:
            return None
        absolute = self.phase_ns+number(release)
        tick = absolute-absolute % TICK_NS
        candidate = max(absolute, tick+self.service_ns)
        if candidate+duration >= tick+TICK_NS:
            candidate = tick+TICK_NS+self.service_ns
        return candidate-self.phase_ns


@dataclass(frozen=True)
class Ticket:
    serial: int
    due: int
    latest: int


class Queue:
    """One periodic stream and at most one outstanding band of a serial job.

    Deadlines are relative to an epoch on a system tick. Interrupts have
    no identity. Re-evaluate due work even for a stale interrupt. Only
    deferred work carries a cancellation token.
    """
    def __init__(self, hz=HZ, epoch=0):
        self.hz = number(hz, NS)
        self.epoch = self.now = number(epoch)
        self.ticks = self.missed = self.serial = 0
        self.pending = self.ready = None
        self.mode = 'shared'
        self.services = []
        self.network = []
        self.usb_due = 1
        self.usb_eligible = []
        self.next_tick = self.at(TICK_NS)

    def at(self, ns):
        return number(self.epoch+(number(ns)*self.hz+NS-1)//NS)

    @property
    def comparator(self):
        return min(self.next_tick, self.pending.due) if self.pending else self.next_tick

    def arm(self, due_ns, latest_ns):
        if self.mode != 'shared' or self.pending or self.ready:
            raise ValueError('presentation unavailable')
        due = self.at(due_ns)
        latest = number(self.epoch+number(latest_ns)*self.hz//NS)
        if due > latest or self.now > latest:
            raise ValueError('empty or expired window')
        self.serial += 1
        ticket = Ticket(self.serial, due, latest)
        if due <= self.now and self.now < self.next_tick:
            self.ready = ticket  # Already due, no zero or past comparator.
        else:
            self.pending = ticket
        return ticket

    def cancel(self, ticket):
        if ticket is not None and (ticket is self.pending or ticket is self.ready):
            self.pending = self.ready = None
            return True
        return False

    def restore(self):
        """Drop callbacks and retain the original phase in tick-only mode."""
        self.pending = self.ready = None
        self.mode = 'tick_only'

    def interrupt(self, now, user=False):
        self.now = number(now, self.now)
        if now >= self.next_tick:
            # Account elapsed periods in O(1). Never synthesize historical
            # input polls, network service or context switches.
            elapsed = (now-self.epoch)*100//self.hz
            following = self.at((elapsed+1)*TICK_NS)
            lost = elapsed-self.ticks-1
            self.ticks = elapsed
            self.missed += lost
            self.next_tick = following
            self.services.append((elapsed, now, 'user' if user else 'kernel'))
            self.network.append(elapsed)
            # Model an idle input worker waiting for timer_ticks()+1.
            # Record eligibility only, never run an actual controller poll.
            if elapsed >= self.usb_due:
                self.usb_eligible.append(elapsed)
                self.usb_due = elapsed+1
            if lost:
                self.restore()
        if self.pending and now >= self.pending.due:
            self.ready, self.pending = self.pending, None
        return self.ready

    def take(self, ticket, now):
        """Claim outside the interrupt. Tick work must already be serviced."""
        self.now = number(now, self.now)
        if ticket is None or self.ready is not ticket or now >= self.next_tick:
            return False
        self.ready = None
        return now <= ticket.latest


class VirtualCPU:
    """Dispatch and RAM copies are interruptible. Tick work has priority."""
    def __init__(self, tick_cost_ns):
        self.q = Queue()
        # A sequence is indexed by logical tick, never by presentation IRQ.
        self.costs = (tuple(self.q.at(v) for v in tick_cost_ns)
                      if isinstance(tick_cost_ns, tuple) else (self.q.at(tick_cost_ns),))
        if not self.costs or max(self.costs) >= self.q.next_tick:
            raise ValueError('tick overload')

    def advance(self, until, work=False):
        q = self.q
        while q.comparator <= until:
            at = max(q.comparator, q.now)
            tick = at >= q.next_tick
            q.interrupt(at, user=work)
            if tick:
                cost = self.costs[(q.ticks-1) % len(self.costs)]
                q.now += cost
                if work:
                    until += cost
        q.now = max(q.now, until)

    def execute(self, origin_ns, slot, dispatch_ns, copy_ns):
        """Service one virtual reservation, including tick preemption."""
        q = self.q
        start = q.at(origin_ns)
        latest = origin_ns+slot.latest_start_ns
        if q.now > q.epoch+latest*q.hz//NS:
            return None
        ticket = q.arm(origin_ns+slot.release_ns, latest)
        self.advance(ticket.due)
        self.spend(dispatch_ns)
        if not q.take(ticket, q.now):
            return None
        offset = (q.now-start)*NS//q.hz
        self.spend(copy_ns)
        finish = ((q.now-start)*NS+q.hz-1)//q.hz
        return offset, finish-offset

    def spend(self, ns):
        self.advance(self.q.now+self.q.at(ns), work=True)


def trial(name, strips, costs, line, phase_ns, dispatch_ns, tick_cost_ns, shared, *, predict=False):
    cpu = VirtualCPU(tick_cost_ns)
    q = cpu.q
    ram = Surface()
    ram.compose(workloads()[name], 1)
    guards = Guards(jitter_ns=74000)
    reserve = TickGuard(phase_ns) if predict else None
    job = Presenter(ram, strips, line, guards, shared, reserve=reserve)
    start = q.at(phase_ns)
    cpu.advance(start)
    result = job.state
    if predict and not job.plan and schedule(strips, line, guards, shared):
        result = 'tick_conflict'
    if job.plan:
        for slot, cost in zip(job.plan.slots, costs, strict=True):
            timing = cpu.execute(phase_ns, slot, dispatch_ns, cost)
            if timing is None:
                result = 'late'
                break
            result = job.dispatch(*timing)
            if result != 'queued':
                break
    if result != 'scheduled':
        if job.index:
            ram.repair = True
        ram.fallback(result)
    if ram.pending or ram.front != ram.back:
        raise ValueError('incomplete RAM recovery')
    q.restore()
    cpu.advance(q.at(4*TICK_NS))
    # Compare event times to an independent periodic clock. A service
    # represents one tick, network call, preemption and USB poll opportunity.
    expected = [(n, n*27_000_000) for n in range(1, 5)]
    if ([(n, at) for n, at, _ in q.services] != expected or q.missed or
            q.network != [1, 2, 3, 4] or q.usb_eligible != [1, 2, 3, 4] or
            q.comparator != 135_000_000 or q.mode != 'tick_only'):
        raise ValueError('system service drift')
    return result, job.index


def coverage(strips, phases, shared, *, dispatch_ns=74000, tick_ns=50000):
    """Admission tradeoffs over all initial scanlines, independent of actual costs."""
    guards = Guards(jitter_ns=dispatch_ns)
    counts = Counter()
    max_added = 0
    for line in range(VTOTAL):
        base = schedule(strips, line, guards, shared)
        if not base:
            counts['no_window'] += len(phases)
            continue
        for phase in phases:
            plan = schedule(strips, line, guards, shared, reserve=TickGuard(phase, tick_ns))
            if not plan:
                counts['tick_conflict'] += 1
                continue
            added = plan.slots[-1].finish_ns-base.slots[-1].finish_ns
            if added < 0 or plan.target < base.target:
                raise ValueError('reservation unexpectedly advanced a job')
            counts['admitted'] += 1
            counts['later_target'] += plan.target != base.target
            counts['later_finish'] += added > 0
            max_added = max(max_added, added)
    return dict(combinations=VTOTAL*len(phases), max_added_ns=max_added, **counts)


def simulate(folder, release, *, predict=False):
    report = native(folder, release)
    if report['unqualified'] or report['matched'] != 66:
        raise ValueError('unqualified timing evidence')
    phases = [i*1000000 for i in range(10)]+[TICK_NS-1000, TICK_NS-50000]
    scenarios = {'ideal': (0, 0), 'moderate': (50000, 20000),
                 'collision': (50000, 50000), 'slow_dispatch': (260000, 20000)}
    cases = {}
    for name in ('window_move', 'full'):
        strips, runs = profiles(report, name)
        cases[name] = {}
        for shared in (False, True):
            summaries = {}
            for key, (latency, overhead) in scenarios.items():
                counts = Counter()
                partial = 0
                for rows in runs:
                    line = report['uploads'][rows[0]['indices'][0]]['pre']['line']
                    costs = [row['ordered']*1000 for row in rows]
                    for phase in phases:
                        result, copied = trial(name, strips, costs, line, phase,
                                               latency, overhead, shared, predict=predict)
                        counts[result] += 1
                        partial += 0 < copied < len(strips)
                summaries[key] = dict(dispatch_ns=latency, tick_service_ns=overhead,
                                      outcomes=dict(counts), partial_repairs=partial)
            cases[name]['shared' if shared else 'individual'] = summaries
    report_out = dict(session=folder.name, release=release, virtual_tsc_hz=HZ, tick_hz=100,
                phases_ns=phases, reserved_dispatch_ns=74000, cases=cases,
                checked_ticks_per_trial=4, native_timer_changed=False,
                live_scheduling_allowed=False, native_retirement_allowed=False,
                native_vtd_allowed=False, mapping_allowed=False, visibility_measured=False)
    if predict:
        report_out['reserved_tick_ns'] = TickGuard(0).service_ns
        report_out['coverage'] = {}
        for name in cases:
            strips, _ = profiles(report, name)
            report_out['coverage'][name] = {
                mode: coverage(strips, phases, shared)
                for mode, shared in [('individual', False), ('shared', True)]}
    return report_out


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--release', required=True)
    parser.add_argument('session', type=Path)
    parser.add_argument('--predict', action='store_true',
                        help='reserve system tick service before scheduling any copies')
    args = parser.parse_args()
    print(json.dumps(simulate(args.session, args.release, predict=args.predict), indent=2))
