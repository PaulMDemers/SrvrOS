#!/usr/bin/env python3
"""Exercise restartable exFAT mount recovery on private, disposable volume images."""
import argparse
from pathlib import Path
import re
import struct
from tempfile import TemporaryDirectory
import zlib

from exfat_test_image import ExfatFixture
from exfat_undo import ENTRY, FAT, LARGE_GAP, SECTOR, START, transform, validate
from mk_exfat_image import write_boot_regions
from test_exfat_undo import run
from test_storage_leases import empty_image


def numbers(result):
    return tuple(map(int, re.search(r'mount-replay: PASS writes=(\d+) flushes=(\d+)', result).groups()))


def replay_faults(driver, root):
    source, image, output = (root / name for name in ('base', 'cuts', 'restored'))
    source.write_bytes(empty_image(2*1024*1024, cluster_shift=1).data)
    run(driver, source, 'append-seed')
    transform('provision', source, image, driver)
    old = image.read_bytes()
    run(driver, image, 'append-changed', 0, 0, 0, 3, status=78)
    dirty = image.read_bytes()
    assert dirty[106] == 2
    trace = run(driver, image, 'mount-replay', SRVROS_TRACE_WRITES='1')
    writes, flushes = numbers(trace)
    assert image.read_bytes() == old and flushes == 3
    assert numbers(run(driver, image, 'mount-replay')) == (0, 0)
    count, = struct.unpack_from('<I', dirty, START+8)
    assert writes == count+3
    records = list(ENTRY.iter_unpack(dirty[START+SECTOR:START+SECTOR+count*ENTRY.size]))
    assert all(before != after for _, before, after in records)
    cases = 0
    for slot, maximum in enumerate((writes, writes, flushes, flushes, writes)):
        for number in range(1, maximum+1):
            image.write_bytes(dirty)
            args = [0]*5
            args[slot] = number
            run(driver, image, 'mount-replay', *args, status=(1,77,1,78,79)[slot])
            interrupted = image.read_bytes()
            retry = numbers(run(driver, image, 'mount-replay'))
            if interrupted[106] == 2:
                remaining = sum(interrupted[at:at+SECTOR] != before for at, before, _ in records)
                assert retry == (remaining+3, flushes) and image.read_bytes() == old
            else:
                # After durable clean publication a torn log cleanup is harmless.
                assert retry == (0, 0) and image.read_bytes() == interrupted
                assert interrupted[:START] == old[:START] and interrupted[FAT:] == old[FAT:]
            cases += 1

    # Tear a payload write, then tear its rollback at a smaller byte count.
    i = next(i for i, (_, before, after) in enumerate(records)
             if all(before[n] != after[n] for n in (1, 200, 400)))
    offset, before, after = records[i]
    image.write_bytes(old)
    run(driver, image, 'append-changed', 0, 0, 0, 0, 4+i, status=79, SRVROS_TEAR_BYTES='350')
    run(driver, image, 'mount-replay', 0, 0, 0, 0, 1+i, status=79, SRVROS_TEAR_BYTES='100')
    assert image.read_bytes()[offset:offset+SECTOR] == before[:100]+after[100:350]+before[350:]
    transform('recover', image, output, driver)
    assert output.read_bytes() == old
    run(driver, image, 'mount-replay')
    assert image.read_bytes() == old

    def deny(data, mode='mount-replay', **options):
        image.write_bytes(data)
        result = run(driver, image, mode, status=1, **options)
        assert 'REFUSED writes=0 flushes=0' in result and image.read_bytes() == data

    for mode in ('mount-readonly', 'mount-portable', 'mount-auth'):
        deny(dirty, mode)
    run(driver, image, 'inspect-cut')
    run(driver, image, 'clean-check', 'refuse')
    run(driver, image, 'writable-check', status=2)
    assert image.read_bytes() == dirty
    deny(dirty, SRVROS_FAIL_READ_OFFSET=str(START+SECTOR))
    deny(dirty, SRVROS_TEST_BLOCK_BYTES='4096')
    for at in (START, START+28, START+SECTOR+100, offset+10):
        damaged = bytearray(dirty)
        damaged[at] ^= 1
        deny(damaged)

    # Correct checksums alone must never authorize a bad destination or graph.
    body = START+SECTOR
    bitmap = ExfatFixture(old).offset(3)
    index = next(i for i, (at, _, _) in enumerate(records) if at == bitmap)
    for invalid in (START, FAT+1, len(dirty), records[1][0], None):
        bad = bytearray(dirty)
        if invalid is None:
            bad[body+index*ENTRY.size+8+20] |= 1  # leak cluster 162 in the old bitmap
        else:
            struct.pack_into('<Q', bad, body, invalid)
        struct.pack_into('<I', bad, START+12, zlib.crc32(bad[body:body+count*ENTRY.size]))
        struct.pack_into('<I', bad, START+28, zlib.crc32(bad[START:START+28]))
        deny(bad)
    print(f'exfat-replay: PASS {cases} recovery interruptions, repeated tear and refusal checks', flush=True)


def persistent(driver, stack, root, shift):
    source, image, output = (root / (name+str(shift)) for name in ('base', 'managed', 'result'))
    sector = 1 << shift
    data = empty_image(8*1024*1024, sector_shift=shift, cluster_shift=16-shift).data
    # Preserve existing FAT alignment padding independently of the reserved log.
    at = 24*sector
    padding = 64*1024
    data[at:at] = bytes(padding)
    struct.pack_into('<Q', data, 72, len(data)//sector)
    for field in (80, 88):
        value, = struct.unpack_from('<I', data, field)
        struct.pack_into('<I', data, field, value+padding//sector)
    write_boot_regions(data)
    source.write_bytes(data)
    opts = {'SRVROS_TEST_BLOCK_BYTES': str(sector)}
    run(driver, source, 'append-seed', **opts)
    transform('provision', source, image, driver, large=True)
    old = image.read_bytes()
    assert old[at+LARGE_GAP:] == source.read_bytes()[at:]
    result = run(driver, image, 'append-changed', SRVROS_TRACE_WRITES='1', **opts)
    assert 'operation=PASS' in result
    validate(image, driver, '/vol')
    new = ExfatFixture(image.read_bytes())
    assert new.read('keep.txt') == bytes([(37^1)]) + bytes((i*17+37)&255 for i in range(1, 5*65536+512))
    assert new.read('anchor.txt') == b'unchanged'
    image.write_bytes(old)
    run(driver, image, 'append-changed', 0, 0, 0, 3, status=78, **opts)
    count, = struct.unpack_from('<I', image.read_bytes(), at+8)
    # Six allocated clusters contain only 641 sectors of actual data.
    # Identical zero padding must never reach the log or home location.
    assert 641 <= count < 650
    writes = [(int(o), int(n)) for o, n in re.findall(r'offset=(\d+) bytes=(\d+)', result)]
    home = [(o, n) for o, n in writes if o >= new.fat]
    assert sum(n for _, n in home) == count * SECTOR
    assert all(o//sector == (o+n-1)//sector for o, n in home)
    assert len(home) <= (count*SECTOR + sector-1)//sector + 3
    assert sum(n for _, n in writes) == count*(2*ENTRY.size + SECTOR) + 2*SECTOR + 4
    run(driver, image, 'mount-replay', 0, 0, 0, 0, len(home)//2, status=79, **opts)
    transform('recover', image, output, driver)
    assert output.read_bytes() == old
    run(driver, image, 'mount-replay', **opts)
    assert image.read_bytes() == old
    # A cut immediately after dirty publication needs only log cleanup.
    run(driver, image, 'append-changed', 0, 0, 0, 2, status=78, **opts)
    unchanged = run(driver, image, 'mount-replay', SRVROS_TRACE_WRITES='1', **opts)
    assert all(int(o) < new.fat for o in re.findall(r'offset=(\d+)', unchanged))
    assert image.read_bytes() == old
    # The production write-through cache translates byte operations into
    # aligned device requests. Interrupt a much larger commit and its replay.
    run(stack, image, 'undo-oversized', **opts)
    assert image.read_bytes() == old
    run(stack, image, 'undo-save-cut', status=78, **opts)
    stack_count, = struct.unpack_from('<I', image.read_bytes(), at+8)
    assert 3800 < stack_count <= 4096
    run(stack, image, 'undo-replay-cut', status=79, SRVROS_TEAR_BYTES='197', **opts)
    run(stack, image, 'undo-recover', **opts)
    assert image.read_bytes() == old
    run(stack, image, 'undo-save', **opts)
    validate(image, driver, '/vol')
    print(f'exfat-replay: PASS {sector}-byte sector, padded FAT, {count} direct and {stack_count} cached records')


def permissions(driver, root):
    source, image = root/'sidecar', root/'permissions'
    source.write_bytes(empty_image(4*1024*1024).data)
    run(driver, source, 'seed')
    transform('provision', source, image, driver)
    old = image.read_bytes()
    run(driver, image, 'replace', 0, 0, 0, 3, status=78)
    run(driver, image, 'mount-replay')
    assert image.read_bytes() == old
    run(driver, image, 'replace')
    run(driver, image, 'verify-replace')
    # A valid old allocation graph can still belong to another mountpoint.
    source.write_bytes(empty_image(4*1024*1024).data)
    other = root/'other-mount'
    transform('provision', source, other, driver)
    run(driver, other, 'desktop-append-seed')
    run(driver, other, 'desktop-append-changed', 0, 0, 0, 3, status=78)
    dirty = other.read_bytes()
    assert b'/fat/keep.txt' in dirty
    assert 'REFUSED writes=0 flushes=0' in run(driver, other, 'mount-replay', status=1)
    assert other.read_bytes() == dirty
    print('exfat-replay: PASS permissions rollback, subsequent replacement and mountpoint refusal')


def installed_root(driver, root):
    source, image = root/'root-template', root/'root-partition'
    source.write_bytes(empty_image(4 << 20).data)
    transform('provision', source, image, driver, mountpoint='/fat', large=True)

    def refused(mode):
        before = image.read_bytes()
        assert 'REFUSED writes=0 flushes=0' in run(driver, image, mode, status=1)
        assert image.read_bytes() == before

    # No preexisting sidecar. A sign-in boot must reject the old view even
    # if the interrupted write would have populated the missing sidecar.
    empty = image.read_bytes()
    run(driver, image, 'desktop-append-seed', 0, 0, 0, 3, status=78)
    refused('root-auth')
    run(driver, image, 'root-replay')
    assert image.read_bytes() == empty

    run(driver, image, 'desktop-append-seed')
    old = image.read_bytes()
    assert b'/fat/keep.txt' in old
    run(driver, image, 'desktop-append-changed', 0, 0, 0, 3, status=78)
    dirty = image.read_bytes()
    assert dirty[106] == 2
    for mode in ('root-clean-check', 'root-auth-check'):
        refused(mode)
    for mode in ('root-replay', 'root-auth'):
        for pos in (START+12, START+SECTOR+8, 12*SECTOR):
            damaged = bytearray(dirty)
            damaged[pos] ^= 1
            image.write_bytes(damaged)
            refused(mode)
        image.write_bytes(dirty)
        run(driver, image, mode, 0, 0, 0, 0, 1, status=79)
        assert image.read_bytes()[106] == 2
        run(driver, image, mode)
        assert image.read_bytes() == old
        assert 'PASS writes=0 flushes=0' in run(driver, image, mode)
    print('exfat-replay: PASS selected root, sign-in metadata, strict inspection and interrupted replay')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--driver', required=True, type=Path)
    parser.add_argument('--stack', required=True, type=Path)
    args = parser.parse_args()
    driver = args.driver.resolve()
    with TemporaryDirectory() as directory:
        root = Path(directory)
        replay_faults(driver, root)
        permissions(driver, root)
        installed_root(driver, root)
        for shift in (9, 12):
            persistent(driver, args.stack.resolve(), root, shift)
