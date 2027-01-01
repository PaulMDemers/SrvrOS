# Shared machine bringup

**Ready for inventory and host tests.** Start from
`device/macbookair7-2/unified-image`, shared code `7ec15df69` on
`d9fa1f02f`. Apps `cfd3576dd`, UI `85cc018b3` and Ports `ff7f4aa8e`
are the matched pins. Record the actual commit you test.

This is step 1 of the [single-image plan](unified-machine-image.md).
The common kernel reports a candidate without changing driver selection.
The probe ISO stops after reporting in QEMU. **Keep it off physical
boot media.** There is no shared desktop, Home volume or automatic return
in this image. Keep the unit's existing release, fallback and Ubuntu default.

## Start on each Ubuntu Mac

Use a clean device checkout with [the usual host tools](development.md).
Check for unfinished work and outstanding native runs first. In an existing
checkout, select a new branch for your model. This example uses Air7,1.

```sh
git status --short --branch
git fetch origin device/macbookair7-2/unified-image
git switch --no-track -c device/macbookair7-1/unified-input FETCH_HEAD
git submodule update --init --recursive
git rev-parse HEAD
make test-machine-profile test-display-profile
make machine-input-inventory
```

The last command needs neither sudo nor a reboot. To check a specific model,
run `python3 -B tools/machine_input_inventory.py --expect MacBookAir7,1`
after the build. The expectation can only fail a comparison. It cannot
force a profile.

For example, the reference Air7,2 reports

```text
source=linux-dmi status=matched model=MacBookAir7,2 input=xhci topcase=05ac:0291 scale_hint=1 mode=observation-only
source=linux-usb status=matched mode=observation-only
```

- The first line compares the Linux system and board vendor and product
  fields with the [shared catalog](../kernel/src/machine_profile.c).
  Input, topcase and scale are **predictions**. For this line alone use
  `make machine-inventory`. Linux can expose a normalized identity from
  just one firmware table.
- After a DMI match the second line checks for exactly one USB device
  with the expected vendor and product and the expected PCI controller
  class, following hub parents. A match leaves the internal port,
  descriptors, actual input and panel behavior to be verified.
- A missing, unexpected or unsupported identity, ambiguous device,
  incomplete scan or controller discrepancy returns nonzero. Save the
  reported reason and compare with the local record. Do not substitute
  a sibling model or widen a gate. An unavailable helper may need a rebuild.

## Work that can proceed independently

Record the revision, both sanitized lines when available, panel resolution
and any discrepancy in **your own** [unit record](machines/README.md).
Prepare one positive replay and one refusal from local evidence in a
device-specific test. Include controller path, interface and report layout
where known. Reference existing fixtures when they already cover the case.
Keep raw dumps, serial numbers, UUIDs, personal paths and credentials out
of Git. Send changes through a device branch following
[coordination](agent-coordination.md). Keep the shared catalog, boot
dispatch, Makefile and multi-model tests on the integration branch.

| Owner | First contribution |
| --- | --- |
| Air6,1 | Verify xHCI `0290` and 1366×768. Distinguish the Air6,2 subsystem even with the same GPU and DSDT. |
| Air6,2 | Verify xHCI `0291` and 1440×900. Identify any input dependency on per-session init, lighting or audio. |
| Air7,1 | Verify xHCI `0290` and 1366×768. Supply the smaller panel and trackpad timing expectations. |
| Air7,2 | Maintain the shared build and refusal matrix. Check xHCI `0291` and 1440×900 as the reference for the framebuffer pilot. |
| Pro8,1 | Verify EHCI through the hub and `0245` at 1280×800. Isolate keyboard and pointer initialization from lid and power policy. |
| Pro11,2 | Verify xHCI `0262` and 2880×1800 at 2×. Capture a reduced-mode scale check without native scanout. |
| Pro12,1 | Verify xHCI `0273` and 2560×1600 at 2×. Check input and hotkey assumptions separately from double buffering. |

Pro11,3 and Mini7,1 can contribute their first local inventory and refusal
cases. Both remain unsupported. Apple Silicon can run host fixtures and
the x86_64 VM matrix. Each physical unit retains its own acceptance record.

## Rehearse the common kernel

Run `make smoke-machine-profile` with QEMU, xorriso and OVMF available.
Use `QEMU=qemu-kvm-srvr` on a host configured with that wrapper.
The harness creates `build/machine-profile.iso` once. It boots those
bytes read-only with seven exact pairs, one crossed Air pair, an Air model
without an injected board and a generic guest. It checks for a single
decision and completion marker, then stops each guest. Find the serial
logs and SHA-256 under `build/review/machine-profile/run-*/`. Compare
hashes within a run. Separate builds may have different ISO timestamps.

The probe uses a dedicated module marker and the sole option
`srvros.machine=observe`. Missing either selector or mixing boot recipes
refuses the probe. On a regular kernel built from this branch, the
monitor command `machine` prints the cached decision on demand.

Use [`machine_current()`](../kernel/include/srvros/machine_profile.h)
after firmware initialization. Only `MACHINE_MATCHED` returns a profile.
The other results are `missing`, `malformed`, `conflict` and
`unsupported`. Both advertised SMBIOS tables must independently match
the same row. Preserve the existing display hints, radio checks and
per-driver hardware checks. No driver should claim a device from this
result alone.

**Next shared checkpoint.** Integrate unit discrepancies and fixtures,
then rehearse framebuffer recovery with no input and unchanged test disks.
Physical trials wait for a recoverable candidate and follow the
[bringup standard](device-bringup.md).
