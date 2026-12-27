#!/usr/bin/env python3
"""Run the bundled npm CLI on a disposable Linux-readable ext2 workspace."""
import argparse
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

from node_linux_apps import App, guest, npm_programs, pack_npm, read_until, stage_npm


def monitor(serial, command, expected=b''):
    serial.sendall((command + '\n').encode())
    # The line editor redraws a prompt after CR for every typed character.
    # Only the prompt after a completed line marks command completion.
    reply = read_until(serial, b'\nsrv> ', 60)
    print(command, reply.decode(errors='replace').split('\n', 1)[-1].strip(), flush=True)
    if b'\nsrv> ' not in reply or expected not in reply or b': failed' in reply:
        raise RuntimeError(f'{command} failed')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('iso', 'build', 'apps', 'npm', 'sh', 'env'):
        parser.add_argument('--' + name, type=Path, required=True)
    parser.add_argument('--qemu', default=os.environ.get('QEMU', 'qemu-system-x86_64'))
    parser.add_argument('--kvm', action='store_true')
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(dir=args.build) as tmp:
        root = Path(tmp)
        npm = stage_npm(args.npm, root)
        # Install the complete upstream CLI from the pinned npm distribution.
        # npm creates the executable links and runs all scripts in the guest.
        repo = Path(shutil.copytree(args.apps / 'repo', root / 'repo'))
        (repo / 'semver.tgz').write_bytes(pack_npm(args.npm / 'node_modules/semver'))
        disk = root / 'apps.exfat'
        workspace = root / 'work.ext2'
        subprocess.run([sys.executable, 'tools/mk_exfat_image.py', disk, '--node-npm',
                        *npm_programs(args), f'shebang={args.build}/shebang',
                        f'links.js={args.apps}/links.js', f'links={args.build}/links',
                        f'--bundle={npm}'], check=True)
        subprocess.run(['mke2fs', '-q', '-F', '-t', 'ext2', '-b', '1024', '-g', '4096',
                        '-d', repo, workspace, '32M'], check=True)
        with guest(args, disk, memory='1024M', virtio_disk=True, workspace=workspace) as (serial, _):
            monitor(serial, 'mount -w ext2 virtio1 /vol', b'type=ext2 mode=rw')
            App(serial, '', program='shebang').finish(0,
                'shebang nested argv, permissions, limits, shell and rollback verified',
                'shebang execve and env -S preserved pid')
            App(serial, '', program='links').finish(0, 'link and inotify ABI verified')
            App(serial, 'links.js').finish(0, 'Node file aliases verified')
            App(serial, '-C /vol install --offline --no-audit --no-fund --no-progress --foreground-scripts',
                program='npm').finish(0, 'workspace postinstall verified', timeout=600)
            App(serial, '-i minor 2.4.1', program='/vol/node_modules/.bin/semver').finish(0, '2.5.0')
            App(serial, '-C /vol run report --workspace=@market/report --offline --no-progress -- "west branch"',
                program='npm').finish(0, 'workspace sales total 1167', 'semver child verified',
                                      'workspace postreport verified', timeout=480)
            # A failed pre-hook must stop the sequence and reach npm's caller.
            App(serial, '-C /vol run publish-check --workspace=@market/report --offline --no-progress',
                program='npm').finish(17, 'workspace prepublish-check rejected', timeout=480)
            monitor(serial, 'sync', b'sync: complete')
            monitor(serial, 'unmount /vol')
            monitor(serial, 'mount ext2 virtio1 /vol', b'type=ext2 mode=ro')
            App(serial, '/vol/verify.js').finish(0, 'workspace links and snapshot verified')
            monitor(serial, 'unmount /vol')
        subprocess.run(['e2fsck', '-fn', workspace], check=True)
        report = subprocess.check_output(['debugfs', '-R', 'cat /snapshot.json', workspace])
        if json.loads(report) != {'lines': 2, 'cents': 1167}:
            raise RuntimeError('snapshot on disk differs from guest report')
        print('Linux verified workspace snapshot')


if __name__ == '__main__':
    main()
