"""Two isolated Ethernet peers for the SrvrOS IPv6 and Node.js integration test."""
import argparse
from ipaddress import IPv6Address
from pathlib import Path
import select
import socket
import struct
import subprocess
import sys
import tempfile
import time

import node_ipv6 as wire
from node_linux_apps import App, guest

MAC = bytes.fromhex('525400123457')
LINK = IPv6Address('fe80::5054:ff:fe12:3457').packed
ADDRESS = IPv6Address('2001:db8:2:0:5054:ff:fe12:3457').packed
GROUP = IPv6Address('ff3e::8000:1234').packed
SECOND = dict(mac=MAC, guest_addr=LINK)


def start(peer, address, mac, link):
    for target in [link, address]:
        group = IPv6Address('ff02::1:ff00:0').packed[:13] + target[-3:]
        proto, ns = wire.receive(peer, bytes(16), group, mac=mac, guest_addr=link)
        assert proto == 58 and len(ns) == 24 and ns[0] == 135 and ns[8:] == target
        if target == link:
            proto, rs = wire.receive(peer, link, IPv6Address('ff02::2').packed, mac=mac, guest_addr=link)
            assert proto == 58 and rs[0] == 133 and rs[8:] == bytes([1, 1]) + mac
            wire.advertise(peer, address)
    print('RS and DAD', IPv6Address(link), IPv6Address(address), flush=True)


def multicast(peer, mac, src, hops, payload):
    for _ in range(32):
        frame = wire.ethernet(peer, mac)
        if frame[12:14] != b'\x86\xdd' or frame[20] != 17:
            continue
        assert frame[:6] == b'\x33\x33' + GROUP[-4:]
        assert frame[21] == hops and frame[22:38] == src and frame[38:54] == GROUP
        body = frame[54:54 + int.from_bytes(frame[18:20], 'big')]
        assert wire.checksum(src, GROUP, 17, body) == 0 and body[8:] == payload
        print('UDP', payload.decode(), IPv6Address(src), 'hops', hops, flush=True)
        return
    raise AssertionError('missing multicast datagram')


def inject(peer, payload, src, hops, dst=GROUP):
    body = struct.pack('!HHHH', 28081, 28080, len(payload)+8, 0) + payload
    wire.send(peer, 17, body, src, dst, hops=hops)


def check(args, disk):
    a, first = socket.socketpair()
    b, second = socket.socketpair()
    with a, b, first, second, guest(args, disk, virtio_disk=True, link=first, second_link=second) as (serial, _):
        a.settimeout(12)
        b.settimeout(12)
        start(a, wire.GLOBAL, wire.MAC, wire.GUEST)
        start(b, ADDRESS, MAC, LINK)
        time.sleep(1.2)
        app = App(serial, '/fat/bin/interfaces.cjs', program='as-user')
        app.wait(b'secondary ready', timeout=120)
        multicast(b, MAC, ADDRESS, 7, b'secondary')
        # Padded hop-by-hop header and two queried sources, only one subscribed.
        other = IPv6Address('2001:db8:2::98').packed
        query = struct.pack('!II', 130 << 24, 100 << 16) + GROUP + struct.pack('!I', 2)
        alert = bytes.fromhex('3a010000050200000106000000000000')
        wire.send(b, 58, query + other + wire.REMOTE, dst=GROUP, alert=alert)
        wire.expect_report(b, 1, GROUP, wire.REMOTE, **SECOND)
        inject(b, b'expired', other, 1)
        inject(b, b'scoped', other, 7, wire.GROUP)
        inject(b, b'off-link', IPv6Address('2001:db8:3::42').packed, 7)
        inject(a, b'wrong link', wire.REMOTE, 1)
        inject(b, b'routed', wire.REMOTE, 5)
        if args.multicast_router:
            multicast(a, wire.MAC, wire.REMOTE, 4, b'routed')
        proto, ns = wire.receive(b, LINK, IPv6Address('ff02::1:ff00:99').packed, **SECOND)
        assert proto == 58 and ns[0] == 135 and ns[8:24] == wire.REMOTE
        wire.send(b, 58, struct.pack('!II', 136 << 24, 0x60000000) + wire.REMOTE +
                  bytes([2, 1]) + wire.HOST, src=wire.REMOTE, dst=ADDRESS, mac=MAC)
        wire.routed_http(b, ADDRESS, **SECOND)
        app.finish(0, 'interfaces passed')
        while select.select([a], [], [], 0.2)[0]:
            frame = wire.ethernet(a)
            assert frame[12:14] != b'\x86\xdd' or frame[20] not in (0, 17)
        print('UID 1001 scoped SSM, MLDv2, multicast isolation, NDP, HTTP passed. Forwarding',
              'enabled' if args.multicast_router else 'disabled')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--qemu', default='qemu-system-x86_64')
    parser.add_argument('--iso', required=True)
    parser.add_argument('--node', default='build/node-linux/node.stripped')
    parser.add_argument('--kvm', action='store_true')
    parser.add_argument('--multicast-router', action='store_true')
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(dir='build/node-linux') as tmp:
        disk = Path(tmp) / 'node.exfat'
        subprocess.run([sys.executable, 'tools/mk_exfat_image.py', disk, 'node=' + args.node,
                        'as-user=build/node-linux/as-user',
                        'interfaces.cjs=tools/fixtures/node-audit/interfaces.cjs'], check=True)
        check(args, disk)


if __name__ == '__main__':
    main()
