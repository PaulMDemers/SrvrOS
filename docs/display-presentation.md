# Desktop presentation and scanout

The desktop keeps a software canvas in RAM. A client commits a sealed surface;
the compositor copies it into a private window cache before replacing the
previous image. The protocol's release acknowledges this snapshot, not physical
scanout (`shared/include/srvros/desktop_protocol.h`). The compositor freezes the
scene and stacking order for each damage batch, composes every damaged rectangle
into the canvas, then submits those rectangles to the framebuffer. This reduces
the time spent rendering between uploads of related damage; it does not make
those uploads atomic.

The graphics syscall copies each rectangle from userspace in bounded chunks of
at most 64 KiB and checkpoints service work (`kernel/src/arch/x86_64/syscall.c`).
The console blitter writes rows directly into the inherited framebuffer
(`kernel/src/console.c`). Separate rectangles and chunks can become visible at
different times, and scanout can overlap a write. Either can contribute to a
visible discontinuity during movement or scrolling; the actual observed artifact
has not yet been isolated. There is no vblank-synchronized page flip in this
path. A second software canvas or a full-frame copy alone cannot guarantee a
tear-free display.

The ordinary Intel graphics path identifies the controller and maps resources.
On the Air7,2, an isolated Broadwell diagnostic demonstrated a vblank latch and
rollback using existing mappings. The desktop still needs ownership of a
separately writable scanout buffer. The Air6,1 handoff has its own hardware gates
and firmware evidence in the unit record.

## Kernel presentation backend

Boot code selects one backend for the existing compositor lease. VirtIO can
stage at the inherited dimensions or switch modes. A fixed-mode backend can
request private CPU staging at the inherited dimensions and advertises only
fenced presentation. The desktop writes to that staging for the entire lease.
The backend copies from it synchronously into its own device buffers. Only
the backend controls scanout, confirms old-buffer retirement and restores the
inherited display. Clean recovery returns the desktop to inherited staging.
Uncertain restoration retains the lease and staging and blocks further writes.

An already pinned device owner can register a fixed-mode backend against its
live display token. The presenter holds a separate pin while registered.
Pixel, fill and upload syscalls carry the caller PID to the final write. With
the inherited gate closed, those calls resolve the active owner's private
staging directly while text and ordinary framebuffer writes stay blocked.
The backend copies from that private RAM during submission. Console mute
bookkeeping can retire the desktop without releasing the inherited gate.
If the token fails or restoration is uncertain, staging remains pinned and
further rendering is refused. The device owner can remove a clean, idle
registration after restoration, then retire its own hardware obligations.

Registering this backend requires the device driver to establish ownership of
the original display, new translations and their backing throughout the lease.
The Air's native range grant remains pending. See the
[Air7,2 roadmap](intel-tearfree-roadmap.md).

## Verification and next stages

1. Compare damage coverage, tiled/full pixels, upload order, and failure behavior
   in host tests; run the desktop compositor and application VM checks. Measure
   copy time, frame/input latency, and framebuffer bytes on identical workloads.
   Retain the bounded kernel copy/checkpoint behavior.
2. Capture repeated drag and scroll observations on each target with an external
   camera or other scanout-aware instrument, alongside software timing. A
   screenshot of the completed framebuffer cannot establish whether a physical
   scanout tear occurred. QEMU results do not establish physical behavior.
3. For each target, establish controller, active pipe/plane, framebuffer format,
   inherited firmware state, display power dependencies, and a safe recovery and
   ownership handoff using model-specific evidence. Coordinate the existing
   display audit before touching controller registers. Unsupported devices retain
   the inherited framebuffer path.
4. Only after ownership and memory lifetime are validated, design scanout-capable
   front/back buffers, a bounded vblank-synchronized flip and completion event,
   and fallback/recovery for unavailable interrupts, timeouts and mode changes.
   Hold a scanout buffer until the display has stopped using it. Verify the
   transition and teardown in a suitable emulator and on each authorized target.
   The [Linux DRM KMS documentation](https://docs.kernel.org/gpu/drm-kms.html)
   describes modesetting, framebuffer, plane, vblank and atomic-state concepts;
   it is a reference for the contract, not proof of SrvrOS hardware support.


## QEMU transport foundation — November 3, 2026

The first checkpoint is an opt-in boot-time transport probe on a separate
modern `virtio-gpu-pci` device. Standard VGA remains the inherited display owner.
This diagnostic does not change scanout or physical Intel ownership. Its
acceptance sequence is device/capability validation,
inactive-state proof, split-queue feature negotiation, fenced `GET_DISPLAY_INFO`,
validated completion, reset confirmation, DMA retirement and console recovery.

A plain Bochs/VBE Y offset switch is not the selected foundation. QEMU's
[pinned VGA source](https://github.com/qemu/qemu/blob/v11.1.0/hw/display/vga.c#L1628)
can share native-format surfaces directly from video memory; its shadow-copy path
is conditional. Reading the offset back proves register state, not retirement of
an old display surface. A fixed delay is not a completion fence. This is a source
finding, not a measured explanation of the user's visible artifact.

The [VirtIO 1.2 GPU contract](https://docs.oasis-open.org/virtio/virtio/v1.2/virtio-v1.2.html)
provides fenced command-processing completion and a sequence for separate resources,
transfers, scanout selection and flush. This is a stronger resource-management
foundation, but its fence still does not mean Cocoa finished drawing or a physical
monitor reached vblank. Do not advertise it as end-to-end tear-free output.

The probe requires an exact inherited standard VGA framebuffer base and a unique
modern non-VGA VirtIO GPU. PCI configuration access must establish status zero
before target BAR sizing or ownership. It runs once, immediately after PCI
initialization, with kernel CR3 active; temporary mappings belong only to that
address space. This deliberately avoids the existing kernel mapping registry's
capacity/retirement limitation. DMA allocations are freed only after a confirmed
device reset; a failed reset retains them and reports failure. Foreign-owned,
unsupported and malformed devices are refused. Normal boot never runs the probe.

Reproduction, once the matched image is built:

```sh
TMPDIR=/tmp python3 tools/virtio_gpu_probe_smoke.py
```

The harness explicitly selects standard VGA plus the secondary device and tests
opt-in success, absent-device refusal and opt-out behavior in sequential disposable
VMs. Each case verifies a post-probe shell command and captures the surviving
framebuffer. Native-device results remain outside this milestone.


## Opt-in primary VirtIO presentation

The QEMU-first choice extends that transport to primary `virtio-vga`. Boot token
`srvros.virtio-gpu=present` enables read-only admission; ordinary boot and native
Intel displays retain the inherited path. The desktop claims presentation only
when it owns both GUI server registration and console mute. Graphics capability
bit `0x10` advertises the backend. Additive syscalls 156/157/158 acquire, present
and release; matched userspace wrappers are `gfx_present_begin`, `gfx_present`
and `gfx_present_end`.

Existing bounded graphics uploads still build the inherited VGA framebuffer as
a staging image. Once every dirty region has been composed and uploaded, the
desktop submits one frame. The driver copies into the inactive resource's backing,
fences its transfer, selects that completed resource for scanout and fences its
flush. It alternates two resources, never updating the current scanout resource.
Each resource accumulates its own damage until the next transfer. The first
transfer to each resource covers the full frame. There are no per-frame
allocations or mapping-registry entries.

Copy/zero work checkpoints at most every 64 KiB; command waits periodically
checkpoint with finite clock/count limits. The existing scheduler I/O gate keeps
DMA lifetime protected, restoring the caller's address space at every checkpoint.
Reentrant presentation and staging writes are rejected while submission is busy.
Reset must finish before backing memory is freed. A verified reset restores
QEMU's VGA mode; uncertain retirement quarantines allocations and refuses further
presentation or framebuffer ownership. Normal exit and process death share the
same release hook. QEMU's [VirtIO base reset](https://github.com/qemu/qemu/blob/v11.1.0/hw/display/virtio-gpu-base.c)
and [VGA wrapper](https://github.com/qemu/qemu/blob/v11.1.0/hw/display/virtio-vga.c)
provide the emulator-specific recovery behavior; this is not a portable native
GPU recovery claim.

```sh
sh tools/macos/build.sh -j2 all
TMPDIR=/tmp python3 tools/virtio_gpu_present_smoke.py
python3 tools/macos/run.py --display-device virtio
```

The launcher defaults to standard VGA. The new backend guarantees the implemented
VirtIO command ordering, not host compositor vblank or physical tear-free output.
At this checkpoint, the supported mode was the inherited 32-bit BGRX resolution;
live resizing, native acceleration and adaptive refresh were outside its scope.


### Multiple VirtIO outputs

On each presentation acquisition, the [driver](../kernel/src/drivers/virtio_gpu_probe.c)
reads the enabled scanouts from the fenced display-info response. The
[kernel interface](../kernel/include/srvros/virtio_gpu_probe.h) retains all
16 slot positions, including gaps. A connector reports the device's suggested
origin and size. The configured primary mode can differ from that suggestion.
Slot 0 must stay enabled. Mirror and extended sessions clear the VirtIO
display event bit before a fenced query at a frame boundary. A change during
the query stays pending. While idle, `deskd` checks about every 250 ms
during an active lease. With no event or damage, this reads the event bit
and skips copying, transferring and flipping the frame. Other modes still
refresh on acquisition.

- `srvros.virtio-gpu=present` continues to drive only slot 0.
- `srvros.virtio-gpu=mirror` submits the same desktop at the primary
  resolution to each admitted slot. Unplug disables the secondary scanout
  and retains its buffers until reset. Reconnect repaints both buffers as
  they rotate. A newly discovered slot that would exceed the aggregate
  budget remains visible in inventory without receiving frames.
- `srvros.virtio-gpu=extend` projects the bounding box of the connected
  monitors onto the fixed staging image. Each axis scales independently.
  Each head selects a rectangle from the same completed buffer. Shared
  edges round to the same pixel. Unplug disables that head and reprojects
  the remaining screens. A single connected monitor fills the canvas.
  Reconnect uses the existing buffer pair.
- Kernel callers using `VGPU_INDEPENDENT` supply a separate BGRX image and
  damage for each output. Secondary images use the advertised dimensions.
  The host driver tests exercise this interface. The desktop still uses
  a single staging image.

By default the extended desktop uses the device's suggested rectangles.
If a host omits positions, specify a layout at boot. For example, to put
two displays across the top and a third below the first, use

```text
srvros.virtio-gpu=extend srvros.virtio-layout=0,0,640,800:640,0,640,800:0,800,640,480
```

List up to 16 `x,y,width,height` tuples in slot order, starting at slot 0.
Values are integers from 0 through 16384. Sizes must be positive. Omitted
trailing slots use device suggestions. Invalid syntax discards the override.
Only enabled slots contribute to the bounds. Overlaps or unusably small
projections fall back to equal columns. On a 1280×800 desktop this example
gives two 640×800 views while only slots 0 and 1 are connected. Plugging
in slot 2 gives two 640×500 views above a 640×300 view and a gap.

The size-negotiated [layout](../shared/include/srvros/display_layout.h)
at the end of `gfx_info` reports physical canvas rectangles by slot when
extended presentation is active. `GFX_FLAG_LIVE_OUTPUTS` enables polling.
Mirror mode has no separate desktop rectangles. `GFX_FLAG_SIDE_BY_SIDE`
describes the original two equal columns. The desktop projects rectangles
to logical coordinates for opening dialogs, snapping, centering and
maximizing. The pointer stays visible while crossing gaps. Windows follow
their slot on rearrangement and move to a remaining display on unplug.
Client minimum sizes still apply on small displays. The menu and dock
still span the canvas. [Wayland](wayland.md#display-output) advertises
the individual extended displays.

All outputs share a single desktop lease, queue and device reset. The driver
checks the total page-rounded budget before allocating backing memory
(32 MiB per buffer set, 64 MiB total). A failed command retires the whole
set. If reset fails, the driver quarantines the allocations. Frame and byte
counters aggregate work across scanouts.

Run these checks sequentially with a matched kernel and desktop. The
multi-display tests require Linux, QEMU with the D-Bus display backend,
`dbus-run-session` and `gdbus`. For an incremental build, `--kernel` and
`--disk` select the kernel and exFAT image for the disposable guest.

```sh
tools/host-env.sh make -j3 all
tools/host-env.sh make test-virtio-gpu-probe test-display-present test-intel-display-capture
tools/host-env.sh python3 tools/test_virtio_gpu_present_smoke.py
tools/host-env.sh python3 tools/virtio_gpu_present_smoke.py --mirror
tools/host-env.sh python3 tools/virtio_gpu_present_smoke.py --extend
tools/host-env.sh python3 tools/virtio_gpu_present_smoke.py
```

The mirror test adds a display after the first frame, disconnects it during
a window move and reconnects it in the same session. It compares captures
on both outputs. The extended test moves a window across the seam and
checks the exact right-hand tile and distinct display images. It removes
and reconnects the second display while idle, then adds and removes the
third display and checks all three screenshot dimensions. Both check
reset and console recovery. Evidence is in `build/review/virtio-gpu-mirror/`
and `build/review/virtio-gpu-extend/`. The primary test covers scrolling,
process death and reacquisition.

### Broadwell connector observations

The existing [read-only observer](../kernel/src/drivers/intel_display_probe.c)
reports `intel-connector` rows for active, stable digital routes. It uses
the [Broadwell transcoder fields](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/i915/i915_reg.h#L3509-L3541)
in the two existing samples to associate a DDI port, link type, pipe and
source dimensions. The report requires a successful capture, complete
mapping cleanup and an active primary plane. It performs no additional
register accesses. A reported route describes the programmed configuration.
### External hotplug signal diagnostic

The Air7,1 has a separate, boot-only diagnostic for the external Broadwell
hotplug signals. It requires the exact RAM capture recipe below, with eight
lowercase hexadecimal digits for the volume and sixteen for the release.

```text
srvros.storage=ram srvros.workspace-volume=<volume> srvros.desktop-release=<release> srvros.capture=intel-display srvros.intel-hpd=read-only srvros.capture-failure=reboot
```

After a successful inherited display capture with only plane A active and
all mappings retired, the observer checks the PCI identity and maps one
read-only page. It samples the [PCH live status register](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/i915/i915_reg.h#L2779-L2788)
at offset [0xc4000](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/i915/i915_reg.h#L2830).
The [Broadwell external port path](https://github.com/torvalds/linux/blob/v6.6/drivers/gpu/drm/i915/display/intel_ddi.c#L4659-L4663)
uses this [live level](https://github.com/torvalds/linux/blob/v6.6/drivers/gpu/drm/i915/display/intel_ddi.c#L4133-L4139)
for ports B through D. The diagnostic reads no interrupt identity register,
acknowledges no interrupts and leaves hotplug enables unchanged.

The watch takes 101 samples about 100 ms apart. It stops on timing,
identity, ownership or mapping failures. Only a successful watch and
verified cleanup publish level rows. Bits 0, 1 and 2 represent B, C and D.
Three equal samples establish each baseline or transition independently.
The [capture parser](../tools/intel_display_capture.py) checks the compressed
trace and returns the known and high masks and timestamped changes.
A high signal alone cannot identify the attached monitor. Native signal
behavior, connector wiring, EDID, interrupt delivery and external link
training remain unverified. This diagnostic never turns a signal into a
desktop output.

### External DisplayPort diagnostic model

The [external SST diagnostic](../kernel/diagnostics/intel_bdw_dp.c) has a
[provider interface](../kernel/diagnostics/intel_bdw_dp.h) and a
[simulated monitor and source](../tools/test_intel_bdw_dp.c). It runs on
the host or as a test process in SrvrOS. Ordinary boot, the read-only
signal watch and the internal panel driver have no path to this model.
The guest test uses simulated registers and a simulated cable.

1. **Discover.** Pin one unused external route on B or C and identify the
   connection by an epoch that changes on every cable cycle. Read the
   receiver capabilities and EDID over AUX. The model handles a 128-byte
   base block and at most one extension. Each block must pass its checksum.
   A preferred digital EDID 1.3 or 1.4 progressive detailed timing with
   separate sync supplies the clock and edges. The extension contributes
   no additional mode candidates. Activation repeats discovery and rejects
   any changed bytes.
2. **Plan and train.** Try direct single-stream RGB888 over one, two or four
   lanes at 1.62 or 2.7 Gbit/s per lane. Reserve 3% of the encoded payload.
   Bound clock recovery and equalization, respond to per-lane adjustment
   requests and verify every lane, alignment and the negotiated configuration.
3. **Activate and retire.** Require an idle route, a healthy panel, matching
   live timing and advancing frames. Recheck link status after enabling.
   Restore the source on a definite failure or shutdown. Unplug permits
   source retirement while the owner remains valid. Never send cleanup to
   a replacement sink. Uncertain completion, lost ownership after programming
   or unverified restoration keeps the resources pinned. Successful source
   retirement does not prove restoration of sink power or configuration.

Run the two tests sequentially. The host executable can also decode a
captured binary EDID passed as its only argument.

```sh
tools/host-env.sh make test-intel-bdw-dp
tools/host-env.sh make smoke-intel-bdw-dp
```

Implementation references include the Linux v6.12
[EDID timing decoder](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/drm_edid.c#L3336-L3354),
[AUX messages and receiver registers](https://github.com/torvalds/linux/blob/v6.12/include/drm/display/drm_dp.h),
[I²C-over-AUX transfers](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/display/drm_dp_helper.c#L1758-L1826),
[training stages](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/i915/display/intel_dp_link_training.c#L798-L1068)
and [stream ratios](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/i915/display/intel_display.c#L2388-L2412).

### Broadwell external AUX provider

The [Air7,1 register provider](../kernel/diagnostics/intel_bdw_dp_provider.c)
can run discovery against preverified uncached MMIO pages or an ordered
register interface. It returns receiver capabilities, EDID and a proposed
link plan. There is no native caller yet. The
[grant](../kernel/diagnostics/intel_bdw_dp_provider.h) must come from an
independent owner. The read-only hotplug observation remains read-only.

On this split-PCH profile, the external AUX control registers are at BAR0
offsets `0xe4110` and `0xe4210`. Both share a page. The discovery entry point restricts
stores to the selected control register and the first two data words.
The longest request is five bytes. It accepts only a receiver capability
read, an EDID offset of 0 or 128, a 16-byte EDID read or an address-only
STOP. The sink offset and AUX engine do change during discovery. No
training, panel, PHY, pipe or clock programming is permitted.
See Linux v6.12 [channel selection](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/i915/display/intel_dp_aux.c#L566-L599)
and [AUX register fields](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/i915/display/intel_dp_aux_regs.h#L28-L81).

Before use, the owner must establish exclusive firmware and device access,
protect the panel, qualify the port wiring and maintain a cable generation
across every unplug. The provider pins CPU exclusion, revalidates the
retired Air7,1 capture and checks HPD, power, an idle DDI buffer, disabled
transport and the expected PCH raw clock. The PCH-LP clock divider uses
the observed MHz rounded to the nearest multiple of 2 MHz, rounding ties
up. See [clock selection and request setup](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/i915/display/intel_dp_aux.c#L85-L187)
and [buffer and transport flags](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/i915/i915_reg.h#L3572-L3626).

The owner must supply bounded callbacks and keep mappings pinned. Every
direct access resolves the expected physical page under the current address
space. Busy or pending foreign events refuse the initial transfer. Each
request has a 10 ms budget and at most 1,000 busy polls. The provider checks
completion and the acknowledgement before exposing a reply. If
`retained` is set, keep power, mappings, exclusion and the grant until reset.
A failed probe returns no EDID or plan.

Both tests above run the [register fixture](../tools/test_intel_bdw_dp_provider.c)
with synthetic pages and injected I/O faults. The next physical step is an
attended HPD cable cycle to correlate the connector and AUX channel. The
native grant, mapping verification and recovery procedure still need
qualification before an AUX trial. Source activation separately needs clock,
PHY, pipe, scanout backing, watermark and restoration ownership. HDMI, MST,
Thunderbolt routing, audio and desktop publication remain outside this test.

### Broadwell external link trial

The separate `bdw_dp_trial_external` diagnostic runs one activation and
shutdown cycle. The [source sequence](../kernel/diagnostics/intel_bdw_dp_link.inc)
supports direct SST on DDI B or C using **pipe B only**. The internal eDP
path stays on pipe A. No boot recipe, hardware ownership grant or desktop
output is installed by these tests.

The [native page resolver](../kernel/diagnostics/intel_bdw_dp_window.c)
expects pinned mappings at a reserved kernel virtual base plus each
Air7,1 BAR0 register offset. Before every direct access it uses
[the VMM](../kernel/src/memory/vmm.c) to check the current kernel root,
physical page, supervisor permissions, NX, 4 KiB leaf, PAT index 3 and
exact write permission. The owner must independently verify effective UC,
exclude other aliases, hold the hardware and supply an immutable grant.
Only the AUX page needs writes for discovery. The trial also uses writable
DDI, transcoder B and pipe B pages. The register allowlist limits stores
within those pages, including the DDI page shared with the panel.

1. Reserve a dark, preconfigured pipe. The owner must stage its LCPLL
   selection, port and transcoder clocks, PHY translations, timings,
   watermarks and pinned linear XRGB8888 surface. The provider compares
   the register image with the discovered mode and M/N ratios, and checks
   the original panel route and live surface. A mismatch prevents arming.
2. Recheck the sink and use bounded DPCD requests for power, coding,
   bandwidth, lane configuration, patterns and status. The longest training
   request uses three AUX data registers. Check the selected PHY entry for
   each drive change, the shared lane setting, clock recovery, equalization,
   alignment and idle completion before switching to normal symbols.
3. Enable the external transcoder, pipe and plane, check the live surface,
   advancing frames, final link status and FIFO underrun latch. Disarm the
   plane, wait across two frame boundaries, then disable the pipe,
   transcoder, DDI buffer and transport. Verify the dark source. The trial
   leaves the prepared resources with their owner and does not restore
   the receiver's prior power or DPCD settings.
4. Accept only a successful return. Check `activated`, `restored` and
   `retained` independently on failure. Uncertain stores, lost ownership
   after programming or incomplete retirement require keeping the grant
   and all resources pinned until reset.

The host and Q35 tests above exercise both ports with register callbacks
and synthetic pages. Run `tools/host-env.sh make test-vmm-kernel-alias`
to test the page-table checks separately. Physical acceptance still
requires a cable-to-HPD trace, a qualified owner and staged image, an
attended recovery plan and evidence of visible output and panel continuity.

Register references include Linux v6.12
[DDI training and idle sequencing](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/i915/display/intel_ddi.c#L3342-L3439),
[transcoder, buffer and clock fields](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/i915/i915_reg.h#L3512-L3768)
and Linux v5.15 [pipe B scanout registers](https://github.com/torvalds/linux/blob/v5.15/drivers/gpu/drm/i915/i915_reg.h#L6352-L6374).

### Verified checkpoint

Runtime `a8c21344367883edd07f5ee051caa9edc6cd8308` passes the matched build and
QEMU 11.1.2 checks on the Apple Silicon build host. The final primary run rendered
16 frames through the visible drag session, 4 through deterministic scrolling,
and 2 after kill/reacquisition. Console output was visually inspected after the
forced owner exit. Separate probe boots pass enabled, absent and disabled cases;
the absent-device case also renders/exits the ordinary VGA desktop.

The driver/lease fixtures cover malformed PCI/completion state, resource order,
inactive backing, queue slot reuse/index wrap, partial allocation, timeout,
reset-before-free, quarantine, restart, CR3/service checkpoints and ownership
exclusion. PCI, console, graphics copy/service, I/O scheduler, syscall cancellation
and full desktop/widget host suites pass; driver and lease ASan/UBSan pass. Focused
checks were rerun after the final partial-copy checkpoint and immediate poison
corrections. Documentation links and whitespace checks pass. This is emulator
acceptance of the named cases, not physical tearing or audio-latency acceptance.

[PR281](https://github.com/PaulMDemers/SrvrOS/pull/281) was merged into `main`
after PR280 on November 3. Post-merge runtime `1c0896e7` has the identical tree
and passes the matched build and primary presentation/recovery VM again.
The [manifest](assets/screenshots/virtio-manifest.json) records clean runtime
source, kernel/image hashes and screenshot hash. Raw receipts remain in ignored
`build/review/virtio-gpu-probe/` and `build/review/virtio-gpu-present/`. All test
VMs were stopped; no native boot or Actions run occurred.

![Glass desktop presented through VirtIO after dragging Text](assets/screenshots/virtio-desktop.png)


## Visible smoothness comparison — November 3, 2026

The attended Cocoa comparison favors VirtIO for window dragging. The user
reported “Smooth, with no obvious tearing” with VirtIO, then “VGA is visibly
worse” with standard VGA at the same 1440×900 resolution. This is the user's
bounded visual observation, not an instrumented physical-vblank guarantee.

Six sequential automated runs (three per backend, alternating order) then used
identical Q35, QEMU 11.1.2, single-thread TCG with 256 MiB translation cache,
qemu64/one CPU, 1024 MiB RAM, Cocoa and 1440×900/scale 1 settings. Each fresh
Help session receives 450 relative movements at 60 Hz: five 300-pixel horizontal
window-drag legs or five 120-pixel vertical scrollbar-thumb legs. Every run proves
a 300-pixel window displacement, positive/reversing document offsets, successful
frames and normal exit. VirtIO acquisition/release is required for its runs.
All six pass. The final scroll images match byte-for-byte below the menu bar.

Median of the three per-run means, in milliseconds:

| Software interval | VGA drag | VirtIO drag | VGA scroll | VirtIO scroll |
| --- | ---: | ---: | ---: | ---: |
| Compose, upload and final presentation | 7.953 | 14.354 | 6.995 | 16.619 |
| Consumed pointer event to final presentation | 7.959 | 14.192 | 6.704 | 16.500 |
| Consecutive motion-bearing poll gap | 11.181 | 20.049 | 14.446 | 23.184 |

Per-run frame-work means were tightly grouped: VGA drag 7.938–7.970 ms,
VirtIO drag 14.173–14.358 ms, VGA scroll 6.964–7.082 ms, and VirtIO scroll
16.588–16.621 ms. Maximum host injection lateness ranged from 3.829 to
5.021 ms across sessions. These are descriptive repeats, not statistical proof.

The existing `--hardware-trial` software timers use a fixed-one-tick wait policy.
Statistics cover the entire session, including initial settling, cursor positioning,
post-workload wait and menu exit; poll gaps include idle. Counts are successful
frame/event batches, not one sample per injected event. The VirtIO interval
includes fenced presentation. None measures pre-poll input queue residence or
Cocoa/monitor scanout; histogram percentile values are upper bounds, not exact
quantiles. The scrollbar workload is intentional: the current QEMU PS/2 and USB
mouse paths do not deliver wheel deltas to the desktop. No input-driver changes
were made for this comparison.

Conclusion: the observed visual improvement is accompanied by higher guest-side
cost and slower motion-bearing poll cadence. The full-frame copy/transfer is a
candidate for later optimization while preserving complete-frame publication and
buffer lifetime. It is not a blocker to using the opt-in VirtIO backend now.
Standard VGA remains the launcher default; this comparison does not change native
hardware acceptance or assert end-to-end tear-free output.

Reproduce with `TMPDIR=/tmp python3 tools/display_smoothness_compare.py --display cocoa --repeats 3`.
The [compact result manifest](assets/screenshots/smoothness-manifest.json) contains
per-run means, bounds/counts, input lateness, attended observations and hashes.
The runtime matches merged `bfb6d2a7`; its kernel/exFAT hashes match the accepted
merged image. The working tree was dirty only for measurement tooling and the
scope record, not kernel/userspace changes; the executed harness and initramfs
are separately hashed. Raw inputs, screenshots and serial logs are local under
`build/review/display-smoothness/cocoa/`. All automated VMs were stopped.

## Damage-aware presentation — November 3, 2026

The user accepted VirtIO as visibly smoother than VGA and authorized making it
the QEMU default. Each of the two resources now accumulates its own pending
damage. A presentation copies only the inactive resource's accumulated rectangle
and transfers that rectangle with the full resource row stride. Full scanout,
flush, fences and reset-before-free remain unchanged. The first two actual
presentations initialize their resources completely; unchanged frames do not
flip to a stale resource. All successful graphics writes report clipped damage.

Three further Cocoa runs repeated the same drag/scroll workloads with the prior
input devices, isolating the GPU change. All visible displacement, scroll and
clean-reset checks pass. Median of the three per-run draw-and-present means:

| Workload | Full-frame VirtIO | Damage-aware VirtIO | Copy/transfer reduction |
| --- | ---: | ---: | ---: |
| Drag | 14.354 ms | 10.545 ms | 64.13–64.22% |
| Scroll | 16.619 ms | 11.128 ms | 67.15–67.34% |

The byte reductions compare actual successful presentations with a full-frame
copy for the same number of presentations. The timing reduction is about 27%
for dragging and 33% for scrolling. The workload and measurement limits above
still apply; command completion is not host compositor vblank. The fenced
publication mechanism that the user preferred is retained, but these timings
do not independently establish tear-free scanout.

The 107-frame host oracle compares each entire flushed resource against staging
after disjoint, overlapping, clipped, full and randomized writes. Partial command
failures, pending damage, restart and quarantine tests pass. The primary desktop
VM also passes drag, scroll, normal exit, process death and restart. See the
[compact measurement manifest](assets/screenshots/virtio-damage-manifest.json);
raw evidence is in `build/review/virtio-baseline/smoothness/`.


## Runtime resolution switching

The QEMU VirtIO presentation backend exposes guest-chosen resolution presets.
`gfx_mode_count`, `gfx_mode_get` and `gfx_mode_set` use syscalls 159, 160 and
161. Mode records carry ABI version and size, width and height. Index 0 is the
inherited framebuffer size; the remaining entries are the following presets,
with any duplicate of the inherited size omitted:

- 1024 × 768 and 1280 × 800
- 1440 × 900 and 1920 × 1080
- 2560 × 1440 and 2880 × 1800

These are bounded QEMU guest presets, not EDID-reported monitor modes. Native
and standard VGA paths enumerate only the inherited current size and reject a
mode change. `GFX_FLAG_MODE_SET` (`0x20`) in `gfx_info` advertises the admitted
VirtIO mode-setting path; `GFX_FLAG_PRESENT_ACTIVE` (`0x40`) indicates an owned,
active VirtIO presenter. Mode setting requires the GUI server to own the
presentation lease and console mute. Queries fail while a presentation operation
is busy or display state is quarantined.

The caller prepares its new userspace canvas before requesting a switch. For a
non-inherited target, the kernel allocates and clears a separate software
staging framebuffer while retaining the old image. It then resets the device,
releases old DMA backing only after a confirmed reset, creates two resources for
the target, and fences an initial transfer, scanout selection and flush before
publishing the new geometry. The inherited console framebuffer descriptor stays
separate for recovery. The software staging image is a CPU copy source, not a
VirtIO DMA backing. Resource allocation is bounded but requires contiguous
frames, so a mode can be listed yet fail to allocate.

A staging allocation failure leaves the old mode and presenter intact. After a
confirmed reset, a later setup or presentation failure returns an error and
restores inherited VGA geometry; it does not silently claim the old VirtIO mode
survived. The lease remains owned, but presentation may be inactive. The caller
must query `gfx_info`, check `GFX_FLAG_PRESENT_ACTIVE`, and can retry a mode or
release the lease; while safely inactive it can use the inherited framebuffer.
If reset or retirement is uncertain, the backend quarantines affected DMA
allocations, blocks further ownership and graphics writes, and makes graphics
and mode queries fail rather than reporting uncertain geometry. Release and
owner death use the same reset-before-free rule. Fenced command completion does
not guarantee host compositor or monitor vblank.

The matched HiDPI host scene sample (960 × 540 logical desktop, 720 × 335 Text
surface, 100 full draws after five warmups) measured 555 µs at 1× and 2231 µs at
2× under the macOS x86_64 host test wrapper. Desktop backing increased from
2,073,600 to 8,294,400 bytes; the client image increased from 964,800 to
3,859,200 bytes. This measures software drawing cost for a fixed logical scene,
not guest frame pacing or host vblank. Damage-based presentation remains in use;
no new full-frame-only upload path was introduced.
