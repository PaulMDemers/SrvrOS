#!/usr/bin/env python3
"""Exercise graphical local accounts on one generated installed QEMU disk."""
import argparse
import hashlib
import io
import json
import os
from pathlib import Path
import re
import shutil
import struct
import tempfile
import time

from desktop_app_bundle_smoke import package_fixture
from desktop_theme_profiles_smoke import qmp_axis
from exfat_test_image import ExfatFixture
from installed_disk_smoke import data_image, partitions, verified_build
from local_signin_smoke import (PASSWORDS, ROOT, SECRETS, VM, WRONG, copy_esp, prepare_stage,
                                save_json)
from pack_runtime_elf import runtime_elf
from profile_stream import open_bundle
from uefi_usb_smoke import default_ovmf_path

TERMINAL_PROBE = b'''id -u > term-uid.txt
id -g > term-gid.txt
pwd > term-home.txt
echo scoped | cat > term-pipe.txt
local-enroll --desktop
echo $? > term-enroll.txt
sleep 120 &
echo $! > term-job.txt
'''
NEW_BETA_PASSWORD = b'fixture-managed-beta-pass-61'
SELF_PASSWORD = b'fixture-self-service-beta-73'
NEW_ACCOUNT_PASSWORD = b'fixture-managed-gamma-pass-62'
EXPORT_DOCUMENT = b'selected account backup\n'


def type_text(vm, text):
    shifted = {'>': 'dot', '|': 'backslash', '&': '7', '$': '4', '?': 'slash', '!': '1', '_': 'minus'}
    plain = {' ': 'spc', '/': 'slash', '.': 'dot', '-': 'minus', '=': 'equal'}
    for char in text:
        vm.qmp.key(shifted.get(char, plain.get(char, char.lower())), shift=char in shifted or char.isupper())


def shortcut(vm, keys):
    vm.qmp.call('human-monitor-command', {'command-line': 'sendkey ' + keys})
    time.sleep(.25)


def move_pointer(vm, x, y):
    vm.qmp.call('input-send-event', {'events': [
        {'type': 'abs', 'data': {'axis': 'x', 'value': qmp_axis(x, 1280)}},
        {'type': 'abs', 'data': {'axis': 'y', 'value': qmp_axis(y, 800)}}]})
    time.sleep(.2)


def pointer_button(vm, down):
    vm.qmp.call('input-send-event', {'events': [
        {'type': 'btn', 'data': {'button': 'left', 'down': down}}]})
    time.sleep(.2)


def click(vm, x, y):
    move_pointer(vm, x, y)
    for down in (True, False):
        pointer_button(vm, down)


def enter_account(vm, name, uid, reject=False, password=None):
    type_text(vm, name)
    vm.qmp.key('tab')
    if reject:
        type_text(vm, (reject if isinstance(reject, bytes) else WRONG).decode())
        vm.qmp.key('ret')
        vm.wait(b'desktop-auth: rejected')
        time.sleep(1.2)
    type_text(vm, (password or PASSWORDS[name]).decode())
    start = vm.cursor
    vm.qmp.key('ret')
    # Broker and desktop diagnostics can interleave on the guest serial port.
    login = vm.wait_events((b'desktop-auth: started scope=', f'deskd: account uid={uid}'.encode(),
        f'gid={uid}'.encode(), f'home=/fat/home/local-{name}'.encode(),
        b'deskd: commit'), start, 40)
    vm.qmp.call('screendump', {'filename': str(vm.out / f'{vm.label}-{name}.ppm')})
    return tuple(map(int, re.findall(rb'desktop-auth: started scope=(\d+) pid=(\d+)', login)[-1]))


def sign_out(vm, terminal=None):
    start = vm.cursor
    for key in ('f10', 'end', 'ret'):
        shortcut(vm, key)
    if terminal:
        vm.wait(f'deskd: close-request pid={terminal} '.encode())
        time.sleep(.4)
        shortcut(vm, 'tab')
        shortcut(vm, 'ret')
        vm.wait(b'deskterm: shell retired')
    vm.wait(b'desktop-auth: prompt', 40)
    if not re.search(rb'desktop-auth: released scope=\d+ status=43\b', vm.output[start:]):
        raise RuntimeError('sign-out did not retire an empty session before showing the prompt')


def terminal_session(vm):
    open_terminal(vm)
    launches = re.findall(rb'desktop-launch: app=6 pid=(\d+) ', vm.output)
    if not launches:
        raise RuntimeError('Terminal app PID was not reported')
    time.sleep(.4)
    type_text(vm, 'sh /fat/desktop-signin-test/terminal-check.sh')
    shortcut(vm, 'ret')
    vm.wait(b'/fat/bin/sh entry=', 25)
    vm.wait(b'/fat/bin/true entry=', 120)
    return int(launches[-1])


def open_terminal(vm):
    shortcut(vm, 'meta_l-spc')
    type_text(vm, 'Terminal')
    shortcut(vm, 'ret')
    vm.wait(b'deskterm: ready shell=', 30)


def profile_fixture(documents=None, theme=2):
    if documents is None:
        documents = {'keep.txt': b'selected from profile\n', 'skip.bin': bytes(range(256)) * 600}
    data = {'format': 'org.srvros.portable-profile', 'schema_version': 2,
        'profile': {'id': '12345678-1234-4234-8234-123456789abc', 'display_name': 'Account fixture'},
        'preferences': {'theme_style': theme},
        'documents': [{'path': 'Documents/' + name, 'size': len(content),
                       'sha256': hashlib.sha256(content).hexdigest()} for name, content in documents.items()]}
    manifest = json.dumps(data, separators=(',', ':')).encode()
    payload = b'SRVROS-PROFILE2\n' + struct.pack('<II', len(manifest), 0) + manifest + b''.join(documents.values())
    return payload, documents


def open_profiles(vm):
    start = vm.cursor
    shortcut(vm, 'meta_l-spc')
    type_text(vm, 'Profiles')
    shortcut(vm, 'ret')
    vm.wait(b'profile-ui: started pid=')
    vm.wait(b'\n')
    pid = re.findall(rb'profile-ui: started pid=(\d+)', vm.output)[-1]
    geometry = b'deskd: geometry pid=' + pid + b' '
    commit = b'deskd: commit pid=' + pid + b' '
    result = vm.wait_events((geometry, commit), start, 25)
    match = re.findall(re.escape(geometry) + rb'window=\d+ frame=(\d+),(\d+),(\d+),(\d+)', result)[-1]
    x, y, width, height = map(int, match)
    time.sleep(.4)
    return x + 1, y + 44, width - 2, height - 45, pid


def click_client(vm, frame, x, y):
    click(vm, frame[0] + x, frame[1] + y)


def shrink_window(vm, frame, target_width, target_height):
    x, y, width, height, pid = frame
    move_pointer(vm, x + width + 3, y + height + 3)
    pointer_button(vm, True)
    move_pointer(vm, x + target_width, y + target_height)
    pointer_button(vm, False)
    while True:
        vm.wait(b'deskd: commit pid=' + pid + b' ', 15)
        line = vm.wait(b'\n')
        match = re.search(rb'size=(\d+)x(\d+)', line)
        if match:
            width, height = map(int, match.groups())
            if width < target_width + 20 and height < target_height + 20:
                return x, y, width, height, pid


def choose_profile_file(vm, frame, button, operation, directory, name, *, save=False):
    click_client(vm, frame, *button)
    marker = b'profile-ui: state=picker operation=' + operation.encode()
    vm.wait(marker + b' result=ready')
    shortcut(vm, 'ctrl-l')
    type_text(vm, directory)
    shortcut(vm, 'ret')
    vm.wait(marker + b' result=ready')
    shortcut(vm, 'ctrl-a' if save else 'tab')
    type_text(vm, name)
    shortcut(vm, 'ret')
    vm.wait(marker + b' result=selected')


def import_selection(vm, directory='/fat/desktop-signin-test', name='profile.srvrprofile', *, subset=True,
                     restore=False):
    frame = open_profiles(vm)
    if restore:
        frame = shrink_window(vm, frame, 490, 326)
    width, height = frame[2:4]
    choose_profile_file(vm, frame, (60, 186 if height >= 400 else 64), 'import', directory, name)
    click_client(vm, frame, width - 60, height - 54)
    vm.wait(b'profile-ui: state=selecting operation=import result=ready', 25)
    if subset:
        click_client(vm, frame, 70, 107)
        shortcut(vm, 'down')
        click_client(vm, frame, 70, 70)
    click_client(vm, frame, width - 60, height - 54)
    vm.wait(b'profile-ui: state=reviewing operation=import result=ready')
    if restore:
        time.sleep(.4)
        vm.qmp.call('screendump', {'filename': str(vm.out / 'account-restore-review.ppm')})
    click_client(vm, frame, width - 60, height - 54)
    vm.wait(b'profile-ui: state=complete operation=import result=success')
    shortcut(vm, 'ctrl-w')
    vm.wait(b'profile-ui: exited pid=')


def rollback_account_profile(vm):
    frame = open_profiles(vm)
    width, height = frame[2:4]
    click_client(vm, frame, width * 5 // 6, 25)
    click_client(vm, frame, 70, 244 if height >= 400 else 130)
    vm.wait(b'profile-ui: state=reviewing operation=rollback result=ready', 35)
    time.sleep(.4)
    vm.qmp.call('screendump', {'filename': str(vm.out / 'account-rollback-review.ppm')})
    click_client(vm, frame, width - 60, height - 54)
    vm.wait(b'profile-ui: state=complete operation=rollback result=success', 40)
    shortcut(vm, 'ctrl-w')
    vm.wait(b'profile-ui: exited pid=')


def export_account_profile(vm, *, round_trip):
    home = '/fat/home/local-alpha'
    enter_account(vm, 'alpha', 1001)
    open_terminal(vm)
    type_text(vm, 'sh /fat/desktop-signin-test/export-check.sh')
    shortcut(vm, 'ret')
    vm.wait(b'/fat/bin/true entry=', 30)
    type_text(vm, 'exit')
    shortcut(vm, 'ret')
    vm.wait(b'deskterm: shell exited status=0')
    shortcut(vm, 'ctrl-shift-w')
    vm.wait(b'deskterm: exited failure=0')

    frame = open_profiles(vm)
    click_client(vm, frame, frame[2] // 2, 25)
    choose_profile_file(vm, frame, (45, 268 if frame[3] >= 400 else 105), 'export', home + '/Documents', 'selected.txt')
    choose_profile_file(vm, frame, (60, 186 if frame[3] >= 400 else 64), 'export', home, 'Backup.srvrprofile', save=True)
    # Switching to Import and back must preserve the export selection.
    click_client(vm, frame, frame[2] // 6, 25)
    click_client(vm, frame, frame[2] // 2, 25)
    frame = shrink_window(vm, frame, 490, 326)
    width, height = frame[2:4]
    click_client(vm, frame, width - 60, height - 54)
    vm.wait(b'profile-ui: state=reviewing operation=export result=ready', 40)
    vm.qmp.call('screendump', {'filename': str(vm.out / 'account-export-review.ppm')})
    click_client(vm, frame, width - 60, height - 54)
    vm.wait(b'profile-ui: state=complete operation=export result=success', 40)
    shortcut(vm, 'ctrl-w')
    vm.wait(b'profile-ui: exited pid=')
    if round_trip:
        import_selection(vm, home, 'Backup.srvrprofile', subset=False)
    sign_out(vm)


def interrupted_selection(vm, payload):
    open_terminal(vm)
    time.sleep(.4)
    selection = '00000000000000002'
    digest = hashlib.sha256(payload).hexdigest()
    reviewed = hashlib.sha256(('srvros-account-selection-v1\n' + digest + selection).encode()).hexdigest()
    type_text(vm, 'env SRVROS_PROFILE_STOP_AFTER=copy-partial /fat/bin/profile account-import-selection '
                  f'/fat/desktop-signin-test/profile.srvrprofile {selection} {reviewed}')
    shortcut(vm, 'ret')
    type_text(vm, 'echo $? > profile-interrupted.txt')
    shortcut(vm, 'ret')
    type_text(vm, 'exit')
    shortcut(vm, 'ret')
    vm.wait(b'deskterm: shell exited status=0')
    shortcut(vm, 'ctrl-shift-w')
    vm.wait(b'deskterm: exited failure=0')

    frame = shrink_window(vm, open_profiles(vm), 490, 326)
    width, height = frame[2:4]
    click_client(vm, frame, width * 3 // 4, 25)
    click_client(vm, frame, width - 60, height - 54)
    vm.wait(b'profile-ui: state=reviewing operation=recover result=ready')
    click_client(vm, frame, width - 60, height - 54)
    vm.wait(b'profile-ui: state=complete operation=recover result=success')
    shortcut(vm, 'ctrl-w')
    vm.wait(b'profile-ui: exited pid=')


def graphical_enroll(vm, name, uid):
    vm.send(b'run /fat/bin/local-enroll --desktop')
    vm.wait(b'desktop-enroll: prompt')
    vm.qmp.key('esc')
    vm.wait(b'desktop-enroll: canceled')
    vm.wait(b'\nsrv> ')
    vm.send(b'run /fat/bin/local-enroll --desktop')
    vm.wait(b'desktop-enroll: prompt')
    for text in (name, str(uid), str(uid), PASSWORDS[name].decode(), PASSWORDS[name].decode()):
        type_text(vm, text)
        vm.qmp.key('ret')
    vm.wait(b'desktop-enroll: account added')
    vm.wait(b'\nsrv> ')


def save_open_text(vm, folder, pid=None):
    shortcut(vm, 'ctrl-s')
    vm.wait(b'desktools: picker mode=2 opened')
    if pid is None:
        pid = re.findall(rb'desktop-launch: app=2 pid=(\d+) ', vm.output)[-1]
    vm.wait_events((b'desktools: picker ready mode=2 items=', (' path=' + folder).encode(),
                    b'deskd: commit pid=' + pid + b' generation=1 '), vm.cursor, 25)
    shortcut(vm, 'ret')
    vm.wait(b'file-result role=text op=2 status=0')


def save_document(vm, name, folder=None, filename='note.txt'):
    folder = folder or '/fat/home/local-' + name
    shortcut(vm, 'ctrl-l'); shortcut(vm, 'ctrl-a')
    type_text(vm, folder + '/' + filename)
    shortcut(vm, 'tab')
    type_text(vm, name)
    save_open_text(vm, folder)


def browse_files(vm, folder):
    shortcut(vm, 'meta_l-spc')
    type_text(vm, 'Files')
    shortcut(vm, 'ret')
    vm.wait(b'file-result role=files op=3 status=0')
    shortcut(vm, 'ctrl-l')
    shortcut(vm, 'ctrl-a')
    type_text(vm, folder)
    shortcut(vm, 'ret')
    vm.wait(('files-location path=' + folder + ' ').encode())


def publish_documents(vm, name):
    folder = '/fat/shared/' + name
    save_document(vm, name, folder, 'published.txt')
    browse_files(vm, '/fat/home/local-' + name)
    type_text(vm, 'note')
    shortcut(vm, 'ctrl-shift-c')
    vm.wait(b'files-transfer-picker action=copy')
    vm.wait(b'picker ready mode=3 items=')
    shortcut(vm, 'ctrl-l')
    type_text(vm, folder)
    shortcut(vm, 'ret')
    vm.wait(b'picker ready mode=3 items=')
    vm.wait(('path=' + folder).encode())
    for key in ('tab', 'tab', 'ret'):
        shortcut(vm, key)
    vm.wait(b'file-result role=files op=7 status=0')


def shared_read_script(peer):
    shared = '/fat/shared/' + peer
    return (f'cat {shared}/published.txt > peer-saved.txt\n'
            f'cat {shared}/note.txt > peer-copied.txt\n'
            f'cat /fat/home/local-{peer}/note.txt > private-read.txt\n'
            'echo $? > private-read-status.txt\n'
            f'echo modified > {shared}/published.txt\n'
            'echo $? > peer-write-status.txt\n/fat/bin/true\n').encode()


def open_switch_draft(vm, name, stem='switch'):
    start = vm.cursor
    shortcut(vm, 'meta_l-spc')
    type_text(vm, 'Text new app')
    shortcut(vm, 'ret')
    vm.wait(b'desktop-launch: app=2 pid=')
    pid = vm.wait(b' exec_us=').split()[0]
    vm.wait_events((b'deskd: commit pid=' + pid + b' ',), start, 30)
    shortcut(vm, 'ctrl-l')
    shortcut(vm, 'ctrl-a')
    type_text(vm, f'/fat/home/local-{name}/{stem}-draft.txt')
    shortcut(vm, 'tab')
    type_text(vm, f'{name}-open-draft')
    return pid


def park_desktop(vm, session, *, menu=False):
    for key in (('f10', 'end', 'up', 'up', 'ret') if menu else ('meta_l-shift-l',)):
        shortcut(vm, key)
    vm.wait(f'desktop-auth: parked scope={session[0]} pid={session[1]}'.encode(), 35)
    vm.wait(b'desktop-auth: prompt', 25)


def resume_desktop(vm, name, session, password):
    start = vm.cursor
    type_text(vm, name)
    shortcut(vm, 'tab')
    type_text(vm, password.decode())
    shortcut(vm, 'ret')
    vm.wait_events((f'desktop-auth: resumed scope={session[0]} pid={session[1]}'.encode(),
                    f'deskd: desktop resumed pid={session[1]}'.encode()), start, 35)
    vm.qmp.call('screendump', {'filename': str(vm.out / f'switch-resumed-{name}.ppm')})


def switch_user_cycle(vm, beta_password, full_seat=False):
    alpha = enter_account(vm, 'alpha', 1001)
    open_terminal(vm)
    terminal = int(re.findall(rb'desktop-launch: app=6 pid=(\d+) ',vm.output)[-1])
    type_text(vm, 'sh /fat/desktop-signin-test/switch-check.sh')
    shortcut(vm, 'ret')
    vm.wait(b'/fat/bin/sleep entry=', 30)
    alpha_text = open_switch_draft(vm, 'alpha')
    park_desktop(vm, alpha, menu=True)

    beta = enter_account(vm, 'beta', 1002, reject=True, password=beta_password)
    vm.wait(b'/fat/bin/true entry=', 55)  # The first account is still parked.
    beta_text = open_switch_draft(vm, 'beta')
    park_desktop(vm, beta)
    if full_seat:
        start=vm.cursor
        type_text(vm, 'gamma')
        shortcut(vm, 'tab')
        type_text(vm, NEW_ACCOUNT_PASSWORD.decode())
        shortcut(vm, 'ret')
        vm.wait(b'desktop-auth: prompt')
        if b'desktop-auth: started scope=' in vm.output[start:] or b'desktop-auth: released scope=' in vm.output[start:]:
            raise RuntimeError('third account displaced a running desktop')
        shortcut(vm, 'esc')
        vm.wait(b'desktop-lock: prompt')
        # Returning to the previous account always requires its credential.
        type_text(vm, beta_password.decode())
        shortcut(vm, 'ret')
        vm.wait(f'deskd: desktop resumed pid={beta[1]}'.encode())
        park_desktop(vm, beta)
    resume_desktop(vm, 'alpha', alpha, PASSWORDS['alpha'])
    save_open_text(vm, '/fat/home/local-alpha', alpha_text)
    park_desktop(vm, alpha)
    resume_desktop(vm, 'beta', beta, beta_password)
    save_open_text(vm, '/fat/home/local-beta', beta_text)
    sign_out(vm)
    resume_desktop(vm, 'alpha', alpha, PASSWORDS['alpha'])
    sign_out(vm, terminal)


def lock_screen_cycle(vm, beta_password):
    alpha = enter_account(vm, 'alpha', 1001)
    text_pid = open_switch_draft(vm, 'alpha', 'lock')
    menu = ('f10', 'end', 'up', 'up', 'up', 'ret')
    for keys in (menu, ('ctrl-meta_l-q',)):
        for key in keys:
            shortcut(vm, key)
        vm.wait(f'desktop-auth: parked scope={alpha[0]} pid={alpha[1]}'.encode(), 35)
        vm.wait(b'desktop-lock: prompt', 25)
        if keys == menu:
            vm.qmp.call('screendump', {'filename': str(vm.out / 'lock-screen.ppm')})
            type_text(vm, beta_password.decode())
            shortcut(vm, 'ret')
            vm.wait(b'desktop-lock: rejected')
            shortcut(vm, 'esc')
            time.sleep(1.2)
        start = vm.cursor
        type_text(vm, PASSWORDS['alpha'].decode())
        shortcut(vm, 'ret')
        resumed = vm.wait_events((f'desktop-auth: resumed scope={alpha[0]} pid={alpha[1]}'.encode(),
                                  f'deskd: desktop resumed pid={alpha[1]}'.encode()), start, 35)
        if b'desktop-auth: started scope=' in resumed:
            raise RuntimeError('unlock started a replacement desktop')

    idle_start = time.monotonic()
    vm.wait(b'desktop-lock: idle timeout', 140)
    if time.monotonic() - idle_start < 45:
        raise RuntimeError('desktop locked before the selected one-minute idle interval')
    vm.wait(f'desktop-auth: parked scope={alpha[0]} pid={alpha[1]}'.encode(), 35)
    vm.wait(b'desktop-lock: prompt', 25)
    shortcut(vm, 'shift-tab')
    shortcut(vm, 'ret')
    vm.wait(b'desktop-auth: prompt', 25)
    enter_account(vm, 'beta', 1002, password=beta_password)
    sign_out(vm)
    resume_desktop(vm, 'alpha', alpha, PASSWORDS['alpha'])
    save_open_text(vm, '/fat/home/local-alpha', text_pid)
    sign_out(vm)


def set_appearance(vm, short_idle=False):
    click(vm, 790, 750)
    vm.wait(b'desktools: starting role=settings')
    vm.wait(b'deskd: geometry pid='); vm.wait(b'\n')
    geometry = re.findall(rb'deskd: geometry pid=\d+ window=\d+ frame=(\d+),(\d+),(\d+),\d+', vm.output)
    x, y, width = map(int, geometry[-1])
    click(vm, x + 1 + 110 + (width - 152) // 2, y + 44 + 64 + 42 + 18)
    while True:
        vm.wait(b'deskd: preferences revision=', 20)
        result = vm.wait(b'\n', 5)
        if b' status=1 ' in result and b' theme_style=1 ' in result:
            break
    if short_idle:
        click(vm, x + 1 + (width - 2) * 9 // 10, y + 44 + 32)
        for _ in range(3):  # 5 → 15 → 30 → 1 minute
            click(vm, x + 91, y + 44 + 249)
            time.sleep(.3)


def manage_users(vm):
    vm.extra_redactions.extend((NEW_BETA_PASSWORD, NEW_ACCOUNT_PASSWORD, SELF_PASSWORD))
    start = vm.cursor
    click(vm, 790, 750)
    vm.wait(b'desktools: window-request role=settings pid=')
    pid = vm.wait(b' at_us=').split()[0]
    geometry = b'deskd: geometry pid=' + pid + b' '
    result = vm.wait_events((geometry, b'deskd: commit pid=' + pid + b' '), start, 25)
    frame_match = re.findall(re.escape(geometry) + rb'window=\d+ frame=(\d+),(\d+),(\d+),(\d+)', result)[-1]
    x, y, width, height = map(int, frame_match)
    frame = x + 1, y + 44, width - 2, height - 45, pid
    click_client(vm, frame, frame[2] * 9 // 10, 32)
    vm.qmp.call('screendump', {'filename': str(vm.out / 'users-settings.ppm')})
    click_client(vm, frame, 90, 249)  # Beta chooses 15 minutes.
    click_client(vm, frame, 90, 205)
    vm.wait(b'desktop-users: form=7')
    type_text(vm, PASSWORDS['beta'].decode())
    shortcut(vm, 'ret')
    vm.wait(b'desktop-users: form=3')
    for _ in range(2):
        type_text(vm, SELF_PASSWORD.decode())
        shortcut(vm, 'ret')
    vm.wait(b'desktop-users: password changed')
    vm.wait(b'desktop-lock: prompt')
    type_text(vm, SELF_PASSWORD.decode())
    shortcut(vm, 'ret')
    vm.wait(b'deskd: desktop resumed pid=')
    frame = shrink_window(vm, frame, 283, 243)
    vm.qmp.call('screendump', {'filename': str(vm.out / 'users-settings-compact.ppm')})
    click_client(vm, frame, 93, 160)
    vm.wait(b'desktop-users: form=1', 40)
    if b'desktop-auth: parked scope=' not in vm.output[start:] or b'desktop-auth: released scope=' in vm.output[start:]:
        raise RuntimeError('administrator prompt did not preserve the desktop')

    type_text(vm, 'beta')
    shortcut(vm, 'tab')
    type_text(vm, SELF_PASSWORD.decode())
    shortcut(vm, 'ret')
    vm.wait(b'desktop-users: administrator rejected')
    time.sleep(1.2)
    shortcut(vm, 'shift-tab')
    for _ in 'beta':
        vm.qmp.key('backspace')
    type_text(vm, 'alpha')
    shortcut(vm, 'tab')
    type_text(vm, PASSWORDS['alpha'].decode())
    shortcut(vm, 'ret')
    vm.wait(b'desktop-users: account list')
    vm.qmp.call('screendump', {'filename': str(vm.out / 'users-administrator.ppm')})

    for x, form in ((648, 4), (751, 5)):
        shortcut(vm, 'down')
        click(vm, x, 536)
        vm.wait(f'desktop-users: form={form}'.encode())
        shortcut(vm, 'ret')
        vm.wait(f'desktop-users: account change saved form={form}'.encode())
        vm.wait(b'desktop-users: account list')

    shortcut(vm, 'down')
    click(vm, 528, 536)
    vm.wait(b'desktop-users: form=3')
    for _ in range(2):
        type_text(vm, NEW_BETA_PASSWORD.decode())
        shortcut(vm, 'ret')
    vm.wait(b'desktop-users: account change saved form=3')
    vm.wait(b'desktop-users: account list')

    for name in ('gamma', 'delta'):
        click(vm, 414, 536)
        vm.wait(b'desktop-enroll: prompt')
        for value in (name, '', '', NEW_ACCOUNT_PASSWORD.decode(), NEW_ACCOUNT_PASSWORD.decode()):
            type_text(vm, value)
            shortcut(vm, 'ret')
        vm.wait(b'desktop-users: account change saved form=2')
        vm.wait(b'desktop-users: account list')
    # Promote, demote, disable and archive the fourth account.
    for x, y, form in ((420, 490, 8), (560, 490, 9), (648, 536, 4), (705, 490, 10)):
        for _ in range(3):
            shortcut(vm, 'down')
        click(vm, x, y)
        vm.wait(f'desktop-users: form={form}'.encode())
        shortcut(vm, 'ret')
        vm.wait(f'desktop-users: account change saved form={form}'.encode())
        vm.wait(b'desktop-users: account list')
    shortcut(vm, 'esc')
    vm.wait(b'desktop-lock: prompt')
    type_text(vm, PASSWORDS['beta'].decode())
    shortcut(vm, 'ret')
    vm.wait(b'desktop-lock: rejected')
    time.sleep(1.2)
    type_text(vm, NEW_BETA_PASSWORD.decode())
    shortcut(vm, 'ret')
    vm.wait(b'deskd: desktop resumed pid=')
    sign_out(vm)
    enter_account(vm, 'gamma', 1003, password=NEW_ACCOUNT_PASSWORD)
    sign_out(vm)
    if any(secret in vm.output for secret in (NEW_BETA_PASSWORD, NEW_ACCOUNT_PASSWORD)):
        raise RuntimeError('administrator workflow echoed a password to serial')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--accel', choices=('tcg','kvm'), default='tcg')
    parser.add_argument('--qemu', default='qemu-system-x86_64')
    parser.add_argument('--ovmf', default=default_ovmf_path())
    parser.add_argument('--ovmf-vars', required=True)
    parser.add_argument('--boot-wait', type=int, default=120)
    parser.add_argument('--installation-salts', action='store_true', help='use installer-provisioned salts without a guest entropy device')
    parser.add_argument('--profiles', action='store_true', help='exercise selected profile import and recovery')
    parser.add_argument('--profile-export', action='store_true', help='exercise the signed-in profile backup workflow')
    parser.add_argument('--profile-restore', action='store_true', help='exercise restoring and rolling back an existing profile')
    parser.add_argument('--shared-folders', action='store_true', help='publish from Text and Files and check both accounts after reboot')
    parser.add_argument('--users', action='store_true', help='exercise the Settings local account management workflow')
    parser.add_argument('--switch-user', action='store_true', help='exercise two live desktop sessions and draft restoration')
    parser.add_argument('--lock-screen', action='store_true', help='exercise manual and five-minute idle locking')
    args = parser.parse_args()
    if args.profile_restore:
        args.profiles = True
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
    for name in ('local-enroll', 'local-signin', 'deskd', 'deskprofiles', 'profile'):
        if fs.read('bin/' + name) != runtime_elf((ROOT / f'build/userspace/{name}.elf').read_bytes()):
            raise RuntimeError(f'installed {name} differs from the build')
    probe = runtime_elf((ROOT / 'build/userspace/test_desktop_scope.elf').read_bytes())
    fixtures = {'probe': probe, 'terminal-check.sh': TERMINAL_PROBE}
    if args.users:
        fs.add_directory_files('package-test', package_fixture(ROOT, out, b'', first_two=True))
        fixtures['terminal-check.sh'] += (b'srvpkg trust /fat/package-test/publisher.hex Trial && '
            b'srvpkg install /fat/package-test/install.srvpkg && srvpkg install /fat/package-test/upgrade.srvpkg && '
            b'srvpkg rollback org.example.sketch-package && srvpkg clean && srvpkg list > term-packages.txt\n')
        fixtures['terminal-check.sh'] += (b'export HOME=/fat/home/local-beta\nexport LOGNAME=beta\n'
                                         b'whoami > /fat/home/local-alpha/term-name.txt\n'
                                         b'local-enroll grant-admin beta\necho $? > term-admin.txt\n')
    fixtures['terminal-check.sh'] += b'/fat/bin/true\n'
    if args.profiles:
        payload, documents = profile_fixture()
        fixtures['profile.srvrprofile'] = payload
    if args.profile_restore:
        restored_documents = {'keep.txt': b'incoming version\n', 'additional.txt': b'additional copy\n'}
        fixtures['restore.srvrprofile'], _ = profile_fixture(restored_documents, theme=1)
    if args.profile_export:
        fixtures['export-check.sh'] = (b'mkdir Documents\necho selected account backup > Documents/selected.txt\n'
            b'echo excluded document > Documents/skipped.txt\n'
            b'HOME=/fat/home/local-alpha /fat/bin/profile preview-account-export\n'
            b'echo $? > own-export-status.txt\n'
            b'HOME=/fat/home/local-beta /fat/bin/profile preview-account-export\n'
            b'echo $? > foreign-export-status.txt\n/fat/bin/true\n')
    if args.shared_folders:
        for name, peer in (('alpha', 'beta'), ('beta', 'alpha')):
            fixtures[f'read-{name}.sh'] = shared_read_script(peer)
    if args.switch_user:
        fixtures['switch-check.sh'] = b'sleep 30\necho still-running > switch-job.txt\n/fat/bin/true\n'
    if args.installation_salts:
        fs.add_directory_files('credential-salts',{f'salt-{i}':os.urandom(16) for i in range(64)})
    fs.add_directory_files('desktop-signin-test', fixtures)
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
        graphical_enroll(vm, 'beta', 1002)
        if args.users:
            vm.command('/fat/bin/local-enroll grant-admin alpha')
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
        set_appearance(vm, short_idle=args.lock_screen)
        if args.profiles:
            import_selection(vm)
        sign_out(vm, terminal_session(vm))
        passed('password rejection, account-owned text, saved appearance, Terminal retirement and graphical sign-out')
        enter_account(vm, 'beta', 1002)
        save_document(vm, 'beta')
        if args.profiles:
            interrupted_selection(vm, payload)
        if args.users:
            manage_users(vm)
        else:
            sign_out(vm)
        vm.finish()
    fs = ExfatFixture(data_image(target, *data))
    for name in ('alpha', 'beta'):
        if fs.read(f'home/local-{name}/note.txt') != name.encode():
            raise RuntimeError(f'persistent text differs for {name}')
    if b'theme_style=1\n' not in fs.read('home/local-alpha/desktop.conf'):
        raise RuntimeError('alpha appearance was not written to the private home')
    if args.lock_screen and fs.read('home/local-alpha/idle-lock') != b'1\n':
        raise RuntimeError('alpha one-minute lock setting was not saved')
    terminal_expected = {'uid': b'1001', 'gid': b'1001', 'home': b'/fat/home/local-alpha',
                         'pipe': b'scoped', 'enroll': b'1'}
    if args.users:
        if b'org.example.sketch-package\t1.0.0-1' not in fs.read('home/local-alpha/term-packages.txt'):
            raise RuntimeError('signed-in package lifecycle failed')
        terminal_expected['name'] = b'alpha'
        terminal_expected['admin'] = b'1'
        rows = [line.split() for line in fs.read('etc/local-auth/accounts').splitlines()[1:]]
        if {row[0]: (row[1], row[3]) for row in rows} != {
            b'alpha': (b'1001', b'3'), b'beta': (b'1002', b'1'), b'gamma': (b'1003', b'1'),
            b'delta': (b'1004', b'4'),
        }:
            raise RuntimeError('account changes did not persist in the expected roles and states')
        if fs.read('home/local-beta/idle-lock') != b'15\n':
            raise RuntimeError('the account idle lock preference was not saved')
        passed('account package inventory after upgrade, rollback and cleanup')
        passed('Settings Users, private idle timeout, password change and reset, role changes and account archive')
    for key, value in terminal_expected.items():
        if fs.read(f'home/local-alpha/term-{key}.txt').strip() != value:
            raise RuntimeError(f'private Terminal result differs for {key}')
    if not fs.read('home/local-alpha/term-job.txt').strip().isdigit():
        raise RuntimeError('Terminal did not start a background shell job')
    try:
        fs.read('home/local-beta/desktop.conf')
    except StopIteration:
        pass
    else:
        raise RuntimeError('alpha appearance leaked into beta settings')
    if args.profiles:
        for name, keep, skip, settings in (
            ('alpha', 'keep.txt', 'skip.bin', {'theme_style': 2}),
            ('beta', 'skip.bin', 'keep.txt', {}),
        ):
            home = f'home/local-{name}'
            profile = home + '/portable-profile'
            if fs.read(f'{profile}/Documents/{keep}') != documents[keep]:
                raise RuntimeError(f'{name} imported unexpected document bytes')
            if json.loads(fs.read(f'{profile}/.config/srvros/portable.json')) != settings:
                raise RuntimeError(f'{name} imported unexpected profile settings')
            for path in (f'{profile}/Documents/{skip}', f'{home}/portable-profile.profile-import.json'):
                try:
                    fs.read(path)
                except StopIteration:
                    continue
                raise RuntimeError(f'unexpected skipped file or completed journal at {path}')
        if fs.read('home/local-beta/profile-interrupted.txt').strip() != b'86':
            raise RuntimeError('the second account did not reach the scheduled interruption')
        passed('graphical selection and resumable import preserve per-account files and settings')
    del fs
    passed('two private homes and independent settings persisted across reboot')
    if args.profile_restore:
        with VM(target, out, 'profile-restore', args, 'desktop') as vm:
            enter_account(vm, 'alpha', 1001)
            import_selection(vm, name='restore.srvrprofile', subset=False, restore=True)
            sign_out(vm)
            vm.finish()
        home = 'home/local-alpha'
        profile = home + '/portable-profile'
        history = profile + '.restore/00000001'
        prefs = profile + '/.config/srvros/portable.json'
        fs = ExfatFixture(data_image(target, *data))
        if (fs.read(profile + '/Documents/keep.txt') != documents['keep.txt'] or
            fs.read(profile + '/Documents/keep - restored 1.txt') != restored_documents['keep.txt'] or
            fs.read(profile + '/Documents/additional.txt') != restored_documents['additional.txt'] or
            json.loads(fs.read(prefs)) != {'theme_style': 1} or
            json.loads(fs.read(history + '/before.json')) != {'theme_style': 2}):
            raise RuntimeError('restore did not preserve both copies and the previous settings')
        del fs
        passed('graphical restore copies selected files, keeps both on collision, and retains prior settings')
        with VM(target, out, 'profile-rollback', args, 'desktop') as vm:
            enter_account(vm, 'alpha', 1001)
            expected_style = b'theme_accent=0 glass_level=1 theme_style=1'
            if expected_style not in vm.output:
                vm.wait(expected_style)
            rollback_account_profile(vm)
            sign_out(vm)
            vm.finish()
        fs = ExfatFixture(data_image(target, *data))
        if (fs.read(profile + '/Documents/keep.txt') != documents['keep.txt'] or
            json.loads(fs.read(prefs)) != {'theme_style': 2} or
            fs.read(history + '/doc-00') != restored_documents['keep.txt'] or
            fs.read(history + '/doc-01') != restored_documents['additional.txt']):
            raise RuntimeError('rollback did not restore the previous version and retain incoming copies')
        for name in ('keep - restored 1.txt', 'additional.txt'):
            try:
                fs.read(profile + '/Documents/' + name)
            except StopIteration:
                continue
            raise RuntimeError('rolled-back copy is still in the active Documents folder')
        del fs
        passed('graphical rollback restores the prior settings and archives the added document copies')
    if args.profile_export:
        with VM(target, out, 'profile-export', args, 'desktop') as vm:
            export_account_profile(vm, round_trip=not args.profiles)
            vm.finish()
        fs = ExfatFixture(data_image(target, *data))
        home = 'home/local-alpha'
        artifact = out / 'account-export.srvrprofile'
        artifact.write_bytes(fs.read(home + '/Backup.srvrprofile'))
        if fs.read(home + '/own-export-status.txt').strip() != b'0':
            raise RuntimeError('settings-only export review failed in the signed-in home')
        if fs.read(home + '/foreign-export-status.txt').strip() != b'1':
            raise RuntimeError('profile export accepted a different account home')
        with open_bundle(artifact) as bundle:
            entries = bundle.metadata['documents']
            if [entry['path'] for entry in entries] != ['Documents/selected.txt']:
                raise RuntimeError('account backup included unexpected documents')
            actual = io.BytesIO()
            bundle.copy_document(entries[0], actual)
            if actual.getvalue() != EXPORT_DOCUMENT:
                raise RuntimeError('account backup contains unexpected document bytes')
            settings = bundle.metadata['preferences']
            if settings['theme_style'] != (2 if args.profiles else 1) or 'display_scale' in settings:
                raise RuntimeError('account backup did not project the saved portable settings')
        if not args.profiles:
            profile = home + '/portable-profile'
            if fs.read(profile + '/Documents/selected.txt') != EXPORT_DOCUMENT or \
               json.loads(fs.read(profile + '/.config/srvros/portable.json')) != settings:
                raise RuntimeError('account backup did not round-trip through graphical import')
            passed('account backup restored its selected file and saved settings through graphical import')
        del fs
        passed('signed-in graphical export binds saved settings and selected documents and refuses foreign homes')
    if args.switch_user:
        with VM(target, out, 'switch-user', args, 'desktop') as vm:
            if args.users:
                vm.extra_redactions.append(NEW_BETA_PASSWORD)
            switch_user_cycle(vm, NEW_BETA_PASSWORD if args.users else PASSWORDS['beta'], args.users)
            vm.finish()
        fs = ExfatFixture(data_image(target, *data))
        for name in ('alpha', 'beta'):
            if fs.read(f'home/local-{name}/switch-draft.txt') != f'{name}-open-draft'.encode():
                raise RuntimeError(f'the {name} draft did not survive switching')
        if fs.read('home/local-alpha/switch-job.txt').strip() != b'still-running':
            raise RuntimeError('the first account background job did not finish while parked')
        del fs
        passed('two live desktops retain unsaved drafts and a parked Terminal job keeps running')
    if args.lock_screen:
        with VM(target, out, 'lock-screen', args, 'desktop') as vm:
            if args.users:
                vm.extra_redactions.append(NEW_BETA_PASSWORD)
            lock_screen_cycle(vm, NEW_BETA_PASSWORD if args.users else PASSWORDS['beta'])
            vm.finish()
        fs = ExfatFixture(data_image(target, *data))
        if fs.read('home/local-alpha/lock-draft.txt') != b'alpha-open-draft':
            raise RuntimeError('the unsaved draft did not survive manual lock, idle lock and user switching')
        del fs
        passed('manual and idle locks preserve the desktop, reject another account password and support switching')
    if args.shared_folders:
        accounts = (('alpha', 1001, PASSWORDS['alpha']),
                    ('beta', 1002, NEW_BETA_PASSWORD if args.users else PASSWORDS['beta']))
        with VM(target, out, 'publish', args, 'desktop') as vm:
            for name, uid, password in accounts:
                vm.extra_redactions.append(password)
                enter_account(vm, name, uid, password=password)
                publish_documents(vm, name)
                sign_out(vm)
            vm.finish()
        with VM(target, out, 'read-published', args, 'desktop') as vm:
            for name, uid, password in accounts:
                vm.extra_redactions.append(password)
                enter_account(vm, name, uid, password=password)
                peer = 'beta' if name == 'alpha' else 'alpha'
                browse_files(vm, '/fat/shared/' + peer)
                type_text(vm, 'published')
                shortcut(vm, 'ret')
                vm.wait(b'file-result role=text op=1 status=0')
                open_terminal(vm)
                terminal = int(re.findall(rb'desktop-launch: app=6 pid=(\d+) ', vm.output)[-1])
                type_text(vm, f'sh /fat/desktop-signin-test/read-{name}.sh')
                shortcut(vm, 'ret')
                vm.wait(b'/fat/bin/true entry=', 90)
                sign_out(vm, terminal)
            vm.finish()
        fs = ExfatFixture(data_image(target, *data))
        metadata = {row[0]: row for row in
                    (line.split(b'\t') for line in fs.read('.srvros/meta').splitlines()[1:])}
        for name, uid, _ in accounts:
            peer = 'beta' if name == 'alpha' else 'alpha'
            home = 'home/local-' + name
            for filename in ('published.txt', 'note.txt'):
                row = metadata[f'/fat/shared/{name}/{filename}'.encode()]
                if int(row[2]) & 0o777 != 0o644 or (int(row[4]), int(row[5])) != (uid, uid):
                    raise RuntimeError(f'{name} published {filename} with incorrect ownership or permissions')
            for result in ('peer-saved.txt', 'peer-copied.txt'):
                if fs.read(f'{home}/{result}') != peer.encode():
                    raise RuntimeError(f'{name} failed to read {peer} via {result}')
            for status in ('private-read-status.txt', 'peer-write-status.txt'):
                if int(fs.read(f'{home}/{status}')) == 0:
                    raise RuntimeError(f'{name} unexpectedly succeeded at {status}')
            if fs.read(f'shared/{name}/published.txt') != name.encode():
                raise RuntimeError(f'{name} published file changed after peer write')
        del fs
        passed('two accounts publish with Text and Files, read both copies after reboot, and retain private homes and owner-only writes')
    with VM(target, out, 'restart', args, 'desktop') as vm:
        enter_account(vm, 'alpha', 1001)
        expected_style = b'theme_accent=0 glass_level=1 theme_style=' + (b'2' if args.profiles else b'1')
        if expected_style not in vm.output:
            vm.wait(expected_style)
        for key in ('f10', 'end', 'up', 'ret'):
            shortcut(vm, key)
        vm.wait(b' status=44', 40)
        vm.wait(b'poweroff: ACPI S5', 20)
        vm.proc.wait(timeout=30)
        if vm.proc.returncode or any(marker in vm.output for marker in (b'srv> ', *SECRETS)):
            raise RuntimeError('graphical shutdown did not exit cleanly')
    passed('fresh boot loads private settings and supports graphical shutdown')
    if args.users:
        with VM(target, out, 'graphical-restart', args, 'desktop') as vm:
            enter_account(vm, 'alpha', 1001)
            for key in ('f10', 'end', 'up', 'up', 'up', 'up', 'ret'):
                shortcut(vm, key)
            vm.wait(b' status=46', 40)
            vm.proc.wait(timeout=30)
            if vm.proc.returncode:
                raise RuntimeError('graphical restart did not reset the guest')
        copy_esp(recovery, target)
        with VM(target, out, 'account-recovery', args, 'recovery') as vm:
            for action in ('disable alpha', 'revoke-admin alpha', 'enable delta'):
                vm.command_refused('/fat/bin/local-enroll ' + action)
            vm.finish()
        passed('graphical restart, last administrator protection and archived account refusal')
    receipt['status'] = 'PASS'
    save_json(out / 'receipt.json', receipt)
    print('desktop-signin: PASS', flush=True)


if __name__ == '__main__':
    main()
