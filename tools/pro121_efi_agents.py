"""Decode the bounded, pointer-free survey after checking the EFI receipt."""
import argparse
import json
from pathlib import Path
import re

BDFS = ('00:02.0', '00:03.0', '00:1b.0')
IDS = (0x162b8086, 0x160c8086, 0x9ca08086)


def decode(log, vm=False):
    lines = [line for line in log.splitlines()
             if line.startswith(('pro121-agents:', 'pro121-agent:', 'pro121-interface:'))]
    if len(lines) != 7:
        raise ValueError('Incomplete or duplicated EFI client survey')

    def read(prefix, fields):
        keys = fields.split()
        pattern = prefix + ': ' + ' '.join(k + r'=(\d{1,10})' for k in keys)
        match = re.fullmatch(pattern, lines.pop(0))
        if not match or max(map(int, match.groups())) > 0xffffffff:
            raise ValueError('Malformed ' + prefix)
        return dict(zip(keys, map(int, match.groups())))

    summary = read('pro121-agents', 'version checked released gops grants')
    if (summary['version'] != 1 or summary['grants'] or not 1 <= summary['checked'] <= 128
            or summary['released'] != summary['checked'] or summary['gops'] > 128):
        raise ValueError('Unverified EFI release')
    rows = {}
    for i, rid in enumerate((16, 24, 216)):
        p = read('pro121-agent', 'rid present id command entries opens modes drivers children exclusive shared')
        q = read('pro121-interface', 'rid protocols entries managing gops gop_entries gop_managing')
        if p.pop('rid') != rid or q.pop('rid') != rid:
            raise ValueError('Unexpected PCI order')
        if not p['present']:
            if not i or vm or any(p.values()) or any(q.values()):
                raise ValueError('Missing device or stale values')
        elif (p['present'] != 1 or not 0 < p['id'] < 0xffffffff or p['command'] >= 65535
              or (not vm and p['id'] != IDS[i]) or p['entries'] > min(128, p['opens'])
              or (not p['entries'] and p['opens']) or p['modes'] > 63
              or bool(p['modes']) != bool(p['entries']) or p['shared'] > 7
              or p['shared'] & (1 << i) or (p['shared'] and not p['modes'] & 56)
              or p['drivers'] + p['children'] > p['entries'] or p['children'] > 16
              or p['exclusive'] > p['entries']
              or any(bool(p[k]) != bool(p['modes'] & mask)
                     for k, mask in [('drivers', 16), ('children', 8), ('exclusive', 32)])
              or q['gops'] > min(summary['gops'], 1+p['children'])
              or not q['gop_managing'] <= q['gop_entries'] <= 128*q['gops']
              or not q['managing'] <= q['entries'] <= 128*q['protocols']
              or q['protocols'] > 64*(1+p['children'])
              or q['entries']+q['gop_entries']+p['entries'] > 256*(1+p['children'])):
            raise ValueError('Inconsistent client report for ' + BDFS[i])
        rows[BDFS[i]] = dict(pci=p, interfaces=q)
    for i, a in enumerate(BDFS):
        for j, b in enumerate(BDFS):
            if bool(rows[a]['pci']['shared'] & (1 << j)) != bool(rows[b]['pci']['shared'] & (1 << i)):
                raise ValueError('Asymmetric shared agent')
    if sum(x['pci']['present'] for x in rows.values()) > summary['checked']:
        raise ValueError('More targets than handles')
    if vm and (not rows[BDFS[0]]['interfaces']['gops'] or not rows[BDFS[0]]['pci']['drivers']):
        raise ValueError('VM did not exercise GOP driver path')
    result = dict(summary=summary, functions=rows, synthetic=vm, ownership_granted=False)
    if any(line.startswith(('pro121-media:', 'pro121-opens:', 'pro121-split:', 'pro121-platform:', 'pro121-wake-pair:', 'pro121-exit-profile:', 'pro121-connector:', 'pro121-eg2:', 'pro121-panel:', 'pro121-providers:', 'pro121-pci-only:', 'pro121-route-refused:', 'pro121-routes:', 'pro121-rid:', 'pro121-gop:', 'pro121-link:', 'pro121-image:'))
           for line in log.splitlines()):
        import pro121_efi_routes
        result['routes'] = pro121_efi_routes.decode(log, result, vm)
    return result


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('log', type=Path)
    parser.add_argument('--vm', action='store_true')
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--require-routes", action="store_true")
    mode.add_argument("--require-path-refusal", action="store_true")
    mode.add_argument("--require-pci-only", action="store_true")
    mode.add_argument("--require-providers", action="store_true")
    args = parser.parse_args()
    result = decode(args.log.read_text(), args.vm)
    routes = result.get("routes", {})
    if args.require_path_refusal and not (args.vm and routes.get('refusal', {}).get('code') == [4, 1, 3]
            and not (routes['outputs'] or routes['images'] or routes['links'] or routes['changed']
                     or routes['efi_only'] or routes['kernel_only'])):
        parser.error("Expected the synthetic path refusal and matching PCI inventories")
    if args.require_pci_only:
        if not routes.get('pci_only'):
            parser.error("Missing dedicated PCI inventory")
        if args.vm and (routes['changed'] or routes['efi_only'] or routes['kernel_only']):
            parser.error("Q35 inventories disagree")
    if args.require_providers and not (routes.get('providers_only') and routes.get('outputs')):
        parser.error("Missing provider survey")
    if args.require_routes and (not routes.get('outputs') or routes.get('providers_only')):
        parser.error("Missing EFI route survey")
    print(json.dumps(result, sort_keys=True))
