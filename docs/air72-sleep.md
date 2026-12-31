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
| PM1 events 0x1800, control 0x1804, SCI 9 | Use the Air status pair. The Pro uses 0x400 and 0x424. |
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

## Offline sleep method replay

Run `make test-acpi-namespace` and then
`python3 tools/air72_sleep_model.py DIRECTORY` with the private, unmodified
capture. Use files named DSDT, SSDT1 through SSDT8, ECDT and FACP. The
replay checks the complete file set against the reference digest. The
interpreter loads the nine static AML tables, uses ECDT and FACP to
check the EC contract, and initializes the namespace with Darwin
selected. The processor NVS, PCI, GPIO, port 80, EC, graphics and GNVS
values are synthetic. No physical hardware mappings are available.

The four combinations of open/closed lid and attached/detached charger
passed `_TTS(3)`, `_PTS(3)`, `_WAK(3)`, `_TTS(0)`. The transition wrote
EC offset 0x10 first to 3 and then to 0. It updated bit 2 of GPIO bytes
0x9e4 and 0xa74 while preserving adjacent bits and posted 3 and 0 to
port 0x80. The wake method copied the lid state into GNVS and graphics
offset 0x1ac, updated the AC state and returned two zeros. Removing the
first GPIO register caused a refusal during preparation. No wake call
followed the failure. Each process has a six-second deadline.

The replay identifies accesses for the tested OS branch. It cannot
establish the OS selection or the initial values on a native boot.
No native ECSS, GPIO, port 80 or graphics field writes are authorized
by this result.

The lid replay also runs the captured Darwin `_PRW`, `_PSW`, EC
`_Q20` and `_LID` methods for all four lid and AC combinations. Only
the initialized private controller model accepts the exact LID0
switch requests with argument 0 or 1. Check that the synthetic wake
byte changes from `0xa4` to `0xa5` and back, that the query sends one
lid notification and that the lid and graphics fields both match
the modeled lid. The offline replay does not identify a pending
physical EC query or establish S3 wake.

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
The markers are mutually exclusive. Ordinary Home contains no test marker.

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

On the reference Air, release `19d72ac7eb6ee523` passed this step.
The 398-byte image occupied the start of page `0x1000`. Root
`0x205a000` was retired and the kernel resumed on `0x8af32000`.
The machine remained awake throughout.

## Awake ACPI and lid routing check

The separate `--air72-s3-events` image first repeats both earlier
checks. Keep AC and the workspace attached and the lid open. Check
both exact-stage Q35 paths for early board refusal. Only this Air
marker can reach the following steps after the firmware and CPU gates.

1. Match all eight static SSDTs from the local capture. No AML methods
   run. Check the legacy PIC mask and the masked, idle I/O APIC route
   for IRQ 9. Save the fixed enable, all 16 GPE enable bytes and FACS.
   Reject pending enabled GPEs, an already armed lid or EC GPE, an
   occupied controller or a changed baseline.
2. Request ACPI mode via the captured FADT command and poll SCI_EN on
   the PM clock. Keep CPU interrupts and SCI delivery masked. Check
   the controller only while the event enables and routing agree with
   the snapshot. See [ACPI mode entry](https://uefi.org/specs/ACPI/6.6/16_Waking_and_Sleeping.html).
3. Use bounded [EC reads](https://uefi.org/specs/ACPI/6.6/12_Embedded_Controller_Interface_Specification.html)
   of bytes `0x60` and `0x68`. The captured namespace has no `_GLK`.
   Require lid open and AC present. Record EWLO without changing it.
   Set, read back and immediately restore bit 0 of GPE enable byte 14.
   Verify stable EC readings. Never acknowledge a status bit, drain an
   event, write EC RAM, install a wake vector or write PM1 control.
4. Always request legacy mode after an entry attempt, including on
   timeout. If firmware alone enabled the fixed power button and left
   it enabled after exit, restore that exact enable halfword only when
   the control, GPE enables and route already match. Compare the final
   masks, control, route and FACS to their originals.

Use `make test-air72-events test-air72-power-report` for the modeled
controller and strict report checks. Run `build/tests/air72-events-host DIRECTORY`
with the original SSDT1 through SSDT8 files to check table identity and
mutation cases. Check the native exit log with
`python3 tools/air72_power.py --s3-events EXIT_LOG`. The summary alone
cannot establish rollback. The verifier requires both earlier checks
and all three register snapshots in order.

Release `e65f2ee69276e999` passed on the reference Air. The PIC mask was
`0xffff` and the I/O APIC entry was `0x10000` with zero high word.
GPE enable bytes 0 through 7 were clear. Bytes 8 through 16 packed
little-endian were `0x0004004000000000`. The controller reported
an open lid, AC present and EWLO clear. The power button enable
survived ACPI exit and SrvrOS restored its original clear state.
These observations constrain the next check.

## Reversible lid arming while awake

Stage with `--air72-s3-arm`. Keep the lid open, charger and workspace
attached. The boot saves a durable startup report, stops periodic saves,
flushes and unmounts the workspace and checks that USB writes are
revoked. It retains the physical device and xHCI owner. There is no
user input, radio startup, AML execution or sleep request.

The Air repeats the earlier checks and requires the observed rollback
profile. The captured LID0._PSW only changes bit 0 of EC byte `0x68`
when ECOK is set. See the [device wake methods](https://uefi.org/specs/ACPI/6.6/07_Power_and_Performance_Mgmt.html)
and [EC byte protocol](https://uefi.org/specs/ACPI/6.6/12_Embedded_Controller_Interface_Specification.html).
This isolated check exercises the underlying hardware with the EC
transport. It leaves the S3 preparation methods for a later stage.

Each cycle requires an open lid, AC power and the same clear EWLO
baseline. The test sets only EWLO, checks the full byte, briefly
enables GPE `0x70` and verifies both are set with SCI delivery masked.
Cleanup restores the GPE and clears EWLO using a fresh read to preserve
neighboring flags. A dropped clear permits one retry only on a matching
armed value and fails the test even if recovered. A desynchronized
transport stops issuing commands. Such a run cannot establish rollback.
Never count an incomplete cycle as arming evidence.

The same mount generation and USB device must remain parked throughout.
Reopen discards cached block data, verifies a unique volume, parent and
marker, and grants write access before saving the exit log. A replacement
drive with a copied serial cannot resume this session. A failed reopen
leaves the test stopped for a photograph. Check the exit log using
`python3 tools/air72_power.py --s3-arm EXIT_LOG`. Require both cycles,
unchanged event routing and the complete unmount and reopen sequence.
Use `make test-workspace test-air72-events test-air72-power-report`.
Both exact-stage Q35 boots must check the USB lifetime while refusing
the Air hardware path. The separate S3 VM checks the same USB lifetime
after guest wake.

Release `7f1c748014319447` passed on the reference Air. Both cycles
restored the EC and event enables without retry. Workspace generation
1 stayed parked. The same volume reopened and saved the exit log.
Ubuntu returned with the recovery entry intact. USB kept running.

## Awake USB halt and restart

Build with `make air72-home-wifi` and stage using
`tools/hardware_boot.py stage --air72-s3-xhci --desktop-volume "$SRVROS_USB_UUID"`.
Leave the lid open, AC connected and only the direct workspace drive
attached. USB input is unavailable in this automatic test. Photograph
any stop message before restarting. Ubuntu stays the default.

On release `328d7a11eadf2ec8`, the Air stopped after the controller
reported a successful No Op. The screen showed both lid arming cycles
passed, then a USB transaction error on slot 1, DCI 4 (bulk OUT). The
driver quarantined the device and refused the remount. Only the startup
snapshot survived. That release did not record the link state, so the
cause of the transaction error remains unconfirmed.

Release `d9783c31574e21c2` stopped before the baseline read and the
controller halt. Port 13 reported `0x281203`. The port was powered,
connected and enabled in U0 at SuperSpeed. Bits 19 and 21 indicated
warm reset completion and port reset completion. The snapshot cannot
establish when the reset happened.

An already enabled SuperSpeed port can skip the driver's usual reset
and leave those flags set. In the storage-only test, compare the flags
observed at discovery with a fresh sample before addressing the device.
Acknowledge only matching reset completions and verify readback.
The `xhci: workspace-port=` line records both samples. A failed clear,
a changed connection or a later reset prevents reuse of that device.
The driver never clears these flags to admit a mounted or parked drive.
See [xHCI sections 4.19.2 and 5.4.8](https://www.intel.com/content/dam/www/public/us/en/documents/technical-specifications/extensible-host-controler-interface-usb-xhci.pdf).

The revised test configures only direct storage, defers the internal SD reader
and other USB classes, and leaves hub discovery and polling off. This
gives the boot owner a finite set of synchronous transfers to complete.
After unmount and write revocation, it checks for one matching physical
drive, idle endpoints and no competing users. It requires a direct
SuperSpeed drive with 512-byte sectors, as observed on this Air.
It reads sector zero through the physical block driver and stops bulk
OUT, bulk IN and endpoint zero with the Suspend flag. Each command must
complete for the correct slot and leave its endpoint stopped. The port
must enter U3 before a fresh No Op and clearing Run/Stop. See the
[Intel xHCI specification, sections 4.15, 4.23 and 5.4.1.1](https://www.intel.com/content/dam/www/public/us/en/documents/technical-specifications/extensible-host-controler-interface-usb-xhci.pdf).

The driver verifies the halted state before clearing PCI bus mastering.
It reads back the change and repeats both lid cycles with the controller
halted. Before restoring the exact PCI command it rechecks the halt,
slot table, event ring table and U3 state. Following a fresh controller
command completion, the driver requests U0, waits for a new link change
and allows at least 10 ms of recovery. It rings all three endpoint
doorbells, repeats the physical read and compares all 512 bytes in RAM.
The comparison supplements the existing physical parent, volume and
workspace marker checks. No sector contents enter the log.
A failed transfer or mismatch stops the trial with writes disabled.
There is no retry, replacement drive selection or reset on error.

Check the exit log with `python3 tools/air72_power.py --s3-xhci EXIT_LOG`.
Require halt before inventory and restart after the wake checks, before
remount. The two exact-stage Q35 boots exercise restart around Air board
refusal. The separate Q35 suspend fixture now mounts its disposable disk,
persists a checkpoint, revokes writes and halts USB **before** entering
S3. QMP observes suspend and wakes the same kernel. With DMA disabled
the guest restores the PCI address, checks the capabilities and requires
lost register bindings. It rebuilds USB, revalidates the same disk and
replaces the owned checkpoint. The host reads that report and the
unchanged anchor file. This tests guest state loss only.

On release `658dae8cbcfadc4f` the Air recorded `0x281203` at discovery
on port 13 and `0x201203` on port 14. Both read back `0x1203` before
addressing. The workspace device completed all three endpoint stops,
U3 entry and U0 recovery. Both lid cycles restored the original settings
without retries. Sector zero matched, workspace generation 1 reopened
and the saved exit log passed verification in Ubuntu.

## Powered controller state rehearsal

Use `make air72-home-wifi` and
`tools/hardware_boot.py stage --air72-s3-state --desktop-volume "$SRVROS_USB_UUID"`.
Keep the lid open and the charger connected. Use only the direct
workspace drive. Input is unavailable while this automatic test runs.
Photograph any stop message. The previous link test remains available.

This mode checks the reference Air's Intel 9cb1 controller, 16 scratchpads
and four addressed devices. It admits the direct workspace disk, the SD
reader, the internal USB hub and the combined keyboard and trackpad.
Only the disk is configured. No interrupt transfers or hub child
enumeration run. A different device or extra connection prevents the
state test.

The powered controller test follows the speed negotiated at boot. The
storage record is captured before mounting, so the startup log also
identifies the link if a later failure prevents a final report.

| Workspace link | xHCI root ports | Speed ID | Bulk OUT and IN packets |
| --- | --- | --- | --- |
| USB 2 high-speed | 1 or 2 | 3 | 512 bytes |
| USB 3 SuperSpeed | 12 or 13 | 4 | 1024 bytes |

Both paths require the same 13fe:6700 disk and 512-byte logical sectors.
Use the controller's supported protocol map and check the live speed
against the original device record. USB 2 must have completed its own
reset during enumeration. A later reset, disconnect, speed change or
appearance on the other root port blocks reopening. USB 2 uses the same
timed Resume signaling as the internal USB 2 devices. The earlier
`--air72-s3-xhci` link-only trial still requires SuperSpeed.

Stop the disk's three endpoints and the default pipe of each other
device. Verify all four links in U3 and command completion before halt.
With the controller halted, capture the operational and interrupter
registers and request Controller Save State (CSS). Keep the DMA pages
pinned at their original addresses. Disable PCI bus mastering only once
the save has finished. The two lid cycles run in this interval.

Restore PCI bus mastering, verify the retained configuration, reprogram
the saved registers and request Controller Restore State (CRS). Check for
errors and timeouts before rebuilding the empty command ring. Require a
fresh command completion, USB2 resume signaling for at least 20 ms, U0
on all links and a matching physical sector read before reopening.
The procedure follows [xHCI sections 4.15 and 4.23.2](https://www.intel.com/content/dam/www/public/us/en/documents/technical-specifications/extensible-host-controler-interface-usb-xhci.pdf).
The controller remains powered. No S3 request, PCI power transition or
controller reset occurs on the Air.

Release `73a37021490bee03` reached both lid checks, controller restart
and U0 on the workspace. Port 14 reported `PORTSC=0x202e0` during
resume (connection change, Polling). The test stopped before the
physical read. Only the startup log and screen photo were available.

Leave the SD slot empty. If that reader loses its connection on resume,
retire its stopped slot and retain its old DMA pages. Wait up to 2,000
samples for a new SuperSpeed link with at least 100 ms of stable U0.
Drain events before allocating fresh contexts, even if the controller
reuses the same slot number. Compare the full device and first configuration
descriptors. Leave the reader unconfigured. A missing reader, changed
descriptors or fault on another port blocks the workspace restart.
`xhci-reader: port=14 readdressed=1` records this path. A normal resume
reports `readdressed=0`.

Run `python3 tools/air72_power.py --s3-state EXIT_LOG` for hardware
evidence. Require four root links, six endpoint stops, save, restore,
command ring restart and all previous link and lid checks in order.
[QEMU's xHCI model](https://github.com/qemu/qemu/blob/master/hw/usb/hcd-xhci.c)
reports a save/restore error for CRS. The Q35 test exercises the
powered restart after CSS, explicitly records `restored=0` and cannot
qualify as Air evidence. The host model tests CRS and error handling.

Release `d0c7d88b1bdb091a` passed on the reference Air. The SD reader
reported `readdressed=0`. The disconnect branch still has host model
coverage only. The previous failure remains recorded above.

## Parked interrupt and timer rehearsal

Release `4ac398324bd946e6` failed before timer checks. The workspace
drive appeared on port 2 and the SuperSpeed-only test stopped after
unmount. That release printed a default zero for PORTSC before computing
the register offset. It did not establish the drive's negotiated speed.
Ubuntu saw the same drive at SuperSpeed on return.

New images staged with `--air72-s3-state` also check interrupt recovery.
Keep AC and the direct workspace USB attached, leave the SD slot empty
and keep the lid open. Use `python3 tools/air72_power.py --s3-irq EXIT_LOG`
to require the new evidence. The `xhci-media` line must match the
checked port, speed and bulk packet sizes before the first mount.
The previous controller-only report remains verifiable with `--s3-state`.

After two successful lid cycles and ACPI rollback, the Air samples
OSYS, P80D, LIDS, PWRS and TCNT only if the reference GNVS fields
are in mapped ACPI NVS. CLID also requires the graphics address to
match the saved Air address, the PCI register and the GNVS pointer.
An unavailable region is recorded separately from a value of zero.
The sample is read-only and does not evaluate AML.

While the USB controller remains halted and its DMA disabled, park
the scheduler and capture CPU0 routing and debug state. Require a
masked legacy PIC and a calibrated periodic timer. Mask the local APIC
timer, clear the initial count and check the current count. Reuse the
wake path for PIC, local APIC, debug state and timer restoration. Require
at least two delivered ticks to rule out a single pending interrupt.
Release the scheduler before USB restart. If recovery fails after touching
the timer, halt with the workspace unmounted. Photograph the screen.
Q35 exercises the same callback before S3 and checks timer delivery again after firmware wake. The two exact
image VM boots still refuse Air-specific operations on the wrong board.

Release `d75295cfa9d70e1e` passed the parked timer and interrupt
checks on the Air. The timer delivered three ticks. Both arming cycles,
the controller and the workspace recovered on port 13 at SuperSpeed.
OSYS and PWRS were zero and LIDS was one. The model selects Darwin
during namespace initialization. A zero in the uninitialized native
field does not establish that firmware branch.

## Reversible firmware wake address

The `--air72-s3-state` image adds a second wake page rehearsal.
Keep the same charger, direct workspace and open lid setup with the
SD slot empty. The test temporarily changes the 32-bit waking vector
in ACPI NVS RAM. It leaves the extended vector, global lock and sleep
control register untouched. It does not flash firmware or request S3.

The original unpublished page check still runs first. In ACPI mode
check that ECSS at EC byte 0x10 is zero before and after both lid
arming cycles. Restore ACPI state and sample GPIO bytes 0x9e4 and
0xa74 only with the expected LPC GPIO base and decode enabled. Check
the graphics address against GNVS and the reference NVS range. The
DSDT defines ASLS at +0xbc **relative to IGDP at 0x40**. The correct
PCI address is 0xfc. Disregard the previous unavailable CLID result.

With USB halted, interrupts masked and one kernel root, check the
FACS mapping for supervisor write access. Rebuild the private page
and verify the image before publishing. Compare and exchange only a
zero vector. Read back the full FACS and the live page, check PM1
control and withdraw only the exact vector published. Check every
original FACS byte before freeing the page. If ownership is lost,
retain the page and halt with the workspace unmounted. Photograph
the message before restarting. On success, continue to the timer
and USB checks. The Q35 fixture repeats this sequence before its
independent S3 test. See [ACPI 5.2.10](https://uefi.org/specs/ACPI/6.6/05_ACPI_Software_Programming_Model.html#firmware-acpi-control-structure-facs).

Run `make test-s3-vector test-air72-events test-air72-power-report`.
Verify the saved report with `python3 tools/air72_power.py --s3-vector EXIT_LOG`.
Missing GPIO decode or graphics mapping is reported separately from
vector success. For stable GPIO samples, run
`python3 tools/air72_sleep_model.py DIRECTORY --vector-log EXIT_LOG`.
Only the two sampled pad bytes initialize the offline GPIO model.
It verifies the initialization writes separately, including the
Darwin GN46 update before sleep preparation. All other regions remain
synthetic. This profile makes no ECSS, GPIO or graphics writes.

Release `fd0f2a44705e72c2` stopped at ECSS 5 before either lid cycle.
The unread second byte was printed as 255. The old verifier attributed
the missing lid cycles to USB. Both controller checkpoints, four resumed
links, the matched physical sector and the reopened workspace were
present. This was the first physical high-speed USB 2 recovery on port
2. ACPI rollback completed. No waking vector was published.

## EC startup before lid arming

The captured Air EC device declares an eight-bit ECSS field at offset
0x10. When the EC region connects, `_REG(3,1)` assigns zero before
reading lid and charger state. Disconnect leaves ECSS alone. Waiting for
a zero before establishing that awake state can block startup. Verify
the initial write and three reads in the offline replay, including a
run seeded with 5. Keep those accesses separate from `_PTS` and `_WAK`.

The separate `--air72-s3-connect` image performs only this ECSS startup
assignment. Ordinary Home and `--air72-s3-state` do not use the new
write path. The test requires the audited board and firmware, USB
halt, masked interrupts, the measured ACPI route and enables, AC,
an open lid and a disarmed wake byte. Two matching ECSS reads must
surround a fresh lid and wake check. A zero needs no write. A stable
5 permits one zero write with a bounded completion wait. No other
initial value is accepted. Never replay 5 or retry a failed transaction.
Check zero, lid, AC, wake byte and routing again before arming. Verify
ECSS is still zero on both sides of the two lid cycles.

Stage with `python3 tools/hardware_boot.py stage --air72-s3-connect --desktop-volume "$SRVROS_USB_UUID"`.
Use the same exact-stage checks and open-lid setup. The test leaves
ECSS awake and makes no GPIO or graphics writes or system sleep request.
Run `python3 tools/air72_power.py --s3-connect EXIT_LOG` to check the
complete report. Use the offline replay above for stable GPIO samples.
It seeds the EC model with the observed initial byte. An accepted
report establishes this field transition only. Native execution of
the remaining EC region effects and the sleep methods is separate.

## Controller reset rehearsal

The Air verified the awake ECSS transition from 5 to 0, both lid wake
cycles, temporary FACS publication and withdrawal, three timer ticks and
USB 2 workspace recovery on port 2 with the saved controller state.

Use the separate `--air72-s3-reset` image to exercise the alternative
without requesting sleep. Leave the lid open, AC attached, the SD slot
empty and only the direct workspace drive connected. This is an isolated
one-shot boot with no Home, radio, input or hot-plug worker.

After the workspace is unmounted, the driver reads the disk serial into
memory, stops the endpoints, suspends the links, halts the controller,
saves state and disables PCI bus mastering. After the firmware rehearsal,
it issues HCRST in place of CRS and allocates a fresh device table,
scratchpads, rings and contexts. The previous DMA pages stay allocated
until reboot. Verify that the halted controller has cleared its old
addresses before restoring bus mastering. Enable table fetches before
writing the new event table address. The first Q35 attempt with DMA
disabled during that write failed at the ring check. See sections 4.2 and 5.4.1 of the
[xHCI specification](https://www.intel.com/content/dam/www/public/us/en/documents/technical-specifications/extensible-host-controler-interface-usb-xhci.pdf).

Each active port must match its prior device, speed and configuration.
The workspace-only Air reset leaves the unconfigured internal SD
reader unassigned in the new controller generation. The
serial stays out of the logs. Only the workspace gets bulk endpoints.
The new transport must match capacity, sector size and the first sector
before taking over the read-only block device. The workspace then runs
its normal reopen checks. A failed USB test halts with writes disabled.
Photograph the screen before a manual restart. Verify the saved exit log
with `tools/air72_power.py --s3-reset`. This exercises controller reset
while powered. Actual power loss and live Home recovery remain untested.

Release `31bca1a1b569dc84` passed the awake controller reset on the
reference Air. All four root devices returned and the port 2 high-speed
workspace matched its serial, descriptors, geometry and sector. The
timer delivered three ticks. The workspace reopened and Ubuntu recovered.

## Attended lid signal

Use `--air72-s3-lid` on the reference Air with AC and the direct
workspace attached, empty SD slot and no other USB device. Wait for
**CLOSE THE LID NOW**, close it once, count to five and reopen it.
Leave it open for the automatic return. The machine stays awake. If
the prompt times out, leave the lid open. Photograph a stop message
before manually restarting.

The trial performs the two open-lid arm cycles first. It then samples
the EC every 20 ms with a limit of 2,250 close and 1,500 reopen
samples. It requires five consecutive observations of each state. It
checks AC, idle ECSS and clear GPE status before arming EWLO and
GPE 0x70 with the lid closed. The EC query route stays disabled. A
fresh GPE status bit must be present after opening. A bit already set
on a closed sample cannot qualify. The trial disarms the GPE before
restoring EWLO, checks the original enable bytes and leaves status
bits untouched. It preserves the USB recovery path on a missed signal.

The early assembly sampler uses the same PM1 and lid status reads
for the awake observation and the wake entry. Q35 reads PM1 at
0x600 without a lid port. The Pro keeps 0x400 and 0x424. Only the
Air observation uses 0x1800 and 0x188e. The physical Air remains
excluded from the instruction that requests sleep.

Run `make test-air72-events test-air72-power-report`. Check the
saved exit log with `python3 tools/air72_power.py --s3-lid EXIT_LOG`.
A positive result establishes an awake signal on this unit. Only a
later wake through the installed vector can establish resume from S3.

## Awake lid route survey

Release `62c108b99ceeb5ab` detected the close and reopen at samples
203 and 276. It armed the lid while closed, disarmed and restored the
original enables. Both packed samples read `0x8001`. PM1 WAK_STS was
already set and GPE 0x70 stayed clear at those samples. The Air's DSDT
handles awake notifications through EC query `_Q20` and `ELSW` on the
EC path (GPE 0x4e). The lid's `_PRW` names GPE 0x70 and `_PSW` controls
EWLO. The [ACPI wake description](https://uefi.org/specs/ACPI/6.6/07_Power_and_Performance_Mgmt.html)
does not guarantee that an awake lid opening exercises the sleep route.

Use `--air72-s3-route` with the same setup and prompt as the attended
test. Keep the lid open after the single five-second close. This image
stays awake and records PM1, both banks of GPE status and the EC SCI
flag before prompting, after closing, after arming, on stable reopen
and after 25 more 20 ms intervals. It leaves the query pending and
does not clear event status. The five samples print after disarming.
An EC flag alone does not identify the event that raised it.

Run `python3 tools/air72_power.py --s3-route EXIT_LOG`. The survey
requires all five consistent samples, the closed-lid arm, stable reopen,
rollback and verified USB recovery. Read `lid_signal` for a fresh GPE
at reopen and `lid_route.late` for one first seen at the settled sample.
Both can be false in a valid survey. Older reports include
`reader_retrained` for a delayed internal reader. The strict `--s3-lid` verifier
rejects survey logs. Neither profile requests S3.

Release `c115a6bd6c12b0ac` captured all five phases. The EC SCI flag
rose when the lid closed and remained set. The lid status bit in GPE
0x70 stayed clear, including the settled sample. PM1 remained `0x8001`.
The photo shows ACPI and timer restoration. Neither boot got as far
as writing the exit log.

Enlarging both post-reset photos corrected the port 14 reading to
`0x2002e0` (PRC, powered, Polling, disconnected). The earlier
`0x202e0` (CSC) case uses a different bit. The workspace was on USB 2
port 2 on the first boot and USB 3 port 13 on the second.

The previous controller rebuild polled the unconfigured reader up to
2,000 times when no reset had been attempted and the link stayed at
`0x2002e0`. Historical reports distinguish a successful retry
(`reader_retrained`) from a disconnected device (`reader_offline`).

Release `2cfb4f48a7a7735f` completed this survey on the Air. The
five samples kept PM1 at `0x8001` with unchanged GPE status. SCI_EVT
went from zero to one at close. The embedded controller query was
left pending. Neither reopen sample showed GPE 0x70. The timer and
USB returned, including the reader without a retry. All four devices
were addressed and the port 13 SuperSpeed workspace reopened.

## Isolated wake sources while awake

Use the separate `--air72-s3-wake` profile. Leave the lid open, AC
attached and SD slot empty with only the direct workspace drive
connected. No button press or other input is needed. This test runs
with the workspace unmounted and USB halted. It does not request S3.

The second arm cycle checks the known Air enable mask, masked SCI
delivery, power button enable, open lid, AC, idle ECSS and EWLO.
With no enabled event pending, temporarily mask GPE 0x66 and 0x72.
Only the exact observed PM1 value `0x8001` and a clear lid status
byte permit a single write of `0x8000` to PM1_STS. This consumes
the old WAK_STS indication. It cannot be restored. A baseline of
`0x0001` skips that write. Never echo a status word, clear a button
event, acknowledge GPE status, consume an EC query or set SLP_EN.
See the [ACPI PM1 Status Register](https://uefi.org/specs/ACPI/6.6/04_ACPI_Hardware_Specification.html).

Require `0x0001` immediately after acknowledgment. Enable only GPE
0x70 alongside the fixed power button. Check 25 samples at 10 ms
intervals. A pending event, lost controller communication, enable
drift or changed lid or AC state fails the check. Disarm the lid
and restore the two masked enables on every exit from the window.
Verify the original routing and EWLO, ACPI mode return, vector
withdrawal, timer restart, USB rebuild and disk identity separately.

If a timed check fails, capture the first failing observation before
rollback. Look for `air72-source-stop` above `air72-sources`. The sample
number is one-based. For example, 14 completed samples mean the next
check stopped at 15. The reason identifies the clock, interrupt route,
enable, control, fixed events, combined PM1 and lid status, EC status,
EC read or lid and AC bits. For an enable mismatch or pending GPE,
the high byte gives the byte index and the low byte gives the observed
enable or pending mask. An EC read error of zero can mean that the
transport completed but the result was unusable. Never retry the
transaction or discard a pending event to qualify a sample.

Before the ACPI check and after the timer returns, read each enumerated
PCI function's ID and command register while xHCI remains halted.
Match unique addresses and stable identities and command words to
the boot inventory. Verify that the USB controller still has memory
decode and bus mastering is disabled. Other functions with bus
mastering enabled are reported for device-specific follow-up. The
command bit alone does not establish whether DMA is active or drained.

Run `make test-air72-events test-air72-power-report` and verify
`python3 tools/air72_power.py --s3-wake EXIT_LOG`. The host tests
cover all 65,536 starting PM1 words. The Q35 suspend fixture checks
a clear baseline before entering S3 and requires a fresh early wake
flag in both serial output and the reopened workspace report. Only
the guest enters S3. A passing awake run on the Air establishes a
clean starting state. It cannot establish that either wake source
will work through platform sleep.

Release `a4f383b314e838b7` reached all 25 awake samples on the Air.
The photo shows PM1 changing from `0x8001` to `0x0001`, successful
rollback, three timer ticks and a PCI count of 26. USB recovery
stopped at port 14 after one software reset. The final `0x2202e0`
has both PRC and CSC set. The disk was on port 13 at SuperSpeed.
The failure path suppresses disk register reads during the reset, so
the printed zero gives no information about that link. Only a boot
log survived. The trial remains incomplete.

### Workspace-only recovery with an unassigned SD reader

Keep the SD slot empty. Require all four original devices before the
halt. After HCRST clears every slot, leave the old Apple 05ac:8406
reader on port 14 without a new slot. Its old allocation stays pinned.
Skip port writes and enumeration even if the link returns. Check for
overcurrent, reset in progress, configuration errors and invalid
speed or enable bits. Continue to require the original hub, keyboard
and trackpad device, and workspace on their original links. Repeat
the topology checks after the read-only sector transfer.

Look for exactly one `xhci: isolated-reader` row after the PCI inventory
with `attempts=0 slot=0`, followed by `devices=3` and `resumed=3`.
The report must have `reader_isolated`, a valid `reader_portsc` and
verified workspace reopening. A connected port in that row does
not establish the reader's identity after reset. This diagnostic
policy does not apply to normal hotplug, live controller state
restore or Q35.

Release `d3e511adf3ee05cc` completed the awake run on the Air. The
reader reported `0x201203`, no reset attempts and no new slot. The
workspace on SuperSpeed port 13 reopened with the original identity,
geometry and first sector. PM1 went from `0x8001` to 1 and stayed
there across 25 samples. The timer delivered three ticks. All 26 PCI
command words matched before and after. Both snapshots and Ubuntu
recovery were verified.

## Awake PCIe pause and restore

Use `--air72-s3-peers` only for an unattended awake boot with the
lid open, AC connected, the SD slot empty and the direct workspace
drive as the only external device. This separate profile adds a PCIe
check around the wake-source rehearsal. The workspace must be
unmounted and xHCI halted. Home and the Wi-Fi driver stay detached.

| PCI function | Device | Command before | During | After |
| --- | --- | --- | --- | --- |
| 02:00.0 | FaceTime camera | 6 | 2 | 6 |
| 03:00.0 | BCM4360 | 6 | 2 | 6 |
| 04:00.0 | Samsung SSD | 6 | 6 | 6 |
| 07:00.0 | Thunderbolt NHI | 7 | 3 | 7 |

Check the function, subsystem, class, revision, BARs, PCIe capability
chain, command and Device Status before the first write. Only the
three listed changes use 16-bit Command writes. Wait up to 1,000
ten-microsecond intervals per changed endpoint for Transactions
Pending to clear. Check all four again after the writes, immediately
before publishing the wake vector, while it is live and after timer
delivery. Reverse every attempted change, including
one with an uncertain readback. Avoid writes to changed identities or
unexpected command words. If a command cannot be restored, halt with
the workspace parked. Photograph the screen before restarting.

Run `make test-air72-peers test-air72-events test-air72-power-report`
and `python3 tools/air72_power.py --s3-joined EXIT_LOG`. Require the
acquisition and restoration records around the awake test, both
inventories, the reader isolation record and verified disk recovery.
A failed initial check skips the wake-source work. A saved log alone
does not indicate success.

The [Linux PCI core](https://github.com/torvalds/linux/blob/master/drivers/pci/pci.c)
also checks the PCIe Transactions Pending bit. A clear sample does
not prove that posted writes reached memory or that a device will
survive power loss. This test never changes the SSD or bridge
commands and cannot replace driver suspend callbacks in Home.

Release `f4220e3259697d09` reached the PCIe rollback on the Air. The
photograph shows three timer ticks, `held=1 checked=3 restored=1`,
and 26 PCI functions. Only the startup snapshot survived. USB stopped
at `reset-reader-status` with the workspace on high-speed port 2. That
check also tested the disk and its software record. The printed zero
was a placeholder while the controller was being rebuilt. The cause
cannot be identified from that message.

### Paired USB recovery checks

In the workspace-only Air controller rebuild, leave port 14 without a
slot and sample it alongside the original disk. Require five consecutive
identical valid reader samples after addressing and again after the
sector read. Allow up to 250 waits of eight microframes at each check.
If poll 251 still shows a powered, connected SuperSpeed reader in port
reset with the port disabled and no faults, allow up to 750 more waits.
The `training` field records that poll's PORTSC. A successful extended
check takes 256 to 1,001 polls. A persistent reset still fails.
The disk must remain enabled, powered, in U0 and at its original speed
on every sample. Reject disk link changes, a reader reset by software,
overcurrent, configuration faults, a different connected speed or a
stalled clock. Only the unassigned reader may settle. The test issues
no reader writes. The original serial, descriptor, media and topology
checks still apply.

For `--s3-peers`, require two ordered `xhci: resume-links` records
with phases `address` and `read`. Each identifies the disk port, speed
and live PORTSC as well as the first and last reader PORTSC, reset
attempts, poll count and stable sample count. The address sample must
agree with the isolated-reader row. If the test stops, capture these
lines and the specific failure below them. `disk_portsc=unavailable`
means the generic failure handler skipped MMIO. No sleep is requested.

Release `52ddb18911dd821f` passed both checks on USB 3 port 13.
The disk reported `0x1203` and the reader `0x2202e0` for the first
five samples of each check. The original workspace reopened and saved
its exit log. The earlier USB 2 stop remains unexplained.

### Verify the wake vector while sources are armed

The first combined trial, release `f1506c64f39803a9`, saved its startup
on USB 3 port 13. It left no exit log. The last successful operation
after the startup snapshot is unknown.

The revised `--air72-s3-peers` trial runs with the lid open, AC attached,
an empty SD slot and only the direct workspace connected. Keep the
computer awake throughout. Before unmounting, load a private namespace
with normal interrupts enabled and no live AML callbacks. Check the
pinned tables and mapped NVS. Run PINI and use OSDW to confirm Darwin
on the private copy. Require S3 types 5/5, lid GPE 0x70 and XHC1 GPE
0x6d. Close the interpreter and check the physical OSYS bytes against
their original values. A refusal skips arming and USB shutdown.

Release `fb0dc43809fd6f07` reached private policy cleanup and then
refused before USB shutdown. The old trace required a writable,
disabled RTC alarm. It logged neither the physical OSYS comparison
nor the alarm admission result. The disabled alarm reported by Ubuntu
changed across the reboot even though SrvrOS never wrote a checkpoint.

The Air trial now uses only the console and in-memory kernel log for
progress. Require the original physical OSYS bytes and zero fixed
enables before USB shutdown. The durable startup snapshot records
both checks. On refusal, read the policy and console rows from that
snapshot. The trial leaves the RTC alarm alone. If the drive cannot
reopen, photograph the last step and the error line before restarting.

| Step | Operation starting |
| --- | --- |
| 1 | Stop USB after revoking workspace writes |
| 2 | Check memory and PCI ownership |
| 3 | Prepare isolated wake sources |
| 4 | Park the scheduler and pause the periodic LAPIC timer |
| 5 | Check and publish the temporary wake vector |
| 6 | Restore wake sources after checking vector withdrawal |
| 7 | Restart and check the timer |
| 8 | Rebuild USB after PCI rollback |
| 9 | Finish recording the USB outage and reopen the workspace |

Only park the scheduler after 25 stable samples in the second arm cycle.
Recheck isolated enables, routing, PM1 status, EC status, timer and
PCI devices before and during publication. No EC commands or PM writes
occur with a live vector. Retire the low page and
verify the original FACS. Restore wake sources and leave ACPI mode
before accepting timer interrupts. Keep USB halted until PCIe rollback.

Use `python3 tools/air72_power.py --s3-prepared EXIT_LOG` to require
the private policy, nine ordered console steps, four PCIe checks
through publication and a fifth after timer delivery. Compare the plan
with the saved startup. A skipped step fails validation even when the
workspace can reopen and record the failure. Older logs use
`--s3-joined` for the combined interval or `--s3-peers` for sequential
checks. None of these trials requests S3.

Run `make test-air72-trace test-air72-events test-air72-power-report`
and `python3 tools/air72_sleep_model.py TABLE_DIRECTORY` with the local
ACPI capture. In the five XHC1 replays the two port 14 Polling values
(`0x202e0` and `0x2202e0`) exhaust the model's access budget in _PS0.
Only the `0x2a0` case issues the modeled warm reset at port 14.
Keep the empty internal reader unassigned. Do not invoke XHC1 _PS3
or _PS0 on the Air in this test.

Release `674f86f2e3f829c5` completed the armed interval on this Air.
The live and withdrawn vector checks, all five PCIe checks, all 26 PCI
command words, three timer ticks and the original workspace sector
verified. USB 3 port 13 stayed ready at 0x1203. Port 14 stayed in
Polling at 0x2202e0 and remained unassigned. The workspace reopened.

### Private firmware transition in the native kernel

The peers trial runs the reference DSDT and eight static SSDTs before
parking USB. The kernel uses a one-shot uACPI namespace with interrupts
enabled. It copies the board's GNVS, processor NVS, graphics lid field,
SMBus BAR and two GPIO bytes. The embedded controller model starts with
an open lid, AC attached, ECSS 5 and EWLO clear. Other bits of the wake
byte carry a test pattern. The interpreter has no physical I/O path.
It skips global namespace initialization and device power methods.
Physical EC and GPE checks still run in the subsequent awake interval.

1. Select Darwin with PINI and verify OSDW, S3 and both wake packages.
2. Install the private EC handler. Require the registration sequence to
   clear ECSS and copy lid and AC state. Run `_TTS(3)` and lid `_PSW(1)`.
3. Execute `_PTS(3)` with a running timer. Require its 100 ms delay,
   port 80 value 3, both GPIO updates and ECSS 3.
4. Execute `_WAK(3)` directly in the private image. Check both return
   values, ECSS 0, port 80 value 0, GPIO, power and lid fields. Disarm
   the lid with `_PSW(0)`, run `_TTS(0)` and remove the EC handler.
5. Require 13 EC operations, ten port operations and 28 private memory
   byte stores. Close the namespace and compare physical OSYS, P80D,
   LIDS, PWRS, graphics CLID and both GPIO bytes with the originals.
   A refusal keeps the workspace online and saves the reason.

For Linux host replay, build `make acpi-namespace build/tests/air72-aml-host`
and run `python3 tools/air72_sleep_model.py TABLE_DIRECTORY --kernel-replay`.
The script checks the capture digest before running the kernel adapter
against synthetic regions, including a missing graphics mapping and a
skipped delay. Keep the capture outside the repository. On hardware,
use `python3 tools/air72_power.py --s3-methods EXIT_LOG` and compare the
method timing and preparation rows with the matching startup snapshot.
This checks interpreter behavior while awake. No S3 request is issued.

Air release `44f6a08a1b1a28ae` verified the native interpreter sequence.
The measured _PTS interval was 120750 us. Physical OSYS, GPIO, NVS and
graphics CLID remained unchanged. The live EC connection then moved
ECSS from 5 to 0 and the nine-step peers rehearsal passed.

### Reversible controller preparation while awake

Only `--air72-s3-controller` stages `Air72-S3.controller`. It selects
the storage-only boot with the same private AML and hardware checks
as the peers trial. Keep AC connected, the lid open, the SD slot empty
and only the direct workspace drive attached. Do not press any buttons.
The machine remains awake. A failed rollback may leave the controller
or GPIO setting changed and require a manual power cycle. Photograph
the error and the last checkpoint before restarting.

The captured Darwin _PTS and _WAK methods agree on GN28 clear and GN46
set. With GPIOBASE 0x800, the second configuration register for pad 46
is at 0xa74. Bit 2 disables input sensing. See the
[Linux pin controller](https://github.com/torvalds/linux/blob/master/drivers/pinctrl/intel/pinctrl-lynxpoint.c#L160-L175)
and [coreboot GPIO layout](https://github.com/coreboot/coreboot/blob/main/src/southbridge/intel/lynxpoint/lp_gpio.h#L17-L49).
The trial changes only that bit. It never changes direction, drives
the output, writes port 80 or sends a PM1 sleep request.

After 25 paired samples on the second lid arm, the driver checks the
LPC identity, GPIO decode, both zero pad bytes, ECSS 0, lid, AC and
wake sources. It sets GN46, waits at least 100 ms using the running
reference clock, and checks those conditions again. A dedicated EC
transaction sets ECSS to 3. The driver reads 3 before parking the
timer and again after vector withdrawal. There are no EC commands
inside the vector callback. Cleanup writes zero only after a fresh
read of 3. A verified dropped clear permits one retry and still fails
the trial. Never retry a desynchronized transaction or overwrite a
foreign state. Clear GN46 only if its byte still matches the value
written. Unconfirmed restoration blocks interrupt and USB handback.

Use `make test-air72-events` for fault injection. After a physical run
use `python3 tools/air72_power.py --s3-controller EXIT_LOG`. Both records
must bracket the live vector, follow the first lid cycle and precede
source rollback. Require verified ECSS 3 on both sides, final zero,
verified GPIO restoration, no retry and the full peers result. The
older `--s3-methods` profile refuses the new controller records.

Release `4fd47057e8b4f2c6` completed the physical controller trial
awake. After 100048 us the Air read ECSS 3 on both sides of the
published interval. The controller cleared on the first attempt and
both pad bytes matched. The timer delivered interrupts and USB reopened
with the original sector on port 13.

### Executing the 64-bit wake return while awake

The storage-only `--air72-s3-return` profile adds one controlled
transfer while the vector is live at step 5. Keep AC and only the
direct workspace USB attached. Empty the SD slot, leave the lid open
and avoid all input. Photograph the last checkpoint and error after a
60-second stop. A CPU fault or failed rollback can require a manual
power cycle. The Air never writes the PM1 sleep command in this trial.

The wake page remains absent from the normal kernel address space.
The test saves the live stack, descriptor tables, CR3 and CR4, selects
the private page tables and jumps to the final indirect branch of
the copied page. The normal resume code records the incoming CR3,
restores the kernel page tables, samples PM1 and lid status and returns
to the saved stack. Require the expected private CR3, original PAT,
unchanged image, kernel root and isolated wake sources. This exercises
the high memory handback described in the
[Linux x86 wake implementation](https://github.com/torvalds/linux/blob/v6.18/arch/x86/kernel/acpi/wakeup_64.S#L17-L44).
It skips firmware entry, 16-bit and 32-bit startup, segment reload,
POST, RTC and actual power loss. In Q35, run the same dispatch before
a separate firmware S3 transition.

With bus mastering paused for the three peers, snapshot commands and
bridge routing. Compare all 26 enumerated identities, headers and BAR
sets and all 11 bridge bus and address windows. Exclude the changing
secondary status halfword. Recheck around the transfer, before interrupt
delivery and before returning DMA permissions. A detected mismatch
blocks handback even if a later sample matches. Do not program replacement
BARs or bridge windows. A stable result establishes continuity only for
the awake interval.

Run `make test-air72-peers test-air72-power-report` and
`python3 tools/s3_fixture_smoke.py` with the rebuilt generic kernel.
On return use `python3 tools/air72_power.py --s3-return EXIT_LOG`.
Require exactly one dispatch between step 5 and the vector result,
one resource check at step 7, the previous controller checks and all
nine steps. The controller-only verifier rejects the newer trace.

Release `a6e9f79c9109f90a` executed the 64-bit branch on the reference
Air while awake. The observed CR3 matched 0x205a000 and the kernel
returned to 0x8af32000. All 26 commands, BAR sets and 11 bridge
windows matched. The timer restarted and USB 3 port 13 reopened with
the same sector. The system did not sleep.

## First physical S3 entry and CPU wake

Use `--air72-s3-entry` only for an attended storage-only boot on this
Air. The kernel attempts actual S3 and requests reset after wake. Home cannot
continue in this profile. Save work first. Keep AC and the direct
workspace USB attached, the SD slot empty, all other peripherals
disconnected and the lid open. A failed entry or return may require
a manual power cycle.

1. Watch for the physical S3 message and one long keyboard light pulse.
   The trial checks LKSB metadata and sets the write-only light off
   before and after the pulse. It cannot restore an unknown brightness.
2. Once the screen goes dark after that prompt, wait 15 seconds. If it
   stays dark, tap power once briefly. Skip the tap if the wake pattern
   or reboot has already started.
3. Revisions 4 through 21 send **two groups** of short keyboard flashes. Each ends
   with a long light. Report the two short counts in order, whether a tap
   was needed and whether the machine restarted by itself. Report any
   partial pattern separately. The display may stay black during wake.
4. Photograph a visible stop. If still dark 60 seconds after the tap,
   hold power to turn off, then start Ubuntu. Sign in for collection.

The first pilot (`54f9b68982bf6f8d`) used a short-only signal for
return. It saved a valid startup log. The black screen and report
of blinking were inconclusive. The revision 2 startup marker identifies
the new signal protocol. An older receipt remains readable.

Revision 2 selects a free page at or above 0x10000 and below 0xa0000.
It checks the mapping and allocates that exact candidate for rehearsal
and entry. The Q35 private-root test checks for the same placement and
reuse. This avoids a [low memory firmware risk documented by Linux](https://github.com/torvalds/linux/blob/v6.18/arch/x86/kernel/setup.c#L705-L714).
We have no evidence of corruption at 0x1000 on this Air. The earlier
awake checks and the separate Pro8,1 native path retain their placement.

The guest checks the Air table set, RAM-only startup, PM timer, FADT
reset register and light before saving the startup snapshot. It parks
the disk, halts USB and repeats the controller, source, vector and
copied return checks above. Step 5 is the last visible checkpoint
before a sleep request. While the vector remains published, the Air
checks the PCI resources again and requires PM1 status 1 and no lid
event. It programs the two Air sleep writes in the order used by
[ACPICA legacy sleep](https://github.com/torvalds/linux/blob/v6.18/drivers/acpi/acpica/hwsleep.c).
The first selects type 5. Check status again before the shared assembly
saves the CPU context, flushes caches and asserts SLP_EN once. If
execution continues in place, keep the page and vector installed
and halt. Do not retry a possibly delayed request.

A firmware return through the low page restores the kernel root and
stack. The early assembly samples PM1 and lid status. The terminal
profile keeps normal interrupt handlers offline, leaves storage unmounted
and never draws
to the display after requesting sleep. Revisions 6 through 21 can recover the
integrated USB controller register window after wake. No RTC alarm is used.

### Revision 2 hardware result

Release `cceb17adcd709dbf` saved the revision 2 startup marker. The
operator tapped power after the screen stayed dark and observed three
short flashes followed by the long end marker. This required the private
and kernel page table roots, PAT, FACS withdrawal, WAK_STS, power button
status and a clear lid bit. Two short flashes would have indicated an
ambiguous wake source, one a partial return. The trial ignored the EC
cleanup result. Its warm reset path did not bring Ubuntu back. The
operator restarted manually after about one minute. That observation
does not establish where reset stopped.

### Revision 3 wake cleanup and reset

Keep the same power-button test and check the revision before interpreting
a count. After verified button wake, recheck the FACS and low image,
reload the TSS, check the selector and retire the temporary mapping.
Drop the owned lid enable before clearing ECSS and EWLO. Check the
LPC GPIO decode before touching GN46 and accept an already cleared
pad. Only the expected byte value 4 permits writing zero.

Use the saved runtime GPE enables for 0x66 and 0x72. Check for
foreign enables and pending events before enabling either source.
Acknowledge only the observed wake and button flags still present,
preserving other fixed events and all GPE status. This follows the
[ACPICA legacy wake path](https://github.com/torvalds/linux/blob/v6.18/drivers/acpi/acpica/hwsleep.c#L241-L283)
for the owned events. This limited controller cleanup does not execute
the full firmware wake method. Compare PCI configuration through
configuration space only. Do not restore bus mastering.

| Short flashes before the long ending | Last result in revision 3 |
| --- | --- |
| 1 | Context returned. Wake provenance or temporary context retirement was incomplete. |
| 2 | Button wake and context retirement passed. Controller cleanup was incomplete. |
| 3 | EC and GPIO cleanup passed. Wake masks or event acknowledgement were incomplete. |
| 4 | Wake cleanup passed. PCI comparison failed. |
| 5 | All 26 PCI functions and 11 bridge windows also matched the held state. |

Each short flash lasts 450 ms. The closing light lasts 1.2 seconds.
Treat missing or incomplete patterns and repeated blinking as inconclusive.
After the signal, request a full power cycle using 2 then 0x0e at
0xcf9, with a 50 microsecond delay. This uses the
[Intel reset control register](https://www.intel.cn/content/dam/www/public/us/en/documents/datasheets/core-m-processor-platform-i-o-datasheet.pdf#page=429)
and the [Linux cold reset sequence](https://github.com/torvalds/linux/blob/v6.18/arch/x86/kernel/reboot.c#L661-L675)
on this gated PCH. Allow 100 ms before the empty IDT fallback.
The delays are bounded on timer loss. Record automatic restart
independently of the light pattern.

Release `47d74868324441e9` on the Air gave two short flashes, one long
light and an automatic restart. The signal places the failure after CPU
context retirement but before runtime event verification. Revision 3
used the same result for ACPI mode, EC, GPIO and lid enable failures.

### Revision 4 controller recovery

After the verified CPU return, check PM1 control twice with interrupts
masked. Accept only SCI_EN and sleep type bits. Like
[Linux after S3](https://github.com/torvalds/linux/blob/v6.18/drivers/acpi/sleep.c#L588-L592),
reassert SCI_EN and select the board's S0 type zero. Require readback
before issuing controller commands. Never echo a sleep enable bit.
This does not send a firmware mode switch or enable CPU interrupts.

Allow up to 50 ms for transient EC ownership to clear before starting.
Never consume stale output. If ECSS reads 5, require a second matching
read, open lid, AC and disarmed EWLO before applying the known
`_REG(3,1)` clear. Verify ECSS, lid, AC and the current wake byte again.
No failed transaction is replayed. These are possible recovery paths.
The revision 3 signal did not reveal which condition occurred.

The sequence is short flashes, a long light, more short flashes and a
second long light. Read the first count down the left and the second
across the top. Each cell identifies the check that stopped recovery,
except for the final PCI match.

| First group | 1 | 2 | 3 | 4 |
| --- | --- | --- | --- | --- |
| 1 | CPU context or source ownership | PM1 control | SCI readback | Lid enable |
| 2 | EC busy | EC initial read | EC sleep state | EC wake byte |
| 3 | LPC GPIO decode | GPIO state | Runtime enables | Event acknowledgement |
| 4 | PCI comparison failed | PCI comparison passed | Invalid | Invalid |

Release `a6e179a72ef79abb` returned a complete 3 then 3 signal and
restarted automatically. The Air verified the controller and GPIO
through wake. The runtime enable check failed before acknowledgement
and PCI comparison. Revision 4 combined fixed enable drift, GPE enable
changes and pending events into one result.

### Revision 5 early event handoff

The two enabled firmware GPEs are not proof of registered SrvrOS
handlers. The Air DSDT's level-triggered `_L66` accesses graphics
state, but no GPU owner is available in this phase. Follow the
[Linux early wake ordering](https://github.com/torvalds/linux/blob/v6.18/drivers/acpi/sleep.c#L612-L627)
and distinguish [runtime subscriptions](https://github.com/torvalds/linux/blob/v6.18/drivers/acpi/acpica/hwgpe.c#L424-L434)
from the firmware snapshot. No GPE subscriber is active in this pilot.
Keep the lid source disabled after disarming it. Mask 0x66 and 0x72
if still enabled, after checking all 16 enable bytes. Leave pending GPE
status for later device owners. Reject any other enabled source. This
is an intermediate state with interrupts masked. The awake rehearsal
still restores its exact original masks.

Accept a retained power-button enable or a cleared fixed enable.
Acknowledge only the observed wake and button flags. Check readback
before rearming a lost button enable. Reject changes, a new button
event or a failed readback without another acknowledgement. Never
copy unrelated fixed enables back. After this check, compare PCI
configuration without starting devices. Complete the resource scan
even after a command mismatch, so a changed bridge or missing device
cannot masquerade as a command-only difference.

The first two rows of the revision 4 signal table still apply. For
revision 5 the remaining rows are as follows.

| First group | 1 | 2 | 3 | 4 |
| --- | --- | --- | --- | --- |
| 3 | LPC GPIO decode | GPIO state | GPE isolation | Event acknowledgement |
| 4 | Only PCI commands changed | PCI comparison passed | Fixed event enable | PCI layout or access failed |

A 4 then 2 result establishes the register comparison only. A 4 then 1
result leaves all bus-master and device restoration work pending.

Release `33a6f21e8d9aaca3` returned 4 then 4 in two attended starts.
Both revision 5 receipts and the automatic restart were verified. This
confirms early event handoff. The global PCI check could not establish
resource continuity. It did not isolate the failing device.

### Revision 6 integrated USB register recovery

This trial leaves the drive unmounted. It never starts a USB transfer,
writes an xHCI register or grants DMA permission after firmware wake.
The startup logs for both revision 5 sessions and the Ubuntu inspection
agree on Intel 8086:9cb1 at 00:14.0 and a 64 KiB window at 0xc1600000.
An integrated controller can be checked independently of a downstream
device when the root decoders still exclude its address range.

1. After controller and event cleanup, check the captured function,
   class and revision, subsystem, 64-bit BAR and D0 state. Reject live
   bus mastering, I/O decode, an inaccessible capability or a moved BAR.
2. Compare all other enumerated root identities and the memory resources
   of enabled decoders, including the five root port memory windows.
   Refuse a new active decoder or changed active resource.
3. Only for an unassigned low BAR reading 4 with a zero upper half and
   decode off, write the saved low word 0xc1600004 and read it back.
   Never probe the BAR size or change a bridge. Enable memory decode
   temporarily if needed, keeping bus mastering disabled. Check the
   route and identity again before reading controller registers.
4. Compare the xHCI capability layout with the boot driver, wait for
   controller readiness and check the halted status and command.
   Only a verified halted controller reaches the PCI survey. Withdraw
   temporary decode before signalling, provided ownership still matches.
   An assigned window remains programmed with decode off in that case.

| First group | 1 | 2 | 3 | 4 |
| --- | --- | --- | --- | --- |
| 1 | CPU or ownership | PM1 or lid | EC or GPIO | Events |
| 2 | USB identity or power | USB command | USB address | BAR write or readback |
| 3 | Root decode check | Memory decode | USB capability layout | Controller halt |
| 4 | PCI commands changed | PCI matched | Root resource or access | Downstream resource or access |

In revision 6 **any first count of 4** confirms the controller register
and halt checks. A second count of 4 now isolates a downstream problem.
No count establishes working transfers or an interactive desktop.
For repeated starts, verify each boot log with its own hash and record
each observed pair separately. A failed or partial start never borrows
evidence from another one.

Release `7204fd96e164f0e3` produced 2 then 2 and restarted automatically.
The controller matched in D0, but the command had at least one bit outside
0x0402. This does not identify the bit or establish BAR continuity.

### Revision 7 USB bus master withdrawal

This pilot tests whether firmware returned with USB bus mastering
enabled. Require the captured identity, D0, known BAR or unassigned
BAR with decode off, and unchanged active root windows. Reject command
bits other than memory decode, bus master and INTx disable. Recheck the
controller, command and BAR after the root survey.

When bus mastering is enabled, clear only command bit 2 with a 16-bit
write. Check the full command and BAR again before any BAR writes or
MMIO reads. Preserve INTx disable and never re-enable bus mastering,
including on the temporary decode rollback path. Keep the USB DMA
buffers pinned through reset. Revocation cannot prove retirement of
earlier writes. There are no controller register writes or transfers.

| First group | 1 | 2 | 3 | 4 |
| --- | --- | --- | --- | --- |
| 1 | Early wake or cleanup | USB identity or power | Unsupported command | Command or ownership changed |
| 2 | BAR or assignment | Root conflict or decode | Controller layout | Halt check |
| 3 | Commands changed | PCI matched | Root resource or access | Downstream resource or access |
| 4 | Commands changed | PCI matched | Root resource or access | Downstream resource or access |

A first count of **3** means bus mastering was already off. **4** means
the pilot cleared it and verified the result. Both require the controller
layout and halt checks, the PCI comparison and the final ownership check.
The survey compares the temporary working configuration with the
pre-sleep snapshot. Earlier signals do not tell us the incoming bit.
The startup receipt alone cannot prove any wake step.

Release `bfb2947f3cd07439` produced 2 then 1. This could mean an
unexpected address, a zero address with memory decoding enabled or an
assignment that failed verification. The operator was holding power
during restart, so automatic reset is uncertain.

### Revision 8 USB address restoration

Restore the pre-sleep window on the integrated 8086:9cb1 function.
The Air startup log and Ubuntu resource inventory agree on a 64 KiB
window at 0xc1600000. Accept an incoming BAR only with the expected
alignment and type and within this Air's 39 physical address bits.
Never use an unfamiliar address for controller access.

1. Check the controller and all active root decoders. Recheck the
   controller and both BAR halves before changing the command.
2. Withdraw bus mastering. If the address differs, also withdraw memory
   decoding before writing either half. Preserve INTx disable. Verify
   the resulting command and the entire BAR. This follows the
   [Linux PCI resource update sequence](https://codebrowser.dev/linux/linux/drivers/pci/setup-res.c.html#93)
   for avoiding a live, partially updated address.
3. Clear a nonzero upper half and restore the low word if needed.
   After each write, require the expected identity, command and both
   halves. A partial write stops the pilot before it can enable decode.
4. Recheck routing before enabling temporary decode and again before
   register access. Check controller layout and halt, compare PCI
   resources and withdraw temporary decode if ownership still matches.
   Do not restore the firmware address or grant DMA. Keep all storage
   buffers pinned and the disk offline through reset.

| First group | 1 | 2 | 3 | 4 |
| --- | --- | --- | --- | --- |
| 1 | Early wake or cleanup | USB identity or power | Unsupported command | Invalid USB BAR |
| 2 | Root identity or access | Active endpoint changed | Active bridge changed | USB ownership or fence |
| 3 | BAR assignment | Memory decode | Controller layout | Halt check |
| 4 | Commands changed | PCI matched | Root resource or access | Downstream resource or access |

Only a first count of **4** confirms the halted controller at the
pre-sleep address with bus mastering disabled. This result does not
identify which BAR halves needed writing or prove working transfers.
After the brief wake tap, release power and wait for automatic restart.
Keep the manual 60-second fallback separate from the tap.

Release `d419114d89fbf6ec` produced 2 then 2 and restarted automatically.
Revision 8 rejected a changed BAR or newly enabled memory decoder on a
root endpoint. It could not distinguish a harmless move from a collision.

### Revision 9 live root range checks

The Air driver checks whether another PCI function can decode any
byte in the saved USB range 0xc1600000 through 0xc160ffff. It repeats
the check before changing USB state, after restoring the BAR and
before accessing registers. The later full PCI comparison still reports
drift even when the USB range is free.

- Match the exact root function addresses, IDs, class revisions and
  header layouts. Use BAR types and lengths from the reference Air's
  Ubuntu PCI resource inventory. The startup trace recorded a 256 MiB
  graphics aperture. Decode its live size using the existing Broadwell
  MSAC helper. Never size an active BAR or write peer configuration.
- Read active memory resources twice. Reject unstable values, unknown
  resource layouts, enabled expansion ROMs and invalid alignment.
  Check both halves of 64-bit ranges. Allow a changed I/O port address
  only on a known I/O BAR that retains its type and alignment.
- Check the five root ports' memory and prefetchable ranges. Decode
  inclusive limits and both upper words for 64-bit prefetchable windows
  as in the [Linux PCI bridge reader](https://codebrowser.dev/linux/linux/drivers/pci/probe.c.html#463).
  A base above the limit disables the corresponding window.

In revision 9 only the second row of the revision 8 table changes.

| First group | 1 | 2 | 3 | 4 |
| --- | --- | --- | --- | --- |
| 2 | Root identity, access or unsupported layout | Endpoint overlaps USB | Invalid or overlapping bridge window | USB ownership or fence |

A first count of 4 still requires valid USB register access and a
halted controller. It does not certify transfers or peer recovery.
The host replay uses Ubuntu's first 64 configuration bytes per root
function and the SrvrOS startup MSAC sample. Only a native trial
can validate the state returned by firmware.

Release `bb24c5d99d8b35ee` produced 3 then 3 and restarted automatically.
Revision 9 verified the PCI route, command and saved BAR. The controller
probe stopped at its software ownership or layout check. Neither
register access nor a halt was established.

### Revision 10 read-only xHCI wake probe

Before the readiness light, verify the running workspace controller
and read its capability registers twice. Require the same geometry as
the boot driver and record `air72-usb-base` in the startup receipt.
Use aligned 32-bit reads for the version and capability length.
The [xHCI register definitions](https://codebrowser.dev/linux/linux/drivers/usb/host/xhci.h.html#57)
separate capability fields from command and status registers.

After the same Air PCI range, decode and DMA checks, revalidate the
driver owner and command at each readiness sample. Allow up to ten
10 ms waits for a blank response or Controller Not Ready. A different
version, capability length, slot count or port count stops the probe.
Only the verified boot offset is used for command and status. No live
pointer, runtime register or doorbell is followed.

After readiness, follow each of two capability samples with command and status
checks. Require zero command, halted status and no fault or pending
save, restore or reset state. Report stable capability differences
separately. Neither changed capabilities nor an exact match permits
DMA, USB transfers or reuse of the old rings. Only a full match
reaches the PCI continuity survey. The Q35 restore path is unchanged.

| First group | 1 | 2 | 3 | 4 |
| --- | --- | --- | --- | --- |
| 1 | Early wake or cleanup | USB PCI target | Root route | USB fence or decode |
| 2 | Driver or PCI ownership | Blank or inaccessible registers | Header or port geometry | Controller not ready |
| 3 | Nonzero command | Status fault or unstable sample | Halted, only HCSPARAMS3 changed | Halted, other capability changes |
| 4 | Commands changed | PCI matched | Root resource or access | Downstream resource or access |

On this revision **3 then 3** means the controller halted with a
difference in the exit latency register. The previous revision gave the
same signal for any owner or layout failure. Always match both counts
to the saved revision. Row 4 requires a halted controller with all
checked capability fields matching.

On the reference Air, release `7f031f5c30ea1d4a` gave **4 then 3** and
restarted automatically. This confirms the halt and register match.
It does not identify which root resource differed or prove that the
controller can transfer data after wake.

### Revision 11 halted xHCI reset

Require the Air register layout and an OS-owned legacy capability with
SMI enables clear before the readiness light. Save the capability offset
and header in `air72-usb-legacy`. Require that exact capability again
after the PCI window and stable halt checks. The
[Linux legacy handoff](https://codebrowser.dev/linux/linux/drivers/usb/host/pci-quirks.c.html#1199)
and [legacy register masks](https://codebrowser.dev/linux/linux/drivers/usb/host/xhci-ext-caps.h.html#58)
describe the ownership flags and interrupt controls. Give firmware up to
one second to release its semaphore. Abort on timeout. Never clear the
BIOS ownership flag to force a handoff.

Recheck the halt, ownership and disabled bus mastering before issuing
one HCRST. Wait at least 1 ms before reading the controller. Require
reset completion, readiness, a matching register layout and page size,
and a stable halt. Check slot count, command ring state, DCBAAP and the
primary interrupter twice for stale bindings. Keep old buffers pinned,
interrupts paused and the workspace unmounted until platform reset.
No controller start, port reset or USB transfer is permitted.

Read only the 16 root functions. Check active decodes for conflicts
again and compare the other functions' raw BARs, including disabled
ones. Compare the five bridges' bus numbers and range registers, omitting
secondary status. Ignore command differences for this classification.
Do not probe downstream devices through potentially changed bus numbers.

| First group | 1 | 2 | 3 | 4 |
| --- | --- | --- | --- | --- |
| 1 | Early wake or cleanup | USB PCI target | Root route | USB fence or decode |
| 2 | Halt or layout check | Legacy capability | BIOS handoff | SMI or ownership check |
| 3 | Reset wait or command | Post-reset controller check | Stale binding | Post-reset root check |
| 4 | Root resources match | Endpoint BAR changes | Bridge changes | Both classes changed |

Only row 4 confirms the controller reset and final checks. A successful
reset alone does not authorize DMA or establish PCI continuity.

Release `b234547a8ea09a19` stopped in wake preparation after 14
samples. Its photo shows the sources and peers restored, the disk on
port 13 in U0 and the unassigned reader timing out on poll 251 during
rollback. The disk stayed unmounted. The specific failing wake check
was not recorded. No S3 entry or wake reset occurred. The follow-up
build keeps the revision 11 signal map and adds the stop reason and
bounded reader wait described above.

Release `c64a7d96d62245c5` on the same revision recorded three
starts. The operator observed 4 then 4 and automatic restart. This
confirms a reset with cleared bindings and changes to both resource
classes for one observed wake. Startup logs alone cannot establish
the outcome of each attempt.

### Revision 12 root resource restoration

Perform the same xHCI reset before touching any other root resources.
The saved BARs come from the pre-sleep enumeration and the bridge
windows from the held PCI snapshot. Check the 16 root functions twice.
A write is eligible only if I/O decode, memory decode and bus mastering
are all off, with no command bits other than optional INTx disable.
Keep these commands unchanged. No downstream config or disk access.

For an endpoint, restore only a missing address with the expected BAR
type still present. Never move a foreign nonzero BAR. For the five
root ports, validate saved bus ranges for overlap and check the width
and upper fields of the supported windows. Only restore an empty bus
route to its saved range. Refuse any different nonempty route before
writing. Restore windows first and bus numbers last. Use a 16-bit write
at 0x1c to avoid acknowledging secondary status. See the
[Linux PCI configuration restore order](https://codebrowser.dev/linux/linux/drivers/pci/pci.c.html#1804).

Recheck all root resources, commands and USB exclusion before and after
each write. Stop on a mismatch and leave any partial repair disabled.
The final comparison excludes unrelated command differences and
secondary status. The classification covers the root resources other
than USB, which has its own address recovery and fence checks.

| First group | 1 | 2 | 3 | 4 |
| --- | --- | --- | --- | --- |
| 1 | Early wake or cleanup | USB PCI target | Root route | USB fence or decode |
| 2 | Halt or layout | Handoff or reset | Unsafe bus route | Write or readback |
| 3 | Endpoint changes remain | Bridge changes remain | Both remain | Unstable or inaccessible image |
| 4 | Matched without repair | Endpoint BARs restored | Bridge resources restored | Both restored |

Only row 4 confirms the complete root resource comparison. It gives
no evidence of downstream connectivity, USB traffic or desktop resume.
The pair repeats once after an extra two seconds of darkness. This
repeats the light signal only. Let both copies finish before restart.

### Revision 13 root bus recovery

The Air recorded two starts of revision 12 (19fcd7fdff752013). The
operator consistently saw 2 then 3. The USB reset passed and the
bus guard refused the plan before any root resource repair. The
signal did not identify which check failed.

Save five air72-root-bus rows before unmounting the workspace. Check
the routes again under the peer hold before entry. Compare the three
bus numbers separately from the secondary latency timer. Keep the
live latency byte on every write. See the [PCI bridge register
layout](https://codebrowser.dev/linux/linux/include/uapi/linux/pci_regs.h.html#131)
and [Linux bridge enumeration](https://codebrowser.dev/linux/linux/drivers/pci/probe.c.html#1472).

Require disjoint ranges within each of the saved and live sets. Allow
an unused port to be empty. The saved ranges must cover all cached
downstream devices. A changed route requires zero bridge BARs, all
decode and mastering off and only optional parity, SERR and INTx
disable bits. Never alter these command bits. Withdraw every displaced
route first. Restore eligible windows and endpoint BARs, then install
the saved routes. A disabled bridge with an unsupported window can
recover its bus numbers while still reporting outstanding resource
changes. Check all 16 root functions and USB exclusion around each
write. Stop on drift. No downstream configuration cycles, USB transfers
or display resume follow the comparison.

| First group | 1 | 2 | 3 | 4 |
| --- | --- | --- | --- | --- |
| 1 | Early wake or cleanup | USB PCI target | Root route | USB fence or decode |
| 2 | USB layout, halt, handoff or reset | Invalid ranges, missing coverage or unsupported bridge BARs | Changed nonempty route with unsupported command | Empty route with unsupported command |
| 3 | Endpoint changes remain | Bridge changes remain | Both remain | Root image, write or readback failed |
| 4 | Matched without repair | Endpoint BARs restored | Bridge resources restored | Both restored |

Only row 4 confirms the root resource comparison. Each pair repeats once.

### Revision 14 root command withdrawal

Revision 13 (b09eb8be56543f69) captured the five expected bus ranges.
The operator saw 3 then 3 and an automatic restart. The route plan
passed. Endpoint and bridge differences remained. That signal did
not distinguish live decode from relocated addresses or a layout
mismatch.

The terminal path now handles matching BAR types at temporary addresses.
Use only the assignments checked before sleep. Check alignment, width,
USB exclusion and the graphics aperture. Refuse new permissions relative
to the parked command and unknown command bits. Require displaced bus
routes to have been disabled already. For eligible changed windows and
BARs, withdraw bus mastering first across the entire plan and then I/O
and memory decode. Use 16-bit command writes to preserve status. Check
the root image before and after each write. Leave those devices disabled
to reset. As in [Linux PCI restoration](https://codebrowser.dev/linux/linux/drivers/pci/pci.c.html#1804),
restore the address fields before any later driver could enable decode.
Keep DMA pages pinned. Clearing mastering does not prove a posted write
drain. No access to downstream devices, USB transfers or display memory
follows wake.

| First group | 1 | 2 | 3 | 4 |
| --- | --- | --- | --- | --- |
| 1 | Early wake or cleanup | USB PCI target | Root route | USB fence or decode |
| 2 | USB layout, halt, handoff or reset | Invalid ranges, missing coverage or unsupported bridge BARs | Unsupported command or active bus change | Command withdrawal or readback failed |
| 3 | Endpoint layout | Bridge layout | Both layouts | Root image, write or readback failed |
| 4 | Matched without repair | Endpoint BARs restored | Bridge resources restored | Both restored |

Row 3 columns 1 through 3 identify unsupported layouts left unchanged.
Row 4 confirms root resource readback only. It cannot certify a working
device or a resumed session.

### Revision 15 bridge address restoration

The operator saw 3 then 2 and an automatic restart on revision 14
(85fdf5319bdaf973). The endpoint comparison passed. The signal
identified a bridge layout refusal without identifying the register
or port. The five startup records included only the low address fields.

Capture all seven route and window registers per port before the
workspace closes. Exclude secondary status at 0x1e. Recheck against
the held snapshot. Decode the [PCI bridge width bits](https://codebrowser.dev/linux/linux/include/uapi/linux/pci_regs.h.html#149)
before using the upper halves. Allow a reset prefetch word of zero or
0xfff0 with clear upper fields to recover the saved 64-bit setting.
Require exact low register readback before any upper writes.

After the bus and command checks, restore each eligible changed bridge
window with mastering and decode off. Follow the [Linux Intel S3
workaround](https://codebrowser.dev/linux/linux/drivers/pci/pci.c.html#1814)
by writing the full 64-bit prefetch register set in descending order,
including words that read back unchanged. Skip the upper halves on a
32-bit window. Restore upper I/O only with matching wide I/O types.
Keep the halfword write at 0x1c. Compare the final image against the
saved assignments independently of each write's readback. No device
is re-enabled. A port with only a changed bus number still uses the
separate route repair.

| First group | 1 | 2 | 3 | 4 |
| --- | --- | --- | --- | --- |
| 1 | Early wake or cleanup | USB PCI target | Root route | USB fence or decode |
| 2 | USB layout, halt, handoff or reset | Invalid ranges, missing coverage or unsupported bridge BARs | Unsupported command or active bus change | Command withdrawal or readback failed |
| 3 | Endpoint layout | Bridge I/O or memory encoding | Prefetch layout or replay failed | Other root image, write or readback failure |
| 4 | Matched without repair | Endpoint BARs restored | Bridge resources restored | Both restored |

If several layouts fail, the prefetch result has priority over the I/O
and memory result, then the endpoint result. A failed write stops the
sequence immediately. Only row 4 confirms complete root resource
readback. Interrupts, USB transfers and Home resume remain untested
by this trial.

### Revision 16 disabled prefetch windows

Both revision 15 starts on f9386e73425a0025 ended before the first bridge
receipt. USB ownership passed, preparation refused with signal=0 and
both runs saved exit snapshots. No sleep request or wake result. The
failed register cannot be determined from those logs.

Read the seven address words twice with command and device identity
checks on either side. For a 64-bit prefetch window, a low register
of 0x0001fff1, upper base 0xffffffff and upper limit zero encode a
base of 0xfffffffffff00000 and a limit of 0xfffff. This range is
closed. See the [bridge field definitions](https://codebrowser.dev/linux/linux/include/uapi/linux/pci_regs.h.html#149).
Revision 15 rejected this encoding in simulation. Accept the all-ones
word only at 0x28 in this exact combination, including on readback.
Keep rejecting all-ones identity, command, endpoint BARs and other
window fields. When entering this form, establish the low register
and zero upper limit before writing the upper base. When leaving it,
change the upper base first. Preserve the complete register readback
and the independent final comparison.

A bridge baseline refusal now records air72-window-stop with function,
offset, reason and both samples. Review boot.log and exit.log before
assigning a wake result. There is no flash code for a failed baseline.
Revision 16 uses the same flash pairs as revision 15.

### Revision 17 isolated timer delivery

Release 046b362b1d0b9804 gave 4–4 both after Ubuntu and from cold
startup. Revision 16 restored both endpoint addresses and bridge
windows on each wake. The intervening manual GRUB reselection
returned before S3. Bus 5 had command zero and the Thunderbolt
controller on bus 7 was unreachable. No peer command was changed.
USB recovered and the workspace saved the exit log.

Before the readiness pulse, check the switch and controller while
USB is still online. Allow up to 250 one-millisecond waits for the
switch command or downstream identity. Record air72-thunderbolt
and refuse if either device fails validation. This check makes no
PCI writes. Repeat full peer validation after USB has stopped.

After wake, sample a moving PM timer and retain the accumulated
time without charging a counter reset or wrap to the session.
Require complete root readback before testing the local timer.
With the scheduler parked, restore interrupt routing and use a
temporary interrupt table to catch external vectors. Require
three edge-triggered timer deliveries with in-service state
checked before and after each acknowledgement. The first may have
been pending. Pause the timer and restore the original table with
interrupts masked. The ordinary tick count must stay unchanged.

Rows 1 through 3 keep their revision 16 meanings. Every pair in
row 4 requires complete root PCI readback.

| Short flashes | Result |
| --- | --- |
| 4–1 | Clock, scheduler or interrupt prerequisites failed |
| 4–2 | Interrupt state or timer restoration failed |
| 4–3 | Delivery, timer pause or final isolation checks failed |
| 4–4 | Isolated timer delivery and cleanup passed |

Q35 exercises this probe after guest S3 and then verifies normal
timer delivery. The Air sends its result and resets with USB DMA
disabled. Leave the lid open and let Ubuntu start after each run.

### Revision 18 isolated USB command

Release 94b96c95c7413ebb returned 4–4 on the Air. Revision 17
verified timer delivery with the scheduler parked. Thunderbolt
responded on the first read. The observer saved the startup log.
The operator supplied the wake result.

Before sleep, check the exact Air DMAR and the memory map. Map the
include-all unit read-only. Require two stable samples with translation
and protected memory disabled. Leave the remapper untouched. Reserve
21 fresh 4 KiB pages for the device table, command ring, event ring,
event table, scratchpad array and 16 scratchpads. Require one
air72-command receipt after the Thunderbolt check.

After the revision 17 checks, repeat the root resource comparison
and DMA checks. Require a clean halted controller with no old ring
bindings. Keep old allocations pinned. Enable mastering for the
new tables before programming ERSTBA. Leave interrupts disabled.
Submit a single No Op using doorbell zero. Accept intervening port
notifications without dispatching them. Require the exact command
pointer and a successful completion. No slot is enabled, no port
is reset and no disk requests are made after wake.

Halt the controller, withdraw mastering, return borrowed memory
decode and check the root image again. Do not free either generation
on any path. The Air still signals the result and resets. Q35 uses
the same polling routine on fresh rings after S3, then enumerates
its virtual drive and checks the saved sector.

The first row and pairs 2–1 through 2–3 retain their earlier meanings.

| Short flashes | Result |
| --- | --- |
| 2–4 | PCI resource repair or readback failed |
| 3–1 | Timer prerequisites failed |
| 3–2 | Interrupt restore or isolated delivery failed |
| 3–3 | Controller halt, DMA withdrawal or final checks failed |
| 3–4 | DMA, USB decode or root prerequisite failed |
| 4–1 | Fresh controller bindings failed |
| 4–2 | Controller start failed |
| 4–3 | Completion or ring check failed |
| 4–4 | No Op completed, controller halted and mastering withdrawn |

### Revision 19 private workspace read

Release a0bfe5cfc40bc332 saved the revision 18 startup record on port
13 at SuperSpeed. The operator reported 4–4, confirming that a fresh
USB controller command completed after wake, halt succeeded and bus
mastering was withdrawn. The test did not access the drive after wake.

Revision 19 keeps the workspace unmounted with writes revoked. Before
sleep, retain the device and configuration descriptors, serial string
and first 512 bytes outside the controller's DMA pages. Reserve seven
additional pages for the new slot's contexts, control ring, descriptor
buffer, bulk rings and transfer buffer. A failed preparation or entry
may still save an exit log through the awake recovery path.

After the timer and No Op checks, quarantine every old slot and reset
only the captured workspace port. Require the original root port,
speed, descriptors and serial before configuring the bulk endpoints.
Route completions only to the new slot. Accept port notifications
without invoking the hot-plug worker. Keep the SD reader unassigned.

The private storage transport allows inquiry, readiness, request
sense, capacity and a single 512-byte READ(10) at LBA zero. Require
the original geometry and compare every byte with the pre-sleep
read. Keep the original block object unchanged and retire the private
transport. Halt the controller and withdraw mastering before signaling
success. No workspace mount, writes, filesystem operations, serial
logging or display output are part of this wake path.

The Q35 S3 fixture uses the same port selection and polled transfers
with its virtual disk. It can publish the matched transport to test
reopening the disposable workspace. The Air stops at private readback.

Row 1 retains its previous meanings. The remaining pairs are specific
to this revision.

| Short flashes | Result |
| --- | --- |
| 2–1 | Controller reset or PCI resource repair failed |
| 2–2 | Timer check failed |
| 2–3 | DMA or root resource prerequisite failed |
| 2–4 | Halt, withdrawal of mastering or final checks failed |
| 3–1 | Controller bindings or start failed |
| 3–2 | No Op completion or DMA check failed |
| 3–3 | Workspace port recovery failed |
| 3–4 | Address assignment or descriptor read failed |
| 4–1 | Descriptor, serial or link mismatch |
| 4–2 | Configuration or bulk endpoint setup failed |
| 4–3 | Media read, geometry, sector or final device check failed |
| 4–4 | The original sector matched and the controller shut down |

### Revision 20 read-only workspace inspection

Release 0f10c679f85843ab saved a revision 19 startup receipt on port
13 at SuperSpeed. The reported 4–4 confirms the private sector read,
comparison and controller shutdown. That test ended at the disk's
first sector, before the exFAT partition.

Revision 20 keeps the same physical device checks. After sector zero
matches, rebind the existing read-only block object to the replacement
transport. Keep the old slot retired, normal dispatch disabled, the
scheduler parked and the display and serial console silent. Parked
filesystem I/O cannot enter a service window that unmasks interrupts.

Purge cached blocks for the disk and its aliases. Require a single
matching volume on the same disk and the original parked partition and
generation. Mount it temporarily at `/work` with clean exFAT admission,
no metadata replay and no write or flush authority. During inspection
the transport accepts only bounded READ(10) operations. Verify the
exact `/work/srvros-work/.workspace` contents, unmount and check for
retained claims. Purge cached blocks again. Require fresh device I/O.
The Air retires the replacement, halts USB and withdraws mastering
before signaling. No post-wake receipt is written to the Air.

The Q35 fixture repeats this read-only check with the CPU parked and
802 files on disposable media. Only the VM keeps the checked transport
for a subsequent ordinary reopen, report write and clean shutdown.
Run `python3 tools/s3_fixture_smoke.py` with the rebuilt kernel. Check
the saved report for `parked_inspection=1` before `workspace=1` and
`reopened=1`. A successful VM check does not confirm Air wake.

Groups 1–3 retain the revision 19 meanings. Revision 20 also reports
2–4 on final device state failure. The last group now distinguishes
workspace inspection from raw disk matching.

| Short flashes | Result |
| --- | --- |
| 4–1 | Descriptor, serial or link mismatch |
| 4–2 | Endpoint setup, media geometry or sector comparison failed |
| 4–3 | Workspace inspection, unmount or transport retirement failed |
| 4–4 | Marker matched, workspace unmounted, transport retired and USB halted |

### Revision 21 wake receipt

Release 9b6aa5bb850ba6d6 recorded revision 20 on the Air. The operator
reported 4–4 and automatic return. This verifies a read-only mount,
marker match, unmount, retirement and USB halt after S3.

Revision 21 creates one new `wake.log` in the current session. Before
sleep, quiesce the logger and verify that the complete startup file is
a prefix of this boot's retained console data and that no destination
exists. A failed check refuses entry. Keep the lid open and leave the
charger and direct workspace connected through the automatic restart.

After power-button wake, repeat the parked read-only check and compare
the original startup file before permitting the writable reopen. The
old transport stays retired. Check the session again at write time.
Save the full log including wake status, restored context, isolated
timer and USB checks and the original startup length. Flush, unmount,
revoke writes, discard cached block aliases and mount read-only again.
Compare both files byte for byte before unmounting. Keep normal
dispatch and the display offline. Retire USB and reset as before.

Collect both files from the same session. Run
`python3 tools/air72_power.py --s3-entry SESSION/boot.log --wake-log SESSION/wake.log`
with the original session directory name. The receipt proves progress
through writable reopen. Only the later 4–4 confirms fresh readback,
unmount and USB shutdown. An absent receipt leaves wake unverified
by the logs. Treat a changed prefix, missing end marker or mismatched
session as incomplete evidence.

Revision 21 retains the earlier meanings except for these pairs.

| Short flashes | Result |
| --- | --- |
| 3–3 | Port, addressing or descriptor recovery failed |
| 3–4 | Writable reopen, receipt write, close or readback failed |
| 4–3 | Read-only workspace or session inspection failed |
| 4–4 | Wake receipt read back, workspace unmounted and USB halted |

The Q35 test uses its existing pre-sleep checkpoint as the prefix,
verifies the new report after a fresh mount and checks the saved
disk image from the host. Only Q35 reopens the disk for further use.

Use `python3 tools/air72_power.py --s3-entry BOOT_LOG` for startup.
Include `--short-before-long N` only with a complete observed pattern.
For revisions 4 through 21 repeat that option for the second count.
On revisions 12 through 21 include two further counts if both copies were observed.
Mismatched copies or a partial repeat require review. Never infer
a second count from a reboot. Earlier signals retain their own meanings.
The tool reports this separately from the captured log. A reboot
or missing exit snapshot alone cannot establish a wake. An exit log
indicates the pilot returned before SLP_EN.

Run `make test-air72-peers test-smc test-air72-events test-air72-power-report`
to check the mocked transition, light, controller and evidence gates.
The generic Q35 fixture still exercises a separate real VM transition.
Both exact EFI boots must refuse the Air-specific request on Q35.

### Revision 22 kernel continuation

The last accepted physical result is revision 20. The repeated 4–4 code
only meant success for the particular image running. Revisions 17 through
20 proved isolated timer delivery, a fresh controller command, sector
comparison and a read-only mount in that order. Each ended in a deliberate
platform reset. Skip the standalone revision 21 boot.

The physical entry owner can now return to the original kernel stack.
Only a refusal before the sleep request runs the old rollback. A successful
wake consumes the low vector once, restores the TSS and the interrupted
CPU's segment bases, FPU, time reference and ordinary interrupt delivery,
and leaves the SCI and unused GPE sources masked. The original EC transaction
is complete. No pre-sleep device command or PCI master bit gets replayed
by the returning call chain.

The xHCI driver retains the new rings and matched drive after checking
the wake receipt. It rejects stale slots, rereads sector zero through
ordinary block I/O and addresses only the internal keyboard and trackpad
on port 5. It compares both descriptors with the pre-sleep copy before
configuring the HID interfaces. Both endpoints must have queued reads
before the sleeping workspace task is woken. The task reopens the same
volume with the new parking generation. The dedicated entry session then
writes its exit report, unmounts, stops the controller, disables mastering
and restarts. It has no display owner after S3. This boot path still needs
the power button with the lid open.

Use the three files in a single session to verify normal execution.

```sh
python3 tools/air72_power.py --s3-entry SESSION/boot.log \
  --wake-log SESSION/wake.log --resume-log SESSION/exit.log
```

A wake receipt alone only establishes the parked write. An exit report
must extend those exact bytes with ordinary timer delivery, queued input,
the original scheduled task, the second workspace mount and the final
snapshot. No success flash count is used. Endpoint submission does not
prove that a physical key or gesture was delivered.

In the Q35 automation, the existing task sleeps before entry and mounts
the volume after a real guest S3 transition. QMP adds a keyboard after
controller state loss and sends a key. The ordinary polling service must
process press and release before remount. The host checks the saved report
on the exFAT image and rejects another kernel startup.

Ordinary Air7,2 Home now parks the presenter during connected idle. It
turns the backlight off, retires the current flip onto the original plane,
returns the event mask and withdraws both private GPU mappings. The
compositor keeps its staging buffer, images and damage. When the original
plane and translation table pass validation again, Home rebinds the two
surfaces and retires the saved front before lighting the panel. A failed
mapping or uncertain flip keeps the pages pinned. This path assumes an
operational display engine. S3 can lose the original pipe, clocks, panel
link, GGTT and fences.

For the Air7,2 panel each bind or unbind writes 2,968 page table
entries and invalidates the translation cache once. Startup and exit
account for two invalidations and one extra flip at exit. Each verified
lid cycle adds two invalidations and two flips. The December 31
[desktop lid check](machines/macbookair7-2-current.md#sleep-and-wake-on-air72)
recorded 328 frames and 333 retired flips, including four for the two
lid cycles. The host checks the ordered sensor events and same-process
repaints before counting those additional flips.

### Revision 23 first Home transition

Use the private Air7,2 desktop image with `--air72-s3-entry`. The last
physical result is revision 20. Revisions 21 and 22 are intermediate
implementations. Skip separate boots of those revisions.

On the 2017 Air leave the lid open, the charger attached, the SD slot
empty and only the direct workspace drive connected. Home appears for
a few seconds without input. Wait for the screen to go dark. After 15
seconds, if it is still dark and the machine has not begun restarting,
tap and release power once. If the desktop returns, move a window, check
the saved Wi-Fi connection and play a test tone in Settings. Exit Home
to save the report and restart. A refusal may restart the machine
automatically. If the Air remains dark 60 seconds after the tap, it may
need a manual restart. Keep the drive attached throughout.

The controller waits for Home after allocating its private pool and
mapping both BARs. At this point INTx is masked and WLAN bus mastering
is off. The foreground holds user dispatch after the compositor owns
the screen and workspace files have closed. It leaves the radio worker
waiting and defers the first STA survey, audio setup, SMC worker and
input polling. The cold xHCI handoff only admits the direct drive and
the built-in top case for use after resume. External hot-plug stays off.

The display owner parks the private planes and samples the original
plane CRC, link, PHY and backing before disabling eDP. The dark callback
enters the existing USB and S3 sequence. After the original task
remounts the workspace, the foreground rechecks the root assignments,
restores the bus 3 bridge and the two BCM4360 BARs with WLAN DMA fenced,
and verifies the chip and enumeration ROM. HDA receives memory decode
before normal controller reset and Cirrus discovery.

The Broadwell owner rechecks stolen memory, the display well, clock,
panel power delays and PWM. Only the original boot translations,
withdrawn desktop slots and exact tiling fence can be repaired, and
only from cleared entries with readers stopped. It retrains eDP,
checks two CRC captures, rebinds the private slots, presents the saved
front and restores brightness. A rejected transition keeps user
dispatch frozen and the framebuffer console muted. Once Home owns
the screen again the foreground starts the laptop services, thaws user
dispatch and releases the waiting controller to start a fresh scan and
normal saved-network handling.

Use the same three-file verifier as revision 22. It checks the original
PID, both CRC checks, new desktop frames, radio publication, codec
identity, completed audio tests and clean shutdown. The connection flag
and audio test count distinguish real use from device availability.
A wake receipt can survive a later device recovery failure. Inspect
`air72-devices`, `air72-wlan`, `air72-panel` and `air72-home-wake` in
the exit log in that case.

### Revision 24 preserves the Home display lease

The revision 23 boot of `df93d224f42c62d6` froze Home (PID 2),
unmounted the workspace and immediately reopened it. There was no
first USB stop, panel report or wake receipt. The foreground repeated
the global console mute after Home had already muted it. That path
released the presenter, so the blank request failed and the trial
returned to Ubuntu before S3. The same operation during workspace
inspection could have lost the presenter after wake.

Revision 24 keeps the existing scoped mute. Before parking the disk,
the foreground records the compositor PID and staging address under
the scheduler freeze. It checks both with the GUI and display owners
after blanking, during sleep preparation and workspace recovery, and
around the return to the private front. Repeating a console mute leaves
the current lease alone. Explicit release still hands the console back.

Expect `air72-display-park` with the frozen PID and `owner=1 disk=1
blank=1 retained=1` before the first USB step. A zero identifies where
preparation stopped. The three-file verifier requires this row for
revision 24. A successful park alone does not establish S3 or recovery.

### Revision 25 restores the interrupt route and records the CPU handoff

Both boots of revision 24 (`8b544aa270c3f8f2`) preserved PID 2 and
its staging address through display park. Both sessions saved a valid
`wake.log` with PM1 status `0x8100`, lid status zero, the wake vector
retired and a fresh USB workspace. Neither saved `exit.log`. The reported
2–2 signal with that receipt narrows the refusal to the handoff after
USB readback and before normal scheduling. It does not distinguish SCI
routing, CPU state, timer delivery or a changed ownership check.

The [Pro8,1 implementation](machines/macbookpro8-1.md) restores its
masked SCI entry and leaves recovery reports between device stages.
The Air now uses the same `ioapic_restore_masked_gsi` helper for GSI 9
when the live masked route differs from the captured zero-destination
masked entry. It refuses open or pending routes, a changed PIC mask,
unexpected enables and failed readback. Firmware GPEs stay disabled.
A changed SCI route reproduced a refusal in the host model. No revision
24 receipt contains that register sample.

After the isolated interrupt probe the Air restores the original CPU
state and verifies normal timer delivery with scheduling still blocked.
It continues the PM counter already reanchored on wake. The periodic
timer stops again for the polled xHCI handoff. The original disk checks
still apply. The receipt now includes `air72-sci`, `s3-runtime` when
reached and `air72-dispatch`. A negative CPU result can be saved while
parked but never authorizes dispatch. Once the disk is adopted, the
timer must deliver again before releasing the scheduler. Home stays
frozen until its display and services are ready.

For revision 25, 2–2 identifies the isolated timer or preparation stage.
4–4 indicates a refusal after the USB command completed during the
final ownership and timer checks. Neither signal means success. Read
the receipt and the exit log from the same session before accepting
desktop resume. The Q35 fixture exercises both normal timer checks,
including the intervening stop and restart.

### Revision 26 replaces the masked SCI entry

Revision 25 (`40ad98e19af1ff7c`) confirmed the cause of its 2–2
refusal. The Air woke on power with PM1 `0x8100`. GSI 9 went from
`00000000:00010000` to `96dd0000:00010fc1` (high:low). It was
masked and quiet. The old guard applied a legacy destination check to
the discarded high word, so `route=0` preceded any attempt to restore
the CPU or resume Home. The parked USB receipt passed verification.

Revision 26 takes two matching idle samples before replacing a changed
route. It permits payload in bits 63 through 48 of the discarded entry.
It never infers the state of interrupt remapping from that payload.
The saved Air route must still be the empty masked entry. The shared
I/O APIC restore helper checks the mask, delivery status and remote IRR
again, writes the saved high and low words without echoing either stale
word, and verifies both. The Air then samples the route before disabling
the fixed button and once more before handing over event ownership.
The receipt includes `air72-sci-readback`. CPU readiness requires the
saved route to have been read back in order.

The exact register pair reproduced the refusal in the host event test.
The combined event and I/O APIC replay restored the saved route in two
writes. Tests also cover unmasked and pending entries, dropped writes
and stale readback. A replay does not prove physical CPU dispatch.

### Revision 27 brings the panel back before starting input

Release `361cd6da7248b29e` woke on the power button. GSI 9 changed
to `11dd0000:00010fc5` and read back as `00000000:00010000`. Two
normal timer ticks arrived with the scheduler parked. The Air saved
a verified USB receipt with PM1 status `0x8100`. The screen remained
dark and no exit report survived. This establishes CPU and clock
recovery through the parked write. It does not establish task dispatch,
the final disk handoff or panel recovery.

Revision 26 attached the keyboard and started a poller before asking
another task to remount the workspace. Remount failure could end in
a silent halt. Revision 27 uses the same kernel foreground that called
S3 to verify the new generation and reopen the same disk. That failure
now enters trial shutdown. Home stays frozen while PCI resources and
the display are restored. Only after the original front is visible
does the kernel pin the mount and attach the top case. The USB driver
must find the same idle parent and storage binding with both write and
flush operations available. The unmounted path still requires both
operations to be absent. The fixture retains its pre-existing worker
to exercise scheduling, then uses the same pinned input path.

The trial uses the original boot and wake logs, followed by four
separate checkpoints and the final exit log. Every checkpoint must
extend the previous bytes from this session. The logger refuses to
overwrite a checkpoint and verifies each write before flushing it.

| File | Last transition recorded |
| --- | --- |
| `return.log` | Foreground identity, generation and remount |
| `devices.log` | PCI resources and device decode |
| `panel.log` | eDP recovery and presentation of the saved front |
| `input.log` | Keyboard and trackpad submission with mount held |
| `exit.log` | Wi-Fi, audio and progress of the resumed compositor |

A checkpoint can report a refusal. Check each result and require
the complete ordered chain before accepting a desktop wake. Run
`tools/air72_power.py` with the same arguments as revision 22. It
discovers these four files alongside `boot.log`. Omit `--resume-log`
to inspect partial progress after a forced shutdown.

### Revision 28 restores the Air backlight clock

Release `a588fdc06c371b17` from `2dcc754ef` saved session
`0006633e3a78d148-00`. The revision 27 receipt showed a power-button
wake with the lid open, two timer ticks and the original task reopening
workspace generation 2. PCI restoration passed. The display well
reached phase 4, then panel step 6 refused register `0xc2004` at
`0x04`. PID 2 stayed parked. The driver verified zero frames and
saved an exit log without reaching input or services.

The missing bit is LPT PWM granularity in
[Linux i915 display registers](https://github.com/torvalds/linux/blob/master/drivers/gpu/drm/i915/display/intel_display_regs.h).
The [i915 backlight driver](https://github.com/torvalds/linux/blob/master/drivers/gpu/drm/i915/display/intel_backlight.c)
selects the increment before setting the period, posting the override,
enabling PWM and restoring duty.

The Air S3 path verifies `0x24` before suspending. With the panel off,
CPU PWM disabled and the sampled PCH controller disabled, only the
observed `0x04` can be changed. Recheck control, data and the whole
clock word before setting bit 5. Require exact readback before writing
the period. Duty stays zero until the panel checks and unblank.
An enabled controller must already match the saved clock and PWM image.
An uncertain store stops recovery. The inherited-display rehearsal
never writes the clock.

Check `air72-pwm` in `panel.log` for the initial clock, control and
period, final clock, write count and completion. Five writes recover
the lost bit, four reprogram disabled PWM with the clock intact and
zero preserve a matching enabled controller. The verifier requires
the restored clock before accepting the two panel CRC checks.
`air72-panel-reset` records VGA, port clock, buffer, transport and
interrupt mask before mapping repair. A rejected mapping reports
table 1 for the boot surface, 2 or 3 for private ranges and 4 for
fences. An index of zero can be a real failure, so check the table.

### Revision 29 restores DDI A routing at link training

Revision 28 (`69cec0139`, release `f183c9b7423c6dfb`) saved session
`0006633ea20184c6-00`. The Air woke on the power button. The original
task reopened workspace generation 2, recovered PCI access and verified
all five PWM writes. SOUTH_CHICKEN2 returned from `0x04` to `0x24`.
The reset image had VGA disabled, port clock `0xe0000000`, DDI A
`0x81`, transport zero and pipe mask `0xffffffff`. The mapping check
and PCI command handback completed. Source restore expected the saved
lane bits to survive reset and stopped at register `0x64000` before
training. The operator saw darkness and an automatic reboot.

The [Linux i915 DDI driver](https://github.com/torvalds/linux/blob/master/drivers/gpu/drm/i915/display/intel_ddi.c)
retains the port reversal and A/E lane allocation, then constructs the
DP buffer setting from those fields and the link width. The Air panel
uses one lane. Allocation of the shared pins is a separate setting.

Only the Air S3 callback can report this buffer reset. Require a live
pre-sleep lane configuration, the observed reset state above, the same
display owner, and the verified backing and mask. Check that DDI A
still reads exactly `0x81` and that E is disabled if A owns the shared
lanes. Check again before routing the clock and immediately before
enabling A. Use the saved settings in the first training-pattern enable
write and verify them on readback and after the idle bit clears. The
ordinary reset and inherited-display paths still require retained lane
bits. No live lane layout is inferred from another machine.

The `air72-ddi` line in `panel.log` records the saved and first enabled
buffer, panel and link stages, AUX state, both CRC samples and the
pre-sleep reference. In a successful wake, the settings agree with
the saved one-lane configuration, both CRCs match the reference, and
the original desktop presents new frames. Input, Wi-Fi and audio still
require their own evidence after the panel checkpoint.

### Revision 30 handles a pending EC notification before sleep

Revision 29 (`1102ee18e`, release `f8c44f3908d61a70`) saved session
`0006633eff1b02fb-00`. The fifteenth sample read `0x20` at the EC
command port with PM1 still at `0x0001`. The trial restored EWLO, the
GPE enables and the masked interrupt route, checked USB identity and
rebooted before requesting sleep. There is no revision 29 hardware
result for DDI training. The status byte alone does not identify the
event. In particular, SCI_EVT and the lid query code both use bit
pattern `0x20` in different registers.

The [ACPI EC protocol, section 12.3.5](https://uefi.org/specs/ACPI/6.6/12_Embedded_Controller_Interface_Specification.html)
defines QR_EC and the zero response. Only the parked desktop trial can
issue this command, during the initial 25-sample observation window.
The EC query GPE and SCI delivery stay masked. No GPE status is cleared.
Require only SCI_EVT set, stable routes, the isolated enable image, no
pending enabled source and unchanged PM1. Use the existing serialized
transport with a temporary query binding, a 20 ms deadline and at most
one query. The awake diagnostic profiles retain their strict refusal.

The pinned Darwin DSDT identifies `0x10` as an SMB0 status notification
and `0x40` as an ambient-light notification. No subscriber runs during
this interval. Battery service takes fresh samples on resume. Handlers
`0xce` and `0xd0` are empty. Only these four codes or a spurious zero
can proceed. A lid, AC, sleep-button, performance or unknown code stops
entry. A poisoned exchange prevents subsequent EC commands.

After a handled notification, require clear SCI_EVT, idle ECSS, the
same armed EWLO, open lid, AC power and unchanged wake sources. Discard
all earlier samples and require 25 new consecutive checks. Any further
notification refuses the attempt. The later GPIO, ECSS and wake-vector
checks always require a quiet EC.

Look for `air72-notice` with the interrupted sample and response code.
`air72-watch` records the completed window before controller preparation.
A zero interrupted sample means the window ran uninterrupted. A valid
receipt must have the matching pair or one uninterrupted watch record.
For a refusal before S3, read the exit snapshot and the first
`air72-source-stop` reason. No button press is needed during rollback.

### Revision 31 rechecks the radio before releasing Home

Revision 30 returned from physical S3 with PM1 `0x8100` and 25 fresh
samples. No EC notification interrupted the window. The Air reset
the DDI buffer to `0x81`. Training restored `0x80000011` and both
post-wake CRCs matched the reference `0xf4d10207`. The operator saw
the restored desktop. The original Home process was still frozen.
PCI recovery and input attachment succeeded, then `air72-wlan` reported
`silicon=0`. This result covered multiple checks, so it cannot identify
the failed check or prove that the chip ID changed.

Revision 31 checks all 520 mappings and the five saved selectors before
writing. In addition to zero, allow the primary selector to point at
ChipCommon or the verified enumeration ROM, and WIN2 at a wrapper from
the original ROM. Re-read the chip, ROM location and interconnect layout,
restore the selectors and check every readback with bus mastering off.
The two normal Home DMA checks must still run. A changed selector is a
hypothesis until a physical receipt identifies it.

Look for `air72-radio-stop` in the exit snapshot on refusal. On success
`air72-radio` records the changed selector mask in order of offsets
`80`, `70`, `74`, `78`, `84` (hex). Require this record after input
attachment and before the Wi-Fi worker resumes. After wake, move a
window, check Wi-Fi, play a test tone and exit Home. Record association
and audible sound separately from provider and codec discovery.

### Revision 32 restores the observed primary radio window

Revision 31 completed the 25 wake-source checks without an EC event
and restored the display, workspace and input devices. It stopped at
the primary BCM4360 selector. The live value at PCI offset `0x80` was
`0x18003000`, with `0x18001000` saved before sleep.

Allow this exact pair on the Air7,2. Check all five selectors first
and report every unexpected change. The first write restores the
saved primary value and checks its readback before any access through
the aperture. The inherited value is never used as a mapping target.
Chip and ROM checks, selector handback and DMA admission still apply.

Check `air72-radio-window` between input attachment and `air72-radio`.
Bit zero of the reset mask must agree with the two values. A retained
window can pass without exercising the observed reset case. Check the
original Home process for new frames and verify Wi-Fi and audio separately.

### Revision 33 restores radio control and recognizes the reset codec

The revision 32 Air restored both radio selectors and thawed Home.
The operator restarted the first slow session after input attachment.
The second added 448 frames and exited cleanly. Wi-Fi requested
`0x00103c10` at `0xb4` before its first scan turn. The request was
refused. No packet DMA grant was issued. That request does not tell
us the exact pre-sleep or live Device Control values.

Save the radio's Device Control before sleep. Check the wake value
against the saved control before changing selectors. After validating
the chip, ROM, selectors and bus master fence, restore only the low
16 bits through the kernel's PCI interface. Permit differences only in
maximum read request size, relaxed ordering, auxiliary power and no-snoop.
Leave the adjacent write-one-to-clear status and STA's config permissions
alone. Require `air72-radio-control` between the window and silicon reports,
with the saved value read back. Check publication and association separately.

The codec returned its own ID in the subsystem field. Only the Air7,2
resume path admits that identity on the matched controller at codec zero.
Require the CS4208 revision, audio function group with unsolicited response
support, raw speaker and headphone defaults, GPIO, both routes and amplifier
capabilities before enabling output. Keep the actual subsystem ID through
shutdown. Cold boot still requires the Apple ID.

Compare `air72-cost` before sleep and after panel recovery in `panel.log`.
Both samples run with Home parked and interrupts masked. They compare the
boot cache snapshot, power and frequency registers, firmware interrupt
counts, an integer dependency chain, a small memory loop and 64 clock reads.
No MSR writes are made by this measurement. Check desktop responsiveness
separately. The two Settings first draws took 50 and 39 ms on revision 32.
That boot did not run a network scan, so a long scan cannot explain the lag.

Keep AC and the direct workspace drive attached and the lid open.
After wake, drag Settings, check for networks and a connection, play
a test tone and exit Home normally to save the full session.

### Revision 34 restores the saved memory types

Revision 33 returned with the same CR0, PAT and requested CPU ratio.
IA32_MTRR_DEF_TYPE changed from `0xc06` (default write-back) to
`0xc00` (default uncached). The memory loop took 142 µs instead of 3 µs.
The operator saw Wi-Fi connect, followed by a freeze. The last snapshot
ended at input attachment. It cannot identify the cause of the freeze.

The Air S3 path saves the Broadwell BSP map with Home held, interrupts
masked and the timer parked. It runs on CPU0 only. Never use this sequence
with other CPUs running. Check the exact five uncached ranges covering
the PCI hole, the remaining five disabled slots and all eleven fixed
registers before accepting the source. On wake, first restore the PCI
routes and run the isolated timer check. Before allowing USB DMA or normal
dispatch, verify the processor, root, display lease, PAT and MTRR capability.
An unchanged map needs no writes. Admit a changed map only with the
observed default `0xc00`.

Follow the [Intel SDM MTRR update procedure](https://cdrdv2-public.intel.com/874240/325462-090-sdm-vol-1-2abcd-3abcd-4.pdf#page=3635).
Enter cache no-fill mode, flush caches and translations, disable MTRRs,
restore changed ranges with readback, and enable the saved default last.
Flush again and restore CR0 and CR4. Require the entire map to match on
fresh readback before continuing. A failed restore takes the reset path.
The host model covers retention, default-only loss, all ranges changed,
each write failure and final drift. An isolated Q35 TCG check executed
the register helpers in a guest with global pages both on and off. It
verified the two default types and restoration of CR0, CR3 and CR4.
The generic Q35 sleep test does not exercise Apple firmware.

Require `air72-mtrr` after step 5 and before the SCI snapshot. The SCI
readback precedes the resumed timer records. Revision 34 on the Air
confirmed this order. The original host fixture misplaced the cache row.
Compare both `air72-cost` rows including cache equality and the fixed work
times in `panel.log`. The foreground saves `services.log` after radio and
audio discovery, before releasing Home. On the first connected callback
after DHCP, the radio signals the foreground to try one `link.log` snapshot.
This file records reaching the connected loop, without logging network
identifiers. The snapshot is optional and never substitutes for `exit.log`.

After wake, confirm Wi-Fi stays linked while dragging Settings and playing
a test tone. Keep Home active for at least 30 seconds, then exit normally.
If the desktop freezes, note whether the pointer and keyboard still respond.

### Revision 35 services the trackpad during frame waits

The [revision 34 return](machines/macbookair7-2-current.md#sleep-and-wake-on-air72)
confirmed memory type recovery, Wi-Fi connection and a clean exit.
The operator noticed lag while moving the pointer. The Air7,2 builds
were missing the bounded USB service used on Air6,2 and Air7,1.

Both Air7,2 Home builds now check for a completed 0291 transfer during
input scans, display uploads and up to 16 times per ordinary frame flip.
Service uses the existing pointer and gesture code. It leaves unrelated
events in FIFO order, skips a busy controller and stays out of the first
flip and firmware handback. Run `make test-air72-trackpad` to check the
real ring paths, product and topology checks, rearm, wrap and flip guards.

After wake, move the pointer in circles without pressing for 15 seconds.
Drag Settings continuously for another 15 seconds, scroll and click.
Check Wi-Fi, play a test tone and exit normally. Record the feel of
free motion and dragging separately. Look for `air72-trackpad` in
`exit.log`. A nonzero `during_wait` shows the flip path actually handled
input. Require every serviced transfer to rearm. Compare contact dispatch
gaps, oldest and latest queue ages and cursor blit times with revision 34.
These intervals overlap. Do not sum them or count a quiet run as evidence
that latency improved.

### Revision 36 retains the audio worker

Revision 35 completed playback after starting the audio driver on wake.
Revision 36 starts the ordinary Air7,2 audio worker when Home opens.
It must complete jack detection before sleep. The foreground freezes
Home and refuses a PCM owner, pending operation, active playback, or
jack work still in progress. The worker cannot start another operation
while parked. Silence the retained buffer, stop the stream, mute the
codec and check the PCI command changed from `0x406` to `0x402` before
parking the workspace.

After the PCI owner restores memory decode at the original BAR, require
the same controller, subsystem, DMA width and stream layout. Check both
buffer descriptors against the retained sample allocation. Reset and
discover the muted CS4208 with DMA disabled. Keep the existing Air7,2
wake-only codec checks. Re-enable DMA only after validating the route.
Keep the volume, playback buffer and descriptor list, resample the jack
and require a new playback request. A failed transition ends the trial.

Run `make test-audio-service test-hda test-air72-peers test-air72-power-report`.
The host model covers two audio park and restore cycles, playback after
wake, busy refusals and controller, codec and DMA mismatches. On the Air,
check for `air72-audio-park: quiet=1` before workspace unmount and
`air72-audio-restore: retained=1` before the services checkpoint.
After wake, check Wi-Fi and play one test tone in Settings. Confirm
normal sound, drag Settings briefly and exit Home. A clean return alone
does not establish that the operator heard the tone.

### Revision 37 retains the SMC worker

Revision 36 restored the running audio worker and completed two test
tones on the Air. Revision 37 transfers the startup keyboard light
signal to the ordinary SMC worker before Home opens. The worker reads
AC and battery state, fan speed, lid position and keyboard light metadata.
The foreground freezes Home and tries to hold the worker at a complete
AC bracket with no pending command, undecoded reply or light change.
Retry within the existing startup deadline. The signal code can use the
transport for failure reporting only while the worker is held.

On wake, verify the LKSB key metadata while the worker is still parked.
Discard the prior battery cache, fan and lid observations, and keyboard
light baseline. Resume the same worker with a new battery epoch. Allow
up to five seconds for fresh AC and battery data, the fan, LKSB metadata
and two consistent open lid readings. The keyboard light remains
write-only. F5 establishes off before the first F6 request.

Run `make test-smc test-air72-power-report`. Check `air72-smc-park`
before the audio fence and `air72-smc-fresh` after audio restore and
before the services checkpoint. The epoch advances once and the battery
generation increases. After wake, check the AC percentage and Wi-Fi.
Press F5, F6 and F5 with a brief pause between keys. Play a test tone
and exit Home. Check the light and battery summaries at exit.

### Revision 38 enables hotkeys before Home starts

Revision 37 recovered the SMC and completed a test tone, but the
operator reported that the hotkeys did nothing. Home reads
`SRV_LIGHT_ACTIVE` once. The S3 path installed the light profile after
wake, long after Home chose its keyboard handlers. Start the same
services as ordinary Home before launching the desktop. Keep USB
hotplug disabled in this trial and retain the existing services on wake.

The return check requires `air72-home: services=1 hotplug=0 smc=1`
followed by `air72-hotkeys: panel=1 keyboard=1 volume=1` before Home
parks. A second initialization after wake fails the check. The report
lists accepted key requests separately from the wake result. Empty
lists mean no successful presses were observed.

After wake, pause a second between taps. Check F2 then F1 for panel
brightness, F5 then F6 then F5 for the keyboard light and F12 then F11
for volume. Check Wi-Fi, play one Settings test tone and exit normally.
Compare the requests with the panel and keyboard light summaries at
exit. Confirm the keyboard light visibly turns on and off because a
successful request alone cannot establish that the light changed.

### Revision 39 starts input before sleep

Revision 38 passed the three hotkey checks. Its keyboard and trackpad
first came online after S3. Revision 39 uses the built-in top case on
port 5 before Home starts. The driver pins the workspace mount and saves
the USB descriptors before class setup can overwrite the control buffer.
The SD reader and Bluetooth hub remain deferred. Wi-Fi association
still starts after wake.

Home runs for six seconds before the automatic sleep attempt. Move the
pointer briefly, tap and release Shift, then lift your hands. Leave the
lid open, AC and direct workspace attached, and SD slot empty. Follow
the power-button instructions in the Ubuntu launcher. After wake, move
the pointer again, type a few letters into Text, try the brightness
keys, check Wi-Fi, play a Settings test tone and exit normally.

While Home is frozen the input worker exits between complete polls.
Check both Stop Endpoint completions and the stopped contexts for
trackpad DCI 7 and keyboard DCI 5. Discard late reports and keep the
old rings allocated through controller reset. Require a fresh disk
and matching top case descriptors before restarting the poll worker.
Run `make build/tests/xhci-host test-air72-power-report` followed by
`build/tests/xhci-host --integration-lifecycle`. Check `air72-input-start`
before Home, `air72-input-park` before USB unmount and `air72-input`
after the panel returns. USB report counts belong to separate slots.
Presentation counters cover the whole Home session. Zero input reports
do not demonstrate interaction.

### Revision 40 sleeps from connected Home

Revision 39 passed the active input check. Its first Wi-Fi association
started after wake. Revision 40 uses the private Air7,2 S3 entry marker
to arm one sleep after five seconds on a saved connection. The controller
requests a normal disconnect only when the transmit path is idle.
A queued user disconnect or a detected loss takes priority.

The first lease must stop and clear its address. Require the STA fence,
balanced DMA mappings, cleared session keys, an idle network provider
and a scrubbed pool. The controller blocks before a second connection
can be published. Only the foreground freezes Home and retires input,
audio, SMC and workspace activity. On wake the radio checks the retained
pool, PCI identity, 520 BAR mappings, selector windows and chip layout
with bus mastering disabled. Once the workspace and services return,
rescan and reload the saved network catalog. Reuse the parked network
worker for a fresh association and DHCP exchange.

Run `make test-air72-bcm4360 test-air72-power-report`. The `homesleep`
case checks the controller handoff, refusal of a dirty pool or running
worker, recovery of the PCI window, rescan and second lease. The return
checker requires the first lease to retire before the Home freeze, then
a fresh link checkpoint, second lease and clean shutdown. A connection
alone does not prove Internet access or preservation of open sockets.

Use AC, an open lid, no SD card and only the direct workspace USB.
Leave the saved network alone. If Home stays awake for a minute, exit
normally and return for diagnosis. If the display stays dark 15 seconds
after Home sleeps, tap power once and release immediately. After wake,
wait for automatic Wi-Fi, try typing in Text and play a Settings tone.
Exit while connected. The launcher prints the recovery steps before
reboot.

Release `1f82509c2c4c211b` from `054d358cb` returned twice. The first
session, `000663514af7dec1-00`, refused before Home and USB shutdown.
The Thunderbolt switch command stayed zero through all 251 reads. The
controller command field retained its unread sentinel. The second session,
`000663515f848ad3-00`, passed that check on its first read. Its independent
EFI trace and all 12 archived hashes verified.

The first lease completed DHCP in 175,020 microseconds. The controller
retired 438 mappings, paused the worker and scrubbed the pool. Home PID 2
resumed with the same front buffer and presented 763 more frames.
The second automatic join completed DHCP in 142,757 microseconds. The
operator confirmed the test and the log recorded one completed tone,
1,902 trackpad reports without errors and clean exit. The initial checker
mistook zero worker packets on the idle first lease for missing DHCP.
Replay checks both bootstrap responses separately, permits idle worker
counters and requires enough transmissions for every discovery and request.

### Revision 41 requests sleep from Home

The attended image removes the five-second timer. The SrvrOS menu offers
Sleep during the first saved automatic connection. Only the registered
desktop's primary thread may submit a request. The kernel checks that Home
owns the session, audio and storage are idle, and the lid is open with
a fresh sensor reading. The radio worker accepts one request, gives
disconnect and link loss priority, then uses the revision 40 shutdown
and resume sequence. The menu disappears on acceptance. The receipt must
contain exactly one menu request before the first lease retires.

Keep AC and the direct workspace USB attached, leave the lid open and the
SD slot empty, and leave keyboard illumination off. Wait for Wi-Fi. Type
a disposable line in Text and leave the document open. Choose Sleep in
the SrvrOS menu. If the desktop stays awake for a minute, exit normally.
After 15 seconds of darkness tap power once and release. Skip the tap if
wake or reboot has begun. Check the original text, type another line, let
Wi-Fi reconnect automatically and play a Settings test tone. Exit Home
while connected. Discard the test text when prompted.

### Revision 42 leaves the USB Ethernet adapter inactive

Release `d3a982ab98957dcd` from `667f5573a` returned before Home in
session `00066351c285a0cc-00`. All five return hashes verified. Thunderbolt
passed on the first read and the workspace mounted on port 13. An extra
SuperSpeed device on port 12 raised the address count from four to five.
The input startup check requires the sleep topology before configuring
the top case. It refused the fifth device, saved the exit snapshot and
returned to Ubuntu. No menu request or S3 entry occurred.

The reference Air may keep the ASIX AX88179 on port 12 with the workspace
on port 13. Ubuntu enumerated `0b95:1790`, device revision `0200`, at
5 Gbit/s. Leave both in place. SrvrOS still uses the built-in BCM4360.
No Ethernet configuration, transfers or new network provider are requested.
The original four-device setup also remains supported.

The attended input path pins the adapter's addressed, unconfigured slot.
Require its direct port, SuperSpeed protocol, device and configuration
identity, idle control endpoint and absence of bulk and interrupt rings.
Keep all four required devices and reject any other connected port.
The normal peer stop loop stops EP0 and moves the link to U3. Recheck
the stopped endpoint and all links before sleep. The USB state receipt
counts seven stops on five devices, or six on four without the adapter.
The two active input endpoints have their own earlier stop check. The
wake reset retires the old slots and the fresh controller addresses only
the verified workspace and top case. No Ethernet reattachment is attempted.

Run the revision 41 menu and document test. The return checker compares
the recorded adapter state with the USB stop counts. Verify that Ubuntu
sees its adapter again after the trial.

Release `da32212ecfa10b1b` from `d52b977dd` passed on the Air in session
`00066351fce0d950-00`. All 12 hashes and six ordered Home checkpoints
verified. xHCI saved five devices with seven endpoint stops and separate
input retirement. The power button woke the same Home PID 2 with PM1
status `0x8100`. The workspace reopened, both panel CRCs matched and Home
advanced from 109 to 895 frames. Wi-Fi obtained its second DHCP lease.
The keyboard and trackpad delivered 18 and 2,038 reports after wake.
The operator confirmed that the unsaved sentence survived, continued
typing worked and the Settings tone sounded normal. Home exited cleanly
and Ubuntu reattached the AX88179.

### Revision 43 preserves keyboard illumination

The menu now checks fresh AC, lid and fan data before the radio parks.
Home freezes user tasks and waits for the keyboard worker to finish any
pending change. It saves the last completed level, switches off the light
and checks the dark keyboard before borrowing the SMC. After the new
sensor epoch starts, the worker must complete a fresh off command before
restoring a known level. LKSB is write-only. The log compares completed
commands, so the physical check still matters. An untouched keyboard
retains its unknown initial state and the normal first-F5 requirement.

Keep the lid open, AC connected and the workspace and optional AX88179
in place. Leave the SD slot empty. Let Wi-Fi connect. Press F5 once,
then F6 several times with short pauses until the keyboard is visibly lit.
Select Sleep from the SrvrOS menu. After 15 seconds of darkness tap power
once and release, skipping the tap if wake or reboot has started. Check
the brightness before pressing another key. Try F5 and F6, wait for Wi-Fi
to reconnect and exit Home while connected.

Release `4e7764601c008a36` from `ba233fa64` completed session
`00066352fe03ad29-00` on the Air. All 12 hashes verified. The SMC
accepted level 112 again after epoch 2 began. Four F5 and five F6
changes followed, peaking at 128. Shutdown switched the light off
with zero errors. Physical brightness still needs visual confirmation.
Home PID 2 advanced from 146 to 241 frames. Wi-Fi reconnected, the
desktop exited cleanly and Ubuntu recognized both network interfaces.

### Revision 44 automates Home sleep and return

Only the Air S3 entry image starts Home with `--air72-sleep-check`.
After five seconds of a saved connection and menu availability, the
desktop invokes the usual Sleep action. A refusal permits another try.
After the same Wi-Fi owner publishes connected generation 2 for five
seconds Home requests normal exit. A 90-second active-time limit
requests exit without claiming success. The return checker requires
the automated request, both leases, the checkpoint sequence and
confirmed reconnection. The timer cannot recover a frozen kernel.

Save work, keep AC and the workspace attached, leave the lid open
and leave the SD slot empty. The optional AX88179 can remain attached.
Wait for Home to go dark. After 15 seconds of darkness tap power once
and release. Skip the tap if wake or restart has begun. Let Home exit
on its own. If it stays open for two minutes, exit normally.

During the first wake the PCI owner compares the 26 original functions
with the saved suspended configuration after root and radio repair,
before restoring display and audio bus mastering. Bit N in each delta
mask means PCI inventory index N. A different command can be intentional.
Missing identities and BAR or bridge changes require separate handling.
The check performs no PCI writes. xHCI assigns the recovered input slot
to the new owner only after checking the disk and top case against both
live context pointers and excluding stale device records. USB masks use
bit N for root port N+1. An unaddressed port can still report a link.

### Repeat sleep preparation

The workspace logger keeps the original first-cycle filenames. After a
complete link checkpoint it can bind another cycle to that exact prefix
and use separate files such as `00000002-wake.log`. The host test runs
three cycles, rejects a changed or truncated link checkpoint and refuses
an existing next target. The SMC host test exercises two retained epochs.

The radio host model runs two S3 handoffs in one foreground session
with three saved-network leases. Each retired epoch must have stopped
the worker, cleared its state, released DMA and scrubbed the pool.
The second request requires a committed first link checkpoint. Test
`homesleepnolink` covers a lost checkpoint and normal exit. The event
model starts the second sleep with SCI enabled, a masked route and
empty GPE enables. It borrows only the power button and lid bits and
never switches back to firmware mode. It verifies refusal and rollback
as well as successful wake. Run `make test-air72-bcm4360 test-air72-events
test-air72-peers test-air72-power-report` and
`build/tests/xhci-host --integration-lifecycle` after building the host.

### Revision 45 exercises two sleeps in one Home session

Revision 44, release `199fccf851dbcab4`, saved session
`0006635356e144d9-00`. The 12 hashes, six recovery checkpoints and
power-button wake verified. Home PID 2 presented 80 more frames and
the top case delivered 255 trackpad reports without errors. The second
DHCP exchange completed in 184,746 microseconds. The operator exited
Home manually. The clean exit verifies recovery, but automatic exit
requires a separate acknowledgment. The old test waited for a Wi-Fi
provider ID that the driver's rescan had already retired.

The first wake left PCI functions 20 through 25 inaccessible. The
camera and SSD lost BAR assignments and the upstream Thunderbolt
switch lost its bridge window. The new park checks their identities,
disabled commands, disabled parent paths, switch bus numbers and absent
descendants. It compares the dormant BARs against fresh readings through
entry. It never enables those devices. The Wi-Fi endpoint and active
root resources still have to pass their own checks. A failed comparison
prevents entry.

Only the disk and top case had slots after recovery. Before a second
sleep both must be parked with matching context pointers and no other
slot. Bluetooth and the SD reader may have unaddressed links. Port 12
can also have one if the first inventory qualified the AX88179. The
controller uses a new pinned DMA arena and the panel takes a fresh
baseline. Home keeps the first ACPI handoff, rechecks the kernel DMA
mapping with interrupts masked and consumes the first mount ticket
once. The second receipt must continue the exact first `link.log`.
The collector saves `00000002-wake.log` and six numbered checkpoints.
The verifier checks both timer returns, workspace generations 2 and 4,
the same compositor with advancing frames, fresh sensor samples and
three complete Wi-Fi leases.

**Attended test.** Save work. Keep AC, the workspace drive and any
detected AX88179 attached. Leave the lid open and the SD slot empty.
Let Home run without opening apps or clicking Sleep. For each of two
dark screens wait 15 seconds, then tap power once and release if still
dark. Skip the tap if the machine is already waking or restarting.
After the first wake, let Home reconnect and request the next sleep.
After the second, wait for automatic exit to Ubuntu. If Home stays
awake for two minutes, exit normally. If still dark 60 seconds after a
tap, power off and restart. Photograph a persistent stop message.

### Revision 46 retains the display power request

Revision 45 (`94ac2a793`, release `5467dd80d51a9c9e`) returned one
session, `000663548d4dbfaf-00`. All 12 hashes matched. The first
power-button wake restored Home PID 2 and passed both panel CRCs. Home
presented four more frames, rejoined Wi-Fi and requested sleep again.
The second lease retired and the USB, PCI, DMA and ACPI checks passed.
The driver stopped before the second USB halt and S3 entry. It reopened
the workspace, saved the exit log and restarted. There is no second
wake receipt.

The second baseline passed. At step 1 the driver read `0xc0000000`
from `0x45404`. The first park had asserted the driver request, and
that request was still set along with the power status. The old entry
check required the initial firmware state on both passes.

Revision 46 requires `0x40000000` on first entry, issues one driver
request and verifies `0xc0000000`. On repeat it requires a completed
panel handback, the same pinned display epoch and backing, and two
reads of `0xc0000000` without another request. A missing request or
changed lease stops entry. The ordinary post-reset recovery still
reopens the well if S3 resets it. The return checker requires the two
distinct `air72-well` records in addition to the existing two-cycle
checks. Use the same attended procedure above.

### Revision 47 handles a rejected second sleep

Revision 46 (commit `8be686a21`, release `a9c5c6ffc80786ec`) saved
session `000663553f76856b-00`. All 11 collected hashes verified. The
first power tap woke Home PID 2. Both panel checks matched and all six
checkpoints through a fresh Wi-Fi connection were intact. On the second
dark screen the operator tapped power, saw no response and forced the
machine off. Neither a second wake nor an exit was saved. This leaves
the point of failure open, including whether the machine entered S3.

The second preparation now samples the retained PCI devices and bridge
windows with USB still running. It records PM and EC status and flushes
`00000002-park.log` before unmount and blanking. That file must extend
the first link and end with successful rearm. It establishes preparation
only. The second wake must extend it and still authenticate the first
link from the parked volume. A missing, changed or out-of-order file
cannot qualify the two wakes.

A refusal after USB halt used to send the resumed controller through
cold recovery, which rejects the slots retired on wake one. It could
then reach shutdown with bus mastering already off and the screen dark.
On an awake refusal, check the retained owner, parked generation 3,
interrupts, peer state, DMA and PCI routes again. Use the reserved arena
once to rebuild the disk with fresh rings and verify its identity, sector,
workspace marker and first link read-only. Reopen with the original
ticket to save the refusal and exit. This path cannot write a wake record.
A failed rebuild signals 1–1 if available. A stop after fencing USB but
before the callback signals 1–2. In either case reset requires a verified
halted controller with bus mastering disabled. An uncertain state stays
parked. Use the same attended procedure above.

**Physical result on December 23.** Release `e4ad450a4ea51579` from
`2bf35cad6` produced session `000663558902fdbb-00`. The first wake
restored Home through a fresh link. The second preparation saved
`00000002-park.log`, verified PCI and DMA, blanked the display and
halted USB. The first EC arm passed. In the second arm the source
check saw PM status 1 and returned before pairing or collecting any
samples. The event owner restored the prior state. The awake abort
at stage 8 rebuilt USB, unparked the scheduler, reopened the volume
and saved `exit.log`. All 13 return hashes verified. The second S3
request never reached the sleep instruction.

EC status was `0x20` at rearm and event setup. An outstanding SCI
notification would fail the initial `sources_idle` check before the
later notification handler runs. The failing predicate was not logged.
When work resumes, capture the reason at the initial source checks
before deciding how to service a retained notification.

### December 27 merged regression

Release `f8075f2e626cb672` from `ad5dc43f0` ran revision 47 with AC and
the direct workspace USB. In session `000663973952e49c-00` the first
wake passed the kernel, panel, input and service checks. The compositor
presented four more frames and Wi-Fi reconnected. The second preparation
extended the first link log through `00000002-park.log`.

The second request stopped in step 3 before timer parking or wake
vector setup. The 14 recorded lines covering rearm, wake sources and
rollback matched December 23. The first arm passed. During the second
arm, `wake_window` recorded PM status 1 and returned before the second
status read, with no pairing or samples. The EC reported `0x20` at
rearm and event setup. The log cannot establish whether that notification
was still pending during the first idle check. Record the first failing
condition in the initial checks without relaxing the entry requirements.

Stage 8 confirmed that USB recovery was safe. Interrupts and scheduling
resumed, the workspace reopened and the trial saved `exit.log` before
the automatic restart observed by the operator. All 13 hashes verified.
There was no second S3 entry or wake.

### Early wake-source diagnostics

The December 29 trace build keeps the revision 47 wake receipts and entry
rules. On an early refusal, read the first `air72-source-stop` in
`exit.log` after the matching sleep request. The kernel saves the
failure in memory and prints it after attempting to disarm the lid.
This path adds no register reads, queries, retries or acknowledgments.

* `retained=1` identifies the repeat attempt. `initial` checks the
  combined status and the two banks of event enables.
* `before-fields` and `after-fields` bracket the EC reads. A reason of
  `ec-status` with value `0x20` means the EC still signaled a notification
  at that check. The value does not identify the event.
* `sleep`, `lid-ac`, `wake` and `paired-wake` identify the EC field.
  `ec-value` reports its raw byte. Transport failures identify the read
  step, with the status, rejected byte or transport error as applicable.
* `mask-other`, `mask-lid`, `after-ack`, `before-enable` and
  `after-enable` identify the masking and pairing checks. Later timed
  refusals retain the one-based `sample` field instead of `phase`.

Check the subsequent arm and event restoration lines independently.
A successful rollback protects the workspace but cannot count as a wake.

### Retained EC notification on the second request

The first December 29 run of release `ed149dd3bb0d2223` saved only
`boot.log`. The retry reached the second request. It recorded EC status
`0x20` at rearm, at event setup and at the first `before-fields` check.
That last check stopped the attempt before the timed observation loop
could query the EC. Arm cleanup, USB recovery and the exit snapshot
succeeded. The status alone does not identify a lid event.

The next revision 47 trial lets the retained desktop use the existing
single QR_EC query at that first check. The original arm must have
completed and the second arm must have verified EWLO. Require PM1 status
1, only the fixed power button enabled, masked SCI delivery, both GPE
enable banks empty, unchanged GPIO pads and exactly SCI_EVT at the EC.
The wake vector is still unpublished. Other early checks remain strict.

Look for `air72-notice: phase=before-fields retained=1 code=...` in the
second wake receipt or the exit log. A disappearing notification without
a command cannot be reported as a zero response. An actual response
must pass the same [passive notification checks](#revision-30-handles-a-pending-ec-notification-before-sleep)
as a timed query. A second notification vetoes the attempt, even if the
first reply was zero. After 1 ms, recheck the sources and pads, ECSS,
open lid, AC and armed EWLO. Require 25 uninterrupted samples before
controller preparation. The watch line reports only the timed window.
A poisoned transport precludes further EC commands and may halt before
the USB log can be saved.

Exercise the event model and receipt checks with `make test-air72-events
test-air72-power-report`. On the Air keep AC and the direct workspace
attached, the SD slot empty and the lid open. Wait 15 seconds after each
dark screen. Tap power once only if still dark and no keyboard flashes,
wake or restart have begun. If the keyboard flashes, skip the tap and
record the complete pattern. If still dark 60 seconds after the tap or
last flash, power off and restart. After two wakes let Home reconnect
and exit automatically. Verify both wake receipts and the final exit
from that same session.

### Second wake after the retained notification change

The December 29 run of `2ef7d8b64a398faf` (`0ddad206e`) saved a
power-button wake with PM1 status `0x8100` and lid status zero.
The first wake recovered USB, the workspace, Home PID 2 and Wi-Fi.
Session `000663cc4b585f6e-00` ends at `00000002-park.log` with a
pending EC notification at rearm and the retained checks complete.
There is no second wake receipt, EC query result or exit log.

The operator reported **2–1** on the second cycle. On this unmarked
revision 47 image that pair follows the S3 return, CPU context and
power-button checks, wake vector retirement and successful ACPI
cleanup. The entry code maps every xHCI reset and PCI root repair
failure to this pair before a full reset. It never reaches the timer
probe or a USB receipt on this path. The pair cannot identify the EC
event, controller fault or failed PCI check. The second copy of the
pattern was not reported.

Several root functions had zero PCI commands after wake one. The
retained host model can repair a displaced BAR with decode still
disabled. If the simulated firmware also grants decode or bus mastering
absent at capture, the plan stops before the first resource write. The
old image would signal 2–1 in that case or on any of seven controller
reset failures. This model does not establish the Air's second PCI state.

### Keyboard details for reset and repair failures

On revision 47 images with `air72-signal: pci-detail=1` immediately
before `air72-entry`, count the short flashes before each long light.
Only a 2–1 failure gets two more counts. Both copies include all four
counts, with a pause between copies. Other failures still repeat a
single pair. Video the keys until restart. Skip the power tap if lights
start. A full extended pattern can take about 42 seconds. Start the
60-second dark-screen timeout at the last flash if the keys light up.

| Counts after 2–1 | Check that stopped recovery |
| --- | --- |
| 1–1 | xHCI reset prerequisites or initial halted controller check |
| 1–2 | Legacy capability or controller ownership |
| 1–3 | BIOS handoff |
| 1–4 | Legacy SMI isolation or halted controller recheck |
| 2–2 | Bus plan or unsupported bridge BARs |
| 2–3 | Unsupported command or active bridge during a bus change |
| 2–4 | PCI command withdrawal or readback |
| 3–1 | Endpoint BAR layout |
| 3–2 | Bridge I/O or memory encoding |
| 3–3 | Bridge prefetch layout or replay |
| 3–4 | Root image, write or readback |
| 4–1 | Controller reset wait or timeout |
| 4–2 | Post-reset verification |
| 4–3 | Stale controller bindings |
| 4–4 | New decode or bus mastering on a displaced BAR or window |

Pass one `--short-before-long` per count to `tools/air72_power.py`
with `--s3-entry` and that session's `boot.log`. Include the full repeat
if seen. An isolated 2–1 leaves the detail unknown. The decoder reserves
2–1–2–1 for the older two-pair recording. Keyboard observations never
substitute for wake receipts. Run `make test-air72-peers test-smc
test-air72-power-report` for the simulated failures, pulses and decoder.

### Second wake controller reset wait

Release `9fd7ec52df59ffea` (`8daf1c5bc`, `pci-detail=1`) produced two
December 29 sessions. The operator reported **2–1–4–1 on both runs**.
Each first wake recorded PM1 `0x8100`, lid zero, USB workspace port 13,
six Home checkpoints and Wi-Fi reconnection. Home PID 2 advanced from
five to nine frames in `000663d1af7d531d-00` and from six to ten in
`000663d1b77a2f2e-00`. Both second park snapshots end with EC status
zero, the retained checks passing and rearm ready. Neither has a
second wake receipt or an exit snapshot.

The signal identifies the wait after the single HCRST write. The
controller identity, halted state, legacy handoff and SMI checks had
passed. PCI root repair had yet to start. On this build both delay
failures, a nonzero unexpected command and a reset still asserted at
the last poll all returned `XHCI_AIR_TIMEOUT`. A stuck bit remains a
hypothesis.

The next trial marks startup with `air72-signal: pci-detail=2`. Keep
the initial 1 ms quiet period, then check PCI ownership and disabled
bus mastering before each USBCMD read. Only HCRST alone permits
another 10 ms wait. Allow 100 waits for first wake and awake rollback,
and 1000 for the retained firmware wake. The latter uses the same
ten-second bound as the [Linux xHCI long reset](https://codebrowser.dev/linux/linux/drivers/usb/host/xhci.h.html#151)
used during [resume after power loss](https://codebrowser.dev/linux/linux/drivers/usb/host/xhci.c.html#1175).
This is an experimental bound for this Air. Never retry the write.
After USBCMD clears, require all the original halt, page size,
ownership and stale binding checks.

With `pci-detail=2` only, replace the previous 4–1 detail and add
four more outcomes. All other signals retain their meanings.

| Full pattern | Observation |
| --- | --- |
| 2–1–4–1 | HCRST alone was still set on the last allowed poll |
| 2–1–5–1 | Initial 1 ms quiet delay failed |
| 2–1–5–2 | A 10 ms polling delay failed |
| 2–1–5–3 | USBCMD read back as all ones |
| 2–1–5–4 | Another unexpected nonzero USBCMD value |

Count short flashes before each long light. The third count may be
five. Record the whole sequence and the repeat. After a successful
reset, the wake receipt records `air72-reset: waits_10ms=N` immediately
before `air72-wake`. A second count above 100 establishes that the
extra time was used. The count excludes the initial quiet delay and
register access time. Require both receipts and clean Home exit.

Exercise the actual reset loop with `make build/tests/xhci-host` and
`build/tests/xhci-host --integration-lifecycle`. Test the signal and
receipt paths with `make test-air72-peers test-smc test-air72-power-report`.

### Retained reader connection change

On December 30, release `2e918f955e2edb63` recorded zero 10 ms waits
on the first wake. Home PID 2 advanced from five to nine frames and
reconnected. The second park succeeded. With `pci-detail=2` the
reported 2–1–4–1 places HCRST alone in USBCMD through all 1000 waits
on the second firmware return. There is no second receipt or exit.
The former `pci-detail=1` failures remain ambiguous.

All three 2–1–4–1 sessions sampled the empty internal SD reader on
SuperSpeed port 14 in Compliance mode after the first wake. The
first two read `0x201343`, the latest `0x220340`. These samples predate
the second sleep request. [Coreboot's Broadwell S3 workaround](https://github.com/coreboot/coreboot/blob/main/src/southbridge/intel/wildcatpoint/usb_xhci.c#L156-L164)
mentions acknowledging Connect Status Change (CSC) even when it reads
clear. Coreboot clears multiple change bits across SuperSpeed ports.
The Air trial tests CSC alone on one port. Whether the reader state
affects the subsequent controller reset is unknown.

Keep AC connected, lid open, SD slot empty and only the direct
workspace drive attached. The trial marks startup with
`air72-reader-policy: port=14 csc=1`. After the first wake, park the
workspace and input pair and verify ownership, topology and an idle
controller before rearming. Read port 14 again. Permit a single CSC
acknowledgement only with the workspace on port 13, no deferred
Ethernet and one of the two stable reader values below. Preserve the
port reset change bit. Do not change link state, assign a reader slot
or issue any transfer to the reader. Keep reset limits, DMA isolation,
PCI recovery and awake rollback unchanged.

The second park file must include one `air72-reader` row between
`air72-repeat` and `air72-retained` with port 14 and `verified=1`.
The `csc` field reports whether the kernel issued a write.

| Before | csc | Required readback |
| --- | --- | --- |
| `0x201343` | 1 | `0x201343` |
| `0x220340` | 1 | `0x200340` |
| Other valid stable state or ineligible workspace configuration | 0 | Unchanged |

Refuse repeat sleep on instability, loss of ownership, invalid
topology or a readback mismatch. A skipped write leaves the CSC
hypothesis untested. Require both wake receipts with reset counts,
both sets of Home checkpoints, fresh frames in the same Home process,
three Wi-Fi connections and a clean exit before accepting two cycles.

### Reader reset change and pre-reset samples

On December 30, release `e518e389a5d9ac73` sampled the same port 14
value `0x201343` after the first wake and on both sides of the
acknowledgement at the second park. CSC was clear throughout those
samples. The port was still in Compliance mode with Port Reset Change
(PRC) set. The first controller reset took zero 10 ms waits. The
operator reported 2–1–4–1 on wake two. With `pci-detail=2` this
means HCRST remained asserted after ten seconds.

Initial discovery on this boot acknowledged PRC on the same port
(`0x201203` to `0x1203`). An earlier awake rollback on
`ed149dd3bb0d2223` rebuilt USB after observing `0x201343` without a
second firmware transition. The port sample alone cannot establish
the cause. Keep the same selection and verification checks as the
CSC trial. The only additional bit written is PRC in the same
neutral PORTSC write. This acknowledges a completed change. It
neither requests a port reset nor takes the link out of Compliance.

Require `air72-reader-policy: port=14 csc=1 prc=1` immediately before
`air72-signal: pci-detail=3`. In the second park, require the following
readbacks in the `air72-reader` row with `verified=1`. Other valid,
stable images and ineligible configurations skip both acknowledgements
and must read back unchanged. Loss of ownership, drift or a failed
readback stops repeat sleep. Leave the SD slot empty.

| Before | csc | prc | Required readback |
| --- | --- | --- | --- |
| `0x201343` | 1 | 1 | `0x1343` |
| `0x220340` | 1 | 1 | `0x340` |

On each firmware return the kernel samples the halted controller
twice under the existing PCI and DMA checks, before its one HCRST.
The Air's captured SSDT6 XHC1._PS0 names the fields below. The probe
only reads them. It does not invoke AML, follow a new BAR, change
power policy or sample during awake rollback. A successful wake
records `air72-pre-reset` immediately before `air72-reset`, with the
packed power value, raw reader PORTSC and a stability flag. All-ones
reads or disagreement in the sampled values make comparison
unavailable. Only the selected bits of each power register count.

| Power bits | SSDT6 field | Source |
| --- | --- | --- |
| 0 | CLK2 | MMIO 0x8154 bit 31 |
| 1 | AX15 | MMIO 0x80e0 bit 15 |
| 2 | SWAI | PCI 0x40 bit 11 |
| 4:3 | SAIP | PCI 0x44 bits 13:12 |

With `pci-detail=3`, the third count may be six. A second-wake
timeout has no USB receipt. The keyboard reports the first applicable
row below using only the saved samples. Compare reader connection,
enable, link state, power and speed (mask `0x3fe3`). Latched change
flags do not enter that comparison. A difference identifies a lead,
without proving that it caused the timeout.

| Full pattern | HCRST still asserted after 1000 waits on the second wake |
| --- | --- |
| 2–1–6–4 | Missing or unstable comparison |
| 2–1–6–1 | CLK2 or AX15 changed |
| 2–1–6–2 | First pair matched, SWAI or SAIP changed |
| 2–1–6–3 | Power fields matched, reader link fields changed |
| 2–1–4–1 | All compared fields matched |

On wake one, 2–1–4–1 still means timeout after 100 waits. All other
codes retain their version 2 meanings. Keep the two-cycle acceptance
checks above. Record any skipped write separately.

### Retained PCI access refusal

On December 31, release `7d0677361c610acd` recorded the first reset
with no polling waits. Home continued and Wi-Fi reconnected. Before
sleep two, port 14 changed from `0x220340` to `0x340` when the kernel
acknowledged both flags. The operator reported **2–1–4–4** under
`pci-detail=3`. For this code the second xHCI reset and its post-reset
checks had to pass. The failure came after two matching reads of the
PCI root resources and the bus plan, before the first root command
withdrawal or address write. The second reset wait count, power and
link samples were never saved. There is no second receipt or exit.
Whether the reader change contributed to the reset succeeding is open.

For a displaced BAR or bridge window, the planner checks whether
the live PCI command gained any low bits relative to the command
saved at that sleep. It refuses a gain even if the same device had
those permissions on the previous wake. The existing
`air72-resume-device` rows come after PCI repair and selective
re-enablement, too late to reconstruct the firmware values.

The `pci-detail=4` diagnostic keeps the identical reader policy and
PCI refusal. It copies the first wake's already verified register
image before the first command withdrawal. Only a completed root
restore makes this copy available. On the first successful workspace
reopen, save 13 `air72-root-image` rows immediately before
`air72-pre-reset`. Each gives the inventory index, first parked
command, firmware command and resource words starting at PCI offset
`0x10`. Endpoints have six words. The five bridges have nine, with
secondary status excluded from the word at `0x1c`. The host bridge,
xHCI, LPC and downstream devices are outside this set. Do not reuse
the diagnostic copy for address repair or as permission to enable DMA.

If a gain stops retained recovery, count four groups and their
repeat. The first group is **5** if this device's firmware command
and all sampled words match its first pre-repair image, **6** if
they differ. The last three counts are each 1 through 5. Given counts
`A B C D`, compute `n = 25*(B-1) + 5*(C-1) + D-1`. The inventory index
is `n // 7` and the added mask is `n % 7 + 1`. Mask bits 1, 2 and 4
mean I/O decode, memory decode and bus mastering. Report the first
offending index only. On builds without the withdrawal policy a
match still stops the trial. A first-wake
refusal or absent comparison retains 2–1–4–4.

Use `tools/air72_power.py BOOT_LOG --s3-entry` with one
`--short-before-long N` per group. Supply the repeat only if observed.
The decoder checks the release marker and translates the index to
the PCI bus, device and function. Keep the SD slot empty and the same
direct workspace connection. If the keys start flashing, skip the
power tap and record to the end. Allow 60 seconds after the **last**
flash for a restart. Only full receipts and a clean Home exit can
establish two successful wakes.

### Repeated firmware permission withdrawal

On December 31, release `fb7cc545a8ad6387` produced **5–2–5–3** on
the second wake. This gives `n=47`, index 6 and mask 6. Both firmware
returns showed the same MEI command and BARs. On wake one, the
pre-sleep command already included memory decode and bus mastering.
The repair withdrew both and left the device disabled. On wake two
the same permissions were new relative to the second park. Recovery
stopped during planning. The signal cannot identify later grants.

The first firmware return also left I/O decoding active on SMBus.
Its post-repair command was zero. The refusal on MEI left the second
SMBus state unknown for that run. The withdrawal policy checks each
of the following assignments separately.
The cached BAR0 values come from the Ubuntu PCI capture on this Air.
The kernel checks them against its own PCI inventory. The firmware
words and first parked commands come from the first SrvrOS receipt.

| Root | Header | Cached BAR0 | Firmware BAR0 | BAR4 on both sides | First parked command | Firmware command |
| --- | --- | --- | --- | --- | --- | --- |
| 6, MEI `00:16.0` | `0x80` | `0xc161b104` | `0xfed1b004` | 0 | 6 | 6 |
| 14, SMBus `00:1f.3` | 0 | `0xc161b004` | 4 | `0xefa1` | 3 | 1 |

All remaining BAR words must be zero. The existing BDF, identity,
class, revision, layout, range and stable-image checks still apply.
Record a bit only after the first repair has actually disabled the
matching device, restored its cached BAR and verified the full root
image. On a retained return require that bit, a parked command of
zero and the same exact assignment. Other gains on either function
stop planning, including a new permission on an unchanged BAR.
The diagnostic copy supplies no register values for writes.

Use the existing two passes. First clear bus mastering across the
plan, then clear decode. MEI follows 6 to 2 to 0 and SMBus follows
1 to 0. Use 16-bit command writes with full readbacks and verify
both selected commands are zero before moving any BAR. Neither
function receives an access grant or a device command. Leave all
DMA pages pinned. Withdrawal cannot establish that pending transfers
drained. Keep other refusal codes and the controller reset unchanged.

The startup marker `air72-withdraw-policy: roots=0x4040` precedes the
reader policy and `pci-detail=4`. Both receipts require an
`air72-withdraw` row. The first precedes the 13 root images. The
second precedes `air72-pre-reset`. The `mei` and `smbus` fields give
the cached BAR0 values. The `verified` mask identifies qualifying
first withdrawals. The `repeated` mask starts at zero and can only
contain verified bits on wake two. Bit `0x40` means MEI and `0x4000`
means SMBus. A zero bit does not prove a withdrawal. Check both
receipts and the full Home continuation before accepting this trial.

### Two native S3 wakes in one Home session

On December 31, release `cdbf89dcbb60f039` from `5488ed0dc` completed
both power-button wakes on AC with the lid open. The operator confirmed
both returns. The 17 snapshots from session `000663f5233119eb-00`
extend one another from startup through the clean automatic exit.

| Evidence | Wake one | Wake two |
| --- | --- | --- |
| PM1 status / lid status | `0x8100` / 0 | `0x8100` / 0 |
| Stable pre-reset power / reader | 3 / `0x1263` | 3 / `0x1020340` |
| xHCI reset waits of 10 ms | 0 | 0 |
| Verified / repeated withdrawals | `0x4040` / 0 | `0x4040` / `0x4040` |
| Workspace generation on port 13 | 2 | 4 |
| Presented frames in Home PID 2 | 5 → 10 | 10 → 14 |
| Wi-Fi lease after wake | 2 | 3 |

The first receipt saved all 13 PCI root images. Both cached BAR0
values matched the table above. On wake two the kernel again withdrew
MEI memory decode and bus mastering and SMBus I/O decode. The
`repeated` mask confirms both paths ran. The earlier MEI refusal
alone could not establish the SMBus change.

Before sleep two the reader acknowledgement changed port 14 from
`0x220340` to `0x340`. Both controller resets completed on the first
read after the quiet period. This run cannot isolate the effect of
clearing the reader flags. The retained EC query returned `0x40`
before field access. Both sampling windows completed 25 fresh checks.
The panel, input queues, SMC samples and Wi-Fi recovered on each
wake. All three DHCP leases completed and retired.

To replay an archived session, keep the numbered and unnumbered
checkpoints together. From the checkout with `SESSION` set to the
session directory, run

```sh
python3 tools/air72_power.py --s3-entry "$SESSION/boot.log" \
    --wake-log "$SESSION/wake.log" --resume-log "$SESSION/exit.log"
```

Check for 12 progress markers and `'cycles': 2` in the continuation.
The startup and first receipt alone cannot establish a second wake.

### Same-build repeat

On December 31, the Air booted the same release `cdbf89dcbb60f039`
again. The repeat used a fresh EFI trace and excluded all 38 earlier
sessions. Its one new session, `000663f583370d4a-00`, independently
passed both wakes and ended with a clean exit. The operator confirmed
both returns. The same Home process drew four new frames after each
wake, and all three Wi-Fi leases completed and retired.

| Observation | First boot | Repeat |
| --- | --- | --- |
| Home PID 2 frames | 5 → 10 → 14 | 5 → 9 → 13 |
| Port 14 before and after acknowledgement | `0x220340` → `0x340` | `0x201343` → `0x1343` |
| Port 14 before the second xHCI reset | `0x1020340` | `0x10202e0` |
| Second wake repeated withdrawals | `0x4040` | `0x4040` |

The two boots covered both eligible reader states. All four resets
completed without a 10 ms wait. The 13 first-wake PCI images matched
across boots. Both second attempts recorded early EC reply `0x40`
and repeated the verified MEI and SMBus withdrawals. The reader
state varied while the policy stayed fixed, so the two runs cannot
isolate the effect of clearing the reader flags.

## Remaining sleep work

The longest verified sequence is two consecutive wakes per boot.
Test real keyboard and trackpad input and audible playback after
each wake. Ordinary lid closure still uses connected idle. Busy
audio streams, other removable devices, battery operation and S3
lid wake remain open.
