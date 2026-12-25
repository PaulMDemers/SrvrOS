# Running Wayland clients on the native desktop

This experimental bridge runs a single software-rendered xdg-shell window
inside an ordinary SrvrOS application bundle. The normal desktop and ISO
build have no new dependencies. The bridge is a development target for
trusted clients. GTK and Qt applications are still future consumers.

## Build and test

Use the matched OS and SrvrPorts branches. Start with the [Ubuntu host
setup](development.md) and the [port prerequisites](../ports/srvros/wayland/PORT.md).
Add a host `wayland-scanner` from `libwayland-bin`, curl, patch and Pillow.

```sh
tools/host-env.sh make -j4 all srvros-sysroot
tools/host-env.sh python3 ports/srvros/wayland/build.py --fetch
tools/host-env.sh python3 tools/wayland_smoke.py --save-demo build/wayland/preview
```

With a locally unpacked scanner, add
`--scanner build/wayland/host/usr/bin/wayland-scanner` to the second
command. Omit `--fetch` after the checked archives are cached. The last
command builds the applications and runs a disposable 1280×800 QEMU
guest. Omit `--save-demo` for repeat tests. The option requires a new
directory and saves the tested ISO and a pristine copy of the guest disk.

The test exercises the following cases.

* A separate negative client receives the Wayland invalid-stride error for
  a 64-pixel XRGB row with only 64 bytes.
* Alpine Lake uses a 64-byte offset and 16 bytes of padding per row.
  It overwrites the released mapping. The test checks actual framebuffer
  colors, clicks to change the scene, opens native Text alongside it,
  closes Text and resizes the Wayland window from 480×320 to 1262×623.
* Weston's upstream `simple-shm` client receives frame callbacks and redraws
  continuously. The test compares two screen captures inside the window.
* Both sessions must retire their native windows, reap their children
  and leave no pool names behind. Logs and PNGs are under
  `build/review/wayland/`. Run `tools/host-env.sh make -j4 test-desktop`
  separately for the native desktop host suite.

## Try the saved guest

From the SrvrOS root, start a graphical QEMU with a temporary disk overlay.

```sh
tools/host-env.sh qemu-system-x86_64 -M q35 -m 512M -boot d \
  -cdrom build/wayland/preview/srvros.iso \
  -drive if=none,id=disk,file=build/wayland/preview/disk.exfat,format=raw,snapshot=on \
  -device ich9-ahci,id=ahci -device ide-hd,drive=disk,bus=ahci.0 \
  -device qemu-xhci,id=xhci -device usb-kbd,bus=xhci.0 \
  -serial stdio -monitor none -no-reboot
```

At the serial `srv>` prompt run `run /fat/bin/deskd --bundle /fat/apps/Wayland.app`.
Click inside the lake to switch between day and night. Use the native window
controls to resize and close. Press Ctrl+Alt+Esc in the guest to end the
desktop session. At the next prompt run
`run /fat/bin/deskd --bundle /fat/apps/Weston.app` for the upstream sample.

## Integration contract

The bundle entry is `Contents/bin/bridge`. Its sibling `Contents/bin/client`
is a statically linked SrvrOS Wayland executable. Only the native bridge
owns a [desktop connection](desktop-connections.md). It launches the child
with one inherited Unix stream endpoint in `WAYLAND_SOCKET`. The other
endpoint is registered once with libwayland-server. No desktop admission
rules change. There is no system listener or general peer authentication.

[bridge.c](../userspace/wayland/bridge.c) translates a single xdg_toplevel,
configure acknowledgements, title, pointer motion and primary button,
frame callbacks and close requests. It uses a 10 ms event loop timeout since
the native combined GUI wait set cannot watch sockets. The bridge copies
committed XRGB8888 or premultiplied ARGB8888 rows from a read-only pool
before returning the buffer to the client. Alpha is flattened against black.
The last snapshot is clipped or padded during resize. A frame callback
indicates native submission. It provides no scanout timestamp. On shutdown
the bridge drains native releases and the close acknowledgement before
disposing of the canvas.

The tested profile uses a single seat, one surface, one outstanding frame
callback and one outstanding configure. Only the subset of requests used by
the two clients is supported. Missing request handlers return protocol errors.
Pools use immediately unlinked temporary files on the disposable exFAT
volume, capped at 16 MiB per pool. Logical buffers are limited to 1440×900.
This proof does not qualify arbitrary clients, real hardware, sustained
performance, multiple top-level windows, popups, keyboard input, clipboard
or accelerated rendering.

The next toolkit gate is keyboard input with a real keymap and modifier
state, followed by the font and text stack and a small Qt Widgets program.
Use protocol requests from real clients to prioritize additional operations.
