#!/usr/bin/env python3
"""Stage pinned npm packages for a large-tree QEMU test without running install scripts."""
import argparse
import base64
import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tarfile
import tempfile
from urllib.request import urlopen

from node_linux_apps import App, guest

PACKAGES = {
    ('chokidar', '4.0.3'): 'Qgzu8kfBvo+cA4962jnP1KkS6Dop5NS6g7R5LFYJr4b8Ub94PPQXUksCw9PvXoeXPRRddRNC5C1JQUR2SMGtnA==',
    ('readdirp', '4.1.2'): 'GDhwkLfywWL2s6vEjyhri+eXmfH6j1L7JE27WhqLeYzoh/A3DBaYGEj2H/HFZCn/kMfim73FXxEJTw06WtxQwg==',
}


def stage_packages(cache, app):
    cache.mkdir(exist_ok=True)
    for (name, version), digest in PACKAGES.items():
        archive = cache / f'{name}-{version}.tgz'
        if not archive.exists():
            with urlopen(f'https://registry.npmjs.org/{name}/-/{archive.name}', timeout=60) as response:
                data = response.read()
        else:
            data = archive.read_bytes()
        if hashlib.sha512(data).digest() != base64.b64decode(digest):
            raise RuntimeError(f'Unexpected package digest for {archive}')
        if not archive.exists():
            archive.write_bytes(data)
        with tarfile.open(archive, 'r:gz') as package:
            for member in package:
                path = Path(member.name)
                if not member.isfile() or path.parts[0] != 'package' or '..' in path.parts:
                    raise RuntimeError(f'Unexpected archive entry {member.name}')
                target = app / 'node_modules' / name / path.relative_to('package')
                target.parent.mkdir(parents=True, exist_ok=True)
                target.write_bytes(package.extractfile(member).read())


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('iso', 'build', 'apps'):
        parser.add_argument('--' + name, type=Path, required=True)
    parser.add_argument('--qemu', default=os.environ.get('QEMU', 'qemu-system-x86_64'))
    parser.add_argument('--kvm', action='store_true')
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(dir=args.build) as tmp:
        app = Path(tmp) / 'inventory.app'
        stage_packages(args.build / 'watch-packages', app)
        shutil.copy(args.apps / 'inventory.js', app)
        shutil.copy(args.build / 'inotify.node', app)
        for group in range(32):
            for leaf in range(16):
                directory = app / 'stores' / f'area{group}' / f'shop{leaf}'
                directory.mkdir(parents=True)
                (directory / 'qty.txt').write_bytes(b'1\n')
        disk = Path(tmp) / 'inventory.exfat'
        subprocess.run([sys.executable, 'tools/mk_exfat_image.py', disk,
                        f'node={args.build}/node.stripped', f'inotify={args.build}/inotify',
                        f'--bundle={app}'], check=True)
        with guest(args, disk, memory='1024M', virtio_disk=True) as (serial, _):
            App(serial, '', program='inotify').finish(0, 'inotify blocking cross-process wake passed',
                'inotify 512 directory watches, 1024 records and overflow recovery passed')
            App(serial, '/fat/apps/inventory.app/inventory.js').finish(
                0, 'inventory verified 512 stores 520 units', timeout=360)


if __name__ == '__main__':
    main()
