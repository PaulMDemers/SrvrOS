"""Verify paired Pro drag decisions and partition their query-to-query gaps."""
import argparse
from collections import Counter
import json
from pathlib import Path
import re
from pro121_motion import analyze

SHAPE = 'line age left right top bottom count rows bytes cost'.split()
SPAN = 'start end blocked ready'.split()


def check(ok, reason):
    if not ok:
        raise ValueError(reason)


def fits(shape, line, age):
    elapsed = (line-shape['bottom']) % 1646
    remaining = 1646 - (shape['bottom']-shape['top']) - elapsed - 9
    return elapsed >= 2 and remaining*5440 > (shape['cost']+age)*537


def shape(values):
    s = dict(zip(SHAPE,values))
    check(0 <= s['line'] < 1646 and 0 <= s['age'] <= 50, 'invalid sample')
    check(0 <= s['left'] < s['right'] <= 2560 and 0 <= s['top'] < s['bottom'] <= 1600
          and not (s['top']%8 or s['bottom']%8 or s['left']%2 or s['right']%2), 'bad extent')
    check(1 <= s['count'] <= 16 and 2*s['count'] <= s['rows'] <= s['count']*(s['bottom']-s['top']) and not s['rows']%2
          and 8*s['rows'] <= s['bytes'] <= (s['right']-s['left'])*s['rows']*4
          and s['bytes']%16 == 0, 'bad damage')
    unit = 2*1024*768*4
    cost = 245+50+s['count']*29+(s['rows']*29+47)//48+(s['bytes']*1928+unit-1)//unit
    if s['count']==1:
        check((s['right']-s['left'])*s['rows']*4==s['bytes'] and
              s['bottom']-s['top']-s['rows']<=12, 'single rectangle mismatch')
    check(cost==s['cost'], 'cost mismatch')
    return s


def pair(values, index):
    check(len(values)==39 and min(values)>=0, 'invalid retry length or sign')
    n,phase,gap,complete,merged,fit,original = values[:7]
    check(n==index and phase in (2,4) and max(merged,fit,original)<=1, 'invalid retry identity')
    a,b = shape(values[7:17]),shape(values[17:27])
    check(b['left']<=a['left'] and b['right']>=a['right'] and b['top']<=a['top']
          and b['bottom']>=a['bottom'] and b['bytes']>=a['bytes'], 'damage lost')
    delta = (a['age']+10000)*537
    check(not fits(a,a['line'],a['age']) and all(fits(a,(a['line']+d)%1646,50)
          for d in (delta//5440,(delta+5439)//5440)), 'invalid deferral')
    check(original==fits(a,b['line'],b['age']) and
          fit==(b['bytes']<16384000 and fits(b,b['line'],b['age'])), 'retry decision mismatch')
    end = a['age']
    spans = {}
    for name,pos in [('sleep',27),('work',31),('compose',35)]:
        s = dict(zip(SPAN,values[pos:pos+4]))
        elapsed = s['end']-s['start']
        check(end<=s['start'] and s['blocked']+s['ready']<=elapsed, 'invalid scheduler interval')
        s['elapsed'] = elapsed
        s['residual'] = elapsed-s['blocked']-s['ready']
        spans[name]=s
        end=s['end']
    check(end<=gap and gap+b['age']<=complete<90_000_000, 'invalid completion')
    outcome = 'recovered' if fit else 'damage_decisive' if original else 'original_also_missed'
    return dict(delta_bytes=b['bytes']-a['bytes'],delta_cost_us=b['cost']-a['cost'],
                extra_lines=b['bottom']-a['bottom']+a['top']-b['top'],
                index=n,phase=phase,first=a,last=b,gap=gap,complete=complete,merged=merged,
                fit=fit,original_fit=original,outcome=outcome,spans=spans,
                outside_us=gap-sum(s['elapsed'] for s in spans.values()))


def retry_report(text, *, vm=False, extras=None):
    motion = analyze(text,vm=vm,sweep=extras is not None)
    summary = re.findall(r'pro121-retry-end: v=1 count=(\d+) dropped=0 bad=0 pending=0 control=(\d+) blocked=(\d+) ready=(\d+)\s',text)
    check(len(summary)==1 and text.count('pro121-retry-end:')==1, 'missing or incomplete trace')
    count,elapsed,blocked,ready = map(int,summary[0])
    check(0<elapsed and blocked+ready<=elapsed and count<=160, 'invalid control')
    lines = re.findall(r'pro121-retry: ([^\r\n]+)',text)
    check(len(lines)==count==text.count('pro121-retry:'), 'truncated pairs')
    pairs = [pair(list(map(int,line.split())),i) for i,line in enumerate(lines)]
    for phase in (2,4):
        rows = [r for r in pairs if r['phase']==phase]
        aggregate = motion['rows'][phase*3-1]
        overflow = [] if extras is None else extras[phase]
        for key, field in [('retries',None), ('recovered','fit'), ('merged','merged')]:
            total = len(rows) if field is None else sum(r[field] for r in rows)
            check(total+sum(r[key] for r in overflow)==aggregate[key], 'retry count mismatch')
        for key in ('gap','complete'):
            times = [r[key] for r in rows]
            check(sum(times)+sum(r[key+'_sum'] for r in overflow)==aggregate[key+'_sum'] and
                  max(times+[r[key+'_max'] for r in overflow],default=0)==aggregate[key+'_max'],
                  'duration mismatch')
    groups = {}
    for outcome in sorted({p['outcome'] for p in pairs}):
        group = [p for p in pairs if p['outcome']==outcome]
        means = {k:sum(p[k] for p in group)/len(group)
                 for k in ('gap','complete','delta_bytes','delta_cost_us','extra_lines','outside_us')}
        for span in ('sleep','work','compose'):
            for key in ('elapsed','blocked','ready','residual'):
                means[f'{span}_{key}_us'] = sum(p['spans'][span][key] for p in group)/len(group)
        groups[outcome] = means
    motion.update(means=groups,control_us=[elapsed,blocked,ready],pairs=pairs,
                  outcomes=dict(Counter(r['outcome'] for r in pairs)))
    return motion


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('log',type=Path)
    print(json.dumps(retry_report(parser.parse_args().log.read_text()),indent=2))
