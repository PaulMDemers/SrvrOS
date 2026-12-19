"""Verify the secondary-only C3 exchange. Never sum sibling core counters."""
import re
from pro121_efi_report import verify


def check(lines, synthetic):
    expected = [f'pro121-c3-peer: id={i} armed=32 done=32 waits=32 early=0 '
                f'before={0 if synthetic else 1032} after={0 if synthetic else 1032}'
                for i in (1, 2, 3)]
    expected.append(f'pro121-c3: v=1 synthetic={int(synthetic)} bsp=active hint=16 '
                    'hold_us=3000 rounds=32 fault=0 policy_writes=0')
    if len(lines) != 36 or lines[32:] != expected:
        raise ValueError('incomplete peer trial, early wake, drift or cancellation')
    totals = [0]*9
    times = []
    for i, line in enumerate(lines[:32], 1):
        if not re.fullmatch(r'pro121-c3-row:( [0-9]{1,20}){11}', line):
            raise ValueError('malformed round')
        seq, elapsed, *values = map(int, line.split()[1:])
        if seq != i or not 3000 <= elapsed <= 20000:
            raise ValueError('round order or deadline')
        if synthetic:
            if any(values):
                raise ValueError('hardware data in simulation')
        else:
            for index in (0, 3, 5, 7):
                tsc = values[index]
                if not 7800000 <= tsc <= (elapsed+10)*2800 or values[index+1] > tsc:
                    raise ValueError('invalid core bracket')
            if values[2] > values[0]:
                raise ValueError('invalid package bracket')
        times.append(elapsed)
        totals = [a+b for a,b in zip(totals,values)]
    result = dict(synthetic=synthetic, rounds=len(times), max_us=max(times), min_us=min(times))
    if not synthetic:
        result['c3_percent'] = {name: round(100*totals[n]/totals[t], 5)
                                for name,n,t in [('bsp_core0',1,0), ('package',2,0),
                                                 ('ap1_core0',4,3), ('ap2_core1',6,5),
                                                 ('ap3_core1',8,7)]}
    return result


def replay(session, logs, release, synthetic=False):
    status = verify(session, logs, release, synthetic=synthetic, park=True, peer=True)

    def rows(name):
        return [s for s in logs[name].decode().splitlines() if s.startswith('pro121-c3')]

    lines = rows('boot.log')
    if lines != rows('exit.log') or (status != 'consistent' and lines):
        raise ValueError('late or unauthorized C3 records')
    if status != 'consistent':
        return dict(status=status)
    return dict(status=status, **check(lines, synthetic))
