"""Validate every image and timer generation, including abandoned requests."""
from collections import Counter
import json
from pathlib import Path
import sys

from pro121_early_result import SHORT, verify_phase


def parse(text):
    lines = text.splitlines()
    if (len(lines) != 135 or lines[0] != 'KVM deadline fixture' or
            not lines[1].startswith('caps ') or lines[2] != 'timeout recovered' or
            lines[-1] != 'PASS restored'):
        raise ValueError('incomplete frame stream')
    tag, t, span, work = lines[3].split()
    ticks = int(t)
    if tag != 'tick' or ticks < 10 or not 9500 <= int(span)/(ticks-1) <= 10500:
        raise ValueError('bad tick')
    result = dict(mean_tick_us=round(int(span)/(ticks-1), 2))
    previous = 2
    last = tick = ignored = slices = 0
    for index, record in enumerate(lines[4:-1]):
        row = record.split()
        (i, token, start, due, irq, wake, ran, before, after, lead, begin, end, low, high,
         flags, image, reason, epoch, stop, pending, release, accepted, stale, load, rejected) = map(int, row[1:])
        n = index % 65
        loaded = index >= 65
        group = result.setdefault('loaded' if loaded else 'idle', Counter())
        case, step = divmod(n, 5)
        order = (case+step) % 5
        target, left = SHORT[case]
        injected = n in (0, 10, 20, 30)
        isolated = n in (21, 31)
        if (row[0] != 'sample' or i != index or image != 1001+i or
                lead != 200*(4-order if loaded else order) or
                due-start != (1500 if injected else left-lead) or
                not last <= start <= stop or not tick <= before <= after <= ticks or
                not slices <= load <= int(work) or (load > 0) != loaded or
                pending not in (0, 1) or rejected != (token if pending else 0) or stale < ignored or
                epoch != previous + (reason not in (3, 4))):
            raise ValueError(f'invalid stream order {index}')
        if injected and (reason != {0:3, 10:8, 20:8, 30:0}[n] or stop-start < 2500 or token):
            raise ValueError(f'injection mismatch {index}')
        if isolated:
            if (not pending or not token or not due+(50 if n == 21 else 1200) <= release <= irq
                    or stale != ignored or accepted):
                raise ValueError(f'unverified old edge {index}')
            group.update(old_edges=1, otherwise_fit=int(not flags))
        elif release:
            raise ValueError('unexpected route isolation')
        if not token:
            if (any((irq, wake, ran, begin, end, low, high, flags, accepted)) or
                    (n != 30 and reason not in (3, 4, 8, 9)) or
                    (reason in (3, 9) and stop < due) or (reason == 4 and stop+100 <= due)):
                raise ValueError(f'invalid drop {index}')
            group.update(injected=int(injected), other_miss=int(not injected))
            last = stop
        else:
            if (reason or token != epoch or not start < due <= irq <= wake <= ran or
                    stop > irq or begin < ran-start+target-left or
                    (low, high, flags) != verify_phase(case, begin, end) or
                    accepted != (0 if pending or flags else image)):
                raise ValueError(f'invalid decision {index}')
            last = start+end-(target-left)
            group.update(wakes=1, fits=int(bool(accepted)), late=flags & 1,
                         after_fault=int(bool(accepted) and n > 31))
        tick, previous, ignored, slices = after, epoch, stale, load
    for key in ('idle', 'loaded'):
        if not result[key]['after_fault']:
            raise ValueError('no eligible fresh image after final fault')
    return result


if __name__ == '__main__':
    print(json.dumps(parse(Path(sys.argv[1]).read_text()), indent=2))
