#!/usr/bin/env python3
"""Run the private Wayland bridge in a disposable native desktop guest."""
import argparse
from functools import partial
import os
from pathlib import Path
import re
import shutil
import socket
import subprocess
import sys
import tempfile
import time

from PIL import Image, ImageChops
from desktop_foundation_smoke import QMP
from displayd_frame_smoke import choose_port, connect_serial, stop_process
from displayd_resolution_smoke import build_iso
from exfat_test_image import ExfatFixture
from wayland_bundles import (BUILD, CAIRO, GTK, GTK_DEPS, PANGO, QT_CLIENT, QT_EDITOR, QT_CALCULATOR, QT_CLIPBOARD, QT_VIEWER,
                             bundle, compile_bridge, compile_gtk, package_flags)

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / 'build/review/wayland'
def check_retirements(output, expected=3):
    # Serial writes are preemptible. Only splice out complete, recognized
    # client messages interrupting a retirement line. Keep the required
    # deskd text, exact PID and ordering checks even for split records.
    message = rb'(?:wayland: child reaped status=0|(?:app-timing|app-phase-sched|text-runtime): [^\r\n]{1,512})\r?\n'
    # If retirement itself interrupted an app-phase-sched field, require
    # both parts of that field and the same PID in the timing message.
    burst = rb'(?:' + message + rb'){0,7}app-phase-sched: pid='
    configure = rb'\r?\n(?:wayland-test: configured \d+x\d+ fullscreen=[01]\r?\n)?'
    records = re.sub(rb'deskd: retired pid=' + burst + rb'(\d+) role=2 [^\r\n]{1,512} [a-z_]+\1'
                     + configure + rb'(?==\d+ )', rb'deskd: retired pid=\1\n', output)
    records = re.sub(rb'deskd: retir' + burst + rb'ed pid=(\d+)' + configure
                     + rb'(?=\1 role=2 window=\d+ stage=)', rb'deskd: retired pid=\1\n', records)
    records = re.sub(rb'(deskd: retir[^\r\n]{0,24}?)(?:' + message + rb'){1,8}', rb'\1', records)
    records = re.sub(rb'deskdwayland: child reaped status=0\r?\n(?=: retired pid=)', b'deskd', records)
    retired = re.findall(rb'deskd: retired pid=(\d+)\r?\n', records)
    exits = re.findall(rb'deskd: child-exit pid=(\d+) status=0 ', output)
    if len(exits) != expected or len(set(exits)) != expected or retired != exits:
        raise RuntimeError('Missing compositor retirement or clean process exit')


def check_window_lifetimes(output):
    # Text can preempt deskd in the middle of the desktop-launch prefix.
    # Match the full asynchronous launch fields and use canvas adoption for
    # Text's window, whose open message can also be interrupted.
    # A burst of Text startup timings can also split the PID itself.
    # Require both halves, the exec time and a matching adopted PID.
    timing = rb'(?:app-timing|app-phase-sched): pid=\d+ role=2 [^\r\n]{1,512}'
    launches = re.sub(rb'(launch: app=\d+ pid=\d*)(?:' + timing + rb'\r?\n){1,8}'
                      + timing + rb'?(?=\d+ exec_us=\d+ async=yes)', rb'\1', output)
    launches = re.sub(rb'(launch: app=\d+ pid=\d+ exec_us=\d+ async=)(?:'
                      + timing + rb'\r?\n){1,8}(?=yes\r?\n)', rb'\1', launches)
    launched = re.findall(rb'launch: app=\d+ pid=(\d+) exec_us=\d+ async=yes', launches)
    opened = re.findall(rb'deskd: opened pid=(\d+) window=0 ', output)
    adopted = re.findall(rb'app-timing: pid=(\d+) role=2 window=1 stage=canvas-adopt edge=end', output)
    exited = re.findall(rb'deskd: child-exit pid=(\d+) status=0 ', output)
    if (len(launched) != 2 or len(set(launched)) != 2 or opened != launched[:1]
            or launched[1] not in adopted or exited != launched[::-1]):
        raise RuntimeError('Missing independent native window lifetimes')


def graphics_flags(prefix, option):
    packages = ['cairo-gobject', 'cairo-ft', 'pixman-1']
    if prefix in (PANGO, GTK_DEPS):
        packages += ['pangocairo', 'pangofc']
    if prefix == GTK_DEPS:
        packages += ['atk', 'gdk-pixbuf-2.0']
    return package_flags(prefix, option, packages)


def compile_guests(tmp, qt=False, graphics=None, gtk=False, gtk_editor=False, windows=False):
    cc = ROOT / 'ports/srvros/webkit/cc'
    lib = BUILD / 'lib'
    fonts = ROOT / 'build/fonts'
    if gtk:
        compile_gtk(tmp)
    if gtk_editor:
        compile_gtk(tmp, True)
    trace = ['-DSRVROS_WAYLAND_TEST_TITLES'] if qt or gtk or gtk_editor or windows else []
    compile_bridge(tmp, BUILD, trace)
    for name, src, side in [('demo', 'userspace/wayland/demo.c', 'client'),
                            ('wlkeys', 'tools/test_wayland_keyboard.c', None),
                            ('invalid', 'tools/test_wayland_invalid.c', 'client')]:
        obj = tmp / f'{name}.o'
        flags = []
        if name == 'demo':
            if graphics:
                flags = ['-DSRVROS_WAYLAND_CAIRO', *graphics_flags(graphics, '--cflags')]
            if graphics == GTK_DEPS:
                flags.append('-DSRVROS_WAYLAND_GTK_DEPS')
            if graphics not in (PANGO, GTK_DEPS):
                flags.append(f'-I{fonts / "include"}')
        subprocess.run([cc, '-std=gnu11', '-O2', '-Wall', '-Werror', f'-I{BUILD / "include"}',
                        *flags, '-c', ROOT / src, '-o', obj], check=True)
        libs = [lib / 'xdg.o', lib / f'libwayland-{side}.a', lib / 'libffi.a'] if side else []
        if name == 'invalid':
            libs.append(tmp / 'runtime.o')
        if name in ('demo', 'wlkeys'):
            libs.append(lib / 'libxkbcommon.a')
        if name == 'demo':
            units = ['pango_text' if graphics in (PANGO, GTK_DEPS) else 'text']
            if graphics:
                units.append('cairo_scene')
            if graphics == GTK_DEPS:
                units.append('scene_support')
            for unit in units:
                extra = tmp / f'{unit}.o'
                subprocess.run([cc, '-std=gnu11', '-O2', '-Wall', '-Werror', *flags,
                                '-c', ROOT / f'userspace/wayland/{unit}.c', '-o', extra], check=True)
                libs.append(extra)
            if graphics:
                libs.extend(graphics_flags(graphics, '--libs'))
            else:
                libs.extend(fonts / 'lib' / f'lib{dep}.a' for dep in ('fontconfig', 'expat', 'freetype'))
            if graphics not in (PANGO, GTK_DEPS):
                libs.append(fonts / 'lib/libharfbuzz.a')
        subprocess.run([cc, obj, *libs, '-o', BUILD / name], check=True)


def check_image(name, sky, lake, scale=1):
    with Image.open(OUT / f'{name}.ppm') as image:
        image.save(OUT / f'{name}.png')
        colors = {rgb: n for n, rgb in image.getcolors(1280 * 800)}
        if colors.get(sky, 0) < 65000 * scale or colors.get(lake, 0) < 26000 * scale:
            raise RuntimeError(f'Unexpected {name} framebuffer')


def check_scene_support(output, volume):
    if b'wldemo: GIF pixel verified' not in output:
        raise RuntimeError('Missing built-in GIF pixel check')
    # Text takes focus between the two exports. Check ATK observer events
    # in order, independently of the Wayland keyboard and frame logs.
    for marker in (b'image 480x320', b'focused=1',
                   b'description=Sailboat on a moonlit mountain lake',
                   b'description=Sailboat on a sunlit mountain lake',
                   b'name length=10', b'focused=0', b'focused=1', b'image 1262x623'):
        _, found, output = output.partition(b'wldemo: ATK ' + marker)
        if not found:
            raise RuntimeError(f'Missing ATK notification {marker!r}')

    for i, (name, x, y, width, height) in enumerate((
            ('keyboard', 33, 108, 480, 320), ('resized', 9, 96, 1262, 623)), 1):
        png = OUT / f'lake-{i}.png'
        png.write_bytes(volume.read('tmp/' + png.name))
        with Image.open(png) as image, Image.open(OUT / f'{name}.ppm') as frame:
            if image.format != 'PNG' or image.mode != 'RGB' or image.size != (width, height):
                raise RuntimeError(f'Invalid PNG export for {name}')
            if image.tobytes() != frame.crop((x, y, x + width, y + height)).tobytes():
                raise RuntimeError(f'Exported pixels differ from the {name} client area')


def check_cairo(name):
    # Interior samples distinguish the vector scene from the pixel renderer.
    left, top, width, height = (9, 96, 1262, 623) if name == 'resized' else (33, 108, 480, 320)
    sx, sy = width / 480, height / 320
    with Image.open(OUT / f'{name}.ppm') as image:
        def expect(x, y, rgb):
            if image.getpixel((left + round(x), top + round(y))) != rgb:
                raise RuntimeError(f'Unexpected Cairo pixel in {name} at {x}, {y}')

        expect(205 * sx, 259 * sy, (255, 244, 217))
        expect(227 * sx, 259 * sy, (255, 84, 56))
        expect(213 * sx, 283 * sy, (12, 35, 59))
        # A circular sun becomes a crescent at night, including after resize.
        x, y, scale = 338 * sx, 95 * sy, min(sx, sy)
        sky = (245, 141, 101) if name == 'day' else (18, 32, 61)
        light = (255, 244, 186) if name == 'day' else (231, 255, 255)
        expect(x, y, light if name == 'day' else sky)
        expect(x - 33 * scale, y, light)
        expect(x - 57 * scale, y, sky)
        halo = image.getpixel((left + round(x - 49 * scale), top + round(y)))
        if not all(bg < value < fg for bg, value, fg in zip(sky, halo, light)):
            raise RuntimeError(f'Missing translucent Cairo halo in {name}')


def check_text(name, pango=False):
    # Interior of the sky in the two fixed QEMU window layouts. Exclude the
    # native title bar, mountains and moon. Stars alone use only two colors.
    enlarged = name == 'resized'
    left, top, scale = (9, 96, 1.94) if enlarged else (33, 108, 1)
    with Image.open(OUT / f'{name}.ppm') as image:
        def region(x, y, w, h):
            return image.crop((left + int(x * scale), top + int(y * scale),
                               left + int((x + w) * scale), top + int((y + h) * scale)))

        label = region(16, 13, 154, 22)
        title = region(16, 37, 245, 38)
        greeting = region(170 if pango else 16, 75, 110, 24)
        ink = (18, 32, 61) if name == 'day' else (231, 255, 255)
        checks = [('label', label, 0), ('title', title, 500), ('Arabic', greeting, 40)]
        if pango:
            checks.append(('Latin greeting', region(16, 75, 128, 24), 60))
        for part, crop, minimum in checks:
            colors = {rgb: n for n, rgb in crop.getcolors(crop.width * crop.height)}
            if len(colors) < 60 or colors.get(ink, 0) < minimum * scale * scale:
                raise RuntimeError(f'Missing antialiased {part} in {name}')
        return title.tobytes()


VIEWER_COLOR = (29, 178, 91)


def check_viewer(shot, name, expected):
    for _ in range(10):
        shot(name)
        with Image.open(OUT / f'{name}.ppm') as image:
            pixels = dict((rgb, n) for n, rgb in image.getcolors(image.width * image.height))
            if pixels.get(VIEWER_COLOR, 0) == expected:
                image.save(OUT / f'{name}.png')
                return
    raise RuntimeError(f'Missing {expected} image pixels in {name}')


def selection_width(name):
    # Compare selected and unselected text in the focused window. Ignore
    # the desktop clock, dock, caret blink and isolated antialiased pixels.
    with Image.open(OUT / f'{name}.ppm') as plain, Image.open(OUT / f'{name}-selected.ppm') as selected:
        box = (0, 90, 960, 640)
        delta = ImageChops.difference(plain.crop(box), selected.crop(box)).convert('L')
        mask = delta.point(lambda value: 255 if value > 40 else 0)
        selected.save(OUT / f'{name}.png')
        return max(mask.crop((0, y, mask.width, y + 1)).histogram()[255]
                   for y in range(mask.height))


def gtk_heading(shot, name, previous=None):
    # Opening the desktop window and setting its title can both precede
    # presentation. Wait for the greeting pixels, independent of caret blink.
    for _ in range(12):
        shot(name)
        with Image.open(OUT / f'{name}.ppm') as frame:
            client = frame.crop((33, 108, 513, 428))
            heading = client.crop((40, 82, 380, 122)).convert('L')
            if sum(heading.histogram()[:160]) < 100:
                continue
            pixels = heading.tobytes()
            if previous and sum(a != b for a, b in zip(previous, pixels)) < 100:
                continue
            frame.save(OUT / f'{name}.png')
            return pixels
    raise RuntimeError(f'Missing GTK greeting repaint in {name}')


def check_qt_frame(name):
    # The guest opens a 480x320 surface at (33, 108). Check ink in the
    # heading and button, and the white background of the empty line edit.
    with Image.open(OUT / f'{name}.ppm') as image:
        image.save(OUT / f'{name}.png')
        gray = image.convert('L')
        heading = gray.crop((65, 180, 300, 222))
        button = gray.crop((225, 316, 320, 342))
        field = gray.crop((250, 267, 455, 290))
        if (sum(heading.histogram()[:100]) < 1200 or sum(button.histogram()[:100]) < 80
                or sum(field.histogram()[250:]) < 4000):
            raise RuntimeError(f'Missing Qt widgets in {name}')
        # Keep the pointer and blinking insertion caret outside the samples.
        title = gray.crop((48, 75, 220, 95))
        text = gray.crop((80, 266, 226, 291))
        return title.tobytes(), heading.tobytes(), text.tobytes()


def disk(tmp, qt=False, editor=False, graphics=None, gtk=False, gtk_editor=False, calculator=False, clipboard=False,
         shared_fonts=False, viewer=False):
    programs = ['deskd', 'deskclient', 'deskfs', 'desktools', 'deskfind-worker', 'srvapp', 'sh']
    # Static toolkit clients and their resources need the larger desktop image.
    package = partial(bundle, tmp, shared_fonts=shared_fonts)
    extras = []
    if gtk:
        extras.append(package('HelloGtk', 'gtk', GTK))
    if gtk_editor:
        extras.append(package('GtkEditor', 'gtk-editor', GTK))
    if qt:
        extras.append(package('HelloQt', QT_CLIENT))
    if clipboard:
        # Use the catalog's recognized bundle roles only on this disposable disk.
        compile_gtk(tmp, clipboard=True)
        extras.append(package('GtkEditor', 'gtk-clipboard', GTK))
        extras.append(package('QtEditor', QT_CLIPBOARD))
    if viewer:
        extras.append(package('ImageViewer', QT_VIEWER))
        samples = tmp / 'samples'
        samples.mkdir()
        Image.new('RGB', (64, 32), VIEWER_COLOR).save(samples / 'sample.png')
        extras.append(f'--wallpapers={samples}')
    if calculator:
        extras.append(package('QtCalculator', QT_CALCULATOR))
    if editor:
        extras.append(package('QtEditor', QT_EDITOR))
    subprocess.run([sys.executable, ROOT / 'tools/mk_exfat_image.py', tmp / 'disk.exfat',
                    *(extras or ['--compact-desktop']),
                    *(['--toolkit-fonts'] if shared_fonts else []),
                    package('Wayland', 'demo', graphics), package('Weston', 'weston-simple-shm'),
                    '--bundle=build/app-bundles/Text.app',
                    f'wlkeys={BUILD / "wlkeys"}',
                    f'wlbridge={BUILD / "bridge"}', f'wlbad={BUILD / "invalid"}',
                    *(f'{p}=build/userspace/{p}.elf' for p in programs)],
                   cwd=ROOT, check=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--save-demo', type=Path, help='save the tested ISO and pristine exFAT disk in a new directory')
    parser.add_argument('--gtk', action='store_true', help='exercise native GTK 3 on Wayland')
    parser.add_argument('--gtk-editor', action='store_true', help='exercise the GTK text editor')
    parser.add_argument('--gtk-deps', action='store_true', help='use ATK and GdkPixbuf with the Pango scene')
    parser.add_argument('--pango', action='store_true', help='use native Pango layout with Cairo')
    parser.add_argument('--cairo', action='store_true', help='draw Alpine Lake with native Cairo and Pixman')
    parser.add_argument('--qt', action='store_true', help='also exercise the static Qt Widgets client')
    parser.add_argument('--clipboard', action='store_true', help='exchange rich selections between native toolkit probes')
    parser.add_argument('--viewer', action='store_true', help='open, scale and copy an image with Qt')
    parser.add_argument('--compose', action='store_true', help='save composed text in both native editors')
    parser.add_argument('--settings', action='store_true', help='change document text size in both running editors')
    parser.add_argument('--calculator', action='store_true', help='exercise the upstream Qt Calculator example')
    parser.add_argument('--editor', action='store_true', help='exercise the static Qt text editor')
    parser.add_argument('--kernel', type=Path, help='stage this kernel in the disposable ISO')
    parser.add_argument('--windows', action='store_true', help='exercise client window requests on the default display')
    parser.add_argument('--extend', action='store_true', help='exercise VirtIO hotplug with a Wayland client')
    args = parser.parse_args()
    if args.extend and args.windows:
        parser.error('--windows expects the default single display')
    graphics = PANGO if args.pango else CAIRO if args.cairo else None
    if args.gtk_deps:
        graphics = GTK_DEPS
        args.pango = True
    if args.extend and not os.environ.get('SRVROS_WAYLAND_DBUS'):
        os.execvp('dbus-run-session', ['dbus-run-session', '--', 'env', 'SRVROS_WAYLAND_DBUS=1',
                                       sys.executable, *sys.argv])
    gtk_editor = args.gtk_editor or args.settings or args.compose
    qt_editor = args.editor or args.settings or args.compose
    if (args.gtk or gtk_editor or args.clipboard) and not (GTK / 'lib/libgtk-3.a').is_file():
        parser.error('first run ports/srvros/gtk3/configure.py')
    if args.clipboard and (gtk_editor or qt_editor or args.save_demo):
        parser.error('--clipboard uses test clients in the editor slots and cannot save an editor image')
    if args.clipboard and not QT_CLIPBOARD.is_file():
        parser.error('build the srvros_clipboard target first')
    if args.viewer and not QT_VIEWER.is_file():
        parser.error('build the Qt media profile first')
    if args.calculator and not QT_CALCULATOR.is_file():
        parser.error('build the srvros_calculator target first')
    if (args.qt and not QT_CLIENT.is_file()) or (qt_editor and not QT_EDITOR.is_file()):
        parser.error('first run ports/srvros/qtbase/configure.py --build widgets')
    if args.save_demo and args.save_demo.exists():
        parser.error(f'{args.save_demo} already exists')
    OUT.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix='srvros-wayland-') as work:
        tmp = Path(work)
        compile_guests(tmp, args.qt or qt_editor or args.calculator or args.clipboard or args.viewer,
                       graphics, args.gtk, gtk_editor, args.windows)
        disk(tmp, args.qt, qt_editor, graphics, args.gtk, gtk_editor, args.calculator, args.clipboard,
             shared_fonts=args.settings, viewer=args.viewer)
        if args.save_demo:
            shutil.copyfile(tmp / 'disk.exfat', tmp / 'pristine.exfat')
        iso = build_iso(str(ROOT), str(tmp), 1280, 800, os.environ.copy(), kernel_path=args.kernel,
                        cmdline='srvros.virtio-gpu=extend' if args.extend else None)
        port = choose_port(30001, 38000)
        cmd = ['qemu-system-x86_64', '-M', 'q35', '-m', '512M', '-cdrom', str(iso), '-boot', 'd',
               '-drive', f'if=none,id=disk,file={tmp/"disk.exfat"},format=raw',
               '-device', 'ich9-ahci,id=ahci', '-device', 'ide-hd,drive=disk,bus=ahci.0',
               '-device', 'qemu-xhci,id=xhci', '-device', 'usb-kbd,bus=xhci.0',
               '-serial', f'tcp:127.0.0.1:{port},server=on,wait=off',
               '-qmp', f'unix:{tmp/"qmp"},server=on,wait=off', '-display', 'none',
               '-monitor', 'none', '-no-reboot']
        if args.extend:
            cmd[cmd.index('-display') + 1] = 'dbus'
            cmd.extend(['-vga', 'none', '-device', 'virtio-vga,id=vgpu,max_outputs=2'])
        if os.access('/dev/kvm', os.W_OK):
            cmd.extend(['-accel', 'kvm', '-cpu', 'host'])
        with (OUT / 'qemu.log').open('wb') as errors:
            process = subprocess.Popen(cmd, stdout=errors, stderr=errors)
            qmp = serial = None
            try:
                serial = connect_serial(port, 20)
                serial.settimeout(.2)
                qmp = QMP(tmp / 'qmp')
                output = b''
                consumed = 0

                def wait(marker, timeout=25):
                    nonlocal output, consumed
                    start = time.monotonic()
                    while marker not in output[consumed:]:
                        elapsed = time.monotonic() - start
                        if not consumed:
                            qmp.boot_if_menu_stalled(output, elapsed)
                        if elapsed > timeout or process.poll() is not None:
                            raise RuntimeError(f'Missing {marker!r}')
                        try:
                            chunk = serial.recv(16384)
                        except socket.timeout:
                            continue
                        if not chunk:
                            raise RuntimeError('Serial disconnected')
                        output += chunk
                        (OUT / 'serial.log').write_bytes(output)
                        failures = (b'FAIL', b'exception:', b'bridge failed', b'launch-failed',
                                    b'retirement failed', b'reason=surface-copy', b'kernel panic')
                        if re.search(rb'wayland: child reaped status=[1-9]', output[consumed:]):
                            raise RuntimeError('Wayland client exited unsuccessfully')
                        if any(s in output.rsplit(b'\n', 1)[0] for s in failures):
                            raise RuntimeError('Guest failure')
                    consumed = output.index(marker, consumed) + len(marker)

                def shot(name):
                    time.sleep(.35)
                    qmp.call('screendump', {'filename': str(OUT / f'{name}.ppm')})

                def exit_desktop():
                    key('ctrl-alt-esc')
                    wait(b'deskd: exited')
                    wait(b'run: pid=')
                    wait(b'exited status=0')
                    wait(b'srv> ')

                def key(keys):
                    qmp.call('human-monitor-command', {'command-line': f'sendkey {keys}'})
                    time.sleep(.3)

                def browse_folders(name):
                    key('alt-up')
                    wait(b'wayland-test: native picker mode=2 path=/fat\r')
                    shot(name + '-root')
                    for code in ('ctrl-l', 'slash', 'f', 'a', 't', 'slash', 't', 'm', 'p', 'ret'):
                        key(code)
                    wait(b'wayland-test: native picker mode=2 path=/fat/tmp')
                    shot(name + '-tmp')

                def check_fullscreen(name):
                    began = time.monotonic()
                    key('f11')
                    wait(b'wayland-test: configured 1280x800 fullscreen=1')
                    # deskd can publish a padded snapshot while the client
                    # reallocates the old 480x320 backing store. A configure
                    # alone does not prove the editor painted the new size.
                    wait(b'wayland-test: fullscreen buffer 1280x800')
                    received = time.monotonic()
                    frame = name + '-fullscreen'
                    deadline = time.monotonic() + 25
                    while True:
                        shot(frame)
                        with Image.open(OUT / f'{frame}.ppm') as image:
                            if all(min(image.getpixel(point)) > 200 for point in
                                   ((1200, 120), (640, 680), (1200, 710))):
                                visible = time.monotonic()
                                print(f'{name} fullscreen buffer after {received-began:.3f}s, '
                                      f'visible after {visible-began:.3f}s', flush=True)
                                image.save(OUT / f'{frame}.png')
                                break
                        if time.monotonic() >= deadline:
                            raise RuntimeError(f'{name} did not paint the fullscreen canvas')
                    key('f11')
                    wait(b'wayland-test: configured 480x320 fullscreen=0')
                    time.sleep(.8)

                wait(b'srv> ', 100)
                if args.gtk:
                    serial.sendall(b'run /fat/bin/deskd --bundle /fat/apps/HelloGtk.app\n')
                    wait(b'gtk: Wayland display ready GTK 3.24.52', 45)
                    wait(b'deskd: opened pid=', 30)
                    initial = gtk_heading(shot, 'gtk-initial')
                    for code in ('g', 't', 'k', 'ret'):
                        key(code)
                    wait(b'wayland-test: title=[Hello, gtk]')
                    typed = gtk_heading(shot, 'gtk-typed', initial)
                    key('ctrl-a')
                    key('backspace')
                    qmp.mouse(156, 274)
                    qmp.mouse(0, 0, 1)
                    qmp.mouse(0, 0, 0)
                    wait(b'wayland-test: title=[Hello, SrvrOS]')
                    if gtk_heading(shot, 'gtk-clicked', typed) != initial:
                        raise RuntimeError('GTK did not restore the original greeting')
                    key('meta_l-w')
                    wait(b'wayland: child reaped status=0')
                    wait(b'deskd: child-exit')
                    exit_desktop()
                    check_retirements(output, expected=1)
                    if b'CRITICAL' in output:
                        raise RuntimeError('GTK reported a critical error')

                if args.gtk_editor:
                    start = len(output)
                    serial.sendall(b'run /fat/bin/deskd --bundle /fat/apps/GtkEditor.app\n')
                    wait(b'gtk: Wayland display ready GTK 3.24.52', 45)
                    wait(b'wayland-test: title=[Untitled ')
                    wait(b'deskd: opened pid=')
                    wait(b'wayland-test: clipboard read 0 bytes')
                    shot('gtk-editor')
                    if args.windows:
                        check_fullscreen('gtk-editor')
                    key('g')
                    wait(b'wayland-test: title=[*Untitled ')
                    for code in ('t', 'k', 'ret', 'o', 's', 'ctrl-a', 'ctrl-c'):
                        key(code)
                    wait(b'wayland-test: clipboard wrote 6 bytes', 8)
                    key('ctrl-f')
                    wait(b'wayland-test: title=[Find]', 8)
                    wait(b'parent=1')
                    wait(b'wayland-test: clipboard read 6 bytes')
                    shot('gtk-find')
                    key('esc')
                    wait(b'wayland-test: clipboard read 6 bytes')
                    for code in ('ctrl-end', 'ret', 'ctrl-v'):
                        key(code)
                    shot('gtk-paste')
                    qmp.mouse(30, 65)
                    qmp.mouse(0, 0, 1)
                    qmp.mouse(0, 0, 0)
                    wait(b'wayland-test: popup mapped', 8)
                    shot('gtk-menu')
                    # Activate File > Save through the popup's input region.
                    qmp.mouse(31, 81)
                    qmp.mouse(0, 0, 1)
                    qmp.mouse(0, 0, 0)
                    wait(b'parent=1')
                    wait(b'wayland-test: native picker mode=2 path=/fat/tmp')
                    shot('gtk-save')
                    if args.windows:
                        browse_folders('gtk-picker')
                    for code in ('n', 'o', 't', 'e', 'ret'):
                        key(code)
                    wait(b'wayland-test: title=[note ', 8)
                    # Reopening GtkFileChooserNative should select the basename.
                    # Cancel after editing it, then save to the original path.
                    key('ctrl-shift-s')
                    wait(b'wayland-test: native picker mode=2 path=/fat/tmp')
                    key('ctrl-c')
                    key('z')
                    key('esc')
                    wait(b'wayland-test: clipboard read 4 bytes')
                    key('x')
                    wait(b'wayland-test: title=[*note ')
                    key('ctrl-z')
                    wait(b'wayland-test: title=[note ')
                    key('ctrl-shift-z')
                    wait(b'wayland-test: title=[*note ')
                    key('ctrl-s')
                    wait(b'wayland-test: title=[note ')
                    key('ctrl-n')
                    wait(b'wayland-test: title=[Untitled ')
                    key('ctrl-o')
                    wait(b'parent=1')
                    wait(b'wayland-test: native picker mode=1 path=/fat/tmp')
                    shot('gtk-open')
                    # The private runtime folder sorts ahead of note.
                    qmp.mouse(12, 76)
                    qmp.mouse(0, 0, 1)
                    qmp.mouse(0, 0, 0)
                    qmp.mouse(350, 201)
                    qmp.mouse(0, 0, 1)
                    qmp.mouse(0, 0, 0)
                    wait(b'wayland-test: title=[note ', 8)
                    key('ctrl-a')
                    key('ctrl-c')
                    wait(b'wayland-test: clipboard wrote 14 bytes', 8)
                    shot('gtk-reopened')
                    key('ctrl-f')
                    wait(b'wayland-test: title=[Find]')
                    wait(b'parent=1')
                    wait(b'wayland-test: clipboard read 14 bytes')
                    for code in ('o', 's', 'ret'):
                        key(code)
                    wait(b'wayland-test: clipboard read 14 bytes')
                    key('ctrl-x')
                    wait(b'wayland-test: clipboard wrote 2 bytes')
                    key('ctrl-n')
                    wait(b'wayland-test: title=[Unsaved changes]')
                    wait(b'parent=1')
                    wait(b'wayland-test: clipboard read 2 bytes')
                    shot('gtk-unsaved')
                    key('esc')
                    wait(b'wayland-test: clipboard read 2 bytes')
                    key('ctrl-z')
                    wait(b'wayland-test: title=[note ')
                    key('meta_l-w')
                    wait(b'wayland: child reaped status=0')
                    wait(b'deskd: child-exit')
                    exit_desktop()
                    records = output[start:]
                    exits = re.findall(rb'deskd: child-exit pid=(\d+) status=0 ', records)
                    retired = re.findall(rb'deskd: retired pid=(\d+)\r?\n', records)
                    if len(exits) != 1 or retired != exits * 7 or b'CRITICAL' in records:
                        raise RuntimeError('GTK editor retirement or toolkit failure')
                    for name in ('editor', 'find', 'paste', 'menu', 'save', 'open', 'reopened', 'unsaved'):
                        with Image.open(OUT / f'gtk-{name}.ppm') as frame:
                            frame.save(OUT / f'gtk-{name}.png')

                def launch_editor(toolkit, title):
                    key('meta_l-spc')
                    wait(b'launcher opened')
                    for char in toolkit.lower() + ' editor':
                        key('spc' if char == ' ' else char)
                    key('ret')
                    wait(b'desktop-bundle: launched', 30)
                    wait(title, 75)
                    wait(b'wayland-test: clipboard read', 40)
                    time.sleep(.6)
                if args.compose:
                    for bundle_name, filename in (('GtkEditor', 'g'), ('QtEditor', 'q')):
                        serial.sendall(f'run /fat/bin/deskd --bundle /fat/apps/{bundle_name}.app\n'.encode())
                        wait(b'wayland-test: title=[Untitled ', 60)
                        wait(b'wayland-test: clipboard read 0 bytes')
                        time.sleep(.6)
                        for code in ('ctrl-shift-spc', 'alt_r-apostrophe', 'e', 'alt_r-backslash', 'o', 'c'):
                            key(code)
                        wait(b'wayland-test: title=[*Untitled')
                        shot(f'{bundle_name}-compose')
                        key('ctrl-s')
                        wait(b'wayland-test: native picker mode=2 path=/fat/tmp')
                        key(filename)
                        key('ret')
                        wait(f'wayland-test: title=[{filename} '.encode())
                        key('meta_l-w')
                        wait(b'wayland: child reaped status=0')
                        wait(b'deskd: child-exit')
                        exit_desktop()

                if args.settings:
                    serial.sendall(b'run /fat/bin/deskd --apps-trace\n')
                    wait(b'desktools: starting role=text', 60)
                    wait(b'deskd: commit')
                    pointer = [24, 56]

                    def click(x, y):
                        qmp.mouse(x - pointer[0], y - pointer[1])
                        pointer[:] = [x, y]
                        qmp.mouse(0, 0, 1)
                        qmp.mouse(0, 0, 0)
                        time.sleep(.35)

                    click(790, 750)
                    wait(b'desktools: starting role=settings')
                    wait(b'deskd: commit')
                    click(403, 164)  # Document text size tab
                    shot('settings-initial')
                    for toolkit in ('gtk', 'qt'):
                        launch_editor(toolkit, b'wayland-test: title=[Untitled ')
                        for _ in range(10):
                            key('m')
                        wait(b'wayland-test: title=[*Untitled')
                        widths = []
                        for size, x in ((16, None), (20, 233), (16, 110)):
                            if x:
                                key('alt-tab')
                                wait(b'deskd: switcher activated')
                                click(x, 264)
                                wait(f'status=1 text={size} offset=0'.encode())
                                key('alt-tab')
                                wait(b'wayland-test: clipboard read')
                                time.sleep(.6)
                            name = f'{toolkit}-size-{len(widths)}-{size}'
                            key('ctrl-end')
                            shot(name)
                            key('ctrl-a')
                            shot(name + '-selected')
                            widths.append(selection_width(name))
                        print(f'{toolkit} selection widths at 16/20/16 px: {widths}', flush=True)
                        if not (85 <= widths[0] <= 110 and widths[1] >= widths[0] * 1.15
                                and abs(widths[2] - widths[0]) <= 2):
                            raise RuntimeError(f'{toolkit} did not track the desktop text size')
                        # GTK records individual edits. Qt groups consecutive typing.
                        for _ in range(10 if toolkit == 'gtk' else 1):
                            key('ctrl-z')
                        wait(b'wayland-test: title=[Untitled ')
                        key('meta_l-w')
                        wait(b'wayland: child reaped status=0')
                        wait(b'deskd: child-exit')
                    exit_desktop()

                if args.clipboard:
                    start = len(output)
                    serial.sendall(b'run /fat/bin/deskd --apps-trace\n')
                    wait(b'desktools: starting role=text', 60)
                    wait(b'deskd: commit')

                    launch_editor('GTK', b'wayland-test: title=[GTK clipboard]')
                    key('c')
                    wait(b'wayland-test: clipboard wrote 5 bytes')
                    launch_editor('Qt', b'wayland-test: title=[Qt clipboard]')
                    key('p')
                    wait(b'Qt received all formats')
                    key('c')
                    wait(b'wayland-test: clipboard wrote 5 bytes')
                    key('meta_l-w')
                    # GTK can regain focus before the Qt bridge reaps its child.
                    wait(b'wayland-test: clipboard read 5 bytes')
                    key('p')
                    if args.viewer:
                        # The media profile must encode its own changed pixel.
                        wait(b'GTK decoded Qt PNG')
                    wait(b'GTK received all formats')
                    key('meta_l-w')
                    wait(b'wayland: child reaped status=0')
                    exit_desktop()
                    if output[start:].count(b'wayland: child reaped status=0') != 2:
                        raise RuntimeError('Missing clean clipboard client exits')

                if args.viewer:
                    serial.sendall(b'run /fat/bin/deskd --bundle /fat/apps/ImageViewer.app\n')
                    wait(b'wayland-test: title=[Image Viewer]', 60)
                    wait(b'wayland-test: clipboard read 0 bytes')
                    key('ctrl-o')
                    wait(b'wayland-test: native picker mode=1 path=/fat/tmp')
                    key('tab')
                    for char in '/fat/share/wallpapers/sample.png':
                        key({'/': 'slash', '.': 'dot'}.get(char, char))
                    key('ret')
                    wait(b'wayland-test: title=[sample.png 100%')
                    check_viewer(shot, 'viewer-open', 64 * 32)
                    key('ctrl-c')
                    wait(b'wayland-test: clipboard wrote 0 bytes')
                    key('ctrl-minus')
                    wait(b'wayland-test: title=[sample.png 50%')
                    check_viewer(shot, 'viewer-half', 32 * 16)
                    key('ctrl-v')
                    wait(b'wayland-test: title=[Clipboard 100%')
                    check_viewer(shot, 'viewer-pasted', 64 * 32)
                    key('meta_l-w')
                    wait(b'wayland: child reaped status=0')
                    wait(b'deskd: child-exit')
                    exit_desktop()

                if args.calculator:
                    start = len(output)
                    serial.sendall(b'run /fat/bin/deskd --bundle /fat/apps/QtCalculator.app\n')
                    wait(b'wayland-test: title=[Calculator]', 45)
                    wait(b'deskd: opened pid=', 30)
                    wait(b'wayland-test: clipboard read 0 bytes')
                    def display(name):
                        shot(name)
                        with Image.open(OUT / f'{name}.ppm') as image:
                            image.save(OUT / f'{name}.png')
                            return image.crop((336, 110, 507, 153)).tobytes()
                    zero = display('calculator-zero')
                    key('1')
                    key('6')
                    expected = display('calculator-16')
                    key('esc')
                    if expected == zero or display('calculator-clear') != zero:
                        raise RuntimeError('Calculator did not enter and clear a number')
                    for code in ('9', 'shift-equal', '7', 'ret'):
                        key(code)
                    if display('calculator-sum') != expected:
                        raise RuntimeError('Calculator did not render 9 + 7 as 16')
                    key('meta_l-w')
                    wait(b'wayland: child reaped status=0')
                    wait(b'deskd: child-exit')
                    exit_desktop()
                    check_retirements(output[start:], expected=1)

                desktop_start = len(output)
                serial.sendall(b'run /fat/bin/wlkeys\n')
                wait(b'wlkeys: PASS 101 keys, modifiers and focus reset')
                wait(b'exited status=0')
                wait(b'srv> ')
                serial.sendall(b'run /fat/bin/wlbridge /fat/bin/wlbad\n')
                wait(b'wlcheck: output v1 and v4 SRV-1 1280x800 scale 1')
                wait(b'wlcheck: owner-only runtime verified')
                wait(b'wlcheck: left interrupted runtime for next bridge')
                wait(b'wlcheck: rejected short stride')
                wait(b'wayland: child reaped status=0')
                wait(b'run: pid=')
                wait(b'exited status=0')
                wait(b'srv> ')
                serial.sendall(b'run /fat/bin/deskd --bundle /fat/apps/Wayland.app\n')
                wait(b'wldemo: Pango 1.56.4 mixed directions and wrapping passed' if args.pango
                     else b'wldemo: fonts ready, ffi and RTL shaping passed')
                wait(b'wldemo: XKB ready')
                wait(b'wldemo: keyboard enter')
                wait(b'wldemo: frame 480x320 night=0 released=1')
                if graphics and b'Cairo 1.18.4 Pixman 0.46.4 boxed surface ready' not in output:
                    raise RuntimeError('Expected Cairo and Pixman versions were not reported')
                shot('day')
                if graphics:
                    check_cairo('day')
                check_image('day', (245, 141, 101), (39, 135, 154))
                check_text('day', args.pango)
                if args.windows:
                    # Native content starts at (33, 108). Check every pixel
                    # of the client, including the unaffected background.
                    with Image.open(OUT / 'day.ppm') as initial:
                        original = initial.crop((33, 108, 513, 428))
                    for name in ('marked', 'cleared'):
                        key('p')
                        wait(b'wayland-test: damage 80,60 12x8')
                        wait(b'wldemo: frame 480x320 night=0 released=1')
                        shot('damage-' + name)
                        expected = original.copy()
                        if name == 'marked':
                            expected.paste((239, 45, 180), (80, 60, 92, 68))
                        with Image.open(OUT / f'damage-{name}.ppm') as frame:
                            if frame.crop((33, 108, 513, 428)).tobytes() != expected.tobytes():
                                raise RuntimeError(f'Incorrect partial frame when {name}')

                    def wait_pixel(name, point, color, visible=True):
                        deadline = time.monotonic() + 4
                        while True:
                            shot(name)
                            with Image.open(OUT / f'{name}.ppm') as image:
                                if (image.getpixel(point) == color) == visible:
                                    return
                            if time.monotonic() >= deadline:
                                raise RuntimeError(f'Unexpected pixel in {name}')

                    key('s')
                    wait_pixel('layer-desync', (42, 112), (239, 45, 180))
                    with Image.open(OUT / 'layer-desync.ppm') as frame:
                        if frame.getpixel((42, 115)) == (50, 235, 133):
                            raise RuntimeError('Desynchronized leaf escaped synchronized parent')
                    for name in ('above', 'below', 'removed'):
                        key('s')
                        wait(b'wldemo: frame 480x320 night=0 released=1')
                        wait_pixel('layer-' + name, (42, 128), (239, 45, 180), name == 'above')
                        with Image.open(OUT / f'layer-{name}.ppm') as frame:
                            if (frame.getpixel((42, 128)) == (239, 45, 180)) != (name == 'above'):
                                raise RuntimeError(f'Unexpected child stacking at {name}')
                            for point, color in [((51, 126), (34, 170, 242)),
                                                 ((67, 132), (50, 235, 133))]:
                                if (frame.getpixel(point) == color) != (name == 'above'):
                                    raise RuntimeError(f'Unexpected descendant stacking at {name}')
                        if name == 'above':
                            qmp.mouse(60 - 24, 132 - 56)
                            wait(b'wldemo: leaf enter 3,4')
                            qmp.mouse(24 - 60, 56 - 132)
                    # Removing the last descendant must restore partial
                    # publication for the single remaining layer.
                    for _ in range(2):
                        key('p')
                        wait(b'wayland-test: damage 80,60 12x8')
                        wait(b'wldemo: frame 480x320 night=0 released=1')
                    for command, size, state in [
                            ('m', '1262x623', 'max=1 fullscreen=0'),
                            ('f', '1280x800', 'max=1 fullscreen=1'),
                            ('f', '1262x623', 'max=1 fullscreen=0'),
                            ('m', '480x320', 'max=0 fullscreen=0')]:
                        key(command)
                        wait(f'wldemo: size {size} {state}'.encode())
                        wait(f'wldemo: frame {size} night=0 released=1'.encode())
                        if size == '1280x800':
                            shot('fullscreen')
                    key('i')
                    wait(b'wldemo: keyboard leave')
                    key('alt-tab')
                    wait(b'wldemo: keyboard enter')
                qmp.mouse(154, 145)
                qmp.mouse(0, 0, 1)
                qmp.mouse(0, 0, 0)
                wait(b'night=1 released=1')
                shot('night')
                if graphics:
                    check_cairo('night')
                check_image('night', (18, 32, 61), (22, 66, 88))

                original = check_text('night', args.pango)

                def shortcut(letter, shift, caps, night):
                    key(('shift-' if shift else '') + letter)
                    upper = shift ^ caps
                    wait(f'wldemo: scene shortcut uppercase={upper} shift={shift} caps={caps} entries='.encode())
                    begin = consumed
                    wait(f'night={night} released=1'.encode())
                    entries = re.match(rb'(\d+)\r?\n', output[begin:consumed])
                    if not entries:
                        raise RuntimeError('Missing keyboard entry count')
                    return int(entries[1])

                shortcut('d', 1, 0, 0)
                shortcut('n', 0, 0, 1)
                key('caps_lock')
                shortcut('d', 0, 1, 0)
                before_text = shortcut('n', 1, 1, 1)
                key('caps_lock')
                # Exercise the client-side text field, Ctrl+U, Backspace and punctuation.
                key('ret')
                key('x')
                key('ctrl-u')
                for character in 'Moon Lake':
                    qmp.key('spc' if character == ' ' else character.lower(), character.isupper())
                key('x')
                key('backspace')
                key('shift-1')
                key('ret')
                wait(b'wldemo: title updated length=10')
                wait(b'night=1 released=1')
                # Park the pointer outside the client before comparing every pixel.
                qmp.mouse(490 - 178, 750 - 201)
                shot('keyboard')
                check_image('keyboard', (18, 32, 61), (22, 66, 88))
                edited = check_text('keyboard', args.pango)
                if sum(a != b for a, b in zip(original, edited)) < 1500:
                    raise RuntimeError('Edited title did not repaint inside the client')
                if args.gtk_deps:
                    key('ctrl-s')
                    wait(b'wldemo: GdkPixbuf 2.44.8 verified 480x320 /fat/tmp/lake-1.png')
                    wait(b'wldemo: frame 480x320 night=1 released=1')
                # Launch native Text from the dock while the Wayland surface is mapped.
                qmp.mouse(0, 0, 1)
                qmp.mouse(0, 0, 0)
                wait(b'desktools: starting role=text')
                wait(b'text-runtime: admitted window=1')
                key('meta_l-alt-right')
                shot('together')
                check_image('together', (18, 32, 61), (22, 66, 88))
                key('ctrl-q')
                wait(b'deskd: child-exit')
                # Text's worker timings can split either focus message.
                # The client rejects duplicate enters and keys outside focus.
                # Require a new enter on the first shortcut after Text exits.
                if shortcut('d', 0, 0, 0) <= before_text:
                    raise RuntimeError('Wayland did not regain keyboard focus after Text')
                shortcut('n', 0, 0, 1)
                key('meta_l-alt-down')
                wait(b'wldemo: frame 1262x623 night=1 released=1')
                # A callback means the bridge submitted the frame. The
                # compositor may still be displaying the padded old image
                # while allocating a spare cache for the new geometry.
                deadline = time.monotonic() + 5
                while True:
                    shot('resized')
                    try:
                        check_image('resized', (18, 32, 61), (22, 66, 88), 4)
                        break
                    except RuntimeError:
                        if time.monotonic() >= deadline:
                            raise
                if graphics:
                    check_cairo('resized')
                check_text('resized', args.pango)
                if args.gtk_deps:
                    key('ctrl-s')
                    wait(b'wldemo: GdkPixbuf 2.44.8 verified 1262x623 /fat/tmp/lake-2.png')
                    wait(b'wldemo: frame 1262x623 night=1 released=1')
                if args.windows:
                    key('m')
                    wait(b'wldemo: size 480x320 max=0 fullscreen=0')
                    wait(b'wldemo: frame 480x320 night=1 released=1')
                    qmp.mouse(178 - 490, 201 - 750)
                    shot('cursor-arrow')
                    key('t')
                    shot('cursor-text')
                    with Image.open(OUT / 'cursor-arrow.ppm') as arrow, Image.open(OUT / 'cursor-text.ppm') as text:
                        box = (155, 178, 202, 225)
                        if arrow.crop(box).tobytes() == text.crop(box).tobytes():
                            raise RuntimeError('Changing pointer shape did not repaint the cursor')
                    key('b')
                    wait_pixel('cursor-bitmap', (174, 195), (100, 243, 57))
                    key('g')
                    qmp.mouse(0, 0, 1)
                    wait_pixel('icon-start', (198, 217), (228, 112, 35))
                    qmp.mouse(32, 24)
                    wait_pixel('icon-moved', (230, 241), (228, 112, 35))
                    qmp.mouse(0, 0, 0)
                    wait_pixel('icon-released', (230, 241), (228, 112, 35), False)
                    qmp.mouse(-32, -24)
                    key('r')
                    qmp.mouse(0, 0, 1)
                    wait(b'resizing=1')
                    qmp.mouse(60, 40)
                    qmp.mouse(0, 0, 0)
                    wait(b'wldemo: size 540x360 max=0 fullscreen=0 resizing=0')
                    shot('client-resize')
                close_start = len(output)
                key('meta_l-w')
                wait(b'wayland: child reaped status=0')
                # A complete compositor retirement may interrupt the final
                # client write. Keep the raw log for the PID checks below.
                closing = re.sub(rb'deskd: retired pid=\d+\r?\n', b'', output[close_start:])
                if b'wldemo: closed' not in closing:
                    raise RuntimeError('Missing Wayland client close notification')
                wait(b'deskd: child-exit')
                exit_desktop()
                check_window_lifetimes(output[desktop_start:])

                serial.sendall(b'run /fat/bin/deskd --bundle /fat/apps/Weston.app\n')
                wait(b'wayland: eight frames submitted')
                shot('weston')
                shot('weston-next')
                with Image.open(OUT / 'weston.ppm') as first, Image.open(OUT / 'weston-next.ppm') as second:
                    first.save(OUT / 'weston.png')
                    # Compare the interior of the window, excluding title, cursor and clock.
                    box = (65, 140, 475, 385)
                    a, b = first.crop(box), second.crop(box)
                    if sum(x != y for x, y in zip(a.tobytes(), b.tobytes())) < 50000:
                        raise RuntimeError('Weston frames did not change')
                key('esc')
                wait(b'simple-shm exiting')
                wait(b'wayland: child reaped status=0')
                wait(b'deskd: child-exit')
                wait(b'status=0 ')
                exit_desktop()
                check_retirements(output[desktop_start:])

                if args.qt:
                    serial.sendall(b'run /fat/bin/deskd --bundle /fat/apps/HelloQt.app\n')
                    wait(b'deskd: opened pid=')
                    wait(b'wayland: eight frames submitted')
                    shot('qt-widgets')
                    initial = check_qt_frame('qt-widgets')

                    def greeting(name, expected, previous):
                        # Check the actual xdg_toplevel title, then wait for
                        # the desktop to present the matching frame.
                        wait(b'wayland-test: title=[' + expected + b']', 8)
                        deadline = time.monotonic() + 8
                        while time.monotonic() < deadline:
                            shot(name)
                            current = check_qt_frame(name)
                            # Require a repaint in the title, heading and line edit.
                            if all(sum(a != b for a, b in zip(old, new)) >= 100
                                   for old, new in zip(previous, current)):
                                return current
                        raise RuntimeError(f'Missing Qt greeting repaint in {name}')

                    # Exercise the guest's Wayland keymap, not host text injection.
                    for code in ('shift-q', 't', 'spc', 'caps_lock', 'w', 'caps_lock',
                                 'i', 'd', 'g', 'e', 't', 'x', 'backspace', 's', 'shift-1', 'ret'):
                        key(code)
                    typed = greeting('qt-typed', b'Hello, Qt Widgets!', initial)
                    key('ctrl-a')
                    key('backspace')
                    # Initial desktop pointer is at (24, 56).
                    qmp.mouse(156, 274)
                    qmp.mouse(0, 0, 1)
                    qmp.mouse(0, 0, 0)
                    greeting('qt-clicked', b'Hello, SrvrOS', typed)
                    key('meta_l-w')
                    wait(b'wayland: child reaped status=0')
                    wait(b'deskd: child-exit')
                    wait(b'status=0 ')
                    exit_desktop()
                    check_retirements(output[desktop_start:], expected=4)
                    if any(warning in output for warning in (
                            b'creating placeholder screen', b'QStandardPaths: wrong permissions',
                            b'XDG_RUNTIME_DIR not set', b'QWaylandShmBuffer: failed')):
                        raise RuntimeError('Invalid Qt output or runtime directory')
                if args.extend:
                    def plug(on):
                        geometry = ['310', '190', '640', '0', '640', '800'] if on else ['0'] * 6
                        subprocess.run(['gdbus', 'call', '--session', '--dest', 'org.qemu',
                                        '--object-path', '/org/qemu/Display1/Console_1',
                                        '--method', 'org.qemu.Display1.Console.SetUIInfo',
                                        *geometry], check=True, timeout=5, stdout=subprocess.DEVNULL)

                    serial.sendall(b'run /fat/bin/deskd --bundle /fat/apps/Wayland.app\n')
                    wait(b'wldemo: output SRV-1 at 0,0 1280x800')
                    wait(b'wldemo: entered SRV-1')
                    plug(True)
                    wait(b'wldemo: output SRV-2 at 640,0 640x800')
                    # Keep the same surface size while crossing one edge at a time.
                    qmp.mouse(156, 24)
                    qmp.mouse(0, 0, 1)
                    qmp.mouse(250, 0, 1)
                    wait(b'wldemo: entered SRV-2')
                    qmp.mouse(420, 0, 1)
                    qmp.mouse(0, 0, 0)
                    wait(b'wldemo: left SRV-1')
                    plug(False)
                    wait(b'wldemo: left SRV-2')
                    wait(b'wldemo: removed SRV-2')
                    plug(True)
                    wait(b'wldemo: output SRV-2 at 640,0 640x800')
                    key('meta_l-w')
                    wait(b'wayland: child reaped status=0')
                    wait(b'deskd: child-exit')
                    exit_desktop()
                    check_retirements(output[desktop_start:], expected=5 if args.qt else 4)
                if args.editor:
                    start = len(output)
                    serial.sendall(b'run /fat/bin/deskd --bundle /fat/apps/QtEditor.app\n')
                    wait(b'wayland-test: title=[Untitled ')
                    wait(b'deskd: opened pid=')
                    wait(b'wayland-test: clipboard read 0 bytes')
                    if args.windows:
                        time.sleep(.6)
                        check_fullscreen('qt-editor')
                    key('q')
                    wait(b'wayland-test: title=[*Untitled')
                    for code in ('t', 'ret', 'o', 's', 'ctrl-a', 'ctrl-c'):
                        key(code)
                    wait(b'wayland-test: clipboard wrote 5 bytes')
                    # Leave the editor and return. Pasting now requires the
                    # native snapshot, even if Qt cached its original text.
                    key('ctrl-f')
                    wait(b'wayland-test: title=[Find]')
                    wait(b'parent=1')
                    wait(b'wayland-test: clipboard read 5 bytes')
                    shot('editor-find')
                    key('esc')
                    wait(b'wayland-test: clipboard read 5 bytes')
                    for code in ('ctrl-end', 'ret', 'ctrl-v'):
                        key(code)
                    shot('editor-text')
                    qmp.mouse(27, 62)
                    qmp.mouse(0, 0, 1)
                    qmp.mouse(0, 0, 0)
                    wait(b'wayland-test: popup mapped')
                    shot('editor-menu')
                    key('esc')
                    key('ctrl-s')
                    wait(b'parent=1')
                    wait(b'wayland-test: native picker mode=2 path=/fat/tmp')
                    if args.windows:
                        browse_folders('qt-picker')
                    path = ('slash', 'f', 'a', 't', 'slash', 't', 'm', 'p', 'slash', 'd', 'o', 'c', 'ret')
                    for code in path:
                        key(code)
                    # The clipboard refresh and the client's title change
                    # can arrive in either order after the native modal closes.
                    def wait_for_document(clipboard_size):
                        start = consumed
                        wait(b'wayland-test: title=[doc ')
                        marker = f'wayland-test: clipboard read {clipboard_size} bytes'.encode()
                        if marker not in output[start:consumed]:
                            wait(marker)

                    wait_for_document(5)
                    # Cancel a second Save As with a different name. The
                    # next regular Save must still replace the original.
                    key('ctrl-shift-s')
                    wait(b'wayland-test: native picker mode=2 path=/fat/tmp')
                    # The current basename is preselected in the native field.
                    key('ctrl-c')
                    key('z')
                    key('esc')
                    wait(b'wayland-test: clipboard read 3 bytes')
                    # Replace the same file, reopen it in a clean document
                    # and verify the resulting selection through deskd.
                    key('x')
                    wait(b'wayland-test: title=[*doc ')
                    key('ctrl-s')
                    wait(b'wayland-test: title=[doc ')
                    key('ctrl-n')
                    wait(b'wayland-test: title=[Untitled ')
                    key('ctrl-o')
                    wait(b'parent=1')
                    wait(b'wayland-test: native picker mode=1 path=/fat/tmp')
                    # A missing file must leave the picker open for correction.
                    for code in ('tab', 'z', 'z', 'z', 'ret'):
                        key(code)
                    wait(b'wayland-test: picker kept invalid target open')
                    # The file name copied during Save As survives cancellation.
                    for code in ('ctrl-a', 'ctrl-v', 'ret'):
                        key(code)
                    wait_for_document(3)
                    key('ctrl-a')
                    key('ctrl-c')
                    wait(b'wayland-test: clipboard wrote 12 bytes')
                    shot('editor-reopened')
                    key('meta_l-w')
                    wait(b'wayland: child reaped status=0')
                    wait(b'deskd: child-exit')
                    wait(b'status=0 ')
                    exit_desktop()
                    # Four modal children share their parent's bridge PID.
                    records = output[start:]
                    exits = re.findall(rb'deskd: child-exit pid=(\d+) status=0 ', records)
                    retired = re.findall(rb'deskd: retired pid=(\d+)\r?\n', records)
                    if len(exits) != 1 or retired != exits * 5:
                        raise RuntimeError('Missing Qt editor retirement')
                    for name in ('editor-find', 'editor-text', 'editor-menu', 'editor-reopened'):
                        with Image.open(OUT / f'{name}.ppm') as frame:
                            frame.save(OUT / f'{name}.png')
            except Exception:
                if qmp and process.poll() is None:
                    shot('failure')
                raise
            finally:
                if serial:
                    serial.close()
                if qmp:
                    qmp.stream.close()
                    qmp.sock.close()
                stop_process(process)
        volume = ExfatFixture((tmp / 'disk.exfat').read_bytes())
        if args.compose:
            for name in ('tmp/g', 'tmp/q'):
                text = volume.read(name)
                if text != 'é©'.encode():
                    raise RuntimeError(f'Incorrect Compose result in {name}: {text!r}')
        if args.gtk_deps:
            check_scene_support(output, volume)
        if args.gtk_editor and volume.read('tmp/note') != b'gtk\nos\ngtk\nosx':
            raise RuntimeError('Incorrect GTK editor file on the disposable disk')
        if args.editor and volume.read('tmp/doc') != b'qt\nos\nqt\nosx':
            raise RuntimeError('Incorrect Qt editor file on the disposable disk')
        if any(n.startswith(('wl-', 'reject-', 'weston-shared-', 'keymap-')) for n, _ in volume.entries(volume.read('tmp'))):
            raise RuntimeError('Leaked runtime directory or pool file')
        if args.save_demo:
            args.save_demo.mkdir()
            shutil.copyfile(tmp / 'pristine.exfat', args.save_demo / 'disk.exfat')
            shutil.copyfile(iso, args.save_demo / 'srvros.iso')
    print(f'Wayland desktop smoke passed. Evidence in {OUT}')


if __name__ == '__main__':
    main()
