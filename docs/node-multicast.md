# Node.js address discovery and multicast (M62.5)

See [M62.6](node-interfaces.md) for the subsequent two-link implementation
and updated query behavior. The limits below describe the M62.5 build.

The [M62.4 audit](node-routing.md) used unsolicited router advertisements
and application-level membership filtering. M62.5 adds active router
discovery, tentative address checks, membership reports and source-specific
UDP delivery. The test peer runs on an isolated QEMU Ethernet link. It
does not require public network access or a physical router.

The [combined QEMU run](assets/evidence/node-m625/all.json) passed **128
of 128 selected upstream files**. All 118 previous files passed again.
There were no failures, skips, partial results or timeouts. Twenty-five
files ran as UID 1001. The four probes, five benchmarks, read-only ext2
check and [Ethernet exchange](assets/evidence/node-m625/wire.txt) passed.
All 20 host targets and ten Python tests passed.

## Network behavior

* [IPv6 discovery](../kernel/src/net_ipv6.inc) runs in the ordinary receive
  worker. The guest sends a neighbor solicitation from :: for each tentative
  link-local or advertised address. It waits one second and drains pending
  input before publishing the address. A conflicting solicitation or
  advertisement prevents assignment. Repeated advertisements of a live
  prefix preserve the result. A replacement prefix starts a new check.
  After the link-local address is ready, the guest sends up to three
  solicitations to ff02::2 at four-second intervals until it learns a
  default router. See [IPv6 Neighbor Discovery](https://www.rfc-editor.org/rfc/rfc4861.html)
  and [IPv6 Stateless Address Autoconfiguration](https://www.rfc-editor.org/rfc/rfc4862.html).
* The [socket SDK](../userspace/lib/src/posix_socket.c) accepts IPv4
  source membership requests and IPv6 group/source requests. The
  [kernel](../kernel/src/net.c) checks family, group and source, and
  filters both incoming packets and local multicast loopback. Eight slots
  per UDP socket hold either any-source groups or individual group/source
  pairs. Mixing the two modes on one group on the same socket is rejected.
  Duplicate descriptors share membership until final close.
* The [report implementation](../kernel/src/net_multicast.inc) combines
  memberships across sockets. An any-source listener takes precedence
  over a finite list of sources. A bounded queue separates socket changes
  from Ethernet transmission. The worker sends state changes and one
  retransmission, answers queries, and handles older IGMPv2 and MLDv1
  general queries. Local source filters continue to apply with older
  routers. See [IGMPv3](https://www.rfc-editor.org/rfc/rfc9776.html) and
  [MLDv2](https://www.rfc-editor.org/rfc/rfc9777.html) for record formats.
* The [libuv adapter](../ports/srvros/node/linux/runtime/platform.c)
  reports available addresses even when Ethernet IPv6 is tentative.
  Removing the target-specific membership workaround lets Node use
  upstream libuv's source membership operations.

## Verification

The [Node application](../tools/fixtures/node-audit/wire.cjs) runs as
UID 1001. The [independent peer](../tools/node_ipv6.py) checks Ethernet
addresses, IPv6 hop limits, checksums, router alert headers and report
records. It claims the first advertised candidate and supplies a second
prefix. Node must omit the duplicate and use the replacement for UDP,
AAAA resolution and HTTP. The peer injects packets from the wrong source
before the allowed source, then sends to the old group after leave.
The guest must receive the expected message next in each case. The peer
also checks older-router reports and leaves after socket close.

The [network manifest](../tools/fixtures/node-audit/network.txt) adds
ten unchanged upstream UDP files to the previous eight. These cover
implicit binds, empty packets, connected sockets, IPv4 delivery, TTL,
callbacks and buffer handling. The Ethernet test supplies the protocol
coverage beyond the upstream sample.

## Limits

The profile retains one interface, one autonomous /64, one default
router, 128 stable peer/group IDs, IPv4 multicast and link-local IPv6
multicast. A duplicate link-local address requires administrator action.
The managed network worker is outside this profile. Reports use fixed
timing and a bounded queue. Query responses carry current group state
without randomized response scheduling or source-list narrowing. The
MLD receiver accepts a fixed eight-byte Hop-by-Hop Router Alert layout.
This is a host implementation. Multicast routing, multiple receivers
sharing a port and physical-switch interoperability remain unverified.

## Reproduction

Follow the [Linux build guide](node-port.md#linux-cli-bootstrap) with
matched revisions. The base commits were SrvrOS `6b2a42f5b`, SrvrPorts
`8be599e` and Node `c7d10158bc31036de6783d66beaaaf551e3167aa`.
The build includes local M62.5 changes, rebuilt kernel, SDK and bundled
libuv, and reuses existing Node 24.16.0 and V8 objects. The custom audit
ISO uses the rebuilt kernel and existing initramfs with
`srvros.virtio=on srvros.exfat=clean`. Both harnesses accept `--iso`.
The combined audit uses 1 GiB and the packet test uses 768 MiB.

```sh
make -j1 build/userspace/cat.elf
make -j1 audit-node NODE_APP_FLAGS="--kvm --suite all --timeout 240 --cat build/userspace/cat.elf --compare docs/assets/evidence/node-m624/all.json --out build/node-linux/m625/replay"
python3 tools/node_ipv6.py --kvm
make -j2 test-net-worker test-net-lifetime test-net-datagram test-socket-calls
python3 -m unittest discover -s tools -p 'test_node*.py'
```

The full host run adds `test-net-worker` to the [19 original targets](node-ipv6.md#reproduction).
Use `--suite network` without comparison for the 18-file group.
