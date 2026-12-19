"""Validate the isolated CPU0 timer and APIC 2 store in one EFI session."""
import re
from pro121_efi_report import verify


def check(rows, synthetic):
    if len(rows) != 4:
        raise ValueError('incomplete wake sequence')
    result = {}
    for cmd, line in enumerate(rows[:3], 33):
        pending, fired = int(cmd == 35), int(cmd == 34)
        match = re.fullmatch(
            rf'pro121-cpu-wake-row: cmd={cmd} elapsed=([0-9]+) pending={pending} '
            rf'fired={fired} finish=([0-9]+) irq={cmd-32}', line)
        if not match:
            raise ValueError('ambiguous wake or missing delivery')
        elapsed, guard = map(int, match.groups())
        lo, hi = [(0, 0), (2000, 4000), (9000, 11000)][cmd-33]
        low, high = (9000, 12000) if cmd == 34 else (14500, 18000)
        if not lo <= elapsed <= hi or not low <= guard <= high:
            raise ValueError('wake outside timing window')
        if cmd == 33:
            result['dry_us'] = guard
        elif cmd == 34:
            result['store_us'] = elapsed
        else:
            result.update(timer_us=elapsed, backup_us=guard)
    return dict(**summary(rows[-1], synthetic), **result)


def summary(line, synthetic):
    match = re.fullmatch(rf'pro121-cpu-wake: synthetic={int(synthetic)} period=([0-9]+) '
                         'restored=1 pass=1', line)
    scale = 10 if synthetic else 1
    if not match or not 58000*scale <= int(match[1]) <= 67000*scale:
        raise ValueError('timer calibration or restore failed')
    return dict(synthetic=synthetic, period=int(match[1]))


def check_cycles(rows, synthetic):
    if len(rows) != 34:
        raise ValueError('expected dry proof and 32 wakes')
    times, finishes, ticks, core = [], [], [], []
    for cmd, line in enumerate(rows[:-1], 33):
        dry = cmd == 33
        match = re.fullmatch(
            rf'pro121-cpu-wake-row: cmd={cmd} elapsed=([0-9]+) pending={int(not dry)} '
            rf'fired=0 finish=([0-9]+) irq={cmd-32} tsc=([0-9]+) c3=([0-9]+)', line)
        if not match:
            raise ValueError(f'wrong wake source, sequence or IRQ at {cmd}')
        elapsed, finish, tsc, c3 = map(int, match.groups())
        if not 14500 <= finish <= 18000:
            raise ValueError('backup outside timing window')
        if dry:
            if elapsed or tsc or c3:
                raise ValueError('unexpected dry counters')
            proof = finish
            continue
        if not 9000 <= elapsed <= 11000:
            raise ValueError('timer outside timing window')
        if synthetic:
            if tsc or c3:
                raise ValueError('unexpected VM counters')
        elif not elapsed*2500 <= tsc <= elapsed*2900 or c3 > tsc:
            raise ValueError('invalid native counter bracket')
        times.append(elapsed)
        finishes.append(finish)
        ticks.append(tsc)
        core.append(c3)
    return dict(**summary(rows[-1], synthetic), rounds=len(times), dry_us=proof,
                timer_us=[min(times), max(times)], backup_us=[min(finishes), max(finishes)],
                c3_percent=None if synthetic else round(100*sum(core)/sum(ticks), 5),
                c3_nonzero=None if synthetic else sum(c > 0 for c in core))


def replay_cycles(session, logs, release, *, synthetic=False):
    return _replay(session, logs, release, synthetic, 'cycles32', check_cycles)


def replay(session, logs, release, *, synthetic=False):
    return _replay(session, logs, release, synthetic, True, check)


def _replay(session, logs, release, synthetic, profile, validate):
    status = verify(session, logs, release, synthetic=synthetic, park=True, wake=profile)

    def rows(name):
        return [s for s in logs[name].decode().splitlines() if s.startswith('pro121-cpu-wake')]

    first = rows('boot.log')
    if first != rows('exit.log') or (status != 'consistent' and first):
        raise ValueError('late or unauthorized wake evidence')
    if status != 'consistent':
        return dict(status=status)
    return dict(status=status, **validate(first, synthetic))


def check_pair(rows, synthetic):
    if len(rows) != 67 or rows[-2] != (
            'pro121-cpu-wake-pair: id=1 armed=32 done=32 waits=32 early=0'):
        raise ValueError('incomplete sibling handshakes')
    result = check_cycles(rows[:33] + rows[-1:], synthetic)
    ticks, core = [], []
    for seq, line in enumerate(rows[33:65], 1):
        match = re.fullmatch(rf'pro121-cpu-wake-peer: seq={seq} tsc=([0-9]+) c3=([0-9]+)', line)
        if not match:
            raise ValueError('wrong sibling sequence')
        tsc, c3 = map(int, match.groups())
        bsp = int(rows[seq].split(' tsc=')[1].split()[0])
        if synthetic:
            if tsc or c3:
                raise ValueError('unexpected sibling VM counters')
        elif not bsp <= tsc <= 54000000 or c3 > tsc:
            raise ValueError('invalid sibling counter bracket')
        ticks.append(tsc)
        core.append(c3)
    # These overlap the CPU0 readings. Never sum the two threads.
    result.update(sibling_waits=32,
                  sibling_c3_percent=None if synthetic else round(100*sum(core)/sum(ticks), 5),
                  sibling_c3_nonzero=None if synthetic else sum(c > 0 for c in core))
    return result


def replay_pair(session, logs, release, *, synthetic=False):
    return _replay(session, logs, release, synthetic, 'pair32', check_pair)
