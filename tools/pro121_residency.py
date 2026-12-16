"""Decode complete ten-second checkpoints from one Pro12,1 session directory."""
import argparse
import json
from pathlib import Path

from pro121_illumination import rows

STATES = ('core_c3', 'core_c6', 'core_c7', 'pkg_c2', 'pkg_c3', 'pkg_c6', 'pkg_c7')


def require(ok, reason):
    if not ok:
        raise ValueError(reason)


def interval(a, b):
    for p in (a, b):
        require(p['power_state'] == 2 and p['flags'] == 3 and p['energy_shift'] == 14
                and 0 <= p['energy'] < 2**32 and 0 <= p['monotonic_us'] - p['sample_us'] <= 3000000,
                'unsupported or stale power sample')
    dt = b['sample_us'] - a['sample_us']
    require(8000000 <= dt <= 12000000 and 8 <= b['samples'] - a['samples'] <= 12
            and a['rejected'] == b['rejected'], 'missing or rejected power samples')
    watts = ((b['energy'] - a['energy']) % 2**32) * 1e6 / (16384 * dt)
    m = b['mperf'] - a['mperf']
    require(m > 0 and 0 < a['nominal_mhz'] == b['nominal_mhz'] <= 6400, 'invalid reference')
    mhz = (b['aperf'] - a['aperf']) * a['nominal_mhz'] / m
    require(watts <= 100 and 0 < mhz <= 6000, 'counter discontinuity')
    return dict(package_W=round(watts, 3), cpu0_active_MHz=round(mhz))


def residency(a, b):
    require(a['valid'] == b['valid'] == 127 and a['rejected'] == b['rejected']
            and a['tsc_begin'] <= a['tsc_end'] < b['tsc_begin'] <= b['tsc_end'],
            'invalid residency sample')
    ticks = b['tsc_end'] - a['tsc_begin']
    delta = [b[k] - a[k] for k in STATES]
    require(min(delta) >= 0 and max(sum(delta[:3]), sum(delta[3:])) <= ticks,
            'invalid residency deltas')
    return {k: round(100 * n / ticks, 3) for k, n in zip(STATES, delta)}


def checkpoints(text, prefix, key, marker):
    result = {}
    for row in rows(text, prefix):
        if marker not in row:
            continue
        values = {k: int(v) for k, v in row.items()}
        require(all(0 <= v < 2**64 for v in values.values()), 'invalid counter')
        require(result.setdefault(values[key], values) == values, 'conflicting checkpoints')
    return result


def report(text, legacy=False):
    power = checkpoints(text, 'workspace-devices', 'monotonic_us', 'power_state')
    idle = checkpoints(text, 'workspace-idle', 'sample_us', 'valid')
    scheduler = checkpoints(text, 'workspace-scheduler', 'monotonic_us', 'idle_ticks')
    times = sorted(power)
    out = []
    for start, end in zip(times, times[1:]):
        a, b = power[start], power[end]
        if legacy and start not in scheduler:
            continue  # A rolling log can start mid-checkpoint.
        if (start == times[0] and a['samples'] == 1) or (end == times[-1] and end - start < 9000000):
            continue  # Boot baseline or short exit tail.
        require(9000000 <= end - start <= 11000000, 'missing checkpoint')
        data = interval(a, b)
        total = scheduler[end]['sampled_ticks'] - scheduler[start]['sampled_ticks']
        count = scheduler[end]['idle_ticks'] - scheduler[start]['idle_ticks']
        require(total > 0 and 0 <= count <= total, 'invalid scheduler samples')
        if not legacy:
            data['residency_pct'] = residency(idle[a['sample_us']], idle[b['sample_us']])
        out.append(dict(start_s=round(start / 1e6, 3), end_s=round(end / 1e6, 3),
                        scheduler_idle_pct=round(count * 100 / total, 2), **data))
    require(out, 'no complete intervals')
    return out


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('session', type=Path)
    parser.add_argument('--legacy', action='store_true', help='pre-residency logs, power only')
    args = parser.parse_args()
    try:
        logs = [args.session / name for name in ('boot.log', 'session-a.log', 'session-b.log', 'exit.log')]
        print(json.dumps(report('\n'.join(p.read_text(errors='replace') for p in logs), args.legacy), indent=2))
    except (KeyError, ValueError, OSError) as exc:
        parser.error(f'incomplete or invalid evidence: {exc}')
