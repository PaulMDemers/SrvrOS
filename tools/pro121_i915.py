"""Ubuntu reference only. Hold one i915 user wakeref for two queue snapshots."""
import hashlib
import json
import os
from pathlib import Path
import re
import signal
import time

BASES = dict(rcs0=0x2000, vcs0=0x12000, vecs0=0x1a000, vcs1=0x1c000, bcs0=0x22000)
FIELDS = ('RING_TAIL', 'RING_HEAD', 'RING_START', 'RING_CTL', 'EL_STAT_LO', 'EL_STAT_HI')


def require(ok, message):
    if not ok:
        raise ValueError(message)


def read(path):
    with path.open('rb') as f:
        data = f.read(262145)
    require(len(data) < 262145, f'Oversized {path.name}')
    return data.decode('ascii', 'replace').strip()


def one(text, pattern):
    matches = re.findall(pattern, text, re.M)
    require(len(matches) == 1, f'Expected one match for {pattern}')
    return matches[0]


def queues(text):
    require('WEDGED' not in text, 'GPU wedged')
    parts = re.split(r'^([a-z]+[0-9]+)$', text, flags=re.M)
    require(sorted(parts[1::2]) == sorted(BASES), 'Unexpected i915 engine list')
    result = {}
    for name, block in zip(parts[1::2], parts[2::2]):
        def word(label):
            value = int(one(block, rf'^[ \t]*{label}:[ \t]+0x([0-9a-fA-F]{{8}})\b'), 16)
            require(value != 0xffffffff, f'Invalid {name} {label}')
            return value
        require(word('MMIO base') == BASES[name], 'Unexpected engine base')
        words = [word(label) for label in FIELDS]
        reset = one(block, r'Reset count: (\d+) \(global (\d+)\)')
        result[name] = dict(words=words, resets=list(map(int, reset)),
                            enabled=bool(words[3] & 1),
                            pending_hint=bool(words[4] & 0xc01c or words[0] != words[1]))
    return result


def users(root):
    return int(one(read(root / 'gt0/forcewake'), r'^user\.bypass_count = (\d+)$'))


def held(root):
    text = read(root / 'gt0/drpc')
    req = int(one(text, r'^Multi-threaded Forcewake Request: 0x([0-9a-fA-F]+)$'), 16)
    rc = one(text, r'^Current RC state: (.+)$')
    require(users(root) == 1 and req & 65535 == 1 and rc == 'on',
            f'Unexpected held state request={req:#x} RC={rc}')
    return req


def firmware(gpu):
    with (gpu / 'config').open('rb', buffering=0) as f:
        sci = os.pread(f.fileno(), 2, 0xe8)
    require(len(sci) == 2, 'Missing SWSCI')
    return dict(swsci=int.from_bytes(sci, 'little'),
                gpe66=read(Path('/sys/firmware/acpi/interrupts/gpe66')))


def collect(root, gpu):
    before = firmware(gpu)
    require(before['swsci'] == 0x8000 and users(root) == 0, f'Busy at entry {before}')
    read(root / 'gt0/drpc')
    start = time.monotonic_ns()
    with (root / 'i915_forcewake_user').open('rb', buffering=0):
        first = held(root)
        a = read(root / 'i915_engine_info')
        mid = held(root)
        b = read(root / 'i915_engine_info')
        last = held(root)
    elapsed = time.monotonic_ns() - start
    require(users(root) == 0, 'Concurrent or retained i915 user wake reference')
    after = firmware(gpu)
    samples = [queues(a), queues(b)]
    require(all(samples[0][e]['resets'] == samples[1][e]['resets'] for e in BASES),
            'Reset during queue samples')
    return dict(scope='Ubuntu i915 only', native_grant=False, firmware_excluded=False,
                elapsed_ns=elapsed, requests=[first, mid, last], user_refs=[0, 1, 1, 1, 0],
                firmware=[before, after], fields=FIELDS, samples=samples)


def main():
    card = Path('/sys/class/drm/card1')
    gpu = card / 'device'
    require(read(Path('/sys/class/dmi/id/product_name')) == 'MacBookPro12,1' and
            gpu.resolve().name == '0000:00:02.0' and (gpu / 'driver').resolve().name == 'i915' and
            [int(read(gpu / k), 0) for k in ('vendor', 'device', 'subsystem_vendor',
                                             'subsystem_device', 'revision')] ==
            [0x8086, 0x162b, 0x106b, 0x013f, 9], 'Unexpected GPU')
    require({p.name: int(read(p / 'mmio_base'), 0) for p in (card / 'engine').iterdir()}
            == BASES, 'Unexpected i915 topology')
    root = Path('/sys/kernel/debug/dri/1')
    require(read(root / 'name').startswith('i915 dev=0000:00:02.0'), 'Wrong debugfs node')
    dsdt = Path('/sys/firmware/acpi/tables/DSDT').read_bytes()
    require(dsdt[:4] == b'DSDT' and sum(dsdt) % 256 == 0, 'Invalid DSDT')
    signal.alarm(3)
    report = collect(root, gpu)
    signal.alarm(0)
    report.update(boot=read(Path('/proc/sys/kernel/random/boot_id')),
                  kernel=os.uname().release, dsdt=hashlib.sha256(dsdt).hexdigest())
    print(json.dumps(report, indent=2))


if __name__ == '__main__':
    main()
