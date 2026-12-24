/* Air7,1 HDMI leases. No general codec command interface. The firmware
 * SET is evidence, never a recovery command. Leave the GET reply valid. */
#define HDMI_GET 0x008f8100u
#define HDMI_PRIOR 0x00878100u
struct vendor_lease {
    struct hda_adapter h;
    struct adapter *panel;
    unsigned bits,stage,state;
#ifdef SRVROS_AIR71_HRESET
    bool first_after_reset,snapshot,open_reply;
#endif
    uint64_t start,elapsed;
    uint32_t last,reply;
};

#ifdef SRVROS_AIR71_HRESET
/* Cumulative microseconds from the one and only lease origin. */
static struct {
    uint64_t cut[5],owner_us,guards,paired,joined,estimate,admit,recovered,returned;
    unsigned points;
} hp;
static bool hp_cut(struct vendor_lease *v,unsigned n){
    uint64_t age=timer_monotonic_us()-v->start;
    if(n>=5 || n!=hp.points || age>=100000 || (n && age<hp.cut[n-1]))return false;
    hp.cut[hp.points++]=age;
    return true;
}
#endif
static bool vendor_owned(struct vendor_lease *v,unsigned command) {
    uint64_t t=timer_monotonic_us();
    bool ok=v->start && t>=v->start && t-v->start<100000 &&
           !trial_mapping_fault && !joint_terminal() && panel_owner(v->panel) &&
           v->h.initial.command==command && hda_guard(&v->h) &&
           (!v->h.mapped || vmm_kernel_mmio_page_matches(v->panel->cr3,HDA_VA,
                                                        INTEL_HDA_BASE,v->bits,true));
#ifdef SRVROS_AIR71_HRESET
    uint64_t end=timer_monotonic_us();
    if(end<t || end-v->start>=100000)return false;
    hp.guards++;
    hp.owner_us+=end-t;
#endif
    return ok;
}
#ifdef SRVROS_AIR71_HRESET
#include "air71_hdmi_marker.inc"
#endif
/* Call only inside a live ownership bracket. */
static bool vendor_controls(struct vendor_lease *v) {
    volatile const uint8_t *b=(volatile const uint8_t *)HDA_VA;
    volatile const uint16_t *w=(volatile const uint16_t *)HDA_VA;
    volatile const uint32_t *l=(volatile const uint32_t *)HDA_VA;
    if(w[0]!=0x3001 || l[2]!=1 || w[6] || w[7]!=v->state || w[8] || l[8] || l[9] ||
       l[0x34/4] || l[0x40/4] || l[0x44/4] || b[0x4c] || b[0x4d] || b[0x4e]!=66 ||
       l[0x50/4] || l[0x54/4] || w[0x5a/2] || b[0x5c] || b[0x5d] || b[0x5e]!=66 ||
       l[0x70/4] || l[0x74/4])return false;
    for(unsigned i=0;i<3;i++){
        unsigned base=0x80+32*i;
        if(w[base/2] || b[base+2]!=4 || b[base+3] || l[base/4+2] ||
           w[base/2+6] || l[base/4+6] || l[base/4+7])return false;
    }
    return true;
}
static bool vendor_slot(unsigned status,uint32_t command){
    return *(volatile const uint32_t *)(HDA_VA+0x60)==command &&
           *(volatile const uint16_t *)(HDA_VA+0x68)==status;
}
static bool vendor_quiet(struct vendor_lease *v,unsigned status,uint32_t command) {
    return v->h.mapped && vendor_owned(v,2) && vendor_controls(v) &&
           vendor_owned(v,2) && vendor_slot(status,command);
}
#ifdef SRVROS_AIR71_HRESET
/* Inside a snapshot only, bracket the completed GET and the next
 * pre-ACK pair together. Four controller scans, four reply reads,
 * one opening and one closing PCI/cache audit. No store, poll,
 * marker, delay or external client inside this read-only interval. */
static bool vendor_local(struct vendor_lease *v){
    return v->h.mapped && hda_irq_off() && !trial_mapping_fault &&
           display_access_held(&v->h.gt.token) && display_access_held(&well_token) &&
           bootstrap_smi_count(BOOT_SMI_START)==air_boot.seed_smi &&
           vmm_kernel_mmio_page_matches(v->panel->cr3,HDA_VA,INTEL_HDA_BASE,v->bits,true);
}
/* Recheck DMA inhibition and the live BAR on both sides of the
 * topology decision, even while the full audit is still open. */
static bool vendor_boundary(struct vendor_lease *v){
    return vendor_local(v) && !joint_terminal() &&
           timer_monotonic_us()-v->start<100000 &&
           vmm_diagnostic_sole_kernel_root(v->panel->cr3) &&
           (pci_read_config32(v->h.device,4)&0xffff)==2 &&
           pci_read_config32(v->h.device,16)==v->h.initial.bar &&
           pci_read_config32(v->h.device,20)==v->h.initial.bar_high;
}
static bool vendor_pair(struct vendor_lease *v,uint32_t cmd,uint32_t *out,bool completion){
    bool join=v->open_reply, defer=completion && v->snapshot;
    if(join && (!v->snapshot || completion || cmd!=v->last || !vendor_boundary(v)))return false;
    volatile const uint32_t *reply=(volatile const uint32_t *)(HDA_VA+0x64);
    if(!v->h.mapped || !(cmd&0x80000) || (!join && !vendor_owned(v,2)) ||
       !vendor_controls(v) || !vendor_slot(2,cmd))return false;
    uint32_t value=*reply;
#ifdef TEST_AIR71_VENDOR
    mock_pair_gap();
#endif
    if(value==UINT32_MAX || !vendor_local(v) || !vendor_controls(v) ||
       !(defer ? vendor_boundary(v) : vendor_owned(v,2)) ||
       !vendor_slot(2,cmd) || *reply!=value ||
       *(volatile const uint16_t *)(HDA_VA+0x68)!=2)return false;
    v->open_reply=defer;
    if(join)hp.joined++;
    hp.paired++;
    *out=value;
    return true;
}
#endif

static void vendor_status(uint16_t value) {
#ifdef TEST_AIR71_VENDOR
    mock_vendor_status(value);
#else
    *(volatile uint16_t *)(HDA_VA+0x68)=value;
#endif
}
static bool vendor_transfer(struct vendor_lease *v,uint32_t command) {
#ifdef SRVROS_AIR71_HWAKE
    if(!(command&0x80000) && (v->last!=0x3f0800 ||
       !((command==0x37083e && !v->reply) || (command==0x370800 && v->reply==62))))return false;
#endif
#ifndef SRVROS_AIR71_WIDGET
    if(command!=HDMI_GET || v->last!=HDMI_PRIOR)return false;
#endif
    v->stage=2;
    volatile const uint16_t *status=(volatile const uint16_t *)(HDA_VA+0x68);
    volatile const uint32_t *response=(volatile const uint32_t *)(HDA_VA+0x64);
#ifdef SRVROS_AIR71_HRESET
    if(v->open_reply && (!v->snapshot || !(command&0x80000) ||
       !(v->last&0x80000) || v->first_after_reset))return false;
    /* CRST invalidates the retained immediate reply. The only command
     * admitted from this empty slot is the opening vendor query. */
    if((command&0x80000) && (v->last&0x80000) && !v->first_after_reset){
        uint32_t previous;
        if(!vendor_pair(v,v->last,&previous,false) || previous!=v->reply ||
           (v->snapshot && timer_monotonic_us()-v->start>=75000))return false;
        v->stage=3;
        vendor_status(2);
    }else if(v->first_after_reset){
        if(command!=HDMI_GET || v->state!=1 || v->reply || *response ||
           !vendor_quiet(v,0,v->last) || *response || *status)return false;
        v->first_after_reset=false;
    }else
#endif
    {
        if(!vendor_quiet(v,2,v->last) || *response!=v->reply ||
           !vendor_quiet(v,2,v->last) || *response!=v->reply || *status!=2)return false;
        v->stage=3;
        vendor_status(2);
    }
    if(!vendor_quiet(v,0,v->last))return false;
    v->stage=4;
    *(volatile uint32_t *)(HDA_VA+0x60)=command;
    if(!vendor_quiet(v,0,command))return false;
    v->stage=5;
    uint64_t issued=timer_monotonic_us();
    if(!issued || issued-v->start>=100000)return false;
    vendor_status(1);
    for(unsigned i=0;i<100000;i++){
        unsigned s=*status;
        v->elapsed=timer_monotonic_us()-issued;
        if(v->elapsed>=5000 || s>2)return false;
        if(s==2){
#ifdef SRVROS_AIR71_HRESET
            if(command&0x80000){
                if(!vendor_pair(v,command,&v->reply,true))return false;
            }else
#endif
            {
                if(!vendor_quiet(v,2,command))return false;
                v->reply=*response;
                if(v->reply==UINT32_MAX || !vendor_quiet(v,2,command) ||
                   *response!=v->reply || *status!=2)return false;
            }
            v->last=command;
            v->stage=6;
            return true;
        }
        __asm__ volatile("pause");
    }
    return false;
}

#ifdef SRVROS_AIR71_WIDGET
#include "air71_hdmi_widgets.inc"
#endif

/* A failed preflight may leave normally. Once command has been changed,
 * never re-enable DMA on stale evidence or retry a disputed store. */
bool air71_display_vendor(struct adapter *a,bool *passed) {
    static bool attempted;
    struct vendor_lease v={.panel=a,.state=1,.start=timer_monotonic_us()};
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
#ifdef SRVROS_AIR71_HRESET
    if(!air71_hdmi_marker(&v,1,6,2))goto done;
#endif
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
    v.last=HDMI_PRIOR;
#ifdef SRVROS_AIR71_HRESET
    if(!air71_hdmi_marker(&v,2,v.last,v.state) || !hp_cut(&v,0))goto halt;
#endif
#ifdef SRVROS_AIR71_WIDGET
    if(!air71_hdmi_widgets(&v) || v.last!=HDMI_GET)goto halt;
#ifdef SRVROS_AIR71_HRESET
    if(hdmi_capture.complete && !air71_hdmi_reset(&v))goto halt;
#endif
#else
    if(!vendor_transfer(&v,HDMI_GET))goto halt;
#endif
    v.stage=6;
    expected.state=v.state;
    expected.command=HDMI_GET;
    expected.response=v.reply;
    if(!hda_unmap(&v.h) || vmm_virt_to_phys_in_space(a->cr3,HDA_VA,&old) ||
#ifdef SRVROS_AIR71_WPULSE
       (hdmi_capture.complete && !wp_route(&v)) ||
#endif
       !gate_capture_state(a,&sample,&clean,2,v.state) || !gate_same(&expected,&sample) ||
       !well_dependencies(a,&clean) || !vendor_owned(&v,2))goto halt;
#ifdef SRVROS_AIR71_HRESET
    if(hdmi_capture.complete && !air71_hdmi_marker(&v,12,2,6))goto halt;
#endif
    v.stage=7;
    pci_write_config16(v.h.device,4,6);
    v.h.initial.command=6;
    if(!vendor_owned(&v,6) || !gate_capture_state(a,&sample,&clean,6,v.state) ||
       !gate_same(&expected,&sample) || !well_dependencies(a,&clean) ||
       !vendor_owned(&v,6))goto halt;
#ifdef SRVROS_AIR71_HRESET
    if(hdmi_capture.complete && !air71_hdmi_marker(&v,13,v.last,v.state))goto halt;
    hp.returned=timer_monotonic_us()-v.start;
    if(hp.returned>=100000)goto halt;
#endif
    v.stage=8;
done:
    if(!clean || !display_access_release(&well_token,true))return false;
    well_token=(struct display_access_token){0};
    *passed=v.stage==8 && panel_owner(a);
#ifdef SRVROS_AIR71_WIDGET
    if(*passed)widget_report();
    *passed=*passed && hdmi_capture.complete;
#else
    if(*passed)console_printf("air71-hdmi: v=1 pci=6,2,6 prior=%u ack=1 get=%u response=%u us=%u valid=1 state=1 wake=0 maps=5 retired=5 reset=0 set=0 restored=1\n",
        (uint64_t)HDMI_PRIOR,(uint64_t)HDMI_GET,(uint64_t)v.reply,v.elapsed);
#endif
    return true;
halt:
#ifdef SRVROS_AIR71_HRESET
    hreset_fault();
#endif
    console_printf("air71-hdmi: HALTED stage=%u\n",(uint64_t)v.stage);
    return false;
}
