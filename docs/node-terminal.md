# Regular files and terminal job control (M62.13)

This extends the [M62.12 audit](node-jobs.md) with
[20 upstream filesystem files](../tools/fixtures/node-audit/files.txt)
from Node.js 24.16.0. The new files run unchanged as UID 1001. They
exercise numeric open flags, promise-based file handles, shared file
descriptors, streams, vectored I/O, truncation and unlink.

## Verification

All 220 upstream files passed in one Q35 KVM guest with a single
vCPU and 1024 MiB of RAM. The sample includes all 200 previous files
and 117 non-root runs. No file skipped or timed out. All six probes,
five benchmark runs, nine separate networking scenarios, 40 host
targets and ten Python tests passed. The unmounted ext2 workspace
passed a read-only filesystem check.

The [Node benchmark](../tools/fixtures/node-audit/bench.cjs) opened
238 additional copies of its source in each of five runs. All five
hit the per-process descriptor limit (`EMFILE`). In [M62.12](assets/evidence/node-m6212/all.json)
the system-wide read pool ran out first at 126–127 opens (`ENFILE`).

## Allocation

The [kernel](../kernel/src/process.c) keeps separate pools of 512
read descriptions and 512 write descriptions, up from 128 and 64.
Up to 1024 live content objects store file data and backing state.
Each pool reserves 16 entries at boot and allocates further objects
on the kernel heap. A pointer index keeps handles and mapping window
IDs stable. The search starts at the lowest candidate slot. Final
close and failed opens release overflow storage and make the slot
available again. Duplicate and inherited descriptors still share an
open description and offset.

The native descriptor limit remains 256 per process. Running out of
process descriptors returns `EMFILE`. Exhausting the system description
pool returns `ENFILE`. A heap allocation can fail sooner under memory
pressure. The [host tests](../tools/test_process_output.c) exercise
both pool limits, allocation failure and reuse.

In the [non-root workload](assets/evidence/node-m6213/jobs.txt),
[Node](../tools/fixtures/node-audit/jobs.cjs) holds 80 read and 80
read/write opens. A [child](../tools/fixtures/node-audit/job-probe.c)
opens the same file repeatedly until `EMFILE`, separately for read and
read/write access. It verifies over 220 opens in each round, independent
offsets and reuse of a hole. The child then runs the pipe reuse and
process group tests from M62.12.

## Job control

Use `waitpid(pid, &status, WUNTRACED | WCONTINUED)` and distinguish
`WIFSTOPPED`, `WIFCONTINUED`, `WIFEXITED` and `WIFSIGNALED`. A continue
report uses status `0xffff`. It is consumed once, after successful
copyout. Sending SIGCONT to an already running child does not generate
another report. The shell keeps waiting through continue reports.
A newer stop or continue supersedes the previous transition.

SIGCONT resumes a stopped group member even when blocked or ignored.
Stop and continue signals discard opposite pending signals. Terminal
stop signals can be caught, masked or ignored. SIGSTOP remains
unconditional. The kernel notifies the parent with SIGCHLD on state
changes. A stopped group orphaned by an exiting parent or a parent
starting a new session receives SIGHUP followed by SIGCONT.

The [PTY transcript](assets/evidence/node-m6213/terminal.txt) shows
Ctrl-Z, foreground resume, Ctrl-C and Ctrl-\\. The last two terminate
workers with shell statuses 130 and 131. The harness also checks
background terminal access.

- A background read generates SIGTTIN. Ignoring or blocking it makes
  the read fail with `EIO`.
- With `TOSTOP`, a background write generates SIGTTOU. Blocking or
  ignoring SIGTTOU permits the write. A stopped writer receives the
  foreground via `tcsetpgrp`, resumes and completes the write.
- Changing terminal attributes or foreground group uses the SIGTTOU
  rule independently of `TOSTOP`. Orphaned groups that would otherwise
  stop get `EIO`.

The [PTY model](../kernel/src/pty_model.c) uses `ISIG`, configurable
`VINTR`, `VQUIT` and `VSUSP` characters, and `NOFLSH` to preserve
queued data. Console keyboard and serial input use the configured
signal characters. The [model tests](../tools/test_pty_model.c)
include remapping and preservation of canonical input.

These checks cover the SrvrOS job control profile. They do not certify
full POSIX conformance. The interactive PTY harness runs as root.
The non-root probe exercises signal dispositions, process groups and
waits from a script. Threads can finish in-flight kernel work before
suspension. The tests do not cover all concurrent group changes,
physical serial hardware, core dumps or optional signal action flags
such as `SA_NOCLDSTOP`.

## Reproduction

Follow the [Linux build guide](node-port.md#linux-cli-bootstrap).
The run uses local M62.13 changes on SrvrOS `8cb343a38`, SrvrPorts
`97bf605`, SrvrApps `6815962`, SrvrUI `2900146`, Node `c7d10158`
and the existing initramfs. With matching configured Node outputs,
rebuild the SDK, relink Node and run the harnesses serially.

```sh
make -j2 build/kernel/srvros.elf build/sysroot/srvros/cxx-link.rsp build/userspace/{sh,ls,echo,cat,pwd,route}.elf build/node-linux/{as-user,job-probe}
make -j2 NODE_RUNTIME_RELINK=1 node-linux-image
make -j2 test-process-output test-syscall-io test-pty-model test-pty test-keyboard test-serial test-process-signal-action-defaults test-process-signal-delivery test-process-signal-public test-process-private-lifecycle test-reserved-append
python3 -m unittest discover -s tools -p 'test_node*.py'
make -j1 audit-node NODE_APP_FLAGS="--kvm --suite all --timeout 360 --cat build/userspace/cat.elf --compare docs/assets/evidence/node-m6212/all.json --out build/node-linux/m6213/replay"
```

Use `--suite jobs` or `--suite files` without comparison for a focused
run. The files and full suites use the sparse 3 GiB exFAT image profile.
The smaller disk triggered an upstream space skip. With sufficient
space, [FileHandle.readFile](assets/evidence/node-m6213/test-fs-promises-file-handle-readFile.js.txt)
truncates a file to 2 GiB and expects `ERR_FS_FILE_TOO_LARGE`.
The [descriptor write case](assets/evidence/node-m6213/test-fs-writefile-with-fd.js.txt)
uses the same non-root launcher. See [network replay commands](node-subnets.md#reproduction)
for the other boots.

The [audit report](assets/evidence/node-m6213/all.json) records
checksums for the main ISO, Node, launcher, helpers and fixtures.
The following network boots used the same kernel.

| Evidence | ISO SHA-256 |
| --- | --- |
| [Delegation](assets/evidence/node-m6213/delegate.txt) | `3a69bb6f3ed70f3530f97868401e6c3dd296f338081c53e1c107f47611046252` |
| [Bootstrap](assets/evidence/node-m6213/bootstrap.txt) | `7fe630e3144fa3a111867142f3a980240d9e85245988168bfdd727be1a587790` |
| [Remote RP](assets/evidence/node-m6213/sparse.txt) | `4ec9d6d1f591867dd7ebacf7c6ef39a8f6c7f82794d010dc9558b0e94fd19f46` |
| [Local RP](assets/evidence/node-m6213/rp.txt) | `13a4984953a7450aeaf388d22a72ec113b25ba9a2765b09e0b025483eb7e22eb` |
| [Routing](assets/evidence/node-m6213/routing.txt) | `0c0674e7e46b841c7c0aa51ab3b52be11cb294b24426068f39a48ad9db9d023b` |
| [Dynamic multicast](assets/evidence/node-m6213/dynamic.txt) | `394263432eca6093e428e5e6dbd7311b2546c402bc2203597f8d24cba5fcfaf4` |
| [Static multicast](assets/evidence/node-m6213/router.txt) | `808457281b7b0ba539edc5456715db849ed26c074bbd19dab7b5b6d7c5391ed7` |

The [dual-link](assets/evidence/node-m6213/current.txt) and
[wire](assets/evidence/node-m6213/wire.txt) tests use the main ISO.
The route utility SHA-256 is
`52114111881602bef107883dc12c133ec9d9fe9aeafa85c767329fd9285377df`.
