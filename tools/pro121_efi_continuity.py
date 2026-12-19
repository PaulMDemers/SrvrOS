"""Replay one archived Pro EFI trial. Observations cannot grant a display lease."""
import argparse
import hashlib
import json
from pathlib import Path

from bcm43602_inventory import isolation_observation
from pro121_efi_report import FILES, verify


def audit(run):
    launch = json.loads((run / 'launch.json').read_text())
    receipt = json.loads((run / 'return.json').read_text())
    release = launch['release']
    session = receipt['session']
    if (launch['model'] != 'MacBookPro12,1' or launch['workspace'] != '8adf57e0'
            or receipt['release'] != release or receipt['grants'] != 0
            or not receipt['boot_id'] or receipt['boot_id'] == launch['boot_id']
            or Path(session).name != session or session == '..'):
        raise ValueError('mismatched trial')
    folder = run / 'evidence' / session
    logs = {name: (folder / name).read_bytes() for name in FILES}
    if receipt['logs'] != {k: hashlib.sha256(v).hexdigest() for k, v in logs.items()}:
        raise ValueError('archive changed')
    if verify(session, logs, release) != 'consistent':
        raise ValueError('no matching observation')
    lines = logs['boot.log'].decode().splitlines()
    dma = isolation_observation([s for s in lines if s.startswith('bcm43602-dma:')], release)
    if dma['translation']:
        raise ValueError('unexpected remapper state')
    ahci = [s for s in lines if s.startswith('bcm43602-ahci:')]
    if ahci != [f'bcm43602-ahci: sample={i} enabled=1 ports=1 start=1 fis=1 '
                'list_running=1 receive_running=1 issued_or_active=0' for i in range(2)]:
        raise ValueError('unexpected SSD engine samples')
    # Restrict the interpretation to this early observation path. The USB
    # controller is started after the survey and cannot be treated as idle.
    cursor = -1
    for prefix, expected in (
            ('bcm43602-dma: observed=', None),
            ('bcm43602-ahci: sample=0 ', ahci[0]),
            ('bcm43602-ahci: sample=1 ', ahci[1]),
            ('bcm43602-ssd: stable=', 'bcm43602-ssd: stable=1 wide=1'),
            ('bcm43602-pin: installed=', 'bcm43602-pin: installed=1'),
            ('bcm43602-engines: ', 'bcm43602-engines: complete=1 camera_mmio=0 peer_writes=0'),
            ('pro121-efi: ', None), ('pro121-efi-after: ', None), ('xhci: protocol USB ', None)):
        indices = [i for i, line in enumerate(lines) if line.startswith(prefix)]
        if not indices or indices[0] <= cursor or (len(indices) != 1 and not prefix.startswith('xhci:')):
            raise ValueError(f'missing, mixed or reordered observation {prefix}')
        cursor = indices[0]
        if expected and lines[cursor] != expected:
            raise ValueError(f'unexpected observation {prefix}')
    return dict(release=release, session=session, dma=dma, ssd_engines_running=True,
                usb_start_after_survey=True, spare_gpu_pages=[8704, 12864],
                spare_stolen_pages=[8705, 12865], end_exclusive=True,
                unproven=['firmware', 'engines', 'dma', 'readers', 'cache'], grants=0)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('run', type=Path)
    args = parser.parse_args()
    print(json.dumps(audit(args.run), indent=2))
