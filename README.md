# SrvrOS

The native desktop is developed across three pinned repositories:

| Repository | OS checkout path | Owns |
| --- | --- | --- |
| [SrvrUI](https://github.com/PaulMDemers/SrvrUI) | `userspace/widgets` | Pure native widgets and themes |
| [SrvrApps](https://github.com/PaulMDemers/SrvrApps) | `userspace/apps` | Native desktop applications |
| [SrvrPorts](https://github.com/PaulMDemers/SrvrPorts) | `ports` | Ports, adapters and pinned upstream sources |

Use `git submodule update --init --recursive` after updating an existing checkout.
See [repository integration](docs/repository-organization.md) for ownership,
branches, coordinated changes and the Silver theme brief. The
[agent entry point](AGENTS.md) links to setup, tests and repository skills.

**A from-scratch x86_64 operating system, growing into a useful desktop for older Macs.**

SrvrOS has its own kernel, Unix-like userspace and native desktop. The first
physical target is the MacBook Air **MacBookAir7,2**. A shell, networking and
small server workloads remain part of the project alongside the desktop.

This is an experimental OS under active development. It boots and runs useful
workflows, but it is not a daily-driver replacement or a production server.
Start in QEMU; hardware support is specific to the devices actually tested.

![SrvrOS Text and Files running in QEMU](docs/assets/screenshots/current/desktop-files-text.png)

*Actual native desktop, captured in QEMU at 1440×900. Sample documents;
no mockup or browser UI. [More screenshots and provenance](docs/screenshots.md).*

## What works today

- **Native desktop:** global menus, dock, launcher, movable/resizable windows,
  maximize/restore, tiling, running-window dock indicators and restore/cycling,
  Alt-Tab and same-app switching, keyboard menus, owned Close dialogs, clipboard,
  context menus, notifications and screenshots.
- **Twelve apps:** Files, Text, Terminal, Preview, Sketch, Find Files, Calculator,
  System, Network Utility, Settings, Clock and Help. Controls live in a
  [shared widget library](userspace/widgets/README.md).
- **Kernel and userspace:** preemptive scheduling, ring-3 ELF programs, virtual
  memory, a shell with jobs/pipelines/scripts, a growing libc compatibility layer
  and selected source ports. The [portable C/POSIX profile](docs/posix-supported-profile.md)
  describes tested contracts and remaining compatibility limits.
- **Storage and networking** include USB mass storage, AHCI, e1000, a small IPv4
  stack and static HTTP serving. Fresh installations use ext4. The usual laptop
  workflow boots from RAM and saves files to a separate exFAT USB workspace.
  [Removable storage](docs/filesystem-drivers.md) supports FAT12/16/32, exFAT
  and ext2/3/4, including multiple partitions on one drive.
- **Reference MacBook Air:** built-in keyboard and trackpad, USB file workflows,
  panel brightness, speaker volume and temperature/fan readings have physical
  evidence. Exact acceptance boundaries are in the [status page](docs/status.md).

## Mac compatibility

Seven Intel Macs have run the native desktop. These results apply to the
tested units and boot profiles. Select a model for its hardware record or
see the [full compatibility matrix](docs/device-compatibility.md) for all
22 capabilities, test conditions and known limitations.

| Model | Desktop | Tear-free display | Internal Wi-Fi | Battery level | Lid sleep and wake |
| --- | --- | --- | --- | --- | --- |
| [MacBookAir6,1](docs/machines/macbookair6-1.md) | Yes | Yes | Yes | Yes | — |
| [MacBookAir6,2](docs/machines/macbookair6-2.md) | Yes | Yes | Yes | Yes | — |
| [MacBookAir7,1](docs/machines/macbookair7-1.md) | Yes | Yes | Yes | Yes | — |
| [MacBookAir7,2](docs/machines/macbookair7-2-current.md) | Yes | Yes | Yes | Yes | — |
| [MacBookPro8,1](docs/machines/macbookpro8-1.md) | Yes | Yes | Limited | Yes | Yes |
| [MacBookPro11,2](docs/machines/macbookpro11-2.md) | Yes | Yes | — | Yes | — |
| [MacBookPro11,3](docs/machines/macbookpro11-3.md) | Planned | — | — | — | — |
| [MacBookPro12,1](docs/machines/macbookpro12-1.md) | Yes | Blocked | Blocked | Yes | — |
| [Macmini7,1](docs/machines/macmini7-1.md) | Planned | — | — | — | — |

**Yes** means verified on the recorded unit. **Limited** indicates narrower
coverage. **Blocked** indicates a known technical obstacle. **—** means no
qualifying native result was found.

All four Air models require a private BCM4360 package for internal Wi-Fi.
Air6,2 verified DHCP and both automatic and manual Ping. Its saved-network
startup was tested in simulation only. No model has a verified internal-disk installation.
See the [roadmap](docs/roadmap.md) for upcoming work.

## Try it in QEMU

On **Apple Silicon macOS**, follow the [macOS setup guide](docs/macos-development.md).
It builds with native ARM64 Zig and opens the x86_64 desktop through QEMU TCG.

On x86_64 Ubuntu, install the host tools, then build from source:

```sh
sudo apt-get update
sudo apt-get install -y --no-install-recommends \
  build-essential bison git python3 python3-pil xorriso \
  qemu-system-x86 qemu-system-gui ovmf acpica-tools
git clone --no-recurse-submodules https://github.com/PaulMDemers/SrvrOS.git
cd SrvrOS
git submodule update --init -- ports
git -C ports submodule update --init --depth 1 -- upstream/node
git submodule update --init --recursive
make check-host
make -j2 all
make run
```

The shallow pinned Node source is available to port tools; the other submodules
retain their recorded revisions and full histories.

The build fetches pinned Limine components and a checksum-verified Zig 0.15.2
compiler. Internet is needed for the first build. At the guest's `srv>` prompt:

```text
run /fat/bin/deskd
```

Use **Command/Meta-Space** for the launcher, **F1** for Help, and the **SrvrOS →
Return to console** menu to leave the desktop. The [desktop guide](docs/native-desktop.md)
explains apps, gestures and shortcuts. To try the shell instead:

```text
run /fat/bin/sh
```

`make run` uses the embedded RAM-backed filesystem; changes disappear when the
VM exits. `make run-ahci-net` attaches `build/srvros.exfat` as a writable VM disk
and forwards host port 8080 to guest port 80. Test harnesses use disposable disk
copies. See [development setup](docs/development.md) for build artifacts,
MSYS2, optional locally unpacked tools and troubleshooting.

For a persistent installation on Linux, install `e2fsprogs` and `fakeroot`.
`make install-image` builds the boot components and a journaled ext4 system
volume. Follow the [disk installation guide](docs/disk-installation.md#fresh-ext4-installation)
to assemble a bootable GPT image in a new directory.

## Build, test, contribute

```sh
make -j2 all usb-image test-core test-desktop
make smoke
python3 tools/desktop_settings_smoke.py
make check-docs
```

Run VM harnesses sequentially in one checkout. The base smoke suite and native
desktop checks cover different paths; neither proves physical hardware support.
See [testing](docs/testing.md), [contributing](CONTRIBUTING.md) and the
[architecture](docs/architecture.md).

For new hardware, start with the [device bringup standard](docs/device-bringup.md).
Use the [Ubuntu device setup guide](docs/ubuntu-device-agent-setup.md) for commands.
It covers model inventory, an exFAT flash drive, a recoverable GRUB one-shot boot,
exact-image rehearsal and result collection. Keep Ubuntu and a known-good payload
available; the filesystem has no power-loss journal. Hardware agents maintain
[separate machine records](docs/machines/README.md).

## Find your way around

| Directory | Contents |
| --- | --- |
| `kernel/` | Kernel, drivers, scheduler, filesystems and network stack |
| `userspace/` | Applications, libc compatibility and shared UI toolkit |
| `shared/include/` | Kernel/userspace ABI definitions |
| `boot/`, `initramfs/` | Boot configuration and initial files |
| `ports/` | Upstream dependencies and SrvrOS adapters |
| `tools/` | Image builders, inventory, VM tests and hardware workflow |
| `docs/` | Current guides, support records and dated engineering history |

[Documentation index](docs/README.md) · [Support status](docs/status.md) ·
[Roadmap](docs/roadmap.md) · [Release notes](docs/release-notes.md) ·
[Security](SECURITY.md)

## License

Original SrvrOS code is available under the [MIT License](LICENSE).
Bundled dependencies, fonts and tools retain their own notices; see
[third-party materials](THIRD_PARTY.md).
