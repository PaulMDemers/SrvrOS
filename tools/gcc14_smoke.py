#!/usr/bin/env python3
"""Build GCC from GNU sources using the SrvrOS Clang seed and native tools."""
import argparse
import hashlib
import io
from pathlib import Path
import shutil
import subprocess
import sys
import tarfile
import tempfile

from exfat_test_image import check_clean_image
from git_https_smoke import shell
from git_selfhost_smoke import sync_disks
from install_devkit_https import read_disk
from selfhost_smoke import command, ovmf_args, run_guest

ROOT = Path(__file__).resolve().parents[1]
PORTS = ROOT / 'ports/srvros'
PORT = PORTS / 'gcc14'


def packages(disk, dest, names):
    """Copy only the checked packages from a trusted SrvrOS developer disk."""
    with read_disk(disk) as source:
        for name in names:
            receipt = source.read('local/receipts/' + name)
            header, *lines = receipt.decode('ascii').splitlines()
            if header.split()[0] != name or not lines:
                raise ValueError('invalid receipt for ' + name)
            for line in lines:
                expected, path = line.split('  ')
                if Path(path).is_absolute() or '..' in Path(path).parts:
                    raise ValueError('invalid path in ' + name)
                data = source.read('local/' + path)
                if hashlib.sha256(data).hexdigest() != expected:
                    raise ValueError('invalid digest for ' + path)
                output = dest / path
                output.parent.mkdir(parents=True, exist_ok=True)
                with output.open('xb') as stream:
                    stream.write(data)
            (dest / 'receipts').mkdir(exist_ok=True)
            (dest / 'receipts' / name).write_bytes(receipt)


def stage_sdk(base, tools, math):
    sysroot = ROOT / 'build/sysroot/srvros'
    clang = ROOT / 'build/clang'
    llvm = clang / 'usr/lib/llvm-14'
    sdk = base / 'sdk'
    shutil.copytree(sysroot / 'include', sdk / 'include')
    packages(tools, sdk, ['binutils', 'python3', 'awk', 'zlib'])
    packages(math, sdk, ['gmp', 'mpfr', 'mpc'])
    for name in ['app.ld', 'crt0.o', 'libsrvros.a']:
        shutil.copyfile(sysroot / 'lib' / name, sdk / 'lib' / name)
    shutil.copyfile(clang / 'clang++', sdk / 'bin/clang++')
    shutil.copyfile(PORTS / 'clang/math.hpp', sdk / 'math.hpp')
    shutil.copytree(llvm / 'include/c++/v1', sdk / 'cxx')
    shutil.copytree(llvm / 'lib/clang/14.0.6/include', sdk / 'builtin')
    for path in (clang / 'usr/share/doc').glob('*/copyright'):
        shutil.copyfile(path, sdk / 'licenses' / (path.parent.name + '.txt'))


def sources(dest, data, sha, prefix, names):
    if hashlib.sha256(data).hexdigest() != sha:
        raise ValueError('invalid archive for ' + prefix)
    wanted = {prefix + '/' + name: output for name, output in names.items()}
    with tarfile.open(fileobj=io.BytesIO(data), mode='r|bz2') as src:
        for entry in src:
            if entry.name not in wanted:
                continue
            target = dest / wanted.pop(entry.name)
            target.parent.mkdir(parents=True, exist_ok=True)
            if not entry.isfile():
                raise ValueError(entry.name)
            with src.extractfile(entry) as reader, target.open('xb') as writer:
                shutil.copyfileobj(reader, writer)
    if wanted:
        raise ValueError('archive missing ' + str(sorted(wanted)))


def stage_linker(base, tools, archive=None):
    if archive:
        data = archive.read_bytes()
    else:
        with read_disk(tools) as disk:
            data = disk.read('distfiles/binutils-2.24.tar.bz2')
    files = (PORTS / 'binutils/live.files').read_text().splitlines()
    sources(base / 'bfd', data, 'e5e8c5be9664e7f7f96e0d09919110ab5ad597794f5b1809871177a0f0f14137',
            'binutils-2.24', {name: name for name in files})


def stage_recipe(base, rebuild=False):
    dest = base / 'port'
    dest.mkdir(exist_ok=True)
    for name in ['start.sh', 'linker.sh', 'heap.c', 'driver.sh', 'check.sh', 'probe.c', 'probe.cc',
                 'compat.hpp', 'support.c', 'calendar.h', 'recognizer.py', 'configure.py', 'target.py', 'target.conf']:
        shutil.copyfile(PORT / name, dest / name)
    if rebuild:
        shutil.copyfile(ROOT / 'userspace/lib/src/posix_wchar.c', dest / 'posix_wchar.c')
        # These C linkage and wide I/O declarations must match the staged
        # libc sources even if the retained Clang seed predates the rebuild.
        for name in ['wchar.h', 'netdb.h', 'sys/ioctl.h', 'sys/uio.h', 'utime.h']:
            shutil.copyfile(ROOT / 'userspace/lib/include' / name, base / 'sdk/include' / name)
        for name in ['rebuild.sh', 'native.c', 'cxx.conf', 'tsystem.h', 'hosted.h', 'hosted.c',
                     'stdcxx.py', 'std.sh', 'hosted.sh', 'verify.sh', 'hosted.cc', 'modern.cc']:
            shutil.copyfile(PORT / name, dest / name)
    for name in ['config.h', 'scripts.h', 'srvros.patch', 'sources', 'live.c']:
        shutil.copyfile(PORTS / 'binutils' / name, dest / name)
    for name in ['posix_alloc.c', 'posix_stdio.c', 'stdio_float.h']:
        shutil.copyfile(ROOT / 'userspace/lib/src' / name, dest / name)
    shutil.copyfile(ROOT / 'tools/devkit/lock.h', dest / 'devkit_lock.h')
    shutil.copyfile(ROOT / 'tools/devkit/heap.inc', dest / 'devkit_heap.inc')
    runtime = PORTS.parent / 'upstream/tinycc'
    shutil.copyfile(runtime / 'COPYING', dest / 'COPYING.tcc')
    sources(dest, (runtime / 'tcc-0.9.27.tar.bz2').read_bytes(),
            'de23af78fca90ce32dff2dd45b3432b2334740bb9bb7b05bf60fdbfc396ceb9c',
            'tcc-0.9.27', {'lib/va_list.c': 'va_list.c', 'lib/libtcc1.c': 'libtcc1.c'})
    shutil.copyfile(PORTS / 'gcc/driver.c', dest / 'driver.c')
    shutil.copyfile(PORTS / 'gcc/support.c', dest / 'cxx.c')


def boot(image, disk, logs, kvm, workflow):
    hardware = ['-accel', 'kvm'] if kvm else []
    hardware += [*ovmf_args(), '-drive', f'if=none,id=src,file={disk},format=raw',
                 '-device', 'virtio-blk-pci,drive=src,disable-legacy=on', '-nic', 'none']
    logs.mkdir()
    with tempfile.TemporaryDirectory() as tmp:
        run_guest('qemu-system-x86_64', None, logs, Path(tmp), image.resolve(), workflow,
                  '4096M', usb_boot=True, extra_devices=hardware)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('image', type=Path, help='bootable SrvrOS live SDK image')
    parser.add_argument('tools', type=Path, help='workspace with the native compiler prerequisites')
    parser.add_argument('archive', type=Path, help='gcc-14.4.0.tar.xz')
    parser.add_argument('out', type=Path)
    parser.add_argument('--math', type=Path, help='separate workspace with GMP, MPFR and MPC')
    parser.add_argument('--binutils', type=Path, help='override Binutils source archive on tools disk')
    parser.add_argument('--rebuild', action='store_true',
                        help='also build hosted GNU C++ and rebuild GCC with itself in this session')
    parser.add_argument('--kvm', action='store_true')
    parser.add_argument('--stage-only', action='store_true', help='prepare the disk for a manual guest session')
    args = parser.parse_args()
    out = args.out.resolve()
    out.mkdir(parents=True)
    disk = out / 'work.exfat'
    with tempfile.TemporaryDirectory(dir=out) as tmp:
        base = Path(tmp)
        stage_sdk(base, args.tools, args.math or args.tools)
        stage_recipe(base, args.rebuild)
        stage_linker(base, args.tools, args.binutils)
        extra = ['--hosted'] if args.rebuild else []
        subprocess.run([sys.executable, '-B', PORT / 'stage.py', *extra, args.archive, base / 'src'], check=True)
        subprocess.run([sys.executable, ROOT / 'tools/mk_exfat_image.py', disk,
                        '--work-disk-1536m', '--sdk=' + str(base)], check=True)
    if args.stage_only:
        print(check_clean_image(disk))
        print(disk)
        return
    for stage in ['build', 'reopen']:
        def test(qmp, wait, serial, evidence, output):
            command(serial, wait, 'mount exfat virtio0 /out', b'type=exfat mode=rw', 300)
            run = shell(wait, serial, output)
            if stage == 'build':
                markers = [b'GCC14_CONFIGURED', b'GCC14_LINKER_OK', b'GCC14_GENERATORS_OK',
                           b'GCC14_LINKED_cc1', b'GCC14_LINKED_cc1plus']
                lines = run('sh /out/sdk/port/start.sh', 'GCC14_NATIVE_OK', timeout=43200)
            else:
                markers = []
                run('cd /out/sdk/work')
                lines = run('sh ../port/check.sh', 'GCC14_NATIVE_OK', timeout=900)
            if args.rebuild:
                if stage == 'build':
                    markers += [b'GCC14_UNWIND_BUILT', b'GCC14_STDCXX_BUILT',
                                b'GCC14_REBUILD_CONFIGURED', b'GCC14_GENERATORS_OK',
                                b'GCC14_LINKED_cc1', b'GCC14_LINKED_cc1plus']
                    second = run('sh /out/sdk/port/rebuild.sh', 'GCC14_REBUILD_OK', timeout=86400)
                    for marker in [b'GCC14_GENERATORS_OK', b'GCC14_LINKED_cc1', b'GCC14_LINKED_cc1plus']:
                        if marker not in second:
                            raise RuntimeError('missing rebuild result ' + marker.decode())
                else:
                    second = run('sh /out/sdk/port/verify.sh', 'GCC14_REBUILD_OK', timeout=1800)
                for marker in ['RTTI', 'UNWIND', 'STREAMS', 'THREADS', 'WIDE', 'CXX23']:
                    if ('GCC14_' + marker + '_OK').encode() not in second:
                        raise RuntimeError('missing hosted C++ result ' + marker)
                lines += second
            for marker in markers + [b'SrvrOS gcc (GCC 14.4.0, GNU Binutils)',
                                     b'SrvrOS g++ (GCC 14.4.0, GNU Binutils)',
                                     b'GCC14_C_42', b'GCC14_CXX_42']:
                if marker not in lines:
                    raise RuntimeError('missing result ' + marker.decode())
            serial.sendall(b'exit\n')
            wait(b'srv> ', 60)
            sync_disks(serial, wait, ['/out'])
        boot(args.image, disk, out / stage, args.kvm, test)
        print(stage, 'passed', flush=True)
    print(check_clean_image(disk))
    print('GCC14_SELF_REBUILD_GUEST_OK' if args.rebuild else 'GCC14_GUEST_OK')


if __name__ == '__main__':
    main()
