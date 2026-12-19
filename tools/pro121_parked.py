"""Replay a parked Pro12,1 power window from its cumulative USB receipts."""
import json
from pathlib import Path
import re

from pro121_efi_report import FILES, verify

NAMES = ('core0_c3', 'core0_c6', 'core0_c7', 'package_c2', 'package_c3', 'package_c6', 'package_c7')


def require(value, reason):
    if not value:
        raise ValueError(reason)


def measure(lines, synthetic=False):
    header = f'pro121-residency: v=1 synthetic={int(synthetic)} samples=10 parked=1 shift=14 mask=127 writes=0'
    require(len(lines) == 11 and lines[-1] == header, 'missing or refused parked sample')
    points = []
    for i, line in enumerate(lines[:-1]):
        require(re.fullmatch(r'pro121-idle:( [0-9]{1,20}){18}', line), 'malformed idle point')
        p = list(map(int, line.split()[1:]))
        require(max(p) < 2**64 and p[0] == i and p[3] < 2**32 and p[4] == 0x408 and p[5],
                'invalid counter, ordering or policy')
        require(0 <= p[6]-p[7] <= 1 and 0 <= p[10]-p[9] <= 2700000, 'invalid HLT or TSC bracket')
        points.append(p)
    intervals = []
    energy = 0
    for a, b in zip(points, points[1:]):
        dt = b[1]-a[1]
        ticks = b[2]-a[2]
        require(3500000 <= dt <= 4500000 and 400 <= ticks <= 410 and
                (synthetic or abs(dt-ticks*10000) <= 100000), 'tick or PM clock discontinuity')
        require(a[5] == b[5] and b[6] > a[6] and b[7] > a[7] and b[8] >= a[8],
                'idle worker did not run or audit reset')
        tsc = b[10]-a[9]
        require(b[9] > a[10] and 2650*dt <= tsc <= 2750*dt, 'TSC rate')
        delta = [y-x for x, y in zip(a[11:], b[11:])]
        require(min(delta) >= 0 and max(sum(delta[:3]), sum(delta[3:])) <= tsc, 'residency discontinuity')
        de = (b[3]-a[3]) % 2**32
        watts = de*1e6/(16384*dt)
        require(0 < watts <= 100, 'energy discontinuity')
        energy += de
        intervals.append(round(watts, 5))
    a, b = points[0], points[-1]
    tsc = b[10]-a[9]
    seconds = (b[1]-a[1])/1e6
    require(35 <= seconds <= 37, 'duration')
    require(max(sum(b[j]-a[j] for j in group) for group in (range(11,14),range(14,18))) <= tsc,
            'aggregate residency overflow')
    return dict(synthetic=synthetic, seconds=seconds, ticks=b[2]-a[2], enters=b[6]-a[6],
                returns=b[7]-a[7], ready=b[8]-a[8], package_j=energy/16384,
                package_W=round(energy/16384/seconds, 5), interval_W=intervals,
                residency_pct={k:round(100*(b[i]-a[i])/tsc, 6) for i,k in enumerate(NAMES,11)})


def replay(session, logs, release, synthetic=False):
    status = verify(session, logs, release, synthetic=synthetic, park=True, residency=True)
    def rows(name):
        return [s for s in logs[name].decode().splitlines()
                if s.startswith(('pro121-idle:', 'pro121-residency:'))]
    lines = rows('boot.log')
    require(lines == rows('exit.log'), 'late measurement')
    if status != 'consistent':
        require(lines == [f'pro121-residency: v=1 synthetic={int(synthetic)} samples=0 parked=0 shift=14 mask=127 writes=0'],
                'measurement without ownership')
        return dict(status=status)
    return dict(status=status, **measure(lines, synthetic))


if __name__ == '__main__':
    import argparse
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('session', type=Path)
    parser.add_argument('release')
    args = parser.parse_args()
    result = replay(args.session.name,{k:(args.session/k).read_bytes() for k in FILES},args.release)
    print(json.dumps(result,indent=2))
    if result['status'] != 'consistent':
        raise SystemExit(1)
