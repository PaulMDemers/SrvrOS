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
    if (!gt_page_alias(1,true) || !gt_page_alias(2,true) ||
        !vmm_reserved_guard_pin_writer_pair(g,gt_page.root,gt_page_pa[1],GT_PAGE_VA+4096,
            gt_page_pa[2],GT_PAGE_VA+8192,&gt_page.bind.page)) return false;
    gt_page.paired=true;
    if (!intel_bdw_boot_window_open(&gt_page.window,&gt_page.bind,&boot_driver_slot,g,
            gt_page.root,gt_page.epoch,GT_PAGE_VA,GT_PAGE_VA+4096,GT_PAGE_VA+8192,gt_page.words) ||
        !gt_page_pair_held() || !boot_page_panel(1,false)) return false;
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
    if (!boot_page_panel(1,false) || !bootstrap_smi_check(BOOT_SMI_PIPE) || !gt_page_pair_held() ||
        !intel_bdw_boot_window_close(&gt_page.window) ||
        !vmm_reserved_guard_unpin_writer(g,gt_page.root,gt_page_pa[1],GT_PAGE_VA+4096,&gt_page.bind.page))
        return false;
    gt_page.paired=false;
    if (!gt_page_alias(2,false) || !gt_page_alias(1,false) ||
        !boot_page_preflight_live() || !bootstrap_guard() || !bootstrap_tick()) return false;
    gt_page.returned=true;
    return true;
}

static void gt_page_report(void)
{
    console_printf("intel-gt-page: v=1 slot=%u epoch=%u guard=%u checks=%u samples=%u paired=%u returned=%u mapped=%u retired=%u stores=%u invalidations=%u authority=none\n",
        (uint64_t)BOOT_DRIVER_SLOT,gt_page.epoch,gt_page.guard_epoch,(uint64_t)gt_page.checks,
        (uint64_t)gt_page.samples,(uint64_t)gt_page.paired,(uint64_t)gt_page.returned,
        (uint64_t)gt_page.mapped,(uint64_t)gt_page.retired,(uint64_t)gt_page.bind.page.stores,
        (uint64_t)gt_page.bind.page.invalidations);
}
