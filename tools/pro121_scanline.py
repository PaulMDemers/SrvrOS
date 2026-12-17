"""Offline, whole-batch front-buffer scheduling experiment for MacBookPro12,1."""
import argparse
from collections import Counter
from dataclasses import asdict, dataclass, replace
import json
from pathlib import Path

from intel_display_capture import pro121_session
from pro121_exclusion import receipt
from pro121_graphics_isolation import replay

WIDTH, HEIGHT = 2560, 1600
HTOTAL, VTOTAL = 2720, 1646
CLOCK = 268_500_000  # Preferred EDID clock in Hz, not a measured scanout clock.
LINE = HTOTAL * 10**9  # Divide by CLOCK for nanoseconds. Keep comparisons exact.


@dataclass(frozen=True)
class Batch:
    top: int
    bottom: int
    payload: int
    rows: int
    copies: int


def batch(rectangles):
    """Clip like ui_present_rect. Count overlapping copies separately."""
    top, bottom, payload, rows, copies = HEIGHT, 0, 0, 0, 0
    for x, y, w, h in rectangles:
        if any(type(v) is not int for v in (x, y, w, h)) or w <= 0 or h <= 0:
            raise ValueError('invalid damage')
        left, right = max(0, x), min(WIDTH, x+w)
        first, last = max(0, y), min(HEIGHT, y+h)
        if left >= right or first >= last:
            continue
        top, bottom = min(top, first), max(bottom, last)
        payload += (right-left)*(last-first)*4
        rows += last-first
        copies += 1
    if not copies:
        raise ValueError('no visible damage')
    # Expand only the scanout hazard interval, never the actual writes.
    return Batch(top//8*8, (bottom+7)//8*8, payload, rows, copies)


@dataclass(frozen=True)
class Scenario:
    bytes_per_us: int
    setup_ns: int
    row_ns: int
    jitter_ns: int
    completion_ns: int
    prefetch_lines: int
    trailing_lines: int
    max_age_ns: int

    def __post_init__(self):
        if any(type(v) is not int or v < 0 for v in vars(self).values()) or not self.bytes_per_us:
            raise ValueError('invalid simulation assumptions')

    def cost(self, b):
        transfer = (b.payload*1000 + self.bytes_per_us-1)//self.bytes_per_us
        return (transfer + b.copies*self.setup_ns + b.rows*self.row_ns +
                self.jitter_ns + self.completion_ns)


def decide(b, line, age_ns, scenario):
    """One opportunity only. No wait, resampling, partial batch or native grant."""
    if scenario is None:
        return 'unbounded'
    if (type(line) is not int or not 0 <= line < VTOTAL or
            type(age_ns) is not int or not 0 <= age_ns <= scenario.max_age_ns):
        return 'stale_or_invalid'
    # Require the previous scan of the LAST affected row to have finished
    # even at the start of the sampled line. Deadline is the FIRST affected
    # row of the next generation, even for widely separated rectangles.
    gap = VTOTAL - (b.bottom - b.top)
    elapsed = (line - b.bottom) % VTOTAL
    if elapsed < scenario.trailing_lines or elapsed >= gap:
        return 'scanout'
    # The line may already be ending. Reserve an entire line of uncertainty.
    remaining = gap - elapsed - 1 - scenario.prefetch_lines
    if (age_ns + scenario.cost(b))*CLOCK >= remaining*LINE:
        return 'deadline'
    return 'fits_model'


def workloads():
    def cursor(old, new):
        return [(*old, 16, 16), (*new, 16, 16), (*new, 16, 16)]
    return dict(cursor=cursor((1200, 800), (1216, 816)),
                long_jump=cursor((0, 0), (2544, 1584)),
                window_move=[(256, 320, 1024, 768), (288, 352, 1024, 768)],
                full=[(0, 0, WIDTH, HEIGHT)])


def sweep(scenario, age_ns):
    results = {}
    for name, rects in workloads().items():
        b = batch(rects)
        counts = Counter(decide(b, line, age_ns, scenario) for line in range(VTOTAL))
        results[name] = dict(batch=asdict(b), cost_ns=scenario.cost(b), phases=dict(counts))
    return dict(assumptions=asdict(scenario), age_ns=age_ns, workloads=results)


def timing(display):
    layout = display['inherited_layout']
    if (layout['horizontal_total'], layout['vertical_total'], layout['image_bytes'],
            layout['blank_lines'], layout['tiling']) != (HTOTAL, VTOTAL, WIDTH*HEIGHT*4, 46, 'X'):
        raise ValueError('unexpected inherited mode')
    a, b = [p for p in display['rows']['pipe'] if p['pipe'] == 0]
    first, last = display['rows']['sample']
    if ([row['sample'] for row in (a, b, first, last)] != [0, 1, 0, 1] or
            not all(0 <= p['line'] < VTOTAL for p in (a, b)) or
            not first['begin_us'] <= first['end_us'] < last['begin_us'] <= last['end_us']):
        raise ValueError('inconsistent scanout samples')
    delta = (b['frames'] - a['frames'])*VTOTAL + b['line'] - a['line']
    # Check for overlap allowing sub-line phase and microsecond timestamp rounding.
    low = (last['begin_us'] - first['end_us'] - 1)*1000
    high = (last['end_us'] - first['begin_us'] + 1)*1000
    if delta <= 0 or (delta+1)*LINE < low*CLOCK or (delta-1)*LINE > high*CLOCK:
        raise ValueError('samples incompatible with nominal EDID timing')
    return dict(lines=[a['line'], b['line']], frames=[a['frames'], b['frames']],
                delta_lines=delta, nominal_delta_ns=delta*LINE//CLOCK,
                capture_interval_ns=[low, high], nominal_blank_ns=46*LINE//CLOCK)


def simulate(folder, release):
    policy = replay(folder, release)
    display = pro121_session(receipt(folder, release), release, require_init=True, require_port=True)
    # Illustrated costs only. No timestamp or sample supplies a live bound.
    example = Scenario(bytes_per_us=2000, setup_ns=5000, row_ns=200, jitter_ns=50000,
                       completion_ns=20000, prefetch_lines=8, trailing_lines=2, max_age_ns=50000)
    return dict(session=policy['session'], release=release, timing=timing(display),
                synthetic=[sweep(example, 15000),
                           sweep(replace(example, jitter_ns=500000), 15000),
                           sweep(replace(example, bytes_per_us=500), 15000)],
                measured_cost_bounds=False, native_presentation_allowed=False,
                native_retirement_allowed=False, native_vtd_allowed=False, mapping_allowed=False)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--release', required=True)
    parser.add_argument('session', type=Path)
    args = parser.parse_args()
    print(json.dumps(simulate(args.session, args.release), indent=2))
