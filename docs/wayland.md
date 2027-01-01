# Running Wayland clients on the native desktop

This experimental bridge runs one software-rendered Wayland client per
SrvrOS application bundle. Each client can create multiple xdg-shell windows. The standard desktop can
include the [GTK and Qt editors](#desktop-image) when the ports are built.
The bridge is a development target for
trusted clients. The guest tests cover the C demo, Weston, GTK 3 and static
Qt Widgets applications. The Linux host runs the Qt applications against
a test desktop. A separate QtCore test runs without opening a window.

## Build and test

Use the matched OS and SrvrPorts branches. Start with the [Ubuntu host
setup](development.md) and the [port prerequisites](../ports/srvros/wayland/PORT.md).
Add a host `wayland-scanner` from `libwayland-bin`, GNU Bison, gperf, curl, patch and Pillow.

```sh
tools/host-env.sh make -j4 all srvros-sysroot
tools/host-env.sh python3 ports/srvros/wayland/build.py --fetch
tools/host-env.sh python3 ports/srvros/wayland/fonts.py --fetch
tools/host-env.sh python3 tools/wayland_smoke.py --save-demo build/wayland/font-preview
```

With a locally unpacked scanner, add
`--scanner build/wayland/host/usr/bin/wayland-scanner` to the second
command. The third accepts `--gperf PATH` for a local gperf.
Omit `--fetch` after the checked archives are cached. The last
command builds the applications and runs a disposable 1280×800 QEMU
guest. Omit `--save-demo` for repeat tests. The option requires a new
directory and saves the tested ISO and a pristine copy of the guest disk.

The test exercises the following cases.

* The guest compiles the embedded keymap with libxkbcommon. It checks 85
  key mappings, modifier masks, shifted letters and punctuation, release
  handling, repeat suppression and focus reset.
* A separate negative client receives the Wayland invalid-stride error for
  a 64-pixel XRGB row with only 64 bytes.
* The client matches two bundled families and checks the ffi ligature in
  “office” and right-to-left lam-alef shaping in “سلام”. The host checks
  antialiased text inside the day, night, edited and resized frames. It
  compares the title pixels before and after editing, excluding the native
  window decorations.
* Alpine Lake uses a 64-byte offset and 16 bytes of padding per row.
  It overwrites the released mapping. The test checks actual framebuffer
  colors, clicks to change the scene, opens native Text alongside it,
  closes Text and resizes the Wayland window from 480×320 to 1262×623.
  It exercises all four Shift and Caps Lock combinations, edits the title
  with Ctrl+U, Backspace and shifted punctuation, then checks shortcuts
  after focus returns from Text. See `keyboard.png` for the edited title.
* Weston's upstream `simple-shm` client receives frame callbacks and redraws
  continuously. The test compares two screen captures inside the window
  and sends Escape to the upstream keyboard handler.
* Both sessions must retire their native windows, reap their children
  and leave no pool names behind. Logs and PNGs are under
  `build/review/wayland/`. Run `tools/host-env.sh make -j4 test-desktop`
  separately for the native desktop host suite.

## Try the saved guest

From the SrvrOS root, start a graphical QEMU with a temporary disk overlay.

```sh
tools/host-env.sh qemu-system-x86_64 -M q35 -m 512M -boot d \
  -cdrom build/wayland/font-preview/srvros.iso \
  -drive if=none,id=disk,file=build/wayland/font-preview/disk.exfat,format=raw,snapshot=on \
  -device ich9-ahci,id=ahci -device ide-hd,drive=disk,bus=ahci.0 \
  -device qemu-xhci,id=xhci -device usb-kbd,bus=xhci.0 \
  -serial stdio -monitor none -no-reboot
```

At the serial `srv>` prompt run `run /fat/bin/deskd --bundle /fat/apps/Wayland.app`.
Click inside the lake or press Space to switch scenes. D selects day and N
selects night. Press Enter to edit the window title, type US ASCII and press
Enter to repaint the scene with the new title. Backspace deletes a character, Ctrl+U clears the draft and
Escape cancels editing. Outside the editor, Escape closes the application.
M toggles maximize, F toggles fullscreen and I minimizes the window.
Press R and drag inside the window to resize from its bottom right corner.
P toggles a 12×8 pixel marker to test partial updates.
S cycles the sample child through drawing, clipping, restacking and removal.
With the pointer inside, T requests a text cursor and B selects a bitmap.
Press G and then drag inside the window to exercise a local drag icon. Press Ctrl+Alt+Esc to end the
desktop session. At the next prompt run
`run /fat/bin/deskd --bundle /fat/apps/Weston.app` for the upstream sample.

## Integration contract

The bundle entry is `Contents/bin/bridge`. Its sibling `Contents/bin/client`
is a statically linked SrvrOS Wayland executable. Only the native bridge
owns a [desktop connection](desktop-connections.md). It launches the child
with one inherited Unix stream endpoint in `WAYLAND_SOCKET`. The other
endpoint is registered once with libwayland-server. Bundled clients also
receive `SRVROS_BUNDLE_ROOT` to locate their resources. The bridge opts in to managed window state. There is no system listener or general peer authentication.

[bridge.c](../userspace/wayland/bridge.c) maps each xdg_toplevel to a
native window. A top-level with a parent becomes a native modal dialog,
with one live child per parent and up to two levels of nesting. Native opens
are serialized. Each window has its own configure serial, buffer snapshot,
output membership and frame callback. The bridge routes keyboard and
pointer events by window. Desktop context actions become right-clicks
or Menu key events. Both scroll axes use the native logical deltas.
An unanswered close request is canceled after two seconds so an editor
can ask whether to save. When idle, the bridge waits for native GUI input
and the private Wayland stream together. SrvrOS implements this socket
pair as a duplex pipe. A 100 ms deadline services connector discovery.
In-flight transfers and busy connections use a 10 ms fallback.

The bridge snapshots committed XRGB8888 or premultiplied ARGB8888 pixels
before releasing the shared buffer. For unchanged, unscaled, unrotated
buffers it copies the bounding rectangle of pending surface damage.
First frames, mapping changes and missing damage use a full snapshot.
For a single layer matching the desktop canvas, the bridge accumulates
changes through publication and clips composition, surface upload, desktop
cache updates and scene damage to that rectangle. Multiple layers, geometry
changes and retries use full frames. Popups blend
over their parent. Top-level alpha is flattened against black.
The last snapshot is clipped or padded during resize. A frame callback
indicates native submission. It provides no scanout timestamp. On shutdown
the bridge drains native releases and the close acknowledgement before
disposing of the canvas.

### Window controls

The bridge requests maximize, restore, fullscreen and minimize from deskd.
Initial state travels with the open request. Later state changes return
through a native configure or a state update at the current generation.
Fullscreen uses the output containing the window. The output argument
is advisory. If that display exceeds native surface limits the current
mode is retained. Minimized windows return via Alt+Tab. Interactive
resize requires a current pointer press on that window and a matching
native capture. Native bounds and memory limits still apply.

The [subcompositor](../userspace/wayland/subsurface.h) supports nested
children of toplevels and popups within the twelve surface slots. Create
parents first. Positions are relative to each parent. The native canvas
clips the tree, so a child can extend outside its immediate parent. Drawing
and input follow the same stacking order. Changes to position and stacking
latch with the parent commit. A synchronized ancestor also holds updates
from desynchronized descendants.

Cursor shape and bitmap requests require the latest pointer enter serial.
Text, link, crosshair, copy, move, unavailable and edge resize shapes map
to native cursors. The [bridge](../userspace/wayland/pointer_image.h)
snapshots shared memory images before releasing them. The desktop accepts
premultiplied ARGB cursor and drag images up to 64×64 logical pixels, with
offsets limited to 64 pixels per axis. Larger images fall back to native
shapes. A null pointer surface hides the cursor until another selection
or pointer leave.

Run the following after building the toolkit desktop image.

```sh
tools/host-env.sh python3 tools/wayland_smoke.py --windows --gtk-editor --editor --kernel build/kernel/srvros.elf
```

The Alpine Lake client tests a child drawing independently before the
parent commits, clipped stacking above and below the parent, fullscreen from maximized,
restoring both states, minimize and reactivation, and a bottom-right
resize. In the editors use **View → Full Screen** or **F11** to enter
and leave fullscreen. The guest test checks both transitions and samples
the painted canvas outside the original window. It reports elapsed host
time from F11 to the first full-size buffer and to a visible repaint.
Screen capture polling adds up to a sampling interval to the latter.
The test also compares every pixel of the demo before and after adding
and removing a small marker. In the editors it browses from
`/fat/tmp` to `/fat` and back before saving and reopening each document.

### Menus and clipboard

Menus use xdg_positioner and xdg_popup v1. The bridge anchors and clips
a chain of popups within its native parent. It applies requested flips,
slides and size constraints in that order. Pointer coordinates follow the
topmost hit surface. A button press keeps its original target until
release or the start of a data-device drag. An outside press dismisses
a grabbed popup and consumes the matching release.

The bridge copies a surface's [input region](../userspace/wayland/input_region.h)
when requested and applies it on the next commit. Up to 64 rectangle
additions and subtractions are evaluated in surface coordinates. A null
region restores the full surface, while an empty region excludes all
pointer hits. The limit applies only when assigning a region for input.
Opaque hints still allow arbitrary regions.

The [data device](../userspace/wayland/clipboard.c) uses the desktop's
focused-window clipboard protocol. The bridge offers a fresh snapshot on
focus and requests a copy from the selected source over a pipe. It accepts
plain UTF-8 text, HTML, RTF, URI lists, PNG and JPEG. The bridge fetches
one representation at a time, preferring an explicit UTF-8 target for text.
A single publication holds up to 256 KiB in total, including at most 64 KiB
of plain text. The bridge and desktop pass encoded bytes unchanged. They do
not parse markup, load URLs, convert images or synthesize missing formats.

The desktop stages the entire snapshot before replacing the previous copy.
A stalled source, an oversized representation or an invalid transfer cannot
publish a partial snapshot. Transfers are nonblocking. Focus changes
invalidate the bridge's active offers and input serials. A completed copy
outlives the source. Clients using the original clipboard API get just the
plain-text prefix, empty for an image-only selection. A native client can
opt into the larger buffer and format table through
[desk_clipboard.h](../userspace/lib/include/srvros/desk_clipboard.h).
Primary selection is still separate work. The bundled editors edit plain
text, so use a client accepting rich data when testing images or markup.

Run the following with Linux GTK 3 and Qt 6 Wayland development files.
The test uses separate processes, each with its own bridge. The desktop
fixture saves the completed snapshot between launches, then checks both
directions for text, HTML, URI and decoded PNG pixels. Pass
`--gtk-prefix` and `--qt-prefix` for private tool installations.

```sh
tools/host-env.sh python3 tools/wayland_clipboard_smoke.py
```

For native coverage, build the matching Qt Widgets and GTK 3 targets and run

```sh
tools/host-env.sh python3 tools/wayland_smoke.py --clipboard --kernel build/kernel/srvros.elf
```

This uses the editor bundle slots on a disposable disk for two test clients.
GTK publishes four formats. Qt verifies the text, HTML, local URI and PNG
signature, then copies the selection back. The base Qt build relays the PNG
bytes. GTK decodes the returned image and checks its dimensions and color.
The media profile decodes the GTK image and sends a new PNG with a changed
pixel. Use `--clipboard --viewer` to require that pixel at GTK.
Run the clipboard probes separately from `--gtk-editor`, `--editor`,
`--compose`, `--settings` and `--save-demo`.
The ordinary editor bundles and release image are unchanged by the test.

### Wayland drag offers

The private seat advertises `wl_data_device_manager` up to version 3.
A drag must match the originating surface and the active pointer press.
The [drag handler](../userspace/wayland/drag.c) sends separate offers as
the pointer enters and leaves surfaces. It forwards the destination's
file descriptor to the source for the requested MIME type. The offer
can carry UTF-8 text, a multi-item `text/uri-list` or other formats
understood by the client. Up to 32 distinct MIME names of 127 bytes
each are retained. The bridge does not parse or fetch dropped URLs.

Version 3 defaults to copy. Shift requests a move when the source
and destination both support it. Older protocol versions use copy.
Escape, loss of focus and source retirement cancel a pending drag.
Clipboard offers have a separate lifetime. While the source holds native
capture, its drag icon moves with the pointer beneath the copy or move
indicator. Release or cancellation removes the icon.

Each bundled process has a private Wayland server. The desktop relays
[plain text](#selected-text) between editor processes. Other MIME types
remain within the client. Files uses [local file drops](#local-file-drops).
The socket fixture
in `tools/test_wayland_clipboard.c` runs with versions 1 and 3 as part
of the Linux bridge smoke tests.

## Desktop image

Build the [GTK 3 port](#native-gdk-and-gtk-3-on-wayland) and the
[Qt Widgets clients](#native-qt-widgets-window) in the same checkout first.
For **Image Viewer**, use the [Qt media profile](#qt-image-viewer)
when building Qt. Then run the following to require both editors and
test the release ISO.

```sh
tools/host-env.sh make -j3 DESKTOP_TOOLKITS=1 all
tools/host-env.sh python3 tools/desktop_toolkit_smoke.py
tools/host-env.sh python3 tools/desktop_toolkit_smoke.py --attached
# With the Qt media profile
tools/host-env.sh python3 tools/desktop_toolkit_smoke.py --viewer
tools/host-env.sh python3 tools/desktop_toolkit_smoke.py --live-documents
tools/host-env.sh python3 tools/desktop_toolkit_smoke.py --documents
tools/host-env.sh python3 tools/desktop_toolkit_smoke.py --drops
tools/host-env.sh python3 tools/desktop_toolkit_smoke.py --drag-data
tools/host-env.sh python3 tools/desktop_toolkit_smoke.py --text-transfer
tools/host-env.sh python3 tools/desktop_toolkit_smoke.py --text-transfer gtk-to-qt
tools/host-env.sh python3 tools/desktop_toolkit_smoke.py --text-transfer qt-to-gtk
```

The default `DESKTOP_TOOLKITS=auto` includes both editors when both
ports and the Wayland bridge dependencies are staged. It adds
`/fat/apps/ImageViewer.app` when the current Qt build also provides the
`srvros_viewer` target and executable. A reduced Widgets build still
ships the editors alone, even if an older viewer binary remains. A fresh checkout
still builds the base desktop without downloading toolkit sources. Set
`DESKTOP_TOOLKITS=0` to build the base image even with the ports present.
The selection affects the standard exFAT volume in the live ISO and the
ext4 installation payload. Compact device images and self-hosting builds
keep their own bundle lists. The Hello programs remain test fixtures.

At the `srv>` prompt run `run /fat/bin/deskd --apps` if the desktop
is not already active. Press Super+Space and search for **GTK Editor**
or **Qt Editor**. On the media build, search for **Image Viewer** to
launch the viewer without a file. You can also open a PNG from Files
with **Ctrl+Shift+O** or drop it onto the viewer. The built-in Preview
remains the default. A live session opens the full chooser directly when
the built-in choices already fill the compact dialog. The `--viewer` test
opens a PNG with a space and uppercase extension both ways, checks the
pixels and verifies that the original file stayed unchanged.

The desktop checks the system bundles in its background catalog worker.
The toolkit apps use the existing private Wayland bridge and keep the
built-in Text editor as the default document handler. They take no
profile installation slots. The editor bundle roots are `/fat/apps/GtkEditor.app`
and `/fat/apps/QtEditor.app`. When a staged Qt client changes,
the build uses Ninja to refresh it. Keep the same host
tools and library path available as for the Qt Widgets build.

In Files select a document and press **Ctrl+Shift+O** for **Open With**.
The two editors accept `.txt`, `.md`, `.log`, `.csv`, `.json`, `.ini`,
`.conf` and `.xml`, ignoring extension case. Both open UTF-8 text up to
1 MiB without NUL bytes. Each choice starts a new editor window with the
absolute path as one argument. Save writes to that file.

* In a live session without a persistent profile, pick **More apps…**
  and choose an editor for this opening.
* In a persistent profile, select the editor directly or choose **Always
  use** to remember it for that extension. **Use System Default** clears
  the preference. An unavailable editor falls back to the built-in handler.

Both document tests use disposable copies of the AHCI disk. They check
that an unrelated extension is excluded and compare the saved bytes after
editing a UTF-8 file with a space in its name and CRLF line endings.
The profile test also exercises reopening with Enter and changing defaults.

The first toolkit ISO boot entry and the diskless QEMU launch targets
set `srvros.ram-fallback=on`. When there is no AHCI or VirtIO system
disk, the kernel mounts a writable 256 MiB exFAT volume. The embedded
image stays immutable. The toolkit ISO stores the boot disk as a GNU
sparse tar member when it can omit at least 1 MiB of trailing zeros.
The kernel maps the stored prefix and a shared read-only zero page
for the rest before launching applications. This keeps free disk space
from consuming the RAM needed to start both editors, including when an
attached disk supplies the root. The standalone `build/initramfs.tar`
and the disk image remain full size.

If the kernel refuses the client spawn for lack of memory, the bridge
closes its descriptors, removes its private runtime and exits with
status 75 after successful cleanup. For a known toolkit bundle that
never opened a window, the desktop names the app and suggests closing
another app before retrying. A cleanup failure or a later client crash
still follows the normal error path. See [memory pressure during
launch](development.md#memory-pressure-during-launch).

A 512 KiB page map tracks private 4 KiB pages.
The RAM disk prepares existing filesystem metadata at mount and allocates
file data on first write. Changes disappear at reboot. When exFAT releases
clusters after deletion, replacement or truncation, private frames first
refill the [directory and sidecar reserve](development.md) and then
return to the allocator. Released pages read as zeros.
The embedded image, page map and live metadata still consume memory.
Available RAM can limit writes before the disk is full.

An attached disk retains precedence. A failed disk mount, explicit read-only
trial or failed RAM allocation does not enable the fallback. On read-only
media the bridge cannot create a private runtime directory, so the toolkit
apps need a writable system volume.

The [launcher test](../tools/desktop_toolkit_smoke.py) boots the standard
ISO without an attached data disk. It checks the metadata and growth
reservations, reusable work buffers and live volume geometry, then twice
copies and compares application bytes past the former 128 MiB limit.
After each deletion it checks filesystem space with `df` and frame
recovery with `memstat`. It also creates a second file between two writes
to the first, deletes the first file and verifies that the second remains
intact. It launches the toolkit apps selected by the image build, opens
and dismisses Find in both editors and Open in
Image Viewer, then checks for clean bridge and client exits.
With `--attached` it repeats the test on a disposable AHCI copy and checks
the mount source. To test an installed system, build `make install-image`,
set `OVMF_CODE` and `OVMF_VARS` as described in the
[installation guide](disk-installation.md#fresh-ext4-installation), then run
`tools/host-env.sh python3 tools/desktop_toolkit_smoke.py --installed`.
The test creates a disposable ext4 installation and boots it through UEFI.
See `build/review/desktop-toolkits/` for each mode's log and the latest
screenshots.

### Desktop text size

The two system editors receive the desktop text preference from their
bridge over a separate nonblocking pipe. Changing Settings between 16 and
20 logical pixels updates the editor font and interface. Qt also recalculates
its four-space tab stops. The desktop still scales the final canvas. The
setting leaves output scale unchanged.

The standard toolkit disk places DejaVu Sans, DejaVu Sans Mono and their
license in `/fat/share/fonts`. The two editors share that directory.
Standalone bundles still include both faces and work on disks without
the shared set. For a custom image, pair `wayland_bundles.py --shared-fonts`
with `mk_exfat_image.py --toolkit-fonts`.

Run `tools/host-env.sh python3 tools/wayland_smoke.py --settings` to test
both running editors. The fixture omits their private font copies. It
changes the Settings preference from 16 to 20 and back to 16 and measures
the width of the same ten selected characters after each change.

### Local file drops

Place an editor beside Files. Drag a single supported text file from its
row to the exposed content of a GTK Editor or Qt Editor window. Release
to open it in that window. Escape during the drag cancels it. If there
are unsaved changes, use the usual Save, Discard or Cancel prompt.
The source stays in place and the default application stays unchanged.

For a group, focus the list and use **Ctrl+Space** on each file to
mark up to four on the current page. The Kind column shows **Marked**.
Drag any marked row. That file goes to the window under the pointer.
Each other marked file opens in a new window of the same editor, in
list order. Drag an unmarked file to open it alone. Escape clears the
marks outside a drag. Refresh, navigation and sorting clear them too.
Other commands still act on the current row only.

The desktop validates the release serial, destination identity, focus
and all extensions before opening anything. Unsupported types reject the
group. The editor checks readability and UTF-8 after delivery, so an
individual read or launch can still fail. The private bridge forwards
the first absolute path and its device and inode through a nonblocking
pipe (SRVROS_DOCUMENT_V2_FD). Additional launches and Open With pass
the pair via SRVROS_DOCUMENT_ID. GTK Editor, Qt Editor and Qt Image
Viewer compare it with the opened file before reading, including after
an unsaved-work prompt. If the name now points elsewhere, select the
file again. This does not detect in-place edits. The operation leaves
the clipboard unchanged.

### Selected text

Select text and drag it to copy. Hold Shift during the drag to request
a move. For a drop into another bundled editor, the desktop binds the
release to the originating window and the window under the pointer.
The bridge reads at most 4 KiB of UTF-8 text and sends ordered chunks.
The desktop checks the complete selection before offering it to the
destination. The clipboard and private Wayland sockets remain separate.

The receiver must read the offer and finish the drop. While the source
waits, the bridge sends pointer leave without a button release. An extra
release would end Qt's drag loop before the result arrives. Only a matching
acknowledgement lets the source finish a move. After five seconds without
confirmation the source cancels. A lost reply can leave a copy in both
documents. Unsupported formats and oversized selections are declined.

GTK uses its Wayland data device. Qt needs the drag-enabled static
libraries from the [Qt port](../ports/srvros/qtbase/PORT.md). An older
Qt bundle without `QDrag` supports only local text copies. The `--drops`
test covers replacement prompts and saves. The `--drag-data` test covers
marked rows and local copies. The `--text-transfer` test defaults to two
GTK processes. Pass `gtk-to-qt` or `qt-to-gtk` to select different toolkits.
Each run checks the offer and completion serials for a copy and a move,
then reads both saved files from the disposable disk to verify UTF-8,
source deletion and CRLF preservation.

## Display output

The [output manager](../userspace/wayland/outputs.c) reads a complete
[desktop snapshot](../userspace/wayland/outputs.h) on startup, on native
window configuration, on content movement and every 100 ms while the bridge
runs. It tracks up to 16 monitors by stable ID, with logical origin, size and a flag for
whether this window intersects each monitor. An empty snapshot disconnects
every output. A failed or malformed query after startup keeps the previous
layout intact.

Each connected monitor gets its own version 4 `wl_output`. A client receives
geometry and the current preferred mode. Version 2 adds scale and a done
event, version 3 supports release, and version 4 adds a stable name such
as `SRV-1` and a description. Changes send only the affected geometry or
mode and a version-appropriate done event. A mapped surface enters each
intersecting output, including late bindings, and leaves when it moves
off, unmaps or the monitor disconnects. On unplug the bridge announces
removal after leave. It accepts binds in flight for five seconds and keeps
old resources inert until released. Reconnecting reuses the monitor name
with a new registry ID.

In [extended mode](display-presentation.md#multiple-virtio-outputs) the
bridge projects each connected slot from `gfx_info` into logical desktop
coordinates. Slot 0 is `SRV-1`, slot 15 is `SRV-16`. Gaps in the slot list
do not renumber displays. The initial scale comes from the framebuffer
hint. The compositor then supplies the actual logical canvas and window
bounds through [desktop view events](desktop-connections.md#admission-and-identity).
Membership uses the content area, excluding decorations. An edge touching
a screen without overlapping it does not count. The reported output scale
remains 1 because the desktop expands logical pixels. Clients can choose
a larger buffer scale and supply pre-transformed buffers. Physical measurements and
refresh rate are unknown and reported as zero. Mirrored and single-output
sessions advertise one logical screen.

To check guest hotplug with the matched kernel, use the existing Wayland
build and a QEMU installation with the D-Bus backend, `dbus-run-session`
and `gdbus`. Run

```sh
tools/host-env.sh python3 tools/wayland_smoke.py --extend --kernel build/kernel/srvros.elf
```

The guest adds a second output, moves the demo across the seam without
resizing it, then removes and reconnects the output. The client logs
geometry, surface membership and registry removal to the serial log.

The Q35 guest checks versions 1 and 4 together at 1280×800. The Linux
Qt fixture adds a second display, moves it to the left, reverses the
snapshot order, unplugs and reconnects it, and changes the primary to
2880×1800 at 2×. It checks registry events, membership and the resulting
1440×900 mode. An [in-process test](../tools/test_wayland_outputs.c)
uses a socket pair and a controlled clock to exercise stale bindings,
invalid snapshots and removal of the last display.

## Private runtime directory

The bridge creates a fresh `/fat/tmp/wl-run-XXXXXX` with `mkdtemp` for
each launch. It verifies directory type, effective user ownership and mode
`0700` before starting the child. Both `XDG_RUNTIME_DIR` and `TMPDIR`
point there. The bridge creates its keymap file there too. Directory
creation or validation failure stops the launch.

The [runtime helper](../userspace/wayland/runtime.c) holds a nonblocking
write lock on a private `.srvros-wayland` lease for the launch. Once spawn
succeeds it records the directory name and child PID. After reaping the
child the bridge verifies file and directory identities, unlinks its own
lease and removes the empty directory. A replacement directory or leftover
client file is preserved and reported as a cleanup failure.

Before each launch the bridge looks for abandoned `wl-run-XXXXXX`
directories in the same parent. It requires a private owner-matched
directory, a single regular mode-0600 lease with the expected record, an
available lock and confirmation that the client PID is absent. It skips
symlinks, hard-linked leases, extra files, live or inaccessible processes,
and incomplete or missing records. A crash before recording the PID can
therefore leave a directory for manual inspection. Cleanup never recurses.
Processes running as the same user share the same trust boundary.

The Linux fixture checks failed launches, replacements, locks, live PIDs
and malformed or nonempty directories. The guest leaves a lease behind
on purpose, then checks the disposable disk for leftovers after subsequent
launches.

## Keyboard contract

The bridge advertises a version 2 seat with the name `seat0`. A client
that binds version 1 receives no name event. The
[US key table](../userspace/wayland/us-keys.inc) supplies both the HID to
evdev translation and the complete XKB text keymap. Each binding gets a
fresh unlinked file containing the NUL-terminated map. The demo reads it
through a private mapping, compiles it without X11 data directories and
adds eight to the wire key number for XKB lookups.

The [Wayland keyboard protocol](https://wayland.freedesktop.org/docs/html/apa.html#protocol-spec-wl_keyboard)
defines focus and event ordering. The bridge sends the modifier mask
after enter and after modifier transitions. Left and right modifiers have
distinct keycodes and share the Shift, Control, Mod1 or Mod4 mask.
Caps Lock uses the locked mask. Focus loss clears held keys and depressed
modifiers. A native cancellation forces leave and re-entry. Changes made
outside the window are reconciled from the next native key snapshot
before interpreting a regular key.

The bridge ignores unknown usages and duplicate presses. Seat v1 and v2
clients own repetition. The demo implements single presses only. The current
map covers US typing, navigation, F1–F12, modifiers, Menu and numeric
keypad digits and operators. The keypad always enters numbers.

Press **Ctrl+Shift+Space** to switch between US and US extended for the
current bridge. In the extended layout, hold right Alt and press E for é,
Shift+N for Ñ or 5 for €. Left Alt keeps its shortcut behavior. Right
Alt with apostrophe or grave sends a dead key, and Menu sends Multi_key.
In GTK and Qt, press right Alt with apostrophe, release both keys, then
press E for é. Press Menu or right Alt with backslash, then O and C for ©.
GTK uses its simple
input context. Qt uses its static Compose plugin and the UTF-8 table
from the pinned libxkbcommon archive. Rebuild the Wayland port before Qt
to stage the Compose API and table. The `--compose` smoke test saves both
sequences from each editor and checks the UTF-8 bytes on disk.
The layout survives focus changes and resets on the next app launch.

## Client-side text

[Alpine Lake](../userspace/wayland/text.c) registers DejaVu Sans and
DejaVu Sans Mono with a private Fontconfig configuration. It matches each
family and shares the selected file mapping and face index between HarfBuzz
and FreeType. The demo shapes each UTF-8 line as a separate horizontal
run, measures advances to fit long titles, and blends grayscale glyph
coverage into the padded XRGB buffer. Day and night have different Arabic
greetings. The demo input field still accepts US ASCII only.

This software is based in part on the work of the FreeType Team. The
demo bundle carries the library and font licenses in `Contents/resources`.
The experiment uses trusted bundle assets only. It does not install
system fonts or caches, implement mixed-direction paragraph layout,
or choose fallback fonts for missing glyphs.

## GTK 3 bring-up

The [GTK 3 sample](../userspace/gtk/hello.c) is a C program using a
GtkWindow, GtkEntry, GtkLabel and GtkButton. It requires the inherited
socket and GDK's Wayland backend. SrvrOS draws the window frame.

For the first compatibility check use an Ubuntu x86-64 host with
`libgtk-3-dev`, the GTK 3 runtime, Adwaita, GCC and Pillow. Build the C
sysroot and Wayland port above first. The GTK probe does not require Qt.

```sh
tools/host-env.sh python3 tools/gtk3_smoke.py
```

For privately unpacked development headers pass `--gtk-prefix PATH`
pointing to the extracted `usr` directory, including the development
headers for GLib, ATK, Cairo, GdkPixbuf, Pango, HarfBuzz and FreeType.
The host uses its installed GTK 3 runtime. The test starts the real bridge
with a Linux desktop fixture and isolates settings in a temporary home.
It pastes a UTF-8 greeting from the desktop, submits it with Enter, types
`gtk`, copies that selection back and clicks **Say hello**. It checks the
title change, clipboard bytes, resized pixels and clean process exit.
The trace and frames are in `build/review/gtk3/`.

GDK resets the default input region and sets the buffer scale on commit.
The bridge advertises wl_compositor v3, honors older bindings and tracks
scale and transform per surface. The [buffer mapping](../userspace/wayland/buffer.h)
samples one pixel per logical point from the saved buffer. The host tests
cover all eight transforms, scales 1–3, invalid dimensions and hit testing
with holes and overlapping rectangles. Client-side decoration margins
remain unsupported.

The script also compiles `hello-srvros.o` with the SrvrOS SDK and the
host toolkit's API headers. The object is unlinked. Host-generated
configuration headers cannot establish the target ABI.

### Native GLib, GObject and GIO

Build [the static GLib prefix](browser-glib-prereq.md#gtk-development-prefix)
and test the libraries inside SrvrOS before using them with the GTK sample.
The first command needs Meson, Ninja and pkg-config. The second uses the
target's GLib headers and generated `glibconfig.h` only for the SDK object.
It keeps the host headers and libraries for the Linux executable.

```sh
tools/host-env.sh python3 tools/gtk_glib.py --fetch --test
tools/host-env.sh python3 tools/gtk3_smoke.py --target-glib build/glib/prefix
```

### Native Pixman and Cairo

After building the Wayland, font and GLib ports above, stage the
[graphics port](../ports/srvros/cairo/PORT.md) and exercise the
Cairo renderer in a disposable guest. This is an optional build of the
same Alpine Lake application. The regular Wayland test continues to use
its original pixel and FreeType renderer.

```sh
tools/host-env.sh python3 ports/srvros/cairo/configure.py --fetch
tools/host-env.sh python3 tools/wayland_smoke.py --cairo
tools/host-env.sh python3 tools/gtk3_smoke.py --target-cairo build/cairo/prefix
```

The [scene](../userspace/wayland/cairo_scene.c) wraps the padded
Wayland buffer as an RGB24 Cairo image. It passes that surface through
a GObject boxed value, renders paths and translucent shapes, then paints
HarfBuzz glyph runs with Cairo's FreeType backend. The guest uses the
same bundled fonts and native desktop input as the original client.
The host checks the reported versions and samples the sailboat, sun,
crescent and halo before and after resizing, alongside the existing
keyboard and text assertions. Inspect `build/review/wayland/day.png`,
`night.png` and `resized.png` before another Wayland run replaces them.
For the VirtIO hotplug checks use the current kernel explicitly. The
default ISO staging tree can still contain a kernel from an older build.

```sh
tools/host-env.sh python3 tools/wayland_smoke.py --cairo --extend --kernel build/kernel/srvros.elf
```

The GTK compatibility command uses the combined target Cairo and GLib
headers for the unlinked SDK object.

### Native Pango layout

Build [the Pango port](../ports/srvros/pango/PORT.md) after the Cairo
prefix and the Wayland dependencies above. The new prefix has its own
HarfBuzz build with FreeType and pthread support.

```sh
tools/host-env.sh python3 ports/srvros/pango/configure.py --fetch
tools/host-env.sh python3 tools/wayland_smoke.py --pango --kernel build/kernel/srvros.elf
tools/host-env.sh python3 tools/gtk3_smoke.py --target-pango build/pango/prefix
```

The `--pango` option selects the Cairo scene and replaces the manual glyph
runs with a [Pango layout](../userspace/wayland/pango_text.c). Fontconfig
uses the two DejaVu faces in the bundle. The client checks both writing
directions in one paragraph, the signed widths of English and Arabic
characters, and wrapping at a narrow width followed by a return to one
line. The day and night greetings mix English and Arabic. The host checks
antialiased pixels in each part of the greeting and verifies the editable
title through keyboard input and resize.

The GTK test uses native Pango, FriBidi, HarfBuzz, FreeType, Cairo and
GLib headers for SDK compilation. It still links the Linux executable
with the host libraries.

### Native ATK and GdkPixbuf

Build [the ATK and GdkPixbuf port](../ports/srvros/atk-gdkpixbuf/PORT.md)
after Pango. Use a current kernel for this larger static executable.
When the low stack would leave less than 8 MiB for the heap, the ELF
loader uses the existing high stack below the mmap area. This changes
the virtual address layout without allocating extra pages at launch.

```sh
tools/host-env.sh make -j3 build/kernel/srvros.elf
tools/host-env.sh python3 ports/srvros/atk-gdkpixbuf/configure.py --fetch
tools/host-env.sh python3 tools/wayland_smoke.py --gtk-deps --extend --kernel build/kernel/srvros.elf
tools/host-env.sh python3 tools/gtk3_smoke.py --target-deps build/atk-gdkpixbuf/prefix
```

The [scene support code](../userspace/wayland/scene_support.c) gives
Alpine Lake an in-process ATK image object. It exposes the editable title,
a day or night description, dimensions and keyboard focus. The smoke test
observes changes when editing the title, switching scenes, opening and
closing Text, and resizing. AT-SPI and screen reader access are still
pending.

With title editing closed, press **Ctrl+S** to export the client area.
The client picks the first free name from `/fat/tmp/lake-1.png` through
`lake-99.png`, writes RGB through GdkPixbuf and GIO, then reopens the
PNG and checks each row. The smoke test reads both files back from exFAT
and compares them with the corresponding QEMU frames. Find them under
`build/review/wayland/`. The demo also decodes a one-pixel GIF with the built-in loader and checks its RGB value.

The GTK probe uses host headers for GDK and GTK with the other SDK
dependencies supplied by the ATK and GdkPixbuf prefix.

### Native GDK and GTK 3 on Wayland

With the ATK and GdkPixbuf build above, follow the
[GTK 3 port guide](../ports/srvros/gtk3/PORT.md) for the required host
generators. Build the static libraries and run the guest test.

```sh
tools/host-env.sh python3 ports/srvros/gtk3/configure.py --fetch
tools/host-env.sh python3 tools/wayland_smoke.py --gtk --kernel build/kernel/srvros.elf
```

The `--gtk` flag builds [Hello GTK](../userspace/gtk/hello.c) with
the SDK compiler and target `gtk+-wayland-3.0` flags. It packages
the executable, fonts and licenses as `HelloGtk.app` on the disposable
image. The bridge passes the connected Wayland socket and a private
runtime directory. GTK uses Cairo, embedded Adwaita resources, a
bundle-local font set, in-memory settings and the simple input context.
The client requires a GDK Wayland display.

The smoke types `gtk` and presses Enter, clears the entry and clicks
**Say hello**. It checks the Wayland titles and compares the greeting
before and after both actions. It closes with Super+W and verifies
client exit and compositor retirement before running the regular
Wayland cases. Evidence is under `build/review/wayland/`.

To keep a fresh demo disk, add `--save-demo build/gtk3/preview` with
a new destination. Launch the sample there with
`run /fat/bin/deskd --bundle /fat/apps/HelloGtk.app`.
The test disk is separate from the desktop image. This build targets software
rendering. It does not provide GL drivers, a general GTK installation,
desktop settings services or an AT-SPI bus.

### GTK text editor

After building GTK, run the [editor](../userspace/gtk/editor.c) on a
disposable Q35 disk. Omit `--save-demo` for repeated runs.

```sh
tools/host-env.sh python3 tools/wayland_smoke.py --gtk-editor --kernel build/kernel/srvros.elf --save-demo build/gtk3/editor-preview
```

Boot the saved ISO with its matching exFAT disk and enter
`run /fat/bin/deskd --bundle /fat/apps/GtkEditor.app`. The editor uses
a wrapping GtkTextView, File, Edit, View and Search menus, and modal GTK dialogs.

* Ctrl+N, Ctrl+O, Ctrl+S and Ctrl+Shift+S start, open, save and save as.
  Open and Save As use the [native desktop dialogs](#desktop-document-dialogs).
* Ctrl+X, Ctrl+C, Ctrl+V and Ctrl+A use GTK's plain-text actions and
  the desktop clipboard (64 KiB). Ctrl+Z and Ctrl+Shift+Z step through
  up to 32 edits or 4 MiB of snapshots per direction.
* Ctrl+F searches without case sensitivity. F3 continues and wraps.
  Ctrl+Q or Super+W closes the window. New, Open and close prompt
  when the document has unsaved edits.

[Document I/O](../userspace/gtk/document.c) accepts regular UTF-8 files
up to 1 MiB including the optional byte order mark. It rejects embedded
NULs and preserves a BOM and uniform CRLF line endings. On SrvrOS
both Save and Save As use
[guarded publication](#preserve-a-selection-through-file-io).
There is no autosave or recovery journal. The Linux GTK test covers
encoding, file limits and replacement.

The guest test copies a multiline selection, changes focus through Find,
pastes, clicks Save in the File menu, replaces and reopens the file,
and checks the saved bytes on disk. It also checks undo, redo, cutting a
search result, cancelling a destructive action and closing all windows.
Frames and serial output are under `build/review/wayland/`.

## Desktop document dialogs

Both bundled editors use the same SrvrUI file picker as native desktop
apps. It starts in the current document's folder or `/fat/tmp`. Double-click
a folder to enter it, press Alt+Up to go up a level or Ctrl+L to edit the
folder. F5 reloads the listing. In Open, Tab moves from the list to Name.
Enter a filename or path under `/fat` and press Enter. Escape cancels.
Save As selects the current basename for replacement. Cut, copy and paste
use the desktop clipboard and accept single-line text.

Native Wayland clients can include the [SDK header](../userspace/lib/include/srvros/document_dialog.h)
and call the same dialog from their UI thread while their window has focus.

```c
char selected[SRV_DOCUMENT_PATH];
int result = srv_document_dialog(SRV_DOCUMENT_OPEN, current_path, selected);
```

Pass `NULL` for an untitled document or a directory ending in a slash
to choose the starting folder. Use `SRV_DOCUMENT_SAVE_AS` for a destination.
A return value of 1 supplies a path, 0 means the user canceled and -1
indicates failure. Only a successful selection
changes the output buffer. The caller handles unsaved edits, overwrite
confirmation, file contents and atomic replacement.

The [bridge](../userspace/wayland/dialog_service.c) attaches a modal to
the focused desktop window. Each client inherits a private sequenced
socket in `SRVROS_DIALOG_FD`. One synchronous call can be outstanding per
bridge. The bridge continues dispatching GUI events while `deskfs` lists
folders and checks targets. It drains any canceled operation and retires
the modal before replying. The chooser limits paths to 159 bytes and the
Name field to 95 bytes. It hides dot entries and reports partial listings
when the worker reaches its limits. The volume restriction is a browsing
policy. Normal filesystem permissions still apply.

### Standard toolkit entry points

Rebuild the [GTK 3](../ports/srvros/gtk3/PORT.md) and
[Qt Widgets](../ports/srvros/qtbase/PORT.md) ports with the matched SDK
and relink static clients. The editors now use toolkit calls. Applications
do not need to read the descriptor or call the SDK directly.

* GTK 3 routes local Open, Save and Select Folder requests from
  `GtkFileChooserNative` and unshown `GtkFileChooserDialog` instances
  passed to `gtk_dialog_run()`. Retrieve the result with
  `gtk_file_chooser_get_filename()` after an affirmative response.
* Qt uses a `QPlatformFileDialogHelper` for `QFileDialog`, including
  `getOpenFileName()` and `getSaveFileName()`. The editor passes
  `DontConfirmOverwrite` because it confirms replacement itself.

Use `gtk_file_chooser_set_select_multiple()` with Open and retrieve
`gtk_file_chooser_get_filenames()`, or call `QFileDialog::getOpenFileNames()`.
Press Space on a file or click Mark to toggle it. Open returns up to 16
marked files in listing order after the worker checks every path. With
no marks, Open returns the single chosen file. Changing the directory or
filter and refreshing the list clear marks. For a single existing folder,
use `GTK_FILE_CHOOSER_ACTION_SELECT_FOLDER` or
`QFileDialog::getExistingDirectory()`. Enter the desired folder and
activate **Choose folder** to return the displayed directory.

### Preserve a selection through file I/O

Use the [selection SDK](../userspace/lib/include/srvros/document_selection.h)
with `version = SRV_DOCUMENT_BOUND` (3) and `srv_document_select_bound()`.
A positive return fills `srv_document_selection`. Each path has a snapshot
at the same index with device, inode, size and modification time. The
snapshot comes from the worker's final check, including for typed paths.
Cancel and error leave the caller's output untouched.

The GTK chooser stores a copy under `SRV_DOCUMENT_SELECTION_KEY` as
GObject data. Copy it or take ownership before releasing the chooser.
For Qt, keep the QFileDialog instance and read its QByteArray property
with the same key after acceptance. Check the length before copying.
Static Qt convenience calls return only paths. A URL changed by adding
a default suffix has no snapshot for that new name.

Use `srv_document_matches()` to check mode, index and path. For Open,
compare the device and inode with the opened descriptor before reading.
For Save As, keep the original selection through overwrite confirmation
and call `srv_document_publish()` with the same path. The kernel checks
the snapshot and writes up to 1 MiB under one namespace lock. A zero
snapshot means the name was absent and permits creation only. On failure
keep the unsaved document and let the user choose again. The snapshot
cannot detect edits that preserve identity, size and modification time.

For repeated saves, keep one zero-initialized
[`srv_document_state`](../userspace/lib/include/srvros/document_state.h)
per document. Call `srv_document_begin_read()` and `srv_document_finish_read()`
on the same descriptor. Supply the original bytes before removing a BOM
or converting line endings. Pass the chooser selection to `srv_document_save()`
for Save As and NULL for Ctrl+S. Reset the state on New and close.

The bundled GTK and Qt editors keep up to 1 MiB of original bytes.
Ctrl+S checks the path, device, inode, size, modification time and those
bytes. The kernel compares and writes under the same filesystem gate
and returns the committed snapshot for the next save. If another editor
changed the file, the original name disappeared or now points elsewhere,
the editor keeps your edits. Use Save As with a new name to keep both
versions.

### Filename and MIME filters

The numbered button cycles through up to eight named groups. A file
appears if it matches any of the group's six possible rules. Folders
stay visible and a typed path can still select a file outside the active
filter. These rules only affect the listing.

* Filename patterns are case-sensitive. `*` matches any sequence and
  `?` matches one Unicode character. Use `[abc]`, `[0-9]` and `[!0-9]`
  for sets, inclusive ranges and exclusions. A leading caret inside a
  set also negates it. Backslash quotes the next character. Ranges use
  Unicode scalar order. There is no locale folding or normalization.
* MIME rules prefer a recognized content type over the filename.
  For example, a PNG named `photo.txt` matches `image/png` and `image/*`.
  When detection is inconclusive, the picker compares the last extension
  with the [SDK table](../userspace/lib/include/srvros/document_rules.h)
  using ASCII case folding. `application/octet-stream` and `*/*` include
  all files. A filename pattern in the same group can independently match
  the name even when the content differs.

When a specific MIME group becomes active, the bridge sends a read-only
`DESK_FILE_IDENTIFY` batch to the matching `deskfs` worker. The UI stays
responsive while the worker checks the listing. Escape cancels selection
and the bridge drains the outstanding response. Switching filters reuses
type hints until refresh or navigation. Name-only and unrestricted groups
need no content reads. Deploy the worker and bridge together.

The [detector](../userspace/deskfs/content.h) compares up to 512 bytes
per file with common image, audio, video, PDF and archive signatures.
It also recognizes HTML, XML and SVG prefixes and checks for printable
UTF-8 text. For longer text, the sample must contain at least two spaces,
tabs or newlines. Generic text keeps more specific text extensions such as
`.md` or `.json`. Detection is a browsing hint and cannot verify a file's
integrity or safety.

Opening a file can create a whole-file snapshot on SrvrOS. The worker
therefore attempts at most 64 candidates in listing order, each at most
2 MiB, with an 8 MiB cumulative budget based on listed sizes. It skips
hidden entries, folders, symbolic links and files whose identity, size
or modification time has changed. Unreadable, skipped or unrecognized
files keep extension matching. Only type hints return to the bridge.

GTK applications can mix `gtk_file_filter_add_pattern()` and
`gtk_file_filter_add_mime_type()` in a single GtkFileFilter. Read the
chosen group with `gtk_file_chooser_get_filter()`. Qt applications can
call `setMimeTypeFilters()`, `selectMimeTypeFilter()` and
`selectedMimeTypeFilter()` on QFileDialog. Calling `setNameFilters()`
replaces the MIME list. Unknown MIME types, malformed patterns, named
POSIX classes and oversized requests use toolkit fallbacks.

The [extended SDK](../userspace/lib/include/srvros/document_selection.h)
also supports path-only version 2 requests. Initialize a zeroed request with
`version = 2`, a mode, an optional starting path and optional named
filters. Append rules with `srv_document_pattern()` or
`srv_document_mime()` and check for a negative return before showing
the dialog. Labels hold up to 55 bytes and patterns up to 63 bytes.
`srv_document_select()` returns the path count, zero on cancellation or
a negative value on error. Only success replaces the result. The bridge
continues to handle version 1 clients.

On Linux, `tools/host-env.sh make test-document-dialog` exercises all three
wire versions over a socket pair, including invalid replies, cancellation
and the arguments passed to guarded publication.
It also runs with `make test-file-picker`. To repeat the advanced guest
scenario, use a folder containing `a.png`, `b.md`, `c.txt` and `d.bin`.
Choose that directory with the toolkit folder API, then pass it to
multi-file Open with All (`*`) and Documents (`*.txt`, `*.md`) groups.
Cycle to Documents, mark both visible rows and accept. Verify the two
returned paths and the Documents filter through the toolkit getters.

For a content check, give a PNG a `.txt` suffix, give a plain text
document a `.png` suffix and add an extensionless UTF-8 note. Start
with All Files, then select `text/*`. Only the note and the renamed
text document should appear. Switching to `image/png` should reveal
only the renamed PNG. Use F5 after replacing a file to refresh its hint.
The worker and transport fixtures can also run independently on Linux.

```sh
tools/host-env.sh make build/tests/deskfs-host build/tests/file-pool-host
build/tests/deskfs-host
build/tests/file-pool-host
```

The bridge passes the validated desktop home and XDG profile paths to
the child and retains its private temporary directory. Linux host tests
continue to exercise their toolkit-local dialogs.

Run `tools/host-env.sh python3 tools/wayland_smoke.py --windows --gtk-editor --editor --kernel build/kernel/srvros.elf`
with both native editors staged. The test reopens Save As, copies the
selected basename, edits it and cancels. Subsequent saves and reads check
that cancellation preserved the editor's original path.

## Qt Widgets bring-up

[Hello Qt](../userspace/qt/hello.cpp) uses QApplication, a line edit and a
push button. The host test and compiler probe need the rebuilt
Wayland port above. See the [Qt port notes](../ports/srvros/qtbase/PORT.md)
for host packages, source versions and flags.

```sh
tools/host-env.sh python3 tools/qt_widgets_smoke.py
tools/host-env.sh make -j2 srvros-cxx-sdk
tools/host-env.sh python3 ports/srvros/qtbase/configure.py --fetch
```

The first command builds the bridge on x86-64 Ubuntu and runs the host's
Qt 6 Wayland plugin through its inherited socket. A [desktop test double](../tools/test_wayland_desktop.c)
supplies keyboard, pointer, resize and close events. The test types `qt`,
clicks **Say hello**, checks the changed title and heading pixels, and
captures the 640×400 repaint. The editor test compares actual clipboard
and file bytes, scrolls a multiline document, invokes the context menu,
uses File → Save, reopens the file and exercises Find and close cancellation.
The transfer test inserts UTF-8 through a Wayland offer and drags it back
through Qt's QDrag. The [socket test](../tools/test_wayland_clipboard.c) checks focus loss,
stale offers, unsupported MIME types, timeouts and the size boundary.
See `build/review/qt-widgets/` for frames and wire logs. These tests use
Linux Qt, libwayland and fonts.

The last command generates target headers and compiles the same client
with the SrvrOS SDK. It stops before linking. The QEMU test exercises
requests observed from Qt through Alpine Lake, including the named seat,
opaque regions, size hints, origin-aligned window geometry, cursor shape
and a null attachment after destroying the xdg role. The bridge accepts
opaque-region hints and rejects window margins.

### Native Qt event loop

With the same SDK, Wayland port, host tools and ISO, run the following
from the OS checkout.

```sh
tools/host-env.sh python3 ports/srvros/qtbase/configure.py --build core
tools/host-env.sh python3 tools/qt_core_smoke.py
```

The [QtCore test](../tools/test_qt_core.cpp) starts a worker thread from
a timer. The worker writes UTF-8 text to a Unix socket. The main loop
must receive both the socket notification and the queued thread completion
signal before the deadline. The disposable QEMU guest must print the success
marker and report status zero for the launched PID. The ISO stays unchanged.

### Native Qt Widgets window

To build all three guest executables in one pass, use `--build widgets` instead
of `--build core`. Start with the Wayland and font builds above. The
target uses static Qt 6.10.2 with FreeType, HarfBuzz, the Wayland platform
plugin and the xdg-shell plugin.

```sh
tools/host-env.sh python3 ports/srvros/qtbase/configure.py --build widgets
tools/host-env.sh python3 tools/qt_core_smoke.py
tools/host-env.sh python3 tools/wayland_smoke.py --qt --editor
```

The optional test places `srvros_hello.elf`, the bridge and the DejaVu
fonts in `HelloQt.app` on a disposable disk. The bridge hands the client
its Wayland socket. The test checks the rendered heading, line edit and
button. It types `Qt Widgets!` using Shift, Caps Lock and Backspace, then
presses Return. Ctrl+A and Backspace clear the field before a click on
**Say hello**. The Qt test build of the bridge logs the requested titles
on the guest serial console. The test checks both greetings, clean exits
and repaints in the title, heading and field. The frames are saved under
`build/review/wayland/qt-{widgets,typed,clicked}.png`. The standard
image can include Qt Editor while Hello Qt stays on the test disk.

To keep a preview, append `--save-demo build/wayland/output-preview` to the
last command using a new output directory. Use the graphical QEMU command
above, changing both occurrences of `font-preview` to `output-preview`.
At the serial prompt run `run /fat/bin/deskd --bundle /fat/apps/HelloQt.app`.
Type a name and press Return or click **Say hello**. An empty field
uses SrvrOS as the name.

### Qt image viewer

After building the SDK and Wayland dependencies, run the following.

```sh
tools/host-env.sh python3 ports/srvros/qtbase/configure.py --build media
tools/host-env.sh python3 tools/wayland_smoke.py --viewer --clipboard
```

The media profile enables bundled libpng and the list, tree and table
widgets. The optional [viewer](../userspace/qt/viewer.cpp) accepts PNG
paths, supports multi-file Open, and puts the original image on the
clipboard. Ctrl+0 fits to the window and Ctrl+1 restores the actual size.
Use Ctrl+Plus or Ctrl+Minus for zoom. Files must fit in 8 MiB and decoded
images and scaled views in 4,194,304 pixels, with an 8192-pixel edge
limit. The clipboard allows up to 256 KiB of encoded PNG.

The guest opens a generated PNG with the native chooser and checks the
rendered color area at full and half scale, then again after pasting.
This smoke runs a private test image. Rebuild the [standard desktop
image](#desktop-image) after staging the media profile to ship the viewer
with the release bridge and shared fonts.

### Upstream Qt Calculator

Build the Qt Widgets targets and run the following to try the Calculator
example from the pinned Qt Base source. The optional test bundle includes
the upstream button and calculator classes, their license and the
[SrvrOS launcher](../userspace/qt/calculator.cpp). The standard desktop
keeps its built-in Calculator.

```sh
tools/host-env.sh python3 tools/wayland_smoke.py --calculator --kernel build/kernel/srvros.elf
```

The guest enters 16, clears the display with Escape, then enters 9 + 7
and presses Return. The display must match the first result. Add
`--save-demo` with a fresh directory to keep the test image. Launch it
with `run /fat/bin/deskd --bundle /fat/apps/QtCalculator.app`.

### Qt text editor

The [editor](../userspace/qt/editor.cpp) uses QPlainTextEdit with File,
Edit and View menus. It supports Ctrl+N/O/S, Save As, undo and redo, cut, copy,
paste, select all, Ctrl+F and F3. Open and Save As use the
[shared desktop picker](#desktop-document-dialogs).
Use `/fat/tmp/doc` on the disposable disk. The editor accepts UTF-8 files
up to 1 MiB without NUL bytes. On SrvrOS it uses
[guarded publication](#preserve-a-selection-through-file-io). Closing,
opening or starting a new document prompts for unsaved changes.

Use `--editor` to add `QtEditor.app` to the test image. The guest test
copies two lines, opens Find in a separate native window, returns focus,
pastes the desktop snapshot and opens a popup menu. It saves through the
Save As dialog, copies the selected name, cancels a second Save As and
replaces the original file. Open rejects a missing file before the test
pastes the copied name, reopens the document and copies its contents.
It checks the file on disk after shutdown. With the saved preview, launch `run /fat/bin/deskd --bundle /fat/apps/QtEditor.app`.

## Limits

The tested profile uses a single seat, up to twelve surface slots, one
outstanding frame callback and one outstanding configure per surface.
Only the subset of requests used by these clients is supported. Missing request handlers return protocol errors.
Pools use immediately unlinked temporary files on the disposable exFAT
volume, capped at 16 MiB per pool. Logical buffers are limited to 1440×900.
This proof does not qualify arbitrary clients, real hardware, sustained
performance, unrestricted popup placement or accelerated rendering.

The C demo and native Qt client use libxkbcommon. Custom Compose tables,
system-wide layout settings and input method editors are outside the
tested subset. Continue to use trusted clients in a disposable guest.
