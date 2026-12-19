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
    match = re.fullmatch(rf'pro121-cpu-wake: synthetic={int(synthetic)} period=([0-9]+) '
                         'restored=1 pass=1', rows[-1])
    scale = 10 if synthetic else 1
    if not match or not 58000*scale <= int(match[1]) <= 67000*scale:
        raise ValueError('timer calibration or restore failed')
    return dict(synthetic=synthetic, period=int(match[1]), **result)


def replay(session, logs, release, *, synthetic=False):
    status = verify(session, logs, release, synthetic=synthetic, park=True, wake=True)

    def rows(name):
        return [s for s in logs[name].decode().splitlines() if s.startswith('pro121-cpu-wake')]

    first = rows('boot.log')
    if first != rows('exit.log') or (status != 'consistent' and first):
        raise ValueError('late or unauthorized wake evidence')
    if status != 'consistent':
        return dict(status=status)
    return dict(status=status, **check(first, synthetic))
