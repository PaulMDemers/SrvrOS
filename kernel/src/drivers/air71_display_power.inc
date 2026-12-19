/* Air7,1 BCS observer only. During the comparison, reuse the validated
 * pipe A reader. No new mappings or power requests within the GT lease. */
bool air71_pipe_sample(uint32_t *frame,uint32_t *plane) {
    struct wake_adapter *a=joint.wake;
    if(!a || !pch_exclusive() || !a->mapped[10] || wake_pages[10]!=0x70000 ||
       !wake_mappings_bound(a))return false;
    *frame=*(volatile const uint32_t *)(WAKE_VA+10*4096+0x40);
    *plane=*(volatile const uint32_t *)(WAKE_VA+10*4096+0x180);
    return *frame!=UINT32_MAX && *plane==air_boot.plane &&
           wake_mappings_bound(a) && pch_exclusive();
}

/* After verified AP, GPU, PCH and timer retirement. The EFI panel is
 * still running. No AUX access, IRQ status, PSR counter or forcewake.
 * Only the two already cache-qualified Broadwell display pages. */
static bool panel_owner(const struct adapter *a) {
    extern bool intel_early_clients_ready(void);
    struct package_pci_snapshot s;
    uint64_t base;
    if(!a->gpu || !intel_early_clients_ready() || !hda_irq_off() ||
       !vmm_diagnostic_sole_kernel_root(a->cr3) || !display_access_allowed() ||
       !display_present_handoff_idle() || !intel_vcs1_rolled_back() ||
       !intel_vcs1_rtc_complete() || joint_terminal() || !pch.complete ||
       pch.uncertain || pch.owed || pch.mapped || !air71_wake_recipe() ||
       !intel_boot_check(INTEL_BOOT_OBSERVER,a->gpu) ||
       bootstrap_smi_count(BOOT_SMI_START)!=air_boot.seed_smi)return false;
    package_pci_read(&s,config_read,(void *)a->gpu);
    return s.state==1 && s.id==0x16268086 && s.class_code==0x030000 &&
           (s.flags&1) && !(s.pm&3) && pci_read_config32(a->gpu,0x2c)==0x011a106b &&
           package_graphics_bar(pci_read_config32(a->gpu,16),pci_read_config32(a->gpu,20),
                                s.command,&base) && base==0xc0000000 && base==result.mmio_base;
}

static bool panel_page(struct adapter *a,bool psr,uint32_t *out,bool *clean) {
    /* HSW_SRD_CTL, HSW_SRD_STATUS or PWR_WELL_CTL1..4, WM1..3_LP,
     * WM0 A/B/C, WM1S..3S and WM_MISC. No latency mailbox.
     * Linux i915 intel_psr_regs.h and i9xx_wm_regs.h. */
    static const unsigned offsets[]={0x400,0x404,0x408,0x40c,0x108,0x10c,0x110,
                                     0x100,0x104,0x200,0x120,0x124,0x128,0x260};
    unsigned page=psr?0x64000:0x45000;
    uint64_t pa=result.mmio_base+page,old;
    struct x86_cache_snapshot cache;
    if(!panel_owner(a) || !backing_range_reserved(pa,4096) ||
       !intel_cache_probe_edp_uc_page(pa,page,result.mmio_base) ||
       !intel_cache_probe_context(&cache) || vmm_virt_to_phys(CAPTURE_VA,&old))return false;
    if(!map_page(a,0,pa)){
        *clean=!vmm_virt_to_phys(CAPTURE_VA,&old);
        return false;
    }
    bool ok=panel_owner(a) && vmm_kernel_mmio_page_matches(a->cr3,CAPTURE_VA,pa,
                                                          cache.cpu.physical_bits,false);
    for(unsigned i=0;ok && i<(psr?2u:sizeof offsets/sizeof offsets[0]);i++){
        unsigned offset=psr?0x800+i*64:offsets[i];
        out[i]=*(volatile const uint32_t *)(CAPTURE_VA+offset);
        ok=out[i]!=UINT32_MAX;
        if(!psr && i<4)ok=ok && out[i]==result.sample[1].well_after[i] && (out[i]&(1u<<30));
    }
    *clean=unmap_page(a,0) && !vmm_virt_to_phys(CAPTURE_VA,&old);
    return *clean && ok && panel_owner(a);
}

bool air71_display_power(bool *passed) {
    struct adapter a={.cr3=vmm_current_address_space()};
    if(pci_device_count()!=26){*passed=false;return true;}
    for(unsigned i=0;i<26;i++){
        const struct pci_device *d=pci_device_at(i);
        if(d && !d->bus && d->device==2 && !d->function){
            if(a.gpu){*passed=false;return true;}
            a.gpu=d;
        }
    }
    bool clean=true;
    uint64_t start=timer_monotonic_us();
    for(unsigned n=0;n<2;n++){
        uint32_t pre[14],post[14],psr[2];
        if((n && !timer_delay_us(20000)) || !panel_page(&a,false,pre,&clean) ||
           !panel_page(&a,true,psr,&clean) || !panel_page(&a,false,post,&clean)){
            *passed=false;
            return clean;
        }
        for(unsigned i=0;i<14;i++)if(pre[i]!=post[i]){*passed=false;return true;}
        uint64_t us=timer_monotonic_us()-start;
        if(us>=50000){*passed=false;return true;}
        console_printf("air71-panel-power: n=%u us=%u wells=%u,%u,%u,%u lp=%u,%u,%u psr=%u,%u retired=3\n",
            (uint64_t)n,us,(uint64_t)pre[0],(uint64_t)pre[1],(uint64_t)pre[2],(uint64_t)pre[3],
            (uint64_t)pre[4],(uint64_t)pre[5],(uint64_t)pre[6],(uint64_t)psr[0],(uint64_t)psr[1]);
        console_printf("air71-wm: n=%u wm0=%u,%u,%u sprite=%u,%u,%u misc=%u\n",
            (uint64_t)n,(uint64_t)pre[7],(uint64_t)pre[8],(uint64_t)pre[9],(uint64_t)pre[10],
            (uint64_t)pre[11],(uint64_t)pre[12],(uint64_t)pre[13]);
    }
    return true;
}
