# Architecture

SrvrOS is a freestanding C/x86_64 kernel with
assembly entry points and ring-3 applications. It uses Limine for boot and
selected upstream libraries for ports, decoding, fonts and ACPI. The system is
still small, with explicit resource ceilings and incomplete isolation.

## Boot and storage layout

1. Limine loads the higher-half kernel and USTAR initramfs.
2. The kernel establishes memory management, descriptor tables, interrupts,
   scheduler, clock, framebuffer console and enabled device paths.
3. Live boot mounts the generated exFAT volume at `/fat` from an attached
   disk or the RAM-backed image. An [identity-bound installation](disk-installation.md#fresh-ext4-installation)
   uses an init-only bootstrap and selects a unique GPT system partition
   by GUID, role and format. New installations default to journaled ext4.
   Existing exFAT systems retain their own driver. A failed selection or
   mount stops before init without falling back to another volume.
4. System init runs startup scripts and services. The monitor can launch programs
   such as `/fat/bin/sh` or `/fat/bin/deskd`.

The regular ISO and staged physical profiles have different command lines.
Ordinary Home trials use the [hardware workflow](ubuntu-device-agent-setup.md),
with a RAM boot image, a separately identified exFAT USB workspace and a retained
Ubuntu recovery path. They do not install SrvrOS over the laptop's internal disk.
Boot diagnostics remain available through serial, `dmesg` and persisted logs;
quiet framebuffer output does not mean diagnostics were discarded.

## Kernel and process model

Physical frames come from the Limine memory map. The heap manages kernel
allocations; processes have their own page tables, ELF mappings, stacks and
file descriptors. Syscalls validate user buffers against mapped access rights.
Private anonymous/file-snapshot mappings exist; demand paging, general shared
file mappings and a production security model do not.

The scheduler preempts ring-3 processes and kernel threads. Wait queues and
bounded workers let eligible tasks sleep and resume. FPU/SSE state is preserved
across supported transitions. Scheduling, allocation and the PCI and DMA
registries run on CPU0. Frame/heap/process counters and lifetime regressions
help detect leaks and stale ownership.

The separate `make test-vtd-watch-q35` image requests a second CPU from
Limine. That CPU uses private stacks and descriptor tables, keeps interrupts
masked and monitors one DMA domain with its own clock. It can invalidate a
requester through a reserved VT-d queue while CPU0 is stopped inside a
driver. All shared mappings stay pinned. This role needs neither scheduler
participation nor locks owned by CPU0. It assumes the supervisor, memory
and remapper remain responsive. General SMP scheduling, TLB shootdowns and
native hardware recovery remain open.

The [device watch](../kernel/include/srvros/device_watch.h) accepts progress
until a gap or absolute deadline expires. The [DMA broker](../kernel/src/dma.c)
matches the PCI requester and domain generation before enabling a watched
domain. It freezes the mapping set at bind time. Revocation precedes the
hardware operation, so a returning driver cannot turn a timeout into a
successful submission. Both confirmed and uncertain stops quarantine the
claim and retain pages. Normal teardown requires a drained domain with
bus mastering off, no outstanding tickets and the interrupt route released.
The supervising CPU must acknowledge closure before pages can be unmapped.

### Bounded DMA recovery

When a driver times out, CPU0 can start recovery with the original
[armed cutoff](../kernel/include/srvros/dma.h). `dma_recovery_begin`
seals admission, including when a publication is already on the stack.
The broker accepts verified completions and prevents another caller from
draining or unmapping the domain. CPU0 calls `dma_recovery_poll` between
interrupt service opportunities. Each call restores the caller's IRQ
state. The owner signals readiness once the provider can drain without
waiting for an interrupt. The broker invokes that drain at most once.

CPU0 checks the absolute deadline and a separate poll budget through
drain, dedicated MSI retirement and supervisor closure. The provider
must bound its own hardware accesses. If the clock moves backward, the
budget expires or the domain loses ownership, the broker trips the
reserved cutoff and keeps the claim and mappings. A late reply cannot
reverse this decision. On success the caller must still synchronize the
buffers, verify translation invalidation, unmap and detach. A new
attachment needs a fresh generation. Shared interrupt owners continue
to service their devices throughout.

### Supervisor faults and interrupt ownership

An AP exception sets a permanent flag using its emergency stack. The
broker treats a live or closing watch as uncertain when that flag is set.
CPU0 may then use an independently reserved PCI cutoff to disable bus
mastering. A watched domain rejects a second invalidation callback, even
when the AP stopped halfway through a batch. An unresponsive CPU that
does not enter its trap handler cannot report failure through this flag.

CPU0 can also request a terminal stop by quarantining the domain.
The supervisor alone executes the VT-d job. A watched MSI must match
the reserved PCI requester, domain, vector and interrupt index. The
emergency batch clears both Present bits and invalidates the context,
IOTLB and interrupt entry cache. A vector already in the local APIC can
still arrive. The dispatcher checks ownership before and after service,
acknowledges a stale delivery and retains the vector and claim. The
emergency ticket cannot authorize normal MSI retirement.

For shared PCI inputs, a passive participant can join an existing
I/O APIC hold. On a live route the CPU0 dispatcher pins the original
owner's observed handler on the line selected by its vector. The owner
and handler remain pinned until the participant leaves. Pending delivery,
remote IRR, active dispatch and unfinished completion prevent release.
The [Pro receive transport](../kernel/diagnostics/pro112_rx.c) uses
this for GSI 18 while Wi-Fi's own INTx and MSI stay disabled.

The [Q35 shared interrupt tests](testing.md#supervised-shared-interrupts)
exercise that distinction with two INTx sources and a passive DMA
requester on GSI 22. CPU1 can revoke the requester while CPU0 has a
pending vector or is inside the shared handler. Only CPU0 clears device
requests and sends EOI. If CPU0 remains halted, the supervisor leaves
the shared route and its owners intact.

### Process ABI

The `int 0x80` ABI and common structures live in `shared/include/`. Version/size
headers permit bounded copy-back for structured results. Changes to those
structures must update both kernel and userspace and preserve truncation tests.
See [executable format](executable-format.md) and [porting](ports.md).

## Filesystem and I/O ownership

The VFS and block registry sit above memory-backed images, AHCI and USB mass
storage. The [ext4 driver](filesystem-drivers.md#installed-ext4-system)
uses native ownership and permissions on the installed system and journals
updates. exFAT implements file/directory traversal and mutation, allocation,
flush, mount/unmount and consistency checks. It is not journaled and does not
provide crash-atomic transactions.

Storage operations retain explicit ownership while bounded service windows allow
eligible input and console work. This improves responsiveness without claiming
general parallel filesystem mutation. USB transfer errors have bounded deadlines
and quarantine/diagnostic paths. Tests independently read back persisted content;
a successful write return alone is not the hardware acceptance criterion.

After workspace selection, a kernel thread debounces root and hub port
changes. It uses the existing xHCI control path to enumerate input devices,
hubs and bulk-only disks under the I/O owner. On removal the event path
cancels input and invalidates cached aliases immediately. Unmount, claim
release and Disable Slot must finish before the worker can recycle a disk
record or its DMA pages. Dedicated network and camera owners retain their
own teardown paths. A new insertion receives a fresh generation even when
the controller reuses a slot. Files uses that generation for paths and eject.
See [removable media](usb-storage-2026-10-17.md#startup-and-runtime-insertion-on-xhci).

Desktop applications delegate blocking file/image work to separate workers.
They report completion back to their event loops instead of waiting synchronously
inside input handlers. Exit/cancellation must preserve ownership until in-flight
operations can safely complete or be refused.

## Native desktop

`userspace/deskd/` is the current compositor. It owns global menus, dock, launcher,
window frames, focus, arrangement, pointer routing, clipboard, notifications and
presentation. Applications own their content and send frames through the desktop
client protocol and kernel-managed surfaces. The compositor caches accepted
frames and presents damage to the linear framebuffer in software.

`userspace/widgets/` provides shared models/controllers and rendering primitives:
buttons, edits, lists/tables, scrollbars, menus, dialogs and other reusable
controls. App code builds workflows from those controls; global desktop behavior
belongs in the compositor. See the [toolkit guide](../userspace/widgets/README.md)
and [native desktop guide](native-desktop.md).

The native apps are Files, Text, Terminal, Preview, Sketch, Find Files, Calculator,
System, Network Utility, Settings, Clock and Help. Terminal uses a PTY-backed
shell. Preview delegates bounded PNG/JPEG/BMP decoding to an image worker;
Sketch and screenshot saves also use workers. Preferences and documents can be
saved on the persistent USB workspace.

Input queues, client response deadlines and surface generations are bounded.
An interrupted pointer interaction sends cancellation rather than a normal click
release; cancellation must preserve unrelated keyboard packets. Pending input
and control packets get a delivery attempt before response timeouts are applied.
These contracts have host/VM regressions; the machine record distinguishes the
accepted native interactions from cases covered only by synthetic tests.

Window records, GUI queues and surfaces now grow under separate byte budgets;
sixteen inline compositor records are bootstrap storage, not a count ceiling.
Client geometry remains bounded to 1440×900 logical pixels with software rendering.
Native 2× backing and built-in font rasters preserve logical app geometry; surface
and cache quotas count physical pixel bytes. Settings confirms live scale and
QEMU VirtIO resolution changes with timed rollback. GPU discovery is not GPU rendering acceleration. The older
`gui`/`displayd`/`gui2` stack remains for historical regressions and is not the
current desktop entry point; its [archived architecture](history/architecture-before-native-desktop.md#gui)
is retained for reference.

A process connection dispatches explicit, non-reused window identities. Normal
Text owns multiple independent documents in one process; other apps can retain
the single-window wrapper. Text/Files share lazy bounded file-worker pools and
wait for GUI plus nonblocking worker pipes without adding a dispatcher per window.
Accepted file work drains before its owner or transport retires. Dynamic metadata,
pixel caches, process slots and descriptor budgets remain separate constraints.
Protocol v15 adds one-level same-process modal dialogs, cancellable application
Quit and existing-process Text/Preview file routing. Normal desktop exit preserves
owned Save/Discard/Cancel prompts while accepted work drains; emergency exit is
separate. See [application lifecycle](desktop-application-lifecycle.md),
[desktop connections](desktop-connections.md), [window capacity](window-capacity.md)
and the [API evolution plan](desktop-api-evolution.md) for implemented contracts
and remaining work. Host/QEMU acceptance includes 128 small windows and 32 normal
Text documents; physical acceptance remains scoped in the machine record.

## Networking and services

The network stack provides Ethernet/IPv4, ARP, ICMP, DHCP, DNS A lookups, UDP and
a small TCP implementation. e1000 is the standard QEMU path; CDC ECM USB
networking has separate VM coverage. User processes use network file descriptors,
readiness calls and bounded socket tables. `webd` serves static files, while
init scripts and `svscan` provide service startup, logging and restart policies.
This is useful experimental infrastructure, not an internet-facing production
network stack. The [POSIX compatibility audit](posix-compatibility.md) separates
working subsets, semantic gaps and compatibility stubs; full POSIX conformance
and Linux binary compatibility have not been achieved.

## Device and ACPI boundaries

Drivers are selected from observed model/controller/descriptor evidence. The
reference Air's USB topcase is not assumed to be an SPI device, nor are other
Macs automatically covered by the Air's register and codec gates.

Native brightness, HDA audio and temperature/fan sampling have distinct provider
and diagnostic boundaries. Read-only CPU energy telemetry is opt-in, with bounded
Air measurements recorded in the power guide. The ordinary Home battery service
and cached indicator have Air7,2 acceptance; startup remains explicitly opt-in.
This does not accept suspend/resume or calibrated battery-life estimates.

Keep these ACPI uses separate:

- A restricted, isolated resource probe with bounded execution and private
  snapshots; ordinary desktop startup omits it.
- A separate Q35-only full-uACPI VM kernel exercising real SCI, worker ownership,
  EC/SMBus/SBS fixtures, namespace initialization and teardown failures. It does
  not itself accept native firmware regions, GPEs or battery support on a laptop.
- The explicitly selected native battery runtime with captured platform/resource
  gates, cached service reads and owned lifecycle. Its machine-specific evidence
  is recorded in the [battery service contract](battery-service.md) and unit
  records; sibling profiles require their own evidence.

See the [uACPI port](../ports/srvros/uacpi/PORT.md) and
[power telemetry guide](power-telemetry.md) for exact gates and remaining work.

## Source map and validation

| Source | Responsibility |
| --- | --- |
| `kernel/src/main.c` | Bootstrap and selected diagnostic flows |
| `kernel/src/arch/x86_64/` | Traps, syscalls, CPU/platform and interrupt plumbing |
| `kernel/src/memory/` | Frames, heap and virtual memory |
| `kernel/src/process.c`, `kernel/src/scheduler.c` | Process lifetime, scheduling and waits |
| `kernel/src/drivers/` | USB, storage, input and laptop providers |
| `kernel/src/installed_root.c`, `kernel/src/fs/`, `kernel/src/vfs.c`, `kernel/src/block.c` | Installed root selection, filesystem drivers and block paths |
| `kernel/src/gui.c`, `userspace/deskd/`, `userspace/widgets/` | Desktop transport, compositor and toolkit |
| `userspace/lib/`, `ports/srvros/` | Userspace support and upstream adapters |
| `tools/` | Host tests, QEMU harnesses and hardware evidence collection |

Host tests exercise actual portable subsystem code and injected failures. VM
harnesses exercise kernel/user transitions and workflows in disposable guests.
Physical tests validate only the matching machine, payload and observed actions.
See [testing](testing.md) and [current status](status.md). The
[earlier detailed architecture](history/architecture-before-native-desktop.md)
contains historical CLI/libc inventories; it is not the current support contract.
