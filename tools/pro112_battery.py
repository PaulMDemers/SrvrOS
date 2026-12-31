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


def readings(text, processor=False):
    rows = []
    for line in text.splitlines():
        if not line.startswith('pro112-drain: '):
            continue
        data = dict(pair.split('=') for pair in line.split()[1:])
        row = tuple(int(data[k]) for k in ('us','ua','uv','cpu_us','flags','energy','shift'))
        if not (-20_000_000 <= row[1] < 0 and 6_000_000 <= row[2] <= 16_000_000
                and (not rows or row[0] > rows[-1][0])):
            raise ValueError("Invalid battery reading")
        if processor:
            row += (int(data['mperf']), int(data['nominal']))
        rows.append(row)
    return rows


def analyze(text):
    rows = readings(text)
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


def processor_window(rows, start, end):
    samples = [row for row in rows if start <= row[0] <= end]
    result = window([r[:7] for r in samples], start, end)
    if result['package_w'] is None:
        raise ValueError("Missing package energy")
    # MPERF counts at the nominal rate while CPU0 is active. Compare
    # cumulative counts against the sampler clock, not the SMC timestamps.
    if any(not r[4] & 2 or not 0 <= r[7] < 2**64 or r[8] != 2500 for r in samples):
        raise ValueError("Missing Pro11,2 CPU0 reference counts")
    for a, b in zip(samples, samples[1:]):
        if not 0 <= b[7]-a[7] <= (b[3]-a[3])*a[8]*1.01:
            raise ValueError("Discontinuous CPU0 reference counts")
    a, b = samples[0], samples[-1]
    result['cpu0_active_percent'] = round(100*(b[7]-a[7])/((b[3]-a[3])*a[8]), 2)
    return result


def graphics_intervals(text, dims=None):
    def receipt(tag, **expected):
        lines = [s for s in text.splitlines() if s.startswith(tag + ': ')]
        if len(lines) != 1:
            raise ValueError(f"Need one {tag} record")
        fields = {k: int(v) for k, v in (p.split('=') for p in lines[0].split()[1:])}
        if any(fields.get(k) != v for k, v in expected.items()):
            raise ValueError(f"Incomplete {tag} record")
        return fields

    gt = receipt('pro112-gt-idle', pending=0)
    gaps = gt['gaps']
    receipt('pro112-wake', ok=1, writes=2+2*gaps, released=1, clean=1)
    # deskd counts completed window drags in 'drops'. Check presentation
    # against actual submissions and latches, including the final restore.
    desktop = receipt('pro112-desktop', errors=0, exit=1, clean=1)
    frames = desktop['frames']
    if frames < gaps:
        raise ValueError("More wake releases than desktop frames")
    receipt('pro112-live', submitted=frames, checkpoints=2*frames,
            returned=1, compared=1, retired=1, uncertain=0)
    receipt('pro112-motion', arms=frames+1, latches=frames+1)
    receipt('pro112-s2idle-end', cycles=0, failed=0)
    receipt('desktop-battery-source', first_ac=1, last_ac=1, changes=2)
    if dims is None:
        dims = 2 if 'intervals' in gt else 1
    receipt('desktop-battery-dim', dims=dims, input_restores=1)
    receipt('pro112-panel', restored=1, retired=1)
    receipt('pro112-home-end', synced=1, released=1)
    events = re.findall(r'^pro112-idle: dim=([01]) at_us=(\d+) input_us=(\d+)$', text, re.M)
    return gt, events


def early_events(text):
    return [tuple(map(int, event)) for event in re.findall(
        r'^pro112-early: active=([01]) at_us=(\d+) input_us=(\d+)$', text, re.M)]


def analyze_idle(text):
    gt, events = graphics_intervals(text)
    gaps, start, end = gt['gaps'], gt['first_us'], gt['last_us']
    # Sustained Home has no fixed-brightness control phase. Check the
    # two dim intervals separately from the historical one-minute trial.
    if 'intervals' in gt:
        if gt['intervals'] != 2 or [e[0] for e in events] != ['1', '0', '1', '0']:
            raise ValueError("Need two dim intervals with graphics wake released")
        (dim, prior), (restore, activity), (again, last), (ac, still) = [
            tuple(map(int, e[1:])) for e in events]
        first, second = dim, again
        if 'pro112-early:' in text:
            early = early_events(text)
            if [e[0] for e in early] != [1, 0, 1, 0]:
                raise ValueError("Expected two early idle cycles")
            first, second = early[0][1], early[2][1]
            if (any(p[2] != int(d[2]) for p, d in zip(early, events))
                    or not (first-prior >= 15_000_000 and second-last >= 15_000_000
                            and activity <= early[1][1] <= restore and again < early[3][1] <= ac)
                    or any(not 43_000_000 <= delay <= 47_000_000 for delay in (dim-first, again-second))):
                raise ValueError("Expected uninterrupted bright idle before each dim")
        duration = restore-first + ac-second
        if not (dim-prior >= 60_000_000 and first <= start < activity <= restore < second and activity <= last
                and dim < activity and (first == dim or start < first+1_000_000)
                and again-last >= 60_000_000 and last == still and again <= end <= ac
                and 2 <= gaps and 0.8*duration <= gt['off_us'] <= duration):
            raise ValueError("Expected input then power restoration across two dim intervals")
        rows = readings(text, processor=True)
        return dict(intervals=2, gaps=gaps, released_percent=round(100*gt['off_us']/duration, 2),
                    max_resume_us=gt['resume_max_us'],
                    dimmed=processor_window(rows, dim+8_000_000, min(dim+38_000_000, activity)))
    if not (1 <= gaps <= 256 and 50_000_000 <= end-start <= 65_000_000
            and (end-start)*0.8 <= gt['off_us'] <= end-start):
        raise ValueError("Insufficient time with graphics wake released")
    if len(events) != 2 or [e[0] for e in events] != ['1', '0']:
        raise ValueError("Need one uninterrupted dim interval")
    dim, last_input = map(int, events[0][1:])
    restore, activity = map(int, events[1][1:])
    if not (dim-last_input >= 60_000_000 and 44_000_000 <= start-dim <= 48_000_000
            and end < activity <= restore):
        raise ValueError("Both idle windows must be inside the same dim interval")
    rows = readings(text, processor=True)
    held = processor_window(rows, start-36_000_000, start-6_000_000)
    released = processor_window(rows, start+12_000_000, start+42_000_000)
    return dict(held=held, between_frames=released,
                package_reduction_w=round(held['package_w']-released['package_w'], 2),
                battery_reduction_w=round(held['battery_w']-released['battery_w'], 2),
                released_percent=round(100*gt['off_us']/(end-start), 2),
                max_resume_us=gt['resume_max_us'])


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('log', type=Path)
    parser.add_argument('--processor', action='store_true', help='compare graphics wake intervals')
    args = parser.parse_args()
    print(json.dumps((analyze_idle if args.processor else analyze)(args.log.read_text()), indent=2))
