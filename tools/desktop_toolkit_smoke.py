#!/usr/bin/env python3
"""Exercise the release toolkit apps from Home or Files on disposable guest disks."""
import argparse
from io import BytesIO
import os
from pathlib import Path
import re
import shutil
import socket
import subprocess
import tempfile
import time

from PIL import Image

from desktop_foundation_smoke import QMP
from exfat_test_image import ExfatFixture
from displayd_frame_smoke import choose_port, connect_serial, stop_process

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / 'build/review/desktop-toolkits'


PROFILE = '/fat/home/associations'
DOCUMENT = 'Notes sample.TXT'
PICTURE = 'Lake sample.PNG'
PICTURE_COLOR = (36, 177, 95)
TRANSFER_PAIRS = {
    'gtk-to-gtk': ('GtkEditor', 'GtkEditor'),
    'gtk-to-qt': ('GtkEditor', 'QtEditor'),
    'qt-to-gtk': ('QtEditor', 'GtkEditor'),
}
ORIGINAL = 'café\r\nsecond'.encode()


def prepare_picture(disk):
    image = ExfatFixture(disk.read_bytes())
    data = BytesIO()
    Image.new('RGB', (64, 32), PICTURE_COLOR).save(data, 'PNG')
    image.add_directory_files('assoc', {PICTURE: data.getvalue()})
    disk.write_bytes(image.data)
    return data.getvalue()


def prepare_documents(disk, multiple=False):
    image = ExfatFixture(disk.read_bytes())
    files = {
        DOCUMENT: ORIGINAL,
        'Other.bin': b'not an editor document',
        'profile.id': b'srvros-profile-v1\n12345678-1234-4234-8234-123456789abc\n',
        'prepare.sh': f"""export PATH=/fat/bin:/bin
mkdir -p {PROFILE}/Documents {PROFILE}/.config/srvros {PROFILE}/.local/share {PROFILE}/.cache || exit 1
cp /fat/assoc/profile.id {PROFILE}/profile.id || exit 1
echo '{{}}' > {PROFILE}/.config/srvros/portable.json || exit 1
""".encode(),
    }
    if multiple:
        files['Notes two.md'] = b'Second file'
    image.add_directory_files('assoc', files)
    disk.write_bytes(image.data)


def exercise_documents(qmp, wait, shortcut, shot, editor, live):
    def type_text(value):
        for ch in value:
            qmp.key({' ': 'spc', '/': 'slash'}.get(ch, ch))

    def choices(default):
        shortcut('ctrl-shift-o')
        if live:
            wait(re.escape(f'open-with shown path=/fat/assoc/{DOCUMENT} candidates=2 default=2'.encode()))
            shot('more-apps')
            qmp.key('tab')
            qmp.key('ret')
        wait(re.escape(f'document-choices path=/fat/assoc/{DOCUMENT} candidates=3 default={default}'.encode()))

    def append(name, key):
        pid = editor(name)
        shortcut('ctrl-end')
        qmp.key(key)
        shortcut('ctrl-s')
        shot(f'{name}-document-{key}')
        shortcut('meta_l-w')
        wait(rb'deskd: child-exit pid=' + pid + rb' status=0 ')
        # Reuse the original row for Open With after GTK saves. A
        # replacement inode would invalidate that selection.
        if key == 'g':
            return
        qmp.key('f5')
        wait(b'files-location path=/fat/assoc ')
        type_text('notes')

    shortcut('meta_l-spc')
    wait(b'launcher opened')
    type_text('files new app')
    qmp.key('ret')
    wait(b'desktools: starting role=files')
    wait(b'file-result role=files op=3 status=0')
    shortcut('ctrl-l')
    type_text('/fat/assoc')
    qmp.key('ret')
    wait(b'file-result role=files op=3 status=0')
    type_text('other')
    shortcut('ctrl-shift-o')
    if live:
        wait(rb'open-with shown path=/fat/assoc/Other\.bin candidates=1 default=2')
    else:
        wait(rb'document-choices path=/fat/assoc/Other\.bin candidates=1 default=srvros.text')
    qmp.key('esc')
    if live:
        wait(b'open-with canceled path=')
    else:
        wait(b'launcher closed')
    time.sleep(1)
    type_text('notes')
    choices('srvros.text')
    shot('open-with-live' if live else 'open-with')
    qmp.key('down')
    qmp.key('ret')
    append('GtkEditor', 'g')

    if live:
        choices('srvros.text')
        qmp.key('end')
        qmp.key('ret')
        append('QtEditor', 'q')
        return

    # The one-time choice must leave Text selected. Set Qt and reopen
    # using plain Enter, then switch to GTK and restore the system default.
    choices('srvros.text')
    qmp.key('end')
    qmp.key('ret')
    wait(b'document-default id=srvros.qteditor ')
    append('QtEditor', 'q')
    qmp.key('ret')
    append('QtEditor', 'r')
    choices('srvros.qteditor')
    qmp.key('end')
    qmp.key('up')
    qmp.key('up')
    qmp.key('ret')
    wait(b'document-default id=srvros.gtkeditor ')
    append('GtkEditor', 's')
    choices('srvros.gtkeditor')
    qmp.key('end')
    qmp.key('ret')
    # Text startup traces can split the reset log at any byte. Require
    # the Text worker read here and verify the handler removal on disk.
    wait(f'file-result role=text op=1 status=0 bytes={len(ORIGINAL) + 4}\r?\n'.encode())


def exercise_drops(qmp, wait, shortcut, shot, editor, mode, transfer):
    pointer = [24, 56]

    def drag(start, end, cancel=False, selection=False, move=False):
        qmp.mouse(start[0] - pointer[0], start[1] - pointer[1])
        dx, dy = end[0] - start[0], end[1] - start[1]
        if selection:
            # Cross the toolkit drag threshold before moving to the drop
            # site. Allow the guest time to exchange and accept the offer.
            qmp.mouse(18, 0, 1)
            time.sleep(.7)
            if move:
                qmp.call('human-monitor-command', {'command-line': 'sendkey shift 3000'})
            qmp.mouse(dx - 18, dy)
            time.sleep(.7)
        else:
            qmp.mouse(dx, dy, 1)
        if cancel:
            qmp.key('esc')
        qmp.mouse(0, 0, 0)
        pointer[:] = end

    def launch(query):
        shortcut('meta_l-spc')
        wait(b'launcher opened')
        for char in query:
            qmp.key('spc' if char == ' ' else char)
        qmp.key('ret')

    def mark_pair(row):
        drag(row, row)
        shortcut('ctrl-spc')
        qmp.key('down')
        shortcut('ctrl-spc')
        shot('marked-files')

    launch('files new app')
    wait(b'desktools: starting role=files')
    wait(b'file-result role=files op=3 status=0')
    shortcut('ctrl-l')
    for char in '/fat/assoc':
        qmp.key('slash' if char == '/' else char)
    qmp.key('ret')
    wait(b'file-result role=files op=3 status=0')
    if mode == 'viewer':
        def check_image(name):
            for _ in range(12):
                frame = shot(name)
                colors = frame.getcolors(frame.width * frame.height)
                if any(color == PICTURE_COLOR and count == 64 * 32 for count, color in colors):
                    return
            raise RuntimeError(f'Missing PNG pixels in {name}')

        launch('image viewer')
        pid = editor('ImageViewer')
        drag((180, 132), (860, 132))
        shot('viewer-drop-ready')
        drag((265, 279), (860, 232))
        wait(rb'document-route reply pid=' + pid + rb' accepted=1', 12)
        check_image('viewer-drop')
        shortcut('meta_l-w')
        wait(rb'deskd: child-exit pid=' + pid + rb' status=0 ')

        # Both native handlers must remain available, with Preview first.
        shortcut('ctrl-shift-o')
        wait(re.escape(f'document-choices path=/fat/assoc/{PICTURE} candidates=3 default=srvros.preview'.encode()))
        shot('viewer-open-with')
        qmp.key('end')
        qmp.key('ret')
        pid = editor('ImageViewer')
        check_image('viewer-document')
        shortcut('meta_l-w')
        wait(rb'deskd: child-exit pid=' + pid + rb' status=0 ')
        return

    if mode in ('text-transfer', 'save-conflict', 'pressure'):
        # Each process owns a private Wayland seat. Move the editor clear
        # of Files before dropping its document. The launcher focuses an
        # existing instance, so use a marked pair for the same toolkit.
        src, dst = TRANSFER_PAIRS[transfer]

        def open_editor(name, title_y, row_y):
            launch(name.lower().replace('editor', ' editor'))
            pid = editor(name)
            drag((180, title_y), (860, title_y))
            if src == dst:
                mark_pair((265, row_y))
            drag((265, row_y), (958, 313))
            if src == dst:
                wait(rb'document-route request=\d+ pid=' + pid + rb' application=0', 12)
                return pid
            wait(rb'document-route reply pid=' + pid + rb' accepted=1', 15)
            time.sleep(1)
            return pid

        source = open_editor(src, 132, 279)
        if mode == 'pressure':
            launch('qt editor')
            refusal = wait(rb'wayland: client launch refused, insufficient memory|deskd: opened pid=\d+ window=\d+ id=1 parent=0', 45)
            if not refusal[0].startswith(b'wayland:'):
                raise RuntimeError('Qt started despite pressure. Check guest RAM and the size of the live image.')
            wait(rb'deskd: toolkit-memory-refusal app=Qt Editor')
            wait(rb'deskd: launch-failed application=0 error=-12 resource=1')
            wait(rb'deskd: child-exit pid=\d+ status=75 ')
            shot('refusal')
            # The first client must still be able to edit, persist and close.
            drag((958, 313), (958, 313))
            shortcut('ctrl-end')
            qmp.key('x')
            shortcut('ctrl-s')
            time.sleep(1)
            shortcut('meta_l-w')
            wait(rb'deskd: child-exit pid=' + source + rb' status=0 ')
            launch('qt editor')
            retry = editor('QtEditor')
            shot('retry')
            shortcut('meta_l-w')
            wait(rb'deskd: child-exit pid=' + retry + rb' status=0 ')
            return
        if mode == 'save-conflict':
            # Both editors opened the same file. Save two same-size changes
            # from the second process, then try to save the original copy.
            target = open_editor(dst, 156, 279)
            for char in ('k', 'z'):
                shortcut('ctrl-end')
                qmp.key('backspace')
                qmp.key(char)
                shortcut('ctrl-s')
                time.sleep(.7)
            shortcut('meta_l-w')
            wait(rb'deskd: child-exit pid=' + target + rb' status=0 ')
            drag((958, 313), (958, 313))
            shortcut('ctrl-end')
            qmp.key('x')
            shortcut('ctrl-s')
            modal = rb'deskd: opened pid=' + source + rb' window=\d+ id=\d+ parent=1'
            wait(modal, 15)
            wait(rb'deskd: commit pid=' + source + rb' generation=')
            shot('save-refused')
            qmp.key('esc')
            wait(rb'deskd: retired pid=' + source + rb'\r?\n')
            wait(rb'deskd: focused pid=' + source + rb' window=1 identity=')
            time.sleep(.8)
            shortcut('ctrl-shift-s')
            wait(modal, 15)
            wait(rb'deskd: commit pid=' + source + rb' generation=')
            shortcut('ctrl-a')
            for key in 'rescue':
                qmp.key(key)
            qmp.key('ret')
            wait(rb'deskd: retired pid=' + source + rb'\r?\n')
            wait(rb'deskd: focused pid=' + source + rb' window=1 identity=')
            time.sleep(1)
            shortcut('ctrl-end')
            qmp.key('y')
            shortcut('ctrl-s')
            shot('saved-copy')
            shortcut('meta_l-w')
            wait(rb'deskd: child-exit pid=' + source + rb' status=0 ')
            return
        if src == dst:
            target = editor(dst)
            time.sleep(1)
        else:
            target = open_editor(dst, 156, 307)
            drag((860, 156), (180, 156))
        if source == target:
            raise RuntimeError('Expected two separate editor processes')
        shot('transfer-ready')
        for move in (False, True):
            drag((958, 313), (958, 313))
            wait(rb'deskd: focused pid=' + source + rb' window=', 10)
            shortcut('ctrl-home')
            shortcut('shift-end')
            shot('move-selected' if move else 'copy-selected')
            drag((790, 202 if src == 'GtkEditor' else 198),
                 (310, 226 if dst == 'GtkEditor' else 222), selection=True, move=move)
            action = b'2' if move else b'1'
            serial = wait(rb'deskd: text-drop offered serial=(\d+) action=' + action, 12).group(1)
            wait(rb'deskd: text-drop completed serial=' + serial + rb' action=' + action, 12)
            wait(rb'deskd: focused pid=' + target + rb' window=', 12)
            time.sleep(2 if move else .6)
            shortcut('ctrl-s')
            shot('transfer-moved' if move else 'transfer-copied')
        shortcut('meta_l-w')
        wait(rb'deskd: child-exit pid=' + target + rb' status=0 ')
        drag((958, 313), (958, 313))
        shortcut('ctrl-s')
        time.sleep(1)
        shot('source-saved')
        shortcut('meta_l-w')
        wait(rb'deskd: child-exit pid=' + source + rb' status=0 ')
        return

    for name, key in [('GtkEditor', 'g'), ('QtEditor', 'q')]:
        if key == 'q':
            # Refresh the listing after the previous editor saved.
            qmp.key('f5')
            wait(b'files-location path=/fat/assoc ')
        launch(name.lower().replace('editor', ' editor'))
        pid = editor(name)
        # In the standard 1280x800 layout Files is at (56,88), followed
        # by the new editor at (80,112). Move it clear of the file rows.
        drag((180, 132), (860, 132))
        shot(name + '-drop-ready')
        row, target = (265, 279), (958, 313)
        if mode == 'drag-data':
            group = name == 'QtEditor'
            if group:
                mark_pair(row)
            drag(row, target)
            wait(rb'document-route request=\d+ pid=' + pid + rb' application=0', 12)
            if group:
                sibling = editor(name)
                time.sleep(1)
                shortcut('ctrl-end')
                qmp.key('x')
                shortcut('ctrl-s')
                time.sleep(.8)
                shot('additional-document')
                shortcut('meta_l-w')
                wait(rb'deskd: child-exit pid=' + sibling + rb' status=0 ')
                drag(target, target)
            time.sleep(1)
            shortcut('ctrl-home')
            shortcut('shift-end')
            shot(name + '-selected')
            y = 202 if name == 'GtkEditor' else 198
            drag((790, y), (929, y + 17), selection=True)
            time.sleep(.6)
            shortcut('ctrl-s')
            time.sleep(.7)
            shot(name + '-selection-copy')
            shortcut('meta_l-w')
            wait(rb'deskd: child-exit pid=' + pid + rb' status=0 ', 15)
            continue
        drag(row, target, cancel=True)
        drag(row, target)
        receipt = rb'document-route reply pid=' + pid + rb' accepted=1'
        wait(receipt, 12)
        time.sleep(1)
        shortcut('ctrl-end')
        qmp.key(key)
        # A second drop must ask before replacing an unsaved edit.
        drag(row, target)
        wait(rb'deskd: opened pid=' + pid + rb' window=\d+ id=\d+ parent=1', 12)
        wait(rb'deskd: commit pid=' + pid + rb' generation=')
        shot(name + '-drop-confirm')
        qmp.key('esc')
        wait(rb'deskd: retired pid=' + pid + rb'\r?\n')
        # Closing the modal retires its surface before the parent gets
        # keyboard focus back through the private Wayland connection.
        wait(rb'deskd: focused pid=' + pid + rb' window=1 identity=')
        time.sleep(.8)
        shortcut('ctrl-s')
        time.sleep(.6)
        shot(name + '-drop-saved')
        shortcut('meta_l-w')
        wait(rb'deskd: child-exit pid=' + pid + rb' status=0 ')


def check_live_capacity(serial, wait):
    # This runs only on the volatile diskless guest. Cross the old 128 MiB
    # boundary with real file writes, compare every byte and reclaim space.
    def run(command, marker=None):
        serial.sendall(b'run /fat/bin/' + command + b'\n')
        match = wait(marker) if marker else None
        wait(rb'run: pid=[0-9]+ exited status=0', 90)
        wait(b'srv> ')
        return match

    def usage():
        match = run(b'df /fat', rb'(?i:exfat)\s+(\d+)\s+(\d+)\s+(\d+)\s+\d+%\s+/fat')
        total, used, available = map(int, match.groups())
        if total != 262000 or used + available != total:
            raise RuntimeError(f'Unexpected live volume accounting: {match.group()!r}')
        return used, available

    def frames():
        serial.sendall(b'memstat\n')
        count = int(wait(rb'pmm: general=(\d+)').group(1))
        wait(b'srv> ')
        return count

    before, free = usage()
    source = b'/fat/apps/GtkEditor.app/Contents/bin/client'
    # Repeat on the same paths to exercise a second allocation after reclaim.
    for cycle in range(2):
        initial = frames()
        copies = []
        for n in range(4):
            path = f'/fat/tmp/capacity-{n}'.encode()
            run(b'cp ' + source + b' ' + path)
            copies.append(path)
            run(b'cmp -s ' + source + b' ' + path)
            peak, _ = usage()
            if peak > 128 * 1024:
                break
        if peak <= max(before, 128 * 1024):
            raise RuntimeError('Live write did not exercise the additional space')
        written = frames()
        for path in copies:
            run(b'rm ' + path)
        if usage() != (before, free):
            raise RuntimeError('Live volume failed to reclaim the temporary files')
        final = frames()
        # Each frame is 4 KiB. Allow 64 KiB of metadata and runtime variation.
        expected = (peak - before) // 4
        if min(written - initial, written - final) < expected - 16 or final > initial + 16:
            raise RuntimeError(f'Expected {expected} temporary frames, got {initial} -> {written} -> {final}')
        print(f'Live pass {cycle + 1}: free {free} KiB, peak usage {peak} KiB, '
              f'general frames {initial} -> {written} -> {final}', flush=True)

    # Interleave a second allocation between the two halves of a file.
    # Keep the neighbour live through deletion and verify its contents.
    initial = frames()
    run(b'dd if=/dev/zero of=/fat/tmp/frag bs=16384 count=32 status=none')
    run(b'cp /fat/bin/dd /fat/tmp/guard')
    midway, _ = usage()
    run(b'sh -c "/fat/bin/dd if=/dev/zero bs=16384 count=32 status=none >> /fat/tmp/frag"')
    peak, _ = usage()
    written = frames()
    run(b'rm /fat/tmp/frag')
    run(b'cmp -s /fat/bin/dd /fat/tmp/guard')
    after, _ = usage()
    returned = written - frames()
    if peak - midway != 512 or peak - after != 1024 or abs(returned - 256) > 16:
        raise RuntimeError(f'Interleaved append: KiB used {midway} -> {peak} -> {after}, '
                           f'{returned} frames returned')
    run(b'rm /fat/tmp/guard')
    if usage() != (before, free) or frames() > initial + 16:
        raise RuntimeError('Live volume failed to reclaim the interleaved files')
    print(f'Interleaved append: returned {returned} frames, neighbour verified', flush=True)


def exercise(serial, qmp, output, mode, transfer, out):
    consumed = 0

    def wait(pattern, timeout=50):
        nonlocal consumed
        start = time.monotonic()
        while True:
            found = re.search(pattern, output[consumed:])
            if found:
                consumed += found.end()
                return found
            elapsed = time.monotonic() - start
            if not consumed:
                qmp.boot_if_menu_stalled(output, elapsed)
            if elapsed > timeout:
                raise RuntimeError(f'Missing {pattern!r}, see {out}')
            try:
                data = serial.recv(16384)
            except socket.timeout:
                continue
            if not data:
                raise RuntimeError('Guest disconnected')
            output.extend(data)
            (out / 'serial.log').write_bytes(output)
            if (output.count(b'launch-failed') > int(mode == 'pressure') or
                    any(msg in output for msg in (b'kernel panic', b'bridge failed', b'private runtime unavailable',
                                                  b'CRITICAL', b'child reaped status=11', b'pressure-probe: failed'))):
                raise RuntimeError(f'Guest failure, see {out}')

    def shortcut(keys):
        qmp.call('human-monitor-command', {'command-line': f'sendkey {keys}'})
        time.sleep(.3)

    def shot(name):
        time.sleep(.5)
        frame = out / f'{name}.ppm'
        qmp.call('screendump', {'filename': str(frame)})
        with Image.open(frame) as image:
            image.save(out / f'{name}.png')
            return image.copy()

    if mode == 'replay':
        wait(b'exfat: rolled back interrupted update on /fat', 100)
    if mode == 'diskless':
        match = wait(rb'exfat: reserved (\d+) growth pages and (\d+) work bytes on live-ram', 100)
        spares, work = map(int, match.groups())
        if (spares, work) != (36, 32768):
            raise RuntimeError(f'Unexpected live growth reservation: {spares} pages, {work} bytes')
        print(f'Live growth reserve: {spares * 4} KiB, work buffers: {work // 1024} KiB', flush=True)
        prepared = int(wait(rb'exfat: prepared (\d+) metadata pages on live-ram', 100)[1])
        if not 0 < prepared < 65536:
            raise RuntimeError(f'Unexpected live metadata reservation: {prepared} pages')
        print(f'Live metadata backing: {prepared} pages ({prepared * 4} KiB)', flush=True)
    wait({'diskless': b'storage: writable RAM system volume',
          'runtime-pressure': b'exfat: mounted /fat from ahci0 ',
          'pressure': b'exfat: mounted /fat from ahci0 ',
          'viewer': b'exfat: mounted /fat from ahci0 ',
          'save-conflict': b'exfat: mounted /fat from ahci0 ',
          'text-transfer': b'exfat: mounted /fat from ahci0 ',
          'drag-data': b'exfat: mounted /fat from ahci0 ',
          'drops': b'exfat: mounted /fat from ahci0 ',
          'replay': b'exfat: mounted /fat from ahci0 ',
          'attached': b'exfat: mounted /fat from ahci0 ',
          'live-documents': b'exfat: mounted /fat from ahci0 ',
          'documents': b'exfat: mounted /fat from ahci0 ',
          'installed': b'installed-root: selected device=ahci0p2 format=ext4-v1 role=system'}[mode], 100)
    if mode == 'diskless':
        wait(rb'block: live-ram blocks=524288 block_size=512 size=268435456 fs=EXFAT +write=yes')
    wait(b'srv> ')
    if mode == 'runtime-pressure':
        serial.sendall(b'run /fat/bin/chmod 755 /fat/probe/pressure\n')
        wait(b'exited status=0')
        wait(b'srv> ')
        serial.sendall(b'bg /fat/probe/pressure\n')
        probe = wait(rb'bg: started pid=(\d+) /fat/probe/pressure')[1]
        wait(b'srv> ')
    if mode == 'pressure':
        serial.sendall(b'memstat\n')
        baseline = int(wait(rb'pmm: user=(\d+)')[1])
        wait(b'srv> ')
    if mode == 'diskless':
        check_live_capacity(serial, wait)
    if mode == 'documents':
        serial.sendall(b'run /fat/bin/sh /fat/assoc/prepare.sh\n')
        wait(b'exited status=0')
        wait(b'srv> ')
        serial.sendall(f'run /fat/bin/deskd --profile={PROFILE} --apps-trace\n'.encode())
    else:
        serial.sendall(b'run /fat/bin/deskd --apps-trace\n')
    wait(b'desktools: starting role=text')
    wait(b'deskd: commit')

    if mode == 'runtime-pressure':
        held = wait(rb'pressure-probe: released=(\d+) low=(\d+)\r?\n', 90)
        shortcut('meta_l-spc')
        wait(b'launcher opened')
        shot('under-pressure')
        qmp.key('esc')
        wait(b'launcher closed')
        wait(rb'bg: pid=' + probe + rb' exited status=0')
        recovered = rb'deskd: memory-pressure low=0 available=\d+\r?\n'
        if not re.search(recovered, output):
            wait(recovered)
        states = re.findall(rb'deskd: memory-pressure low=(\d) available=(\d+)\r?\n', output)
        if ([state for state, _ in states] != [b'1', b'0'] or
                int(states[0][1]) >= 16 << 20 or int(states[1][1]) < 32 << 20):
            raise RuntimeError(f'Pressure transitions missing or unstable: {states}')
        if output.index(b'launcher closed') > output.index(b'pressure-probe: recovered='):
            raise RuntimeError('Launcher response came after pressure ended')
        shortcut('ctrl-alt-esc')
        wait(b'deskd: exited')
        wait(b'run: pid=[0-9]+ exited status=0')
        print(f'Freed {int(held[1])} bytes while active. Desktop pressure transitions {states}')
        return

    def editor(name):
        wait(re.escape(f'desktop-bundle: launched id=srvros.{name.lower()} root=/fat/apps/{name}.app'.encode()))
        pid = wait(rb'deskd: opened pid=(\d+) window=\d+ id=1 parent=0').group(1)
        wait(rb'deskd: commit pid=' + pid + rb' generation=')
        return pid

    expected_exits = {'documents': 4, 'drag-data': 3}.get(mode, 2)
    if mode in ('viewer', 'drops', 'drag-data', 'text-transfer', 'save-conflict', 'pressure'):
        exercise_drops(qmp, wait, shortcut, shot, editor, mode, transfer)
    elif mode in ('documents', 'live-documents'):
        exercise_documents(qmp, wait, shortcut, shot, editor, mode == 'live-documents')
    else:
        apps = [('GtkEditor', 'gtk editor', 'ctrl-f', 'find'), ('QtEditor', 'qt editor', 'ctrl-f', 'find')]
        selection = ROOT / 'build/desktop-toolkits/enabled'
        if selection.is_file() and selection.read_text().split() == ['1', 'viewer']:
            apps.append(('ImageViewer', 'image viewer', 'ctrl-o', 'open'))
        expected_exits = len(apps)
        for name, query, command, dialog in apps:
            # Opening the launcher queues asynchronous bundle discovery.
            # Reopen until the 14 built-ins and the enabled toolkit apps
            # are present. A cold AHCI scan can outlast typing the query.
            for attempt in range(12):
                shortcut('meta_l-spc')
                opened = wait(rb'launcher opened windows=(\d+) items=(\d+)')
                windows, items = map(int, opened.groups())
                if items >= windows + 14 + len(apps):
                    break
                qmp.key('esc')
                wait(b'launcher closed')
            else:
                raise RuntimeError('Toolkit applications missing from launcher catalog')
            for char in query:
                qmp.key('spc' if char == ' ' else char)
            shot(f'{name}-launcher')
            qmp.key('ret')
            pid = editor(name)
            shot(name)
            shortcut(command)
            wait(rb'deskd: opened pid=' + pid + rb' window=\d+ id=\d+ parent=1')
            wait(rb'deskd: commit pid=' + pid + rb' generation=')
            shot(f'{name}-{dialog}')
            qmp.key('esc')
            wait(rb'deskd: retired pid=' + pid + rb'\r?\n')
            shortcut('meta_l-w')
            wait(rb'deskd: child-exit pid=' + pid + rb' status=0 ')
    shortcut('ctrl-alt-esc')
    wait(b'deskd: exited')
    wait(b'run: pid=[0-9]+ exited status=0')
    if mode == 'pressure':
        serial.sendall(b'memstat\n')
        stats = wait(rb'memory: launch_refused=(\d+) cache_returned_frames=(\d+) user_page_retries=(\d+)')
        supply = wait(rb'pmm: eligible general_1MiB=(\d+) tables_32MiB=(\d+) user_64MiB=(\d+) heap_returned=(\d+)')
        general, tables, user, returned = map(int, supply.groups())
        after = int(wait(rb'pmm: user=(\d+)')[1])
        if after != baseline:
            raise RuntimeError(f'User frame count changed from {baseline} to {after} after closing all apps')
        if not 0 < user <= tables <= general:
            raise RuntimeError(f'Incorrect frame supply: {supply.groups()}')
        if int(stats[1]) != 1 or output.count(b'wayland: client launch refused, insufficient memory') != 1:
            raise RuntimeError(f'Expected one admission refusal: {stats.groups()}')
        print(f'After retry: {user} eligible user frames, {returned} heap and {int(stats[2])} cache frames returned')
    if mode == 'drops' and output.count(b'document-route request=') != 4:
        raise RuntimeError('Unexpected drop count, including canceled drags')
    if b'wayland-test:' in output or output.count(b'wayland: child reaped status=0') != expected_exits:
        raise RuntimeError('Expected clean exits from all release bridges')


def prepare_interrupted_disk(disk):
    from exfat_undo import DRIVER, transform

    transform('provision', ROOT / 'build/srvros.exfat', disk, mountpoint='/fat', large=True)
    subprocess.run([DRIVER, disk, 'desktop-append-seed'], check=True)
    before = ExfatFixture(disk.read_bytes()).read('keep.txt')
    # Stop with the entire replacement on disk, before clean publication.
    cut = subprocess.run([DRIVER, disk, 'desktop-append-changed', '0', '0', '0', '3'])
    image = ExfatFixture(disk.read_bytes())
    if cut.returncode != 78 or image.data[106] != 2 or image.read('keep.txt') == before:
        raise RuntimeError('Expected a dirty, newly replaced file before replay')
    return before


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    modes = parser.add_mutually_exclusive_group()
    modes.add_argument('--viewer', dest='mode', action='store_const', const='viewer',
                       help='launch Image Viewer, drop a PNG and open it again through Files')
    modes.add_argument('--replay', dest='mode', action='store_const', const='replay',
                       help='boot an interrupted managed AHCI disk and verify automatic exFAT rollback')
    modes.add_argument('--attached', dest='mode', action='store_const', const='attached',
                       help='attach a private copy of the standard AHCI disk')
    parser.add_argument('--memory-mib', type=int, help='guest RAM for live image tests (default 512 MiB, 384 for pressure tests)')
    modes.add_argument('--runtime-pressure', dest='mode', action='store_const', const='runtime-pressure',
                       help='exercise allocator discard and desktop input while a disposable client holds memory')
    modes.add_argument('--memory-pressure', dest='mode', action='store_const', const='pressure',
                       help='refuse Qt under pressure, save in GTK, then retry Qt after closing GTK')
    modes.add_argument('--save-conflict', choices=('gtk', 'qt'),
                       help='reject stale Ctrl+S in this editor after another editor saves')
    modes.add_argument('--text-transfer', nargs='?', const='gtk-to-gtk', choices=TRANSFER_PAIRS,
                       help='copy and move text between editor processes (default: gtk-to-gtk)')
    modes.add_argument('--drag-data', dest='mode', action='store_const', const='drag-data',
                       help='drag selected text in both editors and open a pair of marked files')
    modes.add_argument('--drops', dest='mode', action='store_const', const='drops',
                       help='drag files into running editors and cancel unsaved replacement')
    modes.add_argument('--live-documents', dest='mode', action='store_const', const='live-documents',
                       help='test one-time editor choices in a live session without a profile')
    modes.add_argument('--documents', dest='mode', action='store_const', const='documents',
                       help='check Files Open With and saved defaults on a disposable profile')
    modes.add_argument('--installed', dest='mode', action='store_const', const='installed',
                       help='prepare and boot a temporary ext4 installation with OVMF_CODE and OVMF_VARS')
    parser.set_defaults(mode='diskless')
    args = parser.parse_args()
    out = OUT / args.mode if args.mode in ('viewer', 'replay') else OUT
    if args.text_transfer:
        args.mode = 'text-transfer'
        if args.text_transfer != 'gtk-to-gtk':
            out = out / args.text_transfer
    if args.save_conflict:
        args.mode = 'save-conflict'
        args.text_transfer = 'gtk-to-qt' if args.save_conflict == 'gtk' else 'qt-to-gtk'
        out = OUT / args.mode / args.save_conflict
    if args.mode == 'runtime-pressure':
        out = OUT / args.mode
    if args.mode == 'pressure':
        args.text_transfer = 'gtk-to-qt'
        out = OUT / args.mode
    if args.memory_mib is not None:
        if args.mode == 'installed' or args.memory_mib <= 0:
            parser.error('--memory-mib requires a positive RAM size and a live image')
        out = out / f'{args.memory_mib}MiB'
    else:
        args.memory_mib = 384 if args.mode in ('pressure', 'runtime-pressure') else 512
    out.mkdir(parents=True, exist_ok=True)
    output = bytearray()
    port = choose_port(30001, 38000)
    with tempfile.TemporaryDirectory() as work, (out / 'qemu.log').open('wb') as log:
        control = Path(work) / 'qmp'
        cmd = ['qemu-system-x86_64', '-nic', 'none', '-serial',
               f'tcp:127.0.0.1:{port},server=on,wait=off', '-qmp', f'unix:{control},server=on,wait=off',
               '-display', 'none', '-monitor', 'none', '-no-reboot']
        disk = None
        if args.mode == 'installed':
            import installation_image as install
            stage = Path(work) / 'stage'
            install.prepare(stage, ROOT / 'build/kernel/srvros.elf', ROOT / 'build/limine-binary/BOOTX64.EFI',
                            ext4=ROOT / 'build/srvros.ext4', init=ROOT / 'build/userspace/init.elf')
            install.apply(stage)
            if install.inspect(stage)['state'] != 'ready':
                raise RuntimeError('Failed to publish disposable installation')
            disk = stage / 'image.img'
            variables = Path(work) / 'vars.fd'
            shutil.copyfile(os.environ['OVMF_VARS'], variables)
            cmd.extend(['-M', 'q35,i8042=off', '-m', '1024M',
                        '-drive', f'if=pflash,format=raw,readonly=on,file={os.environ["OVMF_CODE"]}',
                        '-drive', f'if=pflash,format=raw,file={variables}',
                        '-vga', 'none', '-device', 'VGA,vgamem_mb=64,xres=1280,yres=800',
                        '-device', 'virtio-keyboard-pci,disable-legacy=on'])
        else:
            cmd.extend(['-M', 'q35', '-m', f'{args.memory_mib}M', '-boot', 'd', '-cdrom', str(ROOT / 'build/srvros-x86_64.iso'),
                        '-device', 'qemu-xhci,id=xhci', '-device', 'usb-kbd,bus=xhci.0'])
            if args.mode in ('runtime-pressure', 'attached', 'replay', 'viewer', 'documents', 'live-documents', 'drops', 'drag-data', 'text-transfer', 'save-conflict', 'pressure'):
                disk = Path(work) / 'desktop.exfat'
                if args.mode == 'replay':
                    original = prepare_interrupted_disk(disk)
                else:
                    shutil.copyfile(ROOT / 'build/srvros.exfat', disk)
                if args.mode == 'runtime-pressure':
                    image = ExfatFixture(disk.read_bytes())
                    image.add_directory_files('probe', {'pressure': (ROOT / 'build/tests/runtime-pressure.elf').read_bytes()})
                    disk.write_bytes(image.data)
                    del image
                if args.mode == 'viewer':
                    original_picture = prepare_picture(disk)
                elif args.mode in ('documents', 'live-documents', 'drops', 'drag-data', 'text-transfer', 'save-conflict', 'pressure'):
                    prepare_documents(disk, multiple=args.mode in ('drag-data', 'text-transfer'))
        if disk:
            cmd.extend(['-drive', f'if=none,id=disk,file={disk},format=raw', '-device', 'ich9-ahci,id=ahci',
                        '-device', 'ide-hd,drive=disk,bus=ahci.0'])
        if os.access('/dev/kvm', os.W_OK):
            cmd.extend(['-accel', 'kvm', '-cpu', 'host'])
        process = subprocess.Popen(cmd, stdout=log, stderr=log)
        try:
            with connect_serial(port, 20) as serial:
                serial.settimeout(.2)
                qmp = QMP(control)
                with qmp.sock, qmp.stream:
                    try:
                        exercise(serial, qmp, output, args.mode, args.text_transfer, out)
                    except Exception:
                        if process.poll() is None:
                            qmp.call('screendump', {'filename': str(out / 'failure.ppm')})
                        raise
        finally:
            (out / f'{args.mode}.log').write_bytes(output)
            stop_process(process)
        if args.mode == 'replay':
            from exfat_undo import DRIVER, validate
            restored = ExfatFixture(disk.read_bytes())
            if restored.read('keep.txt') != original or restored.read('anchor.txt') != b'unchanged':
                raise RuntimeError('Automatic recovery did not preserve the previous files')
            validate(disk, DRIVER, '/fat')
        if args.mode == 'viewer':
            if ExfatFixture(disk.read_bytes()).read('assoc/' + PICTURE) != original_picture:
                raise RuntimeError('Viewer changed the original PNG')
        if args.mode in ('documents', 'live-documents', 'drops', 'drag-data', 'text-transfer', 'save-conflict', 'pressure'):
            image = ExfatFixture(disk.read_bytes())
            if args.mode == 'documents':
                handlers = image.read(PROFILE.removeprefix('/fat/') + '/.config/srvros/handlers')
                if any(name.lower() == 'txt' for name, _ in image.entries(handlers)):
                    raise RuntimeError('Reset left a preferred handler for .txt on disk')
            edits = b'gqrs' if args.mode == 'documents' else b'gq'
            if args.mode == 'drag-data':
                edits = 'cafécafé'.encode()
                if image.read('assoc/Notes two.md') != b'Second filex':
                    raise RuntimeError('The additional editor did not save the second marked file')
            actual = image.read('assoc/' + DOCUMENT)
            expected = ORIGINAL + edits
            if args.mode == 'pressure':
                expected = ORIGINAL + b'x'
                if any(name.startswith('wl-run-') for name, _ in image.entries(image.read('tmp'))):
                    raise RuntimeError('Abandoned private Wayland runtime after refusal and retry')
            if args.mode == 'save-conflict':
                expected = ORIGINAL[:-1] + b'z'
                if image.read('assoc/rescue') != ORIGINAL + b'xy':
                    raise RuntimeError('Save As lost unsaved edits or the next Ctrl+S used the old file')
            if args.mode == 'text-transfer':
                expected = b'\r\nsecond'
                other = image.read('assoc/Notes two.md')
                if other != 'Second filecafécafé'.encode():
                    raise RuntimeError(f'Unexpected destination text {other[:80]!r}')
            if actual != expected:
                raise RuntimeError(f'Expected {expected!r} in {DOCUMENT}, got {actual[:80]!r}')
    print(f'Desktop toolkit {args.mode} smoke passed. Evidence in {out}')


if __name__ == '__main__':
    main()
