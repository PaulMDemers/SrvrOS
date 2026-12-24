#!/usr/bin/env python3
"""Drive npm and two registry initializers through a real SrvrOS terminal."""
import argparse
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import tempfile
import time

from node_linux_apps import App, guest
from node_npm_exec import check_cache, check_download, read, unmount
from node_runtime_smoke import read_for, run_status
from node_workspaces import monitor


PACKAGES = {
    'create-vite': ('6.5.0', '2GsVyyXPMsXeIHR9m61ANZ0YJkUojUbgACdzIAlYoKgw/b5M5GJAfzuBD56uJ4q82NxrAekt0k4OTtH1s+rfcQ=='),
    'create-vue': ('3.12.0', '9gaj8nM8ygi5sbPVYtIorrCwmyY5/w2fqTvzNEu78naLDxpZYrxSP+BlX+ONGEji8EOZVA5wrLhcIMbtdfhdRg=='),
}
CSI = re.compile(rb'\x1b\[[0-?]*[ -/]*[@-~]')


class Interactive(App):
    """Match only fresh output, including prompts without a final newline."""
    cursor = 0

    def answer(self, prompt, keys, timeout=300):
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline and run_status(self.data) is None:
            output = CSI.sub(b'', self.data[self.cursor:]).replace(b'\r', b'')
            if prompt in output:
                self.cursor = len(self.data)
                print('Answering', prompt.decode(), flush=True)
                self.serial.sendall(keys + b'\r')
                return
            self.data += read_for(self.serial, 0.2)
        raise RuntimeError(f'expected {prompt!r}: {self.data[-1500:]!r}')

    def consent(self, name, yes=True):
        package = f'{name}@{PACKAGES[name][0]}'.encode()
        self.answer(b'Need to install the following packages:\n' + package +
                    b'\nOk to proceed? (y)', b'y' if yes else b'n', timeout=900)


def initialize(serial):
    tty = Interactive(serial, '/vol/prompt.js')
    tty.answer(b'timer fired while waiting for input', b'Albanx\x7fy')
    tty.finish(0, 'readline edited input and restored the terminal')

    init = Interactive(serial, '-c "cd /vol/project && npm init --no-progress"', program='sh')
    for prompt, answer in [
            (b'package name: (project)', b'starter-check'),
            (b'version: (1.0.0)', b'1.2.3'),
            (b'description: ', b'Check both starters'),
            (b'entry point: ', b'verify.mjs'),
            (b'test command: ', b'node verify.mjs'),
            (b'git repository: ', b''),
            (b'keywords: ', b'vite vue'),
            (b'author: ', b'SrvrOS'),
            (b'license: ', b'MIT'),
            (b'type: ', b'module'),
            (b'Is this OK? (yes)', b'yes')]:
        init.answer(prompt, answer)
    init.finish(0)


def scaffold(serial):
    def launch(command):
        return Interactive(serial, f'-c "cd /vol && {command}"', program='sh')

    vite = 'npx --loglevel=http --progress=false --audit=false create-vite@6.5.0 '
    decline = launch(vite + 'declined')
    decline.consent('create-vite', yes=False)
    decline.finish(1)
    if b'canceled' not in decline.data or b'.tgz' in decline.data or b'/node_modules/.bin/' in decline.data:
        raise RuntimeError('npx did not cancel before installing the package')

    web = launch(vite + 'web')
    web.consent('create-vite')
    web.answer(b'Select a framework:', b'', timeout=900)  # Vanilla
    web.answer(b'Select a variant:', b'\x1b[B')  # down from TypeScript to JavaScript
    web.finish(0, timeout=600)
    check_download(web, 'create-vite', PACKAGES)

    vue = launch('npm create vue@3.12.0 --loglevel=http --no-progress --no-audit -- vue-app --default')
    vue.consent('create-vue')
    vue.finish(0, timeout=1200)
    check_download(vue, 'create-vue', PACKAGES)
    # create-vue catches locale failures and can return zero even on error.
    if b'ReferenceError:' in vue.data or b'RangeError:' in vue.data:
        raise RuntimeError('Vue initializer reported a locale error')


def test(args):
    with tempfile.TemporaryDirectory(dir=args.build) as tmp:
        root = Path(tmp)
        disk = Path(shutil.copyfile(args.build / 'cli.exfat', root / 'apps.exfat'))
        volume = root / 'work.ext2'
        subprocess.run(['mke2fs', '-q', '-F', '-t', 'ext2', '-b', '1024', '-g', '4096',
                        '-d', args.app, volume, '64M'], check=True)
        with guest(args, disk, memory='1536M', virtio_disk=True, workspace=volume) as (serial, _):
            monitor(serial, 'mount -w ext2 virtio1 /vol', b'type=ext2 mode=rw')
            initialize(serial)
            scaffold(serial)
            unmount(serial)
            monitor(serial, 'mount -w ext2 virtio1 /vol', b'type=ext2 mode=rw')
            App(serial, '-c "cd /vol/project && npm test --offline --no-progress"', program='sh').finish(
                0, 'npm test verified both projects and ran the Vite counter', timeout=600)
            unmount(serial)
        subprocess.run(['e2fsck', '-fn', volume], check=True)
        check_cache(volume, PACKAGES)
        for directory, name in [('project', 'starter-check'), ('web', 'web'), ('vue-app', 'vue-app')]:
            manifest = json.loads(read(volume, f'/{directory}/package.json'))
            if manifest['name'] != name:
                raise RuntimeError(f'unexpected project in {directory}')
        print('Linux verified all three persisted manifests')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    for option in ('build', 'iso', 'app'):
        parser.add_argument('--' + option, type=Path, required=True)
    parser.add_argument('--qemu', default=os.environ.get('QEMU', 'qemu-system-x86_64'))
    parser.add_argument('--kvm', action='store_true')
    test(parser.parse_args())
