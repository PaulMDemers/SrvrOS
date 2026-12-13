#include <srvros/intel_bdw_private_frame.h>
#include "intel_peer_rcs.inc"
#include <srvros/air_efi_peer.h>
#include <srvros/intel_peer_dma_control.h>
#include <srvros/intel_peer_dma_tables.h>
#include <srvros/intel_peer_pci_hold.h>
#include <srvros/x86_cache.h>
#include "../arch/x86_64/io.h"

#define PEER_DMA_VA (EDP_VA + 0x180000)
#define PEER_VTD INTEL_DMA_AIR_PEER_UNIT
#define PEER_XHCI 0xc1600000ull
#define PEER_XHCI_EXT_PAGE 0x8000u
#define PEER_DEADLINE_US 100000u
#define PEER_SCANOUT_RESTORE_US 20000u
#define PEER_IDENTITY_ARENA_PAGES 16u
#define PEER_DISABLED_GSTS AIR_EFI_PEER_DISABLED_GSTS
#define PEER_ACTIVE_GSTS 0xc1000000u
#define PEER_UPPER_FIRST (0xffa00000u / 4096u)
#define PEER_UPPER_PTE (0x800000u + PEER_UPPER_FIRST * sizeof(uint64_t))
#define PEER_PCH_RCBA 0xfed1c000u
#define PEER_PCH_PMBASE 0x1800u
#define PEER_PCH_SAMPLE_US 10000u

extern volatile struct limine_efi_system_table_request air_peer_efi_request;
extern volatile struct limine_hhdm_request hhdm_request;

_Static_assert(BDW_EDP_FENCED_BASE % (6144u * 8u) == 0 && BDW_EDP_FENCED_BASE % 0x40000u == 0 &&
    BDW_EDP_FENCED_SLOT >= BDW_EDP_BACKING_PAGES &&
    BDW_EDP_FENCED_BASE + BDW_EDP_BACKING_PAGES * 4096u <= BDW_EDP_FENCE_END,
    "The X-tiled alternate starts at a tile row and fits the inherited fence with its fetch tail");

struct peer_cold_sample {
    uint64_t begin, end, pte;
    uint32_t core[2], residency, request[2], ack[2];
};

struct peer_pch_sample {
    uint64_t begin, end, trap[4];
    uint32_t smi_enable, smi_status, trap_status;
    uint16_t pmcon;
};

enum peer_trial_stage {
    PEER_START = 1, PEER_DISPLAY, PEER_XHCI_IDLE, PEER_REMAP_BASELINE, PEER_ROOT,
    PEER_PCI_HOLD, PEER_TRANSLATION, PEER_RETURN, PEER_FINAL_DISPLAY, PEER_COMPLETE,
    PEER_HISTORICAL_PREFLIGHT_COMPLETE, PEER_IDENTITY_PREFLIGHT_COMPLETE, PEER_IDENTITY_COMPLETE,
};
enum peer_xhci_step {
    PEER_XHCI_IDENTITY = 1, PEER_XHCI_DECODE, PEER_XHCI_ALIAS, PEER_XHCI_CAPS,
    PEER_XHCI_LEGACY, PEER_XHCI_HALTED, PEER_XHCI_PASSED,
};
enum peer_table_step {
    PEER_TABLE_ADMIT = 1, PEER_TABLE_FRAME, PEER_TABLE_ALIAS, PEER_TABLE_ZERO, PEER_TABLE_READY,
};
enum peer_identity_step {
    PEER_IDENTITY_ADMIT = 1, PEER_IDENTITY_FRAMES, PEER_IDENTITY_ALIASES,
    PEER_IDENTITY_BUILT, PEER_IDENTITY_READBACK,
};

static struct {
    struct intel_alias_ram_catalog ram;
    struct intel_peer_pci_hold pci;
    struct intel_peer_pci_function inventory[INTEL_AIR7_2_PCI_FUNCTIONS];
    struct intel_peer_dma_control remap;
    struct intel_dma_sample original;
    struct edp_dark_census scanout;
    struct intel_bdw_ggtt_span tiled;
    struct bdw_private_result frame;
    uint64_t frame_begin, frame_end;
    bool private_frame, frame_verified, fenced_drain, shadow;
    unsigned tree_checks;
    uint64_t verify_begin, verify_end;
    struct bdw_private_result recheck;
    struct scanout_interval fresh_loan;
    struct peer_pch_sample pch[2];
    struct air_efi_peer_graphics efi_graphics, kernel_graphics;
    struct air_efi_peer_lifetime_report lifetime;
    struct air_efi_peer_clone clone;
    uint64_t start, restore_begin, finish, table, before, after, alias;
    uint64_t scanout_limit, scanout_hash;
    uint64_t identity_arena, identity_private, identity_digest;
    uint64_t identity_irta[3], identity_active_root;
    uint64_t efi_root, efi_digest;
    uint64_t efi_previous_irta, efi_kernel_irta;
    uint64_t efi_graphics_backing;
    uint32_t efi_previous_status;
    uint32_t identity_active_status;
    uint32_t xhci_cmd, xhci_status, xhci_legacy, alias_reason;
    uint32_t xhci_id, xhci_bar_lo, xhci_bar_hi, xhci_pci_command;
    uint32_t xhci_cap, xhci_hcs, xhci_hcc, xhci_ext;
    uint32_t preflight_bus_masters;
    uint32_t scanout_frame[2];
    unsigned xhci_step, xhci_mtrr, xhci_pat, xhci_effective;
    unsigned stage, proof_checks, table_step;
    unsigned identity_step, identity_used, switch_step, inventory_checks;
    unsigned fresh_matches;
    unsigned graphics_samples;
    bool efi_prepared, efi_lifetime, efi_clone;
    bool table_released, identity_released, tiled_verified;
    bool acquired, mapped, active, retained, released, preflight, identity_live, inventory_stable, display_bars;
    bool full_scanout, graphics_drain, cold_observation, close_io, fresh_range, fresh_returned, upper_drain;
} peer_trial;

static struct {
    struct edp_live_census live;
    struct edp_requester_sample requester;
    struct scanout_interval loan;
    struct peer_cold_sample cold[3];
    unsigned admitted, verified, cold_samples;
    unsigned pinned_ptes, routes, blockers;
    uint32_t strap;
    uint64_t guard_epoch, boot_gate;
    bool claimed, returned;
} peer_graphics;

static struct {
    bool selected, monitoring, complete;
    unsigned pins, passes, matches, checks;
    uint32_t ack;
    uint64_t begin, end;
} peer_memory;

static bool peer_check_tree(const uint64_t *arena, uint64_t phys, size_t used, uint64_t image)
{
    return (peer_rcs.selected ? intel_peer_dma_check_air_render : intel_peer_dma_check_air_mailbox)
        (arena,phys,used,image);
}

static unsigned peer_private_pages(void)
{
    return peer_trial.full_scanout ? BDW_EDP_BACKING_PAGES + (peer_rcs.selected ? BDW_RENDER_PAGES : 0) : 1;
}

static bool peer_display_held(void)
{
    struct edp_adapter *a = &edp_session;
    return edp_held(a) && display_access_pinned(&a->lease) &&
        vmm_diagnostic_sole_kernel_root(a->backing.common.cr3);
}

static bool peer_alias(uint64_t expected, bool writable)
{
    struct vmm_alias_observation observed;
    return peer_trial.mapped && peer_trial.alias == expected &&
        vmm_diagnostic_kernel_alias(edp_session.backing.common.cr3, PEER_DMA_VA, expected, 1, 39,
                                    &observed, NULL) &&
        observed.leaf_sizes == 1 && observed.pat_index == 2 && !observed.user &&
        observed.no_execute && observed.writable == writable;
}

static bool peer_retire_alias(void)
{
    if (!peer_trial.mapped) return true;
    const uint64_t root = edp_session.backing.common.cr3;
    uint64_t physical;
    if (!vmm_virt_to_phys_in_space(root, PEER_DMA_VA, &physical) || physical != peer_trial.alias ||
        !vmm_unmap_page_in_space(root, PEER_DMA_VA, &physical) || physical != peer_trial.alias ||
        vmm_virt_to_phys_in_space(root, PEER_DMA_VA, &physical)) return false;
    peer_trial.mapped = false;
    return true;
}

static bool peer_map(uint64_t physical, bool writable, const struct x86_cache_snapshot *cache)
{
    const uint64_t root = edp_session.backing.common.cr3;
    struct vmm_unmapped_detail detail;
    struct vmm_alias_inventory inventory;
    const struct vmm_physical_span span = {.physical = physical, .pages = 1};
    unsigned mtrr = 255, pat = 255, effective = 255;
    if (peer_trial.mapped) return false;
    const bool cache_valid = x86_cache_page(cache, physical, 2, &mtrr, &pat, &effective);
    if (physical == PEER_XHCI) {
        peer_trial.xhci_mtrr = mtrr;
        peer_trial.xhci_pat = pat;
        peer_trial.xhci_effective = effective;
    }
    if (!cache_valid || mtrr || effective) return false;
    if (!vmm_diagnostic_kernel_physical_unmapped(root, &span, 1, 39, peer_trial.ram.ranges,
                                                  peer_trial.ram.count, &inventory, &detail)) {
        peer_trial.alias_reason = detail.walk.reason;
        return false;
    }
    peer_trial.alias = physical;
    const uint64_t flags = VMM_PAGE_CACHE_DISABLE | VMM_PAGE_NO_EXECUTE | (writable ? VMM_PAGE_WRITABLE : 0);
    const bool mapped = vmm_map_page_in_space(root, PEER_DMA_VA, physical, flags);
    uint64_t observed;
    peer_trial.mapped = mapped || vmm_virt_to_phys_in_space(root, PEER_DMA_VA, &observed);
    return mapped && peer_alias(physical, writable);
}

static uint32_t peer_word(uint32_t offset)
{
    return *(volatile const uint32_t *)(PEER_DMA_VA + offset);
}

static bool peer_pch_decode(const struct pci_device *pch)
{
    return pch && !pch->bus && pch->device == 31 && !pch->function &&
        pci_read_config32(pch, 0) == 0x9cc38086u && pci_read_config8(pch, 8) == 3 &&
        pci_read_config32(pch, 0x40) == (PEER_PCH_PMBASE | 1u) &&
        pci_read_config8(pch, 0x44) == 0x80u &&
        pci_read_config32(pch, 0xf0) == (PEER_PCH_RCBA | 1u);
}

static void peer_pch_observe(unsigned phase, const struct x86_cache_snapshot *cache)
{
    const struct pci_device *pch = edp_session.backing.common.pch;
    if (!peer_display_held() || peer_trial.mapped || !peer_pch_decode(pch)) return;

    struct peer_pch_sample sample = {.begin = now(NULL), .pmcon = pci_read_config16(pch, 0xa0)};
    const uint32_t saved_reason = peer_trial.alias_reason;
    const uint64_t page = PEER_PCH_RCBA + 0x1000u;
    bool valid = sample.begin && sample.pmcon != UINT16_MAX && peer_map(page, false, cache);
    if (valid) {
        sample.smi_enable = inl(PEER_PCH_PMBASE + 0x30u);
        sample.smi_status = inl(PEER_PCH_PMBASE + 0x34u);
        sample.trap_status = peer_word(0xe00);
        valid = sample.smi_enable != UINT32_MAX && sample.smi_status != UINT32_MAX &&
            sample.trap_status != UINT32_MAX;
        for (unsigned i = 0; i < 4 && valid; ++i) {
            const uint32_t offset = 0xe80u + i * 8u;
            const uint32_t low = peer_word(offset), high = peer_word(offset + 4u);
            sample.trap[i] = (uint64_t)high << 32 | low;
            valid = sample.trap[i] != UINT64_MAX && low == peer_word(offset) && high == peer_word(offset + 4u);
        }
        valid = valid && inl(PEER_PCH_PMBASE + 0x30u) == sample.smi_enable &&
            peer_pch_decode(pch) && pci_read_config16(pch, 0xa0) == sample.pmcon && peer_alias(page, false);
    }
    /* This sample uses the scratch alias before admission or after the peer
     * root has returned. Failure cannot borrow the alias from a live root. */
    if (!peer_retire_alias()) {
        peer_trial.retained = true;
        return;
    }
    peer_trial.alias_reason = saved_reason;
    if (!valid || !peer_display_held()) return;
    sample.end = now(NULL);
    if (sample.end > sample.begin && sample.end - sample.begin <= PEER_PCH_SAMPLE_US)
        peer_trial.pch[phase] = sample;
}

static bool peer_xhci_idle(const struct x86_cache_snapshot *cache)
{
    peer_trial.xhci_step = PEER_XHCI_IDENTITY;
    const struct pci_device *usb = pci_find_by_class(0x0c, 3);
    if (!usb || usb->bus || usb->device != 20 || usb->function || usb->prog_if != 0x30) return false;
    peer_trial.xhci_id = pci_read_config32(usb, 0);
    if (peer_trial.xhci_id != 0x9cb18086) return false;
    peer_trial.xhci_step = PEER_XHCI_DECODE;
    peer_trial.xhci_bar_lo = pci_read_config32(usb, 0x10);
    peer_trial.xhci_bar_hi = pci_read_config32(usb, 0x14);
    peer_trial.xhci_pci_command = pci_read_config16(usb, 4);
    if (peer_trial.xhci_bar_lo != (PEER_XHCI | 4u) || peer_trial.xhci_bar_hi ||
        !(peer_trial.xhci_pci_command & 2)) return false;
    peer_trial.xhci_step = PEER_XHCI_ALIAS;
    if (!peer_map(PEER_XHCI, false, cache)) return false;
    peer_trial.xhci_step = PEER_XHCI_CAPS;
    const uint32_t cap = peer_word(0), hcs = peer_word(4), hcc = peer_word(0x10);
    peer_trial.xhci_cap = cap;
    peer_trial.xhci_hcs = hcs;
    peer_trial.xhci_hcc = hcc;
    const unsigned operational = cap & 255u;
    if ((cap >> 16) != 0x100 || (hcs >> 24) != 15 || (hcs & 255u) != 32 ||
        hcc == UINT32_MAX || operational < 0x20 || (operational & 3)) return false;
    peer_trial.xhci_step = PEER_XHCI_LEGACY;
    unsigned offset = (hcc >> 16) * 4;
    peer_trial.xhci_ext = offset;
    /* This controller's exact capability page is separate from the base
     * registers. Keep one bounded, read-only alias at a time. */
    if (offset != PEER_XHCI_EXT_PAGE || !peer_display_held() || !peer_retire_alias() ||
        !peer_map(PEER_XHCI + PEER_XHCI_EXT_PAGE, false, cache)) return false;
    for (unsigned cap_index = 0; offset; ++cap_index) {
        peer_trial.xhci_ext = offset;
        if (cap_index == 32 || offset < PEER_XHCI_EXT_PAGE || offset - PEER_XHCI_EXT_PAGE > 4092) return false;
        const uint32_t extended = peer_word(offset - PEER_XHCI_EXT_PAGE);
        if (extended == UINT32_MAX) return false;
        if ((extended & 255u) == 1) {
            peer_trial.xhci_legacy = extended;
            if (extended & (1u << 16)) return false;
        }
        const unsigned next = (extended >> 8) & 255u;
        offset = next ? offset + 4 * next : 0;
    }
    if (!peer_trial.xhci_legacy || !peer_display_held() || !peer_retire_alias() ||
        !peer_map(PEER_XHCI, false, cache)) return false;
    peer_trial.xhci_step = PEER_XHCI_HALTED;
    peer_trial.xhci_cmd = peer_word(operational);
    peer_trial.xhci_status = peer_word(operational + 4);
    if ((peer_trial.xhci_cmd & 3) || (peer_trial.xhci_status & 0x801u) != 1 ||
        peer_trial.xhci_status == UINT32_MAX || !peer_display_held() || !peer_retire_alias()) return false;
    peer_trial.xhci_step = PEER_XHCI_PASSED;
    return true;
}

static bool peer_prepare_root(const struct x86_cache_snapshot *cache)
{
    peer_trial.table_step = PEER_TABLE_ADMIT;
    uint32_t a, b, c, features;
    __asm__ volatile("cpuid" : "=a"(a), "=b"(b), "=c"(c), "=d"(features) : "a"(1), "c"(0));
    const unsigned line = ((b >> 8) & 255u) * 8;
    if (!(features & (1u << 19)) || line != 64 || !peer_display_held() ||
        !pmm_frame_has_tag(peer_trial.original.root, PMM_FRAME_RESERVED)) return false;
    peer_trial.table_step = PEER_TABLE_FRAME;
    peer_trial.table = pmm_alloc_frame_tagged(PMM_FRAME_DMA);
    const uint64_t page = peer_trial.table, va = (uint64_t)pmm_phys_to_virt(page);
    const uint64_t root = edp_session.backing.common.cr3;
    struct vmm_alias_observation alias;
    unsigned mtrr, pat, effective;
    if (!page || page == peer_trial.original.root || !intel_scanout_trial_ram(page, 1) ||
        !pmm_frame_has_tag(page, PMM_FRAME_DMA)) return false;
    peer_trial.table_step = PEER_TABLE_ALIAS;
    if (!vmm_diagnostic_kernel_alias(root, va, page, 1, 39, &alias, NULL) || !alias.writable || alias.user ||
        !x86_cache_page(cache, page, alias.pat_index, &mtrr, &pat, &effective) || effective != 6) return false;
    const struct vmm_alias_span span = {va, page, 1};
    struct vmm_alias_inventory inventory;
    if (!vmm_diagnostic_unique_kernel_aliases(root, &span, 1, 39, peer_trial.ram.ranges,
                                               peer_trial.ram.count, &inventory, NULL)) return false;
    peer_trial.table_step = PEER_TABLE_ZERO;
    /* The deny-all root contains no requester or ordinary-memory entries. */
    const struct intel_peer_dma_layout tables = {.arena = (uint64_t *)va, .arena_physical = page, .arena_pages = 1};
    if (intel_peer_dma_build(&tables, NULL, 0) != 1) return false;
    __asm__ volatile("mfence" ::: "memory");
    for (unsigned offset = 0; offset < 4096; offset += line)
        __asm__ volatile("clflush (%0)" :: "r"(va + offset) : "memory");
    __asm__ volatile("mfence" ::: "memory");
    const volatile uint64_t *entry = (const volatile uint64_t *)va;
    for (unsigned i = 0; i < 4096 / sizeof *entry; ++i)
        if (entry[i]) return false;
    if (!peer_display_held() || !pmm_frame_has_tag(peer_trial.original.root, PMM_FRAME_RESERVED)) return false;
    peer_trial.table_step = PEER_TABLE_READY;
    return true;
}

static bool peer_frames_tagged(uint64_t first, unsigned pages, enum pmm_frame_tag tag)
{
    for (unsigned i = 0; i < pages; ++i)
        if (!pmm_frame_has_tag(first + i * PMM_FRAME_SIZE, tag)) return false;
    return true;
}

static bool peer_identity_alias(const struct x86_cache_snapshot *cache, const struct vmm_alias_span *span)
{
    struct vmm_alias_observation alias;
    const uint64_t root = edp_session.backing.common.cr3;
    if (!intel_scanout_trial_ram(span->physical, span->pages) ||
        !peer_frames_tagged(span->physical, span->pages, PMM_FRAME_DMA) ||
        !vmm_diagnostic_kernel_alias(root, span->virtual_base, span->physical, span->pages, 39, &alias, NULL) ||
        !alias.writable || alias.user) return false;
    for (unsigned i = 0; i < span->pages; ++i) {
        unsigned mtrr, pat, effective;
        if (!x86_cache_page(cache, span->physical + i * PMM_FRAME_SIZE, alias.pat_index,
                            &mtrr, &pat, &effective) || effective != 6) return false;
    }
    return true;
}

static uint64_t peer_identity_readback(const volatile uint64_t *table, unsigned pages)
{
    uint64_t hash = UINT64_C(14695981039346656037);
    for (unsigned i = 0; i < pages * (PMM_FRAME_SIZE / sizeof *table); ++i)
        hash = (hash ^ table[i]) * UINT64_C(1099511628211);
    return hash;
}

static uint64_t peer_identity_flush_digest(uint64_t va, unsigned pages)
{
    __asm__ volatile("mfence" ::: "memory");
    for (unsigned offset = 0; offset < pages * PMM_FRAME_SIZE; offset += 64)
        __asm__ volatile("clflush (%0)" :: "r"(va + offset) : "memory");
    __asm__ volatile("mfence" ::: "memory");
    return peer_identity_readback((const volatile uint64_t *)va, pages);
}

static bool peer_display_bars_match(const struct edp_adapter *a)
{
    const struct pci_device *gpu = a->backing.common.gpu;
    return result.mmio_base == 0xc0000000u &&
        pci_read_config32(gpu, 0x10) == 0xc0000004u && !pci_read_config32(gpu, 0x14) &&
        pci_read_config32(gpu, 0x18) == 0xb000000cu && !pci_read_config32(gpu, 0x1c) &&
        (pci_read_config8(gpu, 0x62) & 31u) == 1;
}

static bool peer_prepare_identity(const struct x86_cache_snapshot *cache)
{
    peer_trial.identity_step = PEER_IDENTITY_ADMIT;
    uint32_t a, b, c, features;
    __asm__ volatile("cpuid" : "=a"(a), "=b"(b), "=c"(c), "=d"(features) : "a"(1), "c"(0));
    const unsigned line = ((b >> 8) & 255u) * 8;
    if (!(features & (1u << 19)) || line != 64 || !peer_display_held() ||
        !pmm_frame_has_tag(peer_trial.original.root, PMM_FRAME_RESERVED)) return false;

    peer_trial.identity_step = PEER_IDENTITY_FRAMES;
    const uint64_t arena = pmm_alloc_frames_tagged(PEER_IDENTITY_ARENA_PAGES, PMM_FRAME_DMA);
    peer_trial.identity_arena = arena;
    if (!arena) return false;
    const unsigned private_pages = peer_private_pages();
    const uint64_t scratch = pmm_alloc_frames_tagged(private_pages, PMM_FRAME_DMA);
    peer_trial.identity_private = scratch;
    if (!scratch) return false;
    const uint64_t va = (uint64_t)pmm_phys_to_virt(arena);
    const struct vmm_alias_span spans[] = {
        {va, arena, PEER_IDENTITY_ARENA_PAGES},
        {(uint64_t)pmm_phys_to_virt(scratch), scratch, private_pages},
    };
    peer_trial.identity_step = PEER_IDENTITY_ALIASES;
    struct vmm_alias_inventory inventory;
    const uint64_t root = edp_session.backing.common.cr3;
    if (!peer_identity_alias(cache, &spans[0]) || !peer_identity_alias(cache, &spans[1]) ||
        !vmm_diagnostic_unique_kernel_aliases(root, spans, 2, 39, peer_trial.ram.ranges,
                                             peer_trial.ram.count, &inventory, NULL) ||
        !peer_display_held()) return false;

    /* edp_check_backing already verified the entire contiguous inherited
     * scanout vector, including the primary-plane fetch tail. */
    const uint64_t inherited = backing.pte[0] & ~UINT64_C(4095);
    const struct intel_peer_dma_layout layout = {
        .arena = (uint64_t *)va, .arena_physical = arena, .arena_pages = PEER_IDENTITY_ARENA_PAGES,
        .scanout_begin = inherited, .scanout_end = inherited + BDW_EDP_BACKING_PAGES * PMM_FRAME_SIZE,
    };
    const uint64_t private_end = scratch + private_pages * (uint64_t)PMM_FRAME_SIZE;
    if (private_end > 0x100000000ull ||
        (peer_trial.full_scanout && scratch < backing.stolen_end && backing.stolen_base < private_end))
        return false;
    const unsigned used = peer_trial.fenced_drain ?
        (peer_rcs.selected ? intel_peer_dma_build_air_render_identity :
         peer_graphics.live.guard_mailbox ? intel_peer_dma_build_air_mailbox_identity :
         peer_graphics.live.guard_proxy ? intel_peer_dma_build_air_proxy_identity :
         intel_peer_dma_build_air_boot_identity)(&layout, scratch, private_end) :
        peer_trial.display_bars ?
        intel_peer_dma_build_display_identity(&layout, scratch, private_end) :
        intel_peer_dma_build_identity(&layout, scratch, private_end);
    peer_trial.identity_used = used;
    if (!used || (peer_trial.shadow &&
        !peer_check_tree(layout.arena, arena, used, scratch))) return false;
    peer_trial.identity_step = PEER_IDENTITY_BUILT;
    const volatile uint64_t *table = (const volatile uint64_t *)va;
    const uint64_t digest = peer_identity_readback(table, used);
    if (!digest || peer_identity_flush_digest(va, used) != digest || !peer_display_held() ||
        !pmm_frame_has_tag(peer_trial.original.root, PMM_FRAME_RESERVED)) return false;
    peer_trial.identity_digest = digest;
    peer_trial.identity_step = PEER_IDENTITY_READBACK;
    return true;
}

static bool peer_release_identity(void)
{
    const uint64_t arena = peer_trial.identity_arena, scratch = peer_trial.identity_private;
    if (!arena) return !scratch;
    if (!peer_frames_tagged(arena, PEER_IDENTITY_ARENA_PAGES, PMM_FRAME_DMA) ||
        (scratch && !peer_frames_tagged(scratch, peer_private_pages(), PMM_FRAME_DMA))) return false;
    /* The complete scanout extent may have unproven GPU users. Do not
     * recycle it in this boot, even after the peer remapper is restored. */
    if (scratch && !peer_trial.full_scanout) pmm_free_frame(scratch);
    pmm_free_frame_range(arena, PEER_IDENTITY_ARENA_PAGES);
    peer_trial.identity_released = peer_frames_tagged(arena, PEER_IDENTITY_ARENA_PAGES, PMM_FRAME_FREE) &&
        (!scratch || peer_trial.full_scanout || pmm_frame_has_tag(scratch, PMM_FRAME_FREE));
    return peer_trial.identity_released;
}

static bool peer_pci_guard(void *ctx, const struct intel_peer_pci_hold *hold)
{
    return ctx == &peer_trial && hold == &peer_trial.pci && peer_display_held() &&
        pci_device_count() == INTEL_AIR7_2_PCI_FUNCTIONS;
}

static bool peer_pci_sample(void *ctx, unsigned index, struct intel_peer_pci_function *out)
{
    (void)ctx;
    const struct pci_device *pci = pci_device_at(index);
    if (!pci) return false;
    *out = (struct intel_peer_pci_function){pci_read_config32(pci, 0),
        ((uint16_t)pci->bus << 8) | (pci->device << 3) | pci->function,
        pci_read_config16(pci, 4), pci_read_config8(pci, 0xe)};
    return out->identity == (((uint32_t)pci->device_id << 16) | pci->vendor_id);
}

static bool peer_pci_command(void *ctx, uint16_t requester, uint16_t before, uint16_t after)
{
    const struct intel_peer_pci_hold *hold = &peer_trial.pci;
    const struct pci_device *pci = pci_device_at(hold->index);
    if (peer_trial.preflight || peer_trial.identity_live ||
        !peer_pci_guard(ctx, hold) || !pci || requester != hold->original[hold->index].requester ||
        hold->index < 2 || requester == 0x00f8 || (before ^ after) != 4 ||
        pci_read_config16(pci, 4) != before) return false;
    pci_write_config16(pci, 4, after);
    return pci_read_config16(pci, 4) == after;
}

static bool peer_remap_read(void *ctx, uint32_t offset, uint32_t *value)
{
    const bool irta = (peer_trial.identity_live || peer_trial.preflight) && (offset == 0xb8 || offset == 0xbc);
    if (ctx != &peer_trial || !peer_alias(PEER_VTD, !peer_trial.preflight) ||
        (!irta && offset != 0 && offset != 8 && offset != 12 && offset != 16 && offset != 20 &&
         offset != 28 && offset != 32 && offset != 36 && offset != 0x2c && offset != 0x34 &&
         offset != 0x64 && offset != 0x10c)) return false;
    __asm__ volatile("mfence" ::: "memory");
    *value = peer_word(offset);
    __asm__ volatile("mfence" ::: "memory");
    return *value != UINT32_MAX;
}

static bool peer_remap_write(void *ctx, uint32_t offset, uint32_t value)
{
    const uint64_t replacement = peer_trial.identity_live ? peer_trial.identity_arena : peer_trial.table;
    const bool allowed = (offset == 0x18 && (value == 0 || value == 0x40000000u || value == 0x80000000u)) ||
        (offset == 0x20 && (value == (uint32_t)peer_trial.original.root || value == (uint32_t)replacement)) ||
        (offset == 0x24 && !value) || (offset == 0x2c && value == 0xa0000000u) ||
        (offset == 0x10c && value == 0x90030000u);
    const bool owner = peer_trial.identity_live ? peer_trial.switch_step != 0 && peer_trial.remap.identity :
        peer_trial.pci.state == INTEL_PEER_PCI_HELD;
    if (peer_trial.preflight || !allowed || !owner || ctx != &peer_trial ||
        !peer_display_held() || !peer_alias(PEER_VTD, true)) return false;
    __asm__ volatile("mfence" ::: "memory");
    *(volatile uint32_t *)(PEER_DMA_VA + offset) = value;
    __asm__ volatile("mfence" ::: "memory");
    return true;
}

static bool peer_render_transition(void);

static bool peer_remap_guard(void *ctx, const struct intel_peer_dma_control *remap, bool quiescent)
{
    if (ctx != &peer_trial || remap != &peer_trial.remap || remap->identity != peer_trial.identity_live)
        return false;
    if (peer_memory.monitoring) {
        const uint64_t at = now(NULL);
        if ((peer_rcs.selected && peer_rcs.drained && !peer_render_transition()) ||
            peer_trial.switch_step != 3 || peer_graphics.live.guard_stage != 1 ||
            peer_graphics.live.cpu_guard.epoch != peer_graphics.guard_epoch ||
            !edp_span_drain.writer || !edp_span_drain.alias ||
            at < peer_memory.begin || at - edp_span_drain.begin >= EDP_SPAN_PCI_LIMIT_US ||
            at >= edp_span_drain.frame_deadline ||
            pci_read_config16(edp_session.backing.common.gpu,4) != 2) return false;
        ++peer_memory.checks;
    }
    if (remap->identity)
        return !quiescent && peer_trial.switch_step && peer_display_held() &&
            peer_trial.identity_step == PEER_IDENTITY_READBACK &&
            pmm_frame_has_tag(peer_trial.identity_arena, PMM_FRAME_DMA) &&
            pmm_frame_has_tag(peer_trial.identity_private, PMM_FRAME_DMA);
    return intel_peer_pci_check_owner(&peer_trial.pci) &&
        pmm_frame_has_tag(peer_trial.table, PMM_FRAME_DMA);
}

static bool peer_remap_sample(uint64_t expected_root, uint32_t status, struct intel_dma_sample *fresh)
{
    uint32_t pmen, faults;
    const struct intel_dma_io reads = {.ctx = &peer_trial, .read = peer_remap_read};
    return intel_dma_read_endpoint(fresh, &reads) && fresh->before == status && fresh->after == status &&
        fresh->version == peer_trial.original.version && fresh->cap == peer_trial.original.cap &&
        fresh->ecap == peer_trial.original.ecap && fresh->root == expected_root &&
        peer_remap_read(&peer_trial, 0x64, &pmen) && !pmen &&
        peer_remap_read(&peer_trial, 0x34, &faults) && !faults &&
        peer_display_held();
}

static bool peer_remap_baseline_unchanged(void)
{
    struct intel_dma_sample fresh = {0};
    return peer_remap_sample(peer_trial.original.root, PEER_DISABLED_GSTS, &fresh);
}

static bool peer_root_returned(void *ctx, const struct intel_peer_pci_hold *hold)
{
    const struct intel_peer_dma_control *remap = &peer_trial.remap;
    ++peer_trial.proof_checks;
    return peer_pci_guard(ctx, hold) && (remap->state == INTEL_PEER_DMA_RESTORED || !remap->writes) &&
        peer_remap_baseline_unchanged();
}

static bool peer_close_display(struct edp_adapter *a)
{
    return peer_retire_alias() && edp_check_backing(a, &peer_trial.after) &&
        peer_trial.after == peer_trial.before && edp_fences_preserved(a) && peer_display_held();
}

#include "intel_peer_proxy.inc"
#include "intel_peer_mailbox.inc"
#include "intel_peer_conflict.inc"

static bool peer_identity_inventory(uint64_t deadline)
{
    const struct intel_peer_pci_io observe = {.context = &peer_trial, .guard = peer_pci_guard,
        .read = peer_pci_sample, .now = now};
    struct intel_peer_pci_function current[INTEL_AIR7_2_PCI_FUNCTIONS];
    uint32_t bus_masters;
    if (!peer_mailbox_route() || !peer_proxy_endpoint() || !intel_peer_pci_observe(&peer_trial.pci, observe, pci_device_count(), deadline, &bus_masters, current) ||
        (peer_trial.display_bars && !peer_display_bars_match(&edp_session)))
        return false;
    if (peer_trial.display_bars && now(NULL) >= deadline) return false;
    for (unsigned i = 0; i < INTEL_AIR7_2_PCI_FUNCTIONS; ++i) {
        struct intel_peer_pci_function *original = &peer_trial.inventory[i];
        if (!peer_trial.inventory_checks) *original = current[i];
        else if (current[i].identity != original->identity || current[i].requester != original->requester ||
                 current[i].command != original->command || current[i].header != original->header) return false;
    }
    peer_trial.preflight_bus_masters = bus_masters;
    peer_trial.inventory_stable = true;
    ++peer_trial.inventory_checks;
    return true;
}

static bool peer_identity_irta(uint64_t *value)
{
    uint32_t lo, hi, repeat;
    if (!peer_remap_read(&peer_trial, 0xbc, &hi) || !peer_remap_read(&peer_trial, 0xb8, &lo) ||
        !peer_remap_read(&peer_trial, 0xbc, &repeat) || hi != repeat) return false;
    *value = (uint64_t)hi << 32 | lo;
    return true;
}

static bool peer_sample_kernel_graphics(struct edp_adapter *a, struct air_efi_peer_graphics *sample)
{
    const struct pci_device *gpu = a->backing.common.gpu;
    if (!peer_display_held() || !peer_display_bars_match(a)) return false;
    const uint16_t command = pci_read_config16(gpu, 4);
    if (command == UINT16_MAX) return false;
    sample->command = command;
    if (command & 2) {
        const unsigned regs[] = {INTEL_GT_REQUEST, INTEL_GT_ACK};
        for (unsigned i = 0; i < sizeof(regs) / sizeof(regs[0]); ++i) {
            const uint32_t page = regs[i] & ~4095u;
            const uint64_t phys = result.mmio_base + page;
            const struct vmm_alias_span span = {EDP_VA + 4096ull * a->mapped, phys, 1};
            if (!intel_cache_probe_wake_uc_page(phys, page) || !edp_install_mmio(a, page, false) ||
                !vmm_diagnostic_readonly_register_aliases(a->backing.common.cr3, &span, 1, 39,
                    peer_trial.ram.ranges, peer_trial.ram.count))
                return false;
        }
        uint32_t request, ack, request_again, ack_again;
        if (edp_read(a, INTEL_GT_REQUEST, &request) && edp_read(a, INTEL_GT_ACK, &ack) &&
            edp_read(a, INTEL_GT_REQUEST, &request_again) && edp_read(a, INTEL_GT_ACK, &ack_again) &&
            request == request_again && ack == ack_again && request != UINT32_MAX && ack != UINT32_MAX) {
            sample->request = request;
            sample->ack = ack;
            sample->mmio = 1;
        }
    }
    return pci_read_config16(gpu, 4) == command && peer_display_bars_match(a) && peer_display_held();
}

static void peer_match_efi_preparation(struct edp_adapter *a)
{
    const struct limine_efi_system_table_response *system = air_peer_efi_request.response;
    const struct limine_hhdm_response *direct = hhdm_request.response;
    if (!system || system->revision || !direct) return;
    const struct air_efi_peer_prepared *record = air_efi_peer_find(system->address, direct->offset, memmap_request.response);
    if (!record) return;
    peer_trial.efi_root = record->root;
    peer_trial.efi_digest = record->digest;
    peer_trial.efi_previous_status = record->previous.status;
    peer_trial.efi_previous_irta = record->previous.irta;
    peer_trial.efi_prepared = peer_identity_irta(&peer_trial.efi_kernel_irta) &&
        air_efi_peer_matches_disabled(&record->previous, peer_trial.original.before, peer_trial.original.root,
                                      peer_trial.efi_kernel_irta) &&
        record->original_backing == (backing.pte[0] & ~UINT64_C(4095)) &&
        peer_frames_tagged(record->root, record->reserved, PMM_FRAME_RESERVED) &&
        peer_remap_baseline_unchanged() && peer_display_held();
    if (!peer_trial.efi_prepared) return;
    peer_trial.efi_lifetime = air_efi_peer_lifetime_find(record, memmap_request.response, &peer_trial.lifetime);
    if (peer_trial.efi_lifetime)
        peer_trial.efi_clone = air_efi_peer_clone_find(record, direct->offset, memmap_request.response,
                                                      &peer_trial.lifetime, &peer_trial.clone);
    peer_trial.efi_graphics_backing = record->original_backing;
    const struct air_efi_peer_graphics *sample = air_efi_peer_graphics_find(record);
    if (sample) {
        peer_trial.efi_graphics = *sample;
        peer_trial.graphics_samples |= 1;
    }
    struct air_efi_peer_graphics kernel = {0};
    if (peer_sample_kernel_graphics(a, &kernel)) {
        peer_trial.kernel_graphics = kernel;
        peer_trial.graphics_samples |= 2;
    }
}

static bool peer_identity_memory(void)
{
    const uint64_t arena = peer_trial.identity_arena, scratch = peer_trial.identity_private;
    return peer_display_held() && dma_table_current() &&
        peer_frames_tagged(arena, PEER_IDENTITY_ARENA_PAGES, PMM_FRAME_DMA) &&
        peer_frames_tagged(scratch, peer_private_pages(), PMM_FRAME_DMA) &&
        peer_identity_flush_digest((uint64_t)pmm_phys_to_virt(arena), peer_trial.identity_used) ==
            peer_trial.identity_digest;
}

static bool peer_scanout_clock(void)
{
    struct edp_dark_census *scan = &peer_trial.scanout;
    const uint64_t at = now(NULL);
    if (at < scan->end || at > peer_trial.scanout_limit) return false;
    scan->end = at;
    return true;
}

static bool peer_active_root_held(void)
{
    const uint64_t root = peer_trial.identity_arena;
    const uint64_t at = now(NULL);
    uint64_t irta;
    uint32_t status, lo, hi, faults;
    return (!peer_trial.fenced_drain || scanout_boot_gate_held(&peer_graphics, peer_graphics.boot_gate)) &&
        peer_trial.remap.state == INTEL_PEER_DMA_ACTIVE &&
        at >= peer_trial.remap.last && at <= peer_trial.remap.deadline && peer_display_held() &&
        peer_remap_read(&peer_trial, 0x1c, &status) && status == PEER_ACTIVE_GSTS &&
        peer_remap_read(&peer_trial, 0x20, &lo) && lo == (uint32_t)root &&
        peer_remap_read(&peer_trial, 0x24, &hi) && hi == (uint32_t)(root >> 32) &&
        peer_remap_read(&peer_trial, 0x34, &faults) && !faults &&
        peer_identity_irta(&irta) && irta == peer_trial.identity_irta[0] &&
        peer_remap_read(&peer_trial, 0x1c, &status) && status == PEER_ACTIVE_GSTS;
}

static const struct scanout_space_range peer_fresh_range = {PEER_UPPER_FIRST, BDW_EDP_BACKING_PAGES};

static bool peer_upper_reserved(void)
{
    return scanout_interval_held(&peer_trial.fresh_loan, result.mmio_base, 0xb0000000u,
        EDP_CENSUS_END * 4096ull, 0x2200000u, peer_fresh_range);
}

static bool peer_fresh_loan_held(void)
{
    return peer_upper_reserved() && (!peer_rcs.selected || peer_rcs_held());
}

static bool peer_fresh_close(void)
{
    if (!peer_trial.fresh_loan.serial) return !peer_rcs.serial;
    if (!peer_display_held() || !peer_upper_reserved()) return false;
    if (peer_rcs.selected && peer_rcs.serial && !peer_rcs_release()) return false;
    scanout_interval_release(&peer_trial.fresh_loan);
    peer_trial.fresh_returned = !peer_upper_reserved();
    return peer_trial.fresh_returned;
}

static bool peer_scanout_held(void *context)
{
    return peer_scanout_clock() && peer_active_root_held() &&
        edp_live_census_owner(context, peer_trial.scanout.command) &&
        (!peer_trial.display_bars || peer_display_bars_match(context)) &&
        (!peer_trial.fresh_range || peer_fresh_loan_held()) &&
        peer_scanout_clock();
}

#include "intel_peer_fenced.inc"
#include "intel_peer_route.inc"
#include "intel_peer_plan.inc"

static bool peer_scanout_read(void *context, uint32_t index, uint64_t *pte)
{
    if (!(index & 31u) && !peer_scanout_clock()) return false;
    if (!edp_lower_census_read(context, &peer_trial.scanout, index, pte)) return false;
    if (peer_route.selected && !peer_route_match(0,index,*pte)) return false;
    if (peer_rcs.selected && !peer_rcs_capture(index,*pte)) return false;
    if (index < BDW_EDP_BACKING_PAGES && *pte != backing.pte[0] + index * 4096ull) return false;
    if (peer_trial.fresh_range && index >= PEER_UPPER_FIRST && index - PEER_UPPER_FIRST < BDW_EDP_BACKING_PAGES) {
        if (*pte != backing.pte[0]) return false;
        if (peer_plan.selected) {
            unsigned offset = index - PEER_UPPER_FIRST;
            if (offset != peer_trial.fresh_matches || offset >= BDW_PRIVATE_PAGES) return false;
            peer_plan.original[offset] = *pte;
        }
        ++peer_trial.fresh_matches;
    }
    peer_trial.scanout_hash = (peer_trial.scanout_hash ^ *pte) * 1099511628211ull;
    if (peer_trial.tiled.pages) intel_bdw_ggtt_observe_span(&peer_trial.tiled, index, *pte);
    return true;
}

static bool peer_scanout_front(struct edp_adapter *a)
{
    uint64_t hash;
    return edp_pinned_translations(a, &hash) && hash == peer_trial.before &&
        edp_live_census_owner(a, peer_trial.scanout.command);
}

static bool peer_tiled_fence_preserved(struct edp_adapter *a)
{
    for (unsigned i = 1; i < INTEL_BACKING_FENCES; ++i)
        if (backing.sample[1].fence[i] & 1) return false;
    return edp_fences_preserved(a);
}

static bool peer_upper_held(struct edp_adapter *, uint16_t);
static void peer_bar_fence(void)
{
    __asm__ volatile("mfence" ::: "memory");
}

static bool peer_bar_protected(void)
{
    uint64_t cr0, flags;
    __asm__ volatile("mov %%cr0,%0; pushfq; popq %1" : "=r"(cr0), "=r"(flags) :: "memory");
    return (cr0 & (1ull << 16)) && !(flags & 512);
}
#include "intel_peer_bar.inc"

static bool peer_scanout_sweep(struct edp_adapter *a, uint64_t deadline)
{
    struct edp_dark_census *scan = &peer_trial.scanout;
    scan->begin = scan->end = now(NULL);
    peer_trial.scanout_limit = deadline - PEER_SCANOUT_RESTORE_US -
        (peer_trial.upper_drain ? EDP_SPAN_PCI_LIMIT_US : 0);
    if (!scan->begin || !peer_scanout_held(a) || (peer_route.selected && !peer_route_decode(a)) ||
        (peer_bar.selected && !peer_bar_check(a, 0)) ||
        !edp_read(a, 0x70040, &peer_trial.scanout_frame[0])) return false;
    peer_trial.scanout_hash = 14695981039346656037ull;
    const bool fresh = peer_trial.fresh_range;
    if (fresh && peer_tiled_fence_preserved(a) && peer_scanout_held(a)) {
        peer_trial.tiled = (struct intel_bdw_ggtt_span){
            .physical = (backing.pte[0] & ~4095ull) + BDW_EDP_FENCED_BASE,
            .first = BDW_EDP_FENCED_SLOT, .pages = BDW_EDP_BACKING_PAGES,
        };
    }
    if (a->map_fault || a->backing.mapped) return false;
    const unsigned slots = fresh ? EDP_GPU_GGTT_BYTES / sizeof(uint64_t) : EDP_CENSUS_END;
    const bool clear = fresh ? intel_bdw_ggtt_table_clear(EDP_GPU_GGTT_BYTES, peer_trial.identity_private,
        peer_private_pages(), a, peer_scanout_held, peer_scanout_read) :
        intel_bdw_ggtt_aperture_clear(EDP_CENSUS_END * 4096ull, peer_trial.identity_private,
            peer_private_pages(), a, peer_scanout_held, peer_scanout_read);
    if (!edp_lower_census_retire(a, scan)) return false;
    const uint32_t first = peer_trial.scanout_frame[0];
    uint32_t *last = &peer_trial.scanout_frame[1];
    scan->complete = clear && scan->entries == slots &&
        scan->maps == slots / 512 && scan->retired == scan->maps &&
        (!fresh || peer_trial.fresh_matches == BDW_EDP_BACKING_PAGES) &&
        peer_scanout_held(a) && edp_read(a, 0x70040, last) &&
        *last - first >= 1 && *last - first <= (fresh ? 240u : 6u) && peer_scanout_clock() && scan->end > scan->begin;
    if (scan->complete && peer_trial.tiled.pages) {
        const bool preserved = peer_scanout_front(a);
        scan->complete = !a->map_fault && !a->backing.mapped && peer_scanout_held(a);
        peer_trial.tiled_verified = preserved && scan->complete;
    }
    return scan->complete;
}

static const struct scanout_space_range peer_graphics_range = {EDP_SCANOUT_FIRST, EDP_SCANOUT_PAGES};


static bool peer_cold_prepare(struct edp_adapter *a)
{
    const uint32_t pages[] = {0xa000, 0x138000, PEER_UPPER_PTE & ~4095u,
        0x808000, 0x809000, 0x80a000, 0x80b000, 0x100000, 0x71000, 0x72000, 0xffe000, 0xfff000, PEER_RENDER_PTE};
    _Static_assert(17 + sizeof(pages)/sizeof(pages[0]) + 2 <=
        sizeof(a->mmio_pages)/sizeof(a->mmio_pages[0]), "Air closing proxy capacity");
    const unsigned count = peer_memory.selected ? sizeof(pages) / sizeof(pages[0]) - !peer_rcs.selected :
        peer_graphics.live.guard_alternate ? 10 :
        peer_trial.fenced_drain ? 8 : 3;
    const uint64_t root = a->backing.common.cr3;
    struct x86_cache_snapshot cache;
    unsigned mtrr, pat, effective;
    if (!intel_cache_probe_context(&cache)) return false;
    for (unsigned i = 0; i < count; ++i) {
        const uint64_t pa = result.mmio_base + pages[i];
        const uint64_t va = EDP_VA + 4096ull * a->mapped;
        const struct vmm_alias_span span = {va, pa, 1};
        if ((i < 2 && !intel_cache_probe_wake_uc_page(pa, pages[i])) ||
            !x86_cache_page(&cache, pa, 2, &mtrr, &pat, &effective) || mtrr || effective ||
            !edp_install_mmio(a, pages[i], false) ||
            !vmm_diagnostic_readonly_register_aliases(root, &span, 1, 39,
                peer_trial.ram.ranges, peer_trial.ram.count))
            return false;
        if (peer_graphics.live.guard_alternate && pages[i] >= 0x808000 && pages[i] <= 0x80b000) {
            if (!vmm_reserved_guard_hold_readonly_registers(&peer_graphics.live.cpu_guard,root,&span,1))
                return false;
            ++peer_graphics.pinned_ptes;
        } else if (pages[i] == PEER_RENDER_PTE) {
            if (!peer_rcs_held() || peer_rcs.table_pinned ||
                !vmm_reserved_guard_hold_readonly_registers(&peer_graphics.live.cpu_guard,root,&span,1))
                return false;
            peer_rcs.table_pinned=true;
        } else if (peer_memory.selected && pages[i] >= 0xffd000) {
            if (!vmm_reserved_guard_hold_readonly_registers(&peer_graphics.live.cpu_guard,root,&span,1))
                return false;
            ++peer_memory.pins;
        }
    }
    return true;
}

static bool peer_reopened_owner(struct edp_adapter *a);
#include "intel_peer_surface.inc"
#include "intel_peer_memory.inc"
#include <srvros/intel_bdw_frame_owner.h>

static bool peer_owner_selected;
static struct bdw_frame_owner peer_owner;
static bool peer_owner_run(struct edp_adapter *);

#include "intel_peer_order.inc"

static bool peer_cold_observe(struct edp_adapter *a, unsigned phase)
{
    const uint16_t held = edp_span_drain.held_command;
    if (phase >= 3 || phase != peer_graphics.cold_samples || !edp_span_pci_owner(&edp_span_drain, held))
        return false;
    struct peer_cold_sample sample = {.begin = now(NULL)};
    uint32_t high, low, again;
    if (!sample.begin || (peer_plan.selected && !peer_plan_sample(phase + 1)) ||
        (peer_route.selected && !peer_route_decode(a)) || !peer_surface_readers(a, held) ||
        (peer_trial.fenced_drain && !peer_fenced_sample(a, held)) ||
        (peer_bar.selected && !peer_bar_post(a, held, phase)) ||
        (peer_memory.selected && !peer_upper_sample(a, held, phase)) || !peer_surface_readers(a, held) ||
        !edp_read(a, INTEL_GT_REQUEST, &sample.request[0]) ||
        !edp_read(a, INTEL_GT_ACK, &sample.ack[0]) || !edp_read(a, 0x138060, &sample.core[0]) ||
        !edp_read(a, 0x138108, &sample.residency) ||
        !edp_read(a, PEER_UPPER_PTE + 4, &high) || !edp_read(a, PEER_UPPER_PTE, &low) ||
        !edp_read(a, PEER_UPPER_PTE + 4, &again) || high != again ||
        !edp_read(a, 0x138060, &sample.core[1]) || !edp_read(a, INTEL_GT_REQUEST, &sample.request[1]) ||
        !edp_read(a, INTEL_GT_ACK, &sample.ack[1]) || !edp_span_pci_owner(&edp_span_drain, held))
        return false;
    sample.pte = (uint64_t)high << 32 | low;
    sample.end = now(NULL);
    if (sample.end <= sample.begin || sample.end >= peer_trial.remap.deadline ||
        sample.request[0] == UINT32_MAX || sample.request[1] == UINT32_MAX ||
        sample.ack[0] == UINT32_MAX || sample.ack[1] == UINT32_MAX || sample.core[0] == UINT32_MAX ||
        sample.core[1] == UINT32_MAX || sample.residency == UINT32_MAX || sample.pte != backing.pte[0])
        return false;
    peer_graphics.cold[peer_graphics.cold_samples++] = sample;
    if (!phase && !peer_order_sample(0, held)) return false;
    if (phase == 2 && peer_owner_selected) return peer_owner_run(a) && peer_order_sample(1, held);
    return !peer_memory.selected || phase || peer_memory_drain(a, held);
}

#include "intel_peer_split.inc"

static bool peer_graphics_prepare(struct edp_adapter *a)
{
    struct edp_live_census *live = &peer_graphics.live;
    live->single_span = true;
    live->survey.begin = live->survey.end = now(NULL);
    live->survey.command = peer_trial.scanout.command;
    const uint64_t mmio = result.mmio_base, aperture = 0xb0000000u;
    const uint64_t bytes = EDP_CENSUS_END * 4096ull, fence = 0x2200000u;
    if (!live->survey.begin || !edp_live_geometry(a, live) ||
        !scanout_interval_protect_boot_framebuffer(mmio, aperture, bytes, fence) ||
        !scanout_interval_claim(&peer_graphics.loan, mmio, aperture, bytes, fence, peer_graphics_range))
        return false;
    peer_graphics.claimed = true;
    if (peer_memory.selected && a->mapped + 12 + peer_rcs.selected + 2 > sizeof(a->mmio_pages)/sizeof(a->mmio_pages[0]))
        return false;
    if (live->guard_mailbox) {
        peer_mailbox.nvs = peer_mailbox_nvs();
        if (!peer_mailbox_route()) return false;
    }
    if (!peer_proxy_observe(a, 0)) return false;
    if (peer_split.selected) return peer_split_run(a);
    return true;
}

static bool peer_graphics_admit(struct edp_adapter *a)
{
    struct edp_live_census *live = &peer_graphics.live;
    unsigned failure;
    if (peer_trial.fenced_drain) {
        if (peer_graphics.boot_gate) return false;
        peer_graphics.boot_gate = scanout_boot_gate_enter(&peer_graphics, result.mmio_base,
            0xb0000000, EDP_CENSUS_END * 4096ull, BDW_EDP_FENCE_END);
        if (!peer_graphics.boot_gate) return false;
    }
    if (!edp_live_guard_step(a, live)) {
        peer_conflict_scan(a, 0);
        return false;
    }
    if (live->guard_alternate) peer_graphics.guard_epoch = live->cpu_guard.epoch;
    return edp_span_reread(a, live, &peer_graphics.admitted) &&
        peer_graphics.admitted == EDP_SCANOUT_PAGES &&
        edp_requester_sample(a, live, &peer_graphics.requester, &failure) &&
        (!live->guard_mailbox || (peer_graphics.requester.asls == AIR_OPREGION_ASLS &&
         peer_graphics.requester.swsci == 0x8000 && peer_mailbox_route()));
}

static bool peer_graphics_root_held(void)
{
    return peer_mailbox_route() && peer_proxy_endpoint() && (!peer_trial.display_bars || peer_display_bars_match(&edp_session)) &&
        (!peer_trial.upper_drain || peer_fresh_loan_held()) && peer_active_root_held();
}

static bool peer_reopened_owner(struct edp_adapter *a)
{
    return peer_trial.scanout.command == 7 && peer_graphics_root_held() &&
        edp_live_census_owner(a, 7) && edp_requester_ports_held(a, &peer_graphics.live) &&
        now(NULL) < peer_trial.scanout_limit;
}

static bool peer_graphics_run(struct edp_adapter *a, uint64_t deadline)
{
    struct edp_live_census *live = &peer_graphics.live;
    /* The full census uses its own temporary alias for the upper PTE page.
     * Open the held-sample aliases only after that walk has retired them. */
    if (peer_trial.upper_drain && (!peer_graphics_root_held() || !peer_cold_prepare(a))) return false;
    if (peer_trial.fenced_drain && (!peer_fenced_geometry(a) || !peer_graphics_root_held())) return false;
    if (!edp_span_drain_run(a, live, &peer_graphics.loan, &peer_graphics.requester,
                           peer_graphics_root_held, peer_trial.cold_observation ? peer_cold_observe : NULL,
                           deadline - PEER_SCANOUT_RESTORE_US, peer_trial.close_io))
        return false;
    return peer_graphics_root_held() && edp_span_reread(a, live, &peer_graphics.verified) &&
        peer_graphics.verified == EDP_SCANOUT_PAGES && peer_graphics_root_held() &&
        (!peer_route.selected || (peer_surface_reopened(a) && peer_route_close(a) &&
                                  peer_surface_reopened(a)));
}

static bool peer_graphics_close(struct edp_adapter *a)
{
    struct edp_live_census *live = &peer_graphics.live;
    if (!peer_graphics.claimed || peer_graphics.returned) return true;
    if ((peer_graphics.boot_gate && !scanout_boot_gate_held(&peer_graphics, peer_graphics.boot_gate)) ||
        !peer_display_held() || a->backing.mapped || edp_span_drain.retained ||
        (live->guard_stage == 1 && !edp_live_guard_step(a, live)) ||
        (live->guard_stage == 2 && !edp_live_guard_step(a, live))) return false;
    scanout_interval_release(&peer_graphics.loan);
    peer_graphics.returned = !scanout_interval_held(&peer_graphics.loan, result.mmio_base, 0xb0000000u,
        EDP_CENSUS_END * 4096ull, 0x2200000u, peer_graphics_range);
    if (peer_graphics.returned && peer_graphics.boot_gate) {
        if (!scanout_boot_gate_leave(&peer_graphics, peer_graphics.boot_gate)) return false;
        peer_graphics.boot_gate = 0;
    }
    return peer_graphics.returned;
}

#include "intel_peer_frame.inc"
#include "intel_peer_owner.inc"

static void peer_switch_identity(struct edp_adapter *a, struct intel_peer_dma_control_io remap)
{
    const uint64_t budget = peer_trial.fresh_range ?
        EDP_LIVE_CENSUS_US + PEER_SCANOUT_RESTORE_US + (peer_trial.upper_drain ? EDP_SPAN_PCI_LIMIT_US : 0) :
        PEER_DEADLINE_US;
    peer_trial.start = now(NULL);
    if (!peer_trial.start || peer_trial.start > UINT64_MAX - budget) return;
    const uint64_t deadline = peer_trial.start + budget;
    if (!peer_identity_inventory(deadline) || !peer_identity_irta(&peer_trial.identity_irta[0]) ||
        !peer_identity_memory() || !peer_remap_baseline_unchanged()) return;
    if (peer_trial.shadow && !peer_check_tree(
            pmm_phys_to_virt(peer_trial.identity_arena), peer_trial.identity_arena,
            peer_trial.identity_used, peer_trial.identity_private)) return;
    peer_trial.switch_step = 1;

    peer_trial.stage = PEER_TRANSLATION;
    peer_trial.active = intel_peer_dma_enable_identity(&peer_trial.remap, remap, peer_trial.original.root,
                                                       peer_trial.identity_arena, deadline);
    if (!peer_trial.active) return;
    peer_trial.switch_step = 2;
    struct intel_dma_sample live = {0};
    if (!peer_remap_sample(peer_trial.identity_arena, PEER_ACTIVE_GSTS, &live)) return;
    peer_trial.identity_active_root = live.root;
    peer_trial.identity_active_status = live.after;
    if (!peer_identity_irta(&peer_trial.identity_irta[1]) ||
        peer_trial.identity_irta[1] != peer_trial.identity_irta[0] || !peer_identity_inventory(deadline) ||
        !peer_identity_memory() || !intel_peer_dma_active(&peer_trial.remap, deadline)) return;
    peer_trial.switch_step = 3;

    const bool scanout_ok = !peer_trial.full_scanout || (peer_scanout_sweep(a, deadline) &&
        (!peer_plan.selected || peer_plan_sample(0)) &&
        (!peer_trial.shadow || peer_shadow_tree(a, 0)) &&
        (!peer_trial.private_frame || peer_owner_selected || peer_frame_run(a)) &&
        (!peer_trial.shadow || peer_shadow_tree(a, 1)));
    const bool graphics_ok = !peer_trial.graphics_drain || (scanout_ok && peer_graphics_run(a, deadline) &&
        (!peer_plan.selected || (peer_owner_selected ? peer_owner.phase == BDW_FRAME_RETURNED :
            (peer_plan_sample(4) && peer_plan_run(a,peer_trial.identity_private,peer_shadow_held)))) &&
        (!peer_trial.shadow || peer_shadow_verify(a)) &&
        (!peer_plan.selected || (peer_plan_sample(5) && peer_shadow_held(a))) &&
        (!peer_bar.selected || (peer_bar.reads == 3 && peer_bar_check(a, 1))));
    uint64_t irta;
    if (peer_trial.full_scanout &&
        (a->map_fault || trial_mapping_fault || a->backing.mapped || edp_span_drain.retained ||
         !peer_identity_memory() || !peer_remap_sample(peer_trial.identity_arena, PEER_ACTIVE_GSTS, &live) ||
         !peer_identity_irta(&irta) || irta != peer_trial.identity_irta[0]))
        return;
    peer_trial.stage = PEER_RETURN;
    if (peer_trial.display_bars && peer_trial.graphics_drain) {
        if (!peer_graphics_root_held() || (edp_span_drain.iobar &&
            pci_read_config32(a->backing.common.gpu,0x20) != edp_span_drain.iobar)) return;
        const uint64_t at = now(NULL);
        if (at <= peer_trial.start || at < edp_span_drain.end || at < peer_trial.scanout.end || at >= deadline)
            return;
        peer_trial.restore_begin = at;
    }
    if (!intel_peer_dma_restore(&peer_trial.remap, deadline)) return;
    peer_trial.switch_step = 4;
    peer_trial.stage = PEER_FINAL_DISPLAY;
    if (!peer_remap_baseline_unchanged() || !peer_identity_irta(&peer_trial.identity_irta[2]) ||
        peer_trial.identity_irta[2] != peer_trial.identity_irta[0] || !peer_identity_inventory(deadline) ||
        !peer_identity_memory() || (peer_trial.full_scanout && !peer_scanout_front(a)) ||
        !peer_close_display(a)) {
        peer_trial.retained = true;
        return;
    }
    peer_trial.finish = now(NULL);
    if (peer_trial.finish <= peer_trial.start || peer_trial.finish > deadline) {
        peer_trial.retained = true;
        return;
    }
    peer_trial.switch_step = 5;
    if (scanout_ok && graphics_ok) peer_trial.stage = PEER_IDENTITY_COMPLETE;
}

#include "intel_peer_isolate.inc"

static bool peer_scanout_prepare(struct edp_adapter *a)
{
    struct edp_live_census geometry = {0};
    a->platform = true;
    peer_trial.scanout.command = pci_read_config32(a->backing.common.gpu, 4);
    return edp_live_geometry(a, &geometry) &&
        (!peer_trial.display_bars || peer_display_bars_match(a)) && edp_map_all(a) &&
        (!peer_trial.cold_observation || peer_trial.upper_drain || peer_cold_prepare(a)) &&
        peer_scanout_front(a) && (!peer_trial.fresh_range ||
        (scanout_interval_protect_boot_framebuffer(result.mmio_base, 0xb0000000u,
             EDP_CENSUS_END * 4096ull, 0x2200000u) &&
         scanout_interval_claim_gpu_only(&peer_trial.fresh_loan, result.mmio_base, 0xb0000000u,
             EDP_CENSUS_END * 4096ull, 0x2200000u, EDP_GPU_GGTT_BYTES, peer_fresh_range) &&
         (!peer_rcs.selected || peer_rcs_claim(&peer_trial.fresh_loan,peer_plan.original))));
}

static void peer_exercise(void)
{
    struct x86_cache_snapshot cache;
    struct edp_adapter *a = &edp_session;
    const struct intel_dma_io reads = {.ctx = &peer_trial, .read = peer_remap_read};
    /* This boot owner has no separate exclusion for the fixed LPC requester. */
    const struct intel_peer_pci_io pci = {.context = &peer_trial, .guard = peer_pci_guard,
        .read = peer_pci_sample, .command = peer_pci_command, .restored = peer_root_returned,
        .now = now};
    const struct intel_peer_dma_control_io remap = {&peer_trial, peer_remap_guard, peer_remap_read,
        peer_remap_write, now};
    peer_trial.stage = PEER_DISPLAY;
    if (!peer_display_held() || !edp_check_backing(a, &peer_trial.before) || !edp_fences_preserved(a) ||
        !intel_cache_probe_context(&cache) || cache.cpu.physical_bits != 39 ||
        !intel_alias_ram_prepare(&peer_trial.ram, memmap_request.response)) return;
    peer_trial.stage = PEER_XHCI_IDLE;
    if (!peer_xhci_idle(&cache)) return;
    peer_trial.stage = PEER_REMAP_BASELINE;
    if (peer_trial.close_io) {
        peer_pch_observe(0, &cache);
        if (peer_trial.retained) return;
    }
    if (!dma_table_current() || !dma_resource_at(PEER_VTD) || !peer_map(PEER_VTD, !peer_trial.preflight, &cache) ||
        !intel_dma_read_endpoint(&peer_trial.original, &reads) ||
        peer_trial.original.version != 0x10 || peer_trial.original.cap != 0x00d2008c20660462ull ||
        peer_trial.original.ecap != 0x00f010da || peer_word(0x64) || peer_word(0x34) ||
        peer_trial.original.before != PEER_DISABLED_GSTS || peer_trial.original.after != peer_trial.original.before ||
        !peer_trial.original.root || (peer_trial.original.root & 4095) || peer_trial.original.root >= 0x100000000ull) return;
    if (peer_trial.preflight && !peer_split.selected) {
        peer_match_efi_preparation(a);
        const struct intel_peer_pci_io observe = {.context = &peer_trial, .guard = peer_pci_guard,
            .read = peer_pci_sample, .now = now};
        const uint64_t start = now(NULL);
        if (start && start <= UINT64_MAX - PEER_DEADLINE_US)
            peer_trial.inventory_stable = intel_peer_pci_observe(&peer_trial.pci, observe, pci_device_count(),
                start + PEER_DEADLINE_US, &peer_trial.preflight_bus_masters, NULL);
        if (peer_trial.inventory_stable && peer_prepare_identity(&cache) &&
            dma_table_current() && peer_remap_baseline_unchanged() && peer_close_display(a))
            peer_trial.stage = PEER_IDENTITY_PREFLIGHT_COMPLETE;
        return;
    }
    peer_trial.stage = PEER_ROOT;
    if (peer_split.selected) {
        if (!peer_prepare_identity(&cache) || !peer_scanout_prepare(a) || !peer_graphics_prepare(a) ||
            !peer_graphics_close(a) || !peer_proxy_observe(a,1) || !peer_close_display(a)) return;
        peer_pch_observe(1,&cache);
        if (!peer_trial.retained) peer_split.passed = peer_mailbox.stable = peer_mailbox_close();
        return;
    }
    if (peer_trial.identity_live) {
        if (peer_prepare_identity(&cache) && (!peer_trial.full_scanout || peer_scanout_prepare(a)) &&
            (!peer_trial.graphics_drain || peer_graphics_prepare(a))) {
            if (peer_split.isolate) peer_isolate_run(a, remap);
            else if (!peer_trial.graphics_drain || peer_graphics_admit(a)) peer_switch_identity(a, remap);
        }
        if (peer_graphics.live.guard_proxy && peer_trial.stage == PEER_IDENTITY_COMPLETE && !peer_trial.retained) {
            if (!peer_graphics_close(a)) { peer_trial.retained = true; return; }
            if (!peer_proxy_observe(a, 1)) { peer_trial.stage = PEER_FINAL_DISPLAY; return; }
        }
        if (peer_trial.close_io && peer_trial.pch[0].end && peer_trial.stage == PEER_IDENTITY_COMPLETE &&
            !peer_trial.retained)
            peer_pch_observe(1, &cache);
        if (peer_graphics.live.guard_mailbox && peer_trial.stage == PEER_IDENTITY_COMPLETE && !peer_trial.retained) {
            peer_mailbox.stable = peer_mailbox_close();
            if (!peer_mailbox.stable) peer_trial.stage = PEER_FINAL_DISPLAY;
        }
        return;
    }
    if (!peer_prepare_root(&cache)) return;

    peer_trial.start = now(NULL);
    if (!peer_trial.start || peer_trial.start > UINT64_MAX - PEER_DEADLINE_US) return;
    const uint64_t deadline = peer_trial.start + PEER_DEADLINE_US;
    peer_trial.stage = PEER_PCI_HOLD;
    if (!intel_peer_pci_acquire(&peer_trial.pci, pci, pci_device_count(), deadline)) {
        (void)intel_peer_pci_recover_acquire(&peer_trial.pci);
        if ((peer_trial.pci.state == INTEL_PEER_PCI_RESTORED || peer_trial.pci.lpc_exclusion_missing) &&
            !peer_close_display(a))
            peer_trial.retained = true;
        return;
    }

    peer_trial.stage = PEER_TRANSLATION;
    peer_trial.active = intel_peer_dma_enable(&peer_trial.remap, remap, peer_trial.original.root,
                                             peer_trial.table, deadline);
    if (peer_trial.active) {
        if (!intel_peer_pci_check(&peer_trial.pci) || !intel_peer_dma_active(&peer_trial.remap, deadline)) return;
        peer_trial.stage = PEER_RETURN;
        if (!intel_peer_dma_restore(&peer_trial.remap, deadline)) return;
    } else if (peer_trial.remap.writes) return;
    if (!intel_peer_pci_release(&peer_trial.pci)) return;
    peer_trial.stage = PEER_FINAL_DISPLAY;
    peer_trial.finish = now(NULL);
    if (peer_trial.active && peer_trial.finish >= peer_trial.start && peer_trial.finish <= deadline &&
        peer_close_display(a)) peer_trial.stage = PEER_COMPLETE;
    else if (peer_trial.active) peer_trial.retained = true;
}

int intel_peer_dma_probe_boot(enum intel_peer_dma_boot_mode mode)
{
    struct edp_adapter *a = &edp_session;
    if (peer_trial.stage) return -1;
    peer_trial.stage = PEER_START;
    const bool preflight = mode == INTEL_PEER_BOOT_PREFLIGHT;
    peer_rcs.selected = mode == INTEL_PEER_BOOT_RCS;
    peer_order.selected = peer_rcs.selected || mode == INTEL_PEER_BOOT_ORDER || mode == INTEL_PEER_BOOT_COLOR;
    peer_mask.selected = mode == INTEL_PEER_BOOT_MASK || peer_order.selected;
    peer_signals.selected = mode == INTEL_PEER_BOOT_SIGNALS || peer_mask.selected;
    peer_trace_selected = mode == INTEL_PEER_BOOT_TRACE || peer_signals.selected;
    peer_watch.selected = mode == INTEL_PEER_BOOT_WATCH || peer_trace_selected;
    peer_owner_selected = mode == INTEL_PEER_BOOT_OWNER || peer_watch.selected;
    peer_bar.selected = mode == INTEL_PEER_BOOT_BAR || peer_owner_selected;
    peer_plan.selected = mode == INTEL_PEER_BOOT_PLAN || peer_bar.selected;
    peer_trial.shadow = mode == INTEL_PEER_BOOT_SHADOW || peer_plan.selected;
    peer_route.selected = mode == INTEL_PEER_BOOT_ROUTE || peer_trial.shadow;
    peer_memory.selected = mode == INTEL_PEER_BOOT_RETIRE || peer_route.selected;
    peer_split.isolate = mode == INTEL_PEER_BOOT_ISOLATE || peer_memory.selected;
    peer_split.selected = mode == INTEL_PEER_BOOT_SPLIT;
    peer_trial.preflight = preflight || peer_split.selected;
    peer_graphics.live.guard_mailbox = mode == INTEL_PEER_BOOT_MAILBOX || peer_split.selected || peer_split.isolate;
    peer_graphics.live.guard_proxy = mode == INTEL_PEER_BOOT_PROXY || peer_graphics.live.guard_mailbox;
    peer_graphics.live.guard_alternate = mode == INTEL_PEER_BOOT_SURFACE || peer_graphics.live.guard_proxy;
    peer_trial.fenced_drain = mode == INTEL_PEER_BOOT_FENCED_DRAIN || peer_graphics.live.guard_alternate;
    peer_trial.upper_drain = mode == INTEL_PEER_BOOT_UPPER_DRAIN || peer_trial.fenced_drain;
    peer_trial.cold_observation = mode == INTEL_PEER_BOOT_RC6 || peer_trial.upper_drain;
    peer_trial.close_io = mode == INTEL_PEER_BOOT_IO_DECODE || peer_trial.upper_drain;
    peer_trial.private_frame = mode == INTEL_PEER_BOOT_FRAME || peer_trial.shadow;
    peer_trial.fresh_range = mode == INTEL_PEER_BOOT_FRESH_RANGE || peer_trial.upper_drain || peer_trial.private_frame;
    const bool bars_drain = mode == INTEL_PEER_BOOT_BARS_DRAIN || peer_trial.close_io;
    peer_trial.display_bars = mode == INTEL_PEER_BOOT_DISPLAY_BARS || bars_drain || peer_trial.fresh_range;
    peer_trial.graphics_drain = mode == INTEL_PEER_BOOT_GRAPHICS_DRAIN || peer_trial.cold_observation || bars_drain;
    peer_trial.full_scanout = mode == INTEL_PEER_BOOT_SCANOUT || peer_trial.graphics_drain || peer_trial.display_bars;
    peer_trial.identity_live = mode == INTEL_PEER_BOOT_IDENTITY || peer_trial.full_scanout;
    *a = (struct edp_adapter){.read_only = true};
    if (edp_smi_supported() && trial_adapter(&a->backing) && intel_cache_probe_prepare() && console_sync() &&
        display_access_acquire(EDP_LEASE, &a->lease)) {
        uint64_t flags;
        __asm__ volatile("pushfq; popq %0; cli" : "=r"(flags) :: "memory");
        peer_trial.acquired = true;
        a->smi = edp_smi();
        a->pinned = display_access_pin(&a->lease);
        if (a->pinned) peer_exercise();
        peer_trial.retained |= a->map_fault || trial_mapping_fault ||
            (peer_trial.pci.writes && peer_trial.pci.state != INTEL_PEER_PCI_RESTORED) ||
            (peer_trial.remap.writes && peer_trial.remap.state != INTEL_PEER_DMA_RESTORED);
        if (!peer_trial.retained && peer_graphics_close(a) && peer_retire_alias() && edp_unmap_all(a)) {
            if (peer_conflict[0].valid) peer_conflict_scan(a, 1);
            if (peer_trial.table && peer_trial.table != peer_trial.original.root &&
                pmm_frame_has_tag(peer_trial.table, PMM_FRAME_DMA)) {
                pmm_free_frame(peer_trial.table);
                peer_trial.table_released = pmm_frame_has_tag(peer_trial.table, PMM_FRAME_FREE);
            }
            peer_trial.released = peer_release_identity() && (!peer_trial.table || peer_trial.table_released) &&
                peer_fresh_close() &&
                (!a->pinned || display_access_unpin(&a->lease)) &&
                display_access_release(&a->lease, true);
        }
        peer_trial.retained |= !peer_trial.released;
        if (!peer_trial.retained && (flags & (1ull << 9))) __asm__ volatile("sti" ::: "memory");
    }
    if (peer_split.selected) return peer_split_result();
    const bool complete = peer_trial.stage == (peer_trial.identity_live ? PEER_IDENTITY_COMPLETE :
        preflight ? PEER_IDENTITY_PREFLIGHT_COMPLETE : PEER_COMPLETE);
    if (preflight || peer_trial.identity_live) {
        console_printf("intel-peer-inventory: v=1 stable=%u bus_masters=%x\n",
            (uint64_t)peer_trial.inventory_stable, (uint64_t)peer_trial.preflight_bus_masters);
        console_printf("intel-peer-identity: v=1 step=%u arena=%x private=%x pages=%u digest=%x released=%u\n",
            (uint64_t)peer_trial.identity_step, peer_trial.identity_arena, peer_trial.identity_private,
            (uint64_t)peer_trial.identity_used, peer_trial.identity_digest, (uint64_t)peer_trial.identity_released);
    }
    if (preflight)
        console_printf("intel-peer-efi-preparation: v=1 root=%x digest=%x matched=%u authority=0\n",
            peer_trial.efi_root, peer_trial.efi_digest, (uint64_t)peer_trial.efi_prepared);
    if (preflight && peer_trial.efi_root)
        console_printf("intel-peer-efi-transition: v=1 efi_status=%x kernel_status=%x efi_irta=%x kernel_irta=%x\n",
            (uint64_t)peer_trial.efi_previous_status, (uint64_t)peer_trial.original.before,
            peer_trial.efi_previous_irta, peer_trial.efi_kernel_irta);
    if (preflight && peer_trial.efi_lifetime) {
        const struct air_efi_peer_lifetime_report *life = &peer_trial.lifetime;
        console_printf("intel-peer-efi-lifetime: v=1 low=%x high=%x writable=%u reserved=%u pages=%u digest=%x irta_begin=%x irta_end=%x irta_attrs=%x efi_type=%u limine_type=%x\n",
            life->efi.arena[0], life->efi.arena[1], (uint64_t)life->efi.writable, (uint64_t)life->arenas_reserved,
            (uint64_t)life->efi.audit_pages, life->efi.audit_digest, life->efi.irta_begin, life->efi.irta_end,
            life->efi.irta_attributes, (uint64_t)life->efi.irta_type, life->irta_type);
    }
    if (preflight && peer_trial.efi_clone) {
        const struct air_efi_peer_clone *clone = &peer_trial.clone;
        console_printf("intel-peer-efi-clone: v=1 root=%x digest=%x source_digest=%x pages=%u authority=0\n",
            clone->root, clone->digest, clone->source_digest, (uint64_t)clone->pages);
    }
    if (preflight) {
        const struct air_efi_peer_graphics *efi = &peer_trial.efi_graphics, *kernel = &peer_trial.kernel_graphics;
        console_printf("intel-peer-efi-graphics: v=1 samples=%u backing=%x efi_command=%x efi_request=%x efi_ack=%x efi_mmio=%u kernel_command=%x kernel_request=%x kernel_ack=%x kernel_mmio=%u authority=0\n",
            (uint64_t)peer_trial.graphics_samples, peer_trial.efi_graphics_backing,
            (uint64_t)efi->command, (uint64_t)efi->request, (uint64_t)efi->ack, (uint64_t)efi->mmio,
            (uint64_t)kernel->command, (uint64_t)kernel->request, (uint64_t)kernel->ack, (uint64_t)kernel->mmio);
    }
    if (peer_trial.identity_live)
        console_printf("intel-peer-switch: v=1 step=%u inventory=%u active_status=%x active_root=%x irta_before=%x irta_active=%x irta_after=%x\n",
            (uint64_t)peer_trial.switch_step, (uint64_t)peer_trial.inventory_checks,
            (uint64_t)peer_trial.identity_active_status, peer_trial.identity_active_root,
            peer_trial.identity_irta[0], peer_trial.identity_irta[1], peer_trial.identity_irta[2]);
    if (peer_trial.full_scanout) {
        const struct edp_dark_census *scan = &peer_trial.scanout;
        console_printf("intel-peer-scanout: v=1 pages=%u complete=%u begin=%u end=%u entries=%u maps=%u retired=%u hash=%x frame0=%u frame1=%u reserved=%u\n",
            (uint64_t)(peer_trial.identity_private ? peer_private_pages() : 0),
            (uint64_t)scan->complete, scan->begin, scan->end, (uint64_t)scan->entries,
            (uint64_t)scan->maps, (uint64_t)scan->retired, peer_trial.scanout_hash,
            (uint64_t)peer_trial.scanout_frame[0], (uint64_t)peer_trial.scanout_frame[1],
            (uint64_t)(peer_trial.identity_private && peer_frames_tagged(peer_trial.identity_private,
                peer_private_pages(), PMM_FRAME_DMA)));
    }
    if (peer_trial.display_bars)
        console_printf("intel-peer-display-bars: v=1 inventories=%u mmio=%x aperture=%x authority=none\n",
            (uint64_t)peer_trial.inventory_checks, peer_trial.inventory_checks ? 0xc0000000ull : 0,
            peer_trial.inventory_checks ? 0xb0000000ull : 0);
    if (peer_trial.fresh_range)
        console_printf("intel-peer-fresh-range: v=1 first=%u matches=%u fallback=%x returned=%u authority=none\n",
            (uint64_t)(peer_trial.fresh_loan.serial ? PEER_UPPER_FIRST : 0), (uint64_t)peer_trial.fresh_matches,
            peer_trial.fresh_loan.serial ? backing.pte[0] : 0, (uint64_t)peer_trial.fresh_returned);
    if (peer_trial.fresh_range) {
        const struct intel_bdw_ggtt_span *tiled = &peer_trial.tiled;
        console_printf("intel-peer-tiled-range: v=1 first=%u pages=%u physical=%x matches=%u aliases=%u verified=%u authority=none\n",
            (uint64_t)tiled->first, (uint64_t)tiled->pages, tiled->physical,
            (uint64_t)tiled->matches, (uint64_t)tiled->aliases,
            (uint64_t)(peer_trial.scanout.complete && peer_trial.tiled_verified));
    }
    if (peer_graphics.live.guard_mailbox) {
        if (peer_route.selected) peer_route_report();
        if (peer_plan.selected) peer_plan_report();
        if (peer_bar.selected) peer_bar_report();
        if (peer_owner_selected) peer_owner_report();
        peer_order_report();
            if (peer_watch.selected) peer_watch_report();
        if (peer_trial.shadow)
            console_printf("intel-peer-shadow: v=1 trees=%u begin=%u end=%u verified=%u digest=%x authority=none\n",
                (uint64_t)peer_trial.tree_checks, peer_trial.verify_begin, peer_trial.verify_end,
                (uint64_t)peer_trial.recheck.verified, peer_trial.recheck.digest);
        if (peer_memory.selected) peer_memory_report();
        if (peer_split.isolate) peer_isolate_report();
        peer_mailbox_report();
        peer_conflict_report();
    }
    if (peer_graphics.live.guard_proxy) peer_proxy_report();
    if (peer_graphics.live.guard_alternate)
        console_printf("intel-peer-surface: v=1 epoch=%u aperture=%x physical=%x pages=%u pins=%u routes=%u strap=%x blockers=%u fault=%u authority=none\n",
            peer_graphics.guard_epoch, peer_graphics.guard_epoch ? 0xb1080000ull : 0ull,
            peer_graphics.guard_epoch ? 0x8d081000ull : 0ull,
            (uint64_t)(peer_graphics.guard_epoch ? BDW_EDP_BACKING_PAGES : 0),
            (uint64_t)peer_graphics.pinned_ptes, (uint64_t)peer_graphics.routes,
            (uint64_t)peer_graphics.strap, (uint64_t)peer_graphics.blockers,
            (uint64_t)peer_graphics.live.guard_reason);
    if (peer_trial.fenced_drain)
        console_printf("intel-peer-fenced: v=1 root=%x passes=%u entries=%u authority=none\n",
            peer_trial.identity_active_root, (uint64_t)peer_graphics.cold_samples,
            (uint64_t)peer_graphics.cold_samples * BDW_EDP_BACKING_PAGES);
    if (peer_trial.private_frame)
        console_printf("intel-peer-frame: v=1 physical=%x begin=%u end=%u copied=%u flushed=%u verified=%u digest=%x complete=%u authority=none\n",
            peer_trial.identity_private, peer_trial.frame_begin, peer_trial.frame_end,
            (uint64_t)peer_trial.frame.copied, (uint64_t)peer_trial.frame.flushed,
            (uint64_t)peer_trial.frame.verified, peer_trial.frame.digest, (uint64_t)peer_trial.frame_verified);
    if (bars_drain)
        console_printf("intel-peer-joined: v=1 restore_begin=%u\n", peer_trial.restore_begin);
    if (peer_trial.close_io)
        console_printf("intel-peer-io-decode: v=1 iobar=%x held_checks=%u\n",
            (uint64_t)edp_span_drain.iobar, (uint64_t)edp_span_drain.io_held_checks);
    for (unsigned i = 0; i < 2 && peer_trial.pch[i].end; ++i) {
        const struct peer_pch_sample *s = &peer_trial.pch[i];
        console_printf("intel-peer-pch-smi: v=1 phase=%u begin=%u end=%u pmcon=%x enable=%x status=%x trap_status=%x trap0=%x trap1=%x trap2=%x trap3=%x authority=0\n",
            (uint64_t)i, s->begin, s->end, (uint64_t)s->pmcon, (uint64_t)s->smi_enable,
            (uint64_t)s->smi_status, (uint64_t)s->trap_status, s->trap[0], s->trap[1], s->trap[2], s->trap[3]);
    }
    if (peer_trial.graphics_drain) {
        edp_span_drain_report("intel-peer-graphics-drain:");
        console_printf("intel-peer-graphics-scope: v=1 admitted=%u verified=%u guard=%u returned=%u\n",
            (uint64_t)peer_graphics.admitted, (uint64_t)peer_graphics.verified,
            (uint64_t)peer_graphics.live.guard_stage, (uint64_t)peer_graphics.returned);
    }
    if (peer_trial.cold_observation) {
        for (unsigned i = 0; i < peer_graphics.cold_samples; ++i) {
            const struct peer_cold_sample *s = &peer_graphics.cold[i];
            console_printf("intel-peer-rc6: v=1 phase=%u begin=%u end=%u core0=%x core1=%x residency=%x request0=%x ack0=%x request1=%x ack1=%x pte=%x\n",
                (uint64_t)i, s->begin, s->end, (uint64_t)s->core[0], (uint64_t)s->core[1],
                (uint64_t)s->residency, (uint64_t)s->request[0], (uint64_t)s->ack[0],
                (uint64_t)s->request[1], (uint64_t)s->ack[1], s->pte);
        }
    }
    console_printf("intel-peer-table: v=1 step=%u page=%x released=%u\n", (uint64_t)peer_trial.table_step,
        peer_trial.table, (uint64_t)peer_trial.table_released);
    if (peer_trial.pci.lpc_exclusion_missing)
        console_write("intel-peer-pci: v=1 requester=0x00f8 lpc_exclusion_missing=1\n");
    console_printf("intel-peer-xhci: v=1 step=%u id=%x bar_lo=%x bar_hi=%x pci_command=%x cap=%x hcs=%x hcc=%x ext=%x mtrr=%u pat=%u effective=%u\n",
        (uint64_t)peer_trial.xhci_step, (uint64_t)peer_trial.xhci_id, (uint64_t)peer_trial.xhci_bar_lo,
        (uint64_t)peer_trial.xhci_bar_hi, (uint64_t)peer_trial.xhci_pci_command, (uint64_t)peer_trial.xhci_cap,
        (uint64_t)peer_trial.xhci_hcs, (uint64_t)peer_trial.xhci_hcc, (uint64_t)peer_trial.xhci_ext,
        (uint64_t)peer_trial.xhci_mtrr, (uint64_t)peer_trial.xhci_pat, (uint64_t)peer_trial.xhci_effective);
    console_printf("intel-peer-boot: v=1 stage=%u complete=%u retained=%u acquired=%u released=%u pci_state=%u pci_writes=%u stopped=%x remap_state=%u remap_stage=%u remap_writes=%u proof_checks=%u root=%x table=%x begin=%u end=%u before=%x after=%x xhci_cmd=%x xhci_status=%x xhci_legacy=%x alias_reason=%u ggtt_writes=0\n",
        (uint64_t)peer_trial.stage, (uint64_t)(complete && !peer_trial.retained),
        (uint64_t)peer_trial.retained, (uint64_t)peer_trial.acquired, (uint64_t)peer_trial.released,
        (uint64_t)peer_trial.pci.state, (uint64_t)peer_trial.pci.writes, (uint64_t)peer_trial.pci.stopped,
        (uint64_t)peer_trial.remap.state, (uint64_t)peer_trial.remap.stage, (uint64_t)peer_trial.remap.writes,
        (uint64_t)peer_trial.proof_checks, peer_trial.original.root, preflight ? 0 : peer_trial.table, peer_trial.start, peer_trial.finish,
        peer_trial.before, peer_trial.after, (uint64_t)peer_trial.xhci_cmd, (uint64_t)peer_trial.xhci_status,
        (uint64_t)peer_trial.xhci_legacy, (uint64_t)peer_trial.alias_reason);
    return peer_trial.retained ? -1 : complete;
}

#include "intel_peer_color.inc"
