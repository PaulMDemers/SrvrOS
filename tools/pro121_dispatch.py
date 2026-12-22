"""Score observed Pro retry callbacks without authorizing any upload."""
import json
from pathlib import Path
import re
import sys

from pro121_burst_trace import consistent, stats
from pro121_glide import measure as motion, eligible, VTOTAL
from pro121_glide_retry import ACTIVE, STOP, trace

END = 'pro121-dispatch-end: joined=1 policy=observe'


def offset(line):
    if line == -1:
        return 2000
    return 0 if eligible(line) else ((1090-line)*5440+536)//537+250


def summarize(rows):
    return dict(requests=len(rows), slept=sum(r['slept'] for r in rows),
                entered_late=sum(r['entered_late'] for r in rows),
                stale=sum(r['stale'] for r in rows),
                invalid=sum(not r['valid'] for r in rows),
                early=sum(r['error'] < 0 for r in rows),
                phase_hits=sum(r['hit'] for r in rows),
                usable=sum(r['usable'] for r in rows),
                worker_entry_us=stats([r['entry'] for r in rows]),
                remaining_at_entry_us=stats([r['remaining'] for r in rows if r['slept']]),
                entry_to_resample_us=stats([r['resume'] for r in rows if r['slept']]),
                latency_us=stats([r['latency'] for r in rows]),
                target_error_us=stats([r['error'] for r in rows]))


def measure(text, vm=False):
    baseline = motion(text, vm=vm)
    if not vm:
        trace(text)  # Reject unqualified original launch brackets.
    launches = [list(map(int,s.split()[1:])) for s in text.splitlines()
                if s.startswith('pro121-glide: ')]
    expected = [r for r in launches if offset(r[7])]
    body = text.split('pro121-cycle: Help rendered')[1].split('pro121-cycle: requesting normal exit')[0]
    records = [s for s in body.split(END)[0].splitlines() if s.startswith('pro121-dispatch:')]
    if (not expected or len(records)!=len(expected) or text.count('pro121-dispatch:')!=len(records)
            or text.count('pro121-dispatch-end:')!=1 or END not in body):
        raise ValueError('missing or duplicate callback evidence')
    rows = []
    last_end = 0
    for line, source in zip(records, expected, strict=True):
        if not re.fullmatch(r'pro121-dispatch:(?: -?[0-9]{1,12}){9}',line):
            raise ValueError('malformed callback')
        i,due,entered,sleeps,first,start,pos,end,last = map(int,line.split()[1:])
        n,_,_,_,_,_,query,origin,returned,*_ = source
        wait = offset(origin)
        if (i!=n or due!=query+wait or not max(returned,last_end)<=entered<=start<=end or
                not i+1<=first<=last<=96 or not 0<=sleeps<=3 or
                bool(sleeps)!=(entered<due) or not -1<=pos<VTOTAL or
                (vm and pos!=-1) or end-query>15000000):
            raise ValueError('inconsistent callback')
        last_end = end
        stale = last != i+1
        valid = (not vm and pos>=0 and end-start<=50 and
                 consistent(origin,pos,start-returned-1,end-query+1))
        hit = valid and eligible(pos)
        # A long target is a stop-only sensitivity check. Motion continued
        # during capture, so even these must report actual supersession.
        limit = ACTIVE if wait<=ACTIVE else STOP
        rows.append(dict(index=i, active=wait<=ACTIVE, latency=start-query,
                         entry=entered-query, remaining=due-entered, resume=start-entered,
                         error=start-due, entered_late=entered>due, slept=bool(sleeps),
                         stale=stale, valid=valid, hit=hit,
                         usable=hit and not stale and start>=due and end-query<=limit))
    return dict(motion=baseline, active=summarize([r for r in rows if r['active']]),
                longer=summarize([r for r in rows if not r['active']]),
                callbacks=rows, live_allowed=False, visibility_verified=False)


if __name__=='__main__':
    print(json.dumps(measure(Path(sys.argv[1]).read_text()),indent=2))
