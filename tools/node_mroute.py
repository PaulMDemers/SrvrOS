"""Test listener-driven forwarding and scoped name resolution on isolated QEMU LANs."""
import argparse
from ipaddress import IPv4Address, IPv6Address
from pathlib import Path
import socket
import struct
import subprocess
import sys
import tempfile
import time

import node_ipv6 as wire
import node_interfaces as dual
from node_linux_apps import App, guest

LOCAL = IPv4Address('10.42.7.15').packed
DNS = IPv4Address('10.42.7.53').packed
OTHER = IPv4Address('10.42.7.99').packed
LISTENERS = IPv4Address('224.0.0.22').packed
LISTENERS6 = IPv6Address('ff02::16').packed


def check4(data):
    return wire.checksum(b'', b'', 0, data, raw=True)


def checked(data):
    return data[:2] + struct.pack('!H', check4(data)) + data[4:]


def read4(peer, mac, proto, pending=None):
    for _ in range(32):
        frame = wire.ethernet(peer, mac)
        if frame[12:14] != b'\x08\x00':
            assert frame[12:14] != b'\x86\xdd' or frame[20] != 17
            continue
        if frame[23] == 2:
            assert pending is not None and wire.report(frame) == (4, wire.GROUP4, b'')
            pending['join'] = True
            continue
        assert frame[23] == proto or (pending is not None and frame[23] == 17)
        ip = frame[14:]
        size = (ip[0] & 15) * 4
        assert check4(ip[:size]) == 0
        packet = ip, ip[size:int.from_bytes(ip[2:4], 'big')]
        if frame[23] == proto:
            return packet
        # Node can send UDP before the final TCP FIN.
        pending['udp'] = packet
    raise AssertionError('missing IPv4 packet')


def startup(peer, mac, link):
    saw4 = saw6 = False
    for _ in range(16):
        frame = wire.ethernet(peer, mac)
        if frame[12:14] == b'\x08\x00' and frame[23] == 2:
            assert frame[22] == 1 and frame[34:38] == bytes.fromhex('94040000')
            assert frame[38] == 17 and check4(frame[38:50]) == 0
            saw4 = True
        if frame[12:14] == b'\x86\xdd' and frame[20] == 0:
            assert frame[21] == 1 and frame[54:62] == wire.ALERT and frame[62] == 130
            assert wire.checksum(link, wire.ALL, 58, frame[62:90]) == 0
            saw6 = True
        if saw4 and saw6:
            print('IGMPv3 and MLDv2 queries', IPv6Address(link), flush=True)
            return
    raise AssertionError('missing startup queries')


def state4(peer, kind, source, reporter=wire.SOURCE4):
    msg = struct.pack('!II', 0x22 << 24, 1) + struct.pack('!BBH', kind, 0, 1) + wire.GROUP4 + source
    wire.ipv4(peer, LISTENERS, 2, checked(msg), reporter)


def state6(peer, kind):
    msg = struct.pack('!II', 143 << 24, 1) + struct.pack('!BBH', kind, 0, 1) + dual.GROUP + wire.REMOTE
    wire.send(peer, 58, msg, dst=LISTENERS6, alert=True)


def inject4(peer, name, source):
    udp = struct.pack('!HHHH', 28081, 28082, 8+len(name), 0) + name
    wire.ipv4(peer, wire.GROUP4, 17, udp, source, ttl=8)


def forwarded(peer, source, name):
    ip, udp = read4(peer, wire.MAC, 17)
    assert ip[8] == 7 and ip[12:20] == source + wire.GROUP4 and udp[8:] == name, (ip, udp)
    print('IPv4 forward', name.decode(), IPv4Address(source), flush=True)


def routes(a, b):
    # Use a subsequent positive packet as a barrier for every negative case.
    inject4(b, b'no listener', DNS)
    dual.inject(b, b'no listener', wire.REMOTE, 5)
    time.sleep(.1)
    state4(a, 1, DNS)
    state6(a, 1)
    time.sleep(.1)
    inject4(b, b'wrong source', OTHER)
    inject4(b, b'joined', DNS)
    forwarded(a, DNS, b'joined')
    dual.inject(b, b'joined6', wire.REMOTE, 5)
    dual.multicast(a, wire.MAC, wire.REMOTE, 4, b'joined6')
    state4(a, 5, OTHER, bytes([10, 0, 2, 42]))
    state4(a, 6, DNS)
    state6(a, 6)
    time.sleep(.1)
    inject4(b, b'blocked', DNS)
    dual.inject(b, b'blocked6', wire.REMOTE, 5)
    inject4(b, b'other listener', OTHER)
    forwarded(a, OTHER, b'other listener')
    time.sleep(.1)
    state6(a, 5)
    time.sleep(.1)
    dual.inject(b, b'rejoined6', wire.REMOTE, 5)
    dual.multicast(a, wire.MAC, wire.REMOTE, 4, b'rejoined6')


def reverse_route(a, b):
    # A legacy v2 receiver on eth1 requests traffic from eth0, then leaves.
    wire.ipv4(b, wire.GROUP4, 2, checked(bytes([22, 0, 0, 0]) + wire.GROUP4), DNS)
    time.sleep(.1)
    inject4(a, b'reverse', wire.SOURCE4)
    ip, udp = read4(b, dual.MAC, 17)
    assert ip[8] == 7 and ip[12:20] == wire.SOURCE4 + wire.GROUP4 and udp[8:] == b'reverse'
    wire.ipv4(b, bytes([224, 0, 0, 2]), 2, checked(bytes([23, 0, 0, 0]) + wire.GROUP4), DNS)
    time.sleep(.1)
    inject4(a, b'after leave', wire.SOURCE4)
    time.sleep(.1)
    state4(b, 1, wire.SOURCE4, DNS)
    time.sleep(.1)
    inject4(a, b'after rejoin', wire.SOURCE4)
    ip, udp = read4(b, dual.MAC, 17)
    assert udp[8:] == b'after rejoin'
    state4(b, 6, wire.SOURCE4, DNS)
    print('Reverse IGMPv2 join, leave and IGMPv3 rejoin passed', flush=True)


def answer(query, name, result):
    assert query[12:] == bytes([len(name)]) + name + b'\x07example\0\0\1\0\1', query
    reply = query[:2] + struct.pack('!HHHHH', 0x8180, 1, 1, 0, 0) + query[12:]
    return reply + struct.pack('!HHHIH', 0xc00c, 1, 1, 60, 4) + result


def dns6(peer, link, mac, name, result):
    opts = dict(mac=mac, guest_addr=link)
    proto, ns = wire.receive(peer, link, **opts)
    assert proto == 58 and ns[0] == 135 and ns[8:24] == wire.PEER
    wire.send(peer, 58, struct.pack('!II', 136 << 24, 0x60000000) + wire.PEER +
              bytes([2, 1]) + wire.HOST, dst=link, mac=mac)
    proto, udp = wire.receive(peer, link, wire.PEER, **opts)
    assert proto == 17 and udp[2:4] == b'\0\x35'
    data = answer(udp[8:], name, result)
    wire.send(peer, 17, struct.pack('!HHHH', 53, int.from_bytes(udp[:2], 'big'), len(data)+8, 0) +
              data, dst=link, mac=mac)


def dns4(peer):
    for _ in range(20):
        frame = wire.ethernet(peer, dual.MAC)
        if frame[12:14] == b'\x08\x06':
            break
    assert frame[20:22] == b'\0\1' and frame[28:32] == LOCAL and frame[38:42] == DNS
    packet = dual.MAC + wire.HOST + bytes.fromhex('08060001080006040002')
    packet += wire.HOST + DNS + dual.MAC + LOCAL
    peer.sendall(struct.pack('!I', len(packet)) + packet)
    ip, udp = read4(peer, dual.MAC, 17)
    assert ip[12:20] == LOCAL+DNS and udp[2:4] == b'\0\x35'
    data = answer(udp[8:], b'second', DNS)
    wire.ipv4(peer, LOCAL, 17, struct.pack('!HHHH', 53, int.from_bytes(udp[:2], 'big'), len(data)+8, 0) +
              data, DNS, mac=dual.MAC)


def http4(peer, pending):
    def pseudo(src, dst, body):
        return check4(src + dst + struct.pack('!HH', 6, len(body)) + body)

    def receive():
        ip, tcp = read4(peer, dual.MAC, 6, pending)
        assert ip[12:20] == LOCAL+DNS and pseudo(LOCAL, DNS, tcp) == 0
        return 6, tcp

    def send(tcp):
        data = tcp[:16] + struct.pack('!H', pseudo(DNS, LOCAL, tcp)) + tcp[18:]
        wire.ipv4(peer, LOCAL, 6, data, DNS, mac=dual.MAC)

    wire.http_exchange(receive, send)
    print('IPv4 TCP HTTP passed', flush=True)


def check(args, disk):
    a, first = socket.socketpair()
    b, second = socket.socketpair()
    with a, b, first, second, guest(args, disk, virtio_disk=True, link=first, second_link=second) as (serial, _):
        a.settimeout(12)
        b.settimeout(12)
        startup(a, wire.MAC, wire.GUEST)
        startup(b, dual.MAC, dual.LINK)
        wire.advertise(a, wire.GLOBAL)
        # Advertise an on-link prefix without an IPv6 DNS server on eth1.
        ra = struct.pack('!IBB HII', 134 << 24, 64, 0, 300, 0, 0)
        ra += struct.pack('!BBBBIII', 3, 4, 64, 192, 600, 300, 0) + dual.ADDRESS[:8] + bytes(8)
        wire.send(b, 58, ra, dst=wire.ALL)
        time.sleep(1.5)
        routes(a, b)
        # Drain eth1 DAD before the unicast exchange.
        proto, ns = wire.receive(b, bytes(16), **dual.SECOND)
        assert proto == 58 and ns[8:24] == dual.ADDRESS
        reverse_route(a, b)
        app = App(serial, '/fat/bin/mroute.cjs', program='as-user')
        app.wait(b'IPv4 ready', timeout=120)
        dns6(a, wire.GUEST, wire.MAC, b'first', bytes([10, 0, 2, 42]))
        app.wait(b'eth0 first', timeout=15)
        dns4(b)
        pending = {}
        http4(b, pending)
        app.wait(b'joined eth1', timeout=15)
        ip, udp = pending.get('udp') or read4(b, dual.MAC, 17, pending)
        if not pending.get('join'):
            wire.expect_report(b, 4, wire.GROUP4, mac=dual.MAC)
        assert ip[8] == 6 and ip[12:20] == LOCAL + wire.GROUP4 and udp[8:] == b'out'
        wire.advertise(b, dual.ADDRESS)
        inject4(a, b'wrong link', wire.SOURCE4)
        inject4(b, b'in', DNS)
        ip, udp = read4(b, dual.MAC, 17, pending)
        assert ip[12:20] == LOCAL + bytes([255]*4) and udp[8:] == b'broadcast'
        print('Non-root IPv4 broadcast on eth1 passed', flush=True)
        dns6(b, dual.LINK, dual.MAC, b'scoped', OTHER)
        app.finish(0, 'dynamic passed')
        print('UID 1001 IPv4, scoped DNS, UDP membership and dynamic IPv4/IPv6 routing passed')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--qemu', default='qemu-system-x86_64')
    parser.add_argument('--iso', required=True)
    parser.add_argument('--node', default='build/node-linux/node.stripped')
    parser.add_argument('--kvm', action='store_true')
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(dir='build/node-linux') as tmp:
        disk = Path(tmp) / 'node.exfat'
        subprocess.run([sys.executable, 'tools/mk_exfat_image.py', disk, 'node=' + args.node,
                        'as-user=build/node-linux/as-user', 'mroute.cjs=tools/fixtures/node-audit/mroute.cjs'], check=True)
        check(args, disk)


if __name__ == '__main__':
    main()
