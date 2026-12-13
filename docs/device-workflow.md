# Repeatable device trials

On the Air7,2, `intel-submission-guard-v1` extends the firmware import trial.
It excludes CPU mappings of the five command-streamer pages, the WiDi
queue and the WiDi function-control page through the loan of slot 8704.
Version 3 samples the hardware video-disable fuse inside both loan checks.
It also looks for a 32-page command allocation beyond the CPU aperture,
at GGTT slots `0x10000`, `0x80000` and `0xffe00` in that order. The receipt
records one occupancy bit per PTE, including encoded non-present entries.
If it finds 32 zero entries, the driver reserves the interval, checks it
twice during the loan and returns it. Version 3 can also report three occupied
windows. In version 4 that result selects the last 32 pages of the second
imported buffer, beyond the tiled image and its 128-page fetch allowance.
The driver borrows those GPU addresses and builds a blitter context in private
CPU memory. It rechecks all 32 translations and the context twice while
slot 8704 is borrowed and once after it returns. Each time a competing
borrow of the last page must fail. The receipt records the first original
PTE, context descriptor, check counts and return of the command interval.
Hardware command submission and PTE replacement require separate qualification.
The native writer still requires exclusive submission, cache retirement and
exclusion of both wireless-display sources.

The Air7,2 `intel-edp-span-handoff-v1` profile selects one existing 6 MiB
mapping at slot 12352. It pins the original framebuffer and fetch tail
before user services start. It refuses a competing software reservation,
checks CPU alias exclusion, sweeps all 1,048,576 GGTT entries and rereads
the 1,536 selected translations before returning the reservation. The USB
exit log records the first failed check, PCI AF and wireless-display strap
endpoints, original frame progress, guard retirement and zero GPU stores.
Version 2 includes the five engine submission pages and three WiDi programming
pages in the same CPU alias guard. It brackets the loan with read-only IGD
VT-d status and root-pointer snapshots and PCI ASLS/SWSCI words. The parser
records whether the candidate lies in the IGD reserved range and whether
translation was enabled at either endpoint. These are observations of the
remapper and firmware registration. Earlier native traffic remains a separate
completion check. [Intel VT-d architecture specification](https://cdrdv2-public.intel.com/831418/vt-directed-io-spec.pdf)
GPU drain and continuing firmware or display-proxy exclusion remain
unverified. The silent one-shot profile returns to Ubuntu after a saved,
clean unmount whenever the software guard was retired safely.

The separate Air7,2 `intel-edp-span-drain-v1` profile selects the
`srvros.intel-edp-handoff=drain` recipe. After both read-only requester
samples agree, it denies further PCI bus mastering without closing memory
decode. With the original framebuffer pinned, it issues the validated
global read/write drain on the disabled graphics remapper and verifies a
new Pipe A frame before restoring the original PCI command. It then
rechecks the original and candidate translations before releasing the loan.
The receipt records both PCI command writes, the remapper response, frame
progress and verified retirement. It records no device-wide grant. The
remapper drains prior `AT=00` requests that have already reached it. This
leaves GPU cache and prefetch, firmware, and on-chip display-proxy traffic
as separate obligations. [Remapper protocol](intel-vtd-drain.md)

The Air7,2 `intel-edp-peer-scanout-v1` profile holds the include-all
remapper's identity root while it checks all 65,536 lower GGTT entries
for aliases into a reserved 1,484-page scanout extent. It verifies
the inherited Pipe A translations, frame progress and the original
interrupt table. The 100 ms transition budget reserves the final
20 ms for restoration and its checks. The receipt requires retirement
of all 128 read-only GGTT windows, restoration of the disabled root
and zero PCI or GGTT writes. The private extent remains reserved until
reboot. This checkpoint covers direct peer translation and observation
of the lower aperture for the same backing. A writable range still
requires independent on-chip GPU completion and requester exclusion.

The opt-in `intel-edp-peer-gfx-drain-v1` profile adds a separate
graphics-unit drain after that census, with the peer root still active.
It temporarily inhibits IGD bus mastering while leaving memory decode
and Pipe A live. It verifies a new primary frame and restores IGD's PCI
Command before retiring the peer root. The USB receipt separates the two
remappers and records the verified return of the guarded firmware span.
The graphics-unit drain covers earlier untranslated memory requests
already processed by that unit. GGTT and pixel writes stay disabled.

The `intel-edp-peer-rc6-v1` profile adds three read-only samples within
that IGD Command hold. It reads the upper GGTT entry before the drain,
immediately after the drain and after a new Pipe A frame. The samples
record both sides of each read with the always-on GT status and
forcewake request and acknowledgement, plus the RC6 residency counter.
The collector reports observed power states and counter progress.
The endpoint samples supply no continuous park, on-chip cache completion
or store authority.

The Air7,2 `intel-edp-peer-display-bars-v1` profile uses the same
boot-time peer root transition and read-only scanout census. It omits
both captured graphics BARs from the peer identity translations. The
receipt requires matching PCI BAR geometry before activation, while the
root is active, and after restoration. The original framebuffer stays
pinned and there are zero PCI Command, GPU or GGTT writes. The profile
covers new untranslated requests routed through this remapper. The
remapper drain does not guarantee completion of earlier peer-destination
writes. On-chip GPU completion, firmware exclusion and a live writable
scanout grant remain separate. [Intel VT-d specification, §§3.17 and 6.5.4](https://cdrdv2-public.intel.com/774206/vt-directed-io-spec%20.pdf)

The `intel-edp-peer-bars-drain-v1` profile keeps that BAR-excluding root
active while the separate graphics remapper drains already processed
untranslated memory traffic. The nested PCI hold checks the same BAR
geometry during the graphics drain and PCI Command restoration. The
receipt places the start of peer-root restoration after the graphics
hold closes, with the original framebuffer pinned and zero GGTT writes.
The result qualifies only the joined remapper operations and restoration.
Posted peer writes to graphics destinations, on-chip GPU completion and
firmware/display-proxy exclusion still require independent proof.

The `intel-edp-peer-io-decode-v1` profile also closes graphics I/O decode
in the nested PCI Command hold. It keeps graphics memory decode open,
requires a stable assigned I/O BAR, and verifies `7 → 2 → 7` plus Pipe A
frame progress before peer-root restoration. The receipt counts guarded
samples with I/O decode held off. The profile qualifies this one access
route. CPU MMIO and on-chip display-proxy exclusion and independent
peer-destination and L3 completion are still required for the full test.

Current I/O-decode builds also attempt two read-only PCH SMI snapshots
outside the peer-remapper timing window, with the original framebuffer
still pinned. The adapter checks the Air's LPC identity, ACPI I/O decode
and RCBA geometry. The USB receipt records SMI enable, SMI status and all
four trap registers before the root switch and after restoration. The
collector checks the timing, fields and identical boot and terminal
records. Earlier receipts remain readable. The PCH samples report
interrupt and trap configuration without granting firmware exclusion.

The Air7,2 `intel-firmware-import-v1` profile selects `--intel-firmware-import`.
It imports both classified firmware buffers as a permanent GPU-address reservation
and borrows slot 8704 under the existing CPU and display guard. The receipt
records the two PTE samples, the return and three refused competing claims.
Current stages also reserve one independent address at slot 12291. They record
the original entry and both neighbours twice, exclude a competing reservation
on each pass, and verify that the inherited Pipe A plane advances frames with
the same surface registers. The collector classifies the original backing
against the three captured firmware spans and checks the reservation was returned.
Version 2 of the one-page receipt identifies the target aperture, GGTT backing
and register page. The guard excludes the inherited aperture and eight
submission and WiDi ports while the independent reservation is held and returned.
Native GPU write and traffic-drain acceptance remain separate.

The Air7,2 `intel-gt-flush-v59` driver range receipt records up to two
powered GAM, engine, WiDi and L3 packets around the slot 16385 PTE reads
before PCI bus mastering reopens. A complete bracket includes both packets
and four retired traffic-register aliases. The collector compares the slot
with the first pinned framebuffer page. These read-only observations do not
establish fresh acknowledgements from a driver request or grant a write.
Version 3 records each closing check through the first failure, including
the raw closing panel values and sampled SMI count. The collector checks the
closing elapsed time against the receipt's validated 10 ms hardware phase
limit. It reports explicitly whether any hardware client was still open.
Version 4 also records both traffic packet durations, the PTE read duration,
the closing duration and the number and combined cost of full wake checks.
A complete pair takes four full wake checks and retains all raw observations.

Version 5 includes the early reservation serial and its initial PTE
sample, taken before PCI bus-master inhibition and GT reset. The
collector checks the clock order and requires the early, post-reset and
reopened values to agree for the range-preservation result.

New manifests also require a slot 16385 reopen receipt. It observes the
same reserved slot after PCI bus mastering is restored and before the
five submission ports and display owner are released. It saves the
high/low/high PTE sample, Pipe A registers and the GAM, engine, WiDi and
L3 replies. The collector independently checks the comparison and
records reply state separately. The observation performs no GGTT stores
and establishes no write authority.

The slot 16385 reader census runs after that reopen sample and before the
command-range survey. It compares the primary, cursor and sprite registers
for all three pipes, VGA/FBC/PSR and the eDP route, and the WiDi clock and
translation registers against the same boot's pre-reopen readings. The
collector binds the raw packet to the reset epoch and original framebuffer
pin. It reports each changed group and records an interrupted census with
its mapping and read counts. A complete sample records 57 reads and six
retired temporary aliases. The comparison records observed reader state.

If the 96 KiB flush exit snapshot wraps, the collector can recover its
opening bytes from the same session's boot and preflight snapshots. It
requires the recorded offsets and clocks, complete-line boundary and
byte-for-byte overlap to agree before replaying the normal checks. The raw
USB files stay unchanged. The report records the recovered byte count and
the parser input hash for diagnostic review.

The Air UEFI handoff also records protocol GUIDs from the selected GOP
handle, its matched child and the bound PCI and CoreEG2 driver handles.
The kernel saves these inventories alongside the verified branch token
in the USB capture. The collector checks it against the same boot's ESP
trace. The record gives handle identities and advertised interfaces.
EFI record revision 5 also saves the original Pipe A source size, stride
and offset. The helper checks them across both firmware snapshots. Before
the reset diagnostic uses the inherited framebuffer, SrvrOS compares them
against both kernel snapshots and compares the dimensions and pitch with
the boot framebuffer. The USB receipt records the raw values and match.
An older EFI record can still be decoded but cannot pass this admission.
The geometry check supplies no requester hold or GPU completion proof.
EFI record revision 6 also checks every PTE in the 1,356-page X-tiled
image and 128-page fetch tail twice before the loader starts the kernel.
For the reference Air's contiguous backing, the record carries the first
raw PTE and page count. SrvrOS matches both against the sole pinned span
before changing PCI Command and confirms them again before PCI bus
mastering resumes. The collector joins the record with the kernel's pin
and requires both checks. The trial does not write GGTT entries.

The Air GT flush profile also records the separate include-all VT-d unit
on the two sides of the held PCI interval. Each packet covers the stable
global status, capabilities and root pointer. The match uses the exact
DMAR table and one uncached read-only mapping under the original pin.
The collector keeps incomplete packets and requires both phases for
diagnostic completion. The snapshot observes the unit without changing
its configuration or granting requester exclusion.
It grants no control over firmware or GPU traffic.

The Air7,2 `intel-private-range-v1` profile selects `--intel-private-range`.
It uses the range probe's two existing deadlines and the common display and
CPU guards. Its version 13 result records the aperture searched, allocation,
reread and return, including an exhausted search or an active reader that
prevented the search. With private-range receipt v2 an exhausted aperture
search also triggers two full reads of the 1,484 GPU-only entries beginning
at slot 65536. The collector checks occupancy, the second comparison, and
the outcome of a software reservation when every entry was zero.
This is an unattended software reservation trial with
the original primary plane active. [Implementation milestones](intel-bdw-primary-flip.md#driver-owned-second-surface-on-air72)

On Air7,2 the `intel-gt-flush-v59` range receipt version 4 also reports
the PMM frame, original and proposed PTE for slot 12291, three page-content
checks, and release of the frame and of the CPU blitter-port claim after
verified PCI reopening. The hardware PTE remains at its original value.
On a failed check the diagnostic retains the resources and reports its
last completed check. Historical range receipts remain collectable.

Range receipt version 5 verifies the WiDi video-disable fuse, the inactive
wireless transcoder and wireless audio disabled on the powered display codec.
While the display HDA controller is under driver control, the VMM excludes
CPU access to the slot's original backing, aperture address, WiDi queue and
both wireless control pages. The slot owner keeps that exclusion during GT
reset, fence restore and PCI bus-master reopening. It samples WiDi GO and
reset flow alongside the four engine/cache samples, then reads the actual
slot PTE after reopening before releasing its reservations. The collector
compares both halves of the PTE with the original and reports device-side
acknowledgements independently of the CPU exclusion. The trial keeps the
original panel active and issues zero PTE writes.

The version 2 reopened-slot receipt includes two 46-word queue snapshots.
The driver rechecks all five rings, execution lists, flip waits, translation
invalidation state and six context registers immediately before enabling PCI
bus mastering and again before returning the slot. It compares each with the
last observation of the original post-reset owner. A change on the first
check leaves bus mastering disabled. A change on the second keeps the slot,
RAM and WiDi exclusion held. The collector independently compares the saved
words. Earlier slot receipts remain readable.

Range report v6 introduced the version 3 reopened-slot receipt. It records how many of the five CPU submission
pages were pinned read-only across PCI reopening, how many were restored and
which remain read-only. The collector checks those counts against both queue
samples and the slot return. A completed diagnostic requires five pins, five
restorations and an empty read-only mask.

Current Air7,2 flush manifests require range report v8. It includes all seven
reserved command slots and records the WiDi clock request before and after
each WiDi GO, reset and clock acknowledgement sample. The native owner checks
the sealed wireless register pages on the original page-table root with local
interrupts masked. Older manifests use the version saved at staging. The
collector preserves the clock and GO values independently. On this Air the
clock can be gated while WiDi still has permission to access memory.
[Command submission and WiDi evidence](intel-bdw-bcs-flush.md#command-submission-while-widi-stays-excluded)

New Air7,2 flush stages package the EFI handoff probe and Limine as separate
files in the same verified payload. GRUB runs the probe and then directly
chainloads Limine. Both exact-stage OVMF boots use copies of the unit's
installed Ubuntu shim and GRUB. The save-and-return case verifies all 19
reserved pages. Traced releases seed two small files on the managed ESP
before a one-shot boot. GRUB records the result of loading and starting
the probe in `AIRBOOT.ENV`. The probe records entry, hardware capture,
ACPI protocol lookup, page allocation and table installation in `AIRBOOT.LOG`.
The workflow checks the release and per-install nonce and archives both files
alongside `efi-returned.json`. The matching USB boot log records the import
transport, verified page count and captured slot words. Configuration-table
releases also boot two disposable Q35 cases with the ACPI protocol unavailable
to the helper. The first exercises the production probe. The second passes seven
distinct 64-bit fixture entries through the same publisher and kernel importer. These receipts are diagnostic only.
The collector validates the boot producer, bound driver inventory and
original seven entries in command-slot receipt v2. Earlier v1 receipts retain
their original interpretation. [EFI handoff](intel-bdw-bcs-flush.md#efi-handoff-on-the-air72)

The version 9 flush diagnostic adds an eight-bank policy capture on the
Air7,2. It runs once between five-engine preparation and the first reset.
It saves and restores the full MCR selector, changes only the slice/bank
fields, and reads L3SQCREG4 and SCRATCH1 through a read-only mapping.
The report carries each posted selector and both raw policy words.
Slice power and selector identity are checked around the reads. An
unconfirmed selector or an expired owner stops the trial before reset.
The policy bits describe which lines a flush can cover. A fresh completion
acknowledgement and a held traffic block remain separate requirements.
[Gen8 MCR selector fields](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/i915/gt/intel_gt_regs.h)

On Air7,2 the version 8 GT flush report also records slice availability
and live slice power before and after each of its four observation windows.
The power readings use the diagnostic’s existing forcewake and MMIO mappings.
They identify when the driver can proceed to verify individual L3 banks.
[Linux Broadwell slice-status decoder](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/i915/gt/intel_sseu_debugfs.c#L168-L176)
· [Broadwell replicated register ranges, p. 3](https://cdrdv2-public.intel.com/690867/intel-gfx-prm-osrc-bdw-vol-13-mmio.pdf#page=7)

The [GT flush acknowledgement trial](intel-completion-prerequisites.md#engine-and-l3-acknowledgement-trial)
uses `intel-gt-flush-v59`, `--intel-gt-flush` and wire12. The source-bound
image takes three read-only message snapshots under the original requester
hold. Both exact-stage VM paths are required. The native receipt preserves
engine acknowledgement changes and sampled L3 state under the existing clocks
and 96 KiB log bound. New wire12 images also record the boot CPU SMI counter
at protected store and retirement checkpoints. A change retains exclusion
and halts. Version 3 of the flush receipt also records the raw and decoded
graphics memory arbitration state. It closes only as a diagnostic. This
profile is silent and saves and returns to Ubuntu on a safe outcome.
The Air park check uses one fresh adapter admission for each request/ACK
pair and an independent closing guard before RC6 observation. Reacquisition
reads the powered thread register only after a fresh, matching request and
ACK, then runs an independent closing guard. The full inherited PTE and
fence census runs at park entry and at both closing guards. Intermediate
checks verify the live GPU/HDA endpoints, firmware registers, exact aliases,
exclusion, SMI count and original panel. The park window stays at 10 ms.
The compact USB `park-timing.log` records the census, release, sample and
reacquisition timings. Park receipt v8 also binds the single pre-reset VCS1
MAX_IDLE adjustment to the measured five-engine baseline and to verified
restoration before any engine preparation. Failed restoration retains
exclusion and stops before reset. Earlier USB reports still replay.
Park receipt v9 adds one read-only GAM, WiDi, engine and L3 packet. It
requires fresh powered endpoints on either side and finishes within 250 µs
of verified forcewake ACK and thread C0. The independent closing census
still precedes the scheduled traffic polls. Only those later polls feed
the traffic-block and drain checks. The v9 USB report is bounded to 2,304 bytes.
Park receipt v10 selects the Broadwell software RC1e target and keeps
forcewake held. It records the inherited CPD policy at both ends without
changing it. Up to eight polls use the same 10 ms window. A positive result
requires all five fresh engine acknowledgements, an L3 pulse after GAM and
WiDi closure, and two held samples at least 250 µs apart. The diagnostic
restores the original target and control and verifies the open traffic state. The USB
timing report includes the RC1e policy receipt. The full exit log retains
the raw traffic samples. Version 11 also rejects an overlapping GAM
reset reason or reset-flow acknowledgement in either arbiter sample.
The stage manifest binds the expected park receipt version. Version 10
and 11 reports still use their original interpretation. Version 12 saves
the GAM idle and both video engines' reference and prefetch reads on each
side of the L3 and engine messages in a closed request packet. It requires
a quiet packet with L3 low and all five engines blocked before a later L3
edge can qualify. The collector checks that order again from the raw USB
log and records the qualifying poll if present. The original Pipe A
and backing checks bracket every packet under the same 10 ms window.
[Broadwell register reference, p. 1317](https://cdrdv2-public.intel.com/v1/dl/getcontent/690789).

New Air7,2 flush stages add a Pipe A receipt around each RC1e traffic
packet. Both endpoints check that the original framebuffer and its fetch
tail remain under the boot reservation and CPU alias guard. The same
receipt records the frame counters. The collector matches the saved
physical base to the independently parsed framebuffer guard. Only a
complete traffic sequence with fresh five-engine and L3 acknowledgements,
both held packets, and the original pin can report that a block was
observed. A safe return with open clients is a completed diagnostic and
a failed drain test. The profile writes the existing park controls and
restores them. It performs zero GGTT entry writes.

The Air's RC6 remapper profile saves `intel-park-dma` in both
`exit.log` and `park-timing.log`. Version 2 records the first adapter
refusal with the check, operation, register offset, timestamp and
available observed value. The staged release binds that receipt
version, and the collector still supports historical version 1 runs.
Version 3 requires RC6 and a different initial acknowledgement before
the single store. It records the pre-issue core status and, if observed,
the first awake status and time. It can report a fresh remapper
acknowledgement after wake when the original holds, exact readback and
restoration still verify. Earlier versions retain their original
interpretation. This diagnostic supplies no GPU cache or reader
completion proof.

Version 4 allows Broadwell's live Core Active, Wakeup Request and
requested-state fields to change while polling. The actual core state
and other fixed status fields still have to match the profiled awake
state. The receipt keeps the full raw words. The decoder replays
version 3 using its original exact values.

With park report version 15, the second protected PTE sample follows the
fresh drain immediately. After forcewake ACK and thread C0, the existing
13-word, 250 µs engine/L3 observation runs before the closing census.
The USB receipt preserves both clocks. A single packet supplies no
requester lease or fresh flush sequence.

The Pipe A writer receipt in `exit.log` qualifies the CPU register mapping
under the same guard as the five engine ports. The diagnostic makes the
sole supervisor UC alias writable, pins it across PCI bus-master reopening,
reads the inherited plane before and after, and restores read-only access
before the second queue census temporarily maps Pipe A for scanout validation.
The actual display register stores, firmware and device reader ownership,
and a native second surface are separate prerequisites.

The Air's inherited backing receipt in `exit.log` joins all 1,356 image
translations to the 128-entry fetch tail. The original physical span and
the candidate's original page enter the same VMM alias guard before PCI
inhibit. All seven firmware command pages remain excluded, and their PMM
reservation is checked before admission and again at return. The receipt
records the protected physical base, page count, command coverage, final
return and any VMM refusal code. Version 2 also records exclusion of the
slot 16385 aperture page and the reserved physical page containing its GGTT
entry. The exclusions start before PCI inhibit and are verified through
requester reopening and guard return. A complete diagnostic requires the
reopened PTE and live plane to match the held sample. A noncontiguous tail or
a competing CPU alias refuses admission before reset. GPU traffic and cache
completion require device-side proof, as does continued exclusion of firmware
and the display proxy.

The opt-in [private CPU context-image](intel-bdw-bcs-context.md) profile
`intel-bcs-context-v46` selects a separate `--intel-bcs-context` image/recipe
and exact wire8. It retains all42 v45 slots and adds context image/model slots.
Initialization, both original held checks, post-retirement verification/erase
and original arena cleanup must agree. The version 3 context receipt also
requires the five submission mappings to close and reopen, six successful
alias walks and two traffic samples bracketing 30 GGTT reads. Version 4
also verifies that the WiDi queue register page is unmapped in the boot CPU
address space at both held boundaries. Both exact-stage VM paths remain
mandatory. It is silent/automatic and closes only as a diagnostic; no GPU
mapping, context execution or DMA/cache/reader ownership acceptance follows.
The raw-copy96KiB bound recognizes wire8 with wake37; unknown wires retain64KiB.
The first [matching native CPU image lifetime](intel-bdw-bcs-context.md#native-result-one-cpu-image-lifetime-complete)
now completes, with strict automatic collection and no raw-size migration.
It closes as DIAGNOSED, preserving the distinction from actual GPU acceptance.

The opt-in `intel-gt-arena-v45` profile composes the
[private CPU command arena](intel-command-memory.md#full-gt-composition-one-native-diagnostic-complete)
with the original full-GT memory child. It selects `--intel-gt-arena`, a separate
image/recipe and exact wire7;42 required host/qualification slots preserve all36
v44 gates, add actual arena faults/controls, legacy-policy regression and the new
image. The explicit remapper/GGTT caller-isolation guards also run immediately
after fixture compilation in development; full qualification reruns both modules.
Both exact-stage VM paths remain mandatory. The ring/save/raw bound stays
96KiB and all practical/individual hardware deadlines stay unchanged. Complete
matching native evidence closes as a diagnostic, with separate CPU setup/held/
cleanup timings and no GPU mapping/tear-free acceptance. Safe saved/unmounted
outcomes return to Ubuntu; uncertain lifetime/retirement retains storage and
halts. Earlier wires reject the new arena packets.

The first Air7,2 wire7 run now [completes and retires on hardware](machines/macbookair7-2.md#native-full-gt-private-cpu-arena-completes).
The generic historical-session size selector must include wire7 together with
wake37 before reading its full96KiB allowance. The first collection refused a
73,050-byte log under64KiB; raw-first copies survived and an explicit reviewed
read-bound-only migration completed every unchanged integrity/strict receipt
guard. A larger read allowance never grants native acceptance. Unknown versions
and ordinary sessions retain64KiB; the absolute cap remains96KiB.

Use `tools/device_workflow.py` for the reference Air's v35 source-audit and
opt-in v36 VT-d drain, combined GGTT invalidation, v37 CPU command-memory and
[v38 joined native admission](intel-command-ownership.md) and separate
[v41 full-GT owner/epoch](intel-bdw-gt-bootstrap.md) trials. Only v38 and the full-GT profiles
select a96KiB ring/save/raw collection bound; older profiles remain64KiB.
These profiles are silent and automatic;
it does not enable another model or turn a future GPU operation into an
accepted provider. Other trial profiles still use their documented harnesses.

The runner replaces copying a directory of Python scripts for each candidate.
A manifest freezes the source, branch, submodules, code contents, local unit
settings, hardware question, expected outcome and host jobs. State, raw logs,
VM results and acceptance proofs live under
`~/.local/share/srvros/device-workflow/`, outside `build/` and `make distclean`.
`current.md` and `active.json` there are the short local handoff. Git receives
sanitized summaries, never the unit configuration, USB contents or credentials.

The separate [existing-mapping census](intel-bdw-stolen-scanout.md) profile
`intel-stolen-v55` selects isolated pre-init wire8/configuration9. It freezes
classifier/actual-adapter, reader/cache transport and the actual VMM whole-root
[CPU backing guard](intel-bdw-cpu-backing.md), plus source/cache/window/return
regressions. Both exact-stage VM paths,64KiB collection and the original
recovery/integrity sequence remain. It also freezes the actual VMM reserved-span
guard/mutators. The native adapter pins original display exclusion, performs
guard begin/check/close with three fresh PMM/whole-root validations, then unpins
only after clean close. New guard and per-phase walk rows reject impossible
prefixes, lost retention, missing scans, changed clocks and fabricated authority.
The current trial captures the PCI firmware endpoint and requester state around
a fresh reader sample inside the held CPU guard. The result identifies the
first unmet ownership condition separately from diagnostic completion.
The CPU phases use the second pass's
remaining2-second budget; it does not restart that clock. Historical profiles
47–54 remain readable but cannot launch the current image.

The [native v55 return](intel-bdw-stolen-scanout.md#native-v55-ownership-gate-result)
completed the held observation and closed as `DIAGNOSED`. The collector
preserved the missing firmware transfer as the first unmet condition and
verified the matching logs, offline USB integrity and consumed one-shot.

Read-only completion closes only as DIAGNOSED. It can report that CPU backing
is unavailable because of a reservation/tag conflict or an existing CPU alias;
it does not grant firmware/DMA/cache/all-reader ownership or tear-free output.
No reset/submission protocol or ordinary desktop startup is selected. Existing
metadata UC3 preflight, source/root/actual-alias checks, both complete vectors
and independent whole-span cache replay remain mandatory. Unknown retirement
retains exclusion and halts; safe saved/unmounted outcomes return to Ubuntu.

## Configure once on this unit

Follow the [Ubuntu guide](ubuntu-device-agent-setup.md) first: initialize the
submodules, build the host tools, prepare the exFAT workspace, install a known
good payload and preserve Ubuntu as the default. Verify the actual model,
local USB UUID and installed recovery. The helper argument below points to
this machine's already authorized privilege mechanism; the workflow neither
reads nor stores its credentials. Placeholders must be replaced with local data.

```sh
python3 tools/device_workflow.py configure \
  --uuid LOCAL-UUID --recovery RECOVERY_RELEASE \
  --protected-release KNOWN_GOOD_GUI_RELEASE \
  --privilege-helper /absolute/path/to/local/priv.py
python3 tools/device_workflow.py install-service
```

Configuration is private `unit.json` in the durable store. Existing settings
are never silently overwritten. Keep every installed recovery release in the
verified payload bank. The collector requires a uniquely matching USB exFAT
partition. It normally unmounts a matching Ubuntu automount and rechecks identity
before offline access. A busy filesystem is refused: no force/lazy unmount or
process killing. After closing host files, retry with
`systemctl --user start srvros-return-collect`.

The staged and banked `initramfs.tar` copies preserve zero-filled extents as
sparse holes on the host filesystem. Release and installation checks still
verify the full file contents against the manifest.

## One candidate, one hardware question

Commit the implementation and start with a clean checkout. Review the full
protocol before the boot: original owner and source/epoch; requester/DMA;
translation/cache; every reader; publication; and restoration or retained
failure. Record the capability-sized question and expected observable result.
Do not use extra boots merely to inspect another field in the same packet.

```sh
python3 tools/device_workflow.py new trial-name \
  --question 'Does this original held lifetime finish and retire completely?' \
  --expected 'Matching raw/checkpoint chain, exact release, clean USB and recovery'
python3 tools/device_workflow.py advance --run trial-name
```

`advance` stops at **QUALIFIED** by default. It runs a short development gate,
stages once, boots the **exact release** in disposable QEMU save/return and
missing-workspace fixtures, then qualifies the full frozen candidate. Both VM
receipt trees are verified again before qualification completes. Harness errors
therefore fail before the long host matrices; every host gate remains required.
The VM harness
accepts `--release` and an empty `--output-dir`; it no longer needs temporary
edits to `build/hardware-boot/latest`. VM evidence never accepts native ownership.
Qualification is full for this diagnostic's host matrix and recipe; new kernel
work must add its own required sanitizer, weakening controls, preservation and
image-isolation jobs before it can be treated as qualified. The initial profile
is not a replacement for all project-wide release checks.

### Intel recovery without a framebuffer

Use the exact staged Intel capture to check serial logging, USB persistence
and reset with the VM's display adapter removed. The harness requires the
kernel's `framebuffer: unavailable` line before recording a result.

```sh
tools/host-env.sh python3 tools/hardware_boot_smoke.py --release RELEASE \
  --probe-check --probe-no-framebuffer --output-dir build/review/RELEASE-no-fb
tools/host-env.sh python3 tools/hardware_boot_smoke.py --release RELEASE \
  --probe-check --probe-no-framebuffer --probe-missing-workspace \
  --output-dir build/review/RELEASE-no-fb-no-workspace
```

The first case must save and unmount the disposable USB workspace and reset.
The missing-workspace case must report the halt over serial and stay running
until the harness detaches. Both are VM checks for a future display takeover.

Add required checks with `new ... --plan /absolute/path/extra-jobs.json`.
That JSON has `development` and/or `qualification` arrays of jobs with unique
`name`, string-array `argv`, checkout-relative `inputs` globs, `outputs` globs,
and bounded `timeout` seconds; optional `env` holds explicit overrides.
Additional jobs cannot remove the profile's default gates. Shell interpolation
is not used. The per-command agent transport ID is stripped from both the child
environment and cache identity; other environment values are hashed privately.

When the candidate's required checks and existing user reboot authorization
permit a physical trial:

```sh
python3 tools/device_workflow.py advance --run trial-name --through boot_requested
```

This performs fresh local model/EFI/AC, recovery, default Ubuntu, payload and
one-shot checks; read-only USB baseline hashing and offline filesystem,
allocation, writable and headroom checks; exact-release installation keeping
recovery; one-shot arming; and a final baseline/check before reboot. Host audio
is verified at **1%**. The v35 guest profile is silent. Intent is flushed before
each side effect and the reboot request is durable before `systemctl` is called.
No human checklist is needed for this profile. Uncertain retained state still
halts visibly in SrvrOS; safe saved/unmounted outcomes return automatically.

## Return, collect, review

The isolated `--profile intel-edp-baseline-v1` trial checks Air7,2 inherited
PHY, the complete primary/tail translation range and fresh primary-plane
CRC across reference, alternate and repeated reference frames. Its exact
source-bound image runs both no-framebuffer VM checks.
The final reference window checks an acquired then released driver
display-well request while the firmware request keeps the well powered.
It also checks two existing 6 MiB scanout spans and their possible aliases
across the whole GGTT without mapping candidate backing or changing PTEs.
The live census receipt distinguishes an exact layout match from an
incomplete survey or a discovered alias. Version 3 additionally requires
admission, recheck and closing walks for the CPU backing and BAR2 deny
interval under the original display lease. Version 4 brackets the whole
sweep with fresh plane, VGA, FBC, PSR and well observations and compares all
32 fences with the inherited capture. Reader blockers and unstable samples
remain visible in the collector. It supplies no write authority.
On the Air it saves before reaching live CRC control. A safely retired
outcome saves and returns to Ubuntu. An uncertain lifetime keeps the lease
and halts. Review a complete native receipt with `diagnose`. The receipt
qualifies the inherited baseline, with post-reset restoration and ownership
remaining separate. [Hardware trial contract](intel-bdw-edp-recovery.md#inherited-display-hardware-trial).

The explicit `--profile intel-edp-cycle-v1` runs the native display-only
shutdown and restore after the reference checks. It saves its checkpoint
before the screen goes dark. Both restored primary CRCs must match the
original, and the original interrupt mask and well request must be
verified at retirement. The guest is silent at the 1% host volume
setting and requires no input. A safe saved outcome returns to Ubuntu.
If a retained failure leaves the screen dark for 60 seconds, restart
manually. The collector treats a validated cycle as a diagnostic of the
original display path. [Cycle contract](intel-bdw-edp-recovery.md#display-disable-and-restore-rehearsal).

The explicit `--profile intel-edp-flr-preflight-v1` verifies a CPU-owned
framebuffer copy and PCI configuration across that display cycle. It
saves a boot checkpoint, runs silently at 1% host volume, and returns to
Ubuntu on a safely retired outcome. Its completion receipt requires
three matching pixel and configuration samples and release of the CPU
copy. The physical function stays active during this preflight.
[PCI reset preparation](intel-bdw-edp-recovery.md#pci-function-reset-preparation).

The explicit `--profile intel-edp-dark-well-v1` adds a driver-well
release and reclaim while the panel is dark. It requires three matching
firmware-well samples and both driver request readbacks, followed by the
same pixel, PCI and display restore checks. This guest is silent and
returns after saving a safe result. If the panel stays dark for 60 seconds,
restart manually. [Driver well recovery](intel-bdw-edp-recovery.md#pci-function-reset-preparation).

The explicit `--profile intel-edp-pci-hold-v1` closes PCI decode after
the panel is dark and bus mastering is inhibited. It checks the CPU RAM
copy while decode is closed and compares the live backing with memory
decode reopened before restoring bus mastering. It then verifies two
original CRCs and returns after saving a safely retired outcome. The
report records read-only samples of GGTT slot 12292 and its neighbors
before, during and after the cycle. The profile is silent at 1% host
volume. If the screen stays dark for 60 seconds, restart manually.
[Translation evidence during panel recovery](intel-bdw-edp-recovery.md#protected-translation-evidence-across-panel-recovery).

The explicit `--profile intel-edp-dark-pwm-v1` tests recovery of the
original backlight PWM with the panel off, then checks the framebuffer and
both display CRCs. It is silent at 1% host volume and returns after saving
a safely retired result. If the panel stays dark for 60 seconds, restart
manually. [Backlight PWM recovery](intel-bdw-edp-recovery.md#backlight-pwm-recovery).

The explicit `--profile intel-edp-dark-pps-v1` waits for panel T12 to
expire before restoring and verifying the original panel timing words.
It keeps the panel dark until the framebuffer and both original CRCs
verify. The guest is silent at 1% host volume and returns to Ubuntu
after saving a safely retired result. If the panel stays dark for
60 seconds, restart manually.
[Panel timing recovery](intel-bdw-edp-recovery.md#panel-power-sequencer-timing-recovery).

The v49 census and historical progress-enabled v48 frozen contract add `stolen-progress.log` to
its three original raw logs. The collector preserves and parses its pending
operation history before refusing a missing exit snapshot. See the
[progress contract](intel-bdw-stolen-scanout.md#pending-operation-progress-journal).
Progress is diagnostic only and cannot complete or accept a run. Historical
manifests keep their original raw-file contract.

The enabled **user** service runs at Ubuntu login. `resume` only collects a
pending run after the Linux boot ID changed. It never runs validation, installs,
arms or reboots. No pending return means no work and no notification. It refuses
changed collector code. After modifying code between boot and return, preserve
the raw logs and review an explicit collector migration instead of silently
claiming the original qualification.

```sh
python3 tools/device_workflow.py resume
python3 tools/device_workflow.py status
journalctl --user -u srvros-return-collect.service
```

Collection copies and verifies new raw session directories to durable local
storage **before parsing**. It then hashes prior file preservation, checks the
exact release/exit/checkpoint/native chain, repeats offline integrity checks and
verifies consumed one-shot/recovery. A missing completion, extra new sessions,
changed prior file or parser rejection is failed/incomplete evidence. Raw logs
remain available. The prepared partition is always unmounted in cleanup.
Dirty or changed boot metadata on return is refused after preserving readable
raw logs; it never becomes a pass and the runner performs no repair.

`COLLECTED_REVIEW_REQUIRED` is intentionally separate from native acceptance.
Review every required original lifetime retirement assertion and the scope of
the result, then attach the full reviewed proof. A positive nested diagnostic
alone cannot close the run:

```sh
python3 tools/device_workflow.py accept --run trial-name --proof /absolute/path/return-proof.json
# Or, after reviewing a completed collection as a failure:
python3 tools/device_workflow.py reject --run trial-name
```

A proof must match the exact runtime source, release and session and affirm
native acceptance and return integrity. This explicit agent review step is not
a request for human input. A new run is blocked until the previous run is closed.
A well-formed retained native failure is collected as incomplete for review and
rejection; an acceptance proof cannot promote that incomplete chain. Malformed
or missing evidence still fails collection after raw preservation.
After verifying the offline USB inventory, installed recovery and durable raw
copies, `reject` can also close a return with zero or multiple new guest
sessions. The workflow records the rejection and the full session inventory
before it permits a new trial.

When Ubuntu protects `/boot/grub/grub.cfg`, the runner reads that exact file
through the configured privilege helper and then performs every original
recovery assertion. Builds, VMs and PipeWire remain in the normal user session.
`import-legacy CHECKPOINT` verifies and replays a previously accepted v35 run's
sealed raw/payload/physical proof and preserves its **original** attribution; it
never upgrades old evidence to the current runtime.

Interrupted host validation resumes using intact receipts. Interrupted staging
requires `reconcile --run NAME --action stage --release EXACT_RELEASE` after
verifying the payload. An uncertain install/arm/reboot is never blindly repeated;
inspect the durable intent and use `reconcile --action disarm` only if the
installed candidate and unchanged host boot prove that action safe. A changed
host boot requires collection first. `cancel` only closes pre-install runs.

## Validation and fixture reuse

Host validation receipts key the argv, executable bytes, environment, timeout,
declared dependency contents/glob membership and outputs. Inputs are hashed again
at completion; failure, timeout or changed inputs never seals a pass. Altered
outputs invalidate reuse. Documentation outside a job's declared inputs does not
invalidate it. Full frozen qualification deliberately executes the complete
suite; completed receipts within that same run make interruption resume safe.
Declare all dependencies when adding a job. The source-audit test jobs also bind
the actual fixture executable bytes, so a new compiler result cannot reuse an old
parser/test pass.

The reusable compiler obtains flags and translation units from the canonical
Make recipe, discovering a requested batch in one Make invocation. It fingerprints cc and its selected cc1/assembler/linker helpers,
flags, environment, and compiler-discovered **system and project** headers.
Only changed units rebuild; each mutation can reuse the unchanged support units:

```sh
python3 tools/fixture_compile.py build/tests/intel-source-audit-adapter
python3 tools/fixture_compile.py build/tests/intel-source-audit-adapter \
  --source tools/test_intel_source_audit_adapter.c=/absolute/path/mutant.c \
  --output build/tests/audit-mutant
PYTHONPATH=tools python3 -m unittest test_intel_source_audit
```

Source-audit fault cases use a framed server that forks a pristine parent for
each case. The parent never executes a case. No retained or one-use object is
reset and reused across cases; all existing checks and clock/line fault points
remain. `SRVROS_FIXTURE_BATCH=0` retains ordinary subprocess execution.
When sanitizer options are set, the client defaults to that canonical path unless batching is explicitly selected.
The server has bounded request/output sizes, disabled core dumps and per-case
wall-clock limits. A transport failure fails the case instead of retrying it.

The workflow and fast fixture compiler share a checkout lock. Do not run an
ordinary Make/stage/VM harness alongside them: older tools do not acquire it.
The helper's `--under-workflow-lock` is only for an already locked caller.

## Retention

```sh
python3 tools/device_workflow.py gc                 # proposed deletions only
python3 tools/device_workflow.py gc --apply         # managed disposable caches
```

Retention affects only content-keyed validation/object cache entries, preserving
the newest entries and applying age/size limits oldest first. Runs, raw logs,
installed/banked recovery, accepted evidence and imported pinned banks are never
eligible. Legacy build directories are not guessed disposable. Archive or prune
those only after checking their manifests and durable accepted copies. Keep the
short [Air current status](machines/macbookair7-2-current.md) current; retain dated
journals as history instead of adding the same result to several long ledgers.

Successful VM runs losslessly gzip their own exFAT scratch image, verify the
decompressed SHA-256, save a durable archive receipt, then remove the unpacked
copy. VM receipts also hash all saved artifacts. Failed runs retain their
original evidence. This packing never targets a physical USB device or a
banked boot payload. Use `gzip -dk IMAGE.exfat.gz` when an offline tool needs the
original VM image again.

## Native VT-d drain profile

`new --profile intel-vtd-drain-v36` selects the separate writer image, recipe
and strict collector. It retains the full v35 regression matrix and adds the
actual adapter, core, boot gate and native image build. The same safe install,
one-shot/recovery, raw-first collection and explicit native-review gates apply.
Ordinary/source-audit recipes cannot stand in for this profile.

Prepare `build/device-fixtures/macbookair7-2-dmar.bin` from this unit's previously
accepted raw DMAR capture, never another host's table. The runner requires the
actual Air7,2 model and validates the exact136-byte checksum/hash/topology before
creating the run; the bytes enter both the frozen manifest and validation keys.
Keep an accepted copy outside build for restoration after distclean. Raw firmware
is not committed. See the [native protocol and receipt](intel-vtd-drain.md).

```sh
python3 tools/device_workflow.py new trial-name --profile intel-vtd-drain-v36 \
  --question 'Does the original held lifetime complete one disabled-state graphics memory drain?' \
  --expected 'Exact global DR/DW completion, full original retirement and preserved files; no GPU grant'
python3 tools/device_workflow.py advance --run trial-name --through qualified
```

Qualification cannot accept physical completion. After local/VM qualification,
use the existing install/arm/reboot sequence under the user's authorization, at
volume1%. An unsafe retained failure halts visibly; a missing saved completion
stays failed or incomplete when Ubuntu collection resumes.


New VT-d runs created after the authorized2026-11-15 policy review pin wire
version3 and its explicit150ms aggregate preparation/return budget. Historical
version1/2 runs keep100ms, including their failed outcomes; an older receipt
cannot be promoted by changing the current policy. Admission/source age and
individual operation waits remain unchanged, as do GT300ms, HDA400ms and
outer500ms. Include both the legacy and150ms core fault/boundary/sanitizer/
weakening suites when qualifying the selected policy. See the
[policy contract](intel-vtd-drain.md#explicit150ms-aggregate-policy-authorized2026-11-15).


### Combined System Agent invalidation profile

`new --profile intel-ggtt-invalidate-v36` selects the dedicated
`--intel-ggtt-invalidate` payload and pins **wire version4**. It keeps the complete
original CPU/audit/remapper hold, then adds the exact System Agent DWORD write/
posting read and its independent432byte receipt. Legacy `intel-vtd-drain-v36`
continues to pin version3; historical runs retain their immutable versions.
No ordinary image gains the new writer. The source/epoch/root/alias/policy and
complete enclosing retirement checks, original150/300/400/500ms budgets,
raw-first collection and reviewed acceptance remain mandatory. The exact-stage
VM proves refusal/persistence/return only, not native execution.

Qualification includes the original native/core/audit/boot/workflow/replays plus
the new adapter's both-route fault/record/sanitizer/compiled-control suite, both
pure-core policy matrices, native object width/fence checks and image isolation.
Measure actual combined hardware timing before accepting that same lifetime;
there is no new GPU mapping, pipeline/cache/reader assurance or page-flip grant.
See the [native operation contract](intel-ggtt-invalidation.md#combined-original-held-native-candidate).


Combined stages now use configuration revision3, retaining the same15-token
recipe, wire4 record, kernel operation and existing budgets. Revisions1/2 remain
readable; this creates independent immutable release metadata for host-only
qualification corrections. Both graphics profiles run `image-structure` directly
after fixture preparation in development and qualification, before the long
fault suites. It checks the explicit image/fixture allowlists, legacy exclusion,
staging and (for the combined profile) VM classification, the explicit Broadwell
TCG CPU fixture and collector dispatch. Battery/ordinary VMs retain their own
CPU selection. The CLI also exposes the combined profile directly.

### Private command-memory profile

`new --profile intel-command-memory-v37` selects the separate
`--intel-command-memory` image and pins **wire version5**. It retains the full
remapper/GGTT qualification and adds the
[private CPU command-memory owner](intel-command-memory.md),512byte receipt,
allocator/mapping/cache/retirement fault cases, fatal sanitizers and weakening
controls. The structural preflight checks the new route and raw collector;
native object checks verify supervisor writable/NX aliases and submission-core
exclusion. The exact-stage VMs use the explicit Broadwell fixture. Version4 and
older acceptance stays bound to its unchanged original raw logs.

The first native question is four private RAM pages held through the original
GPU diagnostic and fully retired afterward. Neither CPU alias ownership nor
zeroed context storage grants a GPU mapping, executable LRC or submission.
The selected150/300/400/500ms original bounds remain unchanged. Only matching
native collection and independent media/recovery review can accept that lifetime.

Air7,2 now has one [accepted original kind2 CPU arena lifetime](machines/macbookair7-2.md#native-private-command-memory-accepted)
on4864ad3a/838082d16f6be16d, after33 frozen host gates and both exact-stage VMs.
Its original final log clipped a boot-command-line prefix at the64KiB bound.
Acceptance records an explicit reviewed view with exact complete-checkpoint
overlap and snapshot sequence/length checks; raw files and all hardware receipts
remain unchanged. The original collection refusal is retained. This is not a
general permission to discard unknown receipts or replace missing hardware rows.

Future workspace snapshots omit only a partial leading line and preserve an
exact-boundary first record and raw total-byte sequence. Ordinary/older images
retain64KiB; the isolated v38 and full-GT profiles use96KiB. Raw
bootlog byte APIs retain their existing semantics. Missing protocol/checkpoint
records still refuse; a logging change never accepts a native lifetime by itself.
The full suites still repeat their structural checks; no gate is skipped.

### Paired native admission result

The [v38 observer](intel-command-ownership.md) now has one accepted original
kind2 Air7,2 lifetime on2abaf8f9/f0a84ce57c164e9c. All23 frozen checks and both
exact-stage VMs pass. Ubuntu's unchanged return service collects the matching
session; full original retirement, raw/checkpoint validation, prior-file and
offline/recovery review close it as bounded native admission evidence. The
67,351byte raw exit fits96KiB without prefix recovery. This accepts no GPU
mapping, DMA/cache completion or all-reader ownership. The local one-shot
handoff waits for the qualifier to finish, requires every frozen receipt and
then uses the existing guarded install/arm/reboot sequence; it never retries
failed qualification or bypasses fresh media/recovery/1% checks.


## Separate full-GT owner and epoch trial

New v41 runs require version3 owner receipts: the original GT live-check
interval/snapshot receipt, a single-use read-admission receipt and five measured
guard-cost rows. Historical v39/version1 and v40/version2 collection remain
explicitly supported; new v39/v40 creation refuses. Runtime/header/collector
versions must match the frozen manifest. No legacy record is upgraded into a
fresh live admission.

The Air7,2-only `intel-gt-bootstrap-v41` profile selects the separate
`--intel-gt-bootstrap` image and exact `srvros.intel-ring=gt-bootstrap-v1` recipe.
It does not require or reuse the old nonzero/reset/VT-d source graph. Its
version3 owner/version1 reset receipts use wake wire37; these names are separate from
the older v37 CPU-command-memory profile. It accepts no GPU memory or tear-free
capability. Native acceptance is pending until the matching physical run passes.

```sh
python3 tools/device_workflow.py new original-gt-bootstrap \
  --profile intel-gt-bootstrap-v41 \
  --question 'Does this original full-GT owner restore all fences and retire with a fresh new-epoch census?' \
  --expected 'Two full pulses, exact fences/display/backing, fresh epoch, original clocks, complete parent retirement and clean media/recovery'
python3 tools/device_workflow.py advance --run original-gt-bootstrap
```

For the firmware-cost follow-up, capture this host's DSDT before creating a run:

```sh
mkdir -p build/device-fixtures
sudo install -m 0644 /sys/firmware/acpi/tables/DSDT build/device-fixtures/macbookair7-2-dsdt.bin
```

Keep this raw firmware private and ignored. Do not substitute a sibling table.
The Air7,2 matcher must accept the captured positive fixture; exhaustive prefix,
byte/paired mutations, independent original-reference equality, fatal sanitizers
and compiled controls run in both frozen firmware-identity jobs. The table bytes
are hashed job inputs; missing/changed inputs cannot seal qualification. Preserve
the local fixture outside build before cleanup, or recapture it on the same host.
This adds two jobs (22 total), keeps v41/wire3 and all original deadlines, and
supplies no native timing or ownership acceptance.

As with the other profiles, ordinary advance qualifies without arming. Under
existing user reboot authorization, advance through `boot_requested` only after
all frozen development, native fault/control/sanitizer/legacy/image gates and
both exact-stage VM paths pass. The workflow verifies1% volume and records the
model/source/release/workspace/recovery and one-shot state before reboot.
Instructions/progress are visible before aperture exclusion. No input is
required. A safely saved outcome returns automatically; uncertain GPU/fence or
parent state retains the physical owners and halts behind the visible restart
instruction. It cannot rely on drawing through an unverified CPU fence.

The collector preserves raw logs before applying its explicit historical-entry
view. Original32-fence vectors, five controls, two pulses, partial PCI/display
prefixes, source clocks and the actual new epoch remain independently required.
A logical child returned before a failed closing clock does not release the
independent physical parent or become a pass. Collect/review the matching run
before any next candidate. VM refusal/save/return is never native acceptance.

## Multi-second diagnostic series

Air7,2 has an explicit `intel-gt-seconds-v42` profile for the user-requested
three-run timing experiment. It selects a separate image/recipe and owner wire4:
preparation3s, GT phase3s/total4s, HDA5s and outer6s. Individual hardware waits,
poll caps and ownership/preservation checks remain unchanged. The original
full-GT profile retains its original limits. See the
[timing contract](intel-bdw-gt-bootstrap.md#separate-multi-second-diagnostic).

```sh
python3 tools/device_workflow.py new seconds-trial-r1 \
  --profile intel-gt-seconds-v42 \
  --question 'Does the complete original GT lifetime retire under multi-second aggregate limits?' \
  --expected 'Complete diagnostic chain, preserved state and clean media/recovery; ordinary timing acceptance withheld'
python3 tools/device_workflow.py advance --run seconds-trial-r1
# Only after full qualification, with existing local physical reboot authorization:
python3 tools/gt_seconds_series.py start --first-run seconds-trial-r1
```

The first run must be fully qualified. The profile adds wide-policy/series tests
and the separate image to both validation levels, retaining all22 original jobs
(26 total), followed by both exact-stage VM persistence/recovery paths. The
explicit series installs its own user service, ordered after the unchanged
collection-only startup service. The configured user manager must start on
Ubuntu return; verify this host's setup rather than assuming another unit's
login/linger policy. Keep the source commit and unit configuration frozen until
the series ends, including documentation commits. Every later trial goes through
the guarded qualification/install/media/recovery/1%/one-shot sequence again.

After each return it collects and strictly verifies the matching raw session and
offline integrity, runs `diagnose`, independently banks evidence, then advances.
It stops after exactly three complete diagnostics, or on any failure, incomplete
result, source/configuration change or unsafe interrupted operation. It never
promotes diagnostic timing to ordinary acceptance or bypasses a failed gate.
An uncertain GPU/fence/parent state still halts for a manual restart. Safe saved
completion returns to Ubuntu automatically; no human input is required.

```sh
python3 tools/gt_seconds_series.py status
python3 tools/gt_seconds_series.py stop
```

`stop` prevents future trials; an already requested reboot may finish and is
still collected. The private plan/action log and per-run records live under
`~/.local/share/srvros/device-workflow`, and banks under
`~/.local/share/srvros/evidence`. A stopped plan must be reviewed/archived before
another explicit series. A successfully diagnosed run is terminal `DIAGNOSED`,
with original timing acceptance and physical tear-free both false. `diagnose`
rechecks raw hashes, typed chain and installed/media/recovery state before closing.
The summary records actual preparation, original parent lifetimes and separate
closing guard, borrow return and final guard costs for selecting future budgets.

The first Air7,2 series on source `2a61bed1` / release `2281c7cc04bacba7`
completed all three runs, with26 jobs and both exact-stage VMs repeated for each.
The controller reached `COMPLETE`, independently banked53 files per result and
disabled its own service without a fourth boot. All three diagnoses remain
separate from ordinary timing acceptance. The
[unit journal](machines/macbookair7-2.md#three-multi-second-gt-diagnostic-runs-complete)
records actual times, original-limit comparisons and remaining GPU ownership work.

## Practical GT timing candidate

The Air7,2-only `intel-gt-practical-v43` profile selects
`--intel-gt-bootstrap-practical`, its own image/recipe and owner wire5. Limits
are250ms preparation,100ms maintenance phase,500ms GT,750ms HDA and1s outer;
ordinary and seconds policies remain unchanged. Successful completion still
requires diagnostic review through `diagnose`; ordinary `accept` refuses it.
No GPU memory/completion authority is added.

```sh
python3 tools/device_workflow.py new practical-gt-trial \
  --profile intel-gt-practical-v43 \
  --question 'Does the original full-GT lifetime retire within the measured practical limits?' \
  --expected 'Exact wire5 policy, original owners and complete preservation/retirement; clean media/recovery'
python3 tools/device_workflow.py advance --run practical-gt-trial
# After all30 frozen jobs and both exact-stage VMs, under existing reboot authorization:
python3 tools/device_workflow.py advance --run practical-gt-trial --through boot_requested
# On Ubuntu return, the ordinary service collects only; review and close:
python3 tools/device_workflow.py diagnose --run practical-gt-trial
```

The30-job plan retains the original22 gates and four seconds gates, then adds
four practical gates. The private replay fixtures are
`build/device-fixtures/gt-seconds-history/r{1,2,3}/` with `report.json`, `exit.log`
and `session-a.log` from this unit's completed seconds series. Restore only from
its independently verified banks, checking each source hash against `bank.json`
before copying; never copy another unit's acceptance or edit the raw bytes.
Both practical jobs require exactly three original reports and exact reparse
equality/checkpoints; all nine files are hashed job inputs. Missing fixtures
refuse frozen qualification. Portable tests may skip native replay when those
private files are absent, but cannot establish this unit's qualification.

The previous seconds controller remains complete/disabled and is not reused or
generalized for this trial. The single-run workflow verifies model, AC, this
unit's USB/recovery, exact payload, media,1% volume and one-shot state. Guest
instructions precede aperture exclusion; no input is required. Safe saved and
unmounted outcomes return to Ubuntu, while uncertain ownership halts visibly.
The current [unit record](machines/macbookair7-2-current.md) distinguishes host
qualification from the new physical result.

The first practical trial now completes on Air7,2 runtime `b7752e6f` / release
`33d9e5dacde0d12b`, session `session-0006607172203a36-00`. All30 jobs, both
exact-stage VMs, receipt-guarded single handoff, automatic return collection and
`diagnose` pass;58 independently banked files and raw/checkpoint reparse verify.
Preparation153.910ms and outer385.267ms fit the250ms/1s bounds, with complete
parent/15-alias retirement. It remains diagnostic-only with no original-timing
or GPU ownership grant. The single handoff has ended and no further boot is armed.

### Full-GT memory composition candidate

`--profile intel-gt-memory-v44` selects the original post-reset child,
`--intel-gt-memory` stage flag and `gt-bootstrap-memory-v1` recipe. Wire6 requires
its complete same-owner remapper/GGTT/alias/census receipt in addition to the
original full-GT chain. All36 frozen jobs and both exact-stage VM paths must pass
before boot. Current practical clocks and96KiB raw capacity stay unchanged.
The ordinary collector validates the matching raw checkpoint and offline USB
integrity; `diagnose` can close a complete diagnostic. `accept` refuses it.
This cannot accept native tear-free or discharge memory/cache/reader obligations.
See the [composition contract](intel-bdw-gt-bootstrap.md#same-owner-post-reset-memory-preparation-wire6).

Air7,2's first completed wire6 native run is source `c86685d8`, release
`434e31fd8123e5bd`, session `session-00066073af2a582b-00`. All36 slots and both
VM paths pass; strict collection/diagnosis verifies both operations, alias/parent
retirement, raw snapshots and offline preservation. The705-file evidence bank
and separate handoff records are outside build. `DIAGNOSED` records this narrow
operation result; it does not promote all255 remaining GPU obligations or native
tear-free acceptance. See the [unit evidence](machines/macbookair7-2.md#native-full-gt-memory-child-completes).

### Full-GT display translation preservation

`--profile intel-gt-range-v56` selects the isolated `--intel-gt-range` image
and `gt-bootstrap-range-v1` recipe. It freezes the local Air7,2 firmware
fixtures, host checks and exact wire9 image. The release ID also binds the
source commit, including when two commits build byte-identical binaries.
QEMU must refuse hardware
admission before reset, PTE mapping or translation reads, save intact
checkpoints and return with its disposable workspace. The missing-workspace
rehearsal must halt. Both VM receipts bind the same staged manifest.
Historical log collection recognizes bootstrap wires 1–11 paired with wake37
for the existing 96 KiB limit. Unknown wire versions and ordinary sessions
retain the 64 KiB limit.

The unattended native trial uses the original full-GT memory sequence.
It compares all 128 trailing translations of the inherited display plus
one candidate entry across reset and memory maintenance. The matching
session is saved to USB with a 96 KiB log limit. Clean completion returns
to Ubuntu. If the display is unchanged for 60 seconds while exclusion is
held, photograph it and restart manually. The collector closes complete
preservation evidence as `DIAGNOSED`. [Preservation contract](intel-bdw-gt-bootstrap.md#held-display-translation-preservation-wire9).

`--profile intel-gt-primary-v57` adds two geometry and display-reader samples
after the wire9 comparison while the original requester is inhibited. Its
source-bound stage uses `--intel-gt-primary` and a distinct wire10 receipt.
The workflow keeps both exact-image VM paths and accepts a clean native return
only as a diagnostic. [Sample and footprint contract](intel-bdw-primary-range.md#post-maintenance-wire10-capture).

`--profile intel-gt-aux-v58` uses `--intel-gt-aux` for the source-bound
wire11 image. It checks VGA, FBC, PSR and the eDP route around the held primary
samples. The two VM checks and all older host checks still run. A complete
report records the observed activity and alias retirement as a diagnostic.
[Auxiliary display capture](intel-bdw-primary-range.md#auxiliary-display-readers-under-the-same-hold).
