"""Verify paired Pro display evidence. No signal here grants display ownership."""
import re
import sys
from pathlib import Path

from pro121_mapping_report import FILES, replay as mapping

KEYS = ('vga', 'fbc', 'status2', 'ddi', 'psr', 'status', 'trans')


def decode(rows, observed, fixture):
    count = 0 if fixture else 53
    if len(rows) != 3 or rows[0] != (
            f'pro121-readers: v=1 samples=2 guards=3 maps={count} unmaps={count} complete=1 grants=0'):
        raise ValueError('incomplete reader observation')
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
    return dict(samples=samples, changed=changed, grants=0)


def replay(session, logs, release, fixture=False):
    stages = mapping(session, logs, release, fixture, readers=not fixture)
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
    return dict(stages=stages, **decode(evidence, observed, fixture))


if __name__ == '__main__':
    root = Path(sys.argv[1])
    logs = {n: (root/n).read_bytes() for n in FILES}
    result = replay((root/'first').read_text(), logs, '0000000000000001', True)
    expected = [0x80002900, 0, 0, 0x82010006, 0x100001, 0x04000000, 0xc0000000]
    if result['changed'] or list(result['samples'][0]['raw'].values()) != expected:
        raise ValueError('wrong simulated reader values')
    print('PASS paired reader receipt, 14 synthetic words, grants=0')
