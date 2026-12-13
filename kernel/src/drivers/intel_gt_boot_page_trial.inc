/* Read-only qualification at the point where all five submission ports are
 * sealed, under the original reset owner and with PCI bus mastering off. */
enum { BOOT_PAGE_INDEX = GT_SECOND_SLOT + 1, BOOT_PAGE_PTE = 0x800000 + 8 * BOOT_PAGE_INDEX,
       BOOT_DRIVER_PTE = 0x800000 + 8 * BOOT_DRIVER_SLOT,
       BOOT_GPU_COMMAND_FIRST = 65536, BOOT_GPU_COMMAND_PTE = 0x800000 + 8 * BOOT_GPU_COMMAND_FIRST,
       BOOT_PAGE_MISC_CTRL0 = 0xa180, BOOT_PAGE_POWER_SLOT = 0 };
static const uint32_t boot_page_widi_regs[] = {0x8104, 0x802c, 0x8014, 0x8108, 0x8028};
static const uint32_t boot_page_tlb_regs[] = {0x40d0, 0x4278, 0x4dc0, 0x4dc4, 0x4278, 0x40d0};
static const uint32_t boot_page_pte_regs[] = {BOOT_PAGE_PTE + 4, BOOT_PAGE_PTE, BOOT_PAGE_PTE + 4};
static const uint32_t boot_page_panel_regs[] = {0x70040, 0x70180, 0x7019c, 0x701ac};
static const uint32_t boot_driver_messages[] = {0x8028, 0x8000, 0x8004, 0x8010, 0x8008, 0x800c, 0x8014, 0x8038};

enum boot_driver_close_step {
    DRIVER_CLOSE_PTE_COUNT = 1, DRIVER_CLOSE_TRAFFIC_ALIAS, DRIVER_CLOSE_PANEL_OWNER_BEFORE,
    DRIVER_CLOSE_PANEL_ALIAS_BEFORE, DRIVER_CLOSE_PANEL_CLOCK_BEFORE, DRIVER_CLOSE_PANEL_READS,
    DRIVER_CLOSE_PANEL_CONTROL, DRIVER_CLOSE_PANEL_PROGRAMMED, DRIVER_CLOSE_PANEL_LIVE,
    DRIVER_CLOSE_PANEL_ALIAS_AFTER, DRIVER_CLOSE_PANEL_OWNER_AFTER, DRIVER_CLOSE_PANEL_CLOCK_AFTER,
    DRIVER_CLOSE_FRAME_DELTA, DRIVER_CLOSE_OWNER_GUARD, DRIVER_CLOSE_SMI_AVAILABLE,
    DRIVER_CLOSE_SMI_MATCH, DRIVER_CLOSE_CLOCK, DRIVER_CLOSE_PTE_FIRST, DRIVER_CLOSE_PTE_SECOND,
    DRIVER_CLOSE_PTE_HIGH_MATCH, DRIVER_CLOSE_PTE_LOW_MATCH, DRIVER_CLOSE_PTE_ALIAS,
    DRIVER_CLOSE_ELAPSED, DRIVER_CLOSE_PHASE_LIMIT,
};

static struct {
    struct gt_display_access access;
    uint32_t widi[2][5], tlb[6], pte[3], panel[2][4], smi[2];
    uint32_t policy[2];
    uint64_t begin, end, epoch;
    unsigned stage, policy_samples;
    bool sampling;
} boot_page_preflight;

static struct {
    struct gt_display_access access, traffic;
    uint32_t words[2][3];
    uint32_t messages[2][9];
    uint32_t closing_panel[4], closing_smi;
    uint64_t begin, end;
    uint64_t first_traffic_end, pte_end, last_traffic_end, wake_us;
    unsigned wake_checks;
    unsigned samples, packets, close_attempted, close_passed, closing_panel_words;
    bool active, stable;
} boot_driver_page;

static struct {
    struct gt_display_access access;
    uint64_t claimed, sampled, pte;
    bool reading;
} boot_driver_initial;

static struct {
    struct gt_display_access access;
    uint32_t pte[3], traffic[9], panel[3];
    uint64_t begin,end;
    bool reading,complete,matched;
} boot_driver_reopen;

enum { BOOT_READER_PIPE_WORDS = 39, BOOT_READER_WORDS = BOOT_READER_PIPE_WORDS + AUX_WORDS + 5 + 6 };
static struct {
    struct gt_display_access access;
    uint32_t words[BOOT_READER_WORDS];
    uint64_t begin,end;
    bool active,complete;
} boot_reader_reopen;

#ifdef SRVROS_INTEL_GT_PAGE
#include <srvros/intel_bdw_render.h>
#define BOOT_RENDER_COUNT BDW_RENDER_PAGES
#else
#define BOOT_RENDER_COUNT GT_COMMAND_PAGES
#endif
static struct {
    struct scanout_interval interval;
    struct gt_display_access access[3];
    uint64_t begin[3], end[3], pte[3][BOOT_RENDER_COUNT];
    unsigned phase;
    bool reading, complete[3], matched;
} boot_gpu_commands;

struct boot_surface_snapshot {
    struct gt_display_access access;
    uint64_t begin, end;
    unsigned checked;
    bool complete;
};
static struct {
    struct boot_surface_snapshot sample[3];
    unsigned phase;
    bool reading;
} boot_surface_scan;
static bool boot_driver_reopen_live(void);

static bool boot_page_preflight_bound(void)
{
    return boot_page_preflight.sampling && wake_irq_off() && bootstrap_parent() && context_wp() &&
        vmm_current_address_space() == gt_bootstrap_native.root && gt_bootstrap_native.command_writes == 1 &&
        gt_bootstrap_native.pci_samples == 3 && gt_bootstrap_native.pci[2][1] == gt_bootstrap_native.pci[1][1] &&
        gt_bootstrap_native.g->engine_epoch == boot_page_preflight.epoch &&
        gt_memory.d.state == 2 && !gt_bootstrap_native.memory_child && gt_memory.d.epoch == boot_page_preflight.epoch &&
        slot_queue_matches == 1 && gt_bootstrap_native.engine_ro_mask == 31 &&
        intel_bdw_peer_ports_held(&command_slots.routes) &&
        gt_primary.complete && gt_aux.samples == 2 && !(gt_aux.blockers[0] | gt_aux.blockers[1]);
}

static bool boot_page_preflight_live(void)
{
    return boot_page_preflight_bound() && gt_slot_live();
}

#ifdef SRVROS_INTEL_GT_SCANOUT
static bool scanout_render_live(void);
#endif

static bool boot_surface_scan_live(void)
{
    if (!boot_surface_scan.reading || !display_access_pinned(&gt_bootstrap_native.g->exclusion))
        return false;
    if (!boot_surface_scan.phase)
        return gt_slot_live() && bootstrap_parent() && context_wp() && wake_irq_off() &&
               vmm_current_address_space() == gt_bootstrap_native.root &&
               gt_range.completed == 1 && gt_bootstrap_native.pci_samples == 1 &&
               !gt_bootstrap_native.command_writes && !gt_bootstrap_native.reset.object;
    return boot_surface_scan.phase == 1 ? boot_page_preflight_live() : boot_driver_reopen_live();
}

static bool boot_surface_pte_word(struct gt_display_access *access, uint32_t offset, uint32_t *value)
{
#ifdef SRVROS_INTEL_DISPLAY_HOST_TEST
    if (!intel_display_test_primary_read(offset, value)) return false;
#else
    *value = *(volatile const uint32_t *)(GT_RANGE_VA + (offset & 4095u));
#endif
    ++access->reads;
    return true;
}

struct boot_surface_batch { uint32_t first, count; };

static bool boot_surface_read_page(struct gt_display_access *access, void *context, bool (*live)(void))
{
    const struct boot_surface_batch *batch = context;
    struct boot_surface_snapshot *sample = &boot_surface_scan.sample[boot_surface_scan.phase];
    for (uint32_t i = 0; i < batch->count; ++i) {
        if (i % 64 == 0 && (!live() || !bootstrap_tick() ||
            gt_bootstrap_native.last - sample->begin > BDW_BOOT_PHASE_US)) return false;
        uint32_t high, low, again;
        uint32_t offset = 0x800000u + 8 * (batch->first + i);
        uint64_t expected = (BDW_EXISTING_PHYSICAL + 4096ull * (batch->first + i - BDW_EXISTING_SLOT)) | 1;
        if (!boot_surface_pte_word(access, offset + 4, &high) ||
            !boot_surface_pte_word(access, offset, &low) ||
            !boot_surface_pte_word(access, offset + 4, &again) ||
            high != again || ((uint64_t)high << 32 | low) != expected) return false;
#ifdef SRVROS_INTEL_GT_EARLY
        unsigned k=batch->first+i-BDW_EXISTING_SLOT;
        if (k<26 && (air_boot.seed_passes!=2 || air_boot.seed_entries[k]!=expected)) return false;
#endif
        ++sample->checked;
    }
    return true;
}

static bool boot_surface_sample(unsigned phase)
{
    struct boot_surface_snapshot *sample = &boot_surface_scan.sample[phase];
    if (sample->begin || (phase && !boot_surface_scan.sample[phase-1].complete) || !bootstrap_tick())
        return false;
    boot_surface_scan.phase = phase;
    boot_surface_scan.reading = true;
    sample->begin = gt_bootstrap_native.last;
    bool ok = true;
    const uint32_t limit = BDW_EXISTING_SLOT + BDW_EXISTING_PAGES;
    for (uint32_t first = BDW_EXISTING_SLOT; ok && first < limit;) {
        uint32_t count = 512 - (first & 511u);
        if (count > limit - first) count = limit - first;
        struct boot_surface_batch batch = {first, count};
        uint32_t page = (0x800000u + 8 * first) & ~4095u;
        ok = gt_held_alias(&sample->access, page, boot_surface_scan_live, boot_surface_read_page, &batch);
        first += count;
    }
    boot_surface_scan.reading = false;
    sample->end = gt_bootstrap_native.last;
    sample->complete = ok && sample->checked == BDW_EXISTING_PAGES &&
        sample->access.maps == boot_surface.table.pages && sample->access.retired == sample->access.maps &&
        !sample->access.mapped && sample->end > sample->begin && sample->end - sample->begin <= BDW_BOOT_PHASE_US;
    return sample->complete;
}

static bool boot_page_preflight_register(uint32_t offset)
{
    switch (offset) {
    case 0x8104: case 0x802c: case 0x8014: case 0x8108: case 0x8028:
    case 0x40d0: case 0x4278: case 0x4dc0: case 0x4dc4:
    case BOOT_PAGE_PTE: case BOOT_PAGE_PTE + 4:
        return true;
    default:
        return false;
    }
}

static bool boot_page_read(const uint32_t *registers, uint32_t *words, unsigned count)
{
    return gt_held_read_alias(&boot_page_preflight.access, registers, words, count,
                              boot_page_preflight_live, boot_page_preflight_register);
}

static bool boot_driver_check(bool closing, enum boot_driver_close_step step, bool ok)
{
    if (closing) {
        boot_driver_page.close_attempted = step;
        if (ok) boot_driver_page.close_passed = step;
    }
    return ok;
}

static bool boot_page_panel(unsigned n, bool closing)
{
    struct wake_adapter *a = gt_bootstrap_native.a;
    if (!boot_driver_check(closing,DRIVER_CLOSE_PANEL_OWNER_BEFORE,boot_page_preflight_live()) ||
        !boot_driver_check(closing,DRIVER_CLOSE_PANEL_ALIAS_BEFORE,completion_mapping(a,PIPE_WRITER_SLOT)) ||
        !boot_driver_check(closing,DRIVER_CLOSE_PANEL_CLOCK_BEFORE,bootstrap_tick())) return false;
    uint32_t panel[4];
    for (unsigned i = 0; i < 4; ++i) {
        uint32_t offset = boot_page_panel_regs[i];
#ifdef SRVROS_INTEL_DISPLAY_HOST_TEST
        if (!intel_display_test_primary_read(offset, &panel[i]))
            return boot_driver_check(closing,DRIVER_CLOSE_PANEL_READS,false);
#else
        panel[i] = *(volatile const uint32_t *)(WAKE_VA + 4096 * PIPE_WRITER_SLOT + (offset & 4095u));
#endif
        if (closing) boot_driver_page.closing_panel[boot_driver_page.closing_panel_words++] = panel[i];
    }
    const uint32_t *original = gt_primary.input.sample[1].reader[0];
    if (!boot_driver_check(closing,DRIVER_CLOSE_PANEL_READS,true) ||
        !boot_driver_check(closing,DRIVER_CLOSE_PANEL_CONTROL,panel[1] == original[0]) ||
        !boot_driver_check(closing,DRIVER_CLOSE_PANEL_PROGRAMMED,panel[2] == original[1]) ||
        !boot_driver_check(closing,DRIVER_CLOSE_PANEL_LIVE,panel[3] == original[2]) ||
        !boot_driver_check(closing,DRIVER_CLOSE_PANEL_ALIAS_AFTER,completion_mapping(a,PIPE_WRITER_SLOT)) ||
        !boot_driver_check(closing,DRIVER_CLOSE_PANEL_OWNER_AFTER,boot_page_preflight_live()) ||
        !boot_driver_check(closing,DRIVER_CLOSE_PANEL_CLOCK_AFTER,bootstrap_tick()))
        return false;
    for (unsigned i = 0; i < 4; ++i) boot_page_preflight.panel[n][i] = panel[i];
    return true;
}

/* MISC_CTRL0 is a firmware policy register in the bus reset domain.
 * CPD GO-message enablement is independent of the live GO/ACK packet. */
static bool boot_page_power_policy(void)
{
    const unsigned slot = BOOT_PAGE_POWER_SLOT;
    struct wake_adapter *a = gt_bootstrap_native.a;
    if (boot_page_preflight.policy_samples >= 2 || wake_pages[slot] != (BOOT_PAGE_MISC_CTRL0 & ~4095u) ||
        !boot_page_preflight_live() || !completion_mapping(a, slot) || !bootstrap_tick()) return false;
    uint32_t word;
#ifdef SRVROS_INTEL_DISPLAY_HOST_TEST
    if (!intel_display_test_primary_read(BOOT_PAGE_MISC_CTRL0, &word)) return false;
#else
    word = *(volatile const uint32_t *)(WAKE_VA + 4096 * slot + (BOOT_PAGE_MISC_CTRL0 & 4095u));
#endif
    if (word == UINT32_MAX || !completion_mapping(a, slot) || !boot_page_preflight_live() || !bootstrap_tick())
        return false;
    boot_page_preflight.policy[boot_page_preflight.policy_samples++] = word;
    return true;
}

static bool boot_driver_register(uint32_t offset)
{
    return offset == BOOT_DRIVER_PTE || offset == BOOT_DRIVER_PTE + 4;
}

static bool boot_initial_owner_live(void)
{
    return boot_driver_slot_held() && bootstrap_parent() &&
        wake_irq_off() && vmm_current_address_space() == gt_bootstrap_native.root && gt_slot_live() &&
        gt_range.completed == 1 && !gt_range.mapped && gt_bootstrap_native.pci_samples == 1 &&
        !gt_bootstrap_native.command_writes && !gt_bootstrap_native.reset.object;
}

static bool boot_driver_initial_live(void)
{
    return boot_driver_initial.reading && boot_initial_owner_live();
}

static bool boot_driver_reserve(void)
{
    uint64_t address = BOOT_DRIVER_SLOT * 4096ull;
    if (address < window_result.endpoint.fence_end || address >= window_result.aperture_bytes ||
        BOOT_DRIVER_SLOT <= BOOT_PAGE_INDEX || BOOT_DRIVER_SLOT < GT_COMMAND_FIRST + GT_COMMAND_PAGES ||
        boot_driver_slot_serial || !gt_slot_live() || !bootstrap_tick() ||
#ifdef SRVROS_INTEL_GT_PAGE
        !scanout_interval_claim_driver(&boot_driver_slot,&gt_bootstrap_native,result.mmio_base,window_result.aperture_base,
#else
        !scanout_interval_claim(&boot_driver_slot,result.mmio_base,window_result.aperture_base,
#endif
            window_result.aperture_bytes,window_result.endpoint.fence_end,(struct scanout_space_range){BOOT_DRIVER_SLOT,1}))
        return false;
    boot_driver_slot_serial = boot_driver_slot.serial;
    boot_driver_initial.claimed = gt_bootstrap_native.last;
    boot_driver_initial.reading = true;
    const uint32_t regs[] = {BOOT_DRIVER_PTE + 4, BOOT_DRIVER_PTE, BOOT_DRIVER_PTE + 4};
    uint32_t words[3];
    struct gt_display_access *a = &boot_driver_initial.access;
    bool sampled = gt_held_read_alias(a,regs,words,3,boot_driver_initial_live,boot_driver_register);
    boot_driver_initial.reading = false;
    if (!sampled || a->maps != 1 || a->retired != 1 || a->mapped || a->reads != 3 ||
        words[0] != words[2] || gt_bootstrap_native.last <= boot_driver_initial.claimed)
        return false;
    boot_driver_initial.pte = (uint64_t)words[0] << 32 | words[1];
    boot_driver_initial.sampled = gt_bootstrap_native.last;
#ifdef SRVROS_INTEL_GT_PAGE
    if (boot_driver_initial.pte != 0x8c001001ull || !gt_page_witness(0)) return false;
#endif
    return boot_surface_sample(0);
}

static bool boot_driver_message_register(uint32_t offset)
{
    if (offset == 0x40d0) return true;
    for (unsigned i = 0; i < sizeof(boot_driver_messages) / sizeof(boot_driver_messages[0]); ++i)
        if (offset == boot_driver_messages[i]) return true;
    return false;
}

static bool boot_driver_powered(bool (*live)(void))
{
    struct wake_adapter *a = gt_bootstrap_native.a;
    uint32_t request, ack, thread = 0;
    if (!live() || !bootstrap_tick()) return false;
    uint64_t begin = gt_bootstrap_native.last;
    unsigned guards = a->guards;
    /* One fresh census admits the adjacent reads. Never read the powered
     * thread register until both always-on words confirm the wake. */
    bool awake = wake_power_sample(a,&request,&ack,&thread) &&
        (request & 0xffffu) == 1 && ack == 1 && !(thread & 7u);
    if (boot_driver_page.active) boot_driver_page.wake_checks += a->guards - guards;
    if (!bootstrap_tick()) return false;
    if (boot_driver_page.active) boot_driver_page.wake_us += gt_bootstrap_native.last - begin;
    return awake;
}

/* Observe powered messages on each side of the exact PTE read pair. This
 * does not request traffic control or grant any rights, regardless of bits. */
static bool boot_driver_traffic(void)
{
    const uint32_t req = 0x40d0;
    unsigned n = boot_driver_page.packets;
    if (n >= 2 || !boot_driver_powered(boot_page_preflight_live)) return false;
    struct gt_display_access *a = &boot_driver_page.traffic;
    uint32_t *words = boot_driver_page.messages[n];
    if (!gt_held_read_alias(a,&req,words,1,boot_page_preflight_live,boot_driver_message_register) ||
        !gt_held_read_alias(a,boot_driver_messages,words + 1,8,boot_page_preflight_live,boot_driver_message_register) ||
        !boot_driver_powered(boot_page_preflight_live)) return false;
    ++boot_driver_page.packets;
    return true;
}

static bool boot_driver_close(void)
{
    const uint32_t *first = boot_driver_page.words[0], *second = boot_driver_page.words[1];
    if (!boot_driver_check(true,DRIVER_CLOSE_PTE_COUNT,boot_driver_page.samples == 2) ||
        !boot_driver_check(true,DRIVER_CLOSE_TRAFFIC_ALIAS,!boot_driver_page.traffic.mapped) ||
        !boot_page_panel(1,true) ||
        !boot_driver_check(true,DRIVER_CLOSE_FRAME_DELTA,
            (uint32_t)(boot_page_preflight.panel[1][0] - boot_page_preflight.panel[0][0]) <= 8) ||
        !boot_driver_check(true,DRIVER_CLOSE_OWNER_GUARD,bootstrap_guard())) return false;

    boot_driver_page.closing_smi = bootstrap_smi_count(BOOT_SMI_PIPE);
    boot_page_preflight.smi[1] = boot_driver_page.closing_smi;
    return boot_driver_check(true,DRIVER_CLOSE_SMI_AVAILABLE,!bootstrap_smi.fault) &&
        boot_driver_check(true,DRIVER_CLOSE_SMI_MATCH,boot_driver_page.closing_smi == boot_page_preflight.smi[0]) &&
        boot_driver_check(true,DRIVER_CLOSE_CLOCK,bootstrap_tick()) &&
        boot_driver_check(true,DRIVER_CLOSE_PTE_FIRST,first[0] == first[2]) &&
        boot_driver_check(true,DRIVER_CLOSE_PTE_SECOND,second[0] == second[2]) &&
        boot_driver_check(true,DRIVER_CLOSE_PTE_HIGH_MATCH,first[0] == second[0]) &&
        boot_driver_check(true,DRIVER_CLOSE_PTE_LOW_MATCH,first[1] == second[1]) &&
        boot_driver_check(true,DRIVER_CLOSE_PTE_ALIAS,!boot_driver_page.access.mapped) &&
        boot_driver_check(true,DRIVER_CLOSE_ELAPSED,gt_bootstrap_native.last > boot_driver_page.begin) &&
        boot_driver_check(true,DRIVER_CLOSE_PHASE_LIMIT,
            gt_bootstrap_native.last - boot_page_preflight.begin <= BDW_BOOT_PHASE_US);
}

static bool boot_driver_sample(void)
{
    if (!boot_driver_slot_held() || !boot_driver_initial.sampled ||
        !boot_page_preflight_live() || !bootstrap_tick())
        return false;
    static const uint32_t regs[] = {BOOT_DRIVER_PTE + 4, BOOT_DRIVER_PTE, BOOT_DRIVER_PTE + 4};
    boot_driver_page.begin = gt_bootstrap_native.last;
    boot_driver_page.active = true;
    (void)boot_driver_traffic();
    boot_driver_page.first_traffic_end = gt_bootstrap_native.last;
    for (unsigned i = 0; i < 2 && !boot_driver_page.traffic.mapped; ++i) {
        uint32_t *words = boot_driver_page.words[i];
        if (!gt_held_read_alias(&boot_driver_page.access, regs, words, 3,
                                boot_page_preflight_live, boot_driver_register))
            break;
        ++boot_driver_page.samples;
    }
    boot_driver_page.pte_end = gt_bootstrap_native.last;
    if (boot_driver_page.samples == 2 && boot_driver_page.packets == 1)
        (void)boot_driver_traffic();
    boot_driver_page.last_traffic_end = gt_bootstrap_native.last;
    boot_driver_page.active = false;
    boot_driver_page.stable = boot_driver_close();
    boot_driver_page.end = gt_bootstrap_native.last;
    return boot_driver_page.stable;
}

static bool boot_driver_reopen_live(void)
{
    return boot_driver_reopen.reading && boot_driver_page.stable && boot_driver_slot_held() &&
        independent_reopened && slot_queue_matches == 2 && gt_bootstrap_native.pci_samples == 4 &&
        gt_bootstrap_native.command_writes == 2 && gt_bootstrap_native.engine_ro_mask == 31 &&
        intel_bdw_peer_ports_held(&command_slots.routes) && context_wp() && wake_irq_off() &&
        vmm_current_address_space() == gt_bootstrap_native.root && bootstrap_parent() && gt_slot_live();
}

static bool boot_gpu_commands_held(void)
{
    return scanout_interval_held(&boot_gpu_commands.interval,result.mmio_base,window_result.aperture_base,
        window_result.aperture_bytes,window_result.endpoint.fence_end,
        (struct scanout_space_range){BOOT_GPU_COMMAND_FIRST,BOOT_RENDER_COUNT});
}

static bool boot_gpu_commands_live(void)
{
#ifdef SRVROS_INTEL_GT_PAGE
    if (!gt_render_held()) return false;
    if (boot_gpu_commands.phase==2)
        return boot_gpu_commands.reading && boot_gpu_commands_held() && boot_initial_owner_live() &&
            display_access_pinned(&gt_bootstrap_native.g->exclusion);
#endif
    return boot_gpu_commands.reading && boot_gpu_commands_held() &&
        display_access_pinned(&gt_bootstrap_native.g->exclusion) &&
        (boot_gpu_commands.phase ? boot_driver_reopen_live() : boot_page_preflight_live());
}

static bool boot_gpu_command_register(uint32_t offset)
{
    return !(offset&3u) && offset-BOOT_GPU_COMMAND_PTE<BOOT_RENDER_COUNT*8u;
}

/* Sample the proposed command range across PCI reopening. These observations
 * and the software interval withhold all hardware authority. */
static bool boot_gpu_commands_sample(unsigned phase)
{
    if (phase>2 || !bootstrap_tick() || boot_gpu_commands.begin[phase]) return false;
#ifdef SRVROS_INTEL_GT_PAGE
    if (!boot_gpu_commands_held() || (phase!=2 && !boot_gpu_commands.complete[2])) return false;
#else
    if (phase==2) return false;
    uint64_t ggtt_bytes=window_result.endpoint.ggtt_bytes;
    if (!phase && (ggtt_bytes!=backing.ggtt_bytes ||
        !scanout_interval_claim_gpu_only(&boot_gpu_commands.interval,result.mmio_base,
            window_result.aperture_base,window_result.aperture_bytes,window_result.endpoint.fence_end,
            ggtt_bytes,(struct scanout_space_range){BOOT_GPU_COMMAND_FIRST,BOOT_RENDER_COUNT}))) return false;
#endif
    if (phase==1 && !boot_gpu_commands.complete[0]) return false;
    uint32_t offsets[BOOT_RENDER_COUNT*3], words[BOOT_RENDER_COUNT*3];
    for (unsigned i=0;i<BOOT_RENDER_COUNT;i++) {
        uint32_t low=BOOT_GPU_COMMAND_PTE+i*8;
        offsets[i*3]=offsets[i*3+2]=low+4;
        offsets[i*3+1]=low;
    }
    boot_gpu_commands.phase=phase;
    boot_gpu_commands.begin[phase]=gt_bootstrap_native.last;
    boot_gpu_commands.reading=true;
    struct gt_display_access *a=&boot_gpu_commands.access[phase];
#ifdef SRVROS_INTEL_GT_PAGE
    bool sampled=result.mmio_base+BOOT_GPU_COMMAND_PTE==GT_RENDER_BAR &&
        boot_gpu_commands_live() && bootstrap_guard();
    bool (*word_live)(void)=boot_gpu_commands_live;
#ifdef SRVROS_INTEL_GT_SCANOUT
    /* Only the middle vector is inside the sealed selector interval. */
    if (!phase) word_live=scanout_render_live;
#endif
    for (unsigned i=0;sampled && i<BOOT_RENDER_COUNT*3;++i)
        sampled=boot_gpu_command_register(offsets[i]) &&
            gt_held_read(a,GT_RENDER_VA+(offsets[i]&4095),offsets[i],&words[i],word_live);
    sampled=sampled && boot_gpu_commands_live() && bootstrap_guard() && !a->maps && !a->retired;
#else
    bool sampled=gt_held_read_alias(a,offsets,words,BOOT_RENDER_COUNT*3,
                                  boot_gpu_commands_live,boot_gpu_command_register);
    sampled=sampled && a->maps==1 && a->retired==1;
#endif
    boot_gpu_commands.reading=false;
    uint64_t end=gt_bootstrap_native.last;
    boot_gpu_commands.end[phase]=end;
    if (!sampled || a->mapped || a->reads!=BOOT_RENDER_COUNT*3 ||
        end<=boot_gpu_commands.begin[phase] || end-boot_gpu_commands.begin[phase]>BDW_BOOT_PHASE_US) return false;
    for (unsigned i=0;i<BOOT_RENDER_COUNT;i++)
        if (words[i*3]!=words[i*3+2]) return false;
    for (unsigned i=0;i<BOOT_RENDER_COUNT;i++)
        boot_gpu_commands.pte[phase][i]=(uint64_t)words[i*3]<<32 | words[i*3+1];
#ifdef SRVROS_INTEL_GT_PAGE
    for (unsigned i=0;i<BOOT_RENDER_COUNT;i++)
        if (boot_gpu_commands.pte[phase][i]!=0x8c001001ull ||
            boot_gpu_commands.pte[phase][i]!=boot_gpu_commands.pte[2][i]) return false;
#endif
    boot_gpu_commands.complete[phase]=true;
    if (phase==1) {
        boot_gpu_commands.matched=true;
        for (unsigned i=0;i<BOOT_RENDER_COUNT;i++)
            boot_gpu_commands.matched &= boot_gpu_commands.pte[0][i]==boot_gpu_commands.pte[1][i];
#ifndef SRVROS_INTEL_GT_PAGE
        scanout_interval_release(&boot_gpu_commands.interval);
#endif
    }
    return true;
}

#ifdef SRVROS_INTEL_GT_PAGE
#include "intel_gt_device.inc"
#endif

static bool boot_driver_reopen_register(uint32_t offset)
{
    return boot_driver_register(offset) || boot_driver_message_register(offset) ||
        offset == 0x70180 || offset == 0x7019c || offset == 0x701ac;
}

static bool boot_reader_reopen_register(uint32_t offset)
{
    return gt_aux_offset_allowed(offset) || boot_page_preflight_register(offset);
}

static bool boot_reader_reopen_live(void)
{
    return boot_reader_reopen.active && boot_driver_reopen_live() &&
        slot_widi.scanout_physical &&
        scanout_interval_boot_framebuffer_matches(result.mmio_base,window_result.aperture_base,
            window_result.aperture_bytes,window_result.endpoint.fence_end);
}

static bool boot_reader_reopen_sample(void)
{
    struct gt_display_access *access = &boot_reader_reopen.access;
    boot_reader_reopen.begin = gt_bootstrap_native.last;
    boot_reader_reopen.active = true;
    bool ok = boot_reader_reopen_live();
    unsigned word = 0;
    for (unsigned pipe = 0; ok && pipe < 3; ++pipe) {
        uint32_t page = 0x70000 + pipe * 4096;
        unsigned slot = 10 + pipe;
        ok = wake_pages[slot] == page && completion_mapping(gt_bootstrap_native.a,slot);
        for (unsigned i = 0; ok && i < sizeof(gt_pipe_reader_regs)/sizeof(gt_pipe_reader_regs[0]); ++i) {
            uint32_t offset = gt_pipe_reader_regs[i];
            ok = gt_held_read(access,WAKE_VA + slot * 4096 + offset,page + offset,
                              &boot_reader_reopen.words[word++],boot_reader_reopen_live);
        }
        ok = ok && completion_mapping(gt_bootstrap_native.a,slot);
    }
    uint32_t *aux = boot_reader_reopen.words + BOOT_READER_PIPE_WORDS;
    ok = ok &&
        gt_held_read_alias(access,gt_aux_registers + AUX_VGA_CONTROL,aux + AUX_VGA_CONTROL,1,
            boot_reader_reopen_live,boot_reader_reopen_register) &&
        gt_held_read_alias(access,gt_aux_registers + AUX_FBC_CONTROL,aux + AUX_FBC_CONTROL,2,
            boot_reader_reopen_live,boot_reader_reopen_register) &&
        gt_held_read_alias(access,gt_aux_registers + AUX_EDP_DDI,aux + AUX_EDP_DDI,3,
            boot_reader_reopen_live,boot_reader_reopen_register) &&
        gt_held_read_alias(access,gt_aux_registers + AUX_EDP_CONFIG,aux + AUX_EDP_CONFIG,1,
            boot_reader_reopen_live,boot_reader_reopen_register) &&
        gt_held_read_alias(access,boot_page_widi_regs,aux + AUX_WORDS,5,
            boot_reader_reopen_live,boot_reader_reopen_register) &&
        gt_held_read_alias(access,boot_page_tlb_regs,aux + AUX_WORDS + 5,6,
            boot_reader_reopen_live,boot_reader_reopen_register);
    boot_reader_reopen.end = gt_bootstrap_native.last;
    boot_reader_reopen.complete = ok && access->reads == BOOT_READER_WORDS &&
        access->maps == 6 && access->retired == 6 && !access->mapped &&
        boot_reader_reopen.end > boot_reader_reopen.begin &&
        boot_reader_reopen.end - boot_reader_reopen.begin <= BDW_BOOT_PHASE_US;
    boot_reader_reopen.active = false;
    return !access->mapped && access->maps == access->retired;
}

static bool slot_boot_page_reopened(void)
{
    const uint32_t req = 0x40d0;
    const uint32_t pte[] = {BOOT_DRIVER_PTE + 4, BOOT_DRIVER_PTE, BOOT_DRIVER_PTE + 4};
    const uint32_t panel[] = {0x70180,0x7019c,0x701ac};
    struct gt_display_access *a = &boot_driver_reopen.access;
    if (boot_driver_reopen.begin || !boot_driver_slot_held() || !bootstrap_tick()) return false;
    boot_driver_reopen.begin = gt_bootstrap_native.last;
    boot_driver_reopen.reading = true;
    boot_driver_reopen.complete = boot_driver_powered(boot_driver_reopen_live) &&
        gt_held_read_alias(a,&req,boot_driver_reopen.traffic,1,boot_driver_reopen_live,boot_driver_reopen_register) &&
        gt_held_read_alias(a,boot_driver_messages,boot_driver_reopen.traffic+1,8,boot_driver_reopen_live,boot_driver_reopen_register) &&
        gt_held_read_alias(a,pte,boot_driver_reopen.pte,3,boot_driver_reopen_live,boot_driver_reopen_register) &&
        gt_held_read_alias(a,panel,boot_driver_reopen.panel,3,boot_driver_reopen_live,boot_driver_reopen_register) &&
        boot_driver_reopen_live() && bootstrap_tick();
    boot_driver_reopen.end = gt_bootstrap_native.last;
    bool commands = boot_driver_reopen.complete && boot_reader_reopen_sample() && boot_gpu_commands_sample(1) &&
                    boot_surface_sample(2);
    boot_driver_reopen.reading = false;
    boot_driver_reopen.matched = boot_driver_reopen.complete;
    for (unsigned i = 0; i < 3; ++i) {
        boot_driver_reopen.matched &= boot_driver_reopen.pte[i] == boot_driver_page.words[1][i] &&
            boot_driver_reopen.panel[i] == gt_primary.input.sample[1].reader[0][i];
    }
    if (!commands || a->mapped || a->maps != a->retired || !boot_driver_slot_held() ||
        !bootstrap_tick()) return false;
#ifdef SRVROS_INTEL_GT_PAGE
    if (!boot_driver_reopen.matched || !gt_page_witness(1) || !gt_device_return()) return false;
#else
    if (boot_gpu_commands_held()) return false;
#endif
    scanout_interval_release(&boot_driver_slot);
    boot_driver_slot_returned = !boot_driver_slot_held();
    return boot_driver_slot_returned;
}

#ifdef SRVROS_INTEL_GT_PAGE
#include "intel_gt_page_pair.inc"
#endif

static bool slot_boot_page_preflight(void)
{
    if (gt_aux.blockers[0] || gt_aux.blockers[1]) return true;
    if (boot_page_preflight.stage || !bootstrap_tick()) return false;
    boot_page_preflight.begin = gt_bootstrap_native.last;
    boot_page_preflight.epoch = gt_bootstrap_native.g->engine_epoch;
    boot_page_preflight.stage = 1;
    boot_page_preflight.sampling = true;
    boot_page_preflight.smi[0] = bootstrap_smi_count(BOOT_SMI_PIPE);
    if (!bootstrap_smi.reads || bootstrap_smi.fault || boot_page_preflight.smi[0] != bootstrap_smi.first ||
        !boot_page_power_policy() || !boot_page_panel(0,false) ||
        !boot_page_read(boot_page_widi_regs, boot_page_preflight.widi[0], 5)) goto finished;
    boot_page_preflight.stage = 2;
    if (!boot_page_read(boot_page_tlb_regs, boot_page_preflight.tlb, 6) ||
        !boot_page_read(boot_page_pte_regs, boot_page_preflight.pte, 3)) goto finished;
    boot_page_preflight.stage = 3;
    const uint32_t *pte = boot_page_preflight.pte;
    if (pte[0] != pte[2] || ((uint64_t)pte[0] << 32 | pte[1]) != gt_range.words[1][GT_RANGE_TAIL+3] ||
        !boot_page_read(boot_page_widi_regs, boot_page_preflight.widi[1], 5) || !boot_page_panel(1,false) ||
        !boot_page_power_policy()) goto finished;
    boot_page_preflight.stage = 4;
    boot_page_preflight.smi[1] = bootstrap_smi_count(BOOT_SMI_PIPE);
    if (boot_page_preflight.smi[0] != boot_page_preflight.smi[1] || !boot_page_preflight_live() ||
        boot_page_preflight.policy[0] != boot_page_preflight.policy[1] ||
        (uint32_t)(boot_page_preflight.panel[1][0] - boot_page_preflight.panel[0][0]) > 8 ||
        !bootstrap_guard() || !bootstrap_tick() || gt_bootstrap_native.last <= boot_page_preflight.begin ||
        gt_bootstrap_native.last - boot_page_preflight.begin > BDW_BOOT_PHASE_US ||
        boot_page_preflight.access.mapped || boot_page_preflight.access.maps != 4 ||
        boot_page_preflight.access.retired != 4 || boot_page_preflight.access.reads != 19) goto finished;
    boot_page_preflight.stage = 5;
    if (!boot_driver_sample()) boot_page_preflight.stage = 4;
finished:
    boot_page_preflight.end = gt_bootstrap_native.last;
    bool commands = boot_page_preflight.stage == 5 && present_progress(91,"Checking boot surface");
#ifdef SRVROS_INTEL_GT_SCANOUT
    if (commands) commands = boot_surface_sample(1) && scanout_page_checks();
#else
    if (commands) commands = boot_gpu_commands_sample(0) && boot_surface_sample(1);
#ifdef SRVROS_INTEL_GT_PAGE
    if (commands) commands = gt_page_pair();
#endif
#endif
#ifdef SRVROS_INTEL_GT_SEED_DMA
    if (commands) commands = present_progress(95,"Checking peer DMA root") &&
                             seed_dma_checkpoint(DEVICE_MEMORY_DONE);
#endif
    boot_page_preflight.sampling = false;
    return commands;
}

static void slot_boot_page_report(void)
{
#ifdef SRVROS_INTEL_GT_PAGE
    gt_device_report();
    gt_page_report();
#endif
    if (!boot_page_preflight.stage) return;
    for (unsigned n=0;n<2;n++) {
        if (!boot_gpu_commands.begin[n]) continue;
        const struct gt_display_access *gpu=&boot_gpu_commands.access[n];
        const uint64_t *pte=boot_gpu_commands.pte[n];
        console_printf("intel-boot-command-range: v=1 phase=%u first=%u epoch=%u begin=%u end=%u maps=%u retired=%u reads=%u live=%x complete=%u matched=%u p0=%x p1=%x p2=%x p3=%x p4=%x p5=%x p6=%x authority=none\n",
            (uint64_t)n,(uint64_t)BOOT_GPU_COMMAND_FIRST,boot_page_preflight.epoch,
            boot_gpu_commands.begin[n],boot_gpu_commands.end[n],(uint64_t)gpu->maps,(uint64_t)gpu->retired,
            (uint64_t)gpu->reads,gpu->mapped,(uint64_t)boot_gpu_commands.complete[n],
            (uint64_t)(n && boot_gpu_commands.matched),pte[0],pte[1],pte[2],pte[3],pte[4],pte[5],pte[6]);
    }
    const struct gt_display_access *a = &boot_page_preflight.access;
    console_printf("intel-boot-page-preflight: v=3 slot=%u stage=%u epoch=%u begin=%u end=%u smi0=%u smi1=%u maps=%u retired=%u reads=%u live=%x policy_samples=%u policy0=%x policy1=%x authority=none\n",
        (uint64_t)BOOT_PAGE_INDEX, (uint64_t)boot_page_preflight.stage, boot_page_preflight.epoch,
        boot_page_preflight.begin, boot_page_preflight.end, (uint64_t)boot_page_preflight.smi[0],
        (uint64_t)boot_page_preflight.smi[1], (uint64_t)a->maps, (uint64_t)a->retired, (uint64_t)a->reads, a->mapped,
        (uint64_t)boot_page_preflight.policy_samples, (uint64_t)boot_page_preflight.policy[0],
        (uint64_t)boot_page_preflight.policy[1]);
    if (boot_page_preflight.stage >= 3) {
        const uint32_t *t = boot_page_preflight.tlb, *p = boot_page_preflight.pte;
        console_printf("intel-boot-page-translation: v=1 gam0=%x wtcr0=%x valid0=%x valid1=%x wtcr1=%x gam1=%x high0=%x low=%x high1=%x\n",
            (uint64_t)t[0], (uint64_t)t[1], (uint64_t)t[2], (uint64_t)t[3], (uint64_t)t[4],
            (uint64_t)t[5], (uint64_t)p[0], (uint64_t)p[1], (uint64_t)p[2]);
    }
    for (unsigned n = 0; n < 2 && boot_page_preflight.stage >= 2 + n * 2; ++n) {
        const uint32_t *w = boot_page_preflight.widi[n], *p = boot_page_preflight.panel[n];
        console_printf("intel-boot-page-widi: v=1 n=%u req=%x ack=%x win=%x reset=%x gam=%x frame=%x plane=%x programmed=%x live=%x\n",
            (uint64_t)n, (uint64_t)w[0], (uint64_t)w[1], (uint64_t)w[2], (uint64_t)w[3], (uint64_t)w[4],
            (uint64_t)p[0], (uint64_t)p[1], (uint64_t)p[2], (uint64_t)p[3]);
    }
    if (boot_driver_page.begin) {
        const struct gt_display_access *driver = &boot_driver_page.access;
        const uint32_t *first = boot_driver_page.words[0], *second = boot_driver_page.words[1];
        const struct gt_display_access *traffic = &boot_driver_page.traffic;
        console_printf("intel-driver-range-preflight: v=5 slot=%u begin=%u end=%u maps=%u retired=%u reads=%u live=%x samples=%u stable=%u a0=%x a1=%x a2=%x b0=%x b1=%x b2=%x packets=%u traffic_maps=%u traffic_retired=%u traffic_reads=%u traffic_live=%x traffic0_end=%u pte_end=%u traffic1_end=%u wake_checks=%u wake_us=%u claimed=%u sampled=%u serial=%u initial=%x authority=none\n",
            (uint64_t)BOOT_DRIVER_SLOT, boot_driver_page.begin, boot_driver_page.end, (uint64_t)driver->maps,
            (uint64_t)driver->retired, (uint64_t)driver->reads, driver->mapped, (uint64_t)boot_driver_page.samples,
            (uint64_t)boot_driver_page.stable, (uint64_t)first[0], (uint64_t)first[1], (uint64_t)first[2],
            (uint64_t)second[0], (uint64_t)second[1], (uint64_t)second[2], (uint64_t)boot_driver_page.packets,
            (uint64_t)traffic->maps, (uint64_t)traffic->retired, (uint64_t)traffic->reads, traffic->mapped,
            boot_driver_page.first_traffic_end,boot_driver_page.pte_end,boot_driver_page.last_traffic_end,
            (uint64_t)boot_driver_page.wake_checks,boot_driver_page.wake_us,boot_driver_initial.claimed,
            boot_driver_initial.sampled,boot_driver_slot_serial,boot_driver_initial.pte);
        const uint32_t *panel = boot_driver_page.closing_panel;
        console_printf("intel-driver-range-close: v=1 attempted=%u passed=%u panel_words=%u frame=%x plane=%x programmed=%x live=%x smi=%u\n",
            (uint64_t)boot_driver_page.close_attempted,(uint64_t)boot_driver_page.close_passed,
            (uint64_t)boot_driver_page.closing_panel_words,(uint64_t)panel[0],(uint64_t)panel[1],
            (uint64_t)panel[2],(uint64_t)panel[3],(uint64_t)boot_driver_page.closing_smi);
        for (unsigned n = 0; n < boot_driver_page.packets; ++n) {
            const uint32_t *words = boot_driver_page.messages[n];
            console_printf("intel-driver-range-traffic: v=1 n=%u gam=%x reply=%x rcs=%x vcs0=%x vecs=%x vcs1=%x bcs=%x widi=%x l3=%x\n",
                (uint64_t)n,(uint64_t)words[0],(uint64_t)words[1],(uint64_t)words[2],(uint64_t)words[3],
                (uint64_t)words[4],(uint64_t)words[5],(uint64_t)words[6],(uint64_t)words[7],(uint64_t)words[8]);
        }
    }
    if (boot_driver_reopen.begin) {
        const struct gt_display_access *a = &boot_driver_reopen.access;
        const uint32_t *p = boot_driver_reopen.pte, *t = boot_driver_reopen.traffic, *d = boot_driver_reopen.panel;
        console_printf("intel-driver-range-reopened: v=1 slot=%u begin=%u end=%u maps=%u retired=%u reads=%u live=%x complete=%u matched=%u hi0=%x low=%x hi1=%x gam=%x reply=%x rcs=%x vcs0=%x vecs=%x vcs1=%x bcs=%x widi=%x l3=%x plane=%x programmed=%x surface=%x authority=none\n",
            (uint64_t)BOOT_DRIVER_SLOT,boot_driver_reopen.begin,boot_driver_reopen.end,(uint64_t)a->maps,
            (uint64_t)a->retired,(uint64_t)a->reads,a->mapped,(uint64_t)boot_driver_reopen.complete,
            (uint64_t)boot_driver_reopen.matched,(uint64_t)p[0],(uint64_t)p[1],(uint64_t)p[2],
            (uint64_t)t[0],(uint64_t)t[1],(uint64_t)t[2],(uint64_t)t[3],(uint64_t)t[4],(uint64_t)t[5],
            (uint64_t)t[6],(uint64_t)t[7],(uint64_t)t[8],(uint64_t)d[0],(uint64_t)d[1],(uint64_t)d[2]);
    }
    if (boot_reader_reopen.begin) {
        const struct gt_display_access *a = &boot_reader_reopen.access;
        const unsigned bytes = boot_reader_reopen.complete ? sizeof(boot_reader_reopen.words) : 0;
        char encoded[(sizeof(boot_reader_reopen.words) + 2) / 3 * 4 + 1];
        entry_requester_base64((const uint8_t *)boot_reader_reopen.words,bytes,encoded);
        console_printf("intel-driver-range-readers: v=1 slot=%u epoch=%u backing=%x begin=%u end=%u maps=%u retired=%u reads=%u live=%x complete=%u data=%s authority=none\n",
            (uint64_t)BOOT_DRIVER_SLOT,boot_page_preflight.epoch,slot_widi.scanout_physical,
            boot_reader_reopen.begin,boot_reader_reopen.end,(uint64_t)a->maps,(uint64_t)a->retired,
            (uint64_t)a->reads,a->mapped,(uint64_t)boot_reader_reopen.complete,encoded);
    }
}
