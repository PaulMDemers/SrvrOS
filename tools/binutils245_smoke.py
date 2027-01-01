#!/usr/bin/env python3
"""Build native x86-64 as and ld with the guest-built GCC 14.4 compiler."""
import argparse
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

from devkit.gcc14 import package
from exfat_test_image import check_clean_image
from gcc14_smoke import ROOT, PORTS, boot, command, shell, sync_disks


def test(qmp, wait, serial, evidence, output):
    command(serial, wait, 'mount exfat virtio0 /out', b'type=exfat mode=rw', 420)
    run = shell(wait, serial, output)
    run('cd /out/sdk')
    for name in ('stage2/gcc', 'stage2/cc1', 'sdk/bin/gas', 'sdk/bin/gld'):
        run('chmod +x ' + name)
    run('sh newbfd/build.sh', 'BINUTILS245_READY', timeout=14400)
    run('cd newbfd')
    run('../stage2/gcc -S -o probe.s libiberty/ffs.c')
    run('bin/gas --64 -o probe.o probe.s')
    run('bin/gld -r -o combined.o probe.o')
    run('bin/gld @gas.rsp', timeout=600)
    run('chmod +x bin/gas')
    lines = run('bin/gas --version')
    if not any(b'GNU assembler (GNU Binutils) 2.45.1' in line for line in lines):
        raise RuntimeError('unexpected assembler version')
    run('bin/gld --version', 'GNU ld (GNU Binutils) 2.45.1')
    serial.sendall(b'exit\n')
    wait(b'srv> ', 60)
    sync_disks(serial, wait, ['/out'])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('image', type=Path)
    parser.add_argument('rebuild', type=Path)
    parser.add_argument('archive', type=Path)
    parser.add_argument('evidence', type=Path)
    parser.add_argument('--stage-only', action='store_true')
    parser.add_argument('--kvm', action='store_true')
    args = parser.parse_args()
    out = args.evidence.resolve()
    out.mkdir(parents=True)
    disk = out / 'work.exfat'
    with tempfile.TemporaryDirectory() as tmp:
        sdk = Path(tmp) / 'sdk'
        package(args.rebuild, sdk)
        bfd = sdk / 'newbfd'
        subprocess.run([sys.executable, '-B', PORTS / 'binutils245/stage.py', args.archive, bfd], check=True)
        for src, dest in [('ports/srvros/gcc14/heap.c', 'heap.c'),
                          ('userspace/lib/src/posix_alloc.c', 'posix_alloc.c'),
                          ('tools/devkit/heap.inc', 'devkit_heap.inc'),
                          ('tools/devkit/lock.h', 'devkit_lock.h')]:
            shutil.copyfile(ROOT / src, bfd / dest)
        subprocess.run([sys.executable, '-B', ROOT / 'tools/mk_exfat_image.py', disk,
                        '--work-disk-1536m', '--sdk=' + str(sdk)], check=True)
    if not args.stage_only:
        boot(args.image, disk, out / 'build', args.kvm, test)
        print(check_clean_image(disk))


if __name__ == '__main__':
    main()
