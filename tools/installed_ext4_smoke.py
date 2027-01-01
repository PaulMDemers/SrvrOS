#!/usr/bin/env python3
"""Exercise the default installer, canonical paths and desktop persistence on disposable GPT disks."""
import argparse
from pathlib import Path
import subprocess
import tempfile
import uuid

import exfat_undo
from exfat_test_image import ExfatFixture
import installation_image as install
import installed_disk_smoke as proof
import installed_root_smoke as legacy
import local_signin_smoke as signin
import source_provenance

ROOT = Path(__file__).resolve().parents[1]


def workspace_identities(work):
    fs = ExfatFixture(proof.data_image(work, *proof.partitions(work)[1]))
    rows = fs.read('.srvros/meta').decode('ascii').splitlines()[1:]
    # Inode, mode, link count, owner and group. The reboot can change times.
    records = {r[0]: r[1:6] for r in (row.split('\t') for row in rows)}
    return {path: records[path] for path in ('/work', '/work/bin', '/work/bin/sh')}


def update_root(target, work, out, args, record):
    """Use the real writer on the isolated system partition between boots."""
    _, (offset, size) = proof.partitions(target)
    with tempfile.TemporaryDirectory(dir=out) as tmp:
        volume = Path(tmp) / 'system.exfat'
        volume.write_bytes(proof.data_image(target, offset, size))
        if args.offline_additions:
            subprocess.run([exfat_undo.DRIVER, volume, 'desktop-append-seed'], check=True)
        before = ExfatFixture(volume.read_bytes()).read('keep.txt')
        if args.replay:
            cut = subprocess.run([exfat_undo.DRIVER, volume, 'desktop-append-changed', '0', '0', '0', '3'])
            if cut.returncode != 78:
                raise RuntimeError('expected interruption before clean publication')
        updated = ExfatFixture(volume.read_bytes())
        if (len(updated.data) != size or updated.data[106] != (2 if args.replay else 0) or
                (updated.read('keep.txt') != before) != args.replay):
            raise RuntimeError('unexpected replacement state on journaled system partition')
        with target.open('r+b') as stream:
            stream.seek(offset)
            if stream.write(updated.data) != size:
                raise RuntimeError('short system partition write')
        del updated
    if not args.replay:
        return before
    for name, reason in (('wrong-root', 'missing'), ('corrupt-log', 'filesystem-recovery')):
        directory = out / name
        directory.mkdir()
        with tempfile.TemporaryDirectory(dir=directory) as tmp:
            candidate = Path(tmp) / 'target.img'
            legacy.clone(target, candidate)
            if name == 'wrong-root':
                other = uuid.uuid4().bytes_le
                legacy.edit_gpt(candidate, lambda table: legacy.set_part(table, 16, other))
            else:
                with candidate.open('r+b') as stream:
                    stream.seek(offset + exfat_undo.START)
                    stream.write(b'!')
            hashes = [install.digest(p) for p in (candidate, work)]
            proof.boot(candidate, directory, name, args, other_disk=work, reverse=True,
                       recovery_reason=reason)
            if hashes != [install.digest(p) for p in (candidate, work)]:
                raise RuntimeError(f'{name} recovery modified a disk')
            record(name)
    return before


def verify_update(out, before, replay):
    serial = (out / 'serial-2.log').read_bytes()
    rollback = b'exfat: rolled back interrupted update on /fat'
    mounted = b'exfat: mounted /fat from ahci1p2 '
    if replay:
        if serial.count(rollback) != 1 or not (serial.index(rollback) < serial.index(mounted) <
                                              serial.index(b'installed-root: selected device=ahci1p2')):
            raise RuntimeError('expected one rollback before root mount and selection')
    elif rollback in serial:
        raise RuntimeError('unexpected rollback after clean offline additions')
    volume = out / 'data-2.exfat'
    fs = ExfatFixture(volume.read_bytes())
    if fs.data[106] or fs.read('keep.txt') != before or fs.read('anchor.txt') != b'unchanged':
        raise RuntimeError('unexpected system contents after second boot')
    exfat_undo.validate(volume, exfat_undo.DRIVER, '/fat')


def verify_ext4(target, out, number):
    _, (offset, size) = proof.partitions(target)
    volume = out / f'system-{number}.ext4'
    volume.write_bytes(proof.data_image(target, offset, size))
    with (out / f'e2fsck-{number}.log').open('wb') as log:
        subprocess.run(['e2fsck', '-fn', volume], stdout=log, stderr=log, check=True)

    def read(path):
        return subprocess.run(['debugfs', '-R', 'cat ' + path, volume],
                              check=True, capture_output=True).stdout

    if read('/home/installed-proof.txt') != proof.PHRASE:
        raise RuntimeError('installed document differs')
    prefs = read('/home/desktop.conf')
    if b'theme_style=1\n' not in prefs:
        raise RuntimeError('desktop preferences differ')
    if read('/home/.namespace-persist') != (b'namespace-home-v1' if number == 1 else b''):
        raise RuntimeError('unexpected namespace marker')
    for name in ('deskd', 'desktools', 'local-signin'):
        expected = proof.runtime_elf((ROOT / f'build/userspace/{name}.elf').read_bytes())
        if read('/bin/' + name) != expected:
            raise RuntimeError(f'installed {name} differs')
    return prefs


def verify_signin(out, args):
    # Only swap EFI partitions on disposable images while QEMU is stopped.
    with tempfile.TemporaryDirectory(dir=out) as tmp:
        stage = Path(tmp) / 'login'
        recovery = Path(tmp) / 'recovery'
        _, ready = signin.prepare_stage(stage, 'local', fs='ext4')
        signin.prepare_stage(recovery, 'recovery', ready['selection']['partition_guid'], fs='ext4')
        disk = Path(tmp) / 'installed.img'
        legacy.clone(stage / 'image.img', disk)
        with signin.VM(disk, out, 'unenrolled', args, 'blocked', fs='ext4') as vm:
            vm.finish()
        signin.copy_esp(recovery / 'image.img', disk)
        with signin.VM(disk, out, 'enroll', args, 'recovery', fs='ext4') as vm:
            vm.enroll('alpha', 1001)
            vm.finish()
        signin.copy_esp(stage / 'image.img', disk)
        with signin.VM(disk, out, 'signin', args, 'local', fs='ext4') as vm:
            vm.attempt('alpha', signin.PASSWORDS['alpha'], 1001, diagnostic=False,
                       session=lambda session: session.session_files('alpha', 1001, setup=True))
            vm.finish()
        with signin.VM(disk, out, 'signed-in-reboot', args, 'local', fs='ext4') as vm:
            vm.attempt('alpha', signin.PASSWORDS['alpha'], 1001, diagnostic=False,
                       session=lambda session: session.session_files('alpha', 1001))
            vm.finish()
        _, data = proof.partitions(disk)
        volume = Path(tmp) / 'login.ext4'
        volume.write_bytes(proof.data_image(disk, *data))
        with (out / 'e2fsck-login.log').open('wb') as log:
            subprocess.run(['e2fsck', '-fn', volume], stdout=log, stderr=log, check=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--qemu', default='qemu-system-x86_64')
    parser.add_argument('--ovmf', required=True)
    parser.add_argument('--ovmf-vars', required=True)
    parser.add_argument('--accel', choices=('tcg', 'kvm'), default='tcg')
    parser.add_argument('--boot-wait', type=int, default=120)
    parser.add_argument('--legacy', action='store_true', help='repeat desktop boots with an explicit exFAT root')
    parser.add_argument('--replay', action='store_true', help='interrupt an exFAT update between boots (requires --legacy)')
    parser.add_argument('--offline-additions', action='store_true',
                        help='add files to the exFAT root after the workspace has saved its inode numbers')
    args = parser.parse_args()
    if args.offline_additions and not args.legacy:
        parser.error('--offline-additions requires --legacy')
    if args.replay and not args.legacy:
        parser.error('--replay requires --legacy')
    if Path.cwd() != ROOT or any(not Path(p).is_file() or ',' in p for p in (args.ovmf, args.ovmf_vars)):
        parser.error('run from the repository root with regular OVMF files')
    base = ROOT / 'build/review/installed-ext4'
    base.mkdir(parents=True, exist_ok=True)
    out = Path(tempfile.mkdtemp(prefix='proof-', dir=base))
    print(out, flush=True)
    fs = 'exfat' if args.legacy else 'ext4'
    receipt = {'status': 'INCOMPLETE', 'source': source_provenance.capture(ROOT), 'cases': [],
               'firmware': [install.digest(p) for p in (args.ovmf, args.ovmf_vars)]}

    def record(case):
        receipt['cases'].append(case)
        proof.save_json(out / 'receipt.json', receipt)
        print(f'{fs}: {case} PASS', flush=True)

    for name in ('target', 'workspace'):
        stage = out / name
        options = {}
        if name == 'workspace' or args.legacy:
            options = dict(exfat=ROOT / 'build/srvros.exfat', identity_bound=True)
        if args.replay and not args.offline_additions and name == 'target':
            # Establish both files before the first boot assigns /work inode
            # numbers. Only the interrupted replacement belongs between boots.
            template = out / 'template.exfat'
            legacy.clone(options['exfat'], template)
            subprocess.run([exfat_undo.DRIVER, template, 'desktop-append-seed'], check=True)
            options['exfat'] = template
        install.prepare(stage, ROOT / 'build/kernel/srvros.elf', ROOT / 'build/limine-binary/BOOTX64.EFI',
                        init=ROOT / 'build/userspace/init.elf', **options)
        receipt[name] = install.apply(stage)
        if install.inspect(stage)['state'] != 'ready':
            raise RuntimeError('installation publication failed inspection')
    if receipt['target']['selection']['format'] != fs + '-v1':
        raise RuntimeError('unexpected installation default')
    record('publication')
    target, work = out / 'target/image.img', out / 'workspace/image.img'
    _, (offset, size) = proof.partitions(target)
    protected = proof.outside_data(target, offset, size)
    _, work_range = proof.partitions(work)
    work_protected = proof.outside_data(work, *work_range)
    prefs = None
    for number, reverse, selected in ((1, False, 'ahci0p2'), (2, True, 'ahci1p2')):
        update = number == 2 and (args.replay or args.offline_additions)
        if update:
            identities = workspace_identities(work)
            before = update_root(target, work, out, args, record)
        proof.boot(target, out, number, args, other_disk=work, reverse=reverse,
                   expected_device=selected, require_identity=True, canonical_paths=True, root_fs=fs)
        saved = (legacy.verify_saved if args.legacy else verify_ext4)(target, out, number)
        if prefs is not None and saved != prefs:
            raise RuntimeError('preferences changed across reboot')
        prefs = saved
        if (proof.outside_data(target, offset, size) != protected or
                proof.outside_data(work, *work_range) != work_protected):
            raise RuntimeError('boot or partition table changed')
        if update:
            verify_update(out, before, args.replay)
            if workspace_identities(work) != identities:
                raise RuntimeError('saved workspace identities changed')
            if args.offline_additions:
                record('offline-additions')
            if args.replay:
                record('installed-root-replay')
        record(f'desktop-boot-{number}-{selected}')

    if not args.legacy:
        for name, reason in [('wrong-type', 'role'), ('wrong-id', 'missing'), ('wrong-format', 'format'),
                             ('dirty-journal', 'filesystem-recovery'), ('bad-checksum', 'filesystem-recovery')]:
            directory = out / name
            directory.mkdir()
            with tempfile.TemporaryDirectory(dir=directory) as tmp:
                candidate = Path(tmp) / 'target.img'
                legacy.clone(target, candidate)
                if name in ('wrong-type', 'wrong-id'):
                    where, value = ((0, install.usb.BASIC_DATA_TYPE.bytes_le) if name == 'wrong-type'
                                    else (16, uuid.uuid4().bytes_le))
                    legacy.edit_gpt(candidate, lambda table: legacy.set_part(table, where, value))
                else:
                    field, mask = {'wrong-format': (56, 1), 'dirty-journal': (96, 4),
                                   'bad-checksum': (1020, 1)}[name]
                    with candidate.open('r+b') as stream:
                        stream.seek(offset + 1024 + field)
                        byte = stream.read(1)[0]
                        stream.seek(-1, 1)
                        stream.write(bytes([byte ^ mask]))
                before = [install.digest(p) for p in (candidate, work)]
                proof.boot(candidate, directory, name, args, other_disk=work, reverse=True,
                           recovery_reason=reason)
                if before != [install.digest(p) for p in (candidate, work)]:
                    raise RuntimeError(f'{name} recovery modified a disk')
                record(name)
        verify_signin(out, args)
        record('console-enrollment-and-signin')
    receipt['status'] = 'PASS'
    proof.save_json(out / 'receipt.json', receipt)


if __name__ == '__main__':
    main()
