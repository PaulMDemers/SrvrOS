#!/usr/bin/env python3
"""Install and exercise two real create-vite TypeScript workspaces on SrvrOS."""
import json
from pathlib import Path
import shutil
import subprocess
import tempfile

from node_frontend import arguments, get
from node_linux_apps import App, guest
from node_npm_exec import check_cache, check_download, read, unmount
from node_platform import cache_path, fetch, integrity, platform_packages, registry
from node_scaffold import CSI, PACKAGES
from node_vite import npm, serve
from node_workspaces import monitor


def seed(args, tmp, volume):
    if volume.exists():
        raise FileExistsError(volume)
    root = tmp / 'seed'
    config = root / 'config'
    shutil.copytree(args.app, config)
    lock = json.loads((config / 'package-lock.json').read_bytes())
    store = args.build / 'react-cache'
    fetch(lock, store, root)
    platform_packages(json.loads((config / 'package.json').read_bytes()), lock, root, args.build.parent)
    for name in ('package.json', 'package-lock.json'):
        (root / name).replace(config / name)
    subprocess.run(['mke2fs', '-q', '-F', '-t', 'ext2', '-b', '4096', '-g', '4096',
                    '-d', root, volume, '384M'], check=True)


def shell(serial, cmd):
    return App(serial, f'-c "cd /vol && {cmd}"', program='sh')


def install(serial):
    for name, template in [('typed', 'vanilla-ts'), ('react-app', 'react-ts')]:
        app = shell(serial, 'npx --yes --no-audit --loglevel=http create-vite@6.5.0 '
                    f'{name} --template {template}')
        app.finish(0, timeout=900)
        if name == 'typed':
            check_download(app, 'create-vite', PACKAGES)
    shell(serial, 'node config/prepare.mjs').finish(0, 'TypeScript templates verified')
    monitor(serial, 'sync', b'sync: complete')
    app = shell(serial, 'npm ci --offline --no-progress --no-audit --no-fund --foreground-scripts')
    app.finish(0, timeout=3600)
    if b'TAR_ENTRY_ERROR' in app.data:
        raise RuntimeError('npm reported archive extraction errors')
    if b'added ' not in app.data or b'esbuild@0.25.12 postinstall' not in CSI.sub(b'', app.data):
        raise RuntimeError('missing install or native service validation')


def test(args):
    with tempfile.TemporaryDirectory(dir=args.build) as tmp:
        tmp = Path(tmp)
        disk = tmp / 'apps.exfat'
        volume = args.workspace or tmp / 'projects.ext2'
        opts = dict(memory='2048M', virtio_disk=True, workspace=volume)
        if args.from_workspace:
            shutil.copyfile(args.from_workspace, volume)
        else:
            seed(args, tmp, volume)
            shutil.copyfile(args.build / 'cli.exfat', disk)
            with guest(args, disk, **opts) as (serial, _):
                monitor(serial, 'mount -w ext2 virtio1 /vol', b'type=ext2 mode=rw')
                install(serial)
                unmount(serial)
        subprocess.run(['e2fsck', '-fn', volume], check=True)
        check_cache(volume, {'create-vite': PACKAGES['create-vite']})
        shutil.copyfile(args.build / 'cli.exfat', disk)
        with guest(args, disk, **opts) as (serial, qmp):
            monitor(serial, 'mount -w ext2 virtio1 /vol', b'type=ext2 mode=rw')
            projects(serial, qmp, args.chromium)
            unmount(serial)
        subprocess.run(['e2fsck', '-fn', volume], check=True)
        verify(volume, args)
        print('React and TypeScript passed with native Rollup')


TITLES = {'typed': 'Vite + TypeScript', 'react-app': 'Vite + React'}


def development(port, name):
    react = name == 'react-app'
    entry = '/src/main.tsx' if react else '/src/main.ts'
    get(port, '/', b'/@vite/client', entry.encode())
    get(port, '/@vite/client', b'HMRContext')
    if react:
        get(port, entry, b'createRoot', b'/src/App.tsx', b'.vite/deps/react')
        get(port, '/src/App.tsx', b'Vite + React', b'useState', b'/@react-refresh')
        get(port, '/@react-refresh', b'performReactRefresh')
    else:
        source = get(port, entry, b'Vite + TypeScript', b'/src/counter.ts')
        counter = get(port, '/src/counter.ts', b'setupCounter')
        if b'querySelector<HTML' in source or b': HTMLButtonElement' in counter:
            raise RuntimeError('untransformed TypeScript delivered to the browser')


def projects(serial, qmp, chromium):
    App(serial, '/vol/config/check.cjs').finish(
        0, 'npm platform selection and esbuild verified', 'native Rollup parsing verified', timeout=480)
    for name, title in TITLES.items():
        serve(serial, qmp, name, 'dev', chromium, title=title, check_dev=development)
        build = npm(serial, name, 'build')
        build.finish(0, timeout=1200)
        output = CSI.sub(b'', build.data)
        command = b'tsc -b && vite build' if name == 'react-app' else b'tsc && vite build'
        if not all(marker in output for marker in (command, b'vite v6.3.5', b'dist/index.html')):
            raise RuntimeError(f'incomplete {name} build')
        monitor(serial, 'sync', b'sync: complete')
        serve(serial, qmp, name, 'preview', chromium, title=title)


def verify(volume, args):
    lock = json.loads((args.app / 'package-lock.json').read_bytes())
    packages = registry(lock)
    for key, entry in packages.items():
        if integrity(read(volume, '/' + str(cache_path(entry)))) != entry['integrity']:
            raise RuntimeError(f'incorrect cached tarball for {key}')
        manifest = json.loads(read(volume, '/' + key + '/package.json'))
        if manifest['version'] != entry['version']:
            raise RuntimeError(f'wrong installed version at {key}')
    print('Verified', len(packages), 'registry archives and installed versions')
    for key, path in [('rollup/rollup.srvros-x64.node', '@rollup/rollup-srvros-x64/rollup.srvros-x64.node'),
                      ('esbuild/esbuild-0.25.12', '@esbuild/srvros-x64/bin/esbuild')]:
        if read(volume, '/node_modules/' + path) != (args.build.parent / key).read_bytes():
            raise RuntimeError(f'wrong platform binary at {path}')
    for name in TITLES:
        if b'/assets/' not in read(volume, '/' + name + '/dist/index.html'):
            raise RuntimeError('missing persisted production output')


if __name__ == '__main__':
    test(arguments(__doc__))
