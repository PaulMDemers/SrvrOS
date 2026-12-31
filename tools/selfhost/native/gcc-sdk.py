"""Prepare the GCC SDK and native runtime jobs in the running SrvrOS guest."""
from pathlib import Path
from _sha512 import sha512
import shutil
import sys

OS = Path('../os')
PORTS = Path('../ports/srvros')
GCC = PORTS / 'gcc14'
LOCAL = Path('../local')
SDK = Path('sdk')
PORT = Path('port')


def verify():
    sys.path.insert(0, str(GCC))
    from target import SHA512, VERSION
    digest = sha512()
    with Path('gcc-' + VERSION + '.tar.xz').open('rb') as src:
        for block in iter(lambda: src.read(65536), b''):
            digest.update(block)
    if digest.hexdigest() != SHA512:
        raise ValueError('GCC release SHA-512 mismatch')
    print('GCC_RELEASE_VERIFIED', VERSION)


def copy(src, dst):
    dst.parent.mkdir(parents=True, exist_ok=True)
    if dst.exists():
        raise ValueError('duplicate SDK input ' + str(dst))
    shutil.copyfile(src, dst)


def prepare():
    PORT.mkdir()
    for src in GCC.iterdir():
        if src.suffix in ('.sh', '.h', '.hpp', '.c', '.cc', '.conf') or src.name in (
                'configure.py', 'recognizer.py', 'stdcxx.py', 'target.py'):
            copy(src, PORT / src.name)
    for name in ('config.h', 'scripts.h', 'srvros.patch', 'sources', 'live.c'):
        copy(PORTS / 'binutils' / name, PORT / name)
    for name in ('posix_alloc.c', 'posix_stdio.c', 'posix_wchar.c', 'stdio_float.h'):
        copy(OS / 'userspace/lib/src' / name, PORT / name)
    for name in ('lock.h', 'heap.inc'):
        copy(OS / 'tools/devkit' / name, PORT / ('devkit_' + name))
    for name in ('limits.c', 'gcc-install.sh'):
        copy(OS / 'tools/developer' / name, PORT / name)
    for name in ('va_list.c', 'libtcc1.c'):
        copy(Path('tinycc/lib') / name, PORT / name)
    copy(PORTS / 'gcc/driver.c', PORT / 'driver.c')
    copy(PORTS / 'gcc/support.c', PORT / 'cxx.c')
    copy(OS / 'userspace/app.ld', SDK / 'lib/app.ld')
    for root in (OS / 'shared/include', OS / 'userspace/lib/include'):
        for src in root.rglob('*.h'):
            if src.relative_to(root).as_posix() == "srvros/desk_render.h":
                continue
            copy(src, SDK / 'include' / src.relative_to(root))
    copy(OS / 'userspace/widgets/include/srvros/desk_render.h', SDK / 'include/srvros/desk_render.h')
    # srvrports check verified these receipts against the catalog and files.
    for package in ('binutils', 'python3', 'awk', 'zlib', 'gmp', 'mpfr', 'mpc'):
        receipt = (LOCAL / 'receipts' / package).read_text().splitlines()
        for record in receipt[1:]:
            _, name = record.split('  ')
            if Path(name).is_absolute() or '..' in Path(name).parts:
                raise ValueError('unsafe install path')
            copy(LOCAL / name, SDK / name)


def runtime():
    # All commands run below the SDK root, in the private bridge directory.
    lib = Path('../../os/userspace/lib')
    flags = ['-quiet', '-w', '-nostdinc', '-O1', '-ffreestanding',
             '-fno-stack-protector', '-ffunction-sections', '-fdata-sections',
             '-isystem', 'include', '-isystem', '../sdk/include']
    for name, compiler, extra in [('c', './cc1', ['-std=gnu11', '-include', '../port/gcc49.h']),
                                  ('cc', './cc1plus', ['-std=gnu++11', '-fno-rtti',
                                                       '-fno-exceptions', '-fno-use-cxa-atexit'])]:
        Path('bridge/lib-' + name + '.args').write_text(
            '\n'.join([compiler] + flags + extra) + '\n')
    steps = ['set -e', 'cd /out/sdk/bridge',
             'cc -I../sdk/include -c -o ../sdk/lib/crt0.o ' + str(lib / 'crt0.S')]
    objects = []
    for src in sorted((OS / 'userspace/lib/src').iterdir()):
        if src.suffix not in ('.cc', '.c', '.S'):
            continue
        path = lib / 'src' / src.name
        obj = src.name + '.o'
        if src.suffix == '.S':
            steps.append(f'cc -I../sdk/include -c -o {obj} {path}')
        else:
            steps.append(f'./native lib-{src.suffix[1:]}.args {path} {obj}')
        objects.append(obj)
    if 'cxx_alloc.cc.o' not in objects or 'cxx_runtime.cc.o' not in objects:
        raise ValueError('missing C++ runtime sources')
    for i in range(0, len(objects), 5):
        steps.append('ar rcS ../sdk/lib/libsrvros.a ' + ' '.join(objects[i:i+5]))
    steps.extend(['ar s ../sdk/lib/libsrvros.a', 'echo GCC_RUNTIME_READY'])
    Path('runtime.sh').write_text('\n'.join(steps) + '\n')


def prune():
    # Bound peak VFS and exFAT usage before extracting the larger release.
    keep = {'cc1', 'cc1plus', 'native', 'cxx', 'include', 'tree.cc', 'list.cc'}
    for name in keep:
        if not (Path('bridge') / name).exists():
            raise ValueError('incomplete GCC bridge')
    for path in list(Path('bridge').iterdir()):
        if path.name not in keep:
            if path.is_dir():
                shutil.rmtree(path)
            else:
                path.unlink()
    shutil.rmtree('gcc49')


if __name__ == '__main__':
    if sys.argv[1:] == ['verify']:
        verify()
    elif sys.argv[1:] == ['stage']:
        prepare()
    elif sys.argv[1:] == ['runtime']:
        shutil.rmtree('prerequisites')
        runtime()
    elif sys.argv[1:] == ['prune']:
        prune()
    else:
        raise SystemExit('expected stage, runtime, prune or verify')
