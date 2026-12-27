#!/usr/bin/env python3
"""Install and exercise two real create-vite TypeScript workspaces on SrvrOS."""
from contextlib import contextmanager
import hashlib
import io
import json
from pathlib import Path
import re
import shutil
import subprocess
import tarfile
import tempfile

from node_frontend import arguments, get
from node_linux_apps import App, guest
from node_npm_exec import check_cache, check_download, read, unmount
from node_platform import cache_path, fetch, integrity, platform_packages, registry
from node_scaffold import CSI, PACKAGES
from node_vite import npm, serve
from node_workspaces import monitor


CLIENTS = ('typescript', 'react', 'react-dom', '@vitejs/plugin-react', 'vite', 'rollup', 'esbuild')


VITE8_CLIENTS = CLIENTS[:-2] + ('rolldown', 'lightningcss')
VITE8_GENERATOR = {'create-vite': (
    '9.2.1', 'nE710dPFzm9CavJw4PtpOLQpNBiOzFV+tGbwcmBdg1A3TWgFkqypDmjt44oV0jvvQEdGsvFAvQ5pUnKrdcwciw==')}


TS7_GENERATOR = {'create-vite': (
    '9.4.2', 'b2EfLs9OBJLFbbsjtM/Es+Ed5843bVuYUyLAynf4lu3XJ/g16ILzl48Nt2D8W+ax3YZYAIxNJsvxf/+mFc3+TQ==')}


def generator(args):
    if args.typescript7:
        return TS7_GENERATOR
    return VITE8_GENERATOR if args.vite8 else {'create-vite': PACKAGES['create-vite']}


def seed(args, tmp, volume):
    if volume.exists():
        raise FileExistsError(volume)
    root = tmp / 'seed'
    config = root / 'config'
    if args.fresh:
        config.mkdir(parents=True)
        if args.typescript7:
            (config / 'reject.ts').write_text('export const n: number = "bad"\ndebugger\n')
        check = 'rolldown.mjs' if args.vite8 else 'check.cjs'
        scripts = ['prepare.mjs', check]
        if args.incremental or args.editor:
            scripts.extend(['rpc.mjs', 'editor.mjs'])
        if args.incremental:
            scripts.extend(['watch.mjs', 'live.mjs', 'type-aware.mjs'])
        if args.editor:
            scripts.extend(['ata.mjs', 'mapper.mjs', 'plugin.mjs', 'styled.mjs', 'oxserver.mjs'])
            (root / 'editor-host').mkdir()
            shutil.copyfile(args.app / 'editor-host.json', root / 'editor-host/package.json')
        for script in scripts:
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


def scaffold(serial, args):
    packages = generator(args)
    version = packages['create-vite'][0]
    # Noninteractive create-vite 9 defaults to no immediate install. Keep
    # the command below the guest monitor's 128-byte line limit.
    flags = ' --no-interactive' if args.vite8 else ''
    for name, template in [('typed', 'vanilla-ts'), ('react-app', 'react-ts')]:
        app = shell(serial, f'npx --yes --no-audit --loglevel=http create-vite@{version} '
                    f'{name} -t {template}{flags}')
        app.finish(0, timeout=900)
        if name == 'typed':
            check_download(app, 'create-vite', packages)
    markers = ['TypeScript templates verified']
    if args.fresh:
        markers.append('Fresh workspaces without lockfiles or overrides')
    shell(serial, 'node config/prepare.mjs' + (' --incremental' if args.incremental else '')).finish(0, *markers)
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
    keys = {'name', 'private', 'workspaces'}
    if args.incremental:
        keys.add('devDependencies')
        extra = {'oxlint-tsgolint': '7.1.2000'}
        if manifest.get('devDependencies') != extra or lock['packages'][''].get('devDependencies') != extra:
            raise RuntimeError('unexpected type-aware dependency')
    if set(manifest) != keys or lock['lockfileVersion'] != 3:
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
        clients = VITE8_CLIENTS if args.vite8 else CLIENTS
        if args.typescript7:
            clients += ('oxlint',)
        if args.incremental:
            clients += ('oxlint-tsgolint',)
        for name in clients:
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
    if b'added ' not in app.data or (
            not args.vite8 and b'esbuild@0.25.12 postinstall' not in CSI.sub(b'', app.data)):
        raise RuntimeError('missing install or native service validation')
    return CSI.sub(b'', app.data)


@contextmanager
def mounted(args, tmp, image, volume, *, memory='2048M'):
    disk = Path(shutil.copyfile(image, tmp / 'apps.exfat'))
    with guest(args, disk, memory=memory, virtio_disk=True, workspace=volume) as (serial, qmp):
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
                scaffold(serial, args)
                if not (args.registry or args.fresh):
                    install(serial, args)
            if args.registry or args.fresh:
                # Keep the projects on ext2, then boot a fresh CLI disk.
                with mounted(args, tmp, image, volume) as (serial, _):
                    log = install(serial, args)
                check_resolution(volume, log, args)
        check_cache(volume, generator(args))
        packages = project_lock(volume, args)['packages']
        vite = packages['node_modules/vite']['version']
        if args.vite8 and not vite.startswith('8.'):
            raise RuntimeError(f'expected Vite 8, got {vite}')
        with mounted(args, tmp, image, volume) as (serial, qmp):
            if args.editor:
                editors(serial, args)
            elif args.incremental:
                from node_incremental import workflows
                workflows(serial, qmp, args.chromium, vite, development)
            else:
                if args.typescript7:
                    native_tools(serial, packages)
                projects(serial, qmp, args.chromium, vite)
        verify(volume, args)
        if (args.registry or args.fresh) and not args.vite8 and not args.from_workspace:
            standalone(args, tmp, image)
        print('React and TypeScript passed with native', 'Rolldown' if args.vite8 else 'Rollup')


TITLES = {'typed': 'Vite + TypeScript', 'react-app': 'Vite + React'}


def editors(serial, args):
    if not args.from_workspace:
        app = App(serial, '-C /vol/editor-host install --no-progress --no-audit --no-fund '
                  '--ignore-scripts --loglevel=http', program='npm')
        app.finish(0, timeout=900)
        if b'TAR_ENTRY_ERROR' in app.data:
            raise RuntimeError('editor host archive extraction failed')
    for script, marker in [
        ('editor', 'TypeScript LSP hover, definition, completion and incremental diagnostics passed'),
        ('plugin', 'Mapped hover and diagnostics passed'),
        ('ata', 'Automatic type acquisition passed'),
        ('oxserver', 'Oxlint React diagnostics and quick fix passed'),
        ('styled', 'Styled plugin CSS completion passed'),
    ]:
        App(serial, f'/vol/config/{script}.mjs').finish(0, marker, timeout=600)


def development(port, name, *, vite8=False):
    react = name == 'react-app'
    entry = '/src/main.tsx' if react else '/src/main.ts'
    get(port, '/', b'/@vite/client', entry.encode())
    get(port, '/@vite/client', b'HMRContext')
    if react:
        get(port, entry, b'createRoot', b'/src/App.tsx', b'.vite/deps/react')
        get(port, '/src/App.tsx', b'Get started' if vite8 else b'Vite + React', b'useState', b'/@react-refresh')
        get(port, '/@react-refresh', b'performReactRefresh')
    else:
        source = get(port, entry, b'Get started' if vite8 else b'Vite + TypeScript', b'/src/counter.ts')
        counter = get(port, '/src/counter.ts', b'setupCounter')
        if b'querySelector<HTML' in source or b': HTMLButtonElement' in counter:
            raise RuntimeError('untransformed TypeScript delivered to the browser')


def verify_templates(volume):
    # Compare with the authenticated npx input, not another copy of
    # the templates in the source tree. create-vite renames dotfiles
    # and sets each project's package name and document title.
    entry = {'integrity': 'sha512-' + TS7_GENERATOR['create-vite'][1]}
    data = read(volume, '/' + str(cache_path(entry)))
    if integrity(data) != entry['integrity']:
        raise RuntimeError('invalid create-vite archive')
    with tarfile.open(fileobj=io.BytesIO(data), mode='r:gz') as archive:
        for name, template in [('typed', 'vanilla-ts'), ('react-app', 'react-ts')]:
            prefix = 'package/template-' + template + '/'
            count = 0
            for member in archive.getmembers():
                if not member.isfile() or not member.name.startswith(prefix):
                    continue
                path = member.name[len(prefix):]
                if path.startswith('_'):
                    path = '.' + path[1:]
                actual = read(volume, '/' + name + '/' + path)
                expected = archive.extractfile(member).read()
                if path == 'package.json':
                    expected = dict(json.loads(expected), name=name)
                    actual = json.loads(actual)
                elif path == 'index.html':
                    expected = re.sub(rb'<title>[^<]*</title>', f'<title>{name}</title>'.encode(), expected)
                if actual != expected:
                    raise RuntimeError(f'unexpected template change in {name}/{path}')
                count += 1
            if not count:
                raise RuntimeError(f'missing {template} in create-vite')
            print('Verified', count, 'template files for', name, flush=True)


def native_tools(serial, packages):
    for name, command in [('typescript', 'tsc'), ('oxlint', 'oxlint')]:
        version = packages['node_modules/' + name]['version']
        if name == 'typescript' and not version.startswith('7.'):
            raise RuntimeError(f'expected native TypeScript 7, got {version}')
        app = shell(serial, f'node_modules/.bin/{command} --version')
        app.finish(0)
        if version.encode() not in CSI.sub(b'', app.data):
            raise RuntimeError(f'{command} version does not match {name}@{version}')

    # Fail on purpose outside both projects. Check that the public CLI
    # wrappers propagate real diagnostics and nonzero process statuses.
    for command, diagnostic in [('tsc --pretty false --noEmitOnError', b'TS2322'),
                                ('oxlint -D no-debugger', b'no-debugger')]:
        app = shell(serial, f'node_modules/.bin/{command} config/reject.ts')
        app.finish(1, timeout=300)
        output = CSI.sub(b'', app.data)
        if diagnostic not in output or b'reject.ts' not in output:
            raise RuntimeError(f'missing {command} diagnostics')

    for name in TITLES:
        react = name == 'react-app'
        # Vanilla has no lint script. Run the workspace's CLI there.
        lint = 'npm run lint' if react else '../node_modules/.bin/oxlint'
        app = shell(serial, f'cd {name} && {lint}')
        app.finish(0, timeout=420)
        output = CSI.sub(b'', app.data)
        count = re.search(rb' on (\d+) files? with (\d+) rules', output)
        if (b'Found 0 warnings and 0 errors.' not in output or not count
                or int(count[1]) < (3 if react else 2) or not int(count[2])):
            raise RuntimeError(f'incomplete {name} lint')
        # Check both referenced React projects without priming incremental
        # state for the generated tsc -b build.
        configs = ['tsconfig.app.json', 'tsconfig.node.json'] if react else ['tsconfig.json']
        for config in configs:
            app = shell(serial, f'cd {name} && ../node_modules/.bin/tsc -p {config} --diagnostics')
            app.finish(0, timeout=420)
            if not re.search(rb'Files:\s+[1-9]\d+', CSI.sub(b'', app.data)):
                raise RuntimeError(f'missing {name}/{config} type check statistics')


def projects(serial, qmp, chromium, vite='6.3.5'):
    vite8 = vite.startswith('8.')
    if vite8:
        App(serial, '/vol/config/rolldown.mjs').finish(
            0, 'Rolldown native transform and async parse passed', 'Rolldown plugin and bundle passed',
            'Lightning CSS native minification passed', timeout=480)
    else:
        App(serial, '/vol/config/check.cjs').finish(
            0, 'npm platform selection and esbuild verified', 'native Rollup parsing verified', timeout=480)
    for name in TITLES:
        title = 'Get started' if vite8 else TITLES[name]
        serve(serial, qmp, name, 'dev', chromium, title=title,
              check_dev=lambda port, app: development(port, app, vite8=vite8))
        build = npm(serial, name, 'build')
        build.finish(0, timeout=1200)
        output = CSI.sub(b'', build.data)
        command = b'tsc -b && vite build' if name == 'react-app' else b'tsc && vite build'
        if not all(marker in output for marker in (command, f'vite v{vite}'.encode(), b'dist/index.html')):
            raise RuntimeError(f'incomplete {name} build')
        monitor(serial, 'sync', b'sync: complete')
        serve(serial, qmp, name, 'preview', chromium, title=title)


def check_binary(volume, args, directory, client, version):
    if client in ('rollup', 'rolldown', 'lightningcss', 'oxlint'):
        main = binary = client + '.srvros-x64.node'
    elif client == 'oxlint-tsgolint':
        main = binary = 'tsgolint'
    elif client == 'typescript':
        main, binary = 'lib/tsc', 'tsc'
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
    offline = {'rollup': '@rollup/rollup-srvros-x64', 'esbuild': '@esbuild/srvros-x64'}
    clients = VITE8_CLIENTS[-2:] if args.vite8 else offline
    if args.typescript7:
        verify_templates(volume)
        clients += ('typescript', 'oxlint')
        if args.incremental:
            clients += ('oxlint-tsgolint',)
    if args.typescript7 and not args.editor:
        roots = {'app': {'../../src/App.tsx', '../../src/main.tsx'}, 'node': {'../../vite.config.ts'}}
        for name, inputs in roots.items():
            info = json.loads(read(volume, f'/react-app/node_modules/.tmp/tsconfig.{name}.tsbuildinfo'))
            # Incremental records encode these roots as one-based file IDs.
            actual = info['root']
            if args.incremental:
                actual = [info['fileNames'][i - 1] for i in actual]
            if info['version'] != packages['node_modules/typescript']['version'] or set(actual) != inputs:
                raise RuntimeError(f'incorrect {name} build info')
        print('Verified TypeScript app and node build records')
    for client in clients:
        folder = client + '/srvros' if args.registry or args.fresh else offline[client]
        version = packages['node_modules/' + client]['version']
        check_binary(volume, args, 'node_modules/' + folder, client, version)
        print('Verified SDK binary for', client, version)
    if args.editor:
        version = packages['node_modules/typescript']['version']
        cache = '/editor-cache/typescript/' + '.'.join(version.split('.')[:2])
        typings = json.loads(read(volume, cache + '/package-lock.json'))['packages']
        for name in ('types-registry', '@types/lodash'):
            entry = typings['node_modules/' + name]
            archive = cache_path(entry, 'editor-cache/npm')
            if (not entry['resolved'].startswith('https://registry.npmjs.org/' + name + '/-/')
                    or integrity(read(volume, '/' + str(archive))) != entry['integrity']):
                raise RuntimeError(f'invalid type acquisition archive for {name}')
            print('Verified acquired', name, entry['version'])
        dependencies = json.loads((args.app / 'editor-host.json').read_text())['dependencies']
        for name, version in dependencies.items():
            manifest = json.loads(read(volume, f'/editor-host/node_modules/{name}/package.json'))
            if manifest['version'] != version:
                raise RuntimeError(f'unexpected editor dependency {name}')
        return
    for name in TITLES:
        if b'/assets/' not in read(volume, '/' + name + '/dist/index.html'):
            raise RuntimeError('missing persisted production output')


if __name__ == '__main__':
    test(arguments(__doc__, allow_registry=True))
