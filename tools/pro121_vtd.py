"""Offline MacBookPro12,1 shared-unit rehearsal. No live transition provider."""
import argparse
import json
from pathlib import Path
import struct
import subprocess
import tempfile

from bcm43602_inventory import inventory
from bcm43602_requesters import baseline
from pro121_exclusion import audit, receipt

GPU, WIFI, SSD = '00:02.0', '03:00.0', '04:00.0'
USB, AUDIO = '00:14.0', '00:1b.0'
PAGE, ARENA = 4096, 0x1000000
# Addresses and permissions invented for software tests, never boot addresses.
POOLS = {USB: (0xa0, 1, 0x21e0000, 57), AUDIO: (0xd8, 2, 0x29e0000, 189)}
PLATFORM = {'DMAR scopes and reserved ranges', 'capabilities and walk width',
            'firmware and inherited root ownership', 'interrupt remapping preserved',
            'queue and fault ownership', 'topology freeze and alias containment',
            'ATS and peer routing covered', 'fresh root and private table storage',
            'independent recovery path', 'submission freeze and prior write drain'}
# These are proof boundaries, not register programming instructions.
PHASES = ('freeze', 'drain', 'table_visibility', 'root_selection', 'root_ack',
          'context_invalidation', 'iotlb_invalidation', 'write_drain',
          'translation_ack', 'independent_walk', 'fault_check', 'desktop_check')


def require(condition, message):
    if not condition:
        raise ValueError(message)


def build_images(*profiles):
    root = Path(__file__).resolve().parents[1]
    with tempfile.TemporaryDirectory() as tmp:
        exe = Path(tmp) / 'fixture'
        subprocess.run(['cc', '-std=c11', '-Wall', '-Wextra', '-Werror', '-Ikernel/include',
                        'tools/pro121_vtd_fixture.c', 'kernel/diagnostics/intel_peer_dma_tables.c',
                        '-o', exe], cwd=root, check=True, timeout=60)
        return {mode: subprocess.check_output([exe, mode] if mode else [exe], timeout=10)
                for mode in profiles}


def build_fixture():
    return build_images('')['']


def allocations():
    for name, (rid, _, start, count) in POOLS.items():
        for i in range(count):
            yield (rid, start + i*8192), (1 + i % 3 if name == USB else 1)


class PageLease:
    """Single-use synthetic allocation. A rejected transition permanently pins it."""
    sequence = ('mapped', 'visible', 'submitted', 'completed', 'unpublished',
                'invalidated', 'drained', 'scrubbed', 'reusable')

    def __init__(self, tables, owner, address, epoch):
        require(epoch > 0 and (owner, address) in tables, 'unowned page')
        self.owner, self.address, self.epoch = owner, address, epoch
        self.access = tables[owner, address]
        self.position = 0
        self.pinned = False

    def advance(self, event, owner, address, epoch, access):
        if (self.pinned or self.position >= len(self.sequence) or
                event != self.sequence[self.position] or
                (owner, address, epoch, access) != (self.owner, self.address, self.epoch, self.access)):
            self.pinned = True
            return False
        self.position += 1
        return True


def exercise_pages(image):
    # All events describe a hypothetical driver, including removal and flush
    # completion. This never changes the encoded image or any physical page.
    tables = decode(image)[0]
    for key, access in tables.items():
        lease = PageLease(tables, *key, 1)
        for event in lease.sequence:
            require(lease.advance(event, *key, 1, access), 'page lifecycle refused')
        for skip in range(len(lease.sequence) - 1):
            truncated = PageLease(tables, *key, 1)
            for event in lease.sequence[:skip]:
                require(truncated.advance(event, *key, 1, access), 'prefix failed')
            require(not truncated.advance('reusable', *key, 1, access) and truncated.pinned,
                    'premature reuse')
    return dict(leases=len(tables), rejected_early_reuse=len(tables)*(len(PageLease.sequence)-1))


def decode(image, *, ssd_pages=None, wifi_control=False):
    """Audit every reachable entry, including absent context slots and sparse holes."""
    require(0 < len(image) <= 64 * PAGE and len(image) % PAGE == 0, 'bad arena size')
    visited = set()
    leaves = {}

    def page(address):
        offset = address - ARENA
        require(0 <= offset < len(image) and not offset % PAGE and offset not in visited,
                'foreign, shared or cyclic table')
        visited.add(offset)
        return struct.unpack_from('<512Q', image, offset)

    def branch(pointer, shift, prefix, rid):
        require(pointer & 4095 == (1 if shift == 39 else 3), 'invalid table pointer')
        entries = page(pointer & ~4095)
        require(any(entries), 'empty branch')
        for slot, entry in enumerate(entries):
            if not entry:
                continue
            va = prefix | (slot << shift)
            if shift > 12:
                branch(entry, shift - 9, va, rid)
            else:
                require(entry & ~3 == va and entry & 3, 'remap or invalid leaf flags')
                leaves[rid, va] = entry & 3

    domains = {rid: domain for rid, domain, _, _ in POOLS.values()}
    expected = dict(allocations())
    if wifi_control:
        require(ssd_pages is None, 'separate synthetic profiles only')
        domains[0x300] = 3
        for i, access in enumerate((1, 2, 1, 2)):
            expected[0x300, 0x3200000+i*PAGE] = access
    if ssd_pages is not None:
        require(bool(ssd_pages), 'empty SSD context')
        domains[0x400] = 3
        for address, access in ssd_pages.items():
            require(access in (1, 2, 3) and not address % PAGE and
                    0x3100000 <= address < 0x310d000, 'outside synthetic SSD pool')
            expected[0x400, address] = access
    root = page(ARENA)
    buses = {rid >> 8 for rid in domains}
    for bus in range(256):
        ptr, upper = root[2*bus:2*bus+2]
        if bus not in buses:
            require(not (ptr or upper), 'unexpected root entry')
            continue
        require(ptr & 4095 == 1 and not upper, 'invalid root entry')
        context = page(ptr - 1)
        for devfn in range(256):
            rid = bus << 8 | devfn
            lo, hi = context[2*devfn:2*devfn+2]
            if rid not in domains:
                require(not (lo or hi), 'unexpected requester context')
                continue
            require(hi == (domains[rid] << 8 | 2), 'wrong domain or walk width')
            branch(lo, 39, 0, rid)
    require(leaves == expected, 'unexpected DMA page or permission')
    require(len(visited)*PAGE == len(image), 'orphan table page')
    return leaves, len(visited)


def walk(image):
    leaves, pages = decode(image)
    return dict(table_pages=pages, leaves=len(leaves), contexts=sorted(POOLS),
                absent_contexts=65536-len(POOLS))


def classify(functions):
    """Linux groups are minimum review boundaries. They are never domain IDs."""
    ref = baseline()
    require(functions.keys() == ref.keys(), 'PCI population changed')
    groups = {}
    for name, expected in ref.items():
        row = functions[name]
        require(all(row[k] == v for k, v in expected.items()), f'identity or route changed: {name}')
        if name == GPU:
            continue
        groups.setdefault(expected['linux_group'], []).append(name)
    require(len(groups) == 21 and len(ref) == 26, 'unexpected Pro topology')
    policies = {}
    for members in groups.values():
        group = tuple(sorted(members))
        for name in group:
            if name in POOLS or name in (SSD, WIFI):
                require(len(group) == 1, 'unresolved domain alias')
            if name in POOLS:
                duty = 'verified page ledger and completion'
            elif name == SSD:
                duty = 'guarantee no inherited SSD DMA for entire context absence'
            elif name == WIFI:
                duty = 'continuous Wi-Fi fence, no context'
            elif ref[name]['header'] & 1:
                duty = 'forwarding only, verify routing and aliases'
            else:
                duty = 'guarantee no DMA for entire context absence'
            policies[name] = dict(boundary=group, obligation=duty)
    return policies


def obligations(policies):
    proofs = set(PLATFORM)
    for name, row in policies.items():
        proofs.add('boundary ' + ','.join(row['boundary']))
        proofs.add(name + ' ' + row['obligation'])
    return proofs


def rehearse(image, proofs, checkpoints, epoch=1):
    """A synthetic frozen epoch must survive every boundary. No rollback on ambiguity."""
    require(epoch > 0, 'invalid epoch')
    required = obligations(classify(baseline()))
    missing = sorted(required - proofs)
    if missing:
        return dict(outcome='preserve_inherited', missing=missing, completed=[])
    walk(image)
    completed = []
    published = False
    for serial, phase in enumerate(PHASES, 1):
        # Once root selection is attempted even a missing ack is ambiguous.
        published |= phase == 'root_selection'
        if checkpoints.get(phase) != (epoch, serial, 'ok'):
            return dict(outcome='retain_both_roots' if published else 'discard_unpublished',
                        failed=phase, completed=completed)
        completed.append(phase)
    return dict(outcome='synthetic_desktop_only', completed=completed)


def scenarios(image, policies):
    """Counterfactual proof fixtures. No phase here consults or controls hardware."""
    proofs = obligations(policies)
    good = {phase: (1, i, 'ok') for i, phase in enumerate(PHASES, 1)}
    result = rehearse(image, proofs, good)
    require(result['outcome'] == 'synthetic_desktop_only', 'reference rehearsal failed')
    # Even if every other issue were solved, leaving the running SSD as
    # observed is incompatible with this root. A pinned page is not a hold.
    ssd = SSD + ' ' + policies[SSD]['obligation']
    blocked = rehearse(image, proofs - {ssd}, good)
    require(blocked['missing'] == [ssd], 'SSD dependency lost')
    for proof in proofs:
        failed = rehearse(image, proofs - {proof}, good)
        require(failed['outcome'] == 'preserve_inherited', 'missing dependency accepted')
    counts = dict(discard_unpublished=0, retain_both_roots=0)
    for i, phase in enumerate(PHASES, 1):
        for bad in (None, (1, i, 'fault'), (1, i, 'timeout'), (2, i, 'ok'), (1, i-1, 'ok')):
            failed = rehearse(image, proofs, {**good, phase: bad})
            require(failed.get('failed') == phase, 'fault escaped phase')
            counts[failed['outcome']] += 1
    return dict(counterfactual=result, ssd_alone=blocked, page_checks=exercise_pages(image),
                omitted_proofs=len(proofs),
                injected_failures=counts)


def simulate(folder, release):
    report = audit(folder, release, require_peers=True)
    dma = inventory(receipt(folder, release), release, require_pins=True)
    pci = dma['requesters']
    policies = classify(pci['functions'])
    require(dma['unit'] == '0xfed91000' and not dma['translation'] and dma['root_present']
            and dma['gsts'] == '0x41000000' and not dma['live_allowed'], 'unexpected unit')
    require(len(pci['early_enabled']) == 23 and pci['early_enabled'] == pci['late_enabled']
            and '00:1f.3' not in pci['early_enabled'] and not report['peer_config']['changed']
            and not report['peer_config']['command_changes'], 'PCI change requires review')
    require(report['software_sealed'] and not report['native_retirement_allowed'], 'GPU guard')
    pages = dma['audit']['driver_pages']
    require((pages['usb_pages'], pages['hda_pages'], pages['other_tagged_pages']) == (57, 189, 0)
            and dma['ssd']['pinned_pages'] == 2, 'allocation census changed')
    ahci = dma['audit']['inherited']['ahci']['samples']
    require(len(ahci) == 2 and all(s['list_running'] and s['receive_running'] for s in ahci),
            'inherited SSD state changed')
    for name, policy in policies.items():
        row = pci['functions'][name]
        policy['commands'] = [row['early'], row['late']]
        policy['sampled_activity'] = report['peers']['sampled_activity'].get(name, 'unobserved')
        config = report['peer_config']['samples'][0]['functions'].get(name)
        if config:
            policy['transactions_pending'] = config['transactions_pending']
    image = build_fixture()
    # Archived observations cannot supply continuous holds, even for Wi-Fi.
    captured = rehearse(image, set(), {})
    return dict(session=folder.name, release=release, observation=captured,
                shared_unit=dma['unit'], graphics_preserved_separately=GPU,
                policies=policies, synthetic_tables=walk(image), synthetic_tests=scenarios(image, policies),
                ssd_pinned_pages=dma['ssd']['pinned_pages'],
                ssd_observation=dict(pinned_pages=dma['ssd']['pinned_pages'],
                                     extent_bytes=[dma['ssd'][k]['bytes'] for k in ('command_list', 'received_fis')],
                                     issued_or_active=[s['issued_or_active'] for s in ahci],
                                     engines_running=True, ownership_verified=dma['ssd']['ownership_verified']),
                running_ssd_has_no_candidate_context=True, wifi_context=False,
                native_transition_allowed=False, native_retirement_allowed=False)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--release', required=True)
    parser.add_argument('session', type=Path)
    args = parser.parse_args()
    print(json.dumps(simulate(args.session, args.release), indent=2))
