#!/usr/bin/env python3
"""Rebuild the UEFI live system twice with a persistent native GNU SDK."""
import argparse
import filecmp
import hashlib
from pathlib import Path
import shutil
import subprocess
import tempfile

from devkit.gcc14 import binutils, package
from devkit.stage import initialize_metadata
from exfat_test_image import check_clean_image
from gcc14_smoke import ROOT, PORTS, packages
from git_https_smoke import devices, shell
from git_selfhost_smoke import (pins, sync_disks, verify_checkouts, verify_refresh_image)
from install_devkit_https import read_disk
from native_system_smoke import boot as desktop
from selfhost_smoke import command, run_guest, usb_session

TOOLS = ROOT / 'tools'


def stage(args, disk):
    with tempfile.TemporaryDirectory() as temp:
        dest = Path(temp) / 'sdk'
        package(args.rebuild, dest)
        binutils(args.binutils, dest)
        port = dest / 'port'
        port.mkdir()
        for name in ('check.sh', 'verify.sh', 'probe.c', 'probe.cc', 'hosted.cc', 'modern.cc'):
            shutil.copyfile(PORTS / 'gcc14' / name, port / name)
        for file in (PORTS / 'gcc/driver.c', TOOLS / 'developer/limits.c',
                     TOOLS / 'developer/gcc-install.sh'):
            shutil.copyfile(file, port / file.name)
        generate = ['python3', '-B', TOOLS / 'mk_exfat_image.py', disk,
                    '--work-disk-1536m', '--sdk=' + str(dest)]
        if args.tools:
            local = Path(temp) / 'local'
            with read_disk(args.tools) as source:
                names = [name for name, _ in source.entries(source.read('local/receipts'))]
            if not names or any(not n.isascii() or not n.isalnum() for n in names):
                raise ValueError('invalid package list')
            packages(args.tools, local, names)
            generate.append('--local=' + str(local))
        subprocess.run(generate, check=True)
    initialize_metadata(disk, mount='/out', executable_prefixes=('/out/local/bin/', '/out/local/libexec/'))
    print(check_clean_image(disk), flush=True)


def generation(args, image, disk, logs, commits, number, bootstrap=False):
    def build(qmp, wait, serial, evidence, output):
        usb_session(output, image)
        if number:
            for marker in (b'srvros: native GCC 14 kernel', b'init: guest-built GCC system',
                           b'init: startup complete'):
                if marker not in output:
                    raise RuntimeError('missing ' + repr(marker))
        command(serial, wait, 'mount exfat virtio0 /out', b'type=exfat mode=rw', 600)
        if bootstrap and b'exfat: mounted /out from virtio0 files=0 ' not in output:
            raise RuntimeError('expected an empty bootstrap volume')
        run = shell(wait, serial, output)
        run('export PATH=/fat/bin:/')
        if number or not bootstrap:
            run('cd /out/sdk')
        if not number:
            if not bootstrap:
                run('sh port/gcc-install.sh', 'GCC_DISK_READY', timeout=600)
            run('dhcp', 'dhcp: 10.0.2.15')
            run('export revision=' + commits[''])
            run('git clone --revision=$revision https://github.com/PaulMDemers/SrvrOS.git /out/os',
                timeout=14400)
            run('sh /out/os/tools/selfhost/native/fetch.sh single', 'NATIVE_FETCH_READY', timeout=28800)
            if bootstrap:
                report = run('sh /out/os/tools/selfhost/native/gcc-bootstrap.sh',
                             'GCC_BOOTSTRAP_READY', timeout=86400)
                if any(b'clang++' in line for line in report):
                    raise RuntimeError('unexpected Clang command')
                for marker in ('SrvrOS cc (TinyCC 0.9.27) x86_64-srvros', 'GCC_LINKED_cc1plus', 'checked gcc 4.2.4',
                               'GCC_PREREQUISITES_READY', 'GCC42_BOOTSTRAP_READY',
                               'GCC_RELEASE_VERIFIED 4.9.4', 'GCC49_GENERATORS_OK', 'GCC49_LINKED_cc1',
                               'GCC49_LINKED_cc1plus', 'GCC49_BOOTSTRAP_READY', 'GCC_RELEASE_VERIFIED 14.4.0',
                               'GCC_RUNTIME_READY', 'GCC14_CONFIGURED', 'GCC14_LINKER_OK',
                               'GCC14_UNWIND_BUILT', 'GCC14_STDCXX_BUILT', 'GCC14_REBUILD_CONFIGURED',
                               'GCC14_REBUILD_OK', 'GCC_DISK_READY'):
                    if marker.encode() not in report:
                        raise RuntimeError('missing ' + marker)
                for marker in (b'GCC14_GENERATORS_OK', b'GCC14_LINKED_cc1',
                               b'GCC14_LINKED_cc1plus', b'GCC14_NATIVE_OK'):
                    if report.count(marker) != 2:
                        raise RuntimeError('expected both compiler stages for ' + repr(marker))
                run('cd /out/sdk')
        else:
            run('stage2/gcc -o limits port/limits.c', timeout=600)
            run('./limits', 'GCC_FILE_128M_PLUS_OK', timeout=1200)
            run('git --version', 'git version 2.56.1.srvros')
            run('curl -q --version')
            run('srvapp inspect /fat/apps/Sketch.app')
            run('cc -o /fat/tmp/tcc-test /out/ports/srvros/gcc/probe.c')
            run('/fat/tmp/tcc-test', 'GCC_NATIVE_42')
        run('sh port/verify.sh', 'GCC14_REBUILD_OK', timeout=1800)
        if number == 2 and args.tools:
            # The package manager itself isn't owned by any package receipt.
            # Compile it against the catalog from this checkout.
            run('cd /out/os')
            run('export inc=-I/out/ports/srvros/portkit')
            run('export buildcc=/out/sdk/stage2/gcc')
            run('export manager=/out/local/bin/srvrports')
            run('$buildcc $inc -Ikernel/include -o $manager tools/portkit/srvrports.c kernel/src/sha256.c',
                timeout=600)
            run('$manager list')
        if number < 2:
            run('sh /out/os/tools/selfhost/native/prepare.sh single gcc', timeout=3600)
            start = len(output)
            run('sh /build/sdk/gcc.sh', 'GCC_SYSTEM_READY', timeout=43200)
            compiled = bytes(output[start:])
            if b'GCC_KERNEL_READY ' not in compiled or b' /fat/bin/cc ' in compiled:
                raise RuntimeError('wrong system compiler')
            if number == 1:
                # This private replay disk still holds the first export.
                # Its checked copy is the current read-only boot medium.
                run('rm /out/srvros.img', timeout=600)
            run('/build/sdk/system/mkiso export-usb', timeout=2400)
            run('cp /build/sdk/system/selector.efi /out/sdk/selector.efi')
        serial.sendall(b'exit\n')
        wait(b'srv> ', 60)
        if number == 2:
            desktop(qmp, wait, serial, evidence, output, gcc=True)
        sync_disks(serial, wait, ['/out'])

    logs.mkdir()
    flags = devices(disk, args.kvm)
    if number:
        # Retain the disk and firmware but disconnect the network after cloning.
        i = flags.index('-netdev')
        flags[i:i+4] = ['-nic', 'none']
    with tempfile.TemporaryDirectory() as tmp:
        run_guest('qemu-system-x86_64', None, logs, Path(tmp), image.resolve(), build,
                  '4096M', usb_boot=True, extra_devices=flags)
    print(check_clean_image(disk), flush=True)
    if not number:
        verify_checkouts(disk, disk, commits)
    if number < 2:
        out = logs / 'srvros.img'
        with read_disk(disk) as fs:
            out.write_bytes(fs.read('srvros.img'))
            loader = fs.read('sdk/selector.efi')
            if not loader.startswith(b'MZ') or b'developer: consumed trial' not in loader:
                raise RuntimeError('missing developer selector')
            (logs / 'selector.efi').write_bytes(loader)
        verify_refresh_image(out, (logs / 'serial.log').read_bytes(), gcc=True)
        print('GCC image', number+1, hashlib.sha256(out.read_bytes()).hexdigest(), flush=True)
        return out


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('image', type=Path, help='live SrvrOS USB image')
    parser.add_argument('rebuild', type=Path, help='verified gcc14_smoke --rebuild directory')
    parser.add_argument('binutils', type=Path, help='trusted Binutils 2.45.1 native work.exfat')
    parser.add_argument('evidence', type=Path)
    parser.add_argument('--tools', type=Path, help='also install receipt-checked developer tools')
    parser.add_argument('--kvm', action='store_true')
    parser.add_argument('--stage-only', action='store_true')
    args = parser.parse_args()
    base = args.evidence.resolve()
    base.mkdir(parents=True)
    disk = base / 'work.exfat'
    stage(args, disk)
    if not args.stage_only:
        image = args.image
        commits = pins()
        for number in range(3):
            image = generation(args, image, disk, base / ('boot%d' % number), commits, number)
        for name in ('srvros.img', 'selector.efi'):
            if not filecmp.cmp(base / 'boot0' / name, base / 'boot1' / name, shallow=False):
                raise RuntimeError('offline rebuild differs: ' + name)
        print('Byte-identical UEFI images and developer selectors', flush=True)


if __name__ == '__main__':
    main()
