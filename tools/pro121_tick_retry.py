"""Offline vetoes for already-deferred drag updates. No timer or display access."""
import argparse
import hashlib
import json
from fractions import Fraction
from pathlib import Path
from statistics import median

from pro121_retry import fits, retry_report

DIGEST = 'f61cbe87515e4dddde8bd8aa5509d8d56ac9b895521ea38ea57337249db6f15d'
TICK = 10_000
TURN = 1646


def load(path):
    data = path.read_bytes()
    if hashlib.sha256(data).hexdigest() != DIGEST:
        raise ValueError('Expected original 5582359366448342 exit receipt')
    rows = retry_report(data.decode())['pairs']
    if len(rows) != 42 or any(p['phase'] != 4 for p in rows):
        raise ValueError('Unexpected drag population')
    return rows


def proxy(p):
    # Relative to the first query START. This retrospective input includes
    # syscall entry overhead and cannot be read by the live decision maker.
    s = p['spans']['sleep']
    return s['start'] + s['blocked']


def estimate(history, first):
    # No present pair outcomes, second-sample geometry or duration here.
    rate = median(Fraction(p['spans']['compose']['elapsed'], p['last']['bytes'])
                  for p in history)
    residual = median(p['gap']-proxy(p)-p['spans']['compose']['elapsed']
                      for p in history)
    return round(rate*first['bytes']), round(residual)


def next_wake(tick, entry):
    # An edge at or before sleep entry cannot complete the new one-tick wait.
    return entry+1+(tick-entry-1) % TICK


def admits(first, gap, tolerance=0):
    """Keep a retry if at least one modeled gap permits both rounded lines.

    This is only a veto. An actual upload would still need a fresh sample.
    The tolerance interval is continuous and includes its endpoints.
    """
    if tolerance < 0 or gap <= tolerance:
        raise ValueError('Invalid interval')
    lo, hi = (gap-tolerance)*537, (gap+tolerance)*537
    for step in range(lo//5440, hi//5440+1):
        line = (first['line']+step) % TURN
        if fits(first,line,50) and (lo <= step*5440 or fits(first,(line+1)%TURN,50)):
            return True
    return False


def classify(first, tick, calibration):
    """Only the first geometry, simulated tick and past-derived estimates enter."""

    choices = {'fixed': True, 'early_half': tick <= TICK//2}
    if calibration:
        compose, other, fixed = calibration
        for name, gap, tolerance in (
                ('median',tick+fixed+other,0),
                ('scaled',tick+compose+other,0),
                ('scaled_500',tick+compose+other,500),
                ('scaled_1000',tick+compose+other,1000),
                ('scaled_2000',tick+compose+other,2000)):
            choices[name] = admits(first,gap,tolerance)
    else:
        # Keep the existing decision until a cost observation is available.
        choices.update(dict.fromkeys(('median','scaled','scaled_500','scaled_1000','scaled_2000'),True))
    # Close to sleep entry, a phase estimate can refer to the wrong tick.
    # Keep the retry if either wake could help. Never authorize an upload.
    choices['edge_250'] = choices['scaled_1000']
    if not choices['edge_250']:
        distance = tick-first['age']-5
        if distance <= 250 or distance > TICK-250:
            alternate = tick + (TICK if distance <= 250 else -TICK)
            choices['edge_250'] = admits(first,alternate+compose+other,1000)
    return choices


def calibrate(history, first):
    if not history:
        return None
    return (*estimate(history,first),round(median(p['spans']['compose']['elapsed'] for p in history)))


def score(rows, *, offset=0, train=0, freeze=False):
    """Replay in receipt order. Only retained retries supply new training data."""
    result = {}
    for i,p in enumerate(rows):
        if i < train:
            continue
        first = p['first']
        tick = next_wake(proxy(p)+offset, first['age']+5)
        for policy in classify(first,tick,None):
            model = result.setdefault(policy,dict(history=list(rows[:train]),kept=[],lost=[],
                avoided=[],false=[],false_gap_us=0))
            keep = classify(first,tick,calibrate(model['history'],first))[policy]
            category = ('kept' if keep else 'lost') if p['fit'] else ('false' if keep else 'avoided')
            model[category].append(i)
            if keep:
                if not freeze:
                    model['history'].append(p)
                if not p['fit']:
                    model['false_gap_us'] += p['gap']
    for model in result.values():
        del model['history']
    return result


def counts(model):
    return {key:len(model[key]) for key in ('kept','lost','avoided','false')}


def phase_sweep(rows, split, offset=0):
    """Vary only tick phase. Hold later damage and post-wake work fixed.

    Translate the observed second line by the change in wake time. If
    quantization can change the result, leave that point unscored.
    This does not simulate new input arriving during a longer wait.
    """
    totals = {}
    for p in rows[split:]:
        first = p['first']
        calibration = calibrate(rows[:split], first)
        last = p['last']
        for phase in range(0,TICK,100):
            tick = next_wake(phase,first['age']+5)
            choices = classify(first,next_wake(phase+offset,first['age']+5),calibration)
            delta = (tick-proxy(p))*537
            outcomes = {fits(last,(last['line']+step)%TURN,last['age'])
                        for step in (delta//5440,(delta+5439)//5440)}
            for policy,keep in choices.items():
                group = totals.setdefault(policy,dict(kept=0,lost=0,false=0,avoided=0,uncertain=0))
                if len(outcomes)>1:
                    group['uncertain']+=1
                elif True in outcomes:
                    group['kept' if keep else 'lost']+=1
                else:
                    group['false' if keep else 'avoided']+=1
    return totals


def replay(rows):
    full = score(rows)
    split = len(rows)//2
    # Hold calibration fixed for phase-error comparisons. No second-half
    # outcome updates, including when the predictor would permit a retry.
    frozen = score(rows, train=split, freeze=True)
    sensitivity = {}
    for error in (-1000,-500,-250,-100,-50,0,50,100,250,500,1000):
        runs = score(rows,offset=error,train=split,freeze=True)
        sensitivity[error] = {name: counts(m) for name,m in runs.items()}
    stress = {e:phase_sweep(rows,split,e) for e in (-500,-250,-100,100,250,500)}
    return dict(pairs=len(rows),cold=full,split=split,frozen=frozen,synthetic_error_us=stress,
                phase_error_us=sensitivity,synthetic=phase_sweep(rows,split),
                proxy_us=[proxy(p) for p in rows])


if __name__=='__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('exit_log',type=Path)
    print(json.dumps(replay(load(parser.parse_args().exit_log)),indent=2))
