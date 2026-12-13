#!/usr/bin/env python3
"""Verify wallpaper modes and persistence in the native desktop."""
import argparse
import os
from pathlib import Path
import socket
import subprocess
import tempfile
import time

from desktop_foundation_smoke import QMP
from displayd_frame_smoke import choose_port, connect_serial, stop_process
from displayd_resolution_smoke import build_iso
from exfat_test_image import ExfatFixture
from serial_records import desktop_progress_end
from virtio_gpu_present_smoke import ppm


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('mode', choices=('slideshow', 'daylight'))
    mode = parser.parse_args().mode
    root = Path(__file__).resolve().parents[1]
    out = root / 'build/review' / f'desktop-{mode}'
    out.mkdir(parents=True, exist_ok=True)
    port = choose_port(30001, 38000)
    output = b''
    consumed = 0
    with tempfile.TemporaryDirectory(prefix=f'srvros-{mode}-') as directory:
        tmp = Path(directory)
        disk = tmp / 'disk.exfat'
        disk_image = (root / 'build/srvros.exfat').read_bytes()
        if mode == 'slideshow':
            fixture = ExfatFixture(disk_image)
            fixture.add_directory_files('wallpaper-input', {'Import.png': (root / 'assets/wallpapers/tideglass.png').read_bytes()})
            disk_image = fixture.data
        disk.write_bytes(disk_image)
        iso = build_iso(str(root), str(tmp), 1280, 800, os.environ.copy())
        command = ['qemu-system-x86_64', '-M', 'q35', '-m', '512M', '-cdrom', str(iso), '-boot', 'd',
                   '-drive', f'if=none,id=disk,file={disk},format=raw', '-device', 'ich9-ahci,id=ahci',
                   '-device', 'ide-hd,drive=disk,bus=ahci.0', '-device', 'qemu-xhci,id=xhci',
                   '-device', 'usb-kbd,bus=xhci.0', '-serial', f'tcp:127.0.0.1:{port},server=on,wait=off',
                   '-qmp', f'unix:{tmp / "qmp"},server=on,wait=off', '-display', 'none', '-monitor', 'none',
                   '-no-reboot', '-rtc', 'base=2026-10-18T12:00:00,clock=vm']
        with (out / 'qemu.log').open('wb') as errors, (out / 'serial.log').open('wb') as trace:
            process = subprocess.Popen(command, stdout=errors, stderr=errors)
            try:
                serial = connect_serial(port, 20)
                serial.settimeout(.2)
                qmp = QMP(tmp / 'qmp')
                pointer = [24, 56]

                def wait(marker, timeout=45):
                    nonlocal output, consumed
                    start = time.monotonic()
                    next_notice = 25
                    while (end := desktop_progress_end(output, marker, consumed, app_startup=True)) is None:
                        elapsed = time.monotonic() - start
                        if elapsed >= next_notice:
                            print(f'desktop-{mode}: waiting for {marker.decode().strip()}', flush=True)
                            next_notice += 25
                        if not consumed and marker == b'srv> ':
                            qmp.boot_if_menu_stalled(output, elapsed)
                        if elapsed > timeout or process.poll() is not None:
                            qmp.call('screendump', {'filename': str(out / 'failure.ppm')})
                            raise RuntimeError(f'Missing {marker!r}; see {out}')
                        try:
                            chunk = serial.recv(16384)
                            if not chunk:
                                raise RuntimeError('serial disconnected')
                            trace.write(chunk)
                            trace.flush()
                            output += chunk
                        except socket.timeout:
                            pass
                    consumed = end

                def key(combo):
                    qmp.call('human-monitor-command', {'command-line': f'sendkey {combo}'})
                    time.sleep(.25)

                def click(x, y):
                    qmp.mouse(x - pointer[0], y - pointer[1])
                    pointer[:] = [x, y]
                    qmp.mouse(0, 0, 1)
                    qmp.mouse(0, 0, 0)

                def shot(name):
                    time.sleep(.4)
                    path = out / f'{name}.ppm'
                    qmp.call('screendump', {'filename': str(path)})
                    width, _, data = ppm(path)
                    return tuple(data[(y * width + x) * 3:(y * width + x) * 3 + 3]
                                 for x, y in ((900, 90), (950, 320), (1130, 540)))

                def wallpaper_tab():
                    click(271, 164)

                def open_settings():
                    click(790, 750)
                    wait(b'desktools: starting role=settings')
                    wait(b'deskd: commit')
                    wallpaper_tab()

                def resize_settings():
                    qmp.mouse(620 - pointer[0], 695 - pointer[1]); pointer[:] = [620, 695]
                    qmp.mouse(0, 0, 1); qmp.mouse(-220, -240, 1); qmp.mouse(0, 0, 0)
                    pointer[:] = [400, 455]
                    wait(b'frame=56,88,342,365')

                def type_path(value):
                    names = {'/': 'slash', '-': 'minus', '.': 'dot'}
                    for char in value:
                        qmp.key(names.get(char, char.lower()), char.isupper())

                def offset(value):
                    click(405, 164)
                    click(140, 496)
                    key('ctrl-a')
                    for char in value:
                        if char == '+':
                            qmp.key('equal', True)
                        elif char == ':':
                            qmp.key('semicolon', True)
                        else:
                            qmp.key('minus' if char == '-' else char)
                    qmp.key('ret')

                def stop_desktop():
                    key('f10')
                    key('end')
                    key('ret')
                    wait(b'deskd: exited', 60)
                    wait(b'srv> ')

                def start_desktop():
                    pointer[:] = [24, 56]
                    serial.sendall(b'run /fat/bin/deskd --apps-trace\n')

                def checkbox(name):
                    width, _, data = ppm(out / f'{name}.ppm')
                    color = bytes.fromhex('2674b8')
                    return sum(data[(y * width + x) * 3:(y * width + x) * 3 + 3] == color
                               for y in range(511, 524) for x in range(255, 270))

                def test_slideshow():
                    click(136, 220)
                    wait(b'picker ready mode=1')
                    key('ctrl-l')
                    type_path('/fat/wallpaper-input')
                    qmp.key('ret')
                    wait(b'picker ready mode=1 items=1 path=/fat/wallpaper-input')
                    key('tab')
                    type_path('Import.png')
                    qmp.key('ret')
                    wait(b'deskd: wallpaper loaded id=100', 60)

                    click(460, 220)
                    key('home')
                    qmp.key('down')
                    qmp.key('ret')
                    shot('slideshow-unchecked')
                    click(326, 460)
                    click(132, 571)
                    shot('slideshow-selected')
                    assert checkbox('slideshow-unchecked') == 0 and checkbox('slideshow-selected') > 0
                    click(134, 264)
                    key('home')
                    qmp.key('ret')
                    click(326, 264)
                    wait(b'deskd: slideshow image=2 minutes=1', 60)
                    print('desktop-slideshow: gallery choices and checkmarks verified', flush=True)
                    stop_desktop()
                    serial.sendall(b'cat /fat/home/desktop.conf\n')
                    wait(b'srvros-desktop-v11')
                    wait(b'wallpaper_mode=1\r\nslideshow_mask=10\r\nslideshow_minutes=1')
                    wait(b'srv> ')

                    start_desktop()
                    wait(b'deskd: slideshow image=2 minutes=1', 60)
                    open_settings()
                    restored = shot('slideshow-restored')
                    assert checkbox('slideshow-restored') > 0
                    print('desktop-slideshow: selection and interval restored', flush=True)
                    wait(b'deskd: slideshow image=100 minutes=1', 130)
                    assert shot('slideshow-rotated') != restored
                    print('desktop-slideshow: timed rotation verified', flush=True)
                    key('pgdn')
                    shot('slideshow-before-removal')
                    click(146, 624)
                    wait(b'deskd: wallpaper removed id=100 fallback=0 image=2', 60)
                    key('pgup')
                    resize_settings()
                    click(137, 220)
                    shot('slideshow-compact-interval')
                    qmp.key('esc')
                    stop_desktop()
                    serial.sendall(b'cat /fat/home/desktop.conf\n')
                    wait(b'wallpaper_mode=0\r\nslideshow_mask=2\r\nslideshow_minutes=1')
                    wait(b'srv> ')

                def test_daylight():
                    click(465, 220)
                    key('end')
                    qmp.key('ret')
                    wait(b'deskd: daylight style=1 first=3 ', 70)
                    click(325, 305)
                    wait(b'deskd: daylight style=2 first=3 ', 70)
                    noon = shot('daylight-noon')

                    offset('-05:45')
                    wait(b'deskd: daylight style=2 first=1 second=2 ', 70)
                    dawn = shot('daylight-dawn')
                    offset('+06:15')
                    wait(b'deskd: daylight style=2 first=6 second=7 ', 70)
                    dusk = shot('daylight-dusk')
                    offset('+12:00')
                    wait(b'deskd: daylight style=2 first=0 second=0 ', 70)
                    night = shot('daylight-night')
                    assert len({noon, dawn, dusk, night}) == 4
                    assert all(red > blue for red, _, blue in noon), 'Copper Dusk noon lost its warm palette'
                    assert all(blue > red for red, _, blue in night), 'Copper Dusk night lost its cool palette'
                    print('desktop-daylight: noon, dawn, dusk and night verified', flush=True)

                    wallpaper_tab()
                    resize_settings()
                    shot('daylight-compact')
                    stop_desktop()
                    serial.sendall(b'cat /fat/home/desktop.conf\n')
                    wait(b'srvros-desktop-v12')
                    wait(b'daylight_wallpaper=2')
                    wait(b'srv> ')
                    assert output.count(b'deskd: daylight style=2 first=0 second=0 ') == 1

                    start_desktop()
                    wait(b'deskd: daylight style=2 first=0 second=0 ', 70)
                    assert shot('daylight-restored') == night
                    stop_desktop()
                    serial.sendall(b'run /fat/bin/rm /fat/share/wallpapers/daylight/2-0.png\n')
                    wait(b'exited status=0')
                    wait(b'srv> ')
                    start_desktop()
                    wait(b'daylight unavailable style=2', 70)
                    wait(b'deskd: wallpaper loaded id=2', 70)
                    assert shot('daylight-fallback') != night
                    stop_desktop()

                wait(b'srv> ', 100)
                start_desktop()
                wait(b'desktools: starting role=text')
                wait(b'deskd: commit')
                open_settings()
                (test_slideshow if mode == 'slideshow' else test_daylight)()
                if b'failure=1' in output or b'deskd: FAIL' in output or b'exception:' in output:
                    raise RuntimeError('Guest failure; see serial.log')
                serial.close()
                qmp.stream.close()
                qmp.sock.close()
            finally:
                stop_process(process)
    print(f'desktop-{mode}: PASS native selection, updates, compact Settings, restart and fallback. Evidence: {out}')


if __name__ == '__main__':
    main()
