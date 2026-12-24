#!/usr/bin/env python3
"""Run the generated projects' own npm scripts with native esbuild on SrvrOS."""
import re

from node_frontend import arguments, get, test
from node_frontend_browser import browser
from node_linux_apps import App, LOCAL, expose_port
from node_runtime_smoke import read_for
from node_scaffold import CSI
from node_workspaces import monitor


def setup(serial):
    # Each JS client requires its exact service version. Use the package's
    # own installer to persist its path and run its binary version check.
    for prefix, version in [('web/', '0.25.12'), ('', '0.21.5')]:
        cmd = (f'export ESBUILD_BINARY_PATH=/fat/bin/esbuild-{version} && '
               f'node /vol/{prefix}node_modules/esbuild/install.js')
        App(serial, f'-c "{cmd}"', program='sh').finish(0, timeout=420)


def npm(serial, name, action):
    flags = '' if action == 'build' else ' -- --host 0.0.0.0 --strictPort'
    return App(serial, f'-c "cd /vol/{name} && npm run {action}{flags}"', program='sh')


def development(port, vue):
    get(port, '/', b'/@vite/client', b'/src/main.js')
    get(port, '/@vite/client', b'HMRContext')
    if vue:
        main = get(port, '/src/main.js', b'createApp', b'/src/App.vue')
        dep = re.search(rb'["\'](/[^"\']*\.vite/deps/vue\.js[^"\']*)["\']', main)
        if not dep:
            raise RuntimeError(f'expected optimized Vue import: {main[:500]!r}')
        get(port, dep[1].decode(), b'createApp')
        get(port, '/src/App.vue', b'You did it!', b'HelloWorld.vue', b'__vite__createHotContext')
    else:
        get(port, '/src/main.js', b'Hello Vite!', b'/src/counter.js')
        get(port, '/src/counter.js', b'function setupCounter')
        get(port, '/src/style.css', b'updateStyle')


def production(port, title):
    html = get(port, '/', b'/assets/')
    if b'/@vite/client' in html or b'/src/main.js' in html:
        raise RuntimeError('development HTML in preview')
    for ext in ('js', 'css'):
        asset = re.search(rb'"(/assets/index-[\w-]+\.' + ext.encode() + rb')"', html)
        if not asset:
            raise RuntimeError(f'missing {ext} in {html[:600]!r}')
        marker = title.encode() if ext == 'js' else b'{'
        get(port, asset[1].decode(), marker)


def serve(serial, qmp, name, action, chromium, *, title=None, check_dev=None):
    app = npm(serial, name, action)
    app.wait(b'to show help', timeout=420)
    dev = action == 'dev'
    guest_port = 5173 if dev else 4173
    if f':{guest_port}/'.encode() not in CSI.sub(b'', app.data):
        raise RuntimeError('Vite did not report the expected port')
    port = expose_port(qmp, guest_port)
    try:
        vue = name == 'vue-app'
        if dev:
            if check_dev:
                check_dev(port, name)
            else:
                development(port, vue)
        else:
            production(port, title or ('You did it!' if vue else 'Hello Vite!'))
        if chromium:
            with browser(chromium, port, vue, update=False, title=title):
                pass
        serial.sendall(b'q\r')
        app.finish(0, timeout=240)
    except Exception:
        print(read_for(serial, 2).decode(errors='replace'), flush=True)
        raise
    finally:
        qmp.call('human-monitor-command', {
            'command-line': f'hostfwd_remove lan tcp:{LOCAL}:{port}'})


def projects(serial, qmp, chromium):
    App(serial, '/vol/config/memory.cjs').finish(0, 'expanded mapping storage verified', timeout=360)
    App(serial, '--max-old-space-size=96 /vol/config/memory.cjs override',
        program='/fat/bin/node').finish(0, 'explicit heap limit verified')
    App(serial, '/vol/config/services.cjs').finish(
        0, 'native esbuild 0.25.12 transform and bundle verified',
        'native esbuild 0.21.5 transform and bundle verified', timeout=420)
    for name, version in [('web', '6.3.5'), ('vue-app', '5.4.21')]:
        serve(serial, qmp, name, 'dev', chromium)
        build = npm(serial, name, 'build')
        build.finish(0, timeout=600)
        output = CSI.sub(b'', build.data)
        if f'vite v{version}'.encode() not in output or b'dist/index.html' not in output:
            raise RuntimeError('missing Vite bundle output')
        monitor(serial, 'sync', b'sync: complete')
        serve(serial, qmp, name, 'preview', chromium)


if __name__ == '__main__':
    test(arguments(__doc__), exercise_projects=projects, setup=setup)
