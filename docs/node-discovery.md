# PIM bootstrap, DHCPv6 prefix delegation and Node clusters (M62.10)

See [M62.11](node-subnets.md) for additional delegated subnets, PIM
neighbor address handling and the expanded ordinary-user spawn policy.

This extends the [M62.9 static-RP profile](node-sparse-routing.md). The
new network features are opt-in. The Node executable, libuv and the
upstream test sources are unchanged.

## Results

The [QEMU audit](assets/evidence/node-m6210/all.json) passed all 180
selected upstream files, including the 169 previous passes. There were
no skips, failures or timeouts. The UID 1001 count rose from 65 to 77.
The four probes and five benchmark runs passed on the same 1 GiB,
single-vCPU guest. The ext2 workspace passed a read-only check after
unmount. All nine network scenarios, 23 host targets and ten Python
tests passed. The [packet evidence](#packet-evidence) records the
separate network boots.

## Using a delegated prefix

Use `srvros.pd=eth0` for an upstream eth0 and downstream eth1. Reverse
the roles with `srvros.pd=eth1`. The router needs both interfaces. It
can request an upstream IA_NA separately with `srvros.dhcp6=eth0` or
use SLAAC. The downstream global address slot belongs to delegation,
so the downstream link ignores incoming router advertisements and
does not request an IA_NA.

The [requesting router](../kernel/src/net_pd.inc) negotiates IA_PD
and IAPREFIX options with a separate transaction ID and lease timers.
It selects one canonical global or ULA prefix up to /64, assigns the
first /64 to the LAN and checks the router address ending in ::1 for
duplicates. Its router advertisements carry the remaining preferred
and valid lifetimes. The router lifetime is zero without a live upstream
default. A replacement, expiration or zero lifetime withdraws the old
advertisement and clears the LAN neighbor state. See the
[DHCPv6 specification](https://www.rfc-editor.org/rfc/rfc9915.html).

The forwarding path handles TCP, UDP and echo traffic between that
/64 and the upstream router. It checks the ingress prefix, decrements
the hop limit and preserves transport checksums. It caches 32 LAN
neighbors and can hold four inbound packets during neighbor discovery.
It does not allocate permanent socket keys for transit hosts. Other
subnets of a shorter delegation remain unused. The implementation
does not provide a DHCPv6 server, multi-LAN allocation or lease storage
across reboot.

## PIM sparse mode

Use `srvros.pim=sm` on participating routers. Without a static RP,
the [bootstrap code](../kernel/src/net_bsr.inc) learns RP sets from
PIM Bootstrap messages. A configured `srvros.rp4` or `srvros.rp6` takes
precedence for its family.

| Additional kernel argument | Role |
| --- | --- |
| `srvros.bsr=eth0` | Use the addresses on eth0 to stand for Bootstrap Router election. |
| `srvros.crp=eth1` | Advertise the eth1 addresses as candidate rendezvous points. |

Either role accepts eth0 or eth1. Both may run on the same router.
The elected BSR advertises RP sets on both links. A receiver checks
the upstream neighbor, BSR priority and address, stages fragments by
tag and prefix, and relays Bootstrap messages. It selects live RPs by
longest prefix, lowest RP priority, the PIM group hash and address.
The [PIM worker](../kernel/src/net_pim.inc) also handles LAN Prune Delay
and Address List Hello options. On a shared LAN it keeps forwarding
during the override interval. A fresh join cancels the pending prune.
Source-specific groups continue to bypass the RP.

The implementation follows the [PIM-SM](https://www.rfc-editor.org/rfc/rfc7761.html)
and [Bootstrap Router](https://www.rfc-editor.org/rfc/rfc5059.html)
protocols within the two-link SrvrOS network profile. It supports a
single non-scoped BSR zone per family, 24 RP records per family, eight
neighbors per link and family, and 64 trees. The data path forwards
unfragmented traffic including non-UDP IP payloads. It excludes
link-local control traffic, IPv4 options and IPv6 extension-header
chains. Multiple administrative zones, arbitrary topologies, independent
router implementations and complete RFC state-machine conformance have
not been qualified.

## Running a cluster as an ordinary user

The [syscall policy](../kernel/src/arch/x86_64/syscall.c) allows a
background POSIX child with inherited descriptors, close and dup2
actions, and no scope token, process group or foreground request.
The [process layer](../kernel/src/process.c) inherits the caller's
credentials, checks execute access and applies close-on-exec. Isolated
callers can use socket pairs, descriptor duplication and descriptor
passing. A parent can signal a live direct child with matching UID and
GID. The change leaves the desktop session policy, privileged-port
checks and route administration restrictions in place.

The [HTTP application](../tools/fixtures/node-audit/cluster.cjs) forks
two workers as UID and GID 1001. Each serves a shared loopback listener
and returns its PID and credentials. The primary verifies that six new
connections reach both workers and checks both exits after disconnect.
The [network manifest](../tools/fixtures/node-audit/network.txt) adds
eleven unmodified cluster tests and takes over the socket-constructor
test that required root in M62.9. This covers the inherited-descriptor
spawn path. General spawn actions that open paths, change directories
or manipulate a controlling terminal remain restricted.

## Reproduction

Use the [Linux build guide](node-port.md#linux-cli-bootstrap). The
base revisions were SrvrOS `cdac5cc1f`, SrvrPorts `6c122f6` and
Node 24.16.0 `c7d10158`. The tests used the local M62.10 kernel,
the existing initramfs and the M62.8 Node binary. The
[discovery harness](../tools/node_discovery.py) uses separate Q35 KVM
boots with 1536 MiB, two Ethernet socket pairs and a disposable exFAT
disk. Run one harness at a time.

```sh
make -j2 build/kernel/srvros.elf build/userspace/route.elf build/userspace/cat.elf build/node-linux/as-user
python3 tools/node_qemu_iso.py build/node-linux/delegate.iso --clean --delegate
python3 tools/node_discovery.py --kvm --iso build/node-linux/delegate.iso --delegate
python3 tools/node_qemu_iso.py build/node-linux/bootstrap.iso --clean --bootstrap
python3 tools/node_discovery.py --kvm --iso build/node-linux/bootstrap.iso --bootstrap
make -j2 test-net-lifetime test-syscall-io test-process-output
python3 -m unittest discover -s tools -p 'test_node*.py'
make -j1 audit-node NODE_APP_FLAGS="--kvm --suite all --timeout 240 --cat build/userspace/cat.elf --compare docs/assets/evidence/node-m629/all.json --out build/node-linux/m6210/replay"
```

The seven earlier packet scenarios use the
[M62.9 commands](node-sparse-routing.md#reproduction) and the previous
guides linked there. Use `--suite network` without comparison to run
only the 70-file network group.

## Packet evidence

The [delegation run](assets/evidence/node-m6210/delegate.txt) rejects a
malformed offer, accepts a /56, advertises the first /64, changes the
prefix at renewal, withdraws it at rebind and reacquires it. The peers
check the router's duplicate-address probe, both traffic directions
and inbound neighbor discovery. Node checks the assigned address
and mask. Both address families also elect the guest as BSR and
include its own RP in the resulting set.

The [bootstrap and cluster run](assets/evidence/node-m6210/bootstrap.txt)
delivers two RP candidates in separate fragments. It checks the relay
and candidate advertisement, then uses the preferred RP for actual
IPv4 and IPv6 joins and Registers. The peer also checks a timed prune,
a join override and multicast forwarding with experimental IP protocol
253. The HTTP cluster runs in the same guest after these checks.

The previous scenarios cover [remote](assets/evidence/node-m6210/sparse.txt)
and [local](assets/evidence/node-m6210/rp.txt) static RPs,
[DHCPv4 and PIM-SSM](assets/evidence/node-m6210/routing.txt),
[listener-driven forwarding](assets/evidence/node-m6210/dynamic.txt),
[static multicast forwarding](assets/evidence/node-m6210/router.txt),
[interface isolation](assets/evidence/node-m6210/current.txt) and
[IPv6 discovery](assets/evidence/node-m6210/wire.txt).

The audit JSON records the ordinary ISO, Node, launcher and fixture
hashes. The other profiles used these artifacts.

| Artifact | SHA-256 |
| --- | --- |
| Bootstrap ISO | `04c99993b92567cb7e7b4c94bef7c237de8eed4bf4960a399043c0c20871801c` |
| Delegation ISO | `80e71513328e7681a8c9f1e208125e00a3ddd4e218776eeb5e0b6d5bfa7ea293` |
| Remote RP ISO | `04c03a2e02409e70bb07f00f42221b5ba5baa7cecbf241d43c54906d8809c4a5` |
| Local RP ISO | `dc7c0f83f028ede938570b5fcd1aaa036e29781e0c23e735e8c8793887c6495c` |
| Routing ISO | `073c1931b61f5db616ba9fae45db8346c866272126d27fb9554e250248907c80` |
| Dynamic multicast ISO | `6e23ec782e12ec004e23318d61b1fcfe0dea3af7dbe4a69c4afa2dd26f221f03` |
| Static multicast ISO | `301ae1e78d2455c150729710f0118e156a28cda264669ebb1729c3cd2bb0896b` |
| Route utility | `1c36e8c04dd4fad2b251b3edee4d2a48008dcc27db09532d4c1442c80996aef5` |
