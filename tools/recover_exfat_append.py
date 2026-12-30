#!/usr/bin/env python3
"""Recover one interrupted SrvrOS append into a new, checked exFAT image.

Run on a regular, unmounted volume image before generic repair. Only the
DataLength field may be stale. Never reconstruct a cluster pointer, modify
the original, or publish a candidate with other filesystem damage.
"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import shutil
import stat
import struct
import subprocess
import tempfile

from inspect_hardware_test import Reader, checksum

ROOT = Path(__file__).resolve().parents[1]
DRIVER = ROOT / 'build/tests/exfat-driver'


def locate(stream, path):
    if not path.startswith('/') or len(path) >= 1024:
        raise ValueError('Expected an absolute path within the volume')
    parts = path[1:].split('/')
    if any(part in ('', '.', '..') or not part.isascii() or not part.isprintable()
           or len(part) > 255 for part in parts) or parts[0].lower() == '.srvros':
        raise ValueError('Expected a canonical ASCII file path outside .srvros')
    stream.seek(0)
    boot = stream.read(512)
    if len(boot) != 512 or boot[110] != 1 or struct.unpack_from('<H', boot, 106)[0] != 2:
        raise ValueError('Expected one FAT and only the volume dirty flag')
    serial = struct.unpack_from('<I', boot, 100)[0]
    reader = Reader(stream, f'{serial:08x}')
    if reader.size != os.fstat(stream.fileno()).st_size:
        raise ValueError('Expected an exact-size volume image')
    directory = (reader.root,)
    for index, part in enumerate(parts):
        matches = [(name, offset, entry) for name, offset, entry in reader.directory(*directory)
                   if name.lower() == part.lower()]
        if len(matches) != 1 or matches[0][0] != part:
            raise ValueError('Missing, ambiguous or differently cased path component')
        _, offset, entry = matches[0]
        if (entry[35] != len(part) or entry[33] not in (1, 3)
                or len(entry) != 64 + 32 * ((len(part) + 14) // 15)
                or any(entry[i] != 0xc1 for i in range(64, len(entry), 32))
                or checksum(part.upper().encode('utf-16le')) != struct.unpack_from('<H', entry, 36)[0]):
            raise ValueError('Unsupported or damaged name or stream')
        first, size, contiguous = reader.stream_info(entry)
        stored = struct.unpack_from('<H', entry, 2)[0]
        valid = struct.unpack_from('<Q', entry, 40)[0]
        is_dir = bool(entry[4] & 0x10)
        if not 2 <= first < reader.count + 2 or not 0 < size <= reader.count * reader.cluster:
            raise ValueError('Invalid stream location or length')
        if index + 1 < len(parts):
            if not is_dir or checksum(entry, (2, 3)) != stored or valid != size:
                raise ValueError('Invalid parent directory')
            directory = (first, size, contiguous)
    if is_dir or checksum(entry, (2, 3)) == stored or not size < valid <= reader.count * reader.cluster:
        raise ValueError('Not an interrupted append with a stale DataLength')
    candidate = bytearray(entry)
    struct.pack_into('<Q', candidate, 56, valid)
    if checksum(candidate, (2, 3)) != stored:
        raise ValueError('The original entry checksum does not confirm the new length')
    return reader, offset + 56, size, valid, first, contiguous


def check(command, required):
    result = subprocess.run(command, capture_output=True, text=True, env=dict(os.environ, LC_ALL='C'))
    output = result.stdout + result.stderr
    if result.returncode or required not in output or 'ERROR' in output or 'corrupted' in output:
        raise ValueError(f'Validation failed for {command[0]}: {output[-512:]}')


def verify_changes(source, candidate, at, length):
    """Permit exactly the declared length and clean flag on the copy."""
    source.seek(0)
    candidate.seek(0)
    position = 0
    while original := source.read(1024 * 1024):
        expected = bytearray(original)
        if position == 0:
            expected[106] = 0
        if position <= at < position + len(expected):
            struct.pack_into('<Q', expected, at - position, length)
        if candidate.read(len(expected)) != expected:
            raise ValueError('Unexpected changes outside the repaired fields')
        position += len(expected)
    if candidate.read(1):
        raise ValueError('Unexpected output length')


def recover(source, output, path, driver=DRIVER, mountpoint='/vol', expected_sha256=None):
    source = Path(source)
    output = Path(output).absolute()
    fsck = shutil.which('fsck.exfat') or '/usr/sbin/fsck.exfat'
    if not stat.S_ISREG(source.lstat().st_mode):
        raise ValueError('Input must be a regular image, never a device or symlink')
    if os.path.lexists(output):
        raise ValueError('Output already exists')
    with os.fdopen(os.open(source, os.O_RDONLY | os.O_NOFOLLOW | os.O_NONBLOCK), 'rb') as src, \
            tempfile.TemporaryDirectory(dir=output.parent) as directory:
        if not stat.S_ISREG(os.fstat(src.fileno()).st_mode):
            raise ValueError('Input changed type')
        work = Path(directory) / 'candidate.exfat'
        with work.open('x+b') as dst:
            os.fchmod(dst.fileno(), 0o600)
            shutil.copyfileobj(src, dst, 1024 * 1024)
            reader, at, old, new, first, contiguous = locate(dst, path)
            dst.seek(at)
            dst.write(struct.pack('<Q', new))
            dst.flush()
            # Do not allow a generic repair to discard a name, guess an
            # extent or rewrite the bitmap. Check the dirty candidate first.
            check([driver, work, 'allocation-check', '--mountpoint', mountpoint], 'allocation-check: PASS')
            check([fsck, '-n', work], ': clean.')
            digest = hashlib.sha256()
            for _, chunk in reader.chunks(first, new, contiguous, limit=reader.size):
                digest.update(chunk)
            if expected_sha256 is not None and digest.hexdigest() != expected_sha256.lower():
                raise ValueError('Recovered payload does not match the expected SHA-256')
            dst.seek(106)
            dst.write(b'\0')
            dst.flush()
            os.fsync(dst.fileno())
            verify_changes(src, dst, at, new)
            check([fsck, '-n', work], ': clean.')
            check([driver, work, 'writable-check', '--mountpoint', mountpoint], 'writable-check: PASS')
        # The candidate is complete. A concurrent creator must not be replaced.
        os.link(work, output)
        parent = os.open(output.parent, os.O_RDONLY | os.O_DIRECTORY)
        try:
            os.fsync(parent)
        finally:
            os.close(parent)
    return dict(path=path, previous_length=old, recovered_length=new,
                length_offset=at, sha256=digest.hexdigest(), output=str(output))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('source', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--path', required=True, help='Exact file path relative to volume root, e.g. /keep.txt')
    parser.add_argument('--mountpoint', default='/vol', help='Original guest mountpoint for metadata checks')
    parser.add_argument('--expected-sha256', help='Require an independently known digest of the recovered file')
    args = parser.parse_args()
    try:
        report = recover(args.source, args.output, args.path, mountpoint=args.mountpoint,
                         expected_sha256=args.expected_sha256)
    except (ValueError, OSError, struct.error) as error:
        parser.error(str(error))
    print(json.dumps(report, indent=2))


if __name__ == '__main__':
    main()
