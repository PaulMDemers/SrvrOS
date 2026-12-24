"""Host-only Pro launch simulation. No input injection or hardware access.

The fixed replay uses actual launch lines and copy times. The stream model
treats observed poll positions as arrivals and recomputes the window union
after coalescing. It cannot recover raw input, cursor damage or OS scheduling.
"""
import argparse
from collections import Counter
from dataclasses import dataclass
from functools import lru_cache
import hashlib
import json
from pathlib import Path
from statistics import median

from pro121_launch import copy_budget
from pro121_turn import bounds, MOVE, PRESS, RELEASE
from pro121_wide import measure

EXIT = '900a27b138d41a0508874f2950584f59075b4ef1a119805657040111f841dc88'
LINES = 1646
CAP = 10000
EXTREME = 2400
FRAME_US = LINES*5440//537


def budget(w, h, enabled=True):
    if not (0 < w <= 2560 and 0 < h <= 1600):
        raise ValueError('invalid copy geometry')
    current = copy_budget(w, h, True, True)
    if current:
        return current
    return EXTREME if enabled and w*h <= 1600000 and h <= 1040 else 0


def ceildiv(a, b):
    return (a+b-1)//b


def hint(y, h, line, reserve):
    # Unwrap the current scan to the interval ending just past the box.
    if line >= y+h+8:
        line -= LINES
    needed = 1 + ceildiv((reserve+20)*537000, 5440*998)
    if line+needed <= y-8:
        return 0
    return ceildiv((y+h+9-line)*5440*1002, 537000)


@dataclass(frozen=True)
class Result:
    action: str
    retries: int
    first_delay: int
    wait: int
    line: int
    hit: bool
    overrun: bool
    requested: int


@lru_cache(maxsize=4096)
def strips(w, h, duration):
    # The log has rectangle duration only in sustained mode. Use uniform
    # cost per row and bracket the short last strip conservatively.
    rows = 16384//w
    return [(j, min(j+rows,h), j*duration//h, ceildiv(min(j+rows,h)*duration,h))
            for j in range(0,h,rows)]


def launch(rect, duration, phase, cap=CAP, period=1000, jitter=0, bad_probes=0):
    """Phase is in 1/(5440*period) lines. cap only applies to new sizes."""
    if not 0 <= cap <= CAP:
        raise ValueError('invalid cap')
    reserve = budget(*rect[2:],cap > 0)
    limit = cap if reserve == EXTREME else CAP
    return simulate(rect,duration,phase,reserve,limit,period,jitter,bad_probes)


def simulate(rect, duration, phase, reserve, limit, period=1000, jitter=0, bad_probes=0):
    """Run one clip with the remaining wait allowance and a synthetic 5 us clock."""
    x,y,w,h = rect
    if (x < 0 or y < 0 or w <= 0 or h <= 0 or x+w > 2560 or y+h > 1600 or duration < 1 or
            not 0 <= limit <= CAP or reserve < 0 or not 998 <= period <= 1002 or jitter < 0):
        raise ValueError('invalid launch')
    unit = 5440*period
    wait = first_delay = requested = 0
    for retry in range(9):
        line = (phase+wait*537000)//unit % LINES
        if not reserve:
            action = 'size'
            break
        delay = 20 if retry < bad_probes else hint(y,h,line,reserve)
        if not delay:
            action = 'now'
            break
        # A five-microsecond probe, then the desktop's bounded yield loop.
        # A late return must take a fresh sample, even after the cap.
        if retry == 8 or wait+5+delay > limit:
            action = 'limit'
            break
        if not retry:
            first_delay = delay
        requested += delay
        wait += 5 + min(CAP-wait-5,ceildiv(delay,5)*5) + jitter
    launch_phase = phase+wait*537000
    def crosses(top, bottom, a, b):
        lo = (launch_phase+a*537000)//unit
        hi = (launch_phase+b*537000)//unit
        return y+top <= lo%LINES < y+bottom or (y+top-lo)%LINES <= hi-lo
    hit = any(crosses(*s) for s in strips(w,h,duration))
    return Result(action,retry,first_delay,wait,line,hit,action=='now' and duration>reserve,requested)


def load(path):
    raw = path.read_bytes()
    if hashlib.sha256(raw).hexdigest() != EXIT:
        raise ValueError('expected native 51dbc941efb05478 exit.log')
    turn = measure(raw.decode())['turn']
    batches = turn['batches']
    positions = [list(map(int,row.split()[1:])) for row in raw.decode().splitlines()
                 if row.startswith('pro121-turn: ')]
    gestures, oversized, costs, rates = [], [], [], []
    for row,b in zip(positions,batches,strict=True):
        _,t,_,_,_,flags,x,y,nx,ny,_,_ = row
        if flags & PRESS:
            gestures.append(((x,y),[]))
        if flags & MOVE:
            gestures[-1][1].append((t,nx,ny))
            for r in b['rectangles']:
                if r['action']==3:
                    if r['retries'] or r['unknown']:
                        raise ValueError('incomplete fallback evidence')
                    oversized.append(r)
            if len(b['rectangles'])==1 and b['rectangles'][0]['rect']==b['window']:
                r = b['rectangles'][0]
                costs.append(r['first_us']-t)
                rates.append(1000000*r['write_us']/(r['rect'][2]*r['rect'][3]))
    if turn['starts']!=2 or turn['releases']!=2 or not positions[-1][5]&RELEASE or len(oversized)!=26:
        raise ValueError('incomplete gestures')
    return gestures, oversized, round(median(costs)), round(median(rates))


def replay(rows, cap):
    out = Counter()
    for r in rows:
        result = launch(r['rect'],r['write_us'],r['line']*5440000,cap)
        out[result.action] += 1
        out['waited'] += result.wait>0
        out['max_wait'] = max(out['max_wait'],result.wait)
        out['recorded_hit'] += bool(r['hits'])
        out['recorded_hit_admitted'] += bool(r['hits']) and result.action=='now'
        out['modeled_hit'] += result.hit
        out['overrun'] += result.overrun
    return out


def stream(start, events, line, cap, compose, rate, jitter=0, adaptive=False, *, policy=None):
    """Process up to 32 queued target positions per frozen presentation.

    Queue a new presentation immediately when busy work ends. Model only
    window damage. The last target must survive any number of reversals.
    """
    unit = 5440000
    now = events[0][0]
    origin = now
    x,y = start
    i = 0
    counts = Counter(inputs=len(events))
    latencies = []
    while i<len(events):
        now = max(now,events[i][0])
        first = i
        while i+1<len(events) and i-first<31 and events[i+1][0]<=now:
            i += 1
        t,nx,ny = events[i]
        counts['coalesced'] += i-first
        i += 1
        if (x,y)==(nx,ny):
            counts['unchanged'] += 1
            continue
        rect = bounds(x,y,nx,ny)
        w,h = rect[2:]
        now += compose
        duration = ceildiv(rate*w*h,1000000)
        # Optional response target: charge queue age and composition to
        # one scanout before granting a new wait. Smaller sizes unchanged.
        available = min(cap,max(0,FRAME_US-EXTREME-(now-t))) if adaptive else cap
        phase = line*unit+(now-origin)*537000
        r = (simulate(rect,duration,phase,policy(w,h),available,jitter=jitter) if policy
             else launch(rect,duration,phase,available,jitter=jitter))
        now += r.wait+duration
        counts['draws'] += 1
        counts[r.action] += 1
        counts['extreme'] += budget(w,h)==EXTREME
        counts['overrun'] += r.overrun
        counts['hits'] += r.hit
        counts['admitted_hits'] += r.hit and r.action=='now'
        counts['max_wait'] = max(counts['max_wait'],r.wait)
        latencies.append(now-t)
        x,y = nx,ny
    if (x,y)!=events[-1][1:] or counts['draws']+counts['unchanged']+counts['coalesced']!=len(events):
        raise ValueError('lost final position or input')
    return counts, latencies, now-events[-1][0]


def compare(gestures, cap, compose, rate, jitter=0, adaptive=False, *, policy=None):
    totals, ages, stops = Counter(), [], []
    for start,events in gestures:
        for line in range(0,LINES,53):
            counts, elapsed, stop = stream(start,events,line,cap,compose,rate,jitter,adaptive,policy=policy)
            totals['max_wait'] = max(totals['max_wait'],counts.pop('max_wait'))
            totals.update(counts)
            ages.extend(elapsed)
            stops.append(stop)
    ages.sort()
    return dict(totals,mean_us=round(sum(ages)/len(ages)),p95_us=ages[ceildiv(len(ages)*95,100)-1],
                max_us=max(ages),max_stop_us=max(stops),runs=len(stops))


def slowdown(rows, percent):
    # Scale actual physical copy durations, retaining the launch phase.
    # A missed allowance is a failure even if modeled strips do not hit.
    results = [launch(r['rect'],ceildiv(r['write_us']*(100+percent),100),
                      r['line']*5440000) for r in rows]
    return dict(overruns=sum(r.overrun for r in results),hits=sum(r.hit for r in results),
                peak_us=max(ceildiv(r['write_us']*(100+percent),100) for r in rows))


def report(path):
    gestures, rows, compose, rate = load(path)
    # Alternate the largest observed step at one target per system tick.
    a,b = (128,160),(431,266)
    reversals = [(a,[(10000*i,*(a if i%2 else b)) for i in range(161)])]
    caps = (0,6000,CAP)
    def policies(sequence,late):
        runs = {str(c):compare(sequence,c,compose,rate,late) for c in caps}
        runs['adaptive'] = compare(sequence,CAP,compose,rate,late,True)
        return runs

    return dict(compose_us=compose,us_per_megapixel=rate,
                fixed={c:replay(rows,c) for c in caps},
                slowdown_pct={n:slowdown(rows,n) for n in (0,10,12,15,25)},
                polls=policies(gestures,0), late=policies(gestures,500),
                reversals=policies(reversals,0))


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('exit_log',type=Path)
    print(json.dumps(report(parser.parse_args().exit_log),indent=2))
