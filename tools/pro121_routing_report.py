"""Decode bus-zero resources. No downstream window proves upstream exclusion."""
import re

COMMON = (0, 8, 12, 4)
PORTS = (0xe0, 0xe1, 0xe2, 0xe4, 0xe5)
LAYOUT = {0: COMMON + (0x50, 0x54, 0x60, 0x64, 0xb0, 0xb4, 0xb8, 0xbc),
          16: COMMON + (16, 20, 24, 28, 32),
          **{p: COMMON + tuple(range(24, 52, 4)) + (60,) for p in PORTS}}


def windows(row, io):
    ranges = {}
    for name, offset, shift in [('io', 28, 8), ('memory', 32, 16), ('prefetch', 36, 16)]:
        lo = row[offset] & ((1 << shift) - 1)
        hi = (row[offset] >> shift) & ((1 << shift) - 1)
        kind = lo & 15
        if kind != hi & 15 or kind > (0 if name == 'memory' else 1):
            raise ValueError('invalid bridge address type')
        base = (lo & ~15) << shift
        limit = ((hi & ~15) << shift) | ((16 << shift) - 1)
        if kind:
            if name == 'io':
                base |= (row[48] & 65535) << 16
                limit |= row[48] & 0xffff0000
            else:
                base |= row[40] << 32
                limit |= row[44] << 32
        target = io if name == 'io' else 0xc0064834
        ranges[name] = dict(base=base, limit=limit,
                            enabled=base <= limit and bool(row[4] & (1 if name == 'io' else 2)),
                            overlaps=base <= limit and base < target + 8 and target <= limit)
    return ranges


def aperture_candidates(base):
    """Intel 330835 §3.2.24. Wider MSAC modes hardwire more low bits to zero."""
    return [size for size in (128, 256, 512, 1024, 2048, 4096)
            if base and base % (size << 20) == 0 and base + (size << 20) <= 1 << 39]


def upstream(snapshots, changed, fixture):
    """Classify address placement for ordinary DMI transactions only.

    Called after decode has verified both Pro MMIO and GMADR BAR pairs.
    The PCIe windows are a consistency check, never an upstream firewall.
    """
    first = snapshots[0]
    gpu = first['raw'][16]
    mmio = gpu[20] << 32 | (gpu[16] & ~15)
    base = gpu[28] << 32 | (gpu[24] & ~15)
    sizes = aperture_candidates(base)
    lo, end = mmio + 0x64834, mmio + 0x6483c
    blockers = []
    if fixture:
        blockers.append('synthetic')
    if changed:
        blockers.append('configuration drift')
    if not first['tolud_locked'] or first['tolud'] > lo or end > 1 << 32:
        blockers.append('low DRAM boundary')
    if first['peg_enable_bits']:
        blockers.append('PEG enabled')
    if not sizes or any(base < end and lo < base + (size << 20) for size in sizes):
        blockers.append('possible GMADR alias')
    if any(w['overlaps'] for port in first['ports'].values() for w in port['windows'].values()):
        blockers.append('conflicting bridge decode')
    if first['pciexbar'] != 0xe0000001:
        blockers.append('unexpected ECAM decode')
    return dict(psr_bytes=[lo, end], msac_observed=False, possible_aperture_mib=sizes,
                candidate_ends=[base + (size << 20) for size in sizes],
                index_data_bytes=[first['index_port'], first['data_port'] + 4],
                blockers=blockers, dmi_address_conditions_match=not blockers,
                firmware_excluded=False, internal_agents_excluded=False, grants=0)


def decode(rows, observed, irq, fixture):
    if len(rows) != 165 or rows[-1] != (
            f'pro121-route: v=1 fixture={int(fixture)} complete=1 writes=0 grants=0'):
        raise ValueError('incomplete route capture')
    snapshots = []
    for n in range(2):
        lines = iter(rows[82*n:82*n+82])
        header = re.fullmatch(rf'pro121-route: n={n} begin=(\d+) end=(\d+) reads=81', next(lines))
        if not header:
            raise ValueError('missing routing bracket')
        begin, end = map(int, header.groups())
        if not observed < begin < end < 2**64 or (end >= irq[0]['begin'] if not n else begin <= irq[-1]['end']):
            raise ValueError('route capture out of order')
        raw = {}
        for dev, offsets in LAYOUT.items():
            row = raw[dev] = {}
            for off in offsets:
                m = re.fullmatch(rf'pro121-route-word: devfn={dev} off={off} value=(\d+)', next(lines))
                if not m or int(m[1]) >= 2**32:
                    raise ValueError('invalid routing word')
                row[off] = int(m[1])
            device = {0: 0x1604, 16: 0x162b}.get(dev, 0x9c90 + 2*(dev-0xe0))
            cls = {0: 0x0600, 16: 0x0300}.get(dev, 0x0604)
            if (row[0] != device << 16 | 0x8086 or row[8] >> 16 != cls or
                    (row[12] >> 16) & 127 != int(dev in PORTS) or row[4] == 0xffffffff):
                raise ValueError('wrong PCI identity')
        host, gpu = raw[0], raw[16]
        tolud = host[0xbc] & 0xfff00000
        bar = gpu[32]
        if (not tolud or host[0xbc] & 0xffffe or not host[0x54] & 16 or
                [gpu[i] for i in (16, 20, 24, 28)] != [0xc0000004, 0, 0xb000000c, 0] or
                gpu[4] & 7 != 7 or bar & 0xffff003f != 1 or bar < 0x40):
            raise ValueError('ambiguous host or graphics decode')
        io = bar & 0xffc0
        ports = {}
        for dev in PORTS:
            row = raw[dev]
            bus = row[24]
            ports[f'00:1c.{dev & 7}'] = dict(primary=bus & 255, secondary=bus >> 8 & 255,
                subordinate=bus >> 16 & 255, vga_forward=bool(row[60] & (8 << 16)),
                windows=windows(row, io))
        snapshots.append(dict(begin=begin, end=end, raw=raw, tolud=tolud,
            tolud_locked=bool(host[0xbc] & 1), psr_above_tolud=tolud <= 0xc0064834,
            deven=host[0x54], peg_enable_bits=host[0x54] & 14,
            pciexbar=host[0x64] << 32 | host[0x60], ggc=host[0x50] & 65535,
            stolen_base=host[0xb0] & 0xfff00000, gtt_base=host[0xb4] & 0xfff00000,
            tseg_base=host[0xb8] & 0xfff00000, index_port=io, data_port=io+4, ports=ports))
    changed = [(dev, off) for dev, offsets in LAYOUT.items() for off in offsets
               if snapshots[0]['raw'][dev][off] != snapshots[1]['raw'][dev][off]]
    return dict(snapshots=snapshots, changed=changed, upstream_verified=False,
                upstream=upstream(snapshots, changed, fixture), grants=0)


if __name__ == '__main__':
    import argparse
    import hashlib
    import json
    from pathlib import Path

    from pro121_reader_report import FILES, replay

    parser = argparse.ArgumentParser(description='Recheck a saved native Pro routing trial offline')
    parser.add_argument('run', type=Path)
    run = parser.parse_args().run
    checks = {}
    for line in (run/'return.sha256').read_text().splitlines():
        digest, name = line.split('  ', 1)
        if name in checks:
            raise ValueError('duplicate evidence')
        checks[name] = digest

    def saved(name):
        data = (run/name).read_bytes()
        if hashlib.sha256(data).hexdigest() != checks[name]:
            raise ValueError('changed evidence ' + name)
        return data

    launch = json.loads(saved('launch.json'))
    receipt = json.loads(saved('return.json'))
    session = receipt['session']
    if (launch['model'] != 'MacBookPro12,1' or launch['workspace'] != '8adf57e0'
            or launch['release'] != receipt['release'] or launch['boot_id'] == receipt['boot_id']
            or not re.fullmatch('session-[0-9a-f]{16}-[0-9a-f]{2}', session)):
        raise ValueError('unexpected routing trial')
    logs = {n: saved(f'evidence/{session}/{n}') for n in FILES}
    result = replay(session, logs, launch['release'], irq=True, routing=True)
    print(json.dumps(dict(session=session, release=launch['release'],
                          **result['routing']['upstream']), indent=2))
