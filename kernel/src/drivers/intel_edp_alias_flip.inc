#include <srvros/intel_bdw_flip_trial.h>

#define ALIAS_FLIP_VA (EDP_VA + 0x100000)
#define ALIAS_FLIP_APERTURE_BYTES 0x10000000u
#define ALIAS_FLIP_BASE 0xffa00000u
#define ALIAS_FLIP_TABLE (0x800000u + ALIAS_FLIP_BASE / 4096u * sizeof(uint64_t))
#define ALIAS_FLIP_MAPS ((BDW_EDP_BACKING_PAGES * sizeof(uint64_t) + 4095u) / 4096u)
#define ALIAS_FLIP_SURF 0x7019cu
#define ALIAS_FLIP_LIVE 0x701acu
#define ALIAS_FLIP_ROUNDS 4u

_Static_assert(!(ALIAS_FLIP_TABLE & 4095u) && ALIAS_FLIP_MAPS == 3 &&
    ALIAS_FLIP_TABLE + ALIAS_FLIP_MAPS * 4096u <= 0x800000u + EDP_GPU_GGTT_BYTES,
    "The upper-GGTT scanout alias fits three complete register pages");

enum alias_flip_check {
    ALIAS_CHECK_NONE, ALIAS_CHECK_GEOMETRY, ALIAS_CHECK_OWNER, ALIAS_CHECK_BACKING,
    ALIAS_CHECK_WELLS, ALIAS_CHECK_FENCES, ALIAS_CHECK_INTERVAL, ALIAS_CHECK_RAM,
    ALIAS_CHECK_CACHE, ALIAS_CHECK_GUARD, ALIAS_CHECK_MMIO_CACHE, ALIAS_CHECK_MMIO_VA,
    ALIAS_CHECK_MMIO_MAP, ALIAS_CHECK_MMIO_PIN, ALIAS_CHECK_PIPE_PIN, ALIAS_CHECK_VECTOR,
    ALIAS_CHECK_MMIO_RESOURCE, ALIAS_CHECK_PRIVATE_BACKING, ALIAS_CHECK_PRIVATE_FRONT,
    ALIAS_CHECK_PRIVATE_DISPLAY,
};

struct alias_flip_round {
    struct bdw_flip_trial report;
    struct bdw_flip_source source[2];
    uint64_t begin, end;
    unsigned vectors;
    bool passed;
};

struct alias_flip_lower_pass {
    struct edp_dark_census walk;
    uint64_t start, hash;
};

static struct {
    struct alias_flip_round round[ALIAS_FLIP_ROUNDS];
    struct scanout_interval interval;
    struct vmm_reserved_guard guard;
    struct vmm_unmapped_detail guard_detail;
    struct alias_flip_lower_pass lower[2];
    uint64_t private_base;
    uint64_t pipe_alias;
    uint64_t observed;
    uint32_t command;
    unsigned stage, maps, vectors, index, started, completed;
    enum alias_flip_check check;
    bool acquired, pinned, guarded, writer, loan, lower_clear;
} alias_flip;

static bool alias_flip_owner(struct edp_adapter *a)
{
    uint64_t root = a->backing.common.cr3, mmio = result.mmio_base;
    const struct pci_device *gpu = a->backing.common.gpu;
    return edp_held(a) && pci_read_config32(gpu, 4) == alias_flip.command &&
        (pci_read_config32(gpu, 0x10) & ~15u) == mmio && !pci_read_config32(gpu, 0x14) &&
        pci_read_config32(gpu, 0x18) == result.after.bar[2] && !pci_read_config32(gpu, 0x1c) &&
        scanout_interval_held(&alias_flip.interval, mmio, 0xb0000000, ALIAS_FLIP_APERTURE_BYTES, 0x2200000,
                              (struct scanout_space_range){ALIAS_FLIP_BASE/4096, BDW_EDP_BACKING_PAGES}) &&
        vmm_reserved_guard_writer_held(&alias_flip.guard, root, mmio + 0x70000, alias_flip.pipe_alias, &alias_flip);
}

static bool alias_flip_front_vector(struct edp_adapter *a, uint64_t *hash)
{
    *hash = backing.sample[1].hash;
    for (unsigned first = 0; first < BDW_EDP_BACKING_PAGES; first += 512) {
        unsigned end = first + 512;
        if (end > BDW_EDP_BACKING_PAGES) end = BDW_EDP_BACKING_PAGES;
        if (!edp_pte_page(a, first, end, hash)) return false;
    }
    return edp_fences_preserved(a) && alias_flip_owner(a);
}

static bool alias_flip_vectors(struct edp_adapter *a, uint64_t *hash)
{
    uint64_t physical[ALIAS_FLIP_MAPS], pte = backing.pte[0];
    for (unsigned i = 0; i < ALIAS_FLIP_MAPS; ++i)
        physical[i] = result.mmio_base + ALIAS_FLIP_TABLE + i * 4096u;
    if (!alias_flip_owner(a) || !vmm_reserved_guard_readonly_registers_held(&alias_flip.guard,
            a->backing.common.cr3, physical, ALIAS_FLIP_MAPS)) return false;
    volatile const uint64_t *entries = (volatile const uint64_t *)ALIAS_FLIP_VA;
    for (unsigned i = 0; i < BDW_EDP_BACKING_PAGES; ++i) {
        uint64_t observed = entries[i];
        if (observed != pte) {
            alias_flip.check = ALIAS_CHECK_VECTOR;
            alias_flip.index = i;
            alias_flip.observed = observed;
            return false;
        }
    }

    /* Verify the full original range, including the prefetch tail, even
     * while the alternate GPU address is live. Both reference stolen RAM. */
    if (!alias_flip_front_vector(a, hash)) return false;
    ++alias_flip.vectors;
    return true;
}

struct alias_flip_lower_io {
    struct edp_adapter *adapter;
    struct alias_flip_lower_pass *pass;
};

static bool alias_flip_lower_held(void *context)
{
    struct alias_flip_lower_io *io = context;
    return alias_flip_owner(io->adapter) &&
        edp_live_census_owner(io->adapter, alias_flip.command) &&
        edp_live_census_clock(io->adapter, &io->pass->walk);
}

static bool alias_flip_lower_read(void *context, uint32_t index, uint64_t *pte)
{
    struct alias_flip_lower_io *io = context;
    struct edp_adapter *a = io->adapter;
    struct edp_dark_census *walk = &io->pass->walk;
    const uint32_t offset = 0x800000u + index * sizeof(*pte);
    if (!(offset & 4095u)) {
        if (a->backing.mapped) {
            if (!edp_unmap_backing(a)) return false;
            ++walk->retired;
        }
        if (edp_census_map(a, offset, walk)) return false;
    }
    if (!(index & 31u) && !edp_live_census_clock(a, walk)) return false;
    if (!edp_census_pair(a, offset, pte)) return false;
    ++walk->entries;
    io->pass->hash = (io->pass->hash ^ *pte) * 1099511628211ull;
    return true;
}

static bool alias_flip_check_private_backing(struct edp_adapter *a, uint64_t expected)
{
    /* The allocator changes frame bookkeeping only. Keep the unused RAM
     * reserved until reboot so the diagnostic never has to poison or reuse it. */
    if (!edp_live_census_owner(a, alias_flip.command)) return false;
    const uint64_t physical = pmm_alloc_frames_tagged(BDW_EDP_BACKING_PAGES, PMM_FRAME_DMA);
    if (!physical) return false;
    alias_flip.private_base = physical;
    const uint64_t bytes = BDW_EDP_BACKING_PAGES * 4096ull;
    if (physical > 0x100000000ull - bytes ||
        (physical < backing.stolen_end && backing.stolen_base < physical + bytes)) return false;

    /* Both passes share the existing live-table census budget. Each register
     * page is mapped read-only and retired before the next one is opened. */
    const uint64_t begin = now(a);
    if (!begin) return false;
    for (unsigned i = 0; i < 2; ++i) {
        struct alias_flip_lower_pass *pass = &alias_flip.lower[i];
        struct edp_dark_census *walk = &pass->walk;
        const uint64_t at = now(a);
        walk->begin = begin;
        walk->end = at;
        if (at < begin || (i && at < alias_flip.lower[0].walk.end)) return false;
        pass->start = at;
        pass->hash = 14695981039346656037ull;
        struct alias_flip_lower_io io = {a, pass};
        bool clear = intel_bdw_ggtt_aperture_clear(ALIAS_FLIP_APERTURE_BYTES, physical,
                        BDW_EDP_BACKING_PAGES, &io, alias_flip_lower_held, alias_flip_lower_read);
        if (a->backing.mapped) {
            if (!edp_unmap_backing(a)) return false;
            ++walk->retired;
        }
        if (!clear || !alias_flip_lower_held(&io) || walk->end <= at) return false;
        walk->complete = true;
    }
    if (!alias_flip.lower[0].hash || alias_flip.lower[0].hash != alias_flip.lower[1].hash)
        return false;
    /* Pipe A's existing writer alias is part of the guard. Reread its
     * registers through that alias and its translations through GTTMMADR. */
    alias_flip.check = ALIAS_CHECK_PRIVATE_FRONT;
    uint64_t original;
    if (!alias_flip_front_vector(a, &original) || original != expected) return false;
    alias_flip.check = ALIAS_CHECK_PRIVATE_DISPLAY;
    return edp_live_census_owner(a, alias_flip.command) &&
        edp_expect(a, 0x70180, UINT32_MAX, 0xd8000400u) &&
        edp_expect(a, 0x70188, UINT32_MAX, 6144) &&
        edp_expect(a, 0x6001c, UINT32_MAX, 0x059f0383u) &&
        edp_expect(a, 0x701a4, UINT32_MAX, 0) && alias_flip_owner(a);
}

static bool alias_flip_snapshot(void *context, struct bdw_edp_baseline_sample *sample)
{
    struct edp_adapter *a = context;
    uint32_t programmed, live;
    if (!alias_flip_vectors(a, &sample->backing_hash) || !edp_snapshot_link(a, sample) ||
        !edp_read(a, ALIAS_FLIP_SURF, &programmed) || !edp_read(a, ALIAS_FLIP_LIVE, &live) ||
        (programmed & ~8u) != live || (live != 0 && live != ALIAS_FLIP_BASE)) return false;

    for (unsigned i = 0; i < 3; ++i) {
        uint32_t pipe = 0x70000 + i * 4096;
        if ((i && !edp_expect(a, pipe + 0x180, UINT32_MAX, 0)) ||
            !edp_expect(a, pipe + 0x080, UINT32_MAX, 0) ||
            !edp_expect(a, pipe + 0x280, UINT32_MAX, 0)) return false;
    }
    return alias_flip_owner(a);
}

static bool alias_flip_held(void *context)
{
    return alias_flip_owner(context);
}

static struct bdw_flip_source *alias_flip_admit(void *context, bool returning)
{
    struct edp_adapter *a = context;
    struct bdw_flip_source *source = &alias_flip.round[alias_flip.started - 1].source[returning];
    if (!alias_flip_owner(a) || source->object) return NULL;
    source->object = source;
    source->binding = (struct bdw_flip_binding){
        .owner = &a->lease, .provider = a, .lifetime = &alias_flip.guard,
        .from_mapping = returning ? (const void *)&alias_flip.interval : &backing,
        .to_mapping = returning ? (const void *)&backing : &alias_flip.interval,
        .root = a->backing.common.cr3, .epoch = alias_flip.guard.epoch,
        .sequence = 2u * alias_flip.started - (unsigned)!returning, .admitted_at = now(a),
        .ggtt_address_bytes = backing.ggtt_bytes / 8 * 4096,
        .from_gpu = returning ? ALIAS_FLIP_BASE : 0, .to_gpu = returning ? 0 : ALIAS_FLIP_BASE,
        .mapped_bytes = BDW_EDP_BACKING_PAGES * 4096ull,
        .vendor = 0x8086, .device = 0x1626, .source_size = 0x059f0383,
        .control = 0xd8000400, .stride = 6144,
    };
    return source;
}

static bool alias_flip_prove(void *context, const struct bdw_flip_source *s, struct bdw_flip_proof *proof)
{
    const struct bdw_flip_binding *b = &s->binding;
    const struct alias_flip_round *round = &alias_flip.round[alias_flip.started - 1];
    if (!alias_flip_owner(context) || (s != &round->source[0] && s != &round->source[1]) ||
        s->consumer != (s == &round->source[0] ? &round->report.forward : &round->report.back)) return false;
    *proof = (struct bdw_flip_proof){s, b->owner, context, b->lifetime, b->from_mapping, b->to_mapping,
        b->root, b->epoch, b->sequence, now(context), BDW_FLIP_REQUIRED, s->consumer->p.state};
    return true;
}

static bool alias_flip_read(void *context, uint32_t offset, uint32_t *out)
{
    return alias_flip_owner(context) && edp_read(context, offset, out);
}

static enum intel_gt_write alias_flip_write(void *context, uint32_t offset, uint32_t value)
{
    struct edp_adapter *a = context;
    if (offset != ALIAS_FLIP_SURF) return alias_flip_owner(a) ? edp_write(a, offset, value) : GT_WRITE_NONE;
    unsigned stage = alias_flip.round[alias_flip.started - 1].report.stage;
    bool returning = stage == BDW_TRIAL_RETURN;
    if (value != (returning ? 0 : ALIAS_FLIP_BASE) ||
        (!returning && stage != BDW_TRIAL_FORWARD)) return GT_WRITE_NONE;
    volatile uint32_t *reg = edp_mmio(a, offset);
    if (!reg || (uintptr_t)reg != alias_flip.pipe_alias + (offset & 4095) || !alias_flip_owner(a) ||
        !edp_expect(a, ALIAS_FLIP_LIVE, UINT32_MAX, returning ? ALIAS_FLIP_BASE : 0) ||
        (*reg & ~8u) != (returning ? ALIAS_FLIP_BASE : 0) || !alias_flip_owner(a)) return GT_WRITE_NONE;
    *reg = value;
    return GT_WRITE_DONE;
}

static bool alias_flip_prepare(struct edp_adapter *a)
{
    uint64_t original, root = a->backing.common.cr3, mmio = result.mmio_base;
    alias_flip.command = pci_read_config32(a->backing.common.gpu, 4);
    struct edp_live_census geometry = {0};
    alias_flip.check = ALIAS_CHECK_GEOMETRY;
    if (!edp_live_geometry(a, &geometry)) return false;
    alias_flip.check = ALIAS_CHECK_OWNER;
    if (!edp_live_census_owner(a, alias_flip.command)) return false;
    alias_flip.check = ALIAS_CHECK_BACKING;
    if (!edp_check_backing(a, &original)) return false;
    alias_flip.check = ALIAS_CHECK_WELLS;
    if (!edp_live_reader_wells(a)) return false;
    alias_flip.check = ALIAS_CHECK_FENCES;
    if (!edp_fences_preserved(a)) return false;
    alias_flip.stage = 4;
    alias_flip.check = ALIAS_CHECK_INTERVAL;
    if (!scanout_interval_protect_boot_framebuffer(mmio, 0xb0000000, ALIAS_FLIP_APERTURE_BYTES, 0x2200000) ||
        !scanout_interval_claim_gpu_only(&alias_flip.interval, mmio, 0xb0000000, ALIAS_FLIP_APERTURE_BYTES,
            0x2200000, backing.ggtt_bytes, (struct scanout_space_range){ALIAS_FLIP_BASE/4096, BDW_EDP_BACKING_PAGES})) return false;
    alias_flip.loan = true;

    static struct intel_alias_ram_catalog ram;
    struct x86_cache_snapshot cache;
    alias_flip.check = ALIAS_CHECK_RAM;
    if (!intel_alias_ram_prepare(&ram, memmap_request.response)) return false;
    alias_flip.check = ALIAS_CHECK_CACHE;
    if (!intel_cache_probe_context(&cache)) return false;
    const struct vmm_physical_span front = {backing.pte[0] & ~4095ull, BDW_EDP_BACKING_PAGES};
    const struct vmm_physical_span render = {mmio + 0x2000, 2};
    uint64_t ports[BDW_SUBMISSION_PORT_COUNT - 1];
    for (unsigned i = 0; i < BDW_SUBMISSION_PORT_COUNT - 1; ++i)
        ports[i] = mmio + intel_bdw_submission_ports[i + 1];
    struct vmm_alias_inventory walk;
    alias_flip.stage = 5;
    alias_flip.check = ALIAS_CHECK_GUARD;
    if (!vmm_reserved_guard_begin_aperture_ports(&alias_flip.guard, root, &front, 1,
            cache.cpu.physical_bits, ram.ranges, ram.count, render, ports, BDW_SUBMISSION_PORT_COUNT - 1,
            &walk, &alias_flip.guard_detail)) return false;
    alias_flip.guarded = true;
    struct vmm_alias_span spans[ALIAS_FLIP_MAPS];
    for (unsigned i = 0; i < ALIAS_FLIP_MAPS; ++i) {
        unsigned mtrr, pat, effective;
        const struct vmm_alias_span p = {ALIAS_FLIP_VA + i * 4096u, mmio + ALIAS_FLIP_TABLE + i * 4096u, 1};
        uint64_t existing;
        alias_flip.index = i;
        alias_flip.check = ALIAS_CHECK_MMIO_RESOURCE;
        if (!backing_range_reserved(p.physical, 4096)) return false;
        alias_flip.check = ALIAS_CHECK_MMIO_CACHE;
        if (!x86_cache_page(&cache, p.physical, 2, &mtrr, &pat, &effective) || mtrr || effective) return false;
        alias_flip.check = ALIAS_CHECK_MMIO_VA;
        if (vmm_virt_to_phys_in_space(root, p.virtual_base, &existing)) {
            alias_flip.observed = existing;
            return false;
        }
        alias_flip.check = ALIAS_CHECK_MMIO_MAP;
        if (!vmm_map_page_in_space(root, p.virtual_base, p.physical, VMM_PAGE_NO_EXECUTE|VMM_PAGE_CACHE_DISABLE)) return false;
        ++alias_flip.maps;
        spans[i] = p;
    }
    alias_flip.check = ALIAS_CHECK_MMIO_PIN;
    for (unsigned first = 0; first < ALIAS_FLIP_MAPS; first += VMM_ALIAS_SPANS) {
        unsigned count = ALIAS_FLIP_MAPS - first;
        if (count > VMM_ALIAS_SPANS) count = VMM_ALIAS_SPANS;
        alias_flip.index = first;
        if (!vmm_reserved_guard_hold_readonly_registers(&alias_flip.guard, root, spans + first, count)) return false;
    }
    alias_flip.stage = 6;
    alias_flip.check = ALIAS_CHECK_PIPE_PIN;
    alias_flip.pipe_alias = (uintptr_t)edp_mmio(a, ALIAS_FLIP_SURF) & ~4095ull;
    alias_flip.writer = vmm_reserved_guard_pin_writer(&alias_flip.guard, root, mmio + 0x70000,
                                                     alias_flip.pipe_alias, &alias_flip);
    if (!alias_flip.writer) return false;
    alias_flip.check = ALIAS_CHECK_VECTOR;
    if (!alias_flip_vectors(a, &original)) return false;
    alias_flip.check = ALIAS_CHECK_PRIVATE_BACKING;
    alias_flip.lower_clear = alias_flip_check_private_backing(a, original);
    if (!alias_flip.lower_clear) return false;
    alias_flip.check = ALIAS_CHECK_NONE;
    alias_flip.index = 0;
    return true;
}

static bool alias_flip_cleanup(struct edp_adapter *a)
{
    uint64_t root = a->backing.common.cr3;
    struct vmm_alias_inventory inventory;
    struct vmm_unmapped_detail detail;
    if (a->map_fault || a->backing.mapped || trial_mapping_fault ||
        (alias_flip.writer && !vmm_reserved_guard_unpin_writer(&alias_flip.guard, root,
              result.mmio_base + 0x70000, alias_flip.pipe_alias, &alias_flip)) ||
        (alias_flip.guarded && !vmm_reserved_guard_close(&alias_flip.guard, &inventory, &detail))) return false;
    while (alias_flip.maps) {
        unsigned page = alias_flip.maps - 1;
        uint64_t found, physical = result.mmio_base + ALIAS_FLIP_TABLE + page * 4096u;
        if (!vmm_virt_to_phys_in_space(root, ALIAS_FLIP_VA + page * 4096u, &found) || found != physical ||
            !vmm_unmap_page_in_space(root, ALIAS_FLIP_VA + page * 4096u, &found) || found != physical) return false;
        --alias_flip.maps;
    }
    if (alias_flip.loan) scanout_interval_release(&alias_flip.interval);
    return edp_unmap_all(a) && (!alias_flip.pinned || display_access_unpin(&a->lease)) &&
           (!alias_flip.acquired || display_access_release(&a->lease, true));
}

static void alias_flip_series(const struct bdw_flip_trial_io *io)
{
    unsigned previous_vectors = alias_flip.vectors;
    for (unsigned i = 0; i < ALIAS_FLIP_ROUNDS; ++i) {
        struct alias_flip_round *round = &alias_flip.round[i];
        ++alias_flip.started;
        round->begin = now(io->plane.ctx);
        bool ok = round->begin && (!i || round->begin >= alias_flip.round[i-1].end) &&
            intel_bdw_alias_flip_trial(&round->report, io);
        round->end = now(io->plane.ctx);
        round->vectors = alias_flip.vectors - previous_vectors;
        previous_vectors = alias_flip.vectors;
        round->passed = ok && round->end > round->begin && round->vectors == 6 &&
            round->report.original.crc[3] == alias_flip.round[0].report.original.crc[3] &&
            round->report.candidate.crc[3] == alias_flip.round[0].report.candidate.crc[3];
        if (!round->passed) return;
        ++alias_flip.completed;
    }
}

static void alias_flip_series_report(void)
{
    console_printf("intel-edp-alias-series: v=1 target=%u started=%u completed=%u\n",
        (uint64_t)ALIAS_FLIP_ROUNDS, (uint64_t)alias_flip.started, (uint64_t)alias_flip.completed);
    for (unsigned i = 0; i < alias_flip.started; ++i) {
        const struct alias_flip_round *round = &alias_flip.round[i];
        const struct bdw_flip_trial *r = &round->report;
        console_printf("intel-edp-alias-round: v=1 n=%u begin=%u end=%u trial=%u vectors=%u passed=%u forward=%u back=%u start_frame=%u next_frame=%u back_start=%u back_frame=%u start_crc=%x next_crc=%x back_crc=%x restored=%u\n",
            (uint64_t)i, round->begin, round->end, (uint64_t)r->stage, (uint64_t)round->vectors,
            (uint64_t)round->passed, (uint64_t)r->forward.p.writes, (uint64_t)r->back.p.writes,
            (uint64_t)r->forward.p.frame, (uint64_t)r->forward.p.after_frame, (uint64_t)r->back.p.frame,
            (uint64_t)r->back.p.after_frame, (uint64_t)r->original.crc[3],
            (uint64_t)r->candidate.crc[3], (uint64_t)r->restored.crc[3], (uint64_t)r->original_restored);
    }
}

static void alias_flip_lower_report(void)
{
    console_printf("intel-edp-alias-private: v=1 physical=%x pages=%u clear=%u retained_to_reboot=%u pte_writes=0 pixel_writes=0 authority=0\n",
        alias_flip.private_base, (uint64_t)(alias_flip.private_base ? BDW_EDP_BACKING_PAGES : 0),
        (uint64_t)alias_flip.lower_clear, (uint64_t)(alias_flip.private_base != 0));
    for (unsigned i = 0; i < 2; ++i) {
        const struct alias_flip_lower_pass *p = &alias_flip.lower[i];
        const struct edp_dark_census *walk = &p->walk;
        console_printf("intel-edp-alias-lower: v=1 n=%u begin=%u end=%u entries=%u maps=%u retired=%u hash=%x complete=%u\n",
            (uint64_t)i, p->start, p->start ? walk->end : 0, (uint64_t)walk->entries, (uint64_t)walk->maps,
            (uint64_t)walk->retired, p->hash, (uint64_t)walk->complete);
    }
}

bool intel_edp_alias_flip_probe(bool *retained)
{
    struct edp_adapter *a = &edp_session;
    if (alias_flip.stage || !retained) return false;
    *retained = false;
    *a = (struct edp_adapter){.platform = true, .sample_readers = true, .alias_flip = true};
    alias_flip.stage = 1;
    const struct bdw_flip_trial *r = &alias_flip.round[0].report;
    uint64_t flags;
    if (edp_smi_supported() && trial_adapter(&a->backing) && console_sync() && display_access_acquire(EDP_LEASE, &a->lease)) {
        alias_flip.stage = 2;
        alias_flip.acquired = true;
        a->smi = edp_smi();
        a->pinned = alias_flip.pinned = display_access_pin(&a->lease);
        __asm__ volatile("pushfq; popq %0; cli" : "=r"(flags) :: "memory");
        if (a->pinned && edp_map_all(a)) {
            alias_flip.stage = 3;
            if (alias_flip_prepare(a)) {
                alias_flip.stage = 7;
                const struct bdw_flip_trial_io io = {
                    {a, alias_flip_prove, alias_flip_read, alias_flip_write, now},
                    {a, alias_flip_held, alias_flip_snapshot, alias_flip_read, alias_flip_write, now, edp_pause},
                    alias_flip_admit,
                };
                alias_flip_series(&io);
                r = &alias_flip.round[alias_flip.started - 1].report;
            }
        }
        *retained = (r->forward.p.attempts && !r->original_restored) || r->original.retained ||
                    r->candidate.retained || r->restored.retained || !alias_flip_cleanup(a);
        if (flags & (1ull << 9)) __asm__ volatile("sti" ::: "memory");
    }
    const bool passed = alias_flip.completed == ALIAS_FLIP_ROUNDS;
    const struct vmm_unmapped_detail *d = &alias_flip.guard_detail;
    console_printf("intel-edp-alias-admission: v=1 check=%u index=%u observed=%x guard_reason=%u conflict_va=%x conflict_pa=%x conflict_bytes=%u link_reason=%u\n",
        (uint64_t)alias_flip.check, (uint64_t)alias_flip.index, alias_flip.observed, (uint64_t)d->walk.reason,
        d->virtual_base, d->physical, d->bytes, (uint64_t)a->reason);
    console_printf("intel-edp-alias-flip: v=4 stage=%u trial=%u complete=%u retained=%u vectors=%u pages=%u base=%x first_pte=%x maps=%u forward=%u back=%u start_frame=%u next_frame=%u back_start=%u back_frame=%u start_crc=%x next_crc=%x back_crc=%x restored=%u pte_writes=0 pixel_writes=0 authority=0\n",
        (uint64_t)alias_flip.stage, (uint64_t)r->stage, (uint64_t)(passed && !*retained), (uint64_t)*retained,
        (uint64_t)alias_flip.vectors, (uint64_t)BDW_EDP_BACKING_PAGES, (uint64_t)ALIAS_FLIP_BASE,
        backing.pte[0], (uint64_t)alias_flip.maps, (uint64_t)r->forward.p.writes, (uint64_t)r->back.p.writes,
        (uint64_t)r->forward.p.frame, (uint64_t)r->forward.p.after_frame, (uint64_t)r->back.p.frame,
        (uint64_t)r->back.p.after_frame, (uint64_t)r->original.crc[3], (uint64_t)r->candidate.crc[3],
        (uint64_t)r->restored.crc[3], (uint64_t)r->original_restored);
    alias_flip_series_report();
    alias_flip_lower_report();
    return passed && !*retained;
}
