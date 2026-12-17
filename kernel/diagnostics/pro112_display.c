/* Boot-only, private Pro11,2 Retina kernel. Observe the inherited display
 * without the legacy PCI initializer. Only the private flip image may arm a surface. */
#include <limine.h>
#include <stddef.h>
#include <srvros/console.h>
#include <srvros/display_profile.h>
#include <srvros/intel_boot_claim.h>
#include <srvros/package_audit.h>
#include <srvros/pro112_surface.h>
#include <srvros/timer.h>
#include <srvros/vmm.h>

#define WINDOW 0xffffc001f5d00000ull
#define BASE 0xa0000000ull
#define ENABLE (1u << 31)
#define COUNT(a) (sizeof(a) / sizeof((a)[0]))
static const unsigned pages[] = {0x45000,0x6f000,0x7f000,0x60000,0x61000,0x62000,
                                 0x70000,0x71000,0x72000,0x100000,
#ifdef SRVROS_PRO112_ROUTE
                                 0x41000,0x64000,0x68000,0x69000,
#endif
};
static const unsigned plane_regs[] = {0x180,0x184,0x188,0x19c,0x1a4,0x1ac,0x080,0x084};
struct snapshot {
    uint32_t well[4], ddi, conf, htotal, vtotal, vblank, source, plane[8];
    uint32_t fence[64];
    unsigned pipe;
};
struct edge { uint64_t lo, hi; uint32_t frame, line; };
struct observation {
    const struct pci_device *gpu;
    uint64_t cr3;
    bool complete;
#ifdef SRVROS_PRO112_FLIP
    bool flip_window;
    uint32_t expected_surface;
#endif
    unsigned mapped, retired, samples, edges;
    struct snapshot s[2];
    struct edge edge[5];
};

static uint32_t config(void *ctx, unsigned off) {
    return pci_read_config32(ctx, off);
}
static bool identity(const struct observation *o) {
    const struct pci_device *g = o->gpu;
    if (!intel_boot_check(INTEL_BOOT_OBSERVER,g) || vmm_current_address_space()!=o->cr3) return false;
    struct package_pci_snapshot pm;
    package_pci_read(&pm,config,(void *)g);
    return pm.state==1 && (pm.flags&1) && !(pm.pm&3) && (pm.command&2) &&
        pm.id==0x0d268086 && pci_read_config32(g,8)==0x03000008 &&
        pci_read_config32(g,0x2c)==0x012e106b &&
        pci_read_config32(g,0x10)==0xa0000004 && !pci_read_config32(g,0x14) &&
        pci_read_config32(g,0x18)==0x9000000c && !pci_read_config32(g,0x1c);
}
static bool reserved(const struct limine_memmap_response *map) {
    if (!map || !map->entries || !map->entry_count || map->entry_count>4096) return false;
    for (uint64_t i=0;i<map->entry_count;i++) {
        const struct limine_memmap_entry *e=map->entries[i];
        if (!e || e->length>UINT64_MAX-e->base) return false;
        if (e->length && e->base<BASE+0x400000 && e->base+e->length>BASE &&
            e->type!=LIMINE_MEMMAP_RESERVED) return false;
    }
    return true;
}

/* Fixed register lists only. No AUX, interrupt status, GTT or GT accesses. */
static uint32_t load(unsigned reg) {
#ifdef PRO112_HOST
    extern uint32_t pro112_test_read(unsigned);
    return pro112_test_read(reg);
#else
    for (unsigned i=0;i<COUNT(pages);i++)
        if ((reg&~4095u)==pages[i] && !(reg&3))
            return *(volatile const uint32_t *)(WINDOW+4096*i+(reg&4095));
    return UINT32_MAX;
#endif
}
static bool powered(struct snapshot *s, bool first) {
    for (unsigned i=0;i<4;i++) {
        uint32_t v=load(0x45400+4*i);
        if (v==UINT32_MAX || !(v&(1u<<30)) || (!first && v!=s->well[i])) return false;
        s->well[i]=v;
    }
    return true;
}
static const char *sample(struct snapshot *s) {
    if (!powered(s,true)) return "well";
    s->ddi=load(0x6f400);
    s->conf=load(0x7f008);
    unsigned route=(s->ddi>>12)&7;
    /* Haswell TRANS_DDI_EDP_INPUT: A always on or A/B/C on/off. */
    if (!(s->ddi&ENABLE) || s->conf==UINT32_MAX || (s->conf>>30)!=3 ||
        (route && (route<4 || route>6))) return "edp";
    s->pipe=route ? route-4 : 0;
    s->htotal=load(0x6f000);
    s->vtotal=load(0x6f00c);
    s->vblank=load(0x6f010);
    s->source=load(0x6001c+4096*s->pipe);
    if (s->htotal==UINT32_MAX || s->vtotal==UINT32_MAX ||
        s->vblank==UINT32_MAX || s->source==UINT32_MAX) return "timing";
    for (unsigned i=0;i<COUNT(plane_regs);i++) {
        s->plane[i]=load(0x70000+4096*s->pipe+plane_regs[i]);
        if (s->plane[i]==UINT32_MAX) return "plane";
    }
    /* Linux i915 Haswell model: 32 Gen6-style low/high register pairs. */
    for (unsigned i=0;i<64;i++) {
        s->fence[i]=load(0x100000+4*i);
        if (s->fence[i]==UINT32_MAX) return "fence";
    }
    return powered(s,false) ? NULL : "well-change";
}
static bool same(const struct snapshot *a,const struct snapshot *b) {
    if (a->ddi!=b->ddi || a->conf!=b->conf || a->source!=b->source ||
        a->htotal!=b->htotal || a->vtotal!=b->vtotal || a->vblank!=b->vblank) return false;
    for (unsigned i=0;i<4;i++) if (a->well[i]!=b->well[i]) return false;
    for (unsigned i=0;i<8;i++) if (a->plane[i]!=b->plane[i]) return false;
    for (unsigned i=0;i<64;i++) if (a->fence[i]!=b->fence[i]) return false;
    return true;
}
static const char *measure(struct observation *o) {
    unsigned base=0x70000+4096*o->s[0].pipe;
    uint64_t start=timer_monotonic_us(), last=start, previous=start;
    uint32_t frame=load(base+0x40);
    for (unsigned n=0;n<500000;n++) {
        uint64_t before=timer_monotonic_us();
        uint32_t next=load(base+0x40);
        uint64_t after=timer_monotonic_us();
        if (before<last || after<before || after-start>120000) return "clock";
        if (next!=frame) {
            if (next-frame!=1) return "frame-gap";
            uint32_t line=load(base);
            if (line==UINT32_MAX) return "scanline";
            o->edge[o->edges++]=(struct edge){previous,after,next,line};
            if (o->edges==COUNT(o->edge)) return NULL;
            frame=next;
        }
        last=after;
        previous=before;
        __asm__ volatile("pause");
    }
    return "poll-limit";
}

static uint64_t page_pa(unsigned i) {
    return BASE+(i<COUNT(pages) ? pages[i] : 0x200000+4096*(i-COUNT(pages)));
}
static bool plane_write112(const struct observation *o,unsigned i) {
#ifdef SRVROS_PRO112_FLIP
    return o->flip_window && i<COUNT(pages) && pages[i]==0x70000;
#else
    (void)o; (void)i;
    return false;
#endif
}
static const char *map_until(struct observation *o,unsigned limit) {
    for (unsigned i=o->mapped;i<limit;i++) {
        uint64_t va=WINDOW+4096*i,pa=page_pa(i),actual;
        if (vmm_virt_to_phys_in_space(o->cr3,va,&actual)) return "occupied";
        bool ok=vmm_map_page_in_space(o->cr3,va,pa,VMM_PAGE_CACHE_DISABLE|VMM_PAGE_NO_EXECUTE|
                                      (plane_write112(o,i) ? VMM_PAGE_WRITABLE : 0));
        bool present=vmm_virt_to_phys_in_space(o->cr3,va,&actual);
        if (present || ok) o->mapped++;
        if (!ok || !present || actual!=pa) return "mapping";
    }
    return NULL;
}

#include "pro112_ggtt.inc"
#ifdef SRVROS_PRO112_ROUTE
#include "pro112_route.inc"
#endif
#ifdef SRVROS_PRO112_BIND
#include "pro112_bind.inc"
#ifdef SRVROS_PRO112_GT
#include "pro112_gt.inc"
#ifdef SRVROS_PRO112_OPREGION
#include "pro112_opregion.inc"
#endif
#endif
#endif

static const char *observe(struct observation *o,const struct limine_framebuffer *fb,
                           const struct limine_memmap_response *mem) {
    if (!display_profile_is_pro112_board() || !o->cr3 || !timer_reference_ready() ||
        !reserved(mem)) return "host";
    struct pro112_surface surface;
    const struct pci_device *g=o->gpu;
    const char *view=pro112_surface_check(g,fb,vmm_virt_to_phys,&surface);
    if (surface.pages!=5175 || surface.offset) return surface.offset ? "offset" : view;
    if (g->bar[0]!=0xa0000004 || g->bar[1] || !intel_boot_claim(INTEL_BOOT_OBSERVER,g) ||
        !identity(o)) return "identity";
    const char *error=map_until(o,COUNT(pages));
    if (error) return error;
    if (!identity(o)) return "pci-change";
    const char *status=sample(&o->s[0]);
    if (status) return status;
    o->samples++;
    const char *timing=measure(o);
    if (!identity(o)) return "pci-change";
    status=sample(&o->s[1]);
    if (status) return status;
    o->samples++;
    if (!identity(o) || !same(&o->s[0],&o->s[1])) return "unstable";
    o->complete=!timing;
    return timing ? timing : "observed";
}

static bool retire(struct observation *o) {
    if (vmm_current_address_space()!=o->cr3) return false;
    for (unsigned n=o->mapped;n;n--) {
        uint64_t va=WINDOW+4096*(n-1),pa=page_pa(n-1),actual;
        if (!vmm_virt_to_phys_in_space(o->cr3,va,&actual) || actual!=pa ||
            !vmm_unmap_page_in_space(o->cr3,va,&actual) || actual!=pa ||
            vmm_virt_to_phys_in_space(o->cr3,va,&actual)) continue;
        o->retired++;
    }
    return o->retired==o->mapped;
}

static void report(const struct observation *o,const char *status) {
    const struct snapshot *s=&o->s[0];
    console_printf("pro112-wells: w0=%x w1=%x w2=%x w3=%x ddi=%x conf=%x\n",
        (uint64_t)s->well[0],(uint64_t)s->well[1],(uint64_t)s->well[2],(uint64_t)s->well[3],
        (uint64_t)s->ddi,(uint64_t)s->conf);
    if (o->samples) {
        console_printf("pro112-pipe: index=%u source=%x htotal=%x vtotal=%x vblank=%x\n",
            (uint64_t)s->pipe,(uint64_t)s->source,(uint64_t)s->htotal,(uint64_t)s->vtotal,(uint64_t)s->vblank);
        console_printf("pro112-plane: control=%x linear=%x stride=%u surface=%x offset=%x live=%x cursor=%x cursor_base=%x\n",
            (uint64_t)s->plane[0],(uint64_t)s->plane[1],(uint64_t)s->plane[2],(uint64_t)s->plane[3],
            (uint64_t)s->plane[4],(uint64_t)s->plane[5],(uint64_t)s->plane[6],(uint64_t)s->plane[7]);
        for (unsigned i=0;i<32;i++)
            console_printf("pro112-fence: index=%u raw=%x\n",(uint64_t)i,
                ((uint64_t)s->fence[i*2+1]<<32)|s->fence[i*2]);
    }
    for (unsigned i=0;i<o->edges;i++) {
        const struct edge *e=&o->edge[i];
        console_printf("pro112-edge: index=%u frame=%u line=%x lo_us=%u hi_us=%u\n",
            (uint64_t)i,(uint64_t)e->frame,(uint64_t)e->line,e->lo,e->hi);
    }
    console_printf("pro112-display: v=1 status=%s samples=%u mapped=%u retired=%u edges=%u writes=0 ownership=0\n",
        status,(uint64_t)o->samples,(uint64_t)o->mapped,(uint64_t)o->retired,(uint64_t)o->edges);
}

#ifdef SRVROS_PRO112_WAKE
#include "pro112_wake.inc"
#endif
extern bool pro112_reservation_trial(uint64_t base);

static bool reserve_after_retirement(const struct ggtt_audit *a,bool clean) {
    if (!clean) return false;
    if (a->passes!=2 || !a->runs || !a->reserved_ram || !a->reserved_table ||
        !a->candidate || !a->rechecked) {
        console_write("pro112-reserve: v=1 status=skipped\n");
        return true;
    }
    return pro112_reservation_trial(a->candidate);
}

bool pro112_display_boot(const struct limine_framebuffer_response *r,const struct limine_memmap_response *mem) {
    struct observation o={.gpu=pci_find_by_class(3,0),.cr3=vmm_kernel_address_space()};
    const struct limine_framebuffer *fb=r && r->framebuffer_count==1 && r->framebuffers ? r->framebuffers[0] : NULL;
    const char *status=observe(&o,fb,mem);
#ifdef SRVROS_PRO112_ROUTE
    struct display_resource_snapshot routes[2]={0};
    bool initial=route112_capture(&o,&routes[0]);
#endif
    struct ggtt_audit audit={0};
    const char *result=o.complete ? audit_ggtt(&o,mem,&audit) : "display";
#ifdef SRVROS_PRO112_ROUTE
    if (initial && audit.passes==2 && audit.runs) route112_capture(&o,&routes[1]);
#endif
    bool clean=!o.mapped || retire(&o);
#ifdef SRVROS_PRO112_ROUTE
    route112_report(routes,clean);
#endif
    report(&o,clean ? status : "retirement");
    report_ggtt(&audit,clean ? result : "retirement");
#ifdef SRVROS_PRO112_BIND
    if (!clean || !plan112(&audit,&o.s[1]))
        console_write("pro112-bind: v=1 status=refused ownership=0 gpu_writes=0\n");
#endif
#ifdef SRVROS_PRO112_GT
    struct gt112 g={.o=&o};
    struct intel_gt_preflight_result a={0},b={0};
    bool first=clean && lease112.candidate && gt_probe(&g,&a,0);
    if (g.poison || g.reg || !reserve_after_retirement(&audit,clean)) return false;
    bool stable=first && lease112.generation && gt_probe(&g,&b,1) && gt_equal(&a,&b);
    console_printf("pro112-gt-end: v=1 stable=%u retired=%u nvs=%u retained=%u engine_reads=0 writes=0 ownership=0\n",
        (uint64_t)stable,(uint64_t)g.retired,(uint64_t)(stable && gt_nvs(mem,a.endpoint.asls)),
        (uint64_t)(g.poison || g.reg));
#ifdef SRVROS_PRO112_OPREGION
#ifdef SRVROS_PRO112_WAKE
    bool idle=
#endif
    op_report(&g,mem,stable && !a.sample[0].requests && !a.sample[0].ack &&
              a.endpoint.asls==OP112 && a.endpoint.swsci==0x8000);
#ifdef SRVROS_PRO112_WAKE
    if (!g.poison && !g.reg)
        return wake_trial112(&g,mem,idle && pro112_route_pair_matches(&routes[0],&routes[1]));
#endif
#endif
    return !g.poison && !g.reg;
#else
    return reserve_after_retirement(&audit,clean);
#endif
}
