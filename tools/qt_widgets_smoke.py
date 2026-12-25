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
        'env', f'LD_LIBRARY_PATH={lib}', f'QT_PLUGIN_PATH={plugins}', f'TMPDIR={work}',
        f'XDG_RUNTIME_DIR={work}', 'QT_QPA_PLATFORM=wayland', 'QT_STYLE_OVERRIDE=Fusion',
        'QT_WAYLAND_DISABLE_WINDOWDECORATION=1', 'QT_WAYLAND_SHELL_INTEGRATION=xdg-shell',
        'WAYLAND_DEBUG=client', str(work / 'hello')]) + '\n')
    wrapper.chmod(0o700)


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
                '.set_opaque_region(', '.set_window_geometry(', '.ack_configure(')
    if status or '.error(' in trace or any(marker not in trace for marker in required):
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
        run(work)
    print(f'Linux Qt Widgets bridge smoke passed. Frames and protocol log in {OUT}')


if __name__ == '__main__':
    main()
