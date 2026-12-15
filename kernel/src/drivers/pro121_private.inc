/* Driver-owned system RAM only. The immutable GPU observer claim stays
 * unchanged. No encoders, GPU bindings, hardware grants or MMIO stores. */
#include <srvros/scanout_memory.h>
#include "pro121_tile.h"

enum { P121_BANDS=3, P121_ROWS=560 };
struct private_band {
    struct scanout_memory memory;
    struct scanout_memory_token token;
    struct scanout_memory_hold hold[2];
    uint64_t base;
    unsigned pages;
    bool returning;
};
struct private_trial {
    struct scanout_memory_pool pool;
    struct private_band band[P121_BANDS];
    struct pro121_watch watch;
    uint32_t pci[11];
    unsigned samples;
    unsigned created,verified,scanned,returned,phase,reason;
};

static uint64_t private_allocate(void *ctx,uint32_t pages) {
    struct private_band *b=ctx;
    if(b->base || pages!=b->pages)return 0;
    b->base=pmm_alloc_frames_above_tagged(pages,1ull<<32,PMM_FRAME_GENERAL);
    return b->base;
}
static bool private_validate(void *ctx,uint64_t pa,uint32_t pages) {
    struct private_band *b=ctx;
    return pa==b->base && pages==b->pages && pa>=(1ull<<32) && !(pa&4095) &&
           pa<=(1ull<<39)-4096ull*pages && pmm_frames_have_tag(pa,pages,PMM_FRAME_GENERAL);
}
static bool private_release(void *ctx,uint64_t pa,uint32_t pages) {
    struct private_band *b=ctx;
    if(!b->returning || !private_validate(b,pa,pages))return false;
    b->returning=false;
    pmm_free_frame_range(pa,pages);
    return pmm_frames_have_tag(pa,pages,PMM_FRAME_FREE);
}

static bool private_create(struct private_trial *t) {
    if(t->phase || t->pool.epoch)return false;
    t->phase=1;
    for(unsigned n=0;n<P121_BANDS;n++) {
        struct private_band *b=&t->band[n];
        struct scanout_memory_layout layout;
        unsigned rows=n==2?480:P121_ROWS,tail=n==2?P121_SPAN-PRO121_IMAGE:0;
        if(!scanout_memory_layout(2560,rows,10240,true,&layout))return false;
        b->pages=layout.pages+tail;
        struct scanout_memory_io io={b,private_allocate,private_validate,private_release};
        if(!scanout_memory_create_with_tail(&b->memory,&t->pool,(uintptr_t)t,&layout,tail,
                                            1ull<<39,io,&b->token))return false;
        ++t->created;
        t->watch.base[n]=b->base;
        t->watch.end[n]=b->base+4096ull*b->pages;
        for(unsigned j=0;j<n;j++)
            if(b->base<t->watch.end[j] && t->watch.base[j]<t->watch.end[n])return false;
    }
    t->phase=2;
    return true;
}

static uint32_t private_pattern(unsigned pixel) {
    return 0x9e3779b1u*pixel+0x51a8b7c3u;
}
/* Inverse readback is deliberately independent of the forward tile helper. */
static bool private_fill(struct private_trial *t,unsigned n) {
    if(t->phase!=3 || t->verified!=n || n>=P121_BANDS)return false;
    struct private_band *b=&t->band[n];
    struct scanout_memory_cpu lease;
    if(!scanout_memory_cpu_begin(&b->memory,&b->token,&lease))return false;
    volatile uint32_t *p=pmm_phys_to_virt(lease.physical);
    unsigned rows=n==2?480:P121_ROWS,words=rows*2560,offset=n*P121_ROWS*2560;
    bool ok=p && lease.physical==b->base && lease.bytes==4096ull*b->pages &&
            lease.bytes/4==words+(n==2?160*1024:0);
    if(ok) {
        for(unsigned y=0;y<rows;y++)for(unsigned x=0;x<2560;x++)
            p[pro121_tile_word(x,y)]=private_pattern(offset+2560*y+x);
        for(unsigned i=words;i<lease.bytes/4;i++)p[i]=0;
        for(unsigned i=0;i<words;i++) {
            unsigned tile=i/1024,x=(tile%20)*128+i%128,y=(tile/20)*8+i%1024/128;
            if(p[i]!=private_pattern(offset+2560*y+x)){ok=false;break;}
        }
        for(unsigned i=words;i<lease.bytes/4;i++)if(p[i])ok=false;
    }
    if(!scanout_memory_cpu_end(&b->memory,&lease) || !ok)return false;
    ++t->verified;
    return true;
}

static bool private_return(struct private_trial *t) {
    if(t->phase!=4 || t->scanned!=2 || t->verified!=3 || t->watch.hits || t->returned)return false;
    t->phase=5;
    for(unsigned i=P121_BANDS;i;i--) {
        struct private_band *b=&t->band[i-1];
        b->returning=true;
        if(!scanout_memory_close(&b->memory,&b->token))return false;
        ++t->returned;
    }
    t->phase=6;
    return true;
}

#ifndef PRO121_PRIVATE_TEST
static bool private_cpu_views(const struct private_trial *t,const struct pro121_cpu *cpu,uint64_t root) {
    struct x86_cache_snapshot fresh;
    const struct x86_cache_io io={NULL,read_cpu,read_msr,now};
    if(!vmm_diagnostic_sole_kernel_root(root) || !x86_cache_snapshot(&fresh,&io) ||
       !x86_cache_equal(&fresh,&cpu->before))return false;
    for(unsigned n=0;n<P121_BANDS;n++) {
        const struct private_band *b=&t->band[n];
        uint64_t va=(uintptr_t)pmm_phys_to_virt(b->base);
        struct vmm_alias_span span={va,b->base,b->pages};
        struct vmm_alias_observation leaf={0};
        struct vmm_alias_inventory inventory={0};
        unsigned m,p,e,checks;
        if(b->base!=t->watch.base[n] || b->base+4096ull*b->pages!=t->watch.end[n] ||
           !pmm_frames_have_tag(b->base,b->pages,PMM_FRAME_GENERAL) ||
           !vmm_diagnostic_unique_kernel_aliases(root,&span,1,39,cpu->ram,cpu->count,&inventory,NULL) ||
           !vmm_diagnostic_kernel_alias(root,va,b->base,b->pages,39,&leaf,NULL) ||
           !leaf.writable || leaf.user || leaf.pages!=b->pages ||
           !x86_cache_range(&fresh,b->base,b->pages,leaf.pat_index,&m,&p,&e,&checks) ||
           !checks || m!=6 || p!=6 || e!=6)return false;
    }
    return true;
}

/* The Pro has a separate identity from the Air. Validate each pointer
 * before reading the next fixed capability. TP clear is not a drain. */
static bool private_requester(struct private_trial *t,struct backing_adapter *a,unsigned n) {
    static const uint8_t off[]={0,4,8,0x2c,0x34,0x90,0xd0,0xa4,0xa8,0xfc,0xe8};
    static const uint32_t mask[]={~0u,0x100002,~0u,~0u,255,65535,0x7ffff,~0u,~0x100u,0,0};
    static const uint32_t want[]={0x162b8086,0x100002,0x03000009,0x013f106b,0x90,
                                  0xd005,0x2a401,0x03060013,0,0,0};
    const struct pci_device *gpu=a->common.gpu;
    if(n!=t->samples || n>=4 || !a->fenced() || !intel_boot_check(INTEL_BOOT_OBSERVER,gpu))return false;
    unsigned reads=0,drift=0;
    for(;reads<sizeof(off);reads++) {
        uint32_t v=pci_read_config32(gpu,off[reads]);
        if(v==UINT32_MAX || (v&mask[reads])!=want[reads])break;
        if(n && t->pci[reads]!=v)drift|=1u<<reads;
        if(!n)t->pci[reads]=v;
    }
    console_printf("pro121-page: sample=%u valid=%u drift=%u bme=%u pending=%u asls=%u swsci=%u\n",
        (uint64_t)n,(uint64_t)reads,(uint64_t)drift,(uint64_t)((t->pci[1]>>2)&1),
        (uint64_t)((t->pci[8]>>8)&1),(uint64_t)(t->pci[9]!=0),(uint64_t)(t->pci[10]!=0));
    if(reads!=sizeof(off) || drift || !a->fenced() || !intel_boot_check(INTEL_BOOT_OBSERVER,gpu))return false;
    t->samples++;
    return true;
}

static bool private_checkpoint(struct private_trial *t,const struct pro121_cpu *cpu,
                               struct backing_adapter *a,const struct pro121_backing *pro,
                               struct pro121_scan *work,const struct intel_backing_io *io) {
    unsigned n=t->scanned;
    if(n>=2 || t->phase!=2+n || (n && t->verified!=3) || !a->fenced())return false;
    for(unsigned j=0;j<P121_BANDS;j++) {
        struct private_band *b=&t->band[j];
        if(!scanout_memory_hold_begin(&b->memory,&b->token,&b->hold[n]))return false;
    }
    struct pro121_layout l={0};
    a->fence_entries=pro->audit.ggtt_bytes/8;
    bool ok=private_requester(t,a,2*n) && pro121_scan_watched(&l,work,pro,a->panel,io,&t->watch);
    a->fence_entries=0;
    console_printf("pro121-private: checkpoint=%u passes=%u maps=%u retained=%u hits=%u\n",
        (uint64_t)n,(uint64_t)l.passes,(uint64_t)l.maps,(uint64_t)l.retained,(uint64_t)t->watch.hits);
    if(!ok || !private_requester(t,a,2*n+1) || !pro121_cpu_layout(&l,&pro->audit) || t->watch.hits || !a->fenced() ||
       !intel_boot_check(INTEL_BOOT_OBSERVER,a->common.gpu))return false;
    for(unsigned j=0;j<P121_BANDS;j++)if(!scanout_memory_hold_end(&t->band[j].hold[n]))return false;
    ++t->scanned;
    uint64_t flags;
    __asm__ volatile("pushfq; popq %0; cli":"=r"(flags)::"memory");
    ok=private_cpu_views(t,cpu,a->common.cr3);
    if(ok) {
        ++t->phase;
        if(!n) {
            for(unsigned j=0;j<P121_BANDS && ok;j++)ok=private_fill(t,j);
        } else ok=private_return(t);
    }
    if(flags&512)__asm__ volatile("sti":::"memory");
    return ok;
}

static void pro121_private_trial(const struct pro121_cpu *cpu,struct backing_adapter *a,
                                 const struct pro121_backing *pro,struct pro121_scan *work,
                                 const struct intel_backing_io *io) {
    static struct private_trial t;
    console_write("pro121-private: begin unbound RAM\n");
    if(!private_create(&t))t.reason=1;
    else if(!private_checkpoint(&t,cpu,a,pro,work,io))t.reason=2;
    else if(!private_checkpoint(&t,cpu,a,pro,work,io))t.reason=3;
    const struct pro121_watch *w=&t.watch;
    console_printf("pro121-page: slot=%u samples=%u changed=%u zero=%u,%u,%u,%u client=%u writes=0\n",
        (uint64_t)w->slot,(uint64_t)w->samples,(uint64_t)w->changed,(uint64_t)w->zeros[0],
        (uint64_t)w->zeros[1],(uint64_t)w->zeros[2],(uint64_t)w->zeros[3],
        (uint64_t)intel_boot_claimed_client());
    /* No speculative free on incomplete evidence. Keep uncertain allocations
     * pinned until reset, with no GPU address or hardware access granted. */
    console_printf("pro121-private: phase=%u reason=%u created=%u scans=%u verified=%u released=%u fenced=%u bound=0 gpu_writes=0 ownership=ram-only\n",
        (uint64_t)t.phase,(uint64_t)t.reason,(uint64_t)t.created,(uint64_t)t.scanned,
        (uint64_t)t.verified,(uint64_t)t.returned,(uint64_t)a->fenced());
}
#endif
