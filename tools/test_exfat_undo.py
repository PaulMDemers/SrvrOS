#!/usr/bin/env python3
"""Interrupt the real exFAT writer on disposable images and verify whole-image recovery."""
import argparse
from collections import Counter
import os
from pathlib import Path
import re
import struct
import subprocess
from tempfile import TemporaryDirectory
import zlib

from exfat_undo import ENTRY, FAT, SECTOR, START, transform, validate
from exfat_test_image import ExfatFixture
from mk_exfat_image import write_boot_regions
from recover_exfat_append import recover
from test_storage_leases import empty_image


def run(driver, image, mode, *args, status=0, **options):
    proc = subprocess.run([driver, image, mode, *map(str, args)], text=True,
                          capture_output=True, timeout=60, env={**os.environ, **options})
    assert proc.returncode == status, (mode, args, proc.returncode, proc.stdout, proc.stderr)
    return proc.stdout


def refused(function, *args):
    try:
        function(*args)
    except ValueError:
        return
    raise AssertionError('unexpected recovery or provisioning')


def exercise(driver, root):
    source, image, output = (root / name for name in ('source', 'work', 'result'))
    source.write_bytes(empty_image(2*1024*1024, serial=1234, cluster_shift=3).data)
    run(driver, source, 'append-seed')
    original = source.read_bytes()
    transform('provision', source, image, driver)
    old = image.read_bytes()
    assert source.read_bytes() == original and old[FAT:] == original[START:]
    trace = run(driver, image, 'append-changed', SRVROS_TRACE_WRITES='1')
    new = image.read_bytes()
    validate(image, driver, '/vol')
    writes, flushes = map(int, re.search(r'operation=PASS writes=(\d+) flushes=(\d+)', trace).groups())
    offsets = [int(n) for n in re.findall(r'write-trace: call=\d+ offset=(\d+)', trace)]
    assert len(offsets) == writes and offsets[:3] == [START+SECTOR, START, 106]
    assert offsets[-3:] == [106, START, START+SECTOR] and not any(new[START:FAT])
    assert all(at >= FAT for at in offsets[3:-3])
    # Check actual barriers surrounding the log, dirty flag, home writes and cleanup.
    events = ''.join('F' if line.startswith('flush') else 'W'
                     for line in trace.splitlines() if '-trace:' in line)
    assert events == 'WWFWF' + 'W'*(writes-6) + 'FWFWWF', events
    expected = bytes((i*17+37) & 255 for i in range(5*4096+512))
    for raw, data in ((old, expected[:8192]), (new, bytes([expected[0]^1])+expected[1:])):
        fixture = ExfatFixture(raw)
        assert fixture.read('keep.txt') == data and fixture.read('anchor.txt') == b'unchanged'
    entry = old.index('keep.txt'.encode('utf-16le'), FAT) - 66
    assert old[entry] == 0x85 and old[entry+52:entry+56] != new[entry+52:entry+56]
    counts = Counter()

    def interrupt(slot, number, **options):
        args = [0]*5
        args[slot] = number
        image.write_bytes(old)
        result = run(driver, image, 'append-changed', *args, status=(0,77,0,78,79)[slot], **options)
        if slot in (0, 2):
            assert 'operation=FAIL' in result, result
        cut = image.read_bytes()
        if cut[106] == 2:
            run(driver, image, 'writable-check', '--mountpoint', '/vol', status=2)
            transform('recover', image, output, driver)
            assert image.read_bytes() == cut and output.read_bytes() == old
            output.unlink()
            counts['rolled back'] += 1
        elif cut[:START] == new[:START] and cut[FAT:] == new[FAT:]:
            counts['new'] += 1
        else:
            assert cut[:START] == old[:START] and cut[FAT:] == old[FAT:]
            counts['old'] += 1
        return cut

    for slot, maximum in enumerate((writes, writes, flushes, flushes, writes)):
        for number in range(1, maximum+1):
            interrupt(slot, number)
    assert all(counts[key] for key in ('old', 'new', 'rolled back'))
    # Persist exactly the checksum and new valid length, leaving the old pointer.
    call = offsets.index(entry - entry % SECTOR)+1
    torn = interrupt(4, call, SRVROS_TEAR_BYTES=str(entry % SECTOR+48))
    assert torn[106] == 2 and torn[entry:entry+48] == new[entry:entry+48]
    assert torn[entry+48:entry+96] == old[entry+48:entry+96]
    refused(recover, image, output, '/keep.txt', driver)
    refused(transform, 'recover', image, source, driver)
    assert source.read_bytes() == original
    refused(transform, 'provision', image, output, driver)
    foreign = bytearray(torn)
    foreign[100] ^= 1
    foreign[106] = 0
    write_boot_regions(foreign)
    foreign[106] = 2
    image.write_bytes(foreign)
    refused(transform, 'recover', image, output, driver)
    assert not output.exists()
    body = START+SECTOR
    count, = struct.unpack_from('<I', torn, START+8)
    for at in (START, START+28, body+8, entry+64):
        bad = bytearray(torn)
        bad[at] ^= 1
        image.write_bytes(bad)
        refused(transform, 'recover', image, output, driver)
        assert not output.exists() and image.read_bytes() == bad
    for address in (START, FAT+1, len(torn), struct.unpack_from('<Q', torn, body+ENTRY.size)[0]):
        bad = bytearray(torn)
        struct.pack_into('<Q', bad, body, address)
        struct.pack_into('<I', bad, START+12, zlib.crc32(bad[body:body+count*ENTRY.size]))
        struct.pack_into('<I', bad, START+28, zlib.crc32(bad[START:START+28]))
        image.write_bytes(bad)
        refused(transform, 'recover', image, output, driver)
        assert not output.exists()
    # Home writes can reach storage out of order before their flush.
    mixed = bytearray(torn)
    for i, offset in enumerate(offsets[3:-3]):
        prefix = (0, 11, 231, SECTOR)[i % 4]
        mixed[offset:offset+prefix] = new[offset:offset+prefix]
        mixed[offset+prefix:offset+SECTOR] = old[offset+prefix:offset+SECTOR]
    image.write_bytes(mixed)
    transform('recover', image, output, driver)
    assert output.read_bytes() == old
    output.unlink()
    image.write_bytes(new)
    refused(transform, 'recover', image, output, driver)
    refused(transform, 'provision', image, output, driver)
    assert not output.exists()
    # A second transaction must roll back to the previous successful version.
    run(driver, image, 'append-step', 0, 4, status=77)
    transform('recover', image, output, driver)
    assert output.read_bytes() == new
    output.unlink()
    print(f'exfat-undo: PASS {sum(counts.values())} interruptions {dict(counts)}')


def boundaries(driver, root):
    source, image, output = (root / name for name in ('base', 'managed', 'copy'))
    source.write_bytes(empty_image(4*1024*1024, cluster_shift=7).data)
    run(driver, source, 'append-seed')
    transform('provision', source, image, driver)
    old = image.read_bytes()
    # Both checksummed boot copies and the block size must agree.
    result = run(driver, image, 'writable-check', status=1, SRVROS_TEST_BLOCK_BYTES='4096')
    assert 'writable-check: REFUSED' in result and image.read_bytes() == old
    mixed = bytearray(old)
    mixed[9*SECTOR:10*SECTOR] = bytes(SECTOR)
    write_boot_regions(mixed)
    mixed[:12*SECTOR] = old[:12*SECTOR]
    image.write_bytes(mixed)
    result = run(driver, image, 'writable-check', status=1)
    assert 'writable-check: REFUSED' in result and image.read_bytes() == mixed
    image.write_bytes(old)
    # Six 64 KiB clusters cannot fit. Partial staging must never dirty the disk.
    result = run(driver, image, 'append-changed')
    assert 'operation=FAIL writes=0 flushes=0' in result and image.read_bytes() == old
    validate(image, driver, '/vol')
    image.unlink()

    source.write_bytes(empty_image(4*1024*1024).data)
    run(driver, source, 'seed')
    transform('provision', source, image, driver)
    old = image.read_bytes()
    result = run(driver, image, 'replace', SRVROS_TRACE_WRITES='1')
    assert 'operation=PASS' in result
    run(driver, image, 'verify-replace')
    validate(image, driver, '/vol')
    assert ExfatFixture(image.read_bytes()).read('.srvros/meta') != ExfatFixture(old).read('.srvros/meta')
    # Replacement and the nested permissions sidecar share one commit.
    assert result.count('offset=106 bytes=2') == 2
    image.write_bytes(old)
    run(driver, image, 'replace', 0, 0, 0, 3, status=78)
    transform('recover', image, output, driver)
    assert output.read_bytes() == old
    print('exfat-undo: PASS staging limit and replacement with permissions')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--driver', required=True, type=Path)
    with TemporaryDirectory() as directory:
        driver = parser.parse_args().driver.resolve()
        exercise(driver, Path(directory))
        boundaries(driver, Path(directory))
