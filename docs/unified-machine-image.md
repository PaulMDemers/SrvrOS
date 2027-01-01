# One SrvrOS image for Intel Macs

**Status · December 31, 2026.** The shared detector is ready for
[per-device inventory and fixture work](unified-machine-bringup.md).
The probe ISO is a VM test. Continue using the existing per-device releases.

**Goal.** Build one x86_64 UEFI image with one
kernel, one initramfs, one set of desktop apps and one default boot entry.
Move the same USB drive between the seven tested Macs without rebuilding,
editing a boot menu or picking a model. The machine being booted selects
its drivers. Keep the current per-unit releases available during migration.

**First useful release.** On a recognized Mac, start an offline desktop
on the inherited framebuffer with keyboard, trackpad, appropriate scale
and a clearly labeled temporary Home. Files survive closing and reopening
the desktop in that boot and disappear on restart. Unknown machines get a
RAM recovery screen with a reason and a way back. Persistent Home, native
page flips, laptop services, Wi-Fi and sleep each have a later test gate.

**Completion test.** All seven physical Macs pass the shared desktop
checklist on the same image, verified by SHA-256. Before replacing a
unit's daily image, also verify the features its owner relies on. Track
these two results separately in the [machine records](machines/README.md).

## Why the current images differ

Reviewed SrvrOS `e50f4cf7f` and fetched main through `c785fa46e`. Both pin
Apps `cfd3576dd`, UI `85cc018b3` and Ports `718555fd0`.

| Current decision | Change for the shared image |
| --- | --- |
| [Staging](../tools/hardware_boot.py) consults Linux DMI, explicit model options, workspace IDs and private package selections. | Build the same payload on any host. Keep local data out of the default configuration. |
| The [Makefile](../Makefile) substitutes versions of `main.c`, input, presentation and service objects. Some builds also change init lifetimes and archive contents. | Start from the ordinary kernel. Move each required desktop path behind a runtime interface and link it once. Leave experiments in dedicated builds. |
| The [Air EFI helper](../boot/air-handoff/main.zig) chooses the graphics subsystem and scanout geometry at compile time, before Limine. | Bypass the helper for the first framebuffer release. Add a common, tightly scoped EFI path when porting native presentation. |
| [Display detection](../kernel/src/display_profile.c) permits some hints from either SMBIOS table. Radio ownership requires agreement across all advertised tables. | Resolve one strict machine identity. Preserve the weaker scale hint separately and keep each driver's existing evidence checks. |

## Machine catalog

The kernel and Linux inventory tool share the [C catalog](../kernel/src/machine_profile.c).
Tests check its completeness and compare every pair to the recorded units.
When the EFI helper needs the same lookup, generate both tables from
one versioned source and reject duplicate keys and unknown references
at build time. Keep register layouts, firmware
fingerprints and device-specific checks with the owning driver.
The table below describes the initial test fixtures. Panel sizes and
topcase IDs are checks on the recorded units, never substitutes for identity.

| Machine record | Apple board | USB controller and topcase | Recorded panel | Distinction to preserve |
| --- | --- | --- | --- | --- |
| [MacBookAir6,1](machines/macbookair6-1.md) | `Mac-35C1E88140C3E6CF` | xHCI `05ac:0290` | 1366×768 at 1× | Haswell graphics subsystem `106b:011a` and audio `106b:7100` |
| [MacBookAir6,2](machines/macbookair6-2.md) | `Mac-7DF21CB3ED6977E5` | xHCI `05ac:0291` | 1440×900 at 1× | Haswell `106b:011b` and audio `106b:7200`. Synchronized Home scopes init to each session |
| [MacBookAir7,1](machines/macbookair7-1.md) | `Mac-9F18E312C5C2BF0B` | xHCI `05ac:0290` | 1366×768 at 1× | Broadwell `106b:011a` and smaller EFI scanout |
| [MacBookAir7,2](machines/macbookair7-2-current.md) | `Mac-937CB26E2E02BB01` | xHCI `05ac:0291` | 1440×900 at 1× | Broadwell `106b:011b`. Ordinary lid idle and firmware S3 have separate evidence |
| [MacBookPro8,1](machines/macbookpro8-1.md) | `Mac-94245B3640C91C81` | EHCI via hub, `05ac:0245` | 1280×800 at 1× | Sandy Bridge LVDS. Separate input from lid and power policy |
| [MacBookPro11,2](machines/macbookpro11-2.md) | `Mac-3CBD00234E554E41` | xHCI `05ac:0262` | 2880×1800 at 2× | Haswell Retina display, two fans and separate idle policy |
| [MacBookPro12,1](machines/macbookpro12-1.md#2026-12-27--double-buffered-home) | `Mac-E43C1C25D4880AD6` | xHCI `05ac:0273` | 2560×1600 at 2× | Verify GPU, chipset, DSDT and DMA prerequisites before double buffering |

[MacBookPro11,3](machines/macbookpro11-3.md) and [Macmini7,1](machines/macmini7-1.md)
remain recovery cases until local inventory and bringup. Preserve the Pro's
firmware-selected display route. Start the Mini with external input and one
monitor, without laptop assumptions. [Apple Silicon](macos-development.md)
is an x86_64 emulation host in this project.

## Boot and failure policy

Keep three decisions separate so a firmware string can never enable a
driver by itself.

| Decision | Inputs | Result |
| --- | --- | --- |
| Which machine is this? | Validated firmware records and catalog | One stable machine ID or a reason for recovery |
| Which drivers may run? | Machine ID, boot mode, compiled providers and required dependencies | An ordered list of candidates, including the input transport, display policy and scale hint |
| Which features work now? | Each provider's live checks, resource claims and startup result | Available, disabled by policy, unavailable with reason, or unsafe to continue |

Implement the first two decisions as functions over captured data, with
no device access. This lets host tests compare the entire proposed
selection before hardware behavior changes.

1. **Choose boot intent first.** Give the new artifact a dedicated automatic
   entry and a manual recovery entry using the same files. Recognize the new
   mode before [legacy option handling](../kernel/src/main.c). Refuse mixed,
   duplicate or unknown options in automatic mode. Do not synthesize a
   model-specific command line or accept an override that grants ownership.
   Existing diagnostic and installed-root recipes keep their exact validators.
2. **Identify once in the kernel.** After `arch_init` enables SIMD, read the
   mapped SMBIOS 2 and 3 entries. Check bounds, checksums, record lengths,
   string indices and terminators. Each advertised table must independently
   contain an unambiguous Apple Type 1 system and Type 2 board pair. Require
   agreement on one catalog row. Never join records from different tables.
   Missing, malformed, conflicting and unsupported identities each get a
   distinct reason. A model-only Retina hint may still suggest 2× at
   2560×1600 or larger. It grants no device access.
3. **Verify each device when its evidence is available.** Keep the identity
   immutable for the boot. Check PCI location, device and subsystem IDs,
   firmware resources, USB topology and descriptors or codec routes as
   appropriate. A match makes a driver eligible. Only that driver can confirm
   its resources and acquire ownership. A replacement part can disable one
   feature without selecting a sibling machine. Recheck devices on reattach
   and resume.
4. **Launch with the confirmed services.** Require a usable framebuffer,
   keyboard and pointer, working timer and scheduler, and writable volatile
   system volume. Start `deskd --apps` and generalize the temporary Home
   [notice](../userspace/deskd/deskd.c) so it works without an Air6,2 option.
   Keep the desktop independent of a radio, battery service or workspace.
   Publish capabilities to userspace so apps need no model switches.
5. **Return safely.** On a clean refusal before ownership, retain the
   inherited display or omit the failed optional service. Missing essentials
   lead to recovery. Retire acquired resources in reverse dependency order.
   If DMA, a display switch or teardown is uncertain, keep the affected
   resources pinned and stop with a visible reason. Never try another driver
   over a live owner. For a clean no-input refusal in a one-shot trial,
   show the reason and use a timed return to the recovery OS.

For example, the [two Air6 machines](machines/macbookair6-2.md#comparison-with-the-air61-inventory)
share a GPU ID and DSDT fingerprint. Air6,1 paired with the Air6,2 board
must go to recovery. A valid Air6,1 with an unexpected audio subsystem
can still run the desktop silently. The same distinction applies to the
[Air7 pair](machines/macbookair7-1.md#comparison-with-the-reference-air).

## What must change before the first desktop

- **Graphics and input.** Select [`INTEL_BOOT_BLOCKED`](../kernel/include/srvros/intel_boot_claim.h)
  before any legacy Intel claim in framebuffer mode. The [legacy initializer](../kernel/src/drivers/intel_gfx.c)
  enables PCI bus mastering. Bring up only the verified input path. Separate
  [Pro8,1 EHCI input](../kernel/include/srvros/pro81_desktop.h) from the
  services selected by bare `srvros.storage=ram`. Gate Air6,2's automatic
  brightness, SMC and audio startup as well.
- **Storage and network.** Use the embedded `/srvros.exfat` with a volatile
  writable copy. A failed allocation goes to recovery. Disable disk probing
  for the system root, workspace automount and [removable write activation](../kernel/src/usb_media.c),
  including hotplug. Suppress automatic network drivers and workers, optional
  AML probes, sleep and the [default A1466 capture](../boot/limine.conf).
  Omitting feature flags alone leaves several of these paths active.
- **Packaging.** Add a separate target, proposed as `make unified-image`,
  and a new staging format. Freeze the loader, configuration, kernel, archive,
  catalog version, source and pins in one manifest. Verify the image digest
  before each rehearsal. Keep old releases verifiable. Check that changing
  the build host's model or local Wi-Fi preferences cannot change the
  selected payload. Measure EFI partition space and peak RAM on the
  smallest unit before expanding the archive.
- **Diagnostics.** Report the release, identity result, input, display,
  storage mode and each refusal on screen and serial. Show a final summary
  before restart. For RAM-only trials preserve it externally, for example
  with a serial capture or operator photograph. Exclude serial numbers,
  keys and credentials.

## Rollout and acceptance

Each row proposes a reviewable milestone. Keep the existing boot defaults
until the replacement passes on that unit.

| Step | Deliverable | Evidence to advance |
| --- | --- | --- |
| 1 · Detect | Add the catalog and pure resolver beside the existing parser. Report what it would select without changing driver behavior. | Host fixtures for all seven rows, both SMBIOS versions alone and together, missing and malformed entries, conflicting records, wrong vendors, sibling swaps and planned machines. Existing scale and radio checks stay green. |
| 2 · Boot | Build the shared UEFI image and RAM recovery path. | Boot identical bytes under Q35 with each injected identity and with no Apple identity. Confirm the decision, refusal of absent native devices, recovery without input and unchanged attached and hot-added test disks. |
| 3 · Use the desktop | Add temporary desktop startup and input. Pilot Air7,2 and Air7,1, then Air6,1 and Air6,2, both Retina Pros and the EHCI Pro8,1. | Exercise both input drivers in host tests. Rehearse the desktop and console return in QEMU. Freeze one candidate and repeat the physical checklist on all seven. |
| 4 · Keep files | Add explicit workspace selection outside the image and reuse the verified Home session. | Save, flush, exit, reboot and reopen on disposable media first. Refuse absent, duplicate or unmarked media. Preserve earlier documents and verify unmount. |
| 5 · Restore native features | Port one provider at a time. Prioritize presentation and input timing, then lighting, audio and telemetry. Qualify networking and power separately. | Compare with that unit's known-good release, including failure and handback. Recheck earlier models on the same candidate. |
| 6 · Promote | Switch each unit's normal entry only after its required feature comparison passes. | Verify recovery and rollback, retain the previous release and record remaining gaps. Retire obsolete desktop builds only when no unit depends on them. |

**VM coverage.** Provide an explicit VM test entry on the same image
using emulated input and the inherited display. Exercise the smallest
panel and both Retina layouts, including low-memory refusal. Separately
boot the automatic entry with injected Apple identities. These runs test
selection and missing-device behavior. They cannot prove native input,
graphics or power. Use disposable disks and compare their bytes after exit.

**Physical checklist for step 3.** Check the hash and model on cold and
warm boots. Verify readable scale, typing, pointer, click, drag and scroll.
Launch Files and Text, save and reopen a temporary document, exit to the
console and relaunch. Confirm the file remains after relaunch, disappears
on restart and attached test media stays unchanged. Record the first
failed check, clean exit and verified Ubuntu return for each unit. A
missing final observation stays incomplete.

### How later features fit the same image

**Persistent Home.** Start with explicit selection each boot on portable
media. For automatic reopening later, store the owner's choice outside the
shared release. A model match cannot identify a particular user's files.
Reuse [workspace validation](../kernel/src/workspace.c)
for unique USB volume ID, parent, marker and write enable. Offer temporary
Home on refusal with a visible warning. Never choose the first disk or
silently redirect saves. [Persistent Home](../kernel/src/desktop_session.c)
requires a writable `/work`. Keep authenticated installations and internal
SSD access on their existing separate paths.

**Native presentation.** Reuse the [desktop display lifetime](../kernel/include/srvros/desktop_session.h)
and preserve per-session init requirements. For Air7, add one EFI front end
that uses the same catalog before the model-specific survey, confirms the
GPU subsystem and invokes only the matching handoff. Adapt the current
release-relative loader path for removable media. Pass a versioned record
to the same kernel, which checks it against its independent identity and
hardware observations before early takeover. Skip unsupported handoffs
cleanly. A mismatched or incomplete handoff can fall back only if the
original display and ownership are known intact.

**Private radio and power.** Some BCM4360 builds link a private object and
local key material into the kernel. A runtime flag cannot make those builds
portable. Keep them separate until a reviewed loading and provisioning
mechanism can supply the required components externally and enforce existing
board and DMA checks. Keep offline startup available. Verify connected idle
and S3 independently, including two wakes in one boot and service recovery
after each. Never infer suspend support from battery readout.

## First implementation review

Step 1 shares one [firmware walk](../kernel/src/machine_smbios.c) with
the legacy display code. The [new tests](../tools/test_machine_profile.c)
exercise the strict decision. Keep [legacy coverage](../tools/test_display_profile.c)
green. The [QEMU rehearsal](../tools/machine_profile_smoke.py) also exercises
the identification part of step 2. The recovery path and desktop remain open.

The integration owner maintains the catalog, resolver, common build and
test matrix. Unit owners supply sanitized fixtures and record acceptance
against the same manifest. Follow [coordination](agent-coordination.md)
and the [bringup standard](device-bringup.md). Keep Ubuntu as the recovery
default and preserve known-good images outside `build/`. If a candidate
regresses, restore the previous release on the affected unit and replay the
failure before promotion.
