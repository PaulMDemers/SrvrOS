"""Estimate short waits against the recorded pre-copy queries. No live decisions."""
import json
from pathlib import Path
import sys

from pro121_coop import measure, selective_delay, eligible
from pro121_glide_retry import Move, phases


def replay(text, overshoot=0):
    proof = measure(text)
    hand = proof['handoff']
    if (not hand or proof['selective'] or hand['invalid'] or proof['controls']
            or type(overshoot) is not int or overshoot < 0):
        raise ValueError('expected qualified fixed-gap native handoff trace')

    def rows(kind):
        return [list(map(int,s.split()[1:])) for s in text.splitlines()
                if s.startswith('pro121-'+kind+':')]

    starts = [r[1] for r in rows('stagger')]
    delayed = total = gained = lost = ambiguous = deadline = overlaps = 0
    for src, rec in zip(rows('glide'),rows('handoff'),strict=True):
        i,q,line,end,begin,_,finish,*_ = rec
        delay = selective_delay(i,line,end-q,begin-q)
        delayed += bool(delay)
        total += delay
        # Retain measured notification and query overhead. The old gap
        # itself and the old worker reply are not reused.
        elapsed = begin-q+delay+(overshoot if delay else 0)+src[6]-finish
        width = src[8]-src[6]
        model = Move(i,src[2],src[3],q,line,max(width,end-q),1545)
        late = elapsed+width > 3500
        overlap = i+1 < len(starts) and q+elapsed+model.cost >= starts[i+1]
        deadline += late
        overlaps += overlap
        hits = {eligible(pos) for pos in phases(model,elapsed)}
        ambiguous += len(hits)>1
        fit = hits == {True} and not late and not overlap
        gained += fit and not eligible(line)
        lost += not fit and eligible(line)
    return dict(simulated=True,live_allowed=False,overshoot_us=overshoot,
                delays=delayed,requested_us=total,initial=hand['initial'],
                gained=gained,lost=lost,ambiguous=ambiguous,late=deadline,
                overlaps=overlaps,projected=hand['initial']+gained-lost)


if __name__ == '__main__':
    log = Path(sys.argv[1]).read_text()
    print(json.dumps([replay(log,t) for t in (0,10,100,500,1500,3500)],indent=2))
