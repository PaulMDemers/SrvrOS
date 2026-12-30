"""Prepare the GCC SDK and Clang jobs in the running SrvrOS guest."""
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
    # Bootstrap owns this newly created SDK directory. Free the disposable
    # package build tree before allocating the compiler object directories.
    PORT.mkdir()
    shutil.rmtree('/out/sdk/prerequisites')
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
    copy(PORTS / 'clang/math.hpp', SDK / 'math.hpp')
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
    # Compile the system ABI with Clang, including the C++ allocation and TLS
    # helpers missing from the small live C library. TinyCC handles assembly.
    lib = OS / 'userspace/lib'
    flags = ['-triple', 'x86_64-unknown-none', '-nostdsysteminc', '-nobuiltininc',
             '-mrelocation-model', 'static', '-emit-obj', '-O1', '-ffreestanding',
             '-ffunction-sections', '-fdata-sections', '-fgnuc-version=4.2.1',
             '-isystem', 'sdk/builtin', '-Isdk/include', '-w']
    for name, extra in [('c', ['-x', 'c', '-std=gnu11']),
                        ('cc', ['-x', 'c++', '-std=gnu++20', '-fno-rtti', '-fno-use-cxa-atexit'])]:
        Path(name + '.args').write_text('\n'.join(flags + extra) + '\n')
    steps = ['set -e', 'chmod +x sdk/bin/clang++',
             'cc -Isdk/include -c -o sdk/lib/crt0.o ' + str(lib / 'crt0.S')]
    jobs = []
    for src in sorted((lib / 'src').iterdir()):
        if src.suffix in ('.cc', '.c'):
            jobs.append(f'{src.name}.o {src.suffix[1:]}.args {src}')
        elif src.suffix == '.S':
            steps += [f'cc -Isdk/include -c -o {src.name}.o {src}',
                      f'ar rcS sdk/lib/libsrvros.a {src.name}.o']
    if not jobs:
        raise ValueError('missing libc inputs')
    for i in range(0, len(jobs), 6):
        batch = jobs[i:i+6]
        Path(f'lib{i}.list').write_text('\n'.join(batch) + '\n')
        steps.append(f'sdk/bin/clang++ --batch lib{i}.list')
        steps.append('ar rcS sdk/lib/libsrvros.a ' + ' '.join(job.split()[0] for job in batch))
    steps.extend(['ar s sdk/lib/libsrvros.a', 'echo GCC_RUNTIME_READY'])
    Path('runtime.sh').write_text('\n'.join(steps) + '\n')


if __name__ == '__main__':
    if sys.argv[1:] == ['verify']:
        verify()
    elif sys.argv[1:] == ['stage']:
        prepare()
        runtime()
    else:
        raise SystemExit('expected verify or stage')
