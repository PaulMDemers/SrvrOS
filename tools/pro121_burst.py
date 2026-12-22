"""Offline single-launch presentation on the inherited Pro framebuffer."""
import argparse
import json
from pathlib import Path

from pro121_band_trace import native
from pro121_phase import decode, phase_report
from pro121_presenter import profiles
from pro121_regions import Guards
from pro121_scanline import CLOCK, LINE, VTOTAL, batch


def window(strips, guards, shared):
    """Unwrapped integer scanlines [first, stop) relative to the target refresh.

    Assume no minimum time to any store. Charge one cumulative stall budget
    anywhere in the burst. Never count on another callback after admission.
    """
    if not strips or any(type(s.cost_ns) is not int or s.cost_ns <= 0 for s in strips):
        raise ValueError('invalid copy budget')
    bounds = [batch(s.pieces) for s in strips]
    first = max(b.bottom for b in bounds) + guards.trailing_lines - VTOTAL
    total = sum(s.cost_ns for s in strips)
    prefix = 0
    stop = VTOTAL
    for s, b in zip(strips, bounds, strict=True):
        prefix += s.cost_ns
        end = (total if shared else prefix) + guards.jitter_ns + guards.completion_ns
        # At the end of the sampled line, completion must still strictly
        # precede prefetch. Equality fails even at an exact line boundary.
        stop = min(stop, b.top - guards.prefetch_lines - 1 - end*CLOCK//LINE)
    return first, max(first, stop)


def coverage(width, stamps, stride, retries=5):
    """Worst wait from first poll over continuous phases and complete trace windows."""
    if not 0 <= width <= VTOTAL or stride < 1 or retries < 0 or len(stamps) <= stride*retries:
        raise ValueError('invalid coverage inputs')
    period = VTOTAL*LINE
    worst = missed = 0
    for i in range(len(stamps)-stride*retries):
        # Each poll covers an equal arc of possible initial phases. All
        # phases have had a chance once the largest circular gap fits.
        starts = []
        for j in range(retries+1):
            elapsed = stamps[i+j*stride]-stamps[i]
            starts.append((-elapsed*1000*CLOCK) % period)
            starts.sort()
            if max(b-a for a, b in zip(starts, starts[1:]+[period+starts[0]])) <= width*LINE:
                worst = max(worst, elapsed)
                break
        else:
            missed += 1
    return dict(incomplete_windows=missed, worst_us=None if missed else worst)


def targeted(width):
    """Ideal delay to the next opening and tolerance when aiming at its center."""
    if not 0 < width <= VTOTAL:
        raise ValueError('no launch window')
    return dict(max_wait_ns=((VTOTAL-width)*LINE+CLOCK-1)//CLOCK,
                center_tolerance_ns=(width*LINE-1)//(2*CLOCK))


def simulate(folder, log):
    report = native(folder, '6bfd42390cbe7382')
    if report['unqualified'] or report['matched'] != 66:
        raise ValueError('incomplete band evidence')
    text = log.read_text()
    phase_report(text)
    _, stamps = decode(text)
    cases = []
    for name in ('window_move', 'full'):
        strips, _ = profiles(report, name)
        for shared in (True, False):
            for stall in (0, 500, 2000, 5000, 10000):
                first, stop = window(strips, Guards(jitter_ns=stall*1000), shared)
                width = stop-first
                cases.append(dict(workload=name, shared=shared, stall_us=stall,
                                  first=first, stop=stop, lines=width,
                                  ideal=targeted(width) if width else None,
                                  polls={stride: coverage(width, stamps, stride)
                                         for stride in (1, 2)} if width else None))
    return dict(ticks=len(stamps), cases=cases, native_allowed=False)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('bands', type=Path)
    parser.add_argument('ticks', type=Path)
    args = parser.parse_args()
    print(json.dumps(simulate(args.bands, args.ticks), indent=2))
