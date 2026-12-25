"""Exercise Srvr Code's guest-local Node debugger through Silver and HTTP."""
from http.client import HTTPConnection
import json
from pathlib import Path
import shutil
import subprocess
import time

from node_linux_apps import App, LOCAL, expose_port
from node_npm_exec import read
from node_react import mounted
from node_runtime_smoke import read_for

SOURCE = Path('tools/fixtures/node-debug')
FILES = ('service.js', 'checkout.ts')


def stage_server(tmp, commands):
    commands.append('mkdir /server')
    for name in (*FILES, 'package.json', 'tsconfig.json'):
        shutil.copyfile(SOURCE / name, tmp / name)
        commands.append(f'write {name} /server/{name}')
    return ['server/' + name for name in FILES]


def exercise(app, qmp, captures, ports):
    def ctrl(key):
        qmp.call('human-monitor-command', {'command-line': 'sendkey ctrl-' + key})
        time.sleep(.3)

    def shot(name):
        time.sleep(.5)
        qmp.call('screendump', {'filename': str((captures / (name + '.png')).resolve()), 'format': 'png'})

    def pause(action, *expected):
        start = len(app.data)
        action()
        deadline = time.monotonic() + 150
        while time.monotonic() < deadline:
            app.data += read_for(app.serial, .4)
            if b'Node output ' in app.data[start:] and b' Stopped' in app.data[start:]:
                raise RuntimeError(f'Node stopped before pause: {app.data[-800:]!r}')
            for line in app.data[start:].decode(errors='replace').split('\n')[:-1]:
                if ' Paused ' in line and all(marker in line for marker in expected):
                    print('Inspector receipt', line, flush=True)
                    return
        shot('node-timeout')
        raise RuntimeError(f'expected pause {expected}: {app.data[-1200:]!r}')

    for name, port, line, ready, local, price, value, total in [
        ('service.js', ports[0], 5, 'Quotes', 'qty=6', 75, 'subtotal=450', 495),
        ('checkout.ts', ports[1], 10, 'Checkout', 'units=6', 80, 'amount=480', 360)
    ]:
        app.wait(f'Code {name} 1 Checked'.encode(), 300)
        ctrl('home')
        for _ in range(line - 1):
            qmp.key('down')
        qmp.key('f9')
        app.wait(f'Breakpoint {name}:{line}'.encode())
        pause(lambda: ctrl('g'), f'Paused {name}:1 ')
        ctrl('r')
        app.wait(f'Node output {ready} ready'.encode())
        http = HTTPConnection(LOCAL, port, timeout=90)
        try:
            pause(lambda: http.request('GET', '/?qty=6'), f'Paused {name}:{line} ', local)
            pause(lambda: qmp.key('ret'), f'price={price}')
            shot(name + '-locals')
            pause(lambda: ctrl('j'), f'Paused {name}:{line+1} ', value)
            shot(name + '-step')
            pause(lambda: ctrl('u'), f'Paused {name}:', f'total={total}')
            ctrl('r')
            response = http.getresponse()
            if response.status != 200 or json.load(response) != {'total': total}:
                raise RuntimeError('incorrect HTTP result for ' + name)
            print(name, 'HTTP 200 total', total, flush=True)
        finally:
            http.close()
        app.wait(f'Node {name} exit 0'.encode())
        qmp.key('esc')
        if name == FILES[0]:
            qmp.key('f6')
    ctrl('q')


def run(args, tmp, volume, image, captures, finish_editor):
    def disk(command):
        subprocess.run(['debugfs', '-w', '-R', command, volume.resolve()], cwd=tmp, check=True)

    if not args.interactive:
        marker = tmp / 'node-test'
        marker.write_text('trace fixture variables')
        disk('write node-test /code/node-test')
        if read(volume, '/code/node-test') != marker.read_bytes():
            raise RuntimeError('failed to enable fixture tracing')
    try:
        with mounted(args, tmp, image, volume, memory='1152M') as (serial, qmp):
            ports = [expose_port(qmp, p) for p in (3180, 3181)]
            app = App(serial, '--bundle /fat/apps/Code.app', program='deskd')
            if args.interactive:
                for name, port in zip(FILES, ports):
                    print(f'{name} after Ctrl G and Ctrl R visit http://{LOCAL}:{port}/?qty=6', flush=True)
            else:
                exercise(app, qmp, captures, ports)
            finish_editor(app, qmp, True, 86400 if args.interactive else 180)
    finally:
        if not args.interactive:
            disk('rm /code/node-test')
    if not args.interactive:
        for name in FILES:
            if read(volume, '/server/' + name) != (SOURCE / name).read_bytes():
                raise RuntimeError('debugger modified ' + name)
        listing = subprocess.check_output(['debugfs', '-R', 'ls /server', volume])
        if b'.srvr-code-' in listing:
            raise RuntimeError('temporary compiler output was left behind')
        print('Silver Node inspector JS and TS workflows passed')
