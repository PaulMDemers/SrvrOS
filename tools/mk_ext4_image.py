#!/usr/bin/env python3
"""Package the same fresh system payload as live media, with native ext4 metadata."""
from pathlib import Path
import struct
import subprocess
import sys
import tempfile

from generated_exfat import GeneratedExfat


def populate(fs, directory, parent):
    for name, entry in fs.entries(directory):
        if name in ('', '.', '..') or '/' in name:
            raise ValueError('invalid generated system path')
        path = parent / name
        first, size = struct.unpack_from('<IQ', entry, 52)
        data = fs.chain(first, size, bool(entry[33] & 2))
        if len(data) != size:
            raise ValueError(f'incomplete generated file {name}')
        if entry[4] & 16:
            path.mkdir()
            path.chmod(0o1777 if name == 'tmp' else 0o755)
            populate(fs, data, path)
        else:
            with path.open('xb') as stream:
                stream.write(data)
            path.chmod(0o755 if parent.name == 'bin' or data.startswith((b'\x7fELF', b'#!')) else 0o644)


def build(destination, arguments):
    if destination.is_symlink() or (destination.exists() and not destination.is_file()):
        raise ValueError('expected a regular image output')
    with tempfile.TemporaryDirectory(dir=destination.parent) as tmp:
        # Always generate a private seed. Never import a previously booted disk.
        seed = Path(tmp) / 'seed.exfat'
        subprocess.run([sys.executable, Path(__file__).with_name('mk_exfat_image.py'),
                        seed, *arguments], check=True)
        fs = GeneratedExfat(seed.read_bytes())
        root = Path(tmp) / 'root'
        root.mkdir()
        root.chmod(0o755)
        populate(fs, fs.chain(fs.root), root)
        # Leave space for the journal, inode tables, reserved blocks and
        # user files. The two static toolkit editors add about 30 MiB.
        payload = sum(p.stat().st_size for p in root.rglob('*') if p.is_file())
        size = '160M' if payload > 96 * 1024 * 1024 else '128M'
        output = Path(tmp) / 'system.ext4'
        # mke2fs copies host uids. Supply root ownership without privileges,
        # loop devices, host mounts, or modifications to the source files.
        subprocess.run(['fakeroot', 'sh', '-ec',
                        'chown -R 0:0 "$1" && exec mke2fs -q -t ext4 -b 4096 -I 256 '
                        '-O has_journal,extent,metadata_csum -E lazy_itable_init=0,lazy_journal_init=0 '
                        '-L srvros-system -d "$1" -F "$2" "$3"',
                        'mk_ext4_image', root, output, size], check=True)
        subprocess.run(['e2fsck', '-fn', output], check=True)
        output.replace(destination)


if __name__ == '__main__':
    build(Path(sys.argv[1]), sys.argv[2:])
