"""Exercise local and remote Node debugging through Silver."""
from contextlib import contextmanager, nullcontext
import base64
import re
import threading
from http.server import BaseHTTPRequestHandler, HTTPServer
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
FILES = ('service.js', 'checkout.ts', 'worker.js')
SHOP = Path('tools/fixtures/node-workspace')
ENTRIES = ['shop/packages/pricing/src/price.ts', 'shop/packages/orders/src/order.ts',
           'shop/packages/pricing/shipping.js', 'shop/packages/orders/dispatch.js',
           'shop/packages/orders/reject.js']


def stage_server(tmp, commands):
    commands.append('mkdir /server')
    for name in (*FILES, 'change.cjs', 'package.json', 'tsconfig.json', 'tsconfig.debug.json'):
        shutil.copyfile(SOURCE / name, tmp / name)
        commands.append(f'write {name} /server/{name}')
    commands.append('mkdir /shop')
    for path in sorted(SHOP.rglob('*')):
        dest = 'shop/' + str(path.relative_to(SHOP))
        if path.is_dir():
            commands.append('mkdir /' + dest)
            (tmp / dest).mkdir(parents=True, exist_ok=True)
        else:
            (tmp / dest).parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(path, tmp / dest)
            commands.append(f'write {dest} /{dest}')
    return ENTRIES + ['server/' + name for name in FILES]


def report_server(tmp):
    # Use the host Node TypeScript transform so generated lines differ from
    # the original interface-bearing file. Serve just the one sidecar.
    source = (SOURCE / 'remote.ts').read_text()
    transform = """const { stripTypeScriptTypes } = require('node:module')
const input = require('node:fs').readFileSync(0, 'utf8')
process.stdout.write(stripTypeScriptTypes(input, {
  mode: 'transform', sourceMap: true, sourceUrl: 'remote.ts'
}))"""
    generated = subprocess.check_output(['node', '--no-warnings', '-e', transform],
                                        input=source, text=True)
    code, marker, data = generated.rpartition('//# sourceMappingURL=data:application/json;base64,')
    if not marker:
        raise RuntimeError('missing Node TypeScript map')
    payload = json.loads(base64.b64decode(data))
    payload['sourcesContent'] = [source]
    body = json.dumps(payload).encode()
    (tmp / 'remote.js').write_text(code + '//# sourceMappingURL=remote.js.map\n')

    class Handler(BaseHTTPRequestHandler):
        def do_GET(self):
            if self.path != '/maps/remote.js.map':
                return self.send_error(404)
            self.send_response(200)
            self.send_header('Content-Type', 'application/json')
            self.send_header('Content-Length', str(len(body)))
            self.end_headers()
            self.wfile.write(body)

    http = HTTPServer((LOCAL, 0), Handler)
    threading.Thread(target=http.serve_forever, daemon=True).start()
    return http


@contextmanager
def attachment(args, tmp, volume):
    # Only the test owns a remote process. Interactive targets remain
    # under the user's control even if the VM exits unexpectedly.
    child = maps = None
    map_base = args.remote_map_base
    config = tmp / 'attach.json'
    staged = False
    try:
        if args.interactive:
            if not args.node_inspector:
                yield None
                return
            endpoint, root = args.node_inspector, args.remote_root
        else:
            maps = report_server(tmp)
            map_base = f'http://10.0.2.2:{maps.server_port}/maps/'
            rows = tmp / 'rows.json'
            rows.write_text(json.dumps([{'amount': x} for x in [30, 60, 90]]))
            child = subprocess.Popen(['node', '--inspect=127.0.0.1:0', tmp / 'remote.js', rows],
                                     stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
            banner = child.stderr.readline().strip()
            match = re.fullmatch(r'Debugger listening on ws://127\.0\.0\.1:(\d+/[a-f0-9-]+)', banner)
            if not match:
                raise RuntimeError('Linux Node inspector did not start')
            if child.stdout.readline().strip() != 'Report ready':
                raise RuntimeError('Remote report failed to initialize')
            endpoint, root = 'ws://10.0.2.2:' + match[1], str(tmp.resolve())
        listing = subprocess.check_output(['debugfs', '-R', 'ls -p /code', volume])
        if b'/attach.json/' in listing:
            raise FileExistsError('Refusing to replace an existing code/attach.json')
        config.write_text(json.dumps(dict(endpoint=endpoint, remoteRoot=root, mapBase=map_base)))
        subprocess.run(['debugfs', '-w', '-R', 'write attach.json /code/attach.json',
                        volume.resolve()], cwd=tmp, check=True)
        if read(volume, '/code/attach.json') != config.read_bytes():
            raise FileExistsError('Cannot stage code/attach.json')
        staged = True
        yield child
    finally:
        if child:
            if child.poll() is None:
                child.kill()
            child.wait()
        if maps:
            maps.shutdown()
            maps.server_close()
        if staged:
            subprocess.run(['debugfs', '-w', '-R', 'rm /code/attach.json', volume], check=True)


def exercise(app, qmp, captures, ports, remote, finish_editor):
    def ctrl(key):
        qmp.call('human-monitor-command', {'command-line': 'sendkey ctrl-' + key})
        time.sleep(.3)

    def shot(name):
        time.sleep(.5)
        qmp.call('screendump', {'filename': str((captures / (name + '.png')).resolve()), 'format': 'png'})

    def pause(action, *expected):
        start = len(app.data)
        action()
        deadline = time.monotonic() + 300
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

    def expression(text, result=None, log=False, watch=False):
        ctrl('e' if result or watch else 't')
        if log:
            qmp.key('tab')
        for c in text:
            qmp.key({'*': '8', '-': 'minus', '.': 'dot', '+': 'equal'}.get(c, c), c in '*+')
        qmp.key('ret')
        if result:
            app.wait(('Result ' + result).encode())

    def points(name, log, condition):
        ctrl('home')
        qmp.key('down')
        expression(log, log=True)
        app.wait(f'Logpoint {name}:2'.encode())
        qmp.key('down')
        expression(condition)
        app.wait(f'Condition {name}:3'.encode())

    def dispatch(cost):
        app.wait(f'Node output Dispatch ready {cost}'.encode())
        http = HTTPConnection(LOCAL, ports[2], timeout=30)
        try:
            http.request('GET', '/', headers={'Connection': 'close'})
            response = http.getresponse()
            if response.status != 200 or json.load(response) != {'cost': cost}:
                raise RuntimeError('wrong live dispatch cost')
            print('Dispatch HTTP 200', cost, flush=True)
        finally:
            http.close()

    def terminal(command):
        for ch in command:
            qmp.key({' ': 'spc', '/': 'slash', '.': 'dot'}.get(ch, ch))
        qmp.key('ret')

    def external_edit(mode):
        qmp.key('f4')
        app.wait(b'Terminal prompt orders')
        terminal('node /vol/server/change.cjs ' + mode)

    def watch_edit(entry, sibling, row, left, digit, line, value, output):
        live = entry == 'dispatch.js'
        if live:
            dispatch(17)
        else:
            app.wait(f'Node output Watching {entry} after exit 0'.encode())
        qmp.key('esc')
        qmp.key('f6', True)
        app.wait(f'Code {sibling} 1 Switched'.encode())
        ctrl('home')
        for _ in range(row - 1):
            qmp.key('down')
        qmp.key('end')
        for _ in range(left):
            qmp.key('left')
        qmp.key('backspace')
        qmp.key(digit)
        ctrl('home')
        qmp.key('down')
        qmp.key('ret')
        ctrl('z')
        ctrl('y')
        pause(lambda: ctrl('s'), f'Paused {entry}:1 ')
        app.wait(('Node output Changed packages/pricing/' + ('src/' if not live else '') + sibling).encode())
        app.wait(f'Relocated {sibling} 3,4'.encode())
        before = len(app.data)
        pause(lambda: ctrl('r'), f'Paused {sibling}:4 ', 'weight=6' if live else 'quantity=12')
        for expected in ([1, 2] if live else [50, 300]):
            marker = f'Node output [Logpoint {sibling}:3] {expected}\r\n'.encode()
            if marker not in app.data[before:]:
                raise RuntimeError(f'missing watch logpoint {marker!r}')
        if live:
            app.wait(b'Hit shipping.js:4 2')
        shot('watch-' + sibling)
        pause(lambda: ctrl('u'), f'Paused {entry}:{line} ', value)
        ctrl('r')
        app.wait(('Node output ' + output).encode())
        if live:
            dispatch(23)
        else:
            app.wait(b'Node output Watching order.ts after exit 0')
        pause(lambda: external_edit('shipping' if live else 'price'), f'Paused {entry}:1 ')
        app.wait(f'Reloaded external {sibling} 7'.encode())
        app.wait(f'External points {sibling} 4,5'.encode())
        pause(lambda: ctrl('r'), f'Paused {sibling}:5 ', 'weight=6' if live else 'quantity=12')
        app.wait(f'Log hit {sibling}:4 2'.encode())
        app.wait(f'Node output [Logpoint {sibling}:4] '.encode())
        ctrl('m')
        shot('external-' + sibling)
        qmp.key('esc')
        pause(lambda: ctrl('u'), f'Paused {entry}:{line} ', 'cost=29' if live else 'total=150')
        ctrl('r')
        if live:
            dispatch(29)
        else:
            app.wait(b'Node output Order total 150')
        # The terminal and editor now diverge from the same saved version.
        qmp.key('esc')
        qmp.key('f6', True)
        app.wait(f'Code {sibling} 7 Switched'.encode())
        ctrl('home')
        for _ in range(4 if live else 5):
            qmp.key('down')
        qmp.key('end')
        if not live:
            for _ in range(4):
                qmp.key('left')
        qmp.key('backspace')
        qmp.key('5' if live else '3')
        if live:
            ctrl('home')
            qmp.key('down')
            qmp.key('ret')
        external_edit('zones' if live else 'rates')
        app.wait(f'External conflict {sibling}'.encode())
        qmp.key('f4')
        ctrl('n')
        app.wait(f'Compare {sibling} conflicts {int(live)}'.encode())
        shot('diff-' + sibling)
        if live:
            qmp.key('ret')
            app.wait(b'Resolve every conflict before applying')
            qmp.key('b')
            shot('merge-base')
            qmp.key('b')
            qmp.key('2')
            app.wait(b'Conflict 1 chose disk')
            shot('merge-resolved')
        qmp.key('ret')
        app.wait(f'Merged {sibling}  Ctrl S to save'.encode())
        ctrl('z')
        ctrl('y')
        pause(lambda: ctrl('s'), f'Paused {entry}:1 ')
        log_line, stop_line = (6, 8) if live else (5, 6)
        pause(lambda: ctrl('r'), f'Paused {sibling}:{stop_line} ', 'weight=6' if live else 'quantity=12')
        app.wait(f'Log hit {sibling}:{log_line} 2'.encode())
        if live:
            app.wait(b'Hit shipping.js:8 2')
        shot('merged-' + sibling)
        pause(lambda: ctrl('u'), f'Paused {entry}:{line} ', 'cost=41' if live else 'total=202')
        ctrl('r')
        if live:
            dispatch(41)
        else:
            app.wait(b'Node output Order total 202')
        ctrl('k')
        app.wait(f'Node {entry} Stopped'.encode())
        qmp.key('esc')
        qmp.key('f6')

    app.wait(b'Code price.ts 1 Checked', 300)
    points('price.ts', 'units*rate', 'units-2')
    ctrl('m')
    app.wait(b'Breakpoints 2')
    qmp.key('spc')
    app.wait(b'Disabled price.ts:3')
    qmp.key('spc')
    app.wait(b'Enabled price.ts:3')
    qmp.key('ret')
    app.wait(b'Breakpoint price.ts:3')
    expression('units*rate', watch=True)
    app.wait(b'Watches 1')
    ctrl('x')
    app.wait(b'Exceptions uncaught')
    qmp.key('f6')
    app.wait(b'Code order.ts 1 Checked')
    ctrl('home')
    for _ in range(4):
        qmp.key('down')
    qmp.key('f9')
    app.wait(b'Breakpoint order.ts:5')
    ctrl('q')
    finish_editor(app, qmp, True, 180)
    app = App(app.serial, '--bundle /fat/apps/Code.app', program='deskd')
    app.wait(b'Debug settings 2 1 uncaught')
    app.wait(b'Code price.ts 1 Checked', 300)
    qmp.key('f6')
    app.wait(b'Code order.ts 1 Checked')
    pause(lambda: ctrl('g'), 'Paused order.ts:1 ')
    pause(lambda: ctrl('r'), 'Paused price.ts:3 ', 'quantity=12', 'rate=25', 'units*rate=300')
    shot('restored-watches')
    app.wait(b'Node output [Logpoint price.ts:2] 50')
    app.wait(b'Node output [Logpoint price.ts:2] 300')
    expression('quantity*rate', '300')
    shot('workspace-price')
    pause(lambda: ctrl('j'), 'Paused price.ts:4 ', 'gross=300')
    pause(lambda: ctrl('r'), 'Paused order.ts:5 ', 'total=240')
    shot('workspace-order')
    ctrl('m')
    app.wait(b'Breakpoints 3')
    qmp.key('delete')
    app.wait(b'Removed order.ts:5')
    qmp.key('esc')
    ctrl('x')
    app.wait(b'Exceptions all')
    pause(lambda: ctrl('r'), 'Paused order.ts:8 ', 'Exception RangeError: Order exceeds credit limit', 'total=240')
    shot('caught-order')
    ctrl('x')
    app.wait(b'Exceptions none')
    ctrl('r')
    app.wait(b'Node output Order total 240')
    app.wait(b'Node order.ts exit 0')
    app.wait(b'Node output Build emitted 2 JS')
    pause(lambda: ctrl('k'), 'Paused order.ts:1 ')
    app.wait(b'Node output Build emitted 0 JS')
    pause(lambda: ctrl('r'), 'Paused price.ts:3 ')
    pause(lambda: ctrl('u'), 'Paused order.ts:5 ', 'total=240')
    ctrl('r')
    watch_edit('order.ts', 'price.ts', 4, 4, '4', 5, 'total=225', 'Order total 225')
    app.wait(b'Node output Build emitted 1 JS price.js')

    app.wait(b'Code shipping.js 1 Checked')
    ctrl('e')
    qmp.key('up')
    qmp.key('delete')
    app.wait(b'Watches 0')
    expression('weight*2', watch=True)
    app.wait(b'Code shipping.js 1 Watches 1')
    points('shipping.js', 'items.length', 'weight')
    ctrl('m')
    app.wait(b'Breakpoints 4')
    qmp.key('h')
    qmp.key('2')
    qmp.key('ret')
    app.wait(b'Break from hit 2')
    qmp.key('esc')
    qmp.key('f6')
    app.wait(b'Code dispatch.js 1 Checked')
    pause(lambda: ctrl('k'), 'Paused dispatch.js:1 ')
    pause(lambda: ctrl('r'), 'Paused shipping.js:3 ', 'weight=6', 'weight*2=12')
    app.wait(b'Node output [Logpoint shipping.js:2] 1')
    app.wait(b'Node output [Logpoint shipping.js:2] 2')
    app.wait(b'Hit shipping.js:3 1')
    app.wait(b'Hit shipping.js:3 2')
    ctrl('m')
    app.wait(b'Log hit shipping.js:2 2')
    shot('breakpoint-manager')
    qmp.key('up')
    qmp.key('r')
    app.wait(b'Reset hits shipping.js:2')
    qmp.key('down')
    qmp.key('r')
    app.wait(b'Reset hits shipping.js:3')
    qmp.key('ret')
    app.wait(b'Breakpoint shipping.js:3')
    expression('weight*2', '12')
    shot('evaluate-shipping')
    pause(lambda: ctrl('j'), 'Paused shipping.js:4 ', 'postage=17')
    shot('workspace-shipping')
    pause(lambda: ctrl('u'), 'Paused dispatch.js:5 ', 'cost=17')
    ctrl('r')
    app.wait(b'Node output Dispatch cost 17')
    watch_edit('dispatch.js', 'shipping.js', 3, 0, '3', 5, 'cost=23', 'Dispatch cost 23')

    app.wait(b'Code reject.js 1 Checked')
    ctrl('e')
    qmp.key('up')
    qmp.key('delete')
    app.wait(b'Code reject.js 1 Watches 0')
    ctrl('x')
    app.wait(b'Code reject.js 1 Exceptions uncaught')
    pause(lambda: ctrl('g'), 'Paused reject.js:1 ')
    pause(lambda: ctrl('r'), 'Paused reject.js:4 ', 'Exception RangeError: Shipping exceeds budget', 'cost=11', 'budget=3')
    shot('uncaught-shipping')
    ctrl('r')
    app.wait(b'Node reject.js exit 1')
    qmp.key('esc')
    ctrl('x')
    app.wait(b'Code reject.js 1 Exceptions all')
    ctrl('x')
    app.wait(b'Code reject.js 1 Exceptions none')
    qmp.key('end')
    qmp.key('spc')
    external_edit('conflict')
    app.wait(b'External conflict reject.js')
    terminal('exit')
    app.wait(b'Terminal orders exit 0')
    qmp.key('f4')
    ctrl('s')
    app.wait(b'File changed on disk. Save cancelled.')
    shot('external-conflict')
    ctrl('shift-r')
    app.wait(b'Confirm reload')
    ctrl('shift-r')
    app.wait(b'Reloaded external reject.js 3')
    qmp.key('f6')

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
        qmp.key('f6')
    app.wait(b'Node output Compiling checkout.ts with tsconfig.debug.json')
    app.wait(b'Code worker.js 1 Checked')
    ctrl('home')
    for _ in range(4):
        qmp.key('down')
    qmp.key('f9')
    app.wait(b'Breakpoint worker.js:5')
    pause(lambda: ctrl('g'), 'Paused worker.js:1 ')
    pause(lambda: ctrl('r'), 'Paused worker.js:1 ', 'Worker ')
    ctrl('l')
    app.wait(b'Thread Main')
    ctrl('l')
    app.wait(b'Thread Worker ')
    pause(lambda: ctrl('r'), 'Paused worker.js:5 ', 'Worker ', 'count=7')
    pause(lambda: qmp.key('ret'), 'rate=12', 'credit=4')
    expression('count*order.rate', '84')
    shot('worker-locals')
    pause(lambda: ctrl('j'), 'Paused worker.js:6 ', 'gross=84')
    ctrl('r')
    app.wait(b'Node output Invoice due 80')
    app.wait(b'Node worker.js exit 0')
    qmp.key('esc')
    # The report script exists only on the inspector host.
    ctrl('h')
    app.wait(b'Remote inspector connected')
    app.wait(b'Remote source remote.ts ')
    ctrl('o')
    app.wait(b'Remote sources 1')
    qmp.key('ret')
    app.wait(b'Loaded remote.ts')
    ctrl('s')
    app.wait(b'Read-only remote source')
    ctrl('home')
    for _ in range(8):
        qmp.key('down')
    qmp.key('f9')
    # The inspector acknowledgement can supersede the transient F9 status.
    app.wait(b'Inspector bound remote.ts:9')

    def request_report():
        remote.stdin.write('report\n')
        remote.stdin.flush()

    pause(request_report, 'Paused remote.ts:9 ', 'count=3')
    pause(lambda: ctrl('j'), 'Paused remote.ts:10 ', 'total=180')
    expression('total-count', '177')
    shot('remote-step')
    qmp.key('f12')
    app.wait(b'Debugger disconnected')
    stdout, _ = remote.communicate(timeout=30)
    if remote.returncode or json.loads(stdout) != {'count': 3, 'total': 180, 'average': 60}:
        raise RuntimeError('incorrect remote report after detach')
    print('Linux Node completed report after guest detach', flush=True)
    lines = app.data.decode(errors='replace').splitlines()
    for name in ENTRIES:
        base = Path(name).name
        if f'Code {base} 1 Checked' not in lines:
            raise RuntimeError('workspace diagnostics for ' + base)
    ctrl('q')
    return app


def edit_workflow(app, qmp, captures, port, objects, console):
    def key(name):
        if '-' in name:
            qmp.call('human-monitor-command', {'command-line': 'sendkey ' + name})
            time.sleep(.3)
        else:
            qmp.key(name)

    def action(name, *markers, timeout=100):
        start = len(app.data)
        key(name)
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            app.data += read_for(app.serial, .4)
            lines = app.data[start:].decode(errors='replace').splitlines(keepends=True)
            for line in lines:
                if not line.endswith('\n'):
                    continue
                if all(marker in line for marker in markers):
                    print(line.strip(), flush=True)
                    return
                if any(word in line for word in ('Edit failed', 'Read only.', 'Code window closed', 'Inspect failed')):
                    raise RuntimeError(line)
        raise RuntimeError(f'expected {markers}: {app.data[-1500:]!r}')

    def shot(name):
        time.sleep(.5)
        qmp.call('screendump', {'filename': str((captures / (name + '.png')).resolve()), 'format': 'png'})

    app.wait(b'Code price.ts 1 Checked', 300)
    key('down')
    action('f9', 'Breakpoint price.ts:2')
    action('ctrl-m', 'Breakpoints 1')
    action('f', 'Breakpoints file 1')
    action('d', 'Breakpoints disable 1')
    action('e', 'Breakpoints enable 1')
    shot('debug-point-group')
    action('i', 'Edit breakpoint price.ts:2')
    for ch in 'units':
        key(ch)
    action('ret', 'Condition price.ts:2')
    action('f6', 'Code order.ts 1 Checked')
    action('ctrl-g', 'Paused order.ts:1', timeout=300)
    action('ctrl-r', 'Paused price.ts:2', 'units=2')
    action('ctrl-r', 'Paused price.ts:2', 'units=12')
    action('s', 'Project stack 2')
    shot('debug-project-stack')
    action('tab', 'Runtime stack ')
    shot('debug-runtime-stack')
    action('tab', 'Project stack 2')
    key('down')
    action('ret', 'Paused order.ts:4')
    action('left', 'Paused price.ts:2', 'units=12')
    if console:
        action('c', 'Debug console price.ts')
        key('u')
        key('n')
        action('tab', 'Console complete units')
        qmp.key('8', True)
        key('r')
        action('tab', 'Console complete rate')
        action('ret', 'Console result 300')
        key('z')
        action('ret', 'Console error ReferenceError')
        action('up', 'Console history 1')
        action('up', 'Console history 0')
        shot('debug-console-history')
        action('esc', 'Console closed')
    action('v', 'Edit variable units')
    if objects:
        action('tab', 'Expression mode')
        for ch in 'units':
            key(ch)
        qmp.key('equal', True)
        action('3', 'Expression mode', 'Input length 7')
        shot('debug-expression-edit')
    else:
        key('1')
        key('5')
        shot('debug-variable-edit')
    action('ret', 'Variable units = 15')
    action('ctrl-j', 'Paused price.ts:3', 'quantity=15')
    if console:
        action('c', 'Debug console price.ts')
        action('up', 'Console history 1')
        action('up', 'Console history 0')
        action('ret', 'Console result 375')
        shot('debug-console-pricing')
        action('esc', 'Console closed')
    action('ctrl-x', 'Exceptions uncaught')
    action('ctrl-x', 'Exceptions all')
    action('ctrl-r', 'Paused order.ts:8', 'RangeError', 'total=300')
    action('x', 'Inspect Exception', 'Caught', 'RangeError: Order exceeds credit limit')
    shot('debug-exception')
    key('esc')
    action('ctrl-x', 'Exceptions none')
    key('ctrl-r')
    app.wait(b'Node output Order total 300')
    app.wait(b'Node order.ts exit 0')
    key('esc')
    action('f6', 'Code shipping.js 1 Checked')
    key('down')
    action('f9', 'Breakpoint shipping.js:2')
    action('ctrl-m', 'Breakpoints 2')
    action('f', 'Breakpoints file 1')
    action('f', 'Breakpoints all 2')
    action('t', 'Breakpoints reset 2')
    key('esc')
    action('f6', 'Code dispatch.js 1 Checked')
    action('ctrl-g', 'Paused dispatch.js:1')
    action('ctrl-r', 'Paused shipping.js:2')
    action('ctrl-r', 'Paused shipping.js:2')
    if objects:
        if console:
            action('c', 'Debug console shipping.js')
            for ch in ['i', 't']:
                key(ch)
            action('tab', 'Console complete items')
            for ch in ['bracket_left', '0', 'bracket_right', 'dot', 'k']:
                key(ch)
            action('tab', 'Console complete kg')
            shot('debug-console-completion')
            action('ret', 'Console result 2')
            action('esc', 'Console closed')
        action('ret', 'Properties items ')
        key('down')
        action('ret', 'Properties 0 ')
        key('down')
        action('v', 'Edit property kg')
        key('3')
        action('ret', 'Property kg = 3')
        action('v', 'Edit property kg')
        action('tab', 'Expression mode')
        for ch in 'items':
            key(ch)
        key('bracket_left')
        key('1')
        key('bracket_right')
        key('dot')
        key('k')
        key('g')
        qmp.key('8', True)
        action('2', 'Expression mode', 'Input length ' + str(len('items[1].kg*2')))
        shot('debug-property-expression')
        action('ret', 'Property kg = 8')
        shot('debug-property-updated')
        if console:
            action('c', 'Debug console shipping.js')
            action('up', 'Console history 0')
            action('ret', 'Console result 8')
            shot('debug-console-shipping')
            action('esc', 'Console closed')
        cost = 29
    else:
        action('v', 'Edit variable items')
        key('bracket_left')
        key('bracket_right')
        action('ret', 'Variable items = Array(0)')
        cost = 5
    action('ctrl-r', f'Node output Dispatch ready {cost}')
    http = HTTPConnection(LOCAL, port, timeout=30)
    try:
        http.request('GET', '/', headers={'Connection': 'close'})
        response = http.getresponse()
        if response.status != 200 or json.load(response) != {'cost': cost}:
            raise RuntimeError('incorrect edited dispatch result')
        print('Dispatch HTTP 200 cost', cost, flush=True)
    finally:
        http.close()
    action('ctrl-g', 'Node dispatch.js Stopped')
    key('esc')
    action('ctrl-m', 'Breakpoints 2')
    action('c', 'Confirm clear 2')
    action('ret', 'Breakpoints clear 2')
    key('esc')
    key('ctrl-q')


def run(args, tmp, volume, image, captures, finish_editor):
    def disk(command):
        subprocess.run(['debugfs', '-w', '-R', command, volume.resolve()], cwd=tmp, check=True)

    if not args.interactive:
        original = {str(path.relative_to(tmp)): path.read_bytes()
                    for path in (tmp / 'shop').rglob('*') if path.is_file()}
        original.update({'server/' + name: (tmp / name).read_bytes() for name in FILES})
        marker = tmp / 'node-test'
        marker.write_text('trace fixture variables')
        disk('write node-test /code/node-test')
        if read(volume, '/code/node-test') != marker.read_bytes():
            raise RuntimeError('failed to enable fixture tracing')
    try:
        target = nullcontext() if args.debug_edit else attachment(args, tmp, volume)
        with target as remote, mounted(
                args, tmp, image, volume, memory='1152M') as (serial, qmp):
            if not args.reopen:
                App(serial, '-C /vol/shop install --offline --no-audit --no-fund --ignore-scripts',
                    program='npm').finish(0, timeout=300)
            ports = [expose_port(qmp, p) for p in (3180, 3181, 3182)]
            app = App(serial, '--bundle /fat/apps/Code.app', program='deskd')
            if args.interactive:
                for name, port in zip((*FILES[:2], 'dispatch.js'), ports):
                    print(f'{name} after Ctrl G and Ctrl R visit http://{LOCAL}:{port}/?qty=6', flush=True)
            elif args.debug_edit:
                edit_workflow(app, qmp, captures, ports[2], args.debug_objects, args.debug_console)
            else:
                app = exercise(app, qmp, captures, ports, remote, finish_editor)
            finish_editor(app, qmp, True, 86400 if args.interactive else 180)
    finally:
        if not args.interactive:
            disk('rm /code/node-test')
    if args.debug_edit:
        for name, data in original.items():
            if read(volume, '/' + name) != data:
                raise RuntimeError('variable editing changed source ' + name)
        settings = json.loads(read(volume, '/code/debug-state.json'))
        if settings['points'] or settings['exceptions'] != 'none':
            raise RuntimeError('unexpected persisted points or exception filter')
        print('Verified unchanged sources and cleared breakpoint settings')
        return
    if not args.interactive:
        original[ENTRIES[0]] = original[ENTRIES[0]].replace(b'gross / 5', b'gross / 3').replace(b'quantity * rate', b'quantity * rate + 3')
        original[ENTRIES[2]] = original[ENTRIES[2]].replace(b'weight * 2', b'weight * 6').replace(b'  const postage', b'  // zone six\n  const postage')
        for name in [ENTRIES[0], ENTRIES[2]]:
            original[name] = original[name].replace(b'\n', b'\n  // external update\n\n  // revised schedule\n', 1)
        original[ENTRIES[2]] = original[ENTRIES[2]].replace(b'\n', b'\n\n', 1)
        original[ENTRIES[4]] += b'// updated externally\n'
        for name, data in original.items():
            if read(volume, '/' + name) != data:
                raise RuntimeError('debugger modified ' + name)
        for package, entry in [('pricing', 'price'), ('orders', 'order')]:
            root = '/shop/packages/' + package
            for suffix in ['.js', '.d.ts']:
                if not read(volume, root + '/dist/' + entry + suffix):
                    raise RuntimeError('missing workspace output')
            read(volume, root + '/tsconfig.tsbuildinfo')
        settings = json.loads(read(volume, '/code/debug-state.json'))
        points = {(p['file'], p['line']): p for p in settings['points']}
        for name, log, stop in [(ENTRIES[0], 4, 5), (ENTRIES[2], 5, 7)]:
            if points[name, log]['kind'] != 'Logpoint' or points[name, stop]['kind'] != 'Condition':
                raise RuntimeError('relocated points missing on disk')
        if points[ENTRIES[2], 7].get('from') != 2:
            raise RuntimeError('missing hit threshold')
        if settings['watches'] or settings['exceptions'] != 'none' or any(
                p['file'].startswith('remote:') or p['file'].endswith('/order.ts') for p in settings['points']):
            raise RuntimeError('unexpected persisted debug settings')
        listing = subprocess.check_output(['debugfs', '-R', 'ls /server', volume])
        if b'remote.js' in listing or b'remote.ts' in listing:
            raise RuntimeError('remote script written to guest disk')
        if b'.srvr-code-' in listing or b' dist ' in listing:
            raise RuntimeError('temporary compiler output was left behind')
        print('Silver Node inspector JS and TS workflows passed')
