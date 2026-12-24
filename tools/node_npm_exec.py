#!/usr/bin/env python3
"""Build the npm CLI disk pair and run a registry install and a disconnected boot."""
import argparse
import base64
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

from node_linux_apps import App, guest, npm_programs, stage_npm
from node_workspaces import monitor


# Registry dist.integrity for these exact versions, independent of the guest.
PACKAGES = {
    'semver': ('7.7.4', 'vFKC2IEtQnVhpT78h1Yp8wzwrf8CM+MzKMHGJZfBtzhZNycRFnXsHk6E5TxIkkMsgNS7mdX3AGB7x2QM2di4lA=='),
    'json5': ('2.2.3', 'XmOWe7eyHYH14cLdVPoyg+GOH3rYX++KpzrylJwSW98t3Nk+U8XOl8FWKOgwtzdb8lXGf6zYwDUzeHMWfxasyg=='),
}


def image(args):
    with tempfile.TemporaryDirectory(dir=args.build) as tmp:
        root = Path(tmp)
        npm = stage_npm(args.npm, root, args.native_build)
        # npm bin links need a POSIX filesystem. Keep the settings specific
        # to this disk pair, below user, environment and CLI overrides.
        with (npm / 'npmrc').open('a') as config:
            config.write('prefix=/vol/global\ncache=/vol/cache\n')
        extras = []
        disk = 'frontend-registry.exfat' if args.native_build else 'cli.exfat'
        if args.silver:
            disk = 'silver.exfat'
            extras = [f'{name}={args.native_build}/userspace/{name}.elf' for name in ('deskd', 'deskclient', 'desktools', 'deskterm', 'deskfs', 'deskhelp', 'deskview', 'imageworker')]
            extras.append(f'--bundle={args.build}/Code.app')
        if args.esbuild:
            disk = 'vite.exfat'
            notices = root / 'esbuild.app'
            notices.mkdir()
            for license in args.esbuild.glob('LICENSE-*'):
                shutil.copyfile(license, notices / license.name)
            extras = [f'esbuild-{v}={args.esbuild}/esbuild-{v}' for v in ('0.25.12', '0.21.5')]
            extras.append(f'--bundle={notices}')
        subprocess.run([sys.executable, 'tools/mk_exfat_image.py', args.build / disk,
                        '--node-cxx' if args.native_build else '--node-npm',
                        *npm_programs(args), *extras, f'--bundle={npm}'], check=True)
        if args.esbuild or args.native_build:
            return
        seed = root / 'cli-seed.ext2'
        subprocess.run(['mke2fs', '-q', '-F', '-t', 'ext2', '-b', '1024', '-g', '4096',
                        '-d', args.app, seed, '64M'], check=True)
        seed.replace(args.build / seed.name)


def fetch(serial, program, command, package):
    app = App(serial, command, program=program)
    app.finish(0, timeout=1200)
    check_download(app, package, PACKAGES)


def check_download(app, package, packages):
    version, _ = packages[package]
    url = f'https://registry.npmjs.org/{package}/-/{package}-{version}.tgz'
    if ('GET 200 ' + url).encode() not in app.data:
        raise RuntimeError(f'no successful download of {url}')


def read(volume, path):
    # debugfs prints its banner on every invocation and can return status
    # zero for a missing file. Keep diagnostics if the lookup failed.
    result = subprocess.run(['debugfs', '-R', 'cat ' + path, volume], capture_output=True, check=True)
    errors = [line for line in result.stderr.splitlines() if not line.startswith(b'debugfs ')]
    if errors:
        raise RuntimeError(f'cannot read {path}: {errors!r}')
    return result.stdout


def check_cache(volume, packages=PACKAGES):
    for name, (_, digest) in packages.items():
        expected = base64.b64decode(digest)
        key = expected.hex()
        path = f'/cache/_cacache/content-v2/sha512/{key[:2]}/{key[2:4]}/{key[4:]}'
        if hashlib.sha512(read(volume, path)).digest() != expected:
            raise RuntimeError(f'wrong or missing {name} tarball in npm cache')
        print('Linux verified archive', name, flush=True)


def unmount(serial):
    monitor(serial, 'sync', b'sync: complete')
    monitor(serial, 'unmount /vol')


def test(args):
    with tempfile.TemporaryDirectory(dir=args.build) as tmp:
        root = Path(tmp)
        disk = Path(shutil.copyfile(args.build / 'cli.exfat', root / 'apps.exfat'))
        volume = Path(shutil.copyfile(args.build / 'cli-seed.ext2', root / 'work.ext2'))
        options = dict(memory='1536M', virtio_disk=True, workspace=volume)
        with guest(args, disk, **options) as (serial, _):
            monitor(serial, 'mount -w ext2 virtio1 /vol', b'type=ext2 mode=rw')
            fetch(serial, 'npm', 'install -g semver@7.7.4 --no-audit --no-fund --no-progress --loglevel=http',
                  'semver')
            fetch(serial, 'npx', '--yes --no-audit --loglevel=http json5@2.2.3 -o /vol/release/input.json '
                  '"/vol/release/release plan.json5"', 'json5')
            unmount(serial)
        check_cache(volume)
        # The project, global prefix and npx cache must work across boots,
        # even when the guest has no NIC and the apps disk starts clean.
        shutil.copyfile(args.build / 'cli.exfat', disk)
        with guest(args, disk, network=False, **options) as (serial, _):
            monitor(serial, 'mount -w ext2 virtio1 /vol', b'type=ext2 mode=rw')
            App(serial, '/vol/verify.js').finish(0, 'global and cached bin links verified')
            App(serial, '-c "source /vol/profile && node plan.js"', program='sh').finish(
                0, 'offline npx parsed west branch', 'release selected 2.5.1 next patch 2.5.2', timeout=900)
            removal = App(serial, 'uninstall -g semver --offline --no-progress --no-audit --no-fund',
                          program='npm')
            removal.finish(0, timeout=480)
            if b'Failed to remove some directories' in removal.data:
                raise RuntimeError('npm left a retired package on disk')
            App(serial, '/vol/verify.js removed').finish(0, 'global uninstall preserved npx cache')
            unmount(serial)
        subprocess.run(['e2fsck', '-fn', volume], check=True)
        result = json.loads(read(volume, '/release/selection.json'))
        if result != {'channel': 'west branch', 'selected': '2.5.1', 'next': '2.5.2'}:
            raise RuntimeError(f'unexpected release selection: {result}')
        print('Linux verified persisted release selection')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(required=True)
    build = commands.add_parser('image')
    for name in ('build', 'npm', 'app', 'sh', 'env'):
        build.add_argument('--' + name, type=Path, required=True)
    services = build.add_mutually_exclusive_group()
    services.add_argument('--esbuild', type=Path)
    services.add_argument('--native-build', type=Path)
    build.add_argument('--silver', action='store_true')
    build.set_defaults(run=image)
    check = commands.add_parser('test')
    check.add_argument('--build', type=Path, required=True)
    check.add_argument('--iso', type=Path, required=True)
    check.add_argument('--qemu', default=os.environ.get('QEMU', 'qemu-system-x86_64'))
    check.add_argument('--kvm', action='store_true')
    check.set_defaults(run=test)
    args = parser.parse_args()
    args.run(args)


if __name__ == '__main__':
    main()
