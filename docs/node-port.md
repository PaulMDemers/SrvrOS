# Node.js Port Notes

## Linux CLI bootstrap

With the [Linux development setup](development.md) and the pinned Node
submodule, run these commands from the SrvrOS root. Install GNU patch,
binutils, tar and a host C++ compiler alongside the usual build tools.

```sh
make -j2 node-cli          # static x86_64 SrvrOS ELF
make -j2 node-cli-image    # standalone exFAT disk
make -j2 test-node-cli     # includes both builds and the OS ISO
```

The [port recipe](../ports/srvros/node/build.mk) stages a private source
copy under `build/node-cli`. Delete that directory for a clean replay.
The CLI links the [C++20 SDK](cxx-sdk.md) statically, including real
pthread synchronization. No PowerShell, WSL or prebuilt Node is required. QEMU uses temporary
copies of the disk. The following commands run at the SrvrOS monitor.

```text
run /fat/bin/node --version
run /fat/bin/node -v
run /fat/bin/node -e 1+1
```

Both version flags should print `v24.16.0` and exit 0. Evaluation should
report the CLI limitation and exit 9. The executable uses upstream startup,
argument parsing and version reporting with a compile-time pre-V8 profile.
See the [manifest](../ports/srvros/node/PORT.md) for omitted initialization.
The V8 build below is independent of this CLI executable.

### Verified baseline

Tested on x86-64 Linux with the local CLI changes on SrvrOS
`833cdd65224c33bfea90968fca85448f8ed33cca` and SrvrPorts
`d1868d11259b5c72c0c93de617ab3ff37a00906a`. The upstream Node pin is
`c7d10158bc31036de6783d66beaaaf551e3167aa`. Zig 0.15.2 produced a static
ELF. QEMU 10.2.1 on Q35 passed both version checks and the evaluation
rejection check. Before the shared C++ SDK migration the stripped executable had SHA-256
`1c331df33f1ed2c28efb5872c4b83772f902964e8ed66a4479aabc018da6a771`.

## Linux V8 cross build (M2)

Use the same Node pin as the CLI and the [C++ SDK](cxx-sdk.md). On x86-64
Ubuntu install Ninja, Clang 21, LLD 21 and the host C++ development files
(including static glibc, libstdc++ and libatomic). The build uses the versioned LLVM
commands. Run these from the SrvrOS root.

```sh
make -j2 node-v8-graph     # prepare Node, configure GYP and adapt the Ninja graph
make -j2 node-v8-host      # Linux Torque, bytecode generator and mksnapshot
make -j2 check-node-v8     # build the archives, audit them and link the SDK probe
make -j2 test-node-v8      # also run the standalone JavaScript checks in QEMU
```

Each command includes the earlier steps. Use `make node-v8` for
a build without the audit. Ninja defaults to two jobs independently of
Make. Set `V8_JOBS=1` for a lower peak memory requirement. Rerun the
same command after an interruption. The first build compiles V8 twice.

Find the host executables under `build/v8/src/out/out/Release/`, the
target archives under `obj/tools/v8_gypfiles/` there, and the startup
snapshot and embedded builtins under `obj/tools/v8_gypfiles/v8_snapshot.gen/`.
Keep `obj.host/` out of target links. See the
[port manifest](../ports/srvros/node/PORT.md#linux-v8-cross-build)
for the build profile, ABI and limitations.

### Verification and limits

On the same local OS and ports baselines as the CLI, Clang and LLD 21.1.8,
Ninja 1.13.2 and the Zig 0.15.2 SDK built all 11 target archives. A fresh
run of the Linux snapshot tool produced byte-identical `snapshot.cc` and
`embedded.S` on this host. Both incremental Ninja builds reported no work.

The [SDK probe](../ports/srvros/node/v8/link.cc) links statically as
`build/v8/link.elf`. QEMU Q35 ran the stripped executable from a disposable
exFAT disk. It initialized the default platform and V8, printed
`13.6.233.17-node.49`, disposed both and exited 0. SrvrOS now supports
decommitting pages with a private anonymous fixed `PROT_NONE` mapping
contained within one existing anonymous reservation. This releases the
backing pages while preserving the reservation through V8 shutdown.

The probe sets `--no-freeze-flags-after-init` because `mprotect` currently
only covers registered mappings. The unmodified V8 default tries to make
a page of ELF data read-only and fails with `EINVAL`. This exception is
local to the probe.

## Standalone V8 in QEMU (M3)

Run `make -j2 test-node-v8` from the OS root to build the SDK consumer,
stage a disposable disk and run the [guest checks](../tools/cxx_sdk_smoke.py).
For manual use, `make -j2 node-v8-image` produces `build/v8/probe.exfat`.
With that disk mounted at `/fat`, use these SrvrOS monitor commands.

```text
run /fat/bin/v8probe
run /fat/bin/v8probe -e "6 * 7"
run /fat/bin/v8probe -e "['srvr', 'os'].join('').toUpperCase()"
```

The default test creates two isolates in succession on one platform. Each
uses the linked V8 startup snapshot, creates a context, evaluates arithmetic,
maps a typed array, catches a JavaScript exception and checks that a promise
callback runs at an explicit microtask checkpoint. A GC callback confirms
collection before the test reads the typed array again. The final
`v8probe: ok` appears after V8 and platform shutdown.

The `-e` form compiles one script and prints its completion value as a
string. The examples print `42` and `SRVROS`. Compilation and runtime
errors return 1. Bad arguments return 2. The test harness checks each
launched PID's status and runs a successful script after the failure cases.

On the same local revisions as M2, QEMU Q35 with 768 MiB passed all four
cases using V8 `13.6.233.17-node.49`. The two-isolate test exited 0.
The invalid expression and the thrown error each exited 1. The final
array expression printed `SRVROS` and exited 0.

The M3 probe used V8 lite mode with a 32 MiB heap budget per isolate and
one platform worker. It has no Node globals, module loader or libuv event
loop. The separate Node CLI still handles version arguments only.

## Integrated Node runtime (M4)

Install the [Linux V8 prerequisites](#linux-v8-cross-build-m2). From the
SrvrOS root, use the following targets. The first build also builds V8.
An existing M2 or M3 build reuses the same host tools and target archives.

```sh
make -j2 node-runtime       # build/node-linux/node
make -j2 node-linux-image   # build/node-linux/node.exfat
make -j2 test-node-runtime  # build the image and run it in QEMU
```

The dedicated disk contains the stripped static executable and the
[event-loop smoke script](../ports/srvros/node/linux/runtime/smoke.js).
The default OS disk and the pre-V8 CLI disk stay separate. The historical
`node-runtime-image` target still uses the Windows build. Use
`node-linux-image` for this port. To run the checks manually in the SrvrOS
monitor, use these commands. For M6 and later, provide an entropy source.
Build the Node-only test ISO with `make build/node-linux/virtio.iso`.
It boots with `srvros.virtio=on`. The standard ISO leaves that driver
disabled. Use the test ISO for manual QEMU runs and add
`-object rng-random,id=rng0,filename=/dev/urandom -device virtio-rng-pci,rng=rng0,disable-legacy=on`.

```text
run /fat/bin/node --version
run /fat/bin/node -p "6 * 7"
run /fat/bin/node -e "throw new Error(6 * 7)"
run /fat/bin/node /fat/bin/node-smoke.js
run /fat/bin/node /fat/bin/workers.js
```

The first two commands should print `v24.16.0` and `42` respectively.
The exception should print `Error: 42` and exit 1. `node-smoke.js` checks the
platform, executable name and built-in modules. It schedules an immediate,
then a timer and an asynchronous file stat. It requires the next-tick and
microtask callbacks to run first and sets a successful exit code only
after the file callback. The harness checks the ordered output, both
shutdown events and the monitor's exit status for each PID.
`workers.js` starts the libuv pool with an asynchronous read, then holds
four live JavaScript workers at a barrier. Each reads the source file and
verifies a gzip round trip. Require `workers passed` after all four exit.

Allow several minutes under software emulation. The unoptimized build
parses the embedded JavaScript during startup. The harness allows 180
seconds per Node command, including ELF loading and teardown.

On the same local baselines as M2, the original four cases passed in one QEMU Q35
guest with 768 MiB. Node reported V8 `13.6.233.17-node.49` and libuv
`1.52.1`. The monitor reported statuses 0, 0, 1 and 0 in order. After the
exception, a fresh process printed the following lines.

```text
runtime srvros 13.6.233.17-node.49 1.52.1
tick promise microtask immediate timer stat
beforeExit 0
exit 0
```

See the [runtime manifest](../ports/srvros/node/PORT.md#linux-node-runtime-m4)
for feature exclusions and thread limits. Remove `build/v8` and
`build/node-linux` together to rebuild the complete toolchain and runtime.

## Node applications (M5)

Use the same Linux prerequisites as M4. Run from the SrvrOS root.

```sh
make -j2 test-node-apps
# Optional on Linux x86-64 with a usable /dev/kvm
make -j2 test-node-apps NODE_APP_FLAGS=--kvm
```

The [application harness](../tools/node_linux_apps.py) boots one Q35
guest with a temporary writable copy of `build/node-linux/node.exfat`.
It binds its DNS and TCP fixtures to host loopback and uses QEMU user
networking. No public service or npm install is needed.

1. [Mirror](../ports/srvros/node/linux/runtime/apps/mirror.js) checks
   the resolver and interface configuration, resolves `localhost` through
   libc and queries the local DNS fixture for `catalog.test` via c-ares.
   It fetches a TCP manifest, loads the pinned npm `ini` module and
   streams an HTTP download to disk. It renames the temporary file,
   parses the JSON, makes a backup and enumerates the directory.
2. [Journal](../ports/srvros/node/linux/runtime/apps/journal.js) opens
   a file watcher and an HTTP server. The guest kernel assigns a TCP port
   for `listen(0)`. After Node reports the port, the harness installs a
   loopback forward through QEMU's monitor. It verifies the entire catalog
   response, posts a UTF-8 entry, waits for the watch callback, reads the
   entry back and checks a missing route.
3. A second mirror run queries `missing.test`. The fixture answers NXDOMAIN.
   The harness requires `ENOTFOUND` and status 1. After QEMU stops, the
   host reads the exFAT directory and compares both catalog files and
   the journal byte for byte. Extra files in that directory fail the test.

### M5 verification

With local changes on the OS and ports revisions listed in the
[verified baseline](#verified-baseline), the packaged disk passed
`make -j2 test-node-apps` under QEMU Q35 software emulation with 768 MiB.
The mirror stored 160 records in a 5,380-byte catalog and exited 0. The
kernel assigned port 49154 in this run. The four HTTP requests returned
200, 201, 200 and 404 in order. The journal emitted file-change events
and exited 0. The negative DNS case exited 1. The host verified the three
persisted files, including the 21-byte UTF-8 journal. The assigned port
can change between runs. The earlier KVM run used a fixed guest port.

The matched host checks include `test-net-lifetime`, `test-socket-calls`,
`test-socket-try-io`, `test-net-query`, `test-dns-response`,
`test-net-transfer` and `test-socket-aliases`. The port is still limited
to IPv4 and plain HTTP in these checks. M43 later added TCP loopback for
`127.0.0.1`. File notifications can be coalesced or repeated.

### Running the journal manually

For an interactive journal, use `make -j2 node-linux-image`. Attach a
writable copy of the Node disk with an e1000 NIC and QEMU user networking
configured with `hostfwd=tcp:127.0.0.1:18080-10.0.2.15:8080`. At the
SrvrOS monitor, run `run /fat/bin/node /fat/bin/journal.js 2 8080`.
Once the service reports it is ready, run these on the host.

```sh
curl --data-binary 'first entry' http://127.0.0.1:18080/entries
curl http://127.0.0.1:18080/entries
```

The service stops after two responses. Without a request limit it keeps
serving. The catalog route requires a prior mirror run. This is an
unauthenticated HTTP demo for local testing. Keep forwarding on loopback.
See [the port manifest](../ports/srvros/node/PORT.md#filesystem-and-networking-m5)
for polling limitations, network scope and dependency provenance.

## OpenSSL, HTTPS and npm (M6)

The Linux `node-runtime` target now includes `node:crypto`, WebCrypto,
`node:tls` and `node:https`. It links the pinned OpenSSL 3.5.6 statically.
The [port manifest](../ports/srvros/node/PORT.md#openssl-https-and-npm-packages-m6)
describes the no-assembly build and entropy requirements.

Install the host OpenSSL CLI for test certificates. No host Node, npm
install, external registry or public DNS service is needed. The test ISO
is generated automatically and enables the virtio RNG.
Run one of the following from the OS root, separately from other QEMU tests.

```sh
make -j2 test-node-tls
make -j2 test-node-tls NODE_APP_FLAGS=--kvm
```

The [harness](../tools/node_tls_apps.py) creates a temporary CA and
separate one-day server certificates. Only the CA certificate, guest
certificate and guest key enter the disposable image. The host origin
listens on loopback. QEMU exposes the guest server on a temporary host
loopback port after the guest reports its ephemeral port.

1. The guest downloader checks random byte generation and compares
   SHA-256 and HMAC results from WebCrypto and the Node crypto API.
   It rejects an untrusted issuer and a hostname mismatch before fetching
   an archive of the pinned ini 6.0.0 package over TLS 1.3.
2. The guest uses ssri to check the file against an independently supplied
   SHA-512 digest. It extracts the archive with tar, checks the package and
   engine ranges with semver, then loads the extracted package by directory.
3. A second Node process serves the archive over TLS 1.2. Python validates
   the guest certificate, content digest and entire response body.
4. The bundled npm CLI reads the extracted package's version offline.
5. A second boot omits virtio-rng and masks RDRAND. The harness expects
   Node to report a seeding error and exit 1 before running the server.

The M6 disk covers pure JavaScript packages and an offline CLI command.
Use the separate M7 disk for online installation and addon loading.

### M6 verification

The local changes on the [matched revisions](#verified-baseline) passed
`make -j2 test-node-tls NODE_APP_FLAGS=--kvm` on x86-64 Linux, QEMU
10.2.1, Q35, 768 MiB. RDRAND was masked on both boots. With virtio-rng,
the downloader and server exited 0, and npm 11.13.0 printed `"6.0.0"`
and exited 0 for `pkg get version`. Without virtio-rng, Node printed
`OpenSSL could not seed the random generator` and exited 1. The stripped
ELF was 91,182,824 bytes with no dynamic section. The same build passed
the M4 and M5 suites with `NODE_APP_FLAGS=--kvm`, including environment
enumeration, event-loop ordering, DNS failures and exFAT readback.
`make -j2 test-cxx-sdk` and `make -j2 check-node-v8` also passed.

The SDK allocator now bounds traversal by actual heap addresses. See
[the SDK regression test](cxx-sdk.md) for the former block limit. The
exFAT builder keeps each package directory entry set within one cluster.
The libuv adapter returns an empty list when npm enumerates an empty
monitor environment.

## Public registry and native addons (M7)

Build from the SrvrOS root with the Linux prerequisites above. The test
needs guest DNS, an accurate clock and HTTPS access to registry.npmjs.org.
Use KVM when available. Run each VM harness separately.

```sh
make -j2 test-node-npm NODE_APP_FLAGS=--kvm
```

`make -j2 node-npm-image` builds `build/node-linux/npm.exfat` without
running the test. The 256 MiB image leaves out the large audio workload.
It includes Node, the pinned npm 11.13.0 CLI and dependencies, the SrvrOS
shell, and a shipping application with no lockfile or installed packages.
The test boots a disposable copy with `build/node-linux/virtio.iso`,
1 GiB RAM, VirtIO block storage, user-mode networking and virtio-rng. Run these commands from the guest
monitor.

```text
run /fat/bin/node /fat/apps/demo.app/check.js
run /fat/bin/npm -C /fat/apps/demo.app install --no-audit --no-fund --no-progress --foreground-scripts --loglevel=http
run /fat/bin/node /fat/apps/demo.app/report.js
```

The first program checks child stdout, cwd and exit status. The launcher supplies
defaults for HOME, PATH, TMPDIR and the script shell. It disables the
update notifier and Node's optional module compile cache to avoid heavy
exFAT writes. npm's package cache and TLS verification remain enabled.

npm resolves `is-odd@3.0.1` and its dependency `is-number@6.0.0`. The
harness requires HTTP 200 for both tarballs. npm also installs the local
`lane-totals.tgz` package containing the cross-built `totals.node`.
Its `install` script writes a marker in the dependency directory.
The app's `preinstall` writes its lifecycle event through the shell.
Its `postinstall` runs Node, checks the environment and cwd, then uses
the public packages to sort shipments. A separate Node process loads
`require('lane-totals')`, checks typed array handling and error paths,
and computes the report. After shutdown the host reads exFAT to check
the manifests, lockfile URLs, expected public SHA-512 integrity fields
and JSON report.

### Building a native addon

```sh
make -j2 node-addon NODE_ADDON_SOURCE=path/to/example.c NODE_ADDON_OUTPUT=build/node-linux/example.node
```

Use the public C Node-API and `NAPI_MODULE_INIT()`. Copy the resulting
file intact beside your JavaScript and load it with `require('./example.node')`.
The [port manifest](../ports/srvros/node/PORT.md#registry-and-addons-m7)
describes the supported ELF subset. Only load trusted addons and run
trusted lifecycle scripts. They run with the application's privileges.

The M7 disk uses Linux cross-builds. For a guest compiler see M8.
Linux prebuilt binaries, general shared libraries, symlink-based bin
links and arbitrary native packages are outside the M7 profile. Large
dependency trees can hit the guest's disk, memory or path limits.
The online test depends on public registry availability.

### M7 verification

With local changes on the [matched revisions](#verified-baseline),
`make -j2 test-node-npm NODE_APP_FLAGS=--kvm` passed on x86-64 Linux
with QEMU 10.2.1, Q35, 768 MiB and virtio-rng. Node v24.16.0 and npm
11.13.0 reported four HTTP 200 cache misses (two manifests and two
tarballs) and three packages installed in three minutes. The dependency
install script and root preinstall and postinstall scripts ran. The
shell probe, npm and report process each exited 0. Disk readback
confirmed 1,075 g east and 830 g west. The M6 HTTPS suite also passed
with the new runtime. The stripped Node ELF was 91,444,968 bytes.

With the M26 kernel and runtime, the 768 MiB guest ran out of physical
pages loading Node during postinstall. The current harness uses the
1 GiB VirtIO setup shared with the workspace test. The M26 rerun
passed registry downloads, all three lifecycle hooks, Node-API and
independent exFAT readback of the same shipment totals.

## Building addons in SrvrOS (M8)

The M8 image includes the pinned npm CLI, node-gyp 12.3.0, a native
[TinyCC compiler](../ports/srvros/tcc/PORT.md), the Node-API headers
from the same Node checkout and a subset of the SDK headers. On Linux,
install curl, sha256sum, tar, bzip2 and patch alongside the earlier
build prerequisites. The first build downloads a checksum-pinned TinyCC
source archive from Debian. No host Node or npm installation is required.

```sh
make -j2 node-gyp-image
make -j2 test-node-gyp NODE_APP_FLAGS=--kvm
```

The first target builds `build/node-linux/gyp.exfat`. The second also
builds the ISO and boots a disposable copy of the disk. Omit the flag
for software emulation. Use virtio-rng and at least 1,280 MiB for this
test. The older 768 MiB setup ran out of physical pages when npm,
the package installer and node-gyp were resident together. Run this
suite separately from other VM harnesses. The guest needs DNS and
outbound HTTPS to registry.npmjs.org.

### Guest workflow

Run these from the guest monitor on a fresh M8 disk.

```text
run /fat/bin/npm -C /fat/apps/frames.app install --no-audit --no-fund --no-progress --foreground-scripts --loglevel=http
run /fat/bin/node /fat/apps/frames.app/frames.js
run /fat/bin/node-gyp -C /fat/apps/stats.app rebuild --debug
run /fat/bin/node /fat/apps/stats.app/report.js
```

* The shipping feed uses `ws@8.18.3`, `bufferutil@4.0.9` and
  `node-gyp-build@4.8.4`. The native package's install script runs its
  local `.bin/node-gyp-build`, which calls node-gyp. TinyCC builds
  `build/Release/bufferutil.node` from the package's own C source.
  The application checks that the package exports the newly built
  functions, observes both native calls and verifies a WebSocket
  frame round trip in memory. It saves the decoded feed on exFAT.
* The second program uses an independent Debug build of a two-source
  addon. Its [binding.gyp](../ports/srvros/node/linux/runtime/gyp/stats.app/binding.gyp)
  exercises include paths and a target-specific define. It summarizes
  the saved feed and checks empty and unterminated inputs.
* The [harness](../tools/node_gyp.py) checks the three public tarball
  transfers, command exit statuses, lockfile URLs and integrity fields,
  generated configurations, both ELF modules, feed contents and final report.

To build another trusted C addon in a guest project containing
`binding.gyp`, run `node-gyp rebuild` from the project shell. The default
output is `build/Release/<target_name>.node`. The command uses the
bundled Node headers and compiler entirely inside the VM. See the
[port manifest](../ports/srvros/node/PORT.md#guest-node-gyp-m8) for
the supported GYP subset. Python GYP, C++ addons, external libraries
and Linux prebuilt modules remain outside this profile. npm scripts and
native code execute with the user's privileges.

### M8 verification

With local changes on the [matched revisions](#verified-baseline),
`make -j2 test-shell-quoting test-node-gyp NODE_APP_FLAGS=--kvm`
passed on Linux x86-64 with QEMU Q35, 1,280 MiB and virtio-rng.
All 58 shell checks passed. npm reported three packages installed in
five minutes with HTTP 200 cache misses for all three public tarballs.
The nested installer built bufferutil from source. The WebSocket
application, standalone Debug build and report each exited 0.
After shutdown the host verified both modules and the feed summary
of 20 records and 980 bytes. The shell arithmetic, GYP parser and
16 image, ELF and monitor checks also passed.

## C++ native addons in SrvrOS (M9)

Use an x86-64 Linux host with the M8 prerequisites, GNU g++-15 and its
static runtime archives, GNU objcopy and dpkg-deb. The first build fetches
the [checksum-pinned Clang, LLVM and libc++ archives](../ports/srvros/clang/PORT.md)
from Debian. It extracts them under `build/clang`. The SDK links a
single-threaded SrvrOS compiler. All package compilation runs in the guest.

```sh
make -j2 node-cxx-image
make -j2 test-node-cxx NODE_APP_FLAGS=--kvm
```

The developer image is `build/node-linux/cxx.exfat` (384 MiB, 8 KiB
clusters). The [test](../tools/node_cxx.py) boots a fresh copy on Q35
with 1,536 MiB, virtio-rng and user networking. Allow DNS and HTTPS
to registry.npmjs.org. Run separately from other VM suites. Omit
`NODE_APP_FLAGS=--kvm` for software emulation.

### Run the applications

From the monitor on a fresh M9 disk, run each command after the previous
one exits.

```text
run /fat/bin/npm -C /fat/apps/fleet.app install --no-audit --no-fund --no-progress --foreground-scripts --loglevel=http
run /fat/bin/node /fat/apps/fleet.app/import.js
run /fat/bin/node /fat/apps/fleet.app/server.js
```

1. npm installs a local [source package](../ports/srvros/node/linux/runtime/cxx/transit)
   and pulls `node-addon-api@8.5.0`, `node-gyp-build@4.8.4` and
   `csv-parse@5.6.0` from the public registry. npm detects
   `binding.gyp` and invokes its default `node-gyp rebuild`. Clang
   compiles the C++17 wrapper. TinyCC compiles the C percentile helper
   and links both into `node_modules/transit/build/Release/transit.node`.
2. The [importer](../ports/srvros/node/linux/runtime/cxx/fleet.app/import.js)
   parses quoted CSV, groups ten travel times by route and saves
   `report.json`. The addon copies a Uint32Array into a vector, sorts
   the copy and reports nearest-rank p50 and p95. The application checks
   module identity, preservation of the input and JavaScript error types.
3. The [service](../ports/srvros/node/linux/runtime/cxx/fleet.app/server.js)
   prints its assigned TCP port. The harness forwards a host loopback
   port and reads the saved report at `GET /routes`. It posts an empty
   array to `/times` (400), then `[4294967295,2,9,7,1]` (200).
   The server closes after a successful calculation. The host checks
   exact responses, the lockfile, build plan, ELF files and report.

For another trusted package, use `node-gyp rebuild` in its project
directory. Start with the [sample binding.gyp](../ports/srvros/node/linux/runtime/cxx/transit/binding.gyp).
Use the exception-free Node-API wrappers and keep standard-library
objects private to the addon. The [supported subset](../ports/srvros/node/PORT.md#guest-c-addons-m9)
excludes RTTI, C++ exceptions, global finalizers, TLS, external
libraries, direct V8 bindings and arbitrary GYP commands. npm scripts
and native modules run with the guest user's privileges.

### M9 verification

With local changes on the [matched revisions](#verified-baseline),
`make -j2 test-node-cxx NODE_APP_FLAGS=--kvm` passed on Linux x86-64
with GNU g++ 15.2.0, Zig 0.15.2 and QEMU 10.2.1. npm reported four
packages installed in five minutes. All three public tarball downloads
returned HTTP 200 on cache misses. The guest compiled and linked the
mixed-language addon. Both applications exited 0. The importer verified
TypeError and RangeError propagation and saved p50/p95 values of 31/43
for Dock, North and 16/18 for Depot. The HTTP checks returned 200, 400
and 200 with the expected bodies. The disk checks passed after shutdown.
The host GYP parser checks, 16 image, monitor and ELF tests, and a
read-only exfatprogs check of the base disk also passed.

## Registry addons (M10)

This disk builds two public C++ packages from their published source.
Use the [M9 prerequisites](#c-native-addons-in-srvros-m9). From the
SrvrOS root on x86-64 Linux, run the VM suite separately.

```sh
make -j2 node-registry-image
make -j2 test-node-registry NODE_APP_FLAGS=--kvm
```

The first target produces `build/node-linux/registry.exfat`. The second
also builds the ISO and boots a fresh copy of that disk on Q35 with
1,792 MiB, virtio-rng and user networking. Omit the flag for software
emulation. The guest needs DNS and HTTPS to registry.npmjs.org.
Allow several minutes for npm and the two compiler processes even
with KVM. A host installation of Node or npm is unnecessary.

The staged npm now defaults to two simultaneous connections per origin.
The first run with npm's usual limit saw repeated connection resets
during seven cold tarball downloads. The two-connection run fetched all
seven successfully. Set `maxsockets` in a project or user .npmrc, or
pass `--maxsockets=N`, to override this guest default. Registry URLs,
certificate verification, retry settings and integrity checks are unchanged.

### Replaying the guest install

Run the following commands at the guest monitor on a fresh M10 disk.
The application directory starts with its sources, input data and
[lockfile](../ports/srvros/node/linux/runtime/registry/events.app/package-lock.json).
The only compiler inputs for the two addons come from npm in the VM.

```text
run /fat/bin/npm -C /fat/apps/events.app ci --omit=optional --no-audit --no-progress --foreground-scripts --loglevel=http
run /fat/bin/node /fat/apps/events.app/record.js
run /fat/bin/node /fat/apps/events.app/server.js
```

* The lockfile makes `msgpackr-extract` a direct dependency. Omitting
  optional dependencies skips its foreign platform binary packages.
  npm runs the published `node-gyp-build` and
  `node-gyp-build-optional-packages` installers in the foreground.
  Only install trusted packages. Their scripts and modules execute
  with the privileges of the guest user.
* The [recorder](../ports/srvros/node/linux/runtime/registry/events.app/record.js)
  timestamps six sensor readings with `microtime`, checks all three
  clock representations and writes a MessagePack archive to exFAT.
  It reads the file back, comparing all records including timestamps
  and the accented station name.
* The [service](../ports/srvros/node/linux/runtime/registry/events.app/server.js)
  runs in another Node process. It opens the archive and listens on
  the port printed at startup. The [harness](../tools/node_registry.py)
  forwards a loopback port and requests `GET /stations`. It submits
  binary MessagePack station names to `POST /average`, checking malformed
  input, an unknown station and the mean of three readings for Café
  station. The service closes on the first successful lookup.
* [Both applications](../ports/srvros/node/linux/runtime/registry/events.app/native.js)
  check that the package entry points load the actual Release modules.
  They count calls from the JavaScript decoder into the native string
  extractor so a fallback cannot pass. After shutdown, the host checks
  the unchanged lockfile, installed versions, source and GYP hashes,
  build plans, ELF objects, native modules and saved archive.

See the [port manifest](../ports/srvros/node/PORT.md#public-c-addons-m10)
for upstream pins, support limits and the lockfile refresh procedure.

### M10 verification

`make -j2 test-node-registry NODE_APP_FLAGS=--kvm` passed with local
changes on the [matched revisions](#verified-baseline) and the M9
host toolchain. The guest ran Node v24.16.0, npm 11.13.0 and node-gyp
12.3.0 under QEMU 10.2.1 with KVM. npm reported seven packages in
nine minutes, with seven HTTP 200 tarball transfers and no network
retries on the two-connection run. Clang compiled microtime 4.0.1 and
msgpackr-extract 3.0.7. TinyCC linked both Release modules. Both Node
processes used the native extractor and exited 0. The recorder saved
six events. The HTTP checks returned 200, 400, 404 and 200, with a final
mean of 21 °C across three readings. The exFAT and host checks passed.

## Native SQLite and larger addons (M11)

The Linux runtime enables Node's upstream `node:sqlite` binding with
SQLite 3.53.0. It uses the [SrvrOS SQLite VFS](../ports/srvros/sqlite/README.md).
No npm database driver is required. The older shim notes below describe
a previous runtime. With the [M9 toolchain](#c-native-addons-in-srvros-m9)
and the pinned checkout, run the following commands from SrvrOS.

```sh
make -j2 node-sqlite-image
make -j2 test-node-sqlite NODE_APP_FLAGS=--kvm
```

The build regenerates the Node graph and recompiles the Node objects
when migrating from M10. The test needs a host Python with
`sqlite3.Connection.deserialize` and SQLite 3.37 or later for STRICT
tables. Allow 1,536 MiB per Q35 VM. Run separately from other VM suites.
Omit the KVM flag for software emulation. The application and zlib
sources come from the checkout. After the toolchain is installed,
the workload runs offline.

### Stock ledger

[The harness](../tools/node_sqlite.py) copies
`build/node-linux/sqlite.exfat` once and starts three separate QEMU
processes in sequence with the same writable copy. From the monitor
on a fresh M11 disk, these are the first boot commands.

```text
run /fat/bin/node /fat/apps/ledger.app/check.js
run /fat/bin/node-gyp -C /fat/apps/ledger.app rebuild
run /fat/bin/node /fat/apps/ledger.app/import.js
```

The first program opens an in-memory database, registers a JavaScript
SQL function and checks a 64-bit integer outside JavaScript's safe
Number range. The [GYP project](../ports/srvros/node/linux/runtime/sqlite/ledger.app/binding.gyp)
builds ten zlib C sources as a static archive and links a C++17
Node-API module. The importer creates strict tables and an index,
uses named and positional parameters, and commits 128 movements
with compressed BLOBs. A second transaction changes both sites and
violates a stock constraint. The importer rolls the transaction back.

After restarting with the **same disk**, run the service.

```text
run /fat/bin/node /fat/apps/ledger.app/server.js
```

It checks the saved ledger and prints its listening port. The harness
forwards a host loopback port, fetches `GET /stock`, then sends two
JSON requests to `POST /transfer`. Moving 999 units must fail with 409
without changing either site. Moving 17 units must return 201, commit
both entries and close the service. On the third boot, run the audit.

```text
run /fat/bin/node /fat/apps/ledger.app/audit.js
```

The auditor opens the file read-only, verifies the two new receipts and
checks that writes fail. After each boot the host reads the database
from exFAT and checks a separate in-memory copy with Python SQLite.
It checks database integrity, foreign keys, exact inventory counts and
every receipt using the host zlib. The final audit must leave the
database byte-for-byte unchanged.

### Storage contract

As of [M14](#shared-file-mappings-and-multiple-node-processes-m14),
multiple Node processes can open the same database. Each process shares
one main descriptor among its connections. Even read-only SQL connections
need writable storage for locking and sidecar management. Use the same absolute path for all connections.
Keep raw descriptors, aliases and other programs away from the active
database and its sidecars. A POSIX close on another descriptor for
the same inode can release the process lock. Use DELETE or WAL with
FULL synchronization. Loadable extensions remain disabled.

The M11 ledger uses DELETE journals and clean closes. The harness
discards its copy after the test. Use a separate writable disk for
application data.

### M11 verification

`make -j2 test-node-sqlite NODE_APP_FLAGS=--kvm` passed on x86-64 Linux
with QEMU 10.2.1, Zig 0.15.2 and the [matched revisions](#verified-baseline).
Node v24.16.0 reported SQLite 3.53.0. SrvrOS built the ten-object
static archive and C++ module. Host SQLite 3.46.1 verified 128, 130
and 130 receipts respectively after each boot. HTTP responses were
200 for the stock report, 409 for insufficient inventory and 201 for
the 17-unit transfer. Final balances were 175 north and 145 south.
The read-only audit rejected a DELETE and preserved the database bytes.
The full three-boot test passed twice. Host VFS tests passed with
thread safety enabled and disabled. With eight threads attempting to
open the same file, exactly one acquired it. The GYP checks and all
16 image, monitor and ELF regression tests passed.

## Public better-sqlite3 (M12)

Use the [M9 build tools](#c-native-addons-in-srvros-m9) and the
[M11 host SQLite prerequisites](#native-sqlite-and-larger-addons-m11).
Allow 1,792 MiB for QEMU and outbound guest DNS and HTTPS to
`registry.npmjs.org`. Run this suite separately from other VM tests.

```sh
make -j2 node-better-sqlite3-image
make -j2 test-node-better-sqlite3 NODE_APP_FLAGS=--kvm
```

The [harness](../tools/node_better_sqlite3.py) starts from a fresh
copy of `build/node-linux/better.exfat`. The developer disk contains
the compiler, SDK, npm, node-gyp and the [order service](../ports/srvros/node/linux/runtime/better/orders.app).
npm fetches the two registry tarballs pinned by the application's
lockfile. The release of `better-sqlite3` sets `gypfile` to false
and ships prebuilds for other platforms. Run the explicit rebuild
after installation. The following commands use the guest monitor.

```text
run /fat/bin/npm -C /fat/apps/orders.app/ ci --ignore-scripts --maxsockets=1 --no-audit --loglevel=http
run /fat/bin/node-gyp -C /fat/apps/orders.app/node_modules/better-sqlite3 rebuild
run /fat/bin/node /fat/apps/orders.app/check.js
run /fat/bin/node /fat/apps/orders.app/import.js
```

SrvrOS Clang compiles the published C++20 Node-API implementation
with [target adaptations](../ports/srvros/node/linux/runtime/gyp/better-sqlite3.js).
TinyCC links `build/Release/better_sqlite3.node`. Use the ordinary
`require('better-sqlite3')` entry point. The module uses the SQLite
3.53.0 engine already linked into Node and the [storage contract](#storage-contract).
The package's separate SQLite 3.54.1 amalgamation, descriptor VFS,
process-wide URI configuration and loadable extensions are excluded.

The importer writes 200 purchases and rolls a duplicate back to a
savepoint. Restart with the same writable disk and run the HTTP service.

```text
run /fat/bin/node /fat/apps/orders.app/server.js
```

The harness reads `GET /orders`, posts a duplicate order, attempts
to oversell tea and places a valid order for three bags of beans.
The service now pins a read-only `node:sqlite` report while the npm
driver writes in WAL mode. The report sees the new order after ending
its transaction. The service checkpoints and restores DELETE mode
before closing the database after the successful sale. Boot the
same disk once more for the read-only audit.

```text
run /fat/bin/node /fat/apps/orders.app/audit.js
```

The audit checks column metadata, iterates receipts, tests write
rejection and reopens the database through `node:sqlite` after closing
the npm binding. After every boot the host checks the installed sources,
guest ELF outputs, integrity, foreign keys, stock and every receipt on a
copy of the database. The final audit must leave the file unchanged.
Use a separate disk for durable application data. The test discards its
copy and checks clean shutdowns only.

### M12 verification

`make -j2 test-node-better-sqlite3 NODE_APP_FLAGS=--kvm` passed on the
[matched revisions](#verified-baseline) with QEMU 10.2.1. Allow about
11 minutes on the tested host with the compiler already built. A cold
probe saw a connection reset followed by a successful retry. The
replay uses `--maxsockets=1` for this project. Both registry requests
returned HTTP 200 on cache misses without retries. Node v24.16.0 and
node-gyp 12.3.0 produced a 364,488-byte object and 241,608-byte module
in SrvrOS. The native checks covered a BigInt callback, type checks
and rejection of descriptor opens and extension loading.

Host SQLite 3.46.1 verified 200, 201 and 201 orders after successive boots.
Both rejected HTTP submissions returned 409 and left the totals unchanged.
The valid sale returned 201 and brought revenue to 222,625 cents, with
297 bags of beans and 400 of tea left. The read-only audit passed through
both bindings and preserved every database byte. The original and final
exFAT volumes passed `fsck.exfat -n`.

## Concurrent SQLite and crash recovery (M13)

The Node runtime supports multiple connections to the same database
and simultaneous independent databases. Both `node:sqlite` and
`better-sqlite3` use the [threaded VFS](../ports/srvros/sqlite/README.md#nodejs-embedding).
For an existing application, choose a single path for each database,
enable WAL on a writable connection and set synchronization on each
writer. This example opens an independent read-only report.

```js
const { DatabaseSync } = require('node:sqlite')
const path = '/fat/sales.db'
const writer = new DatabaseSync(path)
writer.exec('PRAGMA journal_mode=WAL; PRAGMA synchronous=FULL')
const reader = new DatabaseSync(path, { readOnly: true })
reader.exec('BEGIN')
const before = reader.prepare('SELECT count(*) AS n FROM sqlite_schema').get()
// The report keeps its snapshot across a commit on the writer.
writer.exec('CREATE TABLE IF NOT EXISTS sales(id INTEGER PRIMARY KEY)')
reader.exec('COMMIT')
reader.close()
writer.close()
```

A writer may commit while a WAL reader holds an earlier snapshot.
Only one writer can hold the write transaction. Handle `SQLITE_BUSY`
by ending the conflicting transaction or retrying after it finishes.
End snapshots before truncating the WAL. Long-running snapshots can
prevent checkpoint progress. Both files can grow beyond 16 MiB. On
[eligible exFAT files](#bounded-file-io-and-page-caching-m16) they can
also exceed guest RAM. Use explicit closes and keep journals
beside their database. See the [storage contract](#storage-contract).

## Shared file mappings and multiple Node processes (M14)

The kernel backs shared regular-file views and descriptor I/O with the
same page-aligned frames. A mapping keeps the file alive across close.
Fork inherits shared frames, while private pages remain independent.
For the SDK limits see the [POSIX profile](posix-supported-profile.md).

The Node SQLite VFS combines per-connection bookkeeping with process
record locks. In DELETE mode, readers can coexist with one reserved
writer. Promotion to exclusive waits for readers to finish. In WAL mode,
each process maps the same `-shm` file. Record locks coordinate writers,
readers, recovery and checkpoints. The first process after a crash
discards any stale index so SQLite can reconstruct it from the WAL.
Applications must use the same path and leave all database descriptors
and sidecars under SQLite's control. The standalone shell still uses a
whole-file write lock and cannot join an active Node database.

### Tests

Run the suites separately from SrvrOS on Linux. Use the Node runtime
build prerequisites, host Python with SQLite 3.37 or newer and KVM
when available. The third command additionally needs the M9 compiler
tools and registry access described in [M12](#public-better-sqlite3-m12).

```sh
make -j2 test-node-wal-host
make -j2 test-node-wal NODE_APP_FLAGS=--kvm
make -j2 test-node-better-sqlite3 NODE_APP_FLAGS=--kvm
```

The [host test](../ports/srvros/sqlite/test_multi.c) links the prepared
SQLite engine to the same VFS. It checks lock promotion, an invalidated
snapshot, a WAL spanning multiple index regions, six parallel writers,
alias rejection and exclusion of a legacy whole-file writer. A separate
process test holds a snapshot over a commit, checks writer exclusion,
then exits during a write transaction. Its peer must acquire the released
lock and checkpoint only the committed increments.

The [offline workload](../tools/node_wal.py) uses a disposable copy of
`build/node-linux/wal.exfat` across three Q35 boots. The first uses 1536 MiB
for two Node runtimes. The recovery and audit boots use 768 MiB each.
The [ticket application](../ports/srvros/node/linux/runtime/wal/tickets.app)
exercises the following sequence.

1. A [C probe](../ports/srvros/node/linux/runtime/wal/shared.c) checks
   shared pages across fork, file I/O, private copies, permissions,
   split unmaps, sync and reopen. Two Node HTTP servers open both
   databases. A competing writer gets busy in each journal mode.
   The first desk sells a seat while the second holds a snapshot.
   A duplicate sale returns 409. After local readers finish, the remote
   snapshots alone block WAL truncation and a rollback-mode commit.
   The second desk ends its snapshots and sells seat 2. The first
   observes both sales and starts two uncommitted
   batches, one in WAL mode and one in DELETE mode. Small page caches
   force spills. The guest `sync` command flushes the dirty files with
   both transactions still open. The harness kills QEMU with SIGKILL.
2. On separate host copies, SQLite must find zero sales in the main
   file alone, exactly two sales with its WAL, and zero standby sales
   after replaying the hot rollback journal. The harness checks for
   uncommitted WAL frames and dirty standby pages before allowing the
   next boot. SrvrOS opens the original files, verifies recovery,
   commits new sales, checks a blocked checkpoint and retries it
   successfully after releasing the reader.
3. The guest audits both databases read-only. Python independently
   verifies integrity, identities and all 32 ticket BLOBs after each
   recovery boot. The last boot must preserve both database files
   byte-for-byte.

This tests loss of the guest process and RAM after a successful storage
flush. It does not establish durability during a torn write, a failed
flush, exFAT metadata replacement or physical power loss. The standalone
SQLite shell retains its original single-connection DELETE profile.

### M14 verification

The Linux host test and all three QEMU 10.2.1 KVM boots passed with
local changes on the [matched revisions](#verified-baseline). The
guest SDK probe passed. Two Node 24.16.0 processes served independent
HTTP ports and each committed one sale. After SIGKILL, host SQLite
3.46.1 found 18 WAL frames, recovered both sales and replayed the
standby journal. The guest recovered the same state, committed a
third regular sale and a first standby sale, then truncated the WAL.
A read-only reboot preserved both database files byte for byte.
A copy of the checkpointed volume passed `fsck.exfat -n`.

### M13 verification

The host stress test and three-boot offline test passed on the
[matched revisions](#verified-baseline) with local changes, QEMU 10.2.1
and KVM. Six threads committed 240 increments. Host SQLite 3.46.1
found 17 WAL frames after the forced stop and independently recovered
the single committed purchase. The final files held two regular sales
and one standby sale. The crash image and audited volume passed
`fsck.exfat -n`.

The online order test passed on three further boots. npm fetched both
pinned packages with HTTP 200 responses. After the guest rebuilt
better-sqlite3 13.2.0, the built-in binding kept its 200-order snapshot
while the addon committed order 201. A fresh read saw 201 orders.
The service checkpointed the WAL and returned to DELETE mode. Host
SQLite verified every receipt, and the final read-only audit and
`fsck.exfat -n` passed.

## Growing shared files and large WAL workloads (M15)

The [kernel file buffers](../kernel/src/memory/file_pages.inc) use
independent physical frames with a contiguous supervisor address for
ordinary reads and filesystem writeback. Each live content slot has a
virtual window sized from guest RAM. The kernel populates pages as needed
and publishes the shared page tables to existing process roots. Newly
created processes inherit them. Userspace sees only the frames mapped
for its requested file ranges. The SQLite VFS now grows `-shm` on
demand. Existing WAL readers retain their mappings as the writer adds
index regions. See the [mapping limits](posix-supported-profile.md#shared-regular-file-mappings).

Run these commands separately from the SrvrOS root on Linux.

```sh
make -j2 test-vmm-file-pages
make -j2 test-process-output
make -j2 test-node-wal-host
make -j2 test-node-large-wal NODE_APP_FLAGS=--kvm
```

The VMM test injects allocation failures during initial mapping and
growth across a page-table boundary. The process test checks gap zeroing,
short writes at `RLIMIT_FSIZE` above 17 MiB and preservation of earlier
data on allocation failure. The host SQLite test grows the index through
nine regions while retaining a snapshot. The offline
[QEMU harness](../tools/node_large_wal.py) uses a disposable copy of
a 256 MiB exFAT image. It boots with 2 GiB and then 1536 MiB of RAM.

1. A [guest probe](../ports/srvros/node/linux/runtime/wal/growth.c)
   extends a shared file across fork with `ftruncate`, positional and
   sequential writes, then verifies persistence after close and unmap.
2. Two [Node HTTP services](../ports/srvros/node/linux/runtime/wal/archive.app/archive.js)
   open a 4,608-record binary archive. A publisher updates every record
   while the report service holds the original snapshot. The report
   checks writer exclusion and snapshot stability, advances its snapshot
   and commits a review. The publisher verifies the review and syncs
   before the host forcibly stops QEMU.
3. Linux SQLite checks all original records in a copy of the main file
   and both commits in a separate copy with its WAL. The second guest
   boot recovers from the original disk, checkpoints, truncates the log
   and reopens read-only. Linux verifies every payload again.

The test covers a forced stop after sync. M15 used whole-file buffering and
writeback. See [M16](#bounded-file-io-and-page-caching-m16) for the current cache. Check free disk
space, keep transactions bounded and end long-lived snapshots regularly.

### M15 verification

The three host tests and both QEMU 10.2.1 KVM boots passed on the
[matched revisions](#verified-baseline) with local kernel, port and
test changes. The fork probe grew a
shared file beyond 17 MiB. The Node 24.16.0 publisher and report
service passed writer exclusion, snapshot, checkpoint contention and
commit visibility checks. After SIGKILL, Linux SQLite 3.46.1 verified
the old archive in the 18,923,520-byte database and both commits with
the 18,997,352-byte WAL. Its 4,611 frames used two 32 KiB index regions.
The second guest recovered and checkpointed all 4,608 records. The
read-only reopen and independent host check of every payload passed
with an empty or absent WAL. The checkpointed volume and a separate
capture from the forced stop both passed `fsck.exfat -n`.

The three-boot M14 ticket service regression also passed with the new
backing. Recovery retained both committed sales, discarded unfinished
WAL and rollback-journal changes, then accepted new sales. All 32
tickets matched and the read-only boot left both databases byte-identical.

## Bounded file I/O and page caching (M16)

The [descriptor cache](filesystem-drivers.md#cached-exfat-descriptors)
lets Node use ordinary SQLite reads, writes and syncs on eligible exFAT
files larger than guest RAM. The kernel shares 16 MiB of cached data
across processes. The database and WAL use this path. The WAL index
still uses shared mapped pages. SQLite's own page cache is separate.
The SDK heap now indexes reusable blocks by size and live allocations
by pointer. This avoids repeated scans through V8's allocations when
SQLite recycles large buffers.

Run the checks separately from the SrvrOS root on Linux.

```sh
make -j2 test-process-output test-syscall-io test-posix-heap
make -j2 test-exfat-stream
make -j2 test-node-cached-wal NODE_APP_FLAGS=--kvm
```

For a libc implementation-only change after a matched Node build,
add `NODE_RUNTIME_RELINK=1` to reuse the previous Node and V8 archives.
Run the normal build after any header, ABI, compiler, Node source or
port recipe changes affecting those objects.

The [test harness](../tools/node_cached_wal.py) uses a disposable copy
of a sparse 3 GiB exFAT disk with 64 KiB clusters. Both QEMU boots use
1 GiB of RAM and VirtIO block storage. Allow 7 GiB of host workspace
and use Python with SQLite 3.37 or later.

1. The [warehouse publisher](../ports/srvros/node/linux/runtime/wal/warehouse.app/warehouse.js)
   creates a strict table and inserts 17,408 tagged objects in the guest.
   Each object contains a 60,000-byte payload. The database uses 64 KiB
   SQLite pages and each service requests a 4 MiB SQLite page cache.
2. A second Node HTTP service holds a read transaction. It tests writer
   exclusion while the publisher holds an immediate transaction. The
   publisher replaces every payload and commits. The old reader blocks
   a truncating checkpoint. The reviewer verifies the old snapshot,
   opens a new snapshot and commits its own change.
3. The publisher verifies the review and syncs. The harness kills QEMU
   while both connections are open. It requires both file lengths to exceed
   guest RAM, streams the files off disk in clusters and verifies the old
   archive without the WAL and the new archive with it.
4. The second boot recovers both commits, checkpoints and reopens the
   database read-only for integrity and aggregate checks. Linux SQLite
   independently verifies every payload with an empty or absent WAL.

This forced stop follows successful sync. The test does not establish
safety under torn sectors, failed storage barriers or power loss during
a write. Long-lived readers can exhaust free disk space by delaying WAL
reuse. M16 still pinned shared views in RAM. See [M17](#demand-paged-shared-file-mappings-m17)
for the current behavior.

### M16 verification

Tested the local changes on the [matched revisions](#verified-baseline)
with Node v24.16.0, QEMU 10.2.1, Q35 and KVM. The run used
`NODE_RUNTIME_RELINK=1` with the rebuilt SDK and existing Node and V8
archives. The first guest created both files from scratch.

| Measured at the forced stop | Bytes |
| --- | ---: |
| Guest RAM | 1,073,741,824 |
| Main database | 1,141,243,904 |
| WAL with 17,411 frames | 1,141,465,192 |

Linux SQLite 3.46.1 verified all 17,408 original objects without the WAL
and all 17,408 updated objects with it. The second guest recovered both
commits, truncated the WAL and passed a read-only integrity check. A
fresh extraction on Linux found zero WAL bytes and verified every
updated object again. `fsck.exfat -n` reported a clean filesystem.

The host cache tests covered read hits, dirty eviction, retry after
insufficient space, shared reads, partial pages and shrinking followed
by growth. The fragmented exFAT test checked a backward seek after
warming the index. The heap tests also passed under AddressSanitizer
and UndefinedBehaviorSanitizer.

The QEMU SDK probes passed with the rebuilt libc. A rerun of the M15
archive harness using VirtIO block storage passed shared growth across
`fork`, the two-region WAL index check and cold recovery of all 4,608
records.

## Demand-paged shared file mappings (M17)

The [kernel pager](filesystem-drivers.md#demand-paged-shared-files)
shares the descriptor cache with `MAP_SHARED` views. Node's threaded
SQLite VFS implements version 3 mapped fetches. The default database
mapping limit remains zero. To opt in, run `PRAGMA mmap_size=1500000000`
on each connection. `PRAGMA srvros_mmap` reports two space-separated
integers, the largest mapped byte length and cumulative successful
fetches on the open handle. If a virtual range is unavailable, SQLite
can fall back to descriptor reads.

Run from a matched Linux checkout. The M16 disk and host prerequisites
apply. The Node build needs the updated SQLite compile flags and VFS.

```sh
make -j2 test-vmm-file-pages test-process-output test-user-fault test-process-private-lifecycle
make -j2 test-node-wal-host
make -j2 test-node-mapped-wal NODE_APP_FLAGS=--kvm
```

The [guest probe](../ports/srvros/node/linux/runtime/wal/demand.c)
uses a scratch file to force dirty eviction across fork, checks overlapping
offsets and protection changes, then verifies descriptor I/O, sync and
reopen. It also tests EOF padding, fault containment and mapped unlink.

The [Node services](../ports/srvros/node/linux/runtime/wal/warehouse.app/warehouse.js)
run the M16 warehouse transaction and recovery sequence. Both require a
successful database fetch from a mapping larger than guest RAM. SQLite
continues to select committed WAL frames through its WAL reader and
coordinates processes with a shared mapped index. Before Node recovery,
the probe maps the entire WAL read-only and checks each frame for a
nonzero page number and salts matching the header. It compares adjacent
commit frames by page and payload because FULL synchronization can
repeat the last frame for sector padding. The read-only Node audit
after checkpoint requires at least 17,408 successful mapped fetches.
The independent Linux checks cover every payload before and after recovery.

See the [supported profile](posix-supported-profile.md#shared-regular-file-mappings)
for address-space limits, error behavior and resident fallbacks. The
forced stop follows successful sync. It does not simulate torn sectors
or interrupted writes.

### M17 verification

The local changes passed on the [matched revisions](#verified-baseline)
with Node v24.16.0, Linux SQLite 3.46.1 and QEMU 10.2.1 Q35 with KVM.
Both boots used 1,073,741,824 bytes of guest RAM and a disposable 3 GiB
VirtIO exFAT image.

| Check | Observed result |
| --- | --- |
| Publisher and reviewer | Each reported a 1,141,243,904-byte view and 15 successful fetches before the update |
| Cold WAL scan | 1,141,465,192 bytes, 17,411 frames, two distinct commits |
| Read-only Node audit | 52,251 successful mapped fetches and a clean integrity check |
| Independent Linux checks | All 17,408 payloads matched each generation and the checkpointed copy |
| Final disk | Zero WAL bytes and a clean `fsck.exfat -n` result |

This run rebuilt the kernel, SQLite amalgamation and VFS and relinked
the existing matched Node and V8 archives. The incremental commands
below require an existing runtime with unchanged inputs outside SQLite.
Use the normal target above for a fresh build.

```sh
python3 ports/srvros/node/linux/runtime/graph.py
PATH="$PWD/build/v8/host/usr/bin:$PATH" ninja -j2 -C build/v8/src/out/out/Release \
  -f runtime.ninja obj/deps/sqlite/libsqlite.a
make -j2 test-node-mapped-wal NODE_RUNTIME_RELINK=1 NODE_APP_FLAGS=--kvm
```

## Platform dependencies after M17

### Thread capacity

The original kernel reserved eight worker slots, while libc had space
for sixteen pthread records. Node's platform scheduler and four V8
workers used five slots. The port reduced the upstream libuv pool from
four to two to fit. In QEMU, starting the pool with a file read and
holding one JavaScript worker open left the second worker failing with
`ERR_WORKER_INIT_FAILED` and `EAGAIN`.

The [shared limit](../shared/include/srvros/thread_limits.h) now allows
32 workers plus the initial thread as of [M33](#vite-8-with-native-rolldown-m33). The kernel, signal-frame
metadata checks and pthread implementation use that limit. Node uses
the upstream four-thread pool. The limit includes runtime workers and
unreaped thread records. Available memory can constrain creation earlier.
Use `make test-process-thread-ids` to check slot exhaustion, reuse and
fresh TLS. `make test-process-signal-public` checks signal rollback and
return on the initial thread and the last worker slot. The [runtime test](#integrated-node-runtime-m4) uses built-in
modules only. Addon isolation across workers remains unverified.

Reusing the original Node disk and 1 GiB Q35 configuration with only the
kernel replaced let the same failing application finish all four workers.
On the [matched revisions](#verified-baseline), QEMU 10.2.1 Q35 with
KVM and 768 MiB passed all five runtime cases and all twelve C/C++ SDK
cases in separate boots. The four JavaScript workers all reached the
barrier and exited successfully. The no-exceptions C++ case held sixteen
workers and aborted with error 11 and status 134 on the next construction.
A fresh C++ process then passed. The fixed kernel process table grew by
2,368 KiB across all 64 slots. The four-thread pool adds 16 MiB in stack
requests per Node process once the pool starts.

This incremental run rebuilt the kernel, SDK and libuv and relinked the
existing Node and V8 archives. The test ISO retained the M17 initramfs.
Build the kernel and Node together for deployment. The old kernel has
insufficient capacity for both default pools.

### Remaining work in priority order

1. **Package installation.** [M24](#filesystem-links-and-npm-workspaces-m24)
   tests local workspaces on ext2.
   [M25](#shebangs-and-npm-lifecycle-scripts-m25) runs executable bins
   and lifecycle scripts. [M26](#npm-exec-npx-and-global-packages-m26)
   tests global and cached command installs from the registry.
   [M27](#interactive-project-creation-m27) exercises interactive
   project creation. The exFAT toolchain still uses launchers.
   The [node-gyp implementation](../ports/srvros/node/linux/runtime/gyp)
   handles a subset of GYP. General actions, generators and library
   discovery need separate build-tool work. The guest linker needs
   support for the [M19](#c-exceptions-and-dynamic-tls-m19) unwind and
   TLS metadata before guest builds can enable C++ exceptions.

[M28](#internationalization-and-frontend-development-m28) enables
WebAssembly and ICU in the integrated runtime. The separate pre-V8 CLI
keeps its minimal build configuration.

## SDK dynamic linking (M18)

The port now compiles upstream Node's POSIX `DLib` implementation unchanged.
The [executable export hook](../ports/srvros/node/linux/runtime/addon.c)
provides Node-API, selected libc++ functions and SQLite symbols. ELF parsing,
dependency lookup, relocation, constructors, finalizers, handle management
and segment protections live in the [SDK](dynamic-linking.md). Node itself
continues to link statically. Other applications can use the same runtime
through `dlopen` or link against shared libraries at build time.

Run from the OS root using the M4 toolchain. Run the guest tests separately.
The integrated test includes the standalone checks.

```sh
make -j2 test-dynamic-link DL_FLAGS=--kvm
make -j2 test-node-dynamic NODE_APP_FLAGS=--kvm
```

The [invoice application](../ports/srvros/node/linux/runtime/dynamic/invoice.js)
loads `invoice.node` and the original M7 `totals.node`. Pricing crosses
two DT_NEEDED edges, first into `libprices.so` and then into a GNU-hash-only
`libscale.so` with no section headers. The app rejects an unresolved
import, computes two invoice lines, and commits both with `node:sqlite`.
A second guest reads the invoices and runs an integrity check. Linux
SQLite independently checks the two rows in the exFAT image.

### Replaying a previous C++ build

Use a trusted SrvrOS `better_sqlite3.node` from M12 and the matching
better-sqlite3 13.2.0 npm tarball. The [replay](../tools/dynamic_orders.py)
checks the tarball against the lockfile. It stages the JS and native
module on a new disposable disk without running install scripts.
For an online rebuild use the [M12 target](#public-better-sqlite3-m12).

```sh
python3 tools/dynamic_orders.py --iso build/node-linux/virtio.iso --kvm \
  --node build/node-linux/node.stripped --app ports/srvros/node/linux/runtime/better/orders.app \
  --addon /path/to/better_sqlite3.node --package /path/to/better-sqlite3-13.2.0.tgz
```

### M18 verification

On the [matched revisions](#verified-baseline), Linux QEMU 10.2.1 Q35
with KVM passed the following checks.

| Workload | Result |
| --- | --- |
| SDK, 768 MiB | Dynamic lookup, promotion, provider retention, thread errors, rollback, eight reopen cycles and constructor/finalizer order passed |
| Link-time dependencies | Missing libscale.so exited 127 before main. The complete image read imported data and called a shared function before main |
| Invoice application, two 768 MiB boots | 2,625 and 900 cents persisted and matched Linux SQLite |
| Existing C++ addon, three 1 GiB boots | 200 orders with savepoint rollback, HTTP 200/409/409/201, mixed WAL snapshot, read-only audit of 201 orders with both bindings |
| Host verification | Integrity, foreign keys, inventory and every receipt matched before and after the HTTP service. The read-only audit left the database unchanged |

The standalone SDK target also passed with no Node executable on the
test disk. All twelve existing C/C++ SDK cases and the five Node runtime
cases passed, including the four-worker check. The Node runtime cases
used the same harness assertions over a VirtIO disk.

This was an incremental rebuild of the SDK, Node binding object,
executable exports and test libraries. The other Node and V8 objects
were reused. The isolated test ISO used the sixteen-worker kernel and
M17 initramfs. The app disks carried the rebuilt binaries. The cached
SrvrOS addon SHA-256 was
`176e09a1433da1c01a5a97f0ca3d7a5ee6fd3a86f7fad2eb190cebda0385b3bf`.
No fresh npm install, third-party rebuild or physical boot was performed.

## C++ exceptions and dynamic TLS (M19)

The [C++ SDK](cxx-sdk.md) now builds LLVM libunwind and libc++abi's
exception runtime from Zig 0.15.2. The [loader](dynamic-linking.md)
publishes unwind headers for the executable and its dependencies, resolves
dynamic TLS and retains a library while a C++ thread destructor needs it.
Node uses the same runtime as standalone SDK applications. The executable
supplies the exception ABI and standard exception types once per process.

Run the following targets separately from the SrvrOS root with the M4
toolchain. The second test includes the standalone cases. Both run offline.

```sh
make -j2 test-cxx-dynamic DL_FLAGS=--kvm
make -j2 test-node-exceptions NODE_APP_FLAGS=--kvm
```

The [pricing addon](../ports/srvros/node/linux/runtime/exceptions/quotes.cc)
imports a thread-local counter and calls a [shared library](../tools/dl/quote.cc)
through DT_NEEDED and `$ORIGIN`. Two typed C++ exceptions unwind into
the addon. It converts them to JavaScript `RangeError` objects before
returning through Node-API. Keep exceptions inside C++ code compiled
with unwind support. The Node and V8 archives retain their original
exception-disabled build. The Linux-hosted SDK builds this addon with
Zig and LLD. The guest node-gyp Clang/TinyCC profile still excludes
exceptions and dynamic TLS.

### M19 verification

On Linux QEMU 10.2.1 Q35 with KVM, the [standalone probes](../tools/dl/build.mk)
passed with 768 MiB and the [application harness](../tools/node_exceptions.py)
used two 1 GiB boots.

| Workload | Observed result |
| --- | --- |
| Static C++ | Nested throw, rethrow via `exception_ptr`, RAII, vector bounds, caught `std::system_error` at the thread limit and successful retry |
| Runtime loading | Three load cycles, separate aligned TLS for two workers and the main thread, both thread destructors before local-static and global destruction, eventual unmap |
| Startup linking | Library used the executable's exported TLS counter. The main thread caught the imported exception and drained TLS before local-static and global destruction |
| [Worker batch](../ports/srvros/node/linux/runtime/exceptions/batch.js) | Each worker ended at sequence 103 with three cleanups. Main stayed at 100 and remained usable after both joins. SQLite committed 3,525 cents |
| [HTTP service](../ports/srvros/node/linux/runtime/exceptions/server.js) | After reboot both invalid orders returned 422 with the total unchanged. The next order returned 201. Linux SQLite verified all three rows, 4,125 cents and integrity |

This run rebuilt the SDK, application executables, Node export hook and
test libraries. It relinked the M18 Node and V8 archives and used the
sixteen-worker kernel and M17 initramfs with fresh application disks.
All twelve SDK regression cases passed. The two uncaught exceptions
reported the expected types and exited 134. All five existing Node
runtime checks passed on VirtIO, including four concurrent workers.
The M18 invoice application passed. The [M18 replay](#replaying-a-previous-c-build)
used the cached SrvrOS better-sqlite3 13.2.0 addon. Both SQLite bindings
saw 201 orders. This replay skipped installation and compilation.
No physical boot was performed.

The separate libc declaration audit still reports 37 names. Of these,
29 are exported by `libdeskruntime.a` and eight are macros or language
syntax matched by the scanner. The SDK archives supplied the checked
loader, TLS, exception and unwind entry points.

## Private memory and guarded stacks (M20)

A libuv pool requests four 8 MiB stacks. Previously every writable
anonymous page was backed immediately, including untouched stack space.
The [kernel](../kernel/src/process_demand.inc) now installs private
zero-filled pages on first access. The [SDK](posix-supported-profile.md#private-memory)
adds pthread guards and releases whole pages from large heap allocations.
M20 retained the existing libuv pools and the then-current limit of
16 workers, later raised in [M33](#vite-8-with-native-rolldown-m33).
No Node or V8 source changes are needed to obtain the memory savings.

Run these targets separately from the matched OS tree. The application
and C probe run offline. Omit `--kvm` for software emulation.

```sh
make -j2 test-node-memory NODE_APP_FLAGS=--kvm
make -j2 test-node-memory NODE_APP_FLAGS="--kvm --late-pool --memory 640"
make -j2 test-node-wal NODE_APP_FLAGS=--kvm
```

For a comparison, preserve the M19 Node executable and the corresponding
VirtIO-enabled OS ISO outside the build output before rebuilding. Use
the same guest RAM and acceleration for both boots.

```sh
make -j2 test-node-memory \
  NODE_APP_FLAGS="--kvm --baseline-iso /path/to/m19.iso --baseline-node /path/to/m19-node"
```

The [guest probe](../tools/anonymous.c) reserves 320 MiB, touches two
pages and checks the exact resident-page delta. It verifies fork isolation,
read-only and unmapped faults, 550 protection cycles, fixed-address
decommit, discard, syscalls into untouched buffers, break shrink and
regrowth, sparse `calloc` and `realloc`. A child writes below an 8 MiB
pthread stack and must die from `SIGSEGV`. The parent creates and joins
20 workers and checks resident memory during and after each lifetime.

The [sales application](../ports/srvros/node/linux/runtime/memory/report.js)
runs two Node processes with independent libuv pools and SQLite connections.
The writer imports 2,048 sales and the reader archives 64 department totals
with gzip. At the measurement point the reader holds a WAL snapshot and
publishes its RSS by atomic rename. The writer samples its own RSS before
committing a price update. The reader sees the old total until its next
transaction. The [Linux harness](../tools/node_memory.py) checks the gzip
contents, every persisted sale and SQLite integrity on both disks.

`process.memoryUsage.rss()` reads the [libuv hook](../ports/srvros/node/linux/runtime/platform.c)
backed by the kernel's tracked user frames. The two samples are taken at
one synchronization point. They include resident executable, stack, TLS
and heap pages. They exclude cache aliases, kernel allocations and unused
reservations. Peak RSS and whole-VM RAM are outside this measurement.

The default run starts the pools with async file metadata requests before
opening SQLite. With `--late-pool` the first gzip operation starts the
pools after opening SQLite. This exposed a hardware Accessed bit difference
between copies of the kernel's top-level file-buffer entry. The scheduler
refused to start a worker because the active root differed by bit 5.
[File-buffer publication](../kernel/src/memory/file_pages.inc) now sets
that bit before sharing the entry with other roots. The active-root
comparison remains byte-exact and performs no stores.

### M20 verification

Linux QEMU 10.2.1, Q35 with KVM, VirtIO disk and 1,024 MiB of RAM.
The [matched revisions](#verified-baseline) include the local milestone
changes. The paired run used the M19 kernel and executable saved before
the changes and the M20 kernel and relinked executable. Both retained
the same M17 initramfs and Node v24.16.0 and V8 target archives. Each
boot used a fresh application disk. The SDK libraries, allocator,
pthread code, kernel and executable were rebuilt on Linux.

| Process at the WAL snapshot | M19 RSS in bytes | M20 RSS in bytes |
| --- | ---: | ---: |
| Writer | 153,010,176 | 107,823,104 |
| Reader | 154,320,896 | 109,559,808 |
| Combined | 307,331,072 | 217,382,912 |

The reduction was 89,948,160 bytes (85.78 MiB, 29.3%). A separate
640 MiB guest with `--late-pool` reported 217,161,728 bytes combined.
All three boots verified the original snapshot, updated sales and
compressed archive. These are individual runs. Timing and garbage
collection can change the exact counts. No physical boot was performed.

The [ticketing application](../tools/node_wal.py) passed over three boots.
After a forced stop, Linux recovered both sales from 18 WAL frames.
SrvrOS rolled back an uncommitted transaction, checkpointed new sales
and reopened both databases read-only. Linux verified all 32 tickets.
All 12 C++ SDK cases passed. The M19 HTTP application rolled back two
native exceptions and committed the next request. Linux verified the
three rows, their total of 4,125 cents and SQLite integrity.

## Event delivery and asynchronous I/O (M21)

The [kernel queue](../kernel/src/process_events.inc) keeps a persistent set
of native descriptors per loop. TCP state changes use a handle index.
A pending bit per registration coalesces notifications. Each wait rotates
through the original candidates at most once, checks the descriptor
generation, and puts still-ready entries at the tail. A wait copies out
only ready records, up to 64 per call. The network worker handles receive
service. Checking readiness no longer polls the device for every watched
socket. A validated TCP slot hint falls back to a search on collisions.
Simple pipes use handle-specific notifications. Duplex pipes share
one group. PTYs, UDP, listeners and (since M27) console handles share another. The
legacy POSIX poll array remains limited to 64 interests.

The [target backend](../ports/srvros/node/linux/runtime/events.c) preserves
the POSIX libuv loop layout. It registers changes from the watcher queue,
invalidates stopped descriptors in the active batch and dispatches pending
signals last. A coalesced child exit wakes the loop after publication of
a reapable child. This removes the 20 ms child-status timer. The ordinary
libuv worker pool uses the async pipe for file and compression completions.
The SDK also provides an independent [ordered file queue](posix-supported-profile.md#persistent-events-and-file-completions)
for native programs. Both paths use worker threads for regular files.
M21 retained the existing `fs.watch` sampling until M22. The Linux
epoll compatibility layer remains separate.

The process descriptor limit grew from 67 to 128 and the system TCP
table from 32 to 128 slots. Pending handshakes, closing connections and
other processes also use TCP slots. The pending accept queue remains
eight entries. The 64 kernel event queues and larger tables increase
kernel BSS from 60,458,632 to 67,416,968 bytes (6.64 MiB additional).
This is a fixed cost even with no Node processes.

### Replay

Build in the matched OS tree. Preserve the M20 ISO and executable outside
the build directory before upgrading if a comparison is desired. Rebuild
the target libuv archive for M21. A relink alone would reuse the old
poll backend. Run each target separately.

```sh
make test-event-queue
make -j2 test-node-events NODE_APP_FLAGS=--kvm
make -j2 test-node-events \
  NODE_APP_FLAGS="--kvm --baseline-iso /path/to/m20.iso --baseline-node /path/to/m20-node"
```

The [host test](../tools/test_event_queue.c) counts readiness probes after
registration and injects a wakeup at wait enrollment. The
[guest probe](../tools/events.c) checks timeout, rotation, descriptor
reuse, hangup and asynchronous read, write and sync. It exercises a full
16-slot queue, close after submission, failed writes, cross-thread queue
closure, fork isolation and child notification before nonblocking reap.

The [catalog server](../ports/srvros/node/linux/runtime/events/catalog.js)
writes a 256-part inventory to exFAT. The [Linux harness](../tools/node_events.py)
opens independent HTTP keep-alive sessions through loopback-only QEMU
forwarding. After 24 sessions it warms up for 12 seconds, then measures
five consecutive idle periods of approximately three seconds. Each
sample uses the difference in `process.cpuUsage()` user plus system
microseconds divided by elapsed monotonic microseconds. The reported
median measures the whole Node process as a percentage of one vCPU.
QEMU host CPU and other guest tasks are outside this measurement.

After sampling, the client opens the remaining sessions and submits all
catalog requests before reading any replies. Each handler uses an async
positional read on one shared file and asynchronous gzip. Linux checks
the original session ID, every decompressed inventory and the server's
live session count. Connections are established sequentially. This
measures sustained concurrency, without claiming a connection rate or
the maximum possible simultaneous sessions.

### M21 verification

Linux QEMU 10.2.1 with KVM, Q35, one vCPU, 1 GiB RAM, e1000 and a fresh
VirtIO exFAT disk per boot. The [matched revisions](#verified-baseline)
include local changes. The comparison used the saved M20 ISO and Node
executable and a rebuilt M21 kernel, SDK and bundled libuv. The M21
executable was relinked with the existing Node v24.16.0 and V8 target
archives. Both ISOs used the same M17 initramfs. No hardware boot was
performed.

| Catalog workload | M20 | M21 |
| --- | ---: | ---: |
| Concurrent sessions with verified responses | 32 | 96 |
| Median idle process CPU with 24 clients | 1.25462% | 0.40958% |
| Range across the five samples | 1.23–1.33% | 0.35–0.48% |

The final run served three times as many clients and reduced median idle
CPU by 67.4% relative to M20. Startup activity varied widely in the
initial runs without warm-up. An earlier warmed comparison before the
TCP lookup and pipe wakeup refinements measured 1.232% and 0.290%.
The percentages describe these runs and depend on scheduling and GC.

The SDK probe passed in QEMU. Separate regression boots exercised
the DNS mirror including NXDOMAIN, HTTP journal, file watching and
persisted contents, all five Node runtime cases including four concurrent
JavaScript workers, and the two-process WAL report with 2,048 sales.
Linux checked all 64 compressed department totals.

## Native filesystem notifications (M22)

The [filesystem dispatcher](../kernel/src/fs/filesystem.c) reports
namespace and metadata changes. The process file path reports writes and
truncation as visible data changes, independently of later writeback.
[Kernel subscriptions](../kernel/src/process_watch.inc) filter paths at
component boundaries and deliver relative names through the M21 event
wait. A recursive watch takes a single subscription even when directories
are created after registration. See the [SDK contract](posix-supported-profile.md#filesystem-notifications)
for capacity, overflow and removal semantics.

The [libuv backend](../ports/srvros/node/linux/runtime/watch.c) consumes
up to 64 records per loop turn. It resolves the watch ID again for each
callback so a callback can close other handles safely. Content and
attribute changes produce `change`. Entry creation, deletion, movement
and replacement produce `rename`. Watch a containing directory to track
editors that save via atomic replacement. A watch on the original file
detaches on replacement. A queue overflow reports `ENOSPC` to affected
watchers. Reopen them and reconcile from disk.

Both `fs.watch` and `fs.promises.watch` select native recursion in the
[target builtins](../ports/srvros/node/linux/runtime/js2c.py).
The old 100 ms watcher and its seeded stat request are gone. Node's
explicit `fs.watchFile` and libuv's `uv_fs_poll` retain polling semantics.
These are local filesystem notifications. There is no guarantee of one
event per write, detection of individual mapped stores, detection of
out-of-band disk edits or exact Linux event ordering. M22 reserved
about 1.27 MiB of additional BSS for subscriptions and records.
[M23](#linux-inotify-and-large-directory-trees-m23) added the Linux
interface and moved the pools to registration-time allocation.

### M22 verification

Run from the OS tree with the M4 Linux toolchain. A normal runtime build
regenerates the target builtins and libuv. A relink of pre-M22 archives
alone skips both changes.

```sh
make -j2 test-event-queue test-filesystem test-file-stream test-syscall-io
make -j2 test-node-watch NODE_APP_FLAGS=--kvm
```

The [QEMU harness](../tools/node_watch.py) ran on Q35 with KVM, 1 GiB
of RAM and a temporary VirtIO exFAT disk. The [native probe](../tools/watch.c)
verified child isolation and wakeup, retry after failed copyout, removal,
chmod, overflow and recovery. [Node checks](../ports/srvros/node/linux/runtime/watch/changes.js)
covered missing paths, a same-size write, a file created and removed before
the loop ran, both rename names, Buffer encoding, close during delivery,
abort, replacement, overflow and nonpersistent exit.

The [inbox application](../ports/srvros/node/linux/runtime/watch/inbox.js)
subscribed before starting a separate Node producer. A shallow callback
saw the new directory. The recursive async iterator received three
published JSON orders underneath it. Linux verified the flushed report
after VM shutdown, with 5 coffee and 12 tea units.

The compiled `libuv.watch.o` referenced the three native watch calls
and had no stat, timer or poll dependencies. Separate VirtIO regression
boots passed the DNS mirror, NXDOMAIN, HTTP journal with file change
delivery, disk readback, SDK event probe and 96 concurrent HTTP catalog
sessions. The journal received two change events for a single append,
so consumers should tolerate repeated notifications.

This incremental qualification rebuilt the kernel, SDK, target libuv and
embedded JavaScript, reused the other matched Node and V8 objects and
retained the earlier M17 initramfs. The Linux host sources and upstream
checkout were unchanged.

## Linux inotify and large directory trees (M23)

The [SDK inotify API](posix-supported-profile.md#linux-inotify) uses
[native file descriptions](../kernel/src/process_inotify.inc). Reads
sleep on the descriptor wait queue and consume complete Linux records.
The SDK loader also exports all four inotify entry points to native addons.

The [shared watch index](../kernel/src/process_watch.inc) hashes each
path prefix once per change. It looks up matching subscriptions for each
component. A directory move or unmount may still visit all allocated
slots to update descendants. The [libuv backend](../ports/srvros/node/linux/runtime/watch.c)
indexes handles by watch ID and dispatches up to 64 events per turn.
Node retains native recursive watches. Linux inotify clients can add
each directory to a single descriptor.

| Limit | M22 | M23 |
| --- | ---: | ---: |
| Watch slots across the system | 256 | 4,096 |
| Watch streams | 16 | 32 |
| Pending records per stream | 64 | 1,024 |
| Pending records across all streams | 1,024 | 4,096 |

The kernel allocates blocks of 64 slots at registration and recycles
them on the producer path without allocating. Last stream close returns
the blocks to the kernel heap. Kernel BSS fell from 68,752,072 to
67,437,064 bytes. This measures static storage only. A heavily watched
system can use more memory than M22. Overflow signals applications to
rescan and reconcile state.

### M23 verification

Run the targets separately from the OS tree with the M4 toolchain.

```sh
make -j2 test-event-queue test-filesystem test-event-adapters
make -j2 test-node-inotify NODE_APP_FLAGS=--kvm
make -j2 test-node-watch NODE_APP_FLAGS=--kvm
```

The [test harness](../tools/node_inotify.py) fetches Chokidar 4.0.3
and readdirp 4.1.2 from the public npm registry. It checks pinned SHA-512
digests on every run and caches the original archives under
`build/node-linux/watch-packages`. It stages package files and licenses
on a disposable exFAT disk without running lifecycle scripts. Subsequent
runs can use the cached archives offline.

The host exercised all 4,096 subscriptions, allocation failure, copyout
retry, overflow recovery and final cleanup. In Q35 KVM with 1 GiB RAM
and VirtIO storage, the [SDK probe](../tools/inotify.c) verified aliases,
nonblocking mode, poll, epoll, FIONREAD, scatter reads, move cookies,
one-shot watches, masks, child wakeup and automatic removal. It registered
512 directories at once, queued 1,024 removal records and verified a
single overflow marker followed by fresh delivery.

The [inventory service](../ports/srvros/node/linux/runtime/watch/inventory.js)
used Chokidar with polling disabled. Its initial inventory contained
512 stock files under 32 regions and 512 stores. Chokidar listed 546
watched directories including the parent. A [Node-API addon](../ports/srvros/node/linux/runtime/watch/inotify.c)
opened an inotify descriptor for the receiving store. Node read both
rename records with the same nonzero cookie. The event-driven total
and a fresh readdirp audit agreed on 520 units.

The Linux incremental build refreshed the SDK, kernel, bundled libuv,
Node executable and addon. It reused the matched M22 builtins, other
Node and V8 objects and M17 initramfs. The upstream checkout stayed
at `c7d10158bc31036de6783d66beaaaf551e3167aa`.

## Filesystem links and npm workspaces (M24)

The [ext driver](../kernel/src/fs/ext2_write.inc) inserts a new name
and updates the inode link count in one metadata transaction. VFS aliases
share an inode number and one open content object. Separate opens retain
their own offsets. Removing one name transfers live descriptions and
direct watches to a surviving alias. Renaming one hard link onto another
link to the same inode succeeds without changing either name.

The SDK exposes link operations through libc and the dynamic loader.
The kernel resolves symlink targets before opening or creating files,
preserves final links for entry operations and reports loops. See the
[filesystem profile](posix-supported-profile.md#filesystem-links) for
mount, permission and resolution limits. The existing libuv filesystem
backend needs no workspace-specific changes.

### M24 verification

Run the following targets separately from the OS tree with the Linux
Node build prerequisites, QEMU and e2fsprogs installed.

```sh
make -j2 test-ext2-write test-ext4-links test-event-queue test-process-output
make -j2 test-node-workspaces NODE_APP_FLAGS=--kvm
```

The [harness](../tools/node_workspaces.py) uses Q35, 1 GiB RAM and
two VirtIO disks. It stages Node, npm and the shell on exFAT. A separate
32 MiB ext2 volume holds the [workspace sources](../ports/srvros/node/linux/runtime/links/repo).
The fixture contains no prebuilt links, node_modules or lockfile.
Everything needed for installation is local.

The [SDK probe](../tools/links.c) exercises directory-relative operations,
following and preserving symlinks, physical CWD, link counts, inotify
identity and last-unlink lifetime. The [Node application](../ports/srvros/node/linux/runtime/links/links.js)
uses promise-based filesystem calls and `fs.watch` to observe an append
through a different hard link. It checks dangling targets, resolution
loops, exclusive creation, rename and cross-mount rejection.

The guest runs the bundled npm CLI with these arguments.

```sh
npm -C /vol install --offline --no-audit --no-fund --no-progress
npm -C /vol run report --workspace=@market/report --offline --no-progress
```

npm installed two scoped packages and created a third symlink at
`node_modules/.bin/market-report`. The workspace script ran Node through
that bin link. The [sales report](../ports/srvros/node/linux/runtime/links/repo/packages/report/report.js)
loaded `@market/price`, totaled two order lines and hard-linked a snapshot.
The harness syncs and unmounts the disk before a read-only remount.
A fresh Node process verifies npm lockfile entries, physical paths,
package resolution, the shared inode and a total of 1,167 cents.
Linux checks the unmounted image with `e2fsck -fn` and independently
reads the JSON with `debugfs`. Both checks passed. An earlier interactive
run printed the total but did not return an npm exit receipt. The offline
replay and the full fresh-disk run both exited cleanly with progress
disabled. M25 reproduced a similar stall and fixed a POSIX nonblocking
wait race.

Host tests also exercised hard-link insertion, removal, replacement and
remount on ext2, ext3 and ext4 at 1, 2 and 4 KiB block sizes. The guest
workspace was tested on ext2.

The Linux incremental build refreshed the SDK and kernel and relinked
Node 24.16.0 against the matched Node, V8 and libuv objects. It reused
the M17 initramfs. This test covers local workspace installation with
npm 11.13.0 and explicit Node invocation. It does not exercise registry
fetching, native builds or direct shebang execution.

## Shebangs and npm lifecycle scripts (M25)

The [process loader](../kernel/src/process.c) handles interpreter lines
for monitor commands, spawn and exec replacement. The interpreter gets
the invoked script path, including any npm bin alias. Each layer goes
through executable lookup and permission checks. See the
[script profile](posix-supported-profile.md#script-execution) for the
four-layer limit, 255-byte line limit and supported `env -S` syntax.
The shell follows links when searching PATH. The guest's
[`env`](../userspace/env/env.c) uses `execvp` so the interpreter inherits
the same PID, environment and redirected descriptors.

The workspace exposed a race after a successful script exit. On a replay
the shell had exited and was still waitable, but npm's active queues had
consumed the child event. A POSIX `waitpid(WNOHANG)` could return zero
when another thread held the I/O gate. With no further child exit, libuv
could then sleep indefinitely. The [wait syscall](../kernel/src/arch/x86_64/syscall.c)
now serializes the POSIX status check even under contention. WNOHANG
still returns immediately for a live child once the check runs. Native
polling callers retain their deferred retry behavior. The
[host regression](../tools/test_syscall_io.c) models a waitable child
and an occupied gate.

### M25 verification

Run the host and guest checks separately from the OS checkout.

```sh
make -j2 test-process-loader test-process-service test-process-spawn-failure \
    test-process-private-spawn test-syscall-io test-shell-quoting
make -j2 test-node-shebang NODE_APP_FLAGS=--kvm
```

The guest target extends `test-node-workspaces` and uses the M24 disk
layout. It adds the rebuilt shell, `env` and an [SDK program](../tools/shebang.c)
that exercises nested scripts, CRLF, spaces and empty arguments,
PID preservation, shell exit status and failed exec rollback. The
[harness](../tools/node_workspaces.py) packs semver 7.7.4 from the
pinned npm distribution into a deterministic local tarball. npm 11.13.0
installs it and both scoped workspaces offline on ext2. npm creates
the bin links and sets executable modes in the guest.

* `postinstall` runs `market-prepare` via `#!/usr/bin/env -S node --no-warnings`
  and checks the option, package name, event and working directory.
* A monitor launch of `/vol/node_modules/.bin/semver -i minor 2.4.1`
  checks direct execution. The `prereport` hook redirects a second
  semver result to a file.
* `npm -C /vol run report --workspace=@market/report --offline --no-progress -- "west branch"`
  runs the [report](../ports/srvros/node/linux/runtime/links/repo/packages/report/report.js)
  by its bin name. It checks the single argument and previous hooks,
  loads the sibling package, snapshots the 1,167-cent total and runs
  semver with Node's `execFile`. A `#!/bin/sh` post-hook records the event.
* `npm run publish-check` exercises the failure path without publishing
  anything. Its pre-hook exits with status 17. The harness checks npm's
  own exit status, and the verifier checks that the main and post scripts
  left no marker.
* The read-only remount checks the lockfile, links, hook output and
  snapshot. Linux runs `e2fsck -fn` and reads the JSON with `debugfs`.

Two fresh Q35/KVM runs completed the report, returned npm status 0,
passed the read-only remount and passed both Linux checks. The second
run added the failing pre-hook. The monitor recorded npm status 17
and the verifier found no marker. Separate image builds confirmed
that the npm, node-gyp and C++ disks include the updated `sh` and
`env` executables.

The incremental Linux build used the M25 kernel and userspace tools,
the M17 initramfs and the existing M24 Node 24.16.0 binary. No change to
upstream Node, npm or semver is required. The test uses local inputs.
Registry access and native builds have separate tests. exFAT lacks the
links npm needs for this layout, so the older exFAT toolchain test
retains its launcher.

## npm exec, npx and global packages (M26)

Run `make -j2 test-node-npm-exec NODE_APP_FLAGS=--kvm` from SrvrOS
with e2fsprogs and access to registry.npmjs.org. The
[harness](../tools/node_npm_exec.py) uses copies of the two disks made by
`make -j2 node-npm-exec-image`. The earlier `test-node-cli` target is a
separate bootstrap test.

### Using the disks

Use `build/node-linux/virtio.iso` with Q35, 1536 MiB RAM, e1000 user
networking, a VirtIO RNG device and two modern VirtIO block devices.
Attach `build/node-linux/cli.exfat` first. For the second disk make a
writable copy of `build/node-linux/cli-seed.ext2` and retain that copy
between boots. The image target regenerates the seed. At the monitor run

```text
mount -w ext2 virtio1 /vol
run /fat/bin/sh
```

Inside the shell, the [profile](../ports/srvros/node/linux/runtime/npm/cli/profile)
puts the global bin directory on PATH and changes into the release
project. Source it again in each new shell.

```sh
source /vol/profile
npm install -g semver@7.7.4 --no-audit --no-fund
semver -i minor 1.0.0
npm exec --offline -- semver -r '^2.0.0' 1.5.0 2.3.4 3.0.0
npx --yes json5@2.2.3 -o input.json "release plan.json5"
node plan.js
npm uninstall -g semver --offline
```

After exiting the shell, run `sync` and `unmount /vol` at the monitor.
This image sets npm's built-in `prefix=/vol/global` and
`cache=/vol/cache`. Both need writable storage with symlink support.
The prefix holds `lib/node_modules` and `bin`, while the cache holds
downloaded archives and the separate `_npx` install trees. User npmrc,
environment and command-line settings retain their normal priority.
On other media set `npm_config_prefix` and `npm_config_cache` to paths
on a suitable mounted volume and add the prefix's `bin` to PATH. The
exFAT-only compiler images still have their M8 launcher limitations.

### Runtime changes

The [launcher](../ports/srvros/node/linux/runtime/npm/main.c) serves
both names. It selects npm's own `npm-cli.js` or `npx-cli.js` and passes
arguments through. The shell removes quotes from the executable word
before lookup, including the quoted names produced by libnpmexec.
In the bundled [libuv port](../ports/srvros/node/linux/runtime/runtime.patch),
`uv_fs_utime` and `uv_fs_futime` use the SDK's `utimensat` and
`futimens`. This lets npm maintain directory locks while installing to
the npx cache. The verifier checks inode stability and whole-second
timestamp changes. Updating a symlink's own timestamps with `lutimes`
remains unsupported in this backend.

The [VFS](../kernel/src/vfs.c) enumerates live nodes in slot order.
Deleting a file compacts the index of live nodes, which used to change
the meaning of another directory's saved position. Recursive npm cleanup
could then skip files and leave a hidden package directory behind.
[Directory reads](../kernel/src/process.c) now resume by stable slot
number. Root namespace aliases have their own fixed range of positions.
The [host check](../tools/test_vfs_time.c) pauses enumeration and removes
3,000 entries. The guest reads one name at a time while deleting a file
outside the open directory.

Node's synchronous recursive removal uses libc++ `remove_all`. It
calls `unlinkat` before closing the directory stream. SrvrOS now
retains the [removed directory identity](posix-supported-profile.md#directory-streams)
through the last close. The guest checks removal, pathname reuse and
recursive `fs.rmSync`. The [host checks](../tools/test_process_output.c)
also cover rollback and refusal to traverse a replacement directory
using the old descriptor.

### M26 verification

The first boot starts with empty global and cache directories. It
requires successful HTTPS downloads of semver 7.7.4 and JSON5 2.2.3,
then converts a JSON5 release plan using npx. Linux independently reads
both cached archives with `debugfs` and compares their SHA-512 digests
with the pinned registry integrity values.

The second boot uses a fresh copy of the system applications disk,
the same ext2 data disk and no NIC. The
[release planner](../ports/srvros/node/linux/runtime/npm/cli/release/plan.js)
runs `npx --offline -p` to parse a filename containing a space and
`npm exec --offline` to select eligible versions with the global semver
CLI. A direct child invocation proposes the next patch. The guest
checks package locations, executable symlinks, lock cleanup, project
isolation and global removal. Linux checks the unmounted volume with
`e2fsck -fn` and reads the saved selection.

The clean two-boot run passed on Q35/KVM with Node 24.16.0 and npm
11.13.0. Both registry tarballs returned HTTP 200. The saved selection
was `2.5.1` for `west branch`, with next patch `2.5.2`. Global uninstall
left neither a bin link nor a hidden retirement directory. The cached
JSON5 installation remained available. All five filesystem checks passed.

The incremental Linux build used local changes on SrvrOS
`833cdd65224c33bfea90968fca85448f8ed33cca`, SrvrPorts
`d1868d11259b5c72c0c93de617ab3ff37a00906a` and the unchanged Node pin
`c7d10158bc31036de6783d66beaaaf551e3167aa`. It rebuilt the kernel,
shell, npm launcher and bundled target libuv, then relinked Node with
the existing matched Node and V8 archives. The test ISO reused the M17
initramfs. The run used public packages and explicit install consent
with `--yes`. Private registries and interactive prompts were outside
this test.

## Interactive project creation (M27)

Run `make -j2 test-node-scaffold NODE_APP_FLAGS=--kvm` on Linux
with e2fsprogs and access to registry.npmjs.org. The
[harness](../tools/node_scaffold.py) boots the M26 CLI disk with a
fresh 64 MiB ext2 workspace on Q35 with 1536 MiB RAM. It sends each
answer over the serial console only after matching the prompt. Package
install prompts must identify the requested name and version.

For a manual session, use the [M26 disks](#using-the-disks) and start
the shell after mounting the writable workspace. Use a new directory
for each project. For example, in the shell run

```sh
cd /vol
node -e "require('node:fs').mkdirSync('project')"
cd project
npm init
cd /vol
npx create-vite@6.5.0 web
npm create vue@3.12.0 -- vue-app --default
```

Confirm the package versions before installing. In Vite press Return
to select Vanilla, then Down and Return to select JavaScript. For
serial input use a terminal that transmits CR on Return. Sending LF
alone produces a different key in raw mode. npm can reuse installed
initializers without prompting again.

### Console and locale

The [event queue](../kernel/src/process_events.inc) accepts console
descriptors. Keyboard input and UART receive interrupts already wake
the same group as PTYs. The queue now samples the input buffers without
consuming data. An empty nonblocking raw read returns `EAGAIN`, so a
second reader cannot strand the event loop after a readiness notification.
The [console TTY](../kernel/src/arch/x86_64/syscall.c) applies `ICRNL`
when requested. PS/2 and USB HID Return generate CR and the serial
driver preserves CR. Kernel readers such as the monitor keep their
newline convention.

M27 defaulted `LANG` to the SDK's C locale in the
[npm and npx launcher](../ports/srvros/node/linux/runtime/npm/main.c).
M28 removes that default. The locale name `C` is invalid for
`Intl.getCanonicalLocales`. When no locale is supplied, create-vue
can now use the runtime's default locale.

### M27 verification

The Q35/KVM run passed with Node 24.16.0 and npm 11.13.0. The Linux
build used local changes on SrvrOS
`833cdd65224c33bfea90968fca85448f8ed33cca` and SrvrPorts
`d1868d11259b5c72c0c93de617ab3ff37a00906a` with the unchanged Node pin
`c7d10158bc31036de6783d66beaaaf551e3167aa`. It rebuilt the kernel,
launcher and CLI disk, reusing the matched M26 Node binary and M17
initramfs.

- The [readline probe](../ports/srvros/node/linux/runtime/npm/scaffold/prompt.js)
  fired a timer before the first keystroke, handled an edit and restored
  terminal mode. Interactive `npm init` created `starter-check@1.2.3`.
- Declining the npx prompt exited with status 1 before downloading a
  tarball or running a bin. The declined project remained absent. The
  second invocation prompted again and accepted approval. The guest
  selected Vanilla and JavaScript in create-vite 6.5.0. The npm create
  alias resolved Vue to create-vue 3.12.0. Both tarballs returned HTTP
  200 from the public registry.
- After an ext2 remount, `npm test --offline` ran the
  [entered test command](../ports/srvros/node/linux/runtime/npm/scaffold/project/verify.mjs).
  It checked the init answers, both generated manifests and source
  trees, then ran the generated counter with a simulated button and
  verified two clicks. Linux checked all three manifests, both cached
  SHA-512 digests and all five e2fsck passes.

The host keyboard, serial, poll, syscall I/O, process output and event
queue checks passed. The QEMU `test-node-events` regression verified 96
catalog connections and the native event and asynchronous I/O probes.

In M27, create-vue 3.12.0 printed `ReferenceError: Intl is not defined` when
it tried to canonicalize the locale. It caught that error and used
its English fallback. The test checks the resulting files because this
initializer can exit zero even if it fails to create the app. M28 adds
dependency installation and development server checks.

## Internationalization and frontend development (M28)

Run these commands from the SrvrOS root on Linux with the V8 toolchain,
e2fsprogs, QEMU and access to registry.npmjs.org.

```sh
make -j2 check-node-v8
make -j2 test-node-frontend NODE_APP_FLAGS=--kvm
```

To keep the projects, use
`NODE_APP_FLAGS="--kvm --workspace build/node-linux/my-projects.ext2"`
on the second command. Pick an unused filename. By default both the
workspace and the disposable applications disk are temporary.

Add `--chromium /path/to/chrome` to `NODE_APP_FLAGS` for browser
checks. The [browser test](../tools/node_frontend_browser.py) uses a
matching ChromeDriver next to the executable or on PATH. To repeat
the server tests without another install, use a saved M28 test disk.
The harness verifies and boots a disposable copy.

```sh
make -j2 test-node-frontend \
    NODE_APP_FLAGS="--kvm --from-workspace build/node-linux/my-projects.ext2 --chromium /path/to/chrome"
```

### Runtime and dependency installation

The [build](../ports/srvros/node/v8/build.mk) selects full ICU. Node's
`deps/icu-small` directory at this pin contains full little-endian data.
The [Ninja adapter](../ports/srvros/node/v8/graph.py) builds ICU for
the SDK and embeds the expanded data in aligned read-only storage with
`.incbin`. This keeps the compiler from parsing a large generated C
array. The Linux generators retain their host toolchain. Node needs no
external ICU data file. V8 also builds WebAssembly, used by Vite's
module lexer and the Rollup package. The stripped Node executable is
about 145 MiB, so the CLI disk now uses 256 MiB with 8 KiB clusters.
Images with the guest C++ toolchain use 384 MiB to leave room for
compilation and package installs.

The [test](../tools/node_frontend.py) boots Q35 with 1536 MiB RAM,
`cli.exfat` and a fresh 256 MiB ext2 disk. The only initial workspace
files are in [config](../ports/srvros/node/linux/runtime/npm/frontend).
The guest runs the [Intl checks](../ports/srvros/node/linux/runtime/npm/frontend/intl.cjs)
and the M27 npx and npm create interactions. The harness rejects caught
locale errors even when create-vue exits successfully.

After generating the two JavaScript projects the guest runs these
commands from the shell.

```sh
cd /vol
node config/prepare.mjs
npm ci --ignore-scripts --omit=optional --no-fund --no-audit --no-progress --loglevel=http
```

The preparation step adds a shared workspace manifest and lockfile and
copies a server launcher into each project. It leaves both generated
manifests, source trees and the Vue configuration intact. To refresh the
lock, generate the same templates in a fresh directory, copy the root
manifest there and run npm 11.13.0 with `install` in place of `ci`.
Keep only the lockfile. The test fetches the packages in SrvrOS.

### Running the servers

Boot the [M26 disk layout](#using-the-disks) with the retained project
disk as virtio1 in place of the CLI seed. For host access use QEMU user
networking with loopback forwards, for example

```text
-netdev user,id=lan,hostfwd=tcp:127.0.0.1:5173-:5173,hostfwd=tcp:127.0.0.1:5174-:5174
```

Mount the disk at `/vol` and run `/fat/bin/sh` as in M26. Run each
server separately. Enter `stop` to close the current server before
starting the next one.

```sh
export VITE_HOST=0.0.0.0
node --max-old-space-size=56 --max-semi-space-size=1 /vol/web/serve.mjs
node --max-old-space-size=56 --max-semi-space-size=1 /vol/vue-app/serve.mjs
```

In this isolated setup use `http://127.0.0.1:5173/` for Vanilla and
`http://127.0.0.1:5174/` for Vue. Without the environment override the
servers bind to guest loopback. The optional `edit` command is for the
original templates only. It changes a heading and restores the startup
contents on shutdown. Avoid editing that file by hand during the test.

The [launcher](../ports/srvros/node/linux/runtime/npm/frontend/serve.mjs)
uses Vite's JavaScript API. It loads the generated Vue configuration
directly as ESM and resolves Vue to its browser ESM distribution.
The workspace uses `@rollup/wasm-node@4.40.2` for Rollup. This install
skips lifecycle scripts and optional platform packages. The M28 image omits
native esbuild, so the launcher disables esbuild transforms
and dependency prebundling. The stock `npm run dev` path, TypeScript,
JSX and production bundles are outside this test.

### Memory limits and TCP writes

M28 needed heap flags on the server commands. With V8 defaults the
unoptimized build sometimes ran out of private pages during the Vue
runtime request. A diagnostic guest recorded all 65,536 pages in use
(256 MiB) on a fault in V8's object copy. The executable itself occupies
about 145 MiB. Setting a 56 MiB old generation and 1 MiB semi-spaces
leaves room for native buffers and encourages earlier garbage collection.
M29 removes the page-count ceiling and runs the standard scripts with
automatic heap sizing.

The [TCP transport](../kernel/src/net.c) accepts up to one 1,400-byte
segment per write. The [syscall layer](../kernel/src/arch/x86_64/syscall.c)
now snapshots at most 1,536 bytes for scalar and vectored TCP writes.
This avoids allocating and copying up to 256 KiB per segment while
serving large JavaScript modules. Ordinary writes still check the
entire input range. Callers must handle short writes.

### M28 verification

The Q35/KVM run used the same SrvrOS, SrvrPorts and Node revisions as
[M27](#m27-verification) with local M28 changes. It rebuilt the kernel,
Node 24.16.0, npm launcher and applications disk and reused the M17
initramfs. The host generator, target archive, incremental Ninja and
SDK link checks passed. The TCP frontend, transfer, lifetime, socket,
syscall and vector I/O host tests passed. Both the CLI and C++ compiler
images passed read-only fsck.exfat.

- The guest reported ICU 78.3, CLDR 48.0, Unicode 17.0 and tzdata
  2026b. It checked locale canonicalization, number formatting, case
  mapping, normalization, collation, plural rules, grapheme segmentation,
  New York daylight saving time and invalid time zones. It executed a
  WebAssembly function.
- create-vite 6.5.0 and create-vue 3.12.0 generated the projects.
  Linux checked both initializer archives and 33 locked dependency
  archives against their integrity digests and checked installed
  versions. The workspace survived unmount and a second boot.
- Vite 6.3.5 served the Vanilla app and Vite 5.4.21 served Vue 3.5.13
  with plugin-vue 5.2.4. The host checked 13 HTTP responses, including
  the injected clients, counter, CSS, Vue runtime and compiled Vue
  components. Each watcher observed a source edit and the next request
  returned the new content. Both servers closed, the original headings
  were restored and the filesystem passed read-only e2fsck after each boot.
- Headless Chromium on Linux rendered both pages through QEMU loopback
  forwards. It verified two counter clicks and a full reload in Vanilla.
  Vue updated its heading while retaining the browser's window marker,
  confirming hot module replacement without a page reload.

## Native esbuild and Vite workflows (M29)

From a Linux x86-64 checkout with the [M28 prerequisites](#internationalization-and-frontend-development-m28),
Python 3.11 or newer, curl, tar and binutils, run

```sh
make -j2 test-process-mapping-storage test-process-user-frame-copy test-posix-heap
make -j2 test-node-vite NODE_APP_FLAGS="--kvm --workspace build/node-linux/projects.ext2 --chromium /path/to/chrome"
```

Choose an unused output path. Omit `--workspace` for disposable projects.
Omit `--chromium` for HTTP and asset checks alone. The browser option
uses a matching ChromeDriver next to the browser binary or on PATH.
Use `--from-workspace build/node-linux/projects.ext2` to run the tests
on a copy of a saved M29 disk. The harness checks the persisted registry
tarballs, installed manifests and filesystem consistency before testing.

### Guest setup

`make -j2 node-vite-image` builds `build/node-linux/vite.exfat` with Node,
npm, sh, env and the [two native esbuild executables](../ports/srvros/esbuild/PORT.md).
The [test](../tools/node_vite.py) uses Q35 with 1792 MiB RAM, virtio
disks and the existing [frontend workspace](../ports/srvros/node/linux/runtime/npm/frontend).
It runs the M28 initializers and installs the same pinned dependencies.
After generation the equivalent shell commands are

```sh
cd /vol
node config/prepare.mjs --native
npm ci --ignore-scripts --omit=optional --no-audit --no-fund --no-progress --loglevel=http
sh -c "export ESBUILD_BINARY_PATH=/fat/bin/esbuild-0.25.12 && node /vol/web/node_modules/esbuild/install.js"
sh -c "export ESBUILD_BINARY_PATH=/fat/bin/esbuild-0.21.5 && node /vol/node_modules/esbuild/install.js"
```

The two installers validate their own binaries and persist the paths.
Keep the two environment overrides scoped to the installers. A global
override would give one of the two clients an incompatible service.
Rollup uses its official WebAssembly package 4.40.2. The generated
manifests, Vue config and source stay intact. M29 does not copy the
M28 server launcher into either project.

Boot with the same disk order and mount `virtio1` read-write at `/vol`
as in M28. In the guest shell run the following from `/vol/web`, then
repeat from `/vol/vue-app`. Stop each server with `q` and Enter.

```sh
npm run dev
npm run build
npm run preview
```

For host access the test appends `-- --host 0.0.0.0 --strictPort` to
the server commands and forwards guest ports 5173 and 4173 to temporary
host loopback ports. Use an isolated network for this. The build script
writes `dist/index.html` and hashed JS and CSS under `dist/assets`.

### Memory and child processes

[Process mapping storage](../kernel/src/process.c) grows beyond the
initial 65,536 entries in 1,024-entry chunks. The kernel reserves
metadata before publishing a frame. The records remain stable across
growth, move with the image on exec and are freed at image retirement.
Decommit retains empty chunks for reuse. Available physical memory and
the virtual address layout still constrain allocations. The mmap window
is 1.5 GiB and there is no swap. The [SDK allocator](../userspace/lib/src/posix_alloc.c)
can use dedicated, demand-zero mappings for allocations of at least
8 MiB when no reusable block fits. This lets large Node buffers grow
past the small program-break area below the initial stack.

The [Node runtime](../ports/srvros/node/linux/runtime/runtime.patch)
sets each isolate's default V8 budget to one third of the smaller of
available RAM, total RAM and that mmap window, rounded down to MiB
with a 16 MiB floor. Free RAM is sampled at startup. If that reading
is unavailable the calculation uses total RAM. The automatic budget
tops out at 512 MiB. This leaves space for native buffers, code, other
processes and WebAssembly. Explicit V8 heap flags still apply. The
libuv adapter now closes drained write-only child pipes to signal
EOF during synchronous commands such as esbuild's version validation.

### M29 verification

The Linux build used the [M27 base revisions](#m27-verification)
with local M29 changes, the production kernel, the existing M17
initramfs, a refreshed SDK and Node 24.16.0 with npm 11.13.0.
It rebuilt Node's environment and libuv stream objects and relinked
against the updated libc. The upstream Node tree was clean. The host
heap, mapping storage, user frame copy, image lifecycle, loader, service,
spawn failure and private lifecycle tests passed. The applications disk
passed read-only fsck.exfat.

Q35/KVM verified both public initializers and 33 dependency hashes and
manifests on ext2. The first run stopped after npm ci when a 127-byte
monitor command filled the serial queue before the newline. The test
resumed with shorter installer commands on the checked disk and booted
again after installation.

- A fresh Node process reported a 429 MiB V8 limit. The
  [memory check](../ports/srvros/node/linux/runtime/npm/frontend/memory.cjs)
  wrote and checked each page of a 192 MiB buffer. Resident mappings
  grew from 156 to 349 MiB. With `--max-old-space-size=96` the V8
  limit including young space was 144 MiB.
- Both [esbuild clients](../ports/srvros/node/linux/runtime/npm/frontend/services.cjs)
  transformed and minified TypeScript and bundled a JavaScript file
  using their native services after reboot.
- Vanilla on Vite 6.3.5 and Vue 3.5.13 on Vite 5.4.21 passed
  `npm run dev`, `npm run build` and `npm run preview`. Vite transformed
  seven and 23 modules respectively. HTTP checks fetched the client,
  sources, optimized Vue dependency, compiled component and production
  HTML, CSS and JS. Chromium rendered both projects in both modes and
  verified two counter clicks each time on Vanilla.
- The guest closed each server and unmounted the workspace. Linux
  rechecked the disk and read all six generated files. The Vue HTML,
  CSS and JS matched a separate build on the M28 projects byte for byte.

## Native Rollup, React and TypeScript (M30)

Start on x86-64 Linux with the [M29 prerequisites](#native-esbuild-and-vite-workflows-m29),
a host C compiler, Python 3.11+ with tarfile data filters and access to
GitHub, static.rust-lang.org, crates.io and the public npm registry.

```sh
make -j2 node-rollup
make -j2 test-node-react NODE_APP_FLAGS="--kvm --workspace build/node-linux/react.ext2 --chromium /path/to/chrome"
```

The second target builds both native tools and the npm CLI image.
It boots Q35 with 2048 MiB RAM and a 384 MiB ext2 workspace.
Use an unused path with `--workspace` or omit it for a disposable disk.
Use `--from-workspace build/node-linux/react.ext2` to test a copy of
a previously installed disk. Omit `--chromium` to run just the guest
and HTTP checks. Browser tests require a matching ChromeDriver.

### Platform packages

The [Rollup port](../ports/srvros/rollup/PORT.md) compiles the original
Rust Node-API parser and hashes into `build/rollup/rollup.srvros-x64.node`.
The SDK supplies libc, pthread, TLS and unwinding symbols. A small adapter
translates the pinned Rust toolchain's x86-64 data ABI. This profile
aborts on Rust panic and is specific to the locked sources.

The [packaging tool](../tools/node_platform.py) verifies the public
archives against the [source lock](../ports/srvros/node/linux/runtime/npm/react/package-lock.json).
It adds SrvrOS to the platform tables in private copies of Rollup 4.40.2
and esbuild 0.25.12. The generated workspace uses four local archives
with SHA-512 integrity, including two optional native dependencies
`@rollup/rollup-srvros-x64` and `@esbuild/srvros-x64`. These packages
are local to the workspace. A plain registry install elsewhere will
still need the compatible clients and binaries.

The [npm staging step](../ports/srvros/node/linux/runtime/npm/stage.py)
recognizes `os=srvros`, `cpu=x64`, `libc=srvros` and limits Arborist to
four concurrent extractions. With unbounded extraction, open files from
unrelated packages could exhaust the shared file tables. The kernel
reports EMFILE for per-process exhaustion and ENFILE for full system
tables. Classic ext2 now allows 16,384 mounted entries, allocated as
needed. Journaled filesystems retain their previous limits.

### Guest workflow

[The harness](../tools/node_react.py) runs public `create-vite@6.5.0`
through npx with templates `vanilla-ts` and `react-ts`. The generated
source, scripts, manifests and compiler settings stay intact. After
checking the templates it installs the pinned workspace with
`npm ci --offline --no-audit --no-fund --foreground-scripts` from
the preloaded cache, including the esbuild postinstall. After reboot,
[the guest check](../ports/srvros/node/linux/runtime/npm/react/check.cjs)
tests platform filtering, the esbuild executable, native Rollup function
identity, Unicode, JSX, parse errors, parallel parsing and all three
hash encodings. This profile uses neither WebAssembly Rollup nor an
esbuild path override.

For each of `/vol/typed` and `/vol/react-app` the harness runs
`npm run dev -- --host 0.0.0.0 --strictPort`, `npm run build` and
`npm run preview -- --host 0.0.0.0 --strictPort`. Stop each server
with q followed by Enter. Both use Vite 6.3.5 and TypeScript 5.8.3.
React 19.1.0 uses plugin-react 4.4.1. The build scripts run `tsc`
or `tsc -b` before Vite. HTTP requests through loopback QEMU forwards
check transformed modules, React Refresh and production assets.
The optional browser renders each page and clicks its counter twice.
Linux checks the filesystem, installed package versions, binary contents
and persisted production HTML.

### M30 verification

The Linux host used SrvrOS `4a2054fe0c05e4dbb89b72c2be725a12c57c1c88`
with the M30 changes, SrvrPorts `5958c5913dea64fcc36f711cd6de6cea6cd64a4c`,
Node `c7d10158bc31036de6783d66beaaaf551e3167aa`, apps
`5f574c75f2f737fb4c2d35d5ba1de0093ce0d7db` and widgets
`4c05fc09ce101ee503b26c2b84580a0916a1bded`. The guest used the
production kernel and existing M17 initramfs. Node 24.16.0 reused
the matching target archives with an updated addon object and SDK.
The process output and teardown tests, the new large-tree ext2 test
and read-only CLI image check passed.

The initial Q35/KVM run generated both projects from public npm and
encountered file exhaustion during extraction. After bounding concurrency
the test reused those generated projects and registry cache on a fresh
disk without the partial installation. npm 11.13.0 installed 189 packages
in 11 minutes, including the esbuild postinstall. npm warned that the
pinned ESLint 9.25.0 was out of support. Linux verified 183 distinct
archive digests, 185 installed versions and both platform binaries.
The disk passed read-only e2fsck with 7,123 inodes in use. On reboot
the platform checks, native parser and hash tests passed.

Both workspaces passed development, type checking, production build
and preview. Vite reported seven modules in 21.95 seconds for TypeScript
and 32 modules in 1 minute 22 seconds for React. The host checked 15
HTTP responses including TS, TSX, React Refresh, JavaScript and CSS.
Chromium rendered all four pages and verified two clicks on each.
All four servers closed normally. After unmount, Linux checked the
production output and read-only e2fsck passed with 7,171 inodes in use.
Regenerating the npm adaptations, local archives and workspace manifests
on Linux reproduced the inputs used by the guest byte for byte.

## Direct npm installs for frontend projects (M31)

Use the [M30 host prerequisites](#native-rollup-react-and-typescript-m30)
and a guest with DNS and outbound HTTPS to the public npm registry.

```sh
make -j2 node-frontend-registry-image
make -j2 test-node-frontend-registry NODE_APP_FLAGS="--kvm --workspace build/node-linux/public.ext2 --chromium /path/to/chrome"
```

The second target includes the first. The CLI image
`build/node-linux/frontend-registry.exfat` includes Node 24.16.0, npm 11.13.0,
npx, the shell and native SDK binaries. Keep an unused path for
`--workspace`, or omit it for disposable projects. Omit `--chromium`
to run just the guest and HTTP checks. A matching ChromeDriver is
required for rendering and interaction. Use `--from-workspace` with a
saved M31 disk to repeat the server and build tests on a copy. This
replay skips the fresh installation checks.

### Where the packages come from

The [test](../tools/node_react.py) starts with an empty ext2 disk apart
from the workspace manifests and checks. In QEMU, npx downloads
create-vite 6.5.0 and generates the vanilla-ts and react-ts projects.
The harness checks their original scripts and mounts the disk on a
fresh boot. It uses separate cache directories for npx and npm.
From the guest monitor, the dependency command is

```sh
run /fat/bin/npm -C /vol install --cache=/vol/deps --no-audit --no-fund --no-progress --loglevel=http --foreground-scripts
```

The committed [lockfile](../ports/srvros/node/linux/runtime/npm/react/package-lock.json)
pins registry URLs and SHA-512 digests. No Linux download step supplies
the guest with npm tarballs. Lifecycle scripts run, including the
esbuild postinstall. Four extractions and two registry sockets can run
concurrently. The harness requires an HTTP 200 cache miss for every
distinct archive. The earlier `npm http cache` message can log a
speculative hit before pacote discovers a missing cache entry. Linux
verifies persisted cache bytes, installed versions, registry URLs,
integrity fields, SDK binary contents and the ext2 filesystem.

### Native packages

The registry image adds [an npm extraction hook](../ports/srvros/node/linux/runtime/npm/native.cjs)
after pacote has unpacked and verified a client and before npm runs
its scripts. The hook matches the package name, release, public URL and archive
integrity from the [image builder](../ports/srvros/node/linux/runtime/npm/stage.py).
It supplies Rollup 4.40.2 and esbuild 0.25.12 or 0.21.5 on SrvrOS x64.
Each selected client receives its own `srvros/` directory with the
matching platform package, executable or addon and license notices.
Only the installed copy of the client's platform selectors changes.
Its public tarball, npm cache entry and lockfile integrity stay valid.
This works without adding private dependencies or setting
`ESBUILD_BINARY_PATH`. The SDK binaries are built on Linux and are
not published on npm. Other versions and sources receive no adaptation.
A digest mismatch for a supported public archive fails installation.

A fresh boot runs the [M30 application checks](#native-rollup-react-and-typescript-m30)
including both Vite development servers, TypeScript compilers, production
builds and previews. A separate empty volume exercises
`npm install esbuild@0.21.5` without an existing lockfile and checks an
actual TypeScript transformation. The [M30 offline fixture](#native-rollup-react-and-typescript-m30)
remains available through `test-node-react`.

### M31 verification

The Linux host and Q35/KVM tests used SrvrOS
`d8bddd954b9842a6c5407bd38cb22e4df8c9cce3` and SrvrPorts
`5958c5913dea64fcc36f711cd6de6cea6cd64a4c` with M31 changes. The Node,
apps and widgets pins match [M30](#m30-verification). The test reused
the M30 production kernel ISO, Node executable and native builds,
staged a new registry CLI image, and ran the guest phases separately
with 2048 MiB RAM. The CLI image passed read-only fsck.exfat.

- The guest generated both templates from public create-vite 6.5.0.
  The next boot ran npm install with an unused cache directory.
  npm reported 187 packages added in 12 minutes. The pinned ESLint
  9.25.0 release produced an end-of-support warning.
- The guest logged HTTP 200 cache misses for all 183 distinct dependency
  archives. Linux verified every SHA-512 digest and 185 installed versions,
  and compared the root manifest, lockfile and both native binaries
  byte for byte with their original files.
- After reboot, native Rollup and esbuild checks passed. TypeScript
  ran `tsc`, and React ran `tsc -b`. Vite transformed seven and 32
  modules in 25.73 seconds and 1 minute 26 seconds respectively.
  All 15 HTTP checks passed. Chromium rendered both projects in both
  modes and verified two clicks each time. All seven production files
  matched M30 byte for byte. Read-only e2fsck passed after each boot,
  with 7,627 inodes in use after both builds.
- On another fresh volume npm resolved esbuild 0.21.5 and fetched
  metadata for 23 platform packages. It installed one registry package.
  The native service transformed TypeScript. The hook ignored a foreign
  source and an unknown version, and rejected a mismatched integrity
  string. Linux verified the esbuild archive and service binary and
  checked the disk with read-only e2fsck.

## Fresh frontend dependency resolution (M32)

Use the [M31 prerequisites](#direct-npm-installs-for-frontend-projects-m31).
The guest needs DNS and public npm access. From SrvrOS on x86-64 Linux run

```sh
make -j2 test-node-fresh NODE_APP_FLAGS="--kvm --workspace build/node-linux/fresh.ext2 --chromium /path/to/chrome"
```

Use an unused workspace path. Omit `--workspace` for a disposable test
or omit `--chromium` for HTTP and guest checks only. To replay the
application checks on a copy of a previous M32 disk, replace
`--workspace` with `--from-workspace`. Replay skips the online install
and the separate alias test.

The initial 512 MiB ext2 image contains only the two guest check
scripts. In QEMU, public create-vite 6.5.0 generates vanilla-ts and
react-ts projects. The [preparation script](../ports/srvros/node/linux/runtime/npm/react/prepare.mjs)
checks that the projects have no lockfile or installed modules, then
writes a private root manifest containing just the workspace names and
project identity. There are no dependency overrides. The guest boots
again and runs

```sh
run /fat/bin/npm -C /vol install --cache=/vol/deps --no-audit --no-fund --no-progress --loglevel=http --foreground-scripts
```

This cache starts empty and is separate from npx. npm resolves the
template ranges using public registry metadata. Linux checks the
generated v3 lockfile against the original dependency declarations,
matches public tarball requests, verifies archive digests and installed
versions, and compares native binaries with SDK outputs. Vite uses the
version selected by npm. The package set and production hashes can
change as compatible releases appear. Use the [M31 fixture](#direct-npm-installs-for-frontend-projects-m31)
for a fixed dependency graph.

### Native version selection

In the frontend registry image, Arborist requests abbreviated install
metadata and runs up to four manifest prefetches at a time. Pacote retains
its full metadata path for historical and signature checks. For dependency
ranges, npm prefers the highest compatible SDK release whose URL and
integrity match the public metadata and [native provider list](../ports/srvros/node/linux/runtime/npm/providers.json).
This preference is applied at npm's default-version check, where engine,
deprecation, time, avoidance and registry policy checks still apply.
Explicit versions and tags retain npm's own selection. If no provider
matches, npm uses its ordinary resolution. A package that requires an
unsupported binary can still fail at install or import time.

The [alias project](../ports/srvros/node/linux/runtime/npm/aliases/package.json)
starts on its own empty volume. It exercises Rollup and two esbuild
clients under different names. The adapter matches the registry
package identity and gives each client its own service or addon.

### M32 verification

The Q35/KVM runs used 2048 MiB RAM, SrvrOS
`d8bddd954b9842a6c5407bd38cb22e4df8c9cce3` and SrvrPorts
`5958c5913dea64fcc36f711cd6de6cea6cd64a4c` with local M31 and M32
changes. Node, apps and widgets match the [M30 pins](#m30-verification).
The phases ran separately with the existing production kernel ISO,
Node 24.16.0 and native Rollup build. Scaffolding used the M31 CLI.
Linux rebuilt all three esbuild versions and staged the new npm 11.13.0
registry image for dependency resolution and application tests.
Read-only fsck.exfat passed on that image.

- The first boot generated both projects with no lockfile, installed
  modules or dependency overrides. On the next boot npm fetched
  metadata for 222 distinct public registry URLs, ran the esbuild
  postinstall and reported 174 packages added in 15 minutes. ESLint
  9.39.5 produced an end-of-support warning.
- The guest generated a v3 lockfile with 172 required archives, 47
  optional entries and two workspace links. Linux matched every
  required URL to a guest cache miss, verified SHA-512 digests and
  installed versions, and compared the two native binaries byte for
  byte with the SDK outputs. The cached registry metadata matched the
  locked URLs and digests for React and React DOM 19.3.1, TypeScript
  5.8.3, Vite 6.4.6, @vitejs/plugin-react 4.7.0, Rollup 4.40.2 and
  esbuild 0.25.12.
- After reboot, both development servers, type checks, production
  builds and previews passed. Vite transformed seven modules in 25.67
  seconds for TypeScript and 32 modules in 1 minute 51 seconds for
  React. All 15 HTTP checks passed. Chromium rendered each project in
  both modes and verified two counter clicks per session. The three
  manifests were unchanged from scaffolding and the generated lockfile
  was unchanged after the builds. Read-only e2fsck passed with 7,926
  inodes in use on the final project disk.
- On a separate fresh disk, npm fetched four public archives and
  reported four packages added in two minutes. The aliased Rollup
  client parsed JavaScript asynchronously. The aliased esbuild 0.21.5
  and 0.28.1 services both transformed TypeScript. Synthetic registry
  cases checked range preferences, explicit tags and versions,
  exclusion ranges and integrity mismatches. The four archive digests,
  three native binaries and read-only e2fsck check passed.

## Vite 8 with native Rolldown (M33)

Use the [M31 host setup](#direct-npm-installs-for-frontend-projects-m31)
and the [Rolldown build instructions](../ports/srvros/rolldown/PORT.md).
The registry image now includes native Rolldown and Lightning CSS
alongside Rollup and esbuild. The first Linux build needs network
access to the pinned sources and Cargo dependencies.

```sh
make -j2 test-node-rolldown NODE_APP_FLAGS="--kvm --workspace build/node-linux/vite8.ext2 --chromium /path/to/chrome"
```

Supply an unused path for a retained workspace. Omit `--workspace` for
a disposable disk or use `--from-workspace` to replay just the application
phase on a copy. Omit `--chromium` for guest and HTTP checks alone.

In QEMU the [test](../tools/node_react.py) runs public create-vite 9.2.1
with `--no-interactive` and the vanilla-ts and react-ts templates.
These templates use the JavaScript TypeScript 6 compiler and a Vite
range starting at 8.3.0. For templates that require TypeScript 7,
use the [M34 check](#native-typescript-7-and-oxlint-m34). The test keeps the generated
projects' dependency ranges, sources and scripts. It groups them in
a private workspace without overrides, lockfiles or installed modules.
The next boot runs npm install with an independent empty cache, as in
[M32](#fresh-frontend-dependency-resolution-m32). Compatible patch
releases can change the resolved graph.

The [guest checks](../ports/srvros/node/linux/runtime/npm/react/rolldown.mjs)
exercise the public clients, check the actual ELF addons in the Node
module cache and run a TypeScript transform, asynchronous parse,
JavaScript plugin callbacks, bundle generation and CSS minification.
Each project then runs its own `npm run dev`, `npm run build` and
`npm run preview`. The test checks source transforms, development
dependencies, production HTML, JavaScript and CSS. With Chromium it
checks rendering and two counter clicks in each mode.

### SDK and runtime changes

On one virtual CPU the first Vite production build failed while
initializing Rayon's global thread pool. A diagnostic build counted
one available CPU and 16 successful worker creations, followed by
`EAGAIN` on the next request. The kernel and libc now share a limit of
32 workers plus the initial thread. The [SDK loader](dynamic-linking.md)
exposes worker creation, directory streams, epoll and additional libc
functions. The SDK also provides `pause`, `hypotf` and `sincosf`.
Timed futex waits with an absolute deadline use the selected clock and
recheck after early tick expiry. The normal guest uses the default
thread pools without per-project tuning.

React's TypeScript compiler then failed allocating V8 new space with
about 133 MiB of heap capacity. Separate 256 KiB V8 pages can consume
512 region descriptors at 128 MiB. Raising the per-process region
limit from 512 to 2,048 allowed the same script to complete with the
same RAM and heap settings. This leaves the 1.5 GiB mmap window intact.

Across the 64 process slots, the extra workers cost 4,736 KiB and the
extra mapping records cost 4,608 KiB of static kernel storage. The
[host test](../tools/test_process_mapping_storage.c) retains the original
16 MiB budget for the baseline layout, checks both the increase and a
25 MiB total ceiling, and exercises reservation exhaustion and reuse.

### M33 verification

The Linux x86-64 host and Q35/KVM runs used SrvrOS
`339c52974f24f7a5deb68fd7c7647090a823f0e2` and SrvrPorts
`b6d3c3a93e31067ebdb9b6bbc9d7e3d4ef812bca` with local M33 changes.
Node 24.16.0, apps and widgets match the [M30 pins](#m30-verification).
Linux compiled both Rust bindings, rebuilt the SDK and relinked existing
Node objects. The application disk passed read-only fsck.exfat.
The phases ran separately with 2048 MiB of guest RAM.

- Scaffolding and installation used the previous production kernel and
  the M33 registry image. npm 11.13.0 reported 26 packages added in
  three minutes. The guest fetched all 24 required public archives.
  Linux checked their SHA-512 digests, installed versions and the two
  SDK binaries. The generated lockfile matched cached registry metadata
  for Vite 8.4.6, Rolldown 1.6.0, Lightning CSS 1.33.0, TypeScript
  6.0.3, React and React DOM 19.3.1 and @vitejs/plugin-react 6.4.0.
- After the worker limit change, the kernel and SDK were rebuilt and
  Node relinked. The first retry used a copy of that fresh
  installation. The native client checks passed. The guest also passed
  `threadstress futex`, C++ worker exhaustion at 32 and a subsequent
  normal C++ thread run. Host checks covered process thread IDs,
  public signals, user frame copies, synchronization and math.
- With the expanded mapping table, the React production build passed
  on a copy of the first workspace. Host tests passed for mapping
  storage, process services, thread IDs, public signals, user frame
  copies, synchronization and math.
- A second, uninterrupted run used the final kernel and CLI throughout.
  It started on an empty 512 MiB test disk with only the two check
  scripts. npm added 26 packages in four minutes. Both native addon
  checks passed. Vite reported development startup in 16.827 seconds
  for TypeScript and 19.418 seconds for React. Both type checks passed.
  Vite built nine modules in 21.65 seconds for TypeScript and 20 in
  24.21 seconds for React. All 15 HTTP checks passed. Chromium rendered
  each project in development and production preview and verified two
  counter clicks in each session. Read-only e2fsck passed after all
  three boots, with 1,990 inodes in use at the end.
- The three manifests, 13 source files, generated v3 lockfile and all
  15 production files matched across the two installations. The
  lockfile SHA-256 was
  `81ec76c756b037c3d6fa6e4876d4069e232d205e9965a4315aa22753a3942267`.
  The test covers the development and production scripts. [M34](#native-typescript-7-and-oxlint-m34)
  adds Oxlint and TypeScript 7.

## Native TypeScript 7 and Oxlint (M34)

Use the [M33 prerequisites](#vite-8-with-native-rolldown-m33) plus the
[TypeScript](../ports/srvros/typescript/PORT.md) and [Oxlint](../ports/srvros/oxlint/PORT.md)
recipes. The first build downloads Go 1.27.5, the pinned compiler and
linter sources and their dependencies. The host builds a static SrvrOS
compiler with embedded declarations and a Rust Node-API library.
The public npm clients discover their private SDK packages at runtime.
On a 4 GiB build host use one Make job to keep the two compilers from
competing for memory.

```sh
make -j1 test-node-typescript NODE_APP_FLAGS="--kvm --workspace build/node-linux/ts7.ext2 --chromium /path/to/chrome"
```

Use an unused workspace path or omit it for a temporary disk. Omit
`--chromium` for guest and HTTP checks alone. With `--from-workspace`
the harness copies a saved installation and repeats the application
phase. A clean run has three boots.

1. Run public create-vite 9.4.2 through npx for vanilla-ts and react-ts.
   Group the two unchanged projects in a private npm workspace.
2. Run npm install against the public registry with an empty application
   cache, no lockfile and no overrides. Verify the selected metadata,
   downloads and generated dependency graph.
3. Run the installed commands from `node_modules/.bin`. Require an
   assignment error from tsc and a no-debugger violation from Oxlint
   on a separate invalid file. Check the exit codes. Lint both projects,
   using React's `npm run lint` and calling Oxlint directly for vanilla-ts,
   which has no lint script. Type check all three compiler configurations.
   Run the [M33 server and bundle checks](#vite-8-with-native-rolldown-m33)
   using both templates' development, build and preview scripts. Compare
   the installed native files with the SDK builds and check React's two
   persisted TypeScript build records.

The installed TypeScript client uses its own Node launcher. SrvrOS
supports replacing a single-threaded process image. Node already has
worker threads by the time JavaScript runs, so a direct execve would
return `ENOTSUP` and abort the upstream native binding. The
[target builtins](../ports/srvros/node/linux/runtime/js2c.py) raise
Node's catchable `ERR_FEATURE_UNAVAILABLE_ON_PLATFORM` instead. The
launcher then runs its native command through `execFileSync` with
inherited streams. The experimental process.execve warning can still
appear. The npm image stores the executable as package data. npm sets
its execute bits when copying it into the writable installation.

The test checks all template files against the verified create-vite
tarball, accounting for generated names, page titles and dotfiles.
The negative test uses a separate file under `/vol/config`. This
profile covers Oxlint's built-in rules. Its optional external
`oxlint-tsgolint` engine and TypeScript language services are outside
the verified scope.

### M34 verification

The Linux x86-64 host and Q35/KVM runs used SrvrOS
`339c52974f24f7a5deb68fd7c7647090a823f0e2` and SrvrPorts
`b6d3c3a93e31067ebdb9b6bbc9d7e3d4ef812bca` with local M33 and M34
changes. Node, apps and widgets use the [M30 pins](#m30-verification).
The guest used the M33 kernel with 2 GiB RAM and one virtual CPU.
Linux rebuilt the SDK and target builtins, reused the matching
Node/V8 objects and relinked Node 24.16.0. The application image
passed read-only fsck.exfat.

- The TypeScript SDK build is a static executable. The Oxlint ELF
  library exported only `napi_register_module_v1`. All 83 required
  imports matched the SDK and Node exports. Repeat links of both
  tools matched byte for byte. The separate libc symbol audit returned
  the same [37 baseline entries](cxx-sdk.md) recorded in M1. The missing
  list matched line for line.
- The first install exposed the execve issue. After the builtin fix,
  the application phase passed on a copy of that installation. Oxlint
  reported zero findings on both projects, and tsc checked all three
  configurations. The two production builds took 20.61 and 23.51
  seconds in Vite. All 15 HTTP checks and four Chromium sessions passed.
- A second installation started with the final Node image, two scripts
  and an invalid source fixture on a blank workspace. All three boots
  passed read-only e2fsck. npm 11.13.0 added 26 packages in five minutes.
  The guest fetched 24 distinct public dependency archives. Linux verified
  their integrity and installed versions, all 30 generated template files
  and the SDK binaries for TypeScript 7.1.2, Oxlint 1.99.0, Rolldown 1.6.0
  and Lightning CSS 1.33.0. The projects used Vite 8.4.6, React and React
  DOM 19.3.1 and @vitejs/plugin-react 6.4.0.
- Both negative checks exited 1. TypeScript emitted TS2322 at line 1
  and Oxlint reported no-debugger at line 2. Oxlint then reported zero
  warnings and zero errors with 96 rules on two vanilla files and 116
  rules on three React files. TypeScript reported 70, 75 and 245 inputs
  for vanilla, React app and React Node configurations respectively.
  The two React build records contained the expected version and roots.
- Development startup took 17.324 seconds for vanilla and 19.849 seconds
  for React. Vite reported 21.61 seconds for nine modules and 24.84 seconds
  for 20 modules, respectively. All 15 HTTP checks passed. Chromium
  rendered both projects in development and production preview and
  verified two counter clicks in each of the four sessions.
- The three manifests, 13 source files, v3 lockfile and all 15 production
  files matched byte for byte across installations. The lockfile SHA-256
  was `1d6d2d44cca57869bfcb43ebba08b0754714fbaa83d00a3435dda25cf4c8ef5e`.

## Incremental development (M35)

Use the [M34 prerequisites](#native-typescript-7-and-oxlint-m34) on
x86-64 Linux. The registry image now includes a native
[tsgolint](../ports/srvros/tsgolint/PORT.md) helper. Use one Make job
on small hosts. The first build compiles two versions of the TypeScript
checker, one with tsgolint's project-service patches.

```sh
make -j1 test-node-incremental NODE_APP_FLAGS="--kvm --workspace build/node-linux/edits.ext2 --chromium /path/to/chrome"
```

Choose an unused path for the optional ext2 disk. For a repeat run,
replace `--workspace` with `--from-workspace` to exercise a copy of
a retained M35 installation. Omit `--chromium` for guest and HTTP
checks only. Browser checks use a matching ChromeDriver on Linux
and a loopback port forwarded by QEMU. Both Vite servers, all edits
and the Node client of the language server run inside SrvrOS.

The [runner](../tools/node_incremental.py) reuses the M34 scaffold,
public registry, archive, template and binary checks. It adds only
`oxlint-tsgolint@7.1.2000` to the root development dependencies.
The generated projects retain their own manifests and configuration.

- Run `../node_modules/.bin/tsc --watch --noEmit` from the vanilla
  workspace. The [watch test](../ports/srvros/node/linux/runtime/npm/react/watch.mjs)
  launches the compiler resolved by the installed client directly so
  it can stop that process. The SDK maps Go's inotify, pipe and poll
  calls to the native event interfaces. In one compiler process, edit
  a source file, save its correction by rename, add a file and delete it.
  Verify the incremental rebuilds and TS2322 diagnostics.
- For editor integration launch `node_modules/.bin/tsc --lsp --stdio`
  from the workspace root. The [Node client](../ports/srvros/node/linux/runtime/npm/react/editor.mjs)
  uses Content-Length framed JSON-RPC and a real parent process ID.
  It opens an unsaved buffer, checks hover, definition and completion,
  applies versioned range edits, pulls diagnostics, closes the document
  and shuts the server down. The source file on disk must stay unchanged.
- Run `npm run lint -- --type-aware` in the React workspace. The
  [rule check](../ports/srvros/node/linux/runtime/npm/react/type-aware.mjs)
  also invokes Oxlint on a vanilla project file. The same call
  expression must trigger `typescript/no-floating-promises` when it
  returns a Promise and pass when it returns a number.
- Run both production builds. Check React's two project references
  with `tsc -b --incremental --verbose`. Add and remove an app
  input and repeat with no changes. Use explicit incremental mode for
  this test. Plain `tsc -b` on these `noEmit` templates looks for missing
  JavaScript outputs on the next invocation. The [Vite launcher](../ports/srvros/node/linux/runtime/npm/react/live.mjs)
  loads each project's normal config, changes the heading on disk
  and restores the file on shutdown. Chromium must reload the vanilla
  page and apply React Fast Refresh in place with the counter still at two.

The kernel registers `/dev/null` as a character device at boot.
Ignored child stdin now opens successfully through the same spawn
actions as shell redirection. The watch fixture checks metadata, EOF
and discarded writes. The SDK loader exports the process, pipe and
file-action functions used by [Oxlint's adapter](../ports/srvros/oxlint/abi.c).
npm links `.bin/tsgolint` directly to the verified native provider.
This keeps an intermediate Node process out of Oxlint's pipes while
retaining the client manifest, public lockfile and JS entry point.

The language server scope is stdio in a TypeScript workspace with
dependencies already installed. Automatic npm type acquisition, external
language service plugins and the separate Oxlint language server are
outside the test. Go signal-handler cancellation remains unavailable.
The compiler overlay preserves the exit notification's EOF cause across
dispatch cancellation. TypeScript may log `error handling method 'exit': EOF`
on stderr even after a successful shutdown response. The client checks
both the shutdown response and a zero exit status.

### M35 verification

Linux x86-64 and Q35/KVM with 2 GiB of guest memory used SrvrOS
`42e501994b15447a98afe096f400e0883d17956f` and SrvrPorts
`5c1466a6e3891fe7dafbb2075920bab943b11bf8` plus the M35 changes.
The kernel was rebuilt and Node was relinked against the refreshed
SDK using the existing matching Node and V8 objects. The registry
image passed read-only exFAT checks. All 90 required dynamic imports
of Oxlint matched the SDK and Node exports.

- With no application cache or lockfile, public create-vite 9.4.2
  generated vanilla-ts and react-ts. npm 11.13.0 added 27 packages.
  Linux verified 25 distinct public dependency archives, Vite 8.4.6,
  React and React DOM 19.3.1, @vitejs/plugin-react 6.4.0, 30 template
  files, both TypeScript build records and all five SDK binaries.
- The watcher reported 0, 1, 0, 1 and 0 errors across startup and four
  changes, then terminated on SIGTERM. The Node client verified
  TypeScript 7.1.2, hover, definition, completions, three diagnostic
  responses, shutdown and unchanged on-disk source.
- Oxlint 1.99.0 and tsgolint 7.1.2000 ran 111 rules on the Promise
  fixture, then 131 on the three React files with zero findings.
  The production builds transformed nine and 20 modules respectively.
  The explicit incremental check rebuilt only the app project on
  addition and removal and skipped both on the unchanged runs.
- The first run used plain build mode for its repeat-build assertion
  and found the missing-output behavior described above. With the
  explicit incremental check, the complete application phase passed
  on a copy of that fresh installation. The production builds took
  20.77 and 26.45 seconds in Vite. All 11 HTTP checks passed.
  Linux Chromium observed a vanilla reload and React Fast Refresh
  with the original window and both counter clicks preserved.
  The final read-only ext2 check passed.
- Linux host targets `test-vfs-time`, `test-vfs-metadata-restore`,
  `test-process-output`, `test-file-stream` and `test-fd-io-restart`
  passed, including the null device registration, access mode,
  polling, descriptor replacement and close tests.

## Editor extensions (M36)

Run the following on Linux with a writable guest workspace and access
to the public npm registry.

```sh
make -j1 test-node-editor NODE_APP_FLAGS="--kvm --workspace build/node-linux/editor.ext2"
```

The [runner](../tools/node_react.py) creates the M34 vanilla TypeScript
and React projects and installs their dependencies. Editor clients run
in the guest. They exchange framed messages over pipes, make unsaved
changes and check server exit statuses. The host compares original
template files with create-vite and installed native binaries with the
SDK outputs. This suite tests editor protocols without a graphical IDE.
Use M35 separately for watch, browser and production build checks.

### Connecting an editor

- Launch the installed `node_modules/.bin/tsc --lsp --stdio` from
  the project. Put the SDK npm launcher on `PATH` and set `HOME` or
  `XDG_CACHE_HOME` to a writable location. The TypeScript installer
  uses a versioned cache under `typescript` and invokes npm with
  `--ignore-scripts`. A JavaScript project with type acquisition enabled
  can acquire declarations without modifying application dependencies.
- For trusted TypeScript 7 content mappers only, set the LSP
  initialization options `runExternalCode` and `nodeExecutablePath`.
  The [client](../ports/srvros/node/linux/runtime/npm/react/plugin.mjs)
  contributes an extension and uses a project-configured Node mapper to
  expose a TypeScript code fence. The mapper returns UTF-16 offsets.
  Enabling this option allows commands from the workspace to execute.
- Plugins written for the JavaScript language service use a separate
  `tsserver.js`. Install the [editor manifest](../ports/srvros/node/linux/runtime/npm/react/editor-host.json)
  in its own directory and use the [client's launch arguments](../ports/srvros/node/linux/runtime/npm/react/styled.mjs).
  This keeps the workspace's native `tsc` and its version unchanged.
- Launch `node_modules/.bin/oxlint --lsp` from the React project.
  Advertise pull diagnostics and workspace diagnostic refresh support.
  The [React check](../ports/srvros/node/linux/runtime/npm/react/oxserver.mjs)
  requests a quick fix, applies the returned range and checks that the
  unrelated Hooks diagnostic survives until its own correction.

### M36 verification

Linux used SrvrOS `c7dd9e5a2dc66b77359d99f032b362d4e7833f37` and
SrvrPorts `7e22ba4d261ad2f941a1dd08875ba7250dc0e86b` plus the M36
changes. The native TypeScript 7.1.2 executable had SHA-256
`5cecff30785d6b5536b09f3267653116d8ff5bc90977f85cab320c5c95ae1148`.
The repeat link was byte-identical. The shared process overlay also
compiled with Go 1.24.6 for esbuild. The test used a newly staged
registry image with TypeScript 7.1.2 and
the existing Oxlint 1.99.0 binding. Q35/KVM used 2 GiB RAM and a
512 MiB ext2 volume.

- create-vite 9.4.2 generated vanilla-ts and react-ts. A fresh install
  fetched 24 distinct public archives, including React 19.3.1 and Vite
  8.4.6. A separate npm install added 15 editor packages. The original
  harness expected a partial npm status line as a complete line. After
  correcting that check, the editor phase resumed on a checked copy of
  the fresh disk.
- Native stdio hover, definition, completion and incremental diagnostics
  passed. A Node content mapper exposed a fenced declaration and mapped
  TS2322 back to its source line. The upstream five-second handshake
  deadline expired on cold startup. The SDK build allows 60 seconds.
- In a checked JavaScript companion project, the initial TS2307 for
  lodash triggered the upstream installer. The server downloaded
  types-registry 0.1.799 and @types/lodash 4.17.28, reported TS2345 for
  a string chunk size and inferred `number[][]`. An unsaved correction
  cleared the diagnostic. Concurrent project snapshots initially launched
  multiple npm writers. The command adapter now coalesces matching
  requests and allows one npm writer per server at a time.
- Oxlint reported both an invalid React hook and a debugger statement.
  The client applied the server's debugger fix and confirmed the hook
  error remained until it restored the buffer.
- The JavaScript tsserver loaded @styled/typescript-styled-plugin 1.1.1
  and returned a CSS `display` completion inside an unsaved styled
  component in App.tsx. All five editor checks exited successfully.
  The host verified the 24 application archives and installed versions,
  30 template files, four native binaries and both acquired archive
  hashes. The final read-only ext2 check passed.

## Graphical code editor (M37)

[Srvr Code](../userspace/code/code.mjs) runs in the guest. The
[native screen process](../userspace/code/screen.c) uses the SrvrUI
font atlases and canvas, blits changed bands to the framebuffer and
forwards mouse and keyboard events. It owns the display for the session.
Launch it from the monitor on a system without a running compositor.
For a window on the Silver desktop use the [M38 launch](#silver-desktop-and-project-tabs-m38).

### Running it on Linux

Use QEMU with GTK to edit the generated projects interactively.
Choose a new disk name so the runner can retain your changes.

```sh
make -j1 test-node-code NODE_APP_FLAGS="--kvm --interactive --workspace build/node-linux/work.ext2"
```

Press F5 and open the loopback URL printed by the runner on the Linux
host. Quit with Ctrl Q so the runner can sync and unmount the disk.
To continue later, repeat the same command with `--reopen` inside
`NODE_APP_FLAGS`. This opens the selected editor disk in place.

For a keyboard-driven regression run, omit `--interactive`. Add Chromium
and a matching chromedriver on the host to check the rendered pages and
React state. With no Chromium, the runner checks transformed HTTP
responses, production bundles and previews. QEMU captures the editor
itself in `build/node-linux/code-captures/`.

```sh
make -j1 test-node-code NODE_APP_FLAGS="--kvm --chromium /path/to/chrome"
```

Both modes use the public create-vite and npm installation flow from M34.
Add `--from-workspace /path/to/projects.ext2` to copy a previously
installed M34 or M36 disk with pristine template sources. The original
disk stays untouched. The runner installs the editor in `/vol/code`.
With the SDK image at `/fat` and the writable workspace mounted at
`/vol`, the equivalent guest monitor command is

```text
run /fat/bin/node /vol/code/code.mjs /vol typed/src/main.ts react-app/src/App.tsx
```

Direct launches bind Vite to guest loopback. The runner uses `--trace`
for serial frame acknowledgements and a listener reachable through
QEMU user networking. The host forward binds only to 127.0.0.1.
Use this mode only on a private guest network.

The first argument names the workspace containing `node_modules` and
the remaining paths select files relative to it. Use trusted workspaces.
The editor executes their installed TypeScript and Oxlint launchers.
Starting Vite also runs project configuration and plugins.

### Controls

| Input | Action |
| --- | --- |
| Click a file, code position or problem | Switch files or move the caret |
| F6, F8 | Cycle files or jump to the next problem |
| Ctrl F, F3, Enter | Find text, advance to another match, accept |
| F1, Esc | Inspect the type at the caret, dismiss the popup |
| Ctrl Space, arrows, Tab or Enter | Request and accept a TypeScript completion |
| F2 | Apply a single-edit Oxlint quick fix |
| F5 | Start or stop Vite for the active file's package |
| Ctrl S, Ctrl Z, Ctrl Y | Save, undo, redo |
| Ctrl Q | Exit, with a second press to discard unsaved edits |

The [language client](../userspace/code/language.mjs) opens both servers
over stdio and sends versioned buffer changes. It ignores stale diagnostic
responses. The editor supports UTF-8 source with US keyboard input, a
fixed-width font and simple token coloring. Completion inserts the selected
label. M38 adds project browsing and tabs to both modes. Snippets and
multi-file refactors remain unsupported. Saving replaces a file using a sibling temporary file.
Save refuses a file changed on disk or with multiple hard links.

### M37 verification

Linux used SrvrOS `e0f241303b5d9b1b12c15b4f4d3311c86ebf74aa` plus
the M37 changes, SrvrPorts `f1b99029a2c2ec6e9250e2d5d120313495d63f61`,
SrvrUI `29001462498a32ef3b8a322cc5cc69ca4ab9388c` and SrvrApps
`6815962d0b839689aebf8ca01e4bbee2e1c61b05`. The screen executable's
SHA-256 was `565358341be1fe9d4bbca1bc13f5fd04551279023b15eec8a74bcefcf0e95ee8`.
The [runner](../tools/node_code.py) used a copy of the verified M36
installation, checked the 30 generated source files and booted Q35/KVM
with 2 GiB RAM. QMP injected keyboard and mouse input and captured
1280 by 800 PNG screenshots from the guest framebuffer.

- The editor opened main.ts and App.tsx together. TypeScript 7.1.2
  reported TS2322 on an unsaved edit, showed the declared type on hover
  and supplied `toUpperCase` for `toUp`. Oxlint 1.99.0 reported
  `no-debugger` and the editor applied its returned text edit.
- When Vite ran in the editor process, V8 printed its last-GC report
  during React dependency optimization and the page stopped responding. F5 now starts
  [a separate guest Node process](../userspace/code/dev.mjs) per session.
  Closing the control pipe stops Vite. Both language servers remained open
  while the editor started and stopped Vite 8.4.6 twice on port 5173.
- Host Chromium verified the original and edited headings through QEMU
  loopback forwards. The TypeScript save reloaded the page. The React
  save preserved the window and both counter clicks through Fast Refresh.
  A mouse click moved the caret, followed by undo and redo, clean server
  shutdown and exact byte comparisons of the two saved files on ext2.
- After a reboot, both generated `npm run build` scripts passed. Vite
  reported 20.48 seconds for vanilla TypeScript and 23.50 seconds for
  React. Linux Chromium loaded both production previews and verified
  the edited headings and two counter clicks. Both read-only ext2
  checks passed.
- A GTK session reopened a disposable copy of the saved disk, launched
  Vite from the editor and served the edited TypeScript module over the
  loopback forward. Ctrl Q and the final filesystem check passed.

## Silver desktop and project tabs (M38)

[Code.app](../userspace/code/manifest.json) opens a resizable Silver
window. The [native client](../userspace/code/silver.c) publishes File,
Edit and Project menus, receives the focused window's input and draws to
a compositor surface. The Node editor owns the buffers, project tree,
language clients and Vite sessions. Only the older full-screen launch
takes over the framebuffer.

### Launch

From the repository root on Linux, choose a fresh workspace path.

```sh
make -j1 test-node-silver NODE_APP_FLAGS="--kvm --interactive --workspace build/node-linux/work38.ext2"
```

Add `--reopen` inside the flags to edit that same disk in place.
For the automated test, omit `--interactive`, choose another disk and
add `--chromium /path/to/chrome` for browser checks. As in M37,
`--from-workspace` copies a pristine M34 or M36 installation instead
of fetching dependencies again. The harness checks the template sources
before staging the editor. Use trusted projects and a private network.
Trace mode makes guest Vite reachable through a host loopback forward.

With the Silver SDK image mounted at `/fat` and a staged workspace at
`/vol`, start a desktop session from the monitor with

```text
run /fat/bin/deskd --bundle /fat/apps/Code.app
```

The explicit startup bundle goes through Silver's launch owner and
manifest validation. This development image contains Node, npm, the
Code bundle and a subset of desktop programs. The editor expects
`/vol/code/code.mjs` and reads `/vol/code/workspace.json`. The
`files` array lists initial paths relative to `/vol`. Each file's
nearest package directory becomes a project root. The TypeScript and
Oxlint executables come from `/vol/node_modules/.bin`. Set `trace`
to false for ordinary guest loopback use.

### Editing

- Click folders to expand or collapse them. Click a file to open it
  or select its existing tab. Ctrl B focuses the project tree. Use
  arrows to navigate, Enter to open and Esc to return to the editor.
- Click a tab, press F6 or use Ctrl Tab to switch. Each tab keeps
  its own undo history, caret, scroll position and diagnostics. A star
  marks unsaved edits. Ctrl W or the tab's close button closes a clean
  tab. Save or undo edits before closing a dirty tab.
- Ctrl I shows type information in Silver. F1 opens desktop Help.
  Ctrl Space requests completion, F2 applies a quick fix and F8 moves
  to the next problem. F5 starts or stops Vite. Stop the running
  server before starting another project.
- Ctrl Q closes Code. Repeat to discard unsaved edits. The QEMU runner
  returns to the monitor and unmounts the disk after the editor quits.

The [tree](../userspace/code/project.mjs) reads directories on expansion.
Collapse and reopen to refresh. Links, .git, node_modules and dist are
excluded. The editor accepts UTF-8 files up to 2 MiB. It opens TS, TSX,
JS and JSX with the language servers and other files as plain text.
Use a window of at least 650 by 400 logical pixels.

### M38 verification

The Linux run used SrvrOS `70c224c932be721f8063791d8fe078c1c3969602`
plus the M38 changes with the same three companion pins as M37.
Code.app's executable SHA-256 was
`d7f7f8c773ce0f6f90e9fa88d76b48bd2df6556594b6e56133493cc03f2d3fe4`.
The [QEMU runner](../tools/node_code.py) used Q35, KVM, 2 GiB RAM, a
1280 by 800 display and a copy of the M36 public-registry workspace.
It verified 30 original template files. Run
`node --test tools/test_node_code.mjs` for the host tree and layout tests.

- Silver admitted the validated bundle. The native client presented its
  initial canvas before waiting for the JavaScript editor. Waiting for
  Node to finish loading first had triggered Silver's client timeout.
- QMP mouse events expanded typed/src and opened counter.ts in a third
  tab. Breaking its export produced TS2459 in main.ts without saving.
  Ctrl W refused the dirty tab. Switching back, undoing, closing and
  returning to main.ts with Ctrl Tab cleared the import diagnostic.
- TypeScript reported TS2322, returned the declared type on Ctrl I and
  completed toUpperCase. Oxlint reported no-debugger in App.tsx and
  F2 applied its fix. F5 started and stopped both Vite servers. Linux
  Chromium verified a TypeScript reload and React Fast Refresh with
  both counter clicks preserved.
- After Ctrl Home, a mouse click reached line 14, column 31. Undo,
  redo and window maximization retained the edited React document.
  Both language servers exited successfully despite an EOF message
  on TypeScript exit. Code and Silver returned zero. The unmounted
  disk held both expected edits and the original counter.ts.
- After reboot both projects passed their generated npm build scripts.
  Vite reported 24.52 seconds for TypeScript and 23.59 seconds for React.
  Chromium checked the edited headings and both counter clicks on each
  production preview. Both read-only ext2 checks passed. The runner
  retained guest screenshots in `build/node-linux/silver-captures/`.
- A separate GTK session reopened a copy of the verified workspace.
  Ctrl B and the arrows expanded react-app/src. F6 selected App.tsx.
  The Silver Project menu displayed all five actions. Ctrl Q and the
  final filesystem check passed.

## Integrated terminal, npm and workspace search (M39)

The Silver editor now opens tools in a panel below the active document.
Use a trusted project. Both the shell and npm scripts run as your guest
user. Use the same [Silver launch](#silver-desktop-and-project-tabs-m38)
with a new workspace to stage the updated editor and PTY helper. Reopening
an older disk preserves the version of the editor installed on that disk.

| Shortcut | Action |
| --- | --- |
| F4 or Ctrl + backtick | Open or hide the shell |
| F7 | List the active package's npm scripts, show a running task or hide the panel |
| Shift F7 | Recall the most recent task from the editor |
| Ctrl C | Interrupt a foreground command in the focused terminal |
| Shift Page Up / Down | Review terminal or task output |
| Ctrl P or Ctrl Shift F | Search across all workspace projects |
| Up / Down, Enter | Choose a match or script, then open or run it |
| Esc | Dismiss search, the script picker or a completed task |

Clicking a result or script selects and activates it. Clicking the editor
or the panel close control hides the panel. A hidden shell keeps its
working directory, even across editor tab changes. Type `exit` to end it.
A new shell starts in the active file's package. Ctrl Q asks for confirmation
when a shell, task or dirty buffer is present. Confirming hangs up the PTYs.

The [PTY helper](../userspace/code/pty.c) starts the real SrvrOS shell or
npm launcher in a foreground process group. It uses SrvrUI's VT parser and
keyboard encoder, updates the PTY dimensions with the editor and sends
Unicode cells to [Node](../userspace/code/tools.mjs). The display uses
monochrome fixed-width cells with up to 576 rows including scrollback.
One shell and one npm task can run independently. Script names are passed
as individual arguments to `npm run --` from the package directory.
The picker reads package.json on disk. Save edits before building. F5
continues to control the dedicated Vite server and its QEMU port forward.

[Search](../userspace/code/project.mjs) matches case-sensitive literal text
and uses open buffers in preference to disk, including unsaved edits.
Results show the path, one-based line, UTF-16 column and a snippet.
The first 200 matches are shown. Directory traversal skips links, .git,
node_modules and dist. Binary files, invalid UTF-8 and files over 2 MiB
are skipped. Searches are debounced and superseded results are ignored.

### M39 verification

Linux used SrvrOS `b0b76908cbfaf117e0463be13e2dbb37b70418cf`
plus the M39 changes and the M37 companion revisions. The end-to-end
run used Q35/KVM with 2 GiB RAM and a fresh copy of the verified M36
installation. It checked 30 unmodified template files before editing.
To repeat with the SDK image and guest binaries already built, use

```sh
python3 tools/node_code.py --silver --kvm --build build/node-linux \
  --app ports/srvros/node/linux/runtime/npm/react --iso build/node-linux/virtio.iso \
  --from-workspace build/node-linux/m36/suite.ext2 --workspace build/node-linux/new39.ext2 \
  --chromium /path/to/chrome
```

- Through QMP input the shell ran `pwd` and `node -v` in /vol/typed,
  reported v24.16.0 and exited zero. Project search found three
  setupCounter matches and opened counter.ts at line 1, column 17.
- TypeScript flagged an unsaved broken export in its importer and
  supplied hover and completion. Oxlint detected and fixed no-debugger.
  Linux Chromium verified a Vite reload and React Fast Refresh with
  the same window and counter state.
- The F7 picker ran the TypeScript build and the React lint and build
  scripts in their package directories. All three returned zero.
  Code and Silver exited zero. The TypeScript server logged its known
  EOF message on exit. Both edits and the unchanged counter.ts matched
  after unmount. After reboot the runner served those builds directly
  with npm preview and Chromium checked both headings and counters.
  Both read-only ext2 checks passed.

- A separate GTK run used a copy of that disk with the final terminal
  history changes. It located a unique unsaved match, undid all ten
  inserted characters and checked clean diagnostics. The shell returned
  status 7 on request. Shift Page Up displayed earlier output after exit.
  React lint completed with status zero after hiding the task and
  switching to main.ts. The source files and production HTML matched
  the earlier disk after unmount. All seven host tests passed.
  The final PTY executable's SHA-256 was
  `498b3d9f6122996b29820483999224a9e82e3f2964526d0ce4068ff218623031`.

To resume a retained Silver workspace, substitute its path for the
local verification disk below. This edits the disk in place.

```sh
python3 tools/node_code.py --silver --kvm --interactive --reopen \
  --build build/node-linux --app ports/srvros/node/linux/runtime/npm/react \
  --iso build/node-linux/virtio.iso --workspace build/node-linux/m39/editor.ext2
```

## Browser debugging in Srvr Code (M40)

The [debugger](../userspace/code/debug.mjs) in the SrvrOS guest speaks the
Chrome DevTools Protocol to the Vite application running in a dedicated
Linux Chromium window. The editor, language servers, terminal, npm and
Vite run in QEMU. This mode debugs client-side code. M43 adds a separate
[Node launch mode](#server-debugging-in-srvr-code-m43).

Use a trusted project, a Linux Chromium binary and a matching chromedriver.
The [runner](../tools/node_code_debug.py) starts a separate temporary
browser profile with one blank page. It stages that page's endpoint in
`/vol/code/debug.json` for this session. The browser listens on host loopback,
reachable from the guest via the QEMU user network. The guest Vite server
is forwarded on host loopback. Do not use this mode with untrusted guest
software. The browser debugger can read and control the page.

```sh
make -j1 test-node-silver NODE_APP_FLAGS="--kvm --debug --interactive --chromium /path/to/chrome --workspace build/node-linux/work40.ext2"
```

Start with a new disk. Add `--from-workspace /path/to/projects.ext2`
to copy an existing pristine M34 or M36 installation. Use `--reopen`
with an M40 editor disk to continue working in place. For the automated
debugger test, omit `--interactive` and use a fresh workspace path.
The standard Silver tests still run without `--debug`.

1. Select a source file in the desired project. Press F5 to start Vite.
2. Press F12 to attach and load the project in Chromium.
3. Click a line number or press F9 to toggle a breakpoint. A hollow
   marker means pending. A solid marker means Chromium bound that line.
4. Trigger the code in the browser. The paused line is highlighted.
   Use the left and right arrows to select a project stack frame.
   Use up and down to select a variable. Enter expands or collapses
   an object's own data properties. Repeat on a child to go deeper. Clicking also works.
5. Ctrl J steps over, F11 steps into and Ctrl U steps out. Ctrl R
   continues a paused page or requests a pause while running.
6. Press F12 to detach. F5 stops Vite. Stop the current server before
   starting another package.

Breakpoints live for the editor session and refer to source line numbers.
Keep the files saved and reload after edits that move code. The debugger
uses Vite's inline source maps and Chromium's executable locations.
It skips dependencies and unmapped frames. Inspection reads local, block,
catch and closure scopes without invoking getters or evaluating expressions.

Debug disks include the MIT-licensed ws 8.19.0 client and its license.
The runner downloads it on first use and checks its pinned SHA-512 digest
on every staging run. To stage offline, place the registry tarball in
`build/node-linux/ws-8.19.0.tgz` first. Use a disk created with
`--debug` when reopening a debugging workspace.

### M40 verification

Linux used SrvrOS `820b7d933` plus the M40 changes, the existing
Node 24.16.0 binary, a rebuilt Silver bundle and a fresh copy of the
M36 installation. With prebuilt images, repeat from the repository root
using a new output path.

```sh
python3 tools/node_code.py --silver --debug --kvm --build build/node-linux \
  --app ports/srvros/node/linux/runtime/npm/react --iso build/node-linux/virtio.iso \
  --from-workspace build/node-linux/m36/suite.ext2 --workspace build/node-linux/new40.ext2 \
  --chromium /path/to/chrome
```

The Q35/KVM run used 2 GiB of guest RAM. On the 4 GiB host, a QEMU
wrapper selected file-backed guest RAM to reduce host memory pressure.
The runner verified 30 files against the generated templates before boot.
In one Silver session, QMP opened counter.ts from project search, started
Vite and attached the debugger. A Chromium click paused on line 4 with
count 1 and counter 0. Step over reached line 5 with counter 1. After
resume Chromium displayed 1. The editor switched to the React project
and reattached. Clicking its button paused in App.tsx at line 10 with
count 1. The browser displayed 1 after resume. Both Vite servers stopped,
Code and Silver exited zero, and e2fsck passed. The three opened source
files were byte-identical to the originals after unmount.

The SDK now accepts the default IPv4 IP_TOS value of zero. A separate
QEMU probe linked with the updated SDK verified the round trip, EINVAL
for a short value and ENOPROTOOPT for a nonzero traffic class. The
editor run used ws with the existing Node binary, which predates this
socket change. The built-in Node WebSocket path remains unverified.

The updated POSIX demo passed in the QEMU guest shell, including the
socket checks. Its child process tests exposed a linker issue with tiny
executables like true. When .rodata is empty the application linker
script now aligns the read-only segment before unwind records so it
cannot overlap the last executable page.

## Web language support in Srvr Code (M41)

New editor disks include an [offline service bundle](../userspace/code/web/service.mjs).
The editor loads it on demand in its existing Node process. The original
TypeScript and Oxlint clients receive only JS, JSX, TS and TSX documents.
Ctrl Space requests completions, Enter or Tab accepts a suggestion, Ctrl I
shows hover information and F8 moves to the next problem. The editor
checks unsaved buffers, including undo and redo.

| Files | Language features |
| --- | --- |
| HTML, HTM | Element and attribute completion and hover, tag structure checks with the Vue DOM parser |
| CSS | Selector, property and value assistance, CSS syntax and lint diagnostics |
| JSON | Strict syntax, local package.json field descriptions, completions and basic type checks |
| JSONC, tsconfig and jsconfig | JSON with comments and trailing commas |
| Vue | Single-file component parsing, script setup bindings, HTML and directive suggestions, embedded CSS checks and completion |

HTML checks focus on structural errors and can flag optional end tags.
The package schema covers common keys and does not fetch remote schemas.
Vue support uses the Vue compiler and the HTML and CSS services. It does
not provide Volar project-wide type checking, preprocessor support or
source-level debugging of compiled Vue files.

### Running the web workspace

Stage a new disk with Linux Node, npm and the existing Silver image.
The [runner](../tools/node_code_web.py) uses the locked npm dependency
graph, disables lifecycle scripts, bundles the services with esbuild
and includes dependency notices in /vol/code/web-licenses.txt. It can
use the npm CLI in the prepared V8 source tree if npm is absent from PATH.
An initial download requires registry access or a populated Linux npm cache.

```sh
python3 tools/node_code.py --silver --web --compact --kvm --build build/node-linux \
  --iso build/node-linux/virtio.iso --app ports/srvros/node/linux/runtime/npm/react \
  --from-workspace build/node-linux/m36/suite.ext2 --workspace build/node-linux/new41.ext2 \
  --chromium /path/to/chrome
```

The optional `--web` fixture adds the Vue template from the integrity-checked
create-vite archive to a copy of the React and TypeScript workspace.
It stages Vue and its plugin in vue-app/node_modules and uses the guest
Vite installation in the parent directory. The original workspace stays
unchanged. Use `--interactive` for a GTK session and F6 to cycle through
the open files. F5 starts or stops Vite for the active package. Use
`--reopen --interactive` without `--from-workspace` for an existing disk.
Reopening a disk preserves its installed editor version.

### M41 verification

The Linux Q35/KVM run used SrvrOS `8e6356377` plus M41, SrvrPorts
`f1b99029a`, SrvrApps `6815962d0` and SrvrUI `290014624`. It used
the existing Node 24.16.0 Silver image, Vue 3.5.48, the Vue plugin
6.1.2 and guest Vite 8.4.6.

The default mode starts TypeScript and Oxlint and runs Vite in a child
process. The 2 GiB default configuration passed the four new language
checks and served the Vue app. Host paging interrupted the full suite.
For a small Linux host, `--compact` on a new Silver disk keeps TypeScript,
omits Oxlint and runs each Vite server in a fresh Node worker. It shares
the runtime with the editor. The worker uses an explicit project root and
the editor's working directory. The setting persists on reopen. The
standard editor runner selects 1,152 MiB for compact disks, matching the
QEMU memory override used in verification. Debugger runs still use 2 GiB.

The compact run checked the original 30 template files and drove Silver
through QMP. Malformed input produced diagnostics in all four modes.
Undo cleared them. HTML completed section and hover identified title,
CSS color, package name and the Vue count ref. The editor saved a new
heading in HelloWorld.vue. Linux Chromium observed the update without
reloading and verified two counter clicks in each of the TypeScript and
React apps. All three servers stopped. The editor and desktop exited
zero. The unmounted filesystem passed e2fsck and all seven source files
matched the expected bytes. The two Linux test suites passed 16 tests.

## Sharing executable pages in SrvrOS (M42)

The [ELF loader](../kernel/src/process.c) can reuse the physical frames
of live read-only program segments. A second instance of the same
executable still has its own address space, V8 heap, writable data, TLS,
stacks and page tables. The change applies to the SDK's static executables
and requires no Node runtime patches or ABI changes.

### Ownership and limits

The [frame index](../kernel/src/process_executable.inc) has one entry
per virtual page below the 256 MiB mmap arena. It costs 1 MiB of kernel
BSS on x86-64. Images smaller than 1 MiB, incomplete pages, writable
segments, zero-fill and frames above the index's 16 TiB physical range
use private backing. A collision also falls back to private allocation.
The VFS node address is a lookup hint. Every hit requires byte equality
across the entire page of the current ELF input, so a new launch after
a file change can see new bytes while a running instance keeps its old
image. The loader still reads a complete file on launch.

Each borrowed page acquires a reference before mapping. Fork retains it.
Failed insertion, ordinary unmapping, failed image installation and
process teardown release references. The final release frees the frame.
Tracking flags stay out of hardware page permissions. Interrupt exclusion
serializes the index on the current single-CPU kernel. A future SMP kernel
will need cross-CPU synchronization. The `memstat` monitor command reports
live indexed frames, references and the peak number of avoided page copies
since boot. Those counters describe physical sharing. Process RSS still
includes mapped shared pages in each address space.

### Reproduction

Use the standard Linux Node Silver images and a Q35 ISO built with the
updated kernel and virtio enabled. For the A/B measurement, preserve a
copy of the pre-change virtio ISO and pass it to `--baseline`. Omit that
option to check only sharing and reclamation.

```sh
python3 tools/node_exec_memory.py --kvm --kernel-iso build/node-linux/virtio.iso \
  --baseline /path/to/before.iso
python3 tools/node_code.py --silver --web --shared-exec --kvm --build build/node-linux \
  --iso build/node-linux/virtio.iso --app ports/srvros/node/linux/runtime/npm/react \
  --from-workspace build/node-linux/m36/suite.ext2 --workspace build/node-linux/new42.ext2 \
  --chromium /path/to/chrome
```

The second test requires a new disk, TypeScript, Oxlint, a separate Node
process for Vite and a Linux Chromium binary with a matching driver.
It rejects compact mode. Both tests use 1,152 MiB of guest RAM.

### M42 verification

The baseline was SrvrOS `9a50e1da9`. Only the kernel changed between
the two Q35/KVM memory runs. Both used the same Node 24.16.0 executable.
The guest parent sampled OS free memory before launching its child.
The child sampled free memory while both processes were alive.

| Incremental guest physical memory | Bytes | MiB |
| --- | ---: | ---: |
| Baseline | 167,157,760 | 159.4 |
| With executable sharing | 16,269,312 | 15.5 |
| Reduction | 150,888,448 | 143.9 |

The loader recorded 36,843 avoided page copies at peak. The 90.3%
reduction applies to the incremental cost in this two-process probe.
The fixed kernel index and other first-process costs are outside that
delta. After exit there were zero live indexed frames and references.

The Silver run used the M41 Node image and the new kernel with an
unmodified copy of the M36 workspace. The companion revisions were
SrvrApps `6815962d0`, SrvrUI `290014624` and SrvrPorts `f939d917d`,
whose tree matches the merged pin `c17707b05`. Linux Chromium verified
a Vue hot update without reloading and two counter clicks each in
TypeScript and React. All three Vite processes stopped. Code and Silver
exited zero. The seven source files matched expected bytes after unmount
and e2fsck passed. The guest-wide peak was 109,671 avoided page copies
(428.4 MiB). All indexed frames and references were released.

The [loader host test](../tools/test_process_loader.c) also changes the
last byte of one page while a previous image is live, injects mapping
failure, forks, retires the original process first and checks final
frame reclamation. It verifies writable, partial and BSS pages stay
private and that ownership flags never reach the page tables.

## Server debugging in Srvr Code (M43)

The full Node runtime now includes the native V8 inspector, Node protocol
handlers and `node:inspector`. The [launcher](../userspace/code/node-session.mjs)
starts the saved entry file in its package directory with
`--inspect-brk=127.0.0.1:0`. It reads the assigned WebSocket URL from
the new child's stderr. The [debugger](../userspace/code/debug.mjs)
runs inside SrvrOS. No browser, host debugger or inspector port forward
is required. Use trusted projects and guest processes. An inspector
client can control the debuggee.

On a newly staged disk, open a saved JS or TS server file. Set a breakpoint
with F9 or the gutter and launch with Ctrl G. A hollow breakpoint fills when
V8 binds a matching executable location. Node pauses on entry. The debugger
steps over up to four unmapped TypeScript prologue statements on entry. Use Ctrl R to
continue to the first breakpoint, or to pause running code.

- Ctrl J steps over, F11 steps into and Ctrl U steps out.
- Left and Right select mapped stack frames. Up and Down select variables.
  Enter expands own data properties without calling getters. Repeat on nested objects.
- Ctrl D toggles output while running or after exit. Esc hides the output
  panel. F12 detaches and Ctrl G stops a running child, including a detached one.
  The debugger disconnects when Node reports it is waiting to exit.
- Vite browser debugging and Node debugging share one session slot.

The launcher runs JavaScript directly. For `.ts`, `.cts` and `.mts`, it uses
the project or workspace TypeScript compiler with NodeNext modules, ES2022
and inline source maps. This is a standalone emit with `--ignoreConfig`
and `--noCheck`. It does not apply project-specific path aliases, copy
assets or run a bundler. The language server handles diagnostics separately.
Emitted files live in a temporary directory under the package and are
removed on session exit. Breakpoints and stack frames use the original
source lines. Scope is the launched process and mapped package files.
See [M44](#worker-debugging-remote-attachment-and-typescript-projects-m44) for workers, remote attachment and project builds.

Run the [HTTP exercises](../tools/node_code_server.py) with
`make -j1 test-node-silver NODE_APP_FLAGS="--kvm --node-debug"`.
Add `--from-workspace build/node-linux/m36/suite.ext2` to reuse a clean
M36 seed. For manual use add `--interactive --workspace PATH` with a
new disk path. The runner prints the two loopback HTTP URLs. Each example
serves one request. Only the automated fixture session enables variable
and child output tracing. Rebuild older editor disks from their seed to
install the new debugger modules.

### M43 verification

The Linux cross-build used the pinned Node 24.16.0 source, the native
inspector generators, the updated [resolver](../userspace/lib/include/netdb.h)
and libc++ `bind.cpp`. Rebuild the SDK and kernel together for
[TCP loopback](posix-supported-profile.md). The kernel host test in
`make test-net-lifetime` connects two processes, checks listener scope,
transfers data and checks that no frames reach the Ethernet sink.

In KVM with 1,152 MiB and a copy of the M36 workspace, Silver launched
Code with TypeScript and Oxlint. Both entries paused at line 1. Requests
used `/?qty=6` and the inspector port stayed inside the guest.

| Entry | Breakpoint and expanded object | Step over | Step out and HTTP 200 |
| --- | --- | --- | --- |
| `service.js` | Line 5, quantity 6 and price 75 | Line 6, subtotal 450 | Line 13, total 495 |
| `checkout.ts` | Line 10, units 6 and price 80 | Line 11, amount 480 | Line 18, total 360 |

Both children exited zero. The editor and desktop closed cleanly.
The source files were unchanged, the emit directory was gone and the
workspace passed e2fsck. Captures are in `build/node-linux/silver-captures`.

## Worker debugging, remote attachment and TypeScript projects (M44)

Use a newly staged editor disk with M43's Node runtime and kernel.
The [debugger](../userspace/code/debug.mjs) enables NodeWorker before
releasing a launched process. New workers pause on entry. Ctrl L cycles
through Main and attached workers, including workers that are still
running. The header and call stack identify the selected thread. Each
thread keeps its own protocol requests, script IDs, pause state, frames
and variables. F9 shares source breakpoints across threads. Ctrl R,
Ctrl J, F11 and Ctrl U control the selected thread. A worker can pause
while the main thread continues. Exiting the selected worker returns
focus to Main. F12 detaches the whole session.

### Attach to a running Node process

Use an inspector you control and a trusted connection. The inspector
can control the remote process. Keep the listener private and avoid
publishing the WebSocket URL in source control or logs.

Open the matching local package and press Ctrl H (Debug → Attach Node).
The editor reads `/vol/code/attach.json` on each attach. Its `endpoint`
is the explicit inspector WebSocket URL reachable from the guest.
Set `remoteRoot` to the absolute POSIX path of the matching package on
the remote host, without a trailing slash. The debugger maps file URLs
under that directory to the active package and skips dependencies.
[M45](#open-sources-from-a-remote-inspector) can also load missing or
different scripts from the attached inspector. Use F12 to detach.
The editor never owns or terminates an attached process.

For interactive QEMU runs, supply `--node-inspector "$INSPECTOR_URL"`
and `--remote-root "$REMOTE_PACKAGE"` alongside `--interactive --silver`
and `--workspace PATH` to [node_code.py](../tools/node_code.py).
The runner stages the attachment for that session and removes the file
after unmount. QEMU user networking uses `10.0.2.2` for the Linux host.
The test uses a dedicated host process listening on host loopback.
Use a separate session for browser debugging.

### Select a TypeScript project

Set the following field in the entry package's `package.json` and use
Ctrl G on a saved TypeScript file.

```json
{
  "srvrCode": {
    "tsconfig": "tsconfig.debug.json"
  }
}
```

The [launcher](../userspace/code/node-session.mjs) runs the installed
TypeScript compiler with `--project`. The config must resolve inside the
package. TypeScript handles inheritance, file selection, module format,
target and type checking. The launcher forces JavaScript and declaration
emit, incremental metadata and inline maps with source content, redirects
outputs into the session directory, and identifies the entry by its map.
It stops on a compiler error or excluded entry. Without the field, Ctrl G
uses the M43 standalone emit. This is a single project compilation.
For project references, see [M45](#build-and-debug-an-npm-workspace).
Runtime alias resolution and asset copying remain outside this workflow.

### Verification

Run `make -j1 test-node-silver NODE_APP_FLAGS="--kvm --node-debug"`
or add `--from-workspace build/node-linux/m36/suite.ext2` for a clean
seed. The [Silver test](../tools/node_code_server.py) uses 1,152 MiB,
both language servers, four [example files](../tools/fixtures/node-debug)
and a Linux Node executable on PATH. The JavaScript HTTP total is 495.
The checkout uses [an inherited configuration](../tools/fixtures/node-debug/tsconfig.debug.json)
and returns 360 after stepping through its TypeScript source. The
worker invoice shows a count of 7, rate of 12, credit of 4, gross of 84
and result of 80. The remote report uses three records totaling 180.
The attached Linux process finishes after detach and reports an average
of 60. The test checks source preservation and temporary output cleanup.

## Project references, workspaces and remote sources (M45)

### Build and debug an npm workspace

Open a member of a trusted npm workspace. The [launcher](../userspace/code/node-session.mjs)
walks up from the active package and checks its relative path against
the ancestor manifest's `workspaces` patterns. The nearest matching root
defines the debugger's source scope. The entry package remains the
working directory. Save edits across the workspace before Ctrl G.
The compiler can be installed in the package, workspace or editor root.

For a reference build, put a solution path in the entry package's
`package.json`. This path is relative to that package and must resolve
within the workspace. Use either `build` or the M44 `tsconfig` field.

```json
{
  "srvrCode": {
    "build": "../../tsconfig.json"
  }
}
```

Install workspace dependencies first. Configure each referenced package
for composite emit, with package entry points resolving to its JavaScript
output. See the [orders and pricing example](../tools/fixtures/node-workspace).
Selecting Ctrl G on a TypeScript entry runs native `tsc --build` with
inline source maps. TypeScript determines project order.
[M46](#run-or-watch-a-workspace) reuses existing build outputs. **This mode writes to the configured build directories.**
JavaScript, declarations and build metadata remain there after debugging.
The standalone and single-project modes still clean up temporary files.

Set F9 breakpoints in other packages before launch. Srvr Code registers
script URLs with V8 before releasing the entry, including the generated
locations of TypeScript breakpoints. This covers synchronous imports.
Step over with Ctrl J, step out with Ctrl U and use Left or Right to
move between stack frames. The editor opens the corresponding source tab.
Plain JavaScript entries skip compilation and use normal Node resolution.

### Open sources from a remote inspector

Attach with Ctrl H as described in [M44](#attach-to-a-running-node-process).
The editor requests JavaScript via `Debugger.getScriptSource` for scripts
under the configured remote root. Identical local files use their existing
tabs. Missing or different files open as read-only, in-memory documents
when their frame is selected. While running, Ctrl O opens Remote Sources.
Select a script with the arrows and press Enter, then F9 to set a breakpoint.
F12 detaches and closes the remote tabs. The editor does not save remote
text to disk or submit it to the language servers.

The remote view displays the JavaScript running in Node. It skips
`node_modules`, Node internals, non-file URLs and scripts outside
`remoteRoot`. The limits are 2 MiB per script and 16 MiB of retained
remote text per session. See [M46](#debug-mapped-remote-sources) for
original sources and external maps.

### Verification

Run `make -j1 test-node-silver NODE_APP_FLAGS="--kvm --node-debug"`.
For an existing seed, add `--from-workspace build/node-linux/m36/suite.ext2`
to the flags. The [QEMU driver](../tools/node_code_server.py) runs
`npm install --offline` in the guest for the local workspace. It verifies
cross-package breakpoints and stepping, checks the two sets of build
outputs and compares the staged sources after unmount. The report script
exists only on Linux. The test opens it in Silver, checks save protection,
steps through the calculation and verifies that the process finishes after
detach. Captures are under `build/node-linux/silver-captures`.

## Incremental builds, watch debugging and remote maps (M46)

### Run or watch a workspace

Use [the solution configuration](#build-and-debug-an-npm-workspace)
and open the entry file. Ctrl G starts one debug run. Ctrl K (Debug →
Watch or Stop Node) keeps the entry selected for restarts even when the
active tab changes. F6 selects the next tab and Shift F6 the previous
one. Use Ctrl R to continue from the entry pause. Esc hides output while
the program runs. Save a change in an imported package with Ctrl S.
After a short debounce the [launcher](../userspace/code/node-session.mjs)
replaces its child, reconnects the inspector, restores breakpoints and
pauses at entry again. Ctrl K or Ctrl G stops the session.

The editor uses native directory watches across the workspace. It
skips symlink traversal, hidden folders, dependencies, conventional
output directories (`dist`, `build`, `coverage`) and known compiler
outputs. It watches JS, TS, JSX, TSX and JSON files. Edits arriving
during compilation schedule another pass. A failed compile leaves the
watcher active so a later save can recover. Short-lived programs may
exit between edits. A running child is terminated on restart, so keep
state outside the process if it must survive reloads. Watch mode owns
local children only.

TypeScript's solution builder uses its own build metadata to decide
which references to rebuild. The first debug build creates a complete
output index named `.srvr-code-<solution filename>.outputs` beside the
solution. It contains local paths and should stay out of version control.
Subsequent runs merge the compiler's changed output list with the index.
An absent or invalid index, or missing indexed output, triggers a full
build. Clean the configured output directories and index together when
changing build layouts. Standalone and single-project TypeScript launches
still use temporary directories.

### Debug mapped remote sources

The [inspector client](../userspace/code/debug.mjs) reads inline base64
JSON maps and supports external version 3 maps with embedded
`sourcesContent`. To use a separate map server, supply an explicit
`--remote-map-base` alongside the [attachment options](#attach-to-a-running-node-process)
or set `mapBase` in `/vol/code/attach.json`. For example, a script at
`/srv/shop/dist/report.js` with a relative `report.js.map` and the
following settings uses `https://maps.example.test/shop/dist/report.js.map`.

```json
{
  "endpoint": "ws://10.0.2.2:9229/REPLACE-WITH-SESSION-ID",
  "remoteRoot": "/srv/shop",
  "mapBase": "https://maps.example.test/shop/"
}
```

Use a trusted server that mirrors the remote package layout. The
debugger accepts package-relative sidecars and file paths under the
configured root. It does not follow redirects or use a map server
chosen by the remote script. There is no external request without a
configured base. Source paths must resolve inside the remote root.
The client limits maps to 2 MiB and 64 sources. Missing or unsupported
maps fall back to generated JavaScript. Ctrl O lists read-only remote
sources. Set F9 breakpoints and inspect stack frames in original source
coordinates. F12 detaches and closes the remote tabs.

### Verification

Run `make -j1 test-node-silver NODE_APP_FLAGS="--kvm --node-debug"`
with Linux Node 24 and the M43 runtime. The optional M36 workspace seed
also works. The [QEMU test](../tools/node_code_server.py) uses a disposable
workspace. TypeScript emits two JS files initially, none on an unchanged
run and only `price.js` after a rebate edit. The order total changes
from 240 to 225. The running dispatch server restarts on port 3182 after
a JavaScript shipping edit. HTTP requests return 200 with costs of 17
before the edit and 23 afterwards. The harness checks both edits after
unmount, validates the other source files and verifies build artifacts.
The Linux report
process runs transformed JavaScript. Silver retrieves its map from a
dedicated loopback server and pauses at `remote.ts` lines 9 and 10
with a count of 3 and total of 180. The process reports an average of
60 after detach.

## Conditional breakpoints, logpoints and evaluation (M47)

Open a JavaScript or TypeScript source and move to an executable line.
Use **Debug → Condition or Logpoint** (Ctrl T). Tab switches between
the two modes. Enter applies the expression, Backspace deletes the last
character, Ctrl U clears the input and Esc cancels. Ctrl T reopens the
existing expression. F9 removes any point on the line or adds a regular
breakpoint. Local points survive watch restarts and editor relaunches (M48).
Remote-only points disappear on detach.

| Gutter | Action at the line | Example in the pricing package |
| --- | --- | --- |
| Red | Pause every time | F9 on the gross calculation |
| Gold | Pause when the expression is truthy | `quantity >= 10` |
| Teal | Print the value and continue | `units * rate` |

The [debugger](../userspace/code/debug.mjs) sends the condition to V8,
including for imports registered before their first execution. Logpoints
write a source label and the value to the target's console. Ctrl D opens
local Node output while running or after exit. Attached applications
write to their own console. Use trusted expressions only. Both kinds of
point run JavaScript in the target and can have side effects. Avoid
logpoints on processes whose stdout carries a machine-readable protocol.

While paused, select a frame with Left or Right, then use **Debug →
Evaluate Expression** (Ctrl E). Enter a JavaScript expression using the
runtime names in that frame. The result appears at the top of Variables.
Enter expands an object. A new evaluation replaces the previous result.
Changing frames or resuming clears it. V8 gets a one-second evaluation
timeout and a request to reject potential side effects. Calls or getters
may therefore fail. Source maps translate locations only. TypeScript type
syntax and renamed or optimized-away bindings are unavailable.

### Verification

Run the [M46 guest test](#incremental-builds-watch-debugging-and-remote-maps-m46)
and `node --test tools/test_node_code*.mjs`. The guest enters expressions
through Silver in the linked orders and pricing packages. Each function
receives a sample and a real order. Both calls log values and only the
second stops. The test evaluates the gross price and shipping weight,
edits both packages under watch, and checks the restarted applications.
It also evaluates a worker's nested order data and a mapped remote report.

## Persistent breakpoints, watches and exception stops (M48)

The Silver editor keeps debugger preferences on the workspace disk in
`/vol/code/debug-state.json`. Use the same disk with `--workspace` and
`--reopen --interactive` to keep them between QEMU sessions. A newly
staged disk starts with no points or watches and exception stops off.
The file contains expressions in plain text. Keep the disk trusted
because conditions and logpoints run in the target when hit.

- **F9** and **Ctrl T** save local breakpoints, conditions and logpoints
  as workspace-relative files and line numbers. They are restored before
  launching Node, including for referenced TypeScript packages. Recheck
  line numbers after external edits. Missing files, symbolic links, paths
  outside the open roots and remote-only sources are skipped.
- **Ctrl Shift E** opens the watch prompt. **Ctrl E** also opens it when
  running. When paused, Ctrl E starts a one-time evaluation and Tab
  switches to Watch. Enter saves, Up and Down browse saved expressions,
  Delete removes the selected watch and Esc cancels. The list holds up
  to 16 expressions. Gold rows in Variables show watches for the current
  frame. A watch outside its scope shows an error alongside the other
  results. Changing frames, stepping or stopping again refreshes them
  using the same V8 side-effect checks as Ctrl E.
- **Ctrl X** cycles exception stops through `none`, `uncaught` and `all`.
  The sidebar shows the mode. The inspector applies the filter to the
  main thread and workers. The pause footer shows the exception or
  promise rejection. Ctrl R continues execution, including normal catch
  handling or process termination for an unhandled error.

### Verification

Run `make -j1 test-node-silver NODE_APP_FLAGS="--kvm --node-debug"`
and `node --test tools/test_node_code*.mjs`. The
[Silver test](../tools/node_code_server.py) closes the editor and starts
a second process on the same disk. It checks a restored logpoint,
conditional stop, regular breakpoint, watch and exception setting.
The TypeScript order crosses a credit limit and catches the error.
The JavaScript shipping check exceeds its budget, pauses on the
uncaught error and exits with status 1 after continuing. The harness
also checks the saved settings after unmount.

## Breakpoint management, hit counts and relocation (M49)

Open **Debug → Manage Breakpoints** (Ctrl M) before launch, while
running or at a pause. The list includes all open workspace roots
and any remote-only points. It starts at the cursor's breakpoint
when present. F9 still adds or removes a point in the editor.

| Key in the manager | Action |
| --- | --- |
| Up / Down | Select a breakpoint, condition or logpoint |
| Enter | Open its file and go to its line |
| Space | Disable or re-enable the point |
| Delete | Remove the point |
| H, number, Enter | Start stopping on the specified matching hit |
| R | Reset the selected hit count |
| Esc or Ctrl M | Close the manager |

For example, set a breakpoint on the shipping calculation, press Ctrl M
and type H, 2, Enter. Continue past the sample shipment. The editor
stops on the second qualifying shipment and every subsequent one.
Set the threshold to 1 to stop on every match. The inspector checks
the source condition first. Logpoints print without pausing and
count visits separately (M50). Counts combine main and worker hits in one debug
run. A new launch, watch restart or point replacement starts a fresh
count. Disabled state and thresholds survive relaunch. Counts do not.

Srvr Code moves markers during editing, including undo and redo.
Splitting a line before its first token moves the marker with the
statement. Deleting a complete marked line removes its point. If
two marked lines merge, the earlier point takes precedence. Saved
coordinates change when you save the file. Restart the target to use
the changed code, or use Ctrl K for automatic rebuild and restart.
Recheck positions after edits made outside Srvr Code.

### Verification

Run `node --test tools/test_node_code*.mjs` and
`make -j1 test-node-silver NODE_APP_FLAGS="--kvm --node-debug"`.
The [Silver workflow](../tools/node_code_server.py) manages TypeScript
points across a relaunch, stops on the second JavaScript shipment and
inserts a blank line above both packages' computations. The test checks
the new logpoint and pause locations in the restarted targets and the
saved lines and threshold on the unmounted workspace disk.

## External edits and logpoint counts (M50)

Srvr Code uses [native directory notifications](../userspace/code/external.mjs)
for local tabs and files with saved breakpoints. Changes from an editor,
formatter or generator can arrive as writes or as atomic replacements.
After a short debounce, clean tabs reload, clear their old undo history
and notify the language servers. An unchanged disk image, including a
notification from Ctrl S, leaves the document alone.

An exclamation mark on a tab indicates a conflict or unavailable file.
The editor keeps unsaved edits and refuses to overwrite a conflicting
disk version. Use [Ctrl N to merge](#side-by-side-comparison-and-three-way-merge-m51)
or copy any work you want to keep before choosing **Ctrl
Shift R** twice to discard the buffer and reload. For a missing file,
restore it on disk and retry with Ctrl Shift R. If a watch restart was
skipped because the workspace had unsaved changes, resolve them and
stop and restart watch debugging with Ctrl K.

The debugger records fingerprints of marked lines and their neighbors
in the workspace settings. It looks for the statement after an external
edit, including when reopening the workspace. Neighboring lines help
identify repeated statements and edits to the statement itself. Review
disabled points in Ctrl M after ambiguous changes. A point may disappear
if two map to the same line. Existing processes still execute the code
they loaded. Ctrl K restarts with the new locations automatically.

**Ctrl M** shows the number of visits to each logpoint alongside
breakpoint counts. **R** resets the selected counter. The inspector
installs a randomly named runtime binding in targets with logpoints.
Each visit reports a point identifier independently of console output,
including when evaluating the expression throws. Counts combine workers
and the main thread, reset at launch and stay out of saved settings.
Logpoints remain non-stopping and have no first-stop threshold.

### Verification

Run `node --test tools/test_node_code*.mjs` and
`make -j1 test-node-silver NODE_APP_FLAGS="--kvm --node-debug"`.
The [guest terminal helper](../tools/fixtures/node-debug/change.cjs)
atomically replaces TypeScript pricing code and rewrites JavaScript
shipping code in place. The [Silver workflow](../tools/node_code_server.py)
checks both logpoint counts, relocated stops, order totals, HTTP
responses, a conflicting unsaved edit and the final disk contents.

## Side-by-side comparison and three-way merge (M51)

Press **Ctrl N** in a local tab to compare your editor buffer on the
left with the current disk file on the right. An exclamation mark on a
dirty tab means the file also changed outside the editor. Press **B** to
swap the left pane between your edits and the last saved version, which
is the common base. Line numbers belong to each pane. Arrows scroll
both panes together. Page Up, Page Down, Home and End move vertically.

The [merge engine](../userspace/code/merge.mjs) combines independent
line edits and takes identical edits once. It highlights overlapping
changes that need a decision. Use Tab to cycle through those conflicts.
Choose an action for the selected block, then press Tab to review the
next one. You can revise a decision before applying.

| Key | Keep |
| --- | --- |
| 1 | Your local block |
| 2 | The disk block |
| 3 | Both blocks in local then disk order |
| 4 | The original block from the saved base |

**Esc** cancels review. **Enter** requires a decision on every conflict
and checks that the disk snapshot is still current. It applies the result
to the buffer as one undoable change. Review or edit it, then **Ctrl S**
to save. An ordinary comparison with no incoming edits closes without
changing the buffer. If the file changes again, reopen Ctrl N to review
the new version. Ctrl Shift R still discards local edits after confirmation.

Breakpoint relocation also uses the alignment between the old and new
versions and fingerprints of nearby lines. A unique named declaration
can retain a point when both its initializer and neighboring lines
change. Old three-line anchors remain readable. Inspect ambiguous moves
in Ctrl M. This is line-based comparison. It does not understand semantic
conflicts or Git index stages. Large rewrites without common lines may
appear as one block to bound memory use.

### Verification

Run `node --test tools/test_node_code*.mjs` and
`make -j1 test-node-silver NODE_APP_FLAGS="--kvm --node-debug"`.
The [Silver test](../tools/node_code_server.py) compares local edits
with a guest terminal writer, combines independent TypeScript changes,
checks that an unresolved JavaScript conflict blocks application, then
selects the disk calculation while retaining another local change. It
undoes and redoes the merge, saves, and checks the restarted applications,
relocated breakpoints and logpoints, and the unmounted workspace contents.

## Git staging, commits and merge resolution (M52)

Open a file in a trusted local repository and press **Ctrl Shift G**.
Srvr Code finds the nearest repository under the workspace and runs the
bundled SrvrOS Git 2.56.1 client. For a new project use
`/vol/code/git init` from its directory in the terminal. Set the repository's
`user.name` and `user.email` with `/vol/code/git config` before committing.

| Key | Source Control |
| --- | --- |
| Up, Down, R | Select a path or refresh branch, index and working tree |
| Enter | Open the file or review its unmerged index stages |
| D, I | Compare index to disk or HEAD to index. Esc returns to the list |
| S, U | Stage a saved file or unstage it while preserving the working copy |
| C, Enter | Type a one-line message and commit the entire index |
| Esc | Cancel the message or close Source Control |

During a merge, Enter reads Git stages 1, 2 and 3 (base, ours and theirs).
B toggles the base view. Use Tab to visit each overlap and 1, 2, 3 or 4 to
keep ours, theirs, both or the base. Enter applies the combined result to
the buffer after checking the index stages and disk again. Ctrl S saves.
Return to Source Control and stage the resolution explicitly. Git writes
the merge parents when you commit. Changing staged content while typing a
message requires a fresh review.

M52 works at file granularity. Renames appear as deletion and addition.
Review supports regular UTF-8 text with both sides present, including add/add,
within the 2 MiB editor and command output limits. Resolve delete/modify,
binary and custom merge cases separately. Use a standard repository with a
`.git` directory. Panel commits disable hooks and signing. See M53–M58 for remotes,
branch operations and additional history controls.

Run `make -j1 test-node-silver NODE_APP_FLAGS="--kvm --git"` on Linux with
Git installed. Optionally add `--from-workspace PATH` for a private copy of
a fresh M34/M36 disk. For manual use add `--interactive --workspace NEW.ext2`
and use `--reopen` in place of `--from-workspace PATH` on subsequent launches.
The automated suite creates a divergent two-branch npm workspace with
Linux Git, resolves it in Silver and commits a separate JavaScript edit.
It checks the TypeScript order total and JavaScript HTTP response in the
guest, then extracts the repository for Linux Git fsck, history, tree and
index checks. Captures are under `build/node-linux/silver-captures/git-*.png`.

## Git branches, remotes and partial staging (M53)

Open Source Control with **Ctrl Shift G** in a trusted workspace.

| Key | Action |
| --- | --- |
| B | List local branches. The current branch has an asterisk |
| N in branches | Type a name and press Enter to create and switch |
| Up, Down, Enter in branches | Choose and switch to a local branch |
| M in branches | Fast-forward the current branch to the selected local branch |
| Delete in branches | Confirm deletion of a merged branch with Enter |
| H or J | Review working hunks to stage or reverse staged hunks to unstage |
| Up, Down in hunks | Choose a hunk. Page Up/Down and Left/Right scroll within it |
| Enter in hunks | Apply only the selected change to the index. The working file stays intact |
| F, L, P | Review fetch, fast-forward pull or push for the current branch on origin |
| Esc | Back out without applying the operation |

The hunk view shows the patch to apply, including reversed additions and
deletions for J. Only modified regular text files with unchanged mode and
a diff within the 2 MiB command limit qualify. A fresh diff must match the
preview. Use S or U for whole files, including additions and deletions.
Save or reconcile open edits before switching branches, merging or pulling.

Configure the remote in the project terminal with
`/vol/code/git config remote.origin.url https://host/path.git`. Review the
URL, branch and local commit before pressing Enter. The panel rechecks all
three and uses the SrvrPorts native Smart HTTPS client. It supports anonymous
HTTPS access and the same branch name on both sides. Push requires an existing
remote branch with a compatible history and a server allowing writes.
M58 adds optional authentication and branch publication. The panel never
forces updates or retries pushes.
Interactive disks use the pinned Node public roots in `/vol/code/git-ca.pem`.
For a private CA, install the appropriate trusted PEM bundle there.

Run the expanded M52 command with `--git`. The automatic test uses OpenSSL,
a temporary CA and a loopback-only Linux Git HTTP backend. It creates a topic
branch, reverses a staged hunk, commits two edits to shipping.js independently,
switches, fast-forwards and removes the merged branch. After a push the server
changes the shipping rate. Silver fetches and pulls, then runs the TypeScript
order and JavaScript HTTP applications. Linux checks both object stores, refs,
the exact intermediate blobs and the final working tree. No external repository
is involved. Interactive runs leave origin configuration to the user.

## Divergent branch merges and abort (M54)

From **Ctrl Shift G**, press **B**, select another local branch and press
**G**. Check the current and incoming commits and confirm with Enter.
This requests a two-parent merge with `--no-ff --no-commit`. Use **M**
instead for a fast-forward. A clean merge pauses for index review and a
commit message. An already integrated branch needs no commit. If conflicts
occur, Source Control selects the first unmerged path. Use Enter for the
M52 conflict editor, save and stage the resolution, then commit with **C**.

During a merge, press **A** in Source Control to review an abort. Esc cancels.
Enter runs `git merge --abort`, which can discard resolutions and other
changes staged since the merge began. Save or reconcile affected buffers
first. Srvr Code checks the current branch, both commit IDs and index entries
again before acting. Starting a merge requires an index matching HEAD. Git can
refuse a merge if local edits overlap incoming changes.

The editor builds the pinned Git client with the additional upstream stash
builtin. Git invokes it internally to preserve local edits during merge
strategy selection. The editor puts its own client directory first on the
Git child process search path. No SrvrPorts pin change is required.

The automated `--git` suite now starts with divergent branches on disk.
Silver creates the TypeScript conflict, aborts, checks the unrelated
JavaScript edit remains, repeats the merge and resolves it before continuing
the M53 workflow. Host tests also cover clean merges, moving branch tips and
a changed index during abort confirmation.

## Stashes, commit history and file history (M55)

From **Ctrl Shift G** press **T** for stashes, **V** for commits reachable
from HEAD or **Y** for the active editor file's history. Up and Down select
an entry. Page Up and Page Down browse 50 entries at a time. Enter opens a
read-only patch. Scroll with the arrows or page keys, use Home and End to
jump and Esc to return. No checkout is needed. Commit lists keep the tip
from when the list opened. Reopen to refresh. File history uses Git's
single-file rename detection and shows the paths from that revision.
Merge patches compare against the first parent.

In the stash list, use **N** to save tracked edits with an optional message,
**A** to apply and keep a stash, **P** to pop or **Delete** to drop. Enter
confirms and Esc cancels. Save editor buffers first. New untracked files
stay on disk. Applying or popping requests restoration of the saved index
so partially staged changes can be recovered. Git can refuse if the index
cannot be restored. If a pop conflicts, Git retains the stash. Resolve the
unmerged files in Source Control before continuing. Drop permanently removes
the selected stash from the list. Srvr Code checks its object ID before acting.

History and patches share the 2 MiB UTF-8 command output limit. Deep file
history walks from the pinned tip to follow renames. The Silver `--git`
test previews a TypeScript revision and a named stash, applies and drops it,
then saves and pops a partially staged JavaScript edit. It verifies separate
commits for both hunks and an empty stash list after the application checks.

## Branch graph and commit editing (M56)

Press **Ctrl Shift G**, then **G** for the graph of local and remote-tracking
branches. The graph shows up to 200 commits in topological order, draws up to
ten lanes and labels branch tips and HEAD. Up and Down select a commit.
Enter opens its read-only patch. Esc returns to the previous view.

| Key in graph | Operation |
| --- | --- |
| C | Cherry-pick a non-merge commit onto the current branch |
| R | Revert a non-merge commit with a new commit |
| A | Amend HEAD with the current index. Leave the message blank to keep it |
| I | Plan an interactive rebase onto the selected commit |

Confirm with Enter. Git preserves unstaged edits during amend. Save editor
buffers first. Cherry-pick, revert and rebase require clean tracked files.
Srvr Code rechecks HEAD, branch and staged entries before applying the review.
Amending or rebasing rewrites history. Use a private branch for these actions.

## Interactive rebase and conflict recovery (M57)

Select the target in the graph and press **I**. To rewrite recent history
on the same branch, select the parent of the oldest commit to change.
The plan starts at the merge base and lists commits oldest first. It supports
one to 50 linear commits. Choose a shorter range if it spans a merge.

- Up and Down select a row. K and J move it earlier or later.
- P picks, S squashes into the previous retained commit and D drops.
  The first retained commit must be a pick. Squashes combine messages.
- Enter reviews the plan and Enter again runs the native interactive rebase.
  Esc backs out. The compiled sequence editor supplies only the reviewed
  action names and full commit IDs to Git.

When a replay stops, open each conflicted path, review the Git stages,
save and stage the resolution. During rebase, ours is the destination
with already replayed changes and theirs is the commit being replayed.
In Source Control press **X** to continue, **Z** to skip the current commit
or **A** to abort. Confirm the action with Enter. Skip and abort can discard
conflict resolutions. Git keeps operation state in the repository.

## Authenticated HTTPS and branch publication (M58)

**K** in Source Control confirms or disables use of the mounted credential
for the displayed HTTPS origin. Closing Source Control also disables it.
**O** publishes the current branch under the same name. Publication sends
the reachable history and requires a missing remote branch. The server
must accept creation with a zero old object ID. An existing branch is
refused, including a concurrent creation. Use **P** for a subsequent
fast-forward push. The client updates the remote-tracking ref. The transport
uses SHA-1 repositories and retains the native 16 MiB push request limit.
There is no force push, automatic retry or automatic upstream configuration.

Use a trusted guest and workspace. For an interactive Linux launch add
`--git-credential PATH` to `--silver --git --interactive --workspace PATH`
using separate paths for the credential and disk. The private host file
uses the [Git HTTPS record](git-https.md) with the exact origin URL,
username and token on separate newline-terminated lines. Keep it outside
the project. Supply only its path to the launcher. The launcher mounts a
read-only memory-backed volume at `/auth` for the VM lifetime. Other guest
processes can read that mount. The panel toggle controls Git's use of the
record and does not unmount it. The native client checks the exact URL
before authenticating. No token is stored in project configuration.

Run `make -j1 test-node-silver NODE_APP_FLAGS="--kvm --git"` with the updated
kernel. The app, project and optional credential use three VirtIO disks.
The suite uses a private loopback Git server, a disposable CA and a generated
credential. It squashes two shipping commits on release, resolves a conflicting
cherry-pick, reverts and amends, then publishes release. Linux Git verifies
the remote trees and parent chains. The order and dispatch applications run
on main after returning from release. Screenshots are in
`build/node-linux/silver-captures/git-*.png`.

## Editing paused programs in Srvr Code (M59)

Launch a Node entry with Ctrl G. At a pause, the following controls act on
the selected thread and frame.

- Up and Down select variables. Press V on a marked local, closure or catch
  binding, enter a JSON value and press Enter. Quote strings. The editor
  also accepts `undefined`, `NaN`, `Infinity`, `-Infinity`, `-0` and decimal
  BigInt literals. Esc cancels. V8 writes the binding in the paused program
  and the editor reads it back and refreshes watches. This can change
  application behavior beyond the pause. It leaves source files alone.
  Watch expressions and block and module bindings are read-only. See M60 for property edits.
  The inspector can reject optimized or unavailable bindings.
- S opens the project stack. Tab includes runtime frames. Select a mapped
  frame and press Enter to open its source and load its variables. Unmapped
  frames show their script locations for context. Left and Right scroll
  long paths in the list. Outside the list they switch project frames.
- Ctrl X cycles exception stops through none, uncaught and all. At an
  exception or promise rejection, X opens the message, caught status when
  available, own data properties and project and runtime locations. The
  inspector skips accessors. Use arrows, Page Up/Down and Home/End to
  navigate either view. Esc returns to the pause.

Ctrl M opens breakpoint management. F switches between the current file
and all files. I edits the selected condition or logpoint. D and E disable
and enable the listed points, T resets their hit counts and C followed by
Enter clears them. Esc cancels. These operations include worker bindings.

Run `make -j1 test-node-silver NODE_APP_FLAGS="--kvm --debug-edit"` for the
focused QEMU test. Use `--node-debug --interactive --workspace <new-disk>`
instead of `--debug-edit` for a manual session. The automated test runs the
orders and pricing npm workspaces, changes a TypeScript argument, inspects
a caught credit limit error, then replaces the JavaScript shipping items
and checks the HTTP response. After shutdown it compares the fixture files
and checks the saved breakpoint and exception settings.

## Nested objects and expression edits (M60)

While paused, select an object or array with Up and Down. Enter or click
to expand it, then repeat on a child. Closing a branch hides all its
descendants. The viewer shows up to 40 own data fields per expansion
and eight levels per path, including cyclic objects. Accessors and
functions are omitted from the property list. Proxies cannot be expanded.

Select a writable field marked `field V` and press V. The prompt starts in
literal mode. Tab switches between literal and expression input for both
fields and bindings. Enter applies the edit. Esc cancels. Expressions run
in the selected JavaScript frame with V8 side-effect checks and a one-second
timeout. Use runtime names even in mapped TypeScript. Passing an existing
object by expression preserves its identity, so changes can affect other
references to it. A watch or evaluation may create a temporary object whose
changes disappear on reevaluation.

The debugger checks the own property descriptor before writing, refreshes
variables and watches, and reopens the edited path if available. Symbol keys
and read-only properties cannot be edited. No new keys are created.

Run `make -j1 test-node-silver NODE_APP_FLAGS="--kvm --debug-objects"`.
The test changes the TypeScript pricing argument with `units + 3` and
checks an order total of 300. In the JavaScript shipping service it opens
`items`, then index 0, and sets `kg` first to 3 and then to `items[1].kg * 2`. The expected
weights are 8 and 4, so the HTTP response must report a cost of 29.
The test also checks the original sources after the guest exits.

## Interactive debug console (M61)

At a mapped pause, press C to open the console in the selected thread
and frame. Enter evaluates a single JavaScript expression with V8's
side-effect check and a one-second timeout. Each result or error includes
the source file and line. Use runtime names in compiled TypeScript.
Use V in the variable view for explicit changes to the program.

- Tab completes displayed scope names or own data fields on paths such
  as `items[0].k`. Tab and Shift Tab cycle through up to 100 matches.
  Completion walks up to eight identifiers and numeric indexes. It does
  not evaluate the input, call getters or search prototypes.
- Up and Down recall expressions and restore the draft at the end of the
  list. Enter runs a recalled expression against the current frame.
  Left, Right, Home, End, Backspace and Delete edit the input. Ctrl U
  clears the input. The input limit is 512 characters.
- Page Up and Page Down scroll results. Ctrl L clears the output while
  preserving recall. Esc closes the console and returns to the debugger.
  History and output keep up to 100 entries each in memory per thread.
  They survive stepping and frame changes and clear on disconnect.

Run `make -j1 test-node-silver NODE_APP_FLAGS="--kvm --debug-console"`.
The test completes `units * rate` in the TypeScript pricing package,
displays a reference error, then recalls the calculation after changing
the argument and stepping. The result changes from 300 to 375. The
JavaScript service test completes `items[0].kg`, recalls it after a
property edit and checks both the updated weight and the HTTP response.

## Runtime compatibility audit (M62)

The [M62 report](node-audit.md) records the matched runtime, upstream
test sample, guest measurements, application checks and remaining SDK,
kernel and package workarounds. The [roadmap](node-roadmap.md) tracks
longer-term qualification goals.

The [M62.1 follow-up](node-scheduling.md) covers scheduling, CPU and load
accounting, simultaneous TCP listeners and the upstream replay.
The [M62.2 platform audit](node-platform.md) expands the sample to 104
upstream files and covers symlink timestamps and IPv4 bind semantics.

The [M62.3 audit](node-ipv6.md) adds six IPv6 cases, a private Ethernet
peer and a launcher that runs Node as UID and GID 1001.

The [M62.4 network audit](node-routing.md) covers router advertisements,
AAAA resolution, UDP multicast and non-root client and server sockets.

The [M62.5 audit](node-multicast.md) covers router solicitation,
duplicate address detection, IGMP and MLD reports and source filtering.

The [M62.6 audit](node-interfaces.md) covers dual-interface IPv6,
scoped multicast sockets and opt-in forwarding between QEMU links.

The [M62.7 audit](node-mroute.md) covers two IPv4 links, per-interface
DNS and multicast forwarding based on IGMP and MLD reports.

The [M62.8 audit](node-routing-control.md) covers DHCP on both links,
prefix and metric selection, PIM-SSM and IGMP/MLD querier election.

The [M62.9 audit](node-sparse-routing.md) covers DHCPv6, runtime route
changes and static-RP PIM sparse mode for IPv4 and IPv6.

The [M62.10 audit](node-discovery.md) covers DHCPv6 prefix delegation,
PIM bootstrap and shared HTTP listeners in non-root Node clusters.

The [M62.11 audit](node-subnets.md) adds multiple delegated /64s, PIM
address lists, PruneEcho and unprivileged process and shell tests.

The [M62.12 audit](node-jobs.md) covers pipe and descriptor allocation,
detached Node children, process group waits and interactive shell job control.

The [M62.13 audit](node-terminal.md) covers regular-file allocation,
continued waits, background terminal I/O and Node file handles.

## Historical runtime notes

The old Node gitlink was unavailable during [checkout recovery](development.md#node-port-recovery).
The WSL build and application results below predate the Linux CLI work.

srvros now carries Node.js as a pinned upstream source checkout:

```text
ports/upstream/node -> v24.16.0 LTS "Krypton" (c7d10158)
```

The first probe used the current LTS release instead of the newest odd/current
line, because LTS gives the port a less volatile target while libc, POSIX, V8,
and libuv support are still moving.

## Configure Probe

Node's configure script does not currently recognize srvros as a destination
OS. A direct configure attempt fails before generating a build graph:

```text
python configure.py --dest-os=srvros --dest-cpu=x64 --cross-compiling ...
configure.py: error: argument --dest-os: invalid choice: 'srvros'
```

A deliberately reduced Linux stand-in configure does complete:

```text
python configure.py --dest-os=linux --dest-cpu=x64 --cross-compiling \
  --fully-static --without-npm --without-corepack --without-ssl \
  --without-sqlite --without-inspector --without-intl \
  --without-node-snapshot --without-node-code-cache --v8-lite-mode --ninja
```

That means the first porting wall is build-system OS registration, not an
immediate configure-time dependency failure. The stand-in profile is only a
probe; srvros should get its own OS flavor so Linux-only assumptions do not
leak into the runtime.

The first local patch queue lives at:

```text
ports/srvros/node/patches/0001-add-srvros-gyp-configure-probe.patch
```

It adds `srvros` to configure/GYP, maps the first POSIX-ish compiler/linker
branches, fixes MSYS Python/Ninja path handling for the probe, and disables a
few Windows/shared-library assumptions that prevented V8 from reaching normal
source compilation.

After applying that patch, `--dest-os=srvros` configure completes. A
non-cross-compiling host probe reaches V8 compilation and stops when Abseil
rejects the MSYS/Cygwin host environment.

The WSL/Linux probe now gets past configure, Ninja graph generation, V8
inspector/Torque generated-file collisions, libuv's first GNU feature visibility
issue, V8's host `mksnapshot` link, bundled c-ares compilation, and the reduced
static `node` link. The build is slow from the Windows filesystem, but it is no
longer blocked at configure, early graph generation, libuv archive generation,
the first major V8 host generator, or the first static Node executable.

Focused WSL-native probes now confirm that both target and host upstream libuv
archives build with the current srvros patch queue:

```powershell
ports\srvros\node\probe-wsl-native.ps1 -ProbeTarget libuv
ports\srvros\node\probe-wsl-native.ps1 -ProbeTarget libuv-host
```

The `mksnapshot` milestone now builds with:

```powershell
ports\srvros\node\probe-wsl-native.ps1 -ProbeTarget mksnapshot
```

The last blocker there was V8's `v8_libbase` source selection: srvros now maps
onto the POSIX/Linux base sources for `platform-linux.cc` and
`stack_trace_posix.cc`, which provide the host OS and debug helpers needed by
the generator link.

The reduced static Node milestone now builds with:

```powershell
ports\srvros\node\probe-wsl-native.ps1 -ProbeTarget node
```

The resulting WSL-host probe binary reports `v24.16.0`, `process.platform` as
`srvros`, and `process.arch` as `x64`. This is not yet a srvros-native
executable, but it proves the patched upstream tree can produce a full static
CLI Node binary shape for the srvros OS flavor. The last two blockers were:

- c-ares needed srvros to select the bundled Linux `ares_config.h`.
- Node metadata needed QUIC version includes and assignments guarded by
  `HAVE_OPENSSL && HAVE_QUIC` for the no-OpenSSL/no-QUIC reduced profile.

The first srvros-native link bridge is now available through:

```powershell
ports\srvros\node\probe-srvros-toolchain.ps1
```

That probe exports `build/sysroot/srvros` with the userspace headers, shared
syscall headers, `crt0.o`, `app.ld`, and `libsrvros.a`, then compiles and links
a tiny C plus C++ executable with the same freestanding Zig/LLD path used by
normal srvros apps. This gives Node and other C/C++ ports a stable local
toolchain contract before the full Node object graph is pointed at the srvros
libc/POSIX surface.

The next bridge probe is:

```powershell
ports\srvros\node\probe-srvros-link.ps1
```

It queries the generated WSL-native Node Ninja graph, translates the final
`node` object/archive inputs to Windows paths, and replays the final link with
srvros `crt0.o`, `app.ld`, and `libsrvros.a`. The expected result today is a
linked static probe ELF at `build/node-srvros-link-probe/node-srvros.elf`; if a
future regression reintroduces unresolved symbols, they are written to
`build/node-srvros-link-probe/unresolved-symbols.txt`.

The first compile-side bridge is now:

```powershell
ports\srvros\node\probe-srvros-compile.ps1
```

It exports `build/sysroot/srvros`, uses the local patched Node checkout for
headers and sources, and compiles selected Node translation units with Zig C++
for `x86_64-freestanding-none`. The default batch now compiles 147 objects:
the two entry objects, a broad libnode/provider slice, V8 libplatform, the
first V8 API/heap/object/profiler/builtin/provider slices, merve, and ADA with
the srvros C++ profile. The initial seed of that list was:

```text
obj/src/node.node_main.o
obj/src/node.node_snapshot_stub.o
obj/src/libnode.node_options.o
obj/src/libnode.node_errors.o
obj/src/libnode.node_metadata.o
obj/src/libnode.node_config_file.o
obj/src/libnode.node_types.o
obj/src/libnode.node_debug.o
obj/src/libnode.node_task_queue.o
obj/src/libnode.node_platform.o
obj/src/libnode.debug_utils.o
obj/src/libnode.util.o
obj/src/api/libnode.callback.o
obj/src/libnode.node_report.o
obj/src/tracing/libnode.agent.o
obj/src/libnode.node_process_events.o
obj/src/libnode.node_process_methods.o
obj/src/libnode.node_buffer.o
obj/src/api/libnode.hooks.o
obj/src/api/libnode.exceptions.o
obj/src/api/libnode.encoding.o
obj/src/libnode.async_context_frame.o
obj/src/libnode.env.o
obj/src/libnode.node_credentials.o
obj/src/permission/libnode.permission.o
obj/src/libnode.node_dotenv.o
obj/src/libnode.json_utils.o
obj/src/libnode.heap_utils.o
obj/src/libnode.node.o
obj/src/libnode.module_wrap.o
obj/src/libnode.node_worker.o
obj/src/libnode.node_main_instance.o
obj/src/permission/libnode.fs_permission.o
obj/src/libnode.tcp_wrap.o
obj/src/libnode.udp_wrap.o
obj/src/libnode.pipe_wrap.o
obj/src/libnode.stream_base.o
obj/src/libnode.stream_wrap.o
obj/src/libnode.compile_cache.o
obj/src/api/libnode.environment.o
obj/src/libnode.node_binding.o
obj/src/api/libnode.async_resource.o
obj/src/libnode.async_wrap.o
obj/src/libnode.node_file.o
obj/src/libnode.path.o
obj/src/libnode.node_report_utils.o
obj/src/libnode.node_snapshotable.o
obj/src/libnode.node_modules.o
obj/src/libnode.node_contextify.o
obj/src/libnode.node_dir.o
obj/src/libnode.node_api.o
obj/src/libnode.node_process_object.o
obj/src/libnode.node_sea.o
obj/src/libnode.node_task_runner.o
obj/src/tracing/libnode.node_trace_writer.o
obj/src/tracing/libnode.node_trace_buffer.o
obj/src/tracing/libnode.trace_event.o
obj/src/tracing/libnode.traced_value.o
obj/src/libnode.node_url.o
obj/src/libnode.node_perf.o
obj/src/libnode.histogram.o
obj/src/libnode.node_messaging.o
obj/src/dataqueue/libnode.queue.o
obj/src/api/libnode.embed_helpers.o
obj/src/libnode.node_report_module.o
obj/src/libnode.node_util.o
obj/src/libnode.node_builtins.o
obj/src/libnode.node_sea_bin.o
obj/src/libnode.signal_wrap.o
obj/src/libnode.node_wasi.o
obj/deps/ada/ada.ada.o
```

The compile probe writes `build/node-srvros-compile-probe/replacements.tsv` so
the link probe can consume replacement objects without duplicating object-name
knowledge. Use `-Objects` for a comma/space separated list or `-ObjectList` for
a text file when expanding the batch.

The first libc++ implementation bridge is:

```powershell
ports\srvros\node\probe-srvros-libcxx.ps1
```

It compiles a focused subset of Zig's bundled libc++ sources against the srvros
sysroot and writes `build/node-srvros-libcxx-probe/libsrvros-libcxx-probe.a`.
`probe-srvros-link.ps1` automatically includes that archive when present. The
current subset builds 38 implementation objects: string, algorithm, memory,
stdexcept, verbose abort, hash, new/new-handler/new-helpers, ios,
ios-instantiations, ostream, locale, typeinfo, exception, call-once,
system-error, chrono, functional, iostream, fstream, error-category,
random-shuffle, vector, variant, optional, any, memory-resource, print,
strstream, valarray, regex, and the first filesystem path/directory/operations
support. It is still a probe
archive, but it now covers the stream/filebuf, filesystem, regex, allocator,
polymorphic-memory-resource, and common utility pieces pulled in by Node
reports, module/path logic, debug output, and the task runner. The deliberate
no-threads profile still excludes the libc++ thread/mutex/condition-variable
sources, and Zig's packaged libc++ tree is missing the `shared/fp_bits.h`
helper needed by `charconv.cpp`, so those remain explicit runtime frontiers.

`probe-srvros-link.ps1` now reads that manifest. Direct final-link objects are
replaced in place; archive members are handled by rebuilding filtered copies of
the affected archives with replaced members removed, then adding the srvros
objects ahead of the archives. This now covers `libnode.a` and dependency
archives such as `deps/ada/libada.a`. Because freestanding C++ mangles
`main(int, char**)`, the link probe also maps `main` to `_Z4mainiPPc` for this
bridge.

The link frontier has moved past the entry-object proof, archive substitution
mechanics, the first libc++ archive slice, and most of the easy C/POSIX/Linux
compatibility aliases exposed by host-built objects. srvros libc now carries
the Node-probe-facing pieces for `*64` file aliases, C23/fortified glibc
aliases, scheduler and pthread naming/affinity shims, root uid/gid helpers,
service/name lookup, terminal raw-mode helpers, wide-character whitespace and
conversion helpers, extra math functions, mmap/resource aliases, conservative
epoll/eventfd/inotify/fork/ifaddrs stubs, and `dladdr`.

The May 23, 2026 replay now links a static srvros-native Node probe ELF:
`build/node-srvros-link-probe/node-srvros.elf`. The link uses 514 srvros object
replacements, including 512 archive-member replacements across libnode, V8
libplatform, V8 API/heap/object/profiler/builtin/provider slices, generated
Torque objects, merve, ADA, V8 compiler/Maglev/cppgc, and Abseil objects, plus
the 38-object libc++ probe archive. The unresolved-symbol frontier is currently
empty: `make node-unresolved-audit` reports 0 host libstdc++, 0 runtime-shim,
0 libc++, 0 V8-provider, and 0 other unresolved symbols. The user linker script
now emits a `PT_TLS` program header with `.tdata`/`.tbss` sections so the ELF
can represent Node/V8 thread-local storage. The kernel loader now consumes that
header, maps a TLS template for the initial thread, gives spawned user threads
their own TLS copies, and preserves `FS.base` across preemptive scheduler
switches. `/tlsprobe` and `/fat/bin/tlsprobe` provide the small local runtime
check for this path.
`tools/node_unresolved_audit.py` now buckets that frontier, ranks referrer
objects, writes priority-preserving object lists for the next compile batch,
and can infer ambiguous V8 source paths and generated providers such as
`flags.cc`, `types.cc`, `json-parser.cc`, and Torque
`objects-printer.o`, and it now treats a successful link with no
`unresolved-symbols.txt` as a zero-unresolved result. After adding the safe
runtime shims for `std::__throw_*`, `std::thread::hardware_concurrency`, and
`std::_Hash_bytes`, enabling libc++ monotonic-clock support on top of srvros
`clock_gettime`, advertising mmap to Abseil through the srvros probe platform
shim, and adding Linux compatibility headers for `dev_t`, `sys/sysmacros.h`,
`MREMAP_*`, `MAP_NORESERVE`, `useconds_t`, `ucontext.h`, and `SA_ONSTACK`, the
remaining work has moved from symbol availability to executable semantics.
The first runtime boundary is now crossed: `make node-runtime-image` strips the
linked ELF into a small exFAT image as `/fat/bin/node`, and
`tools/node_runtime_smoke.py` boots QEMU, runs `node --version`, observes
`v24.16.0`, and verifies that the process exits cleanly. Getting there required
runtime ELF TLS, C++ global constructor/finalizer dispatch from `crt0`,
stdio-compatible `fstat`/`fcntl`, and tolerant default/ignored signal
registration for the signal setup Node performs during startup.
`tools/node_runtime_smoke.py` now also has `--program`, `--eval`,
`--script-text`, `--node-arg`, and `--expect` modes for probing the next
frontier. Script-text probes are injected into a temporary exFAT image before
boot so longer JavaScript tests do not depend on typing large commands through
the monitor. The first `node -e "console.log(1+1)"` run exposed and retired the
initial libuv loop startup blockers by adding a conservative
pseudo-`epoll_create1` surface, pseudo-`eventfd`, and best-effort `pipe2` flag
handling. It then exposed a C++ object-layout mismatch: the bridge still links
upstream Linux-built libuv objects, whose `uv_loop_init()` clears the larger
Linux `uv_loop_t` layout, while `src/tracing/agent.cc` is compiled with the
srvros/freestanding `uv.h` view. A srvros-only padding guard after
`Agent::tracing_loop_` now keeps libuv from zeroing the following C++ fields and
retires the null `TracingController` assertion.

The next runtime pass moved through V8 platform worker startup, cppgc
initialization, and the first segmented-table virtual reservations. That
required making the pseudo `epoll_wait()` compatible with libuv's
`timeout == -1` expectation, treating `abort()` as exit 134, accepting and
stripping advisory `MAP_NORESERVE`, and changing kernel `PROT_NONE` mmap from
eager physical page allocation to virtual reservation with lazy `mprotect`
commit. A follow-up pass fixed the userspace heap alignment contract so normal
`malloc()`/`operator new` payloads are 16-byte aligned, added the libc++
`__libcpp_verbose_abort` hook, and introduced `/fat/bin/cxxstlprobe` to exercise
`std::set`, `std::map`, `std::vector`, and heap alignment under the same libc++
header profile used by the Node bridge. A focused srvros replacement for V8's
`region-allocator.cc` is currently compiled at `-O0` to avoid an aligned SSE
store emitted for a member that V8 places at only 8-byte alignment.

The current runtime milestone is past V8 initialization. `node --version`,
`node -e "console.log(1+1)"`, pure JavaScript array/string work, CommonJS
`require('node:path')`, script files from `/fat/bin`, synchronous `node:fs`
read/write/stat/readdir, `Dirent` file entries, and requiring a user module
written to `/fat` now complete with status 0 in QEMU. The srvros Node bridge
currently bypasses Linux `statx` and uses a srvros-specific synchronous
`readdir` path backed by `srv_list()` while the general libc `DIR`/libuv scandir
surface matures.

The next hard boundary is event-loop fidelity rather than basic execution:
the port still carries pragmatic srvros shims around callback-scope draining,
loop liveness, and process teardown. The smoke harness now searches expected
markers only after `run: entering`, so queued-work probes cannot pass by
matching text echoed while the monitor typed the command. Regenerating Node's
builtin JavaScript after the srvros startup hooks moved top-level
`process.nextTick()`, Promise microtasks, and `queueMicrotask()` to passing
strict QEMU smoke tests. The reproducible path for that generated source is:

```powershell
ports\srvros\node\regenerate-node-builtins.ps1
```

Timers now use the real Node/libuv timer path by default. The earlier srvros
JavaScript fallback is still present for diagnostics, but it is opt-in through
`SRVROS_NODE_TIMER_FALLBACK=1` so long delays no longer collapse into
`process.nextTick()`. The durable fix was to let the srvros checkpoint call
Node's stored timer callback directly after a libuv timer marks itself due, and
to enter that callback under `AllowJavascriptExecutionScope`, matching the V8
guard already needed by TCP accept/connect callbacks. Clean headless QEMU
smokes now pass for `process.nextTick()`, Promise microtasks,
`queueMicrotask()`, `setTimeout()`, `setInterval()`/`clearInterval()`, and
`setImmediate()`.

The Node runtime smoke harness can now opt into the same explicit QEMU e1000
device used by the networking smokes with `--net` and `--hostfwd`. Without
that flag QEMU exposes an unsupported default NIC, so `net.createServer()` sees
the srvros stack as idle and `listen()` reports a misleading `EADDRINUSE` from
the current libc fallback. With `--net`, `require('net')` loads, TCP
`server.listen()` reaches its JavaScript callback, referenced TCP handles now
keep the srvros Node embed loop alive instead of falling through to process
exit, and host-forwarded TCP connects reach JavaScript `connection` handlers.
The smoke harness can actively probe the forwarded host port and verify bytes
returned by the Node process; the current minimal server test accepts a client
and replies with `node-ok`. This required a real poll-backed epoll shim for
libuv readiness and an srvros `AllowJavascriptExecutionScope` around the later
TCP accept callback path so V8 actually enters JavaScript during libuv phases.
The harness also has a one-shot host TCP server mode for outbound-client
testing. That probe now keeps the Node process alive while a connect request is
pending, and a numeric IPv4 outbound client now reaches the JavaScript
`connect` callback against `172.66.147.243:80`. DNS-backed hostnames now cross
the first Node boundary too: `dns.lookup('example.com')` returns an IPv4
address in JavaScript, and `net.createConnection({ host: 'example.com',
port: 80 })` reaches the JavaScript `connect` callback. Stream callbacks now
enter JavaScript with the same srvros V8 execution guard used by timers and TCP
connect/accept, so an explicit `socket.write()` HTTP request receives response
data from `example.com`, and the host-forwarded `net.createServer()` smoke can
reply with `socket.end('node-ok')`. The srvros bridge currently runs
`uv_getaddrinfo()` synchronously and allows immediate libuv request callbacks by
counting the request before dispatch; `uv_getnameinfo()` now has the same
srvros direct-completion bridge, which lets `dns.lookupService('127.0.0.1',
80)` return through JavaScript. A first-class async threadpool/libuv backend
remains the durability follow-up. A probe that performed DNS work synchronously
but queued completion through libuv's `wq_async` work-done path linked cleanly
but never delivered the JavaScript callback under Node, so the next resolver
hardening step is making async/eventfd work-done dispatch observable before
moving DNS off the direct completion path.
Node's built-in `http` module now reaches the first hosted-site milestone.
`/fat/bin/node-http-demo.js` is packaged into the generated exFAT image and
serves the existing static `/fat/www` tree with `http.createServer()`,
`fs.readFileSync()`, status codes, `Content-Type`, and `Content-Length`.
The host-forwarded smoke now keeps one QEMU boot and one Node server process
alive while it repeats `/`, `/hello.html`, and `/status.txt`; a five-round run
verified 15 responses with no retries when using the default 15-second
per-request response window.
Getting `http.ServerResponse` through response assembly exposed a V8 bring-up
edge where `NewStringFromUtf8()` could receive a null byte pointer; the srvros
V8 profile now guards null/low pointers and suspiciously large external UTF-8
vectors, treating them as empty strings instead of faulting while the producer
side is still under investigation. The demo smoke launches Node with
`--jitless` by default so the hosted-site milestone does not depend on V8
compiler tiers that are not yet part of the srvros runtime contract.
The repeatable route smoke is:

```powershell
python tools\node_http_demo_smoke.py --skip-build
```

The next Node application smoke target lives at
`ports/node/express-jwt-sqlite-demo`. It installs real `express` and
`jsonwebtoken` dependencies on the host side, bundles a srvros-friendly runtime
server into `/fat/bin/express-demo.js`, and exercises an async API with:
`GET /health`, `POST /token`, `POST /users`, `GET /users`, and `GET /secure`
with a bearer token. This app now runs through Node's real `http.createServer()`
and repeated JSON `http.ServerResponse` writes after the srvros V8 UTF-8 safety
guard was fixed to inspect `Vector::size()` instead of asserting through
`Vector::length()` while handling a suspicious vector. The runtime bundle still
uses a small dependency-light router instead of Express proper. It now bundles
and exercises `jsonwebtoken` with HS256 through the srvros `crypto` shim, while
full OpenSSL, npm/native-addon loading, and `node:sqlite` remain future work.
The database adapter is Promise-based and persists JSON rows to
`/fat/express-demo.sqlite`; it is shaped so the storage layer can switch to
`node:sqlite` once that builtin is enabled.
`require('crypto')` now loads a deliberately narrow srvros provider when Node is
built without OpenSSL. The provider covers SHA-256 hashing, HS256 HMAC,
`randomBytes`, `randomFill`, `timingSafeEqual`, and a minimal symmetric
`KeyObject`/`createSecretKey` shape. This is enough for bundled
`jsonwebtoken` HS256 issue/verify paths. Unsupported asymmetric crypto,
ciphers, TLS, and WebCrypto APIs still throw explicit shim errors until the
full OpenSSL-backed provider is brought over.
The repeatable app smoke is:

```powershell
npm --prefix ports\node\express-jwt-sqlite-demo run build
python tools\node_express_demo_smoke.py --skip-build --skip-app-build
```

The first public `node:sqlite` path is now usable on srvros through a
transitional JavaScript shim. The stable runtime still keeps `HAVE_SQLITE=0`,
but srvros allows `node:sqlite` at pre-execution time and `lib/sqlite.js` routes
to `internal/srvros_sqlite` instead of `internalBinding('sqlite')`. The shim
implements the narrow synchronous `DatabaseSync`/`StatementSync` surface needed
by the demo: create table, delete, insert, update, select, persistence, and
close. The shim now also covers simple `WHERE column = ?` or named-parameter
filters, `ORDER BY`, `LIMIT`, `COUNT(*) AS alias`, positional and named
bindings, filtered deletes, and `lastInsertRowid`.
`tools/node_sqlite_shim_smoke.py` boots one exFAT image, runs a writer Node
process, then runs a second reader process against the same disk to verify
persistence across process restart. `tools/node_app_suite_smoke.py` is the
broader application smoke: it runs one script across stable core modules
(`fs` synchronous file I/O, timers, `path`, `url`, `querystring`, `events`, and
the srvros `crypto` HMAC shim), one script across the srvros `fs/promises`
shim, one script across file streams and directory iteration, one script across
polling-backed watch APIs, one bundled package-compatibility script, and a
second script across SQLite `UPDATE`/`LIMIT`/named and positional binding
behavior.
The `fs/promises` path is transitional but useful: on srvros,
`lib/fs/promises.js` routes to a synchronous-`fs`-backed Promise shim covering
basic path operations, read/write, mkdir/readdir/stat, rm/rmdir, rename/unlink,
and a small `FileHandle` for common package I/O shapes. `fs.createReadStream()`,
`fs.createWriteStream()`, and `FileHandle` read/write streams also route
through a srvros file-stream shim layered under Node's generic stream classes.
The app suite now verifies file stream reads, writes, `Readable.from()`, and
`pipeline()` file copy behavior without entering the native async FS request
path. `fs.opendir()`, `fs.opendirSync()`, `fs.promises.opendir()`, and
`require('fs/promises').opendir()` route through a stat-backed srvros directory
shim with callback reads, sync reads, async iteration, and `Dirent` file/type
checks. The same shim also fills `readdirSync({ withFileTypes: true })` when the
native srvros binding returns plain names. Recursive `mkdir()` and `mkdirSync()`
now use a srvros JS parent-creation path when the native binding cannot create
multiple missing levels. `fs.watchFile()`, `fs.unwatchFile()`, `fs.watch()`, and
`fs.promises.watch()` route through `internal/srvros_fs_watch`, a polling bridge
that gives packages EventEmitter-style and async-iterator watch behavior without
entering libuv's native FS watcher path. The package smoke bundles real
`accepts`, `cookie`, `mime-types`, and `qs` modules with esbuild and verifies
them on srvros.

Current intentional boundaries are documented by the smoke suite. General
`SELECT column AS alias` projection is rejected by the SQLite shim for now; the
count-specific `COUNT(*) AS alias` form remains supported. The native
FSReqPromise/libuv request path remains under investigation; srvros uses the JS
filesystem shims above for package-facing coverage in the meantime.
The srvros compile probe can also resolve and build Node's native
`src/node_sqlite.cc`, `src/node_webstorage.cc`, and bundled
`deps/sqlite/sqlite3.c` with `HAVE_SQLITE=1`, and the full static link can
succeed when those objects are included. Native runtime enablement remains
blocked: rebuilding Node's builtin/metadata/option dispatch objects with
`HAVE_SQLITE=1` causes an early V8 page fault while defining the sqlite module
object (`v8::Object::DefineOwnProperty` through `MemoryChunk::Metadata`).

## Historical runtime support summary

| Area | Status | Notes |
| --- | --- | --- |
| Process startup | Supported | `/fat/bin/node --version`, `-e`, and script-file execution pass hidden-QEMU smokes. |
| Event loop | Supported with bring-up shims | `nextTick`, Promises, `queueMicrotask`, timers, intervals, immediates, TCP callbacks, and server request dispatch pass smokes. |
| HTTP servers | Supported for demos | Static `http.createServer()` and the Express/JWT/SQLite demo run under `--jitless`; final sweep covered 4 static route rounds and 4 Express API rounds. |
| Networking | Supported for current Node server/client paths | Host-forwarded inbound TCP, outbound numeric TCP, `dns.lookup()`, and hostname-backed `net.createConnection()` have smoke coverage. |
| Synchronous `fs` | Supported for common package I/O | Read/write/stat/readdir/Dirent/module-loading paths pass runtime and app-suite coverage. |
| `fs/promises` | Shimmed | `internal/srvros_fs_promises` wraps synchronous `fs` operations in Promise-shaped APIs to avoid native FSReqPromise faults. |
| File streams | Shimmed | `internal/srvros_fs_streams` backs `createReadStream`, `createWriteStream`, `pipeline`, and FileHandle streams with synchronous fd operations. |
| Directory handles | Shimmed | `internal/srvros_fs_dir` backs `opendir`, `opendirSync`, promise opendir, async iteration, and `withFileTypes` Dirents. |
| File watchers | Shimmed | `internal/srvros_fs_watch` provides polling `watchFile`, `unwatchFile`, `watch`, and `fs.promises.watch`; this is compatibility, not a native event backend. |
| SQLite | Shimmed | Public `node:sqlite` routes to `internal/srvros_sqlite`; persistence, named/positional bindings, `UPDATE`, `LIMIT`, counts, and filtered deletes are covered. |
| Pure JS packages | Supported when bundled | App-suite smoke bundles and verifies `accepts`, `cookie`, `mime-types`, and `qs`; Express and `jsonwebtoken` are covered through the server demo. |
| JIT/compiler tiers | Known boundary | Server demos use `--jitless` while V8 compiler-tier support matures. |
| Native async FS/libuv FS requests | Known boundary | Package-facing JS shims are the supported path for now. |
| Native sqlite binding | Known boundary | The native objects compile/link, but enabling native dispatch still faults during early V8 module-object setup. |
| SQLite general projected aliases | Known boundary | `COUNT(*) AS alias` is supported; arbitrary projected aliases remain intentionally limited in the JS shim. |

`/fat/bin/tcpprobe` is now the native companion for that boundary. It exercises
nonblocking `connect()`, `poll(POLLOUT)`, `SO_ERROR`, send, and receive while
printing srvros TCP state. The probe confirms that outbound TCP to
`example.com:80` can reach `ESTABLISHED` and receive an HTTP response, so the
remaining Node outbound work is hardening shutdown/end ordering and async
resolver durability rather than the kernel TCP state machine. The kernel `poll`
syscall now wakes internally in short chunks for infinite waits so network
progress is still driven without returning spurious timeouts to epoll/libuv
callers.
The libc compatibility layer also has runtime diagnostics for this boundary:
`SRVROS_EPOLL_TRACE=1`, `SRVROS_POLL_TRACE=1`, and `SRVROS_SOCKET_TRACE=1`
trace epoll watches/results, POSIX-to-kernel fd mapping, and socket
connect/SO_ERROR state without rebuilding the Node image.

The timer bridge is still diagnosable without rebuilding Node:
`process.env.SRVROS_NODE_TIMER_TRACE = '1'` traces JS timer queue insertion,
and `SRVROS_NODE_TIMER_FALLBACK=1` opts into the old next-tick fallback when a
minimal bootstrap comparison is useful. The important lesson from the trace
work was that timer storage was correct; the missing piece was V8 callback
entry from a later libuv turn.

A focused upstream-libuv replacement experiment can now compile the Linux
backend's timer/core/loop objects under the srvros sysroot after adding the
small missing Linux/POSIX header declarations. That experiment is intentionally
opt-in through `probe-srvros-compile.ps1 -LinuxLibuvLayout` and should stay in
separate build directories. Replacing only libuv objects makes libuv's
`uv_loop_t` layout disagree with Node objects that allocate `uv_loop_t`,
causing page faults inside the Linux epoll/io_uring path. Replacing libuv plus
the uv-facing Node wrappers now links and boots after merging those overrides
with the known-good replacement manifest, but the observable runtime boundary
is unchanged: `process.nextTick()` passes, `setTimeout()` exits before firing,
and `setImmediate()` stays alive without dispatching the callback. The next
pass should focus on Node's timer binding state and libuv phase dispatch, or
introduce a first-class srvros libuv backend with a stable public layout.

`/fat/bin/cxxprobe` verifies that srvros user programs run global constructors,
heap `new`, and local RAII-style ownership before the Node-specific libc++
bridge is involved. `/fat/bin/cxxstlprobe` covers the first STL container and
alignment assumptions needed by the V8 startup path.

Early srvros-link runs captured 200 unique unresolved symbols before the
configured linker error limit. That entire unresolved list has been retired by
rebuilding the relevant Node, V8, cppgc, Torque, Abseil, merve, ADA, libc++, and
runtime-support objects under the srvros profile. True platform decisions still
deferred for a real port include executable memory policy for V8, child process
semantics beyond `posix_spawn`, a first-class srvros libuv backend, and dynamic
loading/native addon policy.

srvros now ships the first minimal no-exception C++ runtime/ABI slice in
`libsrvros.a`: malloc-backed `operator new/delete`, aligned and nothrow
overloads, `std::nothrow`, `__cxa_atexit`, `__cxa_thread_atexit`,
`__cxa_guard_*`, pure/deleted virtual traps, `__stack_chk_fail`, `__assert_fail`,
`__cxa_demangle` as an unsupported stub, `__libc_single_threaded`, and unsigned
128-bit division/mod compiler helpers. After that slice, the intended first
runtime bucket is gone from the Node frontier; the remaining list is led by
host-glibc fortified/C23/`*64` aliases, math and wide-character helpers, and
libuv/Linux backend calls.

The sysroot also picked up the first headers and implementations needed by this
compile probe and later libuv/Node passes: minimal `<wchar.h>`, `<pwd.h>`,
`<grp.h>`, `<semaphore.h>`, `<inttypes.h>`, `<strings.h>`, IPv6 socket structs,
`sockaddr_storage`, `pthread_rwlock_*`, root passwd/group lookup, C-locale
handles, ASCII wide-char conversion helpers, simple unnamed semaphore
operations, locale-aware numeric conversion wrappers, `is*_*_l` wrappers,
`asprintf`/`vasprintf`, `isblank`, `strcasecmp`/`strncasecmp`, BSD string
aliases, integer conversion helpers, and a small `strftime` fallback.
`/fat/bin/libcprobe` and `tools/libc_smoke.py` now keep the fast C/POSIX
readiness loop separate from the larger ports smoke by covering the newly added
string helpers, line-oriented and unlocked stdio, formatting/scanning, numeric
conversion, C-locale helpers, temp files, environment variables, time
formatting, and wide-character classification. `make libc-audit` compares
installed libc header declarations against `libsrvros.a` exports before the
Node probes are run. `make node-unresolved-audit` summarizes the latest
srvros Node link replay by bucket so the next work item is visible without
reading the full linker log.

There are now two probe runners:

- `ports/srvros/node/probe.sh`: MSYS-side discovery probe. This verifies the
  patch still reaches V8 compilation, but it is expected to stop at Abseil's
  Cygwin rejection.
- `ports/srvros/node/probe-linux.sh`: Linux/WSL-oriented probe using the same
  reduced Node profile. This is the better path for the next upstream compile
  failure because it avoids MSYS/Cygwin platform distortion. It defaults to
  `NINJA_FLAGS=-j2` so V8 does not overwhelm the host while probing. Override
  `NODE_PROBE_TARGET` to build a smaller target such as `libuv`, `libuv-host`,
  `v8-base`, `mksnapshot`, or `node`.
- `ports/srvros/node/probe-libuv-linux.sh`: focused Linux/WSL probe for the
  target-side upstream libuv archive.
- `ports/srvros/node/probe-mksnapshot-linux.sh`: focused Linux/WSL probe for
  V8's host `mksnapshot` executable, the first major V8 runtime generator.
- `ports/srvros/node/probe-wsl.ps1`: Windows helper that downloads a pinned
  local Linux Ninja into `build/wsl-tools` if needed, then launches the Linux
  probe inside WSL. Pass `-ProbeTarget libuv`, `-ProbeTarget mksnapshot`, or
  another `NODE_PROBE_TARGET` value for focused runs.
- `ports/srvros/node/probe-wsl-native.ps1`: Windows helper that mirrors the
  workspace into `~/srvros-node-probe` and runs the Linux probe from WSL's
  native filesystem. Use this for long V8 builds. It supports the same
  `-ProbeTarget` parameter.

## Initial Minimal Profile

The first runnable target should be a small, static CLI Node:

- `--dest-cpu=x64`
- `--dest-os=srvros`
- `--cross-compiling`
- `--fully-static`
- `--without-npm`
- `--without-corepack`
- `--without-ssl`
- `--without-sqlite`
- `--without-inspector`
- `--without-intl`
- `--without-node-snapshot`
- `--without-node-code-cache`
- `--v8-lite-mode`
- `--ninja`

This avoids npm, corepack, inspector, ICU, SQLite, and snapshot generation until
the base executable, event loop, filesystem, console, timers, and TCP path are
stable.

## Early API Surface Node Uses

The upstream tree makes the expected platform demands for a real Node port:

- V8 executable memory: anonymous and file-backed `mmap`, `mprotect`,
  executable mappings, and `MAP_FIXED`-style replacement behavior.
- Threads and TLS: `pthread_create`, joins, mutexes, condition variables, TLS
  keys, stack inspection, and signal masking around runtime threads.
- libuv: fd readiness, timers, async work, child process plumbing, TCP/UDP,
  pipes, TTY, filesystem requests, signals, and platform info.
- Process/runtime: `getpid`, cwd/chdir, environment, argv, exit status,
  signal handling, and spawn/stdio inheritance.
- Filesystem: `stat`, `lstat`, `fstat`, `realpath`, directory scanning,
  `readlink`/symlink behavior eventually, temp files, rename/unlink/rmdir, and
  robust open flags.
- Networking: nonblocking sockets, `getsockname`/`getpeername`, socket
  options, DNS, TCP connect/listen/accept/read/write/close, and UDP send/recv.
- Dynamic loading and diagnostics: `dlopen`/`dlsym` for native addons and
  `execinfo.h`/`backtrace` for debug paths. These can be stubbed or disabled
  for the first static CLI milestone.

srvros now also ships `/fat/bin/nodeprobe`, a small userspace readiness probe
that exercises the local pieces Node is likely to lean on before V8 itself is
portable: `clock_gettime`, `getrandom`, anonymous/file-backed `mmap`,
`mprotect`, `msync`, `mkostemp`, `fcntl(F_DUPFD_CLOEXEC)`, `writev`,
`realpath`, pthread attrs/TLS/once/condition variables, `pthread_getattr_np`,
`sysconf`, `getrlimit`, `getrusage`, `sysinfo`, `getauxval`, CPU affinity
stubs, `madvise`, `prctl`, basic `syscall` dispatch, `socketpair`, numeric
`getaddrinfo`, libuv version linkage, `execinfo` stubs, and static-first
`dlfcn` stubs.

The WSL probe host is available in the current workspace. Ubuntu did not have
`ninja` installed and `sudo` required an interactive password, so the helper
uses a pinned local Ninja instead of modifying the WSL distro:

```powershell
ports\srvros\node\probe-wsl.ps1
```

For long compile passes, prefer:

```powershell
ports\srvros\node\probe-wsl-native.ps1
```

For example, the fastest upstream libuv check is:

```powershell
ports\srvros\node\probe-wsl-native.ps1 -ProbeTarget libuv
```

If Ninja already exists in WSL, the direct path is still:

```sh
ports/srvros/node/apply-patches.sh
ports/srvros/node/probe-linux.sh
```

## Next Porting Steps

1. Compile the next libnode/V8 provider slice with the srvros C++ profile so
   replaced objects and their dependencies agree on libc++ ABI and namespace.
2. Expand `probe-srvros-libcxx.ps1` into a deliberate libc++/libc++abi archive
   plan, starting with locale C wrappers or a reduced no-localization profile.
3. Decide whether to keep pruning iostream/filesystem/regex-heavy diagnostic
   Node code from the first CLI milestone, or to support those libc++ pieces
   early.
4. Keep C/POSIX additions tied to concrete unresolved symbols from the link
   probe rather than growing Linux compatibility blindly.
5. Replace the temporary libuv Linux-like srvros probe mapping with a real
   srvros backend or a narrower compatibility shim.
6. Map the first `srvros` build profile near the POSIX/Linux/OpenHarmony
   branches while auditing every Linux-specific syscall assumption.
7. Decide whether the first milestone links against the existing srvros libuv
   adapter or starts replacing it with an upstream libuv srvros backend.
8. Add a `nodeprobe` build target that compiles only the platform probe layer
   before attempting the full V8 and Node executable.
9. Keep upstream clean: carry srvros-specific patches or generated build glue
   outside `ports/upstream/node` until a patch queue format is chosen.
