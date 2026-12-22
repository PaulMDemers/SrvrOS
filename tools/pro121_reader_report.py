"""Verify paired Pro display evidence. No signal here grants display ownership."""
import re
import sys
from pathlib import Path

from pro121_mapping_report import FILES, replay as mapping
from pro121_irq_report import decode_irq

KEYS = ('vga', 'fbc', 'status2', 'ddi', 'psr', 'status', 'trans')


# Exact native pair from 707adea4bb41f7e1, in wire order.
PROFILE = dict(zip(KEYS, (0x80002900, 0, 0, 0x82010006, 0x100001, 0x04000000, 0xc0000000)))


def decode(rows, observed, fixture, irq=False):
    count = 0 if fixture else (89 if irq else 53)
    if len(rows) != 3 or not observed or observed < 0:
        raise ValueError('incomplete reader observation')
    summary = re.fullmatch(
        rf'pro121-readers: v=([12]) samples=2 guards=3 maps={count} unmaps={count} '
        r'complete=1(?: blockers=(\d+))? grants=0', rows[0])
    if not summary or (summary[1] == '2') != (summary[2] is not None):
        raise ValueError('invalid reader summary')
    samples = []
    last = observed
    for n, line in enumerate(rows[1:]):
        fields = ''.join(rf' {key}=(\d+)' for key in KEYS)
        match = re.fullmatch(rf'pro121-readers: n={n} begin=(\d+) end=(\d+)' + fields, line)
        if not match:
            raise ValueError('unexpected sample shape')
        begin, end, *words = map(int, match.groups())
        if not last < begin < end < 2**64 or max(words) >= 0xffffffff:
            raise ValueError('invalid time or floating register')
        last = end
        vga, fbc, segments, ddi, psr, status, trans = words
        samples.append(dict(begin=begin, end=end, raw=dict(zip(KEYS, words)),
                            vga_disabled=bool(vga >> 31), fbc_enabled=bool(fbc >> 31),
                            fbc_segments=segments & 4095, psr_enabled=bool(psr >> 31),
                            psr_state=status >> 29, pro_route=(ddi, trans) == (0x82010006, 0xc0000000),
                            recorded_psr=(psr, status) == (0x100001, 0x04000000)))
    changed = [k for k in KEYS if samples[0]['raw'][k] != samples[1]['raw'][k]]
    mismatches = [k for k in KEYS if any(s['raw'][k] != PROFILE[k] for s in samples)]
    blockers = sum(1 << KEYS.index(k) for k in mismatches) | (128 if changed else 0)
    if summary[2] is not None and int(summary[2]) != blockers:
        raise ValueError('kernel reader verdict disagrees with raw evidence')
    return dict(samples=samples, changed=changed, mismatches=mismatches, blockers=blockers,
                profile_match=not blockers, version=int(summary[1]), grants=0)


def verify_psr(rows, result):
    quiet = dict(imr=0x03030307, iir=0, isr=0, misc_imr=0xbbf88000, misc_iir=0,
                 ier=0, master=0, status=0x04000000, perf=0, cmd=0x00900007,
                 pin=0x100, msi=0xd005)
    samples = result['irq']['snapshots']
    if result['blockers'] or len(samples) != 4 or any(s['raw'] != quiet for s in samples):
        raise ValueError('PSR reader or interrupt baseline changed')
    route = [(0x44464, quiet['misc_imr']), (0x4446c, 0), (0x44200, 0)]
    reads = [(0x64834, quiet['imr']), (0x64838, 0), (0x44468, 0), (0x44460, 0),
             (0x6f840, quiet['status']), (0x6f844, 0), (0x64834, quiet['imr']), (0x64838, 0)]
    expected = [pair for read in reads * 2 for pair in route + [read] + route]
    if len(rows) != 113 or rows[-1] != (
            'pro121-psr: baseline=1 quiet=1 maps=112 unmaps=112 writes=0 grants=0'):
        raise ValueError('incomplete or refused PSR observation')
    for n, (offset, value) in enumerate(expected):
        if rows[n] != f'pro121-psr-read: n={n} offset={offset} value={value}':
            raise ValueError(f'unexpected PSR observation {n}')
    return dict(reads=len(expected), maps=112, unmaps=112, writes=0, grants=0)


def replay(session, logs, release, fixture=False, *, irq=False, psr=False, routing=False):
    profile = 'irq' if irq else True
    if psr:
        if fixture or not irq:
            raise ValueError('PSR requires the native IRQ observation')
        profile = 'psr-dry'
    if routing:
        if not irq or psr:
            raise ValueError('routing requires IRQ brackets only')
        profile = 'routing'
    stages = mapping(session, logs, release, fixture, readers=False if fixture else profile)
    boot = logs['boot.log'].decode()

    def rows(name):
        return [s for s in logs[name].decode().splitlines() if s.startswith('pro121-readers')]

    evidence = rows('boot.log')
    if rows('exit.log') != evidence:
        raise ValueError('late reader data')
    if not fixture:
        if stages['kernel']['display'] != ('00000000b0000000', '2560', '1600', '10240'):
            raise ValueError('wrong Pro mode')
        for marker, count in [('bcm43602-pin: installed=1', 1),
                              ('list_running=1 receive_running=1 issued_or_active=0', 2),
                              ('translation=0 root_present=1', 2),
                              ('observed=1 fenced=1 domain_verified=0 live_allowed=0', 1)]:
            if boot.count(marker) != count:
                raise ValueError('missing DMA guard ' + marker)
        if any(line.startswith(('pro121-first:', 'pro121-wake:', 'pro121-init:'))
               for line in logs['exit.log'].decode().splitlines()):
            raise ValueError('unexpected engine trial')
    observed = int(re.search(r'^pro121-map: loaded=\d+ prepared=\d+ observed=(\d+)', boot, re.M)[1])
    result = dict(stages=stages, **decode(evidence, observed, fixture, irq))
    records = [s for s in boot.splitlines() if s.startswith('pro121-irq')]
    if any([s for s in logs[name].decode().splitlines() if s.startswith('pro121-irq')] != records
           for name in FILES):
        raise ValueError('late interrupt evidence')
    if irq:
        if result['version'] != 2:
            raise ValueError('missing reader verdict')
        result['irq'] = decode_irq(records, observed, result['samples'])
    elif records:
        raise ValueError('interrupt data outside profile')
    trace = [s for s in boot.splitlines() if s.startswith('pro121-psr')]
    for name in FILES:
        if [s for s in logs[name].decode().splitlines() if s.startswith('pro121-psr')] != trace:
            raise ValueError('late PSR observation')
    if psr:
        result['psr'] = verify_psr(trace, result)
    elif trace:
        raise ValueError('unexpected PSR evidence')
    routes = [s for s in boot.splitlines() if s.startswith('pro121-route')]
    if any([s for s in logs[name].decode().splitlines() if s.startswith('pro121-route')] != routes
           for name in FILES):
        raise ValueError('late routing records')
    if routing:
        from pro121_routing_report import decode as decode_routing
        result['routing'] = decode_routing(routes, observed, result['irq']['snapshots'], fixture)
    elif routes:
        raise ValueError('routing data outside profile')
    return result


if __name__ == '__main__':
    root = Path(sys.argv[1])
    logs = {n: (root/n).read_bytes() for n in FILES}
    routing = sys.argv[2:] == ['routing']
    irq = routing or sys.argv[2:] == ['reader-irq']
    result = replay((root/'first').read_text(), logs, '0000000000000001', True, irq=irq, routing=routing)
    if routing:
        route = result['routing']
        first = route['snapshots'][0]
        if (route['changed'] or first['index_port'] != 0x3000 or first['tolud'] != 0x94000000
                or len(first['ports']) != 5 or first['ports']['00:1c.4']['windows']['io']['limit'] != 0x6fff):
            raise ValueError('wrong routing fixture')
        print('PASS routing brackets=2 words=162 ports=5 grants=0')
    if irq:
        expected = [0x03030302, 1, 1 << 19, 0xfff7ffff, 1 << 19, 1 << 19,
                    0x80400000, 0x04000000, 37, 0x100007, 0x100, 0xd005]
        for row in result['irq']['snapshots']:
            if list(row['raw'].values()) != expected:
                raise ValueError('unexpected IRQ fixture')
        print('PASS four interrupt brackets, pending event retained, delivery unverified')
    if result['version'] != 2 or not result['profile_match']:
        raise ValueError('wrong simulated reader verdict')
    print('PASS paired reader receipt, 14 synthetic words, grants=0')
