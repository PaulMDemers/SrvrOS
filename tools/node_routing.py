"""Independent DHCP, PIM and election peers for a dual-interface SrvrOS guest."""
import argparse
from ipaddress import ip_address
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
from node_mroute import answer, checked, check4


def addr(text):
    return ip_address(text).packed


def u16(value):
    return struct.pack('!H', value)


def u32(value):
    return struct.pack('!I', value)


def dhcp_options(body):
    assert body[236:240] == bytes.fromhex('63825363')
    options = {}
    i = 240
    while body[i] != 255:
        key, n = body[i:i+2]
        options[key] = body[i+2:i+2+n]
        i += 2+n
    return options


class Link:
    def __init__(self, peer, second):
        self.peer = peer
        self.mac = dual.MAC if second else wire.MAC
        self.local = dual.LINK if second else wire.GUEST
        self.global_addr = dual.ADDRESS if second else wire.GLOBAL
        self.ip = addr('10.42.7.15' if second else '10.0.2.15')
        self.gateway = self.ip[:3] + bytes([2])
        self.dns = self.ip[:3] + bytes([53])
        self.mask = addr('255.255.254.0' if second else '255.255.255.0')
        self.queue = []

    def take(self, match, timeout=10):
        deadline = time.monotonic()+timeout
        while True:
            for i, frame in enumerate(self.queue):
                if match(frame):
                    return self.queue.pop(i)
            self.peer.settimeout(max(.01, deadline-time.monotonic()))
            try:
                frame = wire.ethernet(self.peer, self.mac)
            except TimeoutError:
                if timeout >= 1:
                    print('waiting on', self.ip.hex(), [f[12:48].hex() for f in self.queue[-6:]])
                raise
            assert len(self.queue) < 128
            self.queue.append(frame)

    def packet(self, v6, proto, match=lambda body: True, timeout=10):
        def wanted(f):
            if f[12:14] != (b'\x86\xdd' if v6 else b'\x08\x00'):
                return False
            if f[20 if v6 else 23] != proto:
                return False
            return match(f[54 if v6 else 14+4*(f[14]&15):])

        f = self.take(wanted, timeout)
        if v6:
            ip = f[14:54]
            body = f[54:54+int.from_bytes(ip[4:6], 'big')]
            if proto:
                assert wire.checksum(ip[8:24], ip[24:], proto, body[:8] if proto == 103 and body[0] == 0x21 else body) == 0
        else:
            size = 4*(f[14]&15)
            ip = f[14:14+size]
            assert check4(ip) == 0
            body = f[14+size:14+int.from_bytes(ip[2:4], 'big')]
            if proto in (2, 103):
                assert check4(body[:8] if proto == 103 and body[0] == 0x21 else body) == 0
        return ip, body

    def dhcp(self, state):
        def wanted(udp):
            if udp[:4] != u16(68)+u16(67):
                return False
            msg = udp[8:]
            if state == 'discover':
                return dhcp_options(msg)[53] == b'\1'
            if state == 'request':
                return 50 in dhcp_options(msg)
            return msg[12:16] == self.ip

        ip, udp = self.packet(False, 17, wanted)
        msg = udp[8:]
        options = dhcp_options(msg)
        assert msg[28:34] == self.mac and options[61] == b'\1'+self.mac
        if state == 'request':
            assert options[50] == self.ip and options[54] == self.gateway and msg[4:8] == self.xid
        if state == 'discover':
            self.xid = msg[4:8]
        if state in ('renew', 'rebind'):
            assert ip[12:16] == self.ip and options[53] == b'\3'
            if ip[16:20] != self.gateway:
                assert state == 'rebind' and ip[16:20] == bytes([255]*4)
            elif state == 'rebind':
                return self.dhcp('rebind')
        reply = bytearray(240)
        reply[:3] = bytes([2, 1, 6])
        reply[4:8] = msg[4:8]
        reply[16:20] = self.ip
        reply[28:34] = self.mac
        reply[236:] = bytes.fromhex('63825363')
        reply += bytes([53, 1, 2 if state == 'discover' else 5])
        lease = (30, 3, 6) if state == 'request' else (3600, 1800, 3150)
        for k, v in [(54, self.gateway), (1, self.mask), (3, self.gateway), (6, self.dns),
                     (51, u32(lease[0])), (58, u32(lease[1])), (59, u32(lease[2]))]:
            reply += bytes([k, 4])+v
        reply += b'\xff'
        dst = self.ip if state == 'renew' else bytes([255]*4)
        udp = struct.pack('!HHHH', 67, 68, len(reply)+8, 0) + reply
        if dst == self.ip:
            wire.ipv4(self.peer, dst, 17, udp, self.gateway, mac=self.mac, ttl=64)
        else:
            header = bytearray(struct.pack('!BBHHHBBH', 0x45, 0, 20+len(udp), 1, 0, 64, 17, 0)+self.gateway+dst)
            header[10:12] = u16(check4(header))
            frame = bytes([255]*6)+wire.HOST+b'\x08\x00'+header+udp
            self.peer.sendall(u32(len(frame))+frame)
        print('DHCP', state, ip_address(self.ip), flush=True)

    def arp(self, address):
        f = self.take(lambda f: f[12:14] == b'\x08\x06' and f[38:42] == address)
        assert f[20:22] == b'\0\1' and f[28:32] == self.ip
        reply = self.mac+wire.HOST+bytes.fromhex('08060001080006040002')
        reply += wire.HOST+address+self.mac+self.ip
        self.peer.sendall(u32(len(reply))+reply)

    def query(self, v6, timeout=10):
        ip, body = self.packet(v6, 0 if v6 else 2, timeout=timeout)
        if v6:
            assert ip[7] == 1 and body[:8] == wire.ALERT and body[8] == 130
            assert wire.checksum(self.local, wire.ALL, 58, body[8:]) == 0
        else:
            assert ip[8] == 1 and ip[12:16] == self.ip and body[0] == 17

    def send_query(self, v6):
        # QRV 1, QQI 2 seconds, maximum response 200 ms.
        if v6:
            msg = u32(130 << 24) + u32(200 << 16) + bytes(16) + bytes([1, 2, 0, 0])
            wire.send(self.peer, 58, msg, dst=wire.ALL, alert=True)
        else:
            msg = bytes([17, 2])+bytes(6)+bytes([1, 2, 0, 0])
            wire.ipv4(self.peer, addr('224.0.0.1'), 2, checked(msg), self.gateway)

    def pim(self, v6, msg):
        dst = addr('ff02::d' if v6 else '224.0.0.13')
        if v6:
            wire.send(self.peer, 103, msg, dst=dst, hops=1)
        else:
            wire.ipv4(self.peer, dst, 103, checked(msg), self.gateway)

    def expect_pim(self, v6, kind):
        ip, msg = self.packet(v6, 103, lambda body: body[0] == kind)
        assert ip[7 if v6 else 8] == 1
        assert (ip[8:24] if v6 else ip[12:16]) == (self.local if v6 else self.ip)
        return msg

    def data(self, v6, dst, src, data):
        udp = u16(28081)+u16(28082)+u16(len(data)+8)+bytes(2)+data
        if v6:
            wire.send(self.peer, 17, udp, src, dst, hops=8)
        else:
            wire.ipv4(self.peer, dst, 17, udp, src, ttl=8)

    def forwarded(self, v6, dst, src, data):
        ip, udp = self.packet(v6, 17, lambda b: b[:2] == u16(28081))
        assert (ip[8:40] if v6 else ip[12:20]) == src+dst and ip[7 if v6 else 8] == 7
        assert udp[8:] == data, udp

    def app_udp(self, dest, text):
        v6 = len(dest) == 16
        if not v6:
            self.arp(self.gateway)
        ip, udp = self.packet(v6, 17, lambda data: data[2:4] == u16(28080))
        assert (ip[8:40] if v6 else ip[12:20]) == (self.global_addr if v6 else self.ip)+dest
        assert udp[8:] == text
        data = u16(28080)+udp[:2]+u16(len(text)+11)+bytes(2)+text+b' ok'
        if v6:
            wire.send(self.peer, 17, data, dest, self.global_addr, mac=self.mac)
        else:
            wire.ipv4(self.peer, self.ip, 17, data, dest, mac=self.mac)


def change(upstream, group, source, join):
    af = bytes([2 if len(group)==16 else 1, 0])
    bits = len(source)*8
    return bytes([0x23, 0, 0, 0])+af+upstream+bytes([0, 1])+u16(210)+af+bytes([0, bits])+group+\
        u16(int(join))+u16(int(not join))+af+bytes([4, bits])+source


def pim_test(a, b, v6):
    group = dual.GROUP if v6 else wire.GROUP4
    source = addr('2001:db8:7::44' if v6 else '198.51.100.44')
    for link in (a, b):
        hello = link.expect_pim(v6, 0x20)
        assert hello[4:10] == bytes.fromhex('000100020069')
        link.pim(v6, hello[:2]+bytes(2)+hello[4:])
    time.sleep(.15)
    for join in [True, False, True]:
        a.pim(v6, change(a.local if v6 else a.ip, group, source, join))
        msg = b.expect_pim(v6, 0x23)
        expected = change(wire.PEER if v6 else b.gateway, group, source, join)
        assert msg[4:] == expected[4:], msg
        data = b'joined' if join else b'pruned'
        b.data(v6, group, source, data)
        if join:
            a.forwarded(v6, group, source, data)
        else:
            time.sleep(.15)
    print('PIM', 'IPv6' if v6 else 'IPv4', 'Hello, upstream Join/Prune and data passed', flush=True)


def check(args, disk):
    peer0, first = socket.socketpair()
    peer1, second = socket.socketpair()
    with peer0, peer1, first, second, guest(args, disk, virtio_disk=True, link=first, second_link=second) as (serial, _):
        a, b = Link(peer0, False), Link(peer1, True)
        for state in ('discover', 'request'):
            for link in (a, b):
                link.dhcp(state)
        assert a.xid != b.xid
        for link in (a, b):
            link.query(False)
            link.query(True)
            ra = struct.pack('!IBB HII', 134 << 24, 64, 0, 300, 0, 0)
            ra += struct.pack('!BBBBIII', 3, 4, 64, 192, 600, 300, 0) + link.global_addr[:8] + bytes(8)
            wire.send(link.peer, 58, ra, dst=wire.ALL)
        start = time.monotonic()
        a.send_query(False)
        b.send_query(True)
        a.query(False, 6)
        elapsed = time.monotonic()-start
        assert elapsed >= 1.8, elapsed
        b.query(True, 6)
        print('IGMP and MLD lower querier timeout and takeover passed', flush=True)
        b.dhcp('renew')
        a.dhcp('rebind')
        pim_test(a, b, False)
        pim_test(a, b, True)
        app = App(serial, '/fat/bin/routing.cjs', program='as-user')
        app.wait(b'leases ready', timeout=120)
        b.arp(b.dns)
        ip, udp = b.packet(False, 17, lambda body: body[2:4] == u16(53))
        assert ip[12:20] == b.ip+b.dns
        result = answer(udp[8:], b'routed', addr('198.51.100.44'))
        wire.ipv4(b.peer, b.ip, 17, u16(53)+udp[:2]+u16(len(result)+8)+bytes(2)+result, b.dns, mac=b.mac)
        b.app_udp(addr('198.51.100.44'), b'longest')
        a.app_udp(addr('198.51.101.44'), b'metric')
        b.app_udp(addr('2001:db8:7::44'), b'IPv6 route')
        app.finish(0, 'routing passed')
        print('UID 1001 DHCP DNS, route metrics, longest prefix and IPv6 routing passed')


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
                        'as-user=build/node-linux/as-user', 'routing.cjs=tools/fixtures/node-audit/routing.cjs'], check=True)
        check(args, disk)


if __name__ == '__main__':
    main()
