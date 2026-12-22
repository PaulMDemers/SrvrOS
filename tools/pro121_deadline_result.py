"""Validate one disposable Q35 deadline run. Times are guest PM microseconds."""
from pathlib import Path
import json
from statistics import median
import sys

# Original target from query, time still remaining on entry, in trace order.
SHORT = [(3128,2075),(3138,2088),(3178,2132),(3178,2134),(2874,1815),
         (3300,2257),(3320,2284),(3330,2289),(3361,2325),(3401,2358),
         (3421,2382),(3452,2407),(3472,2434)]
DELAYS = list(range(1000,3501,500))*4+[r for _,r in SHORT]


def stats(values):
    return dict(median=median(values), maximum=max(values))


def parse(text, *, first_generation=3, earliest=0):
    lines = text.splitlines()
    if lines[2:3]!=['timeout recovered']:
        raise ValueError('no timeout recovery')
    del lines[2]
    if (len(lines)!=2*len(DELAYS)+4 or lines[0]!='KVM deadline fixture' or
            not lines[1].startswith('caps ') or lines[-1]!='PASS restored'):
        raise ValueError('incomplete VM run')
    tag,t,span,work = lines[2].split()
    ticks = int(t)
    if tag!='tick' or ticks<10 or int(work)<=0 or not 9500*(ticks-1)<=int(span)<=10500*(ticks-1):
        raise ValueError('missing load or tick drift')
    result = dict(ticks=ticks, mean_tick_us=round(int(span)/(ticks-1),2), load_slices=int(work))
    last, last_tick = earliest, 0
    for group in ('idle','loaded'):
        irq,ready,resume = [],[],[]
        between = fits = 0
        for i,delay in enumerate(DELAYS):
            index = i+(len(DELAYS) if group=='loaded' else 0)
            row = lines[3+index].split()
            n,gen,start,due,entry,wake,ran,before,after = map(int,row[1:])
            if (row[0]!='sample' or n!=index or gen!=n+first_generation or due-start!=delay or
                    not last<=start<due<=entry<=wake<=ran or
                    not last_tick<=before<=after<=ticks):
                raise ValueError('invalid delivery or clock order')
            last,last_tick = ran,after
            between += before==after
            irq.append(entry-due)
            ready.append(wake-due)
            resume.append(ran-due)
            if i>=24:
                fits += SHORT[i-24][0]+ran-due<=3500
        if not between:
            raise ValueError('no sub-tick completion')
        result[group]=dict(count=len(DELAYS),between_ticks=between,irq_error_us=stats(irq),
                           ready_error_us=stats(ready),resume_error_us=stats(resume),
                           projected_within_3500us=fits,projected_total=len(SHORT))
    return result


if __name__=='__main__':
    print(json.dumps(parse(Path(sys.argv[1]).read_text()),indent=2))
