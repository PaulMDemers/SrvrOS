# Pipes, detached sessions and shell jobs (M62.12)

The [M62.11 audit](node-subnets.md) exposed two failures in Node
24.16.0. Both tests run unchanged as UID 1001.

- [spawn-typeerror](assets/evidence/node-m6212/test-child-process-spawn-typeerror.js.txt)
  keeps many children's streams open at once. The old guest reported
  `ENFILE` during that burst. This run exercises both the larger
  descriptor table and the new pipe allocator.
- [spawnsync-validation-errors](assets/evidence/node-m6212/test-child-process-spawnsync-validation-errors.js.txt)
  checks that a missing detached command reports `ENOENT`. The
  [libuv adapter](../ports/srvros/node/linux/runtime/spawn.c) now
  requests a new session and lets the executable lookup run.

## Verification

All 200 upstream files passed in a single Q35 KVM guest with one
vCPU and 1024 MiB of memory. This includes all 97 files launched as
UID 1001. No tests skipped or timed out. All six probes and five
benchmark runs passed. The guest unmounted the ext2 workspace and
the host read-only filesystem check passed. Nine separate network
scenarios, 29 host targets and ten Python tests passed as well.

[M62.13](node-terminal.md) expands regular-file capacity, continued waits
and terminal signal handling.

## Resource use

The [kernel](../kernel/src/process.c) supports 256 native descriptors
per process and 512 system-wide pipe rings, up from 128 and 64.
Socket slots and TCP listeners retain their own limits. Descriptors
share path storage through open file descriptions. Allocation tracks
the lowest candidate in each table and moves it back on close. This
preserves lowest-free descriptor selection, including a caller's
minimum for duplication.

Descriptor slots and backing resources have separate limits. The
[regular-file probe](../tools/fixtures/node-audit/bench.cjs) opened
126–127 additional copies of its source before `ENFILE` in these five
runs. M62.11 stopped at 110 with `EMFILE`. The pipe probe occupied
220 descriptors simultaneously. Applications cannot assume that
256 distinct regular files will fit.

Each live ring uses 64 KiB of contiguous physical memory. A duplex
pair needs two rings. Ring pages return to the allocator on retirement,
including failed pair creation and collection of descriptor cycles.
Metadata has fixed bounds. Fragmentation or memory pressure can
still exhaust the allocator before those bounds are reached.
The [host test](../tools/test_process_output.c) covers allocation
failure, rollback, high descriptor numbers and reuse.

## Sessions and jobs

`POSIX_SPAWN_SETSID` creates a session and process group led by the
child and clears its controlling terminal. Standard streams still
follow the caller's file actions. Combining this flag with
`POSIX_SPAWN_SETPGROUP` returns `EINVAL`. Node accepts matching user
and group IDs and refuses credential changes with `EPERM`.

The [Node probe](../tools/fixtures/node-audit/jobs.cjs) and its
[native helper](../tools/fixtures/node-audit/job-probe.c) compare
detached and ordinary children. The [non-root run](assets/evidence/node-m6212/jobs.txt)
opens, transfers data through and closes 110 pipes three times. It
checks group stop and resume, a single stop report from `waitpid`
with `WUNTRACED`, exit status after resume, a background pipeline
and job termination. A non-root script can group its own children.
Group signals are restricted to eligible targets.

In the [PTY transcript](assets/evidence/node-m6212/terminal.txt),
Ctrl-Z stops a foreground worker. The shell takes the terminal back,
lists the stopped group with `jobs -l`, then returns the terminal to
the job with `fg %1`. Ctrl-C ends the worker with status 130. Use
`bg %1` to resume in the background and `wait %1` to collect a job.

This is a bounded job control implementation. Threads pause at the
return to user mode, so an in-flight kernel operation may finish.
Stop and continue use process-wide state. Catching or masking
SIGTSTP and SIGCONT, continued wait reports and full POSIX terminal
access rules remain outside the tested profile. The interactive
transcript uses the privileged PTY harness. UID 1001 runs the
non-interactive shell tests.

## Reproduction

Start with the [Linux build guide](node-port.md#linux-cli-bootstrap).
This run used local M62.12 changes on SrvrOS `2f0107cdf`, SrvrPorts
`97bf605`, SrvrApps `6815962`, SrvrUI `2900146`, Node `c7d10158`
and the existing initramfs. For matching configured Node outputs,
rebuild the SDK, guest helpers and libuv, then relink Node.

```sh
make -j2 build/kernel/srvros.elf build/sysroot/srvros/cxx-link.rsp build/userspace/{sh,ls,echo,cat,pwd,route}.elf build/node-linux/{as-user,job-probe}
(export PATH="$PWD/build/v8/host/usr/bin:$PATH"; ninja -C build/v8/src/out/out/Release -f runtime.ninja -j2 obj/deps/uv/libuv.a)
make -j2 NODE_RUNTIME_RELINK=1 node-linux-image
make -j2 test-process-output test-syscall-io test-syscall-cancel test-pty-model test-pty test-shell-quoting test-sh-arithmetic test-sh-path
python3 -m unittest discover -s tools -p 'test_node*.py'
make -j1 audit-node NODE_APP_FLAGS="--kvm --suite all --timeout 240 --cat build/userspace/cat.elf --compare docs/assets/evidence/node-m6211/all.json --out build/node-linux/m6212/replay"
```

Run the [network replays](node-subnets.md#reproduction) separately.
For a shorter audit omit `--compare` and choose `--suite jobs` for
the two probes or `--suite process` for the probes and 20 upstream
files. The full comparison checks for lost passes. Check the two
previous failures separately in the results.

The [audit report](assets/evidence/node-m6212/all.json) records
checksums for the main ISO, Node, launcher, helpers and fixtures.
The following network boots used the same kernel.

| Evidence | ISO SHA-256 |
| --- | --- |
| [Delegation](assets/evidence/node-m6212/delegate.txt) | `1bd136941d96e559fb6004785d4b7fd6f23cf930fb4040952bcca22af3b656f7` |
| [Bootstrap](assets/evidence/node-m6212/bootstrap.txt) | `663cef12ef3fb27deff643e37ee02cd49350da902814246d05a30d9af7e1dc37` |
| [Remote RP](assets/evidence/node-m6212/sparse.txt) | `e420f4387c9d2797a3b66b5daa005ff6b5d032a3c5b6d5c22270df9b1d1ba5dd` |
| [Local RP](assets/evidence/node-m6212/rp.txt) | `94db01ec1221a66be5bc9d011f9135318b42bb647eee64fda877acbab0074ee8` |
| [Routing](assets/evidence/node-m6212/routing.txt) | `e694325542e8c8b0c1e90a6be78978c2c558988af8e8003b4505cac91dcf2d3e` |
| [Dynamic multicast](assets/evidence/node-m6212/dynamic.txt) | `95923ce2916cd68495b56aab08a76bb602549ecb2a48f448537a0c000acdd0f3` |
| [Static multicast](assets/evidence/node-m6212/router.txt) | `60a0284c3d50c8ac2af0b434bd8dfa4e19453ae2f303d524413f7f392018e1f0` |

The [dual-link](assets/evidence/node-m6212/current.txt) and
[wire](assets/evidence/node-m6212/wire.txt) tests use the main ISO.
The route utility SHA-256 is
`b47595d960f423f89c4fb65c62f93ee83ea7b29849827a4b863d7aa52b313ec5`.
