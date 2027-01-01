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
import time
from node_linux_apps import guest, App

PEER = IPv6Address('fe80::2').packed
GUEST = IPv6Address('fe80::5054:ff:fe12:3456').packed
MAC = bytes.fromhex('525400123456')
HOST = bytes.fromhex('020000000002')


def checksum(src, dst, proto, body, raw=False):
    data = body if raw else src + dst + struct.pack('!II', len(body), proto) + body
    if len(data) % 2:
        data += b'\0'
    total = sum(word for word, in struct.iter_unpack('!H', data))
    while total >> 16:
        total = (total & 65535) + (total >> 16)
    return total ^ 65535


GLOBAL = IPv6Address('2001:db8:1:0:5054:ff:fe12:3456').packed
REMOTE = IPv6Address('2001:db8:2::99').packed
GROUP = IPv6Address('ff02::1234').packed


def send(peer, proto, body, src=PEER, dst=GUEST, alert=False, *, mac=MAC, hops=255):
    mac = b'\x33\x33' + dst[-4:] if dst[0] == 255 else mac
    pos = {58: 2, 17: 6, 6: 16, 103: 2}[proto]
    check = checksum(src, dst, proto, body)
    body = body[:pos] + struct.pack('!H', check or 65535) + body[pos+2:]
    if alert:
        body = (ALERT if alert is True else alert) + body
    packet = mac + HOST + struct.pack('!HIHBB', 0x86dd, 6 << 28, len(body),
                                      0 if alert else proto, 1 if alert else hops)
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


BAD = IPv6Address('2001:db8:bad:0:5054:ff:fe12:3456').packed
SSM = IPv6Address('ff32::2345').packed
ALL = IPv6Address('ff02::1').packed
ALERT = bytes.fromhex('3a00050200000100')
SOURCE4 = bytes([10, 0, 2, 2])
GROUP4 = bytes([232, 1, 2, 3])


def ethernet(peer, mac=MAC):
    size, = struct.unpack('!I', read(peer, 4))
    assert 14 <= size <= 65535
    frame = read(peer, size)
    assert frame[6:12] == mac
    return frame


def report(frame, guest_addr=GUEST):
    v6 = frame[12:14] == b'\x86\xdd'
    if v6:
        if frame[20] != 0:
            return None
        if frame[62] in (131, 132):
            dst = frame[38:54]
            body = frame[62:86]
            assert frame[21] == 1 and frame[22:38] == guest_addr and frame[54:62] == ALERT
            assert checksum(guest_addr, dst, 58, body) == 0
            assert dst == (body[8:] if body[0] == 131 else IPv6Address('ff02::2').packed)
            return body[0], body[8:], b''
        assert frame[:6] == bytes.fromhex('333300000016')
        assert frame[21] == 1 and frame[22:38] == guest_addr
        assert frame[38:54] == IPv6Address('ff02::16').packed and frame[54:62] == ALERT
        body = frame[62:54 + int.from_bytes(frame[18:20], 'big')]
        assert body[0] == 143 and checksum(guest_addr, frame[38:54], 58, body) == 0
    else:
        if frame[12:14] != b'\x08\x00' or frame[23] != 2:
            return None
        if frame[38] in (0x12, 0x16, 0x17):
            body = frame[38:46]
            assert frame[22] == 1 and frame[34:38] == bytes.fromhex('94040000')
            assert checksum(b'', b'', 0, body, raw=True) == 0
            assert frame[30:34] == (body[4:] if body[0] in (18, 22) else bytes([224, 0, 0, 2]))
            return body[0], body[4:], b''
        assert frame[:6] == bytes.fromhex('01005e000016')
        assert frame[14] == 0x46 and frame[22] == 1 and frame[30:38] == bytes.fromhex('e000001694040000')
        assert checksum(b'', b'', 0, frame[14:38], raw=True) == 0
        body = frame[38:14 + int.from_bytes(frame[16:18], 'big')]
        assert body[0] == 0x22 and checksum(b'', b'', 0, body, raw=True) == 0
    assert body[6:8] == b'\0\1'
    width = 16 if v6 else 4
    count = int.from_bytes(body[10:12], 'big')
    assert len(body) == 12 + (1 + count)*width
    return body[8], body[12:12+width], body[12+width:]


def expect_report(peer, kind, group, source=b'', *, mac=MAC, guest_addr=GUEST):
    for _ in range(32):
        record = report(ethernet(peer, mac), guest_addr)
        if record == (kind, group, source):
            print('MLD' if len(group) == 16 else 'IGMP', 'record', kind, group.hex(), source.hex() or 'any', flush=True)
            return
    raise AssertionError('missing listener report')


def ipv4(peer, dst, proto, body, src=SOURCE4, *, mac=MAC, ttl=1):
    alert = bytes.fromhex('94040000') if proto == 2 else b''
    header = struct.pack('!BBHHHBBH', 0x46 if alert else 0x45, 0, 20+len(alert)+len(body),
                         1, 0, ttl, proto, 0) + src + dst + alert
    check = checksum(b'', b'', 0, header, raw=True)
    header = header[:10] + struct.pack('!H', check) + header[12:]
    mac = b'\x01\x00\x5e' + bytes([dst[1] & 127]) + dst[2:] if dst[0] >= 224 else mac
    packet = mac + HOST + b'\x08\x00' + header + body
    peer.sendall(struct.pack('!I', len(packet)) + packet)


def udp4(peer, text, src=SOURCE4, dst=GROUP4):
    ipv4(peer, dst, 17, struct.pack('!HHHH', 28081, 28082, len(text)+8, 0) + text, src)


def advertise(peer, address):
    ra = struct.pack('!IBB HII', 134 << 24, 64, 0, 300, 0, 0)
    ra += struct.pack('!BBBBIII', 3, 4, 64, 192, 600, 300, 0) + address[:8] + bytes(8)
    ra += struct.pack('!BBHI', 25, 3, 0, 300) + PEER
    send(peer, 58, ra, dst=ALL)


def expect_dad(peer, target):
    proto, ns = receive(peer, bytes(16), IPv6Address('ff02::1:ff12:3456').packed)
    assert proto == 58 and len(ns) == 24 and ns[0] == 135 and ns[8:] == target
    print('DAD', IPv6Address(target), flush=True)


def receive(peer, src=GUEST, dst=None, *, mac=MAC, guest_addr=GUEST):
    while True:
        frame = ethernet(peer, mac)
        if report(frame, guest_addr) or frame[12:14] != b'\x86\xdd':
            continue
        if frame[20] == 58 and frame[54] in (133, 135, 136):
            assert frame[21] == 255
        assert frame[6:12] == mac and frame[22:38] == src
        if dst:
            assert frame[38:54] == dst
            assert frame[:6] == (b'\x33\x33' + dst[-4:] if dst[0] == 255 else HOST)
            if dst == GROUP:
                assert frame[21] == 3
        n, proto = struct.unpack('!HB', frame[18:21])
        body = frame[54:54+n]
        assert len(body) == n and checksum(src, frame[38:54], proto, body) == 0
        return proto, body


def routed_http(peer, local=GLOBAL, **link):
    def send_tcp(body):
        send(peer, 6, body, REMOTE, local, mac=link.get("mac", MAC))

    http_exchange(lambda: receive(peer, local, REMOTE, **link), send_tcp)


def http_exchange(receive_tcp, send_tcp):
    proto, syn = receive_tcp()
    client, port, initial = struct.unpack('!HHI', syn[:8])
    assert proto == 6 and port == 8080 and syn[13] == 2
    expected = (initial + 1) & 0xffffffff
    seq = 12345

    def respond(flags, data=b''):
        header = struct.pack('!HHIIBBHHH', port, client, seq, expected, 80, flags, 8192, 0, 0)
        send_tcp(header + data)

    respond(0x12)
    seq += 1
    request = bytearray()
    for _ in range(12):
        proto, segment = receive_tcp()
        sport, dport, number, ack = struct.unpack('!HHII', segment[:12])
        assert proto == 6 and (sport, dport) == (client, port)
        assert number == expected and ack == seq, (number, expected, ack, seq, segment[13])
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
        proto, segment = receive_tcp()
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
            expect_dad(peer, GUEST)
            proto, rs = receive(peer, GUEST, IPv6Address('ff02::2').packed)
            assert proto == 58 and rs[0] == 133 and rs[8:] == bytes([1, 1]) + MAC
            advertise(peer, BAD)
            expect_dad(peer, BAD)
            send(peer, 58, struct.pack('!II', 136 << 24, 0x20000000) + BAD + bytes([2, 1]) + HOST,
                 src=BAD, dst=ALL)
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
            expect_report(peer, 4, GROUP)
            advertise(peer, GLOBAL)
            expect_dad(peer, GLOBAL)
            time.sleep(1.7)
            datagram(peer, b'announcement', dst=GROUP)
            proto, body = receive(peer, dst=GROUP)
            assert proto == 17 and body[8:] == b'multicast'
            app.wait(b'left', timeout=15)
            expect_report(peer, 3, GROUP)
            datagram(peer, b'after leave', dst=GROUP)
            datagram(peer, b'continue')
            app.wait(b'source6 joined', timeout=15)
            expect_report(peer, 5, SSM, PEER)
            send(peer, 58, struct.pack('!II', 130 << 24, 1000 << 16) + bytes(20), dst=ALL, alert=True)
            expect_report(peer, 1, SSM, PEER)
            datagram(peer, b'wrong6', IPv6Address('fe80::3').packed, SSM)
            datagram(peer, b'allowed6', PEER, SSM)
            app.wait(b'source6 left', timeout=15)
            expect_report(peer, 6, SSM, PEER)
            datagram(peer, b'late6', PEER, SSM)
            datagram(peer, b'next')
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
            app.wait(b'source4 joined', timeout=15)
            expect_report(peer, 5, GROUP4, SOURCE4)
            query4 = bytes([17, 10]) + bytes(10)
            query4 = query4[:2] + struct.pack('!H', checksum(b'', b'', 0, query4, raw=True)) + query4[4:]
            ipv4(peer, bytes([224, 0, 0, 1]), 2, query4)
            expect_report(peer, 1, GROUP4, SOURCE4)
            # A group-and-source query should never expose unrelated listeners.
            query4 = bytes([17, 2, 0, 0]) + GROUP4 + struct.pack('!I', 2) + SOURCE4 + bytes([10, 0, 2, 7])
            query4 = query4[:2] + struct.pack('!H', checksum(b'', b'', 0, query4, raw=True)) + query4[4:]
            ipv4(peer, GROUP4, 2, query4)
            expect_report(peer, 1, GROUP4, SOURCE4)
            udp4(peer, b'wrong4', bytes([10, 0, 2, 3]))
            udp4(peer, b'allowed4')
            app.wait(b'source4 left', timeout=15)
            expect_report(peer, 6, GROUP4, SOURCE4)
            udp4(peer, b'late4')
            udp4(peer, b'finished', dst=bytes([10, 0, 2, 15]))
            app.wait(b'legacy joined', timeout=15)
            send(peer, 58, struct.pack('!II', 130 << 24, 1000 << 16) + bytes(16), dst=ALL, alert=True)
            expect_report(peer, 131, GROUP)
            query4 = bytes([17, 10]) + bytes(6)
            query4 = query4[:2] + struct.pack('!H', checksum(b'', b'', 0, query4, raw=True)) + query4[4:]
            ipv4(peer, bytes([224, 0, 0, 1]), 2, query4)
            expect_report(peer, 22, bytes([239, 1, 2, 3]))
            udp4(peer, b'close6', dst=bytes([10, 0, 2, 15]))
            expect_report(peer, 132, GROUP)
            udp4(peer, b'close4', dst=bytes([10, 0, 2, 15]))
            expect_report(peer, 23, bytes([239, 1, 2, 3]))
            app.wait(b'v1 joined', timeout=15)
            query4 = bytes([17]) + bytes(7)
            query4 = query4[:2] + struct.pack('!H', checksum(b'', b'', 0, query4, raw=True)) + query4[4:]
            ipv4(peer, bytes([224, 0, 0, 1]), 2, query4)
            peer.settimeout(15)
            expect_report(peer, 18, bytes([239, 1, 2, 4]))
            udp4(peer, b'done', dst=bytes([10, 0, 2, 15]))
            app.finish(0, 'wire passed')
            print('UID 1001 HTTP, ICMPv6, NDP, IGMPv1/v2/v3, MLDv1/v2, SSM, RS, DAD, RA, AAAA, routed UDP and HTTP passed')


if __name__ == '__main__':
    main()
