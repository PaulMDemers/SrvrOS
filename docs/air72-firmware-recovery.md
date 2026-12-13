# MacBookAir7,2 recovery and memory-training bench

**Hardware status is unverified. Leave the original flash intact.** If the
memory initializer stops before DRAM, neither Ubuntu, the EFI boot order
nor a USB recovery volume provides an independent route back to the machine.
This diagnostic ends in a halt even when successful. It has no desktop,
visible success screen or complete flash image.

## Reference unit and bench requirements

On this Air, Linux exposes an 8 MiB NOR partition at offset zero, 4096-byte
erase blocks and JEDEC ID `ef4017`. The kernel calls the part `s25fl064k`.
[J113 sheet 46](https://www.informaticanapoli.it/download/SCHEMIELETTRICI/APPLE/820-00165/schematic-macbook-j113-82000165-05100385.pdf#page=46)
shows U6100 as W25Q64FVZPIG, the alternate SPI path at J6100 and a shared
connection to the SMC. The actual PCB and part markings still need checking.
A generic SOIC clip is unsuitable for the depicted WSON package.

The recommended setup is an independent computer, a compatible reader,
a separately programmable **removable** boot device or ROM emulator, and a
way to observe early progress with the screen dark. The
[820-00165 adapter list](https://www.cmizapper.com/board/macbookair/820-00165.html)
identifies a Hirose-12 connector and Medusa with A4060 or A4160 for chip
access. The vendor [also lists a plug-in ROM](https://www.cmizapper.com/buy/mattcard-macbook-air.html)
for this board family. Confirm arbitrary image support, full readback and
electrical isolation with the supplier before acquiring anything. A
preprogrammed replacement alone cannot run a custom test. Board service
by a technician with this equipment is another option.

Use the exact fixture's power and connection procedure. Verify the board
revision, populated connector, chip, signal levels, supply isolation and
absence of contention with the SMC and PCH. Do not guess a pinout, supply
power from two sources, hot-plug a fixture, or assume that a shutdown
de-energizes the board. See the [coreboot external flashing overview](https://doc.coreboot.org/tutorial/flashing_firmware/index.html).
Stop if those conditions cannot be established.

## Recovery rehearsal on an independent computer

The two Python tools in this kit use the standard library on Linux. The
optional dummy test also uses flashrom with its dummy programmer enabled.
Run the commands below from the kit directory, or use `tools/` as the script
prefix from SrvrOS. The inventory command alone runs on the Air.

```sh
python3 air72_recovery.py inventory
python3 test_air72_recovery.py
python3 test_air72_recovery.py --dummy flashrom
```

The dummy test uses a new temporary directory and synthetic contents only.
It simulates corruption of the descriptor, ME and reset sectors of an 8 MiB
device, restores, verifies and reads it again. It cannot validate an
adapter, physical wiring, chip protection, timing or boot selection.

1. With the Air off and the external setup qualified, obtain three separate
   full-chip reads of this unit using the reader's documented read-only
   function. Record the observed part, board, fixture, tool, time and
   read sessions privately. Repeat after independently re-establishing the
   connection. Use separate regular files. Never use a donor image, a
   running-system dump, copied files or the dummy fixture for recovery.
2. Keep all reads on encrypted storage with restricted permissions, away
   from source control and cloud sync. Compare and archive them in a fresh
   directory. Store the resulting SHA-256 separately from the backup.

   ```sh
   umask 077
   python3 air72_recovery.py archive air-original read1.bin read2.bin read3.bin
   ```

   The checker requires byte equality and distinct files. It checks a
   conservative [Broadwell descriptor layout](https://github.com/coreboot/coreboot/blob/f00ce1b8831e232ba8504a3b868e399d6e64b7ca/util/ifdtool/ifdtool.c),
   ME markers, a [checksummed firmware volume header](https://uefi.org/specs/PI/1.10/V3_Code_Definitions.html),
   a nonuniform reset vector and a visible board or model marker.
   The latter may be compressed. A rejection requires manual inspection.
   Passing cannot prove that the files came from independent reads or even
   this unit. Retain the original files and an offline copy on separate
   storage. Confirm identity against the physical machine privately.
3. Have the technician rehearse recovery on **detached spare media only**.
   Program the saved original to that spare. Disconnect the programmer in
   accordance with its instructions and independently read the spare again.
   Compare all bytes and the separately recorded digest. Supply the digest
   in the shell variable `ORIGINAL_SHA256`.

   ```sh
   python3 air72_recovery.py compare "$ORIGINAL_SHA256" air-original/original.bin spare-readback.bin
   ```

4. Before a custom trial, establish that the removable path actually
   supplies the reset fetches, boots the unmodified Apple copy, and that
   removing the fixture while safely unpowered restores normal startup.
   A normal boot alone could have used the original chip. Record independent
   bus selection evidence and check for unintended writes to the original.
   Confirm recovery still works with the test path disconnected.

## Memory-training evidence

`make test-air72-stages` uses two separate tests. The board test synthesizes
the training result and exercises the allocator and display guard. The
second takes the exact PEI call frame from linked romstage and executes
the pinned Samus Intel binary inside a new IA32 Unicorn instance. Only
the guest training code and a stub console callback can execute. Version
21 and 23 calls return -1. Version 22 reaches POST 0xdd00 and requests
a 32-bit read of [ME HFS2](https://github.com/coreboot/coreboot/blob/f00ce1b8831e232ba8504a3b868e399d6e64b7ca/src/southbridge/intel/lynxpoint/me.h#L106)
at 00:16.0 offset 0x48. This register is deliberately unmapped. No cold
ME reply, training success or graphics exclusion is inferred.

After a real success return, the firmware requires a readable MRC revision,
matching memory geometry and a valid low memory layout. It uses only a
dedicated 16 KiB CBMEM allocation for address-dependent patterns and their
complements. The latter must survive the switch out of cache-as-RAM.
An observer checkpoint requires matching memory and PCI data. The sample
cannot qualify the whole 8 GiB or establish memory timing margins.

**Before physical testing**, the recovery rehearsal, unit flash map,
firmware boot policy and a separately reviewed test image are still needed.
The image must preserve unit-specific data and use the correct firmware
interface table and initial chipset state. Establish an independent trace
for reset, entry, MRC completion or failure, sample readback and post-CAR
execution. A black screen or a POST start code cannot show success. Verify
the measured cold ME state, actual memory part and straps, both channel
decoders, frequency, capacity and repeatability, then characterize memory
independently. No GPU command submission is authorized by these tests.
