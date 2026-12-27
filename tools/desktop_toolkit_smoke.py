#!/usr/bin/env python3
"""Launch both editors from Home on the live ISO or a disposable installation."""
import argparse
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
from displayd_frame_smoke import choose_port, connect_serial, stop_process

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / 'build/review/desktop-toolkits'


def exercise(serial, qmp, output, mode):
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
                raise RuntimeError(f'Missing {pattern!r}, see {OUT}')
            try:
                data = serial.recv(16384)
            except socket.timeout:
                continue
            if not data:
                raise RuntimeError('Guest disconnected')
            output.extend(data)
            (OUT / 'serial.log').write_bytes(output)
            if any(msg in output for msg in (b'kernel panic', b'launch-failed', b'bridge failed', b'private runtime unavailable', b'CRITICAL')):
                raise RuntimeError(f'Guest failure, see {OUT}')

    def shortcut(keys):
        qmp.call('human-monitor-command', {'command-line': f'sendkey {keys}'})
        time.sleep(.3)

    def shot(name):
        time.sleep(.5)
        frame = OUT / f'{name}.ppm'
        qmp.call('screendump', {'filename': str(frame)})
        with Image.open(frame) as image:
            image.save(OUT / f'{name}.png')

    wait({'diskless': b'storage: writable RAM system volume',
          'attached': b'exfat: mounted /fat from ahci0 ',
          'installed': b'installed-root: selected device=ahci0p2 format=ext4-v1 role=system'}[mode], 100)
    wait(b'srv> ')
    serial.sendall(b'run /fat/bin/deskd --apps-trace\n')
    wait(b'desktools: starting role=text')
    wait(b'deskd: commit')
    for name in ('GtkEditor', 'QtEditor'):
        shortcut('meta_l-spc')
        wait(b'launcher opened')
        for char in name.lower().replace('editor', ' editor'):
            qmp.key('spc' if char == ' ' else char)
        shot(f'{name}-launcher')
        qmp.key('ret')
        wait(re.escape(f'desktop-bundle: launched id=srvros.{name.lower()} root=/fat/apps/{name}.app'.encode()))
        pid = wait(rb'deskd: opened pid=(\d+) window=\d+ id=1 parent=0').group(1)
        wait(rb'deskd: commit pid=' + pid + rb' generation=')
        shot(name)
        shortcut('ctrl-f')
        wait(rb'deskd: opened pid=' + pid + rb' window=\d+ id=\d+ parent=1')
        wait(rb'deskd: commit pid=' + pid + rb' generation=')
        shot(f'{name}-find')
        qmp.key('esc')
        wait(rb'deskd: retired pid=' + pid + rb'\r?\n')
        shortcut('meta_l-w')
        wait(rb'deskd: child-exit pid=' + pid + rb' status=0 ')
    shortcut('ctrl-alt-esc')
    wait(b'deskd: exited')
    wait(b'run: pid=[0-9]+ exited status=0')
    if b'wayland-test:' in output or output.count(b'wayland: child reaped status=0') != 2:
        raise RuntimeError('Expected two clean exits from release bridges')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    modes = parser.add_mutually_exclusive_group()
    modes.add_argument('--attached', dest='mode', action='store_const', const='attached',
                       help='attach a private copy of the standard AHCI disk')
    modes.add_argument('--installed', dest='mode', action='store_const', const='installed',
                       help='prepare and boot a temporary ext4 installation with OVMF_CODE and OVMF_VARS')
    parser.set_defaults(mode='diskless')
    args = parser.parse_args()
    OUT.mkdir(parents=True, exist_ok=True)
    output = bytearray()
    port = choose_port(30001, 38000)
    with tempfile.TemporaryDirectory() as work, (OUT / 'qemu.log').open('wb') as log:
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
            cmd.extend(['-M', 'q35', '-m', '512M', '-boot', 'd', '-cdrom', str(ROOT / 'build/srvros-x86_64.iso'),
                        '-device', 'qemu-xhci,id=xhci', '-device', 'usb-kbd,bus=xhci.0'])
            if args.mode == 'attached':
                disk = Path(work) / 'desktop.exfat'
                shutil.copyfile(ROOT / 'build/srvros.exfat', disk)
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
                        exercise(serial, qmp, output, args.mode)
                    except Exception:
                        if process.poll() is None:
                            qmp.call('screendump', {'filename': str(OUT / 'failure.ppm')})
                        raise
        finally:
            (OUT / f'{args.mode}.log').write_bytes(output)
            stop_process(process)
    print(f'Desktop GTK and Qt launcher smoke passed. Evidence in {OUT}')


if __name__ == '__main__':
    main()
