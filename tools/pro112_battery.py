"""Compare two idle windows from a Pro11,2 Home exit log on battery."""
import argparse
import json
import re
from pathlib import Path


def window(rows, start, end):
    samples = [row for row in rows if start <= row[0] <= end]
    if len(samples) < 6 or samples[-1][0] - samples[0][0] < 20_000_000:
        raise ValueError("Need at least 20 seconds of continuous battery readings in each window")
    total = 0
    for a, b in zip(samples, samples[1:]):
        dt = b[0] - a[0]
        if not 0 < dt <= 5_000_000:
            raise ValueError("Gap in battery readings")
        total += dt * (-a[1]*a[2] - b[1]*b[2])
    span = samples[-1][0] - samples[0][0]
    watts = total / (2 * span * 10**12)
    # Package energy is a separate, cumulative 32-bit counter. Keep battery
    # results even when this CPU has no qualified energy measurements.
    package = None
    if all(flags & 1 and not flags & 4 and shift == 14 and 0 <= energy < 2**32
           and abs(us-cpu) <= 2_000_000
           for us, _, _, cpu, flags, energy, shift in samples):
        ticks = 0
        for a, b in zip(samples, samples[1:]):
            elapsed = b[3] - a[3]
            delta = (b[5]-a[5]) % 2**32
            if not 0 < elapsed <= 5_000_000 or delta*1_000_000 > 100*elapsed*2**14:
                break
            ticks += delta
        else:
            package = round(ticks*1_000_000 / (2**14 * (samples[-1][3]-samples[0][3])), 2)
    return dict(seconds=round(span/1e6, 2), samples=len(samples),
                battery_w=round(watts, 2), package_w=package)


def analyze(text):
    rows = []
    for line in text.splitlines():
        if not line.startswith('pro112-drain: '):
            continue
        data = dict(pair.split('=') for pair in line.split()[1:])
        row = tuple(int(data[k]) for k in ('us','ua','uv','cpu_us','flags','energy','shift'))
        if not (-20_000_000 <= row[1] < 0 and 6_000_000 <= row[2] <= 16_000_000
                and (not rows or row[0] > rows[-1][0])):
            raise ValueError("Invalid battery reading")
        rows.append(row)
    events = re.findall(r'^pro112-idle: dim=([01]) at_us=(\d+) input_us=(\d+)$', text, re.M)
    for event, following in zip(events, events[1:]):
        if event[0] != '1' or following[0] != '0':
            continue
        dim, last_input = map(int, event[1:])
        restored, activity = map(int, following[1:])
        if dim-last_input < 60_000_000 or not dim < activity <= restored:
            continue
        # Compare equal-length idle windows, omitting the load transition.
        lit = window(rows, dim-35_000_000, dim-5_000_000)
        low = window(rows, dim+10_000_000, min(dim+40_000_000, activity))
        return dict(selected=lit, dimmed=low,
                    observed_difference_w=round(lit['battery_w']-low['battery_w'], 2))
    raise ValueError("No complete battery dim and input restore")


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('log', type=Path)
    print(json.dumps(analyze(parser.parse_args().log.read_text()), indent=2))
