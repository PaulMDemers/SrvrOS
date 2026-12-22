"""Counterfactual Pro front-buffer retries, with no real timer or display."""
from dataclasses import dataclass
import json
from pathlib import Path
import sys

from pro121_glide import measure, eligible, stats, LINE, CLOCK, VTOTAL

# Times in microseconds. Preserve the measured loop as an external input.
US = CLOCK*1000
ACTIVE = 3500
STOP = 20000
STRIDE = 1056*96


@dataclass(frozen=True)
class Move:
    generation: int
    x: int
    compose: int
    query: int
    line: int
    bracket: int
    cost: int


@dataclass(frozen=True)
class Result:
    image: Move
    outcome: str
    delay: int
    attempts: int


def trace(text):
    report = measure(text)
    if report['coalescing']:
        raise ValueError('replay requires an original copy for every move')
    if any(g['rejected'] for g in report['groups']):
        raise ValueError('replay requires qualified scanline triples')
    moves = []
    for row in text.splitlines():
        if row.startswith('pro121-glide:'):
            n, _, x, a, _, _, c, line, d, _, fence, *_ = map(int,row.split()[1:])
            moves.append(Move(n,x,a,c,line,d-c,fence-c+1))
    return moves


def phases(m, delay):
    # A new virtual sample can land anywhere in the original query bracket
    # plus one uncertain line. Never use a predicted single line as a grant.
    if not delay:
        return (m.line,)
    lo = (delay-m.bracket-1)*US//LINE
    hi = ((delay+m.bracket+1)*US+LINE-1)//LINE
    return tuple((m.line+i)%VTOTAL for i in range(lo,hi+1))


def attempt(m, policy, *, final, lag=0, lost=False, replacement=None):
    """One active retry, up to two after release. A missed callback is inert."""
    if (policy not in ('tick','target') or type(lag) is not int or lag < 0 or
            not 0 <= m.line < VTOTAL or not 0 <= m.bracket <= 50 or m.cost <= 0 or
            (replacement is not None and (replacement < 0 or final))):
        raise ValueError('invalid simulation input')
    delay = 0
    limit = STOP if final else ACTIVE
    attempts = 0
    while True:
        if replacement is not None and delay >= replacement:
            return Result(m,'superseded',replacement,attempts)
        lines = phases(m,delay)
        if not (delay and lost) and all(map(eligible,lines)):
            latest = max(p-VTOTAL if p>=1090 else p for p in lines)
            late = (m.cost+20)*US >= (311-latest)*LINE
            return Result(m,'late' if late else 'fit',delay,attempts)
        if attempts == (2 if final else 1) or (delay and lost):
            break
        if policy == 'tick':
            due = delay+10000
        else:
            # Aim a quarter millisecond inside the next opening.
            advanced = delay*US//LINE
            distance = (1090-m.line-advanced)%VTOTAL or VTOTAL
            due = ((advanced+distance)*LINE+US-1)//US+250
        if due+lag > limit:
            break
        delay = due+lag
        attempts += 1
    if final:
        # A software watchdog is assumed to run at STOP. It cannot force a
        # stalled CPU to run. Ordinary redraw may tear and is never a fit.
        return Result(m,'fallback',STOP,attempts)
    return Result(m,'pending',delay,attempts)


def image(m):
    # One label per pixel inside the envelope. A generation marker catches
    # stale copies even on returns to the same horizontal coordinate.
    offset = 2*(m.x-128)
    row = bytes(offset)+bytes([1+m.generation%255])*1024+bytes(32-offset)
    return row*768


def deliver(front, result, *, interrupt=8, repair=True):
    if result.outcome not in ('fit','late','fallback') or not 0 <= interrupt <= 8:
        raise ValueError('invalid delivery')
    source = image(result.image)
    for i in range(interrupt):
        front[i*STRIDE:(i+1)*STRIDE] = source[i*STRIDE:(i+1)*STRIDE]
    if interrupt < 8:
        if not repair:
            return 'pending_repair'
        # Redraw the complete envelope. Never count a repair as tear-free.
        front[:] = source
        return 'repair'
    return result.outcome


def simulate(moves, policy, lag=0, lost=False):
    if not moves:
        raise ValueError('empty trajectory')
    # End the drag after each possible generation, including equal x values.
    stops = [attempt(m,policy,final=True,lag=lag,lost=lost) for m in moves]
    active = [attempt(m,policy,final=False,lag=lag,lost=lost,
                      replacement=n.compose-m.query) for m,n in zip(moves,moves[1:])]
    committed = [r for r in active if r.outcome in ('fit','late')]
    committed.append(stops[-1])
    front = bytearray(8*STRIDE)
    for i, stop in enumerate(stops):
        # Fork from the last completed frame at every possible release.
        final = front.copy()
        deliver(final, stop)
        if final != image(moves[i]):
            raise ValueError('stale final pixels')
        if i < len(active) and active[i].outcome in ('fit','late'):
            deliver(front, active[i])
    times = [r.image.query+r.delay for r in committed]
    overlap = sum(r.image.query+r.delay+r.image.cost > n.compose
                  for r,n in zip(active,moves[1:]) if r.outcome in ('fit','late'))
    return dict(policy=policy,lag_us=lag,missing_resample=lost,
                verified_stops=len(stops),
                active_recovered=sum(bool(r.attempts) for r in committed[:-1]),
                superseded=len(moves)-len(committed),overlaps=overlap,
                launch_gap_us=stats([b-a for a,b in zip(times,times[1:])]),
                last_x=stops[-1].image.x,last_delay_us=stops[-1].delay,
                last_outcome=stops[-1].outcome,
                all_stops={k:sum(r.outcome==k for r in stops) for k in ('fit','late','fallback')},
                stop_to_order_us=stats([r.delay+r.image.cost for r in stops]))


if __name__=='__main__':
    data = trace(Path(sys.argv[1]).read_text())
    print(json.dumps([simulate(data,p,j,l) for p in ('tick','target')
                      for j,l in ((0,False),(500,False),(8000,False),(0,True))],indent=2))
