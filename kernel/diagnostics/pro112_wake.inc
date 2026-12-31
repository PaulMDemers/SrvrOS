/* Dedicated one-shot diagnostic. The observer has retired every prior
 * mapping. Recheck the route and firmware in the sole boot root. */
#include "pro112_route_profile.h"
#if defined(SRVROS_AIR61_PARK_ONCE) || defined(SRVROS_AIR61_FLIP_ONCE) || defined(SRVROS_AIR61_MOTION)
#error "Pro image cannot include Air engine or display programming"
#endif
#include "haswell_wake_core.h"
static const unsigned wake_pages112[]={0xa000,0x130000,0x138000,0x2000,0x12000,0x1a000,0x22000,0x4000,0x120000,
#ifdef SRVROS_PRO112_PARK_ONCE
    0x20f000, /* GGTT indices 0x3c00..0x3fff, read only */
#ifdef SRVROS_PRO112_REHEARSE
    0x24f000,0x250000,0x251000,0x252000,0x253000,0x254000,0x255000,0x256000,
#ifdef SRVROS_PRO112_DUAL
    0x257000,0x258000,0x259000,0x25a000,0x25b000,0x25c000,
#endif
    0x101000,
#ifdef SRVROS_PRO112_FLIP
    0x200000,0x201000,0x202000,0x203000,0x204000,0x205000, /* firmware PTEs, RO */
#endif
#endif
#endif
};
#ifdef SRVROS_PRO112_REHEARSE
/* One read-only neighbor at each end of the consecutive PTE pages. */
enum { RH112_FIRST=11, RH112_FLUSH=RH112_FIRST+WORDS112/1024+1 };
#endif
static bool wake_writable112(unsigned i) {
#ifdef SRVROS_PRO112_PARK_ONCE
    if (i==6) return true; /* BCS only */
#endif
#ifdef SRVROS_PRO112_REHEARSE
    if ((i>=RH112_FIRST && i<RH112_FLUSH-1) || i==RH112_FLUSH) return true;
#endif
    return i==0;
}
#define WAKE112_VA (WINDOW+4096ull*COUNT(pages))
extern bool pro112_wake_cache(uint64_t,const unsigned *,unsigned);

/* No callback context in the shared wake core. Only valid inside the
 * single IRQ-excluded transaction. Never retain a stack pointer on exit. */
static struct observation *wake_owner112;
static bool wake_used112;
static bool wake_mapping112(unsigned i) {
    return vmm_kernel_mmio_page_matches(wake_owner112->cr3,WAKE112_VA+4096ull*i,
                                        BASE+wake_pages112[i],39,wake_writable112(i));
}
#ifdef SRVROS_PRO112_LIVE
#include "pro112_live.h"
static bool live112_root(uint64_t root) {
    return vmm_diagnostic_sole_kernel_root(root) ||
        (live112_pending() && live112_pinned() && vmm_kernel_root_current(root));
}
#endif
static bool wake_identity112(void) {
    return wake_owner112 && display_profile_is_pro112_board() &&
#ifdef SRVROS_PRO112_LIVE
        live112_root(wake_owner112->cr3) &&
#else
        vmm_diagnostic_sole_kernel_root(wake_owner112->cr3) &&
#endif
        bridge(wake_owner112) &&
        wake_mapping112(0);
}
#ifdef SRVROS_PRO112_INTERACTIVE
enum { GT112_RC6=0x138108 }; /* Residency counter on the read-only thread status page. */
#endif
static uint32_t wake_read112(unsigned off) {
    bool allowed=off==HSW_REQ || off==HSW_ACK || off==HSW_THREAD;
#ifdef SRVROS_PRO112_INTERACTIVE
    if (off==GT112_RC6) allowed=true;
#endif
    for (unsigned i=0;i<HSW_EXTRA;i++) if (off==hsw_extra[i]) allowed=true;
    for (unsigned i=0;i<4;i++) if (off>=hsw_engines[i]+0x30 && off<=hsw_engines[i]+0x3c &&
                                    !(off&3)) allowed=true;
    if (allowed && wake_owner112) for (unsigned i=0;i<COUNT(wake_pages112);i++) {
        if ((off&~4095u)!=wake_pages112[i]) continue;
#ifdef PRO112_HOST
        extern uint32_t pro112_test_wake_read(unsigned);
        return pro112_test_wake_read(off);
#else
        return *(volatile const uint32_t *)(WAKE112_VA+4096ull*i+(off&4095));
#endif
    }
    return UINT32_MAX;
}
static void wake_request112(bool on) {
    uint32_t mask=on ? 0x00010001u : 0x00010000u;
#ifdef PRO112_HOST
    extern void pro112_test_wake_store(uint32_t);
    pro112_test_wake_store(mask);
#else
    *(volatile uint32_t *)(WAKE112_VA+(HSW_REQ&4095))=mask;
#endif
    (void)wake_read112(HSW_REQ);
}
static bool wake_firmware112(struct gt112 *g,const struct limine_memmap_response *m) {
    struct op112 f={.gt=g,.mem=m};
    struct intel_fw_result r={0};
    return op_probe(&f,&r) && op_idle112(&r);
}
static bool wake_route112(struct observation *o) {
    struct display_resource_snapshot s={0};
    for (unsigned i=0;i<COUNT(pages);i++)
        if (!vmm_kernel_mmio_page_matches(o->cr3,WINDOW+4096ull*i,page_pa(i),39,plane_write112(o,i))) return false;
    if (!route112_capture(o,&s) || !pro112_route_matches(&s)) return false;
#ifdef SRVROS_PRO112_REHEARSE
    struct snapshot live={0};
    if (sample(&live)) return false;
#ifdef SRVROS_PRO112_FLIP
    if (live.plane[3]!=o->expected_surface || live.plane[5]!=o->expected_surface) return false;
    live.plane[3]=live.plane[5]=0; /* Compare all remaining words to the original. */
#endif
    if (!same(&live,&o->s[1])) return false;
#endif
    return true;
}
/* Validate only the retired two-pass snapshot. No claim about later DMA. */
static bool bcs_backing112(void) {
    enum { first=0x03ef0000/4096, end=first+16 };
    _Static_assert(end<(unsigned)SLOT112 && first>(unsigned)FENCED, "blitter outside scanout");
    for (unsigned i=0;i<FULL;i++) {
        uint32_t word=entries112[i];
        if (i>=first && i<end) {
            if (word!=STOLEN+4096*i+1) return false;
        } else if ((word&1) && decoded(word)>=STOLEN+4096*first &&
                   decoded(word)<STOLEN+4096*end) return false;
    }
    return true;
}
static bool bcs_expected112(const uint32_t *w) {
    /* Firmware work can vary across boots. Require identical raw offsets
     * within a boot and an aligned consumed position inside this ring. */
    uint32_t pos=w[12];
    if (!pos || pos>=0x10000 || (pos&7) || w[23]==UINT32_MAX || (w[23]&127)<=20) return false;
    const uint32_t expected[HSW_WORDS]={
        [12]=pos,[13]=pos,[14]=0x03ef0000,[15]=0xf001,[17]=0x200,[18]=pos,[23]=w[23]
    };
    /* Require zero debug and all four raw fault words, even stale bits. */
    for (unsigned i=0;i<HSW_WORDS;i++) if (w[i]!=expected[i]) return false;
    return true;
}
#ifdef SRVROS_PRO112_PARK_ONCE
#include "pro112_park.inc"
#else
enum { park_attempts=0 };
#endif
struct wake112_result {
    struct hsw_wake_result core;
    unsigned mapped,retired;
    bool before,after,ok,uncertain,backing;
};
static void wake_locked112(struct observation *o,struct gt112 *g,const struct limine_memmap_response *m,
                           struct wake112_result *w) {
    const struct hsw_wake_io io={wake_identity112,wake_read112,wake_request112,timer_monotonic_us};
    if (!vmm_diagnostic_sole_kernel_root(o->cr3) || !gt_guard(g) ||
        !pro112_wake_cache(o->cr3,wake_pages112,COUNT(wake_pages112)) ||
        !pro112_wake_cache(o->cr3,pages,COUNT(pages)) || !wake_firmware112(g,m)) return;
    wake_owner112=o;
    for (unsigned i=0;i<COUNT(wake_pages112);i++) if (!wake_mapping112(i)) goto done;
    if (!wake_route112(o)) goto done;
    w->before=true;
    w->ok=hsw_wake_run(&w->core,&io);
    uint64_t expected=2;
#ifdef SRVROS_PRO112_INTERACTIVE
    expected+=2*live112.gaps;
#endif
    if (w->core.writes && (!w->core.released || w->core.writes!=expected)) {
        w->uncertain=true;
        goto done;
    }
    /* Recheck after the last engine load. Do not use an old ready
     * sample to infer either release or ongoing engine inactivity. */
    w->after=wake_route112(o) && wake_firmware112(g,m);
    if (park_attempts && (!w->ok || !w->after)) w->uncertain=true;
done:
    wake_owner112=NULL;
}
static void wake_report112(const struct wake112_result *w,bool clean) {
    const struct hsw_wake_result *r=&w->core;
#ifdef SRVROS_PRO112_INTERACTIVE
    console_printf("pro112-gt-idle: first_us=%u last_us=%u gaps=%u off_us=%u resume_max_us=%u pending=%u intervals=%u rc6_ticks=%u rc6_invalid=%u\n",
        live112.first_off,live112.last_on,live112.gaps,live112.off_us,live112.max_resume,
        (uint64_t)(live112.off_at!=0),live112.intervals,live112.rc6_ticks,live112.rc6_invalid);
#endif
    console_printf("pro112-wake: v=2 ok=%u before=%u after=%u writes=%u ack=%u samples=%u stable=%u released=%u mapped=%u retired=%u clean=%u engine_writes=%u ownership=0\n",
        (uint64_t)(w->ok && w->after && clean),(uint64_t)w->before,(uint64_t)w->after,
        (uint64_t)r->writes,(uint64_t)r->acknowledged,(uint64_t)r->samples,(uint64_t)r->stable,
        (uint64_t)r->released,(uint64_t)w->mapped,(uint64_t)w->retired,(uint64_t)clean,(uint64_t)park_attempts);
    console_printf("pro112-bcs: v=1 backing=%u profile=%u engine_writes=%u fault_clears=0 ownership=0\n",
        (uint64_t)w->backing,(uint64_t)(w->backing && w->ok && w->after && clean &&
                                       bcs_expected112(r->words[0]) && bcs_expected112(r->words[1])),(uint64_t)park_attempts);
#ifdef SRVROS_PRO112_PARK_ONCE
    park_report112();
#ifdef SRVROS_PRO112_REHEARSE
    rh112_report();
#endif
#endif
    console_printf("pro112-wake-state: start=%u end=%u acquire=%u release=%u first_req=%x first_ack=%x on_req=%x on_ack=%x thread=%x final_req=%x final_ack=%x\n",
        r->start,r->last,(uint64_t)r->polls[0],(uint64_t)r->polls[1],(uint64_t)r->first_req,
        (uint64_t)r->first_ack,(uint64_t)r->on_req,(uint64_t)r->on_ack,(uint64_t)r->on_thread,
        (uint64_t)r->req,(uint64_t)r->ack);
    for (unsigned p=0;p<r->samples;p++) for (unsigned i=0;i<HSW_WORDS;i++) {
        unsigned reg=i<16 ? hsw_engines[i/4]+0x30+4*(i%4) : hsw_extra[i-16];
        console_printf("pro112-engine: phase=%u index=%u offset=%x value=%x\n",
            (uint64_t)p,(uint64_t)i,(uint64_t)reg,(uint64_t)r->words[p][i]);
    }
}
static bool wake_trial112(struct gt112 *g,const struct limine_memmap_response *m,bool admitted) {
    struct wake112_result w={0};
    struct observation o=*g->o;
    o.mapped=o.retired=0;
    bool clean=true;
    if (!admitted || wake_used112 || !gt_guard(g) || !pro112_wake_cache(o.cr3,wake_pages112,COUNT(wake_pages112)))
        goto report;
    w.backing=bcs_backing112();
    if (!w.backing) goto report;
    wake_used112=true;
#ifdef SRVROS_PRO112_REHEARSE
    if (!rh112_prepare(&o,&clean)) goto report;
#ifdef SRVROS_PRO112_FLIP
    o.flip_window=true;
#endif
#endif
    if (map_until(&o,COUNT(pages))) goto cleanup;
    for (unsigned i=0;i<COUNT(wake_pages112);i++) {
        uint64_t va=WAKE112_VA+4096ull*i,pa=BASE+wake_pages112[i],actual;
        if (vmm_virt_to_phys_in_space(o.cr3,va,&actual)) goto cleanup;
        bool ok=vmm_map_page_in_space(o.cr3,va,pa,VMM_PAGE_NO_EXECUTE|VMM_PAGE_CACHE_DISABLE|
                                      (wake_writable112(i) ? VMM_PAGE_WRITABLE : 0));
        bool live=vmm_virt_to_phys_in_space(o.cr3,va,&actual);
        if (ok || live) w.mapped++;
        if (!ok || !live || actual!=pa) goto cleanup;
    }
#ifndef PRO112_HOST
    uint64_t flags;
    __asm__ volatile("pushfq; popq %0; cli":"=r"(flags)::"memory");
#endif
    wake_locked112(&o,g,m,&w);
#ifndef PRO112_HOST
    if (w.uncertain) {
#ifdef SRVROS_PRO112_PARK_ONCE
        park_report112();
#ifdef SRVROS_PRO112_REHEARSE
        rh112_report();
#endif
#endif
        console_write("Pro11,2 GPU transition uncertain. Power off. Do not retry.\n");
        console_sync();
        for (;;) __asm__ volatile("cli; hlt");
    }
    __asm__ volatile("pushq %0; popfq"::"r"(flags):"memory","cc");
#else
    if (w.uncertain) return false;
#endif
cleanup:
    /* Retire the request mapping first. */
    for (unsigned i=0;i<w.mapped;i++) {
        uint64_t va=WAKE112_VA+4096ull*i,pa=BASE+wake_pages112[i],actual;
        if (vmm_current_address_space()!=o.cr3 || !vmm_virt_to_phys_in_space(o.cr3,va,&actual) ||
            actual!=pa || !vmm_unmap_page_in_space(o.cr3,va,&actual) || actual!=pa ||
            vmm_virt_to_phys_in_space(o.cr3,va,&actual)) break;
        w.retired++;
    }
    clean=retire(&o) && w.retired==w.mapped;
#ifdef SRVROS_PRO112_REHEARSE
#ifdef SRVROS_PRO112_FLIP
    o.flip_window=false;
#endif
    if (clean && rh112.done) clean=rh112_table(&o,&clean) && clean;
#endif
    if (!clean) console_write("Pro11,2 wake mapping cleanup uncertain. Power off. Do not retry.\n");
report:
    wake_report112(&w,clean);
    return clean;
}
