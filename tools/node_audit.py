#!/usr/bin/env python3
"""Run a pinned Node compatibility sample on disposable SrvrOS Q35 disks."""
import argparse
from collections import Counter
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
from statistics import median
import subprocess
import sys
import tempfile
import time

from node_linux_apps import guest
from node_npm_exec import unmount
from node_runtime_smoke import run_status
from node_workspaces import monitor


FIXTURES = Path(__file__).parent / 'fixtures/node-audit'
SOURCE = Path('ports/upstream/node')
BUILD = Path('build/node-linux')


def sha(path):
    with path.open('rb') as f:
        return hashlib.file_digest(f, 'sha256').hexdigest()


def output(*args):
    return subprocess.check_output(args, text=True).strip()


def selected_cases(suite):
    names = []
    for group in ('parallel', 'platform', 'ipv6', 'network', 'process', 'files'):
        if suite in (group, 'all'):
            names.extend((FIXTURES / (group + '.txt')).read_text().split())
    if len(set(names)) != len(names):
        raise ValueError('duplicate upstream case in Node audit manifests')
    return names


def cases(root, suite='parallel'):
    tests = SOURCE / 'test'
    target = root / 'test/parallel'
    target.mkdir(parents=True)
    for name in ('common', 'fixtures'):
        shutil.copytree(tests / name, root / 'test' / name, symlinks=True)
    commands = {}
    for case in selected_cases(suite):
        name = 'test-' + case + ('' if case.endswith('.mjs') else '.js')
        path = tests / 'parallel' / name
        shutil.copyfile(path, target / name)
        flags = re.findall(r'^// Flags: (.+)$', path.read_text(), re.M)
        commands[name] = ' '.join([*flags, '/vol/test/parallel/' + name])
    return commands


def execute(serial, command, timeout, program='node'):
    line = (f'run /fat/bin/{program} ' + command).encode()
    if len(line) >= 128:
        raise ValueError(line)
    start = time.monotonic()
    serial.sendall(line + b'\n')
    data = b''
    status = None
    first = None
    while time.monotonic() - start < timeout:
        try:
            chunk = serial.recv(16384)
        except TimeoutError:
            continue
        if not chunk:
            raise RuntimeError(f'guest disconnected: {data[-500:]!r}')
        data += chunk
        pos = data.find(b'run: entering')
        if pos >= 0:
            if first is None and b'AUDIT ready' in data[pos:]:
                first = round((time.monotonic() - start) * 1000, 3)
            status = run_status(data[pos:])
            if status is not None and b'\nsrv> ' in data[pos:]:
                break
        elif b'\nsrv> ' in data:
            raise RuntimeError(f'launch failed: {data[-500:]!r}')
    elapsed = round((time.monotonic() - start) * 1000, 3)
    result = dict(exit=status, wall_ms=elapsed)
    if first is not None:
        result['ready_ms'] = first
    return result, data[max(0, data.find(b'run: entering')):].decode(errors='replace').replace('\r', '')


def outcome(status, log):
    if status is None:
        return 'timeout'
    if status or re.search(r'^not ok\b', log, re.M):
        return 'fail'
    # Node emits a TAP zero plan even when its IPv4 callback still runs.
    # Keep the partial skip visible and give any subsequent error precedence.
    if re.search(r'^1\.\.0\s+# Skipped: udp6 part of test,', log, re.M):
        return 'partial'
    if re.search(r'^1\.\.0\s+# skip', log, re.I | re.M):
        return 'skip'
    return 'pass'


def summarize(results):
    samples = [row for name, row in results.items() if name.startswith('bench-') and 'sample' in row]
    if not samples:
        return {}
    rows = [dict(ready_ms=row['ready_ms'], **row['sample']['metrics']) for row in samples]
    if len(rows) != 5 or any(row.keys() != rows[0].keys() for row in rows):
        raise RuntimeError('incomplete or inconsistent benchmark results')
    stats = {}
    for key in rows[0]:
        values = [row[key] for row in rows]
        stats[key] = dict(min=min(values), median=median(values), max=max(values))
    return stats


def regressions(baseline, current):
    return sorted(name for name, previous in baseline.items()
                  if previous['status'] in ('pass', 'partial') and
                  current.get(name, {}).get('status') not in ('pass', previous['status']))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--iso', type=Path, default=BUILD / 'audit.iso')
    parser.add_argument('--node', type=Path, default=BUILD / 'node.stripped')
    parser.add_argument('--cat', type=Path, help='stage the SrvrOS cat executable for input tests')
    parser.add_argument('--out', type=Path, default=BUILD / 'audit')
    parser.add_argument('--qemu', default=os.environ.get('QEMU', 'qemu-system-x86_64'))
    parser.add_argument('--kvm', action='store_true')
    parser.add_argument('--timeout', type=int, default=120)
    parser.add_argument('--suite', choices=['network', 'ipv6', 'files', 'process', 'jobs', 'identity', 'platform', 'parallel', 'bench', 'limits', 'scheduling', 'all'], default='all')
    parser.add_argument('--resume', action='store_true', help='continue a matching interrupted suite after reboot')
    parser.add_argument('--case', action='append', help='repeatable upstream file name for --suite parallel, network, ipv6, files, process or platform')
    parser.add_argument('--compare', type=Path, help='fail on lost passes from an earlier JSON result')
    args = parser.parse_args()
    if args.case and args.suite not in ('network', 'ipv6', 'files', 'process', 'platform', 'parallel'):
        parser.error('--case requires --suite parallel, network, ipv6, files, process or platform')
    baseline = json.loads(args.compare.read_text())['results'] if args.compare else None
    if args.timeout < 1:
        parser.error('timeout must be positive')
    args.out.mkdir(parents=True, exist_ok=True)
    report = dict(revisions={name: output('git', '-C', name, 'rev-parse', 'HEAD')
                             for name in ('.', 'ports', str(SOURCE), 'userspace/widgets', 'userspace/apps')},
                  node_sha256=sha(args.node), iso_sha256=sha(args.iso),
                  qemu=output(args.qemu, '--version').splitlines()[0], kvm=args.kvm,
                  memory_mib=1024, vcpus=1, timeout_s=args.timeout,
                  parallel_files=len(list((SOURCE / 'test/parallel').glob('test-*.*js'))),
                  fixtures={p.name: sha(p) for p in sorted(FIXTURES.iterdir()) if p.is_file()},
                  cat_sha256=sha(args.cat) if args.cat else None, selection=args.case, results={})
    unprivileged = {'test-' + case + '.js' for group in ('network', 'ipv6', 'files', 'process')
                    for case in selected_cases(group)}
    unprivileged.update(('identity', 'jobs', 'test-fs-access.js'))
    identity = args.suite in ('identity', 'platform', 'all') and (
        not args.case or 'test-fs-access.js' in args.case)
    jobs = args.suite in ('jobs', 'process', 'all') and not args.case
    launcher = jobs or identity or args.suite in ('network', 'ipv6', 'files', 'process')
    if launcher:
        report['launcher_sha256'] = sha(BUILD / 'as-user')
    helpers = {}
    if args.suite in ('process', 'all'):
        helpers = {name: Path('build/userspace') / (name + '.elf') for name in ('pwd', 'ls', 'echo', 'sh')}
    if jobs:
        helpers.update({'job-probe': BUILD / 'job-probe', 'jobs.cjs': FIXTURES / 'jobs.cjs',
                        'cat': args.cat or Path('build/userspace/cat.elf'),
                        'sh': Path('build/userspace/sh.elf')})
    if helpers:
        report['process_helpers'] = {name: sha(path) for name, path in helpers.items()}
    # FileHandle.readFile validates the 2 GiB limit with a real truncate.
    large_disk = args.suite in ('files', 'all')
    report['exfat_profile'] = 'node-cache' if large_disk else 'default'
    checkpoint = args.out / (args.suite + '.partial')
    if args.resume:
        saved = json.loads(checkpoint.read_text())
        if any(saved.get(k) != v for k, v in report.items() if k != 'results'):
            parser.error('checkpoint does not match the current inputs')
        report['results'] = saved['results']
    with tempfile.TemporaryDirectory(dir=BUILD) as tmp:
        tmp = Path(tmp)
        disk = tmp / 'audit.exfat'
        programs = ['--node-cache'] if large_disk else []
        programs.append('node=' + str(args.node))
        if launcher:
            bundle = tmp / 'audit.app'
            bundle.mkdir()
            shutil.copytree(SOURCE / 'test/common', bundle / 'common')
            if args.suite in ('process', 'all'):
                (bundle / 'fixtures').mkdir()
                for file in ('empty.js', 'child-process-echo-options.js', 'child-process-spawn-node.js',
                             'child-process-message-and-exit.js'):
                    shutil.copyfile(SOURCE / 'test/fixtures' / file, bundle / 'fixtures' / file)
            (bundle / 'parallel').mkdir()
            if identity:
                shutil.copyfile(FIXTURES / 'identity.cjs', bundle / 'identity.cjs')
            for name in sorted(unprivileged - {'identity', 'jobs'}):
                shutil.copyfile(SOURCE / 'test/parallel' / name, bundle / 'parallel' / name)
            programs.extend(['as-user=' + str(BUILD / 'as-user'), '--bundle=' + str(bundle)])
        programs.extend(f'{name}={path}' for name, path in helpers.items())
        if args.cat and 'cat' not in helpers:
            programs.append('cat=' + str(args.cat))
        subprocess.run([sys.executable, 'tools/mk_exfat_image.py', disk, *programs], check=True)
        root = tmp / 'root'
        root.mkdir()
        commands = {}
        if jobs:
            commands["terminal"] = "terminal"
            commands["jobs"] = "/fat/bin/jobs.cjs"
        if args.suite in ('scheduling', 'all'):
            shutil.copyfile(FIXTURES / 'scheduling.cjs', root / 'scheduling.cjs')
            commands['scheduling'] = '/vol/scheduling.cjs'
        if args.suite in ('limits', 'all'):
            shutil.copyfile(FIXTURES / 'limits.cjs', root / 'limits.cjs')
            commands['limits'] = '/vol/limits.cjs'
        if args.suite in ('network', 'ipv6', 'files', 'process', 'platform', 'parallel', 'all'):
            if args.suite in ('platform', 'all') and not args.case:
                shutil.copyfile(FIXTURES / 'platform.cjs', root / 'platform.cjs')
                commands['platform'] = '/vol/platform.cjs'
            commands.update(cases(root, args.suite))
            if args.case:
                missing = set(args.case) - commands.keys()
                if missing:
                    parser.error(f'unknown cases: {sorted(missing)}')
                commands = {name: commands[name] for name in args.case}
        if identity and not args.case:
            commands['identity'] = '/fat/apps/audit.app/identity.cjs'
        if args.suite == 'identity':
            commands['test-fs-access.js'] = ''
        for name in (commands.keys() & unprivileged) - {'identity', 'jobs'}:
            path = bundle / 'parallel' / name
            flags = re.findall(r'^// Flags: (.+)$', path.read_text(), re.M)
            commands[name] = ' '.join([*flags, '/fat/apps/audit.app/parallel/' + name])
        if args.suite in ('bench', 'all'):
            shutil.copyfile(FIXTURES / 'bench.cjs', root / 'bench.cjs')
            commands.update({f'bench-{n}': '/vol/bench.cjs' for n in range(1, 6)})
        seed = tmp / 'seed.ext2'
        subprocess.run(['mke2fs', '-q', '-F', '-t', 'ext2', '-b', '4096', '-g', '4096',
                        '-d', root, seed, '192M'], check=True)
        volume = tmp / 'work.ext2'
        remaining = [name for name in commands if name not in report['results']]
        if not remaining:
            parser.error('checkpoint has no remaining cases, rerun without --resume')
        while remaining:
            shutil.copyfile(seed, volume)
            with guest(args, disk, memory='1024M', virtio_disk=True, workspace=volume) as (serial, _):
                monitor(serial, 'mount -w ext2 virtio1 /vol', b'type=ext2 mode=rw')
                while remaining:
                    name = remaining.pop(0)
                    program = 'as-user' if name in unprivileged else 'node'
                    if name == 'terminal':
                        program = 'job-probe'
                    result, log = execute(serial, commands[name], args.timeout, program)
                    result['launcher'] = program
                    (args.out / (name + '.log')).write_text(log)
                    result['status'] = outcome(result['exit'], log)
                    if not name.startswith('test-') and result['status'] == 'pass':
                        result['sample'] = json.loads(next(line[6:] for line in log.splitlines() if line.startswith('AUDIT {')))
                    if result['status'] in ('partial', 'skip'):
                        result['reason'] = next(line for line in log.splitlines() if line.startswith('1..0'))
                    report['results'][name] = result
                    temp = checkpoint.with_suffix('.tmp')
                    temp.write_text(json.dumps(report))
                    temp.replace(checkpoint)
                    print(name, result['status'], result['wall_ms'], flush=True)
                    if result['exit'] is None:
                        break
                else:
                    unmount(serial)
                    continue
            print('Timeout, discarding workspace and restarting guest', flush=True)
        if result['exit'] is not None:
            subprocess.run(['e2fsck', '-fn', volume], check=True)
    report['totals'] = dict(Counter(row['status'] for name, row in report['results'].items() if name.startswith('test-')))
    print(report['totals'])
    complete = all(row['status'] == 'pass' for name, row in report['results'].items()
                   if not name.startswith('test-'))
    report['performance'] = summarize(report['results']) if complete else {}
    (args.out / (args.suite + '.json')).write_text(json.dumps(report, indent=2) + '\n')
    checkpoint.unlink()
    if baseline is not None:
        lost = regressions(baseline, report['results'])
        if lost:
            raise SystemExit(f'lost passing cases: {lost}')
    if not complete:
        raise SystemExit('incomplete probe or performance baseline')


if __name__ == '__main__':
    main()
