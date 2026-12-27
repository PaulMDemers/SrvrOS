"""Prepare integrity-checked offline npm inputs for SrvrOS platform tests."""
import base64
from concurrent.futures import ThreadPoolExecutor
import hashlib
import io
import json
from pathlib import Path
import shutil
import subprocess
import tarfile


def integrity(data):
    return 'sha512-' + base64.b64encode(hashlib.sha512(data).digest()).decode()


def registry(locked):
    return {k: e for k, e in locked['packages'].items()
            if not e.get('optional') and 'integrity' in e}


def cache_path(entry, root='cache'):
    algorithm, digest = entry['integrity'].split('-', 1)
    if algorithm != 'sha512':
        raise ValueError(algorithm)
    key = base64.b64decode(digest, validate=True).hex()
    return Path(root) / '_cacache/content-v2/sha512' / key[:2] / key[2:4] / key[4:]


def fetch(locked, store, root):
    def download(entry):
        url = entry['resolved']
        if not url.startswith('https://registry.npmjs.org/'):
            raise ValueError(url)
        path = store / cache_path(entry)
        if not path.exists():
            path.parent.mkdir(parents=True, exist_ok=True)
            tmp = path.with_suffix('.tmp')
            subprocess.run(['curl', '--fail', '--silent', '--show-error', '--retry', '3',
                            '--max-time', '180', '-o', tmp, url], check=True)
            if integrity(tmp.read_bytes()) != entry['integrity']:
                raise ValueError(f'bad download for {url}')
            tmp.replace(path)
        if integrity(path.read_bytes()) != entry['integrity']:
            raise ValueError(f'bad cached package at {path}')
        dest = root / cache_path(entry)
        dest.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(path, dest)
        with tarfile.open(path) as archive:
            return len(archive.getmembers())

    unique = {entry['integrity']: entry for entry in registry(locked).values()}
    with ThreadPoolExecutor(max_workers=5) as pool:
        count = sum(pool.map(download, unique.values()))
    print('Verified', len(unique), 'npm archives with', count, 'entries', flush=True)


def package(path, files):
    """Write regular files only, with deterministic names, permissions and times."""
    import gzip
    with path.open('wb') as raw, gzip.GzipFile(filename='', mode='wb', fileobj=raw, mtime=0) as zipped:
        with tarfile.open(fileobj=zipped, mode='w') as out:
            for name, (data, mode) in sorted(files.items()):
                info = tarfile.TarInfo('package/' + name)
                info.size, info.mode = len(data), mode
                out.addfile(info, io.BytesIO(data))
    return {'resolved': 'file:platform/' + path.name, 'integrity': integrity(path.read_bytes())}


def client(archive, entry, edits):
    """Adapt only pinned clients in the private install input. Preserve the registry cache."""
    if integrity(archive.read_bytes()) != entry['integrity']:
        raise ValueError(archive)
    with tarfile.open(archive) as tar:
        files = {m.name.removeprefix('package/'): (tar.extractfile(m).read(), m.mode)
                 for m in tar if m.isfile()}
    for name, (needle, extra) in edits.items():
        data, mode = files[name]
        if data.count(needle) != 1:
            raise ValueError(f'unexpected platform table in {name}')
        files[name] = (data.replace(needle, needle + extra), mode)
    return files


def platform_packages(project, locked, root, build):
    """Pair the npm JS clients with local optional platform packages for this SDK."""
    folder = root / 'platform'
    folder.mkdir()
    clients = {
        'rollup': ('4.40.2', '@rollup/rollup-srvros-x64', 'rollup.srvros-x64.node',
                   build / 'rollup/rollup.srvros-x64.node', {
                       'dist/native.js': (b'const bindingsByPlatformAndArch = {',
                                          b"\n\tsrvros: { x64: { base: 'srvros-x64' } },")}),
        'esbuild': ('0.25.12', '@esbuild/srvros-x64', 'bin/esbuild',
                    build / 'esbuild/esbuild-0.25.12', {
                        file: (b'var knownUnixlikePackages = {',
                               b'\n  "srvros x64 LE": "@esbuild/srvros-x64",')
                        for file in ('bin/esbuild', 'lib/main.js', 'install.js')}),
    }
    packages = locked['packages']
    optional = project.setdefault('optionalDependencies', {})
    for name, (version, native, main, binary, edits) in clients.items():
        entry = packages['node_modules/' + name]
        if entry['version'] != version:
            raise ValueError(f'unmatched {name} version')
        files = client(root / cache_path(entry), entry, edits)
        entry.update(package(folder / (name + '.tgz'), files))
        meta = {'name': native, 'version': version, 'main': main, 'os': ['srvros'],
                'cpu': ['x64'], 'libc': ['srvros'], 'license': 'MIT', 'private': True}
        native_files = {'package.json': (json.dumps(meta).encode(), 0o644),
                        'LICENSE.md': files['LICENSE.md'], main: (binary.read_bytes(), 0o755)}
        for notice in binary.parent.glob('LICENSE-*'):
            native_files['licenses/' + notice.name] = (notice.read_bytes(), 0o644)
        record = package(folder / (name + '-srvros-x64.tgz'), native_files)
        optional[native] = record['resolved']
        packages['node_modules/' + native] = dict(record, optional=True, **meta)
    packages['']['optionalDependencies'] = optional
    (root / 'package.json').write_text(json.dumps(project, indent=2) + '\n')
    (root / 'package-lock.json').write_text(json.dumps(locked, indent=2) + '\n')
