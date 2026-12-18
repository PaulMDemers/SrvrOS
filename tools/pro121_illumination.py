"""Summarize one Pro12,1 exit log. Tick samples are not power measurements."""
import argparse
import json
from pathlib import Path

from scheduler_activity import worker_activity


def rows(text, prefix):
    for line in text.splitlines():
        if line.startswith(prefix + ': '):
            fields = {}
            for token in line.split()[1:]:
                name, sep, value = token.partition('=')
                if sep:
                    if name in fields:
                        raise ValueError('duplicate field ' + name)
                    fields[name] = value
            yield fields


def baseline(text):
    devices = {}
    for row in rows(text, 'workspace-devices'):
        if 'thermal_state' in row or 'smc_state' in row or 'power_state' in row:
            sample = devices.setdefault(int(row['monotonic_us']), {})
            if int(row['monotonic_us']) - int(row['sample_us']) not in range(3000001):
                continue
            if row.get('power_state') == '2' and int(row['interval_us']) > 0:
                flags = int(row['flags'])
                if flags in (1,3):
                    sample['package_mw'] = int(row['package_mw'])
                    sample['power_interval_us'] = int(row['interval_us'])
                if flags in (2,3):
                    sample['active_mhz'] = int(row['active_mhz'])
            if row.get('thermal_state') == '2' and int(row['flags'], 0) & 2:
                sample['package_C'] = int(row['package_mc']) / 1000
            if row.get('smc_state') == '3' and int(row['flags'], 0) & 1 and row['failures'] == '0':
                sample['rpm'] = int(row['fan_millirpm']) / 1000
    ticks = list(rows(text, 'workspace-scheduler'))
    intervals = []
    for a, b in zip(ticks, ticks[1:]):
        elapsed, total, idle, switches = (int(b[k]) - int(a[k]) for k in
            ('monotonic_us', 'sampled_ticks', 'idle_ticks', 'switches'))
        if elapsed <= 0 or total <= 0 or not 0 <= idle <= total or switches < 0:
            raise ValueError('invalid scheduler interval')
        intervals.append(dict(seconds=round(elapsed / 1e6, 3),
                              idle_tick_pct=round(100 * idle / total, 2),
                              switches_per_s=round(switches * 1e6 / elapsed, 1),
                              **devices.get(int(b['monotonic_us']), {})))
    if not intervals:
        raise ValueError('need at least two snapshots')
    return intervals


def illumination(text):
    power = list(rows(text, 'pro121-power'))
    if not power or power[-1] != {'quiesced': '1'}:
        raise ValueError('missing clean shutdown')
    attempts = [int(p['generation']) for p in power[:-1]]
    if not attempts or attempts != list(range(1, len(attempts) + 1)):
        raise ValueError('incomplete power history')
    accepted = {int(p['generation']) for p in power[:-1] if p.get('accepted') == '1'}
    light = list(rows(text, 'pro121-light'))
    limit = attempts[-1] if 'pro121-keys: matched=' in text else 50
    expected = [1] + list(range(2, limit + 1, 2))
    generations = [int(r['generation']) for r in light]
    if generations != [g for g in expected if g in accepted] or len(light) < 4 or generations[0] != 1:
        raise ValueError('missing, duplicate or unexpected light readings')
    samples = []
    for i, r in enumerate(light):
        keyboard = i == 0
        key, length, kind, access = ('LKSB', 2, 0x7b6c6b62, 64) if keyboard else ('ALV0', 10, 0x7b616c76, 128)
        if (r['key'] != key or r['state'] != '2' or int(r['size']) != length or
                int(r['type'], 0) != kind or not int(r['flags'], 0) & access or
                int(r['valid']) != int(not keyboard) or r['error'] != '0'):
            raise ValueError('unqualified ' + key)
        words = [int(r['word'+str(n)]) for n in (2,4,6,8)]
        us = int(r['us'])
        if any(w < 0 or w > 65535 for w in words) or int(r['raw']) != words[2] >> 2:
            raise ValueError('invalid light data')
        if keyboard:
            if us or any(words):
                raise ValueError('expected metadata only')
        else:
            if us <= (samples[-1]['us'] if samples else 0):
                raise ValueError('non-monotonic light timestamps')
            samples.append(dict(us=us, words=words))
    return dict(keyboard_metadata=True, keyboard_flags=light[0]['flags'], ambient=samples)


def record(text, prefix, fields):
    matches = [r for r in rows(text, prefix) if fields[0] in r]
    if len(matches) != 1 or set(matches[0]) != set(fields):
        raise ValueError('missing or duplicate ' + prefix + ' summary')
    values = {k:int(v) for k,v in matches[0].items()}
    if min(values.values()) < 0:
        raise ValueError('negative counter')
    return values


def event_trial(text):
    """Validate desktop wait counters independently of the keyboard sweep."""
    events = record(text, 'pro121-events', 'ready timeouts errors ticks max_ticks'.split())
    wait = record(text, 'pro121-wait', ['sleeps','quiet'])
    if events['errors'] or wait['quiet'] or not events['ready'] or not events['timeouts']:
        raise ValueError('need event and timeout coverage without fallbacks')
    if not 10 <= events['max_ticks'] <= events['ticks'] or events['ticks'] < 10 * events['timeouts']:
        raise ValueError('inconsistent event duration')
    if events['ticks'] > events['max_ticks'] * (events['ready'] + events['timeouts']):
        raise ValueError('inconsistent maximum wait')
    return dict(events=events, desktop=wait)


def key_trial(text):
    """Check the attended sweep command history, not the physical LEDs."""
    keys = record(text, 'pro121-keys', 'matched baseline up down peak level off auto_off errors refused'.split())
    if (keys['matched'] != 1 or keys['baseline'] != 1 or keys['errors'] or keys['level'] or
            keys['off'] != 1 or keys['auto_off'] != 1 or not keys['up'] or not keys['down'] or
            not 0 < keys['peak'] <= 255 or 'pro121-power: quiesced=1' not in text.splitlines()):
        raise ValueError('keyboard sweep or automatic off unconfirmed')
    usb = record(text, 'pro121-usb', 'us passes empty events transfers repeat_armed'.split())
    busy = usb['passes'] - usb['empty']
    if (not usb['us'] or not usb['passes'] or busy < 0 or usb['transfers'] > usb['events'] or
            busy > usb['events'] or (not busy and usb['events'])):
        raise ValueError('inconsistent USB counters')
    wait = record(text, 'pro121-wait', ['sleeps','quiet'])
    if not wait['sleeps'] or wait['quiet'] > wait['sleeps']:
        raise ValueError('inconsistent desktop counters')
    return dict(keys=keys, usb=usb, desktop=wait,
                empty_poll_pct=round(100 * usb['empty'] / usb['passes'], 2),
                quiet_sleep_pct=round(100 * wait['quiet'] / wait['sleeps'], 2))


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('exit_log', type=Path)
    parser.add_argument('--baseline-only', action='store_true')
    parser.add_argument('--events', action='store_true', help='require quiet waits and client or input wakeups')
    parser.add_argument('--keys', action='store_true', help='require F5/F6 sweep and off on normal exit')
    args = parser.parse_args()
    text = args.exit_log.read_text()
    report = dict(intervals=baseline(text), activity=worker_activity(text, 0, 2**64 - 1))
    if not args.baseline_only:
        report.update(illumination(text))
    if args.events:
        report.update(event_trial(text))
    if args.keys:
        report.update(key_trial(text))
    print(json.dumps(report, indent=2))
