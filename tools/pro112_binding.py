"""Offline only. Exercise a hypothetical mapping on a copy, never a device."""
import argparse
import hashlib
import json
from pathlib import Path
import struct

from hardware_haswell_firmware import _parse

IDENTITY = (0x0d268086, 0x03000008, 0x012e106b, 0x0d048086, 0x8c4b8086)
PIN = '38f56f3f1dbe82cc595108821e5e64bbce66306375b97d8fd2973dcf336c05d3'
DONE = 'pro112-preflight: firmware=1 dma=0 slots=0 gpu_writes=0'
FULL, APERTURE, PAGES = 524288, 65536, 5175


def require(ok, reason):
    if not ok:
        raise ValueError(reason)


def firmware(text, *, completion=DONE):
    lines = [line for line in text.splitlines()
             if line.startswith(('pro112-firmware', 'pro112-preflight:'))]
    require(lines and lines[-1] == completion and
            sum(line.startswith('pro112-preflight:') for line in lines) == 1, 'completion')
    packet = ''.join(line.replace('pro112-firmware', 'hsw-firmware', 1) + '\n'
                     for line in lines)
    result = _parse(packet, IDENTITY, PIN, completion)
    require(result and result['status'] == 'OBSERVED', 'firmware refused')
    return result


CACHE_DONE = 'pro112-preflight: cache=1 dma=0 slots=0 gpu_writes=0'


def cache_proof(text):
    """Verify both firmware endpoints, raw CPU samples and eight RAM walks."""
    from hardware_haswell_cache import _parse as parse_cache

    def decode(packet):
        return firmware(packet, completion=CACHE_DONE)

    require(not any(line.startswith('hsw-firmware:') for line in text.splitlines()),
            'mixed firmware profiles')
    proof = parse_cache(text, decode=decode, signature=0x40661, completion='pro112-preflight:',
                        prefix='pro112-firmware')
    require(proof and proof['status'] == 'OBSERVED_CONTEXT', 'cache refused')
    return proof


def digest(data):
    value = 14695981039346656037
    for byte in data:
        value = ((value ^ byte) * 1099511628211) & 0xffffffffffffffff
    return value


def reconstruct(text, *, pages=PAGES):
    require(pages in (PAGES, 2*PAGES), "surface count")

    def rows(tag):
        prefix = 'pro112-' + tag + ': '
        return [dict(item.split('=', 1) for item in line[len(prefix):].split())
                for line in text.splitlines() if line.startswith(prefix)]

    g, = rows('ggtt')
    owner, = rows('owner')
    held, = rows('hold')
    base = int(held['base'], 0)
    require(g['status'] == 'observed' and int(g['reads']) == 2 * FULL and
            g['passes'] == '2' and g['ownership'] == g['writes'] == '0', 'GGTT')
    require(held['status'] == 'held' and int(held['pages']) == pages and
            held['gpu_writes'] == '0' and int(owner['candidate'], 0) == base and
            owner['rechecked'] == '1' and 0 < base <= 0x7b800000 - pages * 4096
            and base % 2097152 == 0, 'reservation')
    runs = rows('run')
    require(0 < len(runs) == int(owner['runs']) == int(owner['emitted']) <= 128, 'run count')
    data = bytearray()
    for i, run in enumerate(runs):
        start, count, raw, step = (int(run[k], 0) for k in ('start', 'pages', 'raw', 'step'))
        require(int(run['index']) == i and start * 4 == len(data) and count > 0 and
                start + count <= (APERTURE if start < APERTURE else FULL) and
                step in (0, 1) and 0 <= raw <= 0xfffffffe - (count - 1) * 4096 * step, 'run')
        for j in range(count):
            word = raw + j * 4096 * step
            pa = (word & 0xfffff000) | ((word & 0x7f0) << 28)
            require(not word & 1 or not base <= pa < base + pages * 4096, 'alias')
            data.extend(struct.pack('<I', word))
    require(len(data) == 4 * FULL and digest(data) == int(g['hash'], 0) and
            digest(data[:4 * APERTURE]) == int(owner['aperture_hash'], 0), 'table hashes')
    return bytes(data), base


def rehearse(original, base, stop=PAGES, corrupt=None):
    # The tail is a test fixture only. Use synthetic present-only low addresses.
    # No inference about cache policy, DMA identity or authority over these slots.
    require(isinstance(original, bytes) and len(original) == FULL * 4 and
            0 <= stop <= PAGES and base % 2097152 == 0 and
            0 < base <= 0x7b800000 - PAGES * 4096, 'model bounds')
    start = (FULL - PAGES) * 4
    work = bytearray(original)
    saved = []
    try:
        for i in range(stop):
            offset = start + 4 * i
            saved.append((offset, work[offset:offset + 4]))
            struct.pack_into('<I', work, offset, (base + 4096 * i) | 1)
        if corrupt is not None:
            work[corrupt * 4] ^= 1
        expected = b''.join((base + 4096 * i + 1).to_bytes(4, 'little') for i in range(stop))
        require(work == original[:start] + expected + original[start + 4 * stop:], 'bind mismatch')
    finally:
        for offset, old in reversed(saved):
            work[offset:offset + 4] = old
        require(work == original, 'restore mismatch')
    return stop


def audit(text):
    raw, base = reconstruct(text)
    present = sum(raw[i] & 1 for i in range(0, len(raw), 4))
    return dict(simulated_only=True, table_sha256=hashlib.sha256(raw).hexdigest(),
                present=present, absent=FULL - present, base=base,
                restored_prefixes=[rehearse(raw, base, n) for n in (0, 1, PAGES // 2, PAGES - 1, PAGES)],
                hardware_binding_allowed=False, dma_verified=False, slot_ownership=False)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('boot_log', type=Path)
    checks = parser.add_mutually_exclusive_group()
    checks.add_argument('--require-firmware', action='store_true')
    checks.add_argument('--require-cache', action='store_true')
    args = parser.parse_args()
    text = args.boot_log.read_text()
    result = audit(text)
    if args.require_firmware:
        result['firmware'] = firmware(text)
    if args.require_cache:
        result['cache'] = cache_proof(text)
        result['firmware'] = firmware(text, completion=CACHE_DONE)
    print(json.dumps(result, indent=2))
