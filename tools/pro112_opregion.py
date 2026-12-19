"""Replay the fixed Pro11,2 OpRegion header and advertised status observations."""
import argparse
import json
from pathlib import Path
import re

from pro112_binding import require, firmware, CACHE_DONE, cache_proof
import pro112_alias as alias
import pro112_gt

HEADER = 'pro112-opregion: v=1 complete=1 status=1 checks=3 views=2 active=0 mappings=0 writes=0 ownership=0'
MAGIC = [0x65746e49, 0x6172476c, 0x63696870, 0x6d654d73, 8]


def samples(text):
    lines = [x for x in text.splitlines() if x.startswith(('pro112-opregion:', 'pro112-fw-'))]
    require(len(lines) == 29 and lines[0] == HEADER, 'firmware completion')
    previous = 0
    values = []
    for phase in range(2):
        start = 1+14*phase
        row = re.fullmatch(f'pro112-fw-sample: phase={phase} '+r'reads=(\d+) begin=(\d+) end=(\d+)', lines[start])
        require(row, 'sample header')
        reads, begin, end = map(int, row.groups())
        require(begin > 0 and previous <= begin < end <= begin+100000 and
                (not phase or begin-previous <= 100000), 'sample timing')
        previous = end
        words = []
        for i in range(13):
            row = re.fullmatch(f'pro112-fw-word: phase={phase} index={i} value=(0x[0-9a-f]{{16}})', lines[start+1+i])
            require(row and int(row[1], 0) < 0xffffffff, 'firmware word')
            words.append(int(row[1], 0))
        boxes = words[6]
        require(words[:5] == MAGIC and words[5] >> 24 in (1, 2) and boxes <= 31, 'OpRegion header')
        present = [bool(boxes & mask) for mask in (1, 1, 1, 2, 4, 4)]
        require(reads == 7+sum(present) and all(ok or not word for ok, word in zip(present, words[7:])),
                'unadvertised field')
        values.append(words)
    require(values[0] == values[1], 'firmware drift')
    return dict(version=hex(words[5]), boxes=boxes, reads_per_phase=reads,
                fields=[hex(v) if ok else None for ok, v in zip(present, words[7:])],
                matches_air_idle_fields=words[5] == 0x02000000 and boxes == 31 and not any(words[7:]),
                wake_authorized=False)


def verify(folder):
    result = pro112_gt.verify(folder)
    gt = result['gt']
    require(gt['quiet_samples'] and gt['asls'] == '0x7ad18190' and gt['swsci'] == '0x8000'
            and gt['nvs'], 'wrong Pro endpoint')
    boot, final = [(folder/name).read_text() for name in ('boot.log', 'exit.log')]
    require(boot.index('pro112-gt-end:') < boot.index(HEADER) and
            final.index(HEADER) < final.index('pro112-gt-auto:'), 'phase order')
    catalog = firmware(boot, completion=CACHE_DONE)['samples'][0]['catalog']
    require((0x7ad14000, 0x3f000, 3) in catalog, 'NVS extent')
    page = 0x7ad18000
    for cpu in cache_proof(boot)['cpu_samples']:
        graph = alias.inspect_graph(alias.census(boot), cpu, extra=(page,))
        hit, = graph['drhd_aliases'][hex(page)]
        require(hit['virtual'] == '0xffff80007ad18000' and hit['shift'] == 21 and
                not hit['raw'] & 0x1018 and all(hit['cache'][k] == 6 for k in ('mtrr', 'pat', 'effective')),
                'direct-map policy')
    result['opregion'] = samples(boot)
    require(result['opregion'] == samples(final), 'snapshot drift')
    return result


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('folder', type=Path)
    print(json.dumps(verify(parser.parse_args().folder), indent=2))
