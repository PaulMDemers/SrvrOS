"""Compare frozen predictions across measured horizontal drag conditions."""
import argparse
import json
from pathlib import Path
import re

from pro121_phase import phase_report
from pro121_retry import check


def table(text, tag, keys):
    keys = keys.split()
    lines = re.findall(tag+r': ([0-9 ]+)(?=\r?\n|\Z)', text)
    check(len(lines) == text.count(tag+':') == 4, 'incomplete '+tag)
    rows = []
    for i, line in enumerate(lines, 1):
        values = list(map(int,line.split()))
        check(len(values)==len(keys) and values[0]==i, 'bad '+tag)
        rows.append(dict(zip(keys,values)))
    return rows


def sweep_report(text, *, vm=False):
    check(text.count('pro121-sweep-end:') == text.count('pro121-sweep-end: resized=1 bad=0\n') == 1,
          'resize or motion capture failed')
    check(re.findall(r'pro121-sweep-start: (\d+)',text)==list('1234'), 'missing speed prompt')
    rows = table(text, 'pro121-sweep', 'slot width height begin end batches dx dy first last')
    extra = table(text, 'pro121-sweep-extra',
                  'slot retries recovered merged gap_sum gap_max complete_sum complete_max')
    result = phase_report(text, vm=vm, extras={2:extra[:2],4:extra[2:]})
    pairs = result['pairs']
    offset = previous = 0
    for r,e in zip(rows,extra):
        i = r['slot']
        size = (r['width'],r['height'])
        check((size[0]==762 and size[1]>445 if i<=2 else size==(562,445)) and
              (i!=2 or size==(rows[0]['width'],rows[0]['height'])), 'unexpected Help size')
        check(r['batches']>=3 and r['dx']>0 and previous<r['first']<r['last'] and
              r['last']-r['first']<9_000_000, 'missing drag evidence')
        previous = r['last']
        check(offset==r['begin']<=r['end']<=min(offset+24,len(pairs)), 'bad sample range')
        sample = pairs[offset:r['end']]
        offset = r['end']
        check(all(p['phase']==(2 if i<=2 else 4) and
                  r['first']<=p['timing']['start_us']<=r['last'] for p in sample), 'misplaced retry')
        n = e['retries']
        check((not n or len(sample)==24) and max(e['recovered'],e['merged'])<=n and
              e['gap_sum']<=e['complete_sum'] and e['gap_max']<=e['complete_max'], 'bad overflow')
        for key in ('gap','complete'):
            peak = e[key+'_max']
            check(bool(n)==bool(peak) and peak<=e[key+'_sum']<=peak*n, 'bad overflow time')
        speed = r['dx']*1_000_000/(r['last']-r['first'])
        r.update(prompt='slow' if i%2 else 'fast', horizontal_px_s=round(speed,1),
                 sampled=len(sample), additional=e, recovered=sum(p['fit'] for p in sample)+e['recovered'],
                 middle_phase=sum(2200<=p['timing']['phase_us']<=9300 for p in sample),
                 comparison={k:{name:sum(r['begin']<=j<offset for j in ids)
                                for name,ids in model.items()} for k,model in result['predictions'].items()})
    check(offset==len(pairs),'unassigned retries')
    result['conditions'] = rows
    result['faster_second'] = [rows[i+1]['horizontal_px_s']>rows[i]['horizontal_px_s'] for i in (0,2)]
    if vm:
        check(all(result['faster_second']), 'VM speed contrast missing')
    return result


if __name__=='__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('log',type=Path)
    parser.add_argument('--vm',action='store_true')
    args = parser.parse_args()
    print(json.dumps(sweep_report(args.log.read_text(),vm=args.vm),indent=2))
