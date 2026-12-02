#include <stddef.h>
#include <srvros/intel_bdw_bcs_port.h>
#include <srvros/intel_bdw_boot_scanout.h>
#include <srvros/intel_bdw_ggtt.h>
#include <srvros/intel_ggtt_window.h>
#include <srvros/intel_ggtt_invalidate.h>
#include <srvros/intel_bdw_scanout_mapping.h>
#include <srvros/vmm.h>
#include <srvros/intel_bdw_traffic.h>
#include <srvros/intel_bdw_stolen_scanout.h>
#include <srvros/x86_cache.h>

enum intel_gt_write intel_bdw_boot_page_store(struct bdw_boot_page *p, const struct vmm_reserved_guard *cpu_guard,
                                              uint64_t alias, uint32_t offset, uint64_t expected, uint64_t value)
{
    if (!p || p->object != p || p->state != BDW_PAGE_RUNNING || !p->store_pending ||
        !p->source || p->source->consumer != p || !display_access_pinned(&p->binding.display) ||
        !cpu_guard || !alias || (alias & 4095) || offset != p->entry.mmio_offset ||
        offset != 0x800000 + (uint64_t)p->binding.index * 8 || p->binding.mmio > UINT64_MAX - offset ||
        expected != p->store_expected || value != p->store_replacement) return GT_WRITE_NONE;

    uint64_t address = p->binding.mmio + offset;
    uint64_t physical = address & ~4095ull;
    if (!vmm_reserved_guard_writer_held(cpu_guard,p->binding.root,physical,alias,p) ||
        !intel_bdw_boot_page_loan_held(p)) return GT_WRITE_NONE;
    /* Consume the store before calling a provider that could reenter. */
    p->store_pending = false;
    if (!intel_bdw_boot_page_access_live(p) ||
        !vmm_reserved_guard_writer_held(cpu_guard,p->binding.root,physical,alias,p))
        return GT_WRITE_NONE;
    volatile uint64_t *pte = (volatile uint64_t *)(uintptr_t)(alias + (address & 4095));
    return intel_bdw_ggtt_exchange(pte,expected,value);
}

static volatile uint32_t *boot_invalidate_register(struct bdw_boot_page *p,
        const struct vmm_reserved_guard *cpu_guard, uint64_t pte_alias, uint64_t invalidate_alias,
        enum bdw_boot_invalidate_step step)
{
    if (!p || p->object != p || p->state != BDW_PAGE_RUNNING || p->invalidate_step != step ||
        !p->source || p->source->consumer != p || !display_access_pinned(&p->binding.display) ||
        !cpu_guard || p->binding.mmio > UINT64_MAX - p->entry.mmio_offset ||
        p->binding.mmio > UINT64_MAX - INTEL_GGTT_INVALIDATE_REGISTER) return NULL;

    uint64_t pte_address = p->binding.mmio + p->entry.mmio_offset;
    uint64_t reg_address = p->binding.mmio + INTEL_GGTT_INVALIDATE_REGISTER;
    if (!vmm_reserved_guard_writer_held(cpu_guard,p->binding.root,pte_address & ~4095ull,pte_alias,p) ||
        !vmm_reserved_guard_writer_held(cpu_guard,p->binding.root,reg_address & ~4095ull,invalidate_alias,p) ||
        !intel_bdw_boot_page_loan_held(p))
        return NULL;

    p->invalidate_step = BDW_BOOT_INVALIDATE_IDLE;
    if (!intel_bdw_boot_page_access_live(p) ||
        !vmm_reserved_guard_writer_held(cpu_guard,p->binding.root,pte_address & ~4095ull,pte_alias,p) ||
        !vmm_reserved_guard_writer_held(cpu_guard,p->binding.root,reg_address & ~4095ull,invalidate_alias,p))
        return NULL;
    const volatile uint64_t *pte = (const volatile uint64_t *)(uintptr_t)(pte_alias + (pte_address & 4095));
    if (*pte != p->store_replacement) return NULL;
    return (volatile uint32_t *)(uintptr_t)(invalidate_alias + (reg_address & 4095));
}

enum intel_gt_write intel_bdw_boot_page_invalidate(struct bdw_boot_page *p,
        const struct vmm_reserved_guard *cpu_guard, uint64_t pte_alias, uint64_t invalidate_alias)
{
    volatile uint32_t *reg = boot_invalidate_register(p,cpu_guard,pte_alias,invalidate_alias,BDW_BOOT_INVALIDATE_ISSUE);
    if (!reg || *reg) return GT_WRITE_NONE;
    __asm__ volatile("mfence" ::: "memory");
    *reg = 1;
    __asm__ volatile("mfence" ::: "memory");
    return GT_WRITE_DONE;
}

bool intel_bdw_boot_page_post_invalidate(struct bdw_boot_page *p,
        const struct vmm_reserved_guard *cpu_guard, uint64_t pte_alias, uint64_t invalidate_alias)
{
    volatile uint32_t *reg = boot_invalidate_register(p,cpu_guard,pte_alias,invalidate_alias,BDW_BOOT_INVALIDATE_POST);
    if (!reg) return false;
    uint32_t posted = *reg;
    __asm__ volatile("mfence" ::: "memory");
    return posted == 0;
}

bool intel_bdw_boot_page_read_aperture(struct bdw_boot_page *p, const struct vmm_reserved_guard *cpu_guard,
                                       uint64_t alias, uint64_t physical, uint64_t words[2])
{
    if (!p || p->object != p || p->state != BDW_PAGE_RUNNING || !p->aperture_pending ||
        !p->source || p->source->consumer != p || !display_access_pinned(&p->binding.display) ||
        !words || !alias || (alias & 4095) || p->entry.gpu_address >= p->binding.aperture_bytes ||
        physical != p->binding.aperture + p->entry.gpu_address ||
        !vmm_reserved_guard_readonly_alias_held(cpu_guard,p->binding.root,physical,alias) ||
        !intel_bdw_boot_page_loan_held(p)) return false;

    p->aperture_pending = false;
    const volatile uint64_t *page = (const volatile uint64_t *)(uintptr_t)alias;
    words[0] = page[0];
    words[1] = page[511];
    return true;
}

/* CPU0 only. Keep the original publication, guard and register alias together
 * across both stores and the publisher's final device-reader retirement. */
static struct page_borrow {
    const struct scanout_publication *publication;
    const struct vmm_reserved_guard *guard;
    uint64_t epoch, guard_epoch, root, aperture, alias, reg;
    struct scanout_transfer *transfer;
    struct intel_bdw_scanout_traffic traffic;
    const struct scanout_interval *firmware;
    const struct bdw_stolen_layout *layout;
    volatile uint64_t *entry;
    uint64_t block_epoch, transfer_epoch;
    uint32_t plane_control, live_surface;
    bool plane_sampled, drained, retiring;
} borrow;

static bool page_pinned(const struct scanout_publication *p)
{
    if (!p || !intel_bdw_bcs_port_held(&borrow) || borrow.publication != p) return false;
    if (borrow.firmware) {
        const struct scanout_transfer_manifest *s=&borrow.transfer->manifest;
        const struct bdw_stolen_plan *plan=&borrow.layout->plan;
        uint64_t target_offset=((uint64_t)s->first*8) & ~4095ull;
        uint64_t inherited_offset=((uint64_t)INTEL_WINDOW_FIRST*8) & ~4095ull;
        if (!borrow.layout->classified || plan->gtt_end<=plan->gtt_begin ||
            plan->gtt_end-plan->gtt_begin<target_offset+4096 || inherited_offset>target_offset ||
            !vmm_reserved_guard_register_window_held(borrow.guard,borrow.root,borrow.aperture,
                                                     plan->gtt_begin+target_offset,borrow.reg) ||
            !vmm_reserved_guard_io_range_pinned(borrow.guard,borrow.root,plan->gtt_begin+inherited_offset,1,&borrow))
            return false;
        if (!vmm_reserved_guard_io_range_pinned(borrow.guard,borrow.root,s->mmio+0x71000,2,&borrow) ||
            !vmm_reserved_guard_io_range_pinned(borrow.guard,borrow.root,s->aperture+s->fence_end,1,&borrow))
            return false;
        for (unsigned i=0;i<BDW_SUBMISSION_PORT_COUNT;i++) {
            if (!vmm_reserved_guard_io_range_pinned(borrow.guard,borrow.root,s->mmio+intel_bdw_submission_ports[i],1,&borrow))
                return false;
        }
    }
    return borrow.epoch == p->epoch &&
           borrow.transfer->device_publication == p && borrow.transfer->pinned &&
           borrow.transfer->epoch == borrow.transfer_epoch &&
           display_access_held(&borrow.transfer->exclusion) &&
           borrow.guard_epoch == borrow.guard->epoch &&
           vmm_reserved_guard_register_pinned(borrow.guard, borrow.root, borrow.aperture,
                                              borrow.reg, borrow.alias, &borrow);
}

static bool page_hold_live(const struct scanout_publication *p)
{
    return page_pinned(p) && borrow.drained &&
           borrow.block_epoch && borrow.traffic.held_epoch(borrow.transfer,p) == borrow.block_epoch;
}



static bool mapped_register(uint64_t root, uint64_t alias, uint64_t physical)
{
    struct vmm_alias_observation a;
    return vmm_diagnostic_kernel_alias(root, alias, physical, 1, 39, &a, NULL) &&
           a.pages == 1 && a.leaves == 1 && a.leaf_sizes == 1 && a.pat_index == 2 &&
           a.writable == 1 && !a.user && a.no_execute == 1;
}

struct traffic_check {
    uint64_t begin, last, epoch;
};

static bool traffic_live(struct traffic_check *check)
{
    if (!page_pinned(borrow.publication) ||
        borrow.traffic.held_epoch(borrow.transfer,borrow.publication)!=check->epoch) return false;
    uint64_t now=borrow.transfer->io.now(borrow.transfer->io.ctx);
    if (!now || now==UINT64_MAX || now<check->last ||
        (borrow.publication->busy && (now<borrow.publication->phase_us ||
         now-borrow.publication->phase_us>SCANOUT_PUBLISH_DEADLINE_US)) ||
        now-check->begin>=BDW_TRAFFIC_BLOCK_US) return false;
    check->last=now;
    return page_pinned(borrow.publication) &&
           borrow.traffic.held_epoch(borrow.transfer,borrow.publication)==check->epoch;
}

static bool read_traffic(void *ctx,uint32_t offset,uint32_t *word)
{
    struct traffic_check *check=ctx;
    *word=UINT32_MAX;
    return traffic_live(check) && borrow.traffic.read(borrow.transfer,offset,word) &&
           *word!=UINT32_MAX &&
           /* Every reported reset reason is foreign to a reset-free store. */
           (offset != 0x40d0 || !(*word & 0xff00u)) && traffic_live(check);
}

static bool select_traffic_l3(void *ctx,uint32_t from,uint32_t to)
{
    (void)ctx;
    return borrow.traffic.select_l3(borrow.transfer,from,to)==GT_WRITE_DONE;
}

static bool l3_flush_covers_all_lines(struct traffic_check *check)
{
    struct bdw_traffic_sample sample={.ctx=check,.read=read_traffic};
    return intel_bdw_traffic_l3_policy(&sample,select_traffic_l3);
}

/* Keep both the queued scanout and the actual scanout on the inherited
 * surface. SURF bit 3 records the previous flip source, not an address. */
static bool original_plane(struct traffic_check *check)
{
    uint32_t control, programmed, live, cursor, sprite, strap;
    if (borrow.firmware && (!read_traffic(check,0x42014,&strap) || !intel_bdw_air_wireless_video_disabled(strap) ||
                            !read_traffic(check,0x70080,&cursor) || (cursor&63u) ||
                            !read_traffic(check,0x70280,&sprite) || (sprite>>31))) return false;
    if (!read_traffic(check,0x70180,&control) || !(control & (1u<<31)) ||
        !read_traffic(check,0x7019c,&programmed) || !read_traffic(check,0x701ac,&live) ||
        (live & 4095u) || (programmed & ~8u)!=live || live>=borrow.transfer->manifest.fence_end)
        return false;
    if (borrow.plane_sampled)
        return control==borrow.plane_control && live==borrow.live_surface;
    borrow.plane_control=control;
    borrow.live_surface=live;
    borrow.plane_sampled=true;
    return true;
}

static bool acquire_traffic(struct traffic_check *check)
{
    struct bdw_traffic_sample sample={.ctx=check,.read=read_traffic,.l3_after_engines=true};
    if (!original_plane(check) || !l3_flush_covers_all_lines(check) ||
        !intel_bdw_traffic_open(&sample) || !traffic_live(check) ||
        *borrow.entry!=borrow.publication->before[0]) return false;
    uint64_t requested_at = check->last, epoch = 0;
    enum intel_gt_write issued=borrow.traffic.request(borrow.transfer,borrow.publication,&epoch);
    if (issued!=GT_WRITE_DONE || !epoch) return false;
    borrow.block_epoch=check->epoch=epoch;
    for (unsigned n=0;n<GT_ACCESS_POLL_CAP;++n) {
        bool drained;
        if (!intel_bdw_traffic_poll(&sample,&drained)) return false;
        if (drained && check->last > requested_at) return true;
    }
    return false;
}

static bool release_page_hold(const struct scanout_publication *p)
{
    if (borrow.retiring || borrow.publication!=p || !p->busy || p->state!=PUB_RELEASING)
        return false;
    /* Provider calls can reenter. Consume this retirement before consulting
     * the hold or clock, including when either callback reports uncertainty. */
    borrow.retiring=true;
    if (!page_hold_live(p)) return false;
    uint64_t now=borrow.transfer->io.now(borrow.transfer->io.ctx);
    struct traffic_check check={now,now,borrow.block_epoch};
    if (!now || now < p->last_us || !original_plane(&check) ||
        !l3_flush_covers_all_lines(&check) || !intel_bdw_traffic_still_blocked(&check, read_traffic) ||
        !traffic_live(&check) || *borrow.entry!=p->before[0]) return false;
    uint64_t released_at = check.last;
    if (borrow.traffic.release(borrow.transfer,borrow.publication,borrow.block_epoch)!=GT_WRITE_DONE)
        return false;
    check.epoch=0;
    struct bdw_traffic_sample sample={.ctx=&check,.read=read_traffic};
    for (unsigned n=0;n<GT_ACCESS_POLL_CAP;++n) {
        /* A failed read or owner check is terminal. An asynchronous release
         * may take time to reach all six clients and five engines. */
        bool open;
        if (!bdw_traffic_reopened(&sample,&open)) return false;
        if (!open || check.last == released_at) continue;
        if (!p->io.guard(p->io.ctx) || !original_plane(&check) ||
            !traffic_live(&check) || *borrow.entry!=p->before[0] ||
            !vmm_reserved_guard_unpin_io_page(
                borrow.guard,borrow.root,borrow.aperture,&borrow)) return false;
        borrow.transfer->device_publication=NULL;
        borrow=(struct page_borrow){0};
        return intel_bdw_bcs_port_release(&borrow);
    }
    return false;
}

static bool store_page(struct scanout_memory *m, const struct scanout_memory_token *token,
                                      struct scanout_transfer *t, const struct scanout_transfer_token *grant,
                                      const struct scanout_interval *firmware, const struct bdw_stolen_layout *layout,
                                      struct intel_bdw_scanout_traffic traffic, const struct vmm_reserved_guard *cpu_guard, uint64_t root, uint64_t alias, uint32_t index, uint64_t value)
{
    uint64_t original;
    bool active = firmware ? intel_bdw_scanout_owned_page_store_active(m,token,t,firmware,layout,index) :
                             intel_bdw_scanout_page_store_active(m,token,t,index);
    if (!root || !alias || (alias & 4095) || !active ||
        !scanout_transfer_original(t, grant, index, &original)) return false;

    struct scanout_publication *p = &m->publication;
    bool restore = p->state == PUB_RESTORING;
    struct intel_bdw_ggtt_page entry;
    if (!intel_bdw_ggtt_plan_entry(&t->manifest, index, m->physical, &entry) ||
        entry.original != original || (original & 4095) != 1 || original >> 39 ||
        !(original & ~4095ull) || (original & ~4095ull) == m->physical ||
        t->manifest.mmio > UINT64_MAX - entry.mmio_offset) return false;

    uint64_t address = t->manifest.mmio + entry.mmio_offset;
    uint64_t physical = address & ~4095ull;
    volatile uint64_t *reg = (volatile uint64_t *)(uintptr_t)(alias + (address & 4095u));
    if (!m->allocator.validate || !m->allocator.validate(m->allocator.ctx, entry.physical, 1) ||
        !(firmware ? intel_cache_probe_owned_pte_uc(physical) : intel_cache_probe_uc_page(physical)) ||
        !mapped_register(root, alias, physical)) return false;

    /* Charge the alias and cache checks to the original publication deadline.
     * Recheck the operation and saved owner after the last provider callback. */
    uint64_t fresh;
    if (!traffic.invalidate_ggtt || !traffic.held_epoch || !traffic.read || !traffic.request || !traffic.release || !traffic.select_l3 ||
        !scanout_transfer_check(t,grant)) return false;
    if (restore && (borrow.transfer!=t || !page_hold_live(p) ||
        borrow.traffic.invalidate_ggtt!=traffic.invalidate_ggtt ||
        borrow.traffic.held_epoch!=traffic.held_epoch || borrow.traffic.read!=traffic.read ||
        borrow.traffic.request!=traffic.request || borrow.traffic.release!=traffic.release ||
        borrow.traffic.select_l3!=traffic.select_l3)) return false;
    uint64_t offset = (uint64_t)index * 4096;
    if (t->manifest.aperture > UINT64_MAX - offset || !cpu_guard) return false;
    uint64_t aperture = t->manifest.aperture + offset;
    if (restore) {
        if (borrow.publication != p || borrow.epoch != p->epoch || borrow.guard != cpu_guard ||
            borrow.guard_epoch != cpu_guard->epoch || borrow.root != root || borrow.alias != alias ||
            borrow.aperture != aperture || borrow.entry != reg || borrow.firmware != firmware || borrow.layout != layout ||
            !vmm_reserved_guard_register_pinned(cpu_guard, root, aperture, physical, alias, &borrow))
            return false;
    } else {
        if (p->hold_live || p->release_hold || borrow.publication || t->device_publication ||
            !intel_bdw_bcs_port_claim(&borrow)) return false;
        if (!vmm_reserved_guard_pin_register(cpu_guard, root, aperture, physical, alias, &borrow)) {
            intel_bdw_bcs_port_release(&borrow);
            return false;
        }
        borrow = (struct page_borrow){.publication=p,.guard=cpu_guard,.epoch=p->epoch,.guard_epoch=cpu_guard->epoch,
            .root=root,.aperture=aperture,.alias=alias,.reg=physical,.entry=reg,.firmware=firmware,.layout=layout,.transfer=t,.traffic=traffic,.transfer_epoch=t->epoch};
        t->device_publication=p;
        p->hold_live=page_hold_live;
        p->release_hold=release_page_hold;
    }
    uint64_t start=t->io.now(t->io.ctx);
    if (!start || start<t->last_us || start<p->phase_us || start-p->phase_us>SCANOUT_PUBLISH_DEADLINE_US)
        return false;
    struct traffic_check check={start,start,borrow.block_epoch};
    if (!restore && !acquire_traffic(&check)) return false;
    if (!original_plane(&check) || !l3_flush_covers_all_lines(&check) ||
        !intel_bdw_traffic_still_blocked(&check, read_traffic) || !mapped_register(root, alias, physical))
        return false;
    borrow.drained=true;
    if (!traffic_live(&check) ||
        !vmm_reserved_guard_register_pinned(cpu_guard, root, aperture, physical, alias, &borrow)) return false;
    uint64_t expected = restore ? entry.replacement : original;
    if (*reg != expected) return false;
    uint32_t posted;
    if (!read_traffic(&check, INTEL_GGTT_INVALIDATE_REGISTER, &posted) || posted) return false;
    uint64_t now = t->io.now(t->io.ctx);
    if (!(firmware ? intel_bdw_scanout_owned_page_store_active(m,token,t,firmware,layout,index) :
                     intel_bdw_scanout_page_store_active(m,token,t,index)) ||
        !scanout_transfer_original(t, grant, index, &fresh) || fresh != original ||
        m->physical != entry.physical || t->manifest.mmio != address - entry.mmio_offset ||
        restore != (p->state == PUB_RESTORING) || p->before[0] != original || p->after[0] != entry.replacement ||
        !scanout_space_verify_original(m->space, &p->range, 0, original) ||
        value != (restore ? original : entry.replacement) || t->last_us < p->last_us ||
        t->last_us < p->phase_us || now < t->last_us || now<check.last ||
        now - p->phase_us > SCANOUT_PUBLISH_DEADLINE_US || now-check.begin >= BDW_TRAFFIC_BLOCK_US) return false;

    /* Pinned UC alias on x86-64. Compare immediately before the single
     * aligned QWord store. A changed entry is left to its original owner. */
    if (!original_plane(&check) || !intel_bdw_traffic_still_blocked(&check, read_traffic) ||
        p->hold_live != page_hold_live || !page_hold_live(p)) return false;
    if (firmware && !intel_bdw_scanout_owned_page_store_active(m,token,t,firmware,layout,index)) return false;
    if (intel_bdw_ggtt_exchange(reg, expected, value) != GT_WRITE_DONE || !original_plane(&check) ||
        !intel_bdw_traffic_still_blocked(&check, read_traffic)) return false;
    /* This WO register always reads zero. The read orders the preceding
     * System Agent request. Engine and cache retirement have their own proof. */
    if (borrow.traffic.invalidate_ggtt(t, p, check.epoch, INTEL_GGTT_INVALIDATE_REGISTER, 1) != GT_WRITE_DONE) return false;
    return read_traffic(&check, INTEL_GGTT_INVALIDATE_REGISTER, &posted) && !posted &&
           original_plane(&check) && intel_bdw_traffic_still_blocked(&check, read_traffic) &&
           *reg == value;
}

bool intel_bdw_scanout_store_test_page(struct scanout_memory *m,const struct scanout_memory_token *token,
        struct scanout_transfer *t,const struct scanout_transfer_token *grant,
        struct intel_bdw_scanout_traffic traffic,const struct vmm_reserved_guard *guard,
        uint64_t root,uint64_t alias,uint32_t index,uint64_t value)
{
    return store_page(m,token,t,grant,NULL,NULL,traffic,guard,root,alias,index,value);
}

bool intel_bdw_scanout_store_owned_page(struct scanout_memory *m,const struct scanout_memory_token *token,
        struct scanout_transfer *t,const struct scanout_transfer_token *grant,const struct scanout_interval *fw,
        const struct bdw_stolen_layout *layout,struct intel_bdw_scanout_traffic traffic,
        const struct vmm_reserved_guard *guard,uint64_t root,uint64_t alias,uint32_t index,uint64_t value)
{
    return fw && layout && store_page(m,token,t,grant,fw,layout,traffic,guard,root,alias,index,value);
}

static bool gpu_surface_store_live(const struct scanout_memory *m, const struct scanout_memory_token *token,
                                   const struct scanout_transfer *t, uint32_t index)
{
    const struct scanout_publication *p = &m->publication;
    const struct scanout_space_token *r = &p->range;
    const struct scanout_interval *loan = &t->interval;
    bool restoring = p->state == PUB_RESTORING;
    return m->object == m && token->object == m && token->epoch == m->epoch && token->owner == m->owner &&
        (t->state == TRANSFER_ACTIVE || (restoring && t->state == TRANSFER_CLOSING)) &&
        m->space == &t->space && m->owner == t->owner && m->busy &&
        (restoring ? m->state == MEM_GPU && m->closing : m->state == MEM_PREPARED && !m->closing) &&
        m->backing_pages >= 128 && m->backing_pages - 128 == m->layout.pages &&
        p->busy && p->object == p && p->space == &t->space && p->owner == m->owner && p->exposed &&
        (restoring || p->state == PUB_WRITING) && p->pages == m->backing_pages &&
        p->io.ctx == t->io.ctx && p->io.now == t->io.now &&
        r->object == &t->space && r->epoch == t->arena_epoch && r->first == m->range.first &&
        r->object == m->range.object && r->epoch == m->range.epoch && r->serial == m->range.serial &&
        r->slot == m->range.slot && r->pages == m->range.pages && r->pages == p->pages &&
        r->slot < SCANOUT_SPACE_LEASES &&
        t->space.leases[r->slot].use == SPACE_EXPOSED &&
        index >= r->first && index - r->first < r->pages &&
        p->writes == index - r->first + 1 + (restoring ? p->pages : 0) &&
        scanout_interval_boot_framebuffer_matches(t->manifest.mmio, t->manifest.aperture,
                                                 t->manifest.aperture_bytes, t->manifest.fence_end) &&
        scanout_interval_driver_gpu_loan_held(loan, loan->driver, loan->serial);
}

bool intel_bdw_scanout_store_gpu_entry(struct scanout_memory *m, const struct scanout_memory_token *token,
    struct scanout_transfer *t, const struct scanout_transfer_token *grant,
    const struct vmm_reserved_guard *guard, uint64_t root, uint64_t alias, uint32_t index, uint64_t value)
{
    if (!m || !token || !t || !guard || !alias || (alias & 4095) ||
        !gpu_surface_store_live(m, token, t, index) || !scanout_transfer_check(t, grant) ||
        !gpu_surface_store_live(m, token, t, index)) return false;

    struct scanout_publication *p = &m->publication;
    uint32_t offset = index - p->range.first;
    uint64_t original, frame = m->physical + (uint64_t)offset * 4096;
    struct intel_bdw_ggtt_page entry;
    if (frame < m->physical || !scanout_transfer_original(t, grant, index, &original) ||
        !intel_bdw_ggtt_plan_gpu_entry(&t->manifest, t->interval.address_pages, index, frame, &entry) ||
        original != entry.original || p->before[offset] != original || p->after[offset] != entry.replacement ||
        !scanout_space_verify_original(m->space, &p->range, offset, original) ||
        t->last_us < p->last_us || t->last_us < p->phase_us ||
        t->last_us - p->phase_us > SCANOUT_PUBLISH_DEADLINE_US ||
        t->manifest.mmio > UINT64_MAX - entry.mmio_offset) return false;

    bool restoring = p->state == PUB_RESTORING;
    uint64_t address = t->manifest.mmio + entry.mmio_offset;
    if (value != (restoring ? original : entry.replacement) ||
        !vmm_reserved_guard_writer_held(guard, root, address & ~4095ull, alias, m)) return false;

    volatile uint64_t *pte = (volatile uint64_t *)(uintptr_t)(alias + (address & 4095u));
    uint64_t expected = restoring ? entry.replacement : original;
    return intel_bdw_ggtt_exchange(pte, expected, value) == GT_WRITE_DONE;
}
