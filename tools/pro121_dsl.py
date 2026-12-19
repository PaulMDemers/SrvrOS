"""Verify the boot-only pipe A counter trace. Never authorize live presentation."""
import argparse
import json
from pathlib import Path
import re

from intel_display_capture import pro121_session
from pro121_exclusion import audit, receipt
from pro121_scanline import CLOCK, LINE, VTOTAL

HEADER = re.compile(r'pro121-dsl: v=1 start=(\d+) attempts=(\d+) ok=(\d+) torn=(\d+) '
                    r'wraps=(\d+) edges=(\d+) width=(\d+) gap=(\d+) count=(\d+) overflow=0 writes=0 grant=0')
POINT = re.compile(r'pro121-dsl: i=(\d+) begin=(\d+) end=(\d+) line=(\d+) frame=(\d+)')


def trace(text, before, after):
    rows = [line for line in text.splitlines() if line.startswith('pro121-dsl:')]
    header = HEADER.fullmatch(rows[0]) if rows else None
    if not header:
        raise ValueError('missing or incomplete trace')
    start, attempts, ok, torn, wraps, edges, width, gap, count = map(int, header.groups())
    if not (0 < before <= start < start+20000 <= after and 40 <= count == len(rows)-1 <= 64
            and count <= ok <= attempts == ok+torn <= 2000 and 1 <= wraps <= 2
            and 1 <= edges <= 2 and torn <= edges and width <= 50 and 10 <= gap <= 50):
        raise ValueError('invalid capture bounds, coverage or counter totals')
    points, crossings, changes = [], [], []
    for i, row in enumerate(rows[1:]):
        match = POINT.fullmatch(row)
        if not match:
            raise ValueError('invalid anchor')
        index, begin, end, line, frame = map(int, match.groups())
        if not (i == index and start <= begin < start+20000 and begin <= end <= after
                and end-begin <= width and line < VTOTAL and frame < 2**32):
            raise ValueError('anchor outside observation')
        if points:
            old, finish, last, prior = points[-1]
            if not (finish <= begin and 10 <= begin-old <= 500+gap):
                raise ValueError('missing or reordered anchors')
            delta = (frame-prior) % 2**32
            if delta > 1 or ((line < last or delta) and begin-old > gap):
                raise ValueError('unbracketed transition')
            if line < last:
                crossings.append([last, line])
            if delta:
                changes.append([last, line])
        points.append((begin, end, line, frame))
    if (len(changes) != edges or len(crossings) != wraps or
            points[0][0]-start > gap or start+20000-points[-1][0] > gap+1):
        raise ValueError('counter or interval mismatch')

    # Unwrap DSL independently of the frame increment. For each anchor,
    # infer the interval of possible times for the same line-zero origin.
    # Include one microsecond of timestamp quantization and one line of phase.
    period = LINE / (CLOCK*1000)
    turn = 0
    last = 0
    origins = []
    for begin, end, line, _ in points:
        if line < last:
            turn += VTOTAL
        last = line
        offset = (turn+line)*period
        origins.append((begin-offset-period, end+1-offset))
    residual = max(0, max(low for low, _ in origins)-min(high for _, high in origins))
    advance = turn+last-points[0][2]
    if advance <= 1:
        raise ValueError('no counter progress')
    low = (points[-1][0]-points[0][1]-1)/(advance+1)
    high = (points[-1][1]-points[0][0]+1)/(advance-1)
    return dict(attempts=attempts, accepted=ok, discarded=torn, anchors=count,
                max_bracket_us=width, max_gap_us=gap, wrap_lines=crossings,
                frame_change_lines=changes, nominal_line_us=period,
                endpoint_line_us=[low, high], excess_phase_us=residual,
                nominal_consistent=residual == 0, live_scheduling_allowed=False,
                native_retirement_allowed=False, native_vtd_allowed=False)


def verify(folder, release):
    evidence = audit(folder, release, require_peers=True)
    if not evidence['software_sealed'] or evidence['native_retirement_allowed']:
        raise ValueError('unexpected submission policy')
    text = receipt(folder, release)
    panel = pro121_session(text, release, require_init=True, require_port=True)
    first, second = panel['rows']['sample']
    result = trace(text, first['end_us'], second['begin_us'])
    return dict(session=folder.name, release=release, **result)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--release', required=True)
    parser.add_argument('session', type=Path)
    args = parser.parse_args()
    result = verify(args.session, args.release)
    print(json.dumps(result, indent=2))
    if not result['nominal_consistent']:
        raise SystemExit('counter phase outside nominal timing envelope')
