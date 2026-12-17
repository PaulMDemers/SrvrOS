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
