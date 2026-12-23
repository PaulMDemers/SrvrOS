/* Air7,2 Home enters S3 with the BSP as the only running processor.
 * No MP request, AP startup or user dispatch is permitted in this image.
 * This is NOT a live SMP MTRR updater. Other processors would need a
 * rendezvous and the same map before they could access shared memory. */
#include <srvros/x86_cache.h>

static struct x86_cache_snapshot air_saved_cache;
static bool air_cache_armed;

/* Only the 2017 Air map measured before suspend. These five UC ranges
 * cover the PCI hole from 0x8b000000 up to 4 GiB without a gap. Do not
 * enable default WB with the firmware wake ranges still in place. */
static bool air_cache_map(const struct x86_cache_snapshot *s) {
    static const uint32_t base[]={0xc0000000,0xa0000000,0x90000000,0x8c000000,0x8b000000};
    static const uint64_t mask[]={0x7fc0000800,0x7fe0000800,0x7ff0000800,0x7ffc000800,0x7fff000800};
    if (s->status!=CACHE_OBSERVED || s->cpu.signature!=0x306d4 || s->cpu.physical_bits!=39 ||
        s->cap!=0xd0a || s->count!=10 || s->fixed_count!=11 || s->def_type!=0xc06 ||
        s->pat!=0x0000010500070406 || !x86_cache_equal(s,s)) return false;
    for (unsigned i=0;i<10;i++)
        if (s->base[i]!=(i<5?base[i]:0) || s->mask[i]!=(i<5?mask[i]:0)) return false;
    for (unsigned i=0;i<11;i++) {
        uint64_t type=i<2?0x0606060606060606ull:(i>=3 && i<=6)?0x0505050505050505ull:0;
        if (s->fixed[i]!=type) return false;
    }
    return true;
}

struct air_cache_controls { uint64_t cr0,cr3,cr4; };

#ifndef AIR72_MTRR_HOST
#include "../../drivers/intel_cache_cpu.inc"
static uint64_t air_cache_time(void *arg) { (void)arg;return timer_monotonic_us(); }
static bool air_cache_read(struct x86_cache_snapshot *s) {
    const struct x86_cache_io io={NULL,read_cpu,read_msr,air_cache_time};
    return x86_cache_snapshot(s,&io);
}

static bool air_cache_exclusive(struct air_cache_controls *r) {
    uint64_t flags;
    __asm__ volatile("pushfq; popq %0; mov %%cr0,%1; mov %%cr3,%2; mov %%cr4,%3"
        :"=r"(flags),"=r"(r->cr0),"=r"(r->cr3),"=r"(r->cr4)::"memory");
    uint32_t a,b,c,d;
    cpuid(1,&a,&b,&c,&d);
    return a==0x306d4 && !(c&(1u<<31)) && (d&(1u<<5)) && (segment_base(0x1b)&0x100) &&
        !(flags&0x200) && !(r->cr0&(3ull<<29)) && !(r->cr4&((1u<<17)|(1u<<12))) &&
        vmm_kernel_root_current(r->cr3) && scheduler_s3_parked() && lapic_periodic_timer_paused() &&
        s3_air72_hold_display(air_display_pid);
}

/* Intel SDM Vol. 3A, MTRR update procedure. IF is already clear.
 * Clear PGE and reload CR3 even when PGE was off. PCID is excluded.
 * No clock, logging or device access inside the no-fill interval. */
static void air_cache_disable(const struct air_cache_controls *r) {
    __asm__ volatile("mov %0,%%cr0; wbinvd; mov %1,%%cr4; mov %2,%%cr3"
        ::"r"(r->cr0|(1ull<<30)),"r"(r->cr4&~0x80ull),"r"(r->cr3):"memory");
}
static bool air_cache_write(uint32_t index,uint64_t value) {
    __asm__ volatile("wrmsr"::"c"(index),"a"((uint32_t)value),"d"((uint32_t)(value>>32)):"memory");
    return segment_base(index)==value;
}
static void air_cache_enable(const struct air_cache_controls *r) {
    __asm__ volatile("wbinvd; mov %0,%%cr3; mov %1,%%cr0; mov %2,%%cr4"
        ::"r"(r->cr3),"r"(r->cr0),"r"(r->cr4):"memory");
}
#endif

static bool air_cache_save(void) {
    struct air_cache_controls r;
    if (air_cache_armed || !air_cache_exclusive(&r) || !air_cache_read(&air_saved_cache) ||
        !air_cache_map(&air_saved_cache) || air_saved_cache.cpu.cr0!=r.cr0) return false;
    air_cache_armed=true;
    return true;
}

static bool air_cache_restore(void) {
    struct air_cache_controls r;
    struct x86_cache_snapshot live;
    const struct x86_cache_snapshot *s=&air_saved_cache;
    if (!air_cache_armed) return false;
    air_cache_armed=false;
    if (!air_cache_exclusive(&r) || r.cr0!=s->cpu.cr0 || !air_cache_map(s) ||
        !air_cache_read(&live) || live.cap!=s->cap || live.pat!=s->pat ||
        live.cpu.signature!=s->cpu.signature || live.cpu.physical_bits!=39 ||
        live.cpu.features!=s->cpu.features || live.cpu.cr0!=r.cr0 ||
        (live.def_type!=0xc00 && live.def_type!=s->def_type)) return false;
    uint64_t before=live.def_type;
    unsigned fixed=0,variable=0;
    for (unsigned i=0;i<s->count;i++)
        if (live.base[i]!=s->base[i] || live.mask[i]!=s->mask[i]) variable|=1u<<i;
    for (unsigned i=0;i<s->fixed_count;i++)
        if (live.fixed[i]!=s->fixed[i]) fixed|=1u<<i;
    bool changed=!x86_cache_equal(s,&live);
    if (changed) {
        if (before!=0xc00) return false;
        air_cache_disable(&r);
        bool ok=air_cache_write(0x2ff,0);
        for (unsigned i=0;ok && i<s->count;i++) if (variable&(1u<<i)) {
            uint32_t reg=0x200+2*i;
            ok=air_cache_write(reg+1,0) && air_cache_write(reg,s->base[i]) &&
               air_cache_write(reg+1,s->mask[i]);
        }
        for (unsigned i=0;ok && i<s->fixed_count;i++) if (fixed&(1u<<i)) {
            uint32_t reg=i==0?0x250:i<3?0x258+i-1:0x268+i-3;
            ok=air_cache_write(reg,s->fixed[i]);
        }
        if (ok) ok=air_cache_write(0x2ff,s->def_type);
        if (!ok) (void)air_cache_write(0x2ff,0);
        air_cache_enable(&r);
        if (!ok || !air_cache_read(&live) || !x86_cache_equal(s,&live)) return false;
    }
    console_printf("air72-mtrr: before=%x saved=%x variable=%x fixed=%x changed=%u verified=1\n",
        before,s->def_type,(uint64_t)variable,(uint64_t)fixed,(uint64_t)changed);
    return true;
}
