"""Replay the Pro11,2 post-PCI root graph and inspect both DMAR units offline."""
import json
from pathlib import Path
import sys

import hardware_haswell_alias as alias
from hardware_haswell_cache import UNIT, effective_at
from haswell_vtd_admission_audit import model_leaf, CANDIDATE_LEAF
from haswell_vtd_read_audit import candidate_resource
from pro112_binding import CACHE_DONE, cache_proof, firmware, require
import pro112_ecam

DONE = 'pro112-alias: v=1 phase=post-pci complete=1 vt_d_reads=0 gpu_writes=0'
ADDR = ((1 << 39)-1) & ~4095


def census(text):
    require([x for x in text.splitlines() if x.startswith('pro112-alias:')] == [DONE],
            'missing, mixed or refused Pro census')
    require('hsw-alias-epoch:' not in text, 'mixed epochs')
    result = alias._parse(text, context=cache_proof, data_cap=16384,
                          firmware=lambda t: firmware(t, completion=CACHE_DONE))
    require(result and result['status'] == 'OBSERVED_MANAGED_ROOT_CONTEXT'
            and result['preparation'], 'incomplete root census')
    return result


def inspect_graph(proof, cpu, *, extra=()):
    # Preserve each canonical virtual path even when several parents share
    # the same table. Bound expansion independently of the raw table count.
    pages = {p['physical']: p for p in proof['raw_pages']}
    paths = [(proof['root'], 0)]
    hits = {hex(unit): [] for unit in (UNIT, UNIT+4096, *extra)}
    leaves = {12: 0, 21: 0, 30: 0}
    visited = 0
    while paths:
        pa, prefix = paths.pop()
        visited += 1
        page = pages[pa]
        level = page['level']
        shift = 39-9*level
        for i, word in enumerate(page['raw']):
            if not word & 1:
                continue
            va = prefix | (i << shift)
            if level < 3 and not word & 128:
                require(len(paths)+visited < 4096, 'virtual path expansion limit')
                paths.append((word & ADDR, va))
                continue
            leaves[shift] += 1
            base = (word & ADDR) >> shift << shift
            for unit in (UNIT, UNIT+4096, *extra):
                if base <= unit < base+(1 << shift):
                    pat = ((word >> (7 if level == 3 else 12)) & 1)*4 + ((word >> 3) & 3)
                    canonical = va | (0xffff << 48 if va & (1 << 47) else 0)
                    hits[hex(unit)].append(dict(virtual=hex(canonical+unit-base), shift=shift,
                                               table=pa, index=i, raw=word,
                                               cache=effective_at(cpu, pat, unit)))
                    require(len(hits[hex(unit)]) <= 4096, 'alias output limit')
    require({(a['table'], a['index']) for a in hits[hex(UNIT)]} ==
            {(a['table'], a['index']) for a in proof['target_leaves']}, 'GPU alias mismatch')
    return dict(table_paths=visited, leaves_by_shift=leaves, drhd_aliases=hits)


def continuity(proof, early):
    pages = {p['physical']: p for p in proof['raw_pages']}
    require(proof['root'] == early['root'] and proof['begin_us'] >= early['end'],
            'root or epoch mismatch')
    for level, key in enumerate(('root', 'pdpt', 'frame')):
        require(early[key] in pages and pages[early[key]]['level'] == level, 'ECAM path missing')
    # PCI enumeration may set accessed bits since the publication receipt.
    require(pages[early['root']]['raw'][384] & ~32 == early['root_before'][384] & ~32 and
            pages[early['pdpt']]['raw'][12] & ~32 == early['frame'] | 3, 'ECAM parents')
    for actual, expected in zip(pages[early['frame']]['raw'], early['pd'], strict=True):
        require(actual == expected or (expected != 0 and actual == expected | 32), 'ECAM leaf changed')


def verify(folder, *, automatic_gt=False):
    boot = (folder/'boot.log').read_text()
    proof = census(boot)
    early = pro112_ecam.verified_receipt(folder, automatic_gt=automatic_gt)
    continuity(proof, early)
    cpu, second = cache_proof(boot)['cpu_samples']
    graph = inspect_graph(proof, cpu)
    catalog = firmware(boot, completion=CACHE_DONE)['samples'][0]['catalog']
    gap = candidate_resource(catalog)
    leaf = model_leaf(cpu, CANDIDATE_LEAF)
    require(leaf == model_leaf(second, CANDIDATE_LEAF), 'cache policy changed')
    return dict(session=folder.name, scope='post-PCI sole managed kernel root',
                tables=proof['pages'], reads_per_pass=proof['reads_per_pass'],
                encoded_bytes_per_pass=proof['raw_encoded_bytes_per_pass'],
                elapsed_us=proof['end_us']-proof['begin_us'], identical_passes=True,
                ecam_large_pages=78, gpu_unit_gap=gap, prospective_gpu_leaf=leaf,
                **graph, vt_d_reads=0, translation_observed=False, ownership=False,
                native_mapping_authorized=False)


if __name__ == '__main__':
    print(json.dumps(verify(Path(sys.argv[1])), indent=2))
