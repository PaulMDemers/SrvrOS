# Node.js platform audit (M62.2)

The [combined QEMU run](assets/evidence/node-m622/all.json) covered **104
upstream files**. Of those, 102 passed, one ran only its IPv4 portion and
one skipped. There were no failures or timeouts. All 68 files from
[M62.1](node-scheduling.md) passed again. The [36 additional cases](../tools/fixtures/node-audit/platform.txt)
cover filesystem metadata, directories, vector I/O, process behavior,
cluster listeners and datagram sockets. This is a selected sample of
4,065 files in the pinned Node parallel directory. All three probes and
five benchmark samples passed. The guest synced and unmounted the volume
and the host read-only filesystem check passed.

## What failed and what changed

On the M62.1 image, [32 initial cases](assets/evidence/node-m622/before.json)
produced 29 passes, two failures and one skip. A [four-case follow-up](assets/evidence/node-m622/follow-up.json)
added three passes and one failure. The [targeted replay](assets/evidence/node-m622/retest.json)
and combined run used the updated kernel, SDK and bundled libuv. All three
previously failing files exited successfully with the upstream sources unchanged.

| Upstream file | Initial result | Resolution |
|---|---|---|
| `test-fs-utimes.js` | `lutimesSync` returned `ENOSYS` for a dangling link. | Enabled libuv’s Unix lutime path. The SDK now forwards `AT_SYMLINK_NOFOLLOW` to an operation that preserves the final path entry. The writable ext drivers import and persist link timestamps. |
| `test-net-bind-twice.js` | Two independent servers in one process could listen on the same loopback port. | POSIX listeners request a fresh endpoint and receive `EADDRINUSE` on conflict. The native same-owner sharing API remains available. |
| `test-dgram-bind-default-address.js` | The IPv4 wildcard bind reported the outgoing address `10.0.2.15`. | The SDK reports the bind address with the kernel-assigned port. The IPv4 callback passed. Upstream explicitly skipped UDP6. |

The [additional Node probe](../tools/fixtures/node-audit/platform.cjs)
checked both dangling and live symlinks, target content and timestamp
isolation, a wildcard UDP bind, rejection of a second wildcard TCP listen
and reuse after close. The [ext driver test](../tools/test_ext2_write.c)
checked a long symlink’s timestamps and the target’s unchanged mtime across
unmount and remount on ext2, ext3 and ext4 with 4 KiB blocks. The host
checks used disposable indexed images and read-only e2fsck. The broader
`make test-ext4-write` target includes these link checks.

## Limits and interpretation

- `test-fs-access.js` exits early as root. The audit has no non-root Node
  result. A separate unprivileged guest profile is needed to exercise it.
- `test-dgram-bind-default-address.js` schedules its IPv4 callback before
  emitting the UDP6 skip. The runner records this marker as `partial`
  only after a successful exit. A nonzero exit or TAP failure wins.
  Both full and partial coverage are protected by `--compare`.
- The [SDK profile](posix-supported-profile.md#filesystem-links) retains
  whole-second metadata and root-only timestamp updates. TCP bind conflicts
  surface at listen time. IPv6, UDP loopback and per-interface packet
  filtering remain outside these checks.

## Reproduction

The baseline was SrvrOS `c58fa56a1` and SrvrPorts `97532cd` with Node
`c7d10158bc31036de6783d66beaaaf551e3167aa` (24.16.0). Revision fields
identify the base commits. The final binaries include the local M62.2
changes. The incremental Linux build rebuilt the kernel and SDK, applied
the runtime patch to private source copies, rebuilt the bundled libuv
archive and relinked the existing Node and V8 objects. The Q35 KVM guest
used one vCPU, 1 GiB RAM, the updated kernel with the existing initramfs,
a disposable exFAT program disk and a fresh writable ext2 workspace.

Follow the [Linux build guide](node-port.md#linux-cli-bootstrap) with
matched sources. For the existing images, supply the ISO explicitly when
it differs from the default.

```sh
make -j1 build/userspace/cat.elf
make -j2 test-event-adapters test-net-lifetime test-process-output test-uv-bounds test-uv-lifetime
python3 -m unittest discover -s tools -p 'test_node*.py'
python3 tools/node_audit.py --iso build/node-linux/m622/current.iso --kvm \
  --suite all --timeout 240 --cat build/userspace/cat.elf \
  --compare docs/assets/evidence/node-m622/all.json --out build/node-linux/m622/replay
```

Use `make -j1 audit-node NODE_APP_FLAGS="--kvm --suite platform --timeout 240"`
to run the additional cases and their probe on the standard matched image.
For the three fixes alone, append the following to the platform suite’s
arguments. Selecting cases omits the independent probe.

```sh
--case test-fs-utimes.js --case test-net-bind-twice.js --case test-dgram-bind-default-address.js
```
