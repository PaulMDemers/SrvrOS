"""Verify the private Pro11,2 pre-PCI receipt against the later Retina boot."""
import json
from pathlib import Path
import re
import sys

import hardware_haswell_ecam as ecam
from pro112_binding import CACHE_DONE, cache_proof, firmware, require


def early(text, exit_text, session):
    header = ecam.one(text, 'hsw-ecam:', ecam.HEADER.replace('v=5', 'v=6'))
    state, complete, name, epoch, root, frame = header
    require(re.fullmatch(ecam.SESSION, session) and name == session, 'ECAM session')
    require((state, complete) == ('3', '1'), 'ECAM not adopted')
    ref = ecam.one(exit_text, 'hsw-ecam-ref:', ecam.REF.replace('v=5', 'v=6'))
    require(ref == (name, epoch, root, frame, state, '1', '1'), 'ECAM reference')
    raw, stamp, ok = ecam.blob(text, pro112=True)
    require(ok, 'incomplete ECAM proof')
    proof = ecam.decode(raw, pro112=True)
    require((int(root, 16), int(frame, 16), int(epoch)) ==
            (proof['root'], proof['frame'], proof['begin']), 'ECAM identity')
    require(stamp > proof['end'], 'ECAM report ordering')
    return proof, stamp


def check_return(text, *, automatic_gt=False):
    prefix = 'retina-trial: desktop returned='
    events = [line for line in text.splitlines() if line.startswith((prefix, 'pro112-gt-auto:'))]
    expected = ['pro112-gt-auto: desktop=0 saving=1', prefix+'0'] if automatic_gt else [prefix+'1']
    require(events == expected, 'desktop return')


def verified_receipt(folder, *, automatic_gt=False, peer=False):
    boot = (folder/'boot.log').read_text()
    exit_text = (folder/'exit.log').read_text()
    receipt = (folder/'ecam.log').read_text()
    proof, stamp = early(receipt, exit_text, folder.name)
    require(boot.splitlines().count('pro112-ecam: state=3 adopted=1 invalidations=39936 vt_d_reads=0 gpu_writes=0') == 1,
            'missing PCI adoption')
    if peer:
        require(not automatic_gt and [x for x in exit_text.splitlines()
                if x.startswith(('pro112-wlan: saving', 'retina-trial: desktop returned=', 'pro112-gt-auto:'))]
                == ['pro112-wlan: saving baseline and returning to Ubuntu',
                    'retina-trial: desktop returned=0'], 'unattended WLAN return')
    else:
        check_return(exit_text, automatic_gt=automatic_gt)
    late = cache_proof(boot)
    fw = firmware(boot, completion=CACHE_DONE)['samples'][0]
    require(proof['end'] <= fw['pm_us'][0] and late['cpu_samples'][1]['context_us'][1] < stamp,
            'early and late measurement order')
    for key in ('identity', 'table_pa', 'dmar_base64', 'catalog'):
        require(proof['firmware'][0]['samples'][0][key] == fw[key], 'changed '+key)
    for a, b in zip(proof['cpus'], late['cpu_samples']):
        require(a['raw'][:10] == b['raw'][:10] and a['raw'][21:] == b['raw'][21:] and
                all(a[k] == b[k] for k in ('root','cr4','hhdm')), 'changed CPU/cache state')
    return proof


def verify(folder):
    proof = verified_receipt(folder)
    return dict(session=folder.name, adopted=True, large_pages=78, equivalent_pages=39936,
                elapsed_us=proof['end']-proof['begin'], frame=proof['frame'], root=proof['root'],
                words=proof['words'], processors=proof['policy'][0][-2],
                alias_census_complete=False, vt_d_reads=0, gpu_writes=0)


if __name__ == '__main__':
    print(json.dumps(verify(Path(sys.argv[1])), indent=2))
