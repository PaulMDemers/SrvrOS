"""Read-only, raw-first USB collection. Invoked explicitly through the unit helper."""
import json
import os
from pathlib import Path
import re
import shutil
import stat
import subprocess

from check_exfat_allocation import select_partition
from hardware_desktop import collect, SESSION
from inspect_hardware_test import Reader
from workflow.artifacts import copy_sparse_image
from workflow.store import atomic, sha, fsync_dir


def inventory():
    return json.loads(subprocess.check_output(['lsblk', '--json', '--tree', '--output',
                      'PATH,TYPE,TRAN,UUID,FSTYPE,MOUNTPOINTS'], text=True))


def unmounted_partition(volume):
    current = inventory()
    checked = json.loads(json.dumps(current))
    mounted = []
    def visit(nodes):
        for node in nodes:
            if (node.get('uuid') or '').replace('-', '').lower() == volume:
                if any(node.get('mountpoints') or []):
                    mounted.append(node['path'])
                node['mountpoints'] = []
            visit(node.get('children', []))
    visit(checked['blockdevices'])
    # Validate uniqueness, USB transport, partition and exFAT BEFORE unmounting.
    device = select_partition(checked, volume)
    if mounted:
        # A normal unmount refuses a busy filesystem. Never force/lazy unmount,
        # kill users or repair it just to make unattended collection proceed.
        subprocess.run(['umount', device], check=True, timeout=30)
    if select_partition(inventory(), volume) != device:
        raise ValueError('USB identity changed while unmounting')
    return device


def tree(path):
    result = {}
    for item in sorted(Path(path).rglob('*')):
        if item.is_symlink():
            raise ValueError('Symlink in USB workspace: ' + str(item))
        if item.is_file():
            result[str(item.relative_to(path))] = dict(bytes=item.stat().st_size, sha256=sha(item))
    return result


def durable_copy(source, destination, *, sparse_initramfs=False):
    source, destination = Path(source), Path(destination)
    expected = tree(source)
    if destination.exists():
        if tree(destination) != expected:
            raise ValueError('Existing raw bank differs; preserve it and investigate')
    else:
        temporary = destination.with_name(destination.name + '.copying')
        if temporary.exists():
            shutil.rmtree(temporary)  # only our incomplete copy, never the source/raw bank

        def copy_file(src, dst):
            if Path(src) != source / 'initramfs.tar':
                return shutil.copy2(src, dst)
            copy_sparse_image(src, dst)
            shutil.copystat(src, dst)
            return dst

        copy_function = copy_file if sparse_initramfs else shutil.copy2
        shutil.copytree(source, temporary, copy_function=copy_function)
        if tree(temporary) != expected:
            raise ValueError('Raw copy verification failed')
        for item in temporary.rglob('*'):
            if item.is_file():
                with item.open('rb') as stream:
                    os.fsync(stream.fileno())
        fsync_dir(temporary)
        temporary.rename(destination)
        fsync_dir(destination.parent)
    return expected


def raw_log_limit(profile):
    from workflow.runner import GT_DISPLAY_WIRES
    return 98304 if profile in (
        'intel-command-ownership-v38', 'intel-gt-bootstrap-v39', 'intel-gt-bootstrap-v40',
        'intel-gt-bootstrap-v41', 'intel-gt-seconds-v42', 'intel-gt-practical-v43',
        'intel-gt-memory-v44', 'intel-gt-arena-v45', 'intel-bcs-context-v46', *GT_DISPLAY_WIRES,
    ) else 65536


def gt_exit_transcript(logs):
    """Recover the opening of a wrapped exit snapshot from its earlier checkpoint."""
    pre = (logs / 'session-a.log').read_bytes()
    final = (logs / 'exit.log').read_bytes()
    if pre and final.startswith(pre):
        return pre.decode(), final.decode(), 0

    limit = raw_log_limit('intel-gt-flush-v59')

    def bounds(name, content):
        footer = re.search(rb'(?m)^workspace-log: snapshot=' + re.escape(name.encode()) +
                           rb' monotonic_us=([0-9]{1,20}) total_before=([0-9]{1,20}) tail_limit=' +
                           str(limit).encode() + rb'\n\Z', content)
        if footer is None or len(content) > limit:
            raise ValueError('Invalid GT log snapshot footer or size: ' + name)
        return int(footer[1]), int(footer[2]) + len(footer[0]) - len(content), footer.start()

    boot = (logs / 'boot.log').read_bytes()
    boot_time, boot_start, _ = bounds('boot.log', boot)
    pre_time, pre_start, pre_footer = bounds('session-a.log', pre)
    final_time, start, _ = bounds('exit.log', final)
    if (boot_start != 0 or pre_start != 0 or not boot_time < pre_time < final_time or
            not pre.startswith(boot) or not 0 < start <= pre_footer or
            not final.startswith(pre[start:])):
        raise ValueError('GT exit snapshot does not overlap its same-boot checkpoint')

    transcript = pre[:start] + final
    first = len(transcript) - limit
    if first <= 0:
        raise ValueError('GT exit snapshot has no wrapped tail')
    if transcript[first - 1] != ord('\n'):
        first = transcript.index(b'\n', first) + 1
    if first != start:
        raise ValueError('GT exit snapshot starts outside its expected line boundary')
    return pre.decode(), transcript.decode(), start


def snapshot(config, destination, *, before=None, max_log_bytes=65536):
    """The caller owns the checkout lock. No filesystem repair or USB writes."""
    if max_log_bytes not in (65536,98304):
        raise ValueError('Unsupported raw log bound')
    destination = Path(destination)
    if destination.is_symlink():
        raise ValueError('Unsafe output directory')
    destination.mkdir(parents=True, exist_ok=True)
    device = unmounted_partition(config['volume'])
    with open(device, 'rb', buffering=0) as stream:
        if not stat.S_ISBLK(os.fstat(stream.fileno()).st_mode):
            raise ValueError('Not a block device')
        Reader(stream, config['volume'])
        stream.seek(0)
        boot = stream.read(24 * 512)
    if len(boot) != 24*512:
        raise ValueError('Invalid or dirty exFAT boot region')
    issues = []
    if int.from_bytes(boot[106:108], 'little') != 0:
        issues.append('dirty exFAT boot region')
    import hashlib
    boot_sha = hashlib.sha256(boot).hexdigest()
    if before and boot_sha != before['boot_sha256']:
        issues.append('boot region changed')
    if issues and not before:
        raise ValueError('; '.join(issues))
    mount = destination / 'volume-ro'
    mount.mkdir(exist_ok=True)
    if mount.is_mount():
        raise ValueError('Output mountpoint already mounted')
    subprocess.run(['mount', '-o', 'ro,nodev,nosuid,noexec', device, str(mount)], check=True)
    try:
        marker = mount / 'srvros-work/.workspace'
        if marker.is_symlink() or not marker.is_file() or marker.read_bytes() != f"SRVROS-WORKSPACE-V1 {config['volume']}\n".encode():
            if not before:
                raise ValueError('Prepared workspace marker mismatch')
            issues.append('prepared workspace marker mismatch')
        logs = mount / 'srvros-work/Logs'
        if logs.is_symlink() or not logs.is_dir():
            raise ValueError('Missing workspace Logs directory')
        sessions = sorted(path.name for path in logs.iterdir() if SESSION.fullmatch(path.name))
        if len(sessions) > 4096:
            raise ValueError('Session count exceeds collection limit')
        fresh = sorted(set(sessions) - set(before['sessions'])) if before else []
        raw = {}
        if before:
            # Preserve every new session before parsing or deciding whether it is the right one.
            total = 0
            for name in fresh:
                source = logs / name
                if source.is_symlink() or not source.is_dir():
                    raise ValueError('Unsafe session directory')
                for item in source.rglob('*'):
                    if item.is_symlink() or not item.is_file() or item.stat().st_size > max_log_bytes:
                        raise ValueError('Unsafe/oversized raw session file')
                    total += item.stat().st_size
                if total > 64*1024*1024:
                    raise ValueError('Raw collection exceeds 64 MiB')
                raw[name] = durable_copy(source, destination / ('raw-' + name))
            atomic(destination / 'raw.json', raw)
            if issues:
                raise ValueError('; '.join(issues) + '; raw evidence preserved')
        files = tree(mount)
        if before:
            changed = sorted(name for name, value in before['files'].items()
                             if files.get(name) != value and name != '.srvros/meta')
            if changed:
                raise ValueError('Prior USB files changed: ' + ', '.join(changed[:10]))
            # Parse only after the durable raw copies exist, even for a failed trial.
            collection, report = collect(mount, config['volume'], destination / 'collection')
            atomic(destination / 'parsed.json', dict(collection=str(collection), report=report))
        result = dict(device=device, volume=config['volume'], boot_sha256=boot_sha,
                      files=files, sessions=sessions, new_sessions=fresh, raw=raw)
        atomic(destination / 'snapshot.json', result)
    finally:
        subprocess.run(['umount', str(mount)], check=True)
    # Offline checks are repeated after collection; no remembered fsck pass is reused.
    root = Path(config['repo'])
    for name, argv in (
        ('fsck', ['fsck.exfat', '-n', device]),
        ('allocation', ['python3', 'tools/check_exfat_allocation.py', '--uuid', config['volume']]),
        ('writable', ['python3', 'tools/check_exfat_allocation.py', '--uuid', config['volume'], '--require-writable']),
        ('headroom', ['python3', 'tools/check_exfat_allocation.py', '--uuid', config['volume'], '--require-headroom'])):
        with (destination / (name + '.log')).open('wb') as stream:
            subprocess.run(argv, cwd=root, stdout=stream, stderr=subprocess.STDOUT, check=True, timeout=180)
    atomic(destination / 'offline.json', dict(status='PASS', device=device, unmounted=True))
    return result


def as_owner(path, uid, gid):
    if (Path(path) / 'volume-ro').is_mount():
        raise ValueError('Unmount failed; do not traverse a live USB mount')
    for item in [Path(path), *Path(path).rglob('*')]:
        if item.is_symlink():
            raise ValueError('Unsafe output symlink')
        os.chown(item, uid, gid)
