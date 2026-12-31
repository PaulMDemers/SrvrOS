"""DHCPv6, live route changes and static-RP PIM-SM packet peers."""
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
from node_mroute import answer
from node_routing import Link, addr, u16, u32, change, checked


def option(k, data):
    return u16(k) + u16(len(data)) + data


def options(data):
    result = {}
    while data:
        k, size = struct.unpack('!HH', data[:4])
        assert len(data) >= size + 4 and k not in result
        result[k] = data[4:4+size]
        data = data[4+size:]
    return result


def dhcp(link, kind, reply=True):
    ip, udp = link.packet(True, 17, lambda b: b[:4] == u16(546)+u16(547) and b[8] == kind, 15)
    assert ip[8:] == link.local+addr('ff02::1:2')
    req = options(udp[12:])
    assert req[1] == u32(0x30001)+wire.MAC
    assert req[3][:4] == u32(link.index+1)
    assert u16(23) in req[6]
    server = u32(0x30001)+wire.HOST
    if kind in (3, 5):
        assert req[2] == server
    else:
        assert 2 not in req
    if kind != 1:
        assert options(req[3][12:])[5][:16] == link.global_addr
    if not reply:
        return
    ia = req[3][:4]+(u32(3)+u32(6) if kind == 3 else u32(180)+u32(300))
    ia += option(5, link.global_addr+u32(450)+u32(600))
    msg = bytes([2 if kind == 1 else 7])+udp[9:12]+option(1, req[1])+option(2, server)
    msg += option(3, ia)+option(23, wire.PEER)
    body = u16(547)+u16(546)+u16(len(msg)+8)+bytes(2)+msg
    wire.send(link.peer, 17, body, dst=link.local, mac=link.mac, hops=1)


def leases(a, b):
    for i, link in enumerate((a, b)):
        link.index = i
        link.global_addr = addr(f'2001:db8:{i+1}::15')
        ra = struct.pack('!IBB HII', 134 << 24, 64, 128, 600, 0, 0)
        ra += struct.pack('!BBBBIII', 3, 4, 64, 192, 600, 300, 0)+link.global_addr[:8]+bytes(8)
        dhcp(link, 1)
        wire.send(link.peer, 58, ra, dst=wire.ALL)
        dhcp(link, 3)
        ip, ns = link.packet(True, 58, lambda d: d[0] == 135 and d[8:24] == link.global_addr)
        assert ip[8:24] == bytes(16)
    dhcp(a, 5)
    dhcp(b, 5, False)
    dhcp(b, 6)
    print('DHCPv6 on eth0 and eth1, IA_NA, DAD, renew and rebind passed')


def routes(serial):
    def run(cmd, status=0, *expected):
        App(serial, cmd, program='route').finish(status, *expected)
    run('add 198.51.100.1/24 10.42.7.2 10', 1)
    run('add 198.51.100.0/24 10.42.7.2 20')
    run('add 198.51.100.0/24 10.42.7.2 20', 1)
    run('replace 198.51.100.0/24 10.42.7.2 5')
    run('add 2001:db8:7::/48 eth1 10')
    run('del 2001:db8:7::/48 eth1')
    run('del 2001:db8:7::/48 eth1', 1)
    run('add 2001:db8:7::/48 eth1 7')
    run('show', 0, '198.51.100.0/24 via 10.42.7.2 metric 5', '2001:db8:7::/48 via eth1 metric 7')
    print('Runtime route add, replace, list, delete and invalid operations passed')


def wildcard(upstream, group, rp, join):
    body = bytearray(change(upstream, group, rp, join))
    body[-len(group)-2] = 7
    return bytes(body)


def quiet(link, v6, proto, kind):
    try:
        link.packet(v6, proto, lambda d: d[0] == kind, timeout=.45)
    except TimeoutError:
        return
    raise AssertionError('unexpected multicast packet')


def competitor(link, v6, hold):
    hello = bytes([0x20, 0, 0, 0])+option(1, u16(hold))+option(19, u32(50))
    if v6:
        wire.send(link.peer, 103, hello, addr('fe80::50'), addr('ff02::d'), hops=1)
    else:
        wire.ipv4(link.peer, addr('224.0.0.13'), 103, checked(hello), addr('10.0.2.50'))
    time.sleep(.15)


def sparse(a, b, v6, local):
    for link in (a, b):
        hello = link.expect_pim(v6, 0x20)
        link.pim(v6, hello[:2]+bytes(2)+hello[4:])
    time.sleep(.2)
    g = addr('ff0e::3456' if v6 else '225.2.3.4')
    rp = addr('2001:db8:7::44' if v6 else '198.51.100.44')
    source = addr('2001:db8:7::45' if v6 else '198.51.100.45')
    peer = wire.PEER if v6 else b.gateway
    own = a.local if v6 else a.ip
    if local:
        rp = a.global_addr if v6 else a.ip
        # Register from a remote source DR, received on the RP address.
        dr = addr('2001:db8:1::2' if v6 else '10.0.2.2')
        udp = u16(28081)+u16(28082)+u16(10)+bytes(2)+b'RP'
        if v6:
            udp = udp[:6]+u16(wire.checksum(source, g, 17, udp))+udp[8:]
            inner = u32(0x60000000)+u16(10)+bytes([17, 8])+source+g+udp
        else:
            inner = bytes.fromhex('4500001e0000000008110000')+source+g
            inner = inner[:10]+u16(wire.checksum(b'', b'', 0, inner, raw=True))+inner[12:]+udp
        def register():
            head = bytes([0x21])+bytes(7)
            if v6:
                head = head[:2]+u16(wire.checksum(dr, rp, 103, head))+head[4:]
                ip = u32(0x60000000)+u16(8+len(inner))+bytes([103, 64])+dr+rp
                frame = a.mac+wire.HOST+b'\x86\xdd'+ip+head+inner
                a.peer.sendall(u32(len(frame))+frame)
            else:
                wire.ipv4(a.peer, rp, 103, checked(head)+inner, dr, mac=a.mac, ttl=64)
        register()
        _, stop = a.packet(v6, 103, lambda d: d[0] == 0x22)
        assert stop[8:8+len(g)] == g and stop.endswith(source)
        a.pim(v6, wildcard(own, g, rp, True))
        time.sleep(.15)
        register()
        a.forwarded(v6, g, source, b'RP')
        print('Local RP Register-Stop and decapsulation passed', 'IPv6' if v6 else 'IPv4')
        return
    a.pim(v6, wildcard(own, g, rp, True))
    assert b.expect_pim(v6, 0x23)[4:] == wildcard(peer, g, rp, True)[4:]
    b.data(v6, g, source, b'ASM')
    a.forwarded(v6, g, source, b'ASM')
    assert b.expect_pim(v6, 0x23)[4:] == change(peer, g, source, True)[4:]
    af = bytes([2 if v6 else 1, 0])
    assertion = bytes([0x25, 0, 0, 0])+af+bytes([0, len(g)*8])+g+af+source
    a.pim(v6, assertion+bytes(8))
    time.sleep(.15)
    b.data(v6, g, source, b'loser')
    quiet(a, v6, 17, 28081 >> 8)
    a.pim(v6, assertion+bytes([255]*8))
    assert a.expect_pim(v6, 0x25)[4:-8] == assertion[4:]
    b.data(v6, g, source, b'winner')
    a.forwarded(v6, g, source, b'winner')
    a.pim(v6, wildcard(own, g, rp, False))
    # The SPT and shared tree are independent. Both must be pruned.
    prunes = {b.expect_pim(v6, 0x23)[4:] for _ in range(2)}
    assert prunes == {wildcard(peer, g, rp, False)[4:], change(peer, g, source, False)[4:]}, prunes
    src = addr('2001:db8:1::33' if v6 else '10.0.2.33')
    competitor(a, v6, 60)
    a.data(v6, g, src, b'other-dr')
    quiet(b, v6, 103, 0x21)
    competitor(a, v6, 0)
    a.data(v6, g, src, b'register')
    ip, msg = b.packet(v6, 103, lambda d: d[0] == 0x21)
    assert ip.endswith(rp) and msg.endswith(b'register') and src+g in msg
    af = bytes([2 if v6 else 1, 0])
    stop = bytes([0x22, 0, 0, 0])+af+bytes([0, len(g)*8])+g+af+src
    if v6:
        wire.send(b.peer, 103, stop, rp, b.global_addr, mac=b.mac, hops=64)
    else:
        wire.ipv4(b.peer, b.ip, 103, checked(stop), rp, mac=b.mac, ttl=64)
    time.sleep(.1)
    a.data(v6, g, src, b'suppressed')
    b.data(v6, g, source, b'pruned')
    quiet(b, v6, 103, 0x21)
    quiet(a, v6, 17, 28081 >> 8)
    print('DR election, Assert loss and takeover, wildcard Join/Prune, SPT, Register and suppression passed', 'IPv6' if v6 else 'IPv4')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--qemu', default='qemu-system-x86_64')
    parser.add_argument('--iso', required=True)
    parser.add_argument('--node', default='build/node-linux/node.stripped')
    parser.add_argument('--kvm', action='store_true')
    parser.add_argument('--rp', action='store_true')
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(dir='build/node-linux') as tmp:
        disk = Path(tmp) / 'node.exfat'
        subprocess.run([sys.executable, 'tools/mk_exfat_image.py', disk, 'node=' + args.node,
                        'route=build/userspace/route.elf', 'as-user=build/node-linux/as-user',
                        'routing.cjs=tools/fixtures/node-audit/routing.cjs'], check=True)
        peer0, first = socket.socketpair()
        peer1, second = socket.socketpair()
        with peer0, peer1, first, second, guest(args, disk, virtio_disk=True, link=first, second_link=second) as (serial, _):
            a, b = Link(peer0, False), Link(peer1, True)
            leases(a, b)
            routes(serial)
            for v6 in (False, True):
                sparse(a, b, v6, args.rp)
            app = App(serial, '/fat/bin/routing.cjs sparse', program='as-user')
            app.wait(b'DHCPv6 ready', timeout=120)
            b.packet(True, 58, lambda d: d[0] == 135 and d[8:24] == wire.PEER)
            na = u32(136 << 24)+u32(0x60000000)+wire.PEER+bytes([2, 1])+wire.HOST
            wire.send(b.peer, 58, na, dst=b.local, mac=b.mac)
            ip, udp = b.packet(True, 17, lambda d: d[2:4] == u16(53))
            assert ip[8:] == b.local+wire.PEER
            data = answer(udp[8:], b'leased', addr('198.51.100.44'))
            wire.send(b.peer, 17, u16(53)+udp[:2]+u16(len(data)+8)+bytes(2)+data,
                      dst=b.local, mac=b.mac)
            b.app_udp(addr('198.51.100.44'), b'runtime4')
            b.app_udp(addr('2001:db8:7::44'), b'runtime6')
            app.finish(0, 'runtime routes passed')
            print('UID 1001 leased addresses and live routes passed')


if __name__ == '__main__':
    main()
