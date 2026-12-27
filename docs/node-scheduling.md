# Node.js scheduling and TCP listeners (M62.1)

**All 68 selected upstream files passed in one QEMU run**, including the
three failures from the [M62 audit](node-audit.md). The files were unchanged.
The sample covers 68 of 4,065 files in Node’s parallel directory. The
previously timed-out child process input test passed in 75.7 seconds with
SrvrOS cat installed and a 240-second deadline. All five benchmark samples
completed, followed by a clean read-only e2fsck. Median time to first user
code was 7.92 seconds in this combined run. The original M62 benchmark ran
in a separate guest, so the boot conditions differ.
The two OS tests exercise process priority. The third creates eight concurrent
TCP servers and checks Node's noDelay dispatch. That test does not measure
packet timing or establish Nagle behavior on the wire.

## Guest checks

The [machine-readable replay](assets/evidence/node-m621/all.json) includes
individual receipts, probe results, fixture digests, binary and ISO hashes.
The revision fields identify the starting commits. This run includes local
M62.1 changes on SrvrOS `6b998b9c1` and SrvrPorts `5b1d792` (port changes published in `97532cd`). Node remains at
`c7d10158bc31036de6783d66beaaaf551e3167aa` (24.16.0). The incremental build
reused the existing Node and V8 objects, rebuilt the kernel, SDK and bundled
libuv, and relinked the runtime. The boot ISO used the new kernel and existing
initramfs. The audit staged the updated Node and cat executables on exFAT.

The [scheduling probe](../tools/fixtures/node-audit/scheduling.cjs) ran on a
single Q35 KVM CPU with 1 GiB RAM. The child inherited nice +7. Its parent
changed the child's nice value to +19 and its own to −20. Both ran JavaScript
until the same eight-second deadline.

| Observation | Guest result |
|---|---|
| Online processors | 1, Intel Core i5-4260U, nominal 1400 MHz |
| Parent and child user CPU time | 5,547,879 µs and 1,951,705 µs |
| Runnable load before contention, 1 / 5 / 15 minutes | 0.998047 / 0.226000 / 0.076949 |
| Runnable load after contention, 1 / 5 / 15 minutes | 1.606030 / 0.382241 / 0.131315 |
| Loopback listeners | 32 live together, each returned its own payload to a sequential client |
| Wildcard listeners | 8 distinct ports and a successful listen after closing all 8 |

The load values include kernel threads and process startup. These are
snapshots of decaying averages, not steady-state measurements. The CPU
ratio is consistent with the 60 to 21 tick budgets over 20 full slices.
The [SDK profile](posix-supported-profile.md#process-priorities-and-cpu-accounting)
documents process permissions, clock units, speed fallback and limitations.

The guest resource test checked valid −1 returns, clamping and inheritance
through spawn and exec. The shell smoke test ran a command at nice +5.
Host scheduler tests cover all 40 nice settings and deterministic accounting
intervals. The process fixture checks rejection of an unprivileged priority
raise. The host network test opens all 128 kernel listener slots, checks exhaustion,
then closes and reuses a port and rejects its stale handle. The SDK socket
table and descriptor identity tracking now share a range within fd_set.
Applications still need native descriptors for listeners and accepted
connections. Neither the pending connection queue nor UDP capacity increased.

## Reproduction

Use a matched SrvrOS kernel, SDK and SrvrPorts tree. Follow the
[Linux build instructions](node-port.md#linux-cli-bootstrap). For a full
replay supply SrvrOS cat so the child process test can launch it. The audit
uses a fresh writable volume. Run the VM harnesses one at a time.

```sh
make -j2 test-io-scheduler test-process-output test-net-lifetime test-event-adapters
make -j2 test-uv-bounds test-uv-lifetime
make -j1 build/userspace/cat.elf
make -j1 audit-node NODE_APP_FLAGS="--kvm --suite all --timeout 240 --cat build/userspace/cat.elf --compare docs/assets/evidence/node-m621/all.json"
python3 -m unittest discover -s tools -p 'test_node*.py'
```

Use `--suite scheduling` alone for the contention and listener probe. For
the three original failures use the following on matched images.

```sh
python3 tools/node_audit.py --kvm --suite parallel --timeout 240 \
  --case test-os.js --case test-os-process-priority.js \
  --case test-net-connect-nodelay.js
```

For the SDK and shell checks use fresh system images containing the updated
threadstress, nice, shell and libuvdemo executables.

```sh
python3 tools/thread_smoke.py --test resource
python3 tools/posixutils_smoke.py --line-wait 3
python3 tools/libuv_smoke.py --line-wait 120
```
