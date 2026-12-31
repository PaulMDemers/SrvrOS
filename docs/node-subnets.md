# Delegated subnets, PIM neighbors and unprivileged processes (M62.11)

This extends [M62.10](node-discovery.md) on the same SrvrPorts and
Node revisions. All upstream JavaScript files run unchanged.

## Results

The [QEMU audit](assets/evidence/node-m6211/all.json) passed 198 of
200 upstream files. All 180 previous passes held. Of 97 files run as
UID 1001, 95 passed. All 20 additions ran as that user. No files
skipped or timed out. The four probes, five benchmark runs, nine
network scenarios, 26 host targets and ten Python tests passed.
The ext2 workspace passed a read-only check after unmount.

Two new cases failed in both focused and combined runs.

- [spawn-typeerror](assets/evidence/node-m6211/test-child-process-spawn-typeerror.js.txt)
  launches many children before draining their streams. The guest
  returned `ENFILE` while spawning `ls`. The kernel has a fixed pool
  of 64 pipes and the SDK supports 128 native descriptors per process.
  The audit did not instrument which allocation exhausted first.
- [spawnsync-validation-errors](assets/evidence/node-m6211/test-child-process-spawnsync-validation-errors.js.txt)
  expects `ENOENT` for a missing executable with `detached: true`.
  The pinned libuv adapter returns `ENOTSUP` for detached children
  before looking up the command. Full session detachment remains open.

[M62.12](node-jobs.md) addresses both failures and adds shell job control.

## Delegation

For example, boot a two-interface router with
`srvros.pd=eth0 srvros.pd-subnet=7 srvros.pd-subnet=255`. The
[DHCPv6 client](../kernel/src/net_pd.inc) requests an IA_PD on eth0
and assigns /64s from the first usable IA_PREFIX to eth1. Use
`srvros.pd=eth1` to reverse the direction. Subnet zero is implicit.
The [boot parser](../kernel/src/net_routes.inc) accepts up to seven
additional distinct decimal IDs from 1 through 65535. An ID that
doesn't fit the delegation is skipped. For a /56, 255 fits and 256
doesn't. The client excludes /64s overlapping the connected WAN.

Each selected /64 gets a tentative ::1 address. The router probes
them independently, advertises the usable prefixes together and uses
the first usable address as the primary shown by Node. Duplicate
addresses stay out of the advertisement. A replacement lease withdraws
the old prefixes and clears pending traffic and learned neighbors.
The LAN shares a lease, lifetimes and one physical segment. This
doesn't provide VLAN isolation, multiple downstream links, multiple
IA_PD leases or persistent leases. See [DHCPv6](https://www.rfc-editor.org/rfc/rfc9915.html).

The [delegation replay](assets/evidence/node-m6211/delegate.txt)
checks duplicate and oversized IDs, a conflict on one router address,
renumbering, rebind, withdrawal and reacquisition. The peers check
echo replies, forwarding both ways on three subnets and inbound
neighbor discovery. A UID 1001 [Node application](../tools/fixtures/node-audit/routing.cjs)
exchanges UDP datagrams with hosts on subnets 7 and 255. The peer
checks the source address and checksum on each packet.

## PIM-SM

The [PIM worker](../kernel/src/net_pim.inc) tracks up to eight
secondary addresses per neighbor. Primary addresses take precedence
in reverse-path lookup. A validated Hello replaces the old list and
transfers aliases from their previous owner. A Hello without an
Address List clears the aliases. Delegated address changes trigger
an updated IPv6 Hello. A delayed LAN prune that expires without
interest sends a PruneEcho naming the local downstream address.
A Join during the delay cancels it. See [RFC 7761](https://www.rfc-editor.org/rfc/rfc7761.html).

The [bootstrap replay](assets/evidence/node-m6211/bootstrap.txt)
checks IPv4 and IPv6 Join overrides and PruneEcho. An IPv4 peer
advertises a route gateway as an alias, sends an invalid update,
withdraws the alias and restores it. The guest prunes and rejoins
using the peer's primary address. The delegation replay checks all
three IPv6 aliases. The optional `--decode` flag passes the PIM frames
consumed by the QEMU test peers to tcpdump offline. It decoded 35
bootstrap and three delegation frames. The peers are Python protocol
implementations on private socket pairs. Live interoperability with
an independent router daemon and full RFC conformance remain untested.

## Ordinary users

The [exec syscall](../kernel/src/arch/x86_64/syscall.c) admits ordered
open and chdir actions for background POSIX children inheriting files
without a new group, foreground request or scope token. The kernel
resolves paths and checks permissions under the inherited credentials.
The [cluster application](../tools/fixtures/node-audit/cluster.cjs)
checks relative and absolute child working directories, ignored stdio,
environment, ownership and an inaccessible directory before serving
HTTP with two workers. The [shell](../userspace/sh/sh.c) uses POSIX
spawn and child-only waits for non-interactive foreground commands
and pipelines under a nonzero UID. Pipeline ends close on exec after
redirection. Interactive job control and background jobs remain
outside this profile.

## Reproduction

Use the [Linux build guide](node-port.md#linux-cli-bootstrap) and
a matched checkout. This run used local M62.11 changes on SrvrOS
`f04821a42`, SrvrPorts `6c122f6`, SrvrApps `6815962`, SrvrUI
`2900146`, Node 24.16.0 `c7d10158`, the existing initramfs and the
M62.8 Node executable. Run each Q35 KVM harness separately. The
discovery profiles use 1536 MiB and disposable exFAT disks. The audit
uses one vCPU, 1024 MiB, exFAT and an ext2 workspace.

```sh
make -j2 build/kernel/srvros.elf build/userspace/{route,cat,sh,echo,ls,pwd}.elf build/node-linux/as-user
python3 tools/node_qemu_iso.py build/node-linux/delegate.iso --clean --delegate
python3 tools/node_discovery.py --kvm --iso build/node-linux/delegate.iso --delegate --decode
python3 tools/node_qemu_iso.py build/node-linux/bootstrap.iso --clean --bootstrap
python3 tools/node_discovery.py --kvm --iso build/node-linux/bootstrap.iso --bootstrap --decode
make -j2 test-net-lifetime test-syscall-io test-process-output test-shell-quoting test-sh-arithmetic test-sh-path
python3 -m unittest discover -s tools -p 'test_node*.py'
make -j1 audit-node NODE_APP_FLAGS="--kvm --suite all --timeout 240 --cat build/userspace/cat.elf --compare docs/assets/evidence/node-m6210/all.json --out build/node-linux/m6211/replay"
```

Use `--suite process` without comparison for the 20-file
[child process group](../tools/fixtures/node-audit/process.txt).
Comparison checks for lost passes. Inspect the totals for new failures.
The other seven scenarios use the [M62.9 commands](node-sparse-routing.md#reproduction)
and earlier guides linked there.

The [audit report](assets/evidence/node-m6211/all.json) records
checksums for the main ISO, Node, launcher, helpers and fixtures.
The following network boots used the same kernel.

| Evidence | ISO SHA-256 |
| --- | --- |
| [Delegation](assets/evidence/node-m6211/delegate.txt) | `310dd33785c1ad2fb3a9f4c71c185f96a6a62ef9c977ece3f5a9c59ac04f79bf` |
| [Bootstrap](assets/evidence/node-m6211/bootstrap.txt) | `c0c3bc9af6c8ea1eead7c715efe251e7a7ea456180985c247e799f762ab74c81` |
| [Remote RP](assets/evidence/node-m6211/sparse.txt) | `befbfc224eedff6d04858758e6d02af1a61d324313aad9e9b5875dc412308d90` |
| [Local RP](assets/evidence/node-m6211/rp.txt) | `f58930e0ca5cb0f7df3bf7e31f6dd341e4b43b0317ebf15fb5306cfb4e60d0a7` |
| [Routing](assets/evidence/node-m6211/routing.txt) | `7161fa73512154974d7eaa32906803c5697950a351b56c38c1fdaf1c45e6529e` |
| [Dynamic multicast](assets/evidence/node-m6211/dynamic.txt) | `f2cff4a012d899a47a69e95a102a18e44aa503126fe7df86e4fb28ad38ef38aa` |
| [Static multicast](assets/evidence/node-m6211/router.txt) | `3b8af24c3a871fdf7390bdafdac5034da2a154723061fa7939b0c80448e54c51` |

The [dual-link](assets/evidence/node-m6211/current.txt) and
[wire](assets/evidence/node-m6211/wire.txt) tests use the main ISO.
The route utility SHA-256 is
`1c36e8c04dd4fad2b251b3edee4d2a48008dcc27db09532d4c1442c80996aef5`.
