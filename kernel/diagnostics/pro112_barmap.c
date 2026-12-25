/* Boot CPU only, before AP or userspace startup. Borrow the same empty
 * PDPT slot just retired by the second remapper sample. No BAR pointer
 * escapes. Selector and EROM images verify the fixed ChipCommon page. */
#include <srvros/air61_read_qualification.h>
#include <srvros/console.h>
#include <srvros/pmm.h>
#include <srvros/vmm.h>
#include "../src/drivers/intel_alias_ram.inc"

extern bool pro112_fence_held(void);

#define SLOT_BASE 0xffffc001c0000000ull
#define ADDRESS 0x7ffffff000ull
#define RO_UC_NX (VMM_PAGE_NO_EXECUTE | 0x19ull)
/* Pre-set A on precisely the fixed read path so exact readback and
 * compare-and-unlink remain valid after the CPU walks these tables. */
#if defined(SRVROS_PRO112_SELECTOR) || defined(SRVROS_PRO112_EROM) || defined(SRVROS_PRO112_PCIEPI)
#define READ_A 0x20ull
#else
#define READ_A 0ull
#endif
static const struct vmm_physical_span bars[] = {{0xa0600000,8},{0xa0400000,512}};
static struct intel_alias_ram_catalog catalog;
static struct {
    uint64_t root, pdpt, frame[3];
    unsigned allocated, freed, invalidated, loads;
    uint32_t chip, erom;
    bool attempted, linked, verified, removed, absent;
} trial;

#ifdef BAR_HOST_TEST
static void invalidate(uint64_t);
static void stop(void);
#else
static void invalidate(uint64_t va) {
    __asm__ volatile("invlpg (%0)" :: "r"(va) : "memory");
}
static _Noreturn void stop(void) {
    console_printf("pro112-barmap: uncertain ownership, halted\n");
    for (;;) __asm__ volatile("cli; hlt");
}
#endif

static bool in_ram(uint64_t pa) {
    if (!pa || (pa & ~ADDRESS)) return false;
    for (unsigned i=0; i<catalog.count; i++) {
        const struct vmm_alias_ram *r=&catalog.ranges[i];
        if (pa>=r->base && pa+4096<=r->base+r->length) return true;
    }
    return false;
}

static bool unmapped(void) {
    struct vmm_alias_inventory inv;
    struct vmm_unmapped_detail detail;
    return vmm_diagnostic_kernel_physical_unmapped(trial.root,bars,2,39,
        catalog.ranges,catalog.count,&inv,&detail);
}

static bool controls(void) {
    struct air61_sample_admission a={0};
    if (!air61_sample_cache1(&a) || !(a.efer & (1ull<<11)) ||
        !(a.cache.cpu.cr0 & (1ull<<16)) || a.cache.cpu.physical_bits!=39) return false;
    for (unsigned i=0; i<2; i++) {
        unsigned m,p,e,n;
        if (!x86_cache_range(&a.cache,bars[i].physical,bars[i].pages,3,&m,&p,&e,&n) ||
            p || e || !n) return false;
    }
    return pro112_fence_held();
}

static bool parents(uint64_t expected) {
    if (!vmm_diagnostic_sole_kernel_root(trial.root)) return false;
    const struct air61_window_evidence *e=&vmm_air61_read_window_pass(1)->evidence;
    volatile uint64_t *root=pmm_phys_to_virt(trial.root), *pdpt=pmm_phys_to_virt(trial.pdpt);
    for (unsigned i=0; i<512; i++)
        if (root[i]!=e->root_retired[i] || pdpt[i]!=(i==7?expected:e->pdpt_retired[i])) return false;
    return true;
}

static uint64_t word(unsigned table,unsigned i) {
    if (!table) return i<2 ? trial.frame[i+1]|3|(i==0?READ_A:0) : 0;
    const struct vmm_physical_span *b=&bars[table-1];
    bool read_path=i==3;
#ifdef SRVROS_PRO112_D11STATE
    read_path |= i==1; /* Existing secondary window, BAR0 +1000. */
#endif
#if defined(SRVROS_PRO112_EROM) || defined(SRVROS_PRO112_PCIEPI)
    read_path |= i==0;
#endif
    return i<b->pages ? (b->physical+4096ull*i)|RO_UC_NX|((table==1 && read_path)?READ_A:0) : 0;
}

static bool exact(void) {
    for (unsigned t=0; t<3; t++) {
        volatile uint64_t *page=pmm_phys_to_virt(trial.frame[t]);
        for (unsigned i=0; i<512; i++) if (page[i]!=word(t,i)) return false;
    }
    return true;
}

#if defined(SRVROS_PRO112_SELECTOR) || defined(SRVROS_PRO112_EROM) || defined(SRVROS_PRO112_PCIEPI)
/* Linux BCMA host_pci.c uses the fixed fourth 4 KiB slice for
 * ChipCommon. Never derive a CPU address from a device value. */
#ifdef BAR_HOST_TEST
static uint32_t fixed_read(uint64_t);
#else
static inline uint32_t fixed_read(uint64_t va) {
    __asm__ volatile("lfence" ::: "memory");
    return *(const volatile uint32_t *)(uintptr_t)va;
}
#endif
#ifdef SRVROS_PRO112_EROM
extern bool pro112_erom_switch(void);
static bool reading;
static unsigned rom_loads;
bool pro112_erom_word(unsigned index,uint32_t *out) {
    if (!reading || index>=256 || rom_loads>=512 || !out ||
        !parents(trial.frame[0]|3|READ_A) || !exact()) return false;
    *out=fixed_read(SLOT_BASE+4ull*index);
    rom_loads++;
    return true;
}
#elif defined(SRVROS_PRO112_PCIEPI)
extern bool pro112_pi_switch(void);
static bool reading;
static unsigned pi_loads;
bool pro112_pi_load(uint16_t *out) {
    if (!reading || !out || pi_loads>=2 || !parents(trial.frame[0]|3|READ_A) || !exact()) return false;
#ifdef BAR_HOST_TEST
    extern uint16_t test_pi_read(uint64_t);
    *out=test_pi_read(SLOT_BASE+0x800);
#else
    __asm__ volatile("lfence" ::: "memory");
    *out=*(const volatile uint16_t *)(uintptr_t)(SLOT_BASE+0x800);
#endif
    pi_loads++;
    return true;
}
#endif

#ifdef SRVROS_PRO112_CCINFO
/* Linux BCMA chipcommon rev 43. Fixed BAR slice only. Never issue a
 * serial ROM command, read the shadow, or access CHIPCTL. */
static uint32_t info[2][5];
static bool sample_info(uint64_t link) {
    static const unsigned offsets[]={4,0x2c,0xac,0x604,0x190};
    for (unsigned pass=0;pass<2;pass++) {
        uint32_t *row=info[pass];
        for (unsigned i=0;i<5;i++) {
            if (i==3 && (!(row[0]&0x10000000) || (row[2]&0x40))) continue;
            if (i==4 && !(row[0]&0x40000000)) continue;
            if (!controls() || !parents(link) || !exact()) return false;
            row[i]=fixed_read(SLOT_BASE+0x3000+offsets[i]);
            trial.loads++;
            if (row[i]==UINT32_MAX || (!i && !row[i]) ||
                (i==4 && (row[i]&0x80000000)) || (pass && row[i]!=info[0][i])) return false;
        }
    }
    return controls() && parents(link) && exact();
}
#endif

#if defined(SRVROS_PRO112_BOARDID) || defined(SRVROS_PRO112_D11STATE)
static bool board_profile(void) {
    static const uint32_t expected[]={0x58680001,0xa4d,3,0x10a22b11,0x23};
    if (trial.loads!=12) return false;
    for (unsigned i=0;i<5;i++)
        if (info[0][i]!=expected[i] || info[1][i]!=expected[i]) return false;
    return true;
}

#endif
#ifdef SRVROS_PRO112_D11STATE
#include "pro112_d11state.inc"
#elif defined(SRVROS_PRO112_BOARDID)
#include "pro112_boardid.inc"
#endif
static bool identify(uint64_t link) {
    if (!parents(link) || !exact() || !controls()) return false;
    trial.chip=fixed_read(SLOT_BASE+0x3000);
    trial.loads++;
    if (!controls() || !parents(link) || !exact() || trial.chip!=0x15034360) return false;
    trial.erom=fixed_read(SLOT_BASE+0x30fc);
    trial.loads++;
    return controls() && parents(link) && exact() && trial.erom==0x1810a000;
}
#if defined(SRVROS_PRO112_CHIPWORD) + defined(SRVROS_PRO112_PMUCTL) + defined(SRVROS_PRO112_PMUSTAT) + defined(SRVROS_PRO112_CCCLOCK) > 1
#error Select only one fixed-page probe
#endif
#if defined(SRVROS_PRO112_CHIPWORD) || defined(SRVROS_PRO112_PMUCTL) || defined(SRVROS_PRO112_PMUSTAT) || defined(SRVROS_PRO112_CCCLOCK)
#define PRO112_FIXED_WORD
/* Dedicated fixed-page sample. Recheck the ID and EROM pointer in
 * reverse order after each word. Zero is a valid guarded reply. */
static uint32_t chipword[2];
#ifdef SRVROS_PRO112_CCCLOCK
#include <srvros/timer.h>
static uint64_t pass_begin[2],pass_end[2];
#endif
static bool sample_chipword(uint64_t link) {
    for (unsigned i=0;i<2;i++) {
#ifdef SRVROS_PRO112_CCCLOCK
        /* Bracket the entire guarded pass on the fence timer. This
         * measures a returning path only and cannot interrupt MMIO. */
        pass_begin[i]=timer_monotonic_us();
        if (!pass_begin[i] || (i && pass_begin[i]<pass_end[0])) return false;
#endif
        if (!identify(link)) return false;
#if defined(SRVROS_PRO112_PMUCTL) || defined(SRVROS_PRO112_PMUSTAT) || defined(SRVROS_PRO112_CCCLOCK)
        /* Confirm the exact local PMU profile on each pass. Never use
         * capabilities as a control reply or follow a device pointer. */
        static const struct { unsigned offset; uint32_t value; } profile[]={
            {0x3004,0x58680001},{0x30ac,3},{0x3604,0x10a22b11},
#if defined(SRVROS_PRO112_PMUSTAT) || defined(SRVROS_PRO112_CCCLOCK)
            {0x3600,0x01770381},
#endif
#ifdef SRVROS_PRO112_CCCLOCK
            {0x3608,0x0000002e},
#endif
        };
        for (unsigned j=0;j<sizeof profile/sizeof *profile;j++) {
            uint32_t v=fixed_read(SLOT_BASE+profile[j].offset);
            trial.loads++;
            if (v!=profile[j].value || !controls() || !parents(link) || !exact()) return false;
        }
#ifdef SRVROS_PRO112_CCCLOCK
        /* Fixed ChipCommon, independent of the selected D11 window. */
        chipword[i]=fixed_read(SLOT_BASE+0x31e0);
#elif defined(SRVROS_PRO112_PMUSTAT)
        chipword[i]=fixed_read(SLOT_BASE+0x3608);
#else
        chipword[i]=fixed_read(SLOT_BASE+0x3600);
#endif
#else
        chipword[i]=fixed_read(SLOT_BASE+0x3028);
#endif
        trial.loads++;
        if (!controls() || !parents(link) || !exact()) return false;
        uint32_t pointer=fixed_read(SLOT_BASE+0x30fc);
        trial.loads++;
        if (pointer!=trial.erom) return false;
        if (!controls() || !parents(link) || !exact()) return false;
        uint32_t id=fixed_read(SLOT_BASE+0x3000);
        trial.loads++;
        if (id!=trial.chip) return false;
        if (!controls() || !parents(link) || !exact() || chipword[i]==UINT32_MAX ||
            chipword[i]==0xdeadbeef || (i && chipword[i]!=chipword[0])) return false;
#ifdef SRVROS_PRO112_CCCLOCK
        pass_end[i]=timer_monotonic_us();
        if (pass_end[i]<=pass_begin[i]) return false;
#endif
    }
#ifdef SRVROS_PRO112_CCCLOCK
    return trial.loads==20;
#elif defined(SRVROS_PRO112_PMUSTAT)
    return trial.loads==18;
#elif defined(SRVROS_PRO112_PMUCTL)
    return trial.loads==16;
#else
    return trial.loads==10;
#endif
}
#endif
#endif

static void flush(void) {
    for (unsigned b=0; b<2; b++)
        for (unsigned i=0; i<bars[b].pages; i++) {
            invalidate(SLOT_BASE+0x200000ull*b+4096ull*i);
            trial.invalidated++;
        }
}

static bool transact(const struct limine_memmap_response *map) {
    const struct air61_read_pass_result *pass=vmm_air61_read_window_pass(1);
    if (!pass || !pass->evidence.retired || pass->evidence.pdpt_retired[7] ||
        !intel_alias_ram_prepare(&catalog,map)) return false;
    for (unsigned i=0; i<catalog.count; i++) {
        const struct vmm_alias_ram *r=&catalog.ranges[i];
        if (r->base<0xa0608000ull && r->base+r->length>0xa0400000ull) return false;
    }
    trial.root=vmm_kernel_address_space();
    trial.pdpt=pass->window.pdpt;
    uint64_t entry=pass->evidence.root_retired[384];
    if (!in_ram(trial.root) || !in_ram(trial.pdpt) || trial.root==trial.pdpt ||
        (entry&ADDRESS)!=trial.pdpt || (entry&3)!=3 ||
        (entry&~(ADDRESS|VMM_PAGE_NO_EXECUTE|0x3bull)) || !parents(0) ||
        !unmapped() || !controls()) return false;
    for (unsigned i=0; i<3; i++) {
        uint64_t pa=pmm_alloc_frames_above_tagged(1,0x2000000,PMM_FRAME_PAGE_TABLE);
        if (!pa) goto release;
        if (pa<0x2000000 || pa==trial.root || pa==trial.pdpt || !in_ram(pa) ||
            !pmm_frame_has_tag(pa,PMM_FRAME_PAGE_TABLE)) stop();
        for (unsigned j=0; j<i; j++) if (pa==trial.frame[j]) stop();
        trial.frame[i]=pa;
        trial.allocated++;
    }
    for (unsigned t=0; t<3; t++) {
        volatile uint64_t *page=pmm_phys_to_virt(trial.frame[t]);
        for (unsigned i=0; i<512; i++) page[i]=word(t,i);
    }
    uint64_t *slot=(uint64_t *)pmm_phys_to_virt(trial.pdpt)+7;
    uint64_t link=trial.frame[0]|3|READ_A, expected=0;
    if (!exact() || !controls() || !parents(0) ||
        !__atomic_compare_exchange_n(slot,&expected,link,false,__ATOMIC_SEQ_CST,__ATOMIC_SEQ_CST))
        goto release;
    trial.linked=true;
    flush();
    trial.verified=parents(link) && exact() && controls() && exact();
#if defined(SRVROS_PRO112_SELECTOR) || defined(SRVROS_PRO112_EROM) || defined(SRVROS_PRO112_PCIEPI)
#ifdef PRO112_FIXED_WORD
    if (trial.verified) trial.verified=sample_chipword(link);
#else
    if (trial.verified) trial.verified=identify(link);
#endif
#ifdef SRVROS_PRO112_CCINFO
    if (trial.verified) trial.verified=sample_info(link);
#ifdef SRVROS_PRO112_D11STATE
    if (trial.verified) trial.verified=sample_d11(link);
#elif defined(SRVROS_PRO112_BOARDID)
    if (trial.verified) trial.verified=board_identity(link);
#endif
#endif
#if defined(SRVROS_PRO112_EROM) || defined(SRVROS_PRO112_PCIEPI)
    if (trial.verified) {
        reading=true;
#ifdef SRVROS_PRO112_PCIEPI
        bool captured=pro112_pi_switch();
#else
        bool captured=pro112_erom_switch();
#endif
        reading=false;
        trial.verified=controls() && parents(link) && exact() && captured;
    }
#endif
#endif
    /* Always unlink our own tree, even after a failed live check. Never
     * overwrite a foreign parent or recycle frames of uncertain ownership. */
    expected=link;
    if (!__atomic_compare_exchange_n(slot,&expected,0,false,__ATOMIC_SEQ_CST,__ATOMIC_SEQ_CST)) stop();
    flush();
    trial.removed=parents(0);
    if (!trial.removed) stop();
release:
    trial.absent=unmapped();
    if (!trial.absent && trial.linked) stop();
    for (unsigned i=trial.allocated; i; i--) {
        uint64_t pa=trial.frame[i-1];
        if (!pmm_frame_has_tag(pa,PMM_FRAME_PAGE_TABLE)) stop();
        volatile uint64_t *page=pmm_phys_to_virt(pa);
        for (unsigned j=0; j<512; j++) page[j]=0;
        pmm_free_frame(pa);
        if (!pmm_frame_has_tag(pa,PMM_FRAME_FREE)) stop();
        trial.freed++;
    }
    return trial.verified && trial.removed && trial.absent && trial.freed==3 &&
        trial.invalidated==1040 && parents(0) && unmapped() && controls();
}

void pro112_barmap_once(const struct limine_memmap_response *map) {
    if (trial.attempted) return;
    trial.attempted=true;
#ifndef BAR_HOST_TEST
    uint64_t flags;
    __asm__ volatile("pushfq; popq %0; cli":"=r"(flags)::"memory");
#endif
    bool ok=pro112_fence_held() && transact(map);
#ifndef BAR_HOST_TEST
    if (flags&512) __asm__ volatile("sti":::"memory");
#endif
#if defined(SRVROS_PRO112_SELECTOR) || defined(SRVROS_PRO112_EROM) || defined(SRVROS_PRO112_PCIEPI)
    console_printf("pro112-cc: fixed=12288 id=%x erom=%x loads=%u writes=0\n",
        (uint64_t)trial.chip,(uint64_t)trial.erom,(uint64_t)trial.loads);
#endif
#ifdef SRVROS_PRO112_CCINFO
    if (ok) for (unsigned i=0;i<2;i++)
        console_printf("pro112-ccinfo: pass=%u cap=%x status=%x ext=%x pmu=%x srom=%x writes=0 board_reads=0\n",
            (uint64_t)i,(uint64_t)info[i][0],(uint64_t)info[i][1],(uint64_t)info[i][2],
            (uint64_t)info[i][3],(uint64_t)info[i][4]);
#endif
#ifdef PRO112_FIXED_WORD
    if (ok) for (unsigned i=0;i<2;i++)
#ifdef SRVROS_PRO112_CCCLOCK
        console_printf("pro112-ccclock: pass=%u bar0=31e0 width=4 cap=58680001 ext=3 pmucap=10a22b11 "
                       "ctl=01770381 status=0000002e value=%x begin_us=%u end_us=%u writes=0 attach=0\n",
            (uint64_t)i,(uint64_t)chipword[i],pass_begin[i],pass_end[i]);
#else
#ifdef SRVROS_PRO112_PMUSTAT
        console_printf("pro112-pmustat: pass=%u bar0=3608 width=4 cap=58680001 ext=3 pmucap=10a22b11 ctl=01770381 value=%x writes=0 attach=0\n",
#elif defined(SRVROS_PRO112_PMUCTL)
        console_printf("pro112-pmuctl: pass=%u bar0=3600 width=4 cap=58680001 ext=3 pmucap=10a22b11 value=%x writes=0 attach=0\n",
#else
        console_printf("pro112-chipword: pass=%u bar0=3028 width=4 value=%x writes=0 attach=0\n",
#endif
            (uint64_t)i,(uint64_t)chipword[i]);
#endif
#endif
    unsigned total=trial.loads;
#ifdef SRVROS_PRO112_D11STATE
    total+=d11.loads;
    console_printf("pro112-d11state: ok=%u loads=%u writes=0 attach=0\n",
        (uint64_t)ok,(uint64_t)d11.loads);
    if (!ok && d11.stage) {
        console_printf("pro112-d11state-stop: stage=%s loads=%u\n",d11.stage,(uint64_t)d11.loads);
        for (unsigned i=0;i<d11.loads;i++)
            console_printf("pro112-d11state-read: index=%u value=%x\n",
                (uint64_t)i,(uint64_t)d11.sample[i/D11_FIELDS][i%D11_FIELDS]);
    }
    if (ok) for (unsigned i=0;i<2;i++)
        console_printf("pro112-d11state-data: pass=%u before=%x control=%x iost=%x after=%x\n",
            (uint64_t)i,(uint64_t)d11.sample[i][RESET_BEFORE],(uint64_t)d11.sample[i][RESET_CTL],
            (uint64_t)d11.sample[i][IO_STATUS],(uint64_t)d11.sample[i][RESET_AFTER]);
#ifdef SRVROS_PRO112_D11CLOCK
    if (ok) for (unsigned i=0;i<2;i++)
        console_printf("pro112-d11clock: pass=%u offset=0x1408 ioctl=%x writes=0 attach=0\n",
            (uint64_t)i,(uint64_t)d11.sample[i][IO_CONTROL]);
#endif
#elif defined(SRVROS_PRO112_BOARDID)
    total+=board.loads+board.guards;
#ifdef SRVROS_PRO112_FULLROM
    console_printf("pro112-fullrom: ok=%u verdict=%u guards=%u words=%u passes=%u wiped=%u writes=0 attach=0\n",
        (uint64_t)ok,(uint64_t)result.verdict,(uint64_t)board.guards,(uint64_t)board.loads,
        (uint64_t)result.passes,(uint64_t)board.wiped);
#elif defined(SRVROS_PRO112_SHADOWID)
    console_printf("pro112-shadowid: complete=%u guards=%u words=%u writes=0 attach=0\n",
        (uint64_t)ok,(uint64_t)board.guards,(uint64_t)board.loads);
    if (ok) for (unsigned i=0;i<2;i++)
        console_printf("pro112-shadowid-data: pass=%u product=%x vendor=%x revision=%x\n",
            (uint64_t)i,(uint64_t)board.ids[i][0],(uint64_t)board.ids[i][1],(uint64_t)board.rev[i]);
#else
    console_printf("pro112-boardid: ok=%u guards=%u words=%u rev0=%x rev1=%x writes=0 attach=0\n",
        (uint64_t)ok,(uint64_t)board.guards,(uint64_t)board.loads,
        (uint64_t)(ok?board.rev[0]:0),(uint64_t)(ok?board.rev[1]:0));
#endif
#endif
#ifdef SRVROS_PRO112_EROM
    total+=rom_loads;
#elif defined(SRVROS_PRO112_PCIEPI)
    total+=pi_loads;
#endif
    console_printf("pro112-barmap: linked=%u verified=%u removed=%u absent=%u frames=%u frees=%u invlpg=%u ok=%u loads=%u attach=0\n",
        (uint64_t)trial.linked,(uint64_t)trial.verified,(uint64_t)trial.removed,(uint64_t)trial.absent,
        (uint64_t)trial.allocated,(uint64_t)trial.freed,(uint64_t)trial.invalidated,(uint64_t)ok,(uint64_t)total);
}
