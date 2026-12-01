/* Disabled graphics-remapper drain inside the original owner's cold window.
 * The remapper receipt covers memory-side requests. It grants no GGTT lease. */
enum { PARK_DRAIN_CPD = 0xc5280000u };
static struct {
    struct intel_vtd_drain_source source;
    struct intel_vtd_drain drain;
    uint32_t policy[2];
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

static bool park_drain_live(void)
{
    const uint64_t root = gt_bootstrap_native.root, page = INTEL_VTD_DRAIN_UNIT;
    const struct intel_gt_access *g = air_park.owner;
    struct wake_adapter *a = air_park.adapter;
    uint32_t request, ack;
    uint64_t actual;
    if (!park_drain_now(&park_drain) || !air_park.active || !g || g->state != GT_ACCESS_OPENING ||
        g->idle_writes != 1 || air_park.cold_count != 1 || !wake_irq_off() ||
        !bootstrap_owner_binding() || !bootstrap_borrow_bound() || gt_bootstrap_native.epoch_calls ||
        gt_bootstrap_native.issued || bcs_stop.writes || !intel_hda_gpu_live(&joint.scope) ||
        !park_drain.mapped || park_drain.retired || !park_drain.writer ||
        !vmm_reserved_guard_writer_held(&slot_widi.guard, root, page, GT_MEMORY_VA, &park_drain) ||
        !park_drain_translation(&actual) || actual != page || !park_upper_matches() ||
        !completion_mapping(a,0) || !completion_mapping(a,1) || !completion_mapping(a,2) ||
        !park_panel_bound() || !park_pci_inhibited(a) ||
        !bootstrap_smi.reads || bootstrap_smi.fault ||
        bootstrap_smi_count(BOOT_SMI_PARK) != bootstrap_smi.first ||
        !park_always_on_raw(&request, &ack) || (request & 0xffffu) || ack)
        return false;
#ifdef SRVROS_INTEL_DISPLAY_HOST_TEST
    uint32_t core = 3;
#else
    uint32_t core = *(volatile const uint32_t *)(WAKE_VA + 8192 + 0x60);
#endif
    return (core & 7u) == 3 && park_drain.policy[0] == PARK_DRAIN_CPD && park_drain_now(&park_drain);
}

static bool park_drain_guard(void *context, const struct intel_vtd_drain_source *source)
{
    if (context != &park_drain || source != &park_drain.source) return false;
    const struct intel_vtd_drain_binding *b = &source->binding;
    return source->consumer == &park_drain.drain && b->owner == air_park.owner &&
        b->lifetime == &gt_bootstrap_native.borrow && b->root == gt_bootstrap_native.root &&
        b->epoch == slot_widi.guard.epoch && park_drain_live();
}

static bool park_drain_read(void *context, uint32_t offset, uint32_t *out)
{
    if (!out || (offset & 3u) || offset > 0x50cu ||
        !park_drain_guard(context, &park_drain.source)) return false;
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
        drain->p.writes || !park_drain_guard(context, &park_drain.source)) return GT_WRITE_NONE;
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
    if (!park_drain_live()) return false;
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
    return park_drain_live();
}

static void park_drain_report(void)
{
    const struct intel_vtd_drain *r = &park_drain.drain;
    console_printf("intel-park-dma: v=1 mapped=%u retired=%u complete=%u reason=%u uncertain=%u begin=%u end=%u reads=%u guards=%u polls=%u attempts=%u writes=%u initial=%x final=%x control0=%x control1=%x\n",
        (uint64_t)park_drain.mapped, (uint64_t)park_drain.retired, (uint64_t)r->complete,
        (uint64_t)r->reason, (uint64_t)r->p.uncertain, r->p.begin, r->end,
        (uint64_t)r->p.reads, (uint64_t)r->p.guards, (uint64_t)r->p.polls,
        (uint64_t)r->p.attempts, (uint64_t)r->p.writes, r->p.initial, r->p.final,
        (uint64_t)park_drain.policy[0], (uint64_t)park_drain.policy[1]);
}
