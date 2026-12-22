"""Independently verify every Help coalescing decision and completed generation."""
import re

from pro121_burst_trace import consistent, stats
from pro121_glide import eligible

HOLD, COPY, FALLBACK = range(3)


def decide(req, src, pending):
    i, _, _, pre, before, pre_end, a, line, b, *_ = req
    c, fresh, d = src[6:9]
    stop = i%6 == 5
    if (min(before,line,fresh)<0 or max(pre_end-pre,b-a,d-c)>50
            or b-pre>20000 or d-a>(18455 if stop else 3500)
            or not consistent(before,line,a-pre_end-1,b-pre+1)
            or not consistent(line,fresh,c-b-1,d-a+1)):
        return FALLBACK
    if eligible(fresh):
        return COPY
    return FALLBACK if stop or pending >= 2 else HOLD


def check_merge(text, body, marker, requests, launches, live):
    count = text.count('pro121-merge:')
    if not live:
        if count:
            raise ValueError('unexpected merge evidence')
        return None
    records = [s for s in body.split(marker)[0].splitlines() if s.startswith('pro121-merge:')]
    if len(records) != 96 or count != 96:
        raise ValueError('missing or duplicate merge evidence')
    pending = shown = peak = strips = 0
    held, fallback, repairs, interrupted, ordered, stop_x = [], [], [], [], [], []
    for req,src,record in zip(requests,launches,records,strict=True):
        if not re.fullmatch(r'pro121-merge:(?: [0-9]{1,2}){7}',record):
            raise ValueError('malformed merge record')
        i,mode,n,depth,generation,repair,drained = map(int,record.split()[1:])
        if i!=src[0] or mode!=decide(req,src,pending) or max(repair,drained)>1:
            raise ValueError('wrong coalescing decision')
        if mode==HOLD:
            if n or repair or src[9] or src[10] or i%6==5:
                raise ValueError('held frame has a copy or is a stop')
            held.append(i)
            pending+=1
            peak=max(peak,pending)
        else:
            if drained or not src[10] or not (8<=n<=15 if repair else n==8):
                raise ValueError('incomplete envelope')
            if repair:
                repairs.append(i)
            if mode==FALLBACK:
                fallback.append(i)
            strips+=n
            pending=0
            shown=i+1
            ordered.append(src[10])
        if (pending,shown)!=(depth,generation):
            raise ValueError('wrong pending depth or ordered generation')
        if drained:
            interrupted.append(i)
            pending=0
        if i%6==5:
            if shown!=i+1 or pending:
                raise ValueError('stale stop')
            stop_x.append(src[2])
    return dict(held=held, copies=len(ordered), peak=peak, fallback=fallback,
                repairs=repairs, interrupted=interrupted, stops=stop_x,
                last_generation=shown, scripted_bytes=strips*1056*96*4,
                ordered_gap_us=stats([b-a for a,b in zip(ordered,ordered[1:])]))
