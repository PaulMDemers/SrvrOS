"""Offline replay of Pro oversized drag presentations from the two tier-three trials.

Each recorded presentation starts independently. Simulating an added wait
changes the scanline of every later rectangle in that presentation. There
is no prediction of subsequent input arrivals or display latency.
"""
import argparse
from collections import Counter
from dataclasses import dataclass
import hashlib
import json
from pathlib import Path

from pro121_extreme import CAP, LINES, ceildiv, simulate
from pro121_launch import copy_budget
from pro121_turn import MOVE
from pro121_wide import measure

LOGS = {
    '512b899d2b6b9e23c2564852cb8ba56ba678e8b9c20d005bb32607f017e1ffa9': ('shared',23),
    'bb842c273df544f5496dd6ce80195c96eddc9a8511e336a6da6dacb19b9685bc': ('previous',13),
}


@dataclass(frozen=True)
class Tier:
    pixels: int
    rows: int
    reserve: int

    def budget(self,w,h):
        existing = copy_budget(w,h,True,True,True)
        return existing or (self.reserve if w*h<=self.pixels and h<=self.rows else 0)


CURRENT = Tier(0,0,0)
CANDIDATE = Tier(1850000,1056,3000)
POLICIES = (CURRENT,Tier(1800000,1040,2900),Tier(1800000,1056,2900),
            CANDIDATE,Tier(1950000,1056,3200))


def load(path):
    raw = path.read_bytes()
    digest = hashlib.sha256(raw).hexdigest()
    if digest not in LOGS:
        raise ValueError('expected the shared or previous third-tier native exit.log')
    name,count = LOGS[digest]
    scan = measure(raw.decode())
    groups = []
    for b in scan['turn']['batches']:
        clips = b['rectangles']
        if not b['flags'] & MOVE or not any(r['action']==3 for r in clips):
            continue
        # Only an unretried clip has a known initial line in the sustained log.
        if (not 1<=len(clips)<=16 or sum(r['action']==3 for r in clips)!=1 or
                any(r['retries'] or r['wait_us'] or r['unknown'] or r['probe_us']>5
                    or r['action'] not in (0,3) for r in clips)):
            raise ValueError('cannot reconstruct initial scanlines')
        groups.append(b)
    if len(groups)!=count:
        raise ValueError('incomplete fallback history')
    return name,groups


def replay(batch, tier, *, offset=0, period=1000, jitter=0, slowdown=0, cap=CAP):
    """Return all copy decisions and elapsed poll-to-order time in microseconds.

    Respect measured gaps. Shift each saved launch line by the delay
    accumulated before it. Only the oversized copy is stressed for slowdown.
    """
    if slowdown<0 or not 0<=offset<LINES or not 0<=cap<=CAP:
        raise ValueError('invalid replay')
    spent = added = 0
    results = []
    for r in batch['rectangles']:
        duration = r['write_us']
        if r['action']==3:
            duration = ceildiv(duration*(100+slowdown),100)
        reserve = tier.budget(*r['rect'][2:])
        phase = (r['line']+offset)*5440*period + added*537000
        left = max(0,cap-spent)
        result = simulate(r['rect'],duration,phase,reserve,left,period,jitter)
        if result.requested>left:
            raise AssertionError('shared wait allowance exceeded')
        spent += max(result.wait,result.requested)
        added += result.wait+duration-r['write_us']
        results.append(result)
    return results,batch['elapsed_us']+added


def summarize(groups,tier,offsets=(0,),periods=(1000,),**kwargs):
    totals = Counter()
    times = []
    for b in groups:
        i = next(i for i,r in enumerate(b['rectangles']) if r['action']==3)
        recorded = any(r['hits'] for r in b['rectangles'])
        for period in periods:
            for offset in offsets:
                results,elapsed = replay(b,tier,offset=offset,period=period,**kwargs)
                big = results[i]
                wait = sum(r.wait for r in results)
                requested = sum(r.requested for r in results)
                times.append(elapsed)
                totals['groups'] += 1
                totals['delayed' if big.action=='now' and big.wait else big.action] += 1
                totals['recorded_hit_admitted'] += recorded and big.action=='now'
                totals['other_limits'] += sum(r.action=='limit' for j,r in enumerate(results) if j!=i)
                totals['hit_groups'] += any(r.hit for r in results)
                totals['admitted_hits'] += sum(r.hit and r.action=='now' for r in results)
                totals['overruns'] += sum(r.overrun for r in results)
                totals['late_waits'] += wait>CAP
                totals['over_frame'] += elapsed*537000>LINES*5440*period
                totals['peak_wait'] = max(totals['peak_wait'],wait)
                totals['peak_requested'] = max(totals['peak_requested'],requested)
    times.sort()
    return dict(totals,mean_us=round(sum(times)/len(times)),
                p95_us=times[ceildiv(len(times)*95,100)-1],peak_us=times[-1])


def report(path):
    name,groups = load(path)
    rows = []
    for b in groups:
        results,elapsed = replay(b,CANDIDATE)
        r = next(r for r in b['rectangles'] if r['action']==3)
        rows.append(dict(index=r['index'],update=r.get('update'),rect=r['rect'],
                         recorded_hits=r['hits'],write_us=r['write_us'],
                         waits=[x.wait for x in results],actions=[x.action for x in results],
                         hits=sum(x.hit for x in results),elapsed_us=elapsed))
    return dict(trial=name,rows=rows,
                fixed=[dict(tier=vars(t),**summarize(groups,t)) for t in POLICIES],
                slowdown_pct={n:summarize(groups,CANDIDATE,slowdown=n) for n in (10,15,20,25)},
                late=summarize(groups,CANDIDATE,jitter=500),
                phases=[dict(tier=vars(t),cap=cap,**summarize(groups,t,range(LINES),
                             (998,1000,1002),cap=cap))
                        for t,cap in ((CURRENT,CAP),(CANDIDATE,CAP),(CANDIDATE,8500))])


if __name__=='__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('exit_log',type=Path)
    print(json.dumps(report(parser.parse_args().exit_log),indent=2))
