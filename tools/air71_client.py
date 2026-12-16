#!/usr/bin/env python3
"""Unprivileged Air7,1 trial service client. Installation is called by the trial preparation script."""
import json
from pathlib import Path
import socket
import struct
import subprocess
import sys
import time

from air71_service import SOCKET, USB, SERIAL, VOLUME, payload_limits, require, boot, hardware_test


def send_payload(conn, folder):
    manifest = json.loads((folder / 'manifest.json').read_bytes())
    for name, limit in payload_limits(manifest).items():
        path = folder / name
        size = path.stat().st_size
        require(0 < size <= limit, 'unexpected size for ' + name)
        conn.sendall(struct.pack('!I', size))
        with path.open('rb') as f:
            require(conn.sendfile(f, count=size) == size, 'short upload')


def request(header, folder=None):
    with socket.socket(socket.AF_UNIX, socket.SOCK_STREAM) as conn:
        conn.settimeout(315)
        conn.connect(SOCKET)
        _, uid, _ = struct.unpack('3i', conn.getsockopt(socket.SOL_SOCKET, socket.SO_PEERCRED, 12))
        require(uid == 0, 'expected a system socket')
        conn.sendall((header + '\n').encode('ascii'))
        if folder is not None:
            send_payload(conn, folder)
        conn.shutdown(socket.SHUT_WR)
        with conn.makefile('rb') as f:
            reply = json.loads(f.readline(16384))
    if not reply['ok']:
        raise RuntimeError(reply['error'])
    return reply


def run(action, *, old=None, release=None, seal=None):
    require(action in ('status', 'check', 'verify', 'install', 'arm', 'cancel'), 'unknown operation')
    if action in ('status', 'cancel'):
        # The socket accepts one instance. A just-finished process can still be exiting.
        for attempt in range(4):
            try:
                return request(action)
            except (ConnectionResetError, BrokenPipeError, json.JSONDecodeError):
                if attempt == 3:
                    raise
                time.sleep(0.35)
    if action == 'arm':
        require(release and boot.RELEASE_RE.fullmatch(release) and seal, 'expected release and seal')
        require(boot.digest(boot.BASE / release / 'manifest.json') == seal, 'wrong installed seal')
        from air71_once import validate_sessions
        mount = hardware_test.volume_mount(VOLUME)
        require(USB.resolve(strict=True) == SERIAL.resolve(strict=True)
                and mount.stat().st_dev == USB.stat().st_rdev, 'wrong workspace device')
        work = mount / 'srvros-work'
        require((work/'.workspace').read_bytes() == b'SRVROS-WORKSPACE-V1 6ada85bb\n', 'workspace marker')
        names = validate_sessions(sorted(p.name for p in (work/'Logs').glob('session-*') if p.is_dir()))
        result = request(f'arm-usb {release} {seal}\n' + ' '.join(names))
        require(result['selection'] == 'armed' and result['current'] == release, 'arm failed')
        return result
    header, folder = action, None
    if action in ('verify', 'install'):
        require(boot.RELEASE_RE.fullmatch(release) and boot.RELEASE_RE.fullmatch(old),
                'bad release identifier')
        folder = boot.STAGE / release
        boot.verify(folder, release)
        require(boot.digest(folder / 'manifest.json') == seal, 'staged manifest changed')
        header = f'{action} {old} {release} {seal}'
    dev = USB.resolve(strict=True)
    mount = hardware_test.volume_mount(VOLUME)
    require(dev == SERIAL.resolve(strict=True) == Path('/dev/disk/by-uuid/6ADA-85BB').resolve(strict=True)
            and mount.stat().st_dev == dev.stat().st_rdev, 'wrong workspace device')
    def udisks(command):
        subprocess.run(['udisksctl', command, '--no-user-interaction', '-b', str(dev)], check=True)
    udisks('unmount')
    try:
        result = request(header, folder)
    finally:
        require(dev == USB.resolve(strict=True) == SERIAL.resolve(strict=True), 'USB changed')
        udisks('mount')
    require(hardware_test.volume_mount(VOLUME).stat().st_dev == dev.stat().st_rdev,
            'workspace did not remount')
    if old:
        require(result['current'] == (release if action == 'install' else old), 'wrong installed release')
    return result


if __name__ == '__main__':
    if sys.argv[1:] not in (['status'], ['check'], ['cancel']):
        sys.exit('Usage: python3 tools/air71_client.py status|check|cancel')
    try:
        result = run(sys.argv[1])
        print(result['checks'], end='')
        if sys.argv[1] == 'cancel':
            print('Cleared the Air7,1 one-time request.')
        else:
            print('Verified current', result['current'], 'and recovery. Ubuntu default. One-time request:',
                  result.get('selection', 'unsupported by installed service'),
                  'USB return guard', 'supported' if result.get('usb_return_guard') else 'unavailable')
    except (OSError, ValueError, RuntimeError, subprocess.CalledProcessError) as error:
        sys.exit(f'Air7,1 service: {error}')
