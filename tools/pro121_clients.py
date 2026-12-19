"""Passive Ubuntu desktop sample. No DRM device opens, debugfs or wake requests."""
import json
import os
from pathlib import Path
import re
import time

GPU = Path('/sys/bus/pci/devices/0000:00:02.0')


def parse_client(text):
    fields = {}
    for line in text.splitlines():
        key, _, value = line.partition(':')
        if key in ('drm-pdev', 'drm-driver', 'drm-client-id', 'drm-engine-copy', 'drm-engine-render'):
            if key in fields:
                raise ValueError('Duplicate DRM field')
            fields[key] = value.strip()
    if fields.get('drm-driver') != 'i915' or fields.get('drm-pdev') != GPU.name:
        return None
    client = fields.get('drm-client-id', '')
    counters = [fields.get('drm-engine-' + name, '') for name in ('copy', 'render')]
    if not client.isdecimal() or not all(re.fullmatch(r'[0-9]+ ns', v) for v in counters):
        raise ValueError('Missing or invalid DRM counters')
    return int(client), tuple(int(v[:-3]) for v in counters)


def snapshot(nodes):
    clients = {}
    inaccessible_processes = unreadable_links = missing_counters = 0
    start = time.monotonic_ns()
    for proc in Path('/proc').glob('[0-9]*'):
        try:
            if proc.stat().st_uid != os.getuid():
                continue
            descriptors = list((proc / 'fd').iterdir())
        except OSError:
            inaccessible_processes += 1
            continue
        for fd in descriptors:
            try:
                if os.readlink(fd) not in nodes:
                    continue
            except OSError:
                unreadable_links += 1
                continue
            try:
                item = parse_client((proc / 'fdinfo' / fd.name).read_text())
            except (OSError, ValueError):
                missing_counters += 1
                continue
            if item:
                # Duplicated FDs and shared clients must count only once.
                client, counters = item
                clients.setdefault(client, counters)
    return dict(start_ns=start, end_ns=time.monotonic_ns(), clients=clients,
                inaccessible_processes=inaccessible_processes, unreadable_links=unreadable_links,
                missing_counters=missing_counters, runtime=(GPU / 'power/runtime_status').read_text().strip())


def compare(first, last):
    a, b = first['clients'], last['clients']
    common = a.keys() & b.keys()
    valid = [k for k in common if all(y >= x for x, y in zip(a[k], b[k]))]
    return dict(matched=len(valid), regressed=len(common)-len(valid),
                appeared=len(b.keys()-a.keys()), disappeared=len(a.keys()-b.keys()),
                elapsed_ns=last['start_ns']-first['start_ns'],
                **{name: sum(b[k][i]-a[k][i] for k in valid) if valid else None
                   for i, name in enumerate(('copy_ns', 'render_ns'))})


def verify_sample(sample, boot_id, recorded_ns):
    """Check the saved desktop observation independently of the GPU verdict."""
    if not boot_id or sample['boot_id'] != boot_id or sample['native_grant'] is not False:
        raise ValueError('Wrong Ubuntu boot or unexpected authority')
    a, b = sample['first'], sample['last']
    if not (0 < a['start_ns'] <= a['end_ns'] <= b['start_ns'] <= b['end_ns'] <= recorded_ns
            and b['start_ns'] - a['end_ns'] >= 5_000_000_000
            and recorded_ns - a['start_ns'] <= 15_000_000_000
            and recorded_ns - b['end_ns'] <= 2_000_000_000):
        raise ValueError('Incomplete or stale desktop sample')
    for snap in (a, b):
        for values in snap['clients'].values():
            if len(values) != 2 or any(type(v) is not int or v < 0 for v in values):
                raise ValueError('Invalid engine counter')
    delta = compare(a, b)
    if not delta['matched'] or delta != sample['delta']:
        raise ValueError('No comparable clients or inconsistent deltas')
    return delta


def verify_copy(sample, boot_id, sampled_ns, workload, recorded_ns, *, series=False):
    """Require a fresh, finished private copy after the passive window."""
    verify_sample(sample, boot_id, sampled_ns)
    start = workload['start_ns']
    end = workload['end_ns']
    if (workload['boot_id'] != boot_id or not sampled_ns <= start < end <= recorded_ns
            or start - sampled_ns > 2_000_000_000 or end - start > 8_000_000_000
            or recorded_ns - end > 2_000_000_000):
        raise ValueError('Wrong boot or stale copy interval')
    result = workload['result']
    if (result['copies'] != (15 if series else 3) or result['bytes_each'] != 4096
            or result['verified'] is not True or result['closed'] is not True
            or type(result['before_ns']) is not int or result['before_ns'] != 0
            or type(result['after_ns']) is not int or not 0 < result['after_ns'] <= end - start):
        raise ValueError('Unverified private copy or invalid copy counter')
    if series and (result.get('warmup_copies') != 3 or type(result.get('warmup_ns')) is not int
                   or not 0 <= result['warmup_ns'] <= end - start - result['after_ns']):
        raise ValueError('Invalid separate warm-up evidence')
    if series:
        readings = result.get('clients_ns')
        if (not isinstance(readings, list) or len(readings) != 5
                or any(type(v) is not int or v < 0 for v in readings)
                or sum(readings) != result['after_ns']):
            raise ValueError('Missing or inconsistent copy client measurements')
    return result['after_ns']


def reboot_gap_ns(events, boot_id, recorded_ns):
    """Use journal monotonic time from the launching boot only."""
    targets = []
    for event in events:
        if event['_BOOT_ID'] != boot_id.replace('-', ''):
            raise ValueError('Wrong journal boot')
        if event.get('_PID') == '1' and event['MESSAGE'].startswith('Reached target reboot.target '):
            targets.append(int(event['__MONOTONIC_TIMESTAMP']) * 1000)
    if len(targets) != 1 or targets[0] <= recorded_ns:
        raise ValueError('Missing, ambiguous or out-of-order reboot')
    return targets[0] - recorded_ns


def collect():
    if (os.getuid() == 0 or Path('/sys/class/dmi/id/product_name').read_text().strip() != 'MacBookPro12,1'
            or (GPU / 'driver').resolve().name != 'i915' or (GPU / 'device').read_text().strip() != '0x162b'):
        raise RuntimeError('Run as the desktop user on the Pro12,1 with i915')
    nodes = {'/dev/dri/' + p.name for p in (GPU / 'drm').iterdir()
             if re.fullmatch(r'card[0-9]+|renderD[0-9]+', p.name)}
    first = snapshot(nodes)
    time.sleep(5)
    last = snapshot(nodes)
    return dict(boot_id=Path('/proc/sys/kernel/random/boot_id').read_text().strip(),
                scope='Accessible desktop user clients only', native_grant=False,
                first=first, last=last, delta=compare(first, last))


if __name__ == '__main__':
    print(json.dumps(collect(), indent=2))
