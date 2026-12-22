"""Estimate coverage of early entries, holding each baseline's launch cadence fixed."""
import json
from pathlib import Path
import sys

from pro121_burst_trace import stats
from pro121_coop import measure, offset, stagger_delay
from pro121_scanline import CLOCK, LINE, VTOTAL


def coverage(text):
    original = measure(text)
    if original['controls'] or original['stagger'] or any(g['rejected'] for g in original['motion']['groups']):
        raise ValueError('need an unstaggered native trace with qualified launch brackets')
    launches = [int(s.split()[8]) for s in text.splitlines() if s.startswith('pro121-glide: ')]
    entries = [row['entry_us'] for row in original['callbacks']]
    earliest, latest = min(entries), max(entries)
    # Count opportunities with a similar remaining wait to the first physical
    # run across the whole worker-entry range. No assumption of a second hit.
    def sweep(stagger):
        lines = [(line + (stagger_delay(i)*1000*CLOCK//LINE if stagger else 0)) % VTOTAL
                 for i, line in enumerate(launches)]
        waits = [789+latest <= offset(i) <= 1382+earliest for i in range(VTOTAL)]
        counts = [sum(waits[(line+phase)%VTOTAL] for line in lines) for phase in range(VTOTAL)]
        return dict(opportunities=stats(counts), empty_phases=counts.count(0), original_phase=counts[0])
    return dict(simulated=True, entry_us=[earliest,latest], phase_count=VTOTAL,
                unchanged=sweep(False), staggered=sweep(True))


if __name__ == '__main__':
    print(json.dumps(coverage(Path(sys.argv[1]).read_text()), indent=2))
