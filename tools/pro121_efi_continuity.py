"""Replay one archived Pro EFI trial. Observations cannot grant a display lease."""
import argparse
import hashlib
import json
from pathlib import Path

from bcm43602_inventory import isolation_observation
from pro121_efi_report import FILES, verify


# Fixed by the matching v2 observer and importer. The boot log stores
# fingerprints, not raw entries. Work in indices, never dereference a PTE.
FIRST, RING, RUN_END = 8704, 16111, 16127
SLOT, ALIGN = 4160, 64
ALIAS = 16383
PTE_PER_PAGE = 4096 // 8
MIN_APERTURE = (128 << 20) // 4096  # Intel 330835-003, MSAC
TABLE_ENTRIES = 1 << 20


def slot_coverage(first):
    """Half-open GPU page ranges and hypothetical 4 KiB GGTT protection."""
    end = first + SLOT
    if first < FIRST or first % ALIGN or end > RING:
        raise ValueError('outside the aligned spare candidates')
    lo = first // PTE_PER_PAGE
    hi = (end + PTE_PER_PAGE - 1) // PTE_PER_PAGE
    begin, limit = lo * PTE_PER_PAGE, hi * PTE_PER_PAGE
    return dict(gpu=[first, end], stolen=[first + 1, end + 1],
                table_pages=[lo, hi], extra_entries=limit - begin - SLOT,
                ring_entries=max(0, min(limit, RUN_END) - max(begin, RING)),
                primary_alias_entries=max(0, limit - max(begin, ALIAS)),
                inside_min_aperture=end <= MIN_APERTURE)


def decode_coverage():
    """Lower bounds for this profile, independent of the unrecorded MSAC."""
    slots = [slot_coverage(i) for i in range(FIRST, RING - SLOT + 1, ALIGN)]
    return dict(
        selected=slots[0], candidates=len(slots),
        common_gpu_pages=[max(s['gpu'][0] for s in slots), min(s['gpu'][1] for s in slots)],
        min_aperture_pages=MIN_APERTURE,
        candidates_inside_min_aperture=sum(s['inside_min_aperture'] for s in slots),
        linear_primary_aliases_at_minimum=MIN_APERTURE - ALIAS,
        table_cover_with_ring=[s['gpu'][0] for s in slots if s['ring_entries']],
        table_cover_with_primary_alias=[s['gpu'][0] for s in slots if s['primary_alias_entries']],
        # A slot-only filter cannot prevent an outside entry from being
        # redirected to the backing. This is a coverage gap, not a write.
        ggtt_pages_requiring_integrity=TABLE_ENTRIES // PTE_PER_PAGE,
        command_required_by_observer=7, iobar_base_observed=False,
        aperture_size_observed=False, selective_protection_proven=False)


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
    return platform_evidence(session, logs, release)


def platform_evidence(session, logs, release):
    """Shared checks after the caller verifies its profile-specific receipts."""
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
                usb_start_after_survey=True, spare_gpu_pages=[FIRST, FIRST + SLOT],
                spare_stolen_pages=[FIRST + 1, FIRST + SLOT + 1], end_exclusive=True,
                decode=decode_coverage(),
                unproven=['firmware', 'engines', 'dma', 'readers', 'cache'], grants=0)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('run', type=Path)
    args = parser.parse_args()
    print(json.dumps(audit(args.run), indent=2))
