"""Dual-link DHCPv6-PD and PIM Bootstrap Router peers for SrvrOS."""
import argparse
from pathlib import Path
import socket
import subprocess
import sys
import tempfile
import time

import node_ipv6 as wire
from node_linux_apps import App, guest
from node_routing import Link, addr, u16, u32, change
from node_sparse import competitor, leases, routes, sparse, options, option, quiet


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
    print('LAN prune delay, override and non-UDP forwarding passed', 'IPv6' if v6 else 'IPv4')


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
    assert ra[24:28] == bytes([3, 4, 64, 192])
    assert int.from_bytes(ra[28:32], 'big') >= int.from_bytes(ra[32:36], 'big')
    if not withdraw:
        assert int.from_bytes(ra[6:8], 'big') > 0


def delegated(a, b):
    first, second = addr('2001:db8:3100::'), addr('2001:db8:3200::')
    delegate_reply(a, 1, first)
    delegate_reply(a, 3, first, short=True)
    b.packet(True, 58, lambda d: d[0] == 135 and d[8:24] == first[:-1]+b'\x01')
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
    host, remote = addr('2001:db8:3200::33'), addr('2001:db8:9::99')
    for link, out, src, dst in [(b, a, host, remote), (a, b, remote, host)]:
        udp = u16(28081)+u16(28082)+u16(10)+bytes(2)+b'PD'
        wire.send(link.peer, 17, udp, src, dst, mac=link.mac, hops=8)
        out.forwarded(True, dst, src, b'PD')
    cold = addr('2001:db8:3200::44')
    wire.send(a.peer, 17, udp, remote, cold, mac=a.mac, hops=8)
    b.packet(True, 58, lambda d: d[0] == 135 and d[8:24] == cold)
    na = u32(136 << 24)+u32(0x60000000)+cold+bytes([2, 1])+wire.HOST
    wire.send(b.peer, 58, na, cold, second[:-1]+bytes([1]), mac=b.mac)
    b.forwarded(True, cold, remote, b'PD')
    print('Delegated LAN bidirectional forwarding and inbound neighbor discovery passed')
    for v6 in (False, True):
        af = bytes([2 if v6 else 1, 0])
        own = a.global_addr if v6 else a.ip
        _, msg = a.packet(v6, 103, lambda d: d[0] == 0x24 and d.endswith(u16(150)+bytes([192, 0])))
        assert msg[8:10+len(own)] == af+own
        assert msg.endswith(af+own+u16(150)+bytes([192, 0]))
        print('Elected BSR and local candidate RP passed', 'IPv6' if v6 else 'IPv4')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--qemu', default='qemu-system-x86_64')
    parser.add_argument('--iso', required=True)
    parser.add_argument('--node', default='build/node-linux/node.stripped')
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
            a, b = Link(peer0, False), Link(peer1, True)
            if args.bootstrap:
                leases(a, b)
                routes(serial)
                for v6 in (False, True):
                    bootstrap(a, b, v6)
                app = App(serial, '/fat/bin/cluster.cjs', program='as-user')
                app.finish(0, 'non-root shared HTTP listener and worker shutdown passed', timeout=240)
            else:
                delegated(a, b)
                app = App(serial, '/fat/bin/routing.cjs delegate', program='as-user')
                app.finish(0, 'delegated router address passed')


if __name__ == '__main__':
    main()
