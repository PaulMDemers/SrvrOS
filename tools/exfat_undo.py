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
LARGE_GAP = 8 * GAP
ENTRY = struct.Struct('<Q512s512s')
HEADER = struct.Struct('<8sIIQII')


def validate(path, driver, mountpoint):
    check([shutil.which('fsck.exfat') or '/usr/sbin/fsck.exfat', '-n', path], ': clean.')
    check([driver, path, 'writable-check', '--mountpoint', mountpoint], 'writable-check: PASS')


def boot_region(src, dirty):
    size = src.seek(0, 2)
    src.seek(0)
    first = src.read(SECTOR)
    if len(first) != SECTOR or not 9 <= first[108] <= 12:
        raise ValueError('Expected a 512 to 4096-byte logical sector')
    sector = 1 << first[108]
    boot = bytearray(first + src.read(24 * sector - SECTOR))
    if (len(boot) != 24 * sector or boot[3:11] != b'EXFAT   ' or boot[110] != 1
            or struct.unpack_from('<Q', boot, 64)[0] != 0
            or struct.unpack_from('<Q', boot, 72)[0] * sector != size
            or struct.unpack_from('<H', boot, 106)[0] != (2 if dirty else 0)):
        raise ValueError('Expected an exact-size standalone single-FAT image in the correct state')
    boot[106] = 0
    expected = bytearray(boot)
    write_boot_regions(expected)
    if expected != boot:
        raise ValueError('Damaged or mismatched boot regions')
    fat = struct.unpack_from('<I', boot, 80)[0] * sector
    if not len(boot) <= fat < size:
        raise ValueError('Invalid FAT offset')
    return boot, size, sector, fat


def provision(src, dst, large):
    boot, size, sector, fat = boot_region(src, False)
    if not large and (sector != SECTOR or fat != START):
        raise ValueError('Use --large for larger sectors or a padded FAT')
    oem = 9 * sector
    if any(boot[oem:oem + sector]):
        raise ValueError('OEM parameters already in use')
    gap = LARGE_GAP if large else GAP
    heap, = struct.unpack_from('<I', boot, 88)
    struct.pack_into('<16sI', boot, oem, UNDO_GUID, 2 if large else 0)
    struct.pack_into('<QI', boot, 72, (size + gap) // sector, (fat + gap) // sector)
    struct.pack_into('<I', boot, 88, heap + gap // sector)
    write_boot_regions(boot)
    dst.write(boot)
    dst.seek(len(boot) + gap)
    shutil.copyfileobj(src, dst, GAP)


def replay_matches(home, before, after):
    # An interrupted rollback can replace the start of a torn new prefix.
    first = 0
    end = SECTOR
    while first < end and home[first] == before[first]:
        first += 1
    while end > first and home[end-1] == before[end-1]:
        end -= 1
    return home[first:end] == after[first:end]


def rollback(src, dst):
    boot, size, sector, fat = boot_region(src, True)
    marker, version = struct.unpack_from('<16sI', boot, 9 * sector)
    if version == 2 and fat >= len(boot) + LARGE_GAP:
        gap, limit = LARGE_GAP, 4096
    elif version == 0 and sector == SECTOR and fat == FAT:
        gap, limit = GAP, 512
    else:
        raise ValueError('Unknown undo geometry')
    header = src.read(SECTOR)
    magic, count, crc, volume_size, serial, checksum = HEADER.unpack_from(header)
    if (marker != UNDO_GUID or magic != b'SRVLOG01'
            or not 1 <= count <= limit or volume_size != size
            or serial != struct.unpack_from('<I', boot, 100)[0]
            or checksum != zlib.crc32(header[:28]) or any(header[HEADER.size:])):
        raise ValueError('Invalid undo header or wrong volume')
    body = src.read(count * ENTRY.size)
    if len(body) != count * ENTRY.size or zlib.crc32(body) != crc:
        raise ValueError('Incomplete or corrupt undo records')
    seen = set()
    for offset, before, after in ENTRY.iter_unpack(body):
        if offset in seen or offset % SECTOR or not fat <= offset <= size - SECTOR:
            raise ValueError('Invalid undo sector')
        seen.add(offset)
        src.seek(offset)
        if not replay_matches(src.read(SECTOR), before, after):
            raise ValueError('Current sector conflicts with transaction')
    dst.write(boot)
    dst.seek(len(boot) + gap)
    src.seek(len(boot) + gap)
    shutil.copyfileobj(src, dst, GAP)
    for offset, before, _ in ENTRY.iter_unpack(body):
        dst.seek(offset)
        dst.write(before)


def transform(action, source, output, driver=DRIVER, mountpoint='/vol', *, large=False):
    with candidate(source, output) as (src, dst, work):
        snapshot_path = work.with_name('source.exfat')
        with snapshot_path.open('x+b') as snapshot:
            shutil.copyfileobj(src, snapshot, GAP)
            snapshot.flush()
            if action == 'provision':
                validate(snapshot_path, driver, mountpoint)
                provision(snapshot, dst, large)
            elif action == 'recover' and not large:
                rollback(snapshot, dst)
            else:
                raise ValueError('Expected provision [--large] or recover')
        dst.flush()
        validate(work, driver, mountpoint)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('action', choices=['provision', 'recover'])
    parser.add_argument('source', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--mountpoint', default='/vol')
    parser.add_argument('--large', action='store_true', help='Provision an 8 MiB log for up to 4096 records')
    args = parser.parse_args()
    try:
        transform(args.action, args.source, args.output, mountpoint=args.mountpoint, large=args.large)
    except (OSError, ValueError, struct.error) as error:
        parser.error(str(error))


if __name__ == '__main__':
    main()
