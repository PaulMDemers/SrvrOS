/* The Air split already restricts all new mappings. Close the other half:
 * reject any inherited mapping of BAR0 outside the exact UC read set, and
 * any direct CPU mapping of the physical GGTT. Never read an absent page. */
static struct {
    bool selected;
    unsigned passes, reads, fault, failed_page;
    uint32_t frames[2];
} peer_bar;

static bool peer_bar_held(struct edp_adapter *a)
{
    const struct edp_live_census *live = &peer_graphics.live;
    return peer_bar_protected() && a->read_only && !a->backing.mapped && !a->map_fault &&
        result.mmio_base == 0xc0000000 && live->guard_stage == 1 &&
        peer_graphics.guard_epoch && live->cpu_guard.epoch == peer_graphics.guard_epoch &&
        peer_trial.switch_step == 3 && peer_active_root_held() && peer_fresh_loan_held() &&
        peer_display_bars_match(a) && edp_live_census_owner(a, peer_trial.scanout.command) &&
        now(NULL) < peer_trial.scanout_limit;
}

static bool peer_bar_absent(struct edp_adapter *a, uint64_t start, unsigned pages)
{
    const struct vmm_physical_span span = {start, pages};
    struct vmm_alias_inventory inv;
    struct vmm_unmapped_detail detail = {0};
    if (!peer_bar_held(a)) return false;
    if (vmm_diagnostic_kernel_physical_unmapped(a->backing.common.cr3, &span, 1, 39,
            peer_trial.ram.ranges, peer_trial.ram.count, &inv, &detail)) return true;
    peer_bar.failed_page = (unsigned)((detail.physical > start ? detail.physical : start) >> 12);
    return false;
}

static bool peer_bar_check(struct edp_adapter *a, unsigned phase)
{
    static const uint32_t offsets[] = {
        0x41000,0x43000,0x44000,0x45000,0x46000,0x60000,0x64000,0x6f000,0x70000,
        0x7f000,0x130000,0x42000,0x48000,0x68000,0xc2000,0xc7000,0xc8000,
        0xa000,0x138000,0xffd000,0x808000,0x809000,0x80a000,0x80b000,0x100000,
        0x71000,0x72000,0xffe000,0xfff000,PEER_RENDER_PTE
    };
    _Static_assert(sizeof offsets/sizeof offsets[0] == 30, "Air BAR0 inventory");
    if (phase > 1 || peer_bar.fault || phase != peer_bar.passes) return false;
    peer_bar.fault = 1;
    const unsigned count = phase ? 29 + peer_rcs.selected : 17;
    if (a->mapped != count || !peer_bar_held(a)) return false;
    peer_bar.fault = 2;
    if (!peer_bar_absent(a, 0x8b800000, 2048)) return false;
    unsigned cursor = 0, seen = 0;
    while (cursor < 4096) {
        unsigned next = 4096, slot = count;
        for (unsigned i = 0; i < count; ++i) {
            if (a->mmio_pages[i] != offsets[i]) return false;
            unsigned page = offsets[i] >> 12;
            if (page >= cursor && page < next) { next = page; slot = i; }
        }
        peer_bar.fault = 3;
        if (next > cursor && !peer_bar_absent(a, 0xc0000000ull + cursor*4096ull, next-cursor))
            return false;
        if (slot == count) break;
        peer_bar.fault = 4;
        const struct vmm_alias_span span = {EDP_VA + slot*4096ull, 0xc0000000ull + offsets[slot], 1};
        if (!peer_bar_held(a) || !vmm_diagnostic_readonly_register_aliases(a->backing.common.cr3,
                &span, 1, 39, peer_trial.ram.ranges, peer_trial.ram.count)) {
            peer_bar.failed_page = (unsigned)(span.physical >> 12);
            return false;
        }
        cursor = next + 1;
        ++seen;
    }
    peer_bar.fault = 5;
    if (seen != count || !peer_bar_held(a)) return false;
    /* Order this CPU's stores before a UC Pipe A counter read. This cannot
     * acknowledge another requester's posted transactions or an L3 flush. */
    peer_bar_fence();
    uint32_t frame;
    if (!edp_read(a, 0x70040, &frame) || frame == UINT32_MAX || !peer_bar_held(a)) return false;
    peer_bar.frames[phase] = frame;
    ++peer_bar.passes;
    peer_bar.fault = 0;
    return true;
}

static bool peer_bar_post(struct edp_adapter *a, uint16_t held, unsigned phase)
{
    if (phase >= 3 || peer_bar.passes != 1 || peer_bar.reads != phase ||
        !peer_bar_protected() || !peer_upper_held(a, held)) return false;
    peer_bar_fence();
    if (!peer_pair_matches(a, PEER_UPPER_PTE, PEER_ROUTE_FIRST) ||
        !peer_pair_matches(a, PEER_UPPER_PTE + (BDW_EDP_BACKING_PAGES-1)*8, PEER_ROUTE_FIRST) ||
        !peer_upper_held(a, held) || !peer_bar_protected()) return false;
    ++peer_bar.reads;
    return true;
}

static void peer_bar_report(void)
{
    console_printf("intel-peer-bar: v=1 passes=%u reads=%u fault=%u page=%x frame0=%u frame1=%u peer=0 engines=0 l3=0 authority=none\n",
        (uint64_t)peer_bar.passes, (uint64_t)peer_bar.reads, (uint64_t)peer_bar.fault,
        (uint64_t)peer_bar.failed_page, (uint64_t)peer_bar.frames[0], (uint64_t)peer_bar.frames[1]);
}
