"""Decode observations bracketing the live address, without claiming an exact latch line."""
import re
from pro112_binding import require

INDICES = (*range(12), 300)
POINTS = r'lo=(\d+) line0=(\d+) hi=(\d+) line1=(\d+)'
ARM = re.compile(r'pro112-start: n=(\d+) to=(0x[0-9a-f]{16}) arm=(\d+) latch=(\d+) last=(\d+) '
                 r'polls=(\d+) changed=(\d+) ' + POINTS)
POLL = re.compile(r'pro112-scan: n=(\d+) phase=(\d+) live=(0x[0-9a-f]{16}) delta=(\d+) frame=(\d+) ' + POINTS)


def surface(n, end=300):
    return 0 if n in (-1, end) else (0x15800000 if n % 2 else 0x14000000)


def point(values, earliest):
    lo, line0, hi, line1 = values
    require(0 < earliest <= lo <= hi and max(line0, line1) < 1852, 'scanline or time')
    return dict(lo_us=lo, hi_us=hi, lines=[line0, line1])


def decode(rows, first, intervals, waits, *, immediate=False):
    require(len(rows) == 4*len(INDICES), 'startup record count')
    result = []
    time = 1
    held = 0
    end = len(intervals)-1
    for index, n in enumerate((*range(12), end)):
        m = ARM.fullmatch(rows[4*index])
        require(m, 'startup record')
        seq, target, arm, latch, last, polls, changed, *stamp = (int(v, 0) for v in m.groups())
        require(seq == n and target == surface(n, end) and 1 <= changed <= polls <= 80000, 'startup sequence')
        require(latch == first+sum(intervals[:n+1])+held and latch-arm == waits[n], 'startup frame')
        hold = last-latch
        if n < 2 and not immediate:
            require(36 <= hold <= 42-waits[n], 'stationary hold')
            held += hold
        elif n == end:
            require(3 <= hold <= 9-waits[n], 'firmware hold')
        else:
            require(not hold, 'unexpected hold')
        record = dict(index=n, surface=hex(target), arm=arm, latch=latch, hold=hold,
                      polls=polls, first_new=changed, store=point(stamp, time))
        time = record['store']['hi_us']
        for j, key in enumerate(('old', 'new', 'accepted')):
            m = POLL.fullmatch(rows[4*index+1+j])
            require(m, 'scan sample')
            seq, phase, live, delta, frame, *stamp = (int(v, 0) for v in m.groups())
            require((seq, phase) == (n, j), 'scan order')
            if j == 0 and changed == 1:
                require(not any([live, delta, frame, *stamp]), 'unexpected old poll')
                record[key] = None
                continue
            require(live == surface(n if j else n-1, end) and delta <= 1 and arm <= frame <= latch, 'scan address')
            if j == 2:
                require(delta == 1 and frame == latch, 'scan acceptance')
            same = j == 2 and polls == changed
            sample = point(stamp, record['new']['lo_us'] if same else time)
            sample.update(frame=frame, delta=delta)
            if same:
                require(sample == record['new'], 'inconsistent repeated sample')
            time = sample['hi_us']
            record[key] = sample
        prior = record['old'] or record['store']
        require(prior.get('frame', arm) <= record['new']['frame'], 'scan frame reversal')
        record['bracket_us'] = record['new']['hi_us']-prior['lo_us']
        result.append(record)
    return result
