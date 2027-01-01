# Node.js routed networking audit (M62.4)

For the subsequent discovery, duplicate address and multicast work, see
[M62.5](node-multicast.md). The results below describe the M62.4 build.

The [M62.3 audit](node-ipv6.md) established loopback and link-local
IPv6. This milestone adds a default route, address and DNS configuration
from router advertisements, UDP multicast and network access as a regular
user. The [eight new upstream files](../tools/fixtures/node-audit/network.txt)
cover UDP addresses, default destinations, membership, multicast options
and promise-based lookup. The audit stages unchanged upstream files and
their original flags.

## QEMU results

The [final replay](assets/evidence/node-m624/all.json) passed **118 of 118**
selected upstream files with no skips, partial passes, failures or timeouts.
Fifteen ran as UID 1001, including all 14 files in the IPv6 and network
groups and the filesystem access test. The four probes, five benchmark
runs, read-only ext2 check and [Ethernet test](assets/evidence/node-m624/wire.txt)
also passed.

The [first run](assets/evidence/node-m624/first.json) passed 117 files.
Before bind, `setMulticastLoopback` on an unopened socket returned EINVAL.
The SDK now checks for a missing descriptor first and returns EBADF.
The [targeted retry](assets/evidence/node-m624/retest.json) and full
replay used the same corrected binaries.

## What the Ethernet test proves

The [guest](../tools/fixtures/node-audit/wire.cjs) runs Node as UID 1001
on a disposable managed disk. Its [Python peer](../tools/node_ipv6.py)
uses a private QEMU socket pair and independently checks Ethernet
destinations, IPv6 addresses, transport checksums and payloads.

1. Binding UDP port 53 must fail with EACCES. The process then serves
   HTTP on an ephemeral IPv6 loopback port and exchanges UDP on the link.
   The peer also checks ICMP echo and solicited neighbor discovery.
2. The guest joins ff02::1234 and exchanges a multicast datagram with
   the peer. The peer checks the group MAC and hop limit. After leave,
   it sends to the old group followed by a unicast control message.
   The guest must receive the control message next.
3. The peer advertises 2001:db8:1::/64 and fe80::2 as a recursive
   resolver. Node checks the new interface address. The SDK resolver
   discards a truncated reply and accepts an AAAA answer for
   service.example. Node's c-ares resolver separately queries a server
   at 2001:db8:2::99 using `resolve6`.
4. Node binds the advertised address locally, exchanges UDP with the
   off-link peer and makes an HTTP request. The peer verifies a TCP
   handshake, request, response acknowledgement and close. Packets carry
   the remote IPv6 destination and the router's Ethernet address. The
   guest also checks IPv4 multicast loopback.

The peer models the router and remote service on a single private link.
The evidence covers the guest's routing decisions and traffic on that
link. It does not measure public Internet reachability.

## Implementation boundaries

* [IPv6](../kernel/src/net_ipv6.inc) supports one Ethernet interface,
  one autonomous /64 with an EUI-64 address, one default router and
  one advertised DNS server. Lifetime checks use monotonic time.
  On-link neighbors use solicitation and advertisement. Global unicast
  and unique local destinations outside the on-link prefix use the
  router's MAC. Configuration depends on received advertisements.
  Router solicitation, duplicate address detection, multiple routers,
  preference and deprecation handling, fragmentation and path MTU
  discovery remain open. The managed network worker remains IPv4-only.
  The existing table holds 128 peer and group address IDs without eviction.
* [DNS](../shared/include/srvros/dns_wire.h) shares bounded question,
  owner, length, compression and CNAME checks for A and AAAA. The
  [SDK](../userspace/lib/src/posix_socket.c) uses the advertised resolver
  when available and the established IPv4 resolver otherwise. Explicit
  AF_INET6 lookup requests AAAA. Unspecified-family hostname lookup
  requests both families when an advertised prefix is active. It keeps
  at most one answer per family. The SDK exchange uses UDP. c-ares has
  separate resolver configuration.
* [UDP](../kernel/src/net.c) supports eight memberships per socket,
  IPv4 groups and link-local IPv6 groups, send hop limits, local
  loopback, Ethernet multicast mapping and receive filtering. This
  profile assumes a link that delivers multicast frames. IGMP and MLD
  reporting for snooping switches, source-specific filtering and
  multiple receivers sharing a port remain open.
* [Isolated processes](../kernel/src/arch/x86_64/syscall.c) can use
  TCP and UDP with ephemeral ports or binds from 1024 upward, read
  interface status, duplicate descriptors with close-on-exec, use
  non-console vector I/O and request up to 256 random bytes per call.
  The kernel still restricts interface administration, low ports and
  background spawn. The entropy-required path retains its flag checks.

## Reproduction

Use the [Linux build guide](node-port.md#linux-cli-bootstrap) and the
matched repositories. The build used SrvrOS `0548e9f86` and SrvrPorts
`93d0b2a` with local M62.4 changes. It rebuilt the kernel, SDK and
bundled libuv, then relinked Node 24.16.0 with existing Node and V8
objects. The Q35 KVM audit used a custom ISO with the updated kernel,
existing initramfs and `srvros.virtio=on srvros.exfat=clean`. The
report records the base revisions and hashes of the actual inputs.

```sh
make -j1 build/userspace/cat.elf
make -j1 audit-node NODE_APP_FLAGS="--kvm --suite all --timeout 240 --cat build/userspace/cat.elf --compare docs/assets/evidence/node-m623/all.json --out build/node-linux/m624/replay"
python3 tools/node_ipv6.py --kvm
python3 -m unittest discover -s tools -p 'test_node*.py'
```

Use `--suite network` or `--suite ipv6` without the comparison to run
individual groups. Both Python harnesses take `--iso` for a custom ISO.
The [M62.3 host targets](node-ipv6.md#reproduction) also exercise
route and resolver expiry, malformed DNS lengths, permissions and socket
regressions with the updated fixtures.
