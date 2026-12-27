/* Driver-owned system RAM only. The immutable GPU observer claim stays
 * unchanged. No encoders, GPU bindings, hardware grants or MMIO stores. */
#include <srvros/scanout_memory.h>
#include "pro121_tile.h"
#include <srvros/intel_bdw_surface.h>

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
    struct private_band band[P121_PRIVATE_BANDS];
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
    struct bdw_surface_plan p=bdw_surface_plan(BDW_PANEL_PRO121);
    if(p.width!=2560 || p.height!=1600 || p.columns*512!=10240 ||
       p.band_rows*8!=P121_ROWS || p.bands!=P121_BANDS || p.pages!=P121_SPAN ||
       p.rows*p.columns!=PRO121_IMAGE)return false;
    t->phase=1;
    for(unsigned n=0;n<P121_PRIVATE_BANDS;n++) {
        struct private_band *b=&t->band[n];
        struct scanout_memory_layout layout;
        unsigned local=n%P121_BANDS;
        unsigned rows=local+1==p.bands?p.height-local*P121_ROWS:P121_ROWS;
        if(!scanout_memory_layout(p.width,rows,p.columns*512,true,&layout))return false;
        b->pages=bdw_band_pages(BDW_PANEL_PRO121,local);
        if(b->pages<layout.pages)return false;
        unsigned tail=b->pages-layout.pages;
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
    if(t->phase!=3 || t->verified!=n || n>=P121_PRIVATE_BANDS)return false;
    struct private_band *b=&t->band[n];
    struct scanout_memory_cpu lease;
    if(!scanout_memory_cpu_begin(&b->memory,&b->token,&lease))return false;
    volatile uint32_t *p=pmm_phys_to_virt(lease.physical);
    unsigned local=n%P121_BANDS;
    unsigned rows=local==2?480:P121_ROWS,words=rows*2560;
    unsigned offset=(n/P121_BANDS*1600+local*P121_ROWS)*2560;
    bool ok=p && lease.physical==b->base && lease.bytes==4096ull*b->pages &&
            lease.bytes/4==words+(local==2?160*1024:0);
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

#include "pro121_pair.inc"

static bool private_return(struct private_trial *t) {
    if(t->phase!=4 || t->scanned!=2 || t->verified!=P121_PRIVATE_BANDS || !pair_retired(t) || t->watch.hits || t->returned)return false;
    t->phase=5;
    for(unsigned i=P121_PRIVATE_BANDS;i;i--) {
        struct private_band *b=&t->band[i-1];
        b->returning=true;
        if(!scanout_memory_close(&b->memory,&b->token))return false;
        ++t->returned;
    }
    t->phase=6;
    return true;
}

/* Each checkpoint contains two complete walks. Count the completed
 * checkpoint before deciding whether the paired rehearsal can start. */
static bool private_finish_scan(struct private_trial *t,unsigned n,bool views,uint64_t base,uint64_t end) {
    if(n>=2 || t->scanned!=n || t->phase!=2+n || t->watch.passes!=2*(n+1) ||
       t->watch.drift || t->watch.hits)return false;
#ifdef SRVROS_PRO121_TIMELINE
    if(!p121_ring_held() || !p121_ring_backing(t->watch.baseline,t->watch.entries,base,end))return false;
    if(n)p121_ring_verified=true;
#endif
    ++t->scanned;
    if(!views || (n && !pair_rehearse(t,base,end)))return false;
    for(unsigned j=0;j<P121_PRIVATE_BANDS;j++)
        if(!scanout_memory_hold_end(&t->band[j].hold[n]))return false;
    ++t->phase;
    if(n)return private_return(t);
    for(unsigned j=0;j<P121_PRIVATE_BANDS;j++)
        if(!private_fill(t,j))return false;
    return true;
}

/* Preserve aperture positions before private_classify groups the saved
 * words in place. Only a uniform, present interior in the stolen range
 * identifies a candidate. No target dereference or physical address log. */
enum { P121_SHARED_RANGES=32 };
struct private_shared {
    struct { unsigned first,end; } ranges[P121_SHARED_RANGES];
    unsigned runs,total,guard,guard_present;
    bool valid;
};
static struct private_shared private_locate(const uint64_t *words,uint64_t base,uint64_t end) {
    struct private_shared s={0};
    const uint64_t mask=0x0000007ffffff000ull;
    uint64_t ref=words[P121_APERTURE],pa=ref&mask;
    if(!(ref&1) || ref>>39 || pa<base || pa>=end)return s;
    for(unsigned i=P121_APERTURE+1;i<P121_MAX_TABLE-1;i++)
        if(words[i]!=ref)return s;
    for(unsigned i=0;i<P121_APERTURE;i++) {
        uint64_t v=words[i];
        if(!(v&1) || (v&mask)!=pa)continue;
        if(v!=ref)return s;
        if(!s.runs || s.ranges[s.runs-1].end!=i) {
            if(s.runs==P121_SHARED_RANGES)return s;
            s.ranges[s.runs++].first=i;
        }
        s.ranges[s.runs-1].end=i+1;
        s.total++;
    }
    uint64_t guard=words[P121_MAX_TABLE-1];
    s.guard_present=guard&1;
    s.guard=guard==ref;
    if(s.guard_present && (guard&mask)==pa && !s.guard)return s;
    s.valid=true;
    return s;
}

/* Only operate on the saved words, after all MMIO views have retired.
 * Keep aperture and guard references in the grouping, but count only the
 * interior off-aperture slots in the five mutually exclusive classes. */
struct private_classes {
    unsigned zero,invalid,unknown,single,uniform,mixed;
    unsigned groups,largest,cross,stolen,longest,flags;
};
static struct private_classes private_classify(uint64_t *words,unsigned count,
                                              uint64_t base,uint64_t end) {
    const uint64_t mask=0x0000007ffffff000ull,outside=1ull<<63;
    struct private_classes c={0};
    unsigned used=0,run=0;
    uint64_t last=0;
    for(unsigned i=0;i<count;i++) {
        uint64_t v=words[i],pa=v&mask;
        bool interior=i>=P121_APERTURE && i+1<count;
        if(interior) {
            if(!v)c.zero++;
            else if(!(v&1))c.invalid++;
            else if(v>>39)c.unknown++;
            else {
                if(pa>=base && pa<end)c.stolen++;
                run=v==last?run+1:1;
                if(run>c.longest)c.longest=run;
                last=v;
            }
            if(!(v&1) || v>>39)run=0;
        }
        if((v&1) && !(v>>39))words[used++]=v|(interior?0:outside);
        else if(v>>39 && (v&1) && !interior)c.unknown++;
    }
    /* In-place binary radix grouping by physical page only. The high
     * software tag and low flag bits never participate in the key. */
    for(uint64_t bit=1ull<<38;bit>=4096;bit>>=1) {
        uint64_t prefix=mask&~(2*bit-1);
        for(unsigned first=0;first<used;) {
            unsigned split=first;
            uint64_t key=words[first]&prefix;
            do {
                if(!(words[first]&bit)) {
                    uint64_t tmp=words[split];
                    words[split++]=words[first];
                    words[first]=tmp;
                }
                first++;
            } while(first<used && (words[first]&prefix)==key);
        }
    }
    for(unsigned i=0;i<used;) {
        unsigned start=i,n=0;
        uint64_t v=words[i];
        bool mixed=false;
        do {
            if(!(words[i]&outside))n++;
            if((words[i]^v)&4095)mixed=true;
            i++;
        } while(i<used && !((words[i]^v)&mask));
        if(!n)continue;
        if(i-start==1){c.single++;continue;}
        c.groups++;
        if(i-start!=n)c.cross+=n;
        if(mixed)c.mixed+=n;
        else {
            c.uniform+=n;
            if(n>c.largest){c.largest=n;c.flags=v&4095;}
        }
    }
    return c;
}

#ifndef PRO121_PRIVATE_TEST
#ifdef SRVROS_PRO121_HOME_SCAN
#include "pro121_cache_inventory.inc"
#endif
static bool private_cpu_views(const struct private_trial *t,const struct pro121_cpu *cpu,uint64_t root) {
    struct x86_cache_snapshot fresh;
    const struct x86_cache_io io={NULL,read_cpu,read_msr,now};
    if(!vmm_diagnostic_sole_kernel_root(root) || !x86_cache_snapshot(&fresh,&io) ||
       !x86_cache_equal(&fresh,&cpu->before))return false;
#ifdef SRVROS_PRO121_HOME_SCAN
    if(!cache_holds(t,t->scanned) || !p121_ring_held())return false;
    struct cache_sample *r=&census[t->scanned];
    if(r->begin || fresh.begin_us<cpu->after.end_us)return false;
    r->root=root;
    r->begin=fresh.begin_us;
#endif
    for(unsigned n=0;n<P121_PRIVATE_BANDS;n++) {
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
#ifdef SRVROS_PRO121_HOME_SCAN
        if(inventory.pages[0]!=b->pages || !inventory.matches[0])return false;
        r->run[n]=(struct cache_run){b->base,b->token.epoch,b->hold[t->scanned?1:0].serial,leaf,checks};
        ++r->done;
#endif
    }
#ifdef SRVROS_PRO121_HOME_SCAN
    return cache_finish(t,cpu,&fresh,&io);
#else
    return true;
#endif
}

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
    if(n>=2 || t->phase!=2+n || (n && t->verified!=P121_PRIVATE_BANDS) || !a->fenced())return false;
    for(unsigned j=0;j<P121_PRIVATE_BANDS;j++) {
        struct private_band *b=&t->band[j];
        if(!scanout_memory_hold_begin(&b->memory,&b->token,&b->hold[n]))return false;
    }
    struct pro121_layout l={0};
    a->fence_entries=pro->audit.ggtt_bytes/8;
    bool ok=private_requester(t,a,2*n) && pro121_scan_watched(&l,work,pro,a->panel,io,&t->watch);
    a->fence_entries=0;
    console_printf("pro121-private: checkpoint=%u passes=%u maps=%u retained=%u hits=%u\n",
        (uint64_t)n,(uint64_t)l.passes,(uint64_t)l.maps,(uint64_t)l.retained,(uint64_t)t->watch.hits);
    if(!ok || t->watch.drift || !private_requester(t,a,2*n+1) || !pro121_cpu_layout(&l,&pro->audit) || t->watch.hits || !a->fenced() ||
       !intel_boot_check(INTEL_BOOT_OBSERVER,a->common.gpu))return false;
    uint64_t flags;
    __asm__ volatile("pushfq; popq %0; cli":"=r"(flags)::"memory");
#ifdef SRVROS_PRO121_HOME_SCAN
    bool views=a->panel->mmio_base==0xc0000000 && !a->mapped &&
               private_cpu_views(t,cpu,a->common.cr3);
#else
    bool views=private_cpu_views(t,cpu,a->common.cr3);
#endif
    ok=private_finish_scan(t,n,views,pro->audit.stolen_base,pro->audit.stolen_end);
    if(flags&512)__asm__ volatile("sti":::"memory");
#ifdef SRVROS_PRO121_HOME_SCAN
    cache_report(n,&cpu->before);
#endif
    console_printf("pro121-scan-end: checkpoint=%u views=%u completed=%u phase=%u ok=%u\n",
        (uint64_t)n,(uint64_t)views,(uint64_t)t->scanned,(uint64_t)t->phase,(uint64_t)ok);
    return ok;
}

static void pro121_private_trial(const struct pro121_cpu *cpu,struct backing_adapter *a,
                                 const struct pro121_backing *pro,struct pro121_scan *work,
                                 const struct intel_backing_io *io) {
    static struct private_trial t;
    static uint64_t baseline[P121_MAX_TABLE];
    t.watch.baseline=baseline;
    console_write("pro121-private: begin unbound RAM\n");
#ifdef SRVROS_PRO121_TIMELINE
    if(!p121_reserve_ring()) {
        console_write("pro121-init: ring reservation refused, no wake\n");
        return;
    }
#endif
    if(!private_create(&t))t.reason=1;
    else if(!private_checkpoint(&t,cpu,a,pro,work,io))t.reason=2;
    else if(!private_checkpoint(&t,cpu,a,pro,work,io))t.reason=3;
    pair_report(&t);
    const struct pro121_watch *w=&t.watch;
    console_printf("pro121-page: slot=%u samples=%u changed=%u zero=%u,%u,%u,%u client=%u writes=0\n",
        (uint64_t)w->slot,(uint64_t)w->samples,(uint64_t)w->changed,(uint64_t)w->zeros[0],
        (uint64_t)w->zeros[1],(uint64_t)w->zeros[2],(uint64_t)w->zeros[3],
        (uint64_t)intel_boot_claimed_client());
    struct private_classes c={0};
    struct private_shared shared={0};
    if(t.phase==6 && !t.reason && w->passes==4 && w->entries==P121_MAX_TABLE && !w->drift) {
        shared=private_locate(baseline,pro->audit.stolen_base,pro->audit.stolen_end);
#ifdef SRVROS_PRO121_FLIP
        /* Keep exactly the two vectors before the classifier sorts its input.
         * The data is only usable after the entire boot census succeeds. */
        flip_layout.fb=a->fb;
        flip_layout.cache=cpu->before;
        for(unsigned i=0;i<PRO121_TOTAL;i++)flip_layout.boot[i]=baseline[i];
        for(unsigned i=0;i<P121_SPAN;i++)flip_layout.spare[i]=baseline[8704+i];
        for(unsigned i=0;i<INTEL_BACKING_FENCES;i++)
            flip_layout.fence[i]=pro->audit.sample[0].fence[i];
#endif
        c=private_classify(baseline,w->entries,pro->audit.stolen_base,pro->audit.stolen_end);
        if(c.unknown)shared.valid=false;
    }
    volatile uint64_t *erase=baseline;
    for(unsigned i=0;i<P121_MAX_TABLE;i++)erase[i]=0;
    console_printf("pro121-class: passes=%u entries=%u drift=%u zero=%u invalid=%u unknown=%u single=%u uniform=%u mixed=%u\n",
        (uint64_t)w->passes,(uint64_t)w->entries,(uint64_t)w->drift,(uint64_t)c.zero,
        (uint64_t)c.invalid,(uint64_t)c.unknown,(uint64_t)c.single,(uint64_t)c.uniform,(uint64_t)c.mixed);
    console_printf("pro121-class: groups=%u largest=%u flags=%u cross=%u stolen=%u longest=%u writes=0 grant=0\n",
        (uint64_t)c.groups,(uint64_t)c.largest,(uint64_t)c.flags,(uint64_t)c.cross,
        (uint64_t)c.stolen,(uint64_t)c.longest);
    console_printf("pro121-shared: valid=%u runs=%u aperture=%u guard_present=%u guard_match=%u writes=0 grant=0\n",
        (uint64_t)shared.valid,(uint64_t)shared.runs,(uint64_t)shared.total,
        (uint64_t)shared.guard_present,(uint64_t)shared.guard);
    if(shared.valid)for(unsigned i=0;i<shared.runs;i++)
        console_printf("pro121-shared: run=%u first=%u end=%u\n",(uint64_t)i,
            (uint64_t)shared.ranges[i].first,(uint64_t)shared.ranges[i].end);
    /* No speculative free on incomplete evidence. Keep uncertain allocations
     * pinned until reset, with no GPU address or hardware access granted. */
    console_printf("pro121-private: phase=%u reason=%u created=%u scans=%u verified=%u released=%u fenced=%u bound=0 gpu_writes=0 ownership=ram-only\n",
        (uint64_t)t.phase,(uint64_t)t.reason,(uint64_t)t.created,(uint64_t)t.scanned,
        (uint64_t)t.verified,(uint64_t)t.returned,(uint64_t)a->fenced());
#ifdef SRVROS_PRO121_HOME_SCAN
    bool ok=t.phase==6 && !t.reason && shared.valid && t.samples==4 && census[1].complete &&
            p121_ring_verified && p121_ring_held() && a->fenced() &&
            intel_boot_check(INTEL_BOOT_OBSERVER,a->common.gpu);
    upload_boot_ok=ok && !w->drift && w->passes==4 && t.returned==6;
    console_printf("pro121-cache: result=%u ring=%u sealed=%u wake=0 writes=0 grants=0\n",
        (uint64_t)ok,(uint64_t)p121_ring_held(),(uint64_t)intel_bdw_bcs_port_sealed());
#else
    if(t.phase==6 && !t.reason && shared.valid && t.samples==4)
        pro121_gt_audit(a,cpu,t.pci[9],t.pci[10]);
    else console_write("pro121-gt: refused prerequisites\n");
#endif
}
#endif
