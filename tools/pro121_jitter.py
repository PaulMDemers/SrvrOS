"""Offline sensitivity study for the Pro shared deadline queue, times in ns."""
import argparse
from collections import Counter
import json
from pathlib import Path

from pro121_band_trace import native as bands
from pro121_deadline import HZ, TICK_NS, TickGuard, VirtualCPU, coverage
from pro121_presenter import profiles, schedule
from pro121_regions import Guards
from pro121_timer import native as timers

# No tick-service measurements exist. Rotate synthetic costs independently
# of each ordered sequence of wake-to-userspace observations.
TICKS_US = (20, 50, 100, 200)
MARGINS_US = ((74, 50), (260, 200), (263, 200), (264, 200),
              (300, 100), (300, 150), (300, 200),
              (300, 250), (500, 250))
PHASES_US = (0, 50, 100, 200, 250, 1000, 3000, 5000, 7000, 9000, 9950, 9999)


def delays(report):
    groups = {}
    for load in ('idle', 'active'):
        rows = [r for r in report['samples'] if r['load'] == load]
        if (len(rows) != 24 or any('resume_us' not in r or
                r['fire']-r['wake'] != r['ready']+r['resume_us'] for r in rows)):
            raise ValueError('ambiguous dispatch trace')
        groups[load] = tuple((r['fire']-r['wake'])*1000 for r in rows)
    return groups


def rotate(values, start):
    return values[start:]+values[:start]


def execute(plan, phase, costs, jitter, tick_costs):
    """Timing-only sweep. The full presenter is checked separately in RAM."""
    cpu = VirtualCPU(tick_costs)
    # Include service at phase zero, even for a release inside that tick.
    origin = TICK_NS+phase
    copied = 0
    slack = None
    result = 'scheduled'
    for i, (slot, cost) in enumerate(zip(plan.slots, costs, strict=True)):
        timing = cpu.execute(origin, slot, jitter[i % len(jitter)], cost)
        if timing is None:
            result = 'late'
            break
        begin, duration = timing
        if not slot.release_ns <= begin <= slot.latest_start_ns:
            raise ValueError('dispatch outside reservation')
        copied += 1
        remaining = min(slot.latest_start_ns-begin, slot.finish_ns-begin-duration)
        slack = remaining if slack is None else min(slack, remaining)
        if remaining < 0:
            result = 'overrun'
            break
    q = cpu.q
    q.restore()
    cpu.advance(q.at(5*TICK_NS))
    expected = list(range(1, 6))
    if (q.missed or q.usb_eligible != expected or q.network != expected or
            [(n, at) for n, at, _ in q.services] != [(n, n*(HZ//100)) for n in expected]
            or q.comparator != 6*(HZ//100) or q.pending or q.ready):
        raise ValueError('system tick drift or residual work')
    return result, copied, slack


def sweep(inputs, traces, margin_us, guard_us, ticks_us=TICKS_US):
    guard = Guards(jitter_ns=margin_us*1000)
    ticks = tuple(t*1000 for t in ticks_us)
    totals = Counter(admitted=0, rejected=0, scheduled=0, late=0, overrun=0, after_write=0)
    cases = {}
    min_slack = None
    for name, strips, line, costs in inputs:
        for mode in ('individual', 'shared'):
            case = cases.setdefault(name+'_'+mode, Counter())
            for offset in PHASES_US:
                phase = offset*1000
                plan = schedule(strips, line, guard, mode == 'shared',
                                reserve=TickGuard(phase, guard_us*1000))
                if not plan:
                    case['rejected'] += 1
                    totals['rejected'] += 1
                    continue
                case['admitted'] += 1
                totals['admitted'] += 1
                for load, delays_ns in traces.items():
                    for pos in range(len(delays_ns)):
                        jitter = rotate(delays_ns, pos)
                        for shift in range(len(ticks)):
                            status, count, slack = execute(plan, phase, costs, jitter,
                                                           rotate(ticks, shift))
                            totals[status] += 1
                            case[load+'_'+status] += 1
                            if status == 'scheduled':
                                min_slack = slack if min_slack is None else min(min_slack, slack)
                            elif count:
                                totals['after_write'] += 1
    return dict(dispatch_us=margin_us, tick_guard_us=guard_us, tick_costs_us=ticks_us,
                geometries=dict(cases), totals=dict(totals), min_success_slack_ns=min_slack)


def simulate(band_folder, timer_folder):
    b = bands(band_folder, '6bfd42390cbe7382')
    t = timers(timer_folder, '1760ac0a1e8aad7f')
    if b['unqualified'] or t['unqualified'] or b['matched'] != 66:
        raise ValueError('unqualified observations')
    traces = delays(t)
    inputs = []
    by_name = {}
    for name in ('window_move', 'full'):
        strips, runs = profiles(b, name)
        by_name[name] = strips
        for run in runs:
            line = b['uploads'][run[0]['indices'][0]]['pre']['line']
            inputs.append((name, strips, line, [r['ordered']*1000 for r in run]))
    phase_ns = [p*1000 for p in PHASES_US]
    admissions = {}
    for d, g in ((74, 50), (264, 200), (300, 250), (500, 250)):
        admissions[f'{d}/{g}'] = {
            name+'_'+mode: dict(admitted=0, no_window=0, tick_conflict=0) |
            coverage(strips, phase_ns, mode == 'shared', dispatch_ns=d*1000, tick_ns=g*1000)
            for name, strips in by_name.items() for mode in ('individual', 'shared')}
    # Faults outside the candidate envelope. Preserve the other variable.
    slow = dict(traces)
    slow['active'] = (500000,)+slow['active'][1:]
    return dict(band_session=b['session'], timer_session=t['session'],
                dispatch_proxy_us={k: [v//1000 for v in seq] for k, seq in traces.items()},
                phases_us=PHASES_US, coverage=admissions,
                profiles=[sweep(inputs, traces, d, g) for d, g in MARGINS_US],
                stress=dict(tick_spike=sweep(inputs, traces, 300, 250, (20, 50, 100, 350)),
                            dispatch_spike=sweep(inputs, slow, 300, 250)),
                native_bounds_established=False, tick_cost_measured=False,
                hardware_timer_changed=False, visibility_measured=False,
                live_scheduling_allowed=False, native_retirement_allowed=False,
                native_vtd_allowed=False, mapping_allowed=False)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('band_session', type=Path)
    parser.add_argument('timer_session', type=Path)
    args = parser.parse_args()
    print(json.dumps(simulate(args.band_session, args.timer_session), indent=2))
