"""Decode Pro IRQ0 service, inter-entry jitter and bracketed PM/TSC calibration."""
import argparse
import json
from pathlib import Path
import re

from pro121_exclusion import receipt
from pro121_timer import measure, native

HEADER = re.compile(r'pro121-tick: v=1 valid=1 count=(\d+) first=(\d+) last=(\d+) overflow=0')
REF = re.compile(r'pro121-ref:(?: [0-9]{1,20}){4}')
GROUP = re.compile(r'pro121-irq:(?: [0-9]{1,20}){10}')


def rates(a, b):
    # PM microsecond conversion truncates. Include one us of endpoint
    # quantization in addition to each TSC bracket.
    elapsed = b[1]-a[1]
    if elapsed < 100000 or b[0] <= a[2]:
        raise ValueError('nonmonotonic or short calibration')
    return dict(elapsed_us=elapsed, low_mhz=(b[0]-a[2])/(elapsed+1),
                mhz=((b[0]-a[0])+(b[2]-a[2]))/(2*elapsed),
                high_mhz=(b[2]-a[0])/(elapsed-1))


def decode(text):
    lines = [s for s in text.splitlines() if s.startswith(('pro121-tick:', 'pro121-ref:', 'pro121-irq:'))]
    h = HEADER.fullmatch(lines[0]) if lines else None
    if not h or len(lines) < 5:
        raise ValueError('missing or invalid IRQ0 trace')
    count, first, last = map(int, h.groups())
    if not 750 < count <= 2400 or first == 0 or last-first+1 != count:
        raise ValueError('bad tick coverage')
    anchors = []
    for i, line in enumerate(lines[1:4]):
        if not REF.fullmatch(line):
            raise ValueError('bad PM bracket')
        n, left, pm, right = map(int, line.split()[1:])
        if n != i or not 0 < left < right < 2**64 or pm <= 0:
            raise ValueError('bad PM anchor')
        anchors.append((left, pm, right))
    a, mid, b = anchors
    cal = rates(a, b)
    halves = [rates(a, mid), rates(mid, b)]
    mhz = cal['mhz']
    origin = (a[0]+a[2])/2
    groups = []
    index = prev = total = 0
    for line in lines[4:]:
        if not GROUP.fullmatch(line):
            raise ValueError('malformed tick group')
        i, n, begin, end, low, high, cycles, peak, shortest, longest = map(int, line.split()[1:])
        expected = min(count-index, 80 if index < 80 else 10 if index < 220 else 128)
        if (i != index or n != expected or not n or not a[2] < begin <= end < b[0] or
                not 0 < low <= high or not i <= peak < i+n or
                not low*(n-1)+high <= cycles <= high*(n-1)+low or
                not 0 < shortest <= longest or (i and not shortest <= begin-prev <= longest) or
                not (n-1)*shortest <= end-begin <= (n-1)*longest or
                (i < 750 <= i+n and not begin < mid[0] < mid[2] < end)):
            raise ValueError(f'inconsistent tick group {index}')
        groups.append(dict(index=i, count=n, start_us=a[1]+(begin-origin)/mhz,
                           end_us=a[1]+(end-origin)/mhz, peak_index=peak,
                           service_min_us=low/mhz, service_max_us=high/mhz,
                           service_mean_us=cycles/(n*mhz), gap_min_us=shortest/mhz,
                           gap_max_us=longest/mhz))
        if not index:
            initial = begin
        prev = end
        index += n
        total += cycles
    if index != count:
        raise ValueError('truncated tick groups')
    shortest = min(g['gap_min_us'] for g in groups)
    longest = max(g['gap_max_us'] for g in groups)
    mean = (prev-initial)/mhz/(count-1)
    return dict(count=count, first_tick=first, last_tick=last, tsc=cal, segments=halves,
                bracket_us=[(r-l)/mhz for l, _, r in anchors],
                segment_difference_ppm=abs(halves[0]['mhz']-halves[1]['mhz'])*1e6/mhz,
                service_us=dict(min=min(g['service_min_us'] for g in groups),
                                mean=total/count/mhz, max=max(g['service_max_us'] for g in groups)),
                interval_us=dict(min=shortest, mean=mean, max=longest),
                jitter_vs_100hz_us=[shortest-10000, longest-10000],
                drift_vs_100hz_us=(mean-10000)*(count-1), groups=groups,
                delivery_latency_measured=False, preemption_included=False,
                hardware_timer_changed=False, hard_bound_established=False,
                live_scheduling_allowed=False, native_retirement_allowed=False,
                native_vtd_allowed=False, mapping_allowed=False)


def audit(text):
    worker = measure(text)
    if ('clock: reference=acpi-pm ' not in text or
            not re.search(r'^lapic: timer vector=32 initial_count=[1-9]\d* calibrated=yes target=100Hz$', text, re.M)
            or not text.index('pro121-cycle: requesting normal exit') < text.index('pro121-tick:')
            < text.index('pro121-cycle: desktop_returned=')):
        raise ValueError('wrong reference, timer mode or log order')
    report = decode(text)
    for load in ('idle', 'active'):
        rows = [r for r in worker['samples'] if r['load'] == load]
        lo, hi = rows[0]['arm'], rows[-1]['fire']
        inside = [g for g in report['groups'] if lo <= g['start_us'] and g['end_us'] <= hi]
        report[load] = dict(start_us=lo, end_us=hi, complete_groups=[g['index'] for g in inside],
                            peak_us=max((g['service_max_us'] for g in inside), default=None))
    return report


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--release', required=True)
    parser.add_argument('session', type=Path)
    args = parser.parse_args()
    worker = native(args.session, args.release)
    result = audit(receipt(args.session, args.release))
    print(json.dumps(dict(session=args.session.name, release=args.release, **result), indent=2))
    if worker['unqualified']:
        raise SystemExit('review scanline exceptions')
