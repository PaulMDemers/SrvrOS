"""Generate the simulated Air AP and station packets with independent AESCCM."""
import hmac
from struct import pack, unpack
import wpa2_handshake_fixture as hs
from cryptography.hazmat.primitives.keywrap import aes_key_wrap
from wpa2_ccmp_fixture import header, encrypt, PTK, GTK, SPA, RSC, LAN

SERVER = bytes([10, 0, 2, 2])
ADDRESS = bytes([10, 0, 2, 15])
DNS = bytes([10, 0, 2, 3])
REMOTE = bytes([203, 0, 113, 53])
BROADCAST = b'\xff' * 6


# The second association deliberately uses the same AP challenge. The
# station must still install a fresh PTK and reject first-session traffic.
NEXT = bytes(range(96,128))
IDLE = bytes(range(128,160))


def pairwise(nonce):
    context = min(hs.AA,SPA) + max(hs.AA,SPA) + min(hs.AN,nonce) + max(hs.AN,nonce)
    return b''.join(hmac.digest(hs.PMK, b'Pairwise key expansion\0'+context+bytes([i]), 'sha1')
                    for i in range(3))[:48]


REKEY = pairwise(NEXT)


def next_key(frame, key=REKEY):
    raw = bytearray(frame)
    raw[81:97] = bytes(16)
    raw[81:97] = hmac.digest(key[:16], raw, 'sha1')[:16]
    return bytes(raw)


def idle_lease():
    key = pairwise(IDLE)
    yield 'idle_sn', IDLE
    yield 'idle_m2', next_key(hs.packet(0x010A, 7, IDLE, hs.RSNE, key_length=0), key)
    yield 'idle_m3', next_key(hs.packet(0x13CA, 8, data=aes_key_wrap(key[16:32], hs.plaintext()),
                                       rsc=bytes.fromhex('0102030405060000')), key)
    yield 'idle_m4', next_key(hs.M4, key)
    for kind, name in ((2, 'offer'), (5, 'ack')):
        pn = 1 if kind == 2 else 2
        yield 'idle_'+name, packet(kind, pn, again=True, key=key)
        yield 'final_'+name, packet(kind, pn, again=2)


def reconnect():
    yield 'sn', NEXT
    yield 'm2', next_key(hs.packet(0x010A, 7, NEXT, hs.RSNE, key_length=0))
    yield 'm3', next_key(hs.packet(0x13CA, 8, data=aes_key_wrap(REKEY[16:32], hs.plaintext()),
                                   rsc=bytes.fromhex('0102030405060000')))
    yield 'm4', next_key(hs.M4)
    for kind, name in enumerate(('discover', 'offer', 'request', 'ack')):
        yield name, packet((1,2,3,5)[kind], 1+kind//2, again=True)
    for client in (True, False):
        yield ('arp' if client else 'reply'), arp(client, again=True)
        yield ('query' if client else 'answer'), dns(client, again=True)
    for name, data in http(True):
        if name in ('http_router','synack','synack2','synack3') or name.startswith(('http_first','http_second')):
            yield name, data


def packet(kind, pn, group=False, wrong=False, remote=False, again=False, key=None, tid=0):
    client = kind in (1, 3)
    bootp = bytearray(300)
    bootp[:3] = bytes([1 if client else 2, 1, 6])
    bootp[4:8] = pack('!I', 0x73727672 + 0x1021*(1+again) + wrong)
    bootp[10] = 128
    bootp[28:34] = SPA
    bootp[236:240] = bytes.fromhex('63825363')
    options = bytes([53, 1, kind])
    if client:
        options += bytes([61, 7, 1]) + SPA
        if kind == 3:
            options += bytes([50, 4]) + ADDRESS + bytes([54, 4]) + SERVER
        options += bytes([55, 4, 1, 3, 6, 15])
    else:
        bootp[16:20] = ADDRESS
        options += bytes([54, 4]) + SERVER + bytes([3, 4]) + SERVER
        options += bytes([6, 4]) + (REMOTE if remote else DNS) + bytes([1, 4, 255, 255, 255, 0, 51, 4]) + pack('!I', 3600)
    bootp[240:241+len(options)] = options + b'\xff'
    udp = pack('!HHHH', 68 if client else 67, 67 if client else 68, 308, 0) + bootp
    ip = pack('!BBHHHBBH', 69, 0, 328, pn-1+21*again if client else 0, 16384, 64, 17, 0)
    ip += (bytes(4) if client else SERVER) + BROADCAST[:4]
    total = sum(unpack('!10H', ip))
    while total >> 16:
        total = (total & 65535) + (total >> 16)
    ip = ip[:10] + pack('!H', total ^ 65535) + ip[12:]
    wire = header(tx=client, group=group, tid=7 if client else tid, seq=0)
    if client:
        wire = wire[:16] + BROADCAST + wire[22:]
    plain = bytes.fromhex('aaaa030000000800') + ip + udp
    return encrypt(wire, plain, GTK if group else (key or (REKEY if again else PTK))[32:], pn + (RSC if group else 0), int(group))


def arp(client, target=DNS, mismatch=False, extra=0, again=False):
    wire = header(tx=client, tid=7 if client else 0, seq=0)
    plain = bytes.fromhex('aaaa030000000806000108000604')
    if client:
        wire = wire[:16] + BROADCAST + wire[22:]
        plain += pack('!H', 1) + SPA + ADDRESS + bytes(6) + target
    else:
        plain += pack('!H', 2) + (SPA if mismatch else LAN) + target + SPA + ADDRESS
    return encrypt(wire, plain, (REKEY if again else PTK)[32:], 3+extra)


def dns(client, server=DNS, retry=0, stale=False, extra=0, again=False):
    wire = header(tx=client, tid=7 if client else 0, seq=0)
    msg = pack('!6H', 0x7373 + again + retry - stale, 0x0100 if client else 0x8180, 1, int(not client), 0, 0)
    msg += b'\x07example\x03com\0' + pack('!HH', 1, 1)
    if not client:
        msg += pack('!HHHIH', 0xc00c, 1, 1, 60, 4) + bytes([192, 0, 2, 1])
    ports = (53000, 53) if client else (53, 53000)
    udp = pack('!HHHH', *ports, len(msg)+8, 0) + msg
    ip = pack('!BBHHHBBH', 69, 0, len(udp)+20, 2+retry+extra+21*again if client else 0, 16384, 64, 17, 0)
    ip += ADDRESS + server if client else server + ADDRESS
    total = sum(unpack('!10H', ip))
    while total >> 16:
        total = (total & 65535) + (total >> 16)
    ip = ip[:10] + pack('!H', total ^ 65535) + ip[12:]
    return encrypt(wire, bytes.fromhex('aaaa030000000800') + ip + udp, (REKEY if again else PTK)[32:], 4+retry+extra)


def checksum(data):
    data += bytes(len(data) & 1)
    total = sum(unpack(f'!{len(data)//2}H', data))
    while total >> 16:
        total = (total & 65535) + (total >> 16)
    return pack('!H', total ^ 65535)


def tcp(client, pn, flags, seq, ack, payload=b'', wrong=False, window=32768, flow=0, again=False):
    web = bytes([192, 0, 2, 1+wrong])
    addresses = ADDRESS + web if client else web + ADDRESS
    ports = (49152+3*again+flow, 80) if client else (80, 49152+3*again+flow)
    mss = pack('!BBH', 2, 4, 1400) if client and flags == 2 else b''
    segment = pack('!HHIIBBHHH', *ports, seq, ack, 96 if mss else 80, flags, window, 0, 0) + mss + payload
    pseudo = addresses + pack('!HH', 6, len(segment))
    segment = segment[:16] + checksum(pseudo + segment) + segment[18:]
    ip = pack('!BBHHHBBH', 69, 0, 20+len(segment), pn-3 if client else 0, 16384, 64, 6, 0) + addresses
    ip = ip[:10] + checksum(ip) + ip[12:]
    wire = header(tx=client, tid=7 if client else 0, seq=0)
    return encrypt(wire, bytes.fromhex('aaaa030000000800') + ip + segment, (REKEY if again else PTK)[32:], pn)


def http(again=False):
    request = b'GET / HTTP/1.1\r\nHost: example.com\r\nConnection: close\r\n\r\n'
    reply = b'HTTP/1.1 200 OK\r\nContent-Length: 0\r\n\r\n'
    first, second = reply[:11], reply[11:]
    yield 'http_router', arp(False, SERVER, extra=13, again=again)
    for flow in range(3):
        suffix = str(flow+1) if flow else ''
        client, peer = 0x6372c000+3*again+flow, 987654+flow
        sent, received = client+1+len(request), peer+1+len(reply)
        rx, tx = 17+3*flow, 6+6*flow
        yield 'synack'+suffix, tcp(False, rx, 18, peer, client+1, flow=flow, again=again)
        if not flow:
            yield 'wrong_peer', tcp(False, rx, 18, peer, client+1, wrong=True)
        yield 'http_first'+suffix, tcp(False, rx+1, 24, peer+1, sent, first, flow=flow, again=again)
        yield 'http_second'+suffix, tcp(False, rx+2, 24, peer+1+len(first), sent, second, flow=flow, again=again)
        yield 'http_bad'+suffix, tcp(False, rx+1, 24, peer+1, sent, reply.replace(b'200', b'503'), flow=flow, again=again)
        yield 'http_syn'+suffix, tcp(True, tx, 2, client, 0, flow=flow, again=again)
        yield 'http_ack'+suffix, tcp(True, tx+1, 16, client+1, peer+1, flow=flow, again=again)
        yield 'http_get'+suffix, tcp(True, tx+2, 24, client+1, peer+1, request, flow=flow, again=again)
        yield 'http_part'+suffix, tcp(True, tx+3, 16, sent, peer+1+len(first), window=32768-len(first), flow=flow, again=again)
        yield 'http_last'+suffix, tcp(True, tx+4, 16, sent, received, window=32768-len(reply), flow=flow, again=again)
        yield 'http_reset'+suffix, tcp(True, tx+5, 20, sent, received, window=32768-len(reply), flow=flow, again=again)


def user_http():
    # Seven sockets on one lease, then a fresh association and socket.
    for index in range(8):
        again = index == 7
        prefix = 'again_user_' if again else 'user_' + (f'{index}_' if index else '')
        peer, client = 75319, 0x6372c000+index
        def reply(pn, flags, seq, ack, data=b''):
            return tcp(False, pn+(0 if again else 3*index), flags, seq, ack, data,
                       again=again, flow=index-3*again)
        yield prefix+'synack', reply(17, 18, peer, client+1)
        for name, payload in [('body', b'ok'), ('empty', b'')]:
            if index and name == 'empty':
                continue
            response = b'HTTP/1.0 200 OK\r\nContent-Length: %d\r\n\r\n'%len(payload)+payload
            yield prefix+name, reply(18, 25, peer+1, client+57, response)
            yield prefix+name+'_ack', reply(19, 16, peer+2+len(response), client+58)


def endurance():
    # Separate TID replay space from the DNS and HTTP exchanges.
    for i in range(1, 5):
        yield f'extend_{i}', packet(5, i, wrong=0x1021*i, remote=True, tid=5)
    snap = bytes.fromhex('aaaa03000000888e')
    kde = bytes.fromhex('dd16000fac010200') + bytes(range(16))
    g1 = hs.packet(0x1382, 9, nonce=bytes(32), data=aes_key_wrap(PTK[16:32], kde))
    g2 = hs.packet(0x0302, 9, nonce=bytes(32), key_length=0)
    def ap(h):
        return h[:16] + hs.AA + h[22:]
    yield 'group_request', encrypt(ap(header(tid=4, seq=0)), snap+g1, PTK[32:], 1)
    # DNS + ARP, bootstrap and one complete HTTP exchange precede the rotation.
    yield 'group_response', encrypt(ap(header(tx=True, tid=7, seq=0)), snap+g2, PTK[32:], 11)


def fixture():
    yield '/* Synthetic DHCP peer. Generated by tools/air_bcm4360_dhcp_fixture.py. */'
    for name, data in [*endurance(), *idle_lease(), *http(), *user_http(), *(('again_'+name, data) for name, data in reconnect()), ('discover', packet(1, 1)), ('request', packet(3, 2)),
                       ('offer', packet(2, 1)), ('ack', packet(5, 2)),
                       ('remote', packet(5, 2, remote=True)),
                       ('arp', arp(True)), ('reply', arp(False)), ('mismatch', arp(False, mismatch=True)),
                       ('discover2', packet(1, 2)), ('request3', packet(3, 3)), ('arp4', arp(True, extra=1)),
                       ('query5', dns(True, extra=1)), ('query6', dns(True, retry=1, extra=1)),
                       ('query7', dns(True, retry=2, extra=1)), ('third', dns(False, retry=2)),
                       ('gateway', arp(True, SERVER)), ('router', arp(False, SERVER)),
                       ('query', dns(True)), ('answer', dns(False)), ('stale', dns(False, stale=True)),
                       ('retry', dns(True, retry=1)), ('second', dns(False, retry=1)),
                       ('external', dns(True, REMOTE)), ('external_retry', dns(True, REMOTE, retry=1)), ('routed', dns(False, REMOTE)),
                       ('group', packet(2, 1, group=True)), ('wrong', packet(2, 1, wrong=True))]:
        yield 'static const unsigned char lease_' + name + '[]={'
        for i in range(0, len(data), 16):
            yield '    ' + ','.join(f'0x{x:02x}' for x in data[i:i+16]) + ','
        yield '};'


if __name__ == '__main__':
    print('\n'.join(fixture()))
