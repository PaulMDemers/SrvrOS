# Node.js IPv6 and non-root audit (M62.3)

The [M62.2 sample](node-platform.md) had one partial datagram test and
one filesystem test skipped as root. M62.3 keeps the previous 104 files
and adds [six unmodified upstream files](../tools/fixtures/node-audit/ipv6.txt).
The new cases exercise IPv6 TCP, IPv6-only binds, scoped UDP, default
destinations and HTTP host handling. The sample is deliberately selective.

The [combined QEMU replay](assets/evidence/node-m623/all.json) passed
**110 of 110** files with no failures, skips, partial results or timeouts.
Both `test-fs-access.js` and `test-dgram-bind-default-address.js` ran in
full. The four probes, five benchmark runs, [Ethernet exchange](assets/evidence/node-m623/wire.txt)
and read-only ext2 check passed. Each benchmark reported IPv6 loopback
support. Median time to the ready marker was 7.92 seconds and median RSS
was 160.4 MiB.

## Network path

The [SDK](../userspace/lib/src/ipv6.inc) handles compressed literals,
IPv4-mapped addresses, numeric lookup, localhost, socket addresses and
interface scope. The bundled libuv adapter reports loopback and Ethernet
addresses. In the [kernel](../kernel/src/net_ipv6.inc), the Ethernet MAC
determines a link-local address. TCP and UDP reuse the existing transport
tables. They use IPv6 headers and pseudo-header checksums, including on
the local path. Wildcard listeners can receive IPv4 and IPv6, and
`IPV6_V6ONLY` restricts them to IPv6. The SDK preserves the reported address
length on a truncated receive. UDP queues hold 64 datagrams per socket
to accommodate bursts. This increases static kernel memory by roughly
700 KiB across eight sockets.

The [address ABI](../shared/include/srvros/ipv6.h) uses stable IDs in a
reserved part of 127/8 for existing 32-bit transport fields. The kernel
rejects 127/8 sources from Ethernet and the SDK rejects IPv4 literals in
the reserved range as socket endpoints. The table has 128 peer slots and
no eviction. One TCP listener owns each port. The current implementation
covers loopback and one directly attached fe80::/64 link in the ordinary
network stack. The managed network worker is excluded. Routed addresses,
router advertisements, DNS AAAA resolution, multicast membership,
extension headers, fragmentation and neighbor cache expiry are open work.
The UDP payload limit over this IPv6 path is 1,452 bytes.

The [Ethernet harness](../tools/node_ipv6.py) connects QEMU's e1000 to a
private socket pair. The [guest application](../tools/fixtures/node-audit/wire.cjs)
checks lookup and HTTP on ::1, then listens on UDP6. An independent
Python peer validates packet checksums, checks ICMPv6 echo, sends UDP,
answers a neighbor solicitation and verifies Node's reply. This exercises
UDP over the link and TCP locally. External TCP interoperability remains
untested.

## Process credentials

The dedicated audit ISO requests `srvros.exfat=clean` to use the existing
clean filesystem admission path on a disposable managed program disk.
Normal boot retains its original mount mode. The [launcher](../tools/fixtures/node-audit/as-user.c)
creates a private home and drops to UID and GID 1001 before exec. The
upstream access test and its common helpers run from the managed disk
with their original source and flags. Other upstream tests run as root.

The isolated syscall policy now admits runtime thread and signal operations,
polling, events, pipes, descriptor flags, directory path lookup, resource
queries and entropy requests up to 256 bytes. These allow libuv startup,
worker threads and temporary-directory cleanup. The [identity probe](../tools/fixtures/node-audit/identity.cjs)
checks worker credentials, random bytes, asynchronous file ownership and
I/O, denial of write access to the Node binary and denial of a priority
increase. Isolated processes still lack general network access, background
spawn and other privileged services. This does not establish non-root npm
or development server support.

## Reproduction

Follow the [Linux build guide](node-port.md#linux-cli-bootstrap) with
matched SrvrOS, SrvrPorts and Node sources. The evidence uses SrvrOS
`dad52009d` and SrvrPorts `607dbd8` with local M62.3 changes, Node 24.16.0,
a rebuilt kernel and SDK, existing initramfs, rebuilt bundled libuv and
a relink of existing Node and V8 objects. The report records base revisions
and binary and fixture hashes. The combined Q35 KVM guest has one vCPU
and 1 GiB of RAM. The independent Ethernet run uses 768 MiB.

```sh
make -j1 build/userspace/cat.elf
make -j1 audit-node NODE_APP_FLAGS="--kvm --suite all --timeout 240 --cat build/userspace/cat.elf --compare docs/assets/evidence/node-m622/all.json --out build/node-linux/m623/replay"
python3 tools/node_ipv6.py --kvm
python3 -m unittest discover -s tools -p 'test_node*.py'
make -j2 test-socket-calls test-tcp-accept test-socket-try-io test-event-adapters \
  test-net-lifetime test-net-transfer test-process-output test-posix-datagram \
  test-net-datagram test-net-query test-posix-udp-owner test-socket-aliases \
  test-directory-dispatch test-signal-experimental-admission test-syscall-io \
  test-dns-response test-net-tcp-try test-net-tcp-frontend test-net-tcp-frontend-sdk
```

Use `--suite identity` or `--suite ipv6` without the comparison for targeted
replays. When reusing a custom kernel ISO, pass the same `--iso` to both
Python harnesses. The standard runtime ISO lacks the audit mount option.
