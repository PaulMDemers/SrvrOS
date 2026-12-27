"""Bundle the offline editor services and stage the optional Vue workspace."""
import io
import json
from pathlib import Path
import shutil
import subprocess
import tarfile

from node_npm_exec import read
from node_platform import cache_path, integrity
from node_react import TS7_GENERATOR

COMPONENT = 'vue-app/src/components/HelloWorld.vue'
TABS = ['typed/index.html', 'react-app/src/App.css', 'react-app/package.json', COMPONENT]


def bundle(build):
    source = Path('userspace/code/web')
    work = build / 'code-web'
    work.mkdir(exist_ok=True)
    for name in ['package.json', 'package-lock.json', 'service.mjs']:
        shutil.copyfile(source / name, work / name)
    npm = ['npm'] if shutil.which('npm') else ['node', str(Path('build/v8/src/deps/npm/bin/npm-cli.js').resolve())]
    subprocess.run(npm + ['ci', '--legacy-peer-deps', '--ignore-scripts', '--no-audit', '--no-fund'],
                   cwd=work, check=True)
    subprocess.run(['node_modules/.bin/esbuild', 'service.mjs', '--bundle', '--platform=node',
                    '--main-fields=module,main', '--target=node24', '--format=cjs', '--minify',
                    '--alias:@vue/compiler-sfc=./node_modules/@vue/compiler-sfc/dist/compiler-sfc.esm-browser.js',
                    '--outfile=web.cjs'], cwd=work, check=True)
    notices = work / 'web-licenses.txt'
    with notices.open('wb') as out:
        for path in sorted((work / 'node_modules').rglob('*')):
            if path.name.lower().startswith(('license', 'notice')) and path.is_file():
                out.write(str(path.relative_to(work)).encode() + b'\n' + path.read_bytes() + b'\n\n')
    return {'web.cjs': work / 'web.cjs', 'web-licenses.txt': notices}


def vue_project(volume, tmp, build, commands):
    entry = {'integrity': 'sha512-' + TS7_GENERATOR['create-vite'][1]}
    data = read(volume, '/' + str(cache_path(entry)))
    if integrity(data) != entry['integrity']:
        raise RuntimeError('invalid create-vite archive')
    project = tmp / 'vue-app'
    project.mkdir()
    with tarfile.open(fileobj=io.BytesIO(data), mode='r:gz') as archive:
        prefix = 'package/template-vue/'
        for member in archive:
            if not member.isfile() or not member.name.startswith(prefix):
                continue
            name = member.name[len(prefix):]
            dest = project / ('.' + name[1:] if name.startswith('_') else name)
            dest.parent.mkdir(exist_ok=True, parents=True)
            dest.write_bytes(archive.extractfile(member).read())
    package = project / 'package.json'
    package.write_text(json.dumps(dict(json.loads(package.read_text()), name='vue-app'), indent=2) + '\n')
    # Isolate Vue dependencies from the platform-specific guest Vite install.
    modules = build / 'code-web/node_modules'
    for dep in modules.iterdir():
        if dep.name.startswith(('.', '@esbuild', 'esbuild', 'vscode-', '@vscode', 'jsonc-parser')):
            continue
        shutil.copytree(dep, project / 'node_modules' / dep.name)
    for path in [project, *sorted(project.rglob('*'))]:
        name = path.relative_to(tmp).as_posix()
        commands.append(f'mkdir "/{name}"' if path.is_dir() else f'write "{name}" "/{name}"')


def exercise_web(app, qmp, captures, chromium):
    import time
    from node_frontend_browser import browser
    from node_linux_apps import LOCAL, expose_port
    from node_frontend import get
    from node_react import development

    def wait(text, timeout=240):
        app.wait(text.encode(), timeout=timeout)

    def ctrl(key):
        qmp.call('human-monitor-command', {'command-line': 'sendkey ctrl-' + key})
        time.sleep(.3)

    def typein(text):
        for ch in text:
            code = {'<': 'comma', '>': 'dot', ' ': 'spc', '}': 'bracket_right'}.get(ch, ch.lower())
            qmp.key(code, ch.isupper() or ch in '<>}')

    def shot(name):
        time.sleep(.6)
        qmp.call('screendump', {'filename': str((captures / (name + '.png')).resolve()), 'format': 'png'})

    def tab(file):
        qmp.key('f6')
        wait('Code ' + file + ' 1 Checked')

    def find(word):
        ctrl('home')
        ctrl('f')
        typein(word)
        qmp.key('ret')

    def server(name):
        qmp.key('f5')
        wait('Vite ready ' + name, 480)
        port = expose_port(qmp, 5173)
        try:
            vue = name == 'vue-app'
            if vue:
                get(port, '/', b'/@vite/client', b'/src/main.js', timeout=480)
                get(port, '/src/main.js', b'createApp', b'/src/App.vue', timeout=480)
                get(port, '/src/App.vue', b'HelloWorld.vue', timeout=480)
                get(port, '/src/components/HelloWorld.vue', b'Get started', b'__vite__createHotContext', timeout=480)
            else:
                development(port, name, vite8=True)
            if chromium:
                with browser(chromium, port, vue, title='Get started', react=name == 'react-app',
                             update=vue, updated_title='SrvrOS Get started', low_memory=True):
                    if vue:
                        find('Get')
                        typein('SrvrOS ')
                        ctrl('s')
            qmp.key('f5')
            wait('Vite stopped ' + name, 180)
        finally:
            qmp.call('human-monitor-command', {'command-line': f'hostfwd_remove lan tcp:{LOCAL}:{port}'})

    wait('Code main.ts 1 Checked')
    tab('App.tsx')
    for path, language, broken, word in zip(TABS, ['HTML', 'CSS', 'JSON', 'VUE'],
                                            ['<div>', '}', 'x', '<bad>'], ['title', 'color', 'name', 'count']):
        file = Path(path).name
        tab(file)
        typein(broken)
        wait(f'Code {file} {1 + len(broken)} Checked {language}')
        shot(language + '-problem')
        for _ in broken:
            ctrl('z')
        version = 1 + len(broken) * 2
        marker = f'Code {file} {version} Checked'
        wait(marker)
        if marker not in app.data.decode(errors='replace').splitlines():
            raise RuntimeError('unexpected diagnostics after undo: ' + marker)
        if language == 'HTML':
            typein('<sect')
            ctrl('spc')
            wait('Complete section')
            shot('HTML-complete')
            qmp.key('ret')
            for _ in range(6):
                ctrl('z')
            wait(f'Code {file} {version + 12} Checked')
        find(word)
        qmp.key('right')
        ctrl('i')
        wait(f'Code {file} {version + (12 if language == "HTML" else 0)} Hover ')
        shot(language + '-hover')
        qmp.key('esc')
    server('vue-app')
    qmp.key('f6')
    server('typed')
    qmp.key('f6')
    server('react-app')
    ctrl('q')


if __name__ == '__main__':
    bundle(Path('build/node-linux'))
