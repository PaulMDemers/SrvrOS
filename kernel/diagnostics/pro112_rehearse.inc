/* All bindings pinned until reset. Only the flip image can change the plane. */
#include <srvros/air61_read_window.h>
_Static_assert(SLOT112==81920 && LIVE==5175 && WORDS112==6144*FRAME112_COUNT &&
               COUNT(wake_pages112)>RH112_FLUSH,"Pro11,2 slot and map geometry");
extern bool pro112_pinned(uint64_t,uint64_t);
extern bool pro112_pin_flush(uint64_t,uint64_t);
extern bool pro112_publication_cache(uint64_t,uint64_t);
static struct {
    uint64_t base,ticket;
    unsigned tables,bound,restored,flushes,checks;
    bool done;
} rh112;

static bool rh112_dma(uint64_t root) {
    const struct air61_read_series_result *s=vmm_air61_read_window_result();
    if (!s || s->root!=root || s->state!=AIR61_READ_COMPLETE || s->started!=2 ||
        !s->attempted || s->busy || s->fault || s->retired!=2) return false;
    /* Exact previously observed graphics DRHD, including both zero GSTS
     * brackets and zero root address. No translation programming. */
    const unsigned offsets[]={28,0,12,8,12,20,16,20,36,32,36,28};
    const unsigned values[]={0,16,0xc00000,0x20660462,0xc00000,0,0xf0101a,0,0,0,0,0};
    for (unsigned p=0;p<2;p++) {
        const struct air61_read_pass_result *v=vmm_air61_read_window_pass(p);
        if (!v || v->reads!=12 || v->attempts!=12) return false;
        for (unsigned i=0;i<12;i++)
            if (v->offsets[i]!=offsets[i] || v->values[i]!=values[i]) return false;
    }
    return true;
}

/* VMM identity and permission checks require IRQ exclusion. Keep each
 * section short, without masking interrupts for the entire 2 MiB walk. */
static bool rh112_mapping(struct observation *o,unsigned j) {
#ifndef PRO112_HOST
    uint64_t flags;
    __asm__ volatile("pushfq; popq %0; cli":"=r"(flags)::"memory");
#endif
    bool valid=vmm_diagnostic_sole_kernel_root(o->cr3) &&
        (j ? vmm_kernel_mmio_page_matches(o->cr3,WINDOW+4096ull*j,page_pa(j),39,false)
           : wake_route112(o));
#ifndef PRO112_HOST
    __asm__ volatile("pushq %0; popfq"::"r"(flags):"memory","cc");
#endif
    return valid;
}

/* A new read-only window before and after the write transaction. */
static bool rh112_table(const struct observation *source,bool *clean) {
    struct observation o=*source;
    o.mapped=o.retired=0;
    uint64_t start=timer_monotonic_us(),last=start;
    bool valid=start && bridge(&o) &&
        pro112_publication_cache(o.cr3,rh112.base) &&
        !map_until(&o,COUNT(pages)+TABLE_PAGES) && rh112_mapping(&o,0);
    for (unsigned i=0;valid && i<FULL;i++) {
        if (!(i%1024)) {
            unsigned j=COUNT(pages)+i/1024;
            uint64_t now=timer_monotonic_us();
            if (now<last || now-start>1000000 ||
                !rh112_mapping(&o,j)) {
                valid=false;
                break;
            }
            last=now;
        }
        if (read_entry(i)!=entries112[i]) valid=false;
    }
    valid=valid && last>start && rh112_mapping(&o,0);
    *clean=retire(&o);
    if (!*clean || !valid) return false;
    rh112.tables++;
    return true;
}

static bool rh112_prepare(const struct observation *o,bool *clean) {
    rh112.base=lease112.candidate;
    rh112.ticket=lease112.generation;
    if (!rh112.base || rh112.base%2097152 || rh112.base>TABLE-RAM112_PAGES*4096 ||
        !rh112.ticket || lease112.used!=RAM112_PAGES || !matches112(RAM112_PAGES) ||
        hash112(entries112,FULL)!=lease112.original || !rh112_dma(o->cr3) ||
        !pro112_pinned(rh112.base,rh112.ticket) ||
        wake_pages112[RH112_FLUSH]!=0x101000) return false;
    for (unsigned i=0;i<WORDS112/1024+2;i++)
        if (wake_pages112[RH112_FIRST-1+i]!=0x200000+4*SLOT112+(i*4096)-4096) return false;
    for (unsigned i=SLOT112-1;i<=SLOT112+WORDS112;i++)
        if (entries112[i]!=STOLEN+1) return false;
    return rh112_table(o,clean) && pro112_pin_flush(rh112.base,rh112.ticket);
}

#ifdef PRO112_HOST
static uint32_t rh112_read(unsigned);
static void rh112_store(unsigned,uint32_t);
static bool rh112_invalidate(void);
#else
/* Index zero and WORDS112+1 are read-only neighbors. */
#define RH112_VA (WAKE112_VA+RH112_FIRST*4096ull)
static uint32_t rh112_read(unsigned n) {
    return *(volatile const uint32_t *)(RH112_VA-4+4ull*n);
}
static void rh112_store(unsigned n,uint32_t word) {
    *(volatile uint32_t *)(RH112_VA+4ull*n)=word;
}
static bool rh112_invalidate(void) {
    volatile uint32_t *reg=(volatile uint32_t *)(WAKE112_VA+4096ull*RH112_FLUSH+8);
    *reg=1;
    return *reg!=UINT32_MAX; /* Posting read only, never grounds to unpin. */
}
#endif

#ifdef SRVROS_PRO112_FLIP
static bool fp112_return_valid(void);
#endif
static bool rh112_guard(struct hsw_wake_result *r,const struct hsw_wake_io *io) {
#ifdef SRVROS_PRO112_FLIP
    if (!fp112_return_valid()) return false;
#endif
    return park_check112(r,io,3) && rh112_read(0)==STOLEN+1 &&
        rh112_read(WORDS112+1)==STOLEN+1 && hsw_wake_held(r,io);
}
static bool rh112_compare(struct hsw_wake_result *r,const struct hsw_wake_io *io,bool bound) {
    for (unsigned n=0;n<WORDS112+2;n++) {
        if (!(n%1024) && !rh112_guard(r,io)) return false;
        uint32_t expected=bound ? lease112.copy[n] : entries112[SLOT112-1+n];
        if (rh112_read(n)!=expected) return false;
    }
    rh112.checks++;
    return true;
}
#ifdef SRVROS_PRO112_FLIP
#include "pro112_flip.inc"
#endif
static bool rh112_run(struct hsw_wake_result *r,const struct hsw_wake_io *io) {
    if (park112.verified!=2 || rh112.tables!=1 || rh112.bound || rh112.flushes ||
        !pro112_pinned(rh112.base,rh112.ticket) || !rh112_compare(r,io,false)) return false;
    for (unsigned pass=0;pass<2;pass++) {
#ifdef SRVROS_PRO112_FLIP
        if (pass && !fp112_pair(r,io)) return false;
#endif
        /* The physical pages are packed. Skip every slot tail in both
         * directions and revalidate at each surface boundary. */
        for (unsigned j=0;j<RAM112_PAGES;j++) {
            if ((!(j%128) || !(j%LIVE)) && !rh112_guard(r,io)) return false;
            unsigned page=pass ? RAM112_PAGES-1-j : j;
            unsigned k=journal112(page)-1;
            if (k>=WORDS112 || k%SLOT112_PAGES>=LIVE) return false;
            uint32_t old=entries112[SLOT112+k],entry=(uint32_t)rh112.base+4096*page+1;
            if (old!=STOLEN+1 || entry!=lease112.copy[k+1] ||
                rh112_read(k+1)!=(pass ? entry : old)) return false;
            uint32_t next=pass ? old : entry;
            rh112_store(k,next);
            if (pass) rh112.restored++; else rh112.bound++;
            if (rh112_read(k+1)!=next) return false;
        }
        if (!rh112_guard(r,io) || !rh112_invalidate()) return false;
        rh112.flushes++;
        if (!rh112_guard(r,io) || !rh112_compare(r,io,!pass)) return false;
    }
    rh112.done=pro112_pinned(rh112.base,rh112.ticket) && rh112_guard(r,io);
    return rh112.done;
}
static void rh112_report(void) {
    unsigned plane_writes=0;
#ifdef SRVROS_PRO112_FLIP
    plane_writes=fp112.arms;
#endif
#ifdef SRVROS_PRO112_DUAL
    console_printf("pro112-dual: v=1 slots=2 first=81920 second=88064 pages=5175 tail=969 journal=12290\n");
#endif
    console_printf("pro112-rehearse: v=1 base=%x ticket=%u first=81920 bound=%u restored=%u invalidations=%u checks=%u tables=%u done=%u plane_writes=%u ownership=0\n",
        rh112.base,rh112.ticket,(uint64_t)rh112.bound,(uint64_t)rh112.restored,
        (uint64_t)rh112.flushes,(uint64_t)rh112.checks,(uint64_t)rh112.tables,(uint64_t)rh112.done,
        (uint64_t)plane_writes);
#ifdef SRVROS_PRO112_FLIP
    fp112_report();
#endif
}
