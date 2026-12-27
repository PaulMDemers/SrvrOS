#!/usr/bin/env python3
"""Test Node on an isolated QEMU Ethernet link with an independent IPv6 peer."""
import argparse
from ipaddress import IPv6Address
from pathlib import Path
import socket
import struct
import subprocess
import sys
import tempfile
from node_linux_apps import guest, App

PEER = IPv6Address('fe80::2').packed
GUEST = IPv6Address('fe80::5054:ff:fe12:3456').packed
MAC = bytes.fromhex('525400123456')
HOST = bytes.fromhex('020000000002')


def checksum(src, dst, proto, body):
    data = src + dst + struct.pack('!II', len(body), proto) + body
    if len(data) % 2:
        data += b'\0'
    total = sum(word for word, in struct.iter_unpack('!H', data))
    while total >> 16:
        total = (total & 65535) + (total >> 16)
    return total ^ 65535


def send(peer, proto, body):
    pos = 2 if proto == 58 else 6
    check = checksum(PEER, GUEST, proto, body)
    body = body[:pos] + struct.pack('!H', check or 65535) + body[pos+2:]
    packet = MAC + HOST + struct.pack('!HIHBB', 0x86dd, 6 << 28, len(body), proto, 255)
    packet += PEER + GUEST + body
    peer.sendall(struct.pack('!I', len(packet)) + packet)


def read(peer, n):
    data = bytearray()
    while len(data) < n:
        chunk = peer.recv(n - len(data))
        if not chunk:
            raise EOFError('Ethernet link closed')
        data.extend(chunk)
    return bytes(data)


def receive(peer):
    while True:
        size, = struct.unpack('!I', read(peer, 4))
        assert 14 <= size <= 65535
        frame = read(peer, size)
        if frame[12:14] != b'\x86\xdd':
            continue
        assert frame[6:12] == MAC and frame[22:38] == GUEST
        n, proto = struct.unpack('!HB', frame[18:21])
        body = frame[54:54+n]
        assert len(body) == n and checksum(GUEST, frame[38:54], proto, body) == 0
        return proto, body


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--qemu', default='qemu-system-x86_64')
    parser.add_argument('--iso', default='build/node-linux/audit.iso')
    parser.add_argument('--node', default='build/node-linux/node.stripped')
    parser.add_argument('--kvm', action='store_true')
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(dir='build/node-linux') as tmp:
        disk = Path(tmp) / 'node.exfat'
        subprocess.run([sys.executable, 'tools/mk_exfat_image.py', disk, 'node=' + args.node,
                        'wire.cjs=tools/fixtures/node-audit/wire.cjs'], check=True)
        peer, link = socket.socketpair()
        with peer, link, guest(args, disk, virtio_disk=True, link=link) as (serial, _):
            peer.settimeout(10)
            app = App(serial, 'wire.cjs')
            app.wait(b'wire ready', timeout=120)
            send(peer, 58, struct.pack('!II', 128 << 24, 1234) + b'hello')
            proto, body = receive(peer)
            assert proto == 58 and body[0] == 129 and body[8:] == b'hello'
            send(peer, 17, struct.pack('!HHHH', 28081, 28080, 20, 0) + b'wire request')
            proto, body = receive(peer)
            assert proto == 58 and body[0] == 135 and body[8:24] == PEER
            send(peer, 58, struct.pack('!II', 136 << 24, 0x60000000) + PEER + bytes([2, 1]) + HOST)
            proto, body = receive(peer)
            assert proto == 17 and struct.unpack('!HHH', body[:6]) == (28080, 28081, 18)
            assert body[8:] == b'wire reply'
            app.finish(0, 'wire passed')
            print('IPv6 HTTP loopback, Ethernet ICMPv6, NDP and UDP passed')


if __name__ == '__main__':
    main()
