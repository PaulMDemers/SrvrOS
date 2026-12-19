/* Air7,1 v20 only. No general codec command interface. The firmware
 * SET is evidence, never a recovery command. Leave the GET reply valid. */
#define HDMI_GET 0x008f8100u
#define HDMI_PRIOR 0x00878100u
struct vendor_lease {
    struct hda_adapter h;
    struct adapter *panel;
    unsigned bits,stage;
    uint64_t start,elapsed;
    uint32_t reply;
};

static bool vendor_owned(struct vendor_lease *v,unsigned command) {
    uint64_t t=timer_monotonic_us();
    return v->start && t>=v->start && t-v->start<100000 &&
           !trial_mapping_fault && !joint_terminal() && panel_owner(v->panel) &&
           v->h.initial.command==command && hda_guard(&v->h) &&
           (!v->h.mapped || vmm_kernel_mmio_page_matches(v->panel->cr3,HDA_VA,
                                                        INTEL_HDA_BASE,v->bits,true));
}
static bool vendor_quiet(struct vendor_lease *v,unsigned status,uint32_t command) {
    if(!v->h.mapped || !vendor_owned(v,2))return false;
    volatile const uint8_t *b=(volatile const uint8_t *)HDA_VA;
    volatile const uint16_t *w=(volatile const uint16_t *)HDA_VA;
    volatile const uint32_t *l=(volatile const uint32_t *)HDA_VA;
    if(w[0]!=0x3001 || l[2]!=1 || w[6] || w[7]!=1 || w[8] || l[8] || l[9] ||
       l[0x34/4] || l[0x40/4] || l[0x44/4] || b[0x4c] || b[0x4d] || b[0x4e]!=66 ||
       l[0x50/4] || l[0x54/4] || w[0x5a/2] || b[0x5c] || b[0x5d] || b[0x5e]!=66 ||
       l[0x70/4] || l[0x74/4])return false;
    for(unsigned i=0;i<3;i++){
        unsigned base=0x80+32*i;
        if(w[base/2] || b[base+2]!=4 || b[base+3] || l[base/4+2] ||
           w[base/2+6] || l[base/4+6] || l[base/4+7])return false;
    }
    return vendor_owned(v,2) && l[0x60/4]==command && w[0x68/2]==status;
}

static void vendor_status(uint16_t value) {
#ifdef TEST_AIR71_VENDOR
    mock_vendor_status(value);
#else
    *(volatile uint16_t *)(HDA_VA+0x68)=value;
#endif
}
static bool vendor_get(struct vendor_lease *v) {
    volatile const uint16_t *status=(volatile const uint16_t *)(HDA_VA+0x68);
    volatile const uint32_t *response=(volatile const uint32_t *)(HDA_VA+0x64);
    if(!vendor_quiet(v,2,HDMI_PRIOR) || *response ||
       !vendor_quiet(v,2,HDMI_PRIOR) || *response || *status!=2)return false;
    v->stage=3;
    vendor_status(2);
    if(!vendor_quiet(v,0,HDMI_PRIOR))return false;
    v->stage=4;
    *(volatile uint32_t *)(HDA_VA+0x60)=HDMI_GET;
    if(!vendor_quiet(v,0,HDMI_GET))return false;
    v->stage=5;
    uint64_t issued=timer_monotonic_us();
    if(!issued || issued-v->start>=100000)return false;
    vendor_status(1);
    for(unsigned i=0;i<100000;i++){
        unsigned s=*status;
        v->elapsed=timer_monotonic_us()-issued;
        if(v->elapsed>=5000 || s>2)return false;
        if(s==2){
            if(!vendor_quiet(v,2,HDMI_GET))return false;
            v->reply=*response;
            return v->reply!=UINT32_MAX && vendor_quiet(v,2,HDMI_GET) &&
                   *response==v->reply && *status==2;
        }
        __asm__ volatile("pause");
    }
    return false;
}

/* A failed preflight may leave normally. Once command has been changed,
 * never re-enable DMA on stale evidence or retry a disputed store. */
bool air71_display_vendor(struct adapter *a,bool *passed) {
    static bool attempted;
    struct vendor_lease v={.panel=a,.start=timer_monotonic_us()};
    struct x86_cache_snapshot cache;
    struct gate_status sample={0},expected={.state=1,.icis=2,.command=HDMI_PRIOR,
                                           .corbsize=66,.rirbsize=66};
    uint64_t old;
    bool clean=true;
    *passed=false;
    if(attempted || !panel_owner(a) || !display_access_acquire(0x48444d49474554ull,&well_token))
        return true;
    attempted=true;
    v.h.gt.token=well_token;
    v.h.gt.a.common.cr3=a->cr3;
    v.h.gt.a.common.gpu=a->gpu;
    v.h.device=joint.h.device;
    if(!well_dependencies(a,&clean) || !gate_capture(a,&sample,&clean) ||
       !gate_same(&expected,&sample) || !intel_cache_probe_context(&cache) ||
       !hda_endpoint(&v.h,&v.h.initial) || v.h.initial.flags!=1 || v.h.initial.pm ||
       !vendor_owned(&v,6))goto done;
    v.bits=cache.cpu.physical_bits;
    v.stage=1;
    pci_write_config16(v.h.device,4,2);
    v.h.initial.command=2;
    if(!vendor_owned(&v,2) || !gate_capture_at(a,&sample,&clean,2) ||
       !gate_same(&expected,&sample) || !well_dependencies(a,&clean) ||
       !vendor_owned(&v,2))goto halt;
    v.stage=2;
    if(!vmm_map_page_in_space(a->cr3,HDA_VA,INTEL_HDA_BASE,
          VMM_PAGE_NO_EXECUTE|VMM_PAGE_CACHE_DISABLE|VMM_PAGE_WRITABLE))goto halt;
    v.h.mapped=true;
    if(!vendor_get(&v))goto halt;
    v.stage=6;
    expected.command=HDMI_GET;
    expected.response=v.reply;
    if(!hda_unmap(&v.h) || vmm_virt_to_phys_in_space(a->cr3,HDA_VA,&old) ||
       !gate_capture_at(a,&sample,&clean,2) || !gate_same(&expected,&sample) ||
       !well_dependencies(a,&clean) || !vendor_owned(&v,2))goto halt;
    v.stage=7;
    pci_write_config16(v.h.device,4,6);
    v.h.initial.command=6;
    if(!vendor_owned(&v,6) || !gate_capture(a,&sample,&clean) ||
       !gate_same(&expected,&sample) || !well_dependencies(a,&clean) ||
       !vendor_owned(&v,6))goto halt;
    v.stage=8;
done:
    if(!clean || !display_access_release(&well_token,true))return false;
    well_token=(struct display_access_token){0};
    *passed=v.stage==8 && panel_owner(a);
    if(*passed)console_printf("air71-hdmi: v=1 pci=6,2,6 prior=%u ack=1 get=%u response=%u us=%u valid=1 state=1 wake=0 maps=5 retired=5 reset=0 set=0 restored=1\n",
        (uint64_t)HDMI_PRIOR,(uint64_t)HDMI_GET,(uint64_t)v.reply,v.elapsed);
    return true;
halt:
    console_printf("air71-hdmi: HALTED stage=%u\n",(uint64_t)v.stage);
    return false;
}
