#include <srvros/intel_bdw_traffic.h>

#ifndef SRVROS_INTEL_GT_SCANOUT
/* Pin both UC writers to the actual single-use page object while all
 * submission ports are sealed. Neither a pin nor a reset drains a peer. */
static bool gt_page_pair_held(void)
{
    const struct vmm_reserved_guard *g=&slot_widi.guard;
    if (!gt_page.paired || gt_page.mapped!=7 || !gt_page_view_held() ||
        !boot_driver_slot_held() || !boot_page_preflight_live() ||
        !gt_page.epoch || gt_page.epoch!=gt_bootstrap_native.g->engine_epoch ||
        !gt_bootstrap_native.reset.complete || !gt_bootstrap_native.post_bound ||
        !bootstrap_guard() || !bootstrap_tick()) return false;
    for (unsigned i=1;i<=2;++i)
        if (!vmm_reserved_guard_writer_held(g,gt_page.root,gt_page_pa[i],
            GT_PAGE_VA+i*4096,&gt_page.bind.page)) return false;
    ++gt_page.checks;
    return true;
}

#endif

/* Bracket the PTE reads under the profile's own pins. Even a closed
 * packet cannot establish who requested it. */
static struct {
    struct gt_display_access access;
    uint32_t words[2][14];
    unsigned count;
#ifdef SRVROS_INTEL_GT_SCANOUT
    uint32_t power[6][3];
    unsigned power_samples;
#ifdef SRVROS_AIR71_SCANOUT
    uint64_t opening_us;
    bool closing;
#endif
#endif
} page_traffic;

#ifdef SRVROS_INTEL_GT_SCANOUT
static bool page_bank_interval_held(void);

/* Inside a read-only batch no code can transfer a reservation. Check
 * the actual pins, epoch, requester state, CPU and shared deadline on
 * both sides of every word. Audit all reservations around the batch. */
static bool scanout_read_bound(void)
{
    return boot_page_preflight_bound() && !trial_mapping_fault &&
        gt_page.epoch==boot_page_preflight.epoch && gt_page.mapped==1 &&
        !gt_page.paired && !gt_page.retired && !gt_page.returned &&
        gt_page_view_held() && gt_device_identity() && slot_queue_ports_live() &&
        page_bank_interval_held();
}

static bool scanout_render_live(void)
{
    return boot_gpu_commands.reading && !boot_gpu_commands.phase &&
        page_traffic.count==1 && !page_traffic.access.mapped && scanout_read_bound();
}

/* The wake owner already has the request page at slot 8. Do not
 * create a second mapping just to bracket the 0x8000 packet. */
static bool scanout_request_live(void)
{
    return !page_traffic.access.mapped && wake_pages[8]==0x4000 &&
        scanout_read_bound() && completion_mapping(gt_bootstrap_native.a,8);
}

#endif

static bool page_traffic_live(void)
{
#ifdef SRVROS_INTEL_GT_SCANOUT
    return (!page_traffic.access.mapped || page_bank_interval_held()) &&
        !gt_page.paired && gt_page.mapped==1 && !gt_page.retired && !gt_page.returned &&
        gt_page.epoch==boot_page_preflight.epoch && gt_page_view_held() &&
        gt_device_sealed() && boot_gpu_commands_held() && boot_page_preflight_live();
#else
    return gt_page.paired && boot_page_preflight_live() &&
        gt_page.epoch==boot_page_preflight.epoch && intel_bdw_boot_window_held(&gt_page.window);
#endif
}

#ifdef SRVROS_INTEL_GT_SCANOUT
static bool park_live_endpoint(struct wake_adapter *);
static bool park_pci_inhibited(struct wake_adapter *);
static bool wake_power_raw(uint32_t *,uint32_t *,uint32_t *);
static bool page_selector_held(void);
static bool page_clock_live(void);

/* GPU bus mastering is off. Only the selector is steered in this
 * interval. Keep the complete inherited PTE/fence censuses outside
 * the pin. Each inner sample independently checks the live adapter,
 * mappings, PCI command, endpoint and SMI counter before reading. */
static bool page_power_bound(bool (*live)(void))
{
    return live() && !page_traffic.access.mapped && page_selector_held() &&
        gt_device_sealed() && !trial_mapping_fault && page_clock_live() &&
        bootstrap_smi_check(BOOT_SMI_PIPE);
}
#endif

static bool page_power_sample(unsigned index,bool (*live)(void))
{
#ifdef SRVROS_INTEL_GT_SCANOUT
    if (index!=page_traffic.power_samples || index>=8) return false;
    if (!index || index==7) {
#ifdef SRVROS_AIR71_SCANOUT
        if (!page_clock_live()) return false;
        uint64_t start=gt_bootstrap_native.last;
#endif
        if (!boot_driver_powered(live) || !page_clock_live() ||
            !bootstrap_smi_check(BOOT_SMI_PIPE)) return false;
#ifdef SRVROS_AIR71_SCANOUT
        if (!index) page_traffic.opening_us=gt_bootstrap_native.last-start;
#endif
    } else {
        struct wake_adapter *a=gt_bootstrap_native.a;
        uint32_t *v=page_traffic.power[index-1];
        if (!page_power_bound(live) || !boot_page_panel(1,false) ||
            !park_live_endpoint(a) || !park_pci_inhibited(a) ||
            !completion_mapping(a,0) || !completion_mapping(a,1) || !completion_mapping(a,2) ||
            !page_clock_live() || !bootstrap_smi_check(BOOT_SMI_PIPE) ||
            !wake_power_raw(v,v+1,v+2) || (v[0]&0xffffu)!=1 || v[1]!=1 ||
            (v[2]&7u) || !page_power_bound(live)) return false;
    }
    ++page_traffic.power_samples;
    return true;
#else
    (void)index;
    return boot_driver_powered(live);
#endif
}

static bool page_traffic_register(uint32_t reg)
{
    return boot_driver_message_register(reg) || reg==0x8108 || reg==0x8040;
}

static bool page_traffic_read(unsigned phase)
{
    static const uint32_t request=0x40d0;
    static const uint32_t regs[]={0x8028,0x8108,0x8000,0x8004,0x8008,0x800c,0x8010,
                                  0x8040,0x8014,0x8038,0x8014,0x8028};
    struct gt_display_access *a=&page_traffic.access;
    if (phase>1 || phase!=page_traffic.count || !page_power_sample(2+2*phase,page_traffic_live)) return false;
    uint32_t *v=page_traffic.words[phase];
#ifdef SRVROS_INTEL_GT_SCANOUT
    const uint64_t va=WAKE_VA+8*4096+(request&4095);
    if (!bootstrap_guard() || !gt_held_read(a,va,request,v,scanout_request_live) ||
        !gt_held_read_alias(a,regs,v+1,12,scanout_read_bound,page_traffic_register) ||
        !gt_held_read(a,va,request,v+13,scanout_request_live) || !bootstrap_guard() ||
        a->maps!=phase+1 || a->reads!=14*(phase+1) ||
#else
    if (!gt_held_read_alias(a,&request,v,1,page_traffic_live,page_traffic_register) ||
        !gt_held_read_alias(a,regs,v+1,12,page_traffic_live,page_traffic_register) ||
        !gt_held_read_alias(a,&request,v+13,1,page_traffic_live,page_traffic_register) ||
#endif
        !page_power_sample(3+2*phase,page_traffic_live) || a->mapped || a->maps!=a->retired ||
        v[0]!=v[13] || v[1]!=v[12] || ((v[9]^v[11])&0x11) || (v[10]&3)) return false;
    /* No GO or writeback transaction was issued here. Treat a flush
     * acknowledgement or a reset in progress as foreign activity. */
    if ((v[2]&BDW_RST_FLOW_RESET_ACKS) || (v[0]&BDW_GAM_CLIENTS)!=BDW_GAM_CLIENTS ||
        (v[1]&BDW_GAM_CLIENTS)!=BDW_GAM_CLIENTS || !(v[9]&0x10)) return false;
    for (unsigned i=3;i<=7;++i) if (v[i]&0x20) return false;
    ++page_traffic.count;
    return true;
}

static bool page_control_check(unsigned phase);
static void page_control_report(void);

#ifdef SRVROS_INTEL_GT_SCANOUT
/* Slot 16385 is never rebound by this driver. Keep its two read-only
 * observations and bracket the pinned render vector with both traffic,
 * panel, PCI and bank sweeps. The display writer will check its own PTEs
 * and invalidation register before enabling the requester. */
static bool scanout_page_checks(void)
{
    if (gt_page.epoch || gt_page.samples!=1 || !boot_driver_page.stable ||
        !boot_driver_slot_held() || !boot_page_preflight_live() ||
        boot_driver_initial.pte!=0x8c001001ull || backing.pte[0]!=boot_driver_initial.pte ||
        boot_driver_page.words[1][0] || boot_driver_page.words[1][1]!=boot_driver_initial.pte)
        return false;
    gt_page.epoch=boot_page_preflight.epoch;
    if (!page_traffic_live() || !present_progress(92,"GPU check - banks") ||
        !page_control_check(0) || !page_bank_interval_held() ||
        !present_update(93,"GPU check - traffic",1) ||
        !boot_page_panel(1,false) || !page_traffic_read(0) ||
        !page_bank_interval_held() || !present_update(93,"GPU check - traffic",2) ||
        !boot_gpu_commands_sample(0) ||
        !page_bank_interval_held() || !present_update(93,"GPU check - traffic",3) ||
        !page_traffic_read(1) ||
        !page_bank_interval_held() || !present_update(93,"GPU check - traffic",4) ||
        !boot_page_panel(1,false) || !bootstrap_smi_check(BOOT_SMI_PIPE) ||
        !page_traffic_live() || !page_bank_interval_held() ||
        !present_update(94,"GPU check - PCI",1) ||
        !page_control_check(1) || page_traffic.power_samples!=8 || !page_traffic_live()) return false;
    gt_page.returned=true;
    return true;
}
#else
static bool gt_page_pair(void)
{
    const struct vmm_reserved_guard *g=&slot_widi.guard;
    if (gt_page.epoch || gt_page.samples!=1 || !boot_driver_page.stable ||
        !boot_page_preflight_live() || !boot_driver_slot_held() ||
        !gt_page_view_held() || !bootstrap_guard() || !bootstrap_tick() ||
        boot_driver_initial.pte!=0x8c001001ull || backing.pte[0]!=boot_driver_initial.pte ||
        boot_driver_page.words[1][0] || boot_driver_page.words[1][1]!=boot_driver_initial.pte ||
        result.mmio_base+BOOT_DRIVER_PTE!=gt_page_pa[1]+8 ||
        result.mmio_base+INTEL_GGTT_INVALIDATE_REGISTER!=gt_page_pa[2]+8) return false;
    gt_page.epoch=boot_page_preflight.epoch;
    if (!page_control_check(0) || !gt_page_alias(1,true) || !gt_page_alias(2,true) ||
        !vmm_reserved_guard_pin_writer_pair(g,gt_page.root,gt_page_pa[1],GT_PAGE_VA+4096,
            gt_page_pa[2],GT_PAGE_VA+8192,&gt_page.bind.page)) return false;
    gt_page.paired=true;
    if (!intel_bdw_boot_window_open(&gt_page.window,&gt_page.bind,&boot_driver_slot,g,
            gt_page.root,gt_page.epoch,GT_PAGE_VA,GT_PAGE_VA+4096,GT_PAGE_VA+8192,gt_page.words) ||
        !gt_page_pair_held() || !boot_page_panel(1,false) || !page_traffic_read(0)) return false;
    for (unsigned pass=0;pass<2;++pass) {
        uint64_t pte;
        uint32_t invalidate;
        if (!gt_page_pair_held()) return false;
#ifdef SRVROS_INTEL_DISPLAY_HOST_TEST
        if (!intel_display_test_page_pair(pass,&pte,&invalidate)) return false;
#else
        pte=*(volatile const uint64_t *)(GT_PAGE_VA+4096+8);
        invalidate=*(volatile const uint32_t *)(GT_PAGE_VA+8192+8);
#endif
        if (pte!=boot_driver_initial.pte || invalidate || !gt_page_pair_held()) return false;
    }
    if (!page_traffic_read(1) || !boot_page_panel(1,false) || !bootstrap_smi_check(BOOT_SMI_PIPE) || !gt_page_pair_held() ||
        !intel_bdw_boot_window_close(&gt_page.window) ||
        !vmm_reserved_guard_unpin_writer(g,gt_page.root,gt_page_pa[1],GT_PAGE_VA+4096,&gt_page.bind.page))
        return false;
    gt_page.paired=false;
    if (!gt_page_alias(2,false) || !gt_page_alias(1,false) ||
        !boot_page_preflight_live() || !bootstrap_guard() || !bootstrap_tick()) return false;
    if (!page_control_check(1)) return false;
    gt_page.returned=true;
    return true;
}

#endif

static void gt_page_report(void)
{
    page_control_report();
    for (unsigned n=0;n<page_traffic.count;++n) {
        const uint32_t *v=page_traffic.words[n];
        console_printf("intel-gt-page-traffic: n=%u req=%x reply=%x reset=%x rcs=%x vcs0=%x vcs1=%x bcs=%x vecs=%x idle=%x win=%x l3=%x authority=none\n",
            (uint64_t)n,(uint64_t)v[0],(uint64_t)v[1],(uint64_t)v[2],(uint64_t)v[3],(uint64_t)v[4],
            (uint64_t)v[5],(uint64_t)v[6],(uint64_t)v[7],(uint64_t)v[8],(uint64_t)v[9],(uint64_t)v[10]);
    }
    console_printf("intel-gt-page: v=1 slot=%u epoch=%u guard=%u checks=%u samples=%u paired=%u returned=%u mapped=%u retired=%u stores=%u invalidations=%u authority=none\n",
        (uint64_t)BOOT_DRIVER_SLOT,gt_page.epoch,gt_page.guard_epoch,(uint64_t)gt_page.checks,
        (uint64_t)gt_page.samples,(uint64_t)gt_page.paired,(uint64_t)gt_page.returned,
        (uint64_t)gt_page.mapped,(uint64_t)gt_page.retired,(uint64_t)gt_page.bind.page.stores,
        (uint64_t)gt_page.bind.page.invalidations);
}
