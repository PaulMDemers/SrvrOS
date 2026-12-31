# DHCP, routing and multicast control in QEMU (M62.8)

The [M62.7 work](node-mroute.md) added a second IPv4 network and
listener-driven forwarding. M62.8 adds independent IPv4 leases, boot
routes, PIM source-specific multicast and querier election. Static
addresses remain the default. The ordinary two-link profile uses e1000
on eth0 and virtio-net on eth1.

## Results

The [QEMU audit](assets/evidence/node-m628/all.json) passed all 158
selected upstream files, including all 148 from M62.7. There were no
failures, skips or timeouts. Of these, 55 ran as UID 1001, including
all ten additions. Scheduling, limits, platform and identity probes
passed, as did five benchmark runs. The ext2 volume passed a read-only
check after unmount. All 22 host targets and ten Python tests passed.

All five packet scenarios passed in QEMU. The logs cover
[DHCP, route selection, PIM and querier election](assets/evidence/node-m628/routing.txt),
[listener-driven forwarding](assets/evidence/node-m628/dynamic.txt),
[static forwarding](assets/evidence/node-m628/router.txt),
[interface isolation](assets/evidence/node-m628/current.txt) and
[IPv6 and multicast interoperability with the test peer](assets/evidence/node-m628/wire.txt).

## Choosing addresses and routes

Use these kernel command-line options individually or together.

| Option | Behavior |
| --- | --- |
| `srvros.eth0=dhcp` | Start a DHCPv4 client for eth0. |
| `srvros.eth1=dhcp` | Start a separate client for eth1. A dotted IPv4 address still selects a static /24. |
| `srvros.route4=198.51.100.0/24,10.42.7.2,50` | Send this IPv4 prefix through the link that directly reaches 10.42.7.2, with metric 50. |
| `srvros.route6=2001:db8:7::/48,eth1,10` | Use eth1's advertised IPv6 router for this prefix, with metric 10. |
| `srvros.mroute=dynamic` | Enable IGMP/MLD listener tracking, querier election and forwarding between links. |
| `srvros.pim=ssm` | Enable dynamic forwarding and PIMv2 source-specific trees. |

The [lease clients](../kernel/src/net_link_dhcp.inc) run on the ordinary
receive worker. Each matches replies against its own interface, MAC,
transaction ID and selected server. The ACK supplies the address, mask,
router, DNS server and lifetime. A client renews by unicast at T1 and
rebroadcasts at T2. Expiry or a NAK withdraws the lease and restarts
discovery. Changing a lease clears cached neighbors and invalidates
TCP connections using the old IPv4 route. Static DNS overrides remain
available. Use `DNS_INTERFACE=eth1` to select the secondary resolver
for Node's `dns.lookup`. libuv enumerates the assigned addresses and
masks even if the primary lease is still pending. See
[DHCPv4](https://www.rfc-editor.org/rfc/rfc2131.html).

The [route tables](../kernel/src/net_routes.inc) hold up to 16 boot
entries per family. Use one option per entry. Connected subnets take
priority, then the longest matching configured prefix, then the lowest
metric. Ties use the first entry. Prefixes must be network addresses.
Malformed and excess entries are ignored. An IPv4 gateway must be a
usable address on a current link. An IPv6 entry requires an assigned
address and a live router advertisement on the selected interface.
Explicit IPv6 scope selection precedes automatic route selection.
In the absence of a configured match, the primary default wins when
available. An IPv4 secondary DHCP gateway can supply the default when
the primary client has none.

## Multicast control

[Querier election](../kernel/src/net_mroute.inc) runs separately on
each interface for IPv4 and IPv6. A lower-addressed querier suppresses
local queries for the advertised robustness times the query interval
plus half the response interval. The worker resumes general queries
after the timer expires. The default timer is 255 seconds. See
[IGMPv3](https://www.rfc-editor.org/rfc/rfc9776.html) and
[MLDv2](https://www.rfc-editor.org/rfc/rfc9777.html).

The [PIM implementation](../kernel/src/net_pim.inc) exchanges Hello
messages with one adjacent router per link per family. It tracks the
neighbor holdtime and generation ID, accepts directed Join/Prune records
from the live neighbor and maintains up to 64 source/group trees.
Downstream PIM joins and source-specific listener reports can trigger
upstream joins toward the matching next hop. The worker refreshes joins
every 60 seconds and prunes when interest ends. A directly connected
source needs no upstream join. The profile covers 232.0.0.0/8 and
global-scope ff3e::/32 traffic. See the
[PIM-SM specification](https://www.rfc-editor.org/rfc/rfc7761.html).

## QEMU checks

The [routing peer](../tools/node_routing.py) supplies two independent
DHCP servers on isolated Ethernet socket pairs. It offers 10.0.2.15/24
and 10.42.7.15/23, answers eth1's renewal, and withholds eth0's first
renewal response until the broadcast rebind. It sends lower-addressed
IGMP and MLD queries with short timers and observes takeover. For each
PIM family the peer advertises a neighbor, requests a source, verifies
the upstream Join, prunes, checks packet suppression and rejoins.

The [Node application](../tools/fixtures/node-audit/routing.cjs) runs
as UID 1001. It verifies the two lease masks and resolves a name through
the DNS server learned on eth1. The two peers independently check the
ARP next hops, source addresses, destinations and UDP replies. The /24
wins over two /16 entries. For another destination the lower metric
wins between the two /16 entries. The IPv6 peer checks selection of
the configured /48.

The [network manifest](../tools/fixtures/node-audit/network.txt) adds
ten unchanged Node files for DNS callbacks, literal IP handling, invalid
ports, UDP lifecycle, byte counts and send argument validation.
[Host tests](../tools/test_net_lifetime.c) exercise malformed option and
record lengths, route fallback, election timers, PIM tree expiry and
neighbor withdrawal.

## Limits at M62.8

[M62.9](node-sparse-routing.md) adds managed IPv6 addresses, live route
updates and static-RP sparse mode.

This implementation targets two non-overlapping Ethernet networks.
DHCPv4 expects directly attached servers. It does not implement relay
agents, DHCPv6 or a persistent lease database. The route tables are
configured at boot. There is no live route management API or general
unicast forwarding. PIM support is limited to source-specific multicast
with one neighboring router per link and family. Rendezvous points,
shared trees, Assert processing and multi-router LAN election for PIM
remain outside the profile. Forwarded data retains the unfragmented
UDP restrictions of M62.7. The packet peers are synthetic. Physical
hardware and independent router implementations remain untested.

## Reproduction

Use the [Linux build guide](node-port.md#linux-cli-bootstrap) with
matched sources. The starting commits were SrvrOS `5c89edefb` and
SrvrPorts `c77ceb0`. The build included local M62.8 changes, rebuilt
kernel, SDK and bundled libuv, and relinked the existing Node 24.16.0
and V8 objects. The ISOs used the existing initramfs with the rebuilt
kernel and `srvros.virtio=on srvros.exfat=clean`. The routing profile
adds the options in [the ISO helper](../tools/node_qemu_iso.py).
Run one harness at a time.

```sh
make -j1 build/userspace/cat.elf
make -j1 audit-node NODE_APP_FLAGS="--kvm --suite all --timeout 240 --cat build/userspace/cat.elf --compare docs/assets/evidence/node-m627/all.json --out build/node-linux/m628/replay"
python3 tools/node_qemu_iso.py build/node-linux/routing.iso --clean --routing
python3 tools/node_routing.py --kvm --iso build/node-linux/routing.iso
make -j2 test-net-lifetime test-net-worker test-net-datagram test-net-query
python3 -m unittest discover -s tools -p 'test_node*.py'
```

Use `--suite network` without comparison to run the 48 network files.
The other four packet tests and full host list follow the
[M62.7 instructions](node-mroute.md#reproduction).

The audit JSON records the ordinary ISO and binary hashes. These are
the SHA-256 digests of the additional boot profiles used for packet tests.

| Profile | SHA-256 |
| --- | --- |
| Static multicast router | `50de44db8c3e4f7a805972ca1239a051c928b8d1af7499462edd2cd77391058d` |
| Dynamic multicast router | `635b14e720461dd3a87360d2f405a0dd3359ad1d85ce345bf2f48f85e6bce844` |
| DHCP, routes and PIM | `ddba89f6cb53143fb810f091f2942dfac83df86f13c700636505bd971dfa7f9c` |
