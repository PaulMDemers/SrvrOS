/* Post-retirement only. Reuse the two-pass display HDA census and its
 * read-only alias. The supplementary status reads do not acknowledge
 * events or submit commands. Never grant permission to remove power. */
struct gate_probe {
    struct hda_adapter h; /* first member, shared with the census callbacks */
    struct gate_status status[2];
    unsigned samples,pairs,bits,expected_state;
};
/* The last BDL high word of stream 2 ends each 0x3001 census.
 * Require the inherited idle layout before inspecting the valid reply.
 * The mapping stays read-only. Neither W1C status is consumed. */
static bool reply_ready(struct gate_probe *p) {
    if(!hda_basic(&p->h) ||
       !vmm_kernel_mmio_page_matches(p->h.gt.a.common.cr3,HDA_VA,INTEL_HDA_BASE,p->bits,false) ||
       *(volatile const uint16_t *)HDA_VA!=0x3001 ||
       *(volatile const uint32_t *)(HDA_VA+8)!=1 ||
       *(volatile const uint16_t *)(HDA_VA+12) ||
       *(volatile const uint16_t *)(HDA_VA+14)!=p->expected_state ||
       *(volatile const uint32_t *)(HDA_VA+0x20) ||
       *(volatile const uint32_t *)(HDA_VA+0x24) ||
       *(volatile const uint8_t *)(HDA_VA+0x4c) ||
       *(volatile const uint8_t *)(HDA_VA+0x5c) ||
       *(volatile const uint32_t *)(HDA_VA+0x70))return false;
    for(unsigned i=0;i<3;i++)
        if(*(volatile const uint16_t *)(HDA_VA+0x80+32*i) ||
           *(volatile const uint8_t *)(HDA_VA+0x82+32*i)!=4)return false;
    return *(volatile const uint16_t *)(HDA_VA+0x68)==2;
}
static bool gate_reply(struct gate_probe *p) {
    if(p->pairs>=2 || p->samples!=p->pairs+1)return false;
    struct gate_status *s=&p->status[p->pairs];
    if(s->icis!=2 || s->state!=p->expected_state || s->wake || s->global || s->irq || s->sync ||
       s->corb || s->rirb || s->sd[0] || s->sd[1] || s->sd[2] || !reply_ready(p))return false;
    s->command=*(volatile const uint32_t *)(HDA_VA+0x60);
    s->response=*(volatile const uint32_t *)(HDA_VA+0x64);
    if(s->command==UINT32_MAX || s->response==UINT32_MAX ||
       *(volatile const uint16_t *)(HDA_VA+0x68)!=2)return false;
    s->corbsize=*(volatile const uint8_t *)(HDA_VA+0x4e);
    s->rirbsize=*(volatile const uint8_t *)(HDA_VA+0x5e);
    s->threshold=*(volatile const uint16_t *)(HDA_VA+0x5a);
    if(s->corbsize==UINT8_MAX || s->rirbsize==UINT8_MAX || s->threshold==UINT16_MAX ||
       !reply_ready(p) || *(volatile const uint32_t *)(HDA_VA+0x60)!=s->command ||
       *(volatile const uint32_t *)(HDA_VA+0x64)!=s->response ||
       *(volatile const uint16_t *)(HDA_VA+0x68)!=2 || !reply_ready(p))return false;
    p->pairs++;
    return true;
}
static bool gate_read(void *ctx,unsigned off,unsigned width,uint32_t *out) {
    struct gate_probe *p=ctx;
    if(!hda_read(ctx,off,width,out))return false;
    if(off==0xdc)return width==4 && gate_reply(p);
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
static bool gate_capture_state(struct adapter *a,struct gate_status *out,bool *clean,
                               unsigned command,unsigned state) {
#ifndef SRVROS_AIR71_HWAKE
    if(state!=1)return false;
#endif
    if(state>1)return false;
    struct gate_probe p={.expected_state=state};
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
       p.h.initial.command!=command || p.h.initial.flags!=1 || p.h.initial.pm)return false;
    struct intel_hda_io io={&p,hda_endpoint,hda_guard,hda_map,gate_read,hda_unmap,now};
    bool ok=intel_hda_air71_observe(&r,true,io);
    *clean=!p.h.mapped && !p.h.uncertain && !r.retained && !trial_mapping_fault &&
           !vmm_virt_to_phys_in_space(a->cr3,HDA_VA,&old);
    if(!*clean || !ok || !intel_hda_owner_idle(&r,command) || p.samples!=2 || p.pairs!=2 ||
       !gate_same(p.status,p.status+1) || !panel_owner(a))return false;
    *out=p.status[0];
    return true;
}

static bool gate_capture_at(struct adapter *a,struct gate_status *out,bool *clean,unsigned command) {
    return gate_capture_state(a,out,clean,command,1);
}
static bool gate_capture(struct adapter *a,struct gate_status *out,bool *clean) {
    return gate_capture_at(a,out,clean,6);
}
