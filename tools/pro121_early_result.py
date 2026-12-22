"""Independently check virtual scanout and guest HPET receipts."""
from collections import Counter
import json
from pathlib import Path
import sys

from pro121_deadline_result import SHORT
from pro121_scanline import LINE, CLOCK, VTOTAL

# Line, query width and next composition start from 68c73db79a93b2ed.
ORIGINS = [(806,12,5342),(805,11,5320),(801,11,5335),(801,11,5618),
           (831,11,4978),(789,12,5357),(787,11,5356),(786,12,5338),
           (783,11,5349),(779,12,5357),(777,11,5357),(774,11,5355),(772,12,5361)]
LEADS = range(0,801,200)


def verify_phase(case, begin, end):
    line, width, replacement = ORIGINS[case]
    if not width < begin <= end:
        raise ValueError('invalid sample times')
    low = line+(begin-width-1)*1000*CLOCK//LINE
    high = line+((end+1)*1000*CLOCK+LINE-1)//LINE
    danger = low<1090 or high>=VTOTAL+157
    flags = (end>3500) + 2*danger + 4*(end-begin>50 or high-low>10) + 8*(end>=replacement)
    return low, high, flags


def parse(text):
    lines = text.splitlines()
    if (len(lines)!=135 or lines[0]!='KVM deadline fixture' or
            not lines[1].startswith('caps ') or lines[2]!='timeout recovered' or
            lines[-1]!='PASS restored'):
        raise ValueError('incomplete VM evidence')
    tag,ticks,span,slices = lines[3].split()
    if (tag!='tick' or int(slices)<=0 or int(ticks)<10 or
            not 9500 <= int(span)/(int(ticks)-1) <= 10500):
        raise ValueError('bad tick or load')
    groups = {}
    last = tick = 0
    for n,record in enumerate(lines[4:-1]):
        row = record.split()
        i,g,start,due,irq,wake,ran,before,after,lead,begin,end,lo,hi,flags = map(int,row[1:])
        case,step = divmod(n%65,5)
        loaded = n>=65
        shift = (step+case)%5
        target,remaining = SHORT[case]
        if (row[0]!='sample' or n!=i or g!=n+3 or lead!=200*(4-shift if loaded else shift)
                or due-start!=remaining-lead or not last<=start<due<=irq<=wake<=ran
                or not tick<=before<=after<=int(ticks)
                or begin<ran-start+target-remaining
                or (lo,hi,flags)!=verify_phase(case,begin,end)):
            raise ValueError(f'unverified sample {n}')
        last,tick = start+end-(target-remaining),after
        group = 'loaded' if loaded else 'idle'
        c = groups.setdefault(group,{}).setdefault(lead,Counter())
        c.update(total=1,fit=int(flags==0),late=flags&1,phase=(flags>>1)&1,
                 uncertain=(flags>>2)&1,stale=flags>>3,between=int(before==after))
    return groups


if __name__=='__main__':
    total = {}
    for path in sys.argv[1:]:
        for group,results in parse(Path(path).read_text()).items():
            for lead,counts in results.items():
                total.setdefault(group,{}).setdefault(lead,Counter()).update(counts)
    print(json.dumps(total,sort_keys=True))
