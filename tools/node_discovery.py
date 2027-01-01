"""Dual-link DHCPv6-PD and PIM Bootstrap Router peers for SrvrOS."""
import argparse
from pathlib import Path
import socket
import struct
import subprocess
import sys
import tempfile
import time

import node_ipv6 as wire
from node_linux_apps import App, guest
from node_routing import Link, addr, u16, u32, change, checked
from node_sparse import competitor, leases, routes, sparse, options, option, quiet


class DiscoveryLink(Link):
    """Record only PIM frames consumed by the isolated QEMU peer."""
    def __init__(self, peer, second):
        super().__init__(peer, second)
        self.packets = []

    def take(self, match, timeout=10):
        frame = super().take(match, timeout)
        if ((frame[12:14] == bytes.fromhex('0800') and frame[23] == 103) or
                (frame[12:14] == bytes.fromhex('86dd') and frame[20] == 103)):
            self.packets.append(frame)
        return frame


def decode(a, b):
    pcap = bytearray(struct.pack('<IHHIIII', 0xa1b2c3d4, 2, 4, 0, 0, 65535, 1))
    frames = a.packets + b.packets
    for frame in frames:
        pcap.extend(struct.pack('<IIII', 0, 0, len(frame), len(frame)))
        pcap.extend(frame)
    result = subprocess.run(['tcpdump', '-nn', '-t', '-vv', '-r', '-'], input=pcap,
                            stdout=subprocess.PIPE, check=True).stdout.decode()
    assert frames and '[|pim' not in result.lower() and 'invalid' not in result.lower(), result
    print(f'tcpdump decoded {len(frames)} PIM frames')
    print("\n".join(line.rstrip() for line in result.splitlines()))


def bootstrap(a, b, v6):
    for link in (a, b):
        hello = link.expect_pim(v6, 0x20)
        link.pim(v6, hello[:2]+bytes(2)+hello[4:])
    time.sleep(.15)
    af = bytes([2 if v6 else 1, 0])
    bsr = addr('2001:db8:7::2' if v6 else '198.51.100.2')
    rp = addr('2001:db8:7::44' if v6 else '198.51.100.44')
    group = addr('ff00::' if v6 else '224.0.0.0')
    prefix = af+bytes([0, 8 if v6 else 4])+group
    head = bytes([0x24, 0, 0, 0, 0, 1, 126 if v6 else 30, 100])+af+bsr
    # Deliver the two candidates in separate fragments. Prefer the lower priority value.
    for candidate, priority in [(bsr, 50), (rp, 10)]:
        fragment = head+prefix+bytes([2, 1, 0, 0])+af+candidate+u16(180)+bytes([priority, 0])
        b.pim(v6, fragment)
        assert a.expect_pim(v6, 0x24)[4:] == fragment[4:]
    ip, adv = b.packet(v6, 103, lambda d: d[0] == 0x28)
    assert ip.endswith(bsr) and adv[4:8] == bytes([1, 192, 0, 150])
    assert adv[8:] == af+(b.global_addr if v6 else b.ip)+prefix
    print('Bootstrap fragments, relay and candidate RP advertisement passed', 'IPv6' if v6 else 'IPv4')
    sparse(a, b, v6, False)
    group = addr('ff3e::7788' if v6 else '232.10.11.12')
    source = addr('2001:db8:7::88' if v6 else '198.51.100.88')
    own, peer = (a.local, wire.PEER) if v6 else (a.ip, b.gateway)
    competitor(a, v6, 30)
    a.pim(v6, change(own, group, source, True))
    assert b.expect_pim(v6, 0x23)[4:] == change(peer, group, source, True)[4:]
    a.pim(v6, change(own, group, source, False))
    quiet(b, v6, 103, 0x23)
    # A LAN Join overrides the delayed prune. Verify a non-UDP multicast
    # packet using the experimental IP protocol number 253.
    a.pim(v6, change(own, group, source, True))
    body = b'multicast protocol test'
    if v6:
        packet = u32(0x60000000)+u16(len(body))+bytes([253, 8])+source+group+body
        frame = bytes.fromhex('3333')+group[-4:]+wire.HOST+b'\x86\xdd'+packet
        b.peer.sendall(u32(len(frame))+frame)
    else:
        wire.ipv4(b.peer, group, 253, body, source, ttl=8)
    f = a.take(lambda f: f[12:14] == (b'\x86\xdd' if v6 else b'\x08\x00') and f[20 if v6 else 23] == 253)
    assert f[21 if v6 else 22] == 7 and f[54 if v6 else 34:].startswith(body)
    quiet(b, v6, 103, 0x23)
    a.pim(v6, change(own, group, source, False))
    start = time.monotonic()
    assert b.expect_pim(v6, 0x23)[4:] == change(peer, group, source, False)[4:]
    assert time.monotonic()-start > 2
    assert a.expect_pim(v6, 0x23)[4:] == change(own, group, source, False)[4:]
    print('LAN prune delay, override, PruneEcho and non-UDP forwarding passed', 'IPv6' if v6 else 'IPv4')


def aliases(a, b):
    # The configured IPv4 next hop is a secondary address on another
    # router. Withdrawal and reannouncement should switch RPF in place.
    b.pim(False, u32(0x20000000)+option(1, u16(0)))
    primary = addr('10.42.7.60')
    group, source = addr('232.10.11.13'), addr('198.51.100.89')

    def hello(extra):
        body = u32(0x20000000)+option(20, u32(12))+option(1, u16(105))
        body += option(2, u16(500)+u16(2500))+option(65000, b'abc')+extra
        wire.ipv4(b.peer, addr('224.0.0.13'), 103, checked(body), primary)
        time.sleep(.1)

    addresses = option(24, u16(256)+addr('10.42.7.61')+u16(256)+b.gateway)
    hello(addresses)
    a.pim(False, change(a.ip, group, source, True))
    assert b.expect_pim(False, 0x23)[4:] == change(primary, group, source, True)[4:]
    hello(option(24, u16(512)+bytes(16)))  # wrong family, preserve valid state
    quiet(b, False, 103, 0x23)
    hello(b'')
    assert b.expect_pim(False, 0x23)[4:] == change(primary, group, source, False)[4:]
    hello(addresses)
    assert b.expect_pim(False, 0x23)[4:] == change(primary, group, source, True)[4:]
    print('IPv4 Hello address ownership, malformed update, withdrawal and RPF recovery passed')


def delegate_reply(a, kind, network, previous=None, *, valid=600, short=False):
    ip, udp = a.packet(True, 17, lambda d: d[:4] == u16(546)+u16(547) and d[8] == kind, 15)
    assert ip[8:] == a.local+addr('ff02::1:2')
    req = options(udp[12:])
    server = u32(0x30001)+wire.HOST
    assert req[1] == u32(0x30001)+wire.MAC and req[25][:4] == u32(1)
    if kind in (3, 5):
        assert req[2] == server
    else:
        assert 2 not in req
    if kind != 1:
        assert options(req[25][12:])[26] == bytes(8)+bytes([56])+(previous or network)
    if network is None:
        return
    if kind == 1:
        wire.advertise(a.peer, a.global_addr)
        if network == addr('2001:db8:3100::'):
            a.packet(True, 58, lambda d: d[0] == 135 and d[8:24] == a.global_addr)
        time.sleep(.12)
    times = (3, 6) if short else (180, 300)
    ia = u32(1)+u32(times[0])+u32(times[1])
    for prefix in ([network[:-1]+b'\x01', network] if kind == 1 else [network]):
        value = ia+option(26, u32(min(valid, 450))+u32(valid)+bytes([56])+prefix)
        msg = bytes([2 if kind == 1 else 7])+udp[9:12]+option(1, req[1])+option(2, server)+option(25, value)
        wire.send(a.peer, 17, u16(547)+u16(546)+u16(len(msg)+8)+bytes(2)+msg,
                  dst=a.local, mac=a.mac, hops=1)
        time.sleep(.08)


def advertisement(link, network, withdraw=False):
    ip, ra = link.packet(True, 58, lambda d: d[0] == 134 and d[40:56] == network and
                         (d[28:32] == bytes(4)) == withdraw)
    assert ip[7] == 255 and ip[8:] == link.local+wire.ALL
    ids = [0, 7] if network == addr('2001:db8:3100::') else [0, 7, 255]
    assert len(ra) == 24+32*len(ids)
    for i, subnet in enumerate(ids):
        off = 24+32*i
        assert ra[off:off+16] == bytes([3, 4, 64, 192])+ra[28:40]
        assert ra[off+16:off+32] == network[:7]+bytes([subnet])+bytes(8)
    assert int.from_bytes(ra[28:32], 'big') >= int.from_bytes(ra[32:36], 'big')
    if not withdraw:
        assert int.from_bytes(ra[6:8], 'big') > 0


def delegated(a, b):
    first, second = addr('2001:db8:3100::'), addr('2001:db8:3200::')
    delegate_reply(a, 1, first)
    delegate_reply(a, 3, first, short=True)
    b.packet(True, 58, lambda d: d[0] == 135 and d[8:24] == first[:-1]+b'\x01')
    duplicate = addr('2001:db8:3100:ff::1')
    b.packet(True, 58, lambda d: d[0] == 135 and d[8:24] == duplicate)
    wire.send(b.peer, 58, u32(136 << 24)+u32(0x20000000)+duplicate, duplicate, wire.ALL)
    advertisement(b, first)
    delegate_reply(a, 5, second, first, short=True)
    advertisement(b, first, True)
    advertisement(b, second)
    delegate_reply(a, 5, None, second)
    delegate_reply(a, 6, second, valid=0)
    advertisement(b, second, True)
    delegate_reply(a, 1, second)
    delegate_reply(a, 3, second)
    advertisement(b, second)
    print('IA_PD validation, /56 delegation, downstream /64, DAD, Renew, renumber, Rebind and withdrawal passed')
    remote = addr('2001:db8:9::99')
    for subnet in ('0', '7', 'ff'):
        host = addr(f'2001:db8:3200:{subnet}::33')
        router = addr(f'2001:db8:3200:{subnet}::1')
        wire.send(b.peer, 58, u32(128 << 24)+b'PING', host, router, mac=b.mac)
        ip, _ = b.packet(True, 58, lambda d: d[0] == 129 and d[4:] == b'PING')
        assert ip[8:40] == router+host
        flow(a, b, host, remote)
    expected = b''.join(u16(512)+addr(f'2001:db8:3200:{n}::1') for n in ('0', '7', 'ff'))
    b.packet(True, 103, lambda d: d[0] == 0x20 and options(d[4:]).get(24) == expected)
    print('PIM IPv6 Address List with all three router addresses passed')
    print('Independent DAD, prefix bounds, three /64s and bidirectional forwarding passed')
    cold = addr('2001:db8:3200:7::44')
    udp = u16(28081)+u16(28082)+u16(10)+bytes(2)+b'PD'
    wire.send(a.peer, 17, udp, remote, cold, mac=a.mac, hops=8)
    ip, _ = b.packet(True, 58, lambda d: d[0] == 135 and d[8:24] == cold)
    assert ip[8:24] == addr('2001:db8:3200:7::1')
    na = u32(136 << 24)+u32(0x60000000)+cold+bytes([2, 1])+wire.HOST
    wire.send(b.peer, 58, na, cold, ip[8:24], mac=b.mac)
    b.forwarded(True, cold, remote, b'PD')
    print('Delegated LAN inbound neighbor discovery passed')
    for v6 in (False, True):
        af = bytes([2 if v6 else 1, 0])
        own = a.global_addr if v6 else a.ip
        _, msg = a.packet(v6, 103, lambda d: d[0] == 0x24 and d.endswith(u16(150)+bytes([192, 0])))
        assert msg[8:10+len(own)] == af+own
        assert msg.endswith(af+own+u16(150)+bytes([192, 0]))
        print('Elected BSR and local candidate RP passed', 'IPv6' if v6 else 'IPv4')


def flow(a, b, host, remote):
    for link, out, src, dst in [(b, a, host, remote), (a, b, remote, host)]:
        udp = u16(28081)+u16(28082)+u16(10)+bytes(2)+b'PD'
        wire.send(link.peer, 17, udp, src, dst, mac=link.mac, hops=8)
        out.forwarded(True, dst, src, b'PD')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--qemu', default='qemu-system-x86_64')
    parser.add_argument('--iso', required=True)
    parser.add_argument('--node', default='build/node-linux/node.stripped')
    parser.add_argument('--decode', action='store_true', help='also decode guest PIM frames with tcpdump')
    parser.add_argument('--kvm', action='store_true')
    modes = parser.add_mutually_exclusive_group(required=True)
    modes.add_argument('--delegate', action='store_true')
    modes.add_argument('--bootstrap', action='store_true')
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(dir='build/node-linux') as tmp:
        disk = Path(tmp)/'node.exfat'
        subprocess.run([sys.executable, 'tools/mk_exfat_image.py', disk, 'node='+args.node,
                        'route=build/userspace/route.elf', 'as-user=build/node-linux/as-user',
                        'cluster.cjs=tools/fixtures/node-audit/cluster.cjs',
                        'routing.cjs=tools/fixtures/node-audit/routing.cjs'], check=True)
        peer0, first = socket.socketpair()
        peer1, second = socket.socketpair()
        with peer0, peer1, first, second, guest(args, disk, memory='1536M', virtio_disk=True,
                                               link=first, second_link=second) as (serial, _):
            a, b = DiscoveryLink(peer0, False), DiscoveryLink(peer1, True)
            if args.bootstrap:
                leases(a, b)
                routes(serial)
                for v6 in (False, True):
                    bootstrap(a, b, v6)
                aliases(a, b)
                app = App(serial, '/fat/bin/cluster.cjs', program='as-user')
                app.finish(0, 'non-root spawn, cwd, ignored stdio, ownership and access checks passed',
                           'non-root shared HTTP listener and worker shutdown passed', timeout=240)
            else:
                delegated(a, b)
                app = App(serial, '/fat/bin/routing.cjs delegate', program='as-user')
                app.wait(b'delegated router ready')
                for subnet, text in [('7', b'subnet7'), ('ff', b'subnet255')]:
                    host = addr(f'2001:db8:3200:{subnet}::80')
                    b.global_addr = addr(f'2001:db8:3200:{subnet}::1')
                    b.packet(True, 58, lambda d: d[0] == 135 and d[8:24] == host)
                    na = u32(136 << 24)+u32(0x60000000)+host+bytes([2, 1])+wire.HOST
                    wire.send(b.peer, 58, na, host, b.local, mac=b.mac)
                    b.app_udp(host, text)
                app.finish(0, 'delegated router address passed')
            if args.decode:
                decode(a, b)


if __name__ == '__main__':
    main()
