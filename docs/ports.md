# Porting Plan

srvros is moving toward a POSIX-shaped userspace compatibility layer. The goal is
not to clone Unix in the kernel; the goal is to make portable C libraries see a
familiar API while the kernel keeps a compact srvros syscall ABI.

For current semantic support and known gaps, read the
[portable application profile](posix-supported-profile.md) and the
[October 24 POSIX audit](posix-compatibility.md). The inventories below describe
available interfaces and porting history, not a conformance claim. Several
exported functions are restricted, explicit ENOSYS stubs or successful
placeholders; larger ports must check behavior as well as compilation.

`make srvros-sysroot` exports the current userspace porting surface to
`build/sysroot/srvros`. The sysroot contains shared and userspace headers,
`crt0.o`, `app.ld`, and `libsrvros.a`, giving larger ports a stable package to
compile and link against without scraping the main application Makefile.

The userspace library also includes a small no-exception C++ ABI/runtime slice
for C++ ports: allocation/deallocation operators, aligned and nothrow variants,
static destructor registration stubs, guard variables for function-local
statics, stack-check failure handling, and a few compiler helper symbols used by
large C++ runtimes such as V8.

## One True Awk

The pinned upstream interpreter is installed as `/fat/bin/awk` (also `/awk` in
initramfs). Run it from Terminal or the shell to process text and CSV files:

```sh
awk --version
awk --csv 'NR>1 {total += $3} END {print total}' /fat/home/input.csv > /fat/home/report.txt
cat /fat/home/report.txt
```

The example assumes a header row and numeric third column. `-f program.awk`,
stdin/pipelines, arrays, regexes, substitution and formatted output are supported
by the selected port profile. Inline programs preserve backslashes inside single
quotes, so `awk 'BEGIN {printf "hello\n"}'` passes the newline escape to awk.
Double quotes preserve ordinary backslashes and allow shell variable expansion;
use single quotes around awk source containing `$` fields. `-f program.awk`
remains useful for longer programs.

The initial contract uses C-locale ASCII case conversion, a deterministic local
random sequence, and no floating-point signal handler. This is not full POSIX or
Unicode locale acceptance. Source preparation, exact pin, adaptations and host
requirements are in [the port contract](../ports/srvros/awk/PORT.md).

Build on Apple Silicon with `sh tools/macos/build.sh -j2 all test-awk-port`.
Host Bison and a native C compiler generate parser tables; target compilation
uses the matched SrvrOS toolchain and libc. All generation stays outside upstream.
The guest gate is `TMPDIR=/tmp python3 tools/awk_smoke.py`; build the host
allocation checker first using the Darwin wrapper in [the macOS guide](macos-development.md).
It exercises a real Terminal CSV report, selected unchanged upstream regressions,
error statuses, pipeline/subprocess behavior, process retirement, exact offline
files and a second boot of the same disposable disk. It preserves evidence under
`build/review/awk/`. Missing external `fsck.exfat` is reported separately from
the mandatory guest and host allocation checks. No native-device acceptance is
implied by these checks.

[Acceptance provenance](assets/screenshots/awk-manifest.json) records the two clean
builds and final Terminal/disk-reopen result on runtime `6d1ae527`. The awk ELF
and generated sources match; complete-image bit reproducibility is not claimed.

![Pinned awk CSV report in Terminal](assets/screenshots/awk-terminal.png)

## GNU sha256sum

`sha256sum` is installed at `/fat/bin/sha256sum` and `/sha256sum` in the
initramfs. Hash regular files or finite standard input. Save and verify a
manifest from Terminal or the shell:

```sh
sha256sum /fat/home/input.bin > /fat/home/SHA256SUMS
sha256sum -c /fat/home/SHA256SUMS
```

The C-locale profile accepts one explicit untagged manifest with up to 256 KiB,
4096 physical records and 1023 decoded bytes per path. Use `-c -` to read the
manifest from stdin. `cksum` and `sum` retain their separate implementations.
[Port contract](../ports/srvros/sha256sum/PORT.md) and
[qualification receipt](assets/evidence/sha256sum/receipt.json).

## Bounded file-magic classification

`file-magic` runs upstream libmagic 5.48 over the first 256 KiB of one regular
file. Use `file-magic FILE` for a description or
`file-magic -b --mime-type FILE` for the MIME type. For example, you can identify
an unfamiliar report or archive before choosing how to open it.

This C-locale profile qualifies ELF headers, PNG, SQLite, ZIP, gzip, xz, tar,
plain text, empty files, and unknown binary data. The command is read-only and
ships a compiled selection of upstream magic rules. It excludes custom rules,
stdin, decompression, special files, and deep ELF and compound-document checks.
See the [port contract](../ports/srvros/file-magic/PORT.md) for the build and
runtime limits and the [qualification receipt](assets/evidence/file-magic/receipt.json)
for the exact build, host comparisons, heap measurements, and Terminal capture.

To repeat the focused guest checks on Apple Silicon:

```sh
sh tools/macos/build.sh -j2 all build/userspace/file-magic-diagnostic.elf \
  build/userspace/test_file_magic_probe.elf build/tests/file-magic-reference
TMPDIR=/private/tmp TZ=UTC python3 tools/file_magic_smoke.py \
  --reference "$PWD/build/tests/file-magic-reference" \
  --database "$PWD/build/ports/file-magic/bounded.magic.mgc"
```

## Bounded GNU sort

Use `gsort` for C-locale bytewise or decimal numeric ordering on one regular
file or finite stdin. The command writes to stdout. For example,
`gsort -t , -k 2,2 -n -s report.txt` orders the second field numerically and
preserves the input order of ties.

The profile accepts at most 256 KiB, 8,192 records, and 64 KiB per record
including the newline. It uses the sequential in-memory engine from GNU
Coreutils 9.12. See the [port contract](../ports/srvros/gnu-sort/PORT.md) for
limits, status codes, and source provenance. The
[qualification receipt](assets/evidence/gnu-sort/receipt.json) records the
native comparisons, memory measurement, and Terminal recovery.

To repeat the focused guest checks on Apple Silicon, build native GNU sort
9.12 from the pinned archive and pass its executable as `--reference`.

```sh
sh tools/macos/build.sh -j2 all build/userspace/gsort-diagnostic.elf \
  build/userspace/test_gsort_probe.elf
TMPDIR=/private/tmp python3 tools/gsort_smoke.py --reference /path/to/native/sort
```

## Bounded GNU sed

`gsed` uses GNU sed 4.10 for C-locale editing of a regular file or finite
stdin. The profile includes addressed print, delete and substitution,
BRE and `-E`, capture replacements, and script files. It keeps the existing
`sed` entry point and sends the transformed bytes to stdout. See the
[port contract](../ports/srvros/sed/PORT.md) for limits and status codes.
The [qualification receipt](assets/evidence/gnu-sed/receipt.json) records
exact build, regression and Terminal results.

Build native GNU sed 4.10 as the independent reference, then run the
matched guest qualification on Apple Silicon.

```sh
sh tools/macos/build.sh -j2 all build/userspace/gsed-diagnostic.elf \
  build/userspace/test_gsed_probe.elf
TMPDIR=/private/tmp python3 tools/gsed_smoke.py --reference /path/to/native/sed
```

## Foundation Added

The first compatibility slice now lives under `userspace/lib/include` and
`userspace/lib/src`:

- `errno`
- `open`, `read`, `write`, `close`, `lseek`; `O_RDWR` works for regular files
  through the writable VFS fd path
- `readv`, `writev`, `preadv`, and `pwritev` over the existing fd API for
  scatter/gather file and pipe-oriented ports.
- `stat`, `lstat`, `fstat`, `mkdir`, `unlink`, `rename`, `rmdir`
- `pipe`; pipes are bounded in-kernel ring buffers with read/write fd endpoints.
  `socketpair(AF_UNIX, SOCK_STREAM)` is backed by the same duplex pipe-pair
  primitive, supports `SOCK_NONBLOCK`/`SOCK_CLOEXEC`, and reports FIFO mode
  through `fstat` so libuv can classify endpoints as pipe handles.
- `dup` and `dup2` for standard streams, pipes, writable regular files, and
  read-only regular files. Regular-file descriptors share open-file-description
  offsets; writable descriptors also share dirty state, ownership, and
  last-close writeback.
- `poll` and `select` for regular files, pipes, TCP listeners/connections, and
  standard streams. Readiness waits now sleep on a shared fd wait queue with
  timer-backed wakeups for finite timeouts.
- `fcntl` with `F_GETFL`/`F_SETFL` and `O_NONBLOCK` for pipes, writable regular
  files, read-only regular files, and TCP listener/connection fds. Empty
  nonblocking pipes and listeners/connections without ready data return
  `EAGAIN`/`EWOULDBLOCK`.
- `fcntl` descriptor flags with `F_GETFD`/`F_SETFD` and `FD_CLOEXEC` for
  regular fds and POSIX socket pseudo-fds. Process replacement closes marked
  descriptors while preserving explicit stdio redirection fds, and
  `open(O_CLOEXEC)` applies the descriptor flag at creation time.
- `fcntl(F_DUPFD)` and `fcntl(F_DUPFD_CLOEXEC)` for allocating duplicate fds at
  or above a requested minimum, including close-on-exec setup for source ports
  that prefer the `fcntl` duplication path.
- `fcntl` advisory byte-range locks with `F_GETLK`, `F_SETLK`, and `F_SETLKW`
  for regular files. Locks are process-owned, conflict by pathname and range,
  and are released when that process closes a descriptor for the same path.
- `access`, `isatty`, `fsync`, `truncate`, `ftruncate`, `chmod`, `fchmod`, and
  `umask`. `stat`/`fstat` now expose VFS-managed inode ids, mode bits,
  uid/gid placeholders, block counts, and tick-derived timestamps. Writable
  exFAT mounts persist that metadata through `/fat/.srvros/meta`.
- Minimal `termios`: `tcgetattr` and `tcsetattr` for console fds, with
  canonical/raw input mode toggles, `ICRNL`, `ECHO`, `VMIN`, `VTIME`, erase,
  kill-line, and EOF control characters. `ioctl(TIOCGWINSZ)` reports the
  current console dimensions and framebuffer pixel size, while
  `ioctl(TIOCSWINSZ)` stores an override for terminal-oriented ports.
  Terminal-generated Ctrl-C is routed to the shell's active foreground process
  group. `getpgrp`, `setpgid`, `getsid`, `setsid`, `tcgetpgrp`, and
  `tcsetpgrp` provide a small process-group/session surface for shells and
  interactive ports. Richer controlling-terminal permission checks and baud
  settings are still future work.
- `pread` and `pwrite` use native positional-I/O syscalls for seekable fds,
  preserving the shared open-file offset. See the validated contracts and
  bounds in the [supported POSIX profile](posix-supported-profile.md).
- `sendmsg` and `recvmsg` for scatter/gather socket I/O, with bounded
  `SCM_RIGHTS` fd passing over local socketpairs, plus pathname `AF_UNIX`
  stream sockets with bind/listen/connect/accept and `unlink` support.
  Libuv can send and accept a pending pipe handle over an IPC pipe with
  `uv_write2`, queue multiple pending handles, and repeat the transfer across
  a spawned-child `UV_CREATE_PIPE` channel. TCP handles now retain socket
  metadata through fd-rights transfer so `uv_pipe_pending_type` can report
  `UV_TCP`, and net handles are refcounted so transferred TCP/UDP descriptors
  are not invalidated by closing another fd for the same kernel handle.
  POSIX pseudo socket wrappers translate `fstat` and `dup` to the underlying
  kernel fd, with `/fat/bin/tcpstress` covering listener and accepted-stream
  close ordering.
  Credentials and broader ancillary control data are intentionally still
  future work.
- `cat`, `grep`, `head`, and `wc` consume stdin for pipeline-friendly text
  processing
- `getcwd`, `chdir`, `realpath`
- `opendir`, `readdir`, `closedir`, `scandir`, and `alphasort`
- `malloc`, `calloc`, `realloc`, `free`, `posix_memalign`, and `aligned_alloc`
  backed by `sbrk`-grown heap chunks. The allocator has a process-local
  futex-backed heap lock so same-address-space pthreads can safely share it.
- `brk`/`sbrk` backed by kernel-mapped per-process heap pages
- `atoi`, `atof`, `atol`, `strtod`, `strtof`, `strtol`, `strtoll`,
  `strtoul`, `strtoull`, `abs`, `labs`, `llabs`, `div`, `ldiv`, `lldiv`,
  `rand`, `srand`, `qsort`, and `bsearch`
- `limits.h` exposes the fixed srvros path/name/open/iovec limits plus common
  integer bounds used by portable C projects.
- process-local `getenv`, `setenv`, `unsetenv`, `putenv`, `clearenv`, and
  `environ`
- `strlen`, `strcmp`, `strncmp`, `strcpy`, `strncpy`, `strchr`, `strrchr`,
  `strpbrk`, `strstr`, `strspn`, `strcspn`, `memchr`, `memcmp`, `strcoll`,
  `strerror`
- `regex.h` with first-pass `regcomp`, `regexec`, `regerror`, and `regfree`
  support for common script-port patterns: `.`, anchors, bracket/range/class
  expressions, alternation, grouped captures, bounded repeats, `*`, ERE `+`/`?`,
  match offsets, `REG_ICASE`, `REG_EXTENDED`, and `REG_NOSUB`.
- `ctype`, C-locale `setlocale`/`localeconv`, first-pass `signal`,
  `sigaction`, `sigprocmask`, `pthread_sigmask`, `sigsuspend`, `sigpending`,
  `sigwait`, `kill`, and `raise` support for `SIGINT`, `SIGQUIT`, `SIGUSR1`,
  `SIGUSR2`, `SIGPIPE`, `SIGALRM`, `SIGTERM`, and `SIGCHLD`, with common signal
  constants present for source probes. Signal masks are kernel-backed for the
  main thread and spawned pthreads, and `posix_spawn` applies stored
  signal-mask/default attributes through the native exec path. Child exit
  queues observable `SIGCHLD` to active parents for blocked/caught wait paths,
  libc dispatches caught pending signals at cooperative interruption points,
  and interrupted `waitpid`, `poll`/`select`, sleep, pipe I/O, tty input,
  Unix-domain accept, TCP/UDP socket waits, and blocking file-lock calls can
  surface `EINTR`. `SA_RESTART` is honored for restartable blocking fd,
  socket, `waitpid`, and file-lock waits; non-restartable calls such as
  `poll`/`select`, `sigsuspend`, and sleeps still report `EINTR`.
  `assert`, `setjmp`/`longjmp`, and integer-safe `math.h` macros are also present.
- `time`, `clock_gettime`, `gettimeofday`, `sleep`, `usleep`,
  `nanosleep`, and relative/absolute `clock_nanosleep`
- `getpagesize`, `sysconf(_SC_PAGESIZE)`, `sysconf(_SC_NPROCESSORS_ONLN)`,
  `sysconf(_SC_CLK_TCK)`, and `sysconf(_SC_OPEN_MAX)`
- First same-address-space pthread surface: `pthread_create`, `pthread_join`,
  `pthread_detach`, `pthread_exit`, self/equality, basic attributes, stack
  attribute helpers, per-thread user stacks, per-thread TLS keys, mutexes,
  mutex attributes including recursive and error-checking modes, condition
  variables, condition attributes, `pthread_once`, and `pthread_kill`. Threads
  share the process address space and fd table; each spawned user thread gets
  its own scheduler kernel trap stack and user FPU state. Detached pthread
  stacks are reclaimed opportunistically by libc when later pthread calls
  observe completion. Mutexes, condition variables, and in-progress
  `pthread_once` waiters now sleep through srvros futex-style wait/wake syscalls
  instead of spinning. The stack/condition attribute symbols do not imply full
  semantic support; see the [synchronization audit](synchronization-audit-2026-10-25.md).
- `getopt`, `uname`, `atexit`, and `system` backed by `sh -c` through
  `posix_spawnp` plus `waitpid`
- `getpid`
- fd helpers: `dup`, `dup2`, `dup3`, `pipe`, and `pipe2`, including `O_CLOEXEC`
  and `O_NONBLOCK` flag setup for the atomic-style wrappers
- temporary-file helpers: `mkstemp` and `mkostemp`, with `O_CLOEXEC`,
  `O_NONBLOCK`, and `O_APPEND` accepted for `mkostemp`
- `waitpid` for srvros background children, plus `posix_spawn`/`posix_spawnp`
  with PATH lookup and standard-fd `posix_spawn_file_actions_adddup2`,
  `posix_spawn_file_actions_addopen`, and `posix_spawn_file_actions_addclose`
  support. Non-stdio spawn file actions are applied as a bounded ordered list
  for `dup2`, `open`, and `close` targets, with a dynamically grown userspace
  action list capped by the native spawn ABI. `posix_spawnattr` supports
  `POSIX_SPAWN_SETPGROUP` through the native process-group field and stores
  reset-id plus signal-mask/default attributes for source compatibility.
- process-replacing `execve` backed by the native argv/envp launch request.
  The new image keeps the same pid and open fd table while replacing the old
  userspace address space, then applies close-on-exec descriptor cleanup.
- Minimal `stdio`: `FILE`, standard streams, `fopen`, `fdopen`, `freopen`,
  `fclose`, `fflush`, `fread`, `fwrite`, `fgets`, `fputs`, `fputc`, `getc`,
  `fgetc`, `ungetc`, `fileno`, `ftell`, `fseek`, `rewind`, `fgetpos`,
  `fsetpos`, `remove`, `perror`, `tmpnam`, `tmpfile`, `setvbuf`, `setbuf`,
  `setlinebuf`, `feof`, `ferror`, `clearerr`, `printf`, `vprintf`,
  `fprintf`, `sprintf`, `snprintf`, `vsnprintf`, `popen`, and `pclose`. It
  now has simple full/line/unbuffered stream buffering, path-backed `fflush`,
  logical positions across read prefetch, common formatted output width,
  precision, padding, sign, alternate-form, length, and `%n` handling, and
  common `scanf`/`sscanf` integer, floating, width, scanset, suppression, `%c`,
  `%n`, and EOF/match-failure return behavior. Streams have recursive futex-backed locks
  exposed through `flockfile`, `ftrylockfile`, and `funlockfile`, so shared
  stdio use from same-address-space pthreads is serialized. `posixdemo` covers
  `w+`, `r+`, and `a+` update streams, including read/write transitions and
  append-after-seek behavior.
- IPv4 helpers: `htons`, `ntohs`, `htonl`, `ntohl`, `inet_pton`, `inet_ntop`
- TCP and local stream socket shims for `socket`, `bind`, `listen`, `accept`, `connect`,
  `send`, `recv`, `shutdown`, `setsockopt`, and `getsockopt`
- `getaddrinfo` backed by a userspace UDP DNS query with srvros DNS fallback
- newlib-style syscall glue symbols such as `_open`, `_read`, `_write`,
  `_lseek`, `_fstat`, `_stat`, `_sbrk`, `_getpid`, `_gettimeofday`,
  `_unlink`, and `_rename`
- Initial `mmap`/`munmap`: process-owned anonymous private mappings plus
  eager file-backed `MAP_PRIVATE` mappings from regular fds, with `PROT_READ`,
  `PROT_WRITE`, optional `PROT_EXEC`, `PROT_NONE`, `MAP_ANONYMOUS`, and a
  conservative `MAP_FIXED` path for free ranges. `mprotect` can change
  protection on existing mmap-owned pages, and `msync` validates private
  mmap-owned ranges as a no-op.

The `posixdemo` userspace app exercises the POSIX slice from inside srvros.
It also spawns `/fat/bin/execdemo`, which immediately `execve`s
`/fat/bin/false`; the parent observes exit status 1 to verify real process
image replacement. The same smoke path uses `/fat/bin/fdprobe` to verify both
inherited descriptors and `FD_CLOEXEC` descriptor cleanup across exec.
The `/fat/bin/threadstress` app focuses on preemptive same-process threading:
explicit yields, mutex/condition/once synchronization, TLS keys, pthread
attributes, timed condition waits, signal wakeups during futex-backed condition
waits, create/join slot reuse, detached reaping, recursive/error-checking
mutexes, shared heap allocation, shared regular-file fd writes, and shared
stdio stream writes.
The `zlibdemo` app links pinned zlib `v1.3.2`, compresses data, writes the
compressed stream to `/fat`, reads it back, and verifies decompression.
The `jsondemo` app links pinned cJSON `v1.7.19`, parses a service description,
creates a JSON document, writes it to `/fat`, reads it back, and verifies a
roundtrip parse. The `inidemo` app links pinned inih `r62`, parses config from
memory and from `/fat/inidemo.ini`, and verifies the resulting service fields.
The shell links a srvros-specific linenoise `2.0` adapter that keeps upstream
clean while mapping the public API onto srvros console reads/writes. It supports
editable lines, cursor movement over serial escape sequences, simple completion
hooks, and file-backed history. `/fat/bin/linedemo` verifies history trimming,
save, and load behavior.
The SQLite `3.53.1` command-line port is installed as `/fat/bin/sqlite3`
(and `/sqlite3` in the initramfs). Its bounded profile targets single-connection,
exclusive-access database work: SQL scripts, CSV import, queries, export, and
closing and reopening files. WAL, concurrent access, shell process commands,
dynamic extensions and readline are outside this profile. See the
[port contract](../ports/srvros/sqlite/README.md) for usage and current evidence.

The `sqlitedemo` app links the SQLite `3.53.1` amalgamation with
`SQLITE_OS_OTHER` and registers a small srvros VFS. It creates
`/fat/sqlitedemo.db`, inserts two page records, closes and reopens the database,
then verifies prepared query results and the on-disk database size. The VFS maps
SQLite shared/reserved/pending/exclusive transitions onto srvros advisory byte
locks.
The `/fat/bin/ttydemo` app verifies the minimal terminal API by switching stdin
to raw mode, restoring the saved settings, reading and setting window size,
checking duplicated stdio tty identity, and checking that non-terminal file
descriptors report `ENOTTY`.
The `/fat/bin/httpget` app verifies outbound TCP by resolving a host with
`getaddrinfo`, connecting to port 80, sending an HTTP/1.0 request, and printing
the response through the normal socket fd path.
The `/fat/bin/udpdns` app verifies userspace UDP sockets by sending a DNS A
query with `sendto`, waiting with `poll`, and receiving the response with
`recvfrom`. It uses DHCP DNS when available, then `/fat/etc/resolv.conf`, then
QEMU fallback DNS unless an explicit server argument is provided. The
`/fat/bin/host` app verifies the kernel DNS resolver path.
The `/fat/bin/udpecho` app verifies bound UDP sockets and local datagram
delivery with a one-shot server/client echo flow.
The `/fat/bin/netstat` app verifies the kernel network enumeration ABI by
listing TCP listeners, active TCP connections, and UDP sockets with endpoints,
PIDs, queue depth, send availability, and compact TCP lifecycle flags.
The `/fat/bin/ifconfig`, `/fat/bin/route`, and `/fat/bin/arp` apps verify the
kernel network status ABI by listing interface MAC/IP, DHCP route/DNS
configuration, protocol counters, worker counters, and the current ARP
cache. The `/fat/bin/ping` app verifies outbound ICMP echo by resolving a
dotted IPv4 address or DNS name and issuing kernel-backed echo requests.
### Lua, Berkeley Yacc and MiniZip

These commands ship in `/fat/bin` and the initramfs. Their source pins are
Lua 5.4.8 (`6e22fedb`), Berkeley Yacc `20260126`, and the MiniZip programs in
zlib 1.3.2 (`da607da7`).

- `lua` accepts `-e`, a script file with arguments, and a complete finite
  script on stdin. Terminal uses the linenoise REPL with history. Lua uses
  double-precision numbers and loads pure Lua modules from `/fat` and
  `/fat/lib/lua/5.4`. The launcher reports script and stream failures on
  stderr. The static profile excludes native C module loading.
- `byacc` generates C parsers and, with `-d`, token headers. The checked
  profile covers regular grammar files and `-` for stdin, `-b` for a prefix,
  `-o` for an explicit C output, and `-l` to suppress line directives. The
  build uses `MAXTABLE=32500` and the vendored parser skeleton. A nonzero
  result means generated files may be incomplete, including when final writes
  fail. The configured build omits backtracking.
- `minizip` creates ordinary stored or deflated ZIP archives. `miniunz -l`
  lists their entries, and `miniunz archive.zip -d directory` extracts to an
  existing directory. The checked interchange profile uses flat member
  names, binary and zero-byte files, and ZIP32. When a timestamp is unavailable,
  `minizip` records the ZIP epoch of January 1, 1980. Check command status before
  using an archive or extracted file after I/O failure.

Build a matched image and the disposable Lua I/O probe on Apple Silicon:

```sh
sh tools/macos/build.sh -j2 all build/userspace/test_earlier_lua_io.elf
```

Build native references from the same pins. Keep the vendored Berkeley Yacc
`yaccpar.c` so generated output uses the same skeleton as the target.

```sh
refs=$(mktemp -d)
cc -O2 -std=c99 -DLUA_USE_POSIX ports/upstream/lua/onelua.c -lm -o "$refs/lua"
cp -R ports/upstream/byacc "$refs/byacc"
(cd "$refs/byacc" && sh ./configure --disable-btyacc --with-max-table-size=32500 && gmake -o yaccpar.c yacc)
TMPDIR=/private/tmp python3 tools/earlier_ports_smoke.py \
  --native-lua "$refs/lua" --native-byacc "$refs/byacc/yacc"
```

The combined check compares Lua output and persisted bytes, compiles and runs
a guest-generated parser after comparing the generated source with the native
reference, and verifies ZIP member bytes, methods, and CRCs in both directions.
The [qualification receipt](assets/evidence/earlier-cli/receipt.json) records
the exact build, error and interoperability cases, and scope.

The text utilities now share the libc regex engine where useful: `grep` uses
`regexec` by default while retaining `-F` fixed-string mode and adding
`-o`/`-l`/`-L`, and `sed` uses regex addresses plus regex substitutions with
`&` and `\1`-style replacement expansion. The
`/fat/bin/ed` app is currently a srvros-local compact line editor used to
cover scriptable edit/write workflows while the libc grows enough for a fuller
upstream POSIX `ed` port. It supports basic numeric range addressing plus
regex addresses, regex substitutions, append/insert/change/delete/print/read/
write/load/quit commands, and the ports smoke test verifies an edit script
against `cmp`.

GNU Grep 3.12 is staged as `/fat/bin/ggrep` in the bounded port candidate.
Use `ggrep [-FGEivnqc] [--] PATTERN [FILE]`. It supports one C locale pattern
of at most 1024 bytes and one existing regular file or finite standard input.
The input limits are 256 KiB, 8192 physical lines and 64 KiB per line, including
the newline. Quiet mode validates the entire input before it reports a match.
Status 0 means a selected line, 1 means no selection, and 2 means trouble.
The production command uses a 16 MiB SDK heap arena ceiling. The
[qualification receipt](assets/evidence/ggrep/receipt.json) records tested
behavior, signal outcomes and evidence limits.

The `/fat/bin/uvdemo` app links the first srvros `uv.h` compatibility shim. The
shim is not upstream libuv yet; it is a deliberately small bridge that gives
ports a libuv-shaped loop, timers, synchronous filesystem requests, TCP/UDP
handle entry points, `uv_poll_t` fd readiness, `uv_async_t` notifications, and
a pthread-backed `uv_queue_work` path. Its demos cover timer, file I/O,
directory create/remove, rename, async/work callbacks, pipe/socketpair-backed polling, UDP
echo, a two-client host-forwarded TCP accept/read/write path, and a
guest-outbound TCP client that connects to a host service, queues a deferred
write, drains `uv_stream_get_write_queue_size`, performs `uv_shutdown`, and
reads the response. It is the staging point for replacing the shim with a
proper libuv backend as the fd readiness, thread-pool, signal, TTY, and socket
surfaces mature.
Upstream libuv is pinned as a submodule at `ports/upstream/libuv` on tag
`v1.52.1` (`1cfa32f`). `/fat/bin/libuvdemo` is the first dedicated staging
program for that port: it links the srvros adapter and exercises the subset we
want to preserve while swapping in upstream internals, namely timers,
filesystem requests, async notifications, queued work, generic fd polling,
`uv_pipe`/`uv_socketpair`, TTY wrappers, and signal-handle lifecycle staging.
The version identity functions are already compiled from upstream
`src/version.c`, giving the adapter a concrete upstream object in the link.
The adapter also exposes libuv-style `UV_E*` errno constants plus
`uv_translate_sys_error`, `uv_err_name`, and reentrant string helpers.
Core loop and object parity covers loop data/close helpers, backend
timeout/fd reporting, handle and request type/name/size/data helpers,
active/closing checks, handle ref/unref state, loop walking, handle fd
extraction, timer due-in reporting, and close-time rejection of loops that
still own unclosed handles.
Thread parity now covers `uv_thread_create`, stack-sized
`uv_thread_create_ex`, `uv_thread_detach`, join/self/equality, mutexes,
recursive mutex initialization, condition variables with relative timed waits,
reader/writer locks, semaphores, barriers, `uv_once`, and TLS keys on top of the
srvros pthread implementation.
The adapter also has a reusable pthread worker pool for `uv_queue_work` and
callback-based filesystem requests, plus per-loop wake pipes so async/work/fs
completions can wake a blocked event loop instead of waiting for unrelated fd
traffic or timer polling. Queued work and async filesystem requests can now be
canceled with `uv_cancel` before a worker starts them.
TCP stream parity now includes writable-readiness connect completion, deferred
write queues with copied buffers, queued-byte reporting, `uv_stream_t` public
signatures for listener/accept/read/write/shutdown operations, queued
write-side shutdown, and close-from-callback guards so accepted streams can be
closed without stale poll-snapshot reads.
Loop parity now includes prepare/check/idle phase handles, poll
disconnect/error mapping with close/restart guards, multi-handle pipe
readiness, richer timer repeat helpers, and queued `uv_getaddrinfo`
completions over the srvros POSIX resolver.
Platform parity now covers cwd/chdir, kernel-reported executable path,
environment helpers including enumeration, pid/ppid from process metadata,
process title, home/tmp paths, single-user passwd/group records, uname, uptime,
load average, resource usage, CPU/interface enumeration, high-resolution time,
memory totals from the kernel meminfo ABI, and sync/queued random fills through
`SYS_RANDOM`/`getrandom`.
`/fat/bin/nodeprobe` concentrates the Node.js-readiness slice into one fast
probe: random/time, mmap/mprotect/msync, temp files, cloexec fd duplication,
scatter/gather writes, realpath, pthread attrs/TLS/once/condition variables,
pthread stack inspection, sysconf resource values, rlimits, rusage, sysinfo,
auxv, affinity stubs, madvise, prctl, basic syscall dispatch, socketpair,
numeric resolver behavior, libuv version linkage, libc helper checks, and
static-first `execinfo`/`dlfcn` stubs. `/fat/bin/libcprobe` is the narrower
libc smoke companion for recently added C/POSIX functions such as `mempcpy`,
`stpncpy`, `strndup`, `strerror_r`, `getline`, `getdelim`, unlocked stdio,
formatted output, scanning, numeric conversion, C-locale helpers, temporary
files, environment variables, time formatting, and wide-character
classification. `make libc-audit` checks that functions declared in the
installed libc headers are exported by `libsrvros.a`.
Filesystem parity now covers stat/lstat/fstat/access/realpath/scandir helpers,
fsync/fdatasync/ftruncate/sendfile/utime/futime requests, `uv_fs_poll`
file-change polling, request getters, cleanup-owned realpath/scandir memory,
VFS-backed timestamp mutation with exFAT sidecar persistence, and queued
callback completion through `uv_run`.
TTY and signal support now covers `uv_guess_handle`, `uv_tty_t` init,
window-size queries, termios-backed mode switching, stream writes, vterm state
probes, and `uv_signal_t` start/stop/one-shot callback delivery for
SIGINT/SIGTERM through `uv_run`.
Process/stdio staging now includes `uv_pipe`, `uv_pipe_t` over srvros pipes,
and a compact `uv_spawn` path over `posix_spawnp`/`waitpid(WNOHANG)`, with
`libuvdemo` verifying direct pipe streams, child stdout/stdin pipe wiring,
cwd-scoped spawn, duplex stdio pipes, inherited-fd stdin, inherited-stream
stdin/stdout/stderr, short process-only exit loops, and validation paths that
fail before registering process handles or opening child stdio resources.
Local socket compatibility now also includes `socketpair` scatter/gather
coverage and bounded `SCM_RIGHTS` fd transfer through POSIX
`sendmsg`/`recvmsg`; pathname sockets and credentials remain future
Unix-domain-socket work.
The intent is to keep `uvdemo` as broad behavioral coverage while
`libuvdemo` tracks the upstream replacement work.

## Current Limits

- Single-thread CLI `fork` is implemented with native descriptor inheritance;
  live-worker and unsupported pseudo-descriptor cases are refused. It does not
  establish general multithreaded fork support. Pthreads share process resources;
  detached stack cleanup is opportunistic and pthread cancellation is absent.
  PR175 corrects supplied-stack bounds, selected condition clocks and semaphore
  count overflow; the [synchronization audit](synchronization-audit-2026-10-25.md)
  records regressions, the required matched rebuild and remaining gaps.
- The first `regex.h` implementation is intentionally compact. It covers the
  common literals, wildcard, anchors, bracket classes, ranges, captures,
  alternation, bounded repeats, `*`, ERE `+` and `?`, and match offsets needed
  by current text tools, but not full POSIX locale collation, pattern
  backreferences, or every corner of nested subexpression behavior yet.
- `posix_spawn` inherits the native descriptor table and applies open/close/dup
  actions in recorded order, including standard descriptors; it does not collapse
  them to a final stdio map. The native spawn ABI is capped at 32 actions per
  spawn. Reset-id and signal-mask/default spawn attributes are accepted and
  applied through the native exec request. Reset-id has no visible effect until
  srvros grows a uid/gid model.
- VFS metadata on writable exFAT mounts is persisted through the srvros sidecar
  file `/fat/.srvros/meta`. The metadata is intentionally srvros-specific and
  is not encoded into native exFAT directory entries. Sidecar updates stage
  through `/fat/.srvros/meta.tmp`; mount recovery promotes complete temp files
  and removes malformed temp files before applying metadata.
- `poll`/`select` cover the current fd types and sleep on a shared fd readiness
  wait queue. The POSIX wrapper and syscall accept up to 64 poll entries, and
  `select` can address the current high fd range through `FD_SETSIZE=1024`.
  Timer deadlines wake finite timeouts; broader fd-specific wait queues are
  still future work as the descriptor model grows. Caught signals now wake the
  major blocking fd wait paths so libc can map them to `EINTR`.
- Socket wrappers cover TCP server flow over `net_listen`/`net_accept`,
  client-side `connect` over `net_connect`, and IPv4 UDP datagrams through
  `sendto`/`recvfrom`. They also expose `getsockname`, `getpeername`,
  `accept4`, kernel-backed TCP `shutdown`, connected UDP shutdown state,
  `setsockopt(SO_REUSEADDR/SO_KEEPALIVE/SO_LINGER/SO_RCVBUF/SO_SNDBUF)`,
  `setsockopt(IPPROTO_TCP/TCP_NODELAY)`,
  and
  `getsockopt(SO_ERROR/SO_TYPE/SO_ACCEPTCONN/SO_REUSEADDR/SO_KEEPALIVE/SO_LINGER/SO_RCVBUF/SO_SNDBUF)`
  plus `getsockopt(IPPROTO_TCP/TCP_NODELAY)`. Accepted TCP fds keep their
  socket-option state across `setsockopt`, `getsockopt`, `dup`, and `dup2`.
  Nonblocking mode is preserved when it is set on a socket before `listen()` or
  `connect()`, `MSG_DONTWAIT` is accepted on the common send/receive paths,
  TCP `MSG_PEEK` can inspect queued stream bytes without consuming them, and UDP
  sockets report poll readiness. TCP writes can span multiple payload-sized
  segments from one userspace `write` call, and the kernel keeps a small
  transmit history for timer-based SYN/FIN/data retransmission. TCP writes are
  bounded by a compact outstanding-send window, so `POLLOUT` and nonblocking
  writes now reflect actual transmit availability. Payload sends also honor the
  peer's advertised 16-bit receive window from incoming TCP packets. The kernel
  advertises dynamic receive windows from unread connection-buffer space, sends
  window-update ACKs after userspace reads, and uses a small persist timer for
  zero-window peers. Closed or missing TCP connection tuples now return RSTs so
  failed connects are prompt, and per-connection errors flow back through
  `SO_ERROR`/errno as `ECONNREFUSED`, `ETIMEDOUT`, `ECONNRESET`, or
  `EINPROGRESS`. Window scaling, congestion control, and out-of-order
  receive reassembly are still future work, but duplicate or out-of-order data is now
  ACKed without being appended to the stream twice. TCP close now keeps compact
  FIN-wait/close-wait/last-ack/time-wait states long enough to ACK peer close
  traffic before timer cleanup.
- SQLite is still a compact filesystem smoke port. Its VFS now maps lock states
  to srvros advisory byte-range locks, but richer stale-lock recovery,
  cross-machine semantics, and WAL shared-memory locking are future work.
- The TTY layer is intentionally small. It tracks one console termios state and
  supports canonical/raw reads plus Ctrl-C delivery to the active foreground
  process group. Process groups and session ids exist, but controlling-terminal
  ownership/permission rules and baud settings are not yet modeled.
- `stdio` is intentionally small: formatted output covers the common
  width/precision/flag forms needed by current ports, input scanning covers
  integers, strings, characters, floating values, scansets, width limits,
  assignment suppression, and common length modifiers, and stream buffering
  covers the simple full/line/unbuffered cases. `popen`/`pclose` support
  one-way `sh -c` pipes, but not bidirectional process streams.
- `CLOCK_REALTIME` is seeded from the hardware UTC clock and advanced by the
  monotonic reference; availability and accuracy depend on that seed. Realtime,
  monotonic and process/thread CPU clocks are distinct. This is not network time
  synchronization. Sleep and wait completion remain subject to scheduling.
- The default allocator is process-local and `sbrk` backed; `mmap` is eager and
  supports anonymous private mappings plus file-backed private mappings.
  `PROT_NONE` and `mprotect` update page-table permissions, and `msync`
  validates private ranges without writeback. Demand paging, shared mappings,
  writeback, replacement-style `MAP_FIXED`, and signal-delivered page-fault
  recovery are still future work.
- The kernel enables FPU/SSE/SSE2 and saves/restores per-process plus
  per-scheduler-thread `fxsave64` state. Kernel C and userspace C both build
  with SSE enabled; only the low-level FPU handoff file is forced no-SSE.
- Lua uses its normal floating-number profile and POSIX configuration, with
  `math` and `os` enabled. Native dynamic loading remains disabled. Its pinned
  upstream file/date tests run with `_port=true, _soft=true`; this omits host
  shell/platform assumptions and large-memory cases, not a claim that the whole
  Lua suite or POSIX conformance passes. `tools/lua_upstream_smoke.py` records the
  upstream revision/test hash and separately verifies read/write `popen`, EOF
  and process exit status on disposable VM media.

## Upstream Repos

Third-party source is kept as pinned submodules or snapshots under
`ports/upstream`:

- zlib `v1.3.2`
- libuv `v1.52.1`
- Lua `v5.4.8`
- cJSON `v1.7.19`
- inih `r62`
- linenoise `2.0`
- SQLite amalgamation `3.53.1`
- Node.js `v24.16.0` LTS
- Berkeley Yacc snapshot `t20260126`
- srvros-local `ed` staging tool, documented at `ports/srvros/ed/PORT.md`

## Next Porting Milestones

1. Expand `stdio` toward command-line port expectations: more ISO C edge cases,
   binary/update-mode corner cases, and broader formatted input behavior.
2. Continue signal handling toward fuller POSIX semantics: broader real signal
   delivery, signal-frame style async handler entry, and default-action behavior
   beyond the current catch/poll path; reset-id remains a no-op until a uid/gid
   model exists.
3. Harden the exFAT metadata sidecar further: stronger atomic replacement,
   recovery from broader directory-update failures, and richer timestamp
   sources.
4. Expand `mmap` toward larger interpreters and libraries: demand paging,
   shared mappings where useful, writeback decisions, richer `MAP_FIXED`
   replacement semantics, and signal-delivered page-fault recovery.
5. Expand `webd` toward fuller concurrent connection handling, stronger
   low-rate client behavior, and more complete static-file metadata.
6. Broaden UDP/DNS compatibility now that userspace datagram sockets exist:
   timeout behavior, resolver edge cases, richer `/fat/etc/resolv.conf`
   handling, and better multi-answer/error reporting.
7. Continue the libuv bring-up: replace the srvros shim in layers with a real
   backend once stream lifetimes, nonblocking readiness, timers, filesystem
   requests, TTY, signals, and thread-pool work are boring under smoke tests.
8. Register srvros as a Node.js configure/GYP OS flavor and keep the first
   Node target static and CLI-only while V8, libuv, and libc gaps are reduced.


## jq bounded CLI milestone

The active jq 1.8.2 port targets offline JSON files/stdin/pipelines and CSV
reports, with static linking and upstream decimal-number defaults. Oniguruma
regex functions are outside this first profile. See the [port contract](../ports/srvros/jq/PORT.md) and current roadmap
for the accepted workflow and its optional threaded-test limitation.


## bc exact decimal milestone

bc 7.0.3 is integrated for static exact-decimal file/stdin/pipeline calculations.
Its deferred signal-recovery gate passes the bounded guest probes; see the
[port contract](../ports/srvros/bc/PORT.md) and roadmap for evidence and the
cooperative interruption limit. dc/history/NLS/extra math remain outside this profile.


## less bounded Terminal pager

less 710 is staged as `/fat/bin/less` and `/less` in the initramfs. The bounded
profile is plain ASCII files and finite pipelines, forward/back paging, line
movement, `g`/`G`, literal `/` search with `n`/`N`, resize and quit in Terminal.
The small termcap adapter describes actual Terminal operations and accepts
interactive `TERM=vt100` only. Keyboard input uses a readable terminal on fd 2;
non-terminal stdout remains byte-exact passthrough.

The secure, no-regex build excludes shell/editor/preprocessor commands, log
writing, follow mode, job control and full Unicode-width acceptance. Signal
callbacks record pending flags and return through the libc dispatcher; less
handles interruption afterward. No shared libc or kernel changes were needed.
A held-open pipe probe verifies repeated blocked-read Ctrl-C recovery and quit
before EOF, with exact termios and alternate-screen restoration. See the
[roadmap](roadmap.md) and host record for verification evidence and limits.

## xz stream interchange

The bounded XZ Utils 5.8.4 profile compresses reports and restores `.xz` files
through standard output. Use separate output paths and check command status:

```sh
xz -0 -c report.txt > report.txt.xz
xz -t report.txt.xz
xz -dc report.txt.xz > report-restored.txt
cmp report.txt report-restored.txt
```

Compression defaults to preset `-0`. Codec allocation budgets are 8 MiB for
compression and 32 MiB for decompression; they are not total process-memory
limits. Explicit memory options can lower these ceilings. Oversized inputs fail
instead of silently raising the budget or changing the compression preset.
Failed redirection can leave partial output; only accept output after a successful
exit and integrity/readback checks. The CLI does not replace or delete inputs.

Regular files and finite stdin/stdout pipelines are included. Threaded coding,
other compression presets, legacy/raw formats, custom filter CLI, automatic file
replacement, metadata/sparse output, progress UI, job control and helper scripts
are excluded. Unsupported options and nonempty `XZ_DEFAULTS`/`XZ_OPT` are rejected.
For tar interchange, decompress to an intermediate `.tar` file first; the local
tar command does not accept an archive on stdin.

Engineering provenance, cooperative interruption limits and reproduction commands
are recorded in [the port contract](../ports/srvros/xz/PORT.md). The isolated xz checkout passes the bounded qualification; see the roadmap for
exact evidence and scope limits.

## GNU diff text-file review

The qualified bounded GNU Diffutils 3.12 port compares two
regular text files in the C locale with normal, `-q`, or three-context-line `-u`
output, optional `-L` labels and `--` before paths. Use labels to make saved
reports independent of filesystem timestamps:

```sh
diff -u -L before -L after before.txt after.txt > changes.diff
echo $?
less changes.diff
```

Status 0 means equal, 1 means different (a successful comparison), and 2 means
trouble. Inputs are preserved; stdout can contain a partial report on failure or
cancellation. Each file is limited to 256 KiB, 8192 physical lines and 64 KiB per
physical line including its newline. NUL, stdin, directories, recursion,
configurable context, binary/ignore/regex/color/pager modes and other diffutils
executables are outside this profile. These caps do not promise a strict RSS or
interruption latency.

GNU diff supports missing final newlines and zero-count unified hunks. The GNU
Patch milestone adds a bounded separate-output consumer for its labeled reports:

```sh
patch -i changes.diff -o restored.txt before.txt
cmp restored.txt after.txt
```

The output path must not already exist. The source stays unchanged. Reports use
safe leaf labels such as before/after or a/name,b/name; absolute/traversal/Git/
rename/create-delete/multi-file metadata is refused. The previous compact
command's in-place syntax is intentionally outside the new profile. Historical
diff evidence used the compact command's narrower subset; GNU Patch acceptance
is tracked separately in [the CLI queue](cli-port-queue.md).

## GNU Patch single-file output workflow

GNU Patch 2.8.1 supports `patch -i PATCH -o NEW_OUTPUT SOURCE` for one unified
file section, existing regular text inputs and exclusive distinct new output.
The genuine GNU engine applies forward-only with zero fuzz and no prompts,
backups, reject files or in-place changes. Status 0 is applied, 1 means unapplied
hunks, and 2 means trouble. Empty existing source and empty newly produced output
are supported; metadata creation/deletion, multi-file, Git/rename, reverse and
other patch formats are excluded.

Source/output caps are 256 KiB, 8192 physical lines and 64 KiB per line including
newline. Patch caps are 1 MiB, 32768 records and 128 KiB per record. NUL is
refused and numeric hunk ranges/counts are bounded before GNU allocations.
Validated unlinked snapshots provide later GNU reads and metadata. Ordinary
failure/caught cancellation removes the run's own partial output; unverifiable
ownership/cleanup reports a possibly remaining path. Stat-then-unlink is not
atomic against adversarial namespace replacement; power loss is outside scope.

Clean `60baca64` with runtime ports `de7adcea`, integrated with main `72fde837`,
passes seven fresh sequential 512 MiB guests on a readback-verified frozen
kernel/initramfs/disk/ELF set. Exact GNU references, all caps, refusals,
allocation/recovery, snapshot races, real post-admission EFBIG, repeated
INT/TERM after matching/positive output progress, cleanup, reboot and fsck pass.
Fresh diff interchange, actual Terminal functional/expert walkthrough, all 498
CLI commands and full ports regression pass. The shipped miniport example builds
a separate patched file and verifies its original source is preserved.

Two clean GNU core/gnulib/diagnostic rebuilds match against the same unchanged
SDK objects; selected native upstream tests have two PASS and one expected XFAIL.
No full upstream guest-suite, independent SDK/image reproducibility, total RAM
or RSS/true peak, traced in-call cancellation latency, user study or physical
acceptance is claimed. Earlier failed artifact/archive-identity receipts remain
failed; missing old initramfs member comparison was resolved by the fresh suite.
No shared libc/kernel or unrelated shell-quoting change is included.

[Portable evidence](assets/screenshots/patch-manifest.json) and the port manifest
record scope and provenance. Raw proof, frozen payloads and source snapshots are
retained outside build cleanup. Independent review finds no bounded-profile
blocker. [Port PR12](https://github.com/PaulMDemers/SrvrPorts/pull/12) merged
`72f3d6fa`, then [OS PR370](https://github.com/PaulMDemers/SrvrOS/pull/370) merged
`3e327513`. Both trees match the reviewed heads; OS pin `6ff5eda` is reachable
from port main. Delivery is verified.
No further feature is required; later ports are deferred under the closeout.
