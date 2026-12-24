#!/usr/bin/env python3
"""Launch Srvr Code against real create-vite workspaces on a disposable disk."""
import argparse
from contextlib import contextmanager, nullcontext
from http.client import RemoteDisconnected
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import time

from node_frontend import get
from node_frontend_browser import browser
from node_linux_apps import App, LOCAL, expose_port
from node_npm_exec import check_cache, read
from node_react import (check_resolution, development, generator, install, mounted,
                        scaffold, seed, verify_templates)
from node_vite import npm, serve
from node_runtime_smoke import read_for

MAIN = 'typed/src/main.ts'
REACT = 'react-app/src/App.tsx'


def stage(args, tmp, volume, image):
    if args.from_workspace:
        if volume.exists():
            raise FileExistsError(volume)
        shutil.copyfile(args.from_workspace, volume)
        subprocess.run(['e2fsck', '-fn', volume], check=True)
    else:
        seed(args, tmp, volume)
        with mounted(args, tmp, image, volume) as (serial, _):
            scaffold(serial, args)
        with mounted(args, tmp, image, volume) as (serial, _):
            log = install(serial, args)
        check_resolution(volume, log, args)
    check_cache(volume, generator(args))
    verify_templates(volume)
    # Never replace files on the supplied disk. Stage into a private copy.
    files = {'screen': args.build / 'code-screen', 'rpc.mjs': args.app / 'rpc.mjs'}
    for name in ['code.mjs', 'view.mjs', 'language.mjs', 'dev.mjs']:
        files[name] = Path('userspace/code') / name
    commands = ['mkdir /code']
    for name, source in files.items():
        shutil.copyfile(source, tmp / name)
        commands.append(f'write {name} /code/{name}')
    commands.append('set_inode_field /code/screen mode 0100755')
    subprocess.run(['debugfs', '-w', '-f', '-', volume.resolve()], cwd=tmp,
                   text=True, input='\n'.join(commands) + '\n', check=True)
    for name, source in files.items():
        if read(volume, '/code/' + name) != source.read_bytes():
            raise RuntimeError(f'editor staging failed for {name}')


@contextmanager
def live(app, qmp, name, chromium):
    react = name == 'react-app'
    qmp.key('f5')
    app.wait(f'Vite ready {name} :5173'.encode(), timeout=420)
    port = expose_port(qmp, 5173)
    try:
        try:
            development(port, name, vite8=True)
        except RemoteDisconnected:
            # A cold dependency scan can outlive the initial connection.
            # Retry read-only requests once, retaining the guest transcript.
            print('Development connection closed, retrying GETs', flush=True)
            time.sleep(1)
            development(port, name, vite8=True)
        client = browser(chromium, port, False, title='Get started', react=react,
                         updated_title='SrvrOS Get started', low_memory=True) if chromium else nullcontext()
        with client:
            time.sleep(1.1)
            yield
        get(port, '/src/App.tsx' if react else '/src/main.ts', b'SrvrOS Get started')
        qmp.key('f5')
        app.wait(f'Vite stopped {name}'.encode(), timeout=180)
    except Exception:
        print(read_for(app.serial, 3).decode(errors='replace'), flush=True)
        raise
    finally:
        qmp.call('human-monitor-command', {
            'command-line': f'hostfwd_remove lan tcp:{LOCAL}:{port}'})


def exercise(app, qmp, captures, chromium):
    def shot(name):
        path = captures / (name + '.png')
        qmp.call('screendump', {'filename': str(path.resolve()), 'format': 'png'})
        if path.stat().st_size < 4096:
            raise RuntimeError(f'empty display at {name}')

    def ctrl(key):
        qmp.call('human-monitor-command', {'command-line': 'sendkey ctrl-' + key})
        time.sleep(.25)

    def typein(text):
        for ch in text:
            key = {' ': 'spc', '\n': 'ret', ':': 'semicolon', '=': 'equal', "'": 'apostrophe',
                   '.': 'dot', '(': '9', ')': '0', ';': 'semicolon'}.get(ch, ch.lower())
            qmp.key(key, ch.isupper() or ch in ':()')

    def wait(text):
        app.wait(text.encode(), timeout=240)

    def heading():
        ctrl('f')
        typein('Get')
        qmp.key('ret')
        typein('SrvrOS ')

    wait('Code main.ts 1 Checked')
    shot('start')
    typein('export const title: string = 1\n')
    wait('Checked TS2322')
    shot('typescript')
    qmp.key('f8')
    qmp.key('f1')
    wait('Hover const title: string')
    shot('hover')
    qmp.key('end')
    qmp.key('backspace')
    typein("'SrvrOS'\nexport const label = title.toUp")
    ctrl('spc')
    wait('Complete toUpperCase')
    shot('completion')
    qmp.key('ret')
    typein('()')
    wait('Code main.ts 76 Checked')
    with live(app, qmp, 'typed', chromium):
        heading()
        wait('Code main.ts 83 Checked')
        ctrl('s')
        wait('Code main.ts 83 Saved')
        shot('typescript-saved')
    qmp.key('f6')
    wait('Code App.tsx 1 Checked')
    typein('debugger;\n')
    wait('Oxlint eslint(no-debugger)')
    shot('oxlint')
    qmp.key('f2')
    wait('Quick fix applied')
    wait('Code App.tsx 12 Checked')
    with live(app, qmp, 'react-app', chromium):
        heading()
        wait('Code App.tsx 19 Checked')
        ctrl('s')
        wait('Code App.tsx 19 Saved')
        shot('react')
    # The default pointer starts in the middle of the 1280x800 framebuffer.
    for down in (True, False):
        qmp.call('input-send-event', {'events': [
            {'type': 'btn', 'data': {'button': 'left', 'down': down}}]})
        time.sleep(.1)
    wait('Cursor 14:')
    ctrl('z')
    wait('Code App.tsx 20 Checked')
    ctrl('y')
    wait('Code App.tsx 21 Checked')
    ctrl('q')
    app.finish(0, 'Code closed', timeout=180)
    for name, version in [('main.ts', 83), ('App.tsx', 19)]:
        if f'Code {name} {version} Checked' not in app.data.decode().splitlines():
            raise RuntimeError(f'unresolved diagnostics for {name}')


def applications(serial, qmp, chromium):
    for name in ['typed', 'react-app']:
        title = 'SrvrOS Get started'
        build = npm(serial, name, 'build')
        build.finish(0, timeout=1200)
        if b'dist/index.html' not in build.data:
            raise RuntimeError(f'missing build output for {name}')
        serve(serial, qmp, name, 'preview', chromium, title=title)


def test(args):
    image = args.build / 'frontend-registry.exfat'
    captures = args.build / 'code-captures'
    captures.mkdir(exist_ok=True)
    with tempfile.TemporaryDirectory(dir=args.build) as tmp:
        tmp = Path(tmp)
        volume = args.workspace or tmp / 'code.ext2'
        if args.reopen:
            subprocess.run(['e2fsck', '-fn', volume], check=True)
            read(volume, '/code/code.mjs')
        else:
            stage(args, tmp, volume, image)
        original = {name: read(volume, '/' + name) for name in (MAIN, REACT)}
        args.display = 'gtk' if args.interactive else 'none'
        with mounted(args, tmp, image, volume) as (serial, qmp):
            # The QEMU trace mode enables guest networking for the local
            # forward. A direct guest invocation defaults to loopback.
            app = App(serial, f'/vol/code/code.mjs --trace /vol {MAIN} {REACT}')
            if args.interactive:
                port = expose_port(qmp, 5173)
                print(f'Press F5 to serve the active project at http://{LOCAL}:{port}/', flush=True)
                app.finish(0, 'Code closed', timeout=86400)
                return
            exercise(app, qmp, captures, args.chromium)

        prefix = b"export const title: string = 'SrvrOS'\nexport const label = title.toUpperCase()\n"
        for name, first in [(MAIN, prefix), (REACT, b'\n')]:
            expected = first + original[name].replace(b'Get started', b'SrvrOS Get started', 1)
            if read(volume, '/' + name) != expected:
                raise RuntimeError(f'unexpected saved contents of {name}')
        print('Verified both source files after unmount', flush=True)
        with mounted(args, tmp, image, volume) as (serial, qmp):
            applications(serial, qmp, args.chromium)
        print('Graphical editor, development servers, builds and previews passed')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('iso', 'build', 'app'):
        parser.add_argument('--' + name, type=Path, required=True)
    parser.add_argument('--workspace', type=Path, help='retain the edited disk at a new path')
    parser.add_argument('--from-workspace', type=Path, help='copy a fresh M34 or M36 workspace')
    parser.add_argument('--interactive', action='store_true', help='drive the editor in a QEMU GTK window')
    parser.add_argument('--reopen', action='store_true', help='open an existing editor disk in place')
    parser.add_argument('--chromium', type=Path)
    parser.add_argument('--qemu', default=os.environ.get('QEMU', 'qemu-system-x86_64'))
    parser.add_argument('--kvm', action='store_true')
    parser.set_defaults(fresh=True, vite8=True, typescript7=True, registry=False, incremental=False, editor=False)
    options = parser.parse_args()
    if options.interactive and not options.workspace:
        parser.error('--interactive needs a --workspace path to retain edits')
    if options.reopen and (not options.interactive or options.from_workspace or not options.workspace.is_file()):
        parser.error('--reopen needs --interactive and an existing --workspace disk only')
    test(options)
