/* Only the always-on status and residency page.
 * No forcewake, PCI walks, output or MMIO in the coordinated wait. */
#ifdef SRVROS_AIR71_VCS1_RTC
/* Borrow the existing cold page only while the graphics callback is live. */
static uint64_t rc6_page;
static struct rc6_cadence {
    uint64_t tsc,us[8];
    uint32_t ticks[8];
    bool excess;
} cadence[AP_PROBE_ROUNDS];
static uint64_t elapsed_ticks;
static uint32_t prior_ticks;
static bool rc6_advance(uint32_t ticks) {
    if(ticks==UINT32_MAX)return false;
    elapsed_ticks+=(uint32_t)(ticks-prior_ticks);
    prior_ticks=ticks;
    /* Even a wrap must fit inside the entire 900 ms capture budget. */
    return elapsed_ticks*1280<=900000000+1280;
}
#else
#include "air71_gpu_ready.inc"
#define rc6_page AIR71_RC_PAGE
static const struct pci_device *rc6_gpu;
static bool rc6_bound,rc6_clean;
#endif
static struct rc6_point {
    uint64_t begin,end;
    uint32_t status,ticks;
} rc6_data[AP_PROBE_ROUNDS][2];

#ifndef SRVROS_AIR71_VCS1_RTC
static bool rc6_bind(void) {
    bool host=false,pch=false;
    uint64_t phys,n=pci_device_count();
    if(admission.vm || n>PCI_MAX_DEVICES)return false;
    for(unsigned i=0;i<n;i++) {
        const struct pci_device *dev=pci_device_at(i);
        if(!dev)return false;
        if(dev->bus)continue;
        unsigned id=(dev->device<<3)|dev->function;
        if(id==0)host=config_read((void *)dev,0)==0x16048086;
        if(id==248)pch=config_read((void *)dev,0)==0x9cc38086;
        if(id==16)rc6_gpu=dev;
    }
    if(!host || !pch || !air_gpu_ready(rc6_gpu) || vmm_virt_to_phys(AIR71_RC_PAGE,&phys))
        return false;
    rc6_bound=vmm_map_page(AIR71_RC_PAGE,0xc0138000ull,VMM_PAGE_NO_EXECUTE|VMM_PAGE_CACHE_DISABLE);
    return rc6_bound && vmm_virt_to_phys(AIR71_RC_PAGE,&phys) && phys==0xc0138000ull;
}
#endif
static bool rc6_point_read(struct rc6_point *r,uint64_t anchor) {
    r->begin=timer_monotonic_us()-anchor;
    r->status=*(volatile const uint32_t *)(rc6_page+0x60);
    r->ticks=*(volatile const uint32_t *)(rc6_page+0x108);
    r->end=timer_monotonic_us()-anchor;
    return r->end>=r->begin && r->end-r->begin<=100 && r->end<900000 &&
           r->status!=UINT32_MAX && r->ticks!=UINT32_MAX;
}
static bool rc6_round(unsigned seq,unsigned peer,unsigned *delivered) {
    struct rc6_point *a=rc6_data[seq-1],*b=a+1;
    uint64_t anchor=backstop.last;
#ifdef SRVROS_AIR71_VCS1_RTC
    struct rc6_cadence *r=&cadence[seq-1];
    uint64_t tsc=air_mwait_tsc();
#endif
    if(!rc6_point_read(a,anchor))return false;
#ifdef SRVROS_AIR71_VCS1_RTC
    if(seq==1)prior_ticks=a->ticks;
    if(!rc6_advance(a->ticks))return false;
#endif
    bool ok=allidle_round(seq,peer,delivered);
    if(!rc6_point_read(b,anchor))return false;
    const struct idle_sample *v=&samples[seq-1];
    uint32_t ticks=b->ticks-a->ticks;
    if(!ok || a->end>v->age || b->begin<v->age+v->us || b->end-a->begin>15000)return false;
    bool excess=(uint64_t)ticks*1280>(b->end-a->begin)*1000+1280;
#ifdef SRVROS_AIR71_VCS1_RTC
    r->excess=excess;
    r->tsc=air_mwait_tsc()-tsc;
    if(!rc6_advance(b->ticks))return false;
    /* Keep short-window outliers visible. Observe successive updates only
     * after peer release, with no delay loop or extra forcewake request. */
    uint64_t last=b->end;
    for(unsigned i=0;i<8;i++) {
        r->ticks[i]=*(volatile const uint32_t *)(rc6_page+0x108);
        uint64_t now=timer_monotonic_us()-anchor;
        if(now<last || now-b->end>100 || now>=900000 || !rc6_advance(r->ticks[i]))return false;
        r->us[i]=now-b->end;
        last=now;
    }
    /* One continuous bracket includes all intervening gaps and samples.
     * The outer guarded pair is independently checked by the collector. */
    return seq<AP_PROBE_ROUNDS ||
           elapsed_ticks*1280<=(last-rc6_data[0][0].begin)*1000+1280;
#else
    return !excess;
#endif
}
#ifdef SRVROS_AIR71_VCS1_RTC
static void rc6_report(void) {
    if(!attempted)return;
    console_printf("ap-rc6: v=3 vcs1=10 borrowed=1 burst=8 rounds=%u\n",(uint64_t)attempted);
#else
static void rc6_release(void) {
    uint64_t phys;
    rc6_clean=!rc6_bound || (vmm_unmap_page(AIR71_RC_PAGE,&phys) && phys==0xc0138000ull &&
              !vmm_virt_to_phys(AIR71_RC_PAGE,&phys) && air_gpu_ready(rc6_gpu));
    console_printf("ap-rc6: v=1 vcs1=64 stores=0 bound=%u released=%u rounds=%u\n",
        (uint64_t)rc6_bound,(uint64_t)rc6_clean,(uint64_t)attempted);
#endif
    for(unsigned i=0;i<attempted;i++) {
        const struct rc6_point *a=rc6_data[i],*b=a+1;
        console_printf("ap-rc6: n=%u us=%u,%u,%u,%u status=%u,%u ticks=%u,%u\n",
            (uint64_t)i+1,a->begin,a->end,b->begin,b->end,(uint64_t)a->status,
            (uint64_t)b->status,(uint64_t)a->ticks,(uint64_t)b->ticks);
#ifdef SRVROS_AIR71_VCS1_RTC
        const struct rc6_cadence *r=&cadence[i];
        console_printf("ap-cadence: n=%u tsc=%u excess=%u",(uint64_t)i+1,r->tsc,(uint64_t)r->excess);
        for(unsigned j=0;j<8;j++)
            console_printf(" %u,%u",r->us[j],(uint64_t)r->ticks[j]);
        console_write("\n");
#endif
    }
}
