"""Verify the sustained Pro11,2 input receipts alongside the broker replay."""
import json
from pathlib import Path
import re
import argparse


def analyze(text, *, mixed=False):
    def rows(label):
        result = []
        for line in re.findall(r'^pro112-' + label + r': (.*)$', text, re.M):
            if line == 'end':
                continue
            fields = line.split()
            row = {key: int(value) for key, value in re.findall(r'(\w+)=(\d+)\b', line)}
            if len(fields) != len(row):
                raise ValueError('invalid ' + label)
            result.append(row)
        return result

    summary, = rows('daily')
    desktop, = rows('desktop')
    passive, active = rows('ring')
    idle, hub = rows('hubpair')
    bins = rows('minute')
    version = summary['v']
    off = summary['profile_changes' if version == 1 else 'off_profile_reports']
    profile = f'pro112-gain: v={version} service=continuous speed=3 acceleration={version-1}'
    if (version not in (1, 2) or text.splitlines().count('pro112-daily: end') != 1
            or summary['errors'] or (off and not mixed)
            or off > sum(m['reports'] for m in bins)
            or [line for line in text.splitlines() if line.startswith('pro112-gain:')] != [profile]):
        raise ValueError('missing or inconsistent daily profile')
    if (passive['mode'] or passive['probes'] or passive['served'] or idle['mode']
            or active['mode'] != 1 or not active['probes'] or hub['mode'] != 1
            or not hub['pairs'] <= hub['quiet'] <= hub['hub'] <= hub['ep0']
            <= hub['transfers'] <= active['other'] or hub['pairs'] > active['served']):
        raise ValueError('inconsistent USB service')
    span = summary['span_us']
    if (not 1 <= len(bins) == summary['bins'] <= 61
            or len(bins) <= min(60, span // 60000000)
            or any(m['i'] != i or m['inline'] > m['reports'] or m['large'] > m['scans']
                   for i, m in enumerate(bins))
            or sum(m['frames'] for m in bins) != desktop['frames']
            or sum(m['inline'] for m in bins) > active['served']):
        raise ValueError('inconsistent minute totals')
    apps = sorted(set(re.findall(r'^desktop-bundle: launched id=srvros\.([\w.-]+)', text, re.M)))
    goals = dict(fixed_profile=off == 0, ten_minutes=span >= 600000000, multiple_apps=len(apps) >= 3,
                 drag_drop=desktop['drops'] > 0, in_flip_input=any(m['inline'] for m in bins),
                 later_input=any(m['reports'] for m in bins[8:]))
    return dict(initial_acceleration=version == 2, off_profile_reports=off,
                goals=goals, complete=all(goals.values()), apps=apps, span_us=span,
                served=active['served'], service_max_us=active['max_us'], minutes=bins)


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('log', type=Path)
    parser.add_argument('--mixed', action='store_true', help='Report profile deviations as an unmet goal')
    args = parser.parse_args()
    print(json.dumps(analyze(args.log.read_text(), mixed=args.mixed), indent=2))
