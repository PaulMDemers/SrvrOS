/* Single boot CPU after the WLAN fence and before USB, APs or userspace.
 * Reuse the retired VA only. Allocate new tables and leave no mapping. */
#include <srvros/air61_read_qualification.h>
#include <srvros/console.h>
#include <srvros/pmm.h>
#include <srvros/timer.h>
#include <srvros/vmm.h>
#include "../src/drivers/intel_alias_ram.inc"
#include "pro112_drain.h"
#if defined(PRO112_DRAIN_TEST) || !defined(SRVROS_PRO112_DRAINCHECK)
#error Only the read-only Pro11,2 drain inventory may use this window
#endif
_Static_assert(AIR61_WINDOW_PA==0xfed91000ull && !(AIR61_READ_LEAF&2),"read-only dmar1");
#define ADDR 0x7ffffff000ull
enum { PD=(AIR61_WINDOW_VA>>21)&511, PT=(AIR61_WINDOW_VA>>12)&511 };

extern bool pro112_drain_hold(void);
static struct intel_alias_ram_catalog ram;
static struct {
    const struct air61_read_pass_result *pass;
    uint64_t root,pdpt,page[2];
    struct pro112_drain result;
    unsigned allocated,freed,flushes;
    bool attempted,linked,retired;
} w;

#ifdef PRO112_WINDOW_HOST
static void invalidate(void);
static void stop(void);
static uint32_t load(unsigned);
#else
static void invalidate(void) {
    __asm__ volatile("invlpg (%0)"::"r"(AIR61_WINDOW_VA):"memory");
}
static _Noreturn void stop(void) {
    console_write("Pro11,2: uncertain VT-d inventory mapping, halted\n");
    for (;;) __asm__ volatile("cli; hlt");
}
static uint32_t load(unsigned off) {
    __asm__ volatile("lfence":::"memory");
    uint32_t v=*(const volatile uint32_t *)(uintptr_t)(AIR61_WINDOW_VA+off);
    __asm__ volatile("lfence":::"memory");
    return v;
}
#endif

static bool ordinary(uint64_t pa) {
    if (!pa || (pa&~ADDR)) return false;
    for (unsigned i=0;i<ram.count;i++)
        if (ram.ranges[i].base<=pa && pa+4096<=ram.ranges[i].base+ram.ranges[i].length) return true;
    return false;
}

static bool absent(void) {
    struct vmm_physical_span target={AIR61_WINDOW_PA,1};
    struct vmm_alias_inventory inv;
    struct vmm_unmapped_detail why;
    return vmm_diagnostic_kernel_physical_unmapped(w.root,&target,1,39,ram.ranges,ram.count,&inv,&why);
}

static bool parents(uint64_t link) {
    if (!vmm_diagnostic_sole_kernel_root(w.root)) return false;
    const struct air61_window_evidence *e=&w.pass->evidence;
    const volatile uint64_t *root=pmm_phys_to_virt(w.root),*pdpt=pmm_phys_to_virt(w.pdpt);
    for (unsigned i=0;i<512;i++)
        if (root[i]!=e->root_retired[i] || pdpt[i]!=(i==7?link:e->pdpt_retired[i])) return false;
    return true;
}

static bool exact(void) {
    for (unsigned i=0;i<2;i++)
        if (!pmm_frame_has_tag(w.page[i],PMM_FRAME_PAGE_TABLE)) return false;
    const volatile uint64_t *pd=pmm_phys_to_virt(w.page[0]),*pt=pmm_phys_to_virt(w.page[1]);
    for (unsigned i=0;i<512;i++)
        if (pd[i]!=(i==PD ? w.page[1]|0x23 : 0) || pt[i]!=(i==PT ? AIR61_READ_LEAF : 0)) return false;
    return true;
}

/* Only compare the same pinned ACPI bytes proved resident by the
 * preceding sample. No address from VT-d is ever dereferenced. */
static bool match(uint64_t pa,const uint8_t *expected,unsigned size) {
    if (!pa || pa>(1ull<<39)-size) return false;
    const volatile uint8_t *v=pmm_phys_to_virt(pa);
    for (unsigned i=0;i<size;i++) {
        uint64_t actual;
        if ((!i || !((pa+i)&4095)) &&
            (!vmm_virt_to_phys_in_space(w.root,(uint64_t)(uintptr_t)(v+i),&actual) || actual!=pa+i))
            return false;
        if (v[i]!=expected[i]) return false;
    }
    return true;
}

static bool controls(void) {
    const struct ecam_boot_gate_result *g=air61_read_gate_result1();
    struct air61_sample_admission a={0};
    unsigned m,p,e;
    return g && g->phases==2 && pro112_drain_hold() && air61_sample_cache1(&a) &&
        (a.efer&(1ull<<11)) && (a.cache.cpu.cr0&(1ull<<16)) && a.cache.cpu.physical_bits==39 &&
        x86_cache_equal(&a.cache,&g->cache[1]) &&
        x86_cache_page(&a.cache,AIR61_WINDOW_PA,3,&m,&p,&e) && !p && !e &&
        match(g->mcfg_pa[0],g->mcfg[0],60) &&
        match(g->firmware[0].sample[0].table_pa,g->firmware[0].sample[0].dmar,136);
}

static uint64_t guard(void *ctx) {
    if (ctx!=&w || !w.linked || w.retired || !parents(w.page[0]|0x23) ||
        !controls() || !exact()) return 0;
    return timer_monotonic_us();
}

static bool read_register(void *ctx,unsigned off,uint32_t *v) {
    switch (off) {
    case 0: case 8: case 12: case 16: case 20: case 28: case 32: case 36:
    case 40: case 44: case 52: case 0x64: case 0x80: case 0x84: case 0x88:
    case 0x8c: case 0x90: case 0x94: case 0xb8: case 0xbc: case 0x108: case 0x10c:
        if (ctx!=&w || !w.linked || w.retired || !v) return false;
        *v=load(off);
        return true;
    default: return false;
    }
}

static bool capture(const struct limine_memmap_response *map) {
    w.pass=vmm_air61_read_window_pass(1);
    if (!w.pass || w.pass->window.claimed || !w.pass->evidence.retired ||
        w.pass->reads!=12 || w.pass->evidence.pt[PT]!=AIR61_READ_LEAF ||
        w.pass->evidence.pdpt_retired[7] || w.pass->values[8] || w.pass->values[9]!=0x7af7b000 ||
        !intel_alias_ram_prepare(&ram,map)) return false;
    for (unsigned i=0;i<ram.count;i++)
        if (ram.ranges[i].base<AIR61_WINDOW_PA+4096 &&
            ram.ranges[i].base+ram.ranges[i].length>AIR61_WINDOW_PA) return false;
    w.root=vmm_kernel_address_space();
    w.pdpt=w.pass->window.pdpt;
    uint64_t entry=w.pass->evidence.root_retired[384];
    if (!ordinary(w.root) || !ordinary(w.pdpt) || w.root==w.pdpt ||
        (entry&ADDR)!=w.pdpt || (entry&3)!=3 || (entry&~(ADDR|VMM_PAGE_NO_EXECUTE|0x3bull)) ||
        !parents(0) || !absent() || !controls()) return false;
    bool ok=false;
    for (unsigned i=0;i<2;i++) {
        uint64_t pa=pmm_alloc_frames_above_tagged(1,0x2000000,PMM_FRAME_PAGE_TABLE);
        if (!pa) goto release;
        if (pa<0x2000000 || !ordinary(pa) || pa==w.root || pa==w.pdpt || pa==w.page[0] ||
            !pmm_frame_has_tag(pa,PMM_FRAME_PAGE_TABLE)) stop();
        w.page[w.allocated++]=pa;
    }
    volatile uint64_t *pd=pmm_phys_to_virt(w.page[0]),*pt=pmm_phys_to_virt(w.page[1]);
    for (unsigned i=0;i<512;i++) pd[i]=pt[i]=0;
    pd[PD]=w.page[1]|0x23;
    pt[PT]=AIR61_READ_LEAF;
    uint64_t *slot=(uint64_t *)pmm_phys_to_virt(w.pdpt)+7;
    uint64_t expected=0,link=w.page[0]|0x23;
    if (!parents(0) || !exact() || !controls() ||
        !__atomic_compare_exchange_n(slot,&expected,link,false,__ATOMIC_SEQ_CST,__ATOMIC_SEQ_CST))
        goto release;
    invalidate();
    w.flushes++;
    w.linked=true;
    ok=pro112_drain_inventory(&w.result,(struct pro112_drain_io){&w,guard,read_register});
    expected=link;
    if (!__atomic_compare_exchange_n(slot,&expected,0,false,__ATOMIC_SEQ_CST,__ATOMIC_SEQ_CST)) stop();
    invalidate();
    w.flushes++;
    if (!parents(0) || !absent() || !exact()) stop();
    w.retired=true;
release:
    /* A failed compare-and-link cannot justify freeing frames if a
     * different parent is now present in the borrowed slot. */
    if (w.allocated && !parents(0)) stop();
    for (unsigned i=w.allocated;i;i--) {
        uint64_t pa=w.page[i-1];
        if (!pmm_frame_has_tag(pa,PMM_FRAME_PAGE_TABLE)) stop();
        volatile uint64_t *page=pmm_phys_to_virt(pa);
        for (unsigned j=0;j<512;j++) page[j]=0;
        pmm_free_frame(pa);
        if (!pmm_frame_has_tag(pa,PMM_FRAME_FREE)) stop();
        w.freed++;
    }
    return ok && w.retired && w.freed==2 && parents(0) && absent() && controls();
}

void pro112_drain_check(const struct limine_memmap_response *map) {
    if (w.attempted) return;
    w.attempted=true;
#ifndef PRO112_WINDOW_HOST
    uint64_t flags;
    __asm__ volatile("pushfq; popq %0; cli":"=r"(flags)::"memory");
#endif
    bool ok=capture(map);
#ifndef PRO112_WINDOW_HOST
    if (flags&512) __asm__ volatile("sti":::"memory");
#endif
    const struct pro112_drain *d=&w.result;
    for (unsigned i=0;i<d->samples;i++) {
        const struct pro112_drain_frame *s=&d->view[i];
        console_printf("pro112-draincheck: pass=%u root=%x irta=%x ccmd=%x iotlb=%x pmen=%x\n",
                       (uint64_t)i,s->root,s->irta,s->context,s->iotlb,(uint64_t)s->pmen);
    }
    console_printf("pro112-draincheck: ok=%u reads=%u writes=0 retired=%u freed=%u invlpg=%u begin=%u end=%u\n",
        (uint64_t)ok,(uint64_t)d->reads,(uint64_t)w.retired,(uint64_t)w.freed,(uint64_t)w.flushes,d->first,d->last);
#ifdef SRVROS_PRO112_TIMER_INVENTORY
    extern void pro112_smc_inventory(void);
    if (ok) {
        __asm__ volatile("cli":::"memory");
        pro112_smc_inventory();
        if (flags&512) __asm__ volatile("sti":::"memory");
    }
#endif
}
