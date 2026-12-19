# MacBookAir7,2 sleep and wake audit

The reference 2017 Air runs firmware 489.0.0.0.0. The connected idle
test in [Home](machines/macbookair7-2-current.md#sleep-and-wake-on-air72)
preserves the running kernel. Firmware suspend needs a separate wake path.

## Firmware evidence

The December 19 capture contains FACP, FACS, DSDT, ECDT, eight static
SSDTs and three dynamically loaded processor tables. All ten immutable
DSDT, FACP and static SSDT hashes agree with the Ubuntu lid observation.
Use `iasl -e SSDT[1-8] -d DSDT` on a private copy. Disassemble dynamic
processor tables separately to avoid duplicate namespace definitions.
The local capture stays outside the repository.

| Observed on this Air | Consequence |
| --- | --- |
| SSDT3 Apple SsdtS3 declares types 5 and 5 | The sleep types match the Pro. The control ports differ. |
| FACP legacy and extended FACS pointers both 0x8ad06000 | Resolve both again at boot. Require alignment, ACPI NVS, a mapped 64-byte FACS, clear wake vectors and a free global lock. |
| PM1 events 0x1800, control 0x1804, SCI 9 | The native Pro assembly reads different wake ports. It cannot serve this Air unchanged. |
| GPE0 at 0x1880, 16 status and 16 enable bytes | LID0._PRW returns GPE 0x70 in both OS branches. Its status and enable bits are bit 0 of 0x188e and 0x189e. |
| EC query GPE 0x4e | EC query delivery uses bit 6 of 0x1899. _Q20 and _LID read ELSW. _PSW writes EWLO when ECOK is set. |

The DSDT selects the Darwin path through OSYS 0x2710. _TTS records
SLTP. _PTS touches P80D, P8XH, GN28, GN46 and ECSS. For S3 the
non-Darwin branch also writes EWDK, polls camera DPST and calls CMPE.
_WAK clears ECSS, reads lid and AC state, applies OS-specific GPIO and
camera actions, then calls PNOT and DSPI. One CMPE link-state loop
waits on PSTA with no local retry limit. The inventory never dispatches
these methods. Preserve timeouts and cancellation when rehearsing them
with modeled devices. See the ACPI specification for the
[sleep sequence](https://uefi.org/specs/ACPI/6.6/16_Waking_and_Sleeping.html)
and [firmware control structure](https://uefi.org/specs/ACPI/6.6/05_ACPI_Software_Programming_Model.html).

## Awake inventory

Run `make test-laptop-resources test-air72-power-report air72-home-wifi`.
With the captured files named DSDT.dat, ECDT.dat and FACP.dat run
`build/tests/laptop-resources-host DIRECTORY air72-s3`. This checks
the local capture and altered firmware fields. The separate
`tools/s3_fixture_smoke.py` exercises actual S3 in a disposable Q35 VM.

Stage with `tools/hardware_boot.py stage --air72-s3-preflight --desktop-volume "$SRVROS_USB_UUID"`.
Check both exact-stage EFI paths with `tools/test_intel_gt_early_q35.py --release RELEASE`.
Both Q35 boots must refuse the board, save the refusal and unmount.
Use the [one-shot procedure](ubuntu-device-agent-setup.md#7-test-return-and-collect).
Keep the lid open, AC and USB attached. No input is required in SrvrOS.
Read the resulting log with `tools/air72_power.py --s3-inventory EXIT_LOG`
using Python 3. A context value of zero is a recorded blocker. A one
indicates only that the sampled CPU, root, FACS and low memory checks passed.
The firmware vector and low page remain untouched.

## Awake wake page rehearsal

The read-only run from `89cf688af` found both firmware wake vectors
clear, a free frame at `0x1000` and a usable kernel root. Lid wake and
EC query delivery were disabled. Treat these as observations from that
boot. Repeat the inventory and check the current allocations on every run.

Use `--air72-s3-rehearse` in place of `--air72-s3-preflight` when staging
and `--s3-rehearse` in place of `--s3-inventory` when verifying the exit
log. The same exact-stage Q35 refusal checks and one-shot procedure apply.
The markers are mutually exclusive. Ordinary Home contains neither marker.

With interrupts masked, SrvrOS claims one free frame below 640 KiB and
builds the real-mode wake image. A temporary address space shares the
kernel half and has one supervisor-only, read-only identity mapping.
The CPU switches to that root and reads all 4096 bytes through the
mapping. It executes only higher-half kernel code. After switching back,
SrvrOS drops the mapping and temporary tables, restores and checks the
borrowed bytes, then returns the frame to the allocator for normal free
pattern filling. Success requires the original free and page-table frame
counts, sole kernel root and unchanged 64-byte FACS. The Air rehearsal
leaves the vectors, ACPI registers and RTC alone.

The separate Q35 fixture also rejects a damaged unpublished image and
checks cleanup before requesting guest S3 with a fresh page. The
higher-half return stub records the wake CR3 and reinstates the kernel
CR3 before stack use. The smoke test compares the entered and observed
roots and checks the retained user mapping, interrupts and USB report.

Before any real Air S3 request, verify reversible wake-page placement and
identity mapping, bounded ACPI/EC ownership and lid arming, interrupt
restoration, a clean USB workspace boundary and device quiescence and
resume for xHCI, HDA, Broadwell and BCM4360. Keep this independent of the
Pro8,1 firmware implementation and of the ordinary connected idle path.
