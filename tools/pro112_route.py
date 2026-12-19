"""Replay Pro11,2 route observations. Compare complete captures without masking drift."""
import argparse
import json
from pathlib import Path
import re

import pro112_alias as alias
import pro112_opregion
from pro112_binding import require, cache_proof

OFFSETS = (0x70008, 0x71008, 0x72008, 0x7f008, 0x60400, 0x61400, 0x62400, 0x6f400,
           0x70180, 0x71180, 0x72180, 0x70280, 0x71280, 0x72280, 0x70080, 0x71080,
           0x72080, 0x68080, 0x68880, 0x69080, 0x64000, 0x64100, 0x64200, 0x64300,
           0x64400, 0x41000)
WELLS = (0xc0000000, 0x40000000, 0x40000000, 0x40000000)
DISPLAY = 'pro112-display: v=1 status=observed samples=2 mapped=526 retired=526 edges=5 writes=0 ownership=0'
END = 'pro112-route-end: v=1 stable=1 retired=1 writes=0 ownership=0'


def route(text):
    lines = text.splitlines()
    def fields(tag):
        line, = [x for x in lines if x.startswith('pro112-'+tag+':')]
        items = line.split()[1:]
        result = {k: int(v, 0) for k, v in (item.split('=') for item in items)}
        require(len(result) == len(items), 'duplicate '+tag)
        return result

    wells, plane = fields('wells'), fields('plane')
    require(tuple(wells['w'+str(i)] for i in range(4)) == WELLS and
            (wells['conf'], wells['ddi'], plane['control'], plane['cursor']) ==
            (0xc0000008, 0x82010006, 0x98000400, 0), 'Pro display context')
    require([x for x in lines if x.startswith('pro112-display:')] == [DISPLAY], 'display retirement')
    rows = [x for x in lines if x.startswith('pro112-route')]
    require(len(rows) == 63 and rows[-1] == END and lines.index(END) < lines.index(DISPLAY), 'route completion')
    previous = 0
    phases = []
    for n in (0, 1):
        start = 31*n
        sample = re.fullmatch(f'pro112-route: phase={n} valid=1 reads=26 '+r'begin=(\d+) end=(\d+)', rows[start])
        require(sample, 'route phase')
        begin, end = map(int, sample.groups())
        require(previous < begin < end <= begin+100000, 'route clock')
        previous = end
        for j, value in enumerate(WELLS):
            require(rows[start+1+j] == f'pro112-route-well: phase={n} index={j} before={value:#018x} after={value:#018x}',
                    'well changed')
        values = []
        for j, offset in enumerate(OFFSETS):
            row = re.fullmatch(f'pro112-route-word: phase={n} index={j} offset={offset:#018x} ' +
                               r'value=(0x[0-9a-f]{16})', rows[start+5+j])
            require(row and int(row[1], 0) < 0xffffffff, f'control {offset:#x}')
            values.append(int(row[1], 0))
        require([values[i] for i in (3, 7, 8, 14)] ==
                [wells['conf'], wells['ddi'], plane['control'], plane['cursor']], 'cross-check')
        phases.append(values)
    require(phases[0] == phases[1], 'route drift')
    return {hex(k): f'{v:#010x}' for k, v in zip(OFFSETS, values, strict=True)}


def verify(folder):
    prior = pro112_opregion.verify(folder)
    require(prior['opregion']['matches_air_idle_fields'], 'firmware status changed')
    boot, final = [(folder/name).read_text() for name in ('boot.log', 'exit.log')]
    controls = route(boot)
    require(controls == route(final) and
            [x for x in boot.splitlines() if x.startswith('pro112-route')] ==
            [x for x in final.splitlines() if x.startswith('pro112-route')], 'snapshot drift')
    pages = {0xa0045000} | {0xa0000000+(n & ~4095) for n in OFFSETS}
    census = alias.census(boot)
    for cpu in cache_proof(boot)['cpu_samples']:
        graph = alias.inspect_graph(census, cpu, extra=pages)
        for page in pages:
            require(not graph['drhd_aliases'][hex(page)] and
                    alias.effective_at(cpu, 2, page).get('effective') == 0, f'route alias/cache {page:#x}')
    return dict(model='MacBookPro11,2', session=folder.name, wells=list(map(hex, WELLS)),
                controls=controls, hardware_authority=False)


def compare(first, second):
    require(first['session'] != second['session'], 'same session')
    for k in ('model', 'wells', 'controls'):
        require(first[k] == second[k], 'different '+k)
    return dict(first, comparison_session=second['session'])


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('folder', type=Path)
    parser.add_argument('--compare', type=Path)
    args = parser.parse_args()
    result = verify(args.folder)
    if args.compare:
        result = compare(result, verify(args.compare))
    print(json.dumps(result, indent=2))
