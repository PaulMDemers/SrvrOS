# Testing srvros

For physical acceptance, follow the [device bringup standard](device-bringup.md).
Run `make test-device-latency` for the [input and display timing](device-latency.md)
recorder and replay tests. Host fixtures exercise synthetic observations.

For [unified machine detection](unified-machine-bringup.md), run
`make test-machine-profile test-display-profile` on the host and
`make smoke-machine-profile` for ten Q35 boots of one probe ISO.
`make machine-input-inventory` checks the current Linux machine without
rebooting. The probe ISO ends at identification and is for VM use only.

For [self-hosted development](devkit.md), run `make test-native-cc test-devkit-libc`
through `tools/host-env.sh`. The compiler tests cover archive selection,
failed links and x86-64 SSE encoding. The library tests cover math, wide
characters, tokenization, memory reuse, locking and file handling.
They also exercise the initial workspace metadata. Run `make test-vfs-time`
for the pathname index and timestamp checks. `make smoke-selfhost-usb` exercises the onboard
SDK, image rebuilds and offline boot. `make smoke-devkit` then needs that
archive-capable USB image. Set `DEVKIT_TOOLS` and a new `DEVKIT_EVIDENCE`
directory for each suite. Require successful builds and tests, writable
exFAT checks and a successful reboot with the installed tools.

For the combined disk, select `DEVKIT_TOOLS=all`. After reboot the
test sources `/devkit/sdk/env.sh`, uses the installed commands by name
and passes a freshly compiled GCC object to GDB. The source build and
the reboot each use one writable virtio drive. The test runs offline.
Use `python3 tools/test_devkit_metadata.py --full` to check the FAT,
bitmap and inode layout on temporary 1 GiB developer and 1.5 GiB checkout volumes.

Run `tools/host-env.sh make smoke-portkit SELFHOST_KVM=1` with a current
`SELFHOST_USB_IMG` and a fresh `PORTKIT_EVIDENCE`. The offline test checks a standalone
module, sibling imports and explicit global exports. It drives the
[interactive C debugger](../tools/srvrdbg/README.md) on both boots, checks a long
compiler argument list, and installs
12,000 empty files on a disposable exFAT workspace, exercises /dev/null,
writes and truncates a 24 MiB file, and uses a generated dependency file
to rebuild a C program after changing its header. Check both boots, the
persisted executable and the full output bytes. Use `make test-native-modules` for the
Linux x86-64 loader and cross-link checks. Set `PORTKIT_GNU_DISK` to a
guest-built developer volume with GCC and Binutils for a second module
test. It copies only cc1, gas and gld from that file into the test
volume, builds the GCC driver in the guest and repeats the GNU module
load after reboot. The debugger host suite
is `python3 tools/srvrdbg/test_host.py`. The firmware diagnostic test
is `python3 tools/test_native_usb_boot.py`. For USB boot only, an explicit
OVMF missing USB entry and no boot device before the loader can trigger
one new launch. The first evidence is kept in `firmware-attempt-1`.
Data-disk errors, loader failures, guest timeouts, private serial tests
and USB destination trials do not qualify for automatic retries. Use
`make smoke-git-selfhost-single` for the one-volume version of the live
GitHub test below. Its boot image needs the larger exFAT file capacity.
The [live package tests](../tools/portkit/README.md#tests-from-the-srvros-checkout)
cover the package catalog, installation and offline use on one volume.

For the [Git HTTPS client](git-https.md), run `python3 tools/test_git_https.py`
on Linux and `tools/host-env.sh make smoke-git-https SELFHOST_KVM=1` with
the correct `SELFHOST_USB_IMG`. Use a new `HTTPS_EVIDENCE` directory.
The test creates a disposable loopback server with a generated credential.
Check both certificate failures, anonymous denial, URL matching,
the pushed commit on the server, stale push refusal,
reboot and both guest and host filesystem checks.

The [live GitHub source build](git-https.md#building-srvros-from-github)
is opt-in. Run `tools/host-env.sh make smoke-git-selfhost SELFHOST_KVM=1`
with a self-hosted `SELFHOST_USB_IMG` containing `/fat/bin/git` and a
new `GIT_SELFHOST_DIR`. Starting with two fresh exFAT volumes, the
guest clones the published HEAD, eight matched gitlinks and three
pinned upstream dependencies. It hashes the GCC, GDB and Python
archives, builds the source preparation tool and rebuilds the USB image.
Check both filesystems, project and submodule blobs, system trust and
onboard inputs. The offline UEFI boot checks CA service configuration,
catalog controls, compiler, Git, curl and desktop. A separate network boot
clones the pinned cJSON revision into RAM without either data disk.
It checks the curl download against the Git copy and tests CA rejection.

Use [the live package checks](../tools/portkit/README.md#tests-from-the-srvros-checkout)
after the single-volume run to exercise source verification, native compilation,
installation and an offline reboot on a private copy. `--fetch` includes
the seven external releases and enables networking during the first boot.

See [filesystem drivers](filesystem-drivers.md) for data-volume tests.
For the installed system, run the following checks from the repository root.

```sh
python3 tools/test_installed_root.py
python3 tools/test_installed_root.py --sanitize
PYTHONPATH=tools python3 -m unittest test_installation_image test_installed_disk_smoke
```

Then run the [disposable QEMU installer tests](disk-installation.md#fresh-ext4-installation)
sequentially. The default ext4 run checks publication, two desktop boots
with reversed disk order, five refusal cases and console enrollment and
sign-in. The legacy run checks publication and both desktop boots on exFAT.

For ARM64 macOS image builds and interactive QEMU, use the
[macOS guide](macos-development.md). The full suite below is not qualified on
macOS: host fixtures can require x86/ELF tooling, and VM fixtures can depend on
Linux filesystem or GRUB utilities.

`make test-sync-contracts` (or `python3 tools/test_sync_contracts.py`) runs focused
libc regressions with modeled OS services; it is now included in `test-core`.
The existing `tools/thread_smoke.py --test sync-contracts` runs real supplied-stack
workers, both condition clocks and competing semaphore posts in a disposable
x86_64 VM. The host fixture uses modeled OS services; its lifecycle case uses a
small native pthread shim, compiled with host headers, to force child completion
before the modeled create returns. A native pthread-capable C toolchain is needed.
The complete thread and libuv guest suites also passed on this ARM64 Mac with
PR175; that does not qualify the rest of the Linux-oriented suite.
`--test stack-inspection` now covers immediate worker inspection, supplied/owned
bounds, parent agreement, initial-process inspection and detach-state updates;
it is included in `all`. Host cases force the child callback to execute before
parent record publication. The former `stack-inspection-audit` guest failure is
historical at `bc0d6418`; the original three-defect probe is at `a90ac149`.
`--test self-detach`, also included in `all`, exercises 96 worker lifetimes with
three concurrent creators and alternating supplied/owned stacks. The default
host suite covers early self-detach, parent resume, single-owner reaping, failure
retry and 40 lifetimes. The old `--audit-self-detach` failure is historical at
`d9b1e710`; its replacement is a passing default regression.
The default host suite now covers name round trips, length/error boundaries,
pre-parent publication, initial-thread access and cleanup/reuse. The former
`--audit-thread-names` failure is historical at `b095d9b4`. Guest `--test
thread-names` is included in `all` and covers 24 joinable/detached lifetimes and
concurrent complete-string reads/writes. The former `--test main-exit-audit`
failure is historical at `2ba7edce`. Positive `--test main-exit`, included in
`all`, covers 30 subprocess lifetimes: empty/nonzero initial exits, joinable and
detached survivors, a new descendant, completed unreaped workers, explicit
`exit`/`_exit`, fatal and blocked signals. Pipe receipts check TLS destructors,
worker completion, shared memory/files, `atexit` ordering and process status.
The host `initial-exit` case models the kernel handoff and requires an `atexit`
marker, so a silent `_exit(0)` cannot pass. Kernel lifetime is tested in the VM.
The former `--test main-join-audit` failure is historical at `b75fc79a`.
Positive `--test main-join`, included in `all`, covers 24 subprocess lifetimes:
waiting/late joins, null output, self/early/late detach, interrupted joins with
reentrant signal handlers, and competing join/detach claims. Pipe receipts check
TLS destruction, completion, last-thread cleanup and process status. Host modes
also inject a failed join then an interrupted retry, verify unchanged output on
error, and catch accidental freeing/unmapping of initial-thread static storage.
The former `--audit-negative-deadline` failure is historical at `cc955159`.
Positive host cases now cover expired negative seconds (including `INT64_MIN`),
invalid nanoseconds, negative future values, nanosecond borrowing and signed
range crossings. A modeled clock hook acquires/releases the real mutex during
clock evaluation, then verifies ownership on return; this detects a timeout
shortcut that skips the required mutex transition. Guest `--test
absolute-deadlines`, included in `all`, covers 15 expired and six invalid cases
across static-default, explicit realtime and monotonic conditions, with mutex
ownership and errno checks. The existing future-deadline/wake/signal cases remain.
The former `--test clock-resolution-audit` failure is historical at `86498be3`.
Positive `--test clock-resolution`, included in `all`, now tests optional output
for all four clocks, nonzero normalized resolutions, errno preservation and
invalid-clock errors with unchanged output. `make test-time-contracts` (also in
`test-core`, or `sh tools/macos/build.sh test-time-contracts` on ARM64 macOS)
compiles the real `posix_time.c` with prefixed symbols and modeled OS services.
It injects realtime/CPU source errors, tests reference/tick fallback resolution
and checks invalid clocks with and without output. ASan/UBSan can be enabled
through `CC`; receipts are written under `build/review/time-regression/`.

The former `--audit-times-fallback` failure is historical at `cb8985e6`.
Default timing tests now cover reference and tick fallback elapsed progress,
zero/sub-tick/boundary/large values, 100 Hz CPU accounting, optional output,
errno preservation and errors from each usage query with unchanged output.
Guest `--test times`, included in `all`, brackets elapsed returns with monotonic
samples, checks progress over sleep, CPU totals and the null-buffer extension.
It logs the active source. Default Q35 VM checks exercise the reference path;
missing-reference fallback coverage uses modeled host services.
Sleep host controls now cover interruption before/after waiting, separate/aliased/
null buffers, nanosecond borrowing and zero clamp, failed/backwards reference
readings, invalid/oversized intervals, sub-tick rounding, and absolute-output
preservation. Guest `--test sleep-remainder`, included in `all`, now exercises
18 cases: fast handlers, 600 ms busy handlers and handlers that themselves sleep
for 600 ms, across three relative APIs and both buffer forms. It checks early
signal entry, normalized remainder, errors and errno for each case.

The former `--audit-sleep-handler`, `--audit-sleep-overflow` and guest
`--test sleep-handler-audit` failures are historical at `bd300e28`. They are
replaced by default positive cases: 24 host long-handler combinations, captured
output protection, wrapper behavior and 24 extreme fallback cases around the
old multiplication limit and large tick counters. Absolute-output checks also
use long handlers. Tick fallback and extreme intervals remain host-modeled;
the default VM exercises the reference source.

`make test-futex-contracts` (or `python3 tools/test_futex_contracts.py`), included
in `test-core`, runs deterministic kernel futex interleavings on a native host C
compiler. The runner extracts the real declarations/functions and replaces only
privileged STI with a modeled interrupt-enable boundary. It models scheduler
and IRQ services, not a complete kernel. Cases cover interruption, enqueue
rechecks, spurious wakes, queue binding through runnable gaps, shared wait
ownership, wake counts/process isolation, teardown and table reuse. `CC` supports
ASan/UBSan; source hashes and results go to `build/review/futex-regression/`.
The libc synchronization target also checks mutex/rwlock/once signal absorption
and subsequent state rechecks. Guest `--test futex`, included in `all`, uses wake
receipts to establish parking, then exercises 16 interruptions, 16 release/wake
rounds, four process-exit lifetimes and 96 timeout addresses beyond table capacity.
`make test-thread-smoke-harness` runs five host reader regressions, also in
`test-core`. Child process exits must not end the enclosing thread suite; only
a final test result or top-level monitor run receipt ends it. This corrects
premature VM teardown when subprocess tests lengthen the full suite.
These checks do not establish general SMP or physical-hardware acceptance.

The futex host target also extracts the real page-removal/protection helpers.
It models page tables to check safe word access, invalidation/wakeup, immediate
address reuse, readable/failed protection changes and timeout addition limits.
Guest `--test futex-lifetime` (included in `all`) runs 20 mapping lifetimes using
wake receipts: unmap, same-address replacement, PROT_NONE, restored access and
read-only preservation. It also checks raw UINT64_MAX timeout refusal. Near
counter rollover remains host-modeled; these are CPU0 IRQ serialization tests.

See the [audit/fix record](synchronization-audit-2026-10-25.md) for reproductions,
ABI changes and evidence limits.

On-device agents should use the [Ubuntu setup and hardware-test cycle](ubuntu-device-agent-setup.md)
and update their [machine record](machines/README.md). A VM pass is not physical
acceptance on any of the additional models. Ordinary desktop profiles exclude
the optional AML probe. A later isolated Air7,2 resource probe completed cleanly;
native SCI/EC/battery acceptance is model- and profile-specific. See [current status](status.md).

Filesystem capacity, stable allocation, exhaustion and large disposable-volume
tests are described in the [capacity contract](filesystem-capacity.md).

srvros has host tests for console/input/clock/storage logic and QEMU boot smoke tests. Each harness starts a fresh QEMU
instance, connects to the serial console, drives monitor or shell commands, and
fails if expected markers are missing or a fatal kernel exception appears.
The QEMU-based harnesses run with bounded guest memory, user-mode networking,
and disposable copies of the generated exFAT image. They should not touch host
disks outside the repository build outputs and temporary test directories.

## Build

From Linux or MSYS2 UCRT64 (see [development setup](development.md)):

```sh
make check-host
make -j2 all usb-image
make smoke
```

With the locally unpacked Ubuntu tools, prefix these commands with
`tools/host-env.sh`. The selected baseline is narrower than the full release
suite below. The custom SPI model has a known hardware identity error; see
[the project review](project-review-2026-10-16.md).

## Air6,1 slow-frame tests

`tools/host-env.sh make test-desktop-drag` runs a deterministic 1,200-frame
desktop timing test at 60 Hz. Two frames cost an extra refresh, one during
drawing and one during submission. The test checks their sequence numbers,
phase durations and the strict 25 ms threshold. Python fixtures exercise
record joining, incomplete captures and the comparison exit status.

For a staged v5 Air6,1 Home release, run the unattended disposable VM:

```sh
tools/host-env.sh python3 tools/hardware_boot_smoke.py \
  --release "$release" --probe-check --workspace-table gpt \
  --air61-sustained-drag --output-dir "build/review/drag-$release"
```

Use a fresh output directory. QMP presses, moves, pauses for 500 ms after
24 movements, resumes, holds through a save deadline, releases and exits.
The check requires a pre-poll gap of at least 300 ms early in the retained
records and writes `air61-slow-frames.json`. It verifies the bounded prefix
and overflow accounting. QMP spaces movements by 50 ms, so these counts
cannot measure native frame pacing.

Compare two collected native v2 submission traces with
`python3 tools/air61_frames.py BASELINE/exit.log CANDIDATE/exit.log`.
Use the same AC workload with two 20-second drags. The tool selects
18–22 s ranges and compares movements over 25 ms per movement interval,
including gaps with intervening polls. Exit 0 means equal or lower rate,
1 flags an increase for review and 2 means invalid or incomparable evidence.
A single pair can vary with motion. Inspect the JSON per drag and use
`tools/air61_submit.py` for individual timestamps. Keep using the native
collector for release, workspace and recovery checks.

For the Air6,1 Wi-Fi comparison use AC and the same overlapping windows.
Drag Settings continuously left and right for eight seconds with the
radio idle after discovery. Release, connect, wait at least 15 seconds,
verify Connected and repeat. Disconnect, reconnect and repeat after the same
settling time. Leave Wi-Fi connected and idle for 30 seconds before
Ctrl+Alt+Esc. Review `python3 tools/air61_frames.py --drag-costs EXIT_LOG`.
Each summary counts movement intervals after the first frame, gaps over
25 ms and elapsed draw, upload and presentation time in microseconds.
The Wi-Fi flags come from the cached status bar sample. Exclude ranges
with changed flags from steady-state comparisons. Movement frequency
depends on pointer input. It is distinct from panel refresh rate.
These totals survive saturation of the individual stall records.
The stricter two-run comparison still requires complete stall evidence.

For the Air6,1 sustained traffic comparison, use the private Wi-Fi Home
image. Connect once and leave Settings open. After Connected, drag for
eight seconds and release. Press Ctrl+Alt+G once. While the menu bar
says Pinging, drag for ten seconds, release for five seconds and repeat
the ten-second drag. Wait for Ping OK or failure (allow 90 seconds).
Drag for eight seconds, release, idle 30 seconds and press Ctrl+Alt+Esc.
The child sends at most one echo every 50 ms to the private DHCP gateway,
with a target of 1,040 replies. It stops after four consecutive misses,
a lease address change, 1,060 attempts or an 80-second window. This
measures packet processing during movement, not bulk throughput.

Run `python3 tools/air61_frames.py --gateway EXIT_LOG` alongside the
native collector. Require a successful child and stable connected flags
for all sustained ranges (at least five seconds and 30 intervals), with
one before traffic, two within the request timestamps and one after
completion. Inspect peak request spacing and movement gaps separately.
Run `make test-air-http` for the simulated lease and gateway cases.

## Current native desktop

[MacBookPro12,1 Home](machines/macbookpro12-1.md#2026-12-27--double-buffered-home)
uses the existing `make -j2 pro121-home` and `--pro121-home` stage option.
Run `make test-pro121-flip test-pro121-home-scan` for live image write
protection, damage tracking, flip retirement, ownership, console handback
and the fallback. Q35 must refuse the hardware presenter and complete
the monitor Home save and unmount. On the laptop, compare the desktop
frame count with `pro121-flip: frames=` in the exit log. Check window
movement for visible tearing separately.

`make test-desktop` now covers the shared widget models/controllers, client
transport and worker protocols as well as the original renderer/compositor.
Use [the native desktop guide](native-desktop.md) for current functionality and
[the toolkit guide](../userspace/widgets/README.md) when extending controls.
Build with `tools/host-env.sh make -j2 all` before running VM scripts.

For native GLib, GObject and GIO use the
[GTK development prefix test](browser-glib-prereq.md#gtk-development-prefix).
It builds and links the libraries separately from the Linux GTK bridge
test and writes Q35 receipts under `build/browser-glib-prereq/`.

| Regression | Command after the build | Evidence directory under `build/review/` |
| --- | --- | --- |
| [Rich GTK and Qt clipboard](wayland.md#menus-and-clipboard) with Linux toolkits | `tools/host-env.sh python3 tools/wayland_clipboard_smoke.py` | temporary |
| [Native clipboard exchange](wayland.md#menus-and-clipboard) after building both ports | `tools/host-env.sh python3 tools/wayland_smoke.py --clipboard --kernel build/kernel/srvros.elf` | `wayland` |
| [Upstream Qt Calculator](wayland.md#upstream-qt-calculator) after the Widgets build | `tools/host-env.sh python3 tools/wayland_smoke.py --calculator --kernel build/kernel/srvros.elf` | `wayland` |
| [Wayland bridge and upstream sample](wayland.md) after the optional port build | `tools/host-env.sh python3 tools/wayland_smoke.py` | `wayland` |
| [Cairo and Pixman on native Wayland](wayland.md#native-pixman-and-cairo) after the graphics port build | `tools/host-env.sh python3 tools/wayland_smoke.py --cairo` | `wayland` |
| [Pango layout on native Wayland](wayland.md#native-pango-layout) after the Pango port build | `tools/host-env.sh python3 tools/wayland_smoke.py --pango --kernel build/kernel/srvros.elf` | `wayland` |
| [ATK notifications and PNG export on native Wayland](wayland.md#native-atk-and-gdkpixbuf) after the ATK and GdkPixbuf port build | `tools/host-env.sh python3 tools/wayland_smoke.py --gtk-deps --extend --kernel build/kernel/srvros.elf` | `wayland` |
| [Native GDK and GTK 3 on Wayland](wayland.md#native-gdk-and-gtk-3-on-wayland) after the GTK port build | `tools/host-env.sh python3 tools/wayland_smoke.py --gtk --kernel build/kernel/srvros.elf` | `wayland` |
| [Multiple files and dragged text](wayland.md#selected-text) with the toolkit image | `tools/host-env.sh python3 tools/desktop_toolkit_smoke.py --drag-data` | `desktop-toolkits` |
| [Copy and move text between two processes](wayland.md#selected-text) with the toolkit image | `tools/host-env.sh python3 tools/desktop_toolkit_smoke.py --text-transfer` | `desktop-toolkits` |
| [GTK to Qt and Qt to GTK](wayland.md#selected-text) with native QDrag | Append `gtk-to-qt` or `qt-to-gtk` to the `--text-transfer` command above | `desktop-toolkits/gtk-to-qt`, `desktop-toolkits/qt-to-gtk` |
| [Files to running GTK and Qt editors](wayland.md#local-file-drops) with the toolkit image | `tools/host-env.sh python3 tools/desktop_toolkit_smoke.py --drops` | `desktop-toolkits` |
| [Files and toolkit editor associations](wayland.md#desktop-image) with the toolkit image | `tools/host-env.sh python3 tools/desktop_toolkit_smoke.py --documents` and repeat with `--live-documents` | `desktop-toolkits` |
| [Standard desktop with GTK and Qt editors](wayland.md#desktop-image) after `make DESKTOP_TOOLKITS=1 all` | `tools/host-env.sh python3 tools/desktop_toolkit_smoke.py` | `desktop-toolkits` |
| [Wayland window controls and subsurfaces](wayland.md#window-controls) with both native editors | `tools/host-env.sh python3 tools/wayland_smoke.py --windows --gtk-editor --editor --kernel build/kernel/srvros.elf` | `wayland` |
| [GTK text editor](wayland.md#gtk-text-editor) after the GTK port build | `tools/host-env.sh python3 tools/wayland_smoke.py --gtk-editor --kernel build/kernel/srvros.elf` | `wayland` |
| GTK 3 Linux bridge, document I/O and SDK compile with native dependencies through ATK and GdkPixbuf | `tools/host-env.sh python3 tools/gtk3_smoke.py --target-deps build/atk-gdkpixbuf/prefix` | `gtk3` |
| [GTK 3 on the Linux host](wayland.md#gtk-3-bring-up) with GTK 3 headers and the Wayland port | `tools/host-env.sh python3 tools/gtk3_smoke.py` | `gtk3` |
| [Qt Widgets on the Linux host](wayland.md#qt-widgets-bring-up) with Qt 6 and the Wayland port | `tools/host-env.sh python3 tools/qt_widgets_smoke.py` | `qt-widgets` |
| Arrangement and input/save across resizes | `tools/host-env.sh python3 tools/desktop_arrange_smoke.py --resolution 1440x900` | `desktop-arrange-1440x900` |
| Text bottom-edge growth, click, type and save | `tools/host-env.sh python3 tools/desktop_arrange_smoke.py --resolution 1920x1080 --resize-stress` | `desktop-arrange-1920x1080-resize` |
| Minimum supported display | `tools/host-env.sh python3 tools/desktop_arrange_smoke.py --small` | `desktop-arrange-small` |
| Sixteen-window forced quota refusal and capacity recovery | `tools/host-env.sh python3 tools/desktop_capacity_smoke.py` | `desktop-capacity` |
| Repeated app/desktop cleanup and memory plateau | `tools/host-env.sh python3 tools/desktop_lifecycle_soak.py --rounds 6` | `desktop-lifecycle` |
| Emergency exit and usable console/desktop recovery | `tools/host-env.sh python3 tools/desktop_recovery_smoke.py` | `desktop-recovery` |

The lifecycle soak opens all twelve apps each round, arranges/restores them,
loads a 1024×768 image, runs a name search and exits a real Terminal shell. It
checks process cleanup after init's reaper interval, then samples kernel heap
and PMM frame counters. The first pass warms caches. Later samples must stay
within 64 KiB of live heap and 128 physical frames; `samples.json` preserves the
actual counts, not just a PASS label. This checks repeated ownership/lifetime
behavior, not physical input latency or power-loss durability.

The default capacity test selects `--registry-pressure-test`, forcing refusal
after the sixteen inline records, then checks slot reuse, editing, saving and
screenshots. This is a deliberate quota fixture, not the normal window ceiling.
`--documents` exercises sixteen same-process documents under refusal;
`--document-growth` exercises 32 real Text documents without that forced quota.
See [window capacity](window-capacity.md) for 128-window and mixed-process gates.
The recovery test uses unsaved disposable text, a live PTY and a pending
read-only diagnostic; it does not kill an accepted filesystem mutation.
App-specific `desktop_*_smoke.py` scripts cover deeper workflows and independently
read back saved image/document bytes.

Serial diagnostics from concurrent writers can interleave within a line. The
lifecycle harness uses compositor PID registration/retirement and post-session
process snapshots rather than requiring every client's log line to be intact.
All these tests use disposable filesystem copies and do not deploy to hardware.

## Console and kernel regression checks

The new desktop foundation has an opt-in native study and separate regression
checks; see [desktop foundation verification](desktop-foundation-2026-10-17.md).
Run `make test-desktop` for renderer, GUI ownership and trackpad decoder tests,
then `tools/host-env.sh python3 tools/desktop_foundation_smoke.py` after building
for the native QEMU interaction check. This does not test the physical trackpad.

```sh
make test-core
python3 -m unittest discover -s tools -p test_hardware_boot.py -v
tools/host-env.sh make hardware-smoke
python3 tools/console_benchmark.py --baseline b79c559
tools/host-env.sh make storage-service-smoke
tools/host-env.sh make interrupt-smoke
tools/host-env.sh python3 tools/hardware_boot_smoke.py --kernel-check --console-check --responsiveness-check
```

`test-core` covers the actual console, keyboard decoder, ACPI timer, block cache,
AHCI command path, xHCI enumeration helpers, FIFO workqueue, serial IRQ windows,
latency counter nesting/reset/thresholds, storage-service scheduler policy,
cache-publication races, safe syscall-boundary cancellation, nested FPU trap
preservation and physical-frame allocation against a first-fit oracle.
AHCI tests simulate busy/completion waits, reentrant and cross-disk attempts,
partial-sector ownership, fast completion, stalled clocks and failure cleanup.
The scheduler tests check boot gating, nesting, temporary-address-space rejection
and exclusion of ordinary/user-context threads. Hardware smoke additionally
checks calibrated timing/init readiness, mixed-case USB typing, Caps Lock, held
key repeat and `renderbench`, and saves a framebuffer screenshot. Its
`--responsiveness-check` types mixed-case text during three seconds of sustained
scrolling, checks timer progress and zero keyboard drops, cancels another run
with Escape, and interrupts userspace `yes` with USB Ctrl-C before running a
follow-up shell command. It saves `console-latency.ppm` and validates that latency
counters collected samples; it imposes no host-dependent timing threshold. See the
[implementation report](console-optimization-2026-10-16.md) for scope and results.

On the laptop, run `latency reset`, then `renderstress` and type `aAzZ123` while
the screen scrolls. Run `latency off` to freeze and display the counters.
`renderstress` captures up to 64 printable characters, counts all received keys,
and suppresses serial mirroring during the workload. Escape stops it early.
`latency` alone reads the current counters; `latency reset` starts a new window.
Measurements require the ACPI PM reference and are disabled by default.

Console/heap/AHCI/serial/PMM samples cover only instrumented interrupt-disabled
sections, including nested work inside them. Different sites may overlap, so do
not sum them. Timer and USB poll gaps include scheduling and emulator delays;
they are not direct interrupt-disabled duration or key-to-visible latency.
Counters include reference-read overhead. A zero sample count means unexercised,
not zero latency (AHCI is disabled in the normal laptop boot configuration).

`storage-service-smoke` copies `build/srvros.exfat` to a temporary directory and
boots it through OVMF with an emulated USB keyboard. QMP throttles writes to
40 IOPS while the test types a complete shell command, then sends Ctrl-C during
another write. It compares copied files, checks the filesystem and captures AHCI
service-window/latency counters. It then repeatedly checks the filesystem,
launches the shell and compares its on-disk executable with the initramfs copy
to cover cache publication under background supervisor activity. Finally, on the
disposable copy only, a 64-byte/second write limit forces a timeout; the test requires disk quarantine,
retained keyboard input and shell recovery. A subsequent `sync` must fail
(including inability to load the command from the offline disk). This does not
test crash-atomic metadata recovery or physical drive durability. Artifacts are
`build/review/storage-service-serial.log`, `storage-service-qemu.log` and
`storage-service.ppm`. Failures preserve the disposable image as
`storage-service-failed.exfat`. Pass `--dump-memory` directly to
`tools/storage_service_smoke.py` to retain a 512 MiB guest RAM dump on a wait
failure as well. These diagnostic files contain only this test VM's data. To
repeat only the cache/executable-load regression, run:

```sh
tools/host-env.sh python3 tools/storage_service_smoke.py --relaunch-only 12
```

Each run replaces the standard serial log; save it first when retaining multiple
runs for comparison.

`interrupt-smoke` runs `fpustress` twice around four userspace `fpdemo` runs.
Each kernel probe requires 128 iterations, 256 deliberately clobbering nested
traps, zero register mismatches, at least 128 timer ticks and actual preemptions.
The probe covers XMM0–15, x87 ST0/control and MXCSR, captures state before C can
alter it, and restores its caller's original FPU state. The host FPU test adds
user/kernel transitions, a nested syscall interrupt, early-boot gating and an
explicit kernel-state switch. The probe tests the current SSE2/FXSAVE baseline,
not AVX. `hardware_boot_smoke.py --kernel-check` adds the kernel probe, a clean
RAM-filesystem check and nonzero cached-block service windows to GRUB/OVMF boot.

For the next physical laptop check, use the normal RAM-backed entry and run:

```text
fpustress
latency reset
fsck /fat
run /fat/bin/fpdemo
renderstress
latency off
block
```

Type `aAzZ123` during `renderstress`. Expect `fpustress: PASS`, `fpdemo: ok`, a
clean filesystem check, retained text with zero drops, and nonzero block-cache
service windows. Photograph the final counters if possible. The normal laptop
entry still disables AHCI, so this procedure does not write the physical drive.

## Release Verification

Use the UCRT64 QEMU path if it is not already first in `PATH`:

```sh
python3 tools/cli_smoke.py --qemu /ucrt64/bin/qemu-system-x86_64
python3 tools/configure_smoke.py --qemu /ucrt64/bin/qemu-system-x86_64
python3 tools/shell_edit_smoke.py --qemu /ucrt64/bin/qemu-system-x86_64
python3 tools/dir_smoke.py --qemu /ucrt64/bin/qemu-system-x86_64
python3 tools/process_smoke.py --qemu /ucrt64/bin/qemu-system-x86_64
python3 tools/process_pressure.py --qemu /ucrt64/bin/qemu-system-x86_64
python3 tools/thread_smoke.py --qemu /ucrt64/bin/qemu-system-x86_64
python3 tools/dhcp_smoke.py --qemu /ucrt64/bin/qemu-system-x86_64
python3 tools/dns_smoke.py --qemu /ucrt64/bin/qemu-system-x86_64
python3 tools/httpget_smoke.py --qemu /ucrt64/bin/qemu-system-x86_64
python3 tools/udp_smoke.py --qemu /ucrt64/bin/qemu-system-x86_64
python3 tools/netabi_smoke.py --qemu /ucrt64/bin/qemu-system-x86_64
python3 tools/sysabi_smoke.py --qemu /ucrt64/bin/qemu-system-x86_64
python3 tools/uefi_usb_smoke.py --qemu /ucrt64/bin/qemu-system-x86_64
python3 tools/a1466_rehearsal.py --qemu /ucrt64/bin/qemu-system-x86_64
make a1466-emulator-smoke
make libc-audit
python3 tools/libc_smoke.py --qemu /ucrt64/bin/qemu-system-x86_64
make -j2 test-cxx-sdk   # Linux, static C++20, threads, TLS, RTTI and filesystem
make -j2 test-node-cli  # Linux, pre-V8 CLI only
make -j2 check-node-v8  # Linux host tools, SrvrOS archives and static SDK link
make -j2 test-node-v8   # also run standalone JavaScript on Q35
make -j2 test-dynamic-link  # SDK dlopen and startup dependencies
make -j2 test-cxx-dynamic   # C++ unwinding, TLS and destructor order
make test-event-queue       # targeted wakeups, ownership, retirement and coalescing
make -j2 test-node-shebang  # workspace links, executable bins, lifecycle hooks and child processes
make -j2 test-node-inotify  # Linux descriptors, Chokidar, readdirp and a native addon
make -j2 test-node-watch    # native filesystem queue, recursive Node watches and stock report
make -j2 test-node-events   # asynchronous file I/O and concurrent HTTP sessions
make -j2 test-node-memory  # demand-zero pages, stack guards and two-process RSS
make -j2 test-node-exceptions  # native C++ exceptions, workers and HTTP rollback
make -j2 test-node-dynamic  # Node addons with transitive shared libraries
make -j2 test-node-runtime  # Node startup, JavaScript and libuv on Q35
make -j2 test-node-apps     # DNS, TCP, HTTP, file watching and exFAT readback
make -j2 test-node-tls      # OpenSSL, HTTPS, WebCrypto and offline npm
make -j2 test-node-npm      # online registry, lifecycle scripts and Node-API
make -j2 test-node-npm-exec # global packages and npx, online and disconnected boots
make -j2 test-node-frontend # ICU, npm ci and Vite development servers
make -j2 test-node-vite     # native esbuild, npm run dev, build and preview
make -j2 test-node-react    # native Rollup, TypeScript and React with Vite
make -j2 test-node-frontend-registry # public npm install with the pinned workspace lock
make -j2 test-node-fresh    # npm resolution from template ranges and native npm aliases
make -j1 test-node-silver # Integrated PTY, search, npm scripts and Vite editing
make -j1 test-node-code # GUI editing, LSP, live Vite updates and production builds
make -j1 test-node-editor # Type acquisition, TS plugins and Oxlint LSP
make -j1 test-node-incremental # TypeScript watch, stdio LSP, type-aware Oxlint and Vite edits
make -j1 test-node-typescript # TypeScript 7, Oxlint and create-vite 9.4.2
make -j2 test-node-rolldown # Vite 8, Rolldown, Lightning CSS, React and TypeScript
make -j2 test-node-scaffold # interactive npm init, npx and npm create from the public registry
make -j2 test-node-gyp      # online install, guest compilation and WebSocket feed
make -j2 test-node-cxx      # online install, guest C++17 addon, CSV and HTTP
make -j2 test-node-registry # npm ci, two public C++ addons and MessagePack applications
make -j2 test-node-sqlite   # native SQLite, static addon library and three cold boots
make -j2 test-node-better-sqlite3  # registry install, guest C++ build and persistent orders
make -j2 test-node-wal-host        # threaded SQLite and VFS checks on Linux
make -j2 test-node-wal             # HTTP, QEMU crash and two recovery boots
make -j2 test-node-large-wal       # shared growth and two WAL index regions
make -j2 test-node-cached-wal      # database and WAL larger than guest RAM
make -j2 test-node-mapped-wal      # demand paging and mapped SQLite fetches
# Historical WSL runtime checks require the old build artifacts
make node-unresolved-audit
python3 tools/node_runtime_smoke.py --qemu /ucrt64/bin/qemu-system-x86_64
python3 tools/node_http_demo_smoke.py --qemu /ucrt64/bin/qemu-system-x86_64 --skip-build
python3 tools/node_express_demo_smoke.py --qemu /ucrt64/bin/qemu-system-x86_64 --skip-build

python3 tools/ports_smoke.py --qemu /ucrt64/bin/qemu-system-x86_64
python3 tools/uv_smoke.py --qemu /ucrt64/bin/qemu-system-x86_64
python3 tools/lua_smoke.py --qemu /ucrt64/bin/qemu-system-x86_64
python3 tools/posixutils_smoke.py --qemu /ucrt64/bin/qemu-system-x86_64
python3 tools/service_smoke.py --qemu /ucrt64/bin/qemu-system-x86_64
python3 tools/web_smoke.py --qemu /ucrt64/bin/qemu-system-x86_64
python3 tools/service_soak.py --qemu /ucrt64/bin/qemu-system-x86_64 --rounds 4
python3 tools/net_soak.py --qemu /ucrt64/bin/qemu-system-x86_64 --rounds 3
python3 tools/tcp_pressure.py --qemu /ucrt64/bin/qemu-system-x86_64 --connections 44
python3 tools/fs_stress.py --qemu /ucrt64/bin/qemu-system-x86_64 --rounds 1
python3 tools/fsck_corrupt.py --qemu /ucrt64/bin/qemu-system-x86_64
```

Optional GUI smoke:

```sh
python3 tools/gui_smoke.py --qemu /ucrt64/bin/qemu-system-x86_64
python3 tools/displayd_smoke.py --qemu /ucrt64/bin/qemu-system-x86_64
python3 tools/displayd_frame_smoke.py --qemu /ucrt64/bin/qemu-system-x86_64
python3 tools/displayd_launcher_smoke.py --qemu /ucrt64/bin/qemu-system-x86_64
python3 tools/displayd_keyboard_smoke.py --qemu /ucrt64/bin/qemu-system-x86_64
python3 tools/displayd_desktop_keyboard_smoke.py --qemu /ucrt64/bin/qemu-system-x86_64
python3 tools/displayd_textedit_dialog_smoke.py --qemu /ucrt64/bin/qemu-system-x86_64
python3 tools/displayd_paint_dialog_smoke.py --qemu /ucrt64/bin/qemu-system-x86_64
python3 tools/displayd_paint_smoke.py --qemu /ucrt64/bin/qemu-system-x86_64
python3 tools/displayd_resolution_smoke.py --qemu /ucrt64/bin/qemu-system-x86_64
python3 tools/displayd_app_exit_smoke.py --qemu /ucrt64/bin/qemu-system-x86_64
python3 tools/displayd_console_owner_smoke.py --qemu /ucrt64/bin/qemu-system-x86_64
python3 tools/displayd_soak_smoke.py --qemu /ucrt64/bin/qemu-system-x86_64
python3 tools/notes_selftest_smoke.py --qemu /ucrt64/bin/qemu-system-x86_64
python3 tools/textedit_selftest_smoke.py --qemu /ucrt64/bin/qemu-system-x86_64
python3 tools/paint_selftest_smoke.py --qemu /ucrt64/bin/qemu-system-x86_64
python3 tools/fileman_selftest_smoke.py --qemu /ucrt64/bin/qemu-system-x86_64
python3 tools/displayd_fileman_open_smoke.py --qemu /ucrt64/bin/qemu-system-x86_64
python3 tools/presentation_screens.py --qemu /ucrt64/bin/qemu-system-x86_64
```

## What The Harnesses Cover

- `a1466_emulator_smoke.py`: boots the USB image against the pinned custom QEMU
  A1466 LPSS model with i8042 and USB disabled; verifies the `8086:9cba` SPI1
  and `8086:9ce0` DMA identities, 64-bit BAR mapping, Broadwell private
  registers, and injected `SPI1`/`SPIT` ACPI markers; then types
  `echo spi-input-ok` over QMP and requires nonzero, error-free Apple SPI
  keyboard-report processing.

- `cli_smoke.py`: shell startup, PATH lookup, env/export/which, `$VAR` and `$?`
  expansion, POSIX-style parameter defaults/assignment/alternates/length/trims,
  `env NAME=value command`, child envp inheritance, unquoted `*`/`?` globbing, `test`/`[`,
  `&&`/`||`, core CLI tools, stdin/stdout/stderr redirection, multi-stage
  pipeline fd wiring through `cat | grep | tap`, pipeline output
  redirection/append, per-segment pipeline redirection including left-side
  stderr capture, `2>&1` into a pipe, and stdin override on a later segment,
  zero-byte redirect creation, stdin-aware text tools, source scripts plus
  non-interactive `sh script` and `sh -c`,
  command substitution, `$((expr))` arithmetic expansion, positional parameters,
  `$!`, shell functions/`return`,
  unmatched quote/block diagnostics, `set -e`, `read`, `alias`,
  `type`, `unset`, bare assignments, quoted assignment command substitution,
  `cd -` and directory validation,
  canonical relative paths using `.`/`..` against inherited `PWD`,
  `if`/`then`/`else`/`fi`, `sleep`/`date`/`touch`/`sync`/
  `basename`/`dirname`, `tail`, `tee`, `uname`, `hostname`, `uptime`,
  `for` loops, `/fat/etc/profile`, `PS1`, `find`, `du`, `df`, `sort`, `uniq`,
  `cut`, `xargs`, `seq`, `realpath`, `id`, `whoami`, `readlink -f`, `cmp`,
  `yes | head`, `install -D`, `diff -q/-u`, `tar -c/-t/-x` plus
  `tar --create/--list/--extract --file`,
  `gzip`/`gunzip` file and tarball round trips, simple unified `patch`,
  a small `make` install flow with `--file`, `--dry-run`, and `--always-make`,
  `sed`, `dd if=/dev/zero` generated files, default `TMPDIR`, `mktemp`, `mkdir -p`, recursive
  `cp`/`rm`, recursive copy destination creation, larger binary `cp` with
  `cmp -s` verification, copy/remove, clustered `rm -fRr`, multi-source
  `cp`/`mv` into directories, native file rename and directory destinations through `mv`,
  `/fat/share/help` topic files, `help -l`, `help <topic>`, `man <topic>`,
  `apropos <word>`, generated `/fat/share/examples`, login
  `/fat/etc/profile.d` snippets, `more --plain`, `-h`/`--help`
  usage output across the core CLI tools, `--` option termination for common
  file/text utilities,
  `grep -i/-n/-v/-c/-q` plus `--regexp`/`--ignore-case`/`--quiet`,
  regex matching, `--fixed-strings`, only-match output, and file listing modes,
  `wc -l/-c`, `head -1`/`tail -1`,
  `find -type`/`-print`, `ls -a/-la/-d/-1` and long option aliases,
  `sed -n`/`-e`/`p`/`d` plus `--quiet`/`--expression`, regex addresses,
  and regex substitutions with `&`/capture replacement expansion
  with simple addresses, `expr` arithmetic/string expressions,
  `printf`, `tr`, `while` loops, `case` pattern matching, compound-command
  tail chaining, command-local environment assignments, comments, script line
  continuations, simple here-docs, brace grouping, quoted empty and escaped-space
  arguments, `shift`, `break`/`continue`,
  `command -v`/`command -V` and alias bypass, `fg`/`bg`,
  `test -a`/`-o`/`!`/`-nt`/`-ef`, `test -s/-r/-w/-x`,
  `xargs -n`/`-r`/`--max-args`, long-option `cp`/`rm`/`mv`/`mkdir`/`install`/
  `tee`/`head`/`tail`/`wc`/`ln`, Ctrl-D/EOF shell exit,
  `tap` file splitting,
  foreground/background `fpdemo` userspace SSE checks, and the `posixdemo`
  compatibility-layer smoke app, including pathname `AF_UNIX` stream socket
  bind/listen/connect/accept transfer coverage and port-readiness checks for
  `limits.h`, `lstat`, `realpath`, `scandir`, and `alphasort`. The CLI harness
  also runs monitor `fsck /fat` after the shell exits to catch filesystem
  consistency regressions from the mutation path.
- `configure_smoke.py`: a compact configure/build-script probe harness covering
  long-option aliases for directory creation, install modes/directories, grep,
  sed, head/tail/wc, xargs batching, tee append, find, recursive copy/remove,
  tar create/list/extract, make dry-run/always-make, the unsupported symbolic
  link path, shell `set -e` same-line abort behavior with configure-friendly
  `&&`/`||`/`if`/`while` exemptions, forbidden-output checks, and a final
  monitor `fsck /fat`.
- `shell_edit_smoke.py`: interactive raw-mode shell editing over serial,
  including TAB completion, longest-common-prefix completion fill,
  Ctrl-A/Ctrl-E cursor movement, Ctrl-U/Ctrl-W kill operations, Ctrl-Y yank,
  mid-line insert, escape-sequence arrow navigation, and preserving an
  in-progress draft while browsing history. It also covers the `history`
  builtin, `HISTFILE`/`HISTSIZE`, explicit history save, script-path/line
  diagnostics for shell errors, and a final monitor `fsck /fat`.
- `dir_smoke.py`: nested directory creation, nested file write/read, file
  rename, non-empty `rmdir` rejection, empty directory removal, directory rename,
  and `fsck`.
- `process_smoke.py`: background process launch, process listing, exit status,
  `wait`, `jobs -l`, `%+` job references, foreground/background pipeline job
  control, `kill -0` probes, `%job` process-group kill, and Ctrl-C interruption
  of CPU-bound processes and pipelines with `status 130`.
- `process_lifetime_smoke.py`: disposable Q35 boot, four runs of the kernel
  `lifetimetest` command (512 sequential apps total), failed spawn, synchronous
  exec, orphaned descendants across `setsid`/exec/job groups, selected-lifetime
  drain and unrelated-process survival, 64 competing waiter pairs with exactly
  one successful reap per child, followed by the existing PTY fixture.
  `make test-process-lifetime` covers preparation/release races and stale owner
  tokens against the real kernel allocation paths. This does not accept native
  battery ownership or ordinary desktop startup.
- `process_pressure.py`: repeated foreground execs, multi-stage pipelines, many
  concurrent background sleeps, `jobs -l`, `wait`, and a final pipeline pass. It
  fails on process-table, scheduler-thread, pipe, or pipeline-spawn exhaustion
  markers, and it verifies that bare `wait` drains the test-created background
  sleeps from the process table.
- `thread_smoke.py`: launches `/fat/bin/threadstress`, which stresses explicit
  user-thread yields, pthread mutexes, condition variables, `pthread_once`,
  TLS keys, stack and mutex/condition attributes, timed condition waits,
  signal wakeups during futex-backed timed condition waits, repeated create/join
  slot reuse, detached-thread reaping, recursive/error-checking mutexes, shared
  heap allocation, shared regular-file fd writes, and recursive stdio stream
  locks under QEMU preemption.
- `dhcp_smoke.py`: e1000 path, DHCP address acquisition, starting `webd`, host
  HTTP request, and file update served by the web server.
- `dns_smoke.py`: DHCP DNS configuration, `net` status, DNS A-record
  resolution, `/fat/bin/host`, and clean resolver failure for a non-resolving
  name.
- `httpget_smoke.py`: DHCP, DNS-backed `getaddrinfo`, outbound TCP
  `connect`, HTTP request/response flow through `/fat/bin/httpget`, and clean
  process exit.
- `udp_smoke.py`: DHCP, userspace UDP socket open/send/receive, `poll`
  readiness, DNS-over-UDP response parsing through `/fat/bin/udpdns`, and
  bound local UDP echo through `/fat/bin/udpecho`.
- `netabi_smoke.py`: launches `/fat/bin/netabi`, which calls the raw network
  list/status/ARP syscalls with smaller versioned structs and verifies the
  kernel does not copy past the caller-declared size.
- `tcpstress_smoke.py`: launches `/fat/bin/tcpstress` behind QEMU host
  forwarding and drives three host clients through listener `dup`/close,
  accepted-connection `dup`/close, socket `fstat` metadata, `accept4`,
  name queries, reply writes, `shutdown`, and EOF handling.
- `tcp_ready_smoke.py`: launches `/fat/bin/tcpstress ready` and verifies
  listener readiness does not fire before an inbound client, repeated
  readiness stays visible until `accept4`, accepted streams report writable
  readiness, and readable readiness repeats once payload arrives.
- `sysabi_smoke.py`: launches `/fat/bin/sysabi`, which calls raw core
  structured syscalls (`stat`, `statfs`, process list, console/gfx info,
  graphics blit, GUI receive, and GUI surface create/blit/copy/destroy) with
  smaller versioned structs and canary checks.
- `uefi_usb_smoke.py`: boots `build/srvros-usb.img` through OVMF from a
  temporary copy, confirms the GPT/FAT32 Limine path reaches the kernel,
  verifies ACPI MCFG/PCI ECAM discovery, exercises QEMU xHCI command
  completion with No-op and Enable Slot, verifies USB HID connected root-port
  reset, confirms the USB keyboard and mouse are addressed/configured as HID
  boot devices, checks `dmesg`, and confirms that the GPT exFAT data partition
  mounts as `/fat`. The optional `--usb-type-text` plus `--usb-type-expect`
  hook sends QMP keyboard events through QEMU's USB keyboard path and can assert
  that the typed command reached the monitor while HID interrupt report counters
  advanced. The optional `--usb-mouse-move dx,dy` hook sends a QEMU mouse move
  through the USB mouse path and checks that mouse report counters advanced.
  `--usb-pointer tablet` swaps the pointer device to QEMU's absolute
  `usb-tablet` and sends QMP absolute pointer events instead of HMP relative
  moves.
  The optional `--usb-hub` topology puts both HID devices behind a QEMU USB hub
  and verifies hub detection, routed downstream HID enumeration, typed keyboard
  input, and pointer reports. `--diag-command hwdiag` runs the real-hardware
  diagnostic bundle instead of the shorter `bootinfo` command.
- `a1466_rehearsal.py`: boots the USB image through the same OVMF/q35/AHCI/xHCI
  path with a USB keyboard and absolute pointer, injects one QMP keyboard
  command to verify the USB input path, runs the A1466 first-boot diagnostic
  command set, launches `gui --smoke-autostart`, and writes the full capture to
  `build/a1466-rehearsal.log`. The harness treats QMP or serial disconnects as
  logged missing-marker failures instead of Python tracebacks, and records QEMU
  exit context for pre-kernel OVMF/USB handoff stalls.
- `libc_smoke.py`: launches `/fat/bin/libcprobe` and `/fat/bin/nodeprobe` to
  keep the focused libc/POSIX readiness slice fast and visible. It covers
  string helpers (`mempcpy`, `stpncpy`, `strndup`, `strerror_r`), line-oriented
  stdio (`getline`, `getdelim`, unlocked stdio wrappers), formatted output,
  `sscanf`, numeric conversion, C-locale helpers, temp files, process-local
  environment variables, UTC time formatting, and wide-character
  classification/formatting. `make libc-audit` complements it by comparing
  libc header declarations against `libsrvros.a` exports.
- `node_unresolved_audit.py`: buckets the current Node srvros link replay from
  `build/node-srvros-link-probe/unresolved-symbols.txt` into host libstdc++,
  small runtime shims, libc++, V8 provider, and other symbols. It also ranks
  referrer objects, writes priority-preserving compile lists, and infers common
  V8 provider objects including generated Torque sources. It is a report tool
  rather than a QEMU harness.
- `make test-node-cli` runs the [Linux CLI checks](node-port.md#linux-cli-bootstrap)
  on a freshly staged disk. The smoke waits for the monitor exit receipt for
  the launched PID. The pre-V8 CLI cannot run application smokes.
- `make check-node-v8` builds the [V8 toolsets](node-port.md#linux-v8-cross-build-m2),
  checks archive contents and dependency paths, and links a standalone SDK
  consumer. `make test-node-v8` runs the [standalone V8 checks](node-port.md#standalone-v8-in-qemu-m3)
  in one Q35 guest. Require both isolates to pass in order, a syntax error
  and a thrown error to exit 1, and the final expression to print `SRVROS`
  and exit 0. See the [probe limitations](node-port.md#verification-and-limits).
- `make -j1 audit-node NODE_APP_FLAGS="--kvm --timeout 120"` records the
  [M62 upstream sample and performance probes](node-audit.md). Use
  [`--suite platform`](node-platform.md) for the 36 additional upstream files
  and checks of link timestamps and bind semantics. For [M62.3](node-ipv6.md)
  use `--suite identity` to run as UID 1001 or `--suite ipv6` for six socket cases.
  The [M62.10 network suite](node-discovery.md) expands `--suite network`
  to 70 files and covers prefix delegation, PIM bootstrap and Node clusters.
  The [M62.11 process suite](node-subnets.md) adds 20 files under UID 1001.
  Use `--suite process --cat build/userspace/cat.elf` with the guest shell,
  echo, ls and pwd helpers. The same guide covers multi-subnet and PIM checks.
  [M62.12](node-jobs.md) includes a PTY and a non-root Node job probe in
  `process` and `all`. Run `--suite jobs` to isolate those two probes.
  [M62.13](node-terminal.md) adds `--suite files` with 20 non-root tests.
  Use `--timeout 360` for the 2 GiB file and the full suite.
  See [M62.9](node-sparse-routing.md) for DHCPv6, runtime routes and static-RP PIM-SM.
  See [M62.8](node-routing-control.md) for DHCPv4 and querier election. Both network
  groups run as UID 1001. Run
  `python3 tools/node_ipv6.py --kvm` separately to check Ethernet discovery,
  address conflicts, source filtering, group reports and routing. Use
  [`--suite scheduling`](node-scheduling.md) for CPU contention and TCP
  listener checks, or `--suite parallel`, `--suite limits` or `--suite bench` for individual
  groups. See the audit for the minimal-image exclusions and comparison mode.
- `make test-node-runtime` boots a disposable Q35 guest with the
  [integrated Node disk](node-port.md#integrated-node-runtime-m4). It checks
  version reporting, arithmetic, an uncaught exception, module loading,
  microtask order, immediates, timers, asynchronous file stat and shutdown.
  Four concurrent JavaScript workers read their source, round-trip it
  through gzip and wait for release before exiting with status zero.
- `make -j2 test-dynamic-link DL_FLAGS=--kvm` checks the
  [SDK loader](dynamic-linking.md) in a disposable Q35 guest.
  `make -j2 test-node-dynamic NODE_APP_FLAGS=--kvm` includes those
  checks, loads two native addons in Node and verifies persisted invoices
  over two boots and with Linux SQLite. Both tests run offline.
- `make -j1 test-node-silver NODE_APP_FLAGS="--kvm --chromium /path/to/chrome"`
  runs [Srvr Code in Silver](node-port.md#silver-desktop-and-project-tabs-m38).
  It exercises the [M39 tools](node-port.md#integrated-terminal-npm-and-workspace-search-m39),
  opens a third document from search and the tree, switches tabs with
  unsaved edits, runs both builds and React lint from the npm picker,
  and checks the production previews after reboot.
  New editor disks need Linux Node and npm for the locked web service bundle.
  Add `--web` to `NODE_APP_FLAGS` for the
  [M41 web workspace](node-port.md#web-language-support-in-srvr-code-m41).
  This checks HTML, CSS, JSON and Vue diagnostics, undo and hover, HTML
  completion and three Vite servers. Include `--chromium` for Vue hot
  updates and the React and TypeScript browser checks. Add `--compact`
  on a new disk for the 1,152 MiB run without Oxlint.
  Run `python3 tools/node_code_web.py` followed by
  `node --test tools/test_node_code_web.mjs` to test the bundle on Linux.
  For [M42 executable sharing](node-port.md#sharing-executable-pages-in-srvros-m42),
  use `--web --shared-exec --chromium /path/to/chrome` in `NODE_APP_FLAGS`
  to test the full editor in 1,152 MiB. Run `make test-process-loader`
  for page ownership and rollback. With the Node images built, run
  `python3 tools/node_exec_memory.py --kvm --kernel-iso build/node-linux/virtio.iso`
  for a two-process physical memory and reclamation check.
  Use `--node-debug` for the [M43 server debugger](node-port.md#server-debugging-in-srvr-code-m43).
  It checks breakpoints, object expansion, stepping and HTTP totals in
  guest JavaScript and TypeScript servers with both language servers active.
  The same run exercises [M44](node-port.md#worker-debugging-remote-attachment-and-typescript-projects-m44)
  with an inherited tsconfig, worker switching, a worker breakpoint and
  a separate Linux Node report process. It verifies the report after detach.
  [M45](node-port.md#project-references-workspaces-and-remote-sources-m45)
  extends this run with a guest npm workspace install, TypeScript reference
  builds, cross-package stepping and a remote-only JavaScript file.
  [M46](node-port.md#incremental-builds-watch-debugging-and-remote-maps-m46)
  checks incremental emit counts, watch restarts and remote TypeScript
  breakpoints using a map served by the Linux test host. The automated
  test intentionally saves two edits on the disposable workspace.
  [M47](node-port.md#conditional-breakpoints-logpoints-and-evaluation-m47)
  checks logpoints and conditional stops in both linked packages and
  evaluates expressions in local, worker and remote frames.
  [M48](node-port.md#persistent-breakpoints-watches-and-exception-stops-m48)
  relaunches Silver on the same disk and verifies saved points, live
  watches, a caught TypeScript exception and an uncaught JavaScript error.
  [M49](node-port.md#breakpoint-management-hit-counts-and-relocation-m49)
  checks the breakpoint manager, hit thresholds and relocation across
  inserted lines in both packages during watch restarts.
  [M50](node-port.md#external-edits-and-logpoint-counts-m50)
  runs a separate guest Node writer from the terminal to verify atomic
  replacement, in-place edits, relocated logpoints and dirty-tab conflicts.
  [M51](node-port.md#side-by-side-comparison-and-three-way-merge-m51)
  reviews independent and conflicting edits, undo and redo, restart
  results and breakpoint positions after three-way merges.
  Use `--git` separately for [M52](node-port.md#git-staging-commits-and-merge-resolution-m52).
  The guest resolves a real Git conflict, stages, unstages and commits files
  and runs the edited packages. Linux Git verifies both commits and the index.
  [M53](node-port.md#git-branches-remotes-and-partial-staging-m53) extends
  this test with local branch management, hunk staging and verified HTTPS
  push, fetch and pull against a temporary server. It needs Git and OpenSSL.
  [M54](node-port.md#divergent-branch-merges-and-abort-m54) creates, aborts
  and repeats the divergent merge in Silver before conflict resolution.
  [M55](node-port.md#stashes-commit-history-and-file-history-m55) exercises
  stash management, restoration of partially staged files, commit history
  and file history in the same guest run.
  [M56–M58](node-port.md#branch-graph-and-commit-editing-m56) add graph
  navigation, cherry-pick conflict resolution, revert, amend, squash and
  authenticated HTTPS branch publication. The guest needs the current
  VirtIO block driver for a third, read-only credential disk.
  Run `node --test tools/test_node_code_git.mjs` for host Git coverage,
  including rebase conflict recovery. The tests compile the sequence helper
  with the host C compiler.
  Use `--debug-edit` for the separate [M59 debugger test](node-port.md#editing-paused-programs-in-srvr-code-m59).
  It checks stack navigation, variable edits, exception inspection and
  breakpoint groups in a TypeScript order calculation and a Node HTTP service.
  Use `--debug-objects` for [M60](node-port.md#nested-objects-and-expression-edits-m60)
  to edit a binding and a nested array element's property using expressions
  and verify the resulting order total and live HTTP response.
  Use `--debug-console` for [M61](node-port.md#interactive-debug-console-m61)
  to verify local and nested completion, expression history across a step,
  error recovery and live results after a field edit in both workspaces.
  Add `--debug` to `NODE_APP_FLAGS` to run the separate
  [M40 browser debugger test](node-port.md#browser-debugging-in-srvr-code-m40).
  It checks source breakpoints, stepping, variable values and resumed
  browser updates in the two Vite projects.
  `node --test tools/test_node_code.mjs` checks tree navigation, search,
  tab and result hit testing, script discovery, PTY frames and debugging on Linux.
- `make -j1 test-node-code NODE_APP_FLAGS="--kvm --chromium /path/to/chrome"`
  runs the [M37 graphical editor](node-port.md#graphical-code-editor-m37).
  QEMU drives the native GUI, checks TypeScript completion and an Oxlint
  fix, saves two source files and tests Vite. Use `--interactive` with
  a new `--workspace` path for a GTK session instead of scripted input.
- `make -j1 test-node-editor NODE_APP_FLAGS=--kvm` runs the
  [M36 editor suite](node-port.md#editor-extensions-m36). It requires
  public npm access and exercises both TypeScript plugin protocols,
  automatic type acquisition and Oxlint quick fixes over stdio.
- `make -j1 test-node-incremental NODE_APP_FLAGS="--kvm --chromium /path/to/chrome"`
  runs the [M35 suite](node-port.md#incremental-development-m35). It
  checks compiler watch and project references, stdio language service
  requests, type-aware Oxlint, Vite reload and React Fast Refresh.
  Without Chromium it checks the guest edits and transformed HTTP output.
- `make -j1 test-node-typescript NODE_APP_FLAGS=--kvm` runs the
  [M34 suite](node-port.md#native-typescript-7-and-oxlint-m34). It checks
  real compiler and linter diagnostics, fresh vanilla-ts and react-ts
  workspaces, development servers, production builds and previews.
- `make -j2 test-node-rolldown NODE_APP_FLAGS=--kvm` creates fresh Vite 8
  applications and checks the native Rolldown and Lightning CSS packages,
  development servers, builds and previews. See [M33](node-port.md#vite-8-with-native-rolldown-m33)
  for the public registry, Linux toolchains and Chromium options.
- `make -j2 test-node-fresh NODE_APP_FLAGS=--kvm` resolves the generated
  TypeScript and React projects from their manifests through public npm,
  checks the new lockfile and exercises Vite and native npm aliases.
  See [M32](node-port.md#fresh-frontend-dependency-resolution-m32).
- `make -j2 test-node-frontend-registry NODE_APP_FLAGS=--kvm` installs the
  TypeScript and React projects over HTTPS with empty caches. It checks
  registry downloads, native packages, production builds, servers and
  an independent install without a lockfile. See the [M31 guide](node-port.md#direct-npm-installs-for-frontend-projects-m31)
  for browser, disk and toolchain options.
- `make -j2 test-node-react NODE_APP_FLAGS=--kvm` runs generated
  TypeScript and React projects on Vite with native Rollup and esbuild.
  Allow 2048 MiB guest RAM, registry access and the Linux toolchains
  described in [M30](node-port.md#native-rollup-react-and-typescript-m30).
  Add `--chromium /path/to/chrome` for interactive counter checks.
- `make -j2 test-node-vite NODE_APP_FLAGS=--kvm` checks large Node
  buffers, V8 heap limits, both esbuild services, Vue dependency
  optimization and development and production HTTP responses. It uses
  1792 MiB RAM, e2fsprogs, Python 3.11+, the Go module proxy and npm
  registry. Add `--chromium /path/to/chrome` for browser checks.
  See [M29](node-port.md#native-esbuild-and-vite-workflows-m29).
- `make -j2 test-node-frontend NODE_APP_FLAGS=--kvm` exercises full
  ICU, WebAssembly, the npm registry and locked dependency installation.
  A second boot checks both Vite servers over HTTP and edits and restores
  sources. Add `--chromium /path/to/chrome` to `NODE_APP_FLAGS` to
  verify rendering, clicks, reload and Vue hot updates with a matching
  ChromeDriver. Requires e2fsprogs and access to registry.npmjs.org.
  See [M28](node-port.md#internationalization-and-frontend-development-m28).
- `make -j2 test-node-scaffold NODE_APP_FLAGS=--kvm` drives readline,
  npm init, npx install confirmation and Vite's selection menus on the
  serial console. It downloads create-vite and create-vue, remounts
  the ext2 workspace and runs npm test on the generated projects.
  Requires e2fsprogs and access to registry.npmjs.org.
  See [M27](node-port.md#interactive-project-creation-m27).
- `make -j2 test-node-npm-exec NODE_APP_FLAGS=--kvm` boots disposable
  disks with Q35 and 1536 MiB RAM. It installs semver globally and runs
  JSON5 with npx from the public npm registry. A second boot with no
  NIC checks offline reuse, npm exec, global command lookup and removal.
  Requires e2fsprogs. See the [disk layout and commands](node-port.md#npm-exec-npx-and-global-packages-m26).
- `make -j2 test-node-shebang NODE_APP_FLAGS=--kvm` runs the extended
  `test-node-workspaces` target. It checks the [loader](../tools/shebang.c),
  [links](../tools/links.c), two local npm workspaces, lifecycle hooks and
  the bundled semver CLI offline. Requires e2fsprogs and a VirtIO-enabled
  guest. The harness creates disposable exFAT and ext2 disks, remounts the
  workspace, then runs Linux e2fsck and debugfs. See
  [M25](node-port.md#shebangs-and-npm-lifecycle-scripts-m25).
- `make -j2 test-node-inotify NODE_APP_FLAGS=--kvm` exercises the
  [Linux API](../tools/inotify.c), Chokidar and readdirp over a 512-store
  tree, and an SDK-linked native Node addon. The first run fetches two
  integrity-pinned public npm archives. See [M23](node-port.md#linux-inotify-and-large-directory-trees-m23).
- `make -j2 test-node-watch NODE_APP_FLAGS=--kvm` runs the
  [SDK probe](../tools/watch.c), file and directory compatibility tests
  and a two-process Node order importer. Linux checks the saved report
  after QEMU exits. See [M22](node-port.md#native-filesystem-notifications-m22).
- `make -j2 test-node-events NODE_APP_FLAGS=--kvm` verifies 96
  concurrent HTTP clients, async positional reads and gzip responses.
  It also runs the [event and file queue probe](../tools/events.c).
  See [M21](node-port.md#event-delivery-and-asynchronous-io-m21)
  to measure idle CPU against a saved M20 build.
- `make -j2 test-node-memory NODE_APP_FLAGS=--kvm` runs the
  [private memory probe](../tools/anonymous.c) and two Node processes
  on a disposable VirtIO disk. Linux verifies the SQLite rows and gzip
  report. See [M20](node-port.md#private-memory-and-guarded-stacks-m20)
  for a paired run with a previous kernel and Node binary.
- `make -j2 test-cxx-dynamic DL_FLAGS=--kvm` covers startup-linked
  and runtime-loaded C++ libraries. `make -j2 test-node-exceptions
  NODE_APP_FLAGS=--kvm` includes both probes and the
  [native pricing application](node-port.md#c-exceptions-and-dynamic-tls-m19)
  on a disposable 1 GiB guest. It checks concurrent workers, two HTTP
  error responses and a successful commit with Linux SQLite readback.
- `make test-node-apps` exercises the [mirror and journal](node-port.md#node-applications-m5)
  with local DNS and TCP fixtures and an HTTP forward bound to host loopback.
  The harness checks the responses, PID-specific statuses and the contents
  of the disposable disk after QEMU shuts down. Run this separately from
  other VM harnesses.
- `make test-node-tls` runs the [HTTPS applications](node-port.md#openssl-https-and-npm-m6)
  with ephemeral local certificates and the pinned npm tree. It checks both
  TLS directions, certificate failures, package integrity, the offline CLI
  and startup without entropy. Install the host OpenSSL CLI. Run separately
  from other QEMU tests. Pass `NODE_APP_FLAGS=--kvm` for KVM acceleration.
- `make test-node-npm` runs the [npm application](node-port.md#public-registry-and-native-addons-m7)
  from an empty guest package cache with a 1 GiB VirtIO guest.
  Allow QEMU DNS and HTTPS access to
  registry.npmjs.org. It runs lifecycle scripts, loads a cross-built C
  addon and checks the lockfile and report after shutdown. Run separately
  from the other QEMU suites. Pass `NODE_APP_FLAGS=--kvm` for acceleration.
- `make test-node-gyp` runs [guest compilation](node-port.md#building-addons-in-srvros-m8)
  with 1,280 MiB, virtio-rng and a fresh exFAT copy. The host fetches
  the pinned TinyCC archive once. Allow guest registry access. Run
  separately with `NODE_APP_FLAGS=--kvm` for acceleration. The optional
  host parser check is `node ports/srvros/node/linux/runtime/gyp/test.js`.
- `make -j2 test-node-cxx NODE_APP_FLAGS=--kvm` runs the
  [C++ addon test](node-port.md#c-native-addons-in-srvros-m9) in a
  separate Q35 VM with 1,536 MiB. Install g++-15, static GNU runtime
  archives, objcopy and dpkg-deb alongside the M8 tools. The build
  downloads pinned Debian LLVM archives. The guest requires access to
  the public npm registry. The test checks the native build, CSV report,
  HTTP responses and exFAT files after shutdown.
- `make -j2 test-node-registry NODE_APP_FLAGS=--kvm` runs the
  [registry addon test](node-port.md#registry-addons-m10) with the M9
  toolchain, a fresh 384 MiB disk and 1,792 MiB of guest RAM. Run it
  separately with outbound guest DNS and HTTPS. It checks all seven
  npm tarball transfers, two native builds, a MessagePack recorder,
  HTTP requests and file contents after shutdown. The lockfile and
  package sources must match the pinned inputs.
- `make -j2 test-node-sqlite NODE_APP_FLAGS=--kvm` runs the
  [stock ledger](node-port.md#native-sqlite-and-larger-addons-m11) offline
  on three successive Q35 boots with 1,536 MiB each. It uses the M9
  build tools and Python's SQLite deserialization and zlib support.
  Test data stays on one disposable exFAT copy. Each boot includes
  an independent host check of the database after the VM exits.
- `make -j2 test-node-better-sqlite3 NODE_APP_FLAGS=--kvm` runs the
  [orders workload](node-port.md#public-better-sqlite3-m12) on three
  successive boots of one disposable disk. Use the M9 tools, M11
  Python SQLite prerequisites, 1,792 MiB guest RAM and outbound DNS
  and HTTPS. The first boot installs packages from the public registry
  and builds the driver. The remaining boots test HTTP and read-only access.
- `make -j2 test-node-wal-host` checks multiple SQLite connections,
  threaded and multi-process contention and abrupt exit on Linux. Run
  `make -j2 test-node-wal NODE_APP_FLAGS=--kvm` for [WAL and hot journal
  recovery](node-port.md#shared-file-mappings-and-multiple-node-processes-m14).
  The offline fixture uses 1536 MiB for two Node processes, 768 MiB for
  each recovery guest and Python with SQLite
  3.37 or newer. It forcibly kills the first VM after syncing two open
  transactions. It operates only on a disposable copy of the test disk.
- `make -j2 test-vmm-file-pages` checks that a first file access under
  a process root preserves exact kernel PML4 equality and that a real
  writable-bit change still fails validation. It also checks growable file backing, failure
  rollback and supervisor page-table sharing on the host. Run
  `make -j2 test-node-large-wal NODE_APP_FLAGS=--kvm` for the
  [large SQLite archive](node-port.md#growing-shared-files-and-large-wal-workloads-m15).
  The offline test uses a disposable 256 MiB disk and up to 2 GiB
  of guest RAM. It requires Python SQLite 3.37 or newer.
- `make -j2 test-node-cached-wal NODE_APP_FLAGS=--kvm` runs the
  [warehouse service](node-port.md#bounded-file-io-and-page-caching-m16).
  Both boots use a 1 GiB guest and a disposable 3 GiB VirtIO disk.
  Allow 7 GiB of host workspace for the image and independent SQLite
  checks. Run `make -j2 test-process-output test-syscall-io test-posix-heap`
  for cache, scheduler admission and allocator coverage. Run
  `make -j2 test-exfat-stream` for fragmented ranges and stream regressions.
- `make -j2 test-node-mapped-wal NODE_APP_FLAGS=--kvm` runs the
  [mapped warehouse](node-port.md#demand-paged-shared-file-mappings-m17)
  with the same disk, RAM and host requirements. It requires SQLite
  mapped fetches in both processes, writable eviction across fork,
  a full WAL mapping and a cold read-only scan. Use the current bundled
  SQLite library and VFS. Run `make -j2 test-user-fault test-process-output
  test-process-private-lifecycle test-node-wal-host` for host coverage.
- Historically, `node_runtime_smoke.py` booted QEMU with the full runtime image
  produced by `make node-runtime-image`, ran `/fat/bin/node --version`, and
  treated `v24.16.0` plus a clean process exit as the current executable Node
  milestone. It also supports alternate `--program` probes such as
  `/fat/bin/cxxprobe` and `/fat/bin/cxxstlprobe`, `--eval`, `--script-text`,
  repeated `--node-arg`, repeated `--expect`, and `--allow-boundary`.
  `--script-text` now injects `/fat/bin/node-smoke.js` into a temporary runtime
  image before boot, which keeps larger Node filesystem and module-loading
  probes out of the interactive monitor input path. QEMU defaults to
  `--display none` and uses hidden Windows process startup flags so repeated
  smoke runs do not open visible emulator windows. Expected-output matching is
  scoped to the captured runtime text after `run: entering`, avoiding false
  positives from the monitor echoing a typed command. Current Node runtime
  probes also cover real `setTimeout()` dispatch, numeric IPv4 outbound TCP
  connect completion through `--net`, `dns.lookup('example.com')`, and
  hostname-backed `net.createConnection({ host: 'example.com' })` connect
  completion. Stream smoke coverage now includes explicit outbound
  `socket.write()` receiving HTTP response data from `example.com`, plus a
  host-forwarded `net.createServer()` replying with `socket.end('node-ok')`.
  The generated runtime image also includes `/fat/bin/node-http-demo.js`, a
  Node `http.createServer()` static file demo for `/fat/www`; the QEMU
  host-forward smoke keeps one server alive and repeats `/`, `/hello.html`,
  and `/status.txt`. Run the full route set with
  `python tools/node_http_demo_smoke.py --skip-build` after rebuilding the Node
  runtime image; use `--rounds 4` for the current short repeated-route pass.
  The smoke uses Node `--jitless` by default while srvros V8
  compiler-tier support matures. `node_express_demo_smoke.py` builds and boots
  the `ports/node/express-jwt-sqlite-demo` app, then verifies the async API
  path for health, POST JSON `jsonwebtoken` HS256 token generation, POST JSON local
  DB-backed user creation, user listing, and bearer-token validation over QEMU
  host forwarding. It accepts `--rounds` to repeat that route set against one
  guest server; the milestone closeout used 4 rounds. The app installs real Express and `jsonwebtoken` host
  dependencies, while the srvros runtime bundle uses Node's `http.createServer()`
  with a small dependency-light router and the srvros `crypto` shim for HMAC
  until full OpenSSL and npm/native-addon loading are available. Public
  `node:sqlite` is available through the srvros JavaScript shim; this smoke
  asserts `/health` reports `db: "node:sqlite"`. SQLite-native Node objects can
  compile/link through the srvros bridge, but the default runtime keeps
  `HAVE_SQLITE=0` because the native sqlite-enabled dispatch profile currently
  faults in V8 while defining the module object.
  `node_sqlite_shim_smoke.py` is the focused storage smoke for the transitional
  shim; it runs two Node processes against the same exFAT image and verifies
  named bindings, `WHERE`, `ORDER BY`, `COUNT(*) AS alias`, delete filtering,
  and persistence across process restart. `node_app_suite_smoke.py` is the
  broader application smoke for stable Node app behavior: synchronous `fs`,
  timers, `path`, `url`, `querystring`, `events`, the srvros `crypto` HMAC shim,
  srvros `fs/promises` read/write/mkdir/readdir/stat/FileHandle behavior, and
  file stream read/write plus `pipeline()` copy behavior. It also covers
  `fs.opendir`, `fs.opendirSync`, `fs.promises.opendir`,
  `require('fs/promises').opendir`, async directory iteration, and
  `readdirSync({ withFileTypes: true })` Dirent checks. It also verifies
  recursive `mkdirSync`, polling-backed `fs.watchFile`/`fs.unwatchFile`,
  `fs.watch`, and `fs.promises.watch`, plus a bundled package app using
  `accepts`, `cookie`, `mime-types`, and `qs`. SQLite coverage includes
  `UPDATE`, `LIMIT`, named bindings, positional bindings, counts, and filtered
  deletes. General projected-column aliases remain a known follow-up rather
  than passing coverage.
  The current DNS path is a srvros bring-up bridge; `dns.lookup()` and numeric
  `dns.lookupService()` are covered, while async resolver durability remains a
  libuv/threadpool follow-up.
- `/fat/bin/tlsprobe`: small manual runtime probe for static ELF TLS. It uses
  `__thread` storage, verifies the kernel-loaded `PT_TLS` template is writable
  through the thread pointer, and is useful before trying larger Node/V8-linked
  images.
- TCP socket coverage is split across `httpget_smoke.py` for outbound
  DNS/connect/send/recv, `web_smoke.py` and `dhcp_smoke.py` for inbound
  listener/accept/read/write/close, and `ports_smoke.py` for socket option,
  name-query, shutdown compatibility checks, `tcpstress_smoke.py` for
  descriptor lifetime and close-order pressure, and `tcp_ready_smoke.py` for
  readiness edge semantics. `web_smoke.py` also requests a
  multi-kilobyte static file to exercise segmented TCP writes and ACK-retired
  transmit history under bounded send backpressure, peer receive-window limits,
  dynamic receive-window advertisements, zero-window persist support, and
  guest-side closed-port TCP RST behavior through QEMU host forwarding.
  `httpget_smoke.py` covers outbound DNS/connect/send/recv with the newer
  socket error propagation in place. `/fat/bin/netcheck` also verifies
  `TCP_NODELAY`, nonblocking TCP connect completion through `poll`, and
  `getsockopt(SO_ERROR)` clearing before a short HTTP request, then uses
  TCP `MSG_PEEK` to confirm stream data can be inspected before normal reads.
- `uv_smoke.py`: shell launch of `/fat/bin/uvdemo` for the srvros `uv.h`
  compatibility shim, covering timer/file operations, mkdir/rename/rmdir,
  `uv_async_t`, pthread-backed `uv_queue_work`, pipe-backed `uv_poll_t`
  readability, plus a host-forwarded TCP listener that accepts two clients,
  applies accepted-stream `TCP_NODELAY`/keepalive options, reads requests,
  writes responses, and closes the listener without dropping accepted streams.
  It also runs a guest-outbound TCP client against a host
  service to verify nonblocking connect completion, deferred write callbacks,
  write-queue byte accounting, queued `uv_shutdown`, and response reads.
- `libuv_smoke.py`: shell launch of `/fat/bin/libuvdemo`, the upstream libuv
  staging harness. It validates the currently mapped adapter subset before
  deeper upstream backend replacement: timer dispatch, filesystem requests
  including stat/lstat/fstat/access/realpath/scandir, sync/truncate/sendfile/
  time updates with stat-visible metadata, `uv_fs_poll` change detection, and
  queued fs callbacks, platform
  helpers for cwd/chdir, env/environ, title, home/tmp paths, passwd/group,
  uname, uptime, resource, CPU/interface info, exact kernel-reported exe path,
  pid/ppid, hrtime, memory, and syscall-backed random, prepare/check/idle loop phases,
  async notification, reusable-pool queued work, `uv_cancel` for queued work/fs
  requests, pipe-backed fd polling including multi-handle readiness,
  TCP option helpers, handle ref/unref/walk/fileno helpers,
  thread/synchronization wrappers, queued `uv_getaddrinfo` callbacks, TTY
  handle/window-size/write helpers, and SIGINT/SIGTERM self-signal callback
  delivery through `uv_run`.
  It also verifies `uv_pipe`, `uv_pipe_t`, `uv_socketpair`, and `uv_spawn` by
  writing through a libuv pipe stream, binding/connecting a pathname
  `uv_pipe_t`, sending a pending pipe handle with `uv_write2` and accepting it
  through `uv_accept`, queueing multiple pending pipe handles, repeating handle
  transfer across a spawned child process over a `UV_CREATE_PIPE` IPC channel,
  transferring a TCP listener handle with `uv_write2` and confirming
  `UV_TCP` pending-handle typing after the sender closes its original
  listener fd, checking socketpair polling/handle classification, exercising
  socketpair `sendmsg`/`recvmsg` scatter/gather
  transfers and `SCM_RIGHTS` fd passing, feeding a child `cat` process over stdin, reading child
  stdout through a libuv pipe stream, launching a cwd-scoped child `pwd`,
  exercising inherited-fd stdin, inherited-stream stdin/stdout/stderr, short
  process-only exit loops, and a duplex child stdio pipe. The process section
  also covers
  pre-side-effect spawn validation, failed-spawn loop cleanup, unsupported
  process flags, bad stdio source combinations, missing executables, and bad
  cwd.
- `ports_smoke.py`: shell launch of `/fat/bin/zlibdemo`, `/fat/bin/jsondemo`,
  `/fat/bin/inidemo`, `/fat/bin/linedemo`, `/fat/bin/sqlitedemo`,
  `/fat/bin/nodeprobe`, `/fat/bin/ttydemo`, `/fat/bin/posixdemo`, and
  `/fat/bin/ed`; zlib
  compress/decompress, cJSON parse/print/roundtrip, inih string/file parsing,
  linenoise history save/load coverage, SQLite create/insert/query/reopen on
  exFAT through the srvros VFS, termios raw-mode/restore/window-size/duplicated
  TTY fd/`ENOTTY` checks, process-group/session libc wrappers, foreground TTY
  process-group queries, and libc/POSIX file checks including `fstat`,
  `dup`, shared regular-file offsets, writable-fd dup ownership, high-fd
  `select`, expanded `poll` entry capacity, `statvfs`, advisory
  `fcntl` byte-range locks with a
  spawned `/fat/bin/lockprobe` conflict check, `pipe`,
  expanded file/pipe fd capacity,
  nonblocking `fcntl`/`O_NONBLOCK`, `F_GETFD`/`F_SETFD` `FD_CLOEXEC`,
  `F_DUPFD`/`F_DUPFD_CLOEXEC`, `open(O_CREAT)` mode and `O_EXCL` behavior,
  `mkostemp`,
  `access`, `isatty`, `fsync`, `truncate`/`ftruncate`, `poll`/`select`
  readiness and hangup behavior,
  `w+`/`r+`/`a+` stdio update streams,
  anonymous and file-backed private `mmap`/`munmap`, `mprotect`/`PROT_NONE`,
  `msync`,
  `O_RDWR`, seek, malloc-on-`sbrk`, raw `sbrk`, `qsort`, `bsearch`,
  integer and floating conversion helpers, random numbers, process-local
  environment variables, `mempcpy`, `stpncpy`, `strndup`, `strerror_r`,
  `getline`, `pread`/`pwrite`, `uname`, `getopt`,
  `readv`/`writev`/`preadv`/`pwritev`, `sendmsg`/`recvmsg` with
  local-socketpair `SCM_RIGHTS`,
  libc `regex.h` compile/execute/error behavior including alternation,
  captures, and bounded repeats,
  scriptable `ed` line editing, regex address/substitution, and writeback
  verified with `cmp`,
  pthread create/join plus mutex/condition/once/TLS compatibility, `nanosleep`, `sysconf`,
  formatted-output width/precision/flag handling, stream buffering/`fflush`,
  EOF/error state, `scanf`/`sscanf` width, scanset, suppressed-assignment,
  character, `%n`, and EOF/match-failure behavior, `system()` shell execution,
  `popen`/`pclose`, standard-fd and non-stdio spawn `dup2`/`open`/`close`
  actions, dynamically grown non-stdio spawn action lists,
  `POSIX_SPAWN_SETPGROUP`, reset-id and signal-mask/default attr storage,
  libc `sigaction`, kernel-backed signal mask inheritance, pending-signal,
  targeted `sigwait`, blocked `SIGCHLD` child-exit notification behavior, and
  cooperative caught `SIGCHLD`/`SIGUSR1` handler dispatch, `sigsuspend`,
  `poll`/`waitpid`/sleep/pipe-read `EINTR`, `SA_RESTART` pipe-read retry,
  Unix-domain accept interruption, and burst child exit reaping,
  process-replacing `execve`,
  inherited fd and close-on-exec checks, exFAT
  binary file write/read/unlink, and
  post-run `fsck`.
- `lua_smoke.py`: shell launch of `/fat/bin/lua`, script loading from exFAT,
  integer arithmetic, formatted output through the Lua base library, pure-Lua
  `require`, Lua file IO, and post-run `fsck`.
- `posixutils_smoke.py`: shell launch of the shared POSIX utility applet under
  its installed names: `ln`, `sync`, external `test`/`[`, `cksum`, `sum`,
  `comm`, `paste`, `join`, `split`, `od`, `hexdump`, `strings`, `file`,
  `tty`, `stty`, `time`, `timeout`, `nohup`, and `nice`. It also confirms the
  generated exFAT image still has writable headroom after the applet aliases are
  installed.
- `service_smoke.py`: kernel-started `/init --system`, `/fat/var/log/init.log`,
  boot-owned `svscan` service startup, service dependency/health/max-log
  metadata, `service webd check-config`, `service webd check`,
  `service set`, `service unset`, intentionally broken config validation,
  `service disable`, stopped-service persistence, explicit `service reload`,
  `service enable`, direct `webd` kill followed by supervisor reaping/restart,
  and live `/fat/var/log/svscan.log` output.
- `web_smoke.py`: boot-owned `webd` startup, `service list`, `service log`,
  `service tail`, live `/fat/var/log/init.log`, `/fat/var/log/svscan.log`, and
  `/fat/var/log/webd.log` output, `netstat` listener visibility,
  `ifconfig` interface visibility, host HTTP fetch through QEMU user
  networking, nested CSS asset fetch, `Content-Length`, bodyless `HEAD`,
  404/405 responses, and a slow partial client while another request completes
  through the poll loop.
- `webd_soak.py`: repeated sequential host HTTP requests, a bounded concurrent
  client burst, an early client disconnect during a larger response, and a
  post-abort request to verify `webd` keeps serving static files. It also
  checks query-tolerant static paths, malformed request handling, the
  `/__status` endpoint, and `webd: stats` log lines for accepted, completed,
  failed, busy, idle, active-client, high-water, and byte counters.
- `service_soak.py`: repeated host-side HTTP GETs with interleaved
  `service webd check-config`, `service webd check`, `service status --all`,
  `netstat`, log tailing, `service restart --wait`, log rotation, and svscan
  event log inspection.
- `net_soak.py`: repeated host-side HTTP GETs against background `webd`,
  interleaved with guest-side `/fat/bin/netcheck`, `netstat`, `ifconfig`, and
  `arp`. `/fat/bin/netcheck` exercises DHCP/status, kernel DNS, ICMP ping,
  local UDP socket echo, and outbound TCP HTTP through `getaddrinfo`.
- `tcp_pressure.py`: opens more short host-forwarded HTTP connections than the
  fixed TCP table can keep in `TIME_WAIT`, then verifies `ifconfig` pressure
  counters, `netstat`, and guest-side `/fat/bin/netcheck` still behave.
- `udp_smoke.py`: DHCP setup, `ifconfig`, `route`, `ping`, and `arp`
  diagnostics, DNS-over-UDP, local UDP echo, and zero-length UDP datagram
  handling.
- `fs_stress.py`: repeated file create/read/copy/rename/remove, generated
  short-to-long and long-to-short rename entry updates, generated fill/delete
  fragmentation pressure, fragmented large-file copy/compare, plus fsck before
  and after with allocated-cluster leak checks.
- `fsck_corrupt.py`: mutates temporary exFAT image copies to verify `fsck /fat`
  reports leaked bitmap allocations and stale FAT entries on bitmap-free
  clusters.
- `gui_smoke.py`: legacy desktop/UI launch sanity and fatal exception
  detection.
- `displayd_smoke.py`: hidden-QEMU compositor seed smoke that verifies
  `/fat/bin/displayd --smoke-autostart` registers, draws its root backbuffer,
  launches `/fat/bin/surfacedemo`, `/fat/bin/gui2demo`, and `/fat/bin/notes`,
  maps all three v2 surface windows, routes configure events to the clients, and
  exits without a fatal exception. The smoke consumes serial output, so it still
  sees compositor markers while `displayd` mutes framebuffer console text during
  the visible GUI session. Its boot timeout and port selection now match the
  longer hardware-input probe path used during A1466 bring-up. Manual GUI checks
  should also cover the compositor-owned v2 frame controls: title-bar dragging,
  focus raise, minimize/restore, and close. For repaint investigations, launch
  `gui --damage-debug`; the compositor draws dirty-rectangle and cursor-refresh
  outlines directly over the presented framebuffer while leaving normal runs
  clean.
- `displayd_app_exit_smoke.py`: launches `/fat/bin/displayd --app-exit-smoke`,
  which starts the diagnostic `/fat/bin/guifail --exit` GUI client and verifies
  the compositor logs the client's real exit status in a visible notice instead
  of crashing or leaving stale window state behind.
- `displayd_console_owner_smoke.py`: launches
  `/fat/bin/displayd --owner-crash-smoke`, which exits immediately after
  claiming framebuffer-console ownership, then runs `/fat/bin/guifail
  --console-muted` to verify process exit released the framebuffer-console mute.
- `displayd_soak_smoke.py`: launches `/fat/bin/displayd --soak-smoke`, which
  repeatedly opens GUI2 clients and drives compositor-owned move, resize,
  minimize, taskbar restore, close, and lifecycle cleanup paths without QMP
  pointer timing.
- `displayd_frame_smoke.py`: hidden-QEMU/QMP frame-control smoke that launches
  `/fat/bin/gui --frame-smoke-autostart`, injects pointer moves/clicks through
  QMP, and verifies focus, minimize/restore, title-bar drag, compositor
  taskbar restore/focus, bottom-right resize with app surface recreation,
  close, app-side close handling, compositor-side client cleanup, relaunch
  after cleanup, a second resize after relaunch, on-screen Exit, client session
  shutdown, and clean compositor shutdown.
- `displayd_launcher_smoke.py`: hidden-QEMU/QMP dock-launcher smoke that runs
  `/fat/bin/gui --launcher-smoke`, deterministically launches every compositor
  dock app, verifies `/fat/bin/notes`, `/fat/bin/fileman`,
  `/fat/bin/textedit`, `/fat/bin/paint`,
  `/fat/bin/gui2demo`, `/fat/bin/surfacedemo`, and `/fat/bin/calc` launch as
  separate clients,
  checks duplicate Notes windows stagger inside the work area, and exits
  cleanly. The displayd/QMP smokes probe free local ports before launching QEMU
  to avoid transient Windows port collisions.
- `displayd_keyboard_smoke.py`: hidden-QEMU/QMP keyboard-navigation smoke that
  launches `/fat/bin/gui --frame-smoke-autostart`, focuses GUI2 Demo, sends
  Tab, Shift-Tab, printable keys, and Enter through QMP, and verifies shared
  GUI2 forward/reverse focus traversal plus focused button activation.
- `displayd_desktop_keyboard_smoke.py`: hidden-QEMU/QMP compositor keyboard
  smoke that launches `/fat/bin/gui --frame-smoke-autostart`, uses Shift-Tab to
  restore/focus a minimized taskbar client, uses Tab/Enter to launch GUI2 from
  the dock, and activates the visible Exit control from keyboard focus.
- `displayd_paint_smoke.py`: hidden-QEMU/QMP paint smoke that starts
  `/fat/bin/gui`, opens PAINT from the dock, verifies the compositor maps it,
  and checks `paint: configure`.
- `displayd_textedit_dialog_smoke.py`: hidden-QEMU/QMP shared file-dialog smoke
  that prepares files under `/fat/home`, starts
  `/fat/bin/gui --textedit-dialog-smoke`, lets `displayd` launch Text Edit with
  a known path, injects pointer and keyboard input through QMP, exercises Text
  Edit Save As and Open through the shared modal file dialog, closes the window,
  exits the compositor, and verifies the saved file content from the shell.
- `displayd_paint_dialog_smoke.py`: hidden-QEMU/QMP shared BMP file-dialog smoke
  that prepares `/fat/home`, starts `/fat/bin/gui --paint-dialog-smoke`, lets
  `displayd` launch Paint with a known BMP path, draws on the canvas through
  QMP, exercises Save As and Open through the shared modal file dialog, closes
  the window, exits the compositor, and verifies the saved BMP exists.
- `displayd_fileman_open_smoke.py`: hidden-QEMU/QMP File Manager open-with
  smoke that prepares an isolated `/fat/home/open-smoke` fixture directory,
  starts `/fat/bin/gui --fileman-open-smoke`, opens a text file through Text
  Edit, opens a BMP-named file through Paint, verifies unsupported file
  reporting, closes File Manager, and exits the compositor. The BMP leg verifies
  File Manager routing and Paint launch/mapping; valid BMP load/save
  round-tripping is covered by `displayd_paint_dialog_smoke.py` and
  `paint_selftest_smoke.py`.
- `paint_selftest_smoke.py`: hidden-QEMU Paint regression that runs
  `/fat/bin/paint --selftest`, verifies BMP encode/save/reload/decode pixel
  round-tripping under `/fat/home`, verifies GUI2 canvas viewport hit mapping,
  checks Paint zoom/pan/fit/status math, and checks the resulting exFAT image.
- `displayd_resolution_smoke.py`: hidden-QEMU resolution smoke that builds
  temporary Limine ISOs with framebuffer requests for 800x600, 1280x800,
  1440x900, and 1920x1080 by default, then verifies the kernel framebuffer line
  and `displayd` root backbuffer dimensions at each size.
- `presentation_screens.py`: hidden-QEMU presentation capture that boots the
  normal ISO/exFAT pair, captures the monitor console, shell prompt, empty
  `displayd` desktop, each dock app after launch, and an all-apps-open view.
  It writes PNGs and `contact-sheet.png` under `build/presentation-screens` and
  asserts that the empty desktop no longer contains the old diagnostic-card
  workspace treatment.
  The default Limine entry uses quiet framebuffer boot, so the monitor screenshot
  shows the clean boot-complete banner while serial and `dmesg` retain the full
  diagnostic stream. The Makefile shortcut is `make presentation-screens`.
- `notes_selftest_smoke.py`: hidden-QEMU notes regression that runs
    `/fat/bin/notes --selftest`, verifies create/list/rename/delete behavior for
    individual note files under `/fat/home/notes`, verifies case-insensitive
    find-next cursor movement, and checks the resulting exFAT image.
- `textedit_selftest_smoke.py`: hidden-QEMU Text Edit regression that runs
    `/fat/bin/textedit --selftest`, verifies save/load/rewrite cleanup behavior
    under `/fat/home`, verifies case-insensitive find-next cursor movement, and
    checks the resulting exFAT image. Text Edit's shared Open and Save As dialog
    path is covered end to end by `displayd_textedit_dialog_smoke.py`.
- `fileman_selftest_smoke.py`: hidden-QEMU File Manager regression that runs
    `/fat/bin/fileman --selftest`, verifies sorting, copy/move/delete, async
    recursive operations, fsck cleanliness, and open-with routing for text,
    BMP, and unsupported file types.
- Manual GUI checks should exercise Tab focus traversal through File Manager,
  Text Edit, Notes, Paint toolbar controls, and shared dialog controls.
  Shift-Tab is now translated through `displayd`; include reverse traversal in
  those checks. Also click an empty desktop area, then use Tab/Shift-Tab and
  Enter/Space to launch dock apps, restore taskbar entries, and activate Exit.

## DNS Test Domains

`tools/dns_smoke.py` currently expects these domains to resolve:

```text
p2.dev
pauldemers.com
montjoyplaces.com
linguicityworld.app
```

It also checks that a reserved invalid name fails cleanly:

```text
no-such-srvros.invalid
```

## Manual Web Server Check

Start QEMU:

```sh
make run-ahci-net
```

In srvros:

```text
srv> run /fat/bin/sh
/ $ service webd status
/ $ service list
/ $ service webd tail 8
/ $ service webd log
```

On the host:

```sh
curl http://127.0.0.1:8080/
curl http://127.0.0.1:8080/hello.html
curl http://127.0.0.1:8080/status.txt
```

## Manual Filesystem Check

```text
srv> run /fat/bin/sh
/ $ mkdir /fat/projects
/ $ write /fat/projects/readme.txt hello
/ $ mv /fat/projects/readme.txt /fat/projects/renamed.txt
/ $ cat /fat/projects/renamed.txt
/ $ rm /fat/projects/renamed.txt
/ $ rmdir /fat/projects
/ $ exit
srv> fsck /fat
```

## Notes

- The smoke tests use temporary copies of the exFAT disk image where mutation is
  expected.
- Most network tests use QEMU user networking and e1000. `usb_ecm_smoke.py`
  instead tests the USB CDC ECM provider with no PCI network adapter.
- A fatal exception line fails the harness unless it is the intentional boot-time
  breakpoint test.


## Device support checks

```sh
tools/host-env.sh make -j2 all test-core
tools/host-env.sh make test-acpi-namespace
tools/host-env.sh python3 tools/aml_probe_smoke.py
tools/host-env.sh python3 tools/audio_smoke.py
tools/host-env.sh python3 tools/audio_smoke.py --controller ich9-intel-hda --codec hda-duplex --soak-seconds 2400
tools/host-env.sh python3 tools/audio_settings_smoke.py
tools/host-env.sh python3 tools/usb_ecm_smoke.py --soak-seconds 1800
tools/host-env.sh python3 tools/desktop_system_smoke.py --network
tools/host-env.sh python3 tools/sysabi_smoke.py
python3 -m unittest discover -s tools -p test_capture_device_details.py
```

The audio harness validates captured PCM rather than claiming physical sound.
CPU sensor tests cover decoding and unavailable/stale UI states; QEMU does not
validate the laptop's thermal MSRs or SMC fan readings. SMC host tests cover the
read-only transport and its actual worker, including failure invalidation.
AML and SBS host tests do not establish live
EC ownership. All VM storage is disposable. The staged GRUB/EFI desktop check
should follow the build before installing a hardware candidate.


## Air7,2 read-only SSD in QEMU

Run `make test-storage` and `make smoke-air72-ssd` on Linux with
`mke2fs`, QEMU and a temporary filesystem supporting sparse files,
`SEEK_DATA` and `SEEK_HOLE`. The harness creates a disposable raw
image with the reference SSD's sector count and GPT boundaries. It
uses a synthetic ext4 UUID and synthetic documents. It accepts no
host device path. Only the alternate AHCI object in
`build/air72-ssd-vm/` admits the Q35 controller. The
ordinary kernel must ignore the surrogate.

The test checks console reads, write refusal, SMART, the desktop command,
Files paging and a linked document in Text. It exercises explicit close
and reboot. Refusal cases cover the model, backup GPT, UUID, superblock
checksum and a checksummed filesystem requiring journal recovery.
The image is writable to QEMU so unexpected writes can be detected.
Compare QMP counters from the first console prompt and hash sparse
extents before and after each boot. Serial logs are under
`build/review/air72-ssd-*.log`. The [physical Air7,2 run](machines/macbookair7-2-current.md#december-24-read-only-internal-ssd)
separately verified the Samsung controller, file reads and shutdown.

### Air7,2 Ubuntu writes in QEMU

Run `make smoke-air72-ssd-write` with the read-only prerequisites plus
`debugfs` and `e2fsck`. The synthetic Ubuntu partition includes 1,862
groups, over 4,096 entries, a private directory, a FIFO, a hard link and a
5 GiB sparse file. The test edits existing and new files in different
directories, runs ordinary `cp`, `cp -p`, `mv` and recursive `cp -a`, then
reboots and overwrites a preserved destination. Check inode identity,
numeric owners, private file modes and executable permissions offline.
Check QMP counters against
verified writes, require flushes and zero discards, run `e2fsck -fn`,
inspect bytes with `debugfs` and compare everything outside the partition.
A dirty journal flag and an inconsistent link count must each cause zero
writes or flushes. `make test-storage` injects short DMA, failed flush
and readback errors. `make smoke-air72-ssd-data-home` uses the Home
prerequisites below to open Files at `/internal` and exit without changing
the image.

For the caller and permission checks, `make test-file-change test-process-output`
covers the guarded operation and creation masks. The two-boot
`tools/local_isolation_smoke.py` test also runs the actual utilities as
a local user on a disposable installation. On Ubuntu, run the following
with the firmware paths exported. Keep the checkout unchanged between
the build and the test so the build manifest matches.

```sh
tools/host-env.sh make -j2 all build/userspace/test_local_isolation.elf
python3 tools/macos/build_manifest.py
python3 tools/local_isolation_smoke.py --ovmf "$OVMF_CODE" --ovmf-vars "$OVMF_VARS"
```

Expect a group-readable source to yield private copies under mask
`0077`. Explicit mode preservation retains group read access. Failed
ownership transfers and refused renames must leave existing files intact.
The [ext2 USB test](filesystem-drivers.md) covers cross-filesystem moves.

### Air7,2 Files write trial

Run `make smoke-air72-ssd-files` with the write and Home prerequisites.
The desktop drives Files via menu and key events in a private directory.
It accepts the default duplicate name, renames the duplicate to
`verified.txt` and opens the selected result in Text. Before accepting
each dialog, wait until Files disables the next menu action. Require a
newer menu revision with that action enabled after the folder refresh.
After reboot, require two independent inodes containing the original
36 bytes. The synthetic source must retain its inode, UID 1001, GID 1002
and mode `0600`. The renamed duplicate must be `root:root` with mode
`0600`. Require clean offline ext4 and USB checks and no changes outside
the partition. A second VM with a
pre-existing destination must refuse the trial without SSD writes.

For the matched Air7,2 only, build `make air72-home-wifi` and use
`python3 tools/hardware_boot.py stage --desktop-volume "$SRVROS_USB_UUID" --air-bcm4360-desktop-ssd-files`.
Rehearse the exact EFI release as below and run
`python3 tools/air72_ssd_home_smoke.py --release RELEASE` to repeat the
disposable tests with its token. The RAM archive carries both the writable
mount request and a fresh 16-character lowercase hex token in
`Home-ssd-files`. This enables general write access to the existing Ubuntu
partition. Back up important data and use AC power. From Ubuntu create
a new private `/home/paul/srvros-files-TOKEN` containing only `source.txt`
with `SrvrOS Files trial TOKEN` and one LF, substituting the exact token.
Use mode `0700` for the directory and `0600` for the source.
Record both inode numbers. Never reuse a directory or trial release.

For the additional ownership trial, append `--permissions` to the QEMU
rehearsal command. On Ubuntu add only `z-mode.txt` in that same new
directory, owned by the source user and group with mode `0751` and
exact contents `#!/bin/false\n# TOKEN\n` (LF for each `\n`). Record its
inode too. The file is copied as data and never executed. After Files
and Text exit, deskd tests the real `cp` utility under mask `0077`.
Expect six separate inodes including both fixtures, root-owned
`verified.txt` and `masked.txt` with modes `0600` and `0700`, and
user-owned `preserved.txt` and `replaced.txt` with modes `0751` and
`0600`. The latter starts as a preserved copy of the private source.
An ordinary overwrite must change its contents and retain its inode.
Require `desktop-ssd: permissions=PASS` after the guest readbacks.

Leave the desktop alone through the ownership scan and automatic return.
Require matching USB session and EFI receipts, successful Files operations,
a 36-byte Text read, a clean Home exit, verified writes, flushes and no
SSD errors. In Ubuntu verify the original inodes, ownership, modes,
readable file contents, absence of temporary files and consumption of
the one-shot selection. Check that an ordinary account is denied access
to private root-owned copies. Use the guest readbacks for those bytes.
Use the SSD hardware ID and partition UUID to identify the Ubuntu mount
again after reboot. Linux disk letters can change. Keep the combined
Home result separate from the storage evidence. A clean desktop exit
can precede completion of the Wi-Fi scan.

### Air7,2 Text save trial

Use the same Home write stage as the Files trial, with a new release
and token. Run the exact EFI rehearsal and
`python3 tools/air72_ssd_home_smoke.py --release RELEASE --text`.
This also runs a disposable collision case that must make no writes.
For this variant the new private directory must contain **only**
`text.txt`, owned by the same non-root user and group as the directory,
with one link, mode `0600` and contents `SrvrOS Text trial TOKEN`
followed by one LF. Record both inodes before reboot. The directory
must be mode `0700`. Never use a personal document.

Files opens the document twice. On the first open, Text appends
`edited` and LF and invokes Save with Ctrl-S. After readback the desktop closes
Text and waits for it to exit. A second Text process must open the
42-byte saved document, append `again` and LF, and save the result.
Require two successful Text reads, two successful writes,
`desktop-ssd: Text verified=2`, three clean child exits including Files,
the storage and recovery checks above, and the exact 48 bytes from
Ubuntu with the same inode, owner, group and permissions. Check the
SrvrOS file ID across both Text processes and the ext4 inode across
Ubuntu boots separately. The two systems assign different identifiers.
Report Wi-Fi completion separately. The [physical trial](machines/macbookair7-2-current.md#december-26-physical-text-saves)
covers clean shutdown only.

### Air7,2 Home browsing

Run `make smoke-air72-ssd-home` with `OVMF_CODE`, exFAT utilities and
the Ubuntu reference licenses available. The offline Air Home kernel
uses the Q35 test AHCI object. A disposable USB workspace must retain the
session log. Files opens Internal SSD, advances to the second page of
`/ssd/usr/share/doc`, goes back and opens the LGPL link in Text. Check
that the two clients exit cleanly, the port stops and the SSD image
and write counters stay unchanged. A second boot with the wrong SSD
model must still run Home and exit normally.

For the physical test on the matched Air7,2, build `make air72-home-wifi`
with the local Broadcom package. Stage with
`python3 tools/hardware_boot.py stage --desktop-volume "$SRVROS_USB_UUID" --air-bcm4360-desktop-ssd-check`.
Only the trial RAM archive contains `Home-ssd-check`. The normal Wi-Fi
Home kernel and desktop options are unchanged. Rehearse that release
with `python3 tools/test_intel_gt_early_q35.py --release RELEASE` before
the one-shot boot. This checks foreign hardware refusal and USB logging.
On the Air, leave the workspace attached while Text displays the linked
file for 60 seconds. Verify the new session's `exit.log` for Files paging,
7,652 bytes in Text, `desktop-ssd: result=PASS`, zero SSD read errors,
port shutdown and a clean Home return.

### Unattended Air7,2 SSD check

On Ubuntu with exfatprogs and the reference GPL-3 and LGPL-3 files
under `/usr/share/common-licenses`, run `make smoke-air72-ssd-auto`.
This tests both file hashes, including a symbolic link, the read-only
mount, AHCI stop, a USB report and automatic reboot. Separate boots
with the report already present and with no USB must skip SSD access.

For the reference Air, stage the standalone image with
`python3 tools/hardware_boot.py stage --air72-ssd-probe-volume "$SRVROS_USB_UUID"`.
Use `tools/hardware_boot_smoke.py` with that release for the production
kernel's Q35 refusal. The native profile uses an empty boot archive,
requires the matching Air board and checks the prepared USB workspace
before probing SATA. It writes only the report
`srvros-work/air72-ssd-RELEASE.log` on that USB. A safe failure also
returns to Ubuntu. A missing report is inconclusive. An unsafe stop
requires a photograph and manual power-off. Keep the USB attached.

### Unattended Air7,2 Ubuntu write check

On the reference Air the separate `--air72-ssd-write-volume` stage option
selects the write check. Its argument is the prepared exFAT **report USB**
UUID. The target is the existing internal Ubuntu partition. Rehearse the
exact staged release with `tools/hardware_boot_smoke.py` and separately run
`python3 tools/air72_ssd_auto_smoke.py --write --release RELEASE` with
the Q35 test kernel. The latter uses only temporary disk images.

Before the one-shot boot, the local launcher creates a fresh private
`/home/paul/srvros-ssd-RELEASE` directory containing `allow.txt` with the
16 ASCII release digits and no newline. The guest requires that exact
marker, the reference GPL-3 hash and an unused USB receipt path. It
exclusively creates `proof.txt`, writes the release, checks it, replaces
the contents with `SrvrOS verified RELEASE` followed by a newline, flushes
and verifies both files. It then stops AHCI and saves the USB report
using the read-only profile's naming convention. A missing USB or existing
report must skip SSD admission. A missing marker or existing destination
must produce a failure report without SSD writes.

After Ubuntu returns, compare both files with the expected bytes, check
the saved inode identities for the directory and marker, verify the report
and controller counters, and confirm the one-shot selection was consumed.
Do not reuse the folder or rearm a completed trial. A missing receipt or
a manual recovery needs investigation.

## Ordinary Home desktop lifetime (disposable VM)

Build both battery kernels and userspace before running these sequentially:

```sh
tools/host-env.sh make -j2 all acpi-battery-kernel acpi-battery-vm-kernel test-core
tools/host-env.sh python3 tools/battery_home_desktop_smoke.py --case normal
tools/host-env.sh python3 tools/battery_home_desktop_smoke.py --case cancel
tools/host-env.sh python3 tools/battery_home_desktop_smoke.py --case profile-refusal
tools/host-env.sh python3 tools/battery_home_desktop_smoke.py --case runtime-fault
tools/host-env.sh python3 tools/battery_home_desktop_smoke.py --case refusal
```

The normal apps use a disposable exFAT Home with periodic logging and the inherited
process lifetime. Saved Text, Terminal and orphan receipts, logger files, drain
ordering and offline allocation are checked. Runtime-fault success means expected
containment with live ownership retained, not clean shutdown or filesystem
acceptance. Results do not accept native continuous monitoring or battery accuracy.


Synchronization closeout coverage includes `test-sync-contracts` modes
`once-exit`, `recursive-limit` and `semaphore-race`. The once tests use a native
host thread with modeled OS exit; the semaphore fixture compiles the real adapter
and injects post/consume events at its compare-exchange boundary. Guest
`thread_smoke.py --test once-exit` covers four worker and four initial-thread
lifetimes; `--test sync-contracts` adds recursive boundary-state checks and live
semaphore contention. Both groups are included in `all`.

`test-futex-contracts` checks cross-process table pressure and retired-only reuse.
`tools/test_io_scheduler.c` checks finite-cohort wake counts and explicitly
characterizes the slot-order fairness limit. On this Mac that existing x86 host
fixture runs under Rosetta, compiled with `cc -arch x86_64` and `-Wl,-dead_strip`
instead of Linux's `--gc-sections`; it is not a native ARM64 scheduler test or
qualification of the full Mac `test-core` target.


AHCI offline investigation: the existing `test-storage` fixture now covers
completion/readiness at deadline and service bounds, independent per-phase
budgets and failure receipts. `storage_service_smoke.py` also validates the
forced timeout's phase, reason and pending register state. See the
[investigation and Mac commands](ahci-offline-investigation-2026-10-26.md) for
reproduction limits; the historical spontaneous incidents are not yet attributed.


`make test-event-adapters` (or `sh tools/macos/build.sh test-event-adapters` on
this Mac) runs forty-six ordinary-operation, lifetime, wait, counter and mode tests,
including alias duplication, replacement, reuse, immediate/mixed waits, posts,
finite/infinite deadlines, interruption and deterministic control changes during
poll. `threadstress epoll-lifetime` and `threadstress epoll-wait` supply public-API
guest coverage and are included in `threadstress all`.
`threadstress eventfd-counter` adds capacity/readiness checks and eight rounds
of four writers competing for the last 31 counter increments; it also runs in
`all`. Host counter modes cover zero/full/reserved values, preservation after
errors, buffer sizes/alignment and writable readiness restored during a wait.
`threadstress eventfd-modes` checks all valid flag combinations, semaphore
readiness and eight rounds of four readers consuming 31 tokens; it is included
in `all`. Host modes also cover each unknown flag bit, full-capacity rejection,
mode independence from fcntl, slot reuse and invalid-read preservation.
`threadstress epoll-rotation` fills all 64 watch slots with native/eventfd
registrations, checks rotation through aliases across 20 seven-event batches,
and verifies real pipe HUP/ERR with empty interest masks; it also runs in `all`.
Host rotation modes additionally force nested wait/control changes.
`threadstress epoll-oneshot` covers public rearming/mask changes, HUP disabling
and eight rounds of four waiters sharing a persistent native readiness source;
exactly one event is delivered per rearm. It runs in `all`. Host tests additionally
force nested wait/MOD races, clipped result buffers, disabled waits, distinct alias
registrations and priority-bit conversion using a modeled source.
`threadstress epoll-edge` verifies explicit EPOLLET refusal on native and
synthetic descriptors, failed-MOD state preservation and successful later rearming;
it runs in `all`. The matching host mode repeats rejected ADDs beyond watch
capacity and checks DEL ignores event flags.
`python3 tools/test_event_adapters.py --audit all` currently runs the same 46
positive modes; the historical edge failure is retained in pre-fix evidence;
see the [event-adapter audit](event-adapter-audit-2026-10-26.md) for source/model
boundaries, observed failures and sanitizer commands.

`threadstress event-adapter-final` covers pending/arriving signals and temporary
mask restoration, blocking reads/writes with restartable and nonrestartable
signals, mixed poll readiness, close/reuse cancellation, native socketpair data/
hangup, normal-data aliases, mode refusals and adapter export/inheritance guards.
It is included in `all`. The host runner now compiles the real public poll source
alongside the event adapters; native descriptors, clocks and syscalls are modeled.
`test-posix-poll` retains separate native/select regression coverage. See the
closeout evidence in the event audit for gate results and negative controls.

## Imported exFAT media contracts

`make test-exfat-import` (included in `test-core`) runs 123 directed modes against
real kernel exFAT/VFS code. On ARM64 macOS use
`sh tools/macos/build.sh test-exfat-import`. The Python runner also supports
`--sanitize` and `--output`; each run saves its command, source hashes and results.
The fixtures cover invalid and supported boot geometry, dirty-volume refusal,
stream length/range validation, initialized-data zero fill and preservation
through rename, replacement, overwrite and remount. Entry-integrity modes cover
checksums, stream/name ordering, ASCII name identity, empty streams, import cleanup
and directory-chain cycles/termination. Six generator test groups run with this
target; `python3 tools/test_exfat_generator.py --image build/srvros.exfat` additionally
checks every generated file/directory entry set recursively.

After a matched build, `python3 tools/exfat_import_smoke.py` prepares a temporary
image with deliberately stale backing bytes and runs the explicit
`threadstress exfat-import` guest mode. It requires the mode's own success marker
as well as normal thread-harness completion. Ordinary `thread_smoke.py` does not
include this fixture-dependent mode. See the
[filesystem audit](filesystem-audit-2026-10-26.md) for evidence and remaining gaps.

`python3 tools/exfat_import_smoke.py --corrupt-entry` requires explicit mount
refusal after corrupting one entry checksum. It requires clean initramfs fallback and the `exfat-refused` guest mode, which
checks that rejected fixture paths are absent and the fallback remains readable.
Fatal exceptions or missing completion are failures. Rebuild older generated disks: unset entry checksums are now refused.

Allocation/namespace cases additionally cover duplicate file/directory identities,
canonical and non-overlapping mount paths, surviving exact aliases after
unlink/truncate/overwrite/replacement, and read-only admission on allocation
inconsistency or checker failure. Fault injection distinguishes pre-publication
cleanup from uncertain-write quarantine. The `--ownership` and
`--ownership-corrupt` options to `exfat_import_smoke.py` exercise exact aliases and
bitmap-corruption quarantine in disposable guests; these are explicit fixture
modes, not part of an ordinary threadstress `all` run.

`make test-storage-leases` runs the real block claim/partition tests, workspace
handoff and USB callback guards, then seven portable synthetic image-adapter
cases via `tools/test_storage_leases.py`. Unlike the separate Linux
`test-workspace-image` fault sweep, these fixtures do not require exfatprogs and
do not certify format conformance or power-cut recovery. They verify physical
overlap refusal, disjoint ranges, delegation, clean release/retry, stale tokens,
claim exhaustion and persistent raw failure quarantine. Use the
[Mac host-test recipe](macos-development.md#focused-storage-host-tests) for Darwin.

Lifecycle modes now inject teardown at mount/read/write/check/range callbacks,
foreign-owner admission, process-busy rechecks and boot-time fallback. All modes
require balanced operation ownership. `test-storage` and `test-storage-leases`
include terminal device invalidation: cached aliases must refuse I/O without
transport calls, USB failed runtime command status cannot resume old media state,
and AHCI offline state reaches the block layer. These are deterministic host
contracts; hardware replacement and full hot-unplug remain unaccepted.


`make test-exfat-crash` (also in `test-core`) runs 144 deterministic fault/cut
boundaries across relocated rename, replacement and mount-time sidecar promotion.
It uses the actual exFAT/VFS file-backed host driver with a disposable synthetic
4 MiB volume, requiring no exfatprogs. Each write and flush is tested for failure
and interruption, plus a half-write at every write boundary. The runner requires
clean allocation checks at clean cuts, refusal or read-only admission at dirty
cuts, no remount recovery writes, unchanged anchor contents and preservation of
the committed sidecar name at full-write cuts. Successful rename/replacement
also remount with the source permissions and contents. Results and the driver
hash are saved under `build/review/rename-sidecar/crash/`.

The import modes additionally reject whole malformed sidecar documents before
applying any records: out-of-mount paths, embedded controls/NULs, overflowing
numbers, truncated records and malformed suffixes. They check clean temporary
promotion, retry after a temporary read failure, dirty-sidecar suppression, and
`chmod`/timestamp persistence failure propagation with restored live metadata.
This models ordered persisted write prefixes, not arbitrary controller reorder,
sector atomicity, exfatprogs repair or journaled crash-atomic rename.


`make test-exfat-boot` (included in `test-core`) runs the file-backed driver
against portable boot and system stream cases. The matrix covers 512, 1024, 2048
and 4096-byte sectors, healthy mutation/remount, backup-only read-only fallback,
damaged/conflicting backups, both-copy refusal, stale backup flags and ambiguous
backup candidates. It also checks allocation, statistics, mutation and
remount with contiguous and fragmented multi-cluster bitmaps. A leaked
allocation in the second cluster blocks writes. A truncated chain fails
admission. `make test-exfat-bitmap-span` exercises allocation and release
across nonadjacent 128 KiB bitmap clusters and a failed second write.
The default output is `build/review/boot-system/sector-matrix/`.

The import modes additionally test every checksum word, boot signatures and
mandatory fields, primary/backup read errors, checksum/header snapshot coherence,
missing/duplicate/misplaced system entries, active bitmap identity, exact FAT
termination, upcase checksum/ASCII mappings/coverage, fragmented upcase ownership,
unknown critical entries and statfs teardown admission. The six generator groups
now validate both boot regions and the complete generated upcase table as well as
file entry sets. Rebuild old generated images: zero-filled boot checksums and
upcase tables no longer pass import. These tests do not establish native media
recovery or certify full exFAT conformance.


For live RAM reclamation, run these focused host tests from the repository root.

```sh
tools/host-env.sh make test-posix-capture build/tests/exfat-nofat-host build/tests/exfat-driver
tools/host-env.sh make test-vfs-time test-exfat-growth test-live-growth
build/tests/exfat-nofat-host
tools/host-env.sh python3 tools/test_installed_root_exfat.py --driver build/tests/exfat-driver --output build/review/installed-root-host
```

The RAM fixture forces a reservation failure at each metadata page,
checks rollback and fills the frame pool. It then updates the volume
flags, directory entry, FAT and allocation bitmap without new allocations.
`tools/test_installed_root_exfat.py` also exercises clean mount refusal and
retry, including rejection before reservation on invalid media.

The RAM fixture also exhausts the frame allocator, checks that ordinary
writes cannot spend reserved frames, and verifies rollback and refill.
The VFS test fails a multi-block reservation partway through and checks
that existing nodes remain accessible. Separately, the file-backed
growth tests disable heap allocation after mount, extend the root or a
subdirectory, create a directory and repeatedly replace the metadata
sidecar. They remount and check permissions, file contents and the
allocation graph.

`make test-live-growth` runs the RAM overlay, block cache, exFAT and VFS
together on a disposable 8 KiB-cluster volume. It caps physical frames
after mount and setup, creates directories until admission refuses, then
checks the dirty bit and counts writes across repeated refusals. Deleting
a directory must permit another creation with the heap disabled. The test
repeats that cycle 32 times. It also edits an already-private byte at
the frame cap, restores frame availability and retries a file creation
and a stream append. Long names force directory and sidecar growth across
clusters. The test also denies
heap allocation during table expansion, retries, then remounts and checks
the contents and allocation graph. An injected failure of the dirty marker
must still block writes and release unused temporary frames.

The same test checks the requested payload pages. It appends to a
partially private tail, crosses a cluster boundary with only one new
frame, and refuses a changed prefix without writing. A fresh overlay
mounts a snapshot as immutable boot data. A two-byte edit spanning a
page boundary first needs two frames, then one, then zero as the pages
become private. A mixed overwrite and extension needs four frames.
With zero to three available it must leave the old bytes, file length,
dirty flag and cursor unchanged. With four frames the entire operation
must complete in one admission. Remounts verify contents and allocation.

The RAM fixture uses the block cache and exFAT release code with all eight
test frames occupied and heap allocation disabled. The FAT and bitmap
pages are already private. Releasing a five-cluster chain twice must return
the five private data frames each time and preserve a neighbouring file.
The exFAT fixture checks the last alias, a descending chain and a failed
second bitmap write. The [diskless desktop smoke](wayland.md#desktop-image)
checks frame counts in a running guest with interleaved file writes.

`make test-exfat-growth` (included in `test-core`) reuses the portable file-backed
fault driver with nearly full root and contiguous subdirectories. It runs 143
write/flush failure, interruption and half-write boundaries through allocation,
zero initialization, end-marker retirement, FAT linkage, stream-length updates
and sidecar persistence. Successful extensions remount and pass allocation
checking. Dirty cuts either mount read-only or refuse import without recovery
writes; anchor bytes are checked independently of a potentially torn root FAT
chain. Results are saved in `build/review/allocation-growth/crash/`.

Eight additional import modes cover clean out-of-space and allocator refusal,
oversized payload/entry-set rejection, overflow-safe cluster rounding, stale
records after an end marker within and across clusters, and successful root and
contiguous-directory growth. The long-name case also exercises the corrected
name-hash rotation under UBSan. These checks distinguish refusal before changes
from quarantine after partial mutation; they do not promise a durable rollback
for every failure or physical power-loss atomicity.


`make test-exfat-retirement` (included in `test-core`) sweeps 323 write/flush
failure, persisted-prefix cut and half-write boundaries across file deletion,
empty-directory removal, truncate-to-zero, shrinking replacement, chmod and
explicit timestamp updates. Successful operations remount writable with expected
data, permissions/times and a clean allocation graph. Dirty cuts refuse import
or remain read-only without recovery writes; unrelated anchor bytes and the
committed sidecar name survive the modeled full-write cuts. Evidence is saved in
`build/review/retirement-sidecar/crash/`. Use `tools/test_exfat_crash.py --retirement`
with `--driver` to repeat against a sanitizer build.

Eight directed import modes exercise healthy full/near-full media: truncation
with existing or first-created sidecars, shrinking replacement, file/directory
deletion, and unchanged writable refusal for chmod, utime and replacement without
space for new data. Remounts check contents, allocation ownership, permissions
and updated mtime. The directory-growth sweep now has 161 rather than 193
boundaries because length publication no longer causes an extra nested sidecar
sync; its root/subdirectory coverage is unchanged.


`make test-process-writeback` (included in `test-core`) links real process content
writeback to the exFAT/VFS import fixture. It fills a healthy volume, verifies two
failed flushes retain the same dirty buffer, deletes a filler file and retries
successfully, then checks remounted bytes and allocation ownership. It needs the
prepared Limine headers and an x86_64 host compiler; macOS uses Rosetta for this
process fixture. `python3 tools/test_exfat_import.py --process --sanitize` adds
ASan/UBSan; `--limine-include` overrides the header directory. Results and hashes
are saved under the chosen `--output` path (the Make target uses
`build/review/writeback-retry/integration/`).

Seven new ordinary import modes cover clean full-volume refusal/retry, scratch
reservation OOM, entry-publication failure, dirty-marker failure, clean-marker
write/flush failure and invalid-request refusal. Only proven clean failures
report retry eligibility. `test-process-output` also covers reader/independent
writer/dup aliases, unchanged data and offsets, readiness, repeated refusal,
once-per-content global sync, dirty content retained only by readers after a
writer closes, sticky uncertain failures and exit error reporting.


`test-process-output` now exercises actual descriptor-table inheritance with both
parent/child exit orders, shared offsets, clean refusal versus sticky errors,
explicit nonzero exit status, nonstandard descriptor last-close ownership,
close-on-exec and descriptor reuse. An injected `net_hold` refusal verifies partial
inheritance and three-stream snapshot rollback without flushing the parent's dirty
content. A child retaining only a reader verifies recovery and hard-error reporting
after parent exit. These call the production inheritance, stream-configuration,
cleanup and exit-file helpers with a controlled filesystem backend; they do not
execute full fork/exec or inject asynchronous termination. The real exFAT retry
bridge remains the backend integration check. October 28 integrated-main evidence
is under `build/review/inheritance-exit/`.


`make test-net-lifetime` runs 46 deterministic modes against production
`net.c`: final close with outstanding data, deferred FIN, both inherited exit
orders, inherited listener backlog (completed and half-open), abort controls,
deferred-FIN deadline, failed deferred send and simultaneous close. The fixture
captures transmitted frames and controls time; it confirms retransmission,
ACK/FIN completion and expiry without depending on wall-clock packet loss.
Original source `98fb56ff` fails seven modes; abort controls pass. Evidence and
harness-correction notes are in `build/review/tcp-exit/`. See the
[TCP lifetime audit](tcp-lifetime-audit-2026-10-28.md). This does not execute full
process exit or broaden libc pseudo-socket inheritance support.


The ACK/handle checkpoint adds seven modes: future ACK rejection with payload/FIN,
sequence-wrap controls, active SYN-ACK validation, stale hold, stale I/O/query,
slot reuse/reference saturation, and wakeup on final close. Five fail on original
source `29df1192`; wrap and reuse controls pass. Packet checks use checksummed
TCP segments through the production parser. All fifteen modes also run under
ASan/UBSan. Current evidence is `build/review/tcp-ack/`; `tcp-exit/` retains the
previous eight-mode checkpoint. Full 60-bit handle-ID exhaustion and packet-loss/
reordering conformance are not covered.


`httpget_smoke.py --host 10.0.2.2 --port PORT --path /fixture` can test outbound
connect against a host-local HTTP server on an unprivileged port. `--port`
defaults to 80 and rejects values outside 1..65535. The ACK checkpoint uses a
temporary localhost server, checks the received request path and exact response
body, and retains its log/receipt as `tcp-ack/vms/outbound-local.*`.


The receive/terminal checkpoint adds eight modes: reset window, connect reset,
receive admission, duplicate/overlap control, retained terminal errors, retained
EOF/data, TIME-WAIT pressure and repeated SYN. Seven fail on source `8aa5999a`;
the duplicate/overlap control passes. Current evidence is under
`build/review/tcp-receive/`. The earlier deferred-FIN modes now assert retained
errors followed by final-close release, instead of accepting timer destruction
of a live descriptor. All 23 modes run normally and under ASan/UBSan.


The allocation/partial-ACK checkpoint adds seven modes (30 total): outbound,
inbound and pending-backlog allocation refusal/retry; partial ACK suffixes;
partial data-plus-FIN ACK; partial ACK freeing a deferred-FIN byte window; and
wraparound receive overlap. Allocation modes inject both initial-allocation and
growth failure after consumed-prefix compaction, retaining aliases/unread bytes
and refusing to acknowledge the incoming FIN until payload storage succeeds.
Packet checks verify exact retransmission bytes/sequence, duplicate/old ACK
idempotence, new FIN after duplicate payload, and suffix window/future-ACK guards.
The earlier duplicate-receive and wrap-ACK controls now expect prefix trimming.
All seven new modes plus the updated duplicate-receive case fail against
`903030ef` network source; close and future-ACK controls pass. Evidence is in
`build/review/tcp-retry/`; earlier directories retain dated checkpoints. The
initial backlog fixture incorrectly queried an unaccepted, zero-reference
handle; its corrected check inspects pending ownership until accept.
All 30 modes pass normally and under ASan/UBSan. Seven matched-image VM gates
pass; the TCP audit and host record carry the exact commands/results and limits.


The peer-window/persist checkpoint adds eight modes (38 total): ordered window
updates across wrap, original sequence after receive overlap trimming, passive
handshake mutation refusal, two-endpoint lost-reopening recovery, responsive
closed windows with/without retained data, silent peers/transport failure and
bounded close. The two-endpoint fixture passes captured sequence/ACK/flags/window
and byte payload through the peer's production TCP parser, drops the reopening
ACK and refuses the first probe transport send. It verifies recovery and exact
byte delivery at both ordinary and wrapping sequence positions. Fifty responsive
probe rounds exceed the old total-probe limit and the idle interval; ordinary
retry exhaustion must not destroy the connection. Silent/close controls retain
TIMEDOUT and final descriptor release. Six new modes fail on source `1d1e106a`;
the two timeout controls pass. Evidence: `build/review/tcp-window/`.
All 38 modes pass normally and under ASan/UBSan, and seven matched-image VM
gates pass. The TCP audit and host record retain exact results and limits.


The IPv4/TCP parser checkpoint adds eight modes (46 total): fragment refusal,
packet-boundary controls, invalid/valid TCP options, passive/active/default MSS,
and MSS on SYN/retry. Fragment checks cover TCP data/ACK/FIN/RST plus UDP/ICMP
dispatch; DF-only controls pass. Exact-size truncated allocations run through the
IPv4 parser, with IP/TCP checksum, data-offset, variable IP-header and Ethernet
padding controls. Option tests cover all 256 length-byte values in a four-byte
option area (253 invalid), valid unknown lengths 2–40, NOP/EOL, unaligned MSS,
malformed/zero/duplicate MSS and refusal before ACK/reset/FIN mutation. MSS tests
cover 1, 64, 1460, 65535 and absent offers, ignored late/duplicate-SYN renegotiation,
exact payload/checksum and retransmission sizes. Six modes fail on network source
`811c4685`; boundary and well-formed-option controls pass. Evidence is under
`build/review/tcp-parser/`. The older full-window fixture now accepts short writes
while filling the same byte budget, rather than assuming 1,400-byte writes when
no peer MSS was negotiated. The IPv4 dispatch fixture also stubs console output.
All 46 modes pass normally and under ASan/UBSan, and eight matched-image VM
gates pass, including segmented web traffic. Exact results and limits are in the
TCP audit and host record.


### Recovering a torn exFAT append

A power cut can leave a stream with the new valid length and checksum
but the previous data length. Generic repair can delete the file entry
in this state. Preserve an untouched, exact-size image of the unmounted
volume **before** running a modifying checker. Work on a regular file.
The [append recovery tool](../tools/recover_exfat_append.py) refuses
devices, symlinks and existing destinations.

For example, if the guest mounted the volume at `/vol` and the affected
file was `/vol/keep.txt`, run the following from the repository root.

```sh
tools/host-env.sh make build/tests/exfat-driver
tools/host-env.sh python3 tools/recover_exfat_append.py torn.exfat recovered.exfat --path /keep.txt --mountpoint /vol
```

Supply `--expected-sha256` with the digest of the **complete appended
file** when independently available. The tool reports the resulting
digest. An exFAT directory checksum alone cannot verify payload bytes.

The tool handles a single named file on a dirty, one-FAT image with a
canonical ASCII path and supported directory layout. It accepts the
new length only if that one change matches the stored checksum. It
checks the allocation graph and runs `fsck.exfat -n` on a private copy
before clearing the dirty flag. It verifies that only the length and
dirty flag changed and requires both a clean check and SrvrOS writable
admission before publishing. Confirm the file contents independently.
If recovery refuses, keep the source for further analysis. It cannot
recreate deleted names, infer a replacement's new first cluster or
provide crash-atomic writes.

`tools/host-env.sh make test-exfat-append` compares the copy-only path
with generic repair on disposable contiguous and fragmented files at
4 KiB and 128 KiB cluster sizes. It also checks rejected candidates,
unchanged source images and intact neighbouring files.

### Testing exFAT replacement recovery

A torn copy-on-write replacement can combine the new checksum and valid
length with the old cluster pointer. On an ordinary image those fields
cannot identify the intended replacement. Preserve that image. The
[undo tool](../tools/exfat_undo.py) requires a log provisioned **before**
the interrupted operation. It never attempts to infer a missing extent.

Use disposable, unmounted regular files with exclusive SrvrOS ownership.
Both formats require a clean, exact-size standalone volume, one FAT,
zero partition offset, matching boot regions and unused OEM parameters.
Provisioning creates a new file, marks both OEM sectors and shifts the
FAT and heap together. Keep the original. Do not use a partitioned disk,
the live RAM image, portable media, other writers or older kernels.

| Provisioning option | Image growth | Logical sector | FAT before provisioning | Maximum changed 512-byte records |
| --- | --- | --- | --- | --- |
| Default | 1 MiB | 512 bytes | Sector 24 | 512 |
| `--large` | 8 MiB | 512 to 4096 bytes | Sector 24 or later | 4096 |

```sh
tools/host-env.sh make test-exfat-undo test-exfat-replay
tools/host-env.sh python3 tools/exfat_undo.py provision clean.exfat managed.exfat
tools/host-env.sh python3 tools/exfat_undo.py provision --large clean.exfat large.exfat
```

**A normal writable mount now changes a dirty journaled image.**
Preserve a copy before mounting if you need the interrupted state.
SrvrOS validates the log and reconstructed filesystem before restoring
the pre-update bytes. It refuses the mount on validation or I/O failure.
The device must support writes and durable flushes. The filesystem
sector must be a multiple of the device block size (at least 512 bytes).
Generic clean and authenticated checks, removable mounts and diagnostic
inspection never replay the journal. The selected [installed exFAT root](disk-installation.md#automatic-recovery-at-boot)
can replay after validating its previous allocation graph and metadata.

To recover offline, use the original guest mountpoint for validation.
The tool detects both log sizes automatically.

```sh
tools/host-env.sh python3 tools/exfat_undo.py recover interrupted.exfat restored.exfat --mountpoint /vol
```

Recovery verifies the boot copies, dirty state, log checksums, volume
size and serial, record bounds and uniqueness. Each changed record can
contain a single interval of new bytes surrounded by old bytes. This
covers a torn forward write followed by a torn rollback. The offline
tool restores the old sectors on a private copy, clears the log and
dirty flag, then requires a clean `fsck.exfat -n` and SrvrOS writable
admission before publishing. Existing outputs are refused. Leave a clean
image alone even if an interrupted cleanup left log bytes behind.

To check the kernel boot path on a disposable Q35 AHCI disk, build the
standard desktop and host driver, then run the replay smoke test.

```sh
tools/host-env.sh make all build/tests/exfat-driver
tools/host-env.sh python3 tools/desktop_toolkit_smoke.py --replay
```

The test makes a private large-format copy, interrupts a replacement
after the data flush, requires the recovery message before the AHCI
mount, exercises the desktop, then checks the restored file, its
neighbour and the filesystem. The original disk stays unchanged.

For [fresh exFAT installation](disk-installation.md#fresh-exfat-installation)
tests, run `tools/host-env.sh make test-installed-root` with exfatprogs.
Check both source hashes, the larger partition, reuse of both existing
formats, publication recovery, profile inspection and refusal of dirty
or conflicting templates. Use `installed_ext4_smoke.py --legacy` with the
documented firmware options for two desktop boots with an exFAT root.
Add `--replay` to interrupt a replacement after the first boot, check
refusal on a wrong identity and on log damage, then reverse disk order
and verify rollback before startup, file contents and offline admission.

Run `tools/host-env.sh make test-exfat-metadata-restore` to check that
growing one volume while its paired workspace is absent does not change
the workspace's saved identities or force it read-only. The fixture checks
both volumes for unexpected mount writes before writing a new workspace file.
It mounts two exFAT volumes with equal inode numbers in both orders,
checks independent edits, renames and remounts, and rejects duplicate
records on one volume. `test-vfs-metadata-restore` covers allocation-free
restore and atomic refusal within a single inode space. The installed
guest's `sysabi --namespace` checks projected aliases and old stat buffers.
The save and reopen phases check distinct mount devices and descriptor
identity after unlink.

For desktop file identity run `tools/host-env.sh make test-desktop
test-file-change test-file-verify test-syscall-io test-directory-dispatch
test-process-output test-capture-media-integration test-reserved-append`.
Exercise equal inode numbers on different devices, same-device aliases,
stale reads and overwrite prompts, worker reply validation, guarded
publication and legacy directory batch packing. With matching workers
and apps in the rebuilt image, run `tools/desktop_apps_smoke.py`,
`tools/desktop_find_contents_smoke.py`, `tools/desktop_files_transfer_smoke.py`
and `tools/desktop_capture_smoke.py` separately through
`tools/host-env.sh python3` on disposable disks.

For application handoffs include `test-desk-launch-owner`,
`test-lifecycle-wait` and `test-document-dialog`. Check the full
159-byte path, split requests with switched devices, partial pairs,
a refused service request, replacement before launch and two dropped
files with the same inode on different devices. Rebuild with the
toolkits enabled. Run `tools/desktop_toolkit_smoke.py` separately with
`--documents`, `--live-documents`, `--drops`, `--drag-data` and
`--viewer` for handler selection, saved replacements, unsaved work,
a batch split between existing and new processes and PNG pixels.
Use `tools/desktop_lifecycle_smoke.py --generated-fixture --open-with`
for running Text and Preview services and `tools/desktop_sketch_smoke.py`
for Edit in Sketch.

For the toolkit ISO, run `make test-initramfs test-vmm-file-pages` and
`tar -xOf build/iso_root/boot/initramfs.tar ./srvros.exfat | cmp - build/srvros.exfat`.
Confirm the serial log reports the sparse member's logical size of
268435456 bytes. Run the diskless `tools/desktop_toolkit_smoke.py`
without arguments to exercise writes into the zero tail and reclamation.

Run `tools/host-env.sh make test-memory-pressure` for allocator limits,
heap trimming, cache ownership, loader rollback, spawn and desktop error
handling. With a matching desktop ISO and disk containing both toolkits,
run `tools/host-env.sh python3 tools/desktop_toolkit_smoke.py --memory-pressure`.
At 384 MiB the attached Q35 guest must refuse the second editor, show a
Qt Editor memory warning, persist an edit from GTK and start Qt once GTK
closes. The test checks `memstat`, both clean client exits, the saved
file and private runtime cleanup on the disposable disk. User frame
usage must return to the pre-desktop baseline. Look under
`build/review/desktop-toolkits/pressure/` for serial output and screenshots.
Use `--memory-mib N` to repeat at another RAM size if the staged image
changes. A successful first Qt launch does not exercise the refusal path.

For running applications use `tools/host-env.sh make test-runtime-memory-pressure`.
This adds a probe to a temporary copy of the disk. The 384 MiB guest
starts Text and a background process that touches anonymous memory in
128 KiB increments until at most 12 MiB is eligible, with a 128 MiB cap.
The process must recover at least 1 MiB of its private pages by freeing
medium allocations and preserve both adjacent blocks. Check for one
transition into pressure, launcher input while pressure is active and
one recovery after unmapping. The probe and its writable fixture are
excluded from the standard desktop image.

For ordinary saves, run `tools/desktop_toolkit_smoke.py` once with
`--save-conflict gtk` and once with `--save-conflict qt`. Keep the
standard 512 MiB Q35 setting with both editors and Files open. Repeat
both orders with `--memory-mib 416` for a tighter concurrent workload.
Check that both editors launch and open the same file. The second saves
twice. The named editor must refuse a stale Ctrl+S, keep the edits
through Save As and apply the following
Ctrl+S to the new name. Check both files on the stopped guest disk.
`test-file-change` covers changes with identical size and modification
time. `test-document-dialog` checks the saved state across failures,
empty files, repeat saves, Save As and New.

For GTK and Qt Open and Save As, run `make test-document-dialog
test-file-change test-desktop-chooser test-file-picker` through
`tools/host-env.sh`. Check the device and inode for each path, absent
Save As destinations, cancellation, wrong versions, stale overwrites
and the 1 MiB publication limit. Rebuild both toolkit adapters with
the matching SDK. Run `tools/wayland_smoke.py` separately with
`--gtk-editor --windows`, `--editor --windows` and `--viewer --clipboard`
through `tools/host-env.sh python3`, using `--kernel build/kernel/srvros.elf`.

The [installed disk test](disk-installation.md#testing-installed-disks)
covers clean offline additions and additions followed by rollback.

The replay tests count host write calls and bytes on 512-byte and 4 KiB
devices. They check that unchanged padding is absent, combined writes
stay within a device block and a rollback immediately after dirty
publication issues no writes to the filesystem data or metadata.

Fault tests exercise both commit and recovery. They assume a single
writer, honest flushes, readable boot regions and prefix tears.
Checksums detect accidental damage only. Interrupted logs can retain
file contents. Real hardware power loss remains untested.

## UDP/ICMP and datagram adapter checkpoint

`make test-net-datagram test-posix-datagram` adds ten production kernel modes and
six production libc modes to `test-core`. Kernel coverage includes ICMP echo
checksum/code/identity, exact-size truncated UDP input, length/checksum controls,
empty packets, queue wrap/pressure, truncation, ARP-wait close/reuse, blocked
receive final close, held-reference cleanup and immutable binding. Libc coverage
checks multi-iov `MSG_TRUNC`, zero-capacity consumption, short source-address
canaries/full size, empty datagrams, allocation-failure retry and failed-bind
cache preservation. Five kernel modes and four libc modes fail against source
`950a4ee0`; the remaining modes are passing controls. All sixteen pass under
x86_64/Rosetta and native ARM64 ASan/UBSan.

The guest `netabi` adds `netabi: udp truncation/empty/zero/address/queue ok` before
its existing final success marker. It exercises matched guest headers, libc,
syscalls and kernel using locally delivered datagrams, including queue overflow
and repeat-bind refusal. These tests supplement the unchanged 46-mode TCP
lifetime fixture. Evidence and limits are in the
[datagram audit](datagram-audit-2026-10-28.md), with raw logs and original-source
failures under `build/review/datagram/`. Connected UDP filtering, resolver overlap
and native adapter acceptance are not inferred from these checks.


`make test-net-query test-posix-udp-owner` adds 13 production ARP/DNS modes and
12 libc UDP ownership modes to `test-core`. Eight query modes and nine libc modes
fail against original source `c43a1749`; eight controls pass. Cases cover nested
ARP targets, DNS ownership through ARP/wait/completed reply, wrong server/ID,
exit/failure/timeout cleanup, peer filtering and zero-capacity receives,
unconnected recv, same-number replacement during receive/restart, duplicate
reuse and nonblocking exhaustion/flags. Nested DNS replies carry different
answers; the original outer caller consumes the inner result. Candidate tests
pass under x86_64/Rosetta and native ARM64 ASan/UBSan, alongside the prior 62
TCP/datagram modes. The guest netabi fixture adds
`netabi: udp connected filtering/unconnected receive ok`, covering all three
receive forms, discarded foreign packets and nonblocking exhaustion. Evidence
is under `build/review/query-ownership/`; the [audit](datagram-audit-2026-10-28.md)
records exact results and limits.


## DNS identity and per-call socket checkpoint

`make test-dns-response test-socket-calls test-socket-try-io` runs 46 shared-parser
cases, 17 production libc modes and the native operation/file-type/access matrix.
The datagram fixture adds uncached/cached/local nonblocking-send coverage (eleven
modes total). Process-output adds per-call empty/full pipe checks without shared
flag mutation; syscall-I/O keeps the new operation outside GUI-safe admission.
The netabi guest adds `netabi: per-call flags/alias/pressure/recovery ok`, checking
actual syscall/libc/pipe behavior on the matched image; a second marker checks
closed-peer SIGPIPE delivery at the call checkpoint. Original-source results,
sanitizer architectures, exact VM evidence and bounded contracts are in the
[DNS/socket audit](dns-socket-audit-2026-10-28.md). Evidence directory:
`build/review/dns-socket/`. This adds syscall 155 and EAI_AGAIN; rebuild matched
kernel/libc rather than copying a new socket client into an older image.


The October 31 resolver follow-up expands `make test-net-query` to 15 modes.
`dns-last-poll` and `dns-deadline-wake` inject a valid response into the
production packet handler in the last poll and at the final wake respectively.
Both require the captured answer from a single query and release of resolver
ownership. The silent-server control checks exactly three full timeout intervals,
unchanged output on failure, and a successful subsequent lookup.

## Socket duplicates, DNS budgets and restarted I/O

Run `make test-socket-calls test-socket-aliases test-fd-io-restart`. The
socket-call fixture drives the production libc resolver with a fake monotonic
clock and checks every poll timeout. It injects malformed, truncated and foreign
datagrams, a readiness race, an answer with 3 ms remaining, a stream of rejected
packets, and terminal errors. Stream I/O cases check which socket supplied the
reported error when a callback changes the pending error.

The alias fixture exercises UDP and stream connect through a duplicate,
per-descriptor close-on-exec flags, failure rollback, shared options and slot
reuse. The restart fixture compiles the guest file implementation with its own
headers and checks scalar and vector I/O, partial progress and blocking locks.

On a matched guest, `tools/netabi_smoke.py` requires delivery from the original
UDP descriptor both before and after closing its connected duplicate.
`tools/thread_smoke.py` requires the interrupted `readv` to leave a byte in a
replacement pipe for the next reader. Both smoke harnesses check the new guest
markers in the serial output.

## Unix-stream rights and payload

Run `make test-process-output test-pipe-message test-socket-calls test-syscall-io`.
The process fixture exercises the real queue and descriptor table. It forces
queue pressure, partial delivery, interrupted waits, descriptor replacement,
truncation, peek, table exhaustion and copyout rollback. It also mixes legacy
records at the same byte offset with a new receiver. The syscall fixture changes
output mappings across a simulated wait and checks that failure precedes
consumption. The libc cases exercise raw and pseudo endpoints, exported-FD
reuse across a handler, signal flags and overlapping payload/header output.

Build a matched image and run `python3 tools/netabi_smoke.py --boot-wait 60`.
The guest fills a socketpair, refuses a rights-bearing send, closes the writer
and sends an unrelated byte from its duplicate. It also checks a zero-byte
receive, an ordinary prefix before a rights record, peek followed by discard,
and inaccessible payload/control output followed by a successful retry.

The full thread suite also exercises `dprintf` on a nonblocking pipe. Its
setup and readback account for short transfers in chunks of at most `PIPE_BUF`,
then check the formatted output byte by byte. The full-pipe `EAGAIN` and
broken-peer `EPIPE` checks remain part of that test.

## Queued descriptor cycles and pipe-slot reuse

Run `make test-process-output`. The process fixture includes an exhaustive
three-receiver queue graph, alias and inheritance controls, pending accepts,
mixed legacy and atomic rights transfers, and reentrant writeback during queue
retirement. It also forces a blocked reader or writer to resume after close,
`dup2`, or reuse of both the descriptor number and pipe slot. The tests check
the replacement pipe's contents and the byte count from a partial write.

On the matched guest, `tools/netabi_smoke.py` requires two cycle probes. Each
queues a pipe writer beside a socket descriptor and checks for EOF after the
external sockets close. It repeats each topology 80 times against the 64-slot
pipe pool. A live duplicate control retrieves the descriptors and transfers a
byte. `tools/thread_smoke.py --test vector-io` includes a blocked `writev`
whose descriptor is replaced after its first byte fills the original pipe.

## Pipe buffers changed during a wait

Run `make test-pipe-user-mapping test-process-output` and the matched
`tools/thread_smoke.py --test pipe-mapping` guest. The syscall fixture injects
a mapping change during scalar and vectored transfers. A separate process
fixture transfers a real pipe writer alongside a message. After a failed
ordinary read it retrieves the same message and writes through the received
descriptor.

In the guest, scheduler traces check that both readers blocked before a sibling
unmapped the destination and supplied two bytes. The callers check `EFAULT`
and read both bytes on retry. A third test frees one byte in a full pipe and
starts a large scalar write. Once the pipe fills again, the sibling unmaps
the source and drains space. The writer must report the one byte it published.


## Repository-wide audit regressions

The [November 2 coverage ledger](audit-coverage-2026-11-02.md) records the whole
tracked-tree inventory and distinguishes source screening, sampled manual
review and executable coverage. Its companion kernel, userland, tooling and
integration reports retain the reproductions and remaining gaps.

`test-core` includes the user-copy, VMM, initramfs, fault-exit, checked network
transfer, UV ownership/bounds and utility error-path fixtures. Linux execution
requires the documented host compiler and exfatprogs at `/usr/sbin/mkfs.exfat`
and `/usr/sbin/fsck.exfat`. Run assertion-based Python fixtures without `-O`
and C fixtures without `-DNDEBUG`. A clean external filesystem check alone
does not prove the exact allocation-bitmap length on exfatprogs 1.2.9.

For the current guest regressions, rebuild matched images and run the following
sequentially in one checkout. The macOS wrapper is described in
[macOS development](macos-development.md).

```sh
sh tools/macos/build.sh -j4 all
python3 tools/sysabi_smoke.py --boot-wait 180 --command-wait 90
python3 tools/netabi_smoke.py --boot-wait 180 --command-wait 120
python3 tools/thread_smoke.py --boot-wait 180 --run-wait 300
python3 tools/libc_smoke.py --boot-wait 180 --command-wait 120
python3 tools/uv_smoke.py --boot-wait 180 --line-wait 30 --tcp-wait 60
python3 tools/libuv_smoke.py --boot-wait 180 --line-wait 30
python3 tools/process_lifetime_smoke.py
python3 tools/cli_smoke.py --boot-wait 180
python3 tools/ports_smoke.py --boot-wait 180
```

Sysabi checks refused noncanonical output and process-scoped user faults,
including a fault after the initial thread retires. Netabi checks blocked UDP
output invalidation, peer metadata and descriptor replacement while an alias
remains live. Threadstress checks retained PTY records and partial writes after
mapping changes, plus descriptor replacement on both PTY ends.

The tracked uACPI patches are covered by `test-uacpi-namespace-root` and
`test-uacpi-table-install`, plus `test-uacpi-gas` (all in `test-core`). `make test-acpi-namespace`
additionally exercises the offline interpreter with 30 synthetic/private-data
cases and requires iasl. The ordinary kernel links the isolated AML probe;
`python3 tools/aml_probe_smoke.py --boot-wait 180` checks that probe in a disposable
Q35 guest. These tests do not enable or validate native firmware ownership.

`test-sh-arithmetic` compiles the actual shell parser and checks signed boundaries,
variable conversion, minimum-value formatting and nested short-circuit parsing.
The full CLI smoke checks these paths in the rebuilt guest, including error
status 2 without terminating the shell. The host fixture is also in `test-core`.


### Deterministic fault/writeback teardown

`make test-process-output` includes a `teardown` invocation: twelve controlled
schedules execute the actual user-fault dispatcher and process exit/cleanup with
modeled scheduler and storage boundaries. It covers foreign dirty-writeback
admission, worker fault and parked initial continuation, inherited descriptions,
clean/sticky failures, status and retirement ordering. Run the built
`build/tests/process-output-host teardown` directly to select only those cases.
The [kernel audit](audit-kernel-isolation-2026-11-03.md) records negative controls,
sanitizers and guest evidence, and distinguishes modeled callbacks from real
context switches and physical storage.


`make test-process-service` also checks bulk protection, region-based
`msync` validation, unsorted mapping records, coherent PTE/flags publication,
sparse anonymous reservations, inherited/foreign ownership, first-touch
allocation failure and unmap retry. The fixture checks operation counts and ownership,
not a hardware IRQ-latency deadline. `make test-futex-contracts` retains the
protection-revocation regression against the private index-based update helper.

The service fixture also copies 256 KiB to a destination at page offset 17,
checking that page-count checkpoints occur and bytes outside the destination
remain untouched. Byte-modulo checkpoint accounting fails this case even when
the copy succeeds. Atomic startup/TLS copies retain their explicit no-service
contract.


`test-process-service` compares free virtual-range selection with an independent
page-by-page oracle (3,072 occupancy/length/hint cases) and checks the off-stride
fit through public mmap. It also replaces a 2× canvas 601 times with
the previous mapping still live, bounding the address span by three
maximum canvases. The VM stress case above uses real page mappings and
requires the final 720 × 845 client frame, input below the original
canvas, and byte-exact saved documents. `test-pmm` checks size-specific exhaustion hints, freed
bridging runs and exact first-fit addresses alongside its randomized oracle.
`tools/bench_heap_startup.c` records the retained heap validation workload; its
host replay timings are not an IRQ-latency deadline. See the
[kernel audit](audit-kernel-isolation-2026-11-03.md) for counts and limitations.


PMM cost regressions also check cold occupied-prefix probe counts, free runs
crossing a 64-frame group, and one hint-maintenance pass per multi-frame free.
These are work-count checks; poisoning remains complete and IRQ-excluded.


`test-storage` checks all four pre-publication AHCI DMA allocation failures and
keeps its existing timeout/pinned-backing cases. `test-process-service` checks
private exec-image zeroing, owner retention, OOM and foreign-owner refusal.
These tests preserve the distinction between unpublished allocation rollback
and device-owned backing that requires proven quiescence before reuse.


`make test-e1000-init` runs four separate boot-attempt scenarios (success, absent
device, mapping failure and allocation failure). Repeated entry must preserve
DMA data, software indices, MMIO/PCI and provider state. It uses modeled hardware
with the actual driver and does not accept native reset or hotplug behavior.


`test-xhci` includes repeated boot-entry preservation of seeded controller, DMA,
quarantine and worker records. `test-display-present` verifies uncertain reset
retains switched staging and its owner; `test-display-owner` remains a diagnostic
predicate/reference model without hardware write authority.


`test-xhci` also requires exact command completion pointers and unchanged slot
output on failure. It covers nested refusal, two ring wraps/Link cycles, sticky
timeout containment and late events followed by saturation refusal without ring
mutation or frees. Storage late completion must retain quarantine and backing.
The host-only command timeout override keeps failure tests bounded; production
poll limits are unchanged. These are modeled MMIO/event tests, not physical
removal or command-reset acceptance.


`test-xhci` now includes root unplug/reconnect and EP0 failure containment. It
requires no late HID injection/rearm, cleared keyboard repeat, retained pending
backing, refusal to enumerate an occupied root, and unchanged control rings on
retry after timeout/error. Failed enumeration records must remain distinct even
when no device has yet been successfully addressed.

### Air BCM4360 attach

On MacBookAir7,1 use the private attach-only image. Run
`make -j2 test-air71-attach test-display-profile test-air72-bcm4360-local air71-attach`
then use the stage and Q35 commands below with the local workspace UUID.
The Air7,1 attach image accepts only the attach recipe. Check the two
`air71-wifi:` lines in the saved session against the Ubuntu inventory
and require `master=0 interrupts_masked=1 exposed=0 retired=1` in
addition to the common checks below. Verify that Ubuntu reclaimed
03:00.0 with `wl`. After accepting native attach and retirement, build
the separate Air7,1 image with `make -j2 test-air71-prepare air71-prepare`.
Use the radio preparation instructions below. Require a nonzero band
and channel count, successful power policy (`mpc_error=0`), and both
Air7,1 PCI handbacks. If stage 20 cannot save the checkpoint, startup
must stop before the second claim. After verifying native radio preparation and Ubuntu driver recovery,
follow the Air7,1 receive instructions below.

On MacBookAir6,1 build `make build/air61-home/initramfs.tar` as well.
Staging selects the compact image on the exact board. Use the local
workspace UUID. Run attach first and accept the native receipts below
before staging prepare. After a clean preparation and Ubuntu recovery,
use `--air-bcm4360-receive` for the bounded passive check below.
Air6,1 permits a single directed probe after the held transmit trial.
After a verified reply, the association trial can connect and disconnect
without keys. The separate WPA2 trial on this unit requires local input.

Run `make test-air72-bcm4360 test-display-profile` for the synthetic
controller, platform callbacks, board identity and boot option checks.
These run without Broadcom software. The separate local target uses the
exact unmodified AMD64 object installed by Broadcom STA 6.30.223.271.
Review its package terms locally. The repository contains neither the
object nor the linked image. Keep both private. Ordinary Home and other
machines do not link this driver.

On the reference Air with the Ubuntu workspace environment loaded, run
the following in order.

```sh
make -j3 test-air72-bcm4360-local air72-bcm4360
python3 -B tools/hardware_boot.py stage --desktop-volume "$SRVROS_USB_UUID" --air-bcm4360
python3 -B tools/test_intel_gt_early_q35.py --release "$RELEASE"
```

Set `RELEASE` to the ID printed by the stage command. The local check
calls the actual chip matcher and attaches to a synthetic absent card.
Both Q35 boots must refuse at `phase=profile`, save one session, unmount
and return without opening Home. Use the Air observer return workflow
only after those checks. The physical trial is unattended and uses no
network credentials. The attach-only profile does not call `wlc_up`, publish packet DMA or
enable radio interrupts. The adapter retains ownership of both BAR
mappings and a bounded pool through the synchronous attach and detach.
PCI bus mastering remains disabled after the card is claimed.

Check the exact release, recovery, saved exit log and Ubuntu driver on
return. Require `air-bcm4360-result: match=1 phase=detached retired=1 ready=1`
and the revision receipt with zero error, denied operations, live allocations
and pending callbacks. This only accepts attach and release. If the screen
stops, photograph the last message before restarting into Ubuntu.
A chip match alone cannot establish D11 revision, DMA, association or IP.

For the radio preparation trial, replace `--air-bcm4360` with
`--air-bcm4360-prepare` when staging and repeat both VM boots. On the
Air, require the first attach and detach to pass before the driver
rechecks PCI ownership and attaches again. This profile calls `wlc_up`
with bus mastering still disabled. It holds the D11 receive producer
write while the queue has live buffers. Register reads always return
physical values. Each staged receive descriptor must match a distinct
live packet in the private pool at the attempted write and again after
startup. Require `rx_publish=deferred`, `clean_attach=1`, `powered=1`,
a nonzero held count, `unchanged=1` and `valid=1`. The nonzero verified,
staged, mapped RX and unmap counts must agree. No mappings, packets,
timers or callbacks may survive shutdown. Require the final result
`air-bcm4360-result: match=1 phase=prepared retired=1 ready=1`.
This does not test packet transfers, scanning or association.

Both profiles start the workspace before calling STA, with user services
deferred for the entire trial. The logger writes and verifies `boot.log`
before the first probe. For preparation, `session-a.log` must record
`air-bcm4360-checkpoint: phase=detached clean=1 retired=1` before the
second PCI claim. Collect it alongside `exit.log`. A checkpoint alone
is incomplete. Stages 1 through 13 cover the first claim, stage 20
saves the checkpoint, and stages 21 through 33 cover the second claim.
If startup stops, capture the last numbered line.

Each synchronous attempt checks a three-second budget at delay requests
and every 256 register, configuration, delay or clock callbacks. Four
million such callbacks also stop the attempt if the clock stalls. On
timeout the driver records the last step and register, skips further
STA calls and returns to the PCI owner for teardown. The private
image also tests a timer interrupt before probing the card. Require
`air-bcm4360: timer_escape=1` in both VM exit logs. The test confirms
that an ordinary kernel call survives the deadline, a CPU loop in a
separate test section is interrupted, and another call completes.

On the Air only, the same guard around `wlc_up` uses 300 timer ticks.
It permits a timeout return only from the linked STA code range. Normal
timekeeping and interrupt acknowledgement continue. The periodic timer
does not switch tasks during this call. The card still cannot bus master
or signal INTx. Steps 291 through 298 report the first observed core
operations, including packet setup and return from `wlc_init`. Those
markers can appear out of order. Within step 297, steps 2971 to 2974
mark 2, 16, 32 and 64 mapped packets. Step 2975 holds a queue update,
2976 reports a rejection and 2977 reports a verified fill. A verified
fill does not establish device consumption. A blocked bus access or a stall with
interrupts disabled may still require a manual restart.

#### Air BCM4360 bounded receive service

On Air7,1 build `make -j2 test-air71-receive air71-receive` and stage
with `--air-bcm4360-receive` and the local desktop volume. Rehearse the
exact release through both Q35 paths. This unit uses one fixed-channel
batch. Require channel 161 readback, the queue and PCI checks below,
and a saved attach checkpoint before enabling bus mastering. The polling
loop stops at eight or more completions, 8,000 polls or one second.
There is no scan, deferred service, refill, transmit or connection.
The state machine must stop RX, disable bus mastering and restore the
filter before inspecting the frames. Require at least one valid beacon
FCS, zero TX mappings, 256 RX mappings and matching unmaps, zero live
resources, a reserved DMA pool and `phase=received retired=1 ready=1`.
Check both PCI handbacks for 0x0402 and verify Ubuntu Wi-Fi recovery.
A quiet window or bad checksum alone cannot establish reception. On an
uncertain stop, photograph the last screen and restart into Ubuntu.
After accepting single-batch reception and Ubuntu recovery on Air7,1,
build `make -j2 test-air71-sustain air71-sustain`. Stage the separate
`--air-bcm4360-sustain` image with the same desktop volume and repeat
both Q35 boots. Keep the workspace and AC attached. The receive window
on channel 161 may run for 45 seconds. This uses the fixed-channel
queue service below. No scan, transmission or credentials are enabled.
Allow a minute at the listening message before photographing a stall.

Require `phase=sustained retired=1 ready=1`, a valid beacon FCS in the
initial sample, repeated service, verified buffer reuse and at least
`ring_slots + 16` replacements. Validate the final producer and timer
readbacks below. The initial 256 mappings plus refills must equal
both RX mappings and unmaps. Check zero TX mappings, no remaining
driver resources, restored MAC control, stopped RX, a fenced device,
reserved pool and both PCI handbacks. A short run with clean shutdown
is incomplete. Record its counters and verify Ubuntu recovery.

For Air7,1 passive discovery after a clean sustained run, build
`make -j2 test-air71-discover air71-discover`. Stage the separate
`--air-bcm4360-discover` image on the same desktop volume. Repeat the
EFI checks on both paths. Leave AC and the workspace USB connected.
Expect a saved attach checkpoint, a wildcard passive scan with a 15 s
receive budget, automatic teardown and reboot. Photograph a stall
after one minute. No credentials, probes, join or policy writes.

Check passive readback, two or more distinct allowed channel visits,
partial events, return to the home channel and balanced empty TX queues.
Compare allowed and sampled channel counts by band. Polling can miss
dwells. Reconcile version 109 records with accepted observations and
stale, unlisted or invalid entries. Compare anonymous `air71-ap` rows
with the verified paged snapshot by channel, visibility, conflict,
privacy, RSN, WPA and PSK/CCMP candidate counts. Negate nonzero
`dbm_magnitude` values for dBm. Zero means unavailable. Require a
measured signal, no overflow and successful catalog removal. Retain
only anonymous receipts. Advertisements do not establish connectivity.
Require the same RX mapping balance, timer checks, filter restoration,
PCI handbacks and clean shutdown as above, with no ring wrap requirement.
Verify `phase=discovered retired=1 ready=1` and Ubuntu recovery.

For Air6,1 DMA trials inspect `pcie_entry`, `isolated`, `ack`,
`baseline` and `detached` in the attach checkpoint. Only identical
0x12 or 0x13 entry and isolated values allow ack=2. Verify exact
readback and require bits 0x2e clear from baseline through `pcie_final`,
including `pcie_reclaim`, `pre_listen` and `pcie_status`. Keep the
last successful release on a retry with `--keep-previous`.

The receive, held TX, single-probe and association profiles request PCI bus
mastering. Select `--air-bcm4360-receive` for passive discovery.
Stage each separately and verify both paths on the exact release. Q35
must refuse before opening the receive window. The Air repeats the
attach and radio checks above, initially holding the receive producer.
The Air6,1 and Air7,2 receive builds request a passive network scan, with no
transmit mappings, credentials or association. Earlier fixed-channel
builds tried channel 161 when listed by the board. Their wrap and
beacon checks remain in the host model.

Require idle, empty transmit queues with registered ring addresses,
no other active RX channel, a matching 16-bit idle position and a full
producer address exactly 4096 bytes above the validated RX ring base.
For builds reporting `ring_live`, verify five to 32 live coherent
allocations, including one covering all 256 RX descriptors and one per
active TX queue. Require `tx_heads=0xf` before enabling DMA. Each TX
head needs two empty descriptors in its own registered allocation.
The `rings` counter counts successful allocations over the session,
including retries. It must equal `ring_live + prior_frees` at startup
and `total_frees` after detach. The absolute count can vary.

Read all six words of each secondary RX bank at the held producer and
again after startup. Require stable readings and disabled queues.
The matched rev 42 Air also allows a candidate unmapped suffix only
when all 24 words in positions 2 through 5 read as all ones both times,
STA never wrote there, RX1 is disabled and the primary RX and TX checks
pass. Verify `aux_changed=0`, matching `aux_ones` and `aux_holes` masks
of zero or 0x3c, and no pending, unsupported, fatal or nonfatal PCIe
status before mastering. Review the five `secondary=` records on failure.

Require a running station MAC without general promiscuous capture. Set
only the beacon filter bit (bit 20 in D11 MAC control), verify readback
and enable PCI bus mastering with 256 verified packets. Poll at most
360000 times with 100 microsecond delays. Passive scans have a 15-second
limit including quiet channels. Fixed-channel wrap tests have a 45-second
limit and an 8000-poll idle limit between rounds. After one new completion
during scanning or eight during the fixed-channel test,
poll the interrupt routine and run at most four deferred calls under
the startup watchdog. PCI INTx stays masked. Require in-order unmaps
of completed packets. Hold refill requests until the entire live span
matches distinct mappings in posting order and the card still shows
the prior producer. A wrap requires a consistent full producer address,
power-of-two ring size, sufficient allocation and the end marker on
the last descriptor. A backwards reader must not exceed the number
of outstanding packets when interpreted as a wrap.

Only completed, unmapped and released receive packets from earlier
rounds qualify for reuse. Clear each packet before reuse. Service due
timers from the beginning of a scan or after two fixed-channel rounds.
Run these on the same guarded owner, with at most
eight callbacks per pass. Never advance queues from timer callbacks.
Suppress a 32-bit RX producer repeat only when the count of posted
packets, last published address and hardware readback agree. Require
the full address or the exact register value. Reject aliases with
different high bits. Recheck the queue, reader, MAC and live span when
the callback returns. Check that `timer_requests` equals `repeats`.
For a nonzero count verify the last `expected` address using
`at_refill` in place of `refilled` in the producer calculation below.
The `readback` must match that address or its low 16 bits and `value`
must match the address or the readback.

Require exact agreement with the previous listening MAC readback
before each callback. The passive scan request and guarded timer or
deferred processing during the scan may change D11 WAKE (bit 26)
and GMODE (bit 31). Read-only queries and fixed-channel callbacks
have no such allowance. After validating the live queue, reader and
descriptors, reapply the temporary beacon filter only if it was lost.
Set bit 20 on the current control word, preserving both STA bits, then
verify readback. Reject changes to any other bits. Never refresh after
a failed call or on a changed descriptor.

Check that `timer_mac` is `timer_return` with bit 20 set. Require
`filter_refreshes` at most `timer_calls` and a nonzero count when
the last timer cleared the filter. For passive discovery, verify that
`changed` contains only observed scan bits (mask 0x84000000), with
`delta=0`, `scan_channel=0` and `hw_channel` equal to the starting
channel before accepting results. On a failed scan with a known
outstanding WAKE or GMODE change, stop RX, fence PCI and remove only
the temporary filter before vendor teardown. This does not count as
full MAC restoration. When control cannot be verified skip vendor
teardown and reserve the pool until reboot.

Do not permit TX mappings, TX producer writes or STA changes to PCI
configuration during live service. For a passive scan, record the four
enabled TX rings and their original control words before granting DMA.
Only a full-width request at scan start or in guarded service may toggle
the suspend bit (D64_XC_SE, bit 1) of one of these empty queues.
The owner verifies all four original ring bases, idle readers at the
empty producers, error status and control words before and after a
change. Reject flushes, resets, changes to any other bit and writes
during read-only queries. Suppress exact repeats. Require balanced
`tx_suspend` and `tx_resume`, `paused=0` and `mapped_tx=0` before
accepting discovery. Inspect the last offset, request, control readback
and queue state on refusal. The public brcmsmac
[scan mute sequence](https://github.com/torvalds/linux/blob/master/drivers/net/wireless/broadcom/brcm80211/brcmsmac/main.c#L2234-L2308)
and [DMA controls](https://github.com/torvalds/linux/blob/master/drivers/net/wireless/broadcom/brcm80211/brcmsmac/dma.c#L1092-L1114)
describe the reference behavior. The Air must confirm the actual request.

In fixed-channel mode stop after at least 16 replacements
beyond a complete reader circuit. Always stop on timeout or refusal.

For each passive scan, set passive mode and require readback of one
before submitting the SSID filter or empty wildcard. Run each STA ioctl under the timer
guard. Poll the scan channel, require a visit to an allowed channel
followed by return to idle and check any completion event for errors.
Require `passive=1 scan_phase=6`, zero scan error, at least two distinct
channel visits and `scan_complete=1`. The last marker describes retrieval
of a bounded list. It does not establish coverage of every channel.
STA 6.30 defines scan event status 8 as PARTIAL in `bcmevent.h`.
Preserve that observation even if a later event reports success.
When `partial_events` is nonzero, label results partial and require at
least two consecutive idle polls on the home channel with the original
control state. Every event status other than 0 or 8 ends the attempt.
Neither a partial event nor a successful event alone permits publication.

Begin result retrieval with 16 KiB. Double the buffer on an explicit
short-buffer response up to 64 KiB. Permit up to eight busy or not-ready
retries. Recheck the home channel before each attempt within the original
deadline and clear all previous bytes. Validate the version 109 list length, count and each
variable-length record before using its information elements. Reject
cached rows, invalid identifiers, unsupported channels and inconsistent
SSID or channel information. Clear the scan buffer after use. Require
the stale, unlisted, invalid and excess counts to sum to the rejected
count. Sum the two band visit counts separately from access point counts.

The three read-only station queries check `WLC_GET_WSEC`, `wpa_auth` and
`sup_wpa`, in that order. Match bits 0 through 2 of `readable` to zero
return codes. A missing setting is recorded separately from scan failure.
These checks never install a key or request a connection. A readable
setting alone cannot establish WPA support.

For builds with `policy_step`, require WSEC and wpa_auth read access and
an explicit NOTASSOCIATED result from GET_BSSID. Under the same guard,
apply WPA2 PSK (0x80) and AES (4), then read both back. Restore both
original values in reverse order even on an ordinary ioctl error. Verify
both originals and require NOTASSOCIATED again. A guard refusal stops
STA calls immediately and requires hardware teardown. Require step 4,
zero policy and restore errors and both verification bits set. A failed
policy with verified rollback can still produce a valid discovery list.
The probe uses no SSID, key or transmit mapping.

For builds with `focus_complete`, run the configured Home filter first
when channel 161 is allowed. Save that list separately and clear scan
progress before the wildcard pass. Both passes share one RX window,
one 15-second deadline and cumulative queue and MAC counters. Require
independent channel excursions, return to idle, event checks, bounded
retrieval and clean teardown. Neither pass may map a TX packet.

Check the first 32 bytes of each of the four TX descriptor queues before
enabling DMA and after fencing. Require four distinct coherent allocations
separate from the main RX ring, enough room for two descriptors and all
eight words zero in each. The minimum available bytes describe allocation
space only. Older focused builds required `station_identity=3` and
combined three query outcomes into one error field.

For builds with `station_samples`, configure infrastructure mode and
open system 802.11 authentication with bus mastering off. Both setters
must succeed. Use the pinned AMD64 `wlc_pub.h` prefix and verify pool
bounds, owner, unit and D11 revision. Require three stable unicast
address samples before, during and after the WPA2 PSK/AES trial.
`station_identity=7` requires all three samples. In `sources`, bits 0
through 3 describe successful GET_INFRA, GET_AUTH, named auth and
cur_etheraddr reads. Check each return code separately. Only -23
(unsupported) permits a missing optional read. Require at least one
authentication getter, agreement among supported reads, and the same
source mask on each pass. The public address is mandatory. A successful
infrastructure setter establishes the configured mode when its legacy
getter is missing. The mode alone cannot establish an association.

Use only CPU-owned copies of both lists for the live preparation.
Require an exact SSID match on the configured channel, no conflicting
advertisements, and a supported RSN element that fits the WPA2 handshake
peer. Pick the strongest eligible filtered result. The wildcard list
may omit that AP but any matching BSSID must agree. Require
`live_peer=1` with the policy installed. After retirement, independently
rebuild and compare both addresses, RSN element and 50-byte request.
Require `join_prepared=1`. Check the local STA 6.30 `wl_join_params_t`
layout without tail padding. Erase both lists, the station address and
the request. The receive profile never calls SET_SSID. Only the retired owner may publish
the read-only list.

Keep a private copy of the first eight completions before processing.
Stop RX, fence PCI, check pending transactions and restore MAC control
before parsing the sample. A timeout during service must stop and fence
the device without reentering the interrupted driver. Exposed memory
remains reserved until reboot. A silent channel is inconclusive.

Require `phase=received retired=1 ready=1` for the receive path. For live
service require at least one new completion per scan round or eight per
fixed-channel round, one to four
deferred calls per round, `service_gate=6 more=0`, equal consumed and
refilled counts and 256 plus the refills in both mappings and unmaps.
Require sufficient `available_bytes`. Before a scan producer wraps,
`ring_slots=0` and both positions use absolute counts without modulo.
For a wrap require `ring_slots` of 512, 1024 or 2048. A fixed-channel
wrap test also requires nonzero `recycled` and `timer_calls` and at
least `ring_slots + 16` consumed. Check the final producer at the base plus 16 times
`(256 + refilled) % ring_slots` and the reader at the low 16 bits of
the base plus 16 times `completed % ring_slots`.
Require zero RX errors and `stopped=1 fenced=1 reserved=1`.
The earlier `unchanged=1` describes the check before publication.
Require `restored=1`, matching MAC control before and after, and
`checked_frames` equal to the smaller of eight and the completed count.
Check lengths against buffer space after the receive offset. A nonzero
`beacon_fcs` independently confirms a broadcast infrastructure beacon
with a matching checksum. DMA completion alone does not establish
beacon reception or association.

For passive discovery, use the STA scan records only after clean
retirement. Check that the two band counts sum to the published row
count. For `catalog_pages`, check every 24-row page against one immutable
owner and require no overflow. The 64 KiB result buffer holds at most
511 minimum-size records. The first page prioritizes distinct visible
names, WPA2 PSK/CCMP compatibility and stronger RSSI, with space for
each observed band. Additional pages are kernel-only. Check the first
page band and candidate counts against the entire list and require a
stale read after removal. The raw FCS sample is independent. For fixed-channel discovery,
verify that only FCS-valid beacons reach the common decoder. Count distinct access points by BSSID. Preserve hidden
names and flag conflicting observations, including changed RSN elements.
The `psk_ccmp` count covers visible, nonconflicting advertisements that
meet the existing WPA2 PSK/CCMP policy. It does not confirm a connection.
No SSIDs, BSSIDs, raw information elements or credentials enter the logs.

Require `irq_polled=1 claimed=1 deferred=1` for live service.
After detach and PCI restoration require a nonempty cache,
`decoded + rejected == records` (or `beacon_fcs` for fixed-channel
discovery), `networks <= decoded` and
`service=1 snapshot=1 removed=1`. Verify the read-only snapshot through
the same service as Settings, then require a stale owner after removal.
This profile returns automatically without launching Home.

#### Air BCM4360 held transmit request

Use `--air-bcm4360-tx-hold` alone with the private desktop volume.
On Air7,1 first verify successful passive discovery and check that
Ubuntu's current network matches the configured Home name and channel
161 without recording the name or address. Use
`make -j2 test-air71-tx-hold air71-tx-hold` and the Air7,1 workspace
`6ADA-85BB`. Keep AC and USB connected for the automatic trial.
Require the saved attach checkpoint, two passive scans, restored receive
filter, both PCI handbacks, balanced mappings, catalog removal and Ubuntu
Wi-Fi recovery. If the configured peer is missing, record the incomplete
attempt. Never substitute another network.
On Air6,1 require a successful passive trial with a live peer matching
the configured Home network on this unit. Preserve that release for
recovery.
Both Q35 paths must identify the held trial, refuse the missing board,
save the result and return. On the Air require the same attach, scan,
station, live peer, replay and restoration checks as the receive trial.
After both passive scans, the driver submits the 50-byte SET_SSID request
under the verified WPA2 policy. It services timers and RX for up to two
seconds waiting for the first transmit proposal. No password is needed.

Require one TX mapping from the owning packet and one attempted 16-byte
producer advance on a registered queue. The MMIO wrapper suppresses
the write. Check the descriptor address, flags, length, empty next slot
and a single recognizable open system authentication request to the selected
AP or directed probe for the configured SSID. Verify the station source.
Only the held queue may have a nonzero descriptor after fencing. The
hardware producer and reader must stay parked on all four queues.

Require cancellation (success or -17 with independent idle checks), return
to the original channel, an unassociated station and exact policy rollback.
Require `join_phase=5`, `tx_held=1 checked=1 parked=1 maps=1 unmaps=1 released=1`,
one more unmap than RX mappings and `phase=tx-held retired=1 ready=1`.
A watchdog escape fences DMA without calling the interrupted driver again.
A held request proves neither transmission nor association.

#### Air BCM4360 single directed probe

Stage `--air-bcm4360-probe-once` with the private desktop volume.
On Air7,1 require the successful held request on the same adapter and
the active Ubuntu Home network on channel 161. Build
`make -j2 test-air71-probe-once air71-probe-once`. Use the Air7,1
workspace `6ADA-85BB`. Check the adapter and network again before
arming a single boot. Require live channel 161 with either no scan
channel or a scan on 161. After teardown, require the original
startup channel, which may differ from the probe channel. Let Ubuntu
return automatically. Do not repeat the boot to obtain a reply.
On Air6,1 require the successful held trial and confirm the active Ubuntu
network and channel still match the Home configuration before launch.
Verify the single-probe banner, missing-board refusal and saved return
on both Q35 paths. On the Air, keep the workspace drive attached and
stay near the configured Home network. This trial transmits its SSID
over the air. It uses no credential and never starts Home.

Repeat the held trial through the first intercepted producer request.
Admit only the observed queue 3 probe with a 128-byte header and
269-byte total length. Revalidate the descriptor, packet, bounded
information elements, allowed channel 161 and all four idle queues
immediately before publication. Only the polling owner advances the
producer by 16 bytes. No STA callback runs during the 25 to 50 ms
observation window. An unconfirmed transfer requires a PCI fence,
reserved buffers and no further STA callbacks.

Check `probe_sent=1 consumed=1 gate=7`, an aligned initial producer,
the expected 16-bit advance and an idle reader at the new producer.
Require cancellation, original channel, security restoration and all
mappings retired as in the held trial. Inspect only frames completed
during the sampled interval, after RX shutdown and PCI fencing.
Require at least one FCS-valid probe response to the station from
the selected AP with matching SSID and RSN element. A silent AP
cannot establish a successful exchange. Accept only
`phase=probe-reply retired=1 ready=1`.

For incomplete runs, probe gates 1 through 3 cover request validation,
channel readback and final checks. Gate 4 covers the TX advance,
5 the ending RX reader sample and 6 the shutdown before inspection.
The request check tracks profile and mapping, allocation, descriptor,
header, frame flags and element bounds in steps 1 through 6. Step 7
means the format passed. Candidates count possible frame offsets,
responses count valid checksums and addressed responses also require
the expected peer and station. Only aggregate evidence is logged.

#### Air BCM4360 association and disconnect

Stage the private desktop volume with `--air-bcm4360-associate`.
On Air7,1 require a verified channel 161 probe reply and clean shutdown.
Build `make -j2 test-air71-associate air71-associate` and stage on
`6ADA-85BB`. Confirm the onboard adapter is connected to the configured
network on channel 161 in Ubuntu before arming. Keep AC and the workspace
USB connected. Expect a saved attach checkpoint, a bounded management
exchange and automatic return to Ubuntu. Verify the original channel,
station policy, filter, PCI command and Ubuntu link after the run.
Check both response status fields individually and match all TX mappings
against the completed frame count. Record any blocked stage separately
from the disconnect result.
For Air6,1 require a successful single probe and the same configured
network and channel. Preserve that release as recovery.
Require the association banner and missing-board refusal on both VM
paths. Ordinary Home must reject the token. Keep the Air near the
configured Home AP on channel 161. This unattended trial can transmit
the network name and management frames, then disconnects without
installing keys or bringing up IP.

Use the same initial directed probe and verify the reply in the
completed, still-mapped span before the first deferred service can
recycle it. The single-probe trial inspects that span after shutdown.
Do not advance the association if the peer, station, SSID, RSN element
or checksum differs. Recheck the descriptor, packet and channel before
each publication. Only queue 3 can advance, one descriptor at a time.
Permit up to five probes including the first, three open system
authentication requests, three association requests with PSK/CCMP
and one optional departure frame. Stop after two seconds of service
or 20,000 polls. Interrupts with only TX status must leave RX unchanged.

For builds reporting `link_auth_format`, require either format 1 (30-byte
open system request) or 2 (the same request followed by the pinned STA
v2 Broadcom element). Both require algorithm 0, transaction 1 and status
0. After the 128-byte hardware header, allow exactly one optional 11-byte
element with tag 221, length 9, OUI 00:10:18 and version 2. Reject legacy
versions, other elements, truncated data and trailing bytes. Require
`auth_check=5 blocked_stage=0`. Checks 1 to 4 identify a mismatch in
fixed fields, element framing, vendor or version respectively. A blocked
frame on a verified idle queue stays unpublished during cancellation.
The attempt still fails even if policy and channel restoration succeed.
Descriptor or DMA ownership failures retain the immediate stop and fence.

For builds reporting `link_primary`, require 161 and one check per
published authentication, association and departure frame. The initial
and repeated probes stay on channel 161. After probing, require an idle
scan. Accept 161 directly at 20 MHz. Wider channels require `0xd99f`
for center 159 at 40 MHz or `0xe39b` for center 155 at 80 MHz. Hardware
and target channel samples must remain stable across the STA chanspec
query. Check `spec_error=0`, `conflict=0` and corroborate the width with
the selected survey record at that width or wider, or a matching probe
reply advertising HT primary 161 and VHT center 155. Earlier builds
require the STA query itself to return the matching word.

For builds reporting `link_txspec`, require the wide channel word in
the queued packet before and after the queries. The
[D11 AC long header](https://github.com/RMerl/asuswrt-merlin/blob/master/release/src-rt-7.x.main/src/include/d11.h#L1302-L1347)
occupies the last 124 bytes of the 128-byte prefix in the trial model.
Verify that assumption against the initial probe on hardware. Require
long, nonaggregated headers, probe spec `0xd0a1` and matching frame
length conventions (both include four FCS bytes or both omit them).
Reject a changed header, unreadable STA word or a different sideband.

The STA setting may remain at `0x1001` only if the radio started on 1,
the pre-join read returned that exact value without error, both the
survey and the packet specify `0xe39b`, and the matched probe reply
confirms 161 and 155. Count these transmissions in `home_checks`, even
if the setting changes to the packet channel by the next frame. A
blocked proposal at check 6 never counts as a successful transmission.

For builds with `link_leave_reason`, allow up to 100 ms of receive
service after the matching BSSID readback, within the existing two
second exchange limit. Stop early on a peer EAPOL frame matching the
shared WPA2 message 1 format. Check `m1 <= eapol <= delivered`. A count
of zero is allowed for the association trial. No credentials, nonces or
key material are stored in the log and no key response is sent.

When associated, request disassociation with reason 8. If STA proposes
a departure frame, require subtype 0xa0 with reason 8 or 0xc0 with
reason 3 per the pinned STA proto/802.11.h. Require 26 bytes after the
hardware header and `peer_mask=3` (destination and BSSID both match).
Recheck channel and descriptor before publication. Keep a rejected
frame parked through rollback and fail the trial. After a transmitted
departure, allow at most 200 service polls over 20 ms for STA to unmap
and free it before retuning. Require `released=1`. A free during teardown
alone cannot satisfy this check. With no proposed departure, expect
zero reason, peer mask, drain polls and release flag.

Require valid, successful peer authentication and association responses,
a matching STA GET_BSSID and a disconnected readback after cancellation.
Require `link_stage=7`, `check=8`, equal queued, published, finished,
freed and TX mapping counts, complete RX retirement and
`phase=associated retired=1 ready=1`. Compare the initial probe interval
against the later refills. Check channel return, policy restoration and
the public station address again. Received EAPOL frames are counted and
released without retaining contents or replying. Association alone
does not establish WPA2 authentication or network access.

On failure, link stages 1 through 5 cover the initial response, deferred
service, timers, TX publication and BSSID verification. Stage 6 starts
cancellation. The frame checks cover the active policy, mapping,
descriptor, header, permitted frame type, channel and hardware readback.
Record the last check and verify that PCI mastering was disabled before
any new trial.

#### Air BCM4360 WPA2 peer verification

On Air7,1 run `make -j2 test-air71-wpa-proof air71-wpa-proof` and use
the verified workspace 6ADA-85BB. Confirm the network on the built-in
display. Enter the password only at the hidden US-layout prompt.
An empty Return or two minutes without submission skips the check.
Keep the prompt out of photos. Check the saved attach checkpoint,
channel 161, both outgoing handshake completions, verified M3 and
key installation. Report encrypted reception only when a protected
frame passes CCMP verification. A quiet window leaves this unconfirmed.
Verify key removal and erasure, disconnect, policy and filter restoration,
zero outstanding mappings, driver detach and Ubuntu reconnection.

Use the association procedure with `--air-bcm4360-wpa-proof` as the sole
trial profile. Both Q35 paths must show `WPA2 trial` and retire the
unsupported board before reading any Wi-Fi input. On the Air, keep AC
and the workspace connected. Expect an automatic return to Ubuntu.
Never put credentials in chat, a launch command, a serial monitor or logs.

On Air6,1 use the local keyboard prompt only. Confirm the displayed
network is yours before typing. Use the US layout and press Return.
Empty Return or two minutes without completion skips the check. This
profile bypasses automatic file input and runs one handshake without
IP traffic. Require `phase=handshake-complete retired=1 ready=1` and
check key removal, erasure and disconnect. Keep the association release
as recovery. After acceptance, the Air6,1 `--air-bcm4360-check` trial reuses the
hidden local prompt with the configured Home network. Bypass automatic
file input. Verify `boot_framebuffer=1`, three lease cycles, two client
exits, the gateway echo workload and all eight USB files. The client
issues eight HTTP GETs to example.com. Keep AC and USB connected and
allow the three-minute Home deadline plus time for shutdown. Require
at least two completed framebuffer uploads per connection and
`boot_framebuffer_closed=1`. These uploads do not measure scanout.

After the automated check, use `--air-bcm4360-home` for interactive
Settings on Air6,1. Keep AC and USB attached. Enter the password only at
the hidden SrvrOS prompt using the US keyboard layout. This profile uses
the configured network and does not save credentials. In Settings,
connect while moving the pointer, disconnect, wait for Disconnected and
reconnect while dragging Settings. Once Connected, leave Wi-Fi on and
choose **SrvrOS > Return to console**. Verify two cleared and scrubbed
lease epochs on the same worker, `exit_connected=1 epoch=2 stopped=1
cleared=1 retired=1`, display closure, clean controller return and Ubuntu
driver recovery. A second explicit Disconnect tests manual cleanup and
leaves the exit-while-connected check outstanding. This profile runs
without automated HTTP requests or USB test samples. This profile restricts selection
to the configured peer.

For an opt-in Air6,1 session with the native Haswell presenter, battery
supervisor and normal services, build `make air61-wifi test-air61-wifi`
using the local STA dependency. Stage with `--desktop-volume UUID
--air-bcm4360-desktop`. Verify the v6 Home image in the same sustained
drag and missing-workspace fixtures used for v5. A VM must never reach
the password prompt or attach the card. On hardware, empty Return
continues offline. Otherwise open Wi-Fi in Settings, connect, drag the
window, check the brightness and volume keys and inspect Sensors.
Disconnect and reconnect, idle for 30 seconds, drag again, then exit
with Ctrl+Alt+Esc while connected. Require both the radio exit receipts
above and native Home service retirement, adaptive wake and full display
handback. Keep the proprietary image and logs local.

For unattended Air7,2 trials the local Ubuntu launcher uses
`tools/air_bcm4360_key.py` with the verified private proof image.
Run `make test-air72-bcm4360-input` with Python cryptography installed
to exercise the writer and kernel reader together using synthetic data.
The launcher reads a user-owned mode 0600 file with one 8 to 63 character
printable ASCII line, preserving spaces. It derives the PMK for the
configured Home SSID locally. After launch confirmation it writes
`srvros-work/air-wifi-<release>.bin` exclusively on the validated workspace.
The 72-byte AES-wrapped record contains a random block, the 16-character
release ID and the PMK. Each private kernel link generates a wrapping key.
Keep this kernel and its backups private. Anyone with the image and a
recovered matching record can obtain the network key. Deletion does
not securely erase flash or prevent replay of a saved record.

After clean attach, require exactly one `Automatic Wi-Fi input consumed.`
message. The driver checks the wrap and release, deletes the record,
flushes the workspace and generates a fresh handshake nonce before
starting the radio. Verify the record is absent on the read-only return
mount. Invalid records and removal or flush failures stop the attempt.
If no record exists, the hidden local prompt still accepts the same
password format on a US keyboard. Empty Return or a two-minute timeout
skips the check. A skip provides no WPA2 or DHCP evidence.

For the earlier build reporting `agg_mode`, the private STA instance must disable
TX aggregation (`ampdu_tx=0`, mode 1) or require manual block-ack setup
(`ampdu_manual_mode=1`, mode 2). Both controls require the interface
down. The setting belongs to this instance until detach. Check for
`checks=2` from pre-up readback and the live pre-send readback,
zero manual and live errors, and a TX error only in mode 2. Require
`addba=0`. A directed 33-byte action frame with category 3 and action 0
sets this diagnostic. All action frames remain blocked. If the live
read fails, expect cancellation without message 2. If neither control
can be verified before startup, the radio should stay down.

Builds reporting `ba_sequence` instead allow one immediate Block Ack
setup request (ADDBA) from the same send call as message 2. Require
queue 3, a directed 33-byte action frame for the selected peer, category
3, action 0, a nonzero dialog token, no fragmentation and a window of
1 to 64. The traffic identifier must match the QoS response. Both
descriptors must pass frame and channel checks before either is sent.
When sharing a ring, the data descriptor immediately follows the
request. The producer advances one slot at a time. On rejection the
Block Ack check distinguishes frame shape (1), addresses (2), action
type (3), dialog token (5), policy (6), traffic identifier (7), window
(8), fragment (9) and a changed proposal or unexpected stage (10).

Require all association and teardown checks, plus one extra TX mapping,
channel check and release per additional frame. Without ADDBA, require
zero sequence, check, tid, window and sent fields and at most 13 TX
packets. With ADDBA, require sequence equal to probes plus authentication
and association requests plus one, `check=4`, `sent=1`, and `tid` equal
to `m2_tid` in 0 through 7. Count up to 14 TX packets before any
Block Ack Request (BAR).

Builds reporting `bar_sequence` can send one additional 20-byte BAR
on queue 3, taking the maximum to 15 TX packets. Require the peer's
ADDBA response with valid FCS, matching addresses and dialog token,
success status, immediate policy, same traffic identifier and a window
of 1 through the requested size. A published BAR requires `reply=5`,
`check=6`, a sequence two after the outgoing ADDBA request, an advance
smaller than the negotiated window and `sent=1 released=1`. The advance
uses 12-bit sequence arithmetic. Require zero BAR sequence, check,
advance, sent and released fields when no BAR was proposed. The driver
must wait for all releases before verifying message 3, even if it
arrived in the same interrupt as the setup response.

On failure, reply steps 1 through 4 identify token, status, policy or
traffic identifier, and window checks. BAR checks 1 through 5 identify
frame type or queue, addresses, control bits, missing setup response
and sequence checks. Never use packet length alone to identify a BAR.

Only queue 3 and the recorded response queue may have used heads.
Check the per-queue completions when they differ. Require
`rx_result=1 m2=1`, queue 0 through 3, `check=4` and
1 to 10000 polls. With the original 22-byte station IE the expected
length is 153 bytes for kind 8 or 155 for QoS kind 0x88. The lengths
exclude the 128-byte TX header and FCS.

Builds reporting `station_ie` bind the actual association RSNE to the
message 2 MIC. Require a stable, single-suite PSK/CCMP station IE of
20, 22, 24 or 28 bytes. Add 131 or 133 bytes respectively for plain
or QoS framing. The default IE indicator can only be set for 22 bytes.
Keep the AP advertisement separate for message 3 verification. Check
`make test-wpa2-handshake-differential` for independent synthetic MICs.

Require at least one valid first message via STA and one third message
via STA or the native RX path. Earlier trials require both via STA.
The native path checks FCS, FromDS addresses, frame type, fragmentation
and LLC/SNAP before accepting a candidate. If both paths deliver message
3, require identical bytes. Reject conflicts or peer departure before
verification. A peer departure reason is diagnostic only. The supplicant
checks the third message against the selected peer, nonce, replay
counter, MIC, wrapped key data and negotiated RSN parameters.

Stage 8 covers the WPA2 exchange. Require
`proof_released=1 m3=1 verified=1 erased=1` and a clean disconnect.
Earlier releases stopping at message 3 require `proof_step=7`,
`installed=0` and `phase=peer-verified retired=1 ready=1`.

Builds reporting `m4` install the session keys in the private SrvrOS
CCMP object after message 3 verification and before generating the
99-byte final EAPOL response. The keys stay outside STA and its DMA
arena. Require `installed=1`, `proof_step=11`, `m4=1`, the same queue
and frame type as message 2, 131 bytes for plain or 133 for QoS,
`check=4`, 1 to 4000 polls and `released=1`. Count one more mapping,
channel check and release, at most 16 transmissions in all. Check for
`ccmp_active=1 removed=1 repeat_m3=0` and
`phase=handshake-complete retired=1 ready=1`. Step 7 precedes software
key installation, 8 covers message 4 submission, 9 waits for release
and 10 covers activation. A release after the PCI fence cannot pass.

For message 4 builds without DHCP, a local handshake can finish on a
quiet network. Count authenticated
reception only with `valid=1` and at least one checked protected frame.
At most eight candidates are checked within the original association
deadline. No plaintext is published and this check sends no IP traffic.
Do not collect packet dumps. Network access requires separate testing.

#### Air BCM4360 encrypted DHCP

For Air7,1 run `make -j2 test-air71-dhcp air71-dhcp` and stage only
`--desktop-volume 6ADA-85BB --air-bcm4360-dhcp`. Check both VM boot
paths for refusal before the password prompt. Follow the local input
instructions above. The hardware test uses channel 161 and permits only
DHCP data over the encrypted link. Check for no DNS queries, no ARP
requests and no network worker. Count any block acknowledgement control
frames separately when reconciling TX completions. Confirm reason 8
disassociation or reason 3 deauthentication, key removal, zero active
mappings and both PCI handbacks. The client clears its local address
without sending a DHCP Release.

Builds reporting `dhcp_registered` extend the same opt-in WPA2 recipe.
The DHCP-only build requests a lease, clears its IP configuration and
returns to Ubuntu. The stack must defer its first device selection until the radio
has completed message 4. The two-second DHCP window allows one Discover
retry. Use `make test-air72-bcm4360 test-wpa2-ccmp test-net-dhcp-retry`
and `make test-wpa2-ccmp-differential`. The fixture generator
`tools/air_bcm4360_dhcp_fixture.py` uses synthetic keys and an independent
AESCCM implementation for both directions.

Check all handshake and retirement requirements above. For each data
TX require a new packet number, the same queue, type and TID as message
4, a full D11 header, a fresh channel check and release before reuse.
The held packet contains only a zero-filled body after SNAP. The owner
replaces the entire MPDU with the same-length protected frame before
moving the producer. A stalled reader must stop the transfer and retire
the network callback before abandoning the radio core. The frame length
excluding D11 header and FCS is 376 bytes for plain data headers or 378
for QoS. Both use CCMP. Require `data_tx` and `released` equal to the sum
of Discover and Request counts, `check=5`, `fault=0` and at most 19 total
transmissions including disconnect.

Only accept `phase=dhcp-complete retired=1 ready=1` with registration
and admission, one or two Discovers, one accepted Offer, one Request,
one accepted ACK and `configured=1 cleared=1 retired=1`. Require
`dhcp_end=1`, at least two authenticated deliveries and no more
deliveries than decryptions, checks or protected RX candidates.
Only the network stack can accept a lease. A valid CCMP frame alone
does not prove DHCP success. Keep network identities and packets out
of saved logs.

#### Air BCM4360 encrypted ARP and DNS

Builds reporting `route_arp` extend the isolated DHCP trial before
disconnect. Require the same WPA2 and DHCP receipts, including cleanup.
The seven-second network budget covers DHCP, one ARP request for the
next hop and up to three DNS queries for the A record of `example.com`.
Only the DHCP-supplied resolver may answer. The ARP reply must come
from the claimed sender MAC and match the solicited IP and local target.
A local resolver can be distinct from the gateway. Only claim gateway
resolution when `gateway=1`. The test sends no HTTP traffic.

Require `route_arp=1 resolved=1`, one to three queries, `answer=1 dns_end=8`
and `phase=dns-complete retired=1 ready=1`. Count at least four authenticated
deliveries. All protected transmissions must be released. Their count
must equal Discovers plus Request, ARP and DNS query counts, at most
seven. The original DNS trial allows at most 23 total transmissions
including disconnect. Excluding
the D11 header and FCS, the protected ARP request is 76 or 78 bytes and
the final DNS query is 105 or 107 bytes for plain or QoS data headers.
Check the same queue, TID, packet number progression and descriptor
readback as for DHCP. Keep network addresses and answers out of logs.

Run `make test-air72-bcm4360 test-air72-bcm4360-input test-air72-bcm4360-local`.
The synthetic peer covers direct and routed DNS, mismatched ARP, wrong
DNS source, invalid MIC, stale transaction ID and all seven sends with
the first Discover and two DNS replies lost. Regenerate the independent
vectors with `python3 -B tools/air_bcm4360_dhcp_fixture.py` and compare
against `tools/fixtures/air-bcm4360-dhcp.h`.

#### Air BCM4360 peer-initiated Block Ack

The `rxba_seen` build allows at most four additional responses during
the protected data phase, for at most 27 total transmissions. The prior
ADDBA/M2 and BAR checks still apply separately. Only a directed request
from the associated peer with valid FCS and immediate policy can authorize
one held response during that receive callback. Check the peer, token,
TID, status, window, exact body and live channel before advancing the
selected queue. Count each response in the queue and channel totals separately from
protected data. Wait for its release before handing a frame to the stack.

Require `mapped=sent=released` no greater than the valid request count.
A sent response requires `candidate=161`, `proposal=2`, `check=6`,
`status=0`, TID 0 through 7 and a positive window no larger than the
request limit or 64. Proposal codes 0, 1, 2 and 3 indicate no proposal,
ADDBA request, ADDBA response and other respectively. A run without a
proposal may pass DNS but does not verify this exchange on the Air.

The `rxba_fifo` build uses the priority mapping in the pinned STA object.
TIDs 0 through 7 map to FIFOs 1, 0, 0, 1, 2, 2, 3 and 3 respectively.
`make test-air72-bcm4360-local` checks all eight against a test-only copy
of the object. Only a matching inbound ADDBA exchange gets this exception
to the management queue rule. The `queues` and `tids` masks count published
responses only. Verify the corresponding queues were drained before
accepting any residual descriptor bytes during retirement.

During protected data service, keep up to 16 ciphertexts in receive
order outside the STA arena. Defer authentication and stack delivery
until control and data TX releases are complete. At capacity discard
the incoming candidate and count it. Require `data_rx` to equal CCMP
checks plus pending ciphertexts and drops. Pending frames cannot exceed
the peak, which is at most 16. A drop requires a full queue. Report any
drops separately. Pending ciphertexts are erased on proof teardown.
The host model includes a peer request during Discover, a damaged burst
followed by a valid Offer, wrap and overflow, all four hardware queues,
and refusal of a priority mismatch.

Run `make test-net-bounded-probe test-net-bootstrap-abort test-net-dhcp-retry`
alongside the Air tests. Terminal software cleanup after transport failure
requires the original failed, idle, worker-free scope and an empty stack.
It removes the address and preserves the failure. It cannot reopen the
connection, grant DMA retirement or prove radio disconnect. A successful
trial still requires the full DNS, disconnect and retirement evidence.

#### Air BCM4360 HTTP

For Air7,1 run `make -j2 test-air71-http air71-http`. Stage with
`--desktop-volume 6ADA-85BB --air-bcm4360-http` and verify both EFI
paths reject other hardware before the local prompt. Use the same
hidden input and automatic return procedure as the DHCP test.
The radio owner handles this single request synchronously. Require
`net_worker=0` and `http_series=1`. Check `route_arp=1 resolved=1`.
If `gateway=1`, DNS already used the router mapping and HTTP must
report `arp=0 resolved=1`. Otherwise require a second ARP exchange
for the router and `arp=1 resolved=1` on the HTTP line. A failed
final transmission must prevent acceptance even if the status arrived.

The isolated WPA2 image with `http_status` extends the DNS trial. After
the first accepted answer for `example.com`, use the existing bounded HTTP
client before any worker starts. Reuse the verified gateway mapping or
resolve the router once if the DNS server was on the LAN. Only the
matching TCP flow on port 80 can reach the stack. The request is a
single GET for / with no credentials or redirect handling. The status
checks connectivity only. Plain HTTP cannot authenticate the server.

The connection deadline is 14 seconds including DHCP and DNS. Allow
two seconds for the SYN and three for response headers. Count up to
13 extra protected sends including optional gateway ARP, SYN, up to
nine ACKs, one GET and the final RST with ACK. This raises the total
limits to 20 protected data frames and 40 transmissions overall. Wait
for TX release after stack delivery and again after terminating the
private TCP slot. Require the original release, channel, receive queue,
disconnect, key removal, IPv4 cleanup and DMA checks.

Accept `phase=http-complete retired=1 ready=1` only with status 200
through 399, `end=6`, a resolved router, one SYN, at least two ACKs,
one GET, one reset and at least two incoming TCP segments. Count each
outbound packet once. No TCP slot may remain at provider retirement.
A reply from another endpoint, bad CCMP tag, partial response timeout,
503 status or missing final TX release must fail. The host model covers
these cases and checks the encrypted handshake, GET, split response
acknowledgments and reset against independent AESCCM fixtures.

#### Air7,1 worker reconnect

Run `make -j2 test-air71-worker air71-worker` and stage only
`--desktop-volume 6ADA-85BB --air-bcm4360-worker`. Check both EFI paths
for board refusal before local input. Leave AC and the workspace drive
connected. Confirm the network and enter the password once at the hidden
prompt. The trial uses two distinct station challenges and disconnects
between two sets of three GETs to `example.com`. It returns to Ubuntu
automatically. Photograph only the final diagnostic line if it stalls
for a minute after input.

Check DHCP, gateway and DNS on each connection. Each series has one
14-second budget starting before DHCP. Require three 2xx or 3xx results
and at least two seconds between flows, with worker polls in each gap.
During a pause the worker can finish control replies and buffered RX.
Require an idle observation within 250 ms of each busy period and before
the next flow. The original deadline and 500-turn limit still apply.
Check the busy tick counts and require `drain_timeout=0`. A timeout,
worker fault or lost ownership must stop the series without a reconnect.
Check one distinct network thread, a maximum of 44 protected transmissions
per association, completed TCP resets and an empty connection table.
After the first three replies the worker injects one local carrier-down
event on an idle poll. Keep the router on. Require the network status API
to report the transition from known up to known down within 25 waits
and under 250 ms, with the worker still running and no open TCP slots.
Require `injected=1 observed=1 lost_stop=1`. A missing event or an
unrelated driver failure must prevent the replacement connection.
The first summary requires a stopped worker, cleared address, retired
keys, restored PCI state and a scrubbed DMA reservation. The provider
remains registered and idle. Only then may a new association reuse the
verified blank reservation. Refuse a changed station, stale key exchange
or different worker identity.

Require `epoch=2 complete=1 same_worker=1 scrubs=2 reuses=1` and
`phase=worker-complete retired=1 ready=1`. Confirm final provider
retirement, zero outstanding mappings, one PCI handback for the initial
attach and one per connection. Verify `loss_armed=0 carrier_down=0` on
the replacement link and normal worker shutdown. This tests recovery
from a simulated device notification with real encrypted traffic.
Home and recovery from an unexpected radio outage remain separate tests.

#### Air7,1 BCM4360 endurance

Run `make -j2 test-air71-endurance air71-endurance`. Stage with
`--desktop-volume 6ADA-85BB --air-bcm4360-endurance`. Verify both EFI paths
refuse the wrong board before input. Keep AC, the workspace drive and the
router connected. Enter the password once in the hidden local prompt.
Allow four minutes after input before photographing a stuck diagnostic
and returning to Ubuntu. Do not include credentials in a photo.

Apply the [worker reconnect checks](#air71-worker-reconnect) with these
timing changes. Require two separate one-minute series with three GETs
to `example.com` per connection, separated by a simulated local link
loss and a fresh WPA2 handshake. Each series must span at least 60 s
with two 30 s gaps. Only the private endurance kernel permits the extra
56 s for resident HTTP. DHCP and DNS keep the 14 s bootstrap deadline.
Refuse further HTTP at the lease renewal point. The radio limit is
71 s per pass including both surveys. Each pair of pauses allows at most
6,500 scheduler waits. Require observed poll progress within 250 ms
throughout each gap and retain the independent 250 ms queue drain bound.

Check both `air71-endurance` records against their series spans and the
second against the final radio time. Require all six successful exchanges,
the worker and address cleared on both passes, final provider retirement,
balanced mappings, key removal, two DMA scrubs, clean PCI handback and
verified exit logs. Verify Ubuntu Wi-Fi after return. This test does
not establish lease renewal, physical outage recovery or Home operation.

For the Air7,1 endurance image, compare the `air71-route` and
`air71-filter` rows by epoch and window. Windows 0, 2 and 4 cover TCP
flows. Windows 1 and 3 cover the preceding idle periods for flows two
and three. An incomplete run reports only the windows reached.
`sealed_syn` counts locally encrypted openers using the pinned next hop.
Use the TX release and mapping totals to check local completion. Neither
counter proves over-the-air delivery.

`ask_local` counts well-formed requests for the leased address addressed
to this station or broadcast, with matching Ethernet and ARP sources.
`router_ask` also requires the known gateway IP and MAC. `broadcast_ask`
is the broadcast subset of that count. `changed` records a conflicting
gateway MAC on an otherwise matching request or reply. These counters
do not update the cache or trigger replies. Compare TCP frames admitted
to the stack with the mutually exclusive rejection reasons. An admitted
SYN-ACK still needs transport validation. Check CCMP open failures and
short or unsupported SNAP frames separately. Report only aggregate counts.

#### Air7,1 gateway replies

Use `make -j2 test-air71-gateway air71-gateway` with the private
`--desktop-volume 6ADA-85BB --air-bcm4360-gateway` release. Repeat the
[worker endurance checks](#air71-bcm4360-endurance) including the
four-minute operator wait and both shutdown proofs. The passive
endurance image retains its original receive policy.

Only the resident worker can answer an authenticated ARP request from
the pinned router for the current DHCP address. Check both sender MAC
fields, the cached mapping, the association epoch and the lease clock.
Accept station or broadcast Ethernet destinations and an empty or local
target hardware address. No cache learning, unsolicited announcements
or renewal. The reply is a fixed 42-byte Ethernet frame sent as CCMP
unicast. Space replies by at least one second, at most eight per
association within the original 44 protected transmits.

For each epoch compare `air71-gateway` replies and limited requests
with the matching router requests across all windows. Include replies
in the data TX and mapping totals and require all releases. A run with
no replies cannot establish that the reply path works. Record whether
each post-idle SYN now receives a SYN-ACK. Keep the previous timeout
and the new measurements separate.

#### Air7,1 Wi-Fi Home

Build the local STA image with `make -j2 test-air71-wifi air71-wifi`.
Stage with `tools/hardware_boot.py stage --desktop-volume 6ADA-85BB --air-bcm4360-wifi`
and rehearse both exact release paths with `tools/test_intel_gt_early_q35.py --release RELEASE`.
Q35 must refuse the missing Air hardware, save and unmount. The host model
covers channel and PCI checks, manual selection, bad password recovery,
explicit Disconnect and exit while connected.

Keep the private image and logs local. Save the checklist before reboot.
Keep AC and USB connected. In Settings → Wi-Fi, wait for scanning to finish,
select the known WPA2 network on channel 161 and choose Connect. Type the
password only in the guest and choose Connect again. Check Connected for
one minute while moving a window. Choose Disconnect and verify the list
is selectable again. Exit with Control + Option + Escape and allow the
automatic return to Ubuntu. Record any halt without exposing credentials.

Check the matched exit log for manual selection, WPA2 verification, DHCP,
worker stop, cleared address, disconnected link, erased keys, pool scrubs,
provider removal, PCI fence, quiet audio and display handback. Require
zero saves and autojoins. Confirm Ubuntu wireless recovery and verify
the workspace and return guard. Keep DHCP renewal, persistence and
battery coexistence as separate qualifications.

#### Air7,1 saved Home

Use the private driver build and run
`make -j2 test-air71-saved test-air71-savedcheck air71-saved air71-savedcheck`.
Stage with `tools/hardware_boot.py stage --desktop-volume 6ADA-85BB` and
either `--air-bcm4360-saved` for ordinary use or `--air-bcm4360-savedcheck`
for the channel 161 reliability check. Verify both EFI paths for the exact
release, recovery and the saved checklist before arming a single boot.

Both images use the local wrapping key in
`~/.local/share/srvros/private/air71-wifi-v1.key`. Keep this file,
objects, private images and recovery copies private. The image and USB
together allow recovery of saved network keys. Profiles are shared by
all Home users. The controller wraps up to eight names, channels and
derived WPA2 keys using AES key wrap in `srvros-work/air-networks-v1.bin`.
Never include the store, temporary file or private images in shared logs.
Keep the USB mounted during use. Forget removes the selected profile
from the active list and does not securely erase flash or backups.

In Settings → Wi-Fi, Enter joins once. Choose Save & join explicitly to
save after a successful connection. Check for Saved. Disconnect pauses
autojoin even across Rescan. Select the saved row to reconnect without
typing. Startup prefers the recorded channel among matching rows.
After link loss, check for clean retirement before another survey.

Keep AC and USB attached. In savedcheck save a channel 161 connection,
use Home until Net OK or Net failed, disconnect, rescan and rejoin
without input. Exit connected with Control + Option + Escape. Expect five
DNS and HTTP checks to example.com at least 30 seconds apart, two clean
leases, a single committed 544-byte store, no temporary file and clean
battery, radio and DMA retirement. Check cold autojoin separately on
a later boot without touching Settings. Ordinary saved Home runs no
automatic internet checks. Both wait for manual exit.

#### Air7,1 daily Home

Use the Air7,1 private driver build. Run
`make -j2 test-air71-daily test-air71-connected air71-daily`, then stage
`tools/hardware_boot.py stage --desktop-volume 6ADA-85BB --air-bcm4360-daily`.
Rehearse the exact release on both EFI paths. The kernel must request
`--home-apps --wifi-daily`. Keep the connected automation and reconnect
modes confined to their separate images. Verify the installed recovery
and confirm the operator saved the checklist before arming.

Keep AC and the workspace USB attached. Check ordinary Home and the
battery percentage. Open Settings → Wi-Fi manually, select a network
and enter the password only in SrvrOS. Leave Settings or use Home normally
for at least five minutes after joining, past the automated trial deadline.
Exit while connected with Control + Option + Escape. Allow the save and
return to Ubuntu. Photograph any halt without credentials.

Check for a single supervised lifetime, advancing battery generations,
a user-directed join, a clean lease and radio shutdown, display handback
and a complete exit snapshot. Reject automatic client, HTTP series or
device-test receipts. No saved credentials, automatic join or application
traffic are required. The one-shot service retains the entire sorted USB
baseline up to 256 sessions. After guard changes, exercise
`tools/air71-service/rehearse.py` using the local GRUB snapshot and
scratch images, including a changed workspace with the same session count.

#### Air7,1 connected Home

Build the private Air7,1 target with
`make -j2 test-air71-connected test-air-http air71-connected`. Use the
same private driver and local workspace as Wi-Fi Home. Stage with
`tools/hardware_boot.py stage --desktop-volume 6ADA-85BB --air-bcm4360-connected`.
Verify both EFI routes on Q35 and retain the offline recovery image.
Home opens Wi-Fi Settings with instructions on screen.
Keep AC and the USB workspace connected. Select the usual WPA2 network on
channel 161 and enter the password only on the Mac. Leave Settings open
and allow the desktop to run without input. No unplug or manual exit is
required.

After the join the compositor moves Settings out and back in 120 steps.
It checks for new battery, thermal and fan readings and queries audio
without playback. It exercises a reversible panel step and the keyboard
off, raise and dim path. The regular shutdown checks still apply.
The guest displays the result for five seconds before requesting normal
Home exit. Sign-in and network testing each have a four-minute deadline.
A timeout requests the same exit and records an incomplete trial.
Control + Option + Escape remains available for early exit. Photograph
a halt without showing credentials and restart into Ubuntu.

One manual join starts the five-request series directly. Cycle 2 identifies
the long series, even on the first lease. Require five example.com lookups
and HTTP 200 responses separated by 30-second idle intervals on the same
lease, fresh battery generations throughout, and clean desktop lifetime,
battery, worker, radio, DMA, audio, display and USB retirement. Check
`air71-auto`, the lighting handback and the final network and display
records together. Verify both the archived
session and Ubuntu Wi-Fi recovery. The automatic traffic applies only to
the explicit trial. No credential persistence or automatic join is enabled.

#### Air7,1 Home reconnect

The attended reconnect profile uses the same private local driver and
workspace as Wi-Fi Home. Run `make -j2 test-air71-reconnect test-air-http air71-reconnect`
and stage with `tools/hardware_boot.py stage --desktop-volume 6ADA-85BB --air-bcm4360-reconnect`.
Check the exact release on Q35 through AIRBOOT and direct Limine. Confirm
both refusals, the installed recovery and the saved checklist.

1. Keep AC and the USB attached. In Settings → Wi-Fi, select the usual
   WPA2 network, preferably on channel 10. Choose Connect and enter the
   password only in SrvrOS. The top bar shows Testing for one example.com
   lookup and HTTP GET.
2. At Disconnect or First failed, click Disconnect in Settings. Wait for
   Join 161. A new selection is ready once the worker, address and TCP
   state have cleared.
3. Select the usual network on channel 161 and connect again. Need 161
   means the wrong channel was selected. Disconnect and choose 161.
   During Test 161, move a window and leave Home idle. Avoid other network
   clients. Five lookups and GETs run with 30 seconds between checks.
4. At Net OK or Net failed, exit while connected with Control + Option +
   Escape. Allow the automatic Ubuntu return. If 161 is absent or progress
   stalls for four minutes, note the status and exit. Record any halt
   without exposing passwords.

Require two distinct manual joins, the first explicit disconnect, clean
intermediate network state, six successful HTTP 200 responses with body
and EOF, and the second series spanning at least 120 seconds. Net OK
reports the second series only. For each series compare the client and
driver generations, channel and counts. Verify both radio retirements,
key removal, DMA accounting, display teardown, USB evidence and Ubuntu
wireless recovery. This trial does not enable credential storage.

#### Air BCM4360 scheduled TCP

The `net_worker` image keeps DHCP, DNS and any final gateway ARP in the
boot supervisor. It hands the same configured provider to the ordinary
`net-wifi` worker before the SYN. The client sleeps between checks.
Only the worker can enter the radio poll function after handoff. Timer
interrupts during a guarded radio call cannot reenter the provider
through TCP maintenance. The worker may queue an ACK while delivering
a segment. Wait up to 250 ms for the transmit slot to become idle before
continuing, including after queuing the reset.

Require `phase=worker-complete retired=1 ready=1` with all the HTTP
checks above and `net_worker=1 distinct=1`. The poller must keep one
thread identity different from the supervisor. Worker packet count
must equal `tcp_rx`, and the worker poll count must be at least that
large. Require `stopped=1`, an empty TCP table and cleared configuration
before retiring the provider. The worker parks for later reuse. No Home
session, long-running traffic or second association is tested here.

Run `make test-air72-bcm4360 test-net-worker test-net-prepared-worker`
with the other network checks. The host model runs the real worker loop
with simulated scheduling and verifies refusal of an early stop, worker
allocation failure, same-thread service, starvation and a dropped reset
completion. It checks that a stopped worker parks without polling again.
Physical evidence is required for real scheduler and interrupt behavior.

An `idle_refills` build also checks the RX producer when STA requests
a refill during link service with no new completion or buffer consumed.
Allow one request per such service only if the full address equals the
previous target. Check the live register against the full address or
its low 16 bits, the reader against the posted window, and all 256 live
descriptors against the current mappings. Never publish the repeat.
Count these requests separately from watchdog repeats and require
`suppressed` to equal `idle_refills`. The count cannot exceed the
number of link services without RX consumption. Total requests must
cover both real refill rounds and suppressed requests. A zero count
does not exercise the fix on hardware.

The host model separates the DNS response from its TX completion and
checks full and 16-bit readback, then tests a repeat during scheduled
TCP service. It refuses stale, advanced, wrong-high-word or multiple
requests, a changed descriptor and a reader rewind.

#### Air BCM4360 Home cycle

The `home_started` image uses the same private WPA2 proof recipe and
automatic input. Leave the workspace and AC attached. No clicks are
needed. On the Air, the supervisor admits the PCI mapping before starting
the isolated init reaper and opening the native display. Home starts
Settings on Wi-Fi. Only a visible, configured Settings window can signal
readiness. The driver publishes one verified peer after the survey and
waits for the matching Connect command before joining. The desktop uses
the same Wi-Fi syscalls as Settings. This tests the control API with
Settings open, without simulating pointer clicks.

Require the scheduled TCP and refill checks above with final phase
`home-complete` in place of `worker-complete`. Require
`desktop_ready=1 exited=1 status=0 display_closed=1` and
`home_started=1 published=1 connect=1 connected=1 disconnect=1 closed=1 exited=1 removed=1`.
After the first successful HTTP response the desktop observes the
configured link and worker for at least five seconds before requesting
Disconnect. Earlier single-request images used two seconds. It checks
the closed row, stopped worker, cleared address
and empty TCP table before exiting. The supervisor reaps the desktop,
restores the display and removes the control row before the read-only
survey replay. The model runs the same desktop state machine and checks
that losing the client after HTTP still retires the network and fails
the trial. Q35 checks the missing-board refusal only. The reconnect image below
adds a second connection. Interactive use remains a separate check.

For images with `home_display`, require native acquisition and one
completed display session. The console drain follows the init readiness
message. A held shared reference may defer the exclusive claim for up
to 64 yields with a 100 ms retry budget. Drop the service window before
yielding and recheck readiness and presentation state on return. A busy
owner, masked interrupts or an unavailable service window precludes
waiting. Run `make test-intel-gt-desktop test-console test-display-present`
to exercise delayed release, a stuck reader, a competing owner and
readiness loss. In the Air log check `home_display=1`, the yield count,
at least one frame, one extra retirement for the return flip, 5,936
GGTT writes, two invalidations and step 9 with the original surface
restored, no active mappings and no fault.

The `home_dma` image still requires a sole kernel root to create the
device mappings. After Settings opens, and again immediately before
enabling PCI bus mastering, require CPU0 with interrupts masked on
that same kernel root. Check all 1,024 tagged DMA pages against the
original supervisor-writable direct mapping with PAT index 0. Check
each of the 520 device pages against its original physical address,
supervisor RW/NX permissions and PAT index 3. Keep the PCI identity,
power, command, transaction, ring and queue checks. Require
`home_dma=2 current=1 tagged=1 alias=1 bar_pages=520`. That record
alone cannot establish DMA, association or cleanup.

Run `make test-air72-bcm4360 test-pmm test-vmm-prepare test-vmm-kernel-alias`.
The radio fixture now rejects a sole-root check once Home starts.
It injects a wrong current root at both boundaries, a lost DMA tag,
a changed pool translation or PAT, and drift on the final page of
each BAR. Every refusal must prevent the PCI grant and queue publication.

#### Air BCM4360 scan progress

Leave the keyboard and trackpad untouched until the automated return.
The temporary `SRV_WIFI_SCANNING` owner exposes an adapter label with
zero generation, no rows and no commands. The driver removes this owner
before publishing the verified peer. Stale requests cannot target that
peer. Home gets a scheduler turn between passive scan polls, outside
guarded driver calls. The absolute scan deadline still applies. Settings
uses monotonic time to refresh every 250 ms while scanning, connecting
or disconnecting, and once a second otherwise.

Run `make test-system test-settings test-wifi-service test-wifi-syscall
test-air72-bcm4360`. Check both Settings sizes, redraws without input,
malformed snapshots, stale requests and loss of Home during a scan.
For the physical `scan_turns` build, check repeated scheduler turns,
Home scan samples, at least two Settings scan draws and a connected draw.
The adapter must transition from scanning to one verified row. Check
the last trackpad contact and button totals separately. A connected
session with input cannot verify that the list updates hands-free.

#### Air BCM4360 repeated HTTP

Images with `http_series` run three fixed GETs to example.com on port
80. Keep the Air untouched. Require the scan, display, DMA and Home
checks above. The first response publishes Connected. Two further
requests use the same association, keys, DNS answer, route and worker.
Each uses a new TCP source port. The 14-second network deadline starts
before DHCP and never resets. Wait at least 1.25 seconds between
requests and service Home and RX during both waits. On any failure,
stop the series and retire the link without retrying.

Require `http_series=3`, at least two scheduler turns between flows
in total and a span of at least 2.5 seconds. The last `http_status`
line describes only the final flow. Each exchange requires a 2xx or
3xx header, one SYN, two to nine pure ACKs, one GET and one released
reset. Across all flows, compare the TCP receive total with the worker
packet count and add nine plus the aggregate ACK count to the bootstrap
and ARP transmission counts. The protected TX ceiling is 44. Require
the desktop to see at least six worker packets and an empty TCP table
before Disconnect. A single-request pass is insufficient.

Run `make test-air72-bcm4360 test-net-bounded-probe test-net-prepared-worker`.
The host access point checks all 18 outbound TCP frames in the normal
split-response case against independent AES-CCM vectors. Negative cases
cover a second HTTP 503, a stalled third response, port reuse, expiration
during the first gap and loss of Home. Q35 covers board refusal only.

#### Air BCM4360 reconnect

The `reconnect_first` image allows 70 seconds for two automated cycles
with the same Home, Settings window and adapter owner. Leave the Air
untouched. Each cycle includes a survey, WPA2 handshake, DHCP, DNS,
three HTTP GETs and a disconnect. The desktop checks that the first
worker has stopped, the address and TCP slots are clear, and an old
Connect request receives `SRV_WIFI_STALE` before it requests generation
two. The second survey runs while the adapter shows Connecting.

The single-use input supplies one PMK. Generate two distinct station
challenges before opening the radio. Retain the second challenge and
a copy of the PMK outside the DMA pool only until rearming or failure.
Retire the first association keys, detach STA, drain writes and fence
bus mastering before rearming. Keep the pre-Home BAR mappings, the
registered network adapter and its parked worker. Leave the first DMA
pool reserved until reboot. Check the second pool for overlap, then
repeat the two DMA checks and verify the station address before joining.
Count worker packets and polls separately for each generation.

Require `first_series=3`, the first final HTTP status in the 200–399
range, two first-session DMA checks and erased first-session keys.
Require `air-home-wifi: cycles=2`, `reconnect_first=1 epoch=2 second=1
same_worker=1` and the full Home and HTTP series records for generation
two. Check final provider retirement, display restoration and Ubuntu
recovery. Run `make test-wpa2-nonce test-air72-bcm4360 test-net-worker
test-net-prepared-worker test-wifi-service`. The simulated AP repeats
its own challenge to test fresh station keys. Also check rejection of
the prior handshake, duplicate station challenge, overlapping pool,
failed second startup and loss of Home between cycles.

#### Air BCM4360 userspace client

The `client_http` image keeps the two automated Home cycles. It replaces
each kernel header series with one userspace HTTP transaction. After
DHCP the driver hands polling to the worker and publishes Connected.
The boot supervisor starts `/init --air-home-http` alongside Settings.
The client uses the public resolver and a nonblocking TCP socket. It
requires a successful example.com lookup, HTTP 200, a complete header,
body data, remote EOF and successful close. The driver still restricts
the test to that query and the fixed GET on port 80.

Require one successful `air-home-wifi: http_client` exit on either side
of `first_client=1`, then two completed Home cycles and the same worker.
Check the first TX, DMA and key retirement totals. For generation two
require `client_route=1`, `client_http=1`, a released FIN and a cleared
TCP table. Worker packet counts now include ARP and DNS. Compare them
with the delivered total after subtracting the two bootstrap DHCP replies.
TCP ACKs also include window updates on application reads. The single
deferred TX slot holds a sealed frame behind the active packet, with
no second hardware publication until STA releases its predecessor.

Run `make test-air72-bcm4360 test-air-http test-net-tcp-try
test-dns-response test-net-worker`. The host client uses the production
resolver, socket stack and HTTP reader with simulated descriptor calls.
It tests a remote resolver through the router and a local resolver
followed by separate gateway ARP. It forces a FIN behind a pending ACK
and checks refusal of missing body data, invalid DNS ciphertext and a
failed client start. Q35 verifies board refusal and boot recovery. Only
a physical return verifies the client process and radio together.

#### Air BCM4360 sustained application traffic

The `ethernet_tx` build retains the two Home cycles and the DHCP
bootstrap. Once configured, the worker accepts station IPv4 and ARP
frames through the normal stack with a 1,500-byte MTU. The local station
address, link generation, CCMP checks and DMA release rules still apply.
The application selects the remote server and checks the response. The
radio counts outgoing SYN and FIN flags for the trial report. Each radio
lifetime allows up to 128 protected sends and 16,384 consumed RX buffers.

Allow 110 seconds with AC and the workspace drive connected. Leave Home
untouched. The first client schedules seven GETs five seconds apart.
After each request and before the first read it exclusively creates,
writes, closes, reopens and verifies a 4 KiB file under the current
workspace log directory. After disconnect and reconnect the second
client verifies one more transfer and file. The client waits for each
TCP slot to retire. Require two successful client exits, ordered
`file_cycle` counts of seven and one, a first span of at least 30 seconds
and independent verification of `bcm4360-1.bin` through `bcm4360-8.bin`
after remount. Byte offset i in sample k is
`(i * 31 + (i >> 8) + k * 17) & 255`. No file contains network data.

Check `first_client` for release and key cleanup. On reconnect reconcile
`ethernet_tx` with protected sends minus DHCP, RX with worker packets and
the delivered count minus two DHCP responses. Require both disconnects,
a stopped worker and display restoration. Run the preceding client tests
and `make test-air-home-wifi`. The synthetic peer exercises all eight
ports, while the file harness tests failures and invalid destinations.
Only a hardware return can confirm radio and storage progress together.

#### Air BCM4360 desktop supervision and DMA reuse

The `pool_pages` build runs the same sustained workload and retains the
110-second Home timeout. The kernel passes the log directory to deskd.
After Connected, deskd launches the HTTP client with the public exec
interface. It polls for child exit, verifies success and checks that the
TCP slots and pending work have cleared before requesting Disconnect.
The boot supervisor services control requests with a 60-second fault
deadline per connection. Packet counts and SYN and FIN totals are
checked on return. The driver no longer launches the HTTP client or
selects a workload by socket count.

One private 1,024-page DMA allocation remains tagged for the same PCI
owner until reboot. The initial probe still runs with mastering off
and frees its own temporary allocation. On disconnect require the
stopped reader, idle transmit queues, bus mastering disabled, completed
STA teardown, balanced mappings and worker retirement. Revalidate the
PCI identity, status, address space, frame tags and mapping before
scrubbing and reading back all 4 MiB. After Home requests reconnect,
check ownership and read back the whole pool again before STA can use
it. Any mismatch stops reconnect. Failing the next startup never
returns a previously exposed pool to the page allocator. The normal
BAR and DMA validation still runs twice on each association.

Require `desktop_clients=2`, eight timed HTTP 200 records with successful
writes, reopens and idle TCP, independent file checks, and
`pool_pages=1024 reuses=1 scrubs=2 reserved=1`. Reconcile
`first_ethernet` with first-worker RX and released TX minus DHCP, seven
SYN and FIN pairs, and the second cycle with one pair. The host model
covers interrupted child waits, failure to spawn, client failures,
a late store into the last byte, a lost DMA tag, alias drift and failed
second startup. Use the sustained test targets above and
`make test-pmm test-vmm-kernel-alias test-wifi-service test-wifi-syscall`.
This trial retains a fixed peer and two associations.

#### Air BCM4360 transmit ring wrap

The `tx_ring` image retains Home supervision, both connections, eight
HTTP and USB file checks, and the reserved DMA pool. Allow three minutes
with AC and the workspace connected. Leave Home untouched. After six
GETs the client requests 1,040 ICMP echo replies from the current DHCP
gateway. It accepts only a private gateway, keeps one request in flight
and spaces attempts by at least 50 ms. It stops on changed addressing,
four consecutive misses, 1,060 attempts or 80 seconds. A silent gateway
leaves the test incomplete. Require another HTTP 200 after the echo
series and one after reconnect. The first connection has a 125-second
control deadline. The worker still owns radio polling.

Keep per-queue completion totals independent of descriptor offsets.
A first return to the exact ring base must coincide with the end marker,
a power-of-two count of at least 256 and a verified allocation large
enough for that count. Freeze that length for this queue. Compare the
producer and idle reader at every step. Only clear the following stale
slot with a held proposal and all prior mappings and packets retired.
Recheck the descriptor and blank following slot before publication.
The data template uses one MTU-sized allocation. Only a completed and
unmapped packet returned by STA can be cleared for reuse. Verify all
48 bits of the CCMP packet number, including across slot reuse. The
trial allows 4,096 protected sends and 65,536 RX completions per lease.

Run the preceding Home targets and `make test-air-http test-air72-bcm4360`.
The host exercises 256- and 1,024-entry TX rings with alternating small
and full-MTU sends followed by HTTP and reconnect. Check that protected
data sends reuse their storage. Account separately for the bounded
control packets described below. Negative cases
cover an invalid end marker, changed tail, short allocation, outstanding
mapping, unreleased packet and a changed high packet-number byte.
On the Air require the `air-gateway` summary between GETs six and seven.
Check `tx_ring` for at least one complete lap, the observed slot count,
the actual number of completions on that queue and a buffer reuse for
every protected send after the first. Reconcile DMA unmaps with consumed
RX, 256 posted buffers and all TX queues. Verify both pool scrubs and
independent file readback after Ubuntu returns.

#### Air BCM4360 data-phase Block Ack Requests

Repeat the [transmit ring test](#air-bcm4360-transmit-ring-wrap) without
deliberately inducing losses. Release `f60154db40e9d27c` received 353
gateway replies before refusing a 148-byte proposal. Length alone cannot
identify a frame. The `data_sync` image holds a proposal of that size
during live QoS traffic with an established outgoing agreement. Require
a 128-byte D11 header and a 20-byte compressed single-TID Block Ack
Request on the negotiated traffic queue. Check both addresses, control
and fragment bits, the primary channel and the 12-bit starting sequence.
Allow the next sequence or a position within the previous negotiated
window, relative to the most recent sealed data descriptor. Recheck the
offset and descriptor before moving the producer. Allow at most 16 per
connection, one published at a time. These requests have separate
counts from the handshake BAR and peer-initiated receive setup.

Run `make test-air72-bcm4360`. The host injects requests after protected
sends 402 and 1,030, including sequence rollover and reused ring slots.
Exercise all 4,096 offsets, changes across checks, incorrect addresses,
priority and control fields. A malformed request during DNS must stay
unpublished. Require worker stop, network deconfiguration, DMA fencing,
zero live allocations and a failed trial.

On the Air check `first_sync` and `data_sync` for the two connections.
Zero requests is valid and leaves live recovery untested. Otherwise
require `kind=0x84`, `check=6`, matching mapped, sent and released
counts and a lag within the accepted window. Count each in the channel
and DMA totals. Require the same eight file checks, wrap and reconnect.
Do not record packet contents, addresses or sequence numbers.

#### Air BCM4360 radio controller

The `controller` trial uses a dedicated kernel thread for PCI ownership,
STA calls, scan, association, DHCP and both Wi-Fi command pairs. The
foreground thread owns init, Home startup, desktop exit and workspace
shutdown. The controller requests startup after mapping the radio with
the sole kernel root. It waits for Home before granting DMA and requests
desktop closure only after PCI retirement. The packet worker must be
distinct from both threads and keep its identity across reconnect.
The foreground thread must wait for controller completion before taking
the final snapshot or releasing input storage. A failed launch erases
the input and leaves the radio fenced.

Use `make test-air72-bcm4360 test-net-worker test-net-bounded-probe
test-wifi-service test-air-http`. The host runs foreground and controller
on separate pthread stacks and drives the production packet worker in
the simulated scheduler. Cover spawn failure, duplicate owner identity,
Home startup failure, invalid packet ownership, stale requests, early
exit, two connections, wrap and fault teardown.

Repeat the [transmit ring workload](#air-bcm4360-transmit-ring-wrap).
Require one `controller=1 distinct=1 started=1 closed=1 returned=1`
record after `reconnect_first` and before the final DMA and network
reports. Check both scrubs, one packet worker, both disconnects, desktop
closure, all eight files and Ubuntu radio recovery. Q35 exercises the
board refusal and recovery routes. The physical Air is required for
the actual scheduled radio transfer. The dedicated image still limits
the controller to two connections and the selected WPA2 peer.

#### Air BCM4360 overlapping Block Ack requests

Release `b38230ae73ee5f86` completed a valid data-phase Block Ack
Request and then refused a second 148-byte proposal before recording
the first release. The `data_chain` image repeats the
[controller test](#air-bcm4360-radio-controller). A TX status callback
may propose one successor after hardware completion. Hold the producer.
If the prior packet still belongs to STA, validate the successor's frame
and remember its proposed tail without clearing a reused ring slot.
After service returns, require all published descriptors completed,
unmapped and freed. Count releases before allowing the next publication.
Recheck the producer, descriptor, peer, sequence window and channel.
The existing per-connection cap of 16 requests still applies.

Run `make test-air72-bcm4360`. Both host ring sizes now exercise a
three-request sequence at data send 402 and a two-request sequence at
1,030. Check both nested callbacks and requests made after packet free
in the same service turn. Cover a changed tail, missing unmap or free,
timer entry, second resume, and a malformed successor during DNS. The
last case must fail without publishing the bad frame or leaking packets.

On the Air require `first_chain` and `data_chain` before their respective
sync records. Each must have `parked=0`. The chain count is the number
of BAR successors seen before accounting for the previous BAR release.
The deferred count includes BARs offered during a data packet release.
Neither counter is required to rise on a clean link. Zero leaves the
corresponding overlap unverified on hardware. Require the same eight
files, 1,040 gateway replies, queue wrap, reconnect and clean teardown.

#### Air BCM4360 desktop-controlled reconnects

The `lease_epoch` image lets Home choose when to reconnect and when to
exit. A complete Disconnect retires the association keys, stops the worker,
clears the IP configuration and scrubs the reserved DMA pool before a
new generation becomes selectable. The parked worker and adapter must
keep their identities. The controller keeps a private in-memory PMK for
reconnects until the desktop exits or a check fails. Each connection
uses a fresh station nonce. A failed nonce request must end the run
before another DMA grant. No credential or key bytes belong in logs.

Run `make test-air72-bcm4360 test-air-http test-net-worker
test-net-bounded-probe test-wifi-service test-wpa2-nonce`. Regenerate the
independent synthetic peer with `python3 -B tools/air_bcm4360_dhcp_fixture.py`
and compare its output with `tools/fixtures/air-bcm4360-dhcp.h`.
Check the older single-lease and two-lease paths, both three-lease ring
sizes, failed fresh nonce acquisition, generation rejection and early exit.

On the Air leave the desktop untouched for up to 180 seconds with AC and
the workspace attached. Require the following in order.

1. The first lease completes the [transmit wrap workload](#air-bcm4360-transmit-ring-wrap)
   through GET seven. Check 1,040 replies, the queue wrap and buffer reuse.
2. A new connection stays idle for at least two seconds with no HTTP
   client and no TCP open or close. Background ARP is allowed.
3. A third connection performs a new DNS lookup and GET eight. Home
   rejects a stale Connect after each disconnect, including the last,
   then exits from the disconnected state.

Require three consecutive `lease_epoch` reports with one worker, balanced
retirement and two pool reuses across three scrubs. Match first and final
packet and unmap totals to their detailed records. Require
`idle_lease_us` of at least 2,000,000, two reaped clients, three completed
cycles and `epoch=3 complete=1 same_worker=1`. Verify controller return,
display restoration, eight independent file checks, Ubuntu network
recovery and temporary input removal. This unattended workload still
has a deadline and a fixed peer.

#### Air BCM4360 idle wait before the first connection

The `parked_scan` image starts with an independent passive survey. Home
shows scanning until the controller detaches the radio, disables bus
mastering, checks the DMA fence, scrubs the reserved pool and verifies
the peer again from the saved observations. The survey has no transmit
callbacks. The first Connect starts a new survey and association using
the original station identity. Only the automated client imposes a
three-second delay. The entire unattended test still has a 180-second
deadline.

Run the [desktop reconnect tests](#air-bcm4360-desktop-controlled-reconnects).
The `clientparkexit` and `clientparkpool` cases simulate desktop exit and
a late write to the last byte of the pool. Require exactly one DMA grant,
no packet worker, key erasure and removal of the Settings row in both
cases. Keep the contaminated pool reserved.

On the Air leave Home untouched. Check the transition from scanning to
one selectable row before the `parked_scan=1` record and the first HTTP
transfer. Require zero TX and active mappings, one scrub, 256 initial
RX unmaps plus one for each consumed buffer and at least 3,000,000
microseconds of waiting. Repeat the three connections and all eight file
checks above. Count **three reuses and four scrubs** with the extra survey.
The passive survey does not consume a connection generation.

#### Air BCM4360 DHCP backoff

The `address_epoch` image opts into `net_dhcp_request_wireless` for
each desktop connection. A two-second silence after association previously
ended the test. Keep one transaction ID and the existing provider, clock
and packet budgets. Send Discover immediately, then retry after intervals
of one, two and four seconds while waiting for an Offer. The first Request
starts a separate retry clock with one and two second intervals. All
sends and receive admission share the ten-second limit and any earlier
owner deadline. Each retry requires the previous TX to have completed.
Stop on a validated NAK, loss of ownership or uncertain transmission.

Run `make test-air72-bcm4360 test-net-bounded-probe test-net-dhcp-retry
test-net-bootstrap-abort test-xhci-stack5 test-xhci-wifi-desktop
test-stack5-dhcp-receipts`. The wide-ring Air case drops two Offers and two
ACKs on the middle lease. Check six completed protected sends with fresh
packet numbers and an address after six seconds. The final HTTP client
must still finish. The `clientnooffer` and `clientnoack` cases exhaust
the deadline with four Discovers or one Discover and three Requests.
Require no worker start, no remaining address, no pending mappings and a
scrubbed pool. The network tests also cover a copied scope, a shorter
owner deadline, uncertain TX and owner loss at retry.

On the Air repeat the [delayed Connect test](#air-bcm4360-idle-wait-before-the-first-connection).
Check one `address_epoch` record before each corresponding `lease_epoch`.
Require one accepted Offer and ACK, `end=1`, and one to four Discovers
and one to three Requests consistent with the elapsed time. A first-try
success verifies the ordinary path only. Report any physical retries
separately. Verify the first bootstrap TX count and final connection's
DHCP, Ethernet and worker totals. Keep all eight file, teardown and
Ubuntu recovery checks. The records contain counts and durations only.

#### Air6,1 Unified Home

On the matched Air6,1, `make air61-home-wifi` selects the private
saved-network build for ordinary staging. `make air61-home-offline`
clears that selection after building offline Home. Use
`python3 tools/hardware_boot.py stage --desktop-volume UUID` for either.
A leftover Wi-Fi kernel alone does not enable the private package.
The [saved-network privacy notes](#air61-saved-networks) apply.

Run `make test-smc test-backlight test-power test-display-present test-air61-wifi`.
For the [connected workload](#air61-connected-workload) checklist add `--air-bcm4360-desktop-profiles-guide`
to staging. Only that staged RAM image gets the checklist. Check sustained
drag and missing-workspace recovery in QEMU before installation.

For the full lighting check, follow these steps separately.

1. Start on AC with a saved network. Confirm automatic connection.
   Press F5 to establish off on the write-only keyboard light, wait two
   seconds, then raise to full with F6. Lower one step and move the
   Settings > Devices keyboard slider to midrange. Leave it on for exit.
2. Try F1 and F2. Set the panel above half brightness. Unplug AC and
   confirm battery status. Leave the keyboard and trackpad untouched
   for 75 seconds. Confirm a dim and move the pointer to restore.
3. Wait for a second dim. Restore AC without touching the controls.
   Confirm restoration, drag a window and exit with Ctrl+Alt+Esc.
4. Verify `air61-keys` peak 255 and final zero, slider and automatic
   off counts, two matched panel dims and restores, no panel errors,
   original duty at handback, at least 60 seconds per idle interval and
   an input restore. Check the AC transitions, Wi-Fi lease, service
   shutdown and display retirement alongside the visible results.

#### Air6,1 connected workload

Build `make air61-home-wifi build/kernel/srvros.elf test-battery-view test-preferences`.
Run `python3 tools/air62_home_smoke.py --air61` against disposable media.
The guest uses the shared USB Home launcher and Air6,1 RAM archive. It
checks screenshot bytes and preference persistence across boots, refusal
to overwrite malformed settings and RAM recovery. It does not exercise
the laptop's hardware supervisor.

Use the guided staging option above. Keep the workspace attached throughout.
F1/F2 should change the panel, F5 then F6 should light the keyboard.
Select Graphite under Accent color and Sand under Wallpaper. Leave both
selected. Hide private content before Cmd+Shift+3.
The screenshot stays in Home/Screenshots on USB. Unplug AC, press Ctrl+Alt+G
once on linked Wi-Fi and exercise windows, scrolling and low-volume audio
during the gateway check. After it finishes, leave
the panel untouched for 75 seconds, move the pointer and reconnect AC.
Verify the screenshot in Files. Exit with Ctrl+Alt+Esc.

While discharging, watts give way to estimated time after at least four
distinct samples spanning ten seconds. The estimate divides remaining
energy by mean power over up to eight readings. A load change can shift
it substantially. AC, stale readings or a gap over six seconds clear it.
Use `python3 tools/air61_home_report.py --combined SESSION_DIRECTORY`
on the archived return. Check visible results and the actual saved files
separately. The report uses a prior snapshot for startup evidence only
when its flush timestamp appears in the same session's exit log.
Air6,1 Home retains up to 512 KiB at exit and limits periodic saves to
256 KiB. A sufficiently long run can still lose startup evidence.

Archive the first session and verify the two saved preset indices are 1.
Boot the same release and workspace again on AC. Check both selections
before editing, inspect the screenshot and exit after 45 seconds. Add
`--reopen SECOND_SESSION_DIRECTORY` to the first report command to check
the second startup and exit against the first save.

#### Air6,1 saved networks

For the matched Air6,1 only, use the private STA dependency and
`make air61-wifi test-air61-wifi test-air72-bcm4360 test-air72-wifi-profiles`.
Stage with `python3 tools/hardware_boot.py stage --desktop-volume UUID
--air-bcm4360-desktop-profiles`. Verify the v7 image with the sustained
drag and missing-workspace checks. The offline v5 and single-peer v6
recipes retain their previous behavior.

Read the [shared storage and privacy notes](#air-bcm4360-in-ordinary-home)
before saving a network. Anyone with the image and workspace can recover
the network keys. All Home users share the saved profiles. Use a private
workspace and inspect only the store size and presence of a temporary file.
Keep the access point online. There is no password prompt during startup.

1. Start with an empty profile store. In Settings select a visible WPA2
   network and click **Save & join** before typing. Press Enter and wait
   for Saved and Connected. Disconnect. Confirm it stays disconnected,
   rescan once and connect to the saved row without typing a password.
   Exit while connected using Ctrl+Alt+Esc.
2. On the same image and workspace, leave the network controls untouched.
   Verify the linked status and exit while connected. Check one automatic
   join, no Settings network commands, no saves and no storage errors.
   For both boots verify DHCP, lease and key retirement, display restoration,
   battery and USB reports and Ubuntu adapter recovery.
3. Test Forget separately only when removal is intended. The host scenarios
   `air61-homeautojoin`, `air61-homebeaconloss` and `air61-homeexpiry`
   distinguish saved startup from recovery after radio or lease loss.

#### Air BCM4360 in ordinary Home

On the 2017 Air, prepare the private STA build as above. Run
`make air72-home-wifi` to opt this checkout into built-in Wi-Fi for
plain single-session Home staging. Then use the usual
`python3 tools/hardware_boot.py stage --desktop-volume "$SRVROS_USB_UUID"`.
The local selection survives subsequent builds until `make air72-home-offline`
or a clean build directory. Rebuild and stage again to change an installed
image. Explicit USB and diagnostic profiles remain separate.

Ordinary Home starts the desktop without requesting a network password.
On the Air, click the top-bar Wi-Fi status to open Settings directly.
**Wi-Fi linked** means that Home has a lease. It does not establish
Internet access. The table shows channel and the last survey reading
in dBm when available. A less negative reading is stronger. The link
status reflects recent peer traffic. A quiet connection is flagged only
after the driver has observed periodic beacons on that association.
For a saved-profile check, leave the network controls alone, confirm a
connected row, then exit Home while connected. Compare the survey and
total times with the previous image under similar RF conditions.

For an attended combined Air7,2 check, add `--air-bcm4360-desktop-guide`
to the desktop volume staging command. This adds a read-only
`/Home-check.txt` to the staged RAM image. The same desktop boots with
the same services and Text opens the guide instead of a blank document.
Run `python3 tools/desktop_apps_smoke.py --air72-guide` to verify the
guide opens in the guest and inspect `build/review/air72-guide/checklist.ppm`.
The default image and the USB workspace do not receive the file.

For the USB-only checklist use `--air-bcm4360-desktop-usb-guide` in place
of the combined guide. Run `python3 tools/desktop_apps_smoke.py --air72-usb-guide`
to verify that Text loads it. Only disconnect the hub that has no path
to the workspace, after all spares have been safely ejected.

Keep the workspace USB and AC connected.
After confirming the saved connection, open the regular Settings window
and select Devices. Check F2/F1 and the brightness slider. F5 first
establishes off on the write-only keyboard light. Try F6, then F5 again.
At low volume check F11/F12, F10 twice and Test sound. Check headphone
routing if available. Scroll to Power and sensors and compare with System.
Browse and eject a second exFAT drive, then try a USB keyboard, mouse and
wheel. Leave Wi-Fi connected and return to the console.

Run `python3 tools/air72_power.py --services EXIT_LOG` on the complete
session log. Check the saved association and USB insertion, eject and
removal records separately. Record what was actually visible and audible.
A clean stop with no tones or key presses only covers the service lifecycle.
Use `python3 tools/audio_settings_smoke.py --usb-io` to exercise playback
during file writes in a guest and `python3 tools/usb_hotplug_smoke.py --desktop`
for the Files path.

For a quick Air7,2 lid check, use `--air-bcm4360-desktop-lid` with
the desktop volume. This adds a short read-only checklist to ordinary
Wi-Fi Home. Run the host tests below and preview the checklist with
`python3 tools/desktop_apps_smoke.py --air72-lid`. Verify both exact
stage boot paths before the attended trial.

Keep AC and the workspace connected. Wait for Wi-Fi, then close the
lid for five seconds and reopen it. Check the same Text window,
pointer and Wi-Fi, then repeat once. Use Escape only to recover
from a dark screen and record any such use. Choose SrvrOS >
Return to console while connected. Run
`python3 tools/air72_power.py --sleep EXIT_LOG`. Require both fresh
sensor transitions, display restores and repaints in one desktop
process. Pair the log with the operator's observations. This checks
connected idle. It does not measure firmware sleep or power savings.

The sustained Air7,2 connected idle check uses
`--air-bcm4360-desktop-sleep` with the same desktop volume. Keep the
charger and workspace drive connected on a desk. Run `make test-smc
test-io-scheduler test-display-present test-power`, then
`python3 tools/desktop_apps_smoke.py --air72-sleep` and inspect
`build/review/air72-sleep/checklist.ppm`. Verify the exact stage with
`tools/test_intel_gt_early_q35.py` before physical use. The VM checks
the checklist and board refusal. Only the physical Air can confirm wake.

Follow Sleep-check.txt for ten seconds on AC, then a minute on battery.
Keep the USB drive attached throughout. If the screen stays dark after
opening, press Escape. Reconnect AC and verify the same window, lights,
pointer, Wi-Fi and sound. Return to the console while connected. Run
`python3 tools/air72_power.py --standby EXIT_LOG` and the usual connected
Home return checks. The verifier checks charger transitions, a battery
interval beyond 30 seconds, positive keyboard restoration targets and
at least ten discharging samples. The milliwatt estimate averages
fresh battery voltage times discharge current, once per generation,
after five seconds of settling. It does not measure lifetime or savings.
Use `--sleep` for short-cycle logs. Review each duration,
keyboard level and idle count.
A nonpositive keyboard level gives no evidence of light restoration.
The CPU halt counters show idle loop activity only. This test makes
no firmware sleep transition and has no battery life acceptance target.

Run `make test-net-dhcp-retry test-wpa2-ccmp test-air72-bcm4360` for
repeatable local coverage. The Air host cases use synthetic encrypted
packets and a virtual clock. Run individual cases using
`build/tests/air72-bcm4360 homeendurance`, `homeexpiry` or `homebeaconloss`.
Use `homeempty` to check one wildcard retry after an empty SSID survey.
Use `homeabsent` to check that two empty surveys cannot authorize a
probe and that a fresh user request can still succeed.
Advance idle time only between completed socket exchanges. Keep the
physical AP online during normal trials. A clock jump does not measure
two hours of device stability or radio throughput.

In Settings, open Wi-Fi and select a compatible network. For automatic
reconnection, click **Save & join** before typing. For a one-time join,
click **Connect**. Enter the 8 to 63 printable ASCII characters of the
WPA2-Personal password and press Enter to confirm the chosen action.
You can also opt in by clicking Save & join after typing. Escape and
focus loss clear the password and cancel the choice. If an attempt
fails, select the network and choose the action again. Home saves only
after authentication, DHCP and worker startup.
Leave the workspace attached through exit and the return to Ubuntu.

Home wraps up to eight network names and derived WPA2 keys in
`/work/srvros-work/air-networks-v1.bin`. The private image includes the
wrapping key for unattended startup. Anyone with both the image and
workspace can recover the network keys. Profiles are shared across Home
users. Treat the image, workspace and local build key as private.
Rebuilds use `~/.local/share/srvros/private/air72-wifi-v1.key` on the
build host. Losing that key makes an existing store unreadable to a
fresh build. Home refuses to overwrite a foreign or damaged store.
Never collect the store, build key, image, passwords or network names.

1. On a workspace with no profiles, save one network. Check for both
   **Saved** and **Connected** on its row. Disconnect and wait for the
   disconnected state. Click Rescan once.
   Select the Saved row and click Connect without typing a password.
   Record a connected exit or a second intentional Disconnect as distinct
   outcomes. Check one save, one scan, two retired leases, zero losses
   and zero automatic joins. Check the file size (544 bytes)
   and absence of a temporary file without copying either file.
2. Boot the same image again with the same workspace and no provisioned
   Wi-Fi input. Open Settings and wait for Connected without issuing any
   network command. Require one automatic join and a fresh DHCP lease.
   Exit while connected. Verify the worker, address, keys and DMA mappings
   retired and Ubuntu recovered the adapter. Record application traffic
   separately. For physical loss testing use a dedicated test access point.
   Require retirement, a fresh survey, a new lease and working traffic.
3. Disconnect explicitly and check that Home stays disconnected even
   after Rescan. Select the saved row and choose Forget. A missing peer
   can also be forgotten. Verify on a subsequent boot that Home no longer
   selects it. A full store requires forgetting an entry before adding one.

Run `make test-air72-bcm4360 test-air72-wifi-profiles` for automated
coverage without changing a real access point or workspace. The
`homebeaconloss` model feeds the receive parser valid and damaged beacons,
advances the simulated clock through silence, and supplies an unrelated
network and then an empty scan. Check that the saved row remains unavailable
during both retries and that the returned network gets a new working lease.
The exFAT test uses disposable media for remount and Forget.

For the earlier two manual joins, record whether Home exited while
connected or after a second Disconnect.
For the first path, require one Settings disconnect, `exit_connected=1`
and `phase=home-complete`. For the second, require a successful Settings
disconnect in each generation before its lease retires, `exit_connected=0`
and `phase=rearm`. The latter means the driver was waiting for another
request. Require both cleared leases, retired mappings, erased keys,
successful display shutdown and adapter recovery for either outcome.
Keep the two outcomes separate in the machine record.

Home lists up to 24 distinct WPA2-Personal CCMP networks, reserving room
for saved entries outside radio range. It checks the radio channel list and
supports primaries 1–11, 36–48 and 149–165 on the US board. Connect scans
again and requires the same BSSID, network name, channel and security
advertisement. Rescan runs while disconnected. Home automatically retries
discovery with backoff if no saved peer is in range. It prefers the most
recently saved visible peer. Disconnect pauses automatic joining until a
manual connection or a new boot. A rejected password requires intervention.
Roaming during an active connection, enterprise authentication and WPA3
remain outside this version. Record missing networks and failed reconnects.

For the automated check, stage with `--air-bcm4360-check` instead. Only
this check can use the provisioned row in the live catalog. Require three
leases, an idle interval, traffic, file verification, display restoration
and adapter recovery in Ubuntu. Check both Q35 boot paths on each exact
release. The VM validates refusal on other hardware. Physical acceptance
requires the matching Air results and a separate manual Settings run.

#### Air BCM4360 interactive Home and connected exit

The previous one-peer workflow supports two separate Home recipes.
Stage with the Air workspace and exactly one radio option. Run both Q35
boot paths for the exact release before a physical trial. Q35 should
refuse the hardware profile before credential input, radio or Home startup.

* `--air-bcm4360-wpa-proof` runs the [DHCP backoff workload](#air-bcm4360-dhcp-backoff).
  With the `exit_connected` marker, leave Home untouched. The first two
  disconnects still come from the desktop. After the eighth GET, wait for
  idle TCP, verified file readback and the final HTTP process exit. Home
  exits while connected. Require `settings=1 phase=5 reaped=1 errors=0`
  before the third lease retirement, then `exit_connected=1 epoch=3`
  with the worker stopped, address cleared and provider retired. Check
  all earlier return conditions including four scrubs and display release.
* `--air-bcm4360-home` runs interactive Home. Settings opens the Wi-Fi
  page. Select the configured row and click Connect. Move the pointer
  in steady circles while Connecting. When Connected, click Disconnect
  and wait for Disconnected. Reselect the row, reconnect and drag Settings
  by its title bar while Connecting. Note any pauses during either action.
  Once Connected, use **SrvrOS > Return to console** to check automatic
  shutdown. Keep AC and the workspace attached. Closing Settings
  alone should leave the connection up. The desktop does not start HTTP
  clients or write test samples. Match the actual connection count to
  the address, worker and pool records. An exit without a connection
  does not verify Wi-Fi.

The controller accepts a clean desktop exit in place of a final manual
Disconnect only after confirming that the same process exited successfully.
It consumes any already queued Disconnect first. Otherwise it requests
Disconnect against the current owner and generation. A crash or scheduling
failure must not count as a successful exit. The interactive path removes
the unattended selection and connection deadlines. The device still has
bounded packet and DMA budgets, a single configured WPA2 peer and a private
STA dependency. This remains an opt-in Air build.

Use `make test-air72-bcm4360 test-wifi-service test-net-worker`. Check
the host cases ending in `clientmanual` and `clientcrash` for a user delay
longer than 180 seconds and an idle connection beyond 125 seconds. Both
must retire the mappings, stop the worker, erase keys and remove the row.
Only a clean exit should produce a successful result.

### Air BCM4360 responsiveness during Connect

Use the unattended Home proof first. Leave input alone for all three
connections. Match each `connect_epoch` to the following `address_epoch`
and lease retirement. The controller starts timing at command acceptance
and stops at Connected. The initial parked survey and user wait are
excluded. Compare these values in microseconds.

* `attach_us` includes setup through the first handoff to Home.
* `survey_us` covers the rest of the two scans, including desktop time.
  `turns` counts handoffs. `peak_us` records the longest scan work between
  handoffs, including the last interval before peer preparation.
* `link_us` runs from peer preparation to DHCP. Add DHCP `elapsed_us` to
  the three phases. The sum cannot exceed `total_us`, which also covers
  starting the worker and publishing the result.

For each `air-home-wifi: connecting` record, check the event loop sample
count, maximum gap and number of gaps over 50 ms. This measures how often
Home ran from the Connect request until it observed Connected, including
any time spent sleeping. Verify pointer response separately in interactive
Home. Keep the existing traffic, file, disconnect and recovery checks.

With `work_epoch`, compare each peak to its full phase. Setup yields twice
with PCI bus mastering off, before and after guarded startup. Joining yields
before submitting the request and can yield while awaiting management
replies once all queued transmissions are complete, freed and unmapped.
Recheck ownership after every wake. The guarded startup (`up_us`) and
directed probe (`probe_us`) each run without a desktop handoff.

The unattended check moves a small bar during each Connect. Verify a
matching `air-home-wifi: motion` record for each connection. Count only
successful synchronous presentations. The first interval starts with
the request. `span_us` ends at the last presentation before Home observes
Connected. `at_us` gives the start of the longest interval relative to the
request. Compare `flips` with the native display frame count and keep the
number over 50 ms separate from idle loop samples. Interactive Home keeps
the normal Settings UI. Check the indicator's clipped redraw and removal
with `build/tests/desktop-scene-host` after building that Make target.

Run `make test-air72-bcm4360 test-net-bounded-probe`. The client model
charges 350 us per receive poll and checks for handoffs within one poll
of the 2 ms budget. Guarded calls can take longer on hardware. Delayed
and missing DHCP responses must allow other tasks to run between polls
while retaining the original absolute deadline and retry limits.

### Air BCM4360 directed probe recovery

During Home Connect, check the TX reader and inspect newly completed
receive descriptors every eight polls. Only a matching response with
valid FCS, station, access point, network name and security information
can end the wait early. Keep the full 250-poll minimum when there is no
match. A consumed transmit descriptor alone cannot authorize association.

Allow at most one fresh attempt per Connect when no probe response
candidate was seen. Require radio cancellation and return to the home
channel, restored policy, complete detach, DMA retirement, a scrubbed
pool and independent survey replay. Before granting DMA again, check
pool ownership and contents. Rebuild both surveys and match the prior
station, access point, channel and security data before transmitting.
A changed peer, rejected response or second miss ends the attempt.
The original command and unused challenge survive only this pre-auth
retry. There is no additional lease or network worker.

Match each `probe_epoch` to its connection. `retry_us` includes time
spent on the missed attempt and is included in `total_us`. The phase
timings describe the successful attempt. For each nonzero retry require
one preceding `probe_miss` with the same epoch, a full wait, one TX
unmap plus 256 initial RX mappings and one per consumed buffer. Add
one pool reuse and scrub for each such record. Check the last poll count
against the final probe report.

Run `make test-air72-bcm4360`. Cases ending in `clientlate` and
`clientretry` cover a late reply and recovery on the second connection.
`clientlost`, `clientreject`, `clientchanged` and `clientpool` check
repeated silence, a rejected response, a changed peer and a late store
to the pool. Each must stop before authentication.

### USB hot-plug and Files

Run `make test-xhci` to replay the Air7,2 hub tree and the Air6,1
dual-drive layout with modeled control transfers and controller events.
Both startup and runtime insertion reach the SCSI transport boundary.
The Air6,1 fixture checks separate routes for two identical SuperSpeed
disks on the same hub. Run `python3 tools/test_selfhost_pair_grub.py`
for Ubuntu launcher tests without attaching drives or modifying GRUB.

Run `make usb-hotplug-smoke` with QEMU, exfatprogs, dosfstools, mtools and e2fsprogs installed.
The harness creates its own disks in a temporary directory. It never opens
a host block device. Run the following variants individually after `make all`.

* `make test-xhci` replays the Air7,2 external device and configuration
  descriptors through modeled hub controls and xHCI completions at boot
  and on delayed insertion. Boot discovery powers a nested high-speed
  hub during the root scan and visits its downstream ports after all
  roots. The fixture requires a disk on a second root to be ready before
  the first nested reset. An upstream replacement cancels that scan.
  It also drops the first device descriptor behind two high-speed hubs
  to check a single startup retry after Disable Slot. The fixture checks
  record reuse by a sibling, upstream replacement, loss of power and
  disconnection. The retry sets Block Set Address on the fresh slot
  and requests 64 bytes at address zero. The model returns 18 bytes
  from the high-speed `13fe:6300` descriptor, with a short Data stage
  followed by Status. It checks a second reset, the new EP0 dequeue
  position, and identical descriptor bytes after address assignment.
  A 17-byte response, timeout, changed port and changed descriptor
  must not expose storage. When the reference clock is available,
  deferred reads after address assignment share a five-second window
  for waiting beyond the poll limit.
  The fixture checks a delayed reply, deadline expiry, a stalled clock,
  a short completion and an invalid packet size.
  A repeated timeout, connection change, missing disable completion,
  failure on the full descriptor and runtime insertion exercise the
  limits of that retry. It stops at the SCSI transport boundary.
* `python3 tools/usb_hotplug_smoke.py --tree` boots four disks including
  a prepared workspace, FAT12, FAT32 and an exFAT volume with a multi-cluster
  allocation bitmap. It checks nested hub replacement, sibling reads,
  stale eject rejection, workspace isolation and all four image hashes.
  QEMU supplies full-speed hubs and direct SuperSpeed disks.
* `python3 tools/usb_hotplug_smoke.py --tree monitor` boots the same tree
  without selecting a workspace. It checks that the monitor can still
  start with only the system mounted before `usbmedia` requests all four volumes,
  then ejects them and checks the image hashes.
* `python3 tools/usb_hotplug_smoke.py --tree partitions` uses four writable
  MBR volumes on one drive and a GPT with FAT32, an unsupported partition,
  journal-free ext4 and exFAT on another. Check seven concurrent mounts,
  snapshot compatibility, per-volume writes, drive-wide eject, stale paths,
  reconnect and surprise removal. The host checks each proof and compares
  the workspace and the skipped and read-only regions with their originals.
* `python3 tools/usb_hotplug_smoke.py --desktop-fs partitions` opens the
  four MBR partitions with **Next** in Files, creates a folder on the last,
  ejects all four, reconnects the drive and checks the folder offline.
* `python3 tools/usb_hotplug_smoke.py --tree fat16-ext` boots with a workspace
  and four removable disks. FAT16 and ext4 use MBR partitions, ext2 and ext3
  use whole disks. The guest checks automatic writable mounts, creates and
  replaces files, renames them, ejects, reconnects, reads back and writes
  again. A journal-free ext4 disk must mount read-only and reject a write.
  The host checks that this disk and the workspace are unchanged and uses
  fsck.fat, mtools, e2fsck and debugfs to verify the four writable disks.
* `python3 tools/usb_hotplug_smoke.py --desktop-fs ext4` exercises New folder
  and Eject in Files, reopens the disk after insertion and checks the
  directory offline. Repeat with `fat16`, `ext2` and `ext3`.
* `python3 tools/usb_hotplug_smoke.py --tree writes` creates and replaces a
  file on each spare. It safely ejects and reconnects each device, reads
  the contents under new mount numbers and creates a second file. It
  verifies both FAT volumes with mtools, runs read-only filesystem checks
  on all three images and checks the workspace hash and unused FAT12 tail.
* `python3 tools/usb_hotplug_smoke.py --tree late-writes` puts exFAT on
  port 3 of the inner hub. It disconnects all three spares after safe
  eject, checks the returning FAT drives, then waits 45 seconds before
  reattaching exFAT. It repeats the write and readback checks above.
  The host xHCI fixture separately advances the clock by a day with an
  empty port, then supplies a connected status without a change flag.
  It checks for a single reset, no duplicate mount request and no
  disturbance to the sibling disk.
* After `make all usb-checked-monitor`, run `python3 tools/usb_hotplug_smoke.py`
  with each of `--tree checked-writes`, `--tree checked-unplug` and
  `--desktop-checked`. The disposable monitor simulates the UDisk after
  cache command rejection and links the ordinary removable media code.
  Check creation, replacement, a directory, copies spanning over 64 sectors,
  rename, deletion, safe eject, reinsertion and unexpected hub removal.
  The desktop case creates a folder in Files and checks it with mtools.
  No diagnostic request is installed. Run `make test-usb-storage test-usb-retire-block`
  for actual command rejection, exclusive access and failed verification.
* `python3 tools/usb_hotplug_smoke.py --surprise` inserts a keyboard,
  relative mouse and MBR exFAT drive after boot. It checks actual input,
  persists a marker across insertions and uses QMP disk counters to cut a
  read and a separate scratch write in progress. The read must fail, the
  original image must check clean and the interrupted copy must mount
  read-only. Use `--cycles 35` for a longer run.
* `make build/tests/xhci-host && build/tests/xhci-host --integration-lifecycle`
  replays the Air's external YSPRINGTECH `10c4:0005` mouse descriptors
  through the controller model. It checks interface report fetch, protocol
  selection, independent signed X/Y movement, held-button cancellation on
  short packets and boot fallback. The captured wheel is a signed byte
  following two 16-bit deltas. The fixture also tests repeated and reversed
  steps, AC Pan, unrelated fields and stationary pointer scrolling. The
  direct-port and hub guests require both signs of both axes and both
  wheel directions on each relative mouse before removal.
* `python3 tools/usb_hotplug_smoke.py --hub --cycles 2` checks downstream
  ports. No physical hub or USB forwarding is needed.
* `python3 tools/usb_hotplug_smoke.py --desktop` opens Files, creates a
  folder and checks that a second insertion lists it. It then opens Help,
  selects Keyboard shortcuts and injects two down and two up wheel steps.
  Expect document offsets 48, 96, 48 and 0 before and after mouse replacement.
  Logs and screenshots are under `build/review/usb-hotplug/`.
* `make test-files test-file-service test-usb-retire-block test-storage-leases`
  covers window widths, multiple selections, stale eject, open handles,
  flush failure, cache invalidation and descriptor reuse.
* For a staged Air Home release without a radio package, run
  `python3 tools/test_intel_gt_early_q35.py --release "$RELEASE" --usb-hotplug`.
  It attaches a second exFAT disk plus both input devices alongside the
  workspace in two sessions per boot, then checks both disk images and the
  saved logs. The EFI helper and direct Limine paths must both pass.

`python3 tools/usb_removal_smoke.py --iso PATH --disk PATH` boots an existing ISO
with a disposable disk copy and an emulated USB keyboard/tablet. QMP replaces
both on the same ports. Verify two successful Disable Slot completions, both
fresh devices configured and sysabi still working. The explicit retirement
and terminal stop options must instead keep their retained records inactive.
Logs are under `build/review/usb-removal`. Use `--qemu` for the emulator path.

`test-xhci` links the actual block/cache and claim sources into its host fixture.
The USB provider-retirement case primes parent, alias and independent caches;
root removal must refuse parent/alias reads without changing caller buffers,
preserve the healthy cache and retain the claim until ordinary owner release.
Fatal HID error/residue cases must stop polling/repeat and ignore late reports.
Network send/poll/service entry tests must observe root replacement before new
work, retaining pending DMA. A continuously refilled stale-event stream must
consume at most 64 events per service turn across ring cycle changes. The MMIO
model observes both halves of 64-bit writes. Software draining does not prove
endpoint/controller quiescence or authorize freeing DMA/provider records.


`test-virtio-net` now retains provider callbacks during and after DMA retirement,
including TX failure triggered from RX delivery. Successful reset must precede
every free, failed reset must pin backing, packet delivery must use a private
copy, and callback reentry/repetition must refuse work while preserving foreign
CR3 and both IRQ states. An injected free-before-stop control must fail.
`test-virtio-pci` also rejects a stop whose reset completes but whose PCI disable
write does not take effect, retaining queue identities and sticky quarantine.
These actual-source fixtures model the transport/PCI hardware and registration;
they do not qualify physical reset or SMP reclamation.


`test-net-device` covers irreversible `net_device_retire` admission, callbacks
retiring themselves with outstanding/nested references, and context/name freeing
only after a drained result. Subsequent send/poll/link/wake/inventory calls must
avoid the freed context while retaining registry-owned metadata and selection.
Unknown identities refuse retirement; tombstones cannot rebind or fail over.

`test-xhci` covers terminal halt/drain, inaccessible/stale MMIO acknowledgements,
firmware/CR3 refusal, explicit synchronous owners, provider reference refusal,
in-call command/control/bulk cancellation, bounded continuous events, retries and
idempotence without freeing backing. The prior halt helper fails the invalid-MMIO
regression. `tools/usb_removal_smoke.py --terminal-stop --iso PATH --disk PATH`
additionally runs `xhcistop` twice with live emulated input before QMP replug and
sysabi; use its normal `--qemu`/`--output` options as needed. This is terminal
shutdown; USB input cannot restart in that boot. It does not prove storage/worker
reference release, physical reset or safe xHCI allocation reclamation.


`test-usb-retire-block` combines actual USB retirement, block/cache and claim
code. It requires stable offline parent/alias descriptors, unchanged failed-read
buffers, safe saved callbacks, retained claim release, healthy cache preservation
and continued global flush refusal for a retired writable disk. Removing the
write tombstone is an explicit failing control. `test-usb-storage` also checks
initializer/request/diagnostic ownership and closed diagnostic admission.

`make test-usb-install` uses a simulated USB disk and file stream to check
admission, late detection of nonzero bytes, write ordering, disconnects,
short reads, failed writes, both flush barriers, mismatched readback and
close failure. No raw device is opened. The [two-drive self-hosting test](selfhost.md#write-a-second-usb-drive-directly-in-srvros)
uses `make smoke-selfhost-usb-write` to exercise the guest's actual xHCI,
USB storage and filesystem code. Check `build/review/selfhost-usb-write/`
for the two destination images and serial logs. Each write must reach
`usbwrite: verified`. The negative controls deliberately try an invalid
sector count, a partitioned boot drive, a missing image and a repeat write.

`test-xhci` allocates 513 scratchpads plus two metadata pages and endpoint/controller
backing for reclamation. Every free is poisoned and checked against halt/PCI/
worker/poll/probe gates; all pages must retire exactly once in batches of at most
16. Retained metadata and post-release entry points stay usable without DMA.

`tools/usb_removal_smoke.py --reclaim --usb-storage --iso PATH --disk PATH` adds a
separate disposable USB-storage disk copy, invokes terminal stop and bounded
reclaim until completion, repeats reclaim, then performs input replug and sysabi.
`--qemu` and `--output` select emulator/log paths. This is terminal DMA retirement,
not reset/re-enumeration, managed-workspace unmount or physical acceptance.


### Explicit xHCI slot retirement

`test-xhci` exercises actual driver helpers with modeled MMIO: subtree admission,
provider drain, one-command child-first Disable Slot progress, wrong-slot/timeout
refusal, retained backing, duplicate live slot containment, startup readback and
hub route exhaustion. Use `xhcislot <1..255>` at the kernel monitor only for an
explicit retirement trial. `pending-or-unproven` may require retry after progress
or owner release; no DMA is freed. Retired block/network identities remain offline.
Neither successful retirement nor `xhci_init` enables runtime re-enumeration.

The disposable Q35 proof can retire slots before whole-controller reclamation:

```sh
python3 tools/usb_removal_smoke.py --iso /absolute/candidate.iso \
  --disk /absolute/source.exfat --retire-slots --reclaim --usb-storage
```

The harness copies both disks, disables each storage/input slot, repeats retirement,
then verifies terminal halt/reclaim, input unplug/replug containment and sysabi.
It does not prove managed writable-workspace salvage, live hotplug recovery, native
hardware or SMP retirement. Keep existing review VMs outside the harness untouched.


### Hub removal and EP0 protocol-STALL recovery

`test-xhci` now covers asynchronous USB2 hub status, missed disconnect/reconnect,
child/descendant quarantine with sibling preservation, short/timeout refusal, hub
reset acknowledgement and exact Setup/Data/Status error matching. Recovery tests
verify Halted → Reset Endpoint → Stopped → fresh Set TR Dequeue publication, plus
command/state/owner/storage/TT refusal and pinned old/replacement ring accounting.

```sh
python3 tools/usb_hub_smoke.py --iso /absolute/candidate.iso \
  --disk /absolute/source.exfat --qemu qemu-system-x86_64
```

The disposable Q35 fixture boots a hub with a keyboard and a root-attached tablet.
It runs `xhciep0check <tablet-slot>` (invalid read-only descriptor → protocol STALL
→ explicit EP0 reset/fresh dequeue → valid descriptor), removes/replaces the hub
keyboard without dropping the root link, verifies the new keyboard's parent
and downstream port, then retires children before the hub and performs terminal
reclaim and sysabi. A controller may reuse a numeric slot after Disable Slot.
`xhciep0 <slot>` only recovers a previously acknowledged EP0 STALL, once; it
refuses timed-out DMA and published storage. Routed recovery requires validated
ancestry and, where applicable, the serialized single-TT cleanup described below.
This does not exercise bulk retry or a controller restart. The harness owns/stops its guest and copies the disk; preserve review VMs.


### Nested USB2 hubs and shared endpoint recovery

```sh
python3 tools/usb_hub_smoke.py --iso /absolute/candidate.iso \
  --disk /absolute/source.exfat --nested --interrupt-recovery
```

Two full-speed hubs lead to the keyboard; a root tablet exercises real EP0 STALL
recovery and command-acknowledged interrupt Stop Endpoint → fresh dequeue → new
input. Downstream remove/replacement stays quarantined, siblings survive, and
child-first retirement/terminal reclaim/sysabi follow. High-speed TT boundaries
and think-time fields are covered by actual helper tests in both context sizes,
not a physical high-speed hub claim. Normal startup selects single-TT alternate
zero; it does not select a multi-TT interface.

`xhcireset <slot> <dci>` explicitly recovers acknowledged EP0/HID STALLs only,
with stable routed identity and the applicable single-TT cleanup gate.
HID recovery requires Reset Endpoint → device clear-halt → fresh Set Dequeue;
`test-xhci` checks that exact order and negative stages. The explicit
`xhciintrcheck <slot>` diagnostic uses an owned Stop proof instead, preserving
data toggles (no reset/clear-halt on an already-stopped healthy poll). QEMU rejected
the attempted SET_FEATURE interrupt-halt injector, so actual HID STALL clear-halt
is host-modeled coverage, not VM/native acceptance. Timeouts, published storage,
network/bulk/isochronous endpoints, unsupported multi-TT/owner states and repeated
attempts refuse.
Old/staged rings remain tracked until terminal controller reclaim.


### Shared-TT cleanup and class cancellation

```sh
python3 tools/usb_hub_smoke.py --iso /absolute/candidate.iso \
  --disk /absolute/source.exfat --nested --interrupt-recovery --routed-recovery
```

The extra flag verifies EP0 recovery on the keyboard behind two full-speed hubs,
which have no high-speed TT. It does not qualify high-speed cleanup on hardware.
Host xHCI fixtures model a shared HS translator above an FS hub: require the
actual hardware USB address (different from slot ID), stable addressed/configured
contexts, both EP0 directions and single-TT index 1, plus a hub EP0 lease. Test
owner-busy/poll exclusion, missing/changed identity, first/second cleanup failure,
command timeout and closed dependent branches. Never send CLEAR_TT_BUFFER for a
periodic endpoint or issue RESET_TT. DMA stays tracked on every failed stage.

Class cancellation tests require removal to make a yielded bulk waiter ready and
wake it without claiming pending DMA completed; the caller's output remains
unchanged and no request retries. Unsafe TT-backed bulk/network ownership closes
its slow-speed dependent domain; failed hub EP0 closes the whole subtree.
`test-pointer` verifies independent USB/PS2/VirtIO button ownership and MOUSE_CANCEL
without a click-producing release. XHCI tests require cancellation on removal,
endpoint failure and explicit stop; source identities are static boot-lifetime
software records. Generic storage/network restart and ambiguous write replay stay
unavailable; terminal reference/hardware proofs still precede DMA release.


### HID report recovery and restart refusal

`test-xhci` delivers actual Transfer Events for every short length below the
accepted boot-keyboard (8 bytes), relative-mouse (3) and absolute-pointer (5)
minima. A successful USB transfer can still carry an incomplete class report:
count it as a class error, cancel that device's held input/repeat and absolute
baseline, then rearm the healthy endpoint. Parse mouse coordinates from actual
transferred bytes, never endpoint capacity. A subsequent valid report resumes
input; the first absolute report establishes a fresh baseline. Equal relative
reports each deliver movement; only absolute state can be deduplicated.

The fixture also requires published storage, registered network, ambiguous bulk
and trackpad-only endpoint recovery to refuse without command submission,
allocation or state mutation. Existing transport/retirement tests retain the
no-replay, provider-reference and hardware-quiescence requirements. No automatic
class restart or device re-enumeration is enabled.

Repeated public initialization is checked at modeled failed firmware handoff,
partial allocation, worker retirement, every bounded reclaim batch and completed
reclamation. It must preserve controller/device metadata, allocations, provider
identity and worker state without PCI rediscovery or MMIO writes. Terminal private
start/reset helpers refuse too. These are one-attempt boot-lifetime guards, not
support for a new controller generation or proof that hardware can restart.

## Air72 removable write trial

The opt-in `make air72-usb-writes` target builds a separate Air7,2 Home
kernel and a monitor for disposable QEMU tests. Ordinary kernels omit the
trial. It requires the local BCM4360 package. After `make all`, run
`python3 tools/usb_hotplug_smoke.py --tree trial`, then repeat with
`trial-checked`, `trial-mismatch` and `trial-existing`. The latter two must
leave every disk unchanged. The disposable `trial-checked` monitor
simulates a disk without cache commands during a diagnostic run. Check the real command rejection
and failure paths separately with `make test-usb-storage`. Use `python3 tools/desktop_apps_smoke.py --air72-usb-writes`
to rehearse the Text instructions without enabling writes.

For an authorized trial, verify the physical devices, their unmounted
state, backups, and the separate workspace. Use
`hardware_boot.usb_write_request` to prepare a fresh 8.3 filename
(`SR` followed by six uppercase hex digits and `.TXT`) and three tuples
of volume serial, raw sector count and filesystem sector count in FAT12,
FAT32 and exFAT order. Keep the resulting bytes local in
`build/air72-usb-writes/targets.bin`. The expected layout is a whole
FAT12 disk and two partitions starting at sector 2048, all with 512-byte
sectors. Stage the desktop volume with `--air-bcm4360-desktop-usb-writes`.
Verify the staged request and both exact-stage VM paths before installing.

An alternative request tests four primary partitions on one disposable
disk. Run `python3 tools/usb_hotplug_smoke.py --tree trial-four` and
`--tree trial-four-mismatch` after building the write trial. The second
case changes the final UUID and requires an unchanged disk. The helper
`usb_four_trial.prepare` builds a regular file in an empty directory and
returns a 72-byte request. It uses a 1 MiB MBR area followed by four
32 MiB volumes in FAT16, ext2, ext3 and ext4 order. Keep the prepared
image, request and verified backup local. Writing the image replaces
the partition table and existing filesystem data. Use only a verified,
unmounted spare with 512-byte sectors, separate from the workspace.

Stage the request in the same targets file. The trial uses the four
ordinary mounts of the same disk. It checks every ID, geometry, writable
mount, filename and flush before creating files. Each write is flushed
and verified after unmount, cache invalidation and remount while the
other three volumes remain mounted. Check for four distinct paths,
four individual receipts and `usb-write: verified all four partitions`.
Independently check each volume and proof file after return.

The three-drive trial creates one file per matching drive.
The worker checks all three matches, filename availability and supported
flushes before writing. It stops on failure. Earlier writes may remain.

Back up the entire 2,880-sector FAT12 filesystem before the trial. The
480 MiB UDisk uses the [ordinary checked mount](usb-storage-2026-10-17.md)
when its firmware rejects all four flush forms. The trial rechecks all
written sectors before remounting under the same lease and reports
`flush=0`. Check the sector counts and `failed=0` at eject. Readback
does not establish persistence after unexpected loss of power. Keep AC
connected and verify the file independently in Ubuntu. FAT32 and exFAT
require `flush=1`. Never relax the ordinary filesystem admission checks.

Verify
three distinct `usb-write: verified` file receipts, the completion line,
safe ejections and clean Home shutdown in the returned session. Keep
the files for independent read-only checks after reboot. Do not reuse
this trial image as ordinary Home.

If Home stops before saving the exit log, photograph the complete
`Home shutdown`, `usb-trial` and `usb-state` lines. The trial reports its
last step, format and number of verified files. The volume states use
`shared/include/srvros/usb_volume.h`. The report performs no device I/O.
An absent exit log leaves the trial incomplete even if Ubuntu can read
the new files. Check all unmounted filesystems without repair before
another trial.
