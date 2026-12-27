"""Dedicated Chromium page for the guest's DevTools client."""
from contextlib import contextmanager
from http.client import HTTPConnection
import base64
import hashlib
import io
import json
import re
import tarfile
from urllib.request import urlopen
import socket
import subprocess
import time
from urllib.parse import urlsplit

from node_frontend_browser import chromium_session, command
from node_linux_apps import LOCAL, App, expose_port
from node_react import mounted, development
from node_npm_exec import read
from node_runtime_smoke import read_for


def stage_client(args, tmp, commands, files):
    """Stage the MIT-licensed ws client with the debugger, including its license."""
    archive = args.build / 'ws-8.19.0.tgz'
    integrity = 'blAT2mjOEIi0ZzruJfIhb3nps74PRWTCz1IjglWEEpQl5XS/UNama6u2/rjFkDDouqr4L67ry+1aGIALViWjDg=='
    if archive.exists():
        data = archive.read_bytes()
    else:
        with urlopen('https://registry.npmjs.org/ws/-/ws-8.19.0.tgz', timeout=60) as response:
            data = response.read()
    if hashlib.sha512(data).digest() != base64.b64decode(integrity):
        raise RuntimeError('ws archive does not match the pinned registry integrity')
    if not archive.exists():
        archive.write_bytes(data)
    commands.extend(['mkdir /code/ws', 'mkdir /code/ws/lib'])
    (tmp / 'ws/lib').mkdir(parents=True)
    with tarfile.open(fileobj=io.BytesIO(data), mode='r:gz') as package:
        for member in package:
            name = member.name.removeprefix('package/')
            if member.isfile() and re.fullmatch(r'LICENSE|index\.js|package\.json|lib/[a-z-]+\.js', name):
                source = tmp / ('npm-' + name.replace('/', '-'))
                source.write_bytes(package.extractfile(member).read())
                files['ws/' + name] = source


@contextmanager
def target(args, tmp, volume):
    # Only use the new, temporary ChromeDriver profile. Do not accept a port
    # or page id belonging to a running user browser.
    with chromium_session(args.chromium, low_memory=True, visible=args.interactive) as (driver, path, caps):
        port = int(caps['goog:chromeOptions']['debuggerAddress'].split(':')[-1])
        http = HTTPConnection(LOCAL, port, timeout=10)
        try:
            http.request('GET', '/json/list')
            pages = [p for p in json.load(http.getresponse()) if p['type'] == 'page']
        finally:
            http.close()
        if len(pages) != 1 or pages[0]['url'] not in ('about:blank', 'data:,'):
            raise RuntimeError('expected a single blank debugging page')
        page = urlsplit(pages[0]['webSocketDebuggerUrl']).path
        with socket.socket() as reserve:
            reserve.bind((LOCAL, 0))
            forward = reserve.getsockname()[1]
        cfg = dict(endpoint=f'ws://10.0.2.2:{port}{page}', origin=f'http://{LOCAL}:{forward}',
                   test=not args.interactive)
        config = tmp / 'debug.json'
        config.write_text(json.dumps(cfg))

        def disk(command):
            subprocess.run(['debugfs', '-w', '-R', command, volume.resolve()], cwd=tmp, check=True)

        # debugfs refuses an existing name, but can exit successfully.
        # Only clean up the temporary endpoint we staged ourselves.
        disk('write debug.json /code/debug.json')
        if read(volume, '/code/debug.json') != config.read_bytes():
            raise FileExistsError('Cannot stage the debugger in /code/debug.json')
        try:
            def evaluate(script):
                return command(driver, path + '/execute/sync', {'script': script, 'args': []})
            yield forward, evaluate
        finally:
            if read(volume, '/code/debug.json') == config.read_bytes():
                disk('rm /code/debug.json')


def exercise(app, qmp, captures, port, evaluate):
    def wait(marker, timeout=120):
        app.wait(marker.encode(), timeout=timeout)

    def shot(name):
        time.sleep(.6)
        qmp.call('screendump', {'filename': str((captures / (name + '.png')).resolve()), 'format': 'png'})

    def ctrl(key):
        qmp.call('human-monitor-command', {'command-line': 'sendkey ctrl-' + key})
        time.sleep(.3)

    def counter(expected):
        deadline = time.monotonic() + 150
        while time.monotonic() < deadline:
            text = evaluate("return document.querySelector('#counter, #root button')?.textContent")
            if text and text.lower() == 'count is ' + str(expected):
                print('Chromium verified count', expected, flush=True)
                return
            time.sleep(.5)
        raise RuntimeError(f'expected counter {expected}, got {text!r}')

    def next_pause(action):
        before = len(app.data)
        action()
        deadline = time.monotonic() + 60
        while time.monotonic() < deadline:
            app.data += read_for(app.serial, .4)
            for line in app.data[before:].decode(errors='replace').split('\n')[:-1]:
                if ' Paused ' in line:
                    print('Debugger receipt', line, flush=True)
                    return line
        shot('timeout')
        raise RuntimeError(f'no new pause: {app.data[-700:]!r}')

    wait('Code main.ts 1 Checked', 240)
    ctrl('p')
    for ch in 'setupCounter':
        qmp.key(ch.lower(), ch.isupper())
    wait('Search setupCounter ')
    qmp.key('ret')
    wait('Code counter.ts 1 Checked')
    for name, file, line in [('typed', 'counter.ts', 4), ('react-app', 'App.tsx', 10)]:
        qmp.key('f5')
        wait('Vite ready ' + name, 420)
        development(port, name, vite8=True)
        qmp.key('f12')
        wait('Debugger connected ' + name)
        wait('Mapped ' + file, 220)
        counter(0)
        if name == 'react-app':
            sites = re.search(rb'Executable App\.tsx ([0-9,]+)', app.data)
            lines = set(map(int, sites[1].split(b','))) if sites else set()
            # Different JSX transforms attribute the return to the fragment
            # or a JSX element. Stop after useState during the re-render.
            line = next((n for n in range(10, 27) if n in lines), 10)
        ctrl('home')
        for _ in range(line - 1):
            qmp.key('down')
        qmp.key('f9')
        wait(f'Bound {file}:{line}')
        shot(name + '-bound')

        def click():
            evaluate("setTimeout(() => document.querySelector('#counter, #root button').click(), 250)")

        receipt = next_pause(click)
        shot(name + '-breakpoint')
        if f'Paused {file}:{line} ' not in receipt or 'count=1' not in receipt:
            raise RuntimeError(receipt)
        if name == 'typed' and 'counter=0' not in receipt:
            raise RuntimeError(receipt)
        qmp.key('f9')
        wait(f'Removed {file}:{line}')
        if name == 'typed':
            receipt = next_pause(lambda: ctrl('j'))
            shot('typed-step')
            if 'Paused counter.ts:5 ' not in receipt or 'counter=1' not in receipt:
                raise RuntimeError(receipt)
        ctrl('r')
        counter(1)
        qmp.key('f12')
        time.sleep(.6)
        qmp.key('f5')
        wait('Vite stopped ' + name, 180)
        if name == 'typed':
            ctrl('w')
            wait('Code App.tsx 1 Closed counter.ts')
    ctrl('q')


def run(args, tmp, volume, image, captures, finish):
    with target(args, tmp, volume) as (port, evaluate):
        with mounted(args, tmp, image, volume) as (serial, qmp):
            expose_port(qmp, 5173, port)
            app = App(serial, '--bundle /fat/apps/Code.app', program='deskd')
            if args.interactive:
                print('F5 starts Vite. F12 attaches to the dedicated Chromium page.', flush=True)
            else:
                exercise(app, qmp, captures, port, evaluate)
            finish(app, qmp, True, 86400 if args.interactive else 180)
    print('Silver debugger session finished', flush=True)
