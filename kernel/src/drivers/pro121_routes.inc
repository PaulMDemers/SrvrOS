/* Pro12,1 DSDT MCHP.AUDE, IGPU.GSSE, IGDM and PM30. Read-only.
 * No HDAU MMIO, codec access, GPE acknowledgement or SMI invocation.
 * Compare samples only. Never supply facts to an ownership decision. */
#include "../arch/x86_64/io.h"

static bool p121_route_decode(const struct pci_device *pch) {
    if(!pch || pch->bus || pch->device!=31 || pch->function)return false;
    uint8_t acpi=pci_read_config8(pch,0x44);
    return acpi!=255 && (acpi&0x80) &&
        pci_read_config32(pch,0)==0x9cc38086 && pci_read_config32(pch,0x40)==0x1801;
}

static bool p121_route_sample(struct p121_wake *w,unsigned n) {
    const struct pci_device *host=NULL,*audio=NULL,*pch=w->g->a->common.pch;
    if(n>=3 || n!=w->routes || !p121_held(w) || (w->g->asls&4095)>4096-0x308 ||
       (n==1 && (w->lease.state!=GT_ACCESS_AWAKE || !w->lease.pinned)) ||
       (n==2 && !w->released))return false;
    for(uint64_t i=0;i<pci_device_count();i++) {
        const struct pci_device *d=pci_device_at(i);
        if(!d || d->bus || d->function)continue;
        if(!d->device)host=d;
        if(d->device==3)audio=d;
    }
    struct p121_route *s=&w->route[n];
    s->begin=now(w);
    if(!host || !audio || pci_read_config32(host,0)!=0x16048086 ||
       pci_read_config32(audio,0)!=0x160c8086 || pci_read_config32(audio,8)!=0x04030009 ||
       pci_read_config32(audio,0x2c)!=0x013f106b || !p121_route_decode(pch))return false;
    s->cmd=pci_read_config16(audio,4);
    s->bar=pci_read_config32(audio,0x10);
    s->high=pci_read_config32(audio,0x14);
    s->aude=pci_read_config8(host,0x54);
    s->acpi=pci_read_config8(pch,0x44);
    s->pmcon=pci_read_config16(pch,0xa0);
    if(s->cmd==UINT16_MAX || s->bar==UINT32_MAX || s->high==UINT32_MAX ||
       s->aude==255 || s->acpi==255 || !(s->acpi&128) || s->pmcon==UINT16_MAX ||
       !p121_route_decode(pch))return false;
    s->enable=inl(0x1830);
    s->status=inl(0x1834);
    s->swsci=pci_read_config32(w->g->a->common.gpu,0xe8);
    for(unsigned i=7;i<INTEL_FW_WORDS;i++)
        if(p121_load(P_FW,w->g->asls+intel_fw_offsets[i]))s->active|=1u<<(i-7);
    s->parm=p121_load(P_FW,w->g->asls+0x204);
    s->delay=p121_load(P_FW,w->g->asls+0x208);
    s->end=now(w);
    if(!s->begin || s->end<s->begin || s->end-s->begin>1000 ||
       s->enable==UINT32_MAX || s->status==UINT32_MAX ||
       !p121_route_decode(pch) || !p121_held(w))return false;
    w->routes++;
    return true;
}

static void p121_route_report(const struct p121_wake *w) {
    console_printf("pro121-route: samples=%u released=%u wake_begin=%u wake_end=%u writes=0 ownership=0 retirement=0\n",
                   (uint64_t)w->routes,(uint64_t)w->released,w->lease.begin,w->lease.last);
    for(unsigned i=0;i<w->routes;i++) {
        const struct p121_route *s=&w->route[i],*a=w->route;
        console_printf("pro121-route: phase=%u begin=%u end=%u hdau=160c8086 subsystem=013f106b cmd=%u bar_assigned=%u bar_changed=%u aude=%u acpi=%u pmcon=%u smi_en=%u smi_sts=%u swsci=%u active=%u parm_nonzero=%u parm_changed=%u delay=%u\n",
            (uint64_t)i,s->begin,s->end,(uint64_t)s->cmd,(uint64_t)((s->bar&~15u)!=0 || s->high),
            (uint64_t)(s->bar!=a->bar || s->high!=a->high),(uint64_t)s->aude,
            (uint64_t)s->acpi,(uint64_t)s->pmcon,(uint64_t)s->enable,(uint64_t)s->status,
            (uint64_t)s->swsci,(uint64_t)s->active,(uint64_t)!!s->parm,
            (uint64_t)(s->parm!=a->parm),(uint64_t)s->delay);
    }
}
