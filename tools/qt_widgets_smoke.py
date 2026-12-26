#!/usr/bin/env python3
"""Run Linux Qt Widgets against the SrvrOS bridge and a test desktop."""
import argparse
import fcntl
import os
import re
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
    for app in ('hello', 'editor'):
        subprocess.run(['g++', '-std=c++17', '-fPIC', '-Wall', '-Werror', f'-I{prefix}/include',
                        f'-I{include}', *(f'-I{include}/{m}' for m in ('QtWidgets', 'QtGui', 'QtCore')),
                        ROOT / f'userspace/qt/{app}.cpp', f'-L{lib}', f'-Wl,-rpath-link,{lib}',
                        '-lQt6Widgets', '-lQt6Gui', '-lQt6Core', '-o', work / app], check=True)
    server = ['gcc', '-D_GNU_SOURCE', '-Wall', '-Werror', f'-I{WAYLAND}/include',
              '-idirafter', ROOT / 'shared/include', '-idirafter', ROOT / 'userspace/lib/include',
              '-idirafter', ROOT / 'build/sysroot/srvros/include']
    outputs = ROOT / 'userspace/wayland/outputs.c'
    subprocess.run([*server, outputs, ROOT / 'tools/test_wayland_outputs.c', '-l:libwayland-server.so.0',
                    '-l:libwayland-client.so.0', '-o', work / 'outputs'], check=True)
    subprocess.run([work / 'outputs'], check=True, timeout=5)
    clipboard = [ROOT / 'userspace/wayland/clipboard.c', ROOT / 'userspace/lib/src/desk_clipboard.c',
                 ROOT / 'userspace/deskd/clipboard.c']
    subprocess.run([*server, *clipboard, ROOT / 'tools/test_wayland_clipboard.c',
                    '-l:libwayland-server.so.0', '-l:libwayland-client.so.0',
                    '-o', work / 'clipboard'], check=True)
    subprocess.run([work / 'clipboard'], check=True, timeout=5)
    subprocess.run([*server, outputs, ROOT / 'userspace/wayland/bridge.c', ROOT / 'userspace/wayland/runtime.c',
                    ROOT / 'tools/test_qt_desktop.c', *clipboard,
                    *(WAYLAND / 'protocol' / f'{ext}.c' for ext in ('xdg', 'cursor', 'tablet')),
                    '-l:libwayland-server.so.0', '-o', work / 'bridge'], check=True)
    # The bridge passes an explicit environment. Keep Linux library paths
    # and Wayland tracing confined to this fixture's child process.
    for app in ('hello', 'editor'):
        wrapper = work / f'start-{app}'
        wrapper.write_text('#!/bin/sh\nexec ' + shlex.join([
            'env', f'LD_LIBRARY_PATH={lib}', f'QT_PLUGIN_PATH={plugins}',
            'QT_QPA_PLATFORM=wayland', 'QT_STYLE_OVERRIDE=Fusion',
            'QT_WAYLAND_DISABLE_WINDOWDECORATION=1', 'QT_WAYLAND_SHELL_INTEGRATION=xdg-shell',
            'WAYLAND_DEBUG=client', str(work / app)]) + '\n')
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

    # A collector needs a valid, unlocked lease AND an absent child. Use a
    # separate parent so retained cases don't interfere with normal launches.
    parent = work / 'stale'
    parent.mkdir()
    child = subprocess.Popen(['/bin/true'])
    child.wait()

    def lease(suffix, pid=child.pid):
        directory = parent / f'wl-run-{suffix}'
        directory.mkdir(0o700)
        marker = directory / '.srvros-wayland'
        marker.write_text(f'SrvrOS Wayland v1 {directory.name} {pid}\n')
        marker.chmod(0o600)
        return marker

    stale = lease('ABC123')
    locked = lease('locked')
    live = lease('active', os.getpid())
    extra = lease('client')
    payload = extra.parent / 'data'
    payload.write_text('keep')
    partial = lease('broken')
    partial.write_bytes(partial.read_bytes()[:-1])
    public = lease('access')
    public.parent.chmod(0o755)
    wrong = lease('rename')
    wrong.write_bytes(stale.read_bytes())
    unknown = parent / 'wl-run-absent'
    unknown.mkdir(0o700)
    linked = lease('linked')
    target = parent / 'target'
    linked.rename(target)
    linked.symlink_to(target)
    alias = lease('symbol')
    alias.parent.rename(parent / 'original')
    alias.parent.symlink_to(parent / 'original')
    shared = lease('shared')
    os.link(shared, parent / 'copy')
    retained = [live, extra, payload, partial, public, wrong, linked, target, alias, shared]
    expected = [p.read_bytes() for p in retained]
    with locked.open('r+') as handle:
        fcntl.lockf(handle, fcntl.LOCK_EX)
        if launch(probe, parent).returncode or stale.parent.exists() or not locked.exists():
            raise RuntimeError('Expected only the unlocked abandoned lease to be collected')
    if (launch(probe, parent).returncode or locked.parent.exists() or not unknown.is_dir()
            or not alias.parent.is_symlink() or not linked.is_symlink()
            or [p.read_bytes() for p in retained] != expected):
        raise RuntimeError('Stale runtime cleanup failed to preserve unrelated or live files')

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


def check_outputs(trace, log):
    # Qt can reuse object IDs after release. Split the trace by registry
    # lifetime, and check events on the specific bound resource each time.
    globals_ = list(re.finditer(r'wl_registry#\d+\.global\((\d+), "wl_output", 4\)', trace))
    if len(globals_) != 3 or len({m[1] for m in globals_}) != 3:
        raise RuntimeError(f'Expected primary, hotplug and reconnect, see {log}')
    primary, added, reconnected = globals_

    def binding(event, segment):
        match = re.search(r'\.bind\(' + event[1] + r', "wl_output", 4, new id .*?#(\d+)\)', segment)
        if not match:
            raise RuntimeError(f'Missing wl_output bind, see {log}')
        return 'wl_output#' + match[1]

    def events(segment, resource):
        return [m[1] for m in re.finditer(re.escape(resource) + r'\.(\w+)\(', segment)]

    main = binding(primary, trace)
    before = trace[added.start():reconnected.start()]
    after = trace[reconnected.start():]
    second = binding(added, before)
    back = binding(reconnected, after)
    initial = ['geometry', 'name', 'description', 'scale', 'mode', 'done']
    if (events(trace, main) != initial + ['mode', 'done', 'release']
            or events(before, second) != initial + ['geometry', 'done', 'release']
            or events(after, back) != initial + ['release']
            or trace.count(f'.enter({main})') != 1 or f'.leave({main})' in trace
            or before.count(f'.enter({second})') != 1 or before.count(f'.leave({second})') != 1
            or after.count(f'.enter({back})') != 1):
        raise RuntimeError(f'Unexpected output updates or surface membership, see {log}')
    for segment, resource, expected in [
        (before, second, ['.geometry(1280, 0,', '.name("SRV-2")', '.mode(3, 1024, 768, 0)',
                          '.geometry(-1024, 0,', '.done()', f'.enter({second})', f'.leave({second})',
                          f'.global_remove({added[1]})', '.release()']),
        (after, back, ['.geometry(-1024, 0,', '.name("SRV-2")', '.mode(3, 1024, 768, 0)',
                       '.done()', f'.enter({back})', '.release()'])
    ]:
        for event in expected:
            token = event if event.startswith(('.enter', '.leave', '.global_remove')) else resource + event
            _, found, segment = segment.partition(token)
            if not found:
                raise RuntimeError(f'Expected {token} in order, see {log}')


def run(work, editor=False):
    log = OUT / ('editor.log' if editor else 'protocol.log')
    env = {'TMPDIR': str(work), 'PATH': os.defpath}
    if editor:
        env['TEST_EDITOR'] = '1'
    with log.open('wb') as output:
        process = subprocess.Popen([work / 'bridge', work / ('start-editor' if editor else 'start-hello')],
                                   cwd=work, env=env,
                                   stdout=output, stderr=subprocess.STDOUT, start_new_session=True)
        try:
            status = process.wait(timeout=15)
        except subprocess.TimeoutExpired:
            os.killpg(process.pid, signal.SIGKILL)
            process.wait()
            raise RuntimeError(f'Qt did not finish, see {log}') from None
    trace = log.read_text(errors='replace')
    if editor:
        lines = ''.join(f'\nLine {i}' for i in range(1, 41))
        expected = f'SrvrOS • clipboard{lines}\nqt'.encode()
        required = ('.set_title("Untitled ', '.receive("text/plain', '.set_selection(', '.send("text/plain',
                    '.axis(', '.get_popup(', '.popup_done()', '.set_parent(', 'qt: dialog Save As',
                    'qt: dialog Open', 'qt: dialog Find', 'qt: dialog Unsaved changes',
                    'wayland: child reaped status=0')
        if (status or '.error(' in trace or trace.count('.get_popup(') < 2
                or trace.count('.axis(') < 2 or any(marker not in trace for marker in required)
                or any(work.glob('wl-run-*')) or (work / 'doc').read_bytes() != expected
                or (work / 'clipboard.txt').read_bytes() != expected):
            raise RuntimeError(f'Qt editor test failed, see {log}')

        def editor_frame(name):
            image = Image.frombytes('RGB', (480, 320), (work / f'{name}.rgb').read_bytes(), 'raw', 'BGRX')
            image.save(OUT / f'editor-{name}.png')
            return image

        bottom, scroll = editor_frame('bottom'), editor_frame('scroll')
        delta = ImageChops.difference(bottom, scroll).crop((10, 40, 180, 250))
        if sum(delta.convert('L').histogram()[1:]) < 300:
            raise RuntimeError('Editor did not scroll')
        for name in ('context', 'menu'):
            delta = ImageChops.difference(scroll, editor_frame(name)).crop((10, 40, 350, 250))
            if sum(delta.convert('L').histogram()[1:]) < 1500:
                raise RuntimeError(f'Missing editor popup in {name}')
        return
    required = ('qt: title Hello, qt', 'wayland: child reaped status=0', '.set_shape(',
                '.set_opaque_region(', '.set_window_geometry(', '.ack_configure(',
                '.name("SRV-1")', '.description("SrvrOS desktop")', '.scale(1)',
                '.mode(3, 1280, 800, 0)', '.mode(3, 1440, 900, 0)', '.enter(wl_output')
    check_outputs(trace, log)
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
        run(work, editor=True)
    print(f'Linux Qt Widgets bridge smoke passed. Frames and protocol log in {OUT}')


if __name__ == '__main__':
    main()
