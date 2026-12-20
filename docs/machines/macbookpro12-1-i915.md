# MacBookPro12,1 graphics memory acquisition audit

20 December 2026 · Ubuntu 26.04.1, kernel `7.0.0-48-generic`,
signature `Ubuntu 7.0.0-48.48-generic 7.0.14`, Broadwell 8086:162b revision 09.
SrvrOS base `ae5df4ea5`, Air comparison at `86f982578`.

**Design decision.** Keep the original as the recovery display. Model
two driver-owned RAM images at separate, privately claimed global
graphics addresses. The 64 MiB firmware reservation does not have
to hold all three images. Do not reuse Linux addresses, borrow the
first tile as scratch, or arm hardware. The missing step is a verified
handoff of the graphics translation table and its users.

## Observed in Ubuntu

The journal and privileged read-only snapshot share the same boot.
The journal records the Intel reservation at +1.019 s, simpledrm at
+1.086 s, i915 discovery at +5.797 s, registration at +6.122 s and
the console switching to i915 at +6.129 s. The memory resource map
and GEM report agree on a 64 MiB graphics reservation at
`[0x8c000000, 0x90000000)`. This is the total before internal exclusions.
The DMAR reserved region begins 8 MiB lower. Neither that region nor
the 256 MiB PCI aperture at `0xb0000000` measures available graphics RAM.

The global graphics translation table (GGTT) maps GPU addresses to
backing pages. All ranges below are half-open **GPU offsets**, not
CPU addresses. Snapshot sources were i915_gem_framebuffer, i915_gem_objects,
DRM state, fb0 sysfs and /proc/iomem. Each object reported one pinned
mapping. The i915 debug printer counts pinned mappings, not pin references.

| Role | Object | GGTT interval | Backing evidence |
|---|---:|---|---|
| Console | 16,000 KiB | `[0, 0x00fa0000)` | X tiled, fence 0, stolen offset 0x1000 |
| Cursor | 16 KiB | `[0x00fa2000, 0x00fa6000)` | Linear, no stolen tag |
| Desktop candidate 1 | 16 MiB | `[0x00fc0000, 0x01fc4000)` | X tiled, per-process mapping, no stolen tag |
| Desktop candidate 2 | 16 MiB | `[0x05040000, 0x06044000)` | X tiled, per-process mapping, no stolen tag |

The physical console start computes to `0x8c001000`. This matches
the Pro's earlier first tile. The observed layout strongly supports
firmware reuse. The snapshot cannot establish every intermediate
mapping or the identity of the object at boot. The two user objects
are consistent with system memory on this integrated part. No physical
page list, contiguity or exclusive DMA ownership follows from debugfs.

Only Pipe A was active. Its primary showed XR30, 2560 × 1600, 10,240
bytes per row, X tiling. Cursor A was AR24. The console has depth 24.
All three full-size objects use four bytes per pixel. These separate
snapshots neither identify which desktop object was live nor demonstrate
an alternating sequence. Preserve the Pro's original pixel format.

The image requires 4,000 pages. Each user object contains 4,096 pages
and has a 4,100-page GGTT extent. Rounding 16 MiB up to an eight-row
X-tile stride of 81,920 bytes produces that extent, consistent with
`gem/i915_gem_tiling.c:i915_gem_fence_size`. The four extra pages do
not establish a 128-entry translation guard. Linux makes that workaround
conditional on display VT-d in `display/i9xx_plane.c` and
`display/intel_display.c:intel_scanout_needs_vtd_wa`. Keep the SrvrOS
guard unchanged.

## How the installed driver gets there

These are source paths, not a trace of each branch. Line numbers refer to
Ubuntu's exact linux-source-7.0.0 package version 7.0.0-48.48, verified
against the APT SHA-256
`f830e195fd80fb933edba1ab185e476811a961bbefee87489b2d4a67921bab22`.
Links point to the corresponding upstream v7.0 files for comparison.
Paths below default to drivers/gpu/drm/i915.

1. [Early x86 reservation](https://github.com/torvalds/linux/blob/v7.0/arch/x86/kernel/early-quirks.c).
   The Broadwell PCI table selects gen8_early_ops. Read the graphics
   stolen base and size and exclude the range from ordinary RAM via
   E820 (530–532, 571, 598–621). This alone does not allocate a framebuffer.
2. [Device takeover](https://github.com/torvalds/linux/blob/v7.0/drivers/gpu/drm/i915/i915_driver.c).
   During MMIO probe, sanitize_gpu attempts an all-engine reset on
   hardware whose reset preserves the display (206–214, 352). The
   Broadwell profile in i915_pci.c qualifies. The caller does not check
   the reset return. The boot log cannot certify completion. Hardware
   probe discovers the GGTT, detaches conflicting framebuffer drivers
   through drivers/video/aperture.c, initializes GGTT hardware and
   probes memory regions (503–527). Removing a competing kernel
   driver does not exclude SMM or peer traffic.
3. [Stolen allocator](https://github.com/torvalds/linux/blob/v7.0/drivers/gpu/drm/i915/gem/i915_gem_stolen.c).
   Request the resource, inspect the Broadwell upper reservation,
   subtract it and initialize drm_mm over the usable range (385–404,
   536–584). Ordinary Gen8 allocation skips the first page. Fixed
   firmware objects use a locked drm_mm_reserve_node at the specified
   offset (761–808). The total printed by intel_memory_region_debug
   is not the remaining free space.
4. [Initial plane reconstruction](https://github.com/torvalds/linux/blob/v7.0/drivers/gpu/drm/i915/i915_initial_plane.c).
   During display probe before i915_gem_init, reconstruct the active
   primary from format, dimensions, pitch, tiling and offset. Read the
   base GGTT entry, check presence, memory type and bounds, then request
   a preallocated object for the inferred extent. Apply the console
   size limit, set cache and tiling state, pin the fixed global VMA
   and retain a display reference and fence where applicable. The
   base lookup does not verify every inherited entry. If reconstruction
   and sharing fail, [Linux can disable the plane](https://github.com/torvalds/linux/blob/v7.0/drivers/gpu/drm/i915/display/intel_initial_plane.c).
   SrvrOS must preserve the inherited display on refusal.
5. [Mapping and visibility](https://github.com/torvalds/linux/blob/v7.0/drivers/gpu/drm/i915/gt/intel_ggtt.c).
   Gen8 selects nop_clear_range for ordinary hole clearing and a
   separate scratch operation (1287–1288). The initial hole walk
   is not proof of a hardware-wide clear. Binding writes translations
   from the scatter/gather list, fills padding and invalidates after
   the writes (492–529). [Display pinning](https://github.com/torvalds/linux/blob/v7.0/drivers/gpu/drm/i915/gem/i915_gem_domain.c)
   chooses a cache policy, tries mappable space, can fall back to
   another suitable global address, marks scanout and flushes.
   A printed GEM cache level is not a CPU alias audit.
6. [Atomic display lifetime](https://github.com/torvalds/linux/blob/v7.0/drivers/gpu/drm/i915/display/intel_display.c).
   Prepare and pin new planes, wait for flip completion and defer old
   plane cleanup (6615, 7546, 7644–7645, 7208–7221). Old storage cannot
   be returned to the allocator simply because a base write posted.

### Translation and reset boundary

Linux's [Intel IOMMU quirk](https://github.com/torvalds/linux/blob/v7.0/drivers/iommu/intel/iommu.c)
covers **both** 1626 and 162b (Ubuntu lines 3959–3965 and 3994–4008).
The journal logged the graphics exception. The GPU lacked an IOMMU
group and only dmar1 was registered. Linux reported translated default
domains and queued invalidation on the shared unit. This does not
establish the domain or permissions of every device. The GPU's GGTT
still translates scanout. Graphics DMA remapping and GGTT translation
are independent. Do not infer that the Pro should enable graphics
VT-d or that the shared unit can be switched with AHCI running.

## Comparison and next step

| Path | Recovery and private storage | Address management |
|---|---|---|
| Ubuntu Pro | Stolen console, two separate user objects observed | General GEM and GGTT allocators, driver takeover |
| Air7,1 | Original plus two 1,184-page slots at 1366 × 768 | Two fixed graphics-only intervals, 5,632-byte pitch |
| Air7,2 | Original plus two 1,484-page slots at 1440 × 900 | Same intervals, 6,144-byte pitch |
| SrvrOS Pro | Inherited console only, 2560 × 1600 | No authorized private mapping, 10,240-byte pitch |

Both Air builds use [desk_reserve and desk_vector](../../kernel/src/drivers/intel_gt_desktop.inc).
They retain the seed allocation, allocate a second tagged RAM extent,
verify kernel write-back aliases and cache compatibility, claim GPU
intervals and check all fences and expected entries. The [common rotation
code](../../kernel/src/drivers/intel_bdw_desktop.inc) binds once, invalidates,
checks readback, flushes dirty tiles, checks the live plane and retires
the previous display reader before reuse. On normal exit it restores
the original plane before undoing both mappings. Uncertain state
retains resources. The newer main changes in those two files concern
brightness and handback. The slot layout is unchanged.

Two address checks rule out direct reuse on the Pro.

* The first Linux user range falls inside the SrvrOS inherited 34 MiB
  X fence. In particular it begins at page 4,032 and would overlap
  the last 96 pages of the protected `[4000, 4128)` translation tail.
  The cursor starts at page 4,002 in that same tail. The second
  desktop range lies entirely in the earlier first-tile alias
  run starting at page 16,383. These are different boots and translation
  tables. Linux's assignments give no right to use either address.
* Air offsets 0x10200000 and 0x10800000 are 1,536 pages apart.
  Pro slots would overlap by 2,624 pages. Both offsets initially
  aliased live image data in the [Pro survey](macbookpro12-1.md#native-shared-page-result-release-03db0ddfdb8328f9).
  The Air dummy entry also names the first tile. The Air driver checks
  the entry **and** holds an independent claim before exchange.

For the next RAM-only model, separate physical backing, GPU address
allocation and display lifetime. Exercise the existing [three-band
surface plan](../../kernel/include/srvros/intel_bdw_surface.h) with
two disjoint 4,160-page slots (32.5 MiB total), no reliance on contiguous
physical storage across bands and the original untouched. Each aligned
slot spans nine table pages when starting on a table-page boundary.
The Air adapter currently assumes three per slot, one backing band and
device 1626. Keep its native gate closed. Test failure before and after
each exchange, cache publication, delayed completion, loss of ownership
and restoration with both slots pinned on uncertainty.

The [Pro EFI replay](macbookpro12-1.md#continuous-ownership-assessment--2026-12-19)
still returns zero grants. Without a verified same-boot handoff covering
firmware, prior engine work, DMA, display readers and cache visibility,
even a geometrically valid plan remains simulation only. Preserve the
64 KiB firmware queue and existing SSD reservations. No address in
this note is a proposed native write target.

## Evidence and replay

The private capture and analysis remain in the local workspace under
`hardware-macbookpro12-1/i915-audit/`. The raw debug output contains
kernel object identifiers. Keep it off Git. Live snapshot SHA-256
`89ee04fae7a79123a7797717c00bfc4d67f5c84520235ed947456c0b8c8ddbfe`.
The source manifest records the Ubuntu package and inspected files.
The exact kernel tree uses drivers/video/aperture.c for the PCI handoff.

From SrvrOS, replay the archived data and run the host comparisons.

```sh
python3 -I ../hardware-macbookpro12-1/i915-audit/analyze.py
python3 tools/pro121_efi_continuity.py ../hardware-macbookpro12-1/efi-c52f5528e7050136
make -j1 test-intel-bdw-surface test-pro121-original-flip test-pro121-flip-ownership test-intel-bdw-primary-flip test-intel-gt-air71-desktop test-intel-gt-desktop
```
