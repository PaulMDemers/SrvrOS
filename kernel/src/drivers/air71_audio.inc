/* C7s diagnostic only. Called on the BSP after AP and graphics retirement,
 * before audio_init. No codec verbs, status acknowledgements or PCI writes.
 * The display endpoint already has four paired observations under its lease. */
#include <srvros/audio.h>
#include <srvros/audio_abi.h>
#include <srvros/x86_cache.h>
#define AIR_PCH_PA 0xc1614000ull
#ifdef SRVROS_INTEL_DISPLAY_HOST_TEST
#define AIR_PCH_VA ((uintptr_t)mock_mmio)
#else
#define AIR_PCH_VA 0xffffc001f3230000ull
#endif
struct air_audio_point {
    uint64_t us;
    uint32_t cap,ctrl,wake,irq,corb,rirb,position,streams,run,reset,interrupts;
};

static bool air_audio_pm_guard(const struct pci_device *d,uint64_t root,bool mapped,unsigned command,bool writable,unsigned pm) {
    struct x86_cache_snapshot cache;
    unsigned m,p,e;
    struct srv_audio_status audio={0};
    uint64_t owner=0;
    audio_status(&audio);
    audio_stream_snapshot(NULL,&owner);
    return hda_irq_off() && !owner && audio.state==SRV_AUDIO_DISABLED &&
        !audio.pending && !audio.commands && !audio.capabilities &&
        vmm_diagnostic_sole_kernel_root(root) &&
        d && !d->bus && d->device==27 && !d->function &&
        pci_read_config32(d,0)==0x9ca08086 && pci_read_config32(d,8)==0x04030003 &&
        pci_read_config32(d,0x2c)==0x72708086 && pci_read_config32(d,16)==(AIR_PCH_PA|4) &&
        !pci_read_config32(d,20) && pci_read_config16(d,4)==command &&
        pci_read_config8(d,0x50)==1 && pci_read_config16(d,0x54)==pm &&
        backing_range_reserved(AIR_PCH_PA,0x4000) && intel_cache_probe_context(&cache) &&
        x86_cache_page(&cache,AIR_PCH_PA,2,&m,&p,&e) && !m && !e &&
        (!mapped || vmm_kernel_mmio_page_matches(root,AIR_PCH_VA,AIR_PCH_PA,cache.cpu.physical_bits,writable));
}

static bool air_audio_command_guard_mode(const struct pci_device *d,uint64_t root,bool mapped,unsigned command,bool writable) {
    return air_audio_pm_guard(d,root,mapped,command,writable,8);
}

static bool air_audio_command_guard(const struct pci_device *d,uint64_t root,bool mapped,unsigned command) {
    return air_audio_command_guard_mode(d,root,mapped,command,false);
}

static bool air_audio_guard(const struct pci_device *d,uint64_t root,bool mapped) {
    return air_audio_command_guard(d,root,mapped,6);
}

static uint32_t air_audio_read(unsigned off,unsigned width) {
    if(width==1)return *(volatile const uint8_t *)(AIR_PCH_VA+off);
    if(width==2)return *(volatile const uint16_t *)(AIR_PCH_VA+off);
    return *(volatile const uint32_t *)(AIR_PCH_VA+off);
}

/* HDA 1.0a section 3. Read only controls at their defined widths. */
static bool air_audio_sample(struct air_audio_point *s) {
    s->us=timer_monotonic_us();
    s->cap=air_audio_read(0,2);
    s->ctrl=air_audio_read(8,4);
    unsigned n=(s->cap>>12)+((s->cap>>8)&15)+((s->cap>>3)&31);
    if(!s->us || !n || n>30 || (s->cap&6)==6 || s->ctrl==UINT32_MAX)return false;
    /* In reset the other control fields are unknown, not evidence of idle. */
    if(s->ctrl&1) {
        s->streams=n;
        s->wake=air_audio_read(0xc,2);
        s->irq=air_audio_read(0x20,4);
        s->corb=air_audio_read(0x4c,1);
        s->rirb=air_audio_read(0x5c,1);
        s->position=air_audio_read(0x70,4);
        if(s->wake==65535 || s->irq==UINT32_MAX || s->corb==255 ||
           s->rirb==255 || s->position==UINT32_MAX)return false;
        for(unsigned i=0;i<n;i++) {
            uint32_t v=air_audio_read(0x80+32*i,2);
            if(v==65535)return false;
            if(v&2)s->run|=1u<<i;
            if(v&1)s->reset|=1u<<i;
            if(v&28)s->interrupts|=1u<<i;
        }
    }
    return air_audio_read(0,2)==s->cap && air_audio_read(8,4)==s->ctrl;
}

#ifdef SRVROS_AIR71_PCH
/* Post-return only. STATESTS is sticky, including after link reset. Never
 * acknowledge it or consume a codec response. Keep DMA addresses private. */
struct air_link {
    unsigned pmc,pmcsr,state,intsts,icis,corbsts,rirbsts,wp,rp,rwp,ssync;
    unsigned bases,tags,formats,buffers,status;
    unsigned corbsize,rirbsize,threshold,observed,command,response;
};

static bool air_link_sample(const struct pci_device *d,const struct air_audio_point *a,
                            struct air_link *s) {
    if(a->cap!=0x4401 || !(a->ctrl&1) || a->streams!=8)return false;
    s->pmc=pci_read_config16(d,0x52);
    s->pmcsr=pci_read_config16(d,0x54);
    if(s->pmc==65535 || s->pmcsr!=8)return false;
    s->state=air_audio_read(0xe,2);
    s->intsts=air_audio_read(0x24,4);
    s->icis=air_audio_read(0x68,2);
    s->corbsts=air_audio_read(0x4d,1);
    s->rirbsts=air_audio_read(0x5d,1);
    s->wp=air_audio_read(0x48,2);
    s->rp=air_audio_read(0x4a,2);
    s->rwp=air_audio_read(0x58,2);
    s->ssync=air_audio_read(0x34,4);
    const unsigned base[]={0x40,0x50,0x70};
    for(unsigned i=0;i<3;i++)
        if(air_audio_read(base[i],4) | air_audio_read(base[i]+4,4))s->bases|=1u<<i;
    for(unsigned i=0;i<8;i++) {
        unsigned off=0x80+32*i,bit=1u<<i;
        if(air_audio_read(off+2,1)&0xf0)s->tags|=bit;
        if(air_audio_read(off+18,2))s->formats|=bit;
        if(air_audio_read(off+8,4) | air_audio_read(off+12,2) |
           air_audio_read(off+24,4) | air_audio_read(off+28,4))s->buffers|=bit;
        if(air_audio_read(off+3,1)&0x1c)s->status|=bit;
    }
    s->corbsize=air_audio_read(0x4e,1);
    s->rirbsize=air_audio_read(0x5e,1);
    s->threshold=air_audio_read(0x5a,2);
    /* 9 Series PCH 17.1.2.31-33. IR is read-only. IRV is W1C.
     * Do not issue a verb or follow firmware DMA pointers. */
    if(s->icis==2 && a->ctrl==1 && !a->corb && !a->rirb && !a->run &&
       !a->reset && !(a->position&1) && air_audio_read(0x68,2)==2) {
        unsigned command=air_audio_read(0x60,4);
        unsigned response=air_audio_read(0x64,4);
        if(air_audio_read(0x68,2)==2 && air_audio_read(0x60,4)==command &&
           air_audio_read(0x64,4)==response && air_audio_read(0x68,2)==2 &&
           !air_audio_read(0x4c,1) && !air_audio_read(0x5c,1)) {
            s->observed=1;
            s->command=command;
            s->response=response;
        }
    }
    return air_audio_read(8,4)==a->ctrl && air_audio_read(0xc,2)==a->wake;
}

static void air_link_report(unsigned n,const struct air_link *s) {
    console_printf("air71-link: n=%u pmc=%u pmcsr=%u state=%u intsts=%u icis=%u corbsts=%u rirbsts=%u wp=%u rp=%u rwp=%u ssync=%u bases=%u tags=%u formats=%u buffers=%u status=%u\n",
        (uint64_t)n,(uint64_t)s->pmc,(uint64_t)s->pmcsr,(uint64_t)s->state,(uint64_t)s->intsts,
        (uint64_t)s->icis,(uint64_t)s->corbsts,(uint64_t)s->rirbsts,(uint64_t)s->wp,
        (uint64_t)s->rp,(uint64_t)s->rwp,(uint64_t)s->ssync,(uint64_t)s->bases,
        (uint64_t)s->tags,(uint64_t)s->formats,(uint64_t)s->buffers,(uint64_t)s->status);
    console_printf("air71-response: n=%u corbsize=%u rirbsize=%u threshold=%u observed=%u command=%u response=%u\n",
        (uint64_t)n,(uint64_t)s->corbsize,(uint64_t)s->rirbsize,(uint64_t)s->threshold,
        (uint64_t)s->observed,(uint64_t)s->command,(uint64_t)s->response);
}
#endif

#ifdef SRVROS_AIR71_CODEC
static const struct pci_device *codec_candidate;
static bool codec_signature(const struct air_audio_point *a,const struct air_link *l,
                            unsigned command,unsigned reply,unsigned state) {
    return a->cap==0x4401 && a->ctrl==1 && a->streams==8 && !a->wake && !a->irq &&
           !a->corb && !a->rirb && !a->run && !a->position && !a->reset && !a->interrupts &&
           l->pmc==51267 && l->pmcsr==8 && l->state==state && !l->intsts &&
           l->icis==2 && !l->corbsts && l->rirbsts==1 &&
           l->wp==186 && l->rp==186 && l->rwp==186 && !l->ssync && l->bases==3 &&
           !l->tags && !l->formats && !l->buffers && !l->status &&
           l->corbsize==66 && l->rirbsize==66 && !l->threshold &&
           l->observed && l->command==command && l->response==reply;
}
#endif

bool air71_audio_audit(void) {
    extern bool intel_early_clients_ready(void);
    struct air_audio_point s[2]={0};
    const struct pci_device *d=NULL;
    uint64_t root=vmm_current_address_space(),pa=0;
    unsigned stage=1;
    if(!intel_early_clients_ready() || !air71_wake_recipe() || result.after.subsystem!=0x011a106b ||
       !wake_census.restored || wake_census.audio!=IHG_CLOSED || !joint.scope.hda.complete ||
       pci_device_count()!=26)goto refused;
    for(unsigned i=0;i<26;i++) {
        const struct pci_device *v=pci_device_at(i);
        if(!v)goto refused;
        if(!v->bus && v->device==27 && !v->function) {
            if(d)goto refused;
            d=v;
        }
    }
    stage=2;
    if(!air_audio_guard(d,root,false) || vmm_virt_to_phys(AIR_PCH_VA,&pa))goto refused;
    stage=3;
    if(!vmm_map_page(AIR_PCH_VA,AIR_PCH_PA,VMM_PAGE_CACHE_DISABLE|VMM_PAGE_NO_EXECUTE)) {
        if(vmm_virt_to_phys(AIR_PCH_VA,&pa))return false;
        goto refused;
    }
#ifdef SRVROS_AIR71_PCH
    struct air_link link[2]={0};
#endif
    stage=4;
    bool ok=air_audio_guard(d,root,true) && air_audio_sample(&s[0]) &&
#ifdef SRVROS_AIR71_PCH
            air_audio_guard(d,root,true) && air_link_sample(d,&s[0],&link[0]) &&
#endif
            air_audio_guard(d,root,true) && timer_delay_us(1000) &&
            air_audio_guard(d,root,true) && air_audio_sample(&s[1]) &&
#ifdef SRVROS_AIR71_PCH
            air_audio_guard(d,root,true) && air_link_sample(d,&s[1],&link[1]) &&
#endif
            air_audio_guard(d,root,true) && s[1].us-s[0].us>=1000 && s[1].us-s[0].us<=20000;
    if(vmm_current_address_space()!=root || !vmm_virt_to_phys(AIR_PCH_VA,&pa) ||
       pa!=AIR_PCH_PA || !vmm_unmap_page(AIR_PCH_VA,&pa) || pa!=AIR_PCH_PA ||
       vmm_virt_to_phys(AIR_PCH_VA,&pa))return false;
    if(!ok || !air_audio_guard(d,root,false))goto refused;
#ifdef SRVROS_AIR71_CODEC
    if(codec_signature(&s[0],&link[0],0xf0002,0x100300,1) &&
       codec_signature(&s[1],&link[1],0xf0002,0x100300,1))codec_candidate=d;
#endif
    console_write("air71-audio: v=1 pch=216 command=6 pm=8 pcm=0 samples=2 retired=1 writes=0\n");
    for(unsigned i=0;i<2;i++) {
        const struct air_audio_point *v=&s[i];
        console_printf("air71-audio: n=%u us=%u cap=%u ctrl=%u wake=%u irq=%u corb=%u rirb=%u position=%u streams=%u run=%u reset=%u interrupts=%u\n",
            (uint64_t)i,v->us,(uint64_t)v->cap,(uint64_t)v->ctrl,(uint64_t)v->wake,
            (uint64_t)v->irq,(uint64_t)v->corb,(uint64_t)v->rirb,(uint64_t)v->position,
            (uint64_t)v->streams,(uint64_t)v->run,(uint64_t)v->reset,(uint64_t)v->interrupts);
#ifdef SRVROS_AIR71_PCH
        air_link_report(i,&link[i]);
#endif
    }
    return true;
refused:
    console_printf("air71-audio: v=1 refused=%u writes=0\n",(uint64_t)stage);
    return true; /* Safe refusal, preserve other diagnostic results. */
}
