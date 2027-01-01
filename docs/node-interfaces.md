# Node.js on two IPv6 links (M62.6)

See [M62.7](node-mroute.md) for IPv4 on both interfaces, scoped DNS
and listener-driven forwarding. The limits below describe M62.6.

The [M62.5 audit](node-multicast.md) tested a single Ethernet segment.
M62.6 adds a second IPv6 link and an opt-in static multicast route.
Normal boots keep forwarding off.

The [QEMU audit](assets/evidence/node-m626/all.json) passed **138 of 138**
selected upstream files, including all 128 previous passes and ten new
files. There were no skips, partial results, failures or timeouts. Thirty-five
files ran as UID 1001. Four probes, five benchmark runs, the read-only
ext2 check, 22 host targets and ten Python tests passed.

The [ordinary two-link boot](assets/evidence/node-m626/current.txt)
kept traffic isolated. The [router boot](assets/evidence/node-m626/router.txt)
forwarded a datagram from eth1 to eth0 with its hop limit reduced from
five to four. The [single-link boot](assets/evidence/node-m626/wire.txt)
passed IGMPv1/v2/v3, MLDv1/v2 and the routing checks. The audit used
1 GiB RAM and the packet tests used 768 MiB. The audit records the
normal ISO hash. The router ISO SHA-256 was
`b300644b92b1e02455151bdfa7afae5b97881c78397da29904451af88ed401f2`.

## Link and socket behavior

The [device registry](../kernel/src/net_device.c) keeps the boot-selected
primary provider and accepts a second provider with a scoped receive
callback. The ordinary worker polls both with independent budgets.
Each link has its own MAC, link-local address, SLAAC /64, default router,
duplicate address checks and 128 stable peer/group slots. The SDK keeps
the existing indices for eth0 (1) and lo (2). In a guest with e1000 and
virtio-net, eth1 (3) is the virtio link. Node exposes its assigned
addresses through `os.networkInterfaces()`.

[Endpoint keys](../shared/include/srvros/ipv6.h) distinguish the same
address on different links. Explicit scopes select a link. Unscoped
unicast prefers a connected prefix before default routes, with eth0
winning ties. For UDP6, use `socket.setMulticastInterface('::%eth1')`
to select outbound multicast. Memberships accept the same interface
argument, including `addSourceSpecificMembership`. Unscoped multicast
defaults to eth0. [IPv6 multicast](../kernel/src/net_ipv6.inc) supports
scope values 2, 3, 4, 5, 8 and 14. Scopes above link-local use the
assigned prefix address as source. See the [IPv6 address architecture](https://www.rfc-editor.org/rfc/rfc4291.html).

With `srvros.ip6-mroute=on`, the kernel forwards checksum-valid,
unfragmented global-scope IPv6 UDP multicast between the two configured
links. The incoming source must be on the ingress prefix and outside the
egress prefix. The hop limit must exceed one. The router changes the
Ethernet header and decrements the IPv6 hop limit, preserving the UDP
checksum, source and destination. This is a static route for isolated
networks. It does not learn downstream listener state or run PIM.

## Membership queries

The [report code](../kernel/src/net_multicast.inc) decodes floating
maximum response codes, spreads replies within the query interval,
coalesces overlapping requests and narrows source-specific replies.
A full-state query supersedes pending source queries. The bounded
source union falls back to full state on overflow. Query addresses do
not consume permanent peer slots. MLD handles padded Hop-by-Hop Router
Alerts and maintains separate older-querier timers per link. IPv4
supports IGMPv1 compatibility in addition to v2 and v3, including
suppression of leaves in v1 mode. See [IGMPv3](https://www.rfc-editor.org/rfc/rfc9776.html)
and [MLDv2](https://www.rfc-editor.org/rfc/rfc9777.html).

## Verification

The [two-link harness](../tools/node_interfaces.py) uses two independent
QEMU socket pairs. Each peer observes router solicitation and duplicate
address detection, then advertises its own prefix. A [Node application](../tools/fixtures/node-audit/interfaces.cjs)
running as UID 1001 selects eth1, joins a source-specific group and
sends a multicast datagram. The peer verifies the source, MAC, checksum
and hop limit, then sends a padded two-source MLD query. Only the
subscribed source should appear in the report. The test injects
wrong-interface, low-hop, link-local and off-prefix packets before the
valid packet. It also exercises on-link neighbor resolution and a full
HTTP exchange over eth1. The [single-link harness](../tools/node_ipv6.py)
checks IGMP source queries, older queriers and earlier routing behavior.

The [network manifest](../tools/fixtures/node-audit/network.txt) adds
ten upstream UDP tests covering connected sends, buffers, callback
recursion, empty arrays, custom lookup and closing during the listening
event. The selected files are a compatibility sample of Node 24.16.0.

## Reproduction

Follow the [Linux build guide](node-port.md#linux-cli-bootstrap) with
matching SDK, kernel and SrvrPorts sources. The local build started at
SrvrOS `6d4989a80` and SrvrPorts `dd0b80e` with M62.6 changes. It
rebuilt the SDK, kernel and bundled libuv, relinked the existing Node
and V8 objects and staged the kernel with the existing initramfs.
Both images use `srvros.virtio=on srvros.exfat=clean`. Only the router
image adds the forwarding option. Use disposable images on private links.

```sh
make -j1 build/userspace/cat.elf
make -j1 audit-node NODE_APP_FLAGS="--kvm --suite all --timeout 240 --cat build/userspace/cat.elf --compare docs/assets/evidence/node-m625/all.json --out build/node-linux/m626/replay"
python3 tools/node_ipv6.py --kvm
python3 tools/node_interfaces.py --kvm --iso build/node-linux/audit.iso
python3 tools/node_qemu_iso.py build/node-linux/router.iso --clean --multicast-router
python3 tools/node_interfaces.py --kvm --iso build/node-linux/router.iso --multicast-router
make -j2 test-net-device test-virtio-net test-net-worker test-net-lifetime
python3 -m unittest discover -s tools -p 'test_node*.py'
```

The host run includes the [previous targets](node-multicast.md#reproduction)
plus `test-net-device` and `test-virtio-net`. Use `--suite network` without
comparison for the 28-file network group.

## Remaining limits

IPv4, IGMP and DNS server selection use eth0. The ordinary Ethernet
worker supports two links. Managed providers, hotplug, simultaneous
binds to the same UDP port, additional advertised prefixes, multicast
routing protocols, IPv6 extension headers on forwarded traffic and
physical-switch interoperability remain outside this test profile.
Each UDP socket retains eight membership entries. The tests do not
establish complete IGMP or MLD conformance.
