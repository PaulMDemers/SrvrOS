"""Replay the unattended GT observation without granting hardware access."""
import argparse
import json
from pathlib import Path
import re

import pro112_alias as alias
import pro112_lease
import pro112_sample
from pro112_binding import require, firmware, CACHE_DONE, cache_proof

PAGES = (0xa000a000, 0xa0130000, 0xa0138000, 0xa0004000,
         0xa0002000, 0xa0012000, 0xa001a000, 0xa0022000)


def observations(boot, final, catalog):
    def rows(text):
        return [x for x in text.splitlines() if x.startswith(('pro112-gt:', 'pro112-gt-end:'))]

    records = rows(boot)
    require(len(records) == 3 and records == rows(final), 'GT continuity')
    previous = 0
    samples = []
    for index, line in enumerate(records[:2]):
        match = re.fullmatch(f'pro112-gt: phase={index} status=1 maps=4 reads=4 ' +
                             ''.join(k+'=(0x[0-9a-f]{16}) ' for k in ('request', 'ack', 'asls', 'swsci')) +
                             r'begin=(\d+) end=(\d+)', line)
        require(match, 'GT observation')
        *sample, begin, end = [int(x, 0) for x in match.groups()]
        require(begin > 0 and previous <= begin < end <= begin+300000 and
                all(x < 0xffffffff for x in sample), 'GT values or time')
        samples.append(sample)
        previous = end
    require(samples[0] == samples[1], 'GT drift')
    request, ack, asls, swsci = samples[0]
    page, stop = asls & ~4095, asls + 8192
    spans = [(base, base+length, kind) for base, length, kind in catalog
             if base < stop and base+length > page]
    nvs = bool(page and stop <= 2**32 and len(spans) == 1 and spans[0][0] <= page and
               spans[0][1] >= stop and spans[0][2] == 3)
    require(records[2] == f'pro112-gt-end: v=1 stable=1 retired=8 nvs={int(nvs)} retained=0 '
            'engine_reads=0 writes=0 ownership=0', 'GT retirement or firmware extent')
    require(boot.index(records[0]) < boot.index('pro112-bind:') < boot.index('pro112-pattern: phase=fill')
            < boot.index(records[1]) < boot.index(records[2]), 'GT phase order')
    return dict(request=request, ack=ack, asls=hex(asls), swsci=hex(swsci), nvs=nvs,
                quiet_samples=request == ack == 0, engine_reads=0, wake_authorized=False)


def verify(folder):
    boot, final = [(folder/name).read_text() for name in ('boot.log', 'exit.log')]
    cmd, = [line for line in boot.splitlines() if line.startswith('cmdline: ')]
    dual = cmd.endswith((' srvros.pro112-dual=once', ' srvros.pro112-motion=once', ' srvros.pro112-startup=once', ' srvros.pro112-immediate=once', ' srvros.pro112-composite=once', ' srvros.pro112-present=once', ' srvros.pro112-live=once', ' srvros.pro112-forced=once', ' srvros.pro112-apps=once', ' srvros.pro112-interactive=once', ' srvros.pro112-interactive=home', ' srvros.pro112-interactive=full'))
    rehearsal = dual or cmd.endswith((' srvros.pro112-rehearse=once', ' srvros.pro112-flip=once'))
    pair = dual or cmd.endswith(' srvros.pro112-pair=once')
    sample = pro112_sample.verify(folder, qualification=not (rehearsal or pair), automatic_gt=True)
    if rehearsal or pair:
        expected = (0, 16, 0xc00000, 0x20660462, 0xc00000, 0, 0xf0101a, 0, 0, 0, 0, 0)
        require([tuple(v for _, v in raw) for raw in sample['raw_samples']] == [expected, expected],
                'graphics DRHD changed')
    lease = pro112_lease.verify(boot, final, automatic=True, retained=rehearsal, pair=pair)
    base = lease['base']
    patterns = [x for x in final.splitlines() if x.startswith('pro112-pattern:')]
    require([x.split()[1] for x in patterns if 'phase=periodic' not in x] ==
            ['phase=fill', 'phase=launch', 'phase=exit', 'phase=clear'], 'pattern order')
    for line in patterns:
        row = dict(x.split('=') for x in line.split()[1:])
        require(int(row['base'], 0) == base and row['checked'] == ('5299200' if pair else '2649600') and
                (row['phase'] == 'clear' or row['mapped'] == '1'), 'RAM check')
    result = observations(boot, final, firmware(boot, completion=CACHE_DONE)['samples'][0]['catalog'])
    cpu, second = cache_proof(boot)['cpu_samples']
    graph = alias.inspect_graph(alias.census(boot), cpu, extra=PAGES)
    result['prior_aliases'] = {hex(p): graph['drhd_aliases'][hex(p)] for p in PAGES}
    result['cache'] = {hex(p): alias.effective_at(cpu, 2, p) for p in PAGES}
    for p in PAGES[:2]:
        policy = result['cache'][hex(p)]
        require(not result['prior_aliases'][hex(p)] and policy == alias.effective_at(second, 2, p)
                and policy.get('effective') == 0, 'wake cache or alias')
    return dict(gt=result, lease=lease)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('folder', type=Path)
    print(json.dumps(verify(parser.parse_args().folder), indent=2))
