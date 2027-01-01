# SrvrOS Node.js and Srvr Code roadmap after M61

This backlog proposes future work. The starting
point is M60 commit `a76ebc192` plus the local M61 console. The milestones
below are proposals. Only the first sequence has numbers. Each later
table reads left to right within a row. Different rows can progress
independently when their prerequisites are met.

## Where we stand

The [port log](node-port.md) records Linux cross-builds, guest V8 and Node,
npm registry installs and workspaces, native addons, multiprocess SQLite,
watching, shared executable pages, native frontend tooling, Silver editing,
Git and debugging. These are meaningful end-to-end examples. They establish
specific configurations, versions and workloads. They do not establish
upstream conformance, universal package support or production readiness.

**Confirmed constraints at this checkout**

- The [Silver launcher](node-port.md#silver-desktop-and-project-tabs-m38)
  expects a prepared volume, workspace configuration and tools in known
  locations. The [image recipe](../userspace/code/build.mk) and
  [test runner](../tools/node_code.py) do substantial setup outside the guest.
- The [editor](../userspace/code/code.mjs) has simple completion, a single-edit
  lint fix, limited input and literal search. The [project scanner](../userspace/code/project.mjs)
  bounds results and file size. The [terminal](node-port.md#integrated-terminal-npm-and-workspace-search-m39)
  supports one shell and one npm task. Vue support has specific
  [language-service limits](node-port.md#web-language-support-in-srvr-code-m41).
- The [debugger](../userspace/code/debug.mjs) targets selected mapped
  frames. Console history lives in each thread until disconnect. Completion
  follows simple paths to own data properties. Object expansion is bounded.
  The [remote map reader](node-port.md#incremental-builds-watch-debugging-and-remote-maps-m46)
  has size, source-count and origin limits. Browser tests use a Linux browser.
- The [Git transport](node-port.md#authenticated-https-and-branch-publication-m58)
  has a 16 MiB push request ceiling. The optional credential volume is
  readable by other guest processes. Keep using isolated guests and disposable
  credentials until there is process isolation and mediated credential access.
- Node's [bundled libuv adapter](../ports/srvros/node/linux/runtime/platform.c)
  reports [scheduler CPU and load statistics](node-scheduling.md) and IPv4 and IPv6
  addresses on loopback and Ethernet. SMP accounting and separate interrupt timing remain open.
  Its [spawn adapter](../ports/srvros/node/linux/runtime/spawn.c) rejects
  detached and UID/GID-changing launches. The [runtime patch](../ports/srvros/node/linux/runtime/runtime.patch)
  retains restrictions on WASI sync flags.
  The [V8 manifest](../ports/srvros/node/PORT.md) describes a bring-up profile
  with incomplete native diagnostics. Check the generated build flags too.
- The [POSIX profile](posix-supported-profile.md), [libuv history](libuv-port.md)
  and [browser notes](browser-port.md) cover different revisions and
  configurations. Reprobe old limits on the matched kernel, SDK and ports.
  In particular, historical claims about missing dynamic loading, mapping,
  signals or descriptor ceilings cannot be applied wholesale to today's image.

Everything else below is a target to implement **or qualify**. Start with
a reproducer. If a capability already works, keep the regression test and
advance. Package examples are candidates for qualification.

## Recommended next milestones

| Proposal | Deliverable | Exit test |
|---|---|---|
| M62 | Record the matched build, upstream test baseline, package support matrix and known failures. Separate host, guest and physical evidence. | Rebuild from clean pins. Run M59–61 plus representative npm, native addon, SQLite and frontend suites. Publish machine-readable results and reproduction commands. |
| [M62.1](node-scheduling.md) | Implement process priorities, CPU enumeration, load accounting and larger TCP listener tables. | Replay the upstream sample, exercise a pair of competing Node processes and serve requests on 32 simultaneous listeners. |
| [M62.2](node-platform.md) | Expand filesystem, process and network coverage and resolve platform failures. | Replay the combined sample, verify independent binds and check link timestamps across remount. |
| [M62.3](node-ipv6.md) | Add IPv6 loopback and link-local sockets and run Node without root. | Replay the combined sample, check Ethernet with an independent peer and verify access control as UID 1001. |
| [M62.4](node-routing.md) | Add a default IPv6 route, DNS AAAA and multicast. | Check non-root Node over private Ethernet, eight new upstream cases and the combined audit. |
| [M62.5](node-multicast.md) | Solicit routers, check tentative addresses and report multicast memberships. | Verify address conflicts, source filtering, reports and ten more UDP tests in QEMU. |
| [M62.6](node-interfaces.md) | Use two IPv6 interfaces, route multicast and handle source queries. | Verify both forwarding modes with independent Ethernet peers and expand the upstream UDP sample. |
| [M62.7](node-mroute.md) | Extend IPv4 and DNS to eth1 and route multicast using listener reports. | Check scoped lookups, HTTP and membership changes across private QEMU links. |
| [M62.8](node-routing-control.md) | Acquire independent IPv4 leases, configure IPv4/IPv6 routes and exchange PIM-SSM control packets. | Check lease renewal and rebinding, route precedence, multicast trees and querier takeover. |
| [M62.9](node-sparse-routing.md) | Lease IPv6 addresses, change live routes and run PIM-SM with static rendezvous points. | Check local and remote RP operation and Node DNS and UDP over leased links in QEMU. |
| [M62.10](node-discovery.md) | Delegate IPv6 prefixes, discover rendezvous points and run unprivileged clusters. | Check renumbering, bootstrap relay, multicast forwarding, shared HTTP listeners and worker lifecycle in QEMU. |
| [M62.11](node-subnets.md) | Advertise multiple delegated subnets, track PIM neighbor addresses and support unprivileged child processes. | Check DAD conflicts, PruneEcho, UDP source selection, shell pipelines and upstream process tests. |
| [M62.12](node-jobs.md) | Allocate pipe storage on demand, expand descriptor capacity and support detached sessions and shell jobs. | Repeat the two failed child process cases, stress pipe reuse and drive a shell over a PTY. |
| [M62.13](node-terminal.md) | Allocate regular-file descriptions on demand and report job continuations. | Verify terminal signals, foreground handoff, descriptor exhaustion and 20 more upstream filesystem cases. |
| M63 | Install Code, Node, npm, Git, helpers and licenses as versioned applications. Separate immutable tools from user state. | Launch from Silver on a blank writable disk with no prepared project or trace configuration. Run node, npm and Git and reopen after reboot. |
| M64 | Welcome screen, File Manager handoff, open folder, new workspace, recent projects, project-local tools and safe mode. | Open unrelated folders, including one without package.json. Decline trust and verify no project code or tools execute. |
| M65 | Guest-native clone, create, install, select toolchain and run workflows with progress and cancellation. | From a blank disk, clone a public repo and scaffold a second app. Interrupt and retry installation. Build both without a host-populated dependency cache. |
| M66 | Selection, clipboard, file operations, keyboard navigation, encoding and save correctness. | Edit across apps and files, preserve CRLF and permissions, handle external changes and refuse unsafe overwrites. |
| M67 | Recoverable editor sessions, dirty buffers, save-all, local history and explicit restore. | Terminate Code during edits and during save. Recover drafts without overwriting newer disk content or restoring secrets. |
| M68 | Quick open, definitions, references, symbols, breadcrumbs and navigation history. | Follow a TS import across workspace packages and back, including unsaved buffers and duplicate basenames. |
| M69 | Versioned workspace edits with preview, conflict checks, undo and recovery. | Rename an exported symbol across open and closed files. Interrupt apply, introduce a concurrent edit and verify recovery. |
| M70 | Refactors, organize imports, format, snippets, signature help and fix-all built on M69. | Preview and apply a multi-file change, type-check, test, build and undo it. |
| M71 | Multiple terminals, task dependencies, cancellation, diagnostics and background readiness. | Run Vite, type checking and a test watcher together. Stop one and close the workspace without leaked descendants. |
| M72 | Test explorer, Node test runner, result navigation and debug-one-test. | Discover, fail, debug, fix and rerun a TypeScript workspace test. |
| M73 | Saved launch profiles, environment handling, argument lists, prelaunch tasks and restart. | Launch from a config with a project-reference build. Fail the build, fix it and restart without stale code. |
| M74 | Concurrent debug sessions, child process attachment and combined client/server launches. | Follow a request from browser to API to worker, stop one target and verify the others remain usable. |
| M75 | Integrated developer preview release. | On a clean installation, clone or create, install, edit, refactor, test, debug, commit, reboot, reopen and rebuild with no host-side project preparation. |

Run the platform and runtime work below alongside this sequence. A passing
M75 qualifies a developer preview on trusted projects. Production services
and untrusted projects each need their own acceptance criteria.

## Srvr Code beyond the first release

| Area | First step | Second | Third | Fourth |
|---|---|---|---|---|
| Desktop | Open files and folders from Silver | File associations, URLs and drag/drop | Multiple windows and workspace switching | Restore layouts across desktop sessions |
| Project tree | Create, rename, copy, move and delete with confirmation | Trash, restore, permissions and link handling | Multi-root workspaces and exclusions | Language-aware moves, import updates and Git coordination |
| Text engine | Reliable ranges, Unicode boundaries, selection and clipboard | Indent, comment, pair insertion, line moves and folding | Multiple cursors, rectangular selection and macros | Incremental text storage and viewport rendering for large files |
| Layout | Resizable panes, pinned and preview tabs | Split editors, synchronized views and tab groups | Detachable panels and saved layouts | Keyboard-only navigation, focus indicators and accessibility integration |
| Search | Case, word, regex, globs and ignore rules | Replace with preview and capture groups | Atomic or recoverable multi-file apply | Incremental indexes, cancellation and large-repo budgets |
| Preferences | Command palette and discoverable shortcuts | Keymap, font, theme and editor settings | User, workspace and language overrides | Portable profiles with sensitive values excluded |
| Language services | Capability negotiation, cancellation and server restart | Definitions, type definitions, references, outline and symbols | Inlay hints, semantic tokens, signatures and call hierarchy | Per-root project selection, memory budgets and stale-index recovery |
| Completion | Correct replacement ranges and additional edits | Snippets, placeholders and imports | Ranking, documentation and resolve-on-demand | Shared completion UI for languages, terminal and debugger |
| Web | CSS/HTML navigation and local JSON schemas | Vue project typing and template diagnostics | Preprocessors, JSX/TSX transforms and original Vue breakpoints | Validate additional frameworks and SSR hydration projects |
| Native languages | General language-server configuration | C/C++ with compile databases and SDK paths | Rust, Go, Python and shell tooling as runtimes become available | Build and debug mixed Node/addon projects using the same workspace |
| Terminal | Color, selection, paste, scrollback and links | Multiple sessions, split views and process control | Shell integration, cwd tracking and command status | Restore session metadata, reconnect to supervised jobs |
| Tasks | Standard build/test/lint tasks and package selection | Dependency graphs, readiness and problem matchers | Watch, debounce and impacted-package execution | Reproducible CI task export and timing reports |
| Testing | Node test discovery and structured results | Vitest and Jest adapters with watch and snapshots | Coverage overlays, branch coverage and debug failures | Browser integration, flaky-test history and CI artifacts |
| Extensions | Document stable commands, events and workspace edits | Separate extension host and versioned API | Permission prompts, quotas, cancellation and crash isolation | Signed packages, update rollback and compatibility tests |

## Debugger and diagnostics

| Area | First step | Second | Third | Fourth |
|---|---|---|---|---|
| Console | Multiline input, wrapping, searchable history and expandable results | Structured console output, timestamps, levels, links and target filters | Async evaluation, cancellation and explicit policy for mutating commands | Optional private history, redaction and replayable diagnostic sessions |
| Completion | Share completion with watches, conditions and V edits | Bracket keys, optional chaining, safe prototype inspection and types | Runtime and language-server suggestions with scope precedence | Lazy resolution across large objects and remote sessions |
| Variables | Page and search beyond current field limits | Map, Set, typed arrays, buffers, dates, errors and cycles | Pin, compare stops and inspect memory windows | Custom formatters with opt-in execution and resource limits |
| Stepping | Run to cursor, restart and skip library code | Async stack chains, promises and exception causes | Smart stepping through transpiled code and generated helpers | Coordinate stops across workers, subprocesses and browser targets |
| Breakpoints | Function and temporary breakpoints, groups and import/export | Pending bindings, inline locations and hit predicates | Async, event and request breakpoints where targets support them | Investigate data breakpoints and replay only where runtime support exists |
| Source maps | Indexed maps, source roots and URL handling | Chained transforms, bundler paths and remote/local mappings | HMR rebinding, stale-build detection and source provenance | Large map streaming, cache invalidation and generated/original comparison |
| Remote debugging | Endpoint discovery and explicit target identity | Authenticated transport, disconnect recovery and session expiry | Remote source synchronization with change detection | Remote development agent for files, tools, terminal and debug |
| Profiling | CPU profiles, event-loop delay and GC statistics | Heap snapshots, allocation sampling and retained paths | Timeline linking HTTP, async tasks, workers and native activity | Baseline comparisons, leak tests and regression thresholds |
| Native debugging | Symbols, build IDs, loaded libraries and reliable stacks | Crash reports and core-file inspection | Native debugger backend and debug adapter support | Mixed C++, Rust, JavaScript and addon stacks |

## Version control, collaboration and delivery

| Area | First step | Second | Third | Fourth |
|---|---|---|---|---|
| Daily Git | Clone, initialize, configure author and upstream | Tracking branches, divergence, tags and remote management | Worktrees, submodules and sparse checkout | Large monorepo refresh and partial clone qualification |
| Review | Inline changes, blame and compare revisions | Line staging, restore and richer rename/binary handling | Three-way directory, delete/modify and rename conflicts | Recovery UI for interrupted operations and reflog-based restore |
| Transport | Replace bounded push buffering with streaming and progress | Cancellation, retry classification and large pack tests | SSH transport and host identity management | Scoped credentials, signing and key-agent integration |
| Collaboration | Provider-independent issue and review links | Authenticated review lists and local checkout | Diff comments, CI results and review updates | Approved merge, release and deployment workflows |
| Delivery | Build artifacts, manifests and checksums | Reproducible packages and release channels | Staged updates and rollback | Automated clean install, upgrade and downgrade qualification |

## Node.js, V8 and the package ecosystem

| Area | First step | Second | Third | Fourth |
|---|---|---|---|---|
| Conformance | Run upstream Node, bundled libuv and selected V8 tests against the guest binary | Classify missing facilities, harness assumptions, timeouts and regressions | Burn down failures by subsystem with focused tests | Track passing, failing, skipped and unrun cases for every release |
| Build | Capture compiler, target flags, pins, patches and generated inputs | Optimized release and symbols profiles alongside debug builds | Reproducible clean builds, incremental rebuild checks and build caches | Routine Node, V8, OpenSSL, ICU, npm and SDK upgrade rehearsals |
| V8 | Measure startup, busy throughput, heap and GC pauses | Audit JIT tiers, executable memory lifecycle and snapshot compatibility | Qualify startup snapshots, code cache and optional optimizations | Compare against matched Linux workloads and set regression budgets |
| Runtime APIs | Probe process, os, performance, timers, streams, buffers and errors | Correct CPU, load, resource, timezone and memory reporting | Validate diagnostics channels, async context, cancellation and reports | Publish versioned compatibility and expected platform differences |
| Modules | Exercise CJS, ESM, exports, imports and workspace links | Loader hooks, package conditions and TypeScript execution | Source maps, compile caches and watch invalidation | Bundled apps, single executable experiments and relocatable installs |
| Processes | Test spawn, exec, pipes, exit status, environment and stdio | Process groups, detached children and termination cleanup | Child IPC, handle transfer and cluster workloads | Graceful rolling restart under load with no lost or orphaned work |
| Workers | Stress worker lifecycle, MessagePort, transfer and shared buffers | Cancellation, resource limits, atomics and thread-local cleanup | Concurrent addon use and pool scheduling | Multi-core scalability, saturation and sustained memory tests |
| HTTP | Exercise fetch, streams, proxies, uploads and aborts | Keep-alive, upgrades, WebSockets, SSE and backpressure | HTTP/2, TLS negotiation and graceful drain | Long-running API, reverse proxy and streaming benchmarks |
| DNS and TLS | Compare lookup and resolver behavior, records, errors and timeouts | Dual-stack selection, certificate paths, system roots and clock handling | Client certificates, trust updates, local development certificates and proxies | Repeatable interoperability suites and certificate lifecycle tests |
| Crypto and Wasm | Run upstream crypto, WebCrypto, entropy and Wasm tests | Fill supported provider, worker and WASI descriptor gaps | Qualify streaming compilation, memory growth, threads and native fallbacks | Exercise real Wasm packages and document unsupported capabilities |
| npm | Test public, offline, cached and lockfile-free installs across fresh disks | ci, prune, dedupe, peer dependencies, overrides, lifecycle cancellation and recovery | Private registries, proxies, scoped auth, cache integrity and publishing to a test registry | Large workspace installs under disk pressure and interrupted upgrades |
| Package platforms | Inventory loader patches, optional dependencies and platform overrides | Provide consistent SrvrOS package selection and ABI metadata | Publish reproducible native artifact recipes and test fallback behavior | Reduce project-specific package rewrites through upstream integration |
| Package managers | Verify pinned tool bootstrap and project version selection | pnpm store, links and workspace filters | Yarn workspaces, Plug'n'Play and loader hooks | Nx or Turborepo task graphs, daemons and cache validation |
| Native addons | Inventory Node-API, direct V8, symbols and ABI compatibility | Generalize node-gyp, Python, make, CMake, pkg-config and toolchain discovery | C++, Rust, Go and mixed dependencies built in the guest | Versioned prebuilds, worker teardown, rebuilds across Node upgrades |
| Databases | Retest built-in SQLite and better-sqlite3 across filesystems | Migrations, backup, crash recovery and long concurrent transactions | PostgreSQL, MySQL and Redis clients against controlled services | ORM engines, migrations and sustained transactional application tests |
| Frameworks | Express or Fastify API, React, Vue and TypeScript workspaces | SSR, file routing and server/client builds with Next, Nuxt or SvelteKit | Native compiler dependencies, image tooling and ORM integration | Full-stack monorepo with tests, authentication, storage and deployment |
| Self-hosting | Separate host-only tools from guest build requirements | Rebuild representative native plugins without staged host outputs | Bootstrap SDK tools, generators, compilers and build systems in SrvrOS | Build and test Node and Code from source entirely in the guest |

## SrvrOS and SDK foundations

| Area | First step | Second | Third | Fourth |
|---|---|---|---|---|
| ABI | Probe actual libc, kernel, libuv and toolchain limits | Fix misleading success, error mapping and feature detection | Consolidate reusable platform fixes in SDK libraries | Version and test ABI compatibility across OS updates |
| Descriptors and events | Measure process, socket, PTY, queue and watch limits | Grow tables and queues safely with memory accounting | Improve readiness fairness, wakeups, cancellation and close races | Stress thousands of idle and active connections plus builds and watchers |
| Process semantics | Audit signals, groups, sessions, wait and interrupted syscalls | Reliable Ctrl C, job control, process trees and terminal ownership | Resource control, handle inheritance and service supervision | Shutdown, restart and child reaping under resource exhaustion |
| Scheduling | Measure worker contention, timer jitter and CPU accounting | Improve wakeup latency and fairness under load | Validate SMP locks, affinity and per-core scaling where available | Concurrent compilers, database traffic and responsive desktop tests |
| Memory | Account for private, shared, cached and executable pages | Reduce loader copies, page executables where appropriate and improve reclaim | Memory pressure notifications, predictable allocation failure and limits | Long soaks, low-memory recovery and workload isolation |
| Storage | Compare ext2, exFAT and installed-volume behavior for links, locks and metadata | Durable rename, directory sync, permissions, sparse files and large trees | Interrupted writes, full disks, cache eviction and recovery testing | Consistent install, Git checkout and database durability on real hardware |
| Mapping and locking | Probe shared anonymous mappings, file truncation and lock lifetimes | Address cross-process visibility, partial mappings and invalidation | Exercise competing readers, writers and process exits | Stress databases, caches and browser IPC beyond physical RAM |
| Watching | Validate recursive trees, rename pairs, links and overflow delivery | Recovery scans, deduplication and backpressure | Shared subscriptions across editor, bundler and language servers | Large checkouts, branch switches and install storms without missed edits |
| Networking | Audit TCP, UDP, Unix sockets, options and address enumeration | IPv6, DNS integration, multicast and local socket semantics | Interface changes, reconnect, flow control and transfer of handles | Dual-stack, offline transitions and sustained concurrent workloads |
| C/C++ SDK | Audit headers, locale, time, threading, exceptions and loader edge cases | Resolve missing runtime exports, TLS teardown and symbol visibility | Standard build discovery, shared dependency packages and debugging symbols | ABI stability and downstream native-package regression farm |
| Time and reliability | Verify wall and monotonic clocks, timezone and resume behavior | Clock synchronization, trust store maintenance and entropy readiness | Sleep, wake, network changes and interrupted installs | Reboot and recovery testing on supported machines |
| Isolation | Establish user/process identity and enforce file and IPC permissions | Isolate project code, package scripts, debug targets and extensions | Broker credentials and scope access to approved operations | Validate revocation, workspace switching and absence of secrets in logs or images |
| Service operation | Package a Node application with explicit paths and configuration | Supervision, health checks, logs, restart policy and limits | Startup at boot, graceful stop, backup and restore | Upgrade under traffic, rollback and operational runbooks |
| Browser | Requalify current native browser engine and networking | Stable Silver navigation, rendering, storage and input | Modern JavaScript, Vite modules, WebSockets, HMR and debugging protocol | Entire frontend edit, preview and debug cycle inside SrvrOS |
| Hardware and portability | Repeat VM workloads on one supported physical machine | Storage, networking, display, input, thermals and power transitions | Repeat across hardware and RAM tiers | Consider another architecture only after SDK, V8 and addon toolchains are ready |

## Cross-cutting work and completion criteria

1. **Make progress measurable.** Record OS, SDK, ports, toolchain, image,
   package versions, guest RAM, vCPUs and acceleration. Track cold and warm
   launch, install, build, HMR, diagnostic and debugger latency, idle CPU,
   memory peaks, page cache, descriptors, watch counts and leaked processes.
   Establish baselines before choosing thresholds.
2. **Keep two dependency lanes.** Use pinned offline fixtures for deterministic
   regressions and a separate fresh public-registry lane for drift. Include
   clean, upgraded and reopened workspaces. Retain failed logs and sanitized
   screenshots. Never count a skipped dependency as a passing test.
3. **Retire workarounds deliberately.** Inventory each patch, shim, package
   substitution, fixed path, copied binary, host helper and test-only flag.
   Record its owner, rationale, reproducer and removal condition. Move generic
   fixes down to libc, the kernel or libraries when more than one port benefits.
4. **Qualify failure paths.** Exercise cancellation, stale responses, abandoned
   children, interrupted writes, bad maps, missing tools, full disks, low RAM,
   network loss and power interruption on disposable media. Verify cleanup,
   saved state, filesystem consistency and repeatability on the next boot.
5. **Keep support claims separate.** A host unit test, a staged QEMU fixture,
   a clean guest install, a physical machine and a long-running service are
   different evidence. Record which one passed. Require a second clean run
   before promoting a release candidate.

### End-to-end gates

- **Developer preview** — M75 workflow, including a successful reopen after
  reboot. Track any remaining Linux services such as browser automation.
- **Daily desktop** — recover a real multi-package project after interruptions,
  run multiple tools all day, use a native browser for frontend work and
  repeat on supported physical hardware.
- **Node compatibility release** — published upstream suite counts and known
  failures, package and ABI matrix, repeatable builds and a rehearsed upgrade.
- **Trusted service release** — measured concurrency and resource ceilings,
  durable data, reboot recovery, diagnostics, maintenance and tested rollback.
- **Untrusted workspace readiness** — enforced isolation and brokered secrets
  across the editor, npm lifecycle scripts, extensions and debug targets.
  A trust prompt alone is insufficient.
- **Self-hosting** — recreate the guest toolchain, Node, native dependencies
  and Code from source, then use those outputs to repeat the acceptance suite.

The last three goals can be pursued independently. Neither a complete VS Code
extension ecosystem nor another CPU architecture is a prerequisite for a
useful Node.js port.
