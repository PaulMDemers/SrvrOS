/* Post-retirement only. Reuse the two-pass display HDA census and its
 * read-only alias. The supplementary status reads do not acknowledge
 * events or touch command data. Never grant permission to remove power. */
struct gate_probe {
    struct hda_adapter h; /* first member, shared with the census callbacks */
    struct gate_status status[2];
    unsigned samples,bits;
};
static bool gate_read(void *ctx,unsigned off,unsigned width,uint32_t *out) {
    struct gate_probe *p=ctx;
    if(!hda_read(ctx,off,width,out))return false;
    if(off!=8)return true;
    if(*out!=1 || p->samples>=2 || !hda_basic(&p->h) ||
       !vmm_kernel_mmio_page_matches(p->h.gt.a.common.cr3,HDA_VA,INTEL_HDA_BASE,p->bits,false))return false;
    struct gate_status *s=&p->status[p->samples++];
    s->wake=*(volatile const uint16_t *)(HDA_VA+0x0c);
    s->state=*(volatile const uint16_t *)(HDA_VA+0x0e);
    s->global=*(volatile const uint16_t *)(HDA_VA+0x10);
    s->irq=*(volatile const uint32_t *)(HDA_VA+0x24);
    s->sync=*(volatile const uint32_t *)(HDA_VA+0x34);
    s->corb=*(volatile const uint8_t *)(HDA_VA+0x4d);
    s->rirb=*(volatile const uint8_t *)(HDA_VA+0x5d);
    s->icis=*(volatile const uint16_t *)(HDA_VA+0x68);
    for(unsigned i=0;i<3;i++)s->sd[i]=*(volatile const uint8_t *)(HDA_VA+0x83+32*i);
    return s->wake!=UINT16_MAX && s->state!=UINT16_MAX && s->global!=UINT16_MAX &&
           s->irq!=UINT32_MAX && s->sync!=UINT32_MAX && s->corb!=UINT8_MAX &&
           s->rirb!=UINT8_MAX && s->icis!=UINT16_MAX && s->sd[0]!=UINT8_MAX &&
           s->sd[1]!=UINT8_MAX && s->sd[2]!=UINT8_MAX && hda_basic(&p->h);
}
static bool gate_capture(struct adapter *a,struct gate_status *out,bool *clean) {
    struct gate_probe p={0};
    struct intel_hda_result r={0};
    struct x86_cache_snapshot cache;
    uint64_t old;
    if(!panel_owner(a) || !display_access_held(&well_token) || !intel_cache_probe_context(&cache) ||
       joint_terminal() || !joint.h.device || trial_mapping_fault)return false;
    p.bits=cache.cpu.physical_bits;
    p.h.device=joint.h.device;
    p.h.gt.a.common.gpu=a->gpu;
    p.h.gt.a.common.cr3=a->cr3;
    p.h.gt.token=well_token;
    if(!hda_endpoint(&p.h,&p.h.initial) || !intel_hda_air71_endpoint_valid(&p.h.initial) ||
       p.h.initial.command!=6 || p.h.initial.flags!=1 || p.h.initial.pm)return false;
    struct intel_hda_io io={&p,hda_endpoint,hda_guard,hda_map,gate_read,hda_unmap,now};
    bool ok=intel_hda_air71_observe(&r,true,io);
    *clean=!p.h.mapped && !p.h.uncertain && !r.retained && !trial_mapping_fault &&
           !vmm_virt_to_phys_in_space(a->cr3,HDA_VA,&old);
    if(!*clean || !ok || !intel_hda_owner_idle(&r,6) || p.samples!=2 ||
       !gate_same(p.status,p.status+1) || !panel_owner(a))return false;
    *out=p.status[0];
    return true;
}
