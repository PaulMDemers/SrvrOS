/* Dedicated Air6,2 cooperative, pre-init trial. Plane stores only in visible trials. The
 * permanent DMA pin, including the guard, outlives every possible bind. */
#include <srvros/intel_boot_claim.h>
#include <srvros/display_present.h>
#include <srvros/display_resource_audit.h>
#include <srvros/intel_gt_firmware.h>
#include <srvros/x86_cache.h>
#include "../diagnostics/haswell_wake_core.h"

#if defined(SRVROS_AIR61_FLIP_ONCE) || defined(SRVROS_AIR61_MOTION)
#error "Air6,2 rehearsal cannot include a flip"
#endif
#define HSW_WAKE_VA (WINDOW+0x10000ull)
enum { HSW_ENTRIES=TABLE_WORDS, HSW_SLOT_PAGES=TILE_PAGES+128,
       HSW_COPY_BYTES=HSW_SLOT_PAGES*4096, HSW_SLOT0=0x200000+SLOT*4,
#ifdef SRVROS_AIR62_FLIP
#ifdef SRVROS_AIR62_MOTION
       HSW_WAKE_MAPS=16, HSW_SLOT1=HSW_SLOT0+8192,
#ifdef SRVROS_AIR62_PRESENT
       MOTION_N=4096,
#else
       MOTION_N=180,
#endif
       LIVE_N=MOTION_N+1 };
#else
       HSW_WAKE_MAPS=14, LIVE_N=2 };
#endif
static uint32_t expected_surface,confirmed_count,confirmed_live[LIVE_N];
static unsigned pixel_checks;
#else
       HSW_WAKE_MAPS=11 };
#endif
static const unsigned hsw_wake_pages[]={
    0xa000,0x130000,0x2000,0x12000,0x1a000,0x22000,0x4000,0x120000,
    HSW_SLOT0,HSW_SLOT0+4096,0x101000,
#ifdef SRVROS_AIR62_FLIP
    0x70000,0x200000,0x201000,
#ifdef SRVROS_AIR62_MOTION
    HSW_SLOT1,HSW_SLOT1+4096,
#endif
#endif
    0x138000,0x41000,0x61000,
    0x62000,0x64000,0x68000,0x69000,0x71000,0x72000
};
#ifdef SRVROS_AIR62_MOTION
enum { PRIVATE_RUNS=3, PRIVATE_SLOTS=2 };
#else
enum { PRIVATE_RUNS=1, PRIVATE_SLOTS=1 };
#endif
static uint32_t *hsw_snapshot,hsw_slots[PRIVATE_SLOTS][HSW_SLOT_PAGES];
static uint64_t rh_pa;
static struct {
    struct survey *s;
    struct backing *b;
    struct hsw_wake_result wake;
    uint64_t external,external_end,fw_base,fw_size;
    unsigned reservations;
    unsigned mismatch,ext_count,asls,swsci,maps,retired,fw_checks,compares,route_index,route_value;
    const char *stage;
    bool used;
} trial={.stage="skipped"};

#ifdef SRVROS_AIR62_PRESENT
static bool broker_open,broker_callback;
/* Only a completely retired and durably reported session can admit a
 * successor. The DMA runs and the parked engine belong to this boot. */
static struct {
    unsigned number,boot;
    bool ready,temporary,panel;
    uint64_t epoch,base,external,end;
    uint32_t position,count,asls;
    char release[16];
} sessions;
#endif
static bool ownership(void) {
    if(!valid(trial.s) || intel_boot_policy()!=INTEL_BOOT_BLOCKED ||
       intel_boot_claimed_client() || !timer_reference_ready())return false;
#ifdef SRVROS_AIR62_PRESENT
    /* User roots exist only inside the scoped client. Device access is
     * restricted to broker callbacks on the kernel root with IRQs off. */
    if(broker_open)return broker_callback && display_access_pinned(&trial.s->token) &&
        vmm_kernel_root_current(trial.s->root);
#endif
    return display_present_handoff_idle() && vmm_diagnostic_sole_kernel_root(trial.s->root);
}

/* Both ranges are half-open. Include all 128 guard pages, even though
 * only the padded display span is ever published. */
static bool outside_external(uint64_t pa) {
    return pa<=UINT64_MAX-HSW_COPY_BYTES &&
        (pa+HSW_COPY_BYTES<=trial.external || pa>=trial.external_end);
}

static bool external_reserved(void) {
    if(!pmm_frames_have_tag(trial.external,trial.ext_count,PMM_FRAME_RESERVED) ||
       (rh_pa && !outside_external(rh_pa+(PRIVATE_RUNS-1)*CHUNK)))return false;
    trial.reservations++;
    return true;
}

/* Reconstruct and compare every firmware PTE, including both candidate
 * slots and the 64 KiB command queue. Firmware allocation size may vary. */
static bool inherited_table(struct backing *b,uint32_t *w) {
    if(b->passes!=2 || b->gc!=0x209 || b->base!=0x8da00000 || b->end!=0x8fa00000 ||
       b->table!=0x8d800000 || b->top!=b->end || b->arb!=0x16661056 || b->tile ||
       b->fence[0]!=0x00fff02f00000001ull || b->enabled!=1 ||
       b->present!=TILE_PAGES || b->stolen!=TILE_PAGES || b->contiguous!=TILE_PAGES ||
       b->occupied[0]!=STEP || b->occupied[1]!=STEP)return false;
    unsigned first=8193,n=0;
    while(n<4096 && w[first+n]!=0x8da00001)n++;
    trial.ext_count=n;
    uint64_t pa=w[first]&0xfffff000u;
    trial.external=pa;
    /* Haswell low bits include upper PA and cache bits. Require exactly
     * present-only entries and a terminator, then check the entire vector.
     * A run beginning below 2 GiB must cross that boundary on this unit. */
    trial.external_end=pa+4096ull*n;
    if(n<2 || (w[first]&4095)!=1 || w[first+n]!=0x8da00001 ||
       trial.external_end<=0x80000000ull || trial.external_end>b->table)return false;
    for(unsigned i=0;i<TABLE_WORDS;i++) {
        uint32_t expected=i<8192?0x8da00001+i*4096:
            i-first<n?w[first]+4096*(i-first):0x8da00001;
        if(w[i]!=expected){trial.mismatch=i+1;return false;}
    }
    return true;
}

static bool writable_page(unsigned i) {
#ifdef SRVROS_AIR62_FLIP
    if(i==11)return true;
#ifdef SRVROS_AIR62_MOTION
    if(i==14 || i==15)return true;
#endif
#endif
    return i==0 || i==5 || i==8 || i==9 || i==10;
}
static bool hsw_wake_mapping(unsigned i) {
    return i<trial.maps && vmm_kernel_mmio_page_matches(trial.s->root,HSW_WAKE_VA+i*4096,
            MMIO+hsw_wake_pages[i],39,writable_page(i));
}
static bool wake_identity(void) {
    return ownership() && hsw_wake_mapping(0) && hsw_wake_mapping(1) && hsw_wake_mapping(HSW_WAKE_MAPS);
}
#ifndef AIR62_MAP_TEST
#include "drivers/intel_cache_cpu.inc"
static uint64_t cache_clock(void *ctx){(void)ctx;return timer_monotonic_us();}
static struct x86_cache_snapshot saved_cache;
static bool cache_check(bool first) {
    const struct x86_cache_io io={NULL,read_cpu,read_msr,cache_clock};
    struct x86_cache_snapshot c;
    uint32_t a,b,x,d;
    cpuid(1,&a,&b,&x,&d);
    if(a!=0x40651 || !(d&(1u<<19)) || ((b>>8)&255)!=8 ||
       !x86_cache_snapshot(&c,&io) || c.cpu.physical_bits!=39 ||
       (!first && !x86_cache_equal(&saved_cache,&c)))return false;
    if(first)saved_cache=c;
    unsigned m,p,e,n;
    for(unsigned i=0;i<N(hsw_wake_pages)+N(pages);i++) {
        uint64_t pa=MMIO+(i<N(pages)?pages[i]:hsw_wake_pages[i-N(pages)]);
        if(!x86_cache_page(&c,pa,2,&m,&p,&e) || e!=0)return false;
    }
    if(!x86_cache_page(&c,trial.asls&~4095u,0,&m,&p,&e) || m!=6 || p!=6 || e!=6)return false;
    if(!rh_pa)return true;
    for(unsigned k=0;k<PRIVATE_RUNS;k++) {
        uint64_t pa=rh_pa+k*CHUNK;
        struct vmm_alias_observation alias;
        if(!vmm_kernel_dma_alias(trial.s->root,(uintptr_t)pmm_phys_to_virt(pa),pa,
             HSW_SLOT_PAGES,39,&alias) ||
           !x86_cache_range(&c,pa,HSW_SLOT_PAGES,alias.pat_index,&m,&p,&e,&n) ||
           m!=6 || p!=6 || e!=6)return false;
    }
    return true;
}
static uint32_t wake_read(unsigned off) {
    bool allowed=off==HSW_REQ || off==HSW_ACK || off==HSW_THREAD || off==0x120000 || off==0x120008;
    for(unsigned i=0;i<HSW_EXTRA;i++)if(off==hsw_extra[i])allowed=true;
    for(unsigned i=0;i<4;i++)
        if(off-hsw_engines[i]>=0x30 && off-hsw_engines[i]<=0x3c && !(off&3))allowed=true;
    for(unsigned i=0;i<DISPLAY_RESOURCE_COUNT;i++)if(off==display_resource_offsets[i])allowed=true;
    if(!allowed)return UINT32_MAX;
    for(unsigned i=0;i<N(hsw_wake_pages);i++)
        if((off&~4095u)==hsw_wake_pages[i] && i<trial.maps)
            return *(volatile const uint32_t *)(HSW_WAKE_VA+i*4096+(off&4095));
    return UINT32_MAX;
}
static void request_bit(bool on) {
    *(volatile uint32_t *)(HSW_WAKE_VA+0x188)=on?0x10001u:0x10000u;
    (void)wake_read(HSW_REQ);
}
static uint64_t disable_irqs(void) {
    uint64_t flags;
    __asm__ volatile("pushfq; popq %0; cli":"=r"(flags)::"memory");
    return flags;
}
static void restore_irqs(uint64_t flags) {
    __asm__ volatile("pushq %0; popfq"::"r"(flags):"memory","cc");
}
#else
static bool cache_check(bool first);
static uint32_t wake_read(unsigned off);
static void request_bit(bool on);
static uint64_t disable_irqs(void);
static void restore_irqs(uint64_t flags);
#endif

static bool firmware_location(void) {
    struct survey *s=trial.s;
    trial.asls=pci_read_config32(s->gpu,0xfc);
    trial.swsci=pci_read_config32(s->gpu,0xe8);
    uint64_t page=trial.asls&~4095u,end=trial.asls+8192ull;
    if(trial.swsci!=0x8000 || (trial.asls&3) || (trial.asls&4095)>4096-0x308 ||
       !page || end>trial.b->table || (page<trial.external_end && trial.external<end) ||
       !memory_type(page,end,LIMINE_MEMMAP_ACPI_NVS))return false;
    const struct limine_memmap_response *m=memmap_request.response;
    for(unsigned i=0;i<m->entry_count;i++) {
        const struct limine_memmap_entry *e=m->entries[i];
        if(e->base<=page && end<=e->base+e->length) {
            trial.fw_base=e->base;trial.fw_size=e->length;return true;
        }
    }
    return false;
}
static bool firmware_endpoint(void) {
    return pci_read_config32(trial.s->gpu,0xfc)==trial.asls &&
        pci_read_config32(trial.s->gpu,0xe8)==trial.swsci;
}
static const uint32_t fw_expected[INTEL_FW_WORDS]={
    0x65746e49,0x6172476c,0x63696870,0x6d654d73,8,0x02000000,31
};
static bool firmware_idle(bool *safe) {
    uint64_t root=trial.s->root,va=HSW_WAKE_VA+0x20000,pa=trial.asls&~4095u,old;
    for(unsigned n=0;n<2;n++) {
        if(!valid(trial.s) || !firmware_endpoint() || vmm_virt_to_phys_in_space(root,va,&old))return false;
        if(!vmm_map_page_in_space(root,va,pa,VMM_PAGE_NO_EXECUTE)){*safe=false;return false;}
        bool ok=vmm_virt_to_phys_in_space(root,va,&old) && old==pa;
        for(unsigned i=0;ok && i<INTEL_FW_WORDS;i++) {
#ifdef AIR62_MAP_TEST
            ok=mock_firmware(i)==fw_expected[i];
#else
            ok=*(volatile const uint32_t *)(va+(trial.asls&4095)+intel_fw_offsets[i])==fw_expected[i];
#endif
        }
        if(vmm_current_address_space()!=root || !vmm_unmap_page_in_space(root,va,&old) ||
           old!=pa || vmm_virt_to_phys_in_space(root,va,&old)){*safe=false;return false;}
        if(!ok || !firmware_endpoint())return false;
        trial.fw_checks++;
    }
    return true;
}

static uint32_t route_read(unsigned off) {
    for(unsigned i=0;i<N(pages);i++)
        if((off&~4095u)==pages[i])return reg(trial.s,i,off&4095);
    return wake_read(off);
}
static bool hsw_wake_route(void) {
    static const uint32_t route[DISPLAY_RESOURCE_COUNT]={
        0,0,0,0xc0000018,0x30000,0x30000,0x30000,0x82200000,0xd8004400,
        0,0,0,0,0,0,0,0,0x800000,0,0,0x80000011,0,0,0,0x80,0x80002900
    };
    if(!ownership() || !firmware_endpoint())return false;
    for(unsigned i=0;i<N(pages);i++)
        if(!vmm_kernel_mmio_page_matches(trial.s->root,WINDOW+i*4096,MMIO+pages[i],39,false))return false;
    for(unsigned i=HSW_WAKE_MAPS;i<N(hsw_wake_pages);i++)if(!hsw_wake_mapping(i))return false;
#ifdef SRVROS_AIR62_FLIP
    struct sample r;
    if(!bridges(trial.s,trial.b,false) || !sample(trial.s,&r) ||
       r.surface!=expected_surface || r.live!=expected_surface ||
       (confirmed_count && reg(trial.s,4,0x44)!=confirmed_count))return false;
    r.surface=r.live=0; /* Compare all other fields with the original panel. */
    if(!panel(&r))return false;
#else
    if(!checkpoint(trial.s,trial.b))return false;
#endif
    for(unsigned i=0;i<DISPLAY_RESOURCE_COUNT;i++) {
        uint32_t w=route_read(display_resource_offsets[i]);
        if(w!=route[i]){trial.route_index=i+1;trial.route_value=w;return false;}
    }
    for(unsigned i=0;i<4;i++)if(reg(trial.s,0,0x400+i*4)!=trial.s->row[0].wells[i])return false;
    return valid(trial.s);
}
#ifdef SRVROS_AIR62_MOTION
#include "air62_motion.inc"
#endif
#include "../diagnostics/haswell_park.inc"

static bool compare_table(bool *safe) {
    struct backing copy=*trial.b;
    uint64_t start=timer_monotonic_us();
    if(!checkpoint(trial.s,&copy) || reg(trial.s,0,0)!=copy.arb ||
       !backing_page(trial.s,&copy,safe,0x100000,hsw_snapshot,true) ||
       !backing_page(trial.s,&copy,safe,0x101000,hsw_snapshot,true))return false;
    for(unsigned i=0;i<512;i++) {
        if(!(i%32) && !checkpoint(trial.s,&copy))return false;
        if(!backing_page(trial.s,&copy,safe,0x200000+i*4096,hsw_snapshot,true) ||
           timer_monotonic_us()-start>2000000)return false;
    }
    if(!backing_page(trial.s,&copy,safe,0x100000,hsw_snapshot,true) ||
       !backing_page(trial.s,&copy,safe,0x101000,hsw_snapshot,true) ||
       !checkpoint(trial.s,&copy) || reg(trial.s,0,0)!=copy.arb ||
       timer_monotonic_us()-start>2000000)return false;
    trial.compares++;
    return true;
}
static bool allocate_private(void) {
#ifdef SRVROS_AIR62_PRESENT
    if(sessions.number>1) {
        if(rh_pa!=sessions.base || !rh_pin_ok() || !motion_intact())return false;
        for(unsigned k=0;k<PRIVATE_RUNS;k++) {
            uint64_t pa=rh_pa+k*CHUNK;
            if(trial.b->used[pa/CHUNK] || !memory_type(pa,pa+HSW_COPY_BYTES,LIMINE_MEMMAP_USABLE))return false;
        }
        return true;
    }
#endif
    const uint64_t span=(PRIVATE_RUNS-1)*CHUNK+HSW_COPY_BYTES;
    for(uint64_t base=0x10000000;base+span<=0x80000000;base+=CHUNK) {
        unsigned k=0;
        for(;k<PRIVATE_RUNS;k++) {
            uint64_t pa=base+k*CHUNK;
            if(!outside_external(pa) || trial.b->used[pa/CHUNK] ||
               !memory_type(pa,pa+HSW_COPY_BYTES,LIMINE_MEMMAP_USABLE) ||
               !pmm_frames_have_tag(pa,HSW_SLOT_PAGES,PMM_FRAME_FREE))break;
        }
        if(k!=PRIVATE_RUNS)continue;
        for(k=0;k<PRIVATE_RUNS;k++) {
            uint64_t pa=base+k*CHUNK;
            uint64_t got=pmm_alloc_frames_above_tagged(HSW_SLOT_PAGES,pa,PMM_FRAME_DMA);
            if(!k)rh_pa=got;
            if(got!=pa || !pmm_phys_to_virt(pa) || !outside_external(pa))return false;
        }
        return rh_pin_ok();
    }
    return false;
}
#ifdef SRVROS_AIR62_FLIP
#include "air62_frame.inc"
#endif
static bool prepare_private(void) {
    volatile uint32_t *p=pmm_phys_to_virt(rh_pa+(PRIVATE_RUNS-1)*CHUNK);
    if(!p || !rh_pin_ok())return false;
    for(unsigned i=0;i<HSW_COPY_BYTES/4;i++)p[i]=i<TILE_PAGES*1024?0:0x62aaccee;
#ifdef SRVROS_AIR62_FLIP
    if(!frame_copy(p,true))return false;
#ifdef SRVROS_AIR62_MOTION
    if(!motion_prepare())return false;
#endif
#endif
#ifndef AIR62_MAP_TEST
    for(unsigned i=0;i<HSW_COPY_BYTES/4;i+=16)__asm__ volatile("clflush (%0)"::"r"(p+i):"memory");
    __asm__ volatile("mfence":::"memory");
#endif
    return true;
}
static bool private_intact(void) {
    volatile uint32_t *p=pmm_phys_to_virt(rh_pa+(PRIVATE_RUNS-1)*CHUNK);
    if(!p || !rh_pin_ok())return false;
#ifdef SRVROS_AIR62_FLIP
    if(!frame_copy(p,false))return false;
#ifdef SRVROS_AIR62_MOTION
    if(!motion_intact())return false;
#endif
    for(unsigned i=TILE_PAGES*1024;i<HSW_COPY_BYTES/4;i++)if(p[i]!=0x62aacceeu)return false;
#else
    for(unsigned i=0;i<HSW_COPY_BYTES/4;i++)if(p[i]!=(i<TILE_PAGES*1024?0u:0x62aacceeu))return false;
#endif
    return true;
}
static bool wake_maps(bool *safe) {
    uint64_t root=trial.s->root;
    for(unsigned i=0;i<N(hsw_wake_pages);i++) {
        uint64_t va=HSW_WAKE_VA+4096*i,pa;
        if(!valid(trial.s) || vmm_virt_to_phys_in_space(root,va,&pa))return false;
        if(!vmm_map_page_in_space(root,va,MMIO+hsw_wake_pages[i],
            VMM_PAGE_CACHE_DISABLE|VMM_PAGE_NO_EXECUTE|(writable_page(i)?VMM_PAGE_WRITABLE:0))) {
            *safe=false;return false;
        }
        trial.maps++;
    }
    return true;
}
static bool retire_wake(void) {
    uint64_t root=trial.s->root;
    for(unsigned i=0;i<trial.maps;i++) {
        uint64_t va=HSW_WAKE_VA+i*4096,pa,old;
        if(vmm_current_address_space()!=root || !vmm_virt_to_phys_in_space(root,va,&pa) ||
           pa!=MMIO+hsw_wake_pages[i] || !vmm_unmap_page_in_space(root,va,&old) ||
           old!=pa || vmm_virt_to_phys_in_space(root,va,&old))return false;
        trial.retired++;
    }
    return true;
}

static void rehearse(struct survey *s,struct backing *b,uint32_t *words,bool *safe) {
    if(trial.used){*safe=false;return;}
    trial.used=true;trial.s=s;trial.b=b;hsw_snapshot=words;
    trial.stage="layout";
    if(!inherited_table(b,words) || !hsw_park_pages())return;
    trial.stage="reservation";
    if(!external_reserved())return;
    trial.stage="owner";
    uint64_t flags=disable_irqs();
    bool ok=ownership();
    restore_irqs(flags);
    if(!ok)return;
    trial.stage="firmware";
    if(!firmware_location())return;
#ifdef SRVROS_AIR62_PRESENT
    if(sessions.number>1) {
        if(sessions.asls!=trial.asls || sessions.external!=trial.external ||
           sessions.end!=trial.external_end || !rh_pa || rh_pa!=sessions.base)return;
        /* Retained DMA aliases require an IRQ-excluded page-table walk.
         * Compare against the original cache snapshot, never rebase it. */
        flags=disable_irqs();
        ok=ownership() && cache_check(false);
        restore_irqs(flags);
        if(!ok)return;
    } else
#endif
    if(!cache_check(true))return;
    if(!firmware_idle(safe))return;
    trial.stage="pin";
    if(!allocate_private())return;
    trial.stage="reservation";
    if(!external_reserved())return;
    flags=disable_irqs();
    ok=ownership() && cache_check(false);
    restore_irqs(flags);
    trial.stage="private";
    if(!ok || !prepare_private() || !private_intact())return;
    trial.stage="journal";
    if(!compare_table(safe))return;
    for(unsigned k=0;k<PRIVATE_SLOTS;k++)
        for(unsigned i=0;i<HSW_SLOT_PAGES;i++)hsw_slots[k][i]=words[SLOT+k*STEP+i];
    if(!rh_ready() || !firmware_idle(safe))return;
    trial.stage="maps";
    if(!wake_maps(safe)){if(!retire_wake())*safe=false;return;}
    const struct hsw_wake_io io={wake_identity,wake_read,request_bit,timer_monotonic_us};
    flags=disable_irqs();
    trial.stage="route";
    ok=ownership() && cache_check(false) && rh_pin_ok();
    if(ok && !external_reserved()){trial.stage="reservation";ok=false;}
    for(unsigned i=0;ok && i<N(hsw_wake_pages);i++)ok=hsw_wake_mapping(i);
    for(unsigned n=0;ok && n<2;n++)
        ok=hsw_wake_route() && wake_read(HSW_REQ)==0 && wake_read(HSW_ACK)==0;
#ifdef SRVROS_AIR62_FLIP
    if(ok) {
        trial.stage="frame";
        ok=private_intact() && hsw_wake_route() && reg(s,4,0x44)<UINT32_MAX-FLIP_N &&
           reg(s,4,0x40)<UINT32_MAX-(FLIP_N>2?FLIP_N*6:200);
    }
#endif
    if(ok) {
        trial.stage="engine";
        ok=hsw_wake_run(&trial.wake,&io);
        if((park_attempts && !ok) || (trial.wake.writes && !trial.wake.released)){
            *safe=false;return; /* Keep IRQ exclusion, mappings, wake and pin. */
        }
    } else ok=false;
    if(trial.wake.writes && (!wake_identity() || wake_read(HSW_REQ) || wake_read(HSW_ACK))) {
        *safe=false;return;
    }
#ifdef SRVROS_AIR62_FLIP
#ifdef SRVROS_AIR62_PRESENT
    unsigned required=motion_draws?motion_draws+1:0;
#else
    unsigned required=FLIP_N;
#endif
    if(ok && (expected_surface || flip_arms!=required || flip_latches!=required ||
       reg(s,4,0x44)!=flip_counts[required%(FLIP_N+1)])){*safe=false;return;}
#endif
    if(ok && (!rh_done || rh_bound!=RH_TOTAL || rh_restored!=rh_bound || rh_flushes!=2 ||
       !hsw_wake_route() || !cache_check(false) || !rh_pin_ok())){*safe=false;return;}
    restore_irqs(flags);
    if(!retire_wake()){*safe=false;return;}
    if(!trial.wake.writes)return;
    if(!firmware_idle(safe) || !private_intact() || !compare_table(safe) || !external_reserved()){*safe=false;return;}
    if(ok)trial.stage="restored";
}
