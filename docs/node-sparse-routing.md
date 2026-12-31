# IPv6 leases, live routes and PIM sparse mode (M62.9)

See [M62.10](node-discovery.md) for subsequent prefix delegation,
dynamic RP selection and non-root cluster support.

This extends [M62.8](node-routing-control.md) on the same pair of Ethernet
links. The ordinary boot profile keeps SLAAC and leaves multicast routing
off. The examples use the e1000 on eth0 and virtio-net on eth1.

## Verification

The [final audit](assets/evidence/node-m629/all.json) passed all 169
selected upstream files on a single-vCPU Q35 KVM guest with 1 GiB of
RAM. This preserved all 158 M62.8 passes and added 11 unchanged tests.
65 ran as UID 1001. The final replay had no skips, failures or timeouts.
The scheduling, platform, limits and identity probes, five benchmark runs
and post-unmount ext2 check passed. All seven packet scenarios passed
on the same kernel. Host verification passed 23 make targets and ten
Python tests. The [initial failures](#failures-encountered-during-qualification)
explain the account used for the cluster test and the VirtIO RNG change.

## Acquiring addresses

Add `srvros.dhcp6=eth0` or `srvros.dhcp6=eth1` to the kernel command line.
Repeat the option to enable both clients. DHCPv4 can run independently.
Each [DHCPv6 client](../kernel/src/net_dhcp6.inc) uses the host DUID-LL,
a per-interface IAID and a transaction ID for each exchange. After
link-local DAD it sends Solicit, selects an Advertise and requests one
non-temporary address. Reply validation covers nested option lengths,
status, identities and lifetimes. A new address completes duplicate
address detection before applications can use it. A duplicate triggers
Decline and discovery restarts. T1 triggers Renew, T2 triggers Rebind
and lease expiry withdraws the address and learned resolver.

Router advertisements supply the default router and on-link /64. A
managed link ignores the SLAAC address from the prefix option. DHCPv6
option 23 supplies the first resolver. Set `DNS_INTERFACE=eth1` to pin
a Node lookup to eth1. The [DHCPv6 specification](https://www.rfc-editor.org/rfc/rfc9915.html)
also describes features outside this client, including prefix delegation,
multiple addresses per IA and server-initiated reconfiguration.

## Changing routes

Run the following commands as root. In the monitor, use
`run /fat/bin/route` in place of `route` when using the test disk.

```sh
route add 198.51.100.0/24 10.42.7.2 20
route replace 198.51.100.0/24 10.42.7.2 5
route add 2001:db8:7::/48 eth1 7
route show
route del 2001:db8:7::/48 eth1
route del 198.51.100.0/24 10.42.7.2
```

The [route utility](../userspace/route/route.c) calls `SYS_NET_ROUTE`
with an [SDK record](../shared/include/srvros/route.h). GET enumerates
configured routes by zero-based index until ENOENT. Prefix, length and
next hop identify a path. ADD rejects a duplicate, REPLACE updates
the metric or inserts a new path, and DELETE removes that path.
Each call runs under the same IRQ exclusion as IPv6 address selection.
The isolated process policy blocks the syscall for non-root callers.

The [tables](../kernel/src/net_routes.inc) share their 16 slots per
family with boot entries. Connected networks take precedence. The
longest usable configured prefix wins, then the lowest metric. IPv6
uses the selected interface's advertised router. Runtime changes affect
new lookups and disappear on reboot. Established sockets and previously
interned scoped IPv6 destinations do not migrate.

## PIM-SM

Enable `srvros.pim=sm` and configure the static rendezvous point (RP)
for each family, for example `srvros.rp4=198.51.100.44` and
`srvros.rp6=2001:db8:7::44`. Use a local assigned address to run the
RP on SrvrOS. The existing `srvros.pim=ssm` profile stays available.
Source-specific groups bypass the RP.

The [PIM worker](../kernel/src/net_pim.inc) tracks eight neighbors per
link and family and 64 trees. Hellos carry holdtime, generation ID and
DR priority. The designated router election uses addresses when a peer
omits priority. Downstream state tracks each neighbor's wildcard and
source joins and source-specific shared-tree prunes. The worker combines
these with IGMP and MLD listener state, refreshes upstream joins,
handles observed LAN joins and prunes, and reevaluates the next hop.
Assert compares route preference, cost and sender address.

A source DR encapsulates multicast traffic in Registers. Register-Stop
suppresses them and schedules a Null-Register probe. A local RP can
decapsulate and forward packets to interested downstream links, request
the native source path, and stop registration when no longer needed.
Source-path activation can prune a distinct RP branch.

This is a bounded implementation of [PIM-SM](https://www.rfc-editor.org/rfc/rfc7761.html).
It uses one static RP per family, two links and the existing unfragmented
multicast UDP data path. Automatic RP discovery, arbitrary topology,
fragmentation, complete LAN timer negotiation and independent router
interoperability remain unverified or unsupported. The tests do not
establish full RFC conformance. No general unicast forwarding is enabled.

## Reproduction

Start with the [Linux build](node-port.md#linux-cli-bootstrap). This run
used SrvrOS `8bc036d4d` with the local M62.9 changes, SrvrPorts `6c122f6`
and Node 24.16.0 at `c7d10158`. The kernel, route tool, launcher and cat
were built locally. Node and its bundled libuv were unchanged from the
M62.8 build. The packet tests stage the route binary explicitly and boot
the rebuilt kernel with the existing initramfs. Use one VM at a time.

```sh
make -j2 build/kernel/srvros.elf build/userspace/route.elf build/userspace/cat.elf build/node-linux/as-user
python3 tools/node_qemu_iso.py build/node-linux/sparse.iso --clean --sparse
python3 tools/node_sparse.py --kvm --iso build/node-linux/sparse.iso
python3 tools/node_qemu_iso.py build/node-linux/rp.iso --clean --rp
python3 tools/node_sparse.py --kvm --iso build/node-linux/rp.iso --rp
make -j2 test-net-lifetime test-syscall-io test-virtio-rng
python3 -m unittest discover -s tools -p 'test_node*.py'
make -j1 audit-node NODE_APP_FLAGS="--kvm --suite all --timeout 240 --cat build/userspace/cat.elf --compare docs/assets/evidence/node-m628/all.json --out build/node-linux/m629/replay"
```

For the remaining packet tests follow [M62.8](node-routing-control.md#reproduction)
and [M62.7](node-mroute.md#reproduction). The [new packet peers](../tools/node_sparse.py)
use isolated QEMU socket pairs. They check the management command's error
paths as well as successful operations. The [Node application](../tools/fixtures/node-audit/routing.cjs)
runs as UID 1001 and uses ordinary network interfaces, DNS and UDP APIs.

### Packet evidence

The [remote RP](assets/evidence/node-m629/sparse.txt) and
[local RP](assets/evidence/node-m629/rp.txt) runs use separate boots.
The remote test checks the winner and loser paths for Assert, DR
withdrawal, shared and source joins, both prunes, Register contents and
packet suppression after Register-Stop. The local test checks a
Register-Stop without listeners and delivery after a downstream join.
Both runs renew eth0, withhold the eth1 Renew reply through Rebind and
verify a DNS lookup using the leased resolver.

Five regression scenarios also passed. See the logs for
[DHCPv4 and source trees](assets/evidence/node-m629/routing.txt),
[dynamic multicast](assets/evidence/node-m629/dynamic.txt),
[static forwarding](assets/evidence/node-m629/router.txt),
[link isolation](assets/evidence/node-m629/current.txt) and
[IPv6 discovery](assets/evidence/node-m629/wire.txt).

| Additional artifact | SHA-256 |
| --- | --- |
| Remote RP ISO | `26ef1f4e92c05e8253664ed2b9a67f86fd803abe84695f2f6524003672dc5f67` |
| Local RP ISO | `45490b40b28b5dcfce019b432154df6fd7b8779c8e7495d38c4a9f6f2e439c02` |
| Route utility | `1c36e8c04dd4fad2b251b3edee4d2a48008dcc27db09532d4c1442c80996aef5` |
| M62.8 routing ISO | `ff52c8a01c288d8f791eba1103b0828e8264a6d2cc91737a28410bc3af0946c2` |
| Dynamic multicast ISO | `be0ff68f8916e855055a2644f894bdf3c15b1b5a4101f708afbf898274f036ca` |
| Static multicast ISO | `28a7e5a2da0e5bfac2f0363d23cad5376c8b66770975651f868b52bb6bb1e8ac` |

### Failures encountered during qualification

The initial UID 1001 sample included `test-net-socket-constructor.js`.
Its cluster worker [failed to spawn](assets/evidence/node-m629/cluster-nonroot.txt)
under the isolated account. The unchanged file now runs in the privileged
parallel suite alongside other process tests. The new non-root sample
includes `test-net-socket-connecting.js`. Non-root cluster creation
remains restricted.

The first 169-file replay passed 168 files. The final socket test had
passed in isolation but [OpenSSL failed to seed](assets/evidence/node-m629/first-entropy.txt)
before JavaScript startup during the long run. The VirtIO RNG worker
previously waited for the pool to empty before submitting the next
device request. That left a window for a short read during a burst.
The [driver](../kernel/src/drivers/virtio_rng.c) now replenishes an
8 KiB ring when at least 4 KiB is free, using the same single 4 KiB DMA
request. It retains nonblocking reads and erasure on consumption. A
[test](../tools/test_virtio_rng.c) exercises prefetch, wraparound and a
short reply. OpenSSL's entropy requirements are unchanged.
