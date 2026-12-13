#include <srvros/x86_cache.h>
#include <srvros/intel_scanout_trial.h>
#include <srvros/timer.h>
#include <srvros/console.h>
static struct x86_cache_snapshot sample[2];
static bool attempted,report_ok;
static const unsigned audit_indices[]={0,2,3};
struct cache_audit_page {
    unsigned mtrr, pat, effective;
    bool ok;
};
struct cache_audit {
    uint64_t pages[3];
    struct cache_audit_page page[2][3][3];
    bool native, equal, complete, queries, preserved;
};
#ifdef SRVROS_CACHE_PROBE_HOST_TEST
bool cache_test_cpu(void *,struct x86_cache_cpu *);
bool cache_test_msr(void *,uint32_t,uint64_t *);
#define read_cpu cache_test_cpu
#define read_msr cache_test_msr
#else
static void cpuid(uint32_t leaf,uint32_t *a,uint32_t *b,uint32_t *c,uint32_t *d) {
    __asm__ volatile("cpuid":"=a"(*a),"=b"(*b),"=c"(*c),"=d"(*d):"a"(leaf),"c"(0));
}
static bool read_cpu(void *ctx,struct x86_cache_cpu *c) {
    (void)ctx;uint32_t a,b,x,d;
    cpuid(0,&a,&b,&x,&d);if(a<1)return false;
    c->vendor[0]=b;c->vendor[1]=d;c->vendor[2]=x;
    cpuid(1,&a,&b,&x,&d);c->signature=a;c->features=d;
    cpuid(0x80000000,&a,&b,&x,&d);if(a<0x80000008)return false;
    cpuid(0x80000008,&a,&b,&x,&d);c->physical_bits=a&255;
    __asm__ volatile("mov %%cr0,%0":"=r"(c->cr0));return true;
}
static bool read_msr(void *ctx,uint32_t n,uint64_t *v) {
    (void)ctx;uint32_t a,d;
    /* The core admits exactly architectural PAT/MTRR reads after feature
     * checks. No external register index or write callback is accepted. */
    __asm__ volatile("rdmsr":"=a"(a),"=d"(d):"c"(n));*v=a|((uint64_t)d<<32);return true;
}
#endif
static uint64_t now(void *ctx){(void)ctx;return timer_monotonic_us();}
static const struct x86_cache_io io={0,read_cpu,read_msr,now};
void intel_cache_probe_boot(void) {
    if(attempted)return;
    attempted=true;
    console_write("intel-cache: beginning bounded read-only CPU0 PAT/MTRR audit; no GPU authority\n");
    if(timer_reference_ready())(void)x86_cache_snapshot(&sample[0],&io);
}
static bool cache_audit_sample(struct cache_audit *audit) {
    report_ok=false;
    if(!attempted)return false;
    sample[1]=(struct x86_cache_snapshot){0};
    if(timer_reference_ready())(void)x86_cache_snapshot(&sample[1],&io);
    audit->native=intel_scanout_trial_cache_pages(audit->pages) &&
        sample[0].cpu.signature==0x306d4 && sample[0].cpu.physical_bits==39;
    audit->equal=x86_cache_equal(&sample[0],&sample[1]);
    audit->complete=audit->equal && sample[1].begin_us>=sample[0].end_us;
    audit->queries=audit->native;
    if(audit->native)for(unsigned n=0;n<2;n++)for(unsigned page=0;page<3;page++)for(unsigned j=0;j<3;j++) {
        struct cache_audit_page *p=&audit->page[n][page][j];
        *p=(struct cache_audit_page){.mtrr=255,.pat=255,.effective=255};
        p->ok=x86_cache_page(&sample[n],audit->pages[page],audit_indices[j],&p->mtrr,&p->pat,&p->effective);
        audit->queries=audit->queries && p->ok;
    }
    audit->preserved=audit->native && intel_scanout_trial_revalidate();
    report_ok=audit->complete && audit->queries && audit->preserved;
    return report_ok;
}

bool intel_cache_probe_prepare(void) {
    struct cache_audit audit={0};
    return cache_audit_sample(&audit);
}

bool intel_cache_probe_report(void) {
    if(!attempted)return true;
    struct cache_audit audit={0};
    const bool ok=cache_audit_sample(&audit);
    for(unsigned n=0;n<2;n++) {
        const struct x86_cache_snapshot *s=&sample[n];
        console_printf("intel-cache-sample: v=1 sample=%u status=%u begin_us=%u end_us=%u reads=%u count=%u fixed=%u signature=%x features=%x bits=%u cr0=%x pat=%x cap=%x def=%x vendor0=%x vendor1=%x vendor2=%x\n",
            (uint64_t)n,(uint64_t)s->status,s->begin_us,s->end_us,(uint64_t)s->reads,(uint64_t)s->count,(uint64_t)s->fixed_count,
            (uint64_t)s->cpu.signature,(uint64_t)s->cpu.features,(uint64_t)s->cpu.physical_bits,s->cpu.cr0,s->pat,s->cap,s->def_type,
            (uint64_t)s->cpu.vendor[0],(uint64_t)s->cpu.vendor[1],(uint64_t)s->cpu.vendor[2]);
        for(unsigned i=0;i<s->count && i<X86_CACHE_VARIABLES;i++)
            console_printf("intel-cache-variable: v=1 sample=%u index=%u base=%x mask=%x\n",(uint64_t)n,(uint64_t)i,s->base[i],s->mask[i]);
        for(unsigned i=0;i<s->fixed_count && i<X86_CACHE_FIXED;i++)
            console_printf("intel-cache-fixed: v=1 sample=%u index=%u raw=%x\n",(uint64_t)n,(uint64_t)i,s->fixed[i]);
        if(audit.native)for(unsigned page=0;page<3;page++)for(unsigned j=0;j<3;j++) {
            const struct cache_audit_page *p=&audit.page[n][page][j];
            console_printf("intel-cache-page: v=1 sample=%u page=%u physical=%x pat_index=%u ok=%u mtrr=%u pat=%u effective=%u\n",
                (uint64_t)n,(uint64_t)page,audit.pages[page],(uint64_t)audit_indices[j],(uint64_t)p->ok,
                (uint64_t)p->mtrr,(uint64_t)p->pat,(uint64_t)p->effective);
        }
    }
    console_printf("intel-cache-summary: v=1 cpu_complete=%u native_pages=%u preserved=%u equal=%u queries=%u writes=0 candidate_mappings=0 authority=none\n",
        (uint64_t)audit.complete,(uint64_t)(audit.native?3:0),(uint64_t)audit.preserved,
        (uint64_t)audit.equal,(uint64_t)audit.queries);
    return ok;
}

bool intel_cache_probe_uc_page(uint64_t physical) {
    struct x86_cache_snapshot current;unsigned m,p,e;uint64_t pages[3];
    if(!report_ok || !intel_scanout_trial_cache_pages(pages) || physical!=pages[1] ||
       !x86_cache_snapshot(&current,&io) || !x86_cache_equal(&sample[1],&current))return false;
    return x86_cache_page(&current,physical,2,&m,&p,&e) && e==0;
}

bool intel_cache_probe_owned_pte_uc(uint64_t physical) {
    struct x86_cache_snapshot current;
    unsigned mtrr,pat,effective;
    /* The driver independently checks the live BAR and exact GGTT slot.
     * Compare the full CPU cache context and require a UC MTRR at this page. */
    return physical==0xc0818000 && intel_cache_probe_context(&current) &&
           x86_cache_page(&current,physical,2,&mtrr,&pat,&effective) && !mtrr && !effective;
}

/* Keep the accepted candidate-page checker unchanged. These two explicitly
 * audited pages are only cache eligibility, never MMIO or hardware authority. */
bool intel_cache_probe_gt_uc_page(uint64_t physical,uint32_t offset) {
    struct x86_cache_snapshot current;unsigned m,p,e;uint64_t pages[3];
    if((offset!=0xa000 && offset!=0x130000) || !report_ok || !intel_scanout_trial_cache_pages(pages) ||
       pages[0]<0x101000 || physical!=pages[0]-0x101000+offset ||
       !x86_cache_snapshot(&current,&io) || !x86_cache_equal(&sample[1],&current))return false;
    return x86_cache_page(&current,physical,2,&m,&p,&e) && m==0 && e==0;
}

/* The separate eDP baseline recipe maps only these display pages. The
 * CRC adapter separately binds the permitted writes and mapping lifetime. */
bool intel_cache_probe_edp_uc_page(uint64_t physical, uint32_t offset, uint64_t mmio_base) {
    static const uint32_t pages[] = {
        0x41000, 0x42000, 0x43000, 0x44000, 0x45000, 0x46000, 0x48000,
        0x60000, 0x64000, 0x65000, 0x68000, 0x6f000, 0x70000, 0x71000, 0x72000, 0x7f000,
        0xc2000, 0xc7000, 0xc8000, 0x100000, 0x130000, 0x138000, 0x800000, 0x801000, 0x802000,
        0x818000 /* PCI-hold candidate observation; the alias is read-only. */
    };
    bool allowed = false;
    for (unsigned i = 0; i < sizeof(pages) / sizeof(pages[0]); ++i)
        allowed |= pages[i] == offset;
    struct x86_cache_snapshot current;
    unsigned m, p, e;
    return allowed && report_ok && mmio_base && !(mmio_base & 0xffffffu) &&
           mmio_base <= UINT64_MAX - offset && physical == mmio_base + offset &&
           x86_cache_snapshot(&current, &io) && x86_cache_equal(&sample[1], &current) &&
           x86_cache_page(&current, physical, 2, &m, &p, &e) && m == 0 && e == 0;
}

/* Cache eligibility only: callers separately bind firmware catalog ownership,
 * pointer, exact RO/NX mapping and lifetime; never accepts MMIO or UC aliases. */
bool intel_cache_probe_firmware_wb_page(uint64_t physical) {
    struct x86_cache_snapshot current;unsigned m,p,e;
    if(!report_ok || physical<4096 || physical>=0x100000000ull || (physical&4095) ||
       !x86_cache_snapshot(&current,&io) || !x86_cache_equal(&sample[1],&current))return false;
    return x86_cache_page(&current,physical,0,&m,&p,&e) && m==6 && p==6 && e==6;
}

/* Dedicated wake adapter only. Existing read-only allowlists stay unchanged. */
bool intel_cache_probe_wake_uc_page(uint64_t physical,uint32_t offset) {
    struct x86_cache_snapshot current;unsigned m,p,e;uint64_t pages[3];
    if((offset!=0xa000 && offset!=0x130000 && offset!=0x138000) || !report_ok ||
       !intel_scanout_trial_cache_pages(pages) || pages[0]<0x101000 || physical!=pages[0]-0x101000+offset ||
       !x86_cache_snapshot(&current,&io) || !x86_cache_equal(&sample[1],&current))return false;
    return x86_cache_page(&current,physical,2,&m,&p,&e) && m==0 && e==0;
}

/* Exact read-only engine pages; no widening of earlier observer/wake gates. */
bool intel_cache_probe_engine_uc_page(uint64_t physical,uint32_t offset) {
    struct x86_cache_snapshot current;unsigned m,p,e;uint64_t pages[3];
    if((offset!=0x2000 && offset!=0x12000 && offset!=0x1a000 && offset!=0x1c000 && offset!=0x22000) || !report_ok ||
       !intel_scanout_trial_cache_pages(pages) || pages[0]<0x101000 || physical!=pages[0]-0x101000+offset ||
       !x86_cache_snapshot(&current,&io) || !x86_cache_equal(&sample[1],&current))return false;
    return x86_cache_page(&current,physical,2,&m,&p,&e) && m==0 && e==0;
}

bool intel_cache_probe_reader_uc_page(uint64_t physical,uint32_t offset) {
    struct x86_cache_snapshot current;unsigned m,p,e;uint64_t pages[3];
    if((offset!=0x70000 && offset!=0x71000 && offset!=0x72000) || !report_ok ||
       !intel_scanout_trial_cache_pages(pages) || pages[0]<0x101000 || physical!=pages[0]-0x101000+offset ||
       !x86_cache_snapshot(&current,&io) || !x86_cache_equal(&sample[1],&current))return false;
    return x86_cache_page(&current,physical,2,&m,&p,&e) && m==0 && e==0;
}

/* Separate exact read-only Broadwell TLB-control page, never a write grant. */
bool intel_cache_probe_completion_uc_page(uint64_t physical,uint32_t offset) {
    struct x86_cache_snapshot current;unsigned m,p,e;uint64_t pages[3];
    if(offset!=0x4000 || !report_ok || !intel_scanout_trial_cache_pages(pages) ||
       pages[0]<0x101000 || physical!=pages[0]-0x101000+offset ||
       !x86_cache_snapshot(&current,&io) || !x86_cache_equal(&sample[1],&current))return false;
    return x86_cache_page(&current,physical,2,&m,&p,&e) && m==0 && e==0;
}

bool intel_cache_probe_hda_uc_page(uint64_t physical) {
    struct x86_cache_snapshot current;unsigned m,p,e;
    if(physical!=0xc1610000ull || !report_ok || !x86_cache_snapshot(&current,&io) ||
       !x86_cache_equal(&sample[1],&current))return false;
    return x86_cache_page(&current,physical,2,&m,&p,&e) && m==0 && e==0;
}

/* Dedicated BCS-reset image only; never expands existing allowlists. */
bool intel_cache_probe_reset_uc_page(uint64_t physical,uint32_t offset) {
    struct x86_cache_snapshot current;unsigned m,p,e;uint64_t pages[3];
    if(offset!=0x9000 || !report_ok || !intel_scanout_trial_cache_pages(pages) ||
       pages[0]<0x101000 || physical!=pages[0]-0x101000+offset ||
       !x86_cache_snapshot(&current,&io) || !x86_cache_equal(&sample[1],&current))return false;
    return x86_cache_page(&current,physical,2,&m,&p,&e) && m==0 && e==0;
}

/* The caller owns exclusion and deadlines; this is an observation, not a lease. */
bool intel_cache_probe_context(struct x86_cache_snapshot *out) {
 if(!out || !report_ok)return false;
 return x86_cache_snapshot(out,&io) && x86_cache_equal(&sample[1],out);
}
