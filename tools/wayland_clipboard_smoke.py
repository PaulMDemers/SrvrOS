#!/usr/bin/env python3
"""Pass snapshots between separate GTK and Qt processes on the Linux bridge fixture."""
import argparse
import os
from pathlib import Path
import shlex
import subprocess
import tempfile

from wayland_host import build_bridge, ROOT, WAYLAND


def build(work, gtk, qt):
    build_bridge(work)
    tools = ROOT / 'tools'
    includes = ['gtk-3.0', 'atk-1.0', 'gdk-pixbuf-2.0', 'pango-1.0', 'harfbuzz',
                'fribidi', 'freetype2', 'cairo', 'glib-2.0']
    subprocess.run(['gcc', '-Wall', '-Werror', *(f'-I{gtk}/include/{i}' for i in includes),
                    f'-I{gtk}/lib/x86_64-linux-gnu/glib-2.0/include', f'-I{WAYLAND}/include',
                    tools / 'test_clipboard_gtk.c', '-l:libgtk-3.so.0', '-l:libgdk-3.so.0',
                    '-l:libgdk_pixbuf-2.0.so.0', '-l:libglib-2.0.so.0', '-l:libgobject-2.0.so.0',
                    '-o', work / 'GTK'], check=True)
    include = qt / 'include/x86_64-linux-gnu/qt6'
    lib = qt / 'lib/x86_64-linux-gnu'
    subprocess.run(['g++', '-std=c++17', '-fPIC', '-Wall', '-Werror', f'-I{qt}/include',
                    f'-I{include}', *(f'-I{include}/{m}' for m in ('QtWidgets', 'QtGui', 'QtCore')),
                    tools / 'test_clipboard_qt.cpp', f'-L{lib}', f'-Wl,-rpath-link,{lib}',
                    '-lQt6Widgets', '-lQt6Gui', '-lQt6Core', '-o', work / 'Qt'], check=True)
    return {'GTK': ['GSETTINGS_BACKEND=memory', 'GTK_IM_MODULE=gtk-im-context-simple',
                    'GTK_THEME=Adwaita', 'NO_AT_BRIDGE=1', 'GDK_BACKEND=wayland'],
            'Qt': [f'LD_LIBRARY_PATH={lib}', f'QT_PLUGIN_PATH={lib}/qt6/plugins',
                   'QT_QPA_PLATFORM=wayland', 'QT_STYLE_OVERRIDE=Fusion',
                   'QT_WAYLAND_DISABLE_WINDOWDECORATION=1', 'QT_WAYLAND_SHELL_INTEGRATION=xdg-shell']}


def run(work, env, toolkit, mode):
    start = work / 'start'
    start.write_text('#!/bin/sh\nexec ' + shlex.join([
        '/usr/bin/env', 'LANG=C.UTF-8', f'HOME={work}', 'PATH=/usr/bin',
        *env[toolkit], str(work / toolkit), mode]) + '\n')
    start.chmod(0o700)
    result = subprocess.run([work / 'bridge', start], cwd=work, timeout=8, text=True,
                            stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                            env={'TMPDIR': str(work), 'TEST_MIME': mode, 'PATH': os.defpath})
    if (result.returncode or (mode == 'paste' and f'{toolkit} received all formats' not in result.stdout)
            or (mode == 'copy' and not (work / 'selection.bin').is_file())):
        raise RuntimeError(f'{toolkit} {mode} failed\n{result.stdout}')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for toolkit in ('gtk', 'qt'):
        parser.add_argument(f'--{toolkit}-prefix', type=Path, default=Path('/usr'))
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as tmp:
        work = Path(tmp)
        env = build(work, args.gtk_prefix.resolve(), args.qt_prefix.resolve())
        for source, target in [('GTK', 'Qt'), ('Qt', 'GTK')]:
            run(work, env, source, 'copy')
            if (work / 'clipboard.txt').read_bytes() != 'café'.encode():
                raise RuntimeError('Incorrect native text fallback')
            run(work, env, target, 'paste')
            (work / 'selection.bin').unlink()
            (work / "clipboard.txt").unlink()
            print(f'{source} to {target} passed AltGr, text, HTML, URI and PNG')


if __name__ == '__main__':
    main()
