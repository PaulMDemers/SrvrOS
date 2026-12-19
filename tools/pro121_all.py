"""Replay the Pro all-core trial. Each sibling observes the same core counter."""
import re
from pro121_cpu_wake import _replay


def check(rows, synthetic):
    count = 5 if synthetic else 4
    if len(rows) != count + 1:
        raise ValueError('incomplete all-core sequence')
    receipt = re.fullmatch(
        rf'pro121-all: synthetic={int(synthetic)} period=([0-9]+) proof=([0-9]+) '
        rf'rtc={count+2} timer=5 rounds={count} fault=0 restored=1 pass=1', rows[-1])
    scale = 10 if synthetic else 1
    if (not receipt or not 58000*scale <= int(receipt[1]) <= 67000*scale
            or not 990000 <= int(receipt[2]) <= 1010000):
        raise ValueError('invalid proof, deliveries or restoration')
    totals = [0]*12
    waits, backup = [], None
    for seq, line in enumerate(rows[:-1], 1):
        if not re.fullmatch(r'pro121-all-row:( [0-9]+){18}', line):
            raise ValueError('malformed all-core row')
        n, age, us, irr, gap, finish, *data = map(int, line.split()[1:])
        if (n != seq or not 984000 <= age <= 986000 or not us <= finish <= 20000
                or not 990000 <= gap <= 1010000):
            raise ValueError('sequence, alignment or release failure')
        if seq == 5:
            if irr != 2 or not 13000 <= us <= 18000 or gap != age+us or not 997000 <= gap <= 1003000:
                raise ValueError('VM backup did not release all peers')
            backup = us
        elif irr != 1 or not 9000 <= us <= 11000 or gap <= age+us:
            raise ValueError('missing or ambiguous primary wake')
        else:
            waits.append(us)
        if synthetic:
            if any(data):
                raise ValueError('unexpected VM counters')
            continue
        t = data[0]
        if (not 2500*us <= t <= 2900*us or sum(data[8:]) > t or
                any(not t <= data[i] <= 54000000 or data[i+1] > data[i] for i in range(0, 8, 2))):
            raise ValueError('invalid residency bracket')
        totals = [a+b for a, b in zip(totals, data)]
    residency = None
    if not synthetic:
        residency = {f'core{i//4}_apic{i//2}_c3': round(100*totals[i+1]/totals[i], 5)
                     for i in range(0, 8, 2)}
        residency.update({f'package_c{state}': round(100*ticks/totals[0], 5)
                          for state, ticks in zip((2, 3, 6, 7), totals[8:])})
    return dict(synthetic=synthetic, timer_us=waits, fallback_control_us=backup,
                residency_pct=residency, rtc_edges=count+2)


def replay(session, logs, release, *, synthetic=False):
    return _replay(session, logs, release, synthetic, 'all4', check)
