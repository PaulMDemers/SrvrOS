"""Verify two-vector routing and refusal when both sources are retired."""
import json
from pathlib import Path
import sys

from pro121_transit_result import SERVICE, EARLY, LATE_ONLY, OLD_FIRST, TAIL, check_trace


def parse(text, trace):
    lines = text.splitlines()
    if (len(lines) != 18 or lines[0] != 'KVM deadline fixture' or
            not lines[1].startswith('caps ') or lines[2] != 'timeout recovered' or
            lines[-1] != 'PASS restored'):
        raise ValueError('incomplete vector receipt')
    aux, cfg, cmp = lines[3].split()
    tag, ticks, span, work = lines[4].split()
    if (aux != 'aux' or int(cfg) & 4 or not int(cfg) & (1 << 49) or tag != 'tick'
            or int(ticks) < 10 or not 9500 <= int(span)/(int(ticks)-1) <= 10500):
        raise ValueError('invalid clock or comparator')
    marks = []
    last = load = successes = refusals = callbacks = 0
    for n, record in enumerate(lines[5:-1]):
        row = record.split()
        (i, old, a_due, cancel, state, relay, token, due, armed, overlap, first, second,
         calls, eois, discard, irq, ignored, clean, clean_due, clean_irq, slices,
         a, pulse, b, c, old_irq, new_irq, denied) = map(int, row[1:])
        mode = n % 6
        masked = mode == LATE_ONLY
        if (row[0] != 'transit' or i != n or old != 3+3*i or token != old+1 or clean != token+1
                or discard or ignored or calls != eois or calls != 3-masked
                or not last < a_due <= cancel <= armed < due < clean_due <= clean_irq
                or not load <= slices <= int(work) or (slices > 0) != (n >= 6)
                or not 0 < a < b < c or not a_due <= old_irq < clean_due
                or state != (mode == SERVICE) or overlap != (9, 0, 2, 10, 10, 0)[mode]):
            raise ValueError(f'invalid ownership {n}')
        if masked:
            if new_irq or irq or denied != 3 or first != old_irq or second:
                raise ValueError('late old edge impersonated a masked replacement')
        elif (denied or not due <= new_irq <= irq < clean_due or
              not first < second < clean_due or {first, second} != {old_irq, new_irq}):
            raise ValueError('wrong replacement or callbacks')
        if mode == SERVICE:
            valid = not pulse and not relay and first == old_irq <= cancel and cancel+2500 <= due <= first+8000
        else:
            gap = 6000 if mode in (EARLY, TAIL) else 2200
            earlier = mode in (EARLY, OLD_FIRST)
            valid = (a_due+2000 <= cancel and armed < relay <= old_irq and
                     relay-due == (-gap if earlier else gap) and
                     (a < pulse < b if earlier else b < pulse < c))
            if mode == EARLY:
                valid &= old_irq < due
            elif mode == TAIL:
                valid &= irq < relay
            else:
                valid &= first >= max(due, relay)+800
        if not valid:
            raise ValueError(f'incorrect delivery order {n}')
        marks.append((a, pulse, b, c))
        last, load = clean_irq, slices
        successes += bool(new_irq)
        refusals += denied
        callbacks += calls
    check_trace(trace, marks, int(cfg), int(cmp))
    return dict(mean_tick_us=round(int(span)/(int(ticks)-1), 2), callbacks=callbacks,
                replacements=successes, masked=len(marks)-successes, exhausted=refusals,
                clean=len(marks), load_slices=int(work))


if __name__ == '__main__':
    path = Path(sys.argv[1])
    print(json.dumps(parse(path.read_text(), path.with_suffix('.trace').read_text()), indent=2))
