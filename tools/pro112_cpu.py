"""Decode MacBookPro11,2 Home idle cycles and earlier frequency trials from a saved exit log."""
import argparse
import json
from pathlib import Path

from pro112_battery import analyze_idle, early_events, graphics_intervals, processor_window, readings, window


def records(text, name):
    return [{k: int(v) for k, v in (pair.split('=') for pair in line.split()[1:])}
            for line in text.splitlines() if line.startswith(name + ': ')]


def phase(a, b, rows, *, home=False):
    us = b['us'] - a['us']
    tsc = b['tsc'] - a['tsc']
    ref = b['mperf'] - a['mperf']
    cycles = b['aperf'] - a['aperf']
    duration_ok = 30_000_000 <= us <= 300_000_000 if home else 35_000_000 <= us <= 36_000_000
    if home and rows is None:  # Brief interaction between early idle periods.
        duration_ok = 15_000_000 <= us <= 300_000_000
    if not (duration_ok and 2475*us <= tsc <= 2525*us
            and 0 < ref <= tsc and 0 < cycles <= 2*ref):
        raise ValueError('Invalid timing or CPU0 frequency counters')
    # Use the same clock and energy units as the kernel sampler. Keep the
    # battery window away from both transitions and the SMC reporting delay.
    energy = (b['energy'] - a['energy']) % 2**32
    watts = energy * 1_000_000 / (2**14 * us)
    if not (0 < watts <= 100 and 0 <= a['energy'] < 2**32 and 0 <= b['energy'] < 2**32):
        raise ValueError('Invalid package energy')
    groups = [('c6',), ('pc6',)] if home else [('c3', 'c6', 'c7'), ('pc3', 'pc6')]
    if home and ('pc2' in a or 'pc2' in b):
        groups = [('c3', 'c6', 'c7'), ('pc2', 'pc3', 'pc6', 'pc7')]
        if any(k not in p for group in groups for k in group for p in (a, b)):
            raise ValueError('Incomplete deep idle counters')
    residency = {k: b[k]-a[k] for group in groups for k in group}
    if (min(residency.values()) < 0 or
            max(sum(residency[k] for k in group) for group in groups) > 1.01*tsc):
        raise ValueError('Invalid idle residency counters')
    sample = (window(rows, a['us']+5_000_000, b['us']-3_000_000) if rows is not None
              else dict(battery_w=None, seconds=0))
    return dict(active_mhz=round(2500*cycles/ref), cpu0_active_pct=round(100*ref/tsc, 2),
                residency_pct={k: round(100*v/tsc, 2) for k, v in residency.items()},
                package_w=round(watts, 2), battery_w=sample['battery_w'],
                battery_seconds=sample['seconds'])


def ratio_report(text):
    rows = records(text, 'pro112-ratio')
    if [p['id'] for p in rows] != list(range(1, 8)):
        raise ValueError('Incomplete per-thread frequency settings')
    for p in rows:
        before = p['original']
        if (not 8 <= (before >> 8) & 255 <= 37 or not p['misc'] & 0x10000
                or p['low'] != ((before & ~0xff00) | 0xc00) or p['owned']
                or p['restored'] != before or p['final'] != before):
            raise ValueError(f"Frequency request or restore failed on APIC {p['id']}")
    return {str(p['id']): (p['original'] >> 8) & 255 for p in rows}


def peer_report(text, native=True, require_ratios=False):
    summary, = records(text, 'pro112-peers')
    rows = records(text, 'pro112-peer')
    if (summary['native'] != int(native) or not 0 <= summary['max_us'] <= 20_000
            or any(summary[k] != 254 for k in ('launched', 'ready', 'started', 'sampled', 'stopped'))
            or [p['id'] for p in rows] != list(range(1, 8))):
        raise ValueError('Incomplete eight-thread handoff')
    residency, c7 = {}, {}
    deep = any('c7' in p for p in rows)
    for p in rows:
        if deep and 'c7' not in p:
            raise ValueError('Missing peer C7 counter')
        if p['fault']:
            raise ValueError('Secondary processor fault')
        if native:
            if p['waits'] <= 0 or not 0 <= p['c6'] <= p['tsc'] or p['tsc'] < 140*2_475_000_000:
                raise ValueError('Invalid peer counters')
            residency[str(p['id'])] = round(100*p['c6']/p['tsc'], 2)
            if deep:
                if not 0 <= p['c7'] <= p['tsc']-p['c6']:
                    raise ValueError('Invalid peer C7 residency')
                c7[str(p['id'])] = round(100*p['c7']/p['tsc'], 2)
        elif p['waits'] or p['tsc'] or p['c6'] or p.get('c7'):
            raise ValueError('Native counters in virtual rehearsal')
    report = dict(max_ack_us=summary['max_us'], core_c6_pct_by_apic_id=residency)
    if c7:
        report['core_c7_pct_by_apic_id'] = c7
    if require_ratios or 'pro112-ratio:' in text:
        report['restored_ratios'] = ratio_report(text)
    return report


def panel_windows(text):
    """Use the same settled battery windows on either side of each dim across releases."""
    _, events = graphics_intervals(text, 2)
    rows = readings(text, processor=True)
    windows = {}
    for name, start, stop in zip(('input', 'ac'), events[::2], events[1::2]):
        dim = int(start[1])
        end = int(stop[2] if name == 'input' else stop[1])
        windows[name] = dict(bright=processor_window(rows, dim-35_000_000, dim-5_000_000),
                             dimmed=processor_window(rows, dim+8_000_000, min(dim+38_000_000, end-3_000_000)))
    return windows


def analyze_home(text):
    """Check the two-cycle hardware exercise, with input then AC restoration."""
    result, = records(text, 'pro112-cpu-home')
    points = records(text, 'pro112-cpu-point')
    original = result['original']
    target = (original & ~0xff00) | 0x0c00
    if (result['fault'] or result['cycles'] != 2 or result['restores'] != 2
            or result['waits'] <= 0 or not 0 < result['max_us'] <= 20_000
            or (original >> 8) & 255 != 37 or result['target'] != target or result['final'] != original
            or [p['i'] for p in points] != list(range(4)) or any(p['ctl'] != target for p in points)):
        raise ValueError('Incomplete Home CPU transitions')
    graphics = analyze_idle(text)
    gt, events = graphics_intervals(text, 2)
    early = early_events(text)
    if graphics.get('intervals') != 2 or any(abs(p['us']-int(e[1])) > 1_000_000
                                             for p, e in zip(points, early or events)):
        raise ValueError('CPU and panel transitions differ')
    rows = readings(text)
    names = (('idle_to_input', 'active_again', 'idle_to_ac') if early else
             ('dim_to_input', 'active_again', 'dim_to_ac'))
    phases = {name: phase(a, b, None if early and name == 'active_again' else rows, home=True)
              for name, a, b in zip(names, points, points[1:])}
    report = dict(phases=phases, restored=True, requested_mhz=1200, waits=result['waits'],
                  longest_wait_us=result['max_us'], peers=peer_report(text, require_ratios=True))
    if early:
        report['windows'] = panel_windows(text)
    if 'rc6_ticks' in gt or any('pc2' in p for p in points) or 'core_c7_pct_by_apic_id' in report['peers']:
        if ('core_c7_pct_by_apic_id' not in report['peers'] or any('pc2' not in p for p in points)
                or gt.get('rc6_ticks', -1) < 0 or not 0 <= gt.get('rc6_invalid', -1) <= gt['gaps']):
            raise ValueError('Incomplete deep idle measurements')
        # Haswell RC6 counts in 1.28 us units. Preserve the CPU and
        # battery comparison even if the optional GT counter is unusable.
        rc6_us = gt['rc6_ticks'] * 1.28
        valid = not gt['rc6_invalid'] and rc6_us <= 1.01*gt['off_us']
        report['graphics'] = dict(gaps=gt['gaps'], released_pct=graphics['released_percent'],
                                  resume_max_us=gt['resume_max_us'],
                                  rc6_pct_of_gaps=round(100*rc6_us/gt['off_us'], 2) if valid else None)
    return report


def analyze(text, require_peers=False, require_ratios=False):
    if 'pro112-cpu-home:' in text:
        return analyze_home(text)
    result, = records(text, 'pro112-cpu')
    points = records(text, 'pro112-cpu-point')
    if result['fault'] or result['count'] != 5 or [p['i'] for p in points] != list(range(5)):
        raise ValueError(f"CPU comparison incomplete, fault={result['fault']}, points={len(points)}")
    original = result['original']
    target = (original & ~0xff00) | 0x0c00
    if (result['final'] != original or target != result['target'] or target >= original or
            [p['ctl'] for p in points] != [original]*2 + [target]*3):
        raise ValueError('Ratio change or restoration did not match')
    if any(result[k] <= 0 for k in ('c3', 'c6')) or max(result['max3'], result['max6']) > 20000:
        raise ValueError('Missing or overdue idle wake')
    gt, events = graphics_intervals(text, 1)
    if [e[0] for e in events] != ['1', '0'] or gt['intervals'] != 1:
        raise ValueError('Need one uninterrupted dim interval')
    dim, last = map(int, events[0][1:])
    restored, activity = map(int, events[1][1:])
    if not (dim-last >= 60_000_000 and abs(dim-points[0]['us']) < 1_000_000
            and points[-1]['us'] < activity <= restored and gt['gaps'] > 0
            and dim <= gt['first_us'] < gt['last_us'] <= restored
            and (restored-dim)*0.8 <= gt['off_us'] <= restored-dim):
        raise ValueError('CPU phases did not share a steady dimmed desktop')
    rows = readings(text)
    names = ('original_hlt', 'scaled_hlt', 'scaled_c3', 'scaled_c6')
    phases = {name: phase(a, b, rows) for name, a, b in zip(names, points, points[1:])}
    report = dict(phases=phases, restored=True, requested_mhz=1200,
                c3_waits=result['c3'], c6_waits=result['c6'],
                longest_wait_us=max(result['max3'], result['max6']))
    if require_peers or require_ratios or 'pro112-peer' in text:
        report['peers'] = peer_report(text, require_ratios=require_ratios)
    return report


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('log', type=Path)
    print(json.dumps(analyze(parser.parse_args().log.read_text()), indent=2))
