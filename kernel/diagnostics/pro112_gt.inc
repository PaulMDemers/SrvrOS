/* Reuse the first retired display VA for one read-only page at a time.
 * Only the request exception and always-on acknowledgement are reachable. */
#include <srvros/intel_gt_preflight.h>
struct gt112 {
    struct observation *o;
    uint32_t reg;
    bool poison;
    unsigned retired;
};
static bool gt_guard(void *ctx) {
    struct gt112 *g=ctx;
    return !g->reg && !g->poison && g->o->mapped==g->o->retired &&
        display_profile_is_pro112_board() && bridge(g->o);
}
static bool gt_endpoint(void *ctx,struct intel_gt_endpoint *e) {
    struct gt112 *g=ctx;
    if (!gt_guard(ctx)) return false;
    *e=(struct intel_gt_endpoint){BASE,pci_read_config32(g->o->gpu,0xfc),
                                      pci_read_config32(g->o->gpu,0xe8)};
    return true;
}
static bool gt_exact(struct gt112 *g) {
    uint64_t pa;
    return g->reg && !g->poison && vmm_current_address_space()==g->o->cr3 &&
        vmm_virt_to_phys_in_space(g->o->cr3,WINDOW,&pa) && pa==BASE+(g->reg&~4095u);
}
static bool gt_unmap(void *ctx) {
    struct gt112 *g=ctx;
    uint64_t pa;
    if (!gt_exact(g) || !vmm_unmap_page_in_space(g->o->cr3,WINDOW,&pa) ||
        pa!=BASE+(g->reg&~4095u) || vmm_virt_to_phys_in_space(g->o->cr3,WINDOW,&pa)) {
        g->poison=true;
        return false;
    }
    g->reg=0;
    g->retired++;
    return true;
}
static bool gt_map(void *ctx,uint32_t page) {
    struct gt112 *g=ctx;
    uint64_t pa;
    if (!gt_guard(ctx) || vmm_virt_to_phys_in_space(g->o->cr3,WINDOW,&pa)) return false;
    if (page==(INTEL_GT_REQUEST&~4095u)) g->reg=INTEL_GT_REQUEST;
    else if (page==(INTEL_GT_ACK&~4095u)) g->reg=INTEL_GT_ACK;
    else return false;
    bool ok=vmm_map_page_in_space(g->o->cr3,WINDOW,BASE+page,VMM_PAGE_CACHE_DISABLE|VMM_PAGE_NO_EXECUTE);
    if (ok && gt_exact(g)) return true;
    if (!ok && !vmm_virt_to_phys_in_space(g->o->cr3,WINDOW,&pa)) g->reg=0;
    else gt_unmap(g);
    return false;
}
static bool gt_read(void *ctx,uint32_t reg,uint32_t *v) {
    struct gt112 *g=ctx;
    if ((reg!=INTEL_GT_REQUEST && reg!=INTEL_GT_ACK) || reg!=g->reg ||
        !bridge(g->o) || !gt_exact(g)) return false;
#ifdef PRO112_HOST
    extern uint32_t pro112_test_gt(uint32_t);
    *v=pro112_test_gt(reg);
#else
    *v=*(volatile const uint32_t *)(WINDOW+(reg&4095u));
#endif
    return true;
}
static uint64_t gt_now(void *ctx) {
    (void)ctx;
    return timer_monotonic_us();
}
/* Classify the same nominal 8 KiB extent as the Air without mapping it. */
static bool gt_nvs(const struct limine_memmap_response *m,uint32_t address) {
    uint64_t page=address&~4095u,end=(uint64_t)address+8192;
    if (!page || end>1ull<<32) return false;
    bool found=false;
    for (unsigned i=0;i<m->entry_count;i++) {
        const struct limine_memmap_entry *e=m->entries[i];
        if (e->base>=end || e->base+e->length<=page) continue;
        if (found || e->type!=LIMINE_MEMMAP_ACPI_NVS || e->base>page ||
            e->base+e->length<end) return false;
        found=true;
    }
    return found;
}
static bool gt_probe(struct gt112 *g,struct intel_gt_preflight_result *r,unsigned phase) {
    const struct intel_gt_preflight_io io={g,gt_guard,gt_endpoint,gt_map,gt_read,gt_unmap,gt_now};
    bool ok=intel_gt_preflight_pro112(r,&io) && gt_guard(g);
    console_printf("pro112-gt: phase=%u status=%u maps=%u reads=%u request=%x ack=%x asls=%x swsci=%x begin=%u end=%u\n",
        (uint64_t)phase,(uint64_t)r->status,(uint64_t)r->maps,
        (uint64_t)(r->sample[0].reads+r->sample[1].reads),(uint64_t)r->sample[0].requests,
        (uint64_t)r->sample[0].ack,(uint64_t)r->endpoint.asls,(uint64_t)r->endpoint.swsci,
        r->sample[0].begin_us,r->sample[1].end_us);
    return ok;
}
static bool gt_equal(const struct intel_gt_preflight_result *a,const struct intel_gt_preflight_result *b) {
    return a->sample[1].end_us<=b->sample[0].begin_us &&
        a->endpoint.asls==b->endpoint.asls && a->endpoint.swsci==b->endpoint.swsci &&
        a->sample[0].requests==b->sample[0].requests && a->sample[0].ack==b->sample[0].ack;
}
