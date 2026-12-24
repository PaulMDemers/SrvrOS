#!/usr/bin/env python3
"""Build and exercise two registry-generated Vite projects in SrvrOS."""
import argparse
import base64
from contextlib import nullcontext
import hashlib
from http.client import HTTPConnection
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import tempfile
import time

from node_frontend_browser import browser
from node_linux_apps import App, LOCAL, forward_port, guest
from node_npm_exec import check_cache, read, unmount
from node_runtime_smoke import read_for
from node_scaffold import PACKAGES, scaffold
from node_workspaces import monitor


def install(serial, *, native=False):
    scaffold(serial)
    flags = ' --native' if native else ''
    App(serial, f'-c "cd /vol && node config/prepare.mjs{flags}"', program='sh').finish(
        0, 'generated workspaces ready')
    app = App(serial, '-C /vol ci --no-audit --no-fund --no-progress --ignore-scripts '
              '--omit=optional --loglevel=http', program='npm')
    app.finish(0, timeout=3600)
    if b'added ' not in app.data:
        raise RuntimeError('npm ci did not report an installation')


def get(port, path, *markers, timeout=180):
    client = HTTPConnection(LOCAL, port, timeout=timeout)
    try:
        client.request('GET', path, headers={'Connection': 'close'})
        response = client.getresponse()
        data = response.read()
        print('HTTP', response.status, path, len(data), 'bytes', flush=True)
        if response.status != 200 or not all(marker in data for marker in markers):
            raise RuntimeError(f'expected {markers!r} for {path}: {data[:600]!r}')
        return data
    finally:
        client.close()


def exercise(serial, qmp, name, version, guest_port, chromium=None):
    # Only QEMU's loopback host forward can reach this guest on the user network.
    # Retain M28's small-heap regression case for the Node API launcher.
    flags = '--max-old-space-size=56 --max-semi-space-size=1'
    cmd = f'-c "export VITE_HOST=0.0.0.0 && node {flags} /vol/{name}/serve.mjs"'
    app = App(serial, cmd, program='sh')
    port = forward_port(app, qmp, b'dev ready', expected_port=guest_port)
    try:
        get(port, '/', b'/@vite/client', b'/src/main.js')
        get(port, '/@vite/client', b'HMRContext')
        if name == 'vue-app':
            main = get(port, '/src/main.js', b'createApp', b'/src/App.vue')
            runtime = re.search(rb'["\'](/[^"\']*vue\.esm-browser\.js)["\']', main)
            if not runtime:
                raise RuntimeError(f'Vue browser import missing: {main[:400]!r}')
            get(port, runtime[1].decode(), b'createApp')
            source = '/src/App.vue'
            get(port, source, b'You did it!', b'HelloWorld.vue', b'__vite__createHotContext')
            get(port, '/src/components/HelloWorld.vue', b'__vite__createHotContext')
        else:
            source = '/src/main.js'
            get(port, source, b'Hello Vite!', b'/src/counter.js')
            get(port, '/src/counter.js', b'function setupCounter')
            get(port, '/src/style.css', b'updateStyle')
        with browser(chromium, port, name == 'vue-app') if chromium else nullcontext():
            # ext2 mtimes have one-second granularity. Let the file watcher
            # distinguish this save from startup and the first read.
            time.sleep(1.1)
            serial.sendall(b'edit\n')
            app.wait(b'source change observed')
            get(port, source, b'Edited on SrvrOS')
        serial.sendall(b'stop\n')
        app.finish(0, f'Vite {version} {name}', f'dev closed {name}')
    except Exception:
        print(read_for(serial, 2).decode(errors='replace'), flush=True)
        raise
    finally:
        qmp.call('human-monitor-command', {
            'command-line': f'hostfwd_remove lan tcp:{LOCAL}:{port}'})


def verify(volume, app):
    subprocess.run(['e2fsck', '-fn', volume], check=True)
    check_cache(volume, PACKAGES)
    lock = json.loads((app / 'package-lock.json').read_bytes())['packages']
    checked = 0
    for directory, entry in lock.items():
        if entry.get('optional') or 'integrity' not in entry:
            continue
        algorithm, digest = entry['integrity'].split('-', 1)
        key = base64.b64decode(digest).hex()
        content = f'/cache/_cacache/content-v2/{algorithm}/{key[:2]}/{key[2:4]}/{key[4:]}'
        if hashlib.new(algorithm, read(volume, content)).hexdigest() != key:
            raise RuntimeError(f'incorrect cached tarball for {directory}')
        pkg = json.loads(read(volume, f'/{directory}/package.json'))
        name = entry.get('name', directory.rsplit('node_modules/', 1)[-1])
        if pkg['version'] != entry['version'] or pkg['name'] != name:
            raise RuntimeError(f'incorrect installed package for {directory}')
        checked += 1
    print('Linux verified', checked, 'dependency archives and manifests')


def verify_restored(volume):
    for path, original in [('/web/src/main.js', b'Hello Vite!'), ('/vue-app/src/App.vue', b'You did it!')]:
        if original not in read(volume, path):
            raise RuntimeError(f'{path} was not restored')


def servers(serial, qmp, chromium):
    exercise(serial, qmp, 'web', '6.3.5', 5173, chromium)
    exercise(serial, qmp, 'vue-app', '5.4.21', 5174, chromium)


def test(args, *, exercise_projects=servers, setup=None):
    image = args.build / ('vite.exfat' if setup else 'cli.exfat')
    with tempfile.TemporaryDirectory(dir=args.build) as tmp:
        root = Path(tmp)
        disk = Path(shutil.copyfile(image, root / 'apps.exfat'))
        volume = root / 'work.ext2'
        options = dict(memory='1792M' if setup else '1536M', virtio_disk=True)
        if args.from_workspace:
            shutil.copyfile(args.from_workspace, volume)
        else:
            if args.workspace:
                volume = args.workspace
                if volume.exists():
                    raise FileExistsError(volume)
            (root / 'seed').mkdir()
            shutil.copytree(args.app, root / 'seed/config')
            subprocess.run(['mke2fs', '-q', '-F', '-t', 'ext2', '-b', '1024', '-g', '4096',
                            '-d', root / 'seed', volume, '256M'], check=True)
            with guest(args, disk, workspace=volume, **options) as (serial, _):
                monitor(serial, 'mount -w ext2 virtio1 /vol', b'type=ext2 mode=rw')
                App(serial, '/vol/config/intl.cjs').finish(
                    0, 'Intl locales, collation, segmentation and DST verified',
                    'WebAssembly execution verified')
                install(serial, native=bool(setup))
                if setup:
                    setup(serial)
                unmount(serial)
        verify(volume, args.app)
        # Fresh processes, kernel and applications disk, persisted project files.
        if not args.from_workspace:
            shutil.copyfile(image, disk)
        with guest(args, disk, workspace=volume, **options) as (serial, qmp):
            monitor(serial, 'mount -w ext2 virtio1 /vol', b'type=ext2 mode=rw')
            exercise_projects(serial, qmp, args.chromium)
            unmount(serial)
        subprocess.run(['e2fsck', '-fn', volume], check=True)
        verify_restored(volume)
        print('Both Vite development servers passed')


def arguments(description, *, allow_registry=False):
    parser = argparse.ArgumentParser(description=description)
    for name in ('iso', 'build', 'app'):
        parser.add_argument('--' + name, type=Path, required=True)
    if allow_registry:
        inputs = parser.add_mutually_exclusive_group()
        inputs.add_argument('--registry', action='store_true', help='install the locked project from public npm')
        inputs.add_argument('--fresh', action='store_true', help='resolve the templates without a lockfile')
        inputs.add_argument('--vite8', action='store_true', help='fresh Vite 8 templates with native Rolldown')
        inputs.add_argument('--editor', action='store_true', help='type acquisition, plugins and Oxlint LSP')
        inputs.add_argument('--incremental', action='store_true', help='watch, editor, typed lint and live Vite updates')
        inputs.add_argument('--typescript7', action='store_true', help='fresh Vite 8 with native tsc and Oxlint')
    disks = parser.add_mutually_exclusive_group()
    disks.add_argument('--workspace', type=Path, help='retain the new ext2 disk at this unused path')
    disks.add_argument('--from-workspace', type=Path, help='retest servers on a copy of a retained test disk')
    parser.add_argument('--chromium', type=Path, help='check rendering with this binary and chromedriver')
    parser.add_argument('--qemu', default=os.environ.get('QEMU', 'qemu-system-x86_64'))
    parser.add_argument('--kvm', action='store_true')
    args = parser.parse_args()
    if allow_registry and (args.incremental or args.editor):
        args.typescript7 = True
    if allow_registry and args.typescript7:
        args.vite8 = True
    if allow_registry and args.vite8:
        args.fresh = True
    return args


if __name__ == '__main__':
    test(arguments(__doc__))
