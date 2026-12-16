"""Verify a retained Pro11,2 graphics DRHD observation. No live access."""
import argparse
import json
from pathlib import Path

import hardware_air61_register_sample as sampler
from hardware_air61_read_qualification import bind_source, qualification_envelope
from haswell_vtd_capability_audit import decode_sample
import pro112_alias
from pro112_binding import CACHE_DONE, cache_proof, firmware, require

DONE = 'pro112-sample: attempted=1 complete=1 unit=0 target_writes=0'
DRY = 'pro112-series: attempted=1 complete=1 target_reads=0 target_writes=0'


def verify(folder, *, qualification=False, automatic_gt=False):
    require(not automatic_gt or qualification, "GT requires no-read qualification")
    baseline = pro112_alias.verify(folder, automatic_gt=automatic_gt)
    boot = (folder/'boot.log').read_text()
    require(not baseline['drhd_aliases']['0xfed90000'], 'prior graphics alias')
    require([x for x in boot.splitlines() if x.startswith(('pro112-sample:', 'pro112-series:'))]
            == [DRY if qualification else DONE]
            and boot.index(pro112_alias.DONE) < boot.index(DRY if qualification else DONE), 'sample status or order')
    alias = pro112_alias.census(boot)
    envelope = qualification_envelope if qualification else sampler.envelope
    proof = envelope((folder/'window.log').read_text(), (folder/'exit.log').read_text(),
                     folder.name, pro112=True)
    require('passes' in proof and proof['root'] == alias['root'], 'missing sample or changed root')
    bound = bind_source(proof, alias, cache_proof(boot), firmware(boot, completion=CACHE_DONE), folder.name)
    result = bound if qualification else sampler.sampled(bound)
    if not qualification:
        result['graphics_drhd'] = decode_sample(result['raw_samples'][0])
    result['passes'] = [{k: v[k] for k in ('begin', 'end', 'pages', 'words', 'census_bytes',
                         'slot_begin', 'slot_end', 'target_reads', 'retirement_verified',
                         'claim_released')} for v in result['passes']]
    return result


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('folder', type=Path)
    parser.add_argument('--qualification', action='store_true')
    args = parser.parse_args()
    print(json.dumps(verify(args.folder, qualification=args.qualification), indent=2))
