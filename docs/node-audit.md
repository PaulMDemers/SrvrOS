# Node.js compatibility and performance baseline (M62)

For changes since this baseline, see the [M62.1 replay](node-scheduling.md).
The failures and limits below describe the original M62 image.
The [M62.2 audit](node-platform.md) adds a separate 36-file platform group
to the combined run. Use `--suite parallel` to keep the original selection.

This baseline qualifies the x64 SrvrOS bring-up profile with a selected
upstream test sample and application checks. Use the per-file results to
prioritize fixes. The sample is deliberately stratified by subsystem and
is not an estimate of the full upstream pass rate.

## Reproduction

From the matched SrvrOS checkout on Linux, follow the [build prerequisites](node-port.md#linux-cli-bootstrap)
and [testing guide](testing.md). Install QEMU, e2fsprogs and the usual
SrvrOS image tools. The sample uses the unmodified Node submodule, including
its test helpers and fixtures. No network download is needed during the audit.

```sh
make -j1 audit-node NODE_APP_FLAGS="--kvm --suite parallel --timeout 45"
make -j1 audit-node NODE_APP_FLAGS="--kvm --suite bench --timeout 120"
python3 -m unittest discover -s tools -p 'test_node*.py'
```

Use `python3 tools/node_audit.py --iso PATH --node PATH --kvm` for an existing
matched pair. Omit `--kvm` for emulation and increase the timeout accordingly.
Keep TCG measurements separate. The default suite runs the tests and all probe groups in one
invocation. Use the separate commands above for comparable boot conditions.
Each launch creates a disposable exFAT image with the supplied executable
and an ext2 volume for inputs and temporary files. The monitor mounts it
at `/vol`. Each case runs in a fresh process. The VM is reused until a
timeout, which discards that workspace and reboots for the next case.
A normal batch ends with sync, unmount and read-only e2fsck.

Results go to `build/node-linux/audit` or `--out PATH`. Keep the JSON and
individual serial logs together. An interrupted batch can be resumed with
the same arguments plus `--resume` after the previous VM has stopped.
The checkpoint verifies the revision IDs, fixture, kernel ISO and executable
hashes, VM settings and timeout. A resumed run starts a fresh VM.

The [case list](../tools/fixtures/node-audit/parallel.txt) names 68 of
4,065 `test-*.*js` files in the pinned Node `test/parallel` directory.
The runner supplies each file's declared CLI flags. It does not use Node's
Python test scheduler, upstream platform expectation files, sanitizer builds
or a Unix shell image. It classifies each file using the launched PID's exit
receipt and checks TAP failures and whole-file skips. A passing file can
contain skipped subtests. No other test directories, libuv or V8 conformance
suite counts are implied. Nonzero exits, missing commands, fixture problems
and timeouts need separate triage.

## Upstream results and triage

The [primary run](assets/evidence/node-m62/parallel.json) had **64 passes,
three failures, one timeout and no whole-file skips**. Another 3,997 files
in that directory were outside this sample. After isolating the timed-out
case, 65 distinct files have passing evidence and three platform failures
remain. Keep the original run and retests separate.

| Test file | Evidence | Classification |
|---|---|---|
| test-os.js | Line 89 reports uv_os_setpriority ENOTSUP | SDK priority API. Later assertions in this file were not reached. |
| test-os-process-priority.js | At line 127 the test reads 0 where it expects -20 | Same SDK priority limitation. |
| test-net-connect-nodelay.js | Listen on an ephemeral port returns EADDRINUSE at line 13 | The test starts eight servers. The kernel has four listener slots. The result cannot establish TCP_NODELAY behavior. |
| test-child-process-spawnsync-input.js | Timeout at 45 s. At 240 s the [minimal image](assets/evidence/node-m62/child-minimal.json) fails after 50 s at line 88 on cat. With [SrvrOS cat](assets/evidence/node-m62/child-installed.json), the same upstream file passes in 69 s. | Missing guest utility and too short a deadline for nested Node launches. |

The [isolated probe](assets/evidence/node-m62/limits.json) confirms
ENOENT for cat. With [cat installed](assets/evidence/node-m62/limits-installed.json)
the input is echoed byte for byte. Both runs created four distinct
listeners, failed on the fifth and successfully listened again after
closing them. No upstream assertion or platform expectation was changed.

To repeat the follow-ups after building the runtime, use distinct output
directories. For the corresponding minimal controls omit `--cat`.

```sh
make build/userspace/cat.elf
python3 tools/node_audit.py --kvm --suite limits --cat build/userspace/cat.elf --out build/node-linux/limits
python3 tools/node_audit.py --kvm --suite parallel --timeout 240 --case test-child-process-spawnsync-input.js --cat build/userspace/cat.elf --out build/node-linux/child
```

For subsequent benchmarking, set the same ISO and executable explicitly if
they are outside the default paths. The runner collects upstream failures
as data. Add `--compare docs/assets/evidence/node-m62/parallel.json` to a
full parallel run to fail on lost passes, including missing cases or skips.
The corrected child case has its own comparison file. A change in measured
time alone does not fail the comparison.

## Application checks

The following independent guest workflows used the same relinked executable
and kernel. Each uses its own disk layout and RAM settings. Do not mix their
timings or RSS values with the microbenchmarks.

| Harness | Result |
|---|---|
| [Runtime smoke](../tools/cxx_sdk_smoke.py) | Version, expression, intentional exception with exit 1, libuv startup and four concurrent workers passed. |
| [Application suite](../tools/node_linux_apps.py) | Controlled DNS success and NXDOMAIN, TCP, 160-item catalog, four HTTP requests, file notifications and persisted journal verified. |
| [C++ exceptions](../tools/node_exceptions.py) | SDK probes, two native workers, two rejected requests and a subsequent successful commit across two boots. Host SQLite verified three rows, 4,125 cents and integrity. |
| [WAL and memory](../tools/node_memory.py) | Two processes, 339,853,312 combined reported RSS bytes at the barrier. Host verified 2,048 sales, integrity and 64 totals from the compressed snapshot. |
| [TLS and npm](../tools/node_tls_apps.py) | Local authenticated package download and digest, HTTPS serving, offline npm metadata and entropy checks passed. |
| [Silver debug console](../tools/node_code_server.py) | Offline workspace install, TypeScript calculation 300 to 375, caught error, nested JavaScript weight 2 to 8, live HTTP 200 cost 29, original files and cleared debugger settings verified. |

Reproduce with the existing make targets `test-node-runtime`, `test-node-apps`,
`test-node-exceptions`, `test-node-memory`, `test-node-tls` and
`test-node-silver` using `NODE_APP_FLAGS="--kvm"`. Add `--debug-console`
to the Silver flags. The recorded run used a private copy of a previously
installed M36 workspace. This pass did not attempt a fresh public-registry
install, external browser run or physical hardware qualification.

A separate frontend check used the refreshed Silver image with a private
copy of the M36 suite disk, 2 GiB RAM, the existing
[`mounted`](../tools/node_react.py) helper and [npm launcher](../tools/node_vite.py).
`npm run build` passed in both `/vol/typed` and `/vol/react-app`. Vite 8.4.6
reported 22.07 s and 23.57 s respectively for its build phase, excluding
npm and compiler startup. After unmount and e2fsck, both dist/index.html files
contained script and asset references (454 and 459 bytes respectively).

## Inputs and provenance

- SrvrOS `cfb78741d9742474a48977599dd1b8d319f22304` plus the audit tooling.
  Last kernel change `2b315880c`. SrvrPorts `5b1d7929699bc7ddc8d7a240e4856f5ba7dd97a2`,
  upstream Node `c7d10158bc31036de6783d66beaaaf551e3167aa`. Full companion
  revisions and SHA-256 fingerprints are in the JSON records.
- Node v24.16.0, V8 13.6.233.17-node.49, bundled libuv 1.52.1.
  The supplied executable is 155,255,680 bytes after stripping.
- QEMU 10.2.1, Q35, KVM, Intel Core i5-4260U, one vCPU, 1,024 MiB,
  host CPU with RDRAND masked, VirtIO RNG and two VirtIO block disks.
- The measured ISO is the existing M58 kernel image with VirtIO enabled.
  The initial staged executable predated a libc allocator and exit-flush
  change. Its partial exploratory run is excluded. The measured executable
  was relinked using `make -j2 -o Makefile NODE_RUNTIME_RELINK=1 node-linux-image`
  with current SDK libraries and the existing Node/V8 objects. There were
  no SDK header or ports changes since those objects were built.
  This is an incremental build qualification. A separate clean build and
  a second independent machine are still needed for reproducibility claims.

## Performance

[Raw measurements, probes and artifact IDs](assets/evidence/node-m62/bench.json)
come from five fresh processes in a single VM. Include the first launch.
The [workload](../tools/fixtures/node-audit/bench.cjs) checks output before
reporting. All timings are milliseconds unless marked otherwise.

| Workload | Min | Median | Max |
|---|---:|---:|---:|
| Host sends command to first guest JS message | 7832 | 7926 | 8402 |
| Initial process RSS, MiB | 160.30 | 160.35 | 160.38 |
| Initial JS heap used, MiB | 3.83 | 3.84 | 3.85 |
| 100 JSON round trips of 1,000 objects | 2196 | 2223 | 2227 |
| 500 sequential setImmediate callbacks | 223 | 227 | 232 |
| 4 × 4 MiB SHA-256 using node:crypto | 312 | 313 | 392 |
| 4 MiB ext2 write with flush requested | 284 | 288 | 541 |
| 4 MiB cached read with byte comparison | 222 | 226 | 287 |
| SQLite in-memory transaction, 1,000 inserts and sum | 423 | 429 | 439 |
| Worker creation, one message and clean exit | 2759 | 2777 | 2801 |
| 25 sequential HTTP loopback requests, keep-alive agent | 731 | 747 | 890 |

Startup includes monitor dispatch, image loading, Node initialization and
serial delivery. Other timings use guest performance.now(). The SDK's RSS
adapter counts private mapped bytes. It does not measure proportional
shared-page cost. Initial RSS and heap were sampled after the first log.
A cached read is not disk throughput, and requesting a flush is not a power
loss test. The HTTP workload is a latency check, not a concurrency ceiling.
Use matched VM and build settings for comparisons. Five observations do
not support tail-latency claims or hard CI performance thresholds.

## Capability probes

All five guest processes agreed on the following observations.

| Probe | Observed | Interpretation |
|---|---|---|
| CPU inventory, concurrency, load | 0 CPUs, parallelism 1, load [0,0,0] | Inventory and load are placeholders. Avoid inferring idle state. |
| Interface enumeration and IPv6 loopback bind | IPv4 only, EAFNOSUPPORT | Parsing IPv6 literals does not establish IPv6 transport. |
| Process priority and detached spawn | 0, ENOTSUP | Foreground spawning and priority changes need distinct tests. |
| Repeated open of the same file | 110 additional descriptors then EMFILE | The 128-slot process table also serves Node's internal descriptors. |
| ext2 statfs | 4096-byte blocks | Verify other volumes independently. |
| Built-in SQLite and allowExtension | DatabaseSync present, ERR_LOAD_SQLITE_EXTENSION | Native Node addons and SQLite engine extension loading are separate facilities. |
| TypeScript feature | false | The separate native TypeScript compiler is required for the tested workflow. |
| ICU and Wasm | en, ja, fr, ar accepted, empty module valid | Capability checks only. |

## Workarounds and underlying gaps

This inventory separates observations from the source audit. The rightmost
column describes suggested follow-up tests. It does not imply the stated
limit was reached in this guest unless listed above or in the failure log.

| Layer and evidence | Current behavior and impact | Next test or retirement condition |
|---|---|---|
| [V8 build](../ports/srvros/node/v8/build.mk), [V8 graph](../ports/srvros/node/v8/graph.py), [Node graph](../ports/srvros/node/linux/runtime/graph.py) | Replace -O3 with -O0. No Node application snapshot or Node code cache. Maglev off. V8 has its own startup data. OpenSSL assembly disabled. | Vary one option at a time and compare startup, memory, worker and throughput distributions. Retest conformance before changing defaults. |
| [Node runtime patch](../ports/srvros/node/linux/runtime/runtime.patch) and [address layout](../kernel/src/process.c) | Isolate budget uses a third of available memory capped by a 1.5 GiB mmap window, with a 16 MiB floor. This heuristic cannot predict concurrent workers or account for fragmentation. | Track reservation failures and memory pressure during large builds. Move platform limits behind an SDK query. |
| [libuv platform](../ports/srvros/node/linux/runtime/platform.c) | RSS is private mapped bytes. CPU inventory returns ENOSYS, load averages are zero and process title changes affect argv only. | Implement SDK CPU, load and memory accounting. Compare Node metrics to the same kernel samples during a multi-process workload. |
| [Priority API](../userspace/lib/src/posix_resource.c), [spawn](../ports/srvros/node/linux/runtime/spawn.c) | Priority limited to zero. Ordered spawn actions avoid fork in a threaded parent. Detached and UID/GID changes rejected. | Implement real scheduling and session semantics before enabling those flags. Verify child cleanup, job control and resource limits. |
| [Network stack](../kernel/src/net.c), [socket adapter](../userspace/lib/src/posix_socket.c) | Four listeners, 128 TCP connection slots and eight UDP sockets. Eight libc pseudo-socket slots are separate from native descriptors. Unscoped listener errors collapse to EADDRINUSE. Interface reporting assumes one IPv4 link and /24. | Preserve exhaustion errors, grow listener and socket tables, test simultaneous ephemeral listeners, then exercise IPv6, multicast and interface changes. |
| [Descriptor ABI](../shared/include/srvros/path_limits.h), [poll](../userspace/lib/src/posix_poll.c), [epoll](../userspace/lib/src/posix_node_compat.c) | SRV_OPEN_MAX 128. Legacy poll and epoll have 64-interest limits. Node's [native event backend](../ports/srvros/node/linux/runtime/events.c) is distinct. | Measure capacity with simultaneous installs, language servers and worker pools. Retest close/reuse and cancellation as tables grow. |
| [SQLite integration](../ports/srvros/node/linux/runtime/graph.py) | SrvrOS VFS, memory temp store, omitted shared cache, SQL math and RBU build switches removed. Built-in extension loading is explicitly disabled. | Test each optional feature against the VFS, loader and isolation model. Keep extension policy explicit. |
| [SDK crypto and WASI adaptations](../ports/srvros/node/linux/runtime/runtime.patch) | Platform RNG and socket paths, explicit failure on seed error, unsupported WASI sync flags and multicast interface selection. | Test missing entropy, interrupted I/O, descriptor durability and datagram behavior under the corresponding guest configurations. |
| [npm staging](../ports/srvros/node/linux/runtime/npm/stage.py) | npm is staged separately. Default maxsockets=2, four parallel extractions and modified Arborist resolution. Comments attribute these to cold TLS resets and file-table pressure. | Sweep concurrency on a controlled registry while measuring sockets, file descriptors, errors and peak RSS before relaxing the defaults. |
| [Native package selection](../ports/srvros/node/linux/runtime/npm/native.cjs), [supported releases](../ports/srvros/node/linux/runtime/npm/providers.json) | Integrity-pinned SrvrOS artifacts and loader edits for selected esbuild, Rollup, Rolldown, Lightning CSS, TypeScript, Oxlint and tsgolint versions. Arbitrary npm binaries are not portable. | Qualify new versions from an empty cache, exercise mismatched versions, and replace edits with published platform packages as available. |
| [Silver staging](../tools/node_code.py) and [Git credentials](node-port.md#authenticated-https-and-branch-publication-m58) | Prepared workspace and tools, fixed paths and optional separate credential disk. Project processes can read the credential mount. Browser checks rely on Linux. | Separate installed apps from mutable workspaces. Test clean installs and isolated credential access before accepting untrusted project code. |

## What to fix first

1. Preserve accurate network error codes and support multiple simultaneous
   listeners. Add the upstream nodelay test to the network regression run.
2. Define priority and scheduling semantics, then implement API support
   end to end. Do not make the tests pass by returning invented priorities.
3. Benchmark optimized builds, startup data and loader I/O independently.
   The current timings alone do not establish which change saves the most.
4. Revisit descriptor and connection budgets before lifting npm concurrency
   controls. Include a clean frontend install and concurrent tools.
5. Expand coverage to the remaining upstream directories, including compiled
   addon tests, test-runner, ESM and sequential cases. Track the bundled
   libuv and V8 suites separately. Use capability checks and explicit skips.
