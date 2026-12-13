# Broadwell synchronous primary-plane flips

`intel_bdw_primary_flip` implements the primary-A arm and live-surface latch
sequence for already owned buffers. Host tests and a Q35 test guest exercise
the protocol with a modeled display. The ordinary desktop still uses its
inherited framebuffer.
This advances presentation in the [tear-free roadmap](intel-tearfree-roadmap.md);
the [Air current record](machines/macbookair7-2-current.md) owns native acceptance.

## Hardware sequence and scope

Intel's [Broadwell PRM Volume2c](https://cdrdv2.intel.com/v1/dl/getcontent/690789),
SHA256 `09b48addae09923e35dcbf0d07fcf8d578f060ac68d58c42bb9b66a76a7e0742`,
defines the relevant registers:

| Register | Offset | Role |
| --- | --- | --- |
| `PIPE_FRMCNT_A` | `0x70040` | 32-bit frame count, advancing at vertical blank and wrapping; printed page1207 |
| `PRI_CTL_A` | `0x70180` | Primary format/layout; async MMIO update is bit9; pages1247–1250 |
| `PRI_STRIDE_A` | `0x70188` | Fixed admitted pitch |
| `PIPE_SRCSZ_A` | `0x6001c` | Fixed admitted dimensions |
| `PRI_OFFSET_A` | `0x701a4` | Zero panning in this path |
| `PRI_SURF_A` | `0x7019c` | Double-buffered surface arm; pages1255–1256 |
| `PRI_SURFLIVE_A` | `0x701ac` | Actual currently used surface base; pages1221–1223 |

Only synchronous primary-A, non-stereo, unrotated BGRX8888 is supported, with
unchanged admitted gamma/CSC, linear or X-tiled layout and unchanged pitch.
The sole store writes the new surface to `PRI_SURF_A`. Plane control, routes,
timing, brightness, interrupts and other planes are untouched. `PRI_SURF` bit3
records a prior ring flip source: mask it for comparisons, never copy it into
a new MMIO arm. Reserved low bits, async, rotation and unsupported layouts refuse.

Both bases have256KiB alignment. Complete disjoint mapping extents must fit
the verified GGTT address space and include padded tiled rows, page rounding and the manual's
extra128-PTE display tail. The tail consumes translations, not an assertion
that128 extra RAM pages are fetched. Arithmetic supplies no mapping authority.

`PRI_SURF` takes a graphics address translated through the GGTT. The
documented translation bypass is a GAM arbiter mode, with no per-plane
selector or way to leave the inherited primary translation active for
another surface. Keep the two buffer addresses in the normal GGTT path.
[Broadwell PRM volume 2c, printed pages 537 and 1255](https://cdrdv2-public.intel.com/690789/intel-gfx-prm-osrc-bdw-vol-02c-commandreference-registers.pdf)

## Independent native prerequisites

The consumed-once source binds original owner/provider/lifetime, distinct
from/to mapping leases, root, epoch, sequence, admitted time, addresses, extent
and exact geometry. The device gate is8086:1626, not sibling acceptance.

Before every actual access, a future native provider must independently maintain:

1. The registered original device owner, root, epoch and request.
2. Both complete mappings and their pinned physical backing.
3. Completed rendering and CPU/device cache visibility before the arm.
4. The fixed enabled, non-stereo, resource/power-qualified pipe/route.
5. Firmware cooperation and exclusive plane programming, excluding competing
   MMIO and command-streamer posters throughout the pending request.
6. Independent exclusion/ownership of auxiliary readers/writers, including
   firmware/FBC/PSR, under the selected native protocol.

The sixth requirement maintains reader ownership; it does not claim that the
old front buffer's outstanding accesses have already retired. That separate
post-latch witness is mandatory before old-buffer reuse or translation teardown.
Synthetic proof callbacks, idle bits and saved samples establish none of these
native prerequisites. The first GPU mapping remains blocked on real bootstrap
DMA/cache/prefetch and firmware/display-reader ownership.

Each proof matches the exact source, mappings, original epoch/sequence, state
and a fresh bounded timestamp. An actual read/write callback must revalidate
the native access policy after the last clock immediately before ordered UC
access. The posting read is neither a live latch nor a device memory fence.

## Nonblocking lifetime and failure

`begin` checks exact geometry and matching programmed/live old addresses, then
arms one new surface. A pending/foreign flip refuses before an overwrite.
A known store requires posting readback and closing ownership admission; it
still returns pending. There is no frame-wait loop.

Each `poll` performs one finite batch: frame count, four geometry words,
programmed surface, two live reads and another frame count, then fresh ownership
admission. The caller schedules later polls outside blocking UI work. A batch
spanning more than one frame, reversed/foreign live transition, changed geometry
or lost ownership fails. A normal latch between live reads remains pending.

Completion requires both live reads at the exact new base and positive frame
progress since pre-arm capture. A frame change alone never completes a flip;
a stale matching live value without frame progress stays pending. Counter
arithmetic handles32-bit wrap, conservatively allowing up to eight frames.
Counter regression between polls, or a live surface reverting after a sampled
new target, refuses even when the total delta from the original frame is legal.

One100ms origin covers admission, store and every poll/final check, without
restarting on return to the caller. Each public batch requires positive clock
progress. Zero/backward/expired clocks refuse. At most256 polls are allowed:
the256th may complete, otherwise it fails without a257th batch. Providers must
themselves be bounded. No existing reset/preparation/HDA/outer policy changes.

Every started failure retains source and both mappings/backing, including a
definitely unissued or uncertain store. Known store counts survive callback
corruption. There is no automatic retry, restore, cancellation, unmap or free.
Source reuse, copied objects and callback reentry cannot issue another flip.

`DONE` means **surface latched**, not all-reader retirement or RAM release.
A future adapter must not call generic hardware `scanout_complete` or let the
next render reuse the old front before independent reader retirement. Timeout
or uncertainty retains both buffers and their address leases.

## Reset-free hardware trial

Broadwell can switch an enabled primary plane at vblank by programming its
surface address. The first trial keeps format, tiling, pitch and dimensions
fixed through both directions. Linux i915 uses the same surface register in
its [primary plane update](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/i915/display/i9xx_plane.c#L461-L472).

The isolated `intel_bdw_flip_trial` takes a reference primary CRC with both
images pinned, then asks the owner for a freshly timed forward request. It
polls the live surface, captures the primary CRC again, and compares it with
a caller-supplied alternate pattern CRC distinct from the reference. The
return request reverses the two exact ranges and mapping leases while
preserving root, owner, geometry and epoch. Its sequence must advance and its
admission time must follow or equal the forward latch. Each leg has its own
100 ms bound. Each CRC window uses the existing four-frame primary-tap
protocol and checks the two settled frames.

A clean capture with the wrong alternate image still allows one return and
records a failed trial. An uncertain latch or incomplete CRC cleanup stops
the sequence with the pins held. A change in the powered link between the
original and candidate captures also stops the trial before issuing a second
surface write. Final verification checks the inherited
surface latch, PHY and backing snapshot, and the original primary CRC. The
caller still owns retirement of both pins after the diagnostic.

On Air7,2, the boot interface describes a single 1440 × 900 framebuffer.
The [native census](intel-bdw-stolen-scanout.md#native-v55-ownership-gate-result)
observed two disjoint 6 MiB ranges outside the inherited fence, both in
firmware-reserved memory. It found no transfer to the OS. Using OS-allocated
RAM instead requires a live grant of GPU virtual addresses and publication of
the RAM into the GGTT under that grant. The [mapping path](scanout-transfer.md)
has host coverage. A hardware trial first needs an independently owned and
visible second image in the active X-tiled format and a native plane/CRC
adapter holding the display and both mappings across the trial.

## Private backing in a transferred interval

`intel_bdw_scanout_prepare` accepts a live transfer and an OS-allocated
surface backed by low 32-bit physical pages. It reserves a 256 KiB-aligned
GPU address and encodes every image and tail page against the transfer's
original entries. The existing publication transaction checks those originals,
writes and verifies the new entries, then restores the originals after the
provider confirms reader retirement. The provider must maintain real device
ownership, ordered MMIO and translation completion throughout.

`intel_bdw_scanout_copy_xrgb8888` copies linear XRGB8888 staging into an
inactive, CPU-owned unswizzled X-tiled buffer. It bounds the source and
destination, refuses overlap and initializes every padded byte and all 128
fetch-tail pages. The caller supplies the admitted pixel layout and writable
CPU alias, then establishes cache visibility before scanout.

`make test-scanout-transfer` joins this copy and publication to the round-trip
diagnostic. At the captured Air geometry the fixture checks 904 padded rows
and the tail. The simulated primary tap fetches through the published entries
and compares its CRC-32 with the CRC from the original linear staging image.
It catches a corrupted pixel, verifies the return flip, and holds range and
RAM while reader retirement is pending. The physical trial must verify the
native image with the Pipe A CRC tap.

The Broadwell memory reference reserves the legacy bit-6 swizzle fields,
and i915 uses no software swizzle on Gen8. On this Air under Ubuntu, the
same copy routine wrote a private i915 object through its write-back RAM
view. The fenced GGTT aperture returned all 1,296,000 visible pixels and
all 92,544 padded pixels as expected. This used an i915-owned object with
no modeset or scanout change. [Broadwell Memory Views, pp. 16–18](https://www.x.org/docs/intel/BDW/intel-gfx-prm-osrc-bdw-vol05-memory_views_0.pdf)
· [i915 Gen8 tiling policy](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/i915/gt/intel_ggtt_fencing.c#L534-L554)

## Fixed-mode presentation lifetime

The Broadwell presentation controller takes an already owned Pipe A route
and two live, disjoint publications. Its copy operation selects the inactive
buffer through the shared scanout lifetime and uses the mapped CPU update.
Submission registers the new buffer's reader before arming the surface.
Each poll checks the live latch. Once it has latched, the controller waits
for the provider's separate retirement of the old reader before allowing
another copy. Every delayed retirement poll checks the plane again. A
successful retirement callback also needs a final sample of geometry,
programmed address, both live reads and frame order under the original
100 ms deadline. If the old surface is queued or live again, the controller
keeps both pins. A timeout or uncertain store also retains both pins.
Closing stops new copies, finishes an in-flight request, then submits the
same vblank sequence to return to the inherited surface. The owner releases
the private mappings after that return and retirement are confirmed.

The joined host and Q35 fixture alternates between two mapped surfaces,
checks the new pixels after each latch, and restores the inherited surface.
It also withholds old-reader retirement and injects an uncertain surface
store. The controller requires a native owner for the mappings, cache
visibility, and display readers before it can back the desktop.

The fixed-mode backend registers through `display_present_prepare_owned`.
It checks the inherited CPU aperture address and live mapped-buffer owner
at registration. Each desktop session uses private CPU staging and retains
the inherited image until the first flip. The backend acquires a writable
alias of the exact inactive allocation and converts XRGB8888 staging into
unswizzled X tiles. It checks the lease at each service checkpoint, after
at most 64 KiB of stores, including row padding and all 128 fetch-tail
pages. The provider must finish cache publication and retire the writable
alias before the surface can be armed. A partial copy remains quarantined.

Polling checkpoints the normal
display service window and uses bounded waits. A clean process exit restores
the inherited image and retires its private readers. Another process can
reacquire the same two mappings with a later flip sequence. An uncertain
frame holds the display lease, scanout mappings and backing for recovery.

## Qualification and remaining integration

`make test-intel-bdw-primary-flip` exercises the actual C core against independent
queued/live device state. A frame may advance while the old surface remains
live: it must still return pending. Coverage includes late/mid-sample latch,
frame wrap, stale matching live values, foreign/pending flips, geometry changes,
ownership/visibility loss, every callback identity/progress mutation, every read
failure, proof fields/bits, uncertain stores, all clock positions, exact/+1us
endpoints, frozen polling and256th-poll outcomes.

The 10,000-case matrix, six rollback scenarios and ten joined CRC trials
run under fatal ASan/UBSan. The suite checks 22 runtime-detected compiled
weakening controls. Actual native compiler flags pass the2KiB frame limit;
ordinary and accepted CPU-context image plans exclude this core. An initial
test candidate missed the removed posting-readback control. Requiring every
intentionally wrong register read to refuse exposed it; all controls pass
after that fixture correction, with runtime checks unchanged.

Next supply the genuine mapping/visibility owner and native ordered register
adapter, bind old-reader retirement to the existing [buffer lifetime](scanout-buffer-lifetime.md),
then qualify full-buffer flips, inherited restoration and desktop presentation.
Host/QEMU success cannot accept the native provider or visible tear-free behavior.


### Native reset-free range observation

The isolated Air7,2 census accepts the additional boot token
`srvros.intel-scanout=range-observation`. Its version 9 report identifies
the exact GPU interval for the second X-tiled image, including the 128 tail
entries. The driver holds the display exclusion and VMM reservation guard
while it checks all 32 hardware fences, rereads the 1,484 original entries,
and checks all 32 fences again. The 42 display-reader words, PCI requester
state and firmware endpoint must agree before and after that interval.
Each entry must match both earlier complete
samples. This runs within the original two-second census budget.

The collector checks the entry count, digest and fence counts independently.
The source submits the observed interval to the same admission check used by
the GGTT transfer. The Air boot source currently supplies zero hardware
assurances. A verified observation therefore leaves the GPU range with its
original owner. A reset-free flip requires a native owner that can exclude
firmware and competing readers, maintain engine, DMA and cache ownership,
publish the OS pages and retire them after the return flip.


Version 10 reserves the same interval across the kernel's two GGTT handoff
paths before rereading the full original vector. The range receipt records the
reservation generation and whether cleanup returned it. The native source still
offers zero hardware assurances. In the local fixture, a provider holding the
required rights promotes that same reservation and keeps it through both flips
and the original mapping's retirement.

Version 12 also excludes CPU access through BAR2 to the first candidate
page, checks the original primary surface addresses, and records two frame
counts from Pipe A. On the Air, the guard covered `0xb2200000` while the
frame counter advanced. The next write-capable trial needs a device owner
that keeps the slot exclusive from the first PTE store through restoration
and translation retirement. [Air7,2 hardware result](machines/macbookair7-2-current.md#reset-free-primary-plane-flip)

## Driver-owned second surface on Air7,2

1. **Reserve a distinct GPU interval.** The opt-in `intel-private-range-v1`
   boot searches from the first GGTT table page after the inherited framebuffer
   fence and both firmware candidate surfaces to the end of the CPU-visible
   aperture. Only all-zero 64-bit entries qualify. A present scratch mapping
   and a nonzero invalid encoding both stay reserved. The existing interval
   registry arbitrates aligned runs against every other SrvrOS claimant.
   The trial rereads all 1,484 entries under the lease, rechecks the fences
   and original display, then returns the lease. A complete search can also
   report exhaustion or a conflicting display reader.

   On exhaustion, private-range receipt v2 also compares two complete PTE
   vectors at GPU address `0x10000000`, immediately above the CPU aperture.
   This covers 1,484 pages including fetch padding. It records how many
   entries are present, nonzero, or identical to the first. A uniformly
   populated vector remains occupied. Only an entirely zero vector can
   receive a temporary software lease, and the driver compares every entry
   again before returning it. Both walks use the existing read-only BAR0
   mapping and two-second pass deadline. The receipt covers this interval
   only. GPU submission, cache retirement and scanout authorization are
   separate milestones.
2. **Give the native driver control of who can use that interval.** Retain
   the exact lease and the boot display fence. Account for inherited engine
   contexts, pending work, firmware and display-proxy users before admitting
   new SrvrOS work. Every native binding and submission must reference the
   live driver's allocation. A zero PTE alone supplies no reader guarantee.
3. **Bind one private RAM page and roll back.** Pin the RAM, publish its PTE
   inside that interval, invalidate the translation, verify visibility, then
   restore the exact original entry. Release RAM only after translation and
   reader retirement. Keep the boot plane live throughout.
4. **Flip the complete surface and integrate desktop presentation.** Repeat
   the binding for the X-tiled image and fetch padding, verify distinct
   primary-plane CRCs across vblank, restore the boot image and CRC, then
   use that lifetime for the compositor. Physical acceptance requires
   repeated flips, rollback and retirement on the internal panel.

On the Air7,2, release `5d1fa7400ba472cc` exhausted the eligible CPU-visible
region. Release `51a95ee689defdf0` also examined a full surface starting at
GPU address `0x10000000`. All 1,484 translations pointed to the first page
of the active framebuffer on both passes. A private second surface still
needs its own backing and GPU address ownership. Release `a773b6292dc27551` exercised
the allocator portion of step 2 on the Air. The original framebuffer fence
stayed pinned while the allocator imported both firmware spans and lent
and recovered slot 8704. The driver-owned path keeps that firmware interval reserved through
rollback. Its one-page adapter accepts an exact, active transfer beyond the
classified end of both firmware buffers. A live provider must vouch for who
can submit work or read through the address. The mapping core revalidates
the grant and the expected old and new PTEs at each store.

The boot-page MMIO helper refreshes the timed provider proof for the
same boot owner, original display pin and exact loan before exchanging
either PTE, issuing invalidation or reading back the posted trigger.
It consumes the pending operation before calling the provider and checks
the CPU register mappings again before access. Loss of requester exclusion
or prior GPU completion at that boundary stops the operation and retains
the original framebuffer and any uncertain mapping.

The writer requires a separate, live check that earlier posted peer writes
to the exact loan have completed and that peer access remains excluded.
The joined bind checks this before requesting the GPU hold. It checks
again under the same loan through each store and invalidation, independent
of the five engine and L3 acknowledgements and the firmware and proxy
checks. A failure after the GPU hold was acquired retains the original
pin and the uncertain device state. A memory-drain receipt cannot satisfy
the peer check. [Intel VT-d specification, §6.5.4](https://cdrdv2-public.intel.com/774206/vt-directed-io-spec%20.pdf#page=124)

Every boot bind and both inherited-alias and full-surface observations
require a separate peer completion callback under the live traffic ticket.
After all five engines acknowledge closure and L3 reads low, the drain
passes the exact binding, pinned interval and ticket to the provider.
Completion discards that first low sample. The drain must observe a new
low-to-high L3 acknowledgement while the upstream paths remain closed.
Only then may a bind seed or exchange a PTE. The no-write observations
expose no GGTT writer or invalidation callbacks.

The drain captures firmware, display-proxy and peer exclusion generations
before checking the pipelines. A missing provider refuses admission.
The same generations must remain live through rollback and GPU reopening.
Before releasing the ticket, the drain verifies the expected final PTE
(including a permanent scratch seed), live plane and GPU block. The
full-surface observation rechecks both translation vectors, including
the alternate surface's fetch tail. The drain revalidates ownership after
the final clock read. Pending writes or lost exclusion while blocked
retain the ticket, interval and display pin for recovery.

Run `make smoke-scanout-owned-page` to exercise the mapping core inside
SrvrOS under QEMU. The fixture uses slot 12291 and models the device owner,
page table, active plane and translation invalidation. It covers mapping and
exact rollback of zero and populated entries, a shortened import, a missing
grant, an outstanding reader, owner loss, plane movement and failed rollback
invalidation. The MMIO cases run the Intel writer with the target entry at
byte 24 of its register page, check both posted invalidations and reader
retirement, and inject a wrong alias, missing L3 acknowledgement, lost CPU
port exclusion and reopened WiDi. Rollback now verifies the original PTE
immediately before releasing the device block and again after all six
clients reopen. The address and RAM remain reserved during those checks.
A changed entry or release timeout quarantines the address and retains
the RAM. The guest serial transcript is in
`build/tests/scanout-guest/serial.log`.

The same guest runs the full 1440 × 900 X-tiled flip and return with 1,484
translations, including the fetch tail. It checks the original translation
vector on each CRC sample. A distinct cached vector models display fetches
after the posted invalidate. With a stale vector or wrong pixels, the
candidate CRC fails and the modeled original returns. An uncertain return
keeps both mappings pinned. This Q35 fixture exercises the production flip
and publication cores against modeled display registers and translations.

The GPU-only case places the alternate beyond BAR2 and fills the backing
through the CPU mapping of private RAM. An existing sealed driver loan
supplies the GGTT limit and exact originals. The full-surface writer performs
aligned QWord exchanges against the expected entry using the pinned UC
GTTMMADR window and preserves the original firmware footprint. The host VMM
fixture verifies all four aliases as one contiguous writer window, including
refusal if a later page is missing or a closing alias check fails. Publication
still requires a hardware provider for display-cache invalidation and reader
retirement. The Q35 range belongs to the model and supplies no native grant.

The isolated Air7,2 alias trial (`intel-edp-alias-flip-v1`) checks the real
panel's vblank latch and return without changing translations or rendering
to a new buffer. It reserves 1,484 existing translations at GPU address
`0x10000000` and accepts them only when every entry references the pinned
first page of the inherited framebuffer. Pipe A's exclusive UC register
alias and read-only GGTT mappings stay pinned while the test observes the
original, alternate and restored CRCs. The alternate CRC must be stable and
different. The return must restore the original base and CRC. Unknown
hardware state retains the pins, and a clean result saves to USB and
returns to Ubuntu. This diagnostic leaves writable surface ownership open.

The first native release `b5a4987fa27d6a11` stopped at stage 5 before the
plane write and returned with intact USB evidence. The retry registers
read-only GGTT aliases under the existing two-page exclusion guard. The
companion `intel-edp-alias-admission` receipt identifies the failed check,
the MMIO page or candidate PTE index, any conflicting CPU mapping that the
guard found, and the last link check.

The corrected release `b1c2e08c833390d0` completed both native latches on the
Air7,2. Arm and latch advanced from 949 to 950 and from 956 to 957. The three
Pipe A CRCs were `0xf1b55c7c`, `0xb6a2f285` and `0xf1b55c7c`. The trial
verified seven full translation observations, retired the temporary state and
saved the result to USB before Ubuntu resumed. This qualifies the native
plane programming, frame tracking and rollback. Ownership of distinct
writable memory and sustained compositor use still need hardware evidence.
[Air7,2 unit record](machines/macbookair7-2-current.md#current-air72-work-on-pr-301)

The version 2 receipt qualifies four consecutive round trips under one
display lease and the same read-only translations. Each pair has fresh
forward and return admissions, separate frame and CRC evidence, and its
own original-image restoration. The collector checks all four pairs and
their order. A failed pair ends the series. Uncertain restoration retains
the affected owner and mappings. The guest writes no pixels or GGTT entries.

Versions 3 and 4 use `0xffa00000` as the alternate surface, near the top of
the 4 GiB GGTT. The same 1,484 read-only translations fit in the final
three GTTMMADR pages, each checked against the reserved PCI resource.
BAR2 is still 256 MiB. This checks whether Pipe A uses the upper address
bits for both latch and pixel fetch. The previous receipt versions keep
their original address and the collector verifies the address for each
version. The desktop fixture separately exercises two modeled writable
surfaces beyond BAR2, including owner exit, reopening and exact PTE
restoration. The physical alias test carries no authority to change
those GGTT entries.

Version 4 first reserves an unused 1,484-page low-memory extent and scans
all 65,536 BAR2 translations twice while the original Pipe A surface is
live. Each read-only register window must retire and the two table hashes
must agree before the flip series runs. The extent remains reserved for
the one-shot boot, with zero GGTT or candidate pixel writes. The result
describes the lower translations observed in that
window. Direct peer DMA, outstanding GPU completion and a writable
second scanout grant remain separate.

### Rendered flip inside the Air boot fence

The [fenced transaction](../kernel/diagnostics/intel_bdw_existing_flip.c)
uses the mapped alternate at GPU offset `0x01080000`, CPU aperture
`0xb1080000`, physical backing `0x8d081000`. It leaves the full boot
fence protected. Only its owner can supply this operation. There is no
allocator grant, GGTT store or translation invalidation.

The fenced drain, rendered flip and native Air peer trial share a
CPU0-serialized reservation on the registered boot fence. Each top-level
operation owns a distinct generation. A retained operation blocks all three paths.
In the Air trial the reservation spans CPU guard admission, both PCI
command changes and peer root restoration. The route probe checks the
alternate aperture exclusion, submission ports, four pinned PTE pages
and display readers before and after the second full GGTT walk with PCI
command 7. The trial cannot call a nested writer under this reservation.
An eventual native flip needs its own hardware ownership callbacks
under the same reservation, with no gap between exclusion and painting.

The writer embeds its own [traffic drain](../kernel/diagnostics/intel_bdw_boot_drain.c)
under that reservation. The drain requires all five engine replies, WiDi
exclusion and idle queues. The peer provider must confirm destination
completion under that live ticket before a fresh low and rising L3
acknowledgement can count. Check the policy on both slices and all four
banks per slice before and during the hold. Release the short traffic
ticket and confirm reopening while retaining the writer's display pin
and boot reservation. Neither a prior standalone drain nor a memory-only
VT-d result satisfies this interface.

The writer rechecks the original firmware, proxy and peer generations
and the enabled peer root during CPU access and at flip boundaries.
The forward plane source must use the same CPU page table root as the
drain. Plane and CRC providers must enforce exclusion on each access.
No native provider on this Air currently issues the required traffic
hold or completes earlier peer writes to GPU destinations.

The driver pins the display and checks both 1,484-entry translation
vectors, including the 128-page fetch tails. It checks all 32 fence
descriptors around each walk using the native peer probe's register
sequence. It requires a continuous hardware ownership generation and
retirement of prior readers before opening a CPU alias. The CPU saves
the 1,356 image pages, fills 904 padded rows with `0x00306090`, requests
device visibility and checks every word. It closes the alias before arming
Pipe A. Only the display needs the additional 128 translations. The CPU
mapping stops after the last complete tile row so the aperture cannot
detile a partial row into pages beyond the checked interval.

Forward admission must identify the same transaction, original GPU
offset zero, alternate address and full extent. The trial compares the
settled panel CRC against an independently supplied value. A stale image
fails even if the CPU readback matched. After verified return and reader
retirement the CPU restores and verifies the saved bytes. Uncertain
ownership, latch or restoration keeps the display pinned for recovery.

The host and Q35 fixtures model the panel and supply their own CRC.
The [Air calibration](machines/macbookair7-2-current.md#december-12-inherited-framebuffer-calibration-passed-on-the-air)
measured Pipe A CRC `0xe880eed0` for the solid pattern twice on the
original surface. Reuse this reference only under the same plane,
mode, pixel format and CRC tap. A physical flip still needs a CPU
mapping with the correct cache and tiling policy and a live owner
covering firmware, proxy, engine and peer traffic. The
read-only peer probe supplies fence observations only. Its 100 ms PCI
hold cannot cover three four-frame CRC captures at 60 Hz. Establish a
display lifetime that survives PCI reopening before enabling the writer.

### Rendered flip using the existing slot 12352 mapping

The rendered-frame transaction uses the existing span at GPU address
`0x03040000`, backed by 6 MiB of stolen memory at `0x8f041000`. An active
same-boot scanout transfer must cover all 1,536 PTEs and keep the inherited
framebuffer pinned. The transaction rereads the exact contiguous PTEs and
checks the enabled 1440 × 900 X-tiled original plane. Before acquiring a
CPU alias it asks the hardware provider to retire prior candidate readers
and rechecks both the translations and the original plane. It saves all
original candidate bytes, writes a solid color and
clears the fetch tail. The provider orders and establishes device visibility
before the CPU alias is removed and Pipe A is armed. The flip requires a
known checksum for that image on the active pipeline.

After the inherited plane and CRC return, the provider proves that device
readers of the candidate have retired. Only then may the CPU alias reopen to
restore the saved pixels. The transaction verifies every restored word and
checks all original PTEs again before releasing the lease. A late ownership
loss, uncertain latch or unretired reader keeps the backing and recovery data
pinned. A mismatch in the alternate CRC still permits clean restoration when
both latches and reader retirement verify. The transaction uses no GGTT stores.

`make test-scanout-transfer` and `make smoke-scanout-owned-page` exercise the
rendered pixels and retained failures. The Q35 panel model samples the
committed image separately from the CPU view. It rejects stale display
contents even when CPU readback matches and the alternate address latched.

The device provider still needs to establish native firmware yield for this
exact span, retirement of prior on-chip traffic, and continued exclusion of
competing readers and cache operations. The saved remapper drain and the
read-only Pipe A flip cover narrower lifetimes. UEFI exit terminates boot
services. Continued platform access is a separate part of the transfer.
[UEFI 2.10, ExitBootServices](https://uefi.org/specs/UEFI/2.10/07_Services_Boot_Services.html#efi-boot-services-exitbootservices)

### OS-owned backing for a driver-owned GGTT range

The Air's firmware Stop path clears the GGTT entries backing the active
panel. The captured graphics remapper `ECAP=0x0000007e1ff0505e` advertises
queued and device-TLB invalidation. Translation was disabled on the Air.
Ubuntu exposed only the first 256 bytes of GPU PCI configuration and logged
that its Broadwell quirk disabled IOMMU translation for this graphics device.
The captured state therefore supplies no endpoint device-TLB drain proof for
slot 12352. The OS-owned backing path can proceed independently of a transfer
of that firmware allocation. Publication still requires a live grant over
the selected GGTT entries and device-side completion.
[Air firmware review](machines/macbookair7-2-current.md#current-air72-work-on-pr-301)
· [Intel VT-d, Extended Capability Register and Device-TLB Invalidation](https://cdrdv2-public.intel.com/774206/vt-directed-io-spec%20.pdf)
· [Linux Broadwell graphics IOMMU quirk](https://github.com/torvalds/linux/blob/v6.12/drivers/iommu/intel/iommu.c#L4359-L4383)

The private backing diagnostic now allocates 1,484 pages per buffer. Each
allocation holds the 1,356-page X-tiled image and 128 zeroed fetch-tail pages.
The CPU walks every cache line with `CLFLUSH` and uses memory fences before
readback. It checks both disjoint physical extents and releases the full
allocations. Receipt version 2 binds the per-buffer page count and CPU cache
line count. Archived version 1 receipts remain readable. The diagnostic
records zero GGTT writes and leaves device cache and display-reader proof
to the hardware owner.

The native reservation trial on release `ec94f04d158f8a13` held slot 12291
across two samples while Pipe A advanced. Its original PTE mapped physical
page `0x8f004000` in graphics-reserved RAM beyond both imported surfaces.
The Air firmware-import trial emits version 4 of `intel-owned-page`.
It compares all 13 primary, cursor and sprite register words for each of
Pipes B and C before excluding their two MMIO pages from CPU mappings.
The display owner stays pinned while the driver reserves and returns slot
12291, closes the CPU guard, then compares both sets of registers again.
A complete receipt has `reader_pages=2` and `reader_words=52`. Pipe A’s
primary stays active, its cursor and sprite stay disabled at both samples,
and its frame counter must advance. Version 4 also brackets the guard with
two WiDi register samples and two powered display-audio codec samples.
The video fuse is read twice during the loan. Both samples must show video
fused off, wireless audio disabled on the identified codec and the same
wireless capture state. A stale GAM response sampled closed while its
matching request still permits traffic disqualifies a later PTE exchange.
The MMIO writer requires both excluded
pages on its own guard borrow and rechecks the video fuse alongside Pipe A
through both PTE exchanges and translation invalidations.
The shared traffic verifier also reads WiDi’s independent reset-flow
acknowledgement (RSTFCTLMSG bit 10) on both sides of the engine observations.
A reset already in progress prevents acquisition. A reset observed before
rollback keeps the page and its address reserved. A reset observed during
release prevents reuse even after the original entry has been restored.
[Broadwell register reference, RSTFCTLMSG, p. 1334](https://cdrdv2-public.intel.com/690789/intel-gfx-prm-osrc-bdw-vol-02c-commandreference-registers.pdf)

During acquisition the verifier brackets the L3, engine and GAM-idle reads
with GAM request and response samples. A flush pulse observed while WiDi
still has permission cannot be reused after WiDi closes. A later low-to-high
L3 acknowledgement can qualify once all six clients are closed, even if
their engine acknowledgements finish on a subsequent poll. The physical
slot write also requires a driver-held request to keep traffic excluded
between samples and through rollback.

The read-only image always emits `firmware_transfer=0`. Its
`first_unmet=firmware-transfer` field identifies an unimplemented
prerequisite. The image sends no firmware request that could have been
accepted or refused. In Linux i915, the OpRegion driver-ready bit tells
firmware the OS can handle ACPI video notifications. GGTT allocation and
initial framebuffer reservations have their own driver lifetimes.
[i915 OpRegion registration](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/i915/display/intel_opregion.c#L1094-L1144)

For a native trial, establish submission and reader ownership while the
independent slot is still reserved. `scanout_transfer_activate` requires the
live provider to validate those rights before the writer can run. The
writer's later traffic request drains work for an individual PTE change.
Using that later request as the initial transfer proof would create a
circular dependency. A hardware trial can exercise acquisition and release
of the native hold with the PTE untouched before enabling replacement.

The isolated full-GT flush trial takes two read-only GGTT samples of slots
12290–12292 alongside slot 8704. It reserves both target addresses before
clearing PCI bus mastering and holds them across five-engine preparation, GT
reset, and memory maintenance. It returns the reservations after checking all
nine PCI configuration words on reopening. The USB receipt ties the raw entries,
engine and L3 samples, and both returns to that owner. PCI bus-master inhibit
alone leaves on-chip readers unaccounted for.

Release `7b0c251bb4317d66` verified the CPU-side aperture and submission
exclusions through return of the slot on the Air, with the original panel
advancing. The cold-boot provider still needs to exclude GPU readers of that address
and retain the exclusion through replacement, restoration and both
translation invalidations. Native hardware acceptance requires that provider, a fresh
same-boot grant and a completed rollback on the Air.
Upstream i915 determines unused intervals from its allocation
records during GGTT initialization. [Linux i915 GGTT initialization](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/i915/gt/intel_ggtt.c#L785-L849)

The Linux framebuffer offsets in the [Air7,2 hardware record](machines/macbookair7-2-current.md#reset-free-primary-plane-flip)
give a comparison for the allocator. Firmware handoff and the size of the live
boot fence must be established afresh in SrvrOS before reusing addresses.

## Independent slot comparison under i915

Build the [five-engine comparator](intel-bdw-bcs-flush.md#five-engine-private-queue-test)
on the Ubuntu Air7,2. Choose an available text VT for a stationary primary
surface. The observer restores the previous VT on normal completion or a
reported refusal. The render user opens the DRM devices before the switch.

```sh
sudo python3 tools/intel_bdw_slot_loan_host.py --user "$USER" --independent-slot --console 3 \
    build/tests/intel-bdw-engine-drain-host
```

Add `--bcs-queue` to sample the executing blitter context while the original
page is bound, the replacement is bound and the original binding is restored.
The observer reads the status on either side of the context ID, checks the
executing list is valid and requires the same context at all three points.

Add `--competing-context` to submit an independent request on each engine
from a higher-priority context. The client verifies the priorities, waits
for a vblank, checks each fence and scratch marker through rollback, and
requires all five requests to complete correctly after release. This mode
uses two 16 MiB objects to reduce aperture pressure. The standard comparison
uses two 40 MiB objects. i915 chooses their addresses. The
client checks the single 4 KiB page at slot 12291. Before the trial, the client faults in up to
sixteen private 4 MiB objects to establish an occupied interval separating
the target from slot 8704. The observer records the protected PTE and
programmed/live primary surface after that setup. At each target binding
and held check, it verifies these values and examines all recorded i915
bind/unbind events in the same address space. Losing the separator, changing
a binding covering slot 8704, trace loss or a different primary surface
invalidates the run. A final check after all five engines resume repeats
the verification before the client closes its objects.

A passing result shows that a driver already in control of the GPU can
replace and restore slot 12291 while preserving slot 8704. The host engine
markers and power-manager acknowledgements are recorded separately. The next
SrvrOS hardware write requires a cold-boot handoff with exclusive control
of submissions, outstanding GPU work, and the display proxy through rollback.

The Gen8 i915 page insertion routine takes a DMA address and an offset in
the driver's GGTT, writes the encoded PTE, then invalidates the translation.
For SrvrOS the unresolved step precedes that store. The boot handoff must
establish who can issue work against this range and retire earlier users
before the driver's own allocation and fence records can govern reuse.
[Linux Gen8 GGTT page insertion](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/i915/gt/intel_ggtt.c#L435-L448)

## Mapping lifetime and first native ownership

The Broadwell register reference identifies the graphics power manager as
the sender of the GAM GO requests and GAM as the responder. We have found
no documented interface on this Air for software to sustain that request
through a PTE replacement and its rollback. An idle sample cannot establish
who will be allowed to issue the next request.
[Broadwell PRM volume 2c, printed pages 587–592](https://cdrdv2-public.intel.com/690789/intel-gfx-prm-osrc-bdw-vol-02c-commandreference-registers.pdf)

The i915 model provides a second path. During probe, it resets engines on
platforms where the reset preserves the display. It imports the firmware
plane backing and pins the initial framebuffer. Once it owns the address
space, each request using a GPU mapping contributes to its activity record.
Synchronous unbind checks pinning and waits for outstanding use. This
separates the one-time firmware handoff from the recurring work of reusing
a driver-owned range.
[Probe](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/i915/i915_driver.c)
· [Initial plane](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/i915/display/intel_plane_initial.c)
· [VMA activation and unbind](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/i915/i915_vma.c)

The SrvrOS mapped flip registers a reader on the exact published candidate
before arming Pipe A. A close request seals admission and waits for all
registered readers. After a forward write attempt, the flip releases its
reader only after verifying the original image and asking the live plane
owner to confirm that Pipe A and its prefetch have retired the exact
candidate. An uncertain latch, return or reader retirement keeps the record
and backing alive. A refusal before the forward write attempt can release the
reader immediately. The publisher still checks device retirement separately
before restoring the GGTT. Run `make smoke-scanout-owned-page` for the Q35
coverage.

In the slot 12291 diagnostic, SrvrOS changes all five engine submission pages
to read-only after reset and before reopening PCI bus mastering. The VMM walks
the CPU root to verify each page has one supervisor-only, uncached, read-only
mapping. It rejects attempts to change that mapping or create another alias
until guard close. The driver compares the queue state on both sides of PCI
reopening and reads back the original PTE before releasing the guard. The
report records how many pages were pinned and restored, including partial
progress after a failure. Device-side WiDi and cache completion still require
their own evidence.

The first native desktop path will import and preserve the boot framebuffer
under a boot-scoped driver owner. Its allocator must establish exclusive use
of a disjoint interval under the same epoch, accounting for inherited queues,
posted traffic, cache visibility and every reader that can reach it. Its first
bind and rollback involve one private page while Pipe A stays on the original
surface. The writer keeps the original allocator loan serial and lender
identity through both stores, translation invalidations, aperture marker
reads and the final return. If the allocator reissues the same slot in the
same loan storage, the transaction retains the display pin and refuses
further access. Slot 12291 remains the target of the inherited-slot
diagnostic. The physical i915 comparison and the Q35 flip cover later
lifetime rules.
[Boot ownership decision and checkpoints](intel-tearfree-roadmap.md#boot-ownership-decision)
