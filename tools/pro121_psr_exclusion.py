"""Offline Pro12,1 PSR address inventory. No AML execution or hardware access."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import subprocess
import tempfile

from pro121_reader_report import FILES, replay

DSDT = 'b98865fbfe9b5212d039f43ec94878946b9bc62022a120faf84f71054c5d57ce'
TABLES = ['DSDT'] + [f'SSDT{i}' for i in range(1, 9)]
# Linux PCI resource evidence only. BAR4 is not in the native EFI fingerprint.
TARGETS = {'SystemMemory': (0xc0064834, 8), 'SystemIO': (0x3000, 8)}


def pci_profile(text):
    gpu = [block for block in text.split('\n\n') if block.startswith('00:02.0 ')]
    if len(gpu) != 1 or any(s not in gpu[0] for s in (
            '[8086:162b] (rev 09)', '[106b:013f]', 'Control: I/O+ Mem+',
            'Region 0: Memory at c0000000 (64-bit, non-prefetchable) [size=16M]',
            'Region 4: I/O ports at 3000 [size=64]')):
        raise ValueError('unrecognized Ubuntu graphics resources')


def classify(space, base, length):
    if not all(re.fullmatch(r'0x[0-9a-fA-F]+', x) for x in (base, length)):
        return 'unresolved'
    addr, size = int(base, 16), int(length, 16)
    start, span = TARGETS[space]
    if not size or addr + size > (1 << (16 if space == 'SystemIO' else 64)):
        return 'unresolved'
    return 'overlap' if addr < start + span and start < addr + size else 'disjoint'


def root_windows(text):
    # Downstream window placement only. This says nothing about upstream
    # forwarding, OPI address decoding or paths inside the processor.
    ports = {}
    for block in text.split('\n\n'):
        if not block.startswith('00:1c.'):
            continue
        bdf = block.split()[0]
        if bdf in ports or 'PCI bridge [0604]' not in block:
            raise ValueError('unexpected root port ' + bdf)
        ports[bdf] = {}
        for kind in ('I/O', 'Memory', 'Prefetchable memory'):
            windows = re.findall(rf'^\s*{kind} behind bridge: (\S+)', block, re.M)
            if len(windows) != 1:
                raise ValueError('missing or duplicate window ' + bdf)
            window = windows[0]
            if window == '[disabled]':
                status = 'disabled'
            else:
                if not re.fullmatch('[0-9a-f]+-[0-9a-f]+', window):
                    raise ValueError('unknown window ' + window)
                low, high = (int(v, 16) for v in window.split('-'))
                space = 'SystemIO' if kind == 'I/O' else 'SystemMemory'
                status = classify(space, hex(low), hex(high - low + 1))
            ports[bdf][kind] = dict(window=window, status=status)
    if set(ports) != {f'00:1c.{n}' for n in (0, 1, 2, 4, 5)}:
        raise ValueError('unexpected root port set')
    return ports


def inventory(text):
    # Only classify simple, literal iASL declarations. A nested expression
    # or a line wrap stays unresolved, including named firmware fields.
    text = re.sub(r'/\*.*?\*/|//[^\n]*', '', text, flags=re.S)
    regions = []
    for m in re.finditer(r'\bOperationRegion\s*\(\s*([^,]+),\s*(SystemMemory|SystemIO)\s*,', text):
        name, space = m.groups()
        rest = text[m.end():].split('\n', 1)[0].strip()
        declaration = re.fullmatch(r'([^,]+),\s*([^,]+)\)', rest)
        status = classify(space, *declaration.groups()) if declaration else 'unresolved'
        regions.append(dict(name=name.strip(), space=space, operands=rest, status=status))
    return dict(regions=regions, loads=len(re.findall(r'\bLoad(?:Table)?\s*\(', text)),
                source_literals=re.findall(r'\b0x0*(?:c006483[48]|6483[48])\b', text, re.I))


def check_table(name, data):
    if (len(data) < 36 or data[:4] != name[:4].encode() or
            int.from_bytes(data[4:8], 'little') != len(data) or sum(data) % 256):
        raise ValueError('invalid ACPI table ' + name)
    digest = hashlib.sha256(data).hexdigest()
    if name == 'DSDT' and digest != DSDT:
        raise ValueError('unrecognized DSDT')
    return digest


def inspect(capture):
    if (capture/'dmi/product_name').read_text().strip() != 'MacBookPro12,1':
        raise ValueError('wrong model')
    resources = (capture/'pci-resources.txt').read_text()
    pci_profile(resources)
    ports = root_windows(resources)
    if {p.stem for p in (capture/'acpi').glob('SSDT*.dat')} != set(TABLES[1:]):
        raise ValueError('unexpected SSDT set')
    tables = {}
    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp)
        for name in TABLES:
            data = (capture/'acpi'/(name + '.dat')).read_bytes()
            tables[name] = dict(sha256=check_table(name, data))
            (root/(name + '.dat')).write_bytes(data)
        for name in TABLES:
            # Avoid duplicate CPU namespace definitions in a joint disassembly.
            externals = ['SSDT4.dat', 'SSDT6.dat'] if name == 'DSDT' else ['DSDT.dat']
            subprocess.run(['iasl', '-e', *externals, '-d', name + '.dat'], cwd=root,
                           capture_output=True, check=True)
            text = (root/(name + '.dsl')).read_text()
            tables[name].update(inventory(text), guessed_methods=text.count('Unknown method, guessing'))
    return tables, ports


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('capture', type=Path)
    parser.add_argument('session', type=Path)
    parser.add_argument('release')
    args = parser.parse_args()
    logs = {name: (args.session/name).read_bytes() for name in FILES}
    result = replay(args.session.name, logs, args.release, irq=True, psr=True)
    tables, ports = inspect(args.capture)
    rows = [r for t in tables.values() for r in t['regions']]
    counts = {space: {status: sum(r['space'] == space and r['status'] == status for r in rows)
                      for status in ('disjoint', 'overlap', 'unresolved')} for space in TARGETS}
    print(json.dumps(dict(session=args.session.name, release=args.release, psr=result['psr'],
                          ubuntu_targets=TARGETS, native_iobar_verified=False,
                          ubuntu_root_windows=ports, counts=counts, tables=tables,
                          exclusive=False, grants=0), indent=2))


if __name__ == '__main__':
    main()
