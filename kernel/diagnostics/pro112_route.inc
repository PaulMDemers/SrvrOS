/* Private observer, before USB or user address spaces. Bracket the full
 * GGTT census without changing any well or acknowledging interrupts. */
#include <srvros/display_resource_audit.h>
_Static_assert(DISPLAY_RESOURCE_COUNT==26 && COUNT(pages)==DISPLAY_RESOURCE_PAGES+2,
               "Haswell route pages plus well and fences");

static bool route112_wells(const struct observation *o,uint32_t out[4]) {
    if (!bridge(o)) return false;
    for (unsigned i=0;i<4;i++) out[i]=load(0x45400+4*i);
    if (!display_resource_well_on(out)) return false;
    for (unsigned i=0;i<4;i++) if (out[i]!=o->s[1].well[i]) return false;
    return true;
}

static bool route112_capture(const struct observation *o,struct display_resource_snapshot *r) {
    const struct snapshot *s=&o->s[1];
    if (!o->complete || !expected_plane(s) || o->retired || o->mapped<COUNT(pages)) return false;
    uint64_t pa;
    for (unsigned i=0;i<COUNT(pages);i++) {
        if (!vmm_virt_to_phys_in_space(o->cr3,WINDOW+4096*i,&pa) || pa!=page_pa(i)) return false;
    }
    r->begin=timer_monotonic_us();
    if (!r->begin || !route112_wells(o,r->before)) return false;
    bool valid=true;
    for (unsigned i=0;i<DISPLAY_RESOURCE_COUNT;i++) {
        unsigned reg=display_resource_offsets[i];
        r->raw[i]=load(reg);
        r->read_count++;
        if (r->raw[i]==UINT32_MAX) { valid=false; break; }
    }
    bool after=route112_wells(o,r->after) && bridge(o);
    r->end=timer_monotonic_us();
    if (!after || !valid || r->end<=r->begin || r->end-r->begin>100000 ||
        r->raw[3]!=s->conf || r->raw[7]!=s->ddi ||
        r->raw[8]!=s->plane[0] || r->raw[14]!=s->plane[6]) return false;
    r->state=1;
    return true;
}

static bool route112_same(const struct display_resource_snapshot r[2]) {
    if (r[0].state!=1 || r[1].state!=1 || r[1].begin<=r[0].end ||
        r[0].read_count!=DISPLAY_RESOURCE_COUNT || r[1].read_count!=DISPLAY_RESOURCE_COUNT) return false;
    for (unsigned i=0;i<DISPLAY_RESOURCE_COUNT;i++) if (r[0].raw[i]!=r[1].raw[i]) return false;
    return true;
}

static void route112_report(const struct display_resource_snapshot r[2],bool clean) {
    for (unsigned n=0;n<2;n++) {
        const struct display_resource_snapshot *s=&r[n];
        console_printf("pro112-route: phase=%u valid=%u reads=%u begin=%u end=%u\n",
            (uint64_t)n,(uint64_t)s->state,(uint64_t)s->read_count,s->begin,s->end);
        for (unsigned i=0;i<4;i++)
            console_printf("pro112-route-well: phase=%u index=%u before=%x after=%x\n",
                (uint64_t)n,(uint64_t)i,(uint64_t)s->before[i],(uint64_t)s->after[i]);
        for (unsigned i=0;i<s->read_count;i++)
            console_printf("pro112-route-word: phase=%u index=%u offset=%x value=%x\n",
                (uint64_t)n,(uint64_t)i,(uint64_t)display_resource_offsets[i],(uint64_t)s->raw[i]);
    }
    console_printf("pro112-route-end: v=1 stable=%u retired=%u writes=0 ownership=0\n",
        (uint64_t)route112_same(r),(uint64_t)clean);
}
