"""Exercise incremental development on freshly installed create-vite workspaces."""
from contextlib import nullcontext
import re
import time

from node_frontend import get
from node_frontend_browser import browser
from node_linux_apps import App, LOCAL, forward_port
from node_scaffold import CSI
from node_vite import npm
from node_workspaces import monitor


def live(serial, qmp, chromium, vite, development, name):
    react = name == 'react-app'
    app = App(serial, f'/vol/config/live.mjs {name}')
    port = forward_port(app, qmp, b'dev ready', expected_port=5173)
    try:
        development(port, name, vite8=True)
        client = browser(chromium, port, False, title='Get started', react=react) if chromium else nullcontext()
        with client:
            # ext2 stores modification times with one-second granularity.
            time.sleep(1.1)
            serial.sendall(b'edit\n')
            app.wait(b'source change observed')
            get(port, '/src/App.tsx' if react else '/src/main.ts', b'Edited on SrvrOS')
        serial.sendall(b'stop\n')
        app.finish(0, f'Vite {vite} {name}', f'dev closed {name}')
    finally:
        qmp.call('human-monitor-command', {
            'command-line': f'hostfwd_remove lan tcp:{LOCAL}:{port}'})


def references(serial, *, changed=None):
    command = 'cd /vol/react-app && ../node_modules/.bin/tsc -b --incremental --verbose --pretty false'
    app = App(serial, f'-c "{command}"', program='sh')
    app.finish(0, timeout=420)
    if changed is None:
        return  # Populate the incremental graph after the template's plain tsc -b.
    log = CSI.sub(b'', app.data)
    for project in (b'app', b'node'):
        config = rb'tsconfig\.' + project + rb'\.json'
        built = re.search(b'Building project .*' + config, log)
        current = re.search(b'Project .*' + config + b'.*is up to date', log)
        if bool(built) != (project == b'app' and changed) or bool(current) == bool(built):
            raise RuntimeError(f'unexpected incremental build decision for {project}')


def workflows(serial, qmp, chromium, vite, development):
    for script, marker in [
            ('watch', 'TypeScript incremental edit, rename, create and delete passed'),
            ('editor', 'TypeScript LSP hover, definition, completion and incremental diagnostics passed'),
            ('type-aware', 'Oxlint distinguished Promise and number return types')]:
        App(serial, f'/vol/config/{script}.mjs').finish(0, marker, timeout=600)
    lint = App(serial, '-c "cd /vol/react-app && npm run lint -- --type-aware"', program='sh')
    lint.finish(0, timeout=420)
    if b'Found 0 warnings and 0 errors' not in CSI.sub(b'', lint.data):
        raise RuntimeError('missing type-aware React lint result')
    for name in ('typed', 'react-app'):
        build = npm(serial, name, 'build')
        build.finish(0, timeout=1200)
        if b'dist/index.html' not in CSI.sub(b'', build.data):
            raise RuntimeError(f'missing {name} production build')
        live(serial, qmp, chromium, vite, development, name)
    # Keep the noEmit templates unchanged. Explicitly request incremental
    # metadata, then change the set of inputs to just the app project.
    references(serial)
    references(serial, changed=False)
    path = '/vol/react-app/src/added.ts'
    write = f"require('fs').writeFileSync('{path}','export const n = 1',{{flag:'wx'}})"
    App(serial, f'-e "{write}"', program='/fat/bin/node').finish(0)
    try:
        references(serial, changed=True)
    finally:
        remove = f"require('fs').unlinkSync('{path}')"
        App(serial, f'-e "{remove}"', program='/fat/bin/node').finish(0)
    references(serial, changed=True)
    references(serial, changed=False)
    monitor(serial, 'sync', b'sync: complete')
    if not chromium:
        print('Browser assertions skipped. Pass --chromium to check reload and Fast Refresh.')
