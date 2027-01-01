#!/usr/bin/env python3
"""Launch Srvr Code against real create-vite workspaces on a disposable disk."""
import argparse
import json
from contextlib import contextmanager, nullcontext
from http.client import RemoteDisconnected
import os
import re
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
COUNTER = 'typed/src/counter.ts'


def stage(args, tmp, volume, image, remote=None):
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
    files = {'pty': args.build / 'code-pty', 'screen': args.build / 'code-screen', 'rpc.mjs': args.app / 'rpc.mjs'}
    if remote:
        files['git-ca.pem'] = remote.ca
    else:
        # Use the same public roots as the pinned Node runtime.
        roots = Path('ports/upstream/node/src/node_root_certs.h').read_text()
        pem = ''.join(json.loads(line.rstrip(',')) + ('\n' if 'END CERTIFICATE' in line else '')
                      for line in roots.splitlines() if line.startswith('"'))
        bundle = tmp / 'roots.pem'
        bundle.write_text(pem)
        files['git-ca.pem'] = bundle
    files['sequence'] = args.build / 'code-sequence'
    files['git'] = args.build / 'code-git'
    files['git.licenses'] = args.build / 'code-git.licenses'
    for name in ['code.mjs', 'view.mjs', 'language.mjs', 'dev.mjs', 'project.mjs', 'tools.mjs', 'debug.mjs', 'node-session.mjs', 'external.mjs', 'merge.mjs', 'git.mjs']:
        files[name] = Path('userspace/code') / name
    from node_code_web import bundle, vue_project, TABS
    files.update(bundle(args.build))
    tabs = [MAIN, REACT] + (TABS if args.web else [])
    commands = ['mkdir /code']
    if args.git:
        from node_code_history import stage as stage_git
        tabs = stage_git(tmp, commands, remote)
    if args.node_debug:
        from node_code_server import stage_server
        tabs = stage_server(tmp, commands)
    if args.silver:
        config = tmp / 'project.json'
        config.write_text(json.dumps({'files': tabs,
                                      'trace': True, 'compact': args.compact}))
        files['workspace.json'] = config
    if args.web:
        vue_project(volume, tmp, args.build, commands)
    from node_code_debug import stage_client
    stage_client(args, tmp, commands, files)
    for name, source in files.items():
        shutil.copyfile(source, tmp / name)
        commands.append(f'write {name} /code/{name}')
    commands.append('set_inode_field /code/pty mode 0100755')
    commands.append('set_inode_field /code/sequence mode 0100755')
    commands.append('set_inode_field /code/git mode 0100755')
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


def finish_editor(app, qmp, silver, timeout):
    if silver:
        app.wait(b'Code window closed', timeout=timeout)
        launch = re.search(rb'desktop-launch: app=0 pid=(\d+)', app.data)
        if not launch or b'desktop-bundle: launched id=srvros.code ' not in app.data:
            raise RuntimeError('Silver did not launch Code.app')
        app.wait(b'deskd: child-exit pid=' + launch[1] + b' status=0 ', timeout=60)
        qmp.call('human-monitor-command', {'command-line': 'sendkey ctrl-alt-esc'})
    app.finish(0, 'Code closed', timeout=timeout)


def exercise(app, qmp, captures, chromium, silver):
    def shot(name):
        time.sleep(.4)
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
                   '.': 'dot', '-': 'minus', '(': '9', ')': '0', ';': 'semicolon'}.get(ch, ch.lower())
            qmp.key(key, ch.isupper() or ch in ':()')

    def wait(text):
        app.wait(text.encode(), timeout=240)

    def heading():
        ctrl('f')
        typein('Get')
        qmp.key('ret')
        typein('SrvrOS ')

    def run_script(project, name, index):
        qmp.key('f7')
        wait('Scripts ' + project)
        for _ in range(index):
            qmp.key('down')
        shot(project + '-scripts-' + name)
        qmp.key('ret')
        marker = f'npm run {name} {project} exit '
        app.wait(marker.encode(), timeout=1200)
        shot(project + '-' + name)
        if (marker + '0').encode() not in app.data:
            raise RuntimeError(f'{project} {name} failed')
        qmp.key('f7')

    wait('Code main.ts 1 Checked')
    shot('start')
    if silver:
        # First Silver window starts at (32,64), with a 44px title bar.
        px, py = 24, 56

        def click(x, y):
            nonlocal px, py
            qmp.mouse(x - px, y - py)
            qmp.mouse(0, 0, 1)
            qmp.mouse(0, 0, 0)
            px, py = x, y

        qmp.key('f4')
        wait('Terminal prompt typed')
        typein('pwd\nnode -v\n')
        wait('Terminal Node v')
        shot('terminal')
        typein('exit\n')
        wait('Terminal typed exit 0')
        qmp.key('f4')
        ctrl('p')
        typein('setupCounter')
        wait('Search setupCounter ')
        shot('search')
        qmp.key('ret')
        wait('Match typed/src/counter.ts:')
        ctrl('w')
        wait('Closed counter.ts')
        click(340, 177)
        click(108, 210)
        wait('Browse typed')
        click(108, 314)
        wait('Browse src')
        click(133, 366)
        wait('Code counter.ts 1 Checked')
        typein('x')
        wait('Code counter.ts 2 Checked')
        ctrl('w')
        wait('Save or undo changes')
        click(340, 177)
        # The broken export in the unsaved tab must affect its importer.
        wait('Code main.ts 1 Checked TS2459')
        click(740, 177)
        wait('Code counter.ts 2 Switched')
        shot('tabs')
        ctrl('z')
        wait('Code counter.ts 3 Checked')
        ctrl('w')
        wait('Code App.tsx 1 Closed counter.ts')
        before = len(app.data)
        ctrl('tab')
        deadline = time.monotonic() + 60
        while b'Code main.ts 1 Checked' not in app.data[before:].splitlines():
            if time.monotonic() >= deadline:
                raise RuntimeError('Ctrl Tab did not return to a clean main.ts')
            app.data += read_for(app.serial, .4)
        shot('project')
    typein('export const title: string = 1\n')
    wait('Checked TS2322')
    shot('typescript')
    qmp.key('f8')
    if silver:
        ctrl('i')  # F1 belongs to Silver Help.
    else:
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
    if silver:
        run_script('typed', 'build', 1)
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
    if silver:
        # The heading can scroll the shorter Silver window. Fix the viewport
        # origin before targeting the 14th visible row.
        ctrl('home')
        click(640, 510)
    else:
        # The full-screen pointer starts in the middle of the framebuffer.
        for down in (True, False):
            qmp.call('input-send-event', {'events': [
                {'type': 'btn', 'data': {'button': 'left', 'down': down}}]})
            time.sleep(.1)
    wait('Cursor 14:')
    ctrl('z')
    wait('Code App.tsx 20 Checked')
    ctrl('y')
    wait('Code App.tsx 21 Checked')
    if silver:
        run_script('react-app', 'lint', 2)
        run_script('react-app', 'build', 1)
        click(1158, 84)  # Silver maximize control
        time.sleep(1)
        shot('maximized')
    ctrl('q')
    finish_editor(app, qmp, silver, 180)
    for name, version in [('main.ts', 83), ('App.tsx', 19)]:
        if f'Code {name} {version} Checked' not in app.data.decode().splitlines():
            raise RuntimeError(f'unresolved diagnostics for {name}')


def applications(serial, qmp, chromium, built):
    for name in ['typed', 'react-app']:
        title = 'SrvrOS Get started'
        if not built:
            build = npm(serial, name, 'build')
            build.finish(0, timeout=1200)
            if b'dist/index.html' not in build.data:
                raise RuntimeError(f'missing build output for {name}')
        serve(serial, qmp, name, 'preview', chromium, title=title)


def test(args):
    image = args.build / ('silver.exfat' if args.silver else 'frontend-registry.exfat')
    captures = args.build / ('silver-captures' if args.silver else 'code-captures')
    captures.mkdir(exist_ok=True)
    from devkit.git_fixture import fixture
    origin = fixture() if args.git and not args.interactive else nullcontext()
    with tempfile.TemporaryDirectory(dir=args.build) as tmp, origin as remote:
        tmp = Path(tmp)
        volume = args.workspace or tmp / 'code.ext2'
        if args.reopen:
            subprocess.run(['e2fsck', '-fn', volume], check=True)
            read(volume, '/code/code.mjs')
            if args.silver:
                args.compact = json.loads(read(volume, '/code/workspace.json')).get('compact', False)
                if args.debug:
                    read(volume, '/code/debug.mjs')
                    read(volume, '/code/ws/index.js')
        else:
            stage(args, tmp, volume, image, remote)
        original = {name: read(volume, '/' + name) for name in (MAIN, REACT, COUNTER)}
        if args.web and not args.interactive:
            from node_code_web import TABS, COMPONENT
            original.update({name: read(volume, '/' + name) for name in TABS})
            if args.chromium:
                original[COMPONENT] = original[COMPONENT].replace(b'Get started', b'SrvrOS Get started', 1)
        args.display = 'gtk' if args.interactive else 'none'
        if args.git:
            from node_code_history import run
            return run(args, tmp, volume, image, captures, finish_editor, remote)
        if args.node_debug:
            from node_code_server import run
            return run(args, tmp, volume, image, captures, finish_editor)
        if args.debug:
            from node_code_debug import run
            return run(args, tmp, volume, image, captures, finish_editor)
        memory = '1152M' if args.compact or args.shared_exec else '2048M'
        if args.shared_exec:
            config = json.loads(read(volume, '/code/workspace.json'))
            if config.get('compact'):
                raise RuntimeError('shared executable test requires both language servers')
            print('Full Silver workspace, TypeScript and Oxlint, separate Vite process,', memory, flush=True)
        from node_code_server import attachment
        attach = attachment(args, tmp, volume) if args.node_inspector else nullcontext()
        with attach, mounted(args, tmp, image, volume, memory=memory) as (serial, qmp):
            # The QEMU trace mode enables guest networking for the local
            # forward. A direct guest invocation defaults to loopback.
            app = (App(serial, '--bundle /fat/apps/Code.app', program='deskd') if args.silver else
                   App(serial, f'/vol/code/code.mjs --trace /vol {MAIN} {REACT}'))
            if args.interactive:
                port = expose_port(qmp, 5173)
                print(f'Press F5 to serve the active project at http://{LOCAL}:{port}/', flush=True)
                finish_editor(app, qmp, args.silver, 86400)
                return
            if args.web:
                from node_code_web import exercise_web
                exercise_web(app, qmp, captures, args.chromium)
                finish_editor(app, qmp, True, 180)
                if args.shared_exec:
                    from node_exec_memory import verify_sharing
                    verify_sharing(serial, minimum=2 * 32768)
            else:
                exercise(app, qmp, captures, args.chromium, args.silver)
        if args.web:
            if any(read(volume, '/' + name) != data for name, data in original.items()):
                raise RuntimeError('unintended edits to the original workspace')
            print('Silver web language checks passed')
            return

        prefix = b"export const title: string = 'SrvrOS'\nexport const label = title.toUpperCase()\n"
        for name, first in [(MAIN, prefix), (REACT, b'\n')]:
            expected = first + original[name].replace(b'Get started', b'SrvrOS Get started', 1)
            if read(volume, '/' + name) != expected:
                raise RuntimeError(f'unexpected saved contents of {name}')
        if read(volume, '/' + COUNTER) != original[COUNTER]:
            raise RuntimeError('unintended edit to counter.ts')
        print('Verified both source files and unchanged counter.ts after unmount', flush=True)
        with mounted(args, tmp, image, volume) as (serial, qmp):
            applications(serial, qmp, args.chromium, args.silver)
        print('Graphical editor, development servers, builds and previews passed')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('iso', 'build', 'app'):
        parser.add_argument('--' + name, type=Path, required=True)
    parser.add_argument('--workspace', type=Path, help='retain the edited disk at a new path')
    parser.add_argument('--from-workspace', type=Path, help='copy a fresh M34 or M36 workspace')
    parser.add_argument('--shared-exec', action='store_true',
                        help='verify full web tooling and executable sharing in 1152 MiB')
    parser.add_argument('--compact', action='store_true', help='stage Silver without the separate Oxlint process')
    parser.add_argument('--web', action='store_true', help='include Vue and exercise web language support')
    parser.add_argument('--node-inspector', help='explicit WebSocket URL for interactive Ctrl H attach')
    parser.add_argument('--remote-map-base', help='trusted HTTP(S) base mirroring sourcemaps under remote-root')
    parser.add_argument('--remote-root', help='absolute package directory on the remote Node host')
    parser.add_argument('--git-credential', type=Path, help='private exact-origin credential record for an interactive Git session')
    parser.add_argument('--git', action='store_true', help='exercise Git staging and merge commits in Silver')
    parser.add_argument('--debug-console', action='store_true', help='exercise paused console history and completion in Silver')
    parser.add_argument('--debug-objects', action='store_true', help='exercise nested property and expression editing in Silver')
    parser.add_argument('--debug-edit', action='store_true', help='test paused variable and stack workflows in Silver')
    parser.add_argument('--node-debug', action='store_true', help='debug Node services, workers and a remote report in Silver')
    parser.add_argument('--debug', action='store_true', help='debug a private Chromium page in Silver')
    parser.add_argument('--silver', action='store_true')
    parser.add_argument('--interactive', action='store_true', help='drive the editor in a QEMU GTK window')
    parser.add_argument('--reopen', action='store_true', help='open an existing editor disk in place')
    parser.add_argument('--chromium', type=Path)
    parser.add_argument('--qemu', default=os.environ.get('QEMU', 'qemu-system-x86_64'))
    parser.add_argument('--kvm', action='store_true')
    parser.set_defaults(fresh=True, vite8=True, typescript7=True, registry=False, incremental=False, editor=False)
    options = parser.parse_args()
    if options.shared_exec and (not options.web or options.compact or options.interactive or not options.chromium):
        parser.error('--shared-exec requires --web --chromium and the full automated editor')
    if options.compact and (not options.silver or options.reopen or not (options.web or options.interactive)):
        parser.error('--compact needs a new Silver --web or --interactive disk')
    if options.web and (not options.silver or (options.debug and not options.interactive)):
        parser.error('--web requires --silver and runs separately from the automated debugger test')
    if (options.node_inspector or options.remote_root or options.remote_map_base) and not (
            options.interactive and options.node_inspector and options.remote_root and options.silver):
        parser.error('use --node-inspector and --remote-root together with --interactive --silver')
    if options.node_inspector and options.debug:
        parser.error('choose either Node or browser attachment for this session')
    if options.debug_console:
        options.debug_objects = True
    if options.debug_objects:
        options.debug_edit = True
    if options.debug_edit:
        if options.interactive:
            parser.error('use --node-debug for interactive debugging')
        options.node_debug = True
    if options.git_credential and not (options.git and options.interactive):
        parser.error('--git-credential requires --git --interactive')
    if options.git and (not options.silver or options.node_debug or options.debug or options.web or options.compact):
        parser.error('--git requires full --silver and runs separately from other suites')
    if options.node_debug and (not options.silver or options.debug or options.web or options.compact):
        parser.error('--node-debug requires full --silver and runs separately from --debug or --web')
    if options.debug and (not options.silver or not options.chromium):
        parser.error('--debug requires --silver and --chromium')
    if options.interactive and not options.workspace:
        parser.error('--interactive needs a --workspace path to retain edits')
    if options.reopen and (not options.interactive or options.from_workspace or not options.workspace.is_file()):
        parser.error('--reopen needs --interactive and an existing --workspace disk only')
    test(options)
