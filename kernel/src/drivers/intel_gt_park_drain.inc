/* Start the disabled graphics-remapper drain in RC6. Its status can be
 * polled awake under the original holds. The receipt grants no GGTT lease. */
enum { PARK_DRAIN_CPD = 0xc5280000u };
#define PARK_DRAIN_FRESH_INITIAL 0x0200000000000000ull
#define PARK_DRAIN_CORE_ACTIVE (1u << 31)
#define PARK_DRAIN_WAKE_REQUEST (1u << 30)
#define PARK_DRAIN_CORE_WISH (0xffu << 8)
#define PARK_DRAIN_CORE_RFO (1u << 23)
enum park_drain_check {
    PARK_DMA_BINDING = 1, PARK_DMA_ENTRY_CLOCK, PARK_DMA_PARK, PARK_DMA_OWNER,
    PARK_DMA_HDA, PARK_DMA_WRITER, PARK_DMA_ALIAS, PARK_DMA_UPPER,
    PARK_DMA_WAKE_ALIAS, PARK_DMA_PIPE, PARK_DMA_PCI, PARK_DMA_SMI,
    PARK_DMA_FORCEWAKE, PARK_DMA_RC6, PARK_DMA_POLICY, PARK_DMA_EXIT_CLOCK, PARK_DMA_INITIAL,
};
enum park_drain_path {
    PARK_DMA_ENTER = 1, PARK_DMA_GUARD, PARK_DMA_READ, PARK_DMA_WRITE, PARK_DMA_CLOSE,
};
static struct {
    struct intel_vtd_drain_source source;
    struct intel_vtd_drain drain;
    uint32_t policy[2];
    uint32_t core_before, core_awake, core_after;
    uint64_t awake_at;
    struct {
        enum park_drain_check check;
        enum park_drain_path path;
        uint32_t offset;
        uint64_t at, observed;
    } refusal;
    bool mapped, retired, writer;
} park_drain;

static bool park_drain_translation(uint64_t *physical)
{
#ifdef SRVROS_INTEL_DISPLAY_HOST_TEST
    return intel_display_test_park_drain_translation(physical);
#else
    return vmm_virt_to_phys_in_space(gt_bootstrap_native.root, GT_MEMORY_VA, physical);
#endif
}

static bool park_drain_prepare(void)
{
    const uint64_t root = gt_bootstrap_native.root, page = INTEL_VTD_DRAIN_UNIT;
    uint64_t actual;
    unsigned mtrr, pat, effective;
    if (!park_owner(air_park.adapter, air_park.owner) || !bootstrap_guard() ||
        !slot_widi_live() || park_drain_translation(&actual) ||
        !park_pci_inhibited(air_park.adapter) ||
        !x86_cache_page(&gt_bootstrap_native.cache, page, 2, &mtrr, &pat, &effective) || effective)
        return false;
    park_drain.policy[0] = park_policy_read(PARK_CPD);
    if (park_drain.policy[0] != PARK_DRAIN_CPD) return false;
#ifdef SRVROS_INTEL_DISPLAY_HOST_TEST
    bool installed = intel_display_test_park_drain_map(page);
#else
    if (!dma_resource() || (!dma_resource_declared && !dma_table_current()) ||
        dma_result.topology.unit != page) return false;
    bool installed = vmm_map_page_in_space(root, GT_MEMORY_VA, page,
        VMM_PAGE_CACHE_DISABLE | VMM_PAGE_NO_EXECUTE | VMM_PAGE_WRITABLE);
#endif
    if (!park_drain_translation(&actual)) {
        if (installed) air_park.adapter->uncertain = true;
        return false;
    }
    if (actual != page) {
        air_park.adapter->uncertain = true;
        return false;
    }
    park_drain.mapped = true;
    if (!installed) return false;
    park_drain.writer = vmm_reserved_guard_pin_writer(&slot_widi.guard, root, page,
        GT_MEMORY_VA, &park_drain);
    return park_drain.writer && bootstrap_guard();
}

static bool park_drain_retire(void)
{
    if (!park_drain.mapped) return true;
    const uint64_t root = gt_bootstrap_native.root, page = INTEL_VTD_DRAIN_UNIT;
    uint64_t actual;
    if (park_drain.retired || !park_drain_translation(&actual) || actual != page ||
        !park_owner(air_park.adapter, air_park.owner) || !bootstrap_guard() ||
        !park_pci_inhibited(air_park.adapter) || !slot_widi_live()) return false;
    park_drain.policy[1] = park_policy_read(PARK_CPD);
    if (park_drain.policy[1] != park_drain.policy[0]) air_park.sampled = false;
    if (park_drain.writer && !vmm_reserved_guard_unpin_writer(&slot_widi.guard, root, page,
        GT_MEMORY_VA, &park_drain)) return false;
    park_drain.writer = false;
#ifdef SRVROS_INTEL_DISPLAY_HOST_TEST
    bool released = intel_display_test_park_drain_unmap(&actual);
#else
    bool released = vmm_unmap_page_in_space(root, GT_MEMORY_VA, &actual);
#endif
    park_drain.retired = released && actual == page && !park_drain_translation(&actual);
    return park_drain.retired;
}

static uint64_t park_drain_now(void *context)
{
    uint64_t at = timer_monotonic_us();
    return context == &park_drain && at >= air_park.poll_origin_us &&
        at - air_park.poll_origin_us < BDW_TRAFFIC_BLOCK_US ? at : 0;
}

static bool park_drain_refuse(enum park_drain_path path, uint32_t offset,
                             enum park_drain_check check, uint64_t observed)
{
    if (!park_drain.refusal.check) {
        park_drain.refusal.check = check;
        park_drain.refusal.path = path;
        park_drain.refusal.offset = offset;
        park_drain.refusal.at = timer_monotonic_us();
        park_drain.refusal.observed = observed;
    }
    return false;
}

static bool park_drain_live(enum park_drain_path path, uint32_t offset)
{
    const uint64_t root = gt_bootstrap_native.root, page = INTEL_VTD_DRAIN_UNIT;
    const struct intel_gt_access *g = air_park.owner;
    struct wake_adapter *a = air_park.adapter;
    uint32_t request = 0, ack = 0;
    uint64_t actual = 0;
    if (!park_drain_now(&park_drain))
        return park_drain_refuse(path, offset, PARK_DMA_ENTRY_CLOCK, 0);
    if (!air_park.active || !g || g->state != GT_ACCESS_OPENING ||
        g->idle_writes != 1 || air_park.cold_count != 1 || !wake_irq_off())
        return park_drain_refuse(path, offset, PARK_DMA_PARK, g ? g->state : 0);
    if (!bootstrap_owner_binding() || !bootstrap_borrow_bound() || gt_bootstrap_native.epoch_calls ||
        gt_bootstrap_native.issued || bcs_stop.writes)
        return park_drain_refuse(path, offset, PARK_DMA_OWNER, 0);
    if (!intel_hda_gpu_live(&joint.scope))
        return park_drain_refuse(path, offset, PARK_DMA_HDA, 0);
    if (!park_drain.mapped || park_drain.retired || !park_drain.writer ||
        !vmm_reserved_guard_writer_held(&slot_widi.guard, root, page, GT_MEMORY_VA, &park_drain))
        return park_drain_refuse(path, offset, PARK_DMA_WRITER, 0);
    if (!park_drain_translation(&actual) || actual != page)
        return park_drain_refuse(path, offset, PARK_DMA_ALIAS, actual);
    if (!park_upper_matches())
        return park_drain_refuse(path, offset, PARK_DMA_UPPER, 0);
    if (!completion_mapping(a,0) || !completion_mapping(a,1) || !completion_mapping(a,2))
        return park_drain_refuse(path, offset, PARK_DMA_WAKE_ALIAS, 0);
    if (!park_panel_bound())
        return park_drain_refuse(path, offset, PARK_DMA_PIPE, air_park.plane);
    if (!park_pci_inhibited(a))
        return park_drain_refuse(path, offset, PARK_DMA_PCI, 0);
    if (!bootstrap_smi.reads || bootstrap_smi.fault)
        return park_drain_refuse(path, offset, PARK_DMA_SMI, bootstrap_smi.fault);
    uint32_t smi = bootstrap_smi_count(BOOT_SMI_PARK);
    if (smi != bootstrap_smi.first)
        return park_drain_refuse(path, offset, PARK_DMA_SMI, smi);
    if (!park_always_on_raw(&request, &ack) || (request & 0xffffu) || ack)
        return park_drain_refuse(path, offset, PARK_DMA_FORCEWAKE, (uint64_t)request << 32 | ack);
#ifdef SRVROS_INTEL_DISPLAY_HOST_TEST
    uint32_t core = intel_display_test_park_drain_core();
#else
    uint32_t core = *(volatile const uint32_t *)(WAKE_VA + 8192 + 0x60);
#endif
    const struct intel_vtd_drain_progress *p = &park_drain.drain.p;
    bool issued = p->writes == 1 && !p->uncertain &&
        (p->state == VTD_DRAIN_POLLING || p->state == VTD_DRAIN_VERIFYING ||
         (path == PARK_DMA_CLOSE && p->state == VTD_DRAIN_COMPLETE));
    /* Broadwell PRM volume 12, GT_CORE_STATUS. Ignore the live activity,
     * wake request and wish fields. The rest must match the observed awake
     * state: RC0, normal CPD state, outside C3/C6 and with RFO enabled. */
    const uint32_t live_bits = PARK_DRAIN_CORE_ACTIVE | PARK_DRAIN_WAKE_REQUEST | PARK_DRAIN_CORE_WISH;
    bool awake = issued && (core & ~live_bits) == PARK_DRAIN_CORE_RFO;
    if ((core & 7u) != 3 && !awake)
        return park_drain_refuse(path, offset, PARK_DMA_RC6, core);
    if (park_drain.policy[0] != PARK_DRAIN_CPD)
        return park_drain_refuse(path, offset, PARK_DMA_POLICY, park_drain.policy[0]);
    uint64_t at = park_drain_now(&park_drain);
    if (!at) return park_drain_refuse(path, offset, PARK_DMA_EXIT_CLOCK, 0);
    if (path == PARK_DMA_WRITE) park_drain.core_before = core;
    if (issued) {
        park_drain.core_after = core;
        if (awake && !park_drain.awake_at) {
            park_drain.awake_at = at;
            park_drain.core_awake = core;
        }
    }
    return true;
}

static bool park_drain_bound(void *context, const struct intel_vtd_drain_source *source,
                             enum park_drain_path path, uint32_t offset)
{
    if (context != &park_drain || source != &park_drain.source)
        return park_drain_refuse(path, offset, PARK_DMA_BINDING, 0);
    const struct intel_vtd_drain_binding *b = &source->binding;
    if (source->consumer == &park_drain.drain && b->owner == air_park.owner &&
        b->lifetime == &gt_bootstrap_native.borrow && b->root == gt_bootstrap_native.root &&
        b->epoch == slot_widi.guard.epoch)
        return park_drain_live(path, offset);
    return park_drain_refuse(path, offset, PARK_DMA_BINDING, 0);
}

static bool park_drain_guard(void *context, const struct intel_vtd_drain_source *source)
{
    return park_drain_bound(context, source, PARK_DMA_GUARD, 0);
}

static bool park_drain_read(void *context, uint32_t offset, uint32_t *out)
{
    if (!out || (offset & 3u) || offset > 0x50cu ||
        !park_drain_bound(context, &park_drain.source, PARK_DMA_READ, offset)) return false;
#ifdef SRVROS_INTEL_DISPLAY_HOST_TEST
    return intel_display_test_park_drain_read(offset, out);
#else
    __asm__ volatile("lfence" ::: "memory");
    *out = *(volatile const uint32_t *)(GT_MEMORY_VA + offset);
    __asm__ volatile("lfence" ::: "memory");
    return true;
#endif
}

static enum intel_gt_write park_drain_write(void *context, uint32_t offset, uint32_t value)
{
    const struct intel_vtd_drain *drain = &park_drain.drain;
    if (offset != 0x50cu || value != INTEL_VTD_DRAIN_REQUEST ||
        drain->p.state != VTD_DRAIN_REQUESTING || drain->p.attempts != 1 ||
        drain->p.writes)
        return GT_WRITE_NONE;
    if (drain->p.initial != PARK_DRAIN_FRESH_INITIAL) {
        park_drain_refuse(PARK_DMA_WRITE, offset, PARK_DMA_INITIAL, drain->p.initial);
        return GT_WRITE_NONE;
    }
    if (!park_drain_bound(context, &park_drain.source, PARK_DMA_WRITE, offset))
        return GT_WRITE_NONE;
#ifdef SRVROS_INTEL_DISPLAY_HOST_TEST
    return intel_display_test_park_drain_write(offset, value);
#else
    __asm__ volatile("mfence" ::: "memory");
    *(volatile uint32_t *)(GT_MEMORY_VA + offset) = value;
    __asm__ volatile("mfence" ::: "memory");
    return GT_WRITE_DONE;
#endif
}

static void park_drain_pause(void *context)
{
    if (context == &park_drain) wake_pause(air_park.adapter);
}

static bool park_drain_cold(void)
{
    if ((air_park.cold[0].core_status & 7u) != 3 || (air_park.upper[0].core_after & 7u) != 3)
        return park_drain_refuse(PARK_DMA_ENTER, 0, PARK_DMA_RC6, air_park.upper[0].core_after);
    if (!park_drain_live(PARK_DMA_ENTER, 0)) return false;
    park_drain.source.object = &park_drain.source;
    /* The reserved writer's generation identifies this DMA lifetime. The
     * inherited engine epoch can still be zero and stays checked separately
     * by bootstrap_owner_binding(). */
    park_drain.source.binding = (struct intel_vtd_drain_binding){
        .owner = air_park.owner, .provider = &park_drain,
        .lifetime = &gt_bootstrap_native.borrow, .root = gt_bootstrap_native.root,
        .epoch = slot_widi.guard.epoch, .sequence = 1,
        .hash = INTEL_VTD_DRAIN_HASH, .unit = INTEL_VTD_DRAIN_UNIT,
        .prepare_begin = gt_bootstrap_native.begin, .gt_begin = gt_bootstrap_native.gt_origin,
        .hda_begin = gt_bootstrap_native.hda_origin, .outer_begin = gt_bootstrap_native.outer_origin,
        .vendor = 0x8086, .device = 0x1626,
    };
    const struct intel_vtd_drain_io io = {&park_drain, park_drain_guard, park_drain_read,
        park_drain_write, park_drain_now, park_drain_pause};
    const struct intel_vtd_drain *drain = &park_drain.drain;
    const bool complete = intel_vtd_drain_run(&park_drain.drain, &park_drain.source, io);
    if (!complete) {
        if (drain->p.writes || drain->p.uncertain) air_park.adapter->uncertain = true;
        return false;
    }
    return park_drain_live(PARK_DMA_CLOSE, 0);
}

static void park_drain_report(void)
{
    const struct intel_vtd_drain *r = &park_drain.drain;
    console_printf("intel-park-dma: v=4 mapped=%u retired=%u complete=%u reason=%u uncertain=%u begin=%u end=%u reads=%u guards=%u polls=%u attempts=%u writes=%u initial=%x final=%x control0=%x control1=%x check=%u path=%u offset=%x at=%u observed=%x before_core=%x awake_core=%x awake_at=%u after_core=%x\n",
        (uint64_t)park_drain.mapped, (uint64_t)park_drain.retired, (uint64_t)r->complete,
        (uint64_t)r->reason, (uint64_t)r->p.uncertain, r->p.begin, r->end,
        (uint64_t)r->p.reads, (uint64_t)r->p.guards, (uint64_t)r->p.polls,
        (uint64_t)r->p.attempts, (uint64_t)r->p.writes, r->p.initial, r->p.final,
        (uint64_t)park_drain.policy[0], (uint64_t)park_drain.policy[1], (uint64_t)park_drain.refusal.check,
        (uint64_t)park_drain.refusal.path, (uint64_t)park_drain.refusal.offset, park_drain.refusal.at,
        park_drain.refusal.observed, (uint64_t)park_drain.core_before, (uint64_t)park_drain.core_awake,
        park_drain.awake_at, (uint64_t)park_drain.core_after);
}
