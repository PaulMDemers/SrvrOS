#!/usr/bin/env python3
"""Install and exercise two real create-vite TypeScript workspaces on SrvrOS."""
from contextlib import contextmanager
import hashlib
import json
from pathlib import Path
import re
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


CLIENTS = ('typescript', 'react', 'react-dom', '@vitejs/plugin-react', 'vite', 'rollup', 'esbuild')


def seed(args, tmp, volume):
    if volume.exists():
        raise FileExistsError(volume)
    root = tmp / 'seed'
    config = root / 'config'
    if args.fresh:
        config.mkdir(parents=True)
        for script in ('prepare.mjs', 'check.cjs'):
            shutil.copyfile(args.app / script, config / script)
    else:
        shutil.copytree(args.app, config)
        if not args.registry:
            offline_inputs(config, root, args.build)
    subprocess.run(['mke2fs', '-q', '-F', '-t', 'ext2', '-b', '4096', '-g', '4096',
                    '-d', root, volume, '512M' if args.fresh else '384M'], check=True)


def offline_inputs(config, root, build):
    lock = json.loads((config / 'package-lock.json').read_bytes())
    store = build / 'react-cache'
    fetch(lock, store, root)
    platform_packages(json.loads((config / 'package.json').read_bytes()), lock, root, build.parent)
    for name in ('package.json', 'package-lock.json'):
        (root / name).replace(config / name)


def shell(serial, cmd):
    return App(serial, f'-c "cd /vol && {cmd}"', program='sh')


def scaffold(serial, fresh=False):
    for name, template in [('typed', 'vanilla-ts'), ('react-app', 'react-ts')]:
        app = shell(serial, 'npx --yes --no-audit --loglevel=http create-vite@6.5.0 '
                    f'{name} --template {template}')
        app.finish(0, timeout=900)
        if name == 'typed':
            check_download(app, 'create-vite', PACKAGES)
    markers = ['TypeScript templates verified']
    if fresh:
        markers.append('Fresh workspaces without lockfiles or overrides')
    shell(serial, 'node config/prepare.mjs').finish(0, *markers)
    monitor(serial, 'sync', b'sync: complete')


def downloads(data, lock):
    expected = {entry['resolved'] for entry in registry(lock).values()}
    # pacote logs speculative hits before attempting its cache read.
    pattern = r'GET 200 (https://registry\.npmjs\.org/\S+\.tgz) [^\n]*\(cache miss\)'
    fetched = set(re.findall(pattern, data.decode(errors='replace')))
    missing = expected - fetched
    if missing:
        raise RuntimeError(f'missing {len(missing)} public downloads: {sorted(missing)[:3]}')
    print('Guest fetched', len(expected), 'distinct public archives', flush=True)


def project_lock(volume, args):
    if not args.fresh:
        return json.loads((args.app / 'package-lock.json').read_bytes())
    manifest = json.loads(read(volume, '/package.json'))
    lock = json.loads(read(volume, '/package-lock.json'))
    if set(manifest) != {'name', 'private', 'workspaces'} or lock['lockfileVersion'] != 3:
        raise RuntimeError('unexpected workspace policy or generated lockfile')
    packages = lock['packages']
    for name in TITLES:
        pkg = json.loads(read(volume, f'/{name}/package.json'))
        if 'overrides' in pkg or not packages['node_modules/' + name]['link']:
            raise RuntimeError(f'expected a fresh workspace link for {name}')
        for field in ('dependencies', 'devDependencies'):
            if pkg.get(field, {}) != packages[name].get(field, {}):
                raise RuntimeError(f'generated lock changed the {field} of {name}')
    for path, entry in packages.items():
        if 'node_modules/' in path and not entry.get('link'):
            if not entry.get('resolved', '').startswith('https://registry.npmjs.org/') or not entry.get('integrity'):
                raise RuntimeError(f'expected a registry dependency at {path}')
    return lock


def check_metadata(volume, log, name, entry):
    # npm 11's make-fetch-happen request keys and cacache v5 index.
    # Read the separate cached metadata document, not just the tarball.
    url = 'https://registry.npmjs.org/' + name.replace('/', '%2f')
    if f'GET 200 {url} '.encode() not in log:
        raise RuntimeError(f'missing registry metadata fetch for {name}')
    key = 'make-fetch-happen:request-cache:' + url
    digest = hashlib.sha256(key.encode()).hexdigest()
    bucket = f'/deps/_cacache/index-v5/{digest[:2]}/{digest[2:4]}/{digest[4:]}'
    record = json.loads(read(volume, bucket).split(b'\t')[-1])
    doc = read(volume, str(cache_path(record, '/deps')))
    if record['key'] != key or integrity(doc) != record['integrity']:
        raise RuntimeError(f'invalid cached metadata for {name}')
    version = entry['version']
    dist = json.loads(doc)['versions'][version]['dist']
    if dist['tarball'] != entry['resolved'] or dist['integrity'] != entry['integrity']:
        raise RuntimeError(f'wrong locked artifact for {name}@{version}')
    print('Resolved', name, version, flush=True)


def check_resolution(volume, log, args):
    lock = project_lock(volume, args)
    if args.fresh:
        for name in CLIENTS:
            check_metadata(volume, log, name, lock['packages']['node_modules/' + name])
    downloads(log, lock)


def install(serial, args):
    if args.registry or args.fresh:
        # Keep the npx cache entirely separate from the application cache.
        app = App(serial, '-C /vol install --cache=/vol/deps --no-audit --no-fund '
                  '--no-progress --loglevel=http --foreground-scripts', program='npm')
    else:
        app = shell(serial, 'npm ci --offline --no-progress --no-audit --no-fund --foreground-scripts')
    app.finish(0, timeout=5400)
    if b'TAR_ENTRY_ERROR' in app.data:
        raise RuntimeError('npm reported archive extraction errors')
    if b'added ' not in app.data or b'esbuild@0.25.12 postinstall' not in CSI.sub(b'', app.data):
        raise RuntimeError('missing install or native service validation')
    return CSI.sub(b'', app.data)


@contextmanager
def mounted(args, tmp, image, volume):
    disk = Path(shutil.copyfile(image, tmp / 'apps.exfat'))
    with guest(args, disk, memory='2048M', virtio_disk=True, workspace=volume) as (serial, qmp):
        monitor(serial, 'mount -w ext2 virtio1 /vol', b'type=ext2 mode=rw')
        yield serial, qmp
        unmount(serial)
    subprocess.run(['e2fsck', '-fn', volume], check=True)


def standalone(args, tmp, image):
    """Exercise platform versions independently of the generated Vite workspace."""
    fixture = 'aliases' if args.fresh else 'registry'
    volume = tmp / (fixture + '.ext2')
    subprocess.run(['mke2fs', '-q', '-F', '-t', 'ext2', '-b', '4096', '-g', '4096',
                    '-d', args.app.parent / fixture, volume, '192M'], check=True)
    with mounted(args, tmp, image, volume) as (serial, _):
        spec = '' if args.fresh else ' esbuild@0.21.5'
        app = shell(serial, f'npm install{spec} --no-audit --no-fund --no-progress --loglevel=http')
        app.finish(0, timeout=1800)
        markers = (['Native range and explicit selection passed', 'Aliased Rollup and both esbuild services passed']
                   if args.fresh else ['Standalone esbuild and provider checks passed'])
        App(serial, '/vol/check.cjs').finish(0, *markers, timeout=300)
    verify_standalone(volume, args, CSI.sub(b'', app.data))


def verify_standalone(volume, args, log):
    lock = json.loads(read(volume, '/package-lock.json'))
    downloads(log, lock)
    expected = ({'bundler': 'rollup', 'classic': 'esbuild', 'modern': 'esbuild'}
                if args.fresh else {'esbuild': 'esbuild'})
    packages = registry(lock)
    for alias, client in expected.items():
        path = 'node_modules/' + alias
        if packages[path].get('name', alias) != client:
            raise RuntimeError(f'unexpected native client for {alias}')
    pins = json.loads((args.app.parent / 'providers.json').read_bytes())
    for path, entry in packages.items():
        name = entry.get('name', path.split('/')[-1])
        version = entry['version']
        digest = pins[name][version] if name in pins else entry['integrity']
        if entry['integrity'] != digest or integrity(read(volume, '/' + str(cache_path(entry)))) != digest:
            raise RuntimeError(f'wrong standalone archive at {path}')
        if name in pins:
            check_binary(volume, args, path + '/srvros', name, version)


def test(args):
    with tempfile.TemporaryDirectory(dir=args.build) as tmp:
        tmp = Path(tmp)
        image = args.build / ('frontend-registry.exfat' if args.registry or args.fresh else 'cli.exfat')
        volume = args.workspace or tmp / 'projects.ext2'
        if args.from_workspace:
            shutil.copyfile(args.from_workspace, volume)
            subprocess.run(['e2fsck', '-fn', volume], check=True)
        else:
            seed(args, tmp, volume)
            with mounted(args, tmp, image, volume) as (serial, _):
                scaffold(serial, args.fresh)
                if not (args.registry or args.fresh):
                    install(serial, args)
            if args.registry or args.fresh:
                # Keep the projects on ext2, then boot a fresh CLI disk.
                with mounted(args, tmp, image, volume) as (serial, _):
                    log = install(serial, args)
                check_resolution(volume, log, args)
        check_cache(volume, {'create-vite': PACKAGES['create-vite']})
        vite = project_lock(volume, args)['packages']['node_modules/vite']['version']
        with mounted(args, tmp, image, volume) as (serial, qmp):
            projects(serial, qmp, args.chromium, vite)
        verify(volume, args)
        if (args.registry or args.fresh) and not args.from_workspace:
            standalone(args, tmp, image)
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


def projects(serial, qmp, chromium, vite='6.3.5'):
    App(serial, '/vol/config/check.cjs').finish(
        0, 'npm platform selection and esbuild verified', 'native Rollup parsing verified', timeout=480)
    for name, title in TITLES.items():
        serve(serial, qmp, name, 'dev', chromium, title=title, check_dev=development)
        build = npm(serial, name, 'build')
        build.finish(0, timeout=1200)
        output = CSI.sub(b'', build.data)
        command = b'tsc -b && vite build' if name == 'react-app' else b'tsc && vite build'
        if not all(marker in output for marker in (command, f'vite v{vite}'.encode(), b'dist/index.html')):
            raise RuntimeError(f'incomplete {name} build')
        monitor(serial, 'sync', b'sync: complete')
        serve(serial, qmp, name, 'preview', chromium, title=title)


def check_binary(volume, args, directory, client, version):
    if client == 'rollup':
        main = binary = 'rollup.srvros-x64.node'
    else:
        main, binary = 'bin/esbuild', 'esbuild-' + version
    path = f'/{directory}/{main}'
    if read(volume, path) != (args.build.parent / client / binary).read_bytes():
        raise RuntimeError(f'wrong platform binary at {path}')


def verify(volume, args):
    lock = project_lock(volume, args)
    packages = registry(lock)
    cached = set()
    if args.registry:
        for name in ('package.json', 'package-lock.json'):
            if read(volume, '/' + name) != (args.app / name).read_bytes():
                raise RuntimeError(f'registry installation changed {name}')
    for key, entry in packages.items():
        path = cache_path(entry, 'deps' if args.registry or args.fresh else 'cache')
        if path not in cached:
            if integrity(read(volume, '/' + str(path))) != entry['integrity']:
                raise RuntimeError(f'incorrect cached tarball for {key}')
            cached.add(path)
        manifest = json.loads(read(volume, '/' + key + '/package.json'))
        if manifest['version'] != entry['version']:
            raise RuntimeError(f'wrong installed version at {key}')
    print('Verified', len(cached), 'archives and', len(packages), 'installed versions')
    for client, package in (('rollup', '@rollup/rollup-srvros-x64'), ('esbuild', '@esbuild/srvros-x64')):
        folder = client + '/srvros' if args.registry or args.fresh else package
        version = packages['node_modules/' + client]['version']
        check_binary(volume, args, 'node_modules/' + folder, client, version)
    for name in TITLES:
        if b'/assets/' not in read(volume, '/' + name + '/dist/index.html'):
            raise RuntimeError('missing persisted production output')


if __name__ == '__main__':
    test(arguments(__doc__, allow_registry=True))
