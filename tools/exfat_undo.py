#!/usr/bin/env python3
"""Prepare or roll back a disposable, unmounted SrvrOS exFAT volume image."""
import argparse
from pathlib import Path
import shutil
import struct
import zlib

from exfat_candidate import candidate, check, DRIVER, UNDO_GUID
from mk_exfat_image import write_boot_regions

SECTOR = 512
START = 24 * SECTOR
GAP = 1024 * 1024
FAT = START + GAP
ENTRY = struct.Struct('<Q512s512s')
HEADER = struct.Struct('<8sIIQII')


def validate(path, driver, mountpoint):
    check([shutil.which('fsck.exfat') or '/usr/sbin/fsck.exfat', '-n', path], ': clean.')
    check([driver, path, 'writable-check', '--mountpoint', mountpoint], 'writable-check: PASS')


def boot_region(src, dirty):
    size = src.seek(0, 2)
    src.seek(0)
    boot = bytearray(src.read(START))
    if (len(boot) != START or boot[3:11] != b'EXFAT   ' or boot[108] != 9 or boot[110] != 1
            or struct.unpack_from('<Q', boot, 64)[0] != 0
            or struct.unpack_from('<Q', boot, 72)[0] * SECTOR != size
            or struct.unpack_from('<I', boot, 80)[0] * SECTOR != (FAT if dirty else START)
            or struct.unpack_from('<H', boot, 106)[0] != (2 if dirty else 0)):
        raise ValueError('Expected an exact-size standalone 512-byte single-FAT image in the correct state')
    boot[106] = 0
    expected = bytearray(boot)
    write_boot_regions(expected)
    if expected != boot:
        raise ValueError('Damaged or mismatched boot regions')
    return boot, size


def provision(src, dst):
    boot, size = boot_region(src, False)
    if any(boot[9 * SECTOR:10 * SECTOR]):
        raise ValueError('OEM parameters already in use')
    heap, = struct.unpack_from('<I', boot, 88)
    boot[9 * SECTOR:9 * SECTOR + 16] = UNDO_GUID
    struct.pack_into('<QI', boot, 72, (size + GAP) // SECTOR, FAT // SECTOR)
    struct.pack_into('<I', boot, 88, heap + GAP // SECTOR)
    write_boot_regions(boot)
    dst.write(boot)
    dst.seek(FAT)
    shutil.copyfileobj(src, dst, GAP)


def prefix_tear(home, before, after):
    # A torn sector may contain a prefix of the new write and the old suffix.
    cut = next((i for i, (a, b) in enumerate(zip(home, after)) if a != b), SECTOR)
    return home[cut:] == before[cut:]


def rollback(src, dst):
    boot, size = boot_region(src, True)
    header = src.read(SECTOR)
    magic, count, crc, volume_size, serial, checksum = HEADER.unpack_from(header)
    if (boot[9 * SECTOR:9 * SECTOR + 16] != UNDO_GUID or magic != b'SRVLOG01'
            or not 1 <= count <= 512 or volume_size != size
            or serial != struct.unpack_from('<I', boot, 100)[0]
            or checksum != zlib.crc32(header[:28]) or any(header[HEADER.size:])):
        raise ValueError('Invalid undo header or wrong volume')
    body = src.read(count * ENTRY.size)
    if len(body) != count * ENTRY.size or zlib.crc32(body) != crc:
        raise ValueError('Incomplete or corrupt undo records')
    seen = set()
    for offset, before, after in ENTRY.iter_unpack(body):
        if offset in seen or offset % SECTOR or not FAT <= offset <= size - SECTOR:
            raise ValueError('Invalid undo sector')
        seen.add(offset)
        src.seek(offset)
        if not prefix_tear(src.read(SECTOR), before, after):
            raise ValueError('Current sector conflicts with transaction')
    dst.write(boot)
    dst.seek(FAT)
    src.seek(FAT)
    shutil.copyfileobj(src, dst, GAP)
    for offset, before, _ in ENTRY.iter_unpack(body):
        dst.seek(offset)
        dst.write(before)


def transform(action, source, output, driver=DRIVER, mountpoint='/vol'):
    with candidate(source, output) as (src, dst, work):
        snapshot_path = work.with_name('source.exfat')
        with snapshot_path.open('x+b') as snapshot:
            shutil.copyfileobj(src, snapshot, GAP)
            snapshot.flush()
            if action == 'provision':
                validate(snapshot_path, driver, mountpoint)
                provision(snapshot, dst)
            elif action == 'recover':
                rollback(snapshot, dst)
            else:
                raise ValueError('Unknown action')
        dst.flush()
        validate(work, driver, mountpoint)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('action', choices=['provision', 'recover'])
    parser.add_argument('source', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--mountpoint', default='/vol')
    args = parser.parse_args()
    try:
        transform(args.action, args.source, args.output, mountpoint=args.mountpoint)
    except (OSError, ValueError, struct.error) as error:
        parser.error(str(error))


if __name__ == '__main__':
    main()
