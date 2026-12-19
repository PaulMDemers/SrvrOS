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
 * still running. Read-only UC aliases, one at a time. No AUX access,
 * interrupt acknowledgement, PSR counter or forcewake. */
#ifdef SRVROS_AIR71_TRANSFER
static struct display_access_token well_token;
#endif
static bool panel_owner(const struct adapter *a) {
    extern bool intel_early_clients_ready(void);
    struct package_pci_snapshot s;
    uint64_t base;
    if(!a->gpu || !intel_early_clients_ready() || !hda_irq_off() ||
       !vmm_diagnostic_sole_kernel_root(a->cr3) ||
#ifdef SRVROS_AIR71_TRANSFER
       !(well_token.epoch?display_access_held(&well_token):display_access_allowed()) ||
#else
       !display_access_allowed() ||
#endif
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

/* The display well covers VGA, the other DDI buffers, audio and B/C
 * interrupt logic. IMR may legitimately contain all ones. Read IIR
 * without acknowledging it. Never infer authority to switch off. */
enum panel_group { PANEL_POWER, PANEL_EDP, PANEL_VGA, PANEL_AUDIO, PANEL_IRQ,
#ifdef SRVROS_AIR71_WPULSE
    PANEL_A, PANEL_B, PANEL_C, PANEL_TRANS_A, PANEL_EDP_DDI, PANEL_EDP_CTL,
#endif
};
static const struct {
    unsigned page,count,offset[14];
} panel_words[]={
#ifdef SRVROS_AIR71_WPULSE
    [PANEL_A]={0x70000,8,{8,0x180,0x188,0x19c,0x1a4,0x1ac,0x180,0x40}},
    [PANEL_B]={0x71000,4,{8,0x180,0x80,0x84}},
    [PANEL_C]={0x72000,4,{8,0x180,0x80,0x84}},
    [PANEL_TRANS_A]={0x60000,4,{0x400,0x1c,0,0xc}},
    [PANEL_EDP_DDI]={0x6f000,3,{0x400,0,0xc}},
    [PANEL_EDP_CTL]={0x7f000,1,{8}},
#endif
    [PANEL_POWER]={0x45000,14,{0x400,0x404,0x408,0x40c,0x108,0x10c,0x110,
                               0x100,0x104,0x200,0x120,0x124,0x128,0x260}},
    [PANEL_EDP]={0x64000,7,{0x800,0x840,0,0x100,0x200,0x300,0x400}},
    [PANEL_VGA]={0x41000,1,{0}},
    [PANEL_AUDIO]={0x65000,1,{0xc0}},
    [PANEL_IRQ]={0x44000,8,{0x410,0x414,0x418,0x41c,0x420,0x424,0x428,0x42c}},
};

static bool panel_page(struct adapter *a,enum panel_group group,uint32_t *out,bool *clean) {
    unsigned page=panel_words[group].page;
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
    for(unsigned i=0;ok && i<panel_words[group].count;i++){
        unsigned offset=panel_words[group].offset[i];
        out[i]=*(volatile const uint32_t *)(CAPTURE_VA+offset);
        ok=out[i]!=UINT32_MAX || (group==PANEL_IRQ && (i==1 || i==5));
        if(group==PANEL_POWER && i<4)ok=ok && out[i]==result.sample[1].well_after[i] && (out[i]&(1u<<30));
    }
    *clean=unmap_page(a,0) && !vmm_virt_to_phys(CAPTURE_VA,&old);
    return *clean && ok && panel_owner(a);
}

#ifdef SRVROS_AIR71_TRANSFER
#include "air71_well_transfer.inc"
struct well_map { struct adapter *a; unsigned bits; };
static bool well_owned(void *ctx) {
    struct well_map *m=ctx;
    return display_access_held(&well_token) && panel_owner(m->a) &&
           vmm_current_address_space()==m->a->cr3 &&
           vmm_kernel_mmio_page_matches(m->a->cr3,CAPTURE_VA,0xc0045000,m->bits,true);
}
static uint32_t well_load(void *ctx,unsigned index) {
    (void)ctx;
    return *(volatile const uint32_t *)(CAPTURE_VA+0x400+4*index);
}
static void well_store(void *ctx,unsigned index,uint32_t value) {
    (void)ctx;
    *(volatile uint32_t *)(CAPTURE_VA+0x400+4*index)=value;
}
static unsigned well_difference(unsigned g,const uint32_t *values) {
    static const uint32_t expected[][14]={
        [PANEL_POWER]={0xc0000000,0x40000000,0x40000000,0x40000000,0,0,0,7895096,7895096,7895096},
        [PANEL_EDP]={0,0,2147483665u,0,0,0,128},
        [PANEL_VGA]={2147494144u},
        [PANEL_AUDIO]={0},
        [PANEL_IRQ]={0,UINT32_MAX,0,0,0,UINT32_MAX,0,0}
    };
    for(unsigned i=0;i<panel_words[g].count;i++)if(values[i]!=expected[g][i])return i;
    return panel_words[g].count;
}
static bool well_expected(unsigned g,const uint32_t *values) {
    return well_difference(g,values)==panel_words[g].count;
}
static bool well_dependencies(struct adapter *a,bool *clean) {
    uint32_t values[14];
    for(unsigned n=0;n<=5;n++){
        unsigned g=n==5?PANEL_POWER:n;
        if(!panel_page(a,g,values,clean))return false;
        if(!well_expected(g,values))return false;
    }
    return true;
}

struct gate_status {
    uint32_t wake,state,global,irq,sync,corb,rirb,icis,sd[3];
    uint32_t command,response,corbsize,rirbsize,threshold;
};
static bool gate_same(const struct gate_status *a,const struct gate_status *b) {
    return a->wake==b->wake && a->state==b->state && a->global==b->global &&
           a->irq==b->irq && a->sync==b->sync && a->corb==b->corb &&
           a->rirb==b->rirb && a->icis==b->icis && a->sd[0]==b->sd[0] &&
           a->sd[1]==b->sd[1] && a->sd[2]==b->sd[2] &&
           a->command==b->command && a->response==b->response &&
           a->corbsize==b->corbsize && a->rirbsize==b->rirbsize &&
           a->threshold==b->threshold;
}
#include "air71_well_audio.inc"
#ifdef SRVROS_AIR71_VENDOR
#include "air71_display_vendor.inc"
#endif
static void gate_report(unsigned n,const struct gate_status *s) {
    console_printf("air71-gate-hda: n=%u cmd=6 pm=0 gctl=1 wake=%u state=%u global=%u irq=%u sync=%u corb=%u rirb=%u icis=%u sd=%u,%u,%u samples=2 retired=1 off=0\n",
        (uint64_t)n,(uint64_t)s->wake,(uint64_t)s->state,(uint64_t)s->global,(uint64_t)s->irq,
        (uint64_t)s->sync,(uint64_t)s->corb,(uint64_t)s->rirb,(uint64_t)s->icis,
        (uint64_t)s->sd[0],(uint64_t)s->sd[1],(uint64_t)s->sd[2]);
    console_printf("air71-display-reply: n=%u command=%u response=%u sizes=%u,%u threshold=%u reads=4 ack=0 reset=0\n",
        (uint64_t)n,(uint64_t)s->command,(uint64_t)s->response,(uint64_t)s->corbsize,
        (uint64_t)s->rirbsize,(uint64_t)s->threshold);
}
static bool well_exercise(struct adapter *a,bool *passed,bool control) {
    struct x86_cache_snapshot cache;
    struct well_record r={0};
    static struct gate_status baseline;
    struct gate_status before={0},after={0};
    bool seen=false,returned=false;
    uint64_t old,pa=0xc0045000;
    bool clean=true,verified=false;
    *passed=false;
    if(!panel_owner(a) || !display_access_acquire(0x41495257454c4cull,&well_token))return true;
    if(!well_dependencies(a,&clean))goto done;
    seen=gate_capture(a,&before,&clean);
    if(!seen || (!control && !gate_same(&before,&baseline)) ||
       !backing_range_reserved(pa,4096) ||
       !intel_cache_probe_edp_uc_page(pa,0x45000,result.mmio_base) ||
       !intel_cache_probe_context(&cache) || !panel_owner(a) ||
       vmm_virt_to_phys(CAPTURE_VA,&old))goto done;
    if(!vmm_map_page_in_space(a->cr3,CAPTURE_VA,pa,
          VMM_PAGE_NO_EXECUTE|VMM_PAGE_CACHE_DISABLE|VMM_PAGE_WRITABLE)){
        clean=!vmm_virt_to_phys(CAPTURE_VA,&old);
        goto done;
    }
    a->owned[0]=true;
    a->physical[0]=pa;
    struct well_map m={a,cache.cpu.physical_bits};
    struct well_io io={&m,well_owned,well_load,well_store};
    bool safe=true;
    if(control){
        /* Same mapping, exclusion, five checkpoints and hold. No store
         * callback available in the control. BIOS stays the only requester. */
        io.write=NULL;
        for(unsigned i=0;i<5;i++){
            r.states[i]=well_readback(&io);
            if(r.states[i]!=1 || (i==2 && !timer_delay_us(100)))break;
        }
        r.complete=r.states[4]==1 && well_readback(&io)==1;
    }else safe=air71_well_transfer(&io,&r);
    clean=unmap_page(a,0) && !vmm_virt_to_phys(CAPTURE_VA,&old) && safe;
    if(clean && well_dependencies(a,&clean) && timer_delay_us(20000))
        returned=gate_capture(a,&after,&clean);
    if(returned)verified=gate_same(&before,&after) &&
                      well_dependencies(a,&clean);
done:
    if(!clean || !display_access_release(&well_token,true))return false;
    well_token=(struct display_access_token){0};
    *passed=r.complete && verified && panel_owner(a);
    if(seen)gate_report(control?0:2,&before);
    if(returned)gate_report(control?1:3,&after);
    if(control){
        if(*passed)baseline=before;
        console_printf("air71-control: states=%u,%u,%u,%u,%u writes=%u verified=%u pass=%u\n",
            (uint64_t)r.states[0],(uint64_t)r.states[1],(uint64_t)r.states[2],(uint64_t)r.states[3],
            (uint64_t)r.states[4],(uint64_t)r.writes,(uint64_t)verified,(uint64_t)*passed);
        return true;
    }
    console_printf("air71-transfer: v=1 states=%u,%u,%u,%u,%u writes=%u restored=%u verified=%u pass=%u\n",
        (uint64_t)r.states[0],(uint64_t)r.states[1],(uint64_t)r.states[2],(uint64_t)r.states[3],
        (uint64_t)r.states[4],(uint64_t)r.writes,(uint64_t)r.restored,(uint64_t)verified,(uint64_t)*passed);
    return true;
}
#endif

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
        uint32_t pre[14],post[14],psr[7],vga,audio,irq[8];
        if((n && !timer_delay_us(20000)) || !panel_page(&a,PANEL_POWER,pre,&clean) ||
           !panel_page(&a,PANEL_EDP,psr,&clean) || !panel_page(&a,PANEL_VGA,&vga,&clean) ||
           !panel_page(&a,PANEL_AUDIO,&audio,&clean) || !panel_page(&a,PANEL_IRQ,irq,&clean) ||
           !panel_page(&a,PANEL_POWER,post,&clean)){
            *passed=false;
            return clean;
        }
        for(unsigned i=0;i<14;i++)if(pre[i]!=post[i]){*passed=false;return true;}
#ifdef SRVROS_AIR71_TRANSFER
        if(!well_expected(PANEL_POWER,pre) || !well_expected(PANEL_EDP,psr) ||
           !well_expected(PANEL_VGA,&vga) || !well_expected(PANEL_AUDIO,&audio) ||
           !well_expected(PANEL_IRQ,irq))*passed=false;
#endif
        uint64_t us=timer_monotonic_us()-start;
        if(us>=50000){*passed=false;return true;}
        console_printf("air71-panel-power: n=%u us=%u wells=%u,%u,%u,%u lp=%u,%u,%u psr=%u,%u retired=6\n",
            (uint64_t)n,us,(uint64_t)pre[0],(uint64_t)pre[1],(uint64_t)pre[2],(uint64_t)pre[3],
            (uint64_t)pre[4],(uint64_t)pre[5],(uint64_t)pre[6],(uint64_t)psr[0],(uint64_t)psr[1]);
        console_printf("air71-wm: n=%u wm0=%u,%u,%u sprite=%u,%u,%u misc=%u\n",
            (uint64_t)n,(uint64_t)pre[7],(uint64_t)pre[8],(uint64_t)pre[9],(uint64_t)pre[10],
            (uint64_t)pre[11],(uint64_t)pre[12],(uint64_t)pre[13]);
        console_printf("air71-well: n=%u vga=%u audio=%u ddi=%u,%u,%u,%u,%u writes=0\n",
            (uint64_t)n,(uint64_t)vga,(uint64_t)audio,(uint64_t)psr[2],(uint64_t)psr[3],
            (uint64_t)psr[4],(uint64_t)psr[5],(uint64_t)psr[6]);
        console_printf("air71-well-irq: n=%u b=%u,%u,%u,%u c=%u,%u,%u,%u\n",
            (uint64_t)n,(uint64_t)irq[0],(uint64_t)irq[1],(uint64_t)irq[2],(uint64_t)irq[3],
            (uint64_t)irq[4],(uint64_t)irq[5],(uint64_t)irq[6],(uint64_t)irq[7]);
    }
#ifdef SRVROS_AIR71_TRANSFER
    if(!*passed)return true;
    extern bool air71_marker(unsigned);
    *passed=false;
    if(!air71_marker(0) || !air71_marker(1))return true;
    if(!well_exercise(&a,passed,true))return false;
    if(!*passed)return true;
    *passed=false;
    if(!air71_marker(2) || !air71_marker(3))return true;
    console_write("ap-step: 84 Display request transfer. Restart into Ubuntu if halted.\n");
    if(!well_exercise(&a,passed,false))return false;
    *passed=*passed && air71_marker(4);
#ifdef SRVROS_AIR71_VENDOR
    if(*passed && !air71_display_vendor(&a,passed))return false;
#endif
    *passed=*passed && air71_marker(5);
    return true;
#else
    return true;
#endif
}
