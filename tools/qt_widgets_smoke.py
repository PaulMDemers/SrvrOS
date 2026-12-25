#!/usr/bin/env python3
"""Run Linux Qt Widgets against the SrvrOS bridge and a test desktop."""
import argparse
import os
from pathlib import Path
import shlex
import signal
import subprocess
import tempfile

from PIL import Image, ImageChops

ROOT = Path(__file__).resolve().parents[1]
WAYLAND = ROOT / 'build/wayland'
OUT = ROOT / 'build/review/qt-widgets'


def build(work, prefix):
    include = prefix / 'include/x86_64-linux-gnu/qt6'
    lib = prefix / 'lib/x86_64-linux-gnu'
    plugins = lib / 'qt6/plugins'
    if not (plugins / 'platforms/libqwayland.so').is_file():
        raise SystemExit(f'Expected the Qt 6 Wayland plugin under {plugins}')
    subprocess.run(['g++', '-std=c++17', '-fPIC', '-Wall', '-Werror', f'-I{prefix}/include',
                    f'-I{include}', *(f'-I{include}/{m}' for m in ('QtWidgets', 'QtGui', 'QtCore')),
                    ROOT / 'userspace/qt/hello.cpp', f'-L{lib}', f'-Wl,-rpath-link,{lib}',
                    '-lQt6Widgets', '-lQt6Gui', '-lQt6Core', '-o', work / 'hello'], check=True)
    subprocess.run(['gcc', '-D_GNU_SOURCE', '-Wall', '-Werror', f'-I{WAYLAND}/include',
                    '-idirafter', ROOT / 'build/sysroot/srvros/include',
                    ROOT / 'userspace/wayland/bridge.c', ROOT / 'tools/test_qt_desktop.c',
                    *(WAYLAND / 'protocol' / f'{ext}.c' for ext in ('xdg', 'cursor', 'tablet')),
                    '-l:libwayland-server.so.0', '-o', work / 'bridge'], check=True)
    # The bridge passes an explicit environment. Keep Linux library paths
    # and Wayland tracing confined to this fixture's child process.
    wrapper = work / 'start'
    wrapper.write_text('#!/bin/sh\nexec ' + shlex.join([
        'env', f'LD_LIBRARY_PATH={lib}', f'QT_PLUGIN_PATH={plugins}',
        'QT_QPA_PLATFORM=wayland', 'QT_STYLE_OVERRIDE=Fusion',
        'QT_WAYLAND_DISABLE_WINDOWDECORATION=1', 'QT_WAYLAND_SHELL_INTEGRATION=xdg-shell',
        'WAYLAND_DEBUG=client', str(work / 'hello')]) + '\n')
    wrapper.chmod(0o700)


def check_runtime(work):
    def launch(program, parent=work):
        return subprocess.run([work / 'bridge', program], cwd=work, timeout=5,
                              env={'TMPDIR': str(parent), 'PATH': os.defpath},
                              stdout=subprocess.PIPE, stderr=subprocess.STDOUT)

    probe = work / 'probe'
    probe.write_text('#!/bin/sh\necho "$TMPDIR" > observed\necho "$XDG_RUNTIME_DIR" >> observed\n')
    probe.chmod(0o700)
    if launch(probe, work / 'missing').returncode != 1 or (work / 'observed').exists():
        raise RuntimeError('Bridge started without a private runtime')
    if launch(work / 'no-client').returncode != 1 or any(work.glob('wl-run-*')):
        raise RuntimeError('Runtime leaked on spawn failure')
    paths = set()
    for _ in range(2):
        if launch(probe).returncode:
            raise RuntimeError('Runtime probe failed')
        tmp, runtime = (work / 'observed').read_text().splitlines()
        if (tmp != runtime or Path(runtime).parent != work or Path(runtime).exists()
                or runtime in paths):
            raise RuntimeError('Expected an isolated, retired runtime directory')
        paths.add(runtime)

    # Do not remove a different directory installed at the original path.
    probe.write_text('#!/bin/sh\nmv "$TMPDIR" moved && mkdir "$TMPDIR"\n')
    result = launch(probe)
    replacements = list(work.glob('wl-run-*'))
    if (result.returncode != 1 or b'private runtime cleanup failed' not in result.stdout
            or len(replacements) != 1 or not (work / 'moved').is_dir()):
        raise RuntimeError('Bridge removed a replacement directory')
    replacements[0].rmdir()
    (work / 'moved').rmdir()

    # A client leaving files behind must fail cleanup without recursive removal.
    probe.write_text('#!/bin/sh\necho retained > "$XDG_RUNTIME_DIR/marker"\n')
    result = launch(probe)
    markers = list(work.glob('wl-run-*/marker'))
    if (result.returncode != 1 or b'private runtime cleanup failed' not in result.stdout
            or len(markers) != 1 or markers[0].read_text() != 'retained\n'):
        raise RuntimeError('Unsafe cleanup of nonempty runtime directory')
    markers[0].unlink()
    markers[0].parent.rmdir()


def run(work):
    log = OUT / 'protocol.log'
    with log.open('wb') as output:
        process = subprocess.Popen([work / 'bridge', work / 'start'], cwd=work,
                                   env={'TMPDIR': str(work), 'PATH': os.defpath},
                                   stdout=output, stderr=subprocess.STDOUT, start_new_session=True)
        try:
            status = process.wait(timeout=15)
        except subprocess.TimeoutExpired:
            os.killpg(process.pid, signal.SIGKILL)
            process.wait()
            raise RuntimeError(f'Qt did not finish, see {log}') from None
    trace = log.read_text(errors='replace')
    required = ('qt: title Hello, qt', 'wayland: child reaped status=0', '.set_shape(',
                '.set_opaque_region(', '.set_window_geometry(', '.ack_configure(',
                '.name("SRV-1")', '.description("SrvrOS desktop")', '.scale(1)',
                '.mode(3, 1280, 800, 0)', '.mode(3, 1440, 900, 0)', '.enter(wl_output')
    output = [line for line in trace.splitlines() if ' wl_output#' in line]
    if (sum('.done(' in line for line in output) != 2
            or sum('.name(' in line for line in output) != 1
            or not any('.release(' in line for line in output)):
        raise RuntimeError(f'Incomplete output update or release, see {log}')
    if (status or '.error(' in trace or any(marker not in trace for marker in required)
            or 'creating placeholder screen' in trace or 'wrong permissions' in trace
            or any(work.glob('wl-run-*'))):
        raise RuntimeError(f'Qt protocol check failed, see {log}')

    def picture(name, size):
        raw = (work / f'{name}.rgb').read_bytes()
        image = Image.frombytes('RGB', size, raw, 'raw', 'BGRX')
        if image.getcolors(31) is not None or image.getbbox() != (0, 0, *size):
            raise RuntimeError(f'Incomplete Qt frame in {name}')
        image.save(OUT / f'{name}.png')
        return image

    initial = picture('initial', (480, 320))
    edited = picture('edited', (480, 320))
    picture('resized', (640, 400))
    # Compare the greeting only, excluding the caret, text field and button.
    delta = ImageChops.difference(initial, edited).crop((36, 45, 440, 110))
    if sum(delta.convert("L").histogram()[1:]) < 150:
        raise RuntimeError('Click did not repaint the greeting')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--qt-prefix', type=Path, default=Path('/usr'),
                        help='Ubuntu Qt 6 installation prefix')
    args = parser.parse_args()
    OUT.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix='qt-widgets-') as directory:
        work = Path(directory)
        build(work, args.qt_prefix.resolve())
        check_runtime(work)
        run(work)
    print(f'Linux Qt Widgets bridge smoke passed. Frames and protocol log in {OUT}')


if __name__ == '__main__':
    main()
