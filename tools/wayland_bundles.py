#!/usr/bin/env python3
"""Build the native Wayland bridge and app bundles for desktop images and guest tests."""
import argparse
import json
import os
from pathlib import Path
import shlex
import shutil
import subprocess
import tempfile

from pack_runtime_elf import runtime_elf

ROOT = Path(__file__).resolve().parents[1]
BUILD = ROOT / 'build/wayland'
CAIRO = ROOT / 'build/cairo/prefix'
PANGO = ROOT / 'build/pango/prefix'
GTK_DEPS = ROOT / 'build/atk-gdkpixbuf/prefix'
GTK = ROOT / 'build/gtk3/prefix'
QT_CLIENT = ROOT / 'build/qt/native/target/bin/srvros_hello.elf'
QT_CALCULATOR = QT_CLIENT.with_name('srvros_calculator.elf')
QT_CLIPBOARD = QT_CLIENT.with_name('srvros_clipboard.elf')
QT_VIEWER = QT_CLIENT.with_name('srvros_viewer.elf')
QT_EDITOR = QT_CLIENT.with_name('srvros_editor.elf')
EDITOR_DOCUMENTS = ['txt', 'md', 'log', 'csv', 'json', 'ini', 'conf', 'xml']


def package_flags(prefix, option, packages):
    env = {k: v for k, v in os.environ.items() if not k.startswith('PKG_CONFIG')}
    env['PKG_CONFIG_LIBDIR'] = str(prefix / 'lib/pkgconfig')
    executable = shutil.which('pkg-config')
    if not executable:
        # Allow the same privately extracted Ubuntu tools as the GLib build.
        host = ROOT / 'build/glib/host/usr'
        executable = host / 'bin/pkg-config'
        env['LD_LIBRARY_PATH'] = str(host / 'lib/x86_64-linux-gnu')
    return shlex.split(subprocess.check_output(
        [executable, '--static', option, *packages],
        env=env, text=True, timeout=15))


def compile_gtk(tmp, editor=False, output=BUILD, clipboard=False):
    cc = ROOT / 'ports/srvros/webkit/cc'
    packages = ['gtk+-wayland-3.0', 'fontconfig']
    flags = package_flags(GTK, '--cflags', packages)
    objects = []
    units = ('editor', 'dialogs', 'document') if editor else ('hello',)
    for unit in (('clipboard',) if clipboard else units):
        source = ROOT / 'tools/test_clipboard_gtk.c' if clipboard else ROOT / f'userspace/gtk/{unit}.c'
        obj = tmp / f'gtk-{unit}.o'
        subprocess.run([cc, '-std=gnu11', '-O2', '-Wall', '-Werror', '-DSRVROS_GTK_BUNDLE',
                        *flags, '-c', source, '-o', obj], check=True)
        objects.append(obj)
    binary = 'gtk-clipboard' if clipboard else 'gtk-editor' if editor else 'gtk'
    subprocess.run([cc, *objects, *package_flags(GTK, '--libs', packages), '-o', output / binary], check=True)


def compile_bridge(tmp, output, trace=()):
    cc = ROOT / 'ports/srvros/webkit/cc'
    lib = BUILD / 'lib'
    native = ROOT / 'build/userspace'
    objects = []
    for unit in ('bridge', 'outputs', 'runtime', 'clipboard', 'drag', 'dialog_service'):
        obj = tmp / f'{unit}.o'
        subprocess.run([cc, '-std=gnu11', '-O2', '-Wall', '-Werror', f'-I{BUILD / "include"}',
                        f'-I{ROOT / "userspace/widgets/include"}', *trace,
                        '-c', ROOT / f'userspace/wayland/{unit}.c', '-o', obj], check=True)
        objects.append(obj)
    subprocess.run([cc, *objects, lib / 'xdg.o', lib / 'libwayland-server.a', lib / 'libffi.a',
                    native / 'desktop_runtime/libdeskruntime.a', native / 'widgets/libdeskwidgets.a',
                    '-o', output / 'bridge'], check=True)


def bundle(tmp, name, program, graphics=None, binaries=BUILD, *, shared_fonts=False):
    app = tmp / f'{name}.app'
    binary = app / 'Contents/bin/bridge'
    binary.parent.mkdir(parents=True)
    binary.write_bytes(runtime_elf((binaries / 'bridge').read_bytes()))
    binary.with_name('client').write_bytes(runtime_elf((binaries / program).read_bytes()))
    qt = program in (QT_CLIENT, QT_EDITOR, QT_CALCULATOR, QT_CLIPBOARD, QT_VIEWER)
    if qt or program in ('demo', 'gtk', 'gtk-editor', 'gtk-clipboard'):
        resources = app / 'Contents/resources'
        resources.mkdir()
        if not shared_fonts:
            for font in ('DejaVuSans.ttf', 'DejaVuSansMono.ttf', 'LICENSE-DejaVu.txt'):
                shutil.copyfile(ROOT / 'userspace/lib/assets/fonts' / font, resources / font)
        (resources / 'NOTICE.txt').write_text(
            'This software is based in part on the work of the FreeType Team.\n')
        if graphics not in (PANGO, GTK_DEPS, GTK):
            for license_file in (ROOT / 'build/fonts/lib').glob('LICENSE-*'):
                shutil.copyfile(license_file, resources / license_file.name)
        if graphics == GTK:
            shutil.copytree(GTK / 'share/glib-2.0/schemas', resources / 'schemas')
        if graphics:
            shutil.copytree(graphics / 'share/licenses', resources / 'licenses')
        if qt:
            licenses, = (ROOT / 'build/qt/native').glob('qtbase-everywhere-src-*/LICENSES')
            shutil.copytree(licenses, resources / 'licenses/qtbase')
            png_notice = licenses.parent / 'src/3rdparty/libpng/LICENSE'
            shutil.copyfile(png_notice, resources / 'licenses/libpng.txt')
            if program == QT_CALCULATOR:
                notice = (licenses / 'BSD-3-Clause.txt').read_text().replace(
                    '<year> <owner>', '2016 The Qt Company Ltd')
                (resources / 'licenses/calculator.txt').write_text(notice)
        for notice in (BUILD / 'lib').glob('LICENSE-*'):
            shutil.copyfile(notice, resources / notice.name)
    title = {'GtkEditor': 'GTK Editor', 'QtEditor': 'Qt Editor', 'QtCalculator': 'Qt Calculator',
             'ImageViewer': 'Image Viewer'}.get(name, name)
    (app / 'Contents/manifest.json').write_text(json.dumps({
        'format': 1, 'id': f'srvros.{name.lower()}', 'name': title, 'version': '1.0.0',
        'entry': 'bin/bridge', 'platform': 'x86_64-srvros', 'sdk': 1,
        'documents': (EDITOR_DOCUMENTS if program in ('gtk-editor', QT_EDITOR, 'gtk-clipboard', QT_CLIPBOARD)
                      else ['png'] if program == QT_VIEWER else [])
    }))
    return f'--bundle={app}'


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('destination', type=Path)
    parser.add_argument('--viewer', action='store_true', help='stage the media-profile PNG viewer')
    parser.add_argument('--shared-fonts', action='store_true', help='use an image built with --toolkit-fonts')
    parser.add_argument('--inspector', type=Path, required=True)
    args = parser.parse_args()
    if args.viewer and not QT_VIEWER.is_file():
        parser.error('build the Qt media profile before staging Image Viewer')
    args.destination.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=args.destination) as work:
        tmp = Path(work).resolve()
        compile_bridge(tmp, tmp)
        compile_gtk(tmp, editor=True, output=tmp)
        bundle(tmp, 'GtkEditor', 'gtk-editor', GTK, binaries=tmp, shared_fonts=args.shared_fonts)
        bundle(tmp, 'QtEditor', QT_EDITOR, binaries=tmp, shared_fonts=args.shared_fonts)
        apps = [tmp / 'GtkEditor.app', tmp / 'QtEditor.app']
        if args.viewer:
            bundle(tmp, 'ImageViewer', QT_VIEWER, binaries=tmp, shared_fonts=args.shared_fonts)
            apps.append(tmp / 'ImageViewer.app')
        for app in apps:
            subprocess.run([args.inspector, 'inspect', app], check=True)
        for app in apps:
            target = args.destination / app.name
            if target.exists():
                target.rename(tmp / ('old-' + app.name))
            app.rename(target)


if __name__ == '__main__':
    main()
