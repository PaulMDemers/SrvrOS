"""Phase sensitivity for Pro dragging. Native counters have no per-retry timeline."""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess

from pro121_motion import analyze
from pro121_scanline import VTOTAL

ROOT = Path(__file__).resolve().parents[1]
EXIT_SHA256 = '0f09affcb73c2b7ce4cdbe7d05beb68e28ecd3046c74f99945c17139d4b462b1'


def evidence(path):
    raw = path.read_bytes()
    if hashlib.sha256(raw).hexdigest() != EXIT_SHA256:
        raise ValueError('Expected original c771a4e287fbd802 interactive exit log')
    result = analyze(raw.decode())
    r = result['rows'][11]
    return dict(retries=r['retries'], missed=r['missed'], merged=r['merged'],
                missed_and_merged_bounds=[max(0, r['missed']+r['merged']-r['retries']),
                                          min(r['missed'], r['merged'])],
                gap_sum_us=r['gap_sum'], gap_mean_us=r['gap_mean_us'], gap_max_us=r['gap_max'])


def fixture():
    lines = iter(subprocess.check_output([ROOT/'build/tests/pro121-drag'], text=True).splitlines())
    cases = {}
    for header in lines:
        name, *fields = header.split()
        x, y, w, h, stale, fits, retries = map(int, fields)
        bands = {}
        for count in (1, 2, 4, 8, 16):
            n, *pairs = next(lines).split()
            if int(n) != count or len(pairs) != count:
                raise ValueError('Incomplete bands')
            bands[count] = [tuple(map(int, pair.split(':'))) for pair in pairs]
        cases[name] = dict(rect=[x,y,w,h], bottom=(2*(y+h)+7)//8*8, stale=stale,
                           bands=bands, reference=(fits,retries))
    return cases


def available(case, count, ordered, age, extra=0):
    # Every write starts after the previous scan of the entire rectangle.
    # All strips target the SAME refresh. No assumed minimum copy duration.
    parts = case['bands'][count]
    deadlines = parts if ordered else [(parts[0][0], parts[-1][1])]
    start = case['bottom'] + 2
    return {line % VTOTAL for line in range(start, VTOTAL + parts[0][0])
            if all((line+9)*5440 + (cost+age+extra)*537 < (VTOTAL+top)*5440
                   for top, cost in deadlines)}


def survives(starts, allowed, first_us, last_us):
    # Include both quantization endpoints, including when the interval wraps.
    lo, hi = first_us*537//5440, (last_us*537+5439)//5440
    return {line for line in starts
            if all((line+delta) % VTOTAL in allowed for delta in range(lo, hi+1))}


def sweep(case, gaps, count=1, ordered=False, next_case=None, age=5, extra=0):
    immediate = available(case,count,ordered,age,extra)
    predicted = available(case,count,ordered,50,extra)
    retry = survives(set(range(VTOTAL))-immediate, predicted, 10000+age, 10000+age)
    if (count,age,extra)==(1,5,0) and (len(immediate),len(retry)) != case['reference']:
        raise ValueError('Mismatch with compositor planner')
    actual = available(next_case or case,count,ordered,age,extra)
    return dict(fits=len(immediate), retries=len(retry),
                recoveries={gap:len(survives(retry,actual,gap,gap)) for gap in gaps},
                robust=len(survives(retry,actual,min(gaps),max(gaps))))


def long_gaps(case, native):
    # The sum bounds how many queries must be at least 12 ms apart.
    # No pairing with misses or assumption of a particular distribution.
    threshold = 12000
    maximum = native['gap_max_us']
    excess = native['gap_sum_us'] - native['retries']*(threshold-1)
    if maximum < threshold:
        return dict(min_count=0)
    minimum = (excess+maximum-threshold)//(maximum-threshold+1)
    # Overapproximate: union every accepted first-sample age, allow
    # any second age and up to 50 us of variation in sample placement.
    starts = set()
    predicted = available(case,1,False,50)
    for age in range(51):
        starts |= survives(set(range(VTOTAL))-available(case,1,False,age),
                           predicted,10000+age,10000+age)
    best = available(case,1,False,0)
    lo = (threshold-50)*537//5440
    hi = ((maximum+50)*537+5439)//5440
    shifts = {step % VTOTAL for step in range(lo,hi+1)}
    possible = sum(any((dest-start)%VTOTAL in shifts for dest in best) for start in starts)
    return dict(min_count=max(1,minimum), possible_help_starts=possible,
                allowed_help_starts=len(starts))


def report(cases, native):
    gaps = [10000,10500,11000,12000,round(native['gap_mean_us']),16675,native['gap_max_us']]
    base = cases['help']
    return dict(native=native, scenarios_us=gaps, long_gaps=long_gaps(base,native),
                sizes={name:sweep(case,gaps) for name,case in cases.items()},
                growth={name:sweep(base,gaps,next_case=cases[name]) for name in ('wider','diagonal')},
                bands={mode:{n:sweep(base,gaps,n,ordered) for n in base['bands']}
                       for mode,ordered in [('shared',False),('ordered',True)]},
                overhead={us:sweep(base,gaps,4,True,extra=us) for us in (250,500,1000)},
                stale_pixels={name:c['stale'] for name,c in cases.items()})


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('exit_log',type=Path)
    print(json.dumps(report(fixture(),evidence(parser.parse_args().exit_log)),indent=2))
