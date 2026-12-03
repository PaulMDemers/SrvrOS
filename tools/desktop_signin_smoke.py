#!/usr/bin/env python3
"""Exercise graphical local accounts on one generated installed QEMU disk."""
import argparse
import os
from pathlib import Path
import re
import shutil
import tempfile
import time

from desktop_theme_profiles_smoke import qmp_axis
from exfat_test_image import ExfatFixture
from installed_disk_smoke import data_image, partitions, verified_build
from local_signin_smoke import (PASSWORDS, ROOT, SECRETS, VM, WRONG, copy_esp, prepare_stage,
                                save_json)
from pack_runtime_elf import runtime_elf
from uefi_usb_smoke import default_ovmf_path


def type_text(vm, text):
    for char in text:
        vm.qmp.key({' ': 'spc', '/': 'slash', '.': 'dot', '-': 'minus'}.get(char, char))


def shortcut(vm, keys):
    vm.qmp.call('human-monitor-command', {'command-line': 'sendkey ' + keys})
    time.sleep(.25)


def click(vm, x, y):
    vm.qmp.call('input-send-event', {'events': [
        {'type': 'abs', 'data': {'axis': 'x', 'value': qmp_axis(x, 1280)}},
        {'type': 'abs', 'data': {'axis': 'y', 'value': qmp_axis(y, 800)}}]})
    time.sleep(.2)
    for down in (True, False):
        vm.qmp.call('input-send-event', {'events': [
            {'type': 'btn', 'data': {'button': 'left', 'down': down}}]})
        time.sleep(.2)


def enter_account(vm, name, uid, reject=False):
    type_text(vm, name)
    vm.qmp.key('tab')
    if reject:
        type_text(vm, WRONG.decode())
        vm.qmp.key('ret')
        vm.wait(b'desktop-auth: rejected')
        time.sleep(1.2)
    type_text(vm, PASSWORDS[name].decode())
    start = vm.cursor
    vm.qmp.key('ret')
    vm.wait_events((b'desktop-auth: started scope=',
        f'deskd: account uid={uid} gid={uid} home=/fat/home/local-{name}'.encode(),
        b'deskd: commit'), start, 40)
    vm.qmp.call('screendump', {'filename': str(vm.out / f'{vm.label}-{name}.ppm')})


def sign_out(vm):
    start = vm.cursor
    for key in ('f10', 'end', 'ret'):
        shortcut(vm, key)
    vm.wait(b'desktop-auth: prompt', 40)
    if not re.search(rb'desktop-auth: released scope=\d+ status=43\b', vm.output[start:]):
        raise RuntimeError('sign-out did not retire an empty session before showing the prompt')


def save_document(vm, name):
    folder = '/fat/home/local-' + name
    shortcut(vm, 'ctrl-l'); shortcut(vm, 'ctrl-a')
    type_text(vm, folder + '/note.txt')
    shortcut(vm, 'tab')
    type_text(vm, name)
    shortcut(vm, 'ctrl-s')
    vm.wait(b'desktools: picker ready mode=2 items=')
    if (' path=' + folder).encode() not in vm.output[vm.cursor - 80:]:
        vm.wait((' path=' + folder).encode())
    vm.qmp.key('ret')
    vm.wait(b'file-result role=text op=2 status=0')


def set_appearance(vm):
    click(vm, 790, 750)
    vm.wait(b'desktools: starting role=settings')
    vm.wait(b'deskd: geometry pid='); vm.wait(b'\n')
    geometry = re.findall(rb'deskd: geometry pid=\d+ window=\d+ frame=(\d+),(\d+),(\d+),\d+', vm.output)
    x, y, width = map(int, geometry[-1])
    click(vm, x + 1 + 24 + (width - 66) // 3 + 15, y + 44 + 172 + 16)
    while True:
        vm.wait(b'deskd: preferences revision=', 20)
        result = vm.wait(b'\n', 5)
        if b' status=1 ' in result and b' theme_style=1 ' in result:
            break


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--qemu', default='qemu-system-x86_64')
    parser.add_argument('--ovmf', default=default_ovmf_path())
    parser.add_argument('--ovmf-vars', required=True)
    parser.add_argument('--boot-wait', type=int, default=120)
    args = parser.parse_args()
    for name in (args.ovmf, args.ovmf_vars):
        if not Path(name).is_file() or ',' in name:
            parser.error('firmware templates must be regular files without commas')
    build = verified_build(ROOT)
    base = ROOT / 'build/review/desktop-signin'
    base.mkdir(parents=True, exist_ok=True)
    out = Path(tempfile.mkdtemp(prefix='proof-', dir=base))
    print(f'desktop-signin: evidence {out}', flush=True)
    receipt = {'status': 'INCOMPLETE', 'build': build, 'cases': []}

    def passed(name):
        receipt['cases'].append(name)
        save_json(out / 'receipt.json', receipt)

    save_json(out / 'receipt.json', receipt)
    fs = ExfatFixture((ROOT / 'build/srvros.exfat').read_bytes())
    for name in ('local-enroll', 'local-signin', 'deskd'):
        if fs.read('bin/' + name) != runtime_elf((ROOT / f'build/userspace/{name}.elf').read_bytes()):
            raise RuntimeError(f'installed {name} differs from the build')
    probe = runtime_elf((ROOT / 'build/userspace/test_desktop_scope.elf').read_bytes())
    fs.add_directory_files('desktop-signin-test', {'probe': probe})
    volume = out / 'fixture.exfat'
    volume.write_bytes(fs.data)
    del fs
    _, ready = prepare_stage(out / 'desktop', 'desktop', volume=volume)
    target = out / 'desktop/image.img'
    prepare_stage(out / 'recovery', 'recovery', ready['gpt']['exfat_partition_guid'])
    recovery = out / 'recovery/image.img'
    esp, data = partitions(target)
    esp_copy = out / 'desktop-esp.img'
    with target.open('rb') as src:
        src.seek(esp[0])
        esp_copy.write_bytes(src.read(esp[1]))
    copy_esp(recovery, target)
    with VM(target, out, 'enroll', args, 'recovery') as vm:
        vm.enroll('alpha', 1001)
        vm.enroll('beta', 1002)
        vm.command('/fat/bin/chmod 755 /fat/desktop-signin-test/probe')
        vm.command('/fat/desktop-signin-test/probe')
        if b'desktop-scope: PASS' not in vm.output:
            raise RuntimeError('scoped display probe did not pass')
        vm.finish()
    passed('enrollment and scope grant, child refusal, crash recovery')
    with target.open('r+b') as dst, esp_copy.open('rb') as src:
        dst.seek(esp[0])
        shutil.copyfileobj(src, dst, 1024 * 1024)
        dst.flush()
        os.fsync(dst.fileno())
    with VM(target, out, 'first', args, 'desktop') as vm:
        vm.qmp.call('screendump', {'filename': str(out / 'sign-in.ppm')})
        enter_account(vm, 'alpha', 1001, reject=True)
        save_document(vm, 'alpha')
        set_appearance(vm)
        sign_out(vm)
        passed('password rejection, account-owned text, saved appearance, graphical sign-out')
        enter_account(vm, 'beta', 1002)
        save_document(vm, 'beta')
        sign_out(vm)
        vm.finish()
    fs = ExfatFixture(data_image(target, *data))
    for name in ('alpha', 'beta'):
        if fs.read(f'home/local-{name}/note.txt') != name.encode():
            raise RuntimeError(f'persistent text differs for {name}')
    if b'theme_style=1\n' not in fs.read('home/local-alpha/desktop.conf'):
        raise RuntimeError('alpha appearance was not written to the private home')
    try:
        fs.read('home/local-beta/desktop.conf')
    except StopIteration:
        pass
    else:
        raise RuntimeError('alpha appearance leaked into beta settings')
    del fs
    passed('two private homes and independent settings persisted across reboot')
    with VM(target, out, 'restart', args, 'desktop') as vm:
        enter_account(vm, 'alpha', 1001)
        if b'theme_accent=0 glass_level=1 theme_style=1' not in vm.output:
            vm.wait(b'theme_accent=0 glass_level=1 theme_style=1')
        for key in ('f10', 'end', 'up', 'ret'):
            shortcut(vm, key)
        vm.wait(b' status=44', 40)
        vm.wait(b'poweroff: ACPI S5', 20)
        vm.proc.wait(timeout=30)
        if vm.proc.returncode or any(marker in vm.output for marker in (b'srv> ', *SECRETS)):
            raise RuntimeError('graphical shutdown did not exit cleanly')
    passed('fresh boot loads private settings and supports graphical shutdown')
    receipt['status'] = 'PASS'
    save_json(out / 'receipt.json', receipt)
    print('desktop-signin: PASS', flush=True)


if __name__ == '__main__':
    main()
