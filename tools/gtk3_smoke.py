#!/usr/bin/env python3
"""Exercise Linux GTK 3 on the SrvrOS bridge and compile the same client for the SDK."""
import argparse
import os
from pathlib import Path
import shlex
import signal
import subprocess
import tempfile

from PIL import Image, ImageChops

from wayland_host import ROOT, WAYLAND, build_bridge

OUT = ROOT / 'build/review/gtk3'
SOURCE = ROOT / 'userspace/gtk/hello.c'


def build(work, prefix, target_glib, target_cairo, target_pango, target_deps):
    # Only use the toolkit include directories. Never add /usr/include to
    # the freestanding SDK search path or pass Linux libraries to its linker.
    include = prefix / 'include'
    modules = ('atk-1.0', 'gdk-pixbuf-2.0')
    text = ('pango-1.0', 'harfbuzz', 'fribidi')
    if not (include / 'gtk-3.0/gtk/gtk.h').is_file():
        raise SystemExit(f'Expected GTK 3 development headers under {prefix}')
    flags = ['-std=gnu11', '-Wall', '-Werror', f'-I{include}/gtk-3.0', f'-I{WAYLAND}/include']
    host_text = [*(f'-I{include / m}' for m in text), f'-I{include}/freetype2']
    host = [*(f'-I{include / m}' for m in modules), *host_text,
            f'-I{include}/cairo', f'-I{include}/glib-2.0',
            f'-I{prefix}/lib/x86_64-linux-gnu/glib-2.0/include']
    target_pango = target_deps or target_pango
    glib = target_pango or target_cairo or target_glib
    cairo = target_pango or target_cairo or prefix
    # The SrvrOS FreeType port places ft2build.h at the prefix include root.
    target_text = host_text if target_pango is None else [
        *(f'-I{target_pango}/include/{m}' for m in text), f'-I{target_pango}/include']
    target = host if glib is None else [
        *(f'-I{(target_deps or prefix)}/include/{m}' for m in modules),
        *target_text, f'-I{cairo}/include/cairo', f'-I{glib}/include/glib-2.0',
        f'-I{glib}/lib/glib-2.0/include']
    subprocess.run([ROOT / 'ports/srvros/webkit/cc', *flags, *target, '-c', SOURCE,
                    '-o', OUT / 'hello-srvros.o'], check=True)
    # Link against the host runtime even with privately extracted headers.
    subprocess.run(['gcc', *flags, *host, SOURCE, '-l:libgtk-3.so.0', '-l:libgdk-3.so.0',
                    '-l:libpango-1.0.so.0', '-l:libglib-2.0.so.0', '-l:libgobject-2.0.so.0',
                    '-o', work / 'hello'], check=True)
    subprocess.run(['gcc', *flags, *host, f'-I{SOURCE.parent}', SOURCE.with_name('document.c'),
                    ROOT / 'tools/test_gtk_document.c', '-l:libglib-2.0.so.0',
                    '-o', work / 'document-test'], check=True)
    subprocess.run([work / 'document-test'], cwd=work, check=True, timeout=5)
    build_bridge(work)


def run(work):
    wrapper = work / 'start'
    wrapper.write_text('#!/bin/sh\nexec ' + shlex.join([
        '/usr/bin/env', 'LANG=C.UTF-8', f'HOME={work}', 'PATH=/usr/bin',
        'GSETTINGS_BACKEND=memory', 'GTK_IM_MODULE=gtk-im-context-simple',
        'GTK_THEME=Adwaita', 'NO_AT_BRIDGE=1', 'GDK_BACKEND=wayland',
        'WAYLAND_DEBUG=client', str(work / 'hello')]) + '\n')
    wrapper.chmod(0o700)
    log = OUT / 'protocol.log'
    with log.open('wb') as out:
        process = subprocess.Popen([work / 'bridge', wrapper], cwd=work,
                                   env={'TMPDIR': str(work), 'TEST_GTK': '1', 'PATH': os.defpath},
                                   stdout=out, stderr=subprocess.STDOUT, start_new_session=True)
        try:
            status = process.wait(timeout=15)
        except subprocess.TimeoutExpired:
            os.killpg(process.pid, signal.SIGKILL)
            process.wait()
            raise RuntimeError(f'GTK did not finish, see {log}') from None
    trace = log.read_text(errors='replace')
    required = ('"wl_compositor", 3, new id', '.set_input_region(nil)', '.set_buffer_scale(1)',
                '.configure(480, 320,', '.receive("text/plain', 'gtk: title Hello, SrvrOS • clipboard',
                '.set_selection(', '.send("text/plain', '.button(', 'gtk: title Hello, gtk',
                '.configure(640, 400,', '.close()', 'wayland: child reaped status=0')
    missing = [marker for marker in required if marker not in trace]
    if (status or missing or '.error(' in trace or 'CRITICAL' in trace or any(work.glob('wl-run-*'))):
        raise RuntimeError(f'GTK bridge failed, status {status}, missing {missing}, see {log}')
    if (work / 'clipboard.txt').read_bytes() != b'gtk':
        raise RuntimeError('GTK copy did not reach the desktop clipboard')

    def picture(name, size):
        data = (work / f'{name}.rgb').read_bytes()
        image = Image.frombytes('RGB', size, data, 'raw', 'BGRX')
        if image.getcolors(32) is not None or image.getbbox() != (0, 0, *size):
            raise RuntimeError(f'Incomplete GTK frame in {name}')
        image.save(OUT / f'{name}.png')
        return image

    initial = picture('initial', (480, 320))
    resized = picture('resized', (640, 400))
    # The vertically centered form moves down 40 px on resize. Compare
    # the title independently from focus, selection and caret animation.
    change = ImageChops.difference(initial.crop((40, 82, 380, 122)), resized.crop((40, 122, 380, 162)))
    if sum(change.convert('L').histogram()[1:]) < 100:
        raise RuntimeError('GTK did not repaint the greeting')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--gtk-prefix', type=Path, default=Path('/usr'),
                        help='Ubuntu x86-64 GTK 3 development header prefix')
    target = parser.add_mutually_exclusive_group()
    target.add_argument('--target-glib', type=Path,
                        help='use the native GLib prefix for the SDK compilation only')
    target.add_argument('--target-cairo', type=Path,
                        help='use the native Cairo and GLib prefix for the SDK compilation only')
    target.add_argument('--target-pango', type=Path,
                        help='use the native Pango, Cairo and GLib prefix for SDK compilation only')
    target.add_argument('--target-deps', type=Path,
                        help='use native headers for every SDK dependency below GTK and GDK')
    args = parser.parse_args()
    OUT.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix='gtk3-') as directory:
        work = Path(directory)
        build(work, args.gtk_prefix.resolve(), args.target_glib, args.target_cairo, args.target_pango,
              args.target_deps)
        run(work)
    print(f'GTK document tests, Linux bridge smoke and SrvrOS object compilation passed. Evidence in {OUT}')


if __name__ == '__main__':
    main()
