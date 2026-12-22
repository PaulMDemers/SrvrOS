"""Cross-check the guest IRQ observations with QEMU split IOAPIC input edges."""
import json
from pathlib import Path
import re
import sys

SERVICE, EARLY, LATE_ONLY, OLD_FIRST, NEW_FIRST, TAIL = range(6)


def check_trace(text, marks, cfg, cmp):
    # HPET config writes bracket each pulse. The guest cannot count both
    # rising edges by reading IRR when the local controller combines them.
    events = []
    for line in text.splitlines():
        match = re.fullmatch(r'hpet_ram_write enter hpet_ram_writel at 0x(100|120|108|128|10) = 0x([a-f0-9]+)', line)
        if match:
            address, value = match.groups()
            if address == '10':
                events.append('start' if value == '1' else 'end')
            else:
                if address in ('108', '128'):
                    events.append(address+':'+value)
                elif address == '120':
                    events.append('aux:'+value)
                else:
                    events.append(value)
        elif line in ('ioapic_set_irq vector: 16 level: 1', 'ioapic_set_irq vector: 17 level: 1'):
            events.append(line.split()[2])
    start = events.index('start')
    end = events.index('end', start)
    actual = events[start+1:end]
    # Baseline cancellation and masked timeout precede the first AUX write.
    actual = actual[actual.index('aux:2200'):]
    want = ['aux:2200']
    for n, (old, relay, new, clean) in enumerate(marks):
        mode = n % 6
        want.extend([f'108:{old:x}', '2004', '16'])
        if mode != SERVICE:
            want.extend([f'128:{relay:x}', 'aux:2204'])
        want.extend(['2000', f'108:{new:x}', '2004'])
        if mode == SERVICE:
            want.extend(['16', '2000'])
        elif mode in (EARLY, OLD_FIRST):
            want.extend(['17', '16', '2000'])
        elif mode == TAIL:
            want.extend(['16', '2000', '17'])
        else:
            want.extend(['16', '17', '2000'])
        want.extend(['aux:2200', f'108:{clean:x}', '2004', '16', '2000'])
    want.extend([f'128:{cmp:x}', f'aux:{cfg:x}', '2000'])
    if actual != want:
        mismatch = next((n for n, (a, b) in enumerate(zip(actual, want)) if a != b),
                        min(len(actual), len(want)))
        raise ValueError(f'HPET/IOAPIC order at {mismatch}: {actual[mismatch:mismatch+4]} vs {want[mismatch:mismatch+4]}')


def parse(text, trace):
    lines = text.splitlines()
    if (len(lines) != 18 or lines[0] != 'KVM deadline fixture' or
            not lines[1].startswith('caps ') or lines[2] != 'timeout recovered' or
            lines[-1] != 'PASS restored'):
        raise ValueError('incomplete transit evidence')
    aux, cfg, cmp = lines[3].split()
    if aux != 'aux' or int(cfg) & 4 or not int(cfg) & (1 << 49):
        raise ValueError('bad second comparator')
    marks = []
    tag, ticks, span, work = lines[4].split()
    if tag != 'tick' or int(ticks) < 10 or not 9500 <= int(span)/(int(ticks)-1) <= 10500:
        raise ValueError('periodic tick drift')
    last = load = callbacks = 0
    for n, record in enumerate(lines[5:-1]):
        row = record.split()
        (i, old, a_due, cancel, state, relay, token, due, armed, overlap, first, second,
         calls, eois, discard, irq, ignored, clean, clean_due, clean_irq, slices,
         a, pulse, b, c) = map(int, row[1:])
        mode = n % 6
        if not 0 < a < b < c or (pulse == 0) != (mode == SERVICE):
            raise ValueError('bad comparator order')
        if mode != SERVICE and (pulse == b or not a < pulse < c or (pulse < b) != (mode in (EARLY, OLD_FIRST))):
            raise ValueError('relay comparator out of order')
        marks.append((a, pulse, b, c))
        separate = mode in (SERVICE, EARLY, TAIL)
        if (row[0] != 'transit' or i != n or old != 3+3*i or token != old+1 or
                discard != token or clean != token+1 or calls != eois or calls != 2+separate or
                ignored != int(separate) or not last < a_due <= cancel <= armed < due <= irq < clean_due <= clean_irq
                or not load <= slices <= int(work) or (slices > 0) != (n >= 6) or
                (separate and not first < second < clean_due) or (not separate and second)):
            raise ValueError(f'bad ownership or delivery {n}')
        if mode == SERVICE:
            valid = (state == 1 and overlap == 3 and not relay and a_due <= first <= cancel
                     and first+2500 == due and irq <= second)
        else:
            gap = 6000 if separate else 2200
            valid = (state == 0 and armed < relay and cancel >= a_due+600 and
                     relay-due == (-gap if mode in (EARLY, OLD_FIRST) else gap))
            if mode == EARLY:
                valid &= overlap == 0 and relay <= first < due and irq >= second
            elif mode == TAIL:
                valid &= overlap == 0 and due <= first <= irq < relay <= second
            else:
                valid &= overlap == 2 and max(due, relay)+800 <= first <= irq
        if not valid:
            raise ValueError(f'unverified overlap {n}')
        callbacks += calls
        last, load = clean_irq, slices
    check_trace(trace, marks, int(cfg), int(cmp))
    return dict(mean_tick_us=round(int(span)/(int(ticks)-1), 2), callbacks=callbacks,
                discarded=12, clean=12, in_service=2, merged=4, masked_replacement=2,
                separate_relay=4, load_slices=int(work))


if __name__ == '__main__':
    path = Path(sys.argv[1])
    print(json.dumps(parse(path.read_text(), path.with_suffix('.trace').read_text()), indent=2))
