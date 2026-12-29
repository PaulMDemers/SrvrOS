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


GLOBAL = IPv6Address('2001:db8:1:0:5054:ff:fe12:3456').packed
REMOTE = IPv6Address('2001:db8:2::99').packed
GROUP = IPv6Address('ff02::1234').packed


def send(peer, proto, body, src=PEER, dst=GUEST):
    mac = b'\x33\x33' + dst[-4:] if dst[0] == 255 else MAC
    pos = {58: 2, 17: 6, 6: 16}[proto]
    check = checksum(src, dst, proto, body)
    body = body[:pos] + struct.pack('!H', check or 65535) + body[pos+2:]
    packet = mac + HOST + struct.pack('!HIHBB', 0x86dd, 6 << 28, len(body), proto, 255)
    packet += src + dst + body
    peer.sendall(struct.pack('!I', len(packet)) + packet)


def read(peer, n):
    data = bytearray()
    while len(data) < n:
        chunk = peer.recv(n - len(data))
        if not chunk:
            raise EOFError('Ethernet link closed')
        data.extend(chunk)
    return bytes(data)


def datagram(peer, payload, src=PEER, dst=GUEST, port=28080, source=28081):
    send(peer, 17, struct.pack('!HHHH', source, port, len(payload)+8, 0) + payload, src, dst)


def receive(peer, src=GUEST, dst=None):
    while True:
        size, = struct.unpack('!I', read(peer, 4))
        assert 14 <= size <= 65535
        frame = read(peer, size)
        if frame[12:14] != b'\x86\xdd':
            continue
        assert frame[6:12] == MAC and frame[22:38] == src
        if dst:
            assert frame[38:54] == dst
            assert frame[:6] == (b'\x33\x33' + dst[-4:] if dst[0] == 255 else HOST)
            if dst == GROUP:
                assert frame[21] == 3
        n, proto = struct.unpack('!HB', frame[18:21])
        body = frame[54:54+n]
        assert len(body) == n and checksum(src, frame[38:54], proto, body) == 0
        return proto, body


def routed_http(peer):
    proto, syn = receive(peer, GLOBAL, REMOTE)
    client, port, initial = struct.unpack('!HHI', syn[:8])
    assert proto == 6 and port == 8080 and syn[13] == 2
    expected = (initial + 1) & 0xffffffff
    seq = 12345

    def respond(flags, data=b''):
        header = struct.pack('!HHIIBBHHH', port, client, seq, expected, 80, flags, 8192, 0, 0)
        send(peer, 6, header + data, REMOTE, GLOBAL)

    respond(0x12)
    seq += 1
    request = bytearray()
    for _ in range(12):
        proto, segment = receive(peer, GLOBAL, REMOTE)
        sport, dport, number, ack = struct.unpack('!HHII', segment[:12])
        assert proto == 6 and (sport, dport) == (client, port)
        assert number == expected and ack == seq
        chunk = segment[(segment[12] >> 4)*4:]
        request.extend(chunk)
        expected = (expected + len(chunk)) & 0xffffffff
        if b'\r\n\r\n' in request:
            break
        if chunk:
            respond(16)
    assert request.startswith(b'GET /routed HTTP/1.1\r\n') and request.endswith(b'\r\n\r\n')
    data = b'HTTP/1.1 200 OK\r\nContent-Length: 7\r\nConnection: close\r\n\r\noutside'
    respond(0x19, data)
    seq += len(data) + 1
    for _ in range(6):
        proto, segment = receive(peer, GLOBAL, REMOTE)
        assert proto == 6 and struct.unpack('!I', segment[8:12])[0] == seq
        if segment[13] & 1:
            expected = (expected + 1) & 0xffffffff
            respond(16)
            return
    raise AssertionError('missing TCP close')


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
                        'as-user=build/node-linux/as-user', 'wire.cjs=tools/fixtures/node-audit/wire.cjs'], check=True)
        peer, link = socket.socketpair()
        with peer, link, guest(args, disk, virtio_disk=True, link=link) as (serial, _):
            peer.settimeout(10)
            app = App(serial, '/fat/bin/wire.cjs', program='as-user')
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
            app.wait(b'joined', timeout=15)
            # Autonomous /64 and a link-local recursive DNS server.
            ra = struct.pack('!IBB HII', 134 << 24, 64, 0, 300, 0, 0)
            ra += struct.pack('!BBBBIII', 3, 4, 64, 192, 600, 300, 0) + GLOBAL[:8] + bytes(8)
            ra += struct.pack('!BBHI', 25, 3, 0, 300) + PEER
            send(peer, 58, ra, dst=IPv6Address('ff02::1').packed)
            datagram(peer, b'announcement', dst=GROUP)
            proto, body = receive(peer, dst=GROUP)
            assert proto == 17 and body[8:] == b'multicast'
            app.wait(b'left', timeout=15)
            datagram(peer, b'after leave', dst=GROUP)
            datagram(peer, b'continue')
            proto, body = receive(peer, dst=PEER)
            port, server = struct.unpack('!HH', body[:4])
            query = body[8:]
            assert proto == 17 and server == 53
            assert query[12:] == b'\x07service\x07example\x00\x00\x1c\x00\x01'
            answer = query[:2] + struct.pack('!HHHHH', 0x8180, 1, 1, 0, 0) + query[12:]
            answer += struct.pack('!HHHIH', 0xc00c, 28, 1, 60, 16) + REMOTE
            datagram(peer, answer[:-1], port=port, source=53)
            datagram(peer, answer, port=port, source=53)
            # Node's c-ares Resolver uses the explicitly selected off-link server.
            proto, body = receive(peer, GLOBAL, REMOTE)
            port, server = struct.unpack('!HH', body[:4])
            assert proto == 17 and server == 53 and body[20:20+len(query)-12].lower() == query[12:]
            answer = body[8:10] + answer[2:12] + body[20:20+len(query)-12] + answer[len(query):]
            datagram(peer, answer, REMOTE, GLOBAL, port=port, source=53)
            proto, body = receive(peer, GLOBAL, REMOTE)
            assert proto == 17 and body[8:] == b'routed'
            datagram(peer, b'routed reply', REMOTE, GLOBAL)
            routed_http(peer)
            app.finish(0, 'wire passed')
            print('UID 1001 HTTP, ICMPv6, NDP, multicast, RA, AAAA, routed UDP and HTTP passed')


if __name__ == '__main__':
    main()
