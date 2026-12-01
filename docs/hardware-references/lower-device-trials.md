# SD, camera and laptop control trials

The Apple Silicon integration branch incorporates `25297f843` and covers
the Q35 SDHC monitor path, root xHCI UVC, the serialized SMC worker and the
cached charger preview. It consumes a SrvrPorts battery runtime update based
on the current `9a4f98d3` ports documentation pin. The independent Pro8,1 SDXC/Files path shipped
in PR #552. PR #574 owns Pro8,1 EHCI camera topology. PR #577 supplies the
current shared xHCI baseline. Physical acceptance remains in each unit record.

Local development on the Apple Silicon build host, November 26, 2026. The
checkout is based on `48d97219`. The fetched integration baseline was
`c523e036`. This work uses separate opt-in trials so the existing device
profiles can continue their own acceptance. [Driver plan](../driver-implementation-plan.md) · [Device coordination](../agent-coordination.md)

| Capability | Implemented entry point and local evidence | First hardware evidence still needed |
| --- | --- | --- |
| **SD reader** | `sdhci attach` exposes a read-only `sd0` on QEMU PCI `1b36:0007` for `mount sd0 /sd`. QEMU verified exact exFAT file reads, write refusal, matching whole-image hashes, unmount and controller retirement. An empty slot refused attachment. An injected controller timeout invalidated the device and its cached reads and allowed unmount. `sdhci [sector]` still runs the single-sector diagnostic before a volume attach. | Capture the actual reader and interface on Air7,2, Pro11,2, Pro8,1 or Mini7,1 where present. Determine USB BOT versus PCI SDHCI/vendor transport and capture card presence, slot, BAR, capabilities and controller quirks. The QEMU gate enables an emulated controller only. A USB BOT reader can qualify the existing storage path. A PCI reader needs exact native ownership, timed initialization and retirement before the same read-only hash comparison. [Storage references](usb-storage-input.md#physical-ahci-nvme-and-sd-readers) |
| **USB webcam** | `srvros.usb-camera=probe` enables opt-in enumeration for a directly attached, high-speed bulk UVC 1.1 MJPEG camera. `camera capture` reports frame diagnostics. `camera capture <absolute-path>` saves one completed frame to writable exFAT after the camera slot retires. The trial bounds payloads to 4 KiB and permits 32 payloads. | Capture an actual matching configuration and verify that the saved image decodes, the indicator follows capture and the slot retires. A second capture needs a fresh boot. The Pro11,2 `14e4:1570` PCIe FaceTime HD ISP needs its own matched firmware, sensor and DMA path. Cameras with isochronous endpoints need an isochronous transport. [Camera references](audio-camera-expansion.md#facetime-hd-pcie-camera) |
| **Ambient light** | With `srvros.smc=read-only`, `smc-probe als` queues one metadata-gated ALV0 read on the serialized SMC worker. `smc-probe` reports the payload, decoded raw level, and monotonic timestamp of a completed read. The QEMU fixture covers both encodings, continued fan sampling after bad metadata, and timeout quarantine with zero key writes. | On a gated Air7,2, Air6,1 or Pro11,2 with a working SMC service, capture two reproducible light levels under Ubuntu and compare the metadata, raw payload and direction of change. The displayed units are raw and ALV0 is one channel. [Ambient sensor references](display-power.md#ambient-light-and-keyboard-illumination-conditional-laptop-devices) |
| **Keyboard illumination** | `smc-probe keyboard` checks LKSB metadata and reports `evidence=metadata-only`. A separate QEMU fixture runs one reversible LKSB change on the SMC worker. It checks the exact write bytes, recovery after a lost acknowledgment, zero writes on refusal, and lockout when restore is unconfirmed. | Capture actual metadata, Linux LED capability and the original commanded state. Native writes need a matched binding with a reliable restore path when a transaction is interrupted. A completed restore transaction still needs visual confirmation. [Keyboard illumination references](display-power.md#ambient-light-and-keyboard-illumination-conditional-laptop-devices) |
| **Apple SMC fan control** | `smc-probe fan-mode`, `fan-target <0..1>`, `fan-min <0..1>` and `fan-max <0..1>` collect typed evidence. A dedicated QEMU kernel runs the reversible target and mode trial on the serialized worker. It checks exact readbacks, preservation of the second fan, recovery after a lost acknowledgment, and lockout when restoration is unconfirmed. | Capture the exact keys and metadata, limits, original mode and target, and define the worker's recovery when a write could have completed but the transport becomes quarantined. The native service performs discovery and telemetry. [SMC references](display-power.md#apple-smc-temperature-and-fan-telemetry) |
| **Charger policy** | `charger-policy <resume-percent> <hold-percent>` enables a live preview from the battery service's cached samples. A bare `charger-policy` reads the last decision and `charger-policy off` disables the preview. The battery service clears hold on AC loss, stale or invalid data, and stop or restart. The preview performs zero charger writes. | On an Air with the accepted opt-in battery runtime, compare preview receipts across threshold and AC changes. Capture the actual charger's identity, mode, capabilities and a recoverable inhibit binding before implementing an actuator. Ubuntu inventory now includes readable charge-control attributes when exposed. [Battery service](../battery-service.md) · [SBS charger specification](https://www.sbs-forum.org/specs/sbc110.pdf) |

The camera, SD and SMC commands are monitor diagnostics. Their isolation and
retirement proofs come before naming a desktop or native storage feature.
The charger preview stores thresholds and decision state in memory. It uses the
existing battery owner's cadence to expire stale observations. Hardware control
would require a separate serialized backend.

## Reproduce the local tests

```sh
gmake test-lower-device-cores
sh tools/macos/build.sh -j6 all
python3 tools/lower_device_smoke.py
python3 tools/sdhci_volume_smoke.py
```

The smoke uses a sparse disposable SDHC image and writes serial transcripts to
`build/review/lower-device-smoke/`. The xHCI host harness includes a
`--uvc-adapter` case for exact matching, transfer-event refusal and capture
reuse gates. Both that case and the existing xHCI host regressions passed in
an x86_64 host executable under Rosetta. The SMC host suite exercises ordinary
reads and the one-shot worker's metadata and queued-fault behavior. The Ubuntu
collector also records keyboard LED, ambient light and charger policy sysfs
properties when available. [Hardware capture tool](../../tools/capture_linux_hardware.py) · [Ubuntu device workflow](../ubuntu-device-agent-setup.md)

## Read-only SDHC volume in QEMU

For an SDHC image with a whole-card exFAT volume, the monitor sequence is
`sdhci attach`, `mount sd0 /sd`, and `cat /sd/<path>`. Detachment requires
`unmount /sd` first, followed by `sdhci detach`. The trial allows one attach
attempt per guest boot. A read failure retires the controller and leaves the
mount available for explicit unmount.

The volume smoke boots Q35 with an empty slot, then runs separate guests for
normal access and an injected Data Timeout. It compares the complete 13,317-byte
file before and after write refusal and computes SHA-256 over the 4 GiB raw
backing image before and after each image-backed run. The timeout is latched
via the QEMU SDHCI Force Event register before the next uncached read. The
test requires that read and a previously readable file to fail, confirms
controller retirement, and verifies unmount and remount refusal. Transcripts
and the hash receipt are written to `build/review/sdhci-volume-smoke/`.
[QEMU SDHCI Force Event implementation](https://github.com/qemu/qemu/blob/v11.1.2/hw/sd/sdhci.c#L1257-L1266)

## Live charger-policy preview in QEMU

Build the ordinary image and the disposable battery kernel, then run the smoke
with QEMU and the ACPICA `iasl` compiler on `PATH`.

```sh
sh tools/macos/build.sh -j6 all acpi-battery-vm-kernel
python3 tools/charger_policy_smoke.py
```

The smoke configures the preview once with `charger-policy 70 80`. It checks
80% hold, 75% hysteresis, and 70% resume from autonomous service receipts. It
then checks AC loss during hold, AC return at 75%, age expiry during a delayed
sample, and stop/restart with a fresh 75% reading. The harness sends no status
queries while the service runs. The simulated SMBus transport counts and
refuses charger-addressed commands and the smoke requires a count of zero
across both service lifetimes. The serial transcript and receipt are written to
`build/review/charger-policy-smoke/`. Physical verification requires an Air with
the accepted opt-in battery runtime.

## Save one USB webcam JPEG

With `srvros.usb-camera=probe`, `camera capture /work/capture.jpg` saves one
frame to an explicitly selected writable exFAT volume. The USB adapter
confirms slot retirement before the monitor opens a filesystem write scope.
The driver accepts one capture attempt per boot.

Build the ISO and host fixtures, then run the smoke with `cjpeg`, `djpeg`,
and QEMU on `PATH`. On Apple Silicon, use the documented Rosetta compiler
wrapper for both host fixtures. [Host test setup](../macos-development.md#focused-storage-host-tests)

```sh
sh tools/macos/build.sh -j6 all
sh tools/macos/build.sh HOST_CC='python3 build/tooling/darwin-host-cc.py' \
  build/tests/xhci-host build/tests/exfat-driver
python3 tools/uvc_capture_smoke.py
```

The smoke generates a 32×24 color-grid JPEG, captures it through the modeled
xHCI controller, compares every byte, reopens an exFAT copy, and decodes it
with `djpeg`. Missing frame completion, a bulk timeout, and failed slot
retirement each leave no capture file. The separate QEMU run verifies that an
absent camera creates no file on a writable USB volume and that the volume
unmounts cleanly. The JPEGs, logs and receipt are written to
`build/review/uvc-capture-smoke/`. Native capture requires a matching device.
[UVC 1.1 transport and MJPEG specifications](https://www.usb.org/document-library/video-class-v11-document-set)

## Read-only ambient light in QEMU

`smc-probe als` queues a read. Use a bare `smc-probe` to check the result.
Successful reads include `alv0_raw_level` and `sampled_us`, the guest's
monotonic time at completion. A rejected or faulted read exposes no ALS
value or timestamp.

```sh
sh tools/macos/build.sh -j6 all smc-als-vm-kernel
python3 tools/smc_als_smoke.py
```

The disposable fixture supplies dark and bright readings of 2 and 180 for
the 6-byte format and 37 and 900 for the 10-byte format. The smoke verifies
the exact values, increasing timestamps, and stable timestamps on repeated
status reads. Bad metadata triggers refusal before any ALV0 value read, then
a later fan sample advances. A held value read reaches the transport deadline
and quarantines the worker. The smoke requires zero SMC WRITE KEY commands.
The ordinary QEMU image also refuses the probe. Logs and the receipt are
written to `build/review/smc-als-smoke/`.

Presenting the four synthetic values uses an alternate kernel built explicitly
for this test. QEMU's built-in Apple SMC lacks the metadata command used by
this service. [QEMU Apple SMC command handling](https://github.com/qemu/qemu/blob/v11.1.2/hw/misc/applesmc.c#L112-L137)

## Reversible keyboard illumination in QEMU

The disposable LKSB kernel requires `srvros.smc=read-only` and an explicit
`srvros.smc-lksb-vm=0` through `4` fixture selector. Run `smc-probe keyboard`
and wait for `smc-probe` to report the metadata result. Then run
`smc-keyboard-trial 60`. A bare `smc-keyboard-trial` reports the trial result.
The ordinary kernel's request path refuses the trial.

```sh
sh tools/macos/build.sh -j6 all smc-lksb-vm-kernel
python3 tools/smc_lksb_smoke.py
```

The smoke verifies two-byte writes of `(60, 77)` and `(40, 77)`, the fixture's
original command. In the lost-acknowledgment case it checks that the model
applied the trial and returned to idle before accepting the restore. A
failed restore locks out further trials and quarantines the worker. Missing
metadata, invalid metadata, an unproven original and an out-of-range request
each produce zero WRITE KEY commands. ALS and fan sampling advance again
after successful restoration. Receipts and transcripts are written to
`build/review/smc-lksb-smoke/`. Physical brightness restoration requires
native hardware evidence.

## Reversible two-fan SMC trial in QEMU

The disposable fan kernel requires `srvros.smc=read-only` and an explicit
`srvros.smc-fan-vm=0` through `4` fixture selector. Use `smc-fan-trial 0 5000`
for the modeled fan 0. Its target argument is a raw `fpe2` word. A bare
`smc-fan-trial` reports the captured settings and whether restoration was
verified. The ordinary kernel refuses the trial.

```sh
sh tools/macos/build.sh -j6 all smc-fan-vm-kernel
python3 tools/smc_fan_smoke.py
```

The smoke checks that fan 0 moves from target 4000 to 5000 and reads back the
expected manual mode before restoring the original target and mode. It covers
both originally automatic and originally manual settings. Fan 1 retains its
mode bit and target 6000. In the lost-acknowledgment case the transport must
return to idle before recovery reads and writes. A failed restore locks out
further trials and quarantines the worker. Bad metadata and a target outside
2000–8000 produce zero WRITE KEY commands. Successful restoration is followed
by new ALS and two-fan readings. Raw transcripts and the receipt are written
to `build/review/smc-fan-smoke/`. Native cooling and firmware fallback remain
hardware acceptance checks.
