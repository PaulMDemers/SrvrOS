"""Fork the selective run at every possible drag release, using only RAM."""
from pathlib import Path
import json
import sys

from pro121_coop import measure, selective_delay, eligible, stats
from pro121_glide_retry import Move, Result, phases, deliver, image, STRIDE


def replay(text, *, jitter=0, refused=False, verify_pixels=False):
    proof = measure(text)
    hand = proof['handoff']
    if (not proof['selective'] or hand['stops'] or hand['invalid'] or
            proof['controls'] or type(jitter) is not int or jitter < 0):
        raise ValueError('expected original qualified selective-wait trace')

    def records(kind):
        return [list(map(int,l.split()[1:])) for l in text.splitlines()
                if l.startswith('pro121-'+kind+':')]

    front = bytearray(8*STRIDE) if verify_pixels else None
    results = []
    for src, gap in zip(records('glide'),records('handoff'),strict=True):
        i,q,line,end,begin,_,finish,*_ = gap
        wait = selective_delay(i,-1 if refused else line,end-q,begin-q,stop=True)
        elapsed = begin-q+wait+(jitter if wait else 0)+src[6]-finish
        # Preserve measured query overhead and charge the whole copy allowance.
        move = Move(i,src[2],src[3],q,line,max(end-q,src[8]-src[6]),1545)
        order = elapsed+move.cost
        fit = not refused and order<=20000 and all(map(eligible,phases(move,elapsed)))
        outcome = 'fit' if fit else 'fallback'
        if verify_pixels:
            # A stopped branch must replace even a previous frame at equal x.
            previous = Move(i+96,move.x,0,0,0,0,0)
            front[:] = image(previous)
            deliver(front,Result(move,outcome,elapsed,int(wait>0)))
            if front != image(move):
                raise ValueError('stale final envelope')
        results.append(dict(index=i,x=move.x,wait=wait,order=order,fit=fit))
    return dict(simulated=True,live_allowed=False,jitter_us=jitter,refused=refused,
                verified_images=len(results) if verify_pixels else 0,
                fits=sum(r['fit'] for r in results),last=results[-1],
                waits=sum(bool(r['wait']) for r in results),
                order_us=stats([r['order'] for r in results]),
                over_20ms=sum(r['order']>20000 for r in results))


if __name__=='__main__':
    log = Path(sys.argv[1]).read_text()
    print(json.dumps([replay(log,jitter=t,refused=missing,verify_pixels=t==0)
                      for t,missing in ((0,False),(500,False),(8000,False),(20000,False),(0,True))],indent=2))
