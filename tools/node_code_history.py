"""Create a disposable conflicted repository, drive Silver and verify guest commits with Linux Git."""
from contextlib import nullcontext
from http.client import HTTPConnection
from devkit.git_credentials import credential_device, record
from pathlib import Path
import json
import os
import shutil
import subprocess
import time

from node_code_server import SHOP, ENTRIES
from node_linux_apps import App, LOCAL, expose_port
from node_react import mounted, monitor
from node_runtime_smoke import read_for

PRICE = 'packages/pricing/src/price.ts'
SHIP = 'packages/pricing/shipping.js'


def git(root, *args, check=True):
    env = dict(PATH=os.environ['PATH'], GIT_CONFIG_GLOBAL='/dev/null', GIT_CONFIG_NOSYSTEM='1')
    return subprocess.run(['git', *args], cwd=root, env=env, capture_output=True, check=check)


def stage(tmp, commands, remote=None):
    root = tmp / 'shop'
    shutil.copytree(SHOP, root)
    git(root, 'init', '-b', 'main', '--template=', '--object-format=sha1')
    git(root, 'config', 'user.name', 'Silver Fixture')
    git(root, 'config', 'user.email', 'fixture@example.invalid')
    git(root, 'config', 'core.filemode', 'false')
    (root / '.gitignore').write_text('node_modules/\ndist/\n*.tsbuildinfo\n.srvr-code-*\npackage-lock.json\n')
    price = root / PRICE
    original = price.read_text()
    price.write_text(original.replace('gross / 5', 'gross / 8'))
    git(root, 'add', '.')
    git(root, 'commit', '-m', 'base')
    git(root, 'checkout', '-b', 'discount')
    price.write_text(original)
    git(root, 'commit', '-am', 'discount')
    git(root, 'checkout', 'main')
    price.write_text(original.replace('gross / 5', 'gross / 4'))
    git(root, 'commit', '-am', 'pricing')
    if remote:
        remote.git('fetch', str(root.resolve()), '+main:refs/heads/main')
        git(root, 'config', 'remote.origin.url', remote.url)
    (root / SHIP).write_text((root / SHIP).read_text().replace('function shipping', 'function calculate')
                             .replace('weight * 2', 'weight * 3'))
    commands.append('mkdir /shop')
    for file in sorted(root.rglob('*')):
        path = file.relative_to(tmp)
        commands.append(f'mkdir /{path}' if file.is_dir() else f'write {path} /{path}')
    return ENTRIES[:4]


def exercise(app, qmp, captures, port, remote):
    def key(name):
        if '-' in name:
            qmp.call('human-monitor-command', {'command-line': 'sendkey ' + name})
            time.sleep(.3)
        else:
            qmp.key(name)

    def action(name, expected, timeout=100):
        start = len(app.data)
        if name:
            key(name)
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            app.data += read_for(app.serial, .4)
            lines = app.data[start:].decode(errors='replace')
            if expected in lines:
                print(lines.strip(), flush=True)
                return lines
            if 'Git error ' in lines.rpartition('\n')[0] or 'Code window closed' in lines:
                break
        raise RuntimeError(f'expected {expected!r}: {app.data[-1400:]!r}')

    def shot(name):
        time.sleep(.6)
        qmp.call('screendump', {'filename': str((captures / (name + '.png')).resolve()), 'format': 'png'})

    def commit(message):
        action('c', 'Git commit message')
        for ch in message:
            key('spc' if ch == ' ' else ch)
        action('ret', 'Git committed ')

    def merge():
        action('b', 'Git branches main')
        key('up')
        action('g', 'Git confirm merge discount')
        shot('git-merge-preview')
        action('ret', 'Git merge conflicted')

    app.wait(b'Code price.ts 1 Checked', 300)
    action('ctrl-shift-g', 'Git status main 1')
    action('y', 'Git history file 2')
    shot('git-file-history')
    key('down')
    action('ret', 'Git patch file ')
    shot('git-file-patch')
    key('esc')
    key('esc')
    action('t', 'Git history stash 0')
    action('n', 'Git confirm stash save')
    for ch in 'shipping':
        key(ch)
    action('ret', 'Git stash saved')
    action('r', 'Git status main 0')
    action('t', 'Git history stash 1')
    shot('git-stashes')
    action('ret', 'Git patch stash ')
    shot('git-stash-patch')
    key('esc')
    action('a', 'Git confirm stash apply')
    action('ret', 'Git stash applied')
    action('t', 'Git history stash 1')
    action('delete', 'Git confirm stash drop')
    action('ret', 'Git stash dropped')
    merge()
    action('a', 'Git confirm abort')
    shot('git-abort')
    action('ret', 'Git merge aborted')
    action('r', 'Git status main 1')
    merge()
    shot('git-status')
    action('ret', 'Git conflicts 1')
    shot('git-merge')
    action('2', 'Conflict 1 chose theirs')
    action('ret', 'Merged price.ts')
    action('ctrl-s', 'Saved')
    action('ctrl-shift-g', 'Git status main 2')
    action('s', 'Git staged ' + PRICE)
    commit('merge discount')
    action('b', 'Git branches main')
    action('n', 'Git new branch')
    for ch in 'topic':
        key(ch)
    action('ret', 'Git create topic')
    action('d', 'Git diff Working tree')
    key('esc')
    action('h', 'Git hunks 2')
    key('down')
    shot('git-hunks')
    action('ret', 'Git hunk staged 2')
    action('j', 'Git hunks 1')
    action('ret', 'Git hunk unstaged 1')
    action('h', 'Git hunks 2')
    action('ret', 'Git hunk staged 1')
    action('t', 'Git history stash 0')
    action('n', 'Git confirm stash save')
    action('ret', 'Git stash saved')
    action('r', 'Git status topic 0')
    action('t', 'Git history stash 1')
    action('p', 'Git confirm stash pop')
    action('ret', 'Git stash popped')
    shot('git-partial')
    commit('rename function')
    action('s', 'Git staged ' + SHIP)
    action('u', 'Git unstaged ' + SHIP)
    action('s', 'Git staged ' + SHIP)
    action('i', 'Git diff Staged')
    shot('git-staged')
    key('esc')
    commit('adjust shipping')
    action('v', 'Git history commits 6')
    shot('git-history')
    action('ret', 'Git patch commits ')
    shot('git-commit-patch')
    key('esc')
    key('esc')
    action('b', 'Git branches topic')
    key('up')
    shot('git-branches')
    action('ret', 'Git switch main')
    action('b', 'Git branches main')
    key('down')
    action('m', 'Git merge topic')
    action('b', 'Git branches main')
    key('down')
    action('delete', 'Git confirm delete topic')
    action('ret', 'Git delete topic')
    action('k', 'Git confirm authenticate')
    action('ret', 'Git credential enabled')
    action('p', 'Git confirm push')
    shot('git-push')
    action('ret', 'Git push origin/main')
    remote.pushed = remote.git('rev-parse', 'HEAD')
    if remote.git('log', '-1', '--format=%s') != 'adjust shipping':
        raise RuntimeError('missing pushed commit')
    remote.tip = remote.advance(SHIP, remote.git('show', 'HEAD:' + SHIP).replace('weight * 3', 'weight * 4'))
    action('f', 'Git confirm fetch')
    action('ret', 'Git fetch origin/main')
    action('l', 'Git confirm pull')
    action('ret', 'Git pull origin/main')
    def graph(subject=None):
        output = action('g', ' Git graph ')
        rows = json.loads(output.split('Git graph rows ')[-1].splitlines()[0])
        index = next(i for i, (title, refs) in enumerate(rows)
                     if (title == subject if subject else 'HEAD -> release' in refs))
        for i in range(index):
            action('down', 'Git selected ' + rows[i + 1][0][:20])

    action('b', 'Git branches main')
    action('n', 'Git new branch')
    for ch in 'release':
        key(ch)
    action('ret', 'Git create release')
    graph('merge discount')
    shot('git-graph')
    action('i', 'Git rebase plan 3')
    action('down', 'Git plan pick adjust shipping')
    action('s', 'Git plan squash adjust shipping')
    shot('git-rebase')
    action('ret', 'Git confirm rebase')
    action('ret', 'Git rebase complete', 180)
    graph('pricing')
    action('c', 'Git confirm cherry-pick pricing')
    action('ret', 'Git cherry-pick conflicted')
    action('ret', 'Git conflicts 1')
    shot('git-pick-conflict')
    action('2', 'Conflict 1 chose theirs')
    action('ret', 'Merged price.ts')
    action('ctrl-s', 'Saved')
    action('ctrl-shift-g', 'Git status release 1')
    action('s', 'Git staged ' + PRICE)
    action('x', 'Git confirm continue')
    action('ret', 'Git cherry-pick complete')
    graph()
    action('r', 'Git confirm revert')
    action('ret', 'Git revert complete')
    graph()
    action('a', 'Git confirm amend')
    for length, ch in enumerate('restore pricing', 1):
        action('spc' if ch == ' ' else ch, 'Git message length ' + str(length))
    action('ret', 'Git commit complete')
    action('k', 'Git confirm authenticate')
    action('ret', 'Git credential enabled')
    action('o', 'Git confirm publish')
    shot('git-publish')
    action('ret', 'Git publish origin/release', 180)
    action('k', 'Git confirm authenticate')
    action('ret', 'Git credential disabled')
    action('b', 'Git branches release')
    key('up')
    action('ret', 'Git switch main')
    shot('git-clean')
    key('esc')
    action('f6', 'Code order.ts 1 Checked')
    action('ctrl-g', 'Paused order.ts:1 ', 300)
    action('ctrl-r', 'Node output Order total 240')
    app.wait(b'Node order.ts exit 0')
    key('esc')
    key('f6')
    action('f6', 'Code dispatch.js 1 Checked')
    action('ctrl-g', 'Paused dispatch.js:1 ')
    action('ctrl-r', 'Node output Dispatch ready 29')
    http = HTTPConnection(LOCAL, port, timeout=30)
    try:
        http.request('GET', '/', headers={'Connection': 'close'})
        response = http.getresponse()
        if response.status != 200 or json.load(response) != {'cost': 29}:
            raise RuntimeError('incorrect dispatch response')
        print('Dispatch HTTP 200 cost 29', flush=True)
    finally:
        http.close()
    action('ctrl-g', 'Node dispatch.js Stopped')
    key('ctrl-q')


def run(args, tmp, volume, image, captures, finish_editor, remote):
    def disk(command):
        subprocess.run(['debugfs', '-w', '-R', command, volume.resolve()], cwd=tmp, check=True)

    if not args.interactive:
        (tmp / 'node-test').write_text('trace fixture variables')
        disk('write node-test /code/node-test')
    try:
        if remote:
            remote.private = True
            device = credential_device(record(remote.url, 'guest', remote.password))
        elif args.git_credential:
            with args.git_credential.open('rb') as source:
                data = source.read(2048)
            if not 0 < len(data) < 2048:
                raise ValueError('invalid credential record size')
            device = credential_device(data)
        else:
            device = nullcontext([])
        with device as args.credential_devices, mounted(args, tmp, image, volume, memory='1152M') as (serial, qmp):
            if args.credential_devices:
                monitor(serial, 'mount exfat virtio2 /auth', b'type=exfat mode=ro')
            if not args.reopen:
                App(serial, '-C /vol/shop install --offline --no-audit --no-fund --ignore-scripts',
                    program='npm').finish(0, timeout=300)
            port = expose_port(qmp, 3182)
            app = App(serial, '--bundle /fat/apps/Code.app', program='deskd')
            if not args.interactive:
                exercise(app, qmp, captures, port, remote)
            finish_editor(app, qmp, True, 86400 if args.interactive else 180)
    finally:
        if not args.interactive:
            disk('rm /code/node-test')
    if args.interactive:
        return
    dest = tmp / 'verify'
    dest.mkdir()
    subprocess.run(['debugfs', '-R', 'rdump /shop ' + str(dest.resolve()), volume], check=True)
    root = dest / 'shop'
    git(root, 'fsck', '--full')
    if git(root, 'stash', 'list').stdout:
        raise RuntimeError('expected no remaining stashes')
    if git(root, 'status', '--porcelain').stdout or git(root, 'ls-files', '-u').stdout:
        raise RuntimeError('expected clean index and worktree')
    remote.git('fsck', '--full', '--strict')
    for service in ('git-upload-pack', 'git-receive-pack'):
        if ('POST', '/project.git/' + service) not in remote.requests:
            raise RuntimeError('missing HTTPS ' + service)
    if (git(root, 'branch', '--show-current').stdout.strip() != b'main' or
            git(root, 'branch', '--list', 'topic').stdout or
            git(root, 'rev-parse', 'HEAD', 'origin/main', 'HEAD^').stdout.decode().splitlines() !=
            [remote.tip, remote.tip, remote.pushed]):
        raise RuntimeError('wrong local or remote refs')
    if git(root, 'log', '-3', '--format=%s', 'HEAD^').stdout.splitlines() != [
            b'adjust shipping', b'rename function', b'merge discount']:
        raise RuntimeError('wrong commits')
    parents = git(root, 'show', '-s', '--format=%P', 'HEAD~3').stdout.split()
    if parents != [git(tmp / 'shop', 'rev-parse', ref).stdout.strip() for ref in ('main', 'discount')]:
        raise RuntimeError('wrong merge parents')
    original = (SHOP / SHIP).read_bytes()
    if (git(root, 'show', 'HEAD:' + PRICE).stdout != (SHOP / PRICE).read_bytes() or
            git(root, 'show', 'HEAD~3:' + SHIP).stdout != original or
            git(root, 'show', 'HEAD~2:' + SHIP).stdout != original.replace(b'function shipping', b'function calculate') or
            git(root, 'show', 'HEAD^:' + SHIP).stdout != (tmp / 'shop' / SHIP).read_bytes() or
            (root / SHIP).read_bytes() != (tmp / 'shop' / SHIP).read_bytes().replace(b'weight * 3', b'weight * 4')):
        raise RuntimeError('incorrect staged contents')
    release = remote.git('rev-parse', 'release')
    if git(root, 'rev-parse', 'release', 'origin/release').stdout.decode().splitlines() != [release, release]:
        raise RuntimeError('published branch mismatch')
    if (remote.git('rev-parse', 'release^{tree}') != remote.git('rev-parse', 'main^{tree}') or
            remote.git('rev-parse', 'release~4') != remote.git('rev-parse', 'main~3') or
            remote.git('log', '-1', '--format=%s', 'release') != 'restore pricing' or
            remote.git('show', 'release^:' + PRICE) != (tmp / 'shop' / PRICE).read_text().strip() or
            remote.git('rev-parse', 'release~3^{tree}') != remote.git('rev-parse', 'main~1^{tree}')):
        raise RuntimeError('wrong rebase, cherry-pick or amended revert')
    print('Verified private branch, squash, resolved cherry-pick and amended revert')
    print('Linux Git fsck, merge parents, partial commits, branch cleanup, HTTPS refs and clean worktree passed')
