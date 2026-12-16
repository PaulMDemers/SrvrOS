/* Air7,2 post-reset phase. The original page reservation spans both checks.
 * Serialize the selector and translation writer pins, never overlap them. */
#include <srvros/intel_peer_pci_hold.h>
#include <srvros/intel_bdw_traffic.h>

static struct {
    struct intel_peer_pci_hold pci;
    struct intel_peer_pci_function inventory[2][INTEL_AIR7_2_PCI_FUNCTIONS];
    uint64_t start, serial, elapsed;
    uint32_t masters[2], selector[2], pm[2][8], pipe[2][8];
    unsigned phase, banks, writes, rounds, pins, releases;
    bool pinned;
} page_control;

#ifdef SRVROS_INTEL_GT_PRESENT
/* present_update sampled the same monotonic clock immediately before
 * paint. An expired interval must leave the previous marker intact. */
static bool page_progress_time(unsigned *tenths)
{
    uint64_t elapsed=gt_bootstrap_native.last-page_control.start;
    if (!page_control.start || elapsed>BDW_BOOT_PHASE_US) return false;
    *tenths=elapsed/100;
    return true;
}
#endif

static bool page_control_bound(void)
{
    return page_steering && page_control.phase<2 && !gt_page.paired &&
        gt_page.mapped==1 && gt_page_view_held() && boot_driver_slot_held() &&
        page_control.serial==boot_driver_slot.serial && gt_page.epoch==boot_page_preflight.epoch &&
        boot_page_preflight_bound() && slot_queue_ports_live() && !trial_mapping_fault;
}

static bool page_clock_live(void)
{
    return page_control.start && bootstrap_tick() &&
        gt_bootstrap_native.last-page_control.start<=BDW_BOOT_PHASE_US;
}

static bool page_control_live(void)
{
    return page_control_bound() && gt_slot_live() && page_clock_live();
}

static bool page_selector_held(void)
{
    return page_control.pinned && gt_banks.mapped==3 &&
        vmm_reserved_guard_writer_held(&slot_widi.guard,gt_page.root,result.mmio_base,
                                       GT_MEMORY_VA,&page_control);
}

/* Only the initial PCI census precedes the pin. The full reservation
 * audit surrounds the inventory and each selector store, including its
 * posting read. Read-only callbacks check live pins and the same clock. */
static bool page_observer_live(bool pci)
{
#ifdef SRVROS_INTEL_GT_SCANOUT
    return page_control_bound() && gt_device_identity() &&
        ((pci && !page_control.phase && !page_control.pinned && !gt_banks.mapped) ||
         page_selector_held()) && page_clock_live();
#else
    return (pci || page_selector_held()) && page_control_live();
#endif
}

static bool page_pci_guard(void *ctx,const struct intel_peer_pci_hold *h)
{
    return ctx==&page_control && h==&page_control.pci && page_observer_live(true);
}

static uint64_t page_pci_now(void *ctx)
{
    return ctx==&page_control && bootstrap_tick() ? gt_bootstrap_native.last : 0;
}

static bool page_pci_read(void *ctx,unsigned i,struct intel_peer_pci_function *p)
{
    if (!page_pci_guard(ctx,&page_control.pci) || i>=INTEL_AIR7_2_PCI_FUNCTIONS) return false;
#ifdef SRVROS_INTEL_DISPLAY_HOST_TEST
    if (!intel_display_test_page_pci(i,p)) return false;
#else
    const struct pci_device *dev=pci_device_at(i);
    if (!dev || pci_device_count()!=INTEL_AIR7_2_PCI_FUNCTIONS) return false;
    *p=(struct intel_peer_pci_function){pci_read_config32(dev,0),
        (dev->bus<<8)|(dev->device<<3)|dev->function,pci_read_config16(dev,4),pci_read_config8(dev,14)};
#endif
    return (i!=1 || p->command==3) && page_pci_guard(ctx,&page_control.pci);
}

static bool page_bank_owner(void)
{
    return page_control_live() && page_selector_held();
}

static bool page_bank_read(void *ctx,uint32_t reg,uint32_t *value)
{
    if (ctx!=&page_control || !page_observer_live(false)) return false;
    if (reg==0x9120 || reg==0x138064) {
        unsigned slot=reg==0x9120 ? 9 : 2;
        if (wake_pages[slot]!=(reg&~4095u) || !completion_mapping(gt_bootstrap_native.a,slot)) return false;
#ifdef SRVROS_INTEL_DISPLAY_HOST_TEST
        if (!intel_display_test_primary_read(reg,value)) return false;
#else
        *value=*(volatile const uint32_t *)(WAKE_VA+slot*4096+(reg&4095));
#endif
    } else if (reg==GT_L3_SELECTOR) *value=gt_bank_read(reg);
    else if (reg==GT_L3_PM) {
        unsigned i=page_control.banks, n=page_control.phase;
        if (i>=8 || ((gt_bank_read(GT_L3_SELECTOR)>>24)&15)!=i) return false;
        uint32_t pipe=gt_bank_read(GT_L3_PIPE);
        *value=gt_bank_read(GT_L3_PM);
        if (pipe==UINT32_MAX || *value==UINT32_MAX) return false;
#ifdef SRVROS_INTEL_GT_SEED_DMA
        if (!seed_fill_sample(1+n,i)) return false;
#endif
        page_control.pipe[n][i]=pipe;
        page_control.pm[n][i]=*value;
        ++page_control.banks;
    } else return false;
    return *value!=UINT32_MAX && page_observer_live(false);
}

static bool page_bank_select(void *ctx,uint32_t from,uint32_t to)
{
    if (ctx!=&page_control || !page_bank_owner() || !gt_bank_aliases() ||
        ((from^to)&~(15u<<24)) || gt_bank_read(GT_L3_SELECTOR)!=from ||
        !bootstrap_smi_check(BOOT_SMI_ENGINE) || !page_bank_owner()) return false;
    ++page_control.writes;
#ifdef SRVROS_INTEL_DISPLAY_HOST_TEST
    intel_display_test_bank_write(to);
#else
    *(volatile uint32_t *)(GT_MEMORY_VA+GT_L3_SELECTOR)=to;
#endif
    return gt_bank_read(GT_L3_SELECTOR)==to && page_bank_owner();
}

/* Scanout never takes the diagnostic page writer. Keep one unique
 * selector mapping across the two sweeps, with the selector restored
 * and steering disabled during the intervening read-only traffic check.
 * The page diagnostic still hands off the writer between sweeps. */
#ifdef SRVROS_INTEL_GT_SCANOUT
static bool page_bank_interval_held(void)
{
    return page_control.rounds==1 && !page_steering && page_selector_held() &&
        page_control.pins==1 && !page_control.releases &&
        page_control.serial==boot_driver_slot.serial &&
        page_clock_live();
}
#endif

static bool page_control_check(unsigned n)
{
    if (n>1 || page_control.rounds!=n || page_steering || !gt_banks.restored ||
        !bootstrap_tick()) return false;
#ifdef SRVROS_INTEL_GT_SCANOUT
    const bool acquire=!n, release=n;
    if (n && !page_bank_interval_held()) return false;
#else
    const bool acquire=true, release=true;
#endif
    if (acquire && (page_control.pinned || gt_banks.mapped || !bootstrap_memory_returned())) return false;
    if (!n) {
        page_control.serial=boot_driver_slot.serial;
        page_control.start=gt_bootstrap_native.last;
    }
    page_control.phase=n;
    page_control.banks=0;
    page_steering=true;
    struct intel_peer_pci_io io={.context=&page_control,.guard=page_pci_guard,
        .read=page_pci_read,.now=page_pci_now};
    if (!page_control_live() || !slot_queue_reopen_bound() || !page_power_sample(6*n,page_control_live) ||
        !gt_observe_peers(&page_control.pci,io,INTEL_AIR7_2_PCI_FUNCTIONS,
            page_control.start+BDW_BOOT_PHASE_US,&page_control.masters[n],page_control.inventory[n]) ||
        !page_control_live())
        return false;
    for (unsigned i=0;i<INTEL_AIR7_2_PCI_FUNCTIONS;++i)
        if (!gt_inventory_matches(i,&page_control.inventory[n][i])) return false;
    if (n) for (unsigned i=0;i<INTEL_AIR7_2_PCI_FUNCTIONS;++i) {
        const struct intel_peer_pci_function *a=&page_control.inventory[0][i], *b=&page_control.inventory[1][i];
        if (a->command!=b->command || a->header!=b->header ||
            a->identity!=b->identity || a->requester!=b->requester) return false;
    }
    if (acquire) {
        if (!gt_bank_mapping(0,true) || !gt_bank_mapping(1,true) || !gt_bank_aliases() ||
            !vmm_reserved_guard_pin_writer(&slot_widi.guard,gt_page.root,result.mmio_base,
                                           GT_MEMORY_VA,&page_control)) return false;
        page_control.pinned=true;
        ++page_control.pins;
    } else if (!page_bank_owner() || !gt_bank_aliases() ||
               !present_update(94,"GPU check - banks",2) || !page_bank_owner()) return false;
    struct bdw_traffic_sample traffic={.ctx=&page_control,.read=page_bank_read};
    uint32_t end;
    if (!page_bank_read(&page_control,GT_L3_SELECTOR,&page_control.selector[n]) ||
        (n && page_control.selector[n]!=page_control.selector[0])) return false;
    bool coherent=intel_bdw_traffic_l3_policy(&traffic,page_bank_select);
    if (!page_bank_read(&page_control,GT_L3_SELECTOR,&end) || end!=page_control.selector[n])
        return false;
    if (release) {
#ifdef SRVROS_INTEL_GT_SCANOUT
        if (coherent && page_control.banks==8 &&
            (!present_update(94,"GPU check - release",3) || !page_bank_owner() ||
             !gt_bank_aliases() || gt_bank_read(GT_L3_SELECTOR)!=end)) return false;
#endif
        if (!vmm_reserved_guard_unpin_writer(&slot_widi.guard,gt_page.root,result.mmio_base,
                                            GT_MEMORY_VA,&page_control)) return false;
        page_control.pinned=false;
        ++page_control.releases;
        if (!gt_bank_mapping(1,false) || !gt_bank_mapping(0,false) ||
            !bootstrap_memory_returned()) return false;
#ifdef SRVROS_AIR71_SCANOUT
        /* Annotate the existing release step only after both mappings
         * retire. Keep the original bank clock through the closing audit. */
        if (!n || !coherent || page_control.banks!=8 || page_control.releases!=1 ||
            gt_banks.mapped || page_control.pinned || page_traffic.power_samples!=7 ||
            page_traffic.closing || present_step!=94 || bank_part!=3 ||
            !page_control_live() || !gt_device_sealed()) return false;
        char label[]="Audit first 00000us";
        uint64_t us=page_traffic.opening_us;
        if (us>BDW_BOOT_PHASE_US) return false;
        for (unsigned i=0;i<5;i++,us/=10) label[16-i]='0'+us%10;
        if (!present_paint_checked(94,label,4)) return false;
        page_traffic.closing=true;
#endif
    }
    if (!coherent ||
        page_control.banks!=8 || !page_power_sample(6*n+1,page_control_live) ||
        !slot_queue_reopen_bound() || !bootstrap_smi_check(BOOT_SMI_PIPE) || !page_control_live()) return false;
    /* The Broadwell indirect batch saves a single bank and restores it
     * by broadcast. Reject even stable, uniform but unexpected policies. */
    for (unsigned i=0;i<8;++i)
        if (page_control.pipe[n][i]!=0x40400000u ||
            page_control.pipe[n][i]!=gt_banks.pipe[i] ||
            page_control.pm[n][i]!=gt_banks.pm[i]) return false;
    if (n) {
        if (end!=page_control.selector[0]) return false;
        for (unsigned i=0;i<8;++i)
            if (page_control.pm[0][i]!=page_control.pm[1][i] ||
                page_control.pipe[0][i]!=page_control.pipe[1][i]) return false;
    }
#ifdef SRVROS_INTEL_GT_SEED_DMA
    /* Refuse activity in either sealed sweep after returning the selector. */
    if (seed_fill[1+n]) return false;
#endif
    if (!page_control_live()) return false;
    page_control.elapsed=gt_bootstrap_native.last-page_control.start;
    ++page_control.rounds;
    page_steering=false;
    return true;
}

static void page_control_report(void)
{
#ifdef SRVROS_INTEL_GT_SEED_DMA
    console_printf("intel-gt-seed-fill: v=1 inherited=%x first=%x second=%x writeback=0\n",
        (uint64_t)seed_fill[0],(uint64_t)seed_fill[1],(uint64_t)seed_fill[2]);
#endif
    console_printf("intel-gt-page-control: rounds=%u banks=%u writes=%u pinned=%u masters=%x/%x destination=0 writeback=0 authority=none\n",
        (uint64_t)page_control.rounds,(uint64_t)page_control.banks,(uint64_t)page_control.writes,
        (uint64_t)page_control.pinned,(uint64_t)page_control.masters[0],(uint64_t)page_control.masters[1]);
}
