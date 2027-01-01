# Node.js on two IPv4 networks and dynamic multicast routing (M62.7)

See [M62.8](node-routing-control.md) for DHCP on both links, configured
routes, PIM-SSM and querier election. The limits below describe M62.7.

The [M62.6 profile](node-interfaces.md) introduced two IPv6 links and
opt-in static IPv6 multicast forwarding. M62.7 adds IPv4 on eth1,
interface-specific DNS and a separate forwarding mode that tracks
downstream listeners. Normal boots keep forwarding off.

The [final QEMU audit](assets/evidence/node-m627/all.json) passed **148 of
148 selected upstream Node.js files**. All 138 previous passes held.
The ten additions ran as UID 1001, bringing the non-root count to 45.
There were no failures, skips, partial results or timeouts. The four
probes, five benchmark runs, read-only ext2 check, four packet scenarios,
22 host targets and ten Python tests passed.

## Configuration

The ordinary network worker supports e1000 as eth0 and virtio-net as
eth1. The [IPv4 link configuration](../kernel/src/net_ipv4_links.inc)
uses two distinct connected /24 networks. The primary retains DHCP
and the default gateway. The secondary has its own ARP cache. A
conflicting or invalid secondary subnet disables IPv4 on that link.
The guest exposes assigned addresses and masks through
`os.networkInterfaces()`.

| Boot option | Effect |
| --- | --- |
| `srvros.eth1=10.42.7.15` | Set the secondary address. The default is 10.0.3.15. |
| `srvros.dns0=10.0.2.3` | Set the primary IPv4 resolver ahead of the DHCP value. |
| `srvros.dns1=10.42.7.53` | Set a resolver on eth1's connected subnet. The default is host 3 on that subnet. |
| `srvros.mroute=dynamic` | Send membership queries and forward eligible traffic only to interested downstream listeners. |

For Node's `dns.lookup`, the [SDK resolver](../userspace/lib/src/posix_socket.c)
uses eth0 by default. Set `DNS_INTERFACE=eth1` to choose eth1. Each link
prefers its own live IPv6 recursive DNS advertisement before using its
IPv4 server. A link-local resolver retains its interface scope even if
both routers advertise the same address. The selection is process-wide.
Set it before starting concurrent work. An unavailable explicit secondary
resolver fails the lookup. Explicit c-ares server selection remains
separate.

For a UDP4 socket use the local IPv4 address in `setMulticastInterface`,
`addMembership` or `addSourceSpecificMembership`. Wildcard listeners can
receive from either segment. Bound listeners select one link. A connected
route selects the source address for outgoing TCP, UDP and ICMP. The
primary gateway handles off-subnet destinations.

## Forwarding behavior

The [multicast router](../kernel/src/net_mroute.inc) sends IGMPv3 and
MLDv2 general queries on both links at 125-second intervals. It keeps
64 reporter and group entries with up to 16 source addresses each,
separate from the host's socket memberships. INCLUDE and EXCLUDE
records replace state. ALLOW and BLOCK adjust the source list.
An empty INCLUDE or legacy leave removes that reporter. Other reporters
remain independent. State expires after 260 seconds without refresh.
Over-capacity filters stop forwarding for the affected entry.

The ingress source must belong to the directly connected network.
Eligible traffic is unfragmented UDP with TTL or hop limit above one.
IPv4 excludes 224.0.0.0/24 and 239.0.0.0/8. IPv6 forwarding is limited
to global scope. Forwarding updates the link headers, decrements the
TTL or hop limit and repairs the IPv4 header checksum. The existing
`srvros.ip6-mroute=on` static IPv6 mode remains available. Dynamic
filtering takes precedence when both options are set.

This is a two-link multicast router for isolated segments. There is no
PIM, upstream membership proxy, querier election, arbitrary route table,
secondary DHCP client or IPv4 unicast forwarding. The tests use one
querier and independent Ethernet peers. Physical switches and multiple
routers remain unverified.

## Verification

The [dynamic packet log](assets/evidence/node-m627/dynamic.txt) captures
the two-link application. The other runs cover [forwarding disabled](assets/evidence/node-m627/current.txt),
[static IPv6 forwarding](assets/evidence/node-m627/router.txt) and the
[single-link compatibility checks](assets/evidence/node-m627/wire.txt).
The upstream audit uses 1 GiB RAM and each packet test uses 768 MiB.

The first audit exposed a non-root failure in `test-dgram-setBroadcast.js`.
The isolated syscall list omitted the UDP broadcast option. The corrected
kernel permits the descriptor-checked operation while keeping privileged
port binds and network administration restricted. The dynamic application
also sends a limited broadcast from its eth1-bound UDP socket.

The [dynamic QEMU harness](../tools/node_mroute.py) checks general queries
on both segments, forwarding before and after source changes, two
independent reporters, reverse-direction IGMPv2 leave and IGMPv3 rejoin,
and IPv6 source removal and rejoin. It verifies the received source,
TTL or hop limit and packet checksums. The [Node application](../tools/fixtures/node-audit/mroute.cjs)
runs as UID 1001. It performs three DNS lookups through the primary
IPv6 server, secondary IPv4 server and secondary link-local IPv6 server,
then checks the results. The peer also verifies ARP, a TCP HTTP exchange
and multicast traffic on the secondary subnet. Host tests cover expiration,
malformed report lengths, subnet selection and scoped TCP listeners.

The [network manifest](../tools/fixtures/node-audit/network.txt) adds ten
unchanged UDP tests for callback lengths, omitted addresses, empty
messages, closing during bind, broadcast configuration and invalid sends.

## Reproduction

Use the [Linux build guide](node-port.md#linux-cli-bootstrap) with matched
sources. This run started at SrvrOS `d0d2aef30` and SrvrPorts `d4cc505`
with local M62.7 changes. It rebuilt the kernel, SDK and bundled libuv,
relinked existing Node 24.16.0 and V8 objects, and used the existing
initramfs with the rebuilt kernel. Stage the normal image before creating
the two alternate ISOs. All three use `srvros.virtio=on srvros.exfat=clean`.
The dynamic test profile sets the eth1 address and resolver shown above.

```sh
make -j1 build/userspace/cat.elf
make -j1 audit-node NODE_APP_FLAGS="--kvm --suite all --timeout 240 --cat build/userspace/cat.elf --compare docs/assets/evidence/node-m626/all.json --out build/node-linux/m627/replay"
python3 tools/node_ipv6.py --kvm
python3 tools/node_interfaces.py --kvm --iso build/node-linux/audit.iso
python3 tools/node_qemu_iso.py build/node-linux/router.iso --clean --multicast-router
python3 tools/node_interfaces.py --kvm --iso build/node-linux/router.iso --multicast-router
python3 tools/node_qemu_iso.py build/node-linux/dynamic.iso --clean --dynamic
python3 tools/node_mroute.py --kvm --iso build/node-linux/dynamic.iso
make -j2 test-net-lifetime test-net-worker test-net-datagram test-posix-datagram
python3 -m unittest discover -s tools -p 'test_node*.py'
```

The SHA-256 of the static router ISO was
`0fa52d6bee4859f74eecf46d25d87447e1c0ec6549c04d31d5d2d95c5deb9858`.
The dynamic router ISO was
`ad19eb2884cbf4c90f52d73931dde75f3413889e01f84e20f7237a85610c141b`.

Use `--suite network` without comparison for the 38-file network group.
The host targets match the [M62.6 host run](node-interfaces.md#reproduction).
