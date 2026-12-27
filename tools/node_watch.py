#!/usr/bin/env python3
"""Exercise native watches and check the cross-process stock report after shutdown."""
import argparse
import os
from pathlib import Path
import subprocess
import sys
import tempfile

from inspect_hardware_test import Reader
from node_linux_apps import App, guest


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('iso', 'node', 'apps', 'probe'):
        parser.add_argument('--' + name, type=Path, required=True)
    parser.add_argument('--qemu', default=os.environ.get('QEMU', 'qemu-system-x86_64'))
    parser.add_argument('--kvm', action='store_true')
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(dir=args.node.parent) as tmp:
        disk = Path(tmp) / 'watch.exfat'
        scripts = [f'{name}={args.apps / name}' for name in ('changes.js', 'inbox.js')]
        subprocess.run([sys.executable, 'tools/mk_exfat_image.py', disk,
                        f'node={args.node}', f'watch={args.probe}', *scripts], check=True)
        with guest(args, disk, memory='1024M', virtio_disk=True) as (serial, _):
            App(serial, '', program='watch').finish(0, 'watch metadata, overflow and recovery passed')
            App(serial, 'changes.js').finish(0, 'watch compatibility passed')
            App(serial, 'inbox.js').finish(0, 'published 3 orders',
                                           'indexed 3 orders from another process', timeout=240)
        with disk.open('rb') as stream:
            stream.seek(100)
            reader = Reader(stream, f"{int.from_bytes(stream.read(4), 'little'):08x}")
            root = {name: entry for name, _, entry in reader.directory(reader.root)}
            report = reader.stream_info(root['stock.csv'])
            data = b''.join(chunk for _, chunk in reader.chunks(*report))
            if data != b'coffee,5\ntea,12\n':
                raise RuntimeError(f'unexpected stock report {data!r}')
        print('node-watch: verified persisted stock totals')


if __name__ == '__main__':
    main()
