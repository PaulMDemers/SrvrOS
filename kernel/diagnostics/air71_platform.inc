/* Isolated Air7,1 package capture. CPU0 only. No mapping or PCI capability
 * walks inside a wait. The firmware display remains untouched. */
#include <srvros/vmm.h>
#define AIR71_RC_PAGE 0xffffc001f3202000ull
#define AIR71_POINTS 26u /* 24 existing power checkpoints and two endpoints */
#define AIR71_LTR_MAX 8u
static struct package_ltr air_ltr[2][PCI_MAX_DEVICES];
static unsigned air_index[AIR71_LTR_MAX],air_links,air_points,air_fault;
static const struct pci_device *air_gpu;
static bool air_bound,air_finished;
static struct air_point {
    uint64_t sample,begin,end;
    uint32_t status,rc6,ltr[AIR71_LTR_MAX];
} air_data[AIR71_POINTS];

static bool air_ext(void *arg,unsigned off,uint32_t *value) {
    return pci_read_extended_config32(arg,(uint16_t)off,value);
}
static bool air_gpu_ready(void) {
    uint64_t base;
    struct package_pci_snapshot s;
    if(!air_gpu)return false;
    package_pci_read(&s,config_read,(void *)air_gpu);
    return s.state==1 && s.id==0x16268086 && s.class_code==0x030000 &&
        (s.flags&1) && !(s.pm&3) &&
        package_graphics_bar(pci_read_config32(air_gpu,16),pci_read_config32(air_gpu,20),
                             s.command,&base) && base==0xc0000000ull;
}
void air71_platform_sample(uint64_t sample) {
    if(!air_bound || air_finished || air_fault)return;
    if(air_points>=AIR71_POINTS){air_fault=4;return;}
    struct air_point *r=&air_data[air_points];
    r->sample=sample;
    r->begin=timer_monotonic_us();
    r->status=*(volatile const uint32_t *)(AIR71_RC_PAGE+0x60);
    r->rc6=*(volatile const uint32_t *)(AIR71_RC_PAGE+0x108);
    r->end=timer_monotonic_us();
    if(!r->begin || r->begin>r->end || r->rc6==UINT32_MAX || r->status==UINT32_MAX){
        air_fault=5;return;
    }
    /* Read only previously validated LTR words. These are configured
     * maxima, not a trace of asynchronous messages to the root complex. */
    for(unsigned j=0;j<air_links;j++){
        unsigned i=air_index[j];
        const struct pci_device *dev=pci_device_at(i);
        if(!dev || !pci_read_extended_config32(dev,air_ltr[0][i].offset+4,&r->ltr[j]) ||
           r->ltr[j]==UINT32_MAX){air_fault=6;return;}
    }
    air_points++;
}
static void air71_platform_snapshot(unsigned phase) {
    bool host=false,pch=false;
    for(unsigned i=0;i<pci_count;i++){
        const struct pci_device *dev=pci_device_at(i);
        const struct package_pci_snapshot *v=&package_pci[phase][i];
        if(package_bdf[i]==0 && v->id==0x16048086)host=true;
        if(package_bdf[i]==248 && v->id==0x9cc38086)pch=true;
        if(package_bdf[i]==16 && !phase)air_gpu=dev;
        struct package_ltr *l=&air_ltr[phase][i];
        if(v->flags&6)package_ltr_read(l,air_ext,(void *)dev);
        else l->state=2;
        if((l->state!=1 && l->state!=2) || (phase && (l->state!=air_ltr[0][i].state ||
            l->offset!=air_ltr[0][i].offset))){air_fault=1;return;}
        if(!phase && l->state==1){
            if(air_links>=AIR71_LTR_MAX){air_fault=2;return;}
            air_index[air_links++]=i;
        }
    }
    if(!host || !pch || !air_gpu_ready() || !air_links){air_fault=3;return;}
    if(!phase){
        uint64_t phys;
        if(vmm_virt_to_phys(AIR71_RC_PAGE,&phys) ||
           !vmm_map_page(AIR71_RC_PAGE,0xc0138000ull,VMM_PAGE_NO_EXECUTE|VMM_PAGE_CACHE_DISABLE) ||
           !vmm_virt_to_phys(AIR71_RC_PAGE,&phys) || phys!=0xc0138000ull){air_fault=7;return;}
        air_bound=true;
    }
    air71_platform_sample(0);
    if(phase)air_finished=true;
}
static bool air71_platform_report(void) {
    bool ok=air_bound && air_finished && !air_fault && air_points>=3;
    console_printf("air71-platform: v=1 fault=%u points=%u links=%u writes=0 forcewake=0 completed=%s\n",
        (uint64_t)air_fault,(uint64_t)air_points,(uint64_t)air_links,ok?"yes":"NO");
    for(unsigned i=0;i<pci_count;i++){
        const struct package_ltr *a=&air_ltr[0][i],*b=&air_ltr[1][i];
        console_printf("air71-ltr: bdf=%u state=%u,%u offset=%u,%u raw=%u,%u\n",
            (uint64_t)package_bdf[i],(uint64_t)a->state,(uint64_t)b->state,(uint64_t)a->offset,
            (uint64_t)b->offset,(uint64_t)a->raw,(uint64_t)b->raw);
    }
    for(unsigned i=0;i<air_points;i++){
        const struct air_point *r=&air_data[i];
        console_printf("air71-rc6: i=%u sample=%u us=%u,%u status=%u rc6=%u\n",
            (uint64_t)i,r->sample,r->begin,r->end,(uint64_t)r->status,(uint64_t)r->rc6);
        for(unsigned j=0;j<air_links;j++)
            console_printf("air71-limit: i=%u bdf=%u raw=%u\n",
                (uint64_t)i,(uint64_t)package_bdf[air_index[j]],(uint64_t)r->ltr[j]);
    }
    return ok;
}
